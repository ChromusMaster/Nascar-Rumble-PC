/* Machine glue: creation, reset, scheduler, interrupt controller, frame loop. */
#include "psx.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

psx *psx_create(void)
{
    psx *p = (psx *)calloc(1, sizeof(psx));
    if (!p) return NULL;
    p->ram = (u8 *)calloc(1, PSX_RAM_SIZE);
    p->bios = (u8 *)calloc(1, PSX_BIOS_SIZE);
    if (!p->ram || !p->bios) { psx_destroy(p); return NULL; }
    gpu_init(p);
    spu_init(p);
    mdec_init(p);
    if (!p->gpu.vram || !p->spu.ram || !p->spu.out || !p->spu.ext || !p->mdec.in || !p->mdec.out) { psx_destroy(p); return NULL; }
    if (!hle_init(p)) { psx_destroy(p); return NULL; }
    p->cycles_per_instr = 1;
    psx_reset(p);
    return p;
}

void psx_destroy(psx *p)
{
    if (!p) return;
    hle_free(p);
    mdec_free(p);
    spu_free(p);
    gpu_free(p);
    free(p->ovr);
    free(p->ovr_bitmap);
    free(p->ram);
    free(p->bios);
    free(p);
}

void psx_reset(psx *p)
{
    int i;
    memset(p->ram, 0, PSX_RAM_SIZE);
    memset(p->scratch, 0, sizeof(p->scratch));
    p->i_stat = p->i_mask = 0;
    memset(p->mem_ctrl, 0, sizeof(p->mem_ctrl));
    p->ram_size = 0x00000B88;
    p->cache_ctrl = 0;
    p->cycles = 0;
    p->stop = false;
    p->halted = false;
    p->halt_reason[0] = 0;
    p->instr_count = 0;
    for (i = 0; i < EV_COUNT; i++) p->ev_time[i] = UINT64_MAX;
    p->next_event = UINT64_MAX;
    cpu_reset(p);
    gte_reset(&p->gte);
    dma_reset(p);
    timers_reset(p);
    gpu_reset(p);
    cdrom_reset(p);
    spu_reset(p);
    mdec_reset(p);
    sio_reset(p);
    hle_reset(p);
}

void psx_attach_disc(psx *p, nr_disc *d) { p->disc = d; }

void psx_halt(psx *p, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(p->halt_reason, sizeof(p->halt_reason), fmt, ap);
    va_end(ap);
    p->halted = true;
    p->stop = true;
    NR_ERR("psx", "HALT: %s (pc=%08X)", p->halt_reason, p->cpu.cur_pc);
}

/* ------------------------------------------------------------ scheduler */

void psx_update_next_event(psx *p)
{
    u64 m = UINT64_MAX;
    int i;
    for (i = 0; i < EV_COUNT; i++) if (p->ev_time[i] < m) m = p->ev_time[i];
    p->next_event = m;
}

void psx_schedule(psx *p, int ev, u64 delta)
{
    p->ev_time[ev] = p->cycles + (delta ? delta : 1);
    psx_update_next_event(p);
}

void psx_schedule_periodic(psx *p, int ev, u64 delta)
{
    u64 base = p->ev_due ? p->ev_due : p->cycles;
    p->ev_time[ev] = base + (delta ? delta : 1);
    psx_update_next_event(p);
}

void psx_unschedule(psx *p, int ev)
{
    p->ev_time[ev] = UINT64_MAX;
    psx_update_next_event(p);
}

void psx_dispatch(psx *p)
{
    int i;
    bool any = true;
    while (any) {
        any = false;
        for (i = 0; i < EV_COUNT; i++) {
            if (p->ev_time[i] <= p->cycles) {
                p->ev_due = p->ev_time[i];
                p->ev_time[i] = UINT64_MAX;
                any = true;
                switch (i) {
                case EV_GPU_LINE: gpu_event(p); break;
                case EV_TIMER0: timers_event(p, 0); break;
                case EV_TIMER1: timers_event(p, 1); break;
                case EV_TIMER2: timers_event(p, 2); break;
                case EV_CDROM: cdrom_event(p); break;
                case EV_CDROM_READ: cdrom_read_event(p); break;
                case EV_DMA: dma_event(p); break;
                case EV_SPU: spu_event(p); break;
                case EV_SIO: sio_event(p); break;
                default: break;
                }
                p->ev_due = 0;
            }
        }
    }
    psx_update_next_event(p);
}

/* A routine that touches only RAM, scratchpad and the GTE may keep running
 * across an event when dispatching that event later changes nothing the
 * routine or the code after it can observe. The original code has the
 * event dispatched after the instruction that reaches it; a native call
 * has it dispatched on time (stall) or after the call (charged at once).
 * Every due event is dispatched before the next instruction (cpu_run), so
 * this is equivalent for events that raise no accepted interrupt and do
 * not schedule from the dispatch cycle:
 *  - timers count exactly whenever they are brought up to date, and their
 *    next event follows from the counter, unless timer 0 is synchronised
 *    to hblank or timer 1 is gated by vblank;
 *  - line events are periodic; SPU batches are caught up on register
 *    access; DMA completions and SIO acknowledgements only set flags.
 * CD-ROM events schedule their follow-ups from the dispatch cycle and
 * always bound the routine. */
#define NR_HORIZON_CAP (1ull << 24)

u64 psx_native_horizon(const psx *p)
{
    const psx_timer *t0 = &p->timers[0], *t1 = &p->timers[1];
    u64 h = UINT64_MAX, v;
    u32 m = p->i_mask, sr = p->cpu.cop0[C0_SR];
    bool irq = (sr & 1) && (sr & 0x400);
    int t;
#define NR_BOUND(ev) do { if (p->ev_time[ev] < h) h = p->ev_time[ev]; } while (0)
    NR_BOUND(EV_CDROM);
    NR_BOUND(EV_CDROM_READ);
    for (t = 0; t < 3; t++)
        if (irq && (p->timers[t].mode & 0x30) && (m & (1u << (IRQ_TMR0 + t)))) NR_BOUND(EV_TIMER0 + t);
    if ((t0->mode & 1) || ((t1->mode & 0x100) && (t1->mode & 0x30) && irq && (m & (1u << IRQ_TMR1))))
        NR_BOUND(EV_GPU_LINE);
    else if ((irq && (m & (1u << IRQ_VBLANK))) || ((t1->mode & 1) && !(t1->mode & 0x100)) ||
             (irq && (t1->mode & 0x30) && (m & (1u << IRQ_TMR1)))) {
        if ((v = gpu_vblank_change_bound(p)) < h) h = v;
    }
    if (irq && (m & (1u << IRQ_DMA))) NR_BOUND(EV_DMA);
    if (irq && (m & (1u << IRQ_SIO0))) NR_BOUND(EV_SIO);
    if (irq && (m & (1u << IRQ_SPU)) && (p->spu.ctrl & 0x8040u) == 0x8040u) NR_BOUND(EV_SPU);
#undef NR_BOUND
    if (h > p->cycles && h - p->cycles > NR_HORIZON_CAP) h = p->cycles + NR_HORIZON_CAP;
    return h < p->next_event ? p->next_event : h;
}

/* ------------------------------------------------------------ interrupts */

void psx_update_irq(psx *p)
{
    if (p->i_stat & p->i_mask) p->cpu.cop0[C0_CAUSE] |= 0x400u;
    else p->cpu.cop0[C0_CAUSE] &= ~0x400u;
}

void psx_irq(psx *p, int line)
{
    p->i_stat |= 1u << line;
    psx_update_irq(p);
}

/* ------------------------------------------------------------ frame loop */

void psx_run_frame(psx *p)
{
    p->gpu.frame_ready = false;
    p->stop = false;
    while (!p->gpu.frame_ready && !p->halted) {
        u64 target = p->next_event;
        if (target > p->cycles + 2048) target = p->cycles + 2048;
        if (target <= p->cycles) target = p->cycles + 1;
        cpu_run(p, target);
        if (p->cycles >= p->next_event) psx_dispatch(p);
        if (p->stop && !p->halted) p->stop = false;
    }
}

/* ------------------------------------------------------------ snapshots */

#define ST_MAGIC 0x5453524Eu   /* "NRST" */
/* To be raised when a snapshot of the version before would be read wrongly
 * although the sizes and places below are the same: a field with another
 * meaning, or other kernel stubs in the console's RAM (hle_bios.c). */
#define ST_VERSION 1u

u32 psx_state_layout(void)
{
#define AT(f) (u32)offsetof(psx, f), (u32)sizeof(((psx *)0)->f)
    const u32 v[] = {
        ST_VERSION, (u32)sizeof(psx), AT(cpu), AT(gte), AT(scratch), AT(i_stat), AT(mem_ctrl), AT(dma), AT(timers), AT(gpu), AT(cd), AT(spu),
        AT(mdec), AT(sio), AT(cycles), AT(ev_time), AT(ev_due), AT(halt_reason), AT(host), AT(ovr_resume), AT(instr_count), AT(stall), AT(oc_count),
        (u32)offsetof(psx_gpu, disp_mode), (u32)offsetof(psx_cdrom, data), (u32)offsetof(psx_cdrom, data_len), (u32)offsetof(psx_spu, v),
        (u32)sizeof(psx_spu_voice), (u32)offsetof(psx_mdec, state), (u32)offsetof(psx_sio, step)
    };
#undef AT
    return nr_crc32(0, v, sizeof(v));
}

typedef struct { u8 *p; size_t n, cap; bool ok; } wbuf;

static void wput(wbuf *b, const void *d, size_t n)
{
    if (!b->ok) return;
    if (b->n + n > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : (4u << 20);
        u8 *q;
        while (nc < b->n + n) nc *= 2;
        q = (u8 *)realloc(b->p, nc);
        if (!q) { b->ok = false; return; }
        b->p = q;
        b->cap = nc;
    }
    memcpy(b->p + b->n, d, n);
    b->n += n;
}

bool psx_state_save(const psx *p, u8 **out, size_t *len)
{
    wbuf b;
    u32 hdr[4];
    void *ext, *hle;
    size_t ext_n, hle_n;
    memset(&b, 0, sizeof(b));
    b.ok = true;
    spu_state_ext((psx *)p, &ext, &ext_n);
    hle_state_blob((psx *)p, &hle, &hle_n);
    hdr[0] = ST_MAGIC; hdr[1] = ST_VERSION; hdr[2] = (u32)sizeof(psx); hdr[3] = (u32)(ext_n + hle_n);
    wput(&b, hdr, sizeof(hdr));
    wput(&b, p, sizeof(psx));
    wput(&b, p->ram, PSX_RAM_SIZE);
    wput(&b, p->gpu.vram, PSX_VRAM_W * PSX_VRAM_H * 2);
    wput(&b, p->spu.ram, PSX_SPU_RAM_SIZE);
    wput(&b, ext, ext_n);
    wput(&b, hle, hle_n);
    if (b.ok) {
        /* the cards stay those of whoever loads it: neither their contents nor
         * the names of the player's folders belong into a snapshot */
        u8 *copy = (u8 *)malloc(hle_n);
        if (!copy) b.ok = false;
        else {
            memcpy(copy, hle, hle_n);
            hle_state_scrub(copy);
            memcpy(b.p + b.n - hle_n, copy, hle_n);
            free(copy);
        }
    }
    wput(&b, p->mdec.in, (size_t)p->mdec.in_len * 2);
    wput(&b, p->mdec.out, (size_t)p->mdec.out_len * 4);
    if (!b.ok) { free(b.p); return false; }
    *out = b.p;
    *len = b.n;
    return true;
}

/* Every count/index of a loaded snapshot must be inside its array: a damaged
 * or foreign .nrs file must not lead to out-of-bounds accesses later. */
static bool state_sane(const psx *s, const psx *keep)
{
    int i;
    const psx_cdrom *c = &s->cd;
    const psx_gpu *g = &s->gpu;
    const psx_mdec *m = &s->mdec;
    if (s->cpu.pend_reg >= 32) return false;
    if (g->cmd_len < 0 || g->cmd_len > 16 || g->cmd_need < 0 || g->cmd_need > 16 || g->state < 0 || g->state > 3) return false;
    if (g->xfer_w > 1024 || g->xfer_h > 512 || g->xfer_cx > g->xfer_w || g->xfer_cy > g->xfer_h) return false;
    if (c->nparam < 0 || c->nparam > 16 || c->nresp < 0 || c->nresp > 16 || c->resp_pos < 0 || c->resp_pos >= 16 ||
        c->nresp2 < 0 || c->nresp2 > 16 || c->data_len < 0 || c->data_len > (int)sizeof(c->data) ||
        c->data_pos < 0 || c->data_pos > c->data_len) return false;
    if (c->audio_r >= CD_AUDIO_FIFO || c->audio_w >= CD_AUDIO_FIFO || c->scan < -1 || c->scan > 1) return false;
    if (m->in_len > keep->mdec.in_cap || m->out_len > keep->mdec.out_cap || m->out_pos > m->out_len ||
        m->param_pos > 64 || m->param_need > 64 || m->state < 0 || m->state > 3 || m->words_left > 0x10000u) return false;
    for (i = 0; i < 24; i++) {
        const psx_spu_voice *v = &s->spu.v[i];
        if (v->counter >= (28u << 12) || v->adsr_phase < 0 || v->adsr_phase > 4) return false;
    }
    if (s->sio.step < 0 || s->sio.step > 4 || s->sio.device < -1 || s->sio.device > 2) return false;
    return true;
}

bool psx_state_load(psx *p, const u8 *in, size_t len)
{
    u32 hdr[4];
    psx keep = *p, s;
    void *ext, *hle;
    u8 *old_hle;
    size_t ext_n, hle_n, need, off;
    if (len < 16 + sizeof(psx)) return false;
    memcpy(hdr, in, sizeof(hdr));
    /* the snapshot is a raw image of this build's structures: the header
     * also rejects files from another byte order or structure layout */
    if (hdr[0] != ST_MAGIC || hdr[1] != ST_VERSION || hdr[2] != (u32)sizeof(psx)) return false;
    spu_state_ext(p, &ext, &ext_n);
    hle_state_blob(p, &hle, &hle_n);
    if (hdr[3] != (u32)(ext_n + hle_n)) return false;
    memcpy(&s, in + 16, sizeof(psx));
    if (!state_sane(&s, &keep)) return false;
    need = 16 + sizeof(psx) + PSX_RAM_SIZE + PSX_VRAM_W * PSX_VRAM_H * 2 + PSX_SPU_RAM_SIZE + ext_n + hle_n +
           (size_t)s.mdec.in_len * 2 + (size_t)s.mdec.out_len * 4;
    if (len < need) return false;
    off = 16 + sizeof(psx) + PSX_RAM_SIZE + PSX_VRAM_W * PSX_VRAM_H * 2 + PSX_SPU_RAM_SIZE;
    if (!spu_state_ext_valid(in + off) || !hle_state_blob_valid(in + off + ext_n)) return false;
    /* everything that can fail is done before the running state is touched */
    old_hle = (u8 *)malloc(hle_n);
    if (!old_hle) return false;
    memcpy(old_hle, hle, hle_n);
    *p = s;
    p->halt_reason[sizeof(p->halt_reason) - 1] = 0;
    /* host-side pointers and settings stay those of the running instance */
    p->ram = keep.ram; p->bios = keep.bios;
    p->gpu.vram = keep.gpu.vram; p->gpu.rec = keep.gpu.rec; p->gpu.pgxp = keep.gpu.pgxp; p->gpu.timing = keep.gpu.timing;
    p->gte.pgxp = keep.gte.pgxp; p->gte.ws_num = keep.gte.ws_num; p->gte.ws_den = keep.gte.ws_den;
    p->spu.ram = keep.spu.ram; p->spu.out = keep.spu.out; p->spu.out_cap = keep.spu.out_cap; p->spu.ext = keep.spu.ext;
    p->spu.out_w = p->spu.out_r = 0;
    p->mdec.in = keep.mdec.in; p->mdec.in_cap = keep.mdec.in_cap; p->mdec.out = keep.mdec.out; p->mdec.out_cap = keep.mdec.out_cap;
    p->hle = keep.hle; p->disc = keep.disc; p->host = keep.host;
    p->ovr = keep.ovr; p->novr = keep.novr; p->ovr_cap = keep.ovr_cap; p->ovr_bitmap = keep.ovr_bitmap; p->ovr_verify = keep.ovr_verify;
    p->ovr_busy = false;
    p->vstop_pc = 0; p->vstop_want = NULL;
    p->trace = keep.trace; p->watch_pc = keep.watch_pc; p->watch_write = keep.watch_write; p->pcprof = keep.pcprof;
    p->cycles_per_instr = keep.cycles_per_instr; p->cpu_overclock = keep.cpu_overclock;
    off = 16 + sizeof(psx);
    memcpy(p->ram, in + off, PSX_RAM_SIZE); off += PSX_RAM_SIZE;
    memcpy(p->gpu.vram, in + off, PSX_VRAM_W * PSX_VRAM_H * 2); off += PSX_VRAM_W * PSX_VRAM_H * 2;
    memcpy(p->spu.ram, in + off, PSX_SPU_RAM_SIZE); off += PSX_SPU_RAM_SIZE;
    memcpy(ext, in + off, ext_n); off += ext_n;
    /* the HLE block holds memory-card buffers and file paths of the running
     * instance: keep those */
    memcpy(hle, in + off, hle_n);
    hle_restore_host_fields(p, old_hle);
    free(old_hle);
    off += hle_n;
    memcpy(p->mdec.in, in + off, (size_t)p->mdec.in_len * 2); off += (size_t)p->mdec.in_len * 2;
    memcpy(p->mdec.out, in + off, (size_t)p->mdec.out_len * 4);
    return true;
}
