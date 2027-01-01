#include "check.h"
#include "play.h"
#include "test_play.h"
#include "../src/common/common.h"
#include "../src/common/paths.h"
#include "../src/app/savestate.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#define rm_dir _rmdir
#else
#include <unistd.h>
#define rm_dir rmdir
#endif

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

/* Each of the nine is on its track from its class on, is picked up by driving
 * through it, becomes the player's after the race, and is not there again. */
u32 test_play_hidden(void)
{
    static const struct { int locale, track, racing_class, actor, cover; } k_where[9] = {       /* by bit: roster id 47 + bit */
        { 0, 1, CLASS_ROOKIE, 29, 0 }, { 3, 2, CLASS_ROOKIE, 56, 0 }, { 4, 0, CLASS_PRO, 42, 0 }, { 1, 2, CLASS_ROOKIE, 48, 0 }, { 2, 0, CLASS_ROOKIE, 13, 0 },
        { 3, 1, CLASS_ROOKIE, 14, 0 }, { 5, 1, CLASS_PRO, 13, 0 }, { 1, 0, CLASS_PRO, 74, 0 }, { 2, 2, CLASS_PRO, 57, 79 }       /* the last one comes out when actor 79 is broken */
    };
    static const char k_card[] = "nrtest_hidden.mcd";
    u8 want[PLAY_PROGRESS_SIZE] = { 1, 2, 1, 1, 1 };
    char card[1024];
    nr_app a;
    u32 crc = 0, seen;
    int k;
    nr_data_path(card, sizeof(card), k_card);
    remove(card);
    if (!begin(&a, k_card, false)) { nr_app_shutdown(&a); return 0; }
    for (k = 0; k < 5; k++) psx_ram_w8(a.p, PLAY_PROGRESS + (u32)k, want[k]);       /* Pro open, all locales and tracks */
    for (k = -1; k < 9; k++) {
        play_mode m = { KIND_SINGLE, CLASS_ROOKIE, 1, 0 };                        /* first Night Flight in Rookie: nothing there */
        u32 found;
        if (k >= 0) { m.racing_class = k_where[k].racing_class; m.locale = k_where[k].locale; m.track = k_where[k].track; }
        if (!play_choose(&a, &m)) { CHECK(!"no race"); break; }
        play_run(&a, 60);
        found = play_variable(&a, PLAY_FOUND);
        if (k < 0) CHECK(play_hidden(&a, 74) == 0);
        else {
            CHECK((play_hidden(&a, k_where[k].actor) != 0) == !k_where[k].cover);
            play_run(&a, 300);
            CHECK(play_pick_up(&a, k_where[k].actor, k_where[k].cover));
            CHECK_EQ(play_variable(&a, PLAY_FOUND), found | 1u << k);
            want[P_VEHICLES + 1 + k] = 1;
            fprintf(stderr, "  vehicle %d: found at field %u, bits %X\n", 47 + k, (unsigned)a.frame, (unsigned)play_variable(&a, PLAY_FOUND));
        }
        CHECK(play_finish(&a, 1, LONG_RACE));
        CHECK(play_leave(&a));
        seen = 0;
        CHECK(!play_continue(&a, &seen));
        CHECK_EQ((seen >> (SCREEN_UNLOCKED / 100)) & 1, k >= 0);
        check_progress(&a, want, "hidden vehicle");
    }
    crc = crc_kept(&a, crc);
    /* found already: not on the track any more */
    {
        static const play_mode k_again = { KIND_SINGLE, CLASS_ROOKIE, 0, 1 };
        CHECK(play_choose(&a, &k_again));
        play_run(&a, 60);
        CHECK(play_hidden(&a, 29) == 0);
    }
    end(&a);
    /* and they are on the card */
    if (begin(&a, k_card, false)) check_progress(&a, want, "vehicles on the card");
    end(&a);
    remove(card);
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

/* two people on a split screen, four laps, each with a controller of its own */
u32 test_play_drive2(void)
{
    static const play_mode k_mode = { KIND2_SINGLE, CLASS_ROOKIE, 0, 0 };
    play_result r[NR_GS_RACERS_MAX];
    nr_app a;
    u32 crc = 0, seen = 0, from, last = 0;
    int n, i, k, humans = 0;
    if (begin(&a, NULL, true) && play_choose(&a, &k_mode)) {
        CHECK_EQ(psx_ram_r8(a.p, PLAY_PLAYERS), 2);
        from = (u32)a.frame;
        CHECK(play_drive(&a, 40000));
        from = (u32)a.frame - from;
        CHECK(play_leave(&a));
        n = play_results(&a, r);
        CHECK_EQ(n, 6);
        for (k = 1; k <= n; k++) {                           /* in the order of the places */
            for (i = 0; i < n && r[i].place != k; i++) { }
            CHECK(i < n);
            if (i == n) continue;
            CHECK(r[i].time >= last && r[i].best_lap > 0 && r[i].time / 4 >= r[i].best_lap);
            last = r[i].time;
            if (r[i].driver == 255) continue;
            humans |= 1 << r[i].driver;
            fprintf(stderr, "  player %d: 4 laps in %u.%02u s, best %u.%02u s, place %d of %d\n", r[i].driver + 1, r[i].time / 100, r[i].time % 100, r[i].best_lap / 100, r[i].best_lap % 100, k, n);
            CHECK(r[i].time * 6 / 10 < from);
        }
        CHECK_EQ(humans, 3);
        crc = crc_results(&a, crc);
        CHECK(!play_continue(&a, &seen));
        crc = crc_kept(&a, crc);
    } else CHECK(!"no race");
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

/* ------------------------------------------------------------ the controls */

#define RACER_PRIZE 0x338u                                   /* s8: the power-up held, -1 none */
#define RACER_FLAGS 0x198u                                   /* u16: 10h back on the road */
#define DRIVER_GAUGE 0x58u                                   /* of the record the car has at +E0h: the speedometer, 1 or 2 */
#define RACE_CLOCK  0x800AF748u
#define CAMERA      0x800AF8C0u

typedef struct {
    float turned, ahead;                                     /* degrees to the right, metres along the way it looked */
    int speed, prize, camera, gauge;
    u32 flags, clock, car, picture, voices;                  /* car: CRC of where it is; flags: every one seen */
} what_happened;

static u32 sounding(const psx *p, u32 start[24])
{
    u32 n = 0;
    int i;
    for (i = 0; i < 24; i++) if (p->spu.v[i].adsr_vol > 0) start[n++] = p->spu.v[i].start_addr;
    return n;
}

/* the same moment of the race again, with these buttons held for so long */
static what_happened hold_buttons(nr_app *a, const char *state, u16 buttons, int stick, int fields, int prize, const u32 *usual, u32 usual_n)
{
    what_happened w;
    nr_gamestate gs;
    u32 me, now[24], n, i, k, driver;
    s32 m[9], at[3];
    float way, was;
    memset(&w, 0, sizeof(w));
    a->pad_shock[0] = stick >= 0;
    a->pad_stick[0][0] = a->pad_stick[0][1] = a->pad_stick[0][3] = 0x80;
    a->pad_stick[0][2] = (u8)(stick >= 0 ? stick : 0x80);
    a->pad_pressed[0] = 0;
    CHECK(nr_app_load_state(a, state));
    if (!nr_gamestate_read(a->p, 0, &gs)) { CHECK(!"no race"); return w; }
    me = nr_gamestate_racer(a->p, gs.car);
    if (prize >= 0) psx_ram_w8(a->p, me + RACER_PRIZE, (u8)prize);
    for (i = 0; i < 9; i++) m[i] = (s32)psx_ram_r32(a->p, gs.car + NR_GS_OBJ_MATRIX + 4 * i);
    for (i = 0; i < 3; i++) at[i] = (s32)psx_ram_r32(a->p, gs.car + NR_GS_OBJ_POS + 4 * i);
    was = atan2f((float)m[6], (float)m[8]);
    a->pad_pressed[0] = buttons;
    while (fields-- > 0) {
        nr_app_frame(a);
        w.flags |= psx_ram_r16(a->p, me + RACER_FLAGS);
        if (!usual) continue;
        n = sounding(a->p, now);
        for (i = 0; i < n; i++) {
            for (k = 0; k < usual_n && usual[k] != now[i]; k++) { }
            w.voices += k == usual_n;
        }
    }
    for (i = 0; i < 3; i++) w.ahead += (float)((s32)psx_ram_r32(a->p, gs.car + NR_GS_OBJ_POS + 4 * i) - at[i]) * (float)m[6 + i] / 65536.0f / NR_GS_UNITS_PER_M;
    for (i = 6; i < 9; i++) m[i] = (s32)psx_ram_r32(a->p, gs.car + NR_GS_OBJ_MATRIX + 4 * i);
    way = (atan2f((float)m[6], (float)m[8]) - was) * 57.29578f;
    w.turned = way > 180.0f ? way - 360.0f : way < -180.0f ? way + 360.0f : way;
    driver = psx_ram_r32(a->p, gs.car + 0xE0);
    w.speed = psx_ram_r16(a->p, gs.car + NR_GS_CAR_SPEED);
    w.prize = (s8)psx_ram_r8(a->p, me + RACER_PRIZE);
    w.camera = (int)psx_ram_r32(a->p, CAMERA);
    w.gauge = (int)psx_ram_r32(a->p, driver + DRIVER_GAUGE);
    w.clock = psx_ram_r32(a->p, RACE_CLOCK);
    w.car = nr_crc32(nr_crc32(0, psx_ram_ptr(a->p, gs.car + NR_GS_OBJ_MATRIX), 48), psx_ram_ptr(a->p, gs.car + NR_GS_CAR_SPEED), 2);
    w.picture = nr_crc32(0, a->p->gpu.vram, PSX_VRAM_W * PSX_VRAM_H * 2);
    return w;
}

/* how far the car comes in ten fields */
static float car_runs(nr_app *a)
{
    s32 at[3];
    float d = 0.0f;
    nr_gamestate gs;
    int i;
    if (!nr_gamestate_read(a->p, 0, &gs)) return -1.0f;
    for (i = 0; i < 3; i++) at[i] = (s32)psx_ram_r32(a->p, gs.car + NR_GS_OBJ_POS + 4u * (u32)i);
    play_run(a, 10);
    for (i = 0; i < 3; i++) d += fabsf((float)((s32)psx_ram_r32(a->p, gs.car + NR_GS_OBJ_POS + 4u * (u32)i) - at[i]));
    return d;
}

/* The twelve things a player can do in a race, each on its button, through the
 * registers of the controller port as on the console: the same moment of a race
 * again and again, against the one where only the accelerator is held. */
u32 test_play_controls(void)
{
    static const play_mode k_race = { KIND_SINGLE, CLASS_ROOKIE, 0, 0 };
    static const char k_state[] = "nrtest_controls.nrs", k_start[] = "nrtest_controls2.nrs";
    enum { N = 40 };
    what_happened go, close_by, w, half;
    u32 usual[24 * 8], usual_n = 0;
    nr_app a;
    int k, seen = 0;
    if (!begin(&a, NULL, false)) { nr_app_shutdown(&a); return 0; }
    CHECK(play_choose(&a, &k_race));
    play_drive(&a, 330);                                                         /* the others are near */
    CHECK(nr_app_save_state(&a, k_start));
    play_drive(&a, 170);
    {   /* a save state of the player, in the middle of a race: opened again it
         * goes on exactly as the race did */
        u32 on, again;
        nr_state_folder("nrtest_states");
        CHECK(nr_state_save(&a, 1));
        play_run(&a, 90);
        on = nr_crc32(nr_crc32(0, a.p->ram, PSX_RAM_SIZE), a.p->gpu.vram, PSX_VRAM_W * PSX_VRAM_H * 2);
        play_run(&a, 35);
        CHECK(nr_state_load(&a, 1));
        play_run(&a, 90);
        again = nr_crc32(nr_crc32(0, a.p->ram, PSX_RAM_SIZE), a.p->gpu.vram, PSX_VRAM_W * PSX_VRAM_H * 2);
        CHECK_EQ(on, again);
        CHECK(nr_state_load(&a, 1));
        nr_remove("nrtest_states/SLUS-01068_1.nrs");
        (void)rm_dir("nrtest_states");
        nr_state_folder(NULL);
    }
    CHECK(nr_app_save_state(&a, k_state));
    /* what sounds without any button but the accelerator */
    a.pad_pressed[0] = PLAY_CROSS;
    for (k = 0; k < N; k++) {
        u32 now[24], n, i, j;
        nr_app_frame(&a);
        n = sounding(a.p, now);
        for (i = 0; i < n; i++) {
            for (j = 0; j < usual_n && usual[j] != now[i]; j++) { }
            if (j == usual_n && usual_n < NR_ARRAY_COUNT(usual)) usual[usual_n++] = now[i];
        }
    }
    go = hold_buttons(&a, k_state, PLAY_CROSS, -1, N, -1, usual, usual_n);
    CHECK_EQ(go.voices, 0);
    CHECK(go.ahead > 10.0f);
    w = hold_buttons(&a, k_state, PLAY_CROSS, -1, N, -1, usual, usual_n);
    CHECK(w.car == go.car && w.picture == go.picture);                           /* the same again */
/* the same way, but for what another picture takes of the console's time */
#define SAME_WAY(x, y) (fabsf((x).turned - (y).turned) < 1.5f && fabsf((x).ahead - (y).ahead) < 4.0f)
#define SAY(what) fprintf(stderr, "  %-12s %3d mph, %5.1f m, %6.1f degrees, prize %d, camera %d, gauge %d, flags %X, other voices %u\n", what, w.speed, (double)w.ahead, (double)w.turned, w.prize, w.camera, w.gauge, (unsigned)w.flags, (unsigned)w.voices)
    SAY("accelerate");
    w = hold_buttons(&a, k_state, 0, -1, N, -1, NULL, 0); SAY("nothing");
    CHECK(w.speed < go.speed);                                                   /*  1 accelerate */
    half = w;
    w = hold_buttons(&a, k_state, PLAY_SQUARE, -1, N, -1, NULL, 0); SAY("brake");
    CHECK(w.speed + 10 < half.speed);                                            /*  2 brake, and backwards: below */
    w = hold_buttons(&a, k_state, PLAY_CROSS | PLAY_LEFT, -1, N, -1, NULL, 0); SAY("left");
    CHECK(w.turned < go.turned - 5.0f);                                          /*  3 left */
    w = hold_buttons(&a, k_state, PLAY_CROSS | PLAY_RIGHT, -1, N, -1, NULL, 0); SAY("right");
    CHECK(w.turned > go.turned + 5.0f);                                          /*  4 right */
    w = hold_buttons(&a, k_state, PLAY_CROSS, -1, N, 3, NULL, 0); SAY("prize kept");
    k = w.prize;
    w = hold_buttons(&a, k_state, PLAY_CROSS | PLAY_R2, -1, N, 3, NULL, 0); SAY("power-up");
    CHECK(k == 3 && w.prize == -1 && w.speed >= go.speed && w.ahead > go.ahead); /*  5 the power-up: used, and this kind pushes */
    w = hold_buttons(&a, k_state, PLAY_CROSS | PLAY_TRIANGLE, -1, N, -1, NULL, 0); SAY("reset");
    CHECK(w.speed < 60 && w.ahead < go.ahead / 2);                               /*  6 back on the road, from a stop */
    w = hold_buttons(&a, k_state, PLAY_CROSS | PLAY_L1, -1, N, -1, NULL, 0); SAY("gauge");
    CHECK(w.gauge != go.gauge && SAME_WAY(w, go) && w.picture != go.picture);    /*  7 the speedometer */
    w = hold_buttons(&a, k_state, PLAY_CROSS | PLAY_L2, -1, N, -1, NULL, 0); SAY("camera");
    CHECK(w.camera == go.camera + 1 && SAME_WAY(w, go) && w.picture != go.picture); /* 8 */
    hold_buttons(&a, k_state, PLAY_CROSS | PLAY_SELECT, -1, 10, -1, NULL, 0);
    a.pad_pressed[0] = PLAY_CROSS;
    play_run(&a, 20);
    CHECK_EQ(psx_ram_r32(a.p, CAMERA), go.camera + 1);                           /*  ... and with Select, when it is let go */
    close_by = hold_buttons(&a, k_start, PLAY_CROSS, -1, N, -1, NULL, 0);
    w = hold_buttons(&a, k_start, PLAY_CROSS | PLAY_R1, -1, N, -1, NULL, 0); SAY("mirror");
    CHECK(SAME_WAY(w, close_by) && w.picture != close_by.picture);                     /*  9 the mirror, while it is held */
    w = hold_buttons(&a, k_state, PLAY_CIRCLE, -1, 320, -1, NULL, 0); SAY("brake only");
    CHECK(w.speed < 5 && w.ahead > go.ahead);                                    /* 10 the other brake: to a stop, never backwards */
    w = hold_buttons(&a, k_state, PLAY_CROSS | PLAY_UP, -1, N, -1, usual, usual_n); SAY("horn");
    CHECK(SAME_WAY(w, go) && w.voices > 0);                                      /* 11 the horn */
    w = hold_buttons(&a, k_state, PLAY_START, -1, 8, -1, NULL, 0);                 /* 12 pause ... */
    play_run(&a, 20);
    CHECK(car_runs(&a) == 0);
    play_press(&a, PLAY_CROSS, 1);                                               /* the first line of its menu */
    play_run(&a, 20);
    CHECK(car_runs(&a) > 0);                                                     /* ... and on */
    /* the brake held from a stop on: backwards */
    half = hold_buttons(&a, k_state, PLAY_SQUARE, -1, 200, -1, NULL, 0);
    w = hold_buttons(&a, k_state, PLAY_SQUARE, -1, 320, -1, NULL, 0); SAY("reverse");
    CHECK(half.speed < 5 && w.ahead < half.ahead - 10.0f);
    /* a DualShock: the further the stick, the more it turns; the motors with a crash */
    a.pad_motor_set = 0;
    half = hold_buttons(&a, k_state, PLAY_CROSS, 0x80 - 50, N, -1, NULL, 0);
    w = half; SAY("stick half");
    w = hold_buttons(&a, k_state, PLAY_CROSS, 0, N, -1, NULL, 0); SAY("stick left");
    CHECK(w.turned < half.turned - 2.0f && half.turned < go.turned - 2.0f);
    w = hold_buttons(&a, k_state, PLAY_CROSS, 0xFF, N, -1, NULL, 0); SAY("stick right");
    CHECK(w.turned > go.turned + 5.0f);
    for (k = 0; k < 300; k++) { nr_app_frame(&a); seen |= (a.pad_motor[0][0] ? 1 : 0) | (a.pad_motor[0][1] ? 2 : 0); }
    fprintf(stderr, "  motors set %u times, seen %d\n", (unsigned)a.pad_motor_set, seen);
    CHECK(a.pad_motor_set > 0 && seen);
#undef SAY
#undef SAME_WAY
    a.pad_pressed[0] = 0;
    remove(k_state); remove(k_start);
    end(&a);
    return 0;
}
