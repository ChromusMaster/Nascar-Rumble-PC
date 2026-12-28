/* Dynamic resolution: lowers the internal resolution while frames are late
 * because of the drawing, and raises it again when there is room. Frames that
 * are late because the emulation takes too long are left alone: a smaller
 * picture would not help them. Decisions only; the frontend applies them. */
#ifndef NR_DYNRES_H
#define NR_DYNRES_H

#include "../common/common.h"

typedef struct {
    int max, now;      /* internal resolution chosen by the user / in use */
    int frames, late;  /* of the current second */
    double emu, draw;  /* milliseconds of the current second */
    double emu_avg, draw_avg;   /* per frame, over the last full second */
    int good;          /* frames in a row without trouble */
    int hold;          /* good frames needed before trying a higher resolution */
    int since_raise;
    int grace;         /* frames left out after a change (textures are made again) */
} nr_dynres;

void nr_dynres_init(nr_dynres *d, int max);
/* once per frame. late: it was not ready in time; emu_ms: time of the
 * emulation; draw_ms: time of the drawing and of handing the picture over,
 * where a busy graphics card makes the program wait (and with vsync the
 * screen too). Returns the resolution to use from now on (most of the time
 * the same) */
int nr_dynres_frame(nr_dynres *d, bool late, double emu_ms, double draw_ms, bool vsync);

#endif
