/* Tests of the geometry of the scene effects without a GPU or the game: the
 * reader of the game's data in RAM (with a small made-up track and model),
 * curved patches, the tree for the rays, models of the user's own, and a
 * whole frame built from them. */
#include "app/gamescene.h"
#include "app/gamestate.h"
#include "app/scene_geom.h"
#include "mods/models.h"
#include "render/rtgeo.h"
#include "render/tess.h"
#include "render/texrep.h"
#include "render/wear.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks, g_failed;
#define CHECK(c) do { g_checks++; if (!(c)) { g_failed++; fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static u32 g_seed = 777;
static u32 rnd(void) { g_seed ^= g_seed << 13; g_seed ^= g_seed >> 17; g_seed ^= g_seed << 5; return g_seed; }
static float rf(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFFu) / 65535.0f; }

/* ------------------------------------------------------------- a made-up game */

static void w32(u8 *ram, u32 a, u32 v) { a &= 0x1FFFFF; ram[a] = (u8)v; ram[a + 1] = (u8)(v >> 8); ram[a + 2] = (u8)(v >> 16); ram[a + 3] = (u8)(v >> 24); }
static void w16(u8 *ram, u32 a, u32 v) { a &= 0x1FFFFF; ram[a] = (u8)v; ram[a + 1] = (u8)(v >> 8); }

#define TRACK 0x80100000u
#define SEGS 3
#define GRID 5       /* vertices per side of a stretch */
#define MODEL 0x80140000u
#define CAR 0x800C0000u
#define WORK 0x80150000u
#define LIGHT 0x80151000u

/* gentle hills, higher along z; world units / 16 / 4 as stored */
static u32 height(u32 x, u32 z) { return 200u + (u32)(12.0 * sin(x * 0.9) + 14.0 * cos(z * 0.5)); }

static void make_game(u8 *ram)
{
    u32 s, i, j, at = TRACK + 0x1000, reg = TRACK + 0x400, col = TRACK + 0x800;
    memset(ram, 0, 0x200000);
    w32(ram, NR_GD_TRACK, TRACK);
    w32(ram, TRACK, col);
    for (i = 0; i < 4; i++) w32(ram, TRACK + 4 + 4 * i, reg + i * 24);
    w16(ram, TRACK + 0x20, SEGS);
    for (i = 0; i < 256; i++) w32(ram, col + 4 * i, 0x808080u);
    for (i = 0; i < 4; i++)
        for (j = 0; j < 2; j++) {
            /* 4-bit pages 8 and 9, palette 0,480 + j; sizes 64, 32, 16, 8 */
            u32 r = reg + i * 24 + j * 12, e = (64u >> i) - 1u;
            w32(ram, r, 0u | (u32)((480u + j) << 6) << 16);
            w32(ram, r + 4, e | (8u + j) << 16);
            w32(ram, r + 8, (e | e << 8) | (e << 8) << 16);
        }
    for (s = 0; s < SEGS; s++) {
        u32 seg = at, v = seg + 0x80, f = v + GRID * GRID * 4, e, n = 0;
        w32(ram, TRACK + 0x3C + 4 * s, seg);
        w32(ram, seg, v); w32(ram, seg + 4, f);
        w32(ram, seg + 8, 1000); w32(ram, seg + 12, 500); w32(ram, seg + 16, 2000 + s * 4 * 40 * (GRID - 1));
        ram[(seg + 0x21) & 0x1FFFFF] = GRID * GRID;
        for (j = 0; j < GRID; j++) for (i = 0; i < GRID; i++) w32(ram, v + 4 * (j * GRID + i), height(i, j + s * (GRID - 1)) | (j * 40u) << 10 | (i * 40u) << 21);
        for (j = 0; j + 1 < GRID; j++) for (i = 0; i + 1 < GRID; i++) {
            /* anticlockwise from above in the game's sense: ny > 0 */
            u32 a = f + 10 * n++;
            ram[a & 0x1FFFFF] = (u8)(j * GRID + i); ram[(a + 1) & 0x1FFFFF] = (u8)((j + 1) * GRID + i);
            ram[(a + 2) & 0x1FFFFF] = (u8)((j + 1) * GRID + i + 1); ram[(a + 3) & 0x1FFFFF] = (u8)(j * GRID + i + 1);
            ram[(a + 4) & 0x1FFFFF] = 1; ram[(a + 5) & 0x1FFFFF] = 2; ram[(a + 6) & 0x1FFFFF] = 3; ram[(a + 7) & 0x1FFFFF] = 4;
            w16(ram, a + 8, i == 0 ? 1 : 0);
        }
        ram[(seg + 0x22) & 0x1FFFFF] = (u8)n;
        e = (f + n * 10 + 3) & ~3u;
        w32(ram, seg + 0x40, e);
        ram[(NR_GD_VISIBLE + s) & 0x1FFFFF] = s < 2 ? 0xC0 : 0;
        at = e + n * 2 + 8;
        at = (at + 63) & ~63u;
    }
    /* a box as a model: 8 vertices, 6 quads, gouraud */
    {
        static const s8 c[8][3] = { { -1, -1, -1 }, { 1, -1, -1 }, { 1, 1, -1 }, { -1, 1, -1 }, { -1, -1, 1 }, { 1, -1, 1 }, { 1, 1, 1 }, { -1, 1, 1 } };
        static const u8 q[6][4] = { { 0, 1, 2, 3 }, { 5, 4, 7, 6 }, { 4, 0, 3, 7 }, { 1, 5, 6, 2 }, { 3, 2, 6, 7 }, { 4, 5, 1, 0 } };
        u32 vt = MODEL + 0x100, nt = MODEL + 0x140, vl = MODEL + 0x200, nl = MODEL + 0x300, fl = MODEL + 0x400;
        w32(ram, MODEL + 0x0C, 1);
        w32(ram, MODEL + 0x1C, vt); w32(ram, MODEL + 0x20, nt); w32(ram, MODEL + 0x24, fl);
        w32(ram, vt, 1); w32(ram, vt + 4, vl); w32(ram, nt, 1); w32(ram, nt + 4, nl);
        w32(ram, vl, 8); w32(ram, nl, 8); w32(ram, fl, 6);
        for (i = 0; i < 8; i++) for (j = 0; j < 3; j++) {
            w16(ram, vl + 4 + 8 * i + 2 * j, (u16)(s16)(c[i][j] * (j == 2 ? 1700 : 600)));
            w16(ram, nl + 4 + 8 * i + 2 * j, (u16)(s16)(c[i][j] * 2365));
        }
        for (i = 0; i < 6; i++) {
            u32 a = fl + 4 + 24 * i;
            w32(ram, a, 0x0002043Cu); w32(ram, a + 4, (u32)(490u << 6) << 16); w32(ram, a + 8, 31u | 10u << 16); w32(ram, a + 12, 0x1F001F1Fu);
            for (j = 0; j < 4; j++) { ram[(a + 16 + j) & 0x1FFFFF] = q[i][j]; ram[(a + 20 + j) & 0x1FFFFF] = q[i][j]; }
        }
    }
    /* a race object that is a car, its model record inside it, and the lists */
    w32(ram, NR_GS_OBJ_COUNT, 1);
    w32(ram, NR_GS_OBJ_LIST, CAR);
    ram[(CAR + 0x22) & 0x1FFFFF] = 0x01;
    w32(ram, CAR + 0x0C, 0x14);
    for (i = 0; i < 3; i++) w32(ram, CAR + NR_GS_OBJ_MATRIX + 16 * i, 0x10000);
    w32(ram, NR_GD_WORK, WORK);
    w16(ram, WORK + NR_GD_MODELS, 1);
    w32(ram, WORK + NR_GD_MODELS + 4, CAR + 0x30);
    w32(ram, LIGHT + 0x2C, 0x808080);
    for (i = 0; i < 3; i++) w16(ram, LIGHT + 0x26 + 2 * i, 0x1000);
}

static void test_reader(void)
{
    u8 *ram = (u8 *)malloc(0x200000), *bad = (u8 *)malloc(0x200000);
    nr_game_track t;
    nr_game_model m;
    nr_game_tex x;
    u32 i, k;
    make_game(ram);
    CHECK(nr_game_track_key(ram) != 0);
    CHECK(nr_game_track_read(ram, &t) && t.nseg == SEGS && t.nv == SEGS * GRID * GRID && t.ntri == SEGS * 2 * (GRID - 1) * (GRID - 1) && t.nregions == 2);
    CHECK(t.v[0][0] == 16000.0f && t.v[0][1] == (500.0f + 4.0f * (float)height(0, 0)) * 16.0f && t.v[1][0] == 16000.0f + 40 * 64);
    for (i = 0; i < t.ntri; i++) {
        /* every face looks up */
        const float *a = t.v[t.tri[i].v[0]], *b = t.v[t.tri[i].v[1]], *c = t.v[t.tri[i].v[2]];
        CHECK((b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]) > 0.0f);
    }
    CHECK(nr_game_track_tex(ram, &t, 1, 1, &x) && x.tp_x == 9 * 64 && x.clut_y == 481 && x.u[1] == 31 && !nr_game_track_tex(ram, &t, 0, 2, &x));
    CHECK(nr_game_model_read(ram, MODEL, 0, &m) && m.nv == 8 && m.nf == 6 && (m.f[0].flags & (NR_GM_QUAD | NR_GM_GOURAUD)) == (NR_GM_QUAD | NR_GM_GOURAUD));
    k = m.id;
    nr_game_model_free(&m);
    /* where the game puts the textures does not change the model's identity */
    w32(ram, MODEL + 0x404 + 4, 7u << 16);
    CHECK(nr_game_model_read(ram, MODEL, 0, &m) && m.id == k);
    nr_game_model_free(&m);
    /* the shield: the game marks the faces as blended; the same model, another look */
    k = nr_game_model_sig(ram, MODEL, 0);
    CHECK(k && k == nr_game_model_sig(ram, MODEL, 0) && !nr_game_model_sig(ram, MODEL, 1) && !nr_game_model_sig(ram, 0x12345678u, 0));
    {
        u32 id;
        CHECK(nr_game_model_read(ram, MODEL, 0, &m) && !(m.f[1].flags & NR_GM_SEMI));
        id = m.id;
        nr_game_model_free(&m);
        w32(ram, MODEL + 0x404 + 24, 0x0002043Eu);
        CHECK(nr_game_model_read(ram, MODEL, 0, &m) && (m.f[1].flags & NR_GM_SEMI) && !(m.f[0].flags & NR_GM_SEMI) && m.id == id);
        nr_game_model_free(&m);
        CHECK(nr_game_model_sig(ram, MODEL, 0) != k);
        w32(ram, MODEL + 0x404 + 24, 0x0002043Cu);
        CHECK(nr_game_model_sig(ram, MODEL, 0) == k);
        /* the funnel of the tornado: no light, so no normals; with light they are needed */
        w32(ram, MODEL + 0x300, 0);
        CHECK(!nr_game_model_read(ram, MODEL, 0, &m));
        for (i = 0; i < 6; i++) w32(ram, MODEL + 0x404 + 24 * (u32)i, 0x0000042Eu);
        CHECK(nr_game_model_read(ram, MODEL, 0, &m) && m.nv == 8 && m.nn == 0 && m.nf == 6 && (m.f[0].flags & NR_GM_SEMI) && nr_game_model_sig(ram, MODEL, 0));
        nr_game_model_free(&m);
        for (i = 0; i < 6; i++) w32(ram, MODEL + 0x404 + 24 * (u32)i, 0x0002043Cu);
        w32(ram, MODEL + 0x300, 8);
        CHECK(nr_game_model_sig(ram, MODEL, 0) == k);
    }
    CHECK(!nr_game_model_read(ram, MODEL, 1, &m) && !nr_game_model_read(ram, 0x12345678u, 0, &m) && !nr_game_model_read(ram, 0x801FFFF0u, 0, &m));
    nr_game_track_free(&t);
    /* damaged memory: refused or read, never outside of it */
    for (i = 0; i < 4000; i++) {
        u32 n = 1 + rnd() % 3;
        memcpy(bad, ram, 0x200000);
        while (n--) {
            static const u32 base[5] = { NR_GD_TRACK, TRACK, TRACK + 0x1000, MODEL, NR_GD_WORK };
            u32 a = base[rnd() % 5] + (rnd() % 0x500 & ~3u);
            w32(bad, a, (rnd() & 1) ? rnd() : 0x80000000u + (rnd() & 0x3FFFFFu));
        }
        if (nr_game_track_read(bad, &t)) nr_game_track_free(&t);
        if (nr_game_model_read(bad, MODEL, 0, &m)) nr_game_model_free(&m);
        nr_game_model_sig(bad, MODEL, (int)(rnd() % 4));
        for (k = 0; (int)k < nr_game_instances(bad) && k < 3; k++) { nr_game_instance g; nr_game_light l; if (nr_game_instance_get(bad, (int)k, &g)) nr_game_light_get(bad, g.light, &l); }
    }
    free(ram); free(bad);
}

/* ------------------------------------------------------------- patches */

typedef struct { u32 a, b; int n; } edge;
static edge g_e[200000];
static int g_ne, g_nt;
static void on_tri(void *user, const u32 id[3], const float b[3][3])
{
    int k, i;
    (void)user;
    g_nt++;
    for (k = 0; k < 3; k++) {
        u32 p = id[k], q = id[(k + 1) % 3];
        CHECK(p != q && fabsf(b[k][0] + b[k][1] + b[k][2] - 1.0f) < 1e-5f);
        for (i = 0; i < g_ne; i++) if (g_e[i].a == q && g_e[i].b == p) { g_e[i].n++; break; }
        if (i == g_ne && g_ne < 200000) { g_e[g_ne].a = p; g_e[g_ne].b = q; g_e[g_ne++].n = 1; }
    }
}

/* the relief grows out of the flat ground while the camera comes nearer: a
 * new vertex that appeared in its place would make the ground jump */
static float g_off;
static const nr_tess *g_tess;
static void on_height(void *user, const u32 id[3], const float b[3][3])
{
    int k;
    (void)user; (void)b;
    g_nt++;
    for (k = 0; k < 3; k++) g_off = fmaxf(g_off, fabsf(nr_tess_pos(g_tess, id[k])[1] - 900.0f));
}
static void test_growth(void)
{
    static const float at[3][3] = { { -2500, 900, 9000 }, { 2500, 900, 9000 }, { 0, 900, 13000 } }, up[3] = { 0, -1, 0 };
    nr_tess *t = nr_tess_new();
    nr_tess_params p;
    float last = 0.0f, most = 0.0f;
    int i, k, cut = 0;
    g_tess = t;
    p.tolerance = 0.45f; p.reach = 60000.0f; p.strength = 1.0f; p.depth = 5;
    for (i = 0; i < 400; i++) {
        nr_tess_tri in;
        memset(&in, 0, sizeof(in));
        p.focal = 5.0f * powf(1.02f, (float)i);
        nr_tess_begin(t);
        for (k = 0; k < 3; k++) {
            in.id[k] = nr_tess_vertex(t, at[k]);
            memcpy(in.n[k], up, 12); memcpy(in.rn[k], up, 12);
            in.relief[k] = 70.0f;
            in.w[k][0] = at[k][0] / 675.0f; in.w[k][1] = 3.3f; in.w[k][2] = at[k][2] / 675.0f;
        }
        g_nt = 0; g_off = 0.0f;
        nr_tess_run(t, &in, &p, on_height, NULL);
        if (g_nt > 1 && !cut) { cut = 1; CHECK(g_off < 6.0f); }
        CHECK(fabsf(g_off - last) < 8.0f);
        last = g_off;
        most = fmaxf(most, g_off);
    }
    CHECK(cut && most > 20.0f);
    nr_tess_free(t);
}

static void test_patches(void)
{
    nr_tess *t = nr_tess_new();
    nr_tess_params p;
    float g[3], h[3], q[3], a, b;
    int round, k, j, i;
    /* the slope of the noise is its derivative */
    for (i = 0; i < 300; i++) {
        for (k = 0; k < 3; k++) q[k] = rf(-40, 40);
        a = nr_tess_noise(q, g);
        CHECK(a >= -1.0f && a <= 1.0f);
        for (k = 0; k < 3; k++) {
            memcpy(h, q, 12);
            h[k] += 0.004f; a = nr_tess_noise(h, NULL);
            h[k] -= 0.008f; b = nr_tess_noise(h, NULL);
            CHECK(fabsf((a - b) / 0.008f - g[k]) < 0.12f);
        }
    }
    p.tolerance = 0.4f; p.reach = 60000.0f; p.strength = 1.0f; p.depth = 5;
    for (round = 0; round < 40; round++) {
        /* a fan of triangles around a point, normals of a bumpy hill: every
         * edge inside it must be used once by each side */
        u32 id[8];
        float pos[8][3], nor[8][3], rel[8];
        int open = 0;
        p.focal = rf(200, 2500);
        nr_tess_begin(t);
        for (k = 0; k < 7; k++) {
            float an = (float)k * 1.0472f, r = k == 6 ? 0.0f : rf(1500, 6000);
            pos[k][0] = cosf(an) * r; pos[k][1] = rf(-500, 500) + 900.0f; pos[k][2] = sinf(an) * r + rf(3000, 9000) * 0.0f + 9000.0f;
            nor[k][0] = rf(-0.4f, 0.4f); nor[k][1] = -1.0f; nor[k][2] = rf(-0.4f, 0.4f);
            a = sqrtf(nor[k][0] * nor[k][0] + 1.0f + nor[k][2] * nor[k][2]);
            for (j = 0; j < 3; j++) nor[k][j] /= a;
            rel[k] = (round & 1) ? rf(0, 70) : 0.0f;
            id[k] = nr_tess_vertex(t, pos[k]);
        }
        g_ne = g_nt = 0;
        for (k = 0; k < 6; k++) {
            nr_tess_tri in;
            int c[3];
            c[0] = 6; c[1] = k; c[2] = (k + 1) % 6;
            for (j = 0; j < 3; j++) {
                int n1 = c[(j + 1) % 3];
                in.id[j] = id[c[j]];
                memcpy(in.n[j], nor[c[j]], 12); memcpy(in.rn[j], nor[c[j]], 12);
                /* the rim of some fans is straight, with rubbish in its normals */
                in.smooth[j] = !(j == 1 && (k & 1));
                if (in.smooth[j]) { memcpy(in.en[j][0], nor[c[j]], 12); memcpy(in.en[j][1], nor[n1], 12); }
                else for (i = 0; i < 3; i++) in.en[j][0][i] = in.en[j][1][i] = (float)log(-1.0);
                in.relief[j] = rel[c[j]];
                for (i = 0; i < 3; i++) in.w[j][i] = pos[c[j]][i] / 675.0f;
            }
            nr_tess_run(t, &in, &p, on_tri, NULL);
        }
        for (i = 0; i < g_ne; i++) {
            const float *u = nr_tess_pos(t, g_e[i].a);
            CHECK(g_e[i].n <= 2 && u[0] == u[0] && u[1] == u[1] && u[2] == u[2]);
            if (g_e[i].n == 1) open++;
        }
        CHECK(g_nt > 6 && open >= 6);
        /* the open edges are the rim: as many as the rim was cut into */
        {
            int rim = 0;
            for (i = 0; i < g_ne; i++) if (g_e[i].n == 1) {
                const float *u = nr_tess_pos(t, g_e[i].a), *v = nr_tess_pos(t, g_e[i].b);
                float mx = (u[0] + v[0]) * 0.5f, mz = (u[2] + v[2]) * 0.5f - 9000.0f;
                if (sqrtf(mx * mx + mz * mz) > 900.0f) rim++;
            }
            CHECK(rim == open);
        }
    }
    nr_tess_free(t);
}

/* ------------------------------------------------------------- rays */

static float brute(const nr_scene_mesh *m, const float *o, const float *d, float tmax)
{
    float best = -1.0f;
    u32 i;
    for (i = 0; i < m->nf; i++) {
        const float *a = m->v[m->f[i].v[0]], *b = m->v[m->f[i].v[1]], *c = m->v[m->f[i].v[2]];
        float e1[3], e2[3], p[3], t[3], q[3], det, u, v, r;
        int k;
        for (k = 0; k < 3; k++) { e1[k] = b[k] - a[k]; e2[k] = c[k] - a[k]; t[k] = o[k] - a[k]; }
        p[0] = d[1] * e2[2] - d[2] * e2[1]; p[1] = d[2] * e2[0] - d[0] * e2[2]; p[2] = d[0] * e2[1] - d[1] * e2[0];
        det = e1[0] * p[0] + e1[1] * p[1] + e1[2] * p[2];
        if (fabsf(det) < 1e-12f) continue;
        u = (t[0] * p[0] + t[1] * p[1] + t[2] * p[2]) / det;
        q[0] = t[1] * e1[2] - t[2] * e1[1]; q[1] = t[2] * e1[0] - t[0] * e1[2]; q[2] = t[0] * e1[1] - t[1] * e1[0];
        v = (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]) / det;
        r = (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]) / det;
        if (u >= 0 && u <= 1 && v >= 0 && u + v <= 1 && r > 0.01f && r < tmax && (best < 0 || r < best)) best = r;
    }
    return best;
}

static void test_rays(void)
{
    static float v[2][3000][3];
    static nr_scene_face f[2][1000];
    nr_scene_mesh m[2];
    nr_rtgeo g;
    int i, k, j, hits = 0, steps, total = 0, n, wrong = 0;
    memset(&g, 0, sizeof(g));
    memset(f, 0, sizeof(f));
    memset(m, 0, sizeof(m));
    for (n = 0; n < 2; n++) {
        for (i = 0; i < 1000; i++) {
            float c[3];
            for (k = 0; k < 3; k++) c[k] = rf(-50, 50);
            for (j = 0; j < 3; j++) { for (k = 0; k < 3; k++) v[n][i * 3 + j][k] = c[k] + rf(-4, 4); f[n][i].v[j] = (u32)(i * 3 + j); }
        }
        m[n].v = (const float (*)[3])v[n]; m[n].f = f[n]; m[n].nv = 3000; m[n].nf = 1000; m[n].serial = 10u + (u32)n;
    }
    CHECK(nr_rtgeo_add(&g, &m[0]) == 0 && nr_rtgeo_add(&g, &m[1]) == 1 && nr_rtgeo_add(&g, &m[0]) == 0 && g.tris == 2000 && g.changed);
    CHECK(g.mesh[0].first == 0 && g.mesh[0].count == 1000 && g.mesh[1].first == 1000 && g.mesh[1].count == 1000);
    for (i = 0; i < 4000; i++) {
        float o[3], d[3], l, a, b;
        n = i & 1;
        for (k = 0; k < 3; k++) { o[k] = rf(-60, 60); d[k] = (i % 7 == 0 && k == i % 3) ? 0.0f : rf(-1, 1); }
        l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (l < 0.01f) continue;
        for (k = 0; k < 3; k++) d[k] /= l;
        a = nr_rtgeo_trace(&g, n, o, d, 0.01f, 80.0f, &steps); b = brute(&m[n], o, d, 80.0f);
        total += steps;
        if (a > 0) hits++;
        if ((a < 0) != (b < 0) || (a > 0 && fabsf(a - b) > 1e-3f)) wrong++;
    }
    CHECK(wrong == 0 && hits > 300);
    CHECK(total / 4000 < 400);     /* of 1000 triangles */
    printf("  rays: %d hits, %d boxes per ray\n", hits, total / 4000);
    nr_rtgeo_free(&g);
}

/* ------------------------------------------------------------- models of the user's own */

static void test_models(void)
{
    static const char ok[] = "# c\nmtllib a.mtl\nv 0 0 0\nv 1 0 0\nv 1 1 0\r\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 1 1\nvn 0 0 2\nusemtl t3\nf 1/1/1 2/2/1 3/3/1 4/1/1\nusemtl other\nf -4 -3 -2\n";
    static const char *const bad[] = { "", "v 1 2\nf 1 1 1\n", "v 0 0 0\nf 1 2 3\n", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 x\n", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 0 1 2\n", "v 0 0 nan\nf 1 1 1\n", "v 0 0 0\n" };
    nr_user_model m;
    char err[200], t[sizeof(ok)];
    size_t i;
    CHECK(nr_user_model_parse(ok, sizeof(ok) - 1, NULL, &m, err, sizeof(err)) && m.nv == 4 && m.nf == 3);
    /* metres to world units, x turned round */
    CHECK(m.v[1][0] == -675.0f && m.v[2][1] == 675.0f && m.f[0].slot == 3 && m.f[2].slot == -1 && m.f[2].rep == 0 && m.f[0].n[0][2] == 1.0f && m.f[0].uv[0][1] == 1.0f && m.f[2].v[0] == 0);
    nr_user_model_free(&m);
    for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) CHECK(!nr_user_model_parse(bad[i], strlen(bad[i]), NULL, &m, err, sizeof(err)) && !m.v && !m.f);
    for (i = 0; i < 20000; i++) {
        size_t n = 1 + rnd() % 4;
        memcpy(t, ok, sizeof(t));
        while (n--) t[rnd() % (sizeof(ok) - 1)] = (char)(rnd() % 3 ? "0123456789/-. vftn\n"[rnd() % 19] : (int)(rnd() & 0xFF));
        if (nr_user_model_parse(t, rnd() % sizeof(ok), NULL, &m, err, sizeof(err))) nr_user_model_free(&m);
    }
}

static void test_wear(void)
{
    static u32 px[NR_WEAR_SIZE * NR_WEAR_SIZE];
    nr_texrep_image im;
    int k, i, on, id;
    for (k = 0; k < NR_WEAR_COUNT; k++) {
        nr_wear_picture(k, px);
        for (i = on = 0; i < NR_WEAR_SIZE * NR_WEAR_SIZE; i++) {
            int x = i % NR_WEAR_SIZE, y = i / NR_WEAR_SIZE;
            if (px[i]) { on++; CHECK(px[i] >> 24 == 0x80 && x > 0 && y > 0 && x < NR_WEAR_SIZE - 1 && y < NR_WEAR_SIZE - 1); }
        }
        CHECK(on > 200 && on < NR_WEAR_SIZE * NR_WEAR_SIZE);
    }
    id = nr_texrep_add_pixels(px, NR_WEAR_SIZE, NR_WEAR_SIZE);
    CHECK(id > 0 && nr_texrep_image_get(id, &im) && im.w == NR_WEAR_SIZE && memcmp(im.rgba, px, sizeof(px)) == 0 && !nr_texrep_active());
    CHECK(nr_texrep_add_pixels(px, 5000, 1) == 0);
    nr_texrep_reset();
}

/* ------------------------------------------------------------- a frame */

static void put_car(u8 *ram, const nr_scene_view *v, const float world[3])
{
    /* the model record: model, rotation and place in the view (y up), light */
    u32 a = CAR + 0x30;
    float d[3];
    int k;
    w32(ram, a, MODEL);
    w32(ram, a + 0x58, LIGHT);
    for (k = 0; k < 3; k++) { w32(ram, CAR + NR_GS_OBJ_POS + 4 * k, (u32)(s32)world[k]); d[k] = world[k] - (float)(v->cam[k] * 675.0); }
    for (k = 0; k < 3; k++) w32(ram, a + 0x5C + 16 * k, 0x10000);
    w32(ram, a + 0x80, (u32)(s32)d[0]); w32(ram, a + 0x84, (u32)(s32)d[1]); w32(ram, a + 0x88, (u32)(s32)d[2]);
}

/* a box with eight corners and n of its sides */
static void put_model(u8 *ram, u32 at, int half, u32 n)
{
    u32 i, k;
    w32(ram, at + 0x0C, 1);
    w32(ram, at + 0x1C, at + 0x100); w32(ram, at + 0x20, at + 0x140); w32(ram, at + 0x24, at + 0x400);
    w32(ram, at + 0x104, at + 0x200); w32(ram, at + 0x144, at + 0x300);
    w32(ram, at + 0x200, 8); w32(ram, at + 0x300, 8); w32(ram, at + 0x400, n);
    for (i = 0; i < 8; i++) for (k = 0; k < 3; k++) {
        const int side = (k == 0 ? ((i + 1) >> 1 & 1) : k == 1 ? (i >> 1 & 1) : (i >> 2)) ? 1 : -1;
        w16(ram, at + 0x204 + 8 * i + 2 * k, (u16)(s16)(side * half));
        w16(ram, at + 0x304 + 8 * i + 2 * k, (u16)(s16)(side * 2365));
    }
    memcpy(ram + ((at + 0x404) & 0x1FFFFF), ram + ((MODEL + 0x404) & 0x1FFFFF), 24 * n);
}

/* Far away the game draws a car with a simple body that has its wheels
 * painted on and places none; ours keeps the body it has near by and puts the
 * wheels on it. */
static void far_wheels(psx *p, nr_scene_geom *g, nr_rlist *l, const nr_gfx_settings *s)
{
    enum { FAR_ = 0x80142000, WHEEL = 0x80143000, RECORDS = 0x80144000, DRIVE = 0x80145000 };
    nr_game_wheels q;
    nr_scene_model *m = &l->model[0][0];
    int i, k, mode;
    for (i = 0; i < 6; i++) w32(p->ram, MODEL + 0x404 + 24 * (u32)i, 0x0002043Cu);
    put_model(p->ram, MODEL, 600, 6);
    put_model(p->ram, FAR_, 600, 4);
    put_model(p->ram, WHEEL, 220, 6);
    memcpy(p->ram + (DRIVE & 0x1FFFFF), p->ram + (LIGHT & 0x1FFFFF), 0x30);
    for (i = 0; i < 4; i++) { w32(p->ram, DRIVE + 0x40 + 4 * (u32)i, RECORDS + 0x8C * (u32)i); w32(p->ram, RECORDS + 0x8C * (u32)i, WHEEL); }
    w32(p->ram, DRIVE + 0x64, 185); w32(p->ram, DRIVE + 0x148, 1285); w32(p->ram, DRIVE + 0x14C, 988); w32(p->ram, DRIVE + 0x150, 615);
    CHECK(nr_game_wheels_get(p->ram, DRIVE, &q) && q.at[1] == RECORDS + 0x8C && q.model[3] == WHEEL);
    CHECK(q.place[0][0] == 615.0f && q.place[1][0] == -615.0f && q.place[0][2] == 1016.0f && q.place[2][2] == -1257.0f && q.place[2][1] == -185.0f);
    w32(p->ram, DRIVE + 0x44, 0x12345678u);
    CHECK(!nr_game_wheels_get(p->ram, DRIVE, &q) && !nr_game_wheels_get(p->ram, 0x801FFFF0u, &q));
    w32(p->ram, DRIVE + 0x44, RECORDS + 0x8C);
    w32(p->ram, CAR + 0x30, MODEL);       /* what the record holds between two frames: the body from near by */
    for (mode = 0; mode < 4; mode++) {
        /* 0: the far body; 1: the near one; 2: the far one, a wheel is placed; 3: no record of the wheels */
        int wheels = 0;
        memset(&l->model[0][1], 0, sizeof(l->model[0][1]));
        l->nmodel[0] = mode == 2 ? 2 : 1;
        m->model = mode == 1 ? MODEL : FAR_; m->light = DRIVE; m->obj = 0; m->pos[0] = 300.0f; m->pos[1] = 200.0f; m->pos[2] = 50.0f * 675.0f;
        if (mode == 2) { l->model[0][1] = *m; l->model[0][1].at = RECORDS; l->model[0][1].model = WHEEL; l->model[0][1].obj = -1; l->model[0][1].pos[0] += 615.0f; }
        if (mode == 3) w32(p->ram, DRIVE + 0x150, 0);
        l->nx = 0; l->nplace = 0;
        nr_scene_geom_frame(g, l, s);
        for (i = 1; i < l->nmodel[0]; i++) {
            const nr_scene_model *w = &l->model[0][i];
            float d = 0.0f;
            CHECK(w->obj == -1 && w->part_of == 0 && w->model == WHEEL);
            for (k = 0; k < 3; k++) d += (w->pos[k] - m->pos[k]) * (w->pos[k] - m->pos[k]);
            CHECK(sqrtf(d) > 600.0f && sqrtf(d) < 1500.0f);
            /* an orientation like the car's: axes of length one, square to each other, not mirrored */
            for (k = 0; k < 9; k++) { const float *a = w->rot + k / 3 * 3, *b = w->rot + k % 3 * 3; CHECK(fabsf(a[0] * b[0] + a[1] * b[1] + a[2] * b[2] - (k / 3 == k % 3 ? 1.0f : 0.0f)) < 0.01f); }
            wheels++;
        }
        CHECK(wheels == (mode == 0 || mode == 2 ? 4 : 0) && l->nplace == 1 + wheels);
        CHECK(l->place[0].mesh->nf == 12);              /* the near body, two triangles a side */
    }
    memset(&l->model[0][1], 0, sizeof(l->model[0][1]) * 4);
    l->nmodel[0] = 1;
}

static void test_frame(void)
{
    psx *p = psx_create();
    nr_scene_geom *g;
    nr_rlist *l = nr_rlist_new();
    nr_gfx_settings s;
    nr_scene_view *v;
    nr_rcmd *c;
    u8 *was = (u8 *)malloc(0x200000);
    u16 *vram = (u16 *)malloc(1024 * 512 * 2);
    float car[3], flat[3] = { 0, 0, 0 };
    int k, mode, i, raised;
    CHECK(p && l && was && vram);
    if (!p || !l || !was || !vram) return;
    make_game(p->ram);
    for (k = 0; k < 1024 * 512; k++) p->gpu.vram[k] = (u16)(0x1234 + (k & 7) * 0x11);
    CHECK(nr_gamestate_object(p, 0) == CAR && nr_gamestate_object(p, 1) == 0 && nr_gamestate_object(p, -1) == 0);
    w32(p->ram, NR_GS_OBJ_LIST, 0x801FFFF0u);
    CHECK(nr_gamestate_object(p, 0) == 0);
    w32(p->ram, NR_GS_OBJ_LIST, CAR);
    {
        /* a replay changes to a camera far away: the picture is drawn from the
         * view record, the player's camera follows one picture later */
        static const s16 m[3][3] = { { 4096, 0, 0 }, { 0, -4096, 0 }, { 0, 0, 4096 } }, other[3][3] = { { 0, 0, -4096 }, { 0, -4096, 0 }, { 4096, 0, 0 } };
        const u32 view = WORK + 0x2000;
        nr_gs_camera cam;
        w32(p->ram, NR_GS_PLAYER_CARS, CAR);
        w32(p->ram, NR_GS_VIEW_PTR0, view);
        for (k = 0; k < 3; k++) { w32(p->ram, view + NR_GS_VIEW_MATRIX + 16 * k, 0x10000); w32(p->ram, view + NR_GS_VIEW_POS + 4 * k, 500000 + 1000 * (u32)k); w32(p->ram, NR_GS_CAM_POS + 4 * k, 2000); }
        CHECK(nr_gamestate_camera(p, 0, &cam) && !cam.from_view);
        CHECK(nr_gamestate_drawn_view(p, m, &cam) && cam.from_view && cam.pos[0] == 500000 && cam.pos[2] == 502000 && cam.fwd[2] == 1.0f);
        CHECK(!nr_gamestate_drawn_view(p, other, &cam));
        for (k = 0; k < 3; k++) w32(p->ram, NR_GS_CAM_POS + 4 * k, 500000 + 1000 * (u32)k);
        CHECK(nr_gamestate_camera(p, 0, &cam) && cam.from_view);
        w32(p->ram, NR_GS_PLAYER_CARS, 0);
    }
    g = nr_scene_geom_new(p);
    CHECK(g != NULL);
    nr_gfx_defaults(&s);
    s.internal_scale = 3;
    l->scene = true;
    for (mode = 0; mode < 6; mode++) {
        nr_scene_defaults(&s.scene);
        s.scene.depth_buffer = mode >= 1;
        s.scene.terrain = mode < 2 ? NR_SC_TERRAIN_OFF : mode == 2 ? NR_SC_TERRAIN_SMOOTH : NR_SC_TERRAIN_RELIEF;
        s.scene.models = mode >= 3; s.scene.draw_distance = mode >= 3 ? 0.4f : 0.0f; s.scene.grass = mode >= 4 ? 1.0f : 0.0f; s.scene.decals = mode >= 4 ? NR_SC_DECALS_FULL : 0;
        nr_rlist_clear(l);
        /* one of the game's triangles of the track, and one of something else */
        for (k = 0; k < 2; k++) {
            nr_rscene *sc;
            c = nr_rlist_push(l);
            c->type = R_TRI; c->flags = RF_TEXTURED | RF_PROJECTED | RF_PROJECTED_ALL | RF_PRECISE; c->tp_x = k ? 832 : 512; c->clut_y = 480;
            sc = nr_rlist_scene(l, c);
            sc->obj = NR_SOBJ_WORLD; sc->view = 0;
        }
        l->nview = 1; l->scene_from = 0; l->scene_end = l->n;
        v = &l->view[0];
        memset(v, 0, sizeof(*v));
        v->serial = 1;
        /* over the near end, looking along z and a little down */
        v->cam[0] = (16000.0 + 5000.0) / 675.0;
        v->cam[1] = (500.0 + 4.0 * 230.0) * 16.0 / 675.0 + 4.0; v->cam[2] = 32000.0 / 675.0 - 3.0;
        memcpy(v->eye, v->cam, sizeof(v->eye));
        v->rot[0] = 1; v->rot[4] = -1; v->rot[8] = 1;
        v->focal[0] = v->focal[1] = 240; v->centre[0] = 160; v->centre[1] = 120; v->clip[2] = 319; v->clip[3] = 239;
        v->player_obj = 0; v->nobj = 1;
        v->obj[0].car = true; v->obj[0].id = 0x14; v->obj[0].at = CAR; v->obj[0].rot[0] = v->obj[0].rot[4] = v->obj[0].rot[8] = 1;
        car[0] = 16000.0f + 5120.0f; car[2] = 32000.0f + 7000.0f; car[1] = (500.0f + 4.0f * 205.0f) * 16.0f + 900.0f;
        put_car(p->ram, v, car);
        for (k = 0; k < 3; k++) v->obj[0].pos[k] = (double)car[k] / 675.0;
        l->nmodel[0] = 1;
        {
            nr_scene_model *m = &l->model[0][0];
            memset(m, 0, sizeof(*m));
            m->at = CAR + 0x30; m->model = MODEL; m->light = LIGHT; m->obj = 0; m->rot[0] = 1; m->rot[4] = -1; m->rot[8] = 1;
            m->pos[0] = car[0] - (float)(v->cam[0] * 675.0); m->pos[1] = -(car[1] - (float)(v->cam[1] * 675.0)); m->pos[2] = car[2] - (float)(v->cam[2] * 675.0);
        }
        memcpy(was, p->ram, 0x200000);
        memcpy(vram, p->gpu.vram, 1024 * 512 * 2);
        nr_scene_geom_frame(g, l, &s);
        /* nothing of the game changes */
        CHECK(memcmp(was, p->ram, 0x200000) == 0 && memcmp(vram, p->gpu.vram, 1024 * 512 * 2) == 0);
        CHECK(l->track && l->track->nf == SEGS * 2 * (GRID - 1) * (GRID - 1) && l->nplace == 1 && l->place[0].obj == 0 && l->place[0].mesh->nf == 12);
        CHECK(fabs(l->place[0].pos[0] - car[0] / 675.0) < 0.05 && fabs(l->place[0].pos[2] - car[2] / 675.0) < 0.05);
        CHECK(l->depth == (mode >= 1));
        if (mode == 0) { CHECK(l->nx == 0 && !l->sc[0].ours); continue; }
        CHECK(l->sc[0].ours && !l->sc[1].ours && l->nx > 20 && l->x_from[0][0] == 0 && l->x_from[0][2] == l->nx && l->x_from[0][1] <= l->nx);
        if (mode >= 2) CHECK(l->nx > 100);
        raised = 0;
        for (i = 0; i < (int)l->nx; i++) {
            const nr_xtri *x = &l->x[i];
            CHECK(x->semi == ((u32)i >= l->x_from[0][1]));
            for (k = 0; k < 3; k++) {
                const float *n = x->v[k].n;
                CHECK(x->v[k].p[2] >= 69.0f);
                CHECK(fabsf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2] - 1.0f) < 0.02f);
                CHECK(x->v[k].c[0] >= 0.0f && x->v[k].c[0] <= 255.0f);
                CHECK(x->v[k].sky >= 0.0f && x->v[k].sky <= 1.0001f);
                /* only the curved ground is away from the flat one that throws the shadows */
                if (mode == 1 || x->obj != NR_SOBJ_WORLD || x->semi) CHECK(x->v[k].rise == 0.0f);
                else { CHECK(fabsf(x->v[k].rise) < 675.0f); if (fabsf(x->v[k].rise) > 1.0f) raised++; }
            }
        }
        CHECK((raised > 0) == (mode >= 2));
        if (mode == 1) memcpy(flat, l->model[0][0].pos, 12);
        else CHECK(fabsf(l->model[0][0].pos[1] - flat[1]) < 0.12f * 675.0f);     /* moved to the drawn ground, a little */
    }
    /* what the game places with the car's transform: a face of the car is
     * ours, the glow of a prize is not; the faces blended from one frame to
     * the next by the shield are blended in ours at once */
    for (mode = 0; mode < 3; mode++) {
        int blended = 0;
        for (k = 0; k < 2; k++) {
            c = &l->cmd[k];
            c->tp_x = k ? 832 : 640; c->clut_x = 0; c->clut_y = k ? 480 : 490; c->uv_min_u = c->uv_min_v = 0; c->uv_max_u = c->uv_max_v = 31;
            if (mode) c->flags |= RF_SEMI;
            l->sc[k].obj = NR_SOBJ_FIRST; l->sc[k].model = 1; l->sc[k].view = 0; l->sc[k].ours = false;
        }
        for (i = 0; i < 6; i++) w32(p->ram, MODEL + 0x404 + 24 * i, mode == 1 ? 0x0002043Eu : 0x0002043Cu);
        l->nx = 0; l->nplace = 0; l->model[0][0].pos[2] = 7000.0f + 675.0f * 3.0f;
        nr_scene_geom_frame(g, l, &s);
        CHECK(l->sc[0].ours && !l->sc[1].ours);
        for (i = (int)l->x_from[0][1]; i < (int)l->x_from[0][2]; i++) blended += l->x[i].obj == NR_SOBJ_FIRST;
        CHECK((blended > 0) == (mode == 1));
    }
    /* the funnel of the tornado: large, all of it blended, nobody's. Ours
     * covers half of what is behind it and then does what the console does;
     * the console's is not drawn, wherever its picture has moved to. Small,
     * it is a prize on the road and stays the console's. */
    for (k = 0; k < 16; k++) p->gpu.vram[490 * 1024 + k] |= 0x8000u;      /* no texel is solid */
    for (mode = 0; mode < 3; mode++) {
        const u32 page = 10u | (mode == 1 ? 2u : 1u) << 5;
        const int size = mode == 2 ? 1 : 6;
        int cover = 0, own = 0;
        static const s8 q[8][3] = { { -1, -1, -1 }, { 1, -1, -1 }, { 1, 1, -1 }, { -1, 1, -1 }, { -1, -1, 1 }, { 1, -1, 1 }, { 1, 1, 1 }, { -1, 1, 1 } };
        for (i = 0; i < 8; i++) for (k = 0; k < 3; k++) w16(p->ram, MODEL + 0x204 + 8 * (u32)i + 2 * (u32)k, (u16)(s16)(q[i][k] * (k == 2 ? 1700 : 600) * size));
        w32(p->ram, MODEL + 0x300, 0);
        for (i = 0; i < 6; i++) { w32(p->ram, MODEL + 0x404 + 24 * (u32)i, 0x0000042Eu); w32(p->ram, MODEL + 0x40C + 24 * (u32)i, 31u | page << 16); }
        for (k = 0; k < 2; k++) {
            c = &l->cmd[k];
            c->flags |= RF_SEMI; c->semi_mode = (u8)(mode == 1 ? 2 : 1);
            c->tp_x = k ? 832 : 640; c->clut_x = 0; c->clut_y = k ? 480 : 490; c->uv_min_u = c->uv_min_v = 40; c->uv_max_u = c->uv_max_v = 71;
            c->v[0].r = 200; c->v[0].g = 100;
            l->sc[k].obj = NR_SOBJ_OTHER; l->sc[k].model = 1; l->sc[k].view = 0; l->sc[k].ours = false;
        }
        l->nx = 0; l->nplace = 0; l->model[0][0].obj = -1; l->model[0][0].pos[2] = 7000.0f + 675.0f * 30.0f;
        nr_scene_geom_frame(g, l, &s);
        for (i = (int)l->x_from[0][1]; i < (int)l->x_from[0][2]; i++) {
            const nr_rcmd *t = &l->xt[l->x[i].tex];
            if (l->x[i].obj != NR_SOBJ_OTHER) continue;
            if (t->flags & RF_TEXTURED) { own++; CHECK(t->semi_mode == (mode == 1 ? 2 : 1)); }
            else { cover++; CHECK(t->semi_mode == 0 && l->x[i].v[0].c[0] == 0.0f); }
        }
        CHECK(l->sc[0].ours == (mode < 2) && !l->sc[1].ours && l->nplace == 0);
        CHECK(mode < 2 ? cover > 0 && own == cover : !cover && !own);
    }
    for (k = 0; k < 16; k++) p->gpu.vram[490 * 1024 + k] &= 0x7FFFu;
    l->model[0][0].obj = 0;
    far_wheels(p, g, l, &s);
    /* the backdrop ends with the first triangle on vertices of the track that
     * has a picture of it */
    for (mode = 0; mode < 2; mode++) {
        const nr_scene_view *w = &l->view[0];
        nr_game_track t;
        CHECK(nr_game_track_read(p->ram, &t));
        nr_rlist_clear(l);
        for (i = 0; i < 4; i++) {
            nr_rscene *sc;
            c = nr_rlist_push(l);
            c->type = R_TRI; c->flags = RF_TEXTURED | RF_PROJECTED | RF_PROJECTED_ALL | RF_PRECISE; c->tp_x = i == 2 || (mode && i == 0) ? 512 : 832; c->clut_y = 480;
            sc = nr_rlist_scene(l, c);
            sc->view = 0; sc->model = 0; sc->obj = i == 3 ? NR_SOBJ_SKY : i == 1 ? NR_SOBJ_OTHER : NR_SOBJ_WORLD;
            for (k = 0; k < 3; k++) {
                const float *q = t.v[t.tri[5].v[k]];
                float d[3];
                int j;
                for (j = 0; j < 3; j++) d[j] = q[j] - (float)(w->cam[j] * 675.0) + (i == 0 && mode ? 700.0f : 10.0f);
                sc->vp[k][0] = d[0]; sc->vp[k][1] = -d[1]; sc->vp[k][2] = d[2];
            }
        }
        l->nview = 1; l->scene_from = 0; l->scene_end = l->n; l->nmodel[0] = 0;
        nr_scene_geom_backdrop(g, l);
        CHECK(l->sc[0].obj == NR_SOBJ_SKY && l->sc[1].obj == NR_SOBJ_SKY && l->sc[2].obj == NR_SOBJ_WORLD && l->sc[3].obj == NR_SOBJ_WORLD);
        nr_game_track_free(&t);
    }
    /* no track in memory: the console's picture stays */
    w32(p->ram, NR_GD_TRACK, 0);
    l->sc[0].ours = false;
    l->nx = 0; l->depth = false; l->track = NULL;
    nr_scene_geom_frame(g, l, &s);
    CHECK(!l->depth && l->nx == 0 && !l->track && !l->sc[0].ours);
    nr_scene_geom_free(g);
    nr_rlist_free(l);
    psx_destroy(p);
    nr_texrep_reset();
    free(was); free(vram);
}

int main(void)
{
    nr_log_set_level(NR_LOG_ERROR);
    test_reader();
    test_patches();
    test_growth();
    test_rays();
    test_models();
    test_wear();
    test_frame();
    printf("geometry tests: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
