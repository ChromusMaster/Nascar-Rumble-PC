/* Save states of the player: the whole console as it is at one moment, kept
 * in savestates/ of the data folder (docs/SAVES.md, "Save states").
 *
 * Eight slots the player chooses and an automatic one, written when the window
 * is closed without any state saved since the program started; the automatic
 * one before it is kept too. A state holds the game's memory: it stays on the
 * player's computer. It is no memory card and holds none: the cards are those
 * of the running program, before and after a state is opened. */
#ifndef NR_SAVESTATE_H
#define NR_SAVESTATE_H

#include "app.h"

#define NR_STATE_SLOTS 8                            /* slots 1 to 8 */
#define NR_STATE_AUTO 0
#define NR_STATE_BEFORE (NR_STATE_SLOTS + 1)        /* the automatic one before the last */
#define NR_STATE_ALL (NR_STATE_SLOTS + 2)
#define NR_STATE_PIC_W 160
#define NR_STATE_PIC_H 120

typedef struct {
    bool used;              /* there is a file */
    bool fits;              /* ...that this build can open with this disc */
    bool wide;              /* the picture is 16:9 */
    u64 time;               /* seconds since 1970 */
    char date[24];          /* local time: 2027-01-01 15:04 */
    u32 pic[NR_STATE_PIC_W * NR_STATE_PIC_H];
} nr_state_slot;

/* another folder than savestates/ of the data folder (tests); NULL = that one again */
void nr_state_folder(const char *dir);
/* file of a slot (0 to NR_STATE_ALL - 1) */
void nr_state_path(int slot, char *out, size_t n);
/* reads what is in every slot; s has NR_STATE_ALL entries */
void nr_state_scan(nr_app *a, nr_state_slot *s);
/* slots that fit, the newest first; returns how many (at most NR_STATE_ALL) */
int nr_state_order(const nr_state_slot *s, int *order);
bool nr_state_save(nr_app *a, int slot);
/* false: the machine is as it was */
bool nr_state_load(nr_app *a, int slot);

#endif
