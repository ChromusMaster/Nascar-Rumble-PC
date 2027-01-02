/* GPU: command processor, software rasterizer, VRAM transfers and video
 * timing. Reference: psx-spx "Graphics Processing Unit (GPU)".
 *
 * Fidelity notes (see docs/STATUS.md):
 *  - Pixels are produced immediately, but the GPU stays "busy" for an
 *    estimated drawing time (gpu_add_ticks) so that DrawSync/DMA completion
 *    and therefore the game's frame pacing follow the hardware's fill-rate
 *    limits. The per-pixel costs are an estimate (no public measurements).
 *  - Attribute interpolation uses 16.16 fixed point plane equations; results
 *    are close to hardware but not guaranteed bit-exact on every edge.
 *  - The texture cache is not emulated (only visible in demos that rely on
 *    stale cache contents). */
#include "psx.h"
#include "../render/rlist.h"
#include "../render/pgxp.h"
#include "../render/texrep.h"

#include <stdlib.h>
#include <string.h>

#define VRAM(g, x, y) ((g)->vram[(((y) & 511) << 10) | ((x) & 1023)])

static const s8 k_dither[4][4] = {
    { -4, 0, -3, 1 },
    { 2, -2, 3, -1 },
    { -3, 1, -4, 0 },
    { 3, -1, 2, -2 },
};

/* Per-video-line timing (NTSC): 3413 video cycles of the 53.693175 MHz
 * NTSC video clock = ~2152.9 CPU cycles; 263 lines -> 59.817 Hz
 * (566 204 CPU cycles per field). */
#define LINE_CYCLES_NUM (3413ull * PSX_VCLK_TO_CPU_NUM)
#define LINE_CYCLES_DEN PSX_VCLK_TO_CPU_DEN
#define LINES_NTSC 263u
#define LINES_PAL 314u

void gpu_init(psx *p)
{
    p->gpu.vram = (u16 *)calloc(PSX_VRAM_W * PSX_VRAM_H, sizeof(u16));
    p->gpu.timing = true;
}

void gpu_free(psx *p)
{
    free(p->gpu.vram);
    p->gpu.vram = NULL;
}

static void schedule_line(psx *p)
{
    u64 num = LINE_CYCLES_NUM + p->gpu.line_frac;
    u64 cyc = num / LINE_CYCLES_DEN;
    p->gpu.line_frac = num % LINE_CYCLES_DEN;
    psx_schedule_periodic(p, EV_GPU_LINE, cyc);
}

/* Each line event first advances the line, then compares the vblank state
 * with the stored one. After the next line the state can only change where
 * a line reaches the vblank start, the vblank end or wraps to 0. Later line
 * events are at least the shorter line length apart. */
u64 gpu_vblank_change_bound(const psx *p)
{
    const psx_gpu *g = &p->gpu;
    u32 lines = (g->disp_mode & 8) ? LINES_PAL : LINES_NTSC;
    u32 vb_start = g->vrange2 > lines ? lines : g->vrange2, vb_end = g->vrange1;
    u32 next = g->line + 1 >= lines ? 0 : g->line + 1, k = lines, i;
    u32 target[3];
    u64 first = p->ev_time[EV_GPU_LINE];
    if (first == UINT64_MAX) return UINT64_MAX;
    if ((next >= vb_start || next < vb_end) != g->in_vblank) return first;
    target[0] = vb_start;
    target[1] = vb_end;
    target[2] = 0;
    for (i = 0; i < 3; i++) {
        u32 d;
        if (target[i] >= lines) continue;
        d = (target[i] + lines - next) % lines;
        if (d && d < k) k = d;
    }
    return first + (u64)k * (LINE_CYCLES_NUM / LINE_CYCLES_DEN);
}

/* Test hook (docs/TESTS.md): NR_TEST_MASK=1 turns on both mask bit settings
 * (GP0 E6h) for everything drawn, so the GPU renderers can be compared with
 * the software one on a feature this game never uses. */
static bool test_mask(void)
{
    static int on = -1;
    if (on < 0) on = getenv("NR_TEST_MASK") != NULL;
    return on != 0;
}

static void soft_reset(psx *p)
{
    psx_gpu *g = &p->gpu;
    g->stat = 0x14802000u;
    g->texpage = 0;
    g->tex_window = 0;
    g->draw_x1 = g->draw_y1 = 0;
    g->draw_x2 = g->draw_y2 = 0;
    g->off_x = g->off_y = 0;
    g->set_mask = g->check_mask = test_mask();
    g->rect_flip_x = g->rect_flip_y = false;
    g->disp_x = g->disp_y = 0;
    g->hrange1 = 0x200; g->hrange2 = 0x200 + 256 * 10;
    g->vrange1 = 0x10; g->vrange2 = 0x10 + 240;
    g->disp_mode = 0;
    g->disp_enabled = false;
    g->cmd_len = 0; g->cmd_need = 0; g->state = 0;
    g->dma_dir = 0;
}

void gpu_reset(psx *p)
{
    psx_gpu *g = &p->gpu;
    if (g->vram) memset(g->vram, 0, PSX_VRAM_W * PSX_VRAM_H * 2);
    soft_reset(p);
    g->line = 0;
    g->in_vblank = false;
    g->frame_count = 0;
    g->gpuread = 0;
    g->busy_until = 0;
    g->prim_pixels = 0;
    g->line_frac = 0;
    schedule_line(p);
}

/* ---------------------------------------------------------------- status */

static u32 compute_stat(psx *p)
{
    psx_gpu *g = &p->gpu;
    u32 s = 0;
    s |= g->texpage & 0x7FF;
    if (g->set_mask) s |= 1u << 11;
    if (g->check_mask) s |= 1u << 12;
    if (!(g->disp_mode & 0x20) || g->interlace_field) s |= 1u << 13;
    if (g->texpage & 0x800) s |= 1u << 15;
    if (g->disp_mode & 0x40) s |= 1u << 16;
    s |= (g->disp_mode & 3) << 17;
    if (g->disp_mode & 0x04) s |= 1u << 19;
    if (g->disp_mode & 0x08) s |= 1u << 20;
    if (g->disp_mode & 0x10) s |= 1u << 21;
    if (g->disp_mode & 0x20) s |= 1u << 22;
    if (!g->disp_enabled) s |= 1u << 23;
    s |= g->stat & (1u << 24); /* IRQ flag */
    /* Ready bits: commands are accepted immediately, but while the drawing
     * time of previous primitives has not elapsed the GPU reports busy. */
    if (g->state != 1 && !gpu_busy(p)) s |= 1u << 26;   /* ready to receive command */
    if (g->state == 2) s |= 1u << 27;                   /* ready to send VRAM to CPU */
    if (!gpu_busy(p)) s |= 1u << 28;                    /* ready to receive DMA block */
    s |= (g->dma_dir & 3) << 29;
    switch (g->dma_dir) {
    case 1: s |= 1u << 25; break;
    case 2: if (!gpu_busy(p)) s |= 1u << 25; break;
    case 3: if (g->state == 2) s |= 1u << 25; break;
    default: break;
    }
    if (!g->in_vblank) {
        if (g->disp_mode & 0x24) { if (g->interlace_field) s |= 1u << 31; }
        else if (g->line & 1) s |= 1u << 31;
    }
    return s;
}

u32 gpu_read(psx *p, u32 reg)
{
    if (reg == 1) return compute_stat(p);
    return gpu_dma_read(p);
}

/* ------------------------------------------------------------- rasterizer */

typedef struct {
    s32 x, y;
    s32 r, g, b;
    s32 u, v;
    u32 raw;     /* packed coordinate as sent by the game (PGXP lookup key) */
} vtx;

typedef struct {
    bool textured, raw, semi, gouraud, dither;
    u32 clut_x, clut_y;
    u32 tp_x, tp_y, tp_mode;   /* texture page */
    u32 semi_mode;
} prim_state;

static inline u16 tex_fetch(psx_gpu *g, const prim_state *ps, u32 u, u32 v)
{
    u32 mx = (g->tex_window & 0x1F) * 8, my = ((g->tex_window >> 5) & 0x1F) * 8;
    u32 ox = ((g->tex_window >> 10) & 0x1F) * 8, oy = ((g->tex_window >> 15) & 0x1F) * 8;
    u &= 0xFF; v &= 0xFF;
    u = (u & ~mx) | (ox & mx);
    v = (v & ~my) | (oy & my);
    switch (ps->tp_mode) {
    case 0: {
        u16 w = VRAM(g, ps->tp_x + (u >> 2), ps->tp_y + v);
        u32 idx = (w >> ((u & 3) * 4)) & 0xF;
        return VRAM(g, ps->clut_x + idx, ps->clut_y);
    }
    case 1: {
        u16 w = VRAM(g, ps->tp_x + (u >> 1), ps->tp_y + v);
        u32 idx = (w >> ((u & 1) * 8)) & 0xFF;
        return VRAM(g, ps->clut_x + idx, ps->clut_y);
    }
    default:
        return VRAM(g, ps->tp_x + u, ps->tp_y + v);
    }
}

/* Drawing time model, in GPU clock ticks (53.69 MHz). Estimates:
 *   per primitive setup 16; untextured 1 tick/pixel; textured 2 ticks/pixel;
 *   semi-transparency +1 tick/pixel (read-modify-write); quick fill 0.5;
 *   VRAM copy 2 ticks/pixel; CPU->VRAM 1 tick/pixel. */
static void gpu_add_ticks(psx *p, u64 ticks)
{
    psx_gpu *g = &p->gpu;
    u64 start;
    if (!g->timing) return;
    start = g->busy_until > p->cycles ? g->busy_until : p->cycles;
    g->busy_until = start + (ticks * PSX_VCLK_TO_CPU_NUM) / PSX_VCLK_TO_CPU_DEN;
}

static void charge_prim(psx *p, bool textured, bool semi)
{
    u64 px = p->gpu.prim_pixels;
    gpu_add_ticks(p, 16 + px * (textured ? 2 : 1) + (semi ? px : 0));
    p->gpu.prim_pixels = 0;
}

bool gpu_busy(psx *p) { return p->gpu.timing && p->cycles < p->gpu.busy_until; }
u64 gpu_busy_remaining(psx *p) { return gpu_busy(p) ? p->gpu.busy_until - p->cycles : 0; }

static inline void plot(psx_gpu *g, const prim_state *ps, s32 x, s32 y, s32 r, s32 gg, s32 b, s32 u, s32 v, bool dith)
{
    u16 back, out;
    u32 rr, gg5, bb, mask_bit;
    bool semi_px;
    g->prim_pixels++;
    if (g->check_mask && (VRAM(g, x, y) & 0x8000)) return;
    if (ps->textured) {
        u16 t = tex_fetch(g, ps, (u32)u, (u32)v);
        if (t == 0) return;
        semi_px = ps->semi && (t & 0x8000);
        mask_bit = t & 0x8000;
        if (ps->raw) {
            rr = t & 31; gg5 = (t >> 5) & 31; bb = (t >> 10) & 31;
        } else {
            s32 tr = (t & 31) << 3, tg = ((t >> 5) & 31) << 3, tb = ((t >> 10) & 31) << 3;
            s32 cr = (tr * r) >> 7, cg = (tg * gg) >> 7, cb = (tb * b) >> 7;
            if (dith) {
                s32 d = k_dither[y & 3][x & 3];
                cr += d; cg += d; cb += d;
            }
            if (cr < 0) cr = 0;
            if (cg < 0) cg = 0;
            if (cb < 0) cb = 0;
            if (cr > 255) cr = 255;
            if (cg > 255) cg = 255;
            if (cb > 255) cb = 255;
            rr = (u32)cr >> 3; gg5 = (u32)cg >> 3; bb = (u32)cb >> 3;
        }
    } else {
        s32 cr = r, cg = gg, cb = b;
        semi_px = ps->semi;
        mask_bit = 0;
        if (dith) {
            s32 d = k_dither[y & 3][x & 3];
            cr += d; cg += d; cb += d;
            if (cr < 0) cr = 0;
            if (cg < 0) cg = 0;
            if (cb < 0) cb = 0;
            if (cr > 255) cr = 255;
            if (cg > 255) cg = 255;
            if (cb > 255) cb = 255;
        }
        rr = (u32)cr >> 3; gg5 = (u32)cg >> 3; bb = (u32)cb >> 3;
    }
    if (semi_px) {
        s32 br, bg, bbk, fr = (s32)rr, fg = (s32)gg5, fb = (s32)bb;
        back = VRAM(g, x, y);
        br = back & 31; bg = (back >> 5) & 31; bbk = (back >> 10) & 31;
        switch (ps->semi_mode) {
        case 0: fr = (br + fr) >> 1; fg = (bg + fg) >> 1; fb = (bbk + fb) >> 1; break;
        case 1: fr = br + fr; fg = bg + fg; fb = bbk + fb; break;
        case 2: fr = br - fr; fg = bg - fg; fb = bbk - fb; break;
        default: fr = br + (fr >> 2); fg = bg + (fg >> 2); fb = bbk + (fb >> 2); break;
        }
        if (fr < 0) fr = 0;
        if (fg < 0) fg = 0;
        if (fb < 0) fb = 0;
        if (fr > 31) fr = 31;
        if (fg > 31) fg = 31;
        if (fb > 31) fb = 31;
        rr = (u32)fr; gg5 = (u32)fg; bb = (u32)fb;
    }
    out = (u16)(rr | (gg5 << 5) | (bb << 10) | mask_bit);
    if (g->set_mask) out |= 0x8000;
    VRAM(g, x, y) = out;
}

static inline s64 edge(const vtx *a, const vtx *b, s32 px, s32 py)
{
    return (s64)(b->x - a->x) * (py - a->y) - (s64)(b->y - a->y) * (px - a->x);
}

/* Top-left rule for the winding used below (area > 0 in y-down coordinates):
 * pixels exactly on a top or left edge are drawn, on bottom/right edges not.
 * This yields the documented "lower-right coordinates excluded" behaviour. */
static inline s64 tl_bias(const vtx *a, const vtx *b)
{
    return ((a->y == b->y && b->x > a->x) || (b->y < a->y)) ? 0 : -1;
}

static void draw_triangle(psx *p, vtx v0, vtx v1, vtx v2, const prim_state *ps)
{
    psx_gpu *g = &p->gpu;
    s64 area;
    s32 minx, maxx, miny, maxy, x, y;
    s64 dr_dx = 0, dr_dy = 0, dg_dx = 0, dg_dy = 0, db_dx = 0, db_dy = 0, du_dx = 0, du_dy = 0, dv_dx = 0, dv_dy = 0;
    s64 b0, b1, b2, sx0, sx1, sx2;

    /* Hardware rejects primitives that are too large. */
    if (abs(v0.x - v1.x) >= 1024 || abs(v1.x - v2.x) >= 1024 || abs(v2.x - v0.x) >= 1024) return;
    if (abs(v0.y - v1.y) >= 512 || abs(v1.y - v2.y) >= 512 || abs(v2.y - v0.y) >= 512) return;

    area = edge(&v0, &v1, v2.x, v2.y);
    if (area == 0) return;
    if (area < 0) { vtx t = v1; v1 = v2; v2 = t; area = -area; }

    minx = v0.x; if (v1.x < minx) minx = v1.x; if (v2.x < minx) minx = v2.x;
    maxx = v0.x; if (v1.x > maxx) maxx = v1.x; if (v2.x > maxx) maxx = v2.x;
    miny = v0.y; if (v1.y < miny) miny = v1.y; if (v2.y < miny) miny = v2.y;
    maxy = v0.y; if (v1.y > maxy) maxy = v1.y; if (v2.y > maxy) maxy = v2.y;
    if (minx < g->draw_x1) minx = g->draw_x1;
    if (miny < g->draw_y1) miny = g->draw_y1;
    if (maxx > g->draw_x2) maxx = g->draw_x2;
    if (maxy > g->draw_y2) maxy = g->draw_y2;
    if (minx > maxx || miny > maxy) return;

    {
        s64 x10 = v1.x - v0.x, x20 = v2.x - v0.x, y10 = v1.y - v0.y, y20 = v2.y - v0.y;
#define GRAD(a, ddx, ddy) do { \
            s64 a10 = (s64)(v1.a - v0.a), a20 = (s64)(v2.a - v0.a); \
            ddx = ((a10 * y20 - a20 * y10) * 65536) / area; \
            ddy = ((a20 * x10 - a10 * x20) * 65536) / area; } while (0)
        if (ps->gouraud) { GRAD(r, dr_dx, dr_dy); GRAD(g, dg_dx, dg_dy); GRAD(b, db_dx, db_dy); }
        if (ps->textured) { GRAD(u, du_dx, du_dy); GRAD(v, dv_dx, dv_dy); }
#undef GRAD
    }

    b0 = tl_bias(&v1, &v2);
    b1 = tl_bias(&v2, &v0);
    b2 = tl_bias(&v0, &v1);
    sx0 = -(s64)(v2.y - v1.y);
    sx1 = -(s64)(v0.y - v2.y);
    sx2 = -(s64)(v1.y - v0.y);

    for (y = miny; y <= maxy; y++) {
        s64 w0 = edge(&v1, &v2, minx, y) + b0;
        s64 w1 = edge(&v2, &v0, minx, y) + b1;
        s64 w2 = edge(&v0, &v1, minx, y) + b2;
        s64 rr = 0, gg = 0, bb = 0, uu = 0, vv = 0;
        s32 dx0 = minx - v0.x, dy0 = y - v0.y;
        if (ps->gouraud) {
            rr = ((s64)v0.r << 16) + dr_dx * dx0 + dr_dy * dy0 + 0x8000;
            gg = ((s64)v0.g << 16) + dg_dx * dx0 + dg_dy * dy0 + 0x8000;
            bb = ((s64)v0.b << 16) + db_dx * dx0 + db_dy * dy0 + 0x8000;
        }
        if (ps->textured) {
            uu = ((s64)v0.u << 16) + du_dx * dx0 + du_dy * dy0 + 0x8000;
            vv = ((s64)v0.v << 16) + dv_dx * dx0 + dv_dy * dy0 + 0x8000;
        }
        for (x = minx; x <= maxx; x++) {
            if ((w0 | w1 | w2) >= 0) {
                s32 r, gc, b;
                if (ps->gouraud) {
                    r = (s32)(rr >> 16); gc = (s32)(gg >> 16); b = (s32)(bb >> 16);
                    r = r < 0 ? 0 : r > 255 ? 255 : r;
                    gc = gc < 0 ? 0 : gc > 255 ? 255 : gc;
                    b = b < 0 ? 0 : b > 255 ? 255 : b;
                } else { r = v0.r; gc = v0.g; b = v0.b; }
                plot(g, ps, x, y, r, gc, b, ps->textured ? (s32)(uu >> 16) : 0, ps->textured ? (s32)(vv >> 16) : 0, ps->dither);
            }
            w0 += sx0; w1 += sx1; w2 += sx2;
            if (ps->gouraud) { rr += dr_dx; gg += dg_dx; bb += db_dx; }
            if (ps->textured) { uu += du_dx; vv += dv_dx; }
        }
    }
    g->prims++;
}

static void decode_texpage(psx_gpu *g, u32 tp, prim_state *ps)
{
    ps->tp_x = (tp & 0xF) * 64;
    ps->tp_y = ((tp >> 4) & 1) * 256;
    ps->tp_mode = (tp >> 7) & 3;
    if (ps->tp_mode == 3) ps->tp_mode = 2;
    ps->semi_mode = (tp >> 5) & 3;
    (void)g;
}

static inline s32 sext11(u32 v) { return ((s32)(v << 21)) >> 21; }

/* ---------------------------------------------------- render recording */

static nr_rcmd *rec_begin(psx_gpu *g, u8 type, const prim_state *ps, u16 flags)
{
    nr_rcmd *c = nr_rlist_push(g->rec);
    if (!c) return NULL;
    c->type = type;
    c->flags = flags | (g->set_mask ? RF_SET_MASK : 0) | (g->check_mask ? RF_CHECK_MASK : 0);
    c->rep = 0;
    if (ps) {
        c->tp_mode = (u8)ps->tp_mode;
        c->semi_mode = (u8)ps->semi_mode;
        c->tp_x = (u16)ps->tp_x; c->tp_y = (u16)ps->tp_y;
        c->clut_x = (u16)ps->clut_x; c->clut_y = (u16)ps->clut_y;
    }
    c->texwin = g->tex_window;
    c->clip_x1 = (s16)g->draw_x1; c->clip_y1 = (s16)g->draw_y1;
    c->clip_x2 = (s16)g->draw_x2; c->clip_y2 = (s16)g->draw_y2;
    return c;
}

static void rec_vtx(nr_rvtx *o, const vtx *v)
{
    o->x = (s16)v->x; o->y = (s16)v->y;
    o->u = (s16)v->u; o->v = (s16)v->v;
    o->r = (u8)v->r; o->g = (u8)v->g; o->b = (u8)v->b; o->a = 255;
    o->fx = (float)v->x; o->fy = (float)v->y; o->fw = 1.0f;
}

/* Precise candidates of a vertex. The key already matches the packed
 * coordinate the game sent; the precise position may still differ from it
 * by more than a pixel, because the hardware divides by the integer depth
 * with an approximation. Near the camera that error reaches a few pixels;
 * anything farther than NR_PGXP_TOLERANCE is not used. */
#define NR_PGXP_TOLERANCE 8.0f
static unsigned pgxp_candidates(psx_gpu *g, const vtx *v, nr_pgxp_vtx out[NR_PGXP_CAND])
{
    nr_pgxp_vtx c[NR_PGXP_CAND];
    unsigned n, i, k = 0;
    if (!v->raw) return 0;
    n = nr_pgxp_find(g->pgxp, v->raw, c);
    for (i = 0; i < n; i++) {
        float px = c[i].x + (float)g->off_x, py = c[i].y + (float)g->off_y;
        if (px > (float)v->x - NR_PGXP_TOLERANCE && px < (float)v->x + NR_PGXP_TOLERANCE &&
            py > (float)v->y - NR_PGXP_TOLERANCE && py < (float)v->y + NR_PGXP_TOLERANCE) {
            out[k].x = px; out[k].y = py; out[k].w = c[i].w; out[k].at = c[i].at; out[k].old = c[i].old; out[k].shared = 0;
            k++;
        }
    }
    return k;
}

/* A line end keeps the integer depth (lines are not textured). */
static void pgxp_line_end(psx_gpu *g, nr_rvtx *o, const vtx *v)
{
    nr_pgxp_vtx c[NR_PGXP_CAND];
    if (pgxp_candidates(g, v, c)) { o->fx = c[0].x; o->fy = c[0].y; }
}

/* Widescreen. The GTE narrows the 3D picture by 3/4 and the frontend shows
 * it at 16:9. 2D drawing (the HUD, menu text) and billboards whose size the
 * game computes in 4:3 pixels would be stretched: billboards are narrowed
 * around their centre when recorded, the HUD of a 3D frame around the screen
 * centre when the frame is complete, and a frame without 3D (a menu, a
 * movie) or with a model inside a 2D picture that fills the screen (the car
 * and track selection) is shown at 4:3 instead. Presentation only: the console
 * VRAM keeps what the game drew. */
#define NR_WS_NUM 3.0f
#define NR_WS_DEN 4.0f
#define NR_WS_MIN_3D 16u /* projected triangles that make a frame 3D */
#define NR_WS_MENU 0.9f /* share of the screen with opaque 2D that makes 3D a menu... */
#define NR_WS_MENU_KEEP 0.5f /* ...and that keeps it one */
#define NR_WS_PLAIN_3D 3u /* 3D vblanks in a row without that picture that end a menu */
#define NR_WS_RACE_3D 1500u /* projected triangles no menu has (its model: up to about 800): a race, at 16:9 from its first picture */
#define NR_WS_KEEP_3D 60u /* vblanks without 3D after which a half-covering 2D screen is 2D */
#define NR_WS_GX 40 /* coarse grid for the share of the screen the 2D covers */
#define NR_WS_GY 30

/* marks the grid cells whose centre lies inside a 2D triangle */
static void ws_cover(u8 grid[NR_WS_GY][NR_WS_GX], const nr_rcmd *r)
{
    float cw = (float)(r->clip_x2 - r->clip_x1 + 1) / NR_WS_GX, ch = (float)(r->clip_y2 - r->clip_y1 + 1) / NR_WS_GY;
    float ax = r->v[0].x, ay = r->v[0].y, bx = r->v[1].x, by = r->v[1].y, cx = r->v[2].x, cy = r->v[2].y;
    float d = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy);
    int gx, gy;
    if (cw <= 0.0f || ch <= 0.0f || d == 0.0f) return;
    for (gy = 0; gy < NR_WS_GY; gy++) {
        float py = (float)r->clip_y1 + ((float)gy + 0.5f) * ch;
        for (gx = 0; gx < NR_WS_GX; gx++) {
            float px = (float)r->clip_x1 + ((float)gx + 0.5f) * cw;
            float l1 = ((by - cy) * (px - cx) + (cx - bx) * (py - cy)) / d;
            float l2 = ((cy - ay) * (px - cx) + (ax - cx) * (py - cy)) / d;
            if (l1 >= 0.0f && l2 >= 0.0f && l1 + l2 <= 1.0f) grid[gy][gx] = 1;
        }
    }
}

static void ws_narrow(nr_rvtx *v, unsigned n, float centre)
{
    unsigned i;
    for (i = 0; i < n; i++) {
        float f = centre + (v[i].fx - centre) * NR_WS_NUM / NR_WS_DEN;
        v[i].fx = f;
        v[i].x = (s16)(f < 0.0f ? f - 0.5f : f + 0.5f);
    }
}

/* The rear-view mirror: a small drawing area with a camera of its own. Its 3D
 * is narrowed around its middle like everything the GTE projects, which keeps
 * the shapes right but leaves room at the sides, and it would take 4/3 of its
 * place on the screen. The area gets narrower too: it shows what it shows at
 * 4:3, in the size it has there, and its frame fits around it again. */
static void ws_mirror(nr_rlist *l, u32 from)
{
    struct { s16 x1, y1, x2, y2; u32 n; } a[4];
    const int screen = l->display.width > 0 ? l->display.width : 320;
    u32 i;
    int k, na = 0;
    for (i = from; i < l->n; i++) {
        const nr_rcmd *r = &l->cmd[i];
        if (r->type != R_TRI || !(r->flags & RF_PROJECTED_ALL) || r->clip_x2 <= r->clip_x1 || 2 * (r->clip_x2 - r->clip_x1 + 1) >= screen) continue;
        for (k = 0; k < na && (a[k].x1 != r->clip_x1 || a[k].y1 != r->clip_y1 || a[k].x2 != r->clip_x2 || a[k].y2 != r->clip_y2); k++) { }
        if (k == na) {
            if (na == (int)NR_ARRAY_COUNT(a)) continue;
            a[na].x1 = r->clip_x1; a[na].y1 = r->clip_y1; a[na].x2 = r->clip_x2; a[na].y2 = r->clip_y2; a[na++].n = 0;
        }
        a[k].n++;
    }
    for (k = 0; k < na; k++) {
        const float half = (float)(a[k].x2 - a[k].x1 + 1) * 0.5f, mid = (float)a[k].x1 + half;
        const s16 x1 = (s16)(mid - half * NR_WS_NUM / NR_WS_DEN + 0.5f), x2 = (s16)(mid + half * NR_WS_NUM / NR_WS_DEN - 0.5f);
        if (a[k].n < NR_WS_MIN_3D) continue;
        for (i = from; i < l->n; i++) {
            nr_rcmd *r = &l->cmd[i];
            if (r->clip_x1 == a[k].x1 && r->clip_y1 == a[k].y1 && r->clip_x2 == a[k].x2 && r->clip_y2 == a[k].y2) { r->clip_x1 = x1; r->clip_x2 = x2; }
        }
    }
}

/* the drawing area most triangles of a camera have */
static bool scene_area(const nr_rlist *l, u32 from, u32 end3d, u8 view, s16 area[4])
{
    u32 i, lead = 0;
    for (i = from; i < end3d; i++) {
        const nr_rcmd *r = &l->cmd[i];
        s16 a[4];
        if (r->type != R_TRI || !(r->flags & RF_PROJECTED) || l->sc[i].view != view) continue;
        a[0] = r->clip_x1; a[1] = r->clip_y1; a[2] = r->clip_x2; a[3] = r->clip_y2;
        if (!lead) { memcpy(area, a, sizeof(a)); lead = 1; }
        else if (memcmp(area, a, sizeof(a)) == 0) lead++;
        else lead--;
    }
    return lead > 0;
}

/* Scene effects: the cameras of the frame (one, or one per player) and the
 * range of commands that draws the 3D. The cameras the triangles were
 * projected with are used, not the current one: the console draws a frame
 * while the game already works on the next. */
static void scene_sort_frame(nr_pgxp *c, nr_rlist *l, u32 from, u32 end3d, u32 n3d)
{
    u32 use[NR_SCENE_VIEWS], i, seen = 0;
    u8 map[NR_SCENE_VIEWS];
    int k, n = 0, main_view[2] = { 0, 0 };
    l->nview = 0;
    l->scene_from = l->scene_end = 0;
    if (n3d < NR_WS_MIN_3D || !l->sc) return;
    memset(use, 0, sizeof(use));
    for (i = from; i < end3d; i++) {
        const nr_rcmd *r = &l->cmd[i];
        if (r->type == R_TRI && (r->flags & RF_PROJECTED) && l->sc[i].view < NR_SCENE_VIEWS) use[l->sc[i].view]++;
    }
    memset(map, NR_SOBJ_NONE, sizeof(map));
    while (n < 2) {
        int best = -1, m;
        for (k = 0; k < NR_SCENE_VIEWS; k++)
            if (map[k] == NR_SOBJ_NONE && c->view[k].serial && use[k] >= NR_WS_MIN_3D && (best < 0 || use[k] > use[best])) best = k;
        if (best < 0) break;
        /* a second camera only for the other player */
        for (m = 0; m < n && l->view[m].player != c->view[best].player; m++) { }
        map[best] = (u8)m;
        if (m == n) {
            main_view[n] = best;
            l->nmodel[n] = c->nmodel[best];
            memcpy(l->model[n], c->model[best], sizeof(c->model[best]));
            l->view[n++] = c->view[best];
        }
    }
    if (!n) return;
    /* a few triangles that found their vertices in the frame before (the dome
     * of the sky hardly moves): the camera of the same player */
    for (k = 0; k < NR_SCENE_VIEWS; k++) {
        int m;
        if (map[k] != NR_SOBJ_NONE || !c->view[k].serial) continue;
        for (m = 0; m < n && l->view[m].player != c->view[k].player; m++) { }
        if (m < n) map[k] = (u8)m;
    }
    for (i = from; i < end3d; i++) {
        /* their models have the numbers of that camera */
        nr_rscene *s = &l->sc[i];
        const u8 m = l->cmd[i].type == R_TRI && s->view < NR_SCENE_VIEWS ? map[s->view] : (u8)NR_SOBJ_NONE;
        if (m >= n || !s->model || s->view == main_view[m]) continue;
        for (k = 0; k < l->nmodel[m]; k++) if (s->model <= c->nmodel[s->view] && l->model[m][k].at == c->model[s->view][s->model - 1].at) break;
        s->model = k < l->nmodel[m] ? (u8)(k + 1) : NR_SCENE_SOME_MODEL;
    }
    /* the backdrop is drawn before everything else: triangles without a known
     * place up to the first one with it, for each camera (one vertex alone may
     * share its pixel with scenery) */
    for (k = 0; k < n; k++) {
        u32 first = end3d;
        for (i = from; i < end3d; i++)
            if (l->cmd[i].type == R_TRI && l->sc[i].view < NR_SCENE_VIEWS && map[l->sc[i].view] == k && l->sc[i].obj == NR_SOBJ_WORLD && l->sc[i].fixed >= 2) { first = i; break; }
        for (i = from; i < end3d; i++)
            if (l->cmd[i].type == R_TRI && l->sc[i].view < NR_SCENE_VIEWS && map[l->sc[i].view] == k && (l->sc[i].obj == NR_SOBJ_FRESH || l->sc[i].obj == NR_SOBJ_WORLD))
                l->sc[i].obj = i < first && first < end3d ? NR_SOBJ_SKY : NR_SOBJ_WORLD;
    }
    if (n == 2) {
        /* two players have a drawing area each. A second camera in the area
         * of the first is a handful of vertices taken for others that fell
         * on the same pixels (the two cars are at the same place on screen) */
        s16 a[2][4];
        if (!scene_area(l, from, end3d, (u8)main_view[0], a[0]) || !scene_area(l, from, end3d, (u8)main_view[1], a[1]) || memcmp(a[0], a[1], sizeof(a[0])) == 0) {
            for (i = from; i < end3d; i++) {
                nr_rscene *s = &l->sc[i];
                if (l->cmd[i].type != R_TRI || s->view >= NR_SCENE_VIEWS || map[s->view] != 1) continue;
                s->view = (u8)main_view[0];
                if (!s->model) continue;
                /* the same model in the first camera, or one of them */
                for (k = 0; k < l->nmodel[0]; k++) if (s->model <= l->nmodel[1] && l->model[0][k].at == l->model[1][s->model - 1].at) break;
                s->model = k < l->nmodel[0] ? (u8)(k + 1) : NR_SCENE_SOME_MODEL;
            }
            for (k = 0; k < NR_SCENE_VIEWS; k++) if (map[k] == 1) map[k] = NR_SOBJ_NONE;
            n = 1;
        }
    }
    for (i = from; i < end3d; i++) {
        const nr_rcmd *r = &l->cmd[i];
        nr_rscene *s = &l->sc[i];
        if (r->type != R_TRI) continue;
        s->view = (r->flags & RF_PROJECTED) && s->view < NR_SCENE_VIEWS ? map[s->view] : (u8)NR_SOBJ_NONE;
        if (s->view < n && !(seen & (1u << s->view))) {
            /* where this camera draws */
            nr_scene_view *v = &l->view[s->view];
            seen |= 1u << s->view;
            v->centre[0] += (float)s->off_x; v->centre[1] += (float)s->off_y;
            v->clip[0] = r->clip_x1; v->clip[1] = r->clip_y1; v->clip[2] = r->clip_x2; v->clip[3] = r->clip_y2;
        }
    }
    l->nview = n;
    l->scene_from = from;
    l->scene_end = end3d;
}

/* do two triangles of one picture share a corner? */
static bool touches(const nr_rcmd *a, const nr_rcmd *b)
{
    int i, k;
    if (a->type != R_TRI || b->type != R_TRI || ((a->flags ^ b->flags) & (RF_SEMI | RF_TEXTURED)) ||
        a->tp_x != b->tp_x || a->tp_y != b->tp_y || a->clut_x != b->clut_x || a->clut_y != b->clut_y) return false;
    for (i = 0; i < 3; i++) for (k = 0; k < 3; k++) if (a->v[i].x == b->v[k].x && a->v[i].y == b->v[k].y) return true;
    return false;
}

/* Sparks, bolts of lightning: corners the game works out in ways that are not
 * followed, so that one half of a quad is known to be 3D and the other is not.
 * That one was taken for a part of the HUD and moved to the middle of the
 * screen. It goes with what it touches. */
static void join_blended(nr_rlist *l, u32 from, u32 to)
{
    u32 i, j;
    int back;
    for (back = 0; back < 2; back++)
        for (i = from; i < to; i++) {
            const u32 at = back ? to - 1 - (i - from) : i;
            nr_rcmd *r = &l->cmd[at];
            if (r->type != R_TRI || !(r->flags & RF_SEMI) || (r->flags & (RF_PROJECTED | RF_BILLBOARD | RF_SPRITE))) continue;
            for (j = 1; j <= 3; j++) {
                const nr_rcmd *q = back ? (at + j < to ? &l->cmd[at + j] : NULL) : (at >= from + j ? &l->cmd[at - j] : NULL);
                if (q && (q->flags & RF_PROJECTED) && touches(r, q)) { r->flags |= RF_PROJECTED | RF_PRECISE; break; }
            }
        }
}

/* Called when the display state of a frame is recorded. */
static void pgxp_sort_frame(psx_gpu *g, nr_rlist *l)
{
    nr_pgxp *c = g->pgxp;
    u32 i, from = l->sorted <= l->n ? l->sorted : 0, n3d = 0, first3d = l->n, end3d = from;
    float area2d = 0.0f, screen = 0.0f, cover = 0.0f, covered = 0.0f, opaque = 0.0f;
    static u8 grid[NR_WS_GY][NR_WS_GX], solid[NR_WS_GY][NR_WS_GX];
    for (i = from; i < l->n; i++) {
        const nr_rcmd *r = &l->cmd[i];
        if (r->type == R_TRI && (r->flags & RF_PROJECTED_ALL) && !(r->flags & RF_SPRITE)) {
            if (!n3d++) first3d = i;
            end3d = i + 1;
        }
    }
    /* What is drawn after the last projected triangle is 2D over the 3D (the
     * HUD): a vertex there that matched a projected one is a coincidence
     * (thousands of projected pixels per frame), so it is drawn as the game
     * placed it. */
    for (i = end3d; i < l->n; i++) {
        nr_rcmd *r = &l->cmd[i];
        unsigned n = r->type == R_TRI ? 3u : r->type == R_LINE ? 2u : 0u, k;
        bool moved = false;
        if (!n || !(r->flags & (RF_PROJECTED | RF_PRECISE | RF_BILLBOARD))) continue;
        for (k = 0; k < n; k++) {
            if (r->v[k].fx != (float)r->v[k].x || r->v[k].fy != (float)r->v[k].y) moved = true;
            r->v[k].fx = r->v[k].x; r->v[k].fy = r->v[k].y; r->v[k].fw = 0.0f;
        }
        if (moved || (r->flags & (RF_PROJECTED | RF_BILLBOARD))) c->overlay++;
        r->flags &= ~(RF_PROJECTED | RF_PROJECTED_ALL | RF_PRECISE | RF_BILLBOARD);
    }
    l->sorted = l->n;
    if (n3d) join_blended(l, first3d, end3d);
    if (n3d && c->widescreen && !c->ws_pillarbox) ws_mirror(l, from);
    if (c->scene) scene_sort_frame(c, l, from, end3d, n3d);
    if (!c->widescreen && !c->split) return;
    memset(grid, 0, sizeof(grid));
    memset(solid, 0, sizeof(solid));
    for (i = from; i < l->n; i++) {
        const nr_rcmd *r = &l->cmd[i];
        if (r->type != R_TRI) continue;
        /* Opaque 2D: a fade over a race does not count. What is drawn before
         * the first triangle with three projected vertices is 2D even with
         * two of them on projected pixels: the background of a menu, whose
         * corners may meet the model by chance. */
        if (!(r->flags & (RF_SEMI | RF_BILLBOARD)) && (i < first3d || !(r->flags & RF_PROJECTED))) ws_cover(solid, r);
        if (!(r->flags & (RF_PROJECTED | RF_BILLBOARD))) {
            float a = ((float)r->v[1].x - r->v[0].x) * ((float)r->v[2].y - r->v[0].y) -
                      ((float)r->v[1].y - r->v[0].y) * ((float)r->v[2].x - r->v[0].x);
            float x0 = r->v[0].x, x1 = r->v[0].x, y0 = r->v[0].y, y1 = r->v[0].y, cw, ch, f;
            unsigned k;
            area2d += (a < 0.0f ? -a : a) * 0.5f;
            screen = (float)(r->clip_x2 - r->clip_x1 + 1) * (float)(r->clip_y2 - r->clip_y1 + 1);
            /* how much of the drawing area one 2D triangle spans (a backdrop: ~1) */
            for (k = 1; k < 3; k++) {
                if (r->v[k].x < x0) x0 = r->v[k].x;
                if (r->v[k].x > x1) x1 = r->v[k].x;
                if (r->v[k].y < y0) y0 = r->v[k].y;
                if (r->v[k].y > y1) y1 = r->v[k].y;
            }
            cw = (float)(r->clip_x2 - r->clip_x1 + 1);
            ch = (float)(r->clip_y2 - r->clip_y1 + 1);
            f = (x1 - x0 + 1.0f) / cw;
            if ((y1 - y0 + 1.0f) / ch < f) f = (y1 - y0 + 1.0f) / ch;
            if (f > cover) cover = f;
            ws_cover(grid, r);
        }
    }
    {
        int gx, gy, n = 0, u = 0;
        for (gy = 0; gy < NR_WS_GY; gy++) for (gx = 0; gx < NR_WS_GX; gx++) { n += grid[gy][gx]; u += solid[gy][gx]; }
        covered = (float)n / (float)(NR_WS_GX * NR_WS_GY);
        opaque = (float)u / (float)(NR_WS_GX * NR_WS_GY);
    }
    /* The drawing of one vblank is 3D with enough projected triangles,
     * unless opaque 2D fills the screen around them: the car and track
     * selection are menus with a model in them (behind the car, on top of
     * the track). In a race the opaque 2D is the HUD. The drawing of a menu
     * may take two vblanks, the first with the model alone, so one vblank
     * is not enough to leave 4:3. A vblank without 3D is a 2D screen (a
     * menu, a loading picture) when its 2D covers 90 % of the screen, or
     * covers half of it after a second without 3D. A panel drawn over the 3D in a vblank of its own (the race
     * results: the 3D and the panel take turns, one vblank each) covers less
     * and keeps the 3D. Anything else (the HUD drawn on its own, a vblank
     * without drawing at 30 fps) keeps the last choice. */
    {
        bool before = c->ws_pillarbox;
        if (n3d >= NR_WS_MIN_3D) {
            c->ws_opaque = opaque;
            if (opaque >= (c->ws_menu ? NR_WS_MENU_KEEP : NR_WS_MENU)) {
                c->ws_menu = c->ws_pillarbox = true;
                c->ws_plain3d = 0;
            } else if (!c->ws_pillarbox || n3d >= NR_WS_RACE_3D || ++c->ws_plain3d >= NR_WS_PLAIN_3D) {
                c->ws_menu = c->ws_pillarbox = false;
                c->ws_plain3d = 0;
                c->ws_last3d = g->frame_count;
            }
        } else if (covered >= 0.9f) {
            c->ws_pillarbox = true;
        } else if (screen > 0.0f && area2d >= screen * 0.5f && g->frame_count - c->ws_last3d > NR_WS_KEEP_3D) {
            c->ws_pillarbox = true;
        }
        if (c->ws_pillarbox != before)
            NR_DBG("render", "widescreen: vblank %llu shown as %s (%u projected triangles, 2D %.0f%% of the screen counting overlaps, %.0f%% covered, %.0f%% opaque, largest piece %.0f%%)",
                     (unsigned long long)g->frame_count, c->ws_pillarbox ? "2D at 4:3" : "3D", n3d,
                     screen > 0.0f ? area2d * 100.0f / screen : 0.0f, covered * 100.0f, opaque * 100.0f, cover * 100.0f);
    }
    if (c->split && n3d >= NR_WS_MIN_3D && !c->ws_menu) {
        l->split = true;
        l->hud_from = end3d;
        l->area[0] = l->area[1] = 32767; l->area[2] = l->area[3] = -32768;
        for (i = from; i < end3d; i++) {
            const nr_rcmd *r = &l->cmd[i];
            if (r->type != R_TRI || !(r->flags & RF_PROJECTED_ALL)) continue;
            if (r->clip_x1 < l->area[0]) l->area[0] = r->clip_x1;
            if (r->clip_y1 < l->area[1]) l->area[1] = r->clip_y1;
            if (r->clip_x2 > l->area[2]) l->area[2] = r->clip_x2;
            if (r->clip_y2 > l->area[3]) l->area[3] = r->clip_y2;
        }
    }
    if (!c->widescreen) return;
    l->display.pillarbox = c->ws_pillarbox;
    if (!l->display.pillarbox) {
        for (i = from; i < l->n; i++) {
            nr_rcmd *r = &l->cmd[i];
            unsigned n = r->type == R_TRI ? 3u : r->type == R_LINE ? 2u : 0u, k;
            float lo, hi, width = (float)(r->clip_x2 - r->clip_x1 + 1);
            if (!n || (r->flags & RF_PROJECTED) || width <= 0.0f) continue;
            lo = hi = r->v[0].fx;
            for (k = 1; k < n; k++) {
                if (r->v[k].fx < lo) lo = r->v[k].fx;
                if (r->v[k].fx > hi) hi = r->v[k].fx;
            }
            if (r->flags & RF_BILLBOARD) {
                /* a billboard among the 3D keeps its place (the projection
                 * already moved it); only its width is narrowed */
                ws_narrow(r->v, n, (lo + hi) * 0.5f);
                r->flags |= RF_PROJECTED | RF_PRECISE;
                for (k = 0; k < n; k++) r->v[k].fw = 0.0f;
                c->ws_billboards++;
                continue;
            }
            /* a backdrop or a fade covers the whole width: keep it */
            if (hi - lo >= width * 0.9f) continue;
            ws_narrow(r->v, n, (float)r->clip_x1 + width * 0.5f);
            r->flags |= RF_PRECISE;
            for (k = 0; k < n; k++) r->v[k].fw = 0.0f;
            c->ws_hud++;
        }
    }
}

/* Scene effects: what a triangle belongs to, from its vertices; one vertex
 * known to be scenery is enough (scene_sort_frame settles the others). */
static void scene_tag(nr_rscene *r, u16 a, u16 b, u16 c)
{
    const u16 v[3] = {a, b, c};
    int i, k = -1, puff = 0, known = 0;
    /* a puff is one with all its corners; a single one is chance */
    for (i = 0; i < 3; i++) { known += v[i] != NR_SCENE_TAG_NONE; puff += v[i] != NR_SCENE_TAG_NONE && (v[i] & 0xFF) == NR_SOBJ_EFFECT; }
    for (i = 0; i < 3; i++) {
        if (v[i] == NR_SCENE_TAG_NONE || (puff == 1 && known > 1 && (v[i] & 0xFF) == NR_SOBJ_EFFECT)) continue;
        if (puff > 1 && (v[i] & 0xFF) != NR_SOBJ_EFFECT) continue;
        if (k < 0 || (v[k] & 0xFF) == NR_SOBJ_FRESH) k = i;
    }
    if (k < 0) return;
    r->obj = (u8)(v[k] & 0xFF);
    r->view = (u8)(v[k] >> 8 & (NR_SCENE_VIEWS - 1));
    r->model = (u8)(v[k] >> 11);
    r->fixed = 0;
    for (i = 0; i < 3; i++) if (v[i] != NR_SCENE_TAG_NONE && (v[i] & 0xFF) == NR_SOBJ_WORLD) r->fixed++;
}

/* Sub-pixel positions and depths for a triangle. Each vertex keeps its own
 * precise position (shared vertices stay identical between neighbouring
 * polygons: no cracks); the depth is used only when all three are known
 * (fw = 0 marks the triangle as affine). */
static unsigned pgxp_triangle(psx_gpu *g, nr_rcmd *r, const vtx *const v[3])
{
    nr_rvtx *o = r->v;
    nr_rscene *s = g->pgxp->scene && g->pgxp->vp && g->pgxp->tags ? nr_rlist_scene(g->rec, r) : NULL;
    const u16 *tags = g->pgxp->tags;
    nr_pgxp_vtx c[3][NR_PGXP_CAND];
    unsigned n[3], pick[3] = {0, 0, 0}, i, known = 0;
    for (i = 0; i < 3; i++) {
        n[i] = pgxp_candidates(g, v[i], c[i]);
        if (n[i]) known++;
    }
    if (!g->pgxp->render) return known; /* widescreen only: just 3D or 2D */
    g->pgxp->tris++;
    for (i = 0; i < 3 && known == 3; i++) {
        unsigned k;
        for (k = 0; n[i] > 1 && k < n[i]; k++) { const u32 u = g->pgxp->e[c[i][k].at].used; c[i][k].shared = u && g->pgxp->tris - u <= NR_PGXP_NEAR; }
    }
    if (known == 3 && nr_pgxp_choose((const nr_pgxp_vtx (*)[NR_PGXP_CAND])c, n, pick)) {
        if (n[0] > 1 || n[1] > 1 || n[2] > 1) g->pgxp->ambiguous_resolved++;
        for (i = 0; i < 3; i++) { o[i].fx = c[i][pick[i]].x; o[i].fy = c[i][pick[i]].y; o[i].fw = c[i][pick[i]].w; }
        for (i = 0; i < 3; i++) g->pgxp->e[c[i][pick[i]].at].used = g->pgxp->tris;
        g->pgxp->tri_full++;
        if (s) {
            const float w0 = o[0].fw, w1 = o[1].fw, w2 = o[2].fw;
            scene_tag(s, tags[c[0][pick[0]].at], tags[c[1][pick[1]].at], tags[c[2][pick[2]].at]);
            /* a puff has one distance: this is something behind several of them */
            if (s->obj == NR_SOBJ_EFFECT && (w0 > w1 * 1.05f || w1 > w0 * 1.05f || w0 > w2 * 1.05f || w2 > w0 * 1.05f)) { s->obj = NR_SOBJ_FRESH; s->model = 0; }
            for (i = 0; i < 3; i++) memcpy(s->vp[i], g->pgxp->vp[c[i][pick[i]].at], sizeof(s->vp[i]));
        }
        return known;
    }
    /* Partial: only positions within a pixel (a 2D polygon may share a pixel
     * with a projected vertex by chance). */
    {
        float lo = 0.0f, hi = 0.0f, sum = 0.0f;
        for (i = 0; i < 3; i++) {
            o[i].fw = 0.0f;
            if (!n[i]) continue;
            if (c[i][0].x > (float)v[i]->x - 1.0f && c[i][0].x < (float)v[i]->x + 1.0f &&
                c[i][0].y > (float)v[i]->y - 1.0f && c[i][0].y < (float)v[i]->y + 1.0f) {
                o[i].fx = c[i][0].x;
                o[i].fy = c[i][0].y;
            }
            if (!sum || c[i][0].w < lo) lo = c[i][0].w;
            if (!sum || c[i][0].w > hi) hi = c[i][0].w;
            sum += c[i][0].w;
        }
        if (!known) { g->pgxp->tri_none++; return 0; }
        g->pgxp->tri_partial++;
        if (s)
            scene_tag(s, n[0] ? tags[c[0][0].at] : NR_SCENE_TAG_NONE, n[1] ? tags[c[1][0].at] : NR_SCENE_TAG_NONE, n[2] ? tags[c[2][0].at] : NR_SCENE_TAG_NONE);
        /* The vertices the CPU made in a way not followed (tiny objects) get
         * the depth of the known ones, when those agree: perspective stays
         * right for a small polygon, and a 2D polygon that shares a pixel with
         * a projected vertex gets one depth everywhere, i.e. no change. */
        if (lo > 0.0f && hi <= lo * 1.2f) {
            float wk = sum / (float)known;
            for (i = 0; i < 3; i++) o[i].fw = n[i] ? c[i][0].w : wk;
            if (s && s->view < NR_SCENE_VIEWS) {
                const nr_scene_view *sv = &g->pgxp->view[s->view];
                for (i = 0; i < 3; i++) {
                    if (n[i]) { memcpy(s->vp[i], g->pgxp->vp[c[i][0].at], sizeof(s->vp[i])); continue; }
                    s->vp[i][0] = (o[i].fx - (float)g->off_x - sv->centre[0]) * o[i].fw / (sv->focal[0] > 0.0f ? sv->focal[0] : 1.0f);
                    s->vp[i][1] = (o[i].fy - (float)g->off_y - sv->centre[1]) * o[i].fw / (sv->focal[1] > 0.0f ? sv->focal[1] : 1.0f);
                    s->vp[i][2] = o[i].fw;
                }
            }
            g->pgxp->tri_estimated++;
        }
    }
    return known;
}

static u16 prim_flags(const prim_state *ps)
{
    return (u16)((ps->textured ? RF_TEXTURED : 0) | (ps->raw ? RF_RAW : 0) | (ps->semi ? RF_SEMI : 0) |
                 (ps->gouraud ? RF_GOURAUD : 0) | (ps->dither ? RF_DITHER : 0));
}

static bool tri_too_large(const vtx *v0, const vtx *v1, const vtx *v2)
{
    return abs(v0->x - v1->x) >= 1024 || abs(v1->x - v2->x) >= 1024 || abs(v2->x - v0->x) >= 1024 ||
           abs(v0->y - v1->y) >= 512 || abs(v1->y - v2->y) >= 512 || abs(v2->y - v0->y) >= 512;
}

static void rec_tri(psx_gpu *g, const vtx *a, const vtx *b, const vtx *c, const prim_state *ps, u16 extra, const s16 uvb[4])
{
    nr_rcmd *r;
    if (tri_too_large(a, b, c)) return;
    r = rec_begin(g, R_TRI, ps, (u16)(prim_flags(ps) | extra));
    if (!r) return;
    rec_vtx(&r->v[0], a);
    rec_vtx(&r->v[1], b);
    rec_vtx(&r->v[2], c);
    if (g->pgxp && !(extra & RF_SPRITE)) {
        const vtx *const in[3] = {a, b, c};
        if (g->pgxp->render) r->flags |= RF_PRECISE;
        unsigned known;
        if (g->rec->sc) { nr_rscene *s = nr_rlist_scene(g->rec, r); s->off_x = (s16)g->off_x; s->off_y = (s16)g->off_y; }
        known = pgxp_triangle(g, r, in);
        /* one vertex on a projected pixel may be chance (a 2D polygon); two
         * or more make it 3D, three make it count for the frame */
        if (known >= 2) r->flags |= RF_PROJECTED;
        if (known == 3) r->flags |= RF_PROJECTED_ALL;
    }
    r->uv_min_u = uvb[0]; r->uv_min_v = uvb[1]; r->uv_max_u = uvb[2]; r->uv_max_v = uvb[3];
    if (nr_texrep_active()) {
        /* asset packs: the picture this primitive samples, and the area it draws over */
        int k, x0 = r->v[0].x, y0 = r->v[0].y, x1 = x0, y1 = y0;
        nr_texrep_resolve(g->vram, r);
        for (k = 1; k < 3; k++) {
            if (r->v[k].x < x0) x0 = r->v[k].x;
            if (r->v[k].x > x1) x1 = r->v[k].x;
            if (r->v[k].y < y0) y0 = r->v[k].y;
            if (r->v[k].y > y1) y1 = r->v[k].y;
        }
        if (x0 < g->draw_x1) x0 = g->draw_x1;
        if (y0 < g->draw_y1) y0 = g->draw_y1;
        if (x1 > g->draw_x2) x1 = g->draw_x2;
        if (y1 > g->draw_y2) y1 = g->draw_y2;
        if (x1 >= x0 && y1 >= y0) nr_texrep_vram_draw(x0, y0, x1, y1);
    }
}

static void rec_upload(psx_gpu *g, u32 x, u32 y, u32 w, u32 h)
{
    nr_rcmd *c;
    u32 at, i, j;
    if (!w || !h) return;
    at = nr_rlist_alloc_data(g->rec, w * h);
    if (at == 0xFFFFFFFFu) return;
    c = rec_begin(g, R_UPLOAD, NULL, 0);
    if (!c) return;
    c->x = (u16)x; c->y = (u16)y; c->w = (u16)w; c->h = (u16)h; c->data = at;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++) g->rec->data[at + j * w + i] = VRAM(g, x + i, y + j);
    nr_texrep_vram_upload((int)x, (int)y, (int)w, (int)h);
}

static void cmd_polygon(psx *p)
{
    psx_gpu *g = &p->gpu;
    u32 c0 = g->cmd[0];
    bool quad = (c0 >> 27) & 1, gouraud = (c0 >> 28) & 1, tex = (c0 >> 26) & 1;
    int n = quad ? 4 : 3, i, w = 1;
    vtx v[4];
    prim_state ps;
    memset(&ps, 0, sizeof(ps));
    ps.textured = tex;
    ps.raw = tex && ((c0 >> 24) & 1);
    ps.semi = (c0 >> 25) & 1;
    ps.gouraud = gouraud && !ps.raw;
    for (i = 0; i < n; i++) {
        u32 col = (i == 0) ? c0 : (gouraud ? g->cmd[w++] : c0);
        u32 xy;
        if (i == 0 && gouraud) { /* color already in c0 */ }
        xy = g->cmd[w++];
        v[i].raw = xy;
        v[i].r = col & 0xFF; v[i].g = (col >> 8) & 0xFF; v[i].b = (col >> 16) & 0xFF;
        v[i].x = sext11(xy) + g->off_x;
        v[i].y = sext11(xy >> 16) + g->off_y;
        v[i].u = v[i].v = 0;
        if (tex) {
            u32 uv = g->cmd[w++];
            v[i].u = uv & 0xFF; v[i].v = (uv >> 8) & 0xFF;
            if (i == 0) { ps.clut_x = ((uv >> 16) & 0x3F) * 16; ps.clut_y = (uv >> 22) & 0x1FF; }
            if (i == 1) {
                u32 tp = uv >> 16;
                g->texpage = (g->texpage & ~0x9FFu) | (tp & 0x9FF);
            }
        }
    }
    decode_texpage(g, g->texpage, &ps);
    if (!tex) ps.semi_mode = (g->texpage >> 5) & 3;
    ps.dither = ((g->texpage >> 9) & 1) && (ps.gouraud || (tex && !ps.raw));
    if (!ps.gouraud && !ps.raw) {
        /* flat: all vertices share color 0 */
        for (i = 1; i < n; i++) { v[i].r = v[0].r; v[i].g = v[0].g; v[i].b = v[0].b; }
    }
    if (tex && !ps.gouraud && !ps.raw) {
        /* flat modulated: keep constant color */
    }
    if (ps.raw) { for (i = 0; i < n; i++) { v[i].r = v[i].g = v[i].b = 128; } }
    if (g->rec) {
        s16 uvb[4] = { 255, 255, 0, 0 };
        for (i = 0; i < n; i++) {
            if (v[i].u < uvb[0]) uvb[0] = (s16)v[i].u;
            if (v[i].v < uvb[1]) uvb[1] = (s16)v[i].v;
            if (v[i].u > uvb[2]) uvb[2] = (s16)v[i].u;
            if (v[i].v > uvb[3]) uvb[3] = (s16)v[i].v;
        }
        rec_tri(g, &v[0], &v[1], &v[2], &ps, 0, uvb);
        if (quad) rec_tri(g, &v[1], &v[2], &v[3], &ps, 0, uvb);
    }
    p->gpu.prim_pixels = 0;
    draw_triangle(p, v[0], v[1], v[2], &ps);
    if (quad) draw_triangle(p, v[1], v[2], v[3], &ps);
    charge_prim(p, tex, ps.semi);
}

/* Lines are dithered whenever the texpage dither bit is set, monochrome ones
 * too (unlike monochrome polygons and rectangles): psx-spx, "GPU Render Line
 * Commands". */
static void draw_line(psx *p, vtx a, vtx b, bool gouraud, bool semi)
{
    psx_gpu *g = &p->gpu;
    prim_state ps;
    s32 dx = b.x - a.x, dy = b.y - a.y, steps, i;
    s64 x, y, r, gg, bl, sx, sy, sr, sg, sb;
    memset(&ps, 0, sizeof(ps));
    ps.semi = semi;
    ps.semi_mode = (g->texpage >> 5) & 3;
    if (abs(dx) >= 1024 || abs(dy) >= 512) return;
    steps = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
    if (!gouraud) { b.r = a.r; b.g = a.g; b.b = a.b; }
    if (g->rec) {
        nr_rcmd *c = rec_begin(g, R_LINE, &ps, (u16)((semi ? RF_SEMI : 0) | (gouraud ? RF_GOURAUD : 0) | (((g->texpage >> 9) & 1) ? RF_DITHER : 0)));
        if (c) {
            rec_vtx(&c->v[0], &a);
            rec_vtx(&c->v[1], &b);
            if (g->pgxp) {
                nr_pgxp_vtx cand[NR_PGXP_CAND];
                if (pgxp_candidates(g, &a, cand) || pgxp_candidates(g, &b, cand)) c->flags |= RF_PROJECTED;
                if (g->pgxp->render) { pgxp_line_end(g, &c->v[0], &a); pgxp_line_end(g, &c->v[1], &b); }
            }
        }
    }
    x = (s64)a.x * 65536 + 0x8000; y = (s64)a.y * 65536 + 0x8000;
    r = (s64)a.r << 16; gg = (s64)a.g << 16; bl = (s64)a.b << 16;
    if (steps) {
        sx = (s64)dx * 65536 / steps; sy = (s64)dy * 65536 / steps;
        sr = (s64)(b.r - a.r) * 65536 / steps; sg = (s64)(b.g - a.g) * 65536 / steps; sb = (s64)(b.b - a.b) * 65536 / steps;
    } else { sx = sy = sr = sg = sb = 0; }
    for (i = 0; i <= steps; i++) {
        s32 px = (s32)(x >> 16), py = (s32)(y >> 16);
        if (px >= g->draw_x1 && px <= g->draw_x2 && py >= g->draw_y1 && py <= g->draw_y2)
            plot(g, &ps, px, py, (s32)(r >> 16), (s32)(gg >> 16), (s32)(bl >> 16), 0, 0, (g->texpage >> 9) & 1);
        x += sx; y += sy; r += sr; gg += sg; bl += sb;
    }
    g->prims++;
    gpu_add_ticks(p, 16 + (u64)steps + 1);
}

static void cmd_rect(psx *p)
{
    psx_gpu *g = &p->gpu;
    u32 c0 = g->cmd[0];
    u32 sz = (c0 >> 27) & 3;
    bool tex = (c0 >> 26) & 1;
    int w = 1;
    s32 x0, y0, wd, ht, x, y;
    u32 u0 = 0, v0 = 0;
    prim_state ps;
    u32 xy = g->cmd[w++];
    memset(&ps, 0, sizeof(ps));
    ps.textured = tex;
    ps.raw = tex && ((c0 >> 24) & 1);
    ps.semi = (c0 >> 25) & 1;
    decode_texpage(g, g->texpage, &ps);
    ps.semi_mode = (g->texpage >> 5) & 3;
    if (tex) {
        u32 uv = g->cmd[w++];
        u0 = uv & 0xFF; v0 = (uv >> 8) & 0xFF;
        ps.clut_x = ((uv >> 16) & 0x3F) * 16; ps.clut_y = (uv >> 22) & 0x1FF;
    }
    switch (sz) {
    case 0: { u32 s = g->cmd[w++]; wd = s & 0x3FF; ht = (s >> 16) & 0x1FF; break; }
    case 1: wd = ht = 1; break;
    case 2: wd = ht = 8; break;
    default: wd = ht = 16; break;
    }
    x0 = sext11(xy) + g->off_x;
    y0 = sext11(xy >> 16) + g->off_y;
    if (g->rec && wd > 0 && ht > 0) {
        /* two triangles whose UVs map texel edges to pixel edges */
        vtx q[4];
        s32 ul = g->rect_flip_x ? (s32)u0 + 1 : (s32)u0, ur = g->rect_flip_x ? (s32)u0 + 1 - wd : (s32)u0 + wd;
        s32 vt = g->rect_flip_y ? (s32)v0 + 1 : (s32)v0, vb = g->rect_flip_y ? (s32)v0 + 1 - ht : (s32)v0 + ht;
        s16 uvb[4];
        int k;
        for (k = 0; k < 4; k++) {
            q[k].x = x0 + ((k & 1) ? wd : 0);
            q[k].y = y0 + ((k & 2) ? ht : 0);
            q[k].u = (k & 1) ? ur : ul;
            q[k].v = (k & 2) ? vb : vt;
            q[k].raw = 0;
            q[k].r = ps.raw ? 128 : (s32)(c0 & 0xFF);
            q[k].g = ps.raw ? 128 : (s32)((c0 >> 8) & 0xFF);
            q[k].b = ps.raw ? 128 : (s32)((c0 >> 16) & 0xFF);
        }
        uvb[0] = (s16)(g->rect_flip_x ? (s32)u0 - wd + 1 : (s32)u0);
        uvb[1] = (s16)(g->rect_flip_y ? (s32)v0 - ht + 1 : (s32)v0);
        uvb[2] = (s16)(g->rect_flip_x ? (s32)u0 : (s32)u0 + wd - 1);
        uvb[3] = (s16)(g->rect_flip_y ? (s32)v0 : (s32)v0 + ht - 1);
        ps.dither = false;
        {
            u32 first = g->rec->n, k2;
            rec_tri(g, &q[0], &q[1], &q[2], &ps, RF_SPRITE, uvb);
            rec_tri(g, &q[1], &q[3], &q[2], &ps, RF_SPRITE, uvb);
            /* A rectangle placed at a projected position (a derived vertex)
             * may be a billboard: it gets the sub-pixel position (PGXP) and
             * is decided on when the frame is sorted. */
            if (g->pgxp && first <= g->rec->n) {
                nr_pgxp_vtx cand[NR_PGXP_CAND];
                if (nr_pgxp_peek(g->pgxp, xy, cand)) {
                    float dx = cand[0].x + (float)g->off_x - (float)x0, dy = cand[0].y + (float)g->off_y - (float)y0;
                    bool sub = g->pgxp->render && dx > -1.0f && dx < 1.0f && dy > -1.0f && dy < 1.0f;
                    for (k2 = first; k2 < g->rec->n; k2++) {
                        nr_rcmd *rc = &g->rec->cmd[k2];
                        rc->flags |= RF_BILLBOARD;
                        if (sub) {
                            for (k = 0; k < 3; k++) { rc->v[k].fx += dx; rc->v[k].fy += dy; rc->v[k].fw = 0.0f; }
                            rc->flags |= RF_PRECISE;
                        }
                    }
                }
            }
        }
    }
    {
        s32 r = c0 & 0xFF, gc = (c0 >> 8) & 0xFF, b = (c0 >> 16) & 0xFF;
        if (ps.raw) r = gc = b = 128;
        for (y = 0; y < ht; y++) {
            s32 py = y0 + y;
            u32 vv;
            if (py < g->draw_y1 || py > g->draw_y2) continue;
            vv = g->rect_flip_y ? (v0 - (u32)y) : (v0 + (u32)y);
            for (x = 0; x < wd; x++) {
                s32 px = x0 + x;
                u32 uu;
                if (px < g->draw_x1 || px > g->draw_x2) continue;
                uu = g->rect_flip_x ? (u0 - (u32)x) : (u0 + (u32)x);
                plot(g, &ps, px, py, r, gc, b, (s32)(uu & 0xFF), (s32)(vv & 0xFF), false);
            }
        }
    }
    g->prims++;
    charge_prim(p, tex, ps.semi);
}

static void cmd_fill(psx *p)
{
    psx_gpu *g = &p->gpu;
    u32 c = g->cmd[0];
    u32 xy = g->cmd[1], wh = g->cmd[2];
    u32 x0 = xy & 0x3F0, y0 = (xy >> 16) & 0x1FF;
    u32 w = ((wh & 0x3FF) + 0xF) & ~0xFu, h = (wh >> 16) & 0x1FF;
    u16 col = (u16)(((c >> 3) & 0x1F) | (((c >> 11) & 0x1F) << 5) | (((c >> 19) & 0x1F) << 10));
    u32 x, y;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++)
            VRAM(g, x0 + x, y0 + y) = col;
    if (g->rec && w && h) {
        nr_rcmd *r = rec_begin(g, R_FILL, NULL, 0);
        if (r) { r->x = (u16)x0; r->y = (u16)y0; r->w = (u16)w; r->h = (u16)h; r->color = col; }
        nr_texrep_vram_write((int)x0, (int)y0, (int)w, (int)h);
    }
    gpu_add_ticks(p, 46 + (u64)w * h / 2);
}

static void cmd_copy(psx *p)
{
    psx_gpu *g = &p->gpu;
    u32 s = g->cmd[1], d = g->cmd[2], wh = g->cmd[3];
    u32 sx = s & 0x3FF, sy = (s >> 16) & 0x1FF, dx = d & 0x3FF, dy = (d >> 16) & 0x1FF;
    u32 w = ((wh & 0x3FF) - 1) & 0x3FF, h = (((wh >> 16) & 0x1FF) - 1) & 0x1FF;
    u32 x, y;
    u16 line[1024];   /* w <= 1024 */
    w++; h++;
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) line[x] = VRAM(g, sx + x, sy + y);
        for (x = 0; x < w; x++) {
            u16 *dst = &VRAM(g, dx + x, dy + y);
            if (g->check_mask && (*dst & 0x8000)) continue;
            *dst = line[x] | (g->set_mask ? 0x8000 : 0);
        }
    }
    if (g->rec) {
        nr_rcmd *r = rec_begin(g, R_COPY, NULL, 0);
        if (r) { r->sx = (u16)sx; r->sy = (u16)sy; r->x = (u16)dx; r->y = (u16)dy; r->w = (u16)w; r->h = (u16)h; }
        nr_texrep_vram_write((int)dx, (int)dy, (int)w, (int)h);
    }
    gpu_add_ticks(p, (u64)w * h * 2);
}

/* ---------------------------------------------------------- GP0 / GP1 */

static int params_for(u32 cmd)
{
    u32 op = cmd >> 24;
    switch (op >> 5) {
    case 1: { /* polygon */
        bool quad = (op >> 3) & 1, gour = (op >> 4) & 1, tex = (op >> 2) & 1;
        int n = quad ? 4 : 3;
        return 1 + n + (tex ? n : 0) + (gour ? n - 1 : 0);
    }
    case 2: { /* line */
        bool gour = (op >> 4) & 1;
        if ((op >> 3) & 1) return -1; /* polyline */
        return gour ? 4 : 3;
    }
    case 3: { /* rect */
        u32 sz = (op >> 3) & 3;
        bool tex = (op >> 2) & 1;
        return 2 + (tex ? 1 : 0) + (sz == 0 ? 1 : 0);
    }
    case 4: return 4;
    case 5: return 3;
    case 6: return 3;
    default:
        if (op == 0x02) return 3;
        return 1;
    }
}

static void exec_env(psx *p, u32 c)
{
    psx_gpu *g = &p->gpu;
    switch (c >> 24) {
    case 0xE1:
        g->texpage = (g->texpage & ~0x3FFFu) | (c & 0x3FFF);
        g->rect_flip_x = (c >> 12) & 1;
        g->rect_flip_y = (c >> 13) & 1;
        break;
    case 0xE2: g->tex_window = c & 0xFFFFF; break;
    case 0xE3: g->draw_x1 = c & 0x3FF; g->draw_y1 = (c >> 10) & 0x1FF; break;
    case 0xE4: g->draw_x2 = c & 0x3FF; g->draw_y2 = (c >> 10) & 0x1FF; break;
    case 0xE5: g->off_x = sext11(c); g->off_y = sext11(c >> 11); break;
    case 0xE6: g->set_mask = (c & 1) || test_mask(); g->check_mask = ((c >> 1) & 1) || test_mask(); break;
    default: break;
    }
}

static void exec_cmd(psx *p)
{
    psx_gpu *g = &p->gpu;
    u32 c = g->cmd[0];
    u32 op = c >> 24;
    switch (op >> 5) {
    case 0:
        if (op == 0x02) cmd_fill(p);
        else if (op == 0x1F) { g->stat |= 1u << 24; psx_irq(p, IRQ_GPU); }
        break;
    case 1: cmd_polygon(p); break;
    case 2: {
        vtx a, b;
        bool gour = (op >> 4) & 1;
        u32 ca = c, cb = gour ? g->cmd[2] : c;
        u32 xa = g->cmd[1], xb = gour ? g->cmd[3] : g->cmd[2];
        a.r = ca & 0xFF; a.g = (ca >> 8) & 0xFF; a.b = (ca >> 16) & 0xFF;
        b.r = cb & 0xFF; b.g = (cb >> 8) & 0xFF; b.b = (cb >> 16) & 0xFF;
        a.x = sext11(xa) + g->off_x; a.y = sext11(xa >> 16) + g->off_y;
        b.x = sext11(xb) + g->off_x; b.y = sext11(xb >> 16) + g->off_y;
        a.u = a.v = b.u = b.v = 0; a.raw = b.raw = 0;
        draw_line(p, a, b, gour, (op >> 1) & 1);
        break;
    }
    case 3: cmd_rect(p); break;
    case 4: cmd_copy(p); break;
    case 5: {
        u32 xy = g->cmd[1], wh = g->cmd[2];
        g->xfer_x = xy & 0x3FF; g->xfer_y = (xy >> 16) & 0x1FF;
        g->xfer_w = ((wh & 0x3FF) - 1) & 0x3FF; g->xfer_w++;
        g->xfer_h = (((wh >> 16) & 0x1FF) - 1) & 0x1FF; g->xfer_h++;
        g->xfer_cx = g->xfer_cy = 0;
        g->state = 1;
        gpu_add_ticks(p, (u64)g->xfer_w * g->xfer_h);
        break;
    }
    case 6: {
        u32 xy = g->cmd[1], wh = g->cmd[2];
        g->xfer_x = xy & 0x3FF; g->xfer_y = (xy >> 16) & 0x1FF;
        g->xfer_w = ((wh & 0x3FF) - 1) & 0x3FF; g->xfer_w++;
        g->xfer_h = (((wh >> 16) & 0x1FF) - 1) & 0x1FF; g->xfer_h++;
        g->xfer_cx = g->xfer_cy = 0;
        g->state = 2;
        break;
    }
    case 7: exec_env(p, c); break;
    }
}

static void vram_write_px(psx_gpu *g, u16 v)
{
    if (g->xfer_cy < g->xfer_h) {
        u16 *dst = &VRAM(g, g->xfer_x + g->xfer_cx, g->xfer_y + g->xfer_cy);
        if (!(g->check_mask && (*dst & 0x8000))) *dst = v | (g->set_mask ? 0x8000 : 0);
    }
    if (++g->xfer_cx >= g->xfer_w) { g->xfer_cx = 0; g->xfer_cy++; }
}

static u16 vram_read_px(psx_gpu *g)
{
    u16 v = 0;
    if (g->xfer_cy < g->xfer_h) v = VRAM(g, g->xfer_x + g->xfer_cx, g->xfer_y + g->xfer_cy);
    if (++g->xfer_cx >= g->xfer_w) { g->xfer_cx = 0; g->xfer_cy++; }
    return v;
}

void gpu_write_gp0(psx *p, u32 v)
{
    psx_gpu *g = &p->gpu;
    if (g->state == 1) {
        vram_write_px(g, (u16)v);
        vram_write_px(g, (u16)(v >> 16));
        if (g->xfer_cy >= g->xfer_h) {
            g->state = 0;
            if (g->rec) rec_upload(g, g->xfer_x, g->xfer_y, g->xfer_w, g->xfer_h);
        }
        return;
    }
    if (g->state == 3) {
        /* polyline continuation */
        bool gour = (g->cmd[0] >> 28) & 1;
        if ((v & 0xF000F000u) == 0x50005000u && g->cmd_len >= 2) {
            g->state = 0; g->cmd_len = 0;
            return;
        }
        g->cmd[g->cmd_len++] = v;
        if ((gour && g->cmd_len == 4) || (!gour && g->cmd_len == 3)) {
            vtx a, b;
            u32 ca = g->cmd[0], cb, xa, xb;
            if (gour) { xa = g->cmd[1]; cb = g->cmd[2]; xb = g->cmd[3]; }
            else { xa = g->cmd[1]; cb = ca; xb = g->cmd[2]; }
            a.r = ca & 0xFF; a.g = (ca >> 8) & 0xFF; a.b = (ca >> 16) & 0xFF;
            b.r = cb & 0xFF; b.g = (cb >> 8) & 0xFF; b.b = (cb >> 16) & 0xFF;
            a.x = sext11(xa) + g->off_x; a.y = sext11(xa >> 16) + g->off_y;
            b.x = sext11(xb) + g->off_x; b.y = sext11(xb >> 16) + g->off_y;
            a.u = a.v = b.u = b.v = 0; a.raw = b.raw = 0;
            draw_line(p, a, b, gour, (g->cmd[0] >> 25) & 1);
            /* shift: last vertex becomes first */
            if (gour) { g->cmd[0] = (g->cmd[0] & 0xFF000000u) | (cb & 0xFFFFFF); g->cmd[1] = xb; g->cmd_len = 2; }
            else { g->cmd[1] = xb; g->cmd_len = 2; }
        }
        return;
    }
    if (g->cmd_len == 0) {
        u32 op = v >> 24;
        if (op >= 0xE1 && op <= 0xE6) { exec_env(p, v); return; }
        if (op == 0x00 || op == 0x01 || (op >= 0x03 && op <= 0x1E) || op == 0xE0 || (op >= 0xE7 && op <= 0xEF)) return;
        g->cmd[0] = v;
        g->cmd_len = 1;
        g->cmd_need = params_for(v);
        if (g->cmd_need == -1) {
            /* polyline: start collecting */
            g->state = 3;
            return;
        }
    } else {
        g->cmd[g->cmd_len++] = v;
    }
    if (g->cmd_len >= g->cmd_need) {
        exec_cmd(p);
        g->cmd_len = 0;
    }
}

u32 gpu_dma_read(psx *p)
{
    psx_gpu *g = &p->gpu;
    if (g->state == 2) {
        u32 lo = vram_read_px(g), hi = vram_read_px(g);
        g->gpuread = lo | (hi << 16);
        if (g->xfer_cy >= g->xfer_h) g->state = 0;
    }
    return g->gpuread;
}

void gpu_write_gp1(psx *p, u32 v)
{
    psx_gpu *g = &p->gpu;
    u32 op = (v >> 24) & 0x3F;
    switch (op) {
    case 0x00: soft_reset(p); break;
    case 0x01:
        if (g->state == 1 && g->rec) rec_upload(g, g->xfer_x, g->xfer_y, g->xfer_w, g->xfer_h);
        g->cmd_len = 0; if (g->state != 0) g->state = 0; break;
    case 0x02: g->stat &= ~(1u << 24); break;
    case 0x03: g->disp_enabled = !(v & 1); break;
    case 0x04: g->dma_dir = v & 3; break;
    case 0x05:
        if ((v & 0x7FFFF) != (((u32)g->disp_y << 10) | g->disp_x)) { g->flips++; if (g->pgxp) { nr_pgxp_tick(g->pgxp); nr_pgxp_frame_done(g->pgxp); } NR_TRACE("flip", "vblank %llu prims %llu", (unsigned long long)g->frame_count, (unsigned long long)g->prims); }
        g->disp_x = v & 0x3FF; g->disp_y = (v >> 10) & 0x1FF; NR_TRACE("gpu", "display start %u,%u frame=%llu", g->disp_x, g->disp_y, (unsigned long long)g->frame_count); break;
    case 0x06: g->hrange1 = v & 0xFFF; g->hrange2 = (v >> 12) & 0xFFF; break;
    case 0x07: g->vrange1 = v & 0x3FF; g->vrange2 = (v >> 10) & 0x3FF; break;
    case 0x08: if ((v & 0xFF) != g->disp_mode) NR_DBG("gpu", "display mode %02X frame=%llu", v & 0xFF, (unsigned long long)g->frame_count); g->disp_mode = v & 0xFF; break;
    case 0x09: break;
    case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17:
    case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F:
        switch (v & 0xF) {
        case 2: g->gpuread = g->tex_window; break;
        case 3: g->gpuread = (u32)g->draw_x1 | ((u32)g->draw_y1 << 10); break;
        case 4: g->gpuread = (u32)g->draw_x2 | ((u32)g->draw_y2 << 10); break;
        case 5: g->gpuread = ((u32)g->off_x & 0x7FF) | (((u32)g->off_y & 0x7FF) << 11); break;
        case 7: g->gpuread = 2; break;
        case 8: g->gpuread = 0; break;
        default: break;
        }
        break;
    default:
        break;
    }
}

/* ----------------------------------------------------------- video timing */

static void display_geometry(psx_gpu *g, int *w, int *h)
{
    static const int hres[4] = { 256, 320, 512, 640 };
    int width = (g->disp_mode & 0x40) ? 368 : hres[g->disp_mode & 3];
    int height = (int)g->vrange2 - (int)g->vrange1;
    if (height <= 0 || height > 288) height = 240;
    if ((g->disp_mode & 0x24) == 0x24) height *= 2;
    *w = width; *h = height;
}

void gpu_record_display(psx *p)
{
    psx_gpu *g = &p->gpu;
    nr_rlist *l = g->rec;
    nr_rdisplay *d = &l->display;
    d->disp_x = g->disp_x; d->disp_y = g->disp_y;
    display_geometry(g, &d->width, &d->height);
    d->enabled = g->disp_enabled;
    d->rgb24 = (g->disp_mode & 0x10) != 0;
    d->interlaced480 = (g->disp_mode & 0x24) == 0x24;
    d->frame = g->frame_count;
    d->pillarbox = false;
    if (g->pgxp) pgxp_sort_frame(g, l);
    if (g->pgxp && g->pgxp->widescreen) {
        /* Menus and loading screens place 2D with the GTE too: narrow the
         * projection only while 3D is shown. */
        p->gte.ws_num = d->pillarbox ? 0 : 3;
        p->gte.ws_den = d->pillarbox ? 1 : 4;
    }
    if (l->overflow) {
        /* the list was truncated: resynchronise with a full VRAM upload */
        nr_rlist_clear(l);
        rec_upload(g, 0, 0, 1024, 512);
    }
    if (d->rgb24 && d->enabled) {
        u32 need = (u32)d->height * 1024u, y;
        if (l->disp24_cap < need) {
            u16 *n = (u16 *)realloc(l->disp24, need * sizeof(u16));
            if (!n) { d->rgb24 = false; return; }
            l->disp24 = n; l->disp24_cap = need;
        }
        for (y = 0; y < (u32)d->height; y++) memcpy(l->disp24 + y * 1024, &g->vram[((d->disp_y + y) & 511) * 1024], 2048);
    }
}

void gpu_event(psx *p)
{
    psx_gpu *g = &p->gpu;
    u32 lines = (g->disp_mode & 8) ? LINES_PAL : LINES_NTSC;
    u32 vb_start = g->vrange2, vb_end = g->vrange1;
    bool was = g->in_vblank, now;

    g->line++;
    if (g->line >= lines) {
        g->line = 0;
        g->interlace_field = !g->interlace_field;
    }
    if (vb_start > lines) vb_start = lines; /* too large Y2: no vblank */
    now = (g->line >= vb_start) || (g->line < vb_end);
    timers_hblank(p);
    if (now != was) {
        timers_vblank_sync(p);      /* count with the old gate state */
        g->in_vblank = now;
        timers_vblank(p, now);      /* then reset/reschedule with the new one */
        if (now) {
            psx_irq(p, IRQ_VBLANK);
            g->frame_count++;
            g->frame_ready = true;
            if (g->rec) gpu_record_display(p);
            hle_vblank(p);
        }
    }
    if (p->pcprof && !p->pcprof->exact) p->pcprof->pc.samples[(p->cpu.pc & 0x1FFFFFu) >> 2]++;
    schedule_line(p);
}

/* ------------------------------------------------------------ output */

static inline u32 rgb555_to_rgba(u16 c)
{
    u32 r = (c & 31) << 3, gg = ((c >> 5) & 31) << 3, b = ((c >> 10) & 31) << 3;
    r |= r >> 5; gg |= gg >> 5; b |= b >> 5;
    return 0xFF000000u | (b << 16) | (gg << 8) | r;
}

void gpu_get_vram_rgba(psx *p, u32 *rgba)
{
    int i;
    for (i = 0; i < PSX_VRAM_W * PSX_VRAM_H; i++) rgba[i] = rgb555_to_rgba(p->gpu.vram[i]);
}

void gpu_get_display(psx *p, u32 *rgba, int *w, int *h)
{
    psx_gpu *g = &p->gpu;
    static const int hres[4] = { 256, 320, 512, 640 };
    int width = (g->disp_mode & 0x40) ? 368 : hres[g->disp_mode & 3];
    int height = (int)g->vrange2 - (int)g->vrange1;
    bool interlaced480 = (g->disp_mode & 0x24) == 0x24;
    int x, y;
    if (height <= 0 || height > 288) height = 240;
    if (interlaced480) height *= 2;
    *w = width; *h = height;
    if (!g->disp_enabled) {
        memset(rgba, 0, (size_t)width * (size_t)height * 4);
        return;
    }
    if (g->disp_mode & 0x10) {
        /* 24-bit display */
        for (y = 0; y < height; y++) {
            u32 vy = (g->disp_y + (u32)y) & 511;
            const u8 *line = (const u8 *)&g->vram[vy * 1024];
            for (x = 0; x < width; x++) {
                u32 bx = (g->disp_x * 2 + (u32)x * 3) % 2048;
                u8 r = line[bx], gg = line[(bx + 1) % 2048], b = line[(bx + 2) % 2048];
                rgba[y * width + x] = 0xFF000000u | ((u32)b << 16) | ((u32)gg << 8) | r;
            }
        }
    } else {
        for (y = 0; y < height; y++)
            for (x = 0; x < width; x++)
                rgba[y * width + x] = rgb555_to_rgba(VRAM(g, g->disp_x + (u32)x, g->disp_y + (u32)y));
    }
}
