/* Geometry inputs and results. Keep the packed word order for snapshots.
 * Native callers can use the fields directly without CPU transfer instructions. */
#ifndef NR_GEOMETRY_STATE_H
#define NR_GEOMETRY_STATE_H

#include "geometry.h"

typedef struct { uint32_t xy, z; } nr_vertex_words;
typedef struct { uint32_t packed[5]; } nr_matrix_words;

typedef struct {
    nr_vertex_words vertex[3];
    uint32_t color, order_depth;
    uint32_t ir[4];
    uint32_t screen[3], screen_push;
    uint32_t depth[4];
    uint32_t rgb[3], reserved;
    uint32_t mac[4];
    uint32_t color_in, color_out, sign_input, sign_count;
} nr_geometry_data;

typedef struct {
    nr_matrix_words rotation;
    uint32_t translation[3];
    nr_matrix_words light;
    uint32_t ambient[3];
    nr_matrix_words color;
    uint32_t far_color[3];
    uint32_t center_x, center_y, focal, cue_scale, cue_offset;
    uint32_t depth_scale3, depth_scale4, flags;
} nr_geometry_control;

static inline nr_vector16 nr_vertex_unpack(nr_vertex_words v)
{
    nr_vector16 result = {(int16_t)v.xy, (int16_t)(v.xy >> 16), (int16_t)v.z};
    return result;
}

static inline void nr_matrix_unpack(const nr_matrix_words *matrix, int16_t out[3][3])
{
    int i;
    for (i = 0; i < 9; ++i)
        out[i / 3][i % 3] = (int16_t)(matrix->packed[i / 2] >> ((i & 1) * 16));
}

static inline void nr_screen_push(nr_geometry_data *data, uint32_t xy)
{
    data->screen[0] = data->screen[1];
    data->screen[1] = data->screen[2];
    data->screen[2] = xy;
}

static inline unsigned nr_sign_count(uint32_t value)
{
    unsigned n = 0;
    if (value & 0x80000000u) value = ~value;
    while (n < 32 && !(value & 0x80000000u)) {
        value <<= 1;
        ++n;
    }
    return n;
}

#endif
