/* Save states of the player (app/savestate.c) and the dialogs that ask about
 * them (ui/ui.c), without a disc: what is kept and what is not, which one is
 * the last, damaged files and files of another build, every answer. */
#include "../src/app/savestate.h"
#include "../src/launcher/l10n.h"
#include "../src/ui/ui.h"
#include "check.h"

#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#define rm_dir _rmdir
#else
#include <unistd.h>
#define rm_dir rmdir
#endif

#define DIR "savestate-test"

int g_pass, g_fail, g_skip;

static nr_state_slot g_s[NR_STATE_ALL];

static void clean(void)
{
    int i;
    for (i = 0; i < NR_STATE_ALL; i++) {
        char path[1300];
        nr_state_path(i, path, sizeof(path));
        nr_remove(path);
    }
}

/* changes one byte of a file of the folder */
static void spoil(int slot, long at)
{
    char path[1300];
    u8 *d = NULL;
    long n;
    nr_state_path(slot, path, sizeof(path));
    n = nr_read_file_limited(path, &d, 1u << 26);
    CHECK(n > at);
    if (n > at) { d[at] ^= 0x55; CHECK(nr_write_file(path, d, (size_t)n)); }
    free(d);
}

static void set_time(int slot, u32 t, u32 layout)
{
    static const u8 none[4];
    char path[1300];
    u8 *d = NULL;
    long n;
    const size_t front = 256 + NR_STATE_PIC_W * NR_STATE_PIC_H * 3;
    u32 c;
    nr_state_path(slot, path, sizeof(path));
    n = nr_read_file_limited(path, &d, 1u << 26);
    CHECK(n > (long)front);
    if (n > (long)front) {
        nr_wr32(d + 0x10, t); nr_wr32(d + 0x14, 0);
        if (layout) nr_wr32(d + 8, layout);
        c = nr_crc32(nr_crc32(nr_crc32(0, d, 0x20), none, 4), d + 0x24, front - 0x24);
        nr_wr32(d + 0x20, c);
        CHECK(nr_write_file(path, d, (size_t)n));
    }
    free(d);
}

static bool has(const u8 *d, long n, const char *s)
{
    const size_t l = strlen(s);
    long i;
    for (i = 0; i + (long)l <= n; i++) if (d[i] == (u8)s[0] && memcmp(d + i, s, l) == 0) return true;
    return false;
}

static void test_states(void)
{
    static const char k_mine[] = "savestate-card-mine.mcr", k_other[] = "savestate-card-other.mcr";
    nr_app a;
    int order[NR_STATE_ALL], n;
    char path[1300];
    u8 *d = NULL;
    long len;
    memset(&a, 0, sizeof(a));
    a.p = psx_create();
    CHECK(a.p != NULL);
    if (!a.p) return;
    nr_strlcpy(a.report.exe_sha1, "0123456789abcdef0123456789abcdef01234567", sizeof(a.report.exe_sha1));
    nr_state_folder(DIR);
    clean();
    nr_remove(k_mine); nr_remove(k_other);

    nr_state_scan(&a, g_s);
    CHECK_EQ(nr_state_order(g_s, order), 0);
    CHECK(!nr_state_load(&a, 1));

    /* what comes back, and what does not: the memory card */
    hle_set_memcard(a.p, 0, k_mine);
    a.p->ram[0x1234] = 77; a.p->gpu.vram[5] = 0x1234; a.p->spu.ram[9] = 3; a.p->cpu.r[7] = 99;
    a.frame = 1000;
    a.pad_pressed[0] = 0x4000;
    a.opt.gfx.widescreen = true;
    nr_strlcpy(a.opt.language, "my-language", sizeof(a.opt.language));
    CHECK(nr_state_save(&a, 3));
    hle_set_memcard(a.p, 0, k_other);
    a.p->ram[0x1234] = 1; a.p->gpu.vram[5] = 0; a.p->spu.ram[9] = 0; a.p->cpu.r[7] = 0;
    a.frame = 5; a.pad_pressed[0] = 0;
    CHECK(nr_state_load(&a, 3));
    CHECK(a.p->ram[0x1234] == 77 && a.p->gpu.vram[5] == 0x1234 && a.p->spu.ram[9] == 3 && a.p->cpu.r[7] == 99);
    CHECK(a.frame == 1000 && a.pad_pressed[0] == 0x4000);
    nr_remove(k_mine);
    hle_flush_memcards(a.p);
    CHECK(!nr_file_exists(k_mine));                       /* the card in use is the one of now */
    nr_state_path(3, path, sizeof(path));
    len = nr_read_file_limited(path, &d, 1u << 26);
    CHECK(len > 0 && has(d, len, "my-language") && !has(d, len, "savestate-card"));
    free(d);

    nr_state_scan(&a, g_s);
    CHECK(g_s[3].used && g_s[3].fits && g_s[3].wide && g_s[3].time > 1000000000u && strlen(g_s[3].date) == 16);
    CHECK(!g_s[1].used && !g_s[0].used);

    /* the last one comes first; the automatic one before is kept */
    a.p->ram[0x1234] = 10; CHECK(nr_state_save(&a, NR_STATE_AUTO));
    set_time(NR_STATE_AUTO, 4000, 0);
    a.p->ram[0x1234] = 11; CHECK(nr_state_save(&a, NR_STATE_AUTO));
    set_time(NR_STATE_AUTO, 9000, 0);
    set_time(3, 5000, 0);
    nr_state_scan(&a, g_s);
    n = nr_state_order(g_s, order);
    CHECK(n == 3 && order[0] == NR_STATE_AUTO && order[1] == 3 && order[2] == NR_STATE_BEFORE);
    CHECK(nr_state_load(&a, order[2]) && a.p->ram[0x1234] == 10);
    CHECK(nr_state_load(&a, order[0]) && a.p->ram[0x1234] == 11);

    /* a damaged picture, a damaged snapshot, another build, another disc: not
     * opened, and the machine stays as it is */
    spoil(3, 300);
    nr_state_scan(&a, g_s);
    CHECK(g_s[3].used && !g_s[3].fits && !nr_state_load(&a, 3));
    spoil(NR_STATE_BEFORE, 2000000);
    CHECK(!nr_state_load(&a, NR_STATE_BEFORE));
    set_time(NR_STATE_AUTO, 9000, psx_state_layout() + 1);
    nr_state_scan(&a, g_s);
    CHECK(g_s[0].used && !g_s[0].fits && !nr_state_load(&a, 0));
    set_time(NR_STATE_AUTO, 9000, psx_state_layout());
    a.report.exe_sha1[0] = 'f';
    nr_state_scan(&a, g_s);
    CHECK(!g_s[0].fits && !nr_state_load(&a, 0));
    CHECK(a.p->ram[0x1234] == 11);

    /* a game that stopped is not saved */
    a.p->halted = true;
    CHECK(!nr_state_save(&a, 5));
    nr_state_path(5, path, sizeof(path));
    CHECK(!nr_file_exists(path));
    clean();
    CHECK(rm_dir(DIR) == 0);
    psx_destroy(a.p);
    nr_remove(k_mine); nr_remove(k_other);
}

static bool visible(nr_ui *u, int w, int h) { return nr_ui_render(u, w, h, 0); }

static nr_ui_answer click(nr_ui *u, const nr_ui_box *b)
{
    return nr_ui_dialog_mouse(u, ((float)b->x + (float)b->w / 2.0f) / (float)u->cv.w, ((float)b->y + (float)b->h / 2.0f) / (float)u->cv.h, true);
}

static void test_dialogs(void)
{
    static const nr_ui_answer want[NR_UI_ROWS] = { UI_ANSWER_SAVE_CLOSE, UI_ANSWER_SAVE_STAY, UI_ANSWER_DISCARD, UI_ANSWER_BACK };
    static u32 pic[4] = { 0xFF0000FFu, 0xFF00FF00u, 0xFFFF0000u, 0xFFFFFFFFu };
    nr_ui u;
    int i, k, l;
    nr_ui_init(&u);
    CHECK(!visible(&u, 960, 720));
    CHECK(nr_ui_dialog_key(&u, UI_KEY_ACCEPT) == UI_ANSWER_NONE);

    /* close? Yes is chosen; the arrows go to No; Esc is No */
    nr_ui_open(&u, UI_DIALOG_QUIT);
    CHECK(visible(&u, 960, 720));
    CHECK(nr_ui_dialog_key(&u, UI_KEY_ACCEPT) == UI_ANSWER_YES && u.dialog == UI_DIALOG_NONE);
    nr_ui_open(&u, UI_DIALOG_QUIT);
    CHECK(nr_ui_dialog_key(&u, UI_KEY_RIGHT) == UI_ANSWER_NONE && nr_ui_dialog_key(&u, UI_KEY_ACCEPT) == UI_ANSWER_NO);
    nr_ui_open(&u, UI_DIALOG_QUIT);
    CHECK(nr_ui_dialog_key(&u, UI_KEY_BACK) == UI_ANSWER_NO);

    /* save? four answers, by keys and by the mouse; the slot changes without closing */
    u.pic = pic; u.pic_w = u.pic_h = 2; u.more = true;
    nr_strlcpy(u.state, "Slot 1 - 2027-01-01 15:04", sizeof(u.state));
    for (i = 0; i < NR_UI_ROWS; i++) {
        nr_ui_open(&u, UI_DIALOG_SAVE);
        for (k = 0; k < i; k++) CHECK(nr_ui_dialog_key(&u, UI_KEY_DOWN) == UI_ANSWER_NONE);
        CHECK(nr_ui_dialog_key(&u, UI_KEY_ACCEPT) == want[i]);
        nr_ui_open(&u, UI_DIALOG_SAVE);
        CHECK(nr_ui_dialog_mouse(&u, 0.5f, 0.5f, true) == UI_ANSWER_NONE);      /* not drawn yet: nowhere to click */
        CHECK(visible(&u, 1280, 720));
        CHECK(click(&u, &u.prev) == UI_ANSWER_PREV && click(&u, &u.next) == UI_ANSWER_NEXT && u.dialog == UI_DIALOG_SAVE);
        CHECK(click(&u, &u.row[i]) == want[i] && u.dialog == UI_DIALOG_NONE);
    }
    nr_ui_open(&u, UI_DIALOG_SAVE);
    CHECK(nr_ui_dialog_key(&u, UI_KEY_LEFT) == UI_ANSWER_PREV && nr_ui_dialog_key(&u, UI_KEY_RIGHT) == UI_ANSWER_NEXT);
    CHECK(nr_ui_dialog_key(&u, UI_KEY_BACK) == UI_ANSWER_BACK);

    /* open the last one? with one state there is nothing to go through */
    u.more = false;
    nr_ui_open(&u, UI_DIALOG_OPEN);
    CHECK(nr_ui_dialog_key(&u, UI_KEY_LEFT) == UI_ANSWER_NONE && nr_ui_dialog_key(&u, UI_KEY_ACCEPT) == UI_ANSWER_YES);
    nr_ui_open(&u, UI_DIALOG_OPEN);
    CHECK(nr_ui_dialog_key(&u, UI_KEY_BACK) == UI_ANSWER_NO);

    /* in every language and in small and large windows every line is inside */
    u.more = true;
    for (l = 0; l < l10n_count(); l++) {
        static const int size[][2] = { { 320, 240 }, { 426, 240 }, { 640, 480 }, { 1920, 1080 }, { 500, 900 } };
        l10n_set(l);
        for (i = 0; i < (int)NR_ARRAY_COUNT(size); i++)
            for (k = UI_DIALOG_QUIT; k <= UI_DIALOG_OPEN; k++) {
                int r;
                nr_ui_open(&u, (nr_ui_dialog)k);
                CHECK(visible(&u, size[i][0], size[i][1]));
                CHECK(u.cv.w == size[i][0] && u.cv.h == size[i][1]);
                for (r = 0; r < (k == UI_DIALOG_SAVE ? 4 : 2); r++)
                    CHECK(u.row[r].w > 20 && u.row[r].h > 8 && u.row[r].x >= 0 && u.row[r].y >= 0 && u.row[r].x + u.row[r].w <= u.cv.w && u.row[r].y + u.row[r].h <= u.cv.h);
            }
    }
    l10n_set(0);
    nr_ui_free(&u);
}

int main(void)
{
    nr_log_set_level((nr_log_level)0);
    test_states();
    test_dialogs();
    printf("savestate: %d checks, %d failures\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
