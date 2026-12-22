// What the parts of the hook share. See hook.c.
#pragma once
#include <stddef.h>

typedef void (*Proc)(void);

// The game's own SDL3, which the installer has put beside the mod.
#if defined(_WIN32)
#define ORIGINAL_SDL "SDL3_horizon.dll"
#elif defined(__APPLE__)
#define ORIGINAL_SDL "@loader_path/libSDL3.horizon-original.dylib"
#else
#define ORIGINAL_SDL "libSDL3.horizon-original.so"
#endif
#ifdef __linux__
enum { HAS_VULKAN = 1 }; // framegen.c: frame generation and Reflex
#else
enum { HAS_VULKAN = 0 };
#endif

// ---- settings.c
enum { SET_TERRAIN, SET_DISTANCE, SET_DETAIL, SET_FRAMEGEN, SET_REFLEX, SET_COUNTER, SET_KEY, SET_LANGUAGE, SETTINGS };
typedef struct {
    const char *name;
    int standard, count, value[6];
} Setting;
extern const Setting settingInfo[SETTINGS];
extern int setting[SETTINGS]; // whole ints, read from any thread
void settings_load(void);
void settings_save(void);
const char *mod_directory(void);                 // Client/.horizon
char *read_file(const char *name, size_t *size); // of .horizon/files; the caller frees it
void log_line(const char *format, ...) __attribute__((format(printf, 1, 2)));

// ---- shaders.c
enum { SHADER_OTHER, SHADER_TERRAIN, SHADER_LIGHTING, SHADER_SKY, SHADER_CLOUDS, SHADER_QUAD, SHADER_INTERFACE, SHADER_FLUID };
int shader_kind(const char *source, int vertex);
int shader_mesh(const char *source);                 // HV_MESH_* of a terrain vertex shader, or -1
char *shader_patch(const char *source, int kind, const char *extra); // NULL when nothing fits

// ---- menu.c
typedef struct {
    float fps, low, ms; // of the game
    int shown;          // pictures on the screen for each frame of the game
    int generated;      // the most that can be generated, -1 before it is known
    const char *status, *world;
    int hidden; // distant terrain, with F9
} MenuFacts;
int menu_event(const void *event);      // 1: not for the game
int menu_captures(void);                // the menu has the mouse and the keyboard
int menu_compares(void);                // Ctrl+F9: show what is recorded
int menu_hides(void);                   // F9: show the game as it is without the mod, which goes on recording
void menu_keys(unsigned char *keys, int count); // hides from the game what the menu used
void menu_window(float width, float height);    // the size the pointer is given in
// Draws into its own picture when needed. Returns what to show, premultiplied BGRA, or NULL.
typedef struct {
    const unsigned char *pixels; // NULL: nothing to show
    int x, y, width, height, stride, changed;
    float alpha, shift;
} MenuPicture;
MenuPicture menu_draw(int width, int height, const MenuFacts *facts, double now);
