// Mouse and keyboard: while the menu is open they are its own, and the game sees neither.
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "core/log.h"
#include "core/settings.h"
#include "hook/input.h"
#include "hook/sdl.h"
#include "menu/menu.h"

enum { KEYS = 512 };
static bool shownKeys[KEYS]; // what the game sees; it may keep the pointer
static int gameRelative = -1, gameGrab = -1; // what the game last asked for
static void *inputWindow;

int input_free(void) { return __atomic_load_n(&gameRelative, __ATOMIC_RELAXED) != 1; }

static void window_mouse(int relative, int grab)
{
    static bool (*setRelative)(void *, bool), (*setGrab)(void *, bool);
    if (!setRelative) {
        setRelative = (bool (*)(void *, bool))sdl_function("SDL_SetWindowRelativeMouseMode");
        setGrab = (bool (*)(void *, bool))sdl_function("SDL_SetWindowMouseGrab");
    }
    if (!inputWindow) return;
    if (setGrab && gameGrab >= 0) setGrab(inputWindow, grab);
    if (setRelative && gameRelative >= 0) setRelative(inputWindow, relative);
}

static void refresh_keys(void)
{
    SDL(const bool *, "SDL_GetKeyboardState", int *);
    int count = 0;
    const bool *keys = real ? real(&count) : NULL;
    if (!keys) return;
    memcpy(shownKeys, keys, (size_t)(count < KEYS ? count : KEYS));
    menu_keys((unsigned char *)shownKeys, KEYS);
}

// Gives the mouse to the menu, or back to the game.
static void settle_input(void)
{
    static int had;
    int captures = menu_captures();
    if (captures != had) {
        had = captures;
        window_mouse(captures ? 0 : gameRelative, captures ? 0 : gameGrab);
    }
    refresh_keys();
}

// On the thread of the events, the only one from which the clipboard may be used.
static void copy_log(void)
{
    static bool (*set)(const char *);
    if (!set) set = (bool (*)(const char *))sdl_function("SDL_SetClipboardText");
    char *text = log_copy();
    int well = text && set && set(text);
    free(text);
    if (!well) log_line(PROBLEM "the log cannot be copied");
    menu_did(ACT_COPY, well);
}

EXPORT bool SDL_PollEvent(void *event)
{
    SDL(bool, "SDL_PollEvent", void *);
    if (!event) return real(event);
    bool got;
    while ((got = real(event)) && setting[SET_HOOK] && setting[SET_OVERLAY] && menu_event(event)) settle_input();
    settle_input();
    if (menu_copies()) copy_log();
    return got;
}

EXPORT void SDL_PumpEvents(void)
{
    SDL(void, "SDL_PumpEvents", void);
    real();
    refresh_keys();
}

EXPORT const bool *SDL_GetKeyboardState(int *count)
{
    refresh_keys();
    if (count) *count = KEYS;
    return shownKeys;
}

EXPORT uint32_t SDL_GetMouseState(float *x, float *y)
{
    SDL(uint32_t, "SDL_GetMouseState", float *, float *);
    static float lastX, lastY;
    float nowX = 0, nowY = 0;
    uint32_t buttons = real(&nowX, &nowY);
    int captures = menu_captures();
    if (!captures) lastX = nowX, lastY = nowY;
    if (x) *x = lastX;
    if (y) *y = lastY;
    return captures ? 0 : buttons;
}

EXPORT bool SDL_SetWindowRelativeMouseMode(void *target, bool on)
{
    SDL(bool, "SDL_SetWindowRelativeMouseMode", void *, bool);
    inputWindow = target;
    __atomic_store_n(&gameRelative, on, __ATOMIC_RELAXED);
    return menu_captures() ? true : real(target, on);
}

EXPORT bool SDL_SetWindowMouseGrab(void *target, bool on)
{
    SDL(bool, "SDL_SetWindowMouseGrab", void *, bool);
    inputWindow = target;
    gameGrab = on;
    return menu_captures() ? true : real(target, on);
}

EXPORT void SDL_WarpMouseInWindow(void *target, float x, float y)
{
    SDL(void, "SDL_WarpMouseInWindow", void *, float, float);
    if (!menu_captures()) real(target, x, y);
}
