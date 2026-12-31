#include "check.h"
#include "play.h"
#include "test_play.h"
#include "../src/common/common.h"
#include "../src/common/paths.h"
#include <stdlib.h>
#include <string.h>

#define TRACK_RECORDS 0x800B7198u                            /* 7 locales x 3 tracks x 6 records of 16 bytes */
#define CUP_RECORDS   0x800B7998u                            /* 8 cups x 3 classes x 4 records of 28 bytes */
#define TEAM_RECORDS  0x800B8418u                            /* the same x 4 of 24 */
#define CUP_RECORD(cup, class_) (CUP_RECORDS + 0x150u * (u32)(cup) + 0x70u * (u32)((class_) - 1))
#define TROPHY        0x11u                                  /* of a record: 0 gold, 1 silver, 2 bronze */
#define ALL_CUPS_WON  0x800B711Cu                            /* the six of Elite */
#define LONG_RACE     360u                                   /* seconds: three of them are over every limit of the Fast Track */

enum { P_CLASS, P_LOCALES, P_BONUS, P_CUPS = 5, P_VEHICLES = 26 };        /* in the 36 bytes of the progress */

static u32 crc_ram(const nr_app *a, u32 crc, u32 addr, u32 size) { return nr_crc32(crc, psx_ram_ptr(a->p, addr), size); }

/* everything a save keeps of what was won */
static u32 crc_kept(const nr_app *a, u32 crc)
{
    crc = crc_ram(a, crc, PLAY_PROGRESS, PLAY_PROGRESS_SIZE);
    crc = crc_ram(a, crc, TRACK_RECORDS, 7 * 3 * 6 * 16);
    crc = crc_ram(a, crc, CUP_RECORDS, 8 * 3 * 4 * 28);
    return crc_ram(a, crc, TEAM_RECORDS, 8 * 3 * 4 * 24);
}

static u32 crc_results(const nr_app *a, u32 crc)
{
    play_result r[NR_GS_RACERS_MAX];
    int n = play_results(a, r), i;
    for (i = 0; i < n; i++) {
        u32 v[6];
        v[0] = (u32)r[i].driver; v[1] = (u32)r[i].place; v[2] = r[i].time; v[3] = r[i].best_lap; v[4] = r[i].points; v[5] = r[i].total_time;
        crc = nr_crc32(crc, v, sizeof(v));
    }
    return crc;
}

static void check_progress(const nr_app *a, const u8 want[PLAY_PROGRESS_SIZE], const char *when)
{
    int i, bad = 0;
    for (i = 0; i < PLAY_PROGRESS_SIZE; i++) {
        u8 v = psx_ram_r8(a->p, PLAY_PROGRESS + (u32)i);
        if (v == want[i]) continue;
        fprintf(stderr, "  %s: progress +%d is %u, %u expected\n", when, i, v, want[i]);
        bad++;
    }
    CHECK_EQ(bad, 0);
}

/* The places of a race that ended, as the results on the track show them:
 * every place once, times in their order, no lap longer than the race. */
static void check_race(const nr_app *a, int racers, int place)
{
    play_result r[NR_GS_RACERS_MAX];
    int n = play_results(a, r), i, k, humans = 0;
    CHECK_EQ(n, racers);
    for (k = 1; k <= n; k++) {
        int at = -1, before = -1;
        for (i = 0; i < n; i++) { if (r[i].place == k) at = i; if (r[i].place == k - 1) before = i; }
        CHECK(at >= 0);
        if (at < 0) continue;
        CHECK(r[at].time > 0 && r[at].best_lap > 0 && r[at].best_lap <= r[at].time);
        if (before >= 0) CHECK(r[before].time <= r[at].time);
        if (r[at].driver != 255) { CHECK_EQ(k, place + r[at].driver); humans++; }
    }
    CHECK_EQ(humans, psx_ram_r8(a->p, PLAY_PLAYERS));
}

/* one race outside a championship, from the main menu and back */
static u32 single(nr_app *a, const play_mode *m, int racers, int place, u32 crc)
{
    u32 seen = 0, record = TRACK_RECORDS + 0x120u * (u32)m->locale + 0x60u * (u32)m->track, best = 0;
    play_result r[NR_GS_RACERS_MAX];
    int n, i;
    bool ok = play_choose(a, m);
    CHECK(ok);
    if (!ok) { fprintf(stderr, "  kind %d, class %d, locale %d, track %d did not start\n", m->kind, m->racing_class, m->locale, m->track); return crc; }
    CHECK_EQ(psx_ram_r8(a->p, PLAY_KIND), m->kind);
    CHECK_EQ(psx_ram_r32(a->p, NR_GS_RACER_COUNT), racers);
    CHECK(play_finish(a, place, LONG_RACE));
    CHECK(play_leave(a));
    check_race(a, racers, place);
    crc = crc_results(a, crc);
    n = play_results(a, r);
    for (i = 0; i < n; i++) if (r[i].driver != 255 && (!best || r[i].best_lap < best)) best = r[i].best_lap;
    CHECK(!play_continue(a, &seen));
    /* the best lap of a player is a record of the track now, if it was the fastest so far */
    CHECK(seen & 1u << (SCREEN_RECORDS / 100));
    CHECK(psx_ram_r32(a->p, record + 5 * 16 + 0xC) != 0 && psx_ram_r16(a->p, record + 5 * 16 + 0xA) <= best);
    return crc_kept(a, crc);
}

/* A championship: the player at the same place in every race. The table adds
 * 10, 8, 6, 4, 2, 1 points and the times, race after race. */
static u32 cup(nr_app *a, const play_mode *m, int races, int place, u32 seconds, u32 *seen, u32 crc)
{
    static const u8 k_points[6] = { 10, 8, 6, 4, 2, 1 };
    u32 before[256] = { 0 };                                 /* points so far, by vehicle: the table changes its order */
    play_result r[NR_GS_RACERS_MAX];
    int k, i, j, n;
    bool ok = play_choose(a, m);
    *seen = 0;
    CHECK(ok);
    if (!ok) { fprintf(stderr, "  kind %d, class %d, cup %d did not start\n", m->kind, m->racing_class, m->locale); return crc; }
    CHECK_EQ(psx_ram_r8(a->p, PLAY_KIND), m->kind);
    CHECK_EQ(psx_ram_r8(a->p, PLAY_CLASS), m->racing_class);
    CHECK_EQ(psx_ram_r8(a->p, PLAY_RACES), races);
    for (k = 0; k < races; k++) {
        u32 sum = 0;
        bool more, teams = psx_ram_r8(a->p, PLAY_TEAMS) != 0, in_order = true;
        int places[NR_GS_RACERS_MAX] = { 0 };
        CHECK(play_finish(a, place, seconds));
        CHECK(play_leave(a));
        check_race(a, 6, place);
        crc = crc_results(a, crc);
        n = play_results(a, r);
        /* who came in where; the vehicles stay the same through the cup */
        for (i = 0; i < n; i++) {
            u8 vehicle = psx_ram_r8(a->p, 0x800B0E42u + 8u * (u32)i);
            if (r[i].place >= 1 && r[i].place <= 6) { before[vehicle] += k_points[r[i].place - 1]; places[r[i].place - 1] = vehicle; }
        }
        more = play_continue(a, seen);
        CHECK_EQ(more, k + 1 < races);
        n = play_results(a, r);
        for (i = 0; i < n; i++) {
            u8 vehicle = psx_ram_r8(a->p, 0x800B0E42u + 8u * (u32)i);
            CHECK_EQ(r[i].points, before[vehicle]);
            sum += r[i].points;
            /* the table is in order (teams: by the points of both); after the last race the
             * racers stay as they are and get their place in it */
            if (teams) continue;
            if (more) { if (i && r[i].points > r[i - 1].points) in_order = false; }
            else for (j = 0; j < n; j++) if (r[j].place < r[i].place && r[j].points < r[i].points) in_order = false;
        }
        CHECK(in_order);
        CHECK_EQ(sum, 31 * (k + 1));
        CHECK(places[0] != 0);
        crc = crc_results(a, crc);
        if (!more) break;
    }
    CHECK(*seen & 1u << (SCREEN_TABLE / 100));
    CHECK_EQ((*seen >> (SCREEN_CEREMONY / 100)) & 1, place <= 3);
    return crc_kept(a, crc);
}

static int g_unknown;                                        /* features the engine lacks, used before (--serial) */

static bool begin(nr_app *a, const char *card, bool pad2)
{
    bool ok;
    g_unknown = nr_unimplemented_count();
    ok = test_play_start(a, card, pad2) && play_boot(a);
    CHECK(ok);
    return ok;
}

/* nothing on the way asked for something the engine does not have */
static void end(nr_app *a)
{
    CHECK(!a->p || !a->p->halted);
    CHECK_EQ(nr_unimplemented_count(), g_unknown);
    nr_app_shutdown(a);
}

/* No shortcut: four laps of Copper Canyon with throttle, brake and steering,
 * the results, a new record of the track and the main menu again. */
u32 test_play_drive(void)
{
    static const play_mode k_mode = { KIND_SINGLE, CLASS_ROOKIE, 0, 0 };
    play_result r[NR_GS_RACERS_MAX];
    nr_app a;
    u32 crc = 0, seen = 0, from;
    int n, i, me = -1;
    if (begin(&a, NULL, false) && play_choose(&a, &k_mode)) {
        CHECK_EQ(psx_ram_r8(a.p, PLAY_LAPS), 4);
        from = (u32)a.frame;
        CHECK(play_drive(&a, 40000));
        from = (u32)a.frame - from;
        CHECK(play_leave(&a));
        n = play_results(&a, r);
        for (i = 0; i < n; i++) if (r[i].driver == 0) me = i;
        CHECK(me >= 0);
        if (me >= 0) {
            fprintf(stderr, "  driven: 4 laps in %u.%02u s, best %u.%02u s, place %d of %d\n", r[me].time / 100, r[me].time % 100, r[me].best_lap / 100, r[me].best_lap % 100, r[me].place, n);
            check_race(&a, 6, r[me].place);
            /* the clock of the race follows the fields shown: 59.94 per second, the start apart */
            CHECK(r[me].time * 6 / 10 < from && r[me].time * 6 / 10 + 400 > from);
            CHECK(r[me].time / 4 >= r[me].best_lap);
            crc = crc_results(&a, crc);
            CHECK(!play_continue(&a, &seen));
            CHECK(seen & 1u << (SCREEN_NAME / 100) && seen & 1u << (SCREEN_RECORDS / 100));
            CHECK_EQ(psx_ram_r32(a.p, TRACK_RECORDS + 0xC), r[me].time);
            CHECK_EQ(psx_ram_r16(a.p, TRACK_RECORDS + 0x5A), r[me].best_lap);
            crc = crc_kept(&a, crc);
        }
    } else CHECK(!"no race");
    end(&a);
    return crc;
}

u32 test_play_cups(void)
{
    static const char k_card[] = "nrtest_cups.mcd";
    u8 want[PLAY_PROGRESS_SIZE] = { 0 }, kept[8 * 3 * 4 * 28], *mc = NULL;
    char card[1024], password[11] = "";
    nr_app a;
    u32 crc = 0, seen;
    int n;
    long size;
    nr_data_path(card, sizeof(card), k_card);
    remove(card);
    if (!begin(&a, k_card, false)) { nr_app_shutdown(&a); return 0; }
    check_progress(&a, want, "new profile");
    {
        /* closed so far: Bad Lands, the EA Cup, the Legend of a cup not won, Pro */
        static const play_mode k_closed[] = {
            { KIND_CUP, CLASS_ROOKIE, 4, 0 }, { KIND_CUP, CLASS_ROOKIE, LOCALE_EA_CUP, 0 }, { KIND_CUP_LEGEND, CLASS_ROOKIE, 0, 0 }, { KIND_CUP, CLASS_PRO, 0, 0 }
        };
        for (n = 0; n < 4; n++) CHECK(!play_choose(&a, &k_closed[n]));
        CHECK_EQ(play_screen(&a), SCREEN_MAIN);
    }
    /* six cups; after each one, exactly what docs/TROPHIES.md says it opens */
    for (n = 1; n <= 6; n++) {
        play_mode m = { KIND_CUP, CLASS_ROOKIE, 0, 0 };
        m.locale = n - 1;
        crc = cup(&a, &m, 3, 1, LONG_RACE, &seen, crc);
        want[P_CUPS + 3 * (n - 1)] = 1;
        want[P_LOCALES] = n >= 4 ? 2 : n >= 2 ? 1 : 0;       /* Bad Lands, Mardi Gras */
        want[P_BONUS] = 1;                                   /* Velodrome */
        want[P_BONUS + 1] = n >= 3;                          /* Road to Ruin */
        want[P_BONUS + 2] = n >= 5;                          /* Circus Minimus */
        want[P_CLASS] = n == 6;                              /* Pro */
        check_progress(&a, want, "cup won");
        CHECK(seen & 1u << (SCREEN_UNLOCKED / 100));
        CHECK(seen & 1u << (SCREEN_CARD / 100));             /* the game asked, and saved */
        CHECK_EQ(psx_ram_r8(a.p, PLAY_SAVE_ASKED), 0);
        CHECK(psx_ram_r32(a.p, CUP_RECORD(n - 1, CLASS_ROOKIE)) > 3 * LONG_RACE * 100);
        CHECK_EQ(psx_ram_r8(a.p, CUP_RECORD(n - 1, CLASS_ROOKIE) + TROPHY), 0);
        fprintf(stderr, "  cup %d won at field %u\n", n, (unsigned)a.frame);
    }
    /* the Hall of Champs opens and closes */
    CHECK(play_line(&a, 4));
    play_press(&a, PLAY_CROSS, 1);
    CHECK(play_wait_screen(&a, SCREEN_HALL, 600));
    play_press(&a, PLAY_TRIANGLE, 1);
    CHECK(play_wait_screen(&a, SCREEN_MAIN, 600));
    CHECK(play_password(&a, password));
    memcpy(kept, psx_ram_ptr(a.p, CUP_RECORDS), sizeof(kept));
    end(&a);
    /* the file on the card (docs/SAVES.md) */
    size = nr_read_file(card, &mc);
    CHECK_EQ(size, 128 * 1024);
    if (size == 128 * 1024) {
        const u8 *save = mc + 8192;
        u32 k, weighted = 0, sum = 0;
        for (k = 0x200; k < 0x1DE8; k++) { weighted += save[k] * (k - 0x200); sum += save[k]; }
        CHECK(memcmp(mc + 128 + 10, "BASLUS-01068", 12) == 0);
        CHECK(memcmp(save + 0x219, want, sizeof(want)) == 0);
        CHECK(memcmp(save + 0xA68, kept, sizeof(kept)) == 0);
        CHECK_EQ(nr_rd16(save + 0x1DE8), weighted & 0xFFFF);
        CHECK_EQ(nr_rd16(save + 0x1DEA), sum & 0xFFFF);
    }
    if (size >= 0) free(mc);
    /* the console switched on again: the game loads the card by itself */
    if (begin(&a, k_card, false)) {
        static const play_mode k_open[2] = { { KIND_CUP, CLASS_PRO, 0, 0 }, { KIND_CUP, CLASS_ROOKIE, LOCALE_EA_CUP, 0 } };
        check_progress(&a, want, "loaded from the card");
        CHECK(memcmp(kept, psx_ram_ptr(a.p, CUP_RECORDS), sizeof(kept)) == 0);
        CHECK(play_choose(&a, &k_open[0]));                  /* Pro starts */
        crc = crc_kept(&a, crc);
    }
    end(&a);
    if (begin(&a, k_card, false)) {
        static const play_mode k_ea = { KIND_CUP, CLASS_ROOKIE, LOCALE_EA_CUP, 0 };
        CHECK(play_choose(&a, &k_ea));                       /* and so does the EA Cup */
        CHECK_EQ(psx_ram_r8(a.p, PLAY_RACES), 6);
    }
    end(&a);
    remove(card);
    /* another console, without a card: the password of the first one gives the same progress */
    if (begin(&a, NULL, false)) {
        static const u8 k_nothing[PLAY_PROGRESS_SIZE] = { 0 };
        check_progress(&a, k_nothing, "without the card");
        CHECK(play_enter_password(&a, password));
        check_progress(&a, want, "password");
    }
    end(&a);
    return crc;
}

/* The showcase: every film moves, reads from the disc and can be left. */
static void showcase(nr_app *a, int films)
{
    int k, i;
    CHECK(play_line(a, 6));
    play_press(a, PLAY_CROSS, 1);
    CHECK(play_wait_screen(a, SCREEN_SHOWCASE, 600));
    for (k = 0; k < films; k++) {
        u64 sectors = a->p->cd.sectors_read;
        u32 last = 0;
        int moved = 0;
        CHECK(play_line(a, k));
        play_press(a, PLAY_CROSS, 1);
        play_run(a, 300);
        for (i = 0; i < 6; i++) {
            u32 c = nr_crc32(0, a->p->gpu.vram, PSX_VRAM_W * 512 * 2);
            moved += c != last;
            last = c;
            play_run(a, 20);
        }
        fprintf(stderr, "  film %d: %u sectors, %d pictures of 6 different\n", k + 1, (unsigned)(a->p->cd.sectors_read - sectors), moved);
        CHECK_EQ(moved, 6);
        CHECK(a->p->cd.sectors_read - sectors > 500);        /* 7 s at 150 sectors per second, the search apart */
        play_press(a, PLAY_CROSS, 1);
        play_run(a, 200);
    }
    CHECK(!play_line(a, films));                             /* no more lines */
    play_press(a, PLAY_TRIANGLE, 1);
    CHECK(play_wait_screen(a, SCREEN_MAIN, 600));
}

/* five cups of a class as won before, the sixth is played */
static void give_cups(nr_app *a, int racing_class)
{
    int k;
    for (k = 0; k < 5; k++) {
        u32 rec = CUP_RECORD(k, racing_class);
        psx_ram_w32(a->p, rec, 3 * LONG_RACE * 100);
        psx_ram_w8(a->p, rec + 8, 'T');
        psx_ram_w8(a->p, rec + TROPHY, 0);
        psx_ram_w8(a->p, PLAY_CUP(k, racing_class), 1);
    }
}

u32 test_play_classes(void)
{
    static const play_mode k_pro = { KIND_CUP, CLASS_PRO, 5, 0 }, k_elite = { KIND_CUP, CLASS_ELITE, 5, 0 };
    static const play_mode k_legend = { KIND_CUP_LEGEND, CLASS_ELITE, 5, 0 }, k_ea = { KIND_CUP, CLASS_ELITE, LOCALE_EA_CUP, 0 };
    static const play_mode k_wild = { KIND_CUP, CLASS_ELITE, LOCALE_WILD_CARD, 0 };
    u8 want[PLAY_PROGRESS_SIZE] = { 1, 2, 1, 1, 1 };
    nr_app a;
    u32 crc = 0, seen;
    int k;
    if (!begin(&a, NULL, false)) { nr_app_shutdown(&a); return 0; }
    for (k = 0; k < 5; k++) psx_ram_w8(a.p, PLAY_PROGRESS + (u32)k, want[k]);       /* Pro open, all locales and tracks */
    give_cups(&a, CLASS_PRO);
    give_cups(&a, CLASS_ELITE);
    for (k = 0; k < 5; k++) want[P_CUPS + 3 * k + 1] = want[P_CUPS + 3 * k + 2] = 1;
    check_progress(&a, want, "prepared");
    CHECK(!play_choose(&a, &k_elite));
    crc = cup(&a, &k_pro, 3, 1, LONG_RACE, &seen, crc);
    want[P_CUPS + 3 * 5 + 1] = 1;
    want[P_CLASS] = 2;
    check_progress(&a, want, "sixth cup of Pro");
    CHECK_EQ(psx_ram_r8(a.p, ALL_CUPS_WON), 0);
    crc = cup(&a, &k_elite, 3, 1, LONG_RACE, &seen, crc);
    want[P_CUPS + 3 * 5 + 2] = 1;
    check_progress(&a, want, "sixth cup of Elite");
    CHECK_EQ(psx_ram_r8(a.p, ALL_CUPS_WON), 1);
    CHECK(seen & 1u << (SCREEN_SHOWCASE / 100));             /* the game shows the film of the Grand Champion */
    showcase(&a, 4);
    /* the Legend of Mardi Gras in Elite: the lower classes too */
    crc = cup(&a, &k_legend, 3, 1, LONG_RACE, &seen, crc);
    want[P_CUPS + 3 * 5] = want[P_CUPS + 3 * 5 + 1] = want[P_CUPS + 3 * 5 + 2] = 2;
    check_progress(&a, want, "Legend beaten");
    crc = cup(&a, &k_wild, 3, 1, LONG_RACE, &seen, crc);
    want[P_CUPS + 3 * 6 + 2] = 1;
    check_progress(&a, want, "Wild Card Cup");
    crc = cup(&a, &k_ea, 6, 1, LONG_RACE, &seen, crc);
    want[P_VEHICLES] = 1;                                    /* EA Sports Car */
    check_progress(&a, want, "EA Cup");
    end(&a);
    return crc;
}

u32 test_play_modes(void)
{
    static const struct { play_mode m; int racers, place; } k_races[] = {
        { { KIND_SINGLE, CLASS_KID, 0, 1 }, 6, 6 },
        { { KIND_SINGLE, CLASS_ROOKIE, 1, 2 }, 6, 3 },
        { { KIND_SINGLE_CYBER, CLASS_ROOKIE, 2, 0 }, 6, 2 },
        { { KIND_TIME_TRIAL, CLASS_ROOKIE, 3, 1 }, 1, 1 },
        { { KIND_SHOWDOWN, CLASS_ROOKIE, 0, 0 }, 2, 1 }
    };
    static const play_mode k_silver = { KIND_CUP, CLASS_ROOKIE, 1, 0 }, k_team = { KIND_CUP_CYBER, CLASS_ROOKIE, 0, 0 };
    u8 want[PLAY_PROGRESS_SIZE] = { 0 };
    nr_app a;
    u32 crc = 0, seen, k;
    if (!begin(&a, NULL, false)) { nr_app_shutdown(&a); return 0; }
    for (k = 0; k < sizeof(k_races) / sizeof(k_races[0]); k++) crc = single(&a, &k_races[k].m, k_races[k].racers, k_races[k].place, crc);
    check_progress(&a, want, "single races");
    /* second place: a silver trophy, a record, and nothing opens */
    crc = cup(&a, &k_silver, 3, 2, LONG_RACE, &seen, crc);
    check_progress(&a, want, "silver");
    CHECK_EQ(psx_ram_r8(a.p, CUP_RECORD(1, CLASS_ROOKIE) + TROPHY), 1);
    CHECK(!(seen & 1u << (SCREEN_UNLOCKED / 100)));
    /* with a Cyber Driver: the table of the teams, and a win counts like one alone */
    crc = cup(&a, &k_team, 3, 1, LONG_RACE, &seen, crc);
    CHECK(psx_ram_r32(a.p, TEAM_RECORDS) != 0);
    CHECK_EQ(psx_ram_r8(a.p, TEAM_RECORDS + 0xD), 0);
    want[P_CUPS] = want[P_BONUS] = 1;
    check_progress(&a, want, "team");
    end(&a);
    return crc;
}

u32 test_play_modes2(void)
{
    static const struct { play_mode m; int racers, place; } k_races[] = {
        { { KIND2_SINGLE, CLASS_ROOKIE, 0, 0 }, 6, 1 },
        { { KIND2_COOP, CLASS_ROOKIE, 1, 1 }, 6, 2 },
        { { KIND2_CYBER, CLASS_ROOKIE, 2, 2 }, 6, 1 },
        { { KIND2_TIME_TRIAL, CLASS_ROOKIE, 3, 0 }, 2, 1 },
        { { KIND2_SHOWDOWN, CLASS_ROOKIE, 0, 1 }, 2, 1 }
    };
    static const play_mode k_coop = { KIND2_CUP_COOP, CLASS_ROOKIE, 1, 0 }, k_cup = { KIND2_CUP, CLASS_ROOKIE, 0, 0 };
    /* Pro, both locales, the three bonus tracks */
    static const u8 k_fast[5] = { 1, 2, 1, 1, 1 };
    u8 want[PLAY_PROGRESS_SIZE] = { 0 };
    nr_app a;
    u32 crc = 0, seen, k;
    if (!begin(&a, NULL, true)) { nr_app_shutdown(&a); return 0; }
    for (k = 0; k < sizeof(k_races) / sizeof(k_races[0]); k++) crc = single(&a, &k_races[k].m, k_races[k].racers, k_races[k].place, crc);
    check_progress(&a, want, "two players, single races");
    crc = cup(&a, &k_coop, 3, 1, LONG_RACE, &seen, crc);     /* first and second: gold as a pair */
    CHECK_EQ(psx_ram_r8(a.p, TEAM_RECORDS + 0x120 + 0xD), 0);
    want[P_CUPS + 3] = want[P_BONUS] = 1;
    check_progress(&a, want, "a pair");
    /* a championship of Rookie under the time of the Fast Track, for player 1 and player 2 */
    crc = cup(&a, &k_cup, 3, 1, 0, &seen, crc);
    memcpy(want, k_fast, sizeof(k_fast));
    want[P_CUPS] = 1;
    check_progress(&a, want, "Fast Track");
    CHECK_EQ(psx_ram_r8(a.p, CUP_RECORD(0, CLASS_ROOKIE) + TROPHY), 0);
    CHECK_EQ(psx_ram_r8(a.p, CUP_RECORD(0, CLASS_ROOKIE) + 28 + TROPHY), 1);        /* the silver of player 2 */
    end(&a);
    return crc;
}
