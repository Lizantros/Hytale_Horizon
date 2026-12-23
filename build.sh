#!/usr/bin/env bash
# Builds build/libhorizon.so. Needs a C compiler, pkg-config, and the headers of cairo and OpenGL.
# With --frame-generation it also builds the optional part for NVIDIA cards, in build/framegen.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
[[ $(uname -sm) == 'Linux x86_64' ]] || { echo 'This builds for Linux on x86_64.' >&2; exit 1; }
pkg-config --exists cairo || { echo 'Install pkg-config and the headers of cairo first.' >&2; exit 1; }
case ${1:-} in
    '' | --frame-generation) ;;
    *) echo 'Usage: ./build.sh [--frame-generation]' >&2; exit 1 ;;
esac
mkdir -p "$root/build"
stage=$(mktemp -d "$root/build/.stage.XXXXXX")
trap 'rm -rf -- "$stage"' EXIT
# The game's library is looked up beside this one under this name.
"${CC:-cc}" -shared -fPIC -x c /dev/null -Wl,-soname,libSDL3.horizon-original.so -o "$stage/original.so"
mapfile -t sources < <(find "$root"/src/{core,gl,hook,horizons,menu} -name '*.c' | LC_ALL=C sort)
version=$(git -C "$root" describe --tags --always --dirty 2>/dev/null || echo unknown)
flags=(-std=gnu11 -O2 -fno-math-errno -fPIC -fvisibility=hidden -shared -Wall -Wextra
       -Wno-unused-parameter -Wno-missing-field-initializers "-I$root/src")
# Without errno, sqrtf is one instruction and not a call into a libm newer than the one in Flatpak.
# shellcheck disable=SC2046
"${CC:-cc}" "${flags[@]}" "-DHORIZON_VERSION=\"$version\"" "-I$root/src/khronos" $(pkg-config --cflags cairo) "${sources[@]}" -o "$stage/libhorizon.so" \
    -Wl,-z,defs -Wl,-Bsymbolic-functions -Wl,-soname,libSDL3.so '-Wl,-rpath,$ORIGIN' "-Wl,--version-script=$root/src/hook/exports.map" \
    -Wl,--no-as-needed "$stage/original.so" -Wl,--as-needed $(pkg-config --libs cairo) -ldl -lpthread -lm
# A function newer than that would keep the game from loading the mod.
fits() {
    local newest
    newest=$(LC_ALL=C grep -aoE 'GLIBC_2\.[0-9]+' "$1" | sort -uV | tail -n 1)
    [[ ${newest#GLIBC_2.} -le 38 ]] || { echo "Needs $newest, newer than the one in Flatpak." >&2; exit 1; }
}
fits "$stage/libhorizon.so"
mv -f -- "$stage/libhorizon.so" "$root/build/libhorizon.so"
echo "Built $root/build/libhorizon.so"

[[ ${1:-} == --frame-generation ]] || exit 0
sdk=$root/third_party/DLSS vulkan=$root/third_party/vulkan
python3 "$root/tools/fetch.py"
mkdir "$stage/framegen"
"${CC:-cc}" "${flags[@]}" "-I$sdk/include" "-I$vulkan/include" "$root"/src/framegen/*.c -o "$stage/framegen/horizon-framegen.so" \
    -Wl,-z,defs -Wl,-soname,horizon-framegen.so -ldl -lpthread -lm
fits "$stage/framegen/horizon-framegen.so"
cp "$sdk"/lib/Linux_x86_64/rel/libnvidia-ngx-dlssg.so.* "$stage/framegen/"
cp "$sdk/LICENSE.txt" "$stage/framegen/NVIDIA-DLSS-LICENSE.txt"
rm -rf -- "$root/build/framegen"
mv -- "$stage/framegen" "$root/build/framegen"
echo "Built $root/build/framegen"
