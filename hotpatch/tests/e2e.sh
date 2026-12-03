#!/bin/sh
# Test de bout en bout : lance la démo sous hotswap, modifie game.c deux fois
# pendant qu'elle tourne, et vérifie que le nouveau code s'exécute sans
# redémarrage et sans perdre l'état.
#
# usage : e2e.sh <chemin du lanceur hotswap> <dossier source de hotpatch/>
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
# Point de départ connu, quelles que soient les modifications faites à la démo en l'essayant.
perl -pi -e 's/Bonjour v\d+/Bonjour v1/; s/return \d+;/return 1;/' "$WORK/demo/game.c"
cmake -S "$WORK/demo" -B "$WORK/build" -DHOTSWAP_CMAKE_DIR="$SRC/cmake" >/dev/null
cmake --build "$WORK/build" >/dev/null

OUT=$WORK/out.log
"$LAUNCHER" -p "$WORK/build/compile_commands.json" -- "$WORK/build/demo" >"$OUT" 2>&1 &
PID=$!

wait_for() { # wait_for <texte> <description>
    i=0
    while ! grep -q "$1" "$OUT"; do
        i=$((i + 1))
        if [ $i -gt 150 ] || ! kill -0 "$PID" 2>/dev/null; then
            echo "ÉCHEC : $2"
            echo "----- sortie -----"
            cat "$OUT"
            exit 1
        fi
        sleep 0.1
    done
}

wait_for "surveillance de" "l'agent n'a pas démarré"
wait_for "frame   3" "la démo ne tourne pas"

sleep 1 # mtime à la seconde près sur certains systèmes de fichiers
perl -pi -e 's/Bonjour v1/Bonjour v2/; s/return 1;/return 10;/' "$WORK/demo/game.c"
wait_for "Bonjour v2" "le premier patch n'a pas été appliqué"

sleep 1
perl -pi -e 's/Bonjour v2/Bonjour v3/' "$WORK/demo/game.c"
wait_for "Bonjour v3" "le second patch n'a pas été appliqué"
sleep 0.5

# L'état (frame, score) doit avoir continué, pas être reparti de zéro.
if [ "$(grep -c 'frame   1\]' "$OUT")" -ne 1 ]; then
    echo "ÉCHEC : le programme a redémarré ou l'état a été perdu"
    cat "$OUT"
    exit 1
fi
# Après le patch, chaque tick rapporte 10 points au lieu de 1.
last=$(grep 'Bonjour v3' "$OUT" | tail -n 2)
s1=$(echo "$last" | head -n 1 | sed 's/.*score= *\([0-9]*\).*/\1/')
s2=$(echo "$last" | tail -n 1 | sed 's/.*score= *\([0-9]*\).*/\1/')
if [ $((s2 - s1)) -ne 10 ]; then
    echo "ÉCHEC : le nouveau code de points() n'est pas utilisé ($s1 → $s2)"
    cat "$OUT"
    exit 1
fi

grep '\[hotswap\]' "$OUT"
echo "OK : 2 patchs appliqués à chaud, état conservé."
