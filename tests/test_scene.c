/* Tests of the scene effects that need neither a GPU nor the game: settings,
 * files, shader sources, batching of the replay, tracking of the scene,
 * baked light, weather sound and dynamic resolution. */
#include "render/scenefx.h"
#include "render/scene_files.h"
#include "render/dynres.h"
#include "render/gpulimit.h"
#include "render/pgxp.h"
#include "render/gpu_replay.h"
#include "app/scene_light.h"
#include "audio/ambience.h"
#include "platform/win32/d3d12_dxil.h"
#include "platform/vulkan/vk_glsl.h"
#include "platform/vulkan/spirv.h"
#include "common/inflate.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks, g_failed;
#define CHECK(c) do { g_checks++; if (!(c)) { g_failed++; fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static void test_settings(void)
{
    nr_scene_settings s, t;
    char v[300];
    int i, p;
    nr_scene_defaults(&s);
    CHECK(!nr_scene_active(&s) && nr_scene_preset_of(&s) == NR_SC_PRESET_OFF);
    CHECK(nr_scene_parse(&s, "ao", "ssgi") && s.ao == NR_SC_AO_SSGI && !nr_scene_parse(&s, "ao", "3") && s.ao == NR_SC_AO_SSGI);
    CHECK(nr_scene_parse(&s, "fog", "7") && s.fog == 1.0f && nr_scene_parse(&s, "fog", "-1") && s.fog == 0.0f);
    CHECK(!nr_scene_parse(&s, "fog", "nan") && !nr_scene_parse(&s, "fog", "abc") && !nr_scene_parse(&s, "fog", "") && s.fog == 0.0f);
    CHECK(nr_scene_parse(&s, "sun_azimuth", "auto") && s.sun_azimuth < 0.0f && nr_scene_parse(&s, "sun_azimuth", "90") && s.sun_azimuth == 90.0f);
    CHECK(!nr_scene_parse(&s, "nothing", "1") && !nr_scene_parse(&s, "preset", "best"));
    memset(v, 'a', sizeof(v) - 1);
    v[sizeof(v) - 1] = 0;
    CHECK(nr_scene_parse(&s, "sky", v) && strlen(s.sky) == sizeof(s.sky) - 1);
    /* every setting survives being written and read back, at every level */
    for (p = 0; p < NR_SC_PRESET_COUNT; p++) {
        nr_scene_defaults(&s);
        CHECK(nr_scene_parse(&s, "preset", nr_scene_preset_name(p)) && nr_scene_preset_of(&s) == p);
        CHECK(nr_scene_active(&s) == (p != NR_SC_PRESET_OFF));
        nr_scene_defaults(&t);
        for (i = 0; nr_scene_keys[i]; i++) CHECK(nr_scene_format(&s, nr_scene_keys[i], v, sizeof(v)) && nr_scene_parse(&t, nr_scene_keys[i], v));
        CHECK(nr_scene_preset_of(&t) == p);
    }
    s.fog = 0.9f;
    CHECK(nr_scene_preset_of(&s) == -1);
    {
        /* the software renderer turns them off and says so */
        nr_gfx_settings g;
        char why[200] = "";
        nr_gfx_defaults(&g);
        CHECK(!nr_scene_active(&g.scene));
        nr_scene_preset(&g.scene, NR_SC_PRESET_HIGH);
        g.scene.weather = NR_SC_WX_RAIN;
        CHECK(!nr_fx_sanitize(&g, "d3d11", why, sizeof(why)) && nr_scene_active(&g.scene));
        CHECK(nr_fx_sanitize(&g, "software", why, sizeof(why)) && !nr_scene_active(&g.scene) && strstr(why, "OpenGL"));
    }
}

static size_t make_hdr(u8 *d, size_t cap, int w, int h, bool rle)
{
    size_t n = (size_t)snprintf((char *)d, cap, "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y %d +X %d\n", h, w);
    int x, y, c;
    for (y = 0; y < h; y++) {
        if (!rle) { for (x = 0; x < w; x++) { d[n++] = 128; d[n++] = 64; d[n++] = 0; d[n++] = 129; } continue; }
        d[n++] = 2; d[n++] = 2; d[n++] = (u8)(w >> 8); d[n++] = (u8)w;
        for (c = 0; c < 4; c++) { d[n++] = (u8)(128 + w); d[n++] = (u8)(c == 0 ? 128 : c == 1 ? 64 : c == 2 ? 0 : 129); }
    }
    return n;
}

static void test_files(void)
{
    static const char cube[] = "TITLE \"t\"\r\n# c\nLUT_3D_SIZE 2\nDOMAIN_MIN 0 0 0\nDOMAIN_MAX 1 1 2\n0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1\n";
    u8 d[4096];
    char err[200];
    float lo[3], hi[3], *p;
    int w = 0, h = 0, sz = 0, r;
    size_t n, i;
    for (r = 0; r < 2; r++) {
        n = make_hdr(d, sizeof(d), 16, 4, r == 1);
        p = nr_hdr_read(d, n, &w, &h, err, sizeof(err));
        CHECK(p && w == 16 && h == 4 && fabsf(p[0] - 1.0f) < 1e-6f && fabsf(p[1] - 0.5f) < 1e-6f && p[2] == 0.0f && fabsf(p[(3 * 16 + 15) * 3] - 1.0f) < 1e-6f);
        free(p);
        for (i = 0; i < n; i++) { p = nr_hdr_read(d, i, &w, &h, err, sizeof(err)); CHECK(!p); free(p); }     /* cut anywhere */
    }
    n = make_hdr(d, sizeof(d), 16, 4, true);
    for (i = 0; i < 20000; i++) {
        /* damaged anywhere: refused or read, never a crash */
        u8 e[4096];
        u32 k = (u32)(i * 2654435761u);
        memcpy(e, d, n);
        e[k % n] ^= (u8)(1u << (i & 7)); e[(k >> 7) % n] = (u8)(k >> 24);
        free(nr_hdr_read(e, n, &w, &h, err, sizeof(err)));
    }
    CHECK(!nr_hdr_read((const u8 *)"#?R\nFORMAT=32-bit_rle_rgbe\n\n-Y 99999 +X 99999\n", 50, &w, &h, err, sizeof(err)) && strstr(err, "range"));
    p = nr_cube_read(cube, sizeof(cube) - 1, &sz, lo, hi, err, sizeof(err));
    CHECK(p && sz == 2 && p[3] == 1.0f && p[23] == 1.0f && hi[2] == 2.0f && lo[0] == 0.0f);
    free(p);
    CHECK(!nr_cube_read(cube, sizeof(cube) - 9, &sz, lo, hi, err, sizeof(err)));
    CHECK(!nr_cube_read("1 1 1\n", 6, &sz, lo, hi, err, sizeof(err)) && !nr_cube_read("LUT_3D_SIZE 500\n", 16, &sz, lo, hi, err, sizeof(err)));
    CHECK(!nr_cube_read("LUT_1D_SIZE 16\n", 15, &sz, lo, hi, err, sizeof(err)) && strstr(err, "1D") && !nr_cube_read("", 0, &sz, lo, hi, err, sizeof(err)));
    CHECK(nr_half(0.0f) == 0 && nr_half(1.0f) == 0x3C00 && nr_half(-2.0f) == 0xC000 && nr_half(0.5f) == 0x3800 && nr_half(1e9f) == 0x7BFF && nr_half(1e-9f) == 0);
    CHECK(nr_half(6.1035156e-5f) == 0x0400 && nr_half(5.9604645e-8f) == 0x0001);
}

static void test_sources(void)
{
    int lang, p, preset;
    for (lang = NR_FXL_GLSL; lang <= NR_FXL_SM3; lang++)
        for (preset = 0; preset < NR_SC_PRESET_COUNT; preset++)
            for (p = 0; p < NR_FXP_COUNT; p++) {
                nr_scene_settings s;
                char *t, *q;
                int depth = 0;
                nr_scene_defaults(&s);
                nr_scene_preset(&s, preset);
                /* rays need integers, which Shader Model 3 lacks (nr_fx_configure) */
                s.rt_reflections = s.rt_shadows = s.rt_light = lang != NR_FXL_SM3 && preset > 1;
                t = nr_fx_source(lang, p, &s);
                CHECK(t && strstr(t, "fx_main(") && strstr(t, lang == NR_FXL_GLSL ? "void main()" : "ps_fx"));
                for (q = t; q && *q; q++) { if (*q == '{') depth++; if (*q == '}') depth--; }
                CHECK(depth == 0);
                free(t);
            }
    CHECK(!nr_fx_source(NR_FXL_GLSL, NR_FXP_COUNT, NULL) && !nr_fx_source(NR_FXL_GLSL, -1, NULL));
}

/* ------------------------------------------------ batching of the replay */

/* A small renderer: each pixel keeps a hash of the draws that touched it, in
 * order. Two replays that give the same hashes give the same picture. */
#define PW 64
#define PH 64
typedef struct { u32 px[PW * PH]; int draws; } canvas;
static void rop_draw(void *ctx, const nr_gvtx *v, int n, int pass, int mode, const int sc[4])
{
    canvas *c = (canvas *)ctx;
    int i, x, y;
    c->draws++;
    for (i = 0; i + 2 < n; i += 3) {
        const nr_gvtx *a = v + i, *b = v + i + 1, *d = v + i + 2;
        float area = (b->x - a->x) * (d->y - a->y) - (b->y - a->y) * (d->x - a->x);
        if (area == 0.0f) continue;
        for (y = sc[1]; y < sc[3] && y < PH; y++) for (x = sc[0]; x < sc[2] && x < PW; x++) {
            float px = (float)x + 0.25f, py = (float)y + 0.37f;     /* never on an edge */
            float e0 = ((b->x - a->x) * (py - a->y) - (b->y - a->y) * (px - a->x)) / area;
            float e1 = ((d->x - b->x) * (py - b->y) - (d->y - b->y) * (px - b->x)) / area;
            float e2 = ((a->x - d->x) * (py - d->y) - (a->y - d->y) * (px - d->x)) / area;
            /* like the shader: a texel is opaque (pass 0) or blended (pass 1) */
            bool tex = ((int)a->flags & GV_TEXTURED) != 0, semi = ((int)a->flags & GV_SEMI) != 0, stp = !tex || ((x ^ y) & 1);
            if (e0 < 0 || e1 < 0 || e2 < 0 || (pass == 0 && semi && stp) || (pass == 1 && !(semi && stp))) continue;
            if (pass == 0) c->px[y * PW + x] = (u32)a->r * 2654435761u;     /* covers */
            else c->px[y * PW + x] = (c->px[y * PW + x] ^ ((u32)a->r + 1u + (u32)mode * 1000u)) * 16777619u;
        }
    }
}
static void rop_upload(void *c, int x, int y, int w, int h, const u32 *p) { (void)c; (void)x; (void)y; (void)w; (void)h; (void)p; }
static void rop_fill(void *c, int x, int y, int w, int h, const float *p) { (void)c; (void)x; (void)y; (void)w; (void)h; (void)p; }
static void rop_copy(void *c, int a, int b, int d, int e, int w, int h, int m) { (void)c; (void)a; (void)b; (void)d; (void)e; (void)w; (void)h; (void)m; }
static void rop_refresh(void *c, int a, int b, int d, int e) { (void)c; (void)a; (void)b; (void)d; (void)e; }

static u32 g_seed = 12345;
static u32 rnd(u32 n) { g_seed ^= g_seed << 13; g_seed ^= g_seed >> 17; g_seed ^= g_seed << 5; return g_seed % n; }

static void test_batching(void)
{
    static canvas one, all;
    int round, saved = 0;
    for (round = 0; round < 60; round++) {
        nr_rlist *l = nr_rlist_new(), *s = nr_rlist_new();
        nr_gpu_replay_state a, b;
        nr_gfx_settings g;
        nr_gpu_ops oa, ob;
        u32 i, n = 40 + rnd(80);
        nr_gfx_defaults(&g);
        g.true_color = true;
        for (i = 0; i < n; i++) {
            /* quads of two triangles, opaque or in one of the four modes */
            int x = (int)rnd(80) - 8, y = (int)rnd(80) - 8, w = 2 + (int)rnd(20), h = 2 + (int)rnd(20), k, t, mode = (int)rnd(2);
            u16 fl = (u16)((rnd(4) ? RF_SEMI : 0) | (rnd(2) ? RF_TEXTURED : 0));
            for (t = 0; t < 2; t++) {
                nr_rcmd *c = nr_rlist_push(l);
                static const u8 idx[2][3] = { { 0, 1, 2 }, { 1, 3, 2 } };
                c->type = R_TRI; c->flags = fl; c->semi_mode = (u8)mode; c->tp_mode = 2; c->tp_x = 512; c->uv_max_u = c->uv_max_v = 15;
                c->clip_x2 = PW - 1; c->clip_y2 = PH - 1;
                for (k = 0; k < 3; k++) { c->v[k].x = (s16)(x + ((idx[t][k] & 1) ? w : 0)); c->v[k].y = (s16)(y + ((idx[t][k] & 2) ? h : 0)); c->v[k].r = (u8)(i + 1); }
            }
        }
        memset(&oa, 0, sizeof(oa));
        oa.draw = rop_draw; oa.upload = rop_upload; oa.fill = rop_fill; oa.copy = rop_copy; oa.refresh = rop_refresh;
        ob = oa;
        memset(&one, 0, sizeof(one)); memset(&all, 0, sizeof(all));
        oa.ctx = &one; ob.ctx = &all;
        nr_gpu_replay_init(&a); nr_gpu_replay_init(&b);
        for (i = 0; i < l->n; i++) { nr_rlist_clear(s); *nr_rlist_push(s) = l->cmd[i]; nr_gpu_replay(&a, s, &g, 1, 1, &oa); }   /* one by one: the reference */
        nr_gpu_replay(&b, l, &g, 1, 1, &ob);
        CHECK(memcmp(one.px, all.px, sizeof(one.px)) == 0);
        CHECK(all.draws <= one.draws);
        saved += one.draws - all.draws;
        nr_gpu_replay_free(&a); nr_gpu_replay_free(&b);
        nr_rlist_free(l); nr_rlist_free(s);
    }
    CHECK(saved > 1000);
}

/* ------------------------------------------------ pictures in a row */

/* a renderer that draws nothing and notes what the chain asks for */
typedef struct { bool prog[NR_FXP_COUNT]; int ran[NR_FXP_COUNT]; float k33[NR_FXP_COUNT][4]; int depth[NR_FXZ_COUNT], again[NR_FXZ_COUNT], late, placed, w[NR_FXT_COUNT]; } notes;
static bool fop_program(void *c, int id, const char *src, char *err, size_t n) { (void)src; (void)err; (void)n; ((notes *)c)->prog[id] = true; return true; }
static bool fop_texture(void *c, int id, int w, int h, int f, bool t) { (void)h; (void)f; (void)t; ((notes *)c)->w[id] = w; return true; }
static void fop_upload(void *c, int id, int w, int h, int f, const void *p) { (void)c; (void)id; (void)w; (void)h; (void)f; (void)p; }
static void fop_clear(void *c, int id, const float *v) { (void)c; (void)id; (void)v; }
static void fop_pass(void *c, int p, int out, const int *in, int nin, const float (*k)[4], const int r[4])
{
    notes *o = (notes *)c;
    int i;
    (void)r;
    o->ran[p]++;
    memcpy(o->k33[p], k[33], 16);
    for (i = 0; i < nin; i++) CHECK(in[i] != out);       /* no picture is read while it is drawn */
}
static void fop_grab(void *c, int id, int x, int y, int w, int h) { (void)c; (void)id; (void)x; (void)y; (void)w; (void)h; }
static void fop_resume(void *c) { (void)c; }
static int g_z;
static bool fop_depth(void *c, int id, int w, int h) { (void)h; if (w > 0) ((notes *)c)->depth[id]++; else ((notes *)c)->again[id]++; g_z = id; return true; }
static void fop_prims(void *c, int what, int out, const nr_gvtx *v, int n, int pass, int mode, const int sc[4])
{
    int i;
    (void)out; (void)mode; (void)sc;
    if (g_z == NR_FXZ_SCENE && what == (NR_FXD_PRIM | NR_FXD_TEST)) {
        /* smoke at a place of its own counts a little nearer than it is, but not before the camera */
        for (i = 0; i < n; i++) { float d = NR_GV_NEAR / (v[i].pad1 / v[i].pad0); CHECK(v[i].pad0 == 3000.0f && d < 3000.0f && d > 500.0f); ((notes *)c)->placed++; }
    }
    if (!(what & (NR_FXD_DEPTH | NR_FXD_TEST)) || (g_z != NR_FXZ_ORDER && g_z != NR_FXZ_ORDER_FX)) return;
    /* an effect comes after the triangle drawn before it and before the next */
    for (i = 0; i < n; i++) { float d = v[i].pad1 / v[i].pad0; CHECK(d > 0.0f && d < 1.0f); if (pass) { ((notes *)c)->late++; CHECK(d > 2.0f / 7.0f && d < 3.0f / 7.0f); } }
}

static u8 g_owner;       /* whose the blended triangle of scene_list is */
static void scene_list(nr_rlist *l, double z, int y)
{
    int i, k;
    nr_scene_view *v;
    nr_rlist_clear(l);
    for (i = 0; i < 4; i++) {
        nr_rcmd *c = nr_rlist_push(l);
        nr_rscene *s = nr_rlist_scene(l, c);
        c->type = R_TRI; c->flags = RF_PROJECTED | RF_PROJECTED_ALL | RF_PRECISE | (i == 1 ? RF_SEMI : 0);
        c->clip_x2 = 319; c->clip_y1 = (s16)y; c->clip_y2 = (s16)(y + 239);
        s->view = 0; s->obj = i == 1 ? g_owner : NR_SOBJ_WORLD;
        for (k = 0; k < 3; k++) {
            c->v[k].fx = (float)(k == 1 ? 300 : 20); c->v[k].fy = (float)(y + (k == 2 ? 200 : 20)); c->v[k].fw = 3000.0f;
            s->vp[k][0] = c->v[k].fx; s->vp[k][1] = c->v[k].fy; s->vp[k][2] = 3000.0f;
        }
    }
    l->nview = 1; l->scene_from = 0; l->scene_end = 4; l->depth = true;
    l->display.disp_y = (u32)y; l->display.width = 320; l->display.height = 240; l->display.enabled = true;
    v = &l->view[0];
    memset(v, 0, sizeof(*v));
    v->serial = 1; v->player_obj = -1; v->cam[2] = z; v->rot[0] = v->rot[8] = 1; v->rot[4] = -1;
    v->focal[0] = v->focal[1] = 240; v->centre[0] = 160; v->centre[1] = (float)(y + 120);
    v->clip[1] = y; v->clip[2] = 319; v->clip[3] = y + 239;
}

static void test_shots(void)
{
    static notes o;
    nr_fx_ops ops;
    nr_gpu_ops ro;
    nr_gpu_replay_state st;
    nr_gfx_settings g;
    nr_fx *fx;
    nr_rlist *l = nr_rlist_new();
    nr_rcmd *c;
    int w = 0, h = 0, at;
    memset(&o, 0, sizeof(o)); memset(&ops, 0, sizeof(ops)); memset(&ro, 0, sizeof(ro));
    ops.ctx = &o; ops.language = NR_FXL_GLSL; ops.program = fop_program; ops.texture = fop_texture; ops.upload = fop_upload; ops.clear = fop_clear;
    ops.pass = fop_pass; ops.grab = fop_grab; ops.resume = fop_resume; ops.depth = fop_depth; ops.prims = fop_prims;
    ro.ctx = calloc(1, sizeof(canvas)); ro.draw = rop_draw; ro.upload = rop_upload; ro.fill = rop_fill; ro.copy = rop_copy; ro.refresh = rop_refresh;
    l->scene = true;
    nr_gpu_replay_init(&st);
    fx = nr_fx_new(&ops);
    nr_gfx_defaults(&g);
    g.true_color = true;
    g.scene.taa = NR_SC_TAA_ON; g.scene.auto_exposure = true; g.scene.depth_buffer = true;
    nr_fx_configure(fx, &g);
    CHECK(nr_fx_active(fx) && o.prog[NR_FXP_TAA] && o.prog[NR_FXP_MASK] && ro.ctx);
    g_owner = NR_SOBJ_FIRST;
    scene_list(l, 100.0, 0); nr_fx_execute(fx, l, &st, 1, 1, &ro);
    CHECK(o.ran[NR_FXP_TAA] == 1 && o.k33[NR_FXP_TAA][0] == 0.0f && o.k33[NR_FXP_EXPO][0] == 0.0f);
    /* a prize on a car is drawn over the lit picture, in the order of the console */
    CHECK(o.depth[NR_FXZ_ORDER] == 0 && o.depth[NR_FXZ_ORDER_FX] == 1 && o.depth[NR_FXZ_GEOM] == 1 && o.depth[NR_FXZ_SCENE] == 1 && o.again[NR_FXZ_ORDER_FX] == 1 && o.late == 3 && !o.placed);
    CHECK(o.ran[NR_FXP_SHOW] == 1 && o.ran[NR_FXP_EFFECT] == 1 && o.ran[NR_FXP_MASK] == 1);
    /* smoke by its distance: nothing needs the order */
    g_owner = NR_SOBJ_EFFECT;
    scene_list(l, 101.0, 256); nr_fx_execute(fx, l, &st, 1, 1, &ro);
    CHECK(o.k33[NR_FXP_TAA][0] == 1.0f && o.k33[NR_FXP_EXPO][0] == 1.0f);
    CHECK(o.depth[NR_FXZ_ORDER_FX] == 1 && o.late == 3 && o.placed == 3 && o.ran[NR_FXP_EFFECT] == 2);
    /* another shot: nothing of the one before is added up */
    scene_list(l, 400.0, 0); nr_fx_execute(fx, l, &st, 1, 1, &ro);
    CHECK(o.k33[NR_FXP_TAA][0] == 0.0f && o.k33[NR_FXP_EXPO][0] == 0.0f);
    scene_list(l, 401.0, 256); nr_fx_execute(fx, l, &st, 1, 1, &ro);
    CHECK(o.k33[NR_FXP_TAA][0] == 1.0f && nr_fx_picture(fx, &l->display, &w, &h) == NR_FXT_OUT1 && w == 320);
    /* 2D over it in a list of its own, which the game ends with a copy of two
     * pixels onto themselves: the picture stays; a real copy replaces it */
    nr_rlist_clear(l);
    l->display.disp_y = 0; l->display.width = 320; l->display.height = 240; l->display.enabled = true;
    c = nr_rlist_push(l); c->type = R_TRI; c->clip_x2 = 319; c->clip_y2 = 239;
    c = nr_rlist_push(l); c->type = R_COPY; c->w = 2; c->h = 1;
    nr_fx_execute(fx, l, &st, 1, 1, &ro);
    at = nr_fx_picture(fx, &l->display, &w, &h);
    CHECK(at == NR_FXT_OUT0);
    c->sx = 4;
    nr_fx_execute(fx, l, &st, 1, 1, &ro);
    CHECK(nr_fx_picture(fx, &l->display, &w, &h) == -1);
    nr_fx_free(fx);
    nr_gpu_replay_free(&st);
    nr_rlist_free(l);
    free(ro.ctx);
}

/* The rear-view mirror: a second camera in a corner of the same picture. Each
 * of the two goes on from its own picture before, and the upscaler keeps one
 * size per camera: it was made again twice per frame while the mirror was open
 * (2027-01-01). */
static struct { int n, w[4], h[4], made, resets; bool seen[4]; } g_up;
static bool fop_upscale(void *c, const nr_fx_up *u)
{
    (void)c;
    CHECK(u->view >= 0 && u->view < 4);
    if (u->view < 0 || u->view > 3) return false;
    g_up.n++;
    if (g_up.w[u->view] != u->out_w || g_up.h[u->view] != u->out_h) { g_up.made++; g_up.w[u->view] = u->out_w; g_up.h[u->view] = u->out_h; }
    g_up.resets += u->reset;
    g_up.seen[u->view] = true;
    return true;
}

/* the game draws the picture, then the mirror in a list of its own */
static void mirror_list(nr_rlist *l, double z, int y, bool mirror, u64 frame)
{
    scene_list(l, z, y);
    l->display.frame = frame;
    if (!mirror) return;
    l->view[0].serial = 2;
    l->view[0].rot[0] = l->view[0].rot[8] = -1;
    l->view[0].clip[0] = 104; l->view[0].clip[1] = y + 10; l->view[0].clip[2] = 215; l->view[0].clip[3] = y + 51;
}

static void test_mirror(void)
{
    static notes o;
    nr_fx_ops ops;
    nr_gpu_ops ro;
    nr_gpu_replay_state st;
    nr_gfx_settings g;
    nr_rlist *l = nr_rlist_new();
    int with, i;
    memset(&ops, 0, sizeof(ops)); memset(&ro, 0, sizeof(ro));
    ops.ctx = &o; ops.language = NR_FXL_GLSL; ops.program = fop_program; ops.texture = fop_texture; ops.upload = fop_upload; ops.clear = fop_clear;
    ops.pass = fop_pass; ops.grab = fop_grab; ops.resume = fop_resume; ops.depth = fop_depth; ops.prims = fop_prims;
    ro.ctx = calloc(1, sizeof(canvas)); ro.draw = rop_draw; ro.upload = rop_upload; ro.fill = rop_fill; ro.copy = rop_copy; ro.refresh = rop_refresh;
    CHECK(ro.ctx != NULL);
    l->scene = true;
    g_owner = NR_SOBJ_WORLD;
    for (with = 0; with < 2; with++) {          /* TAA, then an upscaler */
        nr_fx *fx;
        memset(&o, 0, sizeof(o)); memset(&g_up, 0, sizeof(g_up));
        nr_gpu_replay_init(&st);
        ops.upscale = with ? fop_upscale : NULL;
        fx = nr_fx_new(&ops);
        nr_gfx_defaults(&g);
        g.true_color = true; g.internal_scale = 2;
        g.scene.taa = NR_SC_TAA_ON; g.scene.auto_exposure = true; g.scene.god_rays = true;
        if (with) { g.upscaler = GFX_UPSCALER_DLSS; g.upscale_out = 4.0f; }
        nr_fx_configure(fx, &g);
        for (i = 0; i < 12; i++) {
            const int y = i & 1 ? 256 : 0;
            int eye = o.ran[NR_FXP_EXPO];
            mirror_list(l, 100.0 + i, y, false, (u64)(100 + i * 2));
            nr_fx_execute(fx, l, &st, 1, 1, &ro);
            CHECK(o.k33[NR_FXP_EXPO][0] == (i ? 1.0f : 0.0f));
            if (!with) CHECK(o.k33[NR_FXP_TAA][0] == (i ? 1.0f : 0.0f));       /* the picture goes on, mirror or not */
            if (i >= 4 && i < 10) {
                mirror_list(l, 100.0 + i, y, true, (u64)(100 + i * 2));
                nr_fx_execute(fx, l, &st, 1, 1, &ro);
                if (!with) CHECK(o.k33[NR_FXP_TAA][0] == (i == 4 ? 0.0f : 1.0f));          /* new when it opens, then not */
            }
            CHECK(o.ran[NR_FXP_EXPO] == eye + 1);          /* one eye for both */
        }
        if (with) {
            CHECK(nr_fx_active(fx) && g_up.n == 18 && g_up.made == 2 && g_up.resets == 2);
            CHECK(g_up.seen[0] && g_up.seen[2] && !g_up.seen[1] && !g_up.seen[3]);
            CHECK(g_up.w[0] == 1280 && g_up.h[0] == 960 && g_up.w[2] == 448 && g_up.h[2] == 168);
            /* long closed: what it showed then is of no use */
            mirror_list(l, 120.0, 0, true, 400);
            nr_fx_execute(fx, l, &st, 1, 1, &ro);
            CHECK(g_up.made == 2 && g_up.resets == 3);
        }
        nr_fx_free(fx);
        nr_gpu_replay_free(&st);
    }
    nr_rlist_free(l);
    free(ro.ctx);
}

/* ------------------------------------------------ scenery and backdrop */

static void test_places(void)
{
    nr_pgxp *c = (nr_pgxp *)calloc(1, sizeof(*c));
    s16 v[3] = { 100, -20, 3000 }, w[3], sky[3] = { 5000, 700, 9000 };
    int k;
    if (!c) return;
    c->cam_epoch = 1;
    c->cam_q[0] = 1000; c->cam_q[1] = 50; c->cam_q[2] = 60000;
    CHECK(!nr_pgxp_fixed(c, v) && !nr_pgxp_fixed(c, v) && !nr_pgxp_fixed(c, sky));   /* one camera position tells nothing */
    c->cam_epoch = 2; c->cam_q[0] += 80; c->cam_q[2] -= 40;
    for (k = 0; k < 3; k++) w[k] = v[k];
    w[0] -= 80; w[2] += 40;                  /* scenery moves against the camera */
    CHECK(nr_pgxp_fixed(c, w));
    sky[0] -= 10; sky[2] += 5;               /* the dome follows it at an eighth */
    CHECK(!nr_pgxp_fixed(c, sky));
    c->cam_epoch = 3;
    CHECK(nr_pgxp_fixed(c, w));
    free(c);
}

/* ------------------------------------------------ baked light */

static void test_light(void)
{
    /* a floor of 40 x 40 m, half of it under a roof 3 m high */
    static const float v[8][3] = { { -20, 0, -20 }, { 20, 0, -20 }, { -20, 0, 20 }, { 20, 0, 20 }, { -20, 3, -20 }, { 0, 3, -20 }, { -20, 3, 20 }, { 0, 3, 20 } };
    static const u32 t[4][3] = { { 0, 1, 2 }, { 1, 3, 2 }, { 4, 5, 6 }, { 5, 7, 6 } };
    static const float up[3] = { 0, 1, 0 };
    double open[3] = { 15, 0, 0 }, under[3] = { -12, 0, 0 };
    nr_scene_light *s = nr_scene_light_new();
    nr_trackmesh m;
    float a, b;
    CHECK(s != NULL);
    if (!s) return;
    CHECK(nr_scene_light_at(s, open, up) < 0.0f);
    memset(&m, 0, sizeof(m));
    m.v = (float (*)[3])malloc(sizeof(v)); m.tri = (u32 (*)[3])malloc(sizeof(t)); m.mat = (u8 *)calloc(4, 1);
    CHECK(m.v && m.tri && m.mat);
    if (!m.v || !m.tri || !m.mat) return;
    memcpy(m.v, v, sizeof(v)); memcpy(m.tri, t, sizeof(t));
    m.nv = 8; m.ntri = 4;
    nr_scene_light_track(s, &m);
    CHECK(!m.v && nr_scene_light_at(s, open, up) < 0.0f && nr_scene_light_at(s, under, up) < 0.0f && nr_scene_light_count(s) == 2);
    nr_scene_light_sync(s);
    a = nr_scene_light_at(s, open, up); b = nr_scene_light_at(s, under, up);
    CHECK(a > 0.9f && a <= 1.0f && b > 0.15f && b < 0.45f);
    CHECK(nr_scene_light_count(s) == 2);
    nr_scene_light_free(s);
}

static void test_ambience(void)
{
    static s16 b[44100 * 2];
    nr_ambience a;
    int k;
    double e[3];
    for (k = 0; k < 3; k++) {
        double sum = 0;
        u32 i, peak = 0;
        int r;
        nr_ambience_init(&a, 44100);
        for (r = 0; r < 4; r++) { memset(b, 0, sizeof(b)); nr_ambience_mix(&a, b, 44100, 2, k == 1 ? 1.0f : 0.0f, k == 2 ? 1.0f : 0.0f, k ? 60.0f : 0.0f); }
        for (i = 0; i < 44100 * 2; i++) { u32 m = (u32)abs(b[i]); sum += (double)b[i] * b[i]; if (m > peak) peak = m; }
        e[k] = sqrt(sum / (44100.0 * 2.0));
        CHECK(peak < 16384);
    }
    fprintf(stderr, "  weather sound: silence %.1f, rain %.0f, snow and wind %.0f (RMS of 32767)\n", e[0], e[1], e[2]);
    CHECK(e[0] == 0.0 && e[1] > 150.0 && e[1] < 3000.0 && e[2] > 60.0 && e[2] < 3000.0);
    /* loud sound under it is limited, not wrapped */
    for (k = 0; k < 2000; k++) b[k] = 32767;
    nr_ambience_mix(&a, b, 1000, 2, 1.0f, 0.0f, 90.0f);
    for (k = 0; k < 2000; k++) if (b[k] < 10000) break;
    CHECK(k == 2000);
}

static void test_dynres(void)
{
    nr_dynres d;
    int i, low;
    nr_dynres_init(&d, 4);
    for (i = 0; i < 6000; i++) nr_dynres_frame(&d, false, 6.0, 4.0, false);
    CHECK(d.now == 4);
    for (i = 0; i < 60; i++) nr_dynres_frame(&d, i % 3 == 0, 6.0, 14.0, false);
    CHECK(d.now == 3);
    for (i = 0; i < 600; i++) nr_dynres_frame(&d, true, 6.0, 14.0, false);
    CHECK(d.now == 1);
    for (i = 0; i < 760; i++) nr_dynres_frame(&d, false, 6.0, 2.0, false);
    CHECK(d.now == 2);
    /* a machine that never manages 3x: fewer and fewer attempts */
    low = 0;
    for (i = 0; i < 60000; i++) if (nr_dynres_frame(&d, d.now >= 3, 6.0, d.now >= 3 ? 15.0 : 6.0, false) >= 3) low++;
    CHECK(low < 1000 && d.hold > 600);
    /* late because of the emulation: the resolution stays, vsync or not */
    nr_dynres_init(&d, 4);
    for (i = 0; i < 6000; i++) nr_dynres_frame(&d, true, 17.5, 2.0, false);
    CHECK(d.now == 4);
    for (i = 0; i < 6000; i++) nr_dynres_frame(&d, true, 17.5, 9.0, true);      /* most of it waiting for the screen */
    CHECK(d.now == 4);
    for (i = 0; i < 60; i++) nr_dynres_frame(&d, true, 8.0, 22.0, true);        /* the graphics card is behind */
    CHECK(d.now == 3);
}

/* a card for which a new picture takes `ms` at the player's settings: half a
 * minute of a game that draws 30 pictures a second; the largest share of a
 * second after the first ones, and how many pictures a second were shown */
static double limited_card(nr_gpulimit *g, double ms, double from, double seconds, double *shown)
{
    static double work[4000];
    double worst = 0.0, total = 0.0, n = 0.0;
    int i, k, frames = (int)(seconds * 60.0);
    for (i = 0; i < frames && i < 4000; i++) {
        double t = from + i / 60.0, c = g->step[g->at].cost / g->step[0].cost * ms / 1e3, second = 0.0;
        work[i] = 0.0;
        if (i % 2 == 0) work[i] += c * 0.8;                              /* drawing the game's frame */
        if (nr_gpulimit_show(g, t, i % 2 == 0)) { work[i] += c * 0.2; n += 1.0; }
        total += work[i];
        if (i % 6 == 5) nr_gpulimit_reading(g, t, from + total);
        if (i >= 330) { for (k = i - 59; k <= i; k++) second += work[k]; if (second > worst) worst = second; }
    }
    if (shown) *shown = n / seconds;
    return worst;
}

static void test_gpulimit(void)
{
    nr_gpulimit g;
    double shown;
    int i, low;
    nr_gpulimit_init(&g, 0, 4, 16);
    CHECK(g.limit == 0.0 && nr_gpulimit_show(&g, 1.0, false) && !nr_gpulimit_reading(&g, 1.0, 1.0));
    /* the steps go down to the console's own size, each one lighter */
    nr_gpulimit_init(&g, 25, 4, 16);
    CHECK(g.step[0].internal == 4 && g.step[0].aa == 16 && g.step[g.nstep - 1].internal == 1 && g.step[g.nstep - 1].aa == 1);
    for (i = 1; i < g.nstep; i++) CHECK(g.step[i].cost < g.step[i - 1].cost);
    /* room enough: nothing changes, and every new picture is shown once */
    CHECK(limited_card(&g, 4.0, 10.0, 30.0, &shown) < 0.25 && g.at == 0 && shown > 29.0 && shown < 31.0);
    /* too much work: kept below the limit, whatever it takes */
    nr_gpulimit_init(&g, 25, 4, 16);
    CHECK(limited_card(&g, 30.0, 10.0, 30.0, &shown) <= 0.25 && g.at > 0 && shown > 25.0);
    nr_gpulimit_init(&g, 50, 4, 16);
    low = 0;
    CHECK(limited_card(&g, 30.0, 10.0, 30.0, NULL) <= 0.50);
    low = g.at;
    nr_gpulimit_init(&g, 75, 4, 16);
    CHECK(limited_card(&g, 30.0, 10.0, 30.0, NULL) <= 0.75 && g.at <= low);
    /* the same card with nothing left to give up: fewer pictures */
    nr_gpulimit_init(&g, 25, 1, 1);
    limited_card(&g, 60.0, 10.0, 30.0, &shown);
    CHECK(g.at == 0 && g.every > 1 && shown < 20.0 && shown > 4.0);
    /* the settings come back when there is room again */
    nr_gpulimit_init(&g, 25, 3, 1);
    limited_card(&g, 30.0, 10.0, 10.0, NULL);
    CHECK(g.at > 0);
    limited_card(&g, 1.0, 100.0, 60.0, NULL);
    CHECK(g.at == 0 && g.every == 1);
}

/* The programs with DXR are compiled beforehand (scripts/gen_dxr.py): the
 * compiled ones must be of the sources as they are now. */
static void test_dxr(const char *dir)
{
    int k;
    for (k = 0; k < NR_DXIL_COUNT; k++) {
        nr_scene_settings s;
        char *t = NULL;
        const char *src;
        nr_scene_defaults(&s);
        CHECK(s.rt_dxr);
        s.rt_reflections = s.rt_shadows = s.rt_light = true;
        s.probes = k == 4;
        s.rt_quality = k % NR_SC_RT_COUNT;     /* not part of the source */
        if (k) t = nr_fx_source(NR_FXL_SM6, k == 1 ? NR_FXP_RTSUN : k == 2 ? NR_FXP_RTLIGHT : NR_FXP_SSR, &s);
        src = k ? t : nr_fx_dxr_vs();
        CHECK(src != NULL);
        if (src && dir) {
            char p[600];
            FILE *f;
            snprintf(p, sizeof(p), "%s/%d.hlsl", dir, k);
            f = fopen(p, "wb");
            if (f) { fputs(src, f); fclose(f); }
            printf("%d %08x\n", k, (unsigned)nr_crc32(0, src, strlen(src)));
        } else if (src) CHECK(nr_crc32(0, src, strlen(src)) == k_dxil[k].crc && k_dxil[k].size > 100 && memcmp(k_dxil[k].code, "DXBC", 4) == 0);
        free(t);
    }
}

/* the programs of the Vulkan renderer are of the current sources */
static void test_spirv(const char *dir)
{
    u8 *all = dir ? NULL : (u8 *)malloc(NR_SPIRV_SIZE);
    size_t n = 0;
    int k;
    if (!dir) CHECK(all && nr_inflate_raw((const u8 *)k_spirv_packed, NR_SPIRV_PACKED, all, NR_SPIRV_SIZE, &n, NULL) && n == NR_SPIRV_SIZE);
    CHECK(dir || NR_SPIRV_COUNT == NR_VKS_COUNT);
    for (k = 0; k < NR_VKS_COUNT; k++) {
        char *t = nr_vk_source(k);
        u32 crc = t ? nr_crc32(0, t, strlen(t)) : 0;
        CHECK(t != NULL);
        if (t && dir) {
            char p[600];
            FILE *f;
            snprintf(p, sizeof(p), "%s/%d.%s", dir, k, k == NR_VKS_VS ? "vert" : "frag");
            f = fopen(p, "wb");
            if (f) { fputs(t, f); fclose(f); }
            printf("%d %08x %d\n", k, (unsigned)crc, k >= NR_VKS_RAYS);
        } else if (t && all && k < NR_SPIRV_COUNT) {
            u32 magic = 0;
            CHECK(k_spirv[k].crc == crc && k_spirv[k].size > 100 && (size_t)k_spirv[k].at + k_spirv[k].size <= n);
            if ((size_t)k_spirv[k].at + 4 <= n) memcpy(&magic, all + k_spirv[k].at, 4);
            CHECK(magic == 0x07230203u);
        }
        free(t);
    }
    free(all);
}

int main(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "--dump-spirv") == 0) { test_spirv(argv[2]); return g_failed ? 1 : 0; }
    if (argc == 3 && strcmp(argv[1], "--dump-dxr") == 0) { test_dxr(argv[2]); return 0; }
    nr_log_set_level(NR_LOG_ERROR);
    test_settings();
    test_files();
    test_sources();
    test_dxr(NULL);
    test_spirv(NULL);
    test_batching();
    test_shots();
    test_mirror();
    test_places();
    test_light();
    test_ambience();
    test_dynres();
    test_gpulimit();
    printf("scene tests: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
