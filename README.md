# Hytale Horizon

Distant terrain for Hytale on Linux, without a shader pack. Horizon remembers the terrain you have
seen and draws it beyond the view distance of the game, in the game's own look. It also brings
NVIDIA frame generation and Reflex, and has its own menu.

Not affiliated with Hypixel Studios or NVIDIA. It only changes what is drawn: it cannot show places
you have not seen, and it reads or sends nothing on the network.

## What you need

- Linux on x86_64, with Hytale from its Flatpak launcher (or another folder, see below)
- OpenGL 4.5 for distant terrain
- For **frame generation**: a GeForce RTX 40 or newer; 3x and more need an RTX 50
- For **Reflex**: an NVIDIA card whose driver has `VK_NV_low_latency2`
- To build: a C compiler, `pkg-config`, Python 3, and the headers of cairo and OpenGL

## Install

Close Hytale, then:

```bash
./build.sh
./install.sh
```

The build downloads NVIDIA's DLSS headers and frame generation library, and Khronos' Vulkan headers.
They are pinned by checksum and are not part of this repository; NVIDIA's license applies to its files.

Run `./install.sh` again after an update of the game. `./install.sh --uninstall` puts the game's own
library back, and keeps your settings and terrain in `Client/.horizon`. For a game in another place,
add `--client /path/to/Client`.

Horizon and Aurora Shaders hook the game in the same place, so only one can be installed at a time.
`./install.sh --terrain <Client>/.aurora/horizons` copies the terrain Aurora has saved.

## Keys

| Key | |
|---|---|
| **Home** | Open or close the menu; another key can be chosen there |
| **Ctrl**, held in the menu | Play while the menu stays open |
| **Ctrl+F9** | Compare the game, the same view from the recorded terrain alone, and a map of it |

## Good to know

- Terrain appears in the distance once you have been near it. Each world, server and dimension has
  its own folder. Caves and overhangs are left out.
- Distant terrain costs graphics power. It can replace a part of the view distance of the game.
- Frame generation makes motion look smoother; it does not make the game react faster. Moving
  creatures can show artifacts.
- `Client/.horizon/horizon.log` tells what happened when something does not work.

## Tests

```bash
tests/horizons.sh
tests/menu.sh
tests/game.sh
python3 tests/test_place.py
python3 tests/test_install.py
HYTALE_SHADERS=/path/to/game/shaders python3 tests/test_shaders.py
```

`tests/game.sh` runs a tiny stand-in for the game in a hidden screen and needs gamescope and SDL3.
