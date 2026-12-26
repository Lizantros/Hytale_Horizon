# Shaders and distant terrain

Horizon draws distant terrain into a picture of its own, and the game's lighting puts it where the sky
would be. There are two ways to change how it looks:

- **A shader pack** is one file that colors distant terrain. Everything else stays as in the game.
- **A shader mod** that replaces shaders of the game can ask for distant terrain in any of them, and
  light it like the rest of its world.

Without either, the graphics card gets the same work as before. This is version 1 of the interface. What is
described here stays; a later version may add to it.

## A shader pack

Put a file `land.glsl` into the folder `.horizon/shaderpack`, beside `.horizon/files`, and start the game
again. An update of Horizon leaves that folder alone. To go back, take the file away. It holds one
function, called for each pixel of distant terrain:

```glsl
// A colder light, and more of it from the sky.
vec3 packLand(HorizonSurface land, vec3 standard)
{
    if (land.shines) return standard;
    float far = smoothstep(500.0, 3000.0, length(land.position));
    vec3 sky = land.albedo * FogTopColor.rgb * land.sky * (0.5 + 0.5 * land.normal.y);
    return mix(standard, standard * vec3(0.85, 0.95, 1.1) + 0.3 * sky, far);
}
```

`standard` is the color that Horizon gives without a pack. The fog of the game comes on top of the result, so
that distant terrain still ends in the sky. A result that is not a number is replaced by `standard`.

The file may hold more functions and constants. Their names must not begin with `horizon` or `uHook`.
Of the game, it can use the scene: `CameraPosition`, `SunPositionWS`, `SunLightColor`, `FogTopColor`,
`FogFrontColor` and what else is in its `SceneData_inc.glsl`. That belongs to the game and can change with it.

## A shader mod

Write this line into a fragment or vertex shader, after the scene data of the game is declared and outside
of any function:

```glsl
#pragma horizon 1
```

Without Horizon, drivers skip a pragma they do not know. With it, the line becomes the interface below, and
`HORIZON` is defined as its version. A lighting shader then looks like this:

```glsl
#ifdef HORIZON
    HorizonSurface land;
    if (depth >= 1.0 && horizonRead(texCoords, land)) { // where the game has only sky
        outColor = vec4(land.albedo * (land.sun * land.sky * SunLightColor.rgb * SunLightColor.a + land.lamps), 0.0);
        return;
    }
#endif
```

Horizon adds nothing else to a shader with this line, also where it would change that of the game. So the
mod has to do by itself what Horizon does there:

| Shader of the game | What to do |
|---|---|
| `DeferredFS` | Light distant terrain where there is only sky. Elsewhere mix it in by `land.share`, unless `horizonInFront(land.position, position)`. |
| `SkyFS`, `CloudsFS`, `BasicFS` for sun and moon | `if (horizonCovers()) discard;` |
| `SkyFS`, `BasicFS` beyond a depth of 0.9995 | `gl_FragDepth = horizonBehind();` so that the wall of fog around a camera under water hides no land. |
| `MapChunkFS` for water | Give way to what was drawn before by `horizonWater()`. |
| `DeferredFS` and `MapChunkVS` with the game's fog | Use `horizonFog(ray)` in place of `FogParams` and `horizonMood(ray)` in place of `FogMoodParamsA`. |

While the camera is under water, `horizonFog` and `horizonMood` give the game's own fog, which hides where its terrain
ends. A mod with another fog there has to hide that itself, on distant terrain too.

A mod that only changes the text of the game's lighting, and leaves what Horizon looks for, needs no such line:
`HORIZON` and the interface are there inside `main()`, and Horizon does its part as well. Functions
before `main()` cannot use them.

A shader that has neither the line nor the text Horizon looks for stays as it is, without distant terrain.

## The interface

```
struct HorizonSurface
    vec3 position   from the camera, in blocks, along the axes of the world
    vec3 normal     any direction, not only those of the faces of a block
    vec3 albedo     as in the color texture of the game's lighting
    vec3 lamps      the light of lamps and lava there
    float sky       how much of the light of the sky gets there, 0 to 1
    float sun       how much of the sun gets past the hills around, 0 to 1
    float share     how much it covers the terrain of the game, where there is any, 0 to 1
    bool water      seen from above
    bool leaves
    bool shines     lava and the like, which need no light
```

| In fragment shaders | |
|---|---|
| `bool horizonRead(vec2 uv, out HorizonSurface land)` | The distant terrain at a place of the picture, 0 to 1 from the lower left corner. False where there is none. |
| `float horizonReadDepth(vec2 uv)` | Blocks of distant water below its surface, straight down, up to 91; 0 where its bottom is not known. Only where `HORIZON_DEPTH` is defined, which came later. |
| `bool horizonCovers()` | Whether this pixel has distant terrain. |
| `bool horizonInFront(vec3 land, vec3 position)` | Whether something of the game at `position` stands in front of it. Both from the camera. |
| `float horizonWater()` | How much the water of the game has turned into distant water in this pixel. |

| Also in vertex shaders, where `USE_FOG` is 1 | |
|---|---|
| `vec4 horizonFog(vec3 ray)`, `vec4 horizonMood(vec3 ray)` | The fog of the game, moved behind distant terrain. `ray` goes from the camera to the place. |
| `float horizonEnd()` | How far terrain is drawn, in blocks; 0 without distant terrain. |

- The interface needs the game's names `CameraPosition`, `CameraDirection` and `InvViewProjectionMatrix`, and
  for the fog `FogParams` and `FogMoodParamsA`.
- The picture is made when the lighting begins, for all that comes after it in the same frame. Before, and
  while distant terrain is off, `horizonRead` and `horizonCovers` are false.
- Horizon knows the lighting by `uTopDownProjectionTexture` and `getSSAOValue(` in its text, and finds the
  depth by `uDepthTexture`. Keep these names.
- It uses the texture units 32, 40 and 41, and up to three more samplers in a shader.

## When something is wrong

A pack that does not compile or link is left out, and distant terrain looks as usual. A shader of a mod
falls back to its own text without the interface. In both cases `.horizon/horizon.log` has the
message of the driver. In those about a pack, `9` stands for `land.glsl`, followed by the line, on most drivers.
What compiles but takes too long can still slow the game down.

## How it compares

Distant Horizons for Minecraft gives shader packs programs of their own for its land and water
(`dh_terrain`, `dh_water`), its depth, and a define that tells they are there. Here the land is
already drawn when the lighting begins, so a pack does not draw it, and gets color, normal, light and
place of each pixel instead. `HORIZON` is that define.

## The biome around the player

In a solo world Horizon's add-on writes, once a second, where the player is. A mod that called `HorizonRegisterMod` gets
this even when the player did not choose land ahead; then no land is made. The file is
`<save>/mods/Horizon_LandAhead/<world>/land.txt`, one line:

```
Env_Zone1_Swamps 1720.2 96.7 -2996.0 1798297242
```

These are the name of the environment in the game's data, or `-` where a place has none, then x, y, z, and the seconds
since 1970. Caves have names of their own. The file is replaced as a whole, and deleted when the player leaves that
world. One that is more than about five seconds old was left by a crash: take the biome as unknown then, and also when
there is no file. That is always so in multiplayer, in a world open to others, and when the player switched the add-on
off in the world's list of mods. On Windows read it at once and close it, and allow others to delete it meanwhile.
