#!/usr/bin/env bash
# How distant terrain is lit, without a window, the automatic detail, which lights stand still, and the settings page of the game. Arguments: files for pictures of it, without a shadow and with one.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
libraries=(-lEGL)
[[ $(uname) == Darwin ]] && libraries=(-Wno-deprecated-declarations)
"${CC:-cc}" -std=gnu11 -O2 -Wall "-I$root/src" "-I$root/src/khronos" "$root/tests/looks.c" "$root/src/hook/shaders.c" -o "$stage/looks" "${libraries[@]}" -lm
"${CC:-cc}" -std=gnu11 -g -fsanitize=address,undefined "-I$root/src" "$root/tests/pace.c" "$root/src/hook/pace.c" -o "$stage/pace" -lm
"${CC:-cc}" -std=gnu11 -g -fsanitize=address,undefined "-I$root/src" "$root/tests/lamps.c" "$root/src/hook/lamps.c" -o "$stage/lamps" -lm
"${CC:-cc}" -std=gnu11 -g -fsanitize=address,undefined "-I$root/src" "-I$root/src/khronos" "$root/tests/page.c" -o "$stage/page" -lm
export ASAN_OPTIONS=detect_leaks=0
"$stage/pace"
"$stage/lamps"
"$stage/page"
EGL_PLATFORM=surfaceless "$stage/looks" "$root/files/horizons/game.glsl" "$@"
