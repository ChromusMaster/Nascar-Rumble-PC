/* AMD FidelityFX CAS and FSR 1.0: embedded sources and pass selection
 * (see ffx.h). */
#include "ffx.h"
#include "fsr1.h"

#include <stdlib.h>
#include <string.h>

const char *nr_ffx_source(nr_ffx_src which)
{
    switch (which) {
#ifdef NR_CAS_SDK
    case NR_FFX_CAS_A: return (const char *)nr_ffx_cas_a_h;
    case NR_FFX_CAS_H: return (const char *)nr_ffx_cas_h;
#endif
#ifdef NR_FSR_SDK
    case NR_FFX_FSR_A: return (const char *)nr_ffx_fsr_a_h;
    case NR_FFX_FSR1_H: return (const char *)nr_ffx_fsr1_h;
#endif
    default: return NULL;
    }
}

char *nr_ffx_join(const char *const *parts, int n)
{
    size_t total = 1, at = 0;
    char *out;
    int i;
    if (!parts || n < 0) return NULL;
    for (i = 0; i < n; i++) {
        if (!parts[i]) return NULL;
        total += strlen(parts[i]);
    }
    out = (char *)malloc(total);
    if (!out) return NULL;
    for (i = 0; i < n; i++) {
        size_t l = strlen(parts[i]);
        memcpy(out + at, parts[i], l);
        at += l;
    }
    out[at] = 0;
    return out;
}

nr_ffx_plan nr_ffx_plan_frame(const nr_gfx_settings *s, bool fsr1_ready, bool cas_ready, int in_w, int in_h, int out_w, int out_h)
{
    nr_ffx_plan p;
    p.fsr1 = s->fsr1 && fsr1_ready && nr_fsr1_applies(in_w, in_h, out_w, out_h);
    p.cas = s->cas && cas_ready && !s->fsr1 && out_w > 0 && out_h > 0;
    return p;
}
