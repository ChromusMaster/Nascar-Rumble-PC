/* AMD FidelityFX CAS: rules (see cas.h); the passes are in the renderers. */
#include "cas.h"

#include <stdio.h>
#include <string.h>

bool nr_cas_backend_available(void)
{
#ifdef NR_CAS_SDK
    return true;
#else
    return false;
#endif
}

const char *nr_cas_backend_note(void)
{
#ifdef NR_CAS_SDK
    return "CAS runs on the OpenGL and Direct3D 9/10/11/12 renderers";
#else
    return "this build does not include CAS (it needs the AMD FidelityFX-CAS code at build time: -DNR_CAS=ON -DNR_CAS_SDK_DIR=<folder>)";
#endif
}

bool nr_cas_renderer_ok(const char *renderer)
{
    return renderer && nr_strcasecmp(renderer, "software") != 0 &&
           (nr_strcasecmp(renderer, "auto") == 0 || nr_strcasecmp(renderer, "opengl") == 0 || nr_strcasecmp(renderer, "vulkan") == 0 || nr_strcasecmp(renderer, "d3d9") == 0 ||
            nr_strcasecmp(renderer, "d3d10") == 0 || nr_strcasecmp(renderer, "d3d11") == 0 || nr_strcasecmp(renderer, "d3d12") == 0);
}

float nr_cas_clamp_sharpness(float s)
{
    if (!(s >= 0.0f)) return 0.0f;   /* also NaN */
    if (s > 1.0f) return 1.0f;
    return s;
}

bool nr_cas_sanitize(nr_gfx_settings *s, const char *renderer, char *why, size_t n)
{
    if (why && n) why[0] = 0;
    s->cas_sharpness = nr_cas_clamp_sharpness(s->cas_sharpness);
    if (!s->cas) return false;
    if (!nr_cas_renderer_ok(renderer)) {
        if (why && n) snprintf(why, n, "CAS needs a GPU renderer (OpenGL or Direct3D)");
    } else if (s->fsr1) {
        if (why && n) snprintf(why, n, "CAS is not applied with FSR 1.0, which already sharpens (RCAS)");
    } else if (!nr_cas_backend_available()) {
        if (why && n) nr_strlcpy(why, nr_cas_backend_note(), n);
    } else {
        return false;
    }
    s->cas = false;
    return true;
}
