// The scene data of a stand-in for the game, and its shaders for the lighting.
#pragma once

#define BLOCK                                                                                                                  \
    "layout(std140) uniform uboSceneDataBlock {\nmat4 a, b, ViewMatrix, ProjectionMatrix, ViewProjectionMatrix, InvViewMatrix, " \
    "InvViewProjectionMatrix, c;\nvec4 ProjInfos, Camera, CameraDirection, ViewportInfo, NearFarClip, TimeInfo, atlases[4], "     \
    "Sun, SunVS, SunLightColor, SunColor, AmbientFront, AmbientBack, FogTopColor, FogFrontColor, FogBackColor;\n"                \
    "vec4 FogParams;\nvec4 FogMoodParamsA, FogMoodParamsB, SceneBrightness; };\n#define CameraPosition Camera.xyz\n"            \
    "#define SunPositionWS Sun.xyz\n#define FogHeightDensityAtViewer FogMoodParamsB.x\n"                                      \
    "vec4 computeFog(vec3 ray, vec3 eye, vec3 sun, vec3 top, vec3 front, vec3 back, vec4 params, vec4 mood, float height, "      \
    "sampler2D noise, float bright) { return vec4(back, smoothstep(params.x, params.y, length(ray))); }\n"
static const char *screenVS = "#version 410 core\nout vec2 fragTexCoords;\nvoid main() {\nfragTexCoords = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0;\n"
    "gl_Position = vec4(fragTexCoords * 2.0 - 1.0, 0.0, 1.0); }\n";
static const char *lightingFS =
    "#version 410 core\n#define USE_FOG 1\nuniform sampler2D uTopDownProjectionTexture, uDepthTexture, uColorTexture, uFogNoiseTexture;\n" BLOCK
    "in vec2 fragTexCoords;\nout vec4 outColor;\nfloat packGBufferMeta(bool a, bool b) { return b ? 2.0 : 0.0; }\n"
    "float getSSAOValue(vec2 uv);\nvoid main() {\nvec2 texCoords = fragTexCoords;\nfloat depth = texture(uDepthTexture, texCoords).r;\n"
    "if (depth < 1.0) {\nvec4 color = texture(uColorTexture, texCoords) * getSSAOValue(texCoords);\n"
    "vec4 p = InvViewProjectionMatrix * vec4(texCoords * 2.0 - 1.0, 0.5, 1.0);\nvec3 positionFromCameraWS = p.xyz / dot(p.xyz, normalize(CameraDirection.xyz)) * depth * 1000.0;\n"
    "vec4 fog = computeFog(positionFromCameraWS, CameraPosition, SunPositionWS, FogTopColor.rgb, FogFrontColor.rgb, FogBackColor.rgb, FogParams, "
    "FogMoodParamsA, FogHeightDensityAtViewer, uFogNoiseTexture, SceneBrightness.r);\n"
    "outColor = mix(color, fog, fog.a * 0.2);\n} else {\ndiscard;\n}\n}\nfloat getSSAOValue(vec2 uv) { return 1.0; }\n";
