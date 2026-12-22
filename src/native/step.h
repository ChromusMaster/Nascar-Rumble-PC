/* Instruction-level models of the native race routines ("Passo").
 *
 * A native routine computes its whole result at once, so it has no state
 * for the middle of the original code. When an interrupt or a device event
 * falls inside a call, these models run the routine one original
 * instruction at a time, with the interpreter's exact semantics and timing:
 * load and branch delay slots, instruction cache, load, multiply/divide
 * and GTE costs. The CPU loop keeps servicing events and interrupts between
 * instructions, so no call has to fall back to the interpreter.
 *
 * The repository holds no game code: step_ranges.c lists the covered
 * address ranges and the CRC32 of the expected code. At registration
 * step.c decodes the instructions already loaded from the user's disc into
 * a table of these helpers. A covered word that changes later (a mod, a
 * cheat) is decoded again before it runs.
 *
 * Every helper returns false, before changing any state, when the
 * instruction would raise an exception; the interpreter then executes it.
 * nr_step_check (tests/test_steps.c) compares every covered instruction
 * with the interpreter on random states. */
#ifndef NR_STEP_H
#define NR_STEP_H

#include "../psx/psx.h"

typedef struct {
    psx *p;
    psx_cpu *c;
    u32 ld_reg, ld_val; /* load completing after the current instruction */
} nr_step;

typedef struct {
    u32 start, end; /* [start, end), KSEG0 addresses */
    u32 crc;        /* CRC32 of the original code in the range */
} nr_step_range;

enum {
    ZERO, AT, V0, V1, A0, A1, A2, A3, T0, T1, T2, T3, T4, T5, T6, T7,
    S0, S1, S2, S3, S4, S5, S6, S7, T8, T9, K0, K1, GP, SP, FP, RA
};

extern const nr_step_range nr_step_ranges[];
extern const unsigned nr_step_range_count;

/* Decodes the covered ranges whose code matches. Returns the instructions
 * covered (SYSCALL and BREAK stay with the interpreter). */
unsigned nr_register_steps(psx *p);
/* Runs covered instructions from the current PC up to `until`, stopping at
 * native entry points, interrupts and events. Returns false when not even
 * the first instruction could run. */
bool nr_step_run(psx *p, u64 until);
/* One instruction at the current PC (tests). */
bool nr_step_one(psx *p);
/* Total instructions run by the models since registration. */
u64 nr_step_count(void);

/* ------------------------------------------------------------ helpers */

static inline u32 st_r(const nr_step *s, unsigned r) { return s->c->r[r]; }

/* Mirrors the interpreter's work before executing an instruction: delay
 * bookkeeping, base CPI and instruction cache. */
static inline void st_begin(nr_step *s)
{
    psx_cpu *c = s->c;
    u32 pc = c->pc;
    c->last_instr = psx_ram_r32(s->p, pc);
    c->cur_pc = pc;
    c->in_delay = c->branch;
    c->branch = false;
    c->pc = c->next_pc;
    c->next_pc += 4;
    s->ld_reg = c->pend_reg;
    s->ld_val = c->pend_val;
    c->pend_reg = 0;
    s->p->cycles += cpu_native_block(s->p, pc, pc + 4);
}

static inline bool st_end(nr_step *s)
{
    if (s->ld_reg) s->c->r[s->ld_reg] = s->ld_val;
    s->c->r[0] = 0;
    return true;
}

static inline void st_set(nr_step *s, unsigned r, u32 v)
{
    s->c->r[r] = v;
    if (s->ld_reg == r) s->ld_reg = 0;
}

static inline void st_delay(nr_step *s, unsigned r, u32 v)
{
    if (!r) return;
    if (s->ld_reg == r) s->ld_reg = 0;
    s->c->pend_reg = r;
    s->c->pend_val = v;
}

#define ST_ALU(name, expr) \
    static inline bool name(nr_step *s, unsigned rd, unsigned rs, unsigned rt) \
    { u32 vs = st_r(s, rs), vt = st_r(s, rt); st_begin(s); st_set(s, rd, (expr)); return st_end(s); }
ST_ALU(st_addu, vs + vt)
ST_ALU(st_subu, vs - vt)
ST_ALU(st_and, vs & vt)
ST_ALU(st_or, vs | vt)
ST_ALU(st_xor, vs ^ vt)
ST_ALU(st_nor, ~(vs | vt))
ST_ALU(st_slt, (u32)((s32)vs < (s32)vt))
ST_ALU(st_sltu, (u32)(vs < vt))
#undef ST_ALU

static inline bool st_add(nr_step *s, unsigned rd, unsigned rs, unsigned rt)
{
    u32 vs = st_r(s, rs), vt = st_r(s, rt), r = vs + vt;
    if (((vs ^ r) & (vt ^ r)) & 0x80000000u) return false;
    st_begin(s); st_set(s, rd, r); return st_end(s);
}

static inline bool st_sub(nr_step *s, unsigned rd, unsigned rs, unsigned rt)
{
    u32 vs = st_r(s, rs), vt = st_r(s, rt), r = vs - vt;
    if (((vs ^ vt) & (vs ^ r)) & 0x80000000u) return false;
    st_begin(s); st_set(s, rd, r); return st_end(s);
}

/* Shifts: st_sll(s, rd, rt, sa); variable shifts take rs last. */
static inline bool st_sll(nr_step *s, unsigned rd, unsigned rt, unsigned sa)
{ u32 vt = st_r(s, rt); st_begin(s); st_set(s, rd, vt << sa); return st_end(s); }
static inline bool st_srl(nr_step *s, unsigned rd, unsigned rt, unsigned sa)
{ u32 vt = st_r(s, rt); st_begin(s); st_set(s, rd, vt >> sa); return st_end(s); }
static inline bool st_sra(nr_step *s, unsigned rd, unsigned rt, unsigned sa)
{ u32 vt = st_r(s, rt); st_begin(s); st_set(s, rd, (u32)((s32)vt >> sa)); return st_end(s); }
static inline bool st_sllv(nr_step *s, unsigned rd, unsigned rt, unsigned rs)
{ u32 vt = st_r(s, rt), vs = st_r(s, rs); st_begin(s); st_set(s, rd, vt << (vs & 31)); return st_end(s); }
static inline bool st_srlv(nr_step *s, unsigned rd, unsigned rt, unsigned rs)
{ u32 vt = st_r(s, rt), vs = st_r(s, rs); st_begin(s); st_set(s, rd, vt >> (vs & 31)); return st_end(s); }
static inline bool st_srav(nr_step *s, unsigned rd, unsigned rt, unsigned rs)
{ u32 vt = st_r(s, rt), vs = st_r(s, rs); st_begin(s); st_set(s, rd, (u32)((s32)vt >> (vs & 31))); return st_end(s); }
static inline bool st_nop(nr_step *s) { return st_sll(s, ZERO, ZERO, 0); }

/* Immediates: signed for addi/addiu/slti/sltiu, zero-extended otherwise. */
static inline bool st_addi(nr_step *s, unsigned rt, unsigned rs, s32 imm)
{
    u32 vs = st_r(s, rs), si = (u32)imm, r = vs + si;
    if (((vs ^ r) & (si ^ r)) & 0x80000000u) return false;
    st_begin(s); st_set(s, rt, r); return st_end(s);
}
static inline bool st_addiu(nr_step *s, unsigned rt, unsigned rs, s32 imm)
{ u32 vs = st_r(s, rs); st_begin(s); st_set(s, rt, vs + (u32)imm); return st_end(s); }
static inline bool st_slti(nr_step *s, unsigned rt, unsigned rs, s32 imm)
{ u32 vs = st_r(s, rs); st_begin(s); st_set(s, rt, (u32)((s32)vs < imm)); return st_end(s); }
static inline bool st_sltiu(nr_step *s, unsigned rt, unsigned rs, s32 imm)
{ u32 vs = st_r(s, rs); st_begin(s); st_set(s, rt, (u32)(vs < (u32)imm)); return st_end(s); }
static inline bool st_andi(nr_step *s, unsigned rt, unsigned rs, u32 imm)
{ u32 vs = st_r(s, rs); st_begin(s); st_set(s, rt, vs & imm); return st_end(s); }
static inline bool st_ori(nr_step *s, unsigned rt, unsigned rs, u32 imm)
{ u32 vs = st_r(s, rs); st_begin(s); st_set(s, rt, vs | imm); return st_end(s); }
static inline bool st_xori(nr_step *s, unsigned rt, unsigned rs, u32 imm)
{ u32 vs = st_r(s, rs); st_begin(s); st_set(s, rt, vs ^ imm); return st_end(s); }
static inline bool st_lui(nr_step *s, unsigned rt, u32 imm)
{ st_begin(s); st_set(s, rt, imm << 16); return st_end(s); }

/* Multiply and divide. */
static inline bool st_mult(nr_step *s, unsigned rs, unsigned rt)
{
    u32 vs = st_r(s, rs), vt = st_r(s, rt);
    s64 r = (s64)(s32)vs * (s64)(s32)vt;
    st_begin(s);
    s->c->hi = (u32)((u64)r >> 32); s->c->lo = (u32)r;
    s->c->muldiv_ready = s->p->cycles + cpu_step_mult_cost(vs, true);
    return st_end(s);
}
static inline bool st_multu(nr_step *s, unsigned rs, unsigned rt)
{
    u32 vs = st_r(s, rs), vt = st_r(s, rt);
    u64 r = (u64)vs * (u64)vt;
    st_begin(s);
    s->c->hi = (u32)(r >> 32); s->c->lo = (u32)r;
    s->c->muldiv_ready = s->p->cycles + cpu_step_mult_cost(vs, false);
    return st_end(s);
}
static inline bool st_div(nr_step *s, unsigned rs, unsigned rt)
{
    s32 n = (s32)st_r(s, rs), d = (s32)st_r(s, rt);
    st_begin(s);
    if (d == 0) { s->c->hi = (u32)n; s->c->lo = n >= 0 ? 0xFFFFFFFFu : 1u; }
    else if ((u32)n == 0x80000000u && d == -1) { s->c->hi = 0; s->c->lo = 0x80000000u; }
    else { s->c->lo = (u32)(n / d); s->c->hi = (u32)(n % d); }
    s->c->muldiv_ready = s->p->cycles + 36;
    return st_end(s);
}
static inline bool st_divu(nr_step *s, unsigned rs, unsigned rt)
{
    u32 n = st_r(s, rs), d = st_r(s, rt);
    st_begin(s);
    if (d == 0) { s->c->hi = n; s->c->lo = 0xFFFFFFFFu; }
    else { s->c->lo = n / d; s->c->hi = n % d; }
    s->c->muldiv_ready = s->p->cycles + 36;
    return st_end(s);
}
static inline bool st_mfhi(nr_step *s, unsigned rd)
{ st_begin(s); cpu_step_wait_muldiv(s->p); st_set(s, rd, s->c->hi); return st_end(s); }
static inline bool st_mflo(nr_step *s, unsigned rd)
{ st_begin(s); cpu_step_wait_muldiv(s->p); st_set(s, rd, s->c->lo); return st_end(s); }
static inline bool st_mthi(nr_step *s, unsigned rs)
{ u32 vs = st_r(s, rs); st_begin(s); s->c->hi = vs; return st_end(s); }
static inline bool st_mtlo(nr_step *s, unsigned rs)
{ u32 vs = st_r(s, rs); st_begin(s); s->c->lo = vs; return st_end(s); }

/* Branches take the target printed by the disassembler (address of the
 * branch + 4 + offset). The offset is applied to the PC after the delay
 * bookkeeping, exactly as the interpreter does. */
static inline bool st_branch(nr_step *s, bool cond, u32 target)
{
    u32 here = s->c->pc & 0x1fffffffu; /* the same offset through any segment */
    st_begin(s);
    s->c->branch = true;
    if (cond) s->c->next_pc = s->c->pc + ((target & 0x1fffffffu) - (here + 4));
    return st_end(s);
}
static inline bool st_beq(nr_step *s, unsigned rs, unsigned rt, u32 target)
{ return st_branch(s, st_r(s, rs) == st_r(s, rt), target); }
static inline bool st_bne(nr_step *s, unsigned rs, unsigned rt, u32 target)
{ return st_branch(s, st_r(s, rs) != st_r(s, rt), target); }
static inline bool st_blez(nr_step *s, unsigned rs, u32 target)
{ return st_branch(s, (s32)st_r(s, rs) <= 0, target); }
static inline bool st_bgtz(nr_step *s, unsigned rs, u32 target)
{ return st_branch(s, (s32)st_r(s, rs) > 0, target); }
static inline bool st_bltz(nr_step *s, unsigned rs, u32 target)
{ return st_branch(s, (s32)st_r(s, rs) < 0, target); }
static inline bool st_bgez(nr_step *s, unsigned rs, u32 target)
{ return st_branch(s, (s32)st_r(s, rs) >= 0, target); }
static inline bool st_branch_link(nr_step *s, bool cond, u32 target)
{
    u32 here = s->c->pc & 0x1fffffffu;
    st_begin(s);
    st_set(s, RA, s->c->pc + 4);
    s->c->branch = true;
    if (cond) s->c->next_pc = s->c->pc + ((target & 0x1fffffffu) - (here + 4));
    return st_end(s);
}
static inline bool st_bltzal(nr_step *s, unsigned rs, u32 target)
{ return st_branch_link(s, (s32)st_r(s, rs) < 0, target); }
static inline bool st_bgezal(nr_step *s, unsigned rs, u32 target)
{ return st_branch_link(s, (s32)st_r(s, rs) >= 0, target); }
static inline bool st_j(nr_step *s, u32 target)
{
    st_begin(s);
    s->c->branch = true;
    s->c->next_pc = (s->c->pc & 0xF0000000u) | (target & 0x0FFFFFFCu);
    return st_end(s);
}
static inline bool st_jal(nr_step *s, u32 target)
{
    st_begin(s);
    s->c->branch = true;
    st_set(s, RA, s->c->pc + 4);
    s->c->next_pc = (s->c->pc & 0xF0000000u) | (target & 0x0FFFFFFCu);
    return st_end(s);
}
static inline bool st_jr(nr_step *s, unsigned rs)
{ u32 vs = st_r(s, rs); st_begin(s); s->c->branch = true; s->c->next_pc = vs; return st_end(s); }
static inline bool st_jalr(nr_step *s, unsigned rd, unsigned rs)
{
    u32 vs = st_r(s, rs);
    st_begin(s);
    s->c->branch = true;
    st_set(s, rd, s->c->pc + 4);
    s->c->next_pc = vs;
    return st_end(s);
}

/* Loads and stores: st_lw(s, rt, base, offset). */
static inline bool st_lb(nr_step *s, unsigned rt, unsigned base, s32 off)
{
    u32 a = st_r(s, base) + (u32)off;
    st_begin(s);
    s->p->cycles += cpu_step_load_cost(a, 1);
    st_delay(s, rt, (u32)(s32)(s8)bus_read8(s->p, a));
    return st_end(s);
}
static inline bool st_lbu(nr_step *s, unsigned rt, unsigned base, s32 off)
{
    u32 a = st_r(s, base) + (u32)off;
    st_begin(s);
    s->p->cycles += cpu_step_load_cost(a, 1);
    st_delay(s, rt, bus_read8(s->p, a));
    return st_end(s);
}
static inline bool st_lh(nr_step *s, unsigned rt, unsigned base, s32 off)
{
    u32 a = st_r(s, base) + (u32)off;
    if (a & 1) return false;
    st_begin(s);
    s->p->cycles += cpu_step_load_cost(a, 2);
    st_delay(s, rt, (u32)(s32)(s16)bus_read16(s->p, a));
    return st_end(s);
}
static inline bool st_lhu(nr_step *s, unsigned rt, unsigned base, s32 off)
{
    u32 a = st_r(s, base) + (u32)off;
    if (a & 1) return false;
    st_begin(s);
    s->p->cycles += cpu_step_load_cost(a, 2);
    st_delay(s, rt, bus_read16(s->p, a));
    return st_end(s);
}
static inline bool st_lw(nr_step *s, unsigned rt, unsigned base, s32 off)
{
    u32 a = st_r(s, base) + (u32)off;
    if (a & 3) return false;
    st_begin(s);
    s->p->cycles += cpu_step_load_cost(a, 4);
    st_delay(s, rt, bus_read32(s->p, a));
    return st_end(s);
}
/* LWL/LWR merge with the value still pending for the same register. */
static inline bool st_lwlr(nr_step *s, bool left, unsigned rt, unsigned base, s32 off)
{
    psx_cpu *c = s->c;
    u32 a = st_r(s, base) + (u32)off, sh = a & 3, w, r, cur;
    cur = (c->pend_reg == rt && rt) ? c->pend_val : st_r(s, rt);
    st_begin(s);
    s->p->cycles += cpu_step_load_cost(a, 4);
    w = bus_read32(s->p, a & ~3u);
    if (left) r = (cur & (0x00FFFFFFu >> (sh * 8))) | (w << (24 - sh * 8));
    else r = (cur & (0xFFFFFF00u << ((3 - sh) * 8))) | (w >> (sh * 8));
    st_delay(s, rt, r);
    return st_end(s);
}
static inline bool st_lwl(nr_step *s, unsigned rt, unsigned base, s32 off) { return st_lwlr(s, true, rt, base, off); }
static inline bool st_lwr(nr_step *s, unsigned rt, unsigned base, s32 off) { return st_lwlr(s, false, rt, base, off); }
static inline bool st_sb(nr_step *s, unsigned rt, unsigned base, s32 off)
{ u32 a = st_r(s, base) + (u32)off, vt = st_r(s, rt); st_begin(s); bus_write8(s->p, a, (u8)vt); return st_end(s); }
static inline bool st_sh(nr_step *s, unsigned rt, unsigned base, s32 off)
{
    u32 a = st_r(s, base) + (u32)off, vt = st_r(s, rt);
    if (a & 1) return false;
    st_begin(s); bus_write16(s->p, a, (u16)vt); return st_end(s);
}
static inline bool st_sw(nr_step *s, unsigned rt, unsigned base, s32 off)
{
    u32 a = st_r(s, base) + (u32)off, vt = st_r(s, rt);
    if (a & 3) return false;
    st_begin(s); bus_write32(s->p, a, vt); return st_end(s);
}
static inline bool st_swlr(nr_step *s, bool left, unsigned rt, unsigned base, s32 off)
{
    u32 a = st_r(s, base) + (u32)off, vt = st_r(s, rt), sh = a & 3, w, r;
    st_begin(s);
    w = bus_read32(s->p, a & ~3u);
    if (left) r = (w & (0xFFFFFF00u << (sh * 8))) | (vt >> (24 - sh * 8));
    else r = (w & (0x00FFFFFFu >> ((3 - sh) * 8))) | (vt << (sh * 8));
    bus_write32(s->p, a & ~3u, r);
    return st_end(s);
}
static inline bool st_swl(nr_step *s, unsigned rt, unsigned base, s32 off) { return st_swlr(s, true, rt, base, off); }
static inline bool st_swr(nr_step *s, unsigned rt, unsigned base, s32 off) { return st_swlr(s, false, rt, base, off); }

/* COP0 moves (critical sections). Interrupts enabled by MTC0 are taken
 * before the next instruction: the runner checks them between steps. */
static inline bool st_mfc0(nr_step *s, unsigned rt, unsigned rd)
{ st_begin(s); st_delay(s, rt, cpu_step_cop0_read(s->p, rd)); return st_end(s); }
static inline bool st_mtc0(nr_step *s, unsigned rt, unsigned rd)
{ u32 vt = st_r(s, rt); st_begin(s); cpu_step_cop0_write(s->p, rd, vt); return st_end(s); }

/* GTE. Transfers and commands need COP2 enabled. */
static inline bool st_cop2_on(const nr_step *s) { return (s->c->cop0[C0_SR] & (1u << 30)) != 0; }
/* Like the interpreter, LWC2 and SWC2 do not check the COP2 enable bit. */
static inline bool st_lwc2(nr_step *s, unsigned gd, unsigned base, s32 off)
{
    u32 a = st_r(s, base) + (u32)off;
    if (a & 3) return false;
    st_begin(s);
    s->p->cycles += cpu_step_load_cost(a, 4);
    gte_write_data(&s->p->gte, (int)gd, bus_read32(s->p, a));
    return st_end(s);
}
static inline bool st_swc2(nr_step *s, unsigned gd, unsigned base, s32 off)
{
    u32 a = st_r(s, base) + (u32)off;
    if (a & 3) return false;
    st_begin(s);
    bus_write32(s->p, a, gte_read_data(&s->p->gte, (int)gd));
    return st_end(s);
}
static inline bool st_mfc2(nr_step *s, unsigned rt, unsigned gd)
{
    if (!st_cop2_on(s)) return false;
    st_begin(s); st_delay(s, rt, gte_read_data(&s->p->gte, (int)gd)); return st_end(s);
}
static inline bool st_cfc2(nr_step *s, unsigned rt, unsigned gc)
{
    if (!st_cop2_on(s)) return false;
    st_begin(s); st_delay(s, rt, gte_read_ctrl(&s->p->gte, (int)gc)); return st_end(s);
}
static inline bool st_mtc2(nr_step *s, unsigned rt, unsigned gd)
{
    u32 vt = st_r(s, rt);
    if (!st_cop2_on(s)) return false;
    st_begin(s); gte_write_data(&s->p->gte, (int)gd, vt); return st_end(s);
}
static inline bool st_ctc2(nr_step *s, unsigned rt, unsigned gc)
{
    u32 vt = st_r(s, rt);
    if (!st_cop2_on(s)) return false;
    st_begin(s); gte_write_ctrl(&s->p->gte, (int)gc, vt); return st_end(s);
}
/* cmd: the low 25 bits of the instruction (the "gte cmd" operand). */
static inline bool st_cop2(nr_step *s, u32 cmd)
{
    if (!st_cop2_on(s)) return false;
    st_begin(s);
    s->p->cycles += (u64)gte_command(&s->p->gte, cmd & 0x01FFFFFFu);
    return st_end(s);
}

#endif
