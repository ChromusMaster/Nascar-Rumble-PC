/* FXAA: fast approximate anti-aliasing of the finished picture.
 *
 * The technique is Timothy Lottes' (NVIDIA, 2009-2011): find the pixels on
 * a luma edge, tell whether the edge runs horizontally or vertically, follow
 * it both ways to its ends and blend the pixel with its neighbour across the
 * edge by how far it sits from the nearer end (plus a sub-pixel blend for
 * isolated pixels). This is the engine's own code, written from the
 * published description of the method; no FXAA source was copied. The GPU
 * renderers run the same steps in their shaders (gl_shaders.h,
 * win32/d3d_shaders.h), at the internal resolution, before tone mapping,
 * scaling, FSR 1.0 / CAS and the screen effects.
 *
 * The thresholds leave the console's dither alone (one 15-bit step is below
 * the absolute threshold in the dark and below the relative one in the
 * light). Like every FXAA it also softens the edges of the game's 2D: the
 * HUD is drawn into the same frame. */
#ifndef NR_FXAA_H
#define NR_FXAA_H

#include "../common/common.h"

struct nr_pool;

#define NR_FXAA_EDGE_MIN (1.0f / 24.0f)   /* luma range below which nothing is done */
#define NR_FXAA_EDGE_REL (1.0f / 8.0f)    /* ... or below this share of the brightest neighbour */
#define NR_FXAA_SUBPIX   0.75f            /* strength of the sub-pixel blend */
#define NR_FXAA_STEPS    10               /* search steps along an edge (see nr_fxaa_step) */

/* step lengths of the edge search, in pixels */
float nr_fxaa_step(int i);

/* src and dst: w x h RGBA (R in the low byte), different buffers; alpha is
 * kept. pool may be NULL (one thread). */
void nr_fxaa(const u32 *src, u32 *dst, int w, int h, struct nr_pool *pool);

#endif
