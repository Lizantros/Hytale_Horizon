// Hytale Horizon adds this to a few of the game's own shaders. See src/shaders.c.
uniform sampler2D uHookHorizon;
uniform int uHookHorizonValid;
uniform float uHookHorizonReach[32];

#ifndef HORIZON_VERTEX
bool horizonCovers()
{
    if (uHookHorizonValid == 0) return false;
    vec4 surface = texelFetch(uHookHorizon, ivec2(gl_FragCoord.xy), 0);
    // Where the game has its own terrain, the edges of this one come in as fine grain.
    return surface.a > 0.0 && surface.b > fract(52.9829189 * fract(dot(floor(gl_FragCoord.xy), vec2(0.06711056, 0.00583715))));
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
// The game's fog hides the end of its terrain. Move it to where the known terrain ends.
vec4 horizonFog(vec3 ray)
{
    float sector = atan(ray.z, ray.x) * (32.0 / 6.28318531) + 31.5;
    int first = int(floor(sector));
    float end = mix(uHookHorizonReach[first & 31], uHookHorizonReach[(first + 1) & 31], fract(sector));
    float scale = max(end / max(FogParams.y, 1.0), 1.0);
    return vec4(FogParams.xyz * scale, FogParams.w);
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
                          horizonFog(ray), FogMoodParamsA, FogHeightDensityAtViewer, uFogNoiseTexture, SceneBrightness.r);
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
