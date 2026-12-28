/* Sound of the weather of the scene effects, synthesised (filtered noise and
 * drops): rain on the road and on the car, and the wind, which grows with the
 * speed. No recording is used. Mixed into the finished output; the emulated
 * sound chip is not involved. */
#ifndef NR_AMBIENCE_H
#define NR_AMBIENCE_H

#include "../common/common.h"

typedef struct {
    int rate;
    u32 seed;
    float rain, wind;              /* gains reached so far (they move slowly) */
    float hp[2], lp[2], w1[2], w2[2], in[2];
    float drop[4][2];              /* resonators of the drops */
    float gust;
} nr_ambience;

void nr_ambience_init(nr_ambience *a, int rate);
/* adds to frames of ch interleaved samples. rain, snow: 0..1; speed: m/s;
 * all 0 fades the sound out */
void nr_ambience_mix(nr_ambience *a, s16 *out, u32 frames, int ch, float rain, float snow, float speed);

#endif
