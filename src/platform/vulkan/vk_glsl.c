/* GLSL of the Vulkan renderer (vk_glsl.h). */
#include "vk_glsl.h"

#include <stdlib.h>
#include <string.h>

#include "../../render/ffx.h"
#include "../gl_shaders.h"

/* what the OpenGL shaders declare, and the same for Vulkan */
static const char *const k_decl[][2] = {
    { "#version 330 core\n", "#version 460\n" },
    { "uniform vec4 U[11];\n", "layout(set = 0, binding = 0, std140) uniform CB { vec4 U[11]; };\n" },
    { "out vec4 v_col; out vec2 v_uv;\n", "layout(location = 0) out vec4 v_col; layout(location = 1) out vec2 v_uv;\n" },
    { "flat out vec4 v_tp; flat out vec4 v_fl; flat out vec4 v_rc; flat out vec4 v_tw;\n",
      "layout(location = 2) flat out vec4 v_tp; layout(location = 3) flat out vec4 v_fl; layout(location = 4) flat out vec4 v_rc; layout(location = 5) flat out vec4 v_tw;\n" },
    { "uniform sampler2D t0;\n", "layout(set = 1, binding = 0) uniform sampler2D t0;\n" },
    { "uniform sampler2D t1;", "layout(set = 1, binding = 1) uniform sampler2D t1;" },
    { "in vec4 v_col; in vec2 v_uv;\n", "layout(location = 0) in vec4 v_col; layout(location = 1) in vec2 v_uv;\n" },
    { "flat in vec4 v_tp; flat in vec4 v_fl; flat in vec4 v_rc; flat in vec4 v_tw;\n",
      "layout(location = 2) flat in vec4 v_tp; layout(location = 3) flat in vec4 v_fl; layout(location = 4) flat in vec4 v_rc; layout(location = 5) flat in vec4 v_tw;\n" },
    { "out vec4 o_col;\n", "layout(location = 0) out vec4 o_col;\n" },
};

/* text with every whole line (or its start) of k_decl replaced; malloc'd */
static char *vulkan(const char *text)
{
    size_t cap = strlen(text) + 2048, n = 0;
    char *out = (char *)malloc(cap);
    if (!out) return NULL;
    while (*text) {
        size_t i, l = strcspn(text, "\n"), a = 0;
        const char *put = NULL;
        if (text[l]) l++;
        for (i = 0; i < NR_ARRAY_COUNT(k_decl); i++) {
            a = strlen(k_decl[i][0]);
            if (strncmp(text, k_decl[i][0], a) == 0) { put = k_decl[i][1]; break; }
        }
        if (put) {
            size_t p = strlen(put);
            memcpy(out + n, put, p);
            n += p;
        } else a = 0;
        memcpy(out + n, text + a, l - a);
        n += l - a;
        text += l;
        if (n + 512 > cap && strlen(text) + n + 1 > cap) { free(out); return NULL; }
    }
    out[n] = 0;
    return out;
}

int nr_vks_rays(int prog)
{
    return prog == NR_FXP_RTSUN ? NR_VKS_RAYS : prog == NR_FXP_RTLIGHT ? NR_VKS_RAYS + 1 : prog == NR_FXP_SSR ? NR_VKS_RAYS + 2 : -1;
}

static char *base(const char *const *part, int n)
{
    char *all = nr_ffx_join(part, n), *r = all ? vulkan(all) : NULL;
    free(all);
    return r;
}

char *nr_vk_source(int which)
{
    static const char *const k_main[] = {
        NULL, "void main() { o_col = ps_prim(); }\n", "void main() { o_col = ps_upload(); }\n", "void main() { o_col = ps_copy(); }\n", "void main() { o_col = ps_fill(); }\n",
        "void main() { o_col = ps_resolve(); }\n", "void main() { o_col = ps_present(); }\n", "void main() { o_col = ps_overlay(); }\n", "void main() { o_col = ps_fxaa(); }\n", k_glsl_scene
    };
    const char *part[7];
    if (which == NR_VKS_VS) return vulkan(k_glsl_vs);
    part[0] = k_glsl_fs_common;
    if (which > NR_VKS_VS && which < NR_VKS_FX) { part[1] = k_main[which]; return base(part, 2); }
    if (which >= NR_VKS_FX && which < NR_VKS_RAYS) return nr_fx_source(NR_FXL_VK, which - NR_VKS_FX, NULL);
    if (which >= NR_VKS_RAYS && which < NR_VKS_COUNT)
        return nr_fx_source(NR_FXL_VKRQ, which == NR_VKS_RAYS ? NR_FXP_RTSUN : which == NR_VKS_RAYS + 1 ? NR_FXP_RTLIGHT : NR_FXP_SSR, NULL);
    if (which < NR_VKS_CAS || which >= NR_VKS_ALL) return NULL;
    part[1] = k_glsl_ffx_defs;
    part[2] = nr_ffx_source(which == NR_VKS_CAS ? NR_FFX_CAS_A : NR_FFX_FSR_A);
    part[3] = which == NR_VKS_CAS ? k_glsl_cas_glue : k_glsl_fsr_glue;
    part[4] = nr_ffx_source(which == NR_VKS_CAS ? NR_FFX_CAS_H : NR_FFX_FSR1_H);
    part[5] = which == NR_VKS_CAS ? k_glsl_cas_main : which == NR_VKS_EASU ? k_glsl_easu_main : k_glsl_rcas_main;
    return part[2] && part[4] ? base(part, 6) : NULL;
}
