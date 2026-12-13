#!/bin/sh
# Memory benchmark (Linux and macOS): runs the demo under hotswap, reloads
# game.c N times, and prints after each reload what the process holds.
#
# Columns: reload number, resident memory (KB), threads, patches mapped, disk
# used by the agent's work directory (KB), jumps written, total reload time
# (ms), patch step (ms).
#
# usage: memory.sh <path to the hotswap launcher> <hotpatch/ source directory> [N]
#   from hotpatch/:  tests/bench/memory.sh build/hotswap . 40
#
# Linux x86-64 from macOS, in the test image built by tests/docker/test.sh:
#   docker run --rm --platform linux/amd64 -v "$PWD/hotpatch:/src:ro" hotswap-dev:linux-amd64 \
#     sh -c "cmake -S /src -B /tmp/b >/dev/null && cmake --build /tmp/b >/dev/null && /src/tests/bench/memory.sh /tmp/b/hotswap /src"
set -eu

if [ $# -lt 2 ]; then
    echo "usage: $0 <path to the hotswap launcher> <hotpatch/ source directory> [N]" >&2
    echo "example (from hotpatch/): $0 build/hotswap . 40" >&2
    exit 2
fi

LAUNCHER=$1
SRC=$(cd "$2" && pwd)
N=${3:-40}
OS=$(uname -s)

# Platform-specific probes. Each takes the PID.
case "$OS" in
Linux)
    LIB_SUFFIX=so
    rss_kb() { awk '/VmRSS/{print $2}' "/proc/$1/status"; }
    thread_count() { awk '/Threads/{print $2}' "/proc/$1/status"; }
    mapped_files() { cat "/proc/$1/maps"; }
    ;;
Darwin)
    LIB_SUFFIX=dylib
    rss_kb() { ps -o rss= -p "$1" | tr -d ' '; }
    thread_count() { ps -M -p "$1" | tail -n +2 | wc -l | tr -d ' '; }
    mapped_files() { lsof -p "$1" 2>/dev/null; }
    ;;
*)
    echo "$0: unsupported system: $OS" >&2
    exit 2
    ;;
esac

WORK=$(mktemp -d)
PID=""
cleanup() {
    [ -n "$PID" ] && kill "$PID" 2>/dev/null && wait "$PID" 2>/dev/null || true
    rm -rf "$WORK"
}
trap cleanup EXIT

cp -R "$SRC/tests/demo" "$WORK/demo"
perl -pi -e 's/Bonjour v\d+/Bonjour v0/' "$WORK/demo/game.c"
cmake -S "$WORK/demo" -B "$WORK/build" -DHOTSWAP_CMAKE_DIR="$SRC/cmake" >/dev/null
cmake --build "$WORK/build" >/dev/null

OUT=$WORK/out.log
"$LAUNCHER" -p "$WORK/build/compile_commands.json" -- "$WORK/build/demo" >"$OUT" 2>&1 &
PID=$!
until grep -q "Bonjour v0" "$OUT"; do
    kill -0 "$PID" 2>/dev/null || { echo "FAILED: the demo did not start"; cat "$OUT"; exit 1; }
    sleep 0.1
done
sleep 1
# The agent works in std::filesystem::temp_directory_path(), i.e. $TMPDIR.
TMP=${TMPDIR:-/tmp}
DIR=${TMP%/}/hotswap-$PID

sample() { # sample <reload number>
    rss=$(rss_kb "$PID")
    threads=$(thread_count "$PID")
    patches=$(mapped_files "$PID" | grep -o "hotswap-$PID/lib[^ ]*\.$LIB_SUFFIX" | sort -u | wc -l | tr -d ' ')
    disk=$(du -sk "$DIR" 2>/dev/null | cut -f1 || echo 0)
    line=$(grep "rechargé (v$1)" "$OUT" | tail -n 1 || true)
    jumps=$(echo "$line" | sed -n 's/.*, \([0-9]*\) saut.*/\1/p')
    total=$(echo "$line" | sed -n 's/.*total \([0-9]*\) ms.*/\1/p')
    patch=$(echo "$line" | sed -n 's/.*patch \([0-9.]*\) ms.*/\1/p')
    echo "$1 $rss $threads $patches ${disk:-0} ${jumps:-0} ${total:-0} ${patch:-0}"
}

echo "# $OS $(uname -m), $N reloads"
echo "reload rss_kb threads patches disk_kb jumps total_ms patch_ms"
sample 0
i=1
while [ "$i" -le "$N" ]; do
    perl -pi -e "s/Bonjour v\\d+/Bonjour v$i/" "$WORK/demo/game.c"
    t=0
    until grep -q "rechargé (v$i)" "$OUT"; do
        t=$((t + 1))
        if [ $t -gt 300 ] || ! kill -0 "$PID" 2>/dev/null; then
            echo "FAILED: reload $i was not applied"
            tail -n 5 "$OUT"
            exit 1
        fi
        sleep 0.1
    done
    sleep 0.3
    sample "$i"
    i=$((i + 1))
done

if [ "$(grep -c 'frame   1\]' "$OUT")" -ne 1 ]; then
    echo "FAILED: the program restarted"
    exit 1
fi
echo "OK: $N reloads, program never restarted."
