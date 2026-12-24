#!/usr/bin/env bash
# Runs the stand-in for the game with the built mod in a hidden screen (gamescope, or Xvfb for the runs
# "plain" and "off" on computers without a graphics card), once without
# Vulkan, once with Reflex and once with frame generation. The last two need an NVIDIA card and
# ./build.sh --frame-generation.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
"${CC:-cc}" -std=gnu11 -O2 "$root/tests/game.c" -o "$stage/game" -ldl -lm
cp "$root/build/libhorizon.so" "$stage/libSDL3.so"
cp -L "${SDL3:-/usr/lib/libSDL3.so.0}" "$stage/libSDL3.horizon-original.so"
result=0
if command -v gamescope > /dev/null; then screen=(gamescope --backend headless --expose-wayland -W 1280 -H 720 -r 120 --)
else screen=(xvfb-run -a -s '-screen 0 1280x720x24'); fi
run() { # name, driver, settings
    local mod=$stage/$1
    mkdir "$mod"
    cp -r "$root/files" "$mod/files" # a copy: terrain is saved beside it
    [[ $1 == plain || $1 == off ]] || cp -r "$root/build/framegen" "$mod/framegen"
    printf '%s\n' "${@:3}" > "$mod/settings.txt"
    echo "== $1"
    local card=()
    if [[ $1 != plain && $1 != off ]]; then
        card=(__NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia __VK_LAYER_NV_optimus=NVIDIA_only
              __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/10_nvidia.json)
    fi
    PAGE=1 CLEAR=1 HORIZON_DIR=$mod timeout 60 "${screen[@]}" \
        env "${card[@]}" SDL_VIDEO_DRIVER="$2" "$stage/game" "$stage/libSDL3.so" "${SECONDS_EACH:-8}" > "$mod/out" 2> "$mod/err" || true
    grep -vE '^\[gamescope\]' "$mod/out" | tail -6
    cp "$mod/horizon.log" "${LOGS:-$stage}/$1.log" 2>/dev/null || echo 'no log'
    # Without a graphics card everything is slow, and that may be in the log.
    if grep 'problem: ' "$mod/horizon.log" | grep -v 'held up the game'; then echo 'the log tells of problems'; result=1; fi
    if ! grep -q 'ended, problems: ' "$mod/horizon.log"; then echo 'the log has no end'; result=1; fi
    if grep -qF -e "$stage" -e "$HOME" "$mod/horizon.log"; then echo 'the log names folders'; result=1; fi
    if ! grep -q '^PASS' "$mod/out"; then tail -5 "$mod/err"; result=1; fi
    if [[ $1 != off ]] && ! grep -q 'lights of objects: 1 in the picture' "$mod/horizon.log"; then echo 'the light of an object was not found'; result=1; fi
    if [[ $1 != off ]] && ! grep -q 'the player clears the terrain' "$mod/horizon.log"; then echo 'the terrain was not cleared'; result=1; fi
    # The mod must leave the window to the game until it is open: on Wayland it would never appear.
    local shown taken
    shown=$(sed -n 's/^window shown at //p' "$mod/out")
    taken=$(sed -n 's/ framegen: GPU .*//p' "$mod/horizon.log" | head -1)
    if [[ -z $shown || ( -n ${WANT:-} && ( -z $taken || ! $taken > $shown ) ) ]]; then echo "window shown at $shown, taken by the mod at $taken"; result=1; fi
    if [[ -n ${WANT:-} ]] && ! grep -q -- "$WANT" "$mod/horizon.log"; then echo "missing in the log: $WANT"; result=1; fi
}
want=${1:-all}
# On Wayland the mod needs subsurfaces, which gamescope does not have: that way is only tried in the game.
[[ $want == all || $want == plain ]] && run plain x11 'counter = 1'
[[ $want == all || $want == reflex ]] && WANT='1 shown for each, Reflex$' run reflex x11 'reflex = 2'
[[ $want == all || $want == generation ]] && WANT='3 shown for each, Reflex + DLSS$' run generation x11 'frame_generation = 2'
[[ $want == all || $want == two ]] && WANT='2 shown for each, Reflex + DLSS$' run two x11 'frame_generation = 1'
[[ $want == all || $want == off ]] && NO_TERRAIN=1 run off x11 'terrain = 0'
exit $result
