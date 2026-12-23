/* Ray queries against the track mesh for the audio (own code): a bounding
 * volume hierarchy over triangles, closest hit and any hit. Coordinates in
 * metres. */
#ifndef NR_RTSCENE_H
#define NR_RTSCENE_H

#include "../common/common.h"

typedef struct nr_rtscene nr_rtscene;

/* v: nv points (x, y, z); tri: ntri index triples; mat: a material number
 * per triangle (NULL: all 0). NULL on failure. */
nr_rtscene *nr_rt_build(const float (*v)[3], u32 nv, const u32 (*tri)[3], u32 ntri, const u8 *mat);
void nr_rt_free(nr_rtscene *s);
u32 nr_rt_triangles(const nr_rtscene *s);
/* closest hit along o + t*d (d need not be unit) for t in (tmin, tmax):
 * returns true with *t, the unit normal of the triangle hit (facing the ray)
 * and its material (mat may be NULL) */
bool nr_rt_closest(const nr_rtscene *s, const float o[3], const float d[3], float tmin, float tmax, float *t, float n[3], u8 *mat);
/* any hit for t in (tmin, tmax) */
bool nr_rt_occluded(const nr_rtscene *s, const float o[3], const float d[3], float tmin, float tmax);

#endif
