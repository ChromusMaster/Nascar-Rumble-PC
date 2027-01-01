#include "film.h"

#include <math.h>
#include <stdlib.h>

#define STEP_LUMA 14.0f      /* of 255: a larger step at a border is in the picture */
#define STEP_COLOUR 20.0f
#define LIKE 14.0f           /* difference of brightness that halves the say of a colour */

/* p: the sample after a border, d: from one sample across it to the next */
static void border(float *p, ptrdiff_t d, float largest)
{
    const float step = p[0] - p[-d], before = fabsf(p[-d] - p[-2 * d]), after = fabsf(p[d] - p[0]);
    float s = fabsf(step) / largest, k;
    /* flat on both sides of it, compared with the step */
    if (s >= 1.0f || before + after > 0.5f * largest) return;
    k = step * (1.0f - s * s);
    p[-2 * d] += k * 0.125f; p[-d] += k * 0.375f;
    p[0] -= k * 0.375f; p[d] -= k * 0.125f;
}

static void borders(float *p, int w, int h, float largest)
{
    int x, y;
    for (y = 0; y < h; y++) for (x = 8; x + 1 < w; x += 8) border(p + (size_t)y * w + x, 1, largest);
    for (y = 8; y + 1 < h; y += 8) for (x = 0; x < w; x++) border(p + (size_t)y * w + x, w, largest);
}

static u32 byte(float v) { return v <= 0.0f ? 0 : v >= 255.0f ? 255 : (u32)(v + 0.5f); }

bool nr_film_smooth(u32 *px, int w, int h)
{
    const int cw = w / 2, ch = h / 2;
    const size_t n = (size_t)w * h, m = (size_t)cw * ch;
    float *buf, *luma, *cb, *cr, *mean;
    int x, y, i, k;
    if (w < 16 || h < 16) return true;
    buf = (float *)malloc((n + 3 * m) * sizeof(float));
    if (!buf) return false;
    luma = buf; cb = buf + n; cr = cb + m; mean = cr + m;
    for (y = 0; y < ch; y++) for (x = 0; x < cw; x++) {
        float r = 0, g = 0, b = 0, l = 0;
        for (k = 0; k < 4; k++) {
            const size_t at = (size_t)(y * 2 + (k >> 1)) * w + x * 2 + (k & 1);
            const float pr = (float)(px[at] & 0xFF), pg = (float)((px[at] >> 8) & 0xFF), pb = (float)((px[at] >> 16) & 0xFF);
            luma[at] = 0.299f * pr + 0.587f * pg + 0.114f * pb;
            r += pr; g += pg; b += pb; l += luma[at];
        }
        (void)g;
        mean[(size_t)y * cw + x] = l * 0.25f;
        cb[(size_t)y * cw + x] = (b - l) * (0.25f / 1.772f);
        cr[(size_t)y * cw + x] = (r - l) * (0.25f / 1.402f);
    }
    if (w & 1) for (y = 0; y < h; y++) luma[(size_t)y * w + w - 1] = luma[(size_t)y * w + w - 2];
    if (h & 1) for (x = 0; x < w; x++) luma[(size_t)(h - 1) * w + x] = luma[(size_t)(h - 2) * w + x];
    borders(luma, w, h, STEP_LUMA);
    borders(cb, cw, ch, STEP_COLOUR);
    borders(cr, cw, ch, STEP_COLOUR);
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) {
        /* the centre of a colour lies between its pixels: a quarter from one pair, three from the other */
        const int x0 = (x - 1) >> 1, y0 = (y - 1) >> 1;
        const float fx = x & 1 ? 0.25f : 0.75f, fy = y & 1 ? 0.25f : 0.75f, l = luma[(size_t)y * w + x];
        float sum = 0.0f, u = 0.0f, v = 0.0f;
        for (i = 0; i < 4; i++) {
            int cx = x0 + (i & 1), cy = y0 + (i >> 1);
            float d, s = ((i & 1) ? fx : 1.0f - fx) * ((i >> 1) ? fy : 1.0f - fy);
            size_t at;
            cx = cx < 0 ? 0 : cx >= cw ? cw - 1 : cx; cy = cy < 0 ? 0 : cy >= ch ? ch - 1 : cy;
            at = (size_t)cy * cw + cx;
            d = (l - mean[at]) / LIKE;
            s /= 1.0f + d * d;
            sum += s; u += s * cb[at]; v += s * cr[at];
        }
        u /= sum; v /= sum;
        px[(size_t)y * w + x] = byte(l + 1.402f * v) | byte(l - 0.344136f * u - 0.714136f * v) << 8 | byte(l + 1.772f * u) << 16 | (px[(size_t)y * w + x] & 0xFF000000u);
    }
    free(buf);
    return true;
}
