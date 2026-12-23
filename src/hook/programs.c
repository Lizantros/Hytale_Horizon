// See programs.h.
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include "core/files.h"
#include "core/settings.h"
#include "hook/driver.h"
#include "hook/programs.h"
#include "hook/shaders.h"
#include "horizons/voxels.h"

typedef struct {
    int kind, mesh, patched;
    char *original; // of a patched one
} Shader;
enum { IDS = 1 << 14 };
static Program *programs[IDS];
static Shader *shaders[IDS];
static pthread_mutex_t programLock = PTHREAD_MUTEX_INITIALIZER; // shaders may be built on another thread
static Program *current; // of the render thread
static GLuint currentId;
static int cascades; // see shader_cascades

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
    int parts = shader_cascades(source);
    if (parts && parts != cascades) log_line("shadows of the game: %d cascades", cascades = parts);
    static char *extra;
    if (!extra && !(extra = read_file("horizons/game.glsl", NULL))) log_line(PROBLEM "missing files/horizons/game.glsl");
    char *patched = setting[SET_SHADERS] && shader->kind && type != GL_GEOMETRY_SHADER ? shader_patch(source, shader->kind, extra) : NULL;
    if (!patched && type == GL_FRAGMENT_SHADER && (setting[SET_SEAMS] == 2 || (setting[SET_SEAMS] == 1 && driver_forces_filtering()))) {
        patched = shader_seams(source);
        static int told;
        if (patched && !told++) log_line("block textures are read without the driver's anisotropic filtering");
    }
    if (patched) {
        const char *text = patched;
        GLint ok = 0;
        do {
            r_glShaderSource(id, 1, &text, NULL);
            r_glCompileShader(id);
            r_glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
        } while (!ok && shader_simplify(patched));
        if (ok) {
            shader->patched = 1;
            shader->original = source;
            source = NULL;
        } else {
            char why[512] = "";
            r_glGetShaderInfoLog(id, sizeof why - 1, NULL, why);
            log_line(PROBLEM "shader %d is left as it is: %s", shader->kind, why);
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
    Program found = {.mesh = -1, .block = -1, .lightBlock = -1};
    int patched = 0;
    for (int i = 0; i < count; i++) {
        Shader *shader = attached[i] < IDS ? shaders[attached[i]] : NULL;
        if (shader) patched |= shader->patched;
        if (!shader || !shader->kind) continue;
        if (!found.kind || shader->kind != SHADER_TERRAIN) found.kind = shader->kind;
        if (shader->mesh >= 0) found.mesh = shader->mesh;
    }
    GLint ok = 0;
    if (found.kind || patched) r_glGetProgramiv(id, GL_LINK_STATUS, &ok);
    if (!ok && patched) {
        char why[512] = "";
        r_glGetProgramInfoLog(id, sizeof why - 1, NULL, why);
        log_line(PROBLEM "program %u does not link with the changes, using the game's shaders: %s", id, why);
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
            if (lights != GL_INVALID_INDEX) found.lightBlock = (int)lights;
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
