/* What a finished frame gives the video backend to show. Used by the window
 * (sdl2/main_sdl.c) and by the comparison of the renderers
 * (tests/render_check.c), so that both show the same. */
#ifndef NR_PRESENT_H
#define NR_PRESENT_H

#include "../app/app.h"
#include "video.h"

/* the backend of this name, not started; false when this platform has none */
bool nr_video_create(const char *name, nr_vbackend *b);
/* allow_hires_24: 24-bit pictures (movies) too come with the display state */
void nr_present_fill(nr_app *a, const nr_vbackend *vb, int win_w, int win_h, bool allow_hires_24, nr_vpresent *pr);
/* settings that this renderer or build cannot do are turned off, with a warning */
void nr_video_fit_settings(nr_gfx_settings *g, const char *renderer);

#endif
