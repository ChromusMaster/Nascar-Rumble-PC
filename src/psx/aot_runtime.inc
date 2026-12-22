/* Private AOT execution. A word mismatch must never invoke the decoder. */
#include "aot.h"

void aot_missing(psx *p)
{
    psx_halt(p, "Uncompiled or modified code at %08X", p->cpu.pc);
    p->stop = true;
}

bool aot_begin(psx *p, u32 expected)
{
    psx_cpu *c = &p->cpu;
    u32 word, cpi = p->cycles_per_instr ? p->cycles_per_instr : 1;
    if ((c->pc & 0x1fffffffu) >= 0x800000u || !fetch(p, c->pc, &word) || word != expected) {
        aot_missing(p);
        return false;
    }
#ifdef NR_AUDIT
    audit_transition(c);
#endif
    c->last_instr = expected;
    c->cur_pc = c->pc;
    c->in_delay = c->branch;
    c->branch = false;
    c->pc = c->next_pc;
    c->next_pc += 4;
    if (p->cpu_overclock <= 1 || ++p->oc_count >= p->cpu_overclock) {
        p->oc_count = 0;
        p->cycles += cpi;
    }
    if (p->pcprof && p->pcprof->exact) {
        ++p->pcprof->aot_steps;
        ++p->pcprof->pc.hits[(c->cur_pc & (PSX_RAM_SIZE - 1)) >> 2];
    }
    p->cycles += (c->cur_pc & 0xe0000000u) == 0xa0000000u ? 3 : icache_cost(c, c->cur_pc);
    return true;
}

/* Leave sequential code at every scheduler, interrupt or override boundary. */
bool aot_next(psx *p, u64 until, u32 pc)
{
    psx_cpu *c = &p->cpu;
    u32 phys = c->pc & 0x1fffffffu;
    if (phys != pc || p->stop || p->cycles >= until || p->cycles >= p->next_event) return false;
    if ((c->cop0[C0_SR] & 1) && (c->cop0[C0_SR] & c->cop0[C0_CAUSE] & 0xff00u)) return false;
#ifdef NR_AUDIT
    audit_pc(p);
#endif
    if (c->branch) return true;
    if (p->stall && c->pc == p->stall_pc) return false;
    return !p->ovr_bitmap || !(p->ovr_bitmap[phys >> 5] & (1u << ((phys >> 2) & 7)));
}

/* Source operands are evaluated before the previous load retires. */
void aot_finish(psx_cpu *c)
{
    if (c->pend_reg) c->r[c->pend_reg] = c->pend_val;
    c->pend_reg = 0;
    c->r[0] = 0;
}

void aot_write(psx_cpu *c, u32 d, u32 v)
{
    aot_finish(c);
    if (d) c->r[d] = v;
}

void aot_load(psx_cpu *c, u32 d, u32 v)
{
    if (c->pend_reg == d) c->pend_reg = 0;
    aot_finish(c);
    if (d) { c->pend_reg = d; c->pend_val = v; }
}

void aot_checked(psx *p, u32 d, u32 a, u32 b, bool sub)
{
    s64 v = (s64)(s32)a + (sub ? -(s64)(s32)b : (s64)(s32)b);
    if (v > 2147483647 || v < -2147483647-1) {
        aot_finish(&p->cpu);
        cpu_exception(p, EXC_OV);
    } else aot_write(&p->cpu, d, (u32)v);
}

void aot_wait(psx *p) { stall_muldiv(p); }
void aot_cop_read(psx *p, u32 t, u32 d) { aot_load(&p->cpu, t, t ? cop0_read(p, d) : 0); }
void aot_cop_write(psx *p, u32 d, u32 b) { cop0_write(p, d, b); aot_finish(&p->cpu); }

void aot_rfe(psx *p)
{
    u32 sr = p->cpu.cop0[C0_SR];
    p->cpu.cop0[C0_SR] = (sr & ~15u) | ((sr >> 2) & 15u);
    psx_update_irq(p);
    aot_finish(&p->cpu);
}

bool aot_gte(psx *p)
{
    psx_cpu *c = &p->cpu;
    if (c->cop0[C0_SR] & (1u << 30)) return true;
    aot_finish(c);
    c->cop0[C0_CAUSE] = (c->cop0[C0_CAUSE] & ~0x30000000u) | 0x20000000u;
    cpu_exception(p, EXC_CPU);
    return false;
}

void aot_lb(psx *p, u32 a, u32 t)
{
    psx_cpu *c = &p->cpu;
    if (c->cop0[C0_SR] & 0x10000) { aot_finish(c); return; }
    p->cycles += load_cost(a, 1);
    aot_load(c, t, t ? (u32)(s32)(s8)bus_read8(p, a) : 0);
}

void aot_lbu(psx *p, u32 a, u32 t)
{
    psx_cpu *c = &p->cpu;
    if (c->cop0[C0_SR] & 0x10000) { aot_finish(c); return; }
    p->cycles += load_cost(a, 1);
    aot_load(c, t, t ? bus_read8(p, a) : 0);
}

void aot_lh(psx *p, u32 a, u32 t)
{
    psx_cpu *c = &p->cpu;
    if (a & 1) { aot_finish(c); address_error(p, EXC_ADEL, a); return; }
    if (c->cop0[C0_SR] & 0x10000) { aot_finish(c); return; }
    p->cycles += load_cost(a, 2);
    aot_load(c, t, t ? (u32)(s32)(s16)bus_read16(p, a) : 0);
}

void aot_lhu(psx *p, u32 a, u32 t)
{
    psx_cpu *c = &p->cpu;
    if (a & 1) { aot_finish(c); address_error(p, EXC_ADEL, a); return; }
    if (c->cop0[C0_SR] & 0x10000) { aot_finish(c); return; }
    p->cycles += load_cost(a, 2);
    aot_load(c, t, t ? bus_read16(p, a) : 0);
}

void aot_lw(psx *p, u32 a, u32 t)
{
    psx_cpu *c = &p->cpu;
    if (a & 3) { aot_finish(c); address_error(p, EXC_ADEL, a); return; }
    if (c->cop0[C0_SR] & 0x10000) { aot_finish(c); return; }
    p->cycles += load_cost(a, 4);
    aot_load(c, t, t ? bus_read32(p, a) : 0);
}

void aot_lwl(psx *p, u32 a, u32 t)
{
    psx_cpu *c = &p->cpu;
    if (c->cop0[C0_SR] & 0x10000) { aot_finish(c); return; }
    p->cycles += load_cost(a, 4);
    u32 v = bus_read32(p, a & ~3u), s = (a & 3) * 8;
    u32 r = t && c->pend_reg == t ? c->pend_val : c->r[t];
    aot_load(c, t, (r & (0xffffffu >> s)) | (v << (24 - s)));
}

void aot_lwr(psx *p, u32 a, u32 t)
{
    psx_cpu *c = &p->cpu;
    if (c->cop0[C0_SR] & 0x10000) { aot_finish(c); return; }
    p->cycles += load_cost(a, 4);
    u32 v = bus_read32(p, a & ~3u), s = (a & 3) * 8;
    u32 r = t && c->pend_reg == t ? c->pend_val : c->r[t];
    aot_load(c, t, (r & (0xffffff00u << (24 - s))) | (v >> s));
}

void aot_lwc2(psx *p, u32 a, u32 t)
{
    psx_cpu *c = &p->cpu;
    if (a & 3) { aot_finish(c); address_error(p, EXC_ADEL, a); return; }
    if (c->cop0[C0_SR] & 0x10000) { aot_finish(c); return; }
    p->cycles += load_cost(a, 4);
    gte_write_data(&p->gte, (int)t, bus_read32(p, a));
    aot_finish(c);
}

void aot_swc2(psx *p, u32 a, u32 t)
{
    psx_cpu *c = &p->cpu;
    if (a & 3) { aot_finish(c); address_error(p, EXC_ADES, a); return; }
    if (c->cop0[C0_SR] & 0x10000) { aot_finish(c); return; }
    bus_write32(p, a, gte_read_data(&p->gte, (int)t));
    aot_finish(c);
}

void aot_sb(psx *p, u32 a, u32 t)
{
    psx_cpu *c = &p->cpu;
    if (c->cop0[C0_SR] & 0x10000) { aot_finish(c); return; }
    bus_write8(p, a, (u8)t);
    aot_finish(c);
}

void aot_sh(psx *p, u32 a, u32 t)
{
    psx_cpu *c = &p->cpu;
    if (a & 1) { aot_finish(c); address_error(p, EXC_ADES, a); return; }
    if (c->cop0[C0_SR] & 0x10000) { aot_finish(c); return; }
    bus_write16(p, a, (u16)t);
    aot_finish(c);
}

void aot_sw(psx *p, u32 a, u32 t)
{
    psx_cpu *c = &p->cpu;
    if (a & 3) { aot_finish(c); address_error(p, EXC_ADES, a); return; }
    if (c->cop0[C0_SR] & 0x10000) { aot_finish(c); return; }
    bus_write32(p, a, (u32)t);
    aot_finish(c);
}

void aot_swl(psx *p, u32 a, u32 t)
{
    psx_cpu *c = &p->cpu;
    if (c->cop0[C0_SR] & 0x10000) { aot_finish(c); return; }
    u32 v = bus_read32(p, a & ~3u), s = (a & 3) * 8;
    bus_write32(p, a & ~3u, (v & (0xffffff00u << s)) | (t >> (24 - s)));
    aot_finish(c);
}

void aot_swr(psx *p, u32 a, u32 t)
{
    psx_cpu *c = &p->cpu;
    if (c->cop0[C0_SR] & 0x10000) { aot_finish(c); return; }
    u32 v = bus_read32(p, a & ~3u), s = (a & 3) * 8;
    bus_write32(p, a & ~3u, (v & (0xffffffu >> (24 - s))) | (t << s));
    aot_finish(c);
}

void aot_mul(psx *p, u32 vs, u32 vt)
{
    psx_cpu *c = &p->cpu;
    s64 r = (s64)(s32)vs * (s64)(s32)vt;
    c->hi = (u32)((u64)r >> 32); c->lo = (u32)r;
    c->muldiv_ready = p->cycles + (u64)mult_cycles(vs, true);
    aot_finish(c);
}

void aot_mulu(psx *p, u32 vs, u32 vt)
{
    psx_cpu *c = &p->cpu;
    u64 r = (u64)vs * (u64)vt;
    c->hi = (u32)(r >> 32); c->lo = (u32)r;
    c->muldiv_ready = p->cycles + (u64)mult_cycles(vs, false);
    aot_finish(c);
}

void aot_div(psx *p, u32 vs, u32 vt)
{
    psx_cpu *c = &p->cpu;
    s32 n = (s32)vs, d = (s32)vt;
    if (d == 0) { c->hi = (u32)n; c->lo = (n >= 0) ? 0xFFFFFFFFu : 1u; }
    else if ((u32)n == 0x80000000u && d == -1) { c->hi = 0; c->lo = 0x80000000u; }
    else { c->lo = (u32)(n / d); c->hi = (u32)(n % d); }
    c->muldiv_ready = p->cycles + 36;
    aot_finish(c);
}

void aot_divu(psx *p, u32 vs, u32 vt)
{
    psx_cpu *c = &p->cpu;
    if (vt == 0) { c->hi = vs; c->lo = 0xFFFFFFFFu; }
    else { c->lo = vs / vt; c->hi = vs % vt; }
    c->muldiv_ready = p->cycles + 36;
    aot_finish(c);
}
