// See framegen.h. NVIDIA's NGX runtime generates the pictures (ngx.h), a thread shows them evenly
// spaced on a surface above the game's window (overlay.h), and VK_NV_low_latency2 is Reflex.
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
#ifdef _WIN32
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#include <vulkan/vulkan.h>
#include "framegen/camera.h"
#include "framegen/log.h"
#include "framegen/ngx.h"
#include "framegen/overlay.h"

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
#define GL_FRAMEBUFFER_SRGB 0x8db9
#define GL_READ_FRAMEBUFFER 0x8ca8
#define GL_DRAW_FRAMEBUFFER 0x8ca9
#define GL_READ_FRAMEBUFFER_BINDING 0x8caa
#define GL_DRAW_FRAMEBUFFER_BINDING 0x8ca6
#define GL_COLOR_ATTACHMENT0 0x8ce0
#define GL_BACK 0x0405
#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_DEDICATED_MEMORY_OBJECT_EXT 0x9581
#define GL_LAYOUT_GENERAL_EXT 0x958d
#define GL_DEVICE_UUID_EXT 0x9597

// What Vulkan and OpenGL share goes from one to the other as a file descriptor, or as a handle on Windows.
#ifdef _WIN32
typedef HANDLE FgHandle;
#define FG_NO_HANDLE NULL
#define FG_HANDLE_GL 0x9587 // GL_HANDLE_TYPE_OPAQUE_WIN32_EXT
#define FG_MEMORY_HANDLE VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT
#define FG_SEMAPHORE_HANDLE VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_WIN32_BIT
#define FG_MEMORY_EXTENSION VK_KHR_EXTERNAL_MEMORY_WIN32_EXTENSION_NAME
#define FG_SEMAPHORE_EXTENSION VK_KHR_EXTERNAL_SEMAPHORE_WIN32_EXTENSION_NAME
#define FG_PLATFORM_GL_FUNCS(X) \
    X(void, ImportMemoryWin32HandleEXT, (GLuint, GLuint64, GLenum, void *)) \
    X(void, ImportSemaphoreWin32HandleEXT, (GLuint, GLenum, void *))
#define FG_PLATFORM_VK_FUNCS(X) X(vkGetMemoryWin32HandleKHR) X(vkGetSemaphoreWin32HandleKHR)
#else
typedef int FgHandle;
#define FG_NO_HANDLE (-1)
#define FG_HANDLE_GL 0x9586 // GL_HANDLE_TYPE_OPAQUE_FD_EXT
#define FG_MEMORY_HANDLE VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT
#define FG_SEMAPHORE_HANDLE VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT
#define FG_MEMORY_EXTENSION VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME
#define FG_SEMAPHORE_EXTENSION VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME
#define FG_PLATFORM_GL_FUNCS(X) \
    X(void, ImportMemoryFdEXT, (GLuint, GLuint64, GLenum, int)) \
    X(void, ImportSemaphoreFdEXT, (GLuint, GLenum, int))
#define FG_PLATFORM_VK_FUNCS(X) X(vkGetMemoryFdKHR) X(vkGetSemaphoreFdKHR)
#endif

#define HF_GL_FUNCS(X) \
    FG_PLATFORM_GL_FUNCS(X) \
    X(void, CreateMemoryObjectsEXT, (GLsizei, GLuint *)) \
    X(void, DeleteMemoryObjectsEXT, (GLsizei, const GLuint *)) \
    X(void, MemoryObjectParameterivEXT, (GLuint, GLenum, const GLint *)) \
    X(void, TexStorageMem2DEXT, (GLenum, GLsizei, GLenum, GLsizei, GLsizei, GLuint, GLuint64)) \
    X(void, GenSemaphoresEXT, (GLsizei, GLuint *)) \
    X(void, DeleteSemaphoresEXT, (GLsizei, const GLuint *)) \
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
    FG_PLATFORM_VK_FUNCS(X) \
    X(vkCmdPipelineBarrier) X(vkCmdBlitImage) X(vkCmdCopyImage) \
    X(vkSetLatencySleepModeNV) X(vkLatencySleepNV) X(vkSetLatencyMarkerNV)

#define HF_VK_DECL(n) static PFN_##n hf_##n;
HF_VK_FUNCS(HF_VK_DECL)
static PFN_vkGetInstanceProcAddr hf_vkGetInstanceProcAddr;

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
    int width, height;
    VkFormat format;
    GLuint texture, memoryObject; // for OpenGL, 0 when only Vulkan uses it
    VkImageView view;
    VkImage image;
    VkDeviceMemory memory;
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

HfLog fg_logger;

static char fg_statusText[160] = "Off";
static unsigned fg_presentedFrames;
static int fg_maxGenerated;
static int fg_initialized, fg_ready, fg_ngxReady;
static int fg_inputsCaptured, fg_hudCaptured, fg_vkPending;
static int fg_renderW, fg_renderH, fg_outputW, fg_outputH;
static uint64_t fg_sequence;
static int64_t fg_lastSubmitNs, fg_smoothFrameNs;

static void *fg_vkLib, *fg_sdlWindow;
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
static int fg_generated, fg_reflex, fg_rendering, fg_skipped, fg_presentIds;
static unsigned fg_intervalUs;
static FgSet fg_sets[FG_SETS];
static NVSDK_NGX_Parameter *fg_params;
static NVSDK_NGX_Handle *fg_feature;

// Display thread state
static pthread_t fg_dispThread;
static int fg_dispThreadRunning;
static pthread_mutex_t fg_dispMu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t fg_dispCv = PTHREAD_COND_INITIALIZER;
static int fg_dispQueue[FG_SETS];
static int fg_dispHead, fg_dispTail, fg_dispCount, fg_dispStop, fg_dispSwapLost;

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

// What NGX says, without the end of the line.
static void fg_ngx_log(const char *text, NVSDK_NGX_Logging_Level level, NVSDK_NGX_Feature source)
{
    (void)level;
    (void)source;
    int length = text ? (int)strcspn(text, "\r\n") : 0;
    if (length) FG_LOG("ngx-fg: %.*s", length, text);
}

// ----------------------------------------------------------------------------------------
// Pictures shared by OpenGL and Vulkan

#define FG_WHOLE {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}

static void fg_destroy_image(FgImage *im)
{
    const FgImage old = *im;
    memset(im, 0, sizeof *im);
    // OpenGL lets go first of what belongs to Vulkan. Vulkan ignores what was never made.
    if (old.texture) {
        hf_glDeleteTextures(1, &old.texture);
        hf_glDeleteMemoryObjectsEXT(1, &old.memoryObject);
    }
    hf_vkDestroyImageView(fg_device, old.view, NULL);
    hf_vkDestroyImage(fg_device, old.image, NULL);
    hf_vkFreeMemory(fg_device, old.memory, NULL);
}

static uint32_t fg_local_memory(uint32_t allowed)
{
    for (uint32_t type = 0; type < fg_memProps.memoryTypeCount; type++)
        if (allowed >> type & 1 && fg_memProps.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)
            return type;
    return UINT32_MAX;
}

static int fg_export_memory(VkDeviceMemory memory, FgHandle *handle)
{
    *handle = FG_NO_HANDLE;
#ifdef _WIN32
    const VkMemoryGetWin32HandleInfoKHR wanted = {VK_STRUCTURE_TYPE_MEMORY_GET_WIN32_HANDLE_INFO_KHR, NULL, memory, FG_MEMORY_HANDLE};
    VkResult result = hf_vkGetMemoryWin32HandleKHR(fg_device, &wanted, handle);
#else
    const VkMemoryGetFdInfoKHR wanted = {VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR, NULL, memory, FG_MEMORY_HANDLE};
    VkResult result = hf_vkGetMemoryFdKHR(fg_device, &wanted, handle);
#endif
    return fg_vk_ok(result, "share an image") && *handle != FG_NO_HANDLE;
}

static int fg_export_semaphore(VkSemaphore semaphore, FgHandle *handle)
{
    *handle = FG_NO_HANDLE;
#ifdef _WIN32
    const VkSemaphoreGetWin32HandleInfoKHR wanted = {VK_STRUCTURE_TYPE_SEMAPHORE_GET_WIN32_HANDLE_INFO_KHR, NULL, semaphore, FG_SEMAPHORE_HANDLE};
    VkResult result = hf_vkGetSemaphoreWin32HandleKHR(fg_device, &wanted, handle);
#else
    const VkSemaphoreGetFdInfoKHR wanted = {VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR, NULL, semaphore, FG_SEMAPHORE_HANDLE};
    VkResult result = hf_vkGetSemaphoreFdKHR(fg_device, &wanted, handle);
#endif
    return fg_vk_ok(result, "share a semaphore") && *handle != FG_NO_HANDLE;
}

// OpenGL closes a file descriptor itself; a handle stays ours.
static void fg_import_memory(GLuint object, VkDeviceSize bytes, FgHandle handle)
{
#ifdef _WIN32
    hf_glImportMemoryWin32HandleEXT(object, bytes, FG_HANDLE_GL, handle);
    CloseHandle(handle);
#else
    hf_glImportMemoryFdEXT(object, bytes, FG_HANDLE_GL, handle);
#endif
}

static void fg_import_semaphore(GLuint name, FgHandle handle)
{
#ifdef _WIN32
    hf_glImportSemaphoreWin32HandleEXT(name, FG_HANDLE_GL, handle);
    CloseHandle(handle);
#else
    hf_glImportSemaphoreFdEXT(name, FG_HANDLE_GL, handle);
#endif
}

// Gives OpenGL a texture over the memory of a Vulkan image.
static int fg_share_image(FgImage *im, VkDeviceSize bytes, GLenum glFormat)
{
    FgHandle handle;
    if (!fg_export_memory(im->memory, &handle)) return 0;
    const GLint yes = 1;
    GLint bound = 0;
    hf_glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
    hf_glCreateMemoryObjectsEXT(1, &im->memoryObject);
    hf_glMemoryObjectParameterivEXT(im->memoryObject, GL_DEDICATED_MEMORY_OBJECT_EXT, &yes);
    fg_import_memory(im->memoryObject, bytes, handle);
    hf_glGenTextures(1, &im->texture);
    hf_glBindTexture(GL_TEXTURE_2D, im->texture);
    hf_glTexStorageMem2DEXT(GL_TEXTURE_2D, 1, glFormat, im->width, im->height, im->memoryObject, 0);
    hf_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    hf_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    hf_glBindTexture(GL_TEXTURE_2D, (GLuint)bound);
    return 1;
}

// Room in video memory for one image alone, as drivers want it for memory that is shared.
static int fg_give_memory(FgImage *im, int shared, VkDeviceSize *bytes)
{
    VkMemoryRequirements needs;
    hf_vkGetImageMemoryRequirements(fg_device, im->image, &needs);
    *bytes = needs.size;
    const VkExportMemoryAllocateInfo leaves = {.sType = VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO, .handleTypes = FG_MEMORY_HANDLE};
    const VkMemoryDedicatedAllocateInfo alone = {.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO,
                                                 .pNext = shared ? &leaves : NULL, .image = im->image};
    const VkMemoryAllocateInfo room = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &alone, .allocationSize = needs.size,
                                       .memoryTypeIndex = fg_local_memory(needs.memoryTypeBits)};
    if (room.memoryTypeIndex == UINT32_MAX) return fg_vk_ok(VK_ERROR_OUT_OF_DEVICE_MEMORY, "find video memory");
    return fg_vk_ok(hf_vkAllocateMemory(fg_device, &room, NULL, &im->memory), "take video memory") &&
           fg_vk_ok(hf_vkBindImageMemory(fg_device, im->image, im->memory, 0), "use video memory");
}

// `shared` is OpenGL's name for the format, or 0 for an image that only Vulkan uses.
static int fg_create_image(FgImage *im, int width, int height, VkFormat format, GLenum shared)
{
    memset(im, 0, sizeof *im);
    im->width = width;
    im->height = height;
    im->format = format;
    // NGX reads and writes them in shaders, OpenGL draws into them, and both sides copy.
    const VkImageUsageFlags uses = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                   VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    const VkExternalMemoryImageCreateInfo leaves = {.sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO, .handleTypes = FG_MEMORY_HANDLE};
    VkImageCreateInfo picture = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .pNext = shared ? &leaves : NULL, .usage = uses};
    picture.format = format;
    picture.imageType = VK_IMAGE_TYPE_2D;
    picture.tiling = VK_IMAGE_TILING_OPTIMAL;
    picture.samples = VK_SAMPLE_COUNT_1_BIT;
    picture.mipLevels = picture.arrayLayers = picture.extent.depth = 1;
    picture.extent.width = (uint32_t)width;
    picture.extent.height = (uint32_t)height;
    VkDeviceSize bytes;
    if (!fg_vk_ok(hf_vkCreateImage(fg_device, &picture, NULL, &im->image), "make an image") || !fg_give_memory(im, shared != 0, &bytes)) return 0;
    const VkImageViewCreateInfo whole = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .subresourceRange = FG_WHOLE,
                                         .format = format, .viewType = VK_IMAGE_VIEW_TYPE_2D, .image = im->image};
    if (!fg_vk_ok(hf_vkCreateImageView(fg_device, &whole, NULL, &im->view), "look at an image")) return 0;
    return !shared || fg_share_image(im, bytes, shared);
}

static int fg_shared_semaphore(VkSemaphore *semaphore, GLuint *name)
{
    FgHandle handle;
    const VkExportSemaphoreCreateInfo export = {VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO, NULL, FG_SEMAPHORE_HANDLE};
    const VkSemaphoreCreateInfo info = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &export, 0};
    if (!fg_vk_ok(hf_vkCreateSemaphore(fg_device, &info, NULL, semaphore), "create a shared semaphore")) return 0;
    if (!fg_export_semaphore(*semaphore, &handle)) return 0;
    hf_glGenSemaphoresEXT(1, name);
    fg_import_semaphore(*name, handle);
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

static const VkImageSubresourceLayers fg_layer = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};

// Everything before it is finished and visible to everything after it. The few there are for each frame
// do not deserve finer ones.
static void fg_barrier(VkCommandBuffer commands, VkImageMemoryBarrier barrier)
{
    const VkPipelineStageFlags all = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.srcAccessMask = barrier.dstAccessMask = VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_MEMORY_READ_BIT;
    barrier.subresourceRange = (VkImageSubresourceRange)FG_WHOLE;
    hf_vkCmdPipelineBarrier(commands, all, all, 0, 0, NULL, 0, NULL, 1, &barrier);
}

static void fg_to_layout(VkCommandBuffer commands, VkImage image, VkImageLayout from, VkImageLayout to)
{
    fg_barrier(commands, (VkImageMemoryBarrier){.image = image, .oldLayout = from, .newLayout = to,
                                                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED});
}

// Images stay in the general layout, which OpenGL and NGX take too.
static void fg_written(VkCommandBuffer commands, VkImage image)
{
    fg_to_layout(commands, image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
}

// A shared image belongs to OpenGL or to our queue, never to both.
static void fg_give(VkCommandBuffer commands, VkImage image, int toOpenGL)
{
    const uint32_t owners[2] = {VK_QUEUE_FAMILY_EXTERNAL, fg_queueFamily};
    fg_barrier(commands, (VkImageMemoryBarrier){.image = image, .oldLayout = VK_IMAGE_LAYOUT_GENERAL, .newLayout = VK_IMAGE_LAYOUT_GENERAL,
                                                .srcQueueFamilyIndex = owners[toOpenGL], .dstQueueFamilyIndex = owners[!toOpenGL]});
}

static void fg_copy(VkCommandBuffer commands, VkImage from, VkImage to)
{
    const VkImageCopy whole = {.srcSubresource = fg_layer, .dstSubresource = fg_layer,
                               .extent = {(uint32_t)fg_outputW, (uint32_t)fg_outputH, 1}};
    hf_vkCmdCopyImage(commands, from, VK_IMAGE_LAYOUT_GENERAL, to, VK_IMAGE_LAYOUT_GENERAL, 1, &whole);
}

// OpenGL's first row is the bottom one, Vulkan's the top one.
static void fg_copy_flipped(VkCommandBuffer commands, VkImage from, VkImage to)
{
    const int w = fg_outputW, h = fg_outputH;
    const VkImageBlit whole = {fg_layer, {{0, h, 0}, {w, 0, 1}}, fg_layer, {{0, 0, 0}, {w, h, 1}}};
    hf_vkCmdBlitImage(commands, from, VK_IMAGE_LAYOUT_GENERAL, to, VK_IMAGE_LAYOUT_GENERAL, 1, &whole, VK_FILTER_NEAREST);
}

// Starts a list of commands over; the card must be done with it.
static void fg_record(VkCommandBuffer commands, VkFence finished)
{
    static const VkCommandBufferBeginInfo once = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                                  .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    hf_vkResetFences(fg_device, 1, &finished);
    hf_vkResetCommandBuffer(commands, 0);
    hf_vkBeginCommandBuffer(commands, &once);
}

// The queue for the generator is the one that shows pictures when the card has a single one.
static VkResult fg_submit(const VkSubmitInfo *work, VkFence finished)
{
    if (fg_sharedQueue) pthread_mutex_lock(&fg_queueMu);
    VkResult result = hf_vkQueueSubmit(fg_queue, 1, work, finished);
    if (fg_sharedQueue) pthread_mutex_unlock(&fg_queueMu);
    return result;
}

static NVSDK_NGX_Resource_VK fg_ngx_image(const FgImage *im, bool written)
{
    const NVSDK_NGX_ImageViewInfo_VK about = {im->view, im->image, FG_WHOLE, im->format, (unsigned)im->width, (unsigned)im->height};
    return (NVSDK_NGX_Resource_VK){.Resource = {.ImageViewInfo = about}, .Type = NVSDK_NGX_RESOURCE_VK_TYPE_VK_IMAGEVIEW, .ReadWrite = written};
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

    const VkImage target = fg_swapImages[imgIdx];
    fg_record(fg_dispCmd, fg_dispFence);
    fg_to_layout(fg_dispCmd, target, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
    fg_copy(fg_dispCmd, srcImage, target);
    fg_to_layout(fg_dispCmd, target, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    hf_vkEndCommandBuffer(fg_dispCmd);

    VkSemaphore waits[2];
    VkPipelineStageFlags stages[2] = {VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT};
    uint32_t waitCount = 0;
    waits[waitCount++] = fg_acquireSem;
    if (waitEvalSem != VK_NULL_HANDLE) waits[waitCount++] = waitEvalSem;

    const VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, waitCount, waits, stages, 1, &fg_dispCmd, 1, &fg_presentSems[imgIdx]};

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
#ifdef _WIN32
    // Sleep() is too coarse to space pictures evenly.
    static HANDLE timer; // of the one thread that shows pictures
    if (!timer) timer = CreateWaitableTimerExW(NULL, NULL, 0x2 /* high resolution, Windows 10 1803 */, TIMER_ALL_ACCESS);
    LARGE_INTEGER due = {.QuadPart = -((targetNs - now) / 100)};
    if (timer && SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE)) WaitForSingleObject(timer, 100);
    else Sleep((DWORD)((targetNs - now) / 1000000));
#else
    struct timespec ts;
    ts.tv_sec = targetNs / 1000000000LL;
    ts.tv_nsec = targetNs % 1000000000LL;
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR) {
        if (fg_dispStop) break;
    }
#endif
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
    fg_inputsCaptured = fg_hudCaptured = fg_vkPending = 0;
    fg_dispSwapLost = 0;
    fg_presentedFrames = 0;
}

// Puts every new image into the layout it keeps, and gives OpenGL those it draws into.
static int fg_first_layout(void)
{
    const VkCommandBuffer commands = fg_sets[0].evalCmd;
    const VkFence finished = fg_sets[0].evalFence;
    hf_vkWaitForFences(fg_device, 1, &finished, VK_TRUE, UINT64_MAX);
    fg_record(commands, finished);
    const FgImage *all[FG_IMG_COUNT + FG_SETS * (FG_MAX_GENERATED + 1)];
    int count = 0;
    for (int i = 0; i < FG_IMG_COUNT; i++) all[count++] = &fg_images[i];
    for (int s = 0; s < FG_SETS; s++) {
        all[count++] = &fg_sets[s].real;
        for (int k = 0; k < FG_MAX_GENERATED; k++) all[count++] = &fg_sets[s].interp[k];
    }
    while (count--) {
        if (!all[count]->image) continue;
        fg_to_layout(commands, all[count]->image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
        if (all[count]->texture) fg_give(commands, all[count]->image, 1);
    }
    hf_vkEndCommandBuffer(commands);
    const VkSubmitInfo work = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &commands};
    return fg_vk_ok(fg_submit(&work, finished), "prepare the images") &&
           fg_vk_ok(hf_vkWaitForFences(fg_device, 1, &finished, VK_TRUE, UINT64_MAX), "wait for the images");
}

// ----------------------------------------------------------------------------------------
// Public API

static void fg_wide(wchar_t *to, size_t room, const char *from)
{
#ifdef _WIN32
    if (!MultiByteToWideChar(CP_UTF8, 0, from, -1, to, (int)room)) *to = 0;
    for (; *to; to++)
        if (*to == '/') *to = '\\';
#else
    const unsigned char *at = (const unsigned char *)from;
    while (*at && room-- > 1) {
        int more = *at < 0xC0 ? 0 : *at < 0xE0 ? 1 : *at < 0xF0 ? 2 : 3;
        wchar_t letter = more ? *at & (0x3F >> more) : *at;
        for (at++; more-- && (*at & 0xC0) == 0x80; at++) letter = letter << 6 | (*at & 0x3F);
        *to++ = letter;
    }
    *to = 0;
#endif
}

// Finds out how many pictures can be generated; that stays at none when anything is missing.
static void fg_ngx_start(const char *directory)
{
    static wchar_t home[4096]; // of NVIDIA's library, and of what NGX writes
    static const wchar_t *const folders[] = {home};
    fg_wide(home, 4096, directory);
    const NVSDK_NGX_FeatureCommonInfo common = {
        .PathListInfo = {.Path = folders, .Length = 1},
        .LoggingInfo = {.LoggingCallback = fg_ngx_log, .MinimumLoggingLevel = NVSDK_NGX_LOGGING_LEVEL_ON}};
    NVSDK_NGX_Result result = fg_ngxInit("5b0e4a5c-41d7-4c0e-9f37-8a6d2c71e9b4", NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0", home,
                                         fg_instance, fg_phys, fg_device, hf_vkGetInstanceProcAddr, hf_vkGetDeviceProcAddr,
                                         NVSDK_NGX_Version_API, &common);
    if (NVSDK_NGX_FAILED(result)) {
        FG_LOG("framegen: NGX does not start (0x%x)", (unsigned)result);
        return;
    }
    fg_ngxReady = 1;
    NVSDK_NGX_Parameter *abilities = NULL;
    if (NVSDK_NGX_FAILED(fg_ngxGetCapabilityParameters(&abilities)) || !abilities) return;
    const struct FgParameterCalls *read = fg_calls(abilities);
    int available = 0, oldDriver = 0, reason = 0;
    unsigned most = 1;
    read->getInt(abilities, NVSDK_NGX_Parameter_FrameGeneration_Available, &available);
    read->getInt(abilities, NVSDK_NGX_Parameter_FrameGeneration_NeedsUpdatedDriver, &oldDriver);
    read->getInt(abilities, NVSDK_NGX_Parameter_FrameGeneration_FeatureInitResult, &reason);
    read->getUnsigned(abilities, NVSDK_NGX_DLSSG_Parameter_MultiFrameCountMax, &most);
    fg_ngxDestroyParameters(abilities);
    FG_LOG("framegen: DLSS-G available=%d oldDriver=%d reason=0x%x most=%u", available, oldDriver, (unsigned)reason, most);
    if (!available || NVSDK_NGX_FAILED(fg_ngxAllocateParameters(&fg_params)) || !fg_params) return;
    fg_maxGenerated = most > FG_MAX_GENERATED ? FG_MAX_GENERATED : most ? (int)most : 1;
}

// ---- Start: each step says in fg_statusText what is wrong when it returns 0

static int fg_without(const char *what)
{
    snprintf(fg_statusText, sizeof fg_statusText, "%s", what);
    return 0;
}

typedef struct {
    const char *names[64];
    uint32_t count;
} FgExtensions;

static void fg_ask_for(FgExtensions *list, const char *name)
{
    for (uint32_t i = 0; i < list->count; i++)
        if (!strcmp(list->names[i], name)) return;
    if (list->count < 64) list->names[list->count++] = name;
}

static int fg_find_opengl(HfGetProc find)
{
#define FG_FIND(result, name, arguments) \
    if (!(hf_gl##name = (result (*) arguments)find("gl" #name))) return fg_without("OpenGL has no gl" #name);
    HF_GL_FUNCS(FG_FIND)
#undef FG_FIND
    return 1;
}

static int fg_open_vulkan(FgExtensions *list)
{
#ifdef _WIN32
    fg_vkLib = (void *)LoadLibraryExW(L"vulkan-1.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
#else
    fg_vkLib = dlopen("libvulkan.so.1", RTLD_LOCAL | RTLD_NOW);
#endif
    if (fg_vkLib) hf_vkGetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)dlsym(fg_vkLib, "vkGetInstanceProcAddr");
    if (!fg_vkLib || !hf_vkGetInstanceProcAddr) return fg_without("Vulkan is missing");
    hf_vkCreateInstance = (PFN_vkCreateInstance)hf_vkGetInstanceProcAddr(NULL, "vkCreateInstance");
    if (!hf_vkCreateInstance) return fg_without("Vulkan is missing");

    fg_ask_for(list, overlay_extension());
    fg_ask_for(list, VK_KHR_SURFACE_EXTENSION_NAME);
    fg_ask_for(list, VK_KHR_EXTERNAL_SEMAPHORE_CAPABILITIES_EXTENSION_NAME);
    fg_ask_for(list, VK_KHR_EXTERNAL_MEMORY_CAPABILITIES_EXTENSION_NAME);
    const VkApplicationInfo us = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3,
                                  .pApplicationName = "Hytale Horizon"};
    const VkInstanceCreateInfo wanted = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &us,
                                         .ppEnabledExtensionNames = list->names, .enabledExtensionCount = list->count};
    if (!fg_vk_ok(hf_vkCreateInstance(&wanted, NULL, &fg_instance), "start Vulkan")) return 0;
#define FG_FIND(name) hf_##name = (PFN_##name)hf_vkGetInstanceProcAddr(fg_instance, #name);
    HF_VK_FUNCS(FG_FIND)
#undef FG_FIND
    return fg_vk_ok(overlay_surface(fg_instance, hf_vkGetInstanceProcAddr, &fg_surface), "make the Vulkan surface");
}

// Memory can only be shared on one card, so Vulkan has to use the one that OpenGL draws with.
static int fg_find_card(void)
{
    enum { NVIDIA = 0x10de, MOST = 16 };
    VkPhysicalDevice cards[MOST];
    uint32_t count = MOST;
    VkResult listed = hf_vkEnumeratePhysicalDevices(fg_instance, &count, cards);
    if (listed != VK_INCOMPLETE && !fg_vk_ok(listed, "list the graphics cards")) return 0;
    unsigned char opengl[VK_UUID_SIZE] = {0};
    hf_glGetUnsignedBytei_vEXT(GL_DEVICE_UUID_EXT, 0, opengl);
    while (count--) {
        VkPhysicalDeviceIDProperties identity = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
        VkPhysicalDeviceProperties2 about = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &identity};
        hf_vkGetPhysicalDeviceProperties2(cards[count], &about);
        if (memcmp(opengl, identity.deviceUUID, sizeof opengl) || about.properties.vendorID != NVIDIA) continue;
        fg_phys = cards[count];
        hf_vkGetPhysicalDeviceMemoryProperties(fg_phys, &fg_memProps);
        FG_LOG("framegen: GPU %s", about.properties.deviceName);
        return 1;
    }
    return fg_without("Vulkan does not have the NVIDIA card that the game uses");
}

// One family of queues for all: NGX computes, blits need graphics, and the surface must take its pictures.
static uint32_t fg_find_queues(void) // returns how many of them to use, at most 2
{
    const VkQueueFlags needed = VK_QUEUE_COMPUTE_BIT | VK_QUEUE_GRAPHICS_BIT;
    VkQueueFamilyProperties families[32];
    uint32_t count = 32;
    hf_vkGetPhysicalDeviceQueueFamilyProperties(fg_phys, &count, families);
    for (uint32_t family = 0; family < count; family++) {
        VkBool32 shows = VK_FALSE;
        if (needed & ~families[family].queueFlags) continue;
        if (hf_vkGetPhysicalDeviceSurfaceSupportKHR(fg_phys, family, fg_surface, &shows) != VK_SUCCESS || !shows) continue;
        fg_queueFamily = family;
        return families[family].queueCount > 1 ? 2 : 1;
    }
    return 0;
}

static int fg_open_device(const char **ngxNames, unsigned ngxCount)
{
    uint32_t queues = fg_find_queues();
    if (!queues) return fg_without("No queue of the card can show pictures");
    fg_sharedQueue = queues == 1;

    static VkExtensionProperties offered[512];
    uint32_t offers = 512;
    VkResult listed = hf_vkEnumerateDeviceExtensionProperties(fg_phys, NULL, &offers, offered);
    if (listed != VK_INCOMPLETE && !fg_vk_ok(listed, "list the extensions of the card")) return 0;
    static const struct { const char *name; int needed; } ours[] = {
        {FG_MEMORY_EXTENSION, 1}, {FG_SEMAPHORE_EXTENSION, 1}, {VK_KHR_EXTERNAL_MEMORY_EXTENSION_NAME, 1},
        {VK_KHR_EXTERNAL_SEMAPHORE_EXTENSION_NAME, 1}, {VK_KHR_SWAPCHAIN_EXTENSION_NAME, 1},
        {VK_KHR_PRESENT_ID_EXTENSION_NAME, 0}, {VK_NV_LOW_LATENCY_2_EXTENSION_NAME, 0}, // Reflex
        {VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME, 0}, {VK_NVX_IMAGE_VIEW_HANDLE_EXTENSION_NAME, 0}, // NGX
        {VK_NVX_BINARY_IMPORT_EXTENSION_NAME, 0}};
    enum { OURS = sizeof ours / sizeof *ours };
    FgExtensions list = {.count = 0};
    for (unsigned i = 0; i < OURS + ngxCount; i++) {
        const char *name = i < OURS ? ours[i].name : ngxNames[i - OURS];
        uint32_t at = 0;
        while (at < offers && strcmp(offered[at].extensionName, name)) at++;
        if (at < offers) fg_ask_for(&list, name);
        else if (i < OURS && ours[i].needed) {
            snprintf(fg_statusText, sizeof fg_statusText, "The driver has no %s", name);
            return 0;
        }
        if (at < offers && !strcmp(name, VK_KHR_PRESENT_ID_EXTENSION_NAME)) fg_presentIds = 1;
    }

    // NGX does not say which features it needs: turn on all there are, except checks that cost time.
    struct {
        VkPhysicalDeviceFeatures2 all;
        VkPhysicalDeviceVulkan11Features in11;
        VkPhysicalDeviceVulkan12Features in12;
        VkPhysicalDeviceVulkan13Features in13;
        VkPhysicalDevicePresentIdFeaturesKHR numbers;
    } can = {.all.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
             .in11.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES,
             .in12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
             .in13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
             .numbers.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR};
    can.all.pNext = &can.in11;
    can.in11.pNext = &can.in12;
    can.in12.pNext = &can.in13;
    if (fg_presentIds) can.in13.pNext = &can.numbers;
    hf_vkGetPhysicalDeviceFeatures2(fg_phys, &can.all);
    can.all.features.robustBufferAccess = can.in13.robustImageAccess = VK_FALSE;
    if (!can.numbers.presentId) fg_presentIds = 0;

    static const float equal[2] = {1, 1};
    const VkDeviceQueueCreateInfo queue = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .pQueuePriorities = equal,
                                           .queueCount = queues, .queueFamilyIndex = fg_queueFamily};
    const VkDeviceCreateInfo wanted = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &can.all,
                                       .pQueueCreateInfos = &queue, .queueCreateInfoCount = 1,
                                       .ppEnabledExtensionNames = list.names, .enabledExtensionCount = list.count};
    if (!fg_vk_ok(hf_vkCreateDevice(fg_phys, &wanted, NULL, &fg_device), "open the graphics card")) return 0;
    // The functions of the device itself skip a step in the loader.
    PFN_vkVoidFunction direct;
#define FG_FIND(name) if ((direct = hf_vkGetDeviceProcAddr(fg_device, #name))) hf_##name = (PFN_##name)direct;
    HF_VK_FUNCS(FG_FIND)
#undef FG_FIND
    hf_vkGetDeviceQueue(fg_device, fg_queueFamily, 0, &fg_queue);
    hf_vkGetDeviceQueue(fg_device, fg_queueFamily, queues - 1, &fg_presentQueue);
    return 1;
}

static int fg_new_semaphore(VkSemaphore *semaphore, const void *kind)
{
    const VkSemaphoreCreateInfo wanted = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, .pNext = kind};
    return fg_vk_ok(hf_vkCreateSemaphore(fg_device, &wanted, NULL, semaphore), "make a semaphore");
}

// Lists of commands from a pool of their own, for each thread one, with a fence for each that starts open.
static int fg_new_commands(VkCommandPool *pool, int count, VkCommandBuffer *commands[], VkFence *finished[])
{
    const VkCommandPoolCreateInfo resettable = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = fg_queueFamily,
                                                .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
    if (!fg_vk_ok(hf_vkCreateCommandPool(fg_device, &resettable, NULL, pool), "make a pool of commands")) return 0;
    const VkCommandBufferAllocateInfo one = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = *pool,
                                             .commandBufferCount = 1, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY};
    const VkFenceCreateInfo open = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, .flags = VK_FENCE_CREATE_SIGNALED_BIT};
    while (count--)
        if (!fg_vk_ok(hf_vkAllocateCommandBuffers(fg_device, &one, commands[count]), "make a list of commands") ||
            !fg_vk_ok(hf_vkCreateFence(fg_device, &open, NULL, finished[count]), "make a fence")) return 0;
    return 1;
}

static int fg_start(HfGetProc getProc, const char *runtimeDirectory)
{
    const char *wrong = overlay_open(fg_sdlWindow);
    if (wrong) return fg_without(wrong);
    if (!fg_find_opengl(getProc)) return 0;

    // Reflex works without the generator.
    unsigned instanceCount = 0, deviceCount = 0;
    const char **instanceNames = NULL, **deviceNames = NULL;
    int ngx = fg_ngx_load() &&
              !NVSDK_NGX_FAILED(fg_ngxRequiredExtensions(&instanceCount, &instanceNames, &deviceCount, &deviceNames));
    if (!ngx) instanceCount = deviceCount = 0;
    FgExtensions list = {.count = 0};
    while (instanceCount) fg_ask_for(&list, instanceNames[--instanceCount]);
    if (!fg_open_vulkan(&list) || !fg_find_card() || !fg_open_device(deviceNames, deviceCount)) return 0;
    if (ngx) fg_ngx_start(runtimeDirectory);

    VkCommandBuffer *lists[FG_SETS];
    VkFence *fences[FG_SETS];
    for (int i = 0; i < FG_SETS; i++) {
        lists[i] = &fg_sets[i].evalCmd;
        fences[i] = &fg_sets[i].evalFence;
        if (!fg_new_semaphore(&fg_sets[i].readySem, NULL)) return 0;
    }
    if (!fg_new_commands(&fg_evalPool, FG_SETS, lists, fences) || !fg_new_semaphore(&fg_acquireSem, NULL) ||
        !fg_new_commands(&fg_dispPool, 1, (VkCommandBuffer *[]){&fg_dispCmd}, (VkFence *[]){&fg_dispFence}) ||
        !fg_shared_semaphore(&fg_glReady, &fg_glReadyName) || !fg_shared_semaphore(&fg_vkReady, &fg_vkReadyName) ||
        !fg_create_pass()) return 0;

    if (hf_vkSetLatencySleepModeNV && hf_vkSetLatencyMarkerNV && hf_vkLatencySleepNV && hf_vkWaitSemaphores) {
        const VkSemaphoreTypeCreateInfo counter = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO,
                                                   .semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE};
        fg_reflexReady = fg_new_semaphore(&fg_reflexSem, &counter);
    }
    return fg_reflexReady || fg_maxGenerated ? 1 : fg_without("Neither Reflex nor frame generation on this machine");
}

static int hf_init(HfLog log, HfGetProc getProc, const char *runtimeDirectory, void *window)
{
    if (fg_initialized) return fg_ready && fg_sdlWindow == window;
    fg_initialized = 1;
    fg_logger = log;
    fg_sdlWindow = window;
    if (!window || !runtimeDirectory) return 0;
    fg_ready = fg_start(getProc, runtimeDirectory);
    if (fg_ready)
        FG_LOG("framegen: ready, up to %dx, Reflex %s, frame numbers %s", fg_maxGenerated + 1, fg_reflexReady ? "yes" : "no",
               fg_presentIds ? "yes" : "no");
    return fg_ready;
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
    overlay_resize(outputWidth, outputHeight);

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

    if (!fg_first_layout()) { fg_release_sized(); return 0; }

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

// Whatever would change or hide a picture on its way. The game's choice comes back after ours.
static const GLenum fg_switches[] = {GL_FRAMEBUFFER_SRGB, GL_SCISSOR_TEST, GL_STENCIL_TEST, GL_DEPTH_TEST, GL_CULL_FACE, GL_BLEND};
enum { FG_FOR_COPIES = 2, FG_FOR_DRAWING = sizeof fg_switches / sizeof *fg_switches };

static unsigned fg_switch_off(int count) // returns which were on
{
    unsigned were = 0;
    while (count--) {
        if (!hf_glIsEnabled(fg_switches[count])) continue;
        hf_glDisable(fg_switches[count]);
        were |= 1u << count;
    }
    return were;
}

static void fg_switch_on(unsigned were)
{
    for (int i = 0; were >> i; i++)
        if (were >> i & 1) hf_glEnable(fg_switches[i]);
}

static GLuint fg_bound(GLenum what)
{
    GLint name = 0;
    hf_glGetIntegerv(what, &name);
    return (GLuint)name;
}

static void fg_draw_pass(const float *scene, int hasHorizon)
{
    const GLuint program = fg_passProgram;
    hf_glUseProgram(program);
    hf_glUniform1i(hf_glGetUniformLocation(program, "sceneDepth"), 0);
    hf_glUniform1i(hf_glGetUniformLocation(program, "horizon"), 1);
    hf_glUniform1i(hf_glGetUniformLocation(program, "hasHorizon"), hasHorizon);
    hf_glUniform1f(hf_glGetUniformLocation(program, "farPlane"), fg_camera.far);
    hf_glUniform2f(hf_glGetUniformLocation(program, "projection"), scene[58], scene[62]);
    hf_glUniformMatrix4fv(hf_glGetUniformLocation(program, "toPrevious"), 1, 0, fg_camera.toPrevious);
    hf_glBindVertexArray(fg_passVao);
    hf_glViewport(0, 0, fg_renderW, fg_renderH);
    hf_glDrawArrays(GL_TRIANGLES, 0, 3);
}

static int hf_inputs(unsigned depth, unsigned horizon, const float *scene, const float *previous)
{
    fg_inputsCaptured = 0;
    if (!fg_swapchain || !fg_generated || !depth) return 0;
    fg_camera_of(scene, previous, fg_renderW, fg_renderH);
    if (!fg_camera.valid) return 0;
    fg_reclaim();

    const GLuint program = fg_bound(0x8b8d), array = fg_bound(0x85b5), unit = fg_bound(0x84e0), target = fg_bound(GL_DRAW_FRAMEBUFFER_BINDING);
    GLint area[4];
    GLboolean colors[4];
    hf_glGetIntegerv(GL_VIEWPORT, area);
    hf_glGetBooleanv(0x0c23 /* GL_COLOR_WRITEMASK */, colors);
    const unsigned were = fg_switch_off(FG_FOR_DRAWING);
    struct { GLuint ours, texture, sampler; } units[2] = {{.ours = depth}, {.ours = horizon}};
    for (GLuint i = 0; i < 2; i++) {
        hf_glActiveTexture(0x84c0 + i);
        units[i].texture = fg_bound(GL_TEXTURE_BINDING_2D);
        units[i].sampler = fg_bound(0x8919 /* GL_SAMPLER_BINDING */);
        hf_glBindTexture(GL_TEXTURE_2D, units[i].ours);
        hf_glBindSampler(i, 0);
    }

    const GLenum outputs[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT0 + 1};
    hf_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fg_passFbo);
    hf_glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, outputs[0], GL_TEXTURE_2D, fg_images[FG_IMG_DEPTH].texture, 0);
    hf_glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, outputs[1], GL_TEXTURE_2D, fg_images[FG_IMG_MOTION].texture, 0);
    hf_glDrawBuffers(2, outputs);
    hf_glColorMask(1, 1, 1, 1);
    fg_draw_pass(scene, horizon != 0);

    for (GLuint i = 0; i < 2; i++) {
        hf_glActiveTexture(0x84c0 + i);
        hf_glBindSampler(i, units[i].sampler);
        hf_glBindTexture(GL_TEXTURE_2D, units[i].texture);
    }
    hf_glActiveTexture(unit);
    fg_switch_on(were);
    hf_glColorMask(colors[0], colors[1], colors[2], colors[3]);
    hf_glViewport(area[0], area[1], area[2], area[3]);
    hf_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target);
    hf_glBindVertexArray(array);
    hf_glUseProgram(program);
    fg_hudCaptured = 0;
    return fg_inputsCaptured = 1;
}

// Copies what the game has drawn into its window so far.
static void fg_capture_window(const FgImage *im)
{
    const GLuint reads = fg_bound(GL_READ_FRAMEBUFFER_BINDING), draws = fg_bound(GL_DRAW_FRAMEBUFFER_BINDING);
    const unsigned were = fg_switch_off(FG_FOR_COPIES);
    hf_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fg_copyFbo);
    hf_glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, im->texture, 0);
    hf_glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    const GLenum buffer = fg_bound(GL_READ_BUFFER); // of the window, not of what was bound before
    hf_glReadBuffer(GL_BACK);
    hf_glBlitFramebuffer(0, 0, im->width, im->height, 0, 0, im->width, im->height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    hf_glReadBuffer(buffer);
    hf_glBindFramebuffer(GL_READ_FRAMEBUFFER, reads);
    hf_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draws);
    fg_switch_on(were);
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

typedef struct { const char *name; float value; } FgNumber;
typedef struct { const char *name; int value; } FgChoice;
typedef struct { const char *name; void *value; } FgAddress;
#define FG_SET(call, list) \
    for (unsigned i = 0; i < sizeof list / sizeof *list; i++) fg_calls(fg_params)->call(fg_params, list[i].name, list[i].value)

// Made for one size and format, and released with all else that has that size.
static int fg_make_generator(VkCommandBuffer commands)
{
    const struct { const char *name; unsigned value; } sizes[] = {
        {NVSDK_NGX_DLSSG_Parameter_BackbufferFormat, fg_swapFormat},
        {NVSDK_NGX_DLSSG_Parameter_Width, (unsigned)fg_outputW},
        {NVSDK_NGX_DLSSG_Parameter_Height, (unsigned)fg_outputH},
        {NVSDK_NGX_DLSSG_Parameter_InternalWidth, (unsigned)fg_renderW},
        {NVSDK_NGX_DLSSG_Parameter_InternalHeight, (unsigned)fg_renderH},
        {NVSDK_NGX_DLSSG_Parameter_DynamicResolution, 0},
        {NVSDK_NGX_DLSSG_Parameter_UserInterfaceRecompositionEnabled, 0},
        {NVSDK_NGX_Parameter_VisibilityNodeMask, 1}, // the first card of several that work as one
        {NVSDK_NGX_Parameter_CreationNodeMask, 1}};
    FG_SET(setUnsigned, sizes);
    NVSDK_NGX_Result result = fg_ngxCreateFeature1(fg_device, commands, NVSDK_NGX_Feature_FrameGeneration, fg_params, &fg_feature);
    if (!NVSDK_NGX_FAILED(result) && fg_feature) {
        FG_LOG("framegen: generator made for %dx%d, drawn at %dx%d", fg_outputW, fg_outputH, fg_renderW, fg_renderH);
        return 1;
    }
    fg_feature = NULL;
    snprintf(fg_statusText, sizeof fg_statusText, "The generator does not start (0x%x)", (unsigned)result);
    FG_LOG("framegen: %s", fg_statusText);
    return 0;
}

// The pictures of the frame and the camera, as NVIDIA's nvsdk_ngx_params_dlssg.h describes them.
static int fg_generate(VkCommandBuffer commands, FgSet *set, int count, int reset)
{
    NVSDK_NGX_Resource_VK picture = fg_ngx_image(&fg_images[FG_IMG_BACKBUFFER_TOP], false),
                          bare = fg_ngx_image(&fg_images[FG_IMG_HUDLESS_TOP], false),
                          depth = fg_ngx_image(&fg_images[FG_IMG_DEPTH], false),
                          motion = fg_ngx_image(&fg_images[FG_IMG_MOTION], false);
    const FgAddress addresses[] = {
        {NVSDK_NGX_DLSSG_Parameter_Depth, &depth},
        {NVSDK_NGX_DLSSG_Parameter_MVecs, &motion},
        {NVSDK_NGX_DLSSG_Parameter_HUDLess, &bare},
        {NVSDK_NGX_DLSSG_Parameter_Backbuffer, &picture},
        {NVSDK_NGX_DLSSG_Parameter_ClipToPrevClip, fg_camera.clipToPrevious},
        {NVSDK_NGX_DLSSG_Parameter_PrevClipToClip, fg_camera.previousToClip},
        {NVSDK_NGX_DLSSG_Parameter_ClipToCameraView, fg_camera.clipToView},
        {NVSDK_NGX_DLSSG_Parameter_CameraViewToClip, fg_camera.viewToClip},
        {NVSDK_NGX_DLSSG_Parameter_ClipToLensClip, fg_camera.lens}};
    FG_SET(setPointer, addresses);

    const float *at = fg_camera.position, *right = fg_camera.axes, *up = right + 4, *back = right + 8;
    const FgNumber numbers[] = {
        {NVSDK_NGX_DLSSG_Parameter_CameraNear, fg_camera.near},
        {NVSDK_NGX_DLSSG_Parameter_CameraFar, fg_camera.far},
        {NVSDK_NGX_DLSSG_Parameter_CameraFOV, fg_camera.fov},
        {NVSDK_NGX_DLSSG_Parameter_CameraAspectRatio, fg_camera.aspect},
        {NVSDK_NGX_DLSSG_Parameter_CameraPosX, at[0]},
        {NVSDK_NGX_DLSSG_Parameter_CameraPosY, at[1]},
        {NVSDK_NGX_DLSSG_Parameter_CameraPosZ, at[2]},
        {NVSDK_NGX_DLSSG_Parameter_CameraFwdX, -back[0]},
        {NVSDK_NGX_DLSSG_Parameter_CameraFwdY, -back[1]},
        {NVSDK_NGX_DLSSG_Parameter_CameraFwdZ, -back[2]},
        {NVSDK_NGX_DLSSG_Parameter_CameraUpX, up[0]},
        {NVSDK_NGX_DLSSG_Parameter_CameraUpY, up[1]},
        {NVSDK_NGX_DLSSG_Parameter_CameraUpZ, up[2]},
        {NVSDK_NGX_DLSSG_Parameter_CameraRightX, right[0]},
        {NVSDK_NGX_DLSSG_Parameter_CameraRightY, right[1]},
        {NVSDK_NGX_DLSSG_Parameter_CameraRightZ, right[2]},
        {NVSDK_NGX_DLSSG_Parameter_CameraPinholeOffsetX, 0},
        {NVSDK_NGX_DLSSG_Parameter_CameraPinholeOffsetY, 0},
        {NVSDK_NGX_DLSSG_Parameter_JitterOffsetX, 0},
        {NVSDK_NGX_DLSSG_Parameter_JitterOffsetY, 0},
        {NVSDK_NGX_DLSSG_Parameter_MvecScaleX, 1}, // motion is in pixels already
        {NVSDK_NGX_DLSSG_Parameter_MvecScaleY, 1},
        {NVSDK_NGX_DLSSG_Parameter_MvecInvalidValue, FLT_MAX}}; // none is
    FG_SET(setFloat, numbers);

    const FgChoice choices[] = {
        {NVSDK_NGX_DLSSG_Parameter_Reset, reset != 0},
        {NVSDK_NGX_DLSSG_Parameter_CameraMotionIncluded, 1},
        {NVSDK_NGX_DLSSG_Parameter_MvecDilated, 0},
        {NVSDK_NGX_DLSSG_Parameter_DepthInverted, 0},
        {NVSDK_NGX_DLSSG_Parameter_OrthoProjection, 0},
        {NVSDK_NGX_DLSSG_Parameter_ColorBuffersHDR, 0},
        {NVSDK_NGX_DLSSG_Parameter_NotRenderingGameFrames, 0},
        {NVSDK_NGX_DLSSG_Parameter_MenuDetectionEnabled, 0},
        {NVSDK_NGX_DLSSG_Parameter_AutomodeOverrideReset, 0}};
    FG_SET(setInt, choices);

    const struct FgParameterCalls *calls = fg_calls(fg_params);
    calls->setLong(fg_params, NVSDK_NGX_DLSSG_Parameter_BackbufferFrameID, fg_sequence + 1);
    calls->setUnsigned(fg_params, NVSDK_NGX_DLSSG_Parameter_MultiFrameCount, (unsigned)count);
    for (int i = 0; i < count; i++) {
        NVSDK_NGX_Resource_VK between = fg_ngx_image(&set->interp[i], true);
        calls->setPointer(fg_params, NVSDK_NGX_DLSSG_Parameter_OutputInterpolated, &between);
        calls->setUnsigned(fg_params, NVSDK_NGX_DLSSG_Parameter_MultiFrameIndex, (unsigned)i + 1);
        NVSDK_NGX_Result result = fg_ngxEvaluateFeature(commands, fg_feature, fg_params, NULL);
        if (!NVSDK_NGX_FAILED(result)) continue;
        static int told;
        if (told++ < 5) FG_LOG("framegen: picture %d of %d is not generated (0x%x)", i + 1, count, (unsigned)result);
        return 0;
    }
    return 1;
}

static int hf_present(int reset)
{
    if (!fg_swapchain || fg_dispSwapLost) return 0;
    if (overlay_window_hidden()) return 0;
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

    VkCommandBuffer cb = set->evalCmd;
    hf_vkWaitForFences(fg_device, 1, &set->evalFence, VK_TRUE, UINT64_MAX);
    fg_record(cb, set->evalFence);
    FgImage *shared[FG_IMG_COUNT];
    int sharedCount = fg_shared_images(shared);
    for (int i = 0; i < sharedCount; i++) fg_give(cb, shared[i]->image, 0);

    const VkImage picture = fg_images[FG_IMG_BACKBUFFER_TOP].image, bare = fg_images[FG_IMG_HUDLESS_TOP].image;
    fg_copy_flipped(cb, fg_images[FG_IMG_BACKBUFFER].image, picture);
    fg_written(cb, picture);
    if (wantCount) {
        fg_copy_flipped(cb, fg_images[FG_IMG_HUDLESS].image, bare);
        fg_written(cb, bare);
    }
    fg_copy(cb, picture, set->real.image); // for the thread that shows it

    if (wantCount && !fg_feature) {
        reset = 1;
        if (!fg_make_generator(cb)) wantCount = 0;
    }
    // The first pictures after a reset only give the generator something to start from.
    int actualGenerated = wantCount && fg_generate(cb, set, wantCount, reset) && !reset ? wantCount : 0;
    for (int k = 0; k < actualGenerated; k++) fg_written(cb, set->interp[k].image);

    for (int i = 0; i < sharedCount; i++) fg_give(cb, shared[i]->image, 1);
    hf_vkEndCommandBuffer(cb);

    const VkPipelineStageFlags everything = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    const VkSemaphore done[] = {fg_vkReady, set->readySem}; // for OpenGL, and for the thread that shows it
    const VkLatencySubmissionPresentIdNV number = {.sType = VK_STRUCTURE_TYPE_LATENCY_SUBMISSION_PRESENT_ID_NV, .presentID = reflexId};
    const VkSubmitInfo work = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .pNext = fg_reflexReady ? &number : NULL,
                               .pCommandBuffers = &cb, .commandBufferCount = 1,
                               .pSignalSemaphores = done, .signalSemaphoreCount = 2,
                               .pWaitSemaphores = &fg_glReady, .waitSemaphoreCount = 1, .pWaitDstStageMask = &everything};
    VkResult sent = fg_submit(&work, set->evalFence);
    fg_reflex_marker(reflexId, VK_LATENCY_MARKER_RENDERSUBMIT_END_NV);
    if (!fg_vk_ok(sent, "submit FG evaluate")) return 0;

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
    overlay_hide();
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
    overlay_close();
    fg_device = VK_NULL_HANDLE; fg_instance = VK_NULL_HANDLE; fg_surface = VK_NULL_HANDLE;
    fg_phys = VK_NULL_HANDLE; fg_evalPool = fg_dispPool = VK_NULL_HANDLE;
    fg_glReady = fg_vkReady = fg_acquireSem = fg_reflexSem = VK_NULL_HANDLE;
    fg_reflexReady = 0;
    fg_reflexId = 1;
    fg_maxGenerated = fg_presentIds = 0;
    fg_params = NULL;
    fg_dispFence = VK_NULL_HANDLE;
    fg_glReadyName = fg_vkReadyName = fg_passProgram = fg_passVao = fg_copyFbo = fg_passFbo = 0;
    fg_initialized = fg_ready = fg_ngxReady = 0;
    fg_ngx_unload();
    if (fg_vkLib) { dlclose(fg_vkLib); fg_vkLib = NULL; }
}

static int hf_max_generated(void) { return fg_maxGenerated; }
static unsigned hf_shown(void) { return fg_swapchain ? fg_presentedFrames : 1; }
static const char *hf_status(void) { return fg_statusText; }

#ifdef _WIN32
__declspec(dllexport)
#else
__attribute__((visibility("default")))
#endif
const FrameGenerator *horizon_framegen(void)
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
