/* Headless runner: executes the game without window or audio. Used for
 * automated tests, regression screenshots and diagnostics. */
#include "app.h"
#include "../common/crash.h"
#include "../common/paths.h"

#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    nr_app a;
    int rc = 0;
    nr_utf8_args(&argc, &argv);
    nr_crash_init("nrengine_headless", nr_user_dir());
    memset(&a, 0, sizeof(a));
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
    if (!nr_app_start(&a)) { nr_app_shutdown(&a); return 1; }
    while ((int)a.frame < a.opt.frames && !a.p->halted) nr_app_frame(&a);
    if (a.p->halted) rc = 3;
    nr_app_shutdown(&a);
    return rc;
}
