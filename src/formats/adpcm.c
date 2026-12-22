/* SPU-ADPCM block decoder (same algorithm as the SPU voices, without pitch
 * interpolation), used to decode EA audio streams natively; encoder, WAV
 * reader and resampler used by the audio packs of mods (docs/MODS.md). */
#include "formats.h"

#include <stdlib.h>
#include <string.h>

static const s32 k_pos[5] = { 0, 60, 115, 98, 122 };
static const s32 k_neg[5] = { 0, 0, -52, -55, -60 };

u8 nr_adpcm_decode_block(const u8 *blk, bool has_flags, nr_adpcm_state *st, s16 out[28])
{
    int shift = blk[0] & 0xF, filter = (blk[0] >> 4) & 7, i;
    const u8 *d = blk + (has_flags ? 2 : 1);
    u8 flags = has_flags ? blk[1] : 0;
    if (shift > 12) shift = 9;
    if (filter > 4) filter = 4;
    for (i = 0; i < 28; i++) {
        s32 nib = (d[i / 2] >> ((i & 1) * 4)) & 0xF;
        s32 s = ((s32)(s16)(nib << 12)) >> shift;
        s += (st->h1 * k_pos[filter] + st->h2 * k_neg[filter]) >> 6;
        if (s > 32767) s = 32767;
        if (s < -32768) s = -32768;
        st->h2 = st->h1;
        st->h1 = s;
        out[i] = (s16)s;
    }
    return flags;
}

/* Encoder: for each of the five predictors and thirteen shifts the block is
 * quantised against the decoder's own reconstruction (so errors do not
 * accumulate); the pair with the smallest squared error is kept. */
void nr_adpcm_encode_block(const s16 in[28], u8 flags, nr_adpcm_state *st, u8 out[16])
{
    u8 best[16] = { 0 };
    s64 best_err = -1;
    nr_adpcm_state best_st = *st;
    int filter, shift, i;
    for (filter = 0; filter < 5; filter++) {
        for (shift = 0; shift <= 12; shift++) {
            u8 blk[16];
            nr_adpcm_state s = *st;
            s64 err = 0;
            memset(blk, 0, sizeof(blk));
            blk[0] = (u8)((filter << 4) | shift);
            blk[1] = flags;
            for (i = 0; i < 28; i++) {
                s32 pred = (s.h1 * k_pos[filter] + s.h2 * k_neg[filter]) >> 6, want = in[i], nib, rec;
                /* nibble = round((want - pred) * 2^shift / 4096), within -8..7 */
                s64 scaled = (s64)(want - pred) * ((s64)1 << shift);
                nib = (s32)((scaled + (scaled >= 0 ? 2048 : -2048)) / 4096);
                if (nib > 7) nib = 7;
                if (nib < -8) nib = -8;
                rec = (((s32)(s16)(u16)((u32)(nib & 0xF) << 12)) >> shift) + pred;
                if (rec > 32767) rec = 32767;
                if (rec < -32768) rec = -32768;
                err += (s64)(rec - want) * (rec - want);
                blk[2 + i / 2] |= (u8)((nib & 0xF) << ((i & 1) * 4));
                s.h2 = s.h1;
                s.h1 = rec;
            }
            if (best_err < 0 || err < best_err) { best_err = err; memcpy(best, blk, 16); best_st = s; }
        }
    }
    memcpy(out, best, 16);
    *st = best_st;
}

/* RIFF WAVE, PCM 8/16-bit, 1 or 2 channels */
s16 *nr_wav_read(const u8 *d, size_t n, int *channels, int *rate, u32 *frames)
{
    size_t off = 12;
    int ch = 0, bits = 0, fmt = 0;
    u32 sr = 0, i;
    if (n < 12 || memcmp(d, "RIFF", 4) != 0 || memcmp(d + 8, "WAVE", 4) != 0) return NULL;
    while (off + 8 <= n) {
        u32 sz = nr_rd32(d + off + 4);
        const u8 *p = d + off + 8;
        if (sz > n - off - 8) sz = (u32)(n - off - 8);
        if (memcmp(d + off, "fmt ", 4) == 0 && sz >= 16) {
            fmt = nr_rd16(p); ch = nr_rd16(p + 2); sr = nr_rd32(p + 4); bits = nr_rd16(p + 14);
            if (fmt == 0xFFFE && sz >= 26) fmt = nr_rd16(p + 24);   /* WAVE_FORMAT_EXTENSIBLE: sub-format */
        } else if (memcmp(d + off, "data", 4) == 0) {
            u32 bps = (u32)bits / 8, count;
            s16 *pcm;
            if (fmt != 1 || (ch != 1 && ch != 2) || (bits != 8 && bits != 16) || sr < 1000 || sr > 192000) return NULL;
            count = sz / (bps * (u32)ch);
            if (count == 0 || count > 50u * 1000u * 1000u) return NULL;
            pcm = (s16 *)malloc((size_t)count * (size_t)ch * sizeof(s16));
            if (!pcm) return NULL;
            for (i = 0; i < count * (u32)ch; i++)
                pcm[i] = bits == 16 ? (s16)nr_rd16(p + (size_t)i * 2) : (s16)(((int)p[i] - 128) * 256);
            *channels = ch; *rate = (int)sr; *frames = count;
            return pcm;
        }
        off += 8 + (size_t)sz + (sz & 1);
    }
    return NULL;
}

void nr_resample_fit(const s16 *in, u32 in_frames, int channels, int ch, s16 *out, u32 out_frames)
{
    u32 i;
    int c = ch < channels ? ch : 0;
    for (i = 0; i < out_frames; i++) {
        /* linear interpolation across the whole input */
        u64 pos = in_frames > 1 && out_frames > 1 ? (u64)i * (u64)(in_frames - 1) * 65536u / (out_frames - 1) : 0;
        u32 a = (u32)(pos >> 16), b = a + 1 < in_frames ? a + 1 : a;
        s32 f = (s32)(pos & 0xFFFF);
        s32 sa = in[(size_t)a * (size_t)channels + (size_t)c], sb = in[(size_t)b * (size_t)channels + (size_t)c];
        out[i] = (s16)(sa + (s32)(((s64)(sb - sa) * f) >> 16));
    }
}
