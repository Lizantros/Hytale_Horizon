// See framegen.h. NVIDIA's NGX runtime for Linux generates the pictures, a thread shows them evenly
// spaced on a Wayland subsurface (or an X11 child window), and VK_NV_low_latency2 is Reflex.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <float.h>
#include <math.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include "nvsdk_ngx_defs.h"
#include "nvsdk_ngx_defs_vk.h"
#include "nvsdk_ngx_defs_dlssg.h"
#include "framegen/framegen.h"


// ----------------------------------------------------------------------------------------
// Minimal Wayland / X11 / Vulkan WSI ABI definitions (loaded dynamically via dlopen)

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

// ----------------------------------------------------------------------------------------
// GL types & entry points

typedef unsigned int GLuint, GLenum, GLbitfield;
typedef int GLint, GLsizei;
typedef float GLfloat;
typedef unsigned char GLboolean;
typedef unsigned long long GLuint64;
#define GL_TEXTURE_2D 0x0de1
#define GL_TEXTURE_BINDING_2D 0x8069
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_NEAREST 0x2600
#define GL_RGBA8 0x8058
#define GL_RGBA16F 0x881a
#define GL_R32F 0x822e
#define GL_RG16F 0x822f
#define GL_BLEND 0x0be2
#define GL_DEPTH_TEST 0x0b71
#define GL_SCISSOR_TEST 0x0c11
#define GL_CULL_FACE 0x0b44
#define GL_STENCIL_TEST 0x0b90
#define GL_VIEWPORT 0x0ba2
#define GL_TRIANGLES 0x0004
#define GL_READ_BUFFER 0x0c02
#define GL_BACK 0x0405
#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_HANDLE_TYPE_OPAQUE_FD_EXT 0x9586
#define GL_DEDICATED_MEMORY_OBJECT_EXT 0x9581
#define GL_LAYOUT_GENERAL_EXT 0x958d
#define GL_DEVICE_UUID_EXT 0x9597

#define HF_GL_FUNCS(X) \
    X(void, CreateMemoryObjectsEXT, (GLsizei, GLuint *)) \
    X(void, DeleteMemoryObjectsEXT, (GLsizei, const GLuint *)) \
    X(void, MemoryObjectParameterivEXT, (GLuint, GLenum, const GLint *)) \
    X(void, ImportMemoryFdEXT, (GLuint, GLuint64, GLenum, int)) \
    X(void, TexStorageMem2DEXT, (GLenum, GLsizei, GLenum, GLsizei, GLsizei, GLuint, GLuint64)) \
    X(void, GenSemaphoresEXT, (GLsizei, GLuint *)) \
    X(void, DeleteSemaphoresEXT, (GLsizei, const GLuint *)) \
    X(void, ImportSemaphoreFdEXT, (GLuint, GLenum, int)) \
    X(void, SignalSemaphoreEXT, (GLuint, GLuint, const GLuint *, GLuint, const GLuint *, const GLenum *)) \
    X(void, WaitSemaphoreEXT, (GLuint, GLuint, const GLuint *, GLuint, const GLuint *, const GLenum *)) \
    X(void, GetUnsignedBytei_vEXT, (GLenum, GLuint, unsigned char *)) \
    X(void, GenTextures, (GLsizei, GLuint *)) \
    X(void, DeleteTextures, (GLsizei, const GLuint *)) \
    X(void, BindTexture, (GLenum, GLuint)) \
    X(void, TexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *)) \
    X(void, TexParameteri, (GLenum, GLenum, GLint)) \
    X(void, ActiveTexture, (GLenum)) \
    X(void, BindSampler, (GLuint, GLuint)) \
    X(void, GenFramebuffers, (GLsizei, GLuint *)) \
    X(void, DeleteFramebuffers, (GLsizei, const GLuint *)) \
    X(void, BindFramebuffer, (GLenum, GLuint)) \
    X(void, FramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)) \
    X(void, DrawBuffers, (GLsizei, const GLenum *)) \
    X(void, BlitFramebuffer, (GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum)) \
    X(void, ReadBuffer, (GLenum)) \
    X(GLuint, CreateShader, (GLenum)) \
    X(void, ShaderSource, (GLuint, GLsizei, const char *const *, const GLint *)) \
    X(void, CompileShader, (GLuint)) \
    X(void, DeleteShader, (GLuint)) \
    X(GLuint, CreateProgram, (void)) \
    X(void, AttachShader, (GLuint, GLuint)) \
    X(void, LinkProgram, (GLuint)) \
    X(void, GetProgramiv, (GLuint, GLenum, GLint *)) \
    X(void, DeleteProgram, (GLuint)) \
    X(void, UseProgram, (GLuint)) \
    X(GLint, GetUniformLocation, (GLuint, const char *)) \
    X(void, Uniform1i, (GLint, GLint)) \
    X(void, Uniform1f, (GLint, GLfloat)) \
    X(void, Uniform2f, (GLint, GLfloat, GLfloat)) \
    X(void, UniformMatrix4fv, (GLint, GLsizei, GLboolean, const GLfloat *)) \
    X(void, ColorMask, (GLboolean, GLboolean, GLboolean, GLboolean)) \
    X(void, GetBooleanv, (GLenum, GLboolean *)) \
    X(void, GenVertexArrays, (GLsizei, GLuint *)) \
    X(void, DeleteVertexArrays, (GLsizei, const GLuint *)) \
    X(void, BindVertexArray, (GLuint)) \
    X(void, DrawArrays, (GLenum, GLint, GLsizei)) \
    X(void, Viewport, (GLint, GLint, GLsizei, GLsizei)) \
    X(void, GetIntegerv, (GLenum, GLint *)) \
    X(void, GetIntegeri_v, (GLenum, GLuint, GLint *)) \
    X(GLboolean, IsEnabled, (GLenum)) \
    X(void, Enable, (GLenum)) \
    X(void, Disable, (GLenum)) \
    X(void, Flush, (void)) \
    X(void, Finish, (void))

#define HF_GL_DECL(ret, name, args) static ret (*hf_gl##name) args;
HF_GL_FUNCS(HF_GL_DECL)

// ----------------------------------------------------------------------------------------
// Vulkan & NGX entry points

#define HF_VK_FUNCS(X) \
    X(vkCreateInstance) X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) \
    X(vkGetPhysicalDeviceProperties2) X(vkGetPhysicalDeviceFeatures2) \
    X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkGetPhysicalDeviceMemoryProperties) \
    X(vkEnumerateDeviceExtensionProperties) X(vkCreateDevice) X(vkGetDeviceProcAddr) \
    X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkDeviceWaitIdle) \
    X(vkDestroySurfaceKHR) X(vkGetPhysicalDeviceSurfaceSupportKHR) \
    X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) X(vkGetPhysicalDeviceSurfaceFormatsKHR) \
    X(vkGetPhysicalDeviceSurfacePresentModesKHR) \
    X(vkCreateSwapchainKHR) X(vkDestroySwapchainKHR) X(vkGetSwapchainImagesKHR) \
    X(vkAcquireNextImageKHR) X(vkQueuePresentKHR) \
    X(vkCreateCommandPool) X(vkDestroyCommandPool) X(vkAllocateCommandBuffers) \
    X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkResetCommandBuffer) \
    X(vkQueueSubmit) X(vkQueueWaitIdle) \
    X(vkCreateFence) X(vkWaitForFences) X(vkResetFences) X(vkDestroyFence) \
    X(vkCreateSemaphore) X(vkDestroySemaphore) X(vkWaitSemaphores) \
    X(vkCreateImage) X(vkDestroyImage) X(vkGetImageMemoryRequirements) \
    X(vkAllocateMemory) X(vkFreeMemory) X(vkBindImageMemory) \
    X(vkCreateImageView) X(vkDestroyImageView) \
    X(vkGetMemoryFdKHR) X(vkGetSemaphoreFdKHR) \
    X(vkCmdPipelineBarrier) X(vkCmdBlitImage) X(vkCmdCopyImage) \
    X(vkSetLatencySleepModeNV) X(vkLatencySleepNV) X(vkSetLatencyMarkerNV)

#define HF_VK_DECL(n) static PFN_##n hf_##n;
HF_VK_FUNCS(HF_VK_DECL)
static PFN_vkGetInstanceProcAddr hf_vkGetInstanceProcAddr;
static PFN_vkCreateWaylandSurfaceKHR hf_vkCreateWaylandSurfaceKHR;
static PFN_vkCreateXlibSurfaceKHR hf_vkCreateXlibSurfaceKHR;

typedef NVSDK_NGX_Result (*PFN_FG_NGX_RequiredExtensions)(unsigned int *, const char ***, unsigned int *, const char ***);
typedef NVSDK_NGX_Result (*PFN_FG_NGX_Init_ProjectID_Ext)(const char *, NVSDK_NGX_EngineType, const char *, const wchar_t *,
                                                          VkInstance, VkPhysicalDevice, VkDevice, PFN_vkGetInstanceProcAddr,
                                                          PFN_vkGetDeviceProcAddr, NVSDK_NGX_Version, const NVSDK_NGX_FeatureCommonInfo *);
typedef void (*PFN_FG_NGX_Shutdown1)(VkDevice, NVSDK_NGX_Result *);
typedef NVSDK_NGX_Result (*PFN_FG_NGX_GetParams)(NVSDK_NGX_Parameter **);
typedef NVSDK_NGX_Result (*PFN_FG_NGX_DestroyParameters)(NVSDK_NGX_Parameter *);
typedef NVSDK_NGX_Result (*PFN_FG_NGX_CreateFeature1)(VkDevice, VkCommandBuffer, NVSDK_NGX_Feature, NVSDK_NGX_Parameter *, NVSDK_NGX_Handle **);
typedef NVSDK_NGX_Result (*PFN_FG_NGX_EvaluateFeature)(VkCommandBuffer, const NVSDK_NGX_Handle *, const NVSDK_NGX_Parameter *, void *);
typedef NVSDK_NGX_Result (*PFN_FG_NGX_ReleaseFeature)(NVSDK_NGX_Handle *);

static PFN_FG_NGX_RequiredExtensions fg_ngxRequiredExtensions;
static PFN_FG_NGX_Init_ProjectID_Ext fg_ngxInit;
static PFN_FG_NGX_Shutdown1 fg_ngxShutdown1;
static PFN_FG_NGX_GetParams fg_ngxGetCapabilityParameters, fg_ngxAllocateParameters;
static PFN_FG_NGX_DestroyParameters fg_ngxDestroyParameters;
static PFN_FG_NGX_CreateFeature1 fg_ngxCreateFeature1;
static PFN_FG_NGX_EvaluateFeature fg_ngxEvaluateFeature;
static PFN_FG_NGX_ReleaseFeature fg_ngxReleaseFeature;

// Linux C++ ABI vtable for NVSDK_NGX_Parameter (declaration order in nvsdk_ngx_params.h)
#define FG_NGX_VT(p) (*(void ***)(p))
static void fg_ngx_set_ull(NVSDK_NGX_Parameter *p, const char *n, unsigned long long v) { ((void (*)(void *, const char *, unsigned long long))FG_NGX_VT(p)[0])(p, n, v); }
static void fg_ngx_set_f(NVSDK_NGX_Parameter *p, const char *n, float v) { ((void (*)(void *, const char *, float))FG_NGX_VT(p)[1])(p, n, v); }
static void fg_ngx_set_ui(NVSDK_NGX_Parameter *p, const char *n, unsigned v) { ((void (*)(void *, const char *, unsigned))FG_NGX_VT(p)[3])(p, n, v); }
static void fg_ngx_set_i(NVSDK_NGX_Parameter *p, const char *n, int v) { ((void (*)(void *, const char *, int))FG_NGX_VT(p)[4])(p, n, v); }
static void fg_ngx_set_ptr(NVSDK_NGX_Parameter *p, const char *n, void *v) { ((void (*)(void *, const char *, void *))FG_NGX_VT(p)[7])(p, n, v); }
static NVSDK_NGX_Result fg_ngx_get_ui(NVSDK_NGX_Parameter *p, const char *n, unsigned *v) { return ((NVSDK_NGX_Result (*)(void *, const char *, unsigned *))FG_NGX_VT(p)[11])(p, n, v); }
static NVSDK_NGX_Result fg_ngx_get_i(NVSDK_NGX_Parameter *p, const char *n, int *v) { return ((NVSDK_NGX_Result (*)(void *, const char *, int *))FG_NGX_VT(p)[12])(p, n, v); }

// ----------------------------------------------------------------------------------------
// State

#define FG_MAX_GENERATED 5   // up to 6x (5 generated + 1 real)
#define FG_SETS 2
#define FG_MAX_SWAP_IMAGES 8
#define FG_FENCE_TIMEOUT 2000000000ULL   // a failed submission must not hang the display thread

enum {
    FG_IMG_DEPTH,
    FG_IMG_MOTION,
    FG_IMG_BACKBUFFER,
    FG_IMG_HUDLESS,
    FG_IMG_BACKBUFFER_TOP,
    FG_IMG_HUDLESS_TOP,
    FG_IMG_COUNT
};

typedef struct {
    VkImage image;
    VkDeviceMemory memory;
    VkImageView view;
    VkFormat format;
    int width, height;
    GLuint texture, memoryObject;
} FgImage;

typedef struct {
    FgImage interp[FG_MAX_GENERATED];
    FgImage real;
    VkCommandBuffer evalCmd;
    VkFence evalFence;
    VkSemaphore readySem;
    int count;          // generated frames in this set (0..FG_MAX_GENERATED)
    int busy;           // 1 while queued or being displayed by display thread
    int64_t frameNs;    // smoothed game frame interval for pacing
    int64_t submitNs;   // monotonic timestamp of submission
    uint64_t reflexId;  // VK_NV_low_latency2 presentID for this game frame
} FgSet;

static HfLog fg_logger;
#define FG_LOG(...) do { if (fg_logger) fg_logger(__VA_ARGS__); } while (0)

static char fg_statusText[160] = "Off";
static unsigned fg_presentedFrames;
static int fg_maxGenerated;
static int fg_initialized, fg_ready, fg_ngxReady;
static int fg_inputsCaptured, fg_hudCaptured, fg_vkPending;
static int fg_renderW, fg_renderH, fg_outputW, fg_outputH;
static uint64_t fg_sequence;
static int64_t fg_lastSubmitNs, fg_smoothFrameNs;

static void *fg_vkLib, *fg_ngxLib, *fg_sdlWindow;
static VkInstance fg_instance;
static VkPhysicalDevice fg_phys;
static VkDevice fg_device;
static VkQueue fg_queue, fg_presentQueue;
static uint32_t fg_queueFamily = UINT32_MAX;
static int fg_sharedQueue;
static pthread_mutex_t fg_queueMu = PTHREAD_MUTEX_INITIALIZER;
static VkPhysicalDeviceMemoryProperties fg_memProps;

static VkSurfaceKHR fg_surface;
static VkSwapchainKHR fg_swapchain;
static VkFormat fg_swapFormat;
static uint32_t fg_swapCount;
static VkImage fg_swapImages[FG_MAX_SWAP_IMAGES];
static VkSemaphore fg_presentSems[FG_MAX_SWAP_IMAGES];
static VkSemaphore fg_acquireSem;
static VkSemaphore fg_reflexSem;
static int fg_reflexReady;
static uint64_t fg_reflexId = 1;

static VkCommandPool fg_evalPool, fg_dispPool;
static VkCommandBuffer fg_dispCmd;
static VkFence fg_dispFence;
static VkSemaphore fg_glReady, fg_vkReady;
static GLuint fg_glReadyName, fg_vkReadyName;
static GLuint fg_passProgram, fg_passVao, fg_copyFbo, fg_passFbo;

static FgImage fg_images[FG_IMG_COUNT];
static struct {
    int valid;
    float toPrevious[16]; // column by column, for OpenGL; the others row by row, for NGX
    float viewToClip[16], clipToView[16], lens[16], clipToPrevious[16], previousToClip[16];
    float position[3], axes[12], near, far, fov, aspect;
} fg_camera;
static int fg_generated, fg_reflex, fg_rendering, fg_skipped, fg_presentIds;
static unsigned fg_intervalUs;
static FgSet fg_sets[FG_SETS];
static NVSDK_NGX_Parameter *fg_params;
static NVSDK_NGX_Handle *fg_feature;
static int fg_featW, fg_featH, fg_featRW, fg_featRH;
static VkFormat fg_featFmt;

// Display thread state
static pthread_t fg_dispThread;
static int fg_dispThreadRunning;
static pthread_mutex_t fg_dispMu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t fg_dispCv = PTHREAD_COND_INITIALIZER;
static int fg_dispQueue[FG_SETS];
static int fg_dispHead, fg_dispTail, fg_dispCount, fg_dispStop, fg_dispSwapLost;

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

// SDL3 dynamic helpers
static uint32_t (*fg_sdl_get_props)(void *);
static void *(*fg_sdl_get_ptr_prop)(uint32_t, const char *, void *);
static int64_t (*fg_sdl_get_num_prop)(uint32_t, const char *, int64_t);
static uint64_t (*fg_sdl_get_flags)(void *);
static bool (*fg_sdl_get_size)(void *, int *, int *);

static int64_t fg_now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

static int fg_vk_ok(VkResult r, const char *op)
{
    if (r == VK_SUCCESS) return 1;
    snprintf(fg_statusText, sizeof(fg_statusText), "%s failed (%d)", op, (int)r);
    FG_LOG("framegen: %s", fg_statusText);
    return 0;
}

static void fg_ngx_log(const char *msg, NVSDK_NGX_Logging_Level level, NVSDK_NGX_Feature feat)
{
    (void)level; (void)feat;
    if (!msg || !msg[0]) return;
    size_t n = strlen(msg);
    while (n > 0 && (msg[n - 1] == '\n' || msg[n - 1] == '\r')) n--;
    if (n > 0) FG_LOG("ngx-fg: %.*s", (int)n, msg);
}

// ----------------------------------------------------------------------------------------
// Wayland subsurface / X11 child window management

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

static void fg_destroy_image(FgImage *im)
{
    if (im->texture) hf_glDeleteTextures(1, &im->texture);
    if (im->memoryObject) hf_glDeleteMemoryObjectsEXT(1, &im->memoryObject);
    if (im->view) hf_vkDestroyImageView(fg_device, im->view, NULL);
    if (im->image) hf_vkDestroyImage(fg_device, im->image, NULL);
    if (im->memory) hf_vkFreeMemory(fg_device, im->memory, NULL);
    *im = (FgImage){0};
}

static uint32_t fg_local_memory(uint32_t allowed)
{
    for (uint32_t type = 0; type < fg_memProps.memoryTypeCount; type++)
        if (allowed >> type & 1 && fg_memProps.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)
            return type;
    return UINT32_MAX;
}

// Gives OpenGL a texture over the memory of a Vulkan image.
static int fg_share_image(FgImage *im, VkDeviceSize bytes, GLenum glFormat)
{
    int fd = -1;
    const VkMemoryGetFdInfoKHR wanted = {.sType = VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR, .memory = im->memory,
                                         .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT};
    if (!fg_vk_ok(hf_vkGetMemoryFdKHR(fg_device, &wanted, &fd), "share an image") || fd < 0) return 0;
    const GLint yes = 1;
    GLint bound = 0;
    hf_glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
    hf_glCreateMemoryObjectsEXT(1, &im->memoryObject);
    hf_glMemoryObjectParameterivEXT(im->memoryObject, GL_DEDICATED_MEMORY_OBJECT_EXT, &yes);
    hf_glImportMemoryFdEXT(im->memoryObject, bytes, GL_HANDLE_TYPE_OPAQUE_FD_EXT, fd); // closes fd
    hf_glGenTextures(1, &im->texture);
    hf_glBindTexture(GL_TEXTURE_2D, im->texture);
    hf_glTexStorageMem2DEXT(GL_TEXTURE_2D, 1, glFormat, im->width, im->height, im->memoryObject, 0);
    hf_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    hf_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    hf_glBindTexture(GL_TEXTURE_2D, (GLuint)bound);
    return 1;
}

// An image of one level in video memory; with `glFormat`, one that OpenGL can draw into.
static int fg_create_image(FgImage *im, int width, int height, VkFormat format, GLenum glFormat)
{
    *im = (FgImage){.format = format, .width = width, .height = height};
    const VkExternalMemoryHandleTypeFlags fdType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
    const VkExternalMemoryImageCreateInfo outside = {VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO, NULL, fdType};
    const VkImageCreateInfo image = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .pNext = glFormat ? &outside : NULL,
        .imageType = VK_IMAGE_TYPE_2D, .format = format, .extent = {(uint32_t)width, (uint32_t)height, 1},
        .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                 VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT};
    if (!fg_vk_ok(hf_vkCreateImage(fg_device, &image, NULL, &im->image), "create an image")) return 0;
    VkMemoryRequirements needs;
    hf_vkGetImageMemoryRequirements(fg_device, im->image, &needs);
    const VkMemoryDedicatedAllocateInfo own = {.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, .image = im->image};
    const VkExportMemoryAllocateInfo export = {VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO, &own, fdType};
    const VkMemoryAllocateInfo memory = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, glFormat ? (const void *)&export : &own,
                                         needs.size, fg_local_memory(needs.memoryTypeBits)};
    if (memory.memoryTypeIndex == UINT32_MAX) return fg_vk_ok(VK_ERROR_OUT_OF_DEVICE_MEMORY, "find video memory");
    if (!fg_vk_ok(hf_vkAllocateMemory(fg_device, &memory, NULL, &im->memory), "allocate an image") ||
        !fg_vk_ok(hf_vkBindImageMemory(fg_device, im->image, im->memory, 0), "bind an image")) return 0;
    const VkImageViewCreateInfo view = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = im->image, .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = format, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    if (!fg_vk_ok(hf_vkCreateImageView(fg_device, &view, NULL, &im->view), "view an image")) return 0;
    return !glFormat || fg_share_image(im, needs.size, glFormat);
}

static int fg_shared_semaphore(VkSemaphore *semaphore, GLuint *name)
{
    int fd = -1;
    const VkExportSemaphoreCreateInfo export = {VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO, NULL,
                                                VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT};
    const VkSemaphoreCreateInfo info = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &export, 0};
    if (!fg_vk_ok(hf_vkCreateSemaphore(fg_device, &info, NULL, semaphore), "create a shared semaphore")) return 0;
    const VkSemaphoreGetFdInfoKHR wanted = {VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR, NULL, *semaphore,
                                            VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT};
    if (!fg_vk_ok(hf_vkGetSemaphoreFdKHR(fg_device, &wanted, &fd), "share a semaphore") || fd < 0) return 0;
    hf_glGenSemaphoresEXT(1, name);
    hf_glImportSemaphoreFdEXT(*name, GL_HANDLE_TYPE_OPAQUE_FD_EXT, fd); // closes fd
    return 1;
}

// Every image OpenGL shares, for the semaphores and the change of owner.
static int fg_shared_images(FgImage **list)
{
    int count = 0;
    for (int i = 0; i < FG_IMG_COUNT; i++)
        if (fg_images[i].texture) list[count++] = &fg_images[i];
    return count;
}

static void fg_gl_signal(GLuint semaphore, int wait)
{
    FgImage *list[FG_IMG_COUNT];
    GLuint texture[FG_IMG_COUNT];
    GLenum layout[FG_IMG_COUNT];
    int count = fg_shared_images(list);
    for (int i = 0; i < count; i++) {
        texture[i] = list[i]->texture;
        layout[i] = GL_LAYOUT_GENERAL_EXT;
    }
    (wait ? hf_glWaitSemaphoreEXT : hf_glSignalSemaphoreEXT)(semaphore, 0, NULL, (GLuint)count, texture, layout);
}

// Takes back the shared images from Vulkan. Its signal must be consumed exactly once.
static void fg_reclaim(void)
{
    if (fg_vkPending) fg_gl_signal(fg_vkReadyName, 1);
    fg_vkPending = 0;
}

static void fg_barrier(VkCommandBuffer cb, VkImage img, VkImageLayout oldL, VkImageLayout newL, uint32_t srcQ, uint32_t dstQ)
{
    VkImageMemoryBarrier b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    b.oldLayout = oldL; b.newLayout = newL;
    b.srcQueueFamilyIndex = srcQ; b.dstQueueFamilyIndex = dstQ;
    b.image = img;
    b.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    b.subresourceRange.levelCount = 1; b.subresourceRange.layerCount = 1;
    hf_vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 1, &b);
}

static void fg_flip_blit(VkCommandBuffer cb, VkImage src, VkImage dst, int w, int h)
{
    VkImageBlit r = {0};
    r.srcSubresource.aspectMask = r.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    r.srcSubresource.layerCount = r.dstSubresource.layerCount = 1;
    r.srcOffsets[0].x = 0; r.srcOffsets[0].y = h; r.srcOffsets[0].z = 0;
    r.srcOffsets[1].x = w; r.srcOffsets[1].y = 0; r.srcOffsets[1].z = 1;
    r.dstOffsets[0].x = 0; r.dstOffsets[0].y = 0; r.dstOffsets[0].z = 0;
    r.dstOffsets[1].x = w; r.dstOffsets[1].y = h; r.dstOffsets[1].z = 1;
    hf_vkCmdBlitImage(cb, src, VK_IMAGE_LAYOUT_GENERAL, dst, VK_IMAGE_LAYOUT_GENERAL, 1, &r, VK_FILTER_NEAREST);
}

static void fg_copy_img(VkCommandBuffer cb, VkImage src, VkImage dst, int w, int h)
{
    VkImageCopy c = {0};
    c.srcSubresource.aspectMask = c.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    c.srcSubresource.layerCount = c.dstSubresource.layerCount = 1;
    c.extent.width = (uint32_t)w; c.extent.height = (uint32_t)h; c.extent.depth = 1;
    hf_vkCmdCopyImage(cb, src, VK_IMAGE_LAYOUT_GENERAL, dst, VK_IMAGE_LAYOUT_GENERAL, 1, &c);
}

static NVSDK_NGX_Resource_VK fg_ngx_res(const FgImage *im, bool readWrite)
{
    NVSDK_NGX_Resource_VK res;
    memset(&res, 0, sizeof(res));
    res.Type = NVSDK_NGX_RESOURCE_VK_TYPE_VK_IMAGEVIEW;
    res.ReadWrite = readWrite;
    res.Resource.ImageViewInfo.ImageView = im->view;
    res.Resource.ImageViewInfo.Image = im->image;
    res.Resource.ImageViewInfo.SubresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    res.Resource.ImageViewInfo.SubresourceRange.levelCount = 1;
    res.Resource.ImageViewInfo.SubresourceRange.layerCount = 1;
    res.Resource.ImageViewInfo.Format = im->format;
    res.Resource.ImageViewInfo.Width = (unsigned)im->width;
    res.Resource.ImageViewInfo.Height = (unsigned)im->height;
    return res;
}

// Depth and motion for the generator, straight into the shared images, whose first row is the top.
static const char fg_passVertex[] =
    "#version 410 core\n"
    "out vec2 at;\n"
    "void main() {\n"
    "    at = vec2(gl_VertexID == 1 ? 2.0 : 0.0, gl_VertexID == 2 ? 2.0 : 0.0);\n"
    "    gl_Position = vec4(at * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";
static const char fg_passFragment[] =
    "#version 410 core\n"
    "in vec2 at;\n"
    "layout(location = 0) out float depth;\n"
    "layout(location = 1) out vec2 motion;\n"
    "uniform sampler2D sceneDepth;\n"      // view distance over the far plane, 1 for the sky
    "uniform sampler2D horizon;\n"         // view distance in blocks in alpha, 0 for none
    "uniform bool hasHorizon;\n"
    "uniform float farPlane;\n"
    "uniform vec2 projection;\n"           // the two terms of the projection that make z
    "uniform mat4 toPrevious;\n"           // clip space of this frame to that of the last one
    "void main() {\n"
    "    vec2 uv = vec2(at.x, 1.0 - at.y);\n"
    "    float share = textureLod(sceneDepth, uv, 0.0).r, distance = share * farPlane;\n"
    "    if (share >= 1.0) {\n"
    "        float terrain = hasHorizon ? textureLod(horizon, uv, 0.0).a : 0.0;\n"
    "        distance = terrain > 0.0 ? terrain : 1e7;\n"
    "    }\n"
    "    float z = (projection.y / max(distance, 1e-4) - projection.x + 1.0) / 2.0;\n"
    "    vec4 before = toPrevious * vec4(at * 2.0 - 1.0, z, 1.0);\n"
    "    vec2 size = vec2(textureSize(sceneDepth, 0));\n"
    "    depth = clamp(z, 0.0, 1.0);\n"
    // The hand turns with the camera: seen from the player it does not move.
    "    motion = distance < 1.2 || before.w <= 0.0 ? vec2(0.0) : ((before.xy / before.w + 1.0) / 2.0 - at) * size;\n"
    "}\n";

static int fg_create_pass(void)
{
    fg_passProgram = hf_glCreateProgram();
    const struct { GLenum stage; const char *source; } parts[] = {{0x8b31, fg_passVertex}, {0x8b30, fg_passFragment}};
    for (int i = 0; i < 2; i++) {
        GLuint shader = hf_glCreateShader(parts[i].stage);
        hf_glShaderSource(shader, 1, &parts[i].source, NULL);
        hf_glCompileShader(shader);
        hf_glAttachShader(fg_passProgram, shader);
        hf_glDeleteShader(shader);
    }
    hf_glLinkProgram(fg_passProgram);
    GLint linked = 0;
    hf_glGetProgramiv(fg_passProgram, 0x8b82, &linked);
    hf_glGenVertexArrays(1, &fg_passVao);
    hf_glGenFramebuffers(1, &fg_copyFbo);
    hf_glGenFramebuffers(1, &fg_passFbo);
    if (!linked) snprintf(fg_statusText, sizeof fg_statusText, "The motion pass does not link");
    return linked != 0;
}

// ----------------------------------------------------------------------------------------
// Dedicated paced Vulkan display thread

static void fg_reflex_marker(uint64_t presentId, VkLatencyMarkerNV marker)
{
    if (!fg_reflexReady || !fg_swapchain || !presentId || !hf_vkSetLatencyMarkerNV) return;
    VkSetLatencyMarkerInfoNV info = {VK_STRUCTURE_TYPE_SET_LATENCY_MARKER_INFO_NV};
    info.presentID = presentId;
    info.marker = marker;
    hf_vkSetLatencyMarkerNV(fg_device, fg_swapchain, &info);
}

static void fg_reflex_sleep(uint64_t presentId)
{
    if (!fg_reflexReady || !fg_swapchain || !fg_reflexSem || !hf_vkLatencySleepNV || !hf_vkWaitSemaphores) return;
    VkLatencySleepInfoNV sleepInfo = {VK_STRUCTURE_TYPE_LATENCY_SLEEP_INFO_NV};
    sleepInfo.signalSemaphore = fg_reflexSem;
    sleepInfo.value = presentId;
    if (hf_vkLatencySleepNV(fg_device, fg_swapchain, &sleepInfo) == VK_SUCCESS) {
        VkSemaphoreWaitInfo wi = {VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
        wi.semaphoreCount = 1;
        wi.pSemaphores = &fg_reflexSem;
        wi.pValues = &presentId;
        hf_vkWaitSemaphores(fg_device, &wi, 50000000ULL);
    }
}

static int fg_present_one(VkImage srcImage, VkSemaphore waitEvalSem, uint64_t reflexId, int isReal)
{
    // The previous copy must finish first: until then the acquire semaphore still has a pending wait.
    if (hf_vkWaitForFences(fg_device, 1, &fg_dispFence, VK_TRUE, FG_FENCE_TIMEOUT) != VK_SUCCESS) { fg_dispSwapLost = 1; return 0; }
    uint32_t imgIdx = 0;
    VkResult acq = hf_vkAcquireNextImageKHR(fg_device, fg_swapchain, 500000000ULL, fg_acquireSem, VK_NULL_HANDLE, &imgIdx);
    if (acq == VK_ERROR_OUT_OF_DATE_KHR) { fg_dispSwapLost = 1; return 0; }
    if (acq != VK_SUCCESS && acq != VK_SUBOPTIMAL_KHR) { fg_dispSwapLost = 1; return 0; }

    hf_vkResetFences(fg_device, 1, &fg_dispFence);
    hf_vkResetCommandBuffer(fg_dispCmd, 0);
    VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    hf_vkBeginCommandBuffer(fg_dispCmd, &bi);

    fg_barrier(fg_dispCmd, fg_swapImages[imgIdx], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL,
               VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED);
    fg_copy_img(fg_dispCmd, srcImage, fg_swapImages[imgIdx], fg_outputW, fg_outputH);
    fg_barrier(fg_dispCmd, fg_swapImages[imgIdx], VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
               VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED);
    hf_vkEndCommandBuffer(fg_dispCmd);

    VkSemaphore waits[2];
    VkPipelineStageFlags stages[2] = {VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT};
    uint32_t waitCount = 0;
    waits[waitCount++] = fg_acquireSem;
    if (waitEvalSem != VK_NULL_HANDLE) waits[waitCount++] = waitEvalSem;

    VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.waitSemaphoreCount = waitCount; si.pWaitSemaphores = waits; si.pWaitDstStageMask = stages;
    si.commandBufferCount = 1; si.pCommandBuffers = &fg_dispCmd;
    si.signalSemaphoreCount = 1; si.pSignalSemaphores = &fg_presentSems[imgIdx];

    pthread_mutex_lock(&fg_queueMu);   // also excludes vkDeviceWaitIdle on the render thread
    VkResult sr = hf_vkQueueSubmit(fg_presentQueue, 1, &si, fg_dispFence);
    VkPresentInfoKHR pi = {VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    // Numbers the frames of the game for Reflex; pictures in between have none.
    const VkPresentIdKHR number = {VK_STRUCTURE_TYPE_PRESENT_ID_KHR, NULL, 1, &reflexId};
    if (fg_presentIds && isReal) pi.pNext = &number;
    pi.waitSemaphoreCount = 1; pi.pWaitSemaphores = &fg_presentSems[imgIdx];
    pi.swapchainCount = 1; pi.pSwapchains = &fg_swapchain; pi.pImageIndices = &imgIdx;
    fg_reflex_marker(reflexId, isReal ? VK_LATENCY_MARKER_PRESENT_START_NV : VK_LATENCY_MARKER_OUT_OF_BAND_PRESENT_START_NV);
    VkResult pr = (sr == VK_SUCCESS) ? hf_vkQueuePresentKHR(fg_presentQueue, &pi) : sr;
    fg_reflex_marker(reflexId, isReal ? VK_LATENCY_MARKER_PRESENT_END_NV : VK_LATENCY_MARKER_OUT_OF_BAND_PRESENT_END_NV);
    pthread_mutex_unlock(&fg_queueMu);

    if (pr == VK_ERROR_OUT_OF_DATE_KHR) { fg_dispSwapLost = 1; return 0; }
    if (pr != VK_SUCCESS && pr != VK_SUBOPTIMAL_KHR) { fg_dispSwapLost = 1; return 0; }
    return 1;
}

static void fg_sleep_until(int64_t targetNs)
{
    int64_t now = fg_now_ns();
    if (targetNs <= now) return;
    // Cap sleep to 60 ms to avoid stalling on hitches.
    if (targetNs - now > 60000000LL) targetNs = now + 60000000LL;
    struct timespec ts;
    ts.tv_sec = targetNs / 1000000000LL;
    ts.tv_nsec = targetNs % 1000000000LL;
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR) {
        if (fg_dispStop) break;
    }
}

static void *fg_display_main(void *unused)
{
    (void)unused;
    for (;;) {
        pthread_mutex_lock(&fg_dispMu);
        while (fg_dispCount == 0 && !fg_dispStop) pthread_cond_wait(&fg_dispCv, &fg_dispMu);
        if (fg_dispStop) { pthread_mutex_unlock(&fg_dispMu); break; }
        int idx = fg_dispQueue[fg_dispHead];
        fg_dispHead = (fg_dispHead + 1) % FG_SETS;
        fg_dispCount--;
        pthread_mutex_unlock(&fg_dispMu);

        FgSet *set = &fg_sets[idx];
        int total = set->count + 1;
        int64_t startNs = fg_now_ns();
        int64_t spanNs = set->frameNs;
        if (spanNs < 2000000LL) spanNs = 2000000LL;
        if (spanNs > 80000000LL) spanNs = 80000000LL;

        for (int i = 0; i < total; i++) {
            if (fg_dispStop || fg_dispSwapLost) break;
            if (i > 0) {
                int64_t dueNs = startNs + (spanNs * i) / total;
                // If the next real game frame is already waiting, don't sleep past it.
                pthread_mutex_lock(&fg_dispMu);
                int queued = fg_dispCount;
                pthread_mutex_unlock(&fg_dispMu);
                if (!queued) fg_sleep_until(dueNs);
            }
            VkImage src = (i < set->count) ? set->interp[i].image : set->real.image;
            if (!fg_present_one(src, i == 0 ? set->readySem : VK_NULL_HANDLE, set->reflexId, i == set->count)) break;
        }

        // Wait for the display command buffer before releasing the set back to the render thread.
        hf_vkWaitForFences(fg_device, 1, &fg_dispFence, VK_TRUE, FG_FENCE_TIMEOUT);
        pthread_mutex_lock(&fg_dispMu);
        set->busy = 0;
        pthread_cond_broadcast(&fg_dispCv);
        pthread_mutex_unlock(&fg_dispMu);
    }
    return NULL;
}

static void fg_stop_display_thread(void)
{
    if (!fg_dispThreadRunning) return;
    pthread_mutex_lock(&fg_dispMu);
    fg_dispStop = 1;
    pthread_cond_broadcast(&fg_dispCv);
    pthread_mutex_unlock(&fg_dispMu);
    pthread_join(fg_dispThread, NULL);
    fg_dispThreadRunning = 0;
    fg_dispStop = fg_dispHead = fg_dispTail = fg_dispCount = 0;
    for (int i = 0; i < FG_SETS; i++) fg_sets[i].busy = 0;
}

// ----------------------------------------------------------------------------------------
// Swapchain & per-resolution resources

static void fg_renew_semaphore(VkSemaphore *semaphore)
{
    if (!*semaphore) return;
    VkSemaphore fresh = VK_NULL_HANDLE;
    VkSemaphoreCreateInfo info = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    if (hf_vkCreateSemaphore(fg_device, &info, NULL, &fresh) != VK_SUCCESS) return;
    hf_vkDestroySemaphore(fg_device, *semaphore, NULL);
    *semaphore = fresh;
}

static void fg_release_sized(void)
{
    fg_stop_display_thread();
    if (fg_device) {
        fg_reclaim();   // consume the pending Vulkan signal, or the next session signals it twice
        if (hf_glFinish) hf_glFinish();
        pthread_mutex_lock(&fg_queueMu);
        hf_vkDeviceWaitIdle(fg_device);
        pthread_mutex_unlock(&fg_queueMu);
        if (fg_feature) { fg_ngxReleaseFeature(fg_feature); fg_feature = NULL; }
        // A lost swapchain can leave these signalled with nobody left to wait on them.
        fg_renew_semaphore(&fg_acquireSem);
        for (int s = 0; s < FG_SETS; s++) fg_renew_semaphore(&fg_sets[s].readySem);
        for (int i = 0; i < FG_IMG_COUNT; i++) fg_destroy_image(&fg_images[i]);
        for (int s = 0; s < FG_SETS; s++) {
            for (int k = 0; k < FG_MAX_GENERATED; k++) fg_destroy_image(&fg_sets[s].interp[k]);
            fg_destroy_image(&fg_sets[s].real);
        }
        for (uint32_t i = 0; i < fg_swapCount; i++) {
            if (fg_presentSems[i]) { hf_vkDestroySemaphore(fg_device, fg_presentSems[i], NULL); fg_presentSems[i] = VK_NULL_HANDLE; }
        }
        if (fg_swapchain) { hf_vkDestroySwapchainKHR(fg_device, fg_swapchain, NULL); fg_swapchain = VK_NULL_HANDLE; }
    }
    fg_swapCount = 0;
    fg_renderW = fg_renderH = fg_outputW = fg_outputH = 0;
    fg_featW = fg_featH = fg_featRW = fg_featRH = 0;
    fg_inputsCaptured = fg_hudCaptured = fg_vkPending = 0;
    fg_dispSwapLost = 0;
    fg_presentedFrames = 0;
}

static int fg_transition_all_general(void)
{
    VkCommandBuffer cb = fg_sets[0].evalCmd;
    hf_vkWaitForFences(fg_device, 1, &fg_sets[0].evalFence, VK_TRUE, UINT64_MAX);
    hf_vkResetFences(fg_device, 1, &fg_sets[0].evalFence);
    hf_vkResetCommandBuffer(cb, 0);
    VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    hf_vkBeginCommandBuffer(cb, &bi);
    for (int i = 0; i < FG_IMG_COUNT; i++) {
        if (!fg_images[i].image) continue;
        fg_barrier(cb, fg_images[i].image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED);
        if (fg_images[i].texture)
            fg_barrier(cb, fg_images[i].image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, fg_queueFamily, VK_QUEUE_FAMILY_EXTERNAL);
    }
    for (int s = 0; s < FG_SETS; s++) {
        if (fg_sets[s].real.image) fg_barrier(cb, fg_sets[s].real.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED);
        for (int k = 0; k < FG_MAX_GENERATED; k++)
            if (fg_sets[s].interp[k].image) fg_barrier(cb, fg_sets[s].interp[k].image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED);
    }
    hf_vkEndCommandBuffer(cb);
    VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1; si.pCommandBuffers = &cb;
    if (fg_sharedQueue) pthread_mutex_lock(&fg_queueMu);
    VkResult r = hf_vkQueueSubmit(fg_queue, 1, &si, fg_sets[0].evalFence);
    if (fg_sharedQueue) pthread_mutex_unlock(&fg_queueMu);
    if (!fg_vk_ok(r, "transition FG images")) return 0;
    hf_vkWaitForFences(fg_device, 1, &fg_sets[0].evalFence, VK_TRUE, UINT64_MAX);
    return 1;
}

// ----------------------------------------------------------------------------------------
// Camera matrix math (column-major -> NGX row-major)

static void fg_identity(float *m)
{
    memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

static void fg_mul(float *out, const float *a, const float *b)
{
    float p[16] = {0};
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 4; r++)
            for (int k = 0; k < 4; k++) p[c * 4 + r] += a[k * 4 + r] * b[c * 4 + k];
    memcpy(out, p, sizeof(p));
}

static int fg_invert(float *out, const float *m)
{
    float rows[4][8] = {{0}};
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) rows[r][c] = m[c * 4 + r];
        rows[r][r + 4] = 1.0f;
    }
    for (int c = 0; c < 4; c++) {
        int pivot = c;
        for (int r = c + 1; r < 4; r++) if (fabsf(rows[r][c]) > fabsf(rows[pivot][c])) pivot = r;
        if (fabsf(rows[pivot][c]) < 1e-8f) return 0;
        for (int i = 0; i < 8; i++) { float t = rows[c][i]; rows[c][i] = rows[pivot][i]; rows[pivot][i] = t; }
        float s = rows[c][c];
        for (int i = 0; i < 8; i++) rows[c][i] /= s;
        for (int r = 0; r < 4; r++) if (r != c) {
            float f = rows[r][c];
            for (int i = 0; i < 8; i++) rows[r][i] -= f * rows[c][i];
        }
    }
    for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) out[c * 4 + r] = rows[r][c + 4];
    return 1;
}

static void fg_transpose_to_rowmajor(float dst[16], const float src[16])
{
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++) dst[r * 4 + c] = src[c * 4 + r];
}

// ----------------------------------------------------------------------------------------
// Public API

static int fg_ngx_load(void)
{
    const struct { void **function; const char *name; } wanted[] = {
        {(void **)&fg_ngxRequiredExtensions, "NVSDK_NGX_VULKAN_RequiredExtensions"},
        {(void **)&fg_ngxInit, "NVSDK_NGX_VULKAN_Init_ProjectID_Ext"},
        {(void **)&fg_ngxShutdown1, "NVSDK_NGX_VULKAN_Shutdown1"},
        {(void **)&fg_ngxGetCapabilityParameters, "NVSDK_NGX_VULKAN_GetCapabilityParameters"},
        {(void **)&fg_ngxAllocateParameters, "NVSDK_NGX_VULKAN_AllocateParameters"},
        {(void **)&fg_ngxDestroyParameters, "NVSDK_NGX_VULKAN_DestroyParameters"},
        {(void **)&fg_ngxCreateFeature1, "NVSDK_NGX_VULKAN_CreateFeature1"},
        {(void **)&fg_ngxEvaluateFeature, "NVSDK_NGX_VULKAN_EvaluateFeature"},
        {(void **)&fg_ngxReleaseFeature, "NVSDK_NGX_VULKAN_ReleaseFeature"}};
    fg_ngxLib = dlopen("libnvidia-ngx.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!fg_ngxLib) { FG_LOG("framegen: no NVIDIA NGX library, no generated frames"); return 0; }
    for (unsigned i = 0; i < sizeof wanted / sizeof *wanted; i++)
        if (!(*wanted[i].function = dlsym(fg_ngxLib, wanted[i].name))) { FG_LOG("framegen: missing %s", wanted[i].name); return 0; }
    return 1;
}

static void fg_wide(wchar_t *to, size_t room, const char *from)
{
    const unsigned char *at = (const unsigned char *)from;
    while (*at && room-- > 1) {
        int more = *at < 0xC0 ? 0 : *at < 0xE0 ? 1 : *at < 0xF0 ? 2 : 3;
        wchar_t letter = more ? *at & (0x3F >> more) : *at;
        for (at++; more-- && (*at & 0xC0) == 0x80; at++) letter = letter << 6 | (*at & 0x3F);
        *to++ = letter;
    }
    *to = 0;
}

// Tells how many pictures can be generated; stays at none when anything is missing.
static void fg_ngx_start(const char *directory)
{
    static wchar_t wide[4096];
    static const wchar_t *paths[] = {wide};
    fg_wide(wide, 4096, directory);
    NVSDK_NGX_FeatureCommonInfo info = {0};
    info.PathListInfo.Path = paths;
    info.PathListInfo.Length = 1;
    info.LoggingInfo.LoggingCallback = fg_ngx_log;
    info.LoggingInfo.MinimumLoggingLevel = NVSDK_NGX_LOGGING_LEVEL_ON;
    NVSDK_NGX_Result result = fg_ngxInit("5b0e4a5c-41d7-4c0e-9f37-8a6d2c71e9b4", NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0", wide,
                                         fg_instance, fg_phys, fg_device, hf_vkGetInstanceProcAddr, hf_vkGetDeviceProcAddr,
                                         NVSDK_NGX_Version_API, &info);
    if (NVSDK_NGX_FAILED(result)) { FG_LOG("framegen: NGX does not start (0x%x)", (unsigned)result); return; }
    fg_ngxReady = 1;
    NVSDK_NGX_Parameter *can = NULL;
    if (NVSDK_NGX_FAILED(fg_ngxGetCapabilityParameters(&can)) || !can) return;
    int available = 0, oldDriver = 0, reason = 0;
    unsigned most = 1;
    fg_ngx_get_i(can, NVSDK_NGX_Parameter_FrameGeneration_Available, &available);
    fg_ngx_get_i(can, NVSDK_NGX_Parameter_FrameGeneration_NeedsUpdatedDriver, &oldDriver);
    fg_ngx_get_i(can, NVSDK_NGX_Parameter_FrameGeneration_FeatureInitResult, &reason);
    fg_ngx_get_ui(can, NVSDK_NGX_DLSSG_Parameter_MultiFrameCountMax, &most);
    fg_ngxDestroyParameters(can);
    FG_LOG("framegen: DLSS-G available=%d oldDriver=%d reason=0x%x most=%u", available, oldDriver, (unsigned)reason, most);
    if (available && !NVSDK_NGX_FAILED(fg_ngxAllocateParameters(&fg_params)) && fg_params)
        fg_maxGenerated = most < 1 ? 1 : most > FG_MAX_GENERATED ? FG_MAX_GENERATED : (int)most;
}

static int hf_init(HfLog log, HfGetProc getProc, const char *runtimeDirectory, void *window)
{
    if (fg_initialized) return fg_ready && fg_sdlWindow == window;
    fg_initialized = 1;
    fg_logger = log;
    fg_sdlWindow = window;
    if (!window || !runtimeDirectory) return 0;

    // The window belongs to the game's own SDL3.
    void *sdl = dlopen("libSDL3.horizon-original.so", RTLD_NOW | RTLD_NOLOAD);
    if (!sdl) sdl = RTLD_DEFAULT;
    fg_sdl_get_props = dlsym(sdl, "SDL_GetWindowProperties");
    fg_sdl_get_ptr_prop = dlsym(sdl, "SDL_GetPointerProperty");
    fg_sdl_get_num_prop = dlsym(sdl, "SDL_GetNumberProperty");
    fg_sdl_get_flags = dlsym(sdl, "SDL_GetWindowFlags");
    fg_sdl_get_size = dlsym(sdl, "SDL_GetWindowSize");
    if (!fg_sdl_get_props || !fg_sdl_get_ptr_prop || !fg_sdl_get_num_prop) {
        snprintf(fg_statusText, sizeof(fg_statusText), "SDL3 window properties unavailable");
        FG_LOG("framegen: %s", fg_statusText);
        return 0;
    }

    uint32_t props = fg_sdl_get_props(window);
    void *wlDisplay = fg_sdl_get_ptr_prop(props, "SDL.window.wayland.display", NULL);
    void *wlSurface = fg_sdl_get_ptr_prop(props, "SDL.window.wayland.surface", NULL);
    void *x11Display = fg_sdl_get_ptr_prop(props, "SDL.window.x11.display", NULL);
    unsigned long x11Window = (unsigned long)fg_sdl_get_num_prop(props, "SDL.window.x11.window", 0);

    if (wlDisplay && wlSurface) {
        if (!fg_wayland_init(wlDisplay, wlSurface)) {
            snprintf(fg_statusText, sizeof(fg_statusText), "Wayland subsurface setup failed");
            return 0;
        }
    } else if (x11Display && x11Window) {
        if (!fg_x11_init(x11Display, x11Window)) {
            snprintf(fg_statusText, sizeof(fg_statusText), "X11 overlay setup failed");
            return 0;
        }
    } else {
        snprintf(fg_statusText, sizeof(fg_statusText), "Unsupported SDL3 video backend");
        FG_LOG("framegen: %s", fg_statusText);
        return 0;
    }

#define HF_GL_LOAD(ret, name, args) \
    hf_gl##name = (ret (*) args)getProc("gl" #name); \
    if (!hf_gl##name) { snprintf(fg_statusText, sizeof(fg_statusText), "Missing gl%s", #name); return 0; }
    HF_GL_FUNCS(HF_GL_LOAD)
#undef HF_GL_LOAD

    fg_vkLib = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!fg_vkLib) {
        snprintf(fg_statusText, sizeof(fg_statusText), "Vulkan is missing");
        return 0;
    }
    hf_vkGetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)dlsym(fg_vkLib, "vkGetInstanceProcAddr");
    if (!hf_vkGetInstanceProcAddr) return 0;
    hf_vkCreateInstance = (PFN_vkCreateInstance)hf_vkGetInstanceProcAddr(NULL, "vkCreateInstance");

    // Reflex works without the generator.
    unsigned nNgxInst = 0, nNgxDev = 0;
    const char **ngxInstExts = NULL, **ngxDevExts = NULL;
    int ngx = fg_ngx_load() && !NVSDK_NGX_FAILED(fg_ngxRequiredExtensions(&nNgxInst, &ngxInstExts, &nNgxDev, &ngxDevExts));
    if (!ngx) nNgxInst = nNgxDev = 0;

    const char *instExts[32];
    uint32_t nInstExts = 0;
    const char *baseInst[] = {
        VK_KHR_SURFACE_EXTENSION_NAME,
        fg_backend == 1 ? VK_KHR_WAYLAND_SURFACE_EXTENSION_NAME : VK_KHR_XLIB_SURFACE_EXTENSION_NAME,
        VK_KHR_EXTERNAL_MEMORY_CAPABILITIES_EXTENSION_NAME,
        VK_KHR_EXTERNAL_SEMAPHORE_CAPABILITIES_EXTENSION_NAME
    };
    for (unsigned i = 0; i < 4; i++) instExts[nInstExts++] = baseInst[i];
    for (unsigned i = 0; i < nNgxInst && nInstExts < 32; i++) {
        int dup = 0;
        for (uint32_t j = 0; j < nInstExts; j++) if (!strcmp(instExts[j], ngxInstExts[i])) dup = 1;
        if (!dup) instExts[nInstExts++] = ngxInstExts[i];
    }

    VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "Hytale Horizon";
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ici = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    ici.enabledExtensionCount = nInstExts;
    ici.ppEnabledExtensionNames = instExts;
    if (!fg_vk_ok(hf_vkCreateInstance(&ici, NULL, &fg_instance), "create Vulkan instance")) return 0;

#define VK_LOAD_I(n) hf_##n = (PFN_##n)hf_vkGetInstanceProcAddr(fg_instance, #n);
    HF_VK_FUNCS(VK_LOAD_I)
#undef VK_LOAD_I
    hf_vkCreateWaylandSurfaceKHR = (PFN_vkCreateWaylandSurfaceKHR)hf_vkGetInstanceProcAddr(fg_instance, "vkCreateWaylandSurfaceKHR");
    hf_vkCreateXlibSurfaceKHR = (PFN_vkCreateXlibSurfaceKHR)hf_vkGetInstanceProcAddr(fg_instance, "vkCreateXlibSurfaceKHR");

    if (fg_backend == 1) {
        if (!hf_vkCreateWaylandSurfaceKHR) { snprintf(fg_statusText, sizeof(fg_statusText), "vkCreateWaylandSurfaceKHR missing"); return 0; }
        VkWaylandSurfaceCreateInfoKHR sci = {VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR};
        sci.display = fg_wlDisplay; sci.surface = fg_wlSurface;
        if (!fg_vk_ok(hf_vkCreateWaylandSurfaceKHR(fg_instance, &sci, NULL, &fg_surface), "create Wayland Vulkan surface")) return 0;
    } else {
        if (!hf_vkCreateXlibSurfaceKHR) { snprintf(fg_statusText, sizeof(fg_statusText), "vkCreateXlibSurfaceKHR missing"); return 0; }
        VkXlibSurfaceCreateInfoKHR sci = {VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR};
        sci.dpy = fg_x11Display; sci.window = fg_x11Child;
        if (!fg_vk_ok(hf_vkCreateXlibSurfaceKHR(fg_instance, &sci, NULL, &fg_surface), "create Xlib Vulkan surface")) return 0;
    }

    uint32_t np = 8; VkPhysicalDevice physList[8];
    if (!fg_vk_ok(hf_vkEnumeratePhysicalDevices(fg_instance, &np, physList), "enumerate GPUs")) return 0;
    unsigned char glUuid[VK_UUID_SIZE] = {0};
    hf_glGetUnsignedBytei_vEXT(GL_DEVICE_UUID_EXT, 0, glUuid);
    for (uint32_t i = 0; i < np; i++) {
        VkPhysicalDeviceIDProperties idp = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
        VkPhysicalDeviceProperties2 p2 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &idp};
        hf_vkGetPhysicalDeviceProperties2(physList[i], &p2);
        if (p2.properties.vendorID == 0x10DE && !memcmp(idp.deviceUUID, glUuid, VK_UUID_SIZE)) {
            fg_phys = physList[i];
            FG_LOG("framegen: GPU %s (matched GL UUID)", p2.properties.deviceName);
            break;
        }
    }
    if (!fg_phys) { snprintf(fg_statusText, sizeof(fg_statusText), "No NVIDIA GPU matching GL context"); return 0; }

    uint32_t nqf = 32; VkQueueFamilyProperties qf[32];
    hf_vkGetPhysicalDeviceQueueFamilyProperties(fg_phys, &nqf, qf);
    fg_queueFamily = UINT32_MAX;
    uint32_t qCount = 1;
    for (uint32_t i = 0; i < nqf; i++) {
        VkBool32 sup = VK_FALSE;
        hf_vkGetPhysicalDeviceSurfaceSupportKHR(fg_phys, i, fg_surface, &sup);
        if (sup && (qf[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) == (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) {
            fg_queueFamily = i;
            qCount = qf[i].queueCount >= 2 ? 2 : 1;
            break;
        }
    }
    if (fg_queueFamily == UINT32_MAX) { snprintf(fg_statusText, sizeof(fg_statusText), "No graphics/present queue"); return 0; }
    fg_sharedQueue = (qCount < 2);

    uint32_t nAvail = 0;
    hf_vkEnumerateDeviceExtensionProperties(fg_phys, NULL, &nAvail, NULL);
    VkExtensionProperties *avail = (VkExtensionProperties *)calloc(nAvail, sizeof(*avail));
    if (!avail) return 0;
    hf_vkEnumerateDeviceExtensionProperties(fg_phys, NULL, &nAvail, avail);

    const char *devExts[64];
    uint32_t nDevExts = 0;
    const char *reqDev[] = {
        VK_KHR_SWAPCHAIN_EXTENSION_NAME,
        VK_KHR_EXTERNAL_MEMORY_EXTENSION_NAME,
        VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME,
        VK_KHR_EXTERNAL_SEMAPHORE_EXTENSION_NAME,
        VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME,
        "VK_NVX_binary_import",
        "VK_NVX_image_view_handle",
        "VK_KHR_push_descriptor",
        VK_NV_LOW_LATENCY_2_EXTENSION_NAME,
        VK_KHR_PRESENT_ID_EXTENSION_NAME
    };
    for (unsigned i = 0; i < sizeof(reqDev) / sizeof(*reqDev) && nDevExts < 64; i++) {
        int ok = 0;
        for (uint32_t j = 0; j < nAvail; j++) if (!strcmp(avail[j].extensionName, reqDev[i])) { ok = 1; break; }
        if (ok && i == 9) fg_presentIds = 1;
        if (ok) devExts[nDevExts++] = reqDev[i];
        else if (i < 5) { free(avail); snprintf(fg_statusText, sizeof(fg_statusText), "Missing %s", reqDev[i]); return 0; }
    }
    for (unsigned i = 0; i < nNgxDev && nDevExts < 64; i++) {
        int ok = 0, dup = 0;
        for (uint32_t j = 0; j < nAvail; j++) if (!strcmp(avail[j].extensionName, ngxDevExts[i])) { ok = 1; break; }
        for (uint32_t j = 0; j < nDevExts; j++) if (!strcmp(devExts[j], ngxDevExts[i])) { dup = 1; break; }
        if (ok && !dup) devExts[nDevExts++] = ngxDevExts[i];
    }
    free(avail);

    VkPhysicalDevicePresentIdFeaturesKHR ids = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR};
    VkPhysicalDeviceVulkan13Features f13 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, fg_presentIds ? &ids : NULL};
    VkPhysicalDeviceVulkan12Features f12 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &f13};
    VkPhysicalDeviceVulkan11Features f11 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &f12};
    VkPhysicalDeviceFeatures2 f2 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f11};
    hf_vkGetPhysicalDeviceFeatures2(fg_phys, &f2);
    if (!ids.presentId) fg_presentIds = 0;
    f2.features.robustBufferAccess = VK_FALSE;
    f13.robustImageAccess = VK_FALSE;

    float prios[2] = {1.0f, 1.0f};
    VkDeviceQueueCreateInfo qci = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = fg_queueFamily; qci.queueCount = qCount; qci.pQueuePriorities = prios;
    VkDeviceCreateInfo dci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f2};
    dci.queueCreateInfoCount = 1; dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = nDevExts; dci.ppEnabledExtensionNames = devExts;
    if (!fg_vk_ok(hf_vkCreateDevice(fg_phys, &dci, NULL, &fg_device), "create Vulkan device")) return 0;

#define VK_LOAD_D(n) { PFN_vkVoidFunction fn = hf_vkGetDeviceProcAddr(fg_device, #n); if (fn) hf_##n = (PFN_##n)fn; }
    HF_VK_FUNCS(VK_LOAD_D)
#undef VK_LOAD_D

    hf_vkGetDeviceQueue(fg_device, fg_queueFamily, 0, &fg_queue);
    hf_vkGetDeviceQueue(fg_device, fg_queueFamily, qCount >= 2 ? 1 : 0, &fg_presentQueue);
    hf_vkGetPhysicalDeviceMemoryProperties(fg_phys, &fg_memProps);

    if (ngx) fg_ngx_start(runtimeDirectory);

    // Command pools, fences, and semaphores.
    VkCommandPoolCreateInfo pci = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pci.queueFamilyIndex = fg_queueFamily;
    if (!fg_vk_ok(hf_vkCreateCommandPool(fg_device, &pci, NULL, &fg_evalPool), "create eval pool") ||
        !fg_vk_ok(hf_vkCreateCommandPool(fg_device, &pci, NULL, &fg_dispPool), "create display pool")) return 0;

    VkCommandBufferAllocateInfo cai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; cai.commandBufferCount = 1;
    for (int s = 0; s < FG_SETS; s++) {
        cai.commandPool = fg_evalPool;
        if (!fg_vk_ok(hf_vkAllocateCommandBuffers(fg_device, &cai, &fg_sets[s].evalCmd), "alloc eval cmd")) return 0;
        VkFenceCreateInfo fci = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        if (!fg_vk_ok(hf_vkCreateFence(fg_device, &fci, NULL, &fg_sets[s].evalFence), "create eval fence")) return 0;
        VkSemaphoreCreateInfo sci = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        if (!fg_vk_ok(hf_vkCreateSemaphore(fg_device, &sci, NULL, &fg_sets[s].readySem), "create ready sem")) return 0;
    }
    cai.commandPool = fg_dispPool;
    if (!fg_vk_ok(hf_vkAllocateCommandBuffers(fg_device, &cai, &fg_dispCmd), "alloc disp cmd")) return 0;
    VkFenceCreateInfo dfci = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    dfci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    if (!fg_vk_ok(hf_vkCreateFence(fg_device, &dfci, NULL, &fg_dispFence), "create disp fence")) return 0;
    VkSemaphoreCreateInfo asci = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    if (!fg_vk_ok(hf_vkCreateSemaphore(fg_device, &asci, NULL, &fg_acquireSem), "create acquire sem")) return 0;

    if (hf_vkSetLatencySleepModeNV && hf_vkLatencySleepNV && hf_vkSetLatencyMarkerNV && hf_vkWaitSemaphores) {
        VkSemaphoreTypeCreateInfo tci = {VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
        tci.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
        tci.initialValue = 0;
        VkSemaphoreCreateInfo rsci = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &tci};
        if (hf_vkCreateSemaphore(fg_device, &rsci, NULL, &fg_reflexSem) == VK_SUCCESS) {
            fg_reflexReady = 1;
            FG_LOG("framegen: NVIDIA Reflex (VK_NV_low_latency2) ready");
        }
    }

    if (!fg_shared_semaphore(&fg_glReady, &fg_glReadyName) ||
        !fg_shared_semaphore(&fg_vkReady, &fg_vkReadyName) ||
        !fg_create_pass()) return 0;

    fg_ready = 1;
    if (!fg_reflexReady && !fg_maxGenerated) {
        snprintf(fg_statusText, sizeof(fg_statusText), "Neither Reflex nor frame generation on this machine");
        fg_ready = 0;
        return 0;
    }
    FG_LOG("framegen: ready, up to %dx, Reflex %s, frame numbers %s", fg_maxGenerated + 1, fg_reflexReady ? "yes" : "no",
           fg_presentIds ? "yes" : "no");
    return 1;
}

static void fg_reflex_mode(void)
{
    if (!fg_reflexReady || !fg_swapchain) return;
    const VkLatencySleepModeInfoNV mode = {VK_STRUCTURE_TYPE_LATENCY_SLEEP_MODE_INFO_NV, NULL,
                                           fg_reflex != HF_REFLEX_OFF, fg_reflex == HF_REFLEX_BOOST, fg_intervalUs};
    VkResult result = hf_vkSetLatencySleepModeNV(fg_device, fg_swapchain, &mode);
    if (result == VK_SUCCESS) return;
    FG_LOG("framegen: Reflex refused (%d)", (int)result);
    fg_reflexReady = 0;
}

static int hf_configure(int renderWidth, int renderHeight, int outputWidth, int outputHeight, int generated, int reflex, unsigned intervalUs)
{
    if (!fg_ready || renderWidth < 32 || renderHeight < 32 || outputWidth < 512 || outputHeight < 512) return 0;
    if (generated > fg_maxGenerated) generated = fg_maxGenerated;
    if (generated && reflex == HF_REFLEX_OFF) reflex = HF_REFLEX_ON; // NVIDIA asks for it with frame generation
    int mode = reflex != fg_reflex || intervalUs != fg_intervalUs;
    fg_reflex = reflex;
    fg_intervalUs = intervalUs;
    if (fg_swapchain && !fg_dispSwapLost && renderWidth == fg_renderW && renderHeight == fg_renderH &&
        outputWidth == fg_outputW && outputHeight == fg_outputH && generated == fg_generated) {
        if (mode) fg_reflex_mode();
        return 1;
    }

    fg_release_sized();
    fg_wayland_update_scale(outputWidth);
    fg_x11_resize(outputWidth, outputHeight, 1);

    VkSurfaceCapabilitiesKHR caps;
    if (!fg_vk_ok(hf_vkGetPhysicalDeviceSurfaceCapabilitiesKHR(fg_phys, fg_surface, &caps), "surface capabilities")) return 0;
    uint32_t nFmt = 0;
    hf_vkGetPhysicalDeviceSurfaceFormatsKHR(fg_phys, fg_surface, &nFmt, NULL);
    VkSurfaceFormatKHR fmts[32];
    if (nFmt > 32) nFmt = 32;
    hf_vkGetPhysicalDeviceSurfaceFormatsKHR(fg_phys, fg_surface, &nFmt, fmts);
    VkSurfaceFormatKHR chosen = {VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};
    for (uint32_t i = 0; i < nFmt; i++) {
        if ((fmts[i].format == VK_FORMAT_B8G8R8A8_UNORM || fmts[i].format == VK_FORMAT_R8G8B8A8_UNORM) &&
            fmts[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) { chosen = fmts[i]; break; }
    }
    fg_swapFormat = chosen.format;

    uint32_t nModes = 0;
    hf_vkGetPhysicalDeviceSurfacePresentModesKHR(fg_phys, fg_surface, &nModes, NULL);
    VkPresentModeKHR modes[16];
    if (nModes > 16) nModes = 16;
    hf_vkGetPhysicalDeviceSurfacePresentModesKHR(fg_phys, fg_surface, &nModes, modes);
    // Prefer MAILBOX (tear-free, non-blocking for paced display thread), then IMMEDIATE, then FIFO.
    VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
    for (uint32_t i = 0; i < nModes; i++) if (modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR) presentMode = VK_PRESENT_MODE_IMMEDIATE_KHR;
    for (uint32_t i = 0; i < nModes; i++) if (modes[i] == VK_PRESENT_MODE_MAILBOX_KHR) { presentMode = VK_PRESENT_MODE_MAILBOX_KHR; break; }

    uint32_t imgCount = caps.minImageCount + 2;
    if (imgCount < 4) imgCount = 4;
    if (caps.maxImageCount > 0 && imgCount > caps.maxImageCount) imgCount = caps.maxImageCount;
    if (imgCount > FG_MAX_SWAP_IMAGES) imgCount = FG_MAX_SWAP_IMAGES;

    VkSwapchainLatencyCreateInfoNV latCreate = {VK_STRUCTURE_TYPE_SWAPCHAIN_LATENCY_CREATE_INFO_NV};
    latCreate.latencyModeEnable = VK_TRUE;
    VkSwapchainCreateInfoKHR sci = {VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR, fg_reflexReady ? &latCreate : NULL};
    sci.surface = fg_surface;
    sci.minImageCount = imgCount;
    sci.imageFormat = chosen.format;
    sci.imageColorSpace = chosen.colorSpace;
    sci.imageExtent.width = (uint32_t)outputWidth;
    sci.imageExtent.height = (uint32_t)outputHeight;
    sci.imageArrayLayers = 1;
    sci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    sci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    sci.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : caps.currentTransform;
    sci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if (!(caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)) sci.compositeAlpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    sci.presentMode = presentMode;
    sci.clipped = VK_TRUE;
    if (!fg_vk_ok(hf_vkCreateSwapchainKHR(fg_device, &sci, NULL, &fg_swapchain), "create FG swapchain")) return 0;
    fg_reflex_mode();

    fg_swapCount = FG_MAX_SWAP_IMAGES;
    if (!fg_vk_ok(hf_vkGetSwapchainImagesKHR(fg_device, fg_swapchain, &fg_swapCount, fg_swapImages), "get swapchain images")) {
        fg_release_sized(); return 0;
    }
    for (uint32_t i = 0; i < fg_swapCount; i++) {
        VkSemaphoreCreateInfo sinfo = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        if (!fg_vk_ok(hf_vkCreateSemaphore(fg_device, &sinfo, NULL, &fg_presentSems[i]), "create present sem")) {
            fg_release_sized(); return 0;
        }
    }

    const struct { int image, width, height; VkFormat format; GLenum shared; } wanted[] = {
        {FG_IMG_BACKBUFFER, outputWidth, outputHeight, VK_FORMAT_R8G8B8A8_UNORM, GL_RGBA8},
        {FG_IMG_BACKBUFFER_TOP, outputWidth, outputHeight, fg_swapFormat, 0},
        {FG_IMG_HUDLESS, outputWidth, outputHeight, VK_FORMAT_R8G8B8A8_UNORM, GL_RGBA8},
        {FG_IMG_HUDLESS_TOP, outputWidth, outputHeight, fg_swapFormat, 0},
        {FG_IMG_DEPTH, renderWidth, renderHeight, VK_FORMAT_R32_SFLOAT, GL_R32F},
        {FG_IMG_MOTION, renderWidth, renderHeight, VK_FORMAT_R16G16_SFLOAT, GL_RG16F}};
    for (int i = 0; i < (generated ? 6 : 2); i++)
        if (!fg_create_image(&fg_images[wanted[i].image], wanted[i].width, wanted[i].height, wanted[i].format, wanted[i].shared)) {
            fg_release_sized(); return 0;
        }
    for (int s = 0; s < FG_SETS; s++) {
        if (!fg_create_image(&fg_sets[s].real, outputWidth, outputHeight, fg_swapFormat, 0)) { fg_release_sized(); return 0; }
        for (int k = 0; k < generated; k++) {
            if (!fg_create_image(&fg_sets[s].interp[k], outputWidth, outputHeight, fg_swapFormat, 0)) { fg_release_sized(); return 0; }
        }
    }

    if (!fg_transition_all_general()) { fg_release_sized(); return 0; }

    fg_renderW = renderWidth; fg_renderH = renderHeight;
    fg_outputW = outputWidth; fg_outputH = outputHeight;
    fg_generated = generated;
    fg_dispStop = fg_dispHead = fg_dispTail = fg_dispCount = 0;
    if (pthread_create(&fg_dispThread, NULL, fg_display_main, NULL) != 0) {
        fg_release_sized(); return 0;
    }
    fg_dispThreadRunning = 1;
    FG_LOG("framegen: %dx%d -> %dx%d, %d generated (%u images, format %u, mode %u)",
           renderWidth, renderHeight, outputWidth, outputHeight, generated, fg_swapCount, (unsigned)fg_swapFormat, (unsigned)presentMode);
    return 1;
}

// What the generator is told about the camera, from the scenes of two frames.
static void fg_camera_of(const float *scene, const float *previous, int width, int height)
{
    float projection[16], last[16], flip[16], move[16], now[16], before[16], back[16];
    fg_camera.valid = 0;
    memcpy(projection, scene + 48, sizeof projection);
    memcpy(last, previous + 48, sizeof last);
    projection[8] = projection[9] = last[8] = last[9] = 0; // no jitter
    fg_identity(flip); // OpenGL's clip space to Vulkan's
    flip[5] = -1;
    flip[10] = flip[14] = 0.5f;
    fg_mul(projection, flip, projection);
    fg_mul(last, flip, last);
    fg_mul(now, projection, scene + 32);
    fg_mul(before, last, previous + 32);
    fg_identity(move); // positions are relative to the camera
    for (int axis = 0; axis < 3; axis++) move[12 + axis] = scene[132 + axis] - previous[132 + axis];
    float toView[16], fromPrevious[16];
    if (!fg_invert(back, now) || !fg_invert(toView, projection)) return;
    fg_mul(fg_camera.toPrevious, move, back);
    fg_mul(fg_camera.toPrevious, before, fg_camera.toPrevious);
    if (!fg_invert(fromPrevious, fg_camera.toPrevious)) return;
    fg_transpose_to_rowmajor(fg_camera.viewToClip, projection);
    fg_transpose_to_rowmajor(fg_camera.clipToView, toView);
    fg_transpose_to_rowmajor(fg_camera.clipToPrevious, fg_camera.toPrevious);
    fg_transpose_to_rowmajor(fg_camera.previousToClip, fromPrevious);
    fg_identity(fg_camera.lens);
    memcpy(fg_camera.position, scene + 132, 3 * sizeof(float));
    memcpy(fg_camera.axes, scene + 80, 12 * sizeof(float));
    fg_camera.near = scene[144];
    fg_camera.far = scene[145];
    fg_camera.fov = 2 * atanf(1 / fabsf(projection[5]));
    fg_camera.aspect = (float)width / (float)height;
    fg_camera.valid = isfinite(fg_camera.near) && fg_camera.near > 0 && fg_camera.far > fg_camera.near;
}

static int hf_inputs(unsigned depth, unsigned horizon, const float *scene, const float *previous)
{
    fg_inputsCaptured = 0;
    if (!fg_swapchain || !fg_generated || !depth) return 0;
    fg_camera_of(scene, previous, fg_renderW, fg_renderH);
    if (!fg_camera.valid) return 0;
    fg_reclaim();
    enum { PROGRAM, ARRAY, UNIT, TARGET, STATES };
    static const GLenum names[STATES] = {0x8b8d, 0x85b5, 0x84e0, 0x8ca6};
    static const GLenum switches[] = {GL_BLEND, GL_DEPTH_TEST, GL_SCISSOR_TEST, GL_CULL_FACE, GL_STENCIL_TEST, 0x8db9};
    enum { SWITCHES = sizeof switches / sizeof *switches };
    GLint state[STATES], viewport[4], texture[2], sampler[2];
    GLboolean on[SWITCHES], mask[4];
    for (int i = 0; i < STATES; i++) hf_glGetIntegerv(names[i], &state[i]);
    hf_glGetIntegerv(GL_VIEWPORT, viewport);
    hf_glGetBooleanv(0x0c23, mask);
    for (int i = 0; i < SWITCHES; i++)
        if ((on[i] = hf_glIsEnabled(switches[i]))) hf_glDisable(switches[i]);
    for (GLuint i = 0; i < 2; i++) {
        hf_glActiveTexture(0x84c0 + i);
        hf_glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture[i]);
        hf_glGetIntegerv(0x8919, &sampler[i]);
        hf_glBindSampler(i, 0);
        hf_glBindTexture(GL_TEXTURE_2D, i ? horizon : depth);
    }
    static const GLenum targets[] = {0x8ce0, 0x8ce1};
    hf_glBindFramebuffer(0x8ca9, fg_passFbo);
    hf_glFramebufferTexture2D(0x8ca9, targets[0], GL_TEXTURE_2D, fg_images[FG_IMG_DEPTH].texture, 0);
    hf_glFramebufferTexture2D(0x8ca9, targets[1], GL_TEXTURE_2D, fg_images[FG_IMG_MOTION].texture, 0);
    hf_glDrawBuffers(2, targets);
    hf_glColorMask(1, 1, 1, 1);
    hf_glUseProgram(fg_passProgram);
#define FG_UNIFORM(name) hf_glGetUniformLocation(fg_passProgram, name)
    hf_glUniform1i(FG_UNIFORM("sceneDepth"), 0);
    hf_glUniform1i(FG_UNIFORM("horizon"), 1);
    hf_glUniform1i(FG_UNIFORM("hasHorizon"), horizon != 0);
    hf_glUniform1f(FG_UNIFORM("farPlane"), fg_camera.far);
    hf_glUniform2f(FG_UNIFORM("projection"), scene[58], scene[62]);
    hf_glUniformMatrix4fv(FG_UNIFORM("toPrevious"), 1, 0, fg_camera.toPrevious);
#undef FG_UNIFORM
    hf_glBindVertexArray(fg_passVao);
    hf_glViewport(0, 0, fg_renderW, fg_renderH);
    hf_glDrawArrays(GL_TRIANGLES, 0, 3);
    hf_glBindVertexArray((GLuint)state[ARRAY]);
    hf_glUseProgram((GLuint)state[PROGRAM]);
    hf_glBindFramebuffer(0x8ca9, (GLuint)state[TARGET]);
    hf_glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    hf_glColorMask(mask[0], mask[1], mask[2], mask[3]);
    for (GLuint i = 0; i < 2; i++) {
        hf_glActiveTexture(0x84c0 + i);
        hf_glBindTexture(GL_TEXTURE_2D, (GLuint)texture[i]);
        hf_glBindSampler(i, (GLuint)sampler[i]);
    }
    hf_glActiveTexture((GLenum)state[UNIT]);
    for (int i = 0; i < SWITCHES; i++)
        if (on[i]) hf_glEnable(switches[i]);
    fg_inputsCaptured = 1;
    fg_hudCaptured = 0;
    return 1;
}

static void fg_capture_window(const FgImage *im)
{
    GLint oldRead = 0, oldDraw = 0, oldReadBuf = 0;
    hf_glGetIntegerv(0x8caa, &oldRead); hf_glGetIntegerv(0x8ca6, &oldDraw);
    hf_glBindFramebuffer(0x8ca8, 0);
    hf_glGetIntegerv(GL_READ_BUFFER, &oldReadBuf);
    hf_glReadBuffer(GL_BACK);
    hf_glBindFramebuffer(0x8ca9, fg_copyFbo);
    hf_glFramebufferTexture2D(0x8ca9, 0x8ce0, GL_TEXTURE_2D, im->texture, 0);
    GLboolean sc = hf_glIsEnabled(GL_SCISSOR_TEST), sr = hf_glIsEnabled(0x8db9);
    hf_glDisable(GL_SCISSOR_TEST); hf_glDisable(0x8db9);
    hf_glBlitFramebuffer(0, 0, fg_outputW, fg_outputH, 0, 0, fg_outputW, fg_outputH, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    if (sc) hf_glEnable(GL_SCISSOR_TEST);
    if (sr) hf_glEnable(0x8db9);
    hf_glBindFramebuffer(0x8ca9, (GLuint)oldDraw);
    hf_glReadBuffer((GLenum)oldReadBuf);
    hf_glBindFramebuffer(0x8ca8, (GLuint)oldRead);
}


static int hf_hudless(void)
{
    if (!fg_inputsCaptured || fg_hudCaptured) return 0;
    fg_reclaim();
    fg_capture_window(&fg_images[FG_IMG_HUDLESS]);
    return fg_hudCaptured = 1;
}

static void hf_render_begins(void)
{
    if (!fg_swapchain || fg_rendering) return;
    fg_rendering = 1;
    fg_reflex_marker(fg_reflexId, VK_LATENCY_MARKER_SIMULATION_END_NV);
    fg_reflex_marker(fg_reflexId, VK_LATENCY_MARKER_RENDERSUBMIT_START_NV);
}

static int hf_present(int reset)
{
    if (!fg_swapchain || fg_dispSwapLost) return 0;
    if (fg_sdl_get_flags && (fg_sdl_get_flags(fg_sdlWindow) & (0x8ULL | 0x40ULL))) return 0; // hidden or minimized
    int wantCount = fg_generated && fg_inputsCaptured && fg_hudCaptured ? fg_generated : 0;
    if (!wantCount) fg_skipped = 1;
    else if (fg_skipped) reset = 1, fg_skipped = 0; // the generator has missed frames
    hf_render_begins();
    uint64_t reflexId = fg_reflexId;

    // Acquire next output set (wait only if this set is still being displayed).
    int setIdx = (int)(fg_sequence & 1);
    FgSet *set = &fg_sets[setIdx];
    pthread_mutex_lock(&fg_dispMu);
    while (set->busy && !fg_dispStop) pthread_cond_wait(&fg_dispCv, &fg_dispMu);
    pthread_mutex_unlock(&fg_dispMu);
    if (fg_dispStop || fg_dispSwapLost) return 0;

    // Nothing may return between this signal and the submission that waits for it.
    fg_reclaim();
    fg_capture_window(&fg_images[FG_IMG_BACKBUFFER]);
    fg_gl_signal(fg_glReadyName, 0);
    hf_glFlush();

    hf_vkWaitForFences(fg_device, 1, &set->evalFence, VK_TRUE, UINT64_MAX);
    hf_vkResetFences(fg_device, 1, &set->evalFence);
    hf_vkResetCommandBuffer(set->evalCmd, 0);
    VkCommandBuffer cb = set->evalCmd;
    VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    hf_vkBeginCommandBuffer(cb, &bi);

    FgImage *shared[FG_IMG_COUNT];
    int sharedCount = fg_shared_images(shared);
    for (int i = 0; i < sharedCount; i++)
        fg_barrier(cb, shared[i]->image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_EXTERNAL, fg_queueFamily);

    // Flip OpenGL bottom-up color & HUD-less to Vulkan top-down, and snapshot real frame for display thread.
    fg_flip_blit(cb, fg_images[FG_IMG_BACKBUFFER].image, fg_images[FG_IMG_BACKBUFFER_TOP].image, fg_outputW, fg_outputH);
    if (wantCount) fg_flip_blit(cb, fg_images[FG_IMG_HUDLESS].image, fg_images[FG_IMG_HUDLESS_TOP].image, fg_outputW, fg_outputH);
    fg_barrier(cb, fg_images[FG_IMG_BACKBUFFER_TOP].image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED);
    if (wantCount) fg_barrier(cb, fg_images[FG_IMG_HUDLESS_TOP].image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED);
    fg_copy_img(cb, fg_images[FG_IMG_BACKBUFFER_TOP].image, set->real.image, fg_outputW, fg_outputH);

    // Lazily create the NGX DLSS-G feature for current sizes/format.
    if (wantCount && (!fg_feature || fg_featW != fg_outputW || fg_featH != fg_outputH ||
        fg_featRW != fg_renderW || fg_featRH != fg_renderH || fg_featFmt != fg_swapFormat)) {
        if (fg_feature) {
            pthread_mutex_lock(&fg_queueMu);
            hf_vkDeviceWaitIdle(fg_device);
            pthread_mutex_unlock(&fg_queueMu);
            fg_ngxReleaseFeature(fg_feature);
            fg_feature = NULL;
        }
        fg_ngx_set_ui(fg_params, NVSDK_NGX_Parameter_CreationNodeMask, 1);
        fg_ngx_set_ui(fg_params, NVSDK_NGX_Parameter_VisibilityNodeMask, 1);
        fg_ngx_set_ui(fg_params, NVSDK_NGX_DLSSG_Parameter_Width, (unsigned)fg_outputW);
        fg_ngx_set_ui(fg_params, NVSDK_NGX_DLSSG_Parameter_Height, (unsigned)fg_outputH);
        fg_ngx_set_ui(fg_params, NVSDK_NGX_DLSSG_Parameter_InternalWidth, (unsigned)fg_renderW);
        fg_ngx_set_ui(fg_params, NVSDK_NGX_DLSSG_Parameter_InternalHeight, (unsigned)fg_renderH);
        fg_ngx_set_ui(fg_params, NVSDK_NGX_DLSSG_Parameter_BackbufferFormat, (unsigned)fg_swapFormat);
        fg_ngx_set_ui(fg_params, NVSDK_NGX_DLSSG_Parameter_DynamicResolution, 0);
        fg_ngx_set_ui(fg_params, NVSDK_NGX_DLSSG_Parameter_UserInterfaceRecompositionEnabled, 0);
        NVSDK_NGX_Result cr = fg_ngxCreateFeature1(fg_device, cb, NVSDK_NGX_Feature_FrameGeneration, fg_params, &fg_feature);
        if (NVSDK_NGX_FAILED(cr) || !fg_feature) {
            fg_feature = NULL;
            snprintf(fg_statusText, sizeof(fg_statusText), "The generator does not start (0x%x)", (unsigned)cr);
            FG_LOG("framegen: %s", fg_statusText);
            wantCount = 0;
        } else {
            fg_featW = fg_outputW; fg_featH = fg_outputH;
            fg_featRW = fg_renderW; fg_featRH = fg_renderH;
            fg_featFmt = fg_swapFormat;
            reset = 1;
            FG_LOG("framegen: NGX DLSS-G feature created %dx%d (internal %dx%d)", fg_outputW, fg_outputH, fg_renderW, fg_renderH);
        }
    }

    int actualGenerated = 0;
    if (fg_feature && wantCount > 0) {
        NVSDK_NGX_Resource_VK backRes = fg_ngx_res(&fg_images[FG_IMG_BACKBUFFER_TOP], false);
        NVSDK_NGX_Resource_VK hudRes = fg_ngx_res(&fg_images[FG_IMG_HUDLESS_TOP], false);
        NVSDK_NGX_Resource_VK depthRes = fg_ngx_res(&fg_images[FG_IMG_DEPTH], false);
        NVSDK_NGX_Resource_VK mvecRes = fg_ngx_res(&fg_images[FG_IMG_MOTION], false);

        fg_ngx_set_ptr(fg_params, NVSDK_NGX_DLSSG_Parameter_Backbuffer, &backRes);
        fg_ngx_set_ptr(fg_params, NVSDK_NGX_DLSSG_Parameter_HUDLess, &hudRes);
        fg_ngx_set_ptr(fg_params, NVSDK_NGX_DLSSG_Parameter_Depth, &depthRes);
        fg_ngx_set_ptr(fg_params, NVSDK_NGX_DLSSG_Parameter_MVecs, &mvecRes);

        fg_ngx_set_ptr(fg_params, NVSDK_NGX_DLSSG_Parameter_CameraViewToClip, fg_camera.viewToClip);
        fg_ngx_set_ptr(fg_params, NVSDK_NGX_DLSSG_Parameter_ClipToCameraView, fg_camera.clipToView);
        fg_ngx_set_ptr(fg_params, NVSDK_NGX_DLSSG_Parameter_ClipToLensClip, fg_camera.lens);
        fg_ngx_set_ptr(fg_params, NVSDK_NGX_DLSSG_Parameter_ClipToPrevClip, fg_camera.clipToPrevious);
        fg_ngx_set_ptr(fg_params, NVSDK_NGX_DLSSG_Parameter_PrevClipToClip, fg_camera.previousToClip);

        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_JitterOffsetX, 0.0f);
        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_JitterOffsetY, 0.0f);
        // Direct NGX DLSS-G uses pixel-space motion vectors (scale 1.0, unlike Streamline's 1/res).
        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_MvecScaleX, 1.0f);
        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_MvecScaleY, 1.0f);
        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_CameraPinholeOffsetX, 0.0f);
        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_CameraPinholeOffsetY, 0.0f);
        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_CameraPosX, fg_camera.position[0]);
        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_CameraPosY, fg_camera.position[1]);
        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_CameraPosZ, fg_camera.position[2]);
        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_CameraRightX, fg_camera.axes[0]);
        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_CameraRightY, fg_camera.axes[1]);
        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_CameraRightZ, fg_camera.axes[2]);
        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_CameraUpX, fg_camera.axes[4]);
        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_CameraUpY, fg_camera.axes[5]);
        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_CameraUpZ, fg_camera.axes[6]);
        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_CameraFwdX, -fg_camera.axes[8]);
        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_CameraFwdY, -fg_camera.axes[9]);
        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_CameraFwdZ, -fg_camera.axes[10]);
        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_CameraNear, fg_camera.near);
        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_CameraFar, fg_camera.far);
        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_CameraFOV, fg_camera.fov);
        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_CameraAspectRatio, fg_camera.aspect);
        fg_ngx_set_i(fg_params, NVSDK_NGX_DLSSG_Parameter_ColorBuffersHDR, 0);
        fg_ngx_set_i(fg_params, NVSDK_NGX_DLSSG_Parameter_DepthInverted, 0);
        fg_ngx_set_i(fg_params, NVSDK_NGX_DLSSG_Parameter_CameraMotionIncluded, 1);
        fg_ngx_set_i(fg_params, NVSDK_NGX_DLSSG_Parameter_Reset, reset ? 1 : 0);
        fg_ngx_set_i(fg_params, NVSDK_NGX_DLSSG_Parameter_AutomodeOverrideReset, 0);
        fg_ngx_set_i(fg_params, NVSDK_NGX_DLSSG_Parameter_NotRenderingGameFrames, 0);
        fg_ngx_set_i(fg_params, NVSDK_NGX_DLSSG_Parameter_OrthoProjection, 0);
        fg_ngx_set_f(fg_params, NVSDK_NGX_DLSSG_Parameter_MvecInvalidValue, FLT_MAX);
        fg_ngx_set_i(fg_params, NVSDK_NGX_DLSSG_Parameter_MvecDilated, 0);
        fg_ngx_set_i(fg_params, NVSDK_NGX_DLSSG_Parameter_MenuDetectionEnabled, 0);
        fg_ngx_set_ui(fg_params, NVSDK_NGX_DLSSG_Parameter_MultiFrameCount, (unsigned)wantCount);
        fg_ngx_set_ull(fg_params, NVSDK_NGX_DLSSG_Parameter_BackbufferFrameID, fg_sequence + 1);

        int evalOk = 1;
        for (int k = 1; k <= wantCount; k++) {
            NVSDK_NGX_Resource_VK outRes = fg_ngx_res(&set->interp[k - 1], true);
            fg_ngx_set_ptr(fg_params, NVSDK_NGX_DLSSG_Parameter_OutputInterpolated, &outRes);
            fg_ngx_set_ui(fg_params, NVSDK_NGX_DLSSG_Parameter_MultiFrameIndex, (unsigned)k);
            NVSDK_NGX_Result er = fg_ngxEvaluateFeature(cb, fg_feature, fg_params, NULL);
            if (NVSDK_NGX_FAILED(er)) {
                static int errLogCount = 0;
                if (errLogCount++ < 5) FG_LOG("framegen: NGX evaluate %d/%d failed (0x%x)", k, wantCount, (unsigned)er);
                evalOk = 0;
                break;
            }
        }
        // First frame after reset only primes DLSS-G's internal history; present real frame only.
        if (evalOk && !reset) actualGenerated = wantCount;
        for (int k = 0; k < actualGenerated; k++)
            fg_barrier(cb, set->interp[k].image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED);
    }

    for (int i = 0; i < sharedCount; i++)
        fg_barrier(cb, shared[i]->image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, fg_queueFamily, VK_QUEUE_FAMILY_EXTERNAL);
    hf_vkEndCommandBuffer(cb);

    VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    VkSemaphore sigSems[2] = {fg_vkReady, set->readySem};
    VkLatencySubmissionPresentIdNV latSub = {VK_STRUCTURE_TYPE_LATENCY_SUBMISSION_PRESENT_ID_NV};
    latSub.presentID = reflexId;
    VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, fg_reflexReady ? &latSub : NULL};
    si.waitSemaphoreCount = 1; si.pWaitSemaphores = &fg_glReady; si.pWaitDstStageMask = &waitStage;
    si.commandBufferCount = 1; si.pCommandBuffers = &cb;
    si.signalSemaphoreCount = 2; si.pSignalSemaphores = sigSems;

    if (fg_sharedQueue) pthread_mutex_lock(&fg_queueMu);
    VkResult sr = hf_vkQueueSubmit(fg_queue, 1, &si, set->evalFence);
    if (fg_sharedQueue) pthread_mutex_unlock(&fg_queueMu);
    fg_reflex_marker(reflexId, VK_LATENCY_MARKER_RENDERSUBMIT_END_NV);
    if (!fg_vk_ok(sr, "submit FG evaluate")) return 0;

    int64_t nowNs = fg_now_ns();
    if (fg_lastSubmitNs > 0) {
        int64_t dt = nowNs - fg_lastSubmitNs;
        if (dt > 1000000LL && dt < 100000000LL)
            fg_smoothFrameNs = fg_smoothFrameNs ? (fg_smoothFrameNs * 7 + dt) / 8 : dt;
    }
    fg_lastSubmitNs = nowNs;
    fg_sequence++;

    // Hand off the output set to the paced display thread without blocking OpenGL.
    pthread_mutex_lock(&fg_dispMu);
    set->count = actualGenerated;
    set->frameNs = fg_smoothFrameNs ? fg_smoothFrameNs : 16666667LL;
    set->submitNs = nowNs;
    set->reflexId = reflexId;
    set->busy = 1;
    fg_dispQueue[fg_dispTail] = setIdx;
    fg_dispTail = (fg_dispTail + 1) % FG_SETS;
    fg_dispCount++;
    pthread_cond_signal(&fg_dispCv);
    pthread_mutex_unlock(&fg_dispMu);

    fg_vkPending = 1;
    fg_inputsCaptured = fg_hudCaptured = 0;
    fg_presentedFrames = (unsigned)(actualGenerated + 1);
    snprintf(fg_statusText, sizeof(fg_statusText), "%s%s", fg_reflexReady && fg_reflex ? "Reflex" : "Vulkan",
             fg_presentedFrames > 1 ? " + DLSS" : "");
    // Sleep once this frame is on its way: the wait then delays reading the player's input for the
    // next frame and not a finished picture.
    if (fg_reflex) fg_reflex_sleep(reflexId);
    fg_reflexId++;
    fg_rendering = 0;
    fg_reflex_marker(fg_reflexId, VK_LATENCY_MARKER_SIMULATION_START_NV);
    return 1;
}

static void hf_stop(void)
{
    fg_release_sized();
    fg_wayland_hide();
    fg_x11_resize(0, 0, 0);
    fg_lastSubmitNs = fg_smoothFrameNs = 0;
    snprintf(fg_statusText, sizeof(fg_statusText), "Off");
}

static void hf_shutdown(void)
{
    hf_stop();
    if (fg_device) {
        if (fg_glReadyName) hf_glDeleteSemaphoresEXT(1, &fg_glReadyName);
        if (fg_vkReadyName) hf_glDeleteSemaphoresEXT(1, &fg_vkReadyName);
        if (fg_glReady) hf_vkDestroySemaphore(fg_device, fg_glReady, NULL);
        if (fg_vkReady) hf_vkDestroySemaphore(fg_device, fg_vkReady, NULL);
        if (fg_acquireSem) hf_vkDestroySemaphore(fg_device, fg_acquireSem, NULL);
        if (fg_reflexSem) hf_vkDestroySemaphore(fg_device, fg_reflexSem, NULL);
        if (fg_dispFence) hf_vkDestroyFence(fg_device, fg_dispFence, NULL);
        for (int s = 0; s < FG_SETS; s++) {
            if (fg_sets[s].evalFence) hf_vkDestroyFence(fg_device, fg_sets[s].evalFence, NULL);
            if (fg_sets[s].readySem) hf_vkDestroySemaphore(fg_device, fg_sets[s].readySem, NULL);
            memset(&fg_sets[s], 0, sizeof(fg_sets[s]));
        }
        if (fg_evalPool) hf_vkDestroyCommandPool(fg_device, fg_evalPool, NULL);
        if (fg_dispPool) hf_vkDestroyCommandPool(fg_device, fg_dispPool, NULL);
        if (fg_passProgram) hf_glDeleteProgram(fg_passProgram);
        if (fg_passVao) hf_glDeleteVertexArrays(1, &fg_passVao);
        if (fg_copyFbo) hf_glDeleteFramebuffers(1, &fg_copyFbo);
        if (fg_passFbo) hf_glDeleteFramebuffers(1, &fg_passFbo);
        if (fg_params) { fg_ngxDestroyParameters(fg_params); fg_params = NULL; }
        if (fg_ngxReady && fg_ngxShutdown1) { NVSDK_NGX_Result sr = 0; fg_ngxShutdown1(fg_device, &sr); }
        hf_vkDestroyDevice(fg_device, NULL);
    }
    if (fg_surface) hf_vkDestroySurfaceKHR(fg_instance, fg_surface, NULL);
    if (fg_instance) hf_vkDestroyInstance(fg_instance, NULL);
    fg_wayland_shutdown();
    fg_x11_shutdown();
    fg_device = VK_NULL_HANDLE; fg_instance = VK_NULL_HANDLE; fg_surface = VK_NULL_HANDLE;
    fg_phys = VK_NULL_HANDLE; fg_evalPool = fg_dispPool = VK_NULL_HANDLE;
    fg_glReady = fg_vkReady = fg_acquireSem = fg_reflexSem = VK_NULL_HANDLE;
    fg_reflexReady = 0;
    fg_reflexId = 1;
    fg_maxGenerated = fg_presentIds = 0;
    fg_params = NULL;
    fg_dispFence = VK_NULL_HANDLE;
    fg_glReadyName = fg_vkReadyName = fg_passProgram = fg_passVao = fg_copyFbo = fg_passFbo = 0;
    fg_initialized = fg_ready = fg_ngxReady = fg_backend = 0;
    if (fg_ngxLib) { dlclose(fg_ngxLib); fg_ngxLib = NULL; }
    if (fg_vkLib) { dlclose(fg_vkLib); fg_vkLib = NULL; }
}

static int hf_max_generated(void) { return fg_maxGenerated; }
static unsigned hf_shown(void) { return fg_swapchain ? fg_presentedFrames : 1; }
static const char *hf_status(void) { return fg_statusText; }

__attribute__((visibility("default"))) const FrameGenerator *horizon_framegen(void)
{
    static const FrameGenerator part = {
        .version = HF_VERSION,
        .init = hf_init,
        .configure = hf_configure,
        .inputs = hf_inputs,
        .hudless = hf_hudless,
        .render_begins = hf_render_begins,
        .present = hf_present,
        .stop = hf_stop,
        .shutdown = hf_shutdown,
        .max_generated = hf_max_generated,
        .shown = hf_shown,
        .status = hf_status,
    };
    return &part;
}
