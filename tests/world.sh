#!/usr/bin/env bash
# Files of the terrain that are damaged or cannot be written. With SANITIZE=thread the threads are
# watched instead of the memory.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
"${CC:-cc}" -std=gnu11 -g -O1 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -fsanitize="${SANITIZE:-address,undefined}" "-I$root/src" \
    "$root/tests/world.c" "$root"/src/horizons/{ahead,likeness,voxels,lakes,falls,crowns,gaps,glow}.c -o "$stage/world" -lpthread -lm
mkdir "$stage/files"
echo 'race:^known$' > "$stage/known" # this test looks into the worker
TSAN_OPTIONS="halt_on_error=1:suppressions=$stage/known" "$stage/world" "$stage/files" > "$stage/out" || { head -5 "$stage/out"; exit 1; }
tail -1 "$stage/out"
