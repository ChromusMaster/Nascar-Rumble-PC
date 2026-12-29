/* Shorter parts of the cars' step ("engine.physics_parts").
 *
 * Once per game frame the routine at 80056C6C moves every racing car by the
 * step of that frame. It already knows how to do it in parts: a step of 16
 * ticks (1/300 s each) or more is cut into two halves. In each part it works
 * out speed, rotation, ground and springs; whether the body touches a wall,
 * the ground or another car is only looked at in the last one, for the
 * place where the car ends up.
 *
 * So at 30 frames per second (10 ticks) a car at 100 mph moves 1.5 m between
 * two looks, and a spring gets one correction where it could get two. This
 * optional enhancement cuts the step into parts of at most N ticks and has
 * the bodies tested in every one of them, with the length of that part. The
 * game's own code does all the work; as in pace.c, observers change registers
 * and the routine's own variables on the stack at run time, after checking
 * the CRC32 of the original code:
 *
 *   sp+128  ticks of this part
 *   sp+132  ticks left after it
 *   sp+136  ticks of the whole step
 *
 * It costs emulated processor time, so a busy scene can fall below the pace
 * (engine.cpu_overclock gives it back). */
#include "../app/app.h"

#define CARS_STEP 0x80056C6Cu
#define CARS_SIZE 10768u
#define CARS_CRC 0x3E51E4DEu

enum { R_A2 = 6, R_T5 = 13, R_S2 = 18, R_SP = 29 };
enum { PART = 128, LEFT = 132 };

static u32 g_longest;   /* ticks */

static u32 local(psx *p, u32 at) { return psx_ram_r32(p, p->cpu.r[R_SP] + at); }

/* the head of the loop over the parts */
static bool hook_part(psx *p, u64 *cycles)
{
    u32 ticks = local(p, PART) + local(p, LEFT), part = ticks < g_longest ? ticks : g_longest;
    (void)cycles;
    /* no part of a tick or two at the end: it would be mostly rounding */
    if (ticks > part && ticks - part < g_longest) part = (ticks + 1) / 2;
    psx_ram_w32(p, p->cpu.r[R_SP] + PART, part);
    psx_ram_w32(p, p->cpu.r[R_SP] + LEFT, ticks - part);
    return false;
}

/* "is this the last part?", asked before the bodies are tested and before
 * they are pushed apart: yes */
static bool hook_last(psx *p, u64 *cycles)
{
    (void)cycles;
    p->cpu.r[R_T5] = 0;
    return false;
}

/* the ticks handed to those two: the part's, not the step's */
static bool hook_test_ticks(psx *p, u64 *cycles)
{
    (void)cycles;
    p->cpu.r[R_S2] = local(p, PART);
    return false;
}

static bool hook_push_ticks(psx *p, u64 *cycles)
{
    (void)cycles;
    p->cpu.r[R_A2] = local(p, PART);
    return false;
}

void nr_parts_register_unchecked(psx *p, int longest)
{
    g_longest = (u32)longest;
    psx_override_add(p, 0x80057614u, hook_part, "Cars: next part", true);
    psx_override_add(p, 0x80057CA0u, hook_last, "Cars: test the bodies", true);
    psx_override_add(p, 0x80057CBCu, hook_test_ticks, "Cars: ticks of the test", true);
    psx_override_add(p, 0x80058DC0u, hook_last, "Cars: push the bodies", true);
    psx_override_add(p, 0x80058E4Cu, hook_push_ticks, "Cars: ticks of the push", true);
}

void nr_parts_register(psx *p, int longest)
{
    if (longest <= 0) return;
    if (!psx_code_matches(p, CARS_STEP, CARS_SIZE, CARS_CRC)) {
        NR_WARN("parts", "original code does not match the reference executable; the cars' step stays in one piece");
        return;
    }
    nr_parts_register_unchecked(p, longest);
    NR_INFO("parts", "the cars move in parts of at most %d ticks (1/%d s)", longest, 300 / longest);
}
