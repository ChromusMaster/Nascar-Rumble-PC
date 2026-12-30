/* Scene tracking (see scene_track.h). */
#include "scene_track.h"
#include "gamestate.h"
#include "gamescene.h"
#include "../audio/spatial.h"
#include "../render/gfx.h"
#include "../render/pgxp.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MAT_CACHE 4096u
/* the routine that projects the middle of each puff of an emitter (smoke, fire,
 * the clouds of the tornado); its transforms are divided by 16 like the world's */
#define PUFF_PC 0x8003C19Cu

struct nr_scene_track {
    psx *p;
    /* light of the last car drawn, to find the sun */
    float car_rot[9];              /* object to view of the last car transform */
    bool car_last;
    float cand[3];
    int cand_n;
    float sun[3];
    bool matched;                  /* a view exists for the current frame */
    struct { u64 key; u8 mat, rgb[3]; } cache[MAT_CACHE];
};

nr_scene_track *nr_scene_track_new(psx *p)
{
    nr_scene_track *t = (nr_scene_track *)calloc(1, sizeof(*t));
    if (t) t->p = p;
    return t;
}

void nr_scene_track_free(nr_scene_track *t) { free(t); }

static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static s32 rds(psx *p, u32 a)
{
    u8 *r = psx_ram_ptr(p, a);
    return r ? (s32)nr_rd32(r) : 0;
}

/* race objects with an orientation: the cars first, then whatever else fits */
static int read_objects(psx *p, nr_scene_obj *o)
{
    int i, k, n = 0, pass;
    for (pass = 0; pass < 2; pass++)
        for (i = 0; i < NR_GS_OBJ_MAX && n < NR_SCENE_OBJS; i++) {
            u32 a = nr_gamestate_object(p, i);
            u8 *r = a ? psx_ram_ptr(p, a) : NULL;
            bool ok = true, car;
            if (!r) break;
            car = r[NR_GS_CAR_CONTROL] == 0x01 || r[NR_GS_CAR_CONTROL] == 0x11;
            if (car != (pass == 0)) continue;
            for (k = 0; k < 9; k++) o[n].rot[k] = (float)rds(p, a + NR_GS_OBJ_MATRIX + 4u * (u32)k) / 65536.0f;
            for (k = 0; k < 3 && ok; k++) {
                float l = dot3(o[n].rot + 3 * k, o[n].rot + 3 * k);
                ok = l > 0.9f && l < 1.1f;
            }
            if (!ok) continue;
            for (k = 0; k < 3; k++) o[n].pos[k] = (double)rds(p, a + NR_GS_OBJ_POS + 4u * (u32)k) / NR_SCENE_UNITS_PER_M;
            o[n].id = nr_rd32(r + NR_GS_OBJ_ID);
            o[n].at = a;
            o[n].car = car;
            n++;
        }
    return n;
}

/* the camera a rotation belongs to; returns the player, -1 none */
static int find_camera(psx *p, const s16 m[3][3], nr_gs_camera *cam)
{
    nr_gs_camera other;
    double d[2] = { 0, 1e30 };
    int pl, k;
    /* the place of the record, not of the player's camera: that one is a
     * picture behind when a replay changes to another camera */
    if (!nr_gamestate_drawn_view(p, m, cam)) return -1;
    for (pl = 0; pl < 2; pl++) {
        if (!nr_gamestate_camera(p, pl, &other)) { if (pl == 0) return -1; break; }
        for (k = 0, d[pl] = 0; k < 3; k++) d[pl] += ((double)other.pos[k] - cam->pos[k]) * ((double)other.pos[k] - cam->pos[k]);
    }
    return d[1] < d[0] ? 1 : 0;
}

/* the view of the transform the game just loaded; a new one in the ring when
 * the camera or an object moved */
static bool world_view(nr_scene_track *t, nr_pgxp *c, const s16 m[3][3], const u32 *control)
{
    nr_scene_view v, *cur = &c->view[c->view_now];
    nr_gs_camera cam;
    int k, pl = find_camera(t->p, m, &cam);
    if (pl >= 0) {
        nr_gamestate g;
        memset(&v, 0, sizeof(v));
        v.player = pl;
        for (k = 0; k < 3; k++) {
            /* the game places the world around the camera rounded to 16 units */
            v.cam[k] = (double)(cam.pos[k] & ~15) / NR_SCENE_UNITS_PER_M;
            v.eye[k] = (double)cam.pos[k] / NR_SCENE_UNITS_PER_M;
            v.rot[k] = (float)m[0][k] / 4096.0f;
            v.rot[3 + k] = (float)m[1][k] / 4096.0f;
            v.rot[6 + k] = (float)m[2][k] / 4096.0f;
        }
        v.focal[0] = v.focal[1] = (float)(control[26] & 0xFFFF);
        v.centre[0] = (float)((double)(s32)control[24] / 65536.0);
        v.centre[1] = (float)((double)(s32)control[25] / 65536.0);
        if (t->p->gte.ws_num) v.focal[0] *= (float)t->p->gte.ws_num / (float)t->p->gte.ws_den;
        v.nobj = read_objects(t->p, v.obj);
        memcpy(v.sun, t->sun, sizeof(v.sun));
        v.player_obj = -1;
        if (nr_gamestate_read(t->p, pl, &g)) {
            for (k = 0; k < v.nobj; k++) {
                double d = 0;
                int j;
                for (j = 0; j < 3; j++) d += fabs(v.obj[k].pos[j] * NR_SCENE_UNITS_PER_M - (double)rds(t->p, g.car + NR_GS_OBJ_POS + 4u * (u32)j));
                if (d < 1.0) v.player_obj = k;
            }
            v.speed = (float)g.speed_mph * 0.44704f;
        }
        v.serial = cur->serial;
        for (k = 0; k < v.nobj && k < cur->nobj; k++) {      /* filled while the objects are drawn */
            memcpy(v.obj[k].vrot, cur->obj[k].vrot, sizeof(v.obj[k].vrot));
            memcpy(v.obj[k].vpos, cur->obj[k].vpos, sizeof(v.obj[k].vpos));
            v.obj[k].drawn = cur->obj[k].drawn;
        }
        if (cur->serial && memcmp(&v, cur, sizeof(v)) == 0) return true;
        for (k = 0; k < 3; k++) c->cam_q[k] = cam.pos[k] >> 4;
        if (!cur->serial || memcmp(v.cam, cur->cam, sizeof(v.cam)) != 0) c->cam_epoch = c->cam_epoch + 1 ? c->cam_epoch + 1 : 1;
        for (k = 0; k < v.nobj; k++) v.obj[k].drawn = false;
        v.serial = ++c->view_serial ? c->view_serial : ++c->view_serial;
        c->view_now = (c->view_now + 1) & (NR_SCENE_VIEWS - 1);
        c->nmodel[c->view_now] = 0;
        c->view[c->view_now] = v;
        return true;
    }
    return false;
}

/* The game shades the cars with one directional light, loaded in the car's
 * own axes. Turned back to the world it is the same for every car: the sun
 * of the track. Three equal readings in a row are needed. */
static void find_sun(nr_scene_track *t, const nr_scene_view *v, const u32 *control)
{
    float l[3], q[3], w[3], n;
    int k;
    if (!t->car_last || !v->serial) return;
    l[0] = (float)(s16)(control[8] & 0xFFFF) / 4096.0f;
    l[1] = (float)(s16)(control[8] >> 16) / 4096.0f;
    l[2] = (float)(s16)(control[9] & 0xFFFF) / 4096.0f;
    n = sqrtf(dot3(l, l));
    if (n < 0.95f || n > 1.05f) return;
    for (k = 0; k < 3; k++) q[k] = dot3(t->car_rot + 3 * k, l) / n;
    for (k = 0; k < 3; k++) w[k] = v->rot[k] * q[0] + v->rot[3 + k] * q[1] + v->rot[6 + k] * q[2];
    if (t->cand_n > 0 && dot3(w, t->cand) > 0.9995f) {
        if (++t->cand_n >= 3 && w[1] > 0.02f) memcpy(t->sun, w, sizeof(w));
    } else {
        memcpy(t->cand, w, sizeof(w));
        t->cand_n = 1;
    }
}

/* The model the game is placing: its record holds the very numbers of the
 * transform. mul: the size it is drawn at; returns its number in the view. */
static int find_model(nr_scene_track *t, nr_pgxp *c, const s16 m[3][3], const s32 tr[3], float *mul)
{
    const nr_scene_view *v = &c->view[c->view_now];
    int n = nr_game_instances(t->p->ram), i, k, s;
    for (i = 0; i < n; i++) {
        nr_game_instance g;
        nr_scene_model *o;
        if (!nr_game_instance_get(t->p->ram, i, &g)) continue;
        for (s = 0; s <= 4; s++) if (tr[0] == g.pos[0] >> s && tr[1] == -g.pos[1] >> s && tr[2] == g.pos[2] >> s) break;
        if (s > 4) continue;
        /* rows right, down, forward; the record keeps columns, y up */
        for (k = 0; k < 9; k++) {
            s32 e = g.rot[(k % 3) * 3 + k / 3];
            if (m[k / 3][k % 3] != (s16)((k / 3 == 1 ? -e : e) >> 4)) break;
        }
        if (k < 9) continue;
        *mul = (float)(1 << s);
        for (k = 0; k < c->nmodel[c->view_now]; k++) if (c->model[c->view_now][k].at == g.at) return k;
        if (k >= NR_SCENE_MODELS) return -1;
        o = &c->model[c->view_now][c->nmodel[c->view_now]++];
        memset(o, 0, sizeof(*o));
        o->at = g.at; o->model = g.model; o->lod = g.lod; o->flags = g.flags;
        o->ground = g.ground; o->light = g.light; o->shine = g.shine;
        for (s = 0; s < 9; s++) o->rot[s] = (float)m[s / 3][s % 3] / 4096.0f;
        o->pos[0] = (float)g.pos[0]; o->pos[1] = -(float)g.pos[1]; o->pos[2] = (float)g.pos[2];
        o->obj = o->part_of = -1;
        /* the record of a race object's model lies inside the object */
        for (s = 0; s < v->nobj; s++) {
            if (g.at >= v->obj[s].at && g.at < v->obj[s].at + NR_GS_OBJ_STRIDE) o->obj = s;
        }
        return k;
    }
    return -1;
}

static void classify(nr_pgxp *c, void *user, const s16 m[3][3], const s32 tr[3], const u32 *control)
{
    nr_scene_track *t = (nr_scene_track *)user;
    const nr_scene_view *v = &c->view[c->view_now];
    static const float scales[] = { 1.0f, 2.0f, 16.0f };
    float best = 1e30f, mul = 1.0f;
    int i, k, s, obj = -1, model;
    find_sun(t, v, control);
    t->car_last = false;
    if (tr[0] == 0 && tr[1] == 0 && tr[2] == 0) {
        t->matched = world_view(t, c, m, control);
        if (!t->matched) return;
        c->world = true;
        c->mul = 16.0f;
        c->tag = NR_SCENE_TAG(c->view_now, NR_SOBJ_FRESH);    /* NR_SOBJ_WORLD once a vertex is known */
        return;
    }
    if (!t->matched || !v->serial) return;
    if (t->p->cpu.cur_pc == PUFF_PC) { c->mul = 16.0f; c->tag = NR_SCENE_TAG(c->view_now, NR_SOBJ_EFFECT); return; }
    /* before the test for the world below: the funnel of the tornado is a model
     * that is not turned, so it has the world's rotation, but not its scale */
    model = find_model(t, c, m, tr, &mul);
    if (model < 0) {
        /* the world's rotation with an offset: scenery and effects placed
         * like the world */
        float d = 0;
        for (k = 0; k < 9; k++) d += fabsf((float)m[k / 3][k % 3] / 4096.0f - v->rot[k]);
        if (d < 0.01f) { c->mul = 16.0f; c->tag = NR_SCENE_TAG(c->view_now, NR_SOBJ_WORLD); return; }
    }
    if (model >= 0 && c->model[c->view_now][model].obj < 0) {
        c->mul = mul;
        c->tag = (u16)(NR_SCENE_TAG(c->view_now, NR_SOBJ_OTHER) | NR_SCENE_TAG_MODEL(model));
        return;
    }
    /* an object: the race object whose place the translation is, at one of
     * the scales the game uses (whole, distant model, shadow) */
    if (model >= 0) { obj = c->model[c->view_now][model].obj; best = 0.0f; }
    else for (i = 0; i < v->nobj; i++) {
        float rel[3], q[3];
        for (k = 0; k < 3; k++) rel[k] = (float)((v->obj[i].pos[k] - v->cam[k]) * NR_SCENE_UNITS_PER_M);
        for (k = 0; k < 3; k++) q[k] = dot3(v->rot + 3 * k, rel);
        for (s = 0; s < 3; s++) {
            float d = 0, r;
            for (k = 0; k < 3; k++) { float e = (float)tr[k] * scales[s] - q[k]; d += e * e; }
            d = sqrtf(d);
            r = sqrtf(dot3(q, q)) * 0.02f;
            if (d < 1700.0f + r && d < best) { best = d; obj = i; mul = scales[s]; }
        }
    }
    if (obj >= 0) {
        c->mul = mul;
        c->tag = NR_SCENE_TAG(c->view_now, NR_SOBJ_FIRST + obj);
        if (model >= 0) c->tag = (u16)(c->tag | NR_SCENE_TAG_MODEL(model));
        if (v->obj[obj].car && mul < 16.0f && best < 40.0f + 0.01f * (float)abs(tr[2])) {
            nr_scene_obj *o = &c->view[c->view_now].obj[obj];
            t->car_last = true;
            for (k = 0; k < 9; k++) t->car_rot[k] = (float)m[k / 3][k % 3] / 4096.0f;
            memcpy(o->vrot, t->car_rot, sizeof(o->vrot));
            for (k = 0; k < 3; k++) o->vpos[k] = (float)tr[k] * mul / NR_SCENE_UNITS_PER_M;
            o->drawn = true;
        }
        return;
    }
    c->tag = NR_SCENE_TAG(c->view_now, NR_SOBJ_OTHER);
}

void nr_scene_track_attach(nr_scene_track *t, struct nr_pgxp_s *c)
{
    if (!c) return;
    c->scene = t != NULL;
    c->classify = t ? classify : NULL;
    c->classify_user = t;
    c->tag = NR_SCENE_TAG_NONE;
    c->mul = 1.0f;
    c->world = false;
    if (!c->cam_epoch) c->cam_epoch = 1;
    memset(c->sig, 0xFF, sizeof(c->sig));
}

/* mean colour of the opaque texels in the triangle's texture rectangle */
static bool mean_colour(const u16 *vram, const nr_rcmd *r, u8 rgb[3])
{
    int u, v, n = 0, sr = 0, sg = 0, sb = 0;
    int w = r->uv_max_u - r->uv_min_u, h = r->uv_max_v - r->uv_min_v;
    int du = w > 16 ? w / 12 : 1, dv = h > 16 ? h / 12 : 1;
    for (v = r->uv_min_v; v <= r->uv_max_v; v += dv)
        for (u = r->uv_min_u; u <= r->uv_max_u; u += du) {
            u32 y = ((u32)r->tp_y + ((u32)v & 255u)) & 511u, cy = (u32)r->clut_y & 511u, x;
            u16 px;
            if (r->tp_mode == 0) {
                x = vram[y * 1024u + ((r->tp_x + (((u32)u & 255u) >> 2)) & 1023u)] >> ((u & 3) * 4);
                px = vram[cy * 1024u + ((r->clut_x + (x & 15u)) & 1023u)];
            } else if (r->tp_mode == 1) {
                x = vram[y * 1024u + ((r->tp_x + (((u32)u & 255u) >> 1)) & 1023u)] >> ((u & 1) * 8);
                px = vram[cy * 1024u + ((r->clut_x + (x & 255u)) & 1023u)];
            } else px = vram[y * 1024u + ((r->tp_x + ((u32)u & 255u)) & 1023u)];
            if (!px) continue;
            sr += (px & 31) << 3; sg += ((px >> 5) & 31) << 3; sb += ((px >> 10) & 31) << 3;
            n++;
        }
    if (!n) { rgb[0] = rgb[1] = rgb[2] = 0; return false; }
    rgb[0] = (u8)(sr / n); rgb[1] = (u8)(sg / n); rgb[2] = (u8)(sb / n);
    return true;
}

u8 nr_scene_surface(const u16 *vram, const nr_rcmd *r)
{
    u8 c[3];
    if (!mean_colour(vram, r, c)) return NR_SMAT_UNKNOWN;
    switch (nr_spatial_material(c[0], c[1], c[2])) {
    case NR_MAT_HARD: return NR_SMAT_HARD;
    case NR_MAT_SOIL: return NR_SMAT_SOIL;
    case NR_MAT_VEGETATION: return NR_SMAT_VEGETATION;
    case NR_MAT_WATER: return NR_SMAT_WATER;
    default: return NR_SMAT_UNKNOWN;
    }
}

/* adds a triangle of the backdrop to the colours of the sky; tex: mean of its
 * picture, NULL = none. sum: plain or pictures, overhead or horizon */
static void backdrop(const nr_rlist *l, u32 i, const u8 *tex, double sum[2][2][4])
{
    const nr_rcmd *r = &l->cmd[i];
    const nr_scene_view *v = &l->view[l->sc[i].view];
    int k, j;
    if (l->sc[i].view >= l->nview) return;
    for (k = 0; k < 3; k++) {
        const nr_rvtx *c = &r->v[(r->flags & RF_GOURAUD) ? k : 0];
        const float *p = l->sc[i].vp[k];
        float n = sqrtf(dot3(p, p)), up;
        const u8 rgb[3] = { c->r, c->g, c->b };
        double *o;
        if (n < 1.0f) continue;
        up = (v->rot[1] * p[0] + v->rot[4] * p[1] + v->rot[7] * p[2]) / n;
        o = up > 0.45f ? sum[tex != NULL][0] : (up > -0.02f && up < 0.30f) ? sum[tex != NULL][1] : NULL;
        if (!o) continue;
        for (j = 0; j < 3; j++) {
            float x = tex ? (float)tex[j] * (float)rgb[j] / 128.0f : (float)rgb[j];
            o[j] += (double)nr_gfx_srgb_to_linear(x > 255.0f ? 1.0f : x / 255.0f);
        }
        o[3] += 1.0;
    }
}

void nr_scene_track_materials(nr_scene_track *t, nr_rlist *l)
{
    const u16 *vram = t->p->gpu.vram;
    double sum[2][2][4];
    int k, j;
    u32 i;
    if (!l->sc) return;
    memset(sum, 0, sizeof(sum));
    for (i = 0; i < l->n; i++)
        if (l->cmd[i].type == R_UPLOAD && (u32)l->cmd[i].w * l->cmd[i].h >= 4096u) { memset(t->cache, 0, sizeof(t->cache)); break; }
    for (i = l->scene_from; i < l->scene_end; i++) {
        const nr_rcmd *r = &l->cmd[i];
        u64 key;
        u32 s;
        bool sky = l->sc[i].obj == NR_SOBJ_SKY;
        if (r->type != R_TRI || l->sc[i].view >= 2 || (l->sc[i].obj != NR_SOBJ_WORLD && !sky)) continue;
        if (!(r->flags & RF_TEXTURED)) { if (sky) backdrop(l, i, NULL, sum); continue; }
        key = (u64)(r->tp_x >> 6) | ((u64)(r->tp_y >> 8) << 4) | ((u64)r->tp_mode << 5) | ((u64)(r->clut_x >> 4) << 7) | ((u64)r->clut_y << 13) |
              ((u64)(r->uv_min_u & 255) << 22) | ((u64)(r->uv_min_v & 255) << 30) | ((u64)(r->uv_max_u & 255) << 38) | ((u64)(r->uv_max_v & 255) << 46) | (1ull << 63);
        s = (u32)((key * 0x9E3779B97F4A7C15ull) >> 52) & (MAT_CACHE - 1);
        if (t->cache[s].key != key) { t->cache[s].key = key; t->cache[s].mat = nr_scene_surface(vram, r); mean_colour(vram, r, t->cache[s].rgb); }
        l->sc[i].mat = t->cache[s].mat;
        if (sky) backdrop(l, i, t->cache[s].rgb, sum);
    }
    /* a plain dome tells more than the pictures in front of it (mountains) */
    for (k = 0; k < 2; k++) {
        const double *q = sum[0][k][3] >= 3.0 ? sum[0][k] : sum[1][k];
        for (j = 0; j < 3 && q[3] >= 3.0; j++) l->sky[k][j] = (float)(q[j] / q[3]);
        l->sky[k][3] = q[3] >= 3.0 ? 1.0f : 0.0f;
    }
}
