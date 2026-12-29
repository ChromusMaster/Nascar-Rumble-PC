/* Audio output processing (see spatial.h). Own implementation:
 *  - placement: constant-power panning (stereo), pairwise vector-base
 *    panning (5.1/7.1) or, on headphones, a structural head model: interaural
 *    time difference (Woodworth's formula) and a head-shadow filter per ear
 *    (the one-pole/one-zero model of Brown and Duda), plus a softer top end
 *    for sounds behind;
 *  - ray tracing (rtscene.h): occlusion from rays between listener and
 *    source, early reflections from rays leaving each source that reach the
 *    listener after one bounce, and a feedback delay network reverb whose
 *    time and level follow how enclosed the listener is;
 *  - a windowed-sinc resampler to the device rate that also absorbs the
 *    drift between the emulated and the device clocks.
 * The game already sets each voice's loudness by distance: that level is
 * kept, only the direction and the acoustics are added.
 * Two listeners (split screen): every voice belongs to one of them, which
 * gives its direction, its rays and how much of it the reverb gets. */
#include "spatial.h"
#include "rtscene.h"
#include "steamaudio.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FS 44100
#define BLOCK 512
#define DL 32768                 /* per-voice delay line: 0.74 s */
#define NTAPS 4
#define FDN 8
#define FDN_MAX 4096
#define PRE_MAX 4096
#define POST_CAP 16384           /* processed frames waiting for the resampler */
#define RS_TAPS 16
#define RS_PHASES 256
#define SPEED_OF_SOUND 343.0f
#define HEAD_RADIUS 0.0875f
#define PI_F 3.14159265f

typedef struct {
    bool live;
    float delay, tdelay;         /* samples */
    float gain, tgain;
    float pan[8], tpan[8];       /* speakers */
    float itd[2], titd[2];       /* headphones: samples per ear */
    float alpha[2], talpha[2];
    float x1[2], y1[2];          /* head-shadow state per ear */
    float lp[2];                 /* absorption low-pass state (per ear on headphones) */
} tap;

typedef struct {
    bool placed, primed;
    u8 lis;                      /* the listener that hears it */
    float send, tsend;           /* share of it that goes to the reverb */
    float pos[3];
    float dl[DL];
    u32 w;
    float pan[8], tpan[8];
    float itd[2], titd[2];
    float alpha[2], talpha[2];
    float x1[2], y1[2];
    float rear, trear, rear_z[2];
    float occ_gain, tocc_gain, occ_a, tocc_a, occ_z[2];
    tap taps[NTAPS];
    float energy;
    u32 quiet;                   /* consecutive silent blocks */
} voice;

struct nr_spatial {
    nr_spatial_cfg cfg;
    int nch;
    nr_spatial_listener lis[NR_SPATIAL_LISTENERS];
    voice v[24];
    nr_rtscene *rt;
    nr_steam *steam[NR_SPATIAL_LISTENERS];   /* the second one from the first split screen on */
    bool steam2_failed;
    /* what the second one needs, kept only with Steam Audio */
    float (*mesh_v)[3];
    u32 (*mesh_t)[3];
    u8 *mesh_m;
    u32 mesh_nv, mesh_nt;
    char engine_name[64];
    u32 rng;
    /* pending input and processed output (44.1 kHz) */
    nr_spu_frame pend[BLOCK];
    u32 npend;
    float *post;                 /* POST_CAP x nch */
    u64 post_w;                  /* frames written (absolute) */
    double rpos;                 /* resampler read position (absolute input frames) */
    double ratio;                /* drift control */
    float kern[RS_PHASES + 1][RS_TAPS];
    double step;                 /* FS / out_rate */
    /* reverb */
    float fdn[FDN][FDN_MAX];
    u32 fdn_len[FDN], fdn_i[FDN];
    float fdn_z[FDN];
    float rt60, trt60, wet, twet, pre, tpre;
    float pre_buf[PRE_MAX];
    u32 pre_w;
    /* upmix */
    float up_dl[2][2048];
    u32 up_w;
    float lfe_z;
    float block_mono[24][BLOCK];
    float block_out[BLOCK * 8];
    nr_spatial_stats st;
};

/* ------------------------------------------------------------------ helpers */

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static float dot3(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static u32 rnd(nr_spatial *s)
{
    s->rng = s->rng * 1664525u + 1013904223u;
    return s->rng >> 8;
}
static float rndf(nr_spatial *s) { return (float)(rnd(s) & 0xFFFF) / 65535.0f; }

/* speaker azimuths (degrees, negative = left) in SDL's channel order */
static const float k_az6[6] = { -30, 30, 0, 0, -110, 110 };          /* FL FR FC LFE BL BR */
static const float k_az8[8] = { -30, 30, 0, 0, -150, 150, -90, 90 }; /* FL FR FC LFE BL BR SL SR */

void nr_spatial_pan_speakers(int channels, float az, float g[8])
{
    int i, n = channels == 8 ? 8 : channels == 6 ? 6 : 2;
    memset(g, 0, sizeof(float) * 8);
    while (az > 180.0f) az -= 360.0f;
    while (az < -180.0f) az += 360.0f;
    if (n == 2) {
        float p = sinf(az * PI_F / 180.0f);
        g[0] = cosf((p + 1.0f) * PI_F / 4.0f);
        g[1] = sinf((p + 1.0f) * PI_F / 4.0f);
        return;
    } else {
        /* pairwise panning between the two neighbouring speakers (LFE out) */
        const float *spk = n == 8 ? k_az8 : k_az6;
        int best_a = -1, best_b = -1;
        float best_span = 1e9f;
        for (i = 0; i < n; i++) {
            int j;
            if (i == 3) continue;
            for (j = 0; j < n; j++) {
                float a = spk[i], b = spk[j], span, rel;
                if (j == 3 || j == i) continue;
                span = b - a;
                if (span <= 0) span += 360.0f;
                rel = az - a;
                while (rel < 0) rel += 360.0f;
                while (rel >= 360.0f) rel -= 360.0f;
                if (rel <= span && span < best_span) { best_span = span; best_a = i; best_b = j; }
            }
        }
        if (best_a < 0) { g[2] = 1.0f; return; }
        {
            float rel = az - spk[best_a], t;
            while (rel < 0) rel += 360.0f;
            t = best_span > 0 ? rel / best_span : 0.0f;
            g[best_a] = cosf(t * PI_F / 2.0f);
            g[best_b] = sinf(t * PI_F / 2.0f);
        }
    }
}

/* A player's half of a split screen: the player's own left..right becomes the
 * outer edge..centre of that half (the console plays player 1 on the left
 * speaker and player 2 on the right one). Front, sides and back are rows of
 * two speakers; a direction between two rows is shared by them, so nothing
 * jumps when a car goes by. */
static float half_side(float az, int side) { return 0.5f * (sinf(az * PI_F / 180.0f) + (float)side); }

void nr_spatial_pan_half(int channels, float az, int side, float g[8])
{
    static const int row6[2][2] = { { 0, 1 }, { 4, 5 } }, row8[3][2] = { { 0, 1 }, { 6, 7 }, { 4, 5 } };
    static const float at6[2] = { 30.0f, 110.0f }, at8[3] = { 30.0f, 90.0f, 150.0f };
    int n = channels == 8 ? 3 : channels == 6 ? 2 : 1, i = 0;
    const int (*row)[2] = n == 3 ? row8 : row6;
    const float *at = n == 3 ? at8 : at6;
    float p = (half_side(az, side) + 1.0f) * PI_F / 4.0f, depth, t = 0.0f;
    memset(g, 0, sizeof(float) * 8);
    while (az > 180.0f) az -= 360.0f;
    while (az < -180.0f) az += 360.0f;
    depth = fabsf(az);
    if (n > 1) {
        while (i < n - 2 && depth > at[i + 1]) i++;
        t = clampf((depth - at[i]) / (at[i + 1] - at[i]), 0.0f, 1.0f) * PI_F / 2.0f;
        g[row[i + 1][0]] = cosf(p) * sinf(t);
        g[row[i + 1][1]] = sinf(p) * sinf(t);
    }
    g[row[i][0]] = cosf(p) * cosf(t);
    g[row[i][1]] = sinf(p) * cosf(t);
}

/* Woodworth's interaural time difference and Brown-Duda head-shadow alpha
 * for each ear (0 left, 1 right); azimuth in degrees, 0 = ahead, + = right */
void nr_spatial_itd_ild(float az, float itd[2], float alpha[2])
{
    float a = az * PI_F / 180.0f, lat = asinf(clampf(sinf(a), -1.0f, 1.0f));
    float dt = HEAD_RADIUS / SPEED_OF_SOUND * (fabsf(lat) + sinf(fabsf(lat)));
    int e;
    itd[0] = lat > 0 ? dt : 0.0f;    /* source to the right: the left ear hears it later */
    itd[1] = lat < 0 ? dt : 0.0f;
    for (e = 0; e < 2; e++) {
        /* angle between the source and the ear's axis (ears at -90 and +90 degrees) */
        float ear = e == 0 ? -PI_F / 2 : PI_F / 2;
        float th = acosf(clampf(cosf(a - ear), -1.0f, 1.0f));
        alpha[e] = 1.05f + 0.95f * cosf(th / (5.0f * PI_F / 6.0f) * PI_F);
        alpha[e] = clampf(alpha[e], 0.1f, 2.0f);
    }
}

/* side: 0 one listener; -1, +1 the half of player 1, 2 */
static void place(nr_spatial *s, int side, float az, float el, float pan[8], float itd[2], float alpha[2], float *rear)
{
    float a = az * PI_F / 180.0f;
    if (s->cfg.mode == NR_SPATIAL_HEADPHONES) {
        int e;
        /* the head model only depends on how far to one side a sound is */
        nr_spatial_itd_ild(side ? asinf(clampf(half_side(az, side), -1.0f, 1.0f)) * 180.0f / PI_F : az, itd, alpha);
        for (e = 0; e < 2; e++) itd[e] *= (float)FS;
    } else if (side) {
        nr_spatial_pan_half(s->nch, az, side, pan);
    } else {
        nr_spatial_pan_speakers(s->nch, az, pan);
    }
    /* behind and below: a softer top end (pinna shadow) */
    *rear = clampf(-cosf(a), 0.0f, 1.0f) * cosf(el * PI_F / 180.0f) * 0.45f;
}

/* listener-relative direction (x right, y up, z ahead) */
static void local_dir(const nr_spatial_listener *l, const float p[3], float out[3], float *dist)
{
    float d[3] = { p[0] - l->pos[0], p[1] - l->pos[1], p[2] - l->pos[2] };
    out[0] = dot3(d, l->right);
    out[1] = dot3(d, l->up);
    out[2] = dot3(d, l->fwd);
    *dist = sqrtf(dot3(d, d));
}

static void angles(const float v[3], float *az, float *el)
{
    *az = atan2f(v[0], v[2]) * 180.0f / PI_F;
    *el = atan2f(v[1], sqrtf(v[0] * v[0] + v[2] * v[2])) * 180.0f / PI_F;
}

static bool split(const nr_spatial *s) { return s->lis[1].valid; }
static int side_of(const nr_spatial *s, const voice *v) { return !split(s) ? 0 : v->lis ? 1 : -1; }

/* one-pole coefficient for a cut-off frequency */
static float onepole(float fc) { return 1.0f - expf(-2.0f * PI_F * fc / (float)FS); }

/* ------------------------------------------------------------------ setup */

static void make_kernel(nr_spatial *s)
{
    int p, t;
    double fc = s->cfg.out_rate < FS ? 0.45 * s->cfg.out_rate / FS * 2.0 : 0.94;   /* of the input Nyquist */
    for (p = 0; p <= RS_PHASES; p++) {
        double frac = (double)p / RS_PHASES, sum = 0;
        for (t = 0; t < RS_TAPS; t++) {
            double x = (double)(t - (RS_TAPS / 2 - 1)) - frac;   /* taps at -7..8 relative to the floor */
            double sinc = fabs(x) < 1e-9 ? 1.0 : sin(PI_F * fc * x) / (PI_F * fc * x);
            double r = x / (RS_TAPS / 2.0), w;
            /* Kaiser window, beta 8 */
            double arg = 1.0 - r * r, i0a = 1, i0b = 1, term = 1, k;
            double b = 8.0 * sqrt(arg > 0 ? arg : 0);
            for (k = 1, term = 1; k < 25; k++) { term *= (b / (2 * k)) * (b / (2 * k)); i0a += term; }
            for (k = 1, term = 1; k < 25; k++) { term *= (8.0 / (2 * k)) * (8.0 / (2 * k)); i0b += term; }
            w = i0a / i0b;
            s->kern[p][t] = (float)(fc * sinc * w);
            sum += s->kern[p][t];
        }
        if (sum != 0) for (t = 0; t < RS_TAPS; t++) s->kern[p][t] = (float)(s->kern[p][t] / sum);
    }
}

nr_spatial *nr_spatial_create(const nr_spatial_cfg *cfg, char *err, size_t errlen)
{
    static const u32 lens[FDN] = { 1031, 1327, 1523, 1801, 2053, 2311, 2633, 2909 };
    nr_spatial *s = (nr_spatial *)calloc(1, sizeof(*s));
    int i;
    if (!s) { if (err) snprintf(err, errlen, "out of memory"); return NULL; }
    s->cfg = *cfg;
    if (s->cfg.out_rate != 48000 && s->cfg.out_rate != 96000) s->cfg.out_rate = 44100;
    if (s->cfg.out_channels != 6 && s->cfg.out_channels != 8) s->cfg.out_channels = 2;
    if (s->cfg.mode == NR_SPATIAL_HEADPHONES) s->cfg.out_channels = 2;
    if (s->cfg.mode < NR_SPATIAL_OFF || s->cfg.mode > NR_SPATIAL_HEADPHONES) s->cfg.mode = NR_SPATIAL_OFF;
    if (s->cfg.raytrace < NR_RT_OFF || s->cfg.raytrace > NR_RT_FULL) s->cfg.raytrace = NR_RT_OFF;
    s->cfg.reverb_level = clampf(s->cfg.reverb_level, 0.0f, 2.0f);
    s->nch = s->cfg.out_channels;
    s->post = (float *)calloc((size_t)POST_CAP * (size_t)s->nch, sizeof(float));
    if (!s->post) { free(s); if (err) snprintf(err, errlen, "out of memory"); return NULL; }
    s->step = (double)FS / (double)s->cfg.out_rate;
    s->ratio = 1.0;
    s->rpos = 0;
    s->rng = 0x12345u;
    make_kernel(s);
    for (i = 0; i < FDN; i++) s->fdn_len[i] = lens[i];
    s->rt60 = s->trt60 = 0.4f;
    s->wet = s->twet = 0.0f;
    s->pre = s->tpre = 0.01f * FS;
    for (i = 0; i < 24; i++) { s->v[i].occ_gain = s->v[i].tocc_gain = 1.0f; s->v[i].occ_a = s->v[i].tocc_a = 1.0f; s->v[i].send = s->v[i].tsend = 1.0f; }
    snprintf(s->engine_name, sizeof(s->engine_name), "own");
    if (s->cfg.engine == NR_AUDIO_ENGINE_STEAM && s->cfg.mode != NR_SPATIAL_OFF) {
        char why[256] = "";
        s->steam[0] = nr_steam_create(FS, BLOCK, s->nch, s->cfg.mode == NR_SPATIAL_HEADPHONES, s->cfg.raytrace, why, sizeof(why));
        if (s->steam[0]) snprintf(s->engine_name, sizeof(s->engine_name), "Steam Audio");
        else {
            s->cfg.engine = NR_AUDIO_ENGINE_OWN;
            if (err) snprintf(err, errlen, "Steam Audio not used (%s): the engine's own spatial audio instead", why);
        }
    }
    return s;
}

static void drop_mesh(nr_spatial *s)
{
    free(s->mesh_v); free(s->mesh_t); free(s->mesh_m);
    s->mesh_v = NULL; s->mesh_t = NULL; s->mesh_m = NULL;
    s->mesh_nv = s->mesh_nt = 0;
}

void nr_spatial_destroy(nr_spatial *s)
{
    int i;
    if (!s) return;
    for (i = 0; i < NR_SPATIAL_LISTENERS; i++) nr_steam_destroy(s->steam[i]);
    drop_mesh(s);
    nr_rt_free(s->rt);
    free(s->post);
    free(s);
}

const nr_spatial_cfg *nr_spatial_config(const nr_spatial *s) { return &s->cfg; }
const char *nr_spatial_engine_name(const nr_spatial *s) { return s->engine_name; }

const float nr_spatial_absorption[NR_MAT_COUNT][3] = {
    { 0.10f, 0.20f, 0.30f },   /* unknown */
    { 0.02f, 0.03f, 0.05f },   /* hard: asphalt, concrete, rock */
    { 0.15f, 0.30f, 0.45f },   /* soil: earth, sand, gravel */
    { 0.15f, 0.35f, 0.60f },   /* vegetation: grass, bushes, trees */
    { 0.01f, 0.01f, 0.02f },   /* water */
};

u8 nr_spatial_material(u8 r, u8 g, u8 b)
{
    int mx = r > g ? (r > b ? r : b) : (g > b ? g : b), mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    float sat, hue;
    if (mx < 48) return NR_MAT_HARD;                         /* dark: asphalt, shadowed rock */
    sat = (float)(mx - mn) / (float)mx;
    if (sat < 0.20f) return NR_MAT_HARD;                     /* grey: asphalt, concrete, rock */
    if (mx == r) hue = 60.0f * (float)(g - b) / (float)(mx - mn);
    else if (mx == g) hue = 120.0f + 60.0f * (float)(b - r) / (float)(mx - mn);
    else hue = 240.0f + 60.0f * (float)(r - g) / (float)(mx - mn);
    if (hue < 0) hue += 360.0f;
    if (hue >= 70.0f && hue < 170.0f) return NR_MAT_VEGETATION;
    if (hue >= 170.0f && hue < 260.0f) return NR_MAT_WATER;
    if (hue >= 15.0f && hue < 70.0f) return NR_MAT_SOIL;     /* brown, ochre, sand */
    return NR_MAT_HARD;                                      /* red, purple: brick, paint, metal */
}

/* Steam Audio simulates for one listener: the second player gets a simulator
 * of their own, made when a split screen begins. Without it (not enough
 * memory) their voices are processed by the own engine. */
static void second_steam(nr_spatial *s)
{
    char why[256] = "";
    if (!s->steam[0] || s->steam[1] || s->steam2_failed) return;
    s->steam[1] = nr_steam_create(FS, BLOCK, s->nch, s->cfg.mode == NR_SPATIAL_HEADPHONES, s->cfg.raytrace, why, sizeof(why));
    if (!s->steam[1]) { s->steam2_failed = true; NR_WARN("audio", "Steam Audio for player 2 not started (%s): the engine's own processing for them", why); return; }
    if (s->mesh_v) nr_steam_set_mesh(s->steam[1], (const float (*)[3])s->mesh_v, s->mesh_nv, (const u32 (*)[3])s->mesh_t, s->mesh_nt, s->mesh_m);
}

static void keep_mesh(nr_spatial *s, const float (*v)[3], u32 nv, const u32 (*tri)[3], u32 ntri, const u8 *mat)
{
    drop_mesh(s);
    if (!v || !tri || !ntri) return;
    s->mesh_v = (float (*)[3])malloc(sizeof(*s->mesh_v) * nv);
    s->mesh_t = (u32 (*)[3])malloc(sizeof(*s->mesh_t) * ntri);
    s->mesh_m = mat ? (u8 *)malloc(ntri) : NULL;
    if (!s->mesh_v || !s->mesh_t || (mat && !s->mesh_m)) { drop_mesh(s); return; }
    memcpy(s->mesh_v, v, sizeof(*s->mesh_v) * nv);
    memcpy(s->mesh_t, tri, sizeof(*s->mesh_t) * ntri);
    if (mat) memcpy(s->mesh_m, mat, ntri);
    s->mesh_nv = nv;
    s->mesh_nt = ntri;
}

void nr_spatial_set_mesh(nr_spatial *s, const float (*v)[3], u32 nv, const u32 (*tri)[3], u32 ntri, const u8 *mat)
{
    int i;
    nr_rt_free(s->rt);
    s->rt = NULL;
    if (v && tri && ntri && s->cfg.raytrace != NR_RT_OFF) s->rt = nr_rt_build(v, nv, tri, ntri, mat);
    if (s->steam[0]) keep_mesh(s, v, nv, tri, ntri, mat);
    for (i = 0; i < NR_SPATIAL_LISTENERS; i++) if (s->steam[i]) nr_steam_set_mesh(s->steam[i], v, nv, tri, ntri, mat);
}

/* ------------------------------------------------------------------ per frame */

static void fib_dir(int i, int n, float rot, float d[3])
{
    float y = 1.0f - 2.0f * ((float)i + 0.5f) / (float)n, r = sqrtf(clampf(1.0f - y * y, 0, 1));
    float phi = (float)i * 2.39996323f + rot;
    d[0] = r * cosf(phi); d[1] = y; d[2] = r * sinf(phi);
}

static void occlusion(nr_spatial *s, voice *v)
{
    const nr_spatial_listener *l = &s->lis[v->lis];
    int k, vis = 0, n = 6;
    for (k = 0; k < n; k++) {
        float tgt[3], d[3], len;
        int j;
        for (j = 0; j < 3; j++) tgt[j] = v->pos[j] + (rndf(s) - 0.5f) * 1.6f;
        for (j = 0; j < 3; j++) d[j] = tgt[j] - l->pos[j];
        len = sqrtf(dot3(d, d));
        if (len < 0.5f) { vis++; continue; }
        s->st.rays_occlusion++;
        if (!nr_rt_occluded(s->rt, l->pos, d, 0.02f, 0.98f)) vis++;
    }
    {
        float f = (float)vis / (float)n;
        v->tocc_gain = 0.3f + 0.7f * f;
        v->tocc_a = onepole(700.0f + 19000.0f * f * f);
    }
}

static void reflections(nr_spatial *s, voice *v)
{
    typedef struct { float len, gain, dir[3]; } cand;
    const nr_spatial_listener *l = &s->lis[v->lis];
    cand c[16];
    int nc = 0, k, j, n = 12;
    float direct, dl[3], rot = rndf(s) * 6.2831853f;
    local_dir(l, v->pos, dl, &direct);
    if (direct < 0.3f) direct = 0.3f;
    for (k = 0; k < n; k++) {
        float d[3], t, nrm[3], h[3], toL[3], l2, path;
        u8 m = 0;
        fib_dir(k, n, rot, d);
        s->st.rays_reflection++;
        if (!nr_rt_closest(s->rt, v->pos, d, 0.05f, 80.0f, &t, nrm, &m)) continue;
        for (j = 0; j < 3; j++) h[j] = v->pos[j] + d[j] * t + nrm[j] * 0.05f;
        for (j = 0; j < 3; j++) toL[j] = l->pos[j] - h[j];
        l2 = sqrtf(dot3(toL, toL));
        if (l2 < 0.2f || dot3(toL, nrm) <= 0) continue;
        s->st.rays_reflection++;
        if (nr_rt_occluded(s->rt, h, toL, 0.001f, 0.999f)) continue;
        path = t + l2;
        if (path < direct + 0.7f || nc >= 16) continue;
        c[nc].len = path;
        /* the surface keeps 1 - absorption of the energy (mid frequencies) */
        c[nc].gain = 0.55f * direct / path * sqrtf(1.0f - nr_spatial_absorption[m < NR_MAT_COUNT ? m : 0][1]);
        for (j = 0; j < 3; j++) c[nc].dir[j] = -toL[j] / l2;
        nc++;
    }
    /* the strongest few, matched with the taps already playing by length */
    for (k = 0; k < NTAPS; k++) v->taps[k].tgain = 0.0f;
    for (j = 0; j < NTAPS && nc > 0; j++) {
        int best = 0, slot = -1;
        float az, el, rear, tl[3], dist;
        for (k = 1; k < nc; k++) if (c[k].gain > c[best].gain) best = k;
        for (k = 0; k < NTAPS; k++)
            if (v->taps[k].live && v->taps[k].tgain == 0.0f && fabsf(v->taps[k].tdelay - c[best].len / SPEED_OF_SOUND * FS) < 0.01f * FS) { slot = k; break; }
        if (slot < 0) for (k = 0; k < NTAPS; k++) if (!v->taps[k].live) { slot = k; break; }
        if (slot >= 0) {
            tap *t = &v->taps[slot];
            float pt[3];
            for (k = 0; k < 3; k++) pt[k] = l->pos[k] + c[best].dir[k];
            local_dir(l, pt, tl, &dist);
            angles(tl, &az, &el);
            if (!t->live) {
                t->live = true;
                t->gain = 0.0f;
                t->delay = c[best].len / SPEED_OF_SOUND * FS;
                place(s, side_of(s, v), az, el, t->pan, t->itd, t->alpha, &rear);
            }
            t->tdelay = c[best].len / SPEED_OF_SOUND * FS;
            if (t->tdelay > DL - 4) t->tdelay = DL - 4;
            t->tgain = c[best].gain;
            place(s, side_of(s, v), az, el, t->tpan, t->titd, t->talpha, &rear);
        }
        c[best] = c[--nc];
    }
}

typedef struct { float rt60, wet, pre; } room;

/* the reverb where one listener is */
static room surroundings(nr_spatial *s, const nr_spatial_listener *l)
{
    room q;
    int k, n = 16, hits = 0;
    float sum = 0, absorb = 0, rot = rndf(s) * 6.2831853f;
    for (k = 0; k < n; k++) {
        float d[3], t, nrm[3];
        u8 m = 0;
        fib_dir(k, n, rot, d);
        s->st.rays_environment++;
        if (nr_rt_closest(s->rt, l->pos, d, 0.05f, 60.0f, &t, nrm, &m)) {
            hits++;
            sum += t;
            absorb += nr_spatial_absorption[m < NR_MAT_COUNT ? m : 0][1];
        }
    }
    {
        float enc = (float)hits / (float)n, mfp = hits ? sum / (float)hits : 60.0f;
        float alpha = hits ? clampf(absorb / (float)hits, 0.02f, 0.9f) : 0.25f;
        /* Sabine with the mean free path (4V/S) and the mean absorption of the
         * surfaces hit, scaled by how enclosed the listener is */
        float rt = 0.161f * mfp / (4.0f * alpha);
        q.rt60 = clampf(0.25f + rt * enc * enc, 0.25f, 3.0f);
        q.wet = (0.08f + 0.6f * enc * enc) * s->cfg.reverb_level;
        q.pre = clampf(mfp / SPEED_OF_SOUND, 0.005f, 0.08f) * FS;
    }
    return q;
}

/* One reverb serves both players: it sounds like the louder of their rooms
 * with a time between them, and each voice sends to it what its own
 * listener's room gives back. */
static void environment(nr_spatial *s)
{
    room a = surroundings(s, &s->lis[0]), b;
    float send[2] = { 1.0f, 1.0f }, sum;
    int i;
    if (split(s)) {
        b = surroundings(s, &s->lis[1]);
        sum = a.wet + b.wet;
        if (sum > 0.0f) {
            float top = a.wet > b.wet ? a.wet : b.wet;
            a.rt60 = (a.rt60 * a.wet + b.rt60 * b.wet) / sum;
            a.pre = (a.pre * a.wet + b.pre * b.wet) / sum;
            send[0] = a.wet / top;
            send[1] = b.wet / top;
            a.wet = top;
        }
    }
    s->trt60 = a.rt60;
    s->twet = a.wet;
    s->tpre = a.pre;
    for (i = 0; i < 24; i++) s->v[i].tsend = send[s->v[i].lis];
}

static void update_inner(nr_spatial *s, const nr_spatial_listener *l, const nr_spatial_source src[24]);

void nr_spatial_update(nr_spatial *s, const nr_spatial_listener l[NR_SPATIAL_LISTENERS], const nr_spatial_source src[24])
{
    u64 t0 = nr_time_ns();
    update_inner(s, l, src);
    s->st.frames++;
    s->st.ns_update += nr_time_ns() - t0;
}

void nr_spatial_get_stats(const nr_spatial *s, nr_spatial_stats *out) { *out = s->st; }

static void update_inner(nr_spatial *s, const nr_spatial_listener *l, const nr_spatial_source src[24])
{
    int i;
    if (!l || !l[0].valid || s->cfg.mode == NR_SPATIAL_OFF) {
        for (i = 0; i < 24; i++) s->v[i].placed = false;
        for (i = 0; i < NR_SPATIAL_LISTENERS; i++) {
            s->lis[i].valid = false;
            if (s->steam[i]) nr_steam_update(s->steam[i], NULL, 0, NULL);
        }
        return;
    }
    memcpy(s->lis, l, sizeof(s->lis));
    if (split(s)) second_steam(s);
    for (i = 0; i < 24; i++) {
        voice *v = &s->v[i];
        float dir[3], dist, az, el;
        int k;
        v->placed = src[i].placed;
        if (!v->placed) { v->primed = false; for (k = 0; k < NTAPS; k++) v->taps[k].live = false; continue; }
        v->lis = split(s) && src[i].listener ? 1 : 0;
        memcpy(v->pos, src[i].pos, sizeof(v->pos));
        if (s->steam[v->lis]) continue;
        local_dir(&s->lis[v->lis], v->pos, dir, &dist);
        angles(dir, &az, &el);
        place(s, side_of(s, v), az, el, v->tpan, v->titd, v->talpha, &v->trear);
        if (!v->primed) {
            memcpy(v->pan, v->tpan, sizeof(v->pan));
            memcpy(v->itd, v->titd, sizeof(v->itd));
            memcpy(v->alpha, v->talpha, sizeof(v->alpha));
            v->rear = v->trear;
            v->send = v->tsend;
            v->primed = true;
        }
        {
            u64 t0 = nr_time_ns();
            if (s->rt && s->cfg.raytrace >= NR_RT_OCCLUSION && v->energy > 1e-7f) occlusion(s, v);
            else { v->tocc_gain = 1.0f; v->tocc_a = 1.0f; }
            if (s->rt && s->cfg.raytrace == NR_RT_FULL && v->energy > 1e-7f) reflections(s, v);
            else for (k = 0; k < NTAPS; k++) v->taps[k].tgain = 0.0f;
            s->st.ns_rays += nr_time_ns() - t0;
        }
    }
    if (s->steam[0]) {
        u64 t0 = nr_time_ns();
        for (i = 0; i < NR_SPATIAL_LISTENERS; i++) {
            nr_spatial_source mine[24];
            int k;
            if (!s->steam[i]) continue;
            memcpy(mine, src, sizeof(mine));
            for (k = 0; k < 24; k++) if (s->v[k].lis != i) mine[k].placed = false;
            nr_steam_update(s->steam[i], &s->lis[i], split(s) ? (i ? 1 : -1) : 0, mine);
        }
        s->st.ns_rays += nr_time_ns() - t0;      /* Steam Audio's simulation */
    } else if (s->rt && s->cfg.raytrace == NR_RT_FULL) {
        u64 t0 = nr_time_ns();
        environment(s);
        s->st.ns_rays += nr_time_ns() - t0;
    } else { s->twet = 0.0f; }
}

/* ------------------------------------------------------------------ per block */

static float dl_read(const float *dl, u32 w, float delay)
{
    float p = (float)w - delay, f;
    int i0;
    while (p < 0) p += DL;
    i0 = (int)p;
    f = p - (float)i0;
    return dl[i0 & (DL - 1)] * (1.0f - f) + dl[(i0 + 1) & (DL - 1)] * f;
}

/* Brown-Duda head shadow (bilinear transform), one ear */
/* r = K / beta with K = 2 fs (bilinear transform) and beta = 2c/a; the
 * coefficients are linear in alpha, so only multiplications per sample */
#define SH_R ((2.0f * (float)FS) / (2.0f * SPEED_OF_SOUND / HEAD_RADIUS))
#define SH_INV (1.0f / (SH_R + 1.0f))
#define SH_A1 ((1.0f - SH_R) * SH_INV)
static float shadow(float x, float alpha, float *x1, float *y1)
{
    float b0 = (alpha * SH_R + 1.0f) * SH_INV, b1 = (1.0f - alpha * SH_R) * SH_INV;
    float y = b0 * x + b1 * *x1 - SH_A1 * *y1;
    *x1 = x;
    *y1 = y;
    return y;
}

static void out_add(nr_spatial *s, float *o, float y, const float pan[8], const float tpan[8], float t)
{
    int c;
    for (c = 0; c < s->nch; c++) {
        float g = pan[c] + (tpan[c] - pan[c]) * t;
        o[c] += y * g;
    }
}

static void voice_block(nr_spatial *s, int vi, float *out, float *rev_in)
{
    voice *v = &s->v[vi];
    const float *in = s->block_mono[vi];
    float energy = 0, rear_a = onepole(3500.0f);
    int i, k, e;
    bool hp = s->cfg.mode == NR_SPATIAL_HEADPHONES;
    for (i = 0; i < BLOCK; i++) {
        float x = in[i], t = (float)(i + 1) / BLOCK, *o = out + i * s->nch;
        float og = v->occ_gain + (v->tocc_gain - v->occ_gain) * t, oa = v->occ_a + (v->tocc_a - v->occ_a) * t;
        float rr = v->rear + (v->trear - v->rear) * t, snd = v->send + (v->tsend - v->send) * t;
        v->dl[v->w & (DL - 1)] = x;
        energy += x * x;
        rev_in[i] += x * snd;
        if (hp) {
            for (e = 0; e < 2; e++) {
                float d = v->itd[e] + (v->titd[e] - v->itd[e]) * t;
                float a = v->alpha[e] + (v->talpha[e] - v->alpha[e]) * t;
                float y = dl_read(v->dl, v->w, d);
                v->occ_z[e] += oa * (y - v->occ_z[e]);
                y = v->occ_z[e] * og;
                v->rear_z[e] += rear_a * (y - v->rear_z[e]);
                y = y * (1.0f - rr) + v->rear_z[e] * rr;
                o[e] += shadow(y, a, &v->x1[e], &v->y1[e]) * 0.8f;   /* the near ear's boost, levelled */
            }
        } else {
            float y;
            v->occ_z[0] += oa * (x - v->occ_z[0]);
            y = v->occ_z[0] * og;
            v->rear_z[0] += rear_a * (y - v->rear_z[0]);
            y = y * (1.0f - rr) + v->rear_z[0] * rr;
            out_add(s, o, y, v->pan, v->tpan, t);
        }
        for (k = 0; k < NTAPS; k++) {
            tap *tp = &v->taps[k];
            float g, d, y;
            if (!tp->live) continue;
            g = tp->gain + (tp->tgain - tp->gain) * t;
            d = tp->delay + (tp->tdelay - tp->delay) * t;
            if (hp) {
                for (e = 0; e < 2; e++) {
                    float dd = tp->itd[e] + (tp->titd[e] - tp->itd[e]) * t;
                    float a = tp->alpha[e] + (tp->talpha[e] - tp->alpha[e]) * t;
                    y = dl_read(v->dl, v->w, d + dd);
                    tp->lp[e] += 0.35f * (y - tp->lp[e]);    /* surfaces absorb the top end */
                    o[e] += shadow(tp->lp[e] * g, a, &tp->x1[e], &tp->y1[e]) * 0.8f;
                }
            } else {
                y = dl_read(v->dl, v->w, d);
                tp->lp[0] += 0.35f * (y - tp->lp[0]);
                out_add(s, o, tp->lp[0] * g, tp->pan, tp->tpan, t);
            }
        }
        v->w++;
    }
    v->energy = energy / BLOCK;
    /* the block ends on the targets */
    memcpy(v->pan, v->tpan, sizeof(v->pan));
    memcpy(v->itd, v->titd, sizeof(v->itd));
    memcpy(v->alpha, v->talpha, sizeof(v->alpha));
    v->rear = v->trear;
    v->send = v->tsend;
    v->occ_gain = v->tocc_gain;
    v->occ_a = v->tocc_a;
    for (k = 0; k < NTAPS; k++) {
        tap *tp = &v->taps[k];
        if (!tp->live) continue;
        tp->gain = tp->tgain;
        tp->delay = tp->tdelay;
        memcpy(tp->pan, tp->tpan, sizeof(tp->pan));
        memcpy(tp->itd, tp->titd, sizeof(tp->itd));
        memcpy(tp->alpha, tp->talpha, sizeof(tp->alpha));
        if (tp->gain <= 0.0f) tp->live = false;
    }
}

static void reverb_block(nr_spatial *s, const float *rev_in, float *out)
{
    float g[FDN];
    int i, k;
    for (k = 0; k < FDN; k++) g[k] = powf(10.0f, -3.0f * (float)s->fdn_len[k] / (s->rt60 * FS));
    for (i = 0; i < BLOCK; i++) {
        float t = (float)(i + 1) / BLOCK, wet = s->wet + (s->twet - s->wet) * t;
        float y[FDN], sum = 0, in, l = 0, r = 0, pre;
        float *o = out + i * s->nch;
        u32 pd;
        s->pre_buf[s->pre_w & (PRE_MAX - 1)] = rev_in[i];
        pre = s->pre + (s->tpre - s->pre) * t;
        pd = (u32)clampf(pre, 1.0f, PRE_MAX - 2);
        in = s->pre_buf[(s->pre_w - pd) & (PRE_MAX - 1)] * 0.25f;
        s->pre_w++;
        for (k = 0; k < FDN; k++) {
            y[k] = s->fdn[k][(s->fdn_i[k] + FDN_MAX - s->fdn_len[k]) % FDN_MAX];
            sum += y[k];
        }
        sum *= 2.0f / FDN;
        for (k = 0; k < FDN; k++) {
            float m = y[k] - sum;                          /* Householder feedback matrix */
            s->fdn_z[k] += 0.62f * (m - s->fdn_z[k]);      /* the top end decays faster */
            s->fdn[k][s->fdn_i[k]] = in + g[k] * s->fdn_z[k];
            s->fdn_i[k] = (s->fdn_i[k] + 1) % FDN_MAX;
            if (k & 1) r += y[k] * ((k & 2) ? -1.0f : 1.0f);
            else l += y[k] * ((k & 4) ? -1.0f : 1.0f);
        }
        l *= wet * 0.5f;
        r *= wet * 0.5f;
        o[0] += l;
        o[1] += r;
        if (s->nch >= 6) {
            o[4] += r * 0.9f; o[5] += l * 0.9f;            /* back pair: the other mixes */
            if (s->nch == 8) { o[6] += (l - r) * 0.5f; o[7] += (r - l) * 0.5f; }
        }
    }
    s->wet = s->twet;
    s->rt60 = s->trt60;
    s->pre = s->tpre;
}

static void bed_block(nr_spatial *s, const nr_spu_frame *f, float *out)
{
    int i;
    float lfe_a = onepole(120.0f);
    for (i = 0; i < BLOCK; i++) {
        float l = f[i].bed[0] / 32768.0f, r = f[i].bed[1] / 32768.0f, *o = out + i * s->nch;
        o[0] += l;
        o[1] += r;
        if (s->nch >= 6 && s->cfg.upmix) {
            float dl, dr;
            s->up_dl[0][s->up_w & 2047] = l;
            s->up_dl[1][s->up_w & 2047] = r;
            dl = s->up_dl[0][(s->up_w - 661) & 2047];     /* 15 ms */
            dr = s->up_dl[1][(s->up_w - 926) & 2047];     /* 21 ms: decorrelated surrounds */
            s->up_w++;
            o[2] += 0.3f * (l + r);
            s->lfe_z += lfe_a * ((l + r) * 0.5f - s->lfe_z);
            o[3] += 0.5f * s->lfe_z;
            if (s->nch == 8) { o[6] += 0.35f * (dl - 0.5f * dr); o[7] += 0.35f * (dr - 0.5f * dl); }
            else { o[4] += 0.35f * (dl - 0.5f * dr); o[5] += 0.35f * (dr - 0.5f * dl); }
        }
    }
}

static void process_block(nr_spatial *s)
{
    float rev_in[BLOCK];
    float *out = s->block_out;
    int i, vi;
    u64 base;
    memset(out, 0, sizeof(float) * BLOCK * (size_t)s->nch);
    memset(rev_in, 0, sizeof(rev_in));
    for (vi = 0; vi < 24; vi++) {
        bool any = false;
        for (i = 0; i < BLOCK; i++) {
            s->block_mono[vi][i] = s->pend[i].v[vi] / 32768.0f;
            if (s->pend[i].v[vi]) any = true;
        }
        if (!any && !s->v[vi].placed) continue;
        /* silent for longer than the delay line: nothing left to sound */
        if (!any) { if (++s->v[vi].quiet > DL / BLOCK + 1) { s->v[vi].energy = 0; continue; } }
        else s->v[vi].quiet = 0;
        if (s->cfg.mode == NR_SPATIAL_OFF) {
            /* not placed: the voice is centred (cannot happen: the mask is empty) */
            for (i = 0; i < BLOCK; i++) { out[i * s->nch] += s->block_mono[vi][i] * 0.7071f; out[i * s->nch + 1] += s->block_mono[vi][i] * 0.7071f; }
        } else if (!s->steam[s->v[vi].lis]) {
            voice_block(s, vi, out, rev_in);
        }
    }
    if (s->steam[0]) {
        const float *mono[24];
        for (vi = 0; vi < 24; vi++) mono[vi] = s->block_mono[vi];
        for (i = 0; i < NR_SPATIAL_LISTENERS; i++) if (s->steam[i]) nr_steam_block(s->steam[i], mono, out);
    } else if (s->cfg.mode != NR_SPATIAL_OFF && (s->twet > 0.0f || s->wet > 0.0f)) {
        reverb_block(s, rev_in, out);
    }
    bed_block(s, s->pend, out);
    /* into the resampler's input */
    base = s->post_w;
    for (i = 0; i < BLOCK; i++) memcpy(s->post + ((base + (u64)i) % POST_CAP) * (u64)s->nch, out + i * s->nch, sizeof(float) * (size_t)s->nch);
    s->post_w += BLOCK;
}

static u32 process_inner(nr_spatial *s, const nr_spu_frame *in, u32 n, u32 queued, s16 *out, u32 cap);

u32 nr_spatial_process(nr_spatial *s, const nr_spu_frame *in, u32 n, u32 queued, s16 *out, u32 cap)
{
    u64 t0 = nr_time_ns();
    u32 r = process_inner(s, in, n, queued, out, cap);
    s->st.samples += n;
    s->st.ns_process += nr_time_ns() - t0;
    return r;
}

static u32 process_inner(nr_spatial *s, const nr_spu_frame *in, u32 n, u32 queued, s16 *out, u32 cap)
{
    u32 i, o = 0;
    double target = (double)s->cfg.out_rate * 0.05;   /* ~50 ms queued */
    /* clock drift: at most +/-0.5 %, as in audio_sync.c */
    if (queued) {
        double err = clampf((float)(((double)queued - target) / target), -1.0f, 1.0f);
        double want = 1.0 + err * 0.005;
        if (queued > target * 6) {
            /* far too much queued: drop the input of this call */
            return 0;
        }
        s->ratio += (want - s->ratio) * 0.05;
    }
    for (i = 0; i < n; i++) {
        s->pend[s->npend++] = in[i];
        if (s->npend == BLOCK) { process_block(s); s->npend = 0; }
    }
    /* exactly 1:1 (44.1 kHz offline): a copy */
    if (s->step == 1.0 && s->ratio == 1.0 && s->rpos == floor(s->rpos)) {
        while (o < cap && (u64)s->rpos < s->post_w) {
            const float *f = s->post + ((u64)s->rpos % POST_CAP) * (u64)s->nch;
            int c;
            for (c = 0; c < s->nch; c++) {
                float x = f[c], ax = fabsf(x), v;
                if (ax > 0.89f) x = (x < 0 ? -1.0f : 1.0f) * (0.89f + 0.11f * tanhf((ax - 0.89f) / 0.11f));
                v = x * 32767.0f;
                out[o * (u32)s->nch + (u32)c] = (s16)(v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : (int)lrintf(v));
            }
            o++;
            s->rpos += 1.0;
        }
        return o;
    }
    /* resample: output frame at input position rpos (absolute) */
    while (o < cap) {
        double p = s->rpos;
        s64 i0 = (s64)floor(p);
        double frac = p - (double)i0;
        float ph = (float)(frac * RS_PHASES), w;
        int pi = (int)ph, c, t;
        float acc[8] = { 0 };
        if (i0 + RS_TAPS / 2 >= (s64)s->post_w) break;              /* needs input up to i0 + 8 */
        if ((u64)(s->post_w - (u64)(i0 > 0 ? i0 : 0)) > POST_CAP - RS_TAPS) { s->rpos = (double)(s->post_w - BLOCK); continue; }
        w = ph - (float)pi;
        for (t = 0; t < RS_TAPS; t++) {
            s64 idx = i0 + t - (RS_TAPS / 2 - 1);
            float k = s->kern[pi][t] * (1.0f - w) + s->kern[pi + 1][t] * w;
            const float *f;
            if (idx < 0) continue;
            f = s->post + ((u64)idx % POST_CAP) * (u64)s->nch;
            for (c = 0; c < s->nch; c++) acc[c] += f[c] * k;
        }
        for (c = 0; c < s->nch; c++) {
            /* soft knee above -1 dB: the added directions and reflections
             * can sum above the console's own peak level */
            float x = acc[c], ax = fabsf(x), v;
            if (ax > 0.89f) x = (x < 0 ? -1.0f : 1.0f) * (0.89f + 0.11f * tanhf((ax - 0.89f) / 0.11f));
            v = x * 32767.0f;
            out[o * (u32)s->nch + (u32)c] = (s16)(v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : (int)lrintf(v));
        }
        o++;
        s->rpos += s->step * s->ratio;
    }
    return o;
}
