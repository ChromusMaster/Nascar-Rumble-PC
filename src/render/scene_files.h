/* Files the user gives to the scene effects: Radiance .hdr panoramas (sky and
 * its light) and .cube colour tables. Own readers; both return malloc'd data
 * and say in err what is wrong with a file. */
#ifndef NR_SCENE_FILES_H
#define NR_SCENE_FILES_H

#include "../common/common.h"

/* RGBE (.hdr): w x h x 3 floats, linear light, top row first */
float *nr_hdr_read(const u8 *d, size_t n, int *w, int *h, char *err, size_t errlen);
/* .cube with LUT_3D_SIZE 2..64: size^3 x 3 floats, red fastest */
float *nr_cube_read(const char *text, size_t n, int *size, float lo[3], float hi[3], char *err, size_t errlen);
/* IEEE half float */
u16 nr_half(float v);

#endif
