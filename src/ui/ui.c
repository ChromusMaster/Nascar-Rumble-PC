#include "ui.h"
#include "../launcher/l10n.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

void nr_ui_init(nr_ui *u) { memset(u, 0, sizeof(*u)); }

void nr_ui_free(nr_ui *u)
{
    nr_canvas_free(&u->cv);
    if (u->text_ready) lt_shutdown();
    u->text_ready = false;
}

/* the fonts are loaded when a text needs them for the first time */
static void text_ready(nr_ui *u)
{
    if (u->text_ready) return;
    u->text_ready = true;
    lt_init();
    if (!lt_set_script(l10n_get(l10n_current())->script)) l10n_set(0);   /* no font for that script: English */
}

/* inside the 8x8 font */
static bool plain(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    for (; *p; p++) if (*p > 0xC3) return false;
    return true;
}

void nr_ui_message(nr_ui *u, u32 now, const char *fmt, ...)
{
    va_list ap;
    int i;
    if (u->nmsg == 4) {
        for (i = 1; i < 4; i++) u->msg[i - 1] = u->msg[i];
        u->nmsg = 3;
    }
    va_start(ap, fmt);
    vsnprintf(u->msg[u->nmsg].text, sizeof(u->msg[0].text), fmt, ap);
    va_end(ap);
    u->msg[u->nmsg].plain = plain(u->msg[u->nmsg].text);
    u->msg[u->nmsg].until = now + 2500;
    u->nmsg++;
}

/* ------------------------------------------------------------ dialogs */

static int rows(const nr_ui *u) { return u->dialog == UI_DIALOG_SAVE ? 4 : u->dialog == UI_DIALOG_NONE ? 0 : 2; }

static const char *row_text(const nr_ui *u, int i)
{
    static const int save[NR_UI_ROWS] = { S_STATE_SAVE_CLOSE, S_STATE_SAVE_STAY, S_STATE_DISCARD, S_STATE_BACK };
    return T(u->dialog == UI_DIALOG_SAVE ? save[i] : i == 0 ? S_YES : S_NO);
}

void nr_ui_open(nr_ui *u, nr_ui_dialog d)
{
    u->dialog = d;
    u->sel = 0;
    memset(u->row, 0, sizeof(u->row));
    memset(&u->prev, 0, sizeof(u->prev));
    memset(&u->next, 0, sizeof(u->next));
}

static nr_ui_answer choose(nr_ui *u, int i)
{
    static const nr_ui_answer save[NR_UI_ROWS] = { UI_ANSWER_SAVE_CLOSE, UI_ANSWER_SAVE_STAY, UI_ANSWER_DISCARD, UI_ANSWER_BACK };
    nr_ui_answer a = u->dialog == UI_DIALOG_SAVE ? save[i] : i == 0 ? UI_ANSWER_YES : UI_ANSWER_NO;
    u->dialog = UI_DIALOG_NONE;
    return a;
}

nr_ui_answer nr_ui_dialog_key(nr_ui *u, nr_ui_key k)
{
    const int n = rows(u);
    if (!n) return UI_ANSWER_NONE;
    /* the two answers of QUIT stand side by side */
    if (u->dialog == UI_DIALOG_QUIT) { if (k == UI_KEY_LEFT) k = UI_KEY_UP; else if (k == UI_KEY_RIGHT) k = UI_KEY_DOWN; }
    switch (k) {
    case UI_KEY_UP: if (u->sel > 0) u->sel--; return UI_ANSWER_NONE;
    case UI_KEY_DOWN: if (u->sel < n - 1) u->sel++; return UI_ANSWER_NONE;
    case UI_KEY_LEFT: return u->more ? UI_ANSWER_PREV : UI_ANSWER_NONE;
    case UI_KEY_RIGHT: return u->more ? UI_ANSWER_NEXT : UI_ANSWER_NONE;
    case UI_KEY_ACCEPT: return choose(u, u->sel);
    case UI_KEY_BACK: return choose(u, n - 1);      /* Esc again / controller B: keep playing; without a state */
    default: return UI_ANSWER_NONE;
    }
}

static bool inside(const nr_ui_box *b, int x, int y) { return b->w > 0 && x >= b->x && x < b->x + b->w && y >= b->y && y < b->y + b->h; }

nr_ui_answer nr_ui_dialog_mouse(nr_ui *u, float fx, float fy, bool click)
{
    const int n = rows(u), x = (int)(fx * (float)u->cv.w), y = (int)(fy * (float)u->cv.h);
    int i;
    for (i = 0; i < n; i++)
        if (inside(&u->row[i], x, y)) {
            u->sel = i;
            return click ? choose(u, i) : UI_ANSWER_NONE;
        }
    if (n && click && u->more) {
        if (inside(&u->prev, x, y)) return UI_ANSWER_PREV;
        if (inside(&u->next, x, y)) return UI_ANSWER_NEXT;
    }
    return UI_ANSWER_NONE;
}

#define COL_TEXT 0xFFFFFFFFu
#define COL_SEL 0xFF40D0FFu
#define COL_DIM 0xFFA0A0A0u
#define COL_PANEL 0xF0201810u
#define COL_ROW 0xFF503820u
#define COL_BORDER 0xFF40D0FFu
#define COL_SHADE 0x80000000u

static int text(nr_ui *u, int x, int y, int px, u32 col, const char *s)
{
    lt_surface t;
    t.px = u->cv.px; t.w = u->cv.w; t.h = u->cv.h;
    return lt_draw(&t, x, y, px, col, s);
}

/* the biggest size up to px at which s is not wider than w */
static int fit(const char *s, int px, int w)
{
    while (px > 9 && lt_width(px, s) > w) px--;
    return px;
}

static void draw_picture(nr_ui *u, int x, int y, int w, int h)
{
    int i, j;
    nr_canvas_rect(&u->cv, x - 1, y - 1, w + 2, h + 2, COL_DIM);
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            if (x + i >= 0 && x + i < u->cv.w && y + j >= 0 && y + j < u->cv.h)
                u->cv.px[(size_t)(y + j) * (size_t)u->cv.w + (size_t)(x + i)] = u->pic[(size_t)(j * u->pic_h / h) * (size_t)u->pic_w + (size_t)(i * u->pic_w / w)];
}

/* px is the size of the letters; everything else follows from it. Returns
 * the height; draws only when `draw` */
static int dialog(nr_ui *u, int cw, int ch, int px, bool draw)
{
    const int n = rows(u), pad = px, lh = lt_line_height(px), rh = lh + px * 2 / 3, small = px * 4 / 5;
    const bool state = u->dialog == UI_DIALOG_SAVE || u->dialog == UI_DIALOG_OPEN, side = u->dialog == UI_DIALOG_QUIT;
    const char *title = T(u->dialog == UI_DIALOG_QUIT ? S_QUIT_ASK : u->dialog == UI_DIALOG_SAVE ? S_STATE_SAVE_ASK : S_STATE_OPEN_ASK);
    const char *note = u->dialog == UI_DIALOG_SAVE ? T(S_STATE_NOTE) : NULL;
    const int ph = state && u->pic ? px * 8 : 0, pw = ph * (u->pic_wide ? 16 : 4) / (u->pic_wide ? 9 : 3);
    int w = lt_width(px, title), h, x, y, i, inner, k;
    for (i = 0; i < n; i++) { k = lt_width(px, row_text(u, i)) + px * 2; if (side) k = (k + pad) * 2; if (k > w) w = k; }
    if (state) { k = lt_width(px, u->state) + px * 4; if (k > w) w = k; if (pw > w) w = pw; }
    if (note) { k = lt_width(small, note); if (k > w) w = k; }
    if (w > cw - 2 * pad - 4) w = cw - 2 * pad - 4;
    inner = w;
    h = pad + lh + pad / 2 + (ph ? ph + pad / 2 : 0) + (state ? lh + pad / 2 : 0) + (side ? rh : rh * n) + (note ? pad / 2 + lt_line_height(small) : 0) + pad / 2;
    if (!draw) return h;
    x = (cw - inner) / 2;
    y = (ch - h) / 2;
    nr_canvas_rect(&u->cv, 0, 0, cw, ch, COL_SHADE);               /* dim the paused game */
    nr_canvas_rect(&u->cv, x - pad - 2, y - 2, inner + 2 * pad + 4, h + 4, COL_BORDER);
    nr_canvas_rect(&u->cv, x - pad, y, inner + 2 * pad, h, COL_PANEL);
    y += pad;
    k = fit(title, px, inner);
    text(u, x + (inner - lt_width(k, title)) / 2, y, k, COL_TEXT, title);
    y += lh + pad / 2;
    if (ph) { draw_picture(u, x + (inner - pw) / 2, y, pw, ph); y += ph + pad / 2; }
    if (state) {
        k = fit(u->state, px, inner - px * 4);
        text(u, x + (inner - lt_width(k, u->state)) / 2, y, k, COL_SEL, u->state);
        if (u->more) {
            u->prev.x = x; u->prev.y = y - pad / 4; u->prev.w = px * 2; u->prev.h = lh + pad / 2;
            u->next = u->prev;
            u->next.x = x + inner - px * 2;
            text(u, u->prev.x + (px * 2 - lt_width(px, "<")) / 2, y, px, COL_TEXT, "<");
            text(u, u->next.x + (px * 2 - lt_width(px, ">")) / 2, y, px, COL_TEXT, ">");
        }
        y += lh + pad / 2;
    }
    for (i = 0; i < n; i++) {
        nr_ui_box *b = &u->row[i];
        const char *s = row_text(u, i);
        b->w = side ? (inner - pad) / 2 : inner; b->h = rh;
        b->x = side && i ? x + inner - b->w : x; b->y = side ? y : y + i * rh;
        if (u->sel == i) nr_canvas_rect(&u->cv, b->x, b->y, b->w, b->h, COL_ROW);
        k = fit(s, px, b->w - px * 2);
        /* the arrow marks the answer Enter gives */
        if (u->sel == i) text(u, b->x + px / 3, b->y + px / 3, px, COL_SEL, ">");
        text(u, b->x + (b->w - lt_width(k, s)) / 2, b->y + px / 3, k, u->sel == i ? COL_SEL : COL_TEXT, s);
    }
    y += (side ? rh : rh * n) + pad / 2;
    if (note) { k = fit(note, small, inner); text(u, x + (inner - lt_width(k, note)) / 2, y, k, COL_DIM, note); }
    return h;
}

bool nr_ui_render(nr_ui *u, int win_w, int win_h, u32 now)
{
    int cw = win_w / 2, ch = win_h / 2, i, s = 1;
    bool any = false, fine = u->dialog != UI_DIALOG_NONE;
    char buf[200];
    for (i = 0; i < u->nmsg;) {
        if ((int)(u->msg[i].until - now) <= 0) { memmove(&u->msg[i], &u->msg[i + 1], sizeof(u->msg[0]) * (size_t)(u->nmsg - i - 1)); u->nmsg--; }
        else { fine = fine || !u->msg[i].plain; i++; }
    }
    if (cw < 320) cw = win_w < 320 ? win_w : 320;
    if (ch < 240) ch = win_h < 240 ? win_h : 240;
    /* the letters of the dialogs need every pixel of the window; the rest stays as large as it is */
    if (fine && win_w >= 320 && win_h >= 240) { s = cw == win_w / 2 && ch == win_h / 2 ? 2 : 1; cw = win_w; ch = win_h; }
    if (cw <= 0 || ch <= 0) return false;
    if (!nr_canvas_resize(&u->cv, cw, ch)) return false;
    nr_canvas_clear(&u->cv);
    if (fine) text_ready(u);
    if (u->show_fps) {
        int n = snprintf(buf, sizeof(buf), "%.0f game fps / %.0f shown", (double)u->fps, (double)u->vps);
        if (u->gpu_limit && n > 0 && n < (int)sizeof(buf)) snprintf(buf + n, sizeof(buf) - (size_t)n, " / card %.0f of %d%%", (double)u->gpu_use, u->gpu_limit);
        nr_canvas_text(&u->cv, 4 * s, 4 * s, s, 0xFF80FF80u, buf);
        if (u->upscaler[0]) nr_canvas_text(&u->cv, 4 * s, 14 * s, s, 0xFF80FF80u, u->upscaler);
        any = true;
    }
    if (u->show_telemetry) {
        int k, y = u->show_fps ? (u->upscaler[0] ? 24 : 14) : 4;
        for (k = 0; k < 2; k++) {
            if (!u->telemetry[k][0]) continue;
            nr_canvas_text(&u->cv, 4 * s, y * s, s, 0xFF80E0FFu, u->telemetry[k]);
            y += 10;
            any = true;
        }
    }
    for (i = 0; i < u->nmsg; i++) {
        const int y = ch - (12 + (u->nmsg - 1 - i) * 10) * s;
        if (u->msg[i].plain) nr_canvas_text(&u->cv, 4 * s, y, s, 0xFFFFFFC0u, u->msg[i].text);
        else {
            const int w = lt_width(9 * s, u->msg[i].text);
            nr_canvas_rect(&u->cv, 2 * s, y - s, w + 4 * s, 10 * s, 0xA0000000u);
            text(u, 4 * s, y - s, 9 * s, 0xFFFFFFC0u, u->msg[i].text);
        }
        any = true;
    }
    if (u->dialog != UI_DIALOG_NONE) {
        int px = ch / 24;
        if (px > 34) px = 34;
        while (px > 9 && dialog(u, cw, ch, px, false) > ch - 8) px--;
        dialog(u, cw, ch, px, true);
        any = true;
    }
    return any;
}
