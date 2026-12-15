/* AMD FidelityFX Super Resolution 1.0 as a window scaling filter
 * (preparation).
 *
 * FSR 1.0 is a spatial upscaler: EASU (edge-adaptive upsampling) followed by
 * RCAS (sharpening). It needs no motion vectors or depth and runs on any GPU
 * with modern shaders, whatever the vendor. Here it is an alternative to the
 * bilinear/sharp scaling that takes the picture from the internal resolution
 * (320x240 x N) to the window: it never changes what is drawn.
 *
 * What exists today: the settings, the renderer rules, the sharpness range and
 * the cases where FSR applies. No renderer runs the FSR shaders yet
 * (nr_fsr1_backend_available() is false), so the engine logs the setting and
 * uses `scaling` (bilinear by default) instead.
 *
 * Renderers: OpenGL 3.3 and Direct3D 10/11/12 ("auto" selects one of them).
 * Direct3D 9 (Shader Model 3) and the software renderer are not offered.
 * The AMD reference code (ffx_fsr1.h + ffx_a.h, MIT) stays outside the
 * repository: -DNR_FSR=ON -DNR_FSR_SDK_DIR=<folder>. */
#ifndef NR_FSR1_H
#define NR_FSR1_H

#include "gfx.h"

#define NR_FSR1_SHARPNESS_MIN 0.0f   /* sharpest */
#define NR_FSR1_SHARPNESS_MAX 2.0f   /* softest */

bool nr_fsr1_backend_available(void);
const char *nr_fsr1_backend_note(void);
bool nr_fsr1_renderer_ok(const char *renderer);
/* FSR upscales: it applies when the window area is larger than the picture
 * on at least one axis and smaller on none (otherwise `scaling` is used) */
bool nr_fsr1_applies(int in_w, int in_h, int out_w, int out_h);
float nr_fsr1_clamp_sharpness(float stops);
/* Turns FSR off when the renderer or the build cannot run it. Returns true if
 * something changed; *why (may be NULL) says why. */
bool nr_fsr1_sanitize(nr_gfx_settings *s, const char *renderer, bool backend, char *why, size_t n);

#endif
