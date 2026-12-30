/* What the game is doing, read from the emulated RAM: telemetry in the
 * overlay (F10), headless logs, test checks and named cheat values for mods.
 * Every address was checked on this engine with the user's disc (see
 * docs/RAM_MAP.md); the RAM map published by the nascar-rumble-modsdk project
 * showed where to look. Reading changes nothing in the game. */
#ifndef NR_GAMESTATE_H
#define NR_GAMESTATE_H

#include "../psx/psx.h"

#define NR_GS_PLAYER_CARS 0x800B6188u   /* human players' car pointers, one every 0x40 bytes */
#define NR_GS_CAR_SPEED   0xCCu         /* u16: the speedometer value (mph) */
#define NR_GS_CAR_CONTROL 0x22u         /* u8: 0x01 / 0x11 for a car the race updates */
#define NR_GS_LAP_BASE    0x801A2E00u   /* u8 lap counter (0 = first lap), one block per human player */
#define NR_GS_LAP_STRIDE  0x1404u
#define NR_GS_P1_POSITION 0x801A41F6u   /* u8: player 1's race position - 1, single-player races only */
#define NR_GS_ROSTER      0x800AA700u   /* 32 cars x 12 bytes: name, number, model, rating, class */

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
    u8 position;      /* race position (1 = first); 0 when unknown (two-player races) */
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
/* one line for the overlay or a log, e.g. "P1 105 mph  lap 1  pos 4" (the
 * position only in single-player races) */
void nr_gamestate_format(const nr_gamestate *s, int player, char *out, size_t n);
/* named cheat of mods/<name>/cheats.txt ("name = value") -> a code applied
 * every frame (type 0x80 16-bit or 0x30 8-bit write). False if unknown. */
bool nr_gamestate_cheat(const char *name, int value, u8 *type, u32 *addr, u16 *v);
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
