// Recognises the few shaders of the game that matter here, and adds to them what distant terrain
// needs: the terrain itself in the lighting, nothing of the sky in front of it, and the fog moved
// behind it. The rest of each shader stays as the game wrote it.
#include <stdlib.h>
#include <string.h>
#include "hook/shaders.h"
#include "horizons/voxels.h"

int shader_kind(const char *source, int vertex)
{
    static const struct { int kind, vertex; const char *has[2]; } known[] = {
        {SHADER_TERRAIN, 1, {"vertPositionAndDoubleSidedAndBlockId", "fragStaticLight"}},
        {SHADER_LIGHTING, 0, {"uTopDownProjectionTexture", "getSSAOValue("}},
        {SHADER_SKY, 0, {"uDrawSkySunMoonStars", "uStarsTexture"}},
        {SHADER_CLOUDS, 0, {"uUVMotionParams", "uCloudsTextureCount"}},
        {SHADER_QUAD, 0, {"uniform int uMipLevel", "USE_COLOR_AND_OPACITY"}},
        {SHADER_INTERFACE, 0, {"uMaskTextureAtlas", "fragScissor"}},
        {SHADER_FLUID, 0, {"#define ALPHA_BLEND 1", "vec3 baseRefractedColor"}},
        {SHADER_LIGHTS, 0, {"fetchClusterData(texCoords, depthVS,", "uLightIndicesOrDataBufferTexture"}},
    };
    for (unsigned i = 0; i < sizeof known / sizeof *known; i++)
        if (known[i].vertex == vertex && strstr(source, known[i].has[0]) && strstr(source, known[i].has[1])) return known[i].kind;
    return SHADER_OTHER;
}

int shader_mesh(const char *source)
{
    // Item models and previews use the same shader.
    if (strstr(source, "#define ANIMATED 1") || strstr(source, "#define USE_SCENE_DATA_OVERRIDE 1")) return -1;
    if (strstr(source, "#define ALPHA_BLEND 1")) return HV_MESH_FLUIDS;
    if (!strstr(source, "#define DEFERRED 1")) return -1;
    return strstr(source, "#define ALPHA_TEST 1") ? HV_MESH_MODELS : HV_MESH_BLOCKS;
}

typedef struct {
    int at, skip;     // where, and how much of the game's text goes away
    const char *text; // what comes instead
} Edit;

static char *apply(const char *source, const Edit *edit, int edits)
{
    size_t size = strlen(source) + 1;
    for (int i = 0; i < edits; i++) size += strlen(edit[i].text);
    char *result = malloc(size), *to = result;
    if (!result) return NULL;
    int from = 0;
    for (int i = 0; i < edits; i++) {
        memcpy(to, source + from, (size_t)(edit[i].at - from));
        to += edit[i].at - from;
        to = stpcpy(to, edit[i].text);
        from = edit[i].at + edit[i].skip;
    }
    strcpy(to, source + from);
    return result;
}

static const char *last(const char *text, const char *wanted)
{
    const char *found = NULL;
    while ((text = strstr(text, wanted))) found = text++;
    return found;
}

// All block textures lie side by side in one, with less than a texel to spare. Anisotropic filtering
// reads beyond that, and draws lines of the neighbours' colors between the blocks. It has no effect
// where the shader names the level of detail, which is the one the graphics card would take without it.
char *shader_seams(const char *source)
{
    static const char block[] = "texture(uTexture, vec3(fragTexCoords, fragAtlasPages.x))",
                      side[] = "texture(uTexture, vec3(fragMaskTexCoords, fragAtlasPages.y), -2)";
    static const char helper[] =
        "\nvec4 horizonTexel(vec3 at, vec2 across, vec2 down, float bias)\n{\n"
        "    vec2 size = vec2(textureSize(uTexture, 0).xy);\n"
        "    across *= size;\n    down *= size;\n"
        "    return textureLod(uTexture, at, 0.5 * log2(max(max(dot(across, across), dot(down, down)), 1e-8)) + bias);\n}\n";
    const char *entry = last(source, "void main()");
    if (!entry || !strstr(source, "uniform sampler2DArray uTexture;")) return NULL;
    Edit edit[8] = {{(int)(entry - source), 0, helper}};
    int edits = 1;
    for (const char *at = entry; edits < 8; edits++) {
        const char *a = strstr(at, block), *b = strstr(at, side), *next = !a || (b && b < a) ? b : a;
        if (!next) break;
        int mask = next == b, length = (int)(mask ? sizeof side : sizeof block) - 1;
        edit[edits] = (Edit){(int)(next - source), length,
                             mask ? "horizonTexel(vec3(fragMaskTexCoords, fragAtlasPages.y), dFdx(fragMaskTexCoords), dFdy(fragMaskTexCoords), -2.0)"
                                  : "horizonTexel(vec3(fragTexCoords, fragAtlasPages.x), dFdx(fragTexCoords), dFdy(fragTexCoords), 0.0)"};
        at = next + length;
    }
    return edits > 1 ? apply(source, edit, edits) : NULL;
}

// How open to the sky a place is, by what the game's lighting has worked out; nothing for what glows.
#define KNOWN "hasBloom ? 0.0 : sunOcclusion"
int shader_simplify(char *patched)
{
    static const char *const extras[] = {"#define HORIZON_HAS_CASCADES", "#define HORIZON_HAS_CLOUDS"};
    char *at = strstr(patched, KNOWN);
    if (at) {
        memset(at, ' ', sizeof KNOWN - 1);
        memcpy(at, "1.0", 3);
        return 1;
    }
    int changed = 0; // then without what follows the game's own shadows and clouds
    for (int i = 0; i < 2; i++)
        if ((at = strstr(patched, extras[i]))) {
            memset(at, ' ', strlen(extras[i]));
            changed = 1;
        }
    return changed;
}

char *shader_patch(const char *source, int kind, const char *extra)
{
    if (kind == SHADER_LIGHTS) return NULL;
    static const char fogOld[] = "FogBackColor.rgb, FogParams, FogMoodParamsA,", sky[] = "discard;",
                      ready[] = "#if ALPHA_BLEND && USE_OIT";
    const char *entry = last(source, "void main()"), *open = entry ? strchr(entry, '{') : NULL;
    if (!extra || !open || kind < SHADER_TERRAIN || kind >= SHADER_GUEST || kind == SHADER_INTERFACE) return NULL;
    // Blocks shown in menus have neither a scene nor its fog.
    if ((kind == SHADER_TERRAIN || kind == SHADER_FLUID) && strstr(source, "#define USE_SCENE_DATA_OVERRIDE 1")) return NULL;
    char *before = malloc(strlen(extra) + 256);
    if (!before) return NULL;
    int knows = strstr(open, "hasBloom") && strstr(open, "sunOcclusion"), lit = kind == SHADER_LIGHTING, fogged = lit || kind == SHADER_TERRAIN;
    strcpy(before, "\n");
    if (fogged) strcat(before, "#define HORIZON_FOG\n");
    if (lit) strcat(before, "#define HORIZON_SURFACE\n");
    if (lit && strstr(source, "vec4 SunShadowCascadeStats[") && strstr(source, "#define SunShadowIntensity")) strcat(before, "#define HORIZON_HAS_CASCADES\n");
    if (kind == SHADER_TERRAIN) strcat(before, "#define HORIZON_VERTEX\n");
    strcat(strcat(before, extra), "\n");
#define AT(place) (int)((place) - source)
    Edit edit[5] = {{AT(entry), 0, before}};
    int edits = 1;
    char *result = NULL;
    if (fogged) {
        const char *fog = strstr(open, fogOld), *miss = lit ? last(open, sky) : NULL; // the branch for the sky
        if (!fog || !strstr(source, "vec4 FogParams;") || (lit && (!miss || miss < fog))) goto done;
        edit[edits++] = (Edit){AT(fog), sizeof fogOld - 1, "FogBackColor.rgb, horizonFog(positionFromCameraWS), horizonMood(positionFromCameraWS),"};
        if (lit) {
            // At the end of the branch before the one for the sky.
            const char *end = miss;
            while (end > fog && strncmp(end, "else", 4)) end--;
            while (end > fog && *end != '}') end--;
            if (end == fog) goto done;
            edit[edits++] = (Edit){AT(end), 0, knows ? "    horizonBlend(texCoords, positionFromCameraWS, " KNOWN ", outColor);\n    "
                                                     : "    horizonBlend(texCoords, positionFromCameraWS, 1.0, outColor);\n    "};
            edit[edits++] = (Edit){AT(miss), sizeof sky - 1, "if (!horizonSurface(texCoords, outColor)) discard;"};
        }
    } else if (kind == SHADER_FLUID) {
        // Once the color is known. The refraction shows what was drawn before, distant water with it.
        const char *end = last(open, ready);
        if (!end) goto done;
        edit[edits++] = (Edit){AT(end), 0,
            "if (isWater(effectID) && uWaterQuality >= 1)\n"
            "        outColor0.rgb = mix(outColor0.rgb, textureLod(uRefractionTexture, gl_FragCoord.xy * uCurrentInvViewportSize, 0.0).rgb, horizonWater());\n"};
    } else {
        // Quads far away are the sun and the moon. Under water the game puts a wall in the color of its fog around the
        // camera, where the fog ends: it goes behind all land, which shows for those who see farther there.
        edit[edits++] = (Edit){AT(open) + 1, 0,
            kind == SHADER_QUAD  ? "\n    if (gl_FragCoord.z > 0.9995 && horizonCovers()) discard;\n"
                                   "    gl_FragDepth = gl_FragCoord.z > 0.9995 ? horizonBehind() : gl_FragCoord.z;\n"
            : kind == SHADER_SKY ? "\n    if (horizonCovers()) discard;\n    gl_FragDepth = horizonBehind();\n"
                                 : "\n    if (horizonCovers()) discard;\n"};
    }
#undef AT
    result = apply(source, edit, edits);
done:
    free(before);
    return result;
}

int shader_cascades(const char *source)
{
    static const char name[] = "#define CASCADE_COUNT ";
    const char *at = strstr(source, "SunShadowCascadeStats[CASCADE_COUNT") ? strstr(source, name) : NULL;
    int count = at ? atoi(at + sizeof name - 1) : 0;
    return count >= 1 && count <= 4 ? count : 0;
}

// The line that asks for the interface, and not one in a comment: only blanks stand before it.
static const char *request(const char *source, int *version)
{
    static const char wanted[] = "#pragma horizon ";
    for (const char *found = source; (found = strstr(found, wanted)); found++) {
        const char *line = found;
        while (line > source && (line[-1] == ' ' || line[-1] == '\t')) line--;
        *version = atoi(found + sizeof wanted - 1);
        if ((line == source || line[-1] == '\n') && *version > 0) return line;
    }
    return NULL;
}

int shader_asks(const char *source)
{
    int version = 0;
    return request(source, &version) ? version : 0;
}

char *shader_guest(const char *source, int vertex, const char *extra)
{
    static const char fragment[] = "#define HORIZON_GUEST\n#define HORIZON_FOG\n#define HORIZON_SURFACE\n",
                      corner[] = "#define HORIZON_GUEST\n#define HORIZON_FOG\n#define HORIZON_VERTEX\n";
    int version, skip;
    const char *line = request(source, &version);
    char *text = line && extra ? malloc(strlen(extra) + sizeof fragment) : NULL;
    if (!text) return NULL;
    strcat(strcpy(text, vertex ? corner : fragment), extra);
    skip = (int)strcspn(line, "\n");
    char *result = apply(source, &(Edit){(int)(line - source), skip, text}, 1);
    free(text);
    return result;
}
