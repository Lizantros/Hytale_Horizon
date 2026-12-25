// Hytale Horizon adds this to a few of the game's own shaders. See src/hook/shaders.c.
uniform sampler2D uHookHorizon;
uniform int uHookHorizonValid;
uniform int uHookHorizonDiving; // 1 while the camera is under water
uniform vec2 uHookHorizonLooks; // seconds of the waves on distant water, negative for water without any; light of the lamps
uniform samplerBuffer uHookHorizonShade; // see src/horizons/horizons.h
uniform vec4 uHookHorizonShadeAt[2]; // near and far: origin x and z, twice the place of the map and 1 more when turned, strength
uniform int uHookHorizonCascades; // of the game's own shadows, 0 while that is not known
uniform samplerBuffer uHookHorizonFog; // see horizonKnown
uniform vec2 uHookHorizonFogAt; // the farthest that is drawn, 0 for the game's fog; side of the above

#ifndef HORIZON_VERTEX
bool horizonCovers()
{
    // Also where this terrain only begins to take over from the game's: the sky must not show
    // between the two, around trees or through the game's water.
    return uHookHorizonValid != 0 && texelFetch(uHookHorizon, ivec2(gl_FragCoord.xy), 0).a > 0.0;
}
// Blocks of water below its surface, 0 where that is not known: see hv_blocks in horizons/voxels.h.
float horizonDepth(uint info)
{
    if ((info & 65536u) == 0u) return 0.0;
    float steps = float(info & 31u);
    return steps + steps * steps / 16.0;
}
// Blocks of water below the surface there, straight down, up to 91. 0 where there is no distant water or its bottom is
// not known: then it is best taken as deep.
#define HORIZON_DEPTH 1
float horizonReadDepth(vec2 uv)
{
    if (uHookHorizonValid == 0 || any(lessThan(uv, vec2(0.0))) || any(greaterThanEqual(uv, vec2(1.0)))) return 0.0;
    vec4 surface = texelFetch(uHookHorizon, ivec2(uv * vec2(textureSize(uHookHorizon, 0))), 0);
    return surface.a > 0.0 ? horizonDepth(uint(surface.g)) : 0.0;
}
// The depth of what belongs behind all land under water. Not quite the farthest, so that it still shows on nothing.
float horizonBehind() { return uHookHorizonDiving != 0 ? 0.999999 : gl_FragCoord.z; }
// How much of the game's water has turned into the distant water that lies just behind it.
float horizonWater()
{
    if (uHookHorizonValid == 0 || uHookHorizonDiving != 0) return 0.0;
    vec4 surface = texelFetch(uHookHorizon, ivec2(gl_FragCoord.xy), 0);
    return surface.a > 0.0 && (uint(surface.g) & 65536u) != 0u ? smoothstep(0.3, 1.0, surface.b) : 0.0;
}
#endif
// Without fog, as for the blocks shown in menus, the game has no FogParams. macOS takes neither an
// unknown name nor a comment after #if.
#ifdef USE_FOG
#if USE_FOG
#define HORIZON_HAS_FOG
#endif
#endif
#ifdef USE_SKY_AMBIENT
#if USE_SKY_AMBIENT
#define HORIZON_HAS_AMBIENT
#endif
#endif
// Not drawn at all where the player turned the game's own shadows off, or the distance would be darker.
#define HORIZON_DARKEST 0.5
#ifdef USE_DEFERRED_SHADOW
#if USE_DEFERRED_SHADOW
#ifdef SunShadowIntensity
#undef HORIZON_DARKEST
#define HORIZON_DARKEST max(0.5, SunShadowIntensity)
#endif
#else
#undef HORIZON_DARKEST
#define HORIZON_DARKEST 1.0
#endif
#endif
#ifdef USE_CLOUDS_SHADOWS
#if USE_CLOUDS_SHADOWS
#define HORIZON_HAS_CLOUDS
#endif
#endif
#ifdef HORIZON_FOG
#ifdef HORIZON_HAS_FOG
// How well the land around a place is known: 1 inside, 0 where it ends. See HzFog in src/horizons/horizons.h.
float horizonKnown(vec2 place)
{
    int side = int(uHookHorizonFogAt.y);
    vec2 at = place / 32.0 - 0.5, part = fract(at);
    ivec2 low = ivec2(floor(at)) & (side - 1);
    // One read for all four corners: the game asks for each vertex of its terrain.
    vec4 corner = texelFetch(uHookHorizonFog, low.y * side + low.x);
    vec2 both = mix(corner.xz, corner.yw, part.y);
    return mix(both.x, both.y, part.x);
}
// How much of the game's fog gives way there: all of it where the land is known, and only if that goes
// on beyond the game's own. None under water, where that is 0.
float horizonOpen(vec3 ray)
{
    if (uHookHorizonFogAt.x <= max(FogParams.y, 1.0)) return 0.0;
    return clamp(uHookHorizonFogAt.x / max(FogParams.y, 1.0) - 1.0, 0.0, 1.0) * horizonKnown(CameraPosition.xz + ray.xz);
}
// The game's fog hides the end of its terrain. It belongs to where the known land ends, whatever the
// direction, and to the farthest that is drawn. In between stays what the game shows right before the camera.
vec4 horizonFog(vec3 ray)
{
    float open = horizonOpen(ray), distance = length(ray), range = FogParams.y - FogParams.x;
    if (open <= 0.0 || FogParams.y <= 0.0 || range <= 0.0) return FogParams;
    // Clear is what the game takes for the way to the end of the fog: 0 for nothing but fog. Along the
    // ground, as from high above the ground below is not at the end.
    float clear = clamp((FogParams.y - distance) / range, 0.0, 1.0), end = uHookHorizonFogAt.x;
    float beyond = min(FogParams.y / range, 1.0) * clamp((end - length(ray.xz)) / (0.4 * end), 0.0, 1.0);
    clear = max(clear, beyond * open);
    // A fog of one block that gives just that. The second fog thickens all the way: little of it is left.
    return vec4(distance + clear - 1.0, distance + clear, FogParams.z * mix(1.0, 2.0 * end / FogParams.y, open), FogParams.w);
}
// The fog of the place is made for the few blocks the game shows. Near by it stays as it is, and
// further away it stops growing.
vec4 horizonMood(vec3 ray)
{
    float far = horizonOpen(ray), near = max(FogParams.y, 192.0) * 0.25;
    float distance = max(length(ray), 0.001), beyond = max(distance - near, 0.0);
    float seen = min(distance, near) + beyond / (1.0 + beyond * far / near);
    return vec4(FogMoodParamsA.x, FogMoodParamsA.y * seen / distance, FogMoodParamsA.zw);
}
#endif
#endif
#ifdef HORIZON_SURFACE
// Slope of a surface of bumps one unit wide, about 1 at most.
vec2 horizonBumps(vec2 p)
{
    ivec2 cell = ivec2(floor(p));
    vec4 height;
    for (int i = 0; i < 4; i++) {
        uint n = uint((cell.x + (i & 1)) * 73856093) ^ uint((cell.y + (i >> 1)) * 19349663);
        n = (n ^ (n >> 15)) * 0x2c1b3c6du;
        n ^= n >> 12;
        height[i] = float(n & 65535u) / 65535.0;
    }
    vec2 f = fract(p), s = f * f * (3.0 - 2.0 * f);
    return 6.0 * f * (1.0 - f) * (height.yz - height.x + (height.x - height.y - height.z + height.w) * s.yx) * 0.67;
}
// Distant water reflects the sky, the more the flatter one looks at it, and the sun on its waves.
vec3 horizonReflect(vec3 color, vec3 ray, float sky, float lit)
{
    vec3 way = normalize(ray);
    float height = max(-way.y, 0.02);
    // Waves smaller than a pixel only blur the sun.
    float pixel = length(ray) * 1.2 / float(textureSize(uHookHorizon, 0).y) / sqrt(height);
    vec2 slope = vec2(0.0), at = ray.xz + CameraPosition.xz;
    float width = 23.0, blur = 0.004;
    for (int i = 0; i < 3; i++) {
        float shown = 1.0 / (1.0 + 4.0 * pixel * pixel / (width * width));
        slope += 0.05 * shown * horizonBumps(at / width + uHookHorizonLooks.x * vec2(0.9, 0.5) / sqrt(width));
        blur += 0.003 * (1.0 - shown * shown);
        at = mat2(0.8, 0.6, -0.6, 0.8) * at;
        width *= 0.37;
    }
    vec3 normal = normalize(vec3(-slope.x, 1.0, -slope.y));
    float mirror = 0.02 + 0.8 * pow(1.0 - clamp(dot(normal, -way), 0.0, 1.0), 5.0);
    // The sky there, with the colors that the game's fog takes from it.
    vec3 up = reflect(way, normal);
    up.y = abs(up.y);
    vec3 above = mix(mix(FogBackColor.rgb, FogFrontColor.rgb, dot(up, SunPositionWS) * 0.5 + 0.5), FogTopColor.rgb, clamp(up.y * 1.25, 0.0, 1.0));
    // How many of the waves have the slope that shows the sun.
    vec3 between = normalize(SunPositionWS - way + vec3(0.0, 0.0001, 0.0));
    vec2 off = between.xz / max(between.y, 0.05) + slope;
    float sun = exp(-dot(off, off) / blur) / (12.6 * blur * height) * (0.02 + 0.98 * pow(1.0 - clamp(dot(between, -way), 0.0, 1.0), 5.0));
    sun = sun / (2.0 + sun) * smoothstep(0.0, 0.1, SunPositionWS.y); // never a plain white
    return mix(color, above, mirror * sky) + SunLightColor.rgb * SunLightColor.a * sun * sky * lit;
}
vec3 horizonNormal(uint info)
{
    if ((info & 65536u) != 0u) return vec3(0.0, 1.0, 0.0);
    vec2 p = vec2(info & 255u, (info >> 8) & 255u) / 127.0 - 1.0;
    vec3 normal = vec3(p.x, 1.0 - abs(p.x) - abs(p.y), p.y);
    if (normal.y < 0.0) normal.xz = (1.0 - abs(normal.zx)) * vec2(normal.x < 0.0 ? -1.0 : 1.0, normal.z < 0.0 ? -1.0 : 1.0);
    return normalize(normal);
}
// The light of lamps in the lowest bits of a color, as in horizons/voxels.h.
vec3 horizonLamps(uint color)
{
    uvec3 steps = uvec3(color, color >> 8, color >> 17) & uvec3(7u, 7u, 3u);
    vec3 light = vec3(steps * steps) / vec3(49.0, 49.0, 9.0);
    if (steps.x == 1u) light.x = 0.05; // what much of the open ground has, see TRACE in horizons/voxels.c
    if (steps.y == 1u) light.y = 0.05;
    if (steps.x == steps.y && steps.z == steps.x >> 1) light.z = light.x; // white, see hv_white
    return 2.0 * light * uHookHorizonLooks.y;
}
// How much of the sun gets there, past the hills around.
// The height up to which it is dark, and how much this map has to say here. `at`: in its cells.
vec2 horizonDark(vec3 place, vec4 map, float size)
{
    vec2 at = (place.xz - map.xy) / size - 0.5;
    int turned = int(map.z) & 1;
    if (turned != 0) at = at.yx;
    float inside = map.w * clamp((510.0 - max(abs(at.x - 511.5), abs(at.y - 511.5))) / 48.0, 0.0, 1.0);
    if (inside <= 0.0) return vec2(0.0);
    ivec2 cell = ivec2(floor(at));
    int first = ((int(map.z) >> 1) * 1024 + cell.y) * 1024 + cell.x;
    vec2 low = vec2(texelFetch(uHookHorizonShade, first).r, texelFetch(uHookHorizonShade, first + 1).r);
    vec2 high = vec2(texelFetch(uHookHorizonShade, first + 1024).r, texelFetch(uHookHorizonShade, first + 1025).r);
    vec2 part = fract(at), dark = mix(low, high, part.y);
    return vec2(mix(dark.x, dark.y, part.x), inside);
}
// What the game leaves of the light in full shadow. Its own shadows grow fainter all the way to where they end.
float horizonGame(vec3 ray)
{
#ifdef HORIZON_HAS_CASCADES
    float end = uHookHorizonCascades > 0 ? SunShadowCascadeStats[uHookHorizonCascades - 1].x : 0.0;
    if (end > 0.0) return max(SunShadowIntensity, pow(clamp(length(ray) / end, 0.0, 1.0), uHookHorizonCascades <= 2 ? 0.15 : 0.75));
#endif
    return 1.0;
}
// Shadows are fainter where little of the sky's light gets, as in the game.
float horizonIndoors(float shadow, float sky) { return mix(shadow, 1.0, clamp(0.1 / max(sky, 0.001), 0.0, 1.0)); }
float horizonSun(vec3 ray)
{
    // Ground that is only a little uneven stays bright, by the size of the cells. The far map only
    // where the near one has an end, so nearly all pixels read one of them.
    vec3 place = CameraPosition + ray;
    vec2 near = horizonDark(place, uHookHorizonShadeAt[0], 2.0);
    // Close below the height where the sun gets, among leaves, it is only half dark.
    float below = near.x - place.y, dark = near.y * smoothstep(1.5, 5.0, below) * mix(0.4, 1.0, smoothstep(4.0, 9.0, below));
    if (near.y < uHookHorizonShadeAt[1].w) {
        vec2 far = horizonDark(place, uHookHorizonShadeAt[1], 8.0);
        below = far.x - place.y;
        dark += max(far.y - near.y, 0.0) * smoothstep(4.0, 14.0, below) * mix(0.4, 1.0, smoothstep(12.0, 20.0, below));
    }
    return mix(1.0, min(HORIZON_DARKEST, 1.0), dark);
}
// Whether someone or something of the game stands in front of the distant terrain, both from the camera.
bool horizonInFront(vec3 ray, vec3 position)
{
    vec3 behind = ray - position;
    float gap = dot(behind, normalize(CameraDirection.xyz));
    return gap > 3.0 && max(abs(behind.y), 0.05 * gap) > 1.2;
}
#ifndef HORIZON_GUEST // shaders of other mods light it themselves, see interface.glsl
#ifdef HORIZON_HAS_CLOUDS
// The shadows of the game's clouds have no end, and move over near and distant land alike.
float horizonClouds(vec3 ray, float sky)
{
    if (IsCameraUnderwater == 1.0) return 1.0; // the texture has another use there
    vec2 at = (CameraPosition.xz + ray.xz) * CloudsShadowScale + vec2(CloudsShadowAnimTime);
    return 1.0 - textureLod(uTopDownProjectionTexture, at, CloudsShadowBlurriness).a * CloudsShadowIntensity * sky;
}
#endif
#ifdef HORIZON_PACK
vec3 horizonPacked(vec3 standard);
#endif
// See horizons/voxel.frag for the format, and the game's MapChunkVS.glsl for the light.
void horizonShade(vec2 uv, out vec4 result, out vec3 ray)
{
    vec4 surface = texelFetch(uHookHorizon, ivec2(gl_FragCoord.xy), 0);
    uint color = uint(surface.r), info = uint(surface.g);
    bool lit = (info & (1u << 23)) != 0u, shines = lit && (color & 0x070707u) == 0x070707u && uHookHorizonLooks.y > 0.0;
    vec3 lamps = lit ? horizonLamps(color) : vec3(0.0);
    if (lit) color = (color & 0xf8f8f8u) | 0x040404u;
    vec3 albedo = vec3(color & 255u, (color >> 8) & 255u, color >> 16) / 255.0;
    vec3 normal = horizonNormal(info);
    float sky = float((info >> 17) & 15u) / 15.0;
    vec4 point = InvViewProjectionMatrix * vec4(uv * 2.0 - 1.0, 0.5, 1.0);
    ray = point.xyz / point.w;
    ray *= surface.a / max(dot(ray, normalize(CameraDirection.xyz)), 0.0001);
    float sun = horizonSun(ray);
    float exposition = 0.6 + max(0.4 * clamp(normal.y, 0.0, 1.0), 0.2 * abs(normal.z));
    if ((info & (1u << 21)) != 0u) exposition = 1.0; // leaves are as bright on all sides
#ifdef HORIZON_HAS_CASCADES
    else if (dot(normal, SunPositionWS) < 0.0) sun = min(sun, horizonGame(ray));
#endif
    sun = horizonIndoors(sun, sky);
    // The game keeps this light in a texture that ends at 1.
    vec3 light = min(vec3(1.0), max(SunLightColor.rgb * SunLightColor.a * sky, lamps) * exposition);
#ifdef HORIZON_HAS_AMBIENT
    light += computeSkyAmbient(normal, SunPositionWS, AmbientBackColor, AmbientFrontColor, AmbientIntensity, sky);
#endif
    light *= sun; // shadows take from all of it
#ifdef HORIZON_HAS_CLOUDS
    if ((info & 65536u) == 0u) light *= horizonClouds(ray, sky);
#endif
    result.rgb = shines ? albedo : albedo * light; // lava needs no light
    if ((info & 65536u) != 0u) { // as the game's, which is darker where it is deep, and shows its bed where it is not
        float depth = horizonDepth(info), through = depth > 0.0 ? exp(-0.35 * depth / max(-normalize(ray).y, 0.2)) : 0.0;
        result.rgb = mix(result.rgb * 0.75, result.rgb * 0.4 + vec3(0.33, 0.3, 0.2) * light, through);
    }
    if (uHookHorizonLooks.x >= 0.0 && (info & 65536u) != 0u && ray.y < 0.0 && uHookHorizonDiving == 0) result.rgb = horizonReflect(result.rgb, ray, sky, sun);
#ifdef HORIZON_PACK
    result.rgb = horizonPacked(result.rgb);
#endif
#ifdef HORIZON_HAS_FOG
    vec4 fog = computeFog(ray, CameraPosition, SunPositionWS, FogTopColor.rgb, FogFrontColor.rgb, FogBackColor.rgb,
                          horizonFog(ray), horizonMood(ray), FogHeightDensityAtViewer, uFogNoiseTexture, SceneBrightness.r);
    result.rgb = mix(result.rgb, fog.rgb, fog.a);
    shines = shines && fog.a < 0.9; // as in the game
#endif
    result.a = packGBufferMeta(false, shines);
}
bool horizonSurface(vec2 uv, out vec4 result)
{
    if (!horizonCovers()) return false;
    vec3 ray;
    horizonShade(uv, result, ray);
    return true;
}
// As the game's shadows grow fainter, those of the distance take over what they lose: on its own terrain too,
// so that there is no ring without any between the two. Nearby this reads nothing. `sky`: 0 for what glows.
vec3 horizonTakeOver(vec3 color, vec3 ray, float sky)
{
#ifdef HORIZON_HAS_CASCADES
    float game = horizonGame(ray), left = uHookHorizonCascades > 0 ? min(HORIZON_DARKEST, 1.0) : 1.0;
    if (sky <= 0.0 || left >= game) return color;
    left = horizonSun(ray);
    if (left >= game) return color;
    left = horizonIndoors(left, sky) / horizonIndoors(game, sky);
#ifdef HORIZON_HAS_FOG
    vec4 fog = computeFog(ray, CameraPosition, SunPositionWS, FogTopColor.rgb, FogFrontColor.rgb, FogBackColor.rgb,
                          horizonFog(ray), horizonMood(ray), FogHeightDensityAtViewer, uFogNoiseTexture, SceneBrightness.r);
    return mix(min(fog.rgb * fog.a, color), color, left); // there is no shadow on the fog
#else
    return color * left;
#endif
#else
    return color;
#endif
}
// Towards the end of the game's terrain, its color turns into that of the distant one.
void horizonBlend(vec2 uv, vec3 position, float sky, inout vec4 color)
{
    if (uHookHorizonValid == 0) return;
    color.rgb = horizonTakeOver(color.rgb, position, sky);
    float share = texelFetch(uHookHorizon, ivec2(gl_FragCoord.xy), 0).b;
    if (share <= 0.0) return;
    vec4 other;
    vec3 ray;
    horizonShade(uv, other, ray);
    if (horizonInFront(ray, position)) return;
    // Under the game's water that is the bottom, which has to be gone before the water above it goes
    // (see horizonWater): in between one would look through both.
    if ((uint(texelFetch(uHookHorizon, ivec2(gl_FragCoord.xy), 0).g) & 65536u) != 0u) share = smoothstep(0.0, 0.3, share);
    color.rgb = mix(color.rgb, other.rgb, share);
}
#endif
#endif
