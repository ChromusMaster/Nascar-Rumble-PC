/* Single-threaded headless audit. Each refusal ends at the first observed
 * return PC. Repeated loop attempts share a return and overlap in cost. */
#include "psx.h"
#include <stdlib.h>
#include <string.h>

typedef struct refusal {
    struct refusal *next;
    const char *name, *reason;
    u32 pc, ra, sp;
    u64 frame, start, window;
} refusal;

static refusal *pending[65536];
static FILE *events, *devices;
static const char *reason;
static u32 active;
static u64 frame;
static bool failed;
/* Instructions the interpreter executed while a refused call was active. */
static u32 *refused_hits;
static u64 hw[8192][6];

bool nr_reject(const char *site)
{
    if (!reason || strcmp(site, "rollback at event boundary")) reason = site;
    return false;
}

/* Local map investigation. Keep only distinct incoming addresses per
 * observed target and the frequency of each transition. */
typedef struct audit_edge {
    u32 source, target, link;
    u64 count;
    struct audit_edge *next;
} audit_edge;
static u8 missing[PSX_RAM_SIZE / 4];
static audit_edge *incoming[1024];
static FILE *transitions;
static u32 previous;

static bool trace_open(void)
{
    const char *input = getenv("NR_UNMAPPED_SITES");
    const char *output = getenv("NR_UNMAPPED_EDGES");
    if (!input && !output) return true;
    if (!input || !output) return false;
    FILE *f = nr_fopen(input, "rb");
    if (!f) return false;
    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        unsigned pc;
        if (sscanf(line, "%x", &pc) == 1 && pc >= 0x80010000u && pc < 0x80200000u)
            missing[(pc & 0x1fffffu) >> 2] = 1;
    }
    bool ok = !ferror(f);
    if (fclose(f) || !ok) return false;
    transitions = nr_fopen(output, "wb");
    return transitions != NULL;
}

void audit_transition(const psx_cpu *c)
{
    if (!transitions) return;
    u32 src = previous, pc = c->pc;
    previous = pc;
    if (!missing[(pc & 0x1fffffu) >> 2]) return;
    audit_edge **head = &incoming[(pc >> 2) & 1023];
    for (audit_edge *e = *head; e; e = e->next) {
        if (e->target == pc && e->source == src && e->link == c->r[31]) {
            ++e->count;
            return;
        }
    }
    audit_edge *e = malloc(sizeof(*e));
    if (!e) { failed = true; return; }
    *e = (audit_edge){src, pc, c->r[31], 1, *head};
    *head = e;
}

static void trace_close(void)
{
    if (!transitions) return;
    fprintf(transitions,"previous_aot\tpc\tlive_link\tvisits\n");
    for (unsigned i=0; i<1024; ++i) {
        while (incoming[i]) {
            audit_edge *e = incoming[i];
            incoming[i] = e->next;
            fprintf(transitions,"%08X\t%08X\t%08X\t%llu\n",
                    e->source,e->target,e->link,(unsigned long long)e->count);
            free(e);
        }
    }
    failed |= ferror(transitions) != 0;
    failed |= fclose(transitions) != 0;
    transitions = NULL;
}

bool audit_open(void)
{
    const char *a = getenv("NR_REFUSALS"), *b = getenv("NR_HARDWARE");
    if (getenv("NR_REFUSED_PCS") && !(refused_hits = calloc(PSX_RAM_SIZE / 4, sizeof(u32)))) return false;
    if (!a && !b) return true;
    if (!a || !b || !(events = nr_fopen(a, "wb")) || !(devices = nr_fopen(b, "wb"))) {
        if (events) fclose(events);
        events = NULL;
        return false;
    }
    if (!trace_open()) {
        fclose(events);
        fclose(devices);
        events = devices = NULL;
        return false;
    }
    fprintf(events,"name\tpc\tcaller_ra\tcaller_pc_candidate\tsp\tframe\treason\twindow\tstart_aot\taot_until_ra\tstatus\n");
    return true;
}

void audit_frame(u64 n) { frame = n; }
void audit_reset(void) { reason = NULL; }

void audit_decline(psx *p, const psx_override *o, u64 until)
{
    if (!events || !p->pcprof) return;
    refusal *e = malloc(sizeof(*e));
    if (!e) { failed = true; return; }
    u32 ra = p->cpu.r[31], sp = p->cpu.r[29];
    /* Internal calls replace the live link. Recover the saved outer link. */
    if (p->cpu.pc > 0x8009ab20u && p->cpu.pc <= 0x8009ad80u &&
        (sp & 0x1fffffffu) <= PSX_RAM_SIZE - 40 && !(sp & 3))
        ra = psx_ram_r32(p, sp + 32);
    /* Geometry paths reuse the link register as a packet pointer.
     * The two epilogues restore it from distinct stack layouts. */
    u32 saved = 0;
    if ((p->cpu.pc > 0x80062de0u && p->cpu.pc < 0x8006327cu)) saved = 56;
    if (p->cpu.pc == 0x80015c0cu || p->cpu.pc == 0x80015c80u ||
        p->cpu.pc == 0x80015f10u) saved = 36;
    u32 pc = p->cpu.pc;
    if (pc > 0x8003b8c4u && pc <= 0x8003bd30u) saved = 164;
    if (pc > 0x80039e80u && pc < 0x8003b000u && !strcmp(o->name,"ObjectEffects")) saved = 164;
    if (pc > 0x80038208u && pc <= 0x80038780u) saved = 172;
    if (pc == 0x8004483cu) saved = 32;
    if (pc == 0x80058ac0u || pc == 0x80058bc4u || pc == 0x800584d0u ||
        pc == 0x800584d8u || pc == 0x80059510u) saved = 220;
    if (pc == 0x8001ca10u || pc == 0x800a3f74u) saved = 24;
    if (pc == 0x80098a80u) saved = 28;
    if (pc == 0x80065b18u || pc == 0x80065b84u) saved = 124;
    if (pc == 0x8009e5e4u) saved = 40;
    if (pc == 0x80090e1cu) saved = 40;
    if (pc > 0x8009eca4u && pc < 0x8009f080u && !strcmp(o->name,"CdCommand")) saved = 52;
    if (saved && !(sp & 3) && psx_ram_ptr(p, sp + saved))
        ra = psx_ram_r32(p, sp + saved);
    u32 key = (ra >> 2) & 65535;
    const char *why = reason ? reason : "predicate";
    if (!strcmp(why, "!ready(p)") || !strncmp(why, "!pad_window(", 12) ||
        !strncmp(why, "!fits_before_event(", 19) || !strncmp(why, "!event_window(", 14)) {
        if (!strcmp(why, "!ready(p)") && p->stall) why = "outer_stall";
        else if (p->cpu.pend_reg && strncmp(why, "!event_window(", 14)) why = "pending_load";
        else if (p->cpu.cop0[C0_SR] & 0x10000) why = "cache_isolated";
        else if (p->cycles_per_instr != 1) why = "cycles_per_instruction";
        else if (p->next_event <= p->cycles && strncmp(why, "!pad_window(", 12)) why = "event_due";
    }
    if (!strncmp(why, "!pad_window(", 12) && until > p->cycles)
        why = "short dispatch window";
    *e = (refusal){ pending[key], o->name, why,
        p->cpu.pc, ra, p->cpu.r[29], frame, p->pcprof->aot_steps,
        until > p->cycles ? until - p->cycles : 0 };
    pending[key] = e;
    active++;
}

static void emit(refusal *e, u64 steps, const char *status)
{
    fprintf(events,"%s\t%08X\t%08X\t%08X\t%08X\t%llu\t%s\t%llu\t%llu\t%llu\t%s\n",
        e->name,e->pc,e->ra,e->ra >= 8 ? e->ra-8 : 0,e->sp,(unsigned long long)e->frame,e->reason,
        (unsigned long long)e->window,(unsigned long long)e->start,
        (unsigned long long)(steps-e->start),status);
    free(e);
    active--;
}

void audit_pc(psx *p)
{
    if (!active) return;
    u32 pc = p->cpu.pc;
    if (refused_hits && (pc & 0x1fffffffu) < PSX_RAM_SIZE) ++refused_hits[(pc & 0x1fffffu) >> 2];
    refusal **slot = &pending[(pc >> 2) & 65535];
    while (*slot) {
        refusal *e = *slot;
        if (e->ra == pc) {
            *slot = e->next;
            emit(e,p->pcprof->aot_steps,"ra_seen");
        } else slot = &e->next;
    }
}

void audit_io(u32 ph, int width, bool write)
{
    if (devices && ph >= 0x1f801000u && ph < 0x1f803000u)
        ++hw[ph-0x1f801000u][3*write + width/2];
}

bool audit_close(u64 steps)
{
    const char *cover = getenv("NR_REFUSED_PCS");
    if (refused_hits && cover) {
        FILE *f = nr_fopen(cover, "wb");
        if (!f) failed = true;
        else {
            for (unsigned i = 0; i < PSX_RAM_SIZE / 4; i++)
                if (refused_hits[i]) fprintf(f, "%08X\t%u\n", 0x80000000u + i * 4, refused_hits[i]);
            failed |= ferror(f) != 0;
            failed |= fclose(f) != 0;
        }
    }
    free(refused_hits);
    refused_hits = NULL;
    if (!events) return true;
    trace_close();
    for (unsigned i=0; i<65536; i++) {
        while (pending[i]) {
            refusal *e = pending[i];
            pending[i] = e->next;
            emit(e,steps,"censored");
        }
    }
    fprintf(devices,"device\taddress\tdirection\tbytes\tbus_accesses\n");
    for (unsigned i=0; i<8192; i++) {
        const char *name = i>=0xc00 && i<0x1000 ? "SPU" :
            i>=0x810 && i<0x818 ? "GPU" : i>=0x80 && i<0x100 ? "DMA" :
            i>=0x100 && i<0x130 ? "Timers" : i>=0x40 && i<0x50 ? "Pad" :
            i>=0x70 && i<0x78 ? "IRQ" : "other";
        for (int j=0;j<6;j++) if (hw[i][j])
            fprintf(devices,"%s\t%08X\t%s\t%d\t%llu\n",name,0x1f801000u+i,
                j<3?"read":"write",1<<(j%3),(unsigned long long)hw[i][j]);
    }
    failed |= ferror(events) || ferror(devices);
    failed |= fclose(events)!=0;
    failed |= fclose(devices)!=0;
    events = devices = NULL;
    return !failed;
}
