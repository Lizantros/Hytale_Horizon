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

// NVSDK_NGX_Parameter is a C++ class without data: it starts with the address of the table of its methods.
// This is that table, for the methods used here; the others are only counted. nvsdk_ngx_params.h gives the
// order, setters first and then getters, for: long, float, double, unsigned, int, two of Direct3D, address.
// Microsoft's compiler lays out each of the two groups backwards.
typedef void (*FgNotUsed)(void);
struct FgParameterCalls {
#ifdef _WIN32
    void (*setPointer)(NVSDK_NGX_Parameter *, const char *, void *);
    FgNotUsed setDirect3D[2];
    void (*setInt)(NVSDK_NGX_Parameter *, const char *, int);
    void (*setUnsigned)(NVSDK_NGX_Parameter *, const char *, unsigned);
    FgNotUsed setDouble;
    void (*setFloat)(NVSDK_NGX_Parameter *, const char *, float);
    void (*setLong)(NVSDK_NGX_Parameter *, const char *, unsigned long long);
    FgNotUsed getOthers[3];
    NVSDK_NGX_Result (*getInt)(const NVSDK_NGX_Parameter *, const char *, int *);
    NVSDK_NGX_Result (*getUnsigned)(const NVSDK_NGX_Parameter *, const char *, unsigned *);
#else
    void (*setLong)(NVSDK_NGX_Parameter *, const char *, unsigned long long);
    void (*setFloat)(NVSDK_NGX_Parameter *, const char *, float);
    FgNotUsed setDouble;
    void (*setUnsigned)(NVSDK_NGX_Parameter *, const char *, unsigned);
    void (*setInt)(NVSDK_NGX_Parameter *, const char *, int);
    FgNotUsed setDirect3D[2];
    void (*setPointer)(NVSDK_NGX_Parameter *, const char *, void *);
    FgNotUsed getOthers[3];
    NVSDK_NGX_Result (*getUnsigned)(const NVSDK_NGX_Parameter *, const char *, unsigned *);
    NVSDK_NGX_Result (*getInt)(const NVSDK_NGX_Parameter *, const char *, int *);
#endif
};
static inline const struct FgParameterCalls *fg_calls(const NVSDK_NGX_Parameter *parameters)
{
    return *(const struct FgParameterCalls *const *)(const void *)parameters;
}
