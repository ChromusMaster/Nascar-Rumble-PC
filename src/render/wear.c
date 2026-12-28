/* Pictures of a worn road (see wear.h). */
#include "wear.h"

#include <math.h>
#include <string.h>

#define N NR_WEAR_SIZE

static u32 g_seed;
static float rnd(void)
{
    g_seed ^= g_seed << 13; g_seed ^= g_seed >> 17; g_seed ^= g_seed << 5;
    return (float)(g_seed & 0xFFFFu) / 65535.0f;
}

static float cell(int x, int y, u32 s)
{
    u32 h = (u32)(x & 255) * 0x8DA6B343u ^ (u32)(y & 255) * 0xD8163841u ^ s * 0xCB1AB31Fu;
    h ^= h >> 13; h *= 0x5BD1E995u; h ^= h >> 15;
    return (float)(h & 0xFFFFu) / 65535.0f;
}

static float noise(float x, float y, u32 s)
{
    int ix = (int)floorf(x), iy = (int)floorf(y);
    float fx = x - (float)ix, fy = y - (float)iy, a, b;
    fx = fx * fx * (3.0f - 2.0f * fx); fy = fy * fy * (3.0f - 2.0f * fy);
    a = cell(ix, iy, s) + (cell(ix + 1, iy, s) - cell(ix, iy, s)) * fx;
    b = cell(ix, iy + 1, s) + (cell(ix + 1, iy + 1, s) - cell(ix, iy + 1, s)) * fx;
    return a + (b - a) * fy;
}

/* a line that wanders, thinner towards its end, with branches */
static void crack(float *d, float x, float y, float a, float len, float wide, float dark, int depth)
{
    float at = 0;
    while (at < len) {
        float w = wide * (1.0f - 0.7f * at / len);
        int ix, iy, r = (int)ceilf(w) + 1;
        for (iy = (int)y - r; iy <= (int)y + r; iy++)
            for (ix = (int)x - r; ix <= (int)x + r; ix++) {
                float e = sqrtf(((float)ix + 0.5f - x) * ((float)ix + 0.5f - x) + ((float)iy + 0.5f - y) * ((float)iy + 0.5f - y)), v;
                if (ix < 2 || iy < 2 || ix >= N - 2 || iy >= N - 2) continue;
                v = (w + 0.5f - e) * dark;
                v = v > dark ? dark : v;
                if (v > d[iy * N + ix]) d[iy * N + ix] = v;
            }
        a += (rnd() - 0.5f) * 0.55f;
        x += cosf(a) * 0.7f; y += sinf(a) * 0.7f;
        at += 0.7f;
        if (depth > 0 && rnd() < 0.022f) crack(d, x, y, a + (rnd() < 0.5f ? -1.0f : 1.0f) * (0.5f + rnd() * 0.8f), (len - at) * 0.6f, w * 0.75f, dark * 0.85f, depth - 1);
    }
}

void nr_wear_picture(int kind, u32 *px)
{
    static float d[N * N];
    int x, y, i;
    memset(d, 0, sizeof(d));
    g_seed = 0x1234567u + (u32)kind * 7919u;
    switch (kind) {
    case NR_WEAR_CRACKS:
        for (i = 0; i < 4; i++) crack(d, 64.0f + (rnd() - 0.5f) * 40.0f, 64.0f + (rnd() - 0.5f) * 40.0f, rnd() * 6.283f, 75.0f, 0.9f, 0.32f, 3);
        break;
    case NR_WEAR_SEAM:
        crack(d, 6.0f, 60.0f, 0.0f, 175.0f, 1.8f, 0.27f, 1);
        break;
    case NR_WEAR_STAIN:
        for (y = 0; y < N; y++)
            for (x = 0; x < N; x++) {
                float u = ((float)x + 0.5f - N / 2) / (N / 2), v = ((float)y + 0.5f - N / 2) / (N / 2);
                float r = sqrtf(u * u + v * v) + (noise((float)x / 14.0f, (float)y / 14.0f, 3) - 0.5f) * 0.55f;
                float k = 1.0f - (r - 0.35f) / 0.5f;
                k = k < 0 ? 0 : k > 1 ? 1 : k;
                d[y * N + x] = k * k * 0.30f * (0.7f + 0.6f * noise((float)x / 5.0f, (float)y / 5.0f, 5));
                if (sqrtf(u * u + v * v) > 0.97f) d[y * N + x] = 0;
            }
        break;
    default:
        for (y = 0; y < N; y++)
            for (x = 0; x < N; x++) {
                float w = (noise((float)x / 20.0f, (float)y / 20.0f, 9) - 0.5f) * 5.0f, a = (float)(x < N - 1 - x ? x : N - 1 - x) - 10.0f + w, b = (float)(y < N - 1 - y ? y : N - 1 - y) - 14.0f + w;
                float e = a < b ? a : b;
                if (e < 0) continue;
                d[y * N + x] = e < 3.0f ? 0.30f : 0.10f + 0.06f * noise((float)x / 2.0f, (float)y / 2.0f, 11);
            }
        break;
    }
    for (i = 0; i < N * N; i++) {
        u32 v = (u32)(d[i] * 255.0f + 0.5f);
        px[i] = v ? v | v << 8 | v << 16 | 0x80000000u : 0;
    }
}
