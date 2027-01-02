/* Scene tracking for the enhanced renderers (render/scene.h): tells which
 * camera and which object each perspective transform of the game belongs to,
 * finds the direction of the game's sun and the surface of each texture.
 * Reads the emulated machine only. */
#ifndef NR_SCENE_TRACK_H
#define NR_SCENE_TRACK_H

#include "../psx/psx.h"
#include "../render/rlist.h"

struct nr_pgxp_s;
typedef struct nr_scene_track nr_scene_track;

nr_scene_track *nr_scene_track_new(psx *p);
void nr_scene_track_free(nr_scene_track *t);
/* turns the classification of transforms on (or off, t = NULL) */
void nr_scene_track_attach(nr_scene_track *t, struct nr_pgxp_s *c);
/* after a frame was recorded: fills nr_rscene.mat of the world triangles */
void nr_scene_track_materials(nr_scene_track *t, nr_rlist *l, const u16 *vram);
/* surface (NR_SMAT_*) of the texture of a command: only its texture fields
 * are looked at */
u8 nr_scene_surface(const u16 *vram, const nr_rcmd *r);

#endif
