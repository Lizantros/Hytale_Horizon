# Hytale Horizon

See further in Hytale. Horizon remembers the terrain you have been near and draws it beyond the view
distance of the game, in the game's own look. No shader pack needed.

It only changes what is drawn. It cannot show places you have not been near, leaves out caves, and
reads or sends nothing on the network. Where the game shows a distant tree without its leaves, Horizon
draws some like those of the same kind nearby, until you come closer. Small places you never saw, such as
the floor of a hidden valley, get a guess of their ground as well. Not affiliated with Hypixel Studios or NVIDIA.

| | Windows | Mac (Apple silicon) | Linux |
|---|---|---|---|
| Distant terrain and menu | yes | yes | yes |
| NVIDIA frame generation and Reflex | optional, **untested** | no | optional |
| Tried in the real game | **not yet** | **not yet** | yes |

The Windows and Mac versions are new. They pass automatic tests on real Windows and macOS systems
with a small stand-in for the game, but nobody has played with them yet. If something goes wrong,
uninstall and tell us in the [issues](https://github.com/Lizantros/Hytale_Horizon/issues), with the
file `horizon.log` (see [Something is wrong](#something-is-wrong)).

The downloads are on the [releases page](https://github.com/Lizantros/Hytale_Horizon/releases), marked as
test versions (**Pre-release**).

## Install on Windows

1. Download `Hytale-Horizon-Windows.zip` from the [releases](https://github.com/Lizantros/Hytale_Horizon/releases).
2. Right-click it, choose **Extract All**, and open the new folder.
3. Close Hytale, then double-click **Install.bat**.
4. Start Hytale as usual and press **Home**.

Windows may show "Windows protected your PC", because the files are not signed by a company. If you
downloaded them from the page above, choose **More info**, then **Run anyway**.

To remove it, close Hytale and double-click **Uninstall.bat**.

**Frame generation and Reflex** are an optional part for GeForce RTX cards. If you have one, the
installer asks whether to add them; press Enter to leave them out. If you say yes, it downloads one
file of 7 MB from NVIDIA, which has its own license. They are **untested on Windows**: nobody has run
them on a real card there yet. If the game misbehaves, run **Install.bat** again and answer `n`.
Frame generation may need **Hardware-accelerated GPU scheduling**, in **Settings > System > Display >
Graphics**.

## Install on a Mac

You need a Mac with Apple silicon (M1 or newer).

1. Download `Hytale-Horizon-macOS.zip` from the [releases](https://github.com/Lizantros/Hytale_Horizon/releases)
   and double-click it to extract it.
2. Close Hytale and open the app **Terminal**.
3. Type `bash` and a space, drag **install.sh** from the new folder into the window, and press Return.
4. Start Hytale as usual and press **Home** (**fn + left arrow** on a MacBook).

To remove it, do the same with **uninstall.sh**.

If Terminal is not allowed to change Hytale, turn it on in **System Settings > Privacy & Security >
App Management**, install again, then turn it off.

**What this changes:** macOS only lets Hytale load files signed by Hypixel. The installer therefore
signs Hytale again on your own Mac. Until you uninstall, Hytale runs without Apple's check of
Hypixel's signature and without the protection that keeps other libraries out of it. macOS may also
ask again for permissions such as the microphone. Uninstalling puts Hypixel's signature back.

## Install on Linux

You need an x86_64 computer, a C compiler, `pkg-config`, Python 3, and the headers of cairo and
OpenGL. Close Hytale, then:

```bash
git clone https://github.com/Lizantros/Hytale_Horizon.git
cd Hytale_Horizon
./build.sh
./install.sh
```

`./install.sh --uninstall` removes Horizon.

**Frame generation and Reflex** are an optional part for NVIDIA cards. The installer asks the first
time, and leaves them out unless you say yes. To add or remove them later:

```bash
./install.sh --frame-generation
./install.sh --no-frame-generation
```

Adding them downloads NVIDIA's frame generation files and Khronos' Vulkan headers, which have their own
licenses. Frame generation needs a GeForce RTX 40 or newer, and 3x or more an RTX 50. Reflex needs a
card whose driver has `VK_NV_low_latency2`. The menu only shows what your card can use.

## After an update of Hytale

Close the game and install again, the same way. Your settings and terrain are kept, also when you
uninstall. Horizon and Aurora Shaders use the same place, so only one can be installed at a time.
On Windows, the shader mod Mizue can be there as well: install, update and remove both in any order.

## Keys

| Key | |
|---|---|
| **Home** | Open or close the menu; you can choose another key there |
| **Ctrl**, held in the menu | Play while the menu stays open |
| **F9** | See the game without Horizon's terrain, and back; it goes on remembering |
| **Ctrl + F9** | Compare the game, the remembered terrain alone, and a map of it |

The game's own settings page has a **Horizon** button too, at the lower edge. It opens the same menu.
Where you create a world, a button beside **Create** shows how much land ahead you chose, and lets you change it.

The menu is in English, and can be switched to French.

## Good to know

- Terrain appears in the distance once you have been near it. Each world, server and dimension has
  its own.
- **Land ahead**, on the first page of the menu, shows land you have not been to yet in your own solo worlds: 16 to 128
  chunks around you, made by the game out of the seed. It is off until you choose it, and begins the next time you open
  the world. Horizon then adds a small mod, **LandAhead**, to that world; you can switch it off in the world's list of
  mods. A full circle of 128 chunks takes about 2 GB of disk space in each world, and more as you travel; it waits while
  your disk has less than 5 GB left. It never works in multiplayer, and stops when you open your world to others. With
  the shader mod Mizue the small mod is added in any case: it tells Mizue which biome you are in, and makes no land
  unless you chose it.
- Distant terrain costs graphics power. If the game gets slow, choose a shorter distance in the
  menu, set **Distant detail** to Low on its page **Looks**, or lower the view distance of the game.
  High and Ultra show more detail and cost more. **Automatic detail** lowers it only while the game
  is slower than you want.
- The page **Data** of the menu shows how much disk space the terrain takes, for this world and for all
  of them. **Clear this world** deletes that of the world you are in, after a question; your Hytale save
  and the other worlds are not touched.
- Frame generation makes motion look smoother, but the game does not react faster. Moving creatures
  can show artifacts.

## Something is wrong

**Copy the log**, on the page **Data** of the menu, puts Horizon's log on the clipboard, ready to paste into
a report. It leaves out your name, your folders, and the names of worlds and servers.

Horizon keeps its files in the folder `.horizon`, with `horizon.log`, inside the game's `Client` folder:

- Windows: `%APPDATA%\Hytale\install\release\package\game\latest\Client`
- Mac: `~/Library/Application Support/Hytale/install/release/package/game/latest/Client`
- Linux: `~/.var/app/com.hypixel.HytaleLauncher/data/Hytale/install/release/package/game/latest/Client`

If Hytale is somewhere else, the Windows installer asks for that folder. On Mac and Linux, add
`--client /path/to/Client` after `install.sh`. If the game no longer starts, uninstall Horizon, or
repair Hytale in its launcher.

## For developers

[ARCHITECTURE.md](ARCHITECTURE.md) explains how the code is laid out, and [SHADERS.md](SHADERS.md) how
shader packs and other mods can change the look of distant terrain.

`addon/build.sh` builds the part for land ahead and needs a JDK of version 21 or later; run it before `./install.sh` on
Linux to have that option. `build-windows.sh` builds the Windows version on Linux with MinGW-w64, `build-macos.sh` the Mac
version on a Mac, and `tools/package.sh Windows|macOS` puts the download together. GitHub does all of
that and runs `tests/windows.ps1` and `tests/macos.sh` for each push. On Linux:

```bash
tests/all.sh
tests/game.sh
HYTALE_SHADERS=/path/to/game/shaders python3 tests/test_shaders.py
```

`tests/all.sh` runs everything that needs neither the game nor a graphics card at the same time, in
about a minute, and GitHub does so for each push and every night. `tests/check.sh`, one part of it,
looks for bugs in the code without running it, with gcc 13, cppcheck and shellcheck.
`HORIZON_GL41=1 tests/horizons.sh` tries what Macs use, `CANVAS=1 tests/menu.sh` the menu of Windows
and Mac. `tests/game.sh` runs a stand-in for the game in a hidden screen and needs gamescope, SDL3,
an NVIDIA card and `./build.sh --frame-generation`. `SDL3=/path/to/libSDL3.so.0 tests/game.sh plain`
does with Xvfb and no graphics card.

## License

Hytale Horizon is under the [MIT license](LICENSE): use it, change it and build on it, as long as you
keep the notice with Lizantros' name. A few files keep their own license:

- the Cantarell font in `files/fonts`: [SIL Open Font License](files/fonts/Cantarell-OFL.txt);
- Khronos' OpenGL headers in `src/khronos`: the notices are in the files.

NVIDIA's frame generation library and headers are not part of this repository. Those who build or add
that part download them from NVIDIA, under NVIDIA's own license.
