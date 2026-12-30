/* Curved patches (see tess.h). */
#include "tess.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define EDGE_SLOTS 131072u       /* power of two */
#define NONE 0xFFFFFFFFu

typedef struct { float p[3], g[3]; } vert;
typedef struct { u32 a, b, mid, stamp; } eslot;

struct nr_tess {
    vert *v;
    u32 n, cap;
    eslot *e;
    u32 stamp;
};

nr_tess *nr_tess_new(void)
{
    nr_tess *t = (nr_tess *)calloc(1, sizeof(*t));
    if (!t) return NULL;
    t->e = (eslot *)calloc(EDGE_SLOTS, sizeof(eslot));
    t->cap = 8192;
    t->v = (vert *)malloc(sizeof(vert) * t->cap);
    if (!t->e || !t->v) { nr_tess_free(t); return NULL; }
    t->stamp = 1;
    return t;
}

void nr_tess_free(nr_tess *t)
{
    if (!t) return;
    free(t->e); free(t->v); free(t);
}

void nr_tess_begin(nr_tess *t)
{
    t->n = 0;
    if (++t->stamp == 0) { memset(t->e, 0, sizeof(eslot) * EDGE_SLOTS); t->stamp = 1; }
}

u32 nr_tess_vertex(nr_tess *t, const float p[3])
{
    if (t->n == t->cap) {
        vert *q = (vert *)realloc(t->v, sizeof(vert) * t->cap * 2);
        if (!q) return t->n ? t->n - 1 : 0;
        t->v = q; t->cap *= 2;
    }
    memcpy(t->v[t->n].p, p, 12);
    t->v[t->n].g[0] = t->v[t->n].g[1] = t->v[t->n].g[2] = 0.0f;
    return t->n++;
}

const float *nr_tess_pos(const nr_tess *t, u32 id) { return t->v[id].p; }
const float *nr_tess_slope(const nr_tess *t, u32 id) { return t->v[id].g; }

static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

/* ------------------------------------------------------------- noise */

static float cell(s32 x, s32 y, s32 z)
{
    u32 h = (u32)x * 0x8DA6B343u ^ (u32)y * 0xD8163841u ^ (u32)z * 0xCB1AB31Fu;
    h ^= h >> 13; h *= 0x5BD1E995u; h ^= h >> 15;
    return (float)(h & 0xFFFFu) / 32767.5f - 1.0f;
}

float nr_tess_noise(const float p[3], float grad[3])
{
    float f[3], u[3], d[3], c[8], x0, x1, x2, x3, y0, y1;
    s32 b[3];
    int k;
    for (k = 0; k < 3; k++) {
        float q = floorf(p[k]);
        b[k] = (s32)q;
        f[k] = p[k] - q;
        u[k] = f[k] * f[k] * f[k] * (f[k] * (f[k] * 6.0f - 15.0f) + 10.0f);
        d[k] = 30.0f * f[k] * f[k] * (f[k] * (f[k] - 2.0f) + 1.0f);
    }
    for (k = 0; k < 8; k++) c[k] = cell(b[0] + (k & 1), b[1] + (k >> 1 & 1), b[2] + (k >> 2));
    x0 = c[0] + (c[1] - c[0]) * u[0]; x1 = c[2] + (c[3] - c[2]) * u[0];
    x2 = c[4] + (c[5] - c[4]) * u[0]; x3 = c[6] + (c[7] - c[6]) * u[0];
    y0 = x0 + (x1 - x0) * u[1]; y1 = x2 + (x3 - x2) * u[1];
    if (grad) {
        float g0 = (c[1] - c[0]) + ((c[3] - c[2]) - (c[1] - c[0])) * u[1], g1 = (c[5] - c[4]) + ((c[7] - c[6]) - (c[5] - c[4])) * u[1];
        grad[0] = (g0 + (g1 - g0) * u[2]) * d[0];
        grad[1] = ((x1 - x0) + ((x3 - x2) - (x1 - x0)) * u[2]) * d[1];
        grad[2] = (y1 - y0) * d[2];
    }
    return y0 + (y1 - y0) * u[2];
}

/* ------------------------------------------------------------- patches */

typedef struct {
    float p[3][3], e[3][2][3], mid[3];   /* corners, edge points (from corner k), centre */
    float bend[3], bend_max;             /* how far each edge leaves the straight line */
    const nr_tess_tri *in;
    const nr_tess_params *s;
} patch;

static void make_patch(const nr_tess *t, const nr_tess_tri *in, const nr_tess_params *s, patch *o)
{
    int k, j;
    float sum[3] = { 0, 0, 0 };
    o->in = in; o->s = s;
    for (k = 0; k < 3; k++) memcpy(o->p[k], t->v[in->id[k]].p, 12);
    o->bend_max = 0.0f;
    for (k = 0; k < 3; k++) {
        const float *a = o->p[k], *b = o->p[(k + 1) % 3];
        float d[3], x, y, b0 = 0.0f;
        for (j = 0; j < 3; j++) d[j] = b[j] - a[j];
        x = in->smooth[k] ? dot3(d, in->en[k][0]) * s->strength : 0.0f;
        y = in->smooth[k] ? -dot3(d, in->en[k][1]) * s->strength : 0.0f;
        for (j = 0; j < 3; j++) {
            /* a straight edge has no normals: they may hold anything */
            float ex = in->smooth[k] ? x * in->en[k][0][j] / 3.0f : 0.0f, ey = in->smooth[k] ? y * in->en[k][1][j] / 3.0f : 0.0f, m = 0.375f * (ex + ey);
            o->e[k][0][j] = a[j] + d[j] / 3.0f - ex;
            o->e[k][1][j] = b[j] - d[j] / 3.0f - ey;
            sum[j] += o->e[k][0][j] + o->e[k][1][j];
            b0 += m * m;
        }
        o->bend[k] = sqrtf(b0);
        if (o->bend[k] > o->bend_max) o->bend_max = o->bend[k];
    }
    for (j = 0; j < 3; j++) {
        float e = sum[j] / 6.0f, v = (o->p[0][j] + o->p[1][j] + o->p[2][j]) / 3.0f;
        o->mid[j] = e + (e - v) * 0.5f;
    }
}

/* the point at barycentric b; g (may be NULL) gets the slope of the relief */
static void eval(const patch *o, const float b[3], float out[3], float g[3])
{
    const nr_tess_tri *in = o->in;
    const float u = b[0], v = b[1], w = b[2];
    float flat[3], amp, d2 = 0.0f, k;
    int j;
    for (j = 0; j < 3; j++) { flat[j] = o->p[0][j] * u + o->p[1][j] * v + o->p[2][j] * w; d2 += flat[j] * flat[j]; }
    /* back to the flat triangle at the end of the reach */
    k = o->s->reach > 0.0f ? 1.0f - sqrtf(d2) / o->s->reach : 1.0f;
    k = k <= 0.0f ? 0.0f : k > 0.5f ? 1.0f : k * 2.0f;
    if (g) g[0] = g[1] = g[2] = 0.0f;
    if (o->bend_max > 0.0f && k > 0.0f)
        for (j = 0; j < 3; j++) {
            float c = o->p[0][j] * u * u * u + o->p[1][j] * v * v * v + o->p[2][j] * w * w * w +
                      3.0f * (o->e[0][0][j] * u * u * v + o->e[0][1][j] * u * v * v + o->e[1][0][j] * v * v * w + o->e[1][1][j] * v * w * w +
                              o->e[2][0][j] * w * w * u + o->e[2][1][j] * w * u * u) + 6.0f * o->mid[j] * u * v * w;
            out[j] = flat[j] + (c - flat[j]) * k;
        }
    else memcpy(out, flat, 12);
    amp = (in->relief[0] * u + in->relief[1] * v + in->relief[2] * w) * k;
    if (amp > 0.0f) {
        float q[3], r[3], g0[3], g1[3], n[3], l, h;
        for (j = 0; j < 3; j++) {
            q[j] = in->w[0][j] * u + in->w[1][j] * v + in->w[2][j] * w;
            r[j] = q[j] * 2.7f + 11.3f;
            q[j] *= 0.9f;
            n[j] = in->rn[0][j] * u + in->rn[1][j] * v + in->rn[2][j] * w;
        }
        h = nr_tess_noise(q, g0) * 0.7f + nr_tess_noise(r, g1) * 0.3f;
        l = sqrtf(dot3(n, n));
        if (l > 1e-6f) {
            for (j = 0; j < 3; j++) out[j] += n[j] / l * amp * h;
            /* in noise axes; the caller turns it (scene_geom.c) */
            if (g) for (j = 0; j < 3; j++) g[j] = amp * (g0[j] * 0.63f + g1[j] * 0.81f);
        }
    }
}

void nr_tess_point(const nr_tess *t, const nr_tess_tri *in, const nr_tess_params *s, const float b[3], float out[3])
{
    patch o;
    make_patch(t, in, s, &o);
    eval(&o, b, out, NULL);
}

/* ------------------------------------------------------------- subdivision */

typedef struct { s8 of, lv; } edge;     /* which edge of the source (3: inside) and how often it was halved */

/* the vertex in the middle of an edge, NONE when it is not split */
static u32 middle(nr_tess *t, const patch *o, u32 a, u32 b, const float ba[3], const float bb[3], edge e, float m[3])
{
    u32 lo = a < b ? a : b, hi = a < b ? b : a, h = (lo * 0x9E3779B1u ^ hi * 0x85EBCA77u), i, id = NONE;
    eslot *s = NULL;
    float c[3], d = 0, l = 0, bend, relief, need, scale;
    int k;
    h ^= h >> 15;
    for (k = 0; k < 3; k++) m[k] = (ba[k] + bb[k]) * 0.5f;
    for (i = 0; i < 12; i++) {
        s = &t->e[(h + i) & (EDGE_SLOTS - 1)];
        if (s->stamp != t->stamp) break;
        if (s->a == lo && s->b == hi) return s->mid;
    }
    if (i == 12) return NONE;
    if (e.lv < o->s->depth) {
        for (k = 0; k < 3; k++) {
            float x = t->v[lo].p[k], y = t->v[hi].p[k];
            c[k] = (x + y) * 0.5f; d += c[k] * c[k]; l += (x - y) * (x - y);
        }
        d = sqrtf(d); l = sqrtf(l);
        d = d - l * 0.5f;
        if (o->s->reach <= 0.0f || d < o->s->reach) {
            scale = o->s->focal / (d > 40.0f ? d : 40.0f);
            bend = (e.of < 3 ? o->bend[e.of] : o->bend_max) / (float)(1 << (2 * e.lv));
            relief = e.of < 3 ? o->in->relief[e.of] + o->in->relief[(e.of + 1) % 3] : o->in->relief[0] + o->in->relief[1] + o->in->relief[2];
            need = bend * scale / o->s->tolerance;
            /* the relief shows while an edge is longer than its bumps (about 0.35 m) */
            if (relief > 0.0f && l > 240.0f) need = fmaxf(need, fminf(relief * scale / (o->s->tolerance * 1.5f), l * scale / (14.0f * o->s->tolerance)));
            if (need > 1.0f) {
                /* A new vertex starts on the straight edge and goes to its
                 * place while the camera comes nearer: put there at once the
                 * ground would jump by several pixels all along the way. It
                 * depends on the edge alone, so both sides agree. */
                const float in = need < 2.0f ? need - 1.0f : 1.0f;
                float q[3], g[3];
                eval(o, m, q, g);
                for (k = 0; k < 3; k++) { q[k] = c[k] + (q[k] - c[k]) * in; g[k] *= in; }
                id = nr_tess_vertex(t, q);
                memcpy(t->v[id].g, g, 12);
            }
        }
    }
    s->a = lo; s->b = hi; s->mid = id; s->stamp = t->stamp;
    return id;
}

static void split(nr_tess *t, const patch *o, const u32 id[3], const float b[3][3], const edge e[3], nr_tess_emit emit, void *user, int level)
{
    u32 m[3];
    float mb[3][3];
    int k, n = 0;
    for (k = 0; k < 3; k++) {
        m[k] = level < 8 ? middle(t, o, id[k], id[(k + 1) % 3], b[k], b[(k + 1) % 3], e[k], mb[k]) : NONE;
        if (m[k] != NONE) n++;
    }
    if (!n) { emit(user, id, b); return; }
#define HALF(x) { (x).of, (s8)((x).lv + 1) }
#define TRI(i0, i1, i2, b0, b1, b2, e0, e1, e2) do { \
        const u32 ti[3] = { i0, i1, i2 }; float tb[3][3]; const edge te[3] = { e0, e1, e2 }; \
        memcpy(tb[0], b0, 12); memcpy(tb[1], b1, 12); memcpy(tb[2], b2, 12); \
        split(t, o, ti, (const float (*)[3])tb, te, emit, user, level + 1); } while (0)
    {
        const edge h[3] = { HALF(e[0]), HALF(e[1]), HALF(e[2]) };
        s8 lv = e[0].lv > e[1].lv ? e[0].lv : e[1].lv;
        edge in;
        if (e[2].lv > lv) lv = e[2].lv;
        in.of = 3; in.lv = (s8)(lv + 1);
        if (n == 3) {
            TRI(id[0], m[0], m[2], b[0], mb[0], mb[2], h[0], in, h[2]);
            TRI(m[0], id[1], m[1], mb[0], b[1], mb[1], h[0], h[1], in);
            TRI(m[2], m[1], id[2], mb[2], mb[1], b[2], in, h[1], h[2]);
            TRI(m[0], m[1], m[2], mb[0], mb[1], mb[2], in, in, in);
        } else if (n == 1) {
            k = m[0] != NONE ? 0 : m[1] != NONE ? 1 : 2;
            {
                int a = (k + 1) % 3, c = (k + 2) % 3;
                TRI(id[k], m[k], id[c], b[k], mb[k], b[c], h[k], in, e[c]);
                TRI(m[k], id[a], id[c], mb[k], b[a], b[c], h[k], e[a], in);
            }
        } else {
            /* the corner between the two split edges, then the rest */
            k = m[0] == NONE ? 0 : m[1] == NONE ? 1 : 2;     /* the whole edge: k -> a */
            {
                int a = (k + 1) % 3, c = (k + 2) % 3;
                TRI(m[a], id[c], m[c], mb[a], b[c], mb[c], h[a], h[c], in);
                TRI(id[k], id[a], m[a], b[k], b[a], mb[a], e[k], h[a], in);
                TRI(id[k], m[a], m[c], b[k], mb[a], mb[c], in, in, h[c]);
            }
        }
    }
#undef TRI
#undef HALF
}

void nr_tess_run(nr_tess *t, const nr_tess_tri *in, const nr_tess_params *s, nr_tess_emit emit, void *user)
{
    static const float corner[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
    static const edge e[3] = { { 0, 0 }, { 1, 0 }, { 2, 0 } };
    patch o;
    make_patch(t, in, s, &o);
    split(t, &o, in->id, corner, e, emit, user, 0);
}
