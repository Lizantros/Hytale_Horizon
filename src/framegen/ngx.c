// See ngx.h.
#include <dlfcn.h>
#include "framegen/log.h"
#include "framegen/ngx.h"

static void *fg_ngxLib;
PFN_FG_NGX_RequiredExtensions fg_ngxRequiredExtensions;
PFN_FG_NGX_Init_ProjectID_Ext fg_ngxInit;
PFN_FG_NGX_Shutdown1 fg_ngxShutdown1;
PFN_FG_NGX_GetParams fg_ngxGetCapabilityParameters, fg_ngxAllocateParameters;
PFN_FG_NGX_DestroyParameters fg_ngxDestroyParameters;
PFN_FG_NGX_CreateFeature1 fg_ngxCreateFeature1;
PFN_FG_NGX_EvaluateFeature fg_ngxEvaluateFeature;
PFN_FG_NGX_ReleaseFeature fg_ngxReleaseFeature;

int fg_ngx_load(void)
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

void fg_ngx_unload(void)
{
    if (fg_ngxLib) dlclose(fg_ngxLib);
    fg_ngxLib = NULL;
}
