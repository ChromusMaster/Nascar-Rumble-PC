/* Curved patches over triangles and their subdivision, for the improved
 * models and terrain of the scene effects (app/scene_geom.c).
 *
 * Each triangle becomes a cubic patch from its corner positions and normals
 * ("curved PN triangles", Vlachos et al. 2001). An edge bends only where the
 * two triangles that share it agree on its normals; the others stay straight,
 * so creases stay creases. Edges are split in halves while the curve or the
 * relief on them is visible at their distance. New vertices belong to the
 * edge, not to the triangle: both sides use the same one and no crack
 * opens. */
#ifndef NR_TESS_H
#define NR_TESS_H

#include "../common/common.h"

typedef struct {
    u32 id[3];             /* corners (nr_tess_vertex) */
    float n[3][3];         /* normal at each corner */
    float en[3][2][3];     /* edge k goes from corner k to k + 1: normals at its two ends... */
    bool smooth[3];        /* ...used when it bends */
    float relief[3];       /* height of the relief at each corner (0: none) */
    float rn[3][3];        /* its direction there: the same for every triangle around the vertex */
    float w[3][3];         /* place in the noise, metres */
} nr_tess_tri;

typedef struct {
    float focal;           /* pixels per unit at distance 1 */
    float tolerance;       /* pixels a flat edge may be away from the curve */
    float reach;           /* the shape fades back to the flat one at this distance */
    float strength;        /* of the curve, 0..1 */
    int depth;             /* most times an edge is halved */
} nr_tess_params;

typedef struct nr_tess nr_tess;
/* a triangle of the result: vertices and their place in the source triangle */
typedef void (*nr_tess_emit)(void *user, const u32 id[3], const float bary[3][3]);

nr_tess *nr_tess_new(void);
void nr_tess_free(nr_tess *t);
/* forgets all vertices (every frame) */
void nr_tess_begin(nr_tess *t);
u32 nr_tess_vertex(nr_tess *t, const float p[3]);
/* position of a vertex, and the slope of the relief there (add to a normal) */
const float *nr_tess_pos(const nr_tess *t, u32 id);
const float *nr_tess_slope(const nr_tess *t, u32 id);
/* positions are relative to the eye */
void nr_tess_run(nr_tess *t, const nr_tess_tri *in, const nr_tess_params *p, nr_tess_emit emit, void *user);
/* the surface at a point of the triangle (barycentric), relief included */
void nr_tess_point(const nr_tess *t, const nr_tess_tri *in, const nr_tess_params *p, const float bary[3], float out[3]);

/* smooth noise, -1..1, and its gradient */
float nr_tess_noise(const float p[3], float grad[3]);

#endif
