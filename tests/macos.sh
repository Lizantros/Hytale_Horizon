#!/usr/bin/env bash
# On a Mac: the menu, distant terrain, then the installer and the stand-in for the game in a made-up
# Hytale.app. Arguments: an official libSDL3.dylib and a folder for pictures and logs. Needs
# build-macos.sh and tools/package.sh macOS first.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
sdl=$1 out=$2
mkdir -p "$out"
stage="$(mktemp -d)/Loïc's Mac"
client=$stage/Client app=$stage/Client/Hytale.app
macos=$app/Contents/MacOS
package=$root/build/release/Hytale-Horizon-macOS
trap 'rm -rf -- "$(dirname "$stage")"' EXIT
fail() { echo "FAIL: $*"; exit 1; }
hash() { (cd "$app" && find . -type f -exec shasum -a 256 {} + | sort -k 2 | shasum -a 256); }

"$root/tests/menu.sh" "$out"
"$root/tests/log.sh"
"$root/tests/world.sh"
result=0
"$root/tests/horizons.sh" || result=1
"$root/tests/looks.sh" || result=1
"$root/tests/packs.sh" || result=1

mkdir -p "$macos" "$stage/UserData/Logs"
clang -std=gnu11 -O2 "-I$root/src/khronos" "$root/tests/game.c" -o "$macos/HytaleClient"
cp "$sdl" "$macos/libSDL3.dylib"
cat > "$app/Contents/Info.plist" <<'P'
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict><key>CFBundleIdentifier</key><string>test.horizon.game</string>
<key>CFBundleExecutable</key><string>HytaleClient</string><key>CFBundlePackageType</key><string>APPL</string></dict></plist>
P
codesign --force --sign - "$macos/libSDL3.dylib"
codesign --force --sign - "$app"
clean=$(hash)
install() { bash "$package/install.sh" --client "$client"; }
remove() { bash "$package/uninstall.sh" --client "$client"; }

for _ in 1 2; do # again, as after a new version of the mod
    install
    cmp "$macos/libSDL3.dylib" "$root/build/macos/libSDL3.dylib"
    codesign --verify --strict "$app" || fail 'signature after the installation'
done
log=$stage/UserData/Logs/2026-01-01_10-00-00_client.log
printf '%s\n' '2026-01-01 10:00:00.0|INFO|X.AppStartup|Connecting to singleplayer world "Test"' \
    '2026-01-01 10:00:00.0|INFO|X.AppGameLoading|GameInstance.OnWorldJoined' > "$log"
# The log is held open, as the game does. Long, as a Mac without a graphics card shows few frames.
"$macos/HytaleClient" "$macos/libSDL3.dylib" 90 9>> "$log" > "$out/game.txt" 2>&1 &
game=$!
sleep 2
if remove; then fail 'removed while the game runs'; fi
wait $game || result=1
cat "$out/game.txt"
cp "$client/.horizon/horizon.log" "$out/" && cat "$out/horizon.log"
# A Mac without a graphics card is slow, and that may be in the log. Nothing else may.
if grep 'problem: ' "$out/horizon.log" | grep -v 'held up the game'; then fail 'problems in the log'; fi
tail -1 "$out/horizon.log" | grep -q 'ended, problems: ' || fail 'the log has no end'
if grep -qF "$stage" "$out/horizon.log"; then fail 'the log names folders'; fi
ls "$client/.horizon/horizons" || true
codesign --verify --strict "$app" || fail 'signature after playing'

remove
[[ $(hash) == "$clean" ]] || fail 'the game is not as it was'
codesign --verify --strict "$app" || fail 'signature after the removal'

# An update of the whole game over the mod.
install
printf 'int main(void) { return 7; }' | clang -x c - -o "$macos/HytaleClient"
cp "$sdl" "$macos/libSDL3.dylib"
codesign --force --sign - "$macos/libSDL3.dylib"
rm "$macos/libSDL3.horizon-original.dylib"
codesign --force --sign - "$app"
clean=$(hash)
install
remove
[[ $(hash) == "$clean" ]] || fail 'the updated game is not as it was'

# A game that was changed in another way, and another mod.
echo changed >> "$app/Contents/Info.plist"
clean=$(hash)
if install; then fail 'installed into a changed game'; fi
printf AURORA_SDL_PROXY_V1 > "$macos/libSDL3.dylib"
if install; then fail 'installed over another mod'; fi
[[ $result == 0 ]] || fail 'see above'
echo 'PASS: macOS'
