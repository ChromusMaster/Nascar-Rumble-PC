/* Sub-pixel vertex cache ("PGXP"-style precision).
 *
 * The GTE rounds projected vertices to whole pixels; that rounding makes
 * polygons wobble and, combined with affine texture mapping, makes textures
 * swim. When enabled, every RTPS/RTPT also stores the unrounded position and
 * depth, keyed by the packed integer coordinate the game will send to the
 * GPU. The render recorder looks the coordinate up and gives the enhanced
 * renderers the precise position and the depth for perspective-correct
 * texturing. The console VRAM (what the game sees) still uses the integer
 * coordinates, so the game's behaviour is unchanged.
 *
 * The table is open-addressed: every vertex projected in a frame keeps its
 * own entry. Two vertices that round to the same pixel with different
 * depths are both kept; the recorder picks, for each polygon, the
 * candidates whose depths agree (see nr_pgxp_choose). Entries live for
 * NR_PGXP_MAX_AGE display flips. */
#ifndef NR_PGXP_H
#define NR_PGXP_H

#include "../common/common.h"
#include "scene.h"

#define NR_PGXP_SIZE 524288u /* power of two */
#define NR_PGXP_PROBE 64u
#define NR_PGXP_MAX_AGE 4u
#define NR_PGXP_CAND 4u
#define NR_PGXP_PRES (1u << 20) /* presence filter: one byte per hash */

typedef struct {
    u32 key;
    u32 gen; /* frame + 1; 0 = never used */
    float x, y, w;
} nr_pgxp_entry;

/* Precise shadow of a CPU register (src/psx/pgxp_cpu.c). */
typedef struct {
    u32 val;     /* the register value it describes */
    float x, y;  /* packed vertex halves, or x = one coordinate */
    float w;     /* depth of the vertex it comes from (0 = none) */
    u32 gen;     /* generation of that vertex (the older one of two) */
    u8 kind;
    u8 derived;  /* computed, not a copy of a projected vertex */
} nr_pgxp_reg;

/* A word being written one half at a time (SH). */
#define NR_PGXP_HALVES 4096u
typedef struct {
    u32 addr;
    float v[2], w;
    u32 gen;
    u16 raw[2];
    u8 have;
} nr_pgxp_half;

/* World vertices by their place in the world, to tell scenery (the same
 * place with every camera position) from the backdrop (moves with it). */
#define NR_PGXP_PLACES 16384u
typedef struct {
    s32 x, y, z;
    u32 epoch;  /* camera position it was last seen with; 0 = empty */
    bool fixed; /* seen with two camera positions */
} nr_pgxp_spot;

typedef struct nr_pgxp_s {
    nr_pgxp_entry e[NR_PGXP_SIZE];
    /* Low byte of the newest generation stored under each hash: a lookup
     * whose byte is not live misses without touching the table (most loads
     * the CPU tracking checks are not vertices). */
    u8 pres[NR_PGXP_PRES];
    /* Largest probe distance used by the stores of each generation: lookups
     * scan only as far as a live entry can be. */
    u8 reach[8];
    u32 now;
    /* The cache also tells 3D from 2D for widescreen: `render` is set only
     * when the precise positions are drawn (video.pgxp). */
    bool render, widescreen;
    bool split;            /* tell the lists where the HUD of a race begins (nr_rlist.split) */
    bool ws_on;            /* widescreen already set up (app) */
    bool ws_pillarbox;     /* the last choice (starts 2D: the game starts in menus) */
    bool ws_menu;          /* the last 3D was a model in a menu */
    u32 ws_plain3d;        /* 3D vblanks in a row without the menu around it */
    float ws_opaque;       /* share of the screen with opaque 2D in the last vblank with 3D */
    u64 ws_last3d;         /* vblank of the last 3D drawing */
    u64 ws_frames_3d, ws_frames_2d, ws_hud, ws_billboards;
    u64 overlay;           /* triangles drawn after the 3D whose match was a coincidence */
    nr_pgxp_reg reg[32];
    nr_pgxp_half half[NR_PGXP_HALVES];
    u64 derived; /* vertices the CPU built from projected ones */
    /* Scene effects (scene.h): `classify` is called when the game loads
     * another transform; it sets tag, mul and world for the vertices that
     * follow. Without it (the default) depths stay the hardware's. */
    bool scene;
    bool world;            /* the transform places the world around the camera */
    u16 tag;
    float mul;             /* depth in world units = projected depth * mul */
    u32 sig[9];            /* the transform and projection last classified */
    void (*classify)(struct nr_pgxp_s *c, void *user, const s16 m[3][3], const s32 tr[3], const u32 *control);
    void *classify_user;
    nr_scene_view view[NR_SCENE_VIEWS];
    u32 view_now, view_serial;
    nr_scene_model model[NR_SCENE_VIEWS][NR_SCENE_MODELS];   /* models drawn with each view */
    int nmodel[NR_SCENE_VIEWS];
    u32 cam_epoch;         /* counts camera positions; never 0 once running */
    float (*vp)[3];        /* view-space position of each entry, world units, before the
                              hardware's clamps, and what it belongs to (NR_SCENE_TAG);
                              allocated with the scene effects */
    u16 *tags;
    float cur[3];          /* the one of the vertex being stored */
    bool cur_ok;           /* false: a vertex made by the CPU, worked out from x, y, w */
    s32 cam_q[3];          /* the camera position as the game rounds it, in 16 units */
    nr_pgxp_spot spot[NR_PGXP_PLACES];
    /* vertex lookups */
    u64 hits, misses, conflicts, expired, dropped;
    /* triangles: all three vertices precise, some (estimated: the missing
     * depths taken from the known ones), none */
    u64 tri_full, tri_partial, tri_estimated, tri_none, ambiguous_resolved;
} nr_pgxp;

typedef struct {
    float x, y, w;
    u32 at;                /* entry number */
    bool old;              /* from the generation before the newest (scene effects) */
} nr_pgxp_vtx;

/* scene effects: the view-space position that goes with entry `at` */
static inline void nr_pgxp_place(nr_pgxp *c, u32 at, float x, float y, float w)
{
    if (!c->vp || !c->tags) return;
    c->tags[at] = c->tag;
    if (c->cur_ok) {
        c->vp[at][0] = c->cur[0]; c->vp[at][1] = c->cur[1]; c->vp[at][2] = c->cur[2];
    } else {
        const nr_scene_view *v = &c->view[c->view_now];
        float f0 = v->focal[0] > 0.0f ? v->focal[0] : 1.0f, f1 = v->focal[1] > 0.0f ? v->focal[1] : 1.0f;
        c->vp[at][0] = (x - v->centre[0]) * w / f0;
        c->vp[at][1] = (y - v->centre[1]) * w / f1;
        c->vp[at][2] = w;
    }
}

/* True when the world vertex v (relative to the camera) was at the same
 * place of the world with another camera position: scenery. */
static inline bool nr_pgxp_fixed(nr_pgxp *c, const s16 v[3])
{
    s32 x = v[0] + c->cam_q[0], y = v[1] + c->cam_q[1], z = v[2] + c->cam_q[2];
    u32 h = ((u32)x * 0x8DA6B343u) ^ ((u32)y * 0xD8163841u) ^ ((u32)z * 0xCB1AB31Fu), i;
    nr_pgxp_spot *put = NULL;
    h ^= h >> 15;
    for (i = 0; i < 4; i++) {
        nr_pgxp_spot *e = &c->spot[(h + i) & (NR_PGXP_PLACES - 1)];
        if (e->epoch && e->x == x && e->y == y && e->z == z) {
            if (e->epoch != c->cam_epoch) e->fixed = true;
            e->epoch = c->cam_epoch;
            return e->fixed;
        }
        if (!put || c->cam_epoch - e->epoch > c->cam_epoch - put->epoch) put = e;
    }
    put->x = x; put->y = y; put->z = z; put->fixed = false; put->epoch = c->cam_epoch;
    return false;
}

static inline u32 nr_pgxp_slot(u32 key) { return (key * 2654435761u) >> 13; }
static inline u32 nr_pgxp_pres_slot(u32 key) { return (key * 0x85EBCA6Bu) >> 12; }

static inline void nr_pgxp_tick(nr_pgxp *c) { c->now++; c->reach[(c->now + 1) & 7] = 0; }

/* How far the live entries can be from their slot. */
static inline u32 nr_pgxp_reach(const nr_pgxp *c)
{
    u32 k, r = 0;
    for (k = 0; k <= NR_PGXP_MAX_AGE; k++) if (c->reach[(c->now + 1 - k) & 7] > r) r = c->reach[(c->now + 1 - k) & 7];
    return r + 1;
}

/* At a display flip: count how the finished frame was shown. */
static inline void nr_pgxp_frame_done(nr_pgxp *c)
{
    if (c->widescreen) { if (c->ws_pillarbox) c->ws_frames_2d++; else c->ws_frames_3d++; }
}

static inline bool nr_pgxp_live(const nr_pgxp *c, const nr_pgxp_entry *e)
{
    return e->gen && c->now + 1 - e->gen <= NR_PGXP_MAX_AGE;
}

static inline bool nr_pgxp_same_depth(float a, float b)
{
    float d = a > b ? a - b : b - a, m = a > b ? a : b;
    return d <= 1.0f || d <= m * 0.02f;
}

/* A vertex stays until it is NR_PGXP_MAX_AGE flips old: the GPU often draws
 * a frame while the CPU already projects the next one, so the entries of the
 * previous frame must survive the new projections. gen: c->now + 1 for a
 * vertex projected now; one the CPU derives has the generation of the vertex
 * it comes from, so that a value copied over and over ages like the original
 * instead of staying for ever. */
static inline void nr_pgxp_store_gen(nr_pgxp *c, u32 key, float x, float y, float w, u32 gen)
{
    u32 s = nr_pgxp_slot(key), i, victim = s;
    u8 *reach = &c->reach[gen & 7], *pres = &c->pres[nr_pgxp_pres_slot(key)];
    bool seen = false;
    if (c->now + 1 - gen > NR_PGXP_MAX_AGE) return; /* its source has expired */
    if ((u8)(c->now + 1 - *pres) > (u8)(c->now + 1 - gen)) *pres = (u8)gen;
    for (i = 0; i < NR_PGXP_PROBE; i++) {
        u32 at = (s + i) & (NR_PGXP_SIZE - 1);
        nr_pgxp_entry *e = &c->e[at];
        if (!nr_pgxp_live(c, e)) {
            e->key = key; e->gen = gen; e->x = x; e->y = y; e->w = w;
            nr_pgxp_place(c, at, x, y, w);
            if (i > *reach) *reach = (u8)i;
            return;
        }
        if (e->key == key && e->gen == gen) {
            /* the same vertex again: keep it once */
            if (nr_pgxp_same_depth(e->w, w)) { e->x = x; e->y = y; e->w = w; nr_pgxp_place(c, at, x, y, w); return; }
            if (!seen) { c->conflicts++; seen = true; }
            continue;
        }
        if (e->gen < c->e[victim].gen) victim = at;
    }
    /* no free entry nearby: replace the oldest one */
    c->dropped++;
    *reach = NR_PGXP_PROBE - 1;
    c->e[victim].key = key; c->e[victim].gen = gen;
    c->e[victim].x = x; c->e[victim].y = y; c->e[victim].w = w;
    nr_pgxp_place(c, victim, x, y, w);
}

static inline void nr_pgxp_store(nr_pgxp *c, u32 key, float x, float y, float w) { nr_pgxp_store_gen(c, key, x, y, w, c->now + 1); }

/* Candidates for a key, from the most recent frame that projected it. */
static inline unsigned nr_pgxp_find(nr_pgxp *c, u32 key, nr_pgxp_vtx out[NR_PGXP_CAND])
{
    u32 s = nr_pgxp_slot(key), i, best = 0, reach, g[NR_PGXP_CAND];
    unsigned n = 0;
    bool stale = false;
    u8 p = c->pres[nr_pgxp_pres_slot(key)];
    if ((u8)(c->now + 1 - p) > NR_PGXP_MAX_AGE) {
        c->misses++;
        if (p) c->expired++;
        return 0;
    }
    reach = nr_pgxp_reach(c);
    for (i = 0; i < reach; i++) {
        const nr_pgxp_entry *e = &c->e[(s + i) & (NR_PGXP_SIZE - 1)];
        if (!e->gen || e->key != key) continue;
        if (!nr_pgxp_live(c, e)) { stale = true; continue; }
        if (c->scene) {
            /* the scene effects need the right depth even when a display flip
             * fell between the vertices of a frame: the generation before the
             * newest counts too (nr_pgxp_choose tells them apart) */
            if (e->gen > best) {
                unsigned k, m = 0;
                for (k = 0; k < n; k++) if (g[k] + 1 >= e->gen) { out[m] = out[k]; g[m++] = g[k]; }
                n = m;
                best = e->gen;
            }
            if (e->gen + 1 >= best && n < NR_PGXP_CAND) {
                out[n].x = e->x; out[n].y = e->y; out[n].w = e->w; out[n].at = (s + i) & (NR_PGXP_SIZE - 1);
                g[n++] = e->gen;
            }
            continue;
        }
        if (e->gen > best) { best = e->gen; n = 0; }
        if (e->gen == best && n < NR_PGXP_CAND) { out[n].x = e->x; out[n].y = e->y; out[n].w = e->w; out[n].at = (s + i) & (NR_PGXP_SIZE - 1); out[n].old = false; n++; }
    }
    if (c->scene && n) {
        /* the newest ones first */
        nr_pgxp_vtx t[NR_PGXP_CAND];
        unsigned k, m = 0;
        for (k = 0; k < n; k++) if (g[k] == best) { t[m] = out[k]; t[m++].old = false; }
        for (k = 0; k < n; k++) if (g[k] != best) { t[m] = out[k]; t[m++].old = true; }
        for (k = 0; k < n; k++) out[k] = t[k];
    }
    if (n) c->hits++;
    else { c->misses++; if (stale) c->expired++; }
    return n;
}

/* Candidates without counting a lookup (CPU tracking). */
static inline unsigned nr_pgxp_peek(nr_pgxp *c, u32 key, nr_pgxp_vtx out[NR_PGXP_CAND])
{
    u64 h = c->hits, m = c->misses, x = c->expired;
    unsigned n = nr_pgxp_find(c, key, out);
    c->hits = h; c->misses = m; c->expired = x;
    return n;
}

/* Kept for callers that need a single answer: the only candidate. */
static inline bool nr_pgxp_lookup(nr_pgxp *c, u32 key, float *x, float *y, float *w)
{
    nr_pgxp_vtx v[NR_PGXP_CAND];
    unsigned n = nr_pgxp_find(c, key, v);
    if (n != 1) return false;
    *x = v[0].x; *y = v[0].y; *w = v[0].w;
    return true;
}

/* Picks one candidate per vertex so that the depths of a polygon agree
 * best (smallest ratio between the largest and the smallest depth). n[i] is
 * the number of candidates of vertex i (0 = none); pick[i] receives the
 * choice. Returns false when a vertex has no candidate. */
static inline bool nr_pgxp_choose(const nr_pgxp_vtx c[3][NR_PGXP_CAND], const unsigned n[3], unsigned pick[3])
{
    unsigned a, b, d;
    float best = 0.0f;
    bool found = false;
    for (a = 0; a < n[0]; a++)
        for (b = 0; b < n[1]; b++)
            for (d = 0; d < n[2]; d++) {
                float w0 = c[0][a].w, w1 = c[1][b].w, w2 = c[2][d].w;
                float lo = w0 < w1 ? (w0 < w2 ? w0 : w2) : (w1 < w2 ? w1 : w2);
                float hi = w0 > w1 ? (w0 > w2 ? w0 : w2) : (w1 > w2 ? w1 : w2);
                float spread = lo > 0.0f ? hi / lo : 1e30f;
                /* an older vertex must fit much better than a current one */
                if (c[0][a].old) spread *= 1.6f;
                if (c[1][b].old) spread *= 1.6f;
                if (c[2][d].old) spread *= 1.6f;
                if (!found || spread < best) { best = spread; pick[0] = a; pick[1] = b; pick[2] = d; found = true; }
            }
    return found;
}

#endif
