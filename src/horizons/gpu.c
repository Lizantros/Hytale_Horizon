// See gpu.h.
#include <stdlib.h>
#include <string.h>
#include "core/log.h"
#include "horizons/terrain.h"

struct HzGl gl;

int gpu_load(HzProc (*get)(const char *))
{
#define LOAD(name, type)                                                                                           \
    if (!(gl.name = (type)get("gl" #name)))                                                                        \
        return 0;
    HZ_FUNCTIONS(LOAD)
#undef LOAD
    return 1;
}

int gpu_supported(HzProc (*get)(const char *))
{
    GLint major = 0, minor = 0;
    gl.GetIntegerv(GL_MAJOR_VERSION, &major);
    gl.GetIntegerv(GL_MINOR_VERSION, &minor);
    // Hytale requests 4.1 even when the driver exposes modern features.
    hz.oldGLSL = major * 10 + minor < 42;
    if (major * 10 + minor < 45 && !hz.plain) {
        PFNGLGETSTRINGIPROC ext = (PFNGLGETSTRINGIPROC)get("glGetStringi");
        const char *required[] = {"GL_ARB_direct_state_access",
                                  "GL_ARB_buffer_storage",
                                  "GL_ARB_shader_storage_buffer_object",
                                  "GL_ARB_multi_draw_indirect",
                                  "GL_ARB_get_texture_sub_image",
                                  "GL_ARB_explicit_uniform_location",
                                  "GL_ARB_shading_language_420pack",
                                  "GL_ARB_base_instance",
                                  "GL_ARB_vertex_attrib_binding"};
        GLint count = 0;
        gl.GetIntegerv(GL_NUM_EXTENSIONS, &count);
        for (unsigned i = 0; i < sizeof required / sizeof required[0]; i++) {
            int found = 0;
            for (int k = 0; ext && k < count; k++) {
                const char *name = (const char *)ext(GL_EXTENSIONS, k);
                if (name && !strcmp(required[i], name)) {
                    found = 1;
                    break;
                }
            }
            if (!found) {
                hz.log(PROBLEM "horizons: missing %s", required[i]);
                return 0;
            }
        }
    }
    GLint storage = 0;
    gl.GetIntegerv(GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS, &storage);
    if (storage < 2) {
        hz.log(PROBLEM "horizons: this driver has no storage buffers in vertex shaders");
        return 0;
    }
    return 1;
}

GLuint gpu_shader(GLenum type, const char *file)
{
    char *text = hz.read(file, NULL);
    if (!text) {
        hz.log(PROBLEM "horizons: missing %s", file);
        return 0;
    }
    // Standalone validators require 420 for compute. On the client's 4.1
    // context the ARB extensions provide the same instructions.
    if (hz.oldGLSL && !strncmp(text, "#version 420 core", 17))
        text[10] = '1';
    GLuint s = gl.CreateShader(type);
    const char *source = text;
    gl.ShaderSource(s, 1, &source, NULL);
    gl.CompileShader(s);
    free(text);
    GLint ok;
    gl.GetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char error[1024] = {0};
        gl.GetShaderInfoLog(s, sizeof error, NULL, error);
        hz.log(PROBLEM "horizons: %s: %s", file, error);
        gl.DeleteShader(s);
        return 0;
    }
    return s;
}

GLuint gpu_program(const char *vertex, const char *fragment)
{
    GLuint a = gpu_shader(GL_VERTEX_SHADER, vertex), b = a ? gpu_shader(GL_FRAGMENT_SHADER, fragment) : 0;
    if (!b) {
        gl.DeleteShader(a);
        return 0;
    }
    GLuint p = gl.CreateProgram();
    gl.AttachShader(p, a);
    gl.AttachShader(p, b);
    gl.DeleteShader(a);
    gl.DeleteShader(b);
    gl.LinkProgram(p);
    GLint ok;
    gl.GetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char error[1024] = {0};
        gl.GetProgramInfoLog(p, sizeof error, NULL, error);
        hz.log(PROBLEM "horizons: link %s: %s", vertex, error);
        gl.DeleteProgram(p);
        return 0;
    }
    return p;
}

void *gpu_read_buffer(GLuint *buffer, GLsizeiptr size)
{
    const GLbitfield flags = GL_MAP_READ_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
    gl.CreateBuffers(1, buffer);
    gl.NamedBufferStorage(*buffer, size, NULL, flags | GL_CLIENT_STORAGE_BIT);
    return gl.MapNamedBufferRange(*buffer, 0, size, flags);
}

void gpu_save(State *g)
{
    gl.GetIntegerv(GL_CURRENT_PROGRAM, &g->prev);
    gl.GetIntegerv(GL_VERTEX_ARRAY_BINDING, &g->vao);
    gl.GetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &g->framebuffer);
    gl.GetIntegerv(GL_DRAW_INDIRECT_BUFFER_BINDING, &g->indirect);
    gl.GetIntegerv(GL_SHADER_STORAGE_BUFFER_BINDING, &g->ssbo);
    gl.GetIntegerv(GL_DEPTH_FUNC, &g->func);
    gl.GetBooleanv(GL_DEPTH_WRITEMASK, &g->depthMask);
    gl.GetBooleani_v(GL_COLOR_WRITEMASK, 0, g->mask);
    g->blend = gl.IsEnabledi(GL_BLEND, 0);
    g->scissor = gl.IsEnabledi(GL_SCISSOR_TEST, 0);
    g->cull = gl.IsEnabled(GL_CULL_FACE);
    g->depth = gl.IsEnabled(GL_DEPTH_TEST);
    for (int i = 0; i < 2; i++) {
        gl.GetIntegeri_v(GL_SHADER_STORAGE_BUFFER_BINDING, i + 1, &g->indexed[i]);
        gl.GetInteger64i_v(GL_SHADER_STORAGE_BUFFER_START, i + 1, &g->starts[i]);
        gl.GetInteger64i_v(GL_SHADER_STORAGE_BUFFER_SIZE, i + 1, &g->sizes[i]);
    }
}

void gpu_restore(const State *g)
{
    gl.BindBuffer(GL_DRAW_INDIRECT_BUFFER, g->indirect);
    gl.BindVertexArray(g->vao);
    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, g->framebuffer);
    gl.UseProgram(g->prev);
    gl.ColorMaski(0, g->mask[0], g->mask[1], g->mask[2], g->mask[3]);
    gl.DepthMask(g->depthMask);
    gl.DepthFunc(g->func);
    if (g->depth) // on for the terrain, off for the map
        gl.Enable(GL_DEPTH_TEST);
    else
        gl.Disable(GL_DEPTH_TEST);
    if (g->cull)
        gl.Enable(GL_CULL_FACE);
    if (g->blend)
        gl.Enablei(GL_BLEND, 0);
    if (g->scissor)
        gl.Enablei(GL_SCISSOR_TEST, 0);
    for (int i = 0; i < 2; i++) {
        if (g->indexed[i] && g->sizes[i] > 0)
            gl.BindBufferRange(GL_SHADER_STORAGE_BUFFER, i + 1, g->indexed[i], g->starts[i], g->sizes[i]);
        else
            gl.BindBufferBase(GL_SHADER_STORAGE_BUFFER, i + 1, g->indexed[i]);
    }
    gl.BindBuffer(GL_SHADER_STORAGE_BUFFER, g->ssbo);
}
