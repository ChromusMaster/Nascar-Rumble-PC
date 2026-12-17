/* Fixed-point channel arithmetic, independent of register and FIFO state. */
#ifndef NR_NATIVE_LIGHTING_H
#define NR_NATIVE_LIGHTING_H

#include <stdint.h>

static inline int32_t nr_square16(int16_t x)
{
    return (int32_t)x * x;
}

/* Pass zero for a plain product, or a prior result in the same units. */
static inline int64_t nr_accumulate16(int64_t base, int16_t value, int16_t weight)
{
    return base + (int32_t)value * weight;
}

/* A unit light intensity is 4096. Keep 16 fractional bits for RGB. */
static inline int32_t nr_light_channel(uint8_t color, int16_t intensity)
{
    return (int32_t)color * intensity * 16;
}

typedef struct {
    int64_t delta, value;
    int clipped;
} nr_color_mix;

/* The intermediate difference is narrowed to 32 bits, then saturated
 * to signed 16 bits before weighting. shift is either 0 or 12. */
static inline nr_color_mix nr_mix_channel(int32_t source, int32_t target,
                                          int16_t weight, unsigned shift)
{
    nr_color_mix mix;
    int64_t scaled;
    mix.delta = (int64_t)target * 4096 - source;
    scaled = mix.delta;
    if (shift == 12) {
        /* Round toward negative infinity even on a non-arithmetic shift host. */
        scaled = (scaled - (scaled < 0 ? 4095 : 0)) / 4096;
    }
    scaled = (int64_t)(uint32_t)scaled;
    if (scaled > INT32_MAX) scaled -= INT64_C(4294967296);
    mix.clipped = scaled < INT16_MIN || scaled > INT16_MAX;
    if (scaled < INT16_MIN) scaled = INT16_MIN;
    if (scaled > INT16_MAX) scaled = INT16_MAX;
    mix.value = nr_accumulate16(source, (int16_t)scaled, weight);
    return mix;
}

#endif
