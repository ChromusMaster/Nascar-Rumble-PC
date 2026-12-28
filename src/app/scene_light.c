/* Ray-traced light of the track (see scene_light.h). */
#include "scene_light.h"
#include "../audio/rtscene.h"
#include "../common/thread.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define POINTS (1u << 17)
#define PROBE 24u
#define QUEUE 8192u
#define RAYS 48
#define CELL 0.4f                 /* metres: points nearer than this share a value */
#define REACH 60.0f               /* what is farther hides no sky */

typedef struct {
    s32 x, y, z;                  /* cell */
    u8 dir;                       /* normal, one of 26 directions, + 1; 0 = free */
    u8 ready;
    u8 value;
} point;

struct nr_scene_light {
    nr_worker *w;                 /* its lock guards the table and the queue */
    nr_trackmesh mesh, next;
    bool has_next;
    nr_rtscene *rt;
    point *p;
    u32 used, generation;
    struct { u32 at, generation; float pos[3], n[3]; } q[QUEUE];
    u32 head, tail;
    float ray[RAYS][3];           /* cosine-weighted around +z */
};

static float shade(const nr_scene_light *s, const float pos[3], const float n[3])
{
    float t[3], b[3], o[3], sum = 0.0f, l;
    int i, k;
    if (fabsf(n[1]) < 0.9f) { t[0] = n[2]; t[1] = 0.0f; t[2] = -n[0]; } else { t[0] = 1.0f; t[1] = 0.0f; t[2] = 0.0f; }
    l = t[0] * n[0] + t[1] * n[1] + t[2] * n[2];
    for (k = 0; k < 3; k++) t[k] -= n[k] * l;
    l = sqrtf(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]);
    for (k = 0; k < 3; k++) t[k] /= l;
    b[0] = n[1] * t[2] - n[2] * t[1]; b[1] = n[2] * t[0] - n[0] * t[2]; b[2] = n[0] * t[1] - n[1] * t[0];
    for (k = 0; k < 3; k++) o[k] = pos[k] + n[k] * 0.12f;
    for (i = 0; i < RAYS; i++) {
        float d[3], dist, hn[3];
        for (k = 0; k < 3; k++) d[k] = t[k] * s->ray[i][0] + b[k] * s->ray[i][1] + n[k] * s->ray[i][2];
        if (nr_rt_closest(s->rt, o, d, 0.02f, REACH, &dist, hn, NULL)) {
            /* light bounced by the surface that was hit, more in the open */
            sum += 0.22f + 0.38f * (dist / REACH);
        } else sum += d[1] > -0.05f ? 1.0f : 0.45f;      /* the sky, or the ground far away */
    }
    return sum / RAYS;
}

static void work(void *ctx)
{
    nr_scene_light *s = (nr_scene_light *)ctx;
    for (;;) {
        u32 at, gen;
        float pos[3], n[3], v;
        nr_worker_lock(s->w);
        if (s->has_next) {
            nr_trackmesh old = s->mesh;
            nr_rtscene *rt = s->rt;
            s->mesh = s->next;
            memset(&s->next, 0, sizeof(s->next));
            s->has_next = false;
            s->rt = NULL;
            nr_worker_unlock(s->w);
            nr_rt_free(rt);
            nr_trackmesh_free(&old);
            rt = nr_rt_build((const float (*)[3])s->mesh.v, s->mesh.nv, (const u32 (*)[3])s->mesh.tri, s->mesh.ntri, s->mesh.mat);
            nr_worker_lock(s->w);
            s->rt = rt;
            nr_worker_unlock(s->w);
            continue;
        }
        if (s->head == s->tail || !s->rt) { s->tail = s->head; nr_worker_unlock(s->w); return; }
        at = s->q[s->tail % QUEUE].at; gen = s->q[s->tail % QUEUE].generation;
        memcpy(pos, s->q[s->tail % QUEUE].pos, 12); memcpy(n, s->q[s->tail % QUEUE].n, 12);
        s->tail++;
        nr_worker_unlock(s->w);
        v = shade(s, pos, n);
        nr_worker_lock(s->w);
        if (gen == s->generation) { s->p[at].value = (u8)(v * 255.0f + 0.5f); s->p[at].ready = 1; }
        nr_worker_unlock(s->w);
    }
}

nr_scene_light *nr_scene_light_new(void)
{
    nr_scene_light *s = (nr_scene_light *)calloc(1, sizeof(*s));
    int i;
    if (!s) return NULL;
    s->p = (point *)calloc(POINTS, sizeof(point));
    for (i = 0; i < RAYS; i++) {
        float u = ((float)i + 0.5f) / RAYS, a = (float)i * 2.39996323f, r = sqrtf(u);
        s->ray[i][0] = r * cosf(a); s->ray[i][1] = r * sinf(a); s->ray[i][2] = sqrtf(1.0f - u);
    }
    s->w = s->p ? nr_worker_new(work, s) : NULL;
    if (!s->w) { free(s->p); free(s); return NULL; }
    return s;
}

void nr_scene_light_free(nr_scene_light *s)
{
    if (!s) return;
    nr_worker_lock(s->w);
    s->tail = s->head;            /* what is still queued is not needed */
    nr_worker_unlock(s->w);
    nr_worker_free(s->w);
    nr_rt_free(s->rt);
    nr_trackmesh_free(&s->mesh);
    nr_trackmesh_free(&s->next);
    free(s->p);
    free(s);
}

void nr_scene_light_track(nr_scene_light *s, nr_trackmesh *m)
{
    nr_worker_lock(s->w);
    nr_trackmesh_free(&s->next);
    s->next = *m;
    s->has_next = true;
    s->generation++;
    s->used = 0;
    s->tail = s->head;
    memset(s->p, 0, POINTS * sizeof(point));
    nr_worker_unlock(s->w);
    memset(m, 0, sizeof(*m));
    nr_worker_kick(s->w);
}

float nr_scene_light_at(void *user, const double w[3], const float n[3])
{
    nr_scene_light *s = (nr_scene_light *)user;
    s32 c[3];
    u32 h, i;
    u8 dir;
    float v = -1.0f;
    int k;
    for (k = 0; k < 3; k++) c[k] = (s32)floor(w[k] / (double)CELL);
    dir = (u8)(1 + (n[0] > 0.38f ? 2 : n[0] < -0.38f ? 0 : 1) + 3 * (n[1] > 0.38f ? 2 : n[1] < -0.38f ? 0 : 1) + 9 * (n[2] > 0.38f ? 2 : n[2] < -0.38f ? 0 : 1));
    h = ((u32)c[0] * 0x8DA6B343u) ^ ((u32)c[1] * 0xD8163841u) ^ ((u32)c[2] * 0xCB1AB31Fu) ^ ((u32)dir * 0x9E3779B1u);
    h ^= h >> 13; h *= 0x5BD1E995u; h ^= h >> 15;
    nr_worker_lock(s->w);
    for (i = 0; i < PROBE; i++) {
        point *p = &s->p[(h + i) & (POINTS - 1)];
        if (p->dir == dir && p->x == c[0] && p->y == c[1] && p->z == c[2]) { if (p->ready) v = (float)p->value / 255.0f; break; }
        if (p->dir) continue;
        if (s->head - s->tail < QUEUE && s->used < POINTS / 4 * 3) {
            u32 q = s->head % QUEUE;
            p->x = c[0]; p->y = c[1]; p->z = c[2]; p->dir = dir; p->ready = 0;
            s->q[q].at = (h + i) & (POINTS - 1); s->q[q].generation = s->generation;
            for (k = 0; k < 3; k++) { s->q[q].pos[k] = (float)w[k]; s->q[q].n[k] = n[k]; }
            s->head++;
            s->used++;
        }
        break;
    }
    nr_worker_unlock(s->w);
    return v;
}

void nr_scene_light_kick(nr_scene_light *s)
{
    bool any;
    nr_worker_lock(s->w);
    any = s->head != s->tail;
    if (s->used >= POINTS / 4 * 3) {
        /* the table is full after a long race: start again from what is seen */
        memset(s->p, 0, POINTS * sizeof(point));
        s->generation++;
        s->used = 0;
        s->tail = s->head;
    }
    nr_worker_unlock(s->w);
    if (any) nr_worker_kick(s->w);
}

void nr_scene_light_sync(nr_scene_light *s) { nr_worker_kick(s->w); nr_worker_sync(s->w); }
u32 nr_scene_light_count(const nr_scene_light *s) { return s->used; }
