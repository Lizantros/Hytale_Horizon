#!/usr/bin/env bash
# The Windows build under Wine: the menu, then the stand-in for the game with the mod in place of its
# SDL3.dll, without a screen. SDL3_DLL names a Windows SDL3.dll for x86_64.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
built=$root/build/windows
"$root/build-windows.sh" > /dev/null 2>&1 & "$root/build-windows.sh" tests > /dev/null 2>&1 & wait
sdl=${SDL3_DLL:-$(find /opt /usr/share/wine -path '*x86_64/SDL3.dll' 2>/dev/null | head -1)}
stage=$(mktemp -d)
trap 'WINEPREFIX=$stage/prefix wineserver -k 2>/dev/null || true; rm -rf -- "$stage"' EXIT
# A folder with an accent, as a player's name may have.
game="$stage/Loïc/Client" logs="$stage/Loïc/UserData/Logs"
mkdir -p "$game/.horizon" "$logs"
cp "$built"/{SDL3.dll,game.exe,menu.exe} "$game"
cp "$sdl" "$game/SDL3_horizon.dll"
cp -r "$root/files" "$game/.horizon/files"
printf '%s\n' "2026-01-01 10:00:00.0|INFO|X.AppStartup|Connecting to singleplayer world \"Été\"" \
    "2026-01-01 10:00:00.0|INFO|X.AppGameLoading|GameInstance.OnWorldJoined" > "$logs/2026-01-01_10-00-00_client.log"
export WINEPREFIX=$stage/prefix WINEDEBUG=${WINEDEBUG:--all} WINEDLLOVERRIDES='mscoree,mshtml,winemenubuilder.exe,winebus.sys=' # not the keyboard of this computer
wineboot -i > /dev/null 2>&1
cd "$game"
echo '== menu'
wine menu.exe .horizon || echo FAIL
echo '== game'
rm -f .horizon/settings.txt
# Wine draws without any screen here, on whatever card OpenGL finds first.
wine reg add 'HKCU\Software\Wine\Drivers' /v Graphics /d null /f > /dev/null 2>&1
timeout 40 wine game.exe SDL3.dll "${SECONDS_EACH:-8}" --user-dir "$(winepath -w "$stage/Loïc/UserData")" > out 2> err || true
tail -5 out
[[ -n ${LOGS:-} ]] && cp .horizon/horizon.log "$LOGS/windows.log"
cat .horizon/horizon.log; ls .horizon/horizons || true
grep -q '^PASS: game' out || { tail -25 err; exit 1; }
