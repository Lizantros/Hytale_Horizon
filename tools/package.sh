#!/usr/bin/env bash
# Puts together what players download: build/release/Hytale-Horizon-<Windows|macOS>, after a build.
# With --frame-generation, Hytale-Horizon-Windows-framegen, which also has the part for NVIDIA cards.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
case ${1:-} in
    Windows) library=$root/build/windows/SDL3.dll ;;
    macOS) library=$root/build/macos/libSDL3.dylib ;;
    *) echo 'Usage: tools/package.sh Windows|macOS [--frame-generation]' >&2; exit 1 ;;
esac
out=$root/build/release/Hytale-Horizon-$1
[[ ${2:-} == --frame-generation ]] && out+=-framegen
rm -rf -- "$out"
mkdir -p "$out/horizon"
cp "$library" "$out/horizon/"
cp -R "$root/files" "$out/horizon/files"
cp "$root/README.md" "$root/LICENSE" "$out/"
if [[ $1 == Windows ]]; then
    cp "$root"/installers/windows/*.bat "$out/"
    cp "$root/installers/windows/install.ps1" "$out/horizon/"
    [[ ${2:-} != --frame-generation ]] || cp -R "$root/build/windows/framegen" "$out/horizon/framegen"
else
    cp "$root"/installers/macos/*.sh "$out/"
fi
echo "Ready: $out"
