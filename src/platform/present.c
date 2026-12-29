/* What a finished frame shows, and settings a renderer can do (present.h). */
#include "present.h"

#include "../render/cas.h"
#include "../render/fsr1.h"
#include "../render/scenefx.h"

#include <string.h>

bool nr_video_create(const char *name, nr_vbackend *b)
{
    if (strcmp(name, "software") == 0) return nr_vb_software_create(b);
    if (strcmp(name, "opengl") == 0) return nr_vb_opengl_create(b);
#ifdef NR_VULKAN
    if (strcmp(name, "vulkan") == 0) return nr_vb_vulkan_create(b);
#endif
#ifdef _WIN32
    if (strcmp(name, "d3d9") == 0) return nr_vb_d3d9_create(b);
    if (strcmp(name, "d3d10") == 0) return nr_vb_d3d10_create(b);
    if (strcmp(name, "d3d11") == 0) return nr_vb_d3d11_create(b);
    if (strcmp(name, "d3d12") == 0) return nr_vb_d3d12_create(b);
#endif
    return false;
}

void nr_present_fill(nr_app *a, const nr_vbackend *vb, int win_w, int win_h, bool allow_hires_24, nr_vpresent *pr)
{
    int nh;
    memset(pr, 0, sizeof(*pr));
    pr->win_w = win_w;
    pr->win_h = win_h;
    if (vb->gpu_hires && a->rec && (allow_hires_24 || !a->rec->display.rgb24)) {
        pr->use_hires = true;
        pr->display = &a->rec->display;
        pr->native_w = a->rec->display.width;
        pr->native_h = a->rec->display.height;
        if (a->rec->display.rgb24) {
            /* 24-bit pictures (movies) come from the console framebuffer */
            pr->picture = nr_app_picture(a, &pr->pic_w, &pr->pic_h, &nh);
        }
    } else {
        pr->picture = nr_app_picture(a, &pr->pic_w, &pr->pic_h, &nh);
        pr->native_h = nh;
        pr->native_w = a->swr_active && a->rec ? a->rec->display.width : pr->pic_w;
    }
    pr->frame = (u32)a->frame;
    pr->pillarbox = a->opt.gfx.widescreen && a->rec && a->rec->display.pillarbox;
}

void nr_video_fit_settings(nr_gfx_settings *g, const char *renderer)
{
    char why[512];
    if (nr_gfx_msaa_sanitize(g, renderer, why, sizeof(why))) NR_WARN("video", "MSAA setting not used: %s", why);
    if (nr_gfx_aniso_sanitize(g, renderer, why, sizeof(why))) NR_WARN("video", "anisotropic filtering not used: %s", why);
    /* before FSR 1.0: it depends on it */
    if (nr_cas_sanitize(g, renderer, why, sizeof(why))) NR_WARN("video", "CAS not used: %s", why);
    if (nr_fsr1_sanitize(g, renderer, nr_fsr1_backend_available(), why, sizeof(why)))
        NR_WARN("video", "FSR 1.0 not used (the scaling filter is used instead): %s", why);
    if (nr_fx_sanitize(g, renderer, why, sizeof(why))) NR_WARN("video", "scene effects not used: %s", why);
}
