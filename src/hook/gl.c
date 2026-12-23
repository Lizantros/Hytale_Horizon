// See gl.h.
#include "core/files.h"
#include "gl/gl41.h"
#include "hook/gl.h"

#define DEFINE(name, type) type r_gl##name;
GL_USED(DEFINE)
#undef DEFINE

Proc gl_function(const char *name)
{
    SDL(Proc, "SDL_GL_GetProcAddress", const char *);
    return real ? real(name) : NULL;
}

int gl_ready(void)
{
    static int state;
    if (state) return state > 0;
    state = 1;
#define LOAD(name, type)                                                                                           \
    if (!(r_gl##name = (type)gl_function("gl" #name))) { log_line(PROBLEM "OpenGL has no gl" #name); state = -1; }
    GL_USED(LOAD)
#undef LOAD
    if (state > 0 && gl41_needed(gl_function)) r_glGetIntegeri_v = (PFNGLGETINTEGERI_VPROC)gl41_proc("glGetIntegeri_v");
    return state > 0;
}
