#!/usr/bin/env bash
# RingBuf test suite: stress (release/TSan/ASan), bug reproducers, upstream tests.
# Run scripts/build_all.sh first. Output: results/ringbuf_tests.txt
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
WS=$ROOT/build/ws
B=$ROOT/build/rbtest; mkdir -p "$B"
OUT=$ROOT/results/ringbuf_tests.txt; mkdir -p "$ROOT/results"
T=$ROOT/tests/ringbuf
INC="-I$ROOT/upstream/RingBuf/src"
REL=$WS/RingBuf/bin/static/libRingBuf.a
exec > >(tee "$OUT") 2>&1

echo "# RingBuf test results"
echo "# $(date -u '+%Y-%m-%d %H:%M UTC') | $(uname -srm) | $(nproc) CPUs | $(gcc --version | head -1)"
echo

echo "## 1. Stress: exactly-once, corruption, per-producer FIFO (tests/ringbuf/stress.c)"
echo "# args: type(0 SPSC,1 MPSC,2 MPMC,3 BLOCK) producers consumers N capacity"
gcc -O2 -g $INC "$T/stress.c" "$REL" -lpthread -lm -o "$B/stress"
gcc -O1 -g -fsanitize=thread $INC "$T/stress.c" "$ROOT/build/san/tsan/libRingBuf.a" -lpthread -lm -o "$B/stress_tsan"
gcc -O1 -g -fsanitize=address,undefined $INC "$T/stress.c" "$ROOT/build/san/asan/libRingBuf.a" -lpthread -lm -o "$B/stress_asan"
echo "### release (-O2)"
for a in "0 1 1 3000000 4" "1 4 1 1000000 4" "2 4 1 1000000 2" "2 4 4 1000000 4" "3 4 1 300000 4" \
         "0 1 1 3000000 1024" "1 4 1 1000000 1024" "2 4 4 1000000 1024"; do
    timeout 120 "$B/stress" $a || echo "FAILED/TIMEOUT: $a"
done
echo "### BLOCK 4p4c: expected to hang - idle consumers block in Pop_BlockRingBuf forever (no timeout/close API)"
timeout 10 "$B/stress" 3 4 4 100000 4; rc=$?; [ $rc = 124 ] && echo "HANG confirmed (killed by timeout after 10 s)" || echo "exit=$rc"
echo "### ThreadSanitizer"
for a in "0 1 1 200000 4" "1 3 1 100000 4" "2 3 3 100000 4"; do
    timeout 300 "$B/stress_tsan" $a > "$B/tsan.out" 2>&1; grep -E "^(SPSC|MPSC|MPMC)" "$B/tsan.out"; echo "   TSan reports: $(grep -c 'WARNING: ThreadSanitizer' "$B/tsan.out")"
done
echo "### AddressSanitizer + UBSan"
for a in "0 1 1 300000 4" "1 3 1 200000 4" "2 3 3 200000 4" "3 3 1 100000 4"; do
    timeout 300 "$B/stress_asan" $a > "$B/asan.out" 2>&1; grep -E "^(SPSC|MPSC|MPMC|BLOCK)" "$B/asan.out"; echo "   sanitizer reports: $(grep -cE 'ERROR: AddressSanitizer|runtime error' "$B/asan.out")"
done
echo

echo "## 2. Bug reproducers (see REPORT_RingBuf.md for IDs)"
for e in e1b_reuse e2_handoff e3_attach e4b_fd e6_errno hp; do
    gcc -O2 -g -w -D_GNU_SOURCE $INC "$T/$e.c" "$REL" -lpthread -lm -o "$B/$e"
done
echo "### C1 stale thread-local cache after ring re-created at same address (e1b_reuse)"; "$B/e1b_reuse"
echo "### C2 SPSC producer role handed between threads (e2_handoff)"; "$B/e2_handoff"
echo "### C3 fd stored in shared header, Del closes another fd (e4b_fd)"; "$B/e4b_fd" "$B/e4b.shm"
echo "### H1 Attach on missing file (e3_attach)"; "$B/e3_attach" "$B/missing.shm"; echo "exit=$? (135 = SIGBUS)"
echo "### M1 positive errno / H3 wrong-type attach (e6_errno)"; ( cd "$B" && ./e6_errno )
echo "### M6 MAP_HUGETLB on memfd and non-hugetlbfs file (hp)"; ( cd "$B" && ./hp )
echo "### M8 -DDEBUG in user code hides Push_* prototypes (d.c)"; gcc -DDEBUG=1 $INC -c "$T/d.c" -o /dev/null 2>&1 | grep -m1 -E "warning|error"
echo "### W2 wrapper: Push(const Obj&) (w1.cpp -DCONSTPUSH)"
g++ -std=c++17 $INC -I"$ROOT/upstream/RingBuf/cpp" -DCONSTPUSH "$T/w1.cpp" "$REL" -o "$B/w1c" 2>&1 | grep -m1 error || echo "compiled"
echo "### W1 wrapper: Push(std::string) (w1.cpp -DSTRPUSH)"
g++ -std=c++17 -g $INC -I"$ROOT/upstream/RingBuf/cpp" -DSTRPUSH "$T/w1.cpp" "$REL" -o "$B/w1s" && { "$B/w1s"; echo "exit=$? (134 = abort)"; }
echo

echo "## 3. Upstream tests"
echo "### RBcreator/test.sh x 100"
fail=0; for i in $(seq 100); do o=$(cd "$WS/RingBuf/RBcreator" && bash test.sh 2>&1); echo "$o" | grep -q "empty\|rror" && fail=$((fail+1)); done; echo "runs with an error/empty pop: $fail/100"
echo "### RBcreator argument handling"
"$WS/RingBuf/RBcreator/RBcreator" --BufType SPSC --ObjNum 6 --ObjSize 64 --shmPath "$B/x6"; echo "exit=$? (non-power-of-two)"
"$WS/RingBuf/RBcreator/RBcreator" --BufType SPSC --ObjNum 2>/dev/null; echo "exit=$? (missing value; 139 = SIGSEGV)"
echo "### test/cpp (wrapper exercise; contains no assertions)"
( cd "$WS/RingBuf/test/cpp" && timeout 120 ./test >/dev/null 2>&1; echo "release exit=$?" )
( cd "$WS/RingBuf/test/cpp" && timeout 120 ./test_asan > "$B/cpp_asan.out" 2>&1; echo "ASan exit=$?"; grep -m1 "ERROR: AddressSanitizer" "$B/cpp_asan.out"; grep -m1 -E "#4 .*main.cpp" "$B/cpp_asan.out" )
echo "### test/c producer/consumer in integrity mode (separate processes over shared memory)"
for a in "SPSC 1" "MPSC 1" "MPMC 3" "MPMC 1" "BLOCK 3" "BLOCK 1"; do "$T/upstream_ctest.sh" "$ROOT" $a 100000; done
"$T/upstream_ctest.sh" "$ROOT" SPSC 1 2000 negative
echo
echo "# done"
