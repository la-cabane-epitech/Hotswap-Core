#!/bin/sh
# End-to-end test: runs the demo under hotswap, modifies game.c twice, then the
# header config.h, while it runs, and checks that the new code executes without
# a restart and without losing state.
#
# usage: e2e.sh <path to the hotswap launcher> <hotpatch/ source directory>
set -eu

LAUNCHER=$1
SRC=$2
WORK=$(mktemp -d)
PID=""
cleanup() {
    [ -n "$PID" ] && kill "$PID" 2>/dev/null || true
    rm -rf "$WORK"
}
trap cleanup EXIT

cp -R "$SRC/tests/demo" "$WORK/demo"
# Known starting point, whatever changes were made to the demo while trying it.
perl -pi -e 's/Bonjour v\d+/Bonjour v1/; s/return \d+;/return 1;/' "$WORK/demo/game.c"
perl -pi -e 's/niveau \d+/niveau 1/' "$WORK/demo/config.h"
cmake -S "$WORK/demo" -B "$WORK/build" -DHOTSWAP_CMAKE_DIR="$SRC/cmake" >/dev/null
cmake --build "$WORK/build" >/dev/null

OUT=$WORK/out.log
"$LAUNCHER" -p "$WORK/build/compile_commands.json" -- "$WORK/build/demo" >"$OUT" 2>&1 &
PID=$!

wait_for() { # wait_for <text> <description>
    i=0
    while ! grep -q "$1" "$OUT"; do
        i=$((i + 1))
        if [ $i -gt 150 ] || ! kill -0 "$PID" 2>/dev/null; then
            echo "FAILED: $2"
            echo "----- output -----"
            cat "$OUT"
            exit 1
        fi
        sleep 0.1
    done
}

wait_for "surveillance de" "the agent did not start"
wait_for "en-tête(s) surveillé(s)" "the headers were not analyzed"
wait_for "frame   3" "the demo is not running"

sleep 1 # mtime has one-second resolution on some file systems
perl -pi -e 's/Bonjour v1/Bonjour v2/; s/return 1;/return 10;/' "$WORK/demo/game.c"
wait_for "Bonjour v2" "the first patch was not applied"

sleep 1
perl -pi -e 's/Bonjour v2/Bonjour v3/' "$WORK/demo/game.c"
wait_for "Bonjour v3" "the second patch was not applied"

# Only the header changes: game.c, which includes it, must be recompiled.
sleep 1
perl -pi -e 's/niveau 1/niveau 2/' "$WORK/demo/config.h"
wait_for "Bonjour v3 (niveau 2)" "the header change was not applied"
if ! grep -q "game.c rechargé (v3, config.h modifié)" "$OUT"; then
    echo "FAILED: the reload was not attributed to config.h"
    cat "$OUT"
    exit 1
fi
sleep 0.5

# State (frame, score) must have carried on, not restarted from zero.
if [ "$(grep -c 'frame   1\]' "$OUT")" -ne 1 ]; then
    echo "FAILED: the program restarted or its state was lost"
    cat "$OUT"
    exit 1
fi
# After the patch, each tick scores 10 points instead of 1.
last=$(grep 'Bonjour v3' "$OUT" | tail -n 2)
s1=$(echo "$last" | head -n 1 | sed 's/.*score= *\([0-9]*\).*/\1/')
s2=$(echo "$last" | tail -n 1 | sed 's/.*score= *\([0-9]*\).*/\1/')
if [ $((s2 - s1)) -ne 10 ]; then
    echo "FAILED: the new points() code is not used ($s1 → $s2)"
    cat "$OUT"
    exit 1
fi

grep '\[hotswap\]' "$OUT"
echo "OK: 3 patches hot-applied (one from a header), state preserved."
