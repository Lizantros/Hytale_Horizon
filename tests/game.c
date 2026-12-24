// A tiny stand-in for Hytale: the same kinds of shaders, buffers and passes, in a real window, with
// the mod in place of its SDL3. Usage: game <libSDL3.so of the mod> <seconds>
#include <GL/glcorearb.h>
#include <assert.h>
#include <dlfcn.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "scene.h"

enum { W = 1280, H = 720, SCENE = 256 };
static void *library;
static void *(*proc)(const char *);
#define SDL(type, name, ...) type (*name)(__VA_ARGS__) = (type (*)(__VA_ARGS__))dlsym(library, "SDL_" #name); assert(name)
#define GL(type, name) type name = (type)proc(#name); assert(name)

static const char *terrainVS =
    "#version 410 core\n#define DEFERRED 1\n#define USE_FOG 1\nuniform sampler2D uFogNoiseTexture;\n" BLOCK
    "uniform mat4 uModelMatrix;\nin ivec4 vertPositionAndDoubleSidedAndBlockId;\nin uvec4 vertTexCoords;\nin uvec4 vertDataPacked;\n"
    "out vec4 fragStaticLight;\nout float view;\nvoid main() {\n"
    "vec3 positionFromCameraWS = (uModelMatrix * vec4(vec3(vertPositionAndDoubleSidedAndBlockId.xyz) / 512.0, 1.0)).xyz;\n"
    "fragStaticLight = computeFog(positionFromCameraWS, CameraPosition, SunPositionWS, FogTopColor.rgb, FogFrontColor.rgb, "
    "FogBackColor.rgb, FogParams, FogMoodParamsA, FogHeightDensityAtViewer, uFogNoiseTexture, SceneBrightness.r) + vec4(vertTexCoords + vertDataPacked) * 1e-12;\n"
    "gl_Position = ViewProjectionMatrix * vec4(positionFromCameraWS, 1.0);\nview = gl_Position.w; }\n";
static const char *terrainFS = "#version 410 core\nuniform sampler2DArray uTexture;\n"
    "// uniform vec3 uLightGridResolution; uLightIndicesOrDataBufferTexture\nin vec4 fragStaticLight;\nin float view;\n"
    "const vec2 fragTexCoords = vec2(0.5), fragAtlasPages = vec2(0.0);\n"
    "layout(location=0) out vec4 color;\nlayout(location=1) out float depth;\nvoid main() {\n"
    "color = texture(uTexture, vec3(fragTexCoords, fragAtlasPages.x)) * vec4(0.5, 0.0, 0.0, 1.0);\ndepth = view / 1000.0 + fragStaticLight.x * 1e-12; }\n";
// The pass that adds the lights of objects, one of them here.
static const char *lightsFS = "#version 410 core\nuniform vec3 uLightGridResolution;\nuniform samplerBuffer uLightIndicesOrDataBufferTexture;\n"
    "layout(std140) uniform uboPointLightBlock { vec4 PointLights[1024]; };\n" // there, but not used
    "out vec4 outColor;\nvoid main() { // fetchClusterData(texCoords, depthVS, lightIndex, pointLightCount);\noutColor = texelFetch(uLightIndicesOrDataBufferTexture, 1) * 0.001 + uLightGridResolution.xyzz * 1e-9; }\n";
static const char *interfaceFS = "#version 410 core\nuniform sampler2DArray uMaskTextureAtlas;\nconst vec4 fragScissor = vec4(1.0);\n"
    "out vec4 outColor;\nvoid main() { outColor = fragScissor + texture(uMaskTextureAtlas, vec3(0.0)) * 1e-9; }\n";

// The interface as the game draws it, from quads in units of the window.
static const char *quadVS = "#version 410 core\nuniform mat4 uMVPMatrix;\nin vec2 vertPosition;\nin vec4 vertFillColor;\nout vec4 fill;\n"
    "void main() { fill = vertFillColor; gl_Position = uMVPMatrix * vec4(vertPosition, 0.0, 1.0); }\n";
static const char *quadFS = "#version 410 core\nuniform sampler2DArray uMaskTextureAtlas;\nconst vec4 fragScissor = vec4(1.0);\nin vec4 fill;\n"
    "out vec4 outColor;\nvoid main() { outColor = fill * fragScissor + texture(uMaskTextureAtlas, vec3(0.0)) * 1e-9; }\n";

typedef struct { int16_t at[4]; uint16_t uv[4]; uint32_t normal, tint, glow, flags; } Vertex;

static void multiply(float *out, const float *a, const float *b)
{
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 4; r++) {
            out[c * 4 + r] = 0;
            for (int k = 0; k < 4; k++) out[c * 4 + r] += a[k * 4 + r] * b[c * 4 + k];
        }
}

// The settings page of the game: a click on the button of the mod is not for the game, and opens the mod's menu.
typedef struct { float at[2]; uint8_t color[4]; } Corner;
static int othersOpened, othersOpen;
static void open_other(void) { othersOpened++; }
static int is_other_open(void) { return othersOpen; }
static int settings_page(void *window, GLuint program)
{
    SDL(bool, GL_SwapWindow, void *); SDL(bool, PollEvent, void *); SDL(bool, PushEvent, void *); SDL(bool, SetWindowRelativeMouseMode, void *, bool);
    GL(PFNGLGENBUFFERSPROC, glGenBuffers); GL(PFNGLBINDBUFFERPROC, glBindBuffer); GL(PFNGLBUFFERDATAPROC, glBufferData);
    GL(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays); GL(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray); GL(PFNGLDRAWELEMENTSPROC, glDrawElements);
    GL(PFNGLGETATTRIBLOCATIONPROC, glGetAttribLocation); GL(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer); GL(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray);
    GL(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation); GL(PFNGLPROGRAMUNIFORMMATRIX4FVPROC, glProgramUniformMatrix4fv); GL(PFNGLUSEPROGRAMPROC, glUseProgram);
    GL(PFNGLCLEARCOLORPROC, glClearColor); GL(PFNGLCLEARPROC, glClear); GL(PFNGLREADBUFFERPROC, glReadBuffer); GL(PFNGLREADPIXELSPROC, glReadPixels);
    GL(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer); GL(PFNGLGETERRORPROC, glGetError); GL(PFNGLVIEWPORTPROC, glViewport);
    int (*registers)(const char *, void (*)(void), int (*)(void)) = (int (*)(const char *, void (*)(void), int (*)(void)))dlsym(library, "HorizonRegisterMod");
    if (!registers || !registers("Mizue", open_other, is_other_open)) { puts("FAIL: no button for another mod"); return 0; }
    const float s = H / 1080.0f, row = H - 94 * s, left = (W - 920 * s) / 2;
    // The background, the two lines around the tabs, and the button at the lower right; other things before them.
    const float quad[][4] = {{0, 0, W, H}, {300, 300, 340, 302}, {0, 110 * s, W, 112 * s}, {0, 156 * s, W, 158 * s}, {W - 270 * s, row, W - 50 * s, H - 50 * s}};
    static const uint8_t color[][4] = {{14, 18, 25, 255}, {255, 255, 255, 255}, {40, 45, 52, 255}, {40, 45, 52, 255}, {60, 80, 100, 255}};
    enum { QUADS = sizeof quad / sizeof *quad };
    Corner corner[QUADS * 4];
    uint16_t index[QUADS * 6];
    static const int order[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < QUADS; i++) {
        for (int k = 0; k < 4; k++) {
            corner[i * 4 + k] = (Corner){{quad[i][k == 1 || k == 2 ? 2 : 0], quad[i][k >= 2 ? 3 : 1]}, {0}};
            memcpy(corner[i * 4 + k].color, color[i], 4);
        }
        for (int k = 0; k < 6; k++) index[i * 6 + k] = (uint16_t)(i * 4 + order[k]);
    }
    GLuint array, buffer[2];
    glGenVertexArrays(1, &array);
    glGenBuffers(2, buffer);
    glBindVertexArray(array);
    glBindBuffer(GL_ARRAY_BUFFER, buffer[0]);
    glBufferData(GL_ARRAY_BUFFER, sizeof corner, corner, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffer[1]);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof index, index, GL_STATIC_DRAW);
    GLint at = glGetAttribLocation(program, "vertPosition"), fill = glGetAttribLocation(program, "vertFillColor");
    glEnableVertexAttribArray((GLuint)at);
    glEnableVertexAttribArray((GLuint)fill);
    glVertexAttribPointer((GLuint)at, 2, GL_FLOAT, GL_FALSE, sizeof(Corner), NULL);
    glVertexAttribPointer((GLuint)fill, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Corner), (void *)8);
    const float matrix[16] = {[0] = 2.0f / W, [5] = -2.0f / H, [10] = 1, [12] = -1, [13] = 1, [15] = 1};
    glProgramUniformMatrix4fv(program, glGetUniformLocation(program, "uMVPMatrix"), 1, GL_FALSE, matrix);
    SetWindowRelativeMouseMode(window, false);
    const float y = row + 22 * s, first = left + 86 * s, second = left + (182 + 86) * s;
    // Where a click goes, and whether the page is there: on the button, on that of the other mod, while that one shows
    // its menu, and on the same place without the page.
    const struct { float x; int page, open, game, others; } step[] = {{first, 1, 0, 0, 0}, {second, 1, 0, 0, 1}, {second, 1, 1, 1, 1}, {first, 0, 0, 1, 1}, {left - 30, 1, 0, 1, 1}};
    for (int i = 0; i < 5; i++) {
        int seen = 0, escapes = 0, drawn = 0;
        othersOpen = step[i].open;
        struct timespec begin, now;
        clock_gettime(CLOCK_MONOTONIC, &begin);
        for (int frame = 0, done = 0; !done; frame++) {
            clock_gettime(CLOCK_MONOTONIC, &now);
            done = frame > 20 && (double)(now.tv_sec - begin.tv_sec) + (double)(now.tv_nsec - begin.tv_nsec) * 1e-9 > 0.8;
            union { uint32_t type; char room[128]; } event;
            for (int k = 0; done && k < 5; k++) { // moves there, clicks, and presses Escape: the open menu takes that
                memset(&event, 0, sizeof event);
                event.type = k == 0 ? 0x400 : k == 1 ? 0x401 : k == 2 ? 0x402 : k == 3 ? 0x300 : 0x301;
                if (k < 3) {
                    memcpy(event.room + 28, (float[2]){step[i].x, y}, 8);
                    if (k) event.room[24] = 1, event.room[25] = k == 1;
                } else *(uint32_t *)(event.room + 24) = 41, event.room[36] = k == 3;
                PushEvent(&event);
            }
            while (PollEvent(&event)) seen += event.type == 0x401, escapes += event.type == 0x300;
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glViewport(0, 0, W, H);
            glClearColor(0, 0, 0, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            glUseProgram(program);
            glBindVertexArray(array);
            glDrawElements(GL_TRIANGLES, step[i].page ? QUADS * 6 : 6, GL_UNSIGNED_SHORT, NULL);
            GL_SwapWindow(window);
            if (i == 0 && done == 0 && frame > 20) { // what is on the screen
                static uint8_t line[W][4];
                glReadBuffer(GL_FRONT);
                glReadPixels(0, H - 1 - (int)y, W, 1, GL_RGBA, GL_UNSIGNED_BYTE, line);
                glReadBuffer(GL_BACK);
                drawn = 0;
                for (int x = (int)left; x < (int)(left + 354 * s); x++) drawn += abs(line[x][0] - 14) + abs(line[x][2] - 25) > 20;
            }
        }
        printf("settings page, click %d: %d of the game, %d of the other mod, the menu %s, %d pixels of the buttons\n", i, seen, othersOpened, escapes ? "stays closed" : "opened", drawn);
        if (seen != step[i].game || othersOpened != step[i].others || escapes != (i != 0) || (i == 0 && drawn < 100)) { puts("FAIL: the buttons on the settings page"); return 0; }
    }
    SetWindowRelativeMouseMode(window, true);
    if (glGetError()) { puts("FAIL: a GL error on the settings page"); return 0; }
    return 1;
}

int main(int argc, char **argv)
{
    assert(argc >= 3 && sizeof(Vertex) == 32);
    if (!(library = dlopen(argv[1], RTLD_NOW))) { puts(dlerror()); return 1; }
    SDL(bool, Init, uint32_t); SDL(const char *, GetError, void); SDL(void *, CreateWindow, const char *, int, int, uint64_t);
    SDL(bool, GL_SetAttribute, int, int); SDL(void *, GL_CreateContext, void *); SDL(bool, GL_SwapWindow, void *);
    SDL(bool, GL_SetSwapInterval, int); SDL(bool, PollEvent, void *); SDL(bool, PushEvent, void *);
    SDL(const bool *, GetKeyboardState, int *); SDL(bool, SetWindowRelativeMouseMode, void *, bool);
    SDL(bool, GetWindowRelativeMouseMode, void *); SDL(const char *, GetCurrentVideoDriver, void); SDL(bool, ShowWindow, void *);
    SDL(void, Quit, void); SDL(char *, GetClipboardText, void);
    proc = (void *(*)(const char *))dlsym(library, "SDL_GL_GetProcAddress");
    if (!Init(0x20)) { printf("no video: %s\n", GetError()); return 77; }
    GL_SetAttribute(17, 4); GL_SetAttribute(18, 1); GL_SetAttribute(20, 1); // 4.1 core, as Hytale asks for
    if (getenv("SAMPLES")) { // as when a driver forces antialiasing
        GL_SetAttribute(13, 1);
        GL_SetAttribute(14, 4);
    }
    void *window = CreateWindow("Hytale Horizon test", W, H, 2 | 8); // hidden at first, as Hytale's
    void *context = window ? GL_CreateContext(window) : NULL;
    if (!context) { printf("no OpenGL: %s\n", GetError()); return 77; }
    GL_SetSwapInterval(0);
    SetWindowRelativeMouseMode(window, true);
    PFNGLGETSTRINGPROC getString = (PFNGLGETSTRINGPROC)proc("glGetString");
    printf("%s, %s\n", GetCurrentVideoDriver(), getString(GL_RENDERER));
    GL(PFNGLCREATESHADERPROC, glCreateShader); GL(PFNGLSHADERSOURCEPROC, glShaderSource); GL(PFNGLCOMPILESHADERPROC, glCompileShader);
    GL(PFNGLCREATEPROGRAMPROC, glCreateProgram); GL(PFNGLATTACHSHADERPROC, glAttachShader); GL(PFNGLLINKPROGRAMPROC, glLinkProgram);
    GL(PFNGLGETPROGRAMIVPROC, glGetProgramiv); GL(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog); GL(PFNGLUSEPROGRAMPROC, glUseProgram);
    GL(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation); GL(PFNGLUNIFORM1IPROC, glUniform1i); GL(PFNGLPROGRAMUNIFORMMATRIX4FVPROC, glProgramUniformMatrix4fv);
    GL(PFNGLGENBUFFERSPROC, glGenBuffers); GL(PFNGLBINDBUFFERPROC, glBindBuffer); GL(PFNGLBUFFERDATAPROC, glBufferData); GL(PFNGLBUFFERSUBDATAPROC, glBufferSubData);
    GL(PFNGLBINDBUFFERBASEPROC, glBindBufferBase); GL(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays); GL(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray);
    GL(PFNGLGETATTRIBLOCATIONPROC, glGetAttribLocation); GL(PFNGLVERTEXATTRIBIPOINTERPROC, glVertexAttribIPointer); GL(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray);
    GL(PFNGLGENTEXTURESPROC, glGenTextures); GL(PFNGLBINDTEXTUREPROC, glBindTexture); GL(PFNGLTEXIMAGE2DPROC, glTexImage2D); GL(PFNGLTEXIMAGE3DPROC, glTexImage3D);
    GL(PFNGLTEXPARAMETERIPROC, glTexParameteri); GL(PFNGLACTIVETEXTUREPROC, glActiveTexture); GL(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers);
    GL(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer); GL(PFNGLFRAMEBUFFERTEXTURE2DPROC, glFramebufferTexture2D); GL(PFNGLDRAWBUFFERSPROC, glDrawBuffers);
    GL(PFNGLCHECKFRAMEBUFFERSTATUSPROC, glCheckFramebufferStatus); GL(PFNGLCLEARBUFFERFVPROC, glClearBufferfv); GL(PFNGLCLEARCOLORPROC, glClearColor); GL(PFNGLCLEARPROC, glClear);
    GL(PFNGLENABLEPROC, glEnable); GL(PFNGLDISABLEPROC, glDisable); GL(PFNGLVIEWPORTPROC, glViewport); GL(PFNGLDRAWELEMENTSPROC, glDrawElements); GL(PFNGLDRAWARRAYSPROC, glDrawArrays);
    GL(PFNGLTEXBUFFERPROC, glTexBuffer); GL(PFNGLREADPIXELSPROC, glReadPixels); GL(PFNGLGETERRORPROC, glGetError); GL(PFNGLSCISSORPROC, glScissor); GL(PFNGLGETUNIFORMBLOCKINDEXPROC, glGetUniformBlockIndex);
    GL(PFNGLUNIFORMBLOCKBINDINGPROC, glUniformBlockBinding); GL(PFNGLPIXELSTOREIPROC, glPixelStorei);
    GL(PFNGLBLENDFUNCIPROC, glBlendFunci); GL(PFNGLGETINTEGERI_VPROC, glGetIntegeri_v); GL(PFNGLISENABLEDIPROC, glIsEnabledi);

    const char *source[5][2] = {{terrainVS, terrainFS}, {screenVS, lightingFS}, {screenVS, interfaceFS}, {screenVS, lightsFS}, {quadVS, quadFS}};
    GLuint program[5];
    for (int i = 0; i < 5; i++) {
        program[i] = glCreateProgram();
        for (int k = 0; k < 2; k++) {
            GLuint shader = glCreateShader(k ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
            glShaderSource(shader, 1, &source[i][k], NULL);
            glCompileShader(shader);
            glAttachShader(program[i], shader);
        }
        glLinkProgram(program[i]);
        GLint ok = 0;
        char why[2048] = "";
        glGetProgramiv(program[i], GL_LINK_STATUS, &ok);
        glGetProgramInfoLog(program[i], sizeof why, NULL, why);
        if (!ok) { printf("program %d: %s\n", i, why); return 1; }
        GLuint block = glGetUniformBlockIndex(program[i], "uboSceneDataBlock");
        if (block != GL_INVALID_INDEX) glUniformBlockBinding(program[i], block, 3);
    }

    // One chunk of flat ground.
    static Vertex vertex[4096];
    static uint32_t index[6144];
    for (int i = 0; i < 1024; i++) {
        static const int corner[4][2] = {{0, 0}, {0, 1}, {1, 1}, {1, 0}}, order[6] = {0, 1, 2, 0, 2, 3};
        for (int k = 0; k < 4; k++)
            vertex[i * 4 + k] = (Vertex){{(int16_t)((i % 32 + corner[k][0]) * 512), 8 * 512, (int16_t)((i / 32 + corner[k][1]) * 512), 0},
                                         {(uint16_t)(corner[k][0] * 32), (uint16_t)(corner[k][1] * 32), 0, 0}, 0x80ff80, 0x0000ff, 0xff000000u, 0};
        for (int k = 0; k < 6; k++) index[i * 6 + k] = (uint32_t)(i * 4 + order[k]);
    }
    GLuint array[2], buffer[3], texture[4], target;
    glGenVertexArrays(2, array);
    glGenBuffers(3, buffer);
    glBindVertexArray(array[0]);
    glBindBuffer(GL_ARRAY_BUFFER, buffer[0]);
    glBufferData(GL_ARRAY_BUFFER, sizeof vertex, vertex, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffer[1]);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof index, index, GL_STATIC_DRAW);
    static const char *names[] = {"vertPositionAndDoubleSidedAndBlockId", "vertTexCoords", "vertDataPacked"};
    static const GLenum types[] = {GL_SHORT, GL_UNSIGNED_SHORT, GL_UNSIGNED_INT};
    for (int i = 0; i < 3; i++) {
        GLint at = glGetAttribLocation(program[0], names[i]);
        assert(at >= 0);
        glEnableVertexAttribArray((GLuint)at);
        glVertexAttribIPointer((GLuint)at, 4, types[i], 32, (void *)(size_t)(i * 8));
    }
    static uint32_t white[32 * 32];
    memset(white, 255, sizeof white);
    glGenTextures(4, texture);
    glActiveTexture(GL_TEXTURE5);
    glBindTexture(GL_TEXTURE_2D_ARRAY, texture[0]);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, 32, 32, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glGenFramebuffers(1, &target);
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    static const GLenum inside[] = {GL_RGBA8, GL_R32F, GL_DEPTH_COMPONENT24}, format[] = {GL_RGBA, GL_RED, GL_DEPTH_COMPONENT};
    for (int i = 0; i < 3; i++) {
        glActiveTexture(GL_TEXTURE0 + (GLenum)i + 1);
        glBindTexture(GL_TEXTURE_2D, texture[i + 1]);
        glTexImage2D(GL_TEXTURE_2D, 0, (GLint)inside[i], W, H, 0, format[i], GL_FLOAT, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glFramebufferTexture2D(GL_FRAMEBUFFER, i == 2 ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0 + (GLenum)i, GL_TEXTURE_2D, texture[i + 1], 0);
    }
    static const GLenum both[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    glDrawBuffers(2, both);
    assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    glBindBuffer(GL_UNIFORM_BUFFER, buffer[2]);
    glBufferData(GL_UNIFORM_BUFFER, SCENE * 4, NULL, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 3, buffer[2]);
    glUseProgram(program[0]);
    glUniform1i(glGetUniformLocation(program[0], "uTexture"), 5);
    glUseProgram(program[1]);
    glUniform1i(glGetUniformLocation(program[1], "uColorTexture"), 1);
    glUniform1i(glGetUniformLocation(program[1], "uDepthTexture"), 2);
    glUseProgram(program[2]);
    glUniform1i(glGetUniformLocation(program[2], "uMaskTextureAtlas"), 5);
    glUseProgram(program[3]);
    glUniform1i(glGetUniformLocation(program[3], "uLightIndicesOrDataBufferTexture"), 7);
    GLuint lights, lightList;
    glGenBuffers(1, &lights);
    glGenTextures(1, &lightList);
    glBindBuffer(GL_TEXTURE_BUFFER, lights);
    glBufferData(GL_TEXTURE_BUFFER, 64, NULL, GL_DYNAMIC_DRAW);
    glActiveTexture(GL_TEXTURE7);
    glBindTexture(GL_TEXTURE_BUFFER, lightList);
    glTexBuffer(GL_TEXTURE_BUFFER, GL_RGBA32F, lights);
    GLint model = glGetUniformLocation(program[0], "uModelMatrix");

    glUseProgram(program[4]);
    glUniform1i(glGetUniformLocation(program[4], "uMaskTextureAtlas"), 5);
    if (getenv("PAGE") && !settings_page(window, program[4])) return 1;

    struct timespec begin, time;
    clock_gettime(CLOCK_MONOTONIC, &begin);
    double length = atof(argv[2]), now = 0;
    int frames = 0, polled = 0, hidden = 0, bare = 0, looks = 0, beyond = 0, checked = 0, step = 0, dots = 0;
    unsigned worst = 0;
    while (now < length) {
        clock_gettime(CLOCK_MONOTONIC, &time);
        now = (double)(time.tv_sec - begin.tv_sec) + (double)(time.tv_nsec - begin.tv_nsec) * 1e-9;
        union { uint32_t type; char room[128]; } event;
        while (PollEvent(&event)) polled += event.type == 0x300 && (*(uint32_t *)(event.room + 24) == 74 || *(uint32_t *)(event.room + 24) == 66);
        if (frames == 20) {
            struct timespec at;
            struct tm local;
            ShowWindow(window);
            clock_gettime(CLOCK_REALTIME, &at);
            localtime_r(&at.tv_sec, &local);
            printf("window shown at %02d:%02d:%02d.%03ld\n", local.tm_hour, local.tm_min, local.tm_sec, at.tv_nsec / 1000000);
        }
        if (frames == 40) { // Home opens the menu; the game must not see it
            memset(&event, 0, sizeof event);
            event.type = 0x300;
            *(uint32_t *)(event.room + 24) = 74;
            event.room[36] = 1;
            PushEvent(&event);
        }
        if (frames == 45 && !getenv("NO_MENU") && GetWindowRelativeMouseMode(window)) { puts("FAIL: the menu did not get the mouse"); return 1; }

        // Last, the page of the data in the menu: copies the log, then clears the terrain, with CLEAR.
        static int cleared;
        if (!cleared && now > length * 0.96) {
            static const int keys[] = {75, 81, 40, 82, 40, 80, 40}; // Page up, Down, Enter; Up, Enter, Left, Enter
            cleared = 1;
            for (int i = 0; i < (getenv("CLEAR") ? 14 : 6); i++) {
                memset(&event, 0, sizeof event);
                event.type = i % 2 ? 0x301 : 0x300;
                *(uint32_t *)(event.room + 24) = (uint32_t)keys[i / 2];
                event.room[36] = i % 2 == 0;
                PushEvent(&event);
            }
            while (PollEvent(&event)) {}
            const char *copied = GetClipboardText();
            if (!copied || !strstr(copied, "== horizon.log") || !strstr(copied, " started")) { puts("FAIL: the log was not copied"); return 1; }
        }

        // F9 shows the game alone for a while, then distant terrain is back at once.
        if ((!hidden && now > length * 0.7) || (hidden == 1 && now > length * 0.8)) {
            for (int down = 1; down >= 0; down--) {
                memset(&event, 0, sizeof event);
                event.type = down ? 0x300 : 0x301;
                *(uint32_t *)(event.room + 24) = 66;
                event.room[36] = (char)down;
                PushEvent(&event);
            }
            hidden++;
            while (PollEvent(&event)) polled += event.type == 0x300 && (*(uint32_t *)(event.room + 24) == 74 || *(uint32_t *)(event.room + 24) == 66);
        }

        // Walks forward and turns a little, 40 blocks above the ground.
        float scene[SCENE] = {0}, turn = (float)sin(now * 0.8) * 0.2f, c = cosf(turn), s = sinf(turn);
        float *view = scene + 32, *projection = scene + 48;
        view[0] = c; view[2] = s; view[5] = 1; view[8] = -s; view[10] = c; view[15] = 1;
        float *inverse = scene + 80;
        for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) inverse[a * 4 + b] = view[b * 4 + a];
        inverse[15] = 1;
        projection[0] = 0.9f; projection[5] = 1.6f; projection[10] = -1000.1f / 999.9f; projection[11] = -1; projection[14] = -200.0f / 999.9f;
        multiply(scene + 64, projection, view);
        float back[16] = {[0] = 1 / 0.9f, [5] = 1 / 1.6f, [11] = 1 / projection[14], [14] = -1, [15] = projection[10] / projection[14]};
        multiply(scene + 96, inverse, back);
        scene[132] = 16; scene[133] = 80; scene[134] = 16 - (float)(now / length) * 32;
        scene[136] = -inverse[8]; scene[137] = -inverse[9]; scene[138] = -inverse[10];
        scene[140] = W; scene[141] = H; scene[142] = 1.0f / W; scene[143] = 1.0f / H; scene[144] = 0.1f; scene[145] = 1000;
        for (int i = 176; i < 180; i++) scene[i] = 1;
        scene[202] = 0; scene[200] = 1; // red fog
        scene[204] = 80; scene[205] = 128;
        glBindBuffer(GL_UNIFORM_BUFFER, buffer[2]);
        glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof scene, scene);

        glBindFramebuffer(GL_FRAMEBUFFER, target);
        glViewport(0, 0, W, H);
        const float black[4] = {0}, one[4] = {1, 1, 1, 1};
        glEnable(GL_DEPTH_TEST);
        glClearBufferfv(GL_COLOR, 0, black);
        glClearBufferfv(GL_COLOR, 1, one);
        glClearBufferfv(GL_DEPTH, 0, one);
        glUseProgram(program[0]);
        glBindVertexArray(array[0]);
        // First all chunks load, for longer where that takes few pictures a second, then only the near ones are left.
        int radius = now < length * 0.4 || (frames < 60 && now < length * 0.6) ? 12 : 3, cz = (int)floorf(scene[134] / 32);
        for (int z = -radius; z <= radius; z++)
            for (int x = -radius; x <= radius; x++) {
                float matrix[16] = {[0] = 1, [5] = 1, [10] = 1, [15] = 1, [12] = (float)x * 32 - scene[132], [13] = 32 - scene[133],
                                    [14] = (float)(z + cz) * 32 - scene[134]};
                glProgramUniformMatrix4fv(program[0], model, 1, GL_FALSE, matrix);
                glDrawElements(GL_TRIANGLES, 6144, GL_UNSIGNED_INT, NULL);
            }
        glDisable(GL_DEPTH_TEST);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glClearColor(0, 0, 1, 1); // a blue sky
        glClear(GL_COLOR_BUFFER_BIT);
        glBindVertexArray(array[1]);
        float from[3] = {70 - scene[132], 50 - scene[133], -40 - scene[134]}, listed[16] = {0}; // a lamp in the world, twice in the list
        for (int k = 0; k < 16; k += 8) {
            for (int a = 0; a < 3; a++) listed[k + a] = view[a] * from[0] + view[4 + a] * from[1] + view[8 + a] * from[2];
            listed[k + 3] = 20;
            listed[k + 4] = 1;
        }
        glBufferSubData(GL_TEXTURE_BUFFER, 0, sizeof listed, listed);
        glUseProgram(program[3]);
        glEnable(GL_SCISSOR_TEST); // it leaves the sky alone
        glScissor(0, 0, 1, 1);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glDisable(GL_SCISSOR_TEST);
        glUseProgram(program[1]);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        if (hidden && !cleared && frames % 4 == 0) { // the ground 250 blocks away, where only the near chunks (112) are drawn
            static unsigned char pixel[W * 4];
            glReadPixels(0, H / 2 - 92, W, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
            for (int x = W * 3 / 4; x < W; x++) {
                int far = pixel[x * 4] > 100 && pixel[x * 4 + 2] < 100;
                if (hidden == 1) bare += far, looks++;
                else beyond += far, checked++;
            }
        }
        static int shot;
        if (getenv("SHOT") && !shot && now > length * 0.65) { // a picture to look at
            shot = 1;
            unsigned char *all = malloc(W * H * 3);
            FILE *file = fopen(getenv("SHOT"), "wb");
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, W, H, GL_RGB, GL_UNSIGNED_BYTE, all);
            glPixelStorei(GL_PACK_ALIGNMENT, 4);
            fprintf(file, "P6 %d %d 255\n", W, H);
            for (int y = H - 1; y >= 0; y--) fwrite(all + y * W * 3, 3, W, file);
            fclose(file);
            free(all);
        }
        // The game's ground is darker here than the distant one: no edge may show between them.
        if (hidden == 2 && !cleared && now > length * 0.9 && frames % 8 == 0) {
            static unsigned char column[H * 4];
            glReadPixels(W / 2, 0, 1, H, GL_RGBA, GL_UNSIGNED_BYTE, column);
            for (int y = 8; y < H && column[y * 4 + 2] < 100; y++) {
                int jump = abs(column[y * 4] - column[y * 4 - 32]);
                step = jump > step ? jump : step;
            }
            // Nor may the sides of what lies below it shine through, as dark dots.
            static unsigned char all[H][W][4];
            glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, all);
            int found = 0;
            for (int y = 4; y < H - 4; y++)
                for (int x = 0; x < W; x++) {
                    const unsigned char *above = all[y + 4][x], *below = all[y - 4][x];
                    int least = above[0] < below[0] ? above[0] : below[0];
                    found += above[2] < 100 && below[2] < 100 && all[y][x][0] < least - 25;
                }
            dots = found > dots ? found : dots;
        }
        glUseProgram(program[2]);
        glEnable(GL_SCISSOR_TEST);
        glScissor(W - 80 - frames % 200, 30, 60, 20);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glDisable(GL_SCISSOR_TEST);
        // Black pictures, which the log must tell: one, and ten in a row. Not where pixels are read.
        if (getenv("BLACK") && (frames == 60 || (frames >= 80 && frames < 90))) {
            glClearColor(0, 0, 0, 1);
            glClear(GL_COLOR_BUFFER_BIT);
        }
        glBlendFunci(0, GL_ONE, GL_ONE); // each target blends in its own way, and must be found like that
        glBlendFunci(1, GL_ZERO, GL_ONE_MINUS_SRC_COLOR);
        GLenum error = glGetError();
        if (error && !worst) worst = error;
        GL_SwapWindow(window);
        error = glGetError();
        if (error && !worst) worst = error | 0x10000;
        GLint factor[3];
        glGetIntegeri_v(GL_BLEND_SRC_RGB, 1, &factor[0]);
        glGetIntegeri_v(GL_BLEND_DST_RGB, 1, &factor[1]);
        glGetIntegeri_v(GL_BLEND_DST_RGB, 0, &factor[2]);
        if (factor[0] != GL_ZERO || factor[1] != GL_ONE_MINUS_SRC_COLOR || factor[2] != GL_ONE || glIsEnabledi(GL_BLEND, 1)) {
            puts("FAIL: the blending of the game was changed");
            return 1;
        }
        frames++;
        usleep(8000); // gentle on whatever else uses the graphics card
    }
    int count;
    printf("%d frames, %.0f fps, distant terrain in %d of %d pixels, %d of %d with F9, largest step in the ground %d, dots in it %d, keys of the mod seen %d times, GL error %x\n", frames, frames / now, beyond, checked, bare, looks, step, dots,
           polled, worst);
    int off = getenv("NO_TERRAIN") != NULL;
    if (worst || polled || GetKeyboardState(&count)[74] || !checked || !looks || bare || step > 60 || dots > 100 || (off ? beyond : beyond < checked * 9 / 10)) { puts("FAIL"); return 1; }
    puts("PASS: game");
    fflush(stdout);
    Quit(); // the terrain is saved and the log gets its last line
    exit(0);
}
