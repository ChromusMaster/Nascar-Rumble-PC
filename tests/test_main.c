/* Unit and integration tests.
 *
 *  Unit tests use only synthetic data created by the tests themselves.
 *  Data tests (game disc) run only when the environment variable NR_DISC
 *  points to the user's own NASCAR Rumble (USA) image; otherwise they are
 *  reported as SKIPPED. Golden values for data tests are hashes only. */
#include "../src/common/common.h"
#include "../src/disc/disc.h"
#include "../src/disc/gameid.h"
#include "../src/psx/psx.h"
#include "../src/native/geometry.h"
#include "../src/native/lighting.h"
#include "../src/formats/formats.h"
#include "../src/app/app.h"
#include "../src/app/audio_sync.h"
#include "../src/app/gamestate.h"
#include "../src/app/trackmesh.h"
#include "../src/render/swr.h"
#include "../src/render/pgxp.h"
#include "../src/render/gfx.h"
#include "../src/render/edgefilter.h"
#include "../src/render/film.h"
#include "../src/render/postfx.h"
#include "../src/disc/discsel.h"
#include "../src/mods/mods.h"
#include "../src/input/hidparse.h"
#include "../src/common/proc.h"
#include "../src/common/paths.h"
#include "../src/common/thread.h"
#include "step_check.h"
#include "check.h"
#include "test_play.h"
#include "../src/launcher/ltext.h"
#include "../src/launcher/l10n.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#define rmdir_compat(d) _rmdir(d)
#else
#include <unistd.h>
#define rmdir_compat(d) rmdir(d)
#endif

#ifndef NR_GOLDEN_FILE
#define NR_GOLDEN_FILE "golden_slus01068.txt"
#endif

int g_pass, g_fail, g_skip;

/* ---------------------------------------------------------------- helpers */

/* tiny MIPS encoders for test programs */
#define R_(op, rs, rt, rd, sa, fn) ((u32)(((u32)(op) << 26) | ((u32)(rs) << 21) | ((u32)(rt) << 16) | ((u32)(rd) << 11) | ((u32)(sa) << 6) | (fn)))
#define I_(op, rs, rt, imm) ((u32)(((u32)(op) << 26) | ((u32)(rs) << 21) | ((u32)(rt) << 16) | ((u32)(imm) & 0xFFFF)))
#define ADDIU(rt, rs, imm) I_(9, rs, rt, imm)
#define ORI(rt, rs, imm) I_(13, rs, rt, imm)
#define LUI(rt, imm) I_(15, 0, rt, imm)
#define LW(rt, off, base) I_(0x23, base, rt, off)
#define SW(rt, off, base) I_(0x2B, base, rt, off)
#define LWL(rt, off, base) I_(0x22, base, rt, off)
#define LWR(rt, off, base) I_(0x26, base, rt, off)
#define ADDU(rd, rs, rt) R_(0, rs, rt, rd, 0, 0x21)
#define ADD(rd, rs, rt) R_(0, rs, rt, rd, 0, 0x20)
#define DIV(rs, rt) R_(0, rs, rt, 0, 0, 0x1A)
#define DIVU(rs, rt) R_(0, rs, rt, 0, 0, 0x1B)
#define MFLO(rd) R_(0, 0, 0, rd, 0, 0x12)
#define MFHI(rd) R_(0, 0, 0, rd, 0, 0x10)
#define BEQ(rs, rt, off) I_(4, rs, rt, off)
#define BNE(rs, rt, off) I_(5, rs, rt, off)
#define JAL(t) ((u32)((3u << 26) | (((t) >> 2) & 0x3FFFFFF)))
#define JR(rs) R_(0, rs, 0, 0, 0, 8)
#define NOP 0u
#define BREAKI 0x0000000Du

static psx *new_machine(void)
{
    psx *p = psx_create();
    return p;
}

/* Loads a program at 0x80010000 and runs until it reaches a "jr ra" to the
 * sentinel return address or a cycle limit. */
static void run_prog(psx *p, const u32 *code, int n, u64 max_cycles)
{
    int i;
    for (i = 0; i < n; i++) psx_ram_w32(p, 0x80010000u + (u32)i * 4, code[i]);
    p->cpu.r[31] = 0x80020000u;   /* sentinel: an infinite loop "beq zero,zero,-1" */
    psx_ram_w32(p, 0x80020000u, BEQ(0, 0, -1));
    psx_ram_w32(p, 0x80020004u, NOP);
    p->cpu.cop0[C0_SR] = 0x40000000u; /* COP2 on, IRQs off */
    cpu_set_pc(p, 0x80010000u);
    {
        u64 end = p->cycles + max_cycles;
        while (p->cycles < end && (p->cpu.pc & 0x1FFFFFFF) != 0x00020000u) cpu_run(p, p->cycles + 1);
    }
}

/* ---------------------------------------------------------------- CPU */

static void test_cpu(void)
{
    psx *p = new_machine();
    fprintf(stderr, "[cpu]\n");
    {
        /* load delay slot: the instruction after a load sees the old value */
        u32 prog[] = {
            LUI(8, 0x8001), ORI(8, 8, 0x0100),       /* t0 = 0x80010100 */
            ADDIU(9, 0, 7),                            /* t1 = 7 */
            LW(9, 0, 8),                               /* t1 = [t0] (=0x1234) */
            ADDU(10, 9, 0),                            /* t2 = t1 (old value 7) */
            ADDU(11, 9, 0),                            /* t3 = t1 (new value)   */
            JR(31), NOP };
        psx_ram_w32(p, 0x80010100u, 0x1234);
        run_prog(p, prog, (int)NR_ARRAY_COUNT(prog), 1000);
        CHECK_EQ(p->cpu.r[10], 7);
        CHECK_EQ(p->cpu.r[11], 0x1234);
    }
    {
        /* branch delay slot executes; LWL/LWR unaligned load */
        u32 prog[] = {
            LUI(8, 0x8001), ORI(8, 8, 0x0101),
            ADDIU(12, 0, 0),
            BEQ(0, 0, 2), ADDIU(12, 12, 1),            /* delay slot runs */
            ADDIU(12, 12, 100),                        /* skipped */
            LWL(13, 3, 8), LWR(13, 0, 8),              /* unaligned word at 0x80010101 */
            NOP, JR(31), NOP };
        psx_ram_w32(p, 0x80010100u, 0x44332211u);
        psx_ram_w32(p, 0x80010104u, 0x88776655u);
        run_prog(p, prog, (int)NR_ARRAY_COUNT(prog), 1000);
        CHECK_EQ(p->cpu.r[12], 1);
        CHECK_EQ(p->cpu.r[13], 0x55443322u);
    }
    {
        /* DIV edge cases documented for the R3000A */
        u32 prog[] = {
            ADDIU(8, 0, -7), ADDIU(9, 0, 0), DIV(8, 9), MFLO(10), MFHI(11),
            LUI(8, 0x8000), ADDIU(9, 0, -1), DIV(8, 9), MFLO(12), MFHI(13),
            ADDIU(8, 0, 5), DIVU(8, 0), MFLO(14), MFHI(15),
            JR(31), NOP };
        run_prog(p, prog, (int)NR_ARRAY_COUNT(prog), 2000);
        CHECK_EQ(p->cpu.r[10], 1);              /* negative / 0 -> +1 */
        CHECK_EQ(p->cpu.r[11], (u32)-7);
        CHECK_EQ(p->cpu.r[12], 0x80000000u);    /* overflow case */
        CHECK_EQ(p->cpu.r[13], 0);
        CHECK_EQ(p->cpu.r[14], 0xFFFFFFFFu);
        CHECK_EQ(p->cpu.r[15], 5);
    }
    {
        /* ADD overflow raises exception 12 with EPC at the instruction */
        u32 prog[] = { LUI(8, 0x7FFF), ORI(8, 8, 0xFFFF), ADDIU(9, 0, 1), ADD(10, 8, 9), JR(31), NOP };
        int i;
        for (i = 0; i < 6; i++) psx_ram_w32(p, 0x80010000u + (u32)i * 4, prog[i]);
        p->cpu.cop0[C0_SR] = 0;
        cpu_set_pc(p, 0x80010000u);
        while ((p->cpu.pc & 0xFFFF) != 0x0080 && p->cycles < 1000000) cpu_run(p, p->cycles + 1);
        CHECK_EQ(p->cpu.pc, 0x80000080u);
        CHECK_EQ((p->cpu.cop0[C0_CAUSE] >> 2) & 0x1F, EXC_OV);
        CHECK_EQ(p->cpu.cop0[C0_EPC], 0x8001000Cu);
    }
    {
        char buf[96];
        cpu_disasm(0x80010000u, ADDIU(4, 29, 16), buf, sizeof(buf));
        CHECK(strcmp(buf, "addiu a0,sp,16") == 0);
    }
    psx_destroy(p);
}

/* ---------------------------------------------------------------- GTE */

static void test_native_geometry(void)
{
    nr_point16 a = {-32768, -32768}, b = {32767, -32768}, c = {-32768, 32767};
    nr_vector16 u = {-32768, 32767, 1}, v = {-32768, -32768, 2};
    nr_vector32 w = nr_cross16(u, v);
    CHECK_EQ(nr_orient2d(a, b, c), INT64_C(4294836225));
    CHECK_EQ(nr_orient2d(a, c, b), -INT64_C(4294836225));
    CHECK_EQ(nr_orient2d(a, b, b), 0);
    CHECK_EQ(w.x, 98302);
    CHECK_EQ(w.y, 32768);
    CHECK_EQ(w.z, 2147450880);
    {
        s16 m[3][3] = {{0, -4096, 0}, {4096, 0, 0}, {0, 0, 4096}};
        const s16 v3[3] = {2, -3, 4};
        const s32 tr[3] = {-1, 5, 6};
        nr_transform_result r = nr_transform_q12(m, v3, tr);
        CHECK_EQ(r.axis[0], 2 * 4096);
        CHECK_EQ(r.axis[1], 7 * 4096);
        CHECK_EQ(r.axis[2], 10 * 4096);
        CHECK_EQ(r.positive | r.negative, 0);
    }
    {
        s16 m[3][3] = {{4096, -4096, 0}, {-4096, 4096, 0}, {0, 0, 0}};
        const s16 v3[3] = {1, 1, 0};
        const s32 tr[3] = {INT32_MAX, INT32_MIN, 0};
        nr_transform_result r = nr_transform_q12(m, v3, tr);
        CHECK_EQ(r.positive, 3);
        CHECK_EQ(r.negative, 3);
        CHECK_EQ(r.axis[0], (s64)INT32_MAX * 4096);
        CHECK_EQ(r.axis[1], (s64)INT32_MIN * 4096);
    }
    {
        nr_point16 xy = {-6, 10};
        nr_projection p = nr_project_q16(xy, 512, 256, 160 * 65536, 120 * 65536);
        CHECK_EQ(p.scale, 32768);
        CHECK_EQ(p.x, 157 * 65536);
        CHECK_EQ(p.y, 125 * 65536);
        CHECK(!p.near_limit);
        p = nr_project_q16(xy, 0, 0, 0, 0);
        CHECK(p.near_limit);
        CHECK_EQ(p.scale, 0x1ffff);
        CHECK(nr_project_q16(xy, 128, 256, 0, 0).near_limit);
        CHECK(!nr_project_q16(xy, 129, 256, 0, 0).near_limit);
    }
}

static void test_native_lighting(void)
{
    psx_gte g;
    nr_color_mix mix = nr_mix_channel(10 * 65536, 30 * 16, 2048, 12);
    CHECK_EQ(mix.value, 20 * 65536);
    CHECK(!mix.clipped);
    CHECK_EQ(nr_mix_channel(1, 0, 1, 12).value, 0);
    CHECK_EQ(nr_mix_channel(0, 8, 1, 0).value, 32767);
    CHECK(nr_mix_channel(0, 8, 1, 0).clipped);
    CHECK_EQ(nr_light_channel(255, 4096), 255 * 65536);
    CHECK_EQ(nr_light_channel(1, -4096), -65536);
    CHECK_EQ(nr_square16(INT16_MIN), 1073741824);
    CHECK_EQ(nr_accumulate16(-10, -3, 4), -22);
    gte_reset(&g);
    gte_write_data(&g, 8, 2048);
    gte_write_data(&g, 9, (u32)-64);
    gte_write_data(&g, 10, 128);
    gte_write_data(&g, 11, 256);
    CHECK_EQ(gte_command(&g, 0x8003d), 5);
    CHECK_EQ(gte_read_data(&g, 25), (u32)-32);
    CHECK_EQ(gte_read_data(&g, 22), 0x080400);
    CHECK_EQ(gte_command(&g, 0x8003e), 5);
    CHECK_EQ(gte_read_data(&g, 25), (u32)-48);
    CHECK_EQ(gte_read_data(&g, 22), 0x0c0600);
    CHECK_EQ(gte_command(&g, 0x28), 5);
    CHECK_EQ(gte_read_data(&g, 25), 2304);
}

static void test_geometry_transfers(void)
{
    psx_gte g;
    nr_vector16 v;
    s16 matrix[3][3];
    int i;
    gte_reset(&g);
    gte_write_data(&g, 0, 0xfffe0003u);
    gte_write_data(&g, 1, 0x1234fffcu);
    v = nr_vertex_unpack(g.data.vertex[0]);
    CHECK_EQ(v.x, 3);
    CHECK_EQ(v.y, -2);
    CHECK_EQ(v.z, -4);
    for (i = 0; i < 5; ++i)
        gte_write_ctrl(&g, 8 + i, (u32)(2 * i + 1) | ((u32)(2 * i + 2) << 16));
    nr_matrix_unpack(&g.control.light, matrix);
    for (i = 0; i < 9; ++i) CHECK_EQ(matrix[i / 3][i % 3], i + 1);
    g.control.translation[2] = 1234;
    CHECK_EQ(gte_read_ctrl(&g, 7), 1234);
    nr_screen_push(&g.data, 10);
    gte_write_data(&g, 15, 20);
    nr_screen_push(&g.data, 30);
    CHECK_EQ(gte_read_data(&g, 12), 10);
    CHECK_EQ(gte_read_data(&g, 13), 20);
    CHECK_EQ(gte_read_data(&g, 15), 30);
    CHECK_EQ(nr_sign_count(0xffffffffu), 32);
    CHECK_EQ(nr_sign_count(0x80000000u), 1);
}

static void test_gte(void)
{
    psx_gte g;
    fprintf(stderr, "[gte]\n");
    gte_reset(&g);
    /* identity rotation (1.0 = 0x1000), translation Z = 1000 */
    gte_write_ctrl(&g, 0, 0x00001000);  /* RT11=1000h RT12=0 */
    gte_write_ctrl(&g, 1, 0x00000000);
    gte_write_ctrl(&g, 2, 0x00001000);  /* RT22 */
    gte_write_ctrl(&g, 3, 0x00000000);
    gte_write_ctrl(&g, 4, 0x00001000);  /* RT33 */
    gte_write_ctrl(&g, 5, 0); gte_write_ctrl(&g, 6, 0); gte_write_ctrl(&g, 7, 1000);
    gte_write_ctrl(&g, 24, 160u << 16); gte_write_ctrl(&g, 25, 120u << 16);
    gte_write_ctrl(&g, 26, 1000);      /* H */
    gte_write_ctrl(&g, 27, 0); gte_write_ctrl(&g, 28, 0);
    gte_write_data(&g, 0, (50u << 16) | 100u);  /* VX=100 VY=50 */
    gte_write_data(&g, 1, 0);                   /* VZ=0 */
    gte_command(&g, 0x00180001);                /* RTPS sf=1 */
    CHECK_EQ(gte_read_data(&g, 14), (170u << 16) | 260u);   /* SXY2 */
    CHECK_EQ(gte_read_data(&g, 19), 1000);                  /* SZ3 */
    CHECK_EQ(gte_read_ctrl(&g, 31), 0);                     /* FLAG */
    /* divide overflow when SZ3 <= H/2 */
    gte_write_ctrl(&g, 7, 400);
    gte_command(&g, 0x00180001);
    CHECK((gte_read_ctrl(&g, 31) & (1u << 17)) != 0);
    CHECK((gte_read_ctrl(&g, 31) & 0x80000000u) != 0);
    /* NCLIP */
    gte_write_data(&g, 12, 0); gte_write_data(&g, 13, 10); gte_write_data(&g, 14, 10u << 16);
    gte_command(&g, 0x01400006);
    CHECK_EQ(gte_read_data(&g, 24), 100);
    /* OP with a negative component and a saturating positive component. */
    gte_write_ctrl(&g, 0, 2);
    gte_write_ctrl(&g, 2, 3);
    gte_write_ctrl(&g, 4, 4);
    gte_write_data(&g, 9, 32767);
    gte_write_data(&g, 10, 1);
    gte_write_data(&g, 11, 0);
    gte_command(&g, 0x0c);
    CHECK_EQ(gte_read_data(&g, 25), (u32)-4);
    CHECK_EQ(gte_read_data(&g, 26), 131068);
    CHECK_EQ(gte_read_data(&g, 27), (u32)-98299);
    CHECK_EQ(gte_read_data(&g, 10), 32767);
    /* LZCS/LZCR */
    gte_write_data(&g, 30, 0x00F00000);
    CHECK_EQ(gte_read_data(&g, 31), 8);
    gte_write_data(&g, 30, 0xFF000000);
    CHECK_EQ(gte_read_data(&g, 31), 8);
    /* AVSZ3 */
    gte_write_data(&g, 17, 300); gte_write_data(&g, 18, 600); gte_write_data(&g, 19, 900);
    gte_write_ctrl(&g, 29, 0x555);     /* ~1/3 */
    gte_command(&g, 0x0158002D);
    CHECK_EQ(gte_read_data(&g, 7), (0x555u * 1800u) >> 12);
    /* IRGB/ORGB */
    gte_write_data(&g, 28, 0x7FFF);
    CHECK_EQ(gte_read_data(&g, 9), 0x1F << 7);
    CHECK_EQ(gte_read_data(&g, 29), 0x7FFF);
}

/* ---------------------------------------------------------------- GPU */

static int count_color(psx *p, u16 c, int x0, int y0, int w, int h)
{
    int x, y, n = 0;
    for (y = y0; y < y0 + h; y++)
        for (x = x0; x < x0 + w; x++)
            if (p->gpu.vram[y * 1024 + x] == c) n++;
    return n;
}

static void test_gpu(void)
{
    psx *p = new_machine();
    fprintf(stderr, "[gpu]\n");
    gpu_write_gp1(p, 0);
    gpu_write_gp0(p, 0xE3000000);                       /* draw area 0,0 */
    gpu_write_gp0(p, 0xE4000000 | (511u << 10) | 1023u);
    gpu_write_gp0(p, 0xE5000000);
    /* quick fill: 16x8 at (32,4) red */
    gpu_write_gp0(p, 0x020000FF); gpu_write_gp0(p, (4u << 16) | 32u); gpu_write_gp0(p, (8u << 16) | 16u);
    CHECK_EQ(count_color(p, 0x001F, 32, 4, 16, 8), 16 * 8);
    CHECK_EQ(count_color(p, 0x001F, 0, 0, 1024, 512), 16 * 8);
    /* flat quad 0,0..10,10: lower/right edges excluded -> 100 pixels */
    gpu_write_gp0(p, 0x2800FF00);
    gpu_write_gp0(p, (100u << 16) | 100u); gpu_write_gp0(p, (100u << 16) | 110u);
    gpu_write_gp0(p, (110u << 16) | 100u); gpu_write_gp0(p, (110u << 16) | 110u);
    CHECK_EQ(count_color(p, 0x03E0, 90, 90, 40, 40), 100);
    /* flat triangle (0,0),(4,0),(0,4): 10 pixels with the top-left rule */
    gpu_write_gp0(p, 0x200000FF);
    gpu_write_gp0(p, (200u << 16) | 200u); gpu_write_gp0(p, (200u << 16) | 204u); gpu_write_gp0(p, (204u << 16) | 200u);
    CHECK_EQ(count_color(p, 0x001F, 196, 196, 16, 16), 10);
    /* CPU -> VRAM -> CPU round trip */
    gpu_write_gp0(p, 0xA0000000); gpu_write_gp0(p, (300u << 16) | 500u); gpu_write_gp0(p, (1u << 16) | 4u);
    gpu_write_gp0(p, 0x22221111); gpu_write_gp0(p, 0x44443333);
    gpu_write_gp0(p, 0xC0000000); gpu_write_gp0(p, (300u << 16) | 500u); gpu_write_gp0(p, (1u << 16) | 4u);
    CHECK_EQ(gpu_read(p, 0), 0x22221111u);
    CHECK_EQ(gpu_read(p, 0), 0x44443333u);
    /* semi-transparent rectangle B+F over red (mode 1) */
    gpu_write_gp0(p, 0xE1000020);                      /* ABR=1 */
    gpu_write_gp0(p, 0x620000F8);                      /* semi rect, blue-ish? -> red channel F8 */
    gpu_write_gp0(p, (4u << 16) | 32u); gpu_write_gp0(p, (1u << 16) | 1u);
    CHECK_EQ(p->gpu.vram[4 * 1024 + 32], 0x001F);      /* saturates at 31 */
    psx_destroy(p);
}

/* ---------------------------------------------------------------- DMA/OTC */

static void test_dma(void)
{
    psx *p = new_machine();
    u32 i;
    fprintf(stderr, "[dma]\n");
    dma_write(p, 0x1F8010F0, 0x0F654321);   /* enable ch6 */
    dma_write(p, 0x1F8010E0, 0x00100010);   /* MADR = 0x100010 */
    dma_write(p, 0x1F8010E4, 4);            /* 4 entries */
    dma_write(p, 0x1F8010E8, 0x11000002);   /* start + trigger, backwards */
    CHECK_EQ(psx_ram_r32(p, 0x80100010u), 0x0010000Cu);
    CHECK_EQ(psx_ram_r32(p, 0x80100008u), 0x00100004u);
    CHECK_EQ(psx_ram_r32(p, 0x80100004u), 0x00FFFFFFu);
    /* completion clears the busy bit after the modelled delay */
    for (i = 0; i < 100 && (dma_read(p, 0x1F8010E8) & 0x01000000u); i++) { p->cycles += 64; psx_dispatch(p); }
    CHECK((dma_read(p, 0x1F8010E8) & 0x01000000u) == 0);
    psx_destroy(p);
}

/* ---------------------------------------------------------------- timers */

static void test_timers(void)
{
    psx *p = new_machine();
    fprintf(stderr, "[timers]\n");
    p->i_mask = 0x7FF;
    timers_write(p, 0x1F801128, 100);           /* timer2 target */
    timers_write(p, 0x1F801124, 0x0058);        /* reset at target, IRQ at target, repeat */
    p->cycles += 150;
    psx_dispatch(p);
    CHECK((p->i_stat & (1u << IRQ_TMR2)) != 0);
    CHECK_EQ(timers_read(p, 0x1F801120), 49);   /* 150 ticks, period 101 */
    psx_destroy(p);
}

/* ---------------------------------------------------------------- controllers */

static struct { u16 buttons; bool shock; u8 stick[4], small, large; int told; } g_pad;
static u16 pad_buttons(void *u, int port) { (void)u; (void)port; return g_pad.buttons; }
static bool pad_there(void *u, int port) { (void)u; return port == 0; }
static bool pad_sticks(void *u, int port, u8 s[4]) { (void)u; memcpy(s, g_pad.stick, 4); return port == 0 && g_pad.shock; }
static void pad_rumble(void *u, int port, u8 small, u8 large) { (void)u; (void)port; g_pad.small = small; g_pad.large = large; g_pad.told++; }

/* one exchange with the controller of a port as the game's library does it; gives
 * the number of bytes the controller acknowledged and compares what it answered */
static int pad_exchange(psx *p, int port, const u8 *tx, int n, const u8 *want)
{
    int i, ack = 0;
    bool same = true;
    sio_write(p, 0x1F80104A, 0x0040, 2);
    sio_write(p, 0x1F80104A, port ? 0x3003 : 0x1003, 2);
    for (i = 0; i < n; i++) {
        u8 rx;
        sio_write(p, 0x1F801040, tx[i], 1);
        rx = (u8)sio_read(p, 0x1F801040, 1);
        if (rx != want[i]) { fprintf(stderr, "  byte %d: %02X instead of %02X\n", i, rx, want[i]); same = false; }
        p->cycles += 2000;
        psx_dispatch(p);
        if (sio_read(p, 0x1F801044, 2) & 0x200) ack++;
        sio_write(p, 0x1F80104A, port ? 0x3013 : 0x1013, 2);
    }
    sio_write(p, 0x1F80104A, 0, 2);
    CHECK(same);
    return ack;
}

static void test_pads(void)
{
    /* digital: type 41h and the buttons, active low */
    static const u8 poll[9] = { 1, 0x42 };
    static const u8 digital[5] = { 0xFF, 0x41, 0x5A, 0xF7, 0xBF }, nobody[2] = { 0xFF, 0xFF };
    static const u8 analog[9] = { 0xFF, 0x73, 0x5A, 0xF7, 0xBF, 0x80, 0x81, 0x00, 0xFF };
    /* into configuration, which motor each byte drives, out again */
    static const u8 enter[9] = { 1, 0x43, 0, 1 }, leave[9] = { 1, 0x43, 0, 0 };
    static const u8 left[9] = { 0xFF, 0xF3, 0x5A };
    static const u8 map[9] = { 1, 0x4D, 0, 0, 1, 0xFF, 0xFF, 0xFF, 0xFF }, mapped[9] = { 0xFF, 0xF3, 0x5A, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    static const u8 remap[9] = { 0xFF, 0xF3, 0x5A, 0, 1, 0xFF, 0xFF, 0xFF, 0xFF };
    static const u8 status[9] = { 1, 0x45 }, state[9] = { 0xFF, 0xF3, 0x5A, 1, 2, 1, 2, 1, 0 };
    static const u8 light_off[9] = { 1, 0x44, 0, 0, 2 }, shake[9] = { 1, 0x42, 0, 1, 0xC0 }, config[3] = { 1, 0x45, 0 }, refused[3] = { 0xFF, 0xFF, 0xFF };
    psx *p = new_machine();
    fprintf(stderr, "[controllers]\n");
    memset(&g_pad, 0, sizeof(g_pad));
    g_pad.buttons = (u16)~(0x0008u | 0x4000u);           /* start and cross held */
    g_pad.stick[0] = 0x80; g_pad.stick[1] = 0x81; g_pad.stick[2] = 0; g_pad.stick[3] = 0xFF;
    p->host.read_pad = pad_buttons; p->host.pad_connected = pad_there;
    p->host.pad_sticks = pad_sticks; p->host.pad_rumble = pad_rumble;
    CHECK_EQ(pad_exchange(p, 0, poll, 5, digital), 4);
    CHECK_EQ(pad_exchange(p, 0, config, 3, refused), 1);          /* a digital pad knows nothing else */
    CHECK_EQ(pad_exchange(p, 1, poll, 2, nobody), 0);
    g_pad.shock = true;
    CHECK_EQ(pad_exchange(p, 0, poll, 9, analog), 8);
    CHECK_EQ(pad_exchange(p, 0, config, 3, refused), 1);          /* nor a DualShock outside its configuration */
    CHECK_EQ(pad_exchange(p, 0, shake, 9, analog), 8);
    CHECK_EQ(g_pad.told, 0);                                       /* its motors wait for 4Dh */
    CHECK_EQ(pad_exchange(p, 0, enter, 9, analog), 8);
    CHECK_EQ(pad_exchange(p, 0, status, 9, state), 8);
    CHECK_EQ(pad_exchange(p, 0, map, 9, mapped), 8);
    CHECK_EQ(pad_exchange(p, 0, map, 9, remap), 8);
    CHECK_EQ(pad_exchange(p, 0, leave, 9, left), 8);
    CHECK_EQ(pad_exchange(p, 0, shake, 9, analog), 8);
    CHECK_EQ(g_pad.small, 0xFF); CHECK_EQ(g_pad.large, 0xC0);
    CHECK_EQ(pad_exchange(p, 0, poll, 9, analog), 8);
    CHECK_EQ(g_pad.small, 0); CHECK_EQ(g_pad.large, 0);
    /* the red light off by the game: a digital pad to it, until the light is on again */
    CHECK_EQ(pad_exchange(p, 0, enter, 9, analog), 8);
    CHECK_EQ(pad_exchange(p, 0, light_off, 9, left), 8);
    CHECK_EQ(pad_exchange(p, 0, leave, 9, left), 8);
    CHECK_EQ(pad_exchange(p, 0, poll, 5, digital), 4);
    /* pulled out while it shakes: the motors stop */
    CHECK_EQ(pad_exchange(p, 0, shake, 5, digital), 4);
    CHECK_EQ(g_pad.large, 0xC0);
    g_pad.shock = false;
    CHECK_EQ(pad_exchange(p, 0, poll, 5, digital), 4);
    CHECK_EQ(g_pad.large, 0);
    psx_destroy(p);
}

/* ---------------------------------------------------------------- picture filters */

static nr_edge_texel grey(float v) { nr_edge_texel t; t.c[0] = t.c[1] = t.c[2] = v; t.solid = true; return t; }

static float edge_sample(const nr_edge_texel s[16], float tx, float ty, float texels)
{
    float w[4];
    nr_edge_weights(s, tx, ty, texels, w);
    CHECK(fabsf(w[0] + w[1] + w[2] + w[3] - 1.0f) < 1e-4f);
    return w[0] * s[5].c[0] + w[1] * s[6].c[0] + w[2] * s[9].c[0] + w[3] * s[10].c[0];
}

static void test_filters(void)
{
    nr_edge_texel s[16];
    nr_gfx_settings g;
    int i, x, y;
    float worst = 0.0f;
    fprintf(stderr, "[picture filters]\n");
    /* a slope of a photograph stays what the bilinear filter makes of it */
    for (i = 0; i < 16; i++) s[i] = grey(0.4f + 0.02f * (float)(i & 3) + 0.015f * (float)(i >> 2));
    for (y = 0; y <= 8; y++) for (x = 0; x <= 8; x++) {
        const float tx = (float)x / 8.0f, ty = (float)y / 8.0f, d = fabsf(edge_sample(s, tx, ty, 0.25f) - (0.435f + 0.02f * tx + 0.015f * ty));
        if (d > worst) worst = d;
    }
    CHECK(worst < 0.006f);
    /* black and white along a diagonal: the outline is straight, and a pixel wide */
    for (i = 0; i < 16; i++) s[i] = grey((i & 3) + (i >> 2) >= 3 ? 1.0f : 0.0f);
    CHECK(edge_sample(s, 0.1f, 0.1f, 0.25f) < 0.05f);
    for (i = 1; i < 8; i++) {
        const float t = (float)i / 16.0f;                           /* points of the line from below left to above right */
        CHECK(fabsf(edge_sample(s, t, 0.5f - t, 0.25f) - 0.5f) < 0.12f);
        CHECK(edge_sample(s, t + 0.2f, 0.7f - t, 0.25f) > 0.85f);
    }
    /* an upright edge stays upright, and where pixels are larger than texels nothing is sharpened */
    for (i = 0; i < 16; i++) s[i] = grey((i & 3) >= 2 ? 1.0f : 0.0f);
    for (i = 0; i <= 4; i++) {
        CHECK(fabsf(edge_sample(s, 0.5f, (float)i / 4.0f, 0.25f) - 0.5f) < 0.01f);
        CHECK(edge_sample(s, 0.2f, (float)i / 4.0f, 0.25f) < 0.05f);
        CHECK(fabsf(edge_sample(s, 0.2f, (float)i / 4.0f, 2.0f) - 0.2f) < 0.01f);
    }
    /* the same value on both sides of the border between two squares */
    {
        static const u8 k_in[20] = { 0, 9, 9, 0, 0, 0, 0, 9, 9, 0, 9, 0, 0, 9, 9, 9, 9, 0, 0, 0 };     /* five texels wide */
        nr_edge_texel t[16];
        for (i = 0; i < 16; i++) { s[i] = grey((float)k_in[(i >> 2) * 5 + (i & 3)] / 9.0f); t[i] = grey((float)k_in[(i >> 2) * 5 + (i & 3) + 1] / 9.0f); }
        for (i = 0; i <= 8; i++) CHECK(fabsf(edge_sample(s, 1.0f, (float)i / 8.0f, 0.2f) - edge_sample(t, 0.0f, (float)i / 8.0f, 0.2f)) < 0.002f);
    }
    /* settings */
    nr_gfx_defaults(&g);
    CHECK(g.texture_filter == GFX_FILTER_NEAREST && g.sprite_filter == GFX_FILTER_NEAREST && !g.film_smoothing);
    CHECK(nr_gfx_parse(&g, "texture_filter", "edges") && g.texture_filter == GFX_FILTER_EDGES && g.sprite_filter == GFX_FILTER_NEAREST);
    CHECK(nr_gfx_parse(&g, "sprite_filter", "edges") && g.sprite_filter == GFX_FILTER_EDGES);
    CHECK(nr_gfx_parse(&g, "texture_filter", "1") && g.texture_filter == GFX_FILTER_BILINEAR && g.sprite_filter == GFX_FILTER_EDGES);
    CHECK(nr_gfx_parse(&g, "texture_filter", "2") && g.texture_filter == GFX_FILTER_BILINEAR && g.sprite_filter == GFX_FILTER_BILINEAR);      /* as before 0.0.6 */
    CHECK(nr_gfx_parse(&g, "scaling", "lanczos") && g.scaling == GFX_SCALE_LANCZOS);
    /* Lanczos: even areas stay even, edges get no halo, larger and smaller */
    {
        static u32 in[64 * 48], out[150 * 120];
        static const int k_size[3][2] = { { 150, 120 }, { 64, 48 }, { 25, 19 } };
        int lo, hi, k;
        for (i = 0; i < 64 * 48; i++) in[i] = (i % 64) < 30 ? 0xFF404040u : 0xFFC0C0C0u;
        for (k = 0; k < 3; k++) {
            const int w = k_size[k][0], h = k_size[k][1];
            nr_postfx_render(&g, in, 64, 48, 48, out, w, h, 0, NULL);
            lo = 255; hi = 0;
            for (i = 0; i < w * h; i++) { int v = (int)(out[i] & 0xFF); if (v < lo) lo = v; if (v > hi) hi = v; }
            CHECK(lo == 0x40 && hi == 0xC0);
            CHECK((out[0] & 0xFF) == 0x40 && (out[w - 1] & 0xFF) == 0xC0);
        }
        /* the tube: as much light as the picture had (in the middle: the corners are darker) */
        for (k = 1; k < 4; k++) {
            const u32 v = (u32)k * 60;
            double sum = 0.0;
            for (i = 0; i < 64 * 48; i++) in[i] = 0xFF000000u | v * 0x010101u;
            nr_gfx_parse(&g, "post_fx", "crt");
            nr_postfx_render(&g, in, 64, 48, 24, out, 150, 120, 0, NULL);
            for (y = 50; y < 70; y++) for (x = 60; x < 90; x++) for (i = 0; i < 3; i++) sum += nr_gfx_srgb_to_linear((float)((out[y * 150 + x] >> (8 * i)) & 0xFF) / 255.0f);
            sum /= 20.0 * 30.0 * 3.0 * nr_gfx_srgb_to_linear((float)v / 255.0f);
            CHECK(sum > 0.94 && sum < 1.06);
        }
    }
    /* films */
    {
        static u32 f[64 * 48];
        for (i = 0; i < 64 * 48; i++) f[i] = 0xFF336699u;
        CHECK(nr_film_smooth(f, 64, 48));
        for (i = 0, x = 0; i < 64 * 48; i++) for (y = 0; y < 3; y++) { int d = abs((int)((f[i] >> (8 * y)) & 0xFF) - (int)((0x336699u >> (8 * y)) & 0xFF)); if (d > x) x = d; }
        CHECK(x <= 1);
        /* a small step at the border of two blocks becomes a slope, a large one is a part of the picture, and so is a small one inside a block */
        for (i = 0; i < 64 * 48; i++) f[i] = 0xFF000000u | ((i % 64) < 8 ? 100u : (i % 64) < 20 ? 108u : (i % 64) < 32 ? 112u : 200u) * 0x010101u;
        CHECK(nr_film_smooth(f, 64, 48));
        y = 20 * 64;
        CHECK((f[y + 5] & 0xFF) == 100 && (f[y + 7] & 0xFF) > 100 && (f[y + 7] & 0xFF) < (f[y + 8] & 0xFF) && (f[y + 8] & 0xFF) < 108 && (f[y + 10] & 0xFF) == 108);
        CHECK((f[y + 19] & 0xFF) == 108 && (f[y + 20] & 0xFF) == 112);
        CHECK((f[y + 31] & 0xFF) == 112 && (f[y + 32] & 0xFF) == 200);
        /* colour: two halves of the same brightness, no stairs of two pixels between them */
        for (i = 0; i < 64 * 48; i++) f[i] = (i % 64) < 34 ? 0xFF6E6E6Eu : 0xFF5082B4u ^ 0x00000000u;
        CHECK(nr_film_smooth(f, 64, 48));
        {
            const int a = (int)(f[y + 32] >> 16 & 0xFF), b = (int)(f[y + 33] >> 16 & 0xFF), c = (int)(f[y + 34] >> 16 & 0xFF);
            CHECK(a != b && b != c);
        }
    }
}

/* ---------------------------------------------------------------- BS/MDEC */

static void put_bits(u8 *buf, u32 *bitpos, u32 value, int n)
{
    while (n--) {
        u32 hw = *bitpos >> 4, bit = 15 - (*bitpos & 15);
        u16 w = nr_rd16(buf + hw * 2);
        if ((value >> n) & 1) w |= (u16)(1u << bit);
        nr_wr16(buf + hw * 2, w);
        (*bitpos)++;
    }
}

static void test_bs(void)
{
    u8 bs[64];
    u32 bp = 0;
    u16 out[64];
    int n, blocks, i;
    char err[128];
    nr_bs_table t;
    fprintf(stderr, "[bs]\n");
    memset(bs, 0, sizeof(bs));
    nr_wr16(bs, 0x10); nr_wr16(bs + 2, 0x3800); nr_wr16(bs + 4, 1); nr_wr16(bs + 6, 2);
    /* 6 blocks: DC=5, AC "11 0" (=0001h), EOB "10"; then end-of-frame DC 1FFh */
    for (i = 0; i < 6; i++) {
        u32 b2 = 64 + bp;
        put_bits(bs + 8, &bp, 5, 10);
        put_bits(bs + 8, &bp, 0x6, 3);
        put_bits(bs + 8, &bp, 0x2, 2);
        (void)b2;
    }
    put_bits(bs + 8, &bp, 0x1FF, 10);
    nr_bs_table_standard(&t);
    n = nr_bs_decode(bs, 8 + (bp + 15) / 16 * 2 + 2, &t, out, 64, &blocks, err, sizeof(err));
    CHECK_EQ(blocks, 6);
    CHECK_EQ(n, 18);
    CHECK_EQ(out[0], (1u << 10) | 5u);
    CHECK_EQ(out[1], 0x0001);
    CHECK_EQ(out[2], 0xFE00);
    /* sign bit set -> negative level */
    memset(bs + 8, 0, sizeof(bs) - 8); bp = 0;
    for (i = 0; i < 6; i++) { put_bits(bs + 8, &bp, 0, 10); put_bits(bs + 8, &bp, 0x7, 3); put_bits(bs + 8, &bp, 0x2, 2); }
    put_bits(bs + 8, &bp, 0x1FF, 10);
    n = nr_bs_decode(bs, 8 + (bp + 15) / 16 * 2 + 2, &t, out, 64, &blocks, err, sizeof(err));
    CHECK_EQ(out[1], 0x03FF);
    /* a flat grey macroblock: all DC=0 -> mid grey 0x80 after unsigned conversion */
    {
        u16 rle[12];
        u32 rgba[256];
        for (i = 0; i < 6; i++) { rle[i * 2] = (u16)(1u << 10); rle[i * 2 + 1] = 0xFE00; }
        CHECK_EQ(mdec_decode_rle_image(rle, 12, 16, 16, nr_mdec_default_quant, nr_mdec_default_quant, rgba), 1);
        CHECK_EQ(rgba[0] & 0xFFFFFF, 0x808080u);
        CHECK_EQ(rgba[255] & 0xFFFFFF, 0x808080u);
    }
}

/* ---------------------------------------------------------------- ADPCM */

static void test_adpcm(void)
{
    u8 blk[16];
    s16 out[28];
    nr_adpcm_state st = { 0, 0 };
    fprintf(stderr, "[adpcm]\n");
    memset(blk, 0, sizeof(blk));
    blk[0] = 0x0C;              /* shift 12 -> nibble value as is */
    blk[2] = 0x71;              /* samples 1, 7 */
    nr_adpcm_decode_block(blk, true, &st, out);
    CHECK_EQ(out[0], 1);
    CHECK_EQ(out[1], 7);
    CHECK_EQ(out[2], 0);
    memset(blk, 0, sizeof(blk));
    blk[0] = 0x00; blk[2] = 0x08; /* shift 0 -> -8 << 12 = -32768 */
    st.h1 = st.h2 = 0;
    nr_adpcm_decode_block(blk, true, &st, out);
    CHECK_EQ((u16)out[0], 0x8000);
    /* filter 1: s = new + old*60/64 */
    memset(blk, 0, sizeof(blk));
    blk[0] = 0x1C; blk[2] = 0x00;
    st.h1 = 64; st.h2 = 0;
    nr_adpcm_decode_block(blk, true, &st, out);
    CHECK_EQ(out[0], 60);
}

/* ---------------------------------------------------------------- disc */

static void make_iso(const char *path)
{
    /* 40 sectors of 2048: PVD at 16, root directory at 18, file at 19 */
    u8 *img = (u8 *)calloc(40, 2048);
    u8 *pvd = img + 16 * 2048, *root = img + 18 * 2048, *rec;
    const char *name = "SYSTEM.CNF;1";
    const char *cnf = "BOOT = cdrom:\\SLUS_010.68;1\r\n";
    pvd[0] = 1; memcpy(pvd + 1, "CD001", 5); pvd[6] = 1;
    memcpy(pvd + 40, "TESTVOL                         ", 32);
    rec = pvd + 156; rec[0] = 34; nr_wr32(rec + 2, 18); nr_wr32(rec + 10, 2048); rec[25] = 2; rec[32] = 1;
    /* root: ".", "..", SYSTEM.CNF */
    rec = root; rec[0] = 34; nr_wr32(rec + 2, 18); nr_wr32(rec + 10, 2048); rec[25] = 2; rec[32] = 1; rec[33] = 0;
    rec += 34; rec[0] = 34; nr_wr32(rec + 2, 18); nr_wr32(rec + 10, 2048); rec[25] = 2; rec[32] = 1; rec[33] = 1;
    rec += 34; rec[0] = (u8)(33 + strlen(name) + 1); nr_wr32(rec + 2, 19); nr_wr32(rec + 10, (u32)strlen(cnf));
    rec[32] = (u8)strlen(name); memcpy(rec + 33, name, strlen(name));
    memcpy(img + 19 * 2048, cnf, strlen(cnf));
    nr_write_file(path, img, 40 * 2048);
    free(img);
}

static void test_disc(void)
{
    char err[512];
    nr_disc *d;
    const nr_iso_entry *e;
    u8 *buf;
    u32 sz;
    nr_game_report rep;
    fprintf(stderr, "[disc]\n");
    make_iso("nrtest.iso");
    d = nr_disc_open("nrtest.iso", err, sizeof(err));
    CHECK(d != NULL);
    if (!d) return;
    CHECK(nr_iso_mount(d, err, sizeof(err)));
    CHECK(strcmp(nr_iso_volume_id(d), "TESTVOL") == 0);
    e = nr_iso_find(d, "cdrom:\\system.cnf;1");
    CHECK(e != NULL);
    CHECK(nr_iso_read_file(d, "SYSTEM.CNF", &buf, &sz));
    CHECK_EQ(sz, 29);
    if (buf) free(buf);
    {
        u8 raw[2352];
        CHECK(nr_disc_read_raw(d, 16, raw));
        CHECK_EQ(raw[12], 0x00); CHECK_EQ(raw[13], 0x02); CHECK_EQ(raw[14], 0x16); /* MSF 00:02:16 BCD */
        CHECK_EQ(raw[18], 0x08);
    }
    /* identification: boots SLUS_010.68 but the executable is missing */
    CHECK_EQ(nr_game_identify(d, false, &rep), NR_GAME_UNREADABLE);
    nr_disc_close(d);
    /* clear error messages */
    d = nr_disc_open("does_not_exist.cue", err, sizeof(err));
    CHECK(d == NULL && strstr(err, "not found") != NULL);
    nr_write_file("nrtest.cue", "FILE \"missing.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n", 70);
    d = nr_disc_open("nrtest.cue", err, sizeof(err));
    CHECK(d == NULL && strstr(err, "BIN that does not exist") != NULL);
    /* audio tracks are supported, but track 1 must hold the data */
    {
        static u8 audio[2352 * 32];
        nr_write_file("x.bin", audio, sizeof(audio));
    }
    nr_write_file("nrtest2.cue", "FILE \"x.bin\" BINARY\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n", 59);
    d = nr_disc_open("nrtest2.cue", err, sizeof(err));
    CHECK(d == NULL && strstr(err, "must be a data track") != NULL);
    nr_write_file("nrtest2.cue", "FILE \"x.bin\" BINARY\n  TRACK 01 CDG\n    INDEX 01 00:00:00\n", 57);
    d = nr_disc_open("nrtest2.cue", err, sizeof(err));
    CHECK(d == NULL && strstr(err, "not supported") != NULL);
    remove("nrtest.iso"); remove("nrtest.cue"); remove("nrtest2.cue"); remove("x.bin");
}

/* Which track the race is on. The drive reads on after the end of a file, and
 * the music lies just before the tracks: in the middle of a race it passes over
 * the files of other tracks, which are not the track of the race
 * (2027-01-01: the light and the echoes of another track were loaded). */
static void test_track_of_race(void)
{
    static const char *const k_name[3] = { "AA1.TRK;1", "AA2.TRK;1", "FE.TRK;1" };
    u8 *img = (u8 *)calloc(40, 2048), raw[2352], *rec = img + 18 * 2048;
    char err[256];
    nr_disc *d;
    nr_trackfiles *t;
    psx *p = psx_create();
    int i;
    fprintf(stderr, "[track of the race]\n");
    CHECK(img && p);
    if (!img || !p) { free(img); if (p) psx_destroy(p); return; }
    img[16 * 2048] = 1; memcpy(img + 16 * 2048 + 1, "CD001", 5); img[16 * 2048 + 6] = 1;
    img[16 * 2048 + 156] = 34; nr_wr32(img + 16 * 2048 + 158, 18); nr_wr32(img + 16 * 2048 + 166, 2048); img[16 * 2048 + 181] = 2; img[16 * 2048 + 188] = 1;
    for (i = 0; i < 2; i++) { rec[0] = 34; nr_wr32(rec + 2, 18); nr_wr32(rec + 10, 2048); rec[25] = 2; rec[32] = 1; rec[33] = (u8)i; rec += 34; }
    for (i = 0; i < 3; i++) {
        size_t l = strlen(k_name[i]);
        rec[0] = (u8)((33 + l + 1) & ~1u); nr_wr32(rec + 2, 20 + 4 * (u32)i); nr_wr32(rec + 10, 4 * 2048); rec[32] = (u8)l; memcpy(rec + 33, k_name[i], l);
        rec += rec[0];
    }
    CHECK(nr_write_file("nrtest_trk.iso", img, 40 * 2048));
    free(img);
    d = nr_disc_open("nrtest_trk.iso", err, sizeof(err));
    CHECK(d && nr_iso_mount(d, err, sizeof(err)));
    t = d ? nr_trackfiles_open(d) : NULL;
    CHECK(t != NULL);
    if (t) {
        CHECK_EQ(nr_trackfiles_seen(t), -1);
        /* no name in the memory: the file that is read */
        CHECK(nr_disc_read_raw(d, 21, raw)); nr_trackfiles_look(t, p);
        CHECK_EQ(nr_trackfiles_seen(t), 0);
        memcpy(psx_ram_ptr(p, NR_GS_TRACK_FILE), "AA1.trk", 8);
        nr_trackfiles_look(t, p);
        CHECK(nr_disc_read_raw(d, 24, raw)); nr_trackfiles_look(t, p);          /* the drive reads on */
        CHECK(nr_disc_read_raw(d, 28, raw)); nr_trackfiles_look(t, p);
        CHECK_EQ(nr_trackfiles_seen(t), 0);
        memcpy(psx_ram_ptr(p, NR_GS_TRACK_FILE), "AA2.trk", 8);                 /* the next race */
        nr_trackfiles_look(t, p);
        CHECK_EQ(nr_trackfiles_seen(t), 1);
        memcpy(psx_ram_ptr(p, NR_GS_TRACK_FILE), "A2.trk\0", 8);                 /* the end of a name is not that name */
        nr_trackfiles_look(t, p);
        CHECK_EQ(nr_trackfiles_seen(t), 1);
        CHECK(nr_disc_read_raw(d, 20, raw));
        CHECK_EQ(nr_trackfiles_seen(t), 0);
        nr_trackfiles_close(t);
    }
    if (d) nr_disc_close(d);
    psx_destroy(p);
    remove("nrtest_trk.iso");
}

/* ---------------------------------------------------------------- misc */

/* game.lost_truck and game.lost_lines without the game: the values read, and
 * when a hit is "again by the same car" */
static void test_extras(void)
{
#define A    0x80100000u    /* the player's car, two others, and their racer records */
#define B    0x80100200u
#define C    0x80100400u
#define RA   0x80110000u
#define RB   0x80111000u
#define RC   0x80112000u
#define GP   0x80120000u
#define VARS 0x80130000u
#define EV   (0x800B0F40u + 17 * 8)
    static const struct { u32 clock, other; s32 speed; const char *what; bool line; } k[] = {
        { 1000, RB, 10, "first contact", false },
        { 1040, RB, 10, "still the same contact", false },
        { 1500, RB, 10, "apart and again", true },
        { 1900, RB, 10, "again, but it has just been said", false },
        { 9000, RB, 10, "long ago: forgotten", false },
        { 9400, RC, 10, "another car", false },
        { 9800, RB, 10, "the first one, not twice in a row", false },
        { 10200, RB, 2, "too light to count", false },
        { 10300, RB, 10, "again", true },
        { 10280, RB, 10, "the clock went back (another race)", false },
    };
    psx *p = psx_create();
    const psx_override *o;
    u64 cycles = 0;
    int i, last = -1;
    fprintf(stderr, "[lost truck and lines]\n");
    CHECK_EQ(nr_lost_truck_parse(NULL), 0);
    CHECK_EQ(nr_lost_truck_parse("off"), 0);
    CHECK_EQ(nr_lost_truck_parse("24"), 24);
    CHECK_EQ(nr_lost_truck_parse("86"), 86);
    CHECK_EQ(nr_lost_truck_parse("3"), 0);
    CHECK_EQ(nr_lost_truck_parse("truck"), 0);
    CHECK(p != NULL);
    if (!p) return;
    nr_extras_register(p, 2, true);      /* no game in memory: nothing is enabled or written */
    CHECK_EQ(p->novr, 0);
    CHECK_EQ(psx_ram_r8(p, NR_GS_ROSTER + 33 * 12 + 6), 0);
    nr_extras_lines_unchecked(p);
    CHECK_EQ(p->novr, 1);
    o = &p->ovr[0];
    CHECK(o->observe_only && o->addr == 0x8005C8F4u);
    psx_ram_w32(p, RA, A); psx_ram_w32(p, RB, B); psx_ram_w32(p, RC, C);
    psx_ram_w8(p, A + NR_GS_CAR_CONTROL, 0x01); psx_ram_w8(p, B + NR_GS_CAR_CONTROL, 0x11); psx_ram_w8(p, C + NR_GS_CAR_CONTROL, 0x11);
    psx_ram_w32(p, NR_GS_PLAYER_CARS, A);
    psx_ram_w32(p, 0x800AF744u, VARS); psx_ram_w32(p, VARS + 8, 1);
    psx_ram_w32(p, 0x80010DE0u + 4, 0x28000);                                      /* 2.5 in this class */
    psx_ram_w16(p, EV, 137); psx_ram_w16(p, EV + 2, 6); psx_ram_w16(p, EV + 4, 0xFFFF); psx_ram_w16(p, EV + 6, (u16)-10000);
    p->cpu.r[28] = GP;
    for (i = 0; i < (int)NR_ARRAY_COUNT(k); i++) {
        u32 before = nr_extras_lines_given();
        bool line;
        psx_ram_w32(p, 0x800AF748u, k[i].clock);
        p->cpu.r[18] = i & 1 ? k[i].other : RA; p->cpu.r[19] = i & 1 ? RA : k[i].other;   /* the player is either of the two */
        p->cpu.r[20] = (u32)k[i].speed;
        p->cpu.r[21] = 0xFFFFFFFFu;
        CHECK(!o->fn(p, &cycles));
        line = p->cpu.r[21] != 0xFFFFFFFFu;
        if (line != k[i].line) fprintf(stderr, "  %s: %s\n", k[i].what, line ? "a line" : "no line");
        CHECK_EQ(line, k[i].line);
        CHECK_EQ(nr_extras_lines_given() - before, k[i].line);
        if (line) {
            int pick = (int)p->cpu.r[21] - 137;
            CHECK(pick >= 0 && pick < 6 && pick != last && pick == psx_ram_r16(p, EV + 4));
            last = pick;
        }
    }
    /* nothing while the game is paused, something is being said, or in a hard crash */
    for (i = 0; i < 3; i++) {
        psx_ram_w16(p, EV + 6, (u16)-10000);
        psx_ram_w8(p, 0x800AF710u, i == 0); psx_ram_w8(p, 0x800AF77Cu, i == 1 ? 0x40 : 0); psx_ram_w32(p, GP + 1964, i == 2 ? A : 0);
        psx_ram_w32(p, 0x800AF748u, 20000u + (u32)i * 5000u); o->fn(p, &cycles);
        psx_ram_w32(p, 0x800AF748u, 20400u + (u32)i * 5000u); p->cpu.r[21] = 0xFFFFFFFFu; o->fn(p, &cycles);
        CHECK_EQ(p->cpu.r[21], 0xFFFFFFFFu);
    }
    psx_destroy(p);
}
#undef A
#undef B
#undef C
#undef RA
#undef RB
#undef RC
#undef GP
#undef VARS
#undef EV

/* engine.physics_parts: every step is handed out whole, in parts no longer
 * than asked and none of them empty, and the game is told to test the bodies
 * in each */
static void test_parts(void)
{
    psx *p = psx_create();
    psx_override *head = NULL, *last = NULL, *test = NULL, *push = NULL;
    u32 sp = 0x801FF000u, ticks, longest, halves;
    u64 cycles = 0;
    int k;
    fprintf(stderr, "[physics parts]\n");
    CHECK_EQ(nr_physics_parts_parse("original"), 0);
    CHECK_EQ(nr_physics_parts_parse("fine"), NR_PARTS_FINE);
    CHECK_EQ(nr_physics_parts_parse("3"), 3);
    CHECK_EQ(nr_physics_parts_parse("1"), 0);
    CHECK_EQ(nr_physics_parts_parse("40"), 0);
    CHECK_EQ(nr_physics_parts_parse(NULL), 0);
    CHECK(p != NULL);
    if (!p) return;
    nr_parts_register(p, 5);          /* no game in memory: not enabled */
    CHECK_EQ(p->novr, 0);
    for (longest = 2; longest <= 15; longest++) {
        p->novr = 0;
        nr_parts_register_unchecked(p, (int)longest);
        CHECK_EQ(p->novr, 5);
        for (k = 0; k < p->novr; k++) {
            CHECK(p->ovr[k].observe_only);
            if (p->ovr[k].addr == 0x80057614u) head = &p->ovr[k];
            if (p->ovr[k].addr == 0x80057CA0u) last = &p->ovr[k];
            if (p->ovr[k].addr == 0x80057CBCu) test = &p->ovr[k];
            if (p->ovr[k].addr == 0x80058E4Cu) push = &p->ovr[k];
        }
        CHECK(head && last && test && push);
        if (!head || !last || !test || !push) break;
        p->cpu.r[29] = sp;
        for (ticks = 1; ticks <= 25; ticks++) for (halves = 0; halves < 2; halves++) {
            /* as the game leaves them: whole, or its own two halves */
            u32 part = halves ? ticks - ticks / 2 : ticks, rest = halves ? ticks / 2 : 0, sum = 0, n = 0;
            bool good = true;
            while (part && n < 30) {
                psx_ram_w32(p, sp + 128, part);
                psx_ram_w32(p, sp + 132, rest);
                CHECK(!head->fn(p, &cycles));
                part = psx_ram_r32(p, sp + 128);
                rest = psx_ram_r32(p, sp + 132);
                good = good && part >= 1 && part <= longest && (part > 1 || ticks < 3 || longest < 3);
                p->cpu.r[13] = 7; p->cpu.r[18] = p->cpu.r[6] = ticks;
                last->fn(p, &cycles); test->fn(p, &cycles); push->fn(p, &cycles);
                good = good && p->cpu.r[13] == 0 && p->cpu.r[18] == part && p->cpu.r[6] == part;
                sum += part;
                n++;
                part = rest;      /* the end of the game's loop */
                rest = 0;
            }
            CHECK(good);
            CHECK_EQ(sum, ticks);
        }
    }
    psx_destroy(p);
}

static void test_misc(void)
{
    u8 dig[20];
    char hex[41];
    nr_config *c;
    fprintf(stderr, "[misc]\n");
    CHECK_EQ(nr_crc32(0, "123456789", 9), 0xCBF43926u);
    nr_sha1("abc", 3, dig);
    nr_sha1_hex(dig, hex);
    CHECK(strcmp(hex, "a9993e364706816aba3e25717850c26c9cd0d89d") == 0);
    nr_write_file("nrtest.ini", "# c\n[game]\ndisc = \"C:\\Games\\NR.cue\"\n[video]\nscale=4\n", 52);
    c = nr_config_load("nrtest.ini");
    CHECK(strcmp(nr_config_get(c, "game.disc", ""), "C:\\Games\\NR.cue") == 0);
    CHECK_EQ(nr_config_get_int(c, "video.scale", 0), 4);
    CHECK_EQ(nr_config_get_int(c, "video.none", 7), 7);
    nr_config_free(c);
    remove("nrtest.ini");
    {
        u32 px[4] = { 0xFF0000FF, 0xFF00FF00, 0xFFFF0000, 0xFFFFFFFF };
        u8 *png;
        long n;
        CHECK(nr_write_png("nrtest.png", px, 2, 2));
        n = nr_read_file("nrtest.png", &png);
        CHECK(n > 50 && png[1] == 'P' && png[2] == 'N' && png[3] == 'G');
        free(png);
        remove("nrtest.png");
    }
}

static void test_launcher_font(void)
{
    char latin1[192 * 2 + 1];
    int i, n = 0, l, id;
    fprintf(stderr, "[launcher font]\n");
    for (i = 0x20; i < 0x7F; i++) latin1[n++] = (char)i;
    for (i = 0xA0; i < 0x100; i++) { latin1[n++] = (char)(0xC0 | (i >> 6)); latin1[n++] = (char)(0x80 | (i & 0x3F)); }
    latin1[n] = 0;
    CHECK(lt_builtin_covers(latin1));
    CHECK(lt_builtin_covers("\xE2\x80\x98\xE2\x80\x99\xE2\x80\x9C\xE2\x80\x9D\xE2\x80\xA6\xE2\x80\x93\xE2\x80\x94\xE2\x82\xAC"));
    CHECK(!lt_builtin_covers("\xE6\x97\xA5"));
    for (l = 0; l < l10n_count(); l++) {
        const l10n_lang *lang = l10n_get(l);
        if (lang->script != LT_LATIN) continue;
        l10n_set(l);
        for (id = 0; id < S_COUNT; id++)
            if (!lt_builtin_covers(T(id))) { fprintf(stderr, "  %s string %d not covered\n", lang->code, id); CHECK(0); }
    }
    /* the explanations of the choices ("one|two|three") have one part for
     * each choice in every language, and none of them is empty */
    {
        int parts[S_COUNT], lists = 0;
        for (l = 0; l < l10n_count(); l++) {
            l10n_set(l);
            for (id = 0; id < S_COUNT; id++) {
                const char *t = T(id);
                int bars = 0;
                bool empty = false;
                for (i = 0; t[i]; i++) if (t[i] == '|') { bars++; if (i == 0 || t[i + 1] == '|' || !t[i + 1]) empty = true; }
                if (l == 0) { parts[id] = bars; lists += bars > 0; }
                if (bars != parts[id] || empty) { fprintf(stderr, "  %s string %d: %d parts instead of %d\n", l10n_get(l)->code, id, bars + 1, parts[id] + 1); CHECK(0); }
            }
        }
        CHECK(lists > 60);
    }
    l10n_set(0);
    CHECK(lt_init());
    CHECK(strncmp(lt_font_info(), "built-in NREngine Sans", 22) == 0);
    CHECK(lt_width(20, "Configura\xC3\xA7\xC3\xB5" "es") > lt_width(20, "Configura"));
    CHECK_EQ(lt_line_height(20), 26);
    lt_shutdown();
}

/* ---------------------------------------------------------------- audio sync */

static void test_audio_sync(void)
{
    static s16 in[2 * 735], out[2 * 1600];
    nr_audio_sync s;
    int i, k;
    u64 p0;
    fprintf(stderr, "[audio_sync]\n");
    for (i = 0; i < 735; i++) { in[i * 2] = (s16)(i * 40); in[i * 2 + 1] = (s16)(-i * 40); }
    nr_audio_sync_init(&s, 2048);
    for (k = 0; k < 200; k++) nr_audio_sync_process(&s, in, 735, 2048, out, 1600);
    /* queue at target: ratio 1, output frames == input frames (+-1) */
    CHECK(s.produced + 2 >= s.consumed && s.produced <= s.consumed + 2);
    CHECK_EQ(s.dropped, 0);
    /* queue too full: plays slightly faster (fewer frames), by at most 0.5 % */
    p0 = s.produced;
    for (k = 0; k < 400; k++) nr_audio_sync_process(&s, in, 735, 4096, out, 1600);
    CHECK(s.produced - p0 < 400u * 735u);
    CHECK(s.produced - p0 > (u64)(400.0 * 735.0 * 0.994));
    /* queue way too full: the block is skipped, never stretched */
    CHECK_EQ(nr_audio_sync_process(&s, in, 735, 2048 * 7, out, 1600), 0);
    CHECK_EQ(s.dropped, 735);
    /* linear interpolation keeps a ramp a ramp */
    nr_audio_sync_init(&s, 2048);
    k = (int)nr_audio_sync_process(&s, in, 735, 2048, out, 1600);
    CHECK(k > 700);
    CHECK(out[200] >= out[198] && out[201] <= out[199]);
    nr_audio_sync_init(&s, 2048);
    CHECK_EQ(nr_audio_sync_process(&s, in, 735, 2048, out, 1), 1);
    CHECK(s.pos >= -1.0 && s.dropped > 0);
    CHECK(nr_audio_sync_process(&s, in, 735, 2048, out, 1600) > 700);
    CHECK_EQ(nr_audio_sync_process(&s, in, 735, 2048, NULL, 0), 0);
    CHECK(s.pos >= -1.0);
}

/* ------------------------------------------------- enhanced renderer (swr) */

static void draw_test_scene(psx *p)
{
    gpu_write_gp1(p, 0);
    gpu_write_gp0(p, 0xE3000000);
    gpu_write_gp0(p, 0xE4000000 | (511u << 10) | 1023u);
    gpu_write_gp0(p, 0xE5000000);
    gpu_write_gp0(p, 0x02102030); gpu_write_gp0(p, (16u << 16) | 16u); gpu_write_gp0(p, (32u << 16) | 64u);   /* fill */
    gpu_write_gp0(p, 0x2800FF00);                                                                                /* flat quad */
    gpu_write_gp0(p, (100u << 16) | 100u); gpu_write_gp0(p, (100u << 16) | 130u);
    gpu_write_gp0(p, (125u << 16) | 100u); gpu_write_gp0(p, (125u << 16) | 130u);
    gpu_write_gp0(p, 0x200000FF);                                                                                /* flat triangle */
    gpu_write_gp0(p, (200u << 16) | 200u); gpu_write_gp0(p, (203u << 16) | 260u); gpu_write_gp0(p, (240u << 16) | 205u);
    gpu_write_gp0(p, 0xA0000000); gpu_write_gp0(p, (0u << 16) | 512u); gpu_write_gp0(p, (1u << 16) | 4u);      /* texels */
    gpu_write_gp0(p, 0x03E07C1F); gpu_write_gp0(p, 0x7FFF0421);
    gpu_write_gp0(p, 0xE1000000 | 0x108u);                                                                       /* tpage 512,0 15-bit */
    gpu_write_gp0(p, 0x65000000); gpu_write_gp0(p, (300u << 16) | 40u); gpu_write_gp0(p, 0); gpu_write_gp0(p, (1u << 16) | 4u);
    gpu_write_gp0(p, 0xE1000020);                                                                                /* ABR=1 (B+F) */
    gpu_write_gp0(p, 0x62000040); gpu_write_gp0(p, (20u << 16) | 30u); gpu_write_gp0(p, (8u << 16) | 8u);       /* semi rect */
    gpu_write_gp0(p, 0x80000000); gpu_write_gp0(p, (16u << 16) | 16u); gpu_write_gp0(p, (60u << 16) | 700u);   /* VRAM copy */
    gpu_write_gp0(p, (32u << 16) | 64u);
}

static u32 vram_crc_any(psx *p) { return nr_crc32(0, p->gpu.vram, PSX_VRAM_W * PSX_VRAM_H * 2); }

static void test_swr(void)
{
    psx *p = new_machine(), *q = new_machine();
    nr_rlist *l = nr_rlist_new();
    nr_swr *r = nr_swr_new(2);
    nr_gfx_settings gs;
    bool sync;
    int x, y, sx, sy, diff = 0;
    fprintf(stderr, "[swr]\n");
    /* console VRAM is identical with and without the recording side channel */
    p->gpu.rec = l;
    draw_test_scene(p);
    draw_test_scene(q);
    CHECK_EQ(vram_crc_any(p), vram_crc_any(q));
    CHECK(l->n > 0);
    /* 1x, no AA, 15-bit: the replay must reproduce the console VRAM exactly */
    nr_gfx_defaults(&gs);
    CHECK(nr_swr_configure(r, &gs, &sync));
    {
        static u16 zero[1024 * 512];
        nr_swr_sync(r, zero);
    }
    nr_swr_execute(r, l);
    for (y = 0; y < 512; y++)
        for (x = 0; x < 1024; x++) {
            u32 v = nr_swr_pixel(r, x, y);
            u16 c = (u16)(((v >> 3) & 31) | (((v >> 11) & 31) << 5) | (((v >> 19) & 31) << 10) | (((v >> 24) & 1) << 15));
            if (c != p->gpu.vram[y * 1024 + x]) diff++;
        }
    CHECK_EQ(diff, 0);
    /* 4x internal resolution + 16x SSAA (4x4 grid) */
    gs.internal_scale = 4; gs.antialias = 16;
    CHECK(nr_swr_configure(r, &gs, &sync));
    CHECK(sync);
    nr_swr_scale(r, &sx, &sy);
    CHECK_EQ(sx, 16); CHECK_EQ(sy, 16);
    {
        static u16 zero[1024 * 512];
        nr_swr_sync(r, zero);
    }
    nr_swr_execute(r, l);
    /* inside the fill and the copied block every sample has the exact colour */
    CHECK_EQ(nr_swr_pixel(r, 20 * sx + 3, 20 * sy + 7) & 0xFFFFFF, nr_swr_pixel(r, 710 * sx + 15, 70 * sy) & 0xFFFFFF);
    {
        u32 v = nr_swr_pixel(r, 70 * sx, 40 * sy);
        CHECK_EQ(v & 0xF8F8F8u, 0x102030u & 0xF8F8F8u);
    }
    /* triangle edge pixels get partial coverage between samples (real AA) */
    {
        int inside = 0, total = 0, i, j;
        for (j = 0; j < sy; j++) for (i = 0; i < sx; i++) {
            u32 v = nr_swr_pixel(r, 204 * sx + i, 230 * sy + j);
            total++;
            if ((v & 0xFF) == 0xFF) inside++;
        }
        CHECK(inside > 0 && inside < total);
    }
    nr_swr_free(r);
    nr_rlist_free(l);
    p->gpu.rec = NULL;
    psx_destroy(p);
    psx_destroy(q);
}

/* ------------------------------------------- disc selection / mod overlay */

static void test_discsel(void)
{
    nr_disc_list l;
    nr_disc_candidate c;
    char path[1024], how[256], err[256];
    u8 *before, *after, *buf;
    long nb, na;
    u32 sz;
    nr_disc *d;
    fprintf(stderr, "[discsel/overlay]\n");
    nr_mkdir("nrtest_gamedata");
    make_iso("nrtest_gamedata/any_name.iso");
    nr_write_file("nrtest_gamedata/readme.txt", "x", 1);
    CHECK(nr_disc_probe("nrtest_gamedata/any_name.iso", &c));
    CHECK_EQ(c.status, NR_CAND_OK);
    nr_disc_scan("nrtest_gamedata", &l);
    CHECK_EQ(l.n, 1);
    /* automatic detection by content */
    CHECK(nr_disc_resolve("", "", "", &l, path, sizeof(path), how, sizeof(how)));
    CHECK(strstr(path, "any_name.iso") != NULL);
    /* explicit choices win, in order: command line, game.disc, game.disc_image */
    CHECK(nr_disc_resolve("cli.cue", "cfg.cue", "img.cue", &l, path, sizeof(path), how, sizeof(how)));
    CHECK(strcmp(path, "cli.cue") == 0);
    CHECK(nr_disc_resolve("", "cfg.cue", "img.cue", &l, path, sizeof(path), how, sizeof(how)));
    CHECK(strcmp(path, "cfg.cue") == 0);
    CHECK(nr_disc_resolve("", "", "any_name.iso", &l, path, sizeof(path), how, sizeof(how)));
    CHECK(strstr(path, "nrtest_gamedata") != NULL);

    /* overlay: the drive serves the replacement, the image file never changes */
    nb = nr_read_file("nrtest_gamedata/any_name.iso", &before);
    d = nr_disc_open("nrtest_gamedata/any_name.iso", err, sizeof(err));
    CHECK(d != NULL);
    if (d) {
        static u8 big[5000];
        memset(big, 'M', sizeof(big));
        CHECK(nr_iso_mount(d, err, sizeof(err)));
        CHECK(nr_disc_overlay_file(d, "SYSTEM.CNF", big, sizeof(big), err, sizeof(err)));
        CHECK_EQ(nr_disc_overlay_count(d), 1);
        CHECK(!nr_disc_overlay_file(d, "NOTFOUND.BIN", big, 10, err, sizeof(err)));
        {
            /* re-read through the raw sector path, as the emulated drive does */
            u8 raw[2352];
            CHECK(nr_disc_read_raw(d, 18, raw));
            CHECK(nr_disc_read_raw(d, 40 + 150, raw));    /* first virtual sector after the disc */
            CHECK_EQ(raw[24], 'M');
        }
        nr_disc_close(d);
    }
    na = nr_read_file("nrtest_gamedata/any_name.iso", &after);
    CHECK(nb == na && nb > 0 && memcmp(before, after, (size_t)nb) == 0);
    free(before); free(after);
    (void)buf; (void)sz;
    remove("nrtest_gamedata/any_name.iso");
    remove("nrtest_gamedata/readme.txt");
    rmdir_compat("nrtest_gamedata");

    /* ini updater keeps comments and other keys */
    { const char *ini = "# comment\n[game]\n; disc = \n[video]\nscale = 2\n"; nr_write_file("nrtest.ini", ini, strlen(ini)); }
    CHECK(nr_config_update_file("nrtest.ini", "game.disc", "C:\\x.cue"));
    CHECK(nr_config_update_file("nrtest.ini", "video.scale", "4"));
    CHECK(nr_config_update_file("nrtest.ini", "audio.volume", "80"));
    {
        nr_config *cf = nr_config_load("nrtest.ini");
        u8 *t;
        CHECK(strcmp(nr_config_get(cf, "game.disc", ""), "C:\\x.cue") == 0);
        CHECK_EQ(nr_config_get_int(cf, "video.scale", 0), 4);
        CHECK_EQ(nr_config_get_int(cf, "audio.volume", 0), 80);
        nr_config_free(cf);
        if (nr_read_file("nrtest.ini", &t) > 0) { CHECK(strstr((char *)t, "# comment") != NULL); free(t); }
    }
    remove("nrtest.ini");
}


/* ------------------------------------------------------------ HID parser */

static void test_hid(void)
{
    /* a typical generic USB gamepad ("PC Twin Shock" style): 5 axes, a hat,
     * 12 buttons and vendor padding */
    static const u8 desc[] = {
        0x05, 0x01, 0x09, 0x04, 0xA1, 0x01,
        0xA1, 0x02,
        0x75, 0x08, 0x95, 0x05, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x35, 0x00, 0x46, 0xFF, 0x00,
        0x09, 0x30, 0x09, 0x31, 0x09, 0x32, 0x09, 0x32, 0x09, 0x35, 0x81, 0x02,
        0x75, 0x04, 0x95, 0x01, 0x25, 0x07, 0x46, 0x3B, 0x01, 0x65, 0x14, 0x09, 0x39, 0x81, 0x42,
        0x65, 0x00, 0x75, 0x01, 0x95, 0x0C, 0x25, 0x01, 0x45, 0x01, 0x05, 0x09, 0x19, 0x01, 0x29, 0x0C, 0x81, 0x02,
        0x06, 0x00, 0xFF, 0x75, 0x01, 0x95, 0x08, 0x25, 0x01, 0x45, 0x01, 0x09, 0x01, 0x81, 0x02,
        0xC0,
        0xA1, 0x02, 0x75, 0x08, 0x95, 0x07, 0x46, 0xFF, 0x00, 0x26, 0xFF, 0x00, 0x09, 0x02, 0x91, 0x02, 0xC0,
        0xC0 };
    /* the same with a report ID and signed 16-bit axes */
    static const u8 desc2[] = {
        0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0x85, 0x03,
        0x16, 0x00, 0x80, 0x26, 0xFF, 0x7F, 0x75, 0x10, 0x95, 0x02, 0x09, 0x30, 0x09, 0x31, 0x81, 0x02,
        0x05, 0x09, 0x19, 0x01, 0x29, 0x08, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
        0xC0 };
    nr_hid_layout l;
    nr_hid_state st;
    u8 rep[8] = { 0x00, 0xFF, 0x80, 0x80, 0x80, 0x00, 0x00, 0x00 };
    u8 rep2[6] = { 0x03, 0x00, 0x80, 0xFF, 0x7F, 0x81 };
    fprintf(stderr, "[hid]\n");
    CHECK(nr_hid_parse(desc, sizeof(desc), &l));
    CHECK_EQ(l.naxes, 5);
    CHECK_EQ(l.nhats, 1);
    CHECK_EQ(l.nbuttons, 12);
    CHECK(!l.uses_report_ids);
    CHECK_EQ(l.top_usage, 0x04);
    /* hat East (2), button 3 (bit 2 of the 12 that follow the 4-bit hat) */
    rep[5] = (u8)(2 | (1u << (4 + 2)));
    nr_hid_state_reset(&st);
    nr_hid_decode(&l, rep, sizeof(rep), &st);
    CHECK_EQ((u16)st.axis[0], (u16)-32768);
    CHECK_EQ(st.axis[1], 32767);
    CHECK(st.axis[2] > -200 && st.axis[2] < 200);
    CHECK_EQ(st.hat[0], 2);
    CHECK_EQ(st.buttons, 1u << 2);
    /* null hat value (outside 0..7) means centred; button 12 */
    rep[5] = 0x0F; rep[6] = 0x80;
    nr_hid_decode(&l, rep, sizeof(rep), &st);
    CHECK_EQ(st.hat[0], -1);
    CHECK((st.buttons & (1u << 11)) != 0);
    /* report IDs and signed axes */
    CHECK(nr_hid_parse(desc2, sizeof(desc2), &l));
    CHECK(l.uses_report_ids);
    CHECK_EQ(l.naxes, 2);
    CHECK_EQ(l.nbuttons, 8);
    nr_hid_state_reset(&st);
    nr_hid_decode(&l, rep2, sizeof(rep2), &st);
    CHECK_EQ((u16)st.axis[0], (u16)-32768);
    CHECK_EQ(st.axis[1], 32767);
    CHECK_EQ(st.buttons, 0x81);
    rep2[0] = 0x04;                       /* another report ID: ignored */
    rep2[5] = 0x00;
    nr_hid_decode(&l, rep2, sizeof(rep2), &st);
    CHECK_EQ(st.buttons, 0x81);
    /* malformed / non-gamepad descriptors are rejected */
    CHECK(!nr_hid_parse(desc, 10, &l));
    {
        static const u8 kbd[] = { 0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01,
                                  0x75, 0x01, 0x95, 0x08, 0x81, 0x02, 0xC0 };
        CHECK(!nr_hid_parse(kbd, sizeof(kbd), &l));
    }
}

/* ------------------------------------------------------------ launcher session */

static void test_session(void)
{
    char t[33], u[33];
    fprintf(stderr, "[session]\n");
    nr_session_token(t);
    nr_session_token(u);
    CHECK_EQ(strlen(t), 32);
    CHECK(strcmp(t, u) != 0);
#ifdef _WIN32
    _putenv_s(NR_SESSION_ENV, t);
#else
    setenv(NR_SESSION_ENV, t, 1);
#endif
    CHECK(nr_session_valid(t));
    CHECK(!nr_session_valid(u));
    CHECK(!nr_session_valid(""));
    CHECK(!nr_session_valid(NULL));
}

/* ---------------------------------------------------------------- HLE */

static void test_hle(void)
{
    psx *p = new_machine();
    fprintf(stderr, "[hle]\n");
    /* A0 table entry 0x1B (strlen) dispatches through the kernel vector */
    {
        u32 prog[] = { ADDIU(10, 0, 0xA0), LUI(4, 0x8001), ORI(4, 4, 0x0200), JAL(0xA0), ADDIU(9, 0, 0x1B), ADDU(16, 2, 0), JR(31), NOP };
        int i;
        for (i = 0; i < 6; i++) psx_ram_w8(p, 0x80010200u + (u32)i, (u8)"NASCAR"[i]);
        psx_ram_w8(p, 0x80010206u, 0);
        /* jal to 0xA0 (KUSEG) */
        prog[3] = JAL(0x000000A0);
        run_prog(p, prog, (int)NR_ARRAY_COUNT(prog), 10000);
        CHECK_EQ(p->cpu.r[16], 6);
    }
    psx_destroy(p);
}

/* ---------------------------------------------------------------- data tests */

static u32 vram_crc(psx *p) { return nr_crc32(0, p->gpu.vram, PSX_VRAM_W * PSX_VRAM_H * 2); }

/* Scripted input used by the race regression test: confirm through the
 * menus (1 Player > Single Race > car > track) and hold the accelerator. */
static const char *k_race_script =
    "3610 cross\n3618 none\n3730 cross\n3738 none\n3850 cross\n3858 none\n3970 cross\n3978 none\n"
    "4090 cross\n4098 none\n4210 cross\n4218 none\n4330 cross\n4338 none\n4450 cross\n4458 none\n4700 cross\n";

static const nr_gfx_settings *g_test_gfx;   /* enhanced rendering for the next run (NULL = console) */
static const char *g_test_memcard;          /* memory card for the next run (NULL = none) */
static bool g_test_pad2;                    /* controller in port 2 for the next run */
static int g_test_threads;                  /* of the software renderer (0 = as many as there are processors) */

/* Two-player scripts: "2 Players" in the menu, then both controllers drive
 * through split screen. They differ only in when the input starts. */
static const char *k_race2p_early_script =
    "3530 down | none\n3538 none | none\n3610 cross | cross\n3618 none | none\n3730 cross | cross\n"
    "3738 none | none\n3850 cross | cross\n3858 none | none\n3970 cross | cross\n3978 none | none\n"
    "4090 cross | cross\n4098 none | none\n4210 cross | cross\n4218 none | none\n4330 cross | cross\n"
    "4338 none | none\n4450 cross | cross\n4458 none | none\n4700 cross | cross\n"
    "4950 cross | cross right\n4970 cross | cross\n5150 cross | cross left\n5170 cross | cross\n";
static const char *k_race2p_late_script =
    "3600 down | none\n3608 none | none\n3660 cross | cross\n3668 none | none\n3780 cross | cross\n"
    "3788 none | none\n3900 cross | cross\n3908 none | none\n4020 cross | cross\n4028 none | none\n"
    "4140 cross | cross\n4148 none | none\n4260 cross | cross\n4268 none | none\n4380 cross | cross\n"
    "4388 none | none\n4500 cross | cross\n4508 none | none\n4700 cross | cross\n"
    "4950 cross | cross right\n4970 cross | cross\n5150 cross | cross left\n5170 cross | cross\n";

/* Native race progress on the scripted 5,600-frame runs with every trial
 * registered (NR_TEST_GEOMETRY=1, the same set as --profile-race).
 * Interpreted instructions and refused native calls must not grow. Lower
 * these ceilings when a validated conversion improves them. Measured on
 * 2026-12-28 with the cars in the instruction-level models; they match
 * docs/STATUS.md. */
typedef struct {
    const char *name;
    u64 max_instructions;
    u64 max_declined;
} native_progress;

static const native_progress k_progress_race = { "race", 110964610u, 0u };
static const native_progress k_progress_2p_early = { "2P early", 115652314u, 0u };
static const native_progress k_progress_2p_late = { "2P late", 113880105u, 0u };

static void check_native_progress(const psx *p, const native_progress *limit)
{
    u64 calls = 0, declined = 0;
    int j;
    for (j = 0; j < p->novr; ++j) {
        if (p->ovr[j].observe_only) continue;
        calls += p->ovr[j].calls;
        declined += p->ovr[j].declined;
    }
    fprintf(stderr, "  %s native progress: instructions=%llu calls=%llu declined=%llu\n", limit->name,
            (unsigned long long)p->instr_count, (unsigned long long)calls, (unsigned long long)declined);
    CHECK(p->instr_count <= limit->max_instructions);
    CHECK(declined <= limit->max_declined);
    if (p->instr_count > limit->max_instructions || declined > limit->max_declined)
        fprintf(stderr, "  %s: more interpreted instructions or refused native calls than the recorded ceiling\n",
                limit->name);
}

enum { GEOMETRY_TRIAL_COUNT = 127 }; /* Includes native continuations. */

static bool camera_case(u32 addr)
{
    return addr == 0x8001025cu || addr == 0x8001032cu || addr == 0x8001de5cu;
}

static bool geometry_case(u32 addr)
{
    if (camera_case(addr)) return true;
    switch (addr) {
    case 0x800a4948u: case 0x800a4958u: case 0x800a49d0u: case 0x80018448u:
    case 0x800151e4u: case 0x8003b7dcu: case 0x80063af4u: case 0x80018ef0u:
    case 0x80063c08u: case 0x80015b74u: case 0x800395e4u:
        return true;
    default: return false;
    }
}

/* Replay a small input against the loaded disc code in isolated RAM. No
 * executable bytes or disc data are persisted by this test. */
static void prepare_geometry_case(psx *p, u32 address)
{
    u32 *r = p->cpu.r, base = 0x80100000u;
    unsigned i;
    p->next_event = UINT64_MAX;
    p->cpu.cop0[C0_SR] = 1u << 30;
    r[2] = r[4] = base;
    r[5] = base + 512;
    r[6] = base + 1024;
    r[7] = 3;
    r[28] = base;
    r[29] = base + 2000;
    r[31] = 0x80001000u;
    for (i = 0; i < 3; ++i)
        p->gte.control.rotation.packed[2 * i] = 4096;
    p->gte.control.focal = 128;
    psx_ram_w32(p, base, 0x00020001u);
    psx_ram_w32(p, base + 4, 256);
    psx_ram_w32(p, base + 8, 512);
    psx_ram_w32(p, base + 2016, 1);
    if (camera_case(address)) {
        for (i = 0; i < 12; ++i)
            psx_ram_w32(p, base + 4 * i, (i & 1 ? 0xffff0000u : 0x10000u) + i * 37);
    }
    switch (address) {
    case 0x800a4948u: case 0x800a4958u:
        p->cpu.cop0[C0_SR] = 0;
        psx_ram_w32(p, 0x800adce0u, r[31]);
        break;
    case 0x800a49d0u:
        r[4] = 256;
        break;
    case 0x80018448u:
        r[4] = 16;
        psx_ram_w32(p, base + 0x4c4, base + 64);
        psx_ram_w16(p, base + 96, 0x1234);
        break;
    case 0x800151e4u:
        r[6] = 3;
        break;
    case 0x8003b7dcu:
        r[7] = base;
        break;
    case 0x80063af4u:
        psx_ram_w32(p, 0x800af6d4u, base + 300);
        psx_ram_w32(p, base + 4, base + 500);
        psx_ram_w32(p, base + 0x824, base + 1000);
        psx_ram_w8(p, base + 28, 3);
        break;
    case 0x80015b74u:
        psx_ram_w32(p, base, base + 256);
        psx_ram_w32(p, base + 292, base + 512);
        break;
    case 0x8001006cu: case 0x8001010cu: case 0x80016784u: case 0x80048490u:
        r[6] = 2;
        break;
    case 0x80015928u: case 0x800485d4u:
        r[5] = 4;
        break;
    case 0x8001520cu:
        r[6] = 1;
        r[8] = 0x00020001u;
        r[10] = 3;
        break;
    case 0x80063b6cu:
        r[11] = 1;
        r[2] = 0x00020001u;
        r[14] = 256;
        r[15] = 0;
        break;
    case 0x8003b7fcu:
        r[7] = base;
        r[2] = 0x01c66000u;
        break;
    default: break;
    }
}

static void prepare_batch(psx *p, u32 address, unsigned variant)
{
    u32 *r = p->cpu.r, base = 0x80100000u;
    p->next_event = variant == 3 ? 7 : 512;
    /* Warm the same instructions touched by one full iteration, then
     * sweep every possible event position in the next one. */
    if (variant >= 4) {
        u32 pc = address & 0x1fffffu;
        p->next_event = variant - 3;
        if (address == 0x8001a3a8u) cpu_native_block(p, pc, pc + 20);
        else {
            cpu_native_block(p, pc, pc + 32);
            cpu_native_block(p, 0xa0b78, 0xa0b90);
        }
    }
    if (address == 0x8001a3a8u) {
        psx_ram_w8(p, 0x800af720u, (u8)(variant != 0));
    } else if (address == 0x800a0b30u) {
        r[3] = UINT32_MAX;
        r[4] = 42;
        psx_ram_w32(p, 0x800adad0u, variant ? 10 : 42);
        psx_ram_w32(p, r[29] + 16, variant == 2 ? 0 : 100);
    } else {
        unsigned i;
        psx_ram_w32(p, 0x1f800018u, base + 2048);
        psx_ram_w32(p, 0x1f800014u, base + (variant == 2 ? 2048 : 1024));
        psx_ram_w32(p, 0x1f80000cu, variant ? 0x12348001u : 0x4567u);
        for (i = 0; i < 4; ++i) {
            u32 src = base + 32 * i;
            r[4 + i] = src;
            psx_ram_w16(p, src + 6, (u16)(11 + i));
            psx_ram_w32(p, src + 8, 0x20000u + i);
            psx_ram_w16(p, src + 12, (u16)(i * 10 - 20));
            psx_ram_w32(p, src + 16, 0x7f00u + i);
        }
    }
}

static bool hot_case(u32 addr)
{
    return addr == 0x800a0990u || addr == 0x8001f560u || addr == 0x8009358cu || addr == 0x80090e1cu ||
           addr == 0x8001a1b4u || addr == 0x8001a1c8u;
}

static void prepare_hot(psx *p, u32 addr, unsigned variant)
{
    u32 *r = p->cpu.r, base = 0x80100000u;
    p->next_event = variant == 3 ? 1 : variant == 1 ? 260 : 512;
    if (addr == 0x800a0990u) {
        r[4] = variant == 1 ? 1 : variant == 2 ? 0 : UINT32_MAX;
        if (variant == 1 || variant == 7) r[29] = 0x800ad940u;
        if (variant == 7) p->stall = 8;
        p->timers[1].mode = variant == 8 ? 0 : 0x100;
        p->timers[1].counter = 17;
        psx_ram_w32(p, 0x800ac9a0u, 65530);
        psx_ram_w32(p, 0x800adad0u, 1234);
        if (variant >= 4) {
            cpu_native_block(p, 0xa0990, 0xa0b08);
            p->next_event = variant == 4 ? 18 : variant == 5 ? 41 : 87;
        }
        return;
    }
    if (addr == 0x8001a1b4u || addr == 0x8001a1c8u) {
        unsigned i;
        r[4] = base;
        if (variant == 4 || variant == 5) {
            cpu_native_block(p, 0x1a1b4, 0x1a24c);
            p->next_event = variant == 4 ? 35 : 15;
        }
        r[5] = base + 40;
        r[6] = base + 512;
        r[7] = base + 1024;
        psx_ram_w16(p, r[7], 2);
        psx_ram_w16(p, r[7] + 32, 1);
        for (i = 0; i < 5; ++i)
            psx_ram_w32(p, base + 8*i, 0x01000000u | (variant == 2 ? 0 : i*7 + 1));
        r[2] = 0;
        r[9] = psx_ram_r32(p, base);
        r[10] = 0xffffffu;
        r[11] = 0xff000000u;
        return;
    }
    r[2] = 0;
    r[17] = variant != 1;
    r[18] = 0x800b7068u;
    r[19] = variant == 2;
    r[29] = base + 2000;
    r[31] = 0x80001000u;
    psx_ram_w32(p, 0x800aa598u, base);
    psx_ram_w32(p, base + 0x900, 42);
    psx_ram_w32(p, 0x800b8d1cu, variant == 2 && addr == 0x8009358cu ? 41 : 42);
    psx_ram_w8(p, 0x800b8d25u, 0xf8);
    psx_ram_w8(p, 0x800b8d26u, variant == 1 && addr == 0x8009358cu ? 2 : 0xf8);
    psx_ram_w32(p, 0x800af714u, 0);
}

static void compare_geometry_variant(const psx *game, const psx_override *o, unsigned variant)
{
    psx *ref = psx_create(), *native = psx_create();
    u32 end;
    u64 cycles = 0;
    bool accepted;
    CHECK(ref && native);
    if (!ref || !native) goto done;
    memcpy(ref->ram + 0x10000, game->ram + 0x10000, 0xa0000);
    memcpy(native->ram + 0x10000, ref->ram + 0x10000, 0xa0000);
    prepare_geometry_case(ref, o->addr);
    prepare_geometry_case(native, o->addr);
    bool batch = o->addr == 0x8001a3a8u || o->addr == 0x800a0b30u || o->addr == 0x80062888u;
    bool hot = hot_case(o->addr);
    if (hot) {
        prepare_hot(ref, o->addr, variant);
        prepare_hot(native, o->addr, variant);
    }
    if (batch) {
        prepare_batch(ref, o->addr, variant);
        prepare_batch(native, o->addr, variant);
    }
    cpu_set_pc(ref, o->addr);
    cpu_set_pc(native, o->addr);
    accepted = o->fn(native, &cycles);
    /* Refusals: a cold poll that cannot fit, and VideoTimer without its
     * line-clocked timer. An interrupted caller's stall no longer refuses:
     * the dispatcher bounds and charges nested calls. */
    if ((batch || hot) && (variant == 3 || (hot && variant >= 8))) {
        CHECK(!accepted);
        CHECK(!memcmp(&ref->cpu, &native->cpu, sizeof(ref->cpu)));
        CHECK(!memcmp(ref->ram, native->ram, PSX_RAM_SIZE));
        CHECK(!memcmp(ref->scratch, native->scratch, sizeof(ref->scratch)));
        goto done;
    }
    CHECK(accepted);
    if (!accepted) goto done;
    end = native->ovr_resume ? native->ovr_resume : native->cpu.r[31];
    if (batch || hot) {
        /* WaitForCounter may end on the load that crosses the event. */
        bool crossing = o->addr == 0x800a0b30u && native->next_event < 6 && cycles == 6;
        CHECK(cycles && (cycles <= native->next_event || crossing));
        if (cycles > native->next_event && !crossing) goto done;
        cpu_run(ref, cycles);
        CHECK(!ref->cpu.branch);
        CHECK_EQ(ref->cpu.next_pc, end + 4);
    } else do {
        cpu_run(ref, ref->cycles + 1);
    } while ((ref->cpu.pc != end || ref->cpu.branch) && ref->cycles < 1600 && !ref->stop);
    CHECK_EQ(ref->cpu.pc, end);
    CHECK_EQ(ref->cycles, cycles);
    CHECK_EQ(ref->cpu.r[2], native->cpu.r[2]);
    if (hot) {
        CHECK(!memcmp(ref->timers, native->timers, sizeof(ref->timers)));
        CHECK(!memcmp(ref->cpu.ic_valid, native->cpu.ic_valid, sizeof(ref->cpu.ic_valid)));
        CHECK(!memcmp(ref->cpu.ic_tag, native->cpu.ic_tag, sizeof(ref->cpu.ic_tag)));
    }
    if (batch || hot || native->ovr_resume || camera_case(o->addr))
        CHECK(!memcmp(ref->cpu.r, native->cpu.r, sizeof(ref->cpu.r)));
    CHECK_EQ(ref->cpu.pend_reg, native->cpu.pend_reg);
    if (ref->cpu.pend_reg) CHECK_EQ(ref->cpu.pend_val, native->cpu.pend_val);
    CHECK(!memcmp(&ref->gte.data, &native->gte.data, sizeof(ref->gte.data)));
    CHECK(!memcmp(&ref->gte.control, &native->gte.control, sizeof(ref->gte.control)));
    CHECK_EQ(ref->cpu.cop0[C0_SR], native->cpu.cop0[C0_SR]);
    CHECK(!memcmp(ref->ram, native->ram, PSX_RAM_SIZE));
    CHECK(!memcmp(ref->scratch, native->scratch, sizeof(ref->scratch)));
done:
    if (ref) psx_destroy(ref);
    if (native) psx_destroy(native);
}

static void compare_geometry_case(const psx *game, const psx_override *o)
{
    compare_geometry_variant(game, o, 0);
}

static void test_geometry_block(const psx_override *o)
{
    psx *p = psx_create();
    u64 cost = 0;
    u32 vertex = 0x80100000u;
    CHECK(p != NULL);
    if (!p) return;
    p->cpu.cop0[C0_SR] = 1u << 30;
    p->next_event = UINT64_MAX;
    if (o->addr == 0x800a4958u) {
        CHECK(o->fn(p, &cost));
        CHECK_EQ(p->gte.control.cue_offset, 0x01400000u);
        CHECK_EQ(p->gte.control.cue_scale, 0xffffef9eu);
        CHECK_EQ(p->gte.control.focal, 1000);
    } else {
        u32 offset = o->addr == 0x80038374u ? 0x70 : o->addr == 0x80039844u ? 0x48 : 0x88;
        int i;
        for (i = 0; i < 3; ++i) p->gte.control.rotation.packed[2 * i] = 4096;
        p->gte.control.translation[0] = 4;
        p->cpu.r[29] = 0x80100100u;
        p->cpu.r[o->addr == 0x80039844u ? 20 : 6] = vertex;
        psx_ram_w32(p, vertex, 0xfffe0003u);
        psx_ram_w32(p, vertex + 4, 9);
        psx_ram_w32(p, p->cpu.r[29] + offset, 0xffffffffu);
        CHECK(o->fn(p, &cost));
        CHECK_EQ(psx_ram_r32(p, vertex), 0xfffe0007u);
        CHECK_EQ(psx_ram_r16(p, vertex + 4), 9);
        CHECK_EQ(psx_ram_r32(p, p->cpu.r[29] + offset), 0);
        CHECK_EQ(p->ovr_resume, o->addr + 60);
    }
    CHECK(cost > 0);
    psx_destroy(p);
}

static void test_transform_depth(const psx_override *o)
{
    psx *p = psx_create();
    u64 cost = 0;
    int i;
    CHECK(p != NULL);
    if (!p) return;
    p->cpu.cop0[C0_SR] = 1u << 30;
    p->next_event = UINT64_MAX;
    p->cpu.r[4] = 0x80100000u;
    p->cpu.r[5] = 0x80100010u;
    p->cpu.r[6] = 1;
    p->cpu.r[7] = 4;
    /* Identity rotation, input (6, 10, 12), shifted depth plus bias = 8. */
    for (i = 0; i < 3; ++i) p->gte.control.rotation.packed[2 * i] = 4096;
    psx_ram_w32(p, p->cpu.r[4], 0x000a0006u);
    psx_ram_w32(p, p->cpu.r[4] + 4, 12);
    CHECK(o->fn(p, &cost));
    CHECK(cost > 0);
    CHECK_EQ(psx_ram_r32(p, p->cpu.r[5]), 0xfffb0003u);
    CHECK_EQ(psx_ram_r16(p, p->cpu.r[5] + 4), 6);
    CHECK_EQ(p->gte.data.sign_input, 8);
    CHECK_EQ(p->cpu.r[2], 28);
    psx_destroy(p);
}

static void test_cross_wide(const psx_override *o)
{
    psx *p = psx_create();
    u64 cost = 0;
    CHECK(p != NULL);
    if (!p) return;
    p->cpu.cop0[C0_SR] = 1u << 30;
    p->next_event = UINT64_MAX;
    p->cpu.r[4] = 0x80100000u;
    p->cpu.r[5] = 0x80100010u;
    p->cpu.r[6] = 0x80100020u;
    /* Q16 unit X crossed with negative unit Y. */
    psx_ram_w32(p, p->cpu.r[4], 65536u);
    psx_ram_w32(p, p->cpu.r[5] + 4, 0xffff0000u);
    CHECK(o->fn(p, &cost));
    CHECK(cost > 0);
    CHECK_EQ(psx_ram_r32(p, p->cpu.r[6]), 0);
    CHECK_EQ(psx_ram_r32(p, p->cpu.r[6] + 4), 0);
    CHECK_EQ(psx_ram_r32(p, p->cpu.r[6] + 8), 0xffff0000u);
    psx_destroy(p);
}

static int g_test_parts;
static bool g_test_extras;                  /* the lost truck (in place of number 2) and the lost lines */

static bool start_game(nr_app *a, const char *path, const char *script, bool verify)
{
    memset(a, 0, sizeof(*a));
    nr_options_default(&a->opt);
    a->opt.physics_step = 0;   /* regression values follow the console behaviour */
    if (g_test_parts) { a->opt.physics_step = 30; a->opt.physics_parts = g_test_parts; }
    nr_strlcpy(a->opt.disc_path, path, sizeof(a->opt.disc_path));
    if (g_test_extras) { a->opt.lost_truck = 2; a->opt.lost_lines = true; }
    a->opt.headless = true;
    a->opt.log_level = NR_LOG_ERROR;
    a->opt.memcard_path[0][0] = 0;   /* no memory card: deterministic */
    if (g_test_memcard) nr_strlcpy(a->opt.memcard_path[0], g_test_memcard, sizeof(a->opt.memcard_path[0]));
    a->opt.pad2 = g_test_pad2;
    a->opt.verify_natives = verify;
    if (script) nr_strlcpy(a->opt.input_script, script, sizeof(a->opt.input_script));
    if (g_test_gfx) a->opt.gfx = *g_test_gfx;
    a->opt.threads = g_test_threads;
    if (!nr_app_start(a)) return false;
    if (!verify && !g_test_parts && a->report.exe_sha1_match && getenv("NR_TEST_GEOMETRY")) {
        int before = a->p->novr;
        nr_register_geometry_trials(a->p);
        CHECK_EQ(a->p->novr - before, GEOMETRY_TRIAL_COUNT);
    }
    return true;
}

static u32 run_to(const char *path, const char *script, int frames, bool verify, nr_app *keep)
{
    nr_app a;
    u32 crc;
    if (!start_game(&a, path, script, verify)) { CHECK(!"failed to start the game"); nr_app_shutdown(&a); return 0; }
    while ((int)a.frame < frames && !a.p->halted) nr_app_frame(&a);
    CHECK(!a.p->halted);
    crc = vram_crc(a.p);
    if (keep) { *keep = a; return crc; }
    nr_app_shutdown(&a);
    return crc;
}

bool test_play_start(nr_app *a, const char *card, bool pad2)
{
    bool ok;
    g_test_memcard = card;
    g_test_pad2 = pad2;
    ok = start_game(a, getenv("NR_DISC"), NULL, false);
    g_test_memcard = NULL;
    g_test_pad2 = false;
    return ok;
}

static u32 golden_get(const char *key)
{
    u8 *txt;
    long n = nr_read_file(NR_GOLDEN_FILE, &txt);
    char *k;
    u32 v = 0;
    if (n < 0) return 0;
    k = strstr((char *)txt, key);
    if (k) v = (u32)strtoul(k + strlen(key), NULL, 16);
    free(txt);
    return v;
}

/* The checks with the game's data are seventeen runs of the game that do not
 * depend on each other. Each one is a program of its own ("--data-part"), as
 * many at once as the processors this program may use (nr_cpu_limit); the
 * one that started them adds up what they report. "--serial" runs them one
 * after another in this program, for a debugger. */
enum { PART_ENHANCED, PART_CUPS, PART_CLASSES, PART_HIDDEN, PART_MODES, PART_MODES2, PART_DRIVE, PART_DRIVE2, PART_CONTROLS, PART_RACE, PART_2P_EARLY, PART_2P_LATE, PART_FINE, PART_EXTRAS, PART_CARD, PART_VERIFY, PART_BOOT, PART_COUNT };
/* The longest ones first. "enhanced" draws in software and is most of the
 * work: it may use every processor (0 threads), and the others, one processor
 * each, run beside it. */
static const struct { const char *name; int threads; } k_part[PART_COUNT] = {
    { "enhanced", 0 }, { "cups", 1 }, { "classes", 1 }, { "hidden", 1 }, { "modes", 1 }, { "modes2p", 1 }, { "drive", 1 }, { "drive2p", 1 }, { "controls", 1 },
    { "race", 1 }, { "race2p_early", 1 }, { "race2p_late", 1 }, { "fine", 1 }, { "extras", 1 }, { "card", 1 }, { "verify", 1 }, { "boot", 1 }
};
static bool g_serial;

/* every part writes its own input script: they run at the same time */
static const char *script_file(const char *name, const char *text)
{
    static char path[64];
    snprintf(path, sizeof(path), "nrtest_%s.txt", name);
    if (!nr_write_file(path, text, strlen(text))) fprintf(stderr, "  cannot write %s\n", path);
    return path;
}

static void remove_script(const char *name)
{
    char path[64];
    snprintf(path, sizeof(path), "nrtest_%s.txt", name);
    remove(path);
}

static u32 data_boot(const char *path)
{
    nr_app a;
    u32 crc, again;
    int i, ok = 0, total = 0;
    /* identification + every LSC decodes natively */
    crc = run_to(path, NULL, 400, false, &a);
    CHECK_EQ(a.report.status, NR_GAME_OK);
    CHECK(a.p->cd.sectors_read > 0);
    {
        /* the kernel's card routines patch the kernel, not the game: its code has to be as on the disc */
        const u32 from = 0x80010030u, to = 0x800AA590u;
        u8 *exe; u32 size, base;
        CHECK(nr_iso_read_file(a.disc, "SLUS_010.68", &exe, &size));
        base = nr_rd32(exe + 0x18);
        CHECK(from >= base && to - base + 0x800 <= size);
        CHECK(memcmp(a.p->ram + (from & 0x1FFFFF), exe + 0x800 + (from - base), to - from) == 0);
        free(exe);
    }
    for (i = 0; i < nr_iso_count(a.disc); i++) {
        const nr_iso_entry *e = nr_iso_get(a.disc, i);
        size_t l = strlen(e->path);
        if (l > 4 && strcmp(e->path + l - 4, ".LSC") == 0) {
            u8 *buf; u32 sz; nr_image img; char err[128];
            total++;
            if (nr_iso_read_file(a.disc, e->path, &buf, &sz)) {
                if (nr_lsc_decode(buf, sz, &img, err, sizeof(err))) { ok++; nr_image_free(&img); }
                else fprintf(stderr, "  %s: %s\n", e->path, err);
                free(buf);
            }
        }
    }
    CHECK_EQ(ok, total);
    CHECK_EQ(total, 70);
    nr_app_shutdown(&a);

    /* determinism */
    again = run_to(path, NULL, 400, false, NULL);
    CHECK_EQ(crc, again);
    return crc;
}

/* native routines are bit-exact against the original code */
static u32 data_verify(const char *path)
{
    int k;
    nr_app v;
    run_to(path, NULL, 1500, true, &v);
    for (k = 0; k < v.p->novr; k++) {
        CHECK_EQ(v.p->ovr[k].verified_bad, 0);
        if (!v.p->ovr[k].observe_only) CHECK(v.p->ovr[k].verified_ok > 0);
    }
    nr_app_shutdown(&v);
    return 0;
}

/* memory card: Game Options > Load and Save > Save on a new card, then
 * check the directory entry written to the card image (the game first
 * reports "Save Not Found", saves, and the file holds the EA save). */
static u32 data_card(const char *path)
{
    static const char k_save_script[] =
        "3610 cross\n3618 none\n3660 triangle\n3668 none\n3700 down\n3706 none\n3720 down\n3726 none\n"
        "3740 down\n3746 none\n3760 down\n3766 none\n3780 down\n3786 none\n3810 cross\n3818 none\n"
        "3840 down\n3846 none\n3860 down\n3866 none\n3890 cross\n3898 none\n3955 up\n3961 none\n"
        "3975 cross\n3983 none\n";
    u8 *mc = NULL;
    long n;
    char card[1024];
    /* the engine keeps relative card names in its data folder, which is
     * not the working directory when the tests run from elsewhere */
    nr_data_path(card, sizeof(card), "nrtest_card.mcd");
    remove(card);
    g_test_memcard = "nrtest_card.mcd";
    run_to(path, script_file("card", k_save_script), 4300, false, NULL);
    g_test_memcard = NULL;
    n = nr_read_file(card, &mc);
    CHECK_EQ(n, 128 * 1024);
    if (n == 128 * 1024) {
        CHECK(mc[0] == 'M' && mc[1] == 'C');
        CHECK_EQ(mc[128], 0x51);                                   /* first block in use */
        CHECK(memcmp(mc + 128 + 10, "BASLUS-01068", 12) == 0);     /* the game's save file */
    }
    free(mc);
    remove(card);
    remove_script("card");
    return 0;
}

/* the race with the cars moved in short parts (engine.physics_parts = fine):
 * two parts of 5 ticks per steady step of 10, the bodies tested in each, and
 * a race that goes on as usual */
static u32 data_fine(const char *path)
{
    nr_app fa;
    nr_gamestate gs;
    nr_gs_car cars[NR_GS_CARS_MAX];
    u64 parts = 0, tested = 0;
    int k, n, moving = 0;
    g_test_parts = NR_PARTS_FINE;
    run_to(path, script_file("fine", k_race_script), 5600, false, &fa);
    g_test_parts = 0;
    CHECK_EQ(fa.p->cpu_overclock, 2);
    for (k = 0; k < fa.p->novr; k++) {
        if (strcmp(fa.p->ovr[k].name, "Cars: next part") == 0) parts = fa.p->ovr[k].calls;
        if (strcmp(fa.p->ovr[k].name, "Cars: test the bodies") == 0) tested = fa.p->ovr[k].calls;
    }
    CHECK(nr_gamestate_read(fa.p, 0, &gs) && gs.in_race);
    n = nr_gamestate_cars(fa.p, cars, NR_GS_CARS_MAX);
    for (k = 0; k < n; k++) if (cars[k].speed_mph > 20 && cars[k].speed_mph < 250) moving++;
    fprintf(stderr, "  fine: %llu parts, %llu times tested, player at %u mph, %d of %d cars moving\n",
            (unsigned long long)parts, (unsigned long long)tested, gs.speed_mph, moving, n);
    CHECK(parts > 600 && parts % 2 == 0);
    CHECK_EQ(parts, tested);
    CHECK_EQ(n, 6);
    CHECK(moving >= 4);
    nr_app_shutdown(&fa);
    remove_script("fine");
    return 0;
}

/* what the original left unused (game.lost_truck, game.lost_lines): the
 * truck chosen in the menu, raced, and a rival put before it again and again */
static const char *k_truck_script =
    "3610 cross\n3618 none\n3730 cross\n3738 none\n3860 r1\n3868 none\n3970 cross\n3978 none\n"
    "4090 cross\n4098 none\n4210 cross\n4218 none\n4330 cross\n4338 none\n4450 cross\n4458 none\n4700 cross\n";

/* the rival's car a car's length ahead of the player's, a little slower */
static void put_ahead(psx *p, u32 me, u32 rival)
{
    u32 a = psx_ram_r32(p, me), b = psx_ram_r32(p, rival), i;
    for (i = 0x10; i < 0x14; i++) psx_ram_w8(p, b + i, psx_ram_r8(p, a + i));                      /* the track under it */
    for (i = 0; i < 9; i++) psx_ram_w32(p, b + 0x34 + i * 4, psx_ram_r32(p, a + 0x34 + i * 4));    /* orientation */
    for (i = 0; i < 3; i++) {
        s32 fwd = (s32)psx_ram_r32(p, a + 0x4C + i * 4), at = (s32)psx_ram_r32(p, a + NR_GS_OBJ_POS + i * 4) + (s32)(((s64)fwd * 3300) >> 16);
        psx_ram_w32(p, b + NR_GS_OBJ_POS + i * 4, (u32)at);
        psx_ram_w32(p, b + 0x64 + i * 4, (u32)at);
        psx_ram_w32(p, rival + 0x16C + i * 4, (u32)at);
        psx_ram_w32(p, rival + 0x154 + i * 4, (u32)((s32)psx_ram_r32(p, me + 0x154 + i * 4) * 7 / 8));
        psx_ram_w32(p, rival + 0x18C + i * 4, (u32)((s32)psx_ram_r32(p, me + 0x18C + i * 4) * 7 / 8));
    }
}

static u32 data_extras(const char *path)
{
    nr_app a;
    nr_gamestate gs;
    u32 me, rival = 0, ev = 0x800B0F40u + 17 * 8, first, k, heard = 0;
    char name[16] = "";
    g_test_extras = true;
    run_to(path, script_file("extras", k_truck_script), 5300, false, &a);
    /* record 33: model 35 and number 3, every other truck as it was */
    CHECK_EQ(psx_ram_r8(a.p, NR_GS_ROSTER + 33 * 12 + 6), 35);
    CHECK_EQ(psx_ram_r16(a.p, NR_GS_ROSTER + 33 * 12 + 4), 3);
    CHECK_EQ(psx_ram_r8(a.p, NR_GS_ROSTER + 34 * 12 + 6), 38);
    for (k = 0; k < 15; k++) name[k] = (char)psx_ram_r8(a.p, psx_ram_r32(a.p, NR_GS_ROSTER + 33 * 12) + k);
    CHECK(strcmp(name, "Jay Sauter") == 0);
    /* the race runs with it: roster id 33, blocks 105 to 107 of the disc */
    CHECK(nr_gamestate_read(a.p, 0, &gs) && gs.in_race);
    me = nr_gamestate_racer(a.p, gs.car);
    k = psx_ram_r16(a.p, gs.car + 0x1C) - 1000u;
    CHECK(me && k < 6);
    if (me && k < 6) {
        CHECK_EQ(psx_ram_r8(a.p, 0x800B0E42u + k * 8), 33);
        CHECK_EQ(psx_ram_r8(a.p, 0x800B0E46u + k * 8), 105);
        for (k = 0; k < 6 && !rival; k++) if (psx_ram_r32(a.p, NR_GS_RACER_LIST + k * 4) != me) rival = psx_ram_r32(a.p, NR_GS_RACER_LIST + k * 4);
        /* the narrator speaks of it, once in a while, with a clip of event 17 */
        first = psx_ram_r16(a.p, ev);
        for (k = 0; k < 900 && !a.p->halted; k++) {
            u32 clip;
            if (k % 120 == 0) put_ahead(a.p, me, rival);
            nr_app_frame(&a);
            clip = psx_ram_r32(a.p, 0x800AF780u);
            heard += clip >= first && clip < first + 6;
        }
        fprintf(stderr, "  extras: %u line(s) given, event 17 said for %u fields\n", nr_extras_lines_given(), heard);
        CHECK(!a.p->halted);
        CHECK(nr_extras_lines_given() >= 1 && nr_extras_lines_given() <= 2);   /* 21 s apart in this class */
        CHECK(heard > 20);
        CHECK(nr_gamestate_read(a.p, 0, &gs) && gs.in_race);
    }
    nr_app_shutdown(&a);
    g_test_extras = false;
    remove_script("extras");
    return 0;
}

/* scripted race (menus, loading, 3D race) */
static u32 data_race(const char *path)
{
    nr_app ra;
    u32 k, nz = 0, crc;
    crc = run_to(path, script_file("race", k_race_script), 5600, false, &ra);
    /* the race was actually reached: many 3D primitives in the last frames */
    fprintf(stderr, "  primitives: %llu\n", (unsigned long long)ra.p->gpu.prims); CHECK(ra.p->gpu.prims > 100000);
    /* RAM map (app/gamestate.h): the player's car is found, on its first
     * lap; player 2 does not exist in a one-player race. Without a memory
     * card the car is at 800C0B54 and has just hit the wall: the
     * speedometer of frame 5,599 shows 38 mph and the RAM holds 39 at
     * frame 5,600 (the HUD is drawn one frame later) */
    {
        nr_gamestate gs, g2;
        CHECK(nr_gamestate_read(ra.p, 0, &gs) && gs.in_race);
        fprintf(stderr, "  player car %08X: %u mph, lap %u\n", gs.car, gs.speed_mph, gs.lap + 1u);
        CHECK_EQ(gs.car, 0x800C0B54u);
        CHECK_EQ(gs.speed_mph, 39);
        CHECK_EQ(gs.lap, 0);
        CHECK_EQ(gs.position, 4);   /* the screen shows 4/6 */
        CHECK_EQ(nr_gamestate_racer(ra.p, gs.car), psx_ram_r32(ra.p, NR_GS_RACER_LIST + 3 * 4));   /* fourth of the list in race order */
        /* the six cars, the camera (from the game's view record) and the
         * voices the game places in the world (docs/RAM_MAP.md) */
        {
            nr_gs_car cars[NR_GS_CARS_MAX];
            nr_gs_camera cam;
            nr_gs_voice vs[24];
            int nc = nr_gamestate_cars(ra.p, cars, NR_GS_CARS_MAX), np = 0, k, humans = 0;
            for (k = 0; k < nc; k++) humans += cars[k].control == 0x01;
            CHECK_EQ(nc, 6);
            CHECK_EQ(humans, 1);
            CHECK(nr_gamestate_camera(ra.p, 0, &cam) && cam.from_view);
            fprintf(stderr, "  camera %d %d %d forward %.3f %.3f %.3f\n", cam.pos[0], cam.pos[1], cam.pos[2], cam.fwd[0], cam.fwd[1], cam.fwd[2]);
            CHECK_EQ((u32)cam.pos[0], 169886u);
            CHECK_EQ((u32)cam.pos[1], 35393u);
            CHECK_EQ((u32)cam.pos[2], 683449u);
            CHECK(nr_gamestate_voices(ra.p, &cam, 1, vs));
            for (k = 0; k < 24; k++) { np += vs[k].placed; CHECK_EQ(vs[k].player, 0); }
            fprintf(stderr, "  placed voices: %d\n", np);
            CHECK(np >= 1);
        }
        CHECK(!nr_gamestate_read(ra.p, 1, &g2));
    }
    /* kernel RAM reserved for translated texts (0x6000-0xBFFF) is never
     * touched by the game or by the HLE kernel */
    for (k = 0x6000; k < 0xC000; k++) if (ra.p->ram[k]) nz++;
    CHECK_EQ(nz, 0);
    /* every instruction-level model matches the interpreter on this code */
    CHECK_EQ(nr_step_check(ra.p->ram, 32, stderr), 0);
    if (getenv("NR_TEST_GEOMETRY")) {
        int j;
        check_native_progress(ra.p, &k_progress_race);   /* before the direct path tests run more code */
        for (j = ra.p->novr >= GEOMETRY_TRIAL_COUNT ? ra.p->novr - GEOMETRY_TRIAL_COUNT : 0; j < ra.p->novr; ++j) {
            const psx_override *o = &ra.p->ovr[j];
            if (o->addr == 0x800103e4u) test_cross_wide(o);
            if (o->addr == 0x80016140u || o->addr == 0x80048604u)
                test_transform_depth(o);
            bool local = o->addr == 0x80038374u || o->addr == 0x80039844u ||
                         o->addr == 0x8003bac0u;
            if (local || o->addr == 0x800a4958u) test_geometry_block(o);
            bool object = o->addr == 0x80048490u || o->addr == 0x8004852cu ||
                          o->addr == 0x800485d4u || o->addr == 0x80048654u;
            int index = j - (ra.p->novr - GEOMETRY_TRIAL_COUNT);
            if (hot_case(o->addr) || o->addr == 0x8001a3a8u || o->addr == 0x800a0b30u || o->addr == 0x80062888u) {
                unsigned variant;
                CHECK(o->calls > o->declined);
                unsigned count = o->addr == 0x8001a3a8u ? 14 : o->addr == 0x800a0b30u ? 33 :
                                 o->addr == 0x800a0990u ? 9 :
                                 o->addr == 0x8001a1c8u ? 6 : 4;
                for (variant = 0; variant < count; ++variant)
                    compare_geometry_variant(ra.p, o, variant);
            }
            if ((index >= 36 && index < 65) || geometry_case(o->addr))
                compare_geometry_case(ra.p, o);
            /* These paths have direct tests outside the scripted race. */
            CHECK(o->declined <= o->calls);
            /* Continuations may arrive only when the next event is too close. */
            if ((o->calls ||
                ((index < 65 || geometry_case(o->addr)) && !local && !object &&
                 o->addr != 0x800103e4u && o->addr != 0x80048604u &&
                o->addr != 0x80018f2cu /* inside Ribbon, which now runs through it */))) {
                CHECK(o->calls > o->declined);
            }
            CHECK(o->resumed <= o->calls - o->declined);
            fprintf(stderr, "  %s calls=%llu declined=%llu resumed=%llu\n", o->name,
                    (unsigned long long)o->calls, (unsigned long long)o->declined,
                    (unsigned long long)o->resumed);
        }
    }
    nr_app_shutdown(&ra);
    remove_script("race");
    return crc;
}

/* enhanced rendering (4x, 16x SSAA, 24-bit, bilinear, PGXP) leaves the
 * console VRAM - what the game sees - bit-identical */
static u32 data_enhanced(const char *path)
{
    nr_gfx_settings gs;
    u32 crc;
    nr_gfx_defaults(&gs);
    gs.internal_scale = 2; gs.antialias = 16; gs.true_color = true; gs.texture_filter = gs.sprite_filter = GFX_FILTER_BILINEAR; gs.pgxp = true;
    gs.post_fx = GFX_FX_CRT; gs.tonemap = GFX_TM_ACES;
    g_test_gfx = &gs;
    crc = run_to(path, script_file("enhanced", k_race_script), 5600, false, NULL);
    g_test_gfx = NULL;
    remove_script("enhanced");
    return crc;
}

/* two players: split screen reached with both vehicles driven. With
 * NR_TEST_GEOMETRY the trials run too and must give the same picture. */
static u32 data_2p(const char *path, bool late)
{
    const char *name = late ? "race2p_late" : "race2p_early";
    nr_app pa;
    u32 crc;
    g_test_pad2 = true;
    crc = run_to(path, script_file(name, late ? k_race2p_late_script : k_race2p_early_script), 5600, false, &pa);
    g_test_pad2 = false;
    CHECK(pa.p->gpu.prims > 100000);
    /* the game plays the sounds of the race for each player: player 1's on the
     * left speaker, player 2's on the right one (docs/RAM_MAP.md) */
    {
        nr_gs_camera cam[2];
        nr_gs_voice vs[24];
        int k, np[2] = { 0, 0 }, place[2] = { 0, 0 };
        CHECK(nr_gamestate_camera(pa.p, 0, &cam[0]) && nr_gamestate_camera(pa.p, 1, &cam[1]));
        CHECK(nr_gamestate_voices(pa.p, cam, 2, vs));
        /* each camera looks at its own player's car */
        for (k = 0; k < 2; k++) {
            nr_gamestate gs;
            const u8 *r = nr_gamestate_read(pa.p, k, &gs) ? psx_ram_ptr(pa.p, gs.car + NR_GS_OBJ_POS) : NULL;
            double ahead = 0, d2 = 0;
            int j;
            for (j = 0; r && j < 3; j++) { double d = (double)(s32)nr_rd32(r + 4 * j) - cam[k].pos[j]; ahead += d * cam[k].fwd[j]; d2 += d * d; }
            fprintf(stderr, "  player %d: camera %d %d %d%s, own car %.0f units ahead of %.0f\n", k + 1, cam[k].pos[0], cam[k].pos[1], cam[k].pos[2], cam[k].from_view ? "" : " (no view record)", ahead, sqrt(d2));
            CHECK(d2 > 0 && ahead > 0.9 * sqrt(d2));
            /* lap and place of each, from its own record (docs/RAM_MAP.md) */
            place[k] = gs.position;
            fprintf(stderr, "  player %d: lap %u, place %d\n", k + 1, gs.lap + 1u, place[k]);
            CHECK(gs.lap == 0 && place[k] >= 1 && place[k] <= 6);
        }
        CHECK(place[0] != place[1]);
        for (k = 0; k < 24; k++) {
            const u8 *r = psx_ram_ptr(pa.p, NR_GS_VOICES + (u32)k * NR_GS_VOICE_STRIDE);
            if (!vs[k].placed) continue;
            CHECK(r && r[NR_GS_VOICE_PAN] == (vs[k].player ? 0x7F : 0x00));
            np[vs[k].player]++;
        }
        fprintf(stderr, "  voices placed for player 1: %d, player 2: %d\n", np[0], np[1]);
        CHECK(np[0] >= 1 && (late || np[1] >= 1));     /* the late script leaves player 2 alone on the road */
    }
    if (getenv("NR_TEST_GEOMETRY")) check_native_progress(pa.p, late ? &k_progress_2p_late : &k_progress_2p_early);
    nr_app_shutdown(&pa);
    remove_script(name);
    return crc;
}

static u32 run_part(int k, const char *path)
{
    switch (k) {
    case PART_ENHANCED: return data_enhanced(path);
    case PART_RACE: return data_race(path);
    case PART_2P_EARLY: return data_2p(path, false);
    case PART_2P_LATE: return data_2p(path, true);
    case PART_FINE: return data_fine(path);
    case PART_EXTRAS: return data_extras(path);
    case PART_CARD: return data_card(path);
    case PART_VERIFY: return data_verify(path);
    case PART_CUPS: return test_play_cups();
    case PART_CLASSES: return test_play_classes();
    case PART_HIDDEN: return test_play_hidden();
    case PART_DRIVE2: return test_play_drive2();
    case PART_CONTROLS: return test_play_controls();
    case PART_MODES: return test_play_modes();
    case PART_MODES2: return test_play_modes2();
    case PART_DRIVE: return test_play_drive();
    default: return data_boot(path);
    }
}

/* child: what it prints goes to nrtest_part_<name>.log, the result to .res */
static int part_main(const char *name)
{
    const char *path = getenv("NR_DISC");
    char file[96], text[80];
    u32 crc;
    int k = 0;
    while (k < PART_COUNT && strcmp(k_part[k].name, name) != 0) k++;
    if (k == PART_COUNT || !path) return 2;
    snprintf(file, sizeof(file), "nrtest_part_%s.log", name);
    if (!freopen(file, "w", stderr)) return 2;
    g_test_threads = k_part[k].threads;
    crc = run_part(k, path);
    snprintf(text, sizeof(text), "%08X %d %d\n", (unsigned)crc, g_pass, g_fail);
    snprintf(file, sizeof(file), "nrtest_part_%s.res", name);
    return nr_write_file(file, text, strlen(text)) && !g_fail ? 0 : 1;
}

/* one part ended: its log and its counts become this program's */
static void part_collect(int k, int code, double seconds, u32 *crc)
{
    char file[96];
    u8 *d = NULL;
    unsigned c = 0;
    int pass = 0, fail = 0;
    long n;
    fprintf(stderr, " %s (%.0f s)\n", k_part[k].name, seconds);
    snprintf(file, sizeof(file), "nrtest_part_%s.log", k_part[k].name);
    n = nr_read_file(file, &d);
    if (n > 0) fwrite(d, 1, (size_t)n, stderr);
    if (n >= 0) free(d);
    remove(file);
    snprintf(file, sizeof(file), "nrtest_part_%s.res", k_part[k].name);
    d = NULL;
    n = nr_read_file(file, &d);
    if (n <= 0 || sscanf((const char *)d, "%X %d %d", &c, &pass, &fail) != 3) {
        fprintf(stderr, "  FAILED: the part ended with code %d and without a result\n", code);
        fail = 1;
    }
    if (n >= 0) free(d);
    remove(file);
    g_pass += pass;
    g_fail += fail;
    *crc = c;
}

static void run_parts(u32 crc[PART_COUNT])
{
    nr_proc *proc[PART_COUNT] = { NULL };
    u64 since[PART_COUNT] = { 0 };
    char exe[1100], err[256];
    int k, code, budget = nr_cpu_count(), used = 0, left = PART_COUNT, next = 0;
    nr_sibling_exe(exe, sizeof(exe), "nrtests");
    fprintf(stderr, "  %d runs of the game on %d processors\n", left, budget);
    while (left) {
        while (next < PART_COUNT && (used == 0 || used + k_part[next].threads <= budget)) {
            const char *argv[4];
            char old[96];
            argv[0] = exe; argv[1] = "--data-part"; argv[2] = k_part[next].name; argv[3] = NULL;
            snprintf(old, sizeof(old), "nrtest_part_%s.res", k_part[next].name);
            remove(old);     /* of a run that was stopped */
            since[next] = nr_time_ns();
            proc[next] = nr_proc_spawn(argv, NULL, NULL, err, sizeof(err));
            if (proc[next]) used += k_part[next].threads;
            else { fprintf(stderr, "  FAILED: %s\n", err); g_fail++; left--; }
            next++;
        }
        nr_sleep_ms(50);
        for (k = 0; k < next; k++) {
            if (!proc[k] || !nr_proc_done(proc[k], &code)) continue;
            nr_proc_free(proc[k]);
            proc[k] = NULL;
            used -= k_part[k].threads;
            left--;
            part_collect(k, code, (double)(nr_time_ns() - since[k]) / 1e9, &crc[k]);
        }
    }
}

static void test_data(bool update_golden)
{
    const char *path = getenv("NR_DISC");
    static const struct { int part; const char *name; } k_golden[] = {
        { PART_BOOT, "boot400" }, { PART_RACE, "race5600" }, { PART_2P_EARLY, "race2p_early5600" }, { PART_2P_LATE, "race2p_late5600" },
        { PART_DRIVE, "drive" }, { PART_MODES, "modes" }, { PART_MODES2, "modes2p" }, { PART_CUPS, "cups" }, { PART_CLASSES, "classes" }, { PART_HIDDEN, "hidden" }, { PART_DRIVE2, "drive2p" }
    };
    const int k_ngolden = (int)(sizeof(k_golden) / sizeof(k_golden[0]));
    u32 crc[PART_COUNT] = { 0 };
    bool changed = false;
    int k;
    fprintf(stderr, "[game data]\n");
    if (!path || !*path) { fprintf(stderr, "  SKIPPED (set NR_DISC to the path of your disc image to run)\n"); g_skip++; return; }
    if (g_serial) for (k = 0; k < PART_COUNT; k++) crc[k] = run_part(k, path);
    else run_parts(crc);
    CHECK_EQ(crc[PART_ENHANCED], crc[PART_RACE]);

    fprintf(stderr, "  CRC:");
    for (k = 0; k < k_ngolden; k++) fprintf(stderr, " %s=%08X", k_golden[k].name, crc[k_golden[k].part]);
    fprintf(stderr, "\n");
    if (update_golden) {
        char txt[640];
        size_t at = 0;
        snprintf(txt, sizeof(txt), "# CRC32 (regression) - SLUS-01068 SHA-1 %s\n# VRAM after so many fields; results, points, progress and records of the races played to the end\n", NR_EXPECTED_EXE_SHA1);
        for (k = 0; k < k_ngolden; k++) { at = strlen(txt); snprintf(txt + at, sizeof(txt) - at, "%s %08X\n", k_golden[k].name, crc[k_golden[k].part]); }
        CHECK(nr_write_file(NR_GOLDEN_FILE, txt, strlen(txt)));
        fprintf(stderr, "  reference values updated in %s\n", NR_GOLDEN_FILE);
        return;
    }
    for (k = 0; k < k_ngolden; k++) {
        char key[40];
        u32 want;
        snprintf(key, sizeof(key), "\n%s ", k_golden[k].name);
        want = golden_get(key);
        if (!want) { fprintf(stderr, "  warning: %s has no %s; run 'nrtests --update-golden'\n", NR_GOLDEN_FILE, k_golden[k].name); g_skip++; continue; }
        CHECK_EQ(crc[k_golden[k].part], want);
        changed |= crc[k_golden[k].part] != want;
    }
    if (changed)
        fprintf(stderr, "  The output changed compared with the reference. If the change is intended and validated,\n"
                        "  update it with: nrtests --update-golden\n");
}

/* engine.cpu_limit, engine.gpu_limit */
static void test_use_limit(void)
{
    static const char *const ini = "nrtest-limit.ini", *const text = "[engine]\ncpu_limit = 50\ngpu_limit = 25\n";
    nr_options o;
    char *argv[4];
    fprintf(stderr, "[use limit]\n");
    CHECK_EQ(nr_use_limit(25), 25);
    CHECK_EQ(nr_use_limit(50), 50);
    CHECK_EQ(nr_use_limit(75), 75);
    CHECK_EQ(nr_use_limit(0), 0);
    CHECK_EQ(nr_use_limit(100), 0);
    CHECK_EQ(nr_use_limit(33), 0);
    CHECK(nr_write_file(ini, text, strlen(text)));
    argv[0] = (char *)"nrtests"; argv[1] = (char *)"--config"; argv[2] = (char *)ini; argv[3] = NULL;
    nr_options_default(&o);
    CHECK_EQ(o.cpu_limit, 0);
    CHECK_EQ(o.gpu_limit, 0);
    CHECK(nr_options_parse(&o, 3, argv));
    CHECK_EQ(o.cpu_limit, 50);
    CHECK_EQ(o.gpu_limit, 25);
    remove(ini);
}

static void test_external_catalog(void)
{
    const char *catalog = "[strings]\nS_BTN_PLAY = Start custom\nS_STATUS_BAD = Unsafe %n\nS_BTN_QUIT = Exit custom\nS_BTN_QUIT = Duplicate\nS_BTN_SAVE = \xC0\xAF\nUNKNOWN = Ignore\n";
    int lang = l10n_find("en-CA");
    CHECK(nr_write_file("nrtest-catalog.ini", catalog, strlen(catalog)));
    CHECK(l10n_load_catalog(lang, "nrtest-catalog.ini"));
    l10n_set(lang);
    CHECK(strcmp(T(S_BTN_PLAY), "Start custom") == 0);
    CHECK(strcmp(T(S_BTN_QUIT), "Exit custom") == 0);
    CHECK(strstr(T(S_STATUS_BAD), "%s") != NULL);
    CHECK(strcmp(T(S_BTN_SAVE), "Save") == 0);
    l10n_set(0);
    remove("nrtest-catalog.ini");
}

/* texts with a place for something else: a file may have written them, so what
 * looks like a format of printf in them or in what is put there means nothing */
static void test_text_fill(void)
{
    static const struct { int id, places; } with[] = {
        { S_STATUS_READY, 1 }, { S_STATUS_BAD, 1 }, { S_STATUS_ENGINE_ERR, 2 }, { S_GPU_DETECTED, 1 }, { S_UP_NO_LIBRARY, 1 }, { S_PRESS_KEY, 1 }, { S_PRESS_BUTTON, 1 }
    };
    char t[1024], cut[12];
    size_t i;
    int l;
    for (l = 0; l < l10n_count(); l++) {
        l10n_set(l);
        for (i = 0; i < sizeof(with) / sizeof(with[0]); i++) {
            const char *a, *b;
            l10n_fill(t, sizeof(t), with[i].id, "<%n%s%d>", "[%x]");
            a = strstr(t, "<%n%s%d>"); b = strstr(t, "[%x]");
            CHECK(a != NULL && (b != NULL) == (with[i].places == 2) && (!b || b > a));
            CHECK_EQ(strlen(t), strlen(T(with[i].id)) - 2 * (size_t)with[i].places + 8 + (with[i].places == 2 ? 4 : 0));
        }
    }
    l10n_set(0);
    l10n_fill(t, sizeof(t), S_STATUS_ENGINE_ERR, "7", NULL);
    CHECK(strcmp(t, "The engine stopped with an error (code 7). Details: ") == 0);
    l10n_fill(cut, sizeof(cut), S_STATUS_READY, "SLUS-01068 and more", NULL);
    CHECK(strcmp(cut, "SLUS-01068 ") == 0);
    l10n_fill(t, sizeof(t), S_LIMIT_75, NULL, NULL);
    CHECK(strcmp(t, T(S_LIMIT_75)) == 0);
}

static void test_gfx_budget(void)
{
    nr_gfx_settings g, tmp;
    const nr_gfx_settings *r;
    const u64 mib = 1024u * 1024u;
    fprintf(stderr, "[gfx budget]\n");
    CHECK_EQ(nr_gfx_memory_scale_limit(0, 3), 16);
    CHECK_EQ(nr_gfx_memory_scale_limit(4096u * mib, 3), 16);
    CHECK_EQ(nr_gfx_memory_scale_limit(512u * mib, 3), 9);
    CHECK_EQ(nr_gfx_memory_scale_limit(64u * mib, 3), 3);
    CHECK_EQ(nr_gfx_memory_scale_limit(1u * mib, 3), 1);
    CHECK_EQ(nr_gfx_render_budget(8192u * mib, 1024u * mib, true), 512u * mib);
    CHECK_EQ(nr_gfx_render_budget(8192u * mib, 0, false), 2048u * mib);
    nr_gfx_defaults(&g);
    g.internal_scale = 8; g.antialias = 16;
    nr_gfx_set_memory_scale_limit(9);
    r = nr_gfx_fit(&g, 16, &tmp);
    CHECK(r == &tmp);
    CHECK_EQ(tmp.internal_scale, 8);
    CHECK_EQ(tmp.antialias, 1);
    nr_gfx_set_memory_scale_limit(4);
    r = nr_gfx_fit(&g, 16, &tmp);
    CHECK_EQ(r->internal_scale, 4);
    CHECK_EQ(r->antialias, 1);
    nr_gfx_set_memory_scale_limit(16);
    g.internal_scale = 2; g.antialias = 4;
    CHECK(nr_gfx_fit(&g, 16, &tmp) == &g);
}

static void test_pgxp(void)
{
    nr_pgxp *c = (nr_pgxp *)calloc(1, sizeof(nr_pgxp));
    nr_pgxp_vtx v[NR_PGXP_CAND], tri[3][NR_PGXP_CAND];
    unsigned n[3], pick[3] = {9, 9, 9}, i;
    float x = 0, y = 0, w = 0;
    fprintf(stderr, "[pgxp]\n");
    CHECK(c != NULL);
    if (!c) return;
    nr_pgxp_store(c, 0x00100020u, 32.25f, 16.5f, 1000.0f);
    CHECK(nr_pgxp_lookup(c, 0x00100020u, &x, &y, &w));
    CHECK(x == 32.25f && y == 16.5f && w == 1000.0f);
    CHECK(!nr_pgxp_lookup(c, 0x00100021u, &x, &y, &w));
    /* the same vertex again: one entry */
    nr_pgxp_store(c, 0x00100020u, 32.3f, 16.4f, 1010.0f);
    CHECK_EQ(nr_pgxp_find(c, 0x00100020u, v), 1);
    /* another vertex on the same pixel: both kept, no single answer */
    nr_pgxp_store(c, 0x00100020u, 32.1f, 16.2f, 3000.0f);
    CHECK_EQ(nr_pgxp_find(c, 0x00100020u, v), 2);
    CHECK(!nr_pgxp_lookup(c, 0x00100020u, &x, &y, &w));
    CHECK_EQ(c->conflicts, 1);
    /* a polygon whose other vertices are near depth 3000 takes the far one */
    for (i = 0; i < 3; i++) n[i] = 1;
    n[0] = nr_pgxp_find(c, 0x00100020u, tri[0]);
    tri[1][0].x = 40; tri[1][0].y = 16; tri[1][0].w = 2990.0f;
    tri[2][0].x = 36; tri[2][0].y = 24; tri[2][0].w = 3020.0f;
    CHECK(nr_pgxp_choose((const nr_pgxp_vtx (*)[NR_PGXP_CAND])tri, n, pick));
    CHECK(tri[0][pick[0]].w == 3000.0f);
    /* a corner the triangle before has already: the two meet there */
    for (i = 0; i < 3; i++) { unsigned k; for (k = 0; k < NR_PGXP_CAND; k++) tri[i][k].old = tri[i][k].shared = 0; }
    n[0] = 2; n[1] = n[2] = 1;
    tri[0][0].w = 1450.0f; tri[0][1].w = 2340.0f; tri[1][0].w = 1740.0f; tri[2][0].w = 1930.0f;
    CHECK(nr_pgxp_choose((const nr_pgxp_vtx (*)[NR_PGXP_CAND])tri, n, pick) && pick[0] == 0);
    tri[0][1].shared = 1;
    CHECK(nr_pgxp_choose((const nr_pgxp_vtx (*)[NR_PGXP_CAND])tri, n, pick) && pick[0] == 1);
    /* a wall of the frame before and the smoke of the next: no mixture */
    tri[0][0].w = 1820.0f; tri[0][0].old = 0; tri[0][1].w = 1000.0f; tri[0][1].old = 1; tri[0][1].shared = 0;
    tri[1][0].w = 1090.0f; tri[1][0].old = 1; tri[2][0].w = 1110.0f; tri[2][0].old = 1;
    CHECK(nr_pgxp_choose((const nr_pgxp_vtx (*)[NR_PGXP_CAND])tri, n, pick) && pick[0] == 1);
    /* many vertices: each keeps its own entry */
    for (i = 0; i < 20000; i++) nr_pgxp_store(c, i * 7919u + 1u, (float)i, 0.0f, 100.0f);
    for (i = 0; i < 20000; i++) if (nr_pgxp_find(c, i * 7919u + 1u, v) != 1 || v[0].x != (float)i) break;
    CHECK_EQ(i, 20000);
    CHECK_EQ(c->dropped, 0);
    /* entries live for NR_PGXP_MAX_AGE display flips */
    nr_pgxp_tick(c);
    nr_pgxp_store(c, 0x00100020u, 32.0f, 16.0f, 500.0f);
    CHECK(nr_pgxp_lookup(c, 0x00100020u, &x, &y, &w));
    CHECK(w == 500.0f);
    for (i = 0; i < NR_PGXP_MAX_AGE; i++) nr_pgxp_tick(c);
    CHECK(nr_pgxp_lookup(c, 0x00100020u, &x, &y, &w));
    nr_pgxp_tick(c);
    CHECK(!nr_pgxp_lookup(c, 0x00100020u, &x, &y, &w));
    CHECK(c->expired >= 1);
    free(c);
}

/* Vertices the CPU derives: found by value, so numbers and 2D corners that
 * happen to look like a projected vertex must not become vertices. */
static void test_pgxp_cpu(void)
{
    psx *p = new_machine();
    nr_pgxp *c = (nr_pgxp *)calloc(1, sizeof(nr_pgxp));
    nr_pgxp_vtx v[NR_PGXP_CAND];
    const u32 a = 0x80010000u, b = 0x80010100u;
    u32 i;
    fprintf(stderr, "[pgxp cpu]\n");
    CHECK(c != NULL);
    if (!c) { psx_destroy(p); return; }
    p->gte.pgxp = c;
    p->cpu.r[4] = a; p->cpu.r[5] = b;
    /* a corner 8 pixels to the right of a projected point: LW, ADDIU, SW */
    nr_pgxp_store(c, 0x00500064u, 100.25f, 80.5f, 700.0f);
    psx_ram_w32(p, a, 0x00500064u);
    pgxp_cpu(p, 0x8C820000u); p->cpu.r[2] = 0x00500064u;                  /* lw    v0, 0(a0) */
    pgxp_cpu(p, 0x24420008u); p->cpu.r[2] += 8;                           /* addiu v0, v0, 8 */
    pgxp_cpu(p, 0xACA20000u);                                             /* sw    v0, 0(a1) */
    CHECK_EQ(nr_pgxp_find(c, 0x0050006Cu, v), 1);
    CHECK(v[0].x == 108.25f && v[0].y == 80.5f && v[0].w == 700.0f);
    /* the same in halves: LH, SH; the other half an exact integer */
    pgxp_cpu(p, 0x84830000u); p->cpu.r[3] = 0x64;                         /* lh    v1, 0(a0) */
    pgxp_cpu(p, 0xA4A30004u);                                             /* sh    v1, 4(a1) */
    p->cpu.r[6] = 30; pgxp_cpu(p, 0xA4A60006u);                           /* sh    a2, 6(a1) */
    CHECK_EQ(nr_pgxp_find(c, 0x001E0064u, v), 1);
    CHECK(v[0].x == 100.25f && v[0].y == 30.0f && v[0].w == 700.0f);
    /* two plain integers written to the same word later are no vertex: they
     * took the depth left there (a 2D picture bent in the cup selection) */
    p->cpu.r[6] = 160; pgxp_cpu(p, 0xA4A60004u);
    p->cpu.r[6] = 96; pgxp_cpu(p, 0xA4A60006u);
    CHECK_EQ(nr_pgxp_find(c, 0x006000A0u, v), 0);
    /* a half left alone long ago (a word of the stack): the next pair does not
     * get out of step with it */
    p->cpu.r[6] = 77; pgxp_cpu(p, 0xA4A6000Au);                           /* sh    a2, 10(a1) */
    for (i = 0; i < NR_PGXP_PAIR + 1u; i++) pgxp_cpu(p, 0xA4A60010u + 4u * i);
    pgxp_cpu(p, 0x84830000u); p->cpu.r[3] = 0x64;                         /* lh    v1, 0(a0) */
    pgxp_cpu(p, 0xA4A30008u);                                             /* sh    v1, 8(a1) */
    p->cpu.r[6] = 31; pgxp_cpu(p, 0xA4A6000Au);
    CHECK_EQ(nr_pgxp_find(c, 0x004D0064u, v), 0);
    CHECK_EQ(nr_pgxp_find(c, 0x001F0064u, v), 1);
    /* the middle of a puff on the pixel of a wall, and its size on the pixel
     * of something else: the corner has the distance of the puff */
    nr_pgxp_store(c, 0x00140014u, 20.5f, 20.5f, 9000.0f);
    nr_pgxp_store(c, 0x00460082u, 130.2f, 70.3f, 5000.0f);
    for (i = 0; i < NR_PGXP_LAST; i++) nr_pgxp_store(c, 0x00200100u + i, 256.0f + (float)i, 32.0f, 100.0f);
    nr_pgxp_store(c, 0x00460082u, 130.4f, 70.1f, 800.0f);
    psx_ram_w32(p, a, 0x00460082u); psx_ram_w32(p, a + 4, 0x00140014u);
    pgxp_cpu(p, 0x84830000u); p->cpu.r[3] = 130;                          /* lh    v1, 0(a0) */
    pgxp_cpu(p, 0x84820004u); p->cpu.r[2] = 20;                           /* lh    v0, 4(a0) */
    pgxp_cpu(p, 0x00623823u); p->cpu.r[7] = 110;                          /* subu  a3, v1, v0 */
    pgxp_cpu(p, 0xA4A70004u);                                             /* sh    a3, 4(a1) */
    pgxp_cpu(p, 0x84830002u); p->cpu.r[3] = 70;
    pgxp_cpu(p, 0x84820006u); p->cpu.r[2] = 20;
    pgxp_cpu(p, 0x00623821u); p->cpu.r[7] = 90;                           /* addu  a3, v1, v0 */
    pgxp_cpu(p, 0xA4A70006u);
    CHECK_EQ(nr_pgxp_find(c, 0x005A006Eu, v), 1);
    CHECK(v[0].w == 800.0f && v[0].x > 110.3f && v[0].x < 110.5f && v[0].y > 90.0f && v[0].y < 90.2f);
    /* a loop counter that starts at a word equal to a vertex on (0,0) */
    nr_pgxp_store(c, 0u, 0.0f, 0.0f, 1568.0f);
    nr_pgxp_store(c, 5u, 5.25f, 0.5f, 1568.0f);
    for (i = 0; i < 2; i++) {
        psx_ram_w32(p, a, i * 5u);
        pgxp_cpu(p, 0x8C820000u); p->cpu.r[2] = i * 5u;
        pgxp_cpu(p, 0x24420001u); p->cpu.r[2]++;                          /* addiu v0, v0, 1 */
        pgxp_cpu(p, 0xAC820000u);                                         /* sw    v0, 0(a0) */
        CHECK_EQ(nr_pgxp_find(c, i * 5u + 1u, v), 0);
    }
    /* copied every frame, a vertex still ages like the projected one */
    psx_ram_w32(p, a, 0x00500064u);
    for (i = 0; i < NR_PGXP_MAX_AGE + 3u; i++) {
        pgxp_cpu(p, 0x8C820000u); p->cpu.r[2] = 0x00500064u;
        pgxp_cpu(p, 0x24420000u);                                         /* addiu v0, v0, 0 */
        pgxp_cpu(p, 0xACA20000u);
        CHECK_EQ(nr_pgxp_find(c, 0x00500064u, v) > 0, i <= NR_PGXP_MAX_AGE);
        nr_pgxp_tick(c);
    }
    p->gte.pgxp = NULL;
    free(c);
    psx_destroy(p);
}

/* One frame through the recorder: a rectangle placed at a projected position
 * among the 3D is a billboard (keeps its place, narrowed around its centre);
 * 2D drawn after the 3D is the HUD (narrowed around the screen centre) and
 * keeps the game's integer positions even where vertices matched projected
 * ones by chance; a frame of 2D only is shown at 4:3. */
static void pgxp_frame_tri(psx *p, nr_pgxp *c, u32 x, u32 y, bool projected)
{
    u32 v[3], k;
    v[0] = (y << 16) | x; v[1] = (y << 16) | (x + 10u); v[2] = ((y + 10u) << 16) | x;
    gpu_write_gp0(p, 0x200000FFu);
    for (k = 0; k < 3; k++) {
        if (projected) nr_pgxp_store(c, v[k], (float)(v[k] & 0xFFFFu) + 0.25f, (float)(v[k] >> 16) + 0.25f, 500.0f);
        gpu_write_gp0(p, v[k]);
    }
}

static void test_pgxp_frame(void)
{
    psx *p = new_machine();
    nr_pgxp *c = (nr_pgxp *)calloc(1, sizeof(nr_pgxp));
    nr_rlist *l = nr_rlist_new();
    u32 i, sprite = 0, hud = 0, n3d = 0;
    fprintf(stderr, "[pgxp frame]\n");
    CHECK(c != NULL && l != NULL);
    if (!c || !l) { free(c); nr_rlist_free(l); psx_destroy(p); return; }
    c->render = c->widescreen = true;
    p->gte.pgxp = c; p->gpu.pgxp = c; p->gpu.rec = l;
    gpu_write_gp0(p, 0xE3000000u);                      /* draw area 0,0 - 319,239 */
    gpu_write_gp0(p, 0xE4000000u | (239u << 10) | 319u);
    gpu_write_gp0(p, 0xE5000000u);
    for (i = 0; i < 20; i++) {
        pgxp_frame_tri(p, c, 100u + i, 100u, true);
        if (i == 9) {                                   /* a 16x16 billboard at (60,50) */
            nr_pgxp_store(c, (50u << 16) | 60u, 60.0f, 50.0f, 400.0f);
            gpu_write_gp0(p, 0x600000FFu); gpu_write_gp0(p, (50u << 16) | 60u); gpu_write_gp0(p, (16u << 16) | 16u);
        }
    }
    /* the HUD: two of its vertices fall on projected pixels by chance */
    nr_pgxp_store(c, (20u << 16) | 10u, 10.5f, 20.5f, 300.0f);
    nr_pgxp_store(c, (20u << 16) | 20u, 20.5f, 20.5f, 300.0f);
    pgxp_frame_tri(p, c, 10u, 20u, false);
    gpu_record_display(p);
    CHECK(!l->display.pillarbox);
    for (i = 0; i < l->n; i++) {
        const nr_rcmd *r = &l->cmd[i];
        if (r->type != R_TRI) continue;
        if (r->flags & RF_SPRITE) {
            float lo = r->v[0].fx < r->v[1].fx ? r->v[0].fx : r->v[1].fx;
            lo = r->v[2].fx < lo ? r->v[2].fx : lo;
            CHECK(r->flags & RF_PROJECTED);
            CHECK(lo == 62.0f);                         /* 68 - 8 * 3/4 */
            sprite++;
        } else if (r->v[0].y == 20) {
            CHECK(!(r->flags & RF_PROJECTED));
            CHECK(r->v[0].fx == 47.5f && r->v[0].fy == 20.0f); /* 160 + (10 - 160) * 3/4 */
            hud++;
        } else {
            CHECK((r->flags & RF_PROJECTED_ALL) && r->v[0].fx == (float)r->v[0].x + 0.25f);
            n3d++;
        }
    }
    CHECK_EQ(sprite, 2);
    CHECK_EQ(hud, 1);
    CHECK_EQ(n3d, 20);
    CHECK(c->overlay >= 1);
    /* a panel over the 3D in a vblank of its own (the race results): two
     * overlapping 240x144 rectangles count 90 % of the screen but cover
     * 45 %; the vblank keeps the 3D and the panel is narrowed like the HUD
     * (before 2026-12-22 it switched to 4:3 every other vblank) */
    nr_rlist_clear(l);
    for (i = 0; i < 2; i++) { gpu_write_gp0(p, 0x600000FFu); gpu_write_gp0(p, (40u << 16) | 40u); gpu_write_gp0(p, (144u << 16) | 240u); }
    gpu_record_display(p);
    CHECK(!l->display.pillarbox);
    CHECK(l->n >= 2 && l->cmd[0].type == R_TRI && l->cmd[0].v[0].fx == 70.0f);   /* 160 + (40 - 160) * 3/4 */
    /* the rear-view mirror, 112 pixels wide in the middle: its area gets as
     * narrow as the shapes in it, 84 pixels, and so does its frame (before
     * 2027-01-02 the picture stood out at both sides of it). An area as wide as
     * the screen stays (two players), and so does one without 3D */
    for (i = 0; i < 3; i++) {
        const u32 x1 = i == 1 ? 0u : 104u, x2 = i == 1 ? 319u : 215u;
        u32 k, in = 0;
        nr_rlist_clear(l);
        for (k = 0; k < 20; k++) pgxp_frame_tri(p, c, 20u + k, 200u, true);
        gpu_write_gp0(p, 0xE3000000u | (10u << 10) | x1);
        gpu_write_gp0(p, 0xE4000000u | (51u << 10) | x2);
        for (k = 0; k < 20; k++) pgxp_frame_tri(p, c, 110u + k, i == 2 ? 34u : 20u, i != 2);
        gpu_write_gp0(p, 0x40000000u); gpu_write_gp0(p, (10u << 16) | 104u); gpu_write_gp0(p, (51u << 16) | 104u);        /* the left side of the frame */
        gpu_write_gp0(p, 0xE3000000u);
        gpu_write_gp0(p, 0xE4000000u | (239u << 10) | 319u);
        gpu_record_display(p);
        CHECK(!l->display.pillarbox);
        for (k = 0; k < l->n; k++) {
            const nr_rcmd *r = &l->cmd[k];
            if (r->type != R_TRI && r->type != R_LINE) continue;
            if (r->clip_y1 == 0) { CHECK(r->clip_x1 == 0 && r->clip_x2 == 319); continue; }
            CHECK(r->clip_x1 == (i == 0 ? 118 : (int)x1) && r->clip_x2 == (i == 0 ? 201 : (int)x2));
            if (r->type == R_LINE) CHECK(r->v[0].fx == 118.0f);
            in++;
        }
        CHECK(in == 21);
    }
    /* the next frame is a full-screen picture: shown at 4:3 */
    nr_rlist_clear(l);
    gpu_write_gp0(p, 0x600000FFu); gpu_write_gp0(p, 0); gpu_write_gp0(p, (240u << 16) | 320u);
    gpu_record_display(p);
    CHECK(l->display.pillarbox);
    /* a menu with a model in it (the car and track selection): the opaque
     * picture around it keeps 4:3, also with two of its corners on projected
     * pixels, and nothing is narrowed (before 2026-12-28 the picture was
     * narrowed piece by piece and that triangle was not: the logo jumped) */
    {
        static const int step[] = { 0, 1, 0, 1, 1, 0 };                 /* 1: a vblank with the model alone */
        const u32 corner[4] = { 0u, 320u, 240u << 16, (240u << 16) | 320u };
        unsigned s, k;
        for (s = 0; s < sizeof(step) / sizeof(step[0]); s++) {
            nr_rlist_clear(l);
            if (!step[s]) {
                nr_pgxp_store(c, corner[1], 320.0f, 0.0f, 1568.0f);
                nr_pgxp_store(c, corner[2], 0.0f, 240.0f, 1568.0f);
                gpu_write_gp0(p, 0x280000FFu);
                for (k = 0; k < 4; k++) gpu_write_gp0(p, corner[k]);
            }
            for (i = 0; i < 20; i++) pgxp_frame_tri(p, c, 100u + i, 100u, true);
            gpu_record_display(p);
            CHECK(l->display.pillarbox);
            if (!step[s]) CHECK(l->cmd[0].type == R_TRI && l->cmd[0].v[1].fx == 320.0f && l->cmd[1].v[0].fx == 320.0f);
        }
        /* a fade over the 3D is not such a picture: the race is 16:9 from the
         * third vblank on */
        for (s = 0; s < 4; s++) {
            nr_rlist_clear(l);
            for (i = 0; i < 20; i++) pgxp_frame_tri(p, c, 100u + i, 100u, true);
            gpu_write_gp0(p, 0x62000000u); gpu_write_gp0(p, 0); gpu_write_gp0(p, (240u << 16) | 320u);
            gpu_record_display(p);
            CHECK_EQ(l->display.pillarbox, s < 2);
        }
    }
    p->gte.pgxp = NULL; p->gpu.pgxp = NULL; p->gpu.rec = NULL;
    nr_rlist_free(l);
    free(c);
    psx_destroy(p);
}

/* Widescreen: the camera view observer widens only the horizontal view
 * test, and only while the GTE narrows the projection. */
static void test_widescreen_view(void)
{
    const u32 view = 0x800AFA30u;
    u8 s[2];
    u16 m;
    unsigned i;
    psx *p;
    fprintf(stderr, "[widescreen view]\n");
    /* 2^s0 + 2^s1 = 9 (focal length 180): the largest value <= 9 * 3/4 is 6 */
    s[0] = 3; s[1] = 0; m = 12;
    CHECK(nr_widescreen_lens(s, &m, 3, 4));
    CHECK_EQ(s[0], 2); CHECK_EQ(s[1], 1); CHECK_EQ(m, 10);
    s[0] = 2; s[1] = 1; m = 10;                 /* 6 -> 4 = 2 + 2 */
    CHECK(nr_widescreen_lens(s, &m, 3, 4));
    CHECK_EQ(s[0], 1); CHECK_EQ(s[1], 1); CHECK_EQ(m, 9);
    s[0] = 3; s[1] = 2; m = 14;                 /* 12 -> 9 = 8 + 1, margin rounded up */
    CHECK(nr_widescreen_lens(s, &m, 3, 4));
    CHECK_EQ(s[0], 3); CHECK_EQ(s[1], 0); CHECK_EQ(m, 13);
    s[0] = 0; s[1] = 0; m = 8;                  /* 2 cannot be made smaller */
    CHECK(!nr_widescreen_lens(s, &m, 3, 4));
    CHECK_EQ(s[0], 0); CHECK_EQ(m, 8);
    s[0] = 3; s[1] = 0; m = 12;
    CHECK(!nr_widescreen_lens(s, &m, 1, 1));
    CHECK(!nr_widescreen_lens(s, &m, 0, 1));
    s[0] = 16;
    CHECK(!nr_widescreen_lens(s, &m, 3, 4));

    /* another executable: no observer */
    p = new_machine();
    if (!p) { CHECK(p != NULL); return; }
    nr_widescreen_register(p);
    CHECK_EQ(p->novr, 0);
    nr_widescreen_register_unchecked(p);
    nr_widescreen_register_unchecked(p);
    CHECK_EQ(p->novr, 1);
    psx_ram_w8(p, view, 3); psx_ram_w8(p, view + 1, 0); psx_ram_w8(p, view + 2, 3); psx_ram_w8(p, view + 3, 2);
    psx_ram_w16(p, view + 12, 12); psx_ram_w16(p, view + 14, 14);
    p->cpu.cop0[C0_SR] = 0x40000000u;
    for (i = 0; i < 2; i++) {
        p->gte.ws_num = i ? 3 : 0;
        p->gte.ws_den = i ? 4 : 1;
        p->cpu.r[16] = view;
        cpu_set_pc(p, 0x80016B54u);
        cpu_run(p, p->cycles + 1);
        CHECK_EQ(psx_ram_r32(p, view), i ? 0x02030102u : 0x02030003u);
        CHECK_EQ(psx_ram_r16(p, view + 12), i ? 10 : 12);
        CHECK_EQ(psx_ram_r16(p, view + 14), 14);
    }
    psx_destroy(p);
}

static float color_hue_ratio(const float c[3]) { float r = nr_gfx_srgb_to_linear(c[0]); return r > 0.0f ? nr_gfx_srgb_to_linear(c[1]) / r : 0.0f; }

static void test_color(void)
{
    nr_gfx_tonemap t;
    float c[3];
    int i;
    fprintf(stderr, "[color]\n");
    for (i = 0; i <= 255; i++) {
        float v = (float)i / 255.0f;
        CHECK(fabsf(nr_gfx_linear_to_srgb(nr_gfx_srgb_to_linear(v)) - v) < 0.0005f);
    }
    for (t = GFX_TM_REINHARD; t < GFX_TM_COUNT; t = (nr_gfx_tonemap)(t + 1)) {
        float prev = -1.0f, y0, y1;
        c[0] = c[1] = c[2] = 1.0f; nr_gfx_tonemap_pixel(t, c);
        CHECK(c[0] > 0.999f && c[1] > 0.999f && c[2] > 0.999f);
        c[0] = c[1] = c[2] = 0.0f; nr_gfx_tonemap_pixel(t, c);
        CHECK(c[0] == 0.0f && c[1] == 0.0f && c[2] == 0.0f);
        for (i = 0; i <= 64; i++) {
            c[0] = c[1] = c[2] = (float)i / 64.0f;
            nr_gfx_tonemap_pixel(t, c);
            CHECK(c[0] >= prev - 0.00001f);
            CHECK(fabsf(c[0] - c[1]) < 0.0001f && fabsf(c[1] - c[2]) < 0.0001f);
            prev = c[0];
        }
        c[0] = 1.0f; c[1] = 0.8f; c[2] = 0.0f;
        y0 = color_hue_ratio(c);
        nr_gfx_tonemap_pixel(t, c);
        y1 = color_hue_ratio(c);
        CHECK(c[0] <= 1.0f && c[1] <= 1.0f && c[2] >= 0.0f);
        CHECK(fabsf(y1 - y0) < 0.08f);
        c[0] = 0.08f; c[1] = 0.06f; c[2] = 0.10f;
        nr_gfx_tonemap_pixel(t, c);
        CHECK(c[0] > 0.02f && c[2] > 0.03f);
    }
    c[0] = c[1] = c[2] = 0.5f;
    nr_gfx_color_grade(c, 1.0f);
    CHECK(fabsf((0.2126f * nr_gfx_srgb_to_linear(c[0]) + 0.7152f * nr_gfx_srgb_to_linear(c[1]) + 0.0722f * nr_gfx_srgb_to_linear(c[2])) - nr_gfx_srgb_to_linear(0.5f)) < 0.002f);
    c[0] = 1.0f; c[1] = 0.85f; c[2] = 0.0f;
    nr_gfx_color_grade(c, 1.0f);
    CHECK(c[0] <= 1.0f && c[1] <= 1.0f && c[1] > 0.75f);
    c[0] = 0.0f; c[1] = 0.9f; c[2] = 0.9f;
    nr_gfx_color_grade(c, 1.0f);
    CHECK(c[1] <= 1.0f && c[2] <= 1.0f && fabsf(c[1] - c[2]) < 0.15f);
    c[0] = c[1] = c[2] = 0.3f;
    nr_gfx_color_grade(c, 0.0f);
    CHECK(fabsf(c[0] - 0.3f) < 0.001f && fabsf(c[1] - 0.3f) < 0.001f && fabsf(c[2] - 0.3f) < 0.001f);
}

int main(int argc, char **argv)
{
    bool update = false;
    int i;
    nr_log_set_level(NR_LOG_ERROR);
    /* a quarter of the computer, unless the computer is there for the tests */
    if (!getenv("CI") && !getenv("NR_NO_LIMIT")) nr_cpu_limit(25);
    if (argc == 3 && strcmp(argv[1], "--data-part") == 0) return part_main(argv[2]);
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--update-golden") == 0) update = true;
        else if (strcmp(argv[i], "--serial") == 0) g_serial = true;
    }
    test_cpu();
    test_native_geometry();
    test_native_lighting();
    test_geometry_transfers();
    test_gte();
    test_gpu();
    test_dma();
    test_timers();
    test_pads();
    test_filters();
    test_bs();
    test_adpcm();
    test_disc();
    test_track_of_race();
    test_external_catalog();
    test_text_fill();
    test_misc();
    test_parts();
    test_extras();
    test_launcher_font();
    test_hle();
    test_audio_sync();
    test_swr();
    test_color();
    test_pgxp();
    test_pgxp_cpu();
    test_pgxp_frame();
    test_widescreen_view();
    test_gfx_budget();
    test_use_limit();
    test_discsel();
    test_hid();
    test_session();
    test_data(update);
    fprintf(stderr, "\nResult: %d ok, %d failures, %d group(s) skipped\n", g_pass, g_fail, g_skip);
    return g_fail ? 1 : 0;
}
