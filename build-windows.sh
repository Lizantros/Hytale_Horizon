#!/usr/bin/env bash
# Builds build/windows/SDL3.dll for Windows on x86_64, on Linux with MinGW-w64. Players do not need
# this, the download has the finished file.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
out=$root/build/windows
compiler=${CC:-x86_64-w64-mingw32-gcc}
command -v "$compiler" > /dev/null || { echo 'Install MinGW-w64 first.' >&2; exit 1; }
mkdir -p "$out"
flags=(-std=gnu11 -O2 -fno-math-errno -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-cast-function-type
       "-I$root/src" "-I$root/src/windows" "-I$root/src/canvas" "-I$root/src/khronos" -include "$root/src/windows/port.h")
build() { # what, sources and options
    "$compiler" "${flags[@]}" "${@:2}" -o "$out/$1" -static -Wl,--no-insert-timestamp
    echo "Built $out/$1"
}
if [[ ${1:-} == tests ]]; then # programs for tests/windows.ps1
    build game.exe "$root/tests/game.c" "$root/src/windows/port.c"
    build menu.exe -DCANVAS "$root/tests/menu.c" "$root"/src/menu/{menu,rows,panel,counter,paint}.c "$root"/src/core/*.c "$root"/src/windows/port.c "$root"/src/canvas/canvas.c
    exit
fi
sources=()
for file in "$root"/src/{core,gl,hook,horizons,menu,framegen}/*.c "$root"/src/windows/port.c "$root"/src/canvas/canvas.c; do
    [[ $file == */framegen.c ]] || sources+=("$file")
done
build SDL3.dll -shared "${sources[@]}" "$root/src/windows/exports.def"
