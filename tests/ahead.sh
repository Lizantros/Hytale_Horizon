#!/usr/bin/env bash
# Land made ahead: the add-on makes it out of a made-up generator, then the worker takes it in. Needs a JDK too.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
"$root/addon/build.sh" test "$stage/land"
"${CC:-cc}" -std=gnu11 -g -O1 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -fsanitize=address,undefined \
    "-I$root/src" "$root/tests/ahead.c" "$root"/src/horizons/{ahead,likeness,voxels,lakes,falls,crowns,gaps,glow}.c -o "$stage/ahead" -lpthread -lm
ASAN_OPTIONS=detect_leaks=0 "$stage/ahead" "$stage/land" "$stage/data"
