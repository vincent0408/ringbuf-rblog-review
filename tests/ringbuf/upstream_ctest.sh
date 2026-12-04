#!/usr/bin/env bash
# Run upstream RingBuf test/c producer+consumer in INTEGRITY mode.
# usage: upstream_ctest.sh <ROOT> <SPSC|MPSC|MPMC|BLOCK> <n_consumers> <N> [negative]
#   negative: consumer expects a deliberately wrong value -> must report errors (proves check() is live)
# Changes to upstream common.h (copy only): TIME_TEST 0, ASSERT 0 (=> check() runs), no core binding,
# private shm paths, N as given. Upstream's own defaults check nothing (see report §12).
set -u
ROOT=$1; T=$2; NC=$3; NN=$4; NEG=${5:-}
D=$ROOT/upstream/RingBuf/test/c
W=$ROOT/build/ctest/${T}_${NC}c${NEG:+_neg}
mkdir -p "$W"; cp "$D"/*.c "$D"/common.h "$W"/
cd "$W"
for t in SPSC MPSC MPMC BLOCK; do v=0; [ "$t" = "$T" ] && v=1; sed -i "s/^#define $t [01]/#define $t $v/" common.h; done
sed -i "s/^#define TIME_TEST .*/#define TIME_TEST 0/; s/^#define ASSERT .*/#define ASSERT 0/; s/^#define BINDCORE .*/#define BINDCORE 0/; \
        s/^#define CON_THD_NUM .*/#define CON_THD_NUM $NC/; s/^#define PRO_START_CORE .*/#define PRO_START_CORE 0/; s/^#define CON_START_CORE .*/#define CON_START_CORE 20/; \
        s/^#define N .*/#define N $NN/; s|^#define SHM_PATH .*|#define SHM_PATH \"$W/ring.shm\"|; s|^#define SHM_TIME_ARR .*|#define SHM_TIME_ARR \"$W/time.shm\"|" common.h
[ -n "$NEG" ] && sed -i "s/(buf\[0\] + o->seq) \* PRIME/(buf[0] + o->seq + 1) * PRIME/" consumer.c
DBG=$ROOT/build/ws/RingBufDbg
for p in producer consumer; do gcc -w -g -O2 -DDEBUG -D_GNU_SOURCE -I. -I"$DBG/include" $p.c -L"$DBG/bin/static" -lRingBuf -lpthread -lm -o $p || exit 1; done
timeout 90 ./producer > prod.out 2>&1 &
PP=$!; sleep 1
timeout 60 ./consumer 2>&1 | grep -aE "comsumer got|magichead=|Invalid slot|RingBuf constructor" > cons.bad
CRC=${PIPESTATUS[0]}
[ -n "$NEG" ] && kill $PP 2>/dev/null   # consumer gave up early on purpose; producer would spin on FULL
wait $PP; PRC=$?
ERR=$(grep -c 'comsumer got\|magichead=' cons.bad)
printf "%-5s %dc N=%-7s %s producer_exit=%-3s consumer_exit=%-3s integrity_errors=%s\n" "$T" "$NC" "$NN" "${NEG:+[negative control]}" "$PRC" "$CRC" "$ERR"
