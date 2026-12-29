/* 3D audio with synthetic data only: panning laws, the head model, the ray
 * queries, the track mesh decoder, the [audio] settings and the whole
 * processing chain (a voice to the right is louder and earlier in the right
 * ear; one to the left on speakers comes out of the left speaker). */
#include "../src/common/common.h"
#include "../src/audio/spatial.h"
#include "../src/audio/rtscene.h"
#include "../src/formats/formats.h"
#include "../src/app/audio_out.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures, checks;
#define CHECK(x) do { checks++; if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); failures++; } } while (0)
#define NEAR(a, b, e) (fabs((double)(a) - (double)(b)) <= (e))

static void test_panning(void)
{
    float g[8], itd[2], al[2];
    nr_spatial_pan_speakers(2, 90, g);  CHECK(NEAR(g[1], 1, 1e-3) && NEAR(g[0], 0, 1e-3));
    nr_spatial_pan_speakers(2, -90, g); CHECK(NEAR(g[0], 1, 1e-3) && NEAR(g[1], 0, 1e-3));
    nr_spatial_pan_speakers(2, 0, g);   CHECK(NEAR(g[0], 0.7071, 1e-3) && NEAR(g[1], 0.7071, 1e-3));
    nr_spatial_pan_speakers(2, 180, g); CHECK(NEAR(g[0], g[1], 1e-3));
    nr_spatial_pan_speakers(6, -110, g); CHECK(NEAR(g[4], 1, 1e-3) && g[3] == 0);
    nr_spatial_pan_speakers(6, 0, g);   CHECK(NEAR(g[2], 1, 1e-3));
    nr_spatial_pan_speakers(8, 90, g);  CHECK(NEAR(g[7], 1, 1e-3));
    nr_spatial_pan_speakers(8, 120, g); CHECK(g[7] > 0.5f && g[5] > 0.5f && NEAR(g[7] * g[7] + g[5] * g[5], 1, 1e-3));
    nr_spatial_itd_ild(90, itd, al);
    CHECK(NEAR(itd[0], 0.0875 / 343.0 * (3.14159265 / 2 + 1), 2e-6) && itd[1] == 0);
    CHECK(al[1] > 1.5f && al[0] < 0.5f);
    nr_spatial_itd_ild(0, itd, al);
    CHECK(itd[0] == 0 && itd[1] == 0 && NEAR(al[0], al[1], 1e-4));
}

/* the half of a player in a split screen */
static void test_halves(void)
{
    static const int ch[3] = { 2, 6, 8 };
    float g[8], h[8], prev[8];
    int c, side, k, az;
    for (c = 0; c < 3; c++) {
        for (side = -1; side <= 1; side += 2) {
            float jump = 0;
            nr_spatial_pan_half(ch[c], -180, side, prev);
            for (az = -179; az <= 180; az++) {
                float power = 0, left, right;
                nr_spatial_pan_half(ch[c], (float)az, side, g);
                for (k = 0; k < 8; k++) { power += g[k] * g[k]; jump = fmaxf(jump, fabsf(g[k] - prev[k])); }
                CHECK(NEAR(power, 1, 1e-3));
                left = g[0] * g[0] + (ch[c] > 2 ? g[4] * g[4] : 0) + (ch[c] == 8 ? g[6] * g[6] : 0);
                right = g[1] * g[1] + (ch[c] > 2 ? g[5] * g[5] : 0) + (ch[c] == 8 ? g[7] * g[7] : 0);
                CHECK(side < 0 ? left >= right - 1e-4f : right >= left - 1e-4f);
                memcpy(prev, g, sizeof(g));
            }
            CHECK(jump < 0.03f);                                   /* nothing jumps from a degree to the next */
        }
        /* player 1's left is the edge of the room, their right its centre; player 2 mirrors it */
        nr_spatial_pan_half(ch[c], -90, -1, g); CHECK(g[0] + g[4] + g[6] > 0.9f && NEAR(g[1] + g[5] + g[7], 0, 1e-3));
        nr_spatial_pan_half(ch[c], 90, -1, g);  CHECK(NEAR(g[0], g[1], 1e-3) && NEAR(g[4], g[5], 1e-3) && NEAR(g[6], g[7], 1e-3));
        nr_spatial_pan_half(ch[c], 40, -1, g);
        nr_spatial_pan_half(ch[c], -40, 1, h);
        CHECK(NEAR(g[0], h[1], 1e-3) && NEAR(g[1], h[0], 1e-3) && NEAR(g[4], h[5], 1e-3) && NEAR(g[6], h[7], 1e-3));
    }
    nr_spatial_pan_half(8, 0, -1, g);   CHECK(g[0] > 0.9f && NEAR(g[4], 0, 1e-6) && NEAR(g[6], 0, 1e-6));       /* ahead: the front pair */
    nr_spatial_pan_half(8, 180, -1, g); CHECK(g[4] > 0.9f && NEAR(g[0], 0, 1e-6) && NEAR(g[6], 0, 1e-6));       /* behind: the back pair */
}

static void test_rays(void)
{
    /* a 10 m box around the origin and a wall at x = 3 between y -1..1 */
    static const float v[12][3] = {
        { -5, -5, -5 }, { 5, -5, -5 }, { 5, 5, -5 }, { -5, 5, -5 }, { -5, -5, 5 }, { 5, -5, 5 }, { 5, 5, 5 }, { -5, 5, 5 },
        { 3, -1, -1 }, { 3, 1, -1 }, { 3, 1, 1 }, { 3, -1, 1 } };
    static const u32 t[14][3] = {
        { 0, 1, 2 }, { 0, 2, 3 }, { 4, 6, 5 }, { 4, 7, 6 }, { 0, 4, 5 }, { 0, 5, 1 }, { 3, 2, 6 }, { 3, 6, 7 },
        { 0, 3, 7 }, { 0, 7, 4 }, { 1, 5, 6 }, { 1, 6, 2 }, { 8, 9, 10 }, { 8, 10, 11 } };
    nr_rtscene *s = nr_rt_build(v, 12, t, 14, NULL);
    float o[3] = { 0, 0, 0 }, up[3] = { 0, 1, 0 }, px[3] = { 1, 0, 0 }, th, n[3];
    /* segments a -> a + ab and c -> c + cd (directions, not end points) */
    float a[3] = { 0, 0, 0 }, ab[3] = { 4, 0, 0 }, c[3] = { 0, 3, 0 }, cd[3] = { 4, 0, 0 };
    CHECK(s && nr_rt_triangles(s) == 14);
    CHECK(nr_rt_closest(s, o, up, 0.01f, 100, &th, n, NULL) && NEAR(th, 5, 1e-3) && NEAR(n[1], -1, 1e-3));
    CHECK(nr_rt_closest(s, o, px, 0.01f, 100, &th, n, NULL) && NEAR(th, 3, 1e-3));
    CHECK(nr_rt_occluded(s, a, ab, 0.001f, 0.999f));               /* through the wall */
    CHECK(!nr_rt_occluded(s, c, cd, 0.001f, 0.999f));              /* above it */
    nr_rt_free(s);
    {
        /* the material of the triangle hit follows the BVH's reordering */
        u8 mat[14], got = 0;
        int k;
        for (k = 0; k < 14; k++) mat[k] = (u8)(k < 12 ? NR_MAT_HARD : NR_MAT_VEGETATION);   /* the wall is green */
        s = nr_rt_build(v, 12, t, 14, mat);
        CHECK(nr_rt_closest(s, o, px, 0.01f, 100, &th, n, &got) && got == NR_MAT_VEGETATION);
        CHECK(nr_rt_closest(s, o, up, 0.01f, 100, &th, n, &got) && got == NR_MAT_HARD);
        nr_rt_free(s);
    }
}

/* materials from texture colours, and the TTEX records */
static void test_materials(void)
{
    u8 res[8 + 24], rgb[3];
    nr_track_tex t[2];
    nr_image page;
    u32 x, y;
    CHECK(nr_spatial_material(60, 60, 64) == NR_MAT_HARD);         /* asphalt */
    CHECK(nr_spatial_material(20, 30, 10) == NR_MAT_HARD);         /* dark */
    CHECK(nr_spatial_material(60, 110, 40) == NR_MAT_VEGETATION);  /* grass */
    CHECK(nr_spatial_material(140, 100, 60) == NR_MAT_SOIL);       /* earth */
    CHECK(nr_spatial_material(40, 80, 160) == NR_MAT_WATER);
    CHECK(nr_spatial_absorption[NR_MAT_VEGETATION][1] > nr_spatial_absorption[NR_MAT_HARD][1]);
    memset(res, 0, sizeof(res));
    res[0] = 'X'; res[1] = 'E'; res[2] = 'T'; res[3] = 'T';          /* "TTEX" reversed */
    nr_wr32(res + 4, sizeof(res));
    res[8] = 10; res[9] = 20; res[10] = 13; res[11] = 20; res[12] = 13; res[13] = 21; res[14] = 10; res[15] = 21;
    nr_wr32(res + 16, 0x80005);
    res[20] = 1; nr_wr32(res + 28, 2);
    CHECK(nr_ctrk_textures(res, sizeof(res), NULL, 0) == 2);
    CHECK(nr_ctrk_textures(res, sizeof(res), t, 2) == 2 && t[0].uv[2][0] == 13 && t[0].uv[3][1] == 21 && (t[0].page & 0xFF) == 5 && t[1].page == 2);
    page.w = page.h = 256;
    page.rgba = (u32 *)calloc(256 * 256, 4);
    if (!page.rgba) { CHECK(!"memory"); return; }
    for (y = 20; y <= 21; y++)
        for (x = 10; x <= 13; x++) page.rgba[y * 256 + x] = x == 13 ? 0 : 0xFF000000u | (40u << 16) | (110u << 8) | 60u;
    CHECK(nr_track_tex_color(&page, &t[0], rgb) && rgb[0] == 60 && rgb[1] == 110 && rgb[2] == 40);   /* transparent column ignored */
    free(page.rgba);
}

/* one synthetic TSEG: origin (100, 200, 300), 4 vertices, one quad and one triangle */
static void test_mesh(void)
{
    u8 res[8 + 0x44 + 4 * 4 + 2 * 10];
    u8 *d = res + 8;
    nr_track_mesh m;
    u32 vx[4][3] = { { 0, 0, 0 }, { 10, 0, 0 }, { 10, 5, 20 }, { 0, 5, 20 } }, i;
    memset(res, 0, sizeof(res));
    res[0] = 'G'; res[1] = 'E'; res[2] = 'S'; res[3] = 'T';          /* "TSEG" reversed */
    nr_wr32(res + 4, sizeof(res));
    nr_wr32(d, 100); nr_wr32(d + 4, 200); nr_wr32(d + 8, 300);
    d[0x18] = 1; d[0x19] = 4; d[0x1A] = 2;
    for (i = 0; i < 4; i++) nr_wr32(d + 0x44 + i * 4, vx[i][1] | (vx[i][2] << 10) | (vx[i][0] << 21));
    d[0x44 + 16 + 0] = 0; d[0x44 + 16 + 1] = 1; d[0x44 + 16 + 2] = 2; d[0x44 + 16 + 3] = 3;
    d[0x44 + 26 + 0] = 0; d[0x44 + 26 + 1] = 1; d[0x44 + 26 + 2] = 2; d[0x44 + 26 + 3] = 2;   /* triangle */
    CHECK(nr_ctrk_mesh(res, sizeof(res), &m));
    CHECK(m.nseg == 1 && m.nv == 4 && m.ntri == 3);
    CHECK(m.v[2][0] == (100 + 40) * 16 && m.v[2][1] == (200 + 20) * 16 && m.v[2][2] == (300 + 80) * 16);
    CHECK(m.tri[0][0] == 0 && m.tri[0][1] == 1 && m.tri[0][2] == 2 && m.tri[1][2] == 3);
    nr_track_mesh_free(&m);
    d[0x44 + 16] = 9;                                               /* a face beyond the vertices is dropped */
    CHECK(nr_ctrk_mesh(res, sizeof(res), &m) && m.ntri == 1);
    nr_track_mesh_free(&m);
    nr_wr32(res + 4, 0x30);                                         /* truncated */
    CHECK(!nr_ctrk_mesh(res, sizeof(res), &m));
}

static void test_opts(void)
{
    nr_audio_opts o;
    nr_audio_opts_defaults(&o);
    CHECK(!nr_audio_opts_active(&o));
    CHECK(nr_audio_opt_parse(&o, "spatial", "headphones") && o.spatial == NR_SPATIAL_HEADPHONES);
    CHECK(nr_audio_opt_parse(&o, "raytracing", "full") && o.raytrace == NR_RT_FULL);
    CHECK(nr_audio_opt_parse(&o, "channels", "7.1") && o.channels == 8);
    CHECK(nr_audio_opt_parse(&o, "output_rate", "48000") && o.rate == 48000);
    CHECK(!nr_audio_opt_parse(&o, "output_rate", "22050") && o.rate == 48000);
    CHECK(!nr_audio_opt_parse(&o, "spatial", "dolby") && !nr_audio_opt_parse(&o, "volume", "3"));
    CHECK(nr_audio_opts_active(&o));
}

/* the chain: voice 0 placed 5 m to the right (or left) of the listener */
static void run_chain(int mode, float x, double *rms_l, double *rms_r, int *lag)
{
    nr_spatial_cfg cfg;
    nr_spatial *s;
    nr_spatial_listener l[NR_SPATIAL_LISTENERS];
    nr_spatial_source src[24];
    static nr_spu_frame in[735];
    static s16 out[8192 * 2];
    static float lbuf[44100], rbuf[44100];
    u32 got = 0, n, i, f;
    double sl = 0, sr = 0, best = -1;
    int k;
    memset(&cfg, 0, sizeof(cfg));
    cfg.out_rate = 44100; cfg.out_channels = 2; cfg.mode = mode; cfg.raytrace = NR_RT_OFF; cfg.reverb_level = 1;
    s = nr_spatial_create(&cfg, NULL, 0);
    CHECK(s != NULL);
    if (!s) return;
    memset(l, 0, sizeof(l));
    l[0].valid = true;
    l[0].right[0] = 1; l[0].up[1] = 1; l[0].fwd[2] = 1;
    memset(src, 0, sizeof(src));
    src[0].placed = true; src[0].pos[0] = x;
    srand(7);
    for (f = 0; f < 60; f++) {
        nr_spatial_update(s, l, src);
        for (i = 0; i < 735; i++) {
            memset(&in[i], 0, sizeof(in[i]));
            in[i].v[0] = (s16)((rand() % 16001) - 8000);
        }
        n = nr_spatial_process(s, in, 735, 0, out, 8192);
        for (i = 0; i < n && got < 44100; i++, got++) { lbuf[got] = out[i * 2]; rbuf[got] = out[i * 2 + 1]; }
    }
    for (i = 4410; i < got; i++) { sl += (double)lbuf[i] * lbuf[i]; sr += (double)rbuf[i] * rbuf[i]; }
    *rms_l = sqrt(sl / (got - 4410));
    *rms_r = sqrt(sr / (got - 4410));
    /* lag of the left channel against the right one (cross-correlation peak) */
    *lag = 0;
    for (k = -40; k <= 40; k++) {
        double c = 0;
        for (i = 4410 + 40; i + 40 < got; i++) c += (double)rbuf[i] * lbuf[i + (u32)k];
        if (c > best) { best = c; *lag = k; }
    }
    nr_spatial_destroy(s);
}

static void test_chain(void)
{
    double l, r;
    int lag;
    run_chain(NR_SPATIAL_HEADPHONES, 5.0f, &l, &r, &lag);
    CHECK(r > l * 1.4);                 /* louder in the right ear */
    CHECK(lag >= 25 && lag <= 33);      /* the left ear hears it about 0.66 ms (29 samples) later */
    run_chain(NR_SPATIAL_SPEAKERS, -5.0f, &l, &r, &lag);
    CHECK(l > r * 20);                  /* hard left on speakers */
}

/* Split screen: one sound, played for each player. Player 1 at the origin
 * looks ahead, player 2 20 m to the side looks the other way: the sound is to
 * player 1's right and, behind a wall or not, to player 2's right too. */
static void run_split(int mode, int channels, int only, bool wall, double rms[8])
{
    static const float wv[4][3] = { { 15, -9, -9 }, { 15, 9, -9 }, { 15, 9, 9 }, { 15, -9, 9 } };
    static const u32 wt[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
    static nr_spu_frame in[735];
    static s16 out[8192 * 8];
    nr_spatial_cfg cfg;
    nr_spatial *s;
    nr_spatial_listener l[NR_SPATIAL_LISTENERS];
    nr_spatial_source src[24];
    u32 n, i, f, got = 0;
    int k, nch;
    memset(&cfg, 0, sizeof(cfg));
    cfg.out_rate = 44100; cfg.out_channels = channels; cfg.mode = mode; cfg.raytrace = wall ? NR_RT_OCCLUSION : NR_RT_OFF; cfg.reverb_level = 1;
    s = nr_spatial_create(&cfg, NULL, 0);
    CHECK(s != NULL);
    memset(rms, 0, sizeof(double) * 8);
    if (!s) return;
    nch = nr_spatial_config(s)->out_channels;
    if (wall) nr_spatial_set_mesh(s, wv, 4, wt, 2, NULL);
    memset(l, 0, sizeof(l));
    l[0].valid = l[1].valid = true;
    l[0].right[0] = 1; l[0].up[1] = 1; l[0].fwd[2] = 1;
    l[1].pos[0] = 20; l[1].right[0] = -1; l[1].up[1] = 1; l[1].fwd[2] = -1;
    memset(src, 0, sizeof(src));
    for (k = 0; k < 2; k++) { src[k].placed = true; src[k].listener = (u8)k; src[k].pos[0] = 10; }
    srand(7);
    for (f = 0; f < 40; f++) {
        nr_spatial_update(s, l, src);
        memset(in, 0, sizeof(in));
        for (i = 0; i < 735; i++) in[i].v[only] = (s16)((rand() % 16001) - 8000);
        n = nr_spatial_process(s, in, 735, 0, out, 8192);
        if (f < 10) continue;
        for (i = 0; i < n; i++) for (k = 0; k < nch; k++) rms[k] += (double)out[i * (u32)nch + (u32)k] * out[i * (u32)nch + (u32)k];
        got += n;
    }
    for (k = 0; k < 8; k++) rms[k] = sqrt(rms[k] / got);
    nr_spatial_destroy(s);
}

static void test_split(void)
{
    double a[8], b[8];
    run_split(NR_SPATIAL_SPEAKERS, 2, 0, false, a);
    run_split(NR_SPATIAL_SPEAKERS, 2, 1, false, b);
    CHECK(NEAR(a[0] / a[1], 1, 0.02));      /* at player 1's right: the centre of the room */
    CHECK(b[1] > b[0] * 20);                /* at player 2's right: the right edge */
    run_split(NR_SPATIAL_HEADPHONES, 2, 0, false, a);
    run_split(NR_SPATIAL_HEADPHONES, 2, 1, false, b);
    CHECK(NEAR(a[0] / a[1], 1, 0.05) && b[1] > b[0] * 1.4);
    run_split(NR_SPATIAL_SPEAKERS, 8, 1, false, b);
    CHECK(b[7] > 100 && b[6] < b[7] / 20 && b[0] < b[7] / 20 && b[4] < b[7] / 20);   /* the right side speaker */
    /* the wall stands between the sound and player 2 only */
    run_split(NR_SPATIAL_SPEAKERS, 2, 0, false, a);
    run_split(NR_SPATIAL_SPEAKERS, 2, 0, true, b);
    CHECK(NEAR(b[0] / a[0], 1, 0.1));
    run_split(NR_SPATIAL_SPEAKERS, 2, 1, false, a);
    run_split(NR_SPATIAL_SPEAKERS, 2, 1, true, b);
    CHECK(b[1] < a[1] * 0.4);
}

int main(void)
{
    test_panning();
    test_halves();
    test_rays();
    test_materials();
    test_mesh();
    test_opts();
    test_chain();
    test_split();
    printf("audio3d: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
