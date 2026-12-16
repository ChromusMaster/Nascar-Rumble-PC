/* Native control paths for geometry callers. The original addresses identify
 * call boundaries and cache spans; no instruction stream is decoded here.
 * A path yields at a call, loop back edge or existing native geometry kernel.
 * Writes are journaled so an event, invalid pointer or arithmetic trap can
 * return control at the original entry without visible partial results. */
#include "../app/app.h"

typedef struct {
    psx *p;
    u64 elapsed;
    unsigned count;
    bool invalid;
    struct { u32 address, value; } saved[96];
} geometry_path;

static bool path_access(geometry_path *s, u32 a, unsigned size)
{
    if ((a & (size - 1)) || !psx_ram_ptr(s->p, a)) {
        s->invalid = true;
        return false;
    }
    return true;
}

static u32 read_data(geometry_path *s, u32 a, unsigned size)
{
    if (!path_access(s, a, size)) return 0;
    s->elapsed += (a & 0x1fffffffu) < 0x800000u ? 5 : 1;
    if (size == 4) return psx_ram_r32(s->p, a);
    if (size == 2) return psx_ram_r16(s->p, a);
    return psx_ram_r8(s->p, a);
}

static void write_data(geometry_path *s, u32 a, u32 value, unsigned size)
{
    if (!path_access(s, a, size) || s->count >= NR_ARRAY_COUNT(s->saved)) {
        s->invalid = true;
        return;
    }
    s->saved[s->count].address = a & ~3u;
    s->saved[s->count++].value = psx_ram_r32(s->p, a & ~3u);
    if (size == 4) psx_ram_w32(s->p, a, value);
    else if (size == 2) psx_ram_w16(s->p, a, (u16)value);
    else psx_ram_w8(s->p, a, (u8)value);
}

static u32 checked_sum(geometry_path *s, u32 a, u32 b)
{
    s64 v = (s64)(s32)a + (s32)b;
    if (v < INT32_MIN || v > INT32_MAX) s->invalid = true;
    return (u32)v;
}

static void product(geometry_path *s, u32 x, u32 y)
{
    psx *p = s->p;
    u64 v = (u64)((s64)(s32)x * (s32)y);
    p->cpu.lo = (u32)v;
    p->cpu.hi = (u32)(v >> 32);
    p->cpu.muldiv_ready = p->cycles + s->elapsed + cpu_native_mult_cost(x);
}

static void quotient(geometry_path *s, u32 x, u32 y)
{
    psx *p = s->p;
    if (!y) { s->invalid = true; return; }
    p->cpu.lo = x / y;
    p->cpu.hi = x % y;
    p->cpu.muldiv_ready = p->cycles + s->elapsed + 36;
}

static void wait_product(geometry_path *s)
{
    psx *p = s->p;
    if (p->cpu.muldiv_ready > p->cycles + s->elapsed)
        s->elapsed = p->cpu.muldiv_ready - p->cycles;
}

static bool run_path(psx *p, u64 *cycles, u32 (*path)(geometry_path *))
{
    geometry_path state;
    psx_cpu saved;
    u32 phase = p->oc_count, next;
    /* Both sector entry points consume the delayed value only after
     * their first independent arithmetic operation. */
    if (p->cpu.pend_reg &&
        !(p->cpu.pc == 0x80062e74u && p->cpu.pend_reg == 8) &&
        !(p->cpu.pc == 0x800630a8u && p->cpu.pend_reg == 31)) return false;
    if ((p->cpu.cop0[C0_SR] & 0x40010000u) != 0x40000000u ||
        p->cycles_per_instr != 1 || p->next_event <= p->cycles) return false;
    state.p = p;
    state.count = 0;
    state.invalid = false;
    state.elapsed = 0;
    saved = p->cpu;
    if (p->cpu.pend_reg) {
        p->cpu.r[p->cpu.pend_reg] = p->cpu.pend_val;
        p->cpu.pend_reg = 0;
    }
    next = path(&state);
    if (!next || state.invalid || state.elapsed >= p->next_event - p->cycles) {
        while (state.count) {
            --state.count;
            psx_ram_w32(p, state.saved[state.count].address, state.saved[state.count].value);
        }
        p->cpu = saved;
        p->oc_count = phase;
        return false;
    }
    *cycles = state.elapsed;
    p->ovr_resume = next == p->cpu.r[31] ? 0 : next;
    return true;
}


static u32 object_visibility_path(geometry_path *s)
{
    psx *p = s->p;
    u32 *r = p->cpu.r;
    bool take;
    switch (p->cpu.pc) {
    case 0x8003b8c4u: goto L3b8c4;
    case 0x8003b900u: goto L3b900;
    case 0x8003b924u: goto L3b924;
    case 0x8003ba00u: goto L3ba00;
    case 0x8003ba18u: goto L3ba18;
    case 0x8003ba70u: goto L3ba70;
    case 0x8003bafcu: goto L3bafc;
    case 0x8003bb28u: goto L3bb28;
    case 0x8003bb80u: goto L3bb80;
    case 0x8003bb90u: goto L3bb90;
    case 0x8003bbf0u: goto L3bbf0;
    case 0x8003bcb8u: goto L3bcb8;
    case 0x8003bcc8u: goto L3bcc8;
    case 0x8003bcd0u: goto L3bcd0;
    case 0x8003bcecu: goto L3bcec;
    case 0x8003bcf8u: goto L3bcf8;
    case 0x8003bd30u: goto L3bd30;
    default: return 0;
    }

L3b8c4:
    r[29] = r[29] - 168u;
    write_data(s, r[29] + 0x98u, r[18], 4);
    r[18] = r[4];
    write_data(s, r[29] + 0x9cu, r[19], 4);
    write_data(s, r[29] + 0xa4u, r[31], 4);
    write_data(s, r[29] + 0xa0u, r[20], 4);
    write_data(s, r[29] + 0x94u, r[17], 4);
    write_data(s, r[29] + 0x90u, r[16], 4);
    r[2] = read_data(s, r[18] + 0x1au, 2);
    r[20] = read_data(s, r[18] + 0x68u, 4);
    r[2] = r[2] & 0x100u;
    s->elapsed += cpu_native_block(p, 0x3b8c4, 0x3b8f8);
    take = !r[2];
    r[19] = r[5];
    if (take) goto L3bb98;
    s->elapsed += cpu_native_block(p, 0x3b8f8, 0x3b900);
    r[31] = 0x8003b900u;
    return 0x80037280u;

L3b900:
    r[4] = (u32)(s32)(s16)read_data(s, r[18] + 0xacu, 2);
    s->elapsed += cpu_native_block(p, 0x3b900, 0x3b910);
    take = !r[4];
    r[17] = r[2];
    if (take) goto L3b940;
    r[5] = 0u;
    r[6] = r[5];
    r[16] = r[29] + 0x50u;
    s->elapsed += cpu_native_block(p, 0x3b910, 0x3b924);
    r[31] = 0x8003b924u;
    r[7] = r[16];
    return 0x80017ad8u;

L3b924:
    r[2] = read_data(s, r[17] + 0x24u, 4);
    r[3] = read_data(s, r[17] + 0x28u, 4);
    r[4] = read_data(s, r[17] + 0x2cu, 4);
    write_data(s, r[29] + 0x74u, r[2], 4);
    write_data(s, r[29] + 0x78u, r[3], 4);
    write_data(s, r[29] + 0x7cu, r[4], 4);
    r[17] = r[16];
    s->elapsed += cpu_native_block(p, 0x3b924, 0x3b940);

L3b940:
    r[2] = read_data(s, r[17] + 0x24u, 4);
    r[3] = read_data(s, r[19], 4);
    r[2] = r[2] - r[3];
    write_data(s, r[29] + 0x40u, r[2], 4);
    r[2] = read_data(s, r[17] + 0x28u, 4);
    r[3] = read_data(s, r[19] + 0x4u, 4);
    r[2] = r[2] - r[3];
    write_data(s, r[29] + 0x44u, r[2], 4);
    r[2] = read_data(s, r[17] + 0x2cu, 4);
    r[3] = read_data(s, r[19] + 0x8u, 4);
    r[2] = r[2] - r[3];
    write_data(s, r[29] + 0x48u, r[2], 4);
    r[3] = read_data(s, r[18] + 0x1au, 2);
    r[2] = r[3] & 0x400u;
    s->elapsed += cpu_native_block(p, 0x3b940, 0x3b990);
    take = !r[2];
    r[2] = r[3] & 0x4000u;
    if (take) goto L3ba08;
    r[3] = read_data(s, r[18] + 0x1cu, 4);
    s->elapsed += cpu_native_block(p, 0x3b990, 0x3b9a0);
    take = !r[3];
    r[4] = 0u;
    if (take) goto L3b9b4;
    r[2] = read_data(s, r[3] + 0x38u, 1);
    s->elapsed += cpu_native_block(p, 0x3b9a0, 0x3b9b0);
    take = r[2] != 0;
    if (take) goto L3b9b4;
    r[4] = read_data(s, r[3] + 0x4u, 4);
    s->elapsed += cpu_native_block(p, 0x3b9b0, 0x3b9b4);

L3b9b4:
    s->elapsed += cpu_native_block(p, 0x3b9b4, 0x3b9c0);
    take = !r[4];
    r[3] = 0xffff0000u;
    if (take) goto L3bb38;
    r[2] = 0x800b0000u;
    r[2] = read_data(s, r[2] - 0x92cu, 4);
    r[2] = read_data(s, r[2] + 0x4u, 4);
    r[2] = r[2] & r[3];
    s->elapsed += cpu_native_block(p, 0x3b9c0, 0x3b9e0);
    take = !r[2];
    if (take) goto L3b9ec;
    r[2] = read_data(s, r[4] + 0x7au, 1);
    s->elapsed += cpu_native_block(p, 0x3b9e0, 0x3b9ec);
    r[2] = r[2] & 0x8u;
    goto L3b9f8;

L3b9ec:
    r[2] = read_data(s, r[4] + 0x7au, 1);
    r[2] = r[2] & 0x2u;
    s->elapsed += cpu_native_block(p, 0x3b9ec, 0x3b9f8);

L3b9f8:
    s->elapsed += cpu_native_block(p, 0x3b9f8, 0x3ba00);
    take = r[2] != 0;
    if (take) goto L3bb38;

L3ba00:
    s->elapsed += cpu_native_block(p, 0x3ba00, 0x3ba08);
    r[2] = 0u;
    goto L3bd3c;

L3ba08:
    s->elapsed += cpu_native_block(p, 0x3ba08, 0x3ba10);
    take = r[2] != 0;
    if (take) goto L3bb38;
    s->elapsed += cpu_native_block(p, 0x3ba10, 0x3ba18);
    r[31] = 0x8003ba18u;
    r[4] = r[29] + 0x40u;
    return 0x80019608u;

L3ba18:
    r[3] = 0x10000u;
    r[3] = r[3] | 0xffffu;
    r[3] = (s32)r[3] < (s32)r[2];
    s->elapsed += cpu_native_block(p, 0x3ba18, 0x3ba2c);
    take = !r[3];
    if (take) goto L3bb38;
    r[2] = read_data(s, r[18] + 0x1cu, 4);
    s->elapsed += cpu_native_block(p, 0x3ba2c, 0x3ba3c);
    take = !r[2];
    r[16] = 0u;
    if (take) goto L3ba40;
    r[16] = read_data(s, r[2] + 0x34u, 4);
    s->elapsed += cpu_native_block(p, 0x3ba3c, 0x3ba40);

L3ba40:
    s->elapsed += cpu_native_block(p, 0x3ba40, 0x3ba4c);
    take = !r[16];
    r[2] = 0u;
    if (take) goto L3bd3c;
    r[2] = read_data(s, r[18] + 0x1au, 2);
    r[2] = r[2] & 0x8u;
    s->elapsed += cpu_native_block(p, 0x3ba4c, 0x3ba60);
    take = !r[2];
    r[2] = 0u;
    if (take) goto L3bd3c;
    r[4] = 0x800b0000u;
    r[4] = read_data(s, r[4] - 0x92cu, 4);
    s->elapsed += cpu_native_block(p, 0x3ba60, 0x3ba70);
    r[31] = 0x8003ba70u;
    r[4] = r[4] + 0xcu;
    return 0x8001032cu;

L3ba70:
    r[4] = 0x800b0000u;
    r[4] = read_data(s, r[4] - 0x92cu, 4);
    r[2] = read_data(s, r[16] + 0x28u, 4);
    r[3] = read_data(s, r[4] + 0x60u, 4);
    r[2] = r[2] - r[3];
    r[2] = (u32)((s32)r[2] >> 0x4u);
    write_data(s, r[29] + 0x80u, r[2], 2);
    r[2] = read_data(s, r[16] + 0x2cu, 4);
    r[3] = read_data(s, r[4] + 0x64u, 4);
    r[2] = r[2] - r[3];
    r[2] = (u32)((s32)r[2] >> 0x4u);
    write_data(s, r[29] + 0x82u, r[2], 2);
    r[2] = read_data(s, r[16] + 0x30u, 4);
    r[3] = read_data(s, r[4] + 0x68u, 4);
    r[6] = r[29] + 0x80u;
    r[2] = r[2] - r[3];
    r[2] = (u32)((s32)r[2] >> 0x4u);
    write_data(s, r[29] + 0x84u, r[2], 2);
    s->elapsed += cpu_native_block(p, 0x3ba70, 0x3bac0);

    return 0x8003bac0u;

L3bafc:
    r[4] = 0x1c60000u;
    r[4] = r[4] | 0x6000u;
    r[2] = read_data(s, r[29] + 0x82u, 2);
    r[3] = read_data(s, r[29] + 0x88u, 4);
    r[2] = 0u - r[2];
    r[3] = r[3] & r[4];
    s->elapsed += cpu_native_block(p, 0x3bafc, 0x3bb1c);
    take = r[3] != 0;
    write_data(s, r[29] + 0x82u, r[2], 2);
    if (take) return 0x8003ba00u;
    r[5] = read_data(s, r[16] + 0x40u, 4);
    s->elapsed += cpu_native_block(p, 0x3bb1c, 0x3bb28);
    r[31] = 0x8003bb28u;
    r[4] = r[6];
    return 0x800193e0u;

L3bb28:
    r[2] = r[2] & 0xffu;
    r[3] = 0x2u;
    s->elapsed += cpu_native_block(p, 0x3bb28, 0x3bb38);
    take = r[2] != r[3];
    r[2] = 0u;
    if (take) goto L3bd3c;

L3bb38:
    r[4] = 0x800b0000u;
    r[4] = read_data(s, r[4] - 0x92cu, 4);
    r[2] = read_data(s, r[17] + 0x24u, 4);
    r[3] = read_data(s, r[4] + 0x60u, 4);
    r[2] = r[2] - r[3];
    write_data(s, r[29] + 0x40u, r[2], 4);
    r[2] = read_data(s, r[17] + 0x28u, 4);
    r[3] = read_data(s, r[4] + 0x64u, 4);
    r[2] = r[2] - r[3];
    write_data(s, r[29] + 0x44u, r[2], 4);
    r[2] = read_data(s, r[17] + 0x2cu, 4);
    r[3] = read_data(s, r[4] + 0x68u, 4);
    r[4] = r[4] + 0xcu;
    r[2] = r[2] - r[3];
    s->elapsed += cpu_native_block(p, 0x3bb38, 0x3bb80);
    r[31] = 0x8003bb80u;
    write_data(s, r[29] + 0x48u, r[2], 4);
    return 0x8001032cu;

L3bb80:
    r[4] = r[17];
    r[5] = r[29] + 0x10u;
    s->elapsed += cpu_native_block(p, 0x3bb80, 0x3bb90);
    r[31] = 0x8003bb90u;
    r[6] = 0x3u;
    return 0x8001006cu;

L3bb90:
    s->elapsed += cpu_native_block(p, 0x3bb90, 0x3bb98);
    goto L3bca8;

L3bb98:
    r[2] = read_data(s, r[18] + 0x28u, 4);
    r[3] = read_data(s, r[19], 4);
    r[2] = r[2] - r[3];
    write_data(s, r[29] + 0x40u, r[2], 4);
    r[2] = read_data(s, r[18] + 0x2cu, 4);
    r[3] = read_data(s, r[19] + 0x4u, 4);
    r[2] = r[2] - r[3];
    write_data(s, r[29] + 0x44u, r[2], 4);
    r[2] = read_data(s, r[18] + 0x30u, 4);
    r[3] = read_data(s, r[19] + 0x8u, 4);
    r[2] = r[2] - r[3];
    write_data(s, r[29] + 0x48u, r[2], 4);
    r[2] = read_data(s, r[18] + 0x1au, 2);
    r[2] = r[2] & 0x4000u;
    s->elapsed += cpu_native_block(p, 0x3bb98, 0x3bbe8);
    take = r[2] != 0;
    if (take) goto L3bc04;
    s->elapsed += cpu_native_block(p, 0x3bbe8, 0x3bbf0);
    r[31] = 0x8003bbf0u;
    r[4] = r[29] + 0x40u;
    return 0x80019608u;

L3bbf0:
    r[3] = 0x10000u;
    r[3] = r[3] | 0xffffu;
    r[3] = (s32)r[3] < (s32)r[2];
    s->elapsed += cpu_native_block(p, 0x3bbf0, 0x3bc04);
    take = r[3] != 0;
    r[2] = 0u;
    if (take) goto L3bd3c;

L3bc04:
    r[4] = 0x800b0000u;
    r[4] = read_data(s, r[4] - 0x92cu, 4);
    r[2] = read_data(s, r[18] + 0x28u, 4);
    r[3] = read_data(s, r[4] + 0x60u, 4);
    r[2] = r[2] - r[3];
    write_data(s, r[29] + 0x40u, r[2], 4);
    r[2] = read_data(s, r[18] + 0x2cu, 4);
    r[3] = read_data(s, r[4] + 0x64u, 4);
    r[2] = r[2] - r[3];
    write_data(s, r[29] + 0x44u, r[2], 4);
    r[2] = read_data(s, r[18] + 0x30u, 4);
    r[3] = read_data(s, r[4] + 0x68u, 4);
    r[2] = r[2] - r[3];
    write_data(s, r[29] + 0x48u, r[2], 4);
    r[2] = read_data(s, r[4] + 0x10u, 4);
    r[3] = read_data(s, r[4] + 0xcu, 4);
    write_data(s, r[29] + 0x14u, r[2], 4);
    r[2] = read_data(s, r[4] + 0x14u, 4);
    write_data(s, r[29] + 0x18u, r[2], 4);
    r[2] = read_data(s, r[4] + 0x18u, 4);
    write_data(s, r[29] + 0x1cu, r[2], 4);
    r[2] = read_data(s, r[4] + 0x1cu, 4);
    write_data(s, r[29] + 0x20u, r[2], 4);
    r[2] = read_data(s, r[4] + 0x20u, 4);
    write_data(s, r[29] + 0x24u, r[2], 4);
    r[2] = read_data(s, r[4] + 0x24u, 4);
    write_data(s, r[29] + 0x28u, r[2], 4);
    r[2] = read_data(s, r[4] + 0x28u, 4);
    write_data(s, r[29] + 0x2cu, r[2], 4);
    r[2] = read_data(s, r[4] + 0x2cu, 4);
    write_data(s, r[29] + 0x10u, r[3], 4);
    write_data(s, r[29] + 0x30u, r[2], 4);
    s->elapsed += cpu_native_block(p, 0x3bc04, 0x3bca8);

L3bca8:
    r[4] = 0x800b0000u;
    r[4] = read_data(s, r[4] - 0x92cu, 4);
    s->elapsed += cpu_native_block(p, 0x3bca8, 0x3bcb8);
    r[31] = 0x8003bcb8u;
    r[4] = r[4] + 0xcu;
    return 0x8001032cu;

L3bcb8:
    r[4] = r[29] + 0x40u;
    r[5] = r[29] + 0x34u;
    s->elapsed += cpu_native_block(p, 0x3bcb8, 0x3bcc8);
    r[31] = 0x8003bcc8u;
    r[6] = 0x1u;
    return 0x8001006cu;

L3bcc8:
    s->elapsed += cpu_native_block(p, 0x3bcc8, 0x3bcd0);
    r[31] = 0x8003bcd0u;
    r[4] = r[29] + 0x10u;
    return 0x8001025cu;

L3bcd0:
    r[2] = read_data(s, r[18] + 0x95u, 1);
    s->elapsed += cpu_native_block(p, 0x3bcd0, 0x3bce0);
    take = !r[2];
    r[7] = r[20];
    if (take) goto L3bd10;
    s->elapsed += cpu_native_block(p, 0x3bce0, 0x3bce8);
    take = !r[20];
    r[2] = 0x1u;
    if (take) goto L3bd3c;
    r[4] = r[18];
    s->elapsed += cpu_native_block(p, 0x3bce8, 0x3bcec);

L3bcec:
    r[5] = r[20];
    s->elapsed += cpu_native_block(p, 0x3bcec, 0x3bcf8);
    r[31] = 0x8003bcf8u;
    r[6] = r[29] + 0x10u;
    return 0x8003c1d0u;

L3bcf8:
    r[20] = read_data(s, r[20], 4);
    s->elapsed += cpu_native_block(p, 0x3bcf8, 0x3bd08);
    take = r[20] != 0;
    r[4] = r[18];
    if (take) return 0x8003bcecu;
    s->elapsed += cpu_native_block(p, 0x3bd08, 0x3bd10);
    r[2] = 0x1u;
    goto L3bd3c;

L3bd10:
    r[5] = 0x800b0000u;
    r[5] = read_data(s, r[5] - 0xa10u, 4);
    r[4] = 0x800b0000u;
    r[4] = read_data(s, r[4] - 0xa18u, 4);
    r[6] = read_data(s, r[18] + 0x8du, 1);
    r[4] = r[4] + 0x18u;
    s->elapsed += cpu_native_block(p, 0x3bd10, 0x3bd30);
    r[31] = 0x8003bd30u;
    r[6] = r[6] & 0x30u;
    return 0x8003b7dcu;

L3bd30:
    r[1] = 0x800b0000u;
    write_data(s, r[1] - 0xa10u, r[2], 4);
    r[2] = 0x1u;
    s->elapsed += cpu_native_block(p, 0x3bd30, 0x3bd3c);

L3bd3c:
    r[31] = read_data(s, r[29] + 0xa4u, 4);
    r[20] = read_data(s, r[29] + 0xa0u, 4);
    r[19] = read_data(s, r[29] + 0x9cu, 4);
    r[18] = read_data(s, r[29] + 0x98u, 4);
    r[17] = read_data(s, r[29] + 0x94u, 4);
    r[16] = read_data(s, r[29] + 0x90u, 4);
    r[29] = r[29] + 0xa8u;
    s->elapsed += cpu_native_block(p, 0x3bd3c, 0x3bd60);
    return r[31];
}

static bool object_visibility(psx *p, u64 *cycles)
{
    return run_path(p, cycles, object_visibility_path);
}

static u32 object_dispatch_path(geometry_path *s)
{
    psx *p = s->p;
    u32 *r = p->cpu.r;
    bool take;
    u32 callee;
    switch (p->cpu.pc) {
    case 0x80038208u: goto L38208;
    case 0x800382acu: goto L382ac;
    case 0x800382c8u: goto L382c8;
    case 0x800382d8u: goto L382d8;
    case 0x800382f0u: goto L382f0;
    case 0x80038324u: goto L38324;
    case 0x800383b0u: goto L383b0;
    case 0x800383dcu: goto L383dc;
    case 0x80038400u: goto L38400;
    case 0x80038440u: goto L38440;
    case 0x800384bcu: goto L384bc;
    case 0x800384d0u: goto L384d0;
    case 0x800384e0u: goto L384e0;
    case 0x800384f0u: goto L384f0;
    case 0x80038500u: goto L38500;
    case 0x80038528u: goto L38528;
    case 0x80038594u: goto L38594;
    case 0x80038654u: goto L38654;
    case 0x80038674u: goto L38674;
    case 0x800386dcu: goto L386dc;
    case 0x80038780u: goto L38780;
    default: return 0;
    }

L38208:
    r[29] = r[29] - 176u;
    write_data(s, r[29] + 0x9cu, r[21], 4);
    r[21] = r[4];
    write_data(s, r[29] + 0xa4u, r[23], 4);
    r[23] = read_data(s, r[29] + 0xc0u, 4);
    r[2] = 0xffffffffu;
    write_data(s, r[29] + 0xa0u, r[22], 4);
    r[22] = r[6];
    write_data(s, r[29] + 0x52u, r[2], 1);
    r[2] = 0x800b0000u;
    r[2] = r[2] + 0x2320u;
    write_data(s, r[29] + 0x94u, r[19], 4);
    r[19] = r[22] & 0xffu;
    write_data(s, r[29] + 0xacu, r[31], 4);
    write_data(s, r[29] + 0xa8u, r[30], 4);
    write_data(s, r[29] + 0x98u, r[20], 4);
    write_data(s, r[29] + 0x90u, r[18], 4);
    write_data(s, r[29] + 0x8cu, r[17], 4);
    write_data(s, r[29] + 0x88u, r[16], 4);
    r[3] = r[23] << 0xau;
    r[3] = r[3] + r[2];
    r[2] = r[19] << 0x2u;
    r[2] = r[2] + r[3];
    r[17] = read_data(s, r[2], 4);
    r[30] = r[5];
    s->elapsed += cpu_native_block(p, 0x38208, 0x38274);
    take = !r[17];
    write_data(s, r[29] + 0xbcu, r[7], 4);
    if (take) goto L38798;
    s->elapsed += cpu_native_block(p, 0x38274, 0x3827c);
    take = !r[21];
    r[18] = 0u;
    if (take) goto L38280;
    r[18] = read_data(s, r[21] + 0x34u, 4);
    s->elapsed += cpu_native_block(p, 0x3827c, 0x38280);

L38280:
    r[4] = r[17];
    r[5] = r[30];
    r[6] = r[21];
    r[16] = r[29] + 0x20u;
    r[7] = read_data(s, r[29] + 0xbcu, 4);
    r[2] = r[29] + 0x50u;
    write_data(s, r[29] + 0x14u, r[2], 4);
    r[2] = r[29] + 0x52u;
    write_data(s, r[29] + 0x10u, r[16], 4);
    s->elapsed += cpu_native_block(p, 0x38280, 0x382ac);
    r[31] = 0x800382acu;
    write_data(s, r[29] + 0x18u, r[2], 4);
    return 0x8003742cu;

L382ac:
    r[4] = r[18];
    r[5] = read_data(s, r[17] + 0x32u, 2);
    r[6] = (u32)(s32)(s8)read_data(s, r[17] + 0x1eu, 1);
    r[7] = 0u;
    write_data(s, r[29] + 0x10u, r[21], 4);
    s->elapsed += cpu_native_block(p, 0x382ac, 0x382c8);
    r[31] = 0x800382c8u;
    write_data(s, r[29] + 0x14u, r[16], 4);
    return 0x800372b4u;

L382c8:
    r[4] = r[19];
    r[5] = r[23];
    s->elapsed += cpu_native_block(p, 0x382c8, 0x382d8);
    r[31] = 0x800382d8u;
    r[20] = r[2];
    return 0x800351ecu;

L382d8:
    r[2] = read_data(s, r[2], 1);
    r[2] = r[2] & 0x5u;
    s->elapsed += cpu_native_block(p, 0x382d8, 0x382ec);
    take = r[2] != 0;
    r[16] = 0u;
    if (take) goto L38480;
    r[19] = 0u;
    s->elapsed += cpu_native_block(p, 0x382ec, 0x382f0);

L382f0:
    r[3] = read_data(s, r[17] + 0x32u, 2);
    r[2] = r[3] & 0x4000u;
    s->elapsed += cpu_native_block(p, 0x382f0, 0x38304);
    take = r[2] != 0;
    if (take) goto L38454;
    s->elapsed += cpu_native_block(p, 0x38304, 0x3830c);
    take = !r[18];
    r[2] = r[3] & 0x8u;
    if (take) goto L383f4;
    s->elapsed += cpu_native_block(p, 0x3830c, 0x38314);
    take = !r[2];
    if (take) goto L383f4;
    r[4] = 0x800b0000u;
    r[4] = read_data(s, r[4] - 0x92cu, 4);
    s->elapsed += cpu_native_block(p, 0x38314, 0x38324);
    r[31] = 0x80038324u;
    r[4] = r[4] + 0xcu;
    return 0x8001032cu;

L38324:
    r[4] = 0x800b0000u;
    r[4] = read_data(s, r[4] - 0x92cu, 4);
    r[2] = read_data(s, r[18] + 0x28u, 4);
    r[3] = read_data(s, r[4] + 0x60u, 4);
    r[2] = r[2] - r[3];
    r[2] = (u32)((s32)r[2] >> 0x4u);
    write_data(s, r[29] + 0x68u, r[2], 2);
    r[2] = read_data(s, r[18] + 0x2cu, 4);
    r[3] = read_data(s, r[4] + 0x64u, 4);
    r[2] = r[2] - r[3];
    r[2] = (u32)((s32)r[2] >> 0x4u);
    write_data(s, r[29] + 0x6au, r[2], 2);
    r[2] = read_data(s, r[18] + 0x30u, 4);
    r[3] = read_data(s, r[4] + 0x68u, 4);
    r[6] = r[29] + 0x68u;
    r[2] = r[2] - r[3];
    r[2] = (u32)((s32)r[2] >> 0x4u);
    write_data(s, r[29] + 0x6cu, r[2], 2);
    s->elapsed += cpu_native_block(p, 0x38324, 0x38374);

    return 0x80038374u;

L383b0:
    r[4] = 0x1c60000u;
    r[4] = r[4] | 0x6000u;
    r[2] = read_data(s, r[29] + 0x6au, 2);
    r[3] = read_data(s, r[29] + 0x70u, 4);
    r[2] = 0u - r[2];
    r[3] = r[3] & r[4];
    s->elapsed += cpu_native_block(p, 0x383b0, 0x383d0);
    take = r[3] != 0;
    write_data(s, r[29] + 0x6au, r[2], 2);
    if (take) goto L38458;
    r[5] = read_data(s, r[18] + 0x40u, 4);
    s->elapsed += cpu_native_block(p, 0x383d0, 0x383dc);
    r[31] = 0x800383dcu;
    r[4] = r[6];
    return 0x800193e0u;

L383dc:
    r[2] = r[2] & 0xffu;
    r[3] = 0x2u;
    s->elapsed += cpu_native_block(p, 0x383dc, 0x383ec);
    take = r[2] != r[3];
    if (take) goto L38458;
    s->elapsed += cpu_native_block(p, 0x383ec, 0x383f4);
    r[16] = 0x1u;
    goto L38458;

L383f4:
    r[4] = r[19];
    s->elapsed += cpu_native_block(p, 0x383f4, 0x38400);
    r[31] = 0x80038400u;
    r[5] = r[29] + 0x78u;
    return 0x80035914u;

L38400:
    r[2] = read_data(s, r[20] + 0x24u, 4);
    r[3] = read_data(s, r[29] + 0x78u, 4);
    r[2] = r[2] - r[3];
    write_data(s, r[29] + 0x58u, r[2], 4);
    r[2] = read_data(s, r[20] + 0x28u, 4);
    r[3] = read_data(s, r[29] + 0x7cu, 4);
    r[2] = r[2] - r[3];
    write_data(s, r[29] + 0x5cu, r[2], 4);
    r[2] = read_data(s, r[20] + 0x2cu, 4);
    r[3] = read_data(s, r[29] + 0x80u, 4);
    r[4] = r[29] + 0x58u;
    r[2] = r[2] - r[3];
    s->elapsed += cpu_native_block(p, 0x38400, 0x38440);
    r[31] = 0x80038440u;
    write_data(s, r[29] + 0x60u, r[2], 4);
    return 0x80019608u;

L38440:
    r[3] = 0x10000u;
    r[3] = r[3] | 0xffffu;
    r[3] = (s32)r[3] < (s32)r[2];
    s->elapsed += cpu_native_block(p, 0x38440, 0x38454);
    take = r[3] != 0;
    if (take) goto L38458;

L38454:
    r[16] = 0x1u;
    s->elapsed += cpu_native_block(p, 0x38454, 0x38458);

L38458:
    s->elapsed += cpu_native_block(p, 0x38458, 0x38460);
    take = r[19] != 0;
    r[2] = r[16] & 0xffu;
    if (take) goto L38478;
    r[2] = 0x800b0000u;
    r[2] = read_data(s, r[2] - 0x8f8u, 1);
    s->elapsed += cpu_native_block(p, 0x38460, 0x38474);
    take = r[2] != 0;
    r[19] = 0x1u;
    if (take) return 0x800382f0u;
    r[2] = r[16] & 0xffu;
    s->elapsed += cpu_native_block(p, 0x38474, 0x38478);

L38478:
    s->elapsed += cpu_native_block(p, 0x38478, 0x38480);
    take = !r[2];
    r[2] = 0u;
    if (take) goto L3879c;

L38480:
    r[2] = read_data(s, r[17] + 0x4u, 1);
    r[3] = r[2] - 87u;
    r[2] = r[3] < 0x8u;
    s->elapsed += cpu_native_block(p, 0x38480, 0x38498);
    take = !r[2];
    r[2] = 0x80010000u;
    if (take) goto L38508;
    r[2] = r[2] + 0x11ccu;
    r[3] = r[3] << 0x2u;
    r[3] = r[3] + r[2];
    r[2] = read_data(s, r[3], 4);
    s->elapsed += cpu_native_block(p, 0x38498, 0x384b4);
    switch (r[2]) {
    case 0x800384b4u: break;
    case 0x800384c4u: goto L384c4;
    case 0x800384d8u: goto L384d8;
    case 0x800384e8u: goto L384e8;
    case 0x800384f8u: goto L384f8;
    case 0x80038508u: goto L38508;
    default: return 0;
    }
    s->elapsed += cpu_native_block(p, 0x384b4, 0x384bc);
    r[31] = 0x800384bcu;
    r[4] = r[17];
    return 0x8006a578u;

L384bc:
    s->elapsed += cpu_native_block(p, 0x384bc, 0x384c4);
    r[16] = r[2];
    goto L38510;

L384c4:
    r[4] = r[17];
    s->elapsed += cpu_native_block(p, 0x384c4, 0x384d0);
    r[31] = 0x800384d0u;
    r[5] = r[18];
    return 0x8003c08cu;

L384d0:
    s->elapsed += cpu_native_block(p, 0x384d0, 0x384d8);
    r[16] = r[2];
    goto L38510;

L384d8:
    s->elapsed += cpu_native_block(p, 0x384d8, 0x384e0);
    r[31] = 0x800384e0u;
    r[4] = r[17];
    return 0x80048b64u;

L384e0:
    s->elapsed += cpu_native_block(p, 0x384e0, 0x384e8);
    r[16] = r[2];
    goto L38510;

L384e8:
    s->elapsed += cpu_native_block(p, 0x384e8, 0x384f0);
    r[31] = 0x800384f0u;
    r[4] = r[17];
    return 0x80070684u;

L384f0:
    s->elapsed += cpu_native_block(p, 0x384f0, 0x384f8);
    r[16] = r[2];
    goto L38510;

L384f8:
    s->elapsed += cpu_native_block(p, 0x384f8, 0x38500);
    r[31] = 0x80038500u;
    r[4] = r[17];
    return 0x8006e4b4u;

L38500:
    s->elapsed += cpu_native_block(p, 0x38500, 0x38508);
    r[16] = r[2];
    goto L38510;

L38508:
    r[2] = 0u;
    r[16] = r[2];
    s->elapsed += cpu_native_block(p, 0x38508, 0x38510);

L38510:
    s->elapsed += cpu_native_block(p, 0x38510, 0x38518);
    take = !r[16];
    r[4] = r[16];
    if (take) goto L38798;
    write_data(s, r[16] + 0x20u, r[17], 4);
    r[5] = r[22] & 0xffu;
    s->elapsed += cpu_native_block(p, 0x38518, 0x38528);
    r[31] = 0x80038528u;
    r[6] = r[23];
    return 0x8003520cu;

L38528:
    r[2] = 0x1u;
    s->elapsed += cpu_native_block(p, 0x38528, 0x38534);
    take = r[23] != r[2];
    if (take) goto L38544;
    r[2] = read_data(s, r[16] + 0x10u, 1);
    r[2] = r[2] | 0x2u;
    write_data(s, r[16] + 0x10u, r[2], 1);
    s->elapsed += cpu_native_block(p, 0x38534, 0x38544);

L38544:
    s->elapsed += cpu_native_block(p, 0x38544, 0x3854c);
    take = !r[21];
    write_data(s, r[16] + 0x1cu, r[21], 4);
    if (take) goto L38580;
    r[2] = read_data(s, r[21] + 0x3au, 2);
    r[2] = r[2] + 0x1u;
    write_data(s, r[21] + 0x3au, r[2], 2);
    r[2] = read_data(s, r[16] + 0x10u, 1);
    r[2] = r[2] & 0x4u;
    s->elapsed += cpu_native_block(p, 0x3854c, 0x38570);
    take = r[2] != 0;
    if (take) goto L38580;
    r[2] = read_data(s, r[21] + 0x3eu, 2);
    r[2] = r[2] + 0x1u;
    write_data(s, r[21] + 0x3eu, r[2], 2);
    s->elapsed += cpu_native_block(p, 0x38570, 0x38580);

L38580:
    s->elapsed += cpu_native_block(p, 0x38580, 0x38588);
    take = !r[18];
    if (take) goto L385a4;
    r[5] = (u32)(s32)(s8)read_data(s, r[29] + 0x52u, 1);
    s->elapsed += cpu_native_block(p, 0x38588, 0x38594);
    r[31] = 0x80038594u;
    r[4] = r[18];
    return 0x8003674cu;

L38594:
    r[2] = r[2] & 0xffu;
    s->elapsed += cpu_native_block(p, 0x38594, 0x385a0);
    take = r[2] != 0;
    r[2] = 0xffffffffu;
    if (take) goto L385a4;
    write_data(s, r[29] + 0x52u, r[2], 1);
    s->elapsed += cpu_native_block(p, 0x385a0, 0x385a4);

L385a4:
    r[2] = read_data(s, r[29] + 0x52u, 1);
    write_data(s, r[16] + 0xeu, r[2], 1);
    r[2] = read_data(s, r[29] + 0x20u, 4);
    write_data(s, r[16] + 0x34u, r[2], 4);
    r[2] = read_data(s, r[29] + 0x24u, 4);
    write_data(s, r[16] + 0x38u, r[2], 4);
    r[2] = read_data(s, r[29] + 0x28u, 4);
    write_data(s, r[16] + 0x3cu, r[2], 4);
    r[2] = read_data(s, r[29] + 0x2cu, 4);
    write_data(s, r[16] + 0x40u, r[2], 4);
    r[2] = read_data(s, r[29] + 0x30u, 4);
    write_data(s, r[16] + 0x44u, r[2], 4);
    r[2] = read_data(s, r[29] + 0x34u, 4);
    write_data(s, r[16] + 0x48u, r[2], 4);
    r[2] = read_data(s, r[29] + 0x38u, 4);
    write_data(s, r[16] + 0x4cu, r[2], 4);
    r[2] = read_data(s, r[29] + 0x3cu, 4);
    write_data(s, r[16] + 0x50u, r[2], 4);
    r[2] = read_data(s, r[29] + 0x40u, 4);
    write_data(s, r[16] + 0x54u, r[2], 4);
    r[2] = read_data(s, r[29] + 0x44u, 4);
    r[4] = 0u;
    write_data(s, r[16] + 0x58u, r[2], 4);
    r[2] = read_data(s, r[29] + 0x48u, 4);
    r[6] = read_data(s, r[29] + 0xbcu, 4);
    r[5] = r[16];
    write_data(s, r[16] + 0x5cu, r[2], 4);
    r[8] = read_data(s, r[29] + 0x4cu, 4);
    r[3] = read_data(s, r[29] + 0x50u, 2);
    r[2] = read_data(s, r[16] + 0x24u, 4);
    r[7] = r[4];
    write_data(s, r[16] + 0x12u, r[3], 2);
    s->elapsed += cpu_native_block(p, 0x385a4, 0x38654);
    callee = r[2];
    r[31] = 0x80038654u;
    write_data(s, r[16] + 0x60u, r[8], 4);
    return callee;

L38654:
    s->elapsed += cpu_native_block(p, 0x38654, 0x3865c);
    take = r[2] != 0;
    r[4] = 0xau;
    if (take) goto L3867c;
    r[5] = r[16];
    r[6] = 0u;
    r[2] = read_data(s, r[5] + 0x24u, 4);
    s->elapsed += cpu_native_block(p, 0x3865c, 0x38674);
    callee = r[2];
    r[31] = 0x80038674u;
    r[7] = r[6];
    return callee;

L38674:
    s->elapsed += cpu_native_block(p, 0x38674, 0x3867c);
    r[2] = 0u;
    goto L3879c;

L3867c:
    r[3] = read_data(s, r[28] + 0x148u, 4);
    write_data(s, r[28] + 0x148u, r[16], 4);
    r[2] = read_data(s, r[16] + 0x11u, 1);
    s->elapsed += cpu_native_block(p, 0x3867c, 0x38694);
    take = !r[2];
    write_data(s, r[16], r[3], 4);
    if (take) goto L386dc;
    r[3] = read_data(s, r[16] + 0x1cu, 4);
    s->elapsed += cpu_native_block(p, 0x38694, 0x386a4);
    take = !r[3];
    r[2] = 0u;
    if (take) goto L386a8;
    r[2] = read_data(s, r[3] + 0x34u, 4);
    s->elapsed += cpu_native_block(p, 0x386a4, 0x386a8);

L386a8:
    s->elapsed += cpu_native_block(p, 0x386a8, 0x386b4);
    take = !r[2];
    if (take) goto L386c8;
    r[4] = read_data(s, r[16] + 0x11u, 1);
    r[5] = read_data(s, r[2] + 0x28u, 4);
    r[6] = read_data(s, r[2] + 0x30u, 4);
    s->elapsed += cpu_native_block(p, 0x386b4, 0x386c8);
    goto L386d4;

L386c8:
    r[4] = read_data(s, r[16] + 0x11u, 1);
    r[5] = read_data(s, r[16] + 0x58u, 4);
    r[6] = read_data(s, r[16] + 0x60u, 4);
    s->elapsed += cpu_native_block(p, 0x386c8, 0x386d4);

L386d4:
    s->elapsed += cpu_native_block(p, 0x386d4, 0x386dc);
    r[31] = 0x800386dcu;
    r[7] = 0xffffffffu;
    return 0x8003fa10u;

L386dc:
    s->elapsed += cpu_native_block(p, 0x386dc, 0x386e4);
    take = !r[21];
    if (take) goto L38708;
    r[2] = read_data(s, r[16] + 0x1au, 2);
    r[2] = r[2] & 0x40u;
    s->elapsed += cpu_native_block(p, 0x386e4, 0x386f8);
    take = !r[2];
    if (take) goto L38708;
    r[2] = read_data(s, r[21] + 0x39u, 1);
    r[2] = r[2] | 0x8u;
    write_data(s, r[21] + 0x39u, r[2], 1);
    s->elapsed += cpu_native_block(p, 0x386f8, 0x38708);

L38708:
    s->elapsed += cpu_native_block(p, 0x38708, 0x38710);
    take = !r[30];
    if (take) goto L38738;
    r[2] = read_data(s, r[30] + 0x20u, 4);
    r[3] = read_data(s, r[2] + 0x14u, 1);
    r[2] = r[22] & 0xffu;
    s->elapsed += cpu_native_block(p, 0x38710, 0x38728);
    take = r[3] != r[2];
    if (take) goto L38738;
    r[2] = read_data(s, r[30] + 0x6u, 1);
    s->elapsed += cpu_native_block(p, 0x38728, 0x38738);
    take = !r[2];
    r[2] = r[16];
    if (take) goto L3879c;

L38738:
    r[2] = read_data(s, r[17] + 0x24u, 4);
    s->elapsed += cpu_native_block(p, 0x38738, 0x38748);
    take = r[2] != 0;
    r[2] = r[16];
    if (take) goto L3879c;
    r[2] = read_data(s, r[17] + 0x15u, 1);
    s->elapsed += cpu_native_block(p, 0x38748, 0x38758);
    take = !r[2];
    r[2] = r[16];
    if (take) goto L3879c;
    r[2] = read_data(s, r[17] + 0x32u, 2);
    r[2] = r[2] & 0x800u;
    s->elapsed += cpu_native_block(p, 0x38758, 0x3876c);
    take = r[2] != 0;
    r[4] = r[21];
    if (take) goto L38790;
    r[5] = r[16];
    r[6] = read_data(s, r[17] + 0x15u, 1);
    r[7] = 0u;
    s->elapsed += cpu_native_block(p, 0x3876c, 0x38780);
    r[31] = 0x80038780u;
    write_data(s, r[29] + 0x10u, r[23], 4);
    return 0x80038208u;

L38780:
    r[2] = read_data(s, r[16] + 0xfu, 1);
    write_data(s, r[16] + 0x6u, 0u, 1);
    r[2] = r[2] | 0x2u;
    write_data(s, r[16] + 0xfu, r[2], 1);
    s->elapsed += cpu_native_block(p, 0x38780, 0x38790);

L38790:
    s->elapsed += cpu_native_block(p, 0x38790, 0x38798);
    r[2] = r[16];
    goto L3879c;

L38798:
    r[2] = 0u;
    s->elapsed += cpu_native_block(p, 0x38798, 0x3879c);

L3879c:
    r[31] = read_data(s, r[29] + 0xacu, 4);
    r[30] = read_data(s, r[29] + 0xa8u, 4);
    r[23] = read_data(s, r[29] + 0xa4u, 4);
    r[22] = read_data(s, r[29] + 0xa0u, 4);
    r[21] = read_data(s, r[29] + 0x9cu, 4);
    r[20] = read_data(s, r[29] + 0x98u, 4);
    r[19] = read_data(s, r[29] + 0x94u, 4);
    r[18] = read_data(s, r[29] + 0x90u, 4);
    r[17] = read_data(s, r[29] + 0x8cu, 4);
    r[16] = read_data(s, r[29] + 0x88u, 4);
    r[29] = r[29] + 0xb0u;
    s->elapsed += cpu_native_block(p, 0x3879c, 0x387d0);
    return r[31];
}

static bool object_dispatch(psx *p, u64 *cycles)
{
    return run_path(p, cycles, object_dispatch_path);
}

static u32 object_effects_path(geometry_path *s)
{
    psx *p = s->p;
    u32 *r = p->cpu.r;
    bool take;
    switch (p->cpu.pc) {
    case 0x80039e80u: goto L39e80;
    case 0x80039f94u: goto L39f94;
    case 0x8003a034u: goto L3a034;
    case 0x8003a05cu: goto L3a05c;
    case 0x8003a078u: goto L3a078;
    case 0x8003a088u: goto L3a088;
    case 0x8003a0acu: goto L3a0ac;
    case 0x8003a0dcu: goto L3a0dc;
    case 0x8003a100u: goto L3a100;
    case 0x8003a12cu: goto L3a12c;
    case 0x8003a23cu: goto L3a23c;
    case 0x8003a2d0u: goto L3a2d0;
    case 0x8003a35cu: goto L3a35c;
    case 0x8003a374u: goto L3a374;
    case 0x8003a44cu: goto L3a44c;
    case 0x8003a460u: goto L3a460;
    case 0x8003a474u: goto L3a474;
    case 0x8003a498u: goto L3a498;
    case 0x8003a4acu: goto L3a4ac;
    case 0x8003a4c0u: goto L3a4c0;
    case 0x8003a4ecu: goto L3a4ec;
    case 0x8003a4fcu: goto L3a4fc;
    case 0x8003a50cu: goto L3a50c;
    case 0x8003a554u: goto L3a554;
    case 0x8003a564u: goto L3a564;
    case 0x8003a574u: goto L3a574;
    case 0x8003a634u: goto L3a634;
    case 0x8003a668u: goto L3a668;
    case 0x8003a710u: goto L3a710;
    case 0x8003a76cu: goto L3a76c;
    case 0x8003a7b8u: goto L3a7b8;
    case 0x8003a7f0u: goto L3a7f0;
    case 0x8003a838u: goto L3a838;
    case 0x8003a88cu: goto L3a88c;
    default: return 0;
    }

L39e80:
    r[29] = r[29] - 168u;
    write_data(s, r[29] + 0x8cu, r[19], 4);
    r[19] = r[4];
    write_data(s, r[29] + 0xa4u, r[31], 4);
    write_data(s, r[29] + 0xa0u, r[30], 4);
    write_data(s, r[29] + 0x9cu, r[23], 4);
    write_data(s, r[29] + 0x98u, r[22], 4);
    write_data(s, r[29] + 0x94u, r[21], 4);
    write_data(s, r[29] + 0x90u, r[20], 4);
    write_data(s, r[29] + 0x88u, r[18], 4);
    write_data(s, r[29] + 0x84u, r[17], 4);
    write_data(s, r[29] + 0x80u, r[16], 4);
    write_data(s, r[29] + 0xacu, r[5], 4);
    write_data(s, r[29] + 0x58u, r[6], 1);
    write_data(s, r[29] + 0x74u, 0u, 1);
    r[2] = read_data(s, r[19] + 0x20u, 4);
    s->elapsed += cpu_native_block(p, 0x39e80, 0x39ecc);
    take = !r[2];
    if (take) goto L39efc;
    r[3] = read_data(s, r[2] + 0x14u, 1);
    r[2] = 0x1cu;
    s->elapsed += cpu_native_block(p, 0x39ecc, 0x39edc);
    take = r[3] == r[2];
    r[2] = 0x3fu;
    if (take) goto L39ef4;
    s->elapsed += cpu_native_block(p, 0x39edc, 0x39ee4);
    take = r[3] == r[2];
    r[2] = 0x1du;
    if (take) goto L39ef4;
    s->elapsed += cpu_native_block(p, 0x39ee4, 0x39eec);
    take = r[3] == r[2];
    r[2] = 0x40u;
    if (take) goto L39ef4;
    s->elapsed += cpu_native_block(p, 0x39eec, 0x39ef4);
    take = r[3] != r[2];
    if (take) goto L39efc;

L39ef4:
    r[8] = 0x1u;
    write_data(s, r[29] + 0x74u, r[8], 1);
    s->elapsed += cpu_native_block(p, 0x39ef4, 0x39efc);

L39efc:
    r[9] = read_data(s, r[29] + 0xacu, 4);
    s->elapsed += cpu_native_block(p, 0x39efc, 0x39f0c);
    take = r[9] != 0;
    if (take) goto L39f10;
    write_data(s, r[29] + 0x58u, 0u, 1);
    s->elapsed += cpu_native_block(p, 0x39f0c, 0x39f10);

L39f10:
    s->elapsed += cpu_native_block(p, 0x39f10, 0x39f18);
    take = !r[7];
    if (take) goto L39f64;
    r[2] = read_data(s, r[7] + 0x49u, 1);
    r[2] = r[2] & 0x2u;
    s->elapsed += cpu_native_block(p, 0x39f18, 0x39f2c);
    take = !r[2];
    if (take) goto L39f64;
    r[2] = read_data(s, r[7] + 0x4u, 4);
    r[2] = (u32)((s32)r[2] >> 0x4u);
    write_data(s, r[19] + 0xb0u, r[2], 2);
    r[2] = read_data(s, r[7] + 0x8u, 4);
    r[2] = (u32)((s32)r[2] >> 0x4u);
    write_data(s, r[19] + 0xb2u, r[2], 2);
    r[2] = read_data(s, r[19] + 0x8du, 1);
    r[3] = read_data(s, r[7] + 0xcu, 4);
    r[2] = r[2] | 0x80u;
    r[3] = (u32)((s32)r[3] >> 0x4u);
    write_data(s, r[19] + 0x8du, r[2], 1);
    write_data(s, r[19] + 0xb4u, r[3], 2);
    s->elapsed += cpu_native_block(p, 0x39f2c, 0x39f64);

L39f64:
    r[2] = read_data(s, r[19] + 0x1cu, 4);
    s->elapsed += cpu_native_block(p, 0x39f64, 0x39f74);
    take = !r[2];
    r[4] = 0u;
    if (take) goto L39f78;
    r[4] = read_data(s, r[2] + 0x34u, 4);
    s->elapsed += cpu_native_block(p, 0x39f74, 0x39f78);

L39f78:
    r[5] = read_data(s, r[19] + 0x1au, 2);
    r[6] = (u32)(s32)(s8)read_data(s, r[19] + 0xeu, 1);
    r[7] = 0x1u;
    write_data(s, r[29] + 0x10u, r[2], 4);
    r[2] = r[19] + 0x34u;
    s->elapsed += cpu_native_block(p, 0x39f78, 0x39f94);
    r[31] = 0x80039f94u;
    write_data(s, r[29] + 0x14u, r[2], 4);
    return 0x800372b4u;

L39f94:
    r[3] = read_data(s, r[19] + 0x20u, 4);
    r[8] = (u32)(s32)(s16)read_data(s, r[19] + 0x86u, 2);
    r[4] = read_data(s, r[3] + 0x20u, 4);
    r[21] = r[2];
    write_data(s, r[29] + 0x60u, r[8], 4);
    r[9] = (u32)(s32)(s16)read_data(s, r[19] + 0x84u, 2);
    r[3] = r[4] << 0x2u;
    r[3] = r[3] + r[4];
    r[2] = r[3] << 0x4u;
    r[2] = r[2] - r[3];
    r[2] = r[2] << 0x2u;
    r[5] = (u32)((s32)r[2] >> 0x10u);
    r[2] = (u32)(s32)(s16)read_data(s, r[19] + 0x80u, 2);
    r[3] = 0xffffffffu;
    s->elapsed += cpu_native_block(p, 0x39f94, 0x39fd4);
    take = r[2] != r[3];
    write_data(s, r[29] + 0x5cu, r[9], 4);
    if (take) goto L39fe0;
    r[2] = read_data(s, r[19] + 0x82u, 2);
    write_data(s, r[19] + 0x80u, r[2], 2);
    s->elapsed += cpu_native_block(p, 0x39fd4, 0x39fe0);

L39fe0:
    r[2] = read_data(s, r[19] + 0x82u, 2);
    r[3] = read_data(s, r[19] + 0x80u, 2);
    r[4] = read_data(s, r[19] + 0x95u, 1);
    r[2] = r[2] - r[3];
    s->elapsed += cpu_native_block(p, 0x39fe0, 0x39ff8);
    take = !r[4];
    write_data(s, r[29] + 0x68u, r[2], 2);
    if (take) goto L3a018;
    r[2] = read_data(s, r[19] + 0x20u, 4);
    r[30] = (u32)(s32)(s8)read_data(s, r[2] + 0x60u, 1);
    r[3] = read_data(s, r[2] + 0x62u, 2);
    r[2] = (u32)(s32)(s8)read_data(s, r[2] + 0x61u, 1);
    r[3] = r[3] << 0x10u;
    r[23] = (u32)((s32)r[3] >> 0x14u);
    write_data(s, r[29] + 0x70u, r[2], 4);
    s->elapsed += cpu_native_block(p, 0x39ff8, 0x3a018);

L3a018:
    r[2] = (u32)(s32)(s16)read_data(s, r[19] + 0x88u, 2);
    s->elapsed += cpu_native_block(p, 0x3a018, 0x3a028);
    take = (s32)r[2] <= 0;
    r[22] = 0u;
    if (take) goto L3a8a0;
    r[5] = r[5] & 0x1fffu;
    write_data(s, r[29] + 0x78u, r[5], 4);
    r[20] = r[22];
    s->elapsed += cpu_native_block(p, 0x3a028, 0x3a034);

L3a034:
    r[8] = read_data(s, r[29] + 0xacu, 4);
    s->elapsed += cpu_native_block(p, 0x3a034, 0x3a044);
    take = !r[8];
    if (take) goto L3a080;
    r[2] = read_data(s, r[29] + 0x58u, 1);
    s->elapsed += cpu_native_block(p, 0x3a044, 0x3a054);
    take = r[2] != 0;
    r[17] = r[8] + r[20];
    if (take) goto L3a094;
    s->elapsed += cpu_native_block(p, 0x3a054, 0x3a05c);
    r[31] = 0x8003a05cu;
    r[4] = r[19];
    return 0x80039bb0u;

L3a05c:
    r[17] = r[2];
    s->elapsed += cpu_native_block(p, 0x3a05c, 0x3a068);
    take = !r[17];
    r[4] = r[17];
    if (take) goto L3a8a0;
    r[9] = read_data(s, r[29] + 0xacu, 4);
    r[6] = 0x24u;
    s->elapsed += cpu_native_block(p, 0x3a068, 0x3a078);
    r[31] = 0x8003a078u;
    r[5] = r[9] + r[20];
    return 0x8001cc5cu;

L3a078:
    s->elapsed += cpu_native_block(p, 0x3a078, 0x3a080);
    goto L3a334;

L3a080:
    s->elapsed += cpu_native_block(p, 0x3a080, 0x3a088);
    r[31] = 0x8003a088u;
    r[4] = r[19];
    return 0x80039bb0u;

L3a088:
    r[17] = r[2];
    s->elapsed += cpu_native_block(p, 0x3a088, 0x3a094);
    take = !r[17];
    if (take) goto L3a8a0;

L3a094:
    r[3] = (u32)(s32)(s16)read_data(s, r[19] + 0xa0u, 2);
    r[2] = read_data(s, r[19] + 0xa0u, 2);
    s->elapsed += cpu_native_block(p, 0x3a094, 0x3a0a4);
    take = (s32)r[3] >= 0;
    if (take) goto L3a0c8;
    s->elapsed += cpu_native_block(p, 0x3a0a4, 0x3a0ac);
    r[31] = 0x8003a0acu;
    return 0x80018208u;

L3a0ac:
    r[3] = (u32)(s32)(s16)read_data(s, r[19] + 0xa0u, 2);
    r[2] = r[2] & 0xfffu;
    r[3] = 0u - r[3];
    s->elapsed += cpu_native_block(p, 0x3a0ac, 0x3a0bc);
    product(s, r[3], r[2]);
    s->elapsed += cpu_native_block(p, 0x3a0bc, 0x3a0c0);
    wait_product(s);
    r[8] = p->cpu.lo;
    s->elapsed += cpu_native_block(p, 0x3a0c0, 0x3a0c8);
    r[18] = r[8] >> 0xcu;
    goto L3a0d4;

L3a0c8:
    s->elapsed += cpu_native_block(p, 0x3a0c8, 0x3a0d0);
    take = (s32)r[3] <= 0;
    r[18] = 0u;
    if (take) goto L3a0d4;
    r[18] = r[2];
    s->elapsed += cpu_native_block(p, 0x3a0d0, 0x3a0d4);

L3a0d4:
    s->elapsed += cpu_native_block(p, 0x3a0d4, 0x3a0dc);
    r[31] = 0x8003a0dcu;
    return 0x80018208u;

L3a0dc:
    r[9] = read_data(s, r[29] + 0x60u, 4);
    r[8] = read_data(s, r[29] + 0x5cu, 4);
    r[2] = r[2] & 0xffffu;
    r[3] = r[9] - r[8];
    s->elapsed += cpu_native_block(p, 0x3a0dc, 0x3a0f0);
    product(s, r[2], r[3]);
    s->elapsed += cpu_native_block(p, 0x3a0f0, 0x3a0f4);
    wait_product(s);
    r[9] = p->cpu.lo;
    r[16] = r[9] >> 0x10u;
    s->elapsed += cpu_native_block(p, 0x3a0f4, 0x3a100);
    r[31] = 0x8003a100u;
    r[16] = r[8] + r[16];
    return 0x80018208u;

L3a100:
    r[2] = r[2] & 0xffffu;
    r[8] = 0x1000u;
    r[3] = r[8] + 0x0u;
    s->elapsed += cpu_native_block(p, 0x3a100, 0x3a110);
    product(s, r[2], r[3]);
    r[5] = r[16];
    r[6] = 0u;
    r[7] = r[29] + 0x18u;
    s->elapsed += cpu_native_block(p, 0x3a110, 0x3a120);
    wait_product(s);
    r[9] = p->cpu.lo;
    r[4] = r[9] >> 0x10u;
    s->elapsed += cpu_native_block(p, 0x3a120, 0x3a12c);
    r[31] = 0x8003a12cu;
    r[4] = r[4] | 0x0u;
    return 0x80017ad8u;

L3a12c:
    r[2] = read_data(s, r[29] + 0x24u, 4);
    r[3] = read_data(s, r[29] + 0x28u, 4);
    r[4] = read_data(s, r[29] + 0x2cu, 4);
    write_data(s, r[29] + 0x40u, r[2], 4);
    write_data(s, r[29] + 0x44u, r[3], 4);
    write_data(s, r[29] + 0x48u, r[4], 4);
    r[2] = r[18] << 0x10u;
    r[3] = (u32)((s32)r[2] >> 0x10u);
    s->elapsed += cpu_native_block(p, 0x3a12c, 0x3a154);
    take = r[3] != 0;
    if (take) goto L3a164;
    write_data(s, r[17] + 0x4u, 0u, 2);
    write_data(s, r[17] + 0x6u, 0u, 2);
    s->elapsed += cpu_native_block(p, 0x3a154, 0x3a164);
    write_data(s, r[17] + 0x8u, 0u, 2);
    goto L3a21c;

L3a164:
    r[2] = (u32)(s32)(s16)read_data(s, r[19] + 0xa0u, 2);
    s->elapsed += cpu_native_block(p, 0x3a164, 0x3a174);
    take = (s32)r[2] >= 0;
    if (take) goto L3a1c8;
    r[2] = read_data(s, r[29] + 0x40u, 4);
    r[2] = (u32)((s32)r[2] >> 0x4u);
    s->elapsed += cpu_native_block(p, 0x3a174, 0x3a184);
    product(s, r[2], r[3]);
    s->elapsed += cpu_native_block(p, 0x3a184, 0x3a188);
    wait_product(s);
    r[8] = p->cpu.lo;
    r[2] = (u32)((s32)r[8] >> 0xcu);
    write_data(s, r[17] + 0x4u, r[2], 2);
    r[2] = read_data(s, r[29] + 0x44u, 4);
    r[2] = (u32)((s32)r[2] >> 0x4u);
    s->elapsed += cpu_native_block(p, 0x3a188, 0x3a1a0);
    product(s, r[2], r[3]);
    s->elapsed += cpu_native_block(p, 0x3a1a0, 0x3a1a4);
    wait_product(s);
    r[9] = p->cpu.lo;
    r[2] = (u32)((s32)r[9] >> 0xcu);
    write_data(s, r[17] + 0x6u, r[2], 2);
    r[2] = read_data(s, r[29] + 0x48u, 4);
    r[2] = (u32)((s32)r[2] >> 0x4u);
    s->elapsed += cpu_native_block(p, 0x3a1a4, 0x3a1bc);
    product(s, r[2], r[3]);
    s->elapsed += cpu_native_block(p, 0x3a1bc, 0x3a1c0);
    wait_product(s);
    r[8] = p->cpu.lo;
    s->elapsed += cpu_native_block(p, 0x3a1c0, 0x3a1c8);
    r[2] = (u32)((s32)r[8] >> 0xcu);
    goto L3a218;

L3a1c8:
    r[2] = read_data(s, r[29] + 0x40u, 4);
    r[2] = (u32)((s32)r[2] >> 0x4u);
    s->elapsed += cpu_native_block(p, 0x3a1c8, 0x3a1d8);
    product(s, r[2], r[3]);
    s->elapsed += cpu_native_block(p, 0x3a1d8, 0x3a1dc);
    wait_product(s);
    r[9] = p->cpu.lo;
    r[2] = (u32)((s32)r[9] >> 0xcu);
    write_data(s, r[17] + 0x4u, r[2], 2);
    r[2] = read_data(s, r[29] + 0x44u, 4);
    r[2] = (u32)((s32)r[2] >> 0x4u);
    s->elapsed += cpu_native_block(p, 0x3a1dc, 0x3a1f4);
    product(s, r[2], r[3]);
    s->elapsed += cpu_native_block(p, 0x3a1f4, 0x3a1f8);
    wait_product(s);
    r[8] = p->cpu.lo;
    r[2] = (u32)((s32)r[8] >> 0xcu);
    write_data(s, r[17] + 0x6u, r[2], 2);
    r[2] = read_data(s, r[29] + 0x48u, 4);
    r[2] = (u32)((s32)r[2] >> 0x4u);
    s->elapsed += cpu_native_block(p, 0x3a1f8, 0x3a210);
    product(s, r[2], r[3]);
    s->elapsed += cpu_native_block(p, 0x3a210, 0x3a214);
    wait_product(s);
    r[9] = p->cpu.lo;
    r[2] = (u32)((s32)r[9] >> 0xcu);
    s->elapsed += cpu_native_block(p, 0x3a214, 0x3a218);

L3a218:
    write_data(s, r[17] + 0x8u, r[2], 2);
    s->elapsed += cpu_native_block(p, 0x3a218, 0x3a21c);

L3a21c:
    r[8] = read_data(s, r[29] + 0x68u, 2);
    r[2] = r[8] << 0x10u;
    r[16] = (u32)((s32)r[2] >> 0x10u);
    s->elapsed += cpu_native_block(p, 0x3a21c, 0x3a234);
    take = !r[16];
    if (take) goto L3a258;
    s->elapsed += cpu_native_block(p, 0x3a234, 0x3a23c);
    r[31] = 0x8003a23cu;
    return 0x80018208u;

L3a23c:
    r[2] = r[2] & 0xfffu;
    s->elapsed += cpu_native_block(p, 0x3a23c, 0x3a244);
    product(s, r[2], r[16]);
    r[3] = read_data(s, r[19] + 0x80u, 2);
    s->elapsed += cpu_native_block(p, 0x3a244, 0x3a24c);
    wait_product(s);
    r[9] = p->cpu.lo;
    r[2] = r[9] >> 0xcu;
    s->elapsed += cpu_native_block(p, 0x3a24c, 0x3a258);
    r[3] = r[3] + r[2];
    goto L3a25c;

L3a258:
    r[3] = read_data(s, r[19] + 0x82u, 2);
    s->elapsed += cpu_native_block(p, 0x3a258, 0x3a25c);

L3a25c:
    r[3] = r[3] << 0x10u;
    r[2] = read_data(s, r[29] + 0x40u, 4);
    r[3] = (u32)((s32)r[3] >> 0x10u);
    r[2] = (u32)((s32)r[2] >> 0x4u);
    s->elapsed += cpu_native_block(p, 0x3a25c, 0x3a274);
    product(s, r[2], r[3]);
    s->elapsed += cpu_native_block(p, 0x3a274, 0x3a278);
    wait_product(s);
    r[8] = p->cpu.lo;
    r[2] = (u32)((s32)r[8] >> 0xcu);
    write_data(s, r[17] + 0xcu, r[2], 2);
    r[2] = read_data(s, r[29] + 0x44u, 4);
    r[2] = (u32)((s32)r[2] >> 0x4u);
    s->elapsed += cpu_native_block(p, 0x3a278, 0x3a290);
    product(s, r[2], r[3]);
    s->elapsed += cpu_native_block(p, 0x3a290, 0x3a294);
    wait_product(s);
    r[9] = p->cpu.lo;
    r[2] = (u32)((s32)r[9] >> 0xcu);
    write_data(s, r[17] + 0xeu, r[2], 2);
    r[2] = read_data(s, r[29] + 0x48u, 4);
    r[2] = (u32)((s32)r[2] >> 0x4u);
    s->elapsed += cpu_native_block(p, 0x3a294, 0x3a2ac);
    product(s, r[2], r[3]);
    s->elapsed += cpu_native_block(p, 0x3a2ac, 0x3a2b0);
    wait_product(s);
    r[8] = p->cpu.lo;
    r[2] = (u32)((s32)r[8] >> 0xcu);
    write_data(s, r[17] + 0x10u, r[2], 2);
    r[2] = (u32)(s32)(s16)read_data(s, r[19] + 0x7eu, 2);
    r[3] = read_data(s, r[19] + 0x7eu, 2);
    s->elapsed += cpu_native_block(p, 0x3a2b0, 0x3a2c8);
    take = (s32)r[2] >= 0;
    if (take) goto L3a2f0;
    s->elapsed += cpu_native_block(p, 0x3a2c8, 0x3a2d0);
    r[31] = 0x8003a2d0u;
    return 0x80018208u;

L3a2d0:
    r[3] = (u32)(s32)(s16)read_data(s, r[19] + 0x7eu, 2);
    r[2] = r[2] & 0xfffu;
    r[3] = 0u - r[3];
    s->elapsed += cpu_native_block(p, 0x3a2d0, 0x3a2e0);
    product(s, r[3], r[2]);
    s->elapsed += cpu_native_block(p, 0x3a2e0, 0x3a2e4);
    wait_product(s);
    r[9] = p->cpu.lo;
    r[2] = r[9] >> 0xcu;
    s->elapsed += cpu_native_block(p, 0x3a2e4, 0x3a2f0);
    write_data(s, r[17] + 0xau, r[2], 2);
    goto L3a2f4;

L3a2f0:
    write_data(s, r[17] + 0xau, r[3], 2);
    s->elapsed += cpu_native_block(p, 0x3a2f0, 0x3a2f4);

L3a2f4:
    r[3] = (u32)(s32)(s16)read_data(s, r[17] + 0xau, 2);
    r[2] = 0x100000u;
    s->elapsed += cpu_native_block(p, 0x3a2f4, 0x3a300);
    quotient(s, r[2], r[3]);
    s->elapsed += cpu_native_block(p, 0x3a300, 0x3a308);
    take = r[3] != 0;
    if (take) goto L3a30c;
    return 0;
    s->elapsed += cpu_native_block(p, 0x3a308, 0x3a30c);

L3a30c:
    s->elapsed += cpu_native_block(p, 0x3a30c, 0x3a310);
    wait_product(s);
    r[2] = p->cpu.lo;
    write_data(s, r[17] + 0x12u, r[2], 2);
    r[2] = r[2] << 0x10u;
    r[3] = (u32)(s32)(s16)read_data(s, r[19] + 0x76u, 2);
    r[2] = (u32)((s32)r[2] >> 0x10u);
    s->elapsed += cpu_native_block(p, 0x3a310, 0x3a328);
    product(s, r[2], r[3]);
    s->elapsed += cpu_native_block(p, 0x3a328, 0x3a32c);
    wait_product(s);
    r[8] = p->cpu.lo;
    r[2] = (u32)((s32)r[8] >> 0x8u);
    write_data(s, r[17] + 0x12u, r[2], 2);
    s->elapsed += cpu_native_block(p, 0x3a32c, 0x3a334);

L3a334:
    r[9] = read_data(s, r[29] + 0xacu, 4);
    s->elapsed += cpu_native_block(p, 0x3a334, 0x3a344);
    take = !r[9];
    r[4] = 0x20u;
    if (take) goto L3a37c;
    r[2] = read_data(s, r[29] + 0x58u, 1);
    s->elapsed += cpu_native_block(p, 0x3a344, 0x3a354);
    take = !r[2];
    if (take) goto L3a37c;
    s->elapsed += cpu_native_block(p, 0x3a354, 0x3a35c);
    r[31] = 0x8003a35cu;
    r[4] = r[19];
    return 0x80039bb0u;

L3a35c:
    r[16] = r[2];
    s->elapsed += cpu_native_block(p, 0x3a35c, 0x3a368);
    take = !r[16];
    r[4] = r[16];
    if (take) goto L3a8a0;
    r[5] = r[17];
    s->elapsed += cpu_native_block(p, 0x3a368, 0x3a374);
    r[31] = 0x8003a374u;
    r[6] = 0x24u;
    return 0x8001cc5cu;

L3a374:
    r[17] = r[16];
    r[4] = 0x20u;
    s->elapsed += cpu_native_block(p, 0x3a374, 0x3a37c);

L3a37c:
    r[2] = read_data(s, r[19] + 0xa2u, 1);
    r[3] = read_data(s, r[19] + 0xa3u, 1);
    r[16] = r[4] - r[2];
    r[2] = read_data(s, r[29] + 0x74u, 1);
    s->elapsed += cpu_native_block(p, 0x3a37c, 0x3a398);
    take = !r[2];
    r[18] = r[4] - r[3];
    if (take) goto L3a3a4;
    r[2] = read_data(s, r[28] + 0x70cu, 4);
    s->elapsed += cpu_native_block(p, 0x3a398, 0x3a3a4);
    r[2] = (s32)r[2] < (s32)0x1f5u;
    goto L3a3b0;

L3a3a4:
    r[2] = read_data(s, r[28] + 0x70cu, 4);
    r[2] = (s32)r[2] < (s32)0x12cu;
    s->elapsed += cpu_native_block(p, 0x3a3a4, 0x3a3b0);

L3a3b0:
    s->elapsed += cpu_native_block(p, 0x3a3b0, 0x3a3b8);
    take = !r[2];
    if (take) goto L3a8a0;
    r[2] = read_data(s, r[28] + 0x70cu, 4);
    r[3] = (u32)(s32)(s16)read_data(s, r[19] + 0x96u, 2);
    r[2] = r[2] + 0x1u;
    write_data(s, r[28] + 0x70cu, r[2], 4);
    s->elapsed += cpu_native_block(p, 0x3a3b8, 0x3a3d0);
    take = (s32)r[3] >= 0;
    if (take) goto L3a3dc;
    r[2] = read_data(s, r[19] + 0x92u, 1);
    s->elapsed += cpu_native_block(p, 0x3a3d0, 0x3a3dc);
    write_data(s, r[17] + 0x15u, r[2], 1);
    goto L3a3e8;

L3a3dc:
    r[2] = read_data(s, r[19] + 0x8fu, 1);
    write_data(s, r[17] + 0x15u, r[2], 1);
    s->elapsed += cpu_native_block(p, 0x3a3dc, 0x3a3e8);

L3a3e8:
    r[2] = (u32)(s32)(s16)read_data(s, r[19] + 0x98u, 2);
    s->elapsed += cpu_native_block(p, 0x3a3e8, 0x3a3f8);
    take = (s32)r[2] >= 0;
    if (take) goto L3a404;
    r[2] = read_data(s, r[19] + 0x93u, 1);
    s->elapsed += cpu_native_block(p, 0x3a3f8, 0x3a404);
    write_data(s, r[17] + 0x16u, r[2], 1);
    goto L3a410;

L3a404:
    r[2] = read_data(s, r[19] + 0x90u, 1);
    write_data(s, r[17] + 0x16u, r[2], 1);
    s->elapsed += cpu_native_block(p, 0x3a404, 0x3a410);

L3a410:
    r[2] = (u32)(s32)(s16)read_data(s, r[19] + 0x9au, 2);
    s->elapsed += cpu_native_block(p, 0x3a410, 0x3a420);
    take = (s32)r[2] >= 0;
    if (take) goto L3a42c;
    r[2] = read_data(s, r[19] + 0x94u, 1);
    s->elapsed += cpu_native_block(p, 0x3a420, 0x3a42c);
    write_data(s, r[17] + 0x17u, r[2], 1);
    goto L3a438;

L3a42c:
    r[2] = read_data(s, r[19] + 0x91u, 1);
    write_data(s, r[17] + 0x17u, r[2], 1);
    s->elapsed += cpu_native_block(p, 0x3a42c, 0x3a438);

L3a438:
    r[2] = (s32)r[16] < (s32)0x20u;
    s->elapsed += cpu_native_block(p, 0x3a438, 0x3a444);
    take = !r[2];
    r[2] = (s32)r[18] < (s32)0x20u;
    if (take) goto L3a488;
    s->elapsed += cpu_native_block(p, 0x3a444, 0x3a44c);
    r[31] = 0x8003a44cu;
    return 0x80018208u;

L3a44c:
    r[3] = read_data(s, r[17] + 0xcu, 2);
    r[2] = (u32)((s32)r[2] >> (r[16] & 31));
    r[3] = r[3] + r[2];
    s->elapsed += cpu_native_block(p, 0x3a44c, 0x3a460);
    r[31] = 0x8003a460u;
    write_data(s, r[17] + 0xcu, r[3], 2);
    return 0x80018208u;

L3a460:
    r[3] = read_data(s, r[17] + 0xeu, 2);
    r[2] = (u32)((s32)r[2] >> (r[16] & 31));
    r[3] = r[3] + r[2];
    s->elapsed += cpu_native_block(p, 0x3a460, 0x3a474);
    r[31] = 0x8003a474u;
    write_data(s, r[17] + 0xeu, r[3], 2);
    return 0x80018208u;

L3a474:
    r[3] = read_data(s, r[17] + 0x10u, 2);
    r[2] = (u32)((s32)r[2] >> (r[16] & 31));
    r[3] = r[3] + r[2];
    write_data(s, r[17] + 0x10u, r[3], 2);
    r[2] = (s32)r[18] < (s32)0x20u;
    s->elapsed += cpu_native_block(p, 0x3a474, 0x3a488);

L3a488:
    s->elapsed += cpu_native_block(p, 0x3a488, 0x3a490);
    take = !r[2];
    if (take) goto L3a4d0;
    s->elapsed += cpu_native_block(p, 0x3a490, 0x3a498);
    r[31] = 0x8003a498u;
    return 0x80018208u;

L3a498:
    r[3] = read_data(s, r[17] + 0x4u, 2);
    r[2] = (u32)((s32)r[2] >> (r[18] & 31));
    r[3] = r[3] + r[2];
    s->elapsed += cpu_native_block(p, 0x3a498, 0x3a4ac);
    r[31] = 0x8003a4acu;
    write_data(s, r[17] + 0x4u, r[3], 2);
    return 0x80018208u;

L3a4ac:
    r[3] = read_data(s, r[17] + 0x6u, 2);
    r[2] = (u32)((s32)r[2] >> (r[18] & 31));
    r[3] = r[3] + r[2];
    s->elapsed += cpu_native_block(p, 0x3a4ac, 0x3a4c0);
    r[31] = 0x8003a4c0u;
    write_data(s, r[17] + 0x6u, r[3], 2);
    return 0x80018208u;

L3a4c0:
    r[3] = read_data(s, r[17] + 0x8u, 2);
    r[2] = (u32)((s32)r[2] >> (r[18] & 31));
    r[3] = r[3] + r[2];
    write_data(s, r[17] + 0x8u, r[3], 2);
    s->elapsed += cpu_native_block(p, 0x3a4c0, 0x3a4d0);

L3a4d0:
    r[2] = read_data(s, r[19] + 0x1au, 2);
    r[2] = r[2] & 0x100u;
    s->elapsed += cpu_native_block(p, 0x3a4d0, 0x3a4e4);
    take = !r[2];
    if (take) goto L3a54c;
    s->elapsed += cpu_native_block(p, 0x3a4e4, 0x3a4ec);
    r[31] = 0x8003a4ecu;
    r[4] = r[19] + 0x34u;
    return 0x8001032cu;

L3a4ec:
    r[4] = r[17] + 0xcu;
    r[5] = r[4];
    s->elapsed += cpu_native_block(p, 0x3a4ec, 0x3a4fc);
    r[31] = 0x8003a4fcu;
    r[6] = 0x1u;
    return 0x8001010cu;

L3a4fc:
    r[4] = r[17] + 0x4u;
    r[5] = r[4];
    s->elapsed += cpu_native_block(p, 0x3a4fc, 0x3a50c);
    r[31] = 0x8003a50cu;
    r[6] = 0x1u;
    return 0x8001010cu;

L3a50c:
    r[2] = read_data(s, r[19] + 0x58u, 4);
    r[3] = read_data(s, r[17] + 0x4u, 2);
    r[2] = (u32)((s32)r[2] >> 0x4u);
    r[3] = r[3] + r[2];
    write_data(s, r[17] + 0x4u, r[3], 2);
    r[2] = read_data(s, r[19] + 0x5cu, 4);
    r[3] = read_data(s, r[17] + 0x6u, 2);
    r[2] = (u32)((s32)r[2] >> 0x4u);
    r[3] = r[3] + r[2];
    write_data(s, r[17] + 0x6u, r[3], 2);
    r[2] = read_data(s, r[19] + 0x60u, 4);
    r[3] = read_data(s, r[17] + 0x8u, 2);
    r[2] = (u32)((s32)r[2] >> 0x4u);
    r[3] = r[3] + r[2];
    s->elapsed += cpu_native_block(p, 0x3a50c, 0x3a54c);
    write_data(s, r[17] + 0x8u, r[3], 2);
    goto L3a5d4;

L3a54c:
    s->elapsed += cpu_native_block(p, 0x3a54c, 0x3a554);
    r[31] = 0x8003a554u;
    r[4] = r[21];
    return 0x8001032cu;

L3a554:
    r[4] = r[17] + 0xcu;
    r[5] = r[4];
    s->elapsed += cpu_native_block(p, 0x3a554, 0x3a564);
    r[31] = 0x8003a564u;
    r[6] = 0x1u;
    return 0x8001010cu;

L3a564:
    r[4] = r[17] + 0x4u;
    r[5] = r[4];
    s->elapsed += cpu_native_block(p, 0x3a564, 0x3a574);
    r[31] = 0x8003a574u;
    r[6] = 0x1u;
    return 0x8001010cu;

L3a574:
    r[3] = read_data(s, r[21] + 0x24u, 4);
    r[2] = read_data(s, r[19] + 0x28u, 4);
    r[3] = r[3] - r[2];
    r[2] = read_data(s, r[17] + 0x4u, 2);
    r[3] = (u32)((s32)r[3] >> 0x4u);
    r[2] = r[2] + r[3];
    write_data(s, r[17] + 0x4u, r[2], 2);
    r[3] = read_data(s, r[21] + 0x28u, 4);
    r[2] = read_data(s, r[19] + 0x2cu, 4);
    r[3] = r[3] - r[2];
    r[2] = read_data(s, r[17] + 0x6u, 2);
    r[3] = (u32)((s32)r[3] >> 0x4u);
    r[2] = r[2] + r[3];
    write_data(s, r[17] + 0x6u, r[2], 2);
    r[3] = read_data(s, r[21] + 0x2cu, 4);
    r[2] = read_data(s, r[19] + 0x30u, 4);
    r[3] = r[3] - r[2];
    r[2] = read_data(s, r[17] + 0x8u, 2);
    r[3] = (u32)((s32)r[3] >> 0x4u);
    r[2] = r[2] + r[3];
    write_data(s, r[17] + 0x8u, r[2], 2);
    s->elapsed += cpu_native_block(p, 0x3a574, 0x3a5d4);

L3a5d4:
    r[2] = read_data(s, r[19] + 0x8du, 1);
    r[2] = r[2] & 0x80u;
    s->elapsed += cpu_native_block(p, 0x3a5d4, 0x3a5e8);
    take = !r[2];
    if (take) goto L3a6d8;
    r[2] = read_data(s, r[19] + 0x1au, 2);
    r[2] = r[2] & 0x4u;
    s->elapsed += cpu_native_block(p, 0x3a5e8, 0x3a5fc);
    take = !r[2];
    if (take) goto L3a69c;
    r[3] = read_data(s, r[19] + 0x1cu, 4);
    s->elapsed += cpu_native_block(p, 0x3a5fc, 0x3a60c);
    take = !r[3];
    r[4] = 0u;
    if (take) goto L3a620;
    r[2] = read_data(s, r[3] + 0x38u, 1);
    s->elapsed += cpu_native_block(p, 0x3a60c, 0x3a61c);
    take = r[2] != 0;
    if (take) goto L3a620;
    r[4] = read_data(s, r[3] + 0x4u, 4);
    s->elapsed += cpu_native_block(p, 0x3a61c, 0x3a620);

L3a620:
    s->elapsed += cpu_native_block(p, 0x3a620, 0x3a62c);
    take = !r[4];
    if (take) goto L3a69c;
    s->elapsed += cpu_native_block(p, 0x3a62c, 0x3a634);
    r[31] = 0x8003a634u;
    r[4] = r[4] + 0x34u;
    return 0x8001032cu;

L3a634:
    r[2] = r[19] + 0xb0u;
    s->elapsed += cpu_native_block(p, 0x3a634, 0x3a638);

    return 0x8003a638u;

L3a668:
    r[2] = read_data(s, r[29] + 0x50u, 2);
    r[3] = read_data(s, r[17] + 0xcu, 2);
    r[2] = r[2] << 0x4u;
    r[3] = r[3] + r[2];
    write_data(s, r[17] + 0xcu, r[3], 2);
    r[2] = read_data(s, r[29] + 0x52u, 2);
    r[3] = read_data(s, r[17] + 0xeu, 2);
    r[2] = r[2] << 0x4u;
    r[3] = r[3] - r[2];
    write_data(s, r[17] + 0xeu, r[3], 2);
    r[2] = read_data(s, r[29] + 0x54u, 2);
    s->elapsed += cpu_native_block(p, 0x3a668, 0x3a69c);
    goto L3a6c8;

L3a69c:
    r[2] = read_data(s, r[19] + 0xb0u, 2);
    r[3] = read_data(s, r[17] + 0xcu, 2);
    r[2] = r[2] << 0x4u;
    r[3] = r[3] + r[2];
    write_data(s, r[17] + 0xcu, r[3], 2);
    r[2] = read_data(s, r[19] + 0xb2u, 2);
    r[3] = read_data(s, r[17] + 0xeu, 2);
    r[2] = r[2] << 0x4u;
    r[3] = r[3] + r[2];
    write_data(s, r[17] + 0xeu, r[3], 2);
    r[2] = read_data(s, r[19] + 0xb4u, 2);
    s->elapsed += cpu_native_block(p, 0x3a69c, 0x3a6c8);

L3a6c8:
    r[3] = read_data(s, r[17] + 0x10u, 2);
    r[2] = r[2] << 0x4u;
    r[3] = r[3] + r[2];
    write_data(s, r[17] + 0x10u, r[3], 2);
    s->elapsed += cpu_native_block(p, 0x3a6c8, 0x3a6d8);

L3a6d8:
    write_data(s, r[17] + 0x14u, 0u, 1);
    r[8] = read_data(s, r[29] + 0x78u, 2);
    write_data(s, r[17] + 0x18u, r[8], 2);
    r[2] = read_data(s, r[19] + 0x95u, 1);
    s->elapsed += cpu_native_block(p, 0x3a6d8, 0x3a6f8);
    take = r[2] != 0;
    if (take) goto L3a75c;
    r[2] = (u32)(s32)(s8)read_data(s, r[19] + 0x8eu, 1);
    s->elapsed += cpu_native_block(p, 0x3a6f8, 0x3a708);
    take = (s32)r[2] >= 0;
    r[2] = r[2] << 0xdu;
    if (take) goto L3a748;
    s->elapsed += cpu_native_block(p, 0x3a708, 0x3a710);
    r[31] = 0x8003a710u;
    return 0x80018208u;

L3a710:
    r[3] = (u32)(s32)(s8)read_data(s, r[19] + 0x8eu, 1);
    r[3] = 0u - r[3];
    s->elapsed += cpu_native_block(p, 0x3a710, 0x3a720);
    quotient(s, r[2], r[3]);
    s->elapsed += cpu_native_block(p, 0x3a720, 0x3a728);
    take = r[3] != 0;
    if (take) goto L3a72c;
    return 0;
    s->elapsed += cpu_native_block(p, 0x3a728, 0x3a72c);

L3a72c:
    s->elapsed += cpu_native_block(p, 0x3a72c, 0x3a730);
    wait_product(s);
    r[3] = p->cpu.hi;
    r[2] = read_data(s, r[17] + 0x18u, 2);
    r[3] = r[3] + 0x1u;
    r[3] = r[3] << 0xdu;
    r[2] = r[2] | r[3];
    s->elapsed += cpu_native_block(p, 0x3a730, 0x3a748);
    write_data(s, r[17] + 0x18u, r[2], 2);
    goto L3a880;

L3a748:
    r[9] = read_data(s, r[29] + 0x78u, 4);
    r[2] = r[9] | r[2];
    s->elapsed += cpu_native_block(p, 0x3a748, 0x3a75c);
    write_data(s, r[17] + 0x18u, r[2], 2);
    goto L3a880;

L3a75c:
    s->elapsed += cpu_native_block(p, 0x3a75c, 0x3a764);
    take = (s32)r[23] >= 0;
    r[2] = r[23] << 0x4u;
    if (take) goto L3a7b0;
    s->elapsed += cpu_native_block(p, 0x3a764, 0x3a76c);
    r[31] = 0x8003a76cu;
    return 0x80018208u;

L3a76c:
    r[4] = 0u - r[23];
    s->elapsed += cpu_native_block(p, 0x3a76c, 0x3a774);
    quotient(s, r[2], r[4]);
    s->elapsed += cpu_native_block(p, 0x3a774, 0x3a77c);
    take = r[4] != 0;
    if (take) goto L3a780;
    return 0;
    s->elapsed += cpu_native_block(p, 0x3a77c, 0x3a780);

L3a780:
    s->elapsed += cpu_native_block(p, 0x3a780, 0x3a784);
    wait_product(s);
    r[3] = p->cpu.hi;
    r[3] = r[3] << 0x1u;
    r[3] = r[3] + 0x1u;
    r[3] = r[3] & 0xffu;
    r[4] = (s32)r[3] < (s32)r[4];
    s->elapsed += cpu_native_block(p, 0x3a784, 0x3a7a0);
    take = !r[4];
    r[2] = 0x100u;
    if (take) goto L3a7a8;
    s->elapsed += cpu_native_block(p, 0x3a7a0, 0x3a7a8);
    r[3] = r[2] - r[3];
    goto L3a7ac;

L3a7a8:
    r[3] = r[3] + r[23];
    s->elapsed += cpu_native_block(p, 0x3a7a8, 0x3a7ac);

L3a7ac:
    r[2] = r[3] << 0x4u;
    s->elapsed += cpu_native_block(p, 0x3a7ac, 0x3a7b0);

L3a7b0:
    s->elapsed += cpu_native_block(p, 0x3a7b0, 0x3a7b8);
    r[31] = 0x8003a7b8u;
    write_data(s, r[17] + 0x22u, r[2], 2);
    return 0x80018208u;

L3a7b8:
    r[3] = (u32)(s32)(s8)read_data(s, r[17] + 0x1bu, 1);
    s->elapsed += cpu_native_block(p, 0x3a7b8, 0x3a7c8);
    take = !r[3];
    write_data(s, r[17] + 0x1au, r[2], 1);
    if (take) goto L3a81c;
    s->elapsed += cpu_native_block(p, 0x3a7c8, 0x3a7d0);
    take = !r[30];
    if (take) goto L3a81c;
    r[2] = read_data(s, r[19] + 0x8du, 1);
    r[2] = r[2] & 0x2u;
    s->elapsed += cpu_native_block(p, 0x3a7d0, 0x3a7e4);
    take = !r[2];
    r[2] = (u32)((s32)r[30] >> 0x1fu);
    if (take) goto L3a81c;
    r[16] = r[2] + r[30];
    s->elapsed += cpu_native_block(p, 0x3a7e4, 0x3a7f0);
    r[31] = 0x8003a7f0u;
    r[16] = r[16] ^ r[2];
    return 0x80018208u;

L3a7f0:
    r[3] = r[16] << 0x1u;
    s->elapsed += cpu_native_block(p, 0x3a7f0, 0x3a7f8);
    quotient(s, r[2], r[3]);
    s->elapsed += cpu_native_block(p, 0x3a7f8, 0x3a800);
    take = r[3] != 0;
    if (take) goto L3a804;
    return 0;
    s->elapsed += cpu_native_block(p, 0x3a800, 0x3a804);

L3a804:
    s->elapsed += cpu_native_block(p, 0x3a804, 0x3a808);
    wait_product(s);
    r[3] = p->cpu.hi;
    r[3] = r[3] - r[16];
    r[3] = r[3] + 0x2u;
    s->elapsed += cpu_native_block(p, 0x3a808, 0x3a81c);
    write_data(s, r[17] + 0x1bu, r[3], 1);
    goto L3a820;

L3a81c:
    write_data(s, r[17] + 0x1bu, r[30], 1);
    s->elapsed += cpu_native_block(p, 0x3a81c, 0x3a820);

L3a820:
    r[2] = (u32)(s32)(s8)read_data(s, r[19] + 0x8eu, 1);
    s->elapsed += cpu_native_block(p, 0x3a820, 0x3a830);
    take = (s32)r[2] >= 0;
    if (take) goto L3a868;
    s->elapsed += cpu_native_block(p, 0x3a830, 0x3a838);
    r[31] = 0x8003a838u;
    return 0x80018208u;

L3a838:
    r[3] = (u32)(s32)(s8)read_data(s, r[19] + 0x8eu, 1);
    r[3] = 0u - r[3];
    s->elapsed += cpu_native_block(p, 0x3a838, 0x3a848);
    quotient(s, r[2], r[3]);
    s->elapsed += cpu_native_block(p, 0x3a848, 0x3a850);
    take = r[3] != 0;
    if (take) goto L3a854;
    return 0;
    s->elapsed += cpu_native_block(p, 0x3a850, 0x3a854);

L3a854:
    s->elapsed += cpu_native_block(p, 0x3a854, 0x3a858);
    wait_product(s);
    r[3] = p->cpu.hi;
    r[3] = r[3] + 0x1u;
    s->elapsed += cpu_native_block(p, 0x3a858, 0x3a868);
    write_data(s, r[17] + 0x1cu, r[3], 2);
    goto L3a86c;

L3a868:
    write_data(s, r[17] + 0x1cu, r[2], 2);
    s->elapsed += cpu_native_block(p, 0x3a868, 0x3a86c);

L3a86c:
    r[2] = read_data(s, r[17] + 0x1cu, 2);
    r[8] = read_data(s, r[29] + 0x70u, 1);
    r[2] = r[2] << 0x8u;
    write_data(s, r[17] + 0x21u, r[8], 1);
    write_data(s, r[17] + 0x1cu, r[2], 2);
    s->elapsed += cpu_native_block(p, 0x3a86c, 0x3a880);

L3a880:
    r[4] = r[19];
    s->elapsed += cpu_native_block(p, 0x3a880, 0x3a88c);
    r[31] = 0x8003a88cu;
    r[5] = r[17];
    return 0x80039bd4u;

L3a88c:
    r[2] = (u32)(s32)(s16)read_data(s, r[19] + 0x88u, 2);
    r[22] = r[22] + 0x1u;
    r[2] = (s32)r[22] < (s32)r[2];
    s->elapsed += cpu_native_block(p, 0x3a88c, 0x3a8a0);
    take = r[2] != 0;
    r[20] = r[20] + 0x24u;
    if (take) return 0x8003a034u;

L3a8a0:
    r[31] = read_data(s, r[29] + 0xa4u, 4);
    r[30] = read_data(s, r[29] + 0xa0u, 4);
    r[23] = read_data(s, r[29] + 0x9cu, 4);
    r[22] = read_data(s, r[29] + 0x98u, 4);
    r[21] = read_data(s, r[29] + 0x94u, 4);
    r[20] = read_data(s, r[29] + 0x90u, 4);
    r[19] = read_data(s, r[29] + 0x8cu, 4);
    r[18] = read_data(s, r[29] + 0x88u, 4);
    r[17] = read_data(s, r[29] + 0x84u, 4);
    r[16] = read_data(s, r[29] + 0x80u, 4);
    r[29] = r[29] + 0xa8u;
    s->elapsed += cpu_native_block(p, 0x3a8a0, 0x3a8d4);
    return r[31];
}

static bool object_effects(psx *p, u64 *cycles)
{
    return run_path(p, cycles, object_effects_path);
}

static u32 subdivide_face_path(geometry_path *s)
{
    psx *p = s->p;
    u32 *r = p->cpu.r;
    bool take;
    switch (p->cpu.pc) {
    case 0x80062970u: goto L62970;
    case 0x80062bd4u: goto L62bd4;
    case 0x80062be8u: goto L62be8;
    case 0x80062c00u: goto L62c00;
    case 0x80062c1cu: goto L62c1c;
    case 0x80062c38u: goto L62c38;
    case 0x80062c88u: goto L62c88;
    case 0x80062cccu: goto L62ccc;
    case 0x80062d10u: goto L62d10;
    case 0x80062d54u: goto L62d54;
    case 0x80062db0u: goto L62db0;
    case 0x80062db8u: goto L62db8;
    case 0x80062dc0u: goto L62dc0;
    default: return 0;
    }

L62970:
    r[8] = (u32)(s32)(s16)read_data(s, r[4] + 0xeu, 2);
    r[29] = r[29] - 128u;
    write_data(s, r[29] + 0x78u, r[16], 4);
    r[9] = (u32)(s32)(s16)read_data(s, r[5] + 0xeu, 2);
    write_data(s, r[29] + 0x7cu, r[31], 4);
    r[10] = (u32)(s32)(s16)read_data(s, r[6] + 0xeu, 2);
    r[2] = r[8] & r[9];
    r[11] = (u32)(s32)(s16)read_data(s, r[7] + 0xeu, 2);
    r[2] = r[2] & r[10];
    r[2] = r[2] & r[11];
    r[2] = r[2] & 0xf00u;
    s->elapsed += cpu_native_block(p, 0x62970, 0x629a4);
    take = r[2] != 0;
    r[2] = r[8] | r[9];
    if (take) goto L62dc8;
    r[2] = r[2] | r[10];
    r[2] = r[2] | r[11];
    r[3] = r[2] & 0x3eu;
    s->elapsed += cpu_native_block(p, 0x629a4, 0x629b8);
    take = !r[3];
    r[3] = r[2] & 0x20u;
    if (take) goto L62d5c;
    r[15] = read_data(s, r[29] + 0x90u, 4);
    s->elapsed += cpu_native_block(p, 0x629b8, 0x629c4);
    take = !r[3];
    r[3] = r[2] & 0x1fu;
    if (take) goto L629d4;
    s->elapsed += cpu_native_block(p, 0x629c4, 0x629cc);
    take = !r[3];
    if (take) goto L62dc8;
    s->elapsed += cpu_native_block(p, 0x629cc, 0x629d4);
    take = !r[15];
    if (take) goto L62dc8;

L629d4:
    s->elapsed += cpu_native_block(p, 0x629d4, 0x629dc);
    take = !r[15];
    r[3] = r[2] & 0x20u;
    if (take) goto L62d5c;
    s->elapsed += cpu_native_block(p, 0x629dc, 0x629e4);
    take = r[3] != 0;
    r[14] = 0x7f7f0000u;
    if (take) goto L629f8;
    r[8] = 0x1u;
    r[8] = r[8] << (r[15] & 31);
    r[3] = r[2] & r[8];
    s->elapsed += cpu_native_block(p, 0x629e4, 0x629f8);
    take = !r[3];
    if (take) goto L62d5c;

L629f8:
    r[8] = read_data(s, r[4] + 0x10u, 4);
    write_data(s, r[29] + 0x80u, r[4], 4);
    write_data(s, r[29] + 0x84u, r[5], 4);
    write_data(s, r[29] + 0x88u, r[6], 4);
    r[9] = read_data(s, r[5] + 0x10u, 4);
    write_data(s, r[29] + 0x8cu, r[7], 4);
    r[14] = r[14] | 0x7f7fu;
    r[8] = r[8] >> 0x1u;
    r[10] = read_data(s, r[6] + 0x10u, 4);
    r[8] = r[8] & r[14];
    r[9] = r[9] >> 0x1u;
    r[9] = r[9] & r[14];
    r[11] = read_data(s, r[7] + 0x10u, 4);
    r[12] = checked_sum(s, r[8], r[9]);
    r[10] = r[10] >> 0x1u;
    r[10] = r[10] & r[14];
    r[11] = r[11] >> 0x1u;
    r[11] = r[11] & r[14];
    r[3] = checked_sum(s, r[11], r[8]);
    r[8] = read_data(s, r[4] + 0x6u, 2);
    r[13] = checked_sum(s, r[9], r[10]);
    r[2] = checked_sum(s, r[10], r[11]);
    write_data(s, r[29] + 0x24u, r[12], 4);
    r[9] = read_data(s, r[5] + 0x6u, 2);
    write_data(s, r[29] + 0x38u, r[13], 4);
    write_data(s, r[29] + 0x4cu, r[2], 4);
    write_data(s, r[29] + 0x60u, r[3], 4);
    r[12] = r[12] >> 0x1u;
    r[10] = read_data(s, r[6] + 0x6u, 2);
    r[2] = r[2] >> 0x1u;
    r[12] = r[12] & r[14];
    r[2] = r[2] & r[14];
    r[12] = checked_sum(s, r[12], r[2]);
    r[11] = read_data(s, r[7] + 0x6u, 2);
    write_data(s, r[29] + 0x74u, r[12], 4);
    r[8] = r[8] >> 0x1u;
    r[9] = r[9] >> 0x1u;
    r[10] = r[10] >> 0x1u;
    r[11] = r[11] >> 0x1u;
    r[8] = r[8] & r[14];
    r[9] = r[9] & r[14];
    r[10] = r[10] & r[14];
    r[11] = r[11] & r[14];
    r[3] = checked_sum(s, r[11], r[8]);
    r[12] = checked_sum(s, r[8], r[9]);
    r[8] = (u32)(s32)(s16)read_data(s, r[4] + 0x4u, 2);
    r[13] = checked_sum(s, r[9], r[10]);
    r[2] = checked_sum(s, r[10], r[11]);
    write_data(s, r[29] + 0x1au, r[12], 2);
    r[9] = (u32)(s32)(s16)read_data(s, r[5] + 0x4u, 2);
    write_data(s, r[29] + 0x2eu, r[13], 2);
    write_data(s, r[29] + 0x42u, r[2], 2);
    write_data(s, r[29] + 0x56u, r[3], 2);
    r[12] = r[12] >> 0x1u;
    r[10] = (u32)(s32)(s16)read_data(s, r[6] + 0x4u, 2);
    r[2] = r[2] >> 0x1u;
    r[12] = r[12] & r[14];
    r[2] = r[2] & r[14];
    r[12] = checked_sum(s, r[12], r[2]);
    r[11] = (u32)(s32)(s16)read_data(s, r[7] + 0x4u, 2);
    write_data(s, r[29] + 0x6au, r[12], 2);
    r[3] = checked_sum(s, r[11], r[8]);
    r[12] = checked_sum(s, r[8], r[9]);
    r[8] = (u32)(s32)(s16)read_data(s, r[4], 2);
    r[13] = checked_sum(s, r[9], r[10]);
    r[2] = checked_sum(s, r[10], r[11]);
    r[12] = (u32)((s32)r[12] >> 0x1u);
    r[9] = (u32)(s32)(s16)read_data(s, r[5], 2);
    r[13] = (u32)((s32)r[13] >> 0x1u);
    r[2] = (u32)((s32)r[2] >> 0x1u);
    r[3] = (u32)((s32)r[3] >> 0x1u);
    write_data(s, r[29] + 0x18u, r[12], 2);
    r[10] = (u32)(s32)(s16)read_data(s, r[6], 2);
    write_data(s, r[29] + 0x2cu, r[13], 2);
    write_data(s, r[29] + 0x40u, r[2], 2);
    write_data(s, r[29] + 0x54u, r[3], 2);
    r[12] = checked_sum(s, r[2], r[12]);
    r[11] = (u32)(s32)(s16)read_data(s, r[7], 2);
    r[12] = (u32)((s32)r[12] >> 0x1u);
    write_data(s, r[29] + 0x68u, r[12], 2);
    r[3] = checked_sum(s, r[11], r[8]);
    r[12] = checked_sum(s, r[8], r[9]);
    r[8] = (u32)(s32)(s16)read_data(s, r[4] + 0x2u, 2);
    r[13] = checked_sum(s, r[9], r[10]);
    r[2] = checked_sum(s, r[10], r[11]);
    r[12] = (u32)((s32)r[12] >> 0x1u);
    r[9] = (u32)(s32)(s16)read_data(s, r[5] + 0x2u, 2);
    r[13] = (u32)((s32)r[13] >> 0x1u);
    r[2] = (u32)((s32)r[2] >> 0x1u);
    r[3] = (u32)((s32)r[3] >> 0x1u);
    write_data(s, r[29] + 0x14u, r[12], 2);
    r[10] = (u32)(s32)(s16)read_data(s, r[6] + 0x2u, 2);
    write_data(s, r[29] + 0x28u, r[13], 2);
    write_data(s, r[29] + 0x3cu, r[2], 2);
    write_data(s, r[29] + 0x50u, r[3], 2);
    r[12] = checked_sum(s, r[2], r[12]);
    r[11] = (u32)(s32)(s16)read_data(s, r[7] + 0x2u, 2);
    r[12] = (u32)((s32)r[12] >> 0x1u);
    write_data(s, r[29] + 0x64u, r[12], 2);
    r[3] = checked_sum(s, r[11], r[8]);
    r[12] = checked_sum(s, r[8], r[9]);
    r[13] = checked_sum(s, r[9], r[10]);
    r[2] = checked_sum(s, r[10], r[11]);
    r[12] = (u32)((s32)r[12] >> 0x1u);
    r[13] = (u32)((s32)r[13] >> 0x1u);
    r[2] = (u32)((s32)r[2] >> 0x1u);
    r[3] = (u32)((s32)r[3] >> 0x1u);
    write_data(s, r[29] + 0x16u, r[12], 2);
    write_data(s, r[29] + 0x2au, r[13], 2);
    write_data(s, r[29] + 0x3eu, r[2], 2);
    write_data(s, r[29] + 0x52u, r[3], 2);
    r[12] = checked_sum(s, r[2], r[12]);
    r[12] = (u32)((s32)r[12] >> 0x1u);
    write_data(s, r[29] + 0x66u, r[12], 2);
    r[15] = checked_sum(s, r[15], 0xffffffffu);
    write_data(s, r[29] + 0x10u, r[15], 4);
    r[4] = checked_sum(s, r[29], 0x14u);
    s->elapsed += cpu_native_block(p, 0x629f8, 0x62bd4);
    r[31] = 0x80062bd4u;
    r[5] = 0x5u;
    return 0x800626b8u;

L62bd4:
    r[4] = read_data(s, r[29] + 0x80u, 4);
    r[5] = checked_sum(s, r[29], 0x14u);
    r[6] = checked_sum(s, r[29], 0x64u);
    s->elapsed += cpu_native_block(p, 0x62bd4, 0x62be8);
    r[31] = 0x80062be8u;
    r[7] = checked_sum(s, r[29], 0x50u);
    return 0x80062970u;

L62be8:
    r[16] = r[2];
    r[4] = checked_sum(s, r[29], 0x14u);
    r[5] = read_data(s, r[29] + 0x84u, 4);
    r[6] = checked_sum(s, r[29], 0x28u);
    s->elapsed += cpu_native_block(p, 0x62be8, 0x62c00);
    r[31] = 0x80062c00u;
    r[7] = checked_sum(s, r[29], 0x64u);
    return 0x80062970u;

L62c00:
    r[2] = r[2] << 0x1u;
    r[16] = r[16] | r[2];
    r[4] = checked_sum(s, r[29], 0x64u);
    r[5] = checked_sum(s, r[29], 0x28u);
    r[6] = read_data(s, r[29] + 0x88u, 4);
    s->elapsed += cpu_native_block(p, 0x62c00, 0x62c1c);
    r[31] = 0x80062c1cu;
    r[7] = checked_sum(s, r[29], 0x3cu);
    return 0x80062970u;

L62c1c:
    r[2] = r[2] << 0x2u;
    r[16] = r[16] | r[2];
    r[4] = checked_sum(s, r[29], 0x50u);
    r[5] = checked_sum(s, r[29], 0x64u);
    r[7] = read_data(s, r[29] + 0x8cu, 4);
    s->elapsed += cpu_native_block(p, 0x62c1c, 0x62c38);
    r[31] = 0x80062c38u;
    r[6] = checked_sum(s, r[29], 0x3cu);
    return 0x80062970u;

L62c38:
    r[2] = r[2] << 0x3u;
    r[16] = r[16] | r[2];
    s->elapsed += cpu_native_block(p, 0x62c38, 0x62c48);
    take = !r[16];
    r[8] = r[16] & 0x3u;
    if (take) goto L62dc8;
    s->elapsed += cpu_native_block(p, 0x62c48, 0x62c50);
    take = !r[8];
    r[4] = read_data(s, r[29] + 0x80u, 4);
    if (take) goto L62c88;
    r[6] = read_data(s, r[29] + 0x84u, 4);
    r[8] = read_data(s, r[4] + 0xeu, 2);
    r[9] = read_data(s, r[6] + 0xeu, 2);
    r[10] = read_data(s, r[29] + 0x22u, 2);
    r[8] = r[8] | r[9];
    r[8] = r[8] | r[10];
    r[9] = r[8] & 0x22u;
    s->elapsed += cpu_native_block(p, 0x62c50, 0x62c74);
    take = r[9] != 0;
    r[9] = r[8] & 0xc0u;
    if (take) goto L62c88;
    r[10] = 0xc0u;
    s->elapsed += cpu_native_block(p, 0x62c74, 0x62c80);
    take = r[9] != r[10];
    r[7] = r[6];
    if (take) goto L62c88;
    s->elapsed += cpu_native_block(p, 0x62c80, 0x62c88);
    r[31] = 0x80062c88u;
    r[5] = checked_sum(s, r[29], 0x14u);
    return 0x80062888u;

L62c88:
    r[8] = r[16] & 0x6u;
    s->elapsed += cpu_native_block(p, 0x62c88, 0x62c94);
    take = !r[8];
    r[4] = read_data(s, r[29] + 0x84u, 4);
    if (take) goto L62ccc;
    r[6] = read_data(s, r[29] + 0x88u, 4);
    r[8] = read_data(s, r[4] + 0xeu, 2);
    r[9] = read_data(s, r[6] + 0xeu, 2);
    r[10] = read_data(s, r[29] + 0x36u, 2);
    r[8] = r[8] | r[9];
    r[8] = r[8] | r[10];
    r[9] = r[8] & 0x22u;
    s->elapsed += cpu_native_block(p, 0x62c94, 0x62cb8);
    take = r[9] != 0;
    r[9] = r[8] & 0xc0u;
    if (take) goto L62ccc;
    r[10] = 0xc0u;
    s->elapsed += cpu_native_block(p, 0x62cb8, 0x62cc4);
    take = r[9] != r[10];
    r[7] = r[6];
    if (take) goto L62ccc;
    s->elapsed += cpu_native_block(p, 0x62cc4, 0x62ccc);
    r[31] = 0x80062cccu;
    r[5] = checked_sum(s, r[29], 0x28u);
    return 0x80062888u;

L62ccc:
    r[8] = r[16] & 0xcu;
    s->elapsed += cpu_native_block(p, 0x62ccc, 0x62cd8);
    take = !r[8];
    r[4] = read_data(s, r[29] + 0x88u, 4);
    if (take) goto L62d10;
    r[6] = read_data(s, r[29] + 0x8cu, 4);
    r[8] = read_data(s, r[4] + 0xeu, 2);
    r[9] = read_data(s, r[6] + 0xeu, 2);
    r[10] = read_data(s, r[29] + 0x4au, 2);
    r[8] = r[8] | r[9];
    r[8] = r[8] | r[10];
    r[9] = r[8] & 0x22u;
    s->elapsed += cpu_native_block(p, 0x62cd8, 0x62cfc);
    take = r[9] != 0;
    r[9] = r[8] & 0xc0u;
    if (take) goto L62d10;
    r[10] = 0xc0u;
    s->elapsed += cpu_native_block(p, 0x62cfc, 0x62d08);
    take = r[9] != r[10];
    r[7] = r[6];
    if (take) goto L62d10;
    s->elapsed += cpu_native_block(p, 0x62d08, 0x62d10);
    r[31] = 0x80062d10u;
    r[5] = checked_sum(s, r[29], 0x3cu);
    return 0x80062888u;

L62d10:
    r[8] = r[16] & 0x9u;
    s->elapsed += cpu_native_block(p, 0x62d10, 0x62d1c);
    take = !r[8];
    r[4] = read_data(s, r[29] + 0x8cu, 4);
    if (take) goto L62dc8;
    r[6] = read_data(s, r[29] + 0x80u, 4);
    r[8] = read_data(s, r[4] + 0xeu, 2);
    r[9] = read_data(s, r[6] + 0xeu, 2);
    r[10] = read_data(s, r[29] + 0x5eu, 2);
    r[8] = r[8] | r[9];
    r[8] = r[8] | r[10];
    r[9] = r[8] & 0x22u;
    s->elapsed += cpu_native_block(p, 0x62d1c, 0x62d40);
    take = r[9] != 0;
    r[9] = r[8] & 0xc0u;
    if (take) goto L62dc8;
    r[10] = 0xc0u;
    s->elapsed += cpu_native_block(p, 0x62d40, 0x62d4c);
    take = r[9] != r[10];
    r[7] = r[6];
    if (take) goto L62dc8;
    s->elapsed += cpu_native_block(p, 0x62d4c, 0x62d54);
    r[31] = 0x80062d54u;
    r[5] = checked_sum(s, r[29], 0x50u);
    return 0x80062888u;

L62d54:
    s->elapsed += cpu_native_block(p, 0x62d54, 0x62d5c);
    take = (s32)0u >= 0;
    r[4] = 0x0u;
    if (take) goto L62dcc;

L62d5c:
    return 0x80062d5cu;

L62db0:
    s->elapsed += cpu_native_block(p, 0x62db0, 0x62db8);
    take = (s32)r[2] >= 0;
    if (take) goto L62dc8;

L62db8:
    s->elapsed += cpu_native_block(p, 0x62db8, 0x62dc0);
    r[31] = 0x80062dc0u;
    return 0x80062888u;

L62dc0:
    s->elapsed += cpu_native_block(p, 0x62dc0, 0x62dc8);
    take = (s32)0u >= 0;
    r[4] = 0x1u;
    if (take) goto L62dcc;

L62dc8:
    r[4] = 0x0u;
    s->elapsed += cpu_native_block(p, 0x62dc8, 0x62dcc);

L62dcc:
    r[16] = read_data(s, r[29] + 0x78u, 4);
    r[31] = read_data(s, r[29] + 0x7cu, 4);
    r[29] = r[29] + 0x80u;
    s->elapsed += cpu_native_block(p, 0x62dcc, 0x62de0);
    r[2] = r[4];
    return r[31];
}

static bool subdivide_face(psx *p, u64 *cycles)
{
    return run_path(p, cycles, subdivide_face_path);
}

static u32 sector_faces_path(geometry_path *s)
{
    psx *p = s->p;
    u32 *r = p->cpu.r;
    bool take;
    switch (p->cpu.pc) {
    case 0x80062de0u: goto L62de0;
    case 0x80062e74u: goto L62e74;
    case 0x80062fdcu: goto L62fdc;
    case 0x800630a0u: goto L630a0;
    case 0x800630a8u: goto L630a8;
    case 0x80063230u: goto L63230;
    default: return 0;
    }

L62de0:
    r[9] = 0x800b0000u;
    r[9] = read_data(s, r[9] - 0xa10u, 4);
    r[29] = r[29] - 60u;
    write_data(s, r[29] + 0x38u, r[31], 4);
    write_data(s, r[29] + 0x34u, r[23], 4);
    r[23] = 0x800b0000u;
    r[23] = read_data(s, r[23] - 0xa18u, 4);
    write_data(s, r[29] + 0x30u, r[22], 4);
    write_data(s, r[29] + 0x2cu, r[21], 4);
    write_data(s, r[29] + 0x28u, r[20], 4);
    r[10] = read_data(s, r[28] + 0x7f4u, 4);
    write_data(s, r[29] + 0x24u, r[19], 4);
    write_data(s, r[29] + 0x20u, r[18], 4);
    write_data(s, r[29] + 0x1cu, r[17], 4);
    r[20] = read_data(s, r[28] + 0x824u, 4);
    write_data(s, r[29] + 0x18u, r[16], 4);
    write_data(s, r[29] + 0x14u, r[30], 4);
    r[30] = 0x1f800000u;
    r[16] = read_data(s, r[10], 4);
    write_data(s, r[30] + 0x14u, r[23], 4);
    write_data(s, r[30] + 0x18u, r[9], 4);
    write_data(s, r[30] + 0x10u, r[7], 1);
    r[15] = 0x4u;
    r[8] = read_data(s, r[4] + 0x22u, 1);
    r[6] = r[6] << 0x2u;
    r[6] = r[10] + r[6];
    r[21] = r[5];
    r[22] = r[7];
    write_data(s, r[29] + 0x10u, r[15], 4);
    r[17] = read_data(s, r[4] + 0x4u, 4);
    r[2] = r[8] << 0x2u;
    r[2] = checked_sum(s, r[2], r[8]);
    r[2] = r[2] << 0x1u;
    r[18] = r[17] + r[2];
    s->elapsed += cpu_native_block(p, 0x62de0, 0x62e70);
    take = r[18] == r[17];
    r[19] = read_data(s, r[6] + 0x4u, 4);
    if (take) goto L6323c;
    r[8] = read_data(s, r[17], 2);
    s->elapsed += cpu_native_block(p, 0x62e70, 0x62e74);

L62e74:
    r[10] = read_data(s, r[17] + 0x2u, 2);
    r[9] = r[8] & 0xffu;
    r[2] = r[9] << 0x2u;
    r[2] = checked_sum(s, r[2], r[9]);
    r[2] = r[2] << 0x2u;
    r[4] = checked_sum(s, r[20], r[2]);
    r[12] = (u32)(s32)(s16)read_data(s, r[4] + 0xeu, 2);
    r[9] = r[8] >> 0x8u;
    r[2] = r[9] << 0x2u;
    r[2] = checked_sum(s, r[2], r[9]);
    r[2] = r[2] << 0x2u;
    r[5] = checked_sum(s, r[20], r[2]);
    r[13] = (u32)(s32)(s16)read_data(s, r[5] + 0xeu, 2);
    r[9] = r[10] & 0xffu;
    r[2] = r[9] << 0x2u;
    r[2] = checked_sum(s, r[2], r[9]);
    r[2] = r[2] << 0x2u;
    r[6] = checked_sum(s, r[20], r[2]);
    r[14] = (u32)(s32)(s16)read_data(s, r[6] + 0xeu, 2);
    r[9] = r[10] >> 0x8u;
    r[2] = r[9] << 0x2u;
    r[2] = checked_sum(s, r[2], r[9]);
    r[2] = r[2] << 0x2u;
    r[7] = checked_sum(s, r[20], r[2]);
    r[15] = (u32)(s32)(s16)read_data(s, r[7] + 0xeu, 2);
    r[2] = r[12] | r[13];
    r[2] = r[2] | r[14];
    r[11] = read_data(s, r[17] + 0x8u, 2);
    s->elapsed += cpu_native_block(p, 0x62e74, 0x62eec);
    take = !r[21];
    r[2] = r[2] | r[15];
    if (take) goto L62fe4;
    r[3] = r[2] & 0x3eu;
    s->elapsed += cpu_native_block(p, 0x62eec, 0x62ef8);
    take = !r[3];
    r[3] = r[2] & 0x1fu;
    if (take) goto L62fe4;
    s->elapsed += cpu_native_block(p, 0x62ef8, 0x62f00);
    take = !r[3];
    r[3] = r[12] & r[13];
    if (take) goto L63230;
    r[3] = r[3] & r[14];
    r[3] = r[3] & r[15];
    r[3] = r[3] & 0xf00u;
    s->elapsed += cpu_native_block(p, 0x62f00, 0x62f14);
    take = r[3] != 0;
    r[12] = r[11] & 0x7ffu;
    if (take) goto L63230;
    r[13] = r[12] << 0x1u;
    r[13] = r[13] + r[12];
    r[13] = r[13] << 0x2u;
    r[14] = checked_sum(s, r[19], r[13]);
    r[2] = read_data(s, r[14], 4);
    r[8] = r[11] >> 0x7u;
    r[8] = r[8] & 0x40u;
    r[8] = ~(0u | r[8]);
    write_data(s, r[30] + 0x11u, r[8], 1);
    r[3] = read_data(s, r[14] + 0x4u, 4);
    r[9] = r[2] & 0xffffu;
    r[2] = r[2] >> 0x10u;
    r[8] = r[11] & 0x8000u;
    r[2] = r[2] | r[8];
    r[12] = read_data(s, r[14] + 0x8u, 4);
    r[10] = r[3] & 0xffffu;
    r[3] = r[3] - r[10];
    r[2] = r[2] | r[3];
    write_data(s, r[30] + 0xcu, r[2], 4);
    r[2] = read_data(s, r[17] + 0x4u, 2);
    write_data(s, r[4] + 0x6u, r[9], 2);
    write_data(s, r[5] + 0x6u, r[10], 2);
    r[14] = r[12] & 0xffffu;
    write_data(s, r[6] + 0x6u, r[14], 2);
    r[3] = read_data(s, r[17] + 0x6u, 2);
    r[2] = r[2] << 0x2u;
    r[9] = r[2] & 0x3fcu;
    r[9] = checked_sum(s, r[16], r[9]);
    r[8] = read_data(s, r[9], 4);
    r[2] = r[2] >> 0xau;
    r[2] = r[2] << 0x2u;
    r[9] = checked_sum(s, r[16], r[2]);
    r[2] = read_data(s, r[9], 4);
    write_data(s, r[4] + 0x10u, r[8], 4);
    r[3] = r[3] << 0x2u;
    r[9] = r[3] & 0x3fcu;
    r[9] = checked_sum(s, r[16], r[9]);
    r[10] = read_data(s, r[9], 4);
    write_data(s, r[5] + 0x10u, r[2], 4);
    s->elapsed += cpu_native_block(p, 0x62f14, 0x62fb8);
    take = r[6] == r[7];
    write_data(s, r[6] + 0x10u, r[10], 4);
    if (take) goto L62fd4;
    r[3] = r[3] >> 0xau;
    r[3] = r[3] << 0x2u;
    r[3] = checked_sum(s, r[16], r[3]);
    r[3] = read_data(s, r[3], 4);
    r[12] = r[12] >> 0x10u;
    write_data(s, r[7] + 0x6u, r[12], 2);
    write_data(s, r[7] + 0x10u, r[3], 4);
    s->elapsed += cpu_native_block(p, 0x62fb8, 0x62fd4);

L62fd4:
    s->elapsed += cpu_native_block(p, 0x62fd4, 0x62fdc);
    r[31] = 0x80062fdcu;
    return 0x80062970u;

L62fdc:
    s->elapsed += cpu_native_block(p, 0x62fdc, 0x62fe4);
    take = (s32)0u >= 0;
    if (take) goto L63230;

L62fe4:
    r[3] = r[2] & 0x20u;
    s->elapsed += cpu_native_block(p, 0x62fe4, 0x62ff0);
    take = r[3] != 0;
    r[3] = r[2] & 0xc0u;
    if (take) goto L63230;
    s->elapsed += cpu_native_block(p, 0x62ff0, 0x62ff8);
    take = r[21] != 0;
    r[3] = checked_sum(s, r[3], 0xffffff40u);
    if (take) goto L63004;
    s->elapsed += cpu_native_block(p, 0x62ff8, 0x63000);
    take = r[3] != 0;
    if (take) goto L63230;
    s->elapsed += cpu_native_block(p, 0x63000, 0x63008);
    r[3] = r[12] & r[13];
    goto L63018;

L63004:
    s->elapsed += cpu_native_block(p, 0x63004, 0x63008);
    r[3] = r[12] & r[13];
    r[3] = r[3] & r[14];
    r[3] = r[3] & r[15];
    r[3] = r[3] & 0xf00u;
    s->elapsed += cpu_native_block(p, 0x63008, 0x63018);
    if (r[3]) {
        s->elapsed += cpu_native_block(p, 0x63018, 0x6301c);
        r[12] = read_data(s, r[4] + 8, 4);
        goto L63230;
    }
L63018:
    s->elapsed += cpu_native_block(p, 0x63018, 0x6301c);
    r[12] = read_data(s, r[4] + 8, 4);
    r[8] = r[11] >> 0x7u;
    r[8] = r[8] & 0x40u;
    r[8] = r[8] ^ 0xffu;
    r[9] = r[11] & 0x7ffu;
    p->cpu.pend_val = read_data(s, r[5] + 8, 4);
    p->cpu.pend_reg = 13;
    s->elapsed += cpu_native_block(p, 0x6301c, 0x63030);

    return 0x80063030u;

L630a0:
    s->elapsed += cpu_native_block(p, 0x630a0, 0x630a8);
    take = (s32)r[2] >= 0;
    if (take) goto L63230;

L630a8:
    r[8] = checked_sum(s, r[8], r[9]);
    r[2] = (u32)(s32)(s16)read_data(s, r[6] + 0xcu, 2);
    r[8] = checked_sum(s, r[8], r[31]);
    r[9] = (u32)(s32)(s16)read_data(s, r[7] + 0xcu, 2);
    r[8] = checked_sum(s, r[8], r[2]);
    r[8] = checked_sum(s, r[8], r[9]);
    r[8] = r[8] >> 0x2u;
    s->elapsed += cpu_native_block(p, 0x630a8, 0x630cc);
    take = !r[3];
    r[31] = read_data(s, r[30] + 0x18u, 4);
    if (take) goto L6315c;
    s->elapsed += cpu_native_block(p, 0x630cc, 0x630d4);
    take = r[6] == r[7];
    r[9] = 0x24000000u;
    if (take) goto L630f0;
    r[9] = 0x2c000000u;
    r[31] = checked_sum(s, r[31], 0xffffffd8u);
    r[3] = r[31] < r[23];
    s->elapsed += cpu_native_block(p, 0x630d4, 0x630e8);
    take = r[3] != 0;
    r[3] = 0x9000000u;
    if (take) goto L6323c;
    s->elapsed += cpu_native_block(p, 0x630e8, 0x630f0);
    take = (s32)0u >= 0;
    write_data(s, r[31] + 0x20u, r[10], 4);
    if (take) goto L63100;

L630f0:
    r[31] = checked_sum(s, r[31], 0xffffffe0u);
    r[3] = r[31] < r[23];
    s->elapsed += cpu_native_block(p, 0x630f0, 0x63100);
    take = r[3] != 0;
    r[3] = 0x7000000u;
    if (take) goto L6323c;

L63100:
    r[2] = read_data(s, r[14], 4);
    r[8] = r[8] | r[3];
    write_data(s, r[31], r[8], 4);
    write_data(s, r[31] + 0x8u, r[12], 4);
    r[10] = read_data(s, r[14] + 0x8u, 4);
    write_data(s, r[31] + 0x10u, r[13], 4);
    write_data(s, r[31] + 0x18u, r[15], 4);
    write_data(s, r[31] + 0xcu, r[2], 4);
    r[3] = read_data(s, r[14] + 0x4u, 4);
    r[8] = r[10] >> 0x10u;
    write_data(s, r[31] + 0x1cu, r[8], 2);
    r[8] = read_data(s, r[17] + 0x4u, 1);
    write_data(s, r[31] + 0x14u, r[3], 4);
    r[8] = r[8] << 0x2u;
    r[8] = checked_sum(s, r[16], r[8]);
    r[8] = read_data(s, r[8], 4);
    r[9] = r[9] | r[11];
    r[8] = r[9] | r[8];
    write_data(s, r[31] + 0x4u, r[8], 4);
    s->elapsed += cpu_native_block(p, 0x63100, 0x63154);
    take = r[6] == r[7];
    r[10] = r[10] & 0xffffu;
    if (take) goto L6322c;
    s->elapsed += cpu_native_block(p, 0x63154, 0x6315c);
    take = (s32)0u >= 0;
    write_data(s, r[31] + 0x24u, r[10], 2);
    if (take) goto L6322c;

L6315c:
    s->elapsed += cpu_native_block(p, 0x6315c, 0x63164);
    take = r[6] == r[7];
    r[9] = 0x34000000u;
    if (take) goto L63180;
    r[9] = 0x3c000000u;
    r[31] = checked_sum(s, r[31], 0xffffffccu);
    r[3] = r[31] < r[23];
    s->elapsed += cpu_native_block(p, 0x63164, 0x63178);
    take = r[3] != 0;
    r[3] = 0xc000000u;
    if (take) goto L6323c;
    s->elapsed += cpu_native_block(p, 0x63178, 0x63180);
    take = (s32)0u >= 0;
    write_data(s, r[31] + 0x2cu, r[10], 4);
    if (take) goto L63190;

L63180:
    r[31] = checked_sum(s, r[31], 0xffffffd8u);
    r[3] = r[31] < r[23];
    s->elapsed += cpu_native_block(p, 0x63180, 0x63190);
    take = r[3] != 0;
    r[3] = 0x9000000u;
    if (take) goto L6323c;

L63190:
    r[2] = read_data(s, r[14], 4);
    r[8] = r[8] | r[3];
    write_data(s, r[31], r[8], 4);
    write_data(s, r[31] + 0x8u, r[12], 4);
    r[10] = read_data(s, r[14] + 0x8u, 4);
    write_data(s, r[31] + 0x14u, r[13], 4);
    write_data(s, r[31] + 0x20u, r[15], 4);
    write_data(s, r[31] + 0xcu, r[2], 4);
    r[3] = read_data(s, r[14] + 0x4u, 4);
    r[8] = r[10] >> 0x10u;
    write_data(s, r[31] + 0x24u, r[8], 2);
    r[9] = r[9] | r[11];
    r[8] = read_data(s, r[17] + 0x4u, 2);
    write_data(s, r[31] + 0x18u, r[3], 4);
    r[11] = r[8] << 0x2u;
    r[11] = r[11] & 0x3fcu;
    r[11] = checked_sum(s, r[16], r[11]);
    r[11] = read_data(s, r[11], 4);
    r[12] = r[8] & 0xff00u;
    r[12] = r[12] >> 0x6u;
    r[12] = checked_sum(s, r[16], r[12]);
    r[12] = read_data(s, r[12], 4);
    r[11] = r[11] | r[9];
    write_data(s, r[31] + 0x4u, r[11], 4);
    r[8] = read_data(s, r[17] + 0x6u, 2);
    write_data(s, r[31] + 0x10u, r[12], 4);
    r[11] = r[8] >> 0x8u;
    r[11] = r[11] << 0x2u;
    r[11] = checked_sum(s, r[16], r[11]);
    r[11] = read_data(s, r[11], 4);
    s->elapsed += cpu_native_block(p, 0x63190, 0x63210);
    take = r[6] == r[7];
    write_data(s, r[31] + 0x1cu, r[11], 4);
    if (take) goto L6322c;
    r[11] = r[8] << 0x2u;
    r[11] = r[11] & 0x3fcu;
    r[11] = checked_sum(s, r[16], r[11]);
    r[11] = read_data(s, r[11], 4);
    r[10] = r[10] & 0xffffu;
    write_data(s, r[31] + 0x30u, r[10], 2);
    write_data(s, r[31] + 0x28u, r[11], 4);
    s->elapsed += cpu_native_block(p, 0x63210, 0x6322c);

L6322c:
    write_data(s, r[30] + 0x18u, r[31], 4);
    s->elapsed += cpu_native_block(p, 0x6322c, 0x63230);

L63230:
    r[17] = checked_sum(s, r[17], 0xau);
    s->elapsed += cpu_native_block(p, 0x63230, 0x6323c);
    take = r[18] != r[17];
    u32 previous_t0 = r[8];
    r[8] = read_data(s, r[17], 2);
    if (take) { p->cpu.pend_reg = 8; p->cpu.pend_val = r[8]; r[8] = previous_t0; }
    if (take) return 0x80062e74u;

L6323c:
    r[9] = read_data(s, r[30] + 0x18u, 4);
    r[31] = read_data(s, r[29] + 0x38u, 4);
    r[1] = 0x800b0000u;
    write_data(s, r[1] - 0xa10u, r[9], 4);
    r[23] = read_data(s, r[29] + 0x34u, 4);
    r[22] = read_data(s, r[29] + 0x30u, 4);
    r[21] = read_data(s, r[29] + 0x2cu, 4);
    r[20] = read_data(s, r[29] + 0x28u, 4);
    r[19] = read_data(s, r[29] + 0x24u, 4);
    r[18] = read_data(s, r[29] + 0x20u, 4);
    r[17] = read_data(s, r[29] + 0x1cu, 4);
    r[16] = read_data(s, r[29] + 0x18u, 4);
    r[30] = read_data(s, r[29] + 0x14u, 4);
    r[29] = r[29] + 0x3cu;
    s->elapsed += cpu_native_block(p, 0x6323c, 0x6327c);
    return r[31];
}

static bool sector_faces(psx *p, u64 *cycles)
{
    return run_path(p, cycles, sector_faces_path);
}

void nr_register_geometry_paths(psx *p)
{
    size_t i;
    {
        static const u32 sites[] = {
            0x8003b8c4u, 0x8003b900u, 0x8003b924u, 0x8003ba00u, 0x8003ba18u, 0x8003ba70u,
            0x8003bafcu, 0x8003bb28u, 0x8003bb80u, 0x8003bb90u, 0x8003bbf0u, 0x8003bcb8u,
            0x8003bcc8u, 0x8003bcd0u, 0x8003bcecu, 0x8003bcf8u, 0x8003bd30u,
        };
        if (nr_crc32(0, psx_ram_ptr(p, sites[0]), 1180) == 0x521230a8u) {
            for (i = 0; i < NR_ARRAY_COUNT(sites); ++i)
                psx_override_add(p, sites[i], object_visibility, "ObjectVisibility", false);
        } else NR_WARN("native", "Signature mismatch for ObjectVisibility");
    }
    {
        static const u32 sites[] = {
            0x80038208u, 0x800382acu, 0x800382c8u, 0x800382d8u, 0x800382f0u, 0x80038324u,
            0x800383b0u, 0x800383dcu, 0x80038400u, 0x80038440u, 0x800384bcu, 0x800384d0u,
            0x800384e0u, 0x800384f0u, 0x80038500u, 0x80038528u, 0x80038594u, 0x80038654u,
            0x80038674u, 0x800386dcu, 0x80038780u,
        };
        if (nr_crc32(0, psx_ram_ptr(p, sites[0]), 1480) == 0xf11fe6e6u) {
            for (i = 0; i < NR_ARRAY_COUNT(sites); ++i)
                psx_override_add(p, sites[i], object_dispatch, "ObjectDispatch", false);
        } else NR_WARN("native", "Signature mismatch for ObjectDispatch");
    }
    {
        static const u32 sites[] = {
            0x80039e80u, 0x80039f94u, 0x8003a034u, 0x8003a05cu, 0x8003a078u, 0x8003a088u,
            0x8003a0acu, 0x8003a0dcu, 0x8003a100u, 0x8003a12cu, 0x8003a23cu, 0x8003a2d0u,
            0x8003a35cu, 0x8003a374u, 0x8003a44cu, 0x8003a460u, 0x8003a474u, 0x8003a498u,
            0x8003a4acu, 0x8003a4c0u, 0x8003a4ecu, 0x8003a4fcu, 0x8003a50cu, 0x8003a554u,
            0x8003a564u, 0x8003a574u, 0x8003a634u, 0x8003a668u, 0x8003a710u, 0x8003a76cu,
            0x8003a7b8u, 0x8003a7f0u, 0x8003a838u, 0x8003a88cu,
        };
        if (nr_crc32(0, psx_ram_ptr(p, sites[0]), 2644) == 0xeadf968au) {
            for (i = 0; i < NR_ARRAY_COUNT(sites); ++i)
                psx_override_add(p, sites[i], object_effects, "ObjectEffects", false);
        } else NR_WARN("native", "Signature mismatch for ObjectEffects");
    }
    {
        static const u32 sites[] = {
            0x80062970u, 0x80062bd4u, 0x80062be8u, 0x80062c00u, 0x80062c1cu, 0x80062c38u,
            0x80062c88u, 0x80062cccu, 0x80062d10u, 0x80062d54u, 0x80062db0u, 0x80062db8u,
            0x80062dc0u,
        };
        if (nr_crc32(0, psx_ram_ptr(p, sites[0]), 1136) == 0xc4ec6425u) {
            for (i = 0; i < NR_ARRAY_COUNT(sites); ++i)
                psx_override_add(p, sites[i], subdivide_face, "SubdivideFace", false);
        } else NR_WARN("native", "Signature mismatch for SubdivideFace");
    }
    {
        static const u32 sites[] = {
            0x80062de0u, 0x80062e74u, 0x80062fdcu, 0x800630a0u, 0x800630a8u, 0x80063230u,
        };
        if (nr_crc32(0, psx_ram_ptr(p, sites[0]), 1180) == 0x3ef29b6fu) {
            for (i = 0; i < NR_ARRAY_COUNT(sites); ++i)
                psx_override_add(p, sites[i], sector_faces, "SectorFaces", false);
        } else NR_WARN("native", "Signature mismatch for SectorFaces");
    }
}
