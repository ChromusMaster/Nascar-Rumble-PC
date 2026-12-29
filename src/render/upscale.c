/* Temporal upscalers: rules only (see upscale.h). */
#include "upscale.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

const char *nr_upscaler_name(nr_gfx_upscaler u)
{
    static const char *const n[GFX_UPSCALER_COUNT] = { "off", "dlss", "fsr2", "fsr3", "fsr4" };
    return u >= 0 && u < GFX_UPSCALER_COUNT ? n[u] : "off";
}

const char *nr_upscaler_label(nr_gfx_upscaler u)
{
    static const char *const n[GFX_UPSCALER_COUNT] = { "off", "NVIDIA DLSS", "AMD FSR 2", "AMD FSR 3", "AMD FSR 4" };
    return u >= 0 && u < GFX_UPSCALER_COUNT ? n[u] : "off";
}

const char *nr_upscale_mode_name(nr_gfx_upscale_mode m)
{
    static const char *const n[GFX_UPSCALE_COUNT] = { "native", "quality", "balanced", "performance", "ultra_performance" };
    return m >= 0 && m < GFX_UPSCALE_COUNT ? n[m] : "quality";
}

const char *nr_dlss_model_name(nr_gfx_dlss_model m)
{
    static const char *const n[GFX_DLSS_MODEL_COUNT] = { "default", "k", "l", "m" };
    return m >= 0 && m < GFX_DLSS_MODEL_COUNT ? n[m] : "default";
}

const char *nr_frame_gen_name(nr_gfx_frame_gen f)
{
    static const char *const n[GFX_FG_COUNT] = { "off", "2x", "3x", "4x" };
    return f >= 0 && f < GFX_FG_COUNT ? n[f] : "off";
}

bool nr_upscaler_gpu_ok(const nr_gpu_caps *gpu, nr_gfx_upscaler u)
{
    switch (u) {
    case GFX_UPSCALER_DLSS: return gpu->vendor_id == NR_PCI_VENDOR_NVIDIA && gpu->rtx_series >= 20;
    case GFX_UPSCALER_FSR2: case GFX_UPSCALER_FSR3: return true;        /* vendor-neutral */
    case GFX_UPSCALER_FSR4: return gpu->vendor_id == NR_PCI_VENDOR_AMD && gpu->rdna >= 2;
    default: return false;
    }
}

static bool is(const char *r, const char *name) { return r && nr_strcasecmp(r, name) == 0; }

bool nr_upscaler_renderer_ok(nr_gfx_upscaler u, const char *renderer)
{
    if (u <= GFX_UPSCALER_OFF || u >= GFX_UPSCALER_COUNT) return false;
#ifdef _WIN32
    return is(renderer, "d3d12") || is(renderer, "vulkan");
#else
    return u == GFX_UPSCALER_DLSS && is(renderer, "vulkan");      /* AMD's library is only made for Windows */
#endif
}

bool nr_upscale_mode_ok(nr_gfx_upscaler u, nr_gfx_upscale_mode m)
{
    if (m < 0 || m >= GFX_UPSCALE_COUNT || u == GFX_UPSCALER_OFF) return false;
    if (m == GFX_UPSCALE_NATIVE) return u != GFX_UPSCALER_FSR2;          /* FSR 2.2 has no native AA mode */
    return true;
}

nr_gfx_frame_gen nr_frame_gen_max(const nr_gpu_caps *gpu, nr_gfx_upscaler u, const char *renderer)
{
    (void)gpu; (void)u; (void)renderer;
    return GFX_FG_OFF;      /* not implemented for any of them */
}

float nr_upscale_ratio(nr_gfx_upscaler u, nr_gfx_upscale_mode m)
{
    /* per-axis scale of the render resolution, as published by each SDK */
    bool dlss = u == GFX_UPSCALER_DLSS;
    switch (m) {
    case GFX_UPSCALE_NATIVE: return 1.0f;
    case GFX_UPSCALE_QUALITY: return dlss ? 2.0f / 3.0f : 1.0f / 1.5f;
    case GFX_UPSCALE_BALANCED: return dlss ? 0.58f : 1.0f / 1.7f;
    case GFX_UPSCALE_PERFORMANCE: return 0.5f;
    case GFX_UPSCALE_ULTRA_PERFORMANCE: return 1.0f / 3.0f;
    default: return 1.0f;
    }
}

void nr_upscale_input_size(nr_gfx_upscaler u, nr_gfx_upscale_mode m, int out_w, int out_h, int *in_w, int *in_h)
{
    float k = nr_upscale_ratio(u, m);
    int w = (int)((float)out_w * k + 0.5f), h = (int)((float)out_h * k + 0.5f);
    *in_w = w < 1 ? 1 : w;
    *in_h = h < 1 ? 1 : h;
}

void nr_upscale_plan(nr_gfx_settings *s, int win_w, int win_h, int max_scale)
{
    int w = win_w, h = win_h, S;
    float kx, ky, k;
    s->upscale_out = 0.0f;
    if (s->upscaler == GFX_UPSCALER_OFF || win_w <= 0 || win_h <= 0) return;
    /* the picture's place in the window */
    if (s->aspect != GFX_AR_STRETCH) {
        int ax = s->aspect == GFX_AR_16_9 ? 16 : 4, ay = s->aspect == GFX_AR_16_9 ? 9 : 3;
        if ((long long)win_w * ay > (long long)win_h * ax) w = (int)((long long)win_h * ax / ay);
        else h = (int)((long long)win_w * ay / ax);
    }
    /* the same enlargement both ways, as the upscalers ask: the wider picture
     * of widescreen gets more lines than the window and loses them after */
    kx = (float)w / 320.0f; ky = (float)h / 240.0f;
    k = kx > ky ? kx : ky;
    if (max_scale > 8) max_scale = 8;
    if (max_scale < 1) max_scale = 1;
    S = (int)ceilf(k * nr_upscale_ratio(s->upscaler, s->upscale_mode) - 0.02f);
    if (S < 1) S = 1;
    if (S > max_scale) S = max_scale;
    if (k < (float)S) k = (float)S;                 /* never smaller than what was drawn */
    if (k > (float)S * 3.0f) k = (float)S * 3.0f;   /* the most any of them enlarges */
    if (s->upscale_mode == GFX_UPSCALE_NATIVE) k = (float)S;
    s->internal_scale = S;
    s->antialias = 1;
    s->msaa = 1;
    s->upscale_out = k;
}

void nr_upscale_lower(nr_gfx_settings *s, int internal_scale)
{
    if (internal_scale < 1) internal_scale = 1;
    if (internal_scale < s->internal_scale) s->internal_scale = internal_scale;
    if (s->upscale_out > (float)s->internal_scale * 3.0f) s->upscale_out = (float)s->internal_scale * 3.0f;
}

bool nr_upscaler_backend_available(nr_gfx_upscaler u)
{
#ifdef NR_DLSS_SDK
    if (u == GFX_UPSCALER_DLSS) return true;
#endif
#ifdef NR_FFX_SDK
    if (u == GFX_UPSCALER_FSR2 || u == GFX_UPSCALER_FSR3 || u == GFX_UPSCALER_FSR4) return true;
#endif
    (void)u;
    return false;
}

const char *nr_upscaler_library(nr_gfx_upscaler u, const char *renderer)
{
#ifdef _WIN32
    if (u != GFX_UPSCALER_DLSS) return is(renderer, "vulkan") ? "amd_fidelityfx_upscaler_vk.dll" : "amd_fidelityfx_upscaler_dx12.dll";
    return "nvngx_dlss.dll";
#else
    (void)u; (void)renderer;
    return "libnvidia-ngx-dlss.so";
#endif
}

#ifndef _WIN32
/* the file carries its version: libnvidia-ngx-dlss.so.310.9.16 */
typedef struct { const char *name; char found[128]; } versioned;
static void find_version(void *user, const char *name, bool is_dir)
{
    versioned *v = (versioned *)user;
    size_t l = strlen(v->name);
    if (!is_dir && strncmp(name, v->name, l) == 0 && (!name[l] || name[l] == '.')) nr_strlcpy(v->found, name, sizeof(v->found));
}
#endif

bool nr_upscaler_library_path(nr_gfx_upscaler u, const char *renderer, char *out, size_t n)
{
    char dir[1024];
    nr_exe_dir(dir, sizeof(dir));
#ifdef _WIN32
    nr_path_join(out, n, dir, nr_upscaler_library(u, renderer));
    return nr_file_exists(out);
#else
    {
        versioned v;
        v.name = nr_upscaler_library(u, renderer);
        v.found[0] = 0;
        nr_list_dir(dir, find_version, &v);
        nr_path_join(out, n, dir, v.found[0] ? v.found : v.name);
        return v.found[0] != 0;
    }
#endif
}

bool nr_upscaler_library_present(nr_gfx_upscaler u, const char *renderer)
{
    char path[1200];
    return nr_upscaler_library_path(u, renderer, path, sizeof(path));
}

const char *nr_upscaler_backend_note(nr_gfx_upscaler u)
{
    if (nr_upscaler_backend_available(u)) return "";
    return u == GFX_UPSCALER_DLSS ? "this build was made without the NVIDIA DLSS SDK (-DNR_DLSS=ON)" : "this build was made without the AMD FSR SDK (-DNR_FFX=ON)";
}

static void add_why(char *why, size_t n, const char *text)
{
    size_t l;
    if (!why || !n) return;
    l = strlen(why);
    if (l && l + 2 < n) { why[l++] = ';'; why[l++] = ' '; why[l] = 0; }
    nr_strlcpy(why + l, text, n - l);
}

bool nr_upscale_sanitize(nr_gfx_settings *s, const nr_gpu_caps *gpu, const char *renderer, char *why, size_t n)
{
    bool changed = false;
    nr_gfx_frame_gen fmax;
    if (why && n) why[0] = 0;
    if (s->upscaler < 0 || s->upscaler >= GFX_UPSCALER_COUNT) { s->upscaler = GFX_UPSCALER_OFF; changed = true; }
    if (s->upscale_mode < 0 || s->upscale_mode >= GFX_UPSCALE_COUNT) { s->upscale_mode = GFX_UPSCALE_QUALITY; changed = true; }
    if (s->dlss_model < 0 || s->dlss_model >= GFX_DLSS_MODEL_COUNT) { s->dlss_model = GFX_DLSS_MODEL_DEFAULT; changed = true; }
    if (s->frame_gen < 0 || s->frame_gen >= GFX_FG_COUNT) { s->frame_gen = GFX_FG_OFF; changed = true; }
    if (s->upscaler == GFX_UPSCALER_OFF) {
        if (s->frame_gen != GFX_FG_OFF) { s->frame_gen = GFX_FG_OFF; changed = true; }
        return changed;
    }
    if (!nr_upscaler_gpu_ok(gpu, s->upscaler)) {
        char t[160];
        snprintf(t, sizeof(t), "%s is not supported by this GPU", nr_upscaler_label(s->upscaler));
        add_why(why, n, t);
        s->upscaler = GFX_UPSCALER_OFF; s->frame_gen = GFX_FG_OFF;
        return true;
    }
    if (!nr_upscaler_renderer_ok(s->upscaler, renderer)) {
        char t[160];
        #ifdef _WIN32
        snprintf(t, sizeof(t), "%s needs the Direct3D 12 or the Vulkan renderer", nr_upscaler_label(s->upscaler));
#else
        snprintf(t, sizeof(t), s->upscaler == GFX_UPSCALER_DLSS ? "%s needs the Vulkan renderer" : "%s exists for Windows only", nr_upscaler_label(s->upscaler));
#endif
        add_why(why, n, t);
        s->upscaler = GFX_UPSCALER_OFF; s->frame_gen = GFX_FG_OFF;
        return true;
    }
    if (!nr_upscale_mode_ok(s->upscaler, s->upscale_mode)) {
        add_why(why, n, "this mode is not available with the upscaler: Quality used");
        s->upscale_mode = GFX_UPSCALE_QUALITY; changed = true;
    }
    fmax = nr_frame_gen_max(gpu, s->upscaler, renderer);
    if (s->frame_gen > fmax) {
        add_why(why, n, "frame generation is not implemented");
        s->frame_gen = fmax; changed = true;
    }
    if (!nr_upscaler_backend_available(s->upscaler)) {
        add_why(why, n, nr_upscaler_backend_note(s->upscaler));
        s->upscaler = GFX_UPSCALER_OFF; s->frame_gen = GFX_FG_OFF; changed = true;
    }
    if (s->upscaler != GFX_UPSCALER_OFF && s->fsr1) {
        add_why(why, n, "FSR 1.0 is left out: the upscaler already makes the picture as large as the window");
        s->fsr1 = false; changed = true;
    }
    return changed;
}
