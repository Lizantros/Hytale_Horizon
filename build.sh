#!/usr/bin/env bash
# Builds build/libhorizon.so. Needs a C compiler, pkg-config, and the headers of cairo and OpenGL.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
[[ $(uname -sm) == 'Linux x86_64' ]] || { echo 'Hytale Horizon is for Linux on x86_64.' >&2; exit 1; }
pkg-config --exists cairo || { echo 'Install pkg-config and the headers of cairo first.' >&2; exit 1; }
sdk=${DLSS_SDK_DIR:-$root/third_party/DLSS} vulkan=${VULKAN_HEADERS_DIR:-$root/third_party/vulkan}
[[ -f $sdk/include/nvsdk_ngx_defs_dlssg.h && -f $vulkan/include/vulkan/vulkan.h ]] || python3 "$root/tools/fetch.py"
mkdir -p "$root/build"
stage=$(mktemp -d "$root/build/.stage.XXXXXX")
trap 'rm -rf -- "$stage"' EXIT
# The game's library is looked up beside this one under this name.
"${CC:-cc}" -shared -fPIC -x c /dev/null -Wl,-soname,libSDL3.horizon-original.so -o "$stage/original.so"
mapfile -t sources < <(find "$root"/src/{core,gl,hook,horizons,menu,framegen} -name '*.c' | LC_ALL=C sort)
# Without errno, sqrtf is one instruction and not a call into a libm newer than the one in Flatpak.
# shellcheck disable=SC2046
"${CC:-cc}" -std=gnu11 -O2 -fno-math-errno -fPIC -fvisibility=hidden -shared -Wall -Wextra \
    -Wno-unused-parameter -Wno-missing-field-initializers \
    "-I$root/src" "-I$sdk/include" "-I$vulkan/include" $(pkg-config --cflags cairo) "${sources[@]}" -o "$stage/libhorizon.so" \
    -Wl,-z,defs -Wl,-Bsymbolic-functions -Wl,-soname,libSDL3.so '-Wl,-rpath,$ORIGIN' "-Wl,--version-script=$root/src/hook/exports.map" \
    -Wl,--no-as-needed "$stage/original.so" -Wl,--as-needed $(pkg-config --libs cairo) -ldl -lpthread -lm
# A function newer than that would keep the game from loading the mod.
newest=$(LC_ALL=C grep -aoE 'GLIBC_2\.[0-9]+' "$stage/libhorizon.so" | sort -uV | tail -n 1)
[[ ${newest#GLIBC_2.} -le 38 ]] || { echo "Needs $newest, newer than the one in Flatpak." >&2; exit 1; }
mv -f -- "$stage/libhorizon.so" "$root/build/libhorizon.so"
echo "Built $root/build/libhorizon.so"
