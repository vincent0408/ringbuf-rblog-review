#!/usr/bin/env bash
# Build NuLib (NuUtil), RingBuf, RBLog (original) and RBLog-fixed with the
# projects' own Makefiles, plus the extra library variants the tests need.
#
# Layout created (the projects' Makefiles expect NuLib/RingBuf/RBLog as siblings):
#   build/ws/NuLib  build/ws/RingBuf  build/ws/RingBufDbg  build/ws/RBLog  build/ws/RBLog-fixed
#   build/san/{tsan,asan}/libRingBuf.a
#
# Usage: scripts/build_all.sh            (build/ must not exist yet)
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
WS=$ROOT/build/ws
LOG=$ROOT/build/logs
if [ -e "$ROOT/build" ]; then
    echo "build/ already exists; remove it first (rm -r build)" >&2
    exit 1
fi
mkdir -p "$WS" "$LOG" "$ROOT/build/san/tsan" "$ROOT/build/san/asan"

step() { echo "== $*"; }
run() { # run <logname> <dir> <cmd...>
    local name=$1 dir=$2; shift 2
    if (cd "$dir" && "$@") >"$LOG/$name.log" 2>&1; then
        echo "   ok   ($name, warnings: $(grep -c 'warning:' "$LOG/$name.log" || true))"
    else
        echo "   FAIL ($name) - see build/logs/$name.log"; tail -20 "$LOG/$name.log"; exit 1
    fi
}

cp -r "$ROOT/upstream/NuLib" "$WS/NuLib"
cp -r "$ROOT/upstream/RingBuf" "$WS/RingBuf"
cp -r "$ROOT/upstream/RingBuf" "$WS/RingBufDbg"
cp -r "$ROOT/upstream/RBLog" "$WS/RBLog"
cp -r "$ROOT/upstream/RBLog" "$WS/RBLog-fixed"
cp -r "$ROOT/RBLog-fixed/src" "$ROOT/RBLog-fixed/writer" "$ROOT/RBLog-fixed/test" "$WS/RBLog-fixed/"

step "NuLib / NuUtil (only part RBLog needs)"
run nulib_init "$WS/NuLib" make init
run nuutil "$WS/NuLib/NuUtil" make install

step "RingBuf (release, static) + RBcreator"
run ringbuf_release "$WS/RingBuf/src" make BUILD=release BUILD_TYPE=static install
run rbcreator "$WS/RingBuf/RBcreator" make all

step "RingBuf (release, dynamic) - build check only, separate copy"
cp -r "$ROOT/upstream/RingBuf" "$ROOT/build/RingBufDyn"
run ringbuf_dynamic "$ROOT/build/RingBufDyn/src" make BUILD=release BUILD_TYPE=dynamic install

step "RingBuf (debug, static) for test/c"
run ringbuf_debug "$WS/RingBufDbg/src" make BUILD=debug BUILD_TYPE=static install

step "RingBuf with ThreadSanitizer / AddressSanitizer+UBSan"
for f in "$ROOT"/upstream/RingBuf/src/*.c; do
    gcc -O1 -g -fsanitize=thread -D_GNU_SOURCE -c "$f" -o "$ROOT/build/san/tsan/$(basename "${f%.c}").o"
    gcc -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -D_GNU_SOURCE -c "$f" -o "$ROOT/build/san/asan/$(basename "${f%.c}").o"
done
ar rcs "$ROOT/build/san/tsan/libRingBuf.a" "$ROOT"/build/san/tsan/*.o
ar rcs "$ROOT/build/san/asan/libRingBuf.a" "$ROOT"/build/san/asan/*.o
echo "   ok"

for v in RBLog RBLog-fixed; do
    step "$v: library, writer, tests"
    run "${v}_src" "$WS/$v/src" make install
    run "${v}_writer" "$WS/$v/writer" make install
    run "${v}_test" "$WS/$v/test" make
done

step "test/cpp (upstream Makefile cannot build it: links NuUtil, misses -I../../cpp)"
run ringbuf_cpp_test "$WS/RingBuf/test/cpp" g++ -Wall -g -O2 -std=c++17 -D_GNU_SOURCE -I. -I../../include -I../../cpp main.cpp -L../../bin/static -lRingBuf -lpthread -o test
run ringbuf_cpp_test_asan "$WS/RingBuf/test/cpp" g++ -g -O1 -std=c++17 -fsanitize=address,undefined -D_GNU_SOURCE -I. -I../../include -I../../cpp main.cpp "$ROOT/build/san/asan/libRingBuf.a" -lpthread -o test_asan

echo "== build complete"
