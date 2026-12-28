/* Synthesised weather (see ambience.h). */
#include "ambience.h"

#include <math.h>
#include <string.h>

void nr_ambience_init(nr_ambience *a, int rate)
{
    memset(a, 0, sizeof(*a));
    a->rate = rate > 0 ? rate : 44100;
    a->seed = 0x6E72u;
}

static float noise(nr_ambience *a)
{
    a->seed ^= a->seed << 13; a->seed ^= a->seed >> 17; a->seed ^= a->seed << 5;
    return (float)(s32)a->seed * (1.0f / 2147483648.0f);
}

static float coef(float hz, int rate) { return 1.0f - expf(-6.2831853f * hz / (float)rate); }

void nr_ambience_mix(nr_ambience *a, s16 *out, u32 frames, int ch, float rain, float snow, float speed)
{
    static const float tone[4] = { 1450.0f, 2100.0f, 2900.0f, 3900.0f };
    float sp = speed / 70.0f, want_rain = rain, want_wind, slow, chp, clp, cw, ring[4], turn[4], drops;
    u32 i;
    int k, c;
    if (sp < 0.0f) sp = 0.0f;
    if (sp > 1.4f) sp = 1.4f;
    want_wind = rain + snow > 0.0f ? 0.25f * (rain > snow ? rain : snow) + 0.75f * sp * sp : 0.0f;
    if (want_rain <= 0.0f && want_wind <= 0.0f && a->rain < 1e-4f && a->wind < 1e-4f) return;
    slow = coef(0.6f, a->rate);
    chp = coef(700.0f, a->rate);
    clp = coef(6500.0f, a->rate);
    cw = coef(140.0f + 420.0f * sp, a->rate);
    drops = 90.0f / (float)a->rate;
    for (k = 0; k < 4; k++) { ring[k] = expf(-1.0f / (0.0035f * (float)a->rate)); turn[k] = 2.0f * ring[k] * cosf(6.2831853f * tone[k] / (float)a->rate); }
    for (i = 0; i < frames; i++) {
        float patter = 0.0f;
        a->rain += (want_rain - a->rain) * slow;
        a->wind += (want_wind - a->wind) * slow;
        a->gust += (noise(a) - a->gust) * slow * 0.5f;
        for (k = 0; k < 4; k++) {
            /* a drop now and then rings a short resonance (the roof) */
            float hit = noise(a) * 0.5f + 0.5f < drops ? noise(a) : 0.0f;
            float y = turn[k] * a->drop[k][0] - ring[k] * ring[k] * a->drop[k][1] + hit;
            a->drop[k][1] = a->drop[k][0];
            a->drop[k][0] = y;
            patter += y;
        }
        for (c = 0; c < ch; c++) {
            int s = c & 1;
            float v;
            s32 o;
            if (c < 2) {
                float n = noise(a);
                a->hp[s] += (n - a->hp[s]) * chp;
                a->lp[s] += (n - a->hp[s] - a->lp[s]) * clp;
                a->w1[s] += (noise(a) - a->w1[s]) * cw;
                a->w2[s] += (a->w1[s] - a->w2[s]) * cw;
                a->in[s] = a->lp[s] * a->rain * 0.055f + patter * a->rain * 0.012f + a->w2[s] * a->wind * (0.85f + a->gust * 24.0f) * 0.55f;
            }
            if (ch > 2 && c == 3) continue;                 /* no weather in the subwoofer channel */
            v = a->in[s] * (ch > 2 && c == 2 ? 0.5f : 1.0f);
            if (v > 0.5f) v = 0.5f;
            if (v < -0.5f) v = -0.5f;
            o = out[(size_t)i * (size_t)ch + (size_t)c] + (s32)(v * 32767.0f);
            out[(size_t)i * (size_t)ch + (size_t)c] = (s16)(o > 32767 ? 32767 : o < -32768 ? -32768 : o);
        }
    }
}
