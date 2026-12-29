/* Meshes for rays in pixel shaders (see rtgeo.h). */
#include "rtgeo.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define BINS 12
#define LEAF 4

typedef struct { float lo[3], hi[3], c[3]; u32 id; } item;

void nr_rtgeo_clear(nr_rtgeo *g)
{
    g->nodes = g->tris = 0;
    g->meshes = 0;
    g->changed = true;
}

void nr_rtgeo_free(nr_rtgeo *g)
{
    free(g->node); free(g->tri);
    memset(g, 0, sizeof(*g));
}

static bool grow(float (**p)[4], int *rows, u32 texels)
{
    int need = (int)((texels + NR_RTG_WIDTH - 1) / NR_RTG_WIDTH), n = *rows ? *rows : 16;
    float (*q)[4];
    if (need <= *rows) return true;
    while (n < need) n *= 2;
    if (n > 4096) return false;
    q = (float (*)[4])realloc(*p, (size_t)n * NR_RTG_WIDTH * sizeof(**p));
    if (!q) return false;
    memset(q + (size_t)*rows * NR_RTG_WIDTH, 0, (size_t)(n - *rows) * NR_RTG_WIDTH * sizeof(**p));
    *p = q;
    *rows = n;
    return true;
}

static void box(const item *it, u32 n, float lo[3], float hi[3])
{
    u32 i;
    int k;
    for (k = 0; k < 3; k++) { lo[k] = 1e30f; hi[k] = -1e30f; }
    for (i = 0; i < n; i++) for (k = 0; k < 3; k++) { lo[k] = fminf(lo[k], it[i].lo[k]); hi[k] = fmaxf(hi[k], it[i].hi[k]); }
}

static float area(const float lo[3], const float hi[3])
{
    float x = hi[0] - lo[0], y = hi[1] - lo[1], z = hi[2] - lo[2];
    return x * y + y * z + z * x;
}

/* where to cut a node: the split with the smallest expected cost */
static u32 cut(item *it, u32 n, const float lo[3], const float hi[3])
{
    float cl[3] = { 1e30f, 1e30f, 1e30f }, ch[3] = { -1e30f, -1e30f, -1e30f }, best = area(lo, hi) * (float)n, at = 0;
    int k, b, axis = -1;
    u32 i, m = 0;
    for (i = 0; i < n; i++) for (k = 0; k < 3; k++) { cl[k] = fminf(cl[k], it[i].c[k]); ch[k] = fmaxf(ch[k], it[i].c[k]); }
    for (k = 0; k < 3; k++) {
        float bl[BINS][3], bh[BINS][3], right[BINS], l[3], h[3], w = ch[k] - cl[k];
        u32 cnt[BINS] = { 0 }, nl = 0, nr = 0;
        int j;
        if (w < 1e-6f) continue;
        for (b = 0; b < BINS; b++) for (j = 0; j < 3; j++) { bl[b][j] = 1e30f; bh[b][j] = -1e30f; }
        for (i = 0; i < n; i++) {
            b = (int)((it[i].c[k] - cl[k]) / w * BINS);
            if (b >= BINS) b = BINS - 1;
            cnt[b]++;
            for (j = 0; j < 3; j++) { bl[b][j] = fminf(bl[b][j], it[i].lo[j]); bh[b][j] = fmaxf(bh[b][j], it[i].hi[j]); }
        }
        for (j = 0; j < 3; j++) { l[j] = 1e30f; h[j] = -1e30f; }
        for (b = BINS - 1; b > 0; b--) {
            for (j = 0; j < 3; j++) { l[j] = fminf(l[j], bl[b][j]); h[j] = fmaxf(h[j], bh[b][j]); }
            nr += cnt[b];
            right[b] = nr ? area(l, h) * (float)nr : 0.0f;
        }
        for (j = 0; j < 3; j++) { l[j] = 1e30f; h[j] = -1e30f; }
        for (b = 0; b < BINS - 1; b++) {
            float cost;
            for (j = 0; j < 3; j++) { l[j] = fminf(l[j], bl[b][j]); h[j] = fmaxf(h[j], bh[b][j]); }
            nl += cnt[b];
            if (!nl || nl == n) continue;
            cost = area(l, h) * (float)nl + right[b + 1];
            if (cost < best) { best = cost; axis = k; at = cl[k] + w * (float)(b + 1) / BINS; }
        }
    }
    if (axis < 0) return n <= LEAF ? 0 : n / 2;
    for (i = 0; i < n; i++) if (it[i].c[axis] < at) { item t = it[i]; it[i] = it[m]; it[m++] = t; }
    return m == 0 || m == n ? n / 2 : m;
}

typedef struct { nr_rtgeo *g; const nr_scene_mesh *m; bool bad; } maker;

static void put_triangle(maker *w, u32 id)
{
    const nr_scene_face *f = &w->m->f[id];
    const float *a = w->m->v[f->v[0]], *b = w->m->v[f->v[1]], *c = w->m->v[f->v[2]];
    float (*t)[4];
    int k;
    if (!grow(&w->g->tri, &w->g->tri_rows, (w->g->tris + 1) * NR_RTG_TRI)) { w->bad = true; return; }
    t = w->g->tri + (size_t)w->g->tris * NR_RTG_TRI;
    for (k = 0; k < 3; k++) {
        t[0][k] = a[k]; t[1][k] = b[k] - a[k]; t[2][k] = c[k] - a[k];
        t[k][3] = floorf(f->uv[k][0]) + 256.0f * floorf(f->uv[k][1]);
        t[5][k] = (float)(f->rgb[0][k] + f->rgb[1][k] + f->rgb[2][k]) / (3.0f * 128.0f);
    }
    t[3][0] = f->tp_x; t[3][1] = f->tp_y; t[3][2] = f->clut_x; t[3][3] = f->clut_y;
    for (k = 0; k < 4; k++) t[4][k] = f->rect[k];
    t[5][3] = (float)(f->mode + 4 * ((f->flags & NR_SFACE_CUTOUT ? 1 : 0) + (f->flags & NR_SFACE_PLAIN ? 2 : 0)));
    w->g->tris++;
}

static void node(maker *w, item *it, u32 n, int depth)
{
    nr_rtgeo *g = w->g;
    u32 at = g->nodes, m, i;
    float lo[3], hi[3];
    int k;
    if (w->bad || !grow(&g->node, &g->node_rows, (at + 1) * NR_RTG_NODE)) { w->bad = true; return; }
    g->nodes++;
    box(it, n, lo, hi);
    m = n > 1 && depth < 48 ? cut(it, n, lo, hi) : 0;
    if (n > 7 && !m) m = n / 2;
    for (k = 0; k < 3; k++) { g->node[at * NR_RTG_NODE][k] = lo[k] - 1e-4f; g->node[at * NR_RTG_NODE + 1][k] = hi[k] + 1e-4f; }
    if (!m) {
        g->node[at * NR_RTG_NODE + 1][3] = (float)(g->tris * 8 + n);
        for (i = 0; i < n; i++) put_triangle(w, it[i].id);
    } else {
        g->node[at * NR_RTG_NODE + 1][3] = -1.0f;
        node(w, it, m, depth + 1);
        node(w, it + m, n - m, depth + 1);
    }
    if (!w->bad) g->node[at * NR_RTG_NODE][3] = (float)g->nodes;
}

int nr_rtgeo_add(nr_rtgeo *g, const nr_scene_mesh *m)
{
    item *it;
    maker w;
    u32 i, n = 0, nodes = g->nodes, tris = g->tris;
    int k, j;
    for (k = 0; k < g->meshes; k++) if (g->mesh[k].serial == m->serial) return k;
    if (g->meshes == NR_RTG_MESHES || !m->nf || !(it = (item *)malloc(sizeof(item) * m->nf))) return -1;
    for (i = 0; i < m->nf; i++) {
        const nr_scene_face *f = &m->f[i];
        item *q = &it[n];
        if (f->flags & NR_SFACE_SEMI) continue;
        for (j = 0; j < 3; j++) {
            float a = m->v[f->v[0]][j], b = m->v[f->v[1]][j], c = m->v[f->v[2]][j];
            q->lo[j] = fminf(a, fminf(b, c)); q->hi[j] = fmaxf(a, fmaxf(b, c));
            q->c[j] = (q->lo[j] + q->hi[j]) * 0.5f;
        }
        q->id = i;
        n++;
    }
    w.g = g; w.m = m; w.bad = !n;
    if (n) node(&w, it, n, 0);
    free(it);
    if (w.bad) { g->nodes = nodes; g->tris = tris; return -1; }
    g->mesh[g->meshes].serial = m->serial;
    g->mesh[g->meshes].root = nodes;
    g->mesh[g->meshes].end = g->nodes;
    g->mesh[g->meshes].first = tris;
    g->mesh[g->meshes].count = g->tris - tris;
    g->changed = true;
    return g->meshes++;
}

float nr_rtgeo_trace(const nr_rtgeo *g, int mesh, const float o[3], const float d[3], float tmin, float tmax, int *steps)
{
    u32 i = g->mesh[mesh].root, end = g->mesh[mesh].end;
    float best = tmax, inv[3];
    bool hit = false;
    int k, n = 0;
    for (k = 0; k < 3; k++) inv[k] = 1.0f / (fabsf(d[k]) < 1e-7f ? 1e-7f : d[k]);
    while (i < end) {
        const float *a = g->node[i * NR_RTG_NODE], *b = g->node[i * NR_RTG_NODE + 1];
        float tn = tmin, tf = best;
        n++;
        for (k = 0; k < 3; k++) {
            float x = (a[k] - o[k]) * inv[k], y = (b[k] - o[k]) * inv[k];
            tn = fmaxf(tn, fminf(x, y)); tf = fminf(tf, fmaxf(x, y));
        }
        if (tn > tf) { i = (u32)a[3]; continue; }
        if (b[3] >= 0.0f) {
            u32 first = (u32)b[3] >> 3, c = (u32)b[3] & 7u;
            for (; c; c--, first++) {
                const float *v = g->tri[first * NR_RTG_TRI], *e1 = v + 4, *e2 = v + 8;
                float p[3], q[3], t[3], de, u, w, r;
                p[0] = d[1] * e2[2] - d[2] * e2[1]; p[1] = d[2] * e2[0] - d[0] * e2[2]; p[2] = d[0] * e2[1] - d[1] * e2[0];
                de = e1[0] * p[0] + e1[1] * p[1] + e1[2] * p[2];
                if (fabsf(de) < 1e-12f) continue;
                de = 1.0f / de;
                for (k = 0; k < 3; k++) t[k] = o[k] - v[k];
                u = (t[0] * p[0] + t[1] * p[1] + t[2] * p[2]) * de;
                if (u < 0.0f || u > 1.0f) continue;
                q[0] = t[1] * e1[2] - t[2] * e1[1]; q[1] = t[2] * e1[0] - t[0] * e1[2]; q[2] = t[0] * e1[1] - t[1] * e1[0];
                w = (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]) * de;
                if (w < 0.0f || u + w > 1.0f) continue;
                r = (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]) * de;
                if (r > tmin && r < best) { best = r; hit = true; }
            }
            i = (u32)a[3];
        } else i++;
    }
    if (steps) *steps = n;
    return hit ? best : -1.0f;
}

/* The way back of a turn and a move. The game's turns are a little longer than
 * 1 and the track is kilometres wide: the transposed one would be metres off. */
bool nr_rtgeo_inverse(const float (*m)[4], float o[3][4])
{
    double c[3][3], det;
    int i, j;
    for (i = 0; i < 3; i++) for (j = 0; j < 3; j++) {
        const int a = (j + 1) % 3, b = (j + 2) % 3, x = (i + 1) % 3, y = (i + 2) % 3;
        c[i][j] = (double)m[a][x] * (double)m[b][y] - (double)m[a][y] * (double)m[b][x];
    }
    det = (double)m[0][0] * c[0][0] + (double)m[0][1] * c[1][0] + (double)m[0][2] * c[2][0];
    if (det > -1e-6 && det < 1e-6) return false;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) o[i][j] = (float)(c[i][j] / det);
        o[i][3] = (float)(-(c[i][0] * (double)m[0][3] + c[i][1] * (double)m[1][3] + c[i][2] * (double)m[2][3]) / det);
    }
    return true;
}
