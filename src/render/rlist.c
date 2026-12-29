#include "rlist.h"

#include <stdlib.h>
#include <string.h>

/* Hard limits protect against runaway games: about 64 MB of commands. */
#define MAX_CMDS (1u << 19)
#define MAX_DATA (1u << 24)
#define MAX_XTRIS (1u << 17)

nr_rlist *nr_rlist_new(void)
{
    nr_rlist *l = (nr_rlist *)calloc(1, sizeof(nr_rlist));
    return l;
}

void nr_rlist_free(nr_rlist *l)
{
    if (!l) return;
    free(l->cmd);
    free(l->sc);
    free(l->data);
    free(l->disp24);
    free(l->x);
    free(l);
}

void nr_rlist_clear(nr_rlist *l)
{
    l->n = 0;
    l->ndata = 0;
    l->overflow = false;
    l->sorted = 0;
    l->scene_from = l->scene_end = 0;
    l->nview = 0;
    l->split = false;
    l->nx = 0;
    memset(l->sky, 0, sizeof(l->sky));
    memset(l->x_from, 0, sizeof(l->x_from));
    l->xt = NULL;
    l->pool = NULL;
    l->nmodel[0] = l->nmodel[1] = l->nplace = 0;
    l->depth = false;
    l->track = NULL;
}

bool nr_rlist_room_x(nr_rlist *l, u32 n)
{
    if (n > l->x_cap) {
        u32 nc = l->x_cap ? l->x_cap : 8192;
        nr_xtri *p;
        while (nc < n) nc *= 2;
        p = nc > MAX_XTRIS ? NULL : (nr_xtri *)realloc(l->x, nc * sizeof(nr_xtri));
        if (!p) return false;
        l->x = p;
        l->x_cap = nc;
    }
    return true;
}

nr_rcmd *nr_rlist_push(nr_rlist *l)
{
    nr_rcmd *c;
    if (l->n >= l->cap) {
        u32 nc = l->cap ? l->cap * 2 : 8192;
        nr_rcmd *p;
        if (nc > MAX_CMDS) { l->overflow = true; return NULL; }
        p = (nr_rcmd *)realloc(l->cmd, nc * sizeof(nr_rcmd));
        if (!p) { l->overflow = true; return NULL; }
        l->cmd = p;
        l->cap = nc;
    }
    if (l->scene && l->sc_cap < l->cap) {
        nr_rscene *p = (nr_rscene *)realloc(l->sc, l->cap * sizeof(nr_rscene));
        if (p) { memset(p + l->sc_cap, 0xFF, (l->cap - l->sc_cap) * sizeof(nr_rscene)); l->sc = p; l->sc_cap = l->cap; }
        else { free(l->sc); l->sc = NULL; l->sc_cap = 0; l->scene = false; }
    }
    c = &l->cmd[l->n++];
    memset(c, 0, sizeof(*c));
    if (l->sc) {
        if (l->n > l->sc_cap) { free(l->sc); l->sc = NULL; l->sc_cap = 0; }   /* turned off while the list grew */
        else { memset(&l->sc[l->n - 1], 0, sizeof(nr_rscene)); l->sc[l->n - 1].obj = l->sc[l->n - 1].view = NR_SOBJ_NONE; }
    }
    return c;
}

u32 nr_rlist_alloc_data(nr_rlist *l, u32 count)
{
    u32 at;
    if (l->ndata > MAX_DATA || count > MAX_DATA - l->ndata) { l->overflow = true; return 0xFFFFFFFFu; }
    if (l->ndata + count > l->data_cap) {
        u32 nc = l->data_cap ? l->data_cap : 1u << 18;
        u16 *p;
        while (nc < l->ndata + count) nc *= 2;
        if (nc > MAX_DATA) { l->overflow = true; return 0xFFFFFFFFu; }
        p = (u16 *)realloc(l->data, (size_t)nc * sizeof(u16));
        if (!p) { l->overflow = true; return 0xFFFFFFFFu; }
        l->data = p;
        l->data_cap = nc;
    }
    at = l->ndata;
    l->ndata += count;
    return at;
}
