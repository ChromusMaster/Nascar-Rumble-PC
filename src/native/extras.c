/* What the game's makers left on the disc without a use ("game.lost_truck",
 * "game.lost_lines"). Both are off by default: they change what the original
 * shows and says. How they were found: docs/VEHICLES.md, docs/SPEECH.md.
 *
 * The lost truck. Model 35 is a whole truck, number 3, that no record of the
 * roster names, so the game cannot show it. A 57th record is not possible
 * without rewriting the game: the table has no room after it, and the menus,
 * the saves and the passwords all count to 56. So it takes the place of one
 * of the six trucks: that record gets its model and number, and everything
 * that reads the roster (menus, pictures, races, results) follows. The disc
 * gives no name for it. "Jay Sauter" is this project's identification, from
 * the number, the sponsor on the paint and the season (docs/VEHICLES.md).
 *
 * The lost lines. The narrator has six lines for being hit again by the same
 * car (event 17). The game asks for them only when one of the two cars does
 * not exist, which it has ruled out a moment before, and never notes who hit
 * whom, so they are never heard. An observation hook keeps that note and
 * gives the line to the code that says what happened in the contact:
 *
 *   8005C8F4  s2, s3 = the racer records of the two cars, s4 = the speed of
 *             the hit, s5 = the clip to be said, below 0 for none
 *
 * The game's own random numbers are not drawn for it, so a race runs the
 * same with and without. */
#include "../app/app.h"
#include "../app/gamestate.h"

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------ the truck */

#define ROSTER_SIZE   (NR_GS_ROSTER_COUNT * 12u)
#define ROSTER_CRC    0x469DB780u
#define TRUCK_FIRST   33
#define TRUCKS        6
#define LOST_MODEL    35
#define LOST_NUMBER   3
#define NAME_SIZE     13u                 /* the shortest name of a truck and its zero */
static const char k_lost_name[NAME_SIZE] = "Jay Sauter";
static const int k_truck_number[TRUCKS] = { 2, 6, 16, 24, 52, 86 };

static struct { u8 rec[12]; u8 name[NAME_SIZE]; } g_truck[TRUCKS];   /* as the game has them */
static bool g_have_trucks;
static int g_lost;                        /* number of the truck it takes the place of, 0 = off */

int nr_lost_truck_parse(const char *v)
{
    int n, k;
    if (!v || !*v || nr_strcasecmp(v, "off") == 0 || strcmp(v, "0") == 0) return 0;
    n = atoi(v);
    for (k = 0; k < TRUCKS; k++) if (n == k_truck_number[k]) return n;
    NR_WARN("app", "game.lost_truck=%s is invalid (use off, 2, 6, 16, 24, 52 or 86); it stays off", v);
    return 0;
}

static void write_trucks(psx *p)
{
    int k;
    u32 i;
    if (!g_have_trucks) return;
    for (k = 0; k < TRUCKS; k++) {
        u32 at = NR_GS_ROSTER + (u32)(TRUCK_FIRST + k) * 12u, name = nr_rd32(g_truck[k].rec);
        bool lost = g_lost == k_truck_number[k];
        for (i = 0; i < 12; i++) psx_ram_w8(p, at + i, g_truck[k].rec[i]);
        for (i = 0; i < NAME_SIZE; i++) psx_ram_w8(p, name + i, lost ? (u8)k_lost_name[i] : g_truck[k].name[i]);
        if (!lost) continue;
        psx_ram_w16(p, at + 4, LOST_NUMBER);
        psx_ram_w8(p, at + 6, LOST_MODEL);
    }
}

static void register_truck(psx *p)
{
    int k;
    u32 i;
    g_have_trucks = false;
    if (!psx_code_matches(p, NR_GS_ROSTER, ROSTER_SIZE, ROSTER_CRC)) {
        if (g_lost) NR_WARN("extras", "the roster of vehicles does not match the reference executable; the lost truck stays lost");
        g_lost = 0;
        return;
    }
    for (k = 0; k < TRUCKS; k++) {
        u32 name;
        for (i = 0; i < 12; i++) g_truck[k].rec[i] = psx_ram_r8(p, NR_GS_ROSTER + (u32)(TRUCK_FIRST + k) * 12u + i);
        name = nr_rd32(g_truck[k].rec);
        for (i = 0; i < NAME_SIZE; i++) g_truck[k].name[i] = psx_ram_r8(p, name + i);
    }
    g_have_trucks = true;
    if (!g_lost) return;
    write_trucks(p);
    NR_INFO("extras", "the lost truck (Jay Sauter, number 3) takes the place of truck %d", g_lost);
}

/* ------------------------------------------------------------ the lines */

#define HIT_AGAIN_EVENT 17u
#define EVENTS       0x800B0F40u          /* 8 bytes each: first clip, how many, last said, when (256/300 s) */
#define CLASS_FACTOR 0x80010DE0u          /* 16.16: how much rarer the narrator speaks in each class */
#define RACE_CLOCK   0x800AF748u          /* 1/300 s */
#define GAME_VARS    0x800AF744u          /* +8: racing class */
#define PAUSED       0x800AF710u
#define RACE_STAGE   0x800AF6E4u          /* 5 and more: over */
#define QUEUED       0x800B1160u          /* s16: lines waiting */
#define SPEAKING     0x800AF77Cu          /* 0x70: a line is being read or said */
#define GP_CRASH     1964u                /* the car of a hard crash, which has lines of its own */
#define WAIT_BASE    10                   /* what the game's own call asks for */
#define MIN_HIT      3                    /* below this the game does not count it as a hit */
#define APART        90u                  /* 0.3 s without contact: the next one is another hit */
#define FORGET       2400u                /* 8 s: not "again" any more */

static bool g_lines;
static struct { u32 me, other, last; } g_hit[2];   /* per human player: the last car it was in contact with, and when */
static u32 g_given;                        /* for the tests: how many lines were given */

/* true when me has just been in contact with other, apart, and in contact again */
static bool hit_again(int player, u32 me, u32 other, u32 now)
{
    u32 gap = now - g_hit[player].last;
    bool same = g_hit[player].me == me && g_hit[player].other == other && now >= g_hit[player].last;
    g_hit[player].me = me;
    g_hit[player].other = other;
    g_hit[player].last = now;
    return same && gap > APART && gap <= FORGET;
}

/* the clip of the event, as the game would choose one; -1 while it is too soon */
static s32 choose_line(psx *p, u32 now)
{
    u32 ev = EVENTS + HIT_AGAIN_EVENT * 8u, cls = psx_ram_r32(p, psx_ram_r32(p, GAME_VARS) + 8u);
    s32 n = (s16)psx_ram_r16(p, ev + 2), last = (s16)psx_ram_r16(p, ev + 4), pick;
    s32 since = (s32)(now >> 8) - (s16)psx_ram_r16(p, ev + 6);
    if (n < 1 || cls > 3 || since < (s32)((WAIT_BASE * psx_ram_r32(p, CLASS_FACTOR + cls * 4u)) >> 16)) return -1;
    pick = (s32)((now / 5u) % (u32)n);
    if (pick == last) pick = (pick + 1) % n;
    psx_ram_w16(p, ev + 4, (u16)pick);
    psx_ram_w16(p, ev + 6, (u16)(now >> 8));
    return (s16)psx_ram_r16(p, ev) + pick;
}

static bool hook_contact(psx *p, u64 *cycles)
{
    u32 car[2] = { p->cpu.r[18], p->cpu.r[19] }, now = psx_ram_r32(p, RACE_CLOCK);
    bool again = false;
    s32 clip;
    int k, player;
    (void)cycles;
    if (!g_lines || (s32)p->cpu.r[20] < MIN_HIT) return false;
    for (player = 0; player < 2; player++) {
        u32 of = psx_ram_r32(p, NR_GS_PLAYER_CARS + (u32)player * 0x40u);
        for (k = 0; k < 2; k++)
            if (of && psx_ram_r32(p, car[k] + NR_GS_RACER_CAR) == of && psx_ram_r8(p, of + NR_GS_CAR_CONTROL) == 0x01)
                again |= hit_again(player, car[k], car[1 - k], now);
    }
    if (!again || psx_ram_r32(p, p->cpu.r[28] + GP_CRASH)) return false;
    if (psx_ram_r8(p, PAUSED) || psx_ram_r32(p, RACE_STAGE) >= 5 || (s16)psx_ram_r16(p, QUEUED) > 0 || (psx_ram_r8(p, SPEAKING) & 0x70)) return false;
    if ((clip = choose_line(p, now)) < 0) return false;
    p->cpu.r[21] = (u32)clip;
    g_given++;
    NR_DBG("extras", "hit again by the same car at %u mph: the narrator says clip %d (race clock %u)", p->cpu.r[20], clip, now);
    return false;
}

u32 nr_extras_lines_given(void) { return g_given; }

void nr_extras_lines_unchecked(psx *p)
{
    g_lines = true;
    g_given = 0;
    memset(g_hit, 0, sizeof(g_hit));
    psx_override_add(p, 0x8005C8F4u, hook_contact, "Narrator: hit again by the same car", true);
}

static void register_lines(psx *p)
{
    if (!g_lines) return;
    if (!psx_code_matches(p, 0x8005C8F4u, 64, 0xA6270081u) || !psx_code_matches(p, 0x8002B920u, 236, 0x9E73EAA2u)) {
        NR_WARN("extras", "original code does not match the reference executable; the narrator's lost lines stay silent");
        g_lines = false;
        return;
    }
    nr_extras_lines_unchecked(p);
    NR_INFO("extras", "the narrator's lost lines are on");
}

/* ------------------------------------------------------------ both */

void nr_extras_register(psx *p, int lost_truck, bool lost_lines)
{
    g_lost = lost_truck;
    g_lines = lost_lines;
    g_given = 0;
    memset(g_hit, 0, sizeof(g_hit));
    register_truck(p);
    register_lines(p);
}

/* A snapshot brings the roster of the run that took it: the trucks are
 * written again as this run wants them. */
void nr_extras_state_loaded(psx *p)
{
    memset(g_hit, 0, sizeof(g_hit));
    write_trucks(p);
}
