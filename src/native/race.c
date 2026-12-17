/* Event-bounded SLUS-01068 race paths. The dispatcher has only one
 * outstanding cycle charge, so nested calls must leave it intact. */
#include "../app/app.h"
#include <string.h>

static bool ready(const psx *p)
{
    return !p->stall && !p->cpu.pend_reg && p->cycles_per_instr == 1 &&
           p->cpu_overclock <= 1 && !(p->cpu.cop0[C0_SR] & 0x10000) &&
           p->next_event > p->cycles && p->next_event != UINT64_MAX;
}

static bool ram(u32 a, u32 n, u32 align)
{
    return a < 0xc0000000u && (a & (align - 1)) == 0 && (a & 0x1fffffffu) < 0x800000u &&
           (a & 0x1fffffu) <= PSX_RAM_SIZE - n;
}

static bool separate(u32 a, u32 n, u32 b, u32 m)
{
    a &= 0x1fffff;
    b &= 0x1fffff;
    return a + n <= b || b + m <= a;
}

/* Preserve the prefetched pair even if an output overlaps the next input. */
static bool projected_vertices(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r;
    if (!ready(p) || !(p->cpu.cop0[C0_SR] & (1u << 30)) ||
        r[12] != 0x01c66000 || !r[7] || r[7] > 4096) return false;
    *cycles = 0;
    while (p->next_event - p->cycles - *cycles >= 132) {
        u32 src = r[4], dst = r[5], shift = r[2] & 31;
        u32 x = (u32)((s32)(r[8] << 16) >> shift) & 65535;
        u32 y = (u32)((s32)r[8] >> shift), z;
        if (!ram(src, 16, 4) || (!ram(dst, 8, 4) && ((dst & 3) || dst - 0x1f800000u > 1016)) ||
            (!ram(r[6], 1, 1) && r[6] - 0x1f800000u >= 1024)) break;
        gte_write_data(&p->gte, 0, x | (y << 16));
        gte_write_data(&p->gte, 1, r[9]);
        z = psx_ram_r32(p, src + 12);
        gte_project_vertex(&p->gte);
        *cycles += 15 + 10;
        r[8] = psx_ram_r32(p, src + 8);
        r[9] = (u32)((s32)(z << 16) >> shift);
        r[15] = 1;
        *cycles += cpu_native_block(p, 0x161cc, 0x16220);
        if (!(gte_read_ctrl(&p->gte, 31) & r[12])) {
            u32 screen = gte_read_data(&p->gte, 14);
            u32 depth = gte_read_data(&p->gte, 27);
            psx_ram_w16(p, dst + 4, (u16)((s32)depth >> (r[13] & 31)));
            psx_ram_w32(p, dst, screen);
            r[14] = screen & 65535;
            r[3] = screen >> 16;
            r[1] = (s32)r[3] < (s32)r[11] ? 128 : 0;
            r[15] = r[1] | ((s32)r[14] < (s32)r[10] ? 64u : 0u);
            *cycles += cpu_native_block(p, 0x16220, 0x16250);
        }
        psx_ram_w8(p, r[6]++, (u8)r[15]);
        r[4] += 8;
        r[5] += 8;
        *cycles += cpu_native_block(p, 0x16250, 0x16258);
        if (!--r[7]) {
            *cycles += cpu_native_block(p, 0x16258, 0x16260);
            return true;
        }
    }
    if (!*cycles) return false;
    p->ovr_resume = 0x800161ccu;
    return true;
}

/* Decimal ID followed by a space, payload and NUL. Each step stops at
 * a branch boundary so long strings can span multiple device events. */
static bool text_lookup(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, gp = r[28] + 0x86c, pc = p->cpu.pc & 0x1fffff;
    if (!ready(p) || !ram(gp, 4, 4)) return false;
    *cycles = 0;
    while (p->next_event - p->cycles - *cycles >= (pc == 0x90a48 ? 26u : 105u)) {
        u32 ctx = psx_ram_r32(p, gp), data, len, pos = r[5];
        if (!ram(ctx, 0x1ea, 4)) break;
        data = psx_ram_r32(p, ctx + 0x1e0);
        len = psx_ram_r16(p, ctx + 0x1e8);
        if (!ram(data, len + 2, 1)) break;
        if (pc == 0x90984) {
            r[11] = r[4]; r[3] = ctx; r[2] = len; r[5] = 0;
            *cycles += cpu_native_block(p, pc, 0x9099c) + 10;
            pc = 0x90a7c;
            if (len) {
                r[10] = 32; r[9] = ctx;
                *cycles += cpu_native_block(p, 0x9099c, 0x909a4);
                pc = 0x909a4;
            }
        } else if (pc == 0x909a4) {
            if (r[3] != ctx || pos >= len || r[10] != 32) break;
            r[2] = psx_ram_r8(p, data + pos);
            r[4] = 0; r[7] = ctx;
            *cycles += cpu_native_block(p, pc, 0x909c0) + 10;
            pc = 0x90a0c;
            if (r[2] != 32) {
                r[8] = 32; r[2] = 0;
                *cycles += cpu_native_block(p, 0x909c0, 0x909c8);
                pc = 0x909c8;
            }
        } else if (pc == 0x909c8) {
            if (r[7] != ctx || pos >= len || r[8] != 32) break;
            r[2] = 2 * (r[2] + r[4]) - 48;
            r[6] = data;
            r[4] = r[2] + psx_ram_r8(p, data + pos);
            r[3] = ++r[5] < len;
            *cycles += cpu_native_block(p, pc, 0x909f8) + 15;
            pc = 0x90a0c;
            if (r[3]) {
                if (psx_ram_r8(p, data + r[5]) != 32) pc = 0x909c8;
                r[2] = r[4] << 2;
                *cycles += cpu_native_block(p, 0x909f8, 0x90a0c) + 5;
            }
        } else if (pc == 0x90a0c) {
            if (r[9] != ctx || pos > len) break;
            *cycles += cpu_native_block(p, pc, 0x90a14);
            if (r[4] == r[11]) {
                r[3] = data; r[2] = data + pos + 1;
                *cycles += cpu_native_block(p, 0x90a14, 0x90a20) + 5;
                pc = 0x90a80;
            } else {
                r[2] = psx_ram_r8(p, data + r[5]++);
                *cycles += cpu_native_block(p, 0x90a20, 0x90a3c) + 10;
                pc = 0x90a60;
                if (r[2]) {
                    r[2] = ctx; r[3] = data;
                    *cycles += cpu_native_block(p, 0x90a3c, 0x90a48) + 10;
                    pc = 0x90a48;
                }
            }
        } else if (pc == 0x90a48) {
            if (r[3] != data || pos > len) break;
            r[2] = psx_ram_r8(p, data + r[5]++);
            *cycles += cpu_native_block(p, pc, 0x90a60) + 5;
            if (!r[2]) pc = 0x90a60;
        } else if (pc == 0x90a60) {
            r[3] = ctx; r[2] = (s32)pos < (s32)len;
            *cycles += cpu_native_block(p, pc, 0x90a7c) + 10;
            pc = r[2] ? 0x909a4 : 0x90a7c;
        } else {
            if (pc == 0x90a7c) r[2] = 0;
            *cycles += cpu_native_block(p, pc, 0x90a88);
            return true;
        }
    }
    if (!*cycles) return false;
    p->ovr_resume = 0x80000000u | pc;
    return true;
}

/* CD-ROM channel 3. End a block on the trigger: it can schedule a new event
 * sooner than the current window. The busy bit is stable between events. */
/* A DMA completion requested inside cpu_run becomes visible at dispatch,
 * after the current slice. CHCR is read-only here. Charge complete polls
 * directly within that slice without consuming an interrupted call's stall. */
static bool disc_poll_slice(psx *p, u64 until, u64 *cost)
{
    u32 *r = p->cpu.r;
    if (r[3] != 0x1f8010b8 || r[4] != 0x1000000 || p->cpu.pend_reg ||
        p->cycles_per_instr != 1 || p->cpu_overclock > 1 ||
        (p->cpu.cop0[C0_SR] & 0x10000) || until <= p->cycles ||
        until - p->cycles < 8 || (p->stall_pc == p->cpu.pc && p->stall)) return false;
    u64 room = until - p->cycles;
    psx_cpu saved = p->cpu;
    *cost = cpu_native_block(p, 0x9fdf4, 0x9fe08) + 3;
    if (*cost > room) { p->cpu = saved; return false; }
    r[2] = dma_read(p, r[3]) & r[4];
    if (r[2]) *cost += ((room - *cost) / 8) * 8;
    p->ovr_resume = r[2] ? 0x8009fdf4u : 0x8009fe08u;
    return true;
}

static bool disc_transfer(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, pc = p->cpu.pc & 0x1fffff;
    if (!ready(p)) return false;
    u64 room = p->next_event - p->cycles;
    if (pc == 0x9fdac) {
        if (room < 65 || r[3] != 0x1f801800 || psx_ram_r32(p, 0x800ac924u) != 0x1f8010b8 ||
            (p->dma.chcr[3] & 0x1000000) || !(p->dma.dpcr & 0x8000)) return false;
        u64 start = p->cycles;
        *cycles = cpu_native_block(p, pc, 0x9fdb0) + 8;
        p->cycles = start + *cycles;
        bool data = (bus_read8(p, r[3]) & 64) != 0;
        p->cycles = start;
        r[2] = 0x11000000;
        *cycles += cpu_native_block(p, 0x9fdb0, 0x9fdc0);
        if (!data) {
            p->ovr_resume = 0x8009fdacu;
            return true;
        }
        *cycles += cpu_native_block(p, 0x9fdc0, 0x9fdd0) + 5;
        r[3] = 0x1f8010b8;
        p->cycles = start + *cycles;
        bus_write32(p, r[3], r[2]);
        p->cycles = start;
        p->ovr_resume = 0x8009fdd0u;
    } else if (pc == 0x9fdf4) {
        return disc_poll_slice(p, p->next_event, cycles);
    } else if (pc == 0x9fe08) {
        if (room < 25 || psx_ram_r32(p, 0x800ac918u) != 0x1f801020) return false;
        *cycles = cpu_native_block(p, pc, 0x9fe20) + 5;
        r[3] = 0x1f801020;
        bus_write32(p, r[3], 0x1325);
        r[2] = 0;
    } else if (pc == 0x9fdd0) {
        if (room < 42 || psx_ram_r32(p, 0x800ac924u) != 0x1f8010b8) return false;
        r[4] = r[3] = 0x1f8010b8;
        r[2] = dma_read(p, r[3]) & 0x1000000;
        *cycles = cpu_native_block(p, pc, r[2] ? 0x9fdf4 : 0x9fdf0) + 8;
        if (r[2]) r[4] = 0x1000000;
        p->ovr_resume = r[2] ? 0x8009fdf4u : 0x8009fe08u;
    } else {
        static const u32 ports[] = {0x1800,0x1803,0x1020,0x1018,0x10f0,0x10b8,0x10b0,0x10b4};
        if (room < 170 || (p->dma.chcr[3] & 0x1000000)) return false;
        for (unsigned i = 0; i < 8; ++i)
            if (psx_ram_r32(p, 0x800ac910u + i * 4) != 0x1f800000 + ports[i]) return false;
        /* Enabling DPCR must not start another pending channel. */
        for (unsigned i = 0; i < 7; ++i)
            if (p->dma.chcr[i] & 0x1000000) return false;
        u64 start = p->cycles;
        *cycles = cpu_native_block(p, pc, 0x9fd30) + 5;
        p->cycles = start + *cycles;
        bus_write8(p, 0x1f801800, 0);
        *cycles += cpu_native_block(p, 0x9fd30, 0x9fd40) + 5;
        p->cycles = start + *cycles;
        bus_write8(p, 0x1f801803, 128);
        r[6] = 0x20943;
        bus_write32(p, 0x1f801018, r[6]);
        bus_write32(p, 0x1f801020, 0x1323);
        dma_write(p, 0x1f8010f0, p->dma.dpcr | 0x8000);
        dma_write(p, 0x1f8010b0, r[4]);
        r[5] |= 65536;
        dma_write(p, 0x1f8010b4, r[5]);
        *cycles += cpu_native_block(p, 0x9fd40, 0x9fdac) + 33;
        p->cycles = start;
        r[2] = 0x10000;
        r[3] = 0x1f801800;
        p->ovr_resume = 0x8009fdacu;
    }
    return true;
}

/* Serial byte exchange. Timer mode reads clear status bits. Execute them
 * at their individual load cycles, even when the first value is discarded. */
/* Charge directly to this dispatch slice. An interrupted outer native
 * routine can have its own pending stall, which must survive the poll. */
static bool pad_wait_slice(psx *p, u64 until, u64 *cycles)
{
    u32 *r = p->cpu.r;
    u64 start = p->cycles;
    /* The setup's final load into a1 retires during the first mode read. */
    if (until <= start || (p->stall && p->stall_pc == p->cpu.pc)) return false;
    if ((p->cpu.pend_reg && p->cpu.pend_reg != 5) ||
        (p->cpu.cop0[C0_SR] & 0x10000) || p->cycles_per_instr != 1 || p->cpu_overclock > 1 ||
        until == UINT64_MAX || r[6] != 0x1f801128 || r[7] != 0x1f801124 ||
        r[8] != 0x1f801070 || r[9] != 0x1f801120 || r[10] != 65536 ||
        (p->timers[2].mode & 0x30)) return false;
    u64 room = until - start;
    /* Conservative warm/cold bound for the whole poll, including wrap.
     * Price misses on a copy of the cache tags before any device read. */
    u64 budget = 116;
    if (room < budget) {
        psx_cpu saved = p->cpu;
        budget = cpu_native_block(p, 0x9ac2c, 0x9acb4) + 18;
        p->cpu = saved;
    }
    if (p->cpu.pend_reg) {
        r[5] = p->cpu.pend_val;
        p->cpu.pend_reg = 0;
    }
    if (room < budget) {
        /* A timer read is indivisible, like the CPU's LHU. Leave the
         * result in the delayed-load slot if the dispatch ends here. */
        *cycles = cpu_native_block(p, 0x9ac2c, 0x9ac30) + 3;
        p->cycles = start + *cycles;
        p->cpu.pend_val = timers_read(p, r[7]) & 65535;
        p->cpu.pend_reg = 2;
        p->ovr_resume = 0x8009ac30u;
        if (*cycles < room) {
            *cycles += cpu_native_block(p, 0x9ac30, 0x9ac34) + 3;
            p->cycles = start + *cycles;
            p->cpu.pend_val = timers_read(p, r[9]) & 65535;
            p->ovr_resume = 0x8009ac34u;
        }
        p->cycles = start;
        return true;
    }
    *cycles = 0;
    do {
        *cycles += cpu_native_block(p, 0x9ac2c, 0x9ac30) + 3;
        p->cycles = start + *cycles;
        timers_read(p, r[7]);
        *cycles += cpu_native_block(p, 0x9ac30, 0x9ac34) + 3;
        p->cycles = start + *cycles;
        r[3] = timers_read(p, r[9]) & 65535;
        *cycles += cpu_native_block(p, 0x9ac34, 0x9ac48);
        if ((s32)r[3] < (s32)r[4]) {
            *cycles += cpu_native_block(p, 0x9ac48, 0x9ac4c) + 3;
            p->cycles = start + *cycles;
            u32 target = timers_read(p, r[6]);
            *cycles += cpu_native_block(p, 0x9ac4c, 0x9ac58);
            if (target) {
                *cycles += cpu_native_block(p, 0x9ac58, 0x9ac5c) + 3;
                p->cycles = start + *cycles;
                timers_read(p, r[6]);
                *cycles += cpu_native_block(p, 0x9ac5c, 0x9ac64);
                r[3] += target;
            } else {
                *cycles += cpu_native_block(p, 0x9ac64, 0x9ac68);
                r[3] += 65536;
            }
        }
        *cycles += cpu_native_block(p, 0x9ac68, 0x9ac6c) + 3;
        p->cycles = start + *cycles;
        bool divided = (timers_read(p, r[7]) & 512) != 0;
        p->cycles = start;
        *cycles += cpu_native_block(p, 0x9ac6c, 0x9ac7c);
        s32 delta = (s32)(r[3] - r[4]);
        if (divided) *cycles += cpu_native_block(p, 0x9ac7c, 0x9ac88);
        else {
            delta >>= 3;
            *cycles += cpu_native_block(p, 0x9ac90, 0x9aca0);
        }
        if (delta >= (s32)r[5]) {
            if (divided) *cycles += cpu_native_block(p, 0x9ac88, 0x9ac90);
            r[2] = (u32)-2;
            p->ovr_resume = 0x8009ad80u;
            return true;
        }
        *cycles += cpu_native_block(p, 0x9aca0, 0x9acb4) + 3;
        r[2] = p->i_stat & 128;
        if (r[2]) { p->ovr_resume = 0x8009acb4u; return true; }
    } while (*cycles < room && room - *cycles >= 116);
    p->ovr_resume = 0x8009ac2cu;
    return true;
}

/* Resume a short poll at its interrupted phase. Keep timer reads at
 * completion time, including their status-clearing side effects. Only
 * the observed undivided, zero-target path uses these continuations. */
static bool pad_wait_resume(psx *p, u64 until)
{
    psx_cpu *c = &p->cpu;
    u32 *r = c->r, pc = c->pc;
    if (pc < 0x8009ac30u || pc >= 0x8009acb4u ||
        p->cycles_per_instr != 1 || p->cpu_overclock > 1 ||
        (c->cop0[C0_SR] & 0x10000) || (p->timers[2].mode & 0x230) ||
        p->timers[2].target || r[6] != 0x1f801128 || r[7] != 0x1f801124 ||
        r[8] != 0x1f801070 || r[9] != 0x1f801120 || r[10] != 65536 ||
        (c->pend_reg && c->pend_reg != 2)) return false;

    /* A comparison can be interrupted before its delay slot. Complete
     * it on the original clock before making the chosen successor live. */
    if (c->branch) {
        if (pc == 0x8009ac78u) r[2] = r[3] - r[4];
        else if (pc == 0x8009ac9cu) r[2] = (u32)-2;
        else if (pc != 0x8009ac44u && pc != 0x8009ac54u && pc != 0x8009acb0u) return false;
        p->cycles += cpu_native_block(p, pc, pc+4);
        cpu_set_pc(p, c->next_pc);
        return true;
    }

    /* The checks below are phase boundaries, not additional events. */
    while (p->cycles < until) {
        u32 next = pc + 4, destination = 0;
        switch (pc) {
        case 0x8009ac30u: /* counter sample replaces the pending mode load */
        case 0x8009ac48u: /* rollover target */
        case 0x8009ac68u: /* mode after sampling */
        case 0x8009aca0u: { /* serial interrupt status */
            u32 port = pc == 0x8009ac30u ? r[9] : pc == 0x8009ac48u ? r[6] :
                       pc == 0x8009ac68u ? r[7] : r[8];
            p->cycles += cpu_native_block(p, pc, next) + 3;
            c->pend_reg = 2;
            c->pend_val = pc == 0x8009aca0u ? p->i_stat : timers_read(p, port) & 65535;
            cpu_set_pc(p, next);
            return true;
        }
        case 0x8009ac34u: case 0x8009ac4cu: case 0x8009ac6cu: case 0x8009aca4u:
            if (c->pend_reg) r[2] = c->pend_val;
            c->pend_reg = 0;
            break;
        case 0x8009ac38u: r[3] = r[2] & 65535; break;
        case 0x8009ac3cu: r[2] = (s32)r[3] < (s32)r[4]; break;
        case 0x8009ac40u: destination = r[2] ? 0x8009ac48u : 0x8009ac68u; break;
        case 0x8009ac50u: destination = r[2] ? 0x8009ac58u : 0x8009ac64u; break;
        case 0x8009ac64u: r[3] += 65536; break;
        case 0x8009ac70u: r[2] &= 512; break;
        case 0x8009ac74u: destination = r[2] ? 0x8009ac7cu : 0x8009ac90u; break;
        case 0x8009ac90u: r[2] = (u32)((s32)r[2] >> 3); break;
        case 0x8009ac94u: r[2] = (s32)r[2] < (s32)r[5]; break;
        case 0x8009ac98u: destination = r[2] ? 0x8009aca0u : 0x8009ad80u; break;
        case 0x8009aca8u: r[2] &= 128; break;
        case 0x8009acacu: destination = r[2] ? 0x8009acb4u : 0x8009ac2cu; break;
        default: return false;
        }
        p->cycles += cpu_native_block(p, pc, next);
        cpu_set_pc(p, next);
        if (destination) {
            c->branch = true;
            c->next_pc = destination;
            return true;
        }
        pc = next;
    }
    return true;
}

static bool pad_wait(psx *p, u64 *cycles)
{
    if (!ready(p) && !(p->cpu.pend_reg == 5 && !p->stall)) return false;
    if (p->next_event <= p->cycles || p->next_event - p->cycles < 16) return false;
    return pad_wait_slice(p, p->next_event, cycles);
}

/* 20-byte textured rectangle. Keep the call to the game's glyph lookup
 * as a separate boundary when the remaining window is short. */
static bool sprite_packet(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, gp = r[28], sp = r[29], packet = r[16], glyph = r[2];
    u32 color = r[17], pal, page;
    bool entry = p->cpu.pc == 0x800447b8u;
    if (!ready(p) || !ram(gp, 0x768, 4)) return false;
    if (entry) {
        u32 top = psx_ram_r32(p, 0x800af5f0u), floor = psx_ram_r32(p, 0x800af5e8u);
        u32 font = psx_ram_r32(p, gp + 0x20c), index = r[4] & 255;
        sp -= 40;
        if (p->next_event - p->cycles < 175 || !ram(sp, 40, 4) ||
            !ram(font, 0x120, 4) || !separate(sp, 40, font, 0x120) ||
            !separate(sp, 40, gp, 0x768) || !separate(sp, 40, 0x800af5e0u, 20)) return false;
        packet = top - 20;
        bool fallback = packet < floor;
        if (fallback) packet = psx_ram_r32(p, 0x800af5e0u);
        if (!ram(packet, 20, 4) || !separate(packet, 20, sp, 40) ||
            !separate(packet, 20, font, 0x120) || !separate(packet, 20, gp, 0x768) ||
            !separate(packet, 20, 0x800af5e0u, 20)) return false;
        for (unsigned i = 0; i < 4; ++i) psx_ram_w32(p, sp + 16 + i * 4, r[16 + i]);
        psx_ram_w32(p, sp + 32, r[31]);
        if (!fallback) psx_ram_w32(p, 0x800af5f0u, packet);
        psx_ram_w32(p, packet, psx_ram_r32(p, packet) & 0xff000000u);
        r[16] = packet; r[17] = r[7]; r[18] = r[5]; r[19] = r[6];
        r[6] = top; r[29] = sp; r[31] = 0x8004483cu;
        r[1] = 0x800b0000u;
        r[5] = font + index;
        r[3] = psx_ram_r8(p, r[5] + 32);
        r[4] = psx_ram_r32(p, font + 16);
        r[2] = r[4] + 11 * r[3];
        *cycles = cpu_native_block(p, 0x447b8, 0x44804) + 30;
        if (fallback) *cycles += cpu_native_block(p, 0x44804, 0x4481c) + 5;
        else *cycles += cpu_native_block(p, 0x4481c, 0x44824);
        *cycles += cpu_native_block(p, 0x44824, 0x4483c);
        *cycles += cpu_native_block(p, 0x44158, 0x4417c);
        p->ovr_resume = 0x8004483cu;
        return true;
    }
    if (p->next_event - p->cycles < 280 || !ram(sp, 40, 4) ||
        !ram(glyph, 11, 1) || !ram(packet, 20, 4) ||
        !separate(packet, 20, glyph, 11) || !separate(packet, 20, sp, 40) ||
        !separate(packet, 20, gp, 0x768)) return false;
    page = 0x800b5490u + 2 * psx_ram_r32(p, gp + 0x764);
    if (!ram(page, 1, 1) || !separate(packet, 20, page, 1)) return false;
    bool indexed = !(color & 0x8000);
    if (indexed) {
        pal = 0x800aa570u + 2 * (color & 65535);
        if (!separate(packet, 20, pal, 2)) return false;
        color = psx_ram_r16(p, pal);
    } else color &= 0x7fff;
    psx_ram_w8(p, packet + 3, 4);
    psx_ram_w8(p, packet + 7, 0x66);
    psx_ram_w8(p, packet + 4, (u8)((color >> 8) & 124));
    psx_ram_w8(p, packet + 5, (u8)((color >> 3) & 124));
    psx_ram_w8(p, packet + 6, (u8)((color & 31) << 2));
    psx_ram_w8(p, packet + 12, psx_ram_r8(p, glyph + 4));
    psx_ram_w8(p, packet + 13, (u8)(psx_ram_r8(p, glyph + 6) + psx_ram_r8(p, page)));
    psx_ram_w16(p, packet + 16, psx_ram_r8(p, glyph + 2));
    psx_ram_w16(p, packet + 18, psx_ram_r8(p, glyph + 3));
    r[3] = psx_ram_r16(p, gp + 0x75c);
    psx_ram_w16(p, packet + 14, (u16)r[3]);
    psx_ram_w16(p, packet + 8, (u16)(r[18] + (s8)psx_ram_r8(p, glyph + 9)));
    psx_ram_w16(p, packet + 10, (u16)(r[19] + (s8)psx_ram_r8(p, glyph + 10)));
    r[4] = glyph;
    r[2] = (u32)(s32)(s8)psx_ram_r8(p, glyph + 8);
    for (unsigned i = 0; i < 4; ++i) r[16 + i] = psx_ram_r32(p, sp + 16 + i * 4);
    r[31] = psx_ram_r32(p, sp + 32);
    r[29] = sp + 40;
    *cycles = cpu_native_block(p, 0x4483c, 0x44858) + 75;
    *cycles += indexed ? cpu_native_block(p, 0x44858, 0x44878) + 5
                       : cpu_native_block(p, 0x44878, 0x44880);
    *cycles += cpu_native_block(p, 0x44880, 0x44944);
    return true;
}

/* One group of sixteen BGR triples. Each channel has a conditional
 * rounding path. Store the first skipped PC and the number of bytes
 * skipped to reproduce instruction-cache line fills. */
static bool dither_group(psx *p, u64 *cycles)
{
    static const struct { u16 pc; u8 bytes; } rounding[48] = {
        {0x554,4},{0x578,8},{0x594,4}, {0x5d4,4},{0x600,8},{0x61c,4},
        {0x65c,8},{0x680,8},{0x6a0,4}, {0x6e0,8},{0x704,8},{0x728,8},
        {0x76c,8},{0x790,4},{0x7b4,4}, {0x7f4,8},{0x81c,8},{0x838,4},
        {0x878,8},{0x89c,8},{0x8bc,4}, {0x8fc,8},{0x920,8},{0x944,4},
        {0x98c,8},{0x9b0,8},{0x9cc,4}, {0xa0c,8},{0xa34,8},{0xa50,4},
        {0xa90,8},{0xab4,8},{0xad4,4}, {0xb14,4},{0xb38,8},{0xb5c,8},
        {0xba0,8},{0xbc4,8},{0xbe0,4}, {0xc20,8},{0xc48,8},{0xc64,4},
        {0xca4,8},{0xcc8,4},{0xcf0,4}, {0xd30,8},{0xd54,8},{0xd78,4}
    };
    static const u8 order[4][3] = {{2,1,0},{0,2,1},{1,0,2},{2,1,0}};
    u32 *r = p->cpu.r, gp = r[28], src = r[15], dst = r[24], matrix = r[12];
    static const u32 phases[] = {0x94534, 0x9474c, 0x9496c, 0x94b80};
    u32 pc = p->cpu.pc & 0x1fffff, lut, components[3], pixels[16];
    if (!ready(p) || !ram(gp, 0x89c, 4)) return false;
    if (p->cpu.pc == 0x80094510u) {
        if (!ram(r[6], 8, 2) || p->next_event - p->cycles < 52) return false;
        r[15] = r[4]; r[24] = r[5];
        r[12] = psx_ram_r32(p, gp + 0x894);
        r[14] = (u32)(s32)(s16)psx_ram_r16(p, r[6] + 6);
        r[25] = r[12] + 256;
        *cycles = cpu_native_block(p, 0x94510, 0x9452c) + 10;
        if ((s32)r[14] <= 0) *cycles += cpu_native_block(p, 0x94dc8, 0x94dd0);
        else {
            r[13] = r[4] + 44; r[5] += 30;
            *cycles += cpu_native_block(p, 0x9452c, 0x94534);
            p->ovr_resume = 0x80094534u;
        }
        return true;
    }
    lut = psx_ram_r32(p, gp + 0x898);
    bool scratch = matrix - 0x1f800000u <= 1008 && lut - 0x1f800000u <= 760;
    unsigned phase = 0;
    while (phase < 4 && pc != phases[phase]) ++phase;
    if (phase == 4 || p->next_event - p->cycles < 140 || !ram(src, 48, 4) || !ram(dst, 32, 2) ||
        (!scratch && (!ram(matrix, 16, 1) || !ram(lut, 264, 1))) || r[13] != src + 44 ||
        r[5] != dst + 30 || !r[14] || r[14] > 32767 ||
        (src != dst && !separate(dst, 32, src, 48)) || !separate(dst, 32, matrix, 16) ||
        !separate(dst, 32, lut, 264) || !separate(dst, 32, gp, 0x89c)) return false;
    psx_cpu saved = p->cpu;
    /* Each four-pixel group ends on a source word boundary. Preserve
     * the live lookup pointers and packed colour at each handoff. */
    bool whole = !phase && p->next_event - p->cycles >= 610;
    unsigned first = phase * 4, limit = whole ? 16 : first + 4;
    if ((phase && phase < 3 && r[10] != lut) || (phase == 3 && r[11] != lut))
        return false;
    *cycles = (whole ? 18u : phase < 2 ? 5u : 4u) * 5 +
              (limit - first) * 4 * (scratch ? 1u : 5u);
    for (unsigned i = first; i < limit; ++i) {
        u32 threshold = psx_ram_r8(p, matrix + i);
        for (unsigned j = 0; j < 3; ++j) {
            unsigned channel = order[i & 3][j], index = 3 * i + j;
            u32 value = psx_ram_r8(p, src + i * 3 + channel);
            if ((value & 7) < threshold) {
                u32 stop = 0x94000 + rounding[index].pc;
                *cycles += cpu_native_block(p, pc, stop);
                pc = stop + rounding[index].bytes;
            } else value += 8;
            components[channel] = psx_ram_r8(p, lut + value);
        }
        pixels[i] = 0x8000 | (components[2] << 10) | (components[1] << 5) | components[0];
    }
    if (limit < 16) {
        *cycles += cpu_native_block(p, pc, phases[phase + 1]);
        if (*cycles > p->next_event - p->cycles) { p->cpu = saved; return false; }
        r[2] = 0x8000 | (components[1] << 5);
        r[3] = pixels[limit-1];
        r[9] = psx_ram_r32(p, src + 3 * limit - 4);
        r[4] = ((r[9] >> 24) & 7) < psx_ram_r8(p, matrix + limit - 1);
        r[6] = components[1]; r[7] = components[0]; r[8] = components[2];
        r[10] = lut;
        if (phase == 2) { r[10] = psx_ram_r8(p, matrix + 11); r[11] = lut; }
        for (unsigned i = first; i < limit; ++i)
            psx_ram_w16(p, dst + i * 2, (u16)pixels[i]);
        p->ovr_resume = 0x80000000u | phases[phase + 1];
        return true;
    }
    bool wrap = matrix + 16 >= r[25];
    *cycles += cpu_native_block(p, pc, 0x94db8);
    if (wrap) *cycles += cpu_native_block(p, 0x94db8, 0x94dbc) + 5;
    *cycles += cpu_native_block(p, 0x94dbc, r[14] == 1 ? 0x94dd0 : 0x94dc8);
    if (*cycles > p->next_event - p->cycles) { p->cpu = saved; return false; }
    r[2] = !wrap; r[3] = pixels[15];
    r[4] = (psx_ram_r8(p, src + 47) & 7) < psx_ram_r8(p, matrix + 15);
    r[6] = components[1]; r[7] = components[0]; r[8] = components[2];
    r[9] = psx_ram_r32(p, src + 44);
    r[10] = r[11] = lut;
    r[12] = wrap ? psx_ram_r32(p, gp + 0x894) : matrix + 16;
    r[5] += 32; r[13] += 48; r[15] += 48; r[24] += 32;
    for (unsigned i = first; i < limit; ++i) psx_ram_w16(p, dst + i * 2, (u16)pixels[i]);
    if (--r[14]) p->ovr_resume = 0x80094534u;
    return true;
}

/* These two RAM-only paths can run inside an interrupted call. Charge
 * the actual dispatch slice, preserving any outstanding stall and its PC. */
static bool pad_window(const psx *p, u64 until, u64 bound)
{
    return !p->cpu.pend_reg && !(p->cpu.cop0[C0_SR] & 0x10000) &&
           p->cycles_per_instr == 1 && p->cpu_overclock <= 1 &&
           until > p->cycles && until - p->cycles >= bound;
}

static bool pad_start_slice(psx *p, u64 until, u64 *cycles)
{
    u32 *r = p->cpu.r, sp = r[29] - 40, ctx = r[4];
    if (!pad_window(p, until, 112) || !ram(sp, 40, 4) ||
        !ram(ctx, 0xe9, 4) || !separate(sp, 40, ctx, 0xe9) ||
        !separate(sp, 40, 0x800ac4f0u, 4)) return false;
    u32 data = psx_ram_r32(p, ctx + 60);
    if (!ram(data, 1, 1) || !separate(sp, 40, data, 1)) return false;
    for (unsigned i = 0; i < 4; ++i) psx_ram_w32(p, sp + 16 + i * 4, r[16 + i]);
    psx_ram_w32(p, sp + 32, r[31]);
    r[29] = sp;
    r[16] = ctx;
    r[19] = r[5];
    r[17] = 136;
    r[2] = psx_ram_r8(p, data) >> 4;
    *cycles = cpu_native_block(p, 0x9ab20, 0x9ab5c) + 10;
    if (r[2] == 8) {
        r[2] = psx_ram_r8(p, ctx + 68) < 9;
        if (!r[2]) r[17] = 34;
        *cycles += cpu_native_block(p, 0x9ab5c, r[2] ? 0x9ab70 : 0x9ab74) + 5;
    }
    r[3] = psx_ram_r32(p, 0x800ac4f0u);
    *cycles += cpu_native_block(p, 0x9ab74, 0x9ab80) + 5;
    p->ovr_resume = 0x8009ab80u;
    return true;
}

static bool pad_start(psx *p, u64 *cycles)
{
    return ready(p) && pad_start_slice(p, p->next_event, cycles);
}

static bool pad_finish_slice(psx *p, u64 until, u64 *cycles)
{
    u32 *r = p->cpu.r, ctx = r[16], sp = r[29];
    if (!ram(sp, 40, 4)) return false;
    /* The epilogue alone takes 7 instructions, five RAM loads and at
     * most two cold cache lines. Include all seven lines for the long path. */
    if (!pad_window(p, until, p->cpu.pc == 0x8009ad80u ? 46 : 124)) return false;
    *cycles = 0;
    if (p->cpu.pc == 0x8009ad40u) {
        if (!ram(ctx, 70, 4)) return false;
        u32 index = psx_ram_r8(p, ctx + 68), out = psx_ram_r32(p, ctx + 60) + index;
        if (index != 255 && !ram(out, 1, 1)) return false;
        psx_ram_w8(p, ctx + 69, (u8)(psx_ram_r8(p, ctx + 69) + 1));
        *cycles = cpu_native_block(p, 0x9ad40, 0x9ad5c) + 10;
        if (index != 255) {
            psx_ram_w8(p, out, (u8)r[18]);
            *cycles += cpu_native_block(p, 0x9ad5c, 0x9ad70) + 10;
        }
        r[3] = psx_ram_r8(p, ctx + 68) + 1;
        r[2] = r[18];
        psx_ram_w8(p, ctx + 68, (u8)r[3]);
        *cycles += cpu_native_block(p, 0x9ad70, 0x9ad80) + 5;
    }
    for (unsigned i = 0; i < 4; ++i) r[16 + i] = psx_ram_r32(p, sp + 16 + i * 4);
    r[31] = psx_ram_r32(p, sp + 32);
    r[29] += 40;
    *cycles += cpu_native_block(p, 0x9ad80, 0x9ad9c) + 25;
    p->ovr_resume = r[31];
    return true;
}

static bool pad_finish(psx *p, u64 *cycles)
{
    return ready(p) && pad_finish_slice(p, p->next_event, cycles);
}

/* Preserve the SDK's timeout helpers at their ordinary call boundaries. */
static bool pad_io(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, ctx = r[16], pc = p->cpu.pc & 0x1fffff;
    u64 start = p->cycles;
    if (!ready(p) || !ram(ctx, 0xe9, 4) || psx_ram_r32(p, 0x800ac4f0u) != 0x1f801040 ||
        psx_ram_r32(p, 0x800ac4ecu) != 0x1f801070 || p->next_event - start < 145) return false;
    if (pc == 0x9ab80) {
        if (r[3] != 0x1f801040) return false;
        *cycles = cpu_native_block(p, pc, 0x9ab84) + 3;
        p->cycles = start + *cycles;
        r[2] = bus_read16(p, r[3] + 4) & 2;
        p->cycles = start;
        *cycles += cpu_native_block(p, 0x9ab84, 0x9ab94);
        if (!r[2]) p->ovr_resume = 0x8009ab80u;
        else {
            *cycles += cpu_native_block(p, 0x9ab94, 0x9ab9c);
            r[4] = 400; r[31] = 0x8009ab9cu;
            p->ovr_resume = 0x8009b7acu;
        }
    } else if (pc == 0x9ab9c) {
        r[4] = 0x1f801040;
        *cycles = cpu_native_block(p, pc, 0x9abac) + 8;
        p->cycles = start + *cycles;
        r[2] = r[18] = bus_read8(p, r[4]);
        p->cycles = start;
        r[3] = psx_ram_r8(p, ctx + 68);
        *cycles += cpu_native_block(p, 0x9abac, 0x9abbc) + 5;
        bool fast = false;
        if (!r[3]) {
            r[3] = r[18] >> 4;
            fast = r[3] == 8;
            r[2] = 34;
            *cycles += cpu_native_block(p, 0x9abbc, 0x9abcc);
        }
        *cycles += fast ? cpu_native_block(p, 0x9abd8, 0x9abdc)
                        : cpu_native_block(p, 0x9abcc, 0x9abd8);
        bus_write16(p, r[4] + 14, (u16)(fast ? 34 : r[17]));
        r[3] = 0x1f801070;
        r[2] = p->i_stat & 128;
        *cycles += cpu_native_block(p, 0x9abdc, 0x9abfc) + 8;
        if (r[2]) p->ovr_resume = 0x8009acb4u;
        else {
            *cycles += cpu_native_block(p, 0x9abfc, 0x9ac2c) + 10;
            r[7] = 0x1f801124; r[9] = 0x1f801120; r[6] = 0x1f801128;
            r[10] = 65536; r[8] = r[3];
            r[4] = psx_ram_r32(p, 0x800b91b4u);
            r[5] = 0x800c0000u;
            p->cpu.pend_reg = 5;
            p->cpu.pend_val = psx_ram_r32(p, 0x800b91b8u);
            p->ovr_resume = 0x8009ac2cu;
        }
    } else if (pc == 0x9acb4) {
        r[3] = psx_ram_r8(p, ctx + 232);
        r[2] = 2;
        *cycles = cpu_native_block(p, pc, 0x9acc4) + 5;
        p->ovr_resume = 0x8009acf0u;
        if (r[3] != 8) {
            r[3] = psx_ram_r32(p, 0x800ac4bcu);
            *cycles += cpu_native_block(p, 0x9acc4, 0x9acd8) + 5;
            if (r[3] == 2) {
                *cycles += cpu_native_block(p, 0x9acd8, 0x9ace0);
                r[31] = 0x8009ace0u; r[4] = 60;
                p->ovr_resume = 0x8009b7acu;
            }
        }
    } else if (pc == 0x9ace0) {
        r[31] = 0x8009ace8u;
        *cycles = cpu_native_block(p, pc, 0x9ace8);
        p->ovr_resume = 0x8009b7ccu;
    } else if (pc == 0x9ace8) {
        *cycles = cpu_native_block(p, pc, 0x9acf0);
        p->ovr_resume = r[2] ? 0x8009acf0u : 0x8009ace0u;
    } else {
        *cycles = cpu_native_block(p, 0x9acf0, 0x9ad00) + 5;
        p->cycles = start + *cycles;
        bus_write8(p, 0x1f801040, (u8)r[19]);
        p->cycles = start;
        r[3] = psx_ram_r32(p, 0x800ac4bcu);
        r[2] = 128;
        *cycles += cpu_native_block(p, 0x9ad00, 0x9ad14) + 5;
        p->ovr_resume = 0x8009ad40u;
        if (r[3] == 3) {
            r[2] = (u32)-129;
            *cycles += cpu_native_block(p, 0x9ad14, 0x9ad1c);
            if (r[18] == 128) {
                r[3] = 0x1f801070; r[4] = 0x1f801040;
                *cycles += cpu_native_block(p, 0x9ad1c, 0x9ad30) + 10;
                p->cycles = start + *cycles;
                bus_write32(p, r[3], r[2]);
                *cycles += cpu_native_block(p, 0x9ad30, 0x9ad34) + 3;
                p->cycles = start + *cycles;
                r[2] = bus_read16(p, r[4] + 10) | 16;
                *cycles += cpu_native_block(p, 0x9ad34, 0x9ad40);
                p->cycles = start + *cycles;
                bus_write16(p, r[4] + 10, (u16)r[2]);
                p->cycles = start;
            }
        }
    }
    return true;
}

/* Timer 2 timeout used by the serial transfer. Mode reads acknowledge
 * sticky flags, so issue each device access at its original load cycle. */
static bool serial_timeout_slice(psx *p, u64 until, u64 *cycles)
{
    u64 start = p->cycles;
    u32 *r = p->cpu.r;
    if (!pad_window(p, until, 155) || (p->timers[2].mode & 0x30)) return false;
    u32 origin = psx_ram_r32(p, 0x800b91b4u);
    *cycles = cpu_native_block(p, 0x9b7cc, 0x9b7d8) + 3;
    p->cycles = start + *cycles;
    r[4] = timers_read(p, 0x1f801120) & 65535;
    *cycles += cpu_native_block(p, 0x9b7d8, 0x9b7f0) + 5;
    if ((s32)r[4] < (s32)origin) {
        *cycles += cpu_native_block(p, 0x9b7f0, 0x9b7f8) + 3;
        p->cycles = start + *cycles;
        u32 target = timers_read(p, 0x1f801128);
        *cycles += cpu_native_block(p, 0x9b7f8, 0x9b804);
        if (target) {
            *cycles += cpu_native_block(p, 0x9b804, 0x9b808) + 3;
            p->cycles = start + *cycles;
            r[4] += timers_read(p, 0x1f801128);
            *cycles += cpu_native_block(p, 0x9b808, 0x9b810);
        } else {
            r[4] += 65536;
            *cycles += cpu_native_block(p, 0x9b810, 0x9b814);
        }
    }
    *cycles += cpu_native_block(p, 0x9b814, 0x9b820) + 3;
    p->cycles = start + *cycles;
    bool divided = (timers_read(p, 0x1f801124) & 512) != 0;
    p->cycles = start;
    *cycles += cpu_native_block(p, 0x9b820, 0x9b830);
    *cycles += cpu_native_block(p, divided ? 0x9b84c : 0x9b830, divided ? 0x9b860 : 0x9b84c) + 10;
    *cycles += cpu_native_block(p, 0x9b860, 0x9b86c);
    s32 delta = (s32)(r[4] - origin);
    r[3] = psx_ram_r32(p, 0x800b91b8u);
    r[2] = (divided ? delta : delta >> 3) >= (s32)r[3];
    p->ovr_resume = r[31];
    return true;
}

static bool serial_timeout(psx *p, u64 *cycles)
{
    return ready(p) && serial_timeout_slice(p, p->next_event, cycles);
}

/* CD command completion. Leave the actual callback and timeout paths
 * at their own call boundaries. */
static bool cd_command_slice(psx *p, u64 until, u64 *cycles)
{
    u32 *r = p->cpu.r, pc = p->cpu.pc & 0x1fffff;
    /* The active slice is bounded independently of an interrupted
     * caller's stall. Reserve every cache line, including the helper
     * called by the middle path, before changing any state. */
    u64 bound = pc == 0x9eeb8 ? 62 : pc == 0x9ef64 ? 51 : 25;
    if (!pad_window(p, until, bound)) return false;
    *cycles = 0;
    if (pc == 0x9eeb8) {
        r[3] = (s32)psx_ram_r32(p, 0x800bb650u) < (s32)r[2];
        *cycles = cpu_native_block(p, pc, 0x9eed0) + 5;
        bool timeout = r[3] != 0;
        if (!timeout) {
            r[3] = psx_ram_r32(p, 0x800bb654u);
            psx_ram_w32(p, 0x800bb654u, r[3] + 1);
            r[1] = 0x800c0000u;
            r[2] = (s32)r[3] > 0x3c0000;
            *cycles += cpu_native_block(p, 0x9eed0, 0x9eefc) + 5;
        }
        p->ovr_resume = timeout || r[2] ? 0x8009eefcu : 0x8009ef64u;
        return true;
    }
    if (pc == 0x9ef64) {
        *cycles = cpu_native_block(p, pc, 0x9ef78);
        r[31] = 0x8009ef78u;
        r[2] = psx_ram_r16(p, 0x800aca0au);
        *cycles += cpu_native_block(p, 0xa0cf4, 0xa0d04) + 5;
        *cycles += cpu_native_block(p, 0x9ef78, 0x9ef80);
        p->ovr_resume = r[2] ? 0x8009ef80u : 0x8009f020u;
        return true;
    }
    if (!ram(r[18], 1, 1)) return false;
    r[2] = psx_ram_r8(p, r[18]);
    r[6] = r[22];
    *cycles = cpu_native_block(p, 0x9f020, 0x9f030) + 5;
    if (r[2]) p->ovr_resume = 0x8009f030u;
    else {
        r[4] = UINT32_MAX;
        r[31] = 0x8009eeb8u;
        *cycles += cpu_native_block(p, 0x9eeb0, 0x9eeb8);
        p->ovr_resume = 0x800a0990u;
    }
    return true;
}

static bool cd_command(psx *p, u64 *cycles)
{
    return ready(p) && cd_command_slice(p, p->next_event, cycles);
}

static bool local_words(u32 addr, u32 bytes)
{
    return ram(addr, bytes, 4) || (!(addr & 3) && addr - 0x1f800000u <= 1024 - bytes);
}

/* Packed terrain stream. A high bit introduces a face, whose edge flags
 * are read in pairs from the byte stored at sp+72. */
static bool terrain_edges(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, pc = p->cpu.pc & 0x1fffff, slot = r[29] + 72;
    if (!ready(p) || !local_words(slot, 4)) return false;
    *cycles = 0;
    while (p->next_event - p->cycles - *cycles >= 110) {
        if (pc == 0x65a08) {
            if (!ram(r[14], 1, 1)) break;
            r[19] = psx_ram_r8(p, r[14]++);
            *cycles += cpu_native_block(p, pc, 0x65a14) + 5;
            if ((s32)r[13] < 0) { pc = 0x65a14; break; }
            pc = 0x65aa8;
        } else if (pc == 0x65aa8) {
            u32 index = r[19] & 127, face = 0, flags = 0;
            if (r[19] & 128) {
                if (!ram(r[18], 68, 4)) break;
                face = psx_ram_r32(p, r[18] + 4) + index * 10;
                flags = psx_ram_r32(p, r[18] + 64) + index * 2;
                if (!ram(face, 4, 1) || !ram(flags, 1, 1)) break;
            }
            *cycles += cpu_native_block(p, pc, 0x65ab4);
            r[2] = r[19] & 128;
            pc = 0x65d94;
            if (r[2]) {
                r[19] = index;
                r[11] = face;
                r[4] = psx_ram_r8(p, face + 2);
                r[12] = r[4] == psx_ram_r8(p, face + 3) ? 3 : 4;
                r[2] = psx_ram_r8(p, flags);
                psx_ram_w32(p, slot, r[2]);
                r[3] = r[12] - 1; r[7] = 0;
                *cycles += cpu_native_block(p, 0x65ab4, r[12] == 3 ? 0x65af4 : 0x65af0) + 25;
                *cycles += cpu_native_block(p, 0x65af4, 0x65b00);
                pc = 0x65b00;
            }
        } else if (pc == 0x65b00) {
            r[25] = psx_ram_r32(p, slot);
            r[10] = (r[25] >> ((r[3] * 2) & 31)) & 3;
            r[2] = r[11] + r[3];
            *cycles += cpu_native_block(p, pc, 0x65b18) + (slot >= 0x1f800000 && slot < 0x1f800400 ? 1 : 5);
            if (r[10]) { pc = 0x65b18; break; }
            r[3] = r[7];
            *cycles += cpu_native_block(p, 0x65d80, 0x65d84);
            pc = 0x65d84;
        } else if (pc == 0x65d84) {
            ++r[7]; r[2] = (s32)r[7] < (s32)r[12];
            *cycles += cpu_native_block(p, pc, 0x65d94);
            pc = r[2] ? 0x65b00 : 0x65d94;
        } else {
            --r[13];
            *cycles += cpu_native_block(p, pc, 0x65da0);
            if ((s32)r[13] < 0) { pc = 0x65da0; break; }
            pc = 0x65a08;
        }
    }
    if (!*cycles) return false;
    p->ovr_resume = 0x80000000u | pc;
    return true;
}

/* Build opposite endpoints around a signed, packed XYZ position. */
static bool endpoints(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, sp = r[29], out = r[8], src = r[7], origin = r[18];
    bool first = p->cpu.pc == 0x80076bc8u;
    if (!ready(p) || p->next_event - p->cycles < (first ? 240u : 160u) ||
        !local_words(sp, 44) || !ram(out, 6, 2) ||
        (first && (!ram(src, 9, 2) || !ram(origin, 12, 4) ||
                   !separate(sp, 44, src, 9) || !separate(sp, 44, origin, 12) ||
                   !separate(sp, 44, 0x800af6d4u, 4)))) return false;
    bool scratch = sp - 0x1f800000u < 1024;
    u32 view = psx_ram_r32(p, 0x800af6d4u);
    if (!ram(view, 108, 4)) return false;
    if (first) {
        for (u32 i = 0; i < 3; ++i) {
            u32 delta = (u32)(s32)(s8)psx_ram_r8(p, src + 6 + i) << 1;
            u32 pos = (u32)(s32)(s16)psx_ram_r16(p, src + 2 * i) << 4;
            psx_ram_w32(p, sp + 32 + 4 * i, delta);
            psx_ram_w32(p, sp + 16 + 4 * i, pos + psx_ram_r32(p, origin + 4 * i));
            if (!i) r[6] = delta;
        }
    }
    r[5] = view;
    for (u32 i = 0; i < 3; ++i) {
        u32 pos = psx_ram_r32(p, sp + 16 + 4 * i);
        r[3] = psx_ram_r32(p, sp + 32 + 4 * i);
        r[4] = psx_ram_r32(p, view + 96 + 4 * i);
        u32 rel = (first ? pos + r[3] : pos - r[3]) - r[4];
        r[2] = (u32)((s32)rel >> 4) << 1;
        psx_ram_w16(p, out + 2 * i, (u16)r[2]);
    }
    if (first) {
        *cycles = cpu_native_block(p, 0x76bc8, 0x76c90) + (scratch ? 69 : 85);
        p->ovr_resume = 0x80076c90u;
    } else {
        r[2] = (s32)r[9] < 49;
        r[8] += 8;
        if (r[2]) r[6] = r[9] + 1;
        *cycles = cpu_native_block(p, 0x76d10, r[2] ? 0x76d88 : 0x76d84) + (scratch ? 26 : 50);
        p->ovr_resume = 0x80076d88u;
    }
    return true;
}

/* Signed per-element response limit and history update. Leave the
 * multiply/divide section on its own timing path. */
static bool response_limit(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, obj = r[17], item = r[5], dst = r[7];
    if (!ready(p) || !ram(item, 0x414, 4) || !ram(dst, 2, 2) ||
        p->next_event - p->cycles < 145) return false;
    if (p->cpu.pc == 0x80058ac0u) {
        u32 src = r[6], slot = r[29] + r[8] + 72;
        if (!ram(obj, 0x639, 4) || !ram(src, 4, 4) || !local_words(slot, 4)) return false;
        psx_ram_w8(p, obj + 0x638, 0);
        bool negative = (s32)psx_ram_r32(p, src) < 0;
        if (negative) psx_ram_w32(p, src, 0);
        u32 limit = psx_ram_r32(p, obj + 0x290), value = psx_ram_r32(p, src);
        u32 chosen = (s32)(limit - value) < 0 ? limit : value;
        r[4] = slot - 72;
        psx_ram_w16(p, dst, (u16)chosen);
        r[2] = (u32)(s32)(s16)chosen;
        r[3] = psx_ram_r32(p, obj + 0x290) - r[2];
        psx_ram_w32(p, slot, r[3]);
        *cycles = cpu_native_block(p, 0x58ac0, negative ? 0x58ad8 : 0x58ad4) + 30;
        *cycles += cpu_native_block(p, 0x58ad8, 0x58b1c);
        p->ovr_resume = r[3] ? 0x80058b1cu : 0x80058bbcu;
    } else {
        u32 value = psx_ram_r32(p, item + 0x410), bound = psx_ram_r32(p, item + 0x400);
        bool neg = (s32)value < 0, flip = neg != ((s32)bound < 0);
        r[3] = flip ? 0u - bound : bound;
        bool clamp = neg ? (s32)value < (s32)r[3] : (s32)r[3] < (s32)value;
        *cycles = cpu_native_block(p, 0x58bc4, 0x58bd4) + 15;
        if (neg) {
            *cycles += cpu_native_block(p, 0x58bd4, 0x58be4);
            *cycles += flip ? cpu_native_block(p, 0x58bec, 0x58bf8) : cpu_native_block(p, 0x58be4, 0x58bec);
        }
        else {
            *cycles += cpu_native_block(p, 0x58bf8, flip ? 0x58c0c : 0x58c08);
            *cycles += cpu_native_block(p, 0x58c0c, 0x58c10);
        }
        if (clamp) psx_ram_w32(p, item + 0x410, r[3]);
        *cycles += cpu_native_block(p, 0x58c10, clamp ? 0x58c1c : 0x58c18);
        *cycles += cpu_native_block(p, 0x58c1c, 0x58c40);
        psx_ram_w32(p, item + 0x2c4, (u32)(s32)(s16)psx_ram_r16(p, dst));
        r[7] += 2; r[8] += 4; r[6] += 4; r[5] += 4;
        r[2] = (s32)r[7] < (s32)(r[9] + 8);
        p->ovr_resume = r[2] ? 0x80058ac0u : 0x80058c40u;
    }
    return true;
}

/* A single producer flag is stable until dispatch. Include cold fetches
 * once, then charge one RAM byte load and four clocks per warm poll. */
static bool completion_slice(psx *p, u64 until, u64 *cost)
{
    u32 flag = p->cpu.r[28] + 0x530;
    if (!ram(flag, 1, 1) || p->cpu.pend_reg || p->cycles_per_instr != 1 ||
        p->cpu_overclock > 1 || (p->cpu.cop0[C0_SR] & 0x10000) ||
        until <= p->cycles || until - p->cycles < 9) return false;
    psx_cpu saved = p->cpu;
    *cost = cpu_native_block(p, 0x1ca10, 0x1ca20) + 5;
    u64 room = until - p->cycles;
    if (*cost > room) { p->cpu = saved; return false; }
    u32 complete = psx_ram_r8(p, flag);
    if (!complete) *cost += (room - *cost) / 9 * 9;
    p->cpu.r[2] = complete;
    p->ovr_resume = complete ? 0x8001ca20u : 0x8001ca10u;
    return true;
}

static bool completion_wait(psx *p, u64 *cost)
{
    return ready(p) && completion_slice(p, p->next_event, cost);
}

/* Leave the timer call and timeout recovery as independent boundaries. */
static bool watchdog(psx *p, u64 *cost)
{
    u32 *r = p->cpu.r;
    if (!ready(p)) return false;
    u64 room = p->next_event - p->cycles;
    if (p->cpu.pc == 0x800a3f64u) {
        if (room < 18 || !local_words(r[29] - 32, 32)) return false;
        r[29] -= 32;
        psx_ram_w32(p, r[29] + 24, r[31]);
        r[31] = 0x800a3f74u;
        r[4] = UINT32_MAX;
        *cost = cpu_native_block(p, 0xa3f64, 0xa3f74);
        p->ovr_resume = 0x800a0990u;
        return true;
    }
    /* 22 instructions, 15 load cycles and 47 cold fetch cycles. */
    if (room < 84 || !local_words(r[29], 32)) return false;
    bool expired = (s32)psx_ram_r32(p, 0x800adcacu) < (s32)r[2];
    *cost = cpu_native_block(p, 0xa3f74, 0xa3f8c) + 5;
    r[3] = expired;
    if (!expired) {
        r[3] = 0x800adcb0u;
        r[4] = psx_ram_r32(p, r[3]);
        psx_ram_w32(p, r[3], r[4] + 1);
        r[2] = (s32)r[4] > 0xf0000;
        *cost += cpu_native_block(p, 0xa3f8c, 0xa3fb8) + 5;
        expired = r[2] != 0;
    }
    if (expired) p->ovr_resume = 0x800a3fb8u;
    else {
        r[2] = 0;
        r[31] = psx_ram_r32(p, r[29] + 24);
        *cost += cpu_native_block(p, 0xa4094, 0xa40a8) +
                  (r[29] - 0x1f800000u < 1024 ? 1 : 5);
        r[29] += 32;
    }
    return true;
}

/* Copy the response in forward order, preserving aliases. */
static bool response_bytes(psx *p, u64 *cost)
{
    u32 *r = p->cpu.r, count = r[4] + 1;
    if (!ready(p) || !count || count > 8 || r[6] != UINT32_MAX ||
        !ram(r[3], count, 1) || !ram(r[5], count, 1)) return false;
    u64 room = p->next_event - p->cycles;
    *cost = 0;
    while (count && room - *cost >= (*cost ? 11u : 25u)) {
        *cost += cpu_native_block(p, 0x9e5e4, 0x9e5fc) + 5;
        r[2] = psx_ram_r8(p, r[5]++);
        psx_ram_w8(p, r[3]++, (u8)r[2]);
        --count;
    }
    if (!*cost) return false;
    r[4] = count - 1;
    p->ovr_resume = count ? 0x8009e5e4u : 0x8009e5fcu;
    return true;
}

/* Buffered input position uses 2048-byte sectors. Stop before refilling. */
static bool stream_distance(psx *p, u64 *cost)
{
    u32 *r = p->cpu.r;
    if ((p->cpu.pend_reg && p->cpu.pend_reg != 2) || p->stall ||
        p->cycles_per_instr != 1 || p->cpu_overclock > 1 ||
        (p->cpu.cop0[C0_SR] & 0x10000) || !ram(r[28] + 0x8b4, 4, 4) ||
        !ram(r[18], 4, 4) || p->next_event <= p->cycles ||
        p->next_event - p->cycles < 152 || p->next_event == UINT64_MAX) return false;
    u32 ctx = psx_ram_r32(p, r[28] + 0x8b4);
    if (!ram(ctx, 0x44c, 4)) return false;
    u32 buffered = ((psx_ram_r32(p, ctx + 0x448) - psx_ram_r32(p, ctx + 0x440)) << 11)
                   - psx_ram_r32(p, ctx + 0x444);
    if ((s32)buffered < 0) return false;
    p->cpu.pend_reg = 0;
    r[5] = ctx;
    r[4] = psx_ram_r32(p, ctx + 0x444);
    r[3] = buffered;
    r[2] = (s32)buffered < (s32)psx_ram_r32(p, r[18]);
    *cost = cpu_native_block(p, 0x98a80, 0x98aac) + cpu_native_block(p, 0x98ab0, 0x98ac4) + 25;
    p->ovr_resume = 0x80098b48u;
    if (!r[2]) return true;
    *cost += cpu_native_block(p, 0x98ac4, 0x98ad4) + 5;
    r[2] = 0;
    p->ovr_resume = 0x80098bf4u;
    if (psx_ram_r32(p, ctx + 0x43c)) return true;
    r[2] = ++r[16] > 4000000;
    *cost += cpu_native_block(p, 0x98ad4, 0x98aec);
    p->ovr_resume = 0x80098aecu;
    if (r[2]) return true;
    r[3] = ctx;
    r[2] = psx_ram_r32(p, ctx + 0x414);
    *cost += cpu_native_block(p, 0x98afc, 0x98b14) + 10;
    if (r[2]) {
        r[2] = psx_ram_r32(p, ctx + 0x424) < 2;
        *cost += cpu_native_block(p, 0x98b14, 0x98b28) + 5;
    }
    p->ovr_resume = r[2] ? 0x80098a80u : 0x80098b28u;
    return true;
}

/* Resolve both packed terrain indices before publishing the edge. */
static bool terrain_pair(psx *p, u64 *cost)
{
    u32 *r = p->cpu.r, sp = r[29], a = r[2], b = r[11] + r[7];
    if (!ready(p) || p->next_event - p->cycles < 128 ||
        !local_words(sp, 88) || !ram(r[18], 4, 4) ||
        !ram(a, 1, 1) || !ram(b, 1, 1)) return false;
    u32 table = psx_ram_r32(p, r[18]);
    a = table + 4 * psx_ram_r8(p, a);
    b = table + 4 * psx_ram_r8(p, b);
    if (!ram(a, 4, 4) || !ram(b, 4, 4)) return false;
    u32 first = psx_ram_r32(p, a), second = psx_ram_r32(p, b);
    r[5] = table;
    r[15] = psx_ram_r32(p, sp + 28);
    r[24] = psx_ram_r32(p, sp + 32);
    r[22] = psx_ram_r32(p, sp + 36);
    r[25] = psx_ram_r32(p, sp + 40);
    r[23] = (first & 1023) << 2;
    r[21] = (first >> 8) & 0x1ffc;
    r[4] = first >> 19;
    r[17] = r[4] & 0x1ffc;
    psx_ram_w32(p, sp + 84, (second & 1023) << 2);
    r[2] = second >> 8;
    r[20] = r[2] & 0x1ffc;
    r[3] = second >> 19;
    r[16] = r[3] & 0x1ffc;
    *cost = cpu_native_block(p, 0x65b18, 0x65b84) + 25 +
            (sp - 0x1f800000u < 1024 ? 4 : 20);
    p->ovr_resume = 0x80065b84u;
    return true;
}

/* Resolve the response selector using the table on the supplied disc. */
static bool response_selector(psx *p, u64 *cost)
{
    u32 *r = p->cpu.r, obj = r[17], sp = r[29];
    bool first = p->cpu.pc == 0x800584d0u;
    if (!ready(p) || p->next_event - p->cycles < 106 ||
        (!first && !ram(r[23]+0x63a,1,1)) ||
        !local_words(sp + 160, 4) || !ram(obj, 0x63b, 4) || !ram(r[30]+0x648, 4, 4))
        return false;
    u32 flags = psx_ram_r16(p, obj + 0x33a);
    if (flags & 0x70) return false;
    if (first) {
        r[23] = obj;
        r[21] = psx_ram_r32(p, sp + 160);
    }
    r[5] = psx_ram_r32(p, r[30] + 0x648);
    r[4] = (u32)(s32)(s16)psx_ram_r16(p, obj + 0x2dc);
    r[3] = psx_ram_r8(p, r[23] + 0x63a);
    *cost = cpu_native_block(p, first ? 0x584d0 : 0x584d8, 0x584f8) +
            cpu_native_block(p, 0x58538, 0x58540) +
            cpu_native_block(p, 0x5854c, 0x58564) + 20 +
            (first ? (sp + 160 - 0x1f800000u < 1024 ? 1 : 5) : 0);
    r[2] = 0x80010000u;
    p->ovr_resume = 0x800585a0u;
    if (r[3] < 17) {
        r[3] = 0x80011678u + 4 * r[3];
        r[2] = psx_ram_r32(p, r[3]);
        *cost += cpu_native_block(p, 0x58564, 0x58580) + 5;
        p->ovr_resume = r[2];
    }
    return true;
}

/* Each pass tests the signs of two oriented edge products. Keep the
 * resulting GTE state live for the following intersection calculation. */
static void edge_products(psx_gte *g, u32 ax, u32 ay, u32 bx, u32 by, u32 cx, u32 cy)
{
    gte_write_data(g, 11, ax);
    gte_write_ctrl(g, 2, ay);
    gte_write_ctrl(g, 4, bx);
    gte_write_data(g, 10, by);
    gte_write_data(g, 9, cx);
    gte_write_ctrl(g, 0, cy);
    gte_cross(g);
}

static bool terrain_sides(psx *p, u64 *cost)
{
    u32 *r = p->cpu.r;
    if (!ready(p) || !(p->cpu.cop0[C0_SR] & (1u << 30)) ||
        p->next_event - p->cycles < 165) return false;
    /* Restrict signed differences to the decoded terrain coordinate range. */
    if ((r[16] | r[17] | r[20] | r[21] | r[22] | r[24] | r[25] | r[15]) > 8191)
        return false;
    *cost = 0;
    for (unsigned side = 0; side < 2; ++side) {
        u32 pc = side ? 0x65be4 : 0x65b84;
        if (!side)
            edge_products(&p->gte, r[16]-r[17], r[24]-r[21], r[20]-r[21],
                          r[15]-r[17], r[17]-r[22], r[21]-r[25]);
        else
            edge_products(&p->gte, r[22]-r[15], r[21]-r[24], r[25]-r[24],
                          r[17]-r[15], r[15]-r[16], r[24]-r[20]);
        r[8] = gte_read_data(&p->gte, 25);
        r[9] = gte_read_data(&p->gte, 26);
        *cost += cpu_native_block(p, pc, pc+80) + 6;
        if (side) r[2] = 0;
        if (!r[8]) continue;
        r[8] ^= r[9];
        *cost += cpu_native_block(p, pc+80, pc+88);
        if (!r[9]) continue;
        *cost += cpu_native_block(p, pc+88, pc+96);
        r[2] = 1;
        if (!(r[8] >> 31)) break;
        if (side) {
            r[2] = 0;
            *cost += cpu_native_block(p, 0x65c44, 0x65c48);
        }
    }
    *cost += cpu_native_block(p, 0x65c48, 0x65c50);
    r[3] = r[7];
    p->ovr_resume = r[2] ? 0x80065d84u : 0x80065c50u;
    return true;
}

/* The bank selection changes only CD index. Do not acknowledge the IRQ
 * or consume any response FIFO bytes before the caller handles the result. */
static bool cd_status_slice(psx *p, u64 until, u64 *cost)
{
    u32 *r = p->cpu.r, sp = r[29] - 48;
    if (until <= p->cycles || until - p->cycles < 128 || p->cpu.pend_reg ||
        p->cycles_per_instr != 1 || p->cpu_overclock > 1 ||
        (p->cpu.cop0[C0_SR] & 0x10000) || !ram(sp,48,4) ||
        !separate(sp,48,0x800ac84cu,8) ||
        psx_ram_r32(p,0x800ac84cu) != 0x1f801800 ||
        psx_ram_r32(p,0x800ac850u) != 0x1f801803) return false;
    u64 start = p->cycles;
    psx_ram_w32(p, sp+40, r[31]);
    psx_ram_w32(p, sp+36, r[17]);
    psx_ram_w32(p, sp+32, r[16]);
    r[29] = sp;
    r[3] = 0x1f801800;
    r[4] = 0x1f801803;
    *cost = cpu_native_block(p, 0x9e1f0, 0x9e210) + 5;
    p->cycles = start + *cost;
    bus_write8(p, r[3], 1);
    *cost += cpu_native_block(p, 0x9e210, 0x9e220) + 13;
    p->cycles = start + *cost;
    r[2] = bus_read8(p, r[4]) & 7;
    p->cycles = start;
    psx_ram_w8(p, sp+16, (u8)r[2]);
    *cost += cpu_native_block(p, 0x9e220, 0x9e23c) + 5;
    r[17] = 0;
    if (r[2]) p->ovr_resume = 0x8009e23cu;
    else {
        *cost += cpu_native_block(p, 0x9e73c, 0x9e754) + 15;
        r[17] = psx_ram_r32(p, sp+36);
        r[29] += 48;
        p->ovr_resume = r[31];
    }
    return true;
}

static bool cd_status_check(psx *p, u64 *cost)
{
    return ready(p) && cd_status_slice(p, p->next_event, cost);
}

/* Publish four response selectors for the next update. */
static bool response_history(psx *p, u64 *cost)
{
    u32 *r = p->cpu.r;
    if (!ready(p) || r[18] || !ram(r[17]+0x63a,8,1) ||
        p->next_event - p->cycles < 64) return false;
    *cost = cpu_native_block(p, 0x59510, 0x59514);
    for (unsigned i = 0; i < 4; ++i) {
        r[3] = psx_ram_r8(p, r[17] + 0x63a + i);
        psx_ram_w8(p, r[17] + 0x63e + i, (u8)r[3]);
        *cost += cpu_native_block(p, 0x59514, 0x5952c) + 5;
    }
    r[18] = 4;
    r[2] = r[17] + 4;
    p->ovr_resume = 0x8005952cu;
    return true;
}

void nr_register_race_paths(psx *p)
{
    static const struct {
        u32 entry, size, crc;
        const char *name;
        psx_native_fn fn;
        u32 sites[7];
    } paths[] = {
        {0x65b84,204,0x0022d3a4,"TerrainSides",terrain_sides,{0x65b84}},
        {0x9e1f0,1380,0x2780453d,"CdStatusCheck",cd_status_check,{0x9e1f0}},
        {0x59510,28,0x276ce728,"ResponseHistory",response_history,{0x59510}},
        {0x1ca10,16,0x7c7ea234,"CompletionWait",completion_wait,{0x1ca10}},
        {0xa3f64,324,0xe2725454,"Watchdog",watchdog,{0xa3f64,0xa3f74}},
        {0x65b18,108,0x24588cf0,"TerrainPair",terrain_pair,{0x65b18}},
        {0x584d0,176,0xc2d92854,"ResponseSelector",response_selector,{0x584d0,0x584d8}},
        {0x98a80,200,0x20665ae5,"StreamDistance",stream_distance,{0x98a80}},
        {0x9e5e4,24,0x72f2b6db,"ResponseBytes",response_bytes,{0x9e5e4}},
        {0x9b7cc,160,0x58d94b66,"SerialTimeout",serial_timeout,{0x9b7cc}},
        {0x9eeb0,76,0xee4c006a,"CdCommand",cd_command,{0x9eeb8}},
        {0x9ef64,28,0xc0cc48ca,"CdCommand",cd_command,{0x9ef64}},
        {0x9f010,32,0x76bb9740,"CdCommand",cd_command,{0x9f020}},
        {0x65a08,920,0x42fc6f5b,"TerrainEdges",terrain_edges,{0x65a08,0x65aa8,0x65b00,0x65d84,0x65d94}},
        {0x76bc8,200,0x56ef9fdf,"Endpoints",endpoints,{0x76bc8}},
        {0x76d10,120,0x7a236369,"Endpoints",endpoints,{0x76d10}},
        {0x58ac0,384,0xa92934aa,"ResponseLimit",response_limit,{0x58ac0,0x58bc4}},
        {0x16190,208,0x53a9e8e9,"ProjectScaledLoop",projected_vertices,{0x161cc}},
        {0x90984,260,0x2f73be78,"TextLookup",text_lookup,{0x90984,0x909a4,0x909c8,0x90a0c,0x90a48,0x90a60}},
        {0x447b8,396,0x87edb356,"SpritePacket",sprite_packet,{0x447b8,0x4483c}},
        {0x94510,2240,0x0907b57b,"DitherGroup",dither_group,{0x94510,0x94534,0x9474c,0x9496c,0x94b80}},
        {0x9fd20,256,0xdb0aa45a,"DiscTransfer",disc_transfer,{0x9fd20,0x9fdac,0x9fdd0,0x9fdf4,0x9fe08}},
        {0x9ab20,636,0xdbe7fa96,"PadIo",pad_io,{0x9ab80,0x9ab9c,0x9acb4,0x9ace0,0x9ace8,0x9acf0}},
        {0x9ab20,636,0xdbe7fa96,"PadStart",pad_start,{0x9ab20}},
        {0x9ab20,636,0xdbe7fa96,"PadFinish",pad_finish,{0x9ad40,0x9ad80}},
        {0x9ab20,636,0xdbe7fa96,"PadWait",pad_wait,{0x9ac2c}}
    };
    for (unsigned i = 0; i < NR_ARRAY_COUNT(paths); ++i) {
        if (nr_crc32(0, p->ram + paths[i].entry, paths[i].size) != paths[i].crc) continue;
        if (paths[i].fn == cd_command && (nr_crc32(0, p->ram + 0xa0cf4, 16) != 0xa24c22f7 ||
            nr_crc32(0, p->ram + 0x9eeb0, 76) != 0xee4c006a)) continue;
        if (paths[i].fn == sprite_packet && nr_crc32(0, p->ram + 0x44158, 36) != 0xcf83a813) continue;
        for (unsigned j = 0; paths[i].sites[j]; ++j) {
            int before = p->novr;
            psx_override_add(p, 0x80000000u | paths[i].sites[j], paths[i].fn, paths[i].name, false);
            if (paths[i].fn == serial_timeout && p->novr > before)
                p->ovr[before].slice_poll = serial_timeout_slice;
            if (paths[i].fn == cd_command && p->novr > before)
                p->ovr[before].slice_poll = cd_command_slice;
            if (paths[i].fn == cd_status_check && p->novr > before)
                p->ovr[before].slice_poll = cd_status_slice;
            if (paths[i].fn == completion_wait && p->novr > before)
                p->ovr[before].slice_poll = completion_slice;
            if (paths[i].sites[j] == 0x9fdf4 && p->novr > before)
                p->ovr[before].slice_poll = disc_poll_slice;
            if (paths[i].fn == pad_wait && p->novr > before) {
                p->ovr[before].slice_poll = pad_wait_slice;
                p->ovr[before].resume_poll = pad_wait_resume;
                p->ovr[before].resume_end = 0x8009acb4u;
                for (u32 pc = 0x9ac30; pc < 0x9acb4; pc += 4)
                    p->ovr_bitmap[pc >> 5] |= (u8)(1u << ((pc >> 2) & 7));
            }
            if (paths[i].fn == pad_start && p->novr > before)
                p->ovr[before].slice_poll = pad_start_slice;
            if (paths[i].fn == pad_finish && p->novr > before)
                p->ovr[before].slice_poll = pad_finish_slice;
        }
    }
}
