/* Audio output (see audio_out.h). */
#include "audio_out.h"
#include "app.h"
#include "gamestate.h"
#include "../audio/spatial.h"
#include "trackmesh.h"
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

#define JOBS 16
#define JOB_FRAMES 4096
#define OUT_FRAMES 65536

/* One emulated frame's worth of work for the audio thread: the SPU's
 * output frames and where the listener and the voices were. */
typedef struct {
    nr_spatial_listener l[NR_SPATIAL_LISTENERS];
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
    int loaded;                /* track file whose mesh is in use (trackmesh.h), -1 none */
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
    nr_spatial_update(o->sp, j->l, j->src);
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
    o->loaded = -1;
    if (o->opt.spatial != NR_SPATIAL_OFF && o->opt.raytrace != NR_RT_OFF && !a->tracks) nr_app_watch_tracks(a);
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

/* the mesh of the track the game read, in metres, for the next job */
static void load_mesh(nr_audio_out *o, nr_app *a, int idx, job *j)
{
    nr_trackmesh m;
    o->loaded = idx;
    if (!nr_trackfiles_mesh(a->tracks, idx, "audio", &m)) return;
    j->mesh_v = m.v; j->mesh_t = m.tri; j->mesh_m = m.mat;
    j->mesh_nv = m.nv; j->mesh_nt = m.ntri;
    j->has_mesh = true;
}

void nr_audio_out_frame(nr_audio_out *o, nr_app *a)
{
    nr_gs_camera cam[NR_SPATIAL_LISTENERS];
    nr_gs_voice gv[24];
    u32 mask = 0;
    int i, k, n;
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
            memset(j->l, 0, sizeof(j->l));
            memset(j->src, 0, sizeof(j->src));
            /* one listener per player: in a split screen the game plays every
             * sound twice, for each of them */
            for (n = 0; o->opt.spatial != NR_SPATIAL_OFF && n < NR_SPATIAL_LISTENERS; n++) if (!nr_gamestate_camera(a->p, n, &cam[n])) break;
            if (n && nr_gamestate_voices(a->p, cam, n, gv)) {
                int seen = o->opt.raytrace != NR_RT_OFF ? nr_trackfiles_seen(a->tracks) : -1;
                if (seen >= 0 && seen != o->loaded) load_mesh(o, a, seen, j);
                for (i = 0; i < n; i++) {
                    j->l[i].valid = true;
                    for (k = 0; k < 3; k++) {
                        j->l[i].pos[k] = (float)cam[i].pos[k] / NR_GS_UNITS_PER_M;
                        j->l[i].right[k] = cam[i].right[k];
                        j->l[i].up[k] = cam[i].up[k];
                        j->l[i].fwd[k] = cam[i].fwd[k];
                    }
                }
                for (i = 0; i < 24; i++) {
                    if (!gv[i].placed || gv[i].player >= n) continue;
                    j->src[i].placed = true;
                    j->src[i].listener = gv[i].player;
                    for (k = 0; k < 3; k++) j->src[i].pos[k] = (float)gv[i].pos[k] / NR_GS_UNITS_PER_M;
                    mask |= 1u << i;
                }
            }
            spu_render_mask(a->p, mask);
        } else if (o->w) {
            /* more samples than one job holds: the same scene, no new mesh */
            const job *prev = &o->jobs[(o->jhead + JOBS - 1) % JOBS];
            memcpy(j->l, prev->l, sizeof(j->l));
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
