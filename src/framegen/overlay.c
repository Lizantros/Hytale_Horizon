// See overlay.h. A subsurface on Wayland, a child window on X11. Both libraries are only loaded when
// the game uses them, so the few declarations needed are here.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "framegen/log.h"
#include "framegen/overlay.h"

#define VK_KHR_WAYLAND_SURFACE_EXTENSION_NAME "VK_KHR_wayland_surface"
#define VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR ((VkStructureType)1000006000)
typedef struct VkWaylandSurfaceCreateInfoKHR {
    VkStructureType sType;
    const void *pNext;
    VkFlags flags;
    void *display;
    void *surface;
} VkWaylandSurfaceCreateInfoKHR;
typedef VkResult (*PFN_vkCreateWaylandSurfaceKHR)(VkInstance, const VkWaylandSurfaceCreateInfoKHR *, const VkAllocationCallbacks *, VkSurfaceKHR *);

#define VK_KHR_XLIB_SURFACE_EXTENSION_NAME "VK_KHR_xlib_surface"
#define VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR ((VkStructureType)1000004000)
typedef struct VkXlibSurfaceCreateInfoKHR {
    VkStructureType sType;
    const void *pNext;
    VkFlags flags;
    void *dpy;
    unsigned long window;
} VkXlibSurfaceCreateInfoKHR;
typedef VkResult (*PFN_vkCreateXlibSurfaceKHR)(VkInstance, const VkXlibSurfaceCreateInfoKHR *, const VkAllocationCallbacks *, VkSurfaceKHR *);

// Wayland core opcodes (verified against wayland-client-protocol.h)
#define WL_DISPLAY_GET_REGISTRY        1
#define WL_REGISTRY_BIND               0
#define WL_COMPOSITOR_CREATE_SURFACE   0
#define WL_COMPOSITOR_CREATE_REGION    1
#define WL_SURFACE_DESTROY             0
#define WL_SURFACE_ATTACH              1
#define WL_SURFACE_SET_INPUT_REGION    5
#define WL_SURFACE_COMMIT              6
#define WL_SURFACE_SET_BUFFER_SCALE    8
#define WL_REGION_DESTROY              0
#define WL_SUBCOMPOSITOR_GET_SUBSURFACE 1
#define WL_SUBSURFACE_DESTROY          0
#define WL_SUBSURFACE_SET_POSITION     1
#define WL_SUBSURFACE_PLACE_ABOVE      2
#define WL_SUBSURFACE_SET_DESYNC       5
#define WL_MARSHAL_FLAG_DESTROY        (1u << 0)

typedef void *(*PFN_wl_proxy_marshal_flags)(void *proxy, uint32_t opcode, const void *interface, uint32_t version, uint32_t flags, ...);
typedef int (*PFN_wl_proxy_add_listener)(void *proxy, void (**impl)(void), void *data);
typedef void (*PFN_wl_proxy_destroy)(void *proxy);
typedef uint32_t (*PFN_wl_proxy_get_version)(void *proxy);
typedef void (*PFN_wl_proxy_set_queue)(void *proxy, void *queue);
typedef void *(*PFN_wl_display_create_queue)(void *display);
typedef void (*PFN_wl_event_queue_destroy)(void *queue);
typedef int (*PFN_wl_display_roundtrip_queue)(void *display, void *queue);
typedef int (*PFN_wl_display_flush)(void *display);

typedef struct {
    void (*global)(void *data, void *registry, uint32_t name, const char *interface, uint32_t version);
    void (*global_remove)(void *data, void *registry, uint32_t name);
} WlRegistryListener;

// Wayland subsurface state
static void *fg_wlLib;
static void *fg_wlDisplay, *fg_wlParentSurface, *fg_wlCompositor, *fg_wlSubcompositor;
static void *fg_wlSurface, *fg_wlSubsurface;
static PFN_wl_proxy_marshal_flags fg_wl_marshal_flags;
static PFN_wl_proxy_add_listener fg_wl_add_listener;
static PFN_wl_proxy_destroy fg_wl_proxy_destroy;
static PFN_wl_proxy_get_version fg_wl_get_version;
static PFN_wl_proxy_set_queue fg_wl_set_queue;
static PFN_wl_display_create_queue fg_wl_create_queue;
static PFN_wl_event_queue_destroy fg_wl_destroy_queue;
static PFN_wl_display_roundtrip_queue fg_wl_roundtrip_queue;
static PFN_wl_display_flush fg_wl_flush;
static const void *fg_wl_registry_iface, *fg_wl_compositor_iface, *fg_wl_subcompositor_iface;
static const void *fg_wl_surface_iface, *fg_wl_subsurface_iface, *fg_wl_region_iface;

// X11 child window fallback state
static void *fg_x11Lib;
static void *fg_x11Display;
static unsigned long fg_x11Parent, fg_x11Child;
static int fg_backend; // 1 = Wayland, 2 = X11

static void *fg_sdlWindow;
static uint32_t (*fg_sdl_get_props)(void *);
static void *(*fg_sdl_get_ptr_prop)(uint32_t, const char *, void *);
static int64_t (*fg_sdl_get_num_prop)(uint32_t, const char *, int64_t);
static uint64_t (*fg_sdl_get_flags)(void *);
static bool (*fg_sdl_get_size)(void *, int *, int *);

static void wl_on_global(void *data, void *registry, uint32_t name, const char *iface, uint32_t version)
{
    (void)data;
    if (!strcmp(iface, "wl_compositor") && !fg_wlCompositor) {
        uint32_t v = version < 4 ? version : 4;
        fg_wlCompositor = fg_wl_marshal_flags(registry, WL_REGISTRY_BIND, fg_wl_compositor_iface, v, 0, name, iface, v, NULL);
    } else if (!strcmp(iface, "wl_subcompositor") && !fg_wlSubcompositor) {
        fg_wlSubcompositor = fg_wl_marshal_flags(registry, WL_REGISTRY_BIND, fg_wl_subcompositor_iface, 1, 0, name, iface, 1, NULL);
    }
}

static void wl_on_global_remove(void *data, void *registry, uint32_t name) { (void)data; (void)registry; (void)name; }

static int fg_wayland_init(void *wlDisplay, void *wlParentSurface)
{
    fg_wlLib = dlopen("libwayland-client.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!fg_wlLib) { FG_LOG("framegen: libwayland-client.so.0 not found"); return 0; }
#define WL_SYM(var, name) var = dlsym(fg_wlLib, name); if (!var) { FG_LOG("framegen: missing Wayland symbol %s", name); return 0; }
    WL_SYM(fg_wl_marshal_flags, "wl_proxy_marshal_flags")
    WL_SYM(fg_wl_add_listener, "wl_proxy_add_listener")
    WL_SYM(fg_wl_proxy_destroy, "wl_proxy_destroy")
    WL_SYM(fg_wl_get_version, "wl_proxy_get_version")
    WL_SYM(fg_wl_set_queue, "wl_proxy_set_queue")
    WL_SYM(fg_wl_create_queue, "wl_display_create_queue")
    WL_SYM(fg_wl_destroy_queue, "wl_event_queue_destroy")
    WL_SYM(fg_wl_roundtrip_queue, "wl_display_roundtrip_queue")
    WL_SYM(fg_wl_flush, "wl_display_flush")
    WL_SYM(fg_wl_registry_iface, "wl_registry_interface")
    WL_SYM(fg_wl_compositor_iface, "wl_compositor_interface")
    WL_SYM(fg_wl_subcompositor_iface, "wl_subcompositor_interface")
    WL_SYM(fg_wl_surface_iface, "wl_surface_interface")
    WL_SYM(fg_wl_subsurface_iface, "wl_subsurface_interface")
    WL_SYM(fg_wl_region_iface, "wl_region_interface")
#undef WL_SYM

    fg_wlDisplay = wlDisplay;
    fg_wlParentSurface = wlParentSurface;

    void *queue = fg_wl_create_queue(wlDisplay);
    if (!queue) return 0;
    void *registry = fg_wl_marshal_flags(wlDisplay, WL_DISPLAY_GET_REGISTRY, fg_wl_registry_iface, 1, 0, NULL);
    if (!registry) { fg_wl_destroy_queue(queue); return 0; }
    fg_wl_set_queue(registry, queue);
    static const WlRegistryListener listener = {wl_on_global, wl_on_global_remove};
    fg_wl_add_listener(registry, (void (**)(void))&listener, NULL);
    fg_wl_roundtrip_queue(wlDisplay, queue);
    // Detach bound globals from the temporary queue before destroying it.
    if (fg_wlCompositor) fg_wl_set_queue(fg_wlCompositor, NULL);
    if (fg_wlSubcompositor) fg_wl_set_queue(fg_wlSubcompositor, NULL);
    fg_wl_proxy_destroy(registry);
    fg_wl_destroy_queue(queue);

    if (!fg_wlCompositor || !fg_wlSubcompositor) {
        FG_LOG("framegen: Wayland compositor or subcompositor unavailable");
        return 0;
    }

    uint32_t compVer = fg_wl_get_version(fg_wlCompositor);
    fg_wlSurface = fg_wl_marshal_flags(fg_wlCompositor, WL_COMPOSITOR_CREATE_SURFACE, fg_wl_surface_iface, compVer, 0, NULL);
    if (!fg_wlSurface) return 0;

    // Empty input region so mouse/keyboard events pass straight through to Hytale.
    void *emptyRegion = fg_wl_marshal_flags(fg_wlCompositor, WL_COMPOSITOR_CREATE_REGION, fg_wl_region_iface, compVer, 0, NULL);
    if (emptyRegion) {
        fg_wl_marshal_flags(fg_wlSurface, WL_SURFACE_SET_INPUT_REGION, NULL, compVer, 0, emptyRegion);
        fg_wl_marshal_flags(emptyRegion, WL_REGION_DESTROY, NULL, fg_wl_get_version(emptyRegion), WL_MARSHAL_FLAG_DESTROY);
    }

    fg_wlSubsurface = fg_wl_marshal_flags(fg_wlSubcompositor, WL_SUBCOMPOSITOR_GET_SUBSURFACE, fg_wl_subsurface_iface, 1, 0,
                                          NULL, fg_wlSurface, fg_wlParentSurface);
    if (!fg_wlSubsurface) return 0;
    fg_wl_marshal_flags(fg_wlSubsurface, WL_SUBSURFACE_SET_POSITION, NULL, 1, 0, 0, 0);
    fg_wl_marshal_flags(fg_wlSubsurface, WL_SUBSURFACE_PLACE_ABOVE, NULL, 1, 0, fg_wlParentSurface);
    fg_wl_marshal_flags(fg_wlSubsurface, WL_SUBSURFACE_SET_DESYNC, NULL, 1, 0);
    fg_wl_marshal_flags(fg_wlSurface, WL_SURFACE_COMMIT, NULL, compVer, 0);
    fg_wl_marshal_flags(fg_wlParentSurface, WL_SURFACE_COMMIT, NULL, fg_wl_get_version(fg_wlParentSurface), 0);
    fg_wl_flush(fg_wlDisplay);

    fg_backend = 1;
    FG_LOG("framegen: Wayland subsurface presentation overlay created");
    return 1;
}

static void fg_wayland_update_scale(int pixelW)
{
    if (fg_backend != 1 || !fg_wlSurface || !fg_sdl_get_size || !fg_sdlWindow) return;
    int lw = 0, lh = 0;
    if (!fg_sdl_get_size(fg_sdlWindow, &lw, &lh) || lw <= 0) return;
    int scale = (pixelW >= lw && pixelW % lw == 0) ? (pixelW / lw) : 1;
    uint32_t ver = fg_wl_get_version(fg_wlSurface);
    if (ver >= 3) fg_wl_marshal_flags(fg_wlSurface, WL_SURFACE_SET_BUFFER_SCALE, NULL, ver, 0, scale);
}

static void fg_wayland_hide(void)
{
    if (fg_backend != 1 || !fg_wlSurface || !fg_wlDisplay) return;
    uint32_t ver = fg_wl_get_version(fg_wlSurface);
    fg_wl_marshal_flags(fg_wlSurface, WL_SURFACE_ATTACH, NULL, ver, 0, NULL, 0, 0);
    fg_wl_marshal_flags(fg_wlSurface, WL_SURFACE_COMMIT, NULL, ver, 0);
    fg_wl_flush(fg_wlDisplay);
}

static void fg_wayland_shutdown(void)
{
    if (fg_wlSubsurface) {
        fg_wl_marshal_flags(fg_wlSubsurface, WL_SUBSURFACE_DESTROY, NULL, 1, WL_MARSHAL_FLAG_DESTROY);
        fg_wlSubsurface = NULL;
    }
    if (fg_wlSurface) {
        fg_wl_marshal_flags(fg_wlSurface, WL_SURFACE_DESTROY, NULL, fg_wl_get_version(fg_wlSurface), WL_MARSHAL_FLAG_DESTROY);
        fg_wlSurface = NULL;
    }
    if (fg_wlSubcompositor) { fg_wl_proxy_destroy(fg_wlSubcompositor); fg_wlSubcompositor = NULL; }
    if (fg_wlCompositor) { fg_wl_proxy_destroy(fg_wlCompositor); fg_wlCompositor = NULL; }
    if (fg_wlDisplay && fg_wl_flush) fg_wl_flush(fg_wlDisplay);
    fg_wlDisplay = fg_wlParentSurface = NULL;
    if (fg_wlLib) { dlclose(fg_wlLib); fg_wlLib = NULL; }
}

static int fg_x11_init(void *dpy, unsigned long parent)
{
    fg_x11Lib = dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL);
    if (!fg_x11Lib) return 0;
    unsigned long (*createSimple)(void *, unsigned long, int, int, unsigned, unsigned, unsigned, unsigned long, unsigned long) =
        dlsym(fg_x11Lib, "XCreateSimpleWindow");
    int (*mapWin)(void *, unsigned long) = dlsym(fg_x11Lib, "XMapWindow");
    int (*flush)(void *) = dlsym(fg_x11Lib, "XFlush");
    if (!createSimple || !mapWin || !flush) return 0;
    fg_x11Display = dpy;
    fg_x11Parent = parent;
    fg_x11Child = createSimple(dpy, parent, 0, 0, 64, 64, 0, 0, 0);
    if (!fg_x11Child) return 0;
    // Best-effort input pass-through via libXext XShapeCombineRectangles(ShapeInput).
    void *xext = dlopen("libXext.so.6", RTLD_NOW | RTLD_LOCAL);
    if (xext) {
        void (*shapeRects)(void *, unsigned long, int, int, int, void *, int, int, int) = dlsym(xext, "XShapeCombineRectangles");
        if (shapeRects) shapeRects(dpy, fg_x11Child, 2 /* ShapeInput */, 0, 0, NULL, 0, 0 /* ShapeSet */, 0);
        dlclose(xext);
    }
    mapWin(dpy, fg_x11Child);
    flush(dpy);
    fg_backend = 2;
    FG_LOG("framegen: X11 child presentation window created");
    return 1;
}

static void fg_x11_resize(int w, int h, int map)
{
    if (fg_backend != 2 || !fg_x11Lib || !fg_x11Display || !fg_x11Child) return;
    int (*resizeWin)(void *, unsigned long, unsigned, unsigned) = dlsym(fg_x11Lib, "XResizeWindow");
    int (*mapWin)(void *, unsigned long) = dlsym(fg_x11Lib, map ? "XMapWindow" : "XUnmapWindow");
    int (*flush)(void *) = dlsym(fg_x11Lib, "XFlush");
    if (map && resizeWin && w > 0 && h > 0) resizeWin(fg_x11Display, fg_x11Child, (unsigned)w, (unsigned)h);
    if (mapWin) mapWin(fg_x11Display, fg_x11Child);
    if (flush) flush(fg_x11Display);
}

static void fg_x11_shutdown(void)
{
    if (fg_x11Lib && fg_x11Display && fg_x11Child) {
        int (*destroyWin)(void *, unsigned long) = dlsym(fg_x11Lib, "XDestroyWindow");
        int (*flush)(void *) = dlsym(fg_x11Lib, "XFlush");
        if (destroyWin) destroyWin(fg_x11Display, fg_x11Child);
        if (flush) flush(fg_x11Display);
    }
    fg_x11Child = fg_x11Parent = 0;
    fg_x11Display = NULL;
    if (fg_x11Lib) { dlclose(fg_x11Lib); fg_x11Lib = NULL; }
}

const char *overlay_open(void *window)
{
    fg_sdlWindow = window;
    // The window belongs to the game's own SDL3.
    void *sdl = dlopen("libSDL3.horizon-original.so", RTLD_NOW | RTLD_NOLOAD);
    if (!sdl) sdl = RTLD_DEFAULT;
    fg_sdl_get_props = dlsym(sdl, "SDL_GetWindowProperties");
    fg_sdl_get_ptr_prop = dlsym(sdl, "SDL_GetPointerProperty");
    fg_sdl_get_num_prop = dlsym(sdl, "SDL_GetNumberProperty");
    fg_sdl_get_flags = dlsym(sdl, "SDL_GetWindowFlags");
    fg_sdl_get_size = dlsym(sdl, "SDL_GetWindowSize");
    if (!fg_sdl_get_props || !fg_sdl_get_ptr_prop || !fg_sdl_get_num_prop) {
        return "SDL3 window properties unavailable";
    }

    uint32_t props = fg_sdl_get_props(window);
    void *wlDisplay = fg_sdl_get_ptr_prop(props, "SDL.window.wayland.display", NULL);
    void *wlSurface = fg_sdl_get_ptr_prop(props, "SDL.window.wayland.surface", NULL);
    void *x11Display = fg_sdl_get_ptr_prop(props, "SDL.window.x11.display", NULL);
    unsigned long x11Window = (unsigned long)fg_sdl_get_num_prop(props, "SDL.window.x11.window", 0);

    if (wlDisplay && wlSurface) {
        if (!fg_wayland_init(wlDisplay, wlSurface)) {
            return "Wayland subsurface setup failed";
        }
    } else if (x11Display && x11Window) {
        if (!fg_x11_init(x11Display, x11Window)) {
            return "X11 overlay setup failed";
        }
    } else {
        return "Unsupported SDL3 video backend";
    }
    return NULL;
}

void overlay_close(void)
{
    fg_wayland_shutdown();
    fg_x11_shutdown();
    fg_backend = 0;
}

const char *overlay_extension(void) { return fg_backend == 1 ? VK_KHR_WAYLAND_SURFACE_EXTENSION_NAME : VK_KHR_XLIB_SURFACE_EXTENSION_NAME; }

VkResult overlay_surface(VkInstance instance, PFN_vkGetInstanceProcAddr get, VkSurfaceKHR *surface)
{
    if (fg_backend == 1) {
        PFN_vkCreateWaylandSurfaceKHR create = (PFN_vkCreateWaylandSurfaceKHR)get(instance, "vkCreateWaylandSurfaceKHR");
        VkWaylandSurfaceCreateInfoKHR info = {VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR};
        info.display = fg_wlDisplay;
        info.surface = fg_wlSurface;
        return create ? create(instance, &info, NULL, surface) : VK_ERROR_EXTENSION_NOT_PRESENT;
    }
    PFN_vkCreateXlibSurfaceKHR create = (PFN_vkCreateXlibSurfaceKHR)get(instance, "vkCreateXlibSurfaceKHR");
    VkXlibSurfaceCreateInfoKHR info = {VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR};
    info.dpy = fg_x11Display;
    info.window = fg_x11Child;
    return create ? create(instance, &info, NULL, surface) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

void overlay_resize(int width, int height)
{
    fg_wayland_update_scale(width);
    fg_x11_resize(width, height, 1);
}

void overlay_hide(void)
{
    fg_wayland_hide();
    fg_x11_resize(0, 0, 0);
}

int overlay_window_hidden(void) { return fg_sdl_get_flags && (fg_sdl_get_flags(fg_sdlWindow) & (0x8ULL | 0x40ULL)); }
