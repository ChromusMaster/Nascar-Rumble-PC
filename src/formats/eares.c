/* EA resources carried by the CTRL/SHOC containers (see docs/FORMATS.md):
 * Cpag texture pages and the Ctrk track centre line. Structure checked on
 * the user's disc by this project; the format notes of the
 * nascar-rumble-modsdk project pointed to where to look. */
#include "formats.h"

#include <stdlib.h>
#include <string.h>

/* sub-chunks: reversed FourCC, u32 total size (header included), data */
static const u8 *subchunk(const u8 *d, u32 len, const char *tag, int nth, u32 *size)
{
    u32 off = 0;
    while (off + 8 <= len) {
        u32 sz = nr_rd32(d + off + 4);
        if (sz < 8 || sz > len - off) return NULL;
        if (d[off + 3] == (u8)tag[0] && d[off + 2] == (u8)tag[1] && d[off + 1] == (u8)tag[2] && d[off] == (u8)tag[3] && nth-- == 0) {
            *size = sz - 8;
            return d + off + 8;
        }
        off += sz;
    }
    return NULL;
}

bool nr_cpag_decode(const u8 *res, u32 len, nr_image *img, int *regions, int *palettes, char *err, size_t errlen)
{
    u32 nreg = 0, npix = 0, nclut = 0, r, colors;
    const u8 *reg = subchunk(res, len, "tReg", 0, &nreg);
    const u8 *pix = subchunk(res, len, "PIX4", 0, &npix);   /* 4-bit indices */
    const u8 *clut = subchunk(res, len, "CLUT", 0, &nclut);
    bool p8 = false;
    /* an 8-bit page (PDAT) may still hold 4-bit smaller levels: level 0 is
     * the 256x256 one */
    if (!pix || npix != 256u * 256 / 2) {
        pix = subchunk(res, len, "PDAT", 0, &npix);           /* 8-bit indices */
        p8 = true;
    }
    colors = p8 ? 256 : 16;
    memset(img, 0, sizeof(*img));
    if (!reg || !pix || !clut || nreg % 12 || npix != (p8 ? 256u * 256 : 256u * 256 / 2) || nclut < colors * 2 || nclut % (colors * 2)) {
        if (err && errlen) nr_strlcpy(err, "not a Cpag texture page (expected tReg, PIX4 or PDAT 256x256 and CLUT)", errlen);
        return false;
    }
    img->w = img->h = 256;
    img->rgba = (u32 *)calloc(256 * 256, sizeof(u32));
    if (!img->rgba) return false;
    /* each region: y0, x0, y1, x1 (inclusive, row first: the game's routine at
     * 80066C4C compares them so) and the palette of each level; a page of 256
     * colours has one palette for all of them */
    for (r = 0; r < nreg / 12; r++) {
        const u8 *e = reg + r * 12;
        u32 pal = p8 ? 0 : nr_rd16(e + 4), x, y;
        if (pal >= nclut / (colors * 2) || e[2] < e[0] || e[3] < e[1]) continue;
        for (y = e[0]; y <= e[2]; y++)
            for (x = e[1]; x <= e[3]; x++) {
                u32 idx = p8 ? pix[y * 256 + x] : (u32)((x & 1) ? pix[(y * 256 + x) >> 1] >> 4 : pix[(y * 256 + x) >> 1] & 15);
                u32 c = nr_rd16(clut + (pal * colors + idx) * 2);
                u32 R = (c & 31) << 3, G = ((c >> 5) & 31) << 3, B = ((c >> 10) & 31) << 3;
                img->rgba[y * 256 + x] = (c ? 0xFF000000u : 0) | (B << 16) | (G << 8) | R;   /* colour 0 is transparent */
            }
    }
    if (regions) *regions = (int)(nreg / 12);
    if (palettes) *palettes = (int)(nclut / (colors * 2));
    return true;
}

int nr_ctrk_textures(const u8 *res, u32 len, nr_track_tex *out, int max)
{
    u32 n = 0, i, count;
    const u8 *c = subchunk(res, len, "TTEX", 0, &n);
    if (!c) return -1;
    count = n / 12;
    for (i = 0; out && i < count && (int)i < max; i++) {
        memcpy(out[i].uv, c + i * 12, 8);
        out[i].page = nr_rd32(c + i * 12 + 8);
    }
    return (int)count;
}

bool nr_track_tex_color(const nr_image *page, const nr_track_tex *t, u8 rgb[3])
{
    u32 x0 = 255, y0 = 255, x1 = 0, y1 = 0, x, y, n = 0, sum[3] = { 0, 0, 0 };
    int k;
    if (!page || !page->rgba || page->w != 256 || page->h != 256) return false;
    for (k = 0; k < 4; k++) {
        if (t->uv[k][0] < x0) x0 = t->uv[k][0];
        if (t->uv[k][0] > x1) x1 = t->uv[k][0];
        if (t->uv[k][1] < y0) y0 = t->uv[k][1];
        if (t->uv[k][1] > y1) y1 = t->uv[k][1];
    }
    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++) {
            u32 p = page->rgba[y * 256 + x];
            if (!(p >> 24)) continue;   /* transparent */
            sum[0] += p & 0xFF; sum[1] += (p >> 8) & 0xFF; sum[2] += (p >> 16) & 0xFF;
            n++;
        }
    if (!n) return false;
    for (k = 0; k < 3; k++) rgb[k] = (u8)(sum[k] / n);
    return true;
}

int nr_ctrk_centerline(const u8 *res, u32 len, s32 (*pts)[3], int max)
{
    u32 n = 0, i, count;
    const u8 *c = subchunk(res, len, "TCRV", 0, &n);
    if (!c || n < 4) return -1;
    count = (n - 4) / 10;
    for (i = 0; i < count && (int)i < max; i++) {
        /* x and z are unsigned 16-bit (large tracks pass 32767), y signed */
        pts[i][0] = nr_rd16(c + 4 + i * 10);
        pts[i][1] = (s16)nr_rd16(c + 4 + i * 10 + 2);
        pts[i][2] = nr_rd16(c + 4 + i * 10 + 4);
    }
    return (int)count;
}

/* TSEG (one per stretch of track), checked against the vertices the game
 * transforms (exact integer matches):
 *   0x00 u32 x, y, z   origin, in units of 16
 *   0x0C 4 x s16       extents (x and z: twice the largest vertex value)
 *   0x14 2 x u16       TCRV point indices
 *   0x18 u8 groups, u8 vertices, u8 faces, u8 a, u8 b, 3 bytes
 *   0x44 a records of 8 bytes, b records of 4 bytes, then
 *        vertices: u32, y = bits 0-9, z = bits 10-20, x = bits 21-31, in units of 64
 *        faces: 10 bytes, 4 vertex indices (a triangle repeats one), 4 bytes, u16 */
bool nr_ctrk_mesh(const u8 *res, u32 len, nr_track_mesh *m)
{
    u32 n, i, nseg = 0, nv = 0, nf = 0;
    const u8 *d;
    memset(m, 0, sizeof(*m));
    /* count first */
    for (i = 0; (d = subchunk(res, len, "TSEG", (int)i, &n)) != NULL; i++) {
        u32 s;
        if (n < 0x44) return false;
        s = 0x44u + d[0x1B] * 8u + d[0x1C] * 4u;
        if (s + d[0x19] * 4u + d[0x1A] * 10u > n) return false;
        nv += d[0x19];
        nf += d[0x1A];
        nseg++;
    }
    if (!nseg) return false;
    m->v = (s32 (*)[3])malloc(sizeof(*m->v) * nv);
    m->tri = (u32 (*)[3])malloc(sizeof(*m->tri) * nf * 2);
    m->tex = (u16 *)malloc(sizeof(*m->tex) * nf * 2);
    if (!m->v || !m->tri || !m->tex) { nr_track_mesh_free(m); return false; }
    for (i = 0; i < nseg; i++) {
        u32 s, k, base = m->nv, ox, oy, oz, cnt;
        d = subchunk(res, len, "TSEG", (int)i, &n);
        ox = nr_rd32(d); oy = nr_rd32(d + 4); oz = nr_rd32(d + 8);
        s = 0x44u + d[0x1B] * 8u + d[0x1C] * 4u;
        cnt = d[0x19];
        for (k = 0; k < cnt; k++) {
            u32 w = nr_rd32(d + s + k * 4);
            m->v[m->nv][0] = (s32)((ox + 4 * (w >> 21)) * 16);
            m->v[m->nv][1] = (s32)((oy + 4 * (w & 0x3FF)) * 16);
            m->v[m->nv][2] = (s32)((oz + 4 * ((w >> 10) & 0x7FF)) * 16);
            m->nv++;
        }
        for (k = 0; k < d[0x1A]; k++) {
            const u8 *f = d + s + cnt * 4 + k * 10;
            u32 q[4], j, t;
            u16 tex = nr_rd16(f + 8);
            bool bad = false;
            for (j = 0; j < 4; j++) { q[j] = f[j]; if (q[j] >= cnt) bad = true; }
            if (bad) continue;
            /* quad 0-1-2-3 -> (0,1,2) and (0,2,3); drop degenerate halves */
            for (t = 0; t < 2; t++) {
                u32 a0 = q[0], a1 = q[1 + t], a2 = q[2 + t];
                if (a0 == a1 || a1 == a2 || a0 == a2) continue;
                m->tri[m->ntri][0] = base + a0;
                m->tri[m->ntri][1] = base + a1;
                m->tri[m->ntri][2] = base + a2;
                m->tex[m->ntri] = tex;
                m->ntri++;
            }
        }
    }
    m->nseg = nseg;
    return m->ntri > 0;
}

void nr_track_mesh_free(nr_track_mesh *m)
{
    free(m->v);
    free(m->tri);
    free(m->tex);
    memset(m, 0, sizeof(*m));
}
