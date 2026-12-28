/* Texture replacement (see texrep.h). */
#include "texrep.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BLK 16
#define BCOLS (1024 / BLK)
#define BROWS (512 / BLK)
#define UPLOADS 65536
#define MEMO 8192

typedef struct {
    u64 index, clut;
    bool any_clut;      /* <index>.png: every palette */
    int dir;            /* index into dirs */
    int state;          /* 0 not loaded, -1 failed, >0 entry number */
} key_entry;

typedef struct {
    u32 key[3];         /* tp_x|tp_y, clut_x|clut_y|mode, uv bounds */
    u32 gen;
    bool used;
    u16 rep;
    u8 u0, v0;
    u16 w, h;
} memo_entry;

static struct {
    bool active;
    key_entry *keys;
    int nkeys, cap_keys;
    bool sorted;
    char (*dirs)[1024];
    int ndirs;
    struct { int ax, ay, w, h; u32 *rgba; } *img;
    int nimg, cap_img;
    int shelf_x, shelf_y, shelf_h;
    bool atlas_full;
    u32 *owner;
    struct { u32 id; u16 x, y, w, h; } up[UPLOADS];
    u32 next_id;
    u32 gen[BCOLS * BROWS];
    u8 dirty[BCOLS * BROWS];
    u32 clock;
    memo_entry memo[MEMO];
    char dump[1100];
    u64 (*dumped)[2];
    int ndumped, cap_dumped;
} T;

void nr_texrep_reset(void)
{
    int i;
    for (i = 0; i < T.nimg; i++) free(T.img[i].rgba);
    free(T.img);
    free(T.keys);
    free(T.dirs);
    free(T.owner);
    free(T.dumped);
    memset(&T, 0, sizeof(T));
}

static bool enable(void)
{
    if (T.active) return true;
    T.owner = (u32 *)calloc(1024 * 512, sizeof(u32));
    if (!T.owner) return false;
    T.active = true;
    return true;
}

bool nr_texrep_active(void) { return T.active; }

static bool hex64(const char *s, u64 *out)
{
    u64 v = 0;
    int i;
    for (i = 0; i < 16; i++) {
        char c = s[i];
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return false;
        v = (v << 4) | (u64)d;
    }
    *out = v;
    return true;
}

typedef struct { int dir; int added; } load_ctx;

static void png_cb(void *user, const char *name, bool is_dir)
{
    load_ctx *c = (load_ctx *)user;
    size_t l = strlen(name);
    key_entry k;
    memset(&k, 0, sizeof(k));
    if (is_dir) return;
    if (l == 20 && nr_strcasecmp(name + 16, ".png") == 0 && hex64(name, &k.index)) {
        k.any_clut = true;
    } else if (!(l == 37 && name[16] == '_' && nr_strcasecmp(name + 33, ".png") == 0 && hex64(name, &k.index) && hex64(name + 17, &k.clut))) {
        return;
    }
    if (T.nkeys == T.cap_keys) {
        int nc = T.cap_keys ? T.cap_keys * 2 : 64;
        key_entry *n = (key_entry *)realloc(T.keys, sizeof(key_entry) * (size_t)nc);
        if (!n) return;
        T.keys = n;
        T.cap_keys = nc;
    }
    k.dir = c->dir;
    T.keys[T.nkeys++] = k;
    T.sorted = false;
    c->added++;
}

void nr_texrep_load_dir(const char *dir, const char *rel)
{
    load_ctx c;
    char (*nd)[1024] = (char (*)[1024])realloc(T.dirs, sizeof(*T.dirs) * (size_t)(T.ndirs + 1));
    if (!nd || !enable()) return;
    T.dirs = nd;
    nr_strlcpy(T.dirs[T.ndirs], dir, sizeof(T.dirs[0]));
    c.dir = T.ndirs++;
    c.added = 0;
    nr_list_dir(dir, png_cb, &c);
    if (c.added) NR_INFO("assets", "mods/%s: %d replacement texture(s)", rel, c.added);
}

void nr_texrep_set_dump(const char *dir)
{
    if (!dir || !*dir || !enable()) return;
    nr_strlcpy(T.dump, dir, sizeof(T.dump));
}

/* ------------------------------------------------------------ VRAM tracking */

static void blocks(int x, int y, int w, int h, u8 dirty)
{
    int c0, r0, c1, r1, r, c;
    if (w <= 0 || h <= 0) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x >= 1024 || y >= 512 || w <= 0 || h <= 0) return;
    if (x + w > 1024) w = 1024 - x;
    if (y + h > 512) h = 512 - y;
    c0 = x / BLK; r0 = y / BLK; c1 = (x + w - 1) / BLK; r1 = (y + h - 1) / BLK;
    T.clock++;
    for (r = r0; r <= r1; r++)
        for (c = c0; c <= c1; c++) { T.gen[r * BCOLS + c] = T.clock; T.dirty[r * BCOLS + c] = dirty; }
}

static void own(int x, int y, int w, int h, u32 id)
{
    int r, i;
    if (x < 0 || y < 0 || x + w > 1024 || y + h > 512) return;
    for (r = y; r < y + h; r++) for (i = x; i < x + w; i++) T.owner[r * 1024 + i] = id;
}

void nr_texrep_vram_upload(int x, int y, int w, int h)
{
    u32 id;
    if (!T.active || w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > 1024 || y + h > 512) { if (T.active) blocks(x, y, w, h, 0); return; }
    id = ++T.next_id;
    if (!id) id = ++T.next_id;
    T.up[id % UPLOADS].id = id;
    T.up[id % UPLOADS].x = (u16)x; T.up[id % UPLOADS].y = (u16)y;
    T.up[id % UPLOADS].w = (u16)w; T.up[id % UPLOADS].h = (u16)h;
    own(x, y, w, h, id);
    blocks(x, y, w, h, 0);
}

void nr_texrep_vram_write(int x, int y, int w, int h)
{
    if (!T.active) return;
    if (x >= 0 && y >= 0 && x + w <= 1024 && y + h <= 512) own(x, y, w, h, 0);
    blocks(x, y, w, h, 1);
}

void nr_texrep_vram_draw(int x0, int y0, int x1, int y1)
{
    if (!T.active) return;
    blocks(x0, y0, x1 - x0 + 1, y1 - y0 + 1, 1);
}

static u32 rect_gen(int x, int y, int w, int h, bool *dirty)
{
    int c0 = x / BLK, r0 = y / BLK, c1 = (x + w - 1) / BLK, r1 = (y + h - 1) / BLK, r, c;
    u32 g = 0;
    for (r = r0; r <= r1; r++)
        for (c = c0; c <= c1; c++) {
            g = g * 31u + T.gen[r * BCOLS + c];
            if (T.dirty[r * BCOLS + c]) *dirty = true;
        }
    return g;
}

/* ------------------------------------------------------------ identity */

static u64 fnv(u64 h, const u16 *p, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        h ^= (u8)p[i]; h *= 0x100000001B3ull;
        h ^= (u8)(p[i] >> 8); h *= 0x100000001B3ull;
    }
    return h;
}

static int cmp_key(const void *a, const void *b)
{
    const key_entry *x = (const key_entry *)a, *y = (const key_entry *)b;
    if (x->index != y->index) return x->index < y->index ? -1 : 1;
    if (x->any_clut != y->any_clut) return x->any_clut ? 1 : -1;   /* the exact palette first */
    if (x->clut != y->clut) return x->clut < y->clut ? -1 : 1;
    return 0;
}

static key_entry *find_key(u64 index, u64 clut)
{
    int lo = 0, hi = T.nkeys - 1, first = -1, i;
    if (!T.nkeys) return NULL;
    if (!T.sorted) { qsort(T.keys, (size_t)T.nkeys, sizeof(key_entry), cmp_key); T.sorted = true; }
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (T.keys[mid].index >= index) { if (T.keys[mid].index == index) first = mid; hi = mid - 1; }
        else lo = mid + 1;
    }
    if (first < 0) return NULL;
    for (i = first; i < T.nkeys && T.keys[i].index == index; i++)
        if (T.keys[i].any_clut || T.keys[i].clut == clut) return &T.keys[i];
    return NULL;
}

/* a picture into the atlas; takes the pixels. Entry number, or -1 */
static int add_image(u32 *rgba, int w, int h)
{
    if (T.shelf_x + w > NR_TEXREP_ATLAS) { T.shelf_y += T.shelf_h; T.shelf_x = 0; T.shelf_h = 0; }
    if (T.shelf_y + h > NR_TEXREP_ATLAS) {
        free(rgba);
        if (!T.atlas_full) NR_WARN("assets", "texture atlas full (%d pictures): the next replacements are not used", T.nimg);
        T.atlas_full = true;
        return -1;
    }
    if (T.nimg == T.cap_img) {
        int nc = T.cap_img ? T.cap_img * 2 : 64;
        void *p = realloc(T.img, sizeof(*T.img) * (size_t)nc);
        if (!p) { free(rgba); return -1; }
        T.img = p;
        T.cap_img = nc;
    }
    T.img[T.nimg].ax = T.shelf_x; T.img[T.nimg].ay = T.shelf_y;
    T.img[T.nimg].w = w; T.img[T.nimg].h = h; T.img[T.nimg].rgba = rgba;
    T.nimg++;
    T.shelf_x += w;
    if (h > T.shelf_h) T.shelf_h = h;
    return T.nimg;
}

static u32 *read_picture(const char *dir, const char *name, int *w, int *h)
{
    char path[1200];
    u8 *data;
    u32 *rgba;
    long n = nr_read_file_under(dir, name, &data, 64u * 1024u * 1024u);
    if (n < 0) { NR_WARN("assets", "texture %s cannot be read", name); return NULL; }   /* the name may use capitals */
    rgba = nr_read_png(data, (size_t)n, w, h);
    free(data);
    nr_path_join(path, sizeof(path), dir, name);
    if (!rgba) { NR_WARN("assets", "%s: PNG not supported (8-bit, not interlaced)", path); return NULL; }
    if (*w > 1024 || *h > 1024) { free(rgba); NR_WARN("assets", "%s: larger than 1024x1024", path); return NULL; }
    return rgba;
}

int nr_texrep_add(const char *dir, const char *name)
{
    int w = 0, h = 0, k;
    u32 *px;
    if (!enable()) return 0;
    px = read_picture(dir, name, &w, &h);
    k = px ? add_image(px, w, h) : -1;
    return k > 0 ? k : 0;
}

int nr_texrep_add_pixels(const u32 *rgba, int w, int h)
{
    u32 *px;
    int k;
    if (w <= 0 || h <= 0 || w > 1024 || h > 1024 || !(px = (u32 *)malloc((size_t)w * (size_t)h * 4))) return 0;
    memcpy(px, rgba, (size_t)w * (size_t)h * 4);
    k = add_image(px, w, h);
    return k > 0 ? k : 0;
}

static int place(key_entry *k)
{
    char name[48];
    u32 *rgba;
    int w = 0, h = 0;
    if (k->any_clut) snprintf(name, sizeof(name), "%016llx.png", (unsigned long long)k->index);
    else snprintf(name, sizeof(name), "%016llx_%016llx.png", (unsigned long long)k->index, (unsigned long long)k->clut);
    rgba = read_picture(T.dirs[k->dir], name, &w, &h);
    k->state = rgba ? add_image(rgba, w, h) : -1;
    return k->state;
}

static void dump_tex(const u16 *vram, int mode, int vx, int vy, int tw, int th, int cx, int cy, u64 index, u64 clut)
{
    int lo = 0, hi = T.ndumped - 1, at, x, y;
    char name[48], path[1200];
    u32 *img;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (T.dumped[mid][0] == index && T.dumped[mid][1] == clut) return;
        if (T.dumped[mid][0] < index || (T.dumped[mid][0] == index && T.dumped[mid][1] < clut)) lo = mid + 1; else hi = mid - 1;
    }
    at = lo;
    if (T.ndumped == T.cap_dumped) {
        int nc = T.cap_dumped ? T.cap_dumped * 2 : 256;
        void *p = realloc(T.dumped, sizeof(*T.dumped) * (size_t)nc);
        if (!p) return;
        T.dumped = p;
        T.cap_dumped = nc;
    }
    memmove(T.dumped + at + 1, T.dumped + at, sizeof(*T.dumped) * (size_t)(T.ndumped - at));
    T.dumped[at][0] = index; T.dumped[at][1] = clut;
    T.ndumped++;
    img = (u32 *)malloc((size_t)tw * th * 4);
    if (!img) return;
    for (y = 0; y < th; y++)
        for (x = 0; x < tw; x++) {
            u16 c;
            u32 r, g, b, a;
            if (mode == 0) c = vram[(cy * 1024) + cx + ((vram[(vy + y) * 1024 + vx + x / 4] >> ((x & 3) * 4)) & 15)];
            else if (mode == 1) c = vram[(cy * 1024) + ((cx + ((vram[(vy + y) * 1024 + vx + x / 2] >> ((x & 1) * 8)) & 255)) & 1023)];
            else c = vram[(vy + y) * 1024 + vx + x];
            r = c & 31; g = (c >> 5) & 31; b = (c >> 10) & 31;
            r = (r << 3) | (r >> 2); g = (g << 3) | (g >> 2); b = (b << 3) | (b >> 2);
            a = c == 0 ? 0 : (c & 0x8000) ? 128 : 255;
            img[y * tw + x] = r | (g << 8) | (b << 16) | (a << 24);
        }
    if (mode == 2) snprintf(name, sizeof(name), "%016llx_%016llx.png", (unsigned long long)index, 0ull);
    else snprintf(name, sizeof(name), "%016llx_%016llx.png", (unsigned long long)index, (unsigned long long)clut);
    nr_path_join(path, sizeof(path), T.dump, name);
    if (!nr_file_exists(path)) nr_write_png_rgba(path, img, tw, th);
    free(img);
}

void nr_texrep_resolve(const u16 *vram, nr_rcmd *c)
{
    int mode = c->tp_mode, sh = mode == 0 ? 2 : mode == 1 ? 1 : 0;
    int u0, v0, u1, v1, vx0, vy0, vx1, vy1, rx, ry, rw, rh, tu0, tv0, tw, th;
    int cw = mode == 0 ? 16 : mode == 1 ? 256 : 0;
    u32 key[3], gen, slot, id;
    bool dirty = false;
    memo_entry *m;
    u64 index, clut = 0;
    key_entry *k;
    c->rep = 0;
    if (!T.active || !(c->flags & RF_TEXTURED) || (c->texwin & 0xFFFFF)) return;
    u0 = c->uv_min_u < 0 ? 0 : c->uv_min_u; v0 = c->uv_min_v < 0 ? 0 : c->uv_min_v;
    u1 = c->uv_max_u > 255 ? 255 : c->uv_max_u; v1 = c->uv_max_v > 255 ? 255 : c->uv_max_v;
    if (u1 < u0 || v1 < v0) return;
    vx0 = c->tp_x + (u0 >> sh); vx1 = c->tp_x + (u1 >> sh); vy0 = c->tp_y + v0; vy1 = c->tp_y + v1;
    if (vx1 >= 1024 || vy1 >= 512 || (cw && c->clut_x + cw > 1024)) return;
    key[0] = (u32)c->tp_x | ((u32)c->tp_y << 16);
    key[1] = (u32)c->clut_x | ((u32)c->clut_y << 10) | ((u32)mode << 20);
    key[2] = (u32)u0 | ((u32)v0 << 8) | ((u32)u1 << 16) | ((u32)v1 << 24);
    gen = rect_gen(vx0, vy0, vx1 - vx0 + 1, vy1 - vy0 + 1, &dirty);
    if (cw) gen = gen * 131u + rect_gen(c->clut_x, c->clut_y, cw, 1, &dirty);
    slot = (key[0] * 2654435761u ^ key[1] * 40503u ^ key[2] * 2246822519u) % MEMO;
    m = &T.memo[slot];
    if (m->used && m->gen == gen && memcmp(m->key, key, sizeof(key)) == 0) {
        if (m->rep) { c->rep = m->rep; c->rep_u0 = m->u0; c->rep_v0 = m->v0; c->rep_w = m->w; c->rep_h = m->h; }
        return;
    }
    memcpy(m->key, key, sizeof(key));
    m->gen = gen;
    m->used = true;
    m->rep = 0;
    if (dirty) return;   /* drawn by the GPU (render target): never replaced */
    /* the uploaded rectangle that holds the texels, if it is still whole */
    rx = vx0; ry = vy0; rw = vx1 - vx0 + 1; rh = vy1 - vy0 + 1;
    id = T.owner[vy0 * 1024 + vx0];
    if (id && T.up[id % UPLOADS].id == id) {
        int ux = T.up[id % UPLOADS].x, uy = T.up[id % UPLOADS].y, uw = T.up[id % UPLOADS].w, uh = T.up[id % UPLOADS].h;
        if (ux <= vx0 && uy <= vy0 && ux + uw > vx1 && uy + uh > vy1 && T.owner[uy * 1024 + ux] == id &&
            T.owner[(uy + uh - 1) * 1024 + ux + uw - 1] == id && T.owner[vy1 * 1024 + vx1] == id) {
            rx = ux; ry = uy; rw = uw; rh = uh;
        }
    }
    /* the texture page bounds the picture: 256 texels, from the page origin */
    if (rx < c->tp_x) { rw -= c->tp_x - rx; rx = c->tp_x; }
    if (ry < c->tp_y) { rh -= c->tp_y - ry; ry = c->tp_y; }
    if (((rx - c->tp_x + rw) << sh) > 256) rw = (256 >> sh) - (rx - c->tp_x);
    if (ry - c->tp_y + rh > 256) rh = 256 - (ry - c->tp_y);
    if (rw <= 0 || rh <= 0) return;
    tu0 = (rx - c->tp_x) << sh; tv0 = ry - c->tp_y; tw = rw << sh; th = rh;
    {
        int y;
        index = 0xCBF29CE484222325ull ^ (u64)mode;
        for (y = 0; y < rh; y++) index = fnv(index, vram + (ry + y) * 1024 + rx, rw);
        if (cw) clut = fnv(0xCBF29CE484222325ull, vram + c->clut_y * 1024 + c->clut_x, cw);
    }
    if (T.dump[0]) dump_tex(vram, mode, rx, ry, tw, th, c->clut_x, c->clut_y, index, clut);
    k = find_key(index, clut);
    if (!k || k->state < 0) return;
    if (k->state == 0 && place(k) < 0) return;
    m->rep = (u16)k->state;
    m->u0 = (u8)tu0; m->v0 = (u8)tv0; m->w = (u16)tw; m->h = (u16)th;
    c->rep = m->rep; c->rep_u0 = m->u0; c->rep_v0 = m->v0; c->rep_w = m->w; c->rep_h = m->h;
}

int nr_texrep_placed(void) { return T.nimg; }

bool nr_texrep_image_get(int entry, nr_texrep_image *out)
{
    if (entry < 1 || entry > T.nimg) return false;
    out->ax = T.img[entry - 1].ax; out->ay = T.img[entry - 1].ay;
    out->w = T.img[entry - 1].w; out->h = T.img[entry - 1].h;
    out->rgba = T.img[entry - 1].rgba;
    return true;
}
