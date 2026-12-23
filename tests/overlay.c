// On Windows: the window for generated pictures covers the game's, leaves it the mouse, and goes away
// again. Then the library itself, which must refuse a computer without an NVIDIA card and not crash.
// Runs in the folder of the game, with the mod installed.
#include <stdarg.h>
#include "framegen/framegen.h"
#include "framegen/overlay.h"

#define CHECK(ok) do { if (!(ok)) { printf("FAIL: %s, line %d\n", #ok, __LINE__); return 1; } } while (0)

HfLog fg_logger;
static void (*(*gl)(const char *))(void);
static void (*get_proc(const char *name))(void) { return gl(name); }
static void say(const char *format, ...)
{
    va_list list;
    va_start(list, format);
    vprintf(format, list);
    va_end(list);
    printf("\n");
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    HMODULE sdl = LoadLibraryA("SDL3_horizon.dll");
    CHECK(sdl);
#define SDL(type, name, ...) type (*name)(__VA_ARGS__) = (type (*)(__VA_ARGS__))(void *)GetProcAddress(sdl, "SDL_" #name); CHECK(name)
    SDL(int, Init, uint32_t);
    SDL(void *, CreateWindow, const char *, int, int, uint64_t);
    SDL(void *, GL_CreateContext, void *);
    SDL(uint32_t, GetWindowProperties, void *);
    SDL(void *, GetPointerProperty, uint32_t, const char *, void *);
    SDL(void, PumpEvents, void);
    gl = (void (*(*)(const char *))(void))(void *)GetProcAddress(sdl, "SDL_GL_GetProcAddress");
    CHECK(gl && (Init(0x20) & 0xff));
    void *window = CreateWindow("Overlay", 640, 480, 0x2);
    CHECK(window && GL_CreateContext(window));
    HWND game = GetPointerProperty(GetWindowProperties(window), "SDL.window.win32.hwnd", NULL);
    for (int i = 0; i < 2; i++) {
        const char *wrong = overlay_open(window);
        if (wrong) say("%s", wrong);
        CHECK(!wrong);
        HWND over = GetWindow(game, GW_CHILD);
        CHECK(over && !IsWindowVisible(over));
        overlay_resize(640, 480);
        PumpEvents();
        RECT size;
        CHECK(GetClientRect(over, &size) && size.right == 640 && size.bottom == 480 && IsWindowVisible(over));
        POINT middle = {320, 240};
        CHECK(ChildWindowFromPointEx(game, middle, CWP_SKIPDISABLED) == game);
        ClientToScreen(game, &middle);
        CHECK(WindowFromPoint(middle) != over);
        CHECK(GetFocus() != over && !overlay_window_hidden());
        overlay_hide();
        CHECK(!IsWindowVisible(over));
        overlay_close();
        CHECK(!GetWindow(game, GW_CHILD));
    }
    HMODULE library = LoadLibraryExA(".horizon\\framegen\\horizon-framegen.dll", NULL, 0);
    CHECK(library);
    HfPart get = (HfPart)(void *)GetProcAddress(library, "horizon_framegen");
    CHECK(get && get()->version == HF_VERSION);
    for (int i = 0; i < 2; i++) {
        CHECK(!get()->init(say, get_proc, ".horizon/framegen", window));
        say("refused: %s", get()->status());
        get()->shutdown();
    }
    CHECK(!GetWindow(game, GW_CHILD));
    printf("PASS: overlay\n");
    return 0;
}
