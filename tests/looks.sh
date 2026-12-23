#!/usr/bin/env bash
# How distant terrain is lit, without a window. Argument: a file for a picture of it.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
libraries=(-lEGL)
[[ $(uname) == Darwin ]] && libraries=(-Wno-deprecated-declarations)
"${CC:-cc}" -std=gnu11 -O2 -Wall "-I$root/src" "-I$root/src/khronos" "$root/tests/looks.c" "$root/src/hook/shaders.c" -o "$stage/looks" "${libraries[@]}" -lm
EGL_PLATFORM=surfaceless "$stage/looks" "$root/files/horizons/game.glsl" "$@"
