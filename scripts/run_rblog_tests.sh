#!/usr/bin/env bash
# RBLog test suite, run against the ORIGINAL RBLog and RBLog-fixed with identical tests.
# Run scripts/build_all.sh first. Output: results/rblog_tests.txt
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
WS=$ROOT/build/ws
OUT=$ROOT/results/rblog_tests.txt; mkdir -p "$ROOT/results"
T=$ROOT/tests/rblog
RBC=$WS/RingBuf/RBcreator/RBcreator
exec > >(tee "$OUT") 2>&1

echo "# RBLog test results (original vs fixed)"
echo "# $(date -u '+%Y-%m-%d %H:%M UTC') | $(uname -srm) | $(nproc) CPUs | $(gcc --version | head -1)"
echo "# ring: MPSC created by RBcreator, ObjSize = CalSize -l 1024 = $("$WS/RBLog/bin/CalSize" -l 1024) unless noted; writer: <variant>/bin/RBLogWriter -i 100"

for V in RBLog RBLog-fixed; do
    B=$ROOT/build/rblogtest/$V; mkdir -p "$B"
    INC="-I$WS/$V/include -I$WS/RingBuf/include -I$WS/NuLib/include"
    LIBS="$WS/$V/lib/libRBLog.a $WS/RingBuf/bin/static/libRingBuf.a $WS/NuLib/bin/libNuUtil.a -lpthread -lm -lrt"
    WRITER=$WS/$V/bin/RBLogWriter
    for t in t_drops t_long t_name t_open t_stall t_migrate t_lat; do
        gcc -std=gnu11 -O2 -g -D_GNU_SOURCE $INC "$T/$t.c" $LIBS -o "$B/$t" || exit 1
    done
    gcc -std=gnu11 -O1 -g -fsanitize=address -fno-omit-frame-pointer -D_GNU_SOURCE $INC "$T/t_long.c" $LIBS -o "$B/t_long_asan"

    # case <name> <objnum> <objsize> <cmd...>: fresh ring + writer, run cmd, stop writer (SIGINT)
    case_run() {
        local n=$1 on=$2 os=$3; shift 3
        local d=$B/$n; mkdir -p "$d/log"
        "$RBC" --BufType MPSC --ObjNum "$on" --ObjSize "$os" --shmPath "$d/ring.shm" >/dev/null
        "$WRITER" -s "$d/ring.shm" -l "$d/log" -i 100 >/dev/null 2>&1 &
        local wp=$!; sleep 0.5
        "$@"
        sleep 1.5; kill -INT $wp; sleep 1.5
        kill -0 $wp 2>/dev/null && { echo "   (writer did not exit on SIGINT; killed)"; kill -9 $wp; }
        wait $wp 2>/dev/null
    }
    lines() { [ -f "$1" ] && wc -l < "$1" || echo 0; }

    echo; echo "=================================================================="
    echo "## $V"
    echo "=================================================================="

    echo "### upstream test/TestLog: 3 concurrent processes x 120,000 messages, ring 4096"
    d=$B/testlog; mkdir -p "$d/Data" "$d/Log"
    "$RBC" --BufType MPSC --ObjNum 4096 --ObjSize 1088 --shmPath "$d/Data/TestLogShm.dat" >/dev/null
    ( cd "$d" && exec "$WRITER" -s ./Data/TestLogShm.dat -l ./Log -i 100 >/dev/null 2>&1 ) & wp=$!; sleep 0.5
    ( cd "$d" && "$WS/$V/test/tmp/TestLog" P1 & cd "$d" && "$WS/$V/test/tmp/TestLog" P2 & cd "$d" && "$WS/$V/test/tmp/TestLog" P3 & wait )
    sleep 2; kill -INT $wp; wait $wp 2>/dev/null
    got=$(cat "$d"/Log/P*.rlog | grep -vc "dropped"); notes=$(cat "$d"/Log/P*.rlog | grep -c "dropped")
    echo "delivered $got / 360000 ($(awk "BEGIN{printf \"%.2f\", $got*100/360000}")%), drop-notice lines in log: $notes"
    R='^[0-9]{2}:[0-9]{2}:[0-9]{2}\.[0-9]{6} \[(MSG|ERR|DBG)\] (TestDebug [0-9]+|TestLog [0-9]+|TestErr [0-9]+|Test \[[0-2]\|[0-9]+\]|RBLog: [0-9]+ message\(s\) dropped \(ring full\))$'
    echo "malformed lines: $(cat "$d"/Log/P*.rlog | grep -cvE "$R")"

    echo "### drops by thread count (t_drops: threads x 100,000, return codes counted by caller), ring 4096"
    for nt in 1 2 4; do
        case_run drops$nt 4096 1088 "$B/t_drops" "$B/drops$nt/ring.shm" D $nt 100000
        echo "   lines in log: $(lines "$B/drops$nt/log/D.rlog")"
    done

    echo "### message length around logMaxLen=1024 (t_long)"
    case_run long 1024 1088 "$B/t_long" "$B/long/ring.shm" LONG
    awk '{printf "   logged line length=%d\n", length($0)}' "$B/long/log/LONG.rlog"
    echo "   NUL bytes in log file: $(tr -cd '\000' < "$B/long/log/LONG.rlog" | wc -c)"
    echo "### ring slot (4096) larger than logger expects (1088), ASan build of the producer"
    case_run long2 1024 4096 "$B/t_long_asan" "$B/long2/ring.shm" LONG > "$B/long2.out" 2>&1
    echo "   ASan reports: $(grep -c 'ERROR: AddressSanitizer' "$B/long2.out")  $(grep -m1 -o 'dynamic-stack-buffer-overflow' "$B/long2.out")"
    echo "### ring slot too small for logMaxLen (512 < 1088)"
    mkdir -p "$B/small"; "$RBC" --BufType MPSC --ObjNum 1024 --ObjSize 512 --shmPath "$B/small/ring.shm" >/dev/null
    "$B/t_long" "$B/small/ring.shm" X | head -2

    echo "### log names: '../escaped', two names sharing the first 32 chars, 'app' vs 'app   ' (t_name)"
    case_run name 1024 1088 "$B/t_name" "$B/name/ring.shm" "../escaped" "ServiceWithAVeryLongNameThatIsOver32_A" "ServiceWithAVeryLongNameThatIsOver32_B" "app" "app   "
    ( cd "$B/name" && find . -name "*.rlog" | sort | sed 's/^/   file: /' )

    echo "### RBLogOpen on a ring file that does not exist (t_open)"
    "$B/t_open" "$B/does_not_exist.shm"; echo "   exit=$? (135 = SIGBUS); empty file left behind: $([ -e "$B/does_not_exist.shm" ] && echo yes || echo no)"

    echo "### consumer moved between threads: TryWrite(main) -> Start/Stop(worker) -> TryWrite(main) (t_migrate, 200,000 msgs, ring 1024)"
    d=$B/migrate; mkdir -p "$d/log"; "$RBC" --BufType MPSC --ObjNum 1024 --ObjSize 1088 --shmPath "$d/ring.shm" >/dev/null
    timeout 30 "$B/t_migrate" "$d/ring.shm" "$d/log" 200000; rc=$?
    seqs=$(grep -a "seq" "$d/log/MIG.rlog" | awk '{print $NF}')
    echo "   exit=$rc $([ $rc = 124 ] && echo '(HUNG, killed after 30 s)')  seq lines=$(echo "$seqs" | grep -c .) unique=$(echo "$seqs" | sort -u | grep -c .) missing=$((200000 - $(echo "$seqs" | sort -u | grep -c .))) out_of_order=$(echo "$seqs" | awk '{if(NR>1 && $1+0<p) o++; p=$1+0} END{print o+0}')"

    echo "### producer crashed between claiming and publishing a slot (t_stall; RingBuf-level, not fixable in RBLog)"
    case_run stall 4096 1088 "$B/t_stall" "$B/stall/ring.shm" ST
    echo "   lines in log: $(lines "$B/stall/log/ST.rlog") (5 written before the crash)"

    echo "### producer cost per call (t_lat, 100,000 calls, no contention)"
    d=$B/lat; mkdir -p "$d"; "$RBC" --BufType MPSC --ObjNum 131072 --ObjSize 1088 --shmPath "$d/ring.shm" >/dev/null
    "$B/t_lat" "$d/ring.shm"
done
echo; echo "# done"
