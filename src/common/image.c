/* Minimal dependency-free PNG writer (stored/uncompressed deflate blocks),
 * used for screenshots, VRAM dumps and texture dumps, and PNG reader (8-bit
 * grey, RGB, RGBA, grey+alpha and palette images, not interlaced) for the
 * replacement textures of asset packs. */
#include "common.h"
#include "inflate.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void be32(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }

static bool chunk(FILE *f, const char *type, const u8 *data, u32 len)
{
    u8 hdr[8];
    u32 crc;
    bool ok;
    be32(hdr, len);
    memcpy(hdr + 4, type, 4);
    ok = fwrite(hdr, 1, 8, f) == 8;
    if (len) ok = ok && fwrite(data, 1, len, f) == len;
    crc = nr_crc32(0, hdr + 4, 4);
    /* continue CRC over data: nr_crc32 supports chaining */
    crc = nr_crc32(crc, data, len);
    be32(hdr, crc);
    return ok && fwrite(hdr, 1, 4, f) == 4;
}

static u32 adler32(const u8 *d, size_t n)
{
    u32 a = 1, b = 0;
    size_t i;
    for (i = 0; i < n; i++) { a = (a + d[i]) % 65521u; b = (b + a) % 65521u; }
    return (b << 16) | a;
}

static bool write_png(const char *path, const u32 *rgba, int w, int h, bool alpha)
{
    FILE *f;
    size_t raw_len, i, pos = 0, zlen;
    u8 *raw, *z;
    u8 ihdr[13];
    int x, y;
    bool ok;
    static const u8 sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    /* stored deflate: keep the image well below 4 GiB (IDAT length is 32-bit) */
    if (!path || !rgba || w <= 0 || h <= 0 || w > 16384 || h > 16384) return false;
    raw_len = (size_t)h * ((size_t)w * (alpha ? 4 : 3) + 1);
    raw = (u8 *)malloc(raw_len);
    if (!raw) return false;
    for (y = 0; y < h; y++) {
        raw[pos++] = 0;
        for (x = 0; x < w; x++) {
            u32 c = rgba[y * w + x];
            raw[pos++] = (u8)c; raw[pos++] = (u8)(c >> 8); raw[pos++] = (u8)(c >> 16);
            if (alpha) raw[pos++] = (u8)(c >> 24);
        }
    }
    zlen = 2 + raw_len + ((raw_len + 65534) / 65535) * 5 + 4;
    z = (u8 *)malloc(zlen);
    if (!z) { free(raw); return false; }
    pos = 0;
    z[pos++] = 0x78; z[pos++] = 0x01;
    for (i = 0; i < raw_len; i += 65535) {
        size_t n = raw_len - i > 65535 ? 65535 : raw_len - i;
        z[pos++] = (i + n >= raw_len) ? 1 : 0;
        z[pos++] = (u8)n; z[pos++] = (u8)(n >> 8);
        z[pos++] = (u8)~n; z[pos++] = (u8)(~n >> 8);
        memcpy(z + pos, raw + i, n);
        pos += n;
    }
    be32(z + pos, adler32(raw, raw_len));
    pos += 4;
    f = nr_fopen(path, "wb");
    if (!f) { free(raw); free(z); return false; }
    ok = fwrite(sig, 1, 8, f) == 8;
    be32(ihdr, (u32)w); be32(ihdr + 4, (u32)h);
    ihdr[8] = 8; ihdr[9] = alpha ? 6 : 2; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
    ok = ok && chunk(f, "IHDR", ihdr, 13);
    ok = ok && chunk(f, "IDAT", z, (u32)pos);
    ok = ok && chunk(f, "IEND", NULL, 0);
    if (fclose(f) != 0) ok = false;
    free(raw);
    free(z);
    if (!ok) nr_remove(path);
    return ok;
}

bool nr_write_png(const char *path, const u32 *rgba, int w, int h) { return write_png(path, rgba, w, h, false); }
bool nr_write_png_rgba(const char *path, const u32 *rgba, int w, int h) { return write_png(path, rgba, w, h, true); }

static int paeth(int a, int b, int c)
{
    int p = a + b - c, pa = p > a ? p - a : a - p, pb = p > b ? p - b : b - p, pc = p > c ? p - c : c - p;
    return (pa <= pb && pa <= pc) ? a : pb <= pc ? b : c;
}

u32 *nr_read_png(const u8 *data, size_t len, int *out_w, int *out_h)
{
    static const u8 sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    u32 w = 0, h = 0, pal[256];
    int type = -1, ch, x, y, npal = 0;
    size_t pos = 8, zlen = 0, stride, raw_len, got = 0, i;
    u8 *z = NULL, *raw = NULL;
    u32 *out = NULL;
    bool ok = false;
    for (i = 0; i < 256; i++) pal[i] = 0xFF000000u;
    if (len < 8 || memcmp(data, sig, 8) != 0) return NULL;
    while (pos + 12 <= len) {
        u32 n = nr_rd32be(data + pos);
        const u8 *t = data + pos + 4, *p = data + pos + 8;
        if (n > len - pos - 12) goto done;
        if (memcmp(t, "IHDR", 4) == 0 && n >= 13) {
            w = nr_rd32be(p); h = nr_rd32be(p + 4);
            if (p[8] != 8 || p[10] != 0 || p[11] != 0 || p[12] != 0) goto done;   /* 8-bit, not interlaced */
            type = p[9];
        } else if (memcmp(t, "PLTE", 4) == 0) {
            for (npal = 0; npal < 256 && (u32)npal * 3 + 2 < n; npal++)
                pal[npal] = 0xFF000000u | ((u32)p[npal * 3 + 2] << 16) | ((u32)p[npal * 3 + 1] << 8) | p[npal * 3];
        } else if (memcmp(t, "tRNS", 4) == 0 && type == 3) {
            for (i = 0; i < n && i < 256; i++) pal[i] = (pal[i] & 0xFFFFFFu) | ((u32)p[i] << 24);
        } else if (memcmp(t, "IDAT", 4) == 0) {
            u8 *nz = (u8 *)realloc(z, zlen + n + 1);
            if (!nz) goto done;
            z = nz;
            memcpy(z + zlen, p, n);
            zlen += n;
        } else if (memcmp(t, "IEND", 4) == 0) {
            break;
        }
        pos += (size_t)n + 12;
    }
    ch = type == 0 ? 1 : type == 2 ? 3 : type == 3 ? 1 : type == 4 ? 2 : type == 6 ? 4 : 0;
    if (!ch || !z || w == 0 || h == 0 || w > 8192 || h > 8192 || (type == 3 && npal == 0)) goto done;
    stride = (size_t)w * (size_t)ch;
    raw_len = (stride + 1) * h;
    raw = (u8 *)malloc(raw_len);
    out = (u32 *)malloc((size_t)w * h * 4);
    if (!raw || !out || !nr_inflate_zlib(z, zlen, raw, raw_len, &got) || got != raw_len) goto done;
    for (y = 0; y < (int)h; y++) {
        u8 *row = raw + (size_t)y * (stride + 1), f = row[0], *cur = row + 1;
        const u8 *prev = y ? raw + (size_t)(y - 1) * (stride + 1) + 1 : NULL;
        size_t k;
        for (k = 0; k < stride; k++) {
            int a = k >= (size_t)ch ? cur[k - ch] : 0, b = prev ? prev[k] : 0, c = (prev && k >= (size_t)ch) ? prev[k - ch] : 0;
            switch (f) {
            case 0: break;
            case 1: cur[k] = (u8)(cur[k] + a); break;
            case 2: cur[k] = (u8)(cur[k] + b); break;
            case 3: cur[k] = (u8)(cur[k] + ((a + b) >> 1)); break;
            case 4: cur[k] = (u8)(cur[k] + paeth(a, b, c)); break;
            default: goto done;
            }
        }
        for (x = 0; x < (int)w; x++) {
            const u8 *s = cur + (size_t)x * ch;
            u32 v;
            switch (type) {
            case 0: v = 0xFF000000u | ((u32)s[0] << 16) | ((u32)s[0] << 8) | s[0]; break;
            case 2: v = 0xFF000000u | ((u32)s[2] << 16) | ((u32)s[1] << 8) | s[0]; break;
            case 3: v = pal[s[0]]; break;
            case 4: v = ((u32)s[1] << 24) | ((u32)s[0] << 16) | ((u32)s[0] << 8) | s[0]; break;
            default: v = ((u32)s[3] << 24) | ((u32)s[2] << 16) | ((u32)s[1] << 8) | s[0]; break;
            }
            out[(size_t)y * w + x] = v;
        }
    }
    ok = true;
done:
    free(z);
    free(raw);
    if (!ok) { free(out); return NULL; }
    *out_w = (int)w;
    *out_h = (int)h;
    return out;
}
