/* The game's 3D built again (see scene_geom.h). */
#include "scene_geom.h"
#include "gamescene.h"
#include "gamestate.h"
#include "scene_track.h"
#include "../mods/models.h"
#include "../render/pgxp.h"
#include "../render/tess.h"
#include "../render/texrep.h"
#include "../render/wear.h"
#include "../common/thread.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define UPM NR_SCENE_UNITS_PER_M
#define NONE 0xFFFFFFFFu
#define NEAR_Z 70.0f              /* world units: about 10 cm */
#define MODEL_CACHE 24
#define MODEL_TRIS 1200           /* two per face, 600 faces (build_model) */
#define MAX_JOBS 8                /* threads that build triangles */
#define SKY_ASKS 800              /* baked light asked for per frame */
#define CELL 8192.0f              /* of the height grid, world units */
#define MAX_TRIS 60000u           /* per frame; the detail is lowered well before */
#define WANT_TRIS 26000u
#define NOISE_WRAP 4096.0         /* metres */

typedef struct {
    float n[3][3], en[3][2][3];   /* corner and edge normals (tess.h), world axes */
    float fn[3];                  /* of the face itself */
    float c[3], r;                /* sphere around it, world units */
    float texels;                 /* per world unit */
    u32 w[3];                     /* vertices without doubles */
    bool smooth[3];
    u8 mat;
    bool curved;                  /* any edge bends, or there is relief */
} tface;

/* a triangle of a model */
typedef struct {
    float n[3][3], en[3][2][3];
    bool smooth[3];
    u8 corner[3];
    u8 v[3];
    u16 face;
} mface;

typedef struct {
    u32 model, sig, id;
    int lod;
    u64 used, checked;            /* frames it was used in and compared with the RAM last */
    nr_game_model m;
    mface *f;
    int nf;
    nr_scene_mesh mesh;
    float (*mv)[3], (*mn)[3];
    nr_scene_face *mf;
    const nr_user_model *user;    /* a mod's model instead of it */
    bool semi;                    /* some faces are blended (the shield) */
    bool ghost;                   /* all of them, and they only add or take light (the funnel of the tornado, a shield) */
    u8 *veil;                     /* per face: nothing solid in its picture, only blended texels */
    nr_rcmd *tc;                  /* texture of each face, then of each face of a mod's model */
    float (*part)[4];             /* for the latter: where its picture is in the page */
    int ntc;
    u32 tex_at;                   /* place in nr_rlist.xt in this frame */
} gmodel;

/* what one thread fills */
typedef struct {
    nr_tess *tess;
    u32 *vid, *vstamp, stamp;     /* vertices of the track in tess, in this view */
    nr_xtri *x[2];                /* solid, blended */
    u32 n[2], cap[2];
    u32 ask[SKY_ASKS / MAX_JOBS];
    int asks;
} worker;

/* a point on the ground: a triangle of the track and the place in it */
typedef struct { u32 tri; float b[3]; } spot;

/* A piece of a mark on the ground. Tyre marks: across the track of a wheel at
 * its start and end; wear of the road: a corner of a picture in each spot. */
typedef struct {
    spot at[2][2];               /* start and end; left and right */
    float mid[3], r;             /* sphere, world units */
    float dark[2];               /* at the start and the end, 0..1 */
    u8 dirt;
} mark;
typedef struct { spot at[3]; float uv[3][2]; float mid[3], r; u8 kind; float dark; } wear;

#define MARKS 4096                /* the oldest ones make room */
#define WHEELS 4
typedef struct {
    u32 id;
    u64 frame;
    double pos[3], speed;         /* metres; metres per drawn frame */
    struct { bool on; spot at[2]; float p[3], dark; } wheel[WHEELS];
} tyre;

/* meshes are told apart by a number: never the same one twice, also not after
 * the game was started again */
static u32 g_serial;

struct nr_scene_geom {
    const u8 *ram;                /* of the console, or a copy of it (nr_scene_geom_memory) */
    const u16 *vram;
    nr_pool *pool;
    worker w[MAX_JOBS];
    int jobs;
    nr_game_track t;
    bool have, tried;
    u32 key;
    tface *tf;
    u32 *vw;                      /* vertex -> vertex without doubles */
    float (*wp)[3], (*wn)[3];     /* those: place, mean normal */
    u32 *near_first, *near_list, near_mask;     /* the same by place: hash of a PLACE cell -> vertices */
    float *relief;                /* height of the relief there, world units */
    u32 nw;
    float (*seg_c)[4];            /* sphere around each stretch */
    u8 *region_mat, *region_cut;
    u8 *region_road;              /* is_road */
    u16 *region_cars;             /* how often the computer's cars were seen driving on each picture */
    u32 cars_seen;
    u8 *region_light;             /* mean brightness */
    nr_rcmd *xt;                  /* nr_rlist.xt: 0 = colours only; 2 per texture and size (as it is, blended); then the models */
    u32 nxt, xt_cap;
    u8 *xt_used;
    u8 *tables;                   /* the texture records they were made from */
    u8 (*sky)[3];                 /* baked light at each corner, 0 = not known yet */
    u8 (*shade)[3];               /* the light it is drawn with, on its way there; 0 = never drawn */
    u8 *level[2];                 /* per player: size of the texture each triangle was drawn with last, 1 + level */
    float (*light)(void *user, const double world[3], const float normal[3]);
    void *light_user;
    u8 *ours;                     /* one bit per texture page and palette of the track */
    /* heights: triangles over each cell */
    float gx, gz;
    int gw, gh;
    u32 *cell_first, *cell_tri;
    nr_scene_mesh mesh;
    float (*mv)[3], (*mn)[3];
    nr_scene_face *mf;
    u8 seen[2][2][NR_GD_VIS_STEP]; /* stretches the game drew, last two frames per player */
    int seen_at[2];
    gmodel cache[MODEL_CACHE];
    u64 count;
    float coarse;                 /* times the tolerance, to keep the number of triangles */
    u8 col[256][3];
    u16 draw_flags;               /* the game's drawing mode for its triangles */
    u32 texwin;
    double time;
    /* the most detailed model seen on each car; where it was and how far its wheels turned since */
    struct { u32 at, model; int lod, nf; double pos[3]; float roll; } best[16];
    bool of_near[2][NR_SCENE_PARTS];                  /* models around the camera, and which of their triangles the console drew */
    u8 shown[2][NR_SCENE_PARTS][MODEL_TRIS];
    struct { u32 at; u64 frame; float a, bx, bz; } ride[32];   /* how each model was moved to the drawn ground */
    mark *marks;
    u32 nmarks, next_mark;
    tyre tyres[NR_SCENE_OBJS];
    wear *wears;                  /* of the whole track, made with the first need */
    u32 nwears;
    bool wears_made;
    u16 wear_pic[NR_WEAR_COUNT];
    u32 decal_tex;                /* nr_rlist.xt: colours that darken; then the pictures */
    u64 ns, tris;
};

static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void sub3(const float *a, const float *b, float *o) { o[0] = a[0] - b[0]; o[1] = a[1] - b[1]; o[2] = a[2] - b[2]; }
static void cross3(const float *a, const float *b, float *o)
{
    float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
    o[0] = x; o[1] = y; o[2] = z;
}
static bool norm3(float *v)
{
    float l = sqrtf(dot3(v, v));
    if (l < 1e-9f) return false;
    v[0] /= l; v[1] /= l; v[2] /= l;
    return true;
}
static void turn(const float *r, const float *v, float *o)
{
    float a = dot3(r, v), b = dot3(r + 3, v), c = dot3(r + 6, v);
    o[0] = a; o[1] = b; o[2] = c;
}
static void turn_back(const float *r, const float *v, float *o)
{
    float a = r[0] * v[0] + r[3] * v[1] + r[6] * v[2], b = r[1] * v[0] + r[4] * v[1] + r[7] * v[2], c = r[2] * v[0] + r[5] * v[1] + r[8] * v[2];
    o[0] = a; o[1] = b; o[2] = c;
}
static float det(const float *r)
{
    return r[0] * (r[4] * r[8] - r[5] * r[7]) - r[1] * (r[3] * r[8] - r[5] * r[6]) + r[2] * (r[3] * r[7] - r[4] * r[6]);
}

static float noise01(u32 h) { h ^= h >> 13; h *= 0x5BD1E995u; h ^= h >> 15; return (float)(h & 0xFFFFu) / 65535.0f; }

/* ------------------------------------------------------------- setup */

nr_scene_geom *nr_scene_geom_new(psx *p)
{
    nr_scene_geom *g = (nr_scene_geom *)calloc(1, sizeof(*g));
    if (!g) return NULL;
    g->ram = p->ram; g->vram = p->gpu.vram;
    g->coarse = 1.0f;
    {
        int n = nr_cpu_count() - 1, i;
        n = n < 1 ? 1 : n > MAX_JOBS ? MAX_JOBS : n;
        for (i = 0; i < n; i++) {
            g->w[i].tess = nr_tess_new();
            if (!g->w[i].tess) break;
        }
        g->jobs = i;
        if (!i) { free(g); return NULL; }
        g->pool = nr_pool_new(i);
    }
    return g;
}

void nr_scene_geom_memory(nr_scene_geom *g, const u8 *ram, const u16 *vram) { g->ram = ram; g->vram = vram; }

void nr_scene_geom_light(nr_scene_geom *g, float (*fn)(void *user, const double world[3], const float normal[3]), void *user)
{
    g->light = fn;
    g->light_user = user;
}

static void drop_model(gmodel *m)
{
    nr_game_model_free(&m->m);
    free(m->f); free(m->mv); free(m->mn); free(m->mf); free(m->tc); free(m->part); free(m->veil);
    memset(m, 0, sizeof(*m));
}

static void drop_track(nr_scene_geom *g)
{
    int i;
    nr_game_track_free(&g->t);
    free(g->tf); free(g->vw); free(g->wp); free(g->wn); free(g->relief); free(g->seg_c); free(g->region_mat); free(g->region_cut); free(g->region_cars); free(g->region_light);
    free(g->xt); free(g->xt_used); free(g->tables); free(g->sky); free(g->ours);
    free(g->near_first); free(g->near_list); g->near_first = g->near_list = NULL;
    free(g->shade); free(g->level[0]); free(g->level[1]); free(g->region_road);
    g->shade = NULL; g->level[0] = g->level[1] = NULL; g->region_road = NULL;
    for (i = 0; i < MAX_JOBS; i++) { free(g->w[i].vid); free(g->w[i].vstamp); g->w[i].vid = g->w[i].vstamp = NULL; } free(g->cell_first); free(g->cell_tri); free(g->mv); free(g->mn); free(g->mf);
    g->tf = NULL; g->vw = NULL; g->wp = g->wn = NULL; g->relief = NULL; g->seg_c = NULL; g->region_mat = g->region_cut = g->region_light = NULL; g->region_cars = NULL; g->cars_seen = 0;
    g->xt = NULL; g->xt_used = g->tables = NULL; g->nxt = g->xt_cap = 0; g->sky = NULL; g->ours = NULL; g->cell_first = g->cell_tri = NULL; g->mv = g->mn = NULL; g->mf = NULL;
    memset(&g->mesh, 0, sizeof(g->mesh));
    memset(g->seen, 0, sizeof(g->seen));
    free(g->marks); free(g->wears);
    g->marks = NULL; g->wears = NULL; g->nmarks = g->next_mark = g->nwears = 0; g->wears_made = false;
    memset(g->tyres, 0, sizeof(g->tyres));
    g->have = false;
}

void nr_scene_geom_free(nr_scene_geom *g)
{
    int i;
    if (!g) return;
    if (g->count) NR_INFO("render", "scene geometry: %llu frames, %.2f ms and %.0f triangles per frame", (unsigned long long)g->count,
                          (double)g->ns / 1e6 / (double)g->count, (double)g->tris / (double)g->count);
    drop_track(g);
    for (i = 0; i < MODEL_CACHE; i++) drop_model(&g->cache[i]);
    for (i = 0; i < MAX_JOBS; i++) { nr_tess_free(g->w[i].tess); free(g->w[i].x[0]); free(g->w[i].x[1]); }
    nr_pool_free(g->pool);
    free(g);
}

/* the texture fields of a drawing command */
static void texture_cmd(const nr_game_tex *t, bool quad, nr_rcmd *c)
{
    int k, n = quad ? 4 : 3;
    memset(c, 0, sizeof(*c));
    c->type = R_TRI;
    c->flags = RF_TEXTURED | RF_GOURAUD | RF_PRECISE | RF_PROJECTED | RF_PROJECTED_ALL;
    c->tp_mode = t->mode; c->semi_mode = t->semi_mode;
    c->tp_x = t->tp_x; c->tp_y = t->tp_y; c->clut_x = t->clut_x; c->clut_y = t->clut_y;
    c->uv_min_u = c->uv_max_u = t->u[0]; c->uv_min_v = c->uv_max_v = t->v[0];
    for (k = 1; k < n; k++) {
        if (t->u[k] < c->uv_min_u) c->uv_min_u = t->u[k];
        if (t->u[k] > c->uv_max_u) c->uv_max_u = t->u[k];
        if (t->v[k] < c->uv_min_v) c->uv_min_v = t->v[k];
        if (t->v[k] > c->uv_max_v) c->uv_max_v = t->v[k];
    }
}

static u16 texel(const u16 *vram, const nr_rcmd *c, int u, int v)
{
    u32 y = (c->tp_y + ((u32)v & 255u)) & 511u, cy = c->clut_y & 511u, x;
    if (c->tp_mode == 0) {
        x = vram[y * 1024u + ((c->tp_x + (((u32)u & 255u) >> 2)) & 1023u)] >> ((u & 3) * 4);
        return vram[cy * 1024u + ((c->clut_x + (x & 15u)) & 1023u)];
    }
    if (c->tp_mode == 1) {
        x = vram[y * 1024u + ((c->tp_x + (((u32)u & 255u) >> 1)) & 1023u)] >> ((u & 1) * 8);
        return vram[cy * 1024u + ((c->clut_x + (x & 255u)) & 1023u)];
    }
    return vram[y * 1024u + ((c->tp_x + ((u32)u & 255u)) & 1023u)];
}

static bool has_holes(const u16 *vram, const nr_rcmd *c)
{
    int u, v, n = 0, du = (c->uv_max_u - c->uv_min_u) / 16 + 1, dv = (c->uv_max_v - c->uv_min_v) / 16 + 1;
    for (v = c->uv_min_v; v <= c->uv_max_v; v += dv)
        for (u = c->uv_min_u; u <= c->uv_max_u; u += du) if (!texel(vram, c, u, v)) n++;
    return n > 2;
}

/* does the picture have a texel that is not blended when its face is? */
static bool has_solid(const u16 *vram, const nr_rcmd *c)
{
    int u, v, du = (c->uv_max_u - c->uv_min_u) / 24 + 1, dv = (c->uv_max_v - c->uv_min_v) / 24 + 1;
    for (v = c->uv_min_v; v <= c->uv_max_v; v += dv)
        for (u = c->uv_min_u; u <= c->uv_max_u; u += du) { u16 p = texel(vram, c, u, v); if (p && !(p & 0x8000u)) return true; }
    return false;
}

static u8 brightness(const u16 *vram, const nr_rcmd *c)
{
    int u, v, n = 0, s = 0, du = (c->uv_max_u - c->uv_min_u) / 8 + 1, dv = (c->uv_max_v - c->uv_min_v) / 8 + 1;
    for (v = c->uv_min_v; v <= c->uv_max_v; v += dv)
        for (u = c->uv_min_u; u <= c->uv_max_u; u += du) {
            u16 p = texel(vram, c, u, v);
            if (p) { s += (p & 31) * 2 + (p >> 5 & 31) * 5 + (p >> 10 & 31); n++; }
        }
    return (u8)(n ? s / n : 128);
}

static u32 page_bit(const nr_rcmd *c) { return ((u32)(c->tp_x >> 6) | (u32)(c->tp_y >> 8) << 4 | (u32)(c->tp_mode & 1) << 5 | (u32)(c->clut_x >> 4) << 6 | (u32)c->clut_y << 12) & 0x1FFFFFu; }

/* ------------------------------------------------------------- track */

typedef struct { u32 a, b, t[2]; u8 e[2], n; } eslot;   /* an edge and the triangles on it */

static eslot *edge_find(eslot *tab, u32 mask, u32 a, u32 b, bool make)
{
    u32 lo = a < b ? a : b, hi = a < b ? b : a, h = lo * 0x9E3779B1u ^ hi * 0x85EBCA77u;
    h ^= h >> 15;
    for (;; h++) {
        eslot *s = &tab[h & mask];
        if (!s->n) { if (!make) return NULL; s->a = lo; s->b = hi; return s; }
        if (s->a == lo && s->b == hi) return s;
    }
}

/* normals of an edge from both sides; false when it stays straight */
static bool edge_normals(const float na[2][3], const float nb[2][3], const float *pa, const float *pb, float crease, float limit, float out[2][3])
{
    float d[3], x, y, m = 0;
    int k, j;
    for (k = 0; k < 2; k++) {
        if (dot3(na[k], nb[k]) < crease) return false;
        for (j = 0; j < 3; j++) out[k][j] = na[k][j] + nb[k][j];
        if (!norm3(out[k])) return false;
    }
    /* how far the curve would leave the edge; held back to `limit` */
    sub3(pb, pa, d);
    x = dot3(d, out[0]); y = -dot3(d, out[1]);
    for (j = 0; j < 3; j++) { float q = 0.125f * (x * out[0][j] + y * out[1][j]); m += q * q; }
    m = sqrtf(m);
    if (m > limit) { float q = sqrtf(limit / m); for (k = 0; k < 2; k++) for (j = 0; j < 3; j++) out[k][j] *= q; }
    return true;
}

static bool weld(nr_scene_geom *g)
{
    u32 cap = 1, i, *slot;
    while (cap < g->t.nv * 2 + 16) cap *= 2;
    slot = (u32 *)malloc(cap * sizeof(u32));
    if (!slot) return false;
    memset(slot, 0xFF, cap * sizeof(u32));
    g->nw = 0;
    for (i = 0; i < g->t.nv; i++) {
        const float *p = g->t.v[i];
        u32 h = (u32)(s32)p[0] * 0x8DA6B343u ^ (u32)(s32)p[1] * 0xD8163841u ^ (u32)(s32)p[2] * 0xCB1AB31Fu;
        h ^= h >> 15;
        for (;; h++) {
            u32 *s = &slot[h & (cap - 1)];
            if (*s == NONE) { memcpy(g->wp[g->nw], p, 12); *s = g->nw; g->vw[i] = g->nw++; break; }
            if (memcmp(g->wp[*s], p, 12) == 0) { g->vw[i] = *s; break; }
        }
    }
    free(slot);
    return true;
}

static bool build_grid(nr_scene_geom *g)
{
    float x1 = -1e30f, z1 = -1e30f;
    u32 i, n = 0;
    int pass, x, z;
    g->gx = g->gz = 1e30f;
    for (i = 0; i < g->nw; i++) {
        if (g->wp[i][0] < g->gx) g->gx = g->wp[i][0];
        if (g->wp[i][2] < g->gz) g->gz = g->wp[i][2];
        if (g->wp[i][0] > x1) x1 = g->wp[i][0];
        if (g->wp[i][2] > z1) z1 = g->wp[i][2];
    }
    g->gw = (int)((x1 - g->gx) / CELL) + 1; g->gh = (int)((z1 - g->gz) / CELL) + 1;
    if (g->gw <= 0 || g->gh <= 0 || g->gw > 2048 || g->gh > 2048) return false;
    g->cell_first = (u32 *)calloc((size_t)g->gw * (size_t)g->gh + 1, sizeof(u32));
    if (!g->cell_first) return false;
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < g->t.ntri; i++) {
            const tface *f = &g->tf[i];
            float a[2] = { 1e30f, 1e30f }, b[2] = { -1e30f, -1e30f };
            int k;
            if (f->fn[1] < 0.35f || (g->t.tri[i].flags & (NR_GT_SEMI | NR_GT_OVER))) continue;
            for (k = 0; k < 3; k++) {
                const float *p = g->wp[f->w[k]];
                if (p[0] < a[0]) a[0] = p[0];
                if (p[2] < a[1]) a[1] = p[2];
                if (p[0] > b[0]) b[0] = p[0];
                if (p[2] > b[1]) b[1] = p[2];
            }
            for (z = (int)((a[1] - g->gz) / CELL); z <= (int)((b[1] - g->gz) / CELL); z++)
                for (x = (int)((a[0] - g->gx) / CELL); x <= (int)((b[0] - g->gx) / CELL); x++) {
                    u32 *c = &g->cell_first[z * g->gw + x];
                    if (pass) g->cell_tri[--*c] = i; else ++*c;
                }
        }
        if (!pass) {
            size_t k, cells = (size_t)g->gw * (size_t)g->gh;
            for (k = 0; k < cells; k++) { n += g->cell_first[k]; g->cell_first[k] = n; }
            g->cell_first[cells] = n;
            g->cell_tri = (u32 *)malloc(sizeof(u32) * (n + 1));
            if (!g->cell_tri) return false;
        }
    }
    return true;
}

#define PLACE 512.0f              /* world units */
static u32 place_hash(s32 x, s32 y, s32 z) { u32 h = (u32)x * 0x8DA6B343u ^ (u32)y * 0xD8163841u ^ (u32)z * 0xCB1AB31Fu; return h ^ h >> 15; }
static u32 place_of(const float *p) { return place_hash((s32)floorf(p[0] / PLACE), (s32)floorf(p[1] / PLACE), (s32)floorf(p[2] / PLACE)); }

static bool build_places(nr_scene_geom *g)
{
    u32 cap = 1024, i, n = 0;
    while (cap < g->nw) cap *= 2;
    g->near_mask = cap - 1;
    g->near_first = (u32 *)calloc(cap + 1, sizeof(u32));
    g->near_list = (u32 *)malloc(sizeof(u32) * (g->nw + 1));
    if (!g->near_first || !g->near_list) return false;
    for (i = 0; i < g->nw; i++) g->near_first[place_of(g->wp[i]) & g->near_mask]++;
    for (i = 0; i <= cap; i++) { n += i < cap ? g->near_first[i] : 0; g->near_first[i] = n; }
    for (i = 0; i < g->nw; i++) g->near_list[--g->near_first[place_of(g->wp[i]) & g->near_mask]] = i;
    return true;
}

/* is there a vertex of the track at p, give or take tol? */
static bool track_vertex_at(const nr_scene_geom *g, const float *p, float tol)
{
    s32 lo[3], hi[3], x, y, z;
    int k;
    for (k = 0; k < 3; k++) { lo[k] = (s32)floorf((p[k] - tol) / PLACE); hi[k] = (s32)floorf((p[k] + tol) / PLACE); }
    for (z = lo[2]; z <= hi[2]; z++) for (y = lo[1]; y <= hi[1]; y++) for (x = lo[0]; x <= hi[0]; x++) {
        const u32 h = place_hash(x, y, z) & g->near_mask;
        u32 i;
        for (i = g->near_first[h]; i < g->near_first[h + 1]; i++) {
            const float *q = g->wp[g->near_list[i]];
            if (fabsf(q[0] - p[0]) <= tol && fabsf(q[1] - p[1]) <= tol && fabsf(q[2] - p[2]) <= tol) return true;
        }
    }
    return false;
}

/* the ground below a place: the triangle and the point in it */
static u32 ground_at(const nr_scene_geom *g, float x, float y, float z, float bary[3])
{
    int cx = (int)floorf((x - g->gx) / CELL), cz = (int)floorf((z - g->gz) / CELL);
    float best = 2700.0f;
    u32 i, hit = NONE;
    if (cx < 0 || cz < 0 || cx >= g->gw || cz >= g->gh) return NONE;
    for (i = g->cell_first[cz * g->gw + cx]; i < g->cell_first[cz * g->gw + cx + 1]; i++) {
        const tface *f = &g->tf[g->cell_tri[i]];
        const float *a = g->wp[f->w[0]], *b = g->wp[f->w[1]], *c = g->wp[f->w[2]];
        float d = (b[0] - a[0]) * (c[2] - a[2]) - (c[0] - a[0]) * (b[2] - a[2]), u, v, h;
        if (fabsf(d) < 1.0f) continue;
        u = ((x - a[0]) * (c[2] - a[2]) - (c[0] - a[0]) * (z - a[2])) / d;
        v = ((b[0] - a[0]) * (z - a[2]) - (x - a[0]) * (b[2] - a[2])) / d;
        if (u < -0.001f || v < -0.001f || u + v > 1.002f) continue;
        h = fabsf(a[1] + (b[1] - a[1]) * u + (c[1] - a[1]) * v - y);
        if (h < best) { best = h; hit = g->cell_tri[i]; bary[0] = 1.0f - u - v; bary[1] = u; bary[2] = v; }
    }
    return hit;
}

/* Everything about the track that does not change during the race. */
static bool build_track(nr_scene_geom *g)
{
    const u8 *ram = g->ram;
    const u16 *vram = g->vram;
    nr_game_track *t = &g->t;
    u32 i, j, cap = 1, *first = NULL, *list = NULL, bent = 0;
    eslot *et = NULL;
    bool ok = false;
    int k, m;
    if (!nr_game_track_read(ram, t)) return false;
    while (cap < t->ntri * 4 + 16) cap *= 2;
    g->tf = (tface *)calloc(t->ntri, sizeof(*g->tf));
    g->vw = (u32 *)malloc(sizeof(u32) * t->nv);
    g->wp = (float (*)[3])malloc(sizeof(float[3]) * t->nv);
    g->wn = (float (*)[3])calloc(t->nv, sizeof(float[3]));
    g->relief = (float *)malloc(sizeof(float) * t->nv);
    g->seg_c = (float (*)[4])malloc(sizeof(float[4]) * t->nseg);
    g->region_mat = (u8 *)calloc(t->nregions, 1);
    g->region_cut = (u8 *)calloc(t->nregions, 1);
    g->region_cars = (u16 *)calloc(t->nregions, sizeof(u16));
    g->region_light = (u8 *)calloc(t->nregions, 1);
    g->xt_cap = 1 + t->nregions * NR_GD_LEVELS * 2 + 1 + NR_WEAR_COUNT;
    g->xt = (nr_rcmd *)calloc(g->xt_cap, sizeof(nr_rcmd));
    g->xt_used = (u8 *)calloc(g->xt_cap, 1);
    g->tables = (u8 *)calloc(t->nregions * NR_GD_LEVELS, 12);
    g->sky = (u8 (*)[3])calloc(t->ntri, 3);
    g->shade = (u8 (*)[3])calloc(t->ntri, 3);
    g->level[0] = (u8 *)calloc(t->ntri, 1);
    g->level[1] = (u8 *)calloc(t->ntri, 1);
    g->region_road = (u8 *)calloc(t->nregions, 1);
    for (k = 0; k < g->jobs; k++) {
        g->w[k].vid = (u32 *)malloc(sizeof(u32) * t->nv);
        g->w[k].vstamp = (u32 *)calloc(t->nv, sizeof(u32));
        g->w[k].stamp = 0;
        if (!g->w[k].vid || !g->w[k].vstamp) goto done;
    }
    g->ours = (u8 *)calloc(0x200000u / 8, 1);
    g->mv = (float (*)[3])malloc(sizeof(float[3]) * t->nv);
    g->mn = (float (*)[3])malloc(sizeof(float[3]) * t->nv);
    g->mf = (nr_scene_face *)calloc(t->ntri, sizeof(*g->mf));
    et = (eslot *)calloc(cap, sizeof(*et));
    first = (u32 *)calloc(t->nv + 1, sizeof(u32));
    list = (u32 *)malloc(sizeof(u32) * t->ntri * 3);
    if (!g->tf || !g->vw || !g->wp || !g->wn || !g->relief || !g->seg_c || !g->region_mat || !g->region_cut || !g->region_cars || !g->region_light || !g->xt || !g->xt_used || !g->tables || !g->sky || !g->shade || !g->level[0] || !g->level[1] || !g->region_road ||
        !g->ours || !g->mv || !g->mn || !g->mf || !et || !first || !list || !weld(g)) goto done;
    for (i = 0; i < t->nregions; i++)
        for (m = 0; m < NR_GD_LEVELS; m++) {
            nr_game_tex x;
            nr_rcmd c;
            if (!nr_game_track_tex(ram, t, m, i, &x)) goto done;
            texture_cmd(&x, true, &c);
            g->ours[page_bit(&c) >> 3] |= (u8)(1u << (page_bit(&c) & 7));
            if (m == 0) { g->region_mat[i] = nr_scene_surface(vram, &c); g->region_cut[i] = has_holes(vram, &c); g->region_light[i] = brightness(vram, &c); }
        }
    /* faces: normal, sphere, surface; the triangles around each vertex */
    for (i = 0; i < t->ntri; i++) {
        tface *f = &g->tf[i];
        const nr_game_tri *q = &t->tri[i];
        const float *p[3];
        float a[3], b[3], area, uv = 0;
        nr_game_tex x;
        for (k = 0; k < 3; k++) { f->w[k] = g->vw[q->v[k]]; p[k] = g->wp[f->w[k]]; first[f->w[k]]++; }
        sub3(p[1], p[0], a); sub3(p[2], p[0], b);
        cross3(a, b, f->fn);
        area = sqrtf(dot3(f->fn, f->fn));
        if (!norm3(f->fn)) f->fn[1] = 1.0f;
        for (k = 0; k < 3; k++) f->c[k] = (p[0][k] + p[1][k] + p[2][k]) / 3.0f;
        for (k = 0; k < 3; k++) { sub3(p[k], f->c, a); f->r = fmaxf(f->r, sqrtf(dot3(a, a))); }
        if (nr_game_track_tex(ram, t, 0, q->region, &x)) {
            float u1 = (float)x.u[q->corner[1]] - (float)x.u[q->corner[0]], v1 = (float)x.v[q->corner[1]] - (float)x.v[q->corner[0]];
            float u2 = (float)x.u[q->corner[2]] - (float)x.u[q->corner[0]], v2 = (float)x.v[q->corner[2]] - (float)x.v[q->corner[0]];
            uv = fabsf(u1 * v2 - u2 * v1);
        }
        f->texels = area > 1.0f ? sqrtf(uv / area) : 0.0f;
        f->mat = g->region_mat[q->region];
        /* earth-coloured faces steeper than 45 degrees are rock */
        if (f->mat == NR_SMAT_SOIL && fabsf(f->fn[1]) < 0.7071f) f->mat = NR_SMAT_HARD;
        if (!(q->flags & (NR_GT_SEMI | NR_GT_OVER)))
            for (k = 0; k < 3; k++) {
                eslot *e = edge_find(et, cap - 1, f->w[k], f->w[(k + 1) % 3], true);
                if (e->n < 2) { e->t[e->n] = i; e->e[e->n] = (u8)k; }
                if (e->n < 3) e->n++;
            }
    }
    for (i = 0, j = 0; i <= g->nw; i++) { u32 c = i < g->nw ? first[i] : 0; j += c; first[i] = j; }
    for (i = 0; i < t->ntri; i++) for (k = 0; k < 3; k++) list[--first[g->tf[i].w[k]]] = i;
    /* corner normals: the faces around the vertex that are not across a crease */
    for (i = 0; i < t->ntri; i++) {
        tface *f = &g->tf[i];
        for (k = 0; k < 3; k++) {
            float n[3] = { 0, 0, 0 };
            for (j = first[f->w[k]]; j < first[f->w[k] + 1]; j++) {
                const tface *o = &g->tf[list[j]];
                if (dot3(o->fn, f->fn) < 0.72f || (t->tri[list[j]].flags & (NR_GT_SEMI | NR_GT_OVER))) continue;
                for (m = 0; m < 3; m++) n[m] += o->fn[m] * fminf(o->r, 4000.0f);
            }
            if (!norm3(n)) memcpy(n, f->fn, 12);
            memcpy(f->n[k], n, 12);
        }
        for (k = 0; k < 3; k++) for (m = 0; m < 3; m++) g->wn[f->w[k]][m] += f->fn[m] * fminf(f->r, 4000.0f);
    }
    for (i = 0; i < g->nw; i++) if (!norm3(g->wn[i])) g->wn[i][1] = 1.0f;
    /* edges */
    for (i = 0; i < t->ntri; i++) {
        tface *f = &g->tf[i];
        if (t->tri[i].flags & (NR_GT_SEMI | NR_GT_OVER)) continue;
        for (k = 0; k < 3; k++) {
            const eslot *e = edge_find(et, cap - 1, f->w[k], f->w[(k + 1) % 3], false);
            const tface *o;
            float a[2][3], b[2][3];
            int oe, rev;
            if (!e || e->n != 2) continue;
            o = &g->tf[e->t[0] == i ? e->t[1] : e->t[0]];
            oe = e->t[0] == i ? e->e[1] : e->e[0];
            if (dot3(o->fn, f->fn) < 0.72f) continue;
            rev = o->w[oe] == f->w[k] ? 0 : 1;
            memcpy(a[0], f->n[k], 12); memcpy(a[1], f->n[(k + 1) % 3], 12);
            memcpy(b[rev], o->n[oe], 12); memcpy(b[1 - rev], o->n[(oe + 1) % 3], 12);
            /* where cars drive the curve stays within a few centimetres of the
             * game's ground */
            f->smooth[k] = edge_normals((const float (*)[3])a, (const float (*)[3])b, g->wp[f->w[k]], g->wp[f->w[(k + 1) % 3]], 0.6f,
                                        (t->tri[i].surface != 0xFF && f->fn[1] > 0.75f && o->fn[1] > 0.75f ? 0.05f : 0.22f) * UPM, f->en[k]);
            if (f->smooth[k]) bent++;
        }
    }
    /* Relief: on vertices whose faces are all rock, soil or growth. Flat
     * upright walls (buildings, barriers) and the road stay as they are, and
     * so does the rim of the mesh, which other parts may touch. */
    for (i = 0; i < g->nw; i++) g->relief[i] = 0.11f * UPM;
    for (i = 0; i < t->ntri; i++) {
        const tface *f = &g->tf[i];
        const nr_game_tri *q = &t->tri[i];
        float amp = 0.0f, up = fabsf(f->fn[1]);
        if (!(q->flags & (NR_GT_SEMI | NR_GT_OVER)) && !g->region_cut[q->region]) {
            bool soft = f->smooth[0] || f->smooth[1] || f->smooth[2];
            float turned = fminf(dot3(f->n[0], f->n[1]), fminf(dot3(f->n[1], f->n[2]), dot3(f->n[0], f->n[2])));
            if (up > 0.8f) amp = q->surface == NR_GT_DIRT ? 0.02f : f->mat == NR_SMAT_SOIL || f->mat == NR_SMAT_VEGETATION ? 0.045f : 0.0f;
            else if (soft && turned < 0.992f && up > 0.06f && f->mat != NR_SMAT_WATER) amp = 0.11f;
        }
        for (k = 0; k < 3; k++) {
            const eslot *e = edge_find(et, cap - 1, f->w[k], f->w[(k + 1) % 3], false);
            if (g->relief[f->w[k]] > amp * UPM) g->relief[f->w[k]] = amp * UPM;
            if (!e || e->n != 2) g->relief[f->w[k]] = g->relief[f->w[(k + 1) % 3]] = 0.0f;
        }
    }
    for (i = 0; i < t->ntri; i++) {
        tface *f = &g->tf[i];
        f->curved = f->smooth[0] || f->smooth[1] || f->smooth[2] || g->relief[f->w[0]] > 0.0f || g->relief[f->w[1]] > 0.0f || g->relief[f->w[2]] > 0.0f;
    }
    /* spheres of the stretches */
    for (i = 0; i < t->nseg; i++) {
        float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f }, d[3];
        for (j = t->seg[i]; j < t->seg[i + 1]; j++) for (k = 0; k < 3; k++) for (m = 0; m < 3; m++) {
            float v = g->wp[g->tf[j].w[k]][m];
            if (v < lo[m]) lo[m] = v;
            if (v > hi[m]) hi[m] = v;
        }
        if (t->seg[i] == t->seg[i + 1]) { lo[0] = lo[1] = lo[2] = hi[0] = hi[1] = hi[2] = 0; }
        for (m = 0; m < 3; m++) { g->seg_c[i][m] = (lo[m] + hi[m]) * 0.5f; d[m] = (hi[m] - lo[m]) * 0.5f; }
        g->seg_c[i][3] = sqrtf(dot3(d, d));
    }
    if (!build_grid(g) || !build_places(g)) goto done;
    /* the same as one plain mesh in metres */
    for (i = 0; i < t->nv; i++) for (k = 0; k < 3; k++) { g->mv[i][k] = t->v[i][k] / UPM; g->mn[i][k] = g->wn[g->vw[i]][k]; }
    for (i = 0; i < t->ntri; i++) {
        const nr_game_tri *q = &t->tri[i];
        nr_scene_face *f = &g->mf[i];
        nr_game_tex x;
        nr_rcmd c;
        if (!nr_game_track_tex(ram, t, 0, q->region, &x)) goto done;
        texture_cmd(&x, true, &c);
        f->mode = c.tp_mode; f->tp_x = c.tp_x; f->tp_y = c.tp_y; f->clut_x = c.clut_x; f->clut_y = c.clut_y;
        f->rect[0] = (u8)c.uv_min_u; f->rect[1] = (u8)c.uv_min_v; f->rect[2] = (u8)c.uv_max_u; f->rect[3] = (u8)c.uv_max_v;
        f->mat = g->tf[i].mat;
        f->flags = (u8)(((q->flags & NR_GT_SEMI) ? NR_SFACE_SEMI : 0) | (g->region_cut[q->region] ? NR_SFACE_CUTOUT : 0));
        for (k = 0; k < 3; k++) {
            f->v[k] = q->v[k];
            f->uv[k][0] = x.u[q->corner[k]]; f->uv[k][1] = x.v[q->corner[k]];
            nr_game_track_colour(ram, t, q->col[k], f->rgb[k]);
        }
    }
    g->mesh.v = (const float (*)[3])g->mv; g->mesh.n = (const float (*)[3])g->mn; g->mesh.f = g->mf;
    g->mesh.nv = t->nv; g->mesh.nf = t->ntri; g->mesh.serial = ++g_serial;
    NR_INFO("render", "track geometry read from the game: %u stretches, %u vertices, %u triangles, %u textures, %u curved edges",
            t->nseg, t->nv, t->ntri, t->nregions, bent);
    ok = true;
done:
    free(et); free(first); free(list);
    if (!ok) drop_track(g);
    return ok;
}

/* ------------------------------------------------------------- models */

/* a mod's model as shadows, surroundings and rays see it: with the game's
 * pictures, or one colour for each picture of its own */
static bool user_mesh(gmodel *o)
{
    const nr_user_model *u = o->user;
    float (*v)[3] = (float (*)[3])malloc(sizeof(float[3]) * u->nv), (*n)[3] = (float (*)[3])calloc(u->nv, sizeof(float[3]));
    nr_scene_face *f = (nr_scene_face *)calloc(u->nf, sizeof(*f));
    u8 mean[3] = { 255, 255, 255 };
    u16 of = 0;
    u32 i;
    int k, j;
    if (!v || !n || !f) { free(v); free(n); free(f); return false; }
    free(o->mv); free(o->mn); free(o->mf);
    o->mv = v; o->mn = n; o->mf = f;
    o->mesh.radius = 0.0f;
    for (i = 0; i < u->nv; i++) { for (k = 0; k < 3; k++) v[i][k] = u->v[i][k] / UPM; o->mesh.radius = fmaxf(o->mesh.radius, sqrtf(dot3(v[i], v[i]))); }
    for (i = 0; i < u->nf; i++) {
        const nr_rcmd *c = &o->tc[(u32)o->m.nf + i];
        const nr_user_face *q = &u->f[i];
        nr_texrep_image im;
        if (q->rep && q->rep != of && nr_texrep_image_get(q->rep, &im)) {
            unsigned long long s[3] = { 0, 0, 0 };
            int p, all = im.w * im.h;
            for (p = 0; p < all; p++) for (k = 0; k < 3; k++) s[k] += im.rgba[p] >> (8 * k) & 255u;
            for (k = 0; k < 3; k++) mean[k] = (u8)(s[k] / (unsigned long long)(all ? all : 1));
            of = q->rep;
        }
        for (k = 0; k < 3; k++) {
            f[i].v[k] = q->v[k];
            for (j = 0; j < 2; j++) f[i].uv[k][j] = fmaxf(0.0f, o->part[i][j] + q->uv[k][j] * o->part[i][2 + j]);
            /* a face without a picture shows its colour as it is */
            for (j = 0; j < 3; j++) { f[i].rgb[k][j] = q->slot >= 0 ? 128 : q->rep ? (u8)(mean[j] / 2) : 128; n[q->v[k]][j] += q->n[k][j]; }
        }
        f[i].mode = c->tp_mode; f[i].tp_x = c->tp_x; f[i].tp_y = c->tp_y; f[i].clut_x = c->clut_x; f[i].clut_y = c->clut_y;
        f[i].rect[0] = (u8)c->uv_min_u; f[i].rect[1] = (u8)c->uv_min_v;
        f[i].rect[2] = (u8)(c->uv_max_u > 255 ? 255 : c->uv_max_u); f[i].rect[3] = (u8)(c->uv_max_v > 255 ? 255 : c->uv_max_v);
        f[i].flags = c->tp_x || c->tp_y || c->clut_y ? 0 : NR_SFACE_PLAIN;
    }
    for (i = 0; i < u->nv; i++) if (!norm3(n[i])) n[i][1] = 1.0f;
    o->mesh.nv = u->nv;
    return true;
}

static bool build_model(nr_scene_geom *g, gmodel *o, u32 model, int lod, u32 sig)
{
    static const u8 half[2][3] = { { 0, 1, 3 }, { 1, 2, 3 } };
    eslot *et;
    u32 mask = 2047;
    int i, h, k, j;
    drop_model(o);
    if (!nr_game_model_read(g->ram, model, lod, &o->m)) return false;
    o->f = (mface *)calloc((size_t)o->m.nf * 2, sizeof(*o->f));
    o->mv = (float (*)[3])calloc((size_t)o->m.nv, sizeof(float[3]));
    o->mn = (float (*)[3])calloc((size_t)o->m.nv, sizeof(float[3]));
    o->mf = (nr_scene_face *)calloc((size_t)o->m.nf * 2, sizeof(*o->mf));
    et = (eslot *)calloc(mask + 1, sizeof(*et));
    if (!o->f || !o->mv || !o->mn || !o->mf || !et || o->m.nf > 600) { free(et); drop_model(o); return false; }
    for (i = 0; i < o->m.nf; i++) {
        const nr_game_face *f = &o->m.f[i];
        nr_rcmd c;
        texture_cmd(&f->tex, (f->flags & NR_GM_QUAD) != 0, &c);
        for (h = 0; h < ((f->flags & NR_GM_QUAD) ? 2 : 1); h++) {
            mface *q = &o->f[o->nf];
            nr_scene_face *s = &o->mf[o->nf];
            float a[3], b[3], n[3], p[3][3];
            for (k = 0; k < 3; k++) {
                q->corner[k] = half[h][k];
                q->v[k] = f->v[half[h][k]];
                for (j = 0; j < 3; j++) p[k][j] = o->m.v[q->v[k]][j];
            }
            if (q->v[0] == q->v[1] || q->v[1] == q->v[2] || q->v[0] == q->v[2]) continue;
            q->face = (u16)i;
            /* a flat face has a normal of its own */
            sub3(p[1], p[0], a); sub3(p[2], p[0], b); cross3(a, b, n);
            if (!norm3(n)) continue;
            for (k = 0; k < 3; k++) {
                if (f->flags & NR_GM_GOURAUD) {
                    for (j = 0; j < 3; j++) q->n[k][j] = (float)o->m.n[f->n[q->corner[k]]][j] / 4096.0f;
                    norm3(q->n[k]);
                } else memcpy(q->n[k], n, 12);
                for (j = 0; j < 3; j++) o->mn[q->v[k]][j] += n[j];
                s->v[k] = q->v[k];
                s->uv[k][0] = f->tex.u[q->corner[k]]; s->uv[k][1] = f->tex.v[q->corner[k]];
                for (j = 0; j < 3; j++) s->rgb[k][j] = (f->flags & NR_GM_LIT) ? 128 : f->rgb[j];
            }
            s->mode = c.tp_mode; s->tp_x = c.tp_x; s->tp_y = c.tp_y; s->clut_x = c.clut_x; s->clut_y = c.clut_y;
            s->rect[0] = (u8)c.uv_min_u; s->rect[1] = (u8)c.uv_min_v; s->rect[2] = (u8)c.uv_max_u; s->rect[3] = (u8)c.uv_max_v;
            if (f->flags & NR_GM_SEMI) s->flags |= NR_SFACE_SEMI;
            for (k = 0; k < 3; k++) {
                eslot *e = edge_find(et, mask, q->v[k], q->v[(k + 1) % 3], true);
                if (e->n < 2) { e->t[e->n] = (u32)o->nf; e->e[e->n] = (u8)k; }
                if (e->n < 3) e->n++;
            }
            o->nf++;
        }
    }
    for (i = 0; i < o->nf; i++) {
        mface *f = &o->f[i];
        for (k = 0; k < 3; k++) {
            const eslot *e = edge_find(et, mask, f->v[k], f->v[(k + 1) % 3], false);
            const mface *q;
            float a[2][3], b[2][3], pa[3], pb[3];
            int oe, rev;
            if (!e || e->n != 2) continue;
            q = &o->f[e->t[0] == (u32)i ? e->t[1] : e->t[0]];
            oe = e->t[0] == (u32)i ? e->e[1] : e->e[0];
            rev = q->v[oe] == f->v[k] ? 0 : 1;
            memcpy(a[0], f->n[k], 12); memcpy(a[1], f->n[(k + 1) % 3], 12);
            memcpy(b[rev], q->n[oe], 12); memcpy(b[1 - rev], q->n[(oe + 1) % 3], 12);
            for (j = 0; j < 3; j++) { pa[j] = o->m.v[f->v[k]][j]; pb[j] = o->m.v[f->v[(k + 1) % 3]][j]; }
            f->smooth[k] = edge_normals((const float (*)[3])a, (const float (*)[3])b, pa, pb, 0.97f, 0.03f * UPM, f->en[k]);
        }
    }
    o->model = model; o->lod = lod; o->sig = sig; o->id = o->m.id;
    o->user = nr_user_model_find(o->id);
    o->ntc = o->m.nf + (o->user ? (int)o->user->nf : 0);
    o->tc = (nr_rcmd *)calloc((size_t)o->ntc, sizeof(nr_rcmd));
    o->part = o->user ? (float (*)[4])calloc(o->user->nf, sizeof(float[4])) : NULL;
    o->veil = (u8 *)calloc((size_t)o->m.nf, 1);
    if (!o->tc || !o->veil || (o->user && !o->part)) { free(et); drop_model(o); return false; }
    for (i = 0; i < o->m.nf; i++) {
        texture_cmd(&o->m.f[i].tex, (o->m.f[i].flags & NR_GM_QUAD) != 0, &o->tc[i]);
        if (!(o->m.f[i].flags & NR_GM_SEMI)) continue;
        o->tc[i].flags |= RF_SEMI;
        o->semi = true;
        o->veil[i] = !has_solid(g->vram, &o->tc[i]);
    }
    for (i = 0; i < o->m.nf && o->veil[i] && (o->tc[i].semi_mode == 1 || o->tc[i].semi_mode == 2); i++) { }
    o->ghost = i > 0 && i == o->m.nf;
    for (i = o->m.nf; i < o->ntc; i++) {
        /* a mod's model: what the game puts on its own, or a picture of the pack */
        const nr_user_face *f = &o->user->f[i - o->m.nf];
        nr_rcmd *c = &o->tc[i];
        float *part = o->part[i - o->m.nf];
        if (i > o->m.nf && f->slot == f[-1].slot && f->rep == f[-1].rep) { *c = c[-1]; memcpy(part, part - 4, sizeof(o->part[0])); continue; }
        for (k = 0; f->slot >= 0 && k < o->m.nf; k++) if (nr_user_slot(&o->m, k) == f->slot) break;
        part[2] = part[3] = 256.0f;
        if (f->slot >= 0 && k < o->m.nf) {
            int q[4];
            texture_cmd(&o->m.f[k].tex, true, c);
            nr_user_part(&o->m, k, q);
            /* the console's texel n is the point n; the middle of a pixel here */
            part[0] = (float)q[0] - 0.5f; part[1] = (float)q[1] - 0.5f; part[2] = (float)q[2]; part[3] = (float)q[3];
            c->uv_min_u = (s16)q[0]; c->uv_min_v = (s16)q[1]; c->uv_max_u = (s16)(q[0] + q[2]); c->uv_max_v = (s16)(q[1] + q[3]);
        } else {
            c->type = R_TRI;
            c->flags = RF_GOURAUD | RF_PRECISE | RF_PROJECTED | RF_PROJECTED_ALL;
            if (f->rep) { c->flags |= RF_TEXTURED; c->rep = f->rep; c->rep_w = c->rep_h = 256; }
            c->uv_max_u = c->uv_max_v = 256;
        }
    }
    for (i = 0; i < o->m.nv; i++) {
        for (k = 0; k < 3; k++) o->mv[i][k] = (float)o->m.v[i][k] / UPM;
        if (!norm3(o->mn[i])) o->mn[i][1] = 1.0f;
        o->mesh.radius = fmaxf(o->mesh.radius, sqrtf(dot3(o->mv[i], o->mv[i])));
    }
    if (o->user && !user_mesh(o)) { free(et); drop_model(o); return false; }
    o->mesh.v = (const float (*)[3])o->mv; o->mesh.n = (const float (*)[3])o->mn; o->mesh.f = o->mf;
    if (!o->user) o->mesh.nv = (u32)o->m.nv;
    o->mesh.nf = o->user ? o->user->nf : (u32)o->nf;
    o->mesh.serial = ++g_serial;
    nr_user_model_dump(&o->m, g->vram);
    free(et);
    return true;
}

static gmodel *model_of(nr_scene_geom *g, u32 model, int lod)
{
    gmodel *old = &g->cache[0];
    u32 sig;
    int i;
    for (i = 0; i < MODEL_CACHE; i++) {
        gmodel *o = &g->cache[i];
        if (o->model == model && o->lod == lod) {
            /* another race may put another model at the same address, and the
             * game gives a car other pictures while a prize works on it: seen
             * at once, not a second later */
            if (o->checked != g->count && o->sig != nr_game_model_sig(g->ram, model, lod)) break;
            o->checked = g->count;
            o->used = g->count;
            return o;
        }
        if (o->used < old->used) old = o;
    }
    if (i < MODEL_CACHE) old = &g->cache[i];
    if (old->used == g->count && g->count) return NULL;      /* all in use in this frame */
    sig = nr_game_model_sig(g->ram, model, lod);
    if (!sig || !build_model(g, old, model, lod, sig)) return NULL;
    old->used = old->checked = g->count;
    return old;
}

/* The funnel of the tornado (28 m), by its size: the prizes on the road (5 m)
 * are rings of light too. The console only adds light with it, or takes some
 * by day, so that one sees through it while the clouds above and below hide
 * everything. We let it cover half of what is behind it as well. */
static bool ghost_body(const gmodel *o, const nr_scene_model *m) { return o->ghost && m->obj < 0 && o->mesh.radius > 12.0f; }

/* The game draws distant cars with simpler models, one record for all of
 * them. The most detailed one is what the record holds between two frames, or
 * was seen on it before. */
static gmodel *best_model(nr_scene_geom *g, const nr_scene_model *m, gmodel *drawn)
{
    u32 now = nr_rd32(g->ram + (m->at & 0x1FFFFCu));
    gmodel *o = drawn, *c;
    int i, at = -1;
    if (m->obj < 0) return drawn;
    if (now != m->model && (c = model_of(g, now, m->lod)) != NULL && c->m.nn && c->nf > o->nf && c->semi == drawn->semi) o = c;
    for (i = 0; i < 16; i++) {
        if (g->best[i].at == m->at) { at = i; break; }
        if (at < 0 && !g->best[i].at) at = i;
    }
    if (at < 0) return o;
    if (g->best[at].at == m->at && g->best[at].nf > o->nf) {
        c = model_of(g, g->best[at].model, g->best[at].lod);
        /* still a relative of the one drawn: about as large */
        if (c && c->nf == g->best[at].nf && c->semi == drawn->semi && fabsf(c->mesh.radius - drawn->mesh.radius) < 0.25f * drawn->mesh.radius) o = c;
        else g->best[at].at = 0;
    }
    if (g->best[at].at != m->at || o->nf > g->best[at].nf) { g->best[at].at = m->at; g->best[at].model = o->model; g->best[at].lod = o->lod; g->best[at].nf = o->nf; }
    return o;
}

/* A distant car of the game has its wheels painted on the body, and no others
 * are placed. Ours keeps the body it has near by, where they are missing: they
 * are put where they sit at rest, and roll with the way the car goes. */
static void add_wheels(nr_scene_geom *g, nr_rlist *l, int vi, gmodel **of, gmodel *const *drawn, bool *ok)
{
    const int n = l->nmodel[vi];
    int i, k, j, w;
    for (i = 0; i < n; i++) {
        const nr_scene_model *c = &l->model[vi][i];
        const nr_scene_obj *o;
        nr_game_wheels q;
        float roll = 0.0f;
        if (!ok[i] || of[i] == drawn[i] || c->obj < 0) continue;
        o = &l->view[vi].obj[c->obj];
        if (!o->car || !nr_game_wheels_get(g->ram, c->light, &q)) continue;
        for (k = 0; k < 16; k++) {
            double go = 0.0;
            if (g->best[k].at != c->at) continue;
            for (j = 0; j < 3; j++) { go += (o->pos[j] - g->best[k].pos[j]) * (double)o->rot[j * 3 + 2]; g->best[k].pos[j] = o->pos[j]; }
            if (fabs(go) < 8.0) g->best[k].roll = fmodf(g->best[k].roll + (float)go / 0.33f, 6.2831853f);
            roll = g->best[k].roll;
        }
        for (w = 0; w < NR_GD_WHEELS && l->nmodel[vi] < NR_SCENE_PARTS; w++) {
            const float side = q.place[w][0] > 0.0f ? -1.0f : 1.0f, s = sinf(roll), e = cosf(roll);       /* those of the right are turned over */
            const float in[9] = { side, 0, 0, 0, side * e, -s, 0, side * s, e };
            nr_scene_model *m = &l->model[vi][l->nmodel[vi]];
            gmodel *b;
            for (k = 0; k < n; k++) if (l->model[vi][k].at == q.at[w]) break;
            if (k < n || !(b = model_of(g, q.model[w], 0)) || !b->m.nn || b->mesh.radius > 1.5f) continue;
            memset(m, 0, sizeof(*m));
            m->at = q.at[w]; m->model = q.model[w]; m->obj = -1; m->part_of = c->obj;
            m->ground = c->ground; m->light = c->light; m->flags = 1;
            turn(c->rot, q.place[w], m->pos);
            for (j = 0; j < 3; j++) m->pos[j] += c->pos[j];
            for (j = 0; j < 3; j++) for (k = 0; k < 3; k++) m->rot[j * 3 + k] = c->rot[j * 3] * in[k] + c->rot[j * 3 + 1] * in[3 + k] + c->rot[j * 3 + 2] * in[6 + k];
            k = l->nmodel[vi]++;
            of[k] = b; ok[k] = true;
        }
    }
}

/* the wheels are models of their own: the car each one is on */
static void find_wheels(nr_rlist *l, int vi)
{
    int i, k, j;
    for (i = 0; i < l->nmodel[vi]; i++) {
        nr_scene_model *m = &l->model[vi][i];
        float best = 2.6f * UPM;
        m->part_of = -1;
        if (m->obj >= 0) continue;
        for (k = 0; k < l->nmodel[vi]; k++) {
            const nr_scene_model *c = &l->model[vi][k];
            float d[3], s;
            if (c->obj < 0 || !l->view[vi].obj[c->obj].car) continue;
            for (j = 0; j < 3; j++) d[j] = m->pos[j] - c->pos[j];
            s = sqrtf(dot3(d, d));
            if (s < best) { best = s; m->part_of = c->obj; }
        }
    }
}

/* ------------------------------------------------------------- drawing */

typedef struct {
    nr_scene_geom *g;
    const nr_rlist *l;
    worker *k;
    const nr_scene_view *v;
    int view;
    float side;                   /* +1 / -1: which way round a front face is on screen */
    float x0, x1, y0, y1;         /* edges of the picture at distance 1 */
    float cam[3];                 /* world units */
    double wrap[3];               /* camera in the noise, metres */
    float focal;                  /* pixels of the internal resolution */
    /* the triangle being drawn */
    float uv[3][2], col[3][3], n[3][3], sky[3];
    u32 tex;
    u8 obj, mat;
    bool semi, both_sides, relief;
    bool ground;                  /* of the track: the curved surface is compared with the flat one below */
    float flat[3][3], fn[3];
    float pull;
    /* models: colours from the light at each vertex */
    const nr_game_light *light;
    float mn[3][3];
} painter;

static void lit(const nr_game_light *q, const float n[3], float out[3])
{
    float i[3];
    int k;
    for (k = 0; k < 3; k++) { i[k] = dot3(q->dir + 3 * k, n); if (i[k] < 0.0f) i[k] = 0.0f; }
    for (k = 0; k < 3; k++) {
        float c = q->back[k] + dot3(q->col + 3 * k, i);
        c = c < 0.0f ? 0.0f : c;
        c = q->base[k] * c * 128.0f;
        out[k] = c > 255.0f ? 255.0f : c;
    }
}

static void put(const painter *w, const nr_xvtx v[3])
{
    worker *k = w->k;
    int q = w->semi;
    nr_xtri *x;
    if (k->n[q] == k->cap[q]) {
        u32 nc = k->cap[q] ? k->cap[q] * 2 : 2048;
        x = nc > MAX_TRIS ? NULL : (nr_xtri *)realloc(k->x[q], sizeof(nr_xtri) * nc);
        if (!x) return;
        k->x[q] = x; k->cap[q] = nc;
    }
    x = &k->x[q][k->n[q]++];
    x->view = (u8)w->view; x->obj = w->obj; x->mat = w->mat; x->semi = w->semi;
    x->tex = w->tex; x->pull = w->pull;
    memcpy(x->v, v, sizeof(x->v));
}

static void mix(const nr_xvtx *a, const nr_xvtx *b, float t, nr_xvtx *o)
{
    const float *p = (const float *)a, *q = (const float *)b;
    float *r = (float *)o;
    size_t i;
    for (i = 0; i < sizeof(nr_xvtx) / sizeof(float); i++) r[i] = p[i] + (q[i] - p[i]) * t;
}

/* What throws shadows is the game's flat ground (nr_rlist.track); the curved
 * one that is drawn lies above or below it, by an amount that changes with the
 * distance. b: place in the flat triangle, p: where it is drawn, n: normal. */
static float rise_of(const painter *w, const float b[3], const float p[3], const float n[3])
{
    float d = 0.0f, c = dot3(w->fn, n);
    int k;
    for (k = 0; k < 3; k++) d += (p[k] - w->flat[0][k] * b[0] - w->flat[1][k] * b[1] - w->flat[2][k] * b[2]) * w->fn[k];
    return d / (c > 0.35f ? c : 0.35f);
}

/* the part in front of the eye */
static void clip(const painter *w, const nr_xvtx v[3])
{
    nr_xvtx o[4], t[3];
    int i, n = 0;
    if (v[0].p[2] >= NEAR_Z && v[1].p[2] >= NEAR_Z && v[2].p[2] >= NEAR_Z) { put(w, v); return; }
    for (i = 0; i < 3; i++) {
        const nr_xvtx *a = &v[i], *b = &v[(i + 1) % 3];
        bool ia = a->p[2] >= NEAR_Z, ib = b->p[2] >= NEAR_Z;
        if (ia) o[n++] = *a;
        if (ia != ib) { mix(a, b, (NEAR_Z - a->p[2]) / (b->p[2] - a->p[2]), &o[n]); o[n++].p[2] = NEAR_Z; }
    }
    if (n < 3) return;
    put(w, o);
    if (n == 4) { t[0] = o[0]; t[1] = o[2]; t[2] = o[3]; put(w, t); }
}

static bool outside(const painter *w, const float *a, const float *b, const float *c)
{
    if (a[2] < NEAR_Z && b[2] < NEAR_Z && c[2] < NEAR_Z) return true;
    if (a[0] < w->x0 * a[2] && b[0] < w->x0 * b[2] && c[0] < w->x0 * c[2]) return true;
    if (a[0] > w->x1 * a[2] && b[0] > w->x1 * b[2] && c[0] > w->x1 * c[2]) return true;
    if (a[1] < w->y0 * a[2] && b[1] < w->y0 * b[2] && c[1] < w->y0 * c[2]) return true;
    return a[1] > w->y1 * a[2] && b[1] > w->y1 * b[2] && c[1] > w->y1 * c[2];
}

/* a triangle of nr_tess */
static void emit(void *user, const u32 id[3], const float b[3][3])
{
    painter *w = (painter *)user;
    const nr_tess *t = w->k->tess;
    const float *p[3];
    float e1[3], e2[3], c[3], s;
    nr_xvtx o[3];
    int i, j, k;
    for (i = 0; i < 3; i++) p[i] = nr_tess_pos(t, id[i]);
    if (outside(w, p[0], p[1], p[2])) return;
    sub3(p[1], p[0], e1); sub3(p[2], p[0], e2); cross3(e1, e2, c);
    s = dot3(c, p[0]) * w->side;
    if (s <= 0.0f && !w->both_sides) return;
    for (i = 0; i < 3; i++) {
        memcpy(o[i].p, p[i], 12);
        for (k = 0; k < 3; k++) o[i].n[k] = w->n[0][k] * b[i][0] + w->n[1][k] * b[i][1] + w->n[2][k] * b[i][2];
        if (w->relief) {
            const float *q = nr_tess_slope(t, id[i]);
            float r[3], d;
            turn(w->v->rot, q, r);
            d = dot3(r, o[i].n);
            for (k = 0; k < 3; k++) o[i].n[k] -= (r[k] - o[i].n[k] * d) / UPM * 1.6f;
        }
        if (!norm3(o[i].n)) { o[i].n[0] = o[i].n[1] = 0.0f; o[i].n[2] = -1.0f; }
        o[i].sky = w->sky[0] * b[i][0] + w->sky[1] * b[i][1] + w->sky[2] * b[i][2];
        o[i].rise = w->ground ? rise_of(w, b[i], p[i], o[i].n) : 0.0f;
        for (k = 0; k < 2; k++) o[i].uv[k] = w->uv[0][k] * b[i][0] + w->uv[1][k] * b[i][1] + w->uv[2][k] * b[i][2];
        if (w->light) {
            float m[3];
            for (j = 0; j < 3; j++) m[j] = w->mn[0][j] * b[i][0] + w->mn[1][j] * b[i][1] + w->mn[2][j] * b[i][2];
            norm3(m);
            lit(w->light, m, o[i].c);
        } else for (k = 0; k < 3; k++) o[i].c[k] = w->col[0][k] * b[i][0] + w->col[1][k] * b[i][1] + w->col[2][k] * b[i][2];
    }
    clip(w, o);
}

static u32 track_vertex(painter *w, u32 i)
{
    worker *k = w->k;
    if (k->vstamp[i] != k->stamp) {
        float d[3], p[3];
        sub3(w->g->wp[i], w->cam, d);
        turn(w->v->rot, d, p);
        k->vid[i] = nr_tess_vertex(k->tess, p);
        k->vstamp[i] = k->stamp;
    }
    return k->vid[i];
}

/* the patch over a triangle of the track, seen from the camera */
static void track_patch(painter *w, u32 i, bool relief, nr_tess_tri *o)
{
    const nr_scene_geom *g = w->g;
    const tface *f = &g->tf[i];
    int k, j;
    turn(w->v->rot, f->fn, w->fn);
    for (k = 0; k < 3; k++) {
        o->id[k] = track_vertex(w, f->w[k]);
        turn(w->v->rot, f->n[k], o->n[k]);
        o->smooth[k] = f->smooth[k];
        if (f->smooth[k]) for (j = 0; j < 2; j++) turn(w->v->rot, f->en[k][j], o->en[k][j]);
        memcpy(w->flat[k], nr_tess_pos(w->k->tess, o->id[k]), 12);
        o->relief[k] = relief ? g->relief[f->w[k]] : 0.0f;
        turn(w->v->rot, g->wn[f->w[k]], o->rn[k]);
        for (j = 0; j < 3; j++) o->w[k][j] = (float)(((double)g->wp[f->w[k]][j] - (double)w->cam[j]) / (double)UPM + w->wrap[j]);
    }
}

/* entry of nr_rlist.xt */
static u32 track_texture(painter *w, u32 region, int level, bool semi)
{
    u32 at = 1 + (region * NR_GD_LEVELS + (u32)level) * 2 + (semi ? 1u : 0u);
    w->g->xt_used[at] = 1;
    return at;
}


/* a picture the computer's cars often drive on; one of them leaving the road
 * now and then does not make the grass a road */
static bool is_road(const nr_scene_geom *g, u32 region) { return g->region_road[region] != 0; }

/* how bright the ground is there, for marks that take light away */
static float ground_light(const nr_scene_geom *g, u32 tri)
{
    const nr_game_tri *q = &g->t.tri[tri];
    float c = 0;
    int k;
    for (k = 0; k < 3; k++) c += (float)(g->col[q->col[k]][0] + g->col[q->col[k]][1] * 2 + g->col[q->col[k]][2]) / 4.0f;
    c = c / 3.0f / 128.0f * (float)g->region_light[q->region] / 110.0f;
    return c > 1.6f ? 1.6f : c;
}

/* blades of grass over a triangle: three to a tuft, moved by the wind */
static void grow_grass(painter *w, u32 i, const nr_tess_tri *in, const nr_tess_params *tp, float amount, float dist)
{
    nr_scene_geom *g = w->g;
    const tface *f = &g->tf[i];
    nr_game_tex x;
    nr_rcmd c;
    float e1[3], e2[3], a[3], area, up[3] = { 0, 1, 0 }, uv_[3], reach = 30.0f * UPM, dens;
    int n, k, j, b;
    if (f->mat != NR_SMAT_VEGETATION || f->fn[1] < 0.55f || dist > reach || is_road(g, g->t.tri[i].region) || g->region_cut[g->t.tri[i].region]) return;
    if (!nr_game_track_tex(g->ram, &g->t, 0, g->t.tri[i].region, &x)) return;
    texture_cmd(&x, true, &c);
    sub3(g->wp[f->w[1]], g->wp[f->w[0]], e1); sub3(g->wp[f->w[2]], g->wp[f->w[0]], e2); cross3(e1, e2, a);
    area = sqrtf(dot3(a, a)) * 0.5f / (UPM * UPM);
    dens = amount * 14.0f * (1.0f - dist / reach);
    n = (int)(area * dens + noise01(i * 77u));
    if (n > 220) n = 220;
    turn(w->v->rot, up, uv_);
    for (k = 0; k < n; k++) {
        u32 h = i * 7919u + (u32)k * 104729u;
        float r = sqrtf(noise01(h)), s = noise01(h + 1), ba[3], p[3], col[3], d2, hgt, wind, rise;
        u16 px;
        ba[0] = 1.0f - r; ba[1] = r * (1.0f - s); ba[2] = r * s;
        nr_tess_point(w->k->tess, in, tp, ba, p);
        if (p[2] < NEAR_Z * 4.0f || p[0] < w->x0 * p[2] - 200.0f || p[0] > w->x1 * p[2] + 200.0f || p[1] < w->y0 * p[2] - 200.0f || p[1] > w->y1 * p[2] + 300.0f) continue;
        d2 = 1.0f - sqrtf(dot3(p, p)) / reach;
        if (d2 <= 0.0f) continue;
        px = texel(g->vram, &c, (int)(w->uv[0][0] * ba[0] + w->uv[1][0] * ba[1] + w->uv[2][0] * ba[2]), (int)(w->uv[0][1] * ba[0] + w->uv[1][1] * ba[1] + w->uv[2][1] * ba[2]));
        if (!px) continue;
        for (j = 0; j < 3; j++) col[j] = (float)((px >> (5 * j) & 31) << 3) * (w->col[0][j] * ba[0] + w->col[1][j] * ba[1] + w->col[2][j] * ba[2]) / 128.0f;
        /* green enough: not a path, a stone or a road under a green lamp */
        if ((px >> 5 & 31) * 20 < (px & 31) * 21 || (px >> 5 & 31) * 16 < (px >> 10 & 31) * 19 || (px >> 5 & 31) < 5) continue;
        hgt = UPM * (0.12f + 0.20f * noise01(h + 2)) * (d2 > 0.4f ? 1.0f : d2 * 2.5f);
        rise = rise_of(w, ba, p, uv_);
        wind = sinf((float)g->time * 2.3f + p[0] * 0.0021f + noise01(h + 3) * 2.0f) * 0.22f + 0.10f;
        for (b = 0; b < 3; b++) {
            float an = noise01(h + 10u + (u32)b) * 6.2832f, ca = cosf(an), sa = sinf(an), wd = hgt * 0.10f, lean = 0.35f * noise01(h + 20u + (u32)b);
            float side[3], out[3], ws[3], wo[3];
            nr_xvtx v[3];
            int q;
            ws[0] = ca * wd; ws[1] = 0; ws[2] = sa * wd;
            wo[0] = (-sa * lean + wind) * hgt; wo[1] = hgt * (0.75f + 0.25f * noise01(h + 30u + (u32)b)); wo[2] = ca * lean * hgt;
            turn(w->v->rot, ws, side); turn(w->v->rot, wo, out);
            for (q = 0; q < 3; q++) {
                float sh = q == 2 ? 1.35f : 0.75f, root = (float)(b - 1) * 0.35f * hgt;
                for (j = 0; j < 3; j++) {
                    v[q].p[j] = p[j] + (q == 0 ? -side[j] : q == 1 ? side[j] : out[j]) + side[j] / wd * root;
                    v[q].c[j] = fminf(col[j] * sh, 255.0f);
                    v[q].n[j] = uv_[j] * 0.9f;
                    v[q].sky = w->sky[0] * ba[0] + w->sky[1] * ba[1] + w->sky[2] * ba[2];
                    v[q].rise = rise;
                }
                v[q].n[2] -= 0.3f;
                norm3(v[q].n);
                v[q].uv[0] = v[q].uv[1] = 0.0f;
            }
            {
                painter blade = *w;
                blade.tex = 0;                       /* colours only */
                blade.semi = false; blade.pull = 1.0f;
                clip(&blade, v);
            }
        }
    }
}

/* does the view reach this stretch? */
static bool stretch_seen(const painter *w, u32 i, float far_, bool *shown)
{
    const nr_scene_geom *g = w->g;
    int pl = w->v->player & 1;
    float d[3], p[3], r = g->seg_c[i][3] + 100.0f;
    *shown = i < NR_GD_VIS_STEP && (g->seen[pl][0][i] || g->seen[pl][1][i]);
    sub3(g->seg_c[i], w->cam, d);
    if (!*shown && sqrtf(dot3(d, d)) - r > far_) return false;
    turn(w->v->rot, d, p);
    return !(p[2] < -r || p[0] + r < w->x0 * p[2] - r * fabsf(w->x0) || p[0] - r > w->x1 * p[2] + r * fabsf(w->x1) ||
             p[1] + r < w->y0 * p[2] - r * fabsf(w->y0) || p[1] - r > w->y1 * p[2] + r * fabsf(w->y1));
}

static int size_for(float rho) { return rho < 1.5f ? 0 : rho < 3.0f ? 1 : rho < 6.0f ? 2 : 3; }

static float reach_of(const nr_scene_settings *c) { return c->draw_distance * 1500.0f * UPM; }

static void draw_stretch(painter *w, u32 i, bool shown, const nr_gfx_settings *s)
{
    nr_scene_geom *g = w->g;
    const nr_scene_settings *c = &s->scene;
    const nr_game_track *t = &g->t;
    nr_tess_params tp;
    float far_ = reach_of(c);
    bool relief = c->terrain == NR_SC_TERRAIN_RELIEF, smooth = c->terrain != NR_SC_TERRAIN_OFF, bake = g->light && c->baked_light;
    u32 j;
    int k, m;
    tp.focal = w->focal; tp.tolerance = 0.45f * g->coarse; tp.reach = 90.0f * UPM; tp.strength = 1.0f; tp.depth = relief ? 5 : 4;
    w->obj = NR_SOBJ_WORLD; w->light = NULL; w->both_sides = false;
    for (j = t->seg[i]; j < t->seg[i + 1]; j++) {
        const tface *f = &g->tf[j];
        const nr_game_tri *q = &t->tri[j];
        nr_tess_tri in;
        nr_game_tex x;
        nr_tess_params flat = tp;
        float to[3], fd, rho, facing;
        int level;
        sub3(f->c, w->cam, to);
        facing = -dot3(f->fn, to);
        /* turned away: a curved one may still show its rim */
        if (facing <= (smooth && f->curved ? -0.25f * f->r : 0.0f)) continue;
        fd = sqrtf(dot3(to, to));
        if (!shown && fd - f->r > far_) continue;
        for (k = 0; k < 3; k++) in.id[k] = track_vertex(w, f->w[k]);
        if (outside(w, nr_tess_pos(w->k->tess, in.id[0]), nr_tess_pos(w->k->tess, in.id[1]), nr_tess_pos(w->k->tess, in.id[2])) && fd > f->r + 0.4f * UPM) continue;
        /* the size of the texture that fits the distance */
        fd -= f->r * 0.7f;
        rho = f->texels * (fd > 0.0f ? fd : 0.0f) / w->focal;
        level = size_for(rho);
        {
            /* the one of the picture before while it still fits: at the limit
             * the sizes would take turns */
            u8 *was = &g->level[w->v->player & 1][j];
            if (*was && *was - 1 >= size_for(rho / 1.15f) && *was - 1 <= size_for(rho * 1.15f)) level = *was - 1;
            *was = (u8)(level + 1);
        }
        if (!nr_game_track_tex(g->ram, t, level, q->region, &x)) continue;
        for (k = 0; k < 3; k++) {
            w->uv[k][0] = x.u[q->corner[k]]; w->uv[k][1] = x.v[q->corner[k]];
            for (m = 0; m < 3; m++) w->col[k][m] = g->col[q->col[k]][m];
            w->sky[k] = 1.0f;
            if (bake) {
                /* the light comes from a thread, some pictures late: it is
                 * faded in, a place never drawn before has it at once */
                const int to = g->sky[j][k] ? g->sky[j][k] : 255;
                int now = g->shade[j][k] ? g->shade[j][k] : to;
                now += to > now + 8 ? 8 : to < now - 8 ? -8 : to - now;
                g->shade[j][k] = (u8)now;
                w->sky[k] = 0.02f + 0.98f * ((float)now - 1.0f) / 254.0f;
            }
        }
        if (bake && (!g->sky[j][0] || !g->sky[j][1] || !g->sky[j][2]) && w->k->asks < SKY_ASKS / MAX_JOBS) w->k->ask[w->k->asks++] = j;
        w->mat = f->mat;
        w->pull = (q->flags & NR_GT_OVER) ? 0.994f : 1.0f;
        w->tex = track_texture(w, q->region, level, (q->flags & NR_GT_SEMI) != 0);
        track_patch(w, j, relief, &in);
        memcpy(w->n, in.n, sizeof(w->n));
        if (!smooth) for (k = 0; k < 3; k++) in.smooth[k] = false;
        w->relief = relief;
        w->semi = false;
        if (!smooth || !f->curved || fd > tp.reach) flat.depth = 0;
        w->ground = flat.depth > 0;
        nr_tess_run(w->k->tess, &in, &flat, emit, w);
        if (q->flags & NR_GT_SEMI) { w->semi = true; nr_tess_run(w->k->tess, &in, &flat, emit, w); w->semi = false; }
        if (c->grass > 0.0f) {
            nr_tess_params full = tp;
            if (!smooth || !f->curved) full.reach = 1.0f;
            grow_grass(w, j, &in, &full, c->grass, fmaxf(fd, 0.0f));
        }
    }
    w->ground = false;
}

/* how much higher (view units along `up`) the drawn ground is than the game's
 * at a place given in view space */
static float ground_rise(painter *w, const float *p, const float *up, bool relief, const nr_tess_params *tp)
{
    nr_scene_geom *g = w->g;
    float d[3], b[3], flat[3] = { 0, 0, 0 }, o[3];
    nr_tess_tri in;
    u32 i;
    int k, j;
    turn_back(w->v->rot, p, d);
    i = ground_at(g, d[0] + w->cam[0], d[1] + w->cam[1], d[2] + w->cam[2], b);
    if (i == NONE || !g->tf[i].curved) return 0.0f;
    track_patch(w, i, relief, &in);
    nr_tess_point(w->k->tess, &in, tp, b, o);
    for (k = 0; k < 3; k++) for (j = 0; j < 3; j++) flat[j] += nr_tess_pos(w->k->tess, in.id[k])[j] * b[k];
    sub3(o, flat, d);
    return dot3(d, up);
}

/* ------------------------------------------------------------- marks on the ground */

static void spot_place(const nr_scene_geom *g, const spot *s, float *o)
{
    const tface *f = &g->tf[s->tri];
    int k;
    for (k = 0; k < 3; k++) o[k] = g->wp[f->w[0]][k] * s->b[0] + g->wp[f->w[1]][k] * s->b[1] + g->wp[f->w[2]][k] * s->b[2];
}

/* Tyre marks: a wheel that slides or locks darkens the road; on soil and
 * grass it leaves its track anyway. Read from how the cars moved since the
 * last frame. */
static void leave_marks(nr_scene_geom *g, const nr_scene_view *v)
{
    static const float at[WHEELS][2] = { { -0.91f, 1.84f }, { 0.91f, 1.84f }, { -0.91f, -1.55f }, { 0.91f, -1.55f } };   /* metres, x and z */
    int i, k, w, j;
    if (!g->marks && !(g->marks = (mark *)malloc(sizeof(mark) * MARKS))) return;
    for (i = 0; i < v->nobj; i++) {
        const nr_scene_obj *o = &v->obj[i];
        tyre *t = NULL, *old = &g->tyres[0];
        double d[3], go, side, turn_;
        float slip, lock;
        bool fresh;
        if (!o->car) continue;
        for (k = 0; k < NR_SCENE_OBJS; k++) { if (g->tyres[k].frame && g->tyres[k].id == o->id) t = &g->tyres[k]; if (g->tyres[k].frame < old->frame) old = &g->tyres[k]; }
        fresh = !t || t->frame + 4 < g->count;
        if (!t) { t = old; memset(t, 0, sizeof(*t)); t->id = o->id; }
        for (k = 0; k < 3; k++) d[k] = o->pos[k] - t->pos[k];
        go = sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (go > 8.0) fresh = true;
        /* columns of the orientation: right, up, forward */
        side = fabs(d[0] * (double)o->rot[0] + d[1] * (double)o->rot[3] + d[2] * (double)o->rot[6]);
        turn_ = t->speed > 0.05 ? (t->speed - go) / t->speed : 0.0;
        slip = go > 0.12 ? (float)((side / go - 0.20) * 3.5) : 0.0f;
        lock = go > 0.25 ? (float)((turn_ - 0.05) * 14.0) : 0.0f;
        slip = fmaxf(slip, lock);
        slip = slip < 0.0f ? 0.0f : slip > 1.0f ? 1.0f : slip;
        for (w = 0; w < WHEELS; w++) {
            float c[3], b[3], g0[3], dark = 0.0f, dist = 0;
            spot s[2];
            u32 tri = NONE;
            bool dirt = false;
            for (k = 0; k < 3; k++) c[k] = ((float)o->pos[k] + o->rot[k * 3] * at[w][0] + o->rot[k * 3 + 1] * -0.65f + o->rot[k * 3 + 2] * at[w][1]) * UPM;
            for (j = 0; j < 2; j++) {
                float q[3];
                for (k = 0; k < 3; k++) q[k] = c[k] + o->rot[k * 3] * (j ? 0.13f : -0.13f) * UPM;
                s[j].tri = ground_at(g, q[0], q[1], q[2], s[j].b);
                if (s[j].tri == NONE) break;
                tri = s[j].tri;
            }
            if (j == 2) {
                memcpy(b, s[0].b, 12);
                spot_place(g, &s[0], g0);
                if (fabsf(g0[1] - c[1]) < 0.45f * UPM && !(g->t.tri[tri].flags & NR_GT_SEMI)) {
                    dirt = g->t.tri[tri].surface == NR_GT_DIRT || g->tf[tri].mat == NR_SMAT_SOIL || (g->tf[tri].mat == NR_SMAT_VEGETATION && !is_road(g, g->t.tri[tri].region));
                    dark = dirt && go > 0.05 ? fmaxf(0.45f, slip) : slip;
                }
            }
            if (fresh || dark <= 0.02f || !t->wheel[w].on) {
                /* nothing to join to yet */
                t->wheel[w].on = !fresh && dark > 0.02f;
                memcpy(t->wheel[w].at, s, sizeof(s)); memcpy(t->wheel[w].p, c, 12); t->wheel[w].dark = 0.0f;
                if (dark <= 0.02f) t->wheel[w].on = false;
                continue;
            }
            for (k = 0; k < 3; k++) { b[k] = c[k] - t->wheel[w].p[k]; dist += b[k] * b[k]; }
            dist = sqrtf(dist);
            if (dist < 0.18f * UPM) continue;
            {
                mark *m = &g->marks[g->next_mark];
                g->next_mark = (g->next_mark + 1) % MARKS;
                if (g->nmarks < MARKS) g->nmarks++;
                memcpy(m->at[0], t->wheel[w].at, sizeof(s)); memcpy(m->at[1], s, sizeof(s));
                for (k = 0; k < 3; k++) m->mid[k] = (c[k] + t->wheel[w].p[k]) * 0.5f;
                m->r = dist * 0.5f + 0.2f * UPM;
                m->dark[0] = t->wheel[w].dark; m->dark[1] = dark; m->dirt = dirt;
                memcpy(t->wheel[w].at, s, sizeof(s)); memcpy(t->wheel[w].p, c, 12); t->wheel[w].dark = dark;
            }
        }
        for (k = 0; k < 3; k++) t->pos[k] = o->pos[k];
        t->speed = go;
        t->frame = g->count;
    }
}

/* Wear of the road: pictures laid over the triangles they fall on, at places
 * that depend only on the track. */
static void make_wear(nr_scene_geom *g)
{
    static u32 px[NR_WEAR_SIZE * NR_WEAR_SIZE];
    u32 i, cap = 0;
    int k;
    g->wears_made = true;
    for (k = 0; k < NR_WEAR_COUNT; k++)
        if (!g->wear_pic[k]) { nr_wear_picture(k, px); g->wear_pic[k] = (u16)nr_texrep_add_pixels(px, NR_WEAR_SIZE, NR_WEAR_SIZE); }
    for (i = 0; i < g->t.ntri; i++) {
        const tface *f = &g->tf[i];
        float e1[3], e2[3], a[3], area, want;
        int n, q;
        if (f->mat != NR_SMAT_HARD || f->fn[1] < 0.94f || g->t.tri[i].surface != 0 || (g->t.tri[i].flags & (NR_GT_OVER | NR_GT_SEMI)) || g->region_cut[g->t.tri[i].region]) continue;
        sub3(g->wp[f->w[1]], g->wp[f->w[0]], e1); sub3(g->wp[f->w[2]], g->wp[f->w[0]], e2); cross3(e1, e2, a);
        area = sqrtf(dot3(a, a)) * 0.5f / (UPM * UPM);
        want = area / 45.0f;
        n = (int)(want + noise01(i * 31u + 7u));
        for (q = 0; q < n && q < 6; q++) {
            u32 h = i * 7919u + (u32)q * 15485863u;
            float r = sqrtf(noise01(h)), s = noise01(h + 1), c[3], ax[3], ay[3], size, an = noise01(h + 2) * 6.2832f, pick = noise01(h + 3);
            int kind = pick < 0.34f ? NR_WEAR_CRACKS : pick < 0.62f ? NR_WEAR_STAIN : pick < 0.74f ? NR_WEAR_PATCH : NR_WEAR_SEAM, cx, cz, x, z;
            size = UPM * (kind == NR_WEAR_CRACKS ? 1.1f + 1.4f * noise01(h + 4) : kind == NR_WEAR_STAIN ? 0.5f + 0.7f * noise01(h + 4) : kind == NR_WEAR_PATCH ? 0.7f + 0.8f * noise01(h + 4) : 1.6f + 1.6f * noise01(h + 4));
            for (k = 0; k < 3; k++) c[k] = g->wp[f->w[0]][k] * (1.0f - r) + g->wp[f->w[1]][k] * r * (1.0f - s) + g->wp[f->w[2]][k] * r * s;
            ax[0] = cosf(an); ax[1] = 0; ax[2] = sinf(an); ay[0] = -ax[2]; ay[1] = 0; ay[2] = ax[0];
            /* cut the triangles around it with the square of the picture */
            cx = (int)floorf((c[0] - g->gx) / CELL); cz = (int)floorf((c[2] - g->gz) / CELL);
            for (z = cz - 1; z <= cz + 1; z++) for (x = cx - 1; x <= cx + 1; x++) {
                u32 j;
                if (x < 0 || z < 0 || x >= g->gw || z >= g->gh) continue;
                for (j = g->cell_first[z * g->gw + x]; j < g->cell_first[z * g->gw + x + 1]; j++) {
                    u32 ti = g->cell_tri[j];
                    const tface *o = &g->tf[ti];
                    float poly[2][10][5];       /* u, v, barycentric */
                    int np = 3, cur = 0, side, v, first = (int)((fminf(g->wp[o->w[0]][0], fminf(g->wp[o->w[1]][0], g->wp[o->w[2]][0])) - g->gx) / CELL),
                        firstz = (int)((fminf(g->wp[o->w[0]][2], fminf(g->wp[o->w[1]][2], g->wp[o->w[2]][2])) - g->gz) / CELL);
                    /* once per triangle, though it may be in several cells */
                    if (x != (first > cx - 1 ? first : cx - 1) || z != (firstz > cz - 1 ? firstz : cz - 1)) continue;
                    if (o->mat != NR_SMAT_HARD || o->fn[1] < 0.9f || fabsf(o->c[1] - c[1]) > o->r + 400.0f) continue;
                    for (v = 0; v < 3; v++) {
                        float d[3];
                        sub3(g->wp[o->w[v]], c, d);
                        if (fabsf(d[1]) > 2700.0f) break;
                        poly[0][v][0] = dot3(d, ax) / size; poly[0][v][1] = dot3(d, ay) / size;
                        for (k = 0; k < 3; k++) poly[0][v][2 + k] = v == k ? 1.0f : 0.0f;
                    }
                    if (v < 3) continue;
                    for (side = 0; side < 4 && np >= 3; side++) {
                        int c0 = side >> 1, m = 0;
                        float sg = (side & 1) ? 1.0f : -1.0f;
                        for (v = 0; v < np; v++) {
                            const float *p0 = poly[cur][v], *p1 = poly[cur][(v + 1) % np];
                            float d0 = 1.0f - sg * p0[c0], d1 = 1.0f - sg * p1[c0];
                            if (d0 >= 0.0f) memcpy(poly[1 - cur][m++], p0, sizeof(float) * 5);
                            if ((d0 >= 0.0f) != (d1 >= 0.0f)) { float tt = d0 / (d0 - d1); for (k = 0; k < 5; k++) poly[1 - cur][m][k] = p0[k] + (p1[k] - p0[k]) * tt; m++; }
                        }
                        cur = 1 - cur; np = m;
                    }
                    for (v = 2; v < np; v++) {
                        wear *w;
                        int c3[3], y;
                        c3[0] = 0; c3[1] = v - 1; c3[2] = v;
                        if (g->nwears == cap) {
                            u32 nc = cap ? cap * 2 : 4096;
                            wear *b = nc > 262144u ? NULL : (wear *)realloc(g->wears, sizeof(wear) * nc);
                            if (!b) return;
                            g->wears = b; cap = nc;
                        }
                        w = &g->wears[g->nwears++];
                        for (y = 0; y < 3; y++) {
                            const float *p = poly[cur][c3[y]];
                            w->at[y].tri = ti; memcpy(w->at[y].b, p + 2, 12);
                            w->uv[y][0] = (p[0] * 0.5f + 0.5f) * 256.0f; w->uv[y][1] = (p[1] * 0.5f + 0.5f) * 256.0f;
                        }
                        memcpy(w->mid, c, 12);
                        w->r = size * 1.5f; w->kind = (u8)kind; w->dark = 0.65f + 0.35f * noise01(h + 5);
                    }
                }
            }
        }
    }
}

/* a spot as it is drawn, in view space */
static void spot_drawn(painter *w, const spot *s, bool relief, const nr_tess_params *tp, float o[3], float n[3])
{
    const nr_scene_geom *g = w->g;
    const tface *f = &g->tf[s->tri];
    float p[3], d[3];
    turn(w->v->rot, f->fn, n);
    if (!f->curved || tp->reach <= 1.0f) { spot_place(g, s, p); sub3(p, w->cam, d); turn(w->v->rot, d, o); return; }
    {
        nr_tess_tri in;
        track_patch(w, s->tri, relief, &in);
        nr_tess_point(w->k->tess, &in, tp, s->b, o);
    }
}

static bool ball_seen(const painter *w, const float *mid, float r, float reach, float *left)
{
    float d[3], p[3], l;
    sub3(mid, w->cam, d);
    l = sqrtf(dot3(d, d));
    if (l > reach) return false;
    *left = fminf((reach - l) / (reach * 0.3f), 1.0f);
    turn(w->v->rot, d, p);
    return p[2] > -r && p[0] + r > w->x0 * p[2] - r && p[0] - r < w->x1 * p[2] + r && p[1] + r > w->y0 * p[2] - r && p[1] - r < w->y1 * p[2] + r;
}

/* light taken from the picture under it, so the marks work on any ground */
static void draw_marks(painter *w, const nr_gfx_settings *s, int job, int jobs)
{
    nr_scene_geom *g = w->g;
    bool relief = s->scene.terrain == NR_SC_TERRAIN_RELIEF;
    nr_tess_params tp;
    u32 i;
    int k, j;
    tp.focal = w->focal; tp.tolerance = 1.0f; tp.reach = s->scene.terrain == NR_SC_TERRAIN_OFF ? 1.0f : 90.0f * UPM; tp.strength = 1.0f; tp.depth = 5;
    w->obj = NR_SOBJ_WORLD; w->mat = NR_SMAT_HARD; w->semi = true; w->pull = 0.985f;
    for (i = (u32)job; i < g->nmarks; i += (u32)jobs) {
        const mark *m = &g->marks[i];
        nr_xvtx v[2][3];
        float left, old = 1.0f - 0.8f * (float)((g->next_mark + MARKS - 1 - i) % MARKS) / MARKS;
        if (!ball_seen(w, m->mid, m->r, 130.0f * UPM, &left)) continue;
        for (k = 0; k < 2; k++) {
            memset(v[k], 0, sizeof(v[k]));
            for (j = 0; j < 2; j++) spot_drawn(w, &m->at[k][j], relief, &tp, v[k][j * 2].p, v[k][j * 2].n);
            for (j = 0; j < 3; j++) { v[k][1].p[j] = (v[k][0].p[j] + v[k][2].p[j]) * 0.5f; v[k][1].n[j] = v[k][0].n[j]; }
            /* dark in the middle, nothing at the rim */
            {
                static const float take[2][3] = { { 46.0f, 46.0f, 44.0f }, { 26.0f, 30.0f, 32.0f } };
                float a = m->dark[k] * left * old * ground_light(g, m->at[k][0].tri);
                for (j = 0; j < 3; j++) { v[k][1].c[j] = take[m->dirt][j] * a; v[k][0].c[j] = v[k][2].c[j] = take[m->dirt][j] * a * 0.25f; }
            }
        }
        w->tex = g->decal_tex;
        for (k = 0; k < 2; k++) {
            nr_xvtx t[3];
            t[0] = v[0][k]; t[1] = v[0][k + 1]; t[2] = v[1][k]; clip(w, t);
            t[0] = v[0][k + 1]; t[1] = v[1][k + 1]; t[2] = v[1][k]; clip(w, t);
        }
    }
    if (s->scene.decals >= NR_SC_DECALS_FULL)
        for (i = (u32)job; i < g->nwears; i += (u32)jobs) {
            const wear *m = &g->wears[i];
            nr_xvtx v[3];
            float left;
            if (!g->wear_pic[m->kind] || !is_road(g, g->t.tri[m->at[0].tri].region) || !ball_seen(w, m->mid, m->r, 75.0f * UPM, &left)) continue;
            memset(v, 0, sizeof(v));
            for (k = 0; k < 3; k++) {
                spot_drawn(w, &m->at[k], relief, &tp, v[k].p, v[k].n);
                v[k].uv[0] = m->uv[k][0]; v[k].uv[1] = m->uv[k][1];
                for (j = 0; j < 3; j++) v[k].c[j] = 128.0f * m->dark * left * ground_light(g, m->at[0].tri);
            }
            w->tex = g->decal_tex + 1 + m->kind;
            clip(w, v);
        }
    w->semi = false; w->pull = 1.0f;
}

/* the pictures under the cars are the road's: no grass grows there */
static void learn_road(nr_scene_geom *g, const nr_scene_view *v)
{
    int i;
    for (i = 0; i < v->nobj; i++) {
        float b[3];
        u32 t;
        if (!v->obj[i].car) continue;
        if (i == v->player_obj) continue;
        t = ground_at(g, (float)(v->obj[i].pos[0] * (double)UPM), (float)(v->obj[i].pos[1] * (double)UPM) - 500.0f, (float)(v->obj[i].pos[2] * (double)UPM), b);
        if (t != NONE && g->region_cars[g->t.tri[t].region] < 0xFFFF) { g->region_cars[g->t.tri[t].region]++; g->cars_seen++; }
    }
    /* what became a road stays one until it is clearly none: grass and cracks
     * would come and go where the share is about the limit */
    for (i = 0; i < (int)g->t.nregions; i++) g->region_road[i] = g->region_cars[i] >= 4 && g->region_cars[i] * (g->region_road[i] ? 500u : 150u) > g->cars_seen;
}

/* Puts a car on the ground as it is drawn. The game's physics does not know
 * the improved surface; the difference under the four wheels moves the model:
 * up or down, and leaning with it. */
static void settle(painter *w, nr_scene_model *m, const nr_gfx_settings *s)
{
    nr_scene_geom *g = w->g;
    static const float wheel[4][3] = { { -614, -340, 1240 }, { 614, -340, 1240 }, { -614, -340, -1045 }, { 614, -340, -1045 } };
    bool relief = s->scene.terrain == NR_SC_TERRAIN_RELIEF;
    nr_tess_params tp;
    float up[3], h[4], a, bx, bz, world_up[3] = { 0, 1, 0 };
    int k, j, slot = -1, old = 0;
    if (s->scene.terrain == NR_SC_TERRAIN_OFF) return;
    /* drawn larger or smaller than it is made: no car, and the axes below are of length one */
    for (k = 0, a = 0.0f; k < 3; k++) a += m->rot[k * 3] * m->rot[k * 3];
    if (fabsf(a - 1.0f) > 0.1f) return;
    tp.focal = w->focal; tp.tolerance = 0.45f; tp.reach = 90.0f * UPM; tp.strength = 1.0f; tp.depth = 5;
    turn(w->v->rot, world_up, up);
    for (k = 0; k < 4; k++) {
        float p[3], q[3];
        turn(m->rot, wheel[k], q);
        for (j = 0; j < 3; j++) p[j] = q[j] + m->pos[j];
        h[k] = ground_rise(w, p, up, relief, &tp);
    }
    a = (h[0] + h[1] + h[2] + h[3]) * 0.25f;
    bx = (h[1] + h[3] - h[0] - h[2]) / (4.0f * 614.0f);
    bz = (h[0] + h[1] - h[2] - h[3]) / (2.0f * 2285.0f);
    /* a car crosses two metres of ground from one frame to the next: the
     * springs take the short bumps */
    for (k = 0; k < 32; k++) { if (g->ride[k].at == m->at) slot = k; if (g->ride[k].frame < g->ride[old].frame) old = k; }
    if (slot >= 0 && g->ride[slot].frame + 3 >= g->count) {
        a = g->ride[slot].a + (a - g->ride[slot].a) * 0.35f;
        bx = g->ride[slot].bx + (bx - g->ride[slot].bx) * 0.25f;
        bz = g->ride[slot].bz + (bz - g->ride[slot].bz) * 0.25f;
    }
    if (slot < 0) slot = old;
    g->ride[slot].at = m->at; g->ride[slot].frame = g->count; g->ride[slot].a = a; g->ride[slot].bx = bx; g->ride[slot].bz = bz;
    {
        /* the car's axes, leaned and square to each other again */
        float x[3], y[3], z[3], s = det(m->rot) < 0.0f ? -1.0f : 1.0f, d;
        for (j = 0; j < 3; j++) { x[j] = m->rot[j * 3] + up[j] * bx; z[j] = m->rot[j * 3 + 2] + up[j] * bz; }
        if (!norm3(z)) return;
        d = dot3(x, z);
        for (j = 0; j < 3; j++) x[j] -= z[j] * d;
        if (!norm3(x)) return;
        cross3(z, x, y);
        for (j = 0; j < 3; j++) { m->pos[j] += up[j] * a; m->rot[j * 3] = x[j]; m->rot[j * 3 + 1] = y[j] * s; m->rot[j * 3 + 2] = z[j]; }
    }
}

static void draw_user_model(painter *w, const nr_scene_model *m, const nr_user_model *u, const gmodel *o)
{
    static const float corner[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
    int k, j;
    u32 n;
    for (n = 0; n < u->nf; n++) {
        const nr_user_face *f = &u->f[n];
        u32 id[3];
        w->tex = o->tex_at + (u32)o->m.nf + n;
        for (k = 0; k < 3; k++) {
            float q[3], p[3];
            turn(m->rot, u->v[f->v[k]], q);
            for (j = 0; j < 3; j++) p[j] = q[j] + m->pos[j];
            id[k] = nr_tess_vertex(w->k->tess, p);
            memcpy(w->mn[k], f->n[k], 12);
            turn(m->rot, f->n[k], w->n[k]);
            for (j = 0; j < 2; j++) w->uv[k][j] = o->part[n][j] + f->uv[k][j] * o->part[n][2 + j];
        }
        emit(w, id, corner);
    }
}

/* the bright layer the game adds over the paint: a picture of the sky looked
 * up with the reflected direction, east and north */
static void draw_shine(painter *w, const nr_scene_model *m, const mface *q, const nr_game_face *f, u32 tex, const nr_tess_tri *in, const nr_tess_params *tp)
{
    float eye[3], back[3];
    int k, j;
    painter s = *w;
    /* the eye in the model's axes */
    for (j = 0; j < 3; j++) back[j] = -m->pos[j];
    turn_back(m->rot, back, eye);
    for (k = 0; k < 3; k++) {
        float v[3], r[3], o[3], d, l;
        for (j = 0; j < 3; j++) v[j] = eye[j];
        norm3(v);
        d = dot3(v, q->n[k]);
        for (j = 0; j < 3; j++) r[j] = 2.0f * d * q->n[k][j] - v[j];
        turn(m->rot, r, v);
        turn_back(w->v->rot, v, o);
        l = (float)((m->flags & 0x80) ? 129 : 1);
        s.uv[k][0] = fminf((o[0] + 1.0f) * 64.0f, 125.0f) + l;
        s.uv[k][1] = fminf((o[2] + 1.0f) * 64.0f, 125.0f) + 129.0f;
        for (j = 0; j < 3; j++) s.col[k][j] = fminf((float)((m->shine >> (8 * j) & 255u) << ((f->flags & NR_GM_SHINE2) ? 1 : 0)), 255.0f);
    }
    s.light = NULL; s.semi = true; s.tex = tex; s.pull = w->pull * 0.9995f;
    nr_tess_run(w->k->tess, in, tp, emit, &s);
}

static void draw_model(painter *w, const nr_scene_model *m, gmodel *o, const nr_gfx_settings *s)
{
    nr_scene_geom *g = w->g;
    nr_game_light light;
    nr_tess_params tp;
    u32 base[256], shine = o->tex_at + (u32)o->ntc;
    /* our own reflections are on what is solid: a shield keeps the console's */
    bool bright = m->shine && (m->flags & 0x40) && ((!s->scene.probes && !s->scene.rt_reflections) || o->ghost);
    int i, k, j;
    float dist = sqrtf(dot3(m->pos, m->pos));
    const u8 *near = g->of_near[w->view][m - w->l->model[w->view]] ? g->shown[w->view][m - w->l->model[w->view]] : NULL;
    const bool ghost = ghost_body(o, m);
    if (!nr_game_light_get(g->ram, m->light, &light)) return;
    if (dist > 1000.0f && (m->pos[2] < -4000.0f)) return;
    /* a wheel moves with its car but is not painted (mat) */
    w->obj = m->obj >= 0 ? (u8)(NR_SOBJ_FIRST + m->obj) : m->part_of >= 0 ? (u8)(NR_SOBJ_FIRST + m->part_of) : (u8)NR_SOBJ_OTHER;
    w->mat = m->obj < 0; w->pull = 1.0f; w->relief = false; w->semi = false; w->both_sides = false;
    if (o->user) { w->light = &light; draw_user_model(w, m, o->user, o); w->light = NULL; return; }
    tp.focal = w->focal; tp.tolerance = 0.35f * g->coarse; tp.reach = 0.0f; tp.strength = 0.75f;
    tp.depth = s->scene.models == NR_SC_MODELS_SMOOTH ? 4 : 0;
    for (i = 0; i < o->m.nv && i < 256; i++) {
        float v[3], p[3];
        for (j = 0; j < 3; j++) v[j] = o->m.v[i][j];
        turn(m->rot, v, p);
        for (j = 0; j < 3; j++) p[j] += m->pos[j];
        base[i] = nr_tess_vertex(w->k->tess, p);
    }
    for (i = 0; i < o->nf; i++) {
        const mface *q = &o->f[i];
        const nr_game_face *f = &o->m.f[q->face];
        nr_tess_tri in;
        if (near && !near[i]) continue;
        memset(&in, 0, sizeof(in));
        for (k = 0; k < 3; k++) {
            in.id[k] = base[q->v[k]];
            memcpy(w->mn[k], q->n[k], 12);
            turn(m->rot, q->n[k], in.n[k]);
            in.smooth[k] = q->smooth[k];
            if (q->smooth[k]) for (j = 0; j < 2; j++) turn(m->rot, q->en[k][j], in.en[k][j]);
            w->uv[k][0] = f->tex.u[q->corner[k]]; w->uv[k][1] = f->tex.v[q->corner[k]];
            for (j = 0; j < 3; j++) w->col[k][j] = 0.0f;
        }
        memcpy(w->n, in.n, sizeof(w->n));
        if (ghost) { w->light = NULL; w->tex = shine; w->semi = true; nr_tess_run(w->k->tess, &in, &tp, emit, w); w->semi = false; }
        for (k = 0; k < 3; k++) for (j = 0; j < 3; j++) w->col[k][j] = f->rgb[j] * (ghost && f->tex.semi_mode == 2 ? 0.5f : 1.0f);
        w->light = (f->flags & NR_GM_LIT) ? &light : NULL;
        w->tex = o->tex_at + q->face;
        if (!o->veil[q->face]) nr_tess_run(w->k->tess, &in, &tp, emit, w);
        if (f->flags & NR_GM_SEMI) { w->semi = true; nr_tess_run(w->k->tess, &in, &tp, emit, w); w->semi = false; }
        if (bright && (f->flags & NR_GM_SHINE)) draw_shine(w, m, q, f, shine, &in, &tp);
    }
    w->light = NULL;
}

/* ------------------------------------------------------------- frames */

/* world place and mean light of a model, for what is not drawn directly */
static void place_model(nr_rlist *l, const nr_scene_view *v, const nr_scene_model *m, const nr_scene_mesh *mesh, const u8 *ram)
{
    nr_scene_place *o = &l->place[l->nplace++];
    nr_game_light q;
    float up[3] = { 0, 1, 0 }, down[3] = { 0, -1, 0 }, a[3], b[3], p[3];
    int i, j, k;
    o->mesh = mesh; o->obj = m->obj;
    for (i = 0; i < 3; i++) for (j = 0; j < 3; j++) { o->rot[i * 3 + j] = 0; for (k = 0; k < 3; k++) o->rot[i * 3 + j] += v->rot[k * 3 + i] * m->rot[k * 3 + j]; }
    turn_back(v->rot, m->pos, p);
    for (k = 0; k < 3; k++) o->pos[k] = v->cam[k] + (double)(p[k] / UPM);
    for (k = 0; k < 3; k++) o->light[k] = 1.0f;
    if (nr_game_light_get(ram, m->light, &q)) { lit(&q, up, a); lit(&q, down, b); for (k = 0; k < 3; k++) o->light[k] = (a[k] * 0.65f + b[k] * 0.35f) / 128.0f; }
}

/* picture of the reflection over a model, in the executable */
static void shine_record(const nr_scene_geom *g, u8 flags, nr_game_tex *t)
{
    u32 v = nr_rd32(g->ram + ((0x800AF910u + 4u * (flags >> 7)) & 0x1FFFFFu));
    memset(t, 0, sizeof(*t));
    t->tp_x = (u16)((v & 15u) * 64u); t->tp_y = (u16)((v >> 4 & 1u) * 256u); t->semi_mode = (u8)(v >> 5 & 3u); t->mode = (u8)((v >> 7 & 3u) > 2 ? 2 : v >> 7 & 3u);
    t->clut_x = (u16)((v >> 16 & 63u) * 16u); t->clut_y = (u16)(v >> 22 & 511u);
}

static bool same_picture(const nr_rcmd *a, const nr_rcmd *b)
{
    return a->tp_x == b->tp_x && a->tp_y == b->tp_y && a->tp_mode == b->tp_mode && (a->tp_mode == 2 || (a->clut_x == b->clut_x && a->clut_y == b->clut_y));
}

/* Is the triangle a face of the model it was placed with, or the reflection
 * over one? The game places more with a car's transform: explosions, the
 * shield, the glow of the tyres, the shadow. Those are nobody else's to draw.
 * at: the face found last (the next triangle is usually near it). */
static bool on_model(const nr_scene_geom *g, const gmodel *o, const nr_scene_model *m, const nr_rcmd *c, int *at)
{
    const bool body = o && ghost_body(o, m) && (c->flags & RF_SEMI);      /* its picture moves over it from field to field */
    int i, k;
    if (!o || !(c->flags & RF_TEXTURED)) return false;
    /* The bolts and sparks on a car and the plain faces of the shield show the
     * same white texel; the shield is coloured, the bolts are grey. */
    if ((c->flags & RF_SEMI) && c->uv_min_u == c->uv_max_u && c->uv_min_v == c->uv_max_v) {
        for (k = 0; k < 3 && c->v[k].r == c->v[k].g && c->v[k].g == c->v[k].b; k++) { }
        if (k == 3) return false;
    }
    for (i = 0; i < o->m.nf; i++) {
        const nr_rcmd *t = &o->tc[k = (*at + i) % o->m.nf];
        if (same_picture(c, t) && body) return true;
        if (same_picture(c, t) && c->uv_min_u >= t->uv_min_u && c->uv_max_u <= t->uv_max_u && c->uv_min_v >= t->uv_min_v && c->uv_max_v <= t->uv_max_v) { *at = k; return true; }
    }
    if ((c->flags & RF_SEMI) && m->shine) {
        nr_game_tex x;
        nr_rcmd t;
        shine_record(g, m->flags, &x);
        texture_cmd(&x, true, &t);
        /* bolts and sparks on a car are plain texels of the same page */
        return same_picture(c, &t) && c->uv_min_v >= 128;
    }
    return false;
}

static bool have_track(nr_scene_geom *g)
{
    const u32 key = nr_game_track_key(g->ram);
    if (key != g->key) {
        g->key = key;
        drop_track(g);
        g->have = key && build_track(g);
        g->draw_flags = 0xFFFF;
        if (key && !g->have) NR_WARN("render", "the track in memory cannot be read: its geometry stays the console's");
    }
    return g->have;
}

/* The game draws the backdrop first: the sky, mountains, houses of a skyline,
 * small and near to the camera, which nothing but their place in the list
 * tells from the scenery. It ends with the first triangle that has a picture of
 * the track and two corners on vertices of the track. (The corners alone are
 * not enough: near the horizon a small triangle of the backdrop may lie on the
 * pixels of the scenery with all three. Told by what moves with the camera,
 * scene_sort_frame, it was right in most pictures; in the others a house
 * stood before the walls of the road, or the backdrop was missing.) */
void nr_scene_geom_backdrop(nr_scene_geom *g, nr_rlist *l)
{
    u32 i, first[2] = { NONE, NONE };
    int k, j;
    if (!g || !l || !l->nview || !l->sc || !have_track(g)) return;
    for (i = l->scene_from; i < l->scene_end; i++) {
        const nr_rcmd *c = &l->cmd[i];
        const nr_rscene *s = &l->sc[i];
        const nr_scene_view *v;
        int on = 0;
        if (c->type != R_TRI || !(c->flags & RF_PROJECTED_ALL) || (c->flags & RF_SPRITE) || s->view >= l->nview || first[s->view] != NONE) continue;
        if (!(c->flags & RF_TEXTURED) || !(g->ours[page_bit(c) >> 3] >> (page_bit(c) & 7) & 1)) continue;
        v = &l->view[s->view];
        for (k = 0; k < 3; k++) {
            float w[3];
            turn_back(v->rot, s->vp[k], w);
            for (j = 0; j < 3; j++) w[j] += (float)(v->cam[j] * (double)UPM);
            /* places in steps of 16 units, an orientation with 12 bits of fraction */
            on += track_vertex_at(g, w, 48.0f + 0.0008f * sqrtf(dot3(s->vp[k], s->vp[k])));
        }
        if (on >= 2) first[s->view] = i;
    }
    for (i = l->scene_from; i < l->scene_end; i++) {
        nr_rscene *s = &l->sc[i];
        if (l->cmd[i].type != R_TRI || s->view >= l->nview || first[s->view] == NONE || s->obj == NR_SOBJ_EFFECT) continue;      /* a tornado far away comes early too */
        if (i >= first[s->view]) { if (s->obj == NR_SOBJ_SKY) s->obj = NR_SOBJ_WORLD; }
        /* a car far down the road may come before the first of the track */
        else if (!s->model || !(l->cmd[i].flags & RF_TEXTURED)) { s->obj = NR_SOBJ_SKY; s->model = 0; }
        else {
            gmodel *o = s->model <= l->nmodel[s->view] ? model_of(g, l->model[s->view][s->model - 1].model, l->model[s->view][s->model - 1].lod) : NULL;
            int at = 0;
            if (!on_model(g, o, &l->model[s->view][s->model ? s->model - 1 : 0], &l->cmd[i], &at)) { s->obj = NR_SOBJ_SKY; s->model = 0; }
        }
    }
}

/* The console leaves out faces of a car that come too near to the camera.
 * With them the inside of the car would fill the picture whenever the camera
 * of a replay goes through it, so of a model around the camera we draw what
 * the console drew. */
static void mark_shown(nr_scene_geom *g, const nr_rscene *s, int k, const gmodel *o, const nr_scene_model *m, const nr_rcmd *c)
{
    float p[3], best = 1e30f;
    int i, j, hit = -1;
    if (!g->of_near[s->view][k]) return;
    for (j = 0; j < 3; j++) p[j] = (s->vp[0][j] + s->vp[1][j] + s->vp[2][j]) / 3.0f - m->pos[j];
    turn_back(m->rot, p, p);
    for (i = 0; i < o->nf; i++) {
        const mface *q = &o->f[i];
        const nr_rcmd *t = &o->tc[q->face];
        float d = 0.0f;
        if (!same_picture(c, t) || c->uv_min_u < t->uv_min_u || c->uv_max_u > t->uv_max_u || c->uv_min_v < t->uv_min_v || c->uv_max_v > t->uv_max_v) continue;
        for (j = 0; j < 3; j++) { float e = ((float)o->m.v[q->v[0]][j] + (float)o->m.v[q->v[1]][j] + (float)o->m.v[q->v[2]][j]) / 3.0f - p[j]; d += e * e; }
        if (d < best) { best = d; hit = i; }
    }
    if (hit >= 0) g->shown[s->view][k][hit] = 1;
}

/* The console's triangles that ours replace: those of the track, known by
 * their picture and palette, and those of the models drawn (NULL: not read). */
static void hide(nr_scene_geom *g, nr_rlist *l, gmodel *const drawn[2][NR_SCENE_PARTS], gmodel *const of[2][NR_SCENE_PARTS])
{
    int at = 0, k, vi;
    for (vi = 0; vi < l->nview; vi++)
        for (k = 0; k < l->nmodel[vi]; k++) {
            const nr_scene_model *m = &l->model[vi][k];
            g->of_near[vi][k] = drawn[vi][k] && !drawn[vi][k]->user && of[vi][k] == drawn[vi][k] && m->obj >= 0 && sqrtf(dot3(m->pos, m->pos)) < drawn[vi][k]->mesh.radius * UPM + 1700.0f;
            if (g->of_near[vi][k]) memset(g->shown[vi][k], 0, sizeof(g->shown[vi][k]));
        }
    u32 i;
    g->draw_flags = 0; g->texwin = 0;
    for (i = l->scene_from; i < l->scene_end; i++) {
        const nr_rcmd *c = &l->cmd[i];
        nr_rscene *s = &l->sc[i];
        if (c->type != R_TRI || s->view >= l->nview) continue;
        s->ours = false;
        if (s->model && s->model <= l->nmodel[s->view]) {
            k = s->model - 1;
            s->ours = on_model(g, drawn[s->view][k], &l->model[s->view][k], c, &at);
            if (s->ours) mark_shown(g, s, k, drawn[s->view][k], &l->model[s->view][k], c);
        }
        /* a corner of the funnel on the pixel of a puff around it */
        for (k = 0; s->obj == NR_SOBJ_EFFECT && k < l->nmodel[s->view] && !s->ours; k++)
            if (drawn[s->view][k] && ghost_body(drawn[s->view][k], &l->model[s->view][k])) s->ours = on_model(g, drawn[s->view][k], &l->model[s->view][k], c, &at);
        /* A corner on the same pixel as one of something else may have given
         * the triangle a wrong owner. What is solid tells by its picture. */
        if (!s->ours && (c->flags & RF_TEXTURED) && !(c->flags & RF_SPRITE) && s->obj != NR_SOBJ_SKY && (s->obj == NR_SOBJ_WORLD || !(c->flags & RF_SEMI)))
            s->ours = (g->ours[page_bit(c) >> 3] >> (page_bit(c) & 7) & 1) != 0;
        if (!s->ours && (s->model == NR_SCENE_SOME_MODEL || !(c->flags & (RF_SEMI | RF_SPRITE))) && s->obj != NR_SOBJ_SKY)
            for (k = 0; k < l->nmodel[s->view] && !s->ours; k++) {
                s->ours = on_model(g, drawn[s->view][k], &l->model[s->view][k], c, &at);
                if (s->ours) mark_shown(g, s, k, drawn[s->view][k], &l->model[s->view][k], c);
            }
        if (s->ours) { g->draw_flags = c->flags & (RF_DITHER | RF_SET_MASK); g->texwin = c->texwin; }
    }
}

/* Textures of the track for the renderer; made again when the game changes
 * its records (animated pictures) or its way of drawing. */
static void refresh_textures(nr_scene_geom *g, bool all)
{
    u32 i, n = g->t.nregions;
    int m;
    for (m = 0; m < NR_GD_LEVELS; m++) {
        const u8 *now = g->ram + (g->t.regions[m] & 0x1FFFFFu);
        u8 *old = g->tables + (size_t)m * n * 12;
        if (!all && memcmp(now, old, n * 12) == 0) continue;
        for (i = 0; i < n; i++) {
            nr_rcmd *c = &g->xt[1 + (i * NR_GD_LEVELS + (u32)m) * 2];
            nr_game_tex x;
            if (!all && memcmp(now + i * 12, old + i * 12, 12) == 0) continue;
            if (!nr_game_track_tex(g->ram, &g->t, m, i, &x)) continue;
            texture_cmd(&x, true, &c[0]);
            g->ours[page_bit(&c[0]) >> 3] |= (u8)(1u << (page_bit(&c[0]) & 7));
            c[0].flags = (u16)(c[0].flags | g->draw_flags);
            c[0].texwin = g->texwin;
            c[1] = c[0];
            /* in both only the marked texels are blended (gpu_replay.h, pass) */
            c[1].flags |= RF_SEMI;
        }
        memcpy(old, now, n * 12);
    }
    memset(&g->xt[0], 0, sizeof(g->xt[0]));
    g->xt[0].type = R_TRI;
    g->xt[0].flags = (u16)(RF_GOURAUD | RF_PRECISE | RF_PROJECTED | RF_PROJECTED_ALL | g->draw_flags);
}

/* textures of the models of a frame, after those of the track */
static bool model_textures(nr_scene_geom *g, gmodel *o)
{
    u32 need = g->nxt + (u32)o->ntc + 1;
    int i;
    if (need > g->xt_cap) {
        nr_rcmd *p = (nr_rcmd *)realloc(g->xt, sizeof(nr_rcmd) * need * 2);
        u8 *q = (u8 *)realloc(g->xt_used, need * 2);
        if (p) g->xt = p;
        if (q) g->xt_used = q;
        if (!p || !q) return false;
        memset(g->xt_used + g->nxt, 0, need * 2 - g->nxt);
        g->xt_cap = need * 2;
    }
    o->tex_at = g->nxt;
    memcpy(g->xt + g->nxt, o->tc, sizeof(nr_rcmd) * (size_t)o->ntc);
    for (i = 0; i < o->ntc; i++) {
        nr_rcmd *c = &g->xt[g->nxt + (u32)i];
        c->flags = (u16)(c->flags | g->draw_flags);
        c->texwin = c->rep ? 0 : g->texwin;
        if (nr_texrep_active() && !c->rep) nr_texrep_resolve(g->vram, c);
    }
    g->nxt = need;
    return true;
}

/* what a ghost_body covers with, half and half; it has no reflection */
static void body_texture(nr_scene_geom *g, const gmodel *o)
{
    nr_rcmd *c = &g->xt[o->tex_at + (u32)o->ntc];
    memset(c, 0, sizeof(*c));
    c->type = R_TRI;
    c->flags = (u16)(g->draw_flags | RF_GOURAUD | RF_PRECISE | RF_PROJECTED | RF_PROJECTED_ALL | RF_SEMI);
}

/* the reflection a model is drawn with; the entry after its textures */
static void shine_texture(nr_scene_geom *g, const nr_scene_model *m, const gmodel *o)
{
    nr_rcmd *c = &g->xt[o->tex_at + (u32)o->ntc];
    nr_game_tex t;
    shine_record(g, m->flags, &t);
    texture_cmd(&t, true, c);
    c->uv_min_u = (m->flags & 0x80) ? 128 : 0; c->uv_max_u = (s16)(c->uv_min_u + 127); c->uv_min_v = 128; c->uv_max_v = 255;
    c->flags = (u16)(c->flags | g->draw_flags | RF_SEMI);
}

/* the work of a frame, handed out in pieces */
typedef struct {
    nr_scene_geom *g;
    const nr_rlist *l;
    const nr_gfx_settings *s;
    painter p;
    u32 item[NR_GD_VIS_STEP + NR_SCENE_PARTS];     /* stretch | shown << 16, or model | 1 << 31 */
    gmodel **of;
    int n;
} frame_work;

static void piece(void *ctx, int job)
{
    frame_work *q = (frame_work *)ctx;
    worker *k = &q->g->w[job];
    painter w = q->p;
    int i;
    w.k = k;
    nr_tess_begin(k->tess);
    if (++k->stamp == 0) { memset(k->vstamp, 0, sizeof(u32) * q->g->t.nv); k->stamp = 1; }
    for (i = job; i < q->n; i += q->g->jobs) {
        u32 it = q->item[i];
        if (it >> 31) draw_model(&w, &q->l->model[w.view][it & 0xFFu], q->of[it & 0xFFu], q->s);
        else draw_stretch(&w, it & 0xFFFFu, (it >> 16) != 0, q->s);
    }
    if (q->s->scene.decals) draw_marks(&w, q->s, job, q->g->jobs);
}

/* the light baked for the corners that had none */
static void ask_light(nr_scene_geom *g)
{
    int i, j, k;
    for (i = 0; i < g->jobs; i++) {
        worker *w = &g->w[i];
        for (j = 0; j < w->asks; j++) {
            u32 n = w->ask[j];
            const tface *f = &g->tf[n];
            for (k = 0; k < 3; k++) {
                double p[3];
                float v;
                int m;
                if (g->sky[n][k]) continue;
                for (m = 0; m < 3; m++) p[m] = (double)(g->wp[f->w[k]][m] / UPM);
                v = g->light(g->light_user, p, f->n[k]);
                if (v >= 0.0f) g->sky[n][k] = (u8)(1.5f + 254.0f * (v > 1.0f ? 1.0f : v));
            }
        }
        w->asks = 0;
    }
}

typedef struct { nr_scene_geom *g; nr_xtri *out; u32 at[MAX_JOBS][2]; } gather;
static void collect(void *ctx, int i)
{
    gather *q = (gather *)ctx;
    worker *w = &q->g->w[i / 2];
    if (w->n[i & 1]) memcpy(q->out + q->at[i / 2][i & 1], w->x[i & 1], sizeof(nr_xtri) * w->n[i & 1]);
    w->n[i & 1] = 0;
}

static void setup_view(nr_scene_geom *g, const nr_rlist *l, int vi, const nr_gfx_settings *s, painter *w)
{
    const nr_scene_view *v = &l->view[vi];
    int k;
    memset(w, 0, sizeof(*w));
    w->g = g; w->l = l; w->k = &g->w[0]; w->v = v; w->view = vi;
    w->side = det(v->rot) < 0.0f ? 1.0f : -1.0f;
    for (k = 0; k < 3; k++) { w->cam[k] = (float)(v->cam[k] * (double)UPM); w->wrap[k] = v->cam[k] - floor(v->cam[k] / NOISE_WRAP) * NOISE_WRAP; }
    w->x0 = ((float)v->clip[0] - 1.0f - v->centre[0]) / v->focal[0]; w->x1 = ((float)v->clip[2] + 2.0f - v->centre[0]) / v->focal[0];
    w->y0 = ((float)v->clip[1] - 1.0f - v->centre[1]) / v->focal[1]; w->y1 = ((float)v->clip[3] + 2.0f - v->centre[1]) / v->focal[1];
    w->focal = v->focal[1] * (float)(s->internal_scale < 1 ? 1 : s->internal_scale);
}

void nr_scene_geom_frame(nr_scene_geom *g, nr_rlist *l, const nr_gfx_settings *s)
{
    const nr_scene_settings *c = &s->scene;
    gmodel *of[2][NR_SCENE_PARTS], *drawn[2][NR_SCENE_PARTS];     /* what we draw; what the game drew */
    bool ok[2][NR_SCENE_PARTS];
    bool draw = nr_scene_wants_geometry(c) || nr_user_models_active();
    u32 i;
    int vi, k, m;
    u64 t0 = nr_time_ns();
    if (!g || !l || !l->nview || !l->sc) return;
    g->count++;
    l->pool = g->pool;
    if (!have_track(g)) return;
    for (i = 0; i < 256; i++) nr_game_track_colour(g->ram, &g->t, (u8)i, g->col[i]);
    l->track = &g->mesh;
    memset(ok, 0, sizeof(ok));
    memset(drawn, 0, sizeof(drawn));
    for (vi = 0; vi < l->nview; vi++)
        for (k = 0; k < l->nmodel[vi]; k++) {
            of[vi][k] = drawn[vi][k] = model_of(g, l->model[vi][k].model, l->model[vi][k].lod);
            /* the prizes on the road: rings of light the console draws well */
            if (of[vi][k] && !of[vi][k]->m.nn && !ghost_body(of[vi][k], &l->model[vi][k])) of[vi][k] = drawn[vi][k] = NULL;
            ok[vi][k] = of[vi][k] != NULL;
            if (ok[vi][k] && (c->models != NR_SC_MODELS_ORIGINAL || nr_user_models_active())) of[vi][k] = best_model(g, &l->model[vi][k], of[vi][k]);
        }
    if (draw) for (vi = 0; vi < l->nview; vi++) add_wheels(g, l, vi, of[vi], drawn[vi], ok[vi]);
    if (c->decals >= NR_SC_DECALS_FULL && !g->wears_made) make_wear(g);
    if (draw) {
        u16 df = g->draw_flags;
        u32 tw = g->texwin;
        hide(g, l, (gmodel *const (*)[NR_SCENE_PARTS])drawn, (gmodel *const (*)[NR_SCENE_PARTS])of);
        refresh_textures(g, df != g->draw_flags || tw != g->texwin);
        g->nxt = 1 + g->t.nregions * NR_GD_LEVELS * 2;
        g->decal_tex = g->nxt;
        if (c->decals && g->nxt + 1 + NR_WEAR_COUNT <= g->xt_cap) {
            /* blend mode 2 of the console: the picture less the mark */
            for (k = 0; k <= NR_WEAR_COUNT; k++) {
                nr_rcmd *o = &g->xt[g->nxt++];
                memset(o, 0, sizeof(*o));
                o->type = R_TRI; o->semi_mode = 2;
                o->flags = RF_GOURAUD | RF_PRECISE | RF_PROJECTED | RF_PROJECTED_ALL | RF_SEMI | (k ? RF_TEXTURED : 0);
                if (k) { o->rep = g->wear_pic[k - 1]; o->rep_w = o->rep_h = 256; o->uv_max_u = o->uv_max_v = 256; }
            }
        }
    }
    g->time += 1.0 / 30.0;
    for (vi = 0; vi < l->nview; vi++) {
        nr_scene_view *v = &l->view[vi];
        frame_work q;
        gather co;
        u32 solid = 0, semi = 0;
        int pl = v->player & 1;
        q.g = g; q.l = l; q.s = s; q.of = of[vi]; q.n = 0;
        /* The console rounds the camera to 16 units, up to 2.4 cm, before it
         * places the world, but not before it places the cars: the road
         * trembles under them, by several pixels in a large picture. Ours is
         * drawn from where the camera is. */
        if (draw) memcpy(v->cam, v->eye, sizeof(v->cam));
        setup_view(g, l, vi, s, &q.p);
        nr_tess_begin(g->w[0].tess);
        if (++g->w[0].stamp == 0) { memset(g->w[0].vstamp, 0, sizeof(u32) * g->t.nv); g->w[0].stamp = 1; }
        learn_road(g, v);
        if (c->decals && vi == 0) leave_marks(g, v);
        g->seen_at[pl] ^= 1;
        for (i = 0; i < NR_GD_VIS_STEP; i++) g->seen[pl][g->seen_at[pl]][i] = i < g->t.nseg ? g->ram[(NR_GD_VISIBLE + (u32)pl * NR_GD_VIS_STEP + i) & 0x1FFFFFu] : 0;
        find_wheels(l, vi);
        for (k = 0; draw && k < l->nmodel[vi]; k++) {
            nr_scene_model *o = &l->model[vi][k], was = *o;
            nr_scene_obj *b;
            int n;
            if (!ok[vi][k]) continue;
            if (ghost_body(of[vi][k], o)) { o->part_of = -1; continue; }      /* it carries the cars, it is not on one */
            if (o->part_of >= 0) continue;
            settle(&q.p, o, s);
            if (o->obj < 0) continue;
            /* the motion of the picture follows what is drawn, and so do the wheels */
            b = &l->view[vi].obj[o->obj];
            memcpy(b->vrot, o->rot, sizeof(b->vrot));
            for (m = 0; m < 3; m++) b->vpos[m] = o->pos[m] / UPM;
            for (m = 0; m < l->nmodel[vi]; m++) {
                nr_scene_model *t = &l->model[vi][m];
                float r[9], x[3], y[3];
                if (t->part_of != o->obj) continue;
                for (n = 0; n < 3; n++) x[n] = t->pos[n] - was.pos[n];
                turn_back(was.rot, x, y);
                turn(o->rot, y, x);
                for (n = 0; n < 3; n++) t->pos[n] = o->pos[n] + x[n];
                for (n = 0; n < 3; n++) {
                    float c[3], e[3];
                    int j;
                    for (j = 0; j < 3; j++) c[j] = t->rot[j * 3 + n];
                    turn_back(was.rot, c, e);
                    turn(o->rot, e, c);
                    for (j = 0; j < 3; j++) r[j * 3 + n] = c[j];
                }
                memcpy(t->rot, r, sizeof(r));
            }
        }
        for (k = 0; k < l->nmodel[vi]; k++) {
            nr_scene_model *o = &l->model[vi][k];
            if (!ok[vi][k]) continue;
            if (ghost_body(of[vi][k], o)) {
                /* drawn, but nothing that throws a shadow or shows in a mirror */
                if (draw && model_textures(g, of[vi][k])) { body_texture(g, of[vi][k]); q.item[q.n++] = (u32)k | 1u << 31; }
                continue;
            }
            if (l->nplace < NR_SCENE_PARTS) {
                for (m = 0; vi > 0 && m < l->nmodel[0]; m++) if (l->model[0][m].at == o->at) break;
                if (vi == 0 || m == l->nmodel[0]) place_model(l, v, o, &of[vi][k]->mesh, g->ram);
            }
            if (draw && model_textures(g, of[vi][k])) { shine_texture(g, o, of[vi][k]); q.item[q.n++] = (u32)k | 1u << 31; }
        }
        if (!draw) continue;
        for (i = 0; i < g->t.nseg && i < NR_GD_VIS_STEP; i++) {
            bool shown;
            if (stretch_seen(&q.p, i, reach_of(c), &shown)) q.item[q.n++] = i | (shown ? 1u << 16 : 0u);
        }
        nr_pool_run(g->pool, g->jobs, piece, &q);
        if (g->light && c->baked_light) ask_light(g);
        /* the pieces together: solid ones first */
        co.g = g;
        for (k = 0; k < g->jobs; k++) { co.at[k][0] = l->nx + solid; solid += g->w[k].n[0]; }
        for (k = 0; k < g->jobs; k++) { co.at[k][1] = l->nx + solid + semi; semi += g->w[k].n[1]; }
        if (!nr_rlist_room_x(l, l->nx + solid + semi)) { for (k = 0; k < g->jobs; k++) g->w[k].n[0] = g->w[k].n[1] = 0; solid = semi = 0; }
        co.out = l->x;
        nr_pool_run(g->pool, g->jobs * 2, collect, &co);
        l->x_from[vi][0] = l->nx; l->x_from[vi][1] = l->nx + solid; l->x_from[vi][2] = l->nx += solid + semi;
    }
    if (draw) {
        if (nr_texrep_active())
            for (i = 1; i < 1 + g->t.nregions * NR_GD_LEVELS * 2; i++) if (g->xt_used[i]) nr_texrep_resolve(g->vram, &g->xt[i]);
        memset(g->xt_used, 0, g->xt_cap);
        l->xt = g->xt;
    }
    l->depth = draw;
    g->tris += l->nx;
    g->ns += nr_time_ns() - t0;
    /* more triangles than wanted: coarser from the next frame on */
    if (l->nx > WANT_TRIS) g->coarse = fminf(g->coarse * 1.08f, 6.0f);
    else if (l->nx < WANT_TRIS * 3 / 4) g->coarse = fmaxf(g->coarse / 1.03f, 1.0f);
}
