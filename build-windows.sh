#!/usr/bin/env bash
# Builds build/windows/SDL3.dll for Windows on x86_64, on Linux: with MinGW-w64, or with clang, lld and
# the development files of Wine. Players do not need this, the download has the finished file.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
out=$root/build/windows
mkdir -p "$out"
flags=(-std=gnu11 -O2 -fno-math-errno -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-cast-function-type
       "-I$root/src/windows" "-I$root/src/canvas" "-I$root/src/khronos" -include "$root/src/windows/port.h")
compiler=${CC:-x86_64-w64-mingw32-gcc}
if command -v "$compiler" > /dev/null; then
    link=(-static-libgcc -Wl,--no-insert-timestamp)
else
    wine=/usr/include/wine
    [[ -d $wine/msvcrt && -d /usr/lib/wine/x86_64-windows ]] || { echo 'Install MinGW-w64, or clang, lld and Wine.' >&2; exit 1; }
    compiler=clang
    flags+=(--target=x86_64-windows-gnu -nostdinc -isystem "$(clang -print-resource-dir)/include" -isystem "$wine/msvcrt" -isystem "$wine/windows")
    link=(-fuse-ld=lld -nostdlib -L/usr/lib/wine/x86_64-windows "$root/src/windows/bare.c" -lucrtbase -lkernel32 -lntdll)
fi
sources=()
for file in "$root"/src/*.c "$root"/src/windows/port.c "$root"/src/canvas/canvas.c; do
    [[ $file == */framegen.c ]] || sources+=("$file")
done
build() { # what, sources and options
    "$compiler" "${flags[@]}" "${@:2}" -o "$out/$1" "${link[@]}"
    echo "Built $out/$1"
}
if [[ ${1:-} == tests ]]; then # programs for tests/windows.sh
    [[ $compiler == clang ]] && flags+=(-DBARE_PROGRAM -Wl,-e,mainCRTStartup)
    build game.exe "$root/tests/game.c" "$root/src/windows/port.c"
    build menu.exe -DCANVAS "$root/tests/menu.c" "$root"/src/settings.c "$root"/src/windows/port.c "$root"/src/canvas/canvas.c
    exit
fi
[[ $compiler == clang ]] && flags+=(-Wl,-e,DllMainCRTStartup)
build SDL3.dll -shared "${sources[@]}" "$root/src/windows/exports.def"
