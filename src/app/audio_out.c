/* Audio output (see audio_out.h). */
#include "audio_out.h"
#include "app.h"
#include "gamestate.h"
#include "../audio/spatial.h"
#include "../disc/disc.h"
#include "../formats/formats.h"
#include "../common/thread.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void nr_audio_opts_defaults(nr_audio_opts *o)
{
    memset(o, 0, sizeof(*o));
    o->rate = 44100;
    o->channels = 2;
    o->interp = NR_SPU_INTERP_GAUSSIAN;
    o->game_reverb = 100;
    o->spatial = NR_SPATIAL_OFF;
    o->raytrace = NR_RT_OFF;
    o->engine = NR_AUDIO_ENGINE_OWN;
    o->upmix = false;
    o->reverb = 100;
    o->thread = true;
}

static bool pick(const char *v, const char *const *names, int n, int *out)
{
    int i;
    for (i = 0; i < n; i++) if (nr_strcasecmp(v, names[i]) == 0) { *out = i; return true; }
    return false;
}

bool nr_audio_opt_parse(nr_audio_opts *o, const char *key, const char *v)
{
    static const char *const spatial[] = { "off", "speakers", "headphones" };
    static const char *const rt[] = { "off", "occlusion", "full" };
    static const char *const eng[] = { "own", "steam" };
    static const char *const interp[] = { "gaussian", "cubic" };
    int n;
    if (nr_strcasecmp(key, "output_rate") == 0) {
        n = atoi(v);
        if (n != 44100 && n != 48000 && n != 96000) return false;
        o->rate = n;
        return true;
    }
    if (nr_strcasecmp(key, "channels") == 0) {
        if (nr_strcasecmp(v, "stereo") == 0 || strcmp(v, "2") == 0) o->channels = 2;
        else if (strcmp(v, "5.1") == 0 || strcmp(v, "6") == 0) o->channels = 6;
        else if (strcmp(v, "7.1") == 0 || strcmp(v, "8") == 0) o->channels = 8;
        else return false;
        return true;
    }
    if (nr_strcasecmp(key, "interpolation") == 0) return pick(v, interp, 2, &o->interp);
    if (nr_strcasecmp(key, "spatial") == 0) return pick(v, spatial, 3, &o->spatial);
    if (nr_strcasecmp(key, "raytracing") == 0) return pick(v, rt, 3, &o->raytrace);
    if (nr_strcasecmp(key, "engine") == 0) return pick(v, eng, 2, &o->engine);
    if (nr_strcasecmp(key, "upmix") == 0) { o->upmix = atoi(v) != 0; return true; }
    if (nr_strcasecmp(key, "thread") == 0) { o->thread = atoi(v) != 0; return true; }
    if (nr_strcasecmp(key, "game_reverb") == 0 || nr_strcasecmp(key, "reverb") == 0) {
        n = atoi(v);
        if (n < 0 || n > 200) return false;
        if (nr_strcasecmp(key, "reverb") == 0) o->reverb = n; else o->game_reverb = n;
        return true;
    }
    return false;
}

bool nr_audio_opts_active(const nr_audio_opts *o)
{
    return o->rate != 44100 || o->channels != 2 || o->interp != NR_SPU_INTERP_GAUSSIAN || o->game_reverb != 100 ||
           o->spatial != NR_SPATIAL_OFF;
}

void nr_audio_opts_describe(const nr_audio_opts *o, const char *engine, char *out, size_t n)
{
    static const char *const sp[] = { "no 3D placement", "3D on speakers", "3D on headphones (HRTF)" };
    static const char *const rt[] = { "no ray tracing", "ray-traced occlusion", "ray-traced occlusion, reflections and reverb" };
    snprintf(out, n, "%s, %s, %s engine, %d Hz %s, %s interpolation, console reverb %d%%%s",
             sp[o->spatial], rt[o->raytrace], engine, o->rate,
             o->channels == 8 ? "7.1" : o->channels == 6 ? "5.1" : "stereo",
             o->interp == NR_SPU_INTERP_CUBIC ? "cubic" : "Gaussian", o->game_reverb, o->upmix ? ", upmix" : "");
}

/* ------------------------------------------------------------------ runtime */

#define MAX_TRK 64
#define JOBS 16
#define JOB_FRAMES 4096
#define OUT_FRAMES 65536

/* One emulated frame's worth of work for the audio thread: the SPU's
 * output frames and where the listener and the voices were. */
typedef struct {
    nr_spatial_listener l;
    nr_spatial_source src[24];
    nr_spu_frame f[JOB_FRAMES];
    u32 n, queued;
    /* a new track mesh (owned by the job until the audio thread takes it) */
    float (*mesh_v)[3];
    u32 (*mesh_t)[3];
    u8 *mesh_m;            /* material per triangle (spatial.h NR_MAT_*) */
    u32 mesh_nv, mesh_nt;
    bool has_mesh;
} job;

struct nr_audio_out {
    nr_spatial *sp;
    nr_audio_opts opt;
    int ch;
    /* .TRK files of the disc and the one the game read last */
    struct { u32 lba, nsec; char path[160]; } trk[MAX_TRK];
    int ntrk, seen, loaded;
    bool host_read;
    /* the audio thread (NULL: everything on the emulation thread) */
    nr_worker *w;
    job *jobs;                 /* ring of JOBS, guarded by the worker lock */
    u32 jhead, jtail;          /* written by the emulation thread / taken by the audio thread */
    s16 *out;                  /* processed frames, OUT_FRAMES x ch */
    u32 ohead, otail;
    u64 dropped;
    u32 last_queued;
    s16 *tmp;                  /* the audio thread's output buffer for one job */
};

static void read_hook(void *user, u32 lba)
{
    nr_audio_out *o = (nr_audio_out *)user;
    int i;
    if (o->host_read) return;
    for (i = 0; i < o->ntrk; i++) if (lba >= o->trk[i].lba && lba < o->trk[i].lba + o->trk[i].nsec) { o->seen = i; return; }
}

static u32 out_pending(const nr_audio_out *o) { return (o->ohead + OUT_FRAMES - o->otail) % OUT_FRAMES; }

/* runs one job: on the audio thread, or inline without one */
static void run_job(nr_audio_out *o, job *j)
{
    u32 n, k, cap = JOB_FRAMES * 3;    /* 96 kHz output from 44.1 kHz input fits */
    if (j->has_mesh) {
        nr_spatial_set_mesh(o->sp, (const float (*)[3])j->mesh_v, j->mesh_nv, (const u32 (*)[3])j->mesh_t, j->mesh_nt, j->mesh_m);
        free(j->mesh_v);
        free(j->mesh_t);
        free(j->mesh_m);
        j->mesh_v = NULL;
        j->mesh_t = NULL;
        j->mesh_m = NULL;
        j->has_mesh = false;
    }
    nr_spatial_update(o->sp, &j->l, j->src);
    n = nr_spatial_process(o->sp, j->f, j->n, j->queued, o->tmp, cap);
    if (o->w) nr_worker_lock(o->w);
    for (k = 0; k < n; k++) {
        if ((o->ohead + 1) % OUT_FRAMES == o->otail) { o->dropped += n - k; break; }
        memcpy(o->out + (size_t)o->ohead * (size_t)o->ch, o->tmp + (size_t)k * (size_t)o->ch, sizeof(s16) * (size_t)o->ch);
        o->ohead = (o->ohead + 1) % OUT_FRAMES;
    }
    if (o->w) nr_worker_unlock(o->w);
}

static void worker_fn(void *ctx)
{
    nr_audio_out *o = (nr_audio_out *)ctx;
    for (;;) {
        job *j;
        nr_worker_lock(o->w);
        if (o->jtail == o->jhead) { nr_worker_unlock(o->w); return; }
        j = &o->jobs[o->jtail];
        nr_worker_unlock(o->w);
        run_job(o, j);
        nr_worker_lock(o->w);
        o->jtail = (o->jtail + 1) % JOBS;
        nr_worker_unlock(o->w);
    }
}

nr_audio_out *nr_audio_out_create(nr_app *a)
{
    nr_audio_out *o;
    nr_spatial_cfg cfg;
    char err[300] = "", desc[300];
    int i;
    if (!nr_audio_opts_active(&a->opt.audio)) return NULL;
    o = (nr_audio_out *)calloc(1, sizeof(*o));
    if (!o) return NULL;
    o->opt = a->opt.audio;
    memset(&cfg, 0, sizeof(cfg));
    cfg.out_rate = o->opt.rate;
    cfg.out_channels = o->opt.channels;
    cfg.mode = o->opt.spatial;
    cfg.raytrace = o->opt.raytrace;
    cfg.engine = o->opt.engine;
    cfg.upmix = o->opt.upmix;
    cfg.reverb_level = (float)o->opt.reverb / 100.0f;
    o->sp = nr_spatial_create(&cfg, err, sizeof(err));
    o->jobs = (job *)calloc(JOBS, sizeof(job));
    o->out = (s16 *)malloc(sizeof(s16) * OUT_FRAMES * 8);
    o->tmp = (s16 *)malloc(sizeof(s16) * JOB_FRAMES * 3 * 8);
    if (!o->sp || !o->jobs || !o->out || !o->tmp || !spu_render_config(a->p, true, o->opt.interp, o->opt.game_reverb)) {
        NR_ERR("audio", "processed output unavailable (%s): the console's stereo output is used", err[0] ? err : "out of memory");
        nr_spatial_destroy(o->sp);
        free(o->jobs); free(o->out); free(o->tmp);
        free(o);
        return NULL;
    }
    if (err[0]) NR_WARN("audio", "%s", err);
    o->opt.channels = nr_spatial_config(o->sp)->out_channels;
    o->opt.engine = nr_spatial_config(o->sp)->engine;
    o->ch = o->opt.channels;
    if (o->opt.thread) {
        o->w = nr_worker_new(worker_fn, o);
        if (!o->w) NR_WARN("audio", "no audio thread could start: the processing runs on the emulation thread");
    }
    nr_audio_opts_describe(&o->opt, nr_spatial_engine_name(o->sp), desc, sizeof(desc));
    NR_INFO("audio", "processed output: %s, %s", desc, o->w ? "on its own thread" : "on the emulation thread");
    o->seen = o->loaded = -1;
    if (a->disc && o->opt.spatial != NR_SPATIAL_OFF && o->opt.raytrace != NR_RT_OFF) {
        for (i = 0; i < nr_iso_count(a->disc) && o->ntrk < MAX_TRK; i++) {
            const nr_iso_entry *e = nr_iso_get(a->disc, i);
            size_t l = strlen(e->path);
            if (e->is_dir || l < 4 || nr_strcasecmp(e->path + l - 4, ".TRK") != 0) continue;
            o->trk[o->ntrk].lba = e->lba;
            o->trk[o->ntrk].nsec = (e->size + 2047) / 2048;
            nr_strlcpy(o->trk[o->ntrk].path, e->path, sizeof(o->trk[0].path));
            o->ntrk++;
        }
        nr_disc_set_read_hook(a->disc, read_hook, o);
    }
    return o;
}

void nr_audio_out_sync(nr_audio_out *o)
{
    if (o && o->w) nr_worker_sync(o->w);
}

void nr_audio_out_destroy(nr_audio_out *o, nr_app *a)
{
    nr_spatial_stats st;
    u32 i;
    if (!o) return;
    nr_worker_free(o->w);          /* finishes the queued jobs first */
    o->w = NULL;
    nr_spatial_get_stats(o->sp, &st);
    if (st.frames) {
        double game_s = (double)st.frames / 59.94, rays = (double)(st.rays_occlusion + st.rays_reflection + st.rays_environment);
        double ms_rays = st.ns_rays / 1e6, ms_upd = st.ns_update / 1e6, ms_proc = st.ns_process / 1e6;
        NR_INFO("audio", "measured: %llu frames (%.1f s of game), %.0f rays (occlusion %llu, reflections %llu, environment %llu) = %.0f per frame, %.0f per second",
                (unsigned long long)st.frames, game_s, rays, (unsigned long long)st.rays_occlusion, (unsigned long long)st.rays_reflection,
                (unsigned long long)st.rays_environment, rays / (double)st.frames, rays / game_s);
        NR_INFO("audio", "measured: rays %.1f ms (%.2f us per ray), per-frame update %.1f ms, sample processing %.1f ms; total %.1f ms = %.2f %% of one core over the game time",
                ms_rays, rays > 0 ? st.ns_rays / 1e3 / rays : 0.0, ms_upd, ms_proc, ms_upd + ms_proc, (ms_upd + ms_proc) / (game_s * 10.0));
    }
    if (o->dropped) NR_WARN("audio", "%llu processed frames dropped (output queue full)", (unsigned long long)o->dropped);
    if (a && a->disc) nr_disc_set_read_hook(a->disc, NULL, NULL);
    if (a && a->p) spu_render_config(a->p, false, 0, 100);
    for (i = 0; i < JOBS; i++) { free(o->jobs[i].mesh_v); free(o->jobs[i].mesh_t); free(o->jobs[i].mesh_m); }
    nr_spatial_destroy(o->sp);
    free(o->jobs);
    free(o->out);
    free(o->tmp);
    free(o);
}

int nr_audio_out_rate(const nr_audio_out *o) { return o->opt.rate; }
int nr_audio_out_channels(const nr_audio_out *o) { return o->opt.channels; }

/* Material of each texture region of the track (TTEX), from the mean colour
 * of its texels on its page (Cpag of the same file). NULL when the track
 * has no TTEX; regions whose page cannot be read stay unknown. */
static u8 *region_materials(const u8 *file, u32 size, const u8 *ctrk, u32 clen, u32 *count, u32 *known)
{
    nr_track_tex *t;
    u8 *mat;
    int n = nr_ctrk_textures(ctrk, clen, NULL, 0), p, k;
    *count = *known = 0;
    if (n <= 0) return NULL;
    t = (nr_track_tex *)malloc(sizeof(*t) * (size_t)n);
    mat = (u8 *)calloc((size_t)n, 1);
    if (!t || !mat) { free(t); free(mat); return NULL; }
    nr_ctrk_textures(ctrk, clen, t, n);
    for (p = 0; p < 32; p++) {
        u32 rs = 0;
        u8 *res = NULL;
        nr_image img;
        bool used = false;
        for (k = 0; k < n && !used; k++) used = (t[k].page & 0xFF) == (u32)p;
        if (!used) continue;
        res = nr_ctrl_extract(file, size, "Cpag", p, &rs);
        if (!res) continue;
        if (nr_cpag_decode(res, rs, &img, NULL, NULL, NULL, 0)) {
            for (k = 0; k < n; k++) {
                u8 rgb[3];
                if ((t[k].page & 0xFF) != (u32)p || !nr_track_tex_color(&img, &t[k], rgb)) continue;
                mat[k] = nr_spatial_material(rgb[0], rgb[1], rgb[2]);
                (*known)++;
            }
            nr_image_free(&img);
        }
        free(res);
    }
    free(t);
    *count = (u32)n;
    return mat;
}

/* the mesh of the track the game read, in metres, for the next job */
static void load_mesh(nr_audio_out *o, nr_app *a, int idx, job *j)
{
    u8 *buf = NULL, *res, *regmat;
    u32 sz = 0, rs = 0, i, nreg = 0, known = 0, per[NR_MAT_COUNT] = { 0 };
    nr_track_mesh m;
    o->loaded = idx;
    o->host_read = true;
    if (!nr_iso_read_file(a->disc, o->trk[idx].path, &buf, &sz)) { o->host_read = false; return; }
    o->host_read = false;
    res = nr_ctrl_extract(buf, sz, "Ctrk", 0, &rs);
    if (!res) { free(buf); return; }
    if (!nr_ctrk_mesh(res, rs, &m)) { free(res); free(buf); NR_WARN("audio", "%s: no track mesh", o->trk[idx].path); return; }
    regmat = region_materials(buf, sz, res, rs, &nreg, &known);
    free(res);
    free(buf);
    j->mesh_v = (float (*)[3])malloc(sizeof(*j->mesh_v) * m.nv);
    j->mesh_t = (u32 (*)[3])malloc(sizeof(*j->mesh_t) * m.ntri);
    j->mesh_m = (u8 *)calloc(m.ntri ? m.ntri : 1, 1);
    if (j->mesh_m) {
        for (i = 0; i < m.ntri; i++) {
            u32 r = m.tex[i] & NR_TRACK_TEX_INDEX;
            u8 mt = regmat && r < nreg ? regmat[r] : NR_MAT_UNKNOWN;
            if (mt == NR_MAT_SOIL) {
                /* earth-coloured faces steeper than 45 degrees are rock
                 * (canyon walls), not loose soil */
                const s32 *p0 = m.v[m.tri[i][0]], *p1 = m.v[m.tri[i][1]], *p2 = m.v[m.tri[i][2]];
                double e1[3], e2[3], n[3], len;
                int k;
                for (k = 0; k < 3; k++) { e1[k] = (double)p1[k] - p0[k]; e2[k] = (double)p2[k] - p0[k]; }
                n[0] = e1[1] * e2[2] - e1[2] * e2[1];
                n[1] = e1[2] * e2[0] - e1[0] * e2[2];
                n[2] = e1[0] * e2[1] - e1[1] * e2[0];
                len = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                if (len > 0 && fabs(n[1]) / len < 0.7071) mt = NR_MAT_HARD;
            }
            j->mesh_m[i] = mt;
            per[mt]++;
        }
    }
    free(regmat);
    if (j->mesh_v && j->mesh_t && j->mesh_m) {
        for (i = 0; i < m.nv; i++) {
            j->mesh_v[i][0] = (float)m.v[i][0] / NR_GS_UNITS_PER_M;
            j->mesh_v[i][1] = (float)m.v[i][1] / NR_GS_UNITS_PER_M;
            j->mesh_v[i][2] = (float)m.v[i][2] / NR_GS_UNITS_PER_M;
        }
        memcpy(j->mesh_t, m.tri, sizeof(*j->mesh_t) * m.ntri);
        j->mesh_nv = m.nv;
        j->mesh_nt = m.ntri;
        j->has_mesh = true;
        NR_INFO("audio", "ray tracing on %s: %u triangles (hard %u, soil %u, vegetation %u, water %u, unknown %u; %u of %u texture regions read)",
                o->trk[idx].path, m.ntri, per[NR_MAT_HARD], per[NR_MAT_SOIL], per[NR_MAT_VEGETATION], per[NR_MAT_WATER],
                per[NR_MAT_UNKNOWN], known, nreg);
    } else {
        free(j->mesh_v); free(j->mesh_t); free(j->mesh_m);
        j->mesh_v = NULL; j->mesh_t = NULL; j->mesh_m = NULL;
    }
    nr_track_mesh_free(&m);
}

void nr_audio_out_frame(nr_audio_out *o, nr_app *a)
{
    nr_gs_camera cam;
    nr_gs_voice gv[24];
    u32 mask = 0;
    int i, k;
    bool first = true;
    if (!o) return;
    for (;;) {
        job *j;
        if (o->w) {
            /* a free slot: the audio thread is never more than JOBS frames behind */
            nr_worker_lock(o->w);
            while ((o->jhead + 1) % JOBS == o->jtail) {
                nr_worker_unlock(o->w);
                nr_worker_sync(o->w);
                nr_worker_lock(o->w);
            }
            j = &o->jobs[o->jhead];
            nr_worker_unlock(o->w);
        } else {
            j = &o->jobs[0];
        }
        if (first) {
            j->has_mesh = false;
            memset(&j->l, 0, sizeof(j->l));
            memset(j->src, 0, sizeof(j->src));
            if (o->opt.spatial != NR_SPATIAL_OFF && nr_gamestate_camera(a->p, 0, &cam) && nr_gamestate_voices(a->p, &cam, gv)) {
                if (o->seen >= 0 && o->seen != o->loaded) load_mesh(o, a, o->seen, j);
                j->l.valid = true;
                for (k = 0; k < 3; k++) {
                    j->l.pos[k] = (float)cam.pos[k] / NR_GS_UNITS_PER_M;
                    j->l.right[k] = cam.right[k];
                    j->l.up[k] = cam.up[k];
                    j->l.fwd[k] = cam.fwd[k];
                }
                for (i = 0; i < 24; i++) {
                    if (!gv[i].placed) continue;
                    j->src[i].placed = true;
                    for (k = 0; k < 3; k++) j->src[i].pos[k] = (float)gv[i].pos[k] / NR_GS_UNITS_PER_M;
                    mask |= 1u << i;
                }
            }
            spu_render_mask(a->p, mask);
        } else if (o->w) {
            /* more samples than one job holds: the same scene, no new mesh */
            const job *prev = &o->jobs[(o->jhead + JOBS - 1) % JOBS];
            j->l = prev->l;
            memcpy(j->src, prev->src, sizeof(j->src));
            j->has_mesh = false;
        }
        j->n = spu_pull_render(a->p, j->f, JOB_FRAMES);
        j->queued = o->last_queued;
        if (!o->w) { run_job(o, j); if (j->n < JOB_FRAMES) return; first = false; continue; }
        nr_worker_lock(o->w);
        o->jhead = (o->jhead + 1) % JOBS;
        nr_worker_unlock(o->w);
        nr_worker_kick(o->w);
        if (j->n < JOB_FRAMES) return;
        first = false;
    }
}

u32 nr_audio_out_pull(nr_audio_out *o, nr_app *a, u32 queued, s16 *out, u32 cap)
{
    u32 n = 0;
    (void)a;
    if (o->w) nr_worker_lock(o->w);
    while (n < cap && o->otail != o->ohead) {
        memcpy(out + (size_t)n * (size_t)o->ch, o->out + (size_t)o->otail * (size_t)o->ch, sizeof(s16) * (size_t)o->ch);
        o->otail = (o->otail + 1) % OUT_FRAMES;
        n++;
    }
    /* the drift control sees what waits at the device and in this queue */
    o->last_queued = queued ? queued + out_pending(o) : 0;
    if (o->w) nr_worker_unlock(o->w);
    return n;
}
