/* Light of the track baked with ray tracing on the CPU: how much of the sky
 * each point of the scenery sees, with the light bounced by what hides it.
 * Points are baked by a thread of their own the first time they are drawn
 * and kept for the rest of the race (an irradiance cache). */
#ifndef NR_SCENE_LIGHT_H
#define NR_SCENE_LIGHT_H

#include "trackmesh.h"

typedef struct nr_scene_light nr_scene_light;

nr_scene_light *nr_scene_light_new(void);
void nr_scene_light_free(nr_scene_light *s);
/* another track: takes the mesh over (freed later) and forgets the points */
void nr_scene_light_track(nr_scene_light *s, nr_trackmesh *m);
/* 0..1, or -1 while it is not known. n: unit normal, world. user: nr_scene_light */
float nr_scene_light_at(void *user, const double world[3], const float n[3]);
/* bakes the points asked for since the last call; once per frame */
void nr_scene_light_kick(nr_scene_light *s);
/* waits for the points asked for so far (tests) */
void nr_scene_light_sync(nr_scene_light *s);
u32 nr_scene_light_count(const nr_scene_light *s);

#endif
