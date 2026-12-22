/* DEFLATE decoder (RFC 1951) and zlib wrapper (RFC 1950); see inflate.h.
 *
 * Bits are read least significant first. Huffman codes are canonical: for
 * each code length the decoder keeps how many codes have that length and the
 * symbols sorted by (length, value), and walks the lengths one bit at a time. */
#include "inflate.h"

#include <string.h>

#define MAX_BITS 15
#define MAX_LIT 288
#define MAX_DIST 30

typedef struct {
    const u8 *in;
    size_t in_len, in_pos;
    u32 bit_buf;
    int bit_cnt;
    u8 *out;
    size_t out_cap, out_pos;
    bool bad;
} infl;

typedef struct {
    u16 count[MAX_BITS + 1];   /* codes of each length */
    u16 sym[MAX_LIT];          /* symbols ordered by code */
} huff;

static u32 getbits(infl *s, int n)
{
    u32 v;
    while (s->bit_cnt < n) {
        if (s->in_pos >= s->in_len) { s->bad = true; return 0; }
        s->bit_buf |= (u32)s->in[s->in_pos++] << s->bit_cnt;
        s->bit_cnt += 8;
    }
    v = s->bit_buf & ((n == 32) ? 0xFFFFFFFFu : ((1u << n) - 1u));
    s->bit_buf = n == 32 ? 0 : s->bit_buf >> n;
    s->bit_cnt -= n;
    return v;
}

/* builds the decoding tables; false if the code is over-subscribed */
static bool build(huff *h, const u8 *len, int n)
{
    u16 offs[MAX_BITS + 2];
    int i, left = 1;
    memset(h->count, 0, sizeof(h->count));
    for (i = 0; i < n; i++) h->count[len[i]]++;
    if (h->count[0] == n) return true;   /* empty code: valid (e.g. no distances) */
    for (i = 1; i <= MAX_BITS; i++) {
        left <<= 1;
        left -= h->count[i];
        if (left < 0) return false;
    }
    offs[1] = 0;
    for (i = 1; i < MAX_BITS; i++) offs[i + 1] = (u16)(offs[i] + h->count[i]);
    for (i = 0; i < n; i++) if (len[i]) h->sym[offs[len[i]]++] = (u16)i;
    return true;   /* an incomplete code is allowed (single distance code) */
}

static int decode(infl *s, const huff *h)
{
    int code = 0, first = 0, index = 0, l;
    for (l = 1; l <= MAX_BITS; l++) {
        int count;
        code |= (int)getbits(s, 1);
        if (s->bad) return -1;
        count = h->count[l];
        if (code - first < count) return h->sym[index + (code - first)];
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    s->bad = true;
    return -1;
}

static const u16 k_len_base[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                    35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const u8 k_len_extra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const u16 k_dist_base[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
                                     257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
static const u8 k_dist_extra[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

static bool codes(infl *s, const huff *lit, const huff *dist)
{
    for (;;) {
        int sym = decode(s, lit);
        if (sym < 0) return false;
        if (sym < 256) {
            if (s->out_pos >= s->out_cap) return false;
            s->out[s->out_pos++] = (u8)sym;
        } else if (sym == 256) {
            return true;
        } else {
            size_t len, d;
            sym -= 257;
            if (sym >= 29) return false;
            len = k_len_base[sym] + getbits(s, k_len_extra[sym]);
            sym = decode(s, dist);
            if (sym < 0 || sym >= 30) return false;
            d = k_dist_base[sym] + getbits(s, k_dist_extra[sym]);
            if (s->bad || d > s->out_pos || len > s->out_cap - s->out_pos) return false;
            while (len--) { s->out[s->out_pos] = s->out[s->out_pos - d]; s->out_pos++; }
        }
    }
}

static bool stored(infl *s)
{
    u32 len, nlen;
    s->bit_buf = 0;   /* drop the rest of the current byte */
    s->bit_cnt = 0;
    if (s->in_pos + 4 > s->in_len) return false;
    len = (u32)s->in[s->in_pos] | ((u32)s->in[s->in_pos + 1] << 8);
    nlen = (u32)s->in[s->in_pos + 2] | ((u32)s->in[s->in_pos + 3] << 8);
    s->in_pos += 4;
    if (len != (~nlen & 0xFFFFu)) return false;
    if (len > s->in_len - s->in_pos || len > s->out_cap - s->out_pos) return false;
    memcpy(s->out + s->out_pos, s->in + s->in_pos, len);
    s->in_pos += len;
    s->out_pos += len;
    return true;
}

/* fixed codes (RFC 1951 3.2.6); built per block so that no state is shared
 * between threads */
static bool fixed(infl *s)
{
    huff lit, dist;
    u8 l[MAX_LIT];
    int i;
    for (i = 0; i < 144; i++) l[i] = 8;
    for (; i < 256; i++) l[i] = 9;
    for (; i < 280; i++) l[i] = 7;
    for (; i < MAX_LIT; i++) l[i] = 8;
    build(&lit, l, MAX_LIT);
    for (i = 0; i < MAX_DIST; i++) l[i] = 5;
    build(&dist, l, MAX_DIST);
    return codes(s, &lit, &dist);
}

static bool dynamic(infl *s)
{
    static const u8 order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    u8 len[MAX_LIT + MAX_DIST];
    huff lencode, lit, dist;
    int nlen, ndist, ncode, i = 0;
    nlen = (int)getbits(s, 5) + 257;
    ndist = (int)getbits(s, 5) + 1;
    ncode = (int)getbits(s, 4) + 4;
    if (s->bad || nlen > 286 || ndist > MAX_DIST) return false;
    memset(len, 0, sizeof(len));
    for (i = 0; i < ncode; i++) len[order[i]] = (u8)getbits(s, 3);
    if (s->bad || !build(&lencode, len, 19)) return false;
    i = 0;
    while (i < nlen + ndist) {
        int sym = decode(s, &lencode), rep;
        u8 v = 0;
        if (sym < 0) return false;
        if (sym < 16) { len[i++] = (u8)sym; continue; }
        if (sym == 16) {
            if (i == 0) return false;
            v = len[i - 1];
            rep = 3 + (int)getbits(s, 2);
        } else if (sym == 17) {
            rep = 3 + (int)getbits(s, 3);
        } else {
            rep = 11 + (int)getbits(s, 7);
        }
        if (s->bad || i + rep > nlen + ndist) return false;
        while (rep--) len[i++] = v;
    }
    if (len[256] == 0) return false;   /* no end-of-block code */
    if (!build(&lit, len, nlen) || !build(&dist, len + nlen, ndist)) return false;
    return codes(s, &lit, &dist);
}

bool nr_inflate_raw(const u8 *src, size_t src_len, u8 *dst, size_t dst_cap, size_t *out_len, size_t *in_used)
{
    infl s;
    u32 last;
    memset(&s, 0, sizeof(s));
    s.in = src; s.in_len = src_len; s.out = dst; s.out_cap = dst_cap;
    do {
        u32 type;
        bool ok;
        last = getbits(&s, 1);
        type = getbits(&s, 2);
        if (s.bad) break;
        if (type == 0) ok = stored(&s);
        else if (type == 1) ok = fixed(&s);
        else if (type == 2) ok = dynamic(&s);
        else ok = false;
        if (!ok || s.bad) { s.bad = true; break; }
    } while (!last);
    if (out_len) *out_len = s.out_pos;
    if (in_used) *in_used = s.in_pos;   /* the partly used byte counts as used */
    return !s.bad;
}

bool nr_inflate_zlib(const u8 *src, size_t src_len, u8 *dst, size_t dst_cap, size_t *out_len)
{
    size_t n = 0, used = 0, i;
    u32 a = 1, b = 0, want;
    if (out_len) *out_len = 0;
    if (src_len < 6) return false;
    if ((src[0] & 0x0F) != 8 || ((src[0] << 8) | src[1]) % 31 != 0 || (src[1] & 0x20)) return false;   /* deflate, no dictionary */
    if (!nr_inflate_raw(src + 2, src_len - 2, dst, dst_cap, &n, &used)) return false;
    if (2 + used + 4 > src_len) return false;
    for (i = 0; i < n; i++) { a = (a + dst[i]) % 65521u; b = (b + a) % 65521u; }
    want = nr_rd32be(src + 2 + used);
    if (want != ((b << 16) | a)) return false;
    if (out_len) *out_len = n;
    return true;
}
