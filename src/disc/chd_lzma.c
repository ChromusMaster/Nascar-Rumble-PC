/* LZMA decoder (raw stream, see chd_codec.h), written from the LZMA
 * specification: a binary range coder with adaptive 11-bit probabilities,
 * literals coded with the previous byte as context, matches as (length,
 * distance) with four repeated distances and a 12-state history. */
#include "chd_codec.h"

#include <stdlib.h>
#include <string.h>

#define PROB_BITS 11
#define PROB_INIT (1u << (PROB_BITS - 1))
#define MOVE_BITS 5
#define TOP (1u << 24)
#define STATES 12
#define POS_BITS_MAX 4
#define LEN_TO_POS 4
#define ALIGN_BITS 4
#define END_POS_MODEL 14
#define FULL_DIST (1 << (END_POS_MODEL >> 1))

typedef u16 prob;

typedef struct {
    const u8 *in;
    size_t in_len, in_pos;
    u32 range, code;
    bool bad;
} rc;

typedef struct {
    prob choice, choice2;
    prob low[1 << POS_BITS_MAX][8], mid[1 << POS_BITS_MAX][8], high[256];
} len_coder;

typedef struct {
    prob is_match[STATES][1 << POS_BITS_MAX];
    prob is_rep[STATES], is_rep_g0[STATES], is_rep_g1[STATES], is_rep_g2[STATES];
    prob is_rep0_long[STATES][1 << POS_BITS_MAX];
    prob pos_slot[LEN_TO_POS][64];
    prob pos[1 + FULL_DIST - END_POS_MODEL];
    prob align[1 << ALIGN_BITS];
    len_coder len, rep_len;
} model;

/* past the end the coder reads zeros: the encoder's final flush makes that
 * harmless for a complete stream, and a truncated one is caught by the
 * caller's checksum */
static u8 rc_byte(rc *r)
{
    return r->in_pos < r->in_len ? r->in[r->in_pos++] : 0;
}

static void rc_norm(rc *r)
{
    if (r->range < TOP) { r->range <<= 8; r->code = (r->code << 8) | rc_byte(r); }
}

static u32 rc_bit(rc *r, prob *p)
{
    u32 bound = (r->range >> PROB_BITS) * *p, bit;
    if (r->code < bound) {
        r->range = bound;
        *p = (prob)(*p + (((1u << PROB_BITS) - *p) >> MOVE_BITS));
        bit = 0;
    } else {
        r->range -= bound;
        r->code -= bound;
        *p = (prob)(*p - (*p >> MOVE_BITS));
        bit = 1;
    }
    rc_norm(r);
    return bit;
}

static u32 rc_direct(rc *r, int n)
{
    u32 v = 0;
    while (n--) {
        u32 t;
        r->range >>= 1;
        r->code -= r->range;
        t = 0u - (r->code >> 31);     /* all ones when the subtraction went negative */
        r->code += r->range & t;
        v = (v << 1) + (t + 1);
        rc_norm(r);
    }
    return v;
}

static u32 tree(rc *r, prob *p, int bits)
{
    u32 m = 1;
    int i;
    for (i = 0; i < bits; i++) m = (m << 1) + rc_bit(r, &p[m]);
    return m - (1u << bits);
}

static u32 tree_rev(rc *r, prob *p, int bits)
{
    u32 m = 1, sym = 0;
    int i;
    for (i = 0; i < bits; i++) {
        u32 b = rc_bit(r, &p[m]);
        m = (m << 1) + b;
        sym |= b << i;
    }
    return sym;
}

static u32 len_decode(rc *r, len_coder *l, u32 pos_state)
{
    if (!rc_bit(r, &l->choice)) return tree(r, l->low[pos_state], 3);
    if (!rc_bit(r, &l->choice2)) return 8 + tree(r, l->mid[pos_state], 3);
    return 16 + tree(r, l->high, 8);
}

static void fill(prob *p, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) p[i] = PROB_INIT;
}

bool nr_lzma_decode(const u8 *src, size_t src_len, u8 *dst, size_t dst_len, int lc, int lp, int pb)
{
    model *m;
    prob *lit;
    size_t lit_n, out = 0;
    rc r;
    u32 rep0 = 0, rep1 = 0, rep2 = 0, rep3 = 0, state = 0;
    int i;
    if (lc < 0 || lc > 8 || lp < 0 || lp > 4 || pb < 0 || pb > POS_BITS_MAX || src_len < 5) return false;
    m = (model *)malloc(sizeof(*m));
    lit_n = (size_t)0x300 << (lc + lp);
    lit = (prob *)malloc(lit_n * sizeof(prob));
    if (!m || !lit) { free(m); free(lit); return false; }
    fill((prob *)m, sizeof(*m) / sizeof(prob));
    fill(lit, lit_n);
    memset(&r, 0, sizeof(r));
    r.in = src; r.in_len = src_len; r.range = 0xFFFFFFFFu;
    if (rc_byte(&r) != 0) r.bad = true;   /* the first byte of a range-coded stream is always 0 */
    for (i = 0; i < 4; i++) r.code = (r.code << 8) | rc_byte(&r);
    while (out < dst_len && !r.bad) {
        u32 pos_state = (u32)out & ((1u << pb) - 1), len;
        if (!rc_bit(&r, &m->is_match[state][pos_state])) {
            /* literal: context = position bits and the high bits of the previous byte */
            u32 prev = out ? dst[out - 1] : 0, sym = 1;
            prob *p = lit + (size_t)0x300 * (((out & ((1u << lp) - 1)) << lc) + (prev >> (8 - lc)));
            if (state >= 7) {
                /* after a match: the byte at rep0 guides the first bits */
                u32 match = out > rep0 ? dst[out - rep0 - 1] : 0;
                do {
                    u32 mb = (match >> 7) & 1, b;
                    match <<= 1;
                    b = rc_bit(&r, &p[((1 + mb) << 8) + sym]);
                    sym = (sym << 1) | b;
                    if (mb != b) break;
                } while (sym < 0x100);
            }
            while (sym < 0x100) sym = (sym << 1) | rc_bit(&r, &p[sym]);
            dst[out++] = (u8)sym;
            state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
            continue;
        }
        if (rc_bit(&r, &m->is_rep[state])) {
            if (!rc_bit(&r, &m->is_rep_g0[state])) {
                if (!rc_bit(&r, &m->is_rep0_long[state][pos_state])) {
                    /* short rep: one byte at rep0 */
                    if (out <= rep0) { r.bad = true; break; }
                    state = state < 7 ? 9 : 11;
                    dst[out] = dst[out - rep0 - 1];
                    out++;
                    continue;
                }
            } else {
                u32 d;
                if (!rc_bit(&r, &m->is_rep_g1[state])) {
                    d = rep1;
                } else {
                    if (!rc_bit(&r, &m->is_rep_g2[state])) d = rep2;
                    else { d = rep3; rep3 = rep2; }
                    rep2 = rep1;
                }
                rep1 = rep0;
                rep0 = d;
            }
            len = len_decode(&r, &m->rep_len, pos_state);
            state = state < 7 ? 8 : 11;
        } else {
            u32 slot, lstate;
            rep3 = rep2; rep2 = rep1; rep1 = rep0;
            len = len_decode(&r, &m->len, pos_state);
            state = state < 7 ? 7 : 10;
            lstate = len < LEN_TO_POS ? len : LEN_TO_POS - 1;
            slot = tree(&r, m->pos_slot[lstate], 6);
            if (slot < 4) {
                rep0 = slot;
            } else {
                int direct = (int)(slot >> 1) - 1;
                rep0 = (2 | (slot & 1)) << direct;
                if (slot < END_POS_MODEL) {
                    rep0 += tree_rev(&r, m->pos + rep0 - slot, direct);
                } else {
                    rep0 += rc_direct(&r, direct - ALIGN_BITS) << ALIGN_BITS;
                    rep0 += tree_rev(&r, m->align, ALIGN_BITS);
                }
                if (rep0 == 0xFFFFFFFFu) break;   /* end marker */
            }
        }
        len += 2;
        if (rep0 >= out) { r.bad = true; break; }
        while (len-- && out < dst_len) { dst[out] = dst[out - rep0 - 1]; out++; }
    }
    free(m);
    free(lit);
    return !r.bad && out == dst_len;
}
