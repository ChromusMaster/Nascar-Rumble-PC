/* Limit of the graphics card's use (see gpulimit.h). */
#include "gpulimit.h"
#include "gfx.h"

#include <string.h>

#define START 1.5         /* seconds in which a renderer fills its memory: not judged */
#define SETTLE 0.5        /* seconds after a change before it is judged */
#define PATIENCE 1.2      /* seconds above the limit before something is given up (one long picture fills a second)... */
#define FAR 2.0           /* ...unless it is this many times above it */
#define CLEAR 0.9         /* of the limit: below it is no longer in the way */
#define AIM 0.85          /* of the limit: what a step down aims at */
#define ROOM 0.80         /* of the limit: what a step up may be expected to take */
#define HOLD_MIN 5.0      /* seconds with room before a step up... */
#define HOLD_MAX 120.0    /* ...longer each time the step had to be taken back */
#define EVERY_MAX 4

void nr_gpulimit_init(nr_gpulimit *g, int percent, int internal, int aa)
{
    memset(g, 0, sizeof(*g));
    g->limit = percent > 0 && percent < 100 ? percent / 100.0 : 0.0;
    g->every = 1;
    g->hold = HOLD_MIN;
    g->raised = -HOLD_MAX;
    if (internal < 1) internal = 1;
    if (aa < 1) aa = 1;
    for (;;) {
        int ax, ay;
        nr_gfx_aa_grid(aa, &ax, &ay);
        g->step[g->nstep].internal = internal;
        g->step[g->nstep].aa = aa;
        /* in pictures of the console's size; the window's own pixels cost about four */
        g->step[g->nstep++].cost = (double)(internal * internal * ax * ay) + 4.0;
        if (g->nstep == (int)NR_ARRAY_COUNT(g->step) || (aa == 1 && internal == 1)) break;
        /* smooth edges are given up before detail */
        if (aa > 1) aa /= 2; else internal--;
    }
}

static bool change(nr_gpulimit *g, double t, double worked, int at, int every)
{
    bool step = at != g->at;
    g->at = at;
    g->every = every;
    g->since = t;
    g->since_worked = worked;
    g->good = g->over = 0.0;
    return step;
}

bool nr_gpulimit_reading(nr_gpulimit *g, double t, double worked)
{
    double s, up;
    int k;
    if (g->limit <= 0.0) return false;
    if (g->nr == 0) g->since = t + START;
    if (t < g->since) g->since_worked = worked;
    /* the readings of the last second and one before */
    while (g->nr > 1 && (t - g->r[1].t >= 1.0 || g->nr == (int)NR_ARRAY_COUNT(g->r))) {
        memmove(&g->r[0], &g->r[1], sizeof(g->r[0]) * (size_t)(g->nr - 1));
        g->nr--;
    }
    g->r[g->nr].t = t;
    g->r[g->nr++].worked = worked;
    if (t > g->r[0].t) {
        double span = t - g->r[0].t;
        g->share = (worked - g->r[0].worked) / (span > 1.0 ? span : 1.0);
    }
    if (t - g->since < SETTLE) return false;
    s = t - g->since < 1.0 ? (worked - g->since_worked) / (t - g->since) : g->share;
    /* pictures left out to stay at the limit keep it just below */
    if (s <= g->limit * CLEAR) g->over = 0.0;
    else if (s > g->limit || g->over > 0.0) {
        double want = g->step[g->at].cost * g->limit * AIM / s;
        if (g->over <= 0.0) g->over = t;
        if (s < g->limit * FAR && t - g->over < PATIENCE) return false;
        if (t - g->raised < 10.0 && g->hold < HOLD_MAX) g->hold *= 2.0;
        k = g->at;
        while (k + 1 < g->nstep && (k == g->at || g->step[k].cost > want)) k++;
        if (k != g->at) return change(g, t, worked, k, g->every);
        if (g->every < EVERY_MAX) change(g, t, worked, k, g->every + 1);
        return false;
    }
    k = g->at;
    if (g->every > 1) up = (double)g->every / (g->every - 1);
    else if (k > 0) {
        /* as far back as there is room for, one step at least */
        for (k--; k > 0 && s * g->step[k - 1].cost <= g->limit * ROOM * g->step[g->at].cost; k--) { }
        up = g->step[k].cost / g->step[g->at].cost;
    } else return false;
    if (s * up > g->limit * ROOM) { g->good = 0.0; return false; }
    if (g->good <= 0.0) { g->good = t; return false; }
    if (t - g->good < g->hold) return false;
    g->raised = t;
    return change(g, t, worked, k, g->every > 1 ? g->every - 1 : 1);
}

bool nr_gpulimit_show(nr_gpulimit *g, double t, bool changed)
{
    double wait = t - g->shown;
    bool show;
    if (g->limit <= 0.0) return true;
    if (changed) g->skipped++;
    /* the last second is already full: a breath, but never a still picture */
    if (g->share > g->limit) show = wait >= 0.2;
    else show = g->skipped >= g->every || wait >= 0.1 * g->every;
    if (show) { g->shown = t; g->skipped = 0; }
    return show;
}
