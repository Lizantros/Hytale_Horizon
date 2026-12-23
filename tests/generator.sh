#!/usr/bin/env bash
# Builds and runs tests/generator.c.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
"${CC:-cc}" -std=gnu11 -g -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -fsanitize=address,undefined \
    "-I$root/src" "-I$root/src/khronos" "$root/tests/generator.c" -o "$stage/generator"
"$stage/generator"
