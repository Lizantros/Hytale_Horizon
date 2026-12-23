// The game's own SDL3 library, which this one stands in front of.
#pragma once

typedef void (*Proc)(void);

// Where the installer has put it, beside the mod.
#if defined(_WIN32)
#define ORIGINAL_SDL "SDL3_horizon.dll"
#elif defined(__APPLE__)
#define ORIGINAL_SDL "@loader_path/libSDL3.horizon-original.dylib"
#else
#define ORIGINAL_SDL "libSDL3.horizon-original.so"
#endif

#ifdef _WIN32
#define EXPORT // src/windows/exports.def
#else
#define EXPORT __attribute__((visibility("default")))
#endif

void *sdl_function(const char *name); // NULL when it has none
// Declares `real`, the function that the one of that name here replaces.
#define SDL(type, name, ...)                                                                                       \
    static type (*real)(__VA_ARGS__);                                                                              \
    if (!real) real = (type (*)(__VA_ARGS__))sdl_function(name)
