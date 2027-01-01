#define nr_mods_open security_mods_open
#define nr_mods_attach security_mods_attach
#define nr_mods_frame security_mods_frame
#define nr_mods_state_loaded security_mods_state_loaded
#define nr_mods_close security_mods_close
#define nr_mods_export_text security_mods_export_text
#include "../src/mods/mods.c"
#ifndef _WIN32
#include <unistd.h>
#endif
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)
/* a mod with two menu texts, in the RAM of p */
static nr_mods *two_texts(psx *p, const char *a, const char *b)
{
    nr_mods *m = (nr_mods *)calloc(1, sizeof(nr_mods));
    if (!m || !(m->fe = (fe_entry *)calloc(2, sizeof(fe_entry)))) { free(m); return NULL; }
    m->nfe = 2;
    m->p = p;
    m->fe[0].id = 1; m->fe[0].text = encode(a, true);
    m->fe[1].id = 2; m->fe[1].text = encode(b, true);
    place_texts(m, p);
    return m;
}

/* a snapshot that holds the texts of another translation: the game may still
 * point to them, so they stay, and the ones of now are found where they are */
static int test_texts_of_a_snapshot(void)
{
    psx *p = psx_create();
    u8 *before, *after;
    nr_mods *old, *now, *later;
    u32 was[2];
    const u8 *r;
    REQUIRE(p && (before = (u8 *)malloc(PSX_RAM_SIZE)) && (after = (u8 *)malloc(PSX_RAM_SIZE)));
    old = two_texts(p, "Alpha", "Beta");
    REQUIRE(old && old->fe[0].addr && old->fe[1].addr);
    was[0] = old->fe[0].addr; was[1] = old->fe[1].addr;
    memcpy(before, p->ram, PSX_RAM_SIZE);

    now = two_texts(p, "A longer alpha", "B");
    REQUIRE(now);
    memcpy(p->ram, before, PSX_RAM_SIZE);
    nr_mods_state_loaded(now, p);
    REQUIRE((r = psx_ram_ptr(p, was[0])) && strcmp((const char *)r, "Alpha") == 0);
    REQUIRE((r = psx_ram_ptr(p, was[1])) && strcmp((const char *)r, "Beta") == 0);
    REQUIRE((r = psx_ram_ptr(p, now->fe[0].addr)) && strcmp((const char *)r, "A longer alpha") == 0);
    REQUIRE((r = psx_ram_ptr(p, now->fe[1].addr)) && strcmp((const char *)r, "B") == 0);
    was[0] = now->fe[0].addr;
    memcpy(after, p->ram, PSX_RAM_SIZE);

    /* a snapshot of that one, opened by the next start: nothing is added */
    memset(p->ram, 0, PSX_RAM_SIZE);
    later = two_texts(p, "A longer alpha", "B");
    REQUIRE(later);
    memcpy(p->ram, after, PSX_RAM_SIZE);
    nr_mods_state_loaded(later, p);
    REQUIRE(later->fe[0].addr == was[0] && memcmp(p->ram, after, PSX_RAM_SIZE) == 0);

    /* and one that was taken without a translation */
    memset(p->ram, 0, PSX_RAM_SIZE);
    nr_mods_state_loaded(later, p);
    REQUIRE((r = psx_ram_ptr(p, later->fe[1].addr)) && strcmp((const char *)r, "B") == 0);
    nr_mods_close(old); nr_mods_close(now); nr_mods_close(later);
    free(before); free(after);
    psx_destroy(p);
    return 0;
}

/* messages of the executable: whole strings, also one right behind a pointer */
static int test_messages(void)
{
    psx *p = psx_create();
    nr_mods m = {0};
    exe_entry e[1] = { { NULL, NULL } };
    char o[] = "Road Sign", r[] = "Placa";
    u8 *at;
    REQUIRE(p && (at = psx_ram_ptr(p, 0x80010100u)) != NULL);
    e[0].orig = o; e[0].repl = r;
    m.ex = e; m.nex = 1;
    nr_wr32(at, 0x80038AF8u); strcpy((char *)at + 4, o);        /* after a pointer */
    strcpy((char *)at + 0x40, "A Road Sign");                     /* the end of another message */
    strcpy((char *)at + 0x80, "ABC"); memcpy(at + 0x83, o, sizeof(o));
    patch_exe_strings(&m, p, true);
    REQUIRE(strcmp((char *)at + 4, r) == 0);
    REQUIRE(strcmp((char *)at + 0x40, "A Road Sign") == 0);
    REQUIRE(strcmp((char *)at + 0x80, "ABCRoad Sign") == 0);
    psx_destroy(p);
    return 0;
}

int main(void)
{
    nr_mods m = {0};
    char *text;
    const char *catalog = "\xEF\xBB\xBF[fe]\n100 = Test\n100 = Duplicate\n2147483648 = Overflow\n101 = \\x00\n102 = \\xZZ\n103 = \xF0\x9F\x98\x80\n104 = valid\n";
    int i;
    const char *invalid[] = {"\\x00", "\\xGG", "\\x", "\\", "\xC0\xAF", "\xED\xA0\x80", "\xF4\x90\x80\x80", "\xE2\x82", "\xE4\xB8\xAD"};
    for (i = 0; i < (int)NR_ARRAY_COUNT(invalid); i++) REQUIRE(encode(invalid[i], false) == NULL);
    text = encode("a\\n\\x13\\\\\xC3\xA7", false);
    REQUIRE(text && strcmp(text, "a\n\x13\\c") == 0);
    free(text);
    REQUIRE(nr_write_file("security-text.txt", catalog, strlen(catalog)));
    load_text(&m, ".", "security-text.txt", "security-text.txt");
    REQUIRE(m.nfe == 2 && m.fe[0].id == 100 && m.fe[1].id == 104);
    for (i = 0; i < m.nfe; i++) free(m.fe[i].text);
    free(m.fe);
    remove("security-text.txt");
    REQUIRE(!nr_safe_relative_path(".", "../escape"));
    REQUIRE(!nr_safe_relative_path(".", "NUL.txt"));
    REQUIRE(!nr_safe_relative_path(".", "files/COM1"));
    REQUIRE(!nr_safe_relative_path(".", "/absolute"));
    REQUIRE(!nr_safe_relative_path(".", "a/../b"));
    REQUIRE(!nr_safe_relative_path(".", "C:\\bad"));
    REQUIRE(nr_safe_relative_path(".", "Language/user/text.txt"));
#ifndef _WIN32
    remove("security-link");
    REQUIRE(symlink("/tmp", "security-link") == 0);
    REQUIRE(!nr_safe_relative_path(".", "security-link/text.txt"));
    remove("security-link");
#endif
    if (test_texts_of_a_snapshot() || test_messages()) return 1;
    puts("mod security: passed");
    return 0;
}
