#ifndef NR_STEP_CHECK_H
#define NR_STEP_CHECK_H

#include "../src/psx/psx.h"

#include <stdio.h>

/* Returns the number of mismatches plus covered instructions that never ran
 * (0 = every model matches the interpreter); -1 when out of memory. */
int nr_step_check(const u8 *ram, unsigned trials, FILE *log);

#endif
