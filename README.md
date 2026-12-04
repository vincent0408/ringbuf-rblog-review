# RingBuf + RBLog: review, tests and fixes

An independent code review of **RingBuf**, a low-latency C ring buffer (SPSC / MPSC / MPMC / blocking, in-process or across processes over shared memory), and **RBLog**, a multi-process logger built on its MPSC ring. Everything here is **compiled and tested**: each finding has a program that reproduces it, and the results come from running the scripts in this repo.

| Document | Contents |
|---|---|
| [`REPORT_RingBuf.md`](REPORT_RingBuf.md) | Purpose; per-algorithm correctness analysis; 28 findings (3 critical) with location, scenario, evidence and fix; optimisations; C++ wrapper review; build and upstream-test results |
| [`REPORT_RBLog.md`](REPORT_RBLog.md) | How RBLog uses RingBuf; 12 findings; before/after measurements; the fixed implementation; a faster design |
| [`results/ringbuf_tests.txt`](results/ringbuf_tests.txt) | Raw output of `scripts/run_ringbuf_tests.sh` |
| [`results/rblog_tests.txt`](results/rblog_tests.txt) | Raw output of `scripts/run_rblog_tests.sh` (original vs fixed, same tests) |
| [`results/build.txt`](results/build.txt) | Raw output of `scripts/build_all.sh` |

## Headline results

**RingBuf**
* The core algorithms are **correct**: about 15M messages across all four ring types, capacities 2–1024, gave 0 lost, 0 duplicated, 0 corrupted and 0 FIFO violations. ThreadSanitizer and ASan/UBSan are clean. The upstream producer/consumer test, run in integrity mode across processes, shows 0 errors (and a negative control proves the check is live).
* The bugs are around the core:
  * the thread-local index cache binds a role to an OS thread and a pointer address. A re-created ring or a role hand-off between threads **silently loses or invents messages** (C1, C2).
  * `Del_*` **closes another file descriptor** in the process, because each process's fd is stored in shared memory (C3).
  * `Attach_*` crashes with SIGBUS on a missing file, fails when the creator passed flag 0, and accepts the wrong ring type.
  * The Block ring has no shutdown or timeout, and RBcreator destroys its shared mutex.
  * Get functions can return positive errno values.
* Upstream tests: `test/cpp`'s Makefile cannot build it, and the test itself has a use-after-free (double destructor). The C test suite checks nothing by default.

**RBLog**

| | RBLog v1.0 | RBLog-fixed |
|---|---|---|
| Upstream `TestLog` ×3 processes (360k msgs) | 42–81% delivered, drops silent | **100%** |
| 4 threads × 100k | 46.6% delivered | **99.85%**, drops counted and logged |
| Over-long message | dropped; stack over-read with a bigger slot (ASan) | truncated |
| Log name `../x` | written outside the log dir | sanitised |
| Ring not created yet | SIGBUS crash | error `-10` |
| Consumer moved between threads | hang + 12% loss | guarded, 100% in order |
| Crashed producer | all logging stops forever | same (needs a RingBuf change, documented) |

## Layout

```
upstream/        unmodified sources: RingBuf, RBLog (v1.0.0), NuLib (v1.4.0)
RBLog-fixed/     changed RBLog files only (+ RBLog-fixes.patch against upstream/RBLog)
tests/ringbuf/   stress harness + one reproducer per RingBuf finding + upstream test/c runner
tests/rblog/     RBLog scenario tests (drops, long messages, names, open, crash, migration, latency)
scripts/         build_all.sh, run_ringbuf_tests.sh, run_rblog_tests.sh
results/         captured output of the scripts
```

## Reproduce

Requirements: Linux x86-64, gcc/g++ with C11/C++17, make, and `/dev/shm`. A machine with ≥ 4 cores is recommended for the concurrency tests.

```bash
scripts/build_all.sh          # NuUtil, RingBuf (static/dynamic/debug/TSan/ASan), RBcreator, RBLog, RBLog-fixed
scripts/run_ringbuf_tests.sh  # about 4 min -> results/ringbuf_tests.txt
scripts/run_rblog_tests.sh    # about 2 min -> results/rblog_tests.txt
```

`build_all.sh` copies `upstream/` into `build/ws/` using the sibling layout the projects' Makefiles expect (`../../NuLib`, `../../RingBuf`) and builds with **those Makefiles**. Only `test/cpp` needs its own command line, because its Makefile links NuUtil from `~/workspace` and misses the wrapper's include path. Delete `build/` to rebuild.

Notes:
* Numbers under contention (drop rates, latency) depend on the machine and its load. The results here are from a 4-vCPU cloud VM. Correctness results (0 vs non-0) are deterministic.
* Some reproducers are *meant* to crash (SIGBUS, SIGSEGV, abort) or hang (killed by `timeout`). The scripts print the exit code and what it means.
* `upstream/*/.gitignore` files are kept as shipped. `upstream/RingBuf/.gitignore` contains `*x*` and `*y*` patterns (see the report), so the upstream tree was added with `git add -f`.
