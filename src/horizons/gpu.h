// OpenGL for distant terrain. The functions come from the game's current context, never from a second
// device or a linked GL implementation.
#pragma once
#include <GL/glcorearb.h>
#include "horizons/horizons.h"

#define HZ_FUNCTIONS(X) \
    X(DepthRange, PFNGLDEPTHRANGEPROC) X(PixelStorei, PFNGLPIXELSTOREIPROC) \
    X(GetAttribLocation, PFNGLGETATTRIBLOCATIONPROC) \
    X(GetVertexAttribPointerv, PFNGLGETVERTEXATTRIBPOINTERVPROC) \
    X(GetVertexAttribiv, PFNGLGETVERTEXATTRIBIVPROC) X(GetTextureSubImage, PFNGLGETTEXTURESUBIMAGEPROC) \
    X(DeleteBuffers, PFNGLDELETEBUFFERSPROC) X(AttachShader, PFNGLATTACHSHADERPROC) \
    X(BindBuffer, PFNGLBINDBUFFERPROC) X(BindBufferBase, PFNGLBINDBUFFERBASEPROC) \
    X(BindBufferRange, PFNGLBINDBUFFERRANGEPROC) X(BindFramebuffer, PFNGLBINDFRAMEBUFFERPROC) \
    X(BindVertexArray, PFNGLBINDVERTEXARRAYPROC) X(BindSampler, PFNGLBINDSAMPLERPROC) \
    X(BindTextureUnit, PFNGLBINDTEXTUREUNITPROC) X(BlitNamedFramebuffer, PFNGLBLITNAMEDFRAMEBUFFERPROC) \
    X(CheckNamedFramebufferStatus, PFNGLCHECKNAMEDFRAMEBUFFERSTATUSPROC) \
    X(ClearBufferfv, PFNGLCLEARBUFFERFVPROC) X(ClearNamedBufferData, PFNGLCLEARNAMEDBUFFERDATAPROC) \
    X(ClientWaitSync, PFNGLCLIENTWAITSYNCPROC) X(ColorMaski, PFNGLCOLORMASKIPROC) \
    X(CompileShader, PFNGLCOMPILESHADERPROC) X(CopyNamedBufferSubData, PFNGLCOPYNAMEDBUFFERSUBDATAPROC) \
    X(CreateBuffers, PFNGLCREATEBUFFERSPROC) X(CreateFramebuffers, PFNGLCREATEFRAMEBUFFERSPROC) \
    X(CreateProgram, PFNGLCREATEPROGRAMPROC) X(CreateShader, PFNGLCREATESHADERPROC) \
    X(CreateTextures, PFNGLCREATETEXTURESPROC) X(CreateVertexArrays, PFNGLCREATEVERTEXARRAYSPROC) \
    X(DeleteProgram, PFNGLDELETEPROGRAMPROC) X(DeleteShader, PFNGLDELETESHADERPROC) \
    X(DeleteSync, PFNGLDELETESYNCPROC) X(DeleteTextures, PFNGLDELETETEXTURESPROC) \
    X(DepthFunc, PFNGLDEPTHFUNCPROC) X(DepthMask, PFNGLDEPTHMASKPROC) X(Disable, PFNGLDISABLEPROC) \
    X(Disablei, PFNGLDISABLEIPROC) X(DrawArrays, PFNGLDRAWARRAYSPROC) X(Enable, PFNGLENABLEPROC) \
    X(EnableVertexArrayAttrib, PFNGLENABLEVERTEXARRAYATTRIBPROC) X(Enablei, PFNGLENABLEIPROC) \
    X(GenQueries, PFNGLGENQUERIESPROC) X(QueryCounter, PFNGLQUERYCOUNTERPROC) X(GetQueryiv, PFNGLGETQUERYIVPROC) \
    X(GetQueryObjectiv, PFNGLGETQUERYOBJECTIVPROC) X(GetQueryObjectui64v, PFNGLGETQUERYOBJECTUI64VPROC) \
    X(FenceSync, PFNGLFENCESYNCPROC) X(GetBooleani_v, PFNGLGETBOOLEANI_VPROC) \
    X(GetBooleanv, PFNGLGETBOOLEANVPROC) X(GetInteger64i_v, PFNGLGETINTEGER64I_VPROC) \
    X(GetIntegeri_v, PFNGLGETINTEGERI_VPROC) X(GetIntegerv, PFNGLGETINTEGERVPROC) \
    X(GetNamedBufferParameteriv, PFNGLGETNAMEDBUFFERPARAMETERIVPROC) \
    X(GetProgramInfoLog, PFNGLGETPROGRAMINFOLOGPROC) X(GetProgramiv, PFNGLGETPROGRAMIVPROC) \
    X(GetShaderInfoLog, PFNGLGETSHADERINFOLOGPROC) X(GetShaderiv, PFNGLGETSHADERIVPROC) \
    X(GetTextureLevelParameteriv, PFNGLGETTEXTURELEVELPARAMETERIVPROC) \
    X(GetUniformLocation, PFNGLGETUNIFORMLOCATIONPROC) X(IsEnabled, PFNGLISENABLEDPROC) \
    X(IsEnabledi, PFNGLISENABLEDIPROC) X(LinkProgram, PFNGLLINKPROGRAMPROC) \
    X(MapNamedBufferRange, PFNGLMAPNAMEDBUFFERRANGEPROC) X(MemoryBarrier, PFNGLMEMORYBARRIERPROC) \
    X(MultiDrawElementsIndirect, PFNGLMULTIDRAWELEMENTSINDIRECTPROC) X(BeginQuery, PFNGLBEGINQUERYPROC) \
    X(EndQuery, PFNGLENDQUERYPROC) X(BeginConditionalRender, PFNGLBEGINCONDITIONALRENDERPROC) \
    X(EndConditionalRender, PFNGLENDCONDITIONALRENDERPROC) X(VertexArrayElementBuffer, PFNGLVERTEXARRAYELEMENTBUFFERPROC) \
    X(NamedBufferStorage, PFNGLNAMEDBUFFERSTORAGEPROC) X(NamedBufferSubData, PFNGLNAMEDBUFFERSUBDATAPROC) \
    X(NamedFramebufferTexture, PFNGLNAMEDFRAMEBUFFERTEXTUREPROC) X(ShaderSource, PFNGLSHADERSOURCEPROC) \
    X(TextureBuffer, PFNGLTEXTUREBUFFERPROC) X(TextureStorage2D, PFNGLTEXTURESTORAGE2DPROC) X(Uniform1i, PFNGLUNIFORM1IPROC) \
    X(Uniform1f, PFNGLUNIFORM1FPROC) X(Uniform1fv, PFNGLUNIFORM1FVPROC) X(Uniform2i, PFNGLUNIFORM2IPROC) \
    X(Uniform2f, PFNGLUNIFORM2FPROC) X(Uniform4i, PFNGLUNIFORM4IPROC) X(Uniform3f, PFNGLUNIFORM3FPROC) \
    X(UniformMatrix4fv, PFNGLUNIFORMMATRIX4FVPROC) X(UseProgram, PFNGLUSEPROGRAMPROC) \
    X(VertexArrayAttribBinding, PFNGLVERTEXARRAYATTRIBBINDINGPROC) \
    X(VertexArrayAttribIFormat, PFNGLVERTEXARRAYATTRIBIFORMATPROC) \
    X(VertexArrayBindingDivisor, PFNGLVERTEXARRAYBINDINGDIVISORPROC) \
    X(VertexArrayVertexBuffer, PFNGLVERTEXARRAYVERTEXBUFFERPROC) X(Viewport, PFNGLVIEWPORTPROC)
#define DECLARE(name, type) type name;
extern struct HzGl {
    HZ_FUNCTIONS(DECLARE)
} gl;
#undef DECLARE

int gpu_load(HzProc (*get)(const char *)); // 0: not all of it is there
int gpu_supported(HzProc (*get)(const char *)); // checks version and extensions
GLuint gpu_shader(GLenum type, const char *file);
GLuint gpu_program(const char *vertex, const char *fragment); // 0 on failure
void *gpu_read_buffer(GLuint *buffer, GLsizeiptr size); // makes one that stays mapped for reading

// The game's GL state that drawing the terrain changes.
typedef struct {
    GLint prev, vao, framebuffer, indirect, ssbo, indexed[2], func;
    GLint64 starts[2], sizes[2];
    GLboolean depthMask, mask[4], blend, scissor, cull, depth;
} State;
void gpu_save(State *g);
void gpu_restore(const State *g);
