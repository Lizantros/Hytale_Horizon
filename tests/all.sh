#!/usr/bin/env bash
# Every check that needs neither a graphics card nor the game, at the same time. The output of those
# that fail is shown. Argument: a folder for it all, or none.
set -uo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
cd "$root" || exit 1
"$root/build.sh" > "$out/build.txt" 2>&1 || { cat "$out/build.txt"; exit 1; }
if grep -q 'warning:' "$out/build.txt"; then cat "$out/build.txt"; exit 1; fi
names=() processes=()
start() { # name, command
    "${@:2}" > "$out/$1.txt" 2>&1 &
    names+=("$1") processes+=($!)
}
start check tests/check.sh
start log tests/log.sh
start log-threads env SANITIZE=thread tests/log.sh
start ahead tests/ahead.sh
start world tests/world.sh
start world-threads env SANITIZE=thread tests/world.sh
start menu tests/menu.sh
start menu-canvas env CANVAS=1 tests/menu.sh
start looks tests/looks.sh
start packs tests/packs.sh
start generator tests/generator.sh
start place python3 tests/test_place.py
start install python3 tests/test_install.py
start shaders python3 tests/test_shaders.py
failed=0
finish() {
    for i in "${!names[@]}"; do
        if wait "${processes[i]}"; then echo "ok: ${names[i]}"
        else failed=$((failed + 1)); echo "FAIL: ${names[i]}"; tail -40 "$out/${names[i]}.txt"; fi
    done
    names=() processes=()
}
finish
# These expect the worker and the card to keep up, and get the processor to themselves.
start horizons tests/horizons.sh
start horizons-gl41 env HORIZON_GL41=1 tests/horizons.sh
finish
if [[ -n ${SDL3:-} ]]; then # alone, as it shows how the game runs
    if SECONDS_EACH=${SECONDS_EACH:-25} LOGS=$out tests/game.sh plain > "$out/game.txt" 2>&1; then echo 'ok: game'
    else failed=$((failed + 1)); echo 'FAIL: game'; cat "$out/game.txt"; fi
fi
[[ $failed == 0 ]] && echo 'PASS: all' || { echo "$failed failed"; exit 1; }
