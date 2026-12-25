// Shader packs and shaders of other mods, compiled by a real driver through the hooks of programs.c.
// Usage: packs <what to expect of the pack in HORIZON_DIR: none, broken or changed> [the example for shader mods]
#include <assert.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/core/files.h"
#include "../src/hook/packs.h"
#include "../src/hook/programs.h"
#include "../src/hook/shaders.h"
#include "context.h"
#include "scene.h"

enum { SIDE = 64, LAND = 70 | 110 << 8 | 50 << 16, UP = 127 | 127 << 8 | 15 << 17 };
typedef float Picture[SIDE][SIDE][4];

// What gl.c and sdl.c do in the game.
#define DEFINE(name, type) type r_gl##name;
GL_USED(DEFINE)
Proc gl_function(const char *name) { return (Proc)proc(name); }
int gl_ready(void) { return 1; }

static int problems;
static char logged[4096];
void log_line(const char *format, ...)
{
    va_list all;
    va_start(all, format);
    vsnprintf(logged, sizeof logged, format, all);
    va_end(all);
    problems += !strncmp(logged, PROBLEM, strlen(PROBLEM));
}

static PFNGLSHADERSOURCEPROC shaderSource;
static PFNGLLINKPROGRAMPROC linkProgram;

static GLuint build(const char *fragment)
{
    const char *source[2] = {screenVS, fragment};
    GLuint program = r_glCreateProgram();
    for (int i = 0; i < 2; i++) {
        GLuint shader = r_glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
        shaderSource(shader, 1, &source[i], NULL);
        r_glCompileShader(shader);
        r_glAttachShader(program, shader);
    }
    linkProgram(program);
    GLint ok = 0;
    r_glGetProgramiv(program, GL_LINK_STATUS, &ok);
    assert(ok); // whatever was added to it
    return program;
}

static void draw(GLuint program, int valid, Picture to)
{
    r_glUseProgram(program);
    r_glUniform1i(r_glGetUniformLocation(program, "uDepthTexture"), 2);
    r_glUniform1i(r_glGetUniformLocation(program, "uHookHorizon"), 3);
    r_glUniform1i(r_glGetUniformLocation(program, "uHookHorizonValid"), valid);
    r_glUniform1i(r_glGetUniformLocation(program, "uHookHorizonShade"), 5); // textures of another kind need their own
    r_glUniform1i(r_glGetUniformLocation(program, "uHookHorizonFog"), 6);
    PFNGLCLEARBUFFERFVPROC clear = (PFNGLCLEARBUFFERFVPROC)proc("glClearBufferfv");
    clear(GL_COLOR, 0, (float[4]){0});
    r_glDrawArrays(GL_TRIANGLES, 0, 3);
    ((PFNGLREADPIXELSPROC)proc("glReadPixels"))(0, 0, SIDE, SIDE, GL_RGBA, GL_FLOAT, to);
    assert(!((PFNGLGETERRORPROC)proc("glGetError"))());
}

static GLuint picture(int unit, GLenum format, GLenum cells, const void *from)
{
    GLuint made;
    r_glGenTextures(1, &made);
    r_glActiveTexture(GL_TEXTURE0 + (GLenum)unit);
    r_glBindTexture(GL_TEXTURE_2D, made);
    r_glTexImage2D(GL_TEXTURE_2D, 0, (GLint)format, SIDE, SIDE, 0, cells, GL_FLOAT, from);
    r_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    return made;
}

static void set_scene(void)
{
    static float scene[256], open[SIDE][SIDE];
    static Picture surface; // land in the lower half
    float *inverse = scene + 96;
    inverse[0] = inverse[5] = inverse[15] = 1, inverse[14] = -1;
    scene[138] = -1;                    // looking along -z
    scene[169] = 1;                     // the sun, above
    for (int i = 176; i < 204; i++) scene[i] = 0.5f;
    scene[204] = 9000, scene[205] = 10000;
    for (int y = 0; y < SIDE; y++)
        for (int x = 0; x < SIDE; x++) {
            open[y][x] = 1;
            if (y < SIDE / 2) surface[y][x][0] = LAND, surface[y][x][1] = UP, surface[y][x][3] = 1000;
        }
    GLuint buffer, array, target;
    ((PFNGLGENBUFFERSPROC)proc("glGenBuffers"))(1, &buffer);
    r_glBindBufferBase(GL_UNIFORM_BUFFER, 0, buffer);
    r_glBufferData(GL_UNIFORM_BUFFER, sizeof scene, scene, GL_STATIC_DRAW);
    r_glGenVertexArrays(1, &array);
    r_glBindVertexArray(array);
    picture(2, GL_R32F, GL_RED, open);
    picture(3, GL_RGBA32F, GL_RGBA, surface);
    GLuint result = picture(4, GL_RGBA32F, GL_RGBA, NULL);
    ((PFNGLGENFRAMEBUFFERSPROC)proc("glGenFramebuffers"))(1, &target);
    r_glBindFramebuffer(GL_FRAMEBUFFER, target);
    ((PFNGLFRAMEBUFFERTEXTURE2DPROC)proc("glFramebufferTexture2D"))(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, result, 0);
    r_glViewport(0, 0, SIDE, SIDE);
}

// A lighting shader of another mod: the text, with something before main and something inside.
static char *guest(const char *before, const char *inside)
{
    const char *entry = strstr(lightingFS, "void main() {\n"), *depth = strstr(entry, "if (depth < 1.0)");
    char *text = malloc(strlen(lightingFS) + strlen(before) + strlen(inside) + 1);
    sprintf(text, "%.*s%s%.*s%s%s", (int)(entry - lightingFS), lightingFS, before, (int)(depth - entry), entry, inside, depth);
    return text;
}
static void draw_guest(const char *before, const char *inside, int valid, int expected, Picture to)
{
    char *text = guest(before, inside);
    problems = 0;
    draw(build(text), valid, to);
    if (problems != expected) puts(logged);
    assert(problems == expected);
    free(text);
}

// Under water the game's wall of fog, here at a depth of 0.5, goes behind the land at 0.6, and still shows on nothing.
static void wall(void)
{
    static Picture seen;
    char *patched = shader_patch("#version 410 core\nuniform int uDrawSkySunMoonStars;\nuniform sampler2D uStarsTexture;\nout vec4 outColor;\n"
                                 "void main() {\noutColor = vec4(1.0);\n}\n", SHADER_SKY, packs_usual());
    assert(patched);
    GLuint program = build(patched), depth;
    ((PFNGLGENRENDERBUFFERSPROC)proc("glGenRenderbuffers"))(1, &depth);
    ((PFNGLBINDRENDERBUFFERPROC)proc("glBindRenderbuffer"))(GL_RENDERBUFFER, depth);
    ((PFNGLRENDERBUFFERSTORAGEPROC)proc("glRenderbufferStorage"))(GL_RENDERBUFFER, GL_DEPTH_COMPONENT32F, SIDE, SIDE);
    ((PFNGLFRAMEBUFFERRENDERBUFFERPROC)proc("glFramebufferRenderbuffer"))(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
    ((PFNGLENABLEPROC)proc("glEnable"))(GL_DEPTH_TEST);
    for (int i = 0; i < 4; i++) {
        const float land = i & 1 ? 0.6f : 1;
        ((PFNGLCLEARBUFFERFVPROC)proc("glClearBufferfv"))(GL_DEPTH, 0, &land);
        r_glUseProgram(program);
        r_glUniform1i(r_glGetUniformLocation(program, "uHookHorizonDiving"), i > 1);
        draw(program, 0, seen);
        assert(seen[0][0][0] == (i < 3));
    }
    ((PFNGLDISABLEPROC)proc("glDisable"))(GL_DEPTH_TEST);
    ((PFNGLFRAMEBUFFERRENDERBUFFERPROC)proc("glFramebufferRenderbuffer"))(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, 0);
    free(patched);
}

int main(int argc, char **argv)
{
    static Picture usual, packed, seen;
    assert(argc > 1 && context());
#define LOAD(name, type) r_gl##name = (type)proc("gl" #name);
    GL_USED(LOAD)
    shaderSource = (PFNGLSHADERSOURCEPROC)programs_hook("glShaderSource", (Proc)r_glShaderSource);
    linkProgram = (PFNGLLINKPROGRAMPROC)programs_hook("glLinkProgram", (Proc)r_glLinkProgram);
    assert(shaderSource && linkProgram);
    set_scene();
    shaderSource = r_glShaderSource;
    wall();
    shaderSource = (PFNGLSHADERSOURCEPROC)programs_hook("glShaderSource", (Proc)r_glShaderSource);

    // What the game would get without any of this, made without the hooks.
    char *patched = shader_patch(lightingFS, SHADER_LIGHTING, packs_usual());
    PFNGLSHADERSOURCEPROC hooked = shaderSource;
    shaderSource = r_glShaderSource;
    draw(build(patched), 1, usual);
    shaderSource = hooked;
    free(patched);
    assert(usual[0][0][0] > 0 && usual[SIDE - 1][0][0] == 0);

    draw(build(lightingFS), 1, packed);
    int same = !memcmp(usual, packed, sizeof usual);
    if (!strcmp(argv[1], "changed")) assert(!same && !problems && packed[SIDE - 1][0][0] == 0);
    else {
        assert(same);
        assert(!strcmp(argv[1], "broken") ? problems == 1 && strstr(logged, "shader pack") : !problems);
    }

    if (argc > 2) {
        char *example = read_file(argv[2], NULL);
        assert(example);
        draw_guest("#pragma horizon 1\n", example, 1, 0, seen);
        assert(fabsf(seen[0][0][0] - 70 / 255.0f * 0.25f) < 0.001f && seen[SIDE - 1][0][0] == 0);
        // Without distant terrain, or without Horizon, there is only the sky.
        draw_guest("#pragma horizon 1\n", example, 0, 0, seen);
        assert(seen[0][0][0] == 0);
        // Lighting of the game that another mod has changed has it too, with all that Horizon does there.
        draw_guest("", example, 1, 0, seen);
        assert(fabsf(seen[0][0][0] - 70 / 255.0f * 0.25f) < 0.001f);
        draw_guest("// #pragma horizon 1\n", "", 1, 0, seen);
        assert(!memcmp(seen, usual, sizeof usual));
        shaderSource = r_glShaderSource;
        draw_guest("#pragma horizon 1\n", example, 1, 0, seen);
        shaderSource = hooked;
        assert(seen[0][0][0] == 0);
        // One that asks for too much, or takes a name of the interface, runs without it.
        draw_guest("#pragma horizon 2\n", example, 1, 1, seen);
        assert(seen[0][0][0] == 0);
        draw_guest("#pragma horizon 1\nfloat horizonRead;\n", "", 1, 1, seen);
        draw_guest("#pragma horizon 1\n#ifdef HORIZON\nfloat missing();\n#endif\n", "#ifdef HORIZON\noutColor.r = missing();\n#endif\n", 1, 1, seen);
        free(example);
        // The place, the normal and the light, and where things stand in front.
        draw_guest("  #pragma horizon 1\n",
                   "HorizonSurface land;\nif (horizonRead(texCoords, land)) {\n"
                   "outColor = vec4(land.position.z, land.normal.y, land.sky, (horizonInFront(land.position, vec3(0.0, 0.0, -10.0)) ? 1.0 : 0.0)"
                   " + horizonEnd() + horizonFog(land.position).x);\nreturn;\n}\n", 1, 0, seen);
        assert(fabsf(seen[0][0][0] + 1000) < 0.1f && fabsf(seen[0][0][1] - 1) < 0.01f && seen[0][0][2] == 1 && seen[0][0][3] == 9001);
    }
    printf("PASS: packs, %s\n", argv[1]);
}
