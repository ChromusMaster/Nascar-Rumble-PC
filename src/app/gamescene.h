/* The game's own 3D data in the emulated RAM: the track being raced and the
 * models of the cars and of the objects on the road (docs/FORMATS.md, "In
 * memory"). Read only, checked against damaged or missing data; the scene
 * effects build their geometry from it (scene_geom.h). Nothing here is kept
 * on disk. */
#ifndef NR_GAMESCENE_H
#define NR_GAMESCENE_H

#include "../common/common.h"

#define NR_GD_TRACK    0x800AF8D8u   /* pointer to the record of the track */
#define NR_GD_WORK     0x800AF56Cu   /* pointer to the work area of the model drawing */
#define NR_GD_MODELS   0x984u        /* s16 count, then the list of models drawn (work area) */
#define NR_GD_VISIBLE  0x800B62A0u   /* u8 per stretch, 0xBC per player: 0 = not drawn */
#define NR_GD_VIS_STEP 0xBCu
#define NR_GD_LEVELS   4             /* sizes of each texture: whole, 1/2, 1/4, 1/8 */

/* a texture as the console finds it in VRAM */
typedef struct {
    u16 tp_x, tp_y, clut_x, clut_y;
    u8 mode;               /* 0 = 4 bits, 1 = 8 bits, 2 = 15 bits */
    u8 semi_mode;
    u8 u[4], v[4];         /* one per corner of the face */
} nr_game_tex;

enum { NR_GT_FLAT = 1, NR_GT_OVER = 2, NR_GT_SEMI = 4 };
#define NR_GT_DIRT 11      /* surface code of loose ground; 0 = road, rock..., 255 = nothing drives there */

typedef struct {
    u32 v[3];              /* vertices, anticlockwise seen from the front */
    u8 corner[3];          /* which corner of the game's face each one is */
    u8 col[3];             /* colour table entries */
    u16 region;            /* texture record */
    u8 flags;              /* NR_GT_* (OVER: drawn over the faces it lies on) */
    u8 surface;
} nr_game_tri;

typedef struct {
    float (*v)[3];         /* world units, y up */
    u32 nv;
    nr_game_tri *tri;
    u32 ntri;
    u32 *seg;              /* first triangle of each stretch, nseg + 1 entries */
    u32 nseg;
    u32 regions[NR_GD_LEVELS], nregions;   /* tables in RAM */
    u32 colours;
    u32 key;               /* changes with the track */
} nr_game_track;

/* cheap test: the identity of the track in RAM, 0 = none */
u32 nr_game_track_key(const u8 *ram);
bool nr_game_track_read(const u8 *ram, nr_game_track *t);
void nr_game_track_free(nr_game_track *t);
bool nr_game_track_tex(const u8 *ram, const nr_game_track *t, int level, u32 region, nr_game_tex *out);
/* colour of a table entry, 128 = the texture as it is */
void nr_game_track_colour(const u8 *ram, const nr_game_track *t, u8 entry, u8 rgb[3]);

enum { NR_GM_GOURAUD = 1, NR_GM_LIT = 2, NR_GM_SHINE = 4, NR_GM_SHINE2 = 8, NR_GM_QUAD = 16,
       NR_GM_SEMI = 32 };     /* blended where its texels say so: the game sets it while the shield works */

typedef struct {
    u8 v[4], n[4];         /* vertex and normal of each corner; a triangle repeats corner 2 in 3 */
    u8 flags;              /* NR_GM_* */
    u8 rgb[3];             /* colour of a face without light */
    nr_game_tex tex;
} nr_game_face;

typedef struct {
    s16 (*v)[3], (*n)[3];  /* model units (1 = a world unit), normals 4096 = 1 */
    int nv, nn;
    nr_game_face *f;
    int nf;
    u8 lamp[12];           /* vertices of the lamps, 0xFF = none */
    u32 id;                /* CRC of the shape: the same model in every race */
} nr_game_model;

bool nr_game_model_read(const u8 *ram, u32 model, int lod, nr_game_model *m);
void nr_game_model_free(nr_game_model *m);
/* a number that changes with the shape or the pictures of a model, cheap
 * enough for every model of every frame; 0 = not a model */
u32 nr_game_model_sig(const u8 *ram, u32 model, int lod);

/* a model the game is about to draw */
typedef struct {
    u32 at, model;         /* the record and its model */
    int lod;
    u8 flags;
    s32 rot[9], pos[3];    /* model to view as stored: 1.0 = 0x10000, y up */
    s32 ground;            /* height of the road under it, world units */
    u32 light, shine;      /* record of the light; colour of the reflection, 0 = none */
} nr_game_instance;

/* The wheels of a car: the records of their models and where they sit at rest,
 * in the axes of its body, world units. Read from the record of how the car
 * drives, which begins with the light of its body. */
#define NR_GD_WHEELS 4
typedef struct { u32 at[NR_GD_WHEELS], model[NR_GD_WHEELS]; float place[NR_GD_WHEELS][3]; } nr_game_wheels;
bool nr_game_wheels_get(const u8 *ram, u32 light, nr_game_wheels *o);

int nr_game_instances(const u8 *ram);
bool nr_game_instance_get(const u8 *ram, int i, nr_game_instance *o);
/* light the game gives a model (GTE registers): rows of the light and colour
 * matrices, the ambient colour and the base colour; 1.0 = full */
typedef struct { float dir[9], col[9], back[3], base[3]; } nr_game_light;
bool nr_game_light_get(const u8 *ram, u32 record, nr_game_light *o);

#endif
