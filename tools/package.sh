#!/usr/bin/env bash
# Puts together what players download: build/release/Hytale-Horizon-<Windows|macOS>, after a build.
# The Windows one has the part for NVIDIA cards, without the library that the installer gets from NVIDIA.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
case ${1:-} in
    Windows) library=$root/build/windows/SDL3.dll ;;
    macOS) library=$root/build/macos/libSDL3.dylib ;;
    *) echo 'Usage: tools/package.sh Windows|macOS' >&2; exit 1 ;;
esac
out=$root/build/release/Hytale-Horizon-$1
rm -rf -- "$out"
mkdir -p "$out/horizon"
cp "$library" "$out/horizon/"
cp -R "$root/files" "$out/horizon/files"
"$root/addon/build.sh"
mkdir "$out/horizon/files/addon"
cp "$root/build/addon/Horizon-LandAhead.jar" "$out/horizon/files/addon/"
cp "$root/README.md" "$root/LICENSE" "$out/"
if [[ $1 == Windows ]]; then
    cp "$root"/installers/windows/*.bat "$out/"
    cp "$root/installers/windows/install.ps1" "$out/horizon/"
    cp -R "$root/build/windows/framegen" "$out/horizon/framegen"
else
    cp "$root"/installers/macos/*.sh "$out/"
fi
echo "Ready: $out"
