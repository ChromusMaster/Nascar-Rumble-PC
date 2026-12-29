/* Headless runner: executes the game without window or audio. Used for
 * automated tests, regression screenshots and diagnostics. */
#include "app.h"
#include "../disc/disc.h"
#include "gamestate.h"
#include "../common/crash.h"
#include "../common/paths.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

/* Opt-in exact instruction profile. Keep GPU line sampling independent. */
static int profile_race(nr_app *a, const char *path, bool stock, bool manual)
{
    psx *p = a->p;
    u32 boot = 0, i;
    FILE *out;
    const char *reason = NULL;
    if (!a->nscript) reason = "provide a non-empty --input-script";
    else if (a->opt.prof_to) reason = "remove --profile-pc when using the race profiler";
    else if (!a->report.exe_sha1_match) reason = "executable SHA-1 differs from the reference";
    else if (p->ovr_verify) reason = "remove --verify-natives when profiling";
    else if (!a->opt.natives && p->novr) reason = "--no-native requested but overrides remain active";
    if (reason) {
        fprintf(stderr, "Race profiler: %s.\n", reason);
        return 2;
    }
    u32 sectors = nr_disc_sector_count(a->disc);
    if (!sectors) {
        fprintf(stderr, "Race profiler: disc reports zero sectors.\n");
        return 1;
    }
    /* A native test build has registered them already at start. */
    if (a->opt.natives && !stock && !a->opt.native_trials) nr_register_geometry_trials(p);
    psx_profile *profile = calloc(1, sizeof(*profile));
    if (!profile) {
        fprintf(stderr, "Race profiler: cannot allocate instruction counters.\n");
        return 1;
    }
    profile->exact = true;
    profile->sector_limit = sectors;
    profile->sector_hits = calloc(profile->sector_limit, 1);
    if (!profile->sector_hits) {
        fprintf(stderr, "Race profiler: cannot allocate sector counters.\n");
        free(profile);
        return 1;
    }
#ifdef NR_CAPTURE_LOCAL_CODE
    const char *capture = getenv("NR_CAPTURE_LOCAL_CODE");
    if (capture && *capture) {
        profile->last_word = calloc(PSX_RAM_SIZE / 4, sizeof(u32));
        if (!profile->last_word || !(profile->capture = nr_fopen(capture, "wbx"))) {
            fprintf(stderr, "Cannot create a fresh local code map.\n");
            free(profile->last_word);
            free(profile->sector_hits);
            free(profile);
            return 1;
        }
    }
#endif
    profile->strict_manual = manual;
#ifdef NR_AUDIT
    if (!audit_open()) {
        fprintf(stderr, "Cannot open audit reports.\n");
        if (profile->capture) fclose(profile->capture);
        free(profile->last_word);
        free(profile->sector_hits);
        free(profile);
        return 1;
    }
#endif
    p->pcprof = profile;
    while (a->frame < 5600 && !p->halted) {
#ifdef NR_AUDIT
        audit_frame(a->frame + 1);
#endif
        nr_app_frame(a);
        if (a->frame == 400) boot = nr_crc32(0, p->gpu.vram, PSX_VRAM_W * PSX_VRAM_H * 2);
    }
    out = p->halted ? NULL : nr_fopen(path, "wb");
    int rc = 1;
    if (out) {
        fprintf(out, "race\t%llu\t%08X\t%08X\t%d\n", (unsigned long long)p->instr_count,
                boot, nr_crc32(0, p->gpu.vram, PSX_VRAM_W * PSX_VRAM_H * 2), p->novr);
        if (profile->aot_steps)
            fprintf(out, "aot_total\t%llu\n", (unsigned long long)profile->aot_steps);
        for (i = 0; i < PSX_RAM_SIZE / 4; ++i)
            if (profile->pc.hits[i]) fprintf(out, "%s\t%08X\t%llu\n", profile->aot_steps ? "aot" : "pc", 0x80000000u + i * 4,
                                       (unsigned long long)profile->pc.hits[i]);
        for (int j = 0; j < p->novr; ++j) {
            const psx_override *o = &p->ovr[j];
            fprintf(out, "%s\t%08X\t%llu\t%llu\t%llu\t%s\n", o->observe_only ? "observe" : "hook", o->addr,
                    (unsigned long long)o->calls, (unsigned long long)o->declined,
                    (unsigned long long)o->resumed, o->name);
        }
        for (int j = 0; j < nr_iso_count(a->disc); ++j) {
            const nr_iso_entry *e = nr_iso_get(a->disc, j);
            u32 read = 0;
            if (e->is_dir || !strstr(e->path, ".TRK")) continue;
            for (u32 n = 0; n < (e->size + 2047) / 2048 && e->lba + n < profile->sector_limit; ++n)
                read += profile->sector_hits[e->lba + n];
            fprintf(out, "track\t%s\t%u\n", e->path, read);
        }
        int failed = ferror(out);
        if (!fclose(out) && !failed) rc = 0;
    }
    if (p->halted) fprintf(stderr, "Race profiler: emulation halted before completion.\n");
    else if (rc) fprintf(stderr, "Race profiler: cannot write %s.\n", path);
    if (profile->capture) {
        int failed = ferror(profile->capture);
        if (fclose(profile->capture) || failed) rc = 1;
        free(profile->last_word);
    }
    free(profile->sector_hits);
#ifdef NR_AUDIT
    if (!audit_close(profile->aot_steps)) rc = 1;
#endif
    free(profile);
    p->pcprof = NULL;
    return rc;
}

int main(int argc, char **argv)
{
    nr_app a;
    int rc = 0;
    nr_utf8_args(&argc, &argv);
    nr_crash_init("nrengine_headless", nr_user_dir());
    memset(&a, 0, sizeof(a));
    const char *profile = NULL;
    bool manual = argc >= 3 && !strcmp(argv[1], "--strict-manual");
    bool stock = argc >= 3 && !strcmp(argv[1], "--profile-stock");
    if (argc >= 3 && (manual || stock || !strcmp(argv[1], "--profile-race"))) {
        profile = argv[2];
        argv[2] = argv[0];
        argv += 2;
        argc -= 2;
    }
    nr_options_default(&a.opt);
    a.opt.headless = true;
    if (!nr_options_parse(&a.opt, argc, argv)) return 2;
    if (!a.opt.frames) a.opt.frames = 600;
    if (a.opt.gfx.upscaler != GFX_UPSCALER_OFF || a.opt.gfx.frame_gen != GFX_FG_OFF || a.opt.gfx.msaa > 1 || a.opt.gfx.anisotropy > 1 || a.opt.gfx.cas) {
        NR_WARN("video", "upscaler, frame generation, MSAA, anisotropic filtering and CAS are ignored without a window (software renderer)");
        a.opt.gfx.anisotropy = 1;
        a.opt.gfx.cas = false;
        a.opt.gfx.upscaler = GFX_UPSCALER_OFF;
        a.opt.gfx.frame_gen = GFX_FG_OFF;
        a.opt.gfx.msaa = 1;
    }
    a.opt.gfx.fsr1 = false;   /* window scaling only */
    if (profile) {
        a.opt.physics_step = 0;
        a.opt.physics_parts = 0;
        a.opt.memcard_path[0][0] = a.opt.memcard_path[1][0] = 0;
        a.opt.native_trials = false;   /* the profiler chooses the routines itself */
    }
    if (!nr_app_start(&a)) { nr_app_shutdown(&a); return 1; }
    if (profile) rc = profile_race(&a, profile, stock, manual);
    else {
        while ((int)a.frame < a.opt.frames && !a.p->halted) {
            nr_app_frame(&a);
            if (a.opt.telemetry_every > 0 && a.frame % (u64)a.opt.telemetry_every == 0) {
                nr_gamestate gs;
                char line[64];
                int k;
                for (k = 0; k < 2; k++) {
                    if (!nr_gamestate_read(a.p, k, &gs)) continue;
                    nr_gamestate_format(&gs, k, line, sizeof(line));
                    NR_INFO("telemetry", "frame %llu: %s (car at %08X)", (unsigned long long)a.frame, line, gs.car);
                }
                {
                    nr_gs_camera cam;
                    nr_gs_voice vs[24];
                    nr_gs_car cars[NR_GS_CARS_MAX];
                    int nc = nr_gamestate_cars(a.p, cars, NR_GS_CARS_MAX), nv = 0;
                    if (nr_gamestate_camera(a.p, 0, &cam)) {
                        if (nr_gamestate_voices(a.p, &cam, 1, vs)) for (k = 0; k < 24; k++) nv += vs[k].placed;
                        NR_INFO("telemetry", "frame %llu: camera %d %d %d forward %.3f %.3f %.3f (%s), %d cars, %d placed voices",
                                (unsigned long long)a.frame, cam.pos[0], cam.pos[1], cam.pos[2], cam.fwd[0], cam.fwd[1], cam.fwd[2],
                                cam.from_view ? "view record" : "look-at", nc, nv);
                    }
                }
            }
        }
    }
    if (a.p->halted) rc = 3;
    NR_INFO("app", "time: %.2f s of CPU for %llu frames", (double)nr_process_cpu_ns() / 1e9, (unsigned long long)a.frame);
    nr_app_shutdown(&a);
    return rc;
}
