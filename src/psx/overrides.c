/* Native function overrides: the mechanism used to progressively replace
 * original game routines (executed by the core) with reimplemented C code.
 *
 * When the CPU reaches a registered address (outside a branch delay slot)
 * the native function runs instead of the original and returns like
 * "jr ra". Its modelled execution time is added to the cycle counter so
 * that frame timing stays faithful.
 *
 * Verification mode (--verify-natives): every call runs the native version
 * first, then restores the machine and runs the ORIGINAL code (nested) to the
 * point where the native stopped, comparing RAM, scratchpad and the result
 * registers. The original's result is kept, so a defective native can never
 * change the game's behaviour in this mode. */
#include "psx.h"

#include <stdlib.h>
#include <string.h>

void psx_override_add(psx *p, u32 addr, psx_native_fn fn, const char *name, bool observe_only)
{
    u32 phys = addr & 0x1FFFFFFFu;
    psx_override *o;
    if (phys >= PSX_RAM_SIZE || (addr & 3)) { NR_ERR("ovr", "invalid override address: %08X", addr); return; }
    if (!p->ovr_bitmap) p->ovr_bitmap = (u8 *)calloc(PSX_RAM_SIZE / 32, 1);
    if (!p->ovr_bitmap) { NR_ERR("ovr", "%s not enabled: out of memory", name); return; }
    if (p->novr == p->ovr_cap) {
        int cap = p->ovr_cap ? p->ovr_cap * 2 : 16;
        psx_override *n = (psx_override *)realloc(p->ovr, sizeof(psx_override) * (size_t)cap);
        if (!n) { NR_ERR("ovr", "%s not enabled: out of memory", name); return; }
        p->ovr = n;
        p->ovr_cap = cap;
    }
    o = &p->ovr[p->novr++];
    memset(o, 0, sizeof(*o));
    o->addr = addr;
    o->fn = fn;
    o->name = name;
    o->observe_only = observe_only;
    p->ovr_bitmap[phys >> 5] |= (u8)(1u << ((phys >> 2) & 7));
    NR_INFO("ovr", "native routine active: %s @ %08X%s", name, addr, observe_only ? " (observer)" : "");
}

static void report_diff(u32 caller, psx_override *o, const u8 *a, const u8 *b, u32 len, const char *what)
{
    u32 i, first = 0xFFFFFFFFu, last = 0, n = 0;
    for (i = 0; i < len; i++) if (a[i] != b[i]) { if (first == 0xFFFFFFFFu) first = i; last = i; n++; }
    if (n) NR_ERR("ovr", "%s: mismatch in %s: %u bytes between +%06X and +%06X (caller pc %08X)", o->name, what, n, first, last, caller);
}

/* Devices and kernel state for verification. The native run starts from
 * the state the original started from and the machine is left with the
 * original's: a routine that talks to a device (CD-ROM, timers, pads,
 * serial port) otherwise did it twice, which let the CD-ROM read past the
 * end of the disc and the game wait forever (seen from a snapshot with the
 * native race routines on). VRAM, SPU RAM and the render list are not
 * restored: no verified routine draws. */
typedef struct {
    psx *s;
    u8 *hle, *ext;
    size_t hle_n, ext_n;
} dev_state;

static bool dev_save(psx *p, dev_state *d)
{
    void *h, *e;
    hle_state_blob(p, &h, &d->hle_n);
    spu_state_ext(p, &e, &d->ext_n);
    d->s = (psx *)malloc(sizeof(psx));
    d->hle = (u8 *)malloc(d->hle_n ? d->hle_n : 1);
    d->ext = (u8 *)malloc(d->ext_n ? d->ext_n : 1);
    if (!d->s || !d->hle || !d->ext) { free(d->s); free(d->hle); free(d->ext); d->s = NULL; return false; }
    *d->s = *p;
    memcpy(d->hle, h, d->hle_n);
    memcpy(d->ext, e, d->ext_n);
    return true;
}

static void dev_restore(psx *p, const dev_state *d)
{
    psx keep = *p;
    void *h, *e;
    size_t hn, en;
    *p = *d->s;
    /* host-side pointers and settings stay those of the running instance */
    p->ram = keep.ram; p->bios = keep.bios;
    p->gpu.vram = keep.gpu.vram; p->gpu.rec = keep.gpu.rec; p->gpu.pgxp = keep.gpu.pgxp; p->gpu.timing = keep.gpu.timing;
    p->gte.pgxp = keep.gte.pgxp; p->gte.ws_num = keep.gte.ws_num; p->gte.ws_den = keep.gte.ws_den;
    p->spu.ram = keep.spu.ram; p->spu.out = keep.spu.out; p->spu.out_cap = keep.spu.out_cap; p->spu.ext = keep.spu.ext;
    p->mdec.in = keep.mdec.in; p->mdec.in_cap = keep.mdec.in_cap; p->mdec.out = keep.mdec.out; p->mdec.out_cap = keep.mdec.out_cap;
    p->hle = keep.hle; p->disc = keep.disc; p->host = keep.host;
    p->ovr = keep.ovr; p->novr = keep.novr; p->ovr_cap = keep.ovr_cap; p->ovr_bitmap = keep.ovr_bitmap; p->ovr_verify = keep.ovr_verify;
    p->ovr_busy = keep.ovr_busy;
    p->trace = keep.trace; p->watch_pc = keep.watch_pc; p->watch_write = keep.watch_write; p->pcprof = keep.pcprof;
    p->cycles_per_instr = keep.cycles_per_instr; p->cpu_overclock = keep.cpu_overclock;
    hle_state_blob(p, &h, &hn);
    spu_state_ext(p, &e, &en);
    if (hn == d->hle_n) memcpy(h, d->hle, hn);
    if (en == d->ext_n) memcpy(e, d->ext, en);
}

static void dev_free(dev_state *d)
{
    free(d->s);
    free(d->hle);
    free(d->ext);
}

/* ---- registers live where a native resumes inside the original ----
 *
 * A native that stops at a loop head leaves the registers the original reads
 * from there on; scratch registers that the original writes before reading
 * may hold anything. The comparison covers the live ones, found by a
 * liveness pass over the original code reachable from that point. Calls and
 * returns follow the MIPS conventions of the compiled game code; anything
 * else (a jump through a register, a system call, code out of reach) counts
 * every register as live. */
#define LV_ALL 0xFFFFFFFEu
#define LV_RET 0xF1FF000Cu            /* v0 v1 s0-s7 gp sp fp ra */
#define LV_CALL_USE 0x30FF00F0u       /* a0-a3 s0-s7 gp sp */
#define LV_CALL_DEF 0x8300FFFEu       /* at v0 v1 a0-a3 t0-t9 ra */
#define LV_SPAN 4096u                 /* instructions each side of the point */

enum { K_NEXT, K_BRANCH, K_JUMP, K_CALL, K_RET, K_ANY_DS, K_ANY };

static int mips_use_def(u32 in, u32 pc, u32 *use, u32 *def, u32 *target)
{
    u32 op = in >> 26, rs = (in >> 21) & 31, rt = (in >> 16) & 31, rd = (in >> 11) & 31, f = in & 63;
    u32 brt = pc + 4 + (u32)((s32)(s16)(in & 0xFFFF) * 4);
    int k = K_NEXT;
    *use = *def = 0;
    switch (op) {
    case 0:
        if (f <= 3) { *use = 1u << rt; *def = 1u << rd; }
        else if (f <= 7) { *use = (1u << rs) | (1u << rt); *def = 1u << rd; }
        else if (f == 8) { *use = 1u << rs; k = rs == 31 ? K_RET : K_ANY_DS; }
        else if (f == 9) { *use = 1u << rs; *def = 1u << rd; k = K_CALL; }
        else if (f == 16 || f == 18) *def = 1u << rd;
        else if (f == 17 || f == 19) *use = 1u << rs;
        else if (f >= 24 && f <= 27) *use = (1u << rs) | (1u << rt);
        else if (f >= 32 && f <= 43) { *use = (1u << rs) | (1u << rt); *def = 1u << rd; }
        else k = K_ANY;
        break;
    case 1:
        *use = 1u << rs;
        if (rt == 0 || rt == 1) { k = K_BRANCH; *target = brt; } else k = K_ANY;
        break;
    case 2: k = K_JUMP; *target = (pc & 0xF0000000u) | ((in & 0x03FFFFFFu) << 2); break;
    case 3: k = K_CALL; break;
    case 4: case 5: *use = (1u << rs) | (1u << rt); k = K_BRANCH; *target = brt; break;
    case 6: case 7: *use = 1u << rs; k = K_BRANCH; *target = brt; break;
    case 15: *def = 1u << rt; break;
    case 16: case 17: case 18: case 19:
        if (in & 0x02000000u) break;               /* coprocessor command */
        if (rs == 0 || rs == 2) *def = 1u << rt;   /* mfc, cfc */
        else if (rs == 4 || rs == 6) *use = 1u << rt; /* mtc, ctc */
        else k = K_ANY;
        break;
    case 34: case 38: *use = (1u << rs) | (1u << rt); *def = 1u << rt; break; /* lwl, lwr */
    case 50: case 58: *use = 1u << rs; break;      /* lwc2, swc2 */
    default:
        if (op >= 8 && op <= 14) { *use = 1u << rs; *def = 1u << rt; }
        else if (op >= 32 && op <= 37) { *use = 1u << rs; *def = 1u << rt; }
        else if (op >= 40 && op <= 46) *use = (1u << rs) | (1u << rt);
        else k = K_ANY;
    }
    *use &= LV_ALL;
    *def &= LV_ALL;
    return k;
}

static u32 live_at(psx *p, u32 pc)
{
    u32 n = 2 * LV_SPAN, base = pc - LV_SPAN * 4, i, result = LV_ALL;
    u32 *in = (u32 *)calloc(n, sizeof(u32)), *use = (u32 *)malloc(n * sizeof(u32)), *def = (u32 *)malloc(n * sizeof(u32));
    u32 *tgt = (u32 *)malloc(n * sizeof(u32)), *stack = (u32 *)malloc(n * sizeof(u32));
    u8 *kind = (u8 *)malloc(n), *seen = (u8 *)calloc(n, 1);
    u32 sp = 0;
    bool changed = true;
    if (!in || !use || !def || !tgt || !stack || !kind || !seen) goto done;
    /* instructions reachable from the point */
    stack[sp++] = LV_SPAN;
    seen[LV_SPAN] = 1;
    while (sp) {
        u32 j = stack[--sp], a = base + j * 4, t = 0, next[2];
        int k = mips_use_def(psx_ram_r32(p, a), a, &use[j], &def[j], &t), c = 0, m;
        kind[j] = (u8)k;
        tgt[j] = t;
        if (k == K_BRANCH) { next[c++] = j + 1; next[c++] = j + 2; }
        else if (k == K_ANY) c = 0;
        else next[c++] = j + 1;          /* the delay slot, or the next one */
        if (k == K_BRANCH || k == K_JUMP) {
            u32 tj = (t - base) / 4;
            if (t >= base && tj < n) next[c++] = tj;
        }
        if (k == K_CALL) next[c++] = j + 2;
        for (m = 0; m < c; m++)
            if (next[m] < n && !seen[next[m]]) { seen[next[m]] = 1; stack[sp++] = next[m]; }
    }
    /* backward liveness to a fixed point */
    while (changed) {
        changed = false;
        for (i = n; i-- > 0;) {
            u32 out = 0, v;
            int k, pk;
            if (!seen[i]) continue;
            k = kind[i];
            pk = i > 0 && i != LV_SPAN && seen[i - 1] ? kind[i - 1] : K_NEXT;
#define LV_IN(j) ((j) < n && seen[j] ? in[j] : LV_ALL)
            if (k == K_ANY) out = LV_ALL;
            else if (pk == K_BRANCH) {
                u32 t = tgt[i - 1], tj = (t - base) / 4;
                out = LV_IN(i + 1) | (t >= base && tj < n ? LV_IN(tj) : LV_ALL);
            } else if (pk == K_JUMP) {
                u32 t = tgt[i - 1], tj = (t - base) / 4;
                out = t >= base && tj < n ? LV_IN(tj) : LV_ALL;
            } else if (pk == K_CALL) out = LV_CALL_USE | (LV_IN(i + 1) & ~LV_CALL_DEF);
            else if (pk == K_RET) out = LV_RET;
            else if (pk == K_ANY_DS) out = LV_ALL;
            else out = LV_IN(i + 1);
#undef LV_IN
            v = use[i] | (out & ~def[i]);
            if (v != in[i]) { in[i] = v; changed = true; }
        }
    }
    result = in[LV_SPAN];
done:
    free(in); free(use); free(def); free(tgt); free(stack); free(kind); free(seen);
    return result;
}

/* the live registers at a resume point, cached per routine */
static u32 live_mask(psx *p, psx_override *o, u32 pc)
{
    int i;
    for (i = 0; i < 4; i++)
        if (o->live_pc[i] == pc) return o->live_mask[i];
    for (i = 3; i > 0; i--) { o->live_pc[i] = o->live_pc[i - 1]; o->live_mask[i] = o->live_mask[i - 1]; }
    o->live_pc[0] = pc;
    o->live_mask[0] = live_at(p, pc);
    return o->live_mask[0];
}

/* Registers of the original that differ from the native's (k0 and k1
 * belong to the interrupt handler). */
static u32 reg_diff(const psx *p, const psx_cpu *w)
{
    u32 r[32], i, diff = 0;
    memcpy(r, p->cpu.r, sizeof(r));
    if (p->cpu.pend_reg) r[p->cpu.pend_reg] = p->cpu.pend_val;
    for (i = 1; i < 32; i++)
        if (i != 26 && i != 27 && r[i] != w->r[i]) diff |= 1u << i;
    return diff;
}

/* The original stops where the native stopped: at the same address with the
 * same stack pointer. A routine that resumes inside the original (a bounded
 * batch, a loop head) passes that address once per iteration: it stops at
 * the first pass with the native's registers, or at the first pass once it
 * has run the native's modelled time (the models count the original's
 * cycles), where the comparison then reports what differs. Checked by
 * psx_override_try while the original runs nested. */
static bool vstop_match(psx *p)
{
    if (p->cpu.r[29] != p->vstop_want->r[29] && !(p->cpu.pend_reg == 29 && p->cpu.pend_val == p->vstop_want->r[29]))
        return false;
    if (!p->vstop_regs) return true;
    return (reg_diff(p, p->vstop_want) & p->vstop_mask) == 0 || p->cycles >= p->vstop_time;
}

/* Runs the original from the current state, interrupts held off so that
 * IRQ handlers cannot touch RAM in between (they run right after), until it
 * reaches the native's end state. False when it does not within 'budget'
 * cycles: a routine that never returns to its caller (a mid-function entry
 * whose original returns further up) used to run the whole game nested,
 * with interrupts off, until the CD-ROM read past the end of the disc. */
static bool run_original_to(psx *p, u32 stop_pc, const psx_cpu *want, bool regs, u32 live, u64 time, u64 budget)
{
    u32 phys = stop_pc & 0x1FFFFFFFu, sr = p->cpu.cop0[C0_SR];
    u8 bit = (u8)(1u << ((phys >> 2) & 7));
    u64 end = p->cycles + budget;
    bool had;
    if (phys >= PSX_RAM_SIZE) return false;
    had = (p->ovr_bitmap[phys >> 5] & bit) != 0;
    p->ovr_bitmap[phys >> 5] |= bit;
    p->vstop_pc = stop_pc;
    p->vstop_want = want;
    p->vstop_regs = regs;
    p->vstop_mask = live;
    p->vstop_time = p->cycles + time;
    p->vstop_hit = false;
    p->ovr_busy = true;
    p->cpu.cop0[C0_SR] &= ~1u;
    while (!p->vstop_hit && !p->halted && p->cycles < end) {
        u64 target = p->next_event;
        if (target > p->cycles + 2048) target = p->cycles + 2048;
        if (target > end) target = end;
        if (target <= p->cycles) target = p->cycles + 1;
        p->stop = false;
        cpu_run(p, target);
        if (p->cycles >= p->next_event) psx_dispatch(p);
    }
    p->stop = false;
    p->cpu.cop0[C0_SR] = sr;
    p->ovr_busy = false;
    p->vstop_pc = 0;
    p->vstop_want = NULL;
    if (!had) p->ovr_bitmap[phys >> 5] &= (u8)~bit;
    return p->vstop_hit;
}

static void report_regs(psx_override *o, u32 diff, u32 at, u32 caller)
{
    static const char *const names[32] = {
        "zero", "at", "v0", "v1", "a0", "a1", "a2", "a3", "t0", "t1", "t2", "t3", "t4", "t5", "t6", "t7",
        "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7", "t8", "t9", "k0", "k1", "gp", "sp", "fp", "ra"};
    char list[160];
    size_t n = 0;
    int i;
    list[0] = 0;
    for (i = 1; i < 32 && n + 6 < sizeof(list); i++)
        if (diff & (1u << i)) n += (size_t)snprintf(list + n, sizeof(list) - n, " %s", names[i]);
    NR_ERR("ovr", "%s: registers differ where the native resumes (%08X):%s (caller pc %08X)", o->name, at, list, caller);
}

/* Of the registers in 'taint' (live by the static pass, different between
 * the original and the native), those the original really reads before
 * writing them: the machine runs on from the resume point, one instruction
 * at a time with interrupts held off, through returns and calls, then goes
 * back. The static pass counts v0 and v1 as read by every caller, which a
 * caller that writes them first does not. Up to 4096 instructions; what is
 * still open then (or at a system call, or in the kernel) counts as read. */
static u32 follow_reads(psx *p, u32 taint, u8 *ram_tmp, u8 *scr_tmp)
{
    dev_state d;
    u32 read = 0;
    int n;
    if (!dev_save(p, &d)) return taint;
    memcpy(ram_tmp, p->ram, PSX_RAM_SIZE);
    memcpy(scr_tmp, p->scratch, PSX_SCRATCH_SIZE);
    p->ovr_busy = true;
    p->cpu.cop0[C0_SR] &= ~1u;
    for (n = 0; n < 4096 && taint && !p->halted; n++) {
        u32 pc = p->cpu.pc, phys = pc & 0x1FFFFFFFu, use, def, t;
        int k;
        if (phys < 0x10000u || phys >= PSX_RAM_SIZE) break;
        k = mips_use_def(psx_ram_r32(p, pc), pc, &use, &def, &t);
        read |= use & taint;
        taint &= ~use;
        if (k == K_ANY) break;
        taint &= ~def;
        p->stop = false;
        cpu_run(p, p->cycles + 1);
        if (p->cycles >= p->next_event) psx_dispatch(p);
    }
    read |= taint;
    p->stop = false;
    p->ovr_busy = false;
    dev_restore(p, &d);
    memcpy(p->ram, ram_tmp, PSX_RAM_SIZE);
    memcpy(p->scratch, scr_tmp, PSX_SCRATCH_SIZE);
    dev_free(&d);
    return read;
}

/* Verification: the native runs from the current state, then the machine
 * (RAM, scratchpad, CPU, devices, clock) goes back and the original runs to
 * the point where the native stopped. The original's results are kept. */
static bool verify_call(psx *p, psx_override *o)
{
    u8 *ram0 = (u8 *)malloc(PSX_RAM_SIZE), *ram_nat = (u8 *)malloc(PSX_RAM_SIZE);
    u8 scr0[PSX_SCRATCH_SIZE], scr_nat[PSX_SCRATCH_SIZE];
    psx_cpu cpu0 = p->cpu, ncpu;
    u64 c0 = p->cycles, ncyc = 0, budget;
    u32 stop_pc, regs = 0, live = 0;
    bool resumes, same;
    dev_state dev0;
    if (!ram0 || !ram_nat || !dev_save(p, &dev0)) { free(ram0); free(ram_nat); return false; }
    memcpy(ram0, p->ram, PSX_RAM_SIZE);
    memcpy(scr0, p->scratch, sizeof(scr0));

    /* 1) native */
    p->ovr_resume = 0;
    if (!o->fn(p, &ncyc)) {
        o->declined++;
        goto run_original_normally;
    }
    resumes = p->ovr_resume != 0;
    stop_pc = resumes ? p->ovr_resume : p->cpu.r[31];
    p->ovr_resume = 0;
    ncpu = p->cpu;
    if (ncpu.pend_reg) { ncpu.r[ncpu.pend_reg] = ncpu.pend_val; ncpu.pend_reg = 0; }
    memcpy(ram_nat, p->ram, PSX_RAM_SIZE);
    memcpy(scr_nat, p->scratch, sizeof(scr_nat));

    /* 2) original from the same starting state, devices included */
    dev_restore(p, &dev0);
    memcpy(p->ram, ram0, PSX_RAM_SIZE);
    memcpy(p->scratch, scr0, sizeof(scr0));
    p->cpu = cpu0;
    budget = ncyc * 8 + 600000;   /* the modelled time with room, plus a frame */
    if (resumes) live = live_mask(p, o, stop_pc);
    if (!run_original_to(p, stop_pc, &ncpu, resumes, live, ncyc, budget)) {
        o->verified_bad++;
        NR_ERR("ovr", "%s: the original did not reach the native's end (pc %08X) within %llu cycles (caller pc %08X)",
               o->name, stop_pc, (unsigned long long)budget, cpu0.r[31]);
        goto run_original_normally;
    }

    /* 3) compare; the original's results, timing and devices stay */
    if (resumes) regs = reg_diff(p, &ncpu) & live;
    if (regs) regs = follow_reads(p, regs, ram0, scr0);
    same = memcmp(p->ram, ram_nat, PSX_RAM_SIZE) == 0 && memcmp(p->scratch, scr_nat, sizeof(scr0)) == 0 &&
           (resumes ? regs == 0 : p->cpu.r[2] == ncpu.r[2]);
    if (same) o->verified_ok++;
    else {
        o->verified_bad++;
        report_diff(cpu0.r[31], o, p->ram, ram_nat, PSX_RAM_SIZE, "RAM");
        report_diff(cpu0.r[31], o, p->scratch, scr_nat, sizeof(scr0), "scratchpad");
        if (!resumes && p->cpu.r[2] != ncpu.r[2]) NR_ERR("ovr", "%s: v0 original=%08X native=%08X", o->name, p->cpu.r[2], ncpu.r[2]);
        if (regs) report_regs(o, regs, stop_pc, cpu0.r[31]);
    }
    o->orig_cycles += p->cycles - c0;
    o->native_cycles += ncyc;
    dev_free(&dev0);
    free(ram0);
    free(ram_nat);
    return true;

run_original_normally:
    /* the machine goes back to the call and the original runs as usual */
    dev_restore(p, &dev0);
    memcpy(p->ram, ram0, PSX_RAM_SIZE);
    memcpy(p->scratch, scr0, sizeof(scr0));
    p->cpu = cpu0;
    dev_free(&dev0);
    free(ram0);
    free(ram_nat);
    return false;
}

/* Runs a native routine and charges its modelled time.
 *
 * Routines may run across the events that psx_native_horizon allows, up to
 * the first event that changes device state they read (watch).
 *
 * The time is normally a stall at the continuation address, consumed with
 * interrupts serviced. It is charged at once instead when the routine ends
 * on the instruction that crosses its bound (the event is then dispatched
 * after it, as for the original code), for slice polls, and while an
 * interrupted routine owns the pending stall. */
static bool try_native(psx *p, psx_override *o, u64 until, u64 *cyc)
{
    bool nested = p->stall != 0, ok;
    u64 real = p->next_event > until ? p->next_event : until, bound = real;
    if (!nested && o->watch != PSX_EV_ALL) {
        u64 h = psx_native_horizon(p);
        int e;
        for (e = 0; e < EV_COUNT; e++)
            if ((o->watch & (1u << e)) && p->ev_time[e] < h) h = p->ev_time[e];
        if (h > bound) bound = h;
    }
    p->ovr_resume = 0;
    p->next_event = bound;
    ok = o->slice_poll ? o->slice_poll(p, bound, cyc) : o->fn(p, cyc);
    psx_update_next_event(p);
    if (!ok) return false;
    NR_DBG("ovr", "%s cycle=%llu cost=%llu", o->name, (unsigned long long)p->cycles, (unsigned long long)*cyc);
    /* A bounded batch can resume inside its original loop. */
    if (p->ovr_resume) o->resumed++;
    cpu_set_pc(p, p->ovr_resume ? p->ovr_resume : p->cpu.r[31]);
    p->ovr_resume = 0;
    if (!o->interruptible &&
        (o->slice_poll || *cyc >= bound - p->cycles || (nested && *cyc <= real - p->cycles))) {
        p->cycles += *cyc;
        return true;
    }
    p->stall = *cyc;
    p->stall_pc = p->cpu.pc;
    return true;
}

/* Whether an instruction may read or write a general register (a superset:
 * every register field counts, whatever the format). */
static bool may_use_register(u32 instr, u32 reg)
{
    u32 op = instr >> 26;
    if (((instr >> 21) & 31) == reg || ((instr >> 16) & 31) == reg || ((instr >> 11) & 31) == reg) return true;
    return reg == 31 && (op == 3 || (op == 1 && (instr & 0x00100000u)));
}

bool (*psx_step_hook)(psx *p, u64 until);

bool psx_override_try(psx *p, u32 pc, u64 until)
{
    int i;
    u32 phys = pc & 0x1FFFFFFFu;
    if (p->ovr_busy) {
        /* the original running nested for --verify-natives stops here */
        if (p->vstop_want && pc == p->vstop_pc && !p->cpu.branch && vstop_match(p)) {
            p->vstop_hit = true;
            p->stop = true;
            return true;
        }
        return false;
    }
    for (i = 0; i < p->novr; i++) {
        psx_override *o = &p->ovr[i];
        u64 cyc = 0;
        if (o->resume_poll && pc > o->addr && pc < o->resume_end && !p->ovr_verify)
            return o->resume_poll(p, until) || (psx_step_hook && psx_step_hook(p, until));
        if (p->cpu.branch || (o->addr & 0x1FFFFFFFu) != phys) continue;
        o->calls++;
#ifdef NR_AUDIT
        audit_reset();
#endif
        if (o->observe_only) { o->fn(p, &cyc); return false; }
        /* A routine that waits for an interrupt or a device (a flag set by
         * the VSync handler, the GPU status, the CD-ROM status) cannot run
         * nested with interrupts held off: the original would spin while the
         * drive kept reading (from a snapshot the CD-ROM ran past the end of
         * the disc and the game stopped). Verification runs the original. */
        if (p->ovr_verify) return o->no_verify ? false : verify_call(p, o);
        /* A load still in its delay slot can complete now when the first
         * instruction of the routine does not use its register: that
         * instruction is the only one that would see the old value. */
        if (p->cpu.pend_reg && !may_use_register(psx_ram_r32(p, pc), p->cpu.pend_reg)) {
            p->cpu.r[p->cpu.pend_reg] = p->cpu.pend_val;
            p->cpu.pend_reg = 0;
        }
        if (try_native(p, o, until, &cyc)) return true;
        /* The routine-level code cannot run here: step the original
         * instructions in C until the next entry point or event. */
        if (psx_step_hook && psx_step_hook(p, until)) {
            o->stepped++;
            return true;
        }
#ifdef NR_AUDIT
        audit_decline(p, o, until);
#endif
        o->declined++;
        return false; /* native code declined: run the original */
    }
    /* Inside a covered routine (resumed after an event or interrupt). */
    return psx_step_hook && !p->ovr_verify && psx_step_hook(p, until);
}

void psx_override_report(psx *p)
{
    int i;
    for (i = 0; i < p->novr; i++) {
        psx_override *o = &p->ovr[i];
        NR_INFO("ovr", "%-34s @ %08X calls=%llu declined=%llu stepped=%llu verified_ok=%llu mismatched=%llu", o->name,
                o->addr, (unsigned long long)o->calls, (unsigned long long)o->declined, (unsigned long long)o->stepped,
                (unsigned long long)o->verified_ok, (unsigned long long)o->verified_bad);
        if (o->orig_cycles)
            NR_INFO("ovr", "    measured cycles: original=%llu native model=%llu (%.3f)", (unsigned long long)o->orig_cycles,
                    (unsigned long long)o->native_cycles, (double)o->native_cycles / (double)o->orig_cycles);
    }
}
