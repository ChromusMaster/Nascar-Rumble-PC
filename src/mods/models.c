/* Models of the user's own (see models.h). */
#include "models.h"
#include "../render/texrep.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UPM 675.0f
#define MAX_V 65536u
#define MAX_F 40000u
#define MAX_MATS 64

static struct {
    nr_user_model *m;
    int n, cap;
    char dump[1024];
    u32 done[256];
    int ndone;
} g;

void nr_user_model_free(nr_user_model *m)
{
    free(m->v); free(m->f);
    memset(m, 0, sizeof(*m));
}

void nr_user_models_reset(void)
{
    int i;
    for (i = 0; i < g.n; i++) nr_user_model_free(&g.m[i]);
    free(g.m);
    memset(&g, 0, sizeof(g));
}

bool nr_user_models_active(void) { return g.n > 0 || g.dump[0]; }

const nr_user_model *nr_user_model_find(u32 id)
{
    int i;
    for (i = 0; i < g.n; i++) if (g.m[i].id == id) return &g.m[i];
    return NULL;
}

int nr_user_slot(const nr_game_model *m, int i)
{
    int k, j, n = 0;
    for (k = 0; k <= i; k++) {
        const nr_game_tex *a = &m->f[k].tex, *b = &m->f[i].tex;
        for (j = 0; j < k; j++) {
            const nr_game_tex *c = &m->f[j].tex;
            if (c->tp_x == a->tp_x && c->tp_y == a->tp_y && c->mode == a->mode && c->clut_x == a->clut_x && c->clut_y == a->clut_y) break;
        }
        if (j < k) continue;       /* not the first with this texture */
        if (a->tp_x == b->tp_x && a->tp_y == b->tp_y && a->mode == b->mode && a->clut_x == b->clut_x && a->clut_y == b->clut_y) return n;
        n++;
    }
    return n;
}

void nr_user_part(const nr_game_model *m, int i, int o[4])
{
    const nr_game_tex *a = &m->f[i].tex;
    int k, j, lo[2] = { 255, 255 }, hi[2] = { 0, 0 };
    for (k = 0; k < m->nf; k++) {
        const nr_game_tex *b = &m->f[k].tex;
        if (b->tp_x != a->tp_x || b->tp_y != a->tp_y || b->mode != a->mode) continue;
        for (j = 0; j < 4; j++) {
            if (j == 2 && !(m->f[k].flags & NR_GM_QUAD)) continue;
            if (b->u[j] < lo[0]) lo[0] = b->u[j];
            if (b->v[j] < lo[1]) lo[1] = b->v[j];
            if (b->u[j] > hi[0]) hi[0] = b->u[j];
            if (b->v[j] > hi[1]) hi[1] = b->v[j];
        }
    }
    o[0] = lo[0]; o[1] = lo[1]; o[2] = hi[0] - lo[0] + 1; o[3] = hi[1] - lo[1] + 1;
}

/* ------------------------------------------------------------- reading */

typedef struct { float (*p)[3]; u32 n, cap; } vecs;

static bool vec_add(vecs *a, const float *v)
{
    if (a->n == a->cap) {
        u32 nc = a->cap ? a->cap * 2 : 1024;
        float (*q)[3] = nc > MAX_V ? NULL : (float (*)[3])realloc(a->p, sizeof(*q) * nc);
        if (!q) return false;
        a->p = q; a->cap = nc;
    }
    memcpy(a->p[a->n++], v, 12);
    return true;
}

/* up to n finite numbers after the keyword; returns how many */
static int numbers(const char *s, float *o, int n)
{
    int k;
    for (k = 0; k < n; k++) {
        char *e;
        double d = strtod(s, &e);
        if (e == s) break;
        if (!(d > -1e6 && d < 1e6)) return -1;
        o[k] = (float)d;
        s = e;
    }
    return k;
}

/* an index of a face: from 1, or from the end when negative */
static bool index_of(long i, u32 n, u32 *o)
{
    if (i > 0 && (unsigned long)i <= n) { *o = (u32)i - 1; return true; }
    if (i < 0 && (unsigned long)-i <= n) { *o = n - (u32)-i; return true; }
    return false;
}

static bool unit(float *v)
{
    float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (!(l > 1e-9f)) return false;
    v[0] /= l; v[1] /= l; v[2] /= l;
    return true;
}

bool nr_user_model_parse(const char *t, size_t len, const char *dir, nr_user_model *o, char *err, size_t en)
{
    vecs v = { NULL, 0, 0 }, vt = { NULL, 0, 0 }, vn = { NULL, 0, 0 };
    struct { char name[64]; s16 slot; u16 rep; } mat[MAX_MATS];
    int nmat = 0, cur = -1, line = 0;
    u32 cap = 0, i;
    size_t at = 0;
    const char *why = NULL;
    memset(o, 0, sizeof(*o));
    while (at < len && !why) {
        char s[1024];
        size_t e = at, n;
        while (e < len && t[e] != '\n') e++;
        n = e - at < sizeof(s) - 1 ? e - at : sizeof(s) - 1;
        memcpy(s, t + at, n);
        s[n] = 0;
        if (n && s[n - 1] == '\r') s[--n] = 0;
        at = e + 1;
        line++;
        if (s[0] == 'v' && (s[1] == ' ' || s[1] == '\t')) {
            float q[3] = { 0, 0, 0 };
            if (numbers(s + 2, q, 3) != 3) why = "a vertex needs three numbers";
            else {
                /* metres in the file, x to the left: right-handed as OBJ wants */
                q[0] *= -UPM; q[1] *= UPM; q[2] *= UPM;
                if (!vec_add(&v, q)) why = "too many vertices";
            }
        } else if (s[0] == 'v' && s[1] == 't') {
            float q[3] = { 0, 0, 0 };
            if (numbers(s + 2, q, 2) != 2) why = "a texture coordinate needs two numbers";
            else { q[1] = 1.0f - q[1]; q[2] = 0.0f; if (!vec_add(&vt, q)) why = "too many texture coordinates"; }
        } else if (s[0] == 'v' && s[1] == 'n') {
            float q[3] = { 0, 0, 0 };
            if (numbers(s + 2, q, 3) != 3) why = "a normal needs three numbers";
            else { q[0] = -q[0]; if (!unit(q)) { q[0] = 0; q[1] = 1; q[2] = 0; } if (!vec_add(&vn, q)) why = "too many normals"; }
        } else if (n > 6 && memcmp(s, "usemtl", 6) == 0) {
            const char *m = s + 6;
            while (*m == ' ' || *m == '\t') m++;
            for (cur = 0; cur < nmat; cur++) if (strcmp(mat[cur].name, m) == 0) break;
            if (cur == nmat) {
                if (nmat == MAX_MATS) { why = "too many materials"; break; }
                nr_strlcpy(mat[nmat].name, m, sizeof(mat[0].name));
                mat[nmat].slot = -1; mat[nmat].rep = 0;
                if (m[0] == 't' && m[1] >= '0' && m[1] <= '9' && strspn(m + 1, "0123456789") == strlen(m + 1)) mat[nmat].slot = (s16)(atoi(m + 1) & 0xFF);
                else if (dir && m[0]) {
                    char name[80];
                    snprintf(name, sizeof(name), "%s.png", mat[nmat].name);
                    if (nr_safe_relative_path(dir, name)) mat[nmat].rep = (u16)nr_texrep_add(dir, name);
                }
                nmat++;
            }
        } else if (s[0] == 'f' && (s[1] == ' ' || s[1] == '\t')) {
            u32 iv[64], it[64], in[64];
            int k = 0, j;
            const char *p = s + 2;
            bool tex = true, nor = true;
            for (;;) {
                long a[3] = { 0, 0, 0 };
                char *q;
                while (*p == ' ' || *p == '\t') p++;
                if (!*p || k == 64) break;
                a[0] = strtol(p, &q, 10);
                if (q == p) { why = "a face that cannot be read"; break; }
                p = q;
                if (*p == '/') { p++; a[1] = strtol(p, &q, 10); p = q; if (*p == '/') { p++; a[2] = strtol(p, &q, 10); p = q; } }
                if (*p && *p != ' ' && *p != '\t') { why = "a face that cannot be read"; break; }
                if (!index_of(a[0], v.n, &iv[k]) || (a[1] && !index_of(a[1], vt.n, &it[k])) || (a[2] && !index_of(a[2], vn.n, &in[k]))) { why = "a face names a vertex that is not there"; break; }
                tex = tex && a[1]; nor = nor && a[2];
                k++;
            }
            if (why) break;
            for (j = 2; j < k; j++) {
                int c[3], m;
                nr_user_face *f;
                float e1[3], e2[3], fn[3];
                c[0] = 0; c[1] = j - 1; c[2] = j;
                if (o->nf == cap) {
                    u32 nc = cap ? cap * 2 : 2048;
                    nr_user_face *q = nc > MAX_F * 2 ? NULL : (nr_user_face *)realloc(o->f, sizeof(*q) * nc);
                    if (!q) { why = "too many faces"; break; }
                    o->f = q; cap = nc;
                }
                if (o->nf >= MAX_F) { why = "too many faces"; break; }
                f = &o->f[o->nf++];
                memset(f, 0, sizeof(*f));
                f->slot = cur >= 0 ? mat[cur].slot : 0;
                f->rep = cur >= 0 ? mat[cur].rep : 0;
                for (m = 0; m < 3; m++) {
                    e1[m] = v.p[iv[c[1]]][m] - v.p[iv[c[0]]][m];
                    e2[m] = v.p[iv[c[2]]][m] - v.p[iv[c[0]]][m];
                }
                fn[0] = e1[1] * e2[2] - e1[2] * e2[1]; fn[1] = e1[2] * e2[0] - e1[0] * e2[2]; fn[2] = e1[0] * e2[1] - e1[1] * e2[0];
                if (!unit(fn)) { fn[0] = fn[2] = 0; fn[1] = 1; }
                for (m = 0; m < 3; m++) {
                    f->v[m] = iv[c[m]];
                    if (tex) { f->uv[m][0] = vt.p[it[c[m]]][0]; f->uv[m][1] = vt.p[it[c[m]]][1]; }
                    memcpy(f->n[m], nor ? vn.p[in[c[m]]] : fn, 12);
                }
            }
        }
    }
    if (!why && (!v.n || !o->nf)) why = "no faces";
    if (why) snprintf(err, en, "line %d: %s", line, why);
    free(vt.p); free(vn.p);
    o->v = v.p; o->nv = v.n;
    for (i = 0; !why && i < o->nf; i++) {
        int k;
        for (k = 0; k < 3; k++) {
            float *q = o->f[i].uv[k];
            /* pictures do not repeat */
            q[0] = q[0] < 0.0f ? 0.0f : q[0] > 1.0f ? 1.0f : q[0];
            q[1] = q[1] < 0.0f ? 0.0f : q[1] > 1.0f ? 1.0f : q[1];
        }
    }
    if (why) nr_user_model_free(o);
    return !why;
}

typedef struct { const char *dir, *rel; int added; } load_ctx;

static void obj_cb(void *user, const char *name, bool is_dir)
{
    load_ctx *c = (load_ctx *)user;
    size_t l = strlen(name);
    nr_user_model m;
    char err[200];
    u8 *data;
    char *e;
    long n;
    u32 id;
    if (is_dir || l != 12 || nr_strcasecmp(name + 8, ".obj") != 0) return;
    id = (u32)strtoul(name, &e, 16);
    if (e != name + 8) return;
    n = nr_read_file_under(c->dir, name, &data, 32u * 1024u * 1024u);
    if (n < 0) { NR_WARN("assets", "mods/%s: models/%s cannot be read", c->rel, name); return; }
    if (!nr_user_model_parse((const char *)data, (size_t)n, c->dir, &m, err, sizeof(err))) NR_WARN("assets", "mods/%s: models/%s: %s", c->rel, name, err);
    else {
        if (g.n == g.cap) {
            int nc = g.cap ? g.cap * 2 : 16;
            nr_user_model *q = (nr_user_model *)realloc(g.m, sizeof(*q) * (size_t)nc);
            if (!q) { nr_user_model_free(&m); free(data); return; }
            g.m = q; g.cap = nc;
        }
        m.id = id;
        g.m[g.n++] = m;
        c->added++;
    }
    free(data);
}

void nr_user_models_load_dir(const char *dir, const char *rel)
{
    load_ctx c;
    c.dir = dir; c.rel = rel; c.added = 0;
    nr_list_dir(dir, obj_cb, &c);
    if (c.added) NR_INFO("assets", "mods/%s: %d replacement model(s)", rel, c.added);
}

/* ------------------------------------------------------------- dump */

void nr_user_models_set_dump(const char *dir) { nr_strlcpy(g.dump, dir ? dir : "", sizeof(g.dump)); }

static void dump_picture(const nr_game_tex *t, const int part[4], const u16 *vram, const char *path)
{
    u32 *px = (u32 *)malloc((size_t)part[2] * (size_t)part[3] * 4);
    int x0, y0;
    if (!px) return;
    for (y0 = 0; y0 < part[3]; y0++)
        for (x0 = 0; x0 < part[2]; x0++) {
            int u = part[0] + x0, v = part[1] + y0;
            u32 y = (t->tp_y + (u32)v) & 511u, x;
            u16 c;
            if (t->mode == 0) { x = vram[y * 1024u + ((t->tp_x + ((u32)u >> 2)) & 1023u)] >> ((u & 3) * 4); c = vram[t->clut_y * 1024u + ((t->clut_x + (x & 15u)) & 1023u)]; }
            else if (t->mode == 1) { x = vram[y * 1024u + ((t->tp_x + ((u32)u >> 1)) & 1023u)] >> ((u & 1) * 8); c = vram[t->clut_y * 1024u + ((t->clut_x + (x & 255u)) & 1023u)]; }
            else c = vram[y * 1024u + ((t->tp_x + (u32)u) & 1023u)];
            px[y0 * part[2] + x0] = (u32)((c & 31) << 3) | (u32)((c >> 5 & 31) << 3) << 8 | (u32)((c >> 10 & 31) << 3) << 16 | (c ? 0xFF000000u : 0u);
        }
    nr_write_png_rgba(path, px, part[2], part[3]);
    free(px);
}

void nr_user_model_dump(const nr_game_model *m, const u16 *vram)
{
    char name[64], path[1200];
    FILE *f, *mt;
    int i, k, last = -1, high = -1, nt = 1;
    if (!g.dump[0] || g.ndone == 256) return;
    for (i = 0; i < g.ndone; i++) if (g.done[i] == m->id) return;
    g.done[g.ndone++] = m->id;
    snprintf(name, sizeof(name), "%08x.obj", m->id);
    nr_path_join(path, sizeof(path), g.dump, name);
    f = nr_fopen(path, "w");
    if (!f) { NR_WARN("assets", "cannot write %s", path); return; }
    snprintf(name, sizeof(name), "%08x.mtl", m->id);
    nr_path_join(path, sizeof(path), g.dump, name);
    mt = nr_fopen(path, "w");
    fprintf(f, "# model %08x of the game: for your own use, never to be shared (docs/LEGAL.md)\nmtllib %08x.mtl\n", m->id, m->id);
    for (i = 0; i < m->nv; i++) fprintf(f, "v %.5f %.5f %.5f\n", (double)(-(float)m->v[i][0] / UPM), (double)((float)m->v[i][1] / UPM), (double)((float)m->v[i][2] / UPM));
    for (i = 0; i < m->nn; i++) fprintf(f, "vn %.4f %.4f %.4f\n", (double)(-(float)m->n[i][0] / 4096.0f), (double)((float)m->n[i][1] / 4096.0f), (double)((float)m->n[i][2] / 4096.0f));
    for (i = 0; i < m->nf; i++) {
        static const int quad[4] = { 0, 1, 2, 3 }, tri[3] = { 0, 1, 3 };
        const nr_game_face *q = &m->f[i];
        bool four = (q->flags & NR_GM_QUAD) != 0;
        int n = four ? 4 : 3, slot = nr_user_slot(m, i), part[4];
        nr_user_part(m, i, part);
        for (k = 0; k < n; k++) {
            int c = four ? quad[k] : tri[k];
            fprintf(f, "vt %.5f %.5f\n", (double)(((float)(q->tex.u[c] - part[0]) + 0.5f) / (float)part[2]), (double)(1.0f - ((float)(q->tex.v[c] - part[1]) + 0.5f) / (float)part[3]));
        }
        if (slot != last) { fprintf(f, "usemtl t%d\n", slot); last = slot; }
        if (slot > high) {
            high = slot;
            if (mt) fprintf(mt, "newmtl t%d\nKd 1 1 1\nmap_Kd %08x_t%d.png\n", slot, m->id, slot);
            snprintf(name, sizeof(name), "%08x_t%d.png", m->id, slot);
            nr_path_join(path, sizeof(path), g.dump, name);
            dump_picture(&q->tex, part, vram, path);
        }
        fprintf(f, "f");
        for (k = 0; k < n; k++) {
            int c = four ? quad[k] : tri[k];
            if (q->flags & NR_GM_LIT) fprintf(f, " %d/%d/%d", q->v[c] + 1, nt + k, q->n[c] + 1);
            else fprintf(f, " %d/%d", q->v[c] + 1, nt + k);
        }
        fprintf(f, "\n");
        nt += n;
    }
    fclose(f);
    if (mt) fclose(mt);
}
