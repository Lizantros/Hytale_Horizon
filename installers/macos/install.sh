#!/bin/bash
# Puts Hytale Horizon into Hytale on a Mac, or takes it away again with --uninstall. Hytale must be
# closed. Only uses what every Mac has.
#
# The game's libSDL3.dylib is kept as libSDL3.horizon-original.dylib and the mod takes its place. macOS
# only lets the game load it once Hytale.app is signed again on this Mac, so Hypixel's signature is
# kept in Client/.horizon/signature and put back by --uninstall.
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
client="$HOME/Library/Application Support/Hytale/install/release/package/game/latest/Client"
uninstall=
while [[ $# -gt 0 ]]; do
    case $1 in
        --uninstall) uninstall=1 ;;
        --client) client=${2:?--client needs a folder}; shift ;;
        *) echo "Unknown option: $1" >&2; exit 1 ;;
    esac
    shift
done
stop() { echo "$*" >&2; exit 1; }

app=$client/Hytale.app
library=$app/Contents/MacOS/libSDL3.dylib
original=$app/Contents/MacOS/libSDL3.horizon-original.dylib
program=$app/Contents/MacOS/HytaleClient
seal=$app/Contents/_CodeSignature/CodeResources
folder=$client/.horizon
saved=$folder/signature

has() { grep -aq "$2" "$1" 2> /dev/null; }
is_mod() { has "$1" HYTALE_HORIZON_PROXY_V1; }
hash() { shasum -a 256 < "$1" | cut -d ' ' -f 1; }
# Written completely before it takes the place of the old one, and without the mark of a download.
replace() { cp -pX "$1" "$2.horizon-new" && mv -f "$2.horizon-new" "$2"; }

[[ -f $program && -f $library ]] || stop "Hytale was not found in $client
Give its folder with --client /path/to/Client"
if pgrep -x HytaleClient > /dev/null; then stop 'Close Hytale first, then try again. Nothing was changed.'; fi
if has "$library" AURORA_SDL_PROXY_V1; then
    stop 'Aurora Shaders is installed. Both need the same place: uninstall it first. Nothing was changed.'
fi
# Mods in the place of SDL name the file they keep the game's own in, which must not get lost.
is_games() { [[ -f $1 ]] && ! grep -aqE 'libSDL3\.[A-Za-z0-9_-]+-original\.' "$1"; }
if ! is_mod "$library" && ! is_games "$library"; then
    stop "libSDL3.dylib is not the game's own file but that of another mod: remove that mod first. Nothing was changed."
fi
if is_mod "$library" && ! is_games "$original"; then
    stop "The game's own libSDL3.dylib is missing. Repair Hytale in its launcher, then try again."
fi
if ! touch "$app/Contents/MacOS/.horizon-try" 2> /dev/null; then
    stop 'macOS does not let Terminal change Hytale. Open System Settings > Privacy & Security > App Management,
turn on Terminal, and try again. You can turn it off afterwards. Nothing was changed.'
fi
rm -f "$app/Contents/MacOS/.horizon-try"

# Back to the game as Hypixel made it. After an update of the game, only what is still ours is undone.
undo() {
    if is_mod "$library"; then mv -f "$original" "$library"; else rm -f "$original"; fi
    if [[ -f $saved/ours ]]; then
        local ourProgram ourSeal
        { read -r ourProgram; read -r ourSeal; } < "$saved/ours"
        if [[ $(hash "$program") == "$ourProgram" ]]; then replace "$saved/HytaleClient" "$program"; fi
        if [[ $(hash "$seal") == "$ourSeal" ]]; then replace "$saved/CodeResources" "$seal"; fi
    fi
    rm -rf "$saved"
}

if [[ -n $uninstall ]]; then
    undo
    echo "Hytale Horizon is removed. Your settings and terrain are kept in $folder"
    codesign --verify --strict "$app" 2> /dev/null || echo 'If Hytale does not start, repair it in its launcher.'
    exit
fi

[[ -f $here/horizon/libSDL3.dylib && -d $here/horizon/files ]] || stop 'Some files of Hytale Horizon are missing. Extract the zip file again.'
[[ $(file -b "$program") == *arm64* ]] || stop 'This Hytale is not for Apple silicon. Hytale Horizon does not know it. Nothing was changed.'
undo
codesign --verify --strict "$app" 2> /dev/null || stop 'Hytale.app is not as Hypixel signed it. Repair Hytale in its launcher, then try again.
Hytale Horizon is not installed.'

mkdir -p "$saved"
cp -p "$program" "$seal" "$saved/"
failed() {
    trap - EXIT
    # Nothing is known about how far signing came, so both files go back.
    if is_mod "$library"; then mv -f "$original" "$library"; else rm -f "$original"; fi
    replace "$saved/HytaleClient" "$program"
    replace "$saved/CodeResources" "$seal"
    rm -rf "$saved"
    echo 'It did not work. Hytale is back as Hypixel made it, without the mod.' >&2
    exit 1
}
trap failed EXIT
rm -rf "$folder/files"
cp -RX "$here/horizon/files" "$folder/files"
cp -p "$library" "$original"
replace "$here/horizon/libSDL3.dylib" "$library"
codesign --force --sign - --preserve-metadata=identifier,entitlements "$app"
codesign --verify --strict "$app"
{ hash "$program"; hash "$seal"; } > "$saved/ours"
trap - EXIT
echo 'Hytale Horizon is installed.
Start Hytale as usual. Home opens the menu (fn + left arrow on a MacBook). After an update of the game, install again.'
