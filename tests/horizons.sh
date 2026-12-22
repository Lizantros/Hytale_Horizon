#!/usr/bin/env bash
# Recording, files, levels and drawing of distant terrain, on made-up chunks and without a window.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
mkdir "$stage/files"
"${CC:-cc}" -std=gnu11 -O2 "$root/tests/horizons.c" "$root"/src/horizon_{world,voxels,place}.c -o "$stage/test" -lEGL -lpthread -lm
"${CC:-cc}" -std=gnu11 -g -fsanitize=address,undefined "$root/tests/voxels.c" "$root/src/horizon_voxels.c" -o "$stage/voxels" -lm
ASAN_OPTIONS=detect_leaks=0 "$stage/voxels"
cd "$root/files"
EGL_PLATFORM=surfaceless "$stage/test" "$stage/files"
