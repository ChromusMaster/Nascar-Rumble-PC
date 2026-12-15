/* Temporal upscalers and frame generation (preparation).
 *
 *   Upscaler | GPUs                         | Renderer    | Modes                 | Frame generation
 *   DLSS     | NVIDIA RTX 20 and newer      | D3D 11, 12  | DLAA + Quality..Ultra | 2x on RTX 40+, 3x/4x on RTX 50+ (D3D 12)
 *   FSR 2    | any                          | D3D 12      | Quality..Ultra        | none
 *   FSR 3    | any                          | D3D 12      | Native AA + Q..Ultra  | 2x (D3D 12)
 *   FSR 4    | AMD RDNA 4 (Radeon RX 9000)  | D3D 12      | Native AA + Q..Ultra  | 2x (D3D 12)
 *
 * DLSS 1.0 (no public SDK) and Ray Reconstruction (needs ray tracing) are not
 * offered. The FidelityFX SDK targets Direct3D 12 and Vulkan; this engine has
 * no Vulkan renderer, so FSR 2/3/4 need Direct3D 12. Nothing works on Linux
 * yet (OpenGL only). FSR 1.0 is a window scaling filter, see fsr1.h.
 *
 * All of them need per-pixel depth and motion vectors, which the engine does
 * not produce yet (see docs/GRAPHICS.md). No renderer runs an upscaler today:
 * nr_upscaler_backend_available() is false, so the setting is logged and
 * ignored. The SDKs stay outside the repository (NR_DLSS_SDK_DIR,
 * NR_FFX_SDK_DIR). */
#ifndef NR_UPSCALE_H
#define NR_UPSCALE_H

#include "gfx.h"
#include "gpucaps.h"

const char *nr_upscaler_name(nr_gfx_upscaler u);              /* "off", "dlss", "fsr2", "fsr3", "fsr4" (nrengine.ini) */
const char *nr_upscaler_label(nr_gfx_upscaler u);             /* "NVIDIA DLSS", "AMD FSR 2", ... */
const char *nr_upscale_mode_name(nr_gfx_upscale_mode m);      /* "native", "quality", ... */
const char *nr_dlss_model_name(nr_gfx_dlss_model m);          /* "cnn", "transformer" */
const char *nr_frame_gen_name(nr_gfx_frame_gen f);            /* "off", "2x", "3x", "4x" */

/* the GPU can run this upscaler (whatever the renderer) */
bool nr_upscaler_gpu_ok(const nr_gpu_caps *gpu, nr_gfx_upscaler u);
/* the renderer can host it ("auto" = Direct3D 11 on Windows) */
bool nr_upscaler_renderer_ok(nr_gfx_upscaler u, const char *renderer);
bool nr_upscale_mode_ok(nr_gfx_upscaler u, nr_gfx_upscale_mode m);
/* highest frame generation for this GPU, upscaler and renderer (GFX_FG_OFF = none) */
nr_gfx_frame_gen nr_frame_gen_max(const nr_gpu_caps *gpu, nr_gfx_upscaler u, const char *renderer);

/* render scale per axis (input = output * scale) and the input size */
float nr_upscale_ratio(nr_gfx_upscaler u, nr_gfx_upscale_mode m);
void nr_upscale_input_size(nr_gfx_upscaler u, nr_gfx_upscale_mode m, int out_w, int out_h, int *in_w, int *in_h);

/* true once a renderer runs this upscaler (needs its SDK); false today */
bool nr_upscaler_backend_available(nr_gfx_upscaler u);
const char *nr_upscaler_backend_note(nr_gfx_upscaler u);

/* Lowers upscaler, mode, model and frame generation to what the GPU, the
 * renderer and the build support. Returns true if something changed; *why
 * (may be NULL) lists the reasons. */
bool nr_upscale_sanitize(nr_gfx_settings *s, const nr_gpu_caps *gpu, const char *renderer, char *why, size_t n);

#endif
