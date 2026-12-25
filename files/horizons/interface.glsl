// What the shaders of others may use of distant terrain, after game.glsl. SHADERS.md explains it: what
// is written there stays as it is, so raise HORIZON there, here and in src/hook/shaders.h when it cannot.
#define HORIZON 1
#ifdef HORIZON_SURFACE
struct HorizonSurface {
    vec3 position; // from the camera, in blocks
    vec3 normal;
    vec3 albedo; // as in the color texture of the game's lighting
    vec3 lamps;  // the light of lamps there
    float sky;   // how much of the light of the sky gets there
    float sun;   // how much of the sun gets past the hills around
    float share; // how much it covers the terrain of the game, where there is any
    bool water, leaves, shines;
};
// The distant terrain at a place of the picture, 0 to 1 from its lower left corner. False where there is none.
bool horizonRead(vec2 uv, out HorizonSurface land)
{
    land = HorizonSurface(vec3(0.0), vec3(0.0, 1.0, 0.0), vec3(0.0), vec3(0.0), 0.0, 1.0, 0.0, false, false, false);
    if (uHookHorizonValid == 0 || any(lessThan(uv, vec2(0.0))) || any(greaterThanEqual(uv, vec2(1.0)))) return false;
    vec2 size = vec2(textureSize(uHookHorizon, 0));
    vec2 pixel = floor(uv * size);
    vec4 surface = texelFetch(uHookHorizon, ivec2(pixel), 0); // see voxel.frag
    if (surface.a <= 0.0) return false;
    uint color = uint(surface.r), info = uint(surface.g);
    if ((info & (1u << 23)) != 0u) {
        land.lamps = horizonLamps(color);
        land.shines = (color & 0x070707u) == 0x070707u && uHookHorizonLooks.y > 0.0;
        color = (color & 0xf8f8f8u) | 0x040404u;
    }
    land.albedo = vec3(color & 255u, (color >> 8) & 255u, color >> 16) / 255.0;
    land.normal = horizonNormal(info);
    land.sky = float((info >> 17) & 15u) / 15.0;
    // The bottom goes before the game's water above it, see horizonWater in game.glsl.
    land.share = (uint(surface.g) & 65536u) != 0u ? smoothstep(0.0, 0.3, surface.b) : surface.b;
    land.water = (info & (1u << 16)) != 0u;
    land.leaves = (info & (1u << 21)) != 0u;
    vec4 point = InvViewProjectionMatrix * vec4((pixel + 0.5) / size * 2.0 - 1.0, 0.5, 1.0);
    land.position = point.xyz / point.w;
    land.position *= surface.a / max(dot(land.position, normalize(CameraDirection.xyz)), 0.0001);
    land.sun = horizonSun(land.position);
    return true;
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
#ifdef HORIZON_PACK
vec3 packLand(HorizonSurface land, vec3 standard); // of the shader pack
vec3 horizonPacked(vec3 standard)
{
    HorizonSurface land;
    if (!horizonRead(gl_FragCoord.xy / vec2(textureSize(uHookHorizon, 0)), land)) return standard;
    vec3 color = packLand(land, standard);
    // One pixel that is not a number would spread over the picture with the glow of the game.
    return any(isnan(color)) || any(isinf(color)) ? standard : max(color, vec3(0.0));
}
#endif
#endif
#ifdef HORIZON_HAS_FOG
// How far terrain is drawn, in blocks; 0 while there is none.
float horizonEnd() { return uHookHorizonFogAt.x; }
#endif
