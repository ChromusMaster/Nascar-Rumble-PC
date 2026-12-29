/* Optional Steam Audio backend for spatial.c (Valve, Apache-2.0). Built only
 * with -DNR_STEAMAUDIO=ON and the SDK's include folder (the SDK stays outside
 * this repository); phonon.dll / libphonon.so is loaded at run time from the
 * program's folder. Without it every function here is a no-op and creation
 * fails with a reason, so the engine's own processing is used. */
#ifndef NR_STEAMAUDIO_H
#define NR_STEAMAUDIO_H

#include "spatial.h"

typedef struct nr_steam nr_steam;

/* true when this build has the backend and the library loads */
bool nr_steam_available(void);
nr_steam *nr_steam_create(int rate, int block, int channels, bool binaural, int raytrace, char *why, size_t n);
void nr_steam_destroy(nr_steam *s);
void nr_steam_set_mesh(nr_steam *s, const float (*v)[3], u32 nv, const u32 (*tri)[3], u32 ntri, const u8 *mat);
/* listener and sources once per video frame (NULL: nothing placed); side: 0,
 * or -1 / +1 = everything inside the left / right half (split screen) */
void nr_steam_update(nr_steam *s, const nr_spatial_listener *l, int side, const nr_spatial_source src[24]);
/* one block: the 24 mono voices -> added to out (channels interleaved) */
void nr_steam_block(nr_steam *s, const float *const mono[24], float *out);

#endif
