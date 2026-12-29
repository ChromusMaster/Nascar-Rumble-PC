/* AMD FSR 1.0 window scaling: rules (see fsr1.h); the passes are in the
 * renderers. */
#include "fsr1.h"

#include <stdio.h>
#include <string.h>

bool nr_fsr1_backend_available(void)
{
#ifdef NR_FSR_SDK
    return true;
#else
    return false;
#endif
}

const char *nr_fsr1_backend_note(void)
{
#ifdef NR_FSR_SDK
    return "FSR 1.0 runs on the OpenGL and Direct3D 10/11/12 renderers";
#else
    return "this build does not include FSR 1.0 (it needs the AMD FidelityFX-FSR code at build time: -DNR_FSR=ON -DNR_FSR_SDK_DIR=<folder>)";
#endif
}

bool nr_fsr1_renderer_ok(const char *renderer)
{
    if (!renderer) return false;
    return nr_strcasecmp(renderer, "auto") == 0 || nr_strcasecmp(renderer, "opengl") == 0 || nr_strcasecmp(renderer, "vulkan") == 0 ||
           nr_strcasecmp(renderer, "d3d10") == 0 || nr_strcasecmp(renderer, "d3d11") == 0 || nr_strcasecmp(renderer, "d3d12") == 0;
}

bool nr_fsr1_applies(int in_w, int in_h, int out_w, int out_h)
{
    if (in_w <= 0 || in_h <= 0 || out_w <= 0 || out_h <= 0) return false;
    if (out_w < in_w || out_h < in_h) return false;
    return out_w > in_w || out_h > in_h;
}

float nr_fsr1_clamp_sharpness(float stops)
{
    if (!(stops >= NR_FSR1_SHARPNESS_MIN)) return NR_FSR1_SHARPNESS_MIN;   /* also NaN */
    if (stops > NR_FSR1_SHARPNESS_MAX) return NR_FSR1_SHARPNESS_MAX;
    return stops;
}

bool nr_fsr1_sanitize(nr_gfx_settings *s, const char *renderer, bool backend, char *why, size_t n)
{
    if (why && n) why[0] = 0;
    s->fsr1_sharpness = nr_fsr1_clamp_sharpness(s->fsr1_sharpness);
    if (!s->fsr1) return false;
    if (!nr_fsr1_renderer_ok(renderer)) {
        if (why && n) snprintf(why, n, "FSR 1.0 needs the OpenGL or Direct3D 10/11/12 renderer");
        s->fsr1 = false;
        return true;
    }
    if (!backend) {
        if (why && n) nr_strlcpy(why, nr_fsr1_backend_note(), n);
        s->fsr1 = false;
        return true;
    }
    return false;
}
