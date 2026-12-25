// How distant terrain is lit: the lines added to a stand-in for the game's lighting, on a made-up lake
// with a shore. Usage: looks <game.glsl> [picture.ppm] [another with a shadow]
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/hook/shaders.h"
#include "context.h"
#include "scene.h"

enum { W = 960, H = 540, SCENE = 256, SHORE = W / 4, LAMP = W / 8, TRACE = 16, LAVA = 8, UP = 127 | 127 << 8 | 15 << 17, WATER = 1 << 16 };
#define GL(type, name) static type name;
#define ALL(X)                                                                                                                     \
    X(PFNGLCREATESHADERPROC, glCreateShader) X(PFNGLSHADERSOURCEPROC, glShaderSource) X(PFNGLCOMPILESHADERPROC, glCompileShader)    \
    X(PFNGLCREATEPROGRAMPROC, glCreateProgram) X(PFNGLATTACHSHADERPROC, glAttachShader) X(PFNGLLINKPROGRAMPROC, glLinkProgram)      \
    X(PFNGLGETPROGRAMIVPROC, glGetProgramiv) X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog) X(PFNGLUSEPROGRAMPROC, glUseProgram) \
    X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog) X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation) X(PFNGLUNIFORM1IPROC, glUniform1i) \
    X(PFNGLUNIFORM2FPROC, glUniform2f) X(PFNGLUNIFORM4FPROC, glUniform4f) X(PFNGLTEXBUFFERPROC, glTexBuffer) X(PFNGLBINDBUFFERPROC, glBindBuffer) X(PFNGLUNIFORM1FVPROC, glUniform1fv) X(PFNGLGENBUFFERSPROC, glGenBuffers)                    \
    X(PFNGLBINDBUFFERBASEPROC, glBindBufferBase) X(PFNGLBUFFERDATAPROC, glBufferData) X(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays) \
    X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray) X(PFNGLGENTEXTURESPROC, glGenTextures) X(PFNGLBINDTEXTUREPROC, glBindTexture)    \
    X(PFNGLACTIVETEXTUREPROC, glActiveTexture) X(PFNGLTEXIMAGE2DPROC, glTexImage2D) X(PFNGLTEXPARAMETERIPROC, glTexParameteri)     \
    X(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers) X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer)                                  \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC, glFramebufferTexture2D) X(PFNGLVIEWPORTPROC, glViewport) X(PFNGLDRAWARRAYSPROC, glDrawArrays)  \
    X(PFNGLREADPIXELSPROC, glReadPixels) X(PFNGLGETERRORPROC, glGetError) X(PFNGLGETUNIFORMBLOCKINDEXPROC, glGetUniformBlockIndex)
ALL(GL)

typedef float Picture[H][W][4];
// What the options of the game add to its lighting.
static const char *const NOTHING = "", *const CLOUDS =
    "#define USE_CLOUDS_SHADOWS 1\n#define IsCameraUnderwater 0.0\n#define CloudsShadowScale 0.01\n#define CloudsShadowAnimTime 0.0\n"
    "#define CloudsShadowBlurriness 0.0\n#define CloudsShadowIntensity 0.5\n",
    *const NO_SHADOWS = "#define USE_DEFERRED_SHADOW 0\n#define USE_CLOUDS_SHADOWS 0\n#define SunShadowIntensity 0.3\n",
    *const FAINT = "#define USE_DEFERRED_SHADOW 1\n#define SunShadowIntensity 0.8\n",
    *const CASCADES = "#define USE_DEFERRED_SHADOW 1\n#define SunShadowIntensity 0.3\n"
    "const vec4 SunShadowCascadeStats[4] = vec4[4](vec4(20.0), vec4(80.0), vec4(400.0), vec4(0.0));\n";
static Picture surface, dived, plain, waves, later, dark, shaded, both, night, moon, faint, black;
static float scene[SCENE];
static GLuint program;

static char *whole_file(const char *name)
{
    FILE *file = fopen(name, "rb");
    assert(file);
    char *text = calloc(1, 1 << 16);
    assert(fread(text, 1, (1 << 16) - 1, file) > 0);
    fclose(file);
    return text;
}

static GLuint picture(int unit, GLenum format, GLenum cells, const void *from)
{
    GLuint made;
    glGenTextures(1, &made);
    glActiveTexture(GL_TEXTURE0 + (GLenum)unit);
    glBindTexture(GL_TEXTURE_2D, made);
    glTexImage2D(GL_TEXTURE_2D, 0, (GLint)format, W, H, 0, cells, GL_FLOAT, from);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    return made;
}

static void compile(const char *options, const char *added)
{
    static char text[1 << 16];
    int line = (int)(strchr(lightingFS, '\n') - lightingFS) + 1;
    snprintf(text, sizeof text, "%.*s%s%s", line, lightingFS, options, lightingFS + line);
    char *patched = shader_patch(text, SHADER_LIGHTING, added);
    assert(patched);
    const char *source[2] = {screenVS, patched};
    program = glCreateProgram();
    for (int i = 0; i < 2; i++) {
        GLuint shader = glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
        glShaderSource(shader, 1, &source[i], NULL);
        glCompileShader(shader);
        char why[2048] = "";
        glGetShaderInfoLog(shader, sizeof why, NULL, why);
        if (*why)
            puts(why);
        glAttachShader(program, shader);
    }
    glLinkProgram(program);
    GLint ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    assert(ok);
    glUseProgram(program);
    free(patched);
    static const struct { const char *name; int unit; } images[] = {{"uTopDownProjectionTexture", 1}, {"uDepthTexture", 2}, {"uColorTexture", 1},
        {"uHookHorizon", 3}, {"uHookHorizonShade", 5}, {"uHookHorizonFog", 6}}; // without one, the fog stays the game's
    for (unsigned i = 0; i < sizeof images / sizeof *images; i++)
        glUniform1i(glGetUniformLocation(program, images[i].name), images[i].unit);
    glUniform1i(glGetUniformLocation(program, "uHookHorizonValid"), 1);
}

// The direction of a pixel, from 60 blocks above the water, looking down a little along -z.
static void direction(int x, int y, float out[3])
{
    out[0] = (((float)x + 0.5f) / W * 2 - 1) / 0.9f;
    out[1] = (((float)y + 0.5f) / H * 2 - 1) / 1.6f - 0.2f;
    out[2] = -1;
}

// As voxel.frag gives the light of lamps to a pixel.
static void set_light(float *pixel, int levels)
{
    pixel[0] = (float)(((int)pixel[0] & 0xf8f8f8) | 0x10000 | levels);
    pixel[1] = (float)((int)pixel[1] | 1 << 23);
}

static void light(float seconds, float lamps, Picture to)
{
    glUniform2f(glGetUniformLocation(program, "uHookHorizonLooks"), seconds, lamps);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_FLOAT, to);
    assert(!glGetError());
}

static void save(const char *name, Picture from)
{
    FILE *file = fopen(name, "wb");
    assert(file);
    fprintf(file, "P6 %d %d 255\n", W, H);
    for (int y = H - 1; y >= 0; y--)
        for (int x = 0; x < W; x++)
            for (int i = 0; i < 3; i++)
                fputc((int)(fminf(1, fmaxf(0, surface[y][x][3] > 0 ? from[y][x][i] : scene[196 + i])) * 255), file);
    fclose(file);
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    assert(argc > 1);
    if (!context())
        return 77;
#define LOAD(type, name) name = (type)proc(#name); assert(name);
    ALL(LOAD)
    char *added = whole_file(argv[1]);
    compile(NOTHING, added);

    // The scene: the sun low in front, a blue sky that is paler at the horizon, and hardly any fog.
    float *inverse = scene + 96; // of the view and its projection: x and y from the picture, z ahead
    inverse[0] = 1 / 0.9f, inverse[5] = 1 / 1.6f, inverse[13] = -0.2f, inverse[14] = -1, inverse[15] = 1;
    scene[133] = 100;
    scene[138] = -1;
    const float height = 0.35f, sun[3] = {0.1f, height, -sqrtf(1 - height * height - 0.01f)};
    memcpy(scene + 168, sun, sizeof sun);
    static const float colors[][4] = {{1, 0.95f, 0.85f, 1}, {1, 1, 1, 1}, {0.2f, 0.25f, 0.3f, 1}, {0.2f, 0.25f, 0.3f, 1},
                                      {0.25f, 0.45f, 0.85f, 1}, {0.8f, 0.8f, 0.75f, 1}, {0.6f, 0.72f, 0.88f, 1}};
    memcpy(scene + 176, colors, sizeof colors);
    scene[204] = 9000, scene[205] = 10000;
    GLuint buffer, array, target;
    glGenBuffers(1, &buffer);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, buffer);
    glBufferData(GL_UNIFORM_BUFFER, sizeof scene, scene, GL_STATIC_DRAW);
    glGenVertexArrays(1, &array);
    glBindVertexArray(array);

    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            float way[3];
            direction(x, y, way);
            if (way[1] > -60.0f / 4000)
                continue; // the sky
            int land = x < SHORE;
            surface[y][x][0] = (float)(land ? 70 | 110 << 8 | 50 << 16 : 30 | 80 << 8 | 130 << 16);
            surface[y][x][1] = (float)(UP | (land ? 0 : WATER));
            if (x < LAMP && y < H / 4) // an orange lamp shines on the ground
                set_light(surface[y][x], x < TRACE ? 1 | 1 << 8 : 7 | 4 << 8 | 1 << 17); // or hardly any, and white
            if (x < LAMP && y >= H / 4 && y < H / 4 + LAVA) // and a stream of lava, in the shadow of the night
                surface[y][x][0] = 0xf8 | 0x68 << 8 | 0x20 << 16, surface[y][x][1] = 127 | 127 << 8, set_light(surface[y][x], 0x060707);
            surface[y][x][3] = -60 / way[1];
        }
    static float open[H][W];
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            open[y][x] = 1;
    picture(2, GL_R32F, GL_RED, open);
    static Picture clouds;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            for (int i = 0; i < 4; i++)
                clouds[y][x][i] = 1;
    picture(1, GL_RGBA32F, GL_RGBA, clouds);
    picture(3, GL_RGBA32F, GL_RGBA, surface);
    GLuint result = picture(4, GL_RGBA32F, GL_RGBA, NULL);
    glGenFramebuffers(1, &target);
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, result, 0);
    glViewport(0, 0, W, H);

    // A shadow over the farther land, up to the height of the camera: the same in both maps, near and far.
    static float shade[2 * 1024][1024];
    for (int row = 0; row < 2 * 1024; row++) // of z, from the end of what the map holds on
        for (int x = 0; x < 1024; x++)
            shade[row][x] = row % 1024 < 512 - 200 / (row < 1024 ? 2 : 8) ? 100 : -1e6f;
    GLuint store, view;
    glGenBuffers(1, &store);
    glBindBuffer(GL_TEXTURE_BUFFER, store);
    glBufferData(GL_TEXTURE_BUFFER, sizeof shade, shade, GL_STATIC_DRAW);
    glGenTextures(1, &view);
    glActiveTexture(GL_TEXTURE5);
    glBindTexture(GL_TEXTURE_BUFFER, view);
    glTexBuffer(GL_TEXTURE_BUFFER, GL_R32F, store);

    light(-1, 1, plain);
    light(100, 1, waves);
    light(101, 1, later);
    light(100, 0, dark);
    glUniform1i(glGetUniformLocation(program, "uHookHorizonDiving"), 1); // no waves from below
    light(100, 1, dived);
    assert(!memcmp(dived, plain, sizeof plain));
    glUniform1i(glGetUniformLocation(program, "uHookHorizonDiving"), 0);
    scene[179] = 0.1f; // the same at night
    glBufferData(GL_UNIFORM_BUFFER, sizeof scene, scene, GL_STATIC_DRAW);
    light(-1, 1, night);
    light(-1, 0, moon);
    scene[179] = 0.04f; // and without a moon
    glBufferData(GL_UNIFORM_BUFFER, sizeof scene, scene, GL_STATIC_DRAW);
    light(-1, 1, faint);
    light(-1, 0, black);
    scene[179] = 1;
    glBufferData(GL_UNIFORM_BUFFER, sizeof scene, scene, GL_STATIC_DRAW);
    GLint at = glGetUniformLocation(program, "uHookHorizonShadeAt");
    assert(at >= 0);
    glUniform4f(at + 1, -4096, -4096, 2, 1);
    light(100, 1, shaded); // the far one alone
    glUniform4f(at, -1024, -1024, 0, 1);
    light(100, 1, both);
    int behind = 0;
    for (int y = 0; y < H; y++)
        for (int x = LAMP; x < SHORE; x++) {
            float share = waves[y][x][0] > 0 ? shaded[y][x][0] / waves[y][x][0] : 1;
            float z = surface[y][x][3];
            if (!(z > 0) || fabsf(z - 200) < 16)
                continue; // the sky, and the edge
            behind += z > 200;
            assert(fabsf(both[y][x][0] - shaded[y][x][0]) < 0.001f);
            assert(z > 200 && z < 4000 ? share > 0.3f && share < 0.8f : share > (z > 3500 ? 0.3f : 0.999f));
        }
    assert(behind > 1000);
    if (argc > 3)
        save(argv[3], shaded);
    if (argc > 2)
        save(argv[2], waves);

    // Land stays as it is, and without waves water is lit like land.
    int moved = 0, wet = 0;
    double toSun = 0, aside = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            if (!(surface[y][x][3] > 0))
                continue;
            if (x < SHORE) {
                assert(!memcmp(plain[y][x], waves[y][x], sizeof plain[y][x]));
                if (x < LAMP && y >= H / 4 && y < H / 4 + LAVA) { // as bright as its texture, when the lights are on
                    assert(fabsf(plain[y][x][0] - 252 / 255.0f) < 0.01f && fabsf(plain[y][x][1] - 108 / 255.0f) < 0.01f);
                    assert(plain[y][x][3] == 2 && dark[y][x][3] == 0 && dark[y][x][0] < plain[y][x][0] / 2);
                    continue;
                }
                // Without their light the ground there is like the rest of it.
                const float *lit = plain[y][x], *ground = dark[y][LAMP];
                for (int i = 0; i < 3; i++)
                    assert(fabsf(dark[y][x][i] - ground[i]) < 0.02f);
                if (x < TRACE && y < H / 4) // the light much of the open ground has in the game: the same in all colors
                    for (int i = 0; i < 3; i++) {
                        float albedo = (float)(((int)surface[y][x][0] >> (8 * i) & 0xf8) + 4) / 255;
                        assert(fabsf(faint[y][x][i] - albedo * 0.1f - (black[y][x][i] - albedo * 0.04f * scene[176 + i])) < 0.003f);
                    }
                else if (x < LAMP && y < H / 4) { // by day no brighter than the sun makes it, as in the game
                    assert(lit[0] < ground[0] * 1.1f);
                    lit = night[y][x], ground = moon[y][LAMP];
                    assert(lit[0] > ground[0] * 5 && lit[0] / ground[0] > lit[2] / ground[2] * 1.2f);
                }
                continue;
            }
            for (int i = 0; i < 3; i++)
                assert(waves[y][x][i] >= 0 && waves[y][x][i] < 4 && fabsf(plain[y][x][i] - plain[0][W - 1][i]) < 0.01f);
            wet++;
            moved += fabsf(waves[y][x][0] - later[y][x][0]) > 0.004f;
            if (abs(x - (int)(W * 0.548f)) < 40)
                toSun += waves[y][x][0];
            if (x >= W - 80)
                aside += waves[y][x][0];
        }
    // The sun glitters below itself, far water takes the color of the sky, and the waves move.
    float shore = 0, near = 0;
    for (int x = W - 80; x < W; x++) {
        int y = H - 1;
        while (!(surface[y][x][3] > 0))
            y--;
        shore += waves[y][x][0] / 80;
        near += waves[0][x][0] / 80;
    }
    printf("water: %d pixels, %d move; %.2f times brighter below the sun; %.2f far away and %.2f near\n", wet, moved, toSun / aside, shore, near);
    assert(moved > wet / 4 && toSun > aside * 1.2 && shore > near * 1.3f);

    // What the options of the game do to land in the shadow of a hill: none without its own shadows, never
    // darker than there, and clouds take half of all light. Water has none of them.
    static const struct { const char *options; float left; } ways[] = {{NOTHING, 0.55f}, {NO_SHADOWS, 1}, {FAINT, 0.82f}, {CLOUDS, 0.275f}}; // a little more, as in the game
    for (int i = 0; i < 4; i++) {
        compile(ways[i].options, added);
        glUniform4f(glGetUniformLocation(program, "uHookHorizonShadeAt") + 1, -4096, -4096, 2, 1);
        light(-1, 0, both);
        int y = 0;
        while (surface[y][LAMP][3] < 1000)
            y++;
        float left = both[y][LAMP][0] / plain[y][LAMP][0], water = both[y][W - 1][0] / plain[y][W - 1][0];
        printf("options %d: %.2f of the light is left, %.2f on water\n", i, left, water);
        assert(fabsf(left - ways[i].left) < 0.04f && water > ways[i].left / (i == 3 ? 0.5f : 1) - 0.04f);
    }

    // White land of the game in that shadow, while its own grow fainter towards their end after 400 blocks.
    // What both leave of the light must be the same from there on, without a step.
    compile(CASCADES, added);
    glUniform4f(glGetUniformLocation(program, "uHookHorizonShadeAt") + 1, -4096, -4096, 2, 1);
    glUniform1i(glGetUniformLocation(program, "uHookHorizonCascades"), 3);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            open[y][x] = surface[y][x][3] > 0 && surface[y][x][3] < 900 ? surface[y][x][3] / 1000 : 1;
    picture(2, GL_R32F, GL_RED, open);
    light(-1, 0, both);
    float last = 1;
    int taken = 0;
    for (int y = 0; surface[y][LAMP][3] < 900; y++) {
        float way[3], z = surface[y][LAMP][3];
        direction(LAMP, y, way);
        float distance = z * sqrtf(way[0] * way[0] + way[1] * way[1] + 1), game = fmaxf(0.3f, powf(fminf(distance / 400, 1), 0.75f));
        float shadow = z > 210 ? 0.5f : 1, all = both[y][LAMP][0] * (0.9f * game + 0.1f);
        if (fabsf(z - 200) < 10)
            continue;
        assert(fabsf(both[y][LAMP][0] - fminf(1, (0.9f * shadow + 0.1f) / (0.9f * game + 0.1f))) < 0.01f);
        assert(z < 210 || (fabsf(all - 0.55f) < 0.01f && both[y][LAMP][0] <= last + 0.001f));
        last = z > 210 ? both[y][LAMP][0] : 1;
        taken += z > 210;
    }
    printf("shadows: %d rows go over from the game's to the distant ones\n", taken);
    assert(taken > 20);
    free(added);
    puts("PASS: looks");
}
