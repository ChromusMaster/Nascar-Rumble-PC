/* AMD FidelityFX CAS (Contrast Adaptive Sharpening) on the final picture.
 *
 * CAS sharpens each pixel by an amount that depends on the local contrast, so
 * flat areas and strong edges are not over-sharpened. It runs on any GPU and
 * needs no extra data. Here it is an option of the Effects tab, applied after
 * the post-processing effect, with a strength of 0..1.
 *
 * Renderers: OpenGL and Direct3D 9/10/11/12 ("auto" selects one of them); not
 * the software renderer. It is not applied together with FSR 1.0, whose RCAS
 * pass already sharpens. The AMD reference code (ffx_cas.h + ffx_a.h, MIT)
 * stays outside the repository and is embedded by builds configured with
 * -DNR_CAS=ON -DNR_CAS_SDK_DIR=<folder>; other builds log the setting and
 * ignore it (nr_cas_backend_available() is false). The passes are described
 * in ffx.h. */
#ifndef NR_CAS_H
#define NR_CAS_H

#include "gfx.h"

bool nr_cas_backend_available(void);
const char *nr_cas_backend_note(void);
bool nr_cas_renderer_ok(const char *renderer);
float nr_cas_clamp_sharpness(float s);
/* Turns CAS off when the renderer or the build cannot run it, or when FSR 1.0
 * is on. Returns true if something changed; *why (may be NULL) says why. */
bool nr_cas_sanitize(nr_gfx_settings *s, const char *renderer, char *why, size_t n);

#endif
