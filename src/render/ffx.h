/* AMD FidelityFX CAS and FSR 1.0 in the GPU renderers.
 *
 * The AMD reference code (ffx_a.h with ffx_cas.h or ffx_fsr1.h, MIT licence)
 * is not part of the repository. A build configured with -DNR_CAS=ON and/or
 * -DNR_FSR=ON (see docs/BUILD.md) embeds those headers as text in a file
 * generated in the build folder. Each GPU renderer puts its own shader code
 * around them (texture loads and entry points, in platform/gl_shaders.h and
 * platform/win32/d3d_shaders.h) and compiles the result at run time, like its
 * other shaders. Nothing here reads or changes what the game draws: both
 * passes work on the finished picture.
 *
 * Passes of a frame, in the order AMD asks for (tone mapping and colour
 * before the upscaling/sharpening, screen effects such as CRT, scanlines,
 * grain and vignette after it; the overlay is drawn last, unfiltered). The
 * picture is 8-bit sRGB-encoded (perceptual), which EASU and RCAS expect;
 * CAS linearises it with AMD's gamma 2.0 approximation:
 *   FSR 1.0: picture -> EASU (grades each texel it reads: tone mapping and
 *            colour; enlarges to the window size) -> RCAS -> present
 *            (screen effects only, 1:1)
 *   CAS:     picture -> present (scaling, tone mapping and colour, no
 *            effects) -> CAS -> window, or -> CAS -> present (screen
 *            effects only, 1:1) -> window when an effect is on
 * The game's HUD over a 3D frame does not go through the passes: it is drawn
 * into a layer of its own and put over the result (rlist.h, split). A frame
 * without 3D goes through them whole. */
#ifndef NR_FFX_H
#define NR_FFX_H

#include "gfx.h"

typedef enum {
    NR_FFX_CAS_A = 0,   /* ffx_a.h of the FidelityFX-CAS repository */
    NR_FFX_CAS_H,       /* ffx_cas.h */
    NR_FFX_FSR_A,       /* ffx_a.h of the FidelityFX-FSR repository */
    NR_FFX_FSR1_H,      /* ffx_fsr1.h */
    NR_FFX_SRC_COUNT
} nr_ffx_src;

/* Embedded AMD header text, or NULL when the build does not include it. */
const char *nr_ffx_source(nr_ffx_src which);

/* malloc'd concatenation of parts[0..n-1]; NULL when a part is NULL or
 * memory runs out. The caller frees it. */
char *nr_ffx_join(const char *const *parts, int n);

typedef struct {
    bool fsr1;   /* EASU + RCAS replace the scaling filter */
    bool cas;    /* CAS after the present pass */
} nr_ffx_plan;

/* The passes for a picture of in_w x in_h shown in an area of out_w x out_h,
 * given what the renderer could compile. FSR 1.0 runs only when it enlarges
 * (nr_fsr1_applies); otherwise the `scaling` filter is used. CAS never runs
 * with FSR 1.0 selected, whose RCAS pass already sharpens. */
nr_ffx_plan nr_ffx_plan_frame(const nr_gfx_settings *s, bool fsr1_ready, bool cas_ready, int in_w, int in_h, int out_w, int out_h);

#ifdef NR_CAS_SDK
extern const unsigned char nr_ffx_cas_a_h[], nr_ffx_cas_h[];
#endif
#ifdef NR_FSR_SDK
extern const unsigned char nr_ffx_fsr_a_h[], nr_ffx_fsr1_h[];
#endif

#endif
