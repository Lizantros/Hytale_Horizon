// See framegen/overlay.h. A child window over the game's. It has a thread of its own, which answers
// its messages whichever thread the game draws from. A disabled child leaves the mouse to its parent.
#define VK_USE_PLATFORM_WIN32_KHR
#include <stdint.h>
#include "framegen/log.h"
#include "framegen/overlay.h"

#define CLASS L"HytaleHorizonPictures"
static HWND game, child;
static HANDLE thread, opened;
static void *gameWindow; // of SDL
static uint64_t (*window_flags)(void *);

static LRESULT CALLBACK answer(HWND window, UINT message, WPARAM a, LPARAM b)
{
    switch (message) {
    case WM_NCHITTEST: return HTTRANSPARENT;
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_ERASEBKGND: return 1;
    case WM_CLOSE: DestroyWindow(window); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0; // also when the game closes its own window
    }
    return DefWindowProcW(window, message, a, b);
}

static HINSTANCE this_library(void)
{
    HMODULE module = NULL;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void *)answer, &module);
    return module;
}

static DWORD WINAPI keep_window(void *unused)
{
    (void)unused;
    const WNDCLASSEXW class = {.cbSize = sizeof class, .lpfnWndProc = answer, .hInstance = this_library(), .lpszClassName = CLASS};
    RegisterClassExW(&class);
    child = CreateWindowExW(WS_EX_NOPARENTNOTIFY | WS_EX_NOACTIVATE, CLASS, L"", WS_CHILD | WS_DISABLED | WS_CLIPSIBLINGS,
                            0, 0, 64, 64, game, NULL, class.hInstance, NULL);
    SetEvent(opened);
    MSG message;
    while (child && GetMessageW(&message, NULL, 0, 0) > 0) DispatchMessageW(&message);
    UnregisterClassW(CLASS, class.hInstance);
    return 0;
}

// The other thread may send a message to a window of this one meanwhile.
static void wait_for(HANDLE what)
{
    MSG message;
    while (MsgWaitForMultipleObjects(1, &what, FALSE, INFINITE, QS_SENDMESSAGE) == WAIT_OBJECT_0 + 1)
        PeekMessageW(&message, NULL, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
}

const char *overlay_open(void *window)
{
    HMODULE sdl = GetModuleHandleW(L"SDL3_horizon.dll"); // the game's own
    if (!sdl) return "SDL3 is not loaded";
    uint32_t (*properties)(void *) = (uint32_t (*)(void *))(void *)GetProcAddress(sdl, "SDL_GetWindowProperties");
    void *(*pointer)(uint32_t, const char *, void *) =
        (void *(*)(uint32_t, const char *, void *))(void *)GetProcAddress(sdl, "SDL_GetPointerProperty");
    window_flags = (uint64_t (*)(void *))(void *)GetProcAddress(sdl, "SDL_GetWindowFlags");
    if (!properties || !pointer) return "SDL3 window properties unavailable";
    game = pointer(properties(window), "SDL.window.win32.hwnd", NULL);
    if (!game) return "The game has no window";
    gameWindow = window;
    opened = CreateEventW(NULL, TRUE, FALSE, NULL);
    thread = opened ? CreateThread(NULL, 0, keep_window, NULL, 0, NULL) : NULL;
    if (thread) wait_for(opened);
    if (child) return NULL;
    overlay_close();
    return "The window for generated pictures cannot be made";
}

void overlay_close(void)
{
    if (thread) {
        if (child) PostMessageW(child, WM_CLOSE, 0, 0);
        wait_for(thread);
        CloseHandle(thread);
    }
    if (opened) CloseHandle(opened);
    thread = opened = NULL;
    game = child = NULL;
}

const char *overlay_extension(void) { return VK_KHR_WIN32_SURFACE_EXTENSION_NAME; }

VkResult overlay_surface(VkInstance instance, PFN_vkGetInstanceProcAddr get, VkSurfaceKHR *surface)
{
    PFN_vkCreateWin32SurfaceKHR create = (PFN_vkCreateWin32SurfaceKHR)get(instance, "vkCreateWin32SurfaceKHR");
    const VkWin32SurfaceCreateInfoKHR info = {.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR,
                                              .hinstance = this_library(), .hwnd = child};
    return create ? create(instance, &info, NULL, surface) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

void overlay_resize(int width, int height)
{
    if (child) SetWindowPos(child, HWND_TOP, 0, 0, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void overlay_hide(void)
{
    if (child) ShowWindow(child, SW_HIDE);
}

int overlay_window_hidden(void) { return window_flags && (window_flags(gameWindow) & (0x8 | 0x40)); }
