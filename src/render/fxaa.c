/* FXAA (see fxaa.h): the engine's own implementation of the published
 * method. The shader versions follow these steps one for one. */
#include "fxaa.h"
#include "../common/thread.h"

#include <math.h>

static const float k_steps[NR_FXAA_STEPS] = { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.5f, 2.0f, 2.0f, 4.0f, 8.0f };

float nr_fxaa_step(int i) { return i >= 0 && i < NR_FXAA_STEPS ? k_steps[i] : 0.0f; }

typedef struct {
    const u32 *src;
    u32 *dst;
    int w, h, bands;
} job;

static inline void texel(const job *j, int x, int y, float c[3])
{
    u32 p;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x >= j->w) x = j->w - 1;
    if (y >= j->h) y = j->h - 1;
    p = j->src[(size_t)y * j->w + x];
    c[0] = (float)(p & 0xFF) / 255.0f;
    c[1] = (float)((p >> 8) & 0xFF) / 255.0f;
    c[2] = (float)((p >> 16) & 0xFF) / 255.0f;
}

static inline float luma3(const float c[3]) { return 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2]; }

static inline float luma_at(const job *j, int x, int y)
{
    float c[3];
    texel(j, x, y, c);
    return luma3(c);
}

/* bilinear sample at a position in texels (texel centres at +0.5), edges clamped */
static void bilinear(const job *j, float px, float py, float c[3])
{
    float fx = px - 0.5f, fy = py - 0.5f, tx, ty, a[3], b[3], d[3], e[3];
    int x0 = (int)floorf(fx), y0 = (int)floorf(fy), k;
    tx = fx - (float)x0;
    ty = fy - (float)y0;
    texel(j, x0, y0, a);
    texel(j, x0 + 1, y0, b);
    texel(j, x0, y0 + 1, d);
    texel(j, x0 + 1, y0 + 1, e);
    for (k = 0; k < 3; k++) {
        float top = a[k] + (b[k] - a[k]) * tx, bot = d[k] + (e[k] - d[k]) * tx;
        c[k] = top + (bot - top) * ty;
    }
}

static float bilinear_luma(const job *j, float px, float py)
{
    float c[3];
    bilinear(j, px, py, c);
    return luma3(c);
}

static void pixel(const job *j, int x, int y, float out[3])
{
    float m = luma_at(j, x, y), n = luma_at(j, x, y - 1), s = luma_at(j, x, y + 1);
    float w = luma_at(j, x - 1, y), e = luma_at(j, x + 1, y);
    float mx = fmaxf(fmaxf(fmaxf(m, n), fmaxf(s, w)), e), mn = fminf(fminf(fminf(m, n), fminf(s, w)), e);
    float range = mx - mn, nw, ne, sw, se, avg, sub, eh, ev, l1, l2, g1, g2, grad, local, step;
    float px, py, dx, dy, p1x, p1y, p2x, p2y, e1, e2, dist1, dist2, offset;
    bool horz, steep, done1, done2, smaller;
    int i;
    if (range < fmaxf(NR_FXAA_EDGE_MIN, mx * NR_FXAA_EDGE_REL)) {
        texel(j, x, y, out);
        return;
    }
    nw = luma_at(j, x - 1, y - 1); ne = luma_at(j, x + 1, y - 1);
    sw = luma_at(j, x - 1, y + 1); se = luma_at(j, x + 1, y + 1);
    /* sub-pixel blend: how much the pixel stands out from its 3x3 */
    avg = (2.0f * (n + s + w + e) + nw + ne + sw + se) / 12.0f;
    sub = fminf(fabsf(avg - m) / range, 1.0f);
    sub = (-2.0f * sub + 3.0f) * sub * sub;
    sub = sub * sub * NR_FXAA_SUBPIX;
    /* a horizontal edge separates the rows above and below */
    eh = fabsf(-2.0f * w + nw + sw) + 2.0f * fabsf(-2.0f * m + n + s) + fabsf(-2.0f * e + ne + se);
    ev = fabsf(-2.0f * n + nw + ne) + 2.0f * fabsf(-2.0f * m + w + e) + fabsf(-2.0f * s + sw + se);
    horz = eh >= ev;
    l1 = horz ? n : w;
    l2 = horz ? s : e;
    g1 = l1 - m;
    g2 = l2 - m;
    steep = fabsf(g1) >= fabsf(g2);
    grad = 0.25f * fmaxf(fabsf(g1), fabsf(g2));
    step = steep ? -1.0f : 1.0f;
    local = 0.5f * ((steep ? l1 : l2) + m);
    /* follow the edge, half a pixel towards the side it is on */
    px = (float)x + 0.5f;
    py = (float)y + 0.5f;
    if (horz) py += step * 0.5f; else px += step * 0.5f;
    dx = horz ? 1.0f : 0.0f;
    dy = horz ? 0.0f : 1.0f;
    p1x = px - dx; p1y = py - dy;
    p2x = px + dx; p2y = py + dy;
    e1 = bilinear_luma(j, p1x, p1y) - local;
    e2 = bilinear_luma(j, p2x, p2y) - local;
    done1 = fabsf(e1) >= grad;
    done2 = fabsf(e2) >= grad;
    for (i = 1; i < NR_FXAA_STEPS && !(done1 && done2); i++) {
        if (!done1) {
            p1x -= dx * k_steps[i]; p1y -= dy * k_steps[i];
            e1 = bilinear_luma(j, p1x, p1y) - local;
            done1 = fabsf(e1) >= grad;
        }
        if (!done2) {
            p2x += dx * k_steps[i]; p2y += dy * k_steps[i];
            e2 = bilinear_luma(j, p2x, p2y) - local;
            done2 = fabsf(e2) >= grad;
        }
    }
    dist1 = horz ? ((float)x + 0.5f - p1x) : ((float)y + 0.5f - p1y);
    dist2 = horz ? (p2x - ((float)x + 0.5f)) : (p2y - ((float)y + 0.5f));
    /* blend by the distance to the nearer end, when the luma there goes the
     * way that says the pixel is on the edge's slope */
    smaller = m < local;
    offset = 0.5f - fminf(dist1, dist2) / (dist1 + dist2);
    if (((dist1 < dist2 ? e1 : e2) < 0.0f) == smaller) offset = 0.0f;
    offset = fmaxf(offset, sub);
    px = (float)x + 0.5f;
    py = (float)y + 0.5f;
    if (horz) py += offset * step; else px += offset * step;
    bilinear(j, px, py, out);
}

static void band(void *ctx, int b)
{
    const job *j = (const job *)ctx;
    int y0 = j->h * b / j->bands, y1 = j->h * (b + 1) / j->bands, x, y;
    for (y = y0; y < y1; y++) {
        const u32 *in = j->src + (size_t)y * j->w;
        u32 *o = j->dst + (size_t)y * j->w;
        for (x = 0; x < j->w; x++) {
            float c[3];
            pixel(j, x, y, c);
            o[x] = (in[x] & 0xFF000000u) | (u32)(c[0] * 255.0f + 0.5f) | ((u32)(c[1] * 255.0f + 0.5f) << 8) |
                   ((u32)(c[2] * 255.0f + 0.5f) << 16);
        }
    }
}

void nr_fxaa(const u32 *src, u32 *dst, int w, int h, struct nr_pool *pool)
{
    job j;
    if (!src || !dst || w <= 0 || h <= 0) return;
    j.src = src; j.dst = dst; j.w = w; j.h = h;
    j.bands = nr_pool_size(pool) * 4;
    if (j.bands > h) j.bands = h;
    nr_pool_run(pool, j.bands, band, &j);
}
