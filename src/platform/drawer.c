/* The picture on a thread of its own (see drawer.h). */
#include "drawer.h"

#include "../common/thread.h"
#include "../mods/models.h"
#include "../render/texrep.h"

#include <stdlib.h>
#include <string.h>

/* A field with 3D takes longer to draw than one without, which follows it: with
 * two places the front end would wait for the first one and nothing was won. */
#define PLACES 3
#define RAM_SIZE 0x200000u
#define VRAM_SIZE (PSX_VRAM_W * PSX_VRAM_H * sizeof(u16))

typedef struct {
    nr_rlist *rec;
    u8 *ram;                 /* of the console at the end of the field */
    u16 *vram;
    nr_canvas over;          /* the overlay */
    size_t over_cap;
    nr_vpresent pr;
    bool show;
} place;

struct nr_drawer {
    nr_app *a;
    nr_vbackend *vb;
    nr_worker *w;
    place p[PLACES];
    int now;                 /* the place being recorded */
    int first, waiting;      /* those to draw; guarded by the lock of w */
};

static void draw(void *ctx)
{
    nr_drawer *d = (nr_drawer *)ctx;
    for (;;) {
        place *q;
        nr_worker_lock(d->w);
        q = d->waiting ? &d->p[d->first] : NULL;
        nr_worker_unlock(d->w);
        if (!q) return;
        nr_app_scene(d->a, q->rec, q->ram, q->vram);
        d->vb->execute(d->vb, q->rec);
        if (q->show) d->vb->present(d->vb, &q->pr);
        nr_worker_lock(d->w);
        d->first = (d->first + 1) % PLACES;
        d->waiting--;
        nr_worker_signal(d->w);
        nr_worker_unlock(d->w);
    }
}

nr_drawer *nr_drawer_open(nr_app *a, nr_vbackend *vb)
{
    nr_drawer *d;
    bool ok = true;
    int i;
    /* texture packs and the models of mods are looked up while the console
     * records; the dynamic resolution and the limit of the card measure one
     * field after the other */
    if (!a->opt.draw_thread || !vb->any_thread || !vb->gpu_hires || !a->rec || a->swr_active || nr_texrep_active() || nr_user_models_active() ||
        a->opt.gfx.scene.dynamic_resolution || a->opt.gpu_limit || a->opt.n_screenshot_at || nr_cpu_count() < 2) return NULL;
    d = (nr_drawer *)calloc(1, sizeof(*d));
    if (!d) return NULL;
    d->a = a; d->vb = vb;
    for (i = 0; i < PLACES; i++) {
        d->p[i].rec = i ? nr_rlist_new() : a->rec;
        d->p[i].ram = (u8 *)malloc(RAM_SIZE);
        d->p[i].vram = (u16 *)malloc(VRAM_SIZE);
        ok = ok && d->p[i].rec && d->p[i].ram && d->p[i].vram;
    }
    d->w = ok ? nr_worker_new(draw, d) : NULL;
    if (!d->w) {
        NR_WARN("video", "no memory or thread to draw while the game runs: it does both in turn");
        nr_drawer_close(d);
        return NULL;
    }
    a->scene_apart = true;
    return d;
}

void nr_drawer_wait(nr_drawer *d) { if (d && d->w) nr_worker_sync(d->w); }

void nr_drawer_close(nr_drawer *d)
{
    int i;
    if (!d) return;
    if (d->w) nr_worker_free(d->w);
    for (i = 0; i < PLACES; i++) {
        if (d->p[i].rec != d->a->rec) nr_rlist_free(d->p[i].rec);
        free(d->p[i].ram); free(d->p[i].vram); free(d->p[i].over.px);
    }
    d->a->scene_apart = false;
    /* the copies are gone */
    nr_app_scene_memory(d->a);
    free(d);
}

void nr_drawer_field(nr_drawer *d, const nr_vpresent *pr)
{
    nr_app *a = d->a;
    place *q = &d->p[d->now], *next;
    q->show = pr != NULL;
    if (a->scene && q->rec->nview) { memcpy(q->ram, a->p->ram, RAM_SIZE); memcpy(q->vram, a->p->gpu.vram, VRAM_SIZE); }
    if (pr) {
        q->pr = *pr;
        q->pr.display = &q->rec->display;
        q->pr.overlay = NULL;
        if (pr->overlay && pr->overlay->px) {
            const size_t n = (size_t)pr->overlay->w * (size_t)pr->overlay->h;
            if (n > q->over_cap) {
                u32 *px = (u32 *)realloc(q->over.px, n * sizeof(u32));
                if (px) { q->over.px = px; q->over_cap = n; }
            }
            if (n <= q->over_cap) {
                memcpy(q->over.px, pr->overlay->px, n * sizeof(u32));
                q->over.w = pr->overlay->w; q->over.h = pr->overlay->h;
                q->pr.overlay = &q->over;
            }
        }
    }
    d->now = (d->now + 1) % PLACES;
    next = &d->p[d->now];
    nr_worker_lock(d->w);
    d->waiting++;
    nr_worker_unlock(d->w);
    nr_worker_kick(d->w);
    nr_worker_lock(d->w);
    while (d->waiting == PLACES) nr_worker_wait(d->w);
    nr_worker_unlock(d->w);
    /* the next field begins where this one ends */
    nr_rlist_clear(next->rec);
    next->rec->scene = q->rec->scene;
    next->rec->display = q->rec->display;
    a->rec = a->p->gpu.rec = next->rec;
}
