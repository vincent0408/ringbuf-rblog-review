# RBLog — Code Review, Test Results and a Fixed Implementation

**Source:** `upstream/RBLog` (RBLog v1.0.0, from Kaggle dataset `vincent0408/public-for-claude` v5). It depends on `upstream/RingBuf` and `upstream/NuLib` (NuUtil v1.4.0).
**Fixed version:** `RBLog-fixed/` (changed files only) and `RBLog-fixed/RBLog-fixes.patch`.
**Evidence:** every number below comes from `results/rblog_tests.txt`, produced by `scripts/run_rblog_tests.sh`. The same tests run against both versions.
**Companion:** `REPORT_RingBuf.md` covers the queue underneath. Finding IDs such as C1/C2/C3 refer to it.

---

## 0. Summary

RBLog is a small (about 300 lines) multi-process logger built on RingBuf's **MPSC** ring in shared memory:

* **Producers** (`RBLog.h`, header-inline): format into a stack buffer (`alloca`, `vsnprintf`) with a timestamp, level and 32-byte log name, then `Push_MpscRingBuf` the record.
* **Writer** (`RBLogWriter.c` + the `RBLogWriter` daemon): one process attaches to the same ring, pops records with `Pop_w_cb_MpscRingBuf` (zero-copy), and appends them to `<logPath>/<name>.rlog`, one file per log name.
* The ring is created beforehand with `RBcreator --BufType MPSC --ObjSize $(CalSize -l <maxLen>)`.

**Does it use RingBuf well?** The choice of ring is right: MPSC across processes, with one writer. The zero-copy pop is used, and the slot size is computed correctly by `CalSize`. But RBLog **ignores almost every failure RingBuf reports** and inherits all of RingBuf's lifecycle bugs. In the tests that caused **silent loss of 38–58% of messages** under 3–4 concurrent producers, plus a stack over-read, a hang with data loss, a crash on startup, and a path traversal.

| Test (same for both) | RBLog v1.0 | RBLog-fixed |
|---|---|---|
| Upstream `TestLog` ×3 processes, 360,000 msgs, ring 4096 | **62.3% delivered** (other runs: 42%, 81%). 0 drop notices; producers were told but `TestLog` ignores return codes | **100.00% delivered** |
| 4 threads × 100,000 msgs, ring 4096 | **46.6% delivered**; 213,420 FULL + 37 CONTENTION drops | **99.85% delivered**; 615 drops, all counted and announced in the log |
| 1 or 2 threads × 100,000 | 100% | 100% |
| Message ≥ 1,024 chars (logMaxLen 1024) | **Dropped entirely** (`RINGBUF_PUSH_SIZE_TOO_LARGE`) | Truncated to 1,023 chars, newline kept, counted |
| Message of exactly 1,023 chars + `\n` | **NUL byte written instead of `\n`**; the next line merges into it | Correct |
| Ring slot larger than the logger expects | **ASan: dynamic-stack-buffer-overflow** (memcpy reads past the `alloca` buffer) | Clean |
| Ring slot smaller than the logger needs | Every long message silently fails | `RBLogOpen` refuses (`-11`) |
| Log name `../escaped` | File written **outside** the log directory | `log/_._escaped.rlog` |
| `RBLogOpen` on a missing ring file | **SIGBUS crash**; an empty file is left behind | Returns `-10`; no file created |
| Consumer moves thread (TryWrite → Start/Stop → TryWrite) | **Hangs**; 25,023 of 200,000 lost; order broken | 200,000/200,000 in order. The guard refuses the second consumer thread |
| Producer crashes between claim and publish | **All logging stops forever**, for every process; even "accepted" messages are never written | Same: RingBuf-level, needs a RingBuf fix (§5) |
| Producer cost per call (uncontended) | 532 ns | 486 ns |

---

## 1. How RBLog uses RingBuf

| RingBuf feature | Used? | Comment |
|---|---|---|
| MPSC ring in shared memory | yes | Correct type: many producer processes, one writer. |
| `Attach_MpscRingBuf` (ring pre-created by RBcreator) | yes | Inherits H1 (SIGBUS on a missing file), H2 (fails if the creator passed flag 0) and H3 (no type check). |
| `Del_MpscRingBuf` on close | yes | Inherits **C3**: closes an fd number written by whichever process attached last, which can be another file in this process. |
| `Pop_w_cb_MpscRingBuf` (zero-copy) | yes | Good: the writer formats straight from the slot. |
| Return codes `FULL / CONTENTION / FALSE_FULL` | **mostly ignored** | 3 retries for any error except FULL, then give up; FULL drops immediately; the caller gets a code nobody checks. |
| Thread-role binding of the consumer (C2) | **violated** | The API offers both `RBWriterTryWrite` (caller's thread) and `RBWriterStart` (own thread), and nothing stops mixing them, which corrupts the ring (§2.5). |
| Zero-copy push (`Begin_push`) | n/a | Exists only for SPSC, so every record is formatted on the stack and then memcpy'd. |
| Batch pop / blocking wait | n/a | Not in RingBuf; the writer polls with `usleep`. |

---

## 2. Findings

Severity: **Critical** = data loss, corruption or crash in normal use; **High** = the same under realistic conditions; **Medium** = wrong behaviour or a security/robustness gap; **Low** = quality.

### 2.1 [Critical] Silent message loss whenever producers outpace the writer for a moment
`RBLog.h:51-60`
```c
int lmt = 3;
do { rc = Push_MpscRingBuf(...); } while (rc < 0 && rc != RINGBUF_FULL && --lmt > 0);
if (rc < 0) return rc;
```
* `RINGBUF_FULL` gives up **immediately**. The writer sleeps `-i` µs (default 100) between drains, and a 4096-slot ring fills in about 1–2 ms with 3–4 busy producers, so bursts are dropped.
* `RINGBUF_CONTENTION` and `RINGBUF_FALSE_FULL` are *transient* (another producer just won the CAS), yet they also drop after 3 attempts (37 cases in one run).
* Nothing is counted and nothing appears in the log. The return value is the only signal, and the bundled `TestLog` (like most callers of a logging macro) ignores it.

Measured: 4 threads × 100k gave **213,420 FULL + 37 CONTENTION drops (53%)**. Three upstream `TestLog` processes delivered 42–81% across runs.

**Fix (in RBLog-fixed):** retry CONTENTION/FALSE_FULL without limit (they always resolve, because another producer made progress). On FULL, wait up to a bounded time (`RBLogSetFullWaitUs`, default 200 µs; `0` restores the old drop-immediately behaviour), then drop and **count** it (`RBLogDropped()`). The next successful call writes `RBLog: N message(s) dropped (ring full)` into the log. The writer also stops sleeping while there is data (§2.9). Result: 99.85% delivered at 4 threads, and **100%** for the 3×TestLog case.

### 2.2 [Critical] Over-long messages: dropped, or stack over-read
`RBLog.h:47-55`. `vsnprintf` returns the length the message **would** have had, and RBLog stores and pushes that value:
```c
int msgLen = vsnprintf(logBuf->LogCtx, log->logMaxLen, format, arguList);
logBuf->MsgLen = msgLen;
Push_MpscRingBuf(..., sizeof(RBLogBuf_t) + logBuf->MsgLen);
```
* With a correctly sized ring (ObjSize = `CalSize`), any message of ≥ `logMaxLen` chars fails with `RINGBUF_PUSH_SIZE_TOO_LARGE`. The **whole line is lost**, which is the opposite of what a logger should do with a long line.
* A message of exactly `logMaxLen-1` chars plus `\n`: `vsnprintf` writes `logMaxLen-1` bytes and a NUL, and returns `logMaxLen`. The writer writes `MsgLen` bytes, so the **NUL lands in the file instead of the newline**, and the next record joins the same line (seen in the test: 1 NUL byte, a 1,046-byte line).
* If the ring slot is **larger** than the logger's `bufLen` (another process created it with a larger `-l`, or a different `logMaxLen` is used), the push succeeds. `memcpy` then reads `sizeof(RBLogBuf_t)+msgLen` bytes from an `alloca` buffer of `bufLen` bytes: **stack over-read**, and stack contents end up in the log file. ASan reports `dynamic-stack-buffer-overflow` (`results/rblog_tests.txt`).
* `vsnprintf` returning −1 (encoding error) gives `MsgLen = -1` and a push of `sizeof-1` bytes. The writer then calls `fwrite(..., (size_t)-1)`.

**Fix:** clamp to `logMaxLen-1`, keep a trailing `\n` if the format had one, count truncations (`RBLogTruncated()`), and treat negative results as drops. `RBLogOpen` checks that the ring slot ≥ `bufLen` (otherwise `RBLOG_E_SLOT_TOO_SMALL`). The writer also clamps `MsgLen` to the slot and stops at a NUL, because shared memory is untrusted input.

### 2.3 [Critical] One crashed producer stops all logging for every process, permanently
This is RingBuf finding M4, but in RBLog it is fatal. A producer that dies (SIGKILL, OOM, segfault in another thread) between the MPSC `CAS(head)` and publishing the slot leaves that slot "EMPTY" forever. The writer stops at it, so nothing after it is ever written, and once the ring fills **every producer in every process gets FULL forever**.

Simulated in `t_stall`: after the "crash", 4,095 calls returned **success** but were never written, 15,905 were rejected, and the log stayed at 5 lines. A new process attaching later also gets 1,000/1,000 FULL. Only re-creating the ring recovers, which loses its contents.
**Fix:** needs RingBuf. Options: a producer heartbeat/pid per slot so the consumer can skip a slot claimed by a dead pid after a timeout; or per-producer SPSC rings (a dead producer then blocks only itself); or a writer watchdog that reports "slot N stuck for T ms" and resets the ring. RBLog-fixed **does not** fix this; it is documented, and the test is kept as a regression marker.

### 2.4 [High] `RBLogClose` / `RBWriterClose` can close another file in the process
RingBuf C3: `Attach_*` writes its fd number into the **shared** header, and `Del_*` closes whatever number is stored there. With N applications and one writer attached, each `RBLogClose()` closes the fd number of the last attacher, which in *this* process may be its own log file, a socket or a DB connection. Its own fd leaks.
**Fix (RBLog-fixed, `RBLogAttach.h`):** read our fd right after attaching, then `munmap` and `close` it ourselves instead of calling `Del_MpscRingBuf`. A tiny race remains if two processes attach at the same instant; the real fix belongs in RingBuf (do not store per-process fds in shared memory).

### 2.5 [High] Consumer thread migration corrupts the ring, causing a hang, loss and disorder
RingBuf C2: the MPSC consumer's position (`local_tail`) is cached per OS thread. RBLog's public API makes migration natural: `RBWriterTryWrite()` runs on the caller's thread, and `RBWriterStart()` runs on a new thread. A typical "poll, start the thread, stop it, do a final flush from main" sequence (`t_migrate`) gave: **process hung** (killed after 30 s), **25,023/200,000 lost**, order violated. When main resumes with its stale tail it reads the wrong slots, and the producer then spins on FULL forever.
**Fix (RBLog-fixed):** the writer records the first thread that consumes. `RBWriterTryWrite` from any other thread, or while the worker runs, returns `-1`. `RBWriterStart` after `TryWrite` was used returns `-1`. The worker thread does the **final drain itself** before exiting, so callers never need a "flush from main". Result: 200,000/200,000, in order.

### 2.6 [High] `RBLogOpen` / `RBWriterOpen` crash (SIGBUS) if the ring does not exist yet
RingBuf H1: `Attach_MpscRingBuf` opens with `O_CREAT`, maps a 0-byte file and reads its header, so the process dies with SIGBUS (exit 135). It also leaves an empty file, which makes a later `RBcreator` race or confusion more likely. Any application started before `RBcreator` crashes at its first line of code.
**Fix:** `stat()` first; require size ≥ header and `== totalSize_`; validate `objNum`. Returns `RBLOG_E_ATTACH (-10)`.

### 2.7 [Medium] Path traversal through the log name
`RBLogWriter.c:55-67`. The 32-byte `LogName` comes from shared memory (any producer) and is used in the path: `"%s/%s.rlog"`. `"../escaped"` wrote `escaped.rlog` **outside** the log directory (reproduced). A name like `../../home/user/.bashrc` (truncated at 32) lets any process with write access to the ring create or append files wherever the writer daemon has permission. This matters when the writer runs as a different user.
**Fix:** keep `[A-Za-z0-9._-]`, map other bytes to `_`, never start with `.`.

### 2.8 [Medium] Shutdown: `pthread_join` inside a signal handler; plain-`bool` stop flag
* NuDaemon runs the registered callback **inside the signal handler** (`NuDaemon.c: SignalHdlr → CB_OnSignal`). `LogWriter_main.c` and `TestWriter.c` call `RBWriterStop()` there, which calls `pthread_kill(thd, 0)` (a no-op) and **`pthread_join`**. That is not async-signal-safe: if the signal lands on the worker thread, it joins itself (EDEADLK); if it lands while the main thread holds a stdio or malloc lock, it can deadlock.
* `alive` is a plain `bool` written by one thread and read by another: a data race (UB). The compiler may hoist the load.
* `LogWriter_main` never calls `RBWriterClose`, so files are closed by `exit()` while the worker may still be writing.

**Fix:** handlers only set a `sig_atomic_t` flag; `main` calls `RBWriterStop()` (atomic flag, join, final drain) and `RBWriterClose()`.

### 2.9 [Medium] Writer throughput and latency
* The worker sleeps `usleep(slpUs)` after **every** drain, even when it just drained thousands of records. RBLog-fixed sleeps only when the ring was empty, which is the single biggest reason it keeps up (§2.1).
* `fflush` every 10 records per file (`unflushCnt >= 10`) plus a flush of *all* files after every drain gives roughly one `write(2)` per 10 lines. RBLog-fixed flushes once per batch of up to 4,096 records, which bounds latency and makes far fewer syscalls.
* Writer drain rate measured on a pre-filled 65,536-slot ring: about 4M records/s (16 ms). It is not the limit once the sleep logic is fixed.
* `findItem` does a linear `memcmp` scan per record. That is fine for a few names; use a small hash table if there are many.

### 2.10 [Medium] Timestamps hard-coded to UTC+8, no date
`NuTimeToStr` computes `(tv_sec + 8h) % 1 day`. On any host not in UTC+8 the times are wrong: the test container at 08:19 UTC logged `16:19`. Lines carry **no date**, so `a+`-appended files that span days are ambiguous, and nothing rotates them.
**Fix (RBLog-fixed):** `localtime_r`, cached per second (same cost), honours `TZ`. Recommended next steps: add the date, and rotate by day or size.

### 2.11 [Low] Resource leaks and error paths
* `RBLogOpen`: `log` leaks if attach fails. `RBWriterOpen`: `lw`/`logBasePath` leak on failure; `base_vector_init` runs before the failure exit; `strlen(logPath)` runs before the NULL check.
* `rbItemNew`: on `NuFStreamOpen` failure, `item->logFile` is uninitialised when `rbItemFree` checks it. `rbItemFree` never `free()`s the item, so every item leaks at close.
* `rbWriterWkCb` returns `-10` when the file cannot be opened. That ends the drain loop, and the record is already consumed, so it is lost and the loop stops early.
* `NuFStreamWriteN` compares `size_t` with `EOF`, so write errors (disk full) are never reported.

All fixed in RBLog-fixed except the NuLib one.

### 2.12 [Low] Other
* 32-byte name truncation: two names sharing the first 32 chars **merge into one file** (reproduced). Trailing spaces are trimmed, so `"app"` and `"app   "` merge as well. Both versions behave this way (it is a format limit); document it or reject names longer than 32.
* `RBLog.h` relies on NuUtil.h for `<stdarg.h>`, `<string.h>`, `<sys/time.h>`, `alloca`. RBLog-fixed includes them itself.
* Every `RB*` call does an `alloca(bufLen)` (1 KB+) and a full copy into the ring. RingBuf has no MPSC "reserve/commit" API; adding one would let RBLog `vsnprintf` straight into the slot (saving one memcpy of the message). The bigger producer cost is `vsnprintf` itself (about 500 ns).
* `RBLogEnableDebug` and `setLvl` are not atomic. That is fine if set at start-up.

---

## 3. RBLog-fixed: what changed

Same API, same record layout, same file format (except the time zone). Writers and producers from v1.0 and the fixed version can be mixed, apart from the new return types.

| File | Change |
|---|---|
| `src/RBLog.h` | Bounded wait on FULL (`fullWaitUs`, default 200 µs), unlimited retry on CONTENTION/FALSE_FULL, drop and truncation counters, in-log drop notices, length clamp, negative `vsnprintf` handled, explicit includes, error-code constants. |
| `src/RBLog.c` | Safe attach (no SIGBUS, no stray file, validates size), slot-size check, own fd/munmap on close (C3 workaround), frees on all error paths, `RBLogSetFullWaitUs`, `RBLogDropped`, `RBLogTruncated`. |
| `src/RBLogAttach.h` (new) | Safe attach/detach helpers. Uses `RingBuf_private.h` for `objSize_` until RingBuf exposes a getter. |
| `src/RBLogWriter.c` | Consumer-thread ownership guard; worker sleeps only when idle and does the final drain itself; atomic `alive`; batch flush (≤ 4096); name sanitising; `MsgLen` clamp + NUL stop + forced newline; local-time timestamps; leak fixes; open-failure records keep the drain going. |
| `src/RBLogWriter.h` | `RBWriterTryWrite`/`RBWriterStart` now return `int` (documented −1 cases); `RBWriterStop` documented as not signal-safe. |
| `writer/LogWriter_main.c`, `test/TestWriter.c` | Signal handlers only set a `sig_atomic_t` flag; `main` stops, drains and closes. |

Producer cost went from 532 to 486 ns/call; the difference is within noise, so the fixes cost nothing measurable.

---

## 4. A more efficient design (beyond the fixes)

If you are willing to change RingBuf too, these give the largest gains, in order:

1. **Variable-length records** in a byte ring (`[len|hdr|payload]`, reserve/commit). Typical log lines are 50–150 bytes, but every v1.0 record takes a 1,088-byte slot, so a 4 MB ring holds 4,096 lines. A byte ring holds about 30–60k in the same memory, which directly removes the FULL drops in §2.1. It also removes the `logMaxLen` ceiling.
2. **Reserve/commit on the producer** (`p = Reserve(len); vsnprintf(p); Commit()`): one copy fewer, no `alloca`.
3. **Per-thread (or per-process) SPSC rings plus one writer** draining them round-robin. No CAS on a shared `head_`, no false sharing between producers, and a crashed producer stalls only its own ring (fixes §2.3). The writer is the only consumer of each ring, which satisfies RingBuf's thread binding naturally.
4. **Wake-up instead of polling:** a futex or eventfd "doorbell" that the producer rings only when the ring goes from empty to non-empty. The writer sleeps when idle (0% CPU) and wakes within µs, instead of the `usleep(100)` trade-off between CPU and latency.
5. **Deferred formatting** (binary logging): push the format pointer and raw arguments, and let the writer call `vsnprintf`. This moves the roughly 500 ns `vsnprintf` cost off the hot path. It only works within one binary, or with a format-string registry for cross-process use.
6. Writer: `writev()` batches; date-based rotation; one cached time string per second (done).

---

## 5. Things that still need RingBuf changes

* §2.3 crashed-producer stall (RingBuf M4)
* C3 fd in shared header: worked around, but the race remains
* C1 stale TLS cache if a ring is re-created at the same address in a long-running process (for example, the writer re-opening after `RBcreator` recreates the file)
* H2/H3: attach validation (magic, type, version) in RingBuf itself
* A public `ObjSize_MpscRingBuf()` so that `RBLogAttach.h` no longer needs the private header

---

## 6. How to reproduce

```bash
scripts/build_all.sh        # builds NuUtil, RingBuf, RBLog, RBLog-fixed with their own Makefiles
scripts/run_rblog_tests.sh  # -> results/rblog_tests.txt (about 2 minutes)
```
The test sources are in `tests/rblog/`: `t_drops.c`, `t_long.c`, `t_name.c`, `t_open.c`, `t_stall.c`, `t_migrate.c`, `t_lat.c`. The upstream `TestLog` is run as well.
