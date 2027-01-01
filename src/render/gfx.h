/* Graphics enhancement settings shared by every renderer backend.
 *
 * All of these act only on the picture shown to the player. They are applied
 * to a parallel, higher-resolution copy of VRAM built from the render command
 * list (rlist.h); the console VRAM that the game reads stays exactly as the
 * hardware would produce it, and no game file is read differently or
 * modified. Defaults reproduce the console's look at native resolution. */
#ifndef NR_GFX_H
#define NR_GFX_H

#include "../common/common.h"
#include "scene_settings.h"

typedef enum { GFX_SCALE_INTEGER = 0, GFX_SCALE_NEAREST, GFX_SCALE_BILINEAR, GFX_SCALE_SHARP_BILINEAR, GFX_SCALE_LANCZOS, GFX_SCALE_COUNT } nr_gfx_scaling;
typedef enum {
    GFX_FX_OFF = 0, GFX_FX_CRT, GFX_FX_SCANLINES, GFX_FX_VIGNETTE, GFX_FX_COLOR_GRADE,
    GFX_FX_FILM_GRAIN, GFX_FX_SHARPEN, GFX_FX_CINEMATIC, GFX_FX_COUNT
} nr_gfx_fx;
typedef enum { GFX_TM_OFF = 0, GFX_TM_REINHARD, GFX_TM_ACES, GFX_TM_FILMIC, GFX_TM_COUNT } nr_gfx_tonemap;
typedef enum { GFX_AR_4_3 = 0, GFX_AR_STRETCH, GFX_AR_16_9 } nr_gfx_aspect;
/* Temporal upscalers (see render/upscale.h), on the Direct3D 12 renderer. */
typedef enum { GFX_UPSCALER_OFF = 0, GFX_UPSCALER_DLSS, GFX_UPSCALER_FSR2, GFX_UPSCALER_FSR3, GFX_UPSCALER_FSR4, GFX_UPSCALER_COUNT } nr_gfx_upscaler;
typedef enum {
    GFX_UPSCALE_NATIVE = 0,   /* DLAA (DLSS) / Native AA (FSR 3, 4): full resolution, anti-aliasing only */
    GFX_UPSCALE_QUALITY, GFX_UPSCALE_BALANCED, GFX_UPSCALE_PERFORMANCE, GFX_UPSCALE_ULTRA_PERFORMANCE, GFX_UPSCALE_COUNT
} nr_gfx_upscale_mode;
/* the model DLSS works with: the one NVIDIA chose for the mode, or one of its
 * presets (the convolutional ones, up to F, are gone from the library) */
typedef enum { GFX_DLSS_MODEL_DEFAULT = 0, GFX_DLSS_MODEL_K, GFX_DLSS_MODEL_L, GFX_DLSS_MODEL_M, GFX_DLSS_MODEL_COUNT } nr_gfx_dlss_model;
typedef enum { GFX_FG_OFF = 0, GFX_FG_2X, GFX_FG_3X, GFX_FG_4X, GFX_FG_COUNT } nr_gfx_frame_gen;

/* nearest texel (console), bilinear, smooth outlines (edgefilter.h) */
enum { GFX_FILTER_NEAREST = 0, GFX_FILTER_BILINEAR, GFX_FILTER_EDGES, GFX_FILTER_COUNT };

typedef struct {
    int internal_scale;      /* 1..8: output resolution multiplier */
    int antialias;           /* 1 (off), 2, 4, 8, 16: supersampling samples per pixel */
    bool fxaa;               /* FXAA on the picture at the internal resolution (render/fxaa.h) */
    bool true_color;         /* 24-bit shading/blending instead of the console's 15-bit */
    bool dithering;          /* apply the console's 4x4 dither where the game requests it */
    int texture_filter;      /* GFX_FILTER_*: textures of the 3D */
    int sprite_filter;       /* GFX_FILTER_*: 2D, the HUD and the menus */
    bool film_smoothing;     /* films without the marks of their compression (render/film.h) */
    nr_gfx_scaling scaling;  /* how the picture is scaled to the window */
    nr_gfx_aspect aspect;
    nr_gfx_fx post_fx;
    float post_fx_strength;  /* 0..1 */
    nr_gfx_tonemap tonemap;
    float brightness;        /* -1..1, 0 = unchanged */
    float contrast;          /* 0..2, 1 = unchanged */
    float saturation;        /* 0..2, 1 = unchanged */
    float gamma;             /* 0.5..2, 1 = unchanged */
    bool vsync;
    bool pgxp;               /* sub-pixel vertices + perspective-correct textures (experimental) */
    bool widescreen;         /* 16:9 projection hack (experimental, changes what the game computes) */
    int msaa;                      /* 1 (off), 2, 4, 8: multisampling of polygon edges, GPU renderers */
    nr_gfx_upscaler upscaler;      /* DLSS / FSR 2 / FSR 3 / FSR 4 */
    nr_gfx_upscale_mode upscale_mode;
    float upscale_out;             /* not a setting: pixels per console pixel after the upscaler (nr_upscale_plan) */
    nr_gfx_dlss_model dlss_model;
    nr_gfx_frame_gen frame_gen;    /* frame generation of the upscaler: 2x, or 3x/4x (DLSS on RTX 50) */
    int anisotropy;                /* 1 (off), 2, 4, 8, 16: anisotropic filtering of 3D textures, GPU renderers */
    bool cas;                      /* AMD FidelityFX CAS sharpening of the final picture (see render/cas.h) */
    float cas_sharpness;           /* 0..1 */
    bool fsr1;                     /* AMD FSR 1.0 window scaling (see render/fsr1.h); `scaling` is the fallback */
    float fsr1_sharpness;          /* RCAS stops: 0 = sharpest .. 2 = softest */
    nr_scene_settings scene;       /* scene effects, GPU renderers (see render/scenefx.h) */
} nr_gfx_settings;

void nr_gfx_defaults(nr_gfx_settings *s);

/* the HUD of a race stays out of what enlarges or sharpens the picture (FSR
 * 1.0, CAS, the temporal upscalers) and is drawn over the result (GPU
 * renderers; scenefx.h) */
static inline bool nr_gfx_hud_apart(const nr_gfx_settings *s) { return s->fsr1 || s->cas || s->upscaler != GFX_UPSCALER_OFF; }

/* MSAA: multisampled VRAM targets smooth polygon edges, not textures; it
 * combines with SSAA (`antialias`). GPU renderers (OpenGL, Direct3D
 * 9/10/11/12) up to 8x; each clamps it to what the device offers and drops
 * it when the multisampled VRAM does not fit in memory. */
int nr_gfx_msaa_max(const char *renderer);

/* Anisotropic filtering. The PlayStation textures are decoded from VRAM
 * (palette/CLUT) in the shader and filtered there, so the GPU's own
 * anisotropic sampler cannot be used: the shader takes several bilinear taps
 * along the axis of the footprint. It applies only to 3D polygons with
 * bilinear texture filtering, on the GPU renderers, up to 16x. */
int nr_gfx_aniso_max(const char *renderer);
bool nr_gfx_aniso_backend_available(void);
bool nr_gfx_aniso_sanitize(nr_gfx_settings *s, const char *renderer, char *why, size_t n);
bool nr_gfx_msaa_backend_available(void);
bool nr_gfx_msaa_sanitize(nr_gfx_settings *s, const char *renderer, char *why, size_t n);
/* supersampling grid for an AA level: 1 (1x1), 2 (2x1), 4 (2x2), 8 (4x2), 16 (4x4) */
void nr_gfx_aa_grid(int aa, int *ax, int *ay);
/* Returns s, or a copy in *tmp reduced so that internal scale x AA grid fits
 * max_scale per axis (anti-aliasing is lowered first, then the internal
 * resolution). Logs a warning when something had to be lowered. */
const nr_gfx_settings *nr_gfx_fit(const nr_gfx_settings *s, int max_scale, nr_gfx_settings *tmp);
u64 nr_gfx_render_budget(u64 ram_total, u64 gpu_memory, bool gpu_renderer);
int nr_gfx_memory_scale_limit(u64 budget_bytes, unsigned copies);
void nr_gfx_set_memory_scale_limit(int max_scale);
int nr_gfx_get_memory_scale_limit(void);
const char *nr_gfx_filter_name(int filter);
const char *nr_gfx_fx_name(nr_gfx_fx fx);
const char *nr_gfx_tonemap_name(nr_gfx_tonemap t);

/* Final colour adjustment chain shared by the software and GPU paths
 * (documented formulas so all backends match). Input/output 0..1. */
void nr_gfx_grade_pixel(const nr_gfx_settings *s, float rgb[3]);
/* true when nr_gfx_grade_pixel changes nothing (tone mapping off, neutral
 * brightness, contrast, saturation and gamma) */
bool nr_gfx_grading_identity(const nr_gfx_settings *s);
float nr_gfx_srgb_to_linear(float c);
float nr_gfx_linear_to_srgb(float c);
float nr_gfx_tonemap_exposure(nr_gfx_tonemap t);
void nr_gfx_fit_gamut(float linear_rgb[3], float luminance);
void nr_gfx_tonemap_pixel(nr_gfx_tonemap t, float rgb[3]);
void nr_gfx_color_grade(float rgb[3], float strength);

#endif
