#!/usr/bin/env bash
# Argument: a folder for pictures of the menu. With CANVAS=1 the menu is drawn by the painter for
# Windows and macOS instead of Cairo.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
mkdir "$stage/mod"
ln -s "$root/files" "$stage/mod/files"
if [[ -n ${CANVAS:-} || $(uname) == Darwin ]]; then
    painter=(-DCANVAS "-I$root/src/canvas" "$root/src/canvas/canvas.c")
else
    read -ra painter <<< "$(pkg-config --cflags --libs cairo)"
fi
"${CC:-cc}" -std=gnu11 -g -fsanitize=address,undefined "-I$root/src" "$root/tests/menu.c" "$root"/src/menu/{menu,rows,panel,counter,paint,buttons,image}.c "$root"/src/core/*.c "${painter[@]}" \
    -o "$stage/menu" -lpthread -lm
python3 "$root/tests/button.py" "$stage/game"
mkdir -p "$stage/pictures"
ASAN_OPTIONS=detect_leaks=0 "$stage/menu" "$stage/mod" "${1:-$stage/pictures}" "$stage/game"
