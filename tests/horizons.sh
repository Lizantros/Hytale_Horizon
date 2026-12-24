#!/usr/bin/env bash
# Recording, files, levels and drawing of distant terrain, on made-up chunks and without a window.
# With HORIZON_GL41=1 the way for OpenGL 4.1 is tried, which macOS always takes.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
mkdir "$stage/files"
libraries=(-lEGL)
[[ $(uname) == Darwin ]] && libraries=(-Wno-deprecated-declarations)
"${CC:-cc}" -std=gnu11 -O2 "-I$root/src" "-I$root/src/khronos" "$root/tests/horizons.c" "$root"/src/horizons/{horizons,gpu,liquids,native,pool,reach,renderer,timer,cull,view,visit,disk,world,ahead,likeness,voxels,lakes,falls,crowns,gaps,glow,place}.c "$root/src/gl/gl41.c" \
    -o "$stage/test" "${libraries[@]}" -lpthread -lm
"${CC:-cc}" -std=gnu11 -g -fsanitize=address,undefined "-I$root/src" "$root/tests/voxels.c" "$root/src/horizons/voxels.c" "$root"/src/horizons/{lakes,falls,crowns,gaps,glow}.c -o "$stage/voxels" -lm
"${CC:-cc}" -std=gnu11 -g -fsanitize=address,undefined "-I$root/src" "$root/tests/liquids.c" "$root/src/horizons/liquids.c" -o "$stage/liquids"
"$stage/liquids"
ASAN_OPTIONS=detect_leaks=0 "$stage/voxels"
cd "$root/files"
EGL_PLATFORM=surfaceless "$stage/test" "$stage/files"
