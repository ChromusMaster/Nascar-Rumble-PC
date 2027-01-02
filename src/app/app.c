#include "app.h"
#include "../common/paths.h"
#include "../common/crash.h"
#include "../render/swr.h"
#include "../render/postfx.h"
#include "../render/pgxp.h"
#include "scene_track.h"
#include "scene_geom.h"
#include "scene_light.h"
#include "../render/scenefx.h"
#include "../render/upscale.h"
#include "../render/film.h"
#include "../render/fsr1.h"
#include "../render/cas.h"
#include "../mods/mods.h"
#include "../mods/assets.h"
#include "../render/texrep.h"
#include "../mods/models.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void apply_gte_enhancements(nr_app *a, const nr_gfx_settings *s);

static u16 host_read_pad(void *user, int port)
{
    nr_app *a = (nr_app *)user;
    return (u16)~a->pad_pressed[port & 1];
}

static bool host_pad_connected(void *user, int port)
{
    nr_app *a = (nr_app *)user;
    return a->pad_connected[port & 1];
}

static bool host_pad_sticks(void *user, int port, u8 stick[4])
{
    nr_app *a = (nr_app *)user;
    if (!a->pad_shock[port & 1]) return false;
    memcpy(stick, a->pad_stick[port & 1], 4);
    return true;
}

static void host_pad_rumble(void *user, int port, u8 small, u8 large)
{
    nr_app *a = (nr_app *)user;
    a->pad_motor[port & 1][0] = small; a->pad_motor[port & 1][1] = large;
    a->pad_motor_set++;
}

void nr_options_default(nr_options *o)
{
    memset(o, 0, sizeof(*o));
    o->log_level = NR_LOG_INFO;
    o->scale = 3;
    o->natives = true;
    o->cpu_overclock = 0; /* 0 = automatic (depends on fps mode) */
    o->draw_thread = true;
    o->physics_step = -1; /* automatic: steady 30 Hz, or 60 Hz in the 60 fps mode */
    nr_strlcpy(o->renderer, "auto", sizeof(o->renderer));
    nr_gfx_defaults(&o->gfx);
    nr_strlcpy(o->memcard_path[0], "memcard1.mcd", sizeof(o->memcard_path[0]));
    nr_audio_opts_defaults(&o->audio);
}

static void usage(void)
{
    fprintf(stderr,
        "NASCAR Rumble Reimplementation Engine\n"
        "Usage: nrengine_headless [options] [disc image .cue/.bin/.iso/.chd]\n"
        "The windowed engine (nrengine) is started by the launcher (nrlauncher), which\n"
        "writes these settings to nrengine.ini. Without an image on the command line\n"
        "game.disc / game.disc_image from nrengine.ini are used, or the gamedata/ folder\n"
        "is searched automatically.\n\n"
        "Disc and configuration:\n"
        "  --config FILE         configuration file (default: nrengine.ini in the user folder)\n"
        "  --gamedata DIR        folder searched for the disc image (default: gamedata/)\n"
        "  --list-discs          list the images found and exit\n"
        "  --verify              check the CRC32 of every file on the disc\n"
        "  --allow-modified      run even if the disc differs from the reference\n"
        "  --memcard1 FILE       memory card in slot 1 (default: memcard1.mcd)\n"
        "  --memcard2 FILE       memory card in slot 2 (default: none)\n"
        "  --pad2                connect a controller to port 2 (2 players)\n"
        "  --pad1-type T         digital, dualshock (sticks and motors) or auto; --pad2-type the same\n"
        "  --language NAME       translation in mods/Language/NAME (default: original)\n"
        "  --mod LIST            other mods (folders under mods/, comma separated)\n"
        "  --dump-assets DIR     write the textures and sounds the game uses to DIR (to make a pack)\n"
        "\nVideo (enhancements of the displayed picture only):\n"
        "  --renderer R          auto | opengl | vulkan | d3d9 | d3d10 | d3d11 | d3d12 | software\n"
        "  --internal-res N      internal resolution 1..8 (1 = console)\n"
        "  --aa N                supersampling anti-aliasing: 1, 2, 4, 8, 16\n"
        "  --true-color          24-bit colour (no 15-bit quantisation)\n"
        "  --no-dither           turn off the console's dithering\n"
        "  --filter F            filter of the 3D's textures: nearest, bilinear, edges (smooth outlines)\n"
        "  --sprite-filter F     the same for the HUD, the menus and other 2D\n"
        "  --film-smoothing      films without the marks of their compression\n"
        "  --scaling M           integer | nearest | bilinear | sharp | lanczos | fsr1 (AMD FSR 1.0; bilinear when not available)\n"
        "  --fsr-sharpness S     FSR 1.0 sharpening, 0 (sharpest) .. 2\n"
        "  --postfx M            off | crt | scanlines | vignette | colorgrade | grain | sharpen | cinematic\n"
        "  --tonemap M           off | reinhard | aces | filmic\n"
        "  --pgxp                sub-pixel vertices + perspective-correct textures\n"
        "  --widescreen          16:9 picture (narrows the projection the game computes)\n"
        "  --msaa N              multisampling 1, 2, 4, 8 (GPU renderers)\n"
        "  --fxaa                FXAA on the picture (every renderer)\n"
        "  --anisotropy N        anisotropic filtering 1, 2, 4, 8, 16 with --filter 1/2 (GPU renderers)\n"
        "  --cas S               AMD CAS sharpening 0..1 (0 = off)\n"
        "  --scene KEY=VALUE     a [scene] setting (GPU renderers), e.g. preset=high, shadows=pcss, weather=rain\n"
        "  --upscaler U          off, dlss, fsr2, fsr3, fsr4 (Direct3D 12, Vulkan; needs the vendor's library next to the program)\n"
        "  --upscale-mode M      native, quality, balanced, performance, ultra_performance\n"
        "  --dlss-model M        default (NVIDIA's choice), k, l or m\n"
        "  --fps MODE            original (default) | 20 | 30 (limit what is shown) | 60 (unlocked)\n"
        "  --scale N             initial window scale (default 3)\n"
        "  --fullscreen          full screen\n"
        "\nEngine:\n"
        "  --overclock N         emulated CPU multiplier (1 = console)\n"
        "  --physics-step S      auto (default) | original | 30 | 60: steady game step in Hz\n"
        "  --physics-parts P     original (default) | fine: the cars move and are tested in parts of 1/60 s\n"
        "  --lost-truck N        the unused truck of the disc in place of truck 2, 6, 16, 24, 52 or 86 (default: off)\n"
        "  --lost-lines          the narrator's unused lines, for being hit again by the same car\n"
        "  --no-native           disable the native reimplementations (original code only)\n"
        "  --verify-natives      compare every native call with the original routine\n"
        "  --native-trials       also run the experimental native race routines (alpha; reports calls on exit)\n"
        "  --gpu-instant         disable the GPU drawing-time model\n"
        "  --threads N           software renderer threads (0 = automatic)\n"
        "  --cpu-limit N         use at most N percent of the processor: 25, 50, 75 (0 = no limit; game window)\n"
        "  --gpu-limit N         the same for the graphics card\n"
        "\nDiagnostics:\n"
        "  --headless            no window/audio\n"
        "  --frames N            stop after N frames\n"
        "  --telemetry N         (headless) log the player's speed and lap every N frames\n"
        "  --audio KEY=VALUE     an [audio] setting, e.g. spatial=headphones, raytracing=full, output_rate=48000\n"
        "  --screenshot-every N  save a PNG every N frames (into --screenshot-dir)\n"
        "  --screenshot-at A,B   save a PNG at the given frames\n"
        "  --screenshot-dir DIR  folder for PNGs (default: .)\n"
        "  --input-script FILE   scripted input (lines: frame buttons)\n"
        "  --log-level N         0=error 1=warning 2=info 3=debug 4=trace\n"
        "  --log-file FILE       also write the log to a file\n"
        "  --trace               trace every instruction (very slow)\n"
        "  --wav FILE            (headless) write the SPU audio output to a WAV file\n"
        "  --dump-hle            show the HLE kernel state on exit\n"
        "  --vram-at N           save the whole VRAM (1024x512) as PNG at frame N\n"
        "  --ram-at A,B          save the 2 MB main RAM (and scratch_NNNNNN.bin, 1 KB) at the given frames\n"
        "  --gte-log A,B         write every perspective transform of the given frames to gte_NNNNNN.txt\n"
        "  --voice-log A,B       write the state of the sounding SPU voices of frames A to B to voices.txt\n"
        "  --save-state-at N:FILE  write a machine snapshot at frame N (local analysis only)\n"
        "  --load-state FILE     start from a snapshot written by --save-state-at\n"
        "  --peek ADDRESS        with --dump-hle: print the 32-bit word at ADDRESS (hex) on exit\n"
        "  --watch-pc ADDRESS    log every execution of ADDRESS (hex)\n"
        "  --watch-write ADDRESS log every write to ADDRESS (hex)\n"
        "  --profile-race FILE   headless first option: exact 5600-frame TSV with trials or --no-native\n"
        "  --profile-stock FILE  same measurement with standard overrides only\n"
        "  --strict-manual FILE  headless first option: like --profile-race, halts on any unconverted code\n"
        "  --profile-pc A,B      sample the CPU program counter between frames A and B\n");
}

static bool parse_bool(const char *v)
{
    return nr_strcasecmp(v, "1") == 0 || nr_strcasecmp(v, "on") == 0 || nr_strcasecmp(v, "true") == 0 ||
           nr_strcasecmp(v, "yes") == 0 || nr_strcasecmp(v, "sim") == 0;
}

static int lookup(const char *v, const char *const *names, int n, int def)
{
    int i;
    for (i = 0; i < n; i++) if (nr_strcasecmp(v, names[i]) == 0) return i;
    if (v[0] >= '0' && v[0] <= '9') { i = atoi(v); if (i >= 0 && i < n) return i; }
    return def;
}

bool nr_gfx_parse(nr_gfx_settings *s, const char *key, const char *v)
{
    static const char *const scal[] = { "integer", "nearest", "bilinear", "sharp", "lanczos" };
    static const char *const tf[] = { "nearest", "bilinear", "edges" };
    static const char *const fx[] = { "off", "crt", "scanlines", "vignette", "colorgrade", "grain", "sharpen", "cinematic" };
    static const char *const tm[] = { "off", "reinhard", "aces", "filmic" };
    static const char *const ar[] = { "4:3", "stretch", "16:9" };
    if (strcmp(key, "internal_resolution") == 0) { s->internal_scale = atoi(v); if (s->internal_scale < 1) s->internal_scale = 1; if (s->internal_scale > 8) s->internal_scale = 8; }
    else if (strcmp(key, "antialiasing") == 0) {
        int n = atoi(v);
        s->antialias = (n == 2 || n == 4 || n == 8 || n == 16) ? n : 1;
    }
    else if (strcmp(key, "true_color") == 0) s->true_color = parse_bool(v);
    else if (strcmp(key, "dithering") == 0) s->dithering = parse_bool(v);
    else if (strcmp(key, "texture_filter") == 0) {
        /* 2 was "bilinear on everything" before sprite_filter */
        if (strcmp(v, "2") == 0) s->texture_filter = s->sprite_filter = GFX_FILTER_BILINEAR;
        else s->texture_filter = lookup(v, tf, GFX_FILTER_COUNT, GFX_FILTER_NEAREST);
    }
    else if (strcmp(key, "sprite_filter") == 0) s->sprite_filter = lookup(v, tf, GFX_FILTER_COUNT, GFX_FILTER_NEAREST);
    else if (strcmp(key, "film_smoothing") == 0) s->film_smoothing = parse_bool(v);
    else if (strcmp(key, "scaling") == 0) {
        /* "fsr1": AMD FSR 1.0, with bilinear as the filter while FSR cannot run */
        s->fsr1 = nr_strcasecmp(v, "fsr1") == 0;
        s->scaling = s->fsr1 ? GFX_SCALE_BILINEAR : (nr_gfx_scaling)lookup(v, scal, GFX_SCALE_COUNT, GFX_SCALE_BILINEAR);
    }
    else if (strcmp(key, "fsr1_sharpness") == 0) s->fsr1_sharpness = nr_fsr1_clamp_sharpness((float)atof(v));
    else if (strcmp(key, "aspect") == 0) s->aspect = (nr_gfx_aspect)lookup(v, ar, 3, GFX_AR_4_3);
    else if (strcmp(key, "post_fx") == 0) s->post_fx = (nr_gfx_fx)lookup(v, fx, GFX_FX_COUNT, GFX_FX_OFF);
    else if (strcmp(key, "post_fx_strength") == 0) s->post_fx_strength = (float)atof(v);
    else if (strcmp(key, "tonemap") == 0) s->tonemap = (nr_gfx_tonemap)lookup(v, tm, GFX_TM_COUNT, GFX_TM_OFF);
    else if (strcmp(key, "brightness") == 0) s->brightness = (float)atof(v);
    else if (strcmp(key, "contrast") == 0) s->contrast = (float)atof(v);
    else if (strcmp(key, "saturation") == 0) s->saturation = (float)atof(v);
    else if (strcmp(key, "gamma") == 0) s->gamma = (float)atof(v);
    else if (strcmp(key, "vsync") == 0) s->vsync = parse_bool(v);
    else if (strcmp(key, "pgxp") == 0) s->pgxp = parse_bool(v);
    else if (strcmp(key, "widescreen") == 0) s->widescreen = parse_bool(v);
    else if (strcmp(key, "msaa") == 0) { int n = atoi(v); s->msaa = (n == 2 || n == 4 || n == 8) ? n : 1; }
    else if (strcmp(key, "fxaa") == 0) s->fxaa = parse_bool(v);
    else if (strcmp(key, "anisotropy") == 0) { int n = atoi(v); s->anisotropy = (n == 2 || n == 4 || n == 8 || n == 16) ? n : 1; }
    else if (strcmp(key, "cas") == 0) s->cas = parse_bool(v);
    else if (strcmp(key, "cas_sharpness") == 0) s->cas_sharpness = nr_cas_clamp_sharpness((float)atof(v));
    else if (strcmp(key, "upscaler") == 0) {
        static const char *const up[] = { "off", "dlss", "fsr2", "fsr3", "fsr4" };
        s->upscaler = (nr_gfx_upscaler)lookup(v, up, GFX_UPSCALER_COUNT, GFX_UPSCALER_OFF);
    }
    else if (strcmp(key, "upscale_mode") == 0) {
        static const char *const um[] = { "native", "quality", "balanced", "performance", "ultra_performance" };
        s->upscale_mode = (nr_gfx_upscale_mode)lookup(v, um, GFX_UPSCALE_COUNT, GFX_UPSCALE_QUALITY);
    }
    else if (strcmp(key, "dlss_model") == 0) {
        static const char *const mm[] = { "default", "k", "l", "m" };
        s->dlss_model = (nr_gfx_dlss_model)lookup(v, mm, GFX_DLSS_MODEL_COUNT, GFX_DLSS_MODEL_DEFAULT);
    }
    else if (strcmp(key, "frame_gen") == 0) {
        static const char *const fg[] = { "off", "2x", "3x", "4x" };
        s->frame_gen = (nr_gfx_frame_gen)lookup(v, fg, GFX_FG_COUNT, GFX_FG_OFF);
    }
    else return false;
    if (s->post_fx_strength < 0) s->post_fx_strength = 0;
    if (s->post_fx_strength > 1) s->post_fx_strength = 1;
    if (s->gamma < 0.3f) s->gamma = 0.3f;
    if (s->gamma > 3.0f) s->gamma = 3.0f;
    return true;
}

/* pad1.type, pad2.type */
static int pad_type(const char *v, int now)
{
    if (!v || !*v) return now;
    if (nr_strcasecmp(v, "digital") == 0) return NR_PAD_DIGITAL;
    if (nr_strcasecmp(v, "dualshock") == 0) return NR_PAD_DUALSHOCK;
    if (nr_strcasecmp(v, "auto") != 0) NR_WARN("input", "controller type '%s' is not known: auto, digital or dualshock", v);
    return NR_PAD_AUTO;
}

static void apply_config(nr_options *o, const nr_config *c)
{
    const char *v;
    static const char *const gfx_keys[] = { "internal_resolution", "antialiasing", "true_color", "dithering", "texture_filter", "sprite_filter", "film_smoothing",
                                            "scaling", "aspect", "post_fx", "post_fx_strength", "tonemap", "brightness",
                                            "contrast", "saturation", "gamma", "vsync", "pgxp", "widescreen",
                                            "msaa", "fxaa", "anisotropy", "cas", "cas_sharpness", "upscaler", "upscale_mode", "dlss_model", "frame_gen", "fsr1_sharpness" };
    size_t k;
    if ((v = nr_config_get(c, "game.disc", NULL))) nr_strlcpy(o->cfg_disc, v, sizeof(o->cfg_disc));
    if ((v = nr_config_get(c, "game.disc_image", NULL))) nr_strlcpy(o->cfg_disc_image, v, sizeof(o->cfg_disc_image));
    if ((v = nr_config_get(c, "game.gamedata", NULL))) nr_strlcpy(o->gamedata_dir, v, sizeof(o->gamedata_dir));
    if ((v = nr_config_get(c, "game.language", NULL))) nr_strlcpy(o->language, v, sizeof(o->language));
    if ((v = nr_config_get(c, "mods.load", NULL))) nr_strlcpy(o->mods_extra, v, sizeof(o->mods_extra));
    if ((v = nr_config_get(c, "mods.dump_assets", NULL))) nr_strlcpy(o->dump_assets, v, sizeof(o->dump_assets));
    if ((v = nr_config_get(c, "video.renderer", NULL))) nr_strlcpy(o->renderer, v, sizeof(o->renderer));
    {
        static const char *const audio_keys[] = { "output_rate", "channels", "interpolation", "game_reverb", "spatial",
                                                   "raytracing", "engine", "upmix", "reverb", "thread" };
        for (k = 0; k < NR_ARRAY_COUNT(audio_keys); k++) {
            char key[64];
            snprintf(key, sizeof(key), "audio.%s", audio_keys[k]);
            if ((v = nr_config_get(c, key, NULL)) && !nr_audio_opt_parse(&o->audio, audio_keys[k], v))
                NR_WARN("config", "audio.%s: unknown value '%s' (kept the default)", audio_keys[k], v);
        }
    }
    for (k = 0; k < NR_ARRAY_COUNT(gfx_keys); k++) {
        char key[64];
        snprintf(key, sizeof(key), "video.%s", gfx_keys[k]);
        if ((v = nr_config_get(c, key, NULL))) nr_gfx_parse(&o->gfx, gfx_keys[k], v);
    }
    /* [scene]: a quality level first, then the settings one by one */
    if ((v = nr_config_get(c, "scene.preset", NULL)) && *v && !nr_scene_parse(&o->gfx.scene, "preset", v))
        NR_WARN("config", "scene.preset: unknown value '%s'", v);
    for (k = 0; nr_scene_keys[k]; k++) {
        char key[64];
        snprintf(key, sizeof(key), "scene.%s", nr_scene_keys[k]);
        if ((v = nr_config_get(c, key, NULL)) && *v && !nr_scene_parse(&o->gfx.scene, nr_scene_keys[k], v))
            NR_WARN("config", "%s: unknown value '%s' (kept the default)", key, v);
    }
    /* the widescreen 3D is drawn for 16:9: a 4:3 or stretched picture would
     * squeeze it (and show the edges of the wider view). The window and the
     * renderer are set up from these options, so it is decided here. */
    if (o->gfx.widescreen && o->gfx.aspect != GFX_AR_16_9) {
        NR_WARN("config", "video.widescreen = 1 needs video.aspect = 16:9: the picture is shown at 16:9");
        o->gfx.aspect = GFX_AR_16_9;
    }
    o->threads = nr_config_get_int(c, "engine.threads", o->threads);
    o->cpu_limit = nr_config_get_int(c, "engine.cpu_limit", o->cpu_limit);
    o->gpu_limit = nr_config_get_int(c, "engine.gpu_limit", o->gpu_limit);
    if ((v = nr_config_get(c, "memcard.slot1", NULL))) nr_strlcpy(o->memcard_path[0], v, sizeof(o->memcard_path[0]));
    if ((v = nr_config_get(c, "memcard.slot2", NULL))) nr_strlcpy(o->memcard_path[1], v, sizeof(o->memcard_path[1]));
    o->scale = nr_config_get_int(c, "video.scale", o->scale);
    o->fullscreen = nr_config_get_int(c, "video.fullscreen", o->fullscreen) != 0;
    o->log_level = nr_config_get_int(c, "debug.log_level", o->log_level);
    o->natives = nr_config_get_int(c, "engine.native_overrides", o->natives) != 0;
    o->native_trials = nr_config_get_int(c, "engine.native_trials", o->native_trials) != 0;
    o->gpu_instant = nr_config_get_int(c, "engine.gpu_timing_model", !o->gpu_instant) == 0;
    o->pad2 = nr_config_get_int(c, "input.port2", o->pad2) != 0;
    o->pad_type[0] = pad_type(nr_config_get(c, "pad1.type", ""), o->pad_type[0]);
    o->pad_type[1] = pad_type(nr_config_get(c, "pad2.type", ""), o->pad_type[1]);
    if ((v = nr_config_get(c, "video.fps", NULL))) o->fps_mode = nr_strcasecmp(v, "original") == 0 ? 0 : atoi(v);
    o->cpu_overclock = nr_config_get_int(c, "engine.cpu_overclock", o->cpu_overclock);
    if ((v = nr_config_get(c, "engine.physics_step", NULL))) o->physics_step = nr_physics_step_parse(v);
    if ((v = nr_config_get(c, "engine.physics_parts", NULL))) o->physics_parts = nr_physics_parts_parse(v);
    if ((v = nr_config_get(c, "game.lost_truck", NULL))) o->lost_truck = nr_lost_truck_parse(v);
    o->lost_lines = nr_config_get_int(c, "game.lost_lines", o->lost_lines) != 0;
    o->show_fps = nr_config_get_int(c, "video.show_fps", o->show_fps) != 0;
    o->draw_thread = nr_config_get_int(c, "video.draw_thread", o->draw_thread) != 0;
    if ((v = nr_config_get(c, "debug.log_file", NULL)) && *v) nr_strlcpy(o->log_file, v, sizeof(o->log_file));
    o->verify = nr_config_get_int(c, "game.verify", o->verify) != 0;
}

bool nr_options_parse(nr_options *o, int argc, char **argv)
{
    int i;
    const char *cfg_path = nr_default_config_path();
    nr_config *cfg;
    /* first pass: config path */
    for (i = 1; i < argc; i++) if (strcmp(argv[i], "--config") == 0 && i + 1 < argc) cfg_path = argv[i + 1];
    nr_strlcpy(o->config_path, cfg_path, sizeof(o->config_path));
    cfg = nr_config_load(cfg_path);
    apply_config(o, cfg);
    nr_config_free(cfg);
    for (i = 1; i < argc; i++) {
        const char *s = argv[i];
#define NEXT() (i + 1 < argc ? argv[++i] : (usage(), (char *)NULL))
        if (strcmp(s, "--config") == 0) { i++; }
        else if (strcmp(s, "--headless") == 0) o->headless = true;
        else if (strcmp(s, "--frames") == 0) { char *v = NEXT(); if (!v) return false; o->frames = atoi(v); }
        else if (strcmp(s, "--telemetry") == 0) { char *v = NEXT(); if (!v) return false; o->telemetry_every = atoi(v); }
        else if (strcmp(s, "--audio") == 0) {
            char *v = NEXT(), key[64], *eq;
            if (!v || !(eq = strchr(v, '=')) || (size_t)(eq - v) >= sizeof(key)) return false;
            memcpy(key, v, (size_t)(eq - v));
            key[eq - v] = 0;
            if (!nr_audio_opt_parse(&o->audio, key, eq + 1)) { fprintf(stderr, "--audio %s: unknown setting or value\n", v); return false; }
        }
        else if (strcmp(s, "--scene") == 0) {
            char *v = NEXT(), key[64], *eq;
            if (!v || !(eq = strchr(v, '=')) || (size_t)(eq - v) >= sizeof(key)) return false;
            memcpy(key, v, (size_t)(eq - v));
            key[eq - v] = 0;
            if (!nr_scene_parse(&o->gfx.scene, key, eq + 1)) { fprintf(stderr, "--scene %s: unknown setting or value\n", v); return false; }
        }
        else if (strcmp(s, "--screenshot-every") == 0) { char *v = NEXT(); if (!v) return false; o->screenshot_every = atoi(v); }
        else if (strcmp(s, "--screenshot-at") == 0) {
            char *v = NEXT(), *t;
            if (!v) return false;
            for (t = v; *t && o->n_screenshot_at < 64;) {
                o->screenshot_at[o->n_screenshot_at++] = atoi(t);
                t = strchr(t, ',');
                if (!t) break;
                t++;
            }
        }
        else if (strcmp(s, "--save-state-at") == 0) {
            char *v = NEXT(), *c;
            if (!v) return false;
            o->state_save_at = atoi(v);
            c = strchr(v, ':');
            nr_strlcpy(o->state_save_path, c ? c + 1 : "state.nrs", sizeof(o->state_save_path));
        }
        else if (strcmp(s, "--load-state") == 0) { char *v = NEXT(); if (!v) return false; nr_strlcpy(o->state_load_path, v, sizeof(o->state_load_path)); }
        else if (strcmp(s, "--ram-at") == 0) {
            char *v = NEXT(), *t;
            if (!v) return false;
            for (t = v; *t && o->n_ram_at < 64;) { o->ram_at[o->n_ram_at++] = atoi(t); t = strchr(t, ','); if (!t) break; t++; }
        }
        else if (strcmp(s, "--vram-at") == 0) { char *v = NEXT(); if (!v) return false; if (o->n_vram_at < 16) o->vram_at[o->n_vram_at++] = atoi(v); }
        else if (strcmp(s, "--voice-log") == 0) {
            char *v = NEXT();
            if (!v || sscanf(v, "%d,%d", &o->voice_log_from, &o->voice_log_to) != 2) return false;
        }
        else if (strcmp(s, "--gte-log") == 0) {
            char *v = NEXT(), *t;
            if (!v) return false;
            for (t = v; *t && o->n_gte_log < 16;) { o->gte_log_at[o->n_gte_log++] = atoi(t); t = strchr(t, ','); if (!t) break; t++; }
        }
        else if (strcmp(s, "--screenshot-dir") == 0) { char *v = NEXT(); if (!v) return false; nr_strlcpy(o->screenshot_dir, v, sizeof(o->screenshot_dir)); }
        else if (strcmp(s, "--input-script") == 0) { char *v = NEXT(); if (!v) return false; nr_strlcpy(o->input_script, v, sizeof(o->input_script)); }
        else if (strcmp(s, "--memcard1") == 0) { char *v = NEXT(); if (!v) return false; nr_strlcpy(o->memcard_path[0], v, sizeof(o->memcard_path[0])); }
        else if (strcmp(s, "--memcard2") == 0) { char *v = NEXT(); if (!v) return false; nr_strlcpy(o->memcard_path[1], v, sizeof(o->memcard_path[1])); }
        else if (strcmp(s, "--verify") == 0) o->verify = true;
        else if (strcmp(s, "--allow-modified") == 0) o->allow_modified = true;
        else if (strcmp(s, "--no-native") == 0) o->natives = false;
        else if (strcmp(s, "--verify-natives") == 0) o->verify_natives = true;
        else if (strcmp(s, "--native-trials") == 0) o->native_trials = true;
        else if (strcmp(s, "--gpu-instant") == 0) o->gpu_instant = true;
        else if (strcmp(s, "--log-level") == 0) { char *v = NEXT(); if (!v) return false; o->log_level = atoi(v); }
        else if (strcmp(s, "--log-file") == 0) { char *v = NEXT(); if (!v) return false; nr_strlcpy(o->log_file, v, sizeof(o->log_file)); }
        else if (strcmp(s, "--trace") == 0) o->trace = true;
        else if (strcmp(s, "--wav") == 0) { char *v = NEXT(); if (!v) return false; nr_strlcpy(o->wav_path, v, sizeof(o->wav_path)); }
        else if (strcmp(s, "--dump-hle") == 0) o->dump_hle_at_exit = true;
        else if (strcmp(s, "--peek") == 0) { char *v = NEXT(); if (!v) return false; if (o->npeek < 32) o->peek[o->npeek++] = (u32)strtoul(v, NULL, 16); }
        else if (strcmp(s, "--watch-write") == 0) { char *v = NEXT(); if (!v) return false; o->watch_write = (u32)strtoul(v, NULL, 16); }
        else if (strcmp(s, "--profile-pc") == 0) { char *v = NEXT(), *c; if (!v) return false; o->prof_from = atoi(v); c = strchr(v, ','); o->prof_to = c ? atoi(c + 1) : o->prof_from + 600; }
        else if (strcmp(s, "--watch-pc") == 0) { char *v = NEXT(); if (!v) return false; o->watch_pc = (u32)strtoul(v, NULL, 16); }
        else if (strcmp(s, "--scale") == 0) { char *v = NEXT(); if (!v) return false; o->scale = atoi(v); }
        else if (strcmp(s, "--fullscreen") == 0) o->fullscreen = true;
        else if (strcmp(s, "--pad2") == 0) o->pad2 = true;
        else if (strcmp(s, "--pad1-type") == 0) { char *v = NEXT(); if (!v) return false; o->pad_type[0] = pad_type(v, o->pad_type[0]); }
        else if (strcmp(s, "--pad2-type") == 0) { char *v = NEXT(); if (!v) return false; o->pad_type[1] = pad_type(v, o->pad_type[1]); }
        else if (strcmp(s, "--gamedata") == 0) { char *v = NEXT(); if (!v) return false; nr_strlcpy(o->gamedata_dir, v, sizeof(o->gamedata_dir)); }
        else if (strcmp(s, "--list-discs") == 0) o->list_discs = true;
        else if (strcmp(s, "--language") == 0) { char *v = NEXT(); if (!v) return false; nr_strlcpy(o->language, v, sizeof(o->language)); }
        else if (strcmp(s, "--mod") == 0) { char *v = NEXT(); if (!v) return false; nr_strlcpy(o->mods_extra, v, sizeof(o->mods_extra)); }
        else if (strcmp(s, "--dump-assets") == 0) { char *v = NEXT(); if (!v) return false; nr_strlcpy(o->dump_assets, v, sizeof(o->dump_assets)); }
        else if (strcmp(s, "--renderer") == 0) { char *v = NEXT(); if (!v) return false; nr_strlcpy(o->renderer, v, sizeof(o->renderer)); }
        else if (strcmp(s, "--internal-res") == 0) { char *v = NEXT(); if (!v) return false; nr_gfx_parse(&o->gfx, "internal_resolution", v); }
        else if (strcmp(s, "--aa") == 0) { char *v = NEXT(); if (!v) return false; nr_gfx_parse(&o->gfx, "antialiasing", v); }
        else if (strcmp(s, "--true-color") == 0) o->gfx.true_color = true;
        else if (strcmp(s, "--no-dither") == 0) o->gfx.dithering = false;
        else if (strcmp(s, "--filter") == 0) { char *v = NEXT(); if (!v) return false; nr_gfx_parse(&o->gfx, "texture_filter", v); }
        else if (strcmp(s, "--film-smoothing") == 0) o->gfx.film_smoothing = true;
        else if (strcmp(s, "--sprite-filter") == 0) { char *v = NEXT(); if (!v) return false; nr_gfx_parse(&o->gfx, "sprite_filter", v); }
        else if (strcmp(s, "--scaling") == 0) { char *v = NEXT(); if (!v) return false; nr_gfx_parse(&o->gfx, "scaling", v); }
        else if (strcmp(s, "--postfx") == 0) { char *v = NEXT(); if (!v) return false; nr_gfx_parse(&o->gfx, "post_fx", v); }
        else if (strcmp(s, "--tonemap") == 0) { char *v = NEXT(); if (!v) return false; nr_gfx_parse(&o->gfx, "tonemap", v); }
        else if (strcmp(s, "--pgxp") == 0) o->gfx.pgxp = true;
        else if (strcmp(s, "--widescreen") == 0) { o->gfx.widescreen = true; o->gfx.aspect = GFX_AR_16_9; }
        else if (strcmp(s, "--fsr-sharpness") == 0) { char *v = NEXT(); if (!v) return false; nr_gfx_parse(&o->gfx, "fsr1_sharpness", v); }
        else if (strcmp(s, "--msaa") == 0) { char *v = NEXT(); if (!v) return false; nr_gfx_parse(&o->gfx, "msaa", v); }
        else if (strcmp(s, "--fxaa") == 0) o->gfx.fxaa = true;
        else if (strcmp(s, "--anisotropy") == 0) { char *v = NEXT(); if (!v) return false; nr_gfx_parse(&o->gfx, "anisotropy", v); }
        else if (strcmp(s, "--cas") == 0) {
            char *v = NEXT();
            if (!v) return false;
            nr_gfx_parse(&o->gfx, "cas_sharpness", v);
            o->gfx.cas = o->gfx.cas_sharpness > 0.0f;
        }
        else if (strcmp(s, "--upscaler") == 0) { char *v = NEXT(); if (!v) return false; nr_gfx_parse(&o->gfx, "upscaler", v); }
        else if (strcmp(s, "--upscale-mode") == 0) { char *v = NEXT(); if (!v) return false; nr_gfx_parse(&o->gfx, "upscale_mode", v); }
        else if (strcmp(s, "--dlss-model") == 0) { char *v = NEXT(); if (!v) return false; nr_gfx_parse(&o->gfx, "dlss_model", v); }
        else if (strcmp(s, "--frame-gen") == 0) { char *v = NEXT(); if (!v) return false; nr_gfx_parse(&o->gfx, "frame_gen", v); }
        else if (strcmp(s, "--cpu-limit") == 0) { char *v = NEXT(); if (!v) return false; o->cpu_limit = atoi(v); }
        else if (strcmp(s, "--gpu-limit") == 0) { char *v = NEXT(); if (!v) return false; o->gpu_limit = atoi(v); }
        else if (strcmp(s, "--threads") == 0) { char *v = NEXT(); if (!v) return false; o->threads = atoi(v); }
        else if (strcmp(s, "--fps") == 0) { char *v = NEXT(); if (!v) return false; o->fps_mode = nr_strcasecmp(v, "original") == 0 ? 0 : atoi(v); }
        else if (strcmp(s, "--physics-step") == 0) { char *v = NEXT(); if (!v) return false; o->physics_step = nr_physics_step_parse(v); }
        else if (strcmp(s, "--physics-parts") == 0) { char *v = NEXT(); if (!v) return false; o->physics_parts = nr_physics_parts_parse(v); }
        else if (strcmp(s, "--lost-truck") == 0) { char *v = NEXT(); if (!v) return false; o->lost_truck = nr_lost_truck_parse(v); }
        else if (strcmp(s, "--lost-lines") == 0) o->lost_lines = true;
        else if (strcmp(s, "--overclock") == 0) { char *v = NEXT(); if (!v) return false; o->cpu_overclock = atoi(v); }
        else if (strcmp(s, "--launcher-session") == 0) { char *v = NEXT(); if (!v) return false; nr_strlcpy(o->launcher_session, v, sizeof(o->launcher_session)); }
        else if (strcmp(s, "--help") == 0 || strcmp(s, "-h") == 0) { usage(); return false; }
        else if (s[0] == '-') { fprintf(stderr, "Unknown option: %s\n\n", s); usage(); return false; }
        else nr_strlcpy(o->disc_path, s, sizeof(o->disc_path));
#undef NEXT
    }
    /* numbers from the command line and the configuration are kept in range */
    if (o->log_level < NR_LOG_ERROR) o->log_level = NR_LOG_ERROR;
    if (o->log_level > NR_LOG_TRACE) o->log_level = NR_LOG_TRACE;
    if (o->scale < 1) o->scale = 1;
    if (o->scale > 8) o->scale = 8;
    if (o->screenshot_every < 0) o->screenshot_every = 0;
    if (o->frames < 0) o->frames = 0;
    if (o->threads < 0) o->threads = 0;
    if (o->threads > 64) o->threads = 64;
    o->cpu_limit = nr_use_limit(o->cpu_limit);
    o->gpu_limit = nr_use_limit(o->gpu_limit);
    if (o->cpu_overclock < 0) o->cpu_overclock = 0;
    if (o->cpu_overclock > 8) o->cpu_overclock = 8;
    return true;
}

static bool load_script(nr_app *a, const char *path)
{
    u8 *txt;
    long n = nr_read_file_limited(path, &txt, 64u * 1024u * 1024u);
    char *line, *next;
    int cap = 0, i;
    bool sorted = true;
    if (n < 0) { NR_ERR("app", "cannot read the input script %s", path); return false; }
    for (line = (char *)txt; line && *line; line = next) {
        int frame;
        char btns[256] = { 0 };
        next = strpbrk(line, "\r\n");
        if (next) { *next++ = 0; while (*next == '\r' || *next == '\n') next++; }
        if (line[0] == '#' || !line[0]) continue;
        if (sscanf(line, "%d %255[^\n]", &frame, btns) >= 1) {
            static const struct { const char *n; u16 b; } map[] = {
                { "select", PAD_SELECT }, { "start", PAD_START }, { "up", PAD_UP }, { "right", PAD_RIGHT },
                { "down", PAD_DOWN }, { "left", PAD_LEFT }, { "l2", PAD_L2 }, { "r2", PAD_R2 }, { "l1", PAD_L1 },
                { "r1", PAD_R1 }, { "triangle", PAD_TRIANGLE }, { "circle", PAD_CIRCLE }, { "cross", PAD_CROSS },
                { "square", PAD_SQUARE } };
            /* "port 1 buttons | port 2 buttons" (the port 2 part is optional) */
            u16 b[2] = { 0, 0 };
            size_t k;
            char *bar = strchr(btns, '|');
            if (bar) {
                *bar = 0;
                for (k = 0; k < NR_ARRAY_COUNT(map); k++) if (strstr(bar + 1, map[k].n)) b[1] |= map[k].b;
            }
            for (k = 0; k < NR_ARRAY_COUNT(map); k++) if (strstr(btns, map[k].n)) b[0] |= map[k].b;
            if (a->nscript == cap) {
                int nc = cap ? cap * 2 : 256;
                nr_input_event *ns = nc > 0 && nc < (1 << 24) ? (nr_input_event *)realloc(a->script, sizeof(nr_input_event) * (size_t)nc) : NULL;
                if (!ns) { NR_ERR("app", "input script %s: too many events or out of memory", path); free(txt); return false; }
                a->script = ns;
                cap = nc;
            }
            if (a->nscript && frame < a->script[a->nscript - 1].frame) sorted = false;
            a->script[a->nscript].frame = frame;
            a->script[a->nscript].buttons[0] = b[0];
            a->script[a->nscript].buttons[1] = b[1];
            for (k = 0; k < 2; k++) {
                /* "stick=X,Y": where the left stick is, 0 to 255, 128 in the middle */
                const char *t = strstr(k ? (bar ? bar + 1 : "") : btns, "stick=");
                int x = 128, y = 128;
                if (t) (void)sscanf(t + 6, "%d,%d", &x, &y);
                a->script[a->nscript].stick[k][0] = (u8)(x < 0 ? 0 : x > 255 ? 255 : x);
                a->script[a->nscript].stick[k][1] = (u8)(y < 0 ? 0 : y > 255 ? 255 : y);
            }
            a->nscript++;
        }
    }
    free(txt);
    if (!sorted) {
        /* events are consumed in frame order: sort them, keeping the file
         * order of events on the same frame (stable insertion sort) */
        NR_WARN("app", "input script %s is not in frame order; sorting it", path);
        for (i = 1; i < a->nscript; i++) {
            nr_input_event e = a->script[i];
            int j = i - 1;
            while (j >= 0 && a->script[j].frame > e.frame) { a->script[j + 1] = a->script[j]; j--; }
            a->script[j + 1] = e;
        }
    }
    NR_INFO("app", "input script: %d events", a->nscript);
    return true;
}

bool nr_app_start(nr_app *a)
{
    char err[512];
    nr_game_status st;
#ifdef NR_NATIVE_TEST_BUILD
    /* Test build: console CPU speed and pace with every native routine,
     * whatever the configuration file or the command line say. */
    a->opt.natives = true;
    a->opt.native_trials = true;
    a->opt.verify_natives = false;
    a->opt.cpu_overclock = 1;
    a->opt.fps_mode = 0;
    a->opt.gpu_instant = false;
#endif
    nr_log_set_level((nr_log_level)a->opt.log_level);
    if (a->opt.log_file[0]) nr_log_set_file(a->opt.log_file);
#ifdef NR_NATIVE_TEST_BUILD
    NR_WARN("app", "native test build: CPU x1, original fps and GPU timing are fixed; native race routines are on");
#endif

    {
        nr_disc_list *dl = (nr_disc_list *)calloc(1, sizeof(nr_disc_list));
        char how[256];
        int i;
        if (!dl) return false;
        nr_disc_scan(a->opt.gamedata_dir, dl);
        if (!nr_disc_resolve(a->opt.disc_path, a->opt.cfg_disc, a->opt.cfg_disc_image, dl, a->disc_resolved,
                             sizeof(a->disc_resolved), how, sizeof(how))) {
            NR_ERR("app", "No NASCAR Rumble (USA) disc image found.");
            NR_ERR("app", "Choose it in the launcher, set game.disc in nrengine.ini,");
            NR_ERR("app", "or put your own image (.cue/.bin/.iso/.chd) in one of these folders:");
            for (i = 0; i < dl->ndirs; i++) NR_ERR("app", "  %s", dl->dirs[i]);
            for (i = 0; i < dl->n; i++)
                NR_ERR("app", "  (found but not usable: %s - %s, boot %s)", dl->c[i].name, nr_cand_status_text(dl->c[i].status),
                       dl->c[i].boot[0] ? dl->c[i].boot : "-");
            free(dl);
            return false;
        }
        NR_INFO("app", "Disc chosen by %s: %s", how, a->disc_resolved);
        free(dl);
    }
    a->disc = nr_disc_open(a->disc_resolved, err, sizeof(err));
    if (!a->disc) { NR_ERR("app", "%s", err); return false; }
    NR_INFO("app", "Image: %s (%u sectors, %s)", nr_disc_image_path(a->disc), nr_disc_sector_count(a->disc),
            nr_disc_is_raw(a->disc) ? "2352 bytes/sector" : "2048 bytes/sector");
    st = nr_game_identify(a->disc, a->opt.verify, &a->report);
    if (st == NR_GAME_OK) NR_INFO("app", "%s", a->report.message);
    else NR_WARN("app", "%s", a->report.message);
    if (st == NR_GAME_UNREADABLE || st == NR_GAME_NOT_NASCAR) {
        NR_ERR("app", "Unsupported disc. This engine needs a copy of NASCAR Rumble (USA) - SLUS-01068.");
        return false;
    }
    if (st == NR_GAME_MODIFIED && !a->opt.allow_modified) {
        NR_ERR("app", "The disc differs from the reference version. Use --allow-modified to run it anyway.");
        return false;
    }

    /* mods: replacement files are served by the virtual CD layer; asset
     * packs (textures, sounds, audio streams) and the asset dump */
    nr_assets_reset();
    if (a->opt.dump_assets[0]) nr_assets_set_dump(a->opt.dump_assets);
    a->mods = nr_mods_open(a->opt.language, a->opt.mods_extra, a->disc);

    a->p = psx_create();
    if (!a->p) { NR_ERR("app", "out of memory"); return false; }
    a->p->host.user = a;
    a->p->host.read_pad = host_read_pad;
    a->p->host.pad_connected = host_pad_connected;
    a->p->host.pad_sticks = host_pad_sticks;
    a->p->host.pad_rumble = host_pad_rumble;
    if (nr_assets_sounds_active()) a->p->host.sound_lookup = nr_assets_sound;
    a->pad_connected[0] = true;
    a->pad_connected[1] = a->opt.pad2;
    memset(a->pad_stick, 0x80, sizeof(a->pad_stick));
    a->pad_shock[0] = a->opt.pad_type[0] == NR_PAD_DUALSHOCK;
    a->pad_shock[1] = a->opt.pad_type[1] == NR_PAD_DUALSHOCK;
    a->p->trace = a->opt.trace;
    a->p->watch_pc = a->opt.watch_pc;
    a->p->watch_write = a->opt.watch_write;
    if (a->opt.fps_mode != 0 && a->opt.fps_mode != 20 && a->opt.fps_mode != 30 && a->opt.fps_mode != 60) {
        NR_WARN("app", "video.fps=%d is invalid; using original", a->opt.fps_mode);
        a->opt.fps_mode = 0;
    }
    nr_app_set_fps_mode(a, a->opt.fps_mode);
    psx_attach_disc(a->p, a->disc);
    {
        int k;
        for (k = 0; k < 2; k++) {
            char mc[1100];
            if (!a->opt.memcard_path[k][0]) continue;
            nr_data_path(mc, sizeof(mc), a->opt.memcard_path[k]);   /* relative names live in the data folder */
            hle_set_memcard(a->p, k, mc);
        }
    }
    psx_reset(a->p);
    if (!hle_boot_disc(a->p, err, sizeof(err))) { NR_ERR("app", "%s", err); return false; }
    if (a->opt.natives) {
        if (a->report.exe_sha1_match) {
            nr_native_register_all(a->p);
            if (a->opt.native_trials) {
                NR_WARN("app", "experimental native race routines are on (alpha): problems are expected");
                nr_register_geometry_trials(a->p);
            }
        }
        else NR_WARN("app", "executable differs from the reference: native reimplementations disabled");
        a->p->ovr_verify = a->opt.verify_natives;
    }
    if (a->opt.physics_step) {
        int hz = a->opt.physics_step < 0 ? (a->opt.fps_mode == 60 ? 60 : 30) : a->opt.physics_step;
        if (hz == 60 && a->opt.fps_mode != 60) {
            NR_WARN("app", "the 60 Hz physics step needs the 60 fps mode (video.fps = 60); using 30 Hz");
            hz = 30;
        }
        if (a->report.exe_sha1_match) nr_pace_register(a->p, 300 / hz);
        else NR_WARN("app", "executable differs from the reference: steady physics step disabled");
    }
    if (a->opt.physics_parts) {
        if (a->report.exe_sha1_match) nr_parts_register(a->p, a->opt.physics_parts);
        else NR_WARN("app", "executable differs from the reference: the cars' step stays in one piece");
    }
    if (a->opt.input_script[0] && !load_script(a, a->opt.input_script)) return false;
    a->fb = (u32 *)calloc(1024 * 512, 4);
    if (!a->fb) { NR_ERR("app", "out of memory"); return false; }
    a->frame = 0;
    if (a->mods) {
        if (a->opt.verify_natives) NR_WARN("mods", "--verify-natives is on: translated texts are disabled for this run");
        else nr_mods_attach(a->mods, a->p);
    }
    if (a->report.exe_sha1_match) nr_extras_register(a->p, a->opt.lost_truck, a->opt.lost_lines);
    else if (a->opt.lost_truck || a->opt.lost_lines) NR_WARN("app", "executable differs from the reference: the lost truck and lines stay off");
    if (nr_user_models_active() && !nr_scene_wants_geometry(&a->opt.gfx.scene) && !a->opt.headless) {
        a->opt.gfx.scene.depth_buffer = true;
        NR_INFO("mods", "models of a mod: scene.depth_buffer turned on (they need a GPU renderer)");
    }
    if (a->opt.headless) {
        if (nr_gfx_needs_hires(&a->opt.gfx) || nr_texrep_active()) nr_app_set_gfx(a, &a->opt.gfx);
        else apply_gte_enhancements(a, &a->opt.gfx);
    }
    if (a->opt.state_save_at > 0) nr_app_watch_tracks(a);    /* a snapshot says which track it is on */
    if (a->opt.state_load_path[0] && !nr_app_load_state(a, a->opt.state_load_path)) {
        NR_ERR("app", "cannot load the snapshot %s", a->opt.state_load_path);
        return false;
    }
    if (a->opt.wav_path[0]) {
        static const u8 hdr[44] = { 0 };
        a->wav = nr_fopen(a->opt.wav_path, "wb");
        if (!a->wav) { NR_ERR("app", "cannot create %s", a->opt.wav_path); return false; }
        fwrite(hdr, 1, 44, (FILE *)a->wav);
    }
    a->aout = nr_audio_out_create(a);
    return true;
}

int nr_use_limit(int percent)
{
    if (percent == 25 || percent == 50 || percent == 75) return percent;
    if (percent != 0 && percent != 100) NR_WARN("app", "a limit of %d%% is not offered (use 25, 50, 75 or 0): no limit", percent);
    return 0;
}

int nr_physics_step_parse(const char *v)
{
    int n;
    if (!v || !*v || nr_strcasecmp(v, "auto") == 0) return -1;
    if (nr_strcasecmp(v, "original") == 0) return 0;
    n = atoi(v);
    if (n == 30 || n == 60) return n;
    NR_WARN("app", "engine.physics_step=%s is invalid (use auto, original, 30 or 60); using auto", v);
    return -1;
}

int nr_physics_parts_parse(const char *v)
{
    int n;
    if (!v || !*v || nr_strcasecmp(v, "original") == 0) return 0;
    if (nr_strcasecmp(v, "fine") == 0) return NR_PARTS_FINE;
    n = atoi(v);
    if (n >= 2 && n <= 15) return n;
    NR_WARN("app", "engine.physics_parts=%s is invalid (use original, fine or 2 to 15 ticks); using original", v);
    return 0;
}

void nr_app_set_fps_mode(nr_app *a, int mode)
{
    if (mode != 0 && mode != 20 && mode != 30 && mode != 60) mode = 0;
#ifdef NR_NATIVE_TEST_BUILD
    mode = 0;   /* the test build keeps the console pace */
#endif
    a->opt.fps_mode = mode;
    a->p->gpu.timing = !a->opt.gpu_instant && mode != 60;
    /* short parts of the cars' step cost up to a tenth of the console's time;
     * with a steady step a faster processor changes nothing else */
    a->p->cpu_overclock = a->opt.cpu_overclock > 0 ? (u32)a->opt.cpu_overclock
                        : mode == 60 ? (a->opt.physics_step != 0 ? 4u : 3u) : a->opt.physics_parts && a->opt.physics_step ? 2u : 1u;
    if (a->p->cpu_overclock > 8) a->p->cpu_overclock = 8;
    if (mode == 60 || a->p->cpu_overclock > 1 || !a->p->gpu.timing)
        NR_INFO("app", "performance mode: GPU %s, CPU x%u (enhancement; changes the pace compared with the console)",
                a->p->gpu.timing ? "with drawing time" : "instant", a->p->cpu_overclock);
}

bool nr_gfx_needs_hires(const nr_gfx_settings *s)
{
    return s->internal_scale > 1 || s->antialias > 1 || s->true_color || !s->dithering || s->texture_filter > 0 || s->sprite_filter > 0 || s->pgxp ||
           s->widescreen || nr_scene_active(&s->scene) || nr_gfx_hud_apart(s);
}

void nr_app_watch_tracks(nr_app *a)
{
    if (a->tracks) return;
    a->tracks = nr_trackfiles_open(a->disc);
    nr_trackfiles_set(a->tracks, a->track_hint - 1);
}

static void apply_gte_enhancements(nr_app *a, const nr_gfx_settings *s)
{
    /* the projection cache also tells 3D from 2D for widescreen, and gives
     * the scene effects (GPU renderers) their depth */
    bool scene = a->gpu_backend && (nr_scene_needs_3d(&s->scene) || s->upscaler != GFX_UPSCALER_OFF) && a->report.exe_sha1_match;
    bool pgxp = s->pgxp || scene;
    bool split = a->gpu_backend && nr_gfx_hud_apart(s);      /* it tells where the HUD begins too */
    bool cache = pgxp || s->widescreen || split;
    if (cache && !a->pgxp) {
        a->pgxp = (struct nr_pgxp_s *)calloc(1, sizeof(nr_pgxp));
        if (!a->pgxp) NR_ERR("render", "PGXP and widescreen presentation disabled: out of memory");
    }
    if (a->pgxp) {
        if (pgxp && !a->pgxp->render) NR_INFO("render", "PGXP (sub-pixel vertices, perspective-correct textures) enabled%s", s->pgxp ? "" : " for the scene effects");
        a->pgxp->render = pgxp;
        a->pgxp->widescreen = s->widescreen;
        a->pgxp->split = split;
    }
    if (scene && a->pgxp) {
        if (!a->scene) a->scene = nr_scene_track_new(a->p);
        if (!a->pgxp->vp) a->pgxp->vp = (float (*)[3])calloc(NR_PGXP_SIZE, sizeof(float[3]));
        if (!a->pgxp->tags) a->pgxp->tags = (u16 *)calloc(NR_PGXP_SIZE, sizeof(u16));
        if (!a->scene || !a->pgxp->vp || !a->pgxp->tags) NR_ERR("render", "scene effects disabled: out of memory");
        else nr_scene_track_attach(a->scene, a->pgxp);
        if (!a->geom) a->geom = nr_scene_geom_new(a->p);
        if (!a->geom) NR_WARN("render", "scene geometry disabled: out of memory");
        if (s->scene.baked_light && !a->tracks) nr_app_watch_tracks(a);
        if (s->scene.baked_light && !a->light) {
            a->light = nr_scene_light_new();
            if (!a->light) NR_WARN("render", "baked light disabled: no thread or memory for it");
            else nr_fx_set_probe(nr_scene_light_at, a->light);
        }
        if (a->light && a->geom) {
            nr_scene_geom_light(a->geom, nr_scene_light_at, a->light);
        }
    } else if (a->pgxp) nr_scene_track_attach(NULL, a->pgxp);
    a->p->gte.pgxp = cache ? a->pgxp : NULL;
    a->p->gpu.pgxp = cache ? a->pgxp : NULL;
    if (a->pgxp && s->widescreen && !a->pgxp->ws_on) {
        /* the GPU recorder narrows the projection while 3D is shown */
        a->pgxp->ws_pillarbox = true;
        NR_INFO("render", "widescreen enabled (enhancement: narrows the projection computed by the game while 3D is shown)");
    }
    if (a->pgxp) a->pgxp->ws_on = s->widescreen;
    if (!s->widescreen) { a->p->gte.ws_num = 0; a->p->gte.ws_den = 1; }
    /* The game's view tests follow the wider view (src/native/widescreen.c). */
    if (s->widescreen && a->report.exe_sha1_match) nr_widescreen_register(a->p);
}

void nr_app_enable_recording(nr_app *a, bool on)
{
    if (on && !a->rec) {
        a->rec = nr_rlist_new();
        a->p->gpu.rec = a->rec;
    } else if (!on && a->rec) {
        a->p->gpu.rec = NULL;
        nr_rlist_free(a->rec);
        a->rec = NULL;
    }
}

void nr_app_set_gfx(nr_app *a, const nr_gfx_settings *s)
{
    /* texture packs and the texture dump work on the recorded primitives */
    bool want = nr_gfx_needs_hires(s) || nr_texrep_active(), sync = false;
    a->opt.gfx = *s;
    if (s->widescreen) a->opt.gfx.aspect = GFX_AR_16_9; /* the 3D is drawn for 16:9 */
    apply_gte_enhancements(a, s);
    if (a->gpu_backend) {
        nr_app_enable_recording(a, want);
        if (a->rec) a->rec->scene = a->pgxp && a->pgxp->scene;
        a->swr_active = false;
        return;
    }
    if (!want) {
        if (a->swr_active) NR_INFO("render", "console picture (no resolution/AA enhancements)");
        a->swr_active = false;
        return;
    }
    if (!a->swr) {
        a->swr = nr_swr_new(a->opt.threads);
        if (!a->swr) return;
    }
    if (!nr_swr_configure(a->swr, s, &sync)) return;
    nr_app_enable_recording(a, true);
    if (sync || !a->swr_active) {
        nr_swr_sync(a->swr, a->p->gpu.vram);
        nr_rlist_clear(a->rec);
    }
    if (!a->swr_active) {
        int sx, sy;
        nr_swr_scale(a->swr, &sx, &sy);
        NR_INFO("render", "software renderer: internal resolution %dx, AA %dx (%dx%d samples per console pixel), "
                "colour %s, filter %s, 2D %s", s->internal_scale, s->antialias, sx, sy, s->true_color ? "24-bit" : "15-bit",
                nr_gfx_filter_name(s->texture_filter), nr_gfx_filter_name(s->sprite_filter));
    }
    a->swr_active = true;
}

const u32 *nr_app_picture(nr_app *a, int *w, int *h, int *native_h)
{
    if (a->swr_active && a->rec) {
        const u32 *o = nr_swr_output(a->swr, a->rec, w, h);
        if (native_h) *native_h = a->rec->display.height;
        if (o && !(a->opt.gfx.film_smoothing && a->rec->display.rgb24)) return o;
    }
    gpu_get_display(a->p, a->fb, w, h);
    if (native_h) *native_h = *h;
    if (a->opt.gfx.film_smoothing && (a->p->gpu.disp_mode & 0x10)) (void)nr_film_smooth(a->fb, *w, *h);
    return a->fb;
}

bool nr_app_screenshot(nr_app *a, const char *path)
{
    int w, h, nh;
    const u32 *img = nr_app_picture(a, &w, &h, &nh);
    if (nr_postfx_needed(&a->opt.gfx) && a->swr_active) {
        size_t need = (size_t)w * h;
        if (need > a->post_cap) {
            u32 *n = (u32 *)realloc(a->post, need * 4);
            if (!n) return false;
            a->post = n; a->post_cap = need;
        }
        nr_postfx_render(&a->opt.gfx, img, w, h, nh, a->post, w, h, (u32)a->frame, NULL);
        img = a->post;
    }
    return nr_write_png(path, img, w, h);
}

/* Prints the most sampled code addresses (diagnostic, --profile-pc). */
static void profile_report(nr_app *a)
{
    u32 *h = a->p->pcprof->pc.samples, i, k, total = 0;
    enum { TOP = 40 };
    u32 best[TOP], bi[TOP];
    memset(best, 0, sizeof(best)); memset(bi, 0, sizeof(bi));
    for (i = 0; i < PSX_RAM_SIZE / 4; i++) total += h[i];
    for (i = 0; i < PSX_RAM_SIZE / 4; i++) {
        u32 v = h[i];
        if (v <= best[TOP - 1]) continue;
        for (k = TOP - 1; k > 0 && best[k - 1] < v; k--) { best[k] = best[k - 1]; bi[k] = bi[k - 1]; }
        best[k] = v; bi[k] = i;
    }
    NR_INFO("prof", "PC samples, frames %d-%d: %u", a->opt.prof_from, a->opt.prof_to, total);
    for (k = 0; k < TOP && best[k]; k++)
        NR_INFO("prof", "  %08X  %6u  %5.1f%%", 0x80000000u | (bi[k] << 2), best[k], 100.0 * best[k] / (total ? total : 1));
}

/* --gte-log: one line per perspective transform (analysis only) */
static FILE *g_gte_log;
static const psx *g_gte_psx;
static void gte_log_line(const psx_gte *g, const s16 m[3][3], const s16 v[3], const s32 tr[3])
{
    u32 sxy = g->data.screen[2];
    fprintf(g_gte_log, "R %d %d %d %d %d %d %d %d %d T %d %d %d H %u V %d %d %d S %d %d %u P %08X\n",
            m[0][0], m[0][1], m[0][2], m[1][0], m[1][1], m[1][2], m[2][0], m[2][1], m[2][2],
            tr[0], tr[1], tr[2], (unsigned)(g->control.focal & 0xFFFF), v[0], v[1], v[2],
            (s16)(sxy & 0xFFFF), (s16)(sxy >> 16), (unsigned)(g->data.depth[3] & 0xFFFF), g_gte_psx->cpu.cur_pc);
}

void nr_app_scene(nr_app *a, nr_rlist *l, const u8 *ram, const u16 *vram)
{
    if (!a->scene || !l->nview) return;
    if (a->geom) { nr_scene_geom_memory(a->geom, ram, vram); nr_scene_geom_backdrop(a->geom, l); }
    nr_scene_track_materials(a->scene, l, vram);
    if (a->geom) nr_scene_geom_frame(a->geom, l, &a->opt.gfx);
    if (a->light) nr_scene_light_kick(a->light);
}

void nr_app_scene_memory(nr_app *a) { if (a->geom) nr_scene_geom_memory(a->geom, a->p->ram, a->p->gpu.vram); }

void nr_app_frame(nr_app *a)
{
    int i;
    while (a->script_pos < a->nscript && a->script[a->script_pos].frame <= (int)a->frame) {
        a->pad_pressed[0] = a->script[a->script_pos].buttons[0];
        a->pad_pressed[1] = a->script[a->script_pos].buttons[1];
        memcpy(&a->pad_stick[0][2], a->script[a->script_pos].stick[0], 2);
        memcpy(&a->pad_stick[1][2], a->script[a->script_pos].stick[1], 2);
        a->script_pos++;
    }
    if (a->rec) nr_rlist_clear(a->rec);
    if (a->mods) nr_mods_frame(a->mods, a->p);
    if (a->opt.prof_to > 0) {
        if ((int)a->frame == a->opt.prof_from && !a->p->pcprof) a->p->pcprof = calloc(1, sizeof(psx_profile));
        if ((int)a->frame == a->opt.prof_to && a->p->pcprof) { profile_report(a); free(a->p->pcprof); a->p->pcprof = NULL; }
    }
    for (i = 0; i < a->opt.n_gte_log; i++) {
        if ((u64)a->opt.gte_log_at[i] == a->frame + 1) {
            char path[1200], name[64];
            snprintf(name, sizeof(name), "gte_%06llu.txt", (unsigned long long)a->frame + 1);
            nr_path_join(path, sizeof(path), a->opt.screenshot_dir, name);
            g_gte_log = fopen(path, "w");
            g_gte_psx = a->p;
            if (g_gte_log) gte_probe = gte_log_line;
            else NR_ERR("app", "cannot write %s", path);
        }
    }
    psx_run_frame(a->p);
    a->frame++;
    nr_trackfiles_look(a->tracks, a->p);
    if (a->scene && a->rec && a->rec->nview) {
        int seen = nr_trackfiles_seen(a->tracks);
        if (!a->scene_apart) nr_app_scene(a, a->rec, a->p->ram, a->p->gpu.vram);
        if (a->light && seen >= 0 && seen + 1 != a->light_of) {
            /* the race of another track began */
            nr_trackmesh m;
            a->light_of = seen + 1;
            if (nr_trackfiles_mesh(a->tracks, seen, "render", &m)) nr_scene_light_track(a->light, &m);
        }
    }
    if (g_gte_log) { gte_probe = NULL; fclose(g_gte_log); g_gte_log = NULL; }
    if (a->swr_active && a->rec) nr_swr_execute(a->swr, a->rec);
    nr_audio_out_frame(a->aout, a);
    if (a->aout && a->opt.headless) {
        /* processed output (offline: no device clock to follow) */
        static s16 pbuf[4096 * 8];
        u32 n, ch = (u32)nr_audio_out_channels(a->aout);
        s16 drop[2048 * 2];
        while (spu_pull_audio(a->p, drop, 2048) > 0) { }
        while ((n = nr_audio_out_pull(a->aout, a, 0, pbuf, 4096)) > 0)
            if (a->wav) { fwrite(pbuf, 2 * ch, n, (FILE *)a->wav); a->wav_frames += n; }
    } else if (a->wav) {
        s16 buf[2048 * 2];
        u32 n;
        while ((n = spu_pull_audio(a->p, buf, 2048)) > 0) {
            fwrite(buf, 4, n, (FILE *)a->wav);
            a->wav_frames += n;
        }
    } else if (a->opt.headless) {
        s16 buf[2048 * 2];
        while (spu_pull_audio(a->p, buf, 2048) > 0) { }
    }
    if (a->opt.screenshot_every && (a->frame % (u64)a->opt.screenshot_every) == 0) {
        char path[1200];
        snprintf(path, sizeof(path), "%s%sframe_%06llu.png", a->opt.screenshot_dir, a->opt.screenshot_dir[0] ? "/" : "", (unsigned long long)a->frame);
        nr_app_screenshot(a, path);
    }
    for (i = 0; i < a->opt.n_vram_at; i++) {
        if ((u64)a->opt.vram_at[i] == a->frame) {
            char path[1200];
            u32 *v = (u32 *)malloc(1024 * 512 * 4);
            char name[64];
            if (!v) { NR_ERR("app", "VRAM dump skipped: out of memory"); continue; }
            snprintf(name, sizeof(name), "vram_%06llu.png", (unsigned long long)a->frame);
            nr_path_join(path, sizeof(path), a->opt.screenshot_dir, name);
            gpu_get_vram_rgba(a->p, v);
            if (!nr_write_png(path, v, 1024, 512)) NR_ERR("app", "cannot write %s", path);
            free(v);
        }
    }
    if (a->opt.state_save_at > 0 && (u64)a->opt.state_save_at == a->frame) {
        if (nr_app_save_state(a, a->opt.state_save_path)) NR_INFO("app", "snapshot written: %s (frame %llu)", a->opt.state_save_path, (unsigned long long)a->frame);
    }
    if (a->opt.voice_log_to > 0 && (int)a->frame >= a->opt.voice_log_from && (int)a->frame <= a->opt.voice_log_to) {
        static FILE *vf;
        int v;
        if (!vf) {
            char path[1200];
            nr_path_join(path, sizeof(path), a->opt.screenshot_dir, "voices.txt");
            vf = fopen(path, "w");
        }
        if (vf) {
            fprintf(vf, "F %llu", (unsigned long long)a->frame);
            for (v = 0; v < 24; v++) {
                const psx_spu_voice *sv = &a->p->spu.v[v];
                if (!sv->adsr_phase) continue;
                fprintf(vf, " | %d p%u l%d r%d s%05X e%d", v, sv->pitch, sv->vol_l, sv->vol_r, (unsigned)sv->start_addr * 8, (int)sv->adsr_vol);
            }
            fputc('\n', vf);
            if ((int)a->frame == a->opt.voice_log_to) { fclose(vf); vf = NULL; }
        }
    }
    for (i = 0; i < a->opt.n_ram_at; i++) {
        if ((u64)a->opt.ram_at[i] == a->frame) {
            char path[1200];
            char name[64];
            snprintf(name, sizeof(name), "ram_%06llu.bin", (unsigned long long)a->frame);
            nr_path_join(path, sizeof(path), a->opt.screenshot_dir, name);
            if (!nr_write_file(path, a->p->ram, PSX_RAM_SIZE)) NR_ERR("app", "cannot write %s", path);
            snprintf(name, sizeof(name), "scratch_%06llu.bin", (unsigned long long)a->frame);
            nr_path_join(path, sizeof(path), a->opt.screenshot_dir, name);
            if (!nr_write_file(path, a->p->scratch, PSX_SCRATCH_SIZE)) NR_ERR("app", "cannot write %s", path);
        }
    }
    for (i = 0; i < a->opt.n_screenshot_at; i++) {
        if ((u64)a->opt.screenshot_at[i] == a->frame) {
            char path[1200], name[64];
            snprintf(name, sizeof(name), "frame_%06llu.png", (unsigned long long)a->frame);
            nr_path_join(path, sizeof(path), a->opt.screenshot_dir, name);
            nr_app_screenshot(a, path);
        }
    }
}

void nr_app_shutdown(nr_app *a)
{
    u32 wav_ch = a->aout ? (u32)nr_audio_out_channels(a->aout) : 2, wav_rate = a->aout ? (u32)nr_audio_out_rate(a->aout) : 44100;
    if (a->aout && a->wav) {
        /* the audio thread runs behind the emulation: the rest of its output */
        static s16 pbuf[4096 * 8];
        u32 n;
        nr_audio_out_sync(a->aout);
        while ((n = nr_audio_out_pull(a->aout, a, 0, pbuf, 4096)) > 0) { fwrite(pbuf, 2 * wav_ch, n, (FILE *)a->wav); a->wav_frames += n; }
    }
    nr_audio_out_destroy(a->aout, a);
    a->aout = NULL;
    if (a->p) {
        NR_INFO("app", "frames=%llu instructions=%llu cycles=%llu CD sectors read=%u GPU primitives=%llu display flips=%llu", (unsigned long long)a->frame,
                (unsigned long long)a->p->instr_count, (unsigned long long)a->p->cycles, a->p->cd.sectors_read,
                (unsigned long long)a->p->gpu.prims, (unsigned long long)a->p->gpu.flips);
        if (a->p->halted) NR_ERR("app", "execution stopped: %s", a->p->halt_reason);
        nr_unimplemented_report();
        if (a->opt.dump_hle_at_exit) {
            u32 pc = a->p->cpu.pc, k;
            int pi;
            for (pi = 0; pi < a->opt.npeek; pi++)
                NR_INFO("app", "peek %08X = %08X", a->opt.peek[pi], psx_ram_r32(a->p, a->opt.peek[pi]));
            NR_INFO("app", "CPU: pc=%08X ra=%08X sp=%08X SR=%08X CAUSE=%08X I_STAT=%03X I_MASK=%03X", pc, a->p->cpu.r[31], a->p->cpu.r[29],
                    a->p->cpu.cop0[C0_SR], a->p->cpu.cop0[C0_CAUSE], a->p->i_stat, a->p->i_mask);
            for (k = pc - 16; k < pc + 16; k += 4) {
                char d[96];
                cpu_disasm(k, bus_read32(a->p, k), d, sizeof(d));
                NR_INFO("app", "  %s%08X: %s", k == pc ? ">" : " ", k, d);
            }
        }
        if (a->opt.dump_hle_at_exit) hle_dump_state(a->p);
        if (a->opt.dump_hle_at_exit || a->opt.verify_natives || a->opt.native_trials) psx_override_report(a->p);
        hle_flush_memcards(a->p);
        a->p->gpu.rec = NULL;
        psx_destroy(a->p);
    }
    if (a->wav) {
        u8 h[44];
        u32 ch = wav_ch, rate = wav_rate;
        u32 data = a->wav_frames * 2 * ch;
        memcpy(h, "RIFF", 4); nr_wr32(h + 4, 36 + data); memcpy(h + 8, "WAVEfmt ", 8);
        nr_wr32(h + 16, 16); nr_wr16(h + 20, 1); nr_wr16(h + 22, (u16)ch); nr_wr32(h + 24, rate);
        nr_wr32(h + 28, rate * 2 * ch); nr_wr16(h + 32, (u16)(2 * ch)); nr_wr16(h + 34, 16);
        memcpy(h + 36, "data", 4); nr_wr32(h + 40, data);
        fseek((FILE *)a->wav, 0, SEEK_SET);
        fwrite(h, 1, 44, (FILE *)a->wav);
        fclose((FILE *)a->wav);
    }
    nr_fx_set_probe(NULL, NULL);
    nr_scene_light_free(a->light);
    nr_scene_geom_free(a->geom);
    nr_trackfiles_close(a->tracks);
    if (a->disc) nr_disc_close(a->disc);
    nr_swr_free(a->swr);
    nr_rlist_free(a->rec);
    nr_mods_close(a->mods);
    nr_assets_reset();
    if (a->pgxp && a->pgxp->widescreen)
        NR_INFO("render", "widescreen: %llu 3D frames, %llu 2D frames shown at 4:3, %llu HUD primitives and %llu billboards narrowed",
                (unsigned long long)a->pgxp->ws_frames_3d, (unsigned long long)a->pgxp->ws_frames_2d,
                (unsigned long long)a->pgxp->ws_hud, (unsigned long long)a->pgxp->ws_billboards / 2u);
    if (a->pgxp && a->pgxp->render) {
        NR_INFO("render", "PGXP: %llu vertex hits, %llu misses (%llu expired), %llu same-pixel depths kept, %llu dropped",
                (unsigned long long)a->pgxp->hits, (unsigned long long)a->pgxp->misses,
                (unsigned long long)a->pgxp->expired, (unsigned long long)a->pgxp->conflicts,
                (unsigned long long)a->pgxp->dropped);
        NR_INFO("render", "PGXP: %llu vertices built by the CPU from projected ones", (unsigned long long)a->pgxp->derived);
        NR_INFO("render", "PGXP: triangles %llu precise (%llu after choosing among same-pixel depths), %llu partial "
                "(%llu with estimated depth), %llu 2D",
                (unsigned long long)a->pgxp->tri_full, (unsigned long long)a->pgxp->ambiguous_resolved,
                (unsigned long long)a->pgxp->tri_partial, (unsigned long long)a->pgxp->tri_estimated,
                (unsigned long long)a->pgxp->tri_none);
        NR_INFO("render", "PGXP: %llu primitives drawn over the 3D kept as the game placed them",
                (unsigned long long)a->pgxp->overlay);
    }
    nr_scene_track_free(a->scene);
    if (a->pgxp) { free(a->pgxp->vp); free(a->pgxp->tags); }
    free(a->pgxp);
    free(a->post);
    free(a->script);
    free(a->fb);
    memset(a, 0, sizeof(*a));
    nr_crash_note_errors();   /* where to report, if errors were logged */
}

/* ------------------------------------------------------------ snapshots */

bool nr_app_state_get(nr_app *a, size_t room, u8 **out, size_t *len)
{
    u8 *blob, *all, *file;
    size_t n;
    if (!psx_state_save(a->p, &blob, &n)) return false;
    all = (u8 *)malloc(room + 16 + n);
    if (!all) { free(blob); return false; }
    file = all + room;
    /* 16-byte header, little-endian: frame number, pad state, track file */
    nr_wr32(file, (u32)a->frame); nr_wr32(file + 4, (u32)(a->frame >> 32));
    nr_wr32(file + 8, ((u32)a->pad_pressed[1] << 16) | a->pad_pressed[0]); nr_wr32(file + 12, (u32)(nr_trackfiles_seen(a->tracks) + 1));   /* the track loaded, + 1 */
    memcpy(file + 16, blob, n);
    free(blob);
    *out = all;
    *len = room + 16 + n;
    return true;
}

bool nr_app_save_state(nr_app *a, const char *path)
{
    u8 *file;
    size_t n;
    bool ok;
    if (!nr_app_state_get(a, 0, &file, &n)) { NR_ERR("app", "cannot save the snapshot: out of memory"); return false; }
    /* atomic: a full disk or an error never leaves a truncated snapshot */
    ok = nr_write_file_atomic(path, file, n);
    free(file);
    if (!ok) NR_ERR("app", "cannot write the snapshot %s", path);
    return ok;
}

bool nr_app_load_state(nr_app *a, const char *path)
{
    u8 *d = NULL;
    long n = nr_read_file_limited(path, &d, 256u * 1024u * 1024u);
    bool ok = n >= 16 && nr_app_state_put(a, d, (size_t)n);
    free(d);
    if (ok) NR_INFO("app", "snapshot loaded: %s (frame %llu)", path, (unsigned long long)a->frame);
    return ok;
}

bool nr_app_state_put(nr_app *a, const u8 *d, size_t n)
{
    u64 frame;
    u32 pads;
    if (n < 16 || !psx_state_load(a->p, d + 16, n - 16)) return false;
    frame = nr_rd32(d) | ((u64)nr_rd32(d + 4) << 32);
    pads = nr_rd32(d + 8);
    a->track_hint = (int)nr_rd32(d + 12);
    nr_trackfiles_set(a->tracks, a->track_hint - 1);
    a->frame = frame;
    a->pad_pressed[0] = (u16)pads;
    a->pad_pressed[1] = (u16)(pads >> 16);
    while (a->script_pos < a->nscript && a->script[a->script_pos].frame < (int)a->frame) {
        a->pad_pressed[0] = a->script[a->script_pos].buttons[0];
        a->pad_pressed[1] = a->script[a->script_pos].buttons[1];
        memcpy(&a->pad_stick[0][2], a->script[a->script_pos].stick[0], 2);
        memcpy(&a->pad_stick[1][2], a->script[a->script_pos].stick[1], 2);
        a->script_pos++;
    }
    if (a->rec) nr_rlist_clear(a->rec);
    if (a->swr_active && a->swr) nr_swr_sync(a->swr, a->p->gpu.vram);
    nr_native_state_loaded();
    nr_pace_state_loaded();
    if (a->mods) nr_mods_state_loaded(a->mods, a->p);
    if (a->report.exe_sha1_match) nr_extras_state_loaded(a->p);
    return true;
}
