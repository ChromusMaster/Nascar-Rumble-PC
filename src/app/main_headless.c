/* Headless runner: executes the game without window or audio. Used for
 * automated tests, regression screenshots and diagnostics. */
#include "app.h"
#include "../disc/disc.h"
#include "../common/crash.h"
#include "../common/paths.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

/* Opt-in exact instruction profile. Keep GPU line sampling independent. */
static int profile_race(nr_app *a, const char *path, bool stock)
{
    psx *p = a->p;
    u32 boot = 0, i;
    FILE *out;
    if (!a->nscript || a->opt.prof_to || !a->report.exe_sha1_match || p->ovr_verify || (!a->opt.natives && p->novr)) {
        NR_ERR("profile", "the race profile needs --input-script, the original executable, "
               "and neither --profile-pc nor --verify-natives");
        return 2;
    }
    if (a->opt.natives && !stock) nr_register_geometry_trials(p);
    psx_profile *profile = calloc(1, sizeof(*profile));
    if (!profile) return 1;
    profile->exact = true;
    profile->sector_limit = nr_disc_sector_count(a->disc);
    /* calloc(0) may return NULL: keep at least one byte. */
    profile->sector_hits = calloc(profile->sector_limit ? profile->sector_limit : 1, 1);
    if (!profile->sector_hits) { free(profile); return 1; }
    p->pcprof = profile;
    while (a->frame < 5600 && !p->halted) {
        nr_app_frame(a);
        if (a->frame == 400) boot = nr_crc32(0, p->gpu.vram, PSX_VRAM_W * PSX_VRAM_H * 2);
    }
    out = p->halted ? NULL : nr_fopen(path, "wb");
    int rc = 1;
    if (out) {
        fprintf(out, "race\t%llu\t%08X\t%08X\t%d\n", (unsigned long long)p->instr_count,
                boot, nr_crc32(0, p->gpu.vram, PSX_VRAM_W * PSX_VRAM_H * 2), p->novr);
        for (i = 0; i < PSX_RAM_SIZE / 4; ++i)
            if (profile->pc.hits[i]) fprintf(out, "pc\t%08X\t%llu\n", 0x80000000u + i * 4,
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
    if (rc && !p->halted) NR_ERR("profile", "cannot write %s", path);
    free(profile->sector_hits);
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
    bool stock = argc >= 3 && !strcmp(argv[1], "--profile-stock");
    if (argc >= 3 && (stock || !strcmp(argv[1], "--profile-race"))) {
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
        a.opt.memcard_path[0][0] = a.opt.memcard_path[1][0] = 0;
    }
    if (!nr_app_start(&a)) { nr_app_shutdown(&a); return 1; }
    if (profile) rc = profile_race(&a, profile, stock);
    else while ((int)a.frame < a.opt.frames && !a.p->halted) nr_app_frame(&a);
    if (a.p->halted) rc = 3;
    nr_app_shutdown(&a);
    return rc;
}
