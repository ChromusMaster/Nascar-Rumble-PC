/* Save states of the player (see savestate.h).
 *
 * The file: a header of 256 bytes, a picture of 160x120 (r, g, b), then a
 * snapshot as nr_app_state_get makes it. Numbers are little-endian.
 *
 *   000  "NRSS"                     01C  CRC32 of the snapshot
 *   004  version of this header     020  CRC32 of header (this field 0) and picture
 *   008  fingerprint of the build   024  1 = automatic, 2 = 16:9 picture
 *   00C  (0)                        028  SHA-1 of the executable (40 digits)
 *   010  time, seconds since 1970   050  version of the program (32 bytes)
 *   018  length of the snapshot     070  translation and mods (144 bytes) */
#include "savestate.h"
#include "../common/paths.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef NR_VERSION_STRING
#define NR_VERSION_STRING "dev"
#endif

#define HEAD 256u
#define PIC (NR_STATE_PIC_W * NR_STATE_PIC_H * 3u)
#define FRONT (HEAD + PIC)
#define VERSION 1u

static char g_folder[1024];

void nr_state_folder(const char *dir) { nr_strlcpy(g_folder, dir ? dir : "", sizeof(g_folder)); }

static void folder(char *out, size_t n)
{
    if (g_folder[0]) nr_strlcpy(out, g_folder, n);
    else nr_path_join(out, n, nr_data_dir(), "savestates");
}

void nr_state_path(int slot, char *out, size_t n)
{
    char dir[1100], name[64];
    folder(dir, sizeof(dir));
    if (slot == NR_STATE_AUTO) nr_strlcpy(name, "SLUS-01068_auto.nrs", sizeof(name));
    else if (slot == NR_STATE_BEFORE) nr_strlcpy(name, "SLUS-01068_auto_before.nrs", sizeof(name));
    else snprintf(name, sizeof(name), "SLUS-01068_%d.nrs", slot);
    nr_path_join(out, n, dir, name);
}

static u32 front_crc(const u8 *f)
{
    static const u8 none[4];
    u32 c = nr_crc32(0, f, 0x20);
    c = nr_crc32(c, none, 4);
    return nr_crc32(c, f + 0x24, FRONT - 0x24);
}

static void mods_text(const nr_app *a, char *out, size_t n)
{
    memset(out, 0, n);
    nr_strlcpy(out, a->opt.language, n);
    if (a->opt.mods_extra[0]) {
        size_t l = strlen(out);
        nr_strlcpy(out + l, "; ", n - l);
        l = strlen(out);
        nr_strlcpy(out + l, a->opt.mods_extra, n - l);
    }
}

/* ------------------------------------------------------------ looking */

static bool read_front(const char *path, u8 *f, u64 *size)
{
    FILE *fp = nr_fopen(path, "rb");
    bool ok;
    if (!fp) return false;
    ok = fread(f, 1, FRONT, fp) == FRONT && nr_rd32(f) == 0x5353524Eu /* NRSS */ && nr_rd32(f + 4) == VERSION && nr_rd32(f + 0x20) == front_crc(f);
    fclose(fp);
    if (ok) {
        long n = nr_file_size(path);
        *size = n < 0 ? 0 : (u64)n;
    }
    return ok;
}

static bool fits(const nr_app *a, const u8 *f, u64 size)
{
    return nr_rd32(f + 8) == psx_state_layout() && memcmp(f + 0x28, a->report.exe_sha1, 40) == 0 && size == (u64)FRONT + nr_rd32(f + 0x18);
}

void nr_state_scan(nr_app *a, nr_state_slot *s)
{
    u8 *f = (u8 *)malloc(FRONT);
    int i;
    u32 k;
    memset(s, 0, sizeof(*s) * NR_STATE_ALL);
    if (!f) return;
    for (i = 0; i < NR_STATE_ALL; i++) {
        char path[1300];
        u64 size = 0;
        time_t t;
        struct tm *tm;
        nr_state_path(i, path, sizeof(path));
        if (!nr_file_exists(path)) continue;
        s[i].used = true;
        if (!read_front(path, f, &size)) { NR_WARN("state", "%s is damaged or no save state", nr_path_basename(path)); continue; }
        s[i].fits = fits(a, f, size);
        if (!s[i].fits) {
            f[0x50 + 31] = 0;
            NR_INFO("state", "%s cannot be opened here: it was made by version %s, which keeps its states in another way, or with another disc", nr_path_basename(path), (const char *)f + 0x50);
        }
        s[i].wide = (nr_rd32(f + 0x24) & 2) != 0;
        s[i].time = nr_rd32(f + 0x10) | ((u64)nr_rd32(f + 0x14) << 32);
        t = (time_t)s[i].time;
        tm = localtime(&t);
        if (!tm || !strftime(s[i].date, sizeof(s[i].date), "%Y-%m-%d %H:%M", tm)) s[i].date[0] = 0;
        for (k = 0; k < NR_STATE_PIC_W * NR_STATE_PIC_H; k++) {
            const u8 *c = f + HEAD + k * 3;
            s[i].pic[k] = 0xFF000000u | ((u32)c[2] << 16) | ((u32)c[1] << 8) | c[0];
        }
    }
    free(f);
}

int nr_state_order(const nr_state_slot *s, int *order)
{
    int i, k, n = 0;
    for (i = 0; i < NR_STATE_ALL; i++) {
        if (!s[i].fits) continue;
        for (k = n++; k > 0 && s[order[k - 1]].time < s[i].time; k--) order[k] = order[k - 1];
        order[k] = i;
    }
    return n;
}

/* ------------------------------------------------------------ saving */

/* the console's picture, each texel the mean of what it covers */
static void picture(nr_app *a, u8 *out)
{
    int w = 0, h = 0, x, y;
    u32 *px = (u32 *)malloc(1024 * 512 * 4);
    memset(out, 0, PIC);
    if (!px) return;
    gpu_get_display(a->p, px, &w, &h);
    for (y = 0; w > 0 && h > 0 && y < NR_STATE_PIC_H; y++)
        for (x = 0; x < NR_STATE_PIC_W; x++) {
            int x0 = x * w / NR_STATE_PIC_W, x1 = (x + 1) * w / NR_STATE_PIC_W, y0 = y * h / NR_STATE_PIC_H, y1 = (y + 1) * h / NR_STATE_PIC_H, i, j, n = 0;
            u32 r = 0, g = 0, b = 0;
            if (x1 <= x0) x1 = x0 + 1;
            if (y1 <= y0) y1 = y0 + 1;
            for (j = y0; j < y1 && j < h; j++)
                for (i = x0; i < x1 && i < w; i++) {
                    u32 c = px[(size_t)j * (size_t)w + (size_t)i];
                    r += c & 0xFF; g += (c >> 8) & 0xFF; b += (c >> 16) & 0xFF; n++;
                }
            if (n) {
                u8 *o = out + ((size_t)y * NR_STATE_PIC_W + (size_t)x) * 3;
                o[0] = (u8)(r / (u32)n); o[1] = (u8)(g / (u32)n); o[2] = (u8)(b / (u32)n);
            }
        }
    free(px);
}

bool nr_state_save(nr_app *a, int slot)
{
    char dir[1100], path[1300];
    u8 *f;
    size_t n;
    u64 now = (u64)time(NULL);
    bool ok;
    if (a->p->halted) return false;
    if (!nr_app_state_get(a, FRONT, &f, &n)) { NR_ERR("state", "the state cannot be saved: out of memory"); return false; }
    memset(f, 0, HEAD);
    memcpy(f, "NRSS", 4);
    nr_wr32(f + 4, VERSION);
    nr_wr32(f + 8, psx_state_layout());
    nr_wr32(f + 0x10, (u32)now); nr_wr32(f + 0x14, (u32)(now >> 32));
    nr_wr32(f + 0x18, (u32)(n - FRONT));
    nr_wr32(f + 0x1C, nr_crc32(0, f + FRONT, n - FRONT));
    nr_wr32(f + 0x24, (slot == NR_STATE_AUTO ? 1u : 0u) | (a->opt.gfx.widescreen && !(a->rec && a->rec->display.pillarbox) ? 2u : 0u));
    memcpy(f + 0x28, a->report.exe_sha1, 40);
    nr_strlcpy((char *)f + 0x50, NR_VERSION_STRING, 32);
    mods_text(a, (char *)f + 0x70, 144);
    picture(a, f + HEAD);
    nr_wr32(f + 0x20, front_crc(f));
    folder(dir, sizeof(dir));
    if (!nr_is_dir(dir)) nr_mkdir(dir);
    nr_state_path(slot, path, sizeof(path));
    if (slot == NR_STATE_AUTO && nr_file_exists(path)) {
        char before[1300];
        nr_state_path(NR_STATE_BEFORE, before, sizeof(before));
        nr_remove(before);
        if (!nr_rename_noreplace(path, before)) NR_WARN("state", "the automatic state before this one could not be kept");
    }
    ok = nr_write_file_atomic(path, f, n);
    free(f);
    if (ok) NR_INFO("state", "state saved: %s (frame %llu)", path, (unsigned long long)a->frame);
    else NR_ERR("state", "cannot write %s", path);
    return ok;
}

/* ------------------------------------------------------------ opening */

bool nr_state_load(nr_app *a, int slot)
{
    char path[1300], mods[144];
    u8 *f = NULL;
    long n;
    bool ok;
    nr_state_path(slot, path, sizeof(path));
    n = nr_read_file_limited(path, &f, 64u * 1024u * 1024u);
    ok = n > (long)FRONT && nr_rd32(f) == 0x5353524Eu && nr_rd32(f + 4) == VERSION && nr_rd32(f + 0x20) == front_crc(f) && fits(a, f, (u64)n) &&
         nr_rd32(f + 0x1C) == nr_crc32(0, f + FRONT, (size_t)n - FRONT);
    if (!ok) NR_ERR("state", "%s is damaged or was made by another version", path);
    else if (!(ok = nr_app_state_put(a, f + FRONT, (size_t)n - FRONT))) NR_ERR("state", "%s cannot be opened", path);
    else {
        NR_INFO("state", "state opened: %s (frame %llu)", path, (unsigned long long)a->frame);
        mods_text(a, mods, sizeof(mods));
        if (memcmp(mods, f + 0x70, sizeof(mods)) != 0) NR_WARN("state", "the state was saved with another translation or other mods: a file the game was reading may be another one now");
    }
    free(f);
    return ok;
}
