/* Temporal upscalers and frame generation: rules only (see upscale.h). */
#include "upscale.h"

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

const char *nr_dlss_model_name(nr_gfx_dlss_model m) { return m == GFX_DLSS_MODEL_CNN ? "cnn" : "transformer"; }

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
    case GFX_UPSCALER_FSR4: return gpu->vendor_id == NR_PCI_VENDOR_AMD && gpu->rdna >= 4;
    default: return false;
    }
}

static bool is(const char *r, const char *name) { return r && nr_strcasecmp(r, name) == 0; }

bool nr_upscaler_renderer_ok(nr_gfx_upscaler u, const char *renderer)
{
#ifdef _WIN32
    switch (u) {
    case GFX_UPSCALER_DLSS: return is(renderer, "d3d11") || is(renderer, "d3d12") || is(renderer, "auto");
    case GFX_UPSCALER_FSR2: case GFX_UPSCALER_FSR3: case GFX_UPSCALER_FSR4: return is(renderer, "d3d12");
    default: return false;
    }
#else
    (void)u; (void)renderer;
    return false;   /* Direct3D 11/12 or Vulkan needed; the Linux renderer is OpenGL */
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
    if (!nr_upscaler_gpu_ok(gpu, u) || !nr_upscaler_renderer_ok(u, renderer) || !is(renderer, "d3d12")) return GFX_FG_OFF;
    switch (u) {
    case GFX_UPSCALER_DLSS: return gpu->rtx_series >= 50 ? GFX_FG_4X : gpu->rtx_series >= 40 ? GFX_FG_2X : GFX_FG_OFF;
    case GFX_UPSCALER_FSR3: case GFX_UPSCALER_FSR4: return GFX_FG_2X;
    default: return GFX_FG_OFF;
    }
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

bool nr_upscaler_backend_available(nr_gfx_upscaler u) { (void)u; return false; }

const char *nr_upscaler_backend_note(nr_gfx_upscaler u)
{
    if (u == GFX_UPSCALER_DLSS) {
#ifdef NR_DLSS_SDK
        return "the NVIDIA DLSS SDK was found at build time, but the renderer integration is not implemented yet";
#else
        return "this build has no DLSS renderer (NVIDIA DLSS SDK, -DNR_DLSS=ON, and the renderer integration are needed; not implemented yet)";
#endif
    }
#ifdef NR_FFX_SDK
    return "the AMD FidelityFX SDK was found at build time, but the renderer integration is not implemented yet";
#else
    return "this build has no FSR 2/3/4 renderer (AMD FidelityFX SDK, -DNR_FFX=ON, and the renderer integration are needed; not implemented yet)";
#endif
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
    if (s->dlss_model < 0 || s->dlss_model >= GFX_DLSS_MODEL_COUNT) { s->dlss_model = GFX_DLSS_MODEL_TRANSFORMER; changed = true; }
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
        snprintf(t, sizeof(t), "%s needs the %s renderer", nr_upscaler_label(s->upscaler),
                 s->upscaler == GFX_UPSCALER_DLSS ? "Direct3D 11 or 12" : "Direct3D 12");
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
        add_why(why, n, fmax == GFX_FG_OFF ? "frame generation is not available here (Direct3D 12 and a supported GPU are needed)"
                                           : "this frame generation factor needs a newer GPU");
        s->frame_gen = fmax; changed = true;
    }
    if (!nr_upscaler_backend_available(s->upscaler)) {
        add_why(why, n, nr_upscaler_backend_note(s->upscaler));
        s->upscaler = GFX_UPSCALER_OFF; s->frame_gen = GFX_FG_OFF; changed = true;
    }
    return changed;
}
