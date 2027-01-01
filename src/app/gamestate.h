/* What the game is doing, read from the emulated RAM: telemetry in the
 * overlay (F10), headless logs, test checks and named cheat values for mods.
 * Every address was checked on this engine with the user's disc (see
 * docs/RAM_MAP.md); the RAM map published by the nascar-rumble-modsdk project
 * showed where to look. Reading changes nothing in the game. */
#ifndef NR_GAMESTATE_H
#define NR_GAMESTATE_H

#include "../psx/psx.h"

#define NR_GS_TRACK_FILE  0x800AB7A0u   /* text: name of the .TRK file the race was loaded from */
#define NR_GS_PLAYER_CARS 0x800B6188u   /* human players' car pointers, one every 0x40 bytes */
#define NR_GS_CAR_SPEED   0xCCu         /* u16: the speedometer value (mph) */
#define NR_GS_CAR_CONTROL 0x22u         /* u8: 0x01 / 0x11 for a car the race updates */
#define NR_GS_ROSTER      0x800AA5ECu   /* 56 vehicles x 12 bytes: name, number, model, rating, blocking */
#define NR_GS_ROSTER_COUNT 56

/* racers: one record each, listed in race order (first to last). The records
 * lie wherever the grid put them, so they are always reached through the list */
#define NR_GS_RACER_COUNT 0x800AF7CCu   /* u32: how many */
#define NR_GS_RACER_LIST  0x800B12C0u   /* their addresses */
#define NR_GS_RACERS_MAX  6
#define NR_GS_RACER_CAR   0x000u        /* u32: the car (race object) */
#define NR_GS_RACER_PLACE 0x31Au        /* u8: race position - 1 */
#define NR_GS_RACER_LAPS  0x328u        /* u32: laps completed (0 on the first lap) */

/* race objects: records of 0xFC bytes (the six cars and other objects),
 * reached through a list; where they lie differs from track to track */
#define NR_GS_OBJ_COUNT   0x800B5B00u   /* u32: how many */
#define NR_GS_OBJ_LIST    0x800B5B08u   /* their addresses */
#define NR_GS_OBJ_STRIDE  0xFCu
#define NR_GS_OBJ_MAX     192
#define NR_GS_CARS_MAX    24
#define NR_GS_OBJ_ID      0x0Cu         /* u32: object id (sound emitters name their owner by it) */
#define NR_GS_CAR_RACER   0x24u         /* u8: racer index, 0 = player 1 */
#define NR_GS_OBJ_MATRIX  0x34u         /* 3x3 s32, 1.0 = 0x10000: orientation */
#define NR_GS_OBJ_POS     0x58u         /* 3 x s32: position (y up), about 675 units per metre */

/* cameras: position of player k at NR_GS_CAM_POS + 0x40 * k; orientation in
 * a view record reached from one of two pointers (the record nearest to the
 * camera: the same position, or a fraction of a metre ahead after a crash) */
#define NR_GS_CAM_POS     0x800B617Cu
#define NR_GS_VIEW_PTR0   0x800AF570u
#define NR_GS_VIEW_PTR1   0x800AF6D4u
#define NR_GS_VIEW_MATRIX 0x0Cu         /* 3x3 s32 (1.0 = 0x10000): columns right, up, forward */
#define NR_GS_VIEW_POS    0x60u

/* the game's sound system: one record per SPU voice and the emitter it plays for */
#define NR_GS_VOICES      0x800B4DB0u
#define NR_GS_VOICE_STRIDE 0x38u
#define NR_GS_VOICE_PAN   0x06u         /* u8: 0x00 left .. 0x7F right; with two players 0x00 = heard by
                                         * player 1, 0x7F = by player 2 (every sound is played for each) */
#define NR_GS_VOICE_INDEX 0x14u         /* u32: the SPU voice (equals the record number) */
#define NR_GS_VOICE_EMIT  0x24u         /* u32: emitter pointer, 0 for sounds without a place */
#define NR_GS_EMIT_OWNER  0x00u         /* s32: id of the object that makes the sound, -1 none */
#define NR_GS_EMIT_X      0x14u         /* s32 x and z of the sound (the game's sound is flat) */
#define NR_GS_EMIT_Z      0x18u
#define NR_GS_UNITS_PER_M 675.0f        /* world units per metre (from speed and travel, approximate) */

typedef struct {
    bool in_race;     /* the player's car exists */
    u32 car;          /* RAM address of the player's car */
    u16 speed_mph;    /* what the speedometer shows */
    u8 lap;           /* laps completed (0 on the first lap) */
    u8 control;       /* car + 0x22 */
    u8 position;      /* race position (1 = first); 0 when unknown */
} nr_gamestate;

typedef struct {
    u32 addr;         /* RAM address of the record */
    u32 id;           /* NR_GS_OBJ_ID */
    u8 control;       /* 0x01 human, 0x11 computer */
    u8 racer;         /* 0 = player 1 */
    u16 speed_mph;
    s32 pos[3];       /* world units, y up */
} nr_gs_car;

typedef struct {
    s32 pos[3];               /* world units */
    float right[3], up[3], fwd[3];
    bool from_view;           /* orientation read from the game (false: looking at the car) */
} nr_gs_camera;

typedef struct {
    bool placed;              /* the game plays it for an emitter */
    u8 player;                /* whose ears it is for: 0, or 1 = player 2 of a split screen */
    u32 owner;                /* emitter owner id (0xFFFFFFFF none) */
    s32 pos[3];               /* world units: the owner's position when it is a car, else
                                 the emitter's x, z at the height of that player's camera */
} nr_gs_voice;

/* player 0 or 1 (two players); false when not in a race */
bool nr_gamestate_read(psx *p, int player, nr_gamestate *s);
/* the racer record of a car (NR_GS_RACER_*), 0 when it is not in the race */
u32 nr_gamestate_racer(psx *p, u32 car);
/* one line for the overlay or a log, e.g. "P1 105 mph  lap 1  pos 4" */
void nr_gamestate_format(const nr_gamestate *s, int player, char *out, size_t n);
/* named cheat of mods/<name>/cheats.txt ("name = value"): its number and the
 * value to keep, -1 if the name or the value is not known ... */
int nr_gamestate_cheat(const char *name, int value, u16 *v);
/* ... written where the game keeps it now, every frame; nothing when not in a
 * race (the place changes from race to race) */
void nr_gamestate_apply(psx *p, int cheat, u16 v);
/* address of race object i, 0 when there is none (or it cannot be one) */
u32 nr_gamestate_object(psx *p, int i);
/* the cars of the race (human and computer); returns how many */
int nr_gamestate_cars(psx *p, nr_gs_car *out, int max);
/* camera of player 0 or 1; false when not in a race */
bool nr_gamestate_camera(psx *p, int player, nr_gs_camera *c);
/* the view record whose orientation is m (rows right, down, forward; 4096 =
 * 1.0), wherever the player's camera is: when a replay changes to another
 * camera the picture is drawn from the record while the player's camera is
 * still at the old place. false: neither record has that orientation */
bool nr_gamestate_drawn_view(psx *p, const s16 m[3][3], nr_gs_camera *c);
/* the 24 SPU voices: which ones the game places in the world, where, and for
 * which player. cam: the cameras of the first n players (n may be 0).
 * Returns false (all unplaced) when not in a race. */
bool nr_gamestate_voices(psx *p, const nr_gs_camera *cam, int n, nr_gs_voice out[24]);

#endif
