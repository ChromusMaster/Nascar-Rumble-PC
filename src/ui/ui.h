/* In-game overlay: short on-screen messages, the optional FPS counter and
 * the dialogs: closing the engine (Esc), saving the state of the game before
 * that, and opening the last state when the program starts. All settings are
 * chosen in the launcher (nrlauncher), not while the game runs.
 * Platform independent: the frontend feeds abstract keys and the mouse, and
 * composites the RGBA canvas over the picture. The dialogs are written in the
 * language of the launcher, with its texts (l10n.h) and fonts (ltext.h). */
#ifndef NR_UI_H
#define NR_UI_H

#include "font.h"

typedef enum { UI_KEY_NONE = 0, UI_KEY_UP, UI_KEY_DOWN, UI_KEY_LEFT, UI_KEY_RIGHT, UI_KEY_ACCEPT, UI_KEY_BACK } nr_ui_key;

typedef enum {
    UI_DIALOG_NONE = 0,
    UI_DIALOG_QUIT,           /* close the engine? */
    UI_DIALOG_SAVE,           /* save the state before that? */
    UI_DIALOG_OPEN            /* open the last state? */
} nr_ui_dialog;

typedef enum {
    UI_ANSWER_NONE = 0,
    UI_ANSWER_YES, UI_ANSWER_NO,                                     /* QUIT and OPEN */
    UI_ANSWER_SAVE_CLOSE, UI_ANSWER_SAVE_STAY, UI_ANSWER_DISCARD,    /* SAVE */
    UI_ANSWER_BACK,                                                  /* SAVE: back to the game */
    UI_ANSWER_PREV, UI_ANSWER_NEXT                                   /* SAVE and OPEN: another state; the dialog stays */
} nr_ui_answer;

#define NR_UI_ROWS 4

typedef struct { int x, y, w, h; } nr_ui_box;

typedef struct {
    nr_canvas cv;
    struct { char text[160]; u32 until; bool plain; } msg[4];
    int nmsg;
    bool show_fps;
    bool show_telemetry;      /* F10: speed and lap read from the game (app/gamestate.h) */
    char telemetry[2][48];    /* lines filled by the frontend */
    float fps;                /* measured game frames per second */
    float vps;                /* presented frames per second */
    int gpu_limit;            /* percent; 0 = none */
    float gpu_use;            /* percent of what the graphics card can do, with a limit */
    char upscaler[260];       /* second line of the counter: the upscaler and its sizes; empty = none */
    nr_ui_dialog dialog;
    int sel;                  /* line the cursor is on; the first one when a dialog opens */
    /* SAVE and OPEN: the state it is about, filled by the frontend */
    char state[96];           /* "Slot 1 - 2027-01-01 15:04" */
    const u32 *pic;           /* its picture, NULL = none */
    int pic_w, pic_h;
    bool pic_wide;            /* shown as 16:9 */
    bool more;                /* there are others to choose */
    nr_ui_box row[NR_UI_ROWS], prev, next;    /* places of the last picture, in canvas pixels */
    bool text_ready;
} nr_ui;

void nr_ui_init(nr_ui *u);
void nr_ui_free(nr_ui *u);
void nr_ui_message(nr_ui *u, u32 now_ms, const char *fmt, ...);
/* opens a dialog with its first answer selected */
void nr_ui_open(nr_ui *u, nr_ui_dialog d);
/* key for the open dialog; any answer but PREV and NEXT closes it */
nr_ui_answer nr_ui_dialog_key(nr_ui *u, nr_ui_key k);
/* mouse over the window (0..1 in both directions); click: the left button went down */
nr_ui_answer nr_ui_dialog_mouse(nr_ui *u, float x, float y, bool click);
/* redraws the canvas for the window size; returns false when nothing is visible */
bool nr_ui_render(nr_ui *u, int win_w, int win_h, u32 now_ms);

#endif
