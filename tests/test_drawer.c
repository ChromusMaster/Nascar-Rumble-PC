/* The thread that draws (src/platform/drawer.h), with a renderer that only
 * writes down what it was given: every field arrives, in order, with its own
 * commands, place on the screen and overlay, whatever takes longer. */
#include "../src/common/thread.h"
#include "../src/platform/drawer.h"
#include "../src/render/rlist.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FIELDS 240

static int g_checks, g_failed;
#define CHECK(x) do { g_checks++; if (!(x)) { g_failed++; fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); } } while (0)

static struct { u32 n, mark, disp; } g_drawn[FIELDS];
static struct { u32 frame, over, disp; int after; } g_shown[FIELDS];
static int g_ndrawn, g_nshown;

static void execute(nr_vbackend *b, const nr_rlist *l)
{
    (void)b;
    if (g_ndrawn < FIELDS) {
        u32 i;
        g_drawn[g_ndrawn].n = l->n;
        g_drawn[g_ndrawn].mark = l->cmd[0].clut_x;
        g_drawn[g_ndrawn].disp = l->display.disp_y;
        for (i = 1; i < l->n; i++) if (l->cmd[i].clut_x != l->cmd[0].clut_x) g_drawn[g_ndrawn].mark = 0xFFFFFFFFu;
    }
    if (g_ndrawn++ % 6 == 0) nr_sleep_ms(5);       /* the thread is behind now and then */
}

static void present(nr_vbackend *b, const nr_vpresent *p)
{
    (void)b;
    if (g_nshown < FIELDS) {
        g_shown[g_nshown].frame = p->frame;
        g_shown[g_nshown].over = p->overlay ? p->overlay->px[p->overlay->w * p->overlay->h - 1] : 0;
        g_shown[g_nshown].disp = p->display->disp_y;
        g_shown[g_nshown].after = g_ndrawn;
    }
    g_nshown++;
}

static u32 commands(int f) { return 1u + (u32)(f * 7 % 50); }

int main(void)
{
    static nr_app a;
    nr_vbackend vb;
    nr_drawer *d;
    nr_canvas cv;
    nr_rlist *first;
    u32 i;
    int f, shown = 0;
    nr_log_set_level(NR_LOG_ERROR);
    memset(&vb, 0, sizeof(vb));
    memset(&cv, 0, sizeof(cv));
    a.p = psx_create();
    first = a.rec = nr_rlist_new();
    CHECK(a.p && a.rec);
    if (!a.p || !a.rec) return 1;
    a.p->gpu.rec = a.rec;
    vb.execute = execute; vb.present = present;
    /* not for every renderer, nor with every setting */
    a.opt.draw_thread = true;
    vb.gpu_hires = true;
    CHECK(nr_drawer_open(&a, &vb) == NULL);
    vb.any_thread = true;
    a.opt.draw_thread = false;
    CHECK(nr_drawer_open(&a, &vb) == NULL);
    a.opt.draw_thread = true;
    a.opt.gfx.scene.dynamic_resolution = true;
    CHECK(nr_drawer_open(&a, &vb) == NULL);
    a.opt.gfx.scene.dynamic_resolution = false;
    a.opt.gpu_limit = 50;
    CHECK(nr_drawer_open(&a, &vb) == NULL);
    a.opt.gpu_limit = 0;
    CHECK(!a.scene_apart && a.rec == first);
    d = nr_drawer_open(&a, &vb);
    if (nr_cpu_count() < 2) { printf("drawer tests: one processor only, nothing to check\n"); nr_drawer_close(d); return g_failed != 0; }
    CHECK(d && a.scene_apart);
    for (f = 0; d && f < FIELDS; f++) {
        nr_rlist *was = a.rec;
        nr_vpresent pr;
        CHECK(a.rec->n == 0 && a.p->gpu.rec == a.rec);
        CHECK(f == 0 || a.rec->display.disp_y == (u32)f - 1u);      /* what was shown last is known before the next field is recorded */
        for (i = 0; i < commands(f); i++) { nr_rcmd *c = nr_rlist_push(a.rec); if (c) c->clut_x = (u16)(f + 1); }
        a.rec->display.disp_y = (u32)f;
        memset(&pr, 0, sizeof(pr));
        pr.frame = (u32)f;
        if (f % 5 == 1) {
            /* sizes that change, as with a dialog over the picture */
            cv.w = 8 + f % 40; cv.h = 4;
            cv.px = (u32 *)realloc(cv.px, sizeof(u32) * (size_t)(cv.w * cv.h));
            for (i = 0; cv.px && i < (u32)(cv.w * cv.h); i++) cv.px[i] = 1000u + (u32)f;
            pr.overlay = &cv;
        }
        nr_drawer_field(d, f % 3 == 2 ? NULL : &pr);
        for (i = 0; pr.overlay && cv.px && i < (u32)(cv.w * cv.h); i++) cv.px[i] = 7;      /* the next one is drawn over it */
        CHECK(a.rec != was);
        if (f == FIELDS / 2) { nr_drawer_wait(d); CHECK(g_ndrawn == f + 1); }
    }
    nr_drawer_wait(d);
    CHECK(g_ndrawn == FIELDS);
    for (f = 0; f < FIELDS; f++) {
        CHECK(g_drawn[f].n == commands(f) && g_drawn[f].mark == (u32)f + 1u && g_drawn[f].disp == (u32)f);
        if (f % 3 == 2) continue;
        CHECK(g_shown[shown].frame == (u32)f && g_shown[shown].disp == (u32)f && g_shown[shown].after == f + 1);
        CHECK(g_shown[shown].over == (f % 5 == 1 ? 1000u + (u32)f : 0u));
        shown++;
    }
    CHECK(g_nshown == shown);
    /* everything as before: the one list left is the console's */
    nr_drawer_close(d);
    CHECK(!a.scene_apart && a.rec && a.p->gpu.rec == a.rec);
    nr_drawer_close(NULL);
    nr_drawer_wait(NULL);
    a.p->gpu.rec = NULL;
    nr_rlist_free(a.rec);
    psx_destroy(a.p);
    free(cv.px);
    printf("drawer tests: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
