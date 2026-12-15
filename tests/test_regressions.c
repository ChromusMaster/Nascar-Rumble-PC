/* Regression tests for the defects fixed on the claude-fixes branch:
 * parsers fed with hostile sizes, configuration rewriting, memory-card files
 * that must never be overwritten and snapshot validation. */
#include "../src/common/common.h"
#include "../src/formats/formats.h"
#include "../src/input/hidparse.h"
#include "../src/psx/psx.h"
#include "../src/app/audio_sync.h"
#include "../src/disc/disc.h"
#include "../src/common/crash.h"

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

int main(void)
{
    nr_log_set_level(NR_LOG_ERROR);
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
