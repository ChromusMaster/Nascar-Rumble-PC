/* Compares the renderers with each other and with pictures of an earlier
 * build, without showing a window, within a share of the graphics card and of
 * the processor (25% unless told otherwise).
 *
 *   nr_render_check [options] cases.txt [name...]
 *     --gpu N          share of the card in any second, in percent (default 20; 0 = no limit)
 *     --cpu N          share of the processors (default 25; 0 = no limit)
 *     --save DIR       writes the last picture of every case and renderer
 *     --ref DIR        compares with pictures written by --save: not a pixel may differ
 *     --out DIR        writes the pictures of what failed
 *     --height N       lines of the pictures (default 720)
 *     --lead N         fields run before the first one drawn (default 90)
 *     --last N         with --save: also the pictures of the last N fields, each in a folder of its own
 *     --fresh 1        starts the renderers again for every case (slower; the pictures must be the same)
 *   NR_DISC            the user's own disc image (.cue)
 *   NR_TEST_CACHE      folder for snapshots of the game, made on the first run.
 *                      They hold game data: never publish them
 *
 * What makes it light: the game runs once per case and every renderer draws
 * the same frames of it, from a snapshot taken shortly before; only the
 * frames that lead to the picture are drawn (temporal effects need a few);
 * after each frame the card is waited for, so its work is known, and the
 * next one waits until it fits into the share of the last second. Two renderers of a case may
 * differ in a setting ("d3d12+rt_dxr=0"): both draw at the same clock of the
 * card, so their times can be compared even though it runs slowly. */
#define SDL_MAIN_HANDLED
#include "play.h"
#include "app/app.h"
#include "app/scene_light.h"
#include "common/paths.h"
#include "common/thread.h"
#include "platform/nr_sdl.h"
#include "platform/present.h"
#include "render/scenefx.h"
#include "render/upscale.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef NR_SDL3
#include <SDL3/SDL_main.h>
#else
#include <SDL_main.h>
#endif

#define LEAD 90           /* --lead: fields run before the first one drawn: tyre marks, the ride of the cars */
#define TARGETS 12
#define STRAY 32          /* pixels of a picture that may pass the tolerance: the APIs round the edge of a
                           * polygon or of a texel differently now and then (1 in 20,000 pixels) */
#define WORDS 120
/* Mesa without a card (llvmpipe, lavapipe) rounds them differently a little more often */
static int stray(const nr_vbackend *b) { return strstr(b->description, "llvmpipe") ? STRAY * 10 : STRAY; }

/* tolerance: largest difference allowed; db: instead, how close the last
 * picture has to come to the first renderer's (upscalers against a
 * supersampled picture) */
typedef struct { char name[64], script[64], renderers[300], options[1500]; int frame, drawn, tolerance, line; double db; } rcase;

typedef struct {
    char label[120], api[16];
    SDL_Window *win;
    nr_vbackend vb;
    bool open, used, synced;
    int w, h;
    double last[2];       /* seconds the last field took, with and without 3D */
    double ms[2];         /* fields with and without 3D */
    int n[2];
    int worst, over;      /* largest difference to the first renderer; most pixels of a picture above the tolerance */
} target;

static target g_t[TARGETS];
static int g_failed, g_checked;
static bool g_fresh;
static int g_height = 720;
static struct { char key[80]; u32 crc; } g_vram[64];
static int g_nvram;

/* ------------------------------------------------------------ the card rests */

#define SECOND 1000000000ull
static double g_share = 0.20, g_longest, g_worked;
static struct { u64 from, to; } g_work[512];      /* what it did last; a ring */
static unsigned g_nwork;

static double seconds(u64 a, u64 b) { return (double)(b - a) / 1e9; }

/* seconds of work since `from` */
static double card_used(u64 from)
{
    double sum = 0;
    unsigned i;
    for (i = 0; i < NR_ARRAY_COUNT(g_work); i++)
        if (g_work[i].to > from) sum += seconds(g_work[i].from > from ? g_work[i].from : from, g_work[i].to);
    return sum;
}

/* Before work that takes about `next` seconds: waits until the second that
 * ends with it holds no more than the share. Work longer than the share
 * waits until it is alone in its second. */
static void card_rest(double next)
{
    if (g_share <= 0) return;
    if (next > g_share) next = g_share;
    while (card_used(nr_time_ns() + (u64)(next * 1e9) - SECOND) > g_share - next) nr_sleep_ms(2);
}

static double card_worked(u64 t0)
{
    u64 t1 = nr_time_ns();
    double t = seconds(t0, t1);
    g_work[g_nwork].from = t0;
    g_work[g_nwork].to = t1;
    g_nwork = (g_nwork + 1u) % NR_ARRAY_COUNT(g_work);
    g_worked += t;
    if (t > g_longest) g_longest = t;
    return t;
}

/* ------------------------------------------------------------ cases */

static int g_lead = LEAD, g_last;

static char *trim(char *s)
{
    char *e = s + strlen(s);
    while (*s == ' ' || *s == '\t') s++;
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
    return s;
}

/* name | script | frame | drawn | tolerance | renderers | options */
static int read_cases(const char *path, rcase *c, int max)
{
    FILE *f = nr_fopen(path, "r");
    char line[2600];
    int n = 0, no = 0;
    if (!f) { fprintf(stderr, "cannot read %s\n", path); return -1; }
    while (n < max && fgets(line, sizeof(line), f)) {
        char *part[7], *p = trim(line);
        int k = 0;
        no++;
        if (!*p || *p == '#') continue;
        while (k < 7) {
            char *bar = strchr(p, '|');
            part[k++] = p;
            if (!bar) break;
            *bar = 0;
            p = bar + 1;
        }
        if (k != 7) { fprintf(stderr, "%s:%d: seven columns are needed\n", path, no); fclose(f); return -1; }
        nr_strlcpy(c[n].name, trim(part[0]), sizeof(c[n].name));
        nr_strlcpy(c[n].script, trim(part[1]), sizeof(c[n].script));
        c[n].frame = atoi(part[2]);
        c[n].drawn = atoi(part[3]);
        c[n].tolerance = atoi(part[4]);
        c[n].db = strstr(part[4], "dB") ? atof(part[4]) : 0.0;
        if (c[n].db > 0.0) c[n].tolerance = 255;
        nr_strlcpy(c[n].renderers, trim(part[5]), sizeof(c[n].renderers));
        nr_strlcpy(c[n].options, trim(part[6]), sizeof(c[n].options));
        c[n].line = no;
        if (c[n].frame <= g_lead + c[n].drawn || c[n].drawn < 2) { fprintf(stderr, "%s:%d: frame or drawn out of range\n", path, no); fclose(f); return -1; }
        n++;
    }
    fclose(f);
    return n;
}

static int split(char *s, char **w, int max)
{
    int n = 0;
    char *p = strtok(s, " \t");
    while (p && n < max) { w[n++] = p; p = strtok(NULL, " \t"); }
    return n;
}

/* ------------------------------------------------------------ the game */

typedef struct { const char *script; int upto, best; } search;
static void find_state(void *user, const char *name, bool is_dir)
{
    search *s = (search *)user;
    size_t l = strlen(s->script);
    int f;
    if (is_dir || strncmp(name, s->script, l) != 0 || name[l] != '_') return;
    f = atoi(name + l + 1);
    if (f > s->best && f <= s->upto) s->best = f;
}

/* One field of the game; its sound is not played. The light is baked by a
 * thread: waiting for it after every field makes a picture depend on the
 * game alone, not on how fast the thread was. */
static void field(nr_app *a)
{
    static s16 drop[2048 * 2];
    nr_app_frame(a);
    while (spu_pull_audio(a->p, drop, 2048) > 0) { }
    if (a->light) nr_scene_light_sync(a->light);
}

/* script "drive-L.T": a race on track T of locale L (both from 0), chosen in
 * the menus and driven by tests/play.c, which steers along the road */
static bool drive_to(nr_app *a, const char *script, int from)
{
    static const u8 k_open[5] = { 1, 2, 1, 1, 1 };            /* Pro, every locale, the three bonus tracks */
    if (!a->frame) {
        play_mode m = { KIND_SINGLE, CLASS_ROOKIE, script[6] - '0', script[8] - '0' };
        int i;
        if (!play_boot(a)) return false;
        for (i = 0; i < 5; i++) psx_ram_w8(a->p, PLAY_PROGRESS + (u32)i, k_open[i]);
        if (!play_choose(a, &m)) return false;
    }
    if ((int)a->frame < from) play_drive(a, from - (int)a->frame);
    return (int)a->frame == from;
}

/* starts the game at `from`: from the snapshot of that frame, or runs there
 * from the nearest one before (or from power-on) and keeps it */
static bool start(nr_app *a, const rcase *c, const char *scripts, const char *disc, int from)
{
    static char script[1200], state[1200], opts[1500];
    const char *cache = getenv("NR_TEST_CACHE");
    char *argv[WORDS + 16], *w[WORDS], none[] = "", name[128];
    search s;
    int argc = 0, i, n;
    const bool drive = strlen(c->script) == 9 && strncmp(c->script, "drive-", 6) == 0;
    memset(a, 0, sizeof(*a));
    snprintf(name, sizeof(name), "%s.txt", c->script);
    nr_path_join(script, sizeof(script), scripts, name);
    nr_strlcpy(opts, c->options, sizeof(opts));
    n = split(opts, w, WORDS);
    argv[argc++] = (char *)"nr_render_check";
    argv[argc++] = (char *)disc;
    argv[argc++] = (char *)"--config"; argv[argc++] = none;      /* not the settings of whoever runs this */
    argv[argc++] = (char *)"--memcard1"; argv[argc++] = none;
    if (!drive) { argv[argc++] = (char *)"--input-script"; argv[argc++] = script; }
    for (i = 0; i < n; i++) argv[argc++] = w[i];
    nr_options_default(&a->opt);
    if (!nr_options_parse(&a->opt, argc, argv)) return false;
    a->opt.log_level = NR_LOG_WARN;
    s.script = c->script; s.upto = from; s.best = 0;
    /* a pack knows a texture from the moment the game uploads it: from
     * power-on, recorded all the way */
    if (a->opt.mods_extra[0]) cache = NULL;
    if (cache && *cache) nr_list_dir(cache, find_state, &s);
    if (s.best) {
        snprintf(name, sizeof(name), "%s_%d.nrs", c->script, s.best);
        nr_path_join(state, sizeof(state), cache, name);
        nr_strlcpy(a->opt.state_load_path, state, sizeof(a->opt.state_load_path));
    }
    if (!nr_app_start(a)) return false;
    nr_app_watch_tracks(a);
    if (a->opt.mods_extra[0]) { a->gpu_backend = true; nr_app_set_gfx(a, &a->opt.gfx); }
    if ((int)a->frame < from) {
        fprintf(stderr, "  no snapshot of %s at frame %d: running from %d\n", c->script, from, (int)a->frame);
        if (drive && !drive_to(a, c->script, from)) { fprintf(stderr, "  %s is not at frame %d\n", c->script, from); return false; }
        while ((int)a->frame < from && !a->p->halted) { field(a); if (a->rec) nr_rlist_clear(a->rec); }
        if (cache && *cache) {
            snprintf(name, sizeof(name), "%s_%d.nrs", c->script, from);
            nr_path_join(state, sizeof(state), cache, name);
            if (!nr_app_save_state(a, state)) fprintf(stderr, "  cannot write %s\n", state);
        }
    }
    /* from here on as in the window (main_sdl.c) */
    a->gpu_backend = true;
    nr_app_set_gfx(a, &a->opt.gfx);
    return !a->p->halted;
}

/* ------------------------------------------------------------ renderers */

static void close_target(target *t)
{
    if (t->open) t->vb.shutdown(&t->vb);
    if (t->win) SDL_DestroyWindow(t->win);
    memset(t, 0, sizeof(*t));
}

/* a renderer of an earlier case, already started, comes to place i */
static void reuse_target(int i, const char *label)
{
    size_t l = strcspn(label, "+");
    int k;
    for (k = i; k < TARGETS; k++) {
        if (g_t[k].open && strlen(g_t[k].api) == l && strncmp(g_t[k].api, label, l) == 0) {
            target t = g_t[k];
            g_t[k] = g_t[i];
            g_t[i] = t;
            return;
        }
    }
}

/* "d3d12+rt_dxr=0": kept from case to case; false: this one cannot be used */
static bool open_target(target *t, const char *label, const nr_app *a)
{
    char word[300], *p, *next, err[700] = "";
    nr_gfx_settings g = a->opt.gfx;
    int h = g_height, w = g.aspect == GFX_AR_16_9 ? (h * 16 + 8) / 9 : h * 4 / 3;
    nr_strlcpy(word, label, sizeof(word));
    next = strchr(word, '+');
    if (next) *next++ = 0;
    while ((p = next) != NULL) {
        char *eq;
        next = strchr(p, '+');
        if (next) *next++ = 0;
        eq = strchr(p, '=');
        if (eq) *eq++ = 0;
        if (!eq || (!nr_scene_parse(&g.scene, p, eq) && !nr_gfx_parse(&g, p, eq))) { fprintf(stderr, "  %s: unknown setting %s\n", label, p); return false; }
    }
    if (strcmp(word, "d3d12") != 0 && strcmp(word, "vulkan") != 0) g.upscaler = GFX_UPSCALER_OFF;
    if (g.upscaler != GFX_UPSCALER_OFF) g.fsr1 = false;
    nr_upscale_plan(&g, w, h, 8);
    nr_video_fit_settings(&g, word);
    if (t->open && (strcmp(t->api, word) != 0 || t->w != w || t->h != h)) close_target(t);
    nr_strlcpy(t->label, label, sizeof(t->label));
    t->ms[0] = t->ms[1] = 0;
    t->n[0] = t->n[1] = t->worst = 0;
    t->over = 0;
    t->synced = false;
    t->last[0] = t->last[1] = 0.25;      /* not known yet */
    card_rest(0.02);
    if (t->open) {
        u64 t0 = nr_time_ns();
        bool ok = t->vb.configure(&t->vb, &g);
        card_worked(t0);
        if (ok && t->vb.upscaler_failed) { fprintf(stderr, "  %s: the upscaler does not work here\n", label); return false; }
        if (ok) return true;
        close_target(t);
        nr_strlcpy(t->label, label, sizeof(t->label));
    }
    if (!nr_video_create(word, &t->vb)) { fprintf(stderr, "  %s: not on this platform\n", word); return false; }
    if (t->vb.needs_gl_window) {
        int k;
        for (k = 0; k < TARGETS; k++) if (g_t[k].open && g_t[k].vb.needs_gl_window) { fprintf(stderr, "  %s: only one OpenGL renderer at a time\n", label); return false; }
    }
    t->vb.offscreen = true;
    t->win = nr_sdl_hidden_window(w, h, t->vb.needs_gl_window);
    if (!t->win) { fprintf(stderr, "  %s: no window: %s\n", word, SDL_GetError()); return false; }
    if (!t->vb.init(&t->vb, t->vb.needs_gl_window || t->vb.needs_vk_window ? (void *)t->win : nr_sdl_native_window(t->win), &g, err, sizeof(err))) {
        fprintf(stderr, "  %s: %s\n", word, err);
        if (t->vb.impl) t->vb.shutdown(&t->vb);
        SDL_DestroyWindow(t->win);
        memset(t, 0, sizeof(*t));
        return false;
    }
    if (t->vb.upscaler_failed) fprintf(stderr, "  %s: the upscaler does not work here\n", label);
    nr_strlcpy(t->api, word, sizeof(t->api));
    t->open = true;
    t->w = w; t->h = h;
    return true;
}

static bool draw(target *t, nr_app *a)
{
    nr_vpresent pr;
    const int k = a->rec->nview ? 0 : 1;
    u64 t0;
    card_rest(t->last[k]);
    t0 = nr_time_ns();
    if (!t->synced) { t->vb.sync(&t->vb, a->p->gpu.vram); t->synced = true; }
    else t->vb.execute(&t->vb, a->rec);
    nr_present_fill(a, &t->vb, t->w, t->h, true, &pr);
    t->vb.capture_next = true;      /* reading the picture back waits until the card is done */
    t->vb.cap_w = 0;
    t->vb.present(&t->vb, &pr);
    t->last[k] = card_worked(t0);
    t->ms[k] += t->last[k] * 1e3;
    t->n[k]++;
    return !t->vb.device_lost && t->vb.cap_w > 0;
}

/* ------------------------------------------------------------ pictures */

static void compare(const u32 *a, const u32 *b, int n, int tolerance, int *worst, int *over)
{
    int i, k, m = 0, c = 0;
    for (i = 0; i < n; i++) {
        int d = 0;
        if (((a[i] ^ b[i]) & 0xFFFFFFu) == 0) continue;
        for (k = 0; k < 24; k += 8) {
            int e = (int)((a[i] >> k) & 255u) - (int)((b[i] >> k) & 255u);
            if (e < 0) e = -e;
            if (e > d) d = e;
        }
        if (d > m) m = d;
        c += d > tolerance;
    }
    if (m > *worst) *worst = m;
    if (c > *over) *over = c;
}

/* how close two pictures are, in decibels (over 40: hard to tell apart) */
static double closeness(const u32 *a, const u32 *b, int n)
{
    double sum = 0.0;
    int i, k;
    for (i = 0; i < n; i++) for (k = 0; k < 24; k += 8) {
        double e = (double)((a[i] >> k) & 255u) - (double)((b[i] >> k) & 255u);
        sum += e * e;
    }
    return sum > 0.0 ? 10.0 * log10(65025.0 * 3.0 * (double)n / sum) : 99.0;
}

static void picture_path(char *out, size_t n, const char *dir, const rcase *c, const target *t)
{
    char name[260], *p;
    snprintf(name, sizeof(name), "%.63s_%.119s.png", c->name, t->label);
    for (p = name; *p; p++) if (*p == '=' || *p == '+') *p = '-';
    nr_path_join(out, n, dir, name);
}

static bool same_as_file(const rcase *c, const target *t, const char *dir)
{
    char path[1300];
    u8 *d = NULL;
    u32 *px;
    long n;
    int w = 0, h = 0, worst = 0, over = 0;
    picture_path(path, sizeof(path), dir, c, t);
    n = nr_read_file(path, &d);
    if (n <= 0) { if (n == 0) free(d); printf("    %-22s no picture to compare with\n", t->label); return true; }
    px = nr_read_png(d, (size_t)n, &w, &h);
    free(d);
    if (!px || w != t->vb.cap_w || h != t->vb.cap_h) { free(px); printf("    %-22s FAILED: the earlier picture has another size\n", t->label); return false; }
    compare(px, t->vb.cap_px, w * h, 0, &worst, &over);
    free(px);
    if (worst) printf("    %-22s FAILED: %d pixels differ from the earlier build, by up to %d\n", t->label, over, worst);
    return worst == 0;
}

/* ------------------------------------------------------------ a case */

/* the console's memory does not depend on what is drawn: the same script and
 * frame give the same VRAM in every case */
static bool same_vram(const rcase *c, const nr_app *a)
{
    char key[80];
    u32 crc = nr_crc32(0, a->p->gpu.vram, PSX_VRAM_W * PSX_VRAM_H * 2);
    int i;
    if (a->opt.gfx.widescreen) return true;      /* the game itself shows more */
    snprintf(key, sizeof(key), "%s %d", c->script, c->frame);
    for (i = 0; i < g_nvram; i++) if (strcmp(g_vram[i].key, key) == 0) return g_vram[i].crc == crc;
    if (g_nvram < (int)NR_ARRAY_COUNT(g_vram)) { nr_strlcpy(g_vram[g_nvram].key, key, sizeof(key)); g_vram[g_nvram++].crc = crc; }
    return true;
}

#ifdef NR_VULKAN
#define K_VULKAN " vulkan"
#else
#define K_VULKAN ""
#endif

static void run_case(const rcase *c, const char *scripts, const char *disc, const char *save, const char *ref, const char *out)
{
    nr_app a;
    char list[300], *w[TARGETS];
    int n, i, f, open = 0;
    bool ok = true;
    u64 t0 = nr_time_ns(), emu = 0;
    printf("%s\n", c->name);
    g_checked++;
    if (!start(&a, c, scripts, disc, c->frame - c->drawn - g_lead)) {
        printf("  FAILED: the game does not start\n");
        g_failed++;
        nr_app_shutdown(&a);
        return;
    }
#ifdef _WIN32
    nr_strlcpy(list, strcmp(c->renderers, "all") == 0 ? "d3d11 d3d12 d3d10 opengl d3d9" K_VULKAN : c->renderers, sizeof(list));
#else
    nr_strlcpy(list, strcmp(c->renderers, "all") == 0 ? "opengl" K_VULKAN : c->renderers, sizeof(list));
#endif
    n = split(list, w, TARGETS);
#ifndef _WIN32
    {
        /* what exists on this system; the first one left is what the others are compared with */
        int k = 0;
        for (i = 0; i < n; i++) if (strncmp(w[i], "d3d", 3) != 0) w[k++] = w[i];
        n = k;
        if (n < 2) printf("  nothing to compare on this system\n");
        if (!n) { nr_app_shutdown(&a); return; }
    }
#endif
    for (i = 0; i < TARGETS; i++) { if (g_fresh) close_target(&g_t[i]); g_t[i].used = false; }
    nr_fx_restart();     /* the renderers stay from the case before; what they saw does not */
    for (i = 0; i < n; i++) {
        reuse_target(i, w[i]);
        g_t[i].used = open_target(&g_t[i], w[i], &a);
        if (g_t[i].used) open++;
        else ok = false;
    }
    while ((int)a.frame < c->frame - c->drawn && !a.p->halted) field(&a);
    for (f = 0; f < c->drawn && open && !a.p->halted; f++) {
        u64 t1 = nr_time_ns();
        const target *first = NULL;
        field(&a);
        emu += nr_time_ns() - t1;
        if (!a.rec) { printf("  FAILED: these options draw nothing on the card\n"); ok = false; break; }
        for (i = 0; i < n; i++) {
            target *t = &g_t[(i + f) % n];      /* another one first each time: fair times */
            if (t->used && !draw(t, &a)) { printf("  FAILED: %s: no picture (the card was lost?)\n", t->label); t->used = false; ok = false; open--; }
        }
        for (i = 0; i < n; i++) {
            target *t = &g_t[i];
            if (!t->used) continue;
            if (!first) first = t;
            else if (t->vb.cap_w == first->vb.cap_w && t->vb.cap_h == first->vb.cap_h) compare(first->vb.cap_px, t->vb.cap_px, t->vb.cap_w * t->vb.cap_h, c->tolerance, &t->worst, &t->over);
            else { t->worst = 255; t->over = t->vb.cap_w * t->vb.cap_h; }
        }
        for (i = 0; save && f >= c->drawn - g_last && i < n; i++) {
            char dir[1100], path[1300];
            snprintf(dir, sizeof(dir), "%.1000s/%d", save, f);
            (void)nr_mkdir(dir);
            picture_path(path, sizeof(path), dir, c, &g_t[i]);
            if (g_t[i].used) nr_write_png(path, g_t[i].vb.cap_px, g_t[i].vb.cap_w, g_t[i].vb.cap_h);
        }
    }
    if (a.p->halted) { printf("  FAILED: the game stopped: %s\n", a.p->halt_reason); ok = false; }
    if (!same_vram(c, &a)) { printf("  FAILED: the console's VRAM differs from the other cases of this frame\n"); ok = false; }
    for (i = 0; i < n; i++) {
        target *t = &g_t[i];
        double rest = t->n[1] ? t->ms[1] / t->n[1] : 0.0, ms = t->n[0] ? t->ms[0] / t->n[0] - rest : rest;
        bool good = t->over <= stray(&t->vb);
        char path[1300];
        if (!t->used) continue;
        if (c->db > 0.0 && i > 0 && g_t[0].used && t->vb.cap_w == g_t[0].vb.cap_w && t->vb.cap_h == g_t[0].vb.cap_h) {
            double db = closeness(g_t[0].vb.cap_px, t->vb.cap_px, t->vb.cap_w * t->vb.cap_h);
            good = db >= c->db;
            printf("    %-22s %.2f dB from the first (%.2f asked)  %6.2f ms per 3D frame%s\n", t->label, db, c->db, ms, good ? "" : "  FAILED");
        } else printf("    %-22s max %3d, %d pixels above %d  %6.2f ms per %s%s\n", t->label, t->worst, t->over, c->tolerance, ms, t->n[0] ? "3D frame" : "field", good ? "" : "  FAILED");
        if (ref && !same_as_file(c, t, ref)) good = false;
        if (save) { picture_path(path, sizeof(path), save, c, t); if (!nr_write_png(path, t->vb.cap_px, t->vb.cap_w, t->vb.cap_h)) { printf("    cannot write %s\n", path); good = false; } }
        if (!good && out) { picture_path(path, sizeof(path), out, c, t); nr_write_png(path, t->vb.cap_px, t->vb.cap_w, t->vb.cap_h); }
        if (!good) ok = false;
    }
    printf("  %s in %.1f s; the game and its geometry: %.1f ms per field\n", ok ? "ok" : "FAILED", seconds(t0, nr_time_ns()), (double)emu / 1e6 / c->drawn);
    fflush(stdout);
    if (!ok) g_failed++;
    nr_app_shutdown(&a);
}

int main(int argc, char **argv)
{
    static rcase cases[96];
    const char *disc = getenv("NR_DISC"), *file = NULL, *save = NULL, *ref = NULL, *out = NULL, *want[64];
    char scripts[1100], *slash;
    int i, k, n, nwant = 0, cpu = 25;
    u64 t0 = nr_time_ns();
    nr_utf8_args(&argc, &argv);
    nr_paths_init();
    for (i = 1; i < argc; i++) {
        const char *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (strncmp(argv[i], "--", 2) != 0) { if (!file) file = argv[i]; else if (nwant < 64) want[nwant++] = argv[i]; continue; }
        if (!v) { file = NULL; break; }
        if (strcmp(argv[i], "--gpu") == 0) g_share = atoi(v) / 100.0;
        else if (strcmp(argv[i], "--cpu") == 0) cpu = atoi(v);
        else if (strcmp(argv[i], "--save") == 0) save = v;
        else if (strcmp(argv[i], "--ref") == 0) ref = v;
        else if (strcmp(argv[i], "--out") == 0) out = v;
        else if (strcmp(argv[i], "--height") == 0) g_height = atoi(v) >= 240 && atoi(v) <= 2160 ? atoi(v) : 720;
        else if (strcmp(argv[i], "--fresh") == 0) g_fresh = atoi(v) != 0;
        else if (strcmp(argv[i], "--lead") == 0) g_lead = atoi(v) < 0 ? 0 : atoi(v);
        else if (strcmp(argv[i], "--last") == 0) g_last = atoi(v);
        else { file = NULL; break; }
        i++;
    }
    if (!file) { fprintf(stderr, "nr_render_check [--gpu N] [--cpu N] [--save DIR] [--ref DIR] [--out DIR] [--height N] [--fresh 1] cases.txt [name...]\n"); return 2; }
    if (!disc || !*disc) { fprintf(stderr, "set NR_DISC to the path of your disc image\n"); return 2; }
    if (g_share < 0 || g_share > 1) g_share = 0.20;
    if (cpu > 0) nr_cpu_limit(cpu);
    nr_log_set_level(NR_LOG_WARN);
    n = read_cases(file, cases, 64);
    if (n <= 0) return 2;
    nr_strlcpy(scripts, file, sizeof(scripts));
    slash = strrchr(scripts, '/');
    if (strrchr(scripts, '\\') > slash) slash = strrchr(scripts, '\\');
    if (slash) slash[1] = 0; else scripts[0] = 0;
    nr_strlcpy(scripts + strlen(scripts), "scripts", sizeof(scripts) - strlen(scripts));
    if (save && !nr_is_dir(save)) nr_mkdir(save);
    if (out && !nr_is_dir(out)) nr_mkdir(out);
    SDL_SetMainReady();
    if (!nr_sdl_init(SDL_INIT_VIDEO)) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 2; }
    for (i = 0; i < n; i++) {
        bool go = nwant == 0;
        for (k = 0; k < nwant; k++) go = go || strcmp(want[k], cases[i].name) == 0;
        if (go) run_case(&cases[i], scripts, disc, save, ref, out);
    }
    for (i = 0; i < TARGETS; i++) close_target(&g_t[i]);
    SDL_Quit();
    printf("render check: %d cases, %d failed, %.0f s; the card worked %.1f s (%.0f%%), at most %.0f ms at once\n", g_checked, g_failed,
           seconds(t0, nr_time_ns()), g_worked, g_worked / seconds(t0, nr_time_ns()) * 100.0, g_longest * 1e3);
    return g_failed || !g_checked ? 1 : 0;
}
