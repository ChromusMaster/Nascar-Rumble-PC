#include <stdlib.h>
#include <string.h>

#include "gpu_replay.h"
#include "texrep.h"

/* ------------------------------------------------------------ replay */

void nr_gpu_replay_init(nr_gpu_replay_state *st) { memset(st, 0, sizeof(*st)); }

void nr_gpu_replay_free(nr_gpu_replay_state *st)
{
    free(st->v);
    free(st->s0);
    free(st->s1);
    free(st->tmp);
    memset(st, 0, sizeof(*st));
}

void nr_gpu_quad(nr_gvtx q[6], float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1)
{
    static const int idx[6] = { 0, 1, 2, 1, 3, 2 };
    int i;
    memset(q, 0, sizeof(nr_gvtx) * 6);
    for (i = 0; i < 6; i++) {
        int c = idx[i];
        q[i].x = (c & 1) ? x1 : x0;
        q[i].y = (c & 2) ? y1 : y0;
        q[i].u = (c & 1) ? u1 : u0;
        q[i].v = (c & 2) ? v1 : v0;
        q[i].r = q[i].g = q[i].b = q[i].a = 255;
    }
}

static nr_gvtx *grow(nr_gpu_replay_state *st, int n)
{
    if (st->n + n > st->cap) {
        int nc = st->cap ? st->cap * 2 : 4096;
        nr_gvtx *p;
        while (nc < st->n + n) nc *= 2;
        p = (nr_gvtx *)realloc(st->v, (size_t)nc * sizeof(nr_gvtx));
        if (!p) return NULL;
        st->v = p;
        st->cap = nc;
    }
    st->n += n;
    return st->v + st->n - n;
}

/* the opaque texels of the batch first, then the blended ones */
static void flush_semi(nr_gpu_replay_state *st, const nr_gpu_ops *ops)
{
    if (st->n0 > 0) { ops->draw(ops->ctx, st->s0, st->n0, 0, st->semi_mode, st->scissor); st->draws++; }
    if (st->n1 > 0) { ops->draw(ops->ctx, st->s1, st->n1, 1, st->semi_mode, st->scissor); st->draws++; }
    st->n0 = st->n1 = st->members = 0;
}

static bool append(nr_gvtx **v, int *n, int *cap, const nr_gvtx *t, int k)
{
    if (*n + k > *cap) {
        int nc = *cap ? *cap * 2 : 1536;
        nr_gvtx *p = (nr_gvtx *)realloc(*v, (size_t)nc * sizeof(nr_gvtx));
        if (!p) return false;
        *v = p;
        *cap = nc;
    }
    memcpy(*v + *n, t, sizeof(nr_gvtx) * (size_t)k);
    *n += k;
    return true;
}

static float side(const float *a, const float *b, float x, float y) { return (b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0]); }

/* May two triangles cover the same pixel? Boxes, except for the two halves
 * of a quad: they share an edge and lie on its two sides. */
static bool may_overlap(const float a[6], const float b[6])
{
    float ax0 = a[0], ax1 = a[0], ay0 = a[1], ay1 = a[1], bx0 = b[0], bx1 = b[0], by0 = b[1], by1 = b[1];
    int i, j, sa[2] = { 0, 0 }, sb[2] = { 0, 0 }, n = 0;
    for (i = 1; i < 3; i++) {
        if (a[i * 2] < ax0) ax0 = a[i * 2];
        if (a[i * 2] > ax1) ax1 = a[i * 2];
        if (a[i * 2 + 1] < ay0) ay0 = a[i * 2 + 1];
        if (a[i * 2 + 1] > ay1) ay1 = a[i * 2 + 1];
        if (b[i * 2] < bx0) bx0 = b[i * 2];
        if (b[i * 2] > bx1) bx1 = b[i * 2];
        if (b[i * 2 + 1] < by0) by0 = b[i * 2 + 1];
        if (b[i * 2 + 1] > by1) by1 = b[i * 2 + 1];
    }
    if (ax1 < bx0 || bx1 < ax0 || ay1 < by0 || by1 < ay0) return false;
    for (i = 0; i < 3 && n < 2; i++)
        for (j = 0; j < 3; j++)
            if (a[i * 2] == b[j * 2] && a[i * 2 + 1] == b[j * 2 + 1]) { sa[n] = i; sb[n++] = j; break; }
    if (n == 2 && sa[0] != sa[1] && sb[0] != sb[1]) {
        const float *p = a + sa[0] * 2, *q = a + sa[1] * 2, *u = a + (3 - sa[0] - sa[1]) * 2, *v = b + (3 - sb[0] - sb[1]) * 2;
        if (side(p, q, u[0], u[1]) * side(p, q, v[0], v[1]) < 0.0f) return false;
    }
    return true;
}

static void flush(nr_gpu_replay_state *st, const nr_gpu_ops *ops)
{
    if (st->members) flush_semi(st, ops);
    if (st->n > 0) {
        ops->draw(ops->ctx, st->v, st->n, 0, 0, st->scissor);
        st->draws++;
    }
    st->n = 0;
}

static void mark(nr_gpu_replay_state *st, int x0, int y0, int x1, int y1)
{
    if (x1 > 1024 || y1 > 512) { x0 = 0; y0 = 0; x1 = 1024; y1 = 512; }
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (!st->dirty) { st->dx0 = x0; st->dy0 = y0; st->dx1 = x1; st->dy1 = y1; st->dirty = true; return; }
    if (x0 < st->dx0) st->dx0 = x0;
    if (y0 < st->dy0) st->dy0 = y0;
    if (x1 > st->dx1) st->dx1 = x1;
    if (y1 > st->dy1) st->dy1 = y1;
}

static bool hits(const nr_gpu_replay_state *st, int x0, int y0, int x1, int y1)
{
    if (!st->dirty) return false;
    if (x1 > 1024 || y1 > 512) return true;
    return x0 < st->dx1 && x1 > st->dx0 && y0 < st->dy1 && y1 > st->dy0;
}

static void refresh(nr_gpu_replay_state *st, const nr_gpu_ops *ops)
{
    flush(st, ops);
    if (st->dirty) {
        ops->refresh(ops->ctx, st->dx0, st->dy0, st->dx1, st->dy1);
        st->refreshes++;
    }
    st->dirty = false;
}

static void fill_common(nr_gvtx *o, const nr_rcmd *c, const nr_gfx_settings *s, bool hires)
{
    u32 fl = 0;
    bool sprite = (c->flags & RF_SPRITE) != 0;
    if (c->flags & RF_TEXTURED) fl |= GV_TEXTURED;
    if (c->flags & RF_RAW) fl |= GV_RAW;
    if (c->flags & RF_SEMI) fl |= GV_SEMI;
    if ((c->flags & RF_DITHER) && s->dithering && !s->true_color) fl |= GV_DITHER;
    if (sprite) fl |= GV_SPRITE;
    if (c->flags & RF_TEXTURED) {
        const int filter = sprite ? s->sprite_filter : s->texture_filter;
        if (filter != GFX_FILTER_NEAREST) fl |= GV_FILTER;
        if (filter == GFX_FILTER_EDGES) fl |= GV_EDGES;
    }
    if (c->flags & RF_SET_MASK) fl |= GV_SETMASK;
    if (c->flags & RF_CHECK_MASK) fl |= GV_CHECKMASK;
    o->tpx = c->tp_x; o->tpy = c->tp_y; o->clx = c->clut_x; o->cly = c->clut_y;
    o->mode = c->tp_mode;
    o->flags = (float)fl;
    o->pad1 = 0.0f;
    o->umin = c->uv_min_u; o->vmin = c->uv_min_v; o->umax = c->uv_max_u; o->vmax = c->uv_max_v;
    /* Above 1x a polygon also covers the fractional area next to its right
     * and bottom edges, which the console never draws; its texture
     * coordinate there reaches the vertex maximum (one texel outside the
     * picture, e.g. the seam between the two halves of a 320-pixel
     * background). Clamp to max - 1 as the console's last pixel does. */
    if (hires && !sprite) {
        if (o->umax > o->umin) o->umax -= 1;
        if (o->vmax > o->vmin) o->vmax -= 1;
    }
    o->twmx = (float)((c->texwin & 0x1F) * 8);
    o->twmy = (float)(((c->texwin >> 5) & 0x1F) * 8);
    o->twox = (float)(((c->texwin >> 10) & 0x1F) * 8);
    o->twoy = (float)(((c->texwin >> 15) & 0x1F) * 8);
    if (c->rep) {
        /* replaced texture (texrep.h): mode 3, the page rectangle it covers
         * in the clamp fields and its place in the atlas in the window ones */
        nr_texrep_image im;
        if (nr_texrep_image_get(c->rep, &im)) {
            o->mode = 3;
            o->umin = c->rep_u0; o->vmin = c->rep_v0; o->umax = c->rep_w; o->vmax = c->rep_h;
            o->twmx = (float)im.ax; o->twmy = (float)im.ay; o->twox = (float)im.w; o->twoy = (float)im.h;
        }
    }
}

static void set_vtx(nr_gvtx *o, const nr_rvtx *v, const nr_rvtx *flat, bool gouraud, int sx, int sy, float jx, float jy, const nr_rcmd *c, bool precise)
{
    /* The console samples polygons at integer coordinates (pixel n is the
     * point n) while D3D samples at pixel centres: shift polygons by half a
     * console pixel so 1x output matches the console. Sprites are already
     * expressed as pixel-edge rectangles. */
    float off = (c->flags & RF_SPRITE) ? 0.0f : 0.5f;
    o->x = ((precise ? v->fx : (float)v->x) + off + jx) * (float)sx;
    o->y = ((precise ? v->fy : (float)v->y) + off + jy) * (float)sy;
    o->r = (float)(gouraud ? v->r : flat->r);
    o->g = (float)(gouraud ? v->g : flat->g);
    o->b = (float)(gouraud ? v->b : flat->b);
    o->a = 255;
    o->u = v->u;
    o->v = v->v;
    o->pad0 = precise && c->v[0].fw > 0.0f && c->v[1].fw > 0.0f && c->v[2].fw > 0.0f ? v->fw : 1.0f;   /* w: perspective-correct interpolation */
    (void)c;
}

void nr_gpu_triangle(const nr_rcmd *c, const nr_gfx_settings *s, int sx, int sy, float jx, float jy, nr_gvtx tri[3])
{
    bool gour = (c->flags & RF_GOURAUD) != 0;
    int i;
    for (i = 0; i < 3; i++) {
        fill_common(&tri[i], c, s, sx > 1 || sy > 1);
        set_vtx(&tri[i], &c->v[i], &c->v[0], gour, sx, sy, jx, jy, c, (c->flags & RF_PRECISE) != 0);
    }
}

void nr_gpu_xtriangle(const nr_rlist *l, const nr_xtri *x, const nr_gfx_settings *s, int sx, int sy, float jx, float jy, nr_gvtx tri[3])
{
    const nr_scene_view *v = &l->view[x->view];
    int i;
    fill_common(&tri[0], &l->xt[x->tex], s, true);
    tri[2] = tri[1] = tri[0];
    for (i = 0; i < 3; i++) {
        const nr_xvtx *q = &x->v[i];
        nr_gvtx *o = &tri[i];
        o->x = (v->centre[0] + q->p[0] * v->focal[0] / q->p[2] + 0.5f + jx) * (float)sx;
        o->y = (v->centre[1] + q->p[1] * v->focal[1] / q->p[2] + 0.5f + jy) * (float)sy;
        o->r = q->c[0]; o->g = q->c[1]; o->b = q->c[2]; o->a = 255.0f;
        o->u = q->uv[0]; o->v = q->uv[1];
        o->pad0 = q->p[2];
        o->pad1 = NR_GV_NEAR / x->pull;
    }
}

int nr_gpu_primitive(const nr_rcmd *c, const nr_gfx_settings *s, int sx, int sy, float jx, float jy, nr_gvtx tri[6])
{
    int i;
    bool gour = (c->flags & RF_GOURAUD) != 0;
    if (c->type == R_TRI) {
        nr_gpu_triangle(c, s, sx, sy, jx, jy, tri);
        return 3;
    } else {
        /* line: a quad one console pixel thick along the minor axis */
        const nr_rvtx *a = &c->v[0], *b = &c->v[1];
        float ax = a->x, ay = a->y, bx = b->x, by = b->y;
        bool xm = (bx - ax) * (bx - ax) >= (by - ay) * (by - ay);
        float ex = xm ? (bx >= ax ? 1.0f : -1.0f) : 0, ey = xm ? 0 : (by >= ay ? 1.0f : -1.0f);
        float px[4], py[4];
        const nr_rvtx *src[4] = { a, b, b, a };
        static const int idx[6] = { 0, 1, 2, 0, 2, 3 };
        if (ex < 0) ax += 1;
        if (ey < 0) ay += 1;
        if (ex > 0) bx += 1;
        if (ey > 0) by += 1;
        px[0] = ax; py[0] = ay; px[1] = bx; py[1] = by;
        px[2] = bx + (xm ? 0 : 1); py[2] = by + (xm ? 1 : 0);
        px[3] = ax + (xm ? 0 : 1); py[3] = ay + (xm ? 1 : 0);
        for (i = 0; i < 6; i++) {
            int k = idx[i];
            fill_common(&tri[i], c, s, sx > 1 || sy > 1);
            tri[i].x = (px[k] + jx) * (float)sx;
            tri[i].y = (py[k] + jy) * (float)sy;
            tri[i].r = (float)(gour ? src[k]->r : a->r);
            tri[i].g = (float)(gour ? src[k]->g : a->g);
            tri[i].b = (float)(gour ? src[k]->b : a->b);
            tri[i].a = 255;
            tri[i].pad0 = 1.0f;
        }
        return 6;
    }
}

static void emit_prim(nr_gpu_replay_state *st, const nr_rcmd *c, const nr_gfx_settings *s, int sx, int sy, const nr_gpu_ops *ops)
{
    int sc[4];
    nr_gvtx tri[6];
    int nv;
    sc[0] = c->clip_x1 * sx; sc[1] = c->clip_y1 * sy;
    sc[2] = (c->clip_x2 + 1) * sx; sc[3] = (c->clip_y2 + 1) * sy;
    if (sc[0] >= sc[2] || sc[1] >= sc[3]) return;
    nv = nr_gpu_primitive(c, s, sx, sy, st->jx, st->jy, tri);
    if ((st->n > 0 || st->members) && memcmp(sc, st->scissor, sizeof(sc)) != 0) flush(st, ops);
    memcpy(st->scissor, sc, sizeof(sc));
    if (c->flags & RF_SEMI) {
        /* Opaque texels first, then the semi-transparent ones with blending.
         * Primitives of the same mode are drawn together when the result is
         * the same: the opaque texels of a later one must not come before
         * the blending of an earlier one on the same pixel. */
        bool tex = (c->flags & RF_TEXTURED) != 0, alone = c->type != R_TRI || (c->flags & (RF_SET_MASK | RF_CHECK_MASK)) != 0;
        float p[6];
        int i;
        if (st->n > 0) flush(st, ops);
        for (i = 0; i < 3; i++) { p[i * 2] = tri[i].x; p[i * 2 + 1] = tri[i].y; }
        if (st->members) {
            bool join = !alone && st->members < NR_REPLAY_SEMI && st->semi_mode == c->semi_mode;
            for (i = st->members - 1; i >= 0 && join && tex; i--) if (may_overlap(st->tri_of[i], p)) join = false;
            if (!join) flush_semi(st, ops);
        }
        st->semi_mode = c->semi_mode;
        if (alone || (tex && !append(&st->s0, &st->n0, &st->cap0, tri, nv)) || !append(&st->s1, &st->n1, &st->cap1, tri, nv)) {
            st->n0 = st->n1 = 0;
            if (tex) ops->draw(ops->ctx, tri, nv, 0, c->semi_mode, sc);
            ops->draw(ops->ctx, tri, nv, 1, c->semi_mode, sc);
            st->draws += tex ? 2 : 1;
        } else {
            memcpy(st->tri_of[st->members], p, sizeof(p));
            st->members++;
        }
    } else {
        nr_gvtx *o;
        if (st->members) flush_semi(st, ops);
        o = grow(st, nv);
        if (o) memcpy(o, tri, sizeof(nr_gvtx) * (size_t)nv);
    }
}

/* nothing of it falls into the drawing area (with a margin for the precise
 * positions, the pixel-centre rule and the jitter) */
static bool outside(const nr_rcmd *c)
{
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    int i, n = c->type == R_TRI ? 3 : 2;
    for (i = 0; i < n; i++) {
        const nr_rvtx *v = &c->v[i];
        float ax = (float)v->x, ay = (float)v->y, bx = ax, by = ay;
        if (c->flags & RF_PRECISE) { bx = v->fx; by = v->fy; }
        if (ax < x0) x0 = ax;
        if (bx < x0) x0 = bx;
        if (ax > x1) x1 = ax;
        if (bx > x1) x1 = bx;
        if (ay < y0) y0 = ay;
        if (by < y0) y0 = by;
        if (ay > y1) y1 = ay;
        if (by > y1) y1 = by;
    }
    return x1 + 2.0f < (float)c->clip_x1 || x0 - 2.0f > (float)c->clip_x2 || y1 + 2.0f < (float)c->clip_y1 || y0 - 2.0f > (float)c->clip_y2;
}

static void prim_bounds(const nr_rcmd *c, int *x0, int *y0, int *x1, int *y1)
{
    int i, n = c->type == R_TRI ? 3 : 2;
    *x0 = 1024; *y0 = 512; *x1 = 0; *y1 = 0;
    for (i = 0; i < n; i++) {
        if (c->v[i].x < *x0) *x0 = c->v[i].x;
        if (c->v[i].y < *y0) *y0 = c->v[i].y;
        if (c->v[i].x + 1 > *x1) *x1 = c->v[i].x + 1;
        if (c->v[i].y + 1 > *y1) *y1 = c->v[i].y + 1;
    }
    if (*x0 < c->clip_x1) *x0 = c->clip_x1;
    if (*y0 < c->clip_y1) *y0 = c->clip_y1;
    if (*x1 > c->clip_x2 + 1) *x1 = c->clip_x2 + 1;
    if (*y1 > c->clip_y2 + 1) *y1 = c->clip_y2 + 1;
}

static u32 *tmp_buf(nr_gpu_replay_state *st, size_t n)
{
    if (n > st->tmp_cap) {
        u32 *p = (u32 *)realloc(st->tmp, n * 4);
        if (!p) return NULL;
        st->tmp = p;
        st->tmp_cap = n;
    }
    return st->tmp;
}

void nr_gpu_replay(nr_gpu_replay_state *st, const nr_rlist *l, const nr_gfx_settings *s, int sx, int sy, const nr_gpu_ops *ops)
{
    nr_gpu_replay_part(st, l, 0, l->n, s, sx, sy, ops);
}

void nr_gpu_replay_part(nr_gpu_replay_state *st, const nr_rlist *l, u32 from, u32 to, const nr_gfx_settings *s, int sx, int sy, const nr_gpu_ops *ops)
{
    u32 i;
    st->n = 0;
    for (i = from; i < to && i < l->n; i++) {
        const nr_rcmd *c = &l->cmd[i];
        switch (c->type) {
        case R_TRI:
        case R_LINE: {
            int x0, y0, x1, y1;
            if (outside(c)) { st->culled++; break; }
            if ((c->flags & RF_TEXTURED) && st->dirty) {
                int tw = c->tp_mode == 0 ? 64 : c->tp_mode == 1 ? 128 : 256;
                if (hits(st, c->tp_x, c->tp_y, c->tp_x + tw, c->tp_y + 256) ||
                    (c->tp_mode < 2 && hits(st, c->clut_x, c->clut_y, c->clut_x + (c->tp_mode ? 256 : 16), c->clut_y + 1)))
                    refresh(st, ops);
            }
            prim_bounds(c, &x0, &y0, &x1, &y1);
            /* the mask bit check reads the destination from the read copy,
             * earlier primitives of the batch included */
            if ((c->flags & RF_CHECK_MASK) && x0 < x1 && y0 < y1 && hits(st, x0, y0, x1, y1)) refresh(st, ops);
            emit_prim(st, c, s, sx, sy, ops);
            if (x0 < x1 && y0 < y1) mark(st, x0, y0, x1, y1);
            break;
        }
        case R_UPLOAD: {
            u32 *t = tmp_buf(st, (size_t)c->w * c->h), k;
            flush(st, ops);
            if (!t) break;
            for (k = 0; k < (u32)c->w * c->h; k++) t[k] = nr_expand15(l->data[c->data + k]);
            ops->upload(ops->ctx, c->x, c->y, c->w, c->h, t);
            mark(st, c->x, c->y, c->x + c->w, c->y + c->h);
            break;
        }
        case R_FILL: {
            u32 e = nr_expand15((u16)c->color);
            float col[4];
            flush(st, ops);
            col[0] = (float)(e & 0xFF) / 255.0f; col[1] = (float)((e >> 8) & 0xFF) / 255.0f;
            col[2] = (float)((e >> 16) & 0xFF) / 255.0f; col[3] = 0;
            ops->fill(ops->ctx, c->x, c->y, c->w, c->h, col);
            mark(st, c->x, c->y, c->x + c->w, c->y + c->h);
            break;
        }
        case R_COPY:
            flush(st, ops);
            if (hits(st, c->sx, c->sy, c->sx + c->w, c->sy + c->h) ||
                ((c->flags & RF_CHECK_MASK) && hits(st, c->x, c->y, c->x + c->w, c->y + c->h)))
                refresh(st, ops);
            ops->copy(ops->ctx, c->sx, c->sy, c->x, c->y, c->w, c->h,
                      ((c->flags & RF_SET_MASK) ? GC_SETMASK : 0) | ((c->flags & RF_CHECK_MASK) ? GC_CHECKMASK : 0));
            mark(st, c->x, c->y, c->x + c->w, c->y + c->h);
            break;
        default: break;
        }
    }
    flush(st, ops);
}

void nr_gpu_sync(nr_gpu_replay_state *st, const u16 *vram, const nr_gpu_ops *ops)
{
    u32 *t = tmp_buf(st, 1024 * 512), k;
    if (!t) return;
    for (k = 0; k < 1024 * 512; k++) t[k] = nr_expand15(vram[k]);
    ops->upload(ops->ctx, 0, 0, 1024, 512, t);
    st->dirty = true;
    st->dx0 = 0; st->dy0 = 0; st->dx1 = 1024; st->dy1 = 512;
    refresh(st, ops);
}
