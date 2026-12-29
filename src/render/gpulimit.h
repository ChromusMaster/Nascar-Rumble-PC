/* Limit of the graphics card's use, chosen by the player (engine.gpu_limit):
 * keeps the work it does for this program, over any second, below that share
 * of what it can do. First only pictures that differ from the one on screen are
 * shown; then the supersampling and the internal resolution go down, as far
 * as needed; last, fewer pictures are shown. All of it comes back when there
 * is room again. The game itself always runs at its own pace. Decisions
 * only: the frontend measures (platform/gpuload.h) and applies them. */
#ifndef NR_GPULIMIT_H
#define NR_GPULIMIT_H

#include "../common/common.h"

typedef struct {
    double limit;                 /* share of what the card can do, 0..1; 0 = no limit */
    struct { int internal, aa; double cost; } step[24];   /* [0] = the player's settings */
    int nstep, at;
    int every;                    /* one of so many new pictures is shown */
    double share;                 /* use over the last second */
    /* the rest is internal */
    struct { double t, worked; } r[64];
    int nr;
    double since, since_worked;   /* the last change */
    double over, good, hold, raised;    /* seconds */
    double shown;
    int skipped;
} nr_gpulimit;

/* percent: 0 = no limit. internal, aa: the player's settings */
void nr_gpulimit_init(nr_gpulimit *g, int percent, int internal, int aa);
/* a measurement, some ten times a second: the clock and how long the card has
 * worked for this program so far, in seconds. True: step[at] changed */
bool nr_gpulimit_reading(nr_gpulimit *g, double t, double worked);
/* once per frame: show it? changed: it differs from the one on screen */
bool nr_gpulimit_show(nr_gpulimit *g, double t, bool changed);

#endif
