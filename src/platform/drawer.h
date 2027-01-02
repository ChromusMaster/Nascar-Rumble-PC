/* Draws the picture on a thread of its own, while the front end emulates the
 * next field. Without it the two take turns, and a field that has both does
 * not fit into 1/60 s with every scene effect on.
 *
 * The console's fields go through a few places in turn: one is being
 * recorded, the others wait to be drawn or are drawn, in order. What the
 * drawing reads of the console (the game's 3D data, app/scene_geom.h) is
 * copied with them, so it does not see the next field.
 *
 * Nothing but the thread may touch the renderer, the recorded lists or what
 * nr_app_scene uses while fields are on their way: call nr_drawer_wait before
 * changing the settings or the window, before opening a state and before
 * using the renderer directly. */
#ifndef NR_DRAWER_H
#define NR_DRAWER_H

#include "../app/app.h"
#include "video.h"

typedef struct nr_drawer nr_drawer;

/* NULL: the two cannot work side by side with these settings or this
 * renderer, or there is no memory or thread for it */
nr_drawer *nr_drawer_open(nr_app *a, nr_vbackend *vb);
/* finishes the drawing; a and vb go on as if it had never been there */
void nr_drawer_close(nr_drawer *d);
/* The field nr_app_frame has just recorded: draws it and shows it as pr says
 * (NULL: it is not shown). The overlay of pr is copied. Returns when there is
 * room for the next field. */
void nr_drawer_field(nr_drawer *d, const nr_vpresent *pr);
/* returns when everything is drawn */
void nr_drawer_wait(nr_drawer *d);

#endif
