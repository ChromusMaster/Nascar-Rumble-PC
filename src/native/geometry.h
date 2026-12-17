/* Integer geometry shared by native callers and the console adapter. */
#ifndef NR_NATIVE_GEOMETRY_H
#define NR_NATIVE_GEOMETRY_H

#include <stdint.h>

typedef struct { int16_t x, y; } nr_point16;
typedef struct { int16_t x, y, z; } nr_vector16;
typedef struct { int32_t x, y, z; } nr_vector32;

/* Signed double area. Coordinate differences can span 65535 units. */
static inline int64_t nr_orient2d(nr_point16 a, nr_point16 b, nr_point16 p)
{
    int64_t dx = (int64_t)b.x - a.x;
    int64_t dy = (int64_t)b.y - a.y;
    return dx * ((int64_t)p.y - a.y) - dy * ((int64_t)p.x - a.x);
}

/* Exact components fit in signed 32 bits for signed 16-bit inputs. */
static inline nr_vector32 nr_cross16(nr_vector16 a, nr_vector16 b)
{
    nr_vector32 result = {
        (int32_t)a.y * b.z - (int32_t)a.z * b.y,
        (int32_t)a.z * b.x - (int32_t)a.x * b.z,
        (int32_t)a.x * b.y - (int32_t)a.y * b.x
    };
    return result;
}

/* Row-major Q12 transform. The result retains all 12 fractional bits.
 * Each mask records axes that wrapped during any intermediate addition. */
typedef struct {
    int64_t axis[3];
    unsigned positive, negative;
} nr_transform_result;

nr_transform_result nr_transform_q12(int16_t matrix[3][3], const int16_t point[3],
                                     const int32_t translation[3]);

/* Screen coordinates and scale are Q16, before viewport clipping. */
typedef struct {
    int64_t x, y;
    uint32_t scale;
    int near_limit;
} nr_projection;

nr_projection nr_project_q16(nr_point16 xy, uint16_t depth, uint16_t focal,
                             int32_t center_x, int32_t center_y);

#endif
