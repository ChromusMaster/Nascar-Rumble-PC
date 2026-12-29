/* Temporal upscalers: the rules (what runs where, which resolution).
 *
 *   Upscaler | GPUs                                  | Modes
 *   DLSS     | NVIDIA RTX 20 and newer               | DLAA + Quality..Ultra Performance
 *   FSR 2    | any                                   | Quality..Ultra Performance
 *   FSR 3    | any                                   | Native AA + Quality..Ultra Performance
 *   FSR 4    | AMD RDNA 2 and newer (Radeon RX 6000  | Native AA + Quality..Ultra Performance
 *            | to 9000, some Ryzen)                  |
 *
 * They run on the Direct3D 12 and Vulkan renderers (platform/upscalers.h), between
 * the 3D and the lens effects (scenefx.h), with the depth, the motion and the
 * sub-pixel shift of the scene effects. The libraries are the vendors' and
 * not part of the engine: the user puts them next to the program. Frame
 * generation is not implemented: the setting is kept and turned off. On Linux
 * only DLSS exists, on Vulkan: AMD makes its library for Windows. FSR 1.0 is
 * a window scaling filter, see fsr1.h. */
#ifndef NR_UPSCALE_H
#define NR_UPSCALE_H

#include "gfx.h"
#include "gpucaps.h"

const char *nr_upscaler_name(nr_gfx_upscaler u);              /* "off", "dlss", "fsr2", "fsr3", "fsr4" (nrengine.ini) */
const char *nr_upscaler_label(nr_gfx_upscaler u);             /* "NVIDIA DLSS", "AMD FSR 2", ... */
const char *nr_upscale_mode_name(nr_gfx_upscale_mode m);      /* "native", "quality", ... */
const char *nr_dlss_model_name(nr_gfx_dlss_model m);          /* "default", "k", "l", "m" */
const char *nr_frame_gen_name(nr_gfx_frame_gen f);            /* "off", "2x", "3x", "4x" */

/* the GPU can run this upscaler (whatever the renderer) */
bool nr_upscaler_gpu_ok(const nr_gpu_caps *gpu, nr_gfx_upscaler u);
/* the renderer can host it on this system: Direct3D 12 or Vulkan */
bool nr_upscaler_renderer_ok(nr_gfx_upscaler u, const char *renderer);
bool nr_upscale_mode_ok(nr_gfx_upscaler u, nr_gfx_upscale_mode m);
/* highest frame generation for this GPU, upscaler and renderer (GFX_FG_OFF = none) */
nr_gfx_frame_gen nr_frame_gen_max(const nr_gpu_caps *gpu, nr_gfx_upscaler u, const char *renderer);

/* render scale per axis (input = output * scale) and the input size */
float nr_upscale_ratio(nr_gfx_upscaler u, nr_gfx_upscale_mode m);
void nr_upscale_input_size(nr_gfx_upscaler u, nr_gfx_upscale_mode m, int out_w, int out_h, int *in_w, int *in_h);
/* For a window of this size: the internal resolution that the mode asks for
 * (a whole number of times the console's, never less than the mode's share)
 * and upscale_out. Supersampling and MSAA are turned off: an upscaler wants
 * the plain samples. max_scale: the most the renderer can do. No change
 * without an upscaler. */
void nr_upscale_plan(nr_gfx_settings *s, int win_w, int win_h, int max_scale);
/* a plan drawn at a lower internal resolution than it chose (dynamic
 * resolution, limit of the graphics card) */
void nr_upscale_lower(nr_gfx_settings *s, int internal_scale);

/* true when this build can run it (made with its SDK's declarations) */
bool nr_upscaler_backend_available(nr_gfx_upscaler u);
const char *nr_upscaler_backend_note(nr_gfx_upscaler u);
/* the vendor's library, which the user puts next to the program: its file
 * name for this renderer (Linux: the version follows it), its path, and
 * whether it is there */
const char *nr_upscaler_library(nr_gfx_upscaler u, const char *renderer);
bool nr_upscaler_library_path(nr_gfx_upscaler u, const char *renderer, char *out, size_t n);
bool nr_upscaler_library_present(nr_gfx_upscaler u, const char *renderer);

/* Lowers upscaler, mode, model and frame generation to what the GPU, the
 * renderer and the build support. Returns true if something changed; *why
 * (may be NULL) lists the reasons. */
bool nr_upscale_sanitize(nr_gfx_settings *s, const nr_gpu_caps *gpu, const char *renderer, char *why, size_t n);

#endif
