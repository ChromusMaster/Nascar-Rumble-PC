#include "play.h"
#include <string.h>

#define MENU_RECORD  0x800AF950u
#define MENU_LINE    8u                                      /* the line of the menu the cursor is on */
#define SAVE_ANSWER  0x800B8D1Au                             /* 0 No, 1 Yes */
#define CARD_STATUS  0x800B8D25u                             /* of the screen of the card; 3: write over the file? */
#define VARIABLES    0x800AF744u                             /* +0x14: laps of the race */
#define RESULTS      0x800B7068u                             /* 24 bytes per racer */
#define GRID         0x800B0E40u                             /* count, then 8 bytes per racer */
#define RACER_POINT  0x318u                                  /* s16: point of the centre line the car is at */
#define RACER_DRIVEN 0x324u                                  /* points driven in this lap */
#define RACER_DONE   0x330u                                  /* time of the finish, 0 before it */
#define CLOCK_SECOND 300u                                    /* the clock of the race: 300 per second, 900 at the start */
#define CLOCK_START  900u
#define TAP          5                                       /* fields a button is held */
#define PAUSE        14                                      /* and let go */

static u8 r8(const nr_app *a, u32 addr) { return psx_ram_r8(a->p, addr); }
static bool in_ram(u32 v) { return v >= 0x80010000u && v < 0x80200000u; }

int play_screen(const nr_app *a)
{
    u32 rec = psx_ram_r32(a->p, MENU_RECORD);
    int s;
    if (!in_ram(rec) || play_in_race(a)) return SCREEN_NONE;
    s = (s16)psx_ram_r16(a->p, rec);                         /* the record is something else's while the game loads */
    return s >= SCREEN_MAIN && s <= SCREEN_START && s % 100 == 0 ? s : SCREEN_NONE;
}

bool play_in_race(const nr_app *a)
{
    nr_gamestate gs;
    return nr_gamestate_read(a->p, 0, &gs) && gs.in_race;
}

static void hold(nr_app *a, u16 one, u16 two)
{
    a->pad_pressed[0] = one;
    a->pad_pressed[1] = two;
}

void play_run(nr_app *a, int fields) { while (fields-- > 0 && !a->p->halted) nr_app_frame(a); }

static void tap(nr_app *a, u16 one, u16 two)
{
    hold(a, one, two);
    play_run(a, TAP);
    hold(a, 0, 0);
    play_run(a, PAUSE);
}

void play_press(nr_app *a, u16 buttons, int times) { while (times-- > 0) tap(a, buttons, 0); }

/* a confirmation: each player gives his own where the game waits for both */
static void confirm(nr_app *a)
{
    /* the awards of player 2 wait for his controller, with one player set in the memory */
    int s = play_screen(a);
    bool two = a->opt.pad2 && (r8(a, PLAY_PLAYERS) == 2 || s == SCREEN_CEREMONY);
    tap(a, PLAY_CROSS, 0);
    if (two && play_screen(a) == s) tap(a, 0, PLAY_CROSS);
}

/* The question whether to save lies over the last screen before the main menu; what marked the need
 * for it holds the screen that comes next. The one whether to write over the file is on the screen of
 * the card. Both offer No first. */
static bool save_question(const nr_app *a)
{
    return play_screen(a) == SCREEN_CARD ? r8(a, CARD_STATUS) == 3 : r8(a, PLAY_SAVE_ASKED) > 1;
}

bool play_wait_screen(nr_app *a, int screen, int fields)
{
    int still = 0;
    while (fields-- > 0 && !a->p->halted) {
        still = play_screen(a) == screen ? still + 1 : 0;
        if (still >= 30) return true;
        nr_app_frame(a);
    }
    return false;
}

bool play_boot(nr_app *a)
{
    int k;
    for (k = 0; k < 120 && play_screen(a) != SCREEN_MAIN && !a->p->halted; k++) play_run(a, 60);
    return play_wait_screen(a, SCREEN_MAIN, 600);
}

bool play_line(nr_app *a, int line)
{
    u32 at = psx_ram_r32(a->p, MENU_RECORD) + MENU_LINE;
    int k;
    for (k = 0; k < 10 && r8(a, at) != line; k++) play_press(a, r8(a, at) < line ? PLAY_DOWN : PLAY_UP, 1);
    return r8(a, at) == line;
}

static bool set_class(nr_app *a, int racing_class)
{
    int k;
    if (r8(a, PLAY_CLASS) == racing_class) return true;
    if (!play_line(a, 2)) return false;
    for (k = 0; k < CLASS_COUNT && r8(a, PLAY_CLASS) != racing_class; k++) play_press(a, PLAY_RIGHT, 1);
    return r8(a, PLAY_CLASS) == racing_class;
}

/* The line of the menu a kind is in: race, championship, time trial, showdown */
static int line_of(int kind)
{
    static const u8 k_line[KIND_COUNT] = { 0, 0, 1, 1, 1, 2, 3, 0, 0, 0, 1, 1, 1, 2, 3 };
    return kind >= 0 && kind < KIND_COUNT ? k_line[kind] : 0;
}

static bool choose(nr_app *a, const play_mode *m)
{
    bool cup = line_of(m->kind) == 1;
    int k, t;
    if (!play_wait_screen(a, SCREEN_MAIN, 600) || !set_class(a, m->racing_class)) return false;
    if (!play_line(a, m->kind >= KIND2_SINGLE)) return false;
    play_press(a, PLAY_CROSS, 1);
    if (!play_wait_screen(a, SCREEN_PLAYERS, 600)) return false;
    /* standard, Cyber Driver... : the line keeps the choice of the last time; when it is not the one
     * wanted, back and on to the next */
    for (k = 0; k < 4; k++) {
        if (!play_line(a, line_of(m->kind))) return false;
        play_press(a, PLAY_CROSS, 1);
        if (!play_wait_screen(a, SCREEN_VEHICLE, 600)) return false;
        if (r8(a, PLAY_KIND) == m->kind) break;
        play_press(a, PLAY_TRIANGLE, 1);
        if (!play_wait_screen(a, SCREEN_PLAYERS, 600)) return false;
        play_press(a, PLAY_RIGHT, 1);
    }
    if (r8(a, PLAY_KIND) != m->kind) return false;
    for (k = 0; k < 6 && play_screen(a) == SCREEN_VEHICLE; k++) { confirm(a); play_run(a, 40); }
    if (!play_wait_screen(a, SCREEN_TRACK, 600)) return false;
    for (k = 0; k < 10 && r8(a, PLAY_LOCALE) != m->locale; k++) { play_press(a, PLAY_RIGHT, 1); play_run(a, 20); }
    if (r8(a, PLAY_LOCALE) != m->locale) return false;
    for (k = 0; !cup && k < 4 && r8(a, PLAY_TRACK) != m->track; k++) { play_press(a, r8(a, PLAY_TRACK) < m->track ? PLAY_DOWN : PLAY_UP, 1); play_run(a, 20); }
    if (!cup && r8(a, PLAY_TRACK) != m->track) return false;
    /* the track, and the name in a championship; then it loads */
    for (k = 0; k < 6; k++) {
        t = play_screen(a);
        if (t != SCREEN_TRACK && t != SCREEN_NAME) break;
        confirm(a);
        play_run(a, 40);
    }
    for (t = 0; t < 1500 && !play_in_race(a) && !a->p->halted; t++) nr_app_frame(a);
    return play_in_race(a);
}

bool play_choose(nr_app *a, const play_mode *m)
{
    int k;
    if (choose(a, m)) return true;
    for (k = 0; k < 8 && !play_in_race(a) && play_screen(a) != SCREEN_MAIN; k++) { play_press(a, PLAY_TRIANGLE, 1); play_run(a, 40); }
    return false;
}

u32 play_points_of_track(const nr_app *a)
{
    u32 rec = psx_ram_r32(a->p, 0x800AF8D8u), line = in_ram(rec) ? psx_ram_r32(a->p, rec + 0x14) : 0;
    return in_ram(line) ? psx_ram_r32(a->p, line + 4) : 0;
}

bool play_drive(nr_app *a, int fields)
{
    u32 line = psx_ram_r32(a->p, psx_ram_r32(a->p, 0x800AF8D8u) + 0x14), points = play_points_of_track(a);
    int still = 0, last = -1;
    nr_gamestate gs;
    u32 me;
    if (!points || !nr_gamestate_read(a->p, 0, &gs) || !(me = nr_gamestate_racer(a->p, gs.car))) return false;
    while (fields-- > 0 && !a->p->halted && !psx_ram_r32(a->p, me + RACER_DONE)) {
        int at = (s16)psx_ram_r16(a->p, me + RACER_POINT), i;
        u32 to = line + 0xC + 10u * ((u32)((at < 0 ? 0 : at) + 8) % points);        /* a few points ahead */
        s64 side = 0, ahead = 0;                             /* whole numbers: the same race with every compiler */
        bool left, sharp;
        u16 b = PLAY_CROSS;
        for (i = 0; i < 3; i++) {
            s64 d = (s64)((s32)psx_ram_r16(a->p, to + 2u * (u32)i) * 32) - (s32)psx_ram_r32(a->p, gs.car + NR_GS_OBJ_POS + 4u * (u32)i);
            side += d * (s32)psx_ram_r32(a->p, gs.car + NR_GS_OBJ_MATRIX + 4u * (u32)i);
            ahead += d * (s32)psx_ram_r32(a->p, gs.car + NR_GS_OBJ_MATRIX + 24u + 4u * (u32)i);
        }
        left = side < 0;
        if (left) side = -side;
        if (side * 20 > ahead) b |= left ? PLAY_LEFT : PLAY_RIGHT;                 /* 3 degrees off */
        sharp = side * 5 > ahead * 4;                                              /* 39 */
        if (sharp && psx_ram_r16(a->p, gs.car + NR_GS_CAR_SPEED) > 60) b = (u16)((b & ~PLAY_CROSS) | PLAY_SQUARE);
        still = at == last ? still + 1 : 0;
        last = at;
        if (still > 240) { b = PLAY_TRIANGLE; if (still > 250) still = 0; }          /* stuck: back on the road */
        hold(a, b, 0);
        nr_app_frame(a);
    }
    hold(a, 0, 0);
    return psx_ram_r32(a->p, me + RACER_DONE) != 0;
}

static u8 team_of(const nr_app *a, u32 racer)
{
    u32 k = psx_ram_r16(a->p, psx_ram_r32(a->p, racer) + 0x1C) - 1000u;            /* the car's place in the grid */
    return k < NR_GS_RACERS_MAX ? r8(a, GRID + 1 + 8 * k + 3) : 0xFF;
}

bool play_finish(nr_app *a, int place, u32 seconds)
{
    u32 order[NR_GS_RACERS_MAX] = { 0 }, human[2] = { 0 }, points = play_points_of_track(a), laps;
    u32 n = psx_ram_r32(a->p, NR_GS_RACER_COUNT), i, humans = r8(a, PLAY_PLAYERS) == 2 ? 2 : 1, k = 0, mate = 0;
    if (!points || n < humans || n > NR_GS_RACERS_MAX || place < 1 || place - 1 + humans > n) return false;
    hold(a, PLAY_CROSS, humans == 2 ? PLAY_CROSS : 0);
    play_run(a, 330);                                        /* the start */
    laps = psx_ram_r32(a->p, psx_ram_r32(a->p, VARIABLES) + 0x14);
    for (i = 0; i < humans; i++) {
        human[i] = nr_gamestate_racer(a->p, psx_ram_r32(a->p, NR_GS_PLAYER_CARS + 0x40u * i));
        if (!human[i]) return false;
        order[(u32)place - 1 + i] = human[i];
    }
    /* in a race of teams the Cyber Driver of player 1 comes next, where there is room */
    for (i = 0; humans == 1 && r8(a, PLAY_TEAMS) && (u32)place < n && i < n; i++) {
        u32 r = psx_ram_r32(a->p, NR_GS_RACER_LIST + 4 * i);
        if (r != human[0] && team_of(a, r) == team_of(a, human[0])) order[place] = mate = r;
    }
    for (i = 0; i < n; i++) {
        u32 r = psx_ram_r32(a->p, NR_GS_RACER_LIST + 4 * i);
        if (r == human[0] || r == human[1] || r == mate) continue;
        while (k < n && order[k]) k++;
        if (k < n) order[k] = r;
    }
    if (seconds) {
        /* the clock, what the timer interrupt counts and the last step taken */
        static const u32 k_clock[3] = { 0x800AF748u, 0x800AF738u, 0x800AF718u };
        u32 more = CLOCK_START + seconds * CLOCK_SECOND - psx_ram_r32(a->p, k_clock[0]);
        for (i = 0; i < 3; i++) psx_ram_w32(a->p, k_clock[i], psx_ram_r32(a->p, k_clock[i]) + more);
    }
    for (i = 0; i < n; i++) {
        int t;
        /* one point before the line of the last lap: the next one the car reaches ends it */
        for (t = 0; t < 900 && !psx_ram_r32(a->p, order[i] + RACER_DONE) && !a->p->halted; t++) {
            if (psx_ram_r32(a->p, order[i] + NR_GS_RACER_LAPS) < laps) {
                psx_ram_w32(a->p, order[i] + NR_GS_RACER_LAPS, laps - 1);
                psx_ram_w32(a->p, order[i] + RACER_DRIVEN, points - 1);
            }
            nr_app_frame(a);
        }
        if (!psx_ram_r32(a->p, order[i] + RACER_DONE)) { hold(a, 0, 0); return false; }
        play_run(a, 10);
    }
    hold(a, 0, 0);
    return true;
}

bool play_leave(nr_app *a)
{
    int k, t;
    play_run(a, 250);                                        /* the results come up over the track */
    for (k = 0; k < 4; k++) {
        /* the last line of the list, YES */
        play_press(a, PLAY_UP, 1);
        play_press(a, PLAY_CROSS, 1);
        play_press(a, PLAY_RIGHT, 1);
        play_press(a, PLAY_CROSS, 1);
        for (t = 0; t < 600 && !a->p->halted; t++) {
            if (!play_in_race(a) && play_screen(a) != SCREEN_NONE && play_screen(a) != SCREEN_START) return true;
            nr_app_frame(a);
        }
    }
    return false;
}

bool play_continue(nr_app *a, u32 *seen)
{
    int left = 6000, s;
    while (left > 0 && !a->p->halted) {
        if (play_in_race(a)) return true;
        s = play_screen(a);
        if (s == SCREEN_NONE) { play_run(a, 5); left -= 5; continue; }
        if (seen) *seen |= 1u << (s / 100);
        if (s == SCREEN_MAIN) return false;
        play_run(a, 40);
        if (play_screen(a) != s) continue;
        if (s == SCREEN_SHOWCASE) play_press(a, PLAY_TRIANGLE, 1);       /* it opens by itself with a new film */
        else if (save_question(a) && r8(a, SAVE_ANSWER) != (a->opt.memcard_path[0][0] != 0)) play_press(a, PLAY_LEFT, 1);
        else confirm(a);
        left -= 60;
    }
    return false;
}

/* The screen of the password: a table of 4 lines of 9 characters and a fifth with three buttons. */
#define PASSWORD_COLUMN  0x968u                              /* s16, in the record of the menus */
#define PASSWORD_LINE    0x96Cu
#define PASSWORD_CURRENT 0x9B9u                              /* ten characters and a zero: the one of the progress in the memory */

static bool password_screen(nr_app *a)
{
    int k;
    if (!play_wait_screen(a, SCREEN_MAIN, 600) || !play_line(a, 5)) return false;
    play_press(a, PLAY_CROSS, 1);
    if (!play_wait_screen(a, SCREEN_OPTIONS, 600)) return false;
    for (k = 0; k < 2; k++) {
        if (!play_line(a, 2)) return false;
        play_press(a, PLAY_CROSS, 1);
        play_run(a, 120);
        if (play_screen(a) == SCREEN_PASSWORD) return true;
        /* the line went to the memory card: back, and its other choice */
        for (; play_screen(a) == SCREEN_CARD; play_run(a, 120)) play_press(a, PLAY_TRIANGLE, 1);
        if (!play_wait_screen(a, SCREEN_OPTIONS, 600)) return false;
        play_press(a, PLAY_RIGHT, 1);
    }
    return false;
}

static void leave_to_menu(nr_app *a)
{
    int k;
    for (k = 0; k < 6 && play_screen(a) != SCREEN_MAIN; k++) { play_press(a, PLAY_TRIANGLE, 1); play_run(a, 60); }
}

bool play_password(nr_app *a, char out[11])
{
    u32 rec, k;
    bool ok = password_screen(a);
    rec = psx_ram_r32(a->p, MENU_RECORD);
    for (k = 0; k < 11; k++) out[k] = ok && k < 10 ? (char)r8(a, rec + PASSWORD_CURRENT + k) : 0;
    leave_to_menu(a);
    return ok && strlen(out) == 10;
}

static bool password_cursor(nr_app *a, int column, int line)
{
    u32 rec = psx_ram_r32(a->p, MENU_RECORD);
    int k, x, y;
    for (k = 0; k < 20; k++) {
        x = (s16)psx_ram_r16(a->p, rec + PASSWORD_COLUMN);
        y = (s16)psx_ram_r16(a->p, rec + PASSWORD_LINE);
        if (x == column && y == line) return true;
        play_press(a, y != line ? (y < line ? PLAY_DOWN : PLAY_UP) : x < column ? PLAY_RIGHT : PLAY_LEFT, 1);
    }
    return false;
}

bool play_enter_password(nr_app *a, const char *password)
{
    int k;
    bool ok = password_screen(a);
    for (k = 0; ok && password[k]; k++) {
        int c = password[k], at = c >= '0' && c <= '9' ? 26 + c - '0' : (c | 0x20) - 'a';
        ok = at >= 0 && at < 36 && password_cursor(a, at % 9, at / 9);
        if (ok) play_press(a, PLAY_CROSS, 1);
    }
    ok = ok && password_cursor(a, 6, 4);                     /* End */
    if (ok) {
        play_press(a, PLAY_CROSS, 1);
        play_run(a, 30);
        if (r8(a, SAVE_ANSWER) == 0) play_press(a, PLAY_LEFT, 1);                  /* load it? No is chosen */
        play_press(a, PLAY_CROSS, 1);
        play_run(a, 60);
    }
    leave_to_menu(a);
    return ok && play_screen(a) == SCREEN_MAIN;
}

int play_results(const nr_app *a, play_result out[NR_GS_RACERS_MAX])
{
    int n = r8(a, GRID), i;
    if (n > NR_GS_RACERS_MAX) n = 0;
    for (i = 0; i < n; i++) {
        u32 r = RESULTS + 0x18u * (u32)i;
        out[i].driver = r8(a, GRID + 1 + 8u * (u32)i);
        out[i].place = r8(a, r + 4);
        out[i].time = psx_ram_r32(a->p, r + 8);
        out[i].best_lap = psx_ram_r32(a->p, r + 0xC);
        out[i].points = psx_ram_r32(a->p, r + 0x10);
        out[i].total_time = psx_ram_r32(a->p, r + 0x14);
    }
    return n;
}
