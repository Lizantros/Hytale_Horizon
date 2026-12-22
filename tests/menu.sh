#!/usr/bin/env bash
# Argument: a folder for pictures of the menu.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
mkdir "$stage/mod"
ln -s "$root/files" "$stage/mod/files"
# shellcheck disable=SC2046
"${CC:-cc}" -std=gnu11 -g -fsanitize=address,undefined $(pkg-config --cflags cairo) "$root/tests/menu.c" "$root/src/settings.c" \
    -o "$stage/menu" $(pkg-config --libs cairo) -ldl -lpthread -lm
ASAN_OPTIONS=detect_leaks=0 "$stage/menu" "$stage/mod" "$@"
