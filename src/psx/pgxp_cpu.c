/* PGXP through the CPU: precision for vertices the game derives from
 * projected ones (a billboard corner = projected centre + offset, a midpoint
 * = average of two vertices, a coordinate unpacked, moved and packed again).
 *
 * Each general register can carry a precise shadow of its value: either a
 * packed vertex (low half x, high half y) or one coordinate (the whole
 * signed value). A shadow is valid only while the register still holds the
 * value it describes, so code that does not report here (HLE, native
 * routines, exceptions) simply makes it stale. Loads find vertices by value
 * in the projection cache; a store of a packed vertex adds the derived value
 * to the cache, where the GPU recorder looks it up like any projected one.
 * A match by value can be chance (a counter, the corner of a 2D picture):
 * small numbers are never taken for vertices, and a derived vertex lives no
 * longer than the one it comes from.
 * Called before the instructions it follows (NR_PGXP_FOLLOWS: the other
 * ones only make shadows stale by changing the register), only while the
 * cache exists; it never changes the machine. */
#include "psx.h"
#include "../render/pgxp.h"

#include <string.h>

enum { SH_NONE, SH_PACKED, SH_SCALAR };

static s32 lo16s(u32 v) { return (s32)(s16)(v & 0xFFFFu); }
static s32 hi16s(u32 v) { return (s32)(s16)(v >> 16); }

static nr_pgxp_reg *reg_shadow(nr_pgxp *c, const psx_cpu *cpu, unsigned r)
{
    nr_pgxp_reg *s = &c->reg[r];
    if (!r || s->kind == SH_NONE || s->val != cpu->r[r]) return NULL;
    return s;
}

/* Halves of a register as precise values: tracked halves come from the
 * shadow, untracked ones are exact integers. */
static bool halves(nr_pgxp *c, const psx_cpu *cpu, unsigned r, float *x, float *y, float *w, bool *tracked)
{
    nr_pgxp_reg *s = reg_shadow(c, cpu, r);
    u32 v = cpu->r[r];
    *x = (float)lo16s(v); *y = (float)hi16s(v); *w = 0.0f; *tracked = false;
    if (!s) return true;
    if (s->kind == SH_PACKED) { *x = s->x; *y = s->y; *w = s->w; *tracked = true; return true; }
    /* a coordinate that fits the low half (as after ANDI 0xFFFF) */
    if (v <= 0xFFFFu) { *x = s->x; *w = s->w; *tracked = true; return true; }
    return false;
}

static bool scalar(nr_pgxp *c, const psx_cpu *cpu, unsigned r, float *v, float *w, bool *tracked)
{
    nr_pgxp_reg *s = reg_shadow(c, cpu, r);
    *v = (float)(s32)cpu->r[r]; *w = 0.0f; *tracked = false;
    if (!s) return true;
    if (s->kind == SH_SCALAR) { *v = s->x; *w = s->w; *tracked = true; return true; }
    return false; /* a packed vertex used as a number: unknown */
}

static void set_packed(nr_pgxp *c, unsigned r, u32 val, float x, float y, float w, u32 gen)
{
    if (!r) return;
    c->reg[r].kind = SH_PACKED; c->reg[r].val = val;
    c->reg[r].x = x; c->reg[r].y = y; c->reg[r].w = w; c->reg[r].gen = gen;
    c->reg[r].derived = 1; c->reg[r].just = c->just;
}

static void set_scalar(nr_pgxp *c, unsigned r, u32 val, float v, float w, u32 gen)
{
    if (!r) return;
    c->reg[r].kind = SH_SCALAR; c->reg[r].val = val;
    c->reg[r].x = v; c->reg[r].y = 0.0f; c->reg[r].w = w; c->reg[r].gen = gen;
    c->reg[r].derived = 1; c->reg[r].just = c->just;
}

/* A projected vertex read back: already in the cache. */
static void set_loaded(nr_pgxp *c, unsigned r, u32 val, const nr_pgxp_vtx *v)
{
    set_packed(c, r, val, v->x, v->y, v->w, c->e[v->at].gen);
    if (r) c->reg[r].derived = 0;
}

static void clear(nr_pgxp *c, unsigned r) { c->reg[r].kind = SH_NONE; }

static float depth2(float a, float b) { return a > 0.0f && b > 0.0f ? (a + b) * 0.5f : (a > 0.0f ? a : b); }

/* Generation of what is made from the registers a and b (0 = one of them
 * only), at least one of them tracked: the older one. Also sets c->just. */
static u32 gen2(nr_pgxp *c, const psx_cpu *cpu, unsigned a, unsigned b)
{
    const nr_pgxp_reg *s = reg_shadow(c, cpu, a), *t = reg_shadow(c, cpu, b);
    c->just = (s && s->just) || (t && t->just);
    if (!s) return t ? t->gen : 0;
    return t && t->gen < s->gen ? t->gen : s->gen;
}

/* A number between -65536 and 65535 (a vertex on line 0 or -1 looks the
 * same). Once a vertex landed on (0,0), every loop that counts from 0 made
 * "vertices" (1,0), (2,0)... out of its counter. */
static bool small_number(u32 word) { return (word >> 16) == 0 || (word >> 16) == 0xFFFFu; }

/* A word in RAM or scratchpad that the projection cache knows. */
static bool load_vertex(psx *p, nr_pgxp *c, u32 addr, bool half, u32 *word, nr_pgxp_vtx *out)
{
    u32 ph = addr & 0x1FFFFFFFu;
    if (!(ph < 0x00800000u || (ph >= 0x1F800000u && ph < 0x1F800400u))) return false;
    *word = psx_ram_r32(p, addr & ~3u);
    /* half a word of a vertex on line 0 or -1 that was projected just now is no counter */
    if (small_number(*word)) return half && (s16)*word >= 16 && (c->just = nr_pgxp_just(c, *word, out));
    return nr_pgxp_read(c, *word, out);
}

/* SH of a tracked coordinate: remember it until the other half of the word
 * is written, then add the packed vertex to the cache (two exact integers
 * are not one). */
static void store_half(nr_pgxp *c, u32 addr, u32 value, float v, float w, u32 gen)
{
    u32 word = addr & ~3u, i = (word >> 2) & (NR_PGXP_HALVES - 1), half = (addr >> 1) & 1;
    nr_pgxp_half *h = &c->half[i];
    /* A half that waited longer belongs to something else. Without this a
     * word of the stack that was once written by halves for another purpose
     * stayed out of step for ever: each new x made a vertex with the y of the
     * lamp before, and the glow lost corners. */
    if (h->addr != word || c->nhalf - h->at > NR_PGXP_PAIR) { h->addr = word; h->have = 0; }
    h->at = c->nhalf++;
    if (!h->have) h->w = 0.0f; /* not the depth of what was written before */
    h->v[half] = v;
    h->raw[half] = (u16)value;
    if (w > 0.0f) {
        if (!(h->w > 0.0f) || gen < h->gen) h->gen = gen;
        h->w = w;
    }
    h->have |= (u8)(1u << half);
    if (h->have == 3 && h->w > 0.0f) {
        u32 key = (u32)h->raw[0] | ((u32)h->raw[1] << 16);
        nr_pgxp_store_gen(c, key, h->v[0], h->v[1], h->w, h->gen);
        c->derived++;
        h->have = 0;
    }
}

void pgxp_cpu(psx *p, u32 instr)
{
    nr_pgxp *c = p->gte.pgxp;
    const psx_cpu *cpu = &p->cpu;
    u32 op = instr >> 26, rs = (instr >> 21) & 31, rt = (instr >> 16) & 31, rd = (instr >> 11) & 31;
    u32 sa = (instr >> 6) & 31, imm = instr & 0xFFFFu, simm = (u32)(s32)(s16)imm;
    u32 vs = cpu->r[rs], vt = cpu->r[rt];
    float x1, y1, w1, x2, y2, w2;
    bool t1, t2;
    if (!c) return;
    switch (op) {
    case 0x00:
        switch (instr & 0x3F) {
        case 0x00: /* SLL */
            if (sa == 16 && scalar(c, cpu, rt, &x1, &w1, &t1) && t1) set_packed(c, rd, vt << 16, 0.0f, x1, w1, gen2(c, cpu, rt, 0));
            else if (sa == 16 && halves(c, cpu, rt, &x1, &y1, &w1, &t1) && t1) set_packed(c, rd, vt << 16, 0.0f, x1, w1, gen2(c, cpu, rt, 0));
            else if (sa && sa < 16 && scalar(c, cpu, rt, &x1, &w1, &t1) && t1) set_scalar(c, rd, vt << sa, x1 * (float)(1u << sa), w1, gen2(c, cpu, rt, 0));
            else if (rd) clear(c, rd);
            return;
        case 0x02: /* SRL */
        case 0x03: /* SRA */
            if (sa == 16 && halves(c, cpu, rt, &x1, &y1, &w1, &t1) && t1 && (instr & 0x3F) == 0x03)
                set_scalar(c, rd, (u32)((s32)vt >> 16), y1, w1, gen2(c, cpu, rt, 0));
            else if (sa && sa < 16 && (instr & 0x3F) == 0x03 && scalar(c, cpu, rt, &x1, &w1, &t1) && t1)
                set_scalar(c, rd, (u32)((s32)vt >> sa), x1 / (float)(1u << sa), w1, gen2(c, cpu, rt, 0));
            else if (rd) clear(c, rd);
            return;
        case 0x20: case 0x21: case 0x22: case 0x23: { /* ADD ADDU SUB SUBU */
            bool sub = (instr & 0x3F) >= 0x22;
            u32 res = sub ? vs - vt : vs + vt;
            if (!rd) return;
            if (rt == 0 || rs == 0) { /* a move */
                unsigned from = rt == 0 ? rs : rt;
                nr_pgxp_reg *s = reg_shadow(c, cpu, from);
                if (s && !(sub && from == rt)) { c->reg[rd] = *s; c->reg[rd].val = res; }
                else clear(c, rd);
                return;
            }
            {
                nr_pgxp_reg *a = reg_shadow(c, cpu, rs), *b = reg_shadow(c, cpu, rt);
                /* The size of a puff or of the glow of a lamp is kept as two
                 * halves, and some vertex may lie on that pixel. Beside the
                 * middle, projected just now, it is a number: the difference
                 * of two vertices would leave the corner without a depth. */
                if (a && b && a->just != b->just) { if (a->just) { clear(c, rt); b = NULL; } else { clear(c, rs); a = NULL; } }
                if ((a && a->kind == SH_PACKED) || (b && b->kind == SH_PACKED)) {
                    /* vertex +- offset keeps the depth; a difference of two
                     * vertices is not a vertex */
                    if (halves(c, cpu, rs, &x1, &y1, &w1, &t1) && halves(c, cpu, rt, &x2, &y2, &w2, &t2) && (t1 || t2))
                        set_packed(c, rd, res, sub ? x1 - x2 : x1 + x2, sub ? y1 - y2 : y1 + y2,
                                   sub ? (t2 ? 0.0f : w1) : depth2(w1, w2), gen2(c, cpu, rs, rt));
                    else clear(c, rd);
                } else if (a || b) {
                    if (scalar(c, cpu, rs, &x1, &w1, &t1) && scalar(c, cpu, rt, &x2, &w2, &t2))
                        set_scalar(c, rd, res, sub ? x1 - x2 : x1 + x2, sub ? (t2 ? 0.0f : w1) : depth2(w1, w2), gen2(c, cpu, rs, rt));
                    else clear(c, rd);
                } else clear(c, rd);
            }
            return;
        }
        case 0x25: { /* OR: moves and packing (y << 16) | (x & 0xFFFF) */
            u32 res = vs | vt;
            if (!rd) return;
            if (rt == 0 || rs == 0) {
                unsigned from = rt == 0 ? rs : rt;
                nr_pgxp_reg *s = reg_shadow(c, cpu, from);
                if (s) { c->reg[rd] = *s; c->reg[rd].val = res; } else clear(c, rd);
                return;
            }
            if (halves(c, cpu, rs, &x1, &y1, &w1, &t1) && halves(c, cpu, rt, &x2, &y2, &w2, &t2) && (t1 || t2)) {
                float x = (vs & 0xFFFFu) == 0 ? x2 : (vt & 0xFFFFu) == 0 ? x1 : 1e30f;
                float y = (vs >> 16) == 0 ? y2 : (vt >> 16) == 0 ? y1 : 1e30f;
                if (x < 1e29f && y < 1e29f) { set_packed(c, rd, res, x, y, depth2(w1, w2), gen2(c, cpu, rs, rt)); return; }
            }
            clear(c, rd);
            return;
        }
        case 0x24: /* AND */
        case 0x26: case 0x27: case 0x2A: case 0x2B: /* XOR NOR SLT SLTU */
        case 0x04: case 0x06: case 0x07: case 0x09: case 0x10: case 0x12: /* SLLV SRLV SRAV JALR MFHI MFLO */
            if (rd) clear(c, rd);
            return;
        default:
            return;
        }
    case 0x09: case 0x08: /* ADDIU ADDI */
        if (!rt) return;
        if (scalar(c, cpu, rs, &x1, &w1, &t1) && t1) set_scalar(c, rt, vs + simm, x1 + (float)(s32)simm, w1, gen2(c, cpu, rs, 0));
        else if (halves(c, cpu, rs, &x1, &y1, &w1, &t1) && t1 && rs) {
            /* a packed vertex moved by an offset that does not carry into y */
            u32 res = vs + simm;
            if (hi16s(res) == hi16s(vs)) set_packed(c, rt, res, x1 + (float)(s32)simm, y1, w1, gen2(c, cpu, rs, 0));
            else clear(c, rt);
        } else clear(c, rt);
        return;
    case 0x0C: /* ANDI: x & 0xFFFF keeps the low half for packing */
        if (!rt) return;
        if (imm == 0xFFFFu && scalar(c, cpu, rs, &x1, &w1, &t1) && t1) set_scalar(c, rt, vs & 0xFFFFu, x1, w1, gen2(c, cpu, rs, 0));
        else if (imm == 0xFFFFu && halves(c, cpu, rs, &x1, &y1, &w1, &t1) && t1) set_scalar(c, rt, vs & 0xFFFFu, x1, w1, gen2(c, cpu, rs, 0));
        else clear(c, rt);
        return;
    case 0x23: { /* LW */
        nr_pgxp_vtx v;
        u32 word, a = vs + simm;
        if (!rt) return;
        if (!(a & 3) && load_vertex(p, c, a, false, &word, &v)) set_loaded(c, rt, word, &v);
        else clear(c, rt);
        return;
    }
    case 0x21: case 0x25: { /* LH LHU: one coordinate of a vertex */
        nr_pgxp_vtx v;
        u32 word, a = vs + simm, val;
        if (!rt) return;
        if (!(a & 1) && load_vertex(p, c, a, true, &word, &v)) {
            u32 half = (a >> 1) & 1;
            s32 sv = half ? hi16s(word) : lo16s(word);
            val = op == 0x21 ? (u32)sv : (u32)(sv & 0xFFFF);
            if (op == 0x21 || sv >= 0) { set_scalar(c, rt, val, half ? v.y : v.x, v.w, c->e[v.at].gen); return; }
        }
        clear(c, rt);
        return;
    }
    case 0x2B: { /* SW: a derived vertex becomes a cache entry */
        nr_pgxp_reg *s = reg_shadow(c, cpu, rt);
        if (s && s->kind == SH_PACKED && s->derived && s->w > 0.0f) { nr_pgxp_store_gen(c, vt, s->x, s->y, s->w, s->gen); c->derived++; }
        return;
    }
    case 0x29: { /* SH: one coordinate */
        nr_pgxp_reg *s = reg_shadow(c, cpu, rt);
        u32 a = vs + simm;
        if (s && s->kind == SH_SCALAR && !(a & 1)) store_half(c, a, vt, s->x, s->w, s->gen);
        else if (!(a & 1)) { /* an exact integer half */
            float iv = (float)lo16s(vt);
            store_half(c, a, vt, iv, 0.0f, 0);
        }
        return;
    }
    case 0x12: /* COP2 */
        if (rs == 0x00 && rt && rd >= 12 && rd <= 15) {
            /* MFC2 SXY: a projected vertex */
            nr_pgxp_vtx v;
            u32 word = gte_read_data(&p->gte, (int)(rd == 15 ? 14 : rd));
            if (!small_number(word) && nr_pgxp_read(c, word, &v)) set_loaded(c, rt, word, &v);
            else clear(c, rt);
        } else if ((rs == 0x00 || rs == 0x02) && rt) clear(c, rt);
        return;
    default:
        return;
    }
}

void pgxp_cpu_reset(nr_pgxp *c)
{
    memset(c->reg, 0, sizeof(c->reg));
    memset(c->half, 0, sizeof(c->half));
}
