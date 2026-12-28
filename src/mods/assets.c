/* Asset packs: sounds and audio streams (see assets.h). */
#include "assets.h"
#include "../formats/formats.h"
#include "../render/texrep.h"
#include "models.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    u64 hash;
    s16 *pcm;
    u32 len;
} sound;

static struct {
    sound *snd;
    int nsnd, cap;
    bool sorted;
    char dump[1024];
    u64 *dumped;
    int ndumped, cap_dumped;
} g;

void nr_assets_reset(void)
{
    int i;
    for (i = 0; i < g.nsnd; i++) free(g.snd[i].pcm);
    free(g.snd);
    free(g.dumped);
    memset(&g, 0, sizeof(g));
    nr_texrep_reset();
    nr_user_models_reset();
}

void nr_assets_set_dump(const char *dir)
{
    char sub[1100];
    nr_strlcpy(g.dump, dir ? dir : "", sizeof(g.dump));
    if (!g.dump[0]) return;
    nr_mkdir(g.dump);
    nr_path_join(sub, sizeof(sub), g.dump, "sounds");
    nr_mkdir(sub);
    nr_path_join(sub, sizeof(sub), g.dump, "textures");
    nr_mkdir(sub);
    nr_texrep_set_dump(sub);
    nr_path_join(sub, sizeof(sub), g.dump, "models");
    nr_mkdir(sub);
    nr_user_models_set_dump(sub);
    NR_INFO("assets", "dumping textures, sounds and models to %s", g.dump);
}

bool nr_assets_sounds_active(void) { return g.nsnd > 0 || g.dump[0]; }

u64 nr_assets_sample_hash(const u8 *p, u32 n)
{
    u64 h = 0xCBF29CE484222325ull;
    u32 i;
    for (i = 0; i < 4; i++) { h ^= (u8)(n >> (i * 8)); h *= 0x100000001B3ull; }
    for (i = 0; i < n; i++) {
        h ^= (i & 15) == 1 ? (u8)(p[i] & ~7u) : p[i];
        h *= 0x100000001B3ull;
    }
    return h;
}

static int cmp_sound(const void *a, const void *b)
{
    u64 x = ((const sound *)a)->hash, y = ((const sound *)b)->hash;
    return x < y ? -1 : x > y;
}

static bool hex64(const char *s, u64 *out)
{
    u64 v = 0;
    int i;
    for (i = 0; i < 16; i++) {
        char c = s[i];
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return false;
        v = (v << 4) | (u64)d;
    }
    *out = v;
    return true;
}

/* mono PCM of a WAV file */
static s16 *load_wav_mono(const char *base, const char *rel, u32 *len)
{
    u8 *data;
    long n = nr_read_file_under(base, rel, &data, 256u * 1024u * 1024u);
    s16 *pcm, *mono;
    int ch = 0, rate = 0;
    u32 frames = 0, i;
    if (n < 0) return NULL;
    pcm = nr_wav_read(data, (size_t)n, &ch, &rate, &frames);
    free(data);
    if (!pcm) return NULL;
    if (ch == 1) { *len = frames; return pcm; }
    mono = (s16 *)malloc((size_t)frames * sizeof(s16));
    if (mono) for (i = 0; i < frames; i++) mono[i] = (s16)(((s32)pcm[i * 2] + pcm[i * 2 + 1]) / 2);
    free(pcm);
    *len = frames;
    return mono;
}

typedef struct { const char *dir; int added; } dir_ctx;

static void sound_cb(void *user, const char *name, bool is_dir)
{
    dir_ctx *c = (dir_ctx *)user;
    size_t l = strlen(name);
    u64 h;
    s16 *pcm;
    u32 len = 0;
    if (is_dir || l != 20 || nr_strcasecmp(name + 16, ".wav") != 0 || !hex64(name, &h)) return;
    pcm = load_wav_mono(c->dir, name, &len);
    if (!pcm || !len) { NR_WARN("assets", "sounds/%s: not a PCM WAV file (8 or 16-bit, mono or stereo)", name); free(pcm); return; }
    if (g.nsnd == g.cap) {
        int nc = g.cap ? g.cap * 2 : 32;
        sound *ns = (sound *)realloc(g.snd, sizeof(sound) * (size_t)nc);
        if (!ns) { free(pcm); return; }
        g.snd = ns;
        g.cap = nc;
    }
    g.snd[g.nsnd].hash = h;
    g.snd[g.nsnd].pcm = pcm;
    g.snd[g.nsnd].len = len;
    g.nsnd++;
    g.sorted = false;
    c->added++;
}

static void dump_sound(u64 h, const u8 *adpcm, u32 bytes, u16 pitch)
{
    char name[40], path[1200];
    nr_adpcm_state st = { 0, 0 };
    u32 i, n = bytes / 16 * 28, rate = (u32)pitch * 44100u / 4096u;
    s16 *pcm;
    FILE *f;
    int lo = 0, hi = g.ndumped - 1, at;
    /* already written? (sorted list) */
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g.dumped[mid] == h) return;
        if (g.dumped[mid] < h) lo = mid + 1; else hi = mid - 1;
    }
    at = lo;
    if (g.ndumped == g.cap_dumped) {
        int nc = g.cap_dumped ? g.cap_dumped * 2 : 64;
        u64 *nd = (u64 *)realloc(g.dumped, sizeof(u64) * (size_t)nc);
        if (!nd) return;
        g.dumped = nd;
        g.cap_dumped = nc;
    }
    memmove(g.dumped + at + 1, g.dumped + at, sizeof(u64) * (size_t)(g.ndumped - at));
    g.dumped[at] = h;
    g.ndumped++;
    if (rate < 1000) rate = 1000;
    if (rate > 96000) rate = 96000;
    pcm = (s16 *)malloc((size_t)n * sizeof(s16) + 1);
    if (!pcm) return;
    for (i = 0; i * 16 < bytes; i++) nr_adpcm_decode_block(adpcm + i * 16, true, &st, pcm + i * 28);
    snprintf(name, sizeof(name), "%016llx.wav", (unsigned long long)h);
    nr_path_join(path, sizeof(path), g.dump, "sounds");
    nr_path_join(path, sizeof(path), path, name);
    f = nr_fopen(path, "wb");
    if (f) {
        u8 hdr[44];
        memcpy(hdr, "RIFF", 4); nr_wr32(hdr + 4, 36 + n * 2); memcpy(hdr + 8, "WAVEfmt ", 8);
        nr_wr32(hdr + 16, 16); nr_wr16(hdr + 20, 1); nr_wr16(hdr + 22, 1); nr_wr32(hdr + 24, rate);
        nr_wr32(hdr + 28, rate * 2); nr_wr16(hdr + 32, 2); nr_wr16(hdr + 34, 16); memcpy(hdr + 36, "data", 4); nr_wr32(hdr + 40, n * 2);
        fwrite(hdr, 1, 44, f);
        for (i = 0; i < n; i++) { u8 b[2]; nr_wr16(b, (u16)pcm[i]); fwrite(b, 1, 2, f); }
        fclose(f);
    }
    free(pcm);
}

const s16 *nr_assets_sound(void *user, const u8 *adpcm, u32 bytes, u16 pitch, u32 *samples)
{
    u64 h = nr_assets_sample_hash(adpcm, bytes);
    int lo = 0, hi;
    (void)user;
    if (g.dump[0]) dump_sound(h, adpcm, bytes, pitch);
    if (!g.nsnd) return NULL;
    if (!g.sorted) { qsort(g.snd, (size_t)g.nsnd, sizeof(sound), cmp_sound); g.sorted = true; }
    hi = g.nsnd - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g.snd[mid].hash == h) { *samples = g.snd[mid].len; return g.snd[mid].pcm; }
        if (g.snd[mid].hash < h) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}

/* ------------------------------------------------------------ streams */

typedef void (*chunk_fn)(void *user, const char *stream, const char *tag, u8 *chunk, u32 size);

/* the walk of formats/swvr.c: 0x6000-aligned groups, FILL padding */
static void walk_av(u8 *d, u32 len, chunk_fn fn, void *user)
{
    u32 off = 0;
    char name[64] = "";
    while (off + 4 <= len) {
        char tag[5];
        u32 sz;
        tag[0] = (char)d[off + 3]; tag[1] = (char)d[off + 2]; tag[2] = (char)d[off + 1]; tag[3] = (char)d[off]; tag[4] = 0;
        if (strcmp(tag, "FILL") == 0) {
            u32 tb = 0x6000 - (off % 0x6000);
            if (tb >= 8 && len - off < 8) break;
            sz = tb < 8 ? tb : nr_rd32(d + off + 4);
            if (sz < 4 || sz > len - off) break;
            off += sz;
            continue;
        }
        if (off + 8 > len) break;
        sz = nr_rd32(d + off + 4);
        if (sz < 8 || sz > len - off) break;
        if (strcmp(tag, "SWVR") == 0) {
            u32 k;
            memset(name, 0, sizeof(name));
            for (k = 0; k < 63 && 0x14 + k < sz && d[off + 0x14 + k]; k++) name[k] = (char)d[off + 0x14 + k];
            { char *dot = strstr(name, ".stream"); if (dot) *dot = 0; }
        }
        fn(user, name, tag, d + off, sz);
        off += sz;
    }
}

typedef struct {
    const char *want;
    u32 mono, stereo;          /* samples (per channel) found */
    const s16 *fit[3];         /* mono, left, right after fitting */
    u32 at[3];
    nr_adpcm_state st[3];
    bool encode;
} stream_ctx;

static void encode_run(stream_ctx *c, int which, u8 *blk, u32 bytes)
{
    u32 i;
    for (i = 0; i + 16 <= bytes; i += 16) {
        s16 in[28];
        int k;
        for (k = 0; k < 28; k++) in[k] = c->fit[which][c->at[which] + (u32)k];
        nr_adpcm_encode_block(in, blk[i + 1], &c->st[which], blk + i);   /* the flag byte of the original block is kept */
        c->at[which] += 28;
    }
}

static void stream_cb(void *user, const char *stream, const char *tag, u8 *c, u32 sz)
{
    stream_ctx *s = (stream_ctx *)user;
    if (nr_strcasecmp(stream, s->want) != 0) return;
    if (strcmp(tag, "VAGB") == 0 && sz > 0x18) {
        if (s->encode) encode_run(s, 0, c + 0x18, sz - 0x18);
        else s->mono += (sz - 0x18) / 16 * 28;
    } else if (strcmp(tag, "VAGM") == 0 && sz >= 0x1C) {
        u32 per = nr_rd32(c + 0x18);
        if (per > (sz - 0x1C) / 2) return;
        if (s->encode) { encode_run(s, 1, c + 0x1C, per); encode_run(s, 2, c + 0x1C + per, per); }
        else s->stereo += per / 16 * 28;
    }
}

int nr_assets_replace_streams(u8 *data, u32 len, const char *const *names, const s16 *const *pcm, const u32 *frames,
                              const int *channels, const int *rates, int n)
{
    int k, done = 0;
    for (k = 0; k < n; k++) {
        stream_ctx s;
        s16 *buf[3] = { NULL, NULL, NULL };
        int j;
        memset(&s, 0, sizeof(s));
        s.want = names[k];
        walk_av(data, len, stream_cb, &s);
        if (!s.mono && !s.stereo) { NR_WARN("assets", "stream \"%s\" not found in the file", names[k]); continue; }
        /* fit the replacement to the original length (in samples), so it
         * plays for as long as the original at whatever rate the game uses */
        if (s.mono) {
            s16 *mono = (s16 *)malloc((size_t)frames[k] * sizeof(s16));
            buf[0] = (s16 *)malloc((size_t)(s.mono + 28) * sizeof(s16));
            if (mono && buf[0]) {
                u32 i;
                for (i = 0; i < frames[k]; i++)
                    mono[i] = channels[k] == 2 ? (s16)(((s32)pcm[k][i * 2] + pcm[k][i * 2 + 1]) / 2) : pcm[k][i];
                nr_resample_fit(mono, frames[k], 1, 0, buf[0], s.mono);
                memset(buf[0] + s.mono, 0, 28 * sizeof(s16));
            }
            free(mono);
        }
        for (j = 1; j <= 2 && s.stereo; j++) {
            /* music: the song at the stream's rate, cut or padded with silence */
            u64 want = rates[k] > 0 ? (u64)frames[k] * NR_ASSETS_MUSIC_RATE / (u64)rates[k] : frames[k];
            u32 out = want > s.stereo ? s.stereo : (u32)want;
            buf[j] = (s16 *)calloc((size_t)s.stereo + 28, sizeof(s16));
            if (buf[j] && out > 0) nr_resample_fit(pcm[k], frames[k], channels[k], j - 1, buf[j], out);
        }
        if ((s.mono && !buf[0]) || (s.stereo && (!buf[1] || !buf[2]))) { for (j = 0; j < 3; j++) free(buf[j]); continue; }
        for (j = 0; j < 3; j++) s.fit[j] = buf[j];
        s.encode = true;
        walk_av(data, len, stream_cb, &s);
        for (j = 0; j < 3; j++) free(buf[j]);
        done++;
    }
    return done;
}

typedef struct { nr_disc *disc; const char *audio; const char *rel; } av_ctx;
typedef struct { char names[64][64]; int n; } wav_list;

static void wav_cb(void *user, const char *name, bool is_dir)
{
    wav_list *w = (wav_list *)user;
    size_t l = strlen(name);
    if (is_dir || l < 5 || l - 4 >= sizeof(w->names[0]) || nr_strcasecmp(name + l - 4, ".wav") != 0 || w->n >= 64) return;
    memcpy(w->names[w->n], name, l - 4);
    w->names[w->n][l - 4] = 0;
    w->n++;
}

static void av_cb(void *user, const char *name, bool is_dir)
{
    av_ctx *c = (av_ctx *)user;
    char dir[1100], err[256];
    const nr_iso_entry *e = NULL;
    wav_list w;
    const char *names[64];
    s16 *pcm[64];
    u32 frames[64];
    int ch[64], rates[64], i, n = 0, done;
    u8 *data;
    u32 size;
    if (!is_dir || !nr_safe_relative_path(c->audio, name)) return;
    /* the folder is named like the .AV file; it is found anywhere on the disc */
    for (i = 0; i < nr_iso_count(c->disc); i++) {
        const nr_iso_entry *t = nr_iso_get(c->disc, i);
        const char *b = strrchr(t->path, '/');
        b = b ? b + 1 : t->path;
        if (!t->is_dir && nr_strcasecmp(b, name) == 0) { e = t; break; }
    }
    if (!e) { NR_WARN("assets", "mods/%s/audio/%s: no file of that name on the disc", c->rel, name); return; }
    nr_path_join(dir, sizeof(dir), c->audio, name);
    memset(&w, 0, sizeof(w));
    nr_list_dir(dir, wav_cb, &w);
    for (i = 0; i < w.n; i++) {
        char file[80];
        u8 *raw;
        long len;
        snprintf(file, sizeof(file), "%s.wav", w.names[i]);
        len = nr_read_file_under(dir, file, &raw, 256u * 1024u * 1024u);
        if (len < 0) continue;
        pcm[n] = nr_wav_read(raw, (size_t)len, &ch[n], &rates[n], &frames[n]);
        free(raw);
        if (!pcm[n]) { NR_WARN("assets", "mods/%s/audio/%s/%s: not a PCM WAV file", c->rel, name, file); continue; }
        names[n] = w.names[i];
        n++;
    }
    if (!n) return;
    if (!nr_iso_read_file(c->disc, e->path, &data, &size)) { for (i = 0; i < n; i++) free(pcm[i]); return; }
    done = nr_assets_replace_streams(data, size, names, (const s16 *const *)pcm, frames, ch, rates, n);
    if (done && nr_disc_overlay_file(c->disc, e->path, data, size, err, sizeof(err)))
        NR_INFO("assets", "%s: %d stream(s) replaced from mods/%s", e->path, done, c->rel);
    else if (done)
        NR_WARN("assets", "%s: %s", e->path, err);
    free(data);
    for (i = 0; i < n; i++) free(pcm[i]);
}

void nr_assets_load_mod(const char *moddir, const char *rel, nr_disc *disc)
{
    char p[1100];
    if (nr_safe_relative_path(moddir, "sounds")) {
        dir_ctx c;
        nr_path_join(p, sizeof(p), moddir, "sounds");
        c.dir = p;
        c.added = 0;
        if (nr_is_dir(p)) nr_list_dir(p, sound_cb, &c);
        if (c.added) NR_INFO("assets", "mods/%s: %d replacement sound(s)", rel, c.added);
    }
    if (disc && nr_safe_relative_path(moddir, "audio")) {
        av_ctx c;
        nr_path_join(p, sizeof(p), moddir, "audio");
        c.disc = disc; c.audio = p; c.rel = rel;
        if (nr_is_dir(p)) nr_list_dir(p, av_cb, &c);
    }
    if (nr_safe_relative_path(moddir, "textures")) {
        nr_path_join(p, sizeof(p), moddir, "textures");
        if (nr_is_dir(p)) nr_texrep_load_dir(p, rel);
    }
    if (nr_safe_relative_path(moddir, "models")) {
        nr_path_join(p, sizeof(p), moddir, "models");
        if (nr_is_dir(p)) nr_user_models_load_dir(p, rel);
    }
}
