/* Runtime decoding and runner of the instruction-level models (see step.h).
 * The table is built from the code the game loaded from the user's disc;
 * no game code is part of the program. */
#include "step.h"

#include <stdlib.h>
#include <string.h>

typedef struct nr_step_op nr_step_op;
struct nr_step_op {
    bool (*run)(nr_step *s, const nr_step_op *op);
    u32 word;    /* instruction the entry was decoded from */
    u32 k;       /* immediate, shift amount, branch target or GTE command */
    u8 a, b, c;  /* register operands, in the helper's order */
};

/* Entry (index + 1) of each covered RAM word, and the native entry points
 * where a run of steps hands back to the routine-level code. */
static u32 *g_index;
static nr_step_op *g_ops;
static u32 g_nops;
static u8 g_entry[PSX_RAM_SIZE / 32];
static int g_entries_of; /* p->novr when g_entry was built */
static u64 g_count;

/* ------------------------------------------------------------ decoding */

#define OP3(name) static bool op_##name(nr_step *s, const nr_step_op *o) { return st_##name(s, o->a, o->b, o->c); }
OP3(addu) OP3(subu) OP3(and) OP3(or) OP3(xor) OP3(nor) OP3(slt) OP3(sltu) OP3(add) OP3(sub)
OP3(sllv) OP3(srlv) OP3(srav)
#undef OP3
#define OPK(name) static bool op_##name(nr_step *s, const nr_step_op *o) { return st_##name(s, o->a, o->b, o->k); }
OPK(sll) OPK(srl) OPK(sra) OPK(andi) OPK(ori) OPK(xori)
#undef OPK
#define OPI(name) static bool op_##name(nr_step *s, const nr_step_op *o) { return st_##name(s, o->a, o->b, (s32)o->k); }
OPI(addi) OPI(addiu) OPI(slti) OPI(sltiu)
OPI(lb) OPI(lbu) OPI(lh) OPI(lhu) OPI(lw) OPI(lwl) OPI(lwr) OPI(sb) OPI(sh) OPI(sw) OPI(swl) OPI(swr)
OPI(lwc2) OPI(swc2)
#undef OPI
#define OP2(name) static bool op_##name(nr_step *s, const nr_step_op *o) { return st_##name(s, o->a, o->b); }
OP2(mult) OP2(multu) OP2(div) OP2(divu) OP2(jalr) OP2(mfc2) OP2(cfc2) OP2(mtc2) OP2(ctc2) OP2(mfc0) OP2(mtc0)
#undef OP2
#define OP1(name) static bool op_##name(nr_step *s, const nr_step_op *o) { return st_##name(s, o->a); }
OP1(mfhi) OP1(mflo) OP1(mthi) OP1(mtlo) OP1(jr)
#undef OP1
static bool op_lui(nr_step *s, const nr_step_op *o) { return st_lui(s, o->a, o->k); }
static bool op_j(nr_step *s, const nr_step_op *o) { return st_j(s, o->k); }
static bool op_jal(nr_step *s, const nr_step_op *o) { return st_jal(s, o->k); }
static bool op_beq(nr_step *s, const nr_step_op *o) { return st_beq(s, o->a, o->b, o->k); }
static bool op_bne(nr_step *s, const nr_step_op *o) { return st_bne(s, o->a, o->b, o->k); }
static bool op_blez(nr_step *s, const nr_step_op *o) { return st_blez(s, o->a, o->k); }
static bool op_bgtz(nr_step *s, const nr_step_op *o) { return st_bgtz(s, o->a, o->k); }
static bool op_cop2(nr_step *s, const nr_step_op *o) { return st_cop2(s, o->k); }
/* REGIMM, decoded like the interpreter: bit 16 = greater or equal,
 * bits 20..17 == 8 = link. */
static bool op_regimm(nr_step *s, const nr_step_op *o)
{
    bool cond = o->b ? (s32)st_r(s, o->a) >= 0 : (s32)st_r(s, o->a) < 0;
    return o->c ? st_branch_link(s, cond, o->k) : st_branch(s, cond, o->k);
}

#define SET(fn, x, y, z, kk) \
    do { op->run = fn; op->a = (u8)(x); op->b = (u8)(y); op->c = (u8)(z); op->k = (kk); return true; } while (0)

static bool decode_special(u32 w, nr_step_op *op)
{
    u32 rs = (w >> 21) & 31, rt = (w >> 16) & 31, rd = (w >> 11) & 31, sa = (w >> 6) & 31;
    switch (w & 0x3f) {
    case 0x00: SET(op_sll, rd, rt, 0, sa);
    case 0x02: SET(op_srl, rd, rt, 0, sa);
    case 0x03: SET(op_sra, rd, rt, 0, sa);
    case 0x04: SET(op_sllv, rd, rt, rs, 0);
    case 0x06: SET(op_srlv, rd, rt, rs, 0);
    case 0x07: SET(op_srav, rd, rt, rs, 0);
    case 0x08: SET(op_jr, rs, 0, 0, 0);
    case 0x09: SET(op_jalr, rd, rs, 0, 0);
    case 0x10: SET(op_mfhi, rd, 0, 0, 0);
    case 0x11: SET(op_mthi, rs, 0, 0, 0);
    case 0x12: SET(op_mflo, rd, 0, 0, 0);
    case 0x13: SET(op_mtlo, rs, 0, 0, 0);
    case 0x18: SET(op_mult, rs, rt, 0, 0);
    case 0x19: SET(op_multu, rs, rt, 0, 0);
    case 0x1a: SET(op_div, rs, rt, 0, 0);
    case 0x1b: SET(op_divu, rs, rt, 0, 0);
    case 0x20: SET(op_add, rd, rs, rt, 0);
    case 0x21: SET(op_addu, rd, rs, rt, 0);
    case 0x22: SET(op_sub, rd, rs, rt, 0);
    case 0x23: SET(op_subu, rd, rs, rt, 0);
    case 0x24: SET(op_and, rd, rs, rt, 0);
    case 0x25: SET(op_or, rd, rs, rt, 0);
    case 0x26: SET(op_xor, rd, rs, rt, 0);
    case 0x27: SET(op_nor, rd, rs, rt, 0);
    case 0x2a: SET(op_slt, rd, rs, rt, 0);
    case 0x2b: SET(op_sltu, rd, rs, rt, 0);
    default: return false; /* SYSCALL, BREAK, reserved: exceptions */
    }
}

/* Fills op for the instruction word w at pc. False for what the interpreter
 * turns into an exception or does not implement: it runs those itself. */
static bool decode(u32 w, u32 pc, nr_step_op *op)
{
    u32 rs = (w >> 21) & 31, rt = (w >> 16) & 31, rd = (w >> 11) & 31;
    u32 imm = w & 0xffffu, simm = (u32)(s32)(s16)imm, branch = pc + 4 + (simm << 2);
    u32 jump = ((pc + 4) & 0xf0000000u) | ((w & 0x03ffffffu) << 2);
    memset(op, 0, sizeof(*op));
    op->word = w;
    switch (w >> 26) {
    case 0x00: return decode_special(w, op);
    case 0x01: SET(op_regimm, rs, (w >> 16) & 1, ((w >> 17) & 0xf) == 0x8, branch);
    case 0x02: SET(op_j, 0, 0, 0, jump);
    case 0x03: SET(op_jal, 0, 0, 0, jump);
    case 0x04: SET(op_beq, rs, rt, 0, branch);
    case 0x05: SET(op_bne, rs, rt, 0, branch);
    case 0x06: SET(op_blez, rs, 0, 0, branch);
    case 0x07: SET(op_bgtz, rs, 0, 0, branch);
    case 0x08: SET(op_addi, rt, rs, 0, simm);
    case 0x09: SET(op_addiu, rt, rs, 0, simm);
    case 0x0a: SET(op_slti, rt, rs, 0, simm);
    case 0x0b: SET(op_sltiu, rt, rs, 0, simm);
    case 0x0c: SET(op_andi, rt, rs, 0, imm);
    case 0x0d: SET(op_ori, rt, rs, 0, imm);
    case 0x0e: SET(op_xori, rt, rs, 0, imm);
    case 0x0f: SET(op_lui, rt, 0, 0, imm);
    case 0x10:
        if (rs == 0x00) SET(op_mfc0, rt, rd, 0, 0);
        if (rs == 0x04) SET(op_mtc0, rt, rd, 0, 0);
        return false;
    case 0x12:
        if (rs & 0x10) SET(op_cop2, 0, 0, 0, w & 0x01ffffffu);
        if (rs == 0x00) SET(op_mfc2, rt, rd, 0, 0);
        if (rs == 0x02) SET(op_cfc2, rt, rd, 0, 0);
        if (rs == 0x04) SET(op_mtc2, rt, rd, 0, 0);
        if (rs == 0x06) SET(op_ctc2, rt, rd, 0, 0);
        return false;
    case 0x20: SET(op_lb, rt, rs, 0, simm);
    case 0x21: SET(op_lh, rt, rs, 0, simm);
    case 0x22: SET(op_lwl, rt, rs, 0, simm);
    case 0x23: SET(op_lw, rt, rs, 0, simm);
    case 0x24: SET(op_lbu, rt, rs, 0, simm);
    case 0x25: SET(op_lhu, rt, rs, 0, simm);
    case 0x26: SET(op_lwr, rt, rs, 0, simm);
    case 0x28: SET(op_sb, rt, rs, 0, simm);
    case 0x29: SET(op_sh, rt, rs, 0, simm);
    case 0x2a: SET(op_swl, rt, rs, 0, simm);
    case 0x2b: SET(op_sw, rt, rs, 0, simm);
    case 0x2e: SET(op_swr, rt, rs, 0, simm);
    case 0x32: SET(op_lwc2, rt, rs, 0, simm);
    case 0x3a: SET(op_swc2, rt, rs, 0, simm);
    default: return false;
    }
}
#undef SET

/* ------------------------------------------------------------ registration */

/* Every registered routine, observers included, gets its own dispatch. */
static void build_entries(const psx *p)
{
    int k;
    memset(g_entry, 0, sizeof(g_entry));
    for (k = 0; k < p->novr; k++) {
        const psx_override *o = &p->ovr[k];
        u32 a = o->addr & 0x1fffffffu;
        if (a >= PSX_RAM_SIZE) continue;
        g_entry[a >> 5] |= (u8)(1u << ((a >> 2) & 7));
        if (o->resume_poll)
            for (a += 4; a < (o->resume_end & 0x1fffffffu) && a < PSX_RAM_SIZE; a += 4)
                g_entry[a >> 5] |= (u8)(1u << ((a >> 2) & 7));
    }
    g_entries_of = p->novr;
}

unsigned nr_register_steps(psx *p)
{
    unsigned total = 0, j;
    for (j = 0; j < nr_step_range_count; j++)
        total += (nr_step_ranges[j].end - nr_step_ranges[j].start) / 4;
    if (!g_index) g_index = (u32 *)calloc(PSX_RAM_SIZE / 4, sizeof(u32));
    free(g_ops);
    g_ops = (nr_step_op *)calloc(total ? total : 1, sizeof(nr_step_op));
    if (!p->ovr_bitmap) p->ovr_bitmap = (u8 *)calloc(PSX_RAM_SIZE / 32, 1);
    if (!g_index || !g_ops || !p->ovr_bitmap) {
        NR_ERR("step", "instruction models not enabled: out of memory");
        return 0;
    }
    memset(g_index, 0, PSX_RAM_SIZE / 4 * sizeof(u32));
    g_nops = 0;
    for (j = 0; j < nr_step_range_count; j++) {
        const nr_step_range *r = &nr_step_ranges[j];
        u32 start = r->start & 0x1fffffffu, end = r->end & 0x1fffffffu, a;
        if (end <= start || end > PSX_RAM_SIZE || (start & 3) || (end & 3) ||
            nr_crc32(0, p->ram + start, end - start) != r->crc) {
            NR_WARN("step", "code at %08X..%08X does not match; not stepped", r->start, r->end);
            continue;
        }
        for (a = start; a < end; a += 4) {
            nr_step_op *op = &g_ops[g_nops];
            if (g_index[a >> 2] || !decode(psx_ram_r32(p, 0x80000000u | a), 0x80000000u | a, op)) continue;
            g_index[a >> 2] = ++g_nops;
            p->ovr_bitmap[a >> 5] |= (u8)(1u << ((a >> 2) & 7));
        }
    }
    build_entries(p);
    g_count = 0;
    psx_step_hook = nr_step_run;
    NR_INFO("step", "instruction models active for %u instructions", g_nops);
    return g_nops;
}

/* ------------------------------------------------------------ runner */

static bool step_at(nr_step *s, u32 pc)
{
    u32 phys = pc & 0x1fffffffu, i, w;
    nr_step_op *op;
    /* Uncached (KSEG1) fetches have another cost; game code runs cached. */
    if (!g_index || (pc & 0xe0000000u) == 0xa0000000u || phys >= PSX_RAM_SIZE || (pc & 3)) return false;
    i = g_index[phys >> 2];
    if (!i) return false;
    op = &g_ops[i - 1];
    w = psx_ram_r32(s->p, pc);
    /* The code changed since it was decoded (a mod or a cheat): decode the
     * new word. One the models cannot run stays with the interpreter. */
    if (w != op->word && !decode(w, 0x80000000u | phys, op)) {
        op->run = NULL;
        op->word = w;
    }
    if (!op->run) return false;
    if (s->p->gte.pgxp && NR_PGXP_FOLLOWS(w)) pgxp_cpu(s->p, w);
    return op->run(s, op);
}

bool nr_step_run(psx *p, u64 until)
{
    psx_cpu *c = &p->cpu;
    nr_step s;
    u64 n = 0;
    if (p->cpu_overclock > 1 || p->cycles_per_instr != 1 || (c->cop0[C0_SR] & 0x10000u) ||
        p->ovr_verify || p->trace)
        return false;
    /* Routines registered later (a translation mod's GetText) also stop runs. */
    if (p->novr != g_entries_of) build_entries(p);
    s.p = p;
    s.c = c;
    s.ld_reg = s.ld_val = 0;
    for (;;) {
        u32 pc = c->pc, phys = pc & 0x1fffffffu;
        if (n) {
            /* The checks the CPU loop makes before each instruction. */
            if (p->cycles >= until || p->cycles >= p->next_event || p->stop) break;
            if ((c->cop0[C0_SR] & 1) && (c->cop0[C0_SR] & c->cop0[C0_CAUSE] & 0xff00u)) break;
            if (c->cop0[C0_SR] & 0x10000u) break; /* an MTC0 isolated the cache */
            if (p->stall && pc == p->stall_pc && !c->branch) break;
            if (phys < PSX_RAM_SIZE && (g_entry[phys >> 5] & (1u << ((phys >> 2) & 7)))) break;
            if (p->watch_pc && pc == p->watch_pc) break;
        }
        if (!step_at(&s, pc)) break;
        n++;
    }
    g_count += n;
    return n != 0;
}

bool nr_step_one(psx *p)
{
    nr_step s;
    s.p = p;
    s.c = &p->cpu;
    s.ld_reg = s.ld_val = 0;
    if (!step_at(&s, p->cpu.pc)) return false;
    g_count++;
    return true;
}

u64 nr_step_count(void) { return g_count; }
