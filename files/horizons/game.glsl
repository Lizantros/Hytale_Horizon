// Hytale Horizon adds this to a few of the game's own shaders. See src/hook/shaders.c.
uniform sampler2D uHookHorizon;
uniform int uHookHorizonValid;
uniform samplerBuffer uHookHorizonFog; // see horizonKnown
uniform vec2 uHookHorizonFogAt; // the farthest that is drawn, 0 for the game's fog; side of the above

#ifndef HORIZON_VERTEX
bool horizonCovers()
{
    // Also where this terrain only begins to take over from the game's: the sky must not show
    // between the two, around trees or through the game's water.
    return uHookHorizonValid != 0 && texelFetch(uHookHorizon, ivec2(gl_FragCoord.xy), 0).a > 0.0;
}
// How much of the game's water has turned into the distant water that lies just behind it.
float horizonWater()
{
    if (uHookHorizonValid == 0) return 0.0;
    vec4 surface = texelFetch(uHookHorizon, ivec2(gl_FragCoord.xy), 0);
    return surface.a > 0.0 && (uint(surface.g) & 65536u) != 0u ? clamp(surface.b, 0.0, 1.0) : 0.0;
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
#ifdef HORIZON_FOG
#ifdef HORIZON_HAS_FOG
// How well the land around a place is known: 1 inside, 0 where it ends. See HzFog in src/horizons/horizons.h.
float horizonKnown(vec2 place)
{
    int side = int(uHookHorizonFogAt.y);
    vec2 at = place / 32.0 - 0.5, part = fract(at);
    ivec2 low = ivec2(floor(at)) & (side - 1), high = (low + 1) & (side - 1);
    vec2 near = vec2(texelFetch(uHookHorizonFog, low.y * side + low.x).r, texelFetch(uHookHorizonFog, low.y * side + high.x).r);
    vec2 far = vec2(texelFetch(uHookHorizonFog, high.y * side + low.x).r, texelFetch(uHookHorizonFog, high.y * side + high.x).r);
    vec2 both = mix(near, far, part.y);
    return mix(both.x, both.y, part.x);
}
// How much of the game's fog gives way there: all of it where the land is known, and only if that goes
// on beyond the game's own.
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
// See horizons/voxel.frag for the format, and the game's MapChunkVS.glsl for the light.
void horizonShade(vec2 uv, out vec4 result, out vec3 ray)
{
    vec4 surface = texelFetch(uHookHorizon, ivec2(gl_FragCoord.xy), 0);
    uint color = uint(surface.r), info = uint(surface.g);
    vec3 albedo = vec3(color & 255u, (color >> 8) & 255u, color >> 16) / 255.0;
    vec2 p = vec2(info & 255u, (info >> 8) & 255u) / 127.0 - 1.0;
    vec3 normal = vec3(p.x, 1.0 - abs(p.x) - abs(p.y), p.y);
    if (normal.y < 0.0) normal.xz = (1.0 - abs(normal.zx)) * vec2(normal.x < 0.0 ? -1.0 : 1.0, normal.z < 0.0 ? -1.0 : 1.0);
    normal = normalize(normal);
    float sky = float((info >> 17) & 15u) / 15.0;
    vec4 point = InvViewProjectionMatrix * vec4(uv * 2.0 - 1.0, 0.5, 1.0);
    ray = point.xyz / point.w;
    ray *= surface.a / max(dot(ray, normalize(CameraDirection.xyz)), 0.0001);
    vec3 light = SunLightColor.rgb * SunLightColor.a * sky * (0.6 + max(0.4 * clamp(normal.y, 0.0, 1.0), 0.2 * abs(normal.z)));
#ifdef HORIZON_HAS_AMBIENT
    light += computeSkyAmbient(normal, SunPositionWS, AmbientBackColor, AmbientFrontColor, AmbientIntensity, sky);
#endif
    result.rgb = albedo * light;
#ifdef HORIZON_HAS_FOG
    vec4 fog = computeFog(ray, CameraPosition, SunPositionWS, FogTopColor.rgb, FogFrontColor.rgb, FogBackColor.rgb,
                          horizonFog(ray), horizonMood(ray), FogHeightDensityAtViewer, uFogNoiseTexture, SceneBrightness.r);
    result.rgb = mix(result.rgb, fog.rgb, fog.a);
#endif
    result.a = packGBufferMeta(false, false);
}
bool horizonSurface(vec2 uv, out vec4 result)
{
    if (!horizonCovers()) return false;
    vec3 ray;
    horizonShade(uv, result, ray);
    return true;
}
// Towards the end of the game's terrain, its color turns into that of the distant one.
void horizonBlend(vec2 uv, vec3 position, inout vec4 color)
{
    if (uHookHorizonValid == 0) return;
    float share = texelFetch(uHookHorizon, ivec2(gl_FragCoord.xy), 0).b;
    if (share <= 0.0) return;
    vec4 other;
    vec3 ray;
    horizonShade(uv, other, ray);
    // Someone or something of the game stands in front: that stays.
    vec3 behind = ray - position;
    float gap = dot(behind, normalize(CameraDirection.xyz));
    if (gap > 3.0 && max(abs(behind.y), 0.05 * gap) > 1.2) return;
    color.rgb = mix(color.rgb, other.rgb, share);
}
#endif
