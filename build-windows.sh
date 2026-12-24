#!/usr/bin/env bash
# Builds build/windows/SDL3.dll for Windows on x86_64, and the optional part for NVIDIA cards in
# build/windows/framegen, on Linux with MinGW-w64. Players do not need this, the download has the
# finished files.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
out=$root/build/windows
compiler=${CC:-x86_64-w64-mingw32-gcc}
command -v "$compiler" > /dev/null || { echo 'Install MinGW-w64 first.' >&2; exit 1; }
mkdir -p "$out"
version=$(git -C "$root" describe --tags --always --dirty 2>/dev/null || echo unknown)
flags=(-std=gnu11 -O2 -fno-math-errno -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-cast-function-type
       "-I$root/src" "-I$root/src/windows" "-I$root/src/canvas" "-I$root/src/khronos" -include "$root/src/windows/port.h")
build() { # what, sources and options
    mkdir -p "$(dirname "$out/$1")"
    "$compiler" "${flags[@]}" "${@:2}" -o "$out/$1" -static -Wl,--no-insert-timestamp
    echo "Built $out/$1"
}
if [[ ${1:-} == tests ]]; then # programs for tests/windows.ps1
    build game.exe "$root/tests/game.c" "$root/src/windows/port.c"
    # A mod that passes every function on, as Mizue does. See tests/mizue.ps1.
    { echo EXPORTS; sed -nE 's/^ +(SDL_[A-Za-z0-9_]+).*/    \1=Mizzue_base.\1/p' "$root/src/windows/exports.def"; } > "$out/mizue.def"
    build mizue.dll -shared "$root/tests/mizue.c" "$out/mizue.def"
    build menu.exe -DCANVAS "$root/tests/menu.c" "$root"/src/menu/{menu,rows,panel,counter,paint,buttons,image}.c "$root"/src/core/*.c "$root"/src/windows/port.c "$root"/src/canvas/canvas.c
    build overlay.exe "-I$root/third_party/vulkan/include" "$root/tests/overlay.c" "$root"/src/windows/{port,overlay}.c
    build crowded.exe "$root/tests/crowded.c" "$root"/src/horizons/{world,ahead,likeness,voxels,lakes,falls,crowns,gaps,glow}.c "$root"/src/windows/port.c
    build log.exe "$root/tests/log.c" "$root"/src/core/{crash,files}.c "$root"/src/windows/port.c
    build world.exe "$root/tests/world.c" "$root"/src/horizons/{ahead,likeness,voxels,lakes,falls,crowns,gaps,glow}.c "$root"/src/windows/port.c
    build renew.exe "$root/tests/renew.c" "$root"/src/horizons/{ahead,likeness,voxels,lakes,falls,crowns,gaps,glow}.c "$root"/src/windows/port.c
    # The same journey with the sources of an earlier version too, when they are in build/old.
    build session-new.exe -include "$root/tests/slow.h" "$root/tests/session.c" "$root"/src/horizons/{world,ahead,likeness,voxels,lakes,falls,crowns,gaps,glow,native,reach,view}.c "$root"/src/windows/port.c
    old=$root/build/old
    if [[ -d $old ]]; then
        cp "$root/tests/session.c" "$old/tests/"
        flags=("${flags[@]/#-I$root/-I$old}")
        build session-old.exe -DOLD -include "$root/tests/slow.h" "$old/tests/session.c" "$old"/src/horizons/{world,voxels,lakes,native,reach,view}.c "$root"/src/windows/port.c
    fi
    exit
fi
sources=("$root"/src/{core,gl,hook,horizons,menu}/*.c "$root"/src/windows/port.c "$root"/src/canvas/canvas.c)
build SDL3.dll -shared "-DHORIZON_VERSION=\"$version\"" "${sources[@]}" "$root/src/windows/exports.def"

# NVIDIA's own library is not among these files: the installer gets it from NVIDIA for those who want it.
python3 "$root/tools/fetch.py"
sdk=$root/third_party/DLSS
build framegen/horizon-framegen.dll -shared "-I$sdk/include" "-I$root/third_party/vulkan/include" \
    "$root"/src/framegen/{framegen,camera,ngx}.c "$root"/src/windows/{port,overlay}.c -ladvapi32
cp "$sdk/LICENSE.txt" "$out/framegen/NVIDIA-DLSS-LICENSE.txt"
