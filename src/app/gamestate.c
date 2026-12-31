/* Game state read from RAM (see gamestate.h and docs/RAM_MAP.md). */
#include "gamestate.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static bool rd32(psx *p, u32 a, u32 *v)
{
    u8 *r = psx_ram_ptr(p, a), *e = psx_ram_ptr(p, a + 3);
    if (!r || !e) return false;
    *v = nr_rd32(r);
    return true;
}

u32 nr_gamestate_racer(psx *p, u32 car)
{
    u32 n = 0, rec, of, i;
    if (!car || !rd32(p, NR_GS_RACER_COUNT, &n) || n > NR_GS_RACERS_MAX) return 0;
    for (i = 0; i < n; i++) {
        if (!rd32(p, NR_GS_RACER_LIST + i * 4u, &rec)) return 0;
        if ((rec & 0xFFE00000u) != 0x80000000u || (rec & 3) || !psx_ram_ptr(p, rec + NR_GS_RACER_LAPS + 3)) continue;
        if (rd32(p, rec + NR_GS_RACER_CAR, &of) && of == car) return rec;
    }
    return 0;
}

bool nr_gamestate_read(psx *p, int player, nr_gamestate *s)
{
    u32 car = 0, rec;
    u8 *r;
    memset(s, 0, sizeof(*s));
    if (player < 0 || player > 1 || !rd32(p, NR_GS_PLAYER_CARS + (u32)player * 0x40u, &car)) return false;
    /* a valid pointer into main RAM, aligned, with a car the race updates */
    if ((car & 0xFFE00000u) != 0x80000000u || (car & 3) || !psx_ram_ptr(p, car + 0x100)) return false;
    r = psx_ram_ptr(p, car);
    s->control = r[NR_GS_CAR_CONTROL];
    if (s->control != 0x01 && s->control != 0x11) return false;
    s->car = car;
    s->speed_mph = nr_rd16(r + NR_GS_CAR_SPEED);
    rec = nr_gamestate_racer(p, car);
    if (rec) {
        r = psx_ram_ptr(p, rec);
        s->lap = r[NR_GS_RACER_LAPS];
        if (r[NR_GS_RACER_PLACE] < NR_GS_RACERS_MAX) s->position = (u8)(r[NR_GS_RACER_PLACE] + 1);
    }
    s->in_race = true;
    return true;
}

void nr_gamestate_format(const nr_gamestate *s, int player, char *out, size_t n)
{
    if (!s->in_race) snprintf(out, n, "P%d -", player + 1);
    else if (s->position) snprintf(out, n, "P%d %3u mph  lap %u  pos %u", player + 1, s->speed_mph, s->lap + 1u, s->position);
    else snprintf(out, n, "P%d %3u mph  lap %u", player + 1, s->speed_mph, s->lap + 1u);
}

enum { CHEAT_P1_LAP, CHEAT_P2_LAP };

int nr_gamestate_cheat(const char *name, int value, u16 *v)
{
    /* lap counters of player 1 and 2: the value is the lap shown (1..) */
    if (nr_strcasecmp(name, "p1_lap") == 0 || nr_strcasecmp(name, "p2_lap") == 0) {
        if (value < 1 || value > 99) return -1;
        *v = (u16)(value - 1);
        return name[1] == '2' ? CHEAT_P2_LAP : CHEAT_P1_LAP;
    }
    return -1;
}

void nr_gamestate_apply(psx *p, int cheat, u16 v)
{
    nr_gamestate s;
    u32 rec;
    if (cheat != CHEAT_P1_LAP && cheat != CHEAT_P2_LAP) return;
    if (!nr_gamestate_read(p, cheat == CHEAT_P2_LAP, &s) || !(rec = nr_gamestate_racer(p, s.car))) return;
    psx_ram_w32(p, rec + NR_GS_RACER_LAPS, v);
}

static bool rds32(psx *p, u32 a, s32 *v)
{
    u32 u;
    if (!rd32(p, a, &u)) return false;
    *v = (s32)u;
    return true;
}

/* rows of a 16.16 3x3 matrix are unit vectors (an orientation, not garbage) */
static bool matrix_ok(psx *p, u32 a, float m[9])
{
    int i, k;
    for (i = 0; i < 9; i++) {
        s32 v;
        if (!rds32(p, a + (u32)i * 4, &v)) return false;
        m[i] = (float)v / 65536.0f;
    }
    for (k = 0; k < 3; k++) {
        float n = m[k * 3] * m[k * 3] + m[k * 3 + 1] * m[k * 3 + 1] + m[k * 3 + 2] * m[k * 3 + 2];
        if (n < 0.9f || n > 1.1f) return false;
    }
    return true;
}

u32 nr_gamestate_object(psx *p, int i)
{
    u8 *c = psx_ram_ptr(p, NR_GS_OBJ_COUNT), *e = psx_ram_ptr(p, NR_GS_OBJ_LIST + 4u * (u32)i);
    u32 n, a;
    if (i < 0 || i >= NR_GS_OBJ_MAX || !c || !e) return 0;
    n = nr_rd32(c);
    if (n > NR_GS_OBJ_MAX || (u32)i >= n) return 0;
    a = nr_rd32(e);
    return !(a & 3u) && a >= 0x80000000u && a <= 0x80200000u - NR_GS_OBJ_STRIDE ? a : 0;
}

int nr_gamestate_cars(psx *p, nr_gs_car *out, int max)
{
    int i, n = 0;
    nr_gamestate g;
    if (!nr_gamestate_read(p, 0, &g)) return 0;
    for (i = 0; i < NR_GS_OBJ_MAX && n < max; i++) {
        u32 a = nr_gamestate_object(p, i);
        u8 *r = a ? psx_ram_ptr(p, a) : NULL;
        float m[9];
        int k;
        if (!r) break;
        if ((r[0x22] != 0x01 && r[0x22] != 0x11) || !matrix_ok(p, a + NR_GS_OBJ_MATRIX, m)) continue;
        out[n].addr = a;
        out[n].id = nr_rd32(r + NR_GS_OBJ_ID);
        out[n].control = r[0x22];
        out[n].racer = r[NR_GS_CAR_RACER];
        out[n].speed_mph = nr_rd16(r + NR_GS_CAR_SPEED);
        for (k = 0; k < 3; k++) out[n].pos[k] = (s32)nr_rd32(r + NR_GS_OBJ_POS + 4 * k);
        n++;
    }
    return n;
}

static void normalize3(float v[3])
{
    float n = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (n > 1e-6f) { v[0] /= n; v[1] /= n; v[2] /= n; }
}

/* view record i (0, 1): its place and orientation (columns right, up, forward) */
static bool view_record(psx *p, int i, s32 pos[3], float m[9])
{
    u32 v;
    int k;
    if (!rd32(p, i ? NR_GS_VIEW_PTR1 : NR_GS_VIEW_PTR0, &v) || (v & 0xFFE00003u) != 0x80000000u) return false;
    for (k = 0; k < 3; k++) if (!rds32(p, v + NR_GS_VIEW_POS + 4u * (u32)k, &pos[k])) return false;
    return matrix_ok(p, v + NR_GS_VIEW_MATRIX, m);
}

static void take_axes(nr_gs_camera *c, const float m[9])
{
    int k;
    for (k = 0; k < 3; k++) { c->right[k] = m[k * 3]; c->up[k] = m[k * 3 + 1]; c->fwd[k] = m[k * 3 + 2]; }
    c->from_view = true;
}

bool nr_gamestate_drawn_view(psx *p, const s16 m[3][3], nr_gs_camera *c)
{
    int i, k;
    memset(c, 0, sizeof(*c));
    for (i = 0; i < 2; i++) {
        float r[9], d = 0.0f;
        if (!view_record(p, i, c->pos, r)) continue;
        for (k = 0; k < 3; k++) {
            float a = fabsf((float)m[0][k] / 4096.0f - r[k * 3]), b = fabsf((float)m[1][k] / 4096.0f + r[k * 3 + 1]), e = fabsf((float)m[2][k] / 4096.0f - r[k * 3 + 2]);
            d = fmaxf(d, fmaxf(a, fmaxf(b, e)));
        }
        if (d > 0.012f) continue;
        take_axes(c, r);
        return true;
    }
    return false;
}

bool nr_gamestate_camera(psx *p, int player, nr_gs_camera *c)
{
    nr_gamestate g;
    int i, k;
    memset(c, 0, sizeof(*c));
    if (!nr_gamestate_read(p, player, &g)) return false;
    for (k = 0; k < 3; k++) if (!rds32(p, NR_GS_CAM_POS + (u32)player * 0x40u + 4u * (u32)k, &c->pos[k])) return false;
    /* the view record nearest to this camera: usually at the same position;
     * after a crash the record can lead the player's camera by a fraction of
     * a metre, while the other player's view is far away */
    {
        double best = 4000.0 * 4000.0;
        float bm[9] = { 0 };
        for (i = 0; i < 2; i++) {
            s32 q[3];
            float m[9];
            double d2 = 0;
            if (!view_record(p, i, q, m)) continue;
            for (k = 0; k < 3; k++) d2 += ((double)q[k] - c->pos[k]) * ((double)q[k] - c->pos[k]);
            if (d2 < best) { best = d2; memcpy(bm, m, sizeof(bm)); c->from_view = true; }
        }
        if (c->from_view) { take_axes(c, bm); return true; }
    }
    /* no view record: look at the player's car, level horizon */
    {
        u8 *r = psx_ram_ptr(p, g.car + NR_GS_OBJ_POS);
        float up0[3] = { 0, 1, 0 };
        if (!r) return false;
        for (k = 0; k < 3; k++) c->fwd[k] = (float)((s32)nr_rd32(r + 4 * k) - c->pos[k]);
        normalize3(c->fwd);
        /* right = up x fwd (y up, x right, z forward: left-handed like the game) */
        c->right[0] = up0[1] * c->fwd[2] - up0[2] * c->fwd[1];
        c->right[1] = up0[2] * c->fwd[0] - up0[0] * c->fwd[2];
        c->right[2] = up0[0] * c->fwd[1] - up0[1] * c->fwd[0];
        normalize3(c->right);
        c->up[0] = c->fwd[1] * c->right[2] - c->fwd[2] * c->right[1];
        c->up[1] = c->fwd[2] * c->right[0] - c->fwd[0] * c->right[2];
        c->up[2] = c->fwd[0] * c->right[1] - c->fwd[1] * c->right[0];
    }
    return true;
}

bool nr_gamestate_voices(psx *p, const nr_gs_camera *cam, int ncam, nr_gs_voice out[24])
{
    nr_gs_car cars[NR_GS_CARS_MAX];
    nr_gamestate g2;
    bool two;
    int n, v, i;
    memset(out, 0, sizeof(nr_gs_voice) * 24);
    for (v = 0; v < 24; v++) out[v].owner = 0xFFFFFFFFu;
    n = nr_gamestate_cars(p, cars, NR_GS_CARS_MAX);
    if (n <= 0) return false;
    two = nr_gamestate_read(p, 1, &g2);
    for (v = 0; v < 24; v++) {
        u32 rec = NR_GS_VOICES + (u32)v * NR_GS_VOICE_STRIDE, idx, em, owner;
        const u8 *pan = psx_ram_ptr(p, rec + NR_GS_VOICE_PAN);
        s32 x, z;
        if (!rd32(p, rec + NR_GS_VOICE_INDEX, &idx) || idx != (u32)v) continue;
        if (!rd32(p, rec + NR_GS_VOICE_EMIT, &em) || (em & 0xFFE00003u) != 0x80000000u) continue;
        if (!rd32(p, em + NR_GS_EMIT_OWNER, &owner) || !rds32(p, em + NR_GS_EMIT_X, &x) || !rds32(p, em + NR_GS_EMIT_Z, &z)) continue;
        out[v].placed = true;
        out[v].player = two && pan && *pan >= 0x40 ? 1 : 0;
        out[v].owner = owner;
        out[v].pos[0] = x;
        out[v].pos[1] = out[v].player < ncam ? cam[out[v].player].pos[1] : ncam > 0 ? cam[0].pos[1] : 0;
        out[v].pos[2] = z;
        for (i = 0; i < n; i++) {
            if (cars[i].id != owner) continue;
            memcpy(out[v].pos, cars[i].pos, sizeof(out[v].pos));
            break;
        }
    }
    return true;
}
