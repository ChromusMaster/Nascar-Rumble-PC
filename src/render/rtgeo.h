/* The game's meshes as two textures for rays traced by pixel shaders
 * (scenefx.fx, "rtlib"): a tree of boxes and the triangles. Works on every
 * API with 32-bit float textures and integer arithmetic in the shaders
 * (OpenGL 3.3, Direct3D 10 and later); no ray tracing hardware is needed.
 *
 * Nodes are stored in the order a walk visits them; each one says where to go
 * on when its box is missed, so the shader needs no stack.
 *   node:     box minimum, next node when missed; box maximum, leaf (first
 *             triangle * 8 + how many) or -1
 *   triangle: corner and uv; edge and uv; edge and uv; texture page and
 *             palette; picture rectangle; colour, mode + 4 * flags */
#ifndef NR_RTGEO_H
#define NR_RTGEO_H

#include "scene.h"

#define NR_RTG_WIDTH 2048
#define NR_RTG_NODE 2            /* texels per node */
#define NR_RTG_TRI 6             /* texels per triangle */
#define NR_RTG_MESHES 40

typedef struct {
    float (*node)[4], (*tri)[4]; /* whole rows of NR_RTG_WIDTH texels */
    int node_rows, tri_rows;     /* rows allocated: the size of the textures */
    u32 nodes, tris;             /* in use */
    struct { u32 serial, root, end, first, count; } mesh[NR_RTG_MESHES];
    int meshes;                  /* first, count: its triangles */
    bool changed;                /* to be uploaded again */
} nr_rtgeo;

void nr_rtgeo_free(nr_rtgeo *g);
void nr_rtgeo_clear(nr_rtgeo *g);
/* adds a mesh unless it is there; its number, or -1 (full, or no memory) */
int nr_rtgeo_add(nr_rtgeo *g, const nr_scene_mesh *m);
/* the way back of a turn and a move (rows of a 3 x 4 matrix); false: there is none */
bool nr_rtgeo_inverse(const float (*m)[4], float o[3][4]);
/* the walk of the shader, for tests: distance of the nearest triangle on the
 * ray, or below 0 */
float nr_rtgeo_trace(const nr_rtgeo *g, int mesh, const float o[3], const float d[3], float tmin, float tmax, int *steps);

#endif
