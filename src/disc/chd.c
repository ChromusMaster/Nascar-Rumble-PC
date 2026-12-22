/* CHD v5 reader for CD images (see chd.h). Written for this project from the
 * CHD v5 layout: a 124-byte big-endian header, a hunk map (Huffman coded
 * when the file is compressed), a chain of metadata entries (the track list)
 * and the hunks themselves. A CD hunk is a run of 2448-byte frames; the CD
 * codecs compress the sector data and the subcode separately and may have
 * dropped the sync pattern and the ECC of data sectors, which are rebuilt
 * here. */
#include "chd.h"
#include "chd_codec.h"
#include "../common/inflate.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HEADER_V5 0x7C
#define CACHE_HUNKS 4
#define SECTOR 2352
#define SUBCODE 96
#define MAX_TRACKS 99

/* map entry types (CHD v5) */
enum {
    MT_CODEC0 = 0, MT_CODEC3 = 3, MT_NONE = 4, MT_SELF = 5, MT_PARENT = 6, MT_RLE_SMALL = 7, MT_RLE_LARGE = 8,
    MT_SELF_0 = 9, MT_SELF_1 = 10, MT_PARENT_SELF = 11, MT_PARENT_0 = 12, MT_PARENT_1 = 13
};

#define TAG(a, b, c, d) (((u32)(a) << 24) | ((u32)(b) << 16) | ((u32)(c) << 8) | (u32)(d))

typedef struct {
    u8 type;
    u32 length;
    u64 offset;
    u16 crc;
} map_entry;

struct nr_chd {
    FILE *f;
    u64 file_size;
    u32 codec[4];
    u64 logical;
    u32 hunk_bytes, unit_bytes, hunk_count;
    bool compressed;
    map_entry *map;
    nr_chd_track track[MAX_TRACKS];
    int ntracks;
    u8 *cache[CACHE_HUNKS];
    s64 cache_hunk[CACHE_HUNKS];
    int cache_next;
    u8 *comp;          /* compressed hunk */
    u32 comp_cap;
    u8 *work;          /* CD codecs: sector data then subcode */
};

static int seek64(FILE *f, u64 off)
{
#ifdef _WIN32
    return _fseeki64(f, (long long)off, SEEK_SET);
#else
    return fseeko(f, (off_t)off, SEEK_SET);
#endif
}

static bool read_at(nr_chd *c, u64 off, void *buf, size_t n)
{
    if (off > c->file_size || n > c->file_size - off) return false;
    return seek64(c->f, off) == 0 && fread(buf, 1, n, c->f) == n;
}

static u64 be(const u8 *p, int n)
{
    u64 v = 0;
    int i;
    for (i = 0; i < n; i++) v = (v << 8) | p[i];
    return v;
}

static void set_err(char *err, size_t n, const char *msg)
{
    if (err && n) nr_strlcpy(err, msg, n);
}

/* ------------------------------------------------------------ checksums */

/* CRC-16/CCITT: polynomial 0x1021, initial 0xFFFF, most significant bit first */
u16 nr_chd_crc16(const u8 *p, size_t n)
{
    u16 crc = 0xFFFF;
    size_t i;
    int b;
    for (i = 0; i < n; i++) {
        crc ^= (u16)(p[i] << 8);
        for (b = 0; b < 8; b++) crc = (u16)((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
    }
    return crc;
}

/* ------------------------------------------------------------ CD ECC */

/* ECMA-130 P and Q parity of a Mode 1 or Mode 2 Form 1 sector: Reed-Solomon
 * over GF(2^8) with x^8+x^4+x^3+x^2+1. The 2064 bytes from the header are
 * seen as 1032 16-bit words; P covers 86 columns of 24 words, Q 52
 * diagonals of 43 words (P included). In Mode 2 the header counts as zero. */
static u8 gf_mul2(u8 v) { return (u8)((v << 1) ^ ((v & 0x80) ? 0x1D : 0)); }

static u8 gf_mul(u8 a, u8 b)
{
    u8 r = 0;
    while (b) {
        if (b & 1) r ^= a;
        a = gf_mul2(a);
        b >>= 1;
    }
    return r;
}

#define GF_INV3 0xF4   /* 3 * 0xF4 = 1 in this field */

static void ecc_block(const u8 *src, int major_count, int minor_count, int major_mult, int minor_inc, u8 *dst)
{
    int size = major_count * minor_count, major, minor;
    for (major = 0; major < major_count; major++) {
        int index = (major >> 1) * major_mult + (major & 1);
        u8 a = 0, b = 0;
        for (minor = 0; minor < minor_count; minor++) {
            u8 v = src[index];
            index += minor_inc;
            if (index >= size) index -= size;
            a ^= v;
            b ^= v;
            a = gf_mul2(a);
        }
        /* solve for the two parity bytes: a*2 + b = 3*p0 */
        a = gf_mul((u8)(gf_mul2(a) ^ b), GF_INV3);
        dst[major] = a;
        dst[major + major_count] = (u8)(a ^ b);
    }
}

void nr_chd_ecc_generate(u8 sector[SECTOR])
{
    u8 buf[0x930 - 12];
    memcpy(buf, sector + 12, sizeof(buf));
    if (sector[15] == 2) memset(buf, 0, 4);
    ecc_block(buf, 86, 24, 2, 86, buf + 0x81C - 12);
    ecc_block(buf, 52, 43, 86, 88, buf + 0x8C8 - 12);
    memcpy(sector + 0x81C, buf + 0x81C - 12, 0x930 - 0x81C);
}

/* ------------------------------------------------------------ map */

typedef struct {
    const u8 *p;
    size_t n, pos;   /* in bits */
} bitrd;

static u32 br(bitrd *b, int count)
{
    u32 v = 0;
    while (count--) {
        size_t byte = b->pos >> 3;
        u32 bit = byte < b->n ? (b->p[byte] >> (7 - (b->pos & 7))) & 1 : 0;
        v = (v << 1) | bit;
        b->pos++;
    }
    return v;
}

/* the map's type codes: a canonical Huffman code of 16 symbols, at most 8
 * bits, whose lengths are sent with a small run-length scheme */
typedef struct {
    u8 len[16];
    u8 sym[256], bits[256];   /* lookup by the next 8 bits */
} map_huff;

static bool map_huff_read(map_huff *h, bitrd *b)
{
    u32 start[33];
    int i, n = 0, l;
    u32 next = 0;
    memset(h, 0, sizeof(*h));
    while (n < 16) {
        int v = (int)br(b, 4);
        if (v != 1) { h->len[n++] = (u8)v; continue; }
        v = (int)br(b, 4);
        if (v == 1) { h->len[n++] = 1; continue; }
        {
            int rep = (int)br(b, 4) + 3;
            if (n + rep > 16) return false;
            while (rep--) h->len[n++] = (u8)v;
        }
    }
    /* canonical codes, the longest lengths taking the lowest values */
    memset(start, 0, sizeof(start));
    for (i = 0; i < 16; i++) {
        if (h->len[i] > 8) return false;
        start[h->len[i]]++;
    }
    for (l = 32; l > 0; l--) {
        u32 count = start[l], nx = (next + count) >> 1;
        if (l != 1 && nx * 2 != next + count) return false;
        start[l] = next;
        next = nx;
    }
    for (i = 0; i < 16; i++) {
        u32 code, j, span;
        l = h->len[i];
        if (!l) continue;
        code = start[l]++;
        span = 1u << (8 - l);
        for (j = 0; j < span; j++) {
            u32 at = (code << (8 - l)) | j;
            if (at >= 256) return false;
            h->sym[at] = (u8)i;
            h->bits[at] = (u8)l;
        }
    }
    return true;
}

static int map_huff_decode(const map_huff *h, bitrd *b)
{
    size_t save = b->pos;
    u32 peek = br(b, 8);
    int l = h->bits[peek];
    if (!l) return -1;
    b->pos = save + (size_t)l;
    return h->sym[peek];
}

static bool read_map(nr_chd *c, u64 map_off, char *err, size_t errlen)
{
    u32 i;
    c->map = (map_entry *)calloc(c->hunk_count ? c->hunk_count : 1, sizeof(map_entry));
    if (!c->map) { set_err(err, errlen, "out of memory (CHD map)"); return false; }
    if (!c->compressed) {
        u8 *raw = (u8 *)malloc((size_t)c->hunk_count * 4 + 1);
        if (!raw || !read_at(c, map_off, raw, (size_t)c->hunk_count * 4)) { free(raw); set_err(err, errlen, "cannot read the CHD map"); return false; }
        for (i = 0; i < c->hunk_count; i++) {
            u64 off = be(raw + i * 4, 4) * (u64)c->hunk_bytes;
            c->map[i].type = MT_NONE;
            c->map[i].offset = off;   /* 0 = hunk of zeros */
            c->map[i].length = c->hunk_bytes;
        }
        free(raw);
        return true;
    }
    {
        u8 head[16], *packed, *rawmap;
        u32 packed_len, last_self = 0;
        u64 cur, last_parent = 0;
        int len_bits, self_bits, parent_bits, last_type = 0, repeat = 0;
        u16 map_crc;
        bitrd b;
        map_huff h;
        if (!read_at(c, map_off, head, 16)) { set_err(err, errlen, "cannot read the CHD map"); return false; }
        packed_len = (u32)be(head, 4);
        cur = be(head + 4, 6);
        map_crc = (u16)be(head + 10, 2);
        len_bits = head[12]; self_bits = head[13]; parent_bits = head[14];
        if (len_bits > 32 || self_bits > 32 || parent_bits > 32 || packed_len > 0x10000000u) { set_err(err, errlen, "corrupt CHD map"); return false; }
        packed = (u8 *)malloc(packed_len + 1);
        rawmap = (u8 *)malloc((size_t)c->hunk_count * 12 + 1);
        if (!packed || !rawmap || !read_at(c, map_off + 16, packed, packed_len)) {
            free(packed); free(rawmap);
            set_err(err, errlen, "cannot read the CHD map");
            return false;
        }
        b.p = packed; b.n = packed_len; b.pos = 0;
        if (!map_huff_read(&h, &b)) { free(packed); free(rawmap); set_err(err, errlen, "corrupt CHD map (code table)"); return false; }
        /* pass 1: the entry types, with runs */
        for (i = 0; i < c->hunk_count; i++) {
            int t;
            if (repeat > 0) { c->map[i].type = (u8)last_type; repeat--; continue; }
            t = map_huff_decode(&h, &b);
            if (t == MT_RLE_SMALL) {
                c->map[i].type = (u8)last_type;
                repeat = 2 + map_huff_decode(&h, &b);
            } else if (t == MT_RLE_LARGE) {
                c->map[i].type = (u8)last_type;
                repeat = 2 + 16 + (map_huff_decode(&h, &b) << 4);
                repeat += map_huff_decode(&h, &b);
            } else if (t >= 0) {
                c->map[i].type = (u8)(last_type = t);
            } else {
                free(packed); free(rawmap);
                set_err(err, errlen, "corrupt CHD map (entry type)");
                return false;
            }
        }
        /* pass 2: lengths, offsets and checksums, rebuilt as 12-byte entries
         * whose CRC-16 must match the header */
        for (i = 0; i < c->hunk_count; i++) {
            map_entry *e = &c->map[i];
            u8 *r = rawmap + (size_t)i * 12;
            u64 off = 0;
            u32 length = 0;
            u16 crc = 0;
            switch (e->type) {
            case 0: case 1: case 2: case 3:
                length = br(&b, len_bits); off = cur; cur += length; crc = (u16)br(&b, 16);
                break;
            case MT_NONE:
                length = c->hunk_bytes; off = cur; cur += length; crc = (u16)br(&b, 16);
                break;
            case MT_SELF:
                last_self = br(&b, self_bits); off = last_self;
                break;
            case MT_PARENT:
                off = br(&b, parent_bits); last_parent = off;
                break;
            case MT_SELF_1:
                last_self++;
                e->type = MT_SELF; off = last_self;
                break;
            case MT_SELF_0:
                e->type = MT_SELF; off = last_self;
                break;
            case MT_PARENT_SELF:
                e->type = MT_PARENT; last_parent = off = (u64)i * c->hunk_bytes / c->unit_bytes;
                break;
            case MT_PARENT_1:
                last_parent += c->hunk_bytes / c->unit_bytes;
                e->type = MT_PARENT; off = last_parent;
                break;
            case MT_PARENT_0:
                e->type = MT_PARENT; off = last_parent;
                break;
            default:
                free(packed); free(rawmap);
                set_err(err, errlen, "corrupt CHD map (entry type)");
                return false;
            }
            e->offset = off; e->length = length; e->crc = crc;
            r[0] = e->type;
            r[1] = (u8)(length >> 16); r[2] = (u8)(length >> 8); r[3] = (u8)length;
            r[4] = (u8)(off >> 40); r[5] = (u8)(off >> 32); r[6] = (u8)(off >> 24); r[7] = (u8)(off >> 16); r[8] = (u8)(off >> 8); r[9] = (u8)off;
            r[10] = (u8)(crc >> 8); r[11] = (u8)crc;
        }
        if (nr_chd_crc16(rawmap, (size_t)c->hunk_count * 12) != map_crc) {
            free(packed); free(rawmap);
            set_err(err, errlen, "corrupt CHD map (checksum)");
            return false;
        }
        free(packed);
        free(rawmap);
    }
    return true;
}

/* ------------------------------------------------------------ tracks */

static bool field(const char *s, const char *key, char *out, size_t n)
{
    const char *p = strstr(s, key);
    size_t i = 0;
    if (!p) return false;
    p += strlen(key);
    while (*p && *p != ' ' && i + 1 < n) out[i++] = *p++;
    out[i] = 0;
    return true;
}

static u32 field_u32(const char *s, const char *key)
{
    char v[24];
    return field(s, key, v, sizeof(v)) ? (u32)strtoul(v, NULL, 10) : 0;
}

static bool parse_type(const char *t, nr_chd_type *out)
{
    static const struct { const char *name; nr_chd_type type; } k[] = {
        { "AUDIO", NR_CHD_AUDIO }, { "MODE1_RAW", NR_CHD_MODE1_RAW }, { "MODE2_RAW", NR_CHD_MODE2_RAW },
        { "MODE1", NR_CHD_MODE1 }, { "MODE2", NR_CHD_MODE2 }, { "MODE2_FORM1", NR_CHD_MODE2_FORM1 },
        { "MODE2_FORM2", NR_CHD_MODE2_FORM2 }, { "MODE2_FORM_MIX", NR_CHD_MODE2 },
    };
    size_t i;
    for (i = 0; i < sizeof(k) / sizeof(k[0]); i++)
        if (strcmp(t, k[i].name) == 0) { *out = k[i].type; return true; }
    return false;
}

u32 nr_chd_type_size(nr_chd_type t)
{
    switch (t) {
    case NR_CHD_MODE1: case NR_CHD_MODE2_FORM1: return 2048;
    case NR_CHD_MODE2: return 2336;
    case NR_CHD_MODE2_FORM2: return 2324;
    default: return SECTOR;
    }
}

static bool read_tracks(nr_chd *c, u64 meta, char *err, size_t errlen)
{
    int guard = 0, i, j;
    u32 frame = 0;
    while (meta && guard++ < 1000) {
        u8 h[16];
        u32 tag, len;
        char text[256];
        if (!read_at(c, meta, h, 16)) break;
        tag = (u32)be(h, 4);
        len = (u32)be(h + 5, 3);
        if (tag == TAG('C', 'H', 'T', '2') || tag == TAG('C', 'H', 'T', 'R')) {
            nr_chd_track *t;
            char type[32] = "", pg[32] = "";
            size_t n = len < sizeof(text) - 1 ? len : sizeof(text) - 1;
            if (!read_at(c, meta + 16, text, n)) break;
            text[n] = 0;
            if (c->ntracks >= MAX_TRACKS) { set_err(err, errlen, "too many tracks in the CHD"); return false; }
            t = &c->track[c->ntracks];
            memset(t, 0, sizeof(*t));
            t->number = (int)field_u32(text, "TRACK:");
            t->frames = field_u32(text, "FRAMES:");
            t->pregap = field_u32(text, "PREGAP:");
            t->postgap = field_u32(text, "POSTGAP:");
            field(text, "PGTYPE:", pg, sizeof(pg));
            t->pregap_stored = pg[0] == 'V';
            if (!field(text, "TYPE:", type, sizeof(type)) || !parse_type(type, &t->type) || t->number < 1 || t->frames == 0) {
                set_err(err, errlen, "unsupported CHD track description");
                return false;
            }
            c->ntracks++;
        } else if (tag == TAG('C', 'H', 'G', 'D') || tag == TAG('C', 'H', 'G', 'T')) {
            set_err(err, errlen, "this CHD is a GD-ROM, not a PlayStation CD");
            return false;
        }
        meta = be(h + 8, 8);
    }
    if (c->ntracks == 0) { set_err(err, errlen, "this CHD has no CD track list (not a CD image?)"); return false; }
    /* tracks in number order; each starts on a multiple of 4 frames */
    for (i = 1; i < c->ntracks; i++)
        for (j = i; j > 0 && c->track[j].number < c->track[j - 1].number; j--) {
            nr_chd_track t = c->track[j]; c->track[j] = c->track[j - 1]; c->track[j - 1] = t;
        }
    for (i = 0; i < c->ntracks; i++) {
        c->track[i].chd_frame = frame;
        frame += (c->track[i].frames + 3) & ~3u;
    }
    if ((u64)frame * NR_CHD_FRAME > c->logical + (u64)c->hunk_bytes) { set_err(err, errlen, "CHD track list larger than the image"); return false; }
    return true;
}

/* ------------------------------------------------------------ open/close */

bool nr_chd_is_chd(const char *path)
{
    FILE *f = path ? fopen(path, "rb") : NULL;
    u8 m[8];
    bool ok;
    if (!f) return false;
    ok = fread(m, 1, 8, f) == 8 && memcmp(m, "MComprHD", 8) == 0;
    fclose(f);
    return ok;
}

nr_chd *nr_chd_open(const char *path, char *err, size_t errlen)
{
    nr_chd *c;
    u8 h[HEADER_V5];
    u64 map_off, meta_off;
    long long size;
    int i;
    static const u8 zero20[20];
    c = (nr_chd *)calloc(1, sizeof(*c));
    if (!c) { set_err(err, errlen, "out of memory"); return NULL; }
    c->f = fopen(path, "rb");
    if (!c->f) { free(c); set_err(err, errlen, "cannot open the CHD file"); return NULL; }
    size = nr_file_size_fp(c->f);
    c->file_size = size > 0 ? (u64)size : 0;
    if (!read_at(c, 0, h, 16) || memcmp(h, "MComprHD", 8) != 0) { set_err(err, errlen, "not a CHD file"); nr_chd_close(c); return NULL; }
    if (be(h + 12, 4) != 5) {
        set_err(err, errlen, "CHD version not supported (only version 5; convert it again with a current chdman)");
        nr_chd_close(c);
        return NULL;
    }
    if (be(h + 8, 4) != HEADER_V5 || !read_at(c, 0, h, HEADER_V5)) { set_err(err, errlen, "corrupt CHD header"); nr_chd_close(c); return NULL; }
    for (i = 0; i < 4; i++) c->codec[i] = (u32)be(h + 0x10 + i * 4, 4);
    c->logical = be(h + 0x20, 8);
    map_off = be(h + 0x28, 8);
    meta_off = be(h + 0x30, 8);
    c->hunk_bytes = (u32)be(h + 0x38, 4);
    c->unit_bytes = (u32)be(h + 0x3C, 4);
    c->compressed = c->codec[0] != 0;
    if (memcmp(h + 0x68, zero20, 20) != 0) { set_err(err, errlen, "this CHD needs a parent CHD (delta images are not supported)"); nr_chd_close(c); return NULL; }
    if (c->hunk_bytes == 0 || c->hunk_bytes % NR_CHD_FRAME != 0 || c->hunk_bytes > (1u << 20) || c->unit_bytes != NR_CHD_FRAME) {
        set_err(err, errlen, "this CHD is not a CD image (unexpected hunk or unit size)");
        nr_chd_close(c);
        return NULL;
    }
    if (c->logical / c->hunk_bytes > 0x7FFFFFF0u) { set_err(err, errlen, "CHD too large"); nr_chd_close(c); return NULL; }
    c->hunk_count = (u32)((c->logical + c->hunk_bytes - 1) / c->hunk_bytes);
    for (i = 0; i < 4 && c->compressed; i++) {
        u32 t = c->codec[i];
        if (t == 0) continue;
        if (t != TAG('c', 'd', 'l', 'z') && t != TAG('c', 'd', 'z', 'l') && t != TAG('c', 'd', 'f', 'l') &&
            t != TAG('l', 'z', 'm', 'a') && t != TAG('z', 'l', 'i', 'b')) {
            char m[160];
            snprintf(m, sizeof(m), "CHD compression '%c%c%c%c' not supported (use chdman's defaults: cdlz, cdzl, cdfl)",
                     (char)(t >> 24), (char)(t >> 16), (char)(t >> 8), (char)t);
            set_err(err, errlen, m);
            nr_chd_close(c);
            return NULL;
        }
    }
    if (!read_map(c, map_off, err, errlen) || !read_tracks(c, meta_off, err, errlen)) { nr_chd_close(c); return NULL; }
    c->work = (u8 *)malloc(c->hunk_bytes);
    for (i = 0; i < CACHE_HUNKS; i++) {
        c->cache[i] = (u8 *)malloc(c->hunk_bytes);
        c->cache_hunk[i] = -1;
    }
    for (i = 0; i < CACHE_HUNKS; i++) if (!c->cache[i]) break;
    if (!c->work || i < CACHE_HUNKS) { set_err(err, errlen, "out of memory"); nr_chd_close(c); return NULL; }
    return c;
}

void nr_chd_close(nr_chd *c)
{
    int i;
    if (!c) return;
    if (c->f) fclose(c->f);
    for (i = 0; i < CACHE_HUNKS; i++) free(c->cache[i]);
    free(c->work);
    free(c->comp);
    free(c->map);
    free(c);
}

int nr_chd_track_count(const nr_chd *c) { return c->ntracks; }
const nr_chd_track *nr_chd_track_get(const nr_chd *c, int i) { return (i >= 0 && i < c->ntracks) ? &c->track[i] : NULL; }

/* ------------------------------------------------------------ hunks */

static bool base_decode(u32 codec, const u8 *src, size_t n, u8 *dst, size_t len)
{
    size_t got = 0;
    if (codec == TAG('c', 'd', 'l', 'z') || codec == TAG('l', 'z', 'm', 'a')) return nr_lzma_decode(src, n, dst, len, 3, 0, 2);
    return nr_inflate_raw(src, n, dst, len, &got, NULL) && got == len;
}

static bool decode_cd(nr_chd *c, u32 codec, const u8 *src, u32 n, u8 *dst)
{
    static const u8 sync[12] = { 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0 };
    u32 frames = c->hunk_bytes / NR_CHD_FRAME, data = frames * SECTOR, sub = frames * SUBCODE, f;
    u32 ecc_bytes = 0, base_len, head;
    size_t got = 0, used = 0;
    if (codec == TAG('c', 'd', 'f', 'l')) {
        if (!nr_flac_decode_be16(src, n, c->work, data, &used) || used > n) return false;
        if (!nr_inflate_raw(src + used, n - used, c->work + data, sub, &got, NULL) || got != sub) return false;
    } else {
        u32 len_bytes = c->hunk_bytes < 65536 ? 2 : 3;
        ecc_bytes = (frames + 7) / 8;
        head = ecc_bytes + len_bytes;
        if (n < head) return false;
        base_len = (u32)be(src + ecc_bytes, (int)len_bytes);
        if (base_len > n - head) return false;
        if (!base_decode(codec, src + head, base_len, c->work, data)) return false;
        if (!nr_inflate_raw(src + head + base_len, n - head - base_len, c->work + data, sub, &got, NULL) || got != sub) return false;
    }
    for (f = 0; f < frames; f++) {
        u8 *s = dst + (size_t)f * NR_CHD_FRAME;
        memcpy(s, c->work + (size_t)f * SECTOR, SECTOR);
        memcpy(s + SECTOR, c->work + data + (size_t)f * SUBCODE, SUBCODE);
        if (ecc_bytes && (src[f / 8] & (1u << (f % 8)))) {
            memcpy(s, sync, 12);
            nr_chd_ecc_generate(s);
        }
    }
    return true;
}

static bool decode_hunk(nr_chd *c, u32 hunk, u8 *dst, int depth)
{
    const map_entry *e;
    if (hunk >= c->hunk_count || depth > 4) return false;
    e = &c->map[hunk];
    if (!c->compressed) {
        if (e->offset == 0) { memset(dst, 0, c->hunk_bytes); return true; }
        return read_at(c, e->offset, dst, c->hunk_bytes);
    }
    switch (e->type) {
    case 0: case 1: case 2: case 3: {
        u32 codec = c->codec[e->type];
        if (codec == 0 || e->length == 0) return false;
        if (e->length > c->comp_cap) {
            u8 *p = (u8 *)realloc(c->comp, e->length);
            if (!p) return false;
            c->comp = p;
            c->comp_cap = e->length;
        }
        if (!read_at(c, e->offset, c->comp, e->length)) return false;
        if (codec == TAG('c', 'd', 'l', 'z') || codec == TAG('c', 'd', 'z', 'l') || codec == TAG('c', 'd', 'f', 'l')) {
            if (!decode_cd(c, codec, c->comp, e->length, dst)) return false;
        } else if (!base_decode(codec, c->comp, e->length, dst, c->hunk_bytes)) {
            return false;
        }
        return nr_chd_crc16(dst, c->hunk_bytes) == e->crc;
    }
    case MT_NONE:
        return read_at(c, e->offset, dst, c->hunk_bytes) && nr_chd_crc16(dst, c->hunk_bytes) == e->crc;
    case MT_SELF:
        return e->offset < hunk && decode_hunk(c, (u32)e->offset, dst, depth + 1);
    default:
        return false;   /* parent hunks: not supported (checked at open) */
    }
}

static const u8 *get_hunk(nr_chd *c, u32 hunk)
{
    int i, slot;
    for (i = 0; i < CACHE_HUNKS; i++) if (c->cache_hunk[i] == (s64)hunk) return c->cache[i];
    slot = c->cache_next;
    c->cache_next = (c->cache_next + 1) % CACHE_HUNKS;
    c->cache_hunk[slot] = -1;
    if (!decode_hunk(c, hunk, c->cache[slot], 0)) return NULL;
    c->cache_hunk[slot] = hunk;
    return c->cache[slot];
}

bool nr_chd_read_frame(nr_chd *c, u32 frame, u8 out[NR_CHD_FRAME])
{
    u32 per = c->hunk_bytes / NR_CHD_FRAME;
    const u8 *h = get_hunk(c, frame / per);
    if (!h) return false;
    memcpy(out, h + (size_t)(frame % per) * NR_CHD_FRAME, NR_CHD_FRAME);
    return true;
}
