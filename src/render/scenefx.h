/* Scene effects of the GPU renderers: ambient occlusion and bounced light,
 * sun shadows, reflections, highlights, fog and light shafts, weather,
 * clouds, temporal and morphological anti-aliasing, motion blur, depth of
 * field, bloom and the lens (scene_settings.h, docs/GRAPHICS.md).
 *
 * How a frame goes through it (one call per frame the game draws):
 *
 *   replay of the 3D commands into the high-resolution VRAM
 *     -> copy of the finished 3D picture ("colour")
 *     -> the same triangles again into the scene buffer: depth, normal and
 *        what they are, and where each point was the frame before
 *     -> the passes of scenefx.fx, per player's view
 *     -> the HUD commands once more, over the result: the speedometer, map
 *        and texts are never blurred, fogged or shaded
 *   replay of the HUD commands into the VRAM as always
 *
 * What enlarges or sharpens the finished picture (FSR 1.0, CAS, DLSS, FSR
 * 2/3/4) must not touch the HUD. With one of them on (nr_gfx_hud_apart) the
 * HUD goes into a layer of its own instead, transparent and as fine as the
 * window needs, and nr_fx_mix lays it over the picture the renderer has
 * enlarged. This works without any scene effect too.
 *
 * The VRAM target keeps the plain picture, so everything the game or a later
 * frame reads back from it is unchanged. This module is the same for all
 * renderers; each one provides the few operations of nr_fx_ops. */
#ifndef NR_SCENEFX_H
#define NR_SCENEFX_H

#include "gfx.h"
#include "gpu_replay.h"
#include "rtgeo.h"

/* textures (the renderer keeps an array of NR_FXT_COUNT) */
enum {
    NR_FXT_COLOR0, NR_FXT_COLOR1,    /* one per display buffer */
    NR_FXT_GBUF0, NR_FXT_GBUF1,
    NR_FXT_PREV0, NR_FXT_PREV1,
    NR_FXT_OUT0, NR_FXT_OUT1,        /* finished picture with the HUD */
    NR_FXT_SHADOW, NR_FXT_AO, NR_FXT_AO2, NR_FXT_HDR0, NR_FXT_HDR1, NR_FXT_FOG,
    NR_FXT_RAYS0, NR_FXT_RAYS1, NR_FXT_RAYS2, NR_FXT_RAYS3, NR_FXT_RAYS4, NR_FXT_RAYS5, NR_FXT_RAYS6, NR_FXT_RAYS7,     /* two per player, two per mirror */
    NR_FXT_HIST0, NR_FXT_HIST1, NR_FXT_POST0, NR_FXT_POST1, NR_FXT_LDR0, NR_FXT_LDR1, NR_FXT_EDGE, NR_FXT_AREA,
    NR_FXT_DOWN0, NR_FXT_DOWN1, NR_FXT_DOWN2, NR_FXT_DOWN3, NR_FXT_DOWN4, NR_FXT_DOWN5,
    NR_FXT_UP0, NR_FXT_UP1, NR_FXT_UP2, NR_FXT_UP3, NR_FXT_UP4,
    NR_FXT_EXPO0, NR_FXT_EXPO1, NR_FXT_EXPO2, NR_FXT_EXPO3,     /* two per player */
    NR_FXT_NOISE, NR_FXT_ENV, NR_FXT_LUT,
    NR_FXT_GEOM,                     /* the 3D drawn with a depth buffer, with its supersampling */
    NR_FXT_DECAL0, NR_FXT_DECAL1,    /* marks on the ground; the picture with them */
    NR_FXT_PROBE, NR_FXT_PROBE2,     /* surroundings, six faces side by side; the same blurred */
    NR_FXT_RTNODE, NR_FXT_RTTRI,     /* geometry for the rays */
    NR_FXT_RTSUN, NR_FXT_RTSUN2,
    NR_FXT_HUD0, NR_FXT_HUD1,        /* the HUD alone, one per display buffer: colour to add, and in alpha what is left of the picture */
    NR_FXT_MIX,                      /* the enlarged picture with the HUD */
    /* for the temporal upscalers, one each per player and per mirror: picture, depth, motion, result, mask */
    NR_FXT_UPC0, NR_FXT_UPC3 = NR_FXT_UPC0 + 3, NR_FXT_UPZ0, NR_FXT_UPZ3 = NR_FXT_UPZ0 + 3, NR_FXT_UPM0, NR_FXT_UPM3 = NR_FXT_UPM0 + 3,
    NR_FXT_UPO0, NR_FXT_UPO3 = NR_FXT_UPO0 + 3, NR_FXT_UPB0, NR_FXT_UPB3 = NR_FXT_UPB0 + 3,
    NR_FXT_EFFECT, NR_FXT_MASK,      /* the lit 3D with the effects of the game (flames, smoke, the shield) in the console's colours, and where they are */
    NR_FXT_COUNT,
    NR_FXT_VRAM = NR_FXT_COUNT,      /* input only: the VRAM the textures are read from, sx x sy per pixel */
    NR_FXT_SCALED                    /* input only: the picture the renderer has enlarged (nr_fx_mix) */
};
/* depth buffers */
enum { NR_FXZ_GEOM, NR_FXZ_ORDER /* not distances: which triangle of the console came last */, NR_FXZ_ORDER_FX /* the same in the size of NR_FXT_EFFECT */, NR_FXZ_SCENE, NR_FXZ_PROBE, NR_FXZ_COUNT };
enum { NR_FXF_RGBA8 = 0, NR_FXF_RGBA16F, NR_FXF_RGBA32F, NR_FXF_R32F /* only for the upscalers */ };

/* full-screen programs */
enum {
    NR_FXP_AO, NR_FXP_BLUR, NR_FXP_LIGHT, NR_FXP_SSR, NR_FXP_FOG, NR_FXP_RAYS, NR_FXP_AIR, NR_FXP_TAA, NR_FXP_MBLUR, NR_FXP_DOF,
    NR_FXP_BRIGHT, NR_FXP_DOWN, NR_FXP_UP, NR_FXP_EXPO, NR_FXP_FINAL, NR_FXP_LUT, NR_FXP_SMAA1, NR_FXP_SMAA2, NR_FXP_SMAA3,
    NR_FXP_COPY, NR_FXP_RESOLVE, NR_FXP_PROBESKY, NR_FXP_PROBEBLUR, NR_FXP_RTSUN, NR_FXP_RTLIGHT, NR_FXP_DEBUG,
    NR_FXP_HUD, NR_FXP_FILL, NR_FXP_UPC, NR_FXP_UPZ, NR_FXP_UPM, NR_FXP_UPO, NR_FXP_MASK, NR_FXP_UPB, NR_FXP_SHOW, NR_FXP_EFFECT, NR_FXP_COUNT
};
/* what nr_fx_ops.prims draws */
enum {
    NR_FXD_SCENE,      /* triangles into a float target: vertex colour as it is, transparent texels left out */
    NR_FXD_SHADOW,     /* the same, keeping the largest value (blend: maximum) */
    NR_FXD_PRIM,       /* console primitives into an RGBA8 target, like nr_gpu_ops.draw */
    NR_FXD_LAYER,      /* console primitives into an RGBA16F layer: the colour blended as on the console (it may be
                        * negative), alpha the share of what is under it that stays: 0 where a primitive is opaque,
                        * halved by an average, kept by what only adds or subtracts */
    NR_FXD_KIND = 3,
    NR_FXD_DEPTH = 4,  /* with the depth buffer: tested and written... */
    NR_FXD_TEST = 8    /* ...or only tested */
};
enum { NR_FXL_GLSL = 0, NR_FXL_SM4, NR_FXL_SM3, NR_FXL_SM6 /* the programs with rays, by the card itself (DXR) */,
       NR_FXL_VK /* GLSL for SPIR-V, all options in one program (nr_fx_flags) */, NR_FXL_VKRQ /* the same, rays by the card itself */ };
#define NR_FX_FLAGS 30       /* options of the programs: specialisation constants 0..29 in the last two */
#define NR_FX_RT_STEPS_ID 40 /* and this one: how far a ray walks */

#define NR_FX_CONSTS 128     /* K[40..127]: instances for the rays */
#define NR_FX_INSTANCES 22
#define NR_FX_INPUTS 8

/* one view for a temporal upscaler: textures of exactly these sizes */
typedef struct {
    int view;                          /* 0 and 1 the players, 2 and 3 their mirrors: what is added up belongs to one of them */
    int color, depth, motion, out;     /* NR_FXT_* */
    int mask;                          /* red: where flames, smoke and the like cover the picture (0 to 1): what was there before is of little use */
    int in_w, in_h, out_w, out_h;
    float jitter[2];                   /* how far the picture was moved, input pixels */
    float near_z, fov_y, ms;           /* metres (depth 1), radians, time since the picture before */
    bool reset;
} nr_fx_up;

typedef struct {
    void *ctx;
    int language;      /* NR_FXL_* */
    /* builds full-screen program `id` from its complete source (GLSL: a
     * fragment shader; HLSL: entry point ps_fx). false: err says why */
    bool (*program)(void *ctx, int id, const char *src, char *err, size_t n);
    /* a texture of this size and format; a target is cleared to 0 when it is
     * created. Filtered, clamped to the edges */
    bool (*texture)(void *ctx, int id, int w, int h, int format, bool target);
    void (*upload)(void *ctx, int id, int w, int h, int format, const void *px);
    void (*clear)(void *ctx, int id, const float rgba[4]);
    /* one full-screen pass over the rectangle x0, y0, x1, y1 of the target */
    void (*pass)(void *ctx, int prog, int out, const int *in, int nin, const float (*k)[4], const int rect[4]);
    /* the finished picture of a native VRAM rectangle, at the internal
     * resolution (supersampling resolved), into texture id */
    void (*grab)(void *ctx, int id, int x, int y, int w, int h);
    /* draws into the VRAM target again (between two parts of a replay) */
    void (*resume)(void *ctx);
    /* makes depth buffer id (as large as the target drawn next), empties it
     * and uses it for the draws that ask for one. w = 0: goes back to one
     * already made, with what it holds */
    bool (*depth)(void *ctx, int id, int w, int h);
    void (*prims)(void *ctx, int what, int out, const nr_gvtx *v, int n, int pass, int semi_mode, const int scissor[4]);
    /* only where the card traces rays itself (Direct3D 12 with DXR 1.1), else
     * NULL: program `id` from its NR_FXL_SM6 source, and what its rays meet:
     * mesh 0 of g and the n instances of k[40...] */
    bool (*program_dxr)(void *ctx, int id, const char *src, char *err, size_t n);
    bool (*rays)(void *ctx, const nr_rtgeo *g, const float (*k)[4], int n);
    /* Vulkan, instead of `program`: program `id`, compiled beforehand, with
     * these options; rays: the one whose rays the card traces */
    bool (*program_vk)(void *ctx, int id, bool rays, u32 flags, int rt_steps, char *err, size_t n);
    /* the temporal upscaler of the settings (Direct3D 12), NULL: the renderer
     * has none. false: it does not work, the picture is enlarged as usual */
    bool (*upscale)(void *ctx, const nr_fx_up *u);
} nr_fx_ops;

typedef struct nr_fx nr_fx;

nr_fx *nr_fx_new(const nr_fx_ops *ops);
void nr_fx_free(nr_fx *fx);
/* builds the programs the settings need; without them (log) the renderer
 * draws as if the effects were off */
void nr_fx_configure(nr_fx *fx, const nr_gfx_settings *s);
/* true when frames must go through nr_fx_execute */
bool nr_fx_active(const nr_fx *fx);
/* replaces nr_gpu_replay for one frame; sx, sy: samples per console pixel */
void nr_fx_execute(nr_fx *fx, const nr_rlist *l, nr_gpu_replay_state *st, int sx, int sy, const nr_gpu_ops *ops);
/* the VRAM was replaced (nr_gpu_sync): the pictures kept are out of date */
void nr_fx_reset(nr_fx *fx);
/* every renderer forgets, at its next nr_fx_reset, all it knows of the frames
 * before, as if it had just been started (tests that go on to another scene) */
void nr_fx_restart(void);
/* texture with the finished picture for this display state and its size, or
 * -1: show the VRAM as usual */
int nr_fx_picture(nr_fx *fx, const nr_rdisplay *d, int *w, int *h);
/* The picture for d shown in w x h pixels: does its HUD wait in a layer? Then
 * nr_fx_picture has none, and after enlarging it the renderer calls nr_fx_mix
 * (its result is what NR_FXT_SCALED reads), which returns the texture with
 * both, w x h, or -1. */
bool nr_fx_hud(nr_fx *fx, const nr_rdisplay *d, int w, int h);
int nr_fx_mix(nr_fx *fx, const nr_rdisplay *d, int w, int h);
/* settings without a GPU renderer: turned off, why receives the reason */
bool nr_fx_sanitize(nr_gfx_settings *s, const char *renderer, char *why, size_t n);

/* baked sky visibility at a point of the track (app/scene_light.c): 0..1,
 * or below 0 when it is not known */
typedef float (*nr_fx_probe)(void *user, const double world[3], const float normal[3]);
void nr_fx_set_probe(nr_fx_probe fn, void *user);

/* complete source of a program for tests and tools; malloc'd. s is not used
 * for the two languages of Vulkan (NULL) */
char *nr_fx_source(int language, int prog, const nr_scene_settings *s);
/* the options of a program these settings turn on */
u32 nr_fx_flags(int prog, const nr_scene_settings *s);
/* does program p have a form with rays traced by the card? */
bool nr_fx_can_trace(int prog);
/* vertex shader of the NR_FXL_SM6 programs */
const char *nr_fx_dxr_vs(void);

#endif
