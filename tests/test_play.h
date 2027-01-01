/* Parts of nrtests that play the game to the end: results, points, records,
 * what a championship opens and the memory card. Each returns a CRC of what
 * the game kept (no pictures: times, places, points, progress, records); it
 * has to stay the same whatever runs natively (tests/golden_slus01068.txt). */
#ifndef NR_TEST_PLAY_H
#define NR_TEST_PLAY_H

#include "../src/app/app.h"

/* in test_main.c: the user's disc, no window; card NULL = no memory card */
bool test_play_start(nr_app *a, const char *card, bool pad2);

u32 test_play_drive(void);          /* a whole race of four laps, driven with the controller */
u32 test_play_cups(void);           /* the six cups of Rookie, what each opens, the card and a new start */
u32 test_play_classes(void);        /* Pro and Elite, a Legend, the EA Cup */
u32 test_play_hidden(void);
u32 test_play_drive2(void);
u32 test_play_controls(void);                                /* every button of a race, the sticks and the motors; no CRC */         /* the nine vehicles hidden on the tracks */
u32 test_play_modes(void);          /* the other kinds of race of one player */
u32 test_play_modes2(void);         /* two players, and the Fast Track */

#endif
