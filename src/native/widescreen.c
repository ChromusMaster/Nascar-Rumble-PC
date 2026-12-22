/* Widescreen field of view ("video.widescreen").
 *
 * The widescreen enhancement narrows the projected X around the screen
 * centre in the GTE (src/psx/gte.c), so the 320-pixel picture covers a view
 * 4/3 wider and the frontend shows it at 16:9. The game does not decide
 * what to draw from the screen position alone, though: it also tests points
 * in camera space against its own 4:3 view, so terrain and objects that are
 * only inside the wider view were dropped and left holes at the left and
 * right edges.
 *
 * Every horizontal view test of the game reads two values that the camera
 * setup routine (80016A50) copies from the active lens (one of ten zoom
 * levels in the executable's data) into the view parameters at 800AFA30:
 *
 *   +0, +1  shifts s0, s1: a camera-space point is outside when
 *           |x| * 16 * A exceeds z * 128, where A = 2^s0 + 2^s1 (the
 *           lens table holds A = focal length / 20, so 8 / A is the
 *           tangent of the half view angle: 160 pixels at 4:3);
 *   +12     the sphere margin: |(A, 8)|, the length of the side plane's
 *           normal, rounded (lens table: 10, 12, 14, 20, 25, ...).
 *
 * Readers: the sphere tests at 8001607C, 8001931C, 800193E0 (used by the
 * object visibility list) and 80063A34 (terrain sectors) read 800AFA30; the
 * vertex outcodes of the terrain projections at 800626B8 and 80063470 read
 * the copy that the same routine writes to the scratchpad (1F800000) just
 * after the observation point below. The vertical shifts (+2, +3), the
 * vertical margin (+14) and every screen-space test are not changed: the
 * screen-space tests already see the narrowed X.
 *
 * When widescreen is on, one observation hook replaces s0, s1 and the
 * margin with those of a view at least 4/3 wider: the largest 2^a + 2^b
 * that is not above A * 3/4 (the test can only add two powers of two), and
 * the margin of the new plane rounded up. For the race camera (A = 9) this
 * gives A = 6: the game now keeps everything up to 20 pixels past the
 * widened screen edges, where the GPU's drawing area clips it.
 *
 *   80016B54  lbu a0,4(s0)   s0 = 800AFA30; the lens values are final and
 *                            are about to be copied to the scratchpad
 *
 * No game code or lens data is modified: the camera setup rewrites the
 * values from the lens for every view, so turning widescreen off restores
 * the original test at the next camera setup. The native routines read the
 * same RAM and scratchpad values, so they follow the same decision. */
#include "../app/app.h"

#define WS_VIEW 0x800AFA30u
#define WS_HOOK 0x80016B54u

/* Smallest integer not below the square root of v. */
static u32 ceil_sqrt(u32 v)
{
    u32 r = 0, bit = 1u << 30;
    while (bit > v) bit >>= 2;
    while (bit) {
        if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; }
        else r >>= 1;
        bit >>= 2;
    }
    return v ? r + 1 : r;
}

bool nr_widescreen_lens(u8 shift[2], u16 *margin, s32 num, s32 den)
{
    u32 width, best = 0, a, b, best_a = 0, best_b = 0;
    if (shift[0] > 15 || shift[1] > 15 || num <= 0 || den <= 0 || num >= den) return false;
    width = (1u << shift[0]) + (1u << shift[1]);
    for (a = 0; a < 16; ++a)
        for (b = 0; b <= a; ++b) {
            u32 v = (1u << a) + (1u << b);
            if ((u64)v * (u64)den <= (u64)width * (u64)num && v > best) {
                best = v;
                best_a = a;
                best_b = b;
            }
        }
    if (!best) return false;
    shift[0] = (u8)best_a;
    shift[1] = (u8)best_b;
    *margin = (u16)ceil_sqrt(best * best + 64u);
    return true;
}

static bool hook_view(psx *p, u64 *cycles)
{
    u8 shift[2];
    u16 margin;
    (void)cycles;
    if (!p->gte.ws_num) return false;
    shift[0] = psx_ram_r8(p, WS_VIEW);
    shift[1] = psx_ram_r8(p, WS_VIEW + 1);
    margin = psx_ram_r16(p, WS_VIEW + 12);
    if (!nr_widescreen_lens(shift, &margin, p->gte.ws_num, p->gte.ws_den)) return false;
    psx_ram_w8(p, WS_VIEW, shift[0]);
    psx_ram_w8(p, WS_VIEW + 1, shift[1]);
    psx_ram_w16(p, WS_VIEW + 12, margin);
    return false;
}

void nr_widescreen_register(psx *p)
{
    int i;
    for (i = 0; i < p->novr; ++i)
        if (p->ovr[i].fn == hook_view) return;
    /* addiu s0,v1,-1488; sh a0,-1488(v1); sh v0,12(s0); lbu a0,4(s0);
     * lw v1,0(s0); sw v1,0(v0) */
    if (psx_ram_r32(p, 0x80016A88u) != 0x2470FA30u || psx_ram_r32(p, 0x80016A94u) != 0xA464FA30u ||
        psx_ram_r32(p, 0x80016A98u) != 0xA602000Cu || psx_ram_r32(p, WS_HOOK) != 0x92040004u ||
        psx_ram_r32(p, 0x80016B6Cu) != 0x8E030000u || psx_ram_r32(p, 0x80016B7Cu) != 0xAC430000u) {
        NR_WARN("render", "original code does not match the reference executable; widescreen keeps the 4:3 view tests");
        return;
    }
    psx_override_add(p, WS_HOOK, hook_view, "Camera view (widescreen field of view)", true);
}
