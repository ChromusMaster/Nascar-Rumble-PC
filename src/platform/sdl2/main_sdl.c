/* SDL2 frontend of the engine: window, video backend, audio output and
 * controller input.
 *
 * The engine window is started by the launcher (nrlauncher), where every
 * setting is chosen; it reads them from nrengine.ini. Started directly, it
 * opens the launcher instead. While the game runs only these keys are
 * handled: Esc (pause + "Do you want to close the Engine?", then whether to
 * save the state of the game), F11 (switch window/full screen) and F12
 * (screenshot). Closing the window saves the state by itself when none was
 * saved since the start; the next start asks whether to open the last one.
 * The engine core has no SDL dependency; all platform code lives under
 * src/platform. */
#include "../../app/app.h"
#include "../../app/audio_sync.h"
#include "../../app/gamestate.h"
#include "../../app/savestate.h"
#include "../../common/paths.h"
#include "../../common/proc.h"
#include "../../common/crash.h"
#include "../../common/thread.h"
#include "../../input/input.h"
#include "../../launcher/l10n.h"
#include "../../ui/ui.h"
#include "../drawer.h"
#include "../gpuload.h"
#include "../present.h"
#include "../video.h"
#include "../../render/upscale.h"
#include "../../render/scenefx.h"
#include "../../render/dynres.h"
#include "../../render/gpulimit.h"
#include "../../audio/ambience.h"
#include "../sysinfo.h"

#include "../nr_sdl.h"
#ifdef NR_SDL3
#include <SDL3/SDL_main.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NTSC_FPS (53693175.0 / (3413.0 * 263.0))   /* 59.817 Hz, same clock as the emulated GPU */

static void show_error(const char *msg)
{
    NR_ERR("app", "%s", msg);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "NR Engine", msg, NULL);
}

/* ------------------------------------------------------------ backends */

static void *window_handle(SDL_Window *w, const nr_vbackend *b)
{
    if (strcmp(b->name, "software") == 0 || b->needs_gl_window || b->needs_vk_window) return w;
    return nr_sdl_native_window(w);
}

static SDL_Window *make_window(const nr_options *o, int kind)
{
    int scale = o->scale > 0 ? o->scale : 3;
    /* a 16:9 picture (widescreen) gets a 16:9 window: no black bars */
    int w = o->gfx.aspect == GFX_AR_16_9 ? (240 * scale * 16 + 8) / 9 : 320 * scale;
#ifdef NR_TEST_HOOKS
    /* test hook: the whole program without anything on the screen */
    if (getenv("NRENGINE_TEST_HIDDEN")) return nr_sdl_hidden_window(w, 240 * scale, kind);
#endif
    return nr_sdl_window("NASCAR Rumble - NR Engine", w, 240 * scale, kind, o->fullscreen);
}

/* Tries the chosen renderer, then the fallbacks. The window is recreated
 * when a backend needs another kind (OpenGL, Vulkan) than the current one. */
static bool open_backend(SDL_Window **win, const nr_options *o, nr_vbackend *b, const nr_sysinfo *si, bool measure)
{
    const char *order[8];
    int n = 0, i;
    char err[256];
    if (nr_strcasecmp(o->renderer, "auto") == 0) {
#ifdef _WIN32
        order[n++] = "d3d11"; order[n++] = "opengl"; order[n++] = "d3d10"; order[n++] = "d3d9";
#else
        order[n++] = "opengl"; order[n++] = "vulkan";
#endif
    } else if (nr_strcasecmp(o->renderer, "software") != 0) {
        order[n++] = o->renderer;
        if (nr_strcasecmp(o->renderer, "opengl") != 0) order[n++] = "opengl";
    }
    order[n++] = "software";
    for (i = 0; i < n; i++) {
        char lname[16];
        size_t k;
        int kind, now;
        for (k = 0; k + 1 < sizeof(lname) && order[i][k]; k++) lname[k] = (char)SDL_tolower(order[i][k]);
        lname[k] = 0;
        if (!nr_video_create(lname, b)) { NR_WARN("video", "renderer '%s' is not available on this platform", lname); continue; }
        kind = b->needs_gl_window ? NR_WINDOW_GL : b->needs_vk_window ? NR_WINDOW_VULKAN : NR_WINDOW_PLAIN;
        b->measure = measure;
        now = !*win ? kind : SDL_GetWindowFlags(*win) & SDL_WINDOW_OPENGL ? NR_WINDOW_GL : SDL_GetWindowFlags(*win) & SDL_WINDOW_VULKAN ? NR_WINDOW_VULKAN : NR_WINDOW_PLAIN;
        if (now != kind) { SDL_DestroyWindow(*win); *win = NULL; }
        if (!*win) {
            *win = make_window(o, kind);
            if (!*win) { NR_WARN("video", "cannot create the window: %s", SDL_GetError()); continue; }
        }
        err[0] = 0;
        nr_gfx_set_memory_scale_limit(nr_sysinfo_scale_limit(si, strcmp(lname, "software") == 0));
        if (b->init(b, window_handle(*win, b), &o->gfx, err, sizeof(err))) {
            NR_INFO("video", "renderer: %s%s%s", b->name, b->description[0] ? " - " : "", b->description);
            if (nr_strcasecmp(lname, o->renderer) != 0 && nr_strcasecmp(o->renderer, "auto") != 0)
                NR_WARN("video", "the chosen renderer '%s' could not be used; using '%s'", o->renderer, lname);
            return true;
        }
        NR_WARN("video", "cannot start '%s': %s", lname, err);
        if (b->shutdown && b->impl) b->shutdown(b);
    }
    return false;
}

/* ------------------------------------------------------------ input */

typedef struct {
    nr_port_config cfg[2];
    nr_pad *pad[2];
    bool port2;
    u8 small[2], large[2];      /* motors, as told last */
    u64 told[2];
} ports;

/* the motors of the controllers as the game wants them; again every half second
 * while they run, for they stop by themselves after one */
static void motors(const nr_app *a, ports *pt, bool quiet)
{
    const u64 now = nr_sdl_ticks();
    int i;
    for (i = 0; i < 2; i++) {
        const u8 small = quiet ? 0 : a->pad_motor[i][0], large = quiet ? 0 : a->pad_motor[i][1];
        if (small == pt->small[i] && large == pt->large[i] && (!(small || large) || now - pt->told[i] < 500)) continue;
        pt->small[i] = small; pt->large[i] = large; pt->told[i] = now;
        nr_pad_rumble(pt->pad[i], small, large);
    }
}

static void ports_open(ports *pt)
{
    int i;
    for (i = 0; i < 2; i++) {
        if (pt->pad[i]) { nr_pad_close(pt->pad[i]); pt->pad[i] = NULL; }
        if (i == 1 && !pt->port2) continue;
        pt->pad[i] = nr_pad_open(pt->cfg[i].device, i);
        if (pt->pad[i]) NR_INFO("input", "port %d: %s", i + 1, nr_pad_name(pt->pad[i]));
    }
}

static nr_ui_key map_key(SDL_Keycode k)
{
    switch (k) {
    case SDLK_UP: return UI_KEY_UP;
    case SDLK_DOWN: return UI_KEY_DOWN;
    case SDLK_LEFT: return UI_KEY_LEFT;
    case SDLK_RIGHT: return UI_KEY_RIGHT;
    case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: return UI_KEY_ACCEPT;
    case SDLK_ESCAPE: case SDLK_BACKSPACE: return UI_KEY_BACK;
    default: return UI_KEY_NONE;
    }
}

static nr_ui_key map_button(Uint8 b)
{
    switch (b) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return UI_KEY_UP;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return UI_KEY_DOWN;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return UI_KEY_LEFT;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return UI_KEY_RIGHT;
    case SDL_GAMEPAD_BUTTON_SOUTH: case SDL_GAMEPAD_BUTTON_START: return UI_KEY_ACCEPT;
    case SDL_GAMEPAD_BUTTON_EAST: return UI_KEY_BACK;
    default: return UI_KEY_NONE;
    }
}

/* ------------------------------------------------------------ main */

/* adds the weather of the scene effects to the sound about to be played */
static void mix_weather(nr_app *a, nr_ambience *amb, s16 *buf, u32 frames, int ch)
{
    const nr_scene_settings *s = &a->opt.gfx.scene;
    nr_gamestate g;
    bool race;
    if (s->weather == NR_SC_WX_CLEAR || !s->weather_sound || !a->gpu_backend || !frames) return;
    race = a->rec && !a->rec->display.pillarbox && nr_gamestate_read(a->p, 0, &g);
    nr_ambience_mix(amb, buf, frames, ch, race && s->weather == NR_SC_WX_RAIN ? s->weather_amount : 0.0f,
                    race && s->weather == NR_SC_WX_SNOW ? s->weather_amount : 0.0f, race ? (float)g.speed_mph * 0.44704f : 0.0f);
}

static int start_launcher(void)
{
    char path[1100], err[256];
    const char *argv[2];
    nr_proc *p;
    nr_sibling_exe(path, sizeof(path), "nrlauncher");
    if (!nr_file_exists(path)) {
        show_error("NR Engine must be started from the launcher (nrlauncher), which was not found next to this program.");
        return 2;
    }
    argv[0] = path;
    argv[1] = NULL;
    p = nr_proc_spawn(argv, NULL, NULL, err, sizeof(err));
    if (!p) { show_error(err); return 2; }
    nr_proc_free(p);
    return 0;
}

/* what the window shows now: the picture and what lies over it */
static void frame_shown(nr_app *a, const nr_vbackend *vb, SDL_Window *win, nr_ui *ui, u32 now, bool allow_hires_24, nr_vpresent *pr)
{
    int w, h;
    SDL_GetWindowSize(win, &w, &h);
    nr_present_fill(a, vb, w, h, allow_hires_24, pr);
    if (ui->show_telemetry) {
        int k;
        for (k = 0; k < 2; k++) {
            nr_gamestate gs;
            ui->telemetry[k][0] = 0;
            if (nr_gamestate_read(a->p, k, &gs)) nr_gamestate_format(&gs, k, ui->telemetry[k], sizeof(ui->telemetry[k]));
        }
        if (!ui->telemetry[0][0] && !ui->telemetry[1][0]) nr_strlcpy(ui->telemetry[0], "telemetry: not in a race", sizeof(ui->telemetry[0]));
    }
    if (nr_ui_render(ui, pr->win_w, pr->win_h, now)) pr->overlay = &ui->cv;
}

static void present_frame(nr_app *a, nr_vbackend *vb, SDL_Window *win, nr_ui *ui, u32 now, bool allow_hires_24)
{
    nr_vpresent pr;
    frame_shown(a, vb, win, ui, now, allow_hires_24, &pr);
    vb->present(vb, &pr);
}

/* ------------------------------------------------------------ limit of the graphics card */

typedef struct {
    nr_gpulimit g;
    nr_gpuload *load;          /* the system's figures; NULL: the renderer's own */
    bool measure;              /* the renderer has to measure */
    double next;               /* time of the next reading */
    nr_rdisplay seen;          /* what the last picture showed */
    double flipped;            /* when the game last showed another buffer */
    double base;               /* work of renderers that are gone */
    double last;
} limiter;

/* test hook NRENGINE_TEST_SLOW=N: everything N times slower, so that the card
 * has an Nth of the work while the limit sees the whole of it */
static double test_slow(void)
{
#ifdef NR_TEST_HOOKS
    static double v;
    if (v <= 0.0) { const char *e = getenv("NRENGINE_TEST_SLOW"); v = e && atof(e) > 1.0 ? atof(e) : 1.0; }
    return v;
#else
    return 1.0;
#endif
}

static double seconds_now(void) { return (double)nr_time_ns() / 1e9 / test_slow(); }

static void limiter_open(limiter *m, const nr_app *a)
{
    memset(m, 0, sizeof(*m));
    if (!a->opt.gpu_limit) return;
    m->load = nr_gpuload_open();
#ifdef NR_TEST_HOOKS
    if (getenv("NRENGINE_TEST_OWN_TIMERS")) { nr_gpuload_close(m->load); m->load = NULL; }
#endif
    m->measure = !m->load;
}

/* a renderer started, or its window has another size: g are the settings to
 * come back to */
static void limiter_start(limiter *m, const nr_app *a, const nr_gfx_settings *g, const nr_vbackend *vb)
{
    m->base = m->last;
    m->next = 0.0;
    nr_gpulimit_init(&m->g, a->opt.gpu_limit, g->internal_scale, g->antialias);
    if (!a->opt.gpu_limit) return;
    if (m->load || strcmp(vb->name, "opengl") == 0 || strcmp(vb->name, "vulkan") == 0) NR_INFO("video", "graphics card: at most %d%% of what it can do, measured by the %s", a->opt.gpu_limit, m->load ? "system" : "renderer");
    else NR_WARN("video", "graphics card: this system does not tell how much it is used, so the limit of %d%% cannot be kept with this renderer (OpenGL can)", a->opt.gpu_limit);
}

/* true: other settings are needed from now on */
static bool limiter_frame(limiter *m, const nr_vbackend *vb)
{
    double t = seconds_now();
    if (m->g.limit <= 0.0 || t < m->next) return false;
    m->next = t + 0.1;
    m->last = m->load ? nr_gpuload_worked(m->load) : m->base + vb->gpu_worked;
#ifdef NR_TEST_HOOKS
    {   /* test hook: a card so many times slower, to see the limit at work with little work */
        const char *e = getenv("NRENGINE_TEST_LOAD");
        if (e) return nr_gpulimit_reading(&m->g, t, m->last * atof(e));
    }
#endif
    return nr_gpulimit_reading(&m->g, t, m->last);
}

/* does this frame show anything that is not on the screen already? */
static bool limiter_changed(limiter *m, const nr_app *a)
{
    const nr_rdisplay *d = a->rec ? &a->rec->display : NULL, *s = &m->seen;
    double t = seconds_now();
    if (!d || d->rgb24) return true;
    if (d->disp_x != s->disp_x || d->disp_y != s->disp_y || d->width != s->width || d->height != s->height || d->enabled != s->enabled ||
        d->rgb24 != s->rgb24 || d->pillarbox != s->pillarbox) {
        m->seen = *d;
        m->flipped = t;
        return true;
    }
    /* a game that is not changing buffers draws into the one that is shown */
    return a->rec->n > 0 && t - m->flipped > 0.25;
}

/* ------------------------------------------------------------ settings as the window needs them */

/* With a temporal upscaler the internal resolution follows from the size of
 * the window. */
typedef struct {
    nr_gfx_settings g;         /* what the renderer was given */
    int w, h;                  /* the window they are for */
    int seen_w, seen_h;        /* the window now... */
    double since;              /* ...and since when */
} shown;

/* gives the renderer the settings for the window it has. Without an upscaler
 * it has them since it started */
static void shown_apply(shown *s, nr_app *a, nr_vbackend *vb, SDL_Window *win, nr_ui *ui)
{
    int limit = nr_gfx_get_memory_scale_limit();
    SDL_GetWindowSize(win, &s->w, &s->h);
    s->seen_w = s->w; s->seen_h = s->h;
    s->g = a->opt.gfx;
    ui->upscaler[0] = 0;
    if (s->g.upscaler == GFX_UPSCALER_OFF) return;
    nr_upscale_plan(&s->g, s->w, s->h, limit > 0 ? limit : 8);
    if ((strcmp(vb->name, "d3d12") == 0 || strcmp(vb->name, "vulkan") == 0) && vb->configure(vb, &s->g) && !vb->upscaler_failed) {
        const int in = s->g.internal_scale, out_w = (int)(320.0f * s->g.upscale_out + 0.5f), out_h = (int)(240.0f * s->g.upscale_out + 0.5f);
        NR_INFO("video", "%s (%s): %dx%d to %dx%d for a window of %dx%d", vb->upscaler, nr_upscale_mode_name(s->g.upscale_mode), 320 * in, 240 * in, out_w, out_h, s->w, s->h);
        snprintf(ui->upscaler, sizeof(ui->upscaler), "%s: %dx%d to %dx%d", vb->upscaler, 320 * in, 240 * in, out_w, out_h);
        return;
    }
    /* as if it had never been chosen */
    NR_WARN("video", "%s not used%s%s", nr_upscaler_label(a->opt.gfx.upscaler), vb->upscaler_failed ? ": " : "", vb->upscaler_failed ? vb->upscaler : "");
    nr_ui_message(ui, nr_sdl_ticks() + 5000u, "%s off%s%s", nr_upscaler_label(a->opt.gfx.upscaler), vb->upscaler_failed ? ": " : "", vb->upscaler_failed ? vb->upscaler : "");
    a->opt.gfx.upscaler = GFX_UPSCALER_OFF;
    nr_app_set_gfx(a, &a->opt.gfx);
    s->g = a->opt.gfx;
    vb->configure(vb, &s->g);
}

/* once per frame: true when they have to be applied again: another size of the
 * window, kept for a moment, or an upscaler that stopped working */
static bool shown_changed(shown *s, const nr_vbackend *vb, SDL_Window *win)
{
    int w, h;
    double t = seconds_now();
    if (s->g.upscaler == GFX_UPSCALER_OFF) return false;
    if (vb->upscaler_failed) return true;
    SDL_GetWindowSize(win, &w, &h);
    if (w != s->seen_w || h != s->seen_h) { s->seen_w = w; s->seen_h = h; s->since = t; }
    return w > 0 && h > 0 && (w != s->w || h != s->h) && t - s->since > 0.3;
}

/* The GPU device was lost (driver update or crash, GPU reset): start the
 * renderer again (or the next one that works). */
static bool recover_backend(nr_app *a, nr_vbackend *vb, SDL_Window **win, const nr_sysinfo *si, bool *hires_synced, limiter *lim, shown *sh, nr_ui *ui, nr_drawer **dw)
{
    nr_drawer_close(*dw);
    *dw = NULL;
    NR_ERR("video", "the %s device was lost; restarting the renderer", vb->name);
    vb->shutdown(vb);
    if (!open_backend(win, &a->opt, vb, si, lim->measure)) return false;
    a->gpu_backend = vb->gpu_hires;
    nr_app_set_gfx(a, &a->opt.gfx);
    shown_apply(sh, a, vb, *win, ui);
    limiter_start(lim, a, &sh->g, vb);
    *hires_synced = false;
    *dw = nr_drawer_open(a, vb);
    return true;
}

/* ------------------------------------------------------------ save states */

typedef struct {
    nr_state_slot *s;              /* NR_STATE_ALL of them */
    int order[NR_STATE_ALL], n;    /* those that can be opened, the newest first */
    int at;                        /* the one the dialog shows: place in order (OPEN) or slot (SAVE) */
    int last;                      /* slot of the last one saved by this run, 0 = none */
    bool saved;                    /* this run saved one */
    bool played;                   /* the game has run: there is something to save */
} states;

static void state_name(const states *st, int slot, char *out, size_t n)
{
    char num[16], name[64];
    if (slot == NR_STATE_AUTO || slot == NR_STATE_BEFORE) nr_strlcpy(name, T(S_STATE_AUTO), sizeof(name));
    else {
        snprintf(num, sizeof(num), "%d", slot);
        l10n_fill(name, sizeof(name), S_STATE_SLOT, num, NULL);
    }
    snprintf(out, n, "%s - %s", name, st->s[slot].used && st->s[slot].date[0] ? st->s[slot].date : T(S_STATE_EMPTY));
}

/* the state the open dialog is about */
static void state_show(states *st, nr_ui *ui)
{
    const int slot = ui->dialog == UI_DIALOG_OPEN ? st->order[st->at] : st->at;
    const nr_state_slot *s = &st->s[slot];
    state_name(st, slot, ui->state, sizeof(ui->state));
    ui->pic = s->date[0] ? s->pic : NULL;
    ui->pic_w = NR_STATE_PIC_W; ui->pic_h = NR_STATE_PIC_H;
    ui->pic_wide = s->wide;
    ui->more = ui->dialog == UI_DIALOG_SAVE || st->n > 1;
}

/* asks whether to open the last state; false: there is none */
static bool state_ask_open(states *st, nr_app *a, nr_ui *ui)
{
    if (!st->s) return false;
    nr_state_scan(a, st->s);
    st->n = nr_state_order(st->s, st->order);
    if (!st->n) return false;
    st->at = 0;
    nr_ui_open(ui, UI_DIALOG_OPEN);
    state_show(st, ui);
    return true;
}

/* asks whether to save: into the slot this run used last, else the first empty
 * one, else the one with the oldest state */
static void state_ask_save(states *st, nr_app *a, nr_ui *ui)
{
    int i, best = 1;
    nr_state_scan(a, st->s);
    for (i = 1; i <= NR_STATE_SLOTS; i++) {
        if (!st->s[i].used) { best = i; break; }
        if (st->s[i].time < st->s[best].time) best = i;
    }
    st->at = st->last ? st->last : best;
    nr_ui_open(ui, UI_DIALOG_SAVE);
    state_show(st, ui);
}

static void state_step(states *st, nr_ui *ui, int by)
{
    if (ui->dialog == UI_DIALOG_OPEN) st->at = (st->at + by + st->n) % st->n;
    else st->at = (st->at - 1 + by + NR_STATE_SLOTS) % NR_STATE_SLOTS + 1;
    state_show(st, ui);
}

/* into the slot the dialog showed */
static bool state_save(states *st, nr_app *a, nr_ui *ui)
{
    char num[16], name[64];
    if (!nr_state_save(a, st->at)) { nr_ui_message(ui, nr_sdl_ticks() + 3000u, "%s", T(S_STATE_FAILED)); return false; }
    st->saved = true;
    st->last = st->at;
    snprintf(num, sizeof(num), "%d", st->at);
    l10n_fill(name, sizeof(name), S_STATE_SLOT, num, NULL);
    nr_ui_message(ui, nr_sdl_ticks(), "%s: %s", T(S_STATE_SAVED), name);
    return true;
}

#ifdef NR_TEST_HOOKS
/* test hook: NRENGINE_TEST_UI="N:what,N:what,...": at turn N of the main loop
 * presses a key (esc, enter, up, down, left, right), clicks (click=X/Y, in
 * thousandths of the window), closes the window (close) or writes what it
 * shows (shot=FILE) */
static void test_ui(nr_vbackend *vb, SDL_Window *win)
{
    static const struct { const char *name; SDL_Keycode k; SDL_Scancode s; } keys[] = {
        { "esc", SDLK_ESCAPE, SDL_SCANCODE_ESCAPE }, { "enter", SDLK_RETURN, SDL_SCANCODE_RETURN }, { "up", SDLK_UP, SDL_SCANCODE_UP },
        { "down", SDLK_DOWN, SDL_SCANCODE_DOWN }, { "left", SDLK_LEFT, SDL_SCANCODE_LEFT }, { "right", SDLK_RIGHT, SDL_SCANCODE_RIGHT }
    };
    static int turn;
    static char shot[256];
    const char *e = getenv("NRENGINE_TEST_UI");
    if (!e) return;
    turn++;
    if (shot[0] && vb->cap_w > 0) { nr_write_png(shot, vb->cap_px, vb->cap_w, vb->cap_h); vb->cap_w = 0; shot[0] = 0; }
    while (*e) {
        char what[256];
        size_t n = strcspn(e, ","), i;
        int at = atoi(e), x, y;
        const char *c = strchr(e, ':');
        nr_strlcpy(what, c ? c + 1 : "", c && (size_t)(c - e) < n && n - (size_t)(c - e) < sizeof(what) ? n - (size_t)(c - e) : 1);
        e += n + (e[n] == ',');
        if (at != turn) continue;
        for (i = 0; i < SDL_arraysize(keys); i++)
            if (strcmp(what, keys[i].name) == 0) {
                SDL_Event k;
                memset(&k, 0, sizeof(k));
                k.type = SDL_EVENT_KEY_DOWN; NR_SDL_KEY(k) = keys[i].k; NR_SDL_SCAN(k) = keys[i].s;
                SDL_PushEvent(&k);
            }
        if (strncmp(what, "shot=", 5) == 0) { nr_strlcpy(shot, what + 5, sizeof(shot)); vb->capture_next = true; }
        if (strcmp(what, "close") == 0) { SDL_Event k; memset(&k, 0, sizeof(k)); k.type = SDL_EVENT_QUIT; SDL_PushEvent(&k); }
        if (sscanf(what, "click=%d/%d", &x, &y) == 2) {
            SDL_Event k;
            int w, h;
            SDL_GetWindowSize(win, &w, &h);
            memset(&k, 0, sizeof(k));
            k.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            k.button.button = SDL_BUTTON_LEFT;
            /* whole pixels; the members are integers in SDL2, floats in SDL3 */
            x = x * w / 1000; y = y * h / 1000;
#ifdef NR_SDL3
            k.button.x = (float)x; k.button.y = (float)y;
#else
            k.button.x = x; k.button.y = y;
#endif
            SDL_PushEvent(&k);
        }
    }
}
#endif

int main(int argc, char **argv)
{
    nr_app a;
    SDL_Window *win = NULL;
    nr_sdl_audio audio = 0;
    nr_vbackend vb;
    nr_sysinfo si;
    bool vb_ok = false, running = true, hires_synced = false, paused = false;
    ports pt;
    nr_config *cfg;
    nr_ui ui;
    states st;
    nr_audio_sync as;
    int aout_rate = 44100, aout_ch = 2;
    s16 *abuf = NULL, *rbuf = NULL;
    u64 perf_freq, next_tick, fps_t0, pace_origin, pace_frames, t_emu, t_draw;
    u64 flips0 = 0;
    u32 presents = 0;
    double frame_ticks;
    nr_dynres dr;
    limiter lim;
    shown sh;
    nr_drawer *drawer = NULL;
    nr_ambience amb;
    int rc = 0, shot = 0, cpus, cpus_all;
    char shot_dir[1100];

    nr_utf8_args(&argc, &argv);
    nr_paths_init();
    nr_crash_init("nrengine", nr_user_dir());
    memset(&a, 0, sizeof(a));
    memset(&pt, 0, sizeof(pt));
    memset(&st, 0, sizeof(st));
    nr_options_default(&a.opt);
    if (!nr_options_parse(&a.opt, argc, argv)) {
        /* nrengine has no console on Windows: say why it stops */
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "NR Engine",
                                 "Invalid or unsupported command line.\n\nStart the game with nrlauncher. "
                                 "The command-line options are listed by: nrengine_headless --help", NULL);
        return 2;
    }
    nr_log_set_level((nr_log_level)a.opt.log_level);
    if (a.opt.log_file[0]) nr_log_set_file(a.opt.log_file);

    if (a.opt.list_discs) {
        nr_disc_list dl;
        int i;
        nr_disc_scan(a.opt.gamedata_dir, &dl);
        for (i = 0; i < dl.ndirs; i++) printf("folder: %s\n", dl.dirs[i]);
        for (i = 0; i < dl.n; i++) printf("  %-40s %s (boot %s, volume %s)\n", dl.c[i].name, nr_cand_status_text(dl.c[i].status), dl.c[i].boot, dl.c[i].volume);
        if (!dl.n) printf("  no images found\n");
        return 0;
    }

    if (!nr_sdl_init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_JOYSTICK)) {
        NR_ERR("sdl", "SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    /* The engine only runs from the launcher, where the settings are chosen. */
    if (!nr_session_valid(a.opt.launcher_session)) {
        if (argc > 1) NR_WARN("sdl", "nrengine was not started by the launcher: its command line is ignored and the launcher opens "
                                     "(use nrengine_headless for command-line runs)");
        SDL_Quit();
        return start_launcher();
    }
    if (!nr_sdl_init(SDL_INIT_AUDIO)) NR_WARN("sdl", "audio is not available: %s", SDL_GetError());

    cfg = nr_config_load(a.opt.config_path);
    nr_port_config_load(&pt.cfg[0], cfg, 0);
    nr_port_config_load(&pt.cfg[1], cfg, 1);
    l10n_set(l10n_find(nr_config_get(cfg, "launcher.language", "")));
    nr_config_free(cfg);
    pt.port2 = a.opt.pad2;

    /* before any thread starts: all of them keep to it */
    cpus = cpus_all = nr_cpu_count();
    if (a.opt.cpu_limit) cpus = nr_cpu_share(a.opt.cpu_limit, false);
    if (!nr_app_start(&a)) {
        show_error("The game could not be started. The reason is written in nrengine.log; "
                   "open the launcher to choose another disc image or other settings.");
        nr_app_shutdown(&a);
        SDL_Quit();
        return 2;
    }

    {
        char hw[256];
        nr_gpu_caps gc;
        char why[512];
        nr_sysinfo_query(&si);
        nr_sysinfo_describe(&si, hw, sizeof(hw));
        NR_INFO("system", "%s", hw);
        if (a.opt.cpu_limit) NR_INFO("system", "processor: at most %d%%, %d of %d logical processors", a.opt.cpu_limit, cpus, cpus_all);
        nr_gpu_detect(si.gpu_vendor_id, si.gpu_name, &gc);
        if (gc.rtx_series) NR_INFO("system", "GPU class: NVIDIA RTX %d (%s)", gc.rtx_series, gc.rtx_arch);
        if (gc.rdna) NR_INFO("system", "GPU class: AMD RDNA %d", gc.rdna);
        /* keep the optional features within what the GPU, renderer and build support */
        if (nr_upscale_sanitize(&a.opt.gfx, &gc, a.opt.renderer, why, sizeof(why)))
            NR_WARN("video", "upscaler setting not used: %s", why);
        nr_video_fit_settings(&a.opt.gfx, a.opt.renderer);
    }
    limiter_open(&lim, &a);
    vb_ok = open_backend(&win, &a.opt, &vb, &si, lim.measure);
    if (!vb_ok) {
        show_error("No renderer could be started (see nrengine.log).");
        if (win) SDL_DestroyWindow(win);
        nr_app_shutdown(&a);
        SDL_Quit();
        return 1;
    }
    a.gpu_backend = vb.gpu_hires;
    nr_app_set_gfx(&a, &a.opt.gfx);
    nr_app_watch_tracks(&a);      /* a state says which track it is on */
    ports_open(&pt);

    nr_ui_init(&ui);
    memset(&sh, 0, sizeof(sh));
    shown_apply(&sh, &a, &vb, win, &ui);
    limiter_start(&lim, &a, &sh.g, &vb);
    ui.show_fps = a.opt.show_fps;
    nr_path_join(shot_dir, sizeof(shot_dir), nr_data_dir(), "screenshots");

    {
        if (a.aout) { aout_rate = nr_audio_out_rate(a.aout); aout_ch = nr_audio_out_channels(a.aout); }
        if (SDL_WasInit(SDL_INIT_AUDIO)) audio = nr_sdl_audio_open(aout_rate, aout_ch);
        if (!audio && a.aout) {
            /* the device refused the processed format: back to the console's output */
            NR_WARN("audio", "the device cannot play %d Hz with %d channels: the console's stereo output is used", aout_rate, aout_ch);
            nr_audio_out_destroy(a.aout, &a);
            a.aout = NULL;
            aout_rate = 44100;
            aout_ch = 2;
            audio = nr_sdl_audio_open(aout_rate, aout_ch);
        }
        if (!audio) NR_WARN("sdl", "no audio output: %s", SDL_GetError());
        else {
            const char *drv = SDL_GetCurrentAudioDriver();
            NR_INFO("audio", "output: %s (driver %s, %d Hz, %d channels)", nr_sdl_audio_device_name(audio), drv ? drv : "unknown", aout_rate, aout_ch);
            nr_sdl_audio_pause(audio, 0);
        }
    }
    nr_audio_sync_init(&as, 2205);    /* ~50 ms of queued audio */
    nr_ambience_init(&amb, aout_rate);
    nr_dynres_init(&dr, sh.g.internal_scale);
    abuf = (s16 *)SDL_malloc(44100 * 4);
    rbuf = (s16 *)SDL_malloc(44100 * 4 + 64);
    if (!abuf || !rbuf) {
        NR_ERR("sdl", "out of memory");
        SDL_free(abuf); SDL_free(rbuf);
        for (shot = 0; shot < 2; shot++) nr_pad_close(pt.pad[shot]);
        if (audio) nr_sdl_audio_close(audio);
        if (vb_ok) vb.shutdown(&vb);
        nr_ui_free(&ui);
        if (win) SDL_DestroyWindow(win);
        SDL_Quit();
        nr_app_shutdown(&a);
        return 1;
    }

    perf_freq = SDL_GetPerformanceFrequency();
    frame_ticks = (double)perf_freq / NTSC_FPS * test_slow();
    next_tick = SDL_GetPerformanceCounter();
    pace_origin = next_tick;
    pace_frames = 0;
    fps_t0 = next_tick;

    /* not for runs that a script or an option drives */
    st.s = (nr_state_slot *)calloc(NR_STATE_ALL, sizeof(*st.s));
    if (!a.opt.state_load_path[0] && !a.nscript && !a.opt.frames && state_ask_open(&st, &a, &ui)) {
        paused = true;
        if (audio) nr_sdl_audio_pause(audio, 1);
    }

    drawer = nr_drawer_open(&a, &vb);
    NR_INFO("video", "the picture is drawn %s", drawer ? "on a thread of its own, while the next one is emulated" : "in turn with the emulation");

    while (running && !a.p->halted) {
        SDL_Event ev;
        int i;
        u32 now = nr_sdl_ticks();
        bool show, apart;
#ifdef NR_TEST_HOOKS
        test_ui(&vb, win);
#endif
        while (SDL_PollEvent(&ev)) {
            nr_ui_key uk = UI_KEY_NONE;
            nr_ui_answer r = UI_ANSWER_NONE;
            const nr_ui_dialog asked = ui.dialog;
            switch (ev.type) {
            case SDL_EVENT_QUIT:
                /* the window was closed: nobody was asked, so the state is kept,
                 * unless this run has saved one or the game has not run yet */
                if (st.played && !st.saved && !a.opt.frames) (void)nr_state_save(&a, NR_STATE_AUTO);
                running = false;
                break;
            case SDL_EVENT_KEY_DOWN: {
                SDL_Keycode k = NR_SDL_KEY(ev);
                if (ev.key.repeat) break;
                if (k == SDLK_F10) {
                    ui.show_telemetry = !ui.show_telemetry;
                } else if (k == SDLK_F11) {
                    nr_drawer_wait(drawer);
                    nr_sdl_toggle_fullscreen(win);
                } else if (k == SDLK_F12) {
                    char path[1300];
                    bool free_name = false;
                    if (!nr_is_dir(shot_dir)) nr_mkdir(shot_dir);
                    /* first unused name; an existing screenshot is never replaced */
                    while (shot <= 99999) {
                        char name[64];
                        snprintf(name, sizeof(name), "screenshot_%03d.png", shot++);
                        nr_path_join(path, sizeof(path), shot_dir, name);
                        if (!nr_file_exists(path)) { free_name = true; break; }
                    }
                    if (!free_name) nr_ui_message(&ui, now, "screenshot not saved: the screenshots folder is full");
                    else if (nr_app_screenshot(&a, path)) nr_ui_message(&ui, now, "screenshot saved: %s", nr_path_basename(path));
                    else nr_ui_message(&ui, now, "screenshot not saved: cannot write %s", nr_path_basename(path));
                } else if (paused) {
                    uk = map_key(k);
                } else if (k == SDLK_ESCAPE) {
                    /* pause the simulation and ask */
                    nr_ui_open(&ui, UI_DIALOG_QUIT);
                    paused = true;
                    if (audio) { nr_sdl_audio_pause(audio, 1); nr_sdl_audio_clear(audio); }
                }
                break;
            }
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
                if (paused) uk = map_button(NR_SDL_PAD_BUTTON(ev));
                break;
            case SDL_EVENT_MOUSE_MOTION:
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
                if (paused) {
                    const bool click = ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
                    int w, h;
                    SDL_GetWindowSize(win, &w, &h);
                    if (w > 0 && h > 0 && (!click || ev.button.button == SDL_BUTTON_LEFT))
                        r = nr_ui_dialog_mouse(&ui, (click ? (float)ev.button.x : (float)ev.motion.x) / (float)w, (click ? (float)ev.button.y : (float)ev.motion.y) / (float)h, click);
                }
                break;
            case SDL_EVENT_JOYSTICK_ADDED:
            case SDL_EVENT_JOYSTICK_REMOVED:
                ports_open(&pt);
                break;
            default: break;
            }
            if (paused && uk != UI_KEY_NONE) r = nr_ui_dialog_key(&ui, uk);
            if (r == UI_ANSWER_NONE || !running) continue;
            if (r == UI_ANSWER_PREV || r == UI_ANSWER_NEXT) { state_step(&st, &ui, r == UI_ANSWER_PREV ? -1 : 1); continue; }
            if (asked == UI_DIALOG_QUIT && r == UI_ANSWER_YES) {
                if (st.s) state_ask_save(&st, &a, &ui);
                else running = false;
                continue;
            }
            if (r == UI_ANSWER_DISCARD) { running = false; continue; }
            if (r == UI_ANSWER_SAVE_CLOSE && state_save(&st, &a, &ui)) { running = false; continue; }
            if (r == UI_ANSWER_SAVE_STAY) (void)state_save(&st, &a, &ui);
            if (asked == UI_DIALOG_OPEN && r == UI_ANSWER_YES) {
                nr_drawer_close(drawer);
                drawer = NULL;
                if (nr_state_load(&a, st.order[st.at])) {
                    nr_app_set_gfx(&a, &a.opt.gfx);
                    hires_synced = false;      /* the renderer takes the console's picture */
                } else nr_ui_message(&ui, now + 3000u, "%s", T(S_STATE_NOT_OPENED));
                drawer = nr_drawer_open(&a, &vb);
            }
            /* the game goes on: pacing and audio start from now */
            paused = false;
            pace_origin = SDL_GetPerformanceCounter();
            pace_frames = 0;
            if (audio) nr_sdl_audio_pause(audio, 0);
        }
        if (!running) break;

        if (paused) {
            /* simulation stopped: keep showing the last frame under the dialog */
            nr_drawer_wait(drawer);
            motors(&a, &pt, true);
            present_frame(&a, &vb, win, &ui, now, false);
            if (vb.device_lost && !recover_backend(&a, &vb, &win, &si, &hires_synced, &lim, &sh, &ui, &drawer)) {
                vb_ok = false;
                show_error("The graphics device was lost and no renderer could be started again (see nrengine.log).");
                break;
            }
            SDL_Delay(16);
            continue;
        }

        if (!a.nscript) {
            u8 ks[SDL_SCANCODE_COUNT];
            nr_sdl_keyboard(ks, sizeof(ks));
            for (i = 0; i < 2; i++) {
                nr_pad_update(pt.pad[i]);
                a.pad_shock[i] = a.opt.pad_type[i] == NR_PAD_DUALSHOCK || (a.opt.pad_type[i] == NR_PAD_AUTO && nr_pad_has_sticks(pt.pad[i]));
                a.pad_pressed[i] = nr_port_read(&pt.cfg[i], pt.pad[i], ks, a.pad_shock[i]);
                nr_pad_sticks(pt.pad[i], a.pad_stick[i]);
            }
        }

        if (shown_changed(&sh, &vb, win)) {
            nr_drawer_close(drawer);
            shown_apply(&sh, &a, &vb, win, &ui);
            limiter_start(&lim, &a, &sh.g, &vb);
            nr_dynres_init(&dr, sh.g.internal_scale);
            hires_synced = false;
            drawer = nr_drawer_open(&a, &vb);
        }

        t_emu = SDL_GetPerformanceCounter();
        nr_app_frame(&a);
        st.played = true;
        motors(&a, &pt, false);
        t_draw = SDL_GetPerformanceCounter();
        t_emu = t_draw - t_emu;
        show = a.opt.fps_mode == 20 ? (a.frame % 3) == 0 : a.opt.fps_mode == 30 ? (a.frame % 2) == 0 : true;
        /* A thread draws and shows it while the next field runs. Here, in
         * turn: the first field of a renderer, which takes the whole picture of
         * the console, movies, and pictures somebody waits for. */
        apart = drawer && hires_synced && !a.rec->display.rgb24 && !vb.capture_next;
        if (apart) {
            nr_vpresent pr;
            if (show) frame_shown(&a, &vb, win, &ui, now, true, &pr);
            nr_drawer_field(drawer, show ? &pr : NULL);
            presents += show;
        } else if (drawer) {
            nr_drawer_wait(drawer);
            nr_app_scene(&a, a.rec, a.p->ram, a.p->gpu.vram);
        }
        if (apart) { /* the thread has it */ }
        else if (vb.gpu_hires && a.rec) {
            if (!hires_synced) { vb.sync(&vb, a.p->gpu.vram); hires_synced = true; }
            else vb.execute(&vb, a.rec);
        } else {
            hires_synced = false;
        }
        t_draw = SDL_GetPerformanceCounter() - t_draw;

        /* audio: resampled by a tiny ratio to follow the device clock */
        if (audio && a.aout) {
            /* processed output: its resampler follows the device clock itself */
            u32 queued = nr_sdl_audio_queued(audio) / (u32)(2 * aout_ch);
            u32 m = nr_audio_out_pull(a.aout, &a, queued, rbuf, (44100 * 4) / (u32)(2 * aout_ch));
            spu_pull_audio(a.p, abuf, 44100);   /* the console's own output is not played */
            mix_weather(&a, &amb, rbuf, m, aout_ch);
            if (m) nr_sdl_audio_queue(audio, rbuf, m * 2u * (u32)aout_ch);
        } else if (audio) {
            u32 n = spu_pull_audio(a.p, abuf, 44100);
            u32 queued = nr_sdl_audio_queued(audio) / 4;
            u32 m = nr_audio_sync_process(&as, abuf, n, queued, rbuf, 44100);
            mix_weather(&a, &amb, rbuf, m, 2);
            if (m) nr_sdl_audio_queue(audio, rbuf, m * 4);
        } else {
            spu_pull_audio(a.p, abuf, 44100);
        }

        /* video (optionally capped at 20/30 presentations per second) */
        {
            if (show && lim.g.limit > 0.0) show = nr_gpulimit_show(&lim.g, seconds_now(), limiter_changed(&lim, &a));
            if (show && !apart) {
                for (i = 0; i < a.opt.n_screenshot_at; i++) if ((u64)a.opt.screenshot_at[i] == a.frame) vb.capture_next = true;
                vb.cap_w = 0;
                {
                    u64 t0 = SDL_GetPerformanceCounter();
                    present_frame(&a, &vb, win, &ui, now, true);
                    t_draw += SDL_GetPerformanceCounter() - t0;
                }
                presents++;
            }
            if (show) {
                if (vb.device_lost && !recover_backend(&a, &vb, &win, &si, &hires_synced, &lim, &sh, &ui, &drawer)) {
                    vb_ok = false;
                    show_error("The graphics device was lost and no renderer could be started again (see nrengine.log).");
                    running = false;
                }
                if (vb.cap_w > 0) {
                    char path[1200], name[64];
                    snprintf(name, sizeof(name), "window_%06llu.png", (unsigned long long)a.frame);
                    nr_path_join(path, sizeof(path), a.opt.screenshot_dir, name);
                    if (nr_write_png(path, vb.cap_px, vb.cap_w, vb.cap_h)) NR_INFO("video", "window captured: %s (%dx%d)", path, vb.cap_w, vb.cap_h);
                    vb.cap_w = 0;
                }
            }
        }

        /* statistics once per second */
        {
            u64 t = SDL_GetPerformanceCounter();
            if (t - fps_t0 >= perf_freq) {
                double secs = (double)(t - fps_t0) / (double)perf_freq;
                ui.fps = (float)((double)(a.p->gpu.flips - flips0) / secs);
                ui.vps = (float)((double)presents / secs);
                flips0 = a.p->gpu.flips;
                presents = 0;
                fps_t0 = t;
                ui.gpu_limit = a.opt.gpu_limit;
                ui.gpu_use = (float)(lim.g.share * 100.0);
                if (lim.g.limit > 0.0) NR_DBG("video", "graphics card at %.1f%% (limit %d%%), %.0f pictures a second", lim.g.share * 100.0, a.opt.gpu_limit, (double)ui.vps);
            }
        }

        /* pacing at the NTSC field rate: the deadline is computed from the
         * origin (no accumulated rounding of the fractional frame length);
         * sleep, then spin only for the last millisecond */
        pace_frames++;
        next_tick = pace_origin + (u64)((double)pace_frames * frame_ticks);
        {
            u64 t = SDL_GetPerformanceCounter();
            if (vb.gpu_hires && a.rec) {
                /* both may ask for a smaller picture; the smaller one is drawn */
                int was = dr.now, at = lim.g.at, now_s = was;
                bool limited = limiter_frame(&lim, &vb);
                if (a.opt.gfx.scene.dynamic_resolution)
                    now_s = nr_dynres_frame(&dr, t > next_tick + perf_freq / 500, (double)t_emu * 1e3 / (double)perf_freq,
                                            (double)t_draw * 1e3 / (double)perf_freq, a.opt.gfx.vsync);
                if (now_s != was || limited) {
                    nr_gfx_settings g = sh.g;
                    int s = now_s;
                    if (lim.g.limit > 0.0) {
                        if (lim.g.step[lim.g.at].internal < s) s = lim.g.step[lim.g.at].internal;
                        g.antialias = lim.g.step[lim.g.at].aa;
                    }
                    if (g.upscaler != GFX_UPSCALER_OFF) nr_upscale_lower(&g, s);
                    else g.internal_scale = s;
                    if (vb.configure(&vb, &g)) {
                        hires_synced = false;      /* the picture is drawn again from the console's */
                        pace_origin = SDL_GetPerformanceCounter();   /* the delay so far is not the new resolution's */
                        pace_frames = 0;
                        next_tick = pace_origin;
                        if (limited) NR_INFO("video", "graphics card limit of %d%%: %dx, supersampling %dx (it was at %.0f%%)", a.opt.gpu_limit, g.internal_scale, g.antialias, lim.g.share * 100.0);
                        else NR_INFO("video", "dynamic resolution: %dx (emulation %.1f ms, drawing %.1f ms per frame)", now_s, dr.emu_avg, dr.draw_avg);
                    } else { dr.now = was; lim.g.at = at; }
                }
            } else limiter_frame(&lim, &vb);
            if (t < next_tick) {
                u64 ms = (next_tick - t) * 1000 / perf_freq;
                if (ms > 1) SDL_Delay((Uint32)(ms - 1));
                while (SDL_GetPerformanceCounter() < next_tick) { }
            } else if (t - next_tick > perf_freq / 4) {
                pace_origin = t; pace_frames = 0; /* too far behind: resync */
            }
        }
        /* The audio device is the reference clock: when the emulation got
         * ahead of it (e.g. while catching up after a stall), wait for the
         * queue to drain instead of discarding sound, by at most about one
         * frame per frame (it used to be up to 100 ms, a visible hitch). */
        if (audio) {
            int guard = 0;
            while (nr_sdl_audio_queued(audio) / 4 > as.target * 2 && guard++ < 16) SDL_Delay(1);
            if (guard > 0) { pace_origin = SDL_GetPerformanceCounter(); pace_frames = 0; }
        }
        if (a.opt.frames && (int)a.frame >= a.opt.frames) running = false;
    }
    if (a.p && a.p->halted) rc = 3;
    if (a.opt.gfx.scene.dynamic_resolution)
        NR_INFO("video", "dynamic resolution: %dx of %dx at the end (emulation %.1f ms, drawing %.1f ms per frame)", dr.now, dr.max, dr.emu_avg, dr.draw_avg);
    if (lim.g.limit > 0.0)
        NR_INFO("video", "graphics card limit of %d%%: %dx, supersampling %dx, one of %d new pictures shown at the end; last second at %.0f%%", a.opt.gpu_limit,
                lim.g.step[lim.g.at].internal, lim.g.step[lim.g.at].aa, lim.g.every, lim.g.share * 100.0);
    nr_gpuload_close(lim.load);
    if (audio && !a.aout) NR_INFO("audio", "audio sync: %llu emulated samples, %llu sent, %llu dropped, final ratio %.4f",
                       (unsigned long long)as.consumed, (unsigned long long)as.produced, (unsigned long long)as.dropped, as.ratio);
    SDL_free(abuf);
    SDL_free(rbuf);
    for (shot = 0; shot < 2; shot++) nr_pad_close(pt.pad[shot]);
    if (audio) nr_sdl_audio_close(audio);
    nr_drawer_close(drawer);
    if (vb_ok) vb.shutdown(&vb);
    nr_ui_free(&ui);
    free(st.s);
    if (win) SDL_DestroyWindow(win);
    SDL_Quit();
    nr_app_shutdown(&a);
    return rc;
}
