/* NVIDIA DLSS and AMD FSR 2/3/4 on Direct3D 12 and Vulkan (see upscalers.h).
 *
 * This file only talks to the vendors' libraries; the renderer makes the
 * pictures. It holds no code of theirs: the types and names come from their
 * headers, which stay outside the repository. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#include <float.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#ifdef NR_VULKAN
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#endif

/* MSVC compiles this file as C++ (the kits use its attributes) */
#ifdef __cplusplus
extern "C" {
#endif
#include "upscalers.h"
#include "../common/common.h"
#include "../common/paths.h"
#include "../render/upscale.h"
#ifdef __cplusplus
}
#endif

#ifdef NR_DLSS_SDK
#include <stdbool.h>
#ifdef _WIN32
#define NGX_CALL __cdecl
#else
#define NGX_CALL
#endif
#include "nvsdk_ngx_defs.h"
#include "nvsdk_ngx_params.h"
#ifdef NR_VULKAN
#include "nvsdk_ngx_defs_vk.h"
#endif
#endif
#ifdef NR_FFX_SDK
#include <d3d12.h>
#include "ffx_upscale.h"
#include "ffx_api_dx12.h"
#ifdef NR_VULKAN
/* the kit gives both APIs' files the same two names */
#define PfnFfxResourceAllocatorFunc PfnFfxResourceAllocatorFuncVK
#define PfnFfxResourceDeallocatorFunc PfnFfxResourceDeallocatorFuncVK
#include "ffx_api_vk.h"
#undef PfnFfxResourceAllocatorFunc
#undef PfnFfxResourceDeallocatorFunc
#endif
#endif

#define VIEWS 4                        /* nr_fx_up.view */

struct nr_ups {
    nr_gfx_upscaler which;
    nr_gfx_dlss_model model;
    nr_ups_device dev;
    char name[96];
    struct { void *ctx; int in_w, in_h, out_w, out_h; } v[VIEWS];
    void *params;                      /* NGX */
    unsigned long long version;        /* FSR */
};

#ifdef _WIN32
typedef HMODULE library;
#if defined(NR_DLSS_SDK) || defined(NR_FFX_SDK)
static library open_lib(const wchar_t *path) { return LoadLibraryExW(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH); }
#endif
#else
typedef void *library;
#endif

#if defined(NR_DLSS_SDK) || defined(NR_FFX_SDK)
static bool wide(const char *s, wchar_t *w, int n)
{
#ifdef _WIN32
    return MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n) > 0;
#else
    int i = 0;
    while (*s && i + 1 < n) {      /* UTF-8 to one wchar_t per character */
        unsigned c = (unsigned char)*s++;
        int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (more) c &= 0x3Fu >> more;
        while (more-- && *s) c = c << 6 | ((unsigned char)*s++ & 0x3Fu);
        w[i++] = (wchar_t)c;
    }
    w[i] = 0;
    return !*s;
#endif
}

/* function `name` of a library, into the pointer at out; false: it has none */
static bool sym(library lib, const char *name, void *out)
{
#ifdef _WIN32
    FARPROC f = GetProcAddress(lib, name);
#else
    void *f = dlsym(lib, name);
#endif
    memcpy(out, &f, sizeof(f));
    return f != NULL;
}
#endif

const char *nr_ups_name(const nr_ups *u) { return u->name; }

#if defined(NR_DLSS_SDK) || defined(NR_FFX_SDK)
static const char *api_name(const nr_ups *u) { return u->dev.api == NR_UPS_VULKAN ? "vulkan" : "d3d12"; }
#endif

/* ------------------------------------------------------------ NVIDIA DLSS */

#ifdef NR_DLSS_SDK

/* NVSDK_NGX_Parameter is a C++ interface; seen from C it is a table of
 * functions: on Windows the overloads of a name go from the last one declared
 * to the first, elsewhere as they are declared */
typedef struct ngx_params {
    const struct {
#ifdef _WIN32
        void(NGX_CALL *set_ptr)(struct ngx_params *, const char *, void *);
        void(NGX_CALL *set_d3d12)(struct ngx_params *, const char *, void *);
        void(NGX_CALL *set_d3d11)(struct ngx_params *, const char *, void *);
        void(NGX_CALL *set_i)(struct ngx_params *, const char *, int);
        void(NGX_CALL *set_ui)(struct ngx_params *, const char *, unsigned int);
        void(NGX_CALL *set_d)(struct ngx_params *, const char *, double);
        void(NGX_CALL *set_f)(struct ngx_params *, const char *, float);
        void(NGX_CALL *set_ull)(struct ngx_params *, const char *, unsigned long long);
        int(NGX_CALL *get_ptr)(struct ngx_params *, const char *, void **);
        int(NGX_CALL *get_d3d12)(struct ngx_params *, const char *, void **);
        int(NGX_CALL *get_d3d11)(struct ngx_params *, const char *, void **);
        int(NGX_CALL *get_i)(struct ngx_params *, const char *, int *);
        int(NGX_CALL *get_ui)(struct ngx_params *, const char *, unsigned int *);
        int(NGX_CALL *get_d)(struct ngx_params *, const char *, double *);
        int(NGX_CALL *get_f)(struct ngx_params *, const char *, float *);
        int(NGX_CALL *get_ull)(struct ngx_params *, const char *, unsigned long long *);
#else
        void(NGX_CALL *set_ull)(struct ngx_params *, const char *, unsigned long long);
        void(NGX_CALL *set_f)(struct ngx_params *, const char *, float);
        void(NGX_CALL *set_d)(struct ngx_params *, const char *, double);
        void(NGX_CALL *set_ui)(struct ngx_params *, const char *, unsigned int);
        void(NGX_CALL *set_i)(struct ngx_params *, const char *, int);
        void(NGX_CALL *set_d3d11)(struct ngx_params *, const char *, void *);
        void(NGX_CALL *set_d3d12)(struct ngx_params *, const char *, void *);
        void(NGX_CALL *set_ptr)(struct ngx_params *, const char *, void *);
        int(NGX_CALL *get_ull)(struct ngx_params *, const char *, unsigned long long *);
        int(NGX_CALL *get_f)(struct ngx_params *, const char *, float *);
        int(NGX_CALL *get_d)(struct ngx_params *, const char *, double *);
        int(NGX_CALL *get_ui)(struct ngx_params *, const char *, unsigned int *);
        int(NGX_CALL *get_i)(struct ngx_params *, const char *, int *);
        int(NGX_CALL *get_d3d11)(struct ngx_params *, const char *, void **);
        int(NGX_CALL *get_d3d12)(struct ngx_params *, const char *, void **);
        int(NGX_CALL *get_ptr)(struct ngx_params *, const char *, void **);
#endif
        void(NGX_CALL *reset)(struct ngx_params *);
    } *t;
} ngx_params;

/* the library of the driver, and its functions for each API: a program may
 * have two renderers open (tests/render_check.c) */
static library g_ngx_lib;
static struct ngx_api {
    bool ready;
    int(NGX_CALL *init)(const char *project, int engine, const char *version, const wchar_t *data, void *device, int sdk, const NVSDK_NGX_FeatureCommonInfo *info);
    int(NGX_CALL *init_vk)(const char *project, int engine, const char *version, const wchar_t *data, void *instance, void *card, void *device, int sdk, const NVSDK_NGX_FeatureCommonInfo *info);
    int(NGX_CALL *shutdown)(void *device);
    int(NGX_CALL *capability)(ngx_params **out);
    int(NGX_CALL *destroy)(ngx_params *p);
    int(NGX_CALL *create)(void *list, int feature, ngx_params *p, NVSDK_NGX_Handle **out);
    int(NGX_CALL *evaluate)(void *list, const NVSDK_NGX_Handle *h, const ngx_params *p, void *callback);
    int(NGX_CALL *release)(NVSDK_NGX_Handle *h);
} g_ngx[NR_UPS_APIS];                  /* by NR_UPS_* */

static void NGX_CALL ngx_log(const char *message, NVSDK_NGX_Logging_Level level, NVSDK_NGX_Feature from)
{
    size_t n = message ? strlen(message) : 0;
    (void)level; (void)from;
    while (n && (message[n - 1] == '\n' || message[n - 1] == '\r')) n--;
    if (n) nr_log(NR_LOG_TRACE, "dlss", "%.*s", (int)n, message);
}

/* the library itself */
static bool ngx_find(char *err, size_t n)
{
#ifdef _WIN32
    /* where the installed driver says it is */
    static const struct { const wchar_t *key, *value; } at[] = {
        { L"System\\CurrentControlSet\\Services\\nvlddmkm\\Parameters\\NGXCore", L"NGXPath" },
        { L"System\\CurrentControlSet\\Services\\nvlddmkm\\NGXCore", L"NGXPath" },
        { L"SOFTWARE\\NVIDIA Corporation\\Global\\NGXCore", L"FullPath" },
    };
    static const wchar_t *const dll[] = { L"\\_nvngx.dll", L"\\nvngx.dll" };
    int i, k;
    if (g_ngx_lib) return true;
    for (i = 0; i < 3 && !g_ngx_lib; i++) {
        wchar_t path[MAX_PATH + 16];
        DWORD size = MAX_PATH * sizeof(wchar_t);
        size_t len;
        if (RegGetValueW(HKEY_LOCAL_MACHINE, at[i].key, at[i].value, RRF_RT_REG_SZ, NULL, path, &size) != ERROR_SUCCESS) continue;
        len = wcslen(path);
        for (k = 0; k < 2 && !g_ngx_lib; k++) {
            wcscpy(path + len, dll[k]);
            g_ngx_lib = open_lib(path);
        }
    }
#else
    if (!g_ngx_lib) g_ngx_lib = dlopen("libnvidia-ngx.so.1", RTLD_NOW | RTLD_LOCAL);
#endif
    if (!g_ngx_lib) snprintf(err, n, "the NVIDIA driver has no NGX library (install the current driver)");
    return g_ngx_lib != NULL;
}

/* its functions for one of the two APIs */
static bool ngx_load(int api, char *err, size_t n)
{
    static const struct { const char *name; size_t at; } f[] = {
        { "Shutdown1", offsetof(struct ngx_api, shutdown) }, { "GetCapabilityParameters", offsetof(struct ngx_api, capability) },
        { "DestroyParameters", offsetof(struct ngx_api, destroy) }, { "CreateFeature", offsetof(struct ngx_api, create) },
        { "EvaluateFeature", offsetof(struct ngx_api, evaluate) }, { "ReleaseFeature", offsetof(struct ngx_api, release) },
    };
    const char *const prefix = api == NR_UPS_VULKAN ? "NVSDK_NGX_VULKAN_" : "NVSDK_NGX_D3D12_";
    char name[80];
    struct ngx_api *N = &g_ngx[api];
    size_t i;
    bool ok;
    if (!ngx_find(err, n)) return false;
    if (N->ready) return true;
    snprintf(name, sizeof(name), "%sInit_ProjectID", prefix);
    ok = sym(g_ngx_lib, name, api == NR_UPS_VULKAN ? (void *)&N->init_vk : (void *)&N->init);
    for (i = 0; i < NR_ARRAY_COUNT(f) && ok; i++) {
        snprintf(name, sizeof(name), "%s%s", prefix, f[i].name);
        ok = sym(g_ngx_lib, name, (char *)N + f[i].at);
    }
    N->ready = ok;
    if (!ok) snprintf(err, n, "the NGX library of the NVIDIA driver is too old (install the current driver)");
    return ok;
}

static const char *ngx_text(int r)
{
    switch (r) {
    case NVSDK_NGX_Result_FAIL_FeatureNotSupported: return "not supported by this card";
    case NVSDK_NGX_Result_FAIL_PlatformError: return "platform error";
    case NVSDK_NGX_Result_FAIL_FeatureNotFound: return "its library was not found or not accepted";
    case NVSDK_NGX_Result_FAIL_InvalidParameter: return "invalid parameter";
    case NVSDK_NGX_Result_FAIL_NotInitialized: return "not started";
    case NVSDK_NGX_Result_FAIL_UnsupportedInputFormat: return "unsupported input format";
    case NVSDK_NGX_Result_FAIL_RWFlagMissing: return "the output cannot be written";
    case NVSDK_NGX_Result_FAIL_MissingInput: return "an input is missing";
    case NVSDK_NGX_Result_FAIL_UnableToInitializeFeature: return "could not be started";
    case NVSDK_NGX_Result_FAIL_OutOfDate: return "the driver is too old";
    case NVSDK_NGX_Result_FAIL_OutOfGPUMemory: return "no memory on the card";
    case NVSDK_NGX_Result_FAIL_UnableToWriteToAppDataPath: return "the settings folder cannot be written";
    default: return "failed";
    }
}
static bool ngx_ok(int r) { return ((unsigned)r & 0xFFF00000u) != (unsigned)NVSDK_NGX_Result_Fail; }

/* quality value and name of the model hint of each mode */
static const struct { int value; const char *hint; } k_ngx_mode[GFX_UPSCALE_COUNT] = {
    { NVSDK_NGX_PerfQuality_Value_DLAA, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA },
    { NVSDK_NGX_PerfQuality_Value_MaxQuality, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality },
    { NVSDK_NGX_PerfQuality_Value_Balanced, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Balanced },
    { NVSDK_NGX_PerfQuality_Value_MaxPerf, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Performance },
    { NVSDK_NGX_PerfQuality_Value_UltraPerformance, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraPerformance },
};

static bool dlss_open(nr_ups *u, char *err, size_t n)
{
    /* the number NVIDIA asks every project to choose for itself */
    static const char project[] = "7c1f6d1e-3b0a-4a53-9d5e-6f2b8c40a917";
    NVSDK_NGX_FeatureCommonInfo info;
    char path[1100];
    wchar_t dir[1024], data[1024];
    const wchar_t *dirs[1];
    const struct ngx_api *N = &g_ngx[u->dev.api];
    ngx_params *p = NULL;
    int r, ok = 0, old = 0;
    if (!nr_upscaler_library_path(GFX_UPSCALER_DLSS, api_name(u), path, sizeof(path))) { snprintf(err, n, "%s is missing", nr_upscaler_library(GFX_UPSCALER_DLSS, api_name(u))); return false; }
    if (!ngx_load(u->dev.api, err, n)) return false;
    nr_exe_dir(path, sizeof(path));
    if (!wide(path, dir, 1024) || !wide(nr_data_dir(), data, 1024)) { snprintf(err, n, "the program's folder has no usable name"); return false; }
    memset(&info, 0, sizeof(info));
    dirs[0] = dir;
    info.PathListInfo.Path = dirs;
    info.PathListInfo.Length = 1;
    info.LoggingInfo.LoggingCallback = ngx_log;
    info.LoggingInfo.MinimumLoggingLevel = NVSDK_NGX_LOGGING_LEVEL_ON;
    info.LoggingInfo.DisableOtherLoggingSinks = true;
    r = u->dev.api == NR_UPS_VULKAN ? N->init_vk(project, NVSDK_NGX_ENGINE_TYPE_CUSTOM, NR_VERSION_STRING, data, u->dev.instance, u->dev.card, u->dev.device, NVSDK_NGX_Version_API, &info)
                                    : N->init(project, NVSDK_NGX_ENGINE_TYPE_CUSTOM, NR_VERSION_STRING, data, u->dev.device, NVSDK_NGX_Version_API, &info);
    if (!ngx_ok(r)) { snprintf(err, n, "NGX: %s (0x%08X)", ngx_text(r), (unsigned)r); return false; }
    r = N->capability(&p);
    if (!ngx_ok(r) || !p) { snprintf(err, n, "NGX: %s (0x%08X)", ngx_text(r), (unsigned)r); N->shutdown(u->dev.device); return false; }
    u->params = p;
    p->t->get_i(p, NVSDK_NGX_Parameter_SuperSampling_Available, &ok);
    if (!ok) {
        unsigned major = 0, minor = 0;
        int why = 0;
        p->t->get_i(p, NVSDK_NGX_Parameter_SuperSampling_NeedsUpdatedDriver, &old);
        p->t->get_ui(p, NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMajor, &major);
        p->t->get_ui(p, NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMinor, &minor);
        p->t->get_i(p, NVSDK_NGX_Parameter_SuperSampling_FeatureInitResult, &why);
        if (old) snprintf(err, n, "DLSS needs driver %u.%u or later", major, minor);
        else snprintf(err, n, "DLSS: %s (0x%08X)", ngx_text(why), (unsigned)why);
        return false;
    }
    snprintf(u->name, sizeof(u->name), "NVIDIA DLSS");
    nr_upscaler_library_path(GFX_UPSCALER_DLSS, api_name(u), path, sizeof(path));
#ifdef _WIN32
    {
        DWORD handle = 0, size = wide(path, dir, 1024) ? GetFileVersionInfoSizeW(dir, &handle) : 0;
        if (size) {
            void *b = malloc(size);
            VS_FIXEDFILEINFO *f = NULL;
            UINT len = 0;
            if (b && GetFileVersionInfoW(dir, 0, size, b) && VerQueryValueW(b, L"\\", (void **)&f, &len) && f)
                snprintf(u->name, sizeof(u->name), "NVIDIA DLSS %u.%u.%u", (unsigned)HIWORD(f->dwFileVersionMS), (unsigned)LOWORD(f->dwFileVersionMS), (unsigned)HIWORD(f->dwFileVersionLS));
            free(b);
        }
    }
#else
    {
        /* libnvidia-ngx-dlss.so.310.9.16 */
        const char *v = strstr(path, ".so.");
        if (v) snprintf(u->name, sizeof(u->name), "NVIDIA DLSS %.40s", v + 4);
    }
#endif
    return true;
}

/* the mode whose range holds these sizes, nearest to the size it likes best;
 * -1: none */
static int dlss_mode(ngx_params *p, const nr_ups_frame *f)
{
    void *cb = NULL;
    int i, best = -1;
    float off = 1e9f;
    p->t->get_ptr(p, NVSDK_NGX_Parameter_DLSSOptimalSettingsCallback, &cb);
    if (!cb) return -1;
    for (i = 0; i < GFX_UPSCALE_COUNT; i++) {
        unsigned ow = 0, x0 = 0, x1 = 0, y0 = 0, y1 = 0;
        float d;
        p->t->set_ui(p, NVSDK_NGX_Parameter_Width, (unsigned)f->out_w);
        p->t->set_ui(p, NVSDK_NGX_Parameter_Height, (unsigned)f->out_h);
        p->t->set_i(p, NVSDK_NGX_Parameter_PerfQualityValue, k_ngx_mode[i].value);
        p->t->set_i(p, NVSDK_NGX_Parameter_RTXValue, 0);
        if (!ngx_ok(((int(NGX_CALL *)(ngx_params *))cb)(p))) continue;
        p->t->get_ui(p, NVSDK_NGX_Parameter_OutWidth, &ow);
        if (!ow) continue;
        p->t->get_ui(p, NVSDK_NGX_Parameter_DLSS_Get_Dynamic_Min_Render_Width, &x0);
        p->t->get_ui(p, NVSDK_NGX_Parameter_DLSS_Get_Dynamic_Max_Render_Width, &x1);
        p->t->get_ui(p, NVSDK_NGX_Parameter_DLSS_Get_Dynamic_Min_Render_Height, &y0);
        p->t->get_ui(p, NVSDK_NGX_Parameter_DLSS_Get_Dynamic_Max_Render_Height, &y1);
        NR_DBG("dlss", "mode %d: %u wide, %ux%u to %ux%u, for %dx%d", i, ow, x0, y0, x1, y1, f->out_w, f->out_h);
        if ((unsigned)f->in_w < x0 || (unsigned)f->in_w > x1 || (unsigned)f->in_h < y0 || (unsigned)f->in_h > y1) continue;
        d = (float)f->in_w - (float)ow;
        if (d < 0.0f) d = -d;
        if (d < off) { off = d; best = i; }
    }
    return best;
}

#ifdef NR_VULKAN
static void dlss_vk_image(NVSDK_NGX_Resource_VK *o, const nr_ups_image *i, VkFormat format, int w, int h, bool written)
{
    memset(o, 0, sizeof(*o));
    memcpy(&o->Resource.ImageViewInfo.ImageView, &i->view, sizeof(i->view));
    memcpy(&o->Resource.ImageViewInfo.Image, &i->image, sizeof(i->image));
    o->Resource.ImageViewInfo.SubresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    o->Resource.ImageViewInfo.SubresourceRange.levelCount = o->Resource.ImageViewInfo.SubresourceRange.layerCount = 1;
    o->Resource.ImageViewInfo.Format = format;
    o->Resource.ImageViewInfo.Width = (unsigned)w;
    o->Resource.ImageViewInfo.Height = (unsigned)h;
    o->Type = NVSDK_NGX_RESOURCE_VK_TYPE_VK_IMAGEVIEW;
    o->ReadWrite = written;
}
#endif

static bool dlss_run(nr_ups *u, void *list, const nr_ups_frame *f, char *err, size_t n)
{
    static const int preset[GFX_DLSS_MODEL_COUNT] = { NVSDK_NGX_DLSS_Hint_Render_Preset_Default, NVSDK_NGX_DLSS_Hint_Render_Preset_K,
                                                      NVSDK_NGX_DLSS_Hint_Render_Preset_L, NVSDK_NGX_DLSS_Hint_Render_Preset_M };
    ngx_params *p = (ngx_params *)u->params;
    NVSDK_NGX_Handle *h = (NVSDK_NGX_Handle *)u->v[f->view].ctx;
#ifdef NR_VULKAN
    NVSDK_NGX_Resource_VK vk[5];
#endif
    bool made = false;
    int r;
    if (!h) {
        const int mode = dlss_mode(p, f);
        if (mode < 0) { snprintf(err, n, "DLSS has no mode for %dx%d to %dx%d", f->in_w, f->in_h, f->out_w, f->out_h); return false; }
        p->t->set_ui(p, NVSDK_NGX_Parameter_CreationNodeMask, 1);
        p->t->set_ui(p, NVSDK_NGX_Parameter_VisibilityNodeMask, 1);
        p->t->set_ui(p, NVSDK_NGX_Parameter_Width, (unsigned)f->in_w);
        p->t->set_ui(p, NVSDK_NGX_Parameter_Height, (unsigned)f->in_h);
        p->t->set_ui(p, NVSDK_NGX_Parameter_OutWidth, (unsigned)f->out_w);
        p->t->set_ui(p, NVSDK_NGX_Parameter_OutHeight, (unsigned)f->out_h);
        p->t->set_i(p, NVSDK_NGX_Parameter_PerfQualityValue, k_ngx_mode[mode].value);
        p->t->set_i(p, NVSDK_NGX_Parameter_DLSS_Feature_Create_Flags,
                    NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes | NVSDK_NGX_DLSS_Feature_Flags_DepthInverted | NVSDK_NGX_DLSS_Feature_Flags_AutoExposure);
        p->t->set_i(p, NVSDK_NGX_Parameter_DLSS_Enable_Output_Subrects, 0);
        p->t->set_ui(p, k_ngx_mode[mode].hint, (unsigned)preset[u->model]);
        r = g_ngx[u->dev.api].create(list, NVSDK_NGX_Feature_SuperSampling, p, &h);
        if (!ngx_ok(r) || !h) { snprintf(err, n, "DLSS for %dx%d to %dx%d: %s (0x%08X)", f->in_w, f->in_h, f->out_w, f->out_h, ngx_text(r), (unsigned)r); return false; }
        u->v[f->view].ctx = h;
        made = true;
    }
#ifdef NR_VULKAN
    if (u->dev.api == NR_UPS_VULKAN) {
        dlss_vk_image(&vk[0], &f->color, VK_FORMAT_R16G16B16A16_SFLOAT, f->in_w, f->in_h, false);
        dlss_vk_image(&vk[1], &f->output, VK_FORMAT_R16G16B16A16_SFLOAT, f->out_w, f->out_h, true);
        dlss_vk_image(&vk[2], &f->depth, VK_FORMAT_R32_SFLOAT, f->in_w, f->in_h, false);
        dlss_vk_image(&vk[3], &f->motion, VK_FORMAT_R16G16B16A16_SFLOAT, f->in_w, f->in_h, false);
        dlss_vk_image(&vk[4], &f->mask, VK_FORMAT_R16G16B16A16_SFLOAT, f->in_w, f->in_h, false);
        p->t->set_ptr(p, NVSDK_NGX_Parameter_DLSS_Input_Bias_Current_Color_Mask, &vk[4]);
        p->t->set_ptr(p, NVSDK_NGX_Parameter_Color, &vk[0]);
        p->t->set_ptr(p, NVSDK_NGX_Parameter_Output, &vk[1]);
        p->t->set_ptr(p, NVSDK_NGX_Parameter_Depth, &vk[2]);
        p->t->set_ptr(p, NVSDK_NGX_Parameter_MotionVectors, &vk[3]);
    } else
#endif
    {
        p->t->set_d3d12(p, NVSDK_NGX_Parameter_Color, f->color.image);
        p->t->set_d3d12(p, NVSDK_NGX_Parameter_Output, f->output.image);
        p->t->set_d3d12(p, NVSDK_NGX_Parameter_Depth, f->depth.image);
        p->t->set_d3d12(p, NVSDK_NGX_Parameter_MotionVectors, f->motion.image);
        p->t->set_d3d12(p, NVSDK_NGX_Parameter_DLSS_Input_Bias_Current_Color_Mask, f->mask.image);
    }
    p->t->set_f(p, NVSDK_NGX_Parameter_Jitter_Offset_X, f->jitter[0]);
    p->t->set_f(p, NVSDK_NGX_Parameter_Jitter_Offset_Y, f->jitter[1]);
    p->t->set_i(p, NVSDK_NGX_Parameter_Reset, f->reset || made ? 1 : 0);
    p->t->set_f(p, NVSDK_NGX_Parameter_MV_Scale_X, 1.0f);
    p->t->set_f(p, NVSDK_NGX_Parameter_MV_Scale_Y, 1.0f);
    p->t->set_f(p, NVSDK_NGX_Parameter_FrameTimeDeltaInMsec, f->ms);
    p->t->set_ui(p, NVSDK_NGX_Parameter_DLSS_Render_Subrect_Dimensions_Width, (unsigned)f->in_w);
    p->t->set_ui(p, NVSDK_NGX_Parameter_DLSS_Render_Subrect_Dimensions_Height, (unsigned)f->in_h);
    p->t->set_f(p, NVSDK_NGX_Parameter_DLSS_Pre_Exposure, 1.0f);
    p->t->set_f(p, NVSDK_NGX_Parameter_DLSS_Exposure_Scale, 1.0f);
    r = g_ngx[u->dev.api].evaluate(list, h, p, NULL);
    if (!ngx_ok(r)) { snprintf(err, n, "DLSS: %s (0x%08X)", ngx_text(r), (unsigned)r); return false; }
    return true;
}
#endif

/* ------------------------------------------------------------ AMD FSR 2/3/4 */

#ifdef NR_FFX_SDK

/* one library for each API */
static struct ffx_lib {
    library lib;
    PfnFfxCreateContext create;
    PfnFfxDestroyContext destroy;
    PfnFfxQuery query;
    PfnFfxDispatch dispatch;
} g_ffx[NR_UPS_APIS];

static void ffx_log(uint32_t type, const wchar_t *message)
{
    char t[600];
    if (!message || WideCharToMultiByte(CP_UTF8, 0, message, -1, t, sizeof(t), NULL, NULL) <= 0) return;
    if (type == FFX_API_MESSAGE_TYPE_ERROR) NR_WARN("fsr", "%s", t);
    else NR_DBG("fsr", "%s", t);
}

#ifdef NR_VULKAN
static void vk_context(const nr_ups *u, VkDeviceContext *c)
{
    memset(c, 0, sizeof(*c));
    memcpy(&c->vkDevice, &u->dev.device, sizeof(void *));
    memcpy(&c->vkPhysicalDevice, &u->dev.card, sizeof(void *));
    memcpy(&c->vkDeviceProcAddr, &u->dev.get_device_proc, sizeof(void *));
}
#endif

static bool fsr_open(nr_ups *u, char *err, size_t n)
{
    struct ffxQueryDescGetVersions q;
    struct ffx_lib *F = &g_ffx[u->dev.api];
    const char *const file = nr_upscaler_library(u->which, api_name(u));
    char path[1100];
    wchar_t w[1100];
    uint64_t id[32], count = 32;
    const char *name[32];
    const int major = u->which == GFX_UPSCALER_FSR2 ? 2 : u->which == GFX_UPSCALER_FSR3 ? 3 : 4;
    uint64_t i;
#ifdef NR_VULKAN
    VkDeviceContext vc;
#endif
    if (!nr_upscaler_library_path(u->which, api_name(u), path, sizeof(path))) { snprintf(err, n, "%s is missing", file); return false; }
    if (!F->lib) {
        F->lib = wide(path, w, 1100) ? open_lib(w) : NULL;
        if (!F->lib) { snprintf(err, n, "%s cannot be loaded (error %lu)", file, GetLastError()); return false; }
        if (!sym(F->lib, "ffxCreateContext", &F->create) || !sym(F->lib, "ffxDestroyContext", &F->destroy) || !sym(F->lib, "ffxQuery", &F->query) || !sym(F->lib, "ffxDispatch", &F->dispatch)) {
            snprintf(err, n, "%s is not the library of the AMD FSR SDK 2.x", file);
            FreeLibrary(F->lib);
            memset(F, 0, sizeof(*F));
            return false;
        }
    }
    memset(&q, 0, sizeof(q));
    q.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;
    q.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
    q.device = u->dev.device;
#ifdef NR_VULKAN
    if (u->dev.api == NR_UPS_VULKAN) { vk_context(u, &vc); q.device = &vc; }
#endif
    q.outputCount = &count;
    q.versionIds = id;
    q.versionNames = name;
    if (F->query(NULL, &q.header) != FFX_API_RETURN_OK) { snprintf(err, n, "%s does not say which versions it has", file); return false; }
    /* the newest version of the family asked for; the library lists only what
     * the card can run */
    for (i = 0; i < count && i < 32; i++) {
        NR_DBG("fsr", "the library offers FSR %s", name[i] ? name[i] : "?");
        if (name[i] && atoi(name[i]) == major && !u->version) {
            u->version = id[i];
            snprintf(u->name, sizeof(u->name), "AMD FSR %.32s", name[i]);
        }
    }
    if (!u->version) { snprintf(err, n, "FSR %d is not offered for this card", major); return false; }
    return true;
}

static struct FfxApiResource fsr_res(void *res, uint32_t format, int w, int h, uint32_t state, uint32_t usage)
{
    struct FfxApiResource r;
    memset(&r, 0, sizeof(r));
    r.resource = res;
    r.state = state;
    r.description.type = FFX_API_RESOURCE_TYPE_TEXTURE2D;
    r.description.format = format;
    r.description.width = (uint32_t)w;
    r.description.height = (uint32_t)h;
    r.description.depth = 1;
    r.description.mipCount = 1;
    r.description.usage = usage;
    return r;
}

static bool fsr_run(nr_ups *u, void *list, const nr_ups_frame *f, char *err, size_t n)
{
    ffxContext ctx = u->v[f->view].ctx;
    struct ffxDispatchDescUpscale d;
    bool made = false;
    ffxReturnCode_t r;
    if (!ctx) {
        struct ffxCreateContextDescUpscale c;
        struct ffxCreateBackendDX12Desc b;
        struct ffxOverrideVersion o;
        struct ffxCreateContextDescUpscaleVersion v;
#ifdef NR_VULKAN
        struct ffxCreateBackendVKDesc k;
#endif
        memset(&c, 0, sizeof(c)); memset(&b, 0, sizeof(b)); memset(&o, 0, sizeof(o)); memset(&v, 0, sizeof(v));
        c.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
        c.header.pNext = &b.header;
        c.flags = FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_DEPTH_INVERTED | FFX_UPSCALE_ENABLE_DEPTH_INFINITE | FFX_UPSCALE_ENABLE_AUTO_EXPOSURE;
#ifdef NR_TEST_HOOKS
        c.flags |= FFX_UPSCALE_ENABLE_DEBUG_CHECKING;
#endif
        c.maxRenderSize.width = (uint32_t)f->in_w; c.maxRenderSize.height = (uint32_t)f->in_h;
        c.maxUpscaleSize.width = (uint32_t)f->out_w; c.maxUpscaleSize.height = (uint32_t)f->out_h;
        c.fpMessage = ffx_log;
        b.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
        b.header.pNext = &o.header;
        b.device = (ID3D12Device *)u->dev.device;
#ifdef NR_VULKAN
        if (u->dev.api == NR_UPS_VULKAN) {
            memset(&k, 0, sizeof(k));
            k.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
            k.header.pNext = &o.header;
            vk_context(u, &k.deviceContext);
            c.header.pNext = &k.header;
        }
#endif
        o.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION;
        o.header.pNext = &v.header;
        o.versionId = u->version;
        v.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION;
        v.version = FFX_UPSCALER_VERSION;
        r = g_ffx[u->dev.api].create(&ctx, &c.header, NULL);
        if (r != FFX_API_RETURN_OK || !ctx) { snprintf(err, n, "%s for %dx%d to %dx%d: error %u", u->name, f->in_w, f->in_h, f->out_w, f->out_h, (unsigned)r); return false; }
        u->v[f->view].ctx = ctx;
        made = true;
    }
    memset(&d, 0, sizeof(d));
    d.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
    d.commandList = list;
    d.color = fsr_res(f->color.image, FFX_API_SURFACE_FORMAT_R16G16B16A16_FLOAT, f->in_w, f->in_h, FFX_API_RESOURCE_STATE_COMPUTE_READ, FFX_API_RESOURCE_USAGE_READ_ONLY);
    d.depth = fsr_res(f->depth.image, FFX_API_SURFACE_FORMAT_R32_FLOAT, f->in_w, f->in_h, FFX_API_RESOURCE_STATE_COMPUTE_READ, FFX_API_RESOURCE_USAGE_READ_ONLY);
    d.motionVectors = fsr_res(f->motion.image, FFX_API_SURFACE_FORMAT_R16G16B16A16_FLOAT, f->in_w, f->in_h, FFX_API_RESOURCE_STATE_COMPUTE_READ, FFX_API_RESOURCE_USAGE_READ_ONLY);
    d.reactive = fsr_res(f->mask.image, FFX_API_SURFACE_FORMAT_R16G16B16A16_FLOAT, f->in_w, f->in_h, FFX_API_RESOURCE_STATE_COMPUTE_READ, FFX_API_RESOURCE_USAGE_READ_ONLY);
    d.output = fsr_res(f->output.image, FFX_API_SURFACE_FORMAT_R16G16B16A16_FLOAT, f->out_w, f->out_h, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS, FFX_API_RESOURCE_USAGE_UAV);
    d.jitterOffset.x = f->jitter[0]; d.jitterOffset.y = f->jitter[1];
    d.motionVectorScale.x = d.motionVectorScale.y = 1.0f;
    d.renderSize.width = (uint32_t)f->in_w; d.renderSize.height = (uint32_t)f->in_h;
    d.upscaleSize.width = (uint32_t)f->out_w; d.upscaleSize.height = (uint32_t)f->out_h;
    d.frameTimeDelta = f->ms;
    d.preExposure = 1.0f;
    d.reset = f->reset || made;
    /* reversed depth without a far plane: near and far change places */
    d.cameraNear = FLT_MAX;
    d.cameraFar = f->near_z;
    d.cameraFovAngleVertical = f->fov_y;
    d.viewSpaceToMetersFactor = 1.0f;
    r = g_ffx[u->dev.api].dispatch(&ctx, &d.header);
    if (r != FFX_API_RETURN_OK) { snprintf(err, n, "%s: error %u", u->name, (unsigned)r); return false; }
    return true;
}
#endif

/* ------------------------------------------------------------ both */

static void drop(nr_ups *u, int v)
{
    if (!u->v[v].ctx) return;
#ifdef NR_DLSS_SDK
    if (u->which == GFX_UPSCALER_DLSS) g_ngx[u->dev.api].release((NVSDK_NGX_Handle *)u->v[v].ctx);
#endif
#ifdef NR_FFX_SDK
    if (u->which != GFX_UPSCALER_DLSS) g_ffx[u->dev.api].destroy(&u->v[v].ctx, NULL);
#endif
    memset(&u->v[v], 0, sizeof(u->v[v]));
}

nr_ups *nr_ups_open(const nr_ups_device *device, nr_gfx_upscaler which, nr_gfx_dlss_model model, char *err, size_t n)
{
    nr_ups *u;
    bool ok = false;
    if (n) err[0] = 0;
    if (which == GFX_UPSCALER_OFF || !nr_upscaler_backend_available(which)) { nr_strlcpy(err, nr_upscaler_backend_note(which), n); return NULL; }
    u = (nr_ups *)calloc(1, sizeof(*u));
    if (!u) { nr_strlcpy(err, "out of memory", n); return NULL; }
    u->dev = *device; u->which = which; u->model = model;
#ifdef NR_DLSS_SDK
    if (which == GFX_UPSCALER_DLSS) ok = dlss_open(u, err, n);
#endif
#ifdef NR_FFX_SDK
    if (which != GFX_UPSCALER_DLSS) ok = fsr_open(u, err, n);
#endif
    if (!ok) { nr_ups_close(u); return NULL; }
    return u;
}

bool nr_ups_resizes(const nr_ups *u, const nr_ups_frame *f)
{
    int v = f->view;
    return u->v[v].ctx && (u->v[v].in_w != f->in_w || u->v[v].in_h != f->in_h || u->v[v].out_w != f->out_w || u->v[v].out_h != f->out_h);
}

bool nr_ups_run(nr_ups *u, void *list, const nr_ups_frame *f, char *err, size_t n)
{
    int v = f->view;
    bool ok = false;
    if (v < 0 || v >= VIEWS) return false;
    if (nr_ups_resizes(u, f)) drop(u, v);
    u->v[v].in_w = f->in_w; u->v[v].in_h = f->in_h; u->v[v].out_w = f->out_w; u->v[v].out_h = f->out_h;
    if (n) err[0] = 0;
    (void)list;
#ifdef NR_DLSS_SDK
    if (u->which == GFX_UPSCALER_DLSS) ok = dlss_run(u, list, f, err, n);
#endif
#ifdef NR_FFX_SDK
    if (u->which != GFX_UPSCALER_DLSS) ok = fsr_run(u, list, f, err, n);
#endif
    return ok;
}

void nr_ups_close(nr_ups *u)
{
    int v;
    if (!u) return;
    for (v = 0; v < VIEWS; v++) drop(u, v);
#ifdef NR_DLSS_SDK
    if (u->params) {
        g_ngx[u->dev.api].destroy((ngx_params *)u->params);
        g_ngx[u->dev.api].shutdown(u->dev.device);
    }
#endif
    free(u);
}

unsigned nr_ups_vulkan_extensions(const char *const **instance, unsigned *ninstance, const char *const **device)
{
#ifdef NR_DLSS_SDK
    int(NGX_CALL *ask)(unsigned *, const char ***, unsigned *, const char ***);
    char path[1100], err[200];
    const char **a = NULL, **b = NULL;
    unsigned na = 0, nb = 0;
    if (nr_upscaler_library_path(GFX_UPSCALER_DLSS, "vulkan", path, sizeof(path)) && ngx_find(err, sizeof(err)) &&
        sym(g_ngx_lib, "NVSDK_NGX_VULKAN_RequiredExtensions", &ask) && ngx_ok(ask(&na, &a, &nb, &b))) {
        *instance = a; *ninstance = na; *device = b;
        return nb;
    }
#endif
    *instance = *device = NULL;
    *ninstance = 0;
    return 0;
}
