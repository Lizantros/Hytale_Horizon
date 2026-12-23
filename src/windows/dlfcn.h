#pragma once
#include "port.h"
typedef struct { const char *dli_fname; } Dl_info;
enum { RTLD_LAZY = 1, RTLD_NOW = 2, RTLD_NOLOAD = 4, RTLD_LOCAL = 0 };
void *port_dlopen(const char *name, int flags); // a name alone is looked for beside the mod
void *port_dlsym(void *library, const char *name);
static inline const char *dlerror(void) { return "cannot load the library"; }
static inline int port_dlclose(void *library) { return !FreeLibrary((HMODULE)library); }
int port_dladdr(const void *address, Dl_info *info);
#define dlopen port_dlopen
#define dlsym port_dlsym
#define dlclose port_dlclose
#define dladdr port_dladdr
