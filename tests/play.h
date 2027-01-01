/* A player for the tests with the game's data: goes through the menus with
 * the controller, drives, brings races to their end and reads what the game
 * made of them. It never waits for fixed frames, only for what the game shows
 * (the record of the menus, the racers), so it does not depend on loading
 * times. Addresses: docs/RAM_MAP.md, docs/TROPHIES.md and docs/SAVES.md. */
#ifndef NR_PLAY_H
#define NR_PLAY_H

#include "../src/app/app.h"
#include "../src/app/gamestate.h"

/* buttons of a controller, as in nr_app.pad_pressed */
enum {
    PLAY_SELECT = 1 << 0, PLAY_START = 1 << 3, PLAY_UP = 1 << 4, PLAY_RIGHT = 1 << 5, PLAY_DOWN = 1 << 6, PLAY_LEFT = 1 << 7,
    PLAY_L2 = 1 << 8, PLAY_R2 = 1 << 9, PLAY_L1 = 1 << 10, PLAY_R1 = 1 << 11, PLAY_TRIANGLE = 1 << 12, PLAY_CIRCLE = 1 << 13, PLAY_CROSS = 1 << 14, PLAY_SQUARE = 1 << 15
};

/* screens of the menus (docs/TEXTS.md) */
enum {
    SCREEN_NONE = 0, SCREEN_MAIN = 100, SCREEN_PLAYERS = 200, SCREEN_RACE_OPTIONS = 300, SCREEN_OPTIONS = 400, SCREEN_SHOWCASE = 600,
    SCREEN_PASSWORD = 700, SCREEN_CARD = 800,
    SCREEN_HALL = 900, SCREEN_NAME = 1100, SCREEN_VEHICLE = 1200, SCREEN_TRACK = 1300, SCREEN_RECORDS = 1400, SCREEN_TABLE = 1500,
    SCREEN_CUP_RECORDS = 1600, SCREEN_CEREMONY = 1700, SCREEN_UNLOCKED = 1800, SCREEN_START = 2000
};

/* kinds of race (800B7115) */
enum {
    KIND_SINGLE, KIND_SINGLE_CYBER, KIND_CUP, KIND_CUP_CYBER, KIND_CUP_LEGEND, KIND_TIME_TRIAL, KIND_SHOWDOWN,
    KIND2_SINGLE, KIND2_COOP, KIND2_CYBER, KIND2_CUP, KIND2_CUP_COOP, KIND2_CUP_CYBER, KIND2_TIME_TRIAL, KIND2_SHOWDOWN, KIND_COUNT
};
enum { CLASS_KID, CLASS_ROOKIE, CLASS_PRO, CLASS_ELITE, CLASS_COUNT };
enum { LOCALE_WILD_CARD = 7, LOCALE_EA_CUP = 8 };          /* in the menu of the cups, after the six locales */

/* what the game keeps */
#define PLAY_KIND        0x800B7115u
#define PLAY_PLAYERS     0x800B7114u
#define PLAY_LAPS        0x800B7116u
#define PLAY_TEAMS       0x800B7167u                        /* 1: teams of two */
#define PLAY_SAVE_ASKED  0x800B7118u                        /* 1: something new to save */
#define PLAY_CLASS       0x800B7159u
#define PLAY_RACES       0x800B716Bu                        /* of the championship */
#define PLAY_RACES_BEGUN 0x800B716Cu
#define PLAY_LOCALE      0x800B7194u                        /* chosen in the menu */
#define PLAY_TRACK       0x800B7195u
#define PLAY_PROGRESS    0x800B7135u                        /* 36 bytes: see docs/TROPHIES.md */
#define PLAY_PROGRESS_SIZE 36
#define PLAY_CUP(cup, class_) (0x800B713Au + 3u * (u32)(cup) + (u32)(class_) - 1u)   /* 0, 1 won, 2 won as Legend */

typedef struct {
    int kind;                                                /* KIND_... */
    int racing_class;                                        /* CLASS_... */
    int locale;                                              /* 0 to 5, 6 the bonus tracks; cups: 0 to 5, LOCALE_... */
    int track;                                               /* of the locale; not used for cups */
} play_mode;

typedef struct {
    int driver;                                              /* 0 player 1, 1 player 2, 255 the computer */
    int place;                                               /* 0 = first */
    u32 time, best_lap;                                      /* hundredths of a second */
    u32 points, total_time;                                  /* of the championship so far */
} play_result;

int play_screen(const nr_app *a);                            /* the menu on the screen; SCREEN_NONE in races and while loading */
bool play_in_race(const nr_app *a);
void play_run(nr_app *a, int fields);
void play_press(nr_app *a, u16 buttons, int times);          /* on controller 1 */
/* Waits until a screen has been up for half a second: it takes no buttons before. */
bool play_wait_screen(nr_app *a, int screen, int fields);
bool play_line(nr_app *a, int line);                         /* the cursor on a line of a menu (it stays where the game left it) */
bool play_boot(nr_app *a);                                   /* from the start of the game to the main menu */
/* From the main menu to the start of a race, through every screen. false: the
 * game does not offer it (a locked cup), and the main menu is back. */
bool play_choose(nr_app *a, const play_mode *m);
/* Drives the players to the end of the race, each with its controller alone: throttle,
 * brake and steering towards the centre line of the track. Good enough for the
 * wide tracks (Copper Canyon is won with it); in narrow bends it gets stuck. */
bool play_drive(nr_app *a, int fields);
/* A short race: the racers are put at the last metres of their last lap, one
 * after the other, player 1 as number `place` (1 = first), player 2 or player
 * 1's Cyber Driver right after, and the clock of the race at `seconds` (0: as it is). Only the
 * counters of the lap and the clock are written; crossing the line, places,
 * times and everything after are the game's. */
bool play_finish(nr_app *a, int place, u32 seconds);
/* The hidden vehicle of the track (docs/TRACKS.md), by the number of its actor
 * in the .TRK: its record in the memory, 0 when it is not on the track. */
u32 play_hidden(const nr_app *a, int number);
/* Drives through it: the car is put a few metres before it, with some speed,
 * and back on its place after. Touching it, and what comes of it, is the game's.
 * cover: actor to drive through first, which hides it (0: none). */
bool play_pick_up(nr_app *a, int number, int cover);
#define PLAY_FOUND 0x4Cu                                     /* in the variables of the race (800AF744): one bit per vehicle found */
u32 play_variable(const nr_app *a, u32 offset);
bool play_leave(nr_app *a);                                  /* from the results on the track to the next screen of the menus */
/* Confirms every screen until the next race runs (true) or the main menu is
 * back (false); saves the game when it asks and a memory card is in slot 1.
 * `seen` gets a bit for every screen on the way: 1 << screen / 100. */
bool play_continue(nr_app *a, u32 *seen);
/* From the main menu and back. The ten characters of the password stay in the test: never print them. */
bool play_password(nr_app *a, char out[11]);
bool play_enter_password(nr_app *a, const char *password);
int play_results(const nr_app *a, play_result out[NR_GS_RACERS_MAX]);
u32 play_points_of_track(const nr_app *a);                   /* of the centre line */

#endif
