/* Regression tests for the defects fixed on the claude-fixes branch:
 * parsers fed with hostile sizes, configuration rewriting, memory-card files
 * that must never be overwritten and snapshot validation. */
#include "../src/common/common.h"
#include "../src/formats/formats.h"
#include "../src/input/hidparse.h"
#include "../src/psx/psx.h"
#include "../src/app/audio_sync.h"
#include "../src/app/app.h"
#include "../src/disc/disc.h"
#include "../src/common/crash.h"
#include "../src/render/upscale.h"
#include "../src/render/fsr1.h"
#include "../src/render/cas.h"
#include "../src/render/ffx.h"
#include "../src/render/fxaa.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); failures++; } } while (0)

static void put_tag(u8 *p, const char *t) { p[0] = (u8)t[3]; p[1] = (u8)t[2]; p[2] = (u8)t[1]; p[3] = (u8)t[0]; }

static void test_ctrl(void)
{
    u8 d[0x80];
    u32 sz = 0;
    u8 *r;
    memset(d, 0, sizeof(d));
    /* SHOC/SHDR announcing a 4 GiB resource, then SDAT data: used to allocate
     * res_size + 1 = 0 bytes and copy the data past it */
    put_tag(d, "SHOC"); nr_wr32(d + 4, 0x24); put_tag(d + 0x10, "SHDR"); put_tag(d + 0x18, "TxtR"); nr_wr32(d + 0x20, 0xFFFFFFFFu);
    put_tag(d + 0x24, "SHOC"); nr_wr32(d + 0x28, 0x30); put_tag(d + 0x34, "SDAT");
    r = nr_ctrl_extract(d, 0x54, "TxtR", 0, &sz);
    CHECK(r == NULL);
    free(r);
    /* a chunk size that makes off + size wrap around used to loop forever */
    memset(d, 0, sizeof(d));
    put_tag(d, "ABCD"); nr_wr32(d + 4, 0x10);
    put_tag(d + 0x10, "EFGH"); nr_wr32(d + 0x14, 0xFFFFFFF0u);
    r = nr_ctrl_extract(d, sizeof(d), "TxtR", 0, &sz);
    CHECK(r == NULL);
    free(r);
    {
        FILE *f = tmpfile();
        if (f) { nr_ctrl_dump(d, sizeof(d), f); nr_swvr_dump(d, sizeof(d), f); fclose(f); }   /* must return */
    }
}

static void test_hid(void)
{
    /* Usage Page (Generic Desktop), Usage (Game Pad), Collection (Application),
     * Report Size 1, Report Count 0xFFFFFFFF, Input (Data,Var,Abs), End Collection */
    static const u8 desc[] = { 0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0x75, 0x01, 0x97, 0xFF, 0xFF, 0xFF, 0xFF, 0x81, 0x02, 0xC0 };
    nr_hid_layout l;
    CHECK(!nr_hid_parse(desc, sizeof(desc), &l));
}

static bool file_is(const char *path, const char *text)
{
    u8 *d;
    long n = nr_read_file(path, &d);
    bool ok = n >= 0 && (size_t)n == strlen(text) && memcmp(d, text, (size_t)n) == 0;
    free(d);
    return ok;
}

static bool write_text(const char *path, const char *text) { return nr_write_file(path, text, strlen(text)); }

static void test_config(void)
{
    const char *path = "regression-config.ini";
    nr_config *c;
    /* a commented example and an active line: only the active one changes */
    CHECK(write_text(path, "[game]\n; disc = example\ndisc = old\n"));
    CHECK(nr_config_update_file(path, "game.disc", "new"));
    CHECK(file_is(path, "[game]\n; disc = example\ndisc = new\n"));
    /* only a commented example: it is reused */
    CHECK(write_text(path, "[game]\n; disc = example\n"));
    CHECK(nr_config_update_file(path, "game.disc", "new"));
    CHECK(file_is(path, "[game]\ndisc = new\n"));
    /* a new key goes after the last key of the section, not after the
     * comment that introduces the next section */
    CHECK(write_text(path, "[a]\nx = 1\n\n; next section\n[b]\ny = 2\n"));
    CHECK(nr_config_update_file(path, "a.z", "3"));
    CHECK(file_is(path, "[a]\nx = 1\nz = 3\n\n; next section\n[b]\ny = 2\n"));
    /* outer spaces survive a round trip */
    CHECK(nr_config_update_file(path, "a.s", "  padded  "));
    c = nr_config_load(path);
    CHECK(c && strcmp(nr_config_get(c, "a.s", ""), "  padded  ") == 0);
    nr_config_free(c);
    nr_remove(path);
}

static void test_memcard(void)
{
    const char *path = "regression-card.mcr", *bak = "regression-card.mcr.bak";
    psx *p = psx_create();
    CHECK(p != NULL);
    if (!p) return;
    nr_remove(path); nr_remove(bak);
    /* a card of another size is kept as .bak, never overwritten */
    CHECK(nr_write_file(path, "not a memory card", 17));
    hle_set_memcard(p, 0, path);
    hle_flush_memcards(p);
    CHECK(file_is(bak, "not a memory card"));
    CHECK(nr_file_size(path) == 128 * 1024);
    psx_destroy(p);
    nr_remove(path); nr_remove(bak);
}

static void test_state(void)
{
    psx *p = psx_create();
    u8 *blob = NULL;
    size_t n = 0;
    CHECK(p != NULL);
    if (!p) return;
    CHECK(psx_state_save(p, &blob, &n));
    if (blob) {
        psx s;
        CHECK(psx_state_load(p, blob, n));
        /* corrupt the CD-ROM data FIFO length: the snapshot must be refused */
        memcpy(&s, blob + 16, sizeof(s));
        s.cd.data_len = 100000;
        memcpy(blob + 16, &s, sizeof(s));
        CHECK(!psx_state_load(p, blob, n));
        free(blob);
    }
    psx_destroy(p);
}

static void test_audio_drop(void)
{
    static s16 in[2 * 100], out[2 * 400];
    nr_audio_sync s;
    int i;
    for (i = 0; i < 100; i++) { in[i * 2] = (s16)(1000 + i); in[i * 2 + 1] = (s16)(-1000 - i); }
    nr_audio_sync_init(&s, 100);
    nr_audio_sync_process(&s, in, 100, 100, out, 400);
    CHECK(nr_audio_sync_process(&s, in, 100, 1000, out, 400) == 0);   /* dropped */
    /* the next block starts from the last frame of the dropped one */
    CHECK(nr_audio_sync_process(&s, in, 100, 100, out, 400) > 0);
    CHECK(out[0] == in[99 * 2] && out[1] == in[99 * 2 + 1]);
}

/* data file: n raw Mode 2 sectors with the sync pattern; audio file: n
 * sectors whose 16-bit samples count up from 'seed' */
static bool make_bin(const char *path, u32 n, bool audio, int seed)
{
    u8 *b = (u8 *)calloc(n, 2352);
    u32 i, k;
    bool ok;
    if (!b) return false;
    for (i = 0; i < n; i++) {
        u8 *s = b + (size_t)i * 2352;
        if (audio) for (k = 0; k < 1176; k++) nr_wr16(s + k * 2, (u16)(seed + i * 1176 + k));
        else { memset(s + 1, 0xFF, 10); s[15] = 2; s[18] = s[22] = 8; }
    }
    ok = nr_write_file(path, b, (size_t)n * 2352);
    free(b);
    return ok;
}

static void test_multitrack(void)
{
    static const char *cue1 =
        "FILE \"rt-data.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n"
        "FILE \"rt-audio.bin\" BINARY\n  TRACK 02 AUDIO\n    INDEX 00 00:00:00\n    INDEX 01 00:02:00\n";
    static const char *cue2 =
        "FILE \"rt-one.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n"
        "  TRACK 02 AUDIO\n    PREGAP 00:02:00\n    INDEX 01 00:00:40\n";
    char err[256];
    nr_disc *d;
    u32 lba;
    bool audio;
    u8 raw[2352];
    /* redump style: one file per track, track 2 with a 2-second INDEX 00 */
    CHECK(make_bin("rt-data.bin", 40, false, 0) && make_bin("rt-audio.bin", 150 + 75, true, 7));
    CHECK(write_text("rt-multi.cue", cue1));
    d = nr_disc_open("rt-multi.cue", err, sizeof(err));
    CHECK(d != NULL);
    if (d) {
        CHECK(nr_disc_track_count(d) == 2);
        CHECK(nr_disc_track_info(d, 2, &lba, &audio) && lba == 40 + 150 && audio);
        CHECK(nr_disc_sector_count(d) == 40 + 150 + 75);
        CHECK(nr_disc_track_at(d, 39) == 1 && nr_disc_track_at(d, 190) == 2);
        CHECK(nr_disc_lba_is_audio(d, 190) && !nr_disc_lba_is_audio(d, 10));
        CHECK(nr_disc_read_raw(d, 190, raw) && nr_rd16(raw) == (u16)(7 + 150 * 1176));
        nr_disc_close(d);
    }
    /* one file with both tracks, PREGAP (not stored) before track 2 */
    CHECK(make_bin("rt-one.bin", 40 + 20, false, 0));
    CHECK(write_text("rt-one.cue", cue2));
    d = nr_disc_open("rt-one.cue", err, sizeof(err));
    CHECK(d != NULL);
    if (d) {
        CHECK(nr_disc_track_info(d, 2, &lba, &audio) && lba == 40 + 150 && audio);
        CHECK(nr_disc_sector_count(d) == 40 + 150 + 20);
        CHECK(nr_disc_read_raw(d, 45, raw) && raw[0] == 0 && raw[15] == 0);   /* pregap: silence */
        nr_disc_close(d);
    }
    /* CD-DA playback of track 2 through the drive into the SPU input */
    d = nr_disc_open("rt-multi.cue", err, sizeof(err));
    if (d) {
        psx *p = psx_create();
        if (p) {
            s16 l, r;
            int k;
            psx_attach_disc(p, d);
            cdrom_write(p, 0, 0); cdrom_write(p, 2, 0x02);    /* parameter: track 2 (BCD) */
            cdrom_write(p, 1, 0x03);                          /* Play */
            cdrom_event(p);
            CHECK(p->cd.playing);
            for (k = 0; k < 2; k++) cdrom_read_event(p);
            cdrom_audio_pop(p, &l, &r);
            CHECK(l == (s16)(7 + 150 * 1176) && r == (s16)(7 + 150 * 1176 + 1));
            /* GetTN: first 01, last 02 */
            cdrom_write(p, 0, 1); cdrom_write(p, 3, 0x07); cdrom_write(p, 0, 0);   /* acknowledge INT */
            cdrom_write(p, 1, 0x13);
            cdrom_event(p);
            CHECK(p->cd.resp[1] == 0x01 && p->cd.resp[2] == 0x02);
            psx_destroy(p);
        }
        nr_disc_close(d);
    }
    nr_remove("rt-data.bin"); nr_remove("rt-audio.bin"); nr_remove("rt-one.bin");
    nr_remove("rt-multi.cue"); nr_remove("rt-one.cue");
}

static void test_xa(void)
{
    static u8 raw[2352];
    static s16 out[18 * 8 * 28];
    s32 old[2] = { 0, 0 }, older[2] = { 0, 0 };
    bool stereo;
    u32 rate;
    int n, g;
    /* 4-bit mono 37800 Hz, filter 0, shift 0: sample = nibble << 12 */
    memset(raw, 0, sizeof(raw));
    raw[19] = 0x00;
    for (g = 0; g < 18; g++) raw[24 + g * 128 + 16] = 0x21;   /* block 0 sample 0 = 1, block 1 sample 0 = 2 */
    n = cdrom_xa_decode(raw, old, older, out, &stereo, &rate);
    CHECK(n == 18 * 8 * 28 && !stereo && rate == 37800);
    CHECK(out[0] == 4096 && out[28] == 8192);
    /* stereo 18900 Hz: block 0 -> left, block 1 -> right, interleaved */
    memset(old, 0, sizeof(old)); memset(older, 0, sizeof(older));
    raw[19] = 0x05;
    n = cdrom_xa_decode(raw, old, older, out, &stereo, &rate);
    CHECK(n == 18 * 4 * 28 && stereo && rate == 18900);
    CHECK(out[0] == 4096 && out[1] == 8192);
    /* filter 1 (60/64): the second sample follows the first */
    memset(old, 0, sizeof(old)); memset(older, 0, sizeof(older));
    memset(raw + 24, 0, 2304);
    raw[19] = 0x00;
    raw[24 + 4] = 0x10;                     /* block 0: filter 1, shift 0 */
    raw[24 + 16] = 0x01;                    /* sample 0 = 4096, others 0 */
    cdrom_xa_decode(raw, old, older, out, &stereo, &rate);
    CHECK(out[0] == 4096 && out[1] == (4096 * 60 + 32) >> 6);
}

static void test_upscale(void)
{
    static const struct { u32 vendor; const char *name; int rtx, rdna; } k[] = {
        { 0x10DE, "NVIDIA GeForce RTX 2060 SUPER", 20, 0 },
        { 0x10DE, "NVIDIA GeForce RTX 3060", 30, 0 },
        { 0x10DE, "NVIDIA GeForce RTX 4090 Laptop GPU", 40, 0 },
        { 0x10DE, "NVIDIA GeForce RTX 5080", 50, 0 },
        { 0x10DE, "NVIDIA TITAN RTX", 20, 0 },
        { 0x10DE, "Quadro RTX 6000", 20, 0 },
        { 0x10DE, "NVIDIA RTX A4000", 30, 0 },
        { 0x10DE, "NVIDIA RTX 5000 Ada Generation", 40, 0 },
        { 0x10DE, "NVIDIA RTX PRO 6000 Blackwell Workstation Edition", 50, 0 },
        { 0x10DE, "NVIDIA GeForce GTX 1660 SUPER", 0, 0 },
        { 0x10DE, "NVIDIA GeForce MX450", 0, 0 },
        { 0x10DE, "Quadro P4000", 0, 0 },
        { 0x1002, "AMD Radeon RX 9070 XT", 0, 4 },
        { 0x1002, "AMD Radeon RX 9060 XT", 0, 4 },
        { 0x1002, "AMD Radeon AI PRO R9700", 0, 4 },
        { 0x1002, "AMD Radeon RX 7900 XTX", 0, 3 },
        { 0x1002, "AMD Radeon RX 6600", 0, 2 },
        { 0x1002, "AMD Radeon RX 5700 XT", 0, 0 },
        { 0x1002, "AMD Radeon(TM) 890M Graphics", 0, 3 },
        { 0x1002, "AMD Radeon RX 580", 0, 0 },
        { 0x8086, "Intel(R) Arc(TM) A770 Graphics", 0, 0 },
        { 0x1002, "RTX 4090 (name of another vendor)", 0, 0 },
        { 0, "NVIDIA GeForce RTX 4070", 40, 0 },
        { 0, "AMD Radeon RX 9070", 0, 4 },
    };
    nr_gpu_caps g;
    nr_gfx_settings s;
    char why[512];
    size_t i;
    int w, h;
    for (i = 0; i < NR_ARRAY_COUNT(k); i++) {
        nr_gpu_detect(k[i].vendor, k[i].name, &g);
        if (g.rtx_series != k[i].rtx || g.rdna != k[i].rdna) { fprintf(stderr, "FAIL gpu detect: %s -> RTX %d RDNA %d\n", k[i].name, g.rtx_series, g.rdna); failures++; }
    }
    /* which upscalers each GPU gets */
    nr_gpu_detect(0x10DE, "NVIDIA GeForce RTX 3060", &g);
    CHECK(nr_upscaler_gpu_ok(&g, GFX_UPSCALER_DLSS) && nr_upscaler_gpu_ok(&g, GFX_UPSCALER_FSR2) && nr_upscaler_gpu_ok(&g, GFX_UPSCALER_FSR3) && !nr_upscaler_gpu_ok(&g, GFX_UPSCALER_FSR4));
    nr_gpu_detect(0x10DE, "NVIDIA GeForce GTX 1080", &g);
    CHECK(!nr_upscaler_gpu_ok(&g, GFX_UPSCALER_DLSS) && nr_upscaler_gpu_ok(&g, GFX_UPSCALER_FSR3));
    nr_gpu_detect(0x1002, "AMD Radeon RX 9070 XT", &g);
    CHECK(nr_upscaler_gpu_ok(&g, GFX_UPSCALER_FSR4) && !nr_upscaler_gpu_ok(&g, GFX_UPSCALER_DLSS));
    nr_gpu_detect(0x1002, "AMD Radeon RX 6600", &g);
    CHECK(nr_upscaler_gpu_ok(&g, GFX_UPSCALER_FSR4));
    nr_gpu_detect(0x1002, "AMD Radeon RX 5700 XT", &g);
    CHECK(!nr_upscaler_gpu_ok(&g, GFX_UPSCALER_FSR4) && nr_upscaler_gpu_ok(&g, GFX_UPSCALER_FSR3));
    /* modes and ratios */
    CHECK(!nr_upscale_mode_ok(GFX_UPSCALER_FSR2, GFX_UPSCALE_NATIVE) && nr_upscale_mode_ok(GFX_UPSCALER_FSR3, GFX_UPSCALE_NATIVE) &&
          nr_upscale_mode_ok(GFX_UPSCALER_DLSS, GFX_UPSCALE_NATIVE));
    nr_upscale_input_size(GFX_UPSCALER_DLSS, GFX_UPSCALE_QUALITY, 1920, 1080, &w, &h);
    CHECK(w == 1280 && h == 720);
    nr_upscale_input_size(GFX_UPSCALER_FSR3, GFX_UPSCALE_BALANCED, 1700, 1700, &w, &h);
    CHECK(w == 1000 && h == 1000);
    nr_upscale_input_size(GFX_UPSCALER_FSR2, GFX_UPSCALE_PERFORMANCE, 2560, 1440, &w, &h);
    CHECK(w == 1280 && h == 720);
    /* the internal resolution for a window: whole multiples of the console's,
     * never less than the share of the mode */
    {
        static const struct { nr_gfx_upscaler u; nr_gfx_upscale_mode m; nr_gfx_aspect a; int w, h, max, scale; float out; } p[] = {
            { GFX_UPSCALER_DLSS, GFX_UPSCALE_QUALITY, GFX_AR_4_3, 1920, 1080, 8, 3, 4.5f },
            { GFX_UPSCALER_DLSS, GFX_UPSCALE_PERFORMANCE, GFX_AR_4_3, 1920, 1080, 8, 3, 4.5f },
            { GFX_UPSCALER_FSR3, GFX_UPSCALE_ULTRA_PERFORMANCE, GFX_AR_4_3, 1920, 1080, 8, 2, 4.5f },
            { GFX_UPSCALER_DLSS, GFX_UPSCALE_QUALITY, GFX_AR_16_9, 1920, 1080, 8, 4, 6.0f },       /* 1920 wide: 1440 lines, shown as 1080 */
            { GFX_UPSCALER_FSR2, GFX_UPSCALE_QUALITY, GFX_AR_4_3, 3840, 2160, 8, 6, 9.0f },
            { GFX_UPSCALER_FSR2, GFX_UPSCALE_QUALITY, GFX_AR_4_3, 3840, 2160, 2, 2, 6.0f },        /* little memory: three times at most */
            { GFX_UPSCALER_FSR3, GFX_UPSCALE_NATIVE, GFX_AR_4_3, 1920, 1080, 8, 5, 5.0f },
            { GFX_UPSCALER_FSR3, GFX_UPSCALE_QUALITY, GFX_AR_4_3, 200, 150, 8, 1, 1.0f },
        };
        for (i = 0; i < NR_ARRAY_COUNT(p); i++) {
            nr_gfx_defaults(&s);
            s.internal_scale = 7; s.antialias = 16; s.msaa = 4;
            s.upscaler = p[i].u; s.upscale_mode = p[i].m; s.aspect = p[i].a;
            nr_upscale_plan(&s, p[i].w, p[i].h, p[i].max);
            if (s.internal_scale != p[i].scale || fabsf(s.upscale_out - p[i].out) > 0.001f || s.antialias != 1 || s.msaa != 1) {
                fprintf(stderr, "FAIL plan %u: %dx to %.2f\n", (unsigned)i, s.internal_scale, (double)s.upscale_out);
                failures++;
            }
        }
        nr_gfx_defaults(&s);
        s.internal_scale = 7; s.antialias = 16;
        nr_upscale_plan(&s, 1920, 1080, 8);
        CHECK(s.internal_scale == 7 && s.antialias == 16 && s.upscale_out == 0.0f);
        s.upscaler = GFX_UPSCALER_DLSS;
        nr_upscale_plan(&s, 1920, 1080, 8);
        nr_upscale_lower(&s, 1);
        CHECK(s.internal_scale == 1 && s.upscale_out == 3.0f);
    }
#ifdef _WIN32
    /* the renderer; frame generation is not implemented */
    CHECK(!nr_upscaler_renderer_ok(GFX_UPSCALER_DLSS, "d3d11") && !nr_upscaler_renderer_ok(GFX_UPSCALER_FSR3, "d3d11") &&
          nr_upscaler_renderer_ok(GFX_UPSCALER_FSR3, "d3d12") && nr_upscaler_renderer_ok(GFX_UPSCALER_DLSS, "d3d12") &&
          nr_upscaler_renderer_ok(GFX_UPSCALER_FSR3, "vulkan") && nr_upscaler_renderer_ok(GFX_UPSCALER_DLSS, "vulkan") &&
          !nr_upscaler_renderer_ok(GFX_UPSCALER_DLSS, "opengl") && !nr_upscaler_renderer_ok(GFX_UPSCALER_OFF, "d3d12"));
    CHECK(strcmp(nr_upscaler_library(GFX_UPSCALER_FSR2, "vulkan"), nr_upscaler_library(GFX_UPSCALER_FSR2, "d3d12")) != 0 &&
          strcmp(nr_upscaler_library(GFX_UPSCALER_DLSS, "vulkan"), nr_upscaler_library(GFX_UPSCALER_DLSS, "d3d12")) == 0);
    nr_gpu_detect(0x10DE, "NVIDIA GeForce RTX 5090", &g);
    CHECK(nr_frame_gen_max(&g, GFX_UPSCALER_DLSS, "d3d12") == GFX_FG_OFF);
    /* sanitize: what this build was made without is turned off, with the reason */
    nr_gfx_defaults(&s);
    s.upscaler = GFX_UPSCALER_DLSS; s.frame_gen = GFX_FG_4X; s.fsr1 = true;
    CHECK(nr_upscale_sanitize(&s, &g, "d3d12", why, sizeof(why)) && s.frame_gen == GFX_FG_OFF && strstr(why, "frame generation"));
    if (nr_upscaler_backend_available(GFX_UPSCALER_DLSS)) CHECK(s.upscaler == GFX_UPSCALER_DLSS && !s.fsr1 && strstr(why, "FSR 1.0"));
    else CHECK(s.upscaler == GFX_UPSCALER_OFF && s.fsr1 && strstr(why, "NR_DLSS"));
    s.upscaler = GFX_UPSCALER_FSR4;
    CHECK(nr_upscale_sanitize(&s, &g, "d3d12", why, sizeof(why)) && s.upscaler == GFX_UPSCALER_OFF && strstr(why, "not supported by this GPU"));
    s.upscaler = GFX_UPSCALER_FSR2; s.upscale_mode = GFX_UPSCALE_NATIVE;
    CHECK(nr_upscale_sanitize(&s, &g, "opengl", why, sizeof(why)) && s.upscaler == GFX_UPSCALER_OFF && strstr(why, "Direct3D 12"));
#else
    /* Linux: DLSS on Vulkan and nothing else */
    CHECK(nr_upscaler_renderer_ok(GFX_UPSCALER_DLSS, "vulkan") && !nr_upscaler_renderer_ok(GFX_UPSCALER_FSR3, "vulkan") &&
          !nr_upscaler_renderer_ok(GFX_UPSCALER_DLSS, "opengl") && !nr_upscaler_renderer_ok(GFX_UPSCALER_DLSS, "d3d12"));
    nr_gpu_detect(0x10DE, "NVIDIA GeForce RTX 5090", &g);
    nr_gfx_defaults(&s);
    s.upscaler = GFX_UPSCALER_FSR3;
    CHECK(nr_upscale_sanitize(&s, &g, "vulkan", why, sizeof(why)) && s.upscaler == GFX_UPSCALER_OFF && strstr(why, "Windows only"));
#endif
    /* MSAA: GPU renderers, combined with SSAA */
    nr_gfx_defaults(&s);
    CHECK(s.msaa == 1 && nr_gfx_msaa_max("software") == 1 && nr_gfx_msaa_max("opengl") == 8);
    CHECK(nr_gfx_parse(&s, "msaa", "4") && s.msaa == 4 && nr_gfx_parse(&s, "msaa", "3") && s.msaa == 1);
    s.msaa = 8; s.antialias = 4;
    CHECK(nr_gfx_msaa_sanitize(&s, "software", why, sizeof(why)) && s.msaa == 1 && s.antialias == 4);
    s.msaa = 4;
    CHECK(!nr_gfx_msaa_sanitize(&s, "d3d11", why, sizeof(why)) && s.msaa == 4);
    CHECK(nr_gfx_msaa_backend_available() && !nr_upscaler_backend_available(GFX_UPSCALER_OFF));
    CHECK(nr_upscaler_backend_available(GFX_UPSCALER_FSR2) == nr_upscaler_backend_available(GFX_UPSCALER_FSR4));
    /* configuration names */
    CHECK(nr_gfx_parse(&s, "upscaler", "fsr4") && s.upscaler == GFX_UPSCALER_FSR4 && strcmp(nr_upscaler_name(s.upscaler), "fsr4") == 0);
    CHECK(nr_gfx_parse(&s, "frame_gen", "3x") && s.frame_gen == GFX_FG_3X && nr_gfx_parse(&s, "upscale_mode", "ultra_performance") &&
          s.upscale_mode == GFX_UPSCALE_ULTRA_PERFORMANCE);
    CHECK(nr_gfx_parse(&s, "dlss_model", "m") && s.dlss_model == GFX_DLSS_MODEL_M && strcmp(nr_dlss_model_name(s.dlss_model), "m") == 0);
    CHECK(nr_gfx_parse(&s, "dlss_model", "transformer") && s.dlss_model == GFX_DLSS_MODEL_DEFAULT);      /* the names before the integration */
}

static void test_fsr1(void)
{
    nr_gfx_settings s;
    char why[512];
    nr_gfx_defaults(&s);
    CHECK(!s.fsr1 && s.fsr1_sharpness > 0.19f && s.fsr1_sharpness < 0.21f);
    /* renderers: OpenGL and Direct3D 10/11/12; not Direct3D 9 nor software */
    CHECK(nr_fsr1_renderer_ok("opengl") && nr_fsr1_renderer_ok("d3d10") && nr_fsr1_renderer_ok("D3D11") &&
          nr_fsr1_renderer_ok("d3d12") && nr_fsr1_renderer_ok("vulkan") && nr_fsr1_renderer_ok("auto"));
    CHECK(!nr_fsr1_renderer_ok("d3d9") && !nr_fsr1_renderer_ok("software") && !nr_fsr1_renderer_ok(NULL));
    /* upscaling only */
    CHECK(nr_fsr1_applies(640, 480, 1920, 1080) && !nr_fsr1_applies(1280, 960, 1280, 960) && !nr_fsr1_applies(1280, 960, 1024, 768));
    CHECK(nr_fsr1_clamp_sharpness(-1.0f) == 0.0f && nr_fsr1_clamp_sharpness(5.0f) == 2.0f && nr_fsr1_clamp_sharpness(0.5f) == 0.5f);
    /* config: "fsr1" keeps bilinear as the fallback filter */
    CHECK(nr_gfx_parse(&s, "scaling", "fsr1") && s.fsr1 && s.scaling == GFX_SCALE_BILINEAR);
    CHECK(nr_gfx_parse(&s, "fsr1_sharpness", "9") && s.fsr1_sharpness == 2.0f);
    CHECK(nr_fsr1_sanitize(&s, "d3d9", true, why, sizeof(why)) && !s.fsr1 && strstr(why, "Direct3D"));
    s.fsr1 = true;
    CHECK(!nr_fsr1_sanitize(&s, "opengl", true, why, sizeof(why)) && s.fsr1);
    CHECK(nr_fsr1_sanitize(&s, "opengl", false, why, sizeof(why)) && !s.fsr1);
    CHECK(nr_gfx_parse(&s, "scaling", "sharp") && !s.fsr1 && s.scaling == GFX_SCALE_SHARP_BILINEAR);
    /* runs only when the build embeds the AMD code (-DNR_FSR=ON) */
#ifdef NR_FSR_SDK
    CHECK(nr_fsr1_backend_available() && nr_ffx_source(NR_FFX_FSR_A) && strstr(nr_ffx_source(NR_FFX_FSR1_H), "FsrEasuCon"));
#else
    CHECK(!nr_fsr1_backend_available() && !nr_ffx_source(NR_FFX_FSR_A) && !nr_ffx_source(NR_FFX_FSR1_H));
#endif
}

/* FXAA: a staircase edge gets intermediate values, flat areas and the
 * console's dither (one 15-bit step in the dark) are left alone */
static void test_fxaa(void)
{
    enum { W = 32, H = 32 };
    static u32 src[W * H], dst[W * H];
    int x, y, mid = 0, changed_flat = 0, changed_dither = 0;
    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++) {
            u32 v;
            if (x < 16) v = (x / 1 > y / 4 + 4) ? 0xFFFFFFFFu : 0xFF000000u;   /* staircase: 4 rows per step */
            else v = 0xFF000000u | (((x + y) & 1) ? 0x404040u : 0x383838u);   /* dark dither, 8/255 apart */
            src[y * W + x] = v;
        }
    nr_fxaa(src, dst, W, H, NULL);
    for (y = 1; y < H - 1; y++)
        for (x = 1; x < W - 1; x++) {
            u32 a = src[y * W + x], b = dst[y * W + x];
            int r = (int)(b & 0xFF);
            if (x < 15 && r > 16 && r < 239) mid++;
            if (x < 15 && (a == b) == false && ((src[y * W + x - 1] == a) && (src[y * W + x + 1] == a) && (src[(y - 1) * W + x] == a) && (src[(y + 1) * W + x] == a)))
                changed_flat++;
            if (x > 17 && a != b) changed_dither++;
            CHECK((b & 0xFF000000u) == (a & 0xFF000000u));
        }
    CHECK(mid > 8);              /* the steps are smoothed */
    CHECK(changed_flat == 0);    /* a pixel with equal neighbours stays */
    CHECK(changed_dither == 0);  /* the dither is below the thresholds */
    CHECK(nr_fxaa_step(0) == 1.0f && nr_fxaa_step(NR_FXAA_STEPS - 1) == 8.0f && nr_fxaa_step(NR_FXAA_STEPS) == 0.0f);
}

static void test_ffx(void)
{
    nr_gfx_settings s;
    nr_ffx_plan p;
    const char *parts[3] = { "ab", "", "cde" };
    char *j;
    /* joining shader parts */
    j = nr_ffx_join(parts, 3);
    CHECK(j && strcmp(j, "abcde") == 0);
    free(j);
    parts[1] = NULL;
    CHECK(nr_ffx_join(parts, 3) == NULL && nr_ffx_join(NULL, 1) == NULL);
    j = nr_ffx_join(parts, 0);
    CHECK(j && j[0] == 0);
    free(j);
    CHECK(nr_ffx_source(NR_FFX_SRC_COUNT) == NULL);
    /* the grading pass before FSR 1.0 / CAS is skipped only when neutral */
    nr_gfx_defaults(&s);
    CHECK(nr_gfx_grading_identity(&s));
    s.gamma = 1.1f; CHECK(!nr_gfx_grading_identity(&s)); s.gamma = 1.0f;
    s.tonemap = GFX_TM_ACES; CHECK(!nr_gfx_grading_identity(&s)); s.tonemap = GFX_TM_OFF;
    /* FSR 1.0 only when it enlarges and the renderer built it */
    nr_gfx_defaults(&s);
    s.fsr1 = true;
    p = nr_ffx_plan_frame(&s, true, true, 320, 240, 960, 720);
    CHECK(p.fsr1 && !p.cas);
    p = nr_ffx_plan_frame(&s, false, true, 320, 240, 960, 720);
    CHECK(!p.fsr1 && !p.cas);
    p = nr_ffx_plan_frame(&s, true, true, 1280, 960, 640, 480);
    CHECK(!p.fsr1 && !p.cas);
    p = nr_ffx_plan_frame(&s, true, true, 640, 480, 640, 480);
    CHECK(!p.fsr1);
    /* CAS never with FSR 1.0 selected, even when FSR does not apply */
    s.cas = true;
    p = nr_ffx_plan_frame(&s, true, true, 1280, 960, 640, 480);
    CHECK(!p.fsr1 && !p.cas);
    s.fsr1 = false;
    p = nr_ffx_plan_frame(&s, true, true, 320, 240, 960, 720);
    CHECK(!p.fsr1 && p.cas);
    p = nr_ffx_plan_frame(&s, true, false, 320, 240, 960, 720);
    CHECK(!p.cas);
    p = nr_ffx_plan_frame(&s, true, true, 320, 240, 0, 720);
    CHECK(!p.cas);
}

static void test_cas_aniso(void)
{
    nr_gfx_settings s;
    char why[512];
    nr_gfx_defaults(&s);
    CHECK(!s.cas && s.cas_sharpness == 0.5f && s.anisotropy == 1);
    /* CAS: GPU renderers including Direct3D 9; never with FSR 1.0; drawn only by
     * builds that embed the AMD code (-DNR_CAS=ON) */
    CHECK(nr_cas_renderer_ok("d3d9") && nr_cas_renderer_ok("opengl") && nr_cas_renderer_ok("vulkan") && nr_cas_renderer_ok("d3d12") && nr_cas_renderer_ok("auto") &&
          !nr_cas_renderer_ok("software") && !nr_cas_renderer_ok(NULL));
    CHECK(nr_cas_clamp_sharpness(-0.5f) == 0.0f && nr_cas_clamp_sharpness(3.0f) == 1.0f);
    s.cas = true;
    CHECK(nr_cas_sanitize(&s, "software", why, sizeof(why)) && !s.cas && strstr(why, "GPU renderer"));
    s.cas = true; s.fsr1 = true;
    CHECK(nr_cas_sanitize(&s, "d3d11", why, sizeof(why)) && !s.cas && strstr(why, "RCAS"));
    s.cas = true; s.fsr1 = false;
#ifdef NR_CAS_SDK
    CHECK(!nr_cas_sanitize(&s, "d3d11", why, sizeof(why)) && s.cas && nr_cas_backend_available());
    CHECK(nr_ffx_source(NR_FFX_CAS_A) && strstr(nr_ffx_source(NR_FFX_CAS_H), "CasFilter"));
#else
    CHECK(nr_cas_sanitize(&s, "d3d11", why, sizeof(why)) && !s.cas && !nr_cas_backend_available() && strstr(why, "NR_CAS"));
    CHECK(!nr_ffx_source(NR_FFX_CAS_A) && !nr_ffx_source(NR_FFX_CAS_H));
#endif
    CHECK(nr_gfx_parse(&s, "cas", "1") && s.cas && nr_gfx_parse(&s, "cas_sharpness", "0.8") && s.cas_sharpness > 0.79f && s.cas_sharpness < 0.81f);
    /* anisotropic filtering: 2..16x, GPU renderers, with a texture filter */
    CHECK(nr_gfx_aniso_max("software") == 1 && nr_gfx_aniso_max("d3d9") == 16 && nr_gfx_aniso_max("opengl") == 16);
    CHECK(nr_gfx_parse(&s, "anisotropy", "16") && s.anisotropy == 16 && nr_gfx_parse(&s, "anisotropy", "3") && s.anisotropy == 1);
    s.anisotropy = 16; s.texture_filter = 0;
    CHECK(nr_gfx_aniso_sanitize(&s, "d3d11", why, sizeof(why)) && s.anisotropy == 1 && strstr(why, "texture filter"));
    s.anisotropy = 16; s.texture_filter = 1;
    CHECK(nr_gfx_aniso_sanitize(&s, "software", why, sizeof(why)) && s.anisotropy == 1 && strstr(why, "GPU renderer"));
    s.anisotropy = 8;
    CHECK(!nr_gfx_aniso_sanitize(&s, "opengl", why, sizeof(why)) && s.anisotropy == 8 && !why[0]);
}

int main(void)
{
    nr_log_set_level(NR_LOG_ERROR);
    test_upscale();
    test_fsr1();
    test_ffx();
    test_fxaa();
    test_cas_aniso();
    {
        /* crash report: header, cause, log tail and where to report */
        u8 *t;
        long n;
        nr_crash_init("nrtest", ".");
        NR_ERR("test", "line kept for the report");
        CHECK(nr_crash_write_report("rt-crash.txt", "test cause"));
        n = nr_read_file("rt-crash.txt", &t);
        CHECK(n > 0 && strstr((char *)t, "test cause") && strstr((char *)t, "line kept for the report") &&
              strstr((char *)t, nr_issues_url()) && strstr((char *)t, NR_VERSION_STRING));
        free(t);
        nr_remove("rt-crash.txt");
    }
    test_multitrack();
    test_xa();
    test_ctrl();
    test_hid();
    test_config();
    test_memcard();
    test_state();
    test_audio_drop();
    if (failures) { fprintf(stderr, "regressions: %d failure(s)\n", failures); return 1; }
    puts("regressions: passed");
    return 0;
}
