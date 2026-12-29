/* Checks every instruction-level model (src/native/step.c) against the
 * interpreter: for each covered instruction, random machine states run one
 * instruction in both and must leave identical CPU, GTE, cycle counter and
 * memory. Needs a RAM image holding the game code (the user's own disc). */
#include "step_check.h"

#include "../src/native/step.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SANDBOX 0x801f0000u /* 64 KB of stack area used as load/store targets */

static u32 rnd(u64 *s)
{
    *s ^= *s << 13;
    *s ^= *s >> 7;
    *s ^= *s << 17;
    return (u32)(*s >> 11);
}

static u32 value(u64 *seed)
{
    u32 k = rnd(seed) % 10;
    if (k < 6) return SANDBOX + (rnd(seed) & 0xfffcu);
    if (k < 8) return (u32)((s32)(rnd(seed) % 2049) - 1024);
    {
        u32 v = rnd(seed);
        /* Keep stores away from the code and data that the trials share. */
        if ((v & 0x1fffffffu) < 0x00800000u) v = SANDBOX + (v & 0xfffcu);
        /* Nor within reach of the device registers: the clock of the trials
         * jumps back and forth, and the SPU would try to catch up with it. */
        if ((v & 0x1fffffffu) >= 0x1f7f0000u && (v & 0x1fffffffu) < 0x1f810000u) v = SANDBOX + (v & 0xfffcu);
        return v;
    }
}

static bool is_store(u32 instr)
{
    u32 op = instr >> 26;
    return (op >= 0x28 && op <= 0x2e) || op == 0x3a;
}

static void randomize(psx *p, u32 pc, u64 *seed, unsigned trial)
{
    psx_cpu *c = &p->cpu;
    int i;
    u32 sr = 0x40000000u;
    for (i = 1; i < 32; i++) c->r[i] = value(seed);
    c->r[0] = 0;
    c->hi = rnd(seed);
    c->lo = rnd(seed);
    c->pc = pc;
    c->next_pc = pc + 4;
    c->branch = false;
    c->in_delay = false;
    if (trial % 5 == 3) { /* in a delay slot: the branch target becomes the next PC */
        c->branch = true;
        c->next_pc = 0x80010000u + (rnd(seed) & 0x9fffcu);
    }
    c->pend_reg = trial % 3 == 1 ? 1 + rnd(seed) % 31 : 0;
    c->pend_val = rnd(seed);
    if (trial % 7 == 6) sr &= ~0x40000000u; /* COP2 disabled */
    c->cop0[C0_SR] = sr;
    c->cop0[C0_CAUSE] = 0;
    p->cycles = 1000 + (rnd(seed) & 0xffff);
    c->muldiv_ready = p->cycles + (rnd(seed) % 64) - 16;
    for (i = 0; i < 32; i++) gte_write_data(&p->gte, i, rnd(seed));
    for (i = 0; i < 32; i++) gte_write_ctrl(&p->gte, i, rnd(seed));
    for (i = 0; i < 256; i++) { c->ic_tag[i] = 0; c->ic_valid[i] = 0; }
    if (trial & 1) cpu_native_block(p, pc & ~63u, (pc & ~63u) + 128); /* warm lines */
    p->next_event = UINT64_MAX;
    p->i_stat = p->i_mask = 0;
    p->stall = 0;
}

/* A load or store with an odd offset (a field of a record reached from an odd
 * place) hardly ever meets an aligned address by chance: move its base so
 * that it does. */
static void aim(psx *p, u32 instr)
{
    u32 op = instr >> 26, base = (instr >> 21) & 31, at;
    if (op < 0x20 || !base) return;
    at = p->cpu.r[base] + (u32)(s32)(s16)(instr & 0xffff);
    p->cpu.r[base] -= at & 3u;
}

static void copy_state(psx *dst, const psx *src)
{
    dst->cpu = src->cpu;
    dst->gte = src->gte;
    dst->cycles = src->cycles;
    dst->next_event = src->next_event;
    dst->i_stat = src->i_stat;
    dst->i_mask = src->i_mask;
    dst->stall = 0;
}

int nr_step_check(const u8 *ram, unsigned trials, FILE *log)
{
    psx *a = psx_create(), *b = psx_create();
    unsigned j, bad = 0, checked = 0, missing = 0, exceptions = 0;
    u64 seed = 0x9e3779b97f4a7c15ull;
    nr_log_level level = nr_log_get_level();
    if (!a || !b) { psx_destroy(a); psx_destroy(b); return -1; }
    nr_log_set_level(NR_LOG_ERROR);
    memcpy(a->ram, ram, PSX_RAM_SIZE);
    memcpy(b->ram, ram, PSX_RAM_SIZE);
    nr_register_steps(b); /* the decoded table; b runs the models */
    free(b->ovr_bitmap);
    b->ovr_bitmap = NULL;
    {
        for (j = 0; j < nr_step_range_count; j++) {
            const nr_step_range *r = &nr_step_ranges[j];
            u32 start = r->start & 0x1fffffffu, end = r->end & 0x1fffffffu, pc;
            if (end <= start || end > PSX_RAM_SIZE || nr_crc32(0, ram + start, end - start) != r->crc) {
                fprintf(log, "range %08X..%08X: code does not match the CRC\n", r->start, r->end);
                bad++;
                continue;
            }
            for (pc = r->start; pc < r->end; pc += 4) {
                u32 instr = psx_ram_r32(a, pc);
                unsigned t, ran = 0;
                bool failed = false;
                for (t = 0; t < trials && !failed; t++) {
                    randomize(a, pc, &seed, t);
                    if (t & 2) aim(a, instr);
                    copy_state(b, a);
                    if (!nr_step_one(b)) continue; /* faulting state or no case */
                    ran++;
                    cpu_run(a, a->cycles + 1);
                    if (memcmp(&a->cpu, &b->cpu, sizeof(a->cpu)) || a->cycles != b->cycles ||
                        memcmp(&a->gte, &b->gte, sizeof(a->gte)) ||
                        (is_store(instr) && (memcmp(a->ram + (SANDBOX & 0x1fffff), b->ram + (SANDBOX & 0x1fffff), 0x10000) ||
                                             memcmp(a->scratch, b->scratch, sizeof(a->scratch))))) {
                        char dis[96];
                        int i;
                        cpu_disasm(pc, instr, dis, sizeof(dis));
                        fprintf(log, "%08X %-28s trial %u: cycles %llu/%llu", pc, dis, t,
                                (unsigned long long)a->cycles, (unsigned long long)b->cycles);
                        for (i = 0; i < 32; i++)
                            if (a->cpu.r[i] != b->cpu.r[i]) fprintf(log, " %s=%08X/%08X", cpu_reg_name(i), a->cpu.r[i], b->cpu.r[i]);
                        if (a->cpu.pc != b->cpu.pc || a->cpu.next_pc != b->cpu.next_pc)
                            fprintf(log, " pc=%08X/%08X next=%08X/%08X", a->cpu.pc, b->cpu.pc, a->cpu.next_pc, b->cpu.next_pc);
                        if (a->cpu.pend_reg != b->cpu.pend_reg || a->cpu.pend_val != b->cpu.pend_val)
                            fprintf(log, " pend=%u:%08X/%u:%08X", a->cpu.pend_reg, a->cpu.pend_val, b->cpu.pend_reg, b->cpu.pend_val);
                        if (a->cpu.hi != b->cpu.hi || a->cpu.lo != b->cpu.lo) fprintf(log, " hi/lo differ");
                        if (memcmp(&a->gte, &b->gte, sizeof(a->gte))) fprintf(log, " gte differs");
                        fprintf(log, "\n");
                        memcpy(b->ram, a->ram, PSX_RAM_SIZE);
                        memcpy(b->scratch, a->scratch, sizeof(a->scratch));
                        bad++;
                        failed = true;
                    }
                }
                /* SYSCALL and BREAK always raise exceptions: the interpreter runs them. */
                if (!ran && (instr >> 26) == 0 && ((instr & 63) == 0x0c || (instr & 63) == 0x0d)) {
                    exceptions++;
                } else if (!ran) {
                    char dis[96];
                    cpu_disasm(pc, instr, dis, sizeof(dis));
                    fprintf(log, "%08X %-28s never ran\n", pc, dis);
                    missing++;
                }
                checked++;
            }
        }
    }
    /* A mod or a cheat rewrites a covered word: the new instruction runs
     * (decoded again), a SYSCALL goes back to the interpreter, and the
     * original word runs again once restored. */
    if (nr_step_range_count) {
        u32 pc = nr_step_ranges[0].start, old = psx_ram_r32(a, pc);
        static const u32 words[] = { 0x24021234u /* addiu v0,zero,0x1234 */, 0x0000000cu /* syscall */ };
        unsigned w;
        for (w = 0; w < 2; w++) {
            psx_ram_w32(a, pc, words[w]);
            psx_ram_w32(b, pc, words[w]);
            randomize(a, pc, &seed, 0);
            copy_state(b, a);
            if (nr_step_one(b) != (w == 0)) { fprintf(log, "rewritten word %08X: wrong decision\n", words[w]); bad++; continue; }
            if (w == 0) {
                cpu_run(a, a->cycles + 1);
                if (memcmp(&a->cpu, &b->cpu, sizeof(a->cpu)) || a->cycles != b->cycles || b->cpu.r[2] != 0x1234u) {
                    fprintf(log, "rewritten word %08X: differs from the interpreter\n", words[w]);
                    bad++;
                }
            }
        }
        psx_ram_w32(a, pc, old);
        psx_ram_w32(b, pc, old);
        randomize(a, pc, &seed, 0);
        copy_state(b, a);
        if (!nr_step_one(b)) { fprintf(log, "restored word at %08X does not run\n", pc); bad++; }
    }
    fprintf(log, "step check: %u instructions, %u mismatches, %u without a running case, %u exception instructions\n",
            checked, bad, missing, exceptions);
    nr_log_set_level(level);
    psx_destroy(a);
    psx_destroy(b);
    return (int)(bad + missing);
}
