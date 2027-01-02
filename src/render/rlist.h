/* Render command list: a side channel through which the emulated GPU reports
 * everything that changes VRAM (primitives, fills, copies, CPU uploads) and
 * the display state at each VBlank.
 *
 * The emulation never reads anything back from here. The native software
 * rasterizer in src/psx/gpu.c remains the only source of truth for the
 * console's VRAM (what the game can read), so enhanced renderers built on
 * this list (higher internal resolution, anti-aliasing, true colour, texture
 * filtering, post-processing, Direct3D backends) cannot change the game's
 * behaviour. Uploads carry a copy of the data so a list is self-contained and
 * can be replayed later (on worker threads or by a GPU). */
#ifndef NR_RLIST_H
#define NR_RLIST_H

#include "../common/common.h"
#include "scene.h"

enum { R_TRI = 1, R_LINE, R_FILL, R_UPLOAD, R_COPY };

/* primitive flags */
enum {
    RF_TEXTURED = 1u << 0,
    RF_RAW = 1u << 1,         /* texture without colour modulation */
    RF_SEMI = 1u << 2,        /* semi-transparency enabled */
    RF_GOURAUD = 1u << 3,
    RF_DITHER = 1u << 4,      /* the game asked for dithering */
    RF_SET_MASK = 1u << 5,
    RF_CHECK_MASK = 1u << 6,
    RF_SPRITE = 1u << 7,      /* rectangle: UVs map 1:1 to pixels */
    RF_PRECISE = 1u << 8,     /* vertices carry sub-pixel positions (PGXP) */
    RF_PROJECTED = 1u << 9,   /* two or more vertices came from the GTE projection (3D) */
    RF_PROJECTED_ALL = 1u << 10, /* all three did */
    RF_BILLBOARD = 1u << 11   /* rectangle placed at a projected position (widescreen) */
};

/* surfaces told apart by the mean colour of the texture */
enum { NR_SMAT_UNKNOWN = 0, NR_SMAT_HARD, NR_SMAT_SOIL, NR_SMAT_VEGETATION, NR_SMAT_WATER, NR_SMAT_COUNT };

typedef struct {
    s16 x, y;            /* native pixel coordinates (drawing offset applied) */
    s16 u, v;            /* texture coordinates (may exceed 0..255 for sprites) */
    u8 r, g, b, a;
    float fx, fy, fw;    /* precise position/w when RF_PRECISE */
} nr_rvtx;

typedef struct {
    u8 type;
    u8 tp_mode;          /* 0 = 4 bpp, 1 = 8 bpp, 2 = 15 bpp */
    u8 semi_mode;        /* 0 B/2+F/2, 1 B+F, 2 B-F, 3 B+F/4 */
    u8 pad;
    u16 flags;
    u16 tp_x, tp_y;      /* texture page origin (in 16-bit VRAM pixels) */
    u16 clut_x, clut_y;
    u32 texwin;          /* GP0(E2) raw */
    s16 clip_x1, clip_y1, clip_x2, clip_y2;   /* drawing area, inclusive */
    s16 uv_min_u, uv_min_v, uv_max_u, uv_max_v; /* texel bounds of the whole primitive */
    nr_rvtx v[3];        /* R_TRI: 3 vertices, R_LINE: 2 */
    /* R_FILL / R_UPLOAD / R_COPY */
    u16 x, y, w, h, sx, sy;
    u32 color;           /* fill colour (15-bit) */
    u32 data;            /* R_UPLOAD: index into nr_rlist.data */
    /* texture replacement (texrep.h): entry number (0 = none) and the
     * texel rectangle of the page the replacement covers */
    u16 rep;
    u8 rep_u0, rep_v0;
    u16 rep_w, rep_h;
} nr_rcmd;

/* scene effects (scene.h): what goes with a triangle, kept apart from the
 * commands so that nobody else pays for it */
typedef struct {
    u8 obj, view;        /* what it belongs to and its camera (index into
                            nr_rlist.view once the frame is sorted) */
    u8 mat;              /* surface of the texture (NR_SMAT_*) */
    u8 fixed;            /* vertices known to stay at one place of the world */
    u8 model;            /* 1 + the game model it belongs to, 0 = none */
    bool ours;           /* nr_rlist.x draws what it shows */
    s16 off_x, off_y;    /* drawing offset */
    float vp[3][3];      /* view-space position of each vertex, world units */
} nr_rscene;

/* geometry made by the scene effects from the game's own data
 * (app/scene_geom.h): drawn with a depth buffer instead of the console's
 * triangles that show the same */
typedef struct {
    float p[3], n[3], uv[2], c[3], sky;     /* view space, world units; texels; colour, 128 = 1; baked light 0..1 */
    float rise;          /* the ground: how far it is drawn above the game's flat triangle, along the normal; world units */
} nr_xvtx;
typedef struct {
    u8 view, obj, mat;
    bool semi;           /* only its semi-transparent texels, blended */
    u32 tex;             /* its texture and drawing mode: nr_rlist.xt */
    float pull;          /* times its depth: below 1 it wins over a face it lies on */
    nr_xvtx v[3];
} nr_xtri;

typedef struct {
    u32 disp_x, disp_y;  /* display start in VRAM */
    int width, height;   /* displayed size in native pixels */
    bool enabled;
    bool rgb24;
    bool interlaced480;
    bool pillarbox;      /* widescreen: a 2D-only frame (menu, movie) shown at 4:3 */
    u64 frame;           /* emulated vblank number */
} nr_rdisplay;

typedef struct nr_rlist {
    nr_rcmd *cmd;
    u32 n, cap;
    u16 *data;
    u32 ndata, data_cap;
    nr_rdisplay display;
    u16 *disp24;         /* snapshot of the native display rows for 24-bit mode */
    u32 disp24_cap;
    bool overflow;
    u32 sorted;          /* commands already sorted for PGXP/widescreen */
    /* scene effects: commands [scene_from, scene_end) draw the 3D of the
     * frame seen by `view`; what follows is the HUD. nview = 0: no 3D. */
    bool scene;          /* record `sc` too (set before the commands) */
    nr_rscene *sc;       /* one per command; NULL without scene effects */
    u32 sc_cap;
    u32 scene_from, scene_end;
    int nview;
    /* a race without scene effects, for what has to leave the HUD out: the 3D
     * goes to `area` (inclusive) and ends before command hud_from */
    bool split;
    u32 hud_from;
    s16 area[4];
    nr_scene_view view[2];
    float sky[2][4];     /* mean colour of the backdrop overhead and near the horizon, linear; [3] = how much of it was seen */
    nr_scene_model model[2][NR_SCENE_PARTS];
    int nmodel[2];
    nr_xtri *x;          /* made after the frame was recorded; per view the solid ones, then the blended ones */
    u32 nx, x_cap;
    u32 x_from[2][3];    /* view k: solid [0]..[1], blended [1]..[2] */
    const nr_rcmd *xt;   /* only the texture fields and flags are set; the maker's */
    struct nr_pool *pool; /* threads for the work on them (may be NULL) */
    bool depth;          /* x is complete: draw the 3D with a depth buffer */
    const nr_scene_mesh *track;       /* what surrounds the views, NULL = not known */
    nr_scene_place place[NR_SCENE_PARTS];
    int nplace;
} nr_rlist;

nr_rlist *nr_rlist_new(void);
void nr_rlist_free(nr_rlist *l);
void nr_rlist_clear(nr_rlist *l);
nr_rcmd *nr_rlist_push(nr_rlist *l);
/* what goes with a command of the list (NULL when it is not recorded) */
static inline nr_rscene *nr_rlist_scene(const nr_rlist *l, const nr_rcmd *c) { return l->sc ? &l->sc[c - l->cmd] : NULL; }
/* room for n triangles of our own geometry; false: no memory */
bool nr_rlist_room_x(nr_rlist *l, u32 n);
/* reserves space for count 16-bit values; returns their index */
u32 nr_rlist_alloc_data(nr_rlist *l, u32 count);

#endif
