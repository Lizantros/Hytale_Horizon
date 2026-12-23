// The surface above the game's window on which Vulkan shows its pictures. The mouse and the keyboard
// go through it to the game. overlay.c does it for Linux, windows/overlay.c for Windows.
#pragma once
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

const char *overlay_open(void *window); // NULL, or what went wrong
void overlay_close(void);
const char *overlay_extension(void);    // of Vulkan, which the surface needs
VkResult overlay_surface(VkInstance instance, PFN_vkGetInstanceProcAddr get, VkSurfaceKHR *surface);
void overlay_resize(int width, int height); // in pixels; shows it
void overlay_hide(void);
int overlay_window_hidden(void); // the game's window is hidden or minimized
