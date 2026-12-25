// See programs.h.
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include "core/log.h"
#include "core/settings.h"
#include "hook/driver.h"
#include "hook/packs.h"
#include "hook/programs.h"
#include "hook/shaders.h"
#include "horizons/voxels.h"

typedef struct {
    int kind, mesh, patched;
    char *original; // of a patched one
    char *usual;    // of one with a shader pack: the same without it
} Shader;
enum { IDS = 1 << 14 };
static Program *programs[IDS];
static Shader *shaders[IDS];
static pthread_mutex_t programLock = PTHREAD_MUTEX_INITIALIZER; // shaders may be built on another thread
static Program *current; // of the render thread
static GLuint currentId;
static int cascades; // see shader_cascades

static int compiles(GLuint id, char *text, const char *otherwise)
{
    GLint ok = 0;
    do {
        const char *source = text;
        r_glShaderSource(id, 1, &source, NULL);
        r_glCompileShader(id);
        r_glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
    } while (!ok && shader_simplify(text));
    if (ok) return 1;
    char why[512] = "";
    r_glGetShaderInfoLog(id, sizeof why - 1, NULL, why);
    log_line(PROBLEM "%s: %s", otherwise, why);
    return 0;
}

// Gives a shader what it needs of distant terrain. 0 when it is to stay as it is.
static int prepare(GLuint id, Shader *shader, const char *source, GLint type)
{
    if (type != GL_VERTEX_SHADER && type != GL_FRAGMENT_SHADER) return 0;
    char *text = NULL, *usual = NULL;
    int asks = setting[SET_SHADERS] ? shader_asks(source) : 0;
    if (asks) {
        if (shader->kind == SHADER_OTHER) shader->kind = SHADER_GUEST;
        if (asks > HORIZON_INTERFACE) log_line(PROBLEM "a shader asks for version %d of the interface, there is only %d", asks, HORIZON_INTERFACE);
        else text = shader_guest(source, type == GL_VERTEX_SHADER, packs_interface());
        if (text && !compiles(id, text, "a shader of another mod does not compile with distant terrain")) {
            free(text);
            text = NULL;
        }
    } else {
        // Another mod may have changed the lighting before, and use the interface there.
        const char *lines = shader->kind == SHADER_LIGHTING ? packs_interface() : packs_usual();
        if (setting[SET_SHADERS] && shader->kind) usual = shader_patch(source, shader->kind, lines);
        if (usual && shader->kind == SHADER_LIGHTING && packs_land()) text = shader_patch(source, shader->kind, packs_land());
        if (!usual && type == GL_FRAGMENT_SHADER && (setting[SET_SEAMS] == 2 || (setting[SET_SEAMS] == 1 && driver_forces_filtering()))) {
            usual = shader_seams(source);
            static int told;
            if (usual && !told++) log_line("block textures are read without the driver's anisotropic filtering");
        }
        if (text && !compiles(id, text, "the shader pack does not compile and is left out")) {
            free(text);
            text = NULL;
        }
        if (!text && usual && compiles(id, usual, "a shader of the game is left as it is")) {
            text = usual;
            usual = NULL;
        }
    }
    int patched = text != NULL;
    if (patched) shader->usual = usual;
    else free(usual);
    free(text);
    return patched;
}

// After a program did not link: takes the shader pack out of its shaders, or when there is none, all
// that was added. 0 when they already are as the game wrote them.
static int step_back(const GLuint *attached, int count)
{
    int packed = 0, changed = 0;
    for (int i = 0; i < count; i++) packed |= attached[i] < IDS && shaders[attached[i]] && shaders[attached[i]]->usual;
    for (int i = 0; i < count; i++) {
        Shader *shader = attached[i] < IDS ? shaders[attached[i]] : NULL;
        if (!shader || !shader->patched || (packed && !shader->usual)) continue;
        const char *text = packed ? shader->usual : shader->original;
        r_glShaderSource(attached[i], 1, &text, NULL);
        r_glCompileShader(attached[i]);
        free(shader->usual);
        shader->usual = NULL;
        shader->patched = packed;
        changed = 1;
    }
    return changed ? 1 + packed : 0;
}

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
    free(shader->usual);
    *shader = (Shader){.kind = shader_kind(source, type == GL_VERTEX_SHADER), .mesh = -1};
    if (shader->kind == SHADER_TERRAIN) shader->mesh = shader_mesh(source);
    int parts = shader_cascades(source);
    if (parts && parts != cascades) log_line("shadows of the game: %d cascades", cascades = parts);
    if (prepare(id, shader, source, type)) {
        shader->patched = 1;
        shader->original = source;
        source = NULL;
    } else r_glShaderSource(id, count, strings, lengths);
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

// Whether the lights are listed as numbers of those in a block.
static int lists_numbers(GLuint program)
{
    GLint count = 0;
    r_glGetProgramiv(program, GL_ACTIVE_UNIFORMS, &count);
    for (GLint i = 0; i < count; i++) {
        char name[64];
        GLint size;
        GLenum type;
        r_glGetActiveUniform(program, (GLuint)i, sizeof name, NULL, &size, &type, name);
        if (!strcmp(name, "uLightIndicesOrDataBufferTexture")) return type == GL_INT_SAMPLER_BUFFER;
    }
    return 0;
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
    Program found = {.mesh = -1, .block = -1, .lightBlock = -1};
    int patched = 0;
    for (int i = 0; i < count; i++) {
        Shader *shader = attached[i] < IDS ? shaders[attached[i]] : NULL;
        if (shader) patched |= shader->patched;
        if (!shader || !shader->kind) continue;
        if (!found.kind || (shader->kind != SHADER_TERRAIN && shader->kind != SHADER_GUEST && (shader->kind != SHADER_LIGHTS || found.kind != SHADER_TERRAIN))) found.kind = shader->kind;
        if (shader->mesh >= 0) found.mesh = shader->mesh;
    }
    GLint ok = 0;
    if (found.kind || patched) r_glGetProgramiv(id, GL_LINK_STATUS, &ok);
    while (!ok && patched) {
        char why[512] = "";
        r_glGetProgramInfoLog(id, sizeof why - 1, NULL, why);
        int step = step_back(attached, count);
        if (!step) break;
        log_line(PROBLEM "program %u does not link with %s: %s", id, step == 2 ? "the shader pack, which is left out" : "the changes, using the original shaders", why);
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
            found.diving = r_glGetUniformLocation(id, "uHookHorizonDiving");
            found.looks = r_glGetUniformLocation(id, "uHookHorizonLooks");
            found.shade = r_glGetUniformLocation(id, "uHookHorizonShade");
            found.shadeAt = r_glGetUniformLocation(id, "uHookHorizonShadeAt");
            found.cascades = r_glGetUniformLocation(id, "uHookHorizonCascades");
            found.fog = r_glGetUniformLocation(id, "uHookHorizonFog");
            found.fogAt = r_glGetUniformLocation(id, "uHookHorizonFogAt");
            found.tint = found.mesh == HV_MESH_FLUIDS ? r_glGetUniformLocation(id, "uWaterTintColor") : -1;
            found.lights = found.kind == SHADER_LIGHTS ? r_glGetUniformLocation(id, "uLightIndicesOrDataBufferTexture") : -1;
            GLuint block = r_glGetUniformBlockIndex(id, "uboSceneDataBlock"), lights = r_glGetUniformBlockIndex(id, "uboPointLightBlock");
            if (block != GL_INVALID_INDEX) found.block = (int)block;
            // The block is declared even where the lights themselves are in the texture.
            if (lights != GL_INVALID_INDEX && found.lights >= 0 && lists_numbers(id)) found.lightBlock = (int)lights;
            static int told;
            if (found.lights >= 0 && !told++) log_line("lights of objects: the game has a pass for them, listed in %s", found.lightBlock >= 0 ? "a block" : "a texture");
            // Never the unit of another kind of texture, not even while there is no terrain.
            if (found.horizon >= 0) r_glProgramUniform1i(id, found.horizon, HORIZON_UNIT);
            if (found.shade >= 0) r_glProgramUniform1i(id, found.shade, SHADE_UNIT);
            if (found.fog >= 0) r_glProgramUniform1i(id, found.fog, FOG_UNIT);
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
    if (at == p->lights) p->lightUnit = value;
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

Program *programs_current(void) { return current; }
int programs_cascades(void) { return cascades; }
GLuint programs_current_id(void) { return currentId; }

Proc programs_hook(const char *name, Proc found)
{
    GL_HOOK(ShaderSource) GL_HOOK(AttachShader) GL_HOOK(LinkProgram) GL_HOOK(DeleteProgram) GL_HOOK(UseProgram)
    GL_HOOK(UniformMatrix4fv) GL_HOOK(ProgramUniformMatrix4fv) GL_HOOK(Uniform1i) GL_HOOK(ProgramUniform1i)
    return NULL;
}
