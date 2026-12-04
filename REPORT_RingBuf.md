# RingBuf — Code Review: Correctness, Concurrency, Data Loss, Optimisation

**Source:** `upstream/RingBuf` (Kaggle dataset `vincent0408/public-for-claude` v5; identical in v3–v5).
**Evidence:** `results/ringbuf_tests.txt`, produced by `scripts/run_ringbuf_tests.sh`. Reproducers are in `tests/ringbuf/`.
**RBLog:** reviewed separately in `REPORT_RBLog.md`.
**Date:** 2026-12-04

---

## 0. Executive summary

| Area | Verdict |
|---|---|
| Core index/slot algorithms (SPSC Lamport, MPSC slot-flag, MPMC Vyukov, Block mutex/cond) | **Correct.** Stress tests found no loss, duplicates, corruption or FIFO violations across about 15M messages. ThreadSanitizer is clean. |
| Thread-local "index cache" (`RingBuf_cache.h`) | **Main design flaw.** It ties a role to an *OS thread* and a *pointer address*. Two scenarios were reproduced in which a queue silently loses or invents data. |
| Shared-memory lifecycle (create / attach / delete) | **Several real bugs.** `Del_*` can close an unrelated fd (for example your log file), `Attach_*` can crash with SIGBUS, `Attach_*` fails when the creator passed `flag=0`, a file can be attached as the wrong ring type, there is an init race, and the process-shared mutex gets destroyed. |
| Error reporting | Get functions can return a positive `errno` where callers expect a negative code, `RingBuf_strerror` can print the wrong message, and the Block init path can report "success" with a NULL pointer. |
| Liveness | Expected for this class of queue, but documented too briefly: a stalled or crashed producer blocks MPSC/MPMC consumers for good. The Block ring has no timeout or shutdown and can deadlock across processes. |
| Performance | Already strong: the README reports about 0.5–0.7 µs average latency. Several cheap wins are listed in §8. |

Severity counts: **Critical 3 · High 6 · Medium 9 · Low/Nit 10**

---

## 1. What RingBuf is for

RingBuf is a **low-latency, fixed-size-slot, bounded message queue in C**. It works **inside one process (`MAP_MALLOC`) and across processes (`MAP_SHM`, file-backed or memfd mmap, optionally hugetlb)**. It is built for HFT/telemetry-style pipelines: cores are isolated and pinned, consumers busy-poll, and objects are about 1 KB.

* Four flavours: **SPSC**, **MPSC**, **MPMC** (lock-free, non-blocking, return codes such as `RINGBUF_FULL/EMPTY/CONTENTION`) and **Block** (mutex + two condvars, blocking).
* Latency tricks:
  * 64-byte-aligned `head_`/`tail_` and slots;
  * power-of-two masks;
  * thread-local cached copies of the opposite index, to avoid cache-line ping-pong;
  * optional prefetch;
  * zero-copy `Begin_/End_` (SPSC) and `Pop_w_cb` (MPSC/MPMC);
  * hugepages.
* `RBcreator` pre-creates a ring in shared memory so that later processes can `Attach_*`.
* `cpp/RingBufWrapper.hpp` is a header-only C++17 RAII/typed wrapper.

---

## 2. Method

1. I read every source file line by line: `src/*.c|h`, `cpp/RingBufWrapper.hpp`, `RBcreator/*`, `test/*`.
2. I built a release `libRingBuf.a` (`-O2`) and a ThreadSanitizer build.
3. I wrote a stress harness (`tests/ringbuf/stress.c`). Each message carries `(producer id, seq, checksum)`. Consumers check that every message arrives exactly once, is not corrupted, and keeps per-producer FIFO order (single-consumer cases). Tiny capacities (2–4) maximise wrap-around and full/empty races.
4. I wrote one small program per suspected bug (`tests/ringbuf/e*.c`, `w1.cpp`, `d.c`, `hp.c`) and ran each one.

### Stress results (4 vCPU)

```
SPSC  1p1c N=3,000,000 cap=4    : missing=0 dups=0 corrupt=0 order-violations=0
MPSC  4p1c N=1,000,000 cap=4    : missing=0 dups=0 corrupt=0 order-violations=0
MPMC  4p1c N=1,000,000 cap=2    : missing=0 dups=0 corrupt=0 order-violations=0
MPMC  4p4c N=1,000,000 cap=4    : missing=0 dups=0 corrupt=0
BLOCK 4p1c N=  300,000 cap=4    : missing=0 dups=0 corrupt=0 order-violations=0
SPSC/MPSC/MPMC  cap=1024        : all zero
TSan  SPSC 1p1c / MPSC 3p1c / MPMC 3p3c : no reports, all zero
BLOCK 4p4c                      : HANGS at the end. Idle consumers are stuck in Pop_BlockRingBuf
                                  forever because there is no timeout or close API (finding H6).
```

**Conclusion:** the lock-free algorithms are sound *when used the way the stress test uses them*: a fixed thread per role, one ring per address, created in-process. The bugs cluster around **the TLS cache, the lifecycle and the API contract**.

---

## 3. Critical findings

### C1. TLS cache keyed by pointer: a re-created ring inherits stale indices → phantom/garbage messages
`RingBuf_cache.h:52-70` (`get_cache_entry`), used by every SPSC/MPSC/MPMC op.

Each thread caches `local_head/local_tail` per ring, keyed only by the ring's **address**. `Del_*` never invalidates the entry. When a new ring is created at the same address (malloc reuse, munmap then mmap), the next op from that thread "hits" the stale entry.

Reproduced (`tests/ringbuf/e1b_reuse.c`):
```
same address reused: 1
fresh consumer thread popped 7 msgs (expected 1) -> 6 garbage msgs
```
The producer pushed once into a brand-new ring, but `head_` jumped to 7. The producer wrote at slot 6 and published `head_=7`, so a fresh consumer reads 6 uninitialised slots as real messages. With MPSC/MPMC the result is the reverse: a stale `local_tail` makes the consumer skip or re-read slots.
**Where it bites:** a logger that re-opens its ring, reconnects, rotates, or runs unit tests that create and destroy rings in a loop.
**Fix:** drop the implicit cache. Return explicit per-role handles (`SpscProducer_t*`, `SpscConsumer_t*`) that hold the cached indices; this is also faster (§8). If the cache stays: store a generation/epoch number in the ring header, bump it on create, keep it in the entry, and compare on lookup; also clear the entry in `Del_*`.

### C2. Roles are bound to an OS thread, not just "one at a time" → index moves backwards → data loss/duplication
Same root cause: `RingBuf_Spsc.c:74-99`, `RingBuf_Mpsc.c` consumer side, `RingBuf_Mpmc.c`.

"Single producer" normally means *one producer at a time*. Here it means *the same thread forever*. If the role moves A → B → A, thread A's private `local_head` is stale. For SPSC, A overwrites B's slots and stores `head_` **backwards**.

Reproduced (`tests/ringbuf/e2_handoff.c`):
```
main pushed 3   -> Size=3
thread pushed 3 -> Size=6
main pushed 3   -> Size=6   (expected 9)   <- 3 messages silently lost
```
The same happens to the MPSC consumer: if the consumer role moves to another thread and back, the old thread pops from a stale `local_tail`. It can consume a next-lap slot out of order and store `tail_` backwards, which makes producers over-write unread data.
**Where it bites:** thread pools and `std::async` workers. Also the very common logger pattern "worker thread drains; at exit, `main` (or an `atexit` handler) does the final flush", and the SPSC zero-copy `Begin_/End_` APIs called from different threads.
**Fix:** same as C1 (explicit handles), or document loudly: "a role may never migrate between threads".

### C3. `Del_*` closes a *different* fd: `r->fd` is stored in shared memory
`RingBuf_common.c:452, 495` (`Attach_*`: `r->fd = fd`), `:256` and `:367` (`close(r->fd)`).

`fd` is a per-process number but lives in the shared header. Every `Attach_*` overwrites it. On `Del_*`, each process closes **whatever fd number the last attacher (in any process) stored**. Its own fd leaks, and an unrelated file in the closing process gets closed.

Reproduced cross-process (`tests/ringbuf/e4b_fd.c`):
```
parent logfd valid after Del_SpscRingBuf: NO - RingBuf closed the parent's log file
parent's own ring fd 3 still open (leaked): yes
```
For a logger this is the worst case: closing the ring can close the log file, a socket, or even stdout/stderr (fd 1/2) in another process. Later `open()` calls then reuse that number and writes go to the wrong file.
**Fix:** close the fd right after `mmap` (as `get_buf_shm` already does), or keep it in a process-local handle. Never write process-local state into the shared header.

---

## 4. High findings

### H1. `Attach_*` on a missing or empty file → **SIGBUS** crash instead of NULL
`RingBuf_common.c:431-440`. `open(..., O_CREAT)` creates an empty file, `mmap(sizeof(RingBuf_t))` succeeds, and reading `r->totalSize_` past EOF raises SIGBUS. Reproduced (`e3_attach.c`: `Bus error`, exit 135). It also leaves a stray 0-byte file behind. The same applies to `Attach_BlockRingBuf`, and to a consumer that starts before RBcreator.
**Fix:** `open` without `O_CREAT`, `fstat`, check `st_size >= sizeof(header)` and `== header.totalSize_`.

### H2. `Attach_*` fails when the creator passed `flag = 0`
`get_buf_shm` adds `MAP_SHARED` only to its **local** `flag`, but `r->flag_ = flag` (`:226`) stores the caller's original 0. `Attach_*` then calls `mmap(..., flag=0, ...)` and gets EINVAL, so it returns NULL. This was found while running `e4_fd.c`: `h1=(nil) h2=(nil)`. RBcreator happens to default to `MAP_SHARED`, but `Get_*(…, MAP_SHM|MAP_NEW, 0)` in the C tests and in the wrapper's documented `Init(path, MAP_SHM|MAP_NEW, 0)` produce rings that cannot be attached.
**Fix:** store the normalised flags. Better, have `Attach` always use `MAP_SHARED` (plus `MAP_HUGETLB` if needed) and never `MAP_PRIVATE`.

### H3. No magic, type or version header → a ring can be attached as the wrong type, causing silent corruption
`MAP_EXISTS` checks only the file size, and `Attach_*` checks nothing. MPSC and MPMC have **identical layouts and sizes**, but their slot semantics differ (flags vs sequence numbers). Reproduced (`e6_errno.c`): `attach MPSC file as MPMC via MAP_EXISTS: rc=0 (Success)`. `Attach_SpscRingBuf` on a Block file reads `totalSize_` from the wrong offset, because the `BRingBuf_t` layout differs.
**Fix:** add `{magic, abi_version, ring_type, objSize, objNum, ready}` to the header and validate it on every attach.

### H4. Create/attach initialisation race
`get_buf` with `MAP_NEW` runs `ftruncate` and `mmap`, then writes the metadata with plain stores. A concurrent `MAP_EXISTS` or `Attach_*` can see the right file size but a zeroed header: `objNum_=0`, `mask_=0`, `totalSize_=0` (mmap fails), or MPMC slots that are not yet initialised. The ring would then be treated as full or empty in odd ways. `MAP_NEW` on a path that is already live also re-`ftruncate`s it and resets `head/tail` under the feet of the attached processes (only a header comment warns about this).
**Fix:** create in a temp file, initialise, then `rename()` it atomically into place (or `O_EXCL` + `ready` flag stored with release / loaded with acquire). Offer `O_EXCL` semantics for `MAP_NEW`.

### H5. Block ring: process-shared mutex/condvars are destroyed by any `Del`, including RBcreator's
`del_block_buf` (`:359-373`) always runs `pthread_mutex_destroy` and `pthread_cond_destroy`. RBcreator **creates and then immediately calls `Del_BlockRingBuf`** (`RBcreator.cpp:189`), so every later `Attach_BlockRingBuf` user works with a destroyed mutex and condvars. That is undefined behaviour: on glibc it often still works, but `pthread_cond_destroy` on a condvar with waiters can block. A detaching consumer also destroys the primitives while others still use them.
**Fix:** split *detach* (munmap only) from *destroy* (the owner, once). Never destroy in RBcreator.

### H6. Block ring: no timeout, no shutdown, no robust mutex → hangs and cross-process deadlocks
`RingBuf_Block.c:25-27, 46-48`.

* `Pop`/`Push` wait forever, and nothing can wake waiters for shutdown. This hung my 4p4c stress test, and it hangs any logger's `stop()`/flush-at-exit.
* If a process dies holding `mtx` (for example a SIGKILL during the memcpy), every other process deadlocks for good. There is no `PTHREAD_MUTEX_ROBUST` / `EOWNERDEAD` handling.
* The cond attrs do not set `CLOCK_MONOTONIC`, which matters if you add timed waits.

**Fix:** add a `closed` flag plus `Close_BlockRingBuf()` that broadcasts both condvars; add `Timed_pop/push` (`pthread_cond_timedwait`, monotonic); use a robust mutex with recovery.

---

## 5. Medium findings

| # | Where | Issue | Fix |
|---|---|---|---|
| M1 | `common.c:384-426` | **Errors come back with mixed signs.** Library codes are negative, but syscall failures (open, ftruncate, mmap) return **positive** `errno`. Reproduced: rc=2 (ENOENT). Docs and the wrapper's example say "check `rc < 0`", which treats this failure as success, and the next `Push` dereferences NULL. | Return `-errno` for system errors, or always check `!= SUCCESS`. Stop storing negative values in `errno`. |
| M2 | `common.c:45` | `RingBuf_strerror` falls back to `strerror(errno)` instead of `strerror(error_code)`, so the message is wrong when errno has changed in between. The text for `RINGBUF_ERROR_BUF_TYPE` also disagrees with the header comment. | `strerror(code > 0 ? code : -code)`. |
| M3 | `common.c:300-344` | `get_block_buf`: when pthread init fails it returns NULL **without setting errno** and **leaks the mapping**. `Get_BlockRingBuf_e` returns the stale errno (possibly 0 = SUCCESS) together with `*out=NULL`. It also skips the MALLOC+SHM and NEW+EXISTS validation that `get_buf` does. | Set `errno=rc`, munmap/free, and share validation with `get_buf`. |
| M4 | Liveness (MPSC/MPMC) | If a producer is pre-empted or **crashes between its CAS on `head_` and publishing the slot**, consumers see EMPTY at that slot **forever**, even though later slots are full. Producers then hit FULL, so in shared memory one crashed process stops the whole pipeline. This is inherent to Vyukov-style queues. A crashed MPMC consumer (between its CAS on tail and the seq store) likewise freezes producers. | Document it. Optionally add a "slot stuck > T" detector or a heartbeat-and-skip recovery for SHM deployments. |
| M5 | `Mpsc.c:120`, `Mpmc.c:166` | `Pop_w_cb` returns the **callback's** int, which can collide with `RINGBUF_EMPTY` (-101) etc. The slot is consumed but the caller may think nothing was popped. If the callback **throws** (C++ trampoline) or `longjmp`s, the slot is never released: for MPMC, `tail_` has advanced but the seq was never reset, so the ring jams permanently. | Return status and cb result separately; make the C++ trampoline `noexcept` with try/catch. |
| M6 | `common.c:106-117` | `MAP_HUGETLB` works only if `shmPath` is on hugetlbfs. Anonymous (`shmPath=NULL`) uses `memfd_create` **without `MFD_HUGETLB`**, so it always fails with EINVAL. Reproduced: `anon+HUGETLB rc=22`. `totalSize_` stores the *unrounded* size, but munmap/Attach of hugetlb need the rounded one. `ceil()` on doubles also pulls in libm. | Pass `MFD_HUGETLB` (plus size bits); store the mapped size; round with integers. |
| M7 | `common.c:87` | `MAP_MALLOC` uses `malloc` (16-byte aligned on glibc) for a 64-byte-aligned struct. That is UB for over-aligned types (aligned vector stores can fault), and slots straddle two cache lines, which **reintroduces the false sharing** the padding was meant to prevent. | `aligned_alloc(64, …)` (or 2 MB + `madvise(MADV_HUGEPAGE)`). |
| M8 | `RingBuf_public.h:222,293,377,455` | Public prototypes for `Push_*` are hidden by `#ifndef DEBUG`. Any user project built with `-DDEBUG` (very common) loses them. Reproduced: `implicit declaration of function 'Push_SpscRingBuf'`. In C this miscompiles silently (int return, wrong ABI); in C++ it fails to build. The library and the user can also disagree about the signature. | Rename to `RINGBUF_DEBUG` and give the test hook its own function name. |
| M9 | `common.c:67` | No overflow check on `aligned_objSize * objNum` (size_t wrap gives a tiny allocation and then a heap overflow). `objSize=0` is accepted. | Validate the input. |

---

## 6. Low / nits

1. `get_cache_entry` lookup ignores the role (`PRODUCER` vs `CONSUMER`) and compares only the pointer (`cache.h:59`). If both keys hash into the same set, one thread's producer and consumer share one entry. That turns out to be benign for the current fields, but it is fragile, and the hash work done to separate roles is wasted.
2. `static __thread` in a header gives every `.c` file its own 4 KB cache copy. In a `.so` built with `-fpic`, every access goes through `__tls_get_addr`, which is slow (see §8 item 2).
3. `Pop_MpscRingBuf` has an "invalid slot" branch that calls `printf` inside the library, prints `size_t` with `%lu` and an enum with `%d`, and skips the slot (data loss). It should be unreachable; make it `abort()`/assert or a counter.
4. `Batch_pop_BlockRingBuf` is declared but never defined, so using it causes a link error.
5. Unused codes and macros: `RINGBUF_SET_ERROR`, `RETRY_EXCEEDED`, `SLOT_WRITING_DATA`.
6. MPMC and Block have no `Is_empty`/`Size`/`Capacity`. SPSC/MPSC `Size`/`Is_*` are relaxed snapshots (fine, but document it).
7. No message length is stored: `Pop(size)` larger than the pushed size returns stale bytes from an earlier message. Callers must embed the length (relevant for RBLog).
8. Makefile: `-Ofast` (implies `-ffast-math`) is pointless for integer code. `-ldl -rdynamic -static` are passed while compiling objects. `-fno-builtin-malloc` is odd.
9. `.gitignore` patterns `*x*` and `*y*` ignore any path containing an x or y (`index.c`, `proxy.h`, `Ring_y.c`...).
10. `MAP_PRIVATE` is accepted for SHM, which gives each process a private copy. Producer and consumer then never see each other, with no error.

---

## 7. Concurrency analysis per type (why the algorithms themselves are OK)

**SPSC (Lamport + cached opposite index).** The producer reloads `tail_` with acquire only when the cached view says full. It memcpy's, then does a release store of `head_`. The consumer is the mirror image. Release/acquire pairs order the payload writes and reads correctly. Correct, **as long as the same thread keeps each role** (C2).

**MPSC (CAS on head + per-slot EMPTY/VALID flag).** The full check uses `diff = local_head - local_tail` with a *stale-low* tail, which over-estimates occupancy, so the check is conservative. A successful CAS proves `head_ == expected_head`, so a slot can be claimed only if `expected_head - tail_real < objNum`. The consumer's EMPTY store is ordered before its `tail_` release store, and the producer acquires `tail_`, so EMPTY happens-before the next VALID. The consumer never reads `head_` and trusts the slot flag, which is safe because a producer cannot be a lap ahead (it would fail the full check). `RINGBUF_FALSE_FULL` (diff<0) can show up only because head is loaded before tail on the reload path; it is benign but surfaces to the caller.

**MPMC (Vyukov bounded queue).** Slot seq starts at `i`. A producer claims when `seq == head`, publishes `head+1`; a consumer claims when `seq == tail+1`, frees `tail+objNum`. `intptr_t` differences handle wrap-around. Correct, and verified 4p4c at cap 2–4 and 1024 and under TSan. Head-of-line blocking applies (M4).

**Block.** Classic mutex with two condvars, using `while` predicates and signal-per-op. There is no lost wakeup, because each push signals `readable` and each pop signals `writeable` with the predicate held under the lock. The risks are H5/H6, not the algorithm.

**ABA / overflow:** 64-bit monotonic indices, so no practical wrap.

---

## 8. Optimisation opportunities (ordered by expected payoff and effort)

1. **Replace the implicit TLS cache with explicit handles.** This fixes C1/C2 *and* removes a hash, a 2-way compare and the pointer tagging from every op. `Push(prod_handle, …)` would touch only `handle->local_head/local_tail` plus the ring. Expect the uncontended per-op path to drop by roughly 10–20 instructions (an estimate; I did not benchmark it).
2. **If the TLS cache stays,** build with `-ftls-model=initial-exec` (or move the cache into one `.c`) so that `.so` builds avoid `__tls_get_addr`.
3. **The MPSC/MPMC cache saves almost nothing on the producer side.** After every *successful* push, `HEAD_BIT` is set, so the next call reloads `head_` anyway. For MPMC, use the Vyukov loop *inside* the function: retry immediately with the value the failed CAS returned, and use `compare_exchange_weak`. Returning `RINGBUF_CONTENTION` to the caller instead adds a full call, hash and TLS lookup per retry and pushes spin loops onto every user.
4. **SPSC: make `Push`/`Begin_push` use the same cached `local_head`.** `Begin_push` reloads `head_` (relaxed, its own line, cheap but unneeded). Also add **batch APIs**: `Push_n` / `Pop_n` / `Begin_pop_n`, which publish `head_`/`tail_` once per batch. This is the biggest throughput lever for a logger draining thousands of records, because it cuts cross-core cache-line transfers on `tail_`/`head_` by a factor of N.
5. **MPSC consumer:** batch-drain consecutive VALID slots, then do a single `tail_` release store. Slot EMPTY stores can stay relaxed.
6. **Separate the read-mostly metadata (`objSize_`, `mask_`, offsets) from `head_`/`tail_` lines.** This is already done, but `Attach` *writes* `r->fd` into the metadata line (C3), invalidating it in every core's cache. Removing that write fixes both problems.
7. **Prefetch** is off by default. Prefetching the *next* slot is of little use with 1 KB objects (17 lines). Better: `MAP_POPULATE` plus pre-faulting, hugepages done correctly (M6), and NUMA-local first touch by the creator (already advised in RBcreator's help text).
8. **Variable-length records:** a logger wastes most of each 1088-byte slot on short lines. A byte-oriented SPSC/MPSC ring with `[len|payload]` records (or a "reserve N bytes" API) would give 5–20× more effective capacity per MB and better cache use.
9. **Block ring:** signal only on empty→non-empty / full→non-full transitions, and wake through a futex or eventfd instead of signalling every op. Better still, offer "lock-free ring + eventfd/futex doorbell" so consumers can sleep without a mutex on the hot path. This is the standard design for loggers.

---

## 9. The C++ wrapper `cpp/RingBufWrapper.hpp` (in the dataset; not RBLog)

| # | Severity | Issue |
|---|---|---|
| W1 | **High** | No `static_assert(std::is_trivially_copyable_v<Obj>)`. Pushing `std::string` memcpy's the object, so two objects own the same heap buffer. Reproduced (`w1.cpp -DSTRPUSH`): `free(): double free detected`. |
| W2 | Medium | `Push(T&&)` docs say const is accepted, but `static_cast<void*>(&obj)` on a `const Obj` **does not compile** (reproduced). It needs `const_cast` or a `const void*` C API. |
| W3 | Medium | `Init()` returns the raw `Get_*_e` value, so it can be **positive** (M1). The header doc says "returns negative on failure". |
| W4 | Medium | The shared_ptr deleter calls `Del_*` even for `MAP_EXISTS` attachments, which triggers H5 (destroying the shared mutex) and C3 (closing a foreign fd). There is no `Attach()` wrapper. |
| W5 | Medium | `Pop_w_cb` trampoline: a callback exception escapes through C frames (M5) and jams the slot. It should be `noexcept`, catch inside, and still release. |
| W6 | Low | The Block "Pop_w_cb" does a full `Obj obj{}` stack copy, which requires default-constructible types and is not zero-copy as the name suggests. It truncates `ssize_t` to `int`. |
| W7 | Low | Move leaves the moved-from `r_` non-null while `p_` is null, so a moved-from object can be used after free. Copying makes the RAII owner and the role holder the same object, which encourages sharing one handle across threads and so C2. |
| W8 | Low | `Pop_w_cb` docs list `int(void*)` with no extra args as "trampoline OK", but `main.cpp` comments say "a callback with no parameters is not supported". The docs are inconsistent. |

---

## 10. RBLog

RBLog is reviewed in **`REPORT_RBLog.md`**, with a fixed implementation in `RBLog-fixed/`. Of the RingBuf findings above, these hit RBLog directly: C2 (consumer thread migration, reproduced as a hang plus data loss), C3 (closing a foreign fd), H1 (SIGBUS when the ring does not exist yet) and M4 (one crashed producer stops all logging).

---

## 11. Reproducers

All are in `tests/ringbuf/`, and `scripts/run_ringbuf_tests.sh` builds and runs them. Manual build: `gcc -O2 -D_GNU_SOURCE -I upstream/RingBuf/src X.c build/ws/RingBuf/bin/static/libRingBuf.a -lpthread -lm`.

| File | Shows |
|---|---|
| `stress.c` | exactly-once / FIFO / corruption checker. Usage: `stress <0 SPSC\|1 MPSC\|2 MPMC\|3 BLOCK> <nprod> <ncons> <N> <cap>` |
| `e1b_reuse.c` | C1 stale cache after re-create |
| `e2_handoff.c` | C2 thread hand-off loses messages |
| `e4b_fd.c` | C3 fd stored in shared memory, foreign fd closed (cross-process) |
| `e3_attach.c` | H1 SIGBUS on attach |
| `e6_errno.c` | M1 positive errno; H3 wrong-type attach accepted |
| `hp.c` | M6 hugetlb with memfd / non-hugetlbfs path |
| `d.c` | M8 `-DDEBUG` hides prototypes |
| `w1.cpp` | W1 double free with `std::string`; W2 const Push does not compile |

---

## 12. Building and testing with the repo's own build files and tests

Environment: gcc/g++ 13, Linux x86-64, 4 vCPU, no hugepages reserved. Everything in this section is produced by `scripts/build_all.sh` and `scripts/run_ringbuf_tests.sh`.

### Build

| Step | Result |
|---|---|
| `src/`: `make BUILD=release BUILD_TYPE=static install` | OK, **0 warnings** under `-Wall -Wextra` |
| `src/`: `make BUILD_TYPE=dynamic install` | OK, `libRingBuf.so.1.0.0` plus symlinks |
| `src/`: `make BUILD=debug` (needed by `test/c`) | OK, 1 warning: unused parameter `o` in `RingBuf_Block.c` |
| `make clean` | Also **deletes `../bin/*`**, so a static build followed by `clean` + dynamic build loses the static lib |
| `RBcreator/`: `make all` | OK |
| `test/cpp/Makefile` | **Fails as written.** It links `-lNuUtil` from `~/workspace/NuLib`, which `main.cpp` does not use, and it is missing `-I../../cpp`, where `RingBufWrapper.hpp` lives. It builds once both are fixed. |
| `test/c/`: `make_test.sh` | Builds. Running it needs core binding (cores 3–13) to be adjusted on small machines. |

### Tests

| Test | Result |
|---|---|
| `RBcreator/test.sh` (fork, 10 × SPSC push/pop) | Pass, 200/200 runs. The child pops with **no retry**, so it is racy in principle, but the race never showed up. |
| `RBcreator --BufType BLOCKED …` | Creates the ring, then immediately runs `Del_BlockRingBuf`, which destroys the shared mutex (H5). |
| `RBcreator --ObjNum` (value missing) | **Segfault.** `argv[++i]` reads past argv, then `std::string(nullptr)`. |
| `RBcreator --ObjNum 6` | Proper error, but exit status 150 (−106 truncated). Return 1 instead. |
| `test/cpp` (release) | Exit 0. **It has no assertions**, so it only shows that the calls don't crash. |
| `test/cpp` under ASan+UBSan | **heap-use-after-free** at `main.cpp:262`: the test calls `r.~RingBuf()` by hand on `r`, `r1`, `r2`, `r3`, and each destructor runs again at the end of scope (double destruction). Test bug, but it shows the wrapper needs a `Close()`/`reset()` (W7). |
| `test/c` producer/consumer, **integrity mode** (`TIME_TEST 0`, `ASSERT 0`), separate processes over `/dev/shm`, N=100,000 | SPSC 1c, MPSC 1c, MPMC 3c, MPMC 1c, BLOCK 3c, BLOCK 1c: **all 0 integrity errors**, both exit 0 |
| Negative control (consumer's expected value deliberately wrong) | Mismatches reported immediately, so the check above really is active |
| My stress harness under ASan+UBSan (all 4 types, cap 4) | Clean, 0 loss / dup / corruption |
| My stress harness under TSan (SPSC/MPSC/MPMC) | Clean (see §2) |

### Problems in the shipped test suite

1. **By default it checks nothing.** With `TIME_TEST 1` it only records timestamps. In integrity mode with `ASSERT 1`, `assert(check(...))` is **commented out**. Only `ASSERT 0` runs `check()`, and that only prints, so it never fails the run.
2. Producer and consumer synchronise through a **10-second countdown sleep**. If the consumer is not up in time, or dies, the producer spins on FULL forever (it has no timeout). This happened during my negative-control run.
3. With `TIME_TEST 0`, the consumer `write()`s a line **on every EMPTY/CONTENTION retry**, which floods stdout with megabytes and distorts timing.
4. `check_core_collide()` plus fixed cores 3–13 means it fails outright on machines with fewer than 14 cores, unless `common.h` is edited.
5. Nothing covers the lifecycle bugs (C1–C3, H1–H5). The programs in `tests/ringbuf/` could become the regression tests.
