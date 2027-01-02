/* What the enhanced renderers know about the 3D scene behind a frame.
 *
 * The console draws a flat list of coloured triangles: no depth buffer, no
 * camera, no lights. The scene effects (scenefx.h) need all three. They are
 * recovered here without touching the game:
 *
 *  - every perspective transform of the GTE is classified (which camera it
 *    belongs to, and whether it moves the world, a car or something else)
 *    from the matrix the game loaded and the camera and race objects in RAM
 *    (app/scene_track.c, docs/RAM_MAP.md);
 *  - the classification gives each projected vertex a tag and its depth in
 *    world units (the game draws the world at 1/16, distant cars at 1/2 of
 *    their size), kept with the PGXP vertex (pgxp.h);
 *  - the backdrop (sky dome, mountains) follows the camera at a fraction of
 *    its movement and is drawn first: it is what the game draws before the
 *    first vertex that stays at one place of the world;
 *  - the sun is the light direction the game loads to shade the cars.
 *
 * Read only: nothing here changes what the game computes or its VRAM. */
#ifndef NR_SCENE_H
#define NR_SCENE_H

#include "../common/common.h"

#define NR_SCENE_UNITS_PER_M 675.0f  /* the same scale as NR_GS_UNITS_PER_M */
#define NR_SCENE_OBJS 24
#define NR_SCENE_VIEWS 8             /* ring of recent views, power of two */

/* what a vertex belongs to: NR_SOBJ_WORLD, 1 + index of a race object, ... */
enum {
    NR_SOBJ_WORLD = 0,     /* scenery: seen at the same place of the world before */
    NR_SOBJ_FIRST = 1,
    NR_SOBJ_EFFECT = 249,  /* a puff of smoke, a flame, a spark: what the game's emitters draw */
    NR_SOBJ_OTHER = 250,   /* something that moves and is not a race object */
    NR_SOBJ_SKY = 251,     /* the backdrop: sky dome, mountains */
    NR_SOBJ_FRESH = 252,   /* placed like the world but not seen before: scenery that came
                              into view, or the backdrop (which one: nr_rlist, when sorted) */
    NR_SOBJ_NONE = 255
};

typedef struct {
    double pos[3];       /* world, metres, y up */
    float rot[9];        /* object to world, row-major */
    float vrot[9], vpos[3]; /* object to view as the game drew it, metres */
    bool drawn;          /* vrot, vpos are set */
    u32 at;              /* its record in RAM */
    u32 id;
    bool car;
} nr_scene_obj;

typedef struct {
    u32 serial;          /* changes with every view; 0 = empty */
    int player;
    double eye[3];         /* where the camera is; the console draws the world from `cam`, up to 2.4 cm beside it */
    double cam[3];       /* camera position, metres, y up */
    float rot[9];        /* world to view, rows: right, down, forward */
    float focal[2];      /* native pixels (x narrowed in widescreen) */
    float centre[2];     /* projection centre, native pixels from the drawing offset
                            (from the VRAM origin in nr_rlist.view) */
    int clip[4];         /* nr_rlist.view: drawing area x1, y1, x2, y2 (inclusive), VRAM */
    int nobj;
    nr_scene_obj obj[NR_SCENE_OBJS];
    float sun[3];        /* unit vector to the sun, world; all 0 = not known */
    int player_obj;      /* index in obj[] of the car the camera follows, -1 none */
    float speed;         /* metres per second of that car */
} nr_scene_view;

/* a model of the game drawn in a view (app/gamescene.h) */
#define NR_SCENE_MODELS 31
#define NR_SCENE_PARTS (NR_SCENE_MODELS + 24)   /* those, and the wheels app/scene_geom.c adds */
#define NR_SCENE_SOME_MODEL 255   /* nr_rscene.model: of a model, not known which */
typedef struct {
    u32 at, model;       /* record and model in RAM */
    int lod, obj;        /* obj: index in the view's obj[], -1 = not a race object */
    int part_of;         /* the car a wheel is on (index in obj[]), -1 = none; set by app/scene_geom.c */
    float rot[9];        /* model to view (right, down, forward) */
    float pos[3];        /* the same, world units */
    s32 ground;          /* height of the road under it, world units */
    u32 light, shine;    /* record of its light; colour of the reflection the game draws */
    u8 flags;
} nr_scene_model;

/* The game's geometry for the renderers: shadow maps, reflection probes and
 * ray tracing. A mesh keeps its serial while its content does not change. */
typedef struct {
    u32 v[3];
    float uv[3][2];      /* texels in the texture page */
    u8 rgb[3][3];        /* vertex colours, 128 = the texture as it is */
    u8 mode, mat;        /* texture mode (nr_rcmd.tp_mode); surface NR_SMAT_* */
    u8 flags;            /* NR_SFACE_* */
    u16 tp_x, tp_y, clut_x, clut_y;
    u8 rect[4];          /* texels of the picture: u0, v0, u1, v1 inclusive */
} nr_scene_face;
enum { NR_SFACE_SEMI = 1, NR_SFACE_CUTOUT = 2, NR_SFACE_PLAIN = 4 /* no texture */ };

typedef struct {
    const float (*v)[3]; /* metres, y up (a model: in its own axes) */
    const float (*n)[3]; /* normals of the vertices */
    const nr_scene_face *f;
    u32 nv, nf, serial;
    float radius;        /* of a model, around its origin */
} nr_scene_mesh;

/* a model placed in the world */
typedef struct {
    const nr_scene_mesh *mesh;
    float rot[9];        /* model to world */
    double pos[3];       /* metres */
    float light[3];      /* mean light on it, 1 = as the texture is */
    int obj;             /* race object, -1 none */
} nr_scene_place;

/* tag kept with a projected vertex: object, view, 1 + number of the model */
#define NR_SCENE_TAG(view, obj) ((u16)((((view) & (NR_SCENE_VIEWS - 1)) << 8) | (obj)))
#define NR_SCENE_TAG_MODEL(k) ((u16)(((k) + 1) << 11))
#define NR_SCENE_TAG_NONE ((u16)0xFFFFu)

#endif
