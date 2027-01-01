/* nrlauncher - the program players start.
 *
 * Every engine setting is chosen here and written to nrengine.ini; "Play!"
 * starts the engine window (nrengine) with a launcher session token, and the
 * engine refuses to run without one (it opens the launcher instead).
 * Interface languages: see l10n.h. No game file is read beyond identifying
 * the user's disc image, and nothing is ever written to it. */
#include "lui.h"
#include "l10n.h"
#include "../app/app.h"
#include "../common/paths.h"
#include "../common/proc.h"
#include "../common/crash.h"
#include "../disc/discsel.h"
#include "../input/input.h"
#include "../render/postfx.h"
#include "../render/upscale.h"
#include "../audio/spatial.h"
#include "../audio/steamaudio.h"
#include "../render/fsr1.h"
#include "../render/cas.h"
#include "../platform/sysinfo.h"

#include "../platform/nr_sdl.h"
#ifdef NR_SDL3
#include <SDL3/SDL_main.h>
#endif

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include "../platform/win32/winutil.h"
#endif

#ifndef NR_VERSION_STRING
#define NR_VERSION_STRING "dev"
#endif

#define LW 960
#define LH 640

enum { TAB_GENERAL, TAB_GRAPHICS, TAB_EFFECTS, TAB_SCENE, TAB_AUDIO, TAB_CONTROLS, TAB_ADVANCED, TAB_COUNT };

typedef struct {
    nr_options o;
    nr_port_config port[2];
    char ini[1100];
} settings;

typedef struct {
    SDL_Window *win;
    SDL_Renderer *ren;
    SDL_Texture *tex;
    int tw, th;
    lui u;
    settings st;
    int tab;
    char status[512];
    u32 status_color;
    /* discs */
    nr_disc_list discs;
    char custom_disc[1024];
    /* game languages found in mods/Language */
    char langs[32][64];
    int nlangs;
    /* other mods: mods/<category>/<name> (packs, cheats) */
    char mods[16][96];
    int nmods;
    /* files for the scene effects: scene/ in the data folder */
    char skies[16][260], luts[16][260];
    int nskies, nluts;
    int scene_page;
    /* controllers */
    nr_input_device dev[NR_MAX_INPUT_DEVICES];
    int ndev;
    int ctl_player;
    nr_pad *pad;
    char pad_for[160];
    bool no_motors;             /* the vibration test found none */
    int capture_mode;          /* 0 none, 1 keyboard, 2 controller */
    int capture_button;
    u32 capture_start;
    bool kb_state[SDL_SCANCODE_COUNT];
    /* file browser (non-Windows) */
    bool browsing;
    char bdir[1024];
    char bent[256][256];
    bool bent_dir[256];
    int nbent;
    int bscroll;
    /* preview */
    u32 *test_src, *test_dst;
    /* engine */
    nr_proc *engine;
    bool running;
    bool font_warned;
    int autoplay;              /* test hook: 1 = press Play on this frame */
    nr_sysinfo si;
} launcher;

/* ------------------------------------------------------------ settings */

static void settings_load(settings *s)
{
    const char *argv[3];
    nr_config *c;
    nr_strlcpy(s->ini, nr_default_config_path(), sizeof(s->ini));
    nr_options_default(&s->o);
    argv[0] = "nrlauncher"; argv[1] = "--config"; argv[2] = s->ini;
    nr_options_parse(&s->o, 3, (char **)argv);
    c = nr_config_load(s->ini);
    nr_port_config_load(&s->port[0], c, 0);
    nr_port_config_load(&s->port[1], c, 1);
    nr_config_free(c);
}

static const char *const k_scal[] = { "integer", "nearest", "bilinear", "sharp", "lanczos" };
static const char *const k_ar[] = { "4:3", "stretch", "16:9" };

static bool g_put_ok;   /* false once one setting could not be written */

static void put(const settings *s, const char *key, const char *fmt, ...)
{
    char b[1100];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    if (!nr_config_update_file(s->ini, key, b)) g_put_ok = false;
}

static bool settings_save(const settings *s)
{
    const nr_options *o = &s->o;
    const nr_gfx_settings *g = &o->gfx;
    g_put_ok = true;
    put(s, "game.disc", "%s", o->cfg_disc);
    put(s, "game.disc_image", "%s", o->cfg_disc_image);
    put(s, "game.language", "%s", o->language);
    put(s, "mods.load", "%s", o->mods_extra);
    put(s, "game.verify", "%d", o->verify ? 1 : 0);
    if (o->lost_truck) put(s, "game.lost_truck", "%d", o->lost_truck); else put(s, "game.lost_truck", "off");
    put(s, "game.lost_lines", "%d", o->lost_lines ? 1 : 0);
    put(s, "memcard.slot1", "%s", o->memcard_path[0]);
    put(s, "memcard.slot2", "%s", o->memcard_path[1]);
    put(s, "video.renderer", "%s", o->renderer);
    put(s, "video.fullscreen", "%d", o->fullscreen ? 1 : 0);
    put(s, "video.scale", "%d", o->scale);
    put(s, "video.vsync", "%d", g->vsync ? 1 : 0);
    if (o->fps_mode) put(s, "video.fps", "%d", o->fps_mode); else put(s, "video.fps", "original");
    put(s, "video.show_fps", "%d", o->show_fps ? 1 : 0);
    put(s, "video.internal_resolution", "%d", g->internal_scale);
    put(s, "video.antialiasing", "%d", g->antialias);
    put(s, "video.true_color", "%d", g->true_color ? 1 : 0);
    put(s, "video.dithering", "%d", g->dithering ? 1 : 0);
    put(s, "video.texture_filter", "%s", nr_gfx_filter_name(g->texture_filter));
    put(s, "video.sprite_filter", "%s", nr_gfx_filter_name(g->sprite_filter));
    put(s, "video.film_smoothing", "%d", g->film_smoothing ? 1 : 0);
    put(s, "video.scaling", "%s", g->fsr1 ? "fsr1" : k_scal[g->scaling]);
    put(s, "video.fsr1_sharpness", "%.2f", (double)g->fsr1_sharpness);
    put(s, "video.aspect", "%s", k_ar[g->aspect % 3]);
    put(s, "video.post_fx", "%s", nr_gfx_fx_name(g->post_fx));
    put(s, "video.post_fx_strength", "%.2f", (double)g->post_fx_strength);
    put(s, "video.tonemap", "%s", nr_gfx_tonemap_name(g->tonemap));
    put(s, "video.brightness", "%.2f", (double)g->brightness);
    put(s, "video.contrast", "%.2f", (double)g->contrast);
    put(s, "video.saturation", "%.2f", (double)g->saturation);
    put(s, "video.gamma", "%.2f", (double)g->gamma);
    put(s, "video.pgxp", "%d", g->pgxp ? 1 : 0);
    put(s, "video.widescreen", "%d", g->widescreen ? 1 : 0);
    put(s, "video.msaa", "%d", g->msaa);
    put(s, "video.fxaa", "%d", g->fxaa ? 1 : 0);
    put(s, "video.anisotropy", "%d", g->anisotropy);
    put(s, "video.cas", "%d", g->cas ? 1 : 0);
    put(s, "video.cas_sharpness", "%.2f", (double)g->cas_sharpness);
    put(s, "video.upscaler", "%s", nr_upscaler_name(g->upscaler));
    put(s, "video.upscale_mode", "%s", nr_upscale_mode_name(g->upscale_mode));
    put(s, "video.dlss_model", "%s", nr_dlss_model_name(g->dlss_model));
    put(s, "video.frame_gen", "%s", nr_frame_gen_name(g->frame_gen));
    {
        /* [scene]: every setting by its name */
        int k;
        for (k = 0; nr_scene_keys[k]; k++) {
            char key[64], v[300];
            snprintf(key, sizeof(key), "scene.%s", nr_scene_keys[k]);
            if (nr_scene_format(&g->scene, nr_scene_keys[k], v, sizeof(v))) put(s, key, "%s", v);
        }
        put(s, "scene.preset", "%s", "");     /* the settings above say it all */
    }
    {
        static const char *const sp[] = { "off", "speakers", "headphones" }, *const rt[] = { "off", "occlusion", "full" };
        const nr_audio_opts *au = &o->audio;
        put(s, "audio.spatial", "%s", sp[au->spatial % 3]);
        put(s, "audio.raytracing", "%s", rt[au->raytrace % 3]);
        put(s, "audio.engine", "%s", au->engine == NR_AUDIO_ENGINE_STEAM ? "steam" : "own");
        put(s, "audio.output_rate", "%d", au->rate);
        put(s, "audio.channels", "%s", au->channels == 8 ? "7.1" : au->channels == 6 ? "5.1" : "stereo");
        put(s, "audio.upmix", "%d", au->upmix ? 1 : 0);
        put(s, "audio.interpolation", "%s", au->interp == NR_SPU_INTERP_CUBIC ? "cubic" : "gaussian");
        put(s, "audio.game_reverb", "%d", au->game_reverb);
        put(s, "audio.reverb", "%d", au->reverb);
    }
    put(s, "input.port2", "%d", o->pad2 ? 1 : 0);
    {
        static const char *const k_type[3] = { "auto", "digital", "dualshock" };
        put(s, "pad1.type", "%s", k_type[o->pad_type[0]]);
        put(s, "pad2.type", "%s", k_type[o->pad_type[1]]);
    }
    nr_port_config_save(&s->port[0], s->ini, 0);
    nr_port_config_save(&s->port[1], s->ini, 1);
    put(s, "engine.native_overrides", "%d", o->natives ? 1 : 0);
    put(s, "engine.native_trials", "%d", o->native_trials ? 1 : 0);
    put(s, "engine.gpu_timing_model", "%d", o->gpu_instant ? 0 : 1);
    put(s, "engine.cpu_overclock", "%d", o->cpu_overclock);
    put(s, "engine.physics_step", "%s", o->physics_step == 60 ? "60" : o->physics_step == 30 ? "30" : o->physics_step == 0 ? "original" : "auto");
    if (o->physics_parts == 0 || o->physics_parts == NR_PARTS_FINE) put(s, "engine.physics_parts", "%s", o->physics_parts ? "fine" : "original");
    else put(s, "engine.physics_parts", "%d", o->physics_parts);
    put(s, "engine.threads", "%d", o->threads);
    put(s, "engine.cpu_limit", "%d", o->cpu_limit);
    put(s, "engine.gpu_limit", "%d", o->gpu_limit);
    put(s, "debug.log_level", "%d", o->log_level);
    put(s, "launcher.language", "%s", l10n_get(l10n_current())->code);
    return g_put_ok;
}

/* ------------------------------------------------------------ helpers */

static void NR_PRINTF(3, 4) set_status(launcher *L, u32 color, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(L->status, sizeof(L->status), fmt, ap);
    va_end(ap);
    L->status_color = color;
}

/* the same with a text of the launcher, see l10n_fill */
static void set_status_text(launcher *L, u32 color, int id, const char *a, const char *b)
{
    l10n_fill(L->status, sizeof(L->status), id, a, b);
    L->status_color = color;
}

static void open_folder(const char *path)
{
    if (!nr_is_dir(path)) nr_mkdir(path);
#ifdef _WIN32
    nr_win_open_folder(path);
#else
    {
        const char *argv[3];
        char err[256];
        nr_proc *p;
        argv[0] = "/usr/bin/xdg-open"; argv[1] = path; argv[2] = NULL;
        p = nr_proc_spawn(argv, NULL, NULL, err, sizeof(err));
        if (p) nr_proc_free(p);
    }
#endif
}

static void scan_discs(launcher *L)
{
    nr_disc_scan(L->st.o.gamedata_dir, &L->discs);
}

typedef struct { launcher *L; } lang_ctx;
static void lang_cb(void *user, const char *name, bool is_dir)
{
    launcher *L = ((lang_ctx *)user)->L;
    int i;
    if (!is_dir || L->nlangs >= 32) return;
    for (i = 0; i < L->nlangs; i++) if (strcmp(L->langs[i], name) == 0) return;
    nr_strlcpy(L->langs[L->nlangs++], name, sizeof(L->langs[0]));
}

static void scan_languages(launcher *L)
{
    const char *bases[4];
    int i;
    lang_ctx c;
    c.L = L;
    L->nlangs = 0;
    bases[0] = "."; bases[1] = nr_data_dir(); bases[2] = nr_exe_folder(); bases[3] = nr_share_dir();
    for (i = 0; i < 4; i++) {
        char m[1100], d[1200];
        nr_path_join(m, sizeof(m), bases[i], "mods");
        nr_path_join(d, sizeof(d), m, "Language");
        nr_list_dir(d, lang_cb, &c);
    }
}

typedef struct { launcher *L; const char *cat; const char *dir; } mod_ctx;
static void mod_name_cb(void *user, const char *name, bool is_dir)
{
    mod_ctx *c = (mod_ctx *)user;
    char rel[96];
    int i;
    if (!is_dir || c->L->nmods >= 16 || strlen(c->cat) + strlen(name) + 2 > sizeof(rel)) return;
    if (snprintf(rel, sizeof(rel), "%s/%s", c->cat, name) >= (int)sizeof(rel)) return;
    for (i = 0; i < c->L->nmods; i++) if (strcmp(c->L->mods[i], rel) == 0) return;
    nr_strlcpy(c->L->mods[c->L->nmods++], rel, sizeof(c->L->mods[0]));
}

static void mod_cat_cb(void *user, const char *name, bool is_dir)
{
    mod_ctx *c = (mod_ctx *)user, sub;
    char d[1300];
    if (!is_dir || nr_strcasecmp(name, "Language") == 0) return;
    sub = *c;
    sub.cat = name;
    nr_path_join(d, sizeof(d), c->dir, name);
    nr_list_dir(d, mod_name_cb, &sub);
}

static void scan_mods(launcher *L)
{
    const char *bases[4];
    int i;
    L->nmods = 0;
    bases[0] = "."; bases[1] = nr_data_dir(); bases[2] = nr_exe_folder(); bases[3] = nr_share_dir();
    for (i = 0; i < 4; i++) {
        char m[1100];
        mod_ctx c;
        nr_path_join(m, sizeof(m), bases[i], "mods");
        c.L = L; c.cat = ""; c.dir = m;
        nr_list_dir(m, mod_cat_cb, &c);
    }
}

typedef struct { launcher *L; const char *dir; } file_ctx;
static void scene_file_cb(void *user, const char *name, bool is_dir)
{
    file_ctx *c = (file_ctx *)user;
    size_t l = strlen(name);
    char p[1300];
    if (is_dir) return;
    nr_path_join(p, sizeof(p), c->dir, name);
    if (strlen(p) >= sizeof(c->L->skies[0])) return;
    if (l > 4 && nr_strcasecmp(name + l - 4, ".hdr") == 0 && c->L->nskies < 16) nr_strlcpy(c->L->skies[c->L->nskies++], p, sizeof(c->L->skies[0]));
    if (l > 5 && nr_strcasecmp(name + l - 5, ".cube") == 0 && c->L->nluts < 16) nr_strlcpy(c->L->luts[c->L->nluts++], p, sizeof(c->L->luts[0]));
}

static void scan_scene_files(launcher *L)
{
    char d[1100];
    file_ctx c;
    L->nskies = L->nluts = 0;
    nr_path_join(d, sizeof(d), nr_data_dir(), "scene");
    c.L = L; c.dir = d;
    nr_list_dir(d, scene_file_cb, &c);
}

/* is rel in the comma separated list? */
static bool mod_on(const char *list, const char *rel)
{
    const char *p = list;
    size_t l = strlen(rel);
    while (*p) {
        const char *e = strchr(p, ',');
        size_t n;
        while (*p == ' ') p++;
        n = e ? (size_t)(e - p) : strlen(p);
        while (n && p[n - 1] == ' ') n--;
        if (n == l && strncmp(p, rel, l) == 0) return true;
        if (!e) break;
        p = e + 1;
    }
    return false;
}

static void scan_devices(launcher *L)
{
    L->ndev = nr_input_list(L->dev, NR_MAX_INPUT_DEVICES);
}

/* opens the device configured for the shown player (for capture/test) */
static void ensure_pad(launcher *L)
{
    const char *want = L->st.port[L->ctl_player].device;
    if (L->pad && strcmp(L->pad_for, want) == 0) return;
    nr_pad_close(L->pad);
    L->no_motors = false;
    L->pad = nr_pad_open(want, L->ctl_player);
    nr_strlcpy(L->pad_for, want, sizeof(L->pad_for));
}

/* ------------------------------------------------------------ layout */

#define ROW_H 40
#define COL1 32
#define COL2 496
#define LABEL_W 206
#define CTRL_W 240

static int row_y(int r) { return 150 + r * ROW_H; }

/* draws a label in the space left of the controls: one line at 15 px, or
 * one/two lines at 13 px when it does not fit (works for CJK too: lines are
 * broken at spaces when there are any, otherwise between characters) */
static void label_box(launcher *L, int x, int y, int w, const char *t)
{
    lui *u = &L->u;
    int px15 = lui_px(u, 15), px13 = lui_px(u, 13), W = lui_px(u, w), X = lui_px(u, x), Y = lui_px(u, y);
    char a[256], b[256];
    size_t i, cut = 0, n = strlen(t);
    if (lt_width(px15, t) <= W) { lui_text_px(u, X, Y + lui_px(u, 8), px15, LUI_DIM, t); return; }
    if (lt_width(px13, t) <= W) { lui_text_px(u, X, Y + lui_px(u, 9), px13, LUI_DIM, t); return; }
    /* longest prefix that fits, preferring a break at a space */
    for (i = 1; i <= n && i < sizeof(a); i++) {
        if (i < n && ((unsigned char)t[i] & 0xC0) == 0x80) continue;      /* inside a UTF-8 sequence */
        memcpy(a, t, i);
        a[i] = 0;
        if (lt_width(px13, a) > W) break;
        cut = i;
    }
    if (cut == 0) cut = 1;
    for (i = cut; i > 0; i--) if (t[i] == ' ') { cut = i; break; }
    memcpy(a, t, cut);
    a[cut] = 0;
    nr_strlcpy(b, t + cut + (t[cut] == ' ' ? 1 : 0), sizeof(b));
    lui_text_px(u, X, Y + lui_px(u, 0), px13, LUI_DIM, a);
    lui_text_fit(u, X, Y + lui_px(u, 15), px13, LUI_DIM, b, W);
}

static void label(launcher *L, int col, int r, const char *t) { label_box(L, col, row_y(r), LABEL_W - 10, t); }

static lui_rect ctrl(launcher *L, int col, int r) { return lui_r(&L->u, col + LABEL_W, row_y(r), CTRL_W, 30); }

/* choices, part: see lui_help */
static int combo_row(launcher *L, int col, int r, const char *lab, const char *help, const char *choices, const int *part, const char *const *items, int n, int cur)
{
    label(L, col, r, lab);
    lui_help(&L->u, lab, help, choices, part);
    return lui_combo(&L->u, ctrl(L, col, r), items, n, cur);
}

static bool toggle_row(launcher *L, int col, int r, const char *lab, const char *help, const char *choices, bool v)
{
    label(L, col, r, lab);
    lui_help(&L->u, lab, help, choices, NULL);
    return lui_toggle(&L->u, ctrl(L, col, r), v, T(S_YES), T(S_NO));
}

/* lists whose first item is one thing and all others another */
static const int *first_and_others(void)
{
    static int part[NR_MAX_CANDIDATES + 40];
    int i;
    for (i = 1; i < (int)NR_ARRAY_COUNT(part); i++) part[i] = 1;
    return part;
}

/* ------------------------------------------------------------ tabs */

static int disc_index(launcher *L, int ncands)
{
    const nr_options *o = &L->st.o;
    int i;
    if (o->cfg_disc[0]) {
        for (i = 0; i < ncands; i++) if (strcmp(L->discs.c[i].path, o->cfg_disc) == 0) return 1 + i;
        return 1 + ncands;              /* custom path */
    }
    if (o->cfg_disc_image[0])
        for (i = 0; i < ncands; i++) if (nr_strcasecmp(L->discs.c[i].name, o->cfg_disc_image) == 0) return 1 + i;
    return 0;
}

static void update_disc_status(launcher *L)
{
    char path[1024], how[256];
    nr_disc_candidate c;
    if (!nr_disc_resolve("", L->st.o.cfg_disc, L->st.o.cfg_disc_image, &L->discs, path, sizeof(path), how, sizeof(how))) {
        set_status(L, LUI_RED, "%s", T(S_STATUS_NODISC));
        return;
    }
    if (!nr_disc_probe(path, &c)) { set_status_text(L, LUI_RED, S_STATUS_BAD, T(S_DISC_UNREADABLE), NULL); return; }
    if (c.status == NR_CAND_OK) set_status_text(L, LUI_GREEN, S_STATUS_READY, "SLUS-01068", NULL);
    else set_status_text(L, LUI_RED, S_STATUS_BAD, c.status == NR_CAND_OTHER_GAME ? T(S_DISC_OTHER) : T(S_DISC_UNREADABLE), NULL);
}

static void browse_open(launcher *L, const char *dir);

static void choose_disc_file(launcher *L)
{
#ifdef _WIN32
    char path[1024];
    void *hwnd = nr_sdl_native_window(L->win);
    if (nr_win_open_file(hwnd, T(S_BROWSE_TITLE), path, sizeof(path))) {
        nr_strlcpy(L->st.o.cfg_disc, path, sizeof(L->st.o.cfg_disc));
        L->st.o.cfg_disc_image[0] = 0;
        update_disc_status(L);
    }
#else
    char d[1100];
    nr_path_join(d, sizeof(d), nr_data_dir(), "gamedata");
    browse_open(L, nr_is_dir(d) ? d : (getenv("HOME") ? getenv("HOME") : "/"));
#endif
}

static int limit_row(launcher *L, int col, int r, const char *lab, const char *help, const char *choices, int percent)
{
    static const int v[4] = { 0, 75, 50, 25 };
    const char *items[4];
    int i, c = 0;
    items[0] = T(S_NO_LIMIT); items[1] = T(S_LIMIT_75); items[2] = T(S_LIMIT_50); items[3] = T(S_LIMIT_25);
    for (i = 0; i < 4; i++) if (v[i] == percent) c = i;
    return v[combo_row(L, col, r, lab, help, choices, NULL, items, 4, c)];
}

static void tab_general(launcher *L)
{
    nr_options *o = &L->st.o;
    const char *items[NR_MAX_CANDIDATES + 3];
    char lab[NR_MAX_CANDIDATES + 1][320];
    static int part[NR_MAX_CANDIDATES + 3];
    int n = 0, i, cur, sel;
    /* disc */
    items[n++] = T(S_DISC_AUTO);
    for (i = 0; i < L->discs.n; i++) {
        snprintf(lab[i], sizeof(lab[i]), "%s  (%s)", L->discs.c[i].name,
                 L->discs.c[i].status == NR_CAND_OK ? T(S_DISC_OK) : L->discs.c[i].status == NR_CAND_OTHER_GAME ? T(S_DISC_OTHER) : T(S_DISC_UNREADABLE));
        items[n++] = lab[i];
    }
    cur = disc_index(L, L->discs.n);
    if (cur == 1 + L->discs.n) { nr_strlcpy(lab[NR_MAX_CANDIDATES], nr_path_basename(o->cfg_disc), sizeof(lab[0])); items[n++] = lab[NR_MAX_CANDIDATES]; }
    items[n++] = T(S_DISC_BROWSE);
    label(L, COL1, 0, T(S_DISC));
    for (i = 0; i < n; i++) part[i] = i == 0 ? 0 : i == n - 1 ? 2 : 1;
    lui_help(&L->u, T(S_DISC), T(S_H_DISC), T(S_C_DISC), part);
    sel = lui_combo(&L->u, lui_r(&L->u, COL1 + LABEL_W, row_y(0), 700, 30), items, n, cur);
    if (sel != cur) {
        if (sel == n - 1) choose_disc_file(L);
        else if (sel == 0) { o->cfg_disc[0] = 0; o->cfg_disc_image[0] = 0; }
        else if (sel <= L->discs.n) { o->cfg_disc[0] = 0; nr_strlcpy(o->cfg_disc_image, L->discs.c[sel - 1].name, sizeof(o->cfg_disc_image)); }
        update_disc_status(L);
    }
    lui_help(&L->u, T(S_BTN_OPEN_GAMEDATA), T(S_H_GAMEDATA), NULL, NULL);
    if (lui_button(&L->u, lui_r(&L->u, COL1 + LABEL_W, row_y(1), 236, 30), T(S_BTN_OPEN_GAMEDATA), false)) {
        char d[1100];
        nr_path_join(d, sizeof(d), nr_data_dir(), "gamedata");
        open_folder(d);
    }
    lui_help(&L->u, T(S_BTN_RESCAN), T(S_H_RESCAN), NULL, NULL);
    if (lui_button(&L->u, lui_r(&L->u, COL1 + LABEL_W + 248, row_y(1), 160, 30), T(S_BTN_RESCAN), false)) {
        scan_discs(L);
        update_disc_status(L);
    }
    /* left column */
    {
        const char *disp[2];
        disp[0] = T(S_WINDOWED); disp[1] = T(S_FULLSCREEN);
        o->fullscreen = combo_row(L, COL1, 3, T(S_DISPLAY), T(S_H_DISPLAY), T(S_C_DISPLAY), NULL, disp, 2, o->fullscreen ? 1 : 0) == 1;
    }
    {
        static const char *const sizes[] = { "640 x 480 (2x)", "960 x 720 (3x)", "1280 x 960 (4x)", "1600 x 1200 (5x)", "1920 x 1440 (6x)" };
        int c = o->scale - 2;
        if (c < 0) c = 0;
        if (c > 4) c = 4;
        o->scale = 2 + combo_row(L, COL1, 4, T(S_WINDOW_SIZE), T(S_H_WINDOW_SIZE), T(S_C_WINDOW_SIZE), NULL, sizes, 5, c);
    }
    {
        const char *fps[4];
        static const int modes[4] = { 0, 30, 20, 60 };
        int c = 0;
        fps[0] = T(S_FPS_ORIGINAL); fps[1] = T(S_FPS_30); fps[2] = T(S_FPS_20); fps[3] = T(S_FPS_60);
        for (i = 0; i < 4; i++) if (modes[i] == o->fps_mode) c = i;
        o->fps_mode = modes[combo_row(L, COL1, 5, T(S_FPS), T(S_H_FPS), T(S_C_FPS), NULL, fps, 4, c)];
    }
    o->show_fps = toggle_row(L, COL1, 6, T(S_SHOW_FPS), T(S_H_SHOW_FPS), T(S_C_SHOW_FPS), o->show_fps);
    /* right column */
    {
        const char *gl[33];
        int c = 0, k;
        gl[0] = T(S_GAME_LANG_ORIGINAL);
        for (k = 0; k < L->nlangs; k++) { gl[k + 1] = L->langs[k]; if (strcmp(L->langs[k], o->language) == 0) c = k + 1; }
        c = combo_row(L, COL2, 3, T(S_GAME_LANG), T(S_H_GAME_LANG), T(S_C_GAME_LANG), first_and_others(), gl, L->nlangs + 1, c);
        nr_strlcpy(o->language, c == 0 ? "" : L->langs[c - 1], sizeof(o->language));
    }
    {
        const char *ul[32];
        int k, c = l10n_current(), nc;
        for (k = 0; k < l10n_count() && k < 32; k++) ul[k] = l10n_get(k)->name;
        nc = combo_row(L, COL2, 4, T(S_UI_LANG), T(S_H_UI_LANG), "", NULL, ul, l10n_count(), c);
        if (nc != c) {
            if (lt_set_script(l10n_get(nc)->script)) {
                l10n_set(nc);
                update_disc_status(L);
                SDL_SetWindowTitle(L->win, T(S_WINDOW_TITLE));
            } else {
                lt_set_script(LT_LATIN);
                l10n_set(0);
                set_status(L, LUI_RED, "%s", T(S_STATUS_FONT_MISSING));
            }
        }
    }
    {
        bool m1 = o->memcard_path[0][0] != 0, m2 = o->memcard_path[1][0] != 0;
        label(L, COL2, 5, T(S_MEMCARD1));
        lui_help(&L->u, T(S_MEMCARD1), T(S_H_MEMCARD), T(S_C_MEMCARD), NULL);
        m1 = lui_toggle(&L->u, ctrl(L, COL2, 5), m1, T(S_INSERTED), T(S_EMPTY_SLOT));
        label(L, COL2, 6, T(S_MEMCARD2));
        lui_help(&L->u, T(S_MEMCARD2), T(S_H_MEMCARD), T(S_C_MEMCARD), NULL);
        m2 = lui_toggle(&L->u, ctrl(L, COL2, 6), m2, T(S_INSERTED), T(S_EMPTY_SLOT));
        if (m1 && !o->memcard_path[0][0]) nr_strlcpy(o->memcard_path[0], "memcard1.mcd", sizeof(o->memcard_path[0]));
        if (!m1) o->memcard_path[0][0] = 0;
        if (m2 && !o->memcard_path[1][0]) nr_strlcpy(o->memcard_path[1], "memcard2.mcd", sizeof(o->memcard_path[1]));
        if (!m2) o->memcard_path[1][0] = 0;
    }
    /* the most of the computer the game may use */
    o->cpu_limit = limit_row(L, COL1, 8, T(S_CPU_LIMIT), T(S_H_CPU_LIMIT), T(S_C_CPU_LIMIT), o->cpu_limit);
    o->gpu_limit = limit_row(L, COL2, 8, T(S_GPU_LIMIT), T(S_H_GPU_LIMIT), T(S_C_GPU_LIMIT), o->gpu_limit);
}

static void upscaler_rows(launcher *L);

/* The launcher offers only what this build can run: options whose renderer
 * code is not in this build (DLSS, FSR 2/3/4, AMD FSR 1.0 / CAS, Steam Audio)
 * stay hidden and off. NRLAUNCHER_SHOW_PREPARED=1 shows them (development). */
static bool show_prepared(void)
{
    static int v = -1;
    if (v < 0) { const char *e = getenv("NRLAUNCHER_SHOW_PREPARED"); v = e && e[0] == '1'; }
    return v == 1;
}

static bool any_upscaler_available(void)
{
    int i;
    for (i = 1; i < GFX_UPSCALER_COUNT; i++) if (nr_upscaler_backend_available((nr_gfx_upscaler)i)) return true;
    return false;
}

/* a row whose value the upscaler sets */
static void by_upscaler(launcher *L, int r, const char *lab, const char *help)
{
    const char *item = T(S_BY_UPSCALER);
    combo_row(L, COL1, r, lab, help, T(S_H_BY_UPSCALER), NULL, &item, 1, 0);
}

static void tab_graphics(launcher *L)
{
    nr_options *o = &L->st.o;
    nr_gfx_settings *g = &o->gfx;
    int i, c, limit, next_row;
    {
        /* part: which of the explanations of S_C_RENDERER is whose */
        static const char *ids[8];
        static int part[8];
        const char *names[8];
        int n = 0;
#define REN(id, name, k) do { ids[n] = id; names[n] = name; part[n++] = k; } while (0)
        REN("auto", T(S_AUTO), 0); REN("opengl", "OpenGL 3.3", 1);
#ifdef NR_VULKAN
        REN("vulkan", "Vulkan", 2);
#endif
#ifdef _WIN32
        REN("d3d9", "Direct3D 9", 3); REN("d3d10", "Direct3D 10", 4); REN("d3d11", "Direct3D 11", 5); REN("d3d12", "Direct3D 12", 6);
#endif
        REN("software", T(S_REN_SOFTWARE), 7);
#undef REN
        c = 0;
        for (i = 0; i < n; i++) if (nr_strcasecmp(ids[i], o->renderer) == 0) c = i;
        c = combo_row(L, COL1, 0, T(S_RENDERER), T(S_H_RENDERER), T(S_C_RENDERER), part, names, n, c);
        nr_strlcpy(o->renderer, ids[c], sizeof(o->renderer));
    }
    g->vsync = toggle_row(L, COL1, 1, T(S_VSYNC), T(S_H_VSYNC), T(S_C_VSYNC), g->vsync);
    limit = nr_sysinfo_scale_limit(&L->si, nr_strcasecmp(o->renderer, "software") == 0);
    {
        char lab[8][48];
        const char *items[8];
        int nres = limit < 8 ? limit : 8;
        for (i = 0; i < 8; i++) {
            if (i == 0) snprintf(lab[i], sizeof(lab[i]), "%s (320 x 240)", T(S_RES_NATIVE));
            else snprintf(lab[i], sizeof(lab[i]), "%dx (%d x %d)", i + 1, 320 * (i + 1), 240 * (i + 1));
            items[i] = lab[i];
        }
        if (g->internal_scale > nres) g->internal_scale = nres;
        if (g->internal_scale < 1) g->internal_scale = 1;
        if (g->upscaler != GFX_UPSCALER_OFF) by_upscaler(L, 2, T(S_INTERNAL_RES), T(S_H_INTERNAL_RES));
        else g->internal_scale = 1 + combo_row(L, COL1, 2, T(S_INTERNAL_RES), T(S_H_INTERNAL_RES), T(S_C_RES), first_and_others(), items, nres, g->internal_scale - 1);
    }
    {
        static const int aa[5] = { 1, 2, 4, 8, 16 };
        const char *items[5];
        int naa = 1;
        items[0] = T(S_OFF); items[1] = "2x (2 x 1)"; items[2] = "4x (2 x 2)"; items[3] = "8x (4 x 2)"; items[4] = "16x (4 x 4)";
        for (i = 1; i < 5; i++) {
            int ax, ay;
            nr_gfx_aa_grid(aa[i], &ax, &ay);
            if (g->internal_scale * ax <= limit && g->internal_scale * ay <= limit) naa = i + 1;
        }
        c = 0;
        for (i = 0; i < naa; i++) if (aa[i] <= g->antialias) c = i;
        if (g->upscaler != GFX_UPSCALER_OFF) by_upscaler(L, 3, T(S_AA), T(S_H_AA));
        else g->antialias = aa[combo_row(L, COL1, 3, T(S_AA), T(S_H_AA), T(S_C_AA), NULL, items, naa, c)];
    }
    next_row = 4;
    if (!nr_gfx_msaa_backend_available() && !show_prepared()) g->msaa = 1;
    else {
        /* MSAA next to SSAA (they combine); GPU renderers only. Not drawn yet. */
        static char help[640];
        static const int ms[4] = { 1, 2, 4, 8 };
        const char *items[4];
        int n = 1, max = nr_gfx_msaa_max(o->renderer);
        items[0] = T(S_OFF);
        for (i = 1; i < 4; i++) if (ms[i] <= max) { items[n] = i == 1 ? "2x" : i == 2 ? "4x" : "8x"; n++; }
        snprintf(help, sizeof(help), "%s %s", T(S_H_MSAA), max <= 1 ? T(S_MSAA_NEEDS_GPU) : nr_gfx_msaa_backend_available() ? "" : T(S_UP_NOT_ACTIVE));
        c = 0;
        for (i = 0; i < n; i++) if (ms[i] <= g->msaa) c = i;
        if (g->upscaler != GFX_UPSCALER_OFF) by_upscaler(L, 4, T(S_MSAA), T(S_H_MSAA));
        else g->msaa = ms[combo_row(L, COL1, 4, T(S_MSAA), help, T(S_C_MSAA), NULL, items, n, c)];
        next_row = 5;
    }
    g->fxaa = toggle_row(L, COL1, next_row, T(S_FXAA), T(S_H_FXAA), T(S_C_FXAA), g->fxaa);
    next_row++;
    {
        const char *items[2];
        items[0] = T(S_COLOR_15); items[1] = T(S_COLOR_24);
        g->true_color = combo_row(L, COL1, next_row, T(S_COLOR), T(S_H_COLOR), T(S_C_COLOR), NULL, items, 2, g->true_color ? 1 : 0) == 1;
    }
    g->dithering = toggle_row(L, COL1, next_row + 1, T(S_DITHER), T(S_H_DITHER), T(S_C_DITHER), g->dithering);
    next_row += 2;
    {
        const char *items[3];
        items[0] = T(S_FILTER_NEAREST); items[1] = T(S_SCALE_BILINEAR); items[2] = T(S_FILTER_EDGES);      /* GFX_FILTER_* */
        g->texture_filter = combo_row(L, COL2, 0, T(S_TEXFILTER), T(S_H_TEXFILTER), T(S_C_TEXFILTER), NULL, items, GFX_FILTER_COUNT, g->texture_filter);
        g->sprite_filter = combo_row(L, COL2, 1, T(S_SPRITEFILTER), T(S_H_SPRITEFILTER), T(S_C_SPRITEFILTER), NULL, items, GFX_FILTER_COUNT, g->sprite_filter);
    }
    {
        /* AMD FSR 1.0 is offered as the last scaling filter on the renderers
         * that can run it (any GPU); the bilinear filter is kept as its
         * fallback (FSR does not apply, or the build does not include it) */
        static char help[768];
        const char *items[GFX_SCALE_COUNT + 1];
        bool fsr_ok = nr_fsr1_renderer_ok(o->renderer) && (nr_fsr1_backend_available() || show_prepared()) && g->upscaler == GFX_UPSCALER_OFF;
        int n = GFX_SCALE_COUNT, cur;
        items[0] = T(S_SCALE_INTEGER); items[1] = T(S_SCALE_NEAREST); items[2] = T(S_SCALE_BILINEAR); items[3] = T(S_SCALE_SHARP); items[4] = "Lanczos";
        if (fsr_ok) items[n++] = "AMD FSR 1.0";
        if (!fsr_ok) g->fsr1 = false;
        snprintf(help, sizeof(help), "%s%s%s%s%s", T(S_H_SCALING), fsr_ok ? " " : "", fsr_ok ? T(S_H_FSR) : "",
                 g->fsr1 && !nr_fsr1_backend_available() ? " " : "", g->fsr1 && !nr_fsr1_backend_available() ? T(S_FSR_NOT_ACTIVE) : "");
        cur = g->fsr1 ? GFX_SCALE_COUNT : (int)g->scaling;
        cur = combo_row(L, COL2, 2, T(S_SCALING), help, T(S_C_SCALING), NULL, items, n, cur);
        g->fsr1 = cur == GFX_SCALE_COUNT;
        g->scaling = g->fsr1 ? GFX_SCALE_BILINEAR : (nr_gfx_scaling)cur;
    }
    {
        const char *items[3];
        nr_gfx_aspect before;
        items[0] = "4:3"; items[1] = T(S_ASPECT_STRETCH); items[2] = "16:9";
        /* widescreen needs 16:9: show what the engine will use, and choosing
         * another proportion turns widescreen off */
        if (g->widescreen) g->aspect = GFX_AR_16_9;
        before = g->aspect;
        g->aspect = (nr_gfx_aspect)combo_row(L, COL2, 3, T(S_ASPECT), T(S_H_ASPECT), T(S_C_ASPECT), NULL, items, 3, (int)g->aspect);
        if (g->aspect != before && g->aspect != GFX_AR_16_9) g->widescreen = false;
    }
    g->pgxp = toggle_row(L, COL2, 4, T(S_PGXP), T(S_H_PGXP), T(S_C_PGXP), g->pgxp);
    {
        bool w = toggle_row(L, COL2, 5, T(S_WIDESCREEN), T(S_H_WIDESCREEN), T(S_C_WIDESCREEN), g->widescreen);
        if (w && !g->widescreen) g->aspect = GFX_AR_16_9;
        g->widescreen = w;
    }
    if (any_upscaler_available() || show_prepared()) upscaler_rows(L);
    else { g->upscaler = GFX_UPSCALER_OFF; g->frame_gen = GFX_FG_OFF; }
    {
        /* anisotropic filtering: GPU renderers, 3D textures with bilinear filtering */
        int amax = nr_gfx_aniso_max(o->renderer);
        if (!nr_gfx_aniso_backend_available() && !show_prepared()) { g->anisotropy = 1; amax = 1; }
        if (amax > 1 && g->texture_filter >= 1) {
            static char help[640];
            static const int an[5] = { 1, 2, 4, 8, 16 };
            const char *items[5];
            items[0] = T(S_OFF); items[1] = "2x"; items[2] = "4x"; items[3] = "8x"; items[4] = "16x";
            c = 0;
            for (i = 0; i < 5; i++) if (an[i] <= g->anisotropy) c = i;
            snprintf(help, sizeof(help), "%s %s", T(S_H_ANISO), nr_gfx_aniso_backend_available() ? "" : T(S_UP_NOT_ACTIVE));
            g->anisotropy = an[combo_row(L, COL1, next_row, T(S_ANISO), help, T(S_C_ANISO), NULL, items, 5, c)];
            next_row++;
        }
    }
    if (g->fsr1) {
        /* RCAS stops, below the colour rows */
        static const float stops[5] = { 0.0f, 0.2f, 0.5f, 1.0f, 2.0f };
        static char help[640];
        char lab[5][48];
        const char *items[5];
        int k;
        c = 1;
        snprintf(lab[0], sizeof(lab[0]), "0.0 (%s)", T(S_FSR_SHARPEST));
        snprintf(lab[1], sizeof(lab[1]), "0.2 (%s)", T(S_FSR_DEFAULT));
        snprintf(lab[2], sizeof(lab[2]), "0.5");
        snprintf(lab[3], sizeof(lab[3]), "1.0");
        snprintf(lab[4], sizeof(lab[4]), "2.0 (%s)", T(S_FSR_SOFTEST));
        for (k = 0; k < 5; k++) { items[k] = lab[k]; if (g->fsr1_sharpness >= stops[k] - 0.01f) c = k; }
        snprintf(help, sizeof(help), "%s %s", T(S_H_FSR_SHARPNESS), nr_fsr1_backend_available() ? "" : T(S_FSR_NOT_ACTIVE));
        g->fsr1_sharpness = stops[combo_row(L, COL1, next_row, T(S_FSR_SHARPNESS), help, T(S_C_FSR_SHARPNESS), NULL, items, 5, c)];
    }
}

/* Upscaler rows: one list with only the upscalers this GPU and the chosen
 * renderer support (DLSS, FSR 2, FSR 3, FSR 4), then the mode, the frame
 * generation (only when available) and the DLSS model (only for DLSS). What
 * lacks the maker's library is marked (see render/upscale.h). */
static void upscaler_rows(launcher *L)
{
    nr_options *o = &L->st.o;
    nr_gfx_settings *g = &o->gfx;
    nr_gpu_caps gc;
    static char help[4][1024];
    static char label[GFX_UPSCALER_COUNT][96];
    char detected[200], active[400] = "";
    nr_gfx_upscaler list[GFX_UPSCALER_COUNT];
    const char *items[GFX_UPSCALER_COUNT];
    static int which[GFX_UPSCALER_COUNT], mode[GFX_UPSCALE_COUNT];     /* what is in the lists */
    int n = 0, c = 0, i;
    nr_gfx_frame_gen fmax;
    nr_gpu_detect(L->si.gpu_vendor_id, L->si.gpu_name, &gc);
    l10n_fill(detected, sizeof(detected), S_GPU_DETECTED, L->si.gpu_name[0] ? L->si.gpu_name : "?", NULL);
    if (g->upscaler != GFX_UPSCALER_OFF) {
        if (!nr_upscaler_backend_available(g->upscaler)) nr_strlcpy(active, T(S_UP_NOT_ACTIVE), sizeof(active));
        else if (!nr_upscaler_library_present(g->upscaler, o->renderer)) l10n_fill(active, sizeof(active), S_UP_NO_LIBRARY, nr_upscaler_library(g->upscaler, o->renderer), NULL);
    }
    list[n] = GFX_UPSCALER_OFF; items[n++] = T(S_OFF);
    for (i = GFX_UPSCALER_DLSS; i < GFX_UPSCALER_COUNT; i++) {
        nr_gfx_upscaler u = (nr_gfx_upscaler)i;
        if (!nr_upscaler_gpu_ok(&gc, u) || !nr_upscaler_renderer_ok(u, o->renderer) || (!nr_upscaler_backend_available(u) && !show_prepared())) continue;
        if (nr_upscaler_library_present(u, o->renderer)) nr_strlcpy(label[i], nr_upscaler_label(u), sizeof(label[i]));
        else snprintf(label[i], sizeof(label[i]), "%s (%s)", nr_upscaler_label(u), T(S_UP_MISSING));
        list[n] = u; items[n++] = label[i];
    }
    for (i = 0; i < n; i++) { which[i] = (int)list[i]; if (list[i] == g->upscaler) c = i; }
    snprintf(help[0], sizeof(help[0]), "%s %s %s", T(S_H_UPSCALER), detected, active);
    g->upscaler = list[combo_row(L, COL2, 6, T(S_UPSCALER), help[0], T(S_C_UPSCALER), which, items, n, c)];
    if (g->upscaler == GFX_UPSCALER_OFF) { g->frame_gen = GFX_FG_OFF; return; }
    {
        nr_gfx_upscale_mode ml[GFX_UPSCALE_COUNT];
        const char *mi[GFX_UPSCALE_COUNT];
        int m = 0;
        for (i = 0; i < GFX_UPSCALE_COUNT; i++) {
            nr_gfx_upscale_mode md = (nr_gfx_upscale_mode)i;
            if (!nr_upscale_mode_ok(g->upscaler, md)) continue;
            ml[m] = md;
            mi[m++] = md == GFX_UPSCALE_NATIVE ? T(S_UPSCALE_NATIVE) : md == GFX_UPSCALE_QUALITY ? T(S_DLSS_QUALITY) :
                      md == GFX_UPSCALE_BALANCED ? T(S_DLSS_BALANCED) : md == GFX_UPSCALE_PERFORMANCE ? T(S_DLSS_PERFORMANCE) : T(S_DLSS_ULTRA);
        }
        c = 0;
        for (i = 0; i < m; i++) { mode[i] = (int)ml[i]; if (ml[i] == g->upscale_mode) c = i; }
        snprintf(help[1], sizeof(help[1]), "%s %s", T(S_H_UPSCALE_MODE), active);
        g->upscale_mode = ml[combo_row(L, COL2, 7, T(S_UPSCALE_MODE), help[1], T(S_C_UPSCALE_MODE), mode, mi, m, c)];
    }
    fmax = nr_frame_gen_max(&gc, g->upscaler, o->renderer);
    if (fmax > GFX_FG_OFF) {
        const char *fi[GFX_FG_COUNT];
        int f = 0;
        fi[f++] = T(S_OFF);
        for (i = GFX_FG_2X; i <= (int)fmax; i++) fi[f++] = nr_frame_gen_name((nr_gfx_frame_gen)i);
        c = (int)g->frame_gen < f ? (int)g->frame_gen : 0;
        snprintf(help[2], sizeof(help[2]), "%s %s", T(S_H_FG), active);
        g->frame_gen = (nr_gfx_frame_gen)combo_row(L, COL2, 8, T(S_DLSS_FG), help[2], T(S_C_FG), NULL, fi, f, c);
    } else {
        g->frame_gen = GFX_FG_OFF;
    }
    if (g->upscaler == GFX_UPSCALER_DLSS) {
        const char *mi[GFX_DLSS_MODEL_COUNT];
        mi[0] = T(S_DLSS_MODEL_AUTO); mi[1] = "K"; mi[2] = "L"; mi[3] = "M";
        snprintf(help[3], sizeof(help[3]), "%s %s", T(S_H_DLSS_MODEL), active);
        g->dlss_model = (nr_gfx_dlss_model)combo_row(L, COL2, fmax > GFX_FG_OFF ? 9 : 8, T(S_DLSS_MODEL), help[3], T(S_C_DLSS_MODEL), NULL, mi, GFX_DLSS_MODEL_COUNT, (int)g->dlss_model);
    }
}

/* our own test picture for the effects preview (no game content) */
static void make_test_picture(u32 *p, int w, int h)
{
    int x, y;
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) {
        u32 r, g, b;
        if (y < h / 2) {                                   /* sky */
            r = 40 + y * 120 / (h / 2); g = 90 + y * 110 / (h / 2); b = 200 + y * 40 / (h / 2);
        } else {                                           /* road in perspective with stripes */
            int yy = y - h / 2, cx = w / 2, half = 10 + yy * 3;
            bool road = x > cx - half && x < cx + half;
            bool stripe = road && abs(x - cx) < 2 + yy / 16 && ((yy * yy / 40) % 8) < 4;
            bool kerb = road && abs(abs(x - cx) - half) < 4 + yy / 12;
            if (stripe) { r = 240; g = 220; b = 60; }
            else if (kerb) { if (((yy * yy / 30) % 6) < 3) { r = 220; g = 40; b = 40; } else { r = 240; g = 240; b = 240; } }
            else if (road) { r = 70 + (x * 7 % 9); g = 72; b = 78; }
            else { r = 60; g = 140 + (x * y % 23); b = 50; }
        }
        if (y >= 8 && y < 24) {                            /* colour bars + grey ramp */
            static const u32 bars[8] = { 0xFFFFFF, 0x00FFFF, 0xFFFF00, 0x00FF00, 0xFF00FF, 0x0000FF, 0xFF0000, 0x000000 };
            if (x < w / 2) { u32 c = bars[x * 8 / (w / 2)]; r = c & 0xFF; g = (c >> 8) & 0xFF; b = c >> 16; }
            else { r = g = b = (u32)((x - w / 2) * 255 / (w / 2)); }
        }
        p[y * w + x] = r | (g << 8) | (b << 16) | 0xFF000000u;
    }
}

static float adjust_row(launcher *L, int r, const char *lab, const char *help, float v, float lo, float hi, float step, bool percent_delta)
{
    char t[32];
    if (percent_delta) snprintf(t, sizeof(t), "%+d%%", (int)(v * 100.0f + (v < 0 ? -0.5f : 0.5f)));
    else snprintf(t, sizeof(t), "%d%%", (int)(v * 100.0f + 0.5f));
    label(L, COL1, r, lab);
    lui_help(&L->u, lab, help, NULL, NULL);
    return lui_slider(&L->u, ctrl(L, COL1, r), v, lo, hi, step, t);
}

static void tab_effects(launcher *L)
{
    nr_gfx_settings *g = &L->st.o.gfx;
    {
        const char *items[GFX_FX_COUNT];
        items[0] = T(S_OFF); items[1] = T(S_FX_CRT); items[2] = T(S_FX_SCANLINES); items[3] = T(S_FX_VIGNETTE);
        items[4] = T(S_FX_GRADE); items[5] = T(S_FX_GRAIN); items[6] = T(S_FX_SHARPEN); items[7] = T(S_FX_CINEMATIC);
        g->post_fx = (nr_gfx_fx)combo_row(L, COL1, 0, T(S_POSTFX), T(S_H_POSTFX), T(S_C_POSTFX), NULL, items, GFX_FX_COUNT, (int)g->post_fx);
    }
    {
        char t[16];
        snprintf(t, sizeof(t), "%d%%", (int)(g->post_fx_strength * 100.0f + 0.5f));
        label(L, COL1, 1, T(S_FX_STRENGTH));
        lui_help(&L->u, T(S_FX_STRENGTH), T(S_H_FX_STRENGTH), NULL, NULL);
        g->post_fx_strength = lui_slider(&L->u, ctrl(L, COL1, 1), g->post_fx_strength, 0, 1, 0.05f, t);
    }
    {
        const char *items[GFX_TM_COUNT];
        items[0] = T(S_OFF); items[1] = "Reinhard"; items[2] = "ACES"; items[3] = "Filmic";
        g->tonemap = (nr_gfx_tonemap)combo_row(L, COL1, 2, T(S_TONEMAP), T(S_H_TONEMAP), T(S_C_TONEMAP), NULL, items, GFX_TM_COUNT, (int)g->tonemap);
    }
    g->brightness = adjust_row(L, 3, T(S_BRIGHTNESS), T(S_H_BRIGHTNESS), g->brightness, -1, 1, 0.05f, true);
    g->contrast = adjust_row(L, 4, T(S_CONTRAST), T(S_H_CONTRAST), g->contrast, 0.5f, 1.5f, 0.05f, false);
    g->saturation = adjust_row(L, 5, T(S_SATURATION), T(S_H_SATURATION), g->saturation, 0, 2, 0.1f, false);
    {
        char t[16];
        snprintf(t, sizeof(t), "%.2f", (double)g->gamma);
        label(L, COL1, 6, T(S_GAMMA));
        lui_help(&L->u, T(S_GAMMA), T(S_H_GAMMA), NULL, NULL);
        g->gamma = lui_slider(&L->u, ctrl(L, COL1, 6), g->gamma, 0.5f, 2.0f, 0.05f, t);
    }
    if (!nr_cas_backend_available() && !show_prepared()) g->cas = false;
    else if (nr_cas_renderer_ok(L->st.o.renderer)) {
        /* AMD CAS: GPU renderers; after the post-processing effect */
        static char help[768];
        snprintf(help, sizeof(help), "%s %s %s", T(S_H_CAS), g->fsr1 ? T(S_CAS_FSR) : "", nr_cas_backend_available() ? "" : T(S_CAS_NOT_IN_BUILD));
        label(L, COL1, 7, T(S_CAS));
        lui_help(&L->u, T(S_CAS), help, T(S_C_CAS), NULL);
        g->cas = lui_toggle(&L->u, ctrl(L, COL1, 7), g->cas, T(S_YES), T(S_NO));
        if (g->cas) {
            char t[16];
            snprintf(t, sizeof(t), "%d%%", (int)(g->cas_sharpness * 100.0f + 0.5f));
            label(L, COL1, 8, T(S_CAS_STRENGTH));
            lui_help(&L->u, T(S_CAS_STRENGTH), T(S_H_CAS_STRENGTH), NULL, NULL);
            g->cas_sharpness = lui_slider(&L->u, ctrl(L, COL1, 8), g->cas_sharpness, 0, 1, 0.05f, t);
        }
    }
    g->film_smoothing = toggle_row(L, COL1, g->cas ? 9 : 8, T(S_FILM), T(S_H_FILM), T(S_C_FILM), g->film_smoothing);
    /* preview: our own test picture through the same post-processing code */
    {
        lui *u = &L->u;
        int pw = 320, ph = 240, dw = lui_px(u, 400), dh = lui_px(u, 300), x0 = lui_px(u, COL2 + 20), y0 = lui_px(u, row_y(0));
        int x, y;
        if (!L->test_src) { L->test_src = (u32 *)malloc((size_t)pw * ph * 4); if (L->test_src) make_test_picture(L->test_src, pw, ph); }
        L->test_dst = (u32 *)realloc(L->test_dst, (size_t)dw * dh * 4);
        if (L->test_src && L->test_dst) {
            nr_gfx_settings pg = *g;
            pg.scaling = GFX_SCALE_BILINEAR;
            nr_postfx_render(&pg, L->test_src, pw, ph, ph, L->test_dst, dw, dh, nr_sdl_ticks() / 16, NULL);
            for (y = 0; y < dh && y0 + y < u->s.h; y++)
                for (x = 0; x < dw && x0 + x < u->s.w; x++) u->s.px[(y0 + y) * u->s.w + x0 + x] = L->test_dst[y * dw + x] | 0xFF000000u;
        }
        lui_text(u, COL2 + 20, row_y(0) + 306, 13, LUI_DIM, T(S_PREVIEW));
    }
}

/* a slider from 0 to 100 % */
static float unit_row(launcher *L, int col, int r, const char *lab, const char *help, float v)
{
    char t[16];
    snprintf(t, sizeof(t), "%d%%", (int)(v * 100.0f + 0.5f));
    label(L, col, r, lab);
    lui_help(&L->u, lab, help, NULL, NULL);
    return lui_slider(&L->u, ctrl(L, col, r), v, 0, 1, 0.05f, t);
}

/* automatic (below 0) or an angle */
static float angle_row(launcher *L, int col, int r, const char *lab, const char *help, float v, float hi, float step)
{
    char t[32];
    float w;
    if (v < 0.0f) snprintf(t, sizeof(t), "auto"); else snprintf(t, sizeof(t), "%d\xC2\xB0", (int)(v + 0.5f));
    label(L, col, r, lab);
    lui_help(&L->u, lab, help, NULL, NULL);
    w = lui_slider(&L->u, ctrl(L, col, r), v < 0.0f ? -step : v, -step, hi, step, t);
    return w < 0.0f ? -1.0f : w;
}

/* off, or one of the files found */
static void file_row(launcher *L, int col, int r, const char *lab, const char *help, const char *choices, char files[16][260], int n, char *cur, size_t cap)
{
    const char *items[18];
    int i, c = 0, k = 1;
    items[0] = T(S_OFF);
    for (i = 0; i < n; i++) { items[k] = nr_path_basename(files[i]); if (strcmp(files[i], cur) == 0) c = k; k++; }
    if (cur[0] && !c) { c = k; items[k++] = nr_path_basename(cur); }     /* typed in nrengine.ini */
    i = combo_row(L, col, r, lab, help, choices, first_and_others(), items, k, c);
    if (i == c) return;
    nr_strlcpy(cur, i == 0 ? "" : files[i - 1], cap);
}

/* scene effects (src/render/scene_settings.h) */
static void tab_scene(launcher *L)
{
    nr_scene_settings *s = &L->st.o.gfx.scene;
    int c, p;
    if (nr_strcasecmp(L->st.o.renderer, "software") == 0) {
        lui_text_fit(&L->u, lui_px(&L->u, COL1), lui_px(&L->u, row_y(0) + 8), lui_px(&L->u, 15), LUI_DIM, T(S_SC_NEEDS_GPU), lui_px(&L->u, 890));
        return;
    }
    if (L->scene_page == 1) {
        const char *items[3];
        char t[32];
        bool rays = nr_strcasecmp(L->st.o.renderer, "d3d9") != 0;
        s->depth_buffer = toggle_row(L, COL1, 0, T(S_SC_DEPTH), T(S_H_SC_DEPTH), T(S_C_SC_DEPTH), s->depth_buffer);
        items[0] = T(S_SC_ORIGINAL); items[1] = T(S_SC_SMOOTH); items[2] = T(S_SC_RELIEF);
        s->models = combo_row(L, COL1, 1, T(S_SC_MODELS), T(S_H_SC_MODELS), T(S_C_SC_MODELS), NULL, items, NR_SC_MODELS_COUNT, s->models);
        s->terrain = combo_row(L, COL1, 2, T(S_SC_TERRAIN), T(S_H_SC_TERRAIN), T(S_C_SC_TERRAIN), NULL, items, NR_SC_TERRAIN_COUNT, s->terrain);
        if (s->draw_distance <= 0.0f) snprintf(t, sizeof(t), "auto");
        else snprintf(t, sizeof(t), "%d m", (int)(s->draw_distance * 1500.0f + 0.5f));
        label(L, COL1, 3, T(S_SC_DISTANCE));
        lui_help(&L->u, T(S_SC_DISTANCE), T(S_H_SC_DISTANCE), NULL, NULL);
        s->draw_distance = lui_slider(&L->u, ctrl(L, COL1, 3), s->draw_distance, 0, 1, 0.05f, t);
        s->grass = unit_row(L, COL1, 4, T(S_SC_GRASS), T(S_H_SC_GRASS), s->grass);
        items[0] = T(S_OFF); items[1] = T(S_SC_DC_MARKS); items[2] = T(S_SC_DC_FULL);
        s->decals = combo_row(L, COL1, 5, T(S_SC_DECALS), T(S_H_SC_DECALS), T(S_C_SC_DECALS), NULL, items, NR_SC_DECALS_COUNT, s->decals);
        s->probes = toggle_row(L, COL2, 0, T(S_SC_PROBES), T(S_H_SC_PROBES), T(S_C_SC_PROBES), s->probes);
        if (rays) {
            s->rt_reflections = toggle_row(L, COL2, 1, T(S_SC_RT_REFL), T(S_H_SC_RT), T(S_C_SC_RT_REFL), s->rt_reflections);
            s->rt_shadows = toggle_row(L, COL2, 2, T(S_SC_RT_SHADOW), T(S_H_SC_RT), T(S_C_SC_RT_SHADOW), s->rt_shadows);
            s->rt_light = toggle_row(L, COL2, 3, T(S_SC_RT_LIGHT), T(S_H_SC_RT), T(S_C_SC_RT_LIGHT), s->rt_light);
            items[0] = T(S_SC_LOW); items[1] = T(S_SC_MEDIUM); items[2] = T(S_SC_HIGH);
            s->rt_quality = combo_row(L, COL2, 4, T(S_SC_RT_QUALITY), T(S_H_SC_RT_QUALITY), T(S_C_SC_RT_QUALITY), NULL, items, NR_SC_RT_COUNT, s->rt_quality);
            if (nr_strcasecmp(L->st.o.renderer, "d3d12") == 0 || nr_strcasecmp(L->st.o.renderer, "vulkan") == 0) s->rt_dxr = toggle_row(L, COL2, 5, T(S_SC_RT_DXR), T(S_H_SC_RT_DXR), T(S_C_SC_RT_DXR), s->rt_dxr);
        }
        lui_help(&L->u, T(S_SC_BACK), T(S_H_SC_BACK), NULL, NULL);
        if (lui_button(&L->u, ctrl(L, COL1, 9), T(S_SC_BACK), false)) { L->scene_page = 0; L->u.focus = 0; }
        lui_help(&L->u, T(S_SC_MORE), T(S_H_SC_MORE), NULL, NULL);
        if (lui_button(&L->u, ctrl(L, COL2, 9), T(S_SC_MORE), false)) { L->scene_page = 2; L->u.focus = 0; }
        return;
    }
    if (L->scene_page == 2) {
        s->ao_strength = unit_row(L, COL1, 0, T(S_SC_AO_STR), T(S_H_SC_AO_STR), s->ao_strength);
        s->shadow_strength = unit_row(L, COL1, 1, T(S_SC_SH_STR), T(S_H_SC_SH_STR), s->shadow_strength);
        s->sun_azimuth = angle_row(L, COL1, 2, T(S_SC_SUN_AZ), T(S_H_SC_SUN_AZ), s->sun_azimuth, 355, 5);
        s->sun_elevation = angle_row(L, COL1, 3, T(S_SC_SUN_EL), T(S_H_SC_SUN_EL), s->sun_elevation, 90, 5);
        s->weather_sound = toggle_row(L, COL1, 4, T(S_SC_WX_SOUND), T(S_H_SC_WX_SOUND), T(S_C_SC_WX_SOUND), s->weather_sound);
        file_row(L, COL1, 5, T(S_SC_SKY), T(S_H_SC_SKY), T(S_C_SC_SKY), L->skies, L->nskies, s->sky, sizeof(s->sky));
        file_row(L, COL1, 6, T(S_SC_LUT), T(S_H_SC_LUT), T(S_C_SC_LUT), L->luts, L->nluts, s->lut, sizeof(s->lut));
        s->lut_strength = unit_row(L, COL1, 7, T(S_SC_LUT_STR), T(S_H_SC_LUT_STR), s->lut_strength);
        s->lens_dirt = unit_row(L, COL2, 0, T(S_SC_DIRT), T(S_H_SC_DIRT), s->lens_dirt);
        s->chromatic = unit_row(L, COL2, 1, T(S_SC_CHROMA), T(S_H_SC_CHROMA), s->chromatic);
        s->vignette = unit_row(L, COL2, 2, T(S_SC_VIGNETTE), T(S_H_SC_VIGNETTE), s->vignette);
        s->grain = unit_row(L, COL2, 3, T(S_SC_GRAIN), T(S_H_SC_GRAIN), s->grain);
        s->heat_haze = unit_row(L, COL2, 4, T(S_SC_HAZE), T(S_H_SC_HAZE), s->heat_haze);
        s->camera_shake = unit_row(L, COL2, 5, T(S_SC_SHAKE), T(S_H_SC_SHAKE), s->camera_shake);
        s->dynamic_resolution = toggle_row(L, COL2, 6, T(S_SC_DYNRES), T(S_H_SC_DYNRES), T(S_C_SC_DYNRES), s->dynamic_resolution);
        lui_help(&L->u, T(S_SC_BACK), T(S_H_SC_BACK), NULL, NULL);
        if (lui_button(&L->u, ctrl(L, COL2, 9), T(S_SC_BACK), false)) { L->scene_page = 0; L->u.focus = 0; }
        return;
    }
    {
        const char *items[NR_SC_PRESET_COUNT + 1];
        items[0] = T(S_OFF); items[1] = T(S_SC_LOW); items[2] = T(S_SC_MEDIUM); items[3] = T(S_SC_HIGH); items[4] = T(S_SC_ULTRA); items[5] = T(S_SC_CUSTOM);
        c = nr_scene_preset_of(s);
        p = combo_row(L, COL1, 0, T(S_SC_PRESET), T(S_H_SC_PRESET), T(S_C_SC_PRESET), NULL, items, c < 0 ? NR_SC_PRESET_COUNT + 1 : NR_SC_PRESET_COUNT, c < 0 ? NR_SC_PRESET_COUNT : c);
        if (p != c && p < NR_SC_PRESET_COUNT) nr_scene_preset(s, p);
    }
    {
        const char *items[3];
        items[0] = T(S_OFF); items[1] = T(S_SC_SSAO); items[2] = T(S_SC_SSGI);
        s->ao = combo_row(L, COL1, 1, T(S_SC_AO), T(S_H_SC_AO), T(S_C_SC_AO), NULL, items, 3, s->ao);
    }
    {
        const char *items[4];
        items[0] = T(S_OFF); items[1] = T(S_SC_SH_HARD); items[2] = T(S_SC_SH_SOFT); items[3] = T(S_SC_SH_PCSS);
        s->shadows = combo_row(L, COL1, 2, T(S_SC_SHADOWS), T(S_H_SC_SHADOWS), T(S_C_SC_SHADOWS), NULL, items, 4, s->shadows);
    }
    s->contact_shadows = toggle_row(L, COL1, 3, T(S_SC_CONTACT), T(S_H_SC_CONTACT), T(S_C_SC_CONTACT), s->contact_shadows);
    s->baked_light = toggle_row(L, COL1, 4, T(S_SC_BAKED), T(S_H_SC_BAKED), T(S_C_SC_BAKED), s->baked_light);
    s->materials = toggle_row(L, COL1, 5, T(S_SC_MATERIALS), T(S_H_SC_MATERIALS), T(S_C_SC_MATERIALS), s->materials);
    s->reflections = toggle_row(L, COL1, 6, T(S_SC_REFLECT), T(S_H_SC_REFLECT), T(S_C_SC_REFLECT), s->reflections);
    s->fog = unit_row(L, COL1, 7, T(S_SC_FOG), T(S_H_SC_FOG), s->fog);
    s->light_shafts = toggle_row(L, COL1, 8, T(S_SC_SHAFTS), T(S_H_SC_SHAFTS), T(S_C_SC_SHAFTS), s->light_shafts);
    s->god_rays = toggle_row(L, COL1, 9, T(S_SC_GODRAYS), T(S_H_SC_GODRAYS), T(S_C_SC_GODRAYS), s->god_rays);
    {
        const char *items[3];
        items[0] = T(S_SC_CLEAR); items[1] = T(S_SC_RAIN); items[2] = T(S_SC_SNOW);
        s->weather = combo_row(L, COL2, 0, T(S_SC_WEATHER), T(S_H_SC_WEATHER), T(S_C_SC_WEATHER), NULL, items, 3, s->weather);
    }
    s->weather_amount = unit_row(L, COL2, 1, T(S_SC_WX_AMOUNT), T(S_H_SC_WX_AMOUNT), s->weather_amount);
    s->clouds = unit_row(L, COL2, 2, T(S_SC_CLOUDS), T(S_H_SC_CLOUDS), s->clouds);
    {
        const char *items[4];
        items[0] = T(S_OFF); items[1] = "SMAA"; items[2] = T(S_SC_TAA); items[3] = T(S_SC_TSR);
        c = s->taa == NR_SC_TAA_TSR ? 3 : s->taa == NR_SC_TAA_ON ? 2 : s->smaa ? 1 : 0;
        p = combo_row(L, COL2, 3, T(S_SC_EDGES), T(S_H_SC_EDGES), T(S_C_SC_EDGES), NULL, items, 4, c);
        if (p != c) { s->smaa = p == 1; s->taa = p == 3 ? NR_SC_TAA_TSR : p == 2 ? NR_SC_TAA_ON : NR_SC_TAA_OFF; }
    }
    s->motion_blur = unit_row(L, COL2, 4, T(S_SC_MBLUR), T(S_H_SC_MBLUR), s->motion_blur);
    s->depth_of_field = unit_row(L, COL2, 5, T(S_SC_DOF), T(S_H_SC_DOF), s->depth_of_field);
    s->bloom = unit_row(L, COL2, 6, T(S_SC_BLOOM), T(S_H_SC_BLOOM), s->bloom);
    s->lens_flare = unit_row(L, COL2, 7, T(S_SC_FLARE), T(S_H_SC_FLARE), s->lens_flare);
    s->auto_exposure = toggle_row(L, COL2, 8, T(S_SC_EXPOSURE), T(S_H_SC_EXPOSURE), T(S_C_SC_EXPOSURE), s->auto_exposure);
    lui_help(&L->u, T(S_SC_MORE3D), T(S_H_SC_MORE3D), NULL, NULL);
    if (lui_button(&L->u, ctrl(L, COL2, 9), T(S_SC_MORE3D), false)) { L->scene_page = 1; L->u.focus = 0; }
}

/* 3D audio, ray tracing and output quality (src/app/audio_out.h) */
static void tab_audio(launcher *L)
{
    nr_audio_opts *a = &L->st.o.audio;
    int r;
    {
        const char *items[3];
        items[0] = T(S_OFF); items[1] = T(S_AUD_SPEAKERS); items[2] = T(S_AUD_HEADPHONES);
        a->spatial = combo_row(L, COL1, 0, T(S_AUD_SPATIAL), T(S_H_AUD_SPATIAL), T(S_C_AUD_SPATIAL), NULL, items, 3, a->spatial);
    }
    {
        const char *items[3];
        items[0] = T(S_OFF); items[1] = T(S_AUD_OCCLUSION); items[2] = T(S_AUD_RT_FULL);
        a->raytrace = combo_row(L, COL1, 1, T(S_AUD_RT), T(S_H_AUD_RT), T(S_C_AUD_RT), NULL, items, 3, a->raytrace);
    }
    r = 2;
    if (!nr_steam_available() && !show_prepared()) a->engine = NR_AUDIO_ENGINE_OWN;
    else {
        const char *items[2];
        items[0] = "NR Engine"; items[1] = "Steam Audio";
        a->engine = combo_row(L, COL1, r++, T(S_AUD_ENGINE), T(S_H_AUD_ENGINE), T(S_C_AUD_ENGINE), NULL, items, 2, a->engine);
    }
    {
        static const int rates[3] = { 44100, 48000, 96000 };
        const char *items[3];
        int c = a->rate == 96000 ? 2 : a->rate == 48000 ? 1 : 0;
        items[0] = "44.1 kHz"; items[1] = "48 kHz"; items[2] = "96 kHz";
        a->rate = rates[combo_row(L, COL1, r++, T(S_AUD_RATE), T(S_H_AUD_RATE), T(S_C_AUD_RATE), NULL, items, 3, c)];
    }
    {
        static const int chans[3] = { 2, 6, 8 };
        const char *items[3];
        int c = a->channels == 8 ? 2 : a->channels == 6 ? 1 : 0;
        items[0] = T(S_AUD_STEREO); items[1] = "5.1"; items[2] = "7.1";
        a->channels = chans[combo_row(L, COL1, r++, T(S_AUD_CHANNELS), T(S_H_AUD_CHANNELS), T(S_C_AUD_CHANNELS), NULL, items, 3, c)];
    }
    a->upmix = toggle_row(L, COL1, r++, T(S_AUD_UPMIX), T(S_H_AUD_UPMIX), T(S_C_AUD_UPMIX), a->upmix);
    {
        const char *items[2];
        items[0] = T(S_AUD_GAUSS); items[1] = T(S_AUD_CUBIC);
        a->interp = combo_row(L, COL1, r, T(S_AUD_INTERP), T(S_H_AUD_INTERP), T(S_C_AUD_INTERP), NULL, items, 2, a->interp);
    }
    {
        char t[16];
        float v;
        snprintf(t, sizeof(t), "%d%%", a->game_reverb);
        label(L, COL2, 0, T(S_AUD_GAME_REVERB));
        lui_help(&L->u, T(S_AUD_GAME_REVERB), T(S_H_AUD_GAME_REVERB), NULL, NULL);
        v = lui_slider(&L->u, ctrl(L, COL2, 0), (float)a->game_reverb, 0, 200, 5, t);
        a->game_reverb = (int)(v + 0.5f);
        snprintf(t, sizeof(t), "%d%%", a->reverb);
        label(L, COL2, 1, T(S_AUD_RT_REVERB));
        lui_help(&L->u, T(S_AUD_RT_REVERB), T(S_H_AUD_RT_REVERB), NULL, NULL);
        v = lui_slider(&L->u, ctrl(L, COL2, 1), (float)a->reverb, 0, 200, 5, t);
        a->reverb = (int)(v + 0.5f);
    }
}

static const int k_ps_label[NR_PS_BUTTONS] = {
    S_PS_UP, S_PS_DOWN, S_PS_LEFT, S_PS_RIGHT, S_PS_CROSS, S_PS_CIRCLE, S_PS_SQUARE, S_PS_TRIANGLE,
    S_PS_L1, S_PS_R1, S_PS_L2, S_PS_R2, S_PS_START, S_PS_SELECT
};

/* readable form of a binding */
static void binding_text(const char *b, char *out, size_t n)
{
    static const struct { const char *k, *v; } names[] = {
        { "a", "A" }, { "b", "B" }, { "x", "X" }, { "y", "Y" }, { "back", "Back" }, { "start", "Start" }, { "guide", "Guide" },
        { "leftshoulder", "LB" }, { "rightshoulder", "RB" }, { "lefttrigger", "LT" }, { "righttrigger", "RT" },
        { "leftstick", "LS" }, { "rightstick", "RS" }, { "dpup", "D-pad Up" }, { "dpdown", "D-pad Down" },
        { "dpleft", "D-pad Left" }, { "dpright", "D-pad Right" }, { "leftx-", "LS Left" }, { "leftx+", "LS Right" },
        { "lefty-", "LS Up" }, { "lefty+", "LS Down" }, { "rightx-", "RS Left" }, { "rightx+", "RS Right" },
        { "righty-", "RS Up" }, { "righty+", "RS Down" } };
    size_t i;
    if (!b || !*b) { nr_strlcpy(out, "-", n); return; }
    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) if (strcmp(b, names[i].k) == 0) { nr_strlcpy(out, names[i].v, n); return; }
    if (b[0] == 'b' && b[1] >= '0' && b[1] <= '9') { snprintf(out, n, "#%d", atoi(b + 1) + 1); return; }
    if (b[0] == 'a' && b[1] >= '0' && b[1] <= '9') { snprintf(out, n, "Axis %d%s", atoi(b + 1) + 1, strchr(b, '-') ? "-" : "+"); return; }
    if (b[0] == 'h' && b[1] >= '0' && b[1] <= '9') {
        const char *d = strchr(b, '.');
        snprintf(out, n, "Hat %d %s", atoi(b + 1) + 1, d ? d + 1 : "");
        return;
    }
    nr_strlcpy(out, b, n);
}

static void tab_controls(launcher *L)
{
    lui *u = &L->u;
    nr_port_config *pc;
    int i;
    {
        const char *items[2];
        items[0] = T(S_PLAYER1); items[1] = T(S_PLAYER2);
        label(L, COL1, 0, T(S_PLAYER));
        lui_help(u, T(S_PLAYER), T(S_H_PLAYER), T(S_C_PLAYER), NULL);
        L->ctl_player = lui_combo(u, lui_r(u, COL1 + 110, row_y(0), 150, 30), items, 2, L->ctl_player);
    }
    pc = &L->st.port[L->ctl_player];
    {
        const char *items[NR_MAX_INPUT_DEVICES + 2];
        char lab[NR_MAX_INPUT_DEVICES][200];
        static int part[NR_MAX_INPUT_DEVICES + 2];
        int c = 0, n;
        items[0] = T(S_DEV_KEYBOARD_ONLY);
        items[1] = T(S_DEV_AUTO);
        if (nr_strcasecmp(pc->device, "auto") == 0) c = 1;
        for (i = 0; i < L->ndev; i++) {
            const nr_input_device *d = &L->dev[i];
            snprintf(lab[i], sizeof(lab[i]), "%s  [%s%s%s]  %04X:%04X", d->name, d->kind == NR_DEV_SDL ? T(S_DRV_SYSTEM) : T(S_DRV_DIRECT),
                     d->accessible ? "" : ", ", d->accessible ? "" : T(S_DRV_NO_ACCESS), d->vid, d->pid);
            items[2 + i] = lab[i];
            if (strcmp(pc->device, d->id) == 0) c = 2 + i;
        }
        n = 2 + L->ndev;
        lui_text(u, 300, row_y(0) + 8, 15, LUI_DIM, T(S_DEVICE));
        for (i = 0; i < n; i++) part[i] = i < 2 ? i : 2;
        lui_help(u, T(S_DEVICE), T(S_H_DEVICE), T(S_C_DEVICE), part);
        c = lui_combo(u, lui_r(u, 410, row_y(0), 358, 30), items, n, c);
        if (c == 0) nr_strlcpy(pc->device, "keyboard", sizeof(pc->device));
        else if (c == 1) nr_strlcpy(pc->device, "auto", sizeof(pc->device));
        else nr_strlcpy(pc->device, L->dev[c - 2].id, sizeof(pc->device));
    }
    {
        /* in the order of NR_PAD_* but for the digital one, the last choice */
        static const int k_type[3] = { NR_PAD_AUTO, NR_PAD_DUALSHOCK, NR_PAD_DIGITAL };
        const char *items[3];
        int *t = &L->st.o.pad_type[L->ctl_player], c = 0;
        items[0] = T(S_PAD_TYPE_AUTO); items[1] = "DualShock"; items[2] = T(S_PAD_TYPE_DIGITAL);
        for (i = 0; i < 3; i++) if (k_type[i] == *t) c = i;
        lui_help(u, T(S_PAD_TYPE), T(S_H_PAD_TYPE), T(S_C_PAD_TYPE), NULL);
        *t = k_type[lui_combo(u, lui_r(u, 776, row_y(0), 152, 30), items, 3, c)];
    }
    if (L->ctl_player == 1) {
        label_box(L, COL1, row_y(1), 250, T(S_PORT2));
        lui_help(u, T(S_PORT2), T(S_H_PORT2), T(S_C_PORT2), NULL);
        L->st.o.pad2 = lui_toggle(u, lui_r(u, COL1 + 260, row_y(1), 172, 30), L->st.o.pad2, T(S_YES), T(S_NO));
    }
    label_box(L, COL2, row_y(1), 250, T(S_STICK_DPAD));
    lui_help(u, T(S_STICK_DPAD), T(S_H_STICK_DPAD), T(S_C_STICK_DPAD), NULL);
    pc->stick_as_dpad = lui_toggle(u, lui_r(u, COL2 + 260, row_y(1), 172, 30), pc->stick_as_dpad, T(S_YES), T(S_NO));
    ensure_pad(L);
    /* binding table: two halves of 7 buttons */
    {
        int half, k;
        int ty = row_y(2) + 6;
        for (half = 0; half < 2; half++) {
            int x0 = half ? COL2 - 16 : COL1;
            lui_text(u, x0, ty, 13, LUI_DIM, T(S_COL_BUTTON));
            lui_text(u, x0 + 110, ty, 13, LUI_DIM, T(S_COL_KEY));
            lui_text(u, x0 + 260, ty, 13, LUI_DIM, T(S_COL_PAD));
            for (k = 0; k < 7; k++) {
                int b = half * 7 + k, y = ty + 22 + k * 32;
                char kt[64], pt[96], tmp[64];
                bool kon, pon;
                const char *bind = pc->bind[b][0] ? pc->bind[b] : (L->pad ? nr_pad_default_binding(L->pad, b) : "");
                lui_text(u, x0, y + 6, 15, LUI_TEXT, T(k_ps_label[b]));
                if (L->capture_mode == 1 && L->capture_button == b) nr_strlcpy(kt, "...", sizeof(kt));
                else nr_strlcpy(kt, pc->keys[b] ? SDL_GetScancodeName((SDL_Scancode)pc->keys[b]) : "-", sizeof(kt));
                kon = pc->keys[b] && pc->keys[b] < SDL_SCANCODE_COUNT && L->kb_state[pc->keys[b]];
                lui_help(u, T(k_ps_label[b]), T(S_H_BINDING), NULL, NULL);
                if (lui_cell(u, lui_r(u, x0 + 110, y, 140, 28), kt, kon) && !L->capture_mode) {
                    L->capture_mode = 1; L->capture_button = b; L->capture_start = nr_sdl_ticks();
                }
                if (L->capture_mode == 2 && L->capture_button == b) nr_strlcpy(pt, "...", sizeof(pt));
                else {
                    binding_text(bind, tmp, sizeof(tmp));
                    if (!pc->bind[b][0] && L->pad) snprintf(pt, sizeof(pt), "%s (%s)", tmp, T(S_DEFAULT));
                    else nr_strlcpy(pt, L->pad || pc->bind[b][0] ? tmp : "-", sizeof(pt));
                }
                pon = L->pad && nr_pad_binding_active(L->pad, bind);
                lui_help(u, T(k_ps_label[b]), T(S_H_BINDING), NULL, NULL);
                if (lui_cell(u, lui_r(u, x0 + 260, y, 172, 28), pt, pon) && !L->capture_mode && L->pad) {
                    L->capture_mode = 2; L->capture_button = b; L->capture_start = nr_sdl_ticks();
                    nr_pad_capture_begin(L->pad);
                }
            }
        }
    }
    {
        int y = row_y(2) + 6 + 22 + 7 * 32 + 6;
        if (L->capture_mode) {
            char t[256];
            l10n_fill(t, sizeof(t), L->capture_mode == 1 ? S_PRESS_KEY : S_PRESS_BUTTON, T(k_ps_label[L->capture_button]), NULL);
            lui_text(u, COL1, y + 8, 15, LUI_ACCENT, t);
        } else {
            if (!L->pad) lui_text(u, COL1, y + 8, 14, LUI_DIM, T(S_NO_DEVICE_OPEN));
            else {
                if (L->no_motors) lui_text(u, COL1, y + 8, 14, LUI_DIM, T(S_NO_MOTORS));
                else if (nr_pad_has_sticks(L->pad)) {
                    char t[256], a[2][16];
                    u8 s[4];
                    nr_pad_sticks(L->pad, s);
                    for (i = 0; i < 2; i++) snprintf(a[i], sizeof(a[i]), "%+d/%+d", s[2 - 2 * i] - 128, s[3 - 2 * i] - 128);
                    l10n_fill(t, sizeof(t), S_STICKS, a[0], a[1]);
                    lui_text(u, COL1, y + 8, 14, LUI_DIM, t);
                }
                lui_help(u, T(S_BTN_RUMBLE), T(S_H_RUMBLE), NULL, NULL);
                if (lui_button(u, lui_r(u, 928 - 220 - 10 - 200, y, 200, 30), T(S_BTN_RUMBLE), false)) L->no_motors = !nr_pad_rumble(L->pad, 0xFF, 0xFF);
            }
            lui_help(u, T(S_BTN_DEFAULTS), T(S_H_DEFAULTS), NULL, NULL);
            if (lui_button(u, lui_r(u, 928 - 220, y, 220, 30), T(S_BTN_DEFAULTS), false)) {
                for (i = 0; i < NR_PS_BUTTONS; i++) {
                    pc->bind[i][0] = 0;
                    pc->keys[i] = (int)SDL_GetScancodeFromName(nr_key_default(L->ctl_player, i));
                    if (!nr_key_default(L->ctl_player, i)[0]) pc->keys[i] = 0;
                }
                pc->stick_as_dpad = true;
                L->st.o.pad_type[L->ctl_player] = NR_PAD_AUTO;
            }
        }
    }
}

static void tab_advanced(launcher *L)
{
    nr_options *o = &L->st.o;
    int i, c;
    o->natives = toggle_row(L, COL1, 0, T(S_NATIVE), T(S_H_NATIVE), T(S_C_NATIVE), o->natives);
    o->gpu_instant = !toggle_row(L, COL1, 1, T(S_GPU_TIMING), T(S_H_GPU_TIMING), T(S_C_GPU_TIMING), !o->gpu_instant);
    {
        const char *items[5];
        items[0] = T(S_AUTO); items[1] = T(S_OC_CONSOLE); items[2] = "2x"; items[3] = "3x"; items[4] = "4x";
        c = o->cpu_overclock < 0 ? 0 : o->cpu_overclock > 4 ? 4 : o->cpu_overclock;
        o->cpu_overclock = combo_row(L, COL1, 2, T(S_OVERCLOCK), T(S_H_OVERCLOCK), T(S_C_OVERCLOCK), NULL, items, 5, c);
    }
    {
        static const int th[6] = { 0, 1, 2, 4, 8, 16 };
        const char *items[6];
        items[0] = T(S_AUTO); items[1] = "1"; items[2] = "2"; items[3] = "4"; items[4] = "8"; items[5] = "16";
        c = 0;
        for (i = 0; i < 6; i++) if (th[i] == o->threads) c = i;
        o->threads = th[combo_row(L, COL1, 3, T(S_THREADS), T(S_H_THREADS), T(S_C_THREADS), NULL, items, 6, c)];
    }
    {
        const char *items[4];
        items[0] = T(S_LOG_ERRORS); items[1] = T(S_LOG_WARNINGS); items[2] = T(S_LOG_INFO); items[3] = T(S_LOG_DEBUG);
        c = o->log_level < 0 ? 0 : o->log_level > 3 ? 3 : o->log_level;
        o->log_level = combo_row(L, COL1, 4, T(S_LOG_LEVEL), T(S_H_LOG_LEVEL), T(S_C_LOG_LEVEL), NULL, items, 4, c);
    }
    o->verify = toggle_row(L, COL1, 5, T(S_VERIFY_DISC), T(S_H_VERIFY), T(S_C_VERIFY), o->verify);
    {
        const char *items[4];
        items[0] = T(S_AUTO); items[1] = T(S_PHYS_ORIGINAL); items[2] = T(S_PHYS_30); items[3] = T(S_PHYS_60);
        c = o->physics_step == 60 ? 3 : o->physics_step == 30 ? 2 : o->physics_step == 0 ? 1 : 0;
        c = combo_row(L, COL1, 6, T(S_PHYS_STEP), T(S_H_PHYS_STEP), T(S_C_PHYS_STEP), NULL, items, 4, c);
        o->physics_step = c == 3 ? 60 : c == 2 ? 30 : c == 1 ? 0 : -1;
    }
    {
        const char *items[2];
        items[0] = T(S_PHYS_WHOLE); items[1] = T(S_PHYS_FINE);
        c = o->physics_parts ? 1 : 0;
        i = combo_row(L, COL1, 7, T(S_PHYS_PARTS), T(S_H_PHYS_PARTS), T(S_C_PHYS_PARTS), NULL, items, 2, c);
        if (i != c) o->physics_parts = i ? NR_PARTS_FINE : 0;   /* a number from nrengine.ini stays */
    }
    {
        static const int number[7] = { 0, 2, 6, 16, 24, 52, 86 };
        const char *items[7];
        items[0] = T(S_OFF); items[1] = "2"; items[2] = "6"; items[3] = "16"; items[4] = "24"; items[5] = "52"; items[6] = "86";
        for (i = c = 0; i < 7; i++) if (number[i] == o->lost_truck) c = i;
        o->lost_truck = number[combo_row(L, COL1, 8, T(S_LOST_TRUCK), T(S_H_LOST_TRUCK), T(S_C_LOST_TRUCK), NULL, items, 7, c)];
    }
    o->lost_lines = toggle_row(L, COL2, 5, T(S_LOST_LINES), T(S_H_LOST_LINES), T(S_C_LOST_LINES), o->lost_lines);
    {
        lui *u = &L->u;
        char t[1200];
        lui_text(u, COL2, row_y(0) + 8, 15, LUI_DIM, T(S_FOLDERS));
        snprintf(t, sizeof(t), "nrengine.ini: %s", L->st.ini);
        lui_text_fit(u, lui_px(u, COL2), lui_px(u, row_y(1)), lui_px(u, 13), LUI_TEXT, t, lui_px(u, 430));
        snprintf(t, sizeof(t), "gamedata, mods: %s", nr_data_dir());
        lui_text_fit(u, lui_px(u, COL2), lui_px(u, row_y(1) + 22), lui_px(u, 13), LUI_TEXT, t, lui_px(u, 430));
        snprintf(t, sizeof(t), "fonts: %s", lt_font_info());
        lui_text_fit(u, lui_px(u, COL2), lui_px(u, row_y(1) + 44), lui_px(u, 13), LUI_DIM, t, lui_px(u, 430));
        lui_help(u, T(S_BTN_OPEN_USER), T(S_H_OPEN_USER), NULL, NULL);
        if (lui_button(u, lui_r(u, COL2, row_y(3), 240, 30), T(S_BTN_OPEN_USER), false)) open_folder(nr_user_dir());
        snprintf(t, sizeof(t), "CPU: %d threads, RAM: %llu MiB", L->si.cpu_threads, (unsigned long long)(L->si.ram_total >> 20));
        lui_text_fit(u, lui_px(u, COL2), lui_px(u, row_y(4)), lui_px(u, 13), LUI_DIM, t, lui_px(u, 430));
        if (L->si.gpu_vram) snprintf(t, sizeof(t), "GPU: %s, %llu MiB", L->si.gpu_name[0] ? L->si.gpu_name : "?", (unsigned long long)(L->si.gpu_vram >> 20));
        else snprintf(t, sizeof(t), "GPU: memory unknown");
        lui_text_fit(u, lui_px(u, COL2), lui_px(u, row_y(4) + 19), lui_px(u, 13), LUI_DIM, t, lui_px(u, 430));
    }
    {
        /* other mods (asset packs, cheats) = mods.load; three rows here, more in nrengine.ini */
        int k;
        for (k = 0; k < L->nmods && k < 3; k++) {
            bool was = mod_on(o->mods_extra, L->mods[k]), now = toggle_row(L, COL2, 6 + k, L->mods[k], T(S_H_MODS), T(S_C_MODS), was);
            if (now != was) {
                /* keep every other entry (also those typed in nrengine.ini), drop or add this one */
                char list[512] = "", item[128];
                const char *p = o->mods_extra;
                while (*p) {
                    const char *e = strchr(p, ',');
                    size_t n;
                    while (*p == ' ') p++;
                    n = e ? (size_t)(e - p) : strlen(p);
                    while (n && p[n - 1] == ' ') n--;
                    if (n && n < sizeof(item)) {
                        memcpy(item, p, n);
                        item[n] = 0;
                        if (strcmp(item, L->mods[k]) != 0) {
                            if (list[0]) strncat(list, ", ", sizeof(list) - strlen(list) - 1);
                            strncat(list, item, sizeof(list) - strlen(list) - 1);
                        }
                    }
                    if (!e) break;
                    p = e + 1;
                }
                if (now) {
                    if (list[0]) strncat(list, ", ", sizeof(list) - strlen(list) - 1);
                    strncat(list, L->mods[k], sizeof(list) - strlen(list) - 1);
                }
                nr_strlcpy(o->mods_extra, list, sizeof(o->mods_extra));
            }
        }
    }
}

/* ------------------------------------------------------------ file browser */

typedef struct { launcher *L; } br_ctx;

static bool image_ext(const char *n)
{
    size_t l = strlen(n);
    return l > 4 && (nr_strcasecmp(n + l - 4, ".cue") == 0 || nr_strcasecmp(n + l - 4, ".bin") == 0 ||
                     nr_strcasecmp(n + l - 4, ".iso") == 0 || nr_strcasecmp(n + l - 4, ".img") == 0 ||
                     nr_strcasecmp(n + l - 4, ".chd") == 0);
}

static void br_cb(void *user, const char *name, bool is_dir)
{
    launcher *L = ((br_ctx *)user)->L;
    if (L->nbent >= 256 || name[0] == '.') return;
    if (!is_dir && !image_ext(name)) return;
    nr_strlcpy(L->bent[L->nbent], name, sizeof(L->bent[0]));
    L->bent_dir[L->nbent] = is_dir;
    L->nbent++;
}

static int br_cmp_launcher_index;
static launcher *g_sort_L;
static int br_cmp(const void *a, const void *b)
{
    int ia = *(const int *)a, ib = *(const int *)b;
    if (g_sort_L->bent_dir[ia] != g_sort_L->bent_dir[ib]) return g_sort_L->bent_dir[ia] ? -1 : 1;
    return nr_strcasecmp(g_sort_L->bent[ia], g_sort_L->bent[ib]);
}

static void browse_open(launcher *L, const char *dir)
{
    br_ctx c;
    int idx[256], i;
    char tmp[256][256];
    bool tdir[256];
    c.L = L;
    nr_strlcpy(L->bdir, dir, sizeof(L->bdir));
    L->nbent = 0;
    nr_list_dir(dir, br_cb, &c);
    for (i = 0; i < L->nbent; i++) idx[i] = i;
    g_sort_L = L;
    (void)br_cmp_launcher_index;
    qsort(idx, (size_t)L->nbent, sizeof(int), br_cmp);
    for (i = 0; i < L->nbent; i++) { memcpy(tmp[i], L->bent[idx[i]], sizeof(tmp[0])); tdir[i] = L->bent_dir[idx[i]]; }
    for (i = 0; i < L->nbent; i++) { memcpy(L->bent[i], tmp[i], sizeof(tmp[0])); L->bent_dir[i] = tdir[i]; }
    L->bscroll = 0;
    L->browsing = true;
    L->u.focus = 0;
}

static void browse_up(launcher *L)
{
    char d[1024];
    char *s;
    nr_strlcpy(d, L->bdir, sizeof(d));
    s = strrchr(d, '/');
    if (s && s != d) *s = 0;
    else nr_strlcpy(d, "/", sizeof(d));
    browse_open(L, d);
}

static void draw_browser(launcher *L)
{
    lui *u = &L->u;
    int vis = 11, i;
    lui_fill(u, lui_r(u, 16, 104, 928, 470), LUI_PANEL);
    lui_text(u, 32, 112, 17, LUI_ACCENT, T(S_BROWSE_TITLE));
    lui_text_fit(u, lui_px(u, 32), lui_px(u, 138), lui_px(u, 14), LUI_DIM, L->bdir, lui_px(u, 890));
    if (u->wheel) { L->bscroll -= u->wheel * 3; }
    if (u->focus >= 0 && u->focus < L->nbent) {
        if (u->focus < L->bscroll) L->bscroll = u->focus;
        if (u->focus >= L->bscroll + vis) L->bscroll = u->focus - vis + 1;
    }
    if (L->bscroll > L->nbent - vis) L->bscroll = L->nbent - vis;
    if (L->bscroll < 0) L->bscroll = 0;
    /* hidden ids for entries above the window keep focus numbering stable */
    u->next_id = L->bscroll;
    for (i = L->bscroll; i < L->nbent && i < L->bscroll + vis; i++) {
        char t[300];
        snprintf(t, sizeof(t), "%s%s", L->bent[i], L->bent_dir[i] ? "/" : "");
        lui_help(u, NULL, T(S_BROWSE_HINT), NULL, NULL);
        if (lui_cell(u, lui_r(u, 32, 162 + (i - L->bscroll) * 32, 896, 28), t, false)) {
            char p[1300];
            nr_path_join(p, sizeof(p), L->bdir, L->bent[i]);
            if (L->bent_dir[i]) { browse_open(L, p); return; }
            nr_strlcpy(L->st.o.cfg_disc, p, sizeof(L->st.o.cfg_disc));
            L->st.o.cfg_disc_image[0] = 0;
            L->browsing = false;
            update_disc_status(L);
            return;
        }
    }
    u->next_id = L->nbent > u->next_id ? L->nbent : u->next_id;
    lui_help(u, T(S_BTN_UP), T(S_H_BTN_UP), NULL, NULL);
    if (lui_button(u, lui_r(u, 32, 530, 200, 32), T(S_BTN_UP), false)) { browse_up(L); return; }
    lui_help(u, T(S_BTN_CANCEL), T(S_H_BTN_CANCEL), NULL, NULL);
    if (lui_button(u, lui_r(u, 248, 530, 160, 32), T(S_BTN_CANCEL), false)) L->browsing = false;
    lui_text(u, 430, 538, 13, LUI_DIM, T(S_BROWSE_HINT));
}

/* ------------------------------------------------------------ frame */

static void draw_banner(launcher *L)
{
    lui *u = &L->u;
    int x, y, bh = lui_px(u, 92), sq = lui_px(u, 8);
    for (y = 0; y < bh && y < u->s.h; y++) {
        u32 r = 30 + 90 * (u32)(bh - y) / (u32)bh, g = 12 + 10 * (u32)(bh - y) / (u32)bh, b = 12;
        for (x = 0; x < u->s.w; x++) {
            u32 rr = r + (u32)(x * 40 / (u->s.w ? u->s.w : 1));
            u->s.px[y * u->s.w + x] = (rr > 255 ? 255 : rr) | (g << 8) | (b << 16) | 0xFF000000u;
        }
    }
    /* checkered flag strip */
    for (y = bh - 2 * sq; y < bh; y++)
        for (x = u->s.w - lui_px(u, 300); x < u->s.w; x++) {
            bool w = (((x / sq) + (y / sq)) & 1) != 0;
            if (x >= 0 && y >= 0) u->s.px[y * u->s.w + x] = w ? 0xFFF0F0F0u : 0xFF141414u;
        }
    {
        lui_rect stripe = lui_r(u, 0, 88, LW, 4);
        lui_fill(u, stripe, LUI_ACCENT);
    }
    lui_text(u, 30, 10, 40, 0xFF101010u, "NR ENGINE");
    lui_text(u, 28, 8, 40, LUI_TEXT, "NR ENGINE");
    lui_text(u, 31, 9, 40, LUI_TEXT, "NR ENGINE");
    lui_text(u, 30, 62, 14, 0xFFD8D8D8u, T(S_SUBTITLE));
}

static void frame(launcher *L)
{
    lui *u = &L->u;
    int i;
    static const int tab_label[TAB_COUNT] = { S_TAB_GENERAL, S_TAB_GRAPHICS, S_TAB_EFFECTS, S_TAB_SCENE, S_TAB_AUDIO, S_TAB_CONTROLS, S_TAB_ADVANCED };
    for (i = 0; i < u->s.w * u->s.h; i++) u->s.px[i] = LUI_BG;
    lui_begin(u, u->s.w, u->s.h);
    draw_banner(L);
    if (L->browsing) {
        draw_browser(L);
        lui_end(u);
        return;
    }
    if (u->key == LK_PREV_TAB) { L->tab = (L->tab + TAB_COUNT - 1) % TAB_COUNT; u->focus = 0; u->key = LK_NONE; }
    if (u->key == LK_NEXT_TAB) { L->tab = (L->tab + 1) % TAB_COUNT; u->focus = 0; u->key = LK_NONE; }
    for (i = 0; i < TAB_COUNT; i++)
        if (lui_tab(u, lui_r(u, 16 + i * 133, 96, 130, 36), T(tab_label[i]), L->tab == i) && L->tab != i) { L->tab = i; u->focus = 0; }
    lui_fill(u, lui_r(u, 16, 132, 928, 410), LUI_PANEL);
    switch (L->tab) {
    case TAB_GENERAL: tab_general(L); break;
    case TAB_GRAPHICS: tab_graphics(L); break;
    case TAB_EFFECTS: tab_effects(L); break;
    case TAB_SCENE: tab_scene(L); break;
    case TAB_AUDIO: tab_audio(L); break;
    case TAB_CONTROLS: tab_controls(L); break;
    default: tab_advanced(L); break;
    }
    /* footer */
    lui_help(u, T(S_BTN_SAVE), T(S_H_SAVE), NULL, NULL);
    if (lui_button(u, lui_r(u, 566, 590, 120, 38), T(S_BTN_SAVE), false)) {
        if (settings_save(&L->st)) set_status(L, LUI_GREEN, "%s", T(S_STATUS_SAVED));
        else set_status(L, LUI_RED, "%s", T(S_STATUS_SAVE_FAILED));
    }
    lui_help(u, T(S_BTN_PLAY), T(S_H_PLAY), NULL, NULL);
    if (lui_button(u, lui_r(u, 696, 590, 140, 38), T(S_BTN_PLAY), true) || L->autoplay == 1) {
        L->autoplay = 2;
        char exe[1100], err[256], token[33], logf[1100];
        const char *argv[8];
        nr_sibling_exe(exe, sizeof(exe), "nrengine");
        /* the engine reads its settings from the file: do not start it with old ones */
        if (!settings_save(&L->st)) set_status(L, LUI_RED, "%s", T(S_STATUS_SAVE_FAILED));
        else if (!nr_file_exists(exe)) set_status(L, LUI_RED, "%s", T(S_STATUS_ENGINE_MISSING));
        else {
            nr_session_token(token);
            nr_path_join(logf, sizeof(logf), nr_user_dir(), "nrengine.log");
            argv[0] = exe; argv[1] = "--config"; argv[2] = L->st.ini; argv[3] = "--launcher-session"; argv[4] = token;
            argv[5] = "--log-file"; argv[6] = logf; argv[7] = NULL;
            {
                /* keep the previous session's log as nrengine.log.1 */
                char prev[1110];
                snprintf(prev, sizeof(prev), "%s.1", logf);
                if (nr_file_exists(logf)) { nr_remove(prev); nr_rename_noreplace(logf, prev); }
            }
            L->engine = nr_proc_spawn(argv, NR_SESSION_ENV, token, err, sizeof(err));
            if (!L->engine) set_status(L, LUI_RED, "%s", err);
            else {
                L->running = true;
                set_status(L, LUI_TEXT, "%s", T(S_STATUS_RUNNING));
                SDL_HideWindow(L->win);
            }
        }
    }
    lui_help(u, T(S_BTN_QUIT), T(S_H_QUIT), NULL, NULL);
    if (lui_button(u, lui_r(u, 846, 590, 98, 38), T(S_BTN_QUIT), false)) {
        SDL_Event q;
        q.type = SDL_EVENT_QUIT;
        SDL_PushEvent(&q);
    }
    {
        int px = lt_width(lui_px(u, 14), L->status) <= lui_px(u, 920) ? lui_px(u, 14) : lui_px(u, 12);
        lui_text_fit(u, lui_px(u, 20), lui_px(u, 570), px, L->status_color, L->status, lui_px(u, 920));
    }
    lui_text(u, 20, 600, 13, LUI_DIM, "NR Engine " NR_VERSION_STRING);
    lui_end(u);
}

#ifdef NR_TEST_HOOKS
static nr_sdl_rumbled SDLCALL test_motors(void *user, Uint16 low, Uint16 high)
{
    (void)user;
    fprintf(stderr, "motors: slow %04X, fast %04X\n", low, high);
#ifdef NR_SDL3
    return true;
#else
    return 0;
#endif
}

/* test hook NRLAUNCHER_TEST_AUDIT=1: every page with every renderer, and a
 * line for each control or choice without an explanation */
static void audit(launcher *L)
{
    static const char *const ren[] = { "auto", "opengl", "vulkan", "d3d9", "d3d10", "d3d11", "d3d12", "software" };
    nr_options *o = &L->st.o;
    int l, i, t, p, k;
    L->u.audit = true;
    for (l = 0; l < l10n_count(); l++) {
        l10n_set(l);
        for (i = 0; i < (int)NR_ARRAY_COUNT(ren); i++) for (k = 0; k < 2; k++) {
            nr_strlcpy(o->renderer, ren[i], sizeof(o->renderer));
            o->gfx.fsr1 = k == 0; o->gfx.cas = k == 1; o->gfx.texture_filter = 1;
            if (k) nr_scene_preset(&o->gfx.scene, NR_SC_PRESET_HIGH); else o->gfx.scene.fog = 0.77f;
            for (p = GFX_UPSCALER_OFF; p < GFX_UPSCALER_COUNT; p++) { o->gfx.upscaler = (nr_gfx_upscaler)p; L->tab = TAB_GRAPHICS; frame(L); }
            for (t = 0; t < TAB_COUNT; t++) for (p = 0; p < 3; p++) { L->tab = t; L->scene_page = p; L->ctl_player = p & 1; frame(L); }
            L->browsing = true; frame(L); L->browsing = false;
        }
    }
    printf("explanations: %d controls seen, %d without\n", L->u.audited, L->u.unexplained);
    fflush(stdout);
}
#endif

/* ------------------------------------------------------------ main */

static lui_key map_key(SDL_Keycode k, Uint16 mod)
{
    switch (k) {
    case SDLK_UP: return LK_UP;
    case SDLK_DOWN: return LK_DOWN;
    case SDLK_LEFT: return LK_LEFT;
    case SDLK_RIGHT: return LK_RIGHT;
    case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: return LK_ENTER;
    case SDLK_ESCAPE: return LK_BACK;
    case SDLK_PAGEUP: return LK_PREV_TAB;
    case SDLK_PAGEDOWN: return LK_NEXT_TAB;
    case SDLK_HOME: return LK_HOME;
    case SDLK_END: return LK_END;
    case SDLK_TAB: return (mod & SDL_KMOD_SHIFT) ? LK_UP : LK_DOWN;
    default: return LK_NONE;
    }
}

static lui_key map_button(Uint8 b)
{
    switch (b) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return LK_UP;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return LK_DOWN;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return LK_LEFT;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return LK_RIGHT;
    case SDL_GAMEPAD_BUTTON_SOUTH: return LK_ENTER;
    case SDL_GAMEPAD_BUTTON_EAST: return LK_BACK;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return LK_PREV_TAB;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return LK_NEXT_TAB;
    default: return LK_NONE;
    }
}

static void choose_ui_language(launcher *L)
{
    nr_config *c = nr_config_load(L->st.ini);
    const char *code = nr_config_get(c, "launcher.language", "");
    int idx = l10n_find(code);
    if (idx < 0) idx = 0;   /* English (US) unless the player chose another language */
    nr_config_free(c);
    if (idx != 0 && !lt_set_script(l10n_get(idx)->script)) { idx = 0; lt_set_script(LT_LATIN); }
    l10n_set(idx);
}

static bool ensure_target(launcher *L)
{
    int w, h;
    nr_sdl_output_size(L->ren, &w, &h);
    if (w <= 0 || h <= 0) return false;
    if (!L->tex || w != L->tw || h != L->th) {
        if (L->tex) SDL_DestroyTexture(L->tex);
        L->tex = SDL_CreateTexture(L->ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, w, h);
        free(L->u.s.px);
        L->u.s.px = (u32 *)malloc((size_t)w * h * 4);
        L->u.s.w = w; L->u.s.h = h;
        L->tw = w; L->th = h;
    }
    {
        float kx = (float)w / LW, ky = (float)h / LH;
        L->u.k = kx < ky ? kx : ky;
    }
    return L->tex && L->u.s.px;
}

int main(int argc, char **argv)
{
    static launcher Ls;
    launcher *L = &Ls;
    bool quit = false;
    float scale = 1.0f;
    (void)argc; (void)argv;
    nr_utf8_args(&argc, &argv);
    nr_paths_init();
    nr_crash_init("nrlauncher", nr_user_dir());
    nr_log_set_level(NR_LOG_WARN);
    if (!nr_sdl_init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_JOYSTICK)) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
#ifdef NR_TEST_HOOKS
    if (getenv("NRLAUNCHER_TEST_PAD")) {        /* a controller of software, for the Controls tab */
        u32 id;
        if (!nr_sdl_virtual_pad(test_motors, &id)) fprintf(stderr, "no virtual controller: %s\n", SDL_GetError());
    }
#endif
    lt_init();
    settings_load(&L->st);
    nr_sysinfo_query(&L->si);
    choose_ui_language(L);
    {
        SDL_Rect r;
        if (nr_sdl_display_bounds(&r)) {
            float k = (float)r.h * 0.85f / LH;
            if (k > 1.6f) k = 1.6f;
            if (k < 1.0f) k = 1.0f;
            if (LW * k > r.w * 0.95f) k = r.w * 0.95f / LW;
            scale = k < 0.6f ? 0.6f : k;
        }
    }
    L->win = nr_sdl_window(T(S_WINDOW_TITLE), (int)(LW * scale), (int)(LH * scale), false, false);
    if (!L->win) { fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError()); SDL_Quit(); return 1; }
    SDL_SetWindowMinimumSize(L->win, LW / 2, LH / 2);
    L->ren = nr_sdl_renderer(L->win, false, true);
    if (!L->ren) L->ren = nr_sdl_renderer(L->win, true, false);
    if (!L->ren) { fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError()); SDL_Quit(); return 1; }
    L->u.focus = -1;
    L->u.popup_id = -1;
    L->u.popup_result_id = -1;
    L->u.drag_id = -1;
    L->status_color = LUI_TEXT;
    scan_discs(L);
    scan_languages(L);
    scan_mods(L);
    scan_scene_files(L);
    scan_devices(L);
    update_disc_status(L);

    /* test hooks (used by the automated screenshots of every language/tab) */
    {
        const char *t = getenv("NRLAUNCHER_TAB"), *lg = getenv("NRLAUNCHER_LANG");
        if (t) L->tab = atoi(t) % TAB_COUNT;
        if (t && strchr(t, '+')) L->scene_page = strstr(t, "++") ? 2 : 1;      /* "3+", "3++": the other pages of the Scene tab */
        if (lg && l10n_find(lg) >= 0) {
            int i = l10n_find(lg);
            if (lt_set_script(l10n_get(i)->script)) l10n_set(i);
            update_disc_status(L);
        }
    }
    while (!quit) {
        SDL_Event ev;
        Uint32 mstate;
        int mx, my;
        if (L->running) {
            int code = 0;
            while (SDL_PollEvent(&ev)) { }
            if (nr_proc_done(L->engine, &code)) {
                char logf[1100], num[16];
                nr_proc_free(L->engine);
                L->engine = NULL;
                L->running = false;
                if (code == 0) break;               /* normal exit: the launcher closes too */
                nr_path_join(logf, sizeof(logf), nr_user_dir(), "nrengine.log");
                snprintf(num, sizeof(num), "%d", code);
                set_status_text(L, LUI_RED, S_STATUS_ENGINE_ERR, num, logf);
                SDL_ShowWindow(L->win);
                SDL_RaiseWindow(L->win);
            } else {
                SDL_Delay(100);
                continue;
            }
        }
        while (SDL_PollEvent(&ev)) {
            switch (ev.type) {
            case SDL_EVENT_QUIT: quit = true; break;
            case SDL_EVENT_KEY_DOWN:
                if ((unsigned)NR_SDL_SCAN(ev) < SDL_SCANCODE_COUNT) L->kb_state[NR_SDL_SCAN(ev)] = true;
                if (L->capture_mode) {
                    nr_port_config *pc = &L->st.port[L->ctl_player];
                    SDL_Scancode sc = NR_SDL_SCAN(ev);
                    if (sc == SDL_SCANCODE_ESCAPE) L->capture_mode = 0;
                    else if (sc == SDL_SCANCODE_BACKSPACE) {
                        if (L->capture_mode == 1) pc->keys[L->capture_button] = 0;
                        else pc->bind[L->capture_button][0] = 0;
                        L->capture_mode = 0;
                    } else if (L->capture_mode == 1 && nr_sdl_ticks() - L->capture_start > 150) {
                        pc->keys[L->capture_button] = (int)sc;
                        L->capture_mode = 0;
                    }
                    break;
                }
                if (L->browsing && NR_SDL_KEY(ev) == SDLK_ESCAPE) { L->browsing = false; break; }
                if (L->browsing && NR_SDL_KEY(ev) == SDLK_BACKSPACE) { browse_up(L); break; }
                L->u.key = map_key(NR_SDL_KEY(ev), NR_SDL_MOD(ev));
                break;
            case SDL_EVENT_KEY_UP:
                if ((unsigned)NR_SDL_SCAN(ev) < SDL_SCANCODE_COUNT) L->kb_state[NR_SDL_SCAN(ev)] = false;
                break;
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
                if (!L->capture_mode) L->u.key = map_button(NR_SDL_PAD_BUTTON(ev));
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
                if (ev.button.button == SDL_BUTTON_LEFT) L->u.mpressed = true;
                break;
            case SDL_EVENT_MOUSE_BUTTON_UP:
                if (ev.button.button == SDL_BUTTON_LEFT) L->u.mreleased = true;
                break;
            case SDL_EVENT_MOUSE_WHEEL:
                L->u.wheel += (int)ev.wheel.y;
                break;
            case SDL_EVENT_JOYSTICK_ADDED:
            case SDL_EVENT_JOYSTICK_REMOVED:
                scan_devices(L);
                L->pad_for[0] = 0;          /* reopen */
                nr_pad_close(L->pad);
                L->pad = NULL;
                break;
            default: break;
            }
        }
        if (quit) break;
        /* controller capture */
        if (L->capture_mode == 2) {
            char b[32];
            nr_pad_update(L->pad);
            if (nr_pad_capture(L->pad, b, sizeof(b))) {
                nr_strlcpy(L->st.port[L->ctl_player].bind[L->capture_button], b, sizeof(L->st.port[0].bind[0]));
                L->capture_mode = 0;
            } else if (nr_sdl_ticks() - L->capture_start > 10000) L->capture_mode = 0;
        } else if (L->pad) {
            nr_pad_update(L->pad);
        }
        if (!ensure_target(L)) { SDL_Delay(50); continue; }
        mstate = nr_sdl_mouse(&mx, &my);
        {
            int ww, wh;
            SDL_GetWindowSize(L->win, &ww, &wh);
            L->u.mx = ww > 0 ? mx * L->tw / ww : mx;
            L->u.my = wh > 0 ? my * L->th / wh : my;
        }
        L->u.mdown = (mstate & SDL_BUTTON_LMASK) != 0;
        L->u.now = nr_sdl_ticks();
#ifdef NR_TEST_HOOKS
        /* test hooks (builds with -DNR_TEST_HOOKS=ON only) */
        if (!L->autoplay && getenv("NRLAUNCHER_AUTOPLAY") && nr_sdl_ticks() > 1500) L->autoplay = 1;
        {   /* NRLAUNCHER_TEST_POINTER="x,y": the pointer rests there (after the clicks) */
            const char *e = getenv("NRLAUNCHER_TEST_POINTER");
            int px, py;
            if (e && sscanf(e, "%d,%d", &px, &py) == 2) { L->u.mx = px; L->u.my = py; }
        }
        {   /* test hook: NRLAUNCHER_TEST_CLICKS="x,y;x,y;..." clicks at window pixel
             * positions, one every 8 frames (used to reproduce UI problems) */
            static int tframe;
            const char *clicks = getenv("NRLAUNCHER_TEST_CLICKS");
            if (clicks) {
                int k = tframe / 8, ph = tframe % 8, i = 0, cx, cy;
                const char *c = clicks;
                while (c && i < k) { c = strchr(c, ';'); if (c) c++; i++; }
                if (c && *c && sscanf(c, "%d,%d", &cx, &cy) == 2 && (ph == 4 || ph == 5)) {
                    L->u.mx = cx; L->u.my = cy;
                    if (ph == 4) { L->u.mpressed = true; L->u.mdown = true; }
                    else L->u.mreleased = true;
                }
            }
            tframe++;
        }
#endif
#ifdef NR_TEST_HOOKS
        if (getenv("NRLAUNCHER_TEST_AUDIT")) { audit(L); quit = true; }
#endif
        frame(L);
#ifdef NR_TEST_HOOKS
        {
            static int nframes;
            const char *shot = getenv("NRLAUNCHER_SCREENSHOT"), *sf = getenv("NRLAUNCHER_SCREENSHOT_FRAME");
            if (shot && ++nframes == (sf ? atoi(sf) : 10)) { nr_write_png(shot, L->u.s.px, L->u.s.w, L->u.s.h); quit = true; }
        }
#endif
        SDL_UpdateTexture(L->tex, NULL, L->u.s.px, L->tw * 4);
        SDL_RenderClear(L->ren);
        nr_sdl_render_texture(L->ren, L->tex, NULL, NULL);
        SDL_RenderPresent(L->ren);
    }
    nr_pad_close(L->pad);
    free(L->test_src);
    free(L->test_dst);
    free(L->u.s.px);
    if (L->tex) SDL_DestroyTexture(L->tex);
    SDL_DestroyRenderer(L->ren);
    SDL_DestroyWindow(L->win);
    lt_shutdown();
    SDL_Quit();
    return 0;
}
