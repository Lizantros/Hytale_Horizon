// See gl41.h. Objects are bound for a moment instead of named, storage buffers are read as buffer
// textures, and shaders are rewritten to match: only the few forms that files/horizons uses.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gl/gl41.h"

enum { BUFFER_UNIT = 33, SLOTS = 4, LOCATIONS = 9, DECLARED = 12, SHADERS = 16, PROGRAMS = 8, MAPPED = 16, VIEWS = 16 };

#define REAL(X)                                                                                                    \
    X(ActiveTexture, PFNGLACTIVETEXTUREPROC) X(AttachShader, PFNGLATTACHSHADERPROC) X(BindBuffer, PFNGLBINDBUFFERPROC) \
    X(BindBufferBase, PFNGLBINDBUFFERBASEPROC) X(BindBufferRange, PFNGLBINDBUFFERRANGEPROC)                        \
    X(BindFramebuffer, PFNGLBINDFRAMEBUFFERPROC) X(BindTexture, PFNGLBINDTEXTUREPROC)                              \
    X(BindVertexArray, PFNGLBINDVERTEXARRAYPROC) X(BlitFramebuffer, PFNGLBLITFRAMEBUFFERPROC)                      \
    X(BufferData, PFNGLBUFFERDATAPROC) X(BufferSubData, PFNGLBUFFERSUBDATAPROC)                                    \
    X(CheckFramebufferStatus, PFNGLCHECKFRAMEBUFFERSTATUSPROC) X(CopyBufferSubData, PFNGLCOPYBUFFERSUBDATAPROC)    \
    X(DeleteBuffers, PFNGLDELETEBUFFERSPROC) X(DeleteTextures, PFNGLDELETETEXTURESPROC)                            \
    X(DrawArrays, PFNGLDRAWARRAYSPROC) X(DrawElementsBaseVertex, PFNGLDRAWELEMENTSBASEVERTEXPROC)                  \
    X(FramebufferTexture2D, PFNGLFRAMEBUFFERTEXTURE2DPROC) X(FramebufferTextureLayer, PFNGLFRAMEBUFFERTEXTURELAYERPROC) \
    X(GenBuffers, PFNGLGENBUFFERSPROC) X(GenFramebuffers, PFNGLGENFRAMEBUFFERSPROC) X(GenTextures, PFNGLGENTEXTURESPROC) \
    X(GenVertexArrays, PFNGLGENVERTEXARRAYSPROC) X(GetBufferParameteriv, PFNGLGETBUFFERPARAMETERIVPROC)            \
    X(GetBufferSubData, PFNGLGETBUFFERSUBDATAPROC) X(GetError, PFNGLGETERRORPROC)                                  \
    X(GetIntegeri_v, PFNGLGETINTEGERI_VPROC) X(GetIntegerv, PFNGLGETINTEGERVPROC)                                  \
    X(GetTexImage, PFNGLGETTEXIMAGEPROC) X(GetTexLevelParameteriv, PFNGLGETTEXLEVELPARAMETERIVPROC)                \
    X(GetUniformLocation, PFNGLGETUNIFORMLOCATIONPROC) X(LinkProgram, PFNGLLINKPROGRAMPROC)                        \
    X(ProgramUniform1i, PFNGLPROGRAMUNIFORM1IPROC) X(ReadPixels, PFNGLREADPIXELSPROC)                              \
    X(ShaderSource, PFNGLSHADERSOURCEPROC) X(TexBuffer, PFNGLTEXBUFFERPROC) X(TexImage2D, PFNGLTEXIMAGE2DPROC)     \
    X(TexParameteri, PFNGLTEXPARAMETERIPROC) X(Uniform1f, PFNGLUNIFORM1FPROC) X(Uniform1fv, PFNGLUNIFORM1FVPROC) X(Uniform1i, PFNGLUNIFORM1IPROC) \
    X(Uniform2f, PFNGLUNIFORM2FPROC)     \
    X(Uniform2i, PFNGLUNIFORM2IPROC) X(Uniform3f, PFNGLUNIFORM3FPROC) X(Uniform4i, PFNGLUNIFORM4IPROC)             \
    X(Uniform4iv, PFNGLUNIFORM4IVPROC) X(UniformMatrix4fv, PFNGLUNIFORMMATRIX4FVPROC) X(UseProgram, PFNGLUSEPROGRAMPROC)
#define DECLARE(name, type) static type r_gl##name;
REAL(DECLARE)
#undef DECLARE

typedef struct {
    char name[32];
    int location, unit, wide; // where glUniform finds it, or -1; the texture unit, or -1; two numbers in each cell
} Declared;
typedef struct { GLuint id; int count; Declared uniform[DECLARED]; } Shader;
typedef struct { GLuint id; int count; Declared uniform[DECLARED]; GLint at[LOCATIONS], node; } Program;
static struct {
    int state; // 0 not asked, 1 not needed, 2 needed
    GlProc (*get)(const char *);
    Shader shader[SHADERS];
    Program program[PROGRAMS], *used;
    int shaders, programs;
    GLuint slot[SLOTS]; // buffers where the shaders expect storage buffers
    struct { GLuint buffer, texture; GLenum format; } view[VIEWS];
    struct { GLuint buffer; void *data; } mapped[MAPPED];
    struct { GLuint texture; GLenum target; } kind[8];
    int kinds;
    GLuint readFbo;
} gl;

static GLint integer(GLenum what)
{
    GLint value = 0;
    r_glGetIntegerv(what, &value);
    return value;
}

// ---- Buffers

static void data(GLuint buffer, GLsizeiptr size, const void *from, GLenum use)
{
    GLint before = integer(GL_COPY_WRITE_BUFFER);
    r_glBindBuffer(GL_COPY_WRITE_BUFFER, buffer);
    r_glBufferData(GL_COPY_WRITE_BUFFER, size, from, use);
    r_glBindBuffer(GL_COPY_WRITE_BUFFER, (GLuint)before);
}
static void APIENTRY e_glCreateBuffers(GLsizei count, GLuint *names)
{
    r_glGenBuffers(count, names);
    for (int i = 0; i < count; i++) data(names[i], 0, NULL, GL_STATIC_DRAW);
}
static void APIENTRY e_glNamedBufferStorage(GLuint buffer, GLsizeiptr size, const void *from, GLbitfield flags)
{
    data(buffer, size, from, flags & GL_MAP_READ_BIT ? GL_STREAM_READ : GL_DYNAMIC_DRAW);
}
static void APIENTRY e_glNamedBufferSubData(GLuint buffer, GLintptr offset, GLsizeiptr size, const void *from)
{
    if (size <= 0) return;
    GLint before = integer(GL_COPY_WRITE_BUFFER);
    r_glBindBuffer(GL_COPY_WRITE_BUFFER, buffer);
    r_glBufferSubData(GL_COPY_WRITE_BUFFER, offset, size, from);
    r_glBindBuffer(GL_COPY_WRITE_BUFFER, (GLuint)before);
}
// Only for whole numbers of 32 bits.
static void APIENTRY e_glClearNamedBufferData(GLuint buffer, GLenum cell, GLenum format, GLenum type, const void *value)
{
    (void)cell; (void)format; (void)type;
    GLint size = 0, before = integer(GL_COPY_WRITE_BUFFER);
    r_glBindBuffer(GL_COPY_WRITE_BUFFER, buffer);
    r_glGetBufferParameteriv(GL_COPY_WRITE_BUFFER, GL_BUFFER_SIZE, &size);
    uint32_t *all = size > 0 ? malloc((size_t)size) : NULL;
    for (int i = 0; all && i < size / 4; i++) all[i] = *(const uint32_t *)value;
    if (all) r_glBufferSubData(GL_COPY_WRITE_BUFFER, 0, size, all);
    free(all);
    r_glBindBuffer(GL_COPY_WRITE_BUFFER, (GLuint)before);
}
static void APIENTRY e_glGetNamedBufferParameteriv(GLuint buffer, GLenum what, GLint *value)
{
    *value = 0;
    if (!buffer) return;
    GLint before = integer(GL_COPY_READ_BUFFER);
    r_glBindBuffer(GL_COPY_READ_BUFFER, buffer);
    r_glGetBufferParameteriv(GL_COPY_READ_BUFFER, what, value);
    r_glBindBuffer(GL_COPY_READ_BUFFER, (GLuint)before);
}
static void APIENTRY e_glCopyNamedBufferSubData(GLuint from, GLuint to, GLintptr readAt, GLintptr writeAt, GLsizeiptr size)
{
    GLint source = integer(GL_COPY_READ_BUFFER), target = integer(GL_COPY_WRITE_BUFFER);
    r_glBindBuffer(GL_COPY_READ_BUFFER, from);
    r_glBindBuffer(GL_COPY_WRITE_BUFFER, to);
    r_glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, readAt, writeAt, size);
    r_glBindBuffer(GL_COPY_READ_BUFFER, (GLuint)source);
    r_glBindBuffer(GL_COPY_WRITE_BUFFER, (GLuint)target);
}
static void *APIENTRY e_glMapNamedBufferRange(GLuint buffer, GLintptr offset, GLsizeiptr size, GLbitfield access)
{
    (void)access;
    for (int i = 0; !offset && i < MAPPED; i++)
        if (!gl.mapped[i].buffer) {
            if ((gl.mapped[i].data = malloc((size_t)size))) gl.mapped[i].buffer = buffer;
            return gl.mapped[i].data;
        }
    return NULL;
}
void gl41_fetch(GLuint buffer, GLsizeiptr size)
{
    if (gl.state != 2 || size <= 0) return;
    for (int i = 0; i < MAPPED; i++) {
        if (!buffer || gl.mapped[i].buffer != buffer) continue;
        GLint before = integer(GL_COPY_READ_BUFFER);
        r_glBindBuffer(GL_COPY_READ_BUFFER, buffer);
        r_glGetBufferSubData(GL_COPY_READ_BUFFER, 0, size, gl.mapped[i].data);
        r_glBindBuffer(GL_COPY_READ_BUFFER, (GLuint)before);
        return;
    }
}
static void APIENTRY e_glDeleteBuffers(GLsizei count, const GLuint *names)
{
    for (int n = 0; n < count; n++) {
        if (!names[n]) continue;
        for (int i = 0; i < MAPPED; i++)
            if (gl.mapped[i].buffer == names[n]) {
                free(gl.mapped[i].data);
                gl.mapped[i].buffer = 0;
            }
        for (int i = 0; i < VIEWS; i++)
            if (gl.view[i].texture && gl.view[i].buffer == names[n]) {
                r_glDeleteTextures(1, &gl.view[i].texture);
                gl.view[i].texture = 0;
            }
    }
    r_glDeleteBuffers(count, names);
}

// ---- Bindings that this OpenGL does not have, or cannot tell for a unit

static int unknown(GLenum target) { return target == GL_SHADER_STORAGE_BUFFER || target == GL_DRAW_INDIRECT_BUFFER; }
static void APIENTRY e_glBindBuffer(GLenum target, GLuint buffer) { if (!unknown(target)) r_glBindBuffer(target, buffer); }
static void APIENTRY e_glBindBufferBase(GLenum target, GLuint index, GLuint buffer)
{
    if (!unknown(target)) r_glBindBufferBase(target, index, buffer);
    else if (index < SLOTS) gl.slot[index] = buffer;
}
static void APIENTRY e_glBindBufferRange(GLenum target, GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size)
{
    if (!unknown(target)) r_glBindBufferRange(target, index, buffer, offset, size);
}
static void APIENTRY e_glGetIntegerv(GLenum what, GLint *value)
{
    if (what == GL_SHADER_STORAGE_BUFFER_BINDING || what == GL_DRAW_INDIRECT_BUFFER_BINDING) *value = 0;
    else if (what == GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS) *value = SLOTS;
    else r_glGetIntegerv(what, value);
}
static void remember(GLuint texture, GLenum target)
{
    for (int i = 0; i < 8; i++)
        if (gl.kind[i].texture == texture) { gl.kind[i].target = target; return; }
    int at = gl.kinds++ % 8;
    gl.kind[at].texture = texture;
    gl.kind[at].target = target;
}
static void APIENTRY e_glGetIntegeri_v(GLenum what, GLuint index, GLint *value)
{
    if (what == GL_SHADER_STORAGE_BUFFER_BINDING) *value = 0;
    else if (what == GL_TEXTURE_BINDING_2D || what == GL_TEXTURE_BINDING_2D_ARRAY || what == GL_SAMPLER_BINDING) {
        GLint unit = integer(GL_ACTIVE_TEXTURE);
        r_glActiveTexture(GL_TEXTURE0 + index);
        r_glGetIntegerv(what, value);
        r_glActiveTexture((GLenum)unit);
        if (*value && what != GL_SAMPLER_BINDING) remember((GLuint)*value, what == GL_TEXTURE_BINDING_2D ? GL_TEXTURE_2D : GL_TEXTURE_2D_ARRAY);
    } else r_glGetIntegeri_v(what, index, value);
}
static void APIENTRY e_glGetInteger64i_v(GLenum what, GLuint index, GLint64 *value) { (void)what; (void)index; *value = 0; }
static void APIENTRY e_glBindTextureUnit(GLuint index, GLuint texture)
{
    GLint unit = integer(GL_ACTIVE_TEXTURE);
    r_glActiveTexture(GL_TEXTURE0 + index);
    r_glBindTexture(GL_TEXTURE_2D, texture);
    r_glActiveTexture((GLenum)unit);
}

// ---- Textures and framebuffers

static GLenum binding(GLenum target)
{
    return target == GL_TEXTURE_2D ? GL_TEXTURE_BINDING_2D : target == GL_TEXTURE_BUFFER ? GL_TEXTURE_BINDING_BUFFER : GL_TEXTURE_BINDING_2D_ARRAY;
}
static GLenum target_of(GLuint texture)
{
    for (int i = 0; i < 8; i++)
        if (gl.kind[i].texture == texture) return gl.kind[i].target;
    GLint before = integer(GL_TEXTURE_BINDING_2D);
    for (int i = 0; i < 8 && r_glGetError(); i++) {}
    r_glBindTexture(GL_TEXTURE_2D, texture);
    GLenum target = r_glGetError() ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;
    r_glBindTexture(GL_TEXTURE_2D, (GLuint)before);
    remember(texture, target);
    return target;
}
static void APIENTRY e_glCreateTextures(GLenum target, GLsizei count, GLuint *names)
{
    r_glGenTextures(count, names);
    GLint before = integer(binding(target));
    for (int i = 0; i < count; i++) {
        r_glBindTexture(target, names[i]);
        remember(names[i], target);
    }
    r_glBindTexture(target, (GLuint)before);
}
static void APIENTRY e_glTextureBuffer(GLuint texture, GLenum format, GLuint buffer)
{
    GLint before = integer(GL_TEXTURE_BINDING_BUFFER);
    r_glBindTexture(GL_TEXTURE_BUFFER, texture);
    r_glTexBuffer(GL_TEXTURE_BUFFER, format, buffer);
    r_glBindTexture(GL_TEXTURE_BUFFER, (GLuint)before);
}
static void APIENTRY e_glDeleteTextures(GLsizei count, const GLuint *names)
{
    for (int n = 0; n < count; n++)
        for (int i = 0; i < 8; i++)
            if (gl.kind[i].texture == names[n]) gl.kind[i].texture = 0;
    r_glDeleteTextures(count, names);
}
static void APIENTRY e_glTextureStorage2D(GLuint texture, GLsizei levels, GLenum format, GLsizei width, GLsizei height)
{
    (void)levels;
    int depth = format == GL_DEPTH_COMPONENT32F;
    GLint before = integer(GL_TEXTURE_BINDING_2D), unpack = integer(GL_PIXEL_UNPACK_BUFFER_BINDING);
    r_glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    r_glBindTexture(GL_TEXTURE_2D, texture);
    r_glTexImage2D(GL_TEXTURE_2D, 0, (GLint)format, width, height, 0, depth ? GL_DEPTH_COMPONENT : GL_RGBA, GL_FLOAT, NULL);
    r_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    r_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    r_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    r_glBindTexture(GL_TEXTURE_2D, (GLuint)before);
    r_glBindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)unpack);
}
static void APIENTRY e_glGetTextureLevelParameteriv(GLuint texture, GLint level, GLenum what, GLint *value)
{
    GLenum target = target_of(texture);
    GLint before = integer(binding(target));
    r_glBindTexture(target, texture);
    r_glGetTexLevelParameteriv(target, level, what, value);
    r_glBindTexture(target, (GLuint)before);
}
// One whole page of an array, into the bound GL_PIXEL_PACK_BUFFER.
static void APIENTRY e_glGetTextureSubImage(GLuint texture, GLint level, GLint x, GLint y, GLint page, GLsizei width, GLsizei height,
                                            GLsizei pages, GLenum format, GLenum type, GLsizei size, void *offset)
{
    (void)pages;
    GLint before = integer(GL_READ_FRAMEBUFFER_BINDING);
    if (!gl.readFbo) r_glGenFramebuffers(1, &gl.readFbo);
    r_glBindFramebuffer(GL_READ_FRAMEBUFFER, gl.readFbo);
    r_glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, texture, level, page);
    int readable = r_glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (readable) r_glReadPixels(x, y, width, height, format, type, offset);
    r_glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, 0, 0, 0);
    r_glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)before);
    if (readable) return;
    // Compressed: the driver only unpacks all pages at once.
    GLint all = 0, bound = integer(GL_TEXTURE_BINDING_2D_ARRAY), pack = integer(GL_PIXEL_PACK_BUFFER_BINDING);
    GLuint whole;
    e_glGetTextureLevelParameteriv(texture, level, GL_TEXTURE_DEPTH, &all);
    r_glGenBuffers(1, &whole);
    r_glBindBuffer(GL_PIXEL_PACK_BUFFER, whole);
    r_glBufferData(GL_PIXEL_PACK_BUFFER, (GLsizeiptr)size * all, NULL, GL_STREAM_COPY);
    r_glBindTexture(GL_TEXTURE_2D_ARRAY, texture);
    r_glGetTexImage(GL_TEXTURE_2D_ARRAY, level, format, type, NULL);
    r_glBindTexture(GL_TEXTURE_2D_ARRAY, (GLuint)bound);
    r_glBindBuffer(GL_PIXEL_PACK_BUFFER, (GLuint)pack);
    e_glCopyNamedBufferSubData(whole, (GLuint)pack, (GLintptr)size * page, (GLintptr)(size_t)offset, size);
    r_glDeleteBuffers(1, &whole);
}
static void APIENTRY e_glNamedFramebufferTexture(GLuint framebuffer, GLenum attachment, GLuint texture, GLint level)
{
    GLint before = integer(GL_DRAW_FRAMEBUFFER_BINDING);
    r_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
    r_glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, attachment, GL_TEXTURE_2D, texture, level);
    r_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)before);
}
static GLenum APIENTRY e_glCheckNamedFramebufferStatus(GLuint framebuffer, GLenum target)
{
    (void)target;
    GLint before = integer(GL_DRAW_FRAMEBUFFER_BINDING);
    r_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
    GLenum status = r_glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
    r_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)before);
    return status;
}
static void APIENTRY e_glBlitNamedFramebuffer(GLuint from, GLuint to, GLint a, GLint b, GLint c, GLint d, GLint e, GLint f, GLint g,
                                              GLint h, GLbitfield mask, GLenum filter)
{
    GLint source = integer(GL_READ_FRAMEBUFFER_BINDING), target = integer(GL_DRAW_FRAMEBUFFER_BINDING);
    r_glBindFramebuffer(GL_READ_FRAMEBUFFER, from);
    r_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, to);
    r_glBlitFramebuffer(a, b, c, d, e, f, g, h, mask, filter);
    r_glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)source);
    r_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)target);
}

// ---- Vertex arrays: the node comes in a uniform, so its array stays empty
// (an enabled one without a buffer is an error on macOS).
static void APIENTRY e_glEnableVertexArrayAttrib(GLuint a, GLuint b) { (void)a; (void)b; }
static void APIENTRY e_glVertexArrayVertexBuffer(GLuint a, GLuint b, GLuint c, GLintptr d, GLsizei e) { (void)a; (void)b; (void)c; (void)d; (void)e; }
static void APIENTRY e_glVertexArrayAttribIFormat(GLuint a, GLuint b, GLint c, GLenum d, GLuint e) { (void)a; (void)b; (void)c; (void)d; (void)e; }
static void APIENTRY e_glVertexArrayAttribBinding(GLuint a, GLuint b, GLuint c) { (void)a; (void)b; (void)c; }
static void APIENTRY e_glVertexArrayBindingDivisor(GLuint a, GLuint b, GLuint c) { (void)a; (void)b; (void)c; }
static void APIENTRY e_glMultiDrawElementsIndirect(GLenum a, GLenum b, const void *c, GLsizei d, GLsizei e) { (void)a; (void)b; (void)c; (void)d; (void)e; }
static void APIENTRY e_glVertexArrayElementBuffer(GLuint array, GLuint buffer)
{
    GLint before = integer(GL_VERTEX_ARRAY_BINDING);
    r_glBindVertexArray(array);
    r_glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffer);
    r_glBindVertexArray((GLuint)before);
}
static void APIENTRY e_glMemoryBarrier(GLbitfield which) { (void)which; }

// ---- Shaders

static int number_after(const char *text, const char *end, const char *word)
{
    const char *at = strstr(text, word);
    return at && at < end ? atoi(at + strlen(word)) : -1;
}

// The name of what is declared at the end of a line, without its ; or [32]
static void name_of(char *out, size_t size, const char *from, const char *end)
{
    const char *bracket = memchr(from, '[', (size_t)(end - from));
    if (bracket) end = bracket;
    while (end > from && !strchr("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_", end[-1])) end--;
    const char *start = end;
    while (start > from && strchr("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_", start[-1])) start--;
    snprintf(out, size, "%.*s", (int)(end - start), start);
}

// Line by line: declarations change, and cells[i] becomes a read of a buffer texture.
static char *translate(const char *source, Shader *shader)
{
    size_t length = strlen(source);
    char *result = malloc(length * 2 + 4096), *to = result;
    if (!result) return NULL;
    shader->count = 0;
    for (const char *line = source, *end; *line; line = *end ? end + 1 : end) {
        end = strchr(line, '\n');
        if (!end) end = line + strlen(line);
        const char *close = strchr(line, ')'), *semicolon = memchr(line, ';', (size_t)(end - line));
        int layout = !strncmp(line, "layout(", 7) && close && close < end && semicolon && shader->count < DECLARED;
        Declared *u = &shader->uniform[shader->count];
        if (!strncmp(line, "#version 420", 12)) {
            to += sprintf(to, "#version 410 core\n");
            continue;
        }
        if (!strncmp(line, "#extension GL_ARB_", 18)) {
            *to++ = '\n';
            continue;
        }
        if (layout && strstr(line, " buffer ") && strstr(line, " buffer ") < end) {
            *u = (Declared){.location = -1, .unit = BUFFER_UNIT + number_after(line, close, "binding="), .wide = strstr(line, "uvec2 ") && strstr(line, "uvec2 ") < end};
            name_of(u->name, sizeof u->name, line, semicolon);
            to += sprintf(to, "uniform usamplerBuffer %s;\n", u->name);
            shader->count++;
            continue;
        }
        const char *kind = layout ? close + 1 : NULL;
        while (kind && *kind == ' ') kind++;
        int node = kind && !strncmp(kind, "in ivec4 node;", 14);
        if (kind && (!strncmp(kind, "uniform ", 8) || node)) {
            *u = (Declared){.location = node ? -1 : number_after(line, close, "location="), .unit = number_after(line, close, "binding=")};
            name_of(u->name, sizeof u->name, line, semicolon);
            to += sprintf(to, "uniform %.*s\n", (int)(end - (kind + (node ? 3 : 8))), kind + (node ? 3 : 8));
            shader->count++;
            continue;
        }
        int depth = 0, closes[8] = {0}, opened = 0; // brackets, and those that belong to a buffer
        for (const char *at = line; at < end; at++) {
            const Declared *buffer = NULL;
            for (int i = 0; i < shader->count && !buffer; i++) {
                size_t n = strlen(shader->uniform[i].name);
                if (shader->uniform[i].unit >= BUFFER_UNIT && !strncmp(at, shader->uniform[i].name, n) && at[n] == '[' &&
                    (at == line || !strchr("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_", at[-1])))
                    buffer = &shader->uniform[i];
            }
            if (buffer && opened < 8) {
                to += sprintf(to, "texelFetch(%s,int(", buffer->name);
                at += strlen(buffer->name);
                closes[opened++] = buffer->wide ? ++depth : -++depth;
                continue;
            }
            if (*at == '[') depth++;
            if (*at == ']') {
                if (opened && abs(closes[opened - 1]) == depth) {
                    to += sprintf(to, ")).%s", closes[--opened] > 0 ? "xy" : "x");
                    depth--;
                    continue;
                }
                depth--;
            }
            *to++ = *at;
        }
        *to++ = '\n';
    }
    *to = 0;
    return result;
}

static void APIENTRY e_glShaderSource(GLuint id, GLsizei count, const GLchar *const *strings, const GLint *lengths)
{
    Shader *shader = NULL;
    for (int i = 0; i < gl.shaders; i++)
        if (gl.shader[i].id == id) shader = &gl.shader[i];
    if (!shader) shader = &gl.shader[gl.shaders < SHADERS ? gl.shaders++ : SHADERS - 1];
    shader->id = id;
    char *text = count == 1 && !lengths ? translate(strings[0], shader) : NULL;
    const GLchar *one = text;
    if (text) r_glShaderSource(id, 1, &one, NULL);
    else r_glShaderSource(id, count, strings, lengths);
    free(text);
}

static Program *program_of(GLuint id)
{
    for (int i = 0; i < gl.programs; i++)
        if (gl.program[i].id == id) return &gl.program[i];
    return NULL;
}
static void APIENTRY e_glAttachShader(GLuint id, GLuint shader)
{
    r_glAttachShader(id, shader);
    Program *p = program_of(id);
    if (!p && gl.programs < PROGRAMS) {
        p = &gl.program[gl.programs++];
        *p = (Program){.id = id, .node = -1};
        memset(p->at, -1, sizeof p->at);
    }
    for (int i = 0; p && i < gl.shaders; i++)
        for (int k = 0; gl.shader[i].id == shader && k < gl.shader[i].count && p->count < DECLARED; k++)
            p->uniform[p->count++] = gl.shader[i].uniform[k];
    // The name of a deleted shader may come again.
    for (int i = 0; i < gl.shaders; i++)
        if (gl.shader[i].id == shader) gl.shader[i] = gl.shader[--gl.shaders];
}
static void APIENTRY e_glLinkProgram(GLuint id)
{
    r_glLinkProgram(id);
    Program *p = program_of(id);
    for (int i = 0; p && i < p->count; i++) {
        const Declared *u = &p->uniform[i];
        GLint at = r_glGetUniformLocation(id, u->name);
        if (!strcmp(u->name, "node")) p->node = at;
        if (u->location >= 0 && u->location < LOCATIONS) p->at[u->location] = at;
        if (u->unit >= 0 && at >= 0) r_glProgramUniform1i(id, at, u->unit);
    }
}
static void APIENTRY e_glUseProgram(GLuint id)
{
    r_glUseProgram(id);
    gl.used = program_of(id);
}
static GLint place(GLint at) { return gl.used ? at >= 0 && at < LOCATIONS ? gl.used->at[at] : -1 : at; }
static void APIENTRY e_glUniform1i(GLint at, GLint a) { r_glUniform1i(place(at), a); }
static void APIENTRY e_glUniform1f(GLint at, GLfloat a) { r_glUniform1f(place(at), a); }
static void APIENTRY e_glUniform1fv(GLint at, GLsizei count, const GLfloat *v) { r_glUniform1fv(place(at), count, v); }
static void APIENTRY e_glUniform2i(GLint at, GLint a, GLint b) { r_glUniform2i(place(at), a, b); }
static void APIENTRY e_glUniform2f(GLint at, GLfloat a, GLfloat b) { r_glUniform2f(place(at), a, b); }
static void APIENTRY e_glUniform3f(GLint at, GLfloat a, GLfloat b, GLfloat c) { r_glUniform3f(place(at), a, b, c); }
static void APIENTRY e_glUniform4i(GLint at, GLint a, GLint b, GLint c, GLint d) { r_glUniform4i(place(at), a, b, c, d); }
static void APIENTRY e_glUniformMatrix4fv(GLint at, GLsizei count, GLboolean turned, const GLfloat *v) { r_glUniformMatrix4fv(place(at), count, turned, v); }

// Puts the buffers where the program in use reads them.
static void attach_buffers(void)
{
    GLint unit = integer(GL_ACTIVE_TEXTURE);
    for (int i = 0; gl.used && i < gl.used->count; i++) {
        const Declared *u = &gl.used->uniform[i];
        int index = u->unit - BUFFER_UNIT, found = -1, empty = 0;
        if (u->unit < BUFFER_UNIT || index >= SLOTS || !gl.slot[index]) continue;
        GLenum format = u->wide ? GL_RG32UI : GL_R32UI;
        for (int k = 0; k < VIEWS; k++) {
            if (!gl.view[k].texture) empty = k;
            else if (gl.view[k].buffer == gl.slot[index] && gl.view[k].format == format) found = k;
        }
        r_glActiveTexture((GLenum)(GL_TEXTURE0 + u->unit));
        if (found < 0) {
            found = empty;
            gl.view[found].buffer = gl.slot[index];
            gl.view[found].format = format;
            r_glGenTextures(1, &gl.view[found].texture);
            r_glBindTexture(GL_TEXTURE_BUFFER, gl.view[found].texture);
            r_glTexBuffer(GL_TEXTURE_BUFFER, format, gl.slot[index]);
        } else r_glBindTexture(GL_TEXTURE_BUFFER, gl.view[found].texture);
    }
    r_glActiveTexture((GLenum)unit);
}
static void APIENTRY e_glDrawArrays(GLenum mode, GLint first, GLsizei count)
{
    attach_buffers();
    r_glDrawArrays(mode, first, count);
}
void gl41_draw(const GLuint (*command)[5], const GLint (*node)[4], int commands)
{
    attach_buffers();
    GLuint last = ~0u;
    for (int i = 0; gl.used && i < commands; i++) {
        if (command[i][4] != last) r_glUniform4iv(gl.used->node, 1, node[last = command[i][4]]);
        r_glDrawElementsBaseVertex(GL_TRIANGLES, (GLsizei)command[i][0], GL_UNSIGNED_SHORT, NULL, (GLint)command[i][3]);
    }
}

// ---- Choosing

int gl41_needed(GlProc (*get)(const char *))
{
    if (gl.state) return gl.state == 2;
    gl.state = 1;
    gl.get = get;
    PFNGLGETINTEGERVPROC number = (PFNGLGETINTEGERVPROC)get("glGetIntegerv");
    PFNGLGETSTRINGIPROC text = (PFNGLGETSTRINGIPROC)get("glGetStringi");
    if (!number || !text) return 0;
    GLint major = 0, minor = 0, count = 0, found = 0;
    number(GL_MAJOR_VERSION, &major);
    number(GL_MINOR_VERSION, &minor);
    number(GL_NUM_EXTENSIONS, &count);
    // Drivers with these have all the rest too.
    for (int i = 0; i < count; i++) {
        const char *name = (const char *)text(GL_EXTENSIONS, (GLuint)i);
        if (name) found += !strcmp(name, "GL_ARB_direct_state_access") || !strcmp(name, "GL_ARB_shader_storage_buffer_object") ||
                           !strcmp(name, "GL_ARB_buffer_storage");
    }
    if ((major * 10 + minor >= 45 || found == 3) && !getenv("HORIZON_GL41")) return 0;
    if (major * 10 + minor < 41) return 0;
#define LOAD(name, type) if (!(r_gl##name = (type)get("gl" #name))) return 0;
    REAL(LOAD)
#undef LOAD
    gl.state = 2;
    return 1;
}

GlProc gl41_proc(const char *name)
{
#define E(function) {#function, (GlProc)e_##function}
    static const struct { const char *name; GlProc function; } stands[] = {
        E(glCreateBuffers), E(glNamedBufferStorage), E(glNamedBufferSubData), E(glClearNamedBufferData), E(glGetNamedBufferParameteriv), E(glCopyNamedBufferSubData),
        E(glMapNamedBufferRange), E(glDeleteBuffers), E(glBindBuffer), E(glBindBufferBase), E(glBindBufferRange), E(glGetIntegerv),
        E(glGetIntegeri_v), E(glGetInteger64i_v), E(glBindTextureUnit), E(glCreateTextures), E(glDeleteTextures), E(glTextureBuffer), E(glTextureStorage2D),
        E(glGetTextureLevelParameteriv), E(glGetTextureSubImage), E(glNamedFramebufferTexture), E(glCheckNamedFramebufferStatus),
        E(glBlitNamedFramebuffer), E(glEnableVertexArrayAttrib), E(glVertexArrayVertexBuffer), E(glVertexArrayAttribIFormat),
        E(glVertexArrayAttribBinding), E(glVertexArrayBindingDivisor), E(glMultiDrawElementsIndirect), E(glVertexArrayElementBuffer), E(glMemoryBarrier), E(glShaderSource),
        E(glAttachShader), E(glLinkProgram), E(glUseProgram), E(glUniform1f), E(glUniform1fv), E(glUniform1i), E(glUniform2i), E(glUniform2f), E(glUniform3f),
        E(glUniform4i), E(glUniformMatrix4fv), E(glDrawArrays)};
#undef E
    if (gl.state == 2) {
        if (!strcmp(name, "glCreateFramebuffers")) name = "glGenFramebuffers";
        if (!strcmp(name, "glCreateVertexArrays")) name = "glGenVertexArrays";
        for (unsigned i = 0; i < sizeof stands / sizeof *stands; i++)
            if (!strcmp(name, stands[i].name)) return stands[i].function;
    }
    return gl.get(name);
}
