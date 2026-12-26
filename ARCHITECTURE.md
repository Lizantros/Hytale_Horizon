# How Hytale Horizon is built

The game links against `libSDL3`. The mod takes the place of that library, passes everything on to the
original beside it, and puts its own functions in front of a few: the swap of a frame, the input, and
`SDL_GL_GetProcAddress`, which lets it see the game's OpenGL calls. It never touches the game's files,
memory or network.

```
src/hook      between the game and everything else
src/horizons  distant terrain
src/menu      the menu and the frame counter
src/framegen  NVIDIA frame generation and Reflex, a library of its own that is optional
src/core      settings, files, clock, the log and crashes
src/gl        what OpenGL 4.1 lacks, for Macs
src/canvas    the few Cairo functions the menu needs, for Windows and macOS
src/windows   the few POSIX functions the mod needs, for Windows
addon         makes land ahead inside the server of solo worlds: Java, a mod of the game
files         shaders and fonts, installed in .horizon/files
```

Each part has one public header: `horizons/horizons.h`, `menu/menu.h` and `framegen/framegen.h`. Only
`src/hook` knows them all; the parts do not know each other. A module keeps its state in a `static`
struct, and its header says what others may do with it.

## A frame

1. `programs.c` recognises the shaders that matter when the game compiles them (`shaders.c`), and adds
   distant terrain to its lighting, sky and fog.
   `packs.c` holds the added lines, with the shader pack of the player when there is one. Shaders of other
   mods that ask for distant terrain get `interface.glsl` instead: see [SHADERS.md](SHADERS.md).
2. `camera.c` keeps copies of the scene data the game uploads.
3. `terrain.c` hands each terrain mesh the game draws to `hz_mesh`, and calls `hz_render` right before
   the lighting, which then mixes both by depth.
   `lights.c` reads the list of lights that belong to objects, `lamps.c` finds those that stand still, and
   `hz_lamps` lets them shine on the recorded land.
4. `hook.c`, at the swap: draws the compare view and the menu (`overlay.c`), then lets `generator.c`
   show the frame, or the game when frame generation is off.

## Distant terrain

| File | Task | Thread |
|---|---|---|
| `recorder.c`, `atlas.c` | copy meshes and block textures from the GPU, without waiting for it | render |
| `world.c` | owns all nodes, their files and levels; recognises worlds that servers do not name | worker |
| `voxels.c`, `lakes.c` | meshes to surfels, eight nodes to a coarser one, water that was lost; no OpenGL | worker |
| `falls.c` | the sides of falling water and lava: those that were lost, and those that only stood where the loaded land ended; no OpenGL | worker |
| `gaps.c` | ground for places that were never recorded, guessed from their edges, and how deep the water is; no OpenGL | worker |
| `crowns.c` | leaves for trees that were seen without: learns their shape and color from whole trees | worker |
| `likeness.c` | compares land made ahead with what the game draws there later, and tells the log where colors are off | worker |
| `glow.c` | light that is not in the recorded terrain: of lava, for terrain from before light was kept, and of objects | worker |
| `view.c`, `native.c` | what to draw: finer nearby, nothing where the game draws | render |
| `reach.c` | where the land is known, so that the game's fog stays off it | render |
| `pool.c`, `renderer.c`, `gpu.c` | surfels on the GPU, and the picture of them | render |
| `shade.c` | how high the shadows of hills and trees reach, from the nodes, for the lighting: a fine map nearby and a coarse one | render |
| `timer.c` | what that picture costs the graphics card, for the menu and the log | render |
| `compare.c`, `visit.c`, `place.c` | the compare view; opening, clearing and closing the folder of the world; where the player is | render |
| `ahead.c` | asks the add-on for land that was never seen, and finds the files with it | worker |
| `cull.c` | leaves out nodes that lie behind others: tested on the graphics card, in the same picture | render |
| `disk.c` | how much room the files take, while the menu shows it | its own |

A *node* is a cube of 32³ voxels. At level 0 it is a chunk of the game, and each level doubles the size
of a voxel, up to level 5. A *surfel* is one visible face, tuft of leaves or piece of water, in 8 bytes
(`voxels.h`). Files are `horizons/<world>/v<level>.<x>.<z>.bin`. When the meaning of their content
changes, raise `VERSION` in `world.c`: coarse levels are then made again from level 0 in the background,
and level 0 stays as it is, because the player would have to walk there again.

What the player chooses about the looks arrives in one `HzLooks` (`horizons.h`), from the settings in
`hook/terrain.c`, and the detail from `hook/pace.c`, which lowers it for a wanted frame rate. With `smooth`, a node
and its children are both drawn while one turns into the other, and share the pixels between them (`Part` in
`view.c`).

The game draws no leaves for the chunks farthest away. `crowns.c` guesses them, and a node of level 0
tells which it has in `childMask`: `HW_OWN` from the game, `HW_GROWN` guessed. Those of the game always win.

It does not hand over what it never drew either, such as the floor of a valley behind a hill. `gaps.c`
fills holes of up to 40,000 blocks that have known land all around: `HW_MENDED` in `childMask`, and
`hv_guessed` for the faces. Real ground removes the guess in its chunk. Land that just ends stays open.
The bottom of a lake that was only seen from above is guessed too, and the cliffs that go down to it, but only in chunks
that were never recorded (`sink` and `add_bed`).

Water has a fog of its own, which ends long before the land does. While the camera is in it, `hook/terrain.c` keeps the
end of the game's terrain from before and leaves all of that fog closed.

Whatever is no plain cube comes as a model: stairs, roofs, fences, statues, and what players make. There is no
list of them. `hv_chunk` looks at the model of each block from its six sides, on a grid of 8 x 8, and lays one flat
piece over what shows there (`HV_PATCH` in `voxels.h`): a slope stays a slope and a post stays thin. This is
for level 0 alone, and `voxel.vert` draws it. Coarser levels only take those that fill much of their block.
Land from before that has whole blocks in their place until it is seen again.

A chunk can have several transparent meshes, for water, lava and crystals. `recorder.c` records them together,
as soon as a whole picture has shown which there are, and the worker takes meshes in the order they were recorded.
The game does not tell when a mesh is gone: `gone` in `recorder.c` sees that it is not drawn any more. Falling
water and lava keep their sides as faces (`hv_falls`), solid from afar. The water itself keeps its depth down to the
ground, in 31 steps up to 91 blocks (`hv_depth`), so that it can look shallow or deep.

Where the game's terrain turns into the distant one, its water goes last: first the bottom under it, then the
water itself, or one would see through both. The mask in `native.c` also tells where the game has no water yet.

The worker owns the nodes. The render thread reads them under `hw_lock`, and only tries to take it: when
the worker is busy, the last view serves again.

## Land ahead

In solo worlds, when the player chooses so, land appears that they have not seen yet. The game itself makes it, out of
the seed: Horizon has no generator of its own. `addon/` is a mod for the game's server in Java. `hook/addon.c` puts it
among the mods of the game and switches it on in the settings of a solo world just before that opens. It does so once for
each world, even where the list of mods says "off": after that, what the list says is the player's choice.

The add-on lets the world's generator work out chunks at low priority, two at a time, and throws them away once it has
written what shows of them: nothing is loaded, changed or saved in the world. The files are those of level 0 of
`world.c`, for 8 by 8 chunks. `take_ahead` in `world.c` puts them where nothing was recorded, and deletes them.
`ahead.h` tells which files both sides share. `Whereabouts.java` tells other mods which biome the player is in.

**Never in multiplayer.** `place.c` names no folder for a server or a passing dimension, so nothing is asked for. The
add-on does nothing on a server, and stops for good once a solo world is opened to others. Caves are left out: whatever
lies under four solid blocks counts as solid (`Surface.java`).

`addon/api` holds the names and types of the server that the add-on uses, to compile against, and none of its code. When
an update of the game changes one of them, the add-on says so in the server's log and gives up; the world goes on.

## The buttons on pages of the game

`hook/settings_page.c` finds the game's settings page, and the one for a new world, by their shape: four times a second, and only while the game shows
the pointer, it reads the quads of the interface that the game draws. `menu/buttons.c` draws the buttons with the game's
own pictures, read from its folder on the player's computer; `menu/image.c` decodes them. Nothing of the game is in our
downloads. When an update changes the page and it is no longer found, the buttons are gone and the key still works.

Another mod in the same game gets a button in the same row with one call, from any thread, once the game draws:

```c
int HorizonRegisterMod(const char *name, void (*open)(void), int (*isOpen)(void)); // 1: Horizon draws the button
```

Both functions are called while Horizon holds a lock, so they may only set or read a flag, and not call Horizon.
The buttons are hidden while `isOpen` returns something other than 0.

## Frame generation

`hook/generator.c` loads `.horizon/framegen/horizon-framegen.so`, or `.dll` on Windows, when it is there
and the card is one of NVIDIA's, and calls it through the table in `framegen.h`; without it, the menu does not mention it. In
the library, `overlay.c` holds all that is special to Linux windows, `windows/overlay.c` the same for
Windows, and `ngx.c` loads DLSS. Vulkan and OpenGL share pictures through file descriptors on Linux and
handles on Windows. The Windows version compiles and passes `tests/overlay.c`, but has not run on an
NVIDIA card yet. Raise `HF_VERSION` when the table changes.

## When something goes wrong

`core/log.c` writes `.horizon/horizon.log`, the first thing to ask a player for. A thread of its own
does the writing, so a line costs the game some microseconds.

- Whatever fails says so with `log_line(PROBLEM "cannot ...")`; `tests/check.sh` looks for messages that
  forget it. Each kind of problem is written three times, then when its number doubles, and the last line
  tells how many there were. So it is safe to log a failure that comes back in every frame.
- The log of the run before stays as `horizon.previous.log`, or as `horizon.crashed.log` when it was cut
  short: that one has no last line `ended, problems: 0`.
- `core/crash.c` adds where the mod crashed, when it was the mod. `addr2line -f -e <library> <place>`
  gives the function; for Windows add the ImageBase that `objdump -p` tells to the place.
- The menu copies the log (`log_copy`), shortened to what a report on GitHub takes, with the end of the crashed one
  when the run before was cut short.
- Players share their logs. `log.c` takes the player's name and folders out of every line, and nobody
  writes the names of worlds or servers.
- Files of the terrain that cannot be read are put aside as `.damaged`, never written over.

## Rules

- What SHADERS.md promises to shader packs and other mods stays as it is. Without them, no shader may change.
- OpenGL functions above 4.1 need a replacement in `gl/gl41.c`, and Cairo functions one in `src/canvas`.
- The library must load with the glibc of the Flatpak runtime; `build.sh` checks that.
- Prefixes: `hz_` distant terrain, `hw_` its worker, `hv_` voxels, `hc_` crowns, `hg_` glow, `hl_` lakes,
  `hs_` the sides of falls, `hm_` gaps, `hp_` place,
  `hf_` frame generation.
- Run `tests/all.sh` before each push. GitHub runs it too, and the tests for Windows and macOS.
- A bug that is fixed gets a test that fails without the fix.
