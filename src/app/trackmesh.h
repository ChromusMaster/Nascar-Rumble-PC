/* The mesh of the track the game loaded last, for the audio's ray tracing and
 * the scene effects: the game's memory tells which .TRK file of the disc it is,
 * and here it is decoded (formats.h). */
#ifndef NR_TRACKMESH_H
#define NR_TRACKMESH_H

#include "../common/common.h"
#include "../disc/disc.h"
#include "../psx/psx.h"

typedef struct {
    float (*v)[3];         /* metres, y up */
    u32 nv;
    u32 (*tri)[3];
    u32 ntri;
    u8 *mat;               /* surface of each triangle (audio/spatial.h, NR_MAT_*) */
} nr_trackmesh;

typedef struct nr_trackfiles nr_trackfiles;

/* the track files of the disc, and which of them is read; NULL without memory */
nr_trackfiles *nr_trackfiles_open(nr_disc *d);
void nr_trackfiles_close(nr_trackfiles *t);
/* Every frame: the track whose name the game keeps. What is read from the disc
 * counts only while that is no name of a track: the drive reads on after the
 * end of a file, and the music lies just before the tracks, so in the middle of
 * a race it passes over the files of others. */
void nr_trackfiles_look(nr_trackfiles *t, psx *p);
/* number of the track file loaded last, -1 none yet */
int nr_trackfiles_seen(const nr_trackfiles *t);
/* the same, set by a snapshot (loading one reads no track) */
void nr_trackfiles_set(nr_trackfiles *t, int idx);
/* decodes track file idx; who: log section. false: no mesh (logged) */
bool nr_trackfiles_mesh(nr_trackfiles *t, int idx, const char *who, nr_trackmesh *m);
void nr_trackmesh_free(nr_trackmesh *m);

#endif
