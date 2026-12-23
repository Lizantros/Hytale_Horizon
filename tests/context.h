// A 4.1 context without a window.
#pragma once
#include <GL/glcorearb.h>
#ifdef __APPLE__
#include <OpenGL/CGLTypes.h>
#include <dlfcn.h>
#else
#include <EGL/egl.h>
#endif
#include "../src/horizons/horizons.h"

static HzProc proc(const char *name)
{
#ifdef __APPLE__
    static void *library;
    if (!library) library = dlopen("/System/Library/Frameworks/OpenGL.framework/OpenGL", RTLD_NOW);
    return (HzProc)dlsym(library, name);
#else
    return eglGetProcAddress(name);
#endif
}
static int context(void)
{
#ifdef __APPLE__
    CGLError (*choose)(const CGLPixelFormatAttribute *, CGLPixelFormatObj *, GLint *) = (void *)proc("CGLChoosePixelFormat");
    CGLError (*create)(CGLPixelFormatObj, CGLContextObj, CGLContextObj *) = (void *)proc("CGLCreateContext");
    CGLError (*use)(CGLContextObj) = (void *)proc("CGLSetCurrentContext");
    const CGLPixelFormatAttribute wanted[] = {99 /* kCGLPFAOpenGLProfile */, 0x4100 /* 4.1 core */, 0};
    CGLPixelFormatObj format = NULL;
    CGLContextObj made = NULL;
    GLint count = 0;
    return !choose(wanted, &format, &count) && format && !create(format, NULL, &made) && !use(made);
#else
    EGLDisplay display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!eglInitialize(display, NULL, NULL) || !eglBindAPI(EGL_OPENGL_API))
        return 0;
    EGLint wanted[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE};
    EGLConfig config;
    EGLint count;
    if (!eglChooseConfig(display, wanted, &config, 1, &count) || !count)
        return 0;
    EGLint args[] = {EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE};
    EGLContext made = eglCreateContext(display, config, EGL_NO_CONTEXT, args);
    return made && eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, made);
#endif
}
