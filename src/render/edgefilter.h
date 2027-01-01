/* Texture filter "edges": enlarges the console's small textures and its HUD
 * with smooth outlines instead of stairs, and keeps photographs as soft as
 * the bilinear filter does.
 *
 * Own design, in three steps for a sample between four texels:
 *  1. weights. The square between the texels is cut along the diagonal that a
 *     line of the picture runs along, found from the twelve texels around it
 *     (data-dependent triangulation, as in D. Su and P. Willis, "Image
 *     interpolation by pixel-level data-dependent triangulation", 2004); where
 *     neither diagonal stands out the weights are the bilinear ones.
 *  2. how much of the surroundings looks like each of the four: the sixteen
 *     texels weighted with a cubic B-spline, each counted by its likeness.
 *     Where that passes one half the outline runs, and the spline rounds it.
 *  3. each weight times that mass to a power that grows with the enlargement,
 *     so the step between two colours is about one pixel wide. Colours that
 *     are alike share their mass, so soft pictures stay linear.
 * All of it is continuous from one square to the next, hence no marks at the
 * texels. Transparent texels are a colour of their own, also those next to a
 * sprite in its page: a letter that fills its rectangle has round corners too.
 *
 * This is the version of the software renderer; `edges` in gl_shaders.h and
 * win32/d3d_shaders.h is the same with the same constants. */
#ifndef NR_EDGEFILTER_H
#define NR_EDGEFILTER_H

#include "../common/common.h"
#include <math.h>

#define NR_EDGE_LIKE   0.22f    /* difference from which two colours have nothing in common */
#define NR_EDGE_SPLINE 0.7f     /* share of the spline in the mass, the rest from step 1 */
#define NR_EDGE_STEEP  7.0f     /* largest power */

typedef struct { float c[3]; bool solid; } nr_edge_texel;      /* colour 0..1; not solid: transparent */

static inline float nr_edge_apart(const nr_edge_texel *a, const nr_edge_texel *b)
{
    float r, g, l, y;
    if (a->solid != b->solid) return 1.0f;
    if (!a->solid) return 0.0f;
    r = a->c[0] - b->c[0]; g = a->c[1] - b->c[1]; l = a->c[2] - b->c[2];
    y = 0.299f * r + 0.587f * g + 0.114f * l;
    return fabsf(y) + 0.35f * (fabsf(l - y) + fabsf(r - y));
}

static inline float nr_edge_alike(float apart)
{
    float s = 1.0f - apart * apart / (NR_EDGE_LIKE * NR_EDGE_LIKE);
    return s > 0.0f ? s * s : 0.0f;
}

/* s: sixteen texels, rows from above, the sample between the middle four at
 * (tx, ty); texels: size of a pixel in texels. w gets the weights of the four
 * in the order left and right above, left and right below (their sum is 1). */
static inline void nr_edge_weights(const nr_edge_texel s[16], float tx, float ty, float texels, float w[4])
{
    static const int four[4] = { 5, 6, 9, 10 };
#define NR_EDGE_D(a, b) nr_edge_apart(&s[a], &s[b])
    const float a = 3.0f * NR_EDGE_D(6, 9) + NR_EDGE_D(5, 2) + NR_EDGE_D(5, 8) + NR_EDGE_D(10, 7) + NR_EDGE_D(10, 13);
    const float b = 3.0f * NR_EDGE_D(5, 10) + NR_EDGE_D(6, 1) + NR_EDGE_D(6, 11) + NR_EDGE_D(9, 4) + NR_EDGE_D(9, 14);
#undef NR_EDGE_D
    float k = (b - a) / (0.12f * (a + b) + 0.03f), v[4], m[4] = { 0, 0, 0, 0 }, sx[4], sy[4], n = 0.9f / (texels > 1e-4f ? texels : 1e-4f), sum = 0.0f;
    int i, q;
    k = k < -1.0f ? -1.0f : k > 1.0f ? 1.0f : k;
    w[0] = (1.0f - tx) * (1.0f - ty); w[1] = tx * (1.0f - ty); w[2] = (1.0f - tx) * ty; w[3] = tx * ty;
    if (k > 0.0f) {                                  /* a line from below left to above right */
        const float u = tx + ty;
        if (u < 1.0f) { v[0] = 1.0f - u; v[1] = tx; v[2] = ty; v[3] = 0.0f; }
        else { v[0] = 0.0f; v[1] = 1.0f - ty; v[2] = 1.0f - tx; v[3] = u - 1.0f; }
    } else {                                         /* or the other way */
        const float u = tx - ty;
        if (u > 0.0f) { v[0] = 1.0f - tx; v[1] = u; v[2] = 0.0f; v[3] = ty; }
        else { v[0] = 1.0f - ty; v[1] = 0.0f; v[2] = -u; v[3] = tx; }
        k = -k;
    }
    for (i = 0; i < 4; i++) w[i] += (v[i] - w[i]) * k;
    n = n < 1.0f ? 1.0f : n > NR_EDGE_STEEP ? NR_EDGE_STEEP : n;
    if (n <= 1.0f) return;
    for (i = 0; i < 2; i++) {
        const float t = i ? ty : tx, r = 1.0f - t;
        float *o = i ? sy : sx;
        o[0] = r * r * r / 6.0f; o[3] = t * t * t / 6.0f;
        o[1] = (3.0f * t * t * t - 6.0f * t * t + 4.0f) / 6.0f;
        o[2] = 1.0f - o[0] - o[1] - o[3];
    }
    for (q = 0; q < 16; q++) {
        float g = NR_EDGE_SPLINE * sx[q & 3] * sy[q >> 2];
        for (i = 0; i < 4; i++) if (four[i] == q) g += (1.0f - NR_EDGE_SPLINE) * w[i];
        for (i = 0; i < 4; i++) m[i] += g * nr_edge_alike(nr_edge_apart(&s[four[i]], &s[q]));
    }
    for (i = 0; i < 4; i++) { w[i] *= powf(m[i] > 1e-4f ? m[i] : 1e-4f, n - 1.0f); sum += w[i]; }
    for (i = 0; i < 4; i++) w[i] /= sum > 1e-12f ? sum : 1e-12f;
}

#endif
