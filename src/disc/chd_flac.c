/* FLAC frame decoder for the CD audio of CHD images (see chd_codec.h),
 * written from the FLAC format (RFC 9639). Only what CD audio needs is
 * accepted: 2 channels of up to 24-bit samples, any block size, CONSTANT,
 * VERBATIM, FIXED and LPC subframes, Rice partitions. The frame CRCs are not
 * checked: the CHD hunk carries its own checksum. */
#include "chd_codec.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    const u8 *in;
    size_t len, pos;    /* pos = next byte to load */
    u64 acc;
    int bits;           /* valid bits in acc (most significant first) */
    bool bad;
} bitrd;

static u32 rd(bitrd *b, int n)
{
    u32 v;
    if (n == 0) return 0;
    while (b->bits < n) {
        u8 next = 0;
        if (b->pos < b->len) next = b->in[b->pos];
        else b->bad = true;
        b->pos++;
        b->acc = (b->acc << 8) | next;
        b->bits += 8;
    }
    v = (u32)((b->acc >> (b->bits - n)) & ((n == 32) ? 0xFFFFFFFFull : ((1ull << n) - 1)));
    b->bits -= n;
    return v;
}

static s32 rd_signed(bitrd *b, int n)
{
    u32 v;
    if (n == 0) return 0;
    v = rd(b, n);
    if (n < 32 && (v & (1u << (n - 1)))) return (s32)(v | ~((1u << n) - 1));
    return (s32)v;
}

static void align_byte(bitrd *b) { b->bits &= ~7; }

static size_t byte_pos(const bitrd *b) { return b->pos - (size_t)(b->bits >> 3); }

static s32 rice(bitrd *b, int k)
{
    u32 q = 0, v;
    while (!b->bad && rd(b, 1) == 0) {
        if (++q > (1u << 20)) { b->bad = true; return 0; }
    }
    v = (q << k) | rd(b, k);
    return (v & 1) ? -(s32)(v >> 1) - 1 : (s32)(v >> 1);
}

static bool residual(bitrd *b, s32 *out, int block, int order)
{
    int method = (int)rd(b, 2), pbits, escape, porder, parts, p, i = order;
    if (method > 1) return false;
    pbits = method ? 5 : 4;
    escape = method ? 31 : 15;
    porder = (int)rd(b, 4);
    parts = 1 << porder;
    if ((block >> porder) < order || (block & (parts - 1))) return false;
    for (p = 0; p < parts; p++) {
        int n = (block >> porder) - (p == 0 ? order : 0), k = (int)rd(b, pbits), j;
        if (k == escape) {
            int raw = (int)rd(b, 5);
            for (j = 0; j < n; j++) out[i++] = rd_signed(b, raw);
        } else {
            for (j = 0; j < n; j++) out[i++] = rice(b, k);
        }
        if (b->bad) return false;
    }
    return true;
}

static bool subframe(bitrd *b, s32 *out, int block, int bps)
{
    int type, wasted = 0, i;
    if (rd(b, 1) != 0) return false;   /* zero padding bit */
    type = (int)rd(b, 6);
    if (rd(b, 1)) {
        wasted = 1;
        while (!b->bad && rd(b, 1) == 0) wasted++;
    }
    bps -= wasted;
    if (bps <= 0 || bps > 32) return false;
    if (type == 0) {
        s32 v = rd_signed(b, bps);
        for (i = 0; i < block; i++) out[i] = v;
    } else if (type == 1) {
        for (i = 0; i < block; i++) out[i] = rd_signed(b, bps);
    } else if (type >= 8 && type <= 12) {
        int order = type - 8;
        if (order > block) return false;
        for (i = 0; i < order; i++) out[i] = rd_signed(b, bps);
        if (!residual(b, out, block, order)) return false;
        /* fixed predictors: differences of order 1..4 */
        for (i = order; i < block; i++) {
            switch (order) {
            case 1: out[i] += out[i - 1]; break;
            case 2: out[i] += 2 * out[i - 1] - out[i - 2]; break;
            case 3: out[i] += 3 * out[i - 1] - 3 * out[i - 2] + out[i - 3]; break;
            case 4: out[i] += 4 * out[i - 1] - 6 * out[i - 2] + 4 * out[i - 3] - out[i - 4]; break;
            default: break;
            }
        }
    } else if (type >= 32) {
        int order = type - 31, prec, shift, j;
        s32 coef[32];
        if (order > block) return false;
        for (i = 0; i < order; i++) out[i] = rd_signed(b, bps);
        prec = (int)rd(b, 4) + 1;
        if (prec == 16) return false;   /* reserved */
        shift = rd_signed(b, 5);
        if (shift < 0) return false;
        for (i = 0; i < order; i++) coef[i] = rd_signed(b, prec);
        if (!residual(b, out, block, order)) return false;
        for (i = order; i < block; i++) {
            s64 sum = 0;
            for (j = 0; j < order; j++) sum += (s64)coef[j] * out[i - 1 - j];
            out[i] += (s32)(sum >> shift);
        }
    } else {
        return false;
    }
    if (wasted) for (i = 0; i < block; i++) out[i] = (s32)((u32)out[i] << wasted);
    return !b->bad;
}

/* one frame into l/r (each at least 65536 samples); returns the block size, 0 on error */
static int frame(bitrd *b, s32 *l, s32 *r)
{
    int bs_code, sr_code, chan, ss_code, block, bps, i;
    u32 first;
    if (rd(b, 14) != 0x3FFE) return 0;
    rd(b, 1);          /* reserved */
    rd(b, 1);          /* blocking strategy */
    bs_code = (int)rd(b, 4);
    sr_code = (int)rd(b, 4);
    chan = (int)rd(b, 4);
    ss_code = (int)rd(b, 3);
    rd(b, 1);
    /* frame or sample number, UTF-8 style: skip the continuation bytes */
    first = rd(b, 8);
    if (first & 0x80) {
        int extra = 0;
        u32 mask = 0x40;
        while ((first & mask) && extra < 7) { extra++; mask >>= 1; }
        for (i = 0; i < extra; i++) rd(b, 8);
    }
    if (bs_code == 0) return 0;
    else if (bs_code == 1) block = 192;
    else if (bs_code <= 5) block = 576 << (bs_code - 2);
    else if (bs_code == 6) block = (int)rd(b, 8) + 1;
    else if (bs_code == 7) block = (int)rd(b, 16) + 1;
    else block = 256 << (bs_code - 8);
    if (sr_code == 12) rd(b, 8);
    else if (sr_code == 13 || sr_code == 14) rd(b, 16);
    else if (sr_code == 15) return 0;
    switch (ss_code) {
    case 0: bps = 16; break;   /* from the stream header, which CHD omits: CD audio */
    case 1: bps = 8; break;
    case 2: bps = 12; break;
    case 4: bps = 16; break;
    case 5: bps = 20; break;
    case 6: bps = 24; break;
    default: return 0;
    }
    rd(b, 8);   /* header CRC-8 */
    if (b->bad || block > 65536) return 0;
    if (chan == 1) {
        if (!subframe(b, l, block, bps) || !subframe(b, r, block, bps)) return 0;
    } else if (chan == 8) {          /* left + side */
        if (!subframe(b, l, block, bps) || !subframe(b, r, block, bps + 1)) return 0;
        for (i = 0; i < block; i++) r[i] = l[i] - r[i];
    } else if (chan == 9) {          /* side + right */
        if (!subframe(b, l, block, bps + 1) || !subframe(b, r, block, bps)) return 0;
        for (i = 0; i < block; i++) l[i] += r[i];
    } else if (chan == 10) {         /* mid + side */
        if (!subframe(b, l, block, bps) || !subframe(b, r, block, bps + 1)) return 0;
        for (i = 0; i < block; i++) {
            s32 side = r[i], mid = (s32)(((u32)l[i] << 1) | (u32)(side & 1));
            l[i] = (mid + side) >> 1;
            r[i] = (mid - side) >> 1;
        }
    } else {
        return 0;                    /* CD audio is stereo */
    }
    align_byte(b);
    rd(b, 16);  /* frame CRC-16 */
    return b->bad ? 0 : block;
}

bool nr_flac_decode_be16(const u8 *src, size_t src_len, u8 *dst, size_t dst_len, size_t *used)
{
    bitrd b;
    s32 *l, *r;
    size_t out = 0;
    bool ok = true;
    if (used) *used = 0;
    l = (s32 *)malloc(sizeof(s32) * 65536 * 2);
    if (!l) return false;
    r = l + 65536;
    memset(&b, 0, sizeof(b));
    b.in = src; b.len = src_len;
    while (out < dst_len) {
        int n = frame(&b, l, r), i;
        if (n <= 0) { ok = false; break; }
        for (i = 0; i < n && out < dst_len; i++) {
            u16 a = (u16)(s16)l[i], c = (u16)(s16)r[i];
            dst[out++] = (u8)(a >> 8);
            if (out < dst_len) dst[out++] = (u8)a;
            if (out < dst_len) dst[out++] = (u8)(c >> 8);
            if (out < dst_len) dst[out++] = (u8)c;
        }
    }
    if (used) *used = byte_pos(&b);
    free(l);
    return ok;
}
