#include "disc.h"
#include "chd.h"
#include "../common/paths.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* 64-bit seek: images and offsets may pass 2 GiB (long is 32-bit on Windows) */
static int seek64(FILE *f, u64 off)
{
#ifdef _WIN32
    return _fseeki64(f, (long long)off, SEEK_SET);
#else
    return fseeko(f, (off_t)off, SEEK_SET);
#endif
}

#define MAX_ISO_ENTRIES 100000

#define MAX_FILES 99
#define MAX_TRACKS 99

/* A run of sectors stored in one file: disc LBAs [lba, lba + nsec) are at
 * file_off + (lba - this.lba) * ss. Tracks of a multi-file CUE, or the
 * tracks inside one file, each give one segment (pregap included). For a
 * CHD image file is -1 and file_off is the track's first CHD frame. */
typedef struct { s64 lba; u32 nsec; int file; u64 file_off; u32 ss; bool audio; } disc_segment;

struct nr_disc {
    FILE *files[MAX_FILES];
    int nfiles;
    nr_chd *chd;              /* CHD image (no files) */
    void (*read_hook)(void *user, u32 lba);
    void *read_hook_user;
    char image_path[1024];    /* first (data) file */
    u32 sector_size;          /* of the data track: 2352 or 2048 */
    u32 sectors;              /* LBA 0 .. end of the last track */
    disc_segment seg[MAX_TRACKS];
    int nseg;
    struct { u32 lba; bool audio; } track[MAX_TRACKS];   /* INDEX 01 of each track */
    int ntracks;
    /* iso */
    nr_iso_entry *entries;
    int nentries, cap;
    char volume_id[33];
    bool mounted;
    /* overlay (mods) */
    struct { u32 lba, nsec, size; u8 *data; } *ovl;
    int novl;
    struct { u32 lba; u16 off; u32 new_lba, new_size; } *dpatch;   /* dpatch[i] belongs to ovl[i] */
    int ndpatch;
    u32 virt_next;
};

static const u8 k_sync2[12] = { 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0 };

/* builds a Mode 2 Form 1 sector carrying 2048 data bytes */
static void synth_sector(u32 lba, const u8 *data, u8 out[NR_SECTOR_RAW])
{
    u32 a = lba + 150;
    memset(out, 0, NR_SECTOR_RAW);
    memcpy(out, k_sync2, 12);
    out[12] = nr_bcd((u8)(a / 4500));
    out[13] = nr_bcd((u8)((a / 75) % 60));
    out[14] = nr_bcd((u8)(a % 75));
    out[15] = 2;
    out[18] = out[22] = 0x08;
    memcpy(out + 24, data, 2048);
}

static void set_err(char *err, size_t n, const char *fmt, const char *a)
{
    if (err && n) snprintf(err, n, fmt, a ? a : "");
}

/* sync pattern and MSF header of a sector (mode byte given) */
static void sector_header(u32 lba, u8 mode, u8 out[NR_SECTOR_RAW])
{
    static const u8 sync[12] = { 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0 };
    u32 a = lba + 150;
    memcpy(out, sync, 12);
    out[12] = nr_bcd((u8)(a / 4500));
    out[13] = nr_bcd((u8)((a / 75) % 60));
    out[14] = nr_bcd((u8)(a % 75));
    out[15] = mode;
}

/* CHD image: the tracks of its metadata, laid out like a CUE (an unstored
 * PREGAP is silence before INDEX 01; a stored one is part of the track and
 * LBA 0 stays INDEX 01 of track 1) */
static bool open_chd(nr_disc *d, const char *path, char *err, size_t errlen)
{
    char why[256];
    s64 cursor = 0;
    int i, n;
    d->chd = nr_chd_open(path, why, sizeof(why));
    if (!d->chd) {
        if (err && errlen) snprintf(err, errlen, "CHD image %s: %s", path, why);
        return false;
    }
    nr_strlcpy(d->image_path, path, sizeof(d->image_path));
    n = nr_chd_track_count(d->chd);
    if (n > MAX_TRACKS) n = MAX_TRACKS;
    for (i = 0; i < n; i++) {
        const nr_chd_track *t = nr_chd_track_get(d->chd, i);
        disc_segment *sg = &d->seg[d->nseg++];
        bool audio = t->type == NR_CHD_AUDIO;
        if (i == 0 && audio) { set_err(err, errlen, "The first track of the CHD must be a data track%s", ""); return false; }
        if (i == 0 && t->pregap_stored) cursor = -(s64)t->pregap;
        if (!t->pregap_stored) cursor += t->pregap;
        sg->lba = cursor;
        sg->nsec = t->frames;
        sg->file = -1;
        sg->file_off = t->chd_frame;
        sg->ss = nr_chd_type_size(t->type);
        sg->audio = audio;
        d->track[d->ntracks].lba = (u32)(cursor + (t->pregap_stored ? t->pregap : 0));
        d->track[d->ntracks].audio = audio;
        d->ntracks++;
        cursor += t->frames + t->postgap;
        if (cursor > 0xFFFFFFF0ll) { set_err(err, errlen, "Invalid track layout in the CHD%s", ""); return false; }
    }
    d->sector_size = d->seg[0].ss == 2048 ? 2048 : 2352;
    d->sectors = (u32)(d->seg[d->nseg - 1].lba + d->seg[d->nseg - 1].nsec);
    return true;
}

static bool read_chd_sector(nr_disc *d, const disc_segment *sg, u32 lba, u8 out[NR_SECTOR_RAW])
{
    u8 fr[NR_CHD_FRAME];
    u32 frame = (u32)sg->file_off + (u32)((s64)lba - sg->lba), i;
    if (!nr_chd_read_frame(d->chd, frame, fr)) return false;
    memset(out, 0, NR_SECTOR_RAW);
    switch (sg->ss) {
    case 2352:
        memcpy(out, fr, NR_SECTOR_RAW);
        if (sg->audio)   /* CHD keeps CD audio big-endian; the disc layer serves it like a .bin */
            for (i = 0; i < NR_SECTOR_RAW; i += 2) { u8 t = out[i]; out[i] = out[i + 1]; out[i + 1] = t; }
        break;
    case 2336:
        sector_header(lba, 2, out);
        memcpy(out + 16, fr, 2336);
        break;
    case 2324:
        sector_header(lba, 2, out);
        out[18] = out[22] = 0x20;   /* Form 2 subheader */
        memcpy(out + 24, fr, 2324);
        break;
    default:
        sector_header(lba, 2, out);
        out[18] = out[22] = 0x08;   /* served as Mode 2 Form 1, like a cooked ISO */
        memcpy(out + 24, fr, 2048);
        break;
    }
    return true;
}

static void dir_of(const char *path, char *out, size_t n)
{
    const char *s1 = strrchr(path, '/'), *s2 = strrchr(path, '\\');
    const char *s = !s1 ? s2 : !s2 ? s1 : (s1 > s2 ? s1 : s2);
    if (!s) { nr_strlcpy(out, "", n); return; }
    {
        size_t l = (size_t)(s - path) + 1;
        if (l >= n) l = n - 1;
        memcpy(out, path, l);
        out[l] = 0;
    }
}

static bool ends_with_ci(const char *s, const char *suf)
{
    size_t a = strlen(s), b = strlen(suf);
    return a >= b && nr_strcasecmp(s + a - b, suf) == 0;
}

/* CUE sheet ---------------------------------------------------------------
 * FILE (one or several), TRACK nn MODE1/2048 | MODE1/2352 | MODE2/2352 |
 * AUDIO, INDEX 00/01, PREGAP (silence not stored in the file). LBA 0 is
 * INDEX 01 of track 1. The first track must be a data track. */

typedef struct {
    int number;
    bool audio;
    u32 ss;
    int file;
    s64 idx0, idx1;     /* frames from the start of the file; -1 = absent */
    u32 pregap;         /* PREGAP frames (not in the file) */
} cue_track;

static bool msf_frames(const char *s, s64 *out)
{
    int mm, ss, ff;
    if (sscanf(s, "%d:%d:%d", &mm, &ss, &ff) != 3 || mm < 0 || mm > 99 || ss < 0 || ss > 59 || ff < 0 || ff > 74) return false;
    *out = ((s64)mm * 60 + ss) * 75 + ff;
    return true;
}

static bool open_file(nr_disc *d, const char *path, char *err, size_t errlen)
{
    if (d->nfiles >= MAX_FILES) { set_err(err, errlen, "Too many FILE entries in the CUE%s", ""); return false; }
    d->files[d->nfiles] = nr_fopen(path, "rb");
    if (!d->files[d->nfiles]) { set_err(err, errlen, "The CUE refers to a file that cannot be opened: %s", path); return false; }
    if (!d->nfiles) nr_strlcpy(d->image_path, path, sizeof(d->image_path));
    d->nfiles++;
    return true;
}

/* builds d->seg / d->track from the parsed tracks */
static bool layout_tracks(nr_disc *d, const cue_track *t, int n, char *err, size_t errlen)
{
    s64 file_base = 0, shift = 0;   /* LBA of byte 0 of the current file; total PREGAP so far */
    int i, f;
    if (n <= 0 || t[0].audio) { set_err(err, errlen, "The first track of the CUE must be a data track%s", ""); return false; }
    for (f = 0; f < d->nfiles; f++) {
        long long size = nr_file_size_fp(d->files[f]);
        u32 ss = 0;
        s64 nsec;
        int first = -1, last = -1;
        for (i = 0; i < n; i++) if (t[i].file == f) { if (first < 0) first = i; last = i; }
        if (first < 0) continue;                 /* FILE without tracks */
        ss = t[first].ss;
        if (size <= 0 || size % ss) { set_err(err, errlen, "A file of the CUE is not a multiple of its sector size (truncated image?)%s", ""); return false; }
        nsec = size / ss;
        if (f == 0) file_base = -(t[0].idx1);    /* LBA 0 = INDEX 01 of track 1 */
        for (i = first; i <= last; i++) {
            s64 start = t[i].idx0 >= 0 ? t[i].idx0 : t[i].idx1, end;
            disc_segment *sg;
            if (t[i].ss != ss) { set_err(err, errlen, "Tracks with different sector sizes in one file are not supported%s", ""); return false; }
            shift += t[i].pregap;
            end = i < last ? (t[i + 1].idx0 >= 0 ? t[i + 1].idx0 : t[i + 1].idx1) : nsec;
            if (start < 0 || end < start || end > nsec || t[i].idx1 < start || t[i].idx1 > end) {
                set_err(err, errlen, "Invalid INDEX positions in the CUE%s", "");
                return false;
            }
            if (file_base + shift + t[i].idx1 < 0 || file_base + shift + end > 0xFFFFFFF0ll) { set_err(err, errlen, "Invalid track layout in the CUE%s", ""); return false; }
            sg = &d->seg[d->nseg++];
            sg->lba = file_base + shift + start;
            sg->nsec = (u32)(end - start);
            sg->file = f;
            sg->file_off = (u64)start * ss;
            sg->ss = ss;
            sg->audio = t[i].audio;
            d->track[d->ntracks].lba = (u32)(file_base + shift + t[i].idx1);
            d->track[d->ntracks].audio = t[i].audio;
            d->ntracks++;
        }
        file_base += nsec;
    }
    d->sector_size = d->seg[0].ss;
    {
        const disc_segment *l = &d->seg[d->nseg - 1];
        d->sectors = (u32)(l->lba + l->nsec);
    }
    return true;
}

static bool parse_cue(nr_disc *d, const char *cue, char *err, size_t errlen)
{
    u8 *txt;
    long n = nr_read_file_limited(cue, &txt, 1024u * 1024u);
    char dir[1024];
    char *line, *next;
    cue_track t[MAX_TRACKS];
    int nt = 0;
    bool ok = false;
    if (n < 0) { set_err(err, errlen, "Could not read the CUE file: %s", cue); return false; }
    dir_of(cue, dir, sizeof(dir));
    for (line = (char *)txt; line && *line; line = next) {
        next = strpbrk(line, "\r\n");
        if (next) { *next++ = 0; while (*next == '\r' || *next == '\n') next++; }
        while (*line == ' ' || *line == '\t') line++;
        if (strncmp(line, "FILE", 4) == 0) {
            char *q1 = strchr(line, '"'), *q2 = q1 ? strchr(q1 + 1, '"') : NULL;
            char name[256], bin[1100];
            if (q1 && q2) {
                size_t l = (size_t)(q2 - q1 - 1);
                if (l >= sizeof(name)) l = sizeof(name) - 1;
                memcpy(name, q1 + 1, l); name[l] = 0;
            } else if (sscanf(line + 4, " %255s", name) != 1) continue;
            /* an absolute FILE path is used as is, a relative one is next to the CUE */
            if ((size_t)snprintf(bin, sizeof(bin), "%s%s", nr_path_is_absolute(name) ? "" : dir, name) >= sizeof(bin)) {
                set_err(err, errlen, "Path too long in the CUE: %s", name); goto done;
            }
            if (!nr_file_exists(bin)) { set_err(err, errlen, "The CUE refers to a BIN that does not exist: %s", bin); goto done; }
            if (!open_file(d, bin, err, errlen)) goto done;
        } else if (strncmp(line, "TRACK", 5) == 0) {
            char mode[32] = { 0 };
            int num;
            cue_track *c;
            if (!d->nfiles) { set_err(err, errlen, "TRACK before FILE in the CUE%s", ""); goto done; }
            if (nt >= MAX_TRACKS || sscanf(line + 5, " %d %31s", &num, mode) != 2) { set_err(err, errlen, "Invalid TRACK line in the CUE%s", ""); goto done; }
            c = &t[nt++];
            memset(c, 0, sizeof(*c));
            c->number = num;
            c->file = d->nfiles - 1;
            c->idx0 = c->idx1 = -1;
            if (strcmp(mode, "MODE2/2352") == 0 || strcmp(mode, "MODE1/2352") == 0) c->ss = 2352;
            else if (strcmp(mode, "MODE1/2048") == 0) c->ss = 2048;
            else if (strcmp(mode, "AUDIO") == 0) { c->ss = 2352; c->audio = true; }
            else { set_err(err, errlen, "Track mode not supported in the CUE: %s", mode); goto done; }
        } else if (strncmp(line, "INDEX", 5) == 0 && nt) {
            int idx;
            char msf[32];
            s64 fr;
            if (sscanf(line + 5, " %d %31s", &idx, msf) != 2 || !msf_frames(msf, &fr)) { set_err(err, errlen, "Invalid INDEX line in the CUE%s", ""); goto done; }
            if (idx == 0) t[nt - 1].idx0 = fr;
            else if (idx == 1) t[nt - 1].idx1 = fr;
        } else if (strncmp(line, "PREGAP", 6) == 0 && nt) {
            s64 fr;
            if (!msf_frames(line + 6 + strspn(line + 6, " \t"), &fr)) { set_err(err, errlen, "Invalid PREGAP line in the CUE%s", ""); goto done; }
            t[nt - 1].pregap = (u32)fr;
        }
    }
    {
        int i;
        if (!d->nfiles || !nt) { set_err(err, errlen, "Invalid CUE (FILE/TRACK missing): %s", cue); goto done; }
        for (i = 0; i < nt; i++) if (t[i].idx1 < 0) { set_err(err, errlen, "TRACK without INDEX 01 in the CUE: %s", cue); goto done; }
    }
    ok = layout_tracks(d, t, nt, err, errlen);
done:
    free(txt);
    return ok;
}

static const u8 k_sync[12] = { 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0 };

nr_disc *nr_disc_open(const char *path, char *err, size_t errlen)
{
    nr_disc *d;
    if (!path || !*path) { set_err(err, errlen, "No disc image path given.%s", ""); return NULL; }
    if (nr_is_dir(path)) {
        set_err(err, errlen, "'%s' is a folder. Select the disc image (.cue/.bin/.iso); extracted files "
                              "are not enough to run the game (the CD-ROM needs the original sectors).", path);
        return NULL;
    }
    if (!nr_file_exists(path)) { set_err(err, errlen, "File not found: %s", path); return NULL; }
    d = (nr_disc *)calloc(1, sizeof(*d));
    if (!d) { set_err(err, errlen, "Out of memory opening %s", path); return NULL; }
    if (ends_with_ci(path, ".chd") || nr_chd_is_chd(path)) {
        if (!open_chd(d, path, err, errlen)) { nr_disc_close(d); return NULL; }
    } else if (ends_with_ci(path, ".cue")) {
        if (!parse_cue(d, path, err, errlen)) { nr_disc_close(d); return NULL; }
    } else {
        /* single data track: raw (sync pattern) or cooked 2048-byte sectors */
        long long fsz;
        u32 ss;
        u8 hdr[16];
        if (!open_file(d, path, err, errlen)) { nr_disc_close(d); return NULL; }
        fsz = nr_file_size_fp(d->files[0]);
        if (fsz < 0) { set_err(err, errlen, "Failed to read the size of: %s", path); nr_disc_close(d); return NULL; }
        if (fread(hdr, 1, 16, d->files[0]) == 16 && memcmp(hdr, k_sync, 12) == 0) ss = 2352;
        else if (fsz % 2048 == 0) ss = 2048;
        else { set_err(err, errlen, "Unrecognized image format: %s", path); nr_disc_close(d); return NULL; }
        if (fsz <= 0 || fsz % ss != 0) {
            set_err(err, errlen, "Image size is not a multiple of the sector size (truncated image?): %s", path);
            nr_disc_close(d);
            return NULL;
        }
        if (fsz / ss > 0xFFFFFFF0ll) { set_err(err, errlen, "Image too large: %s", path); nr_disc_close(d); return NULL; }
        d->nseg = d->ntracks = 1;
        d->seg[0].lba = 0; d->seg[0].nsec = (u32)(fsz / ss); d->seg[0].file = 0; d->seg[0].file_off = 0; d->seg[0].ss = ss;
        d->track[0].lba = 0;
        d->sector_size = ss;
        d->sectors = d->seg[0].nsec;
    }
    if (d->sectors < 32) { set_err(err, errlen, "Image too small for a PlayStation disc: %s", path); nr_disc_close(d); return NULL; }
    return d;
}

void nr_disc_close(nr_disc *d)
{
    int i;
    if (!d) return;
    for (i = 0; i < d->nfiles; i++) if (d->files[i]) fclose(d->files[i]);
    nr_chd_close(d->chd);
    for (i = 0; i < d->novl; i++) free(d->ovl[i].data);
    free(d->ovl);
    free(d->dpatch);
    free(d->entries);
    free(d);
}

const char *nr_disc_image_path(const nr_disc *d) { return d->image_path; }
u32 nr_disc_sector_count(const nr_disc *d) { return d->sectors; }
bool nr_disc_is_raw(const nr_disc *d) { return d->sector_size == 2352; }
int nr_disc_track_count(const nr_disc *d) { return d->ntracks; }

bool nr_disc_track_info(const nr_disc *d, int number, u32 *lba, bool *audio)
{
    if (number < 1 || number > d->ntracks) return false;
    if (lba) *lba = d->track[number - 1].lba;
    if (audio) *audio = d->track[number - 1].audio;
    return true;
}

int nr_disc_track_at(const nr_disc *d, u32 lba)
{
    int i, t = 1;
    for (i = 0; i < d->ntracks; i++) if (lba >= d->track[i].lba) t = i + 1;
    return t;
}

static const disc_segment *find_segment(const nr_disc *d, u32 lba)
{
    int i;
    for (i = 0; i < d->nseg; i++)
        if ((s64)lba >= d->seg[i].lba && (s64)lba < d->seg[i].lba + d->seg[i].nsec) return &d->seg[i];
    return NULL;
}

bool nr_disc_lba_is_audio(const nr_disc *d, u32 lba)
{
    const disc_segment *sg = find_segment(d, lba);
    if (sg) return sg->audio;
    /* PREGAP (not stored): belongs to the track that follows */
    return lba < d->sectors && d->track[nr_disc_track_at(d, lba) - 1].audio;
}

static bool read_raw_base(nr_disc *d, u32 lba, u8 out[NR_SECTOR_RAW]);

void nr_disc_set_read_hook(nr_disc *d, void (*hook)(void *user, u32 lba), void *user)
{
    d->read_hook = hook;
    d->read_hook_user = user;
}

bool nr_disc_read_raw(nr_disc *d, u32 lba, u8 out[NR_SECTOR_RAW])
{
    int i;
    if (d->read_hook) d->read_hook(d->read_hook_user, lba);
    for (i = 0; i < d->novl; i++) {
        if (lba >= d->ovl[i].lba && lba < d->ovl[i].lba + d->ovl[i].nsec) {
            u8 buf[2048];
            u32 off = (lba - d->ovl[i].lba) * 2048, n = d->ovl[i].size > off ? d->ovl[i].size - off : 0;
            if (n > 2048) n = 2048;
            memset(buf, 0, sizeof(buf));
            memcpy(buf, d->ovl[i].data + off, n);
            synth_sector(lba, buf, out);
            return true;
        }
    }
    if (!read_raw_base(d, lba, out)) return false;
    for (i = 0; i < d->ndpatch; i++) {
        if (d->dpatch[i].lba == lba) {
            u8 *r = out + (out[15] == 1 ? 16 : 24) + d->dpatch[i].off;
            u32 nl = d->dpatch[i].new_lba, ns = d->dpatch[i].new_size;
            nr_wr32(r + 2, nl); r[6] = (u8)(nl >> 24); r[7] = (u8)(nl >> 16); r[8] = (u8)(nl >> 8); r[9] = (u8)nl;
            nr_wr32(r + 10, ns); r[14] = (u8)(ns >> 24); r[15] = (u8)(ns >> 16); r[16] = (u8)(ns >> 8); r[17] = (u8)ns;
        }
    }
    return true;
}

static bool read_raw_base(nr_disc *d, u32 lba, u8 out[NR_SECTOR_RAW])
{
    const disc_segment *sg;
    FILE *f;
    u64 off;
    if (lba >= d->sectors) return false;
    sg = find_segment(d, lba);
    if (!sg) {
        /* PREGAP sectors are not stored: silence (audio) or empty data */
        memset(out, 0, NR_SECTOR_RAW);
        return true;
    }
    if (sg->file < 0) return read_chd_sector(d, sg, lba, out);
    f = d->files[sg->file];
    off = sg->file_off + (u64)((s64)lba - sg->lba) * sg->ss;
    if (sg->ss == 2352) {
        if (seek64(f, off) != 0) return false;
        return fread(out, 1, 2352, f) == 2352;
    } else {
        u32 a = lba + 150;
        memset(out, 0, NR_SECTOR_RAW);
        memcpy(out, k_sync, 12);
        out[12] = nr_bcd((u8)(a / 4500));
        out[13] = nr_bcd((u8)((a / 75) % 60));
        out[14] = nr_bcd((u8)(a % 75));
        out[15] = 2;
        out[18] = out[22] = 0x08; /* Form1 data subheader */
        if (seek64(f, off) != 0) return false;
        return fread(out + 24, 1, 2048, f) == 2048;
    }
}

bool nr_disc_read_data(nr_disc *d, u32 lba, u8 out[NR_SECTOR_DATA])
{
    u8 raw[NR_SECTOR_RAW];
    if (d->novl == 0 && lba >= d->sectors) return false;
    if (!nr_disc_read_raw(d, lba, raw)) return false;
    memcpy(out, raw + (raw[15] == 1 ? 16 : 24), 2048);
    return true;
}

/* ISO9660 ------------------------------------------------------------------ */

static bool add_entry(nr_disc *d, const char *path, u32 lba, u32 size, bool dir, u32 rec_lba, u32 rec_off)
{
    nr_iso_entry *e;
    if (d->nentries >= MAX_ISO_ENTRIES) return false;
    if (d->nentries == d->cap) {
        int cap = d->cap ? d->cap * 2 : 64;
        nr_iso_entry *n = (nr_iso_entry *)realloc(d->entries, sizeof(nr_iso_entry) * (size_t)cap);
        if (!n) return false;
        d->entries = n;
        d->cap = cap;
    }
    e = &d->entries[d->nentries++];
    nr_strlcpy(e->path, path, sizeof(e->path));
    e->lba = lba; e->size = size; e->is_dir = dir;
    e->rec_lba = rec_lba; e->rec_off = (u16)rec_off;
    return true;
}

/* true if a directory at 'lba' was already listed (loops in a damaged or
 * crafted image would otherwise be walked again and again) */
static bool dir_seen(const nr_disc *d, u32 lba, int except)
{
    int i;
    for (i = 0; i < d->nentries; i++) if (i != except && d->entries[i].is_dir && d->entries[i].lba == lba) return true;
    return false;
}

static bool walk_dir(nr_disc *d, u32 lba, u32 size, const char *prefix, int depth)
{
    u32 nsec = (size + 2047) / 2048, i;
    u8 buf[2048];
    if (depth > 8) return false;
    for (i = 0; i < nsec; i++) {
        u32 p = 0;
        if (!nr_disc_read_data(d, lba + i, buf)) return false;
        while (p < 2048) {
            u8 len = buf[p];
            u32 elba, esz;
            u8 flags, nl;
            char name[128], full[160];
            if (len == 0) break;
            if (p + len > 2048 || len < 34) return false;
            if (33u + buf[p + 32] > len) return false;   /* name must lie inside the record */
            elba = nr_rd32(buf + p + 2);
            esz = nr_rd32(buf + p + 10);
            flags = buf[p + 25];
            nl = buf[p + 32];
            if (nl == 1 && (buf[p + 33] == 0 || buf[p + 33] == 1)) { p += len; continue; }
            if (nl >= sizeof(name)) nl = sizeof(name) - 1;
            memcpy(name, buf + p + 33, nl);
            name[nl] = 0;
            { char *semi = strchr(name, ';'); if (semi) *semi = 0; }
            if (name[0] && name[strlen(name) - 1] == '.') name[strlen(name) - 1] = 0;
            if ((size_t)snprintf(full, sizeof(full), "%s%s%s", prefix, *prefix ? "/" : "", name) >= sizeof(full)) { p += len; continue; }
            if (!add_entry(d, full, elba, esz, (flags & 2) != 0, lba + i, p)) return false;
            if (flags & 2) {
                if (elba == lba || dir_seen(d, elba, d->nentries - 1)) {
                    NR_WARN("disc", "directory %s points to an already listed directory; not walked again", full);
                } else if (!walk_dir(d, elba, esz, full, depth + 1)) return false;
            }
            p += len;
        }
    }
    return true;
}

bool nr_iso_mount(nr_disc *d, char *err, size_t errlen)
{
    u8 pvd[2048];
    if (d->mounted) return true;
    if (!nr_disc_read_data(d, 16, pvd)) { set_err(err, errlen, "Failed to read the volume descriptor (sector 16).%s", ""); return false; }
    if (pvd[0] != 1 || memcmp(pvd + 1, "CD001", 5) != 0) {
        set_err(err, errlen, "Sector 16 does not hold a valid ISO9660 descriptor (corrupted image or another format).%s", "");
        return false;
    }
    memcpy(d->volume_id, pvd + 40, 32);
    d->volume_id[32] = 0;
    { int k = 31; while (k >= 0 && d->volume_id[k] == ' ') d->volume_id[k--] = 0; }
    if (!walk_dir(d, nr_rd32(pvd + 156 + 2), nr_rd32(pvd + 156 + 10), "", 0)) {
        set_err(err, errlen, "Invalid ISO9660 directory structure.%s", "");
        return false;
    }
    d->mounted = true;
    return true;
}

int nr_iso_count(const nr_disc *d) { return d->nentries; }
const nr_iso_entry *nr_iso_get(const nr_disc *d, int i) { return (i >= 0 && i < d->nentries) ? &d->entries[i] : NULL; }
const char *nr_iso_volume_id(const nr_disc *d) { return d->volume_id; }

static void normalize(const char *in, char *out, size_t n)
{
    size_t o = 0;
    while (*in == '/' || *in == '\\') in++;
    if (nr_strcasecmp(in, "") == 0) { out[0] = 0; return; }
    {
        static const char pfx[] = "cdrom:";
        size_t k;
        for (k = 0; k < 6 && in[k] && tolower((unsigned char)in[k]) == pfx[k]; k++) {}
        if (k == 6) { in += 6; while (*in == '/' || *in == '\\') in++; }
    }
    for (; *in && o + 1 < n; in++) {
        char c = *in;
        if (c == ';') break;
        if (c == '\\') c = '/';
        out[o++] = (char)toupper((unsigned char)c);
    }
    out[o] = 0;
}

const nr_iso_entry *nr_iso_find(const nr_disc *d, const char *path)
{
    char want[160];
    int i;
    normalize(path, want, sizeof(want));
    for (i = 0; i < d->nentries; i++)
        if (nr_strcasecmp(d->entries[i].path, want) == 0) return &d->entries[i];
    return NULL;
}

bool nr_iso_read_file(nr_disc *d, const char *path, u8 **out, u32 *size)
{
    const nr_iso_entry *e = nr_iso_find(d, path);
    u32 n, i;
    u8 *buf;
    *out = NULL;
    if (!e || e->is_dir) return false;
    n = (e->size + 2047) / 2048;
    buf = (u8 *)malloc((size_t)n * 2048 + 1);
    if (!buf) return false;
    for (i = 0; i < n; i++) {
        if (!nr_disc_read_data(d, e->lba + i, buf + (size_t)i * 2048)) { free(buf); return false; }
    }
    *out = buf;
    if (size) *size = e->size;
    return true;
}

int nr_disc_overlay_count(const nr_disc *d) { return d->novl; }

bool nr_disc_overlay_file(nr_disc *d, const char *iso_path, const u8 *data, u32 size, char *err, size_t errlen)
{
    const nr_iso_entry *e = nr_iso_find(d, iso_path);
    u32 nsec = (size + 2047) / 2048, old = e ? (e->size + 2047) / 2048 : 0, lba;
    u8 *copy;
    void *p;
    int i, slot = -1;
    if (!e || e->is_dir) { set_err(err, errlen, "file does not exist on the disc: %s", iso_path); return false; }
    if (!nsec) nsec = 1;
    /* the same file replaced again: the new data replaces the previous
     * overlay entirely (data and directory record stay consistent) */
    for (i = 0; i < d->ndpatch; i++) if (d->dpatch[i].lba == e->rec_lba && d->dpatch[i].off == e->rec_off) { slot = i; break; }
    copy = (u8 *)malloc(size ? size : 1);
    if (!copy) { set_err(err, errlen, "out of memory for %s", iso_path); return false; }
    memcpy(copy, data, size);
    if (slot < 0) {
        /* grow both tables before changing anything */
        p = realloc(d->ovl, sizeof(*d->ovl) * (size_t)(d->novl + 1));
        if (!p) { free(copy); set_err(err, errlen, "out of memory for %s", iso_path); return false; }
        d->ovl = p;
        p = realloc(d->dpatch, sizeof(*d->dpatch) * (size_t)(d->ndpatch + 1));
        if (!p) { free(copy); set_err(err, errlen, "out of memory for %s", iso_path); return false; }
        d->dpatch = p;
    }
    if (nsec <= old) {
        lba = e->lba;
    } else if (slot >= 0 && nsec <= d->ovl[slot].nsec) {
        lba = d->ovl[slot].lba;                                 /* fits where the previous version was */
    } else {
        if (!d->virt_next) d->virt_next = d->sectors + 150;   /* leave a gap after the real data */
        if (d->virt_next > 0xFFFFFFFFu - nsec) { free(copy); set_err(err, errlen, "no room left for %s", iso_path); return false; }
        lba = d->virt_next;
        d->virt_next += nsec;
    }
    if (slot < 0) { slot = d->novl; d->novl++; d->ndpatch++; }
    else free(d->ovl[slot].data);
    d->ovl[slot].lba = lba;
    d->ovl[slot].nsec = nsec;
    d->ovl[slot].size = size;
    d->ovl[slot].data = copy;
    d->dpatch[slot].lba = e->rec_lba;
    d->dpatch[slot].off = e->rec_off;
    d->dpatch[slot].new_lba = lba;
    d->dpatch[slot].new_size = size;
    return true;
}
