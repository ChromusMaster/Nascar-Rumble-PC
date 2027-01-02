/* The game's 3D built again for the GPU renderers, every frame, from its own
 * data in RAM (gamescene.h): the track and the models with a real depth for
 * each pixel, curved where the originals are faceted, relief on rock and
 * soil, stretches of track the game leaves out, grass, and models of the
 * user's own (mods, docs/MODS.md).
 *
 * The result goes to nr_rlist.x and is only ever drawn: the console's VRAM,
 * the game's RAM and its physics stay as they are. Where the improved ground
 * is higher or lower than the one the game drives on, the cars are drawn at
 * the improved height. */
#ifndef NR_SCENE_GEOM_H
#define NR_SCENE_GEOM_H

#include "../psx/psx.h"
#include "../render/gfx.h"
#include "../render/rlist.h"

typedef struct nr_scene_geom nr_scene_geom;

nr_scene_geom *nr_scene_geom_new(psx *p);
void nr_scene_geom_free(nr_scene_geom *g);
/* The game's data is read from there from now on: the console's memory, which
 * it is at first, or a copy of it from the end of the field to draw. */
void nr_scene_geom_memory(nr_scene_geom *g, const u8 *ram, const u16 *vram);
/* where the light baked for a point of the track comes from (scene_light.h);
 * NULL: none */
void nr_scene_geom_light(nr_scene_geom *g, float (*fn)(void *user, const double world[3], const float normal[3]), void *user);
/* after a frame was recorded, first: which triangles are the backdrop
 * (NR_SOBJ_SKY), told by the vertices of the track */
void nr_scene_geom_backdrop(nr_scene_geom *g, nr_rlist *l);
/* after a frame was recorded */
void nr_scene_geom_frame(nr_scene_geom *g, nr_rlist *l, const nr_gfx_settings *s);

#endif
