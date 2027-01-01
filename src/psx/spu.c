/* Sound Processing Unit. Reference: psx-spx "Sound Processing Unit (SPU)".
 * Implemented: 24 ADPCM voices with 4-point gaussian interpolation, ADSR and
 * volume sweep envelopes, pitch modulation, noise, ENDX, key on/off, SPU IRQ,
 * manual/DMA RAM transfers, capture buffers and the reverb unit, which runs
 * at 22.05 kHz between the 39-tap FIR filters that halve its input rate and
 * double its output rate. */
#include "psx.h"

#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#define SPU_SAMPLE_CYCLES 768u   /* 33868800 / 44100 */
#define SPU_BATCH 32u

static const s16 k_gauss[512] = {
    -1, -1, -1, -1, -1, -1, -1, -1,
    -1, -1, -1, -1, -1, -1, -1, -1,
    0, 0, 0, 0, 0, 0, 0, 1,
    1, 1, 1, 2, 2, 2, 3, 3,
    3, 4, 4, 5, 5, 6, 7, 7,
    8, 9, 9, 10, 11, 12, 13, 14,
    15, 16, 17, 18, 19, 21, 22, 24,
    25, 27, 28, 30, 32, 33, 35, 37,
    39, 41, 44, 46, 48, 51, 53, 56,
    58, 61, 64, 67, 70, 73, 77, 80,
    84, 87, 91, 95, 99, 103, 107, 111,
    116, 120, 125, 130, 135, 140, 145, 150,
    156, 161, 167, 173, 179, 186, 192, 199,
    205, 212, 219, 227, 234, 242, 250, 257,
    266, 274, 283, 291, 300, 309, 319, 328,
    338, 348, 358, 369, 379, 390, 401, 412,
    424, 436, 448, 460, 473, 485, 498, 512,
    525, 539, 553, 567, 582, 597, 612, 627,
    643, 659, 675, 692, 708, 726, 743, 761,
    779, 797, 816, 835, 854, 874, 894, 914,
    935, 956, 977, 999, 1020, 1043, 1066, 1089,
    1112, 1136, 1160, 1184, 1209, 1234, 1260, 1286,
    1312, 1339, 1366, 1394, 1422, 1450, 1479, 1508,
    1537, 1567, 1598, 1628, 1660, 1691, 1723, 1756,
    1789, 1822, 1856, 1890, 1924, 1959, 1995, 2031,
    2067, 2104, 2141, 2179, 2217, 2256, 2295, 2334,
    2374, 2415, 2456, 2497, 2539, 2582, 2624, 2668,
    2712, 2756, 2801, 2846, 2892, 2938, 2985, 3032,
    3079, 3128, 3176, 3225, 3275, 3325, 3376, 3427,
    3479, 3531, 3584, 3637, 3691, 3745, 3799, 3855,
    3910, 3967, 4023, 4081, 4138, 4197, 4255, 4315,
    4374, 4435, 4495, 4557, 4619, 4681, 4744, 4807,
    4871, 4935, 5000, 5065, 5131, 5197, 5264, 5332,
    5399, 5468, 5536, 5606, 5676, 5746, 5817, 5888,
    5959, 6032, 6104, 6177, 6251, 6325, 6400, 6475,
    6550, 6626, 6702, 6779, 6856, 6934, 7012, 7091,
    7170, 7249, 7329, 7409, 7490, 7571, 7653, 7735,
    7817, 7900, 7983, 8066, 8150, 8234, 8319, 8404,
    8489, 8575, 8661, 8748, 8834, 8922, 9009, 9097,
    9185, 9273, 9362, 9451, 9541, 9630, 9720, 9811,
    9901, 9992, 10083, 10174, 10266, 10358, 10450, 10542,
    10635, 10727, 10820, 10913, 11007, 11100, 11194, 11288,
    11382, 11476, 11571, 11665, 11760, 11855, 11950, 12045,
    12140, 12236, 12331, 12427, 12522, 12618, 12714, 12809,
    12905, 13001, 13097, 13193, 13289, 13385, 13481, 13577,
    13673, 13769, 13865, 13961, 14056, 14152, 14248, 14343,
    14439, 14534, 14630, 14725, 14820, 14915, 15010, 15104,
    15199, 15293, 15387, 15481, 15575, 15669, 15762, 15855,
    15948, 16041, 16133, 16226, 16317, 16409, 16500, 16592,
    16682, 16773, 16863, 16953, 17042, 17131, 17220, 17308,
    17396, 17484, 17571, 17658, 17744, 17830, 17916, 18001,
    18086, 18170, 18254, 18337, 18420, 18502, 18584, 18665,
    18746, 18826, 18905, 18985, 19063, 19141, 19219, 19295,
    19372, 19447, 19522, 19597, 19671, 19744, 19816, 19888,
    19959, 20030, 20100, 20169, 20238, 20306, 20373, 20439,
    20505, 20570, 20634, 20698, 20760, 20822, 20884, 20944,
    21004, 21063, 21121, 21178, 21235, 21290, 21345, 21399,
    21452, 21505, 21556, 21607, 21657, 21706, 21754, 21801,
    21848, 21893, 21938, 21982, 22025, 22066, 22107, 22148,
    22187, 22225, 22262, 22299, 22334, 22369, 22402, 22435,
    22467, 22498, 22527, 22556, 22584, 22611, 22637, 22662,
    22686, 22709, 22731, 22752, 22772, 22791, 22809, 22826,
    22842, 22857, 22872, 22885, 22897, 22908, 22918, 22927,
    22935, 22942, 22948, 22953, 22957, 22960, 22962, 22963,
};

static const s32 k_pos[5] = { 0, 60, 115, 98, 122 };
static const s32 k_neg[5] = { 0, 0, -52, -55, -60 };

/* Extra per-voice state kept outside psx.h (envelope internals). */
typedef struct {
    s32 counter;
    u8 rate;          /* (shift<<2)|step */
    bool exp, dec, phase_neg, never;
} env_state;

typedef struct {
    env_state adsr;
    env_state sweep[2];
    s16 vol_cur[2];
    u8 block_flags;
    s16 hist4[4];     /* last 3 samples of previous block + pad */
    s16 out;          /* last output (for pitch modulation, after ADSR) */
} voice_ext;

typedef struct {
    voice_ext v[24];
    env_state main_sweep[2];
    s16 main_cur[2];
    u64 last_sync;
    u32 pmon, non, eon;
    u32 rev[32];     /* reverb registers 1DC0..1DFE */
    u32 reverb_base;
    s16 rev_in[2][2 * 39];  /* reverb input at 44.1 kHz, last 39 (stored twice) */
    s16 rev_out[2][2 * 39]; /* reverb output, with a zero between its samples */
    u32 rev_pos;            /* write position in both, 0..38 */
    int rev_toggle;
} spu_ext;

/* replacement of a voice's sound by an asset pack (not part of snapshots) */
typedef struct {
    const s16 *pcm;
    u32 len;            /* replacement samples */
    u32 start;          /* byte address where the original sample starts */
    u32 orig;           /* original samples (28 per block) */
} voice_rep;

/* output path for the host's audio processing (not part of snapshots, never
 * read back by the emulation): voices the host places in the world come out
 * one by one, the rest as a stereo "bed" */
typedef struct {
    bool on;
    int interp;         /* NR_SPU_INTERP_* (output only; the emulation keeps the Gaussian) */
    u32 mask;           /* voices delivered apart */
    s32 rev_gain;       /* Q15: share of the SPU reverb in the bed */
    s32 rl[24], rr[24]; /* this sample's share of the bed, per voice */
    s16 gvl[24], gvr[24]; /* volumes of the cached level below */
    float g[24];        /* power of the two volumes, per voice */
    nr_spu_frame *ring;
    u32 cap, w, r;
} spu_render;

typedef struct {
    spu_ext x;          /* saved in snapshots (spu_state_ext) */
    voice_rep rep[24];
    spu_render rend;
    u8 tmp[128 * 1024];
} spu_mem;

static spu_ext *X(psx *p) { return &((spu_mem *)p->spu.ext)->x; }
static voice_rep *REP(psx *p, int vi) { return &((spu_mem *)p->spu.ext)->rep[vi]; }
static spu_render *RND(psx *p) { return &((spu_mem *)p->spu.ext)->rend; }

void spu_state_ext(psx *p, void **ptr, size_t *size) { *ptr = X(p); *size = sizeof(spu_ext); }

static bool env_valid(const env_state *e) { return (e->rate >> 2) <= 31; }

bool spu_state_ext_valid(const void *blob)
{
    spu_ext x;
    int i;
    memcpy(&x, blob, sizeof(x));   /* the snapshot bytes may be unaligned */
    if (x.reverb_base >= 0x80000u) return false;
    if (!env_valid(&x.main_sweep[0]) || !env_valid(&x.main_sweep[1])) return false;
    for (i = 0; i < 24; i++)
        if (!env_valid(&x.v[i].adsr) || !env_valid(&x.v[i].sweep[0]) || !env_valid(&x.v[i].sweep[1])) return false;
    return true;
}

void spu_init(psx *p)
{
    psx_spu *s = &p->spu;
    s->ram = (u8 *)calloc(1, PSX_SPU_RAM_SIZE);
    s->out_cap = 44100; /* 1 second ring */
    s->out = (s16 *)calloc(1, s->out_cap * 4);
    s->ext = calloc(1, sizeof(spu_mem));
}

void spu_free(psx *p)
{
    if (p->spu.ext) free(RND(p)->ring);
    free(p->spu.ram);
    free(p->spu.out);
    free(p->spu.ext);
    p->spu.ext = NULL;
    p->spu.ram = NULL;
    p->spu.out = NULL;
}

static void schedule(psx *p)
{
    psx_schedule_periodic(p, EV_SPU, SPU_SAMPLE_CYCLES * SPU_BATCH);
}

void spu_reset(psx *p)
{
    psx_spu *s = &p->spu;
    spu_ext *x = X(p);
    u8 *ram = s->ram;
    s16 *out = s->out;
    void *ext = s->ext;
    u32 cap = s->out_cap;
    memset(ram, 0, PSX_SPU_RAM_SIZE);
    memset(s, 0, sizeof(*s));
    s->ram = ram; s->out = out; s->out_cap = cap; s->ext = ext;
    memset(x, 0, sizeof(*x));
    memset(((spu_mem *)ext)->rep, 0, sizeof(((spu_mem *)ext)->rep));
    ((spu_mem *)ext)->rend.w = ((spu_mem *)ext)->rend.r = 0;
    x->last_sync = p->cycles;
    schedule(p);
}

/* ------------------------------------------------------------ envelope */

static void env_setup(env_state *e, int shift, int step, bool exp, bool dec, bool phase_neg, bool rate_all_ones)
{
    e->rate = (u8)((shift << 2) | step);
    e->exp = exp; e->dec = dec; e->phase_neg = phase_neg;
    e->never = rate_all_ones;
}

static void env_tick(env_state *e, s32 *level)
{
    int shift = e->rate >> 2, step_val = e->rate & 3;
    s32 step = 7 - step_val;
    s32 inc;
    if (e->never) return;
    if (e->dec ^ e->phase_neg) step = ~step;
    step *= 1 << ((11 - shift) > 0 ? (11 - shift) : 0);
    inc = 0x8000 >> ((shift - 11) > 0 ? (shift - 11) : 0);
    if (e->exp && !e->dec && *level > 0x6000) {
        if (shift < 10) step >>= 2;
        else if (shift >= 11) inc >>= 2;
        else { step >>= 1; inc >>= 1; }
    } else if (e->exp && e->dec) {
        step = (s32)(((s64)step * *level) >> 15);
    }
    if (inc < 1) inc = 1;
    e->counter += inc;
    if (!(e->counter & 0x8000)) return;
    e->counter = 0;
    *level += step;
    if (!e->dec) {
        if (*level > 0x7FFF) *level = 0x7FFF;
        if (*level < -0x8000) *level = -0x8000;
    } else if (e->phase_neg) {
        if (*level < -0x8000) *level = -0x8000;
        if (*level > 0) *level = 0;
    } else if (*level < 0) *level = 0;
}

static void adsr_phase_setup(psx_spu_voice *v, env_state *e)
{
    u32 a1 = v->adsr_lo, a2 = v->adsr_hi;
    switch (v->adsr_phase) {
    case 1: /* attack */
        env_setup(e, (a1 >> 10) & 0x1F, (a1 >> 8) & 3, (a1 >> 15) & 1, false, false, ((a1 >> 8) & 0x7F) == 0x7F);
        break;
    case 2: /* decay */
        env_setup(e, (a1 >> 4) & 0xF, 0, true, true, false, false);
        break;
    case 3: /* sustain */
        env_setup(e, (a2 >> 8) & 0x1F, (a2 >> 6) & 3, (a2 >> 15) & 1, (a2 >> 14) & 1, false, ((a2 >> 6) & 0x7F) == 0x7F);
        break;
    case 4: /* release */
        env_setup(e, a2 & 0x1F, 0, (a2 >> 5) & 1, true, false, (a2 & 0x1F) == 0x1F);
        break;
    default: break;
    }
    e->counter = 0;
}

static void adsr_tick(psx_spu_voice *v, env_state *e)
{
    if (v->adsr_phase == 0) return;
    env_tick(e, &v->adsr_vol);
    switch (v->adsr_phase) {
    case 1:
        if (v->adsr_vol >= 0x7FFF) { v->adsr_phase = 2; adsr_phase_setup(v, e); }
        break;
    case 2: {
        s32 sl = (s32)(((v->adsr_lo & 0xF) + 1) * 0x800);
        if (v->adsr_vol <= sl) { v->adsr_phase = 3; adsr_phase_setup(v, e); }
        break;
    }
    case 4:
        if (v->adsr_vol <= 0) { v->adsr_vol = 0; v->adsr_phase = 0; }
        break;
    default: break;
    }
}

/* Volume register (direct or sweep) */
static s16 vol_tick(env_state *e, s16 *cur, u16 reg)
{
    if (!(reg & 0x8000)) {
        *cur = (s16)((reg & 0x7FFF) << 1);
        return *cur;
    } else {
        s32 lvl = *cur;
        env_tick(e, &lvl);
        if (lvl > 0x7FFF) lvl = 0x7FFF;
        if (lvl < -0x8000) lvl = -0x8000;
        *cur = (s16)lvl;
        return *cur;
    }
}

static void vol_setup(env_state *e, u16 reg)
{
    if (reg & 0x8000)
        env_setup(e, (reg >> 2) & 0x1F, reg & 3, (reg >> 14) & 1, (reg >> 13) & 1, (reg >> 12) & 1, (reg & 0x7F) == 0x7F);
}

/* ------------------------------------------------------------ voices */

static void check_irq(psx *p, u32 addr, u32 len)
{
    psx_spu *s = &p->spu;
    u32 ia = (u32)s->irq_addr * 8;
    if (!(s->ctrl & 0x40) || !(s->ctrl & 0x8000)) return;
    if (ia >= addr && ia < addr + len) {
        if (!(s->stat & 0x40)) {
            s->stat |= 0x40;
            psx_irq(p, IRQ_SPU);
        }
    }
}

static void decode_block(psx *p, int vi)
{
    psx_spu *s = &p->spu;
    psx_spu_voice *v = &s->v[vi];
    voice_ext *vx = &X(p)->v[vi];
    const u8 *b = s->ram + (v->cur_addr & 0x7FFF0);
    int shift = b[0] & 0xF, filter = (b[0] >> 4) & 7, i;
    s32 f0, f1;
    if (shift > 12) shift = 9;
    if (filter > 4) filter = 4;
    f0 = k_pos[filter]; f1 = k_neg[filter];
    check_irq(p, v->cur_addr & 0x7FFF0, 16);
    vx->block_flags = b[1];
    if ((b[1] & 4) && !v->ignore_loop_addr_write) v->repeat = v->cur_addr & 0x7FFF0;
    for (i = 0; i < 28; i++) {
        s32 nib = (b[2 + i / 2] >> ((i & 1) * 4)) & 0xF;
        s32 smp = ((s32)(s16)(nib << 12)) >> shift;
        smp += (v->hist[0] * f0 + v->hist[1] * f1) >> 6;
        if (smp > 0x7FFF) smp = 0x7FFF;
        if (smp < -0x8000) smp = -0x8000;
        v->hist[1] = v->hist[0];
        v->hist[0] = (s16)smp;
        v->samples[i] = (s16)smp;
    }
}

static void key_on(psx *p, int vi)
{
    psx_spu *s = &p->spu;
    psx_spu_voice *v = &s->v[vi];
    voice_ext *vx = &X(p)->v[vi];
    v->cur_addr = (u32)v->start_addr * 8;
    v->repeat = (u32)v->repeat_addr * 8;
    v->ignore_loop_addr_write = false;
    v->counter = 0;
    v->hist[0] = v->hist[1] = 0;
    memset(vx->hist4, 0, sizeof(vx->hist4));
    v->adsr_vol = 0;
    v->adsr_phase = 1;
    adsr_phase_setup(v, &vx->adsr);
    s->endx &= ~(1u << vi);
    v->key_on = true;
    {
        /* asset packs: hand the sample (up to its end block) to the host */
        voice_rep *r = REP(p, vi);
        r->pcm = NULL;
        if (p->host.sound_lookup) {
            u8 *tmp = ((spu_mem *)s->ext)->tmp;
            u32 n = 0, a = v->cur_addr;
            while (n + 16 <= sizeof(((spu_mem *)s->ext)->tmp)) {
                u32 k;
                for (k = 0; k < 16; k++) tmp[n + k] = s->ram[(a + n + k) & 0x7FFFF];
                n += 16;
                if (tmp[n - 15] & 1) break;
            }
            if (n && (tmp[n - 15] & 1)) {
                u32 len = 0;
                const s16 *pcm = p->host.sound_lookup(p->host.user, tmp, n, v->pitch, &len);
                if (pcm && len) { r->pcm = pcm; r->len = len; r->start = a; r->orig = n / 16 * 28; }
            }
        }
    }
    if (nr_log_get_level() >= NR_LOG_TRACE) {
        char hx[40];
        int k;
        for (k = 0; k < 16; k++) snprintf(hx + k * 2, 3, "%02x", s->ram[(v->cur_addr + 16 + (u32)k) & 0x7FFFF]);
        NR_TRACE("spu", "key on v%d addr=%05X pitch=%04X adsr=%04X/%04X vol=%04X/%04X data=%s", vi, v->cur_addr, v->pitch, v->adsr_lo,
                 v->adsr_hi, (u16)v->vol_l, (u16)v->vol_r, hx);
    }
    decode_block(p, vi);
}

static void key_off(psx *p, int vi)
{
    psx_spu_voice *v = &p->spu.v[vi];
    if (v->adsr_phase == 0) return;
    v->adsr_phase = 4;
    adsr_phase_setup(v, &X(p)->v[vi].adsr);
}

static inline s16 clamp16v(s32 v) { return (s16)(v > 0x7FFF ? 0x7FFF : (v < -0x8000 ? -0x8000 : v)); }

/* 4-point cubic Hermite between sm2 and sm1 (the same samples and lag as the
 * Gaussian table), output path only */
static s32 hermite4(s32 sm3, s32 sm2, s32 sm1, s32 sm0, s32 t /*0..255*/)
{
    float f = (float)t / 256.0f;
    float c0 = (float)sm2, c1 = 0.5f * (float)(sm1 - sm3);
    float c2 = (float)sm3 - 2.5f * (float)sm2 + 2.0f * (float)sm1 - 0.5f * (float)sm0;
    float c3 = 0.5f * (float)(sm0 - sm3) + 1.5f * (float)(sm2 - sm1);
    float v = ((c3 * f + c2) * f + c1) * f + c0;
    return v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : (s32)v;
}

static s16 voice_sample(psx *p, int vi, s32 *outl, s32 *outr, s32 *rend)
{
    psx_spu *s = &p->spu;
    spu_ext *x = X(p);
    psx_spu_voice *v = &s->v[vi];
    voice_ext *vx = &x->v[vi];
    s32 smp, i, idx;
    u32 step;
    s32 sm3, sm2, sm1, sm0;

    idx = (s32)(v->counter >> 12);
    /* gather 4 most recent samples */
    sm0 = v->samples[idx];
    sm1 = idx >= 1 ? v->samples[idx - 1] : vx->hist4[2 + idx];
    sm2 = idx >= 2 ? v->samples[idx - 2] : vx->hist4[1 + idx];
    sm3 = idx >= 3 ? v->samples[idx - 3] : vx->hist4[idx];
    i = (s32)((v->counter >> 4) & 0xFF);
    smp = ((k_gauss[0xFF - i] * sm3) >> 15) + ((k_gauss[0x1FF - i] * sm2) >> 15) +
          ((k_gauss[0x100 + i] * sm1) >> 15) + ((k_gauss[i] * sm0) >> 15);
    *rend = RND(p)->on && RND(p)->interp == NR_SPU_INTERP_CUBIC ? hermite4(sm3, sm2, sm1, sm0, i) : smp;
    if (x->non & (1u << vi)) smp = *rend = (s16)s->noise_level;
    else if (REP(p, vi)->pcm) {
        /* replacement: the position of the original sample, in its own
         * samples, mapped onto the replacement (loops follow the original) */
        const voice_rep *r = REP(p, vi);
        u64 pos = ((u64)(((v->cur_addr - r->start) & 0x7FFFF) / 16 * 28) << 12) + v->counter;
        u64 at = r->orig ? pos * r->len / ((u64)r->orig << 12) : 0;
        if (at + 1 < r->len) {
            s32 f = (s32)(((pos * r->len) % ((u64)r->orig << 12)) * 256 / ((u64)r->orig << 12));
            smp = r->pcm[at] + (((r->pcm[at + 1] - r->pcm[at]) * f) >> 8);
        } else {
            smp = at < r->len ? r->pcm[at] : 0;
        }
        *rend = smp;
    }

    if (v->adsr_phase == 0 && v->adsr_vol == 0) smp = *rend = 0;
    else { smp = (smp * v->adsr_vol) >> 15; *rend = (*rend * v->adsr_vol) >> 15; }
    vx->out = (s16)smp;

    {
        s16 vl = vol_tick(&vx->sweep[0], &vx->vol_cur[0], (u16)v->vol_l);
        s16 vr = vol_tick(&vx->sweep[1], &vx->vol_cur[1], (u16)v->vol_r);
        *outl = (smp * vl) >> 15;
        *outr = (smp * vr) >> 15;
        if (RND(p)->on) {
            /* output path: the bed gets the panned sample; a voice delivered
             * apart gets one level, the power of the game's two volumes */
            spu_render *rd = RND(p);
            if (rd->mask & (1u << vi)) {
                if (vl != rd->gvl[vi] || vr != rd->gvr[vi] || rd->g[vi] == 0.0f) {
                    rd->gvl[vi] = vl; rd->gvr[vi] = vr;
                    rd->g[vi] = sqrtf(((float)vl * vl + (float)vr * vr) * 0.5f) / 32768.0f;
                }
                rd->ring[rd->w].v[vi] = clamp16v((s32)((float)*rend * rd->g[vi]));
                *rend = 0;
            } else {
                rd->ring[rd->w].v[vi] = 0;
                rd->rl[vi] = (*rend * vl) >> 15;
                rd->rr[vi] = (*rend * vr) >> 15;
            }
        }
    }

    /* advance pitch counter */
    step = v->pitch;
    if (vi > 0 && (x->pmon & (1u << vi))) {
        s32 f = (s32)x->v[vi - 1].out + 0x8000;
        s32 st = (s32)(s16)step;
        st = (st * f) >> 15;
        step = (u32)st & 0xFFFF;
    }
    if (step > 0x3FFF) step = 0x4000;
    v->counter += step;
    while ((v->counter >> 12) >= 28) {
        v->counter -= 28u << 12;
        /* keep last 3 samples for interpolation across blocks */
        vx->hist4[0] = v->samples[25]; vx->hist4[1] = v->samples[26]; vx->hist4[2] = v->samples[27];
        if (vx->block_flags & 1) {
            s->endx |= 1u << vi;
            v->cur_addr = v->repeat;
            if (!(vx->block_flags & 2) && !(x->non & (1u << vi))) {
                v->adsr_phase = 4;
                adsr_phase_setup(v, &vx->adsr);
                v->adsr_vol = 0;
                v->adsr_phase = 0;
            }
        } else {
            v->cur_addr = (v->cur_addr + 16) & 0x7FFFF;
        }
        decode_block(p, vi);
    }
    adsr_tick(v, &vx->adsr);
    return (s16)smp;
}

/* ------------------------------------------------------------ reverb */

static inline u32 rev_addr(psx *p, u32 rel)
{
    spu_ext *x = X(p);
    u32 base = x->reverb_base;
    u32 a = p->spu.reverb_cur + rel;
    u32 size = 0x80000 - base;
    if (size == 0) return base;
    while (a >= 0x80000) a = base + (a - 0x80000);
    if (a < base) a = base;
    return a & 0x7FFFE;
}

static inline s16 rev_rd(psx *p, u32 rel) { u32 a = rev_addr(p, rel); return (s16)nr_rd16(p->spu.ram + a); }
static inline void rev_wr(psx *p, u32 rel, s32 v)
{
    u32 a = rev_addr(p, rel);
    if (v > 0x7FFF) v = 0x7FFF;
    if (v < -0x8000) v = -0x8000;
    if (p->spu.ctrl & 0x80) nr_wr16(p->spu.ram + a, (u16)v);
    check_irq(p, a, 2);
}

/* The resampling filter of the reverb (psx-spx, "SPU Reverb Formula"): a
 * symmetric half-band low-pass, every other tap zero but the middle one. */
static const s16 k_rev_fir[39] = {
    -1, 0, 2, 0, -10, 0, 35, 0, -103, 0, 266, 0, -616, 0, 1332, 0, -2960, 0, 10246,
    16384,
    10246, 0, -2960, 0, 1332, 0, -616, 0, 266, 0, -103, 0, 35, 0, -10, 0, 2, 0, -1
};

/* the filter over the last 39 samples of a history written at 'pos' */
static s32 rev_fir(const s16 *h, u32 pos)
{
    const s16 *s = h + pos + 1;   /* oldest of the last 39 */
    s32 acc = 0;
    int i;
    for (i = 0; i < 39; i++) acc += k_rev_fir[i] * s[i];
    return acc;
}

static void rev_push(s16 *h, u32 pos, s16 v) { h[pos] = v; h[pos + 39] = v; }

#define RV(i) ((s32)(s16)x->rev[i])
#define RA(i) ((u32)(u16)x->rev[i] * 8u)

static void reverb_step(psx *p, s32 lin, s32 rin, s32 *lout, s32 *rout)
{
    spu_ext *x = X(p);
    /* register indices (offset from 1DC0 / 2) */
    enum { dAPF1 = 0, dAPF2, vIIR, vCOMB1, vCOMB2, vCOMB3, vCOMB4, vWALL, vAPF1, vAPF2,
           mLSAME, mRSAME, mLCOMB1, mRCOMB1, mLCOMB2, mRCOMB2, dLSAME, dRSAME, mLDIFF, mRDIFF,
           mLCOMB3, mRCOMB3, mLCOMB4, mRCOMB4, dLDIFF, dRDIFF, mLAPF1, mRAPF1, mLAPF2, mRAPF2, vLIN, vRIN };
    s32 Lin = (lin * RV(vLIN)) >> 15, Rin = (rin * RV(vRIN)) >> 15;
    s32 l, r;
    if (p->spu.ctrl & 0x80) {
        s32 t;
        t = ((Lin + ((rev_rd(p, RA(dLSAME)) * RV(vWALL)) >> 15) - rev_rd(p, RA(mLSAME) - 2)) * RV(vIIR) >> 15) + rev_rd(p, RA(mLSAME) - 2);
        rev_wr(p, RA(mLSAME), t);
        t = ((Rin + ((rev_rd(p, RA(dRSAME)) * RV(vWALL)) >> 15) - rev_rd(p, RA(mRSAME) - 2)) * RV(vIIR) >> 15) + rev_rd(p, RA(mRSAME) - 2);
        rev_wr(p, RA(mRSAME), t);
        t = ((Lin + ((rev_rd(p, RA(dRDIFF)) * RV(vWALL)) >> 15) - rev_rd(p, RA(mLDIFF) - 2)) * RV(vIIR) >> 15) + rev_rd(p, RA(mLDIFF) - 2);
        rev_wr(p, RA(mLDIFF), t);
        t = ((Rin + ((rev_rd(p, RA(dLDIFF)) * RV(vWALL)) >> 15) - rev_rd(p, RA(mRDIFF) - 2)) * RV(vIIR) >> 15) + rev_rd(p, RA(mRDIFF) - 2);
        rev_wr(p, RA(mRDIFF), t);
    }
    l = ((RV(vCOMB1) * rev_rd(p, RA(mLCOMB1))) >> 15) + ((RV(vCOMB2) * rev_rd(p, RA(mLCOMB2))) >> 15) +
        ((RV(vCOMB3) * rev_rd(p, RA(mLCOMB3))) >> 15) + ((RV(vCOMB4) * rev_rd(p, RA(mLCOMB4))) >> 15);
    r = ((RV(vCOMB1) * rev_rd(p, RA(mRCOMB1))) >> 15) + ((RV(vCOMB2) * rev_rd(p, RA(mRCOMB2))) >> 15) +
        ((RV(vCOMB3) * rev_rd(p, RA(mRCOMB3))) >> 15) + ((RV(vCOMB4) * rev_rd(p, RA(mRCOMB4))) >> 15);
    {
        s32 a = rev_rd(p, RA(mLAPF1) - RA(dAPF1));
        l = l - ((RV(vAPF1) * a) >> 15);
        rev_wr(p, RA(mLAPF1), l);
        l = ((l * RV(vAPF1)) >> 15) + a;
        a = rev_rd(p, RA(mRAPF1) - RA(dAPF1));
        r = r - ((RV(vAPF1) * a) >> 15);
        rev_wr(p, RA(mRAPF1), r);
        r = ((r * RV(vAPF1)) >> 15) + a;
        a = rev_rd(p, RA(mLAPF2) - RA(dAPF2));
        l = l - ((RV(vAPF2) * a) >> 15);
        rev_wr(p, RA(mLAPF2), l);
        l = ((l * RV(vAPF2)) >> 15) + a;
        a = rev_rd(p, RA(mRAPF2) - RA(dAPF2));
        r = r - ((RV(vAPF2) * a) >> 15);
        rev_wr(p, RA(mRAPF2), r);
        r = ((r * RV(vAPF2)) >> 15) + a;
    }
    *lout = (l * p->spu.rev_vol_l) >> 15;
    *rout = (r * p->spu.rev_vol_r) >> 15;
    {
        u32 n = (p->spu.reverb_cur + 2) & 0x7FFFE;
        p->spu.reverb_cur = n < x->reverb_base ? x->reverb_base : n;
    }
}

/* ------------------------------------------------------------ mixing */

static void noise_tick(psx_spu *s)
{
    int shift = (s->ctrl >> 10) & 0xF, step = ((s->ctrl >> 8) & 3) + 4;
    u32 lvl = s->noise_level & 0xFFFF;
    u32 parity = ((lvl >> 15) ^ (lvl >> 12) ^ (lvl >> 11) ^ (lvl >> 10) ^ 1) & 1;
    s->noise_timer -= step;
    if (s->noise_timer < 0) {
        s->noise_level = ((lvl << 1) | parity) & 0xFFFF;
        s->noise_timer += 0x20000 >> shift;
        if (s->noise_timer < 0) s->noise_timer += 0x20000 >> shift;
    }
}

static inline s16 clamp16(s32 v) { return (s16)(v > 0x7FFF ? 0x7FFF : (v < -0x8000 ? -0x8000 : v)); }

/* output path: finish this sample's frame (bed = voices not delivered
 * apart + CD audio + a share of the SPU reverb, with the main volume) */
static void render_finish(psx *p)
{
    psx_spu *s = &p->spu;
    spu_ext *x = X(p);
    spu_render *rd = RND(p);
    nr_spu_frame *f = &rd->ring[rd->w];
    s32 l = 0, r = 0, ml, mr, mm;
    int i;
    for (i = 0; i < 24; i++) {
        if (rd->mask & (1u << i)) continue;
        l += rd->rl[i]; r += rd->rr[i];
        rd->rl[i] = rd->rr[i] = 0;
    }
    if (s->ctrl & 1) { l += (s->cd_l * s->cd_vol_l) >> 15; r += (s->cd_r * s->cd_vol_r) >> 15; }
    l += (s->rev_out_l * rd->rev_gain) >> 15;
    r += (s->rev_out_r * rd->rev_gain) >> 15;
    ml = x->main_cur[0]; mr = x->main_cur[1];
    if (!(s->ctrl & 0x4000) || !(s->ctrl & 0x8000)) ml = mr = 0;
    f->bed[0] = clamp16((clamp16(l) * ml) >> 15);
    f->bed[1] = clamp16((clamp16(r) * mr) >> 15);
    mm = (ml + mr) / 2;
    for (i = 0; i < 24; i++) if (rd->mask & (1u << i)) f->v[i] = clamp16((f->v[i] * mm) >> 15);
    rd->w = (rd->w + 1) % rd->cap;
    if (rd->w == rd->r) rd->r = (rd->r + 1) % rd->cap;
}

static void generate_sample(psx *p)
{
    psx_spu *s = &p->spu;
    spu_ext *x = X(p);
    s32 l = 0, r = 0, rl = 0, rr = 0;
    int i;
    noise_tick(s);
    /* pending key on/off applied at sample boundary */
    if (s->koff_pending) {
        for (i = 0; i < 24; i++) if (s->koff_pending & (1u << i)) key_off(p, i);
        s->koff_pending = 0;
    }
    if (s->kon_pending) {
        for (i = 0; i < 24; i++) if (s->kon_pending & (1u << i)) key_on(p, i);
        s->kon_pending = 0;
    }
    for (i = 0; i < 24; i++) {
        s32 vl, vr, rend;
        s16 raw = voice_sample(p, i, &vl, &vr, &rend);
        l += vl; r += vr;
        if (x->eon & (1u << i)) { rl += vl; rr += vr; }
        if (i == 1 || i == 3) {
            u32 off = (i == 1 ? 0x800u : 0xC00u) + s->capture_pos * 2;
            nr_wr16(s->ram + off, (u16)raw);
        }
    }
    /* CD audio input (CD-DA / XA-ADPCM after the drive's volume matrix):
     * SPUCNT bit 0 mixes it, bit 2 also sends it to the reverb */
    cdrom_audio_pop(p, &s->cd_l, &s->cd_r);
    if (s->ctrl & 1) {
        s32 cl = (s->cd_l * s->cd_vol_l) >> 15, cr = (s->cd_r * s->cd_vol_r) >> 15;
        l += cl; r += cr;
        if (s->ctrl & 4) { rl += cl; rr += cr; }
    }
    /* capture buffers for CD audio */
    nr_wr16(s->ram + s->capture_pos * 2, (u16)s->cd_l);
    nr_wr16(s->ram + 0x400 + s->capture_pos * 2, (u16)s->cd_r);
    check_irq(p, s->capture_pos * 2, 2);
    check_irq(p, 0x400 + s->capture_pos * 2, 2);
    check_irq(p, 0x800 + s->capture_pos * 2, 2);
    check_irq(p, 0xC00 + s->capture_pos * 2, 2);
    s->capture_pos = (s->capture_pos + 1) & 0x1FF;
    if (s->capture_pos & 0x100) s->stat |= 0x800; else s->stat &= ~0x800u;

    /* reverb: the input filtered down to 22.05 kHz, the output filtered back
     * up to 44.1 kHz (a zero between its samples, so twice the gain) */
    x->rev_pos = x->rev_pos == 38 ? 0 : x->rev_pos + 1;
    rev_push(x->rev_in[0], x->rev_pos, clamp16(rl));
    rev_push(x->rev_in[1], x->rev_pos, clamp16(rr));
    {
        s32 ol = 0, or_ = 0;
        if (x->rev_toggle ^= 1)
            reverb_step(p, clamp16(rev_fir(x->rev_in[0], x->rev_pos) >> 15),
                        clamp16(rev_fir(x->rev_in[1], x->rev_pos) >> 15), &ol, &or_);
        rev_push(x->rev_out[0], x->rev_pos, clamp16(ol));
        rev_push(x->rev_out[1], x->rev_pos, clamp16(or_));
    }
    s->rev_out_l = clamp16(rev_fir(x->rev_out[0], x->rev_pos) >> 14);
    s->rev_out_r = clamp16(rev_fir(x->rev_out[1], x->rev_pos) >> 14);
    l += s->rev_out_l; r += s->rev_out_r;

    if (!(s->ctrl & 0x4000)) { l = 0; r = 0; }
    {
        s16 ml = vol_tick(&x->main_sweep[0], &x->main_cur[0], (u16)s->main_vol_l);
        s16 mr = vol_tick(&x->main_sweep[1], &x->main_cur[1], (u16)s->main_vol_r);
        l = (clamp16(l) * ml) >> 15;
        r = (clamp16(r) * mr) >> 15;
    }
    if (!(s->ctrl & 0x8000)) { l = r = 0; }
    s->out[s->out_w * 2] = clamp16(l);
    s->out[s->out_w * 2 + 1] = clamp16(r);
    s->out_w = (s->out_w + 1) % s->out_cap;
    if (s->out_w == s->out_r) s->out_r = (s->out_r + 1) % s->out_cap; /* overrun: drop oldest */
    if (RND(p)->on) render_finish(p);
}

static void sync(psx *p)
{
    spu_ext *x = X(p);
    while (p->cycles - x->last_sync >= SPU_SAMPLE_CYCLES) {
        generate_sample(p);
        x->last_sync += SPU_SAMPLE_CYCLES;
    }
}

void spu_event(psx *p)
{
    sync(p);
    schedule(p);
}

u32 spu_pull_audio(psx *p, s16 *out, u32 n)
{
    psx_spu *s = &p->spu;
    u32 c = 0;
    while (c < n && s->out_r != s->out_w) {
        out[c * 2] = s->out[s->out_r * 2];
        out[c * 2 + 1] = s->out[s->out_r * 2 + 1];
        s->out_r = (s->out_r + 1) % s->out_cap;
        c++;
    }
    return c;
}

bool spu_render_config(psx *p, bool on, int interp, int game_reverb_pct)
{
    spu_render *rd = RND(p);
    if (on && !rd->ring) {
        rd->cap = 44100;
        rd->ring = (nr_spu_frame *)calloc(rd->cap, sizeof(nr_spu_frame));
        if (!rd->ring) return false;
    }
    rd->on = on;
    rd->interp = interp;
    if (game_reverb_pct < 0) game_reverb_pct = 0;
    if (game_reverb_pct > 200) game_reverb_pct = 200;
    rd->rev_gain = game_reverb_pct * 32768 / 100;
    rd->w = rd->r = 0;
    return true;
}

void spu_render_mask(psx *p, u32 mask) { RND(p)->mask = mask & 0xFFFFFFu; }

u32 spu_pull_render(psx *p, nr_spu_frame *out, u32 n)
{
    spu_render *rd = RND(p);
    u32 c = 0;
    if (!rd->on) return 0;
    while (c < n && rd->r != rd->w) {
        out[c++] = rd->ring[rd->r];
        rd->r = (rd->r + 1) % rd->cap;
    }
    return c;
}

u32 spu_audio_available(psx *p)
{
    psx_spu *s = &p->spu;
    return (s->out_w + s->out_cap - s->out_r) % s->out_cap;
}

/* ------------------------------------------------------------ registers */

u16 spu_read(psx *p, u32 addr)
{
    psx_spu *s = &p->spu;
    spu_ext *x = X(p);
    u32 off = addr & 0x3FE;
    sync(p);
    if (off < 0x180) {
        int vi = (int)(off >> 4);
        psx_spu_voice *v = &s->v[vi];
        switch (off & 0xE) {
        case 0x0: return (u16)v->vol_l;
        case 0x2: return (u16)v->vol_r;
        case 0x4: return v->pitch;
        case 0x6: return v->start_addr;
        case 0x8: return v->adsr_lo;
        case 0xA: return v->adsr_hi;
        case 0xC: return (u16)v->adsr_vol;
        case 0xE: return (u16)(v->repeat / 8);
        }
    }
    switch (off) {
    case 0x180: return (u16)s->main_vol_l;
    case 0x182: return (u16)s->main_vol_r;
    case 0x184: return (u16)s->rev_vol_l;
    case 0x186: return (u16)s->rev_vol_r;
    case 0x188: return s->regs[0x188 / 2];
    case 0x18A: return s->regs[0x18A / 2];
    case 0x18C: return s->regs[0x18C / 2];
    case 0x18E: return s->regs[0x18E / 2];
    case 0x190: return (u16)x->pmon;
    case 0x192: return (u16)(x->pmon >> 16);
    case 0x194: return (u16)x->non;
    case 0x196: return (u16)(x->non >> 16);
    case 0x198: return (u16)x->eon;
    case 0x19A: return (u16)(x->eon >> 16);
    case 0x19C: return (u16)s->endx;
    case 0x19E: return (u16)(s->endx >> 16);
    case 0x1A2: return (u16)(x->reverb_base / 8);
    case 0x1A4: return s->irq_addr;
    case 0x1A6: return s->regs[0x1A6 / 2];
    case 0x1AA: return s->ctrl;
    case 0x1AC: return s->regs[0x1AC / 2];
    case 0x1AE: {
        u16 st = (u16)((s->stat & 0x0840) | (s->ctrl & 0x3F));
        u32 mode = (s->ctrl >> 4) & 3;
        if (mode == 2) st |= 0x100 | 0x80;
        if (mode == 3) st |= 0x200 | 0x80;
        return st;
    }
    case 0x1B0: return (u16)s->cd_vol_l;
    case 0x1B2: return (u16)s->cd_vol_r;
    case 0x1B4: return (u16)s->ext_vol_l;
    case 0x1B6: return (u16)s->ext_vol_r;
    case 0x1B8: return (u16)x->main_cur[0];
    case 0x1BA: return (u16)x->main_cur[1];
    default: break;
    }
    if (off >= 0x1C0 && off < 0x200) return (u16)x->rev[(off - 0x1C0) / 2];
    if (off >= 0x200 && off < 0x260) {
        int vi = (int)((off - 0x200) / 4);
        return (u16)x->v[vi].vol_cur[(off & 2) ? 1 : 0];
    }
    return s->regs[off / 2];
}

void spu_write(psx *p, u32 addr, u16 val)
{
    psx_spu *s = &p->spu;
    spu_ext *x = X(p);
    u32 off = addr & 0x3FE;
    int i;
    sync(p);
    s->regs[off / 2] = val;
    if (off < 0x180) {
        int vi = (int)(off >> 4);
        psx_spu_voice *v = &s->v[vi];
        switch (off & 0xE) {
        case 0x0: v->vol_l = (s16)val; vol_setup(&x->v[vi].sweep[0], val); break;
        case 0x2: v->vol_r = (s16)val; vol_setup(&x->v[vi].sweep[1], val); break;
        case 0x4: v->pitch = val; break;
        case 0x6: v->start_addr = val; break;
        case 0x8: v->adsr_lo = val; if (v->adsr_phase) adsr_phase_setup(v, &x->v[vi].adsr); break;
        case 0xA: v->adsr_hi = val; if (v->adsr_phase) adsr_phase_setup(v, &x->v[vi].adsr); break;
        case 0xC: v->adsr_vol = (s16)val; break;
        case 0xE: v->repeat_addr = val; v->repeat = (u32)val * 8; v->ignore_loop_addr_write = true; break;
        }
        return;
    }
    switch (off) {
    case 0x180: s->main_vol_l = (s16)val; vol_setup(&x->main_sweep[0], val); break;
    case 0x182: s->main_vol_r = (s16)val; vol_setup(&x->main_sweep[1], val); break;
    case 0x184: s->rev_vol_l = (s16)val; break;
    case 0x186: s->rev_vol_r = (s16)val; break;
    case 0x188: s->kon_pending |= val; break;
    case 0x18A: s->kon_pending |= (u32)(val & 0xFF) << 16; break;
    case 0x18C: s->koff_pending |= val; break;
    case 0x18E: s->koff_pending |= (u32)(val & 0xFF) << 16; break;
    case 0x190: x->pmon = (x->pmon & 0xFF0000) | (val & 0xFFFE); break;
    case 0x192: x->pmon = (x->pmon & 0xFFFF) | ((u32)(val & 0xFF) << 16); break;
    case 0x194: x->non = (x->non & 0xFF0000) | val; break;
    case 0x196: x->non = (x->non & 0xFFFF) | ((u32)(val & 0xFF) << 16); break;
    case 0x198: x->eon = (x->eon & 0xFF0000) | val; break;
    case 0x19A: x->eon = (x->eon & 0xFFFF) | ((u32)(val & 0xFF) << 16); break;
    case 0x19C: case 0x19E: break; /* ENDX read-only */
    case 0x1A2: x->reverb_base = (u32)val * 8; s->reverb_cur = x->reverb_base; break;
    case 0x1A4: s->irq_addr = val; break;
    case 0x1A6: s->transfer_addr = (u32)val * 8; break;
    case 0x1A8: /* manual write FIFO (written straight to RAM at the transfer address) */
        nr_wr16(s->ram + (s->transfer_addr & 0x7FFFE), val);
        check_irq(p, s->transfer_addr & 0x7FFFE, 2);
        s->transfer_addr = (s->transfer_addr + 2) & 0x7FFFF;
        break;
    case 0x1AA:
        s->ctrl = val;
        if (!(val & 0x40)) s->stat &= ~0x40u; /* IRQ acknowledge */
        break;
    case 0x1AC: break;
    case 0x1B0: s->cd_vol_l = (s16)val; break;
    case 0x1B2: s->cd_vol_r = (s16)val; break;
    case 0x1B4: s->ext_vol_l = (s16)val; break;
    case 0x1B6: s->ext_vol_r = (s16)val; break;
    default:
        if (off >= 0x1C0 && off < 0x200) { x->rev[(off - 0x1C0) / 2] = val; break; }
        if (off >= 0x200 && off < 0x260) {
            i = (int)((off - 0x200) / 4);
            x->v[i].vol_cur[(off & 2) ? 1 : 0] = (s16)val;
        }
        break;
    }
}

void spu_dma_write(psx *p, u32 v)
{
    psx_spu *s = &p->spu;
    u32 a = s->transfer_addr & 0x7FFFE;
    nr_wr16(s->ram + a, (u16)v);
    nr_wr16(s->ram + ((a + 2) & 0x7FFFE), (u16)(v >> 16));
    check_irq(p, a, 4);
    s->transfer_addr = (s->transfer_addr + 4) & 0x7FFFF;
}

u32 spu_dma_read(psx *p)
{
    psx_spu *s = &p->spu;
    u32 a = s->transfer_addr & 0x7FFFE;
    u32 v = nr_rd16(s->ram + a) | ((u32)nr_rd16(s->ram + ((a + 2) & 0x7FFFE)) << 16);
    check_irq(p, a, 4);
    s->transfer_addr = (s->transfer_addr + 4) & 0x7FFFF;
    return v;
}
