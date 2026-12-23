#!/usr/bin/env bash
# Shader packs that work and that do not, and shaders of other mods, with the examples of SHADERS.md.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
libraries=(-lEGL)
[[ $(uname) == Darwin ]] && libraries=(-Wno-deprecated-declarations)
"${CC:-cc}" -std=gnu11 -g -Wall -fsanitize=address,undefined "-I$root/src" "-I$root/src/khronos" "$root/tests/packs.c" \
    "$root"/src/hook/{driver,packs,programs,shaders}.c "$root"/src/core/{files,settings}.c -o "$stage/packs" "${libraries[@]}" -ldl -lpthread -lm
example() { awk -v wanted="$1" '/^```/ { inside = /^```glsl/ && ++n == wanted; next } inside' "$root/SHADERS.md"; }
mkdir -p "$stage/mod/files" "$stage/mod/shaderpack"
cp -R "$root/files/horizons" "$stage/mod/files/"
example 3 > "$stage/mod/files/example.glsl"
export HORIZON_DIR=$stage/mod EGL_PLATFORM=surfaceless ASAN_OPTIONS=detect_leaks=0
"$stage/packs" none example.glsl
try() { cat > "$stage/mod/shaderpack/land.glsl"; "$stage/packs" "$1"; }
example 1 | try changed
echo 'vec3 packLand(HorizonSurface land, vec3 standard) { return land.normal; }' | try changed
echo 'vec3 packLand(HorizonSurface land, vec3 standard) { return standard }' | try broken
echo 'float other;' | try broken # does not link
echo 'vec3 packLand(HorizonSurface land, vec3 standard) { return vec3(sqrt(-land.sky)); }' | try none # not a number
try broken < /dev/null
