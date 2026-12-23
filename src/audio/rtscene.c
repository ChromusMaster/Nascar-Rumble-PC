/* Bounding volume hierarchy for the audio ray queries (see rtscene.h).
 * Built by splitting at the median of the longest axis of the centroids;
 * leaves hold up to 4 triangles. Möller-Trumbore triangle test. */
#include "rtscene.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    float lo[3], hi[3];
    u32 left;      /* inner: index of the first child (second = left + 1); leaf: first triangle */
    u32 count;     /* 0 = inner node, else triangles in the leaf */
} rt_node;

struct nr_rtscene {
    float (*v)[3][3];   /* triangle corners, in leaf order */
    u8 *mat;            /* material of each, in the same order */
    u32 ntri;
    rt_node *nodes;
    u32 nnodes;
};

typedef struct { float lo[3], hi[3], c[3]; u32 i; } prim;

static int g_axis;
static int cmp_prim(const void *a, const void *b)
{
    float x = ((const prim *)a)->c[g_axis], y = ((const prim *)b)->c[g_axis];
    return x < y ? -1 : x > y ? 1 : 0;
}

/* iterative build with an explicit work list keeps the "right = left + 1" layout */
typedef struct { u32 node, first, n; } job;

nr_rtscene *nr_rt_build(const float (*v)[3], u32 nv, const u32 (*tri)[3], u32 ntri, const u8 *mat)
{
    nr_rtscene *s;
    prim *p;
    job *stack;
    u32 sp = 0, i, k, nt = 0;
    if (!v || !tri || !ntri) return NULL;
    s = (nr_rtscene *)calloc(1, sizeof(*s));
    p = (prim *)malloc(sizeof(prim) * ntri);
    stack = (job *)malloc(sizeof(job) * 128);
    if (!s || !p || !stack) { free(s); free(p); free(stack); return NULL; }
    for (i = 0; i < ntri; i++) {
        const float *a, *b, *c;
        if (tri[i][0] >= nv || tri[i][1] >= nv || tri[i][2] >= nv) continue;
        a = v[tri[i][0]]; b = v[tri[i][1]]; c = v[tri[i][2]];
        for (k = 0; k < 3; k++) {
            float lo = a[k] < b[k] ? a[k] : b[k], hi = a[k] > b[k] ? a[k] : b[k];
            p[nt].lo[k] = lo < c[k] ? lo : c[k];
            p[nt].hi[k] = hi > c[k] ? hi : c[k];
            p[nt].c[k] = (a[k] + b[k] + c[k]) / 3.0f;
        }
        p[nt].i = i;
        nt++;
    }
    s->nodes = (rt_node *)calloc(2 * nt + 1, sizeof(rt_node));
    s->v = (float (*)[3][3])malloc(sizeof(*s->v) * (nt ? nt : 1));
    s->mat = (u8 *)calloc(nt ? nt : 1, 1);
    if (!nt || !s->nodes || !s->v || !s->mat) { free(p); free(stack); nr_rt_free(s); return NULL; }
    s->nnodes = 1;
    stack[sp].node = 0; stack[sp].first = 0; stack[sp].n = nt; sp++;
    while (sp) {
        job j = stack[--sp];
        rt_node *nd = &s->nodes[j.node];
        float clo[3] = { FLT_MAX, FLT_MAX, FLT_MAX }, chi[3] = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
        u32 q;
        for (k = 0; k < 3; k++) { nd->lo[k] = FLT_MAX; nd->hi[k] = -FLT_MAX; }
        for (q = j.first; q < j.first + j.n; q++)
            for (k = 0; k < 3; k++) {
                if (p[q].lo[k] < nd->lo[k]) nd->lo[k] = p[q].lo[k];
                if (p[q].hi[k] > nd->hi[k]) nd->hi[k] = p[q].hi[k];
                if (p[q].c[k] < clo[k]) clo[k] = p[q].c[k];
                if (p[q].c[k] > chi[k]) chi[k] = p[q].c[k];
            }
        if (j.n <= 4 || sp + 2 > 128) {
            nd->left = j.first;
            nd->count = j.n;
            continue;
        }
        g_axis = (chi[1] - clo[1] > chi[0] - clo[0]) ? 1 : 0;
        if (chi[2] - clo[2] > chi[g_axis] - clo[g_axis]) g_axis = 2;
        qsort(p + j.first, j.n, sizeof(prim), cmp_prim);
        nd->count = 0;
        nd->left = s->nnodes;
        s->nnodes += 2;
        stack[sp].node = nd->left; stack[sp].first = j.first; stack[sp].n = j.n / 2; sp++;
        stack[sp].node = nd->left + 1; stack[sp].first = j.first + j.n / 2; stack[sp].n = j.n - j.n / 2; sp++;
    }
    for (i = 0; i < nt; i++) {
        for (k = 0; k < 3; k++) memcpy(s->v[i][k], v[tri[p[i].i][k]], sizeof(float) * 3);
        if (mat) s->mat[i] = mat[p[i].i];
    }
    s->ntri = nt;
    free(p);
    free(stack);
    return s;
}

void nr_rt_free(nr_rtscene *s)
{
    if (!s) return;
    free(s->v);
    free(s->mat);
    free(s->nodes);
    free(s);
}

u32 nr_rt_triangles(const nr_rtscene *s) { return s ? s->ntri : 0; }

static bool box_hit(const rt_node *b, const float o[3], const float inv[3], float tmin, float tmax)
{
    int k;
    for (k = 0; k < 3; k++) {
        float t0 = (b->lo[k] - o[k]) * inv[k], t1 = (b->hi[k] - o[k]) * inv[k];
        if (t0 > t1) { float t = t0; t0 = t1; t1 = t; }
        if (t0 > tmin) tmin = t0;
        if (t1 < tmax) tmax = t1;
        if (tmax < tmin) return false;
    }
    return true;
}

static bool tri_hit(const float t3[3][3], const float o[3], const float d[3], float tmin, float tmax, float *t)
{
    float e1[3], e2[3], pv[3], tv[3], qv[3], det, inv, u, w, tt;
    int k;
    for (k = 0; k < 3; k++) { e1[k] = t3[1][k] - t3[0][k]; e2[k] = t3[2][k] - t3[0][k]; }
    pv[0] = d[1] * e2[2] - d[2] * e2[1];
    pv[1] = d[2] * e2[0] - d[0] * e2[2];
    pv[2] = d[0] * e2[1] - d[1] * e2[0];
    det = e1[0] * pv[0] + e1[1] * pv[1] + e1[2] * pv[2];
    if (fabsf(det) < 1e-12f) return false;
    inv = 1.0f / det;
    for (k = 0; k < 3; k++) tv[k] = o[k] - t3[0][k];
    u = (tv[0] * pv[0] + tv[1] * pv[1] + tv[2] * pv[2]) * inv;
    if (u < 0.0f || u > 1.0f) return false;
    qv[0] = tv[1] * e1[2] - tv[2] * e1[1];
    qv[1] = tv[2] * e1[0] - tv[0] * e1[2];
    qv[2] = tv[0] * e1[1] - tv[1] * e1[0];
    w = (d[0] * qv[0] + d[1] * qv[1] + d[2] * qv[2]) * inv;
    if (w < 0.0f || u + w > 1.0f) return false;
    tt = (e2[0] * qv[0] + e2[1] * qv[1] + e2[2] * qv[2]) * inv;
    if (tt <= tmin || tt >= tmax) return false;
    *t = tt;
    return true;
}

static bool trace(const nr_rtscene *s, const float o[3], const float d[3], float tmin, float tmax, bool any, float *thit, u32 *tri)
{
    u32 stack[64], sp = 0;
    float inv[3];
    bool hit = false;
    int k;
    if (!s) return false;
    for (k = 0; k < 3; k++) inv[k] = fabsf(d[k]) > 1e-20f ? 1.0f / d[k] : (d[k] < 0 ? -1e20f : 1e20f);
    stack[sp++] = 0;
    while (sp) {
        const rt_node *nd = &s->nodes[stack[--sp]];
        if (!box_hit(nd, o, inv, tmin, tmax)) continue;
        if (nd->count) {
            u32 i;
            for (i = nd->left; i < nd->left + nd->count; i++) {
                float t;
                if (tri_hit((const float (*)[3])s->v[i], o, d, tmin, tmax, &t)) {
                    if (any) return true;
                    tmax = t;
                    *thit = t;
                    *tri = i;
                    hit = true;
                }
            }
        } else if (sp + 2 <= 64) {
            stack[sp++] = nd->left;
            stack[sp++] = nd->left + 1;
        }
    }
    return hit;
}

bool nr_rt_closest(const nr_rtscene *s, const float o[3], const float d[3], float tmin, float tmax, float *t, float n[3], u8 *mat)
{
    u32 tri = 0;
    float e1[3], e2[3], len;
    int k;
    if (!trace(s, o, d, tmin, tmax, false, t, &tri)) return false;
    for (k = 0; k < 3; k++) { e1[k] = s->v[tri][1][k] - s->v[tri][0][k]; e2[k] = s->v[tri][2][k] - s->v[tri][0][k]; }
    n[0] = e1[1] * e2[2] - e1[2] * e2[1];
    n[1] = e1[2] * e2[0] - e1[0] * e2[2];
    n[2] = e1[0] * e2[1] - e1[1] * e2[0];
    len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (len > 0) { n[0] /= len; n[1] /= len; n[2] /= len; }
    if (n[0] * d[0] + n[1] * d[1] + n[2] * d[2] > 0) { n[0] = -n[0]; n[1] = -n[1]; n[2] = -n[2]; }
    if (mat) *mat = s->mat[tri];
    return true;
}

bool nr_rt_occluded(const nr_rtscene *s, const float o[3], const float d[3], float tmin, float tmax)
{
    float t;
    u32 tri;
    return trace(s, o, d, tmin, tmax, true, &t, &tri);
}
