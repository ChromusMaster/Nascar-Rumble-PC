/* Asset packs and the formats they use, with synthetic data only (no game
 * data): PNG write/read, WAV reading, SPU-ADPCM encoding, the re-encoding of
 * the streams of an EA .AV file, the SPU sample hash, texture identification
 * and replacement (texrep.h) and the named cheat values. */
#include "../src/common/common.h"
#include "../src/formats/formats.h"
#include "../src/mods/assets.h"
#include "../src/render/texrep.h"
#include "../src/app/gamestate.h"

#include <math.h>
#include <stdio.h>
#ifdef _WIN32
#include <direct.h>
#define rm_dir _rmdir
#else
#include <unistd.h>
#define rm_dir rmdir
#endif
#include <stdlib.h>
#include <string.h>

static int failures, checks;
#define CHECK(x) do { checks++; if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); failures++; } } while (0)

static void test_png(void)
{
    u32 img[6 * 4], *back;
    long n;
    u8 *data;
    int i, w = 0, h = 0;
    for (i = 0; i < 24; i++) img[i] = (u32)(i * 10) | ((u32)(255 - i) << 8) | ((u32)(i * 3) << 16) | ((u32)(i % 3 == 0 ? 0 : i * 9) << 24);
    CHECK(nr_write_png_rgba("nrtest_a.png", img, 6, 4));
    n = nr_read_file("nrtest_a.png", &data);
    CHECK(n > 0);
    back = n > 0 ? nr_read_png(data, (size_t)n, &w, &h) : NULL;
    CHECK(back && w == 6 && h == 4 && memcmp(back, img, sizeof(img)) == 0);
    free(back);
    if (n > 0) { data[n / 2] ^= 0xFF; back = nr_read_png(data, (size_t)n, &w, &h); CHECK(back == NULL); free(back); free(data); }
    remove("nrtest_a.png");
}

static void wav16(u8 *out, int ch, int rate, const s16 *pcm, u32 frames)
{
    u32 i, bytes = frames * (u32)ch * 2;
    memcpy(out, "RIFF", 4); nr_wr32(out + 4, 36 + bytes); memcpy(out + 8, "WAVEfmt ", 8);
    nr_wr32(out + 16, 16); nr_wr16(out + 20, 1); nr_wr16(out + 22, (u16)ch); nr_wr32(out + 24, (u32)rate);
    nr_wr32(out + 28, (u32)rate * (u32)ch * 2); nr_wr16(out + 32, (u16)(ch * 2)); nr_wr16(out + 34, 16);
    memcpy(out + 36, "data", 4); nr_wr32(out + 40, bytes);
    for (i = 0; i < frames * (u32)ch; i++) nr_wr16(out + 44 + i * 2, (u16)pcm[i]);
}

static double snr(const s16 *a, const s16 *b, int n)
{
    double s = 0, e = 0;
    int i;
    for (i = 0; i < n; i++) { s += (double)a[i] * a[i]; e += ((double)a[i] - b[i]) * ((double)a[i] - b[i]); }
    return e > 0 ? 10.0 * log10(s / e) : 99.0;
}

static void test_audio(void)
{
    static s16 sig[28 * 200], dec[28 * 200], st[1000 * 2];
    static u8 adpcm[16 * 200], wav[44 + 4000];
    nr_adpcm_state e = { 0, 0 }, d = { 0, 0 };
    int i, ch = 0, rate = 0;
    u32 frames = 0;
    s16 *pcm;
    for (i = 0; i < 28 * 200; i++) sig[i] = (s16)(9000.0 * sin(i * 0.05) + 3000.0 * sin(i * 0.31));
    for (i = 0; i < 200; i++) nr_adpcm_encode_block(sig + i * 28, (u8)(i == 199 ? 1 : 0), &e, adpcm + i * 16);
    for (i = 0; i < 200; i++) nr_adpcm_decode_block(adpcm + i * 16, true, &d, dec + i * 28);
    CHECK(snr(sig, dec, 28 * 200) > 25.0);
    CHECK(adpcm[199 * 16 + 1] == 1 && adpcm[16 + 1] == 0);
    /* WAV reading */
    for (i = 0; i < 1000; i++) { st[i * 2] = (s16)(i * 7); st[i * 2 + 1] = (s16)(-i * 5); }
    wav16(wav, 2, 22050, st, 1000);
    pcm = nr_wav_read(wav, 44 + 4000, &ch, &rate, &frames);
    CHECK(pcm && ch == 2 && rate == 22050 && frames == 1000 && pcm[999 * 2] == 999 * 7 && pcm[999 * 2 + 1] == -999 * 5);
    free(pcm);
    wav[20] = 3;   /* float samples: not supported */
    CHECK(nr_wav_read(wav, 44 + 4000, &ch, &rate, &frames) == NULL);
    /* resampling to a length */
    {
        s16 out[3];
        nr_resample_fit(st, 1000, 2, 0, out, 3);
        CHECK(out[0] == 0 && out[2] == 999 * 7 && out[1] > 3400 && out[1] < 3600);
    }
    /* sample identity ignores the loop bits */
    {
        u8 a[32], b[32];
        memset(a, 0x11, sizeof(a)); a[1] = 0; a[17] = 1;
        memcpy(b, a, sizeof(b)); b[17] = 3;
        CHECK(nr_assets_sample_hash(a, 32) == nr_assets_sample_hash(b, 32));
        b[20] ^= 1;
        CHECK(nr_assets_sample_hash(a, 32) != nr_assets_sample_hash(b, 32));
    }
}

/* a synthetic .AV: SWVR "test.stream", 3 VAGM blocks of 16 ADPCM blocks per
 * channel, FILL to 0x6000 between groups */
static u32 make_av(u8 *buf, u32 cap)
{
    u32 off = 0, g;
    memset(buf, 0, cap);
    for (g = 0; g < 3; g++) {
        u32 per = 16 * 16, sz = 0x1C + per * 2;
        if (g == 0) {
            buf[off] = 'R'; buf[off + 1] = 'V'; buf[off + 2] = 'W'; buf[off + 3] = 'S';
            nr_wr32(buf + off + 4, 0x24);
            memcpy(buf + off + 0x14, "test.stream", 11);
            off += 0x24;
        }
        buf[off] = 'M'; buf[off + 1] = 'G'; buf[off + 2] = 'A'; buf[off + 3] = 'V';
        nr_wr32(buf + off + 4, sz);
        nr_wr16(buf + off + 0x14, 3); nr_wr16(buf + off + 0x16, (u16)g); nr_wr32(buf + off + 0x18, per);
        if (g == 2) { buf[off + 0x1C + per - 15] = 1; buf[off + 0x1C + 2 * per - 15] = 1; }   /* end flags */
        off += sz;
        /* FILL to the next 0x6000 */
        buf[off] = 'L'; buf[off + 1] = 'L'; buf[off + 2] = 'I'; buf[off + 3] = 'F';
        nr_wr32(buf + off + 4, 0x6000 - off % 0x6000);
        off += 0x6000 - off % 0x6000;
    }
    return off;
}

static void test_streams(void)
{
    static u8 av[0x6000 * 3];
    static s16 song[48 * 28 * 2 * 2];
    u32 len = make_av(av, sizeof(av)), frames = 48 * 28 * 2, i;
    const char *names[1] = { "TEST" };
    const s16 *pcm[1];
    int ch[1] = { 2 }, rate[1] = { NR_ASSETS_MUSIC_RATE * 2 };
    u8 flags_before = av[0x24 + 0x1C + 16 * 16 * 2 + 0x6000 * 2 - 0x6000 * 2];
    (void)flags_before;
    /* a song at twice the stream rate: resampled to the stream's rate */
    for (i = 0; i < frames; i++) { song[i * 2] = (s16)(8000.0 * sin(i * 0.02)); song[i * 2 + 1] = (s16)(-8000.0 * sin(i * 0.02)); }
    pcm[0] = song;
    CHECK(nr_assets_replace_streams(av, len, names, pcm, &frames, ch, rate, 1) == 1);
    /* decode the left channel of the first group back and compare */
    {
        nr_adpcm_state st = { 0, 0 };
        s16 out[16 * 28], want[48 * 28];
        u8 *l = av + 0x24 + 0x1C;
        for (i = 0; i < 16; i++) nr_adpcm_decode_block(l + i * 16, true, &st, out + i * 28);
        nr_resample_fit(song, frames, 2, 0, want, 48 * 28);   /* the whole song fits the 48 blocks */
        CHECK(snr(want, out, 16 * 28) > 20.0);
    }
    /* the end flags of the last blocks are kept */
    {
        u32 last = 0x6000 * 2 + 0x1C;
        CHECK(av[last + 16 * 16 - 15] == 1 && av[last + 2 * 16 * 16 - 15] == 1);
    }
    names[0] = "missing";
    CHECK(nr_assets_replace_streams(av, len, names, pcm, &frames, ch, rate, 1) == 0);
}

static char g_found[64];
static void find_png(void *user, const char *name, bool is_dir)
{
    size_t l = strlen(name);
    (void)user;
    if (!is_dir && l > 4 && strcmp(name + l - 4, ".png") == 0) nr_strlcpy(g_found, name, sizeof(g_found));
}

static void test_textures(void)
{
    static u16 vram[1024 * 512];
    static u32 green[64 * 32];
    nr_rcmd c;
    nr_texrep_image im;
    int i, x, y, w = 0, h = 0;
    char path[160];
    u8 *data;
    long n;
    u32 *d;
    /* a 4-bit picture of 32x16 texels at page (512, 0): 8x16 VRAM words */
    for (y = 0; y < 16; y++) for (x = 0; x < 8; x++) vram[y * 1024 + 512 + x] = (u16)(0x1111u * (u32)((x + y) & 15));
    for (i = 0; i < 16; i++) vram[480 * 1024 + i] = (u16)(i ? 0x7C00 + i : 0);   /* palette at (0, 480); entry 0 transparent */
    nr_texrep_reset();
    nr_mkdir("nrtest_dump");
    nr_texrep_set_dump("nrtest_dump");
    CHECK(nr_texrep_active());
    nr_texrep_vram_upload(512, 0, 8, 16);
    nr_texrep_vram_upload(0, 480, 16, 1);
    memset(&c, 0, sizeof(c));
    c.type = R_TRI; c.flags = RF_TEXTURED; c.tp_mode = 0; c.tp_x = 512; c.tp_y = 0; c.clut_x = 0; c.clut_y = 480;
    c.uv_min_u = 4; c.uv_min_v = 2; c.uv_max_u = 10; c.uv_max_v = 9;   /* a part of the picture */
    nr_texrep_resolve(vram, &c);
    CHECK(c.rep == 0);
    /* the whole upload was dumped, colour 0 transparent */
    g_found[0] = 0;
    nr_list_dir("nrtest_dump", find_png, NULL);
    CHECK(strlen(g_found) == 37);
    snprintf(path, sizeof(path), "nrtest_dump/%s", g_found);
    n = nr_read_file(path, &data);
    d = n > 0 ? nr_read_png(data, (size_t)n, &w, &h) : NULL;
    CHECK(d && w == 32 && h == 16 && (d[0] >> 24) == 0 && (d[4] >> 24) == 255);
    free(d);
    if (n > 0) free(data);
    remove(path);
    /* a 2x replacement under that name */
    for (i = 0; i < 64 * 32; i++) green[i] = 0xFF00FF00u;
    nr_mkdir("nrtest_pack");
    snprintf(path, sizeof(path), "nrtest_pack/%s", g_found);
    CHECK(nr_write_png_rgba(path, green, 64, 32));
    nr_texrep_reset();
    nr_texrep_load_dir("nrtest_pack", "test");
    nr_texrep_vram_upload(512, 0, 8, 16);
    nr_texrep_vram_upload(0, 480, 16, 1);
    nr_texrep_resolve(vram, &c);
    CHECK(c.rep == 1 && c.rep_u0 == 0 && c.rep_v0 == 0 && c.rep_w == 32 && c.rep_h == 16);
    CHECK(nr_texrep_placed() == 1 && nr_texrep_image_get(1, &im) && im.w == 64 && im.h == 32 && im.rgba[0] == 0xFF00FF00u);
    /* another palette: not this file */
    vram[480 * 1024 + 3] ^= 0x0421;
    nr_texrep_vram_upload(0, 480, 16, 1);
    nr_texrep_resolve(vram, &c);
    CHECK(c.rep == 0);
    /* the GPU draws over the picture: never replaced */
    vram[480 * 1024 + 3] ^= 0x0421;
    nr_texrep_vram_upload(0, 480, 16, 1);
    nr_texrep_vram_draw(512, 4, 515, 6);
    nr_texrep_resolve(vram, &c);
    CHECK(c.rep == 0);
    remove(path);
    /* <index>.png: every palette */
    snprintf(path, sizeof(path), "nrtest_pack/%.16s.png", g_found);
    CHECK(nr_write_png_rgba(path, green, 64, 32));
    nr_texrep_reset();
    nr_texrep_load_dir("nrtest_pack", "test");
    nr_texrep_vram_upload(512, 0, 8, 16);
    vram[480 * 1024 + 3] ^= 0x0421;
    nr_texrep_vram_upload(0, 480, 16, 1);
    nr_texrep_resolve(vram, &c);
    CHECK(c.rep == 1);
    remove(path);
    nr_texrep_reset();
    rm_dir("nrtest_dump");
    rm_dir("nrtest_pack");
}

/* laps and places belong to the players wherever they start: the same two
 * players in two grids, with the records in other places */
static void test_gamestate(void)
{
    static const u32 car[4] = { 0x80100000u, 0x80100200u, 0x80100400u, 0x80100600u };
    static const u32 rec[4] = { 0x80110000u, 0x801106ACu, 0x80120000u, 0x80110D58u };
    static const u8 order[2][4] = { { 2, 0, 3, 1 }, { 1, 3, 2, 0 } };   /* cars from first to last; 0 and 1 are the players */
    psx *p = psx_create();
    nr_gamestate g;
    u16 v = 0;
    int id1, id2, grid, k;
    CHECK(p != NULL);
    if (!p) return;
    id1 = nr_gamestate_cheat("p1_lap", 3, &v);
    CHECK(id1 >= 0 && v == 2);
    id2 = nr_gamestate_cheat("P2_LAP", 1, &v);
    CHECK(id2 >= 0 && id2 != id1 && v == 0);
    CHECK(nr_gamestate_cheat("p1_lap", 0, &v) < 0 && nr_gamestate_cheat("p1_lap", 100, &v) < 0 && nr_gamestate_cheat("speed", 5, &v) < 0);
    nr_gamestate_apply(p, id1, 2);                   /* no race: nothing to write */
    CHECK(!nr_gamestate_read(p, 0, &g) && nr_gamestate_racer(p, car[0]) == 0);
    for (grid = 0; grid < 2; grid++) {
        for (k = 0; k < 4; k++) {
            u32 r = rec[(k + grid) & 3];
            int c = order[grid][k];
            psx_ram_w8(p, car[c] + NR_GS_CAR_CONTROL, c < 2 ? 0x01 : 0x11);
            psx_ram_w16(p, car[c] + NR_GS_CAR_SPEED, (u16)(100 + c));
            psx_ram_w32(p, r + NR_GS_RACER_CAR, car[c]);
            psx_ram_w8(p, r + NR_GS_RACER_PLACE, (u8)k);
            psx_ram_w32(p, r + NR_GS_RACER_LAPS, (u32)(c + 1));
            psx_ram_w32(p, NR_GS_RACER_LIST + (u32)k * 4u, r);
        }
        psx_ram_w32(p, NR_GS_RACER_COUNT, 4);
        psx_ram_w32(p, NR_GS_PLAYER_CARS, car[0]);
        psx_ram_w32(p, NR_GS_PLAYER_CARS + 0x40u, car[1]);
        CHECK(nr_gamestate_read(p, 0, &g) && g.speed_mph == 100 && g.lap == 1 && g.position == (grid ? 4 : 2));
        CHECK(nr_gamestate_read(p, 1, &g) && g.speed_mph == 101 && g.lap == 2 && g.position == (grid ? 1 : 4));
        nr_gamestate_apply(p, id1, 7);
        CHECK(nr_gamestate_read(p, 0, &g) && g.lap == 7);
        CHECK(nr_gamestate_read(p, 1, &g) && g.lap == 2);
        nr_gamestate_apply(p, id2, 9);
        CHECK(nr_gamestate_read(p, 1, &g) && g.lap == 9);
        for (k = 0; k < 4; k++) if (order[grid][k] >= 2) CHECK(psx_ram_r32(p, nr_gamestate_racer(p, car[order[grid][k]]) + NR_GS_RACER_LAPS) == (u32)(order[grid][k] + 1));
    }
    psx_ram_w32(p, NR_GS_RACER_COUNT, 7);            /* not a race of this game: no lap, no place */
    CHECK(nr_gamestate_read(p, 0, &g) && g.lap == 0 && g.position == 0);
    psx_destroy(p);
}

int main(void)
{
    test_png();
    test_audio();
    test_streams();
    test_textures();
    test_gamestate();
    printf("assets: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
