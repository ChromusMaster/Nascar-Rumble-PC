/* How much the graphics card has worked for this program, whatever API it
 * uses: the figures of the Task Manager on Windows 10 and later, those of the
 * kernel's drivers on Linux (amdgpu, i915, xe, nouveau, panfrost...; not
 * NVIDIA's own driver).
 *
 * A card that has little to do slows its clock down, up to ten times, and is
 * then "busy" most of the time with very little work: an RTX 3060 at 210 of
 * its 2130 MHz takes 15 of its 170 W at any use the Task Manager shows. So
 * the time is counted at the speed the card had: a second at a tenth of the
 * highest clock is a tenth of a second of work. Windows tells the clock
 * (drivers of 2018 and later); without it the time counts as it is. */
#ifndef NR_GPULOAD_H
#define NR_GPULOAD_H

#include "../common/common.h"

typedef struct nr_gpuload nr_gpuload;

/* NULL: this system does not tell */
nr_gpuload *nr_gpuload_open(void);
void nr_gpuload_close(nr_gpuload *g);
/* seconds of work at the highest clock, all engines together, since the
 * program started; takes one or two milliseconds */
double nr_gpuload_worked(nr_gpuload *g);

#endif
