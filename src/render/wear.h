/* Pictures of a worn road, made by the engine: cracks, stains, patches.
 * They hold how much light they take away (grey; alpha 0 = nothing). */
#ifndef NR_WEAR_H
#define NR_WEAR_H

#include "../common/common.h"

enum { NR_WEAR_CRACKS, NR_WEAR_STAIN, NR_WEAR_PATCH, NR_WEAR_SEAM, NR_WEAR_COUNT };
#define NR_WEAR_SIZE 128

/* NR_WEAR_SIZE x NR_WEAR_SIZE pixels, R in the low byte */
void nr_wear_picture(int kind, u32 *rgba);

#endif
