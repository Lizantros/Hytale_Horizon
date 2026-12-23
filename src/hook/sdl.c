// See sdl.h.
#include <dlfcn.h>
#include <stddef.h>
#include "core/files.h"
#include "hook/sdl.h"

void *sdl_function(const char *name)
{
    static void *library;
    if (!library) library = dlopen(ORIGINAL_SDL, RTLD_NOW | RTLD_NOLOAD);
    void *found = library ? dlsym(library, name) : NULL;
    if (!found) log_line(PROBLEM "SDL3 has no %s", name);
    return found;
}
