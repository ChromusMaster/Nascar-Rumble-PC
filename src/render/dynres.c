/* Dynamic resolution (see dynres.h). */
#include "dynres.h"

#include <string.h>

#define WINDOW 60             /* frames looked at together */
#define TOO_LATE 15           /* late frames in them that lower the resolution */
#define DRAW_MS 5.0           /* drawing time per frame from which a smaller picture helps */
#define GRACE 45
#define HOLD_MIN 600
#define HOLD_MAX 9600

void nr_dynres_init(nr_dynres *d, int max)
{
    memset(d, 0, sizeof(*d));
    d->max = d->now = max < 1 ? 1 : max;
    d->hold = HOLD_MIN;
    d->since_raise = HOLD_MAX;
}

static void change(nr_dynres *d, int by)
{
    d->now += by;
    d->grace = GRACE;
}

int nr_dynres_frame(nr_dynres *d, bool late, double emu_ms, double draw_ms, bool vsync)
{
    bool drawing;
    if (d->grace > 0) { d->grace--; return d->now; }
    d->frames++;
    if (late) d->late++;
    d->emu += emu_ms;
    d->draw += draw_ms;
    if (d->since_raise < HOLD_MAX) d->since_raise++;
    if (d->frames < WINDOW) return d->now;
    /* With vsync the wait for the screen is part of the drawing time: a late
     * frame then waits up to one refresh, less than the emulation that made
     * it late. */
    drawing = d->draw >= DRAW_MS * WINDOW && (!vsync || d->draw > d->emu);
    if (d->late >= TOO_LATE && drawing) {
        if (d->now > 1) {
            change(d, -1);
            /* the last step up was too much: wait longer before the next one */
            if (d->since_raise < HOLD_MIN && d->hold < HOLD_MAX) d->hold *= 2;
        }
        d->good = 0;
    } else if (d->late <= 2 || !drawing) {
        d->good += WINDOW;
        if (d->now < d->max && d->good >= d->hold) { change(d, 1); d->good = 0; d->since_raise = 0; }
    } else d->good = 0;
    d->emu_avg = d->emu / WINDOW;
    d->draw_avg = d->draw / WINDOW;
    d->frames = d->late = 0;
    d->emu = d->draw = 0.0;
    return d->now;
}
