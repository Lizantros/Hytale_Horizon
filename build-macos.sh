#!/usr/bin/env bash
# Builds build/macos/libSDL3.dylib for Macs with Apple silicon. Needs Xcode's command line tools.
# Players do not need this, the download has the finished file.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
[[ $(uname) == Darwin ]] || { echo 'This builds on a Mac only.' >&2; exit 1; }
out=$root/build/macos
mkdir -p "$out"
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
version=$(git -C "$root" describe --tags --always --dirty 2>/dev/null || echo unknown)
target=(-arch arm64 -mmacosx-version-min=11.0)
# The game's library is looked up beside this one under this name, and passed on as a whole.
clang "${target[@]}" -dynamiclib -x c /dev/null -install_name @loader_path/libSDL3.horizon-original.dylib -o "$stage/original.dylib"
sources=("$root"/src/{core,gl,hook,horizons,menu}/*.c "$root"/src/canvas/canvas.c)
clang "${target[@]}" -std=gnu11 -O2 -fno-math-errno -fvisibility=hidden -dynamiclib -Wall -Wextra \
    -Wno-unused-parameter -Wno-missing-field-initializers "-I$root/src" "-I$root/src/canvas" "-I$root/src/khronos" "-DHORIZON_VERSION=\"$version\"" "${sources[@]}" \
    -install_name @rpath/libSDL3.dylib -current_version 999 -compatibility_version 999 \
    -Wl,-reexport_library,"$stage/original.dylib" -o "$out/libSDL3.dylib"
codesign --force --sign - --identifier libSDL3 "$out/libSDL3.dylib"
echo "Built $out/libSDL3.dylib"
