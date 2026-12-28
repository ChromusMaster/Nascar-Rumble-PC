/* Readers of .hdr panoramas and .cube colour tables (see scene_files.h). */
#include "scene_files.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HDR_MAX 8192

u16 nr_half(float v)
{
    u32 f, s, m;
    int e;
    memcpy(&f, &v, 4);
    s = (f >> 16) & 0x8000u;
    e = (int)((f >> 23) & 0xFF) - 127 + 15;
    m = f & 0x7FFFFFu;
    if (((f >> 23) & 0xFF) == 0xFF) return (u16)(s | (m ? 0x7E00u : 0x7C00u));
    if (e >= 31) return (u16)(s | 0x7BFFu);           /* the largest finite value */
    if (e <= 0) {
        if (e < -10) return (u16)s;
        m |= 0x800000u;
        return (u16)(s | (m >> (14 - e)));
    }
    return (u16)(s | ((u32)e << 10) | (m >> 13));
}

/* one header line without its end; NULL at the end of the data */
static const u8 *line(const u8 *p, const u8 *e, char *out, size_t cap)
{
    size_t k = 0;
    if (p >= e) return NULL;
    while (p < e && *p != '\n') { if (*p != '\r' && k + 1 < cap) out[k++] = (char)*p; p++; }
    out[k] = 0;
    return p < e ? p + 1 : p;
}

static void rgbe(const u8 c[4], float o[3])
{
    float f = c[3] ? ldexpf(1.0f, (int)c[3] - 136) : 0.0f;
    o[0] = (float)c[0] * f; o[1] = (float)c[1] * f; o[2] = (float)c[2] * f;
}

float *nr_hdr_read(const u8 *d, size_t n, int *w, int *h, char *err, size_t errlen)
{
    const u8 *p = d, *e = d + n;
    char s[256];
    bool ok = false;
    float *o;
    u8 *row;
    int x, y, W = 0, H = 0;
    p = line(p, e, s, sizeof(s));
    if (!p || strncmp(s, "#?", 2) != 0) { snprintf(err, errlen, "not a Radiance .hdr file"); return NULL; }
    while ((p = line(p, e, s, sizeof(s))) != NULL && s[0]) if (strcmp(s, "FORMAT=32-bit_rle_rgbe") == 0) ok = true;
    if (!p || !ok) { snprintf(err, errlen, "only FORMAT=32-bit_rle_rgbe is supported"); return NULL; }
    p = line(p, e, s, sizeof(s));
    if (!p || sscanf(s, "-Y %d +X %d", &H, &W) != 2) { snprintf(err, errlen, "unsupported orientation or size line"); return NULL; }
    if (W < 8 || H < 4 || W > HDR_MAX || H > HDR_MAX) { snprintf(err, errlen, "size %d x %d out of range (8 x 4 to %d)", W, H, HDR_MAX); return NULL; }
    o = (float *)malloc((size_t)W * (size_t)H * 3 * sizeof(float));
    row = (u8 *)malloc((size_t)W * 4);
    if (!o || !row) { free(o); free(row); snprintf(err, errlen, "out of memory"); return NULL; }
    for (y = 0; y < H; y++) {
        if (e - p >= 4 && p[0] == 2 && p[1] == 2 && ((p[2] << 8) | p[3]) == W) {
            int c;
            p += 4;
            for (c = 0; c < 4; c++) {
                x = 0;
                while (x < W) {
                    int k, len;
                    if (e - p < 2) goto cut;
                    len = *p++;
                    if (len > 128) {
                        len -= 128;
                        if (x + len > W) goto cut;
                        for (k = 0; k < len; k++) row[(x + k) * 4 + c] = *p;
                        p++;
                    } else {
                        if (!len || x + len > W || e - p < len) goto cut;
                        for (k = 0; k < len; k++) row[(x + k) * 4 + c] = p[k];
                        p += len;
                    }
                    x += len;
                }
            }
        } else {
            if ((size_t)(e - p) < (size_t)W * 4) goto cut;
            memcpy(row, p, (size_t)W * 4);
            p += (size_t)W * 4;
        }
        for (x = 0; x < W; x++) rgbe(row + x * 4, o + ((size_t)y * (size_t)W + (size_t)x) * 3);
    }
    free(row);
    *w = W; *h = H;
    return o;
cut:
    free(row);
    free(o);
    snprintf(err, errlen, "the file is cut or damaged (row %d of %d)", y, H);
    return NULL;
}

float *nr_cube_read(const char *text, size_t n, int *size, float lo[3], float hi[3], char *err, size_t errlen)
{
    const u8 *p = (const u8 *)text, *e = p + n;
    char s[256];
    float *o = NULL;
    size_t k = 0, total = 0;
    int i, sz = 0;
    for (i = 0; i < 3; i++) { lo[i] = 0.0f; hi[i] = 1.0f; }
    while ((p = line(p, e, s, sizeof(s))) != NULL) {
        double a, b, c;
        char *q = s;
        while (*q == ' ' || *q == '\t') q++;
        if (!*q || *q == '#' || strncmp(q, "TITLE", 5) == 0) continue;
        if (strncmp(q, "LUT_1D_SIZE", 11) == 0) { snprintf(err, errlen, "1D tables are not supported (LUT_3D_SIZE is needed)"); free(o); return NULL; }
        if (strncmp(q, "LUT_3D_SIZE", 11) == 0) {
            if (o || sscanf(q + 11, "%d", &sz) != 1 || sz < 2 || sz > 64) { snprintf(err, errlen, "LUT_3D_SIZE must be 2 to 64"); free(o); return NULL; }
            total = (size_t)sz * (size_t)sz * (size_t)sz * 3;
            o = (float *)malloc(total * sizeof(float));
            if (!o) { snprintf(err, errlen, "out of memory"); return NULL; }
            continue;
        }
        if (strncmp(q, "DOMAIN_MIN", 10) == 0 || strncmp(q, "DOMAIN_MAX", 10) == 0) {
            float *t = q[8] == 'I' ? lo : hi;
            if (sscanf(q + 10, "%lf %lf %lf", &a, &b, &c) == 3) { t[0] = (float)a; t[1] = (float)b; t[2] = (float)c; }
            continue;
        }
        if (sscanf(q, "%lf %lf %lf", &a, &b, &c) != 3) continue;    /* other keywords */
        if (!o || k + 3 > total) { snprintf(err, errlen, o ? "more values than LUT_3D_SIZE says" : "values before LUT_3D_SIZE"); free(o); return NULL; }
        o[k++] = (float)a; o[k++] = (float)b; o[k++] = (float)c;
    }
    if (!o || k != total) { snprintf(err, errlen, "%u of %u values", (unsigned)(k / 3), (unsigned)(total / 3)); free(o); return NULL; }
    for (i = 0; i < 3; i++) if (!(hi[i] > lo[i])) { lo[i] = 0.0f; hi[i] = 1.0f; }
    *size = sz;
    return o;
}
