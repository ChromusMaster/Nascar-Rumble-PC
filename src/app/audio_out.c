/* Audio output (see audio_out.h). */
#include "audio_out.h"
#include "app.h"
#include "gamestate.h"
#include "../audio/spatial.h"
#include "../disc/disc.h"
#include "../formats/formats.h"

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

struct nr_audio_out {
    nr_spatial *sp;
    nr_audio_opts opt;
    nr_spu_frame *buf;
    u32 buf_cap;
    /* .TRK files of the disc and the one the game read last */
    struct { u32 lba, nsec; char path[160]; } trk[MAX_TRK];
    int ntrk, seen, loaded;
    bool host_read;
    u32 frame;
};

static void read_hook(void *user, u32 lba)
{
    nr_audio_out *o = (nr_audio_out *)user;
    int i;
    if (o->host_read) return;
    for (i = 0; i < o->ntrk; i++) if (lba >= o->trk[i].lba && lba < o->trk[i].lba + o->trk[i].nsec) { o->seen = i; return; }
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
    o->buf_cap = 8192;
    o->buf = (nr_spu_frame *)malloc(sizeof(nr_spu_frame) * o->buf_cap);
    memset(&cfg, 0, sizeof(cfg));
    cfg.out_rate = o->opt.rate;
    cfg.out_channels = o->opt.channels;
    cfg.mode = o->opt.spatial;
    cfg.raytrace = o->opt.raytrace;
    cfg.engine = o->opt.engine;
    cfg.upmix = o->opt.upmix;
    cfg.reverb_level = (float)o->opt.reverb / 100.0f;
    o->sp = o->buf ? nr_spatial_create(&cfg, err, sizeof(err)) : NULL;
    if (!o->sp || !spu_render_config(a->p, true, o->opt.interp, o->opt.game_reverb)) {
        NR_ERR("audio", "processed output unavailable (%s): the console's stereo output is used", err[0] ? err : "out of memory");
        nr_spatial_destroy(o->sp);
        free(o->buf);
        free(o);
        return NULL;
    }
    if (err[0]) NR_WARN("audio", "%s", err);
    o->opt.channels = nr_spatial_config(o->sp)->out_channels;
    o->opt.engine = nr_spatial_config(o->sp)->engine;
    nr_audio_opts_describe(&o->opt, nr_spatial_engine_name(o->sp), desc, sizeof(desc));
    NR_INFO("audio", "processed output: %s", desc);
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

void nr_audio_out_destroy(nr_audio_out *o, nr_app *a)
{
    nr_spatial_stats st;
    if (!o) return;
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
    if (a && a->disc) nr_disc_set_read_hook(a->disc, NULL, NULL);
    if (a && a->p) spu_render_config(a->p, false, 0, 100);
    nr_spatial_destroy(o->sp);
    free(o->buf);
    free(o);
}

int nr_audio_out_rate(const nr_audio_out *o) { return o->opt.rate; }
int nr_audio_out_channels(const nr_audio_out *o) { return o->opt.channels; }

/* the mesh of the track the game read, in metres */
static void load_mesh(nr_audio_out *o, nr_app *a, int idx)
{
    u8 *buf = NULL, *res;
    u32 sz = 0, rs = 0, i;
    nr_track_mesh m;
    float (*v)[3];
    o->loaded = idx;
    o->host_read = true;
    if (!nr_iso_read_file(a->disc, o->trk[idx].path, &buf, &sz)) { o->host_read = false; return; }
    o->host_read = false;
    res = nr_ctrl_extract(buf, sz, "Ctrk", 0, &rs);
    free(buf);
    if (!res) return;
    if (!nr_ctrk_mesh(res, rs, &m)) { free(res); NR_WARN("audio", "%s: no track mesh", o->trk[idx].path); return; }
    free(res);
    v = (float (*)[3])malloc(sizeof(*v) * m.nv);
    if (v) {
        for (i = 0; i < m.nv; i++) {
            v[i][0] = (float)m.v[i][0] / NR_GS_UNITS_PER_M;
            v[i][1] = (float)m.v[i][1] / NR_GS_UNITS_PER_M;
            v[i][2] = (float)m.v[i][2] / NR_GS_UNITS_PER_M;
        }
        nr_spatial_set_mesh(o->sp, (const float (*)[3])v, m.nv, (const u32 (*)[3])m.tri, m.ntri);
        NR_INFO("audio", "ray tracing on %s: %u triangles", o->trk[idx].path, m.ntri);
        free(v);
    }
    nr_track_mesh_free(&m);
}

void nr_audio_out_frame(nr_audio_out *o, nr_app *a)
{
    nr_gs_camera cam;
    nr_gs_voice gv[24];
    nr_spatial_listener l;
    nr_spatial_source src[24];
    u32 mask = 0;
    int i, k;
    if (!o) return;
    o->frame++;
    memset(&l, 0, sizeof(l));
    memset(src, 0, sizeof(src));
    if (o->opt.spatial != NR_SPATIAL_OFF && nr_gamestate_camera(a->p, 0, &cam) && nr_gamestate_voices(a->p, &cam, gv)) {
        if (o->seen >= 0 && o->seen != o->loaded) load_mesh(o, a, o->seen);
        l.valid = true;
        for (k = 0; k < 3; k++) {
            l.pos[k] = (float)cam.pos[k] / NR_GS_UNITS_PER_M;
            l.right[k] = cam.right[k];
            l.up[k] = cam.up[k];
            l.fwd[k] = cam.fwd[k];
        }
        for (i = 0; i < 24; i++) {
            if (!gv[i].placed) continue;
            src[i].placed = true;
            for (k = 0; k < 3; k++) src[i].pos[k] = (float)gv[i].pos[k] / NR_GS_UNITS_PER_M;
            mask |= 1u << i;
        }
    }
    spu_render_mask(a->p, mask);
    nr_spatial_update(o->sp, &l, src);
}

u32 nr_audio_out_pull(nr_audio_out *o, nr_app *a, u32 queued, s16 *out, u32 cap)
{
    u32 n = spu_pull_render(a->p, o->buf, o->buf_cap);
    return nr_spatial_process(o->sp, o->buf, n, queued, out, cap);
}
