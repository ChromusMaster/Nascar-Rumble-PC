/* Geometry Transformation Engine (COP2).
 * Reference: psx-spx "Geometry Transformation Engine (GTE)". Implements the
 * 44-bit MAC overflow checks, IR/colour/SZ/SXY saturation, FLAG register and
 * the hardware's UNR division (needed for bit-exact vertex positions). */
#include "psx.h"
#include "../native/geometry.h"
#include "../native/lighting.h"
#include "../render/pgxp.h"

#include <string.h>

/* data register indices */
enum {
    VXY0 = 0, VZ0, VXY1, VZ1, VXY2, VZ2, RGBC, OTZ, IR0, IR1, IR2, IR3,
    SXY0, SXY1, SXY2, SXYP, SZ0, SZ1, SZ2, SZ3, RGB0, RGB1, RGB2, RES1,
    MAC0, MAC1, MAC2, MAC3, IRGB, ORGB, LZCS, LZCR
};
/* control register indices */
enum {
    RT11RT12 = 0, RT13RT21, RT22RT23, RT31RT32, RT33, TRX, TRY, TRZ,
    L11L12, L13L21, L22L23, L31L32, L33, RBK, GBK, BBK,
    LR1LR2, LR3LG1, LG2LG3, LB1LB2, LB3, RFC, GFC, BFC,
    OFX, OFY, H, DQA, DQB, ZSF3, ZSF4, FLAG
};

#define F_MAC1_POS (1u << 30)
#define F_MAC2_POS (1u << 29)
#define F_MAC3_POS (1u << 28)
#define F_MAC1_NEG (1u << 27)
#define F_MAC2_NEG (1u << 26)
#define F_MAC3_NEG (1u << 25)
#define F_IR1 (1u << 24)
#define F_IR2 (1u << 23)
#define F_IR3 (1u << 22)
#define F_COLR (1u << 21)
#define F_COLG (1u << 20)
#define F_COLB (1u << 19)
#define F_SZ (1u << 18)
#define F_DIV (1u << 17)
#define F_MAC0_POS (1u << 16)
#define F_MAC0_NEG (1u << 15)
#define F_SX (1u << 14)
#define F_SY (1u << 13)
#define F_IR0 (1u << 12)

/* Working context for one command */
typedef struct {
    psx_gte *g;
    u32 flag;
    int sf;      /* shift amount 0 or 12 */
    bool lm;
} ctx;

void (*gte_probe)(const psx_gte *g, const s16 m[3][3], const s16 v[3], const s32 tr[3]);

static inline s16 lo16(u32 v) { return (s16)(v & 0xFFFF); }
static inline s16 hi16(u32 v) { return (s16)(v >> 16); }

/* ---------------------------------------------------------------- helpers */

static inline s64 mac_check(ctx *c, int i, s64 v)
{
    if (v > 0x7FFFFFFFFFFLL) c->flag |= (i == 1) ? F_MAC1_POS : (i == 2) ? F_MAC2_POS : F_MAC3_POS;
    else if (v < -0x80000000000LL) c->flag |= (i == 1) ? F_MAC1_NEG : (i == 2) ? F_MAC2_NEG : F_MAC3_NEG;
    /* sign-extend to 44 bits */
    return (s64)((u64)v << 20) >> 20;
}

static inline void set_mac(ctx *c, int i, s64 v, int shift)
{
    mac_check(c, i, v);
    c->g->data.mac[i] = (u32)(s32)(v >> shift);
}

static inline void set_ir(ctx *c, int i, s32 v, bool lm)
{
    s32 lo = lm ? 0 : -0x8000;
    if (v < lo) { v = lo; c->flag |= (i == 1) ? F_IR1 : (i == 2) ? F_IR2 : F_IR3; }
    else if (v > 0x7FFF) { v = 0x7FFF; c->flag |= (i == 1) ? F_IR1 : (i == 2) ? F_IR2 : F_IR3; }
    c->g->data.ir[i] = (u32)v;
}

static inline void set_mac_ir(ctx *c, int i, s64 v, bool lm)
{
    set_mac(c, i, v, c->sf);
    set_ir(c, i, (s32)c->g->data.mac[i], lm);
}

static inline void set_mac0(ctx *c, s64 v)
{
    if (v > 0x7FFFFFFFLL) c->flag |= F_MAC0_POS;
    else if (v < -0x80000000LL) c->flag |= F_MAC0_NEG;
    c->g->data.mac[0] = (u32)(s32)v;
}

static inline void check_mac0(ctx *c, s64 v)
{
    if (v > 0x7FFFFFFFLL) c->flag |= F_MAC0_POS;
    else if (v < -0x80000000LL) c->flag |= F_MAC0_NEG;
}

static inline u8 sat_col(ctx *c, s32 v, u32 f)
{
    if (v < 0) { c->flag |= f; return 0; }
    if (v > 255) { c->flag |= f; return 255; }
    return (u8)v;
}

static void push_rgb_from_mac(ctx *c)
{
    psx_gte *g = c->g;
    u8 r = sat_col(c, (s32)g->data.mac[1] >> 4, F_COLR);
    u8 gg = sat_col(c, (s32)g->data.mac[2] >> 4, F_COLG);
    u8 b = sat_col(c, (s32)g->data.mac[3] >> 4, F_COLB);
    u8 code = (u8)(g->data.color >> 24);
    g->data.rgb[0] = g->data.rgb[1];
    g->data.rgb[1] = g->data.rgb[2];
    g->data.rgb[2] = (u32)r | ((u32)gg << 8) | ((u32)b << 16) | ((u32)code << 24);
}

static void push_sz(ctx *c, s64 z)
{
    psx_gte *g = c->g;
    if (z < 0) { z = 0; c->flag |= F_SZ; }
    else if (z > 0xFFFF) { z = 0xFFFF; c->flag |= F_SZ; }
    g->data.depth[0] = g->data.depth[1];
    g->data.depth[1] = g->data.depth[2];
    g->data.depth[2] = g->data.depth[3];
    g->data.depth[3] = (u32)z;
}

static void push_sxy(ctx *c, s32 x, s32 y)
{
    psx_gte *g = c->g;
    if (x < -0x400) { x = -0x400; c->flag |= F_SX; }
    else if (x > 0x3FF) { x = 0x3FF; c->flag |= F_SX; }
    if (y < -0x400) { y = -0x400; c->flag |= F_SY; }
    else if (y > 0x3FF) { y = 0x3FF; c->flag |= F_SY; }
    nr_screen_push(&g->data, (u32)(u16)x | ((u32)(u16)y << 16));
}

/* Matrix fetch: m = 0 RT, 1 LLM, 2 LCM, 3 garbage */
static void get_matrix(psx_gte *g, int m, s16 out[3][3])
{
    if (m == 3) {
        s16 r = (s16)((g->data.color & 0xFF) << 4);
        out[0][0] = (s16)-r; out[0][1] = r; out[0][2] = (s16)g->data.ir[0];
        out[1][0] = out[1][1] = out[1][2] = lo16(g->control.rotation.packed[1]);
        out[2][0] = out[2][1] = out[2][2] = lo16(g->control.rotation.packed[2]);
        return;
    }
    nr_matrix_unpack(m == 0 ? &g->control.rotation :
                     m == 1 ? &g->control.light : &g->control.color, out);
}

static void get_vector(psx_gte *g, int v, s16 out[3])
{
    if (v == 3) {
        out[0] = (s16)g->data.ir[1]; out[1] = (s16)g->data.ir[2]; out[2] = (s16)g->data.ir[3];
        return;
    }
    {
        nr_vector16 point = nr_vertex_unpack(g->data.vertex[v]);
        out[0] = point.x; out[1] = point.y; out[2] = point.z;
    }
}

static nr_transform_result transform(ctx *c, s16 m[3][3], const s16 v[3], const s32 t[3])
{
    nr_transform_result r = nr_transform_q12(m, v, t);
    if (r.positive & 1u) c->flag |= F_MAC1_POS;
    if (r.positive & 2u) c->flag |= F_MAC2_POS;
    if (r.positive & 4u) c->flag |= F_MAC3_POS;
    if (r.negative & 1u) c->flag |= F_MAC1_NEG;
    if (r.negative & 2u) c->flag |= F_MAC2_NEG;
    if (r.negative & 4u) c->flag |= F_MAC3_NEG;
    return r;
}

static void mat_vec(ctx *c, s16 m[3][3], const s16 v[3], const s32 t[3], bool lm)
{
    nr_transform_result r = transform(c, m, v, t);
    int i;
    for (i = 0; i < 3; ++i) set_mac_ir(c, i + 1, r.axis[i], lm);
}

static void interpolate_color(ctx *c, const s32 source[3])
{
    psx_gte *g = c->g;
    int i;
    for (i = 0; i < 3; ++i) {
        nr_color_mix mix = nr_mix_channel(source[i], (s32)g->control.far_color[i],
                                          lo16(g->data.ir[0]), (unsigned)c->sf);
        mac_check(c, i + 1, mix.delta);
        if (mix.clipped) c->flag |= i == 0 ? F_IR1 : i == 1 ? F_IR2 : F_IR3;
        set_mac_ir(c, i + 1, mix.value, c->lm);
    }
}

static void modulate_color(ctx *c, bool depth)
{
    psx_gte *g = c->g;
    s32 source[3];
    int i;
    for (i = 0; i < 3; ++i)
        source[i] = nr_light_channel((u8)(g->data.color >> (8 * i)), lo16(g->data.ir[i + 1]));
    if (depth) interpolate_color(c, source);
    else for (i = 0; i < 3; ++i) set_mac_ir(c, i + 1, source[i], c->lm);
}

/* ----------------------------------------------------------- operations */

/* Scene effects: a new matrix, translation or projection is classified once
 * (app/scene_track.c); the vertices that follow inherit the result. */
static void scene_transform(psx_gte *g, const s16 m[3][3], const s32 tr[3])
{
    nr_pgxp *c = g->pgxp;
    u32 sig[9];
    memcpy(sig, g->control.rotation.packed, 20);
    memcpy(sig + 5, g->control.translation, 12);
    sig[8] = g->control.focal;
    if (memcmp(sig, c->sig, sizeof(sig)) == 0) return;
    memcpy(c->sig, sig, sizeof(sig));
    c->tag = NR_SCENE_TAG_NONE;
    c->mul = 1.0f;
    c->world = false;
    if (c->classify) c->classify(c, c->classify_user, m, tr, (const u32 *)&g->control);
}

static void rtps(ctx *c, int vi, bool last)
{
    psx_gte *g = c->g;
    s16 m[3][3], v[3];
    s32 tr[3];
    nr_transform_result camera;
    const s64 *acc = camera.axis;
    u32 hz;
    get_matrix(g, 0, m);
    get_vector(g, vi, v);
    tr[0] = (s32)g->control.translation[0]; tr[1] = (s32)g->control.translation[1]; tr[2] = (s32)g->control.translation[2];
    if (NR_UNLIKELY(g->pgxp != NULL) && g->pgxp->scene) scene_transform(g, m, tr);
    camera = transform(c, m, v, tr);
    set_mac_ir(c, 1, acc[0], c->lm);
    set_mac_ir(c, 2, acc[1], c->lm);
    set_mac(c, 3, acc[2], c->sf);
    {
        s32 z12 = (s32)(acc[2] >> 12);
        s32 ir3 = (s32)g->data.mac[3];
        s32 lo = c->lm ? 0 : -0x8000;
        if (z12 < -0x8000 || z12 > 0x7FFF) c->flag |= F_IR3;
        if (ir3 < lo) ir3 = lo;
        if (ir3 > 0x7FFF) ir3 = 0x7FFF;
        g->data.ir[3] = (u32)ir3;
        push_sz(c, z12);
    }
    {
        nr_point16 xy = {lo16(g->data.ir[1]), lo16(g->data.ir[2])};
        nr_projection p = nr_project_q16(xy, (u16)g->data.depth[3], (u16)g->control.focal,
                                         (s32)g->control.center_x, (s32)g->control.center_y);
        s64 sx = p.x, sy = p.y;
        hz = p.scale;
        if (p.near_limit) c->flag |= F_DIV;
        check_mac0(c, sx);
        check_mac0(c, sy);
        if (NR_UNLIKELY(g->ws_num != 0)) {
            /* widescreen enhancement: narrow the projection around the screen centre */
            s64 ofx = (s64)(s32)g->control.center_x;
            sx = ofx + (sx - ofx) * g->ws_num / g->ws_den;
        }
        push_sxy(c, (s32)(sx >> 16), (s32)(sy >> 16));
        if (NR_UNLIKELY(g->pgxp != NULL)) {
            /* Unrounded projection: the same formula as the hardware with a
             * real division. Like the hardware it uses the clamped IR1/IR2,
             * saturates the projection factor near the camera (SZ3 below
             * H/2) and clamps the result to the screen range, so the precise
             * position stays within a pixel of the integer one. */
            double z = (double)acc[2] / 4096.0, h = (double)(g->control.focal & 0xFFFF);
            double div = c->sf ? 4096.0 : 1.0, fac, w;
            double ix = (double)acc[0] / div, iy = (double)acc[1] / div;
            double lo = c->lm ? 0.0 : -32768.0;
            double fx, fy;
            if (ix < lo) ix = lo;
            if (ix > 32767.0) ix = 32767.0;
            if (iy < lo) iy = lo;
            if (iy > 32767.0) iy = 32767.0;
            fac = z > 0.0 ? h / z : 1e9;
            if (fac > 131071.0 / 65536.0) fac = 131071.0 / 65536.0;
            w = z > h / 2.0 ? z : h / 2.0;
            if (w < 1.0) w = 1.0;
            fx = ((double)(s32)g->control.center_x / 65536.0) + fac * ix;
            fy = ((double)(s32)g->control.center_y / 65536.0) + fac * iy;
            if (g->ws_num) {
                double ofx = (double)(s32)g->control.center_x / 65536.0;
                fx = ofx + (fx - ofx) * (double)g->ws_num / (double)g->ws_den;
            }
            if (fx < -1024.0) fx = -1024.0;
            if (fx > 1023.0) fx = 1023.0;
            if (fy < -1024.0) fy = -1024.0;
            if (fy > 1023.0) fy = 1023.0;
            if (g->pgxp->scene) {
                nr_pgxp *pc = g->pgxp;
                u16 tag = pc->tag;
                if (pc->world && nr_pgxp_fixed(pc, v)) pc->tag = (u16)((tag & 0xFF00u) | NR_SOBJ_WORLD);
                pc->cur[0] = (float)((double)acc[0] / 4096.0) * pc->mul;
                pc->cur[1] = (float)((double)acc[1] / 4096.0) * pc->mul;
                pc->cur[2] = (float)z * pc->mul;
                pc->cur_ok = true;
                nr_pgxp_store(pc, g->data.screen[2], (float)fx, (float)fy, (float)w * pc->mul);
                pc->cur_ok = false;
                pc->tag = tag;
            } else nr_pgxp_store(g->pgxp, g->data.screen[2], (float)fx, (float)fy, (float)w);
        }
    }
    if (NR_UNLIKELY(gte_probe != NULL)) gte_probe(g, m, v, tr);
    if (last) {
        s64 dq = (s64)hz * (s16)g->control.cue_scale + (s64)(s32)g->control.cue_offset;
        s32 ir0;
        set_mac0(c, dq);
        ir0 = (s32)(dq >> 12);
        if (ir0 < 0) { ir0 = 0; c->flag |= F_IR0; }
        else if (ir0 > 0x1000) { ir0 = 0x1000; c->flag |= F_IR0; }
        g->data.ir[0] = (u32)ir0;
    }
}

static void ncs_core(ctx *c, int vi, int mode /*0 NC,1 NCC,2 NCD*/)
{
    psx_gte *g = c->g;
    s16 llm[3][3], lcm[3][3], v[3], ir[3];
    s32 bk[3], zero[3] = { 0, 0, 0 };
    get_matrix(g, 1, llm);
    get_matrix(g, 2, lcm);
    get_vector(g, vi, v);
    mat_vec(c, llm, v, zero, c->lm);
    ir[0] = (s16)g->data.ir[1]; ir[1] = (s16)g->data.ir[2]; ir[2] = (s16)g->data.ir[3];
    bk[0] = (s32)g->control.ambient[0]; bk[1] = (s32)g->control.ambient[1]; bk[2] = (s32)g->control.ambient[2];
    mat_vec(c, lcm, ir, bk, c->lm);
    if (mode != 0) modulate_color(c, mode == 2);
    push_rgb_from_mac(c);
}

static void cc_cdp(ctx *c, bool depth)
{
    psx_gte *g = c->g;
    s16 lcm[3][3], ir[3];
    s32 bk[3];
    get_matrix(g, 2, lcm);
    ir[0] = (s16)g->data.ir[1]; ir[1] = (s16)g->data.ir[2]; ir[2] = (s16)g->data.ir[3];
    bk[0] = (s32)g->control.ambient[0]; bk[1] = (s32)g->control.ambient[1]; bk[2] = (s32)g->control.ambient[2];
    mat_vec(c, lcm, ir, bk, c->lm);
    modulate_color(c, depth);
    push_rgb_from_mac(c);
}

static void dpcs(ctx *c, u32 rgb)
{
    s32 source[3] = {(s32)(u8)rgb * 65536, (s32)(u8)(rgb >> 8) * 65536,
                     (s32)(u8)(rgb >> 16) * 65536};
    interpolate_color(c, source);
    push_rgb_from_mac(c);
}

/* ------------------------------------------------------------- interface */

/* Only the CPU adapter indexes packed words. These checks exclude padding
 * and memcpy avoids indexing across distinct C struct members. */
typedef char data_layout_check[sizeof(nr_geometry_data) == 32 * sizeof(u32) ? 1 : -1];
typedef char control_layout_check[sizeof(nr_geometry_control) == 32 * sizeof(u32) ? 1 : -1];

static inline u32 read_word(const void *bank, int index)
{
    u32 value;
    memcpy(&value, (const unsigned char *)bank + (unsigned)index * sizeof(value), sizeof(value));
    return value;
}

static inline void write_word(void *bank, int index, u32 value)
{
    memcpy((unsigned char *)bank + (unsigned)index * sizeof(value), &value, sizeof(value));
}

void gte_reset(psx_gte *g) { memset(g, 0, sizeof(*g)); }

u32 gte_read_data(psx_gte *g, int r)
{
    switch (r) {
    case VZ0: case VZ1: case VZ2: case IR0: case IR1: case IR2: case IR3:
        return (u32)(s32)(s16)read_word(&g->data, r);
    case OTZ: case SZ0: case SZ1: case SZ2: case SZ3:
        return read_word(&g->data, r) & 0xFFFF;
    case SXYP: return g->data.screen[2];
    case IRGB: case ORGB: {
        s32 r1 = (s16)g->data.ir[1] >> 7, g1 = (s16)g->data.ir[2] >> 7, b1 = (s16)g->data.ir[3] >> 7;
        r1 = r1 < 0 ? 0 : r1 > 0x1F ? 0x1F : r1;
        g1 = g1 < 0 ? 0 : g1 > 0x1F ? 0x1F : g1;
        b1 = b1 < 0 ? 0 : b1 > 0x1F ? 0x1F : b1;
        return (u32)r1 | ((u32)g1 << 5) | ((u32)b1 << 10);
    }
    default:
        return read_word(&g->data, r);
    }
}

void gte_write_data(psx_gte *g, int r, u32 v)
{
    switch (r) {
    case VZ0: case VZ1: case VZ2: case IR0: case IR1: case IR2: case IR3:
        write_word(&g->data, r, (u32)(s32)(s16)v);
        break;
    case OTZ: case SZ0: case SZ1: case SZ2: case SZ3:
        write_word(&g->data, r, v & 0xFFFF);
        break;
    case SXYP:
        nr_screen_push(&g->data, v);
        break;
    case IRGB:
        g->data.ir[1] = (v & 0x1F) << 7;
        g->data.ir[2] = ((v >> 5) & 0x1F) << 7;
        g->data.ir[3] = ((v >> 10) & 0x1F) << 7;
        g->data.color_in = v & 0x7FFF;
        break;
    case ORGB: case LZCR:
        break;
    case LZCS: {
        g->data.sign_input = v;
        g->data.sign_count = nr_sign_count(v);
        break;
    }
    default:
        write_word(&g->data, r, v);
        break;
    }
}

u32 gte_read_ctrl(psx_gte *g, int r)
{
    switch (r) {
    case RT33: case L33: case LB3: case DQA: case ZSF3: case ZSF4: case H:
        return (u32)(s32)(s16)read_word(&g->control, r);
    case FLAG: {
        u32 f = g->control.flags & 0x7FFFF000u;
        if (f & 0x7F87E000u) f |= 0x80000000u;
        return f;
    }
    default:
        return read_word(&g->control, r);
    }
}

void gte_write_ctrl(psx_gte *g, int r, u32 v)
{
    switch (r) {
    case RT33: case L33: case LB3: case DQA: case ZSF3: case ZSF4:
        write_word(&g->control, r, (u32)(s32)(s16)v);
        break;
    case H:
        write_word(&g->control, r, v & 0xFFFF);
        break;
    case FLAG:
        g->control.flags = v & 0x7FFFF000u;
        break;
    default:
        write_word(&g->control, r, v);
        break;
    }
}

static void cross_product(ctx *c)
{
    psx_gte *g = c->g;
    nr_vector16 diagonal = {lo16(g->control.rotation.packed[0]), lo16(g->control.rotation.packed[2]), lo16(g->control.rotation.packed[4])};
    nr_vector16 ir = {lo16(g->data.ir[1]), lo16(g->data.ir[2]), lo16(g->data.ir[3])};
    nr_vector32 product = nr_cross16(diagonal, ir);
    set_mac_ir(c, 1, product.x, c->lm);
    set_mac_ir(c, 2, product.y, c->lm);
    set_mac_ir(c, 3, product.z, c->lm);
}

static void scale_vector(ctx *c, bool accumulate)
{
    psx_gte *g = c->g;
    int i;
    for (i = 1; i <= 3; ++i) {
        /* A signed 32-bit base scaled by at most 4096 always fits 44 bits. */
        s64 base = accumulate ? (s64)(s32)g->data.mac[i] * ((s64)1 << c->sf) : 0;
        s64 value = nr_accumulate16(base, lo16(g->data.ir[i]), lo16(g->data.ir[0]));
        set_mac_ir(c, i, value, c->lm);
    }
    push_rgb_from_mac(c);
}

/* Direct entry points preserve the visible arithmetic and FIFO side effects. */
void gte_cross(psx_gte *g)
{
    ctx c = {g, 0, 0, false};
    cross_product(&c);
    g->control.flags = c.flag;
}

void gte_cross_q12(psx_gte *g)
{
    ctx c = {g, 0, 12, false};
    cross_product(&c);
    g->control.flags = c.flag;
}

void gte_scale_q12(psx_gte *g, bool accumulate)
{
    ctx c = {g, 0, 12, false};
    scale_vector(&c, accumulate);
    g->control.flags = c.flag;
}

void gte_shade_vertex(psx_gte *g)
{
    ctx c = {g, 0, 12, true};
    ncs_core(&c, 0, 1);
    g->control.flags = c.flag;
}

void gte_shade_triple(psx_gte *g)
{
    ctx c = {g, 0, 12, true};
    int i;
    for (i = 0; i < 3; ++i) ncs_core(&c, i, 1);
    g->control.flags = c.flag;
}

static void transform_q12(psx_gte *g, int vector, bool positive, bool translate)
{
    ctx c = {g, 0, 12, positive};
    s16 rotation[3][3], direction[3];
    s32 translation[3];
    int i;
    get_matrix(g, 0, rotation);
    get_vector(g, vector, direction);
    for (i = 0; i < 3; ++i) translation[i] = translate ? (s32)g->control.translation[i] : 0;
    mat_vec(&c, rotation, direction, translation, positive);
    g->control.flags = c.flag;
}

void gte_rotate_positive(psx_gte *g)
{
    transform_q12(g, 3, true, true);
}

void gte_transform_vertex(psx_gte *g)
{
    transform_q12(g, 0, false, true);
}

static void triangle_area(ctx *c)
{
    psx_gte *g = c->g;
    nr_point16 a = {lo16(g->data.screen[0]), hi16(g->data.screen[0])};
    nr_point16 b = {lo16(g->data.screen[1]), hi16(g->data.screen[1])};
    nr_point16 p = {lo16(g->data.screen[2]), hi16(g->data.screen[2])};
    set_mac0(c, nr_orient2d(a, b, p));
}

void gte_triangle_area(psx_gte *g)
{
    ctx c = {g, 0, 0, false};
    triangle_area(&c);
    g->control.flags = c.flag;
}

void gte_rotate_vertex(psx_gte *g)
{
    transform_q12(g, 0, false, false);
}

void gte_project_vertex(psx_gte *g)
{
    ctx c = {g, 0, 12, false};
    rtps(&c, 0, true);
    g->control.flags = c.flag;
}

int gte_command(psx_gte *g, u32 cmd)
{
    ctx c;
    int cycles = 8;
    u32 op = cmd & 0x3F;
    c.g = g;
    c.flag = 0;
    c.sf = (cmd & (1u << 19)) ? 12 : 0;
    c.lm = (cmd >> 10) & 1;

    switch (op) {
    case 0x01: rtps(&c, 0, true); cycles = 15; break;
    case 0x06: { /* NCLIP */
        triangle_area(&c);
        cycles = 8;
        break;
    }
    case 0x0C: { /* OP */
        cross_product(&c);
        cycles = 6;
        break;
    }
    case 0x10: dpcs(&c, g->data.color); cycles = 8; break;
    case 0x11: { /* INTPL */
        s32 source[3];
        int i;
        for (i = 0; i < 3; ++i) source[i] = (s32)lo16(g->data.ir[i + 1]) * 4096;
        interpolate_color(&c, source);
        push_rgb_from_mac(&c);
        cycles = 8;
        break;
    }
    case 0x12: { /* MVMVA */
        int mx = (int)((cmd >> 17) & 3), vx = (int)((cmd >> 15) & 3), cv = (int)((cmd >> 13) & 3);
        s16 m[3][3], v[3];
        s32 t[3] = { 0, 0, 0 };
        get_matrix(g, mx, m);
        get_vector(g, vx, v);
        if (cv == 0) { t[0] = (s32)g->control.translation[0]; t[1] = (s32)g->control.translation[1]; t[2] = (s32)g->control.translation[2]; }
        else if (cv == 1) { t[0] = (s32)g->control.ambient[0]; t[1] = (s32)g->control.ambient[1]; t[2] = (s32)g->control.ambient[2]; }
        else if (cv == 2) { t[0] = (s32)g->control.far_color[0]; t[1] = (s32)g->control.far_color[1]; t[2] = (s32)g->control.far_color[2]; }
        if (cv == 2) {
            int i;
            for (i = 0; i < 3; i++) {
                s64 tmp = mac_check(&c, i + 1, ((s64)t[i] * 4096) + (s64)m[i][0] * v[0]);
                s64 acc;
                /* the FC term only affects flags (hardware bug) */
                {
                    s32 iv = (s32)(tmp >> c.sf);
                    if (iv < -0x8000 || iv > 0x7FFF)
                        c.flag |= (i == 0) ? F_IR1 : (i == 1) ? F_IR2 : F_IR3;
                }
                acc = mac_check(&c, i + 1, (s64)m[i][1] * v[1]);
                acc = mac_check(&c, i + 1, acc + (s64)m[i][2] * v[2]);
                set_mac_ir(&c, i + 1, acc, c.lm);
            }
        } else {
            mat_vec(&c, m, v, t, c.lm);
        }
        cycles = 8;
        break;
    }
    case 0x13: ncs_core(&c, 0, 2); cycles = 19; break;               /* NCDS */
    case 0x14: cc_cdp(&c, true); cycles = 13; break;                 /* CDP */
    case 0x16: ncs_core(&c, 0, 2); ncs_core(&c, 1, 2); ncs_core(&c, 2, 2); cycles = 44; break; /* NCDT */
    case 0x1B: ncs_core(&c, 0, 1); cycles = 17; break;               /* NCCS */
    case 0x1C: cc_cdp(&c, false); cycles = 11; break;                /* CC */
    case 0x1E: ncs_core(&c, 0, 0); cycles = 14; break;               /* NCS */
    case 0x20: ncs_core(&c, 0, 0); ncs_core(&c, 1, 0); ncs_core(&c, 2, 0); cycles = 30; break; /* NCT */
    case 0x28: { /* SQR */
        int i;
        for (i = 1; i <= 3; ++i)
            set_mac_ir(&c, i, nr_square16(lo16(g->data.ir[i])), c.lm);
        cycles = 5;
        break;
    }
    case 0x29: { /* DCPL */
        modulate_color(&c, true);
        push_rgb_from_mac(&c);
        cycles = 8;
        break;
    }
    case 0x2A: /* DPCT */
        dpcs(&c, g->data.rgb[0]);
        dpcs(&c, g->data.rgb[0]);
        dpcs(&c, g->data.rgb[0]);
        cycles = 17;
        break;
    case 0x2D: { /* AVSZ3 */
        s64 v = (s64)(s16)g->control.depth_scale3 * (s64)((g->data.depth[1] & 0xFFFF) + (g->data.depth[2] & 0xFFFF) + (g->data.depth[3] & 0xFFFF));
        s64 o;
        set_mac0(&c, v);
        o = v >> 12;
        if (o < 0) { o = 0; c.flag |= F_SZ; } else if (o > 0xFFFF) { o = 0xFFFF; c.flag |= F_SZ; }
        g->data.order_depth = (u32)o;
        cycles = 5;
        break;
    }
    case 0x2E: { /* AVSZ4 */
        s64 v = (s64)(s16)g->control.depth_scale4 * (s64)((g->data.depth[0] & 0xFFFF) + (g->data.depth[1] & 0xFFFF) + (g->data.depth[2] & 0xFFFF) + (g->data.depth[3] & 0xFFFF));
        s64 o;
        set_mac0(&c, v);
        o = v >> 12;
        if (o < 0) { o = 0; c.flag |= F_SZ; } else if (o > 0xFFFF) { o = 0xFFFF; c.flag |= F_SZ; }
        g->data.order_depth = (u32)o;
        cycles = 6;
        break;
    }
    case 0x30: rtps(&c, 0, false); rtps(&c, 1, false); rtps(&c, 2, true); cycles = 23; break;
    case 0x3D: /* GPF */
    case 0x3E: { /* GPL */
        scale_vector(&c, op == 0x3E);
        cycles = 5;
        break;
    }
    case 0x3F: ncs_core(&c, 0, 1); ncs_core(&c, 1, 1); ncs_core(&c, 2, 1); cycles = 39; break; /* NCCT */
    default:
        nr_unimplemented("gte", "undefined GTE opcode");
        break;
    }
    g->control.flags = c.flag;
    return cycles;
}
