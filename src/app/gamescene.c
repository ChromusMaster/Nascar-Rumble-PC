/* The game's 3D data in RAM (see gamescene.h). */
#include "gamescene.h"

#include <stdlib.h>
#include <string.h>

#define RAM_SIZE 0x200000u

/* n bytes at address a, NULL outside the RAM or not aligned to words */
static const u8 *at(const u8 *ram, u32 a, u32 n)
{
    u32 o = a & 0x1FFFFFFFu;
    if ((a >> 24) != 0x80u || (a & 3) || o >= RAM_SIZE || n > RAM_SIZE - o) return NULL;
    return ram + o;
}
static u32 rd(const u8 *ram, u32 a) { const u8 *p = at(ram, a, 4); return p ? nr_rd32(p) : 0; }
static s16 s16at(const u8 *p) { return (s16)(p[0] | (p[1] << 8)); }
static u16 u16at(const u8 *p) { return (u16)(p[0] | (p[1] << 8)); }

static void place(nr_game_tex *t, u16 clut, u16 tpage)
{
    t->tp_x = (u16)((tpage & 15u) * 64u);
    t->tp_y = (u16)((tpage >> 4 & 1u) * 256u);
    t->semi_mode = (u8)(tpage >> 5 & 3u);
    t->mode = (u8)(tpage >> 7 & 3u);
    if (t->mode == 3) t->mode = 2;
    t->clut_x = (u16)((clut & 63u) * 16u);
    t->clut_y = (u16)(clut >> 6 & 511u);
}

/* ------------------------------------------------------------- track */

#define SEG_SIZE 0x4Cu

static u32 segments(const u8 *ram, u32 *rec)
{
    u32 t = rd(ram, NR_GD_TRACK), n;
    const u8 *p = at(ram, t, 0x3C);
    if (!p) return 0;
    n = u16at(p + 0x20);
    if (!n || n > NR_GD_VIS_STEP - 4 || !at(ram, t + 0x3C, n * 4)) return 0;
    *rec = t;
    return n;
}

u32 nr_game_track_key(const u8 *ram)
{
    u32 t, n = segments(ram, &t), k, i;
    if (!n) return 0;
    k = t * 31u + n;
    for (i = 0; i < 5; i++) k = k * 0x01000193u ^ rd(ram, t + 4 * i);
    for (i = 0; i < n; i += 7) k = k * 0x01000193u ^ rd(ram, t + 0x3C + 4 * i);
    k = k * 0x01000193u ^ rd(ram, rd(ram, t + 0x3C) + 8) ^ (rd(ram, rd(ram, rd(ram, t + 0x3C))) << 1);
    return k ? k : 1;
}

void nr_game_track_free(nr_game_track *t)
{
    free(t->v); free(t->tri); free(t->seg);
    memset(t, 0, sizeof(*t));
}

bool nr_game_track_read(const u8 *ram, nr_game_track *t)
{
    u32 rec, n = segments(ram, &rec), i, j, k, nv = 0, nf = 0;
    memset(t, 0, sizeof(*t));
    if (!n) return false;
    for (i = 0; i < n; i++) {
        const u8 *s = at(ram, rd(ram, rec + 0x3C + 4 * i), SEG_SIZE);
        if (!s || !at(ram, nr_rd32(s), s[0x21] * 4u) || !at(ram, nr_rd32(s + 4) & ~3u, s[0x22] * 10u + 2u)) return false;
        nv += s[0x21]; nf += s[0x22];
    }
    t->v = (float (*)[3])malloc(sizeof(*t->v) * (nv + 1));
    t->tri = (nr_game_tri *)calloc(nf * 2 + 1, sizeof(*t->tri));
    t->seg = (u32 *)malloc(sizeof(u32) * (n + 1));
    if (!t->v || !t->tri || !t->seg) { nr_game_track_free(t); return false; }
    t->nseg = n;
    t->colours = rd(ram, rec);
    for (i = 0; i < NR_GD_LEVELS; i++) t->regions[i] = rd(ram, rec + 4 + 4 * i);
    for (i = 0; i < n; i++) {
        const u8 *s = at(ram, rd(ram, rec + 0x3C + 4 * i), SEG_SIZE), *vp = at(ram, nr_rd32(s), s[0x21] * 4u);
        const u8 *fp = ram + (nr_rd32(s + 4) & 0x1FFFFFu), *ep = NULL;
        u32 first = t->nv, edges = nr_rd32(s + 0x40);
        if (at(ram, edges & ~3u, s[0x22] * 2u + 2u)) ep = ram + (edges & 0x1FFFFFu);
        t->seg[i] = t->ntri;
        for (j = 0; j < s[0x21]; j++) {
            /* origin in units of 16, vertices in units of 64 from it */
            u32 w = nr_rd32(vp + 4 * j);
            float *v = t->v[t->nv++];
            v[0] = ((float)(s32)nr_rd32(s + 8) + (float)((w >> 21 & 0x7FFu) * 4u)) * 16.0f;
            v[1] = ((float)(s32)nr_rd32(s + 12) + (float)((w & 0x3FFu) * 4u)) * 16.0f;
            v[2] = ((float)(s32)nr_rd32(s + 16) + (float)((w >> 10 & 0x7FFu) * 4u)) * 16.0f;
        }
        for (j = 0; j < s[0x22]; j++) {
            /* the console draws a quad as the triangles 0 1 3 and 1 2 3 */
            static const u8 half[2][3] = { { 0, 1, 3 }, { 1, 2, 3 } };
            const u8 *f = fp + 10 * j;
            u16 w = u16at(f + 8);
            int h;
            if (f[0] >= s[0x21] || f[1] >= s[0x21] || f[2] >= s[0x21] || f[3] >= s[0x21]) { nr_game_track_free(t); return false; }
            for (h = 0; h < (f[2] == f[3] ? 1 : 2); h++) {
                nr_game_tri *q = &t->tri[t->ntri];
                for (k = 0; k < 3; k++) {
                    q->corner[k] = half[h][k];
                    q->v[k] = first + f[half[h][k]];
                    q->col[k] = f[4 + ((w & 0x800u) ? 0 : half[h][k])];
                }
                if (q->v[0] == q->v[1] || q->v[1] == q->v[2] || q->v[0] == q->v[2]) continue;
                q->region = (u16)(w & 0x7FFu);
                q->flags = (u8)(((w & 0x800u) ? NR_GT_FLAT : 0) | ((w & 0x2000u) ? NR_GT_OVER : 0) | ((w & 0x8000u) ? NR_GT_SEMI : 0));
                q->surface = ep ? s[0x48 + (ep[2 * j + 1] >> 4 & 3)] : 0xFF;
                if (q->region >= t->nregions) t->nregions = q->region + 1u;
                t->ntri++;
            }
        }
    }
    t->seg[n] = t->ntri;
    for (i = 0; i < NR_GD_LEVELS; i++) if (!at(ram, t->regions[i], t->nregions * 12u)) { nr_game_track_free(t); return false; }
    if (!at(ram, t->colours, 1024) || !t->ntri) { nr_game_track_free(t); return false; }
    t->key = nr_game_track_key(ram);
    return true;
}

bool nr_game_track_tex(const u8 *ram, const nr_game_track *t, int level, u32 region, nr_game_tex *o)
{
    const u8 *r = region < t->nregions ? at(ram, t->regions[level & 3] + region * 12u, 12) : NULL;
    int k;
    if (!r) return false;
    place(o, u16at(r + 2), u16at(r + 6));
    for (k = 0; k < 4; k++) {
        const u8 *q = r + (k == 0 ? 0 : k == 1 ? 4 : k == 2 ? 8 : 10);
        o->u[k] = q[0]; o->v[k] = q[1];
    }
    return true;
}

void nr_game_track_colour(const u8 *ram, const nr_game_track *t, u8 e, u8 rgb[3])
{
    const u8 *c = at(ram, t->colours + e * 4u, 4);
    rgb[0] = c ? c[0] : 128; rgb[1] = c ? c[1] : 128; rgb[2] = c ? c[2] : 128;
}

/* ------------------------------------------------------------- models */

/* list `lod` of a table of vertices or normals: s32 count, then 4 x s16 each;
 * NULL: none there (a model without light, like the funnel of the tornado, has
 * no normals) */
static s16 (*vectors(const u8 *ram, u32 table, int lod, int *n))[3]
{
    u32 a = rd(ram, table + 4u + 4u * (u32)lod), c;
    const u8 *p = at(ram, a, 4);
    s16 (*o)[3];
    u32 i;
    *n = 0;
    if (!p) return NULL;
    c = nr_rd32(p);
    if (!c || c > 256 || !(p = at(ram, a + 4, c * 8))) return NULL;
    o = (s16 (*)[3])malloc(sizeof(*o) * c);
    if (!o) return NULL;
    for (i = 0; i < c; i++) { o[i][0] = s16at(p + 8 * i); o[i][1] = s16at(p + 8 * i + 2); o[i][2] = s16at(p + 8 * i + 4); }
    *n = (int)c;
    return o;
}

void nr_game_model_free(nr_game_model *m)
{
    free(m->v); free(m->n); free(m->f);
    memset(m, 0, sizeof(*m));
}

static u32 crc_words(u32 c, const void *d, size_t n) { return nr_crc32(c, (const u8 *)d, n); }

bool nr_game_model_read(const u8 *ram, u32 model, int lod, nr_game_model *m)
{
    const u8 *h = at(ram, model, 0x3C), *p;
    u32 fa, n, i;
    int k;
    memset(m, 0, sizeof(*m));
    if (!h || lod < 0 || lod > 7 || (h[0x0C] && lod >= h[0x0C])) return false;
    m->v = vectors(ram, nr_rd32(h + 0x1C), lod, &m->nv);
    m->n = vectors(ram, nr_rd32(h + 0x20), lod, &m->nn);
    fa = nr_rd32(h + 0x24);
    n = rd(ram, fa);
    p = n && n <= 1024 ? at(ram, fa + 4, n * 24) : NULL;
    if (!m->v || !p) { nr_game_model_free(m); return false; }
    m->f = (nr_game_face *)calloc(n, sizeof(*m->f));
    if (!m->f) { nr_game_model_free(m); return false; }
    m->id = crc_words(crc_words(0, m->v, sizeof(*m->v) * (size_t)m->nv), m->n, sizeof(*m->n) * (size_t)m->nn);
    for (i = 0; i < n; i++, p += 24) {
        nr_game_face *f = &m->f[i];
        u32 w = nr_rd32(p);
        u8 topo[12];
        f->flags = (u8)(((w & 0x10u) ? NR_GM_GOURAUD : 0) | ((w & 0x20000u) || (w & 0x10u) ? NR_GM_LIT : 0) | ((w & 0x10000u) ? NR_GM_SHINE : 0) |
                        ((w & 0x40000u) ? NR_GM_SHINE2 : 0) | (p[18] != p[19] ? NR_GM_QUAD : 0) | ((w & 2u) ? NR_GM_SEMI : 0));
        for (k = 0; k < 4; k++) {
            f->v[k] = p[16 + k];
            f->n[k] = (f->flags & NR_GM_GOURAUD) ? p[20 + k] : p[20];
            if (f->v[k] >= m->nv || ((f->flags & NR_GM_LIT) && f->n[k] >= m->nn)) { nr_game_model_free(m); return false; }
        }
        for (k = 0; k < 3; k++) f->rgb[k] = p[21 + k];
        place(&f->tex, u16at(p + 6), u16at(p + 10));
        f->tex.u[0] = p[4]; f->tex.v[0] = p[5]; f->tex.u[1] = p[8]; f->tex.v[1] = p[9];
        f->tex.u[2] = p[12]; f->tex.v[2] = p[13]; f->tex.u[3] = p[14]; f->tex.v[3] = p[15];
        memcpy(topo, f->v, 4); memcpy(topo + 4, f->n, 4); topo[8] = (u8)(f->flags & ~NR_GM_SEMI); topo[9] = topo[10] = topo[11] = 0;
        m->id = crc_words(m->id, topo, sizeof(topo));
        m->nf++;
    }
    memcpy(m->lamp, h + 0x2C, sizeof(m->lamp));
    return true;
}

static u32 mix_words(u32 k, const u8 *p, u32 n)
{
    u32 i;
    for (i = 0; i < n; i += 4) { k = (k ^ nr_rd32(p + i)) * 0x9E3779B1u; k ^= k >> 15; }
    return k;
}

u32 nr_game_model_sig(const u8 *ram, u32 model, int lod)
{
    const u8 *h = at(ram, model, 0x3C), *p;
    u32 k = 0x811C9DC5u, n, fa, t;
    if (!h || lod < 0 || lod > 7) return 0;
    for (t = 0; t < 2; t++) {
        u32 a = rd(ram, nr_rd32(h + 0x1C + 4 * t) + 4u + 4u * (u32)lod);
        n = rd(ram, a);
        if ((!n && !t) || n > 256 || !(p = at(ram, a + 4, n ? n * 8 : 4))) return 0;
        k = mix_words(k, p, n * 8);
    }
    fa = nr_rd32(h + 0x24);
    n = rd(ram, fa);
    if (!n || n > 1024 || !(p = at(ram, fa + 4, n * 24))) return 0;
    k = mix_words(k ^ n, p, n * 24);
    return k ? k : 1;
}

int nr_game_instances(const u8 *ram)
{
    const u8 *w = at(ram, rd(ram, NR_GD_WORK), NR_GD_MODELS + 8);
    int n = w ? s16at(w + NR_GD_MODELS) : 0;
    return n < 0 ? 0 : n > 64 ? 64 : n;
}

bool nr_game_instance_get(const u8 *ram, int i, nr_game_instance *o)
{
    u32 a = rd(ram, rd(ram, NR_GD_WORK) + NR_GD_MODELS + 4u + 4u * (u32)i);
    const u8 *p = at(ram, a, 0x8C);
    int k;
    if (!p) return false;
    o->at = a;
    o->model = nr_rd32(p);
    o->lod = s16at(p + 0x48);
    o->flags = p[0x4A];
    o->ground = s16at(p + 0x4C) * 16;
    o->shine = nr_rd32(p + 0x54);
    o->light = nr_rd32(p + 0x58);
    for (k = 0; k < 9; k++) o->rot[k] = (s32)nr_rd32(p + 0x5C + 4 * k);
    for (k = 0; k < 3; k++) o->pos[k] = (s32)nr_rd32(p + 0x80 + 4 * k);
    return true;
}

bool nr_game_wheels_get(const u8 *ram, u32 light, nr_game_wheels *o)
{
    /* +0x40: the four records, from the front right one around the car;
     * +0x64: how low they hang; +0x148: from the weight to the rear axle, to
     * the front axle, to the wheels at the sides. The origin of the body is 28
     * units behind the weight (seen on every car whose wheels were placed). */
    const u8 *p = at(ram, light, 0x154);
    float low, rear, front, half;
    int k;
    if (!p) return false;
    low = (float)(s32)nr_rd32(p + 0x64);
    rear = (float)(s32)nr_rd32(p + 0x148); front = (float)(s32)nr_rd32(p + 0x14C); half = (float)(s32)nr_rd32(p + 0x150);
    if (low < 0.0f || low > 1000.0f || rear < 300.0f || rear > 3000.0f || front < 300.0f || front > 3000.0f || half < 200.0f || half > 1500.0f) return false;
    for (k = 0; k < NR_GD_WHEELS; k++) {
        o->at[k] = nr_rd32(p + 0x40 + 4 * k);
        if (!at(ram, o->at[k], 0x8C)) return false;
        o->model[k] = rd(ram, o->at[k]);
        o->place[k][0] = k == 0 || k == 3 ? half : -half;
        o->place[k][1] = -low;
        o->place[k][2] = (k < 2 ? front : -rear) + 28.0f;
    }
    return true;
}

bool nr_game_light_get(const u8 *ram, u32 record, nr_game_light *o)
{
    /* the words of the GTE control registers 8-12 and 16-20, then the
     * ambient colour (12 bits of fraction, 1.0 = 255) and RGB */
    const u8 *p = at(ram, record, 0x30);
    int k;
    if (!p) return false;
    for (k = 0; k < 9; k++) { o->dir[k] = (float)s16at(p + 2 * k) / 4096.0f; o->col[k] = (float)s16at(p + 0x14 + 2 * k) / 4096.0f; }
    for (k = 0; k < 3; k++) { o->back[k] = (float)s16at(p + 0x26 + 2 * k) / 4096.0f; o->base[k] = (float)p[0x2C + k] / 128.0f; }
    return true;
}
