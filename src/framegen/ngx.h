// NVIDIA's NGX library, which comes with the driver and runs DLSS.
#pragma once
#define VK_NO_PROTOTYPES
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <vulkan/vulkan.h>
#include "nvsdk_ngx_defs.h"
#include "nvsdk_ngx_defs_vk.h"
#include "nvsdk_ngx_defs_dlssg.h"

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

extern PFN_FG_NGX_RequiredExtensions fg_ngxRequiredExtensions;
extern PFN_FG_NGX_Init_ProjectID_Ext fg_ngxInit;
extern PFN_FG_NGX_Shutdown1 fg_ngxShutdown1;
extern PFN_FG_NGX_GetParams fg_ngxGetCapabilityParameters, fg_ngxAllocateParameters;
extern PFN_FG_NGX_DestroyParameters fg_ngxDestroyParameters;
extern PFN_FG_NGX_CreateFeature1 fg_ngxCreateFeature1;
extern PFN_FG_NGX_EvaluateFeature fg_ngxEvaluateFeature;
extern PFN_FG_NGX_ReleaseFeature fg_ngxReleaseFeature;

int fg_ngx_load(void); // 0: not on this computer
void fg_ngx_unload(void);

// The methods of the C++ class NVSDK_NGX_Parameter, by their place in its table. It declares them in this
// order in nvsdk_ngx_params.h; Microsoft's compiler puts overloads in the table in reverse.
#ifdef _WIN32
enum { FG_SET_PTR = 0, FG_SET_I = 3, FG_SET_UI = 4, FG_SET_F = 6, FG_SET_ULL = 7, FG_GET_I = 11, FG_GET_UI = 12 };
#else
enum { FG_SET_ULL = 0, FG_SET_F = 1, FG_SET_UI = 3, FG_SET_I = 4, FG_SET_PTR = 7, FG_GET_UI = 11, FG_GET_I = 12 };
#endif
#define FG_NGX_VT(p) (*(void ***)(p))
static inline void fg_ngx_set_ull(NVSDK_NGX_Parameter *p, const char *n, unsigned long long v) { ((void (*)(void *, const char *, unsigned long long))FG_NGX_VT(p)[FG_SET_ULL])(p, n, v); }
static inline void fg_ngx_set_f(NVSDK_NGX_Parameter *p, const char *n, float v) { ((void (*)(void *, const char *, float))FG_NGX_VT(p)[FG_SET_F])(p, n, v); }
static inline void fg_ngx_set_ui(NVSDK_NGX_Parameter *p, const char *n, unsigned v) { ((void (*)(void *, const char *, unsigned))FG_NGX_VT(p)[FG_SET_UI])(p, n, v); }
static inline void fg_ngx_set_i(NVSDK_NGX_Parameter *p, const char *n, int v) { ((void (*)(void *, const char *, int))FG_NGX_VT(p)[FG_SET_I])(p, n, v); }
static inline void fg_ngx_set_ptr(NVSDK_NGX_Parameter *p, const char *n, void *v) { ((void (*)(void *, const char *, void *))FG_NGX_VT(p)[FG_SET_PTR])(p, n, v); }
static inline NVSDK_NGX_Result fg_ngx_get_ui(NVSDK_NGX_Parameter *p, const char *n, unsigned *v) { return ((NVSDK_NGX_Result (*)(void *, const char *, unsigned *))FG_NGX_VT(p)[FG_GET_UI])(p, n, v); }
static inline NVSDK_NGX_Result fg_ngx_get_i(NVSDK_NGX_Parameter *p, const char *n, int *v) { return ((NVSDK_NGX_Result (*)(void *, const char *, int *))FG_NGX_VT(p)[FG_GET_I])(p, n, v); }
