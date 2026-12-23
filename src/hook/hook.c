// Hytale Horizon: stands in for the game's SDL3 library, which stays beside it under another name,
// and sees the OpenGL calls of the game. It lets Horizons record and draw distant terrain, hands
// finished frames to frame generation and Reflex, and shows its menu. It never touches the game's
// files, memory or network.
#define _GNU_SOURCE
#include <GL/glcorearb.h>
#include <dlfcn.h>
#include <math.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "core/files.h"
#include "core/settings.h"
#include "framegen/framegen.h"
#include "gl/gl41.h"
#include "hook/shaders.h"
#include "horizons/horizons.h"
#include "horizons/voxels.h"
#include "menu/menu.h"

typedef void (*Proc)(void);
// The game's own SDL3, which the installer has put beside the mod.
#if defined(_WIN32)
#define ORIGINAL_SDL "SDL3_horizon.dll"
#elif defined(__APPLE__)
#define ORIGINAL_SDL "@loader_path/libSDL3.horizon-original.dylib"
#else
#define ORIGINAL_SDL "libSDL3.horizon-original.so"
#endif

#ifdef _WIN32
#define EXPORT // src/windows/exports.def
#else
#define EXPORT __attribute__((visibility("default")))
#endif
__attribute__((used)) static const char marker[] = "HYTALE_HORIZON_PROXY_V1";
enum { SCENE = 208, HORIZON_UNIT = 32, NATIVE_RADIUS = 384 };

// ---- The game's SDL3

static void *sdl(const char *name)
{
    static void *library;
    if (!library) library = dlopen(ORIGINAL_SDL, RTLD_NOW | RTLD_NOLOAD);
    void *found = library ? dlsym(library, name) : NULL;
    if (!found) log_line("SDL3 has no %s", name);
    return found;
}
#define SDL(type, name, ...)                                                                                       \
    static type (*real)(__VA_ARGS__);                                                                              \
    if (!real) real = (type (*)(__VA_ARGS__))sdl(name)

// ---- OpenGL

#define GL_USED(X)                                                                                                 \
    X(ActiveTexture, PFNGLACTIVETEXTUREPROC) X(BindBuffer, PFNGLBINDBUFFERPROC)                                    \
    X(BindBufferBase, PFNGLBINDBUFFERBASEPROC) X(BindBufferRange, PFNGLBINDBUFFERRANGEPROC)                        \
    X(BindFramebuffer, PFNGLBINDFRAMEBUFFERPROC) X(BindSampler, PFNGLBINDSAMPLERPROC)                              \
    X(BindTexture, PFNGLBINDTEXTUREPROC) X(BindVertexArray, PFNGLBINDVERTEXARRAYPROC)                              \
    X(BlendEquationSeparate, PFNGLBLENDEQUATIONSEPARATEPROC) X(BlendFuncSeparate, PFNGLBLENDFUNCSEPARATEPROC)      \
    X(BufferData, PFNGLBUFFERDATAPROC) X(BufferSubData, PFNGLBUFFERSUBDATAPROC) X(ColorMask, PFNGLCOLORMASKPROC)   \
    X(AttachShader, PFNGLATTACHSHADERPROC) X(CompileShader, PFNGLCOMPILESHADERPROC)                                \
    X(CreateProgram, PFNGLCREATEPROGRAMPROC) X(CreateShader, PFNGLCREATESHADERPROC)                                \
    X(DeleteShader, PFNGLDELETESHADERPROC) X(DeleteProgram, PFNGLDELETEPROGRAMPROC) X(Disable, PFNGLDISABLEPROC)   \
    X(DrawArrays, PFNGLDRAWARRAYSPROC) X(DrawArraysInstanced, PFNGLDRAWARRAYSINSTANCEDPROC)                        \
    X(DrawElements, PFNGLDRAWELEMENTSPROC) X(DrawElementsInstanced, PFNGLDRAWELEMENTSINSTANCEDPROC)                \
    X(Enable, PFNGLENABLEPROC) X(GenTextures, PFNGLGENTEXTURESPROC) X(GenVertexArrays, PFNGLGENVERTEXARRAYSPROC)   \
    X(GetActiveUniformBlockiv, PFNGLGETACTIVEUNIFORMBLOCKIVPROC) X(GetAttachedShaders, PFNGLGETATTACHEDSHADERSPROC) \
    X(GetBooleanv, PFNGLGETBOOLEANVPROC) X(GetBufferSubData, PFNGLGETBUFFERSUBDATAPROC)                            \
    X(GetIntegeri_v, PFNGLGETINTEGERI_VPROC) X(GetIntegerv, PFNGLGETINTEGERVPROC)                                  \
    X(GetProgramiv, PFNGLGETPROGRAMIVPROC) X(GetShaderInfoLog, PFNGLGETSHADERINFOLOGPROC)                          \
    X(GetShaderiv, PFNGLGETSHADERIVPROC) X(GetUniformBlockIndex, PFNGLGETUNIFORMBLOCKINDEXPROC)                    \
    X(GetUniformLocation, PFNGLGETUNIFORMLOCATIONPROC) X(GetUniformfv, PFNGLGETUNIFORMFVPROC) X(IsEnabled, PFNGLISENABLEDPROC)                            \
    X(LinkProgram, PFNGLLINKPROGRAMPROC) X(MapBufferRange, PFNGLMAPBUFFERRANGEPROC)                                \
    X(PixelStorei, PFNGLPIXELSTOREIPROC) X(ProgramUniform1fv, PFNGLPROGRAMUNIFORM1FVPROC)                          \
    X(ProgramUniform1i, PFNGLPROGRAMUNIFORM1IPROC) \
    X(ProgramUniform1f, PFNGLPROGRAMUNIFORM1FPROC)                                                                 \
    X(ProgramUniformMatrix4fv, PFNGLPROGRAMUNIFORMMATRIX4FVPROC) X(ShaderSource, PFNGLSHADERSOURCEPROC)            \
    X(TexImage2D, PFNGLTEXIMAGE2DPROC) X(TexParameteri, PFNGLTEXPARAMETERIPROC) X(Uniform1i, PFNGLUNIFORM1IPROC)   \
    X(UniformMatrix4fv, PFNGLUNIFORMMATRIX4FVPROC) X(UnmapBuffer, PFNGLUNMAPBUFFERPROC)                            \
    X(UseProgram, PFNGLUSEPROGRAMPROC) X(Viewport, PFNGLVIEWPORTPROC)
#define DECLARE(name, type) static type r_gl##name;
GL_USED(DECLARE)
#undef DECLARE

static Proc real_proc(const char *name)
{
    SDL(Proc, "SDL_GL_GetProcAddress", const char *);
    return real ? real(name) : NULL;
}

static int gl_ready(void)
{
    static int state;
    if (state) return state > 0;
    state = 1;
#define LOAD(name, type)                                                                                           \
    if (!(r_gl##name = (type)real_proc("gl" #name))) { log_line("OpenGL has no gl" #name); state = -1; }
    GL_USED(LOAD)
#undef LOAD
    if (state > 0 && gl41_needed(real_proc)) r_glGetIntegeri_v = (PFNGLGETINTEGERI_VPROC)gl41_proc("glGetIntegeri_v");
    return state > 0;
}

// ---- Programs

typedef struct {
    int kind, mesh; // SHADER_*, HV_MESH_* or -1
    int model, texture, depth, horizon, valid, reach, tint; // uniform locations
    int textureUnit, depthUnit, reachFrame, reachSet, block;
    float matrix[16];
    int moved; // matrix holds something
} Program;
typedef struct {
    int kind, mesh, patched;
    char *original; // of a patched one
} Shader;
enum { IDS = 1 << 14 };
static Program *programs[IDS];
static Shader *shaders[IDS];
static pthread_mutex_t programLock = PTHREAD_MUTEX_INITIALIZER; // shaders may be built on another thread
static Program *current; // of the render thread
static int frame = 1;

static void APIENTRY my_glShaderSource(GLuint id, GLsizei count, const GLchar *const *strings, const GLint *lengths)
{
    if (!gl_ready() || id >= IDS) {
        r_glShaderSource(id, count, strings, lengths);
        return;
    }
    size_t size = 1, at = 0;
    for (int i = 0; i < count; i++) size += lengths && lengths[i] >= 0 ? (size_t)lengths[i] : strlen(strings[i]);
    char *source = malloc(size);
    for (int i = 0; source && i < count; i++) {
        size_t part = lengths && lengths[i] >= 0 ? (size_t)lengths[i] : strlen(strings[i]);
        memcpy(source + at, strings[i], part);
        at += part;
    }
    GLint type = 0;
    r_glGetShaderiv(id, GL_SHADER_TYPE, &type);
    pthread_mutex_lock(&programLock);
    Shader *shader = shaders[id] ? shaders[id] : (shaders[id] = calloc(1, sizeof *shader));
    if (!source || !shader) {
        pthread_mutex_unlock(&programLock);
        free(source);
        r_glShaderSource(id, count, strings, lengths);
        return;
    }
    source[at] = 0;
    free(shader->original);
    *shader = (Shader){.kind = shader_kind(source, type == GL_VERTEX_SHADER), .mesh = -1};
    if (shader->kind == SHADER_TERRAIN) shader->mesh = shader_mesh(source);
    static char *extra;
    if (!extra && !(extra = read_file("horizons/game.glsl", NULL))) log_line("missing files/horizons/game.glsl");
    char *patched = shader->kind && type != GL_GEOMETRY_SHADER ? shader_patch(source, shader->kind, extra) : NULL;
    if (patched) {
        const char *text = patched;
        GLint ok = 0;
        r_glShaderSource(id, 1, &text, NULL);
        r_glCompileShader(id);
        r_glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
        if (ok) {
            shader->patched = 1;
            shader->original = source;
            source = NULL;
        } else {
            char why[512] = "";
            r_glGetShaderInfoLog(id, sizeof why - 1, NULL, why);
            log_line("shader %d is left as it is: %s", shader->kind, why);
        }
        free(patched);
    }
    if (source) r_glShaderSource(id, count, strings, lengths);
    pthread_mutex_unlock(&programLock);
    free(source);
}

// Wine 11 counts the shaders of a program but does not name them: remembered for that case.
static GLuint attachedTo[IDS][4];
static void APIENTRY my_glAttachShader(GLuint id, GLuint shader)
{
    pthread_mutex_lock(&programLock);
    for (int i = 0; id < IDS && i < 4; i++)
        if (!attachedTo[id][i]) { attachedTo[id][i] = shader; break; }
    pthread_mutex_unlock(&programLock);
    r_glAttachShader(id, shader);
}

static void APIENTRY my_glLinkProgram(GLuint id)
{
    if (!gl_ready() || id >= IDS) {
        r_glLinkProgram(id);
        return;
    }
    GLuint attached[8] = {0};
    GLsizei count = 0;
    r_glGetAttachedShaders(id, 8, &count, attached);
    r_glLinkProgram(id);
    pthread_mutex_lock(&programLock);
    if (count > 0 && count <= 4 && !attached[0]) memcpy(attached, attachedTo[id], sizeof attachedTo[id]);
    memset(attachedTo[id], 0, sizeof attachedTo[id]);
    Program found = {.mesh = -1, .block = -1};
    int patched = 0;
    for (int i = 0; i < count; i++) {
        Shader *shader = attached[i] < IDS ? shaders[attached[i]] : NULL;
        if (!shader || !shader->kind) continue;
        if (!found.kind || shader->kind != SHADER_TERRAIN) found.kind = shader->kind;
        if (shader->mesh >= 0) found.mesh = shader->mesh;
        patched |= shader->patched;
    }
    GLint ok = 0;
    if (found.kind) r_glGetProgramiv(id, GL_LINK_STATUS, &ok);
    if (found.kind && !ok && patched) {
        log_line("program %u does not link with distant terrain, using the game's shaders", id);
        for (int i = 0; i < count; i++) {
            Shader *shader = attached[i] < IDS ? shaders[attached[i]] : NULL;
            if (!shader || !shader->patched) continue;
            const char *text = shader->original;
            r_glShaderSource(attached[i], 1, &text, NULL);
            r_glCompileShader(attached[i]);
            shader->patched = 0;
        }
        r_glLinkProgram(id);
        r_glGetProgramiv(id, GL_LINK_STATUS, &ok);
    }
    if (found.kind && ok) {
        Program *program = programs[id] ? programs[id] : calloc(1, sizeof *program);
        if (program) {
            found.model = found.mesh >= 0 ? r_glGetUniformLocation(id, "uModelMatrix") : -1;
            found.texture = found.mesh >= 0 ? r_glGetUniformLocation(id, "uTexture") : -1;
            found.depth = found.kind == SHADER_LIGHTING ? r_glGetUniformLocation(id, "uDepthTexture") : -1;
            found.horizon = r_glGetUniformLocation(id, "uHookHorizon");
            found.valid = r_glGetUniformLocation(id, "uHookHorizonValid");
            found.reach = r_glGetUniformLocation(id, "uHookHorizonReach");
            found.tint = found.mesh == HV_MESH_FLUIDS ? r_glGetUniformLocation(id, "uWaterTintColor") : -1;
            GLuint block = r_glGetUniformBlockIndex(id, "uboSceneDataBlock");
            if (block != GL_INVALID_INDEX) found.block = (int)block;
            // Never the unit of another kind of texture, not even while there is no terrain.
            if (found.horizon >= 0) r_glProgramUniform1i(id, found.horizon, HORIZON_UNIT);
            int used = current && current == programs[id];
            *program = found;
            programs[id] = program;
            if (used) current = program;
        }
    } else if (programs[id]) {
        if (current == programs[id]) current = NULL;
        free(programs[id]);
        programs[id] = NULL;
    }
    pthread_mutex_unlock(&programLock);
}

static void APIENTRY my_glDeleteProgram(GLuint id)
{
    // It stays usable while it is current, but nothing needs to be known of it then.
    pthread_mutex_lock(&programLock);
    if (id < IDS && programs[id]) {
        if (current == programs[id]) current = NULL;
        free(programs[id]);
        programs[id] = NULL;
    }
    pthread_mutex_unlock(&programLock);
    r_glDeleteProgram(id);
}

static GLuint currentId;
static void APIENTRY my_glUseProgram(GLuint id)
{
    currentId = id;
    current = id < IDS ? programs[id] : NULL;
    r_glUseProgram(id);
}

static void note_matrix(Program *p, GLint at, GLsizei count, GLboolean turned, const GLfloat *value)
{
    if (!p || p->mesh < 0 || at != p->model || at < 0 || count < 1 || turned) return;
    memcpy(p->matrix, value, sizeof p->matrix);
    p->moved = 1;
}
static void note_unit(Program *p, GLint at, GLint value)
{
    if (!p || at < 0) return;
    if (at == p->texture) p->textureUnit = value;
    if (at == p->depth) p->depthUnit = value;
}
static void APIENTRY my_glUniformMatrix4fv(GLint at, GLsizei count, GLboolean turned, const GLfloat *value)
{
    note_matrix(current, at, count, turned, value);
    r_glUniformMatrix4fv(at, count, turned, value);
}
static void APIENTRY my_glProgramUniformMatrix4fv(GLuint id, GLint at, GLsizei count, GLboolean turned, const GLfloat *value)
{
    note_matrix(id < IDS ? programs[id] : NULL, at, count, turned, value);
    r_glProgramUniformMatrix4fv(id, at, count, turned, value);
}
static void APIENTRY my_glUniform1i(GLint at, GLint value)
{
    note_unit(current, at, value);
    r_glUniform1i(at, value);
}
static void APIENTRY my_glProgramUniform1i(GLuint id, GLint at, GLint value)
{
    note_unit(id < IDS ? programs[id] : NULL, at, value);
    r_glProgramUniform1i(id, at, value);
}

// ---- The camera, from the game's scene buffer. Copies are kept of what the game writes there:
// reading it back would wait for the GPU.

typedef struct {
    GLuint buffer;
    int frame; // of the last write seen
    char *mapped;
    ptrdiff_t offset, size;
    float scene[SCENE];
} SceneCopy;
static SceneCopy copies[8];
static int copiesUsed;
static GLuint uniformBuffer; // bound to GL_UNIFORM_BUFFER
static float scene[SCENE], previousScene[SCENE];
static int sceneFrame, previousFrame, sceneCut;

static double seconds(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)now.tv_sec + (double)now.tv_nsec * 1e-9;
}

static SceneCopy *copy_of(GLuint buffer)
{
    for (int i = 0; buffer && i < copiesUsed; i++)
        if (copies[i].buffer == buffer) return &copies[i];
    return NULL;
}

static void copy_write(SceneCopy *copy, ptrdiff_t offset, ptrdiff_t size, const void *data)
{
    ptrdiff_t whole = sizeof copy->scene;
    if (!copy || !data || offset < 0 || offset >= whole || size <= 0) return;
    memcpy((char *)copy->scene + offset, data, (size_t)(size < whole - offset ? size : whole - offset));
    copy->frame = frame;
}

static void APIENTRY my_glBindBuffer(GLenum target, GLuint buffer)
{
    if (target == GL_UNIFORM_BUFFER) uniformBuffer = buffer;
    r_glBindBuffer(target, buffer);
}
static void APIENTRY my_glBindBufferBase(GLenum target, GLuint index, GLuint buffer)
{
    if (target == GL_UNIFORM_BUFFER) uniformBuffer = buffer;
    r_glBindBufferBase(target, index, buffer);
}
static void APIENTRY my_glBindBufferRange(GLenum target, GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size)
{
    if (target == GL_UNIFORM_BUFFER) uniformBuffer = buffer;
    r_glBindBufferRange(target, index, buffer, offset, size);
}
static void APIENTRY my_glBufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage)
{
    if (target == GL_UNIFORM_BUFFER) copy_write(copy_of(uniformBuffer), 0, size, data);
    r_glBufferData(target, size, data, usage);
}
static void APIENTRY my_glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void *data)
{
    if (target == GL_UNIFORM_BUFFER) copy_write(copy_of(uniformBuffer), offset, size, data);
    r_glBufferSubData(target, offset, size, data);
}
static void *APIENTRY my_glMapBufferRange(GLenum target, GLintptr offset, GLsizeiptr size, GLbitfield access)
{
    char *mapped = r_glMapBufferRange(target, offset, size, access);
    SceneCopy *copy = target == GL_UNIFORM_BUFFER && access & GL_MAP_WRITE_BIT ? copy_of(uniformBuffer) : NULL;
    if (copy) copy->mapped = mapped, copy->offset = offset, copy->size = size;
    return mapped;
}
static GLboolean APIENTRY my_glUnmapBuffer(GLenum target)
{
    SceneCopy *copy = target == GL_UNIFORM_BUFFER ? copy_of(uniformBuffer) : NULL;
    if (copy && copy->mapped) {
        copy_write(copy, copy->offset, copy->size, copy->mapped);
        copy->mapped = NULL;
    }
    return r_glUnmapBuffer(target);
}

// The scene the program draws with. The first draw of a frame can still have the last frame's
// buffer; by the lighting it is the one the terrain was drawn with, so that pass asks again.
static int scene_read(const Program *p, int again)
{
    if (sceneFrame == frame && !again) return 1;
    if (p->block < 0) return sceneFrame == frame;
    GLint binding = 0, buffer = 0;
    r_glGetActiveUniformBlockiv(currentId, (GLuint)p->block, GL_UNIFORM_BLOCK_BINDING, &binding);
    r_glGetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, (GLuint)binding, &buffer);
    if (buffer <= 0) return sceneFrame == frame;
    SceneCopy *copy = copy_of((GLuint)buffer);
    if (!copy || frame - copy->frame > 1) {
        if (sceneFrame == frame) return 1;
        if (!copy) {
            static int next;
            copy = &copies[next++ % 8];
            if (copiesUsed < 8) copiesUsed++;
            *copy = (SceneCopy){.buffer = (GLuint)buffer};
        }
        r_glBindBuffer(GL_UNIFORM_BUFFER, (GLuint)buffer);
        r_glGetBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof copy->scene, copy->scene);
        r_glBindBuffer(GL_UNIFORM_BUFFER, uniformBuffer);
        copy->frame = frame - 2; // until a write is seen
    }
    float fresh[SCENE];
    memcpy(fresh, copy->scene, sizeof fresh);
    if (!isfinite(fresh[48]) || fabsf(fresh[48]) < 0.001f || !(fresh[144] > 0)) return sceneFrame == frame;
    // The projection that the terrain really has: view-projection times inverse view.
    for (int column = 0; column < 4; column++)
        for (int row = 0; row < 4; row++) {
            float sum = 0;
            for (int i = 0; i < 4; i++) sum += fresh[64 + i * 4 + row] * fresh[80 + column * 4 + i];
            fresh[48 + column * 4 + row] = sum;
        }
    if (sceneFrame != frame) {
        memcpy(previousScene, scene, sizeof scene);
        previousFrame = sceneFrame;
    }
    memcpy(scene, fresh, sizeof scene);
    sceneFrame = frame;
    float moved = 0, facing = 0;
    for (int i = 0; i < 3; i++) {
        moved += (scene[132 + i] - previousScene[132 + i]) * (scene[132 + i] - previousScene[132 + i]);
        facing += scene[136 + i] * previousScene[136 + i];
    }
    sceneCut = previousFrame != frame - 1 || moved > 256 || facing < 0.5f || fabsf(scene[48] - previousScene[48]) > 0.05f ||
               scene[140] != previousScene[140] || scene[141] != previousScene[141];
    return 1;
}

// ---- Frame generation and Reflex

static void *window;
static int swapInterval = 1, generating, generatorState, outputWidth, outputHeight, renderWidth, renderHeight;

static int wants_vulkan(void) { return HAS_VULKAN && (setting[SET_FRAMEGEN] || setting[SET_REFLEX]); }

static unsigned frame_interval(int generated)
{
    // Vulkan does not wait for the screen as the game's vertical sync does: Reflex keeps the pace.
    if (!swapInterval) return 0;
    typedef struct { uint32_t display, format; int w, h; float density, rate; } Mode;
    SDL(uint32_t, "SDL_GetDisplayForWindow", void *);
    static const Mode *(*mode)(uint32_t);
    if (!mode) mode = (const Mode *(*)(uint32_t))sdl("SDL_GetCurrentDisplayMode");
    static double checked;
    static float rate;
    if (seconds() - checked > 2 && real && mode) {
        const Mode *now = mode(real(window));
        checked = seconds();
        rate = now ? now->rate : 0;
    }
    return rate > 20 ? (unsigned)((float)(generated + 1) * 1e6f / rate) : 0;
}

static int opened; // the game's window is on the screen

static int generator_ready(int width, int height)
{
    static int tried;
    int wanted = setting[SET_FRAMEGEN] << 4 | setting[SET_REFLEX];
    if (tried != wanted) {
        tried = wanted;
        if (generatorState < 0) generatorState = 0;
    }
    if (generatorState < 0 || !window || !outputWidth || !opened) return 0;
    if (!generatorState) {
        char directory[4200];
        snprintf(directory, sizeof directory, "%s/files/dlss", mod_directory());
        if (!hf_init(log_line, real_proc, directory, window)) {
            log_line("framegen: %s", hf_status());
            hf_shutdown();
            generatorState = -1;
            return 0;
        }
        generatorState = 1;
    }
    int generated = setting[SET_FRAMEGEN] < hf_max_generated() ? setting[SET_FRAMEGEN] : hf_max_generated();
    if (hf_configure(width, height, outputWidth, outputHeight, generated, setting[SET_REFLEX], frame_interval(generated))) {
        generating = 1;
        return 1;
    }
    log_line("framegen: %s", hf_status());
    hf_shutdown();
    generatorState = -1;
    generating = 0;
    return 0;
}

// ---- Draws

static unsigned horizonImage;
static int hidden; // distant terrain, for a look at the game alone
static int litFrame, hudlessFrame, followed, nearRadius;
static char worldName[160];

// Which world this is, before anything of the frame is recorded or drawn.
static void follow_world(void)
{
    if (followed == frame) return;
    followed = frame;
    hidden = menu_hides(); // for the whole frame
    static int ready;
    if (!ready) {
        char directory[4200];
        snprintf(directory, sizeof directory, "%s/files", mod_directory());
        hz_setup(real_proc, read_file, log_line, directory);
        ready = 1;
    }
    const HpPlace *place = hp_poll();
    if (strcmp(worldName, place->ready ? place->name : "")) snprintf(worldName, sizeof worldName, "%s", place->ready ? place->name : "");
    hz_select(setting[SET_TERRAIN]);
    hz_detail(setting[SET_DETAIL]);
    hz_place(place);
}

static void lighting(Program *p)
{
    if (litFrame == frame || !scene_read(p, 1)) return;
    GLint viewport[4], depth = 0;
    r_glGetIntegerv(GL_VIEWPORT, viewport);
    if (viewport[2] < 320 || viewport[3] < 200) return; // a picture in the interface
    litFrame = frame;
    float end = scene[205]; // the fog ends where the game's own terrain does
    nearRadius = end >= 32 && end <= 2048 ? (int)end : NATIVE_RADIUS;
    static char fogWorld[sizeof worldName];
    if (frame % 512 == 0 && strcmp(fogWorld, worldName)) {
        strcpy(fogWorld, worldName);
        log_line("fog of the game: from %.0f to %.0f, depth %.0f ^ %.1f, eye at %.0f", scene[204], scene[205], scene[206], scene[207],
                 scene[133]);
    }
    horizonImage = setting[SET_TERRAIN] ? hz_render(frame, scene, p->depthUnit, nearRadius, setting[SET_DISTANCE]) : 0;
    if (hidden) horizonImage = 0; // drawn all the same, so that it is back at once
    if (!HAS_VULKAN || !setting[SET_FRAMEGEN] || menu_compares()) return;
    renderWidth = viewport[2];
    renderHeight = viewport[3];
    if (!generator_ready(renderWidth, renderHeight) || p->depthUnit < 0) return;
    r_glGetIntegeri_v(GL_TEXTURE_BINDING_2D, (GLuint)p->depthUnit, &depth);
    hf_inputs((GLuint)depth, horizonImage, scene, previousScene);
}

static void before_draw(GLsizei count, GLenum type, const void *indices, int elements)
{
    Program *p = current;
    if (!p) return;
    if (p->kind == SHADER_INTERFACE) {
        if (hudlessFrame == frame || litFrame != frame || !generating) return;
        GLint target = -1;
        r_glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &target);
        if (target) return;
        hudlessFrame = frame;
        hf_hudless();
        return;
    }
    if (p->mesh >= 0 || p->kind == SHADER_LIGHTING) {
        follow_world();
        if (generating) hf_render_begins();
    }
    if (p->mesh >= 0 && elements && type == GL_UNSIGNED_INT && p->moved && setting[SET_TERRAIN] && scene_read(p, 0)) {
        GLint atlas = 0;
        static int atlasFrame;
        if (atlasFrame != frame && p->textureUnit >= 0) {
            r_glGetIntegeri_v(GL_TEXTURE_BINDING_2D_ARRAY, (GLuint)p->textureUnit, &atlas);
            if (atlas) atlasFrame = frame;
        }
        if (atlas || atlasFrame == frame)
            hz_mesh(frame, p->mesh, scene, p->matrix, (GLuint)atlas, count, (size_t)indices);
    }
    static int tintFrame;
    if (p->tint >= 0 && tintFrame != frame) {
        float tint[3] = {0};
        tintFrame = frame;
        r_glGetUniformfv(currentId, p->tint, tint);
        if (tint[0] + tint[1] + tint[2] > 0) hz_water(tint);
    }
    if (p->kind == SHADER_LIGHTING) lighting(p);
    if (p->reach >= 0 && p->reachFrame != frame) {
        static const float none[HZ_SECTORS];
        int on = setting[SET_TERRAIN] && !hidden;
        p->reachFrame = frame;
        if (on || p->reachSet) r_glProgramUniform1fv(currentId, p->reach, HZ_SECTORS, on ? hz_reach() : none);
        p->reachSet = on;
    }
    if (p->valid >= 0) {
        int valid = litFrame == frame && horizonImage;
        r_glProgramUniform1i(currentId, p->valid, valid);
        if (!valid) return;
        // The game uses fewer than 32 units: nothing to put back but the active one.
        GLint unit;
        r_glGetIntegerv(GL_ACTIVE_TEXTURE, &unit);
        r_glActiveTexture(GL_TEXTURE0 + HORIZON_UNIT);
        r_glBindTexture(GL_TEXTURE_2D, horizonImage);
        r_glBindSampler(HORIZON_UNIT, 0);
        r_glActiveTexture((GLenum)unit);
    }
}

static void APIENTRY my_glDrawElements(GLenum mode, GLsizei count, GLenum type, const void *indices)
{
    before_draw(count, type, indices, 1);
    r_glDrawElements(mode, count, type, indices);
}
static void APIENTRY my_glDrawElementsInstanced(GLenum mode, GLsizei count, GLenum type, const void *indices, GLsizei instances)
{
    before_draw(count, type, indices, 0);
    r_glDrawElementsInstanced(mode, count, type, indices, instances);
}
static void APIENTRY my_glDrawArrays(GLenum mode, GLint first, GLsizei count)
{
    before_draw(count, 0, NULL, 0);
    r_glDrawArrays(mode, first, count);
}
static void APIENTRY my_glDrawArraysInstanced(GLenum mode, GLint first, GLsizei count, GLsizei instances)
{
    before_draw(count, 0, NULL, 0);
    r_glDrawArraysInstanced(mode, first, count, instances);
}

// ---- The menu over the finished frame

static void show(const MenuPicture *picture)
{
    static GLuint program, array, texture;
    static int width, height, failed;
    static GLint place, look;
    if (failed || !picture->pixels) return;
    if (!program) {
        const char *source[2] = {
            "#version 410 core\nuniform vec4 place;\nout vec2 at;\n"
            "void main() {\n    at = vec2(gl_VertexID & 1, gl_VertexID >> 1);\n"
            "    gl_Position = vec4(place.xy + at * place.zw, 0.0, 1.0);\n}\n",
            "#version 410 core\nin vec2 at;\nuniform sampler2D picture;\nuniform float alpha;\nout vec4 color;\n"
            "void main() { color = texture(picture, at) * alpha; }\n"};
        program = r_glCreateProgram();
        for (int i = 0; i < 2; i++) {
            GLuint shader = r_glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
            r_glShaderSource(shader, 1, &source[i], NULL);
            r_glCompileShader(shader);
            r_glAttachShader(program, shader);
            r_glDeleteShader(shader);
        }
        r_glLinkProgram(program);
        GLint ok = 0;
        r_glGetProgramiv(program, GL_LINK_STATUS, &ok);
        place = r_glGetUniformLocation(program, "place");
        look = r_glGetUniformLocation(program, "alpha");
        r_glGenVertexArrays(1, &array);
        r_glGenTextures(1, &texture);
        if (!ok) { failed = 1; log_line("the menu cannot be drawn"); return; }
    }
    static const GLenum switches[] = {GL_DEPTH_TEST, GL_SCISSOR_TEST, GL_CULL_FACE, GL_STENCIL_TEST, GL_FRAMEBUFFER_SRGB,
                                      GL_RASTERIZER_DISCARD, GL_BLEND};
    enum { SWITCHES = sizeof switches / sizeof *switches };
    static const GLenum unpack[] = {GL_UNPACK_ROW_LENGTH, GL_UNPACK_ALIGNMENT, GL_UNPACK_SKIP_ROWS, GL_UNPACK_SKIP_PIXELS};
    GLint used, vertexArray, target, unit, bound, sampler, viewport[4], factor[4], equation[2], packed[4], unpackBuffer;
    GLboolean on[SWITCHES], mask[4];
    r_glGetIntegerv(GL_CURRENT_PROGRAM, &used);
    r_glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vertexArray);
    r_glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &target);
    r_glGetIntegerv(GL_ACTIVE_TEXTURE, &unit);
    r_glActiveTexture(GL_TEXTURE0);
    r_glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
    r_glGetIntegerv(GL_SAMPLER_BINDING, &sampler);
    r_glGetIntegerv(GL_VIEWPORT, viewport);
    r_glGetIntegerv(GL_BLEND_SRC_RGB, &factor[0]);
    r_glGetIntegerv(GL_BLEND_DST_RGB, &factor[1]);
    r_glGetIntegerv(GL_BLEND_SRC_ALPHA, &factor[2]);
    r_glGetIntegerv(GL_BLEND_DST_ALPHA, &factor[3]);
    r_glGetIntegerv(GL_BLEND_EQUATION_RGB, &equation[0]);
    r_glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &equation[1]);
    r_glGetBooleanv(GL_COLOR_WRITEMASK, mask);
    for (int i = 0; i < SWITCHES; i++) {
        on[i] = r_glIsEnabled(switches[i]);
        (switches[i] == GL_BLEND ? r_glEnable : r_glDisable)(switches[i]);
    }
    r_glBindTexture(GL_TEXTURE_2D, texture);
    if (picture->changed || width != picture->width || height != picture->height) {
        for (int i = 0; i < 4; i++) {
            r_glGetIntegerv(unpack[i], &packed[i]);
            r_glPixelStorei(unpack[i], i == 0 ? picture->stride / 4 : i == 1 ? 4 : 0);
        }
        r_glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpackBuffer);
        r_glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        width = picture->width;
        height = picture->height;
        r_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, picture->pixels);
        r_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        r_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        r_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        r_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        r_glBindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)unpackBuffer);
        for (int i = 0; i < 4; i++) r_glPixelStorei(unpack[i], packed[i]);
    }
    r_glBindSampler(0, 0);
    r_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    r_glViewport(0, 0, outputWidth, outputHeight);
    r_glColorMask(1, 1, 1, 0);
    r_glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
    r_glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    r_glUseProgram(program);
    static PFNGLPROGRAMUNIFORM4FPROC uniform4f;
    if (!uniform4f) uniform4f = (PFNGLPROGRAMUNIFORM4FPROC)real_proc("glProgramUniform4f");
    float sx = 2.0f / (float)outputWidth, sy = 2.0f / (float)outputHeight;
    uniform4f(program, place, ((float)picture->x + picture->shift) * sx - 1, 1 - (float)picture->y * sy, (float)width * sx,
              -(float)height * sy);
    r_glProgramUniform1f(program, look, picture->alpha);
    r_glBindVertexArray(array);
    r_glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    r_glBindVertexArray((GLuint)vertexArray);
    r_glUseProgram((GLuint)used);
    r_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)target);
    r_glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    r_glColorMask(mask[0], mask[1], mask[2], mask[3]);
    r_glBlendEquationSeparate((GLenum)equation[0], (GLenum)equation[1]);
    r_glBlendFuncSeparate((GLenum)factor[0], (GLenum)factor[1], (GLenum)factor[2], (GLenum)factor[3]);
    r_glBindTexture(GL_TEXTURE_2D, (GLuint)bound);
    r_glBindSampler(0, (GLuint)sampler);
    r_glActiveTexture((GLenum)unit);
    for (int i = 0; i < SWITCHES; i++) (on[i] ? r_glEnable : r_glDisable)(switches[i]);
}

// Averages over the last frames, twice a second.
static void measure(MenuFacts *facts, double now)
{
    enum { KEPT = 512 };
    static float took[KEPT], fps, low, ms;
    static int at;
    static double last, updated;
    if (last && now > last) took[at++ % KEPT] = (float)(now - last);
    last = now;
    int count = at < KEPT ? at : KEPT;
    if (now - updated > 0.5 && count > 10) {
        float sum = 0, slowest = 0;
        int recent = 0, worst = count / 100 + 1;
        while (recent < count && sum < 1) sum += took[(at - 1 - recent++) % KEPT];
        float sorted[KEPT];
        memcpy(sorted, took, sizeof sorted);
        for (int i = 0; i < worst; i++) { // the slowest hundredth
            int most = i;
            for (int k = i + 1; k < count; k++)
                if (sorted[k] > sorted[most]) most = k;
            float swap = sorted[i];
            sorted[i] = sorted[most];
            sorted[most] = swap;
            slowest += sorted[i];
        }
        fps = (float)recent / sum;
        ms = sum / (float)recent * 1000;
        low = (float)worst / slowest;
        updated = now;
    }
    facts->fps = fps;
    facts->low = low;
    facts->ms = ms;
}

EXPORT bool SDL_GL_SwapWindow(void *target)
{
    SDL(bool, "SDL_GL_SwapWindow", void *);
    if (!gl_ready()) return real(target);
    static int started;
    if (!started++) log_line("Hytale Horizon started, files in %s", mod_directory());
    static bool (*pixels)(void *, int *, int *), (*size)(void *, int *, int *);
    if (!pixels) {
        pixels = (bool (*)(void *, int *, int *))sdl("SDL_GetWindowSizeInPixels");
        size = (bool (*)(void *, int *, int *))sdl("SDL_GetWindowSize");
    }
    window = target;
    int width = 0, height = 0, w = 0, h = 0;
    if (pixels) pixels(target, &width, &height);
    if (size && size(target, &w, &h)) menu_window((float)w, (float)h);
    // The game's window takes its new size only when the game swaps it.
    int resized = width != outputWidth || height != outputHeight;
    outputWidth = width;
    outputHeight = height;
    // Pictures shown over the game's window need that window on the screen, and Wayland opens it with
    // the first picture that the game itself swaps while it is not hidden. The game starts hidden.
    static uint64_t (*flags)(void *);
    static int own;
    static double since;
    if (!flags) flags = (uint64_t (*)(void *))sdl("SDL_GetWindowFlags");
    double now = seconds();
    if (!since || (flags && flags(target) & (0x8 | 0x40))) own = 0, since = now; // hidden, minimized
    opened = own >= 10 && now - since > 0.5;
    if (!opened) own++;

    MenuFacts facts = {.shown = generating ? (int)hf_shown() : 1, .generated = !HAS_VULKAN ? 0 : generatorState > 0 ? hf_max_generated() : -1,
                       .status = wants_vulkan() ? hf_status() : "", .world = worldName, .hidden = menu_hides()};
    measure(&facts, now);
    if (generating && litFrame == frame && hudlessFrame != frame) hf_hudless();
    // The view of the recorded terrain covers the game: nothing to generate pictures between.
    int compares = menu_compares() && setting[SET_TERRAIN] && litFrame == frame;
    if (compares) hz_compare(0, frame, scene, width, height, nearRadius, setting[SET_DISTANCE]);
    if (width > 0 && height > 0) {
        MenuPicture picture = menu_draw(width, height, &facts, now);
        show(&picture);
    }
    int shown = 0;
    if (wants_vulkan() && opened && !resized && !compares) {
        if (!renderWidth || !setting[SET_FRAMEGEN]) renderWidth = width, renderHeight = height;
        // In a menu of the game there is no scene, and no picture is generated.
        if ((litFrame == frame && setting[SET_FRAMEGEN]) ? generating : generator_ready(renderWidth, renderHeight)) {
            shown = hf_present(sceneCut);
            if (!shown && strstr(hf_status(), "failed")) {
                log_line("framegen: %s", hf_status());
                hf_shutdown();
                generatorState = -1;
                generating = 0;
            }
        }
    } else if (generating) {
        hf_stop();
        generating = 0;
    }
    static double told;
    if (now - told > 5) {
        told = now;
        log_line("%.0f fps, slowest hundredth %.0f, %d shown for each, %s", facts.fps, facts.low, generating ? (int)hf_shown() : 1,
                 wants_vulkan() ? hf_status() : "shown by the game");
    }
    frame++;
    return shown ? true : real(target);
}

EXPORT bool SDL_GL_SetSwapInterval(int interval)
{
    SDL(bool, "SDL_GL_SetSwapInterval", int);
    swapInterval = interval;
    return real(interval);
}

EXPORT Proc SDL_GL_GetProcAddress(const char *name)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, settings_load);
    Proc found = real_proc(name);
    if (!found || strncmp(name, "gl", 2)) return found;
#define HOOK(function)                                                                                             \
    if (!strcmp(name + 2, #function)) {                                                                            \
        r_gl##function = (typeof(r_gl##function))found;                                                                        \
        return (Proc)my_gl##function;                                                                              \
    }
    HOOK(ShaderSource) HOOK(AttachShader) HOOK(LinkProgram) HOOK(DeleteProgram) HOOK(UseProgram) HOOK(UniformMatrix4fv)
    HOOK(ProgramUniformMatrix4fv) HOOK(Uniform1i) HOOK(ProgramUniform1i) HOOK(BindBuffer) HOOK(BindBufferBase)
    HOOK(BindBufferRange) HOOK(BufferData) HOOK(BufferSubData) HOOK(MapBufferRange) HOOK(UnmapBuffer) HOOK(DrawElements)
    HOOK(DrawElementsInstanced) HOOK(DrawArrays) HOOK(DrawArraysInstanced)
#undef HOOK
    return found;
}

// ---- Mouse and keyboard: while the menu is open they are its own

enum { KEYS = 512 };
static bool shownKeys[KEYS]; // what the game sees; it may keep the pointer
static int gameRelative = -1, gameGrab = -1; // what the game last asked for
static void *inputWindow;

static void window_mouse(int relative, int grab)
{
    static bool (*setRelative)(void *, bool), (*setGrab)(void *, bool);
    if (!setRelative) {
        setRelative = (bool (*)(void *, bool))sdl("SDL_SetWindowRelativeMouseMode");
        setGrab = (bool (*)(void *, bool))sdl("SDL_SetWindowMouseGrab");
    }
    if (!inputWindow) inputWindow = window;
    if (!inputWindow) return;
    if (setGrab && gameGrab >= 0) setGrab(inputWindow, grab);
    if (setRelative && gameRelative >= 0) setRelative(inputWindow, relative);
}

static void refresh_keys(void)
{
    SDL(const bool *, "SDL_GetKeyboardState", int *);
    int count = 0;
    const bool *keys = real ? real(&count) : NULL;
    if (!keys) return;
    memcpy(shownKeys, keys, (size_t)(count < KEYS ? count : KEYS));
    menu_keys((unsigned char *)shownKeys, KEYS);
}

// Gives the mouse to the menu, or back to the game.
static void settle_input(void)
{
    static int had;
    int captures = menu_captures();
    if (captures != had) {
        had = captures;
        window_mouse(captures ? 0 : gameRelative, captures ? 0 : gameGrab);
    }
    refresh_keys();
}

EXPORT bool SDL_PollEvent(void *event)
{
    SDL(bool, "SDL_PollEvent", void *);
    if (!event) return real(event);
    bool got;
    while ((got = real(event)) && menu_event(event)) settle_input();
    settle_input();
    return got;
}

EXPORT void SDL_PumpEvents(void)
{
    SDL(void, "SDL_PumpEvents", void);
    real();
    refresh_keys();
}

EXPORT const bool *SDL_GetKeyboardState(int *count)
{
    refresh_keys();
    if (count) *count = KEYS;
    return shownKeys;
}

EXPORT uint32_t SDL_GetMouseState(float *x, float *y)
{
    SDL(uint32_t, "SDL_GetMouseState", float *, float *);
    static float lastX, lastY;
    float nowX = 0, nowY = 0;
    uint32_t buttons = real(&nowX, &nowY);
    int captures = menu_captures();
    if (!captures) lastX = nowX, lastY = nowY;
    if (x) *x = lastX;
    if (y) *y = lastY;
    return captures ? 0 : buttons;
}

EXPORT bool SDL_SetWindowRelativeMouseMode(void *target, bool on)
{
    SDL(bool, "SDL_SetWindowRelativeMouseMode", void *, bool);
    inputWindow = target;
    gameRelative = on;
    return menu_captures() ? true : real(target, on);
}

EXPORT bool SDL_SetWindowMouseGrab(void *target, bool on)
{
    SDL(bool, "SDL_SetWindowMouseGrab", void *, bool);
    inputWindow = target;
    gameGrab = on;
    return menu_captures() ? true : real(target, on);
}

EXPORT void SDL_WarpMouseInWindow(void *target, float x, float y)
{
    SDL(void, "SDL_WarpMouseInWindow", void *, float, float);
    if (!menu_captures()) real(target, x, y);
}
