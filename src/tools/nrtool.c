/* nrtool - diagnostics and format inspection for the user's own disc.
 * All commands read directly from the disc image; nothing is copied into the
 * project. Output files (PNG/WAV) are written only where the user asks. */
#include "../common/common.h"
#include "../disc/disc.h"
#include "../disc/gameid.h"
#include "../psx/psx.h"
#include "../formats/formats.h"
#include "../mods/mods.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void usage(void)
{
    fprintf(stderr,
        "nrtool - inspection of the NASCAR Rumble disc (the user's own copy)\n"
        "Usage: nrtool <command> <disc.cue|.bin|.chd> [args]\n\n"
        "  info                       identify the disc and check file sizes\n"
        "  verify                     check the CRC32 of every file\n"
        "  ls                         list the ISO9660 file system\n"
        "  exe                        PS-X executable header\n"
        "  disasm ADDR N              disassemble N instructions of the executable\n"
        "  ctrl FILE                  list the blocks of a CTRL/SHOC container (.TRK, GLBLDATA.PSX)\n"
        "  cpag FILE OUTDIR           export every Cpag texture page of a container as PNG (level 0)\n"
        "  ctrk FILE OUT.png          draw the centre line (TCRV) of the track in a .TRK\n"
        "  ctrk-obj FILE OUT.obj      export the track mesh (TSEG) as a Wavefront OBJ\n"
        "  cars                       list the 56 vehicles stored in the executable\n"
        "  lsc FILE OUT.png           decode a .LSC screen (native) to PNG\n"
        "  swvr FILE                  list the blocks of an .AV file (EA SWVR)\n"
        "  swvr-wav FILE OUT.wav      decode the audio of an .AV file to WAV\n"
        "  export-text OUT.txt        create the translation template (mods/Language) from the disc\n");
}

static nr_disc *open_disc(const char *path)
{
    char err[512];
    nr_disc *d = nr_disc_open(path, err, sizeof(err));
    if (!d) { fprintf(stderr, "ERROR: %s\n", err); return NULL; }
    if (!nr_iso_mount(d, err, sizeof(err))) { fprintf(stderr, "ERROR: %s\n", err); nr_disc_close(d); return NULL; }
    return d;
}

static int cmd_info(nr_disc *d, bool full)
{
    nr_game_report r;
    nr_game_identify(d, full, &r);
    printf("Image:       %s\n", nr_disc_image_path(d));
    printf("Sectors:     %u (%s)\n", nr_disc_sector_count(d), nr_disc_is_raw(d) ? "2352" : "2048");
    printf("Volume:      %s\n", nr_iso_volume_id(d));
    printf("Boot:        %s\n", r.boot_path);
    printf("SHA-1 EXE:   %s (%s)\n", r.exe_sha1, r.exe_sha1_match ? "matches" : "DIFFERENT");
    printf("Files:       %d expected, %d missing, %d size mismatch, %d CRC mismatch (%d checked)\n",
           r.files_expected, r.files_missing, r.files_size_mismatch, r.files_crc_mismatch, r.files_checked_crc);
    printf("Result:      %s\n", r.message);
    return r.status == NR_GAME_OK ? 0 : 1;
}

static int cmd_ls(nr_disc *d)
{
    int i;
    for (i = 0; i < nr_iso_count(d); i++) {
        const nr_iso_entry *e = nr_iso_get(d, i);
        printf("%-36s %s lba=%6u size=%10u\n", e->path, e->is_dir ? "<DIR>" : "     ", e->lba, e->size);
    }
    return 0;
}

static u8 *load_exe(nr_disc *d, u32 *size)
{
    u8 *exe;
    if (!nr_iso_read_file(d, NR_EXPECTED_SERIAL, &exe, size)) { fprintf(stderr, "ERROR: executable not found\n"); return NULL; }
    return exe;
}

static int cmd_exe(nr_disc *d)
{
    u32 sz;
    u8 *e = load_exe(d, &sz);
    if (!e) return 1;
    printf("Magic:   %.8s\n", (char *)e);
    printf("PC:      %08X\nGP:      %08X\nText:    %08X (%u bytes)\nBSS:     %08X (%u bytes)\nStack:   %08X+%X\n",
           nr_rd32(e + 0x10), nr_rd32(e + 0x14), nr_rd32(e + 0x18), nr_rd32(e + 0x1C), nr_rd32(e + 0x28), nr_rd32(e + 0x2C),
           nr_rd32(e + 0x30), nr_rd32(e + 0x34));
    printf("Region:  %.60s\n", (char *)e + 0x4C);
    free(e);
    return 0;
}

static int cmd_disasm(nr_disc *d, u32 addr, u32 n)
{
    u32 sz, i, base;
    u8 *e = load_exe(d, &sz);
    if (!e) return 1;
    base = nr_rd32(e + 0x18);
    for (i = 0; i < n; i++) {
        u32 a = addr + i * 4, off = a - base;
        char buf[96];
        u32 w;
        if (a < base || off + 4 > nr_rd32(e + 0x1C)) break;
        w = nr_rd32(e + 0x800 + off);
        cpu_disasm(a, w, buf, sizeof(buf));
        printf("%08X: %08X  %s\n", a, w, buf);
    }
    free(e);
    return 0;
}

static int cmd_ctrl(nr_disc *d, const char *path)
{
    u8 *buf;
    u32 sz;
    if (!nr_iso_read_file(d, path, &buf, &sz)) { fprintf(stderr, "ERROR: file not found: %s\n", path); return 1; }
    nr_ctrl_dump(buf, sz, stdout);
    free(buf);
    return 0;
}

/* roster of the executable (docs/VEHICLES.md): 56 records of 12 bytes at RAM
 * 0x800AA5EC: name pointer, number, model, rating, blocking. The model gives
 * the resources of GLBLDATA.PSX and FE.TRK (Rookie; +10 Pro, +20 Elite) */
#define ROSTER_COUNT 56u
static int cmd_cars(nr_disc *d)
{
    u32 sz, i, base = 0x80010000u - 0x800u, at = 0x800AA5ECu - base;
    u8 *e = load_exe(d, &sz);
    if (!e) return 1;
    if (at + ROSTER_COUNT * 12 > sz) { free(e); fprintf(stderr, "ERROR: executable too small\n"); return 1; }
    printf(" id  no.  model  resources  rating  blocking  name\n");
    for (i = 0; i < ROSTER_COUNT; i++) {
        const u8 *r = e + at + i * 12;
        u32 np = nr_rd32(r), no = np - base;
        char name[48] = "?";
        if (np >= base && no < sz) {
            u32 k;
            for (k = 0; k < sizeof(name) - 1 && no + k < sz && e[no + k] >= 0x20 && e[no + k] < 0x7F; k++) name[k] = (char)e[no + k];
            name[k] = 0;
        }
        printf("%3u  %3u  %5u  %9u  %6u  %8u  %s\n", i, nr_rd16(r + 4), r[6], 10000u + 100u * (r[6] + 1u), r[7], r[8], name);
    }
    free(e);
    return 0;
}

static int cmd_cpag(nr_disc *d, const char *path, const char *outdir)
{
    u8 *buf, *res;
    u32 sz, rs;
    int n = 0, ok = 0;
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    if (!nr_iso_read_file(d, path, &buf, &sz)) { fprintf(stderr, "ERROR: file not found: %s\n", path); return 1; }
    nr_mkdir(outdir);
    while ((res = nr_ctrl_extract(buf, sz, "Cpag", n, &rs)) != NULL) {
        nr_image img;
        char err[160], name[256], full[1024];
        int regions = 0, palettes = 0;
        if (nr_cpag_decode(res, rs, &img, &regions, &palettes, err, sizeof(err))) {
            snprintf(name, sizeof(name), "%s_cpag%03d.png", base, n);
            nr_path_join(full, sizeof(full), outdir, name);
            if (nr_write_png_rgba(full, img.rgba, img.w, img.h)) { ok++; printf("%s: %d regions, %d palettes\n", full, regions, palettes); }
            nr_image_free(&img);
        } else {
            printf("Cpag #%d: %s\n", n, err);
        }
        free(res);
        n++;
    }
    free(buf);
    printf("%d of %d texture pages written\n", ok, n);
    return ok == n && n > 0 ? 0 : 1;
}

static int cmd_ctrk(nr_disc *d, const char *path, const char *out)
{
    static s32 pts[4096][3];
    u8 *buf, *res;
    u32 sz, rs;
    int n, i, minx = 0x7FFFFFFF, maxx = -0x7FFFFFFF, minz = 0x7FFFFFFF, maxz = -0x7FFFFFFF;
    u32 *img;
    if (!nr_iso_read_file(d, path, &buf, &sz)) { fprintf(stderr, "ERROR: file not found: %s\n", path); return 1; }
    res = nr_ctrl_extract(buf, sz, "Ctrk", 0, &rs);
    free(buf);
    if (!res) { fprintf(stderr, "ERROR: no Ctrk resource in %s\n", path); return 1; }
    n = nr_ctrk_centerline(res, rs, pts, 4096);
    free(res);
    if (n <= 1) { fprintf(stderr, "ERROR: no centre line\n"); return 1; }
    if (n > 4096) n = 4096;
    for (i = 0; i < n; i++) {
        if (pts[i][0] < minx) minx = pts[i][0];
        if (pts[i][0] > maxx) maxx = pts[i][0];
        if (pts[i][2] < minz) minz = pts[i][2];
        if (pts[i][2] > maxz) maxz = pts[i][2];
    }
    img = (u32 *)malloc(512 * 512 * 4);
    if (!img) return 1;
    for (i = 0; i < 512 * 512; i++) img[i] = 0xFF202020u;
    for (i = 0; i < n; i++) {
        /* x to the right, z upwards; each point a 3x3 dot */
        int span = (maxx - minx) > (maxz - minz) ? (maxx - minx) : (maxz - minz), px, pz, dx, dz;
        if (span <= 0) span = 1;
        px = 16 + (int)((s64)(pts[i][0] - minx) * 479 / span);
        pz = 495 - (int)((s64)(pts[i][2] - minz) * 479 / span);
        for (dz = -1; dz <= 1; dz++)
            for (dx = -1; dx <= 1; dx++)
                if (px + dx >= 0 && px + dx < 512 && pz + dz >= 0 && pz + dz < 512) img[(pz + dz) * 512 + px + dx] = i == 0 ? 0xFF0000FFu : 0xFF00FFFFu;
    }
    i = nr_write_png(out, img, 512, 512) ? 0 : 1;
    free(img);
    printf("%s: %d points, x %d..%d, z %d..%d, height %d -> %s\n", path, n, minx, maxx, minz, maxz, pts[0][1], out);
    return i;
}

/* the TSEG mesh of a track as a Wavefront OBJ (y up, metres) */
static int cmd_ctrk_obj(nr_disc *d, const char *path, const char *out)
{
    u8 *buf, *res;
    u32 sz, rs, i;
    nr_track_mesh m;
    FILE *f;
    if (!nr_iso_read_file(d, path, &buf, &sz)) { fprintf(stderr, "ERROR: file not found: %s\n", path); return 1; }
    res = nr_ctrl_extract(buf, sz, "Ctrk", 0, &rs);
    free(buf);
    if (!res) { fprintf(stderr, "ERROR: no Ctrk resource in %s\n", path); return 1; }
    if (!nr_ctrk_mesh(res, rs, &m)) { free(res); fprintf(stderr, "ERROR: no TSEG mesh\n"); return 1; }
    free(res);
    f = fopen(out, "w");
    if (!f) { nr_track_mesh_free(&m); fprintf(stderr, "ERROR: cannot write %s\n", out); return 1; }
    fprintf(f, "# %s: %u segments, %u vertices, %u triangles (metres, about 675 game units each)\n", path, m.nseg, m.nv, m.ntri);
    for (i = 0; i < m.nv; i++) fprintf(f, "v %.3f %.3f %.3f\n", m.v[i][0] / 675.0, m.v[i][1] / 675.0, m.v[i][2] / 675.0);
    for (i = 0; i < m.ntri; i++) fprintf(f, "f %u %u %u\n", m.tri[i][0] + 1, m.tri[i][1] + 1, m.tri[i][2] + 1);
    fclose(f);
    printf("%s: %u segments, %u vertices, %u triangles -> %s\n", path, m.nseg, m.nv, m.ntri, out);
    nr_track_mesh_free(&m);
    return 0;
}

static int cmd_lsc(nr_disc *d, const char *path, const char *out)
{
    u8 *buf;
    u32 sz;
    nr_image img;
    char err[256];
    if (!nr_iso_read_file(d, path, &buf, &sz)) { fprintf(stderr, "ERROR: file not found: %s\n", path); return 1; }
    if (!nr_lsc_decode(buf, sz, &img, err, sizeof(err))) { fprintf(stderr, "ERROR: %s\n", err); free(buf); return 1; }
    free(buf);
    if (!nr_write_png(out, img.rgba, img.w, img.h)) { fprintf(stderr, "ERROR: failed to write %s\n", out); nr_image_free(&img); return 1; }
    printf("%s: %dx%d -> %s\n", path, img.w, img.h, out);
    nr_image_free(&img);
    return 0;
}

static int cmd_swvr(nr_disc *d, const char *path, const char *wav)
{
    u8 *buf;
    u32 sz;
    int rc;
    if (!nr_iso_read_file(d, path, &buf, &sz)) { fprintf(stderr, "ERROR: file not found: %s\n", path); return 1; }
    rc = wav ? nr_swvr_to_wav(buf, sz, wav, stdout) : nr_swvr_dump(buf, sz, stdout);
    free(buf);
    return rc;
}

int main(int argc, char **argv)
{
    nr_disc *d;
    int rc = 2;
    nr_utf8_args(&argc, &argv);
    if (argc < 3) { usage(); return 2; }
    d = open_disc(argv[2]);
    if (!d) return 1;
    if (strcmp(argv[1], "info") == 0) rc = cmd_info(d, false);
    else if (strcmp(argv[1], "verify") == 0) rc = cmd_info(d, true);
    else if (strcmp(argv[1], "ls") == 0) rc = cmd_ls(d);
    else if (strcmp(argv[1], "exe") == 0) rc = cmd_exe(d);
    else if (strcmp(argv[1], "disasm") == 0 && argc >= 5) rc = cmd_disasm(d, (u32)strtoul(argv[3], NULL, 16), (u32)strtoul(argv[4], NULL, 0));
    else if (strcmp(argv[1], "ctrl") == 0 && argc >= 4) rc = cmd_ctrl(d, argv[3]);
    else if (strcmp(argv[1], "lsc") == 0 && argc >= 5) rc = cmd_lsc(d, argv[3], argv[4]);
    else if (strcmp(argv[1], "cpag") == 0 && argc >= 5) rc = cmd_cpag(d, argv[3], argv[4]);
    else if (strcmp(argv[1], "cars") == 0) rc = cmd_cars(d);
    else if (strcmp(argv[1], "ctrk") == 0 && argc >= 5) rc = cmd_ctrk(d, argv[3], argv[4]);
    else if (strcmp(argv[1], "ctrk-obj") == 0 && argc >= 5) rc = cmd_ctrk_obj(d, argv[3], argv[4]);
    else if (strcmp(argv[1], "swvr") == 0 && argc >= 4) rc = cmd_swvr(d, argv[3], NULL);
    else if (strcmp(argv[1], "swvr-wav") == 0 && argc >= 5) rc = cmd_swvr(d, argv[3], argv[4]);
    else if (strcmp(argv[1], "export-text") == 0 && argc >= 4) {
        char err[256];
        if (nr_mods_export_text(d, argv[3], err, sizeof(err))) { printf("template written to %s\n", argv[3]); rc = 0; }
        else { fprintf(stderr, "ERROR: %s\n", err); rc = 1; }
    }
    else usage();
    nr_disc_close(d);
    return rc;
}
