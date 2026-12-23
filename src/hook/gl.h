// OpenGL for the hook: the driver's functions as r_gl..., and a way to put others in their place.
#pragma once
#include <GL/glcorearb.h>
#include <string.h>
#include "hook/sdl.h"

#define GL_USED(X)                                                                                                 \
    X(ActiveTexture, PFNGLACTIVETEXTUREPROC) X(BindBuffer, PFNGLBINDBUFFERPROC)                                    \
    X(BindBufferBase, PFNGLBINDBUFFERBASEPROC) X(BindBufferRange, PFNGLBINDBUFFERRANGEPROC)                        \
    X(BindFramebuffer, PFNGLBINDFRAMEBUFFERPROC) X(BindSampler, PFNGLBINDSAMPLERPROC)                              \
    X(BindTexture, PFNGLBINDTEXTUREPROC) X(BindVertexArray, PFNGLBINDVERTEXARRAYPROC)                              \
    X(BufferData, PFNGLBUFFERDATAPROC) X(BufferSubData, PFNGLBUFFERSUBDATAPROC)   \
    X(AttachShader, PFNGLATTACHSHADERPROC) X(CompileShader, PFNGLCOMPILESHADERPROC)                                \
    X(CreateProgram, PFNGLCREATEPROGRAMPROC) X(CreateShader, PFNGLCREATESHADERPROC)                                \
    X(DeleteShader, PFNGLDELETESHADERPROC) X(DeleteProgram, PFNGLDELETEPROGRAMPROC) X(Disable, PFNGLDISABLEPROC)   \
    X(DrawArrays, PFNGLDRAWARRAYSPROC) X(DrawArraysInstanced, PFNGLDRAWARRAYSINSTANCEDPROC)                        \
    X(DrawElements, PFNGLDRAWELEMENTSPROC) X(DrawElementsInstanced, PFNGLDRAWELEMENTSINSTANCEDPROC)                \
    X(Enable, PFNGLENABLEPROC) X(GenTextures, PFNGLGENTEXTURESPROC) X(GenVertexArrays, PFNGLGENVERTEXARRAYSPROC)   \
    X(GetActiveUniform, PFNGLGETACTIVEUNIFORMPROC) X(GetActiveUniformBlockiv, PFNGLGETACTIVEUNIFORMBLOCKIVPROC) X(GetAttachedShaders, PFNGLGETATTACHEDSHADERSPROC) \
    X(GetBooleanv, PFNGLGETBOOLEANVPROC) X(GetBufferSubData, PFNGLGETBUFFERSUBDATAPROC)                            \
    X(GetIntegeri_v, PFNGLGETINTEGERI_VPROC) X(GetIntegerv, PFNGLGETINTEGERVPROC)                                  \
    X(GetProgramiv, PFNGLGETPROGRAMIVPROC) X(GetShaderInfoLog, PFNGLGETSHADERINFOLOGPROC)                          \
    X(GetProgramInfoLog, PFNGLGETPROGRAMINFOLOGPROC)                                                               \
    X(GetShaderiv, PFNGLGETSHADERIVPROC) X(GetUniformBlockIndex, PFNGLGETUNIFORMBLOCKINDEXPROC)                    \
    X(GetUniformLocation, PFNGLGETUNIFORMLOCATIONPROC) X(GetUniformfv, PFNGLGETUNIFORMFVPROC)                       \
    X(GetString, PFNGLGETSTRINGPROC) X(IsEnabled, PFNGLISENABLEDPROC)                                               \
    X(LinkProgram, PFNGLLINKPROGRAMPROC) X(MapBufferRange, PFNGLMAPBUFFERRANGEPROC)                                \
    X(PixelStorei, PFNGLPIXELSTOREIPROC) X(ProgramUniform2f, PFNGLPROGRAMUNIFORM2FPROC)                            \
    X(ProgramUniform1i, PFNGLPROGRAMUNIFORM1IPROC) \
    X(ProgramUniform1f, PFNGLPROGRAMUNIFORM1FPROC) X(ProgramUniform2f, PFNGLPROGRAMUNIFORM2FPROC)                  \
    X(ProgramUniform4f, PFNGLPROGRAMUNIFORM4FPROC)                                                                 \
    X(ProgramUniformMatrix4fv, PFNGLPROGRAMUNIFORMMATRIX4FVPROC) X(ShaderSource, PFNGLSHADERSOURCEPROC)            \
    X(TexImage2D, PFNGLTEXIMAGE2DPROC) X(TexParameteri, PFNGLTEXPARAMETERIPROC) X(Uniform1i, PFNGLUNIFORM1IPROC)   \
    X(UniformMatrix4fv, PFNGLUNIFORMMATRIX4FVPROC) X(UnmapBuffer, PFNGLUNMAPBUFFERPROC)                            \
    X(BlendEquationSeparatei, PFNGLBLENDEQUATIONSEPARATEIPROC) X(BlendFuncSeparatei, PFNGLBLENDFUNCSEPARATEIPROC)  \
    X(ColorMaski, PFNGLCOLORMASKIPROC) X(Disablei, PFNGLDISABLEIPROC) X(Enablei, PFNGLENABLEIPROC)                 \
    X(IsEnabledi, PFNGLISENABLEDIPROC)                                                                             \
    X(UseProgram, PFNGLUSEPROGRAMPROC) X(Viewport, PFNGLVIEWPORTPROC)
#define DECLARE(name, type) extern type r_gl##name;
GL_USED(DECLARE)
#undef DECLARE

Proc gl_function(const char *name); // of the driver
int gl_ready(void);                 // loads all of r_gl...; 0 when one is missing

// For the ..._hook functions of the modules, which get the name of a function of the game's and the
// driver's address of it: returns my_gl... for that name.
#define GL_HOOK(function)                                                                                          \
    if (!strcmp(name, "gl" #function)) {                                                                           \
        r_gl##function = (typeof(r_gl##function))found;                                                            \
        return (Proc)my_gl##function;                                                                              \
    }
