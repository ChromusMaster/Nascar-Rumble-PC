/* The mesh of the track the game loaded last (see trackmesh.h). */
#include "trackmesh.h"
#include "gamestate.h"
#include "../audio/spatial.h"
#include "../formats/formats.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MAX_TRK 64

struct nr_trackfiles {
    nr_disc *disc;
    struct { u32 lba, nsec; char path[160]; } trk[MAX_TRK];
    int ntrk, seen;
    bool host_read;
    bool named;             /* the game's memory names the track */
};

static void read_hook(void *user, u32 lba)
{
    nr_trackfiles *o = (nr_trackfiles *)user;
    int i;
    if (o->host_read || o->named) return;
    for (i = 0; i < o->ntrk; i++) if (lba >= o->trk[i].lba && lba < o->trk[i].lba + o->trk[i].nsec) { o->seen = i; return; }
}

nr_trackfiles *nr_trackfiles_open(nr_disc *d)
{
    nr_trackfiles *o;
    int i;
    if (!d) return NULL;
    o = (nr_trackfiles *)calloc(1, sizeof(*o));
    if (!o) return NULL;
    o->disc = d;
    o->seen = -1;
    for (i = 0; i < nr_iso_count(d) && o->ntrk < MAX_TRK; i++) {
        const nr_iso_entry *e = nr_iso_get(d, i);
        size_t l = strlen(e->path);
        if (e->is_dir || l < 4 || nr_strcasecmp(e->path + l - 4, ".TRK") != 0) continue;
        o->trk[o->ntrk].lba = e->lba;
        o->trk[o->ntrk].nsec = (e->size + 2047) / 2048;
        nr_strlcpy(o->trk[o->ntrk].path, e->path, sizeof(o->trk[0].path));
        o->ntrk++;
    }
    nr_disc_set_read_hook(d, read_hook, o);
    return o;
}

void nr_trackfiles_close(nr_trackfiles *t)
{
    if (!t) return;
    nr_disc_set_read_hook(t->disc, NULL, NULL);
    free(t);
}

int nr_trackfiles_seen(const nr_trackfiles *t) { return t ? t->seen : -1; }

void nr_trackfiles_look(nr_trackfiles *t, psx *p)
{
    const u8 *name = t ? psx_ram_ptr(p, NR_GS_TRACK_FILE) : NULL;
    size_t n, l;
    int i;
    if (!name) return;
    for (n = 0; n < 12 && name[n] > ' ' && name[n] < 0x7F; n++) { }
    if (n < 5 || name[n]) { t->named = false; return; }
    for (i = 0; i < t->ntrk; i++) {
        const char *path = t->trk[i].path;
        l = strlen(path);
        if (l >= n && (l == n || path[l - n - 1] == '/') && nr_strcasecmp(path + l - n, (const char *)name) == 0) { t->seen = i; t->named = true; return; }
    }
    t->named = false;
}

void nr_trackfiles_set(nr_trackfiles *t, int idx)
{
    if (t && idx >= 0 && idx < t->ntrk) t->seen = idx;
}

void nr_trackmesh_free(nr_trackmesh *m)
{
    free(m->v); free(m->tri); free(m->mat);
    memset(m, 0, sizeof(*m));
}

/* Material of each texture region of the track (TTEX), from the mean colour
 * of its texels on its page (Cpag of the same file). NULL when the track
 * has no TTEX; regions whose page cannot be read stay unknown. */
static u8 *region_materials(const u8 *file, u32 size, const u8 *ctrk, u32 clen, u32 *count, u32 *known)
{
    nr_track_tex *t;
    u8 *mat;
    int n = nr_ctrk_textures(ctrk, clen, NULL, 0), p, k;
    *count = *known = 0;
    if (n <= 0) return NULL;
    t = (nr_track_tex *)malloc(sizeof(*t) * (size_t)n);
    mat = (u8 *)calloc((size_t)n, 1);
    if (!t || !mat) { free(t); free(mat); return NULL; }
    nr_ctrk_textures(ctrk, clen, t, n);
    for (p = 0; p < 32; p++) {
        u32 rs = 0;
        u8 *res = NULL;
        nr_image img;
        bool used = false;
        for (k = 0; k < n && !used; k++) used = (t[k].page & 0xFF) == (u32)p;
        if (!used) continue;
        res = nr_ctrl_extract(file, size, "Cpag", p, &rs);
        if (!res) continue;
        if (nr_cpag_decode(res, rs, &img, NULL, NULL, NULL, 0)) {
            for (k = 0; k < n; k++) {
                u8 rgb[3];
                if ((t[k].page & 0xFF) != (u32)p || !nr_track_tex_color(&img, &t[k], rgb)) continue;
                mat[k] = nr_spatial_material(rgb[0], rgb[1], rgb[2]);
                (*known)++;
            }
            nr_image_free(&img);
        }
        free(res);
    }
    free(t);
    *count = (u32)n;
    return mat;
}

bool nr_trackfiles_mesh(nr_trackfiles *t, int idx, const char *who, nr_trackmesh *j)
{
    u8 *buf = NULL, *res, *regmat;
    u32 sz = 0, rs = 0, i, nreg = 0, known = 0, per[NR_MAT_COUNT] = { 0 };
    nr_track_mesh m;
    bool ok;
    memset(j, 0, sizeof(*j));
    if (!t || idx < 0 || idx >= t->ntrk) return false;
    t->host_read = true;
    ok = nr_iso_read_file(t->disc, t->trk[idx].path, &buf, &sz);
    t->host_read = false;
    if (!ok) return false;
    res = nr_ctrl_extract(buf, sz, "Ctrk", 0, &rs);
    if (!res) { free(buf); return false; }
    if (!nr_ctrk_mesh(res, rs, &m)) { free(res); free(buf); NR_WARN(who, "%s: no track mesh", t->trk[idx].path); return false; }
    regmat = region_materials(buf, sz, res, rs, &nreg, &known);
    free(res);
    free(buf);
    j->v = (float (*)[3])malloc(sizeof(*j->v) * (m.nv ? m.nv : 1));
    j->tri = (u32 (*)[3])malloc(sizeof(*j->tri) * (m.ntri ? m.ntri : 1));
    j->mat = (u8 *)calloc(m.ntri ? m.ntri : 1, 1);
    if (j->mat) {
        for (i = 0; i < m.ntri; i++) {
            u32 r = m.tex[i] & NR_TRACK_TEX_INDEX;
            u8 mt = regmat && r < nreg ? regmat[r] : NR_MAT_UNKNOWN;
            if (mt == NR_MAT_SOIL) {
                /* earth-coloured faces steeper than 45 degrees are rock
                 * (canyon walls), not loose soil */
                const s32 *p0 = m.v[m.tri[i][0]], *p1 = m.v[m.tri[i][1]], *p2 = m.v[m.tri[i][2]];
                double e1[3], e2[3], n[3], len;
                int k;
                for (k = 0; k < 3; k++) { e1[k] = (double)p1[k] - p0[k]; e2[k] = (double)p2[k] - p0[k]; }
                n[0] = e1[1] * e2[2] - e1[2] * e2[1];
                n[1] = e1[2] * e2[0] - e1[0] * e2[2];
                n[2] = e1[0] * e2[1] - e1[1] * e2[0];
                len = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                if (len > 0 && fabs(n[1]) / len < 0.7071) mt = NR_MAT_HARD;
            }
            j->mat[i] = mt;
            per[mt]++;
        }
    }
    free(regmat);
    ok = j->v && j->tri && j->mat && m.ntri;
    if (ok) {
        for (i = 0; i < m.nv; i++) {
            j->v[i][0] = (float)m.v[i][0] / NR_GS_UNITS_PER_M;
            j->v[i][1] = (float)m.v[i][1] / NR_GS_UNITS_PER_M;
            j->v[i][2] = (float)m.v[i][2] / NR_GS_UNITS_PER_M;
        }
        memcpy(j->tri, m.tri, sizeof(*j->tri) * m.ntri);
        j->nv = m.nv;
        j->ntri = m.ntri;
        NR_INFO(who, "ray tracing on %s: %u triangles (hard %u, soil %u, vegetation %u, water %u, unknown %u; %u of %u texture regions read)",
                t->trk[idx].path, m.ntri, per[NR_MAT_HARD], per[NR_MAT_SOIL], per[NR_MAT_VEGETATION], per[NR_MAT_WATER],
                per[NR_MAT_UNKNOWN], known, nreg);
    } else nr_trackmesh_free(j);
    nr_track_mesh_free(&m);
    return ok;
}
