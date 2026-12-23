/* Native geometry routines for SLUS-01068. All table data stays in guest RAM.
 * Block timings assume cached execution. Registration is opt-in. */
#include "../app/app.h"
#include "geometry_state.h"
#include "lighting.h"
#include "step.h"
#include <string.h>

static bool span(psx *p, u32 a, u32 size, u32 alignment)
{
    u8 *ptr = psx_ram_ptr(p, a);
    u32 off = a & 0x1fffffffu;
    u32 limit = off < 0x800000u ? PSX_RAM_SIZE : PSX_SCRATCH_SIZE;
    return ptr && !(a & (alignment - 1)) && size <= limit - (a & (limit - 1));
}

static u32 signed_half(u32 v) { return (u32)(s32)(s16)v; }

/* Only RAM and scratchpad loads reach these routines. */
static unsigned load_time(u32 addr)
{
    return (addr & 0x1fffffffu) < 0x800000u ? 5u : 1u;
}

/* A native call commits its outputs before the scheduler advances. Leave
 * calls crossing a device event to the CPU so interrupts see partial work.
 * Bounds include cold cache lines, RAM loads and arithmetic latency. */
static bool event_window(const psx *p, u64 bound)
{
    return (p->cpu.cop0[C0_SR] & (1u << 30)) &&
           !(p->cpu.cop0[C0_SR] & 0x10000u) && p->cycles_per_instr == 1 &&
           p->next_event > p->cycles && p->next_event - p->cycles > bound;
}

static bool fits_before_event(const psx *p, u64 bound)
{
    return !p->cpu.pend_reg && event_window(p, bound);
}

static bool normalize_components(psx *p, u64 *cycles, bool wide)
{
    if (!fits_before_event(p, 300)) return false;
    u32 addr = p->cpu.r[4], lookup = wide ? p->cpu.r[28] + 0x4c4 : 0x800af5a8u;
    u32 table, offset = wide ? 0x1f54u : 0;
    if (!span(p, lookup, 4, 4)) return false;
    table = psx_ram_r32(p, lookup);
    psx_gte state = p->gte;
    s32 v[3], peak = 0, shift;
    u32 sum = 0, index, entry, factor;
    int i;
    bool negative[3], larger_y = false, larger_z = false;
    int input_shift;
    if (!span(p, addr, wide ? 12 : 6, wide ? 4 : 2)) return false;
    for (i = 0; i < 3; ++i) {
        s32 magnitude;
        v[i] = wide ? (s32)psx_ram_r32(p, addr + 4u * (u32)i) : (s16)psx_ram_r16(p, addr + 2u * (u32)i);
        if (v[i] == INT32_MIN) return false;
        magnitude = v[i] < 0 ? -v[i] : v[i];
        negative[i] = v[i] < 0;
        if (magnitude > peak) {
            peak = magnitude;
            if (i == 1) larger_y = true;
            if (i == 2) larger_z = true;
        }
    }
    input_shift = shift = (s32)(nr_sign_count((u32)peak) & 31u) - 18;
    for (i = 0; i < 3; ++i) {
        v[i] = shift < 0 ? v[i] >> -shift : v[i] * (1 << shift);
        sum += (u32)nr_square16((s16)v[i]) >> 12;
    }
    state.data.sign_input = sum;
    state.data.sign_count = nr_sign_count(sum);
    shift = 22 - (s32)(state.data.sign_count & ~1u);
    if (shift < 0) shift = 0;
    index = sum >> shift;
    if (!span(p, table, 2 * (index + 1), 2)) return false;
    entry = psx_ram_r16(p, table + 2 * index);
    factor = (u32)((s32)((entry >> 5) << (entry & 31)) >> ((wide ? 2 : 6) + shift / 2));
    state.data.ir[0] = signed_half(factor);
    for (i = 0; i < 3; ++i) state.data.ir[i + 1] = (u32)v[i];
    gte_scale_q12(&state, false);
    for (i = 0; i < 3; ++i) {
        if (wide) psx_ram_w32(p, addr + 4u * (u32)i, state.data.mac[i + 1]);
        else psx_ram_w16(p, addr + 2u * (u32)i, (u16)state.data.mac[i + 1]);
    }
    p->gte = state;
    *cycles = 3 * load_time(addr) + load_time(lookup) + load_time(table) + 10;
    *cycles += cpu_native_block(p, 0x1655c + offset, negative[0] ? 0x16574 + offset : 0x16570 + offset);
    *cycles += cpu_native_block(p, 0x16574 + offset, negative[1] ? 0x16580 + offset : 0x1657c + offset);
    *cycles += cpu_native_block(p, 0x16580 + offset, negative[2] ? 0x1658c + offset : 0x16588 + offset);
    *cycles += cpu_native_block(p, 0x1658c + offset, larger_y ? 0x165a0 + offset : 0x16598 + offset);
    *cycles += cpu_native_block(p, 0x165a0 + offset, larger_z ? 0x165ac + offset : 0x165a8 + offset);
    *cycles += cpu_native_block(p, 0x165ac + offset, input_shift < 0 ? 0x165e0 + offset : 0x165d0 + offset);
    if (input_shift >= 0)
        *cycles += cpu_native_block(p, 0x165e0 + offset, input_shift ? 0x165f4 + offset : 0x165e8 + offset);
    if (wide) {
        *cycles += cpu_native_block(p, 0x18548, shift > 0 ? 0x18598 : 0x1859c);
        *cycles += cpu_native_block(p, 0x1859c, 0x185fc);
    } else {
        *cycles += cpu_native_block(p, 0x165f4, shift > 0 ? 0x16648 : 0x1664c);
        *cycles += cpu_native_block(p, 0x1664c, 0x166b4);
    }
    return true;
}

static bool normalize_vector(psx *p, u64 *cycles)
{
    return normalize_components(p, cycles, false);
}

static bool normalize_wide(psx *p, u64 *cycles)
{
    return normalize_components(p, cycles, true);
}

static bool blend_vectors(psx *p, u64 *cycles)
{
    if (!fits_before_event(p, 240)) return false;
    u32 *r = p->cpu.r, src = r[4], dst = r[5], base, delta[3];
    nr_geometry_data *d = &p->gte.data;
    int i, pass;
    if (!span(p, r[29], 20, 4)) return false;
    base = psx_ram_r32(p, r[29] + 16);
    if (!span(p, src, 6, 2) || !span(p, dst, 18, 2) || !span(p, base, 12, 4)) return false;
    for (i = 0; i < 3; ++i) {
        u32 offset = 2u * (u32)i;
        delta[i] = signed_half((u32)psx_ram_r16(p, src + offset) -
                               psx_ram_r16(p, dst + 12 + offset));
        d->mac[i + 1] = psx_ram_r32(p, base + 2 * offset);
        d->ir[i + 1] = delta[i];
    }
    d->ir[0] = signed_half(r[6] << 4);
    gte_scale_q12(&p->gte, true);
    r[2] = d->mac[3];
    d->ir[0] = signed_half(r[7]);
    for (pass = 0; pass < 2; ++pass) {
        u32 out = dst + (pass ? 4u : 12u);
        for (i = 0; i < 3; ++i)
            d->mac[i + 1] = signed_half(psx_ram_r16(p, out + 2u * (u32)i));
        gte_scale_q12(&p->gte, true);
        for (i = 0; i < 3; ++i)
            psx_ram_w16(p, out + 2u * (u32)i, (u16)d->mac[i + 1]);
    }
    *cycles = cpu_native_block(p, 0x3af54, 0x3b028) + 15 + load_time(r[29]) +
              3 * load_time(base) + 6 * load_time(dst) + 3 * load_time(src);
    return true;
}

/* Packed terrain vertices have two horizontal coordinates in units of four. */
static nr_point16 horizontal(u32 v)
{
    nr_point16 point = {(s16)((v >> 19) & 8188), (s16)((v >> 8) & 8188)};
    return point;
}

static s32 edge(psx_gte *g, nr_point16 a, nr_point16 b, nr_point16 q)
{
    g->data.ir[2] = (u32)(b.y - a.y);
    g->data.ir[3] = (u32)(b.x - a.x);
    g->control.rotation.packed[2] = (u32)(q.y - a.y);
    g->control.rotation.packed[4] = (u32)(q.x - a.x);
    gte_cross(g);
    return (s32)g->data.mac[1];
}

static bool terrain_face(psx *p, u64 *cycles)
{
    if (!fits_before_event(p, 360)) return false;
    u32 *r = p->cpu.r, ids = r[4], vertices = r[5], i;
    nr_point16 v[4], q;
    u8 index[4];
    if (!span(p, ids, 4, 2)) return false;
    if (r[6] >= 8192 || r[7] >= 8192) {
        u32 end = (s32)r[6] < 0 ? 0x64800 : (s32)r[7] < 0 ? 0x64808 :
                  r[6] >= 8192 ? 0x64810 : 0x6481c;
        *cycles = cpu_native_block(p, 0x647f4, end) + (u64)(end == 0x6481c ? 2 : 1) * load_time(ids);
        *cycles += cpu_native_block(p, 0x64990, 0x64998);
        r[2] = 0;
        return true;
    }
    q.x = (s16)r[6]; q.y = (s16)r[7];
    for (i = 0; i < 4; ++i) {
        index[i] = psx_ram_r8(p, ids + i);
        if (!span(p, vertices, 4u * (index[i] + 1u), 4)) return false;
        v[i] = horizontal(psx_ram_r32(p, vertices + 4u * index[i]));
    }
    r[2] = 0;
    *cycles = cpu_native_block(p, 0x647f4, 0x648b4) + 6 + 2 * load_time(ids) + 4 * load_time(vertices);
    if (edge(&p->gte, v[1], v[3], q) > 0) {
        *cycles += cpu_native_block(p, 0x648b4, 0x648bc);
        if (index[2] == index[3]) goto done;
        *cycles += cpu_native_block(p, 0x648bc, 0x648fc) + 6;
        if (edge(&p->gte, v[1], v[2], q) > 0) goto done;
        *cycles += cpu_native_block(p, 0x648fc, 0x64904);
        if (edge(&p->gte, v[2], v[3], q) <= 0) r[2] = 2;
    } else {
        *cycles += cpu_native_block(p, 0x64904, 0x64958) + 6;
        if (edge(&p->gte, v[0], v[1], q) > 0) goto done;
        *cycles += cpu_native_block(p, 0x64958, 0x6495c);
        if (edge(&p->gte, v[3], v[0], q) <= 0) r[2] = 1;
    }
    *cycles += cpu_native_block(p, 0x6495c, r[2] ? 0x64990 : 0x6498c) + 6;
done:
    *cycles += cpu_native_block(p, 0x64990, 0x64998);
    return true;
}

static void cross_inputs(psx_gte *g, s32 x, s32 y, s32 z, s32 u, s32 v, s32 w)
{
    g->control.rotation.packed[0] = (u32)x;
    g->control.rotation.packed[2] = (u32)y;
    g->control.rotation.packed[4] = signed_half((u32)z);
    g->data.ir[1] = signed_half((u32)u);
    g->data.ir[2] = signed_half((u32)v);
    g->data.ir[3] = signed_half((u32)w);
    gte_cross(g);
}

static bool terrain_height(psx *p, u64 *cycles)
{
    if (!fits_before_event(p, 340)) return false;
    u32 *r = p->cpu.r, output, height = (r[4] & 1023u) * 64;
    nr_point16 a = horizontal(r[4]), b = horizontal(r[5]), c = horizontal(r[6]);
    s32 bx = b.x - a.x, by = b.y - a.y, cx = c.x - a.x, cy = c.y - a.y;
    s32 bh = (s32)(r[5] & 1023u) * 4 - (s32)(height >> 4);
    s32 ch = (s32)(r[6] & 1023u) * 4 - (s32)(height >> 4);
    psx_gte *g = &p->gte;
    psx_gte saved = *g;
    s32 area;
    u64 division_ready = 0;
    if (!span(p, r[29], 24, 4)) return false;
    output = psx_ram_r32(p, r[29] + 20);
    if (output && !span(p, output, 12, 4)) return false;
    g->data.ir[2] = (u32)bx; g->data.ir[3] = (u32)by;
    g->control.rotation.packed[2] = (u32)cx;
    g->control.rotation.packed[4] = (u32)cy;
    gte_cross(g);
    area = (s32)g->data.mac[1];
    if (area) {
        s32 numerator;
        cross_inputs(g, bx, cx, (s32)(r[7] - (u32)a.x), by, cy,
                     (s32)(psx_ram_r32(p, r[29] + 16) - (u32)a.y));
        {
            s64 total = (s64)(s32)(g->data.mac[1] * (u32)bh) + (s32)(g->data.mac[2] * (u32)ch);
            /* The original signed addition traps on overflow. */
            if (total > INT32_MAX || total < INT32_MIN) {
                *g = saved;
                return false;
            }
            numerator = (s32)((u32)total << 4);
        }
        p->cpu.lo = (u32)((s64)numerator / area);
        p->cpu.hi = (u32)((s64)numerator % area);
        height += p->cpu.lo;
        *cycles = cpu_native_block(p, 0x64998, 0x64a5c) + 12 + 2 * load_time(r[29]);
        {
            u64 delay = cpu_native_block(p, 0x64a5c, 0x64a60);
            u32 cost = cpu_native_mult_cost(g->data.mac[1]);
            *cycles += delay > cost ? delay : cost;
            *cycles += cpu_native_block(p, 0x64a60, 0x64a6c);
            delay = cpu_native_block(p, 0x64a6c, 0x64a70);
            cost = cpu_native_mult_cost(g->data.mac[2]);
            *cycles += delay > cost ? delay : cost;
        }
        *cycles += cpu_native_block(p, 0x64a70, 0x64a7c);
        division_ready = *cycles + 36;
        p->cpu.muldiv_ready = p->cycles + division_ready;
    } else {
        *cycles = cpu_native_block(p, 0x64998, 0x64a1c) + 6 + load_time(r[29]);
    }
    if (output) {
        cross_inputs(g, cx, cy, ch, bx, by, bh);
        psx_ram_w32(p, output, g->data.mac[1]);
        psx_ram_w32(p, output + 4, (u32)area);
        psx_ram_w32(p, output + 8, g->data.mac[2]);
    }
    *cycles += cpu_native_block(p, 0x64a7c, output ? 0x64ab4 : 0x64a84) + (output ? 6 : 0);
    *cycles += cpu_native_block(p, 0x64ab4, area ? 0x64ac0 : 0x64abc);
    if (*cycles < division_ready) *cycles = division_ready;
    *cycles += cpu_native_block(p, area ? 0x64ac0 : 0x64ac4, 0x64acc);
    r[2] = height;
    return true;
}

static bool project_batch(psx *p, u64 *cycles)
{
    if (!fits_before_event(p, 220 + 140ull * p->cpu.r[7])) return false;
    u32 *r = p->cpu.r, src = r[4], dst = r[5], clip = r[6], sp = r[29];
    u32 count = (s32)r[7] > 0 ? r[7] : 0, i, combined = 0;
    psx_gte *g = &p->gte;
    u32 width = 2u * p->scratch[4], height = 2u * p->scratch[5];
    if (count > 65535 || !span(p, sp - 12, 12, 4) ||
        !span(p, src, 8 * count + 8, 4) ||
        (count && (!span(p, dst, 8 * count, 4) || !span(p, clip, count, 1)))) return false;
    /* These stack writes are observable in RAM after return. */
    for (i = 0; i < 3; ++i) psx_ram_w32(p, sp - 12 + 4 * i, r[16 + i]);
    *cycles = cpu_native_block(p, 0x688c8, 0x68910) + 2 + 2 * load_time(src);
    for (i = 0; i < count; ++i) {
        u32 flags, shift = 0, xy, code, j;
        g->data.vertex[0].xy = psx_ram_r32(p, src + 8 * i);
        g->data.vertex[0].z = signed_half(psx_ram_r32(p, src + 8 * i + 4));
        gte_project_vertex(g);
        flags = gte_read_ctrl(g, 31);
        *cycles += cpu_native_block(p, 0x68910, 0x68950) + 15 + 2 * load_time(src);
        if (flags & (1u << 17)) {
            u32 saved[3];
            *cycles += cpu_native_block(p, 0x68950, 0x68964);
            if ((s32)g->data.mac[3] < 32) {
                *cycles += cpu_native_block(p, 0x689c0, 0x689d0);
                psx_ram_w8(p, clip + i, 1);
                continue;
            }
            /* Retry in camera space at 32 times the scale. */
            shift = 5;
            for (j = 0; j < 3; ++j) {
                saved[j] = g->control.translation[j];
                g->control.translation[j] = g->data.mac[j + 1] << shift;
            }
            g->data.vertex[0].xy = g->data.vertex[0].z = 0;
            gte_project_vertex(g);
            flags = gte_read_ctrl(g, 31);
            for (j = 0; j < 3; ++j) g->control.translation[j] = saved[j];
            *cycles += cpu_native_block(p, 0x68964, 0x689a8) + 15;
        }
        *cycles += cpu_native_block(p, 0x689a8, 0x689c4);
        combined |= flags;
        code = 1;
        if (!(flags & 0x01c66000u)) {
            *cycles += cpu_native_block(p, 0x689d0, 0x68a00);
            xy = g->data.screen[2];
            psx_ram_w32(p, dst + 8 * i, xy);
            psx_ram_w32(p, dst + 8 * i + 4, g->data.depth[3] >> shift);
            code = ((xy & 65535u) < width ? 64u : 0u) | ((xy >> 16) < height ? 128u : 0u);
        } else *cycles += cpu_native_block(p, 0x689c4, 0x689d0);
        psx_ram_w8(p, clip + i, (u8)code);
    }
    *cycles += cpu_native_block(p, 0x68910, 0x68918);
    *cycles += cpu_native_block(p, 0x68a00, 0x68a18) + 3 * load_time(sp);
    r[2] = combined;
    return true;
}

static bool load_lighting(psx *p, u64 *cycles)
{
    u32 src = p->cpu.r[4], i;
    nr_geometry_control *c = &p->gte.control;
    if (!fits_before_event(p, 160) || !span(p, src, 48, 4)) return false;
    p->gte.data.color = psx_ram_r32(p, src + 44);
    for (i = 0; i < 3; ++i)
        c->ambient[i] = signed_half(psx_ram_r16(p, src + 38 + i * 2));
    for (i = 0; i < 5; ++i) {
        c->light.packed[i] = psx_ram_r32(p, src + 4 * i);
        c->color.packed[i] = psx_ram_r32(p, src + 20 + 4 * i);
    }
    c->light.packed[4] = signed_half(c->light.packed[4]);
    c->color.packed[4] = signed_half(c->color.packed[4]);
    *cycles = cpu_native_block(p, 0x16260, 0x162d4) + 14 * load_time(src);
    return true;
}

/* Build the two perpendicular axes around the supplied middle axis.
 * The second product uses the saturated intermediate of the first. */
static bool rebuild_basis(psx *p, u64 *cycles)
{
    u32 axis = p->cpu.r[4], src = p->cpu.r[5], dst = p->cpu.r[6], i, pass;
    if (!fits_before_event(p, 270) || !span(p, axis, 6, 2) ||
        !span(p, src, 36, 4) || !span(p, dst, 36, 4)) return false;
    for (i = 0; i < 3; ++i)
        p->gte.control.rotation.packed[2 * i] = signed_half(psx_ram_r16(p, axis + 2 * i));
    for (pass = 0; pass < 2; ++pass) {
        u32 offset = pass ? 0 : 24;
        for (i = 0; i < 3; ++i)
            p->gte.data.ir[1 + i] = signed_half(psx_ram_r32(p, src + offset + 4 * i) >> 4);
        gte_cross_q12(&p->gte);
        gte_cross_q12(&p->gte);
        for (i = 0; i < 3; ++i)
            psx_ram_w32(p, dst + offset + 4 * i, (0u - p->gte.data.mac[i + 1]) << 4);
    }
    for (i = 0; i < 3; ++i)
        psx_ram_w32(p, dst + 12 + 4 * i, p->gte.control.rotation.packed[2 * i] << 4);
    *cycles = cpu_native_block(p, 0x14c9c, 0x14d90) + 24 + 3 * load_time(axis) + 6 * load_time(src);
    return true;
}

/* Project one terrain sector. The detailed path stores camera-relative
 * coordinates and a depth band in addition to the usual screen outcode. */
static s32 scaled_pair(u32 value, u8 a, u8 b)
{
    return (s32)((value << (a & 31)) + (value << (b & 31)));
}

static u32 sector_detail(psx *p, u32 dst, u32 xy, u32 z, u64 *cost, bool in_place)
{
    psx_gte *g = &p->gte;
    /* The in-place loop shares all clip and band decisions. Its matching
     * timing ranges start 0xe44 bytes earlier, except for the retry. */
    u32 offset = in_place ? 0xe44u : 0;
    u32 depth = g->data.depth[3], code = 0, flags;
    s32 x = scaled_pair(g->data.ir[1], p->scratch[0], p->scratch[1]);
    s32 y = scaled_pair(g->data.ir[2], p->scratch[2], p->scratch[3]);
    s32 extent = (s32)depth * 8;
    s32 band = scaled_pair(depth, p->scratch[8], p->scratch[9]) >> 5;
    if (!in_place) {
        psx_ram_w32(p, dst, xy);
        psx_ram_w16(p, dst + 4, (u16)z);
    }
    if (g->control.flags & (1u << 17)) {
        g->data.vertex[0].xy = (xy << 4) & 0xfff0fff0u;
        g->data.vertex[0].z = signed_half(z << 4);
        gte_project_vertex(g);
        *cost += cpu_native_block(p, in_place ? 0x6274c : 0x6358c, 0x635ac - offset) + 15;
    }
    psx_ram_w16(p, dst + 12, (u16)depth);
    if (x > extent) code |= 0x200;
    if (x < -extent) code |= 0x100;
    if (y < -extent) code |= 0x800;
    if (y > extent) code |= 0x400;
    *cost += cpu_native_block(p, 0x635ac - offset, x > extent ? 0x635ec - offset : 0x635e8 - offset);
    *cost += cpu_native_block(p, 0x635ec - offset, x < -extent ? 0x635fc - offset : 0x635f8 - offset);
    *cost += cpu_native_block(p, 0x635fc - offset, y < -extent ? 0x63608 - offset : 0x63604 - offset);
    *cost += cpu_native_block(p, 0x63608 - offset, y > extent ? 0x63614 - offset : 0x63610 - offset);
    flags = gte_read_ctrl(g, 31) & 0xffffe000u;
    *cost += cpu_native_block(p, 0x63614 - offset, (flags ? (in_place ? 0x63638 : 0x63628) : 0x63640) - offset);
    if (flags || band < 4) {
        code |= 0x20;
        *cost += cpu_native_block(p, 0x6369c - offset, 0x636a0 - offset);
    } else {
        if (band < 256) {
            *cost += cpu_native_block(p, 0x63640 - offset, 0x63648 - offset);
            *cost += cpu_native_block(p, 0x63658 - offset, band >= 128 ? 0x63664 - offset : band >= 64 ? 0x63670 - offset : 0x63674 - offset);
            code |= band >= 128 ? 24u : band >= 64 ? 28u : 30u;
        } else {
            *cost += cpu_native_block(p, 0x63640 - offset, band >= 512 ? 0x63650 - offset : 0x63658 - offset);
            code |= band >= 512 ? 1u : 16u;
        }
        psx_ram_w32(p, dst + 8, g->data.screen[2]);
        flags = code & 0xc00;
        if (!(code & 0x300)) code |= 0x40;
        if (!flags) code |= 0x80;
        *cost += cpu_native_block(p, 0x63674 - offset, code & 0x40 ? 0x6368c - offset : 0x63688 - offset);
        *cost += cpu_native_block(p, 0x6368c - offset, flags ? 0x63694 - offset : 0x6369c - offset);
    }
    psx_ram_w16(p, dst + 14, (u16)code);
    *cost += cpu_native_block(p, 0x636a0 - offset, 0x636a8 - offset);
    return flags;
}

/* A loop touches at most one copy of each cache line. Count every
 * potentially missing line, including partially filled first lines. */
static u32 projection_bound(const psx *p, bool detail, bool in_place, bool last)
{
    u32 first = in_place ? 0x62708 : detail ? 0x63514 : 0x636d4;
    u32 end = in_place ? 0x62864 : detail ? 0x636a8 : 0x63788;
    u32 cost = (end - first) / 4 + (detail ? 40 : 20), pc;
    if (last) cost += in_place ? 68 : 112;
    for (pc = first; pc < end; pc = (pc & ~15u) + 16) {
        u32 line = (pc >> 4) & 255;
        if (p->cpu.ic_tag[line] != ((pc & ~4095u) | 1u) ||
            !(p->cpu.ic_valid[line] & (1u << ((pc >> 2) & 3)))) cost += 7;
    }
    return cost;
}

static bool project_in_place(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, addr = r[4], count = r[5], i;
    bool resume = p->cpu.pc == 0x80062708u;
    u32 sp = resume ? r[29] : r[29] - 24;
    if (!fits_before_event(p, resume ? projection_bound(p, true, true, count == 1) : 600) || !count || count > 65535 ||
        !span(p, addr, 20 * count + 8, 4) || !span(p, sp, 24, 4)) return false;
    *cycles = 0;
    if (!resume) {
        for (i = 0; i < 6; ++i) psx_ram_w32(p, sp + 4 * i, r[i + 16]);
        r[16] = p->scratch[0]; r[17] = p->scratch[1];
        r[18] = p->scratch[2]; r[19] = p->scratch[3];
        r[20] = p->scratch[8]; r[21] = p->scratch[9];
        r[6] = 0xffffe000u; r[3] = 1u << 17; r[7] = 0xfff0fff0u;
        r[8] = psx_ram_r32(p, addr);
        r[9] = psx_ram_r32(p, addr + 4);
        *cycles = cpu_native_block(p, 0x626b8, 0x62708) + 6 + 2 * load_time(addr);
    }
    do {
        u32 xy = r[8], z = r[9];
        p->gte.data.vertex[0].xy = xy;
        p->gte.data.vertex[0].z = signed_half(z);
        gte_project_vertex(&p->gte);
        r[8] = psx_ram_r32(p, addr + 20);
        r[9] = psx_ram_r32(p, addr + 24);
        *cycles += cpu_native_block(p, 0x62708, 0x6274c) + 15 + 2 * load_time(addr);
        r[2] = sector_detail(p, addr, xy, z, cycles, true);
        addr += 20;
        --count;
    } while (count && fits_before_event(p, *cycles + projection_bound(p, true, true, count == 1)));
    r[4] = addr;
    r[5] = count;
    if (count) {
        r[29] = sp;
        p->ovr_resume = 0x80062708u;
    } else {
        for (i = 0; i < 6; ++i) r[16 + i] = psx_ram_r32(p, sp + 4 * i);
        r[29] = sp + 24;
        *cycles += cpu_native_block(p, 0x62864, 0x62888) + 6 * load_time(sp);
    }
    return true;
}

static u32 sector_simple(psx *p, u32 dst, u64 *cost)
{
    u32 flags = gte_read_ctrl(&p->gte, 31) & 0xffffe000u;
    u32 xy = p->gte.data.screen[2], depth = p->gte.data.depth[3], code = 32;
    psx_ram_w16(p, dst + 12, (u16)depth);
    if (!flags) {
        *cost += cpu_native_block(p, 0x63744, 0x63750);
        if (depth >= 4) {
            code = 1;
            psx_ram_w32(p, dst + 8, xy);
            if ((xy & 65535) < 2u * p->scratch[4]) code |= 64;
            if ((xy >> 16) < 2u * p->scratch[5]) code |= 128;
            *cost += cpu_native_block(p, 0x63750, code & 64 ? 0x63770 : 0x6376c);
            *cost += cpu_native_block(p, 0x63770, code & 128 ? 0x63780 : 0x6377c);
        }
    }
    psx_ram_w16(p, dst + 14, (u16)code);
    *cost += cpu_native_block(p, 0x63780, 0x63788);
    return flags;
}

static bool project_sector(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, sector = r[4], sp = r[29] - 40, camera, src, dst, count, i;
    bool resume = p->cpu.pc == 0x80063514u || p->cpu.pc == 0x800636d4u;
    bool detail = resume ? p->cpu.pc == 0x80063514u : r[5] != 0;
    u32 origin[3], packed;
    if (resume) {
        /* Re-enter after an event, or after the CPU ran a short iteration.
         * Keep the live vertex, including the prefetched height component. */
        count = r[7];
        src = r[8];
        dst = r[3];
        sp = r[29];
        if (!fits_before_event(p, projection_bound(p, detail, false, count == 1)) || !count || count > 255 ||
            !span(p, sp, 40, 4) || !span(p, src, 4 * (count + 1), 4) ||
            !span(p, dst, 20 * count, 4)) return false;
        for (i = 0; i < 3; ++i) origin[i] = r[9 + i];
        packed = detail ? r[16] : ((r[5] << 8) & ~1023u) | (((r[16] - origin[1]) >> 2) & 1023u);
        *cycles = 0;
    } else {
        if (!fits_before_event(p, 720) || !span(p, sector, 34, 4) ||
            !span(p, sp, 40, 4) || !span(p, r[28] + 0x824, 4, 4)) return false;
        camera = psx_ram_r32(p, 0x800af6d4);
        count = psx_ram_r8(p, sector + 33);
        src = psx_ram_r32(p, sector);
        dst = psx_ram_r32(p, r[28] + 0x824);
        if (!count || !span(p, camera, 108, 4) || !span(p, src, 4 * (count + 1), 4) ||
            !span(p, dst, 20 * count, 4)) return false;
        for (i = 0; i < 3; ++i)
            origin[i] = psx_ram_r32(p, sector + 8 + i * 4) -
                        (u32)((s32)psx_ram_r32(p, camera + 96 + i * 4) >> 4);
        for (i = 0; i < 10; ++i) psx_ram_w32(p, sp + 4 * i, r[16 + i]);
        *cycles = cpu_native_block(p, 0x63470, 0x634f0) + 5 + 5 * load_time(sector) +
                  3 * load_time(camera) + load_time(r[28] + 0x824) + load_time(src);
        if (detail) *cycles += cpu_native_block(p, 0x634f0, 0x63514) + 6;
        else *cycles += cpu_native_block(p, 0x636b0, 0x636d4) + 2;
        packed = psx_ram_r32(p, src);
    }
    while (count) {
        u32 y = origin[1] + ((packed & 1023u) << 2);
        u32 xy = ((origin[0] + ((packed >> 19) & 8188u)) & 65535u) | (y << 16);
        u32 z = origin[2] + ((packed >> 8) & 8188u);
        /* Resume at a loop boundary before an interrupt can see future data. */
        if (!fits_before_event(p, *cycles + projection_bound(p, detail, false, count == 1))) {
            r[3] = dst; r[6] = 0xffffe000u; r[7] = count; r[8] = src;
            for (i = 0; i < 3; ++i) r[9 + i] = origin[i];
            r[20] = 1u << 17; r[29] = sp;
            if (detail) {
                r[5] = 0xfff0fff0u; r[16] = packed;
                r[12] = p->scratch[0]; r[21] = p->scratch[1]; r[22] = p->scratch[2];
                r[23] = p->scratch[3]; r[24] = p->scratch[8]; r[25] = p->scratch[9];
                p->ovr_resume = 0x80063514u;
            } else {
                r[5] = packed >> 8; r[16] = y;
                r[12] = 2u * p->scratch[4]; r[23] = 2u * p->scratch[5];
                p->ovr_resume = 0x800636d4u;
            }
            return true;
        }
        p->gte.data.vertex[0].xy = xy;
        p->gte.data.vertex[0].z = signed_half(z);
        gte_project_vertex(&p->gte);
        src += 4;
        packed = psx_ram_r32(p, src);
        *cycles += 15 + load_time(src);
        if (detail) {
            *cycles += cpu_native_block(p, 0x63514, 0x6358c);
            r[2] = sector_detail(p, dst, xy, z, cycles, false);
        } else {
            *cycles += cpu_native_block(p, 0x636d4, 0x63744);
            r[2] = sector_simple(p, dst, cycles);
        }
        dst += 20;
        --count;
    }
    if (resume) {
        for (i = 0; i < 10; ++i) r[16 + i] = psx_ram_r32(p, sp + 4 * i);
        r[29] = sp + 40;
    }
    r[3] = dst;
    r[7] = 0;
    r[8] = src;
    if (detail) *cycles += cpu_native_block(p, 0x636a8, 0x636b0);
    *cycles += cpu_native_block(p, 0x63788, 0x637bc) + 10 * load_time(sp);
    return true;
}

/* Segment against terrain edges. The packed grid has 4 x 4 subcells per
 * tile. Stage the stack image until the traversal fits before the next event. */
typedef struct {
    psx *p;
    u64 cost;
    u32 frame[34];
    u32 world, grid, sector, result;
    u32 x[2], z[2], y[2];
    u32 normal[3], endpoints[6];
    bool valid;
} edge_query;

static u32 grid_read(edge_query *q, u32 a, unsigned bytes)
{
    /* Grid and sector tables must be in main RAM, not I/O. */
    if (load_time(a) != 5 || !span(q->p, a, bytes, bytes)) {
        q->valid = false;
        return 0;
    }
    if (bytes == 1) return psx_ram_r8(q->p, a);
    if (bytes == 2) return psx_ram_r16(q->p, a);
    return psx_ram_r32(q->p, a);
}

/* Offsets identify straight-line timing ranges in the reference routine. */
static void edge_time(edge_query *q, u32 begin, u32 end, unsigned loads, unsigned stack)
{
    q->cost += cpu_native_block(q->p, 0x60000 + begin, 0x60000 + end) +
               (u64)5 * loads + (u64)load_time(q->p->cpu.r[29] - 128) * stack;
}

static bool straddles(edge_query *q, bool second)
{
    u32 a = q->p->gte.data.mac[1], b = q->p->gte.data.mac[2];
    bool opposite = ((a ^ b) >> 31) != 0;
    if (second)
        edge_time(q, 0x5be4, !a ? 0x5c34 : !b ? 0x5c3c : opposite ? 0x5c48 : 0x5c44, 0, 0);
    else
        edge_time(q, 0x5b18, !a ? 0x5bd4 : !b ? 0x5bdc : 0x5be4, 5, 4);
    q->cost += 6;
    return !a || !b || opposite;
}

static bool query_edge(edge_query *q, u32 face, u32 prev, u32 next, u32 kind, u32 attr)
{
    psx *p = q->p;
    u32 sector = q->sector;
    u32 vertices = grid_read(q, sector, 4);
    u32 first = grid_read(q, vertices + 4 * grid_read(q, face + prev, 1), 4);
    u32 last = grid_read(q, vertices + 4 * grid_read(q, face + next, 1), 4);
    nr_point16 a = horizontal(first), b = horizontal(last);
    u32 ah = (first & 1023) * 4, bh = (last & 1023) * 4;
    s32 x = (s32)q->frame[7], z = (s32)q->frame[8];
    s32 ex = (s32)q->frame[9], ez = (s32)q->frame[10];
    bool crosses;
    if (!q->valid) return false;
    q->frame[21] = bh;
    cross_inputs(&p->gte, a.y - ez, z - a.y, b.y - a.y, a.x - ex, x - a.x, b.x - a.x);
    crosses = straddles(q, false);
    if (crosses) {
        cross_inputs(&p->gte, z - b.y, a.y - z, ez - z, x - b.x, a.x - x, ex - x);
        crosses = straddles(q, true);
    }
    edge_time(q, 0x5c48, crosses ? 0x5c5c : 0x5c50, 0, 0);
    if (!crosses) return false;
    if (kind != 3) {
        s32 mid = (s32)(q->y[0] + q->y[1]) >> 5;
        s32 diff = (s32)((ah + bh) / 2 - ((u32)mid - grid_read(q, sector + 12, 4)));
        s32 tolerance = 512 >> kind;
        edge_time(q, 0x5c5c, 0x5cb0, 3, 3);
        if (diff < -tolerance || diff > tolerance) return false;
    }
    edge_time(q, 0x5cb0, p->cpu.r[6] ? 0x5cd0 : 0x5cb8, 0, 0);
    q->normal[0] = (u32)(b.y - a.y);
    q->normal[2] = (u32)(a.x - b.x);
    if (p->cpu.r[7]) {
        u32 ox = grid_read(q, sector + 8, 4), oy = grid_read(q, sector + 12, 4);
        u32 oz = grid_read(q, sector + 16, 4);
        q->endpoints[0] = (ox + (u32)a.x) << 4;
        q->endpoints[1] = (oy + ah) << 4;
        q->endpoints[2] = (oz + (u32)a.y) << 4;
        q->endpoints[3] = (ox + (u32)b.x) << 4;
        q->endpoints[4] = (oy + bh) << 4;
        q->endpoints[5] = (oz + (u32)b.y) << 4;
    }
    q->result = 256 | grid_read(q, sector + 72 + ((grid_read(q, attr + 1, 1) >> 4) & 3), 1);
    return true;
}

static void query_faces(edge_query *q, u32 base, u32 cursor)
{
    bool more = true;
    q->frame[16] = base;
    q->frame[12] = UINT32_MAX;
    q->frame[11] = 1;
    edge_time(q, 0x59ec, 0x5a08, 0, 0);
    while (more && q->valid && q->cost < 4096) {
        u32 header = grid_read(q, cursor++, 1);
        u32 id = grid_read(q, base + ((header >> 4) & 7), 1);
        int remaining = (int)(header & 15);
        more = !(header & 128);
        if (!more) q->frame[11] = 0;
        edge_time(q, 0x5a08, more ? 0x5a20 : 0x5a24, 1, 0);
        edge_time(q, 0x5a24, 0x5a44, 1, 2);
        if (id != q->frame[12]) {
            u32 i, ox, oz;
            q->sector = grid_read(q, q->world + 60 + 4 * id, 4);
            q->frame[12] = id;
            ox = grid_read(q, q->sector + 8, 4);
            oz = grid_read(q, q->sector + 16, 4);
            for (i = 0; i < 2; ++i) {
                q->frame[7 + 2 * i] = (q->x[i] >> 4) - ox;
                q->frame[8 + 2 * i] = (q->z[i] >> 4) - oz;
                if ((s32)q->frame[7 + 2 * i] < -65536 || (s32)q->frame[7 + 2 * i] > 65536 ||
                    (s32)q->frame[8 + 2 * i] < -65536 || (s32)q->frame[8 + 2 * i] > 65536)
                    q->valid = false;
            }
            edge_time(q, 0x5a44, 0x5a9c, 4, 4);
        }
        edge_time(q, 0x5a9c, 0x5aa8, 1, 0);
        for (; remaining >= 0 && q->valid; --remaining) {
            u32 tag = grid_read(q, cursor++, 1);
            if (remaining != (int)(header & 15)) edge_time(q, 0x5a08, 0x5a14, 1, 0);
            edge_time(q, 0x5aa8, 0x5ab4, 0, 0);
            if (tag & 128) {
                u32 face = grid_read(q, q->sector + 4, 4) + 10 * (tag & 127);
                u32 attr = grid_read(q, q->sector + 64, 4) + 2 * (tag & 127);
                u32 mask = grid_read(q, attr, 1);
                u32 n = grid_read(q, face + 2, 1) == grid_read(q, face + 3, 1) ? 3 : 4;
                u32 i;
                q->frame[18] = mask;
                edge_time(q, 0x5ab4, n == 3 ? 0x5af4 : 0x5af0, 5, 0);
                edge_time(q, 0x5af4, 0x5b00, 0, 0);
                for (i = 0; i < n; ++i) {
                    u32 prev = i ? i - 1 : n - 1;
                    u32 kind = (mask >> (2 * prev)) & 3;
                    edge_time(q, 0x5b00, 0x5b18, 0, 1);
                    if (kind && query_edge(q, face, prev, i, kind, attr)) return;
                    edge_time(q, kind ? 0x5d84 : 0x5d80, 0x5d94, 0, 0);
                }
            }
            edge_time(q, 0x5d94, 0x5da0, 0, 0);
        }
        edge_time(q, 0x5da0, 0x5db0, 0, 1);
    }
    if (more) q->valid = false;
}
static void query_cell(edge_query *q, u32 x, u32 z)
{
    u32 row = (x >> 15) * grid_read(q, q->grid + 8, 1);
    u32 cell = row + (z >> 15);
    u32 tile = grid_read(q, grid_read(q, q->grid, 4) + cell, 1);
    u32 base, index, offset;
    q->p->cpu.lo = row;
    q->p->cpu.hi = 0;
    edge_time(q, 0x5958, 0x596c, 1, 1);
    {
        u64 delay = cpu_native_block(q->p, 0x6596c, 0x65978) + 5;
        /* The bounded row index always takes the short multiply path. */
        q->cost += delay < 6 ? 6 : delay;
    }
    edge_time(q, 0x5978, 0x5990, 1, 0);
    if (tile == 255) return;
    if (cell >= grid_read(q, q->grid + 12, 2)) {
        tile += 255;
        edge_time(q, 0x5990, 0x59a8, 1, 0);
    } else edge_time(q, 0x5990, 0x59a4, 1, 0);
    base = grid_read(q, q->grid + 4, 4) + grid_read(q, q->grid + 16 + 2 * tile, 2);
    index = ((x >> 11) & 12) + ((z >> 13) & 3);
    offset = grid_read(q, base + index, 1);
    edge_time(q, 0x59a8, 0x59ec, 3, 1);
    if (offset != 255) query_faces(q, base + 16, base + 16 + offset);
}

static void trace_grid(edge_query *q)
{
    u32 x = q->x[0], z = q->z[0];
    u32 dx = (q->x[1] >> 13) - (x >> 13);
    u32 dz = (q->z[1] >> 13) - (z >> 13);
    q->frame[15] = dx;
    q->frame[14] = dz;
    edge_time(q, 0x5844, 0x5958, 8, 7);
    for (;;) {
        query_cell(q, x, z);
        if (!q->valid || q->result) break;
        edge_time(q, 0x5db0, 0x5dc0, 0, 1);
        if (q->frame[13] == 0) {
            edge_time(q, 0x5eb0, 0x5eb4, 0, 0);
            break;
        }
        edge_time(q, 0x5dc0, 0x5dc8, 0, 0);
        if (q->frame[13] == 2) {
            edge_time(q, 0x5dc8, 0x5dd8, 0, 1);
            if (dx) edge_time(q, 0x5dd8, 0x5de8, 0, 1);
            if (dx && dz) {
                u32 ax = ((q->x[1] >> 13) << 13) - x;
                u32 az = ((q->z[1] >> 13) << 13) - z;
                u32 side = (q->x[1] - x) * az - (q->z[1] - z) * ax;
                u64 delay;
                u32 latency;
                edge_time(q, 0x5de8, 0x5e10, 0, 3);
                delay = cpu_native_block(q->p, 0x65e10, 0x65e30) + 4 * load_time(q->p->cpu.r[29] - 128);
                latency = cpu_native_mult_cost(q->x[1] - x);
                q->cost += delay > latency ? delay : latency;
                edge_time(q, 0x5e30, 0x5e3c, 0, 0);
                delay = cpu_native_block(q->p, 0x65e3c, 0x65e50) + 2 * load_time(q->p->cpu.r[29] - 128);
                latency = cpu_native_mult_cost(q->z[1] - z);
                q->cost += delay > latency ? delay : latency;
                edge_time(q, 0x5e50, 0x5e60, 0, 0);
                q->frame[13] = 1;
                if ((s32)(dx ^ dz ^ side) > 0) {
                    x += dx;
                    edge_time(q, 0x5e60, 0x5e6c, 0, 1);
                } else {
                    z += dz;
                    edge_time(q, 0x5e6c, 0x5e80, 0, 3);
                }
                continue;
            }
        }
        if (dx) edge_time(q, 0x5e80, 0x5e90, 0, 1);
        else {
            edge_time(q, 0x5e90, 0x5ea0, 0, 1);
            if (!dz) break;
        }
        edge_time(q, 0x5ea0, 0x5eb0, 0, 2);
        q->frame[13] = 0;
        x = q->x[1];
        z = q->z[1];
    }
}

/* A rejected query must leave the original stack, cache and geometry intact. */
static bool terrain_segment(psx *p, u64 *cycles)
{
    edge_query q = {0};
    u32 *r = p->cpu.r, sp = r[29] - 128, i, normal = r[6], endpoints = r[7];
    psx_cpu before;
    psx_gte geometry;
    u32 phase;
    if (!fits_before_event(p, 420) || !span(p, sp, 136, 4) ||
        (normal && !span(p, normal, 12, 4)) || (endpoints && !span(p, endpoints, 24, 4)))
        return false;
    q.p = p;
    q.valid = true;
    q.world = grid_read(&q, r[28] + 0x7f4, 4);
    q.grid = grid_read(&q, q.world + 28, 4);
    for (i = 0; i < 2; ++i) {
        u32 point = r[4 + i];
        q.x[i] = grid_read(&q, point, 4);
        q.y[i] = grid_read(&q, point + 4, 4);
        q.z[i] = grid_read(&q, point + 8, 4);
        if ((q.x[i] >> 15) >= grid_read(&q, q.grid + 9, 1) ||
            (q.z[i] >> 15) >= grid_read(&q, q.grid + 8, 1)) return false;
    }
    if (!q.valid) return false;
    for (i = 0; i < 34; ++i) q.frame[i] = psx_ram_r32(p, sp + 4 * i);
    q.frame[4] = q.x[0]; q.frame[5] = q.z[0];
    q.frame[6] = q.x[1]; q.frame[20] = q.z[1];
    q.frame[13] = 2; q.frame[19] = q.grid;
    for (i = 0; i < 8; ++i) q.frame[22 + i] = r[16 + i];
    q.frame[30] = r[30]; q.frame[31] = r[31];
    q.frame[32] = r[4]; q.frame[33] = r[5];
    before = p->cpu;
    geometry = p->gte;
    phase = p->oc_count;
    trace_grid(&q);
    /* Reserve the epilogue plus a possible nested normal calculation. */
    if (!q.valid || !fits_before_event(p, q.cost + (q.result ? (normal ? 560 : 260) : 120))) goto fallback;
    if (q.result && normal) {
        u32 saved[3];
        u64 cost = 0;
        bool ok;
        for (i = 0; i < 3; ++i) {
            saved[i] = psx_ram_r32(p, normal + 4 * i);
            psx_ram_w32(p, normal + 4 * i, q.normal[i]);
        }
        r[4] = normal;
        ok = normalize_wide(p, &cost);
        r[4] = before.r[4];
        if (!ok) {
            for (i = 0; i < 3; ++i) psx_ram_w32(p, normal + 4 * i, saved[i]);
            goto fallback;
        }
        q.cost += cost;
    }
    if (q.result) {
        edge_time(&q, 0x5cd0, endpoints ? 0x5d54 : 0x5cd8, endpoints ? 6 : 0, endpoints ? 1 : 0);
        edge_time(&q, 0x5d54, 0x5d80, 3, 0);
        if (endpoints)
            for (i = 0; i < 6; ++i) psx_ram_w32(p, endpoints + i * 4, q.endpoints[i]);
    }
    edge_time(&q, 0x5eb4, 0x5ee8, 0, 10);
    for (i = 0; i < 34; ++i) psx_ram_w32(p, sp + 4 * i, q.frame[i]);
    r[2] = q.result;
    *cycles = q.cost;
    return true;
fallback:
    p->cpu = before;
    p->gte = geometry;
    p->oc_count = phase;
    return false;
}

/* Convert column-major axes to the game camera's Y convention. */
static bool camera_matrix(psx *p, u64 *cycles, u32 pc, unsigned shift, bool translate)
{
    u32 a = p->cpu.r[4], v[12] = {0}, count = translate ? 12 : 9, i;
    if (!fits_before_event(p, 200) || !span(p, a, count * 4, 4)) return false;
    for (i = 0; i < count; ++i) {
        u32 value = psx_ram_r32(p, a + i * 4);
        if (i % 3 == 1) {
            if (value == 0x80000000u) return false; /* trapping negation */
            value = 0u - value;
        }
        v[i] = i >= 9 && shift == 2 ? value << 2 : (u32)((s32)value >> shift);
    }
    for (i = 0; i < 4; ++i) {
        unsigned j = i * 2;
        p->gte.control.rotation.packed[i] = (v[j / 3 + j % 3 * 3] & 0xffffu) |
            (v[(j + 1) / 3 + (j + 1) % 3 * 3] << 16);
    }
    p->gte.control.rotation.packed[4] = signed_half(v[8]);
    for (i = 0; i < 3; ++i) p->gte.control.translation[i] = v[9 + i];
    /* Preserve the temporary registers at the native return boundary.
     * The Q14 variant keeps its packing mask in t7 instead of at. */
    p->cpu.r[shift == 2 ? 15 : 1] = 0xffff0000u;
    if (translate) {
        p->cpu.r[8] = v[9];
        p->cpu.r[9] = psx_ram_r32(p, a + 40);
        p->cpu.r[10] = 0u - p->cpu.r[9];
        p->cpu.r[11] = v[10];
        p->cpu.r[12] = psx_ram_r32(p, a + 44);
        p->cpu.r[13] = v[11];
        p->cpu.r[14] = psx_ram_r32(p, a + 36);
    } else {
        p->cpu.r[8] = v[2];
        p->cpu.r[9] = v[2] & 0xffffu;
        p->cpu.r[10] = p->gte.control.rotation.packed[3];
        p->cpu.r[11] = psx_ram_r32(p, a + 32);
        p->cpu.r[12] = v[8];
        p->cpu.r[13] = v[8] & 0xffffu;
        p->cpu.r[14] = 0;
    }
    *cycles = cpu_native_block(p, pc, pc + (translate ? 208 : 184)) + (u64)count * load_time(a);
    return true;
}

/* The kernel setup and coprocessor enable precede this projection setup. */
static void projection_defaults(psx *p)
{
    nr_geometry_control *c = &p->gte.control;
    c->depth_scale3 = 341;
    c->depth_scale4 = 256;
    c->focal = 1000;
    c->cue_scale = (u32)-4194;
    c->cue_offset = 320u << 16;
    c->center_x = c->center_y = 0;
    p->cpu.r[8] = c->cue_offset;
}

/* The platform setup call is a separate routine. Return to the native
 * continuation after it finishes, including when COP2 starts disabled. */
static bool init_window(const psx *p, u32 bound)
{
    return !p->cpu.pend_reg && !(p->cpu.cop0[C0_SR] & 0x10000u) &&
           p->cycles_per_instr == 1 && p->next_event > p->cycles &&
           p->next_event - p->cycles > bound;
}

static bool begin_geometry(psx *p, u64 *cycles)
{
    if (!init_window(p, 24)) return false;
    p->cpu.r[1] = 0x800b0000u;
    psx_ram_w32(p, 0x800adce0u, p->cpu.r[31]);
    p->cpu.r[31] = 0x800a4958u;
    p->ovr_resume = 0x800a4ca0u;
    *cycles = cpu_native_block(p, 0xa4948, 0xa4958);
    return true;
}

static bool finish_geometry(psx *p, u64 *cycles)
{
    if (!init_window(p, 112)) return false;
    p->cpu.r[31] = psx_ram_r32(p, 0x800adce0u);
    p->cpu.r[3] = 1u << 30;
    p->cpu.r[2] = p->cpu.cop0[C0_SR] | p->cpu.r[3];
    p->cpu.cop0[C0_SR] = p->cpu.r[2];
    psx_update_irq(p);
    projection_defaults(p);
    *cycles = cpu_native_block(p, 0xa4958, 0xa49c8) + 5;
    return true;
}

static void transform_short(psx *p, u32 src, u32 dst, bool translate)
{
    psx_gte *g = &p->gte;
    g->data.vertex[0].xy = psx_ram_r32(p, src);
    g->data.vertex[0].z = signed_half(psx_ram_r32(p, src + 4));
    if (translate) gte_transform_vertex(g);
    else gte_rotate_vertex(g);
    psx_ram_w16(p, dst, (u16)g->data.ir[1]);
    psx_ram_w16(p, dst + 2, (u16)(translate ? g->data.ir[2] : 0u - g->data.ir[2]));
    psx_ram_w16(p, dst + 4, (u16)g->data.ir[3]);
}

static bool rotate_short(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r;
    if (!fits_before_event(p, 96) || !span(p, r[4], 8, 4) || !span(p, r[5], 6, 2))
        return false;
    transform_short(p, r[4], r[5], false);
    r[2] = gte_read_ctrl(&p->gte, 31);
    *cycles = cpu_native_block(p, 0x638e4, 0x63928) + 8 + 2 * load_time(r[4]);
    return true;
}

/* Preserve live temporaries and continue with the caller's visibility checks. */
static bool transform_local(psx *p, u64 *cycles, u32 pc, u32 vertex, u32 offset)
{
    u32 *r = p->cpu.r, flags = r[29] + offset;
    if (!fits_before_event(p, 96) || !span(p, vertex, 8, 4) || !span(p, flags, 4, 4))
        return false;
    transform_short(p, vertex, vertex, true);
    r[2] = flags;
    r[12] = gte_read_ctrl(&p->gte, 31);
    r[13] = p->gte.data.ir[2];
    r[14] = p->gte.data.ir[3];
    psx_ram_w32(p, flags, r[12]);
    *cycles = cpu_native_block(p, pc, pc + 60) + 8 + 2 * load_time(vertex);
    p->ovr_resume = 0x80000000u + pc + 60;
    return true;
}

static bool transform_local_a(psx *p, u64 *cycles)
{
    return transform_local(p, cycles, 0x38374, p->cpu.r[6], 0x70);
}

static bool transform_local_b(psx *p, u64 *cycles)
{
    return transform_local(p, cycles, 0x39844, p->cpu.r[20], 0x48);
}

static bool transform_local_c(psx *p, u64 *cycles)
{
    return transform_local(p, cycles, 0x3bac0, p->cpu.r[6], 0x88);
}

static bool light_matrix(psx *p, u64 *cycles)
{
    u32 a = p->cpu.r[4], i;
    if (!fits_before_event(p, 80) || !span(p, a, 20, 4)) return false;
    for (i = 0; i < 5; ++i) {
        u32 word = psx_ram_r32(p, a + i * 4);
        p->cpu.r[8 + i] = word;
        p->gte.control.light.packed[i] = i == 4 ? signed_half(word) : word;
    }
    *cycles = cpu_native_block(p, 0xa4a70, 0xa4aa0) + 5 * load_time(a);
    return true;
}

/* The first screen write consumes a different register from the preceding
 * load. Commit that load only after validating all memory and event guards. */
static bool clip_ready(psx *p, u32 pending)
{
    return (!p->cpu.pend_reg || p->cpu.pend_reg == pending) && event_window(p, 0);
}

static void clip_begin(psx *p, u32 a, u32 b, u32 c)
{
    if (p->cpu.pend_reg) {
        p->cpu.r[p->cpu.pend_reg] = p->cpu.pend_val;
        p->cpu.pend_reg = 0;
    }
    p->gte.data.screen[0] = a;
    p->gte.data.screen[1] = b;
    p->gte.data.screen[2] = c;
}

static u32 winding(psx *p, u32 flip)
{
    gte_triangle_area(&p->gte);
    return (p->gte.data.mac[0] ^ flip) - flip;
}

static bool clip_mesh(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, c = r[19] + (r[11] << 3), d = r[19] + (r[10] << 3);
    u32 end = 0x15cd0, next = 0x15cf4, cost = 8;
    if (!clip_ready(p, 13) || r[31] - 92u < r[30] || !span(p, c, 4, 4) ||
        !span(p, d, 4, 4) || !span(p, r[23], 4, 4) || !span(p, r[8] + 4, 2, 2))
        return false;
    clip_begin(p, r[12], p->cpu.pend_reg ? p->cpu.pend_val : r[13], psx_ram_r32(p, c));
    r[7] = r[10] << 3;
    r[11] = c;
    r[10] = d;
    r[15] = p->gte.data.screen[2];
    r[3] = psx_ram_r32(p, r[23]);
    r[14] = psx_ram_r32(p, d);
    r[2] = r[3] & 16;
    r[4] = winding(p, r[5]);
    cost += load_time(c) + load_time(d) + load_time(r[23]) + load_time(r[8] + 4);
    p->cpu.pend_val = signed_half(psx_ram_r16(p, r[8] + 4));
    if ((s32)r[4] > 0) p->cpu.pend_reg = 8;
    else {
        r[8] = p->cpu.pend_val;
        p->gte.data.screen[0] = r[14];
        if (c == d) { end = 0x15cdc; next = 0x15f08; }
        else { end = next = 0x15cf0; r[4] = winding(p, r[5]); cost += 8; }
    }
    *cycles = cpu_native_block(p, 0x15c80, end) + cost;
    p->ovr_resume = 0x80000000u + next;
    return true;
}

static bool clip_quad(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, i, cost = 9;
    if (!fits_before_event(p, 0)) return false;
    for (i = 4; i <= 7; ++i) {
        if (!span(p, r[i] + 8, 4, 4)) return false;
        cost += load_time(r[i] + 8);
    }
    clip_begin(p, psx_ram_r32(p, r[4] + 8), psx_ram_r32(p, r[5] + 8), psx_ram_r32(p, r[7] + 8));
    r[12] = 0x1f800000u;
    r[3] = (u32)(s32)(s8)p->scratch[16];
    r[8] = psx_ram_r32(p, r[6] + 8);
    r[2] = winding(p, r[3]);
    if ((s32)r[2] > 0) {
        *cycles = cpu_native_block(p, 0x62d5c, 0x62d90) + cost;
        p->ovr_resume = 0x80062db8u;
    } else {
        p->gte.data.screen[0] = r[8];
        r[2] = winding(p, r[3]);
        *cycles = cpu_native_block(p, 0x62d5c, 0x62db0) + cost + 8;
        p->ovr_resume = 0x80062db0u;
    }
    return true;
}

static bool clip_sector(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, end = 0x63080, next = 0x630a8, cost = 8;
    s64 index = (s64)(s32)r[19] + (s32)(r[9] * 12u);
    if (!clip_ready(p, 13) || index < INT32_MIN || index > INT32_MAX ||
        !span(p, r[7] + 8, 4, 4) || !span(p, r[6] + 8, 4, 4) ||
        !span(p, r[4] + 12, 2, 2) || !span(p, r[5] + 12, 2, 2)) return false;
    clip_begin(p, r[12], p->cpu.pend_reg ? p->cpu.pend_val : r[13], psx_ram_r32(p, r[7] + 8));
    r[15] = p->gte.data.screen[2];
    r[14] = (u32)index;
    r[10] = psx_ram_r32(p, r[6] + 8);
    r[3] = r[11] & 0x800;
    r[9] = signed_half(psx_ram_r16(p, r[4] + 12));
    r[11] = (r[11] >> 15) << 25;
    r[8] <<= 2;
    r[2] = winding(p, r[22]);
    cost += load_time(r[7] + 8) + load_time(r[6] + 8) + load_time(r[4] + 12) + load_time(r[5] + 12);
    p->cpu.pend_val = signed_half(psx_ram_r16(p, r[5] + 12));
    if ((s32)r[2] > 0) p->cpu.pend_reg = 31;
    else {
        r[31] = p->cpu.pend_val;
        p->gte.data.screen[0] = r[10];
        if (r[6] == r[7]) { end = 0x6308c; next = 0x63230; }
        else { end = next = 0x630a0; r[2] = winding(p, r[22]); cost += 8; }
    }
    *cycles = cpu_native_block(p, 0x63030, end) + cost;
    p->ovr_resume = 0x80000000u + next;
    return true;
}

static bool clip_strip(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, end = 0x63d60, next = 0x63d90, cost = 8;
    if (!clip_ready(p, 3) || !span(p, r[12] + 8, 4, 4) || !span(p, r[13] + 8, 4, 4))
        return false;
    clip_begin(p, r[14], p->cpu.pend_reg ? p->cpu.pend_val : r[3], psx_ram_r32(p, r[12] + 8));
    r[11] = p->gte.data.screen[2];
    r[15] = psx_ram_r32(p, r[13] + 8);
    cost += load_time(r[12] + 8) + load_time(r[13] + 8);
    r[2] = winding(p, r[22]);
    if ((s32)r[2] <= 0) {
        if (r[12] != r[13]) { end = 0x63d68; next = 0x64034; }
        else {
            p->gte.data.screen[0] = r[15];
            r[2] = winding(p, r[22]);
            end = next = 0x63d88;
            cost += 8;
        }
    }
    *cycles = cpu_native_block(p, 0x63d28, end) + cost;
    p->ovr_resume = 0x80000000u + next;
    return true;
}

/* Geometry setup and scalar helpers. Keep temporary values visible when
 * returning to a block in the middle of a larger routine. */
/* Only the four clipping paths below are read-only with respect to RAM.
 * Near an event, measure the actual branch and cache costs. Restore all
 * touched state if an interrupt could observe an intermediate result. */
static bool try_winding(psx *p, u64 *cycles, bool (*path)(psx *, u64 *))
{
    psx_cpu cpu;
    psx_gte gte;
    u32 phase;
    if (event_window(p, 160)) return path(p, cycles);
    if (!event_window(p, 8)) return false;
    cpu = p->cpu;
    gte = p->gte;
    phase = p->oc_count;
    if (path(p, cycles) && *cycles < p->next_event - p->cycles) return true;
    p->cpu = cpu;
    p->gte = gte;
    p->oc_count = phase;
    p->ovr_resume = 0;
    *cycles = 0;
    return false;
}

static bool try_clip_mesh(psx *p, u64 *cycles)
{
    return try_winding(p, cycles, clip_mesh);
}

static bool try_clip_quad(psx *p, u64 *cycles)
{
    return try_winding(p, cycles, clip_quad);
}

static bool try_clip_sector(psx *p, u64 *cycles)
{
    return try_winding(p, cycles, clip_sector);
}

static bool try_clip_strip(psx *p, u64 *cycles)
{
    return try_winding(p, cycles, clip_strip);
}

static bool configure_color_matrix(psx *p, u64 *cycles)
{
    u32 a = p->cpu.r[4], i;
    if (!fits_before_event(p, 80) || !span(p, a, 20, 4)) return false;
    for (i = 0; i < 5; ++i) {
        u32 word = psx_ram_r32(p, a + i * 4);
        p->cpu.r[8 + i] = word;
        p->gte.control.color.packed[i] = i == 4 ? signed_half(word) : word;
    }
    *cycles = cpu_native_block(p, 0xa4aa0, 0xa4ad0) + 5 * load_time(a);
    return true;
}

static bool configure_ambient(psx *p, u64 *cycles)
{
    unsigned i;
    if (!fits_before_event(p, 40)) return false;
    for (i = 0; i < 3; ++i) {
        p->cpu.r[i + 4] <<= 4;
        p->gte.control.ambient[i] = p->cpu.r[i + 4];
    }
    *cycles = cpu_native_block(p, 0xa4ad0, 0xa4af0);
    return true;
}

static bool configure_center(psx *p, u64 *cycles)
{
    if (!fits_before_event(p, 32)) return false;
    p->cpu.r[4] <<= 16;
    p->cpu.r[5] <<= 16;
    p->gte.control.center_x = p->cpu.r[4];
    p->gte.control.center_y = p->cpu.r[5];
    *cycles = cpu_native_block(p, 0xa4af0, 0xa4b08);
    return true;
}

static bool configure_focal(psx *p, u64 *cycles)
{
    if (!fits_before_event(p, 24)) return false;
    p->gte.control.focal = p->cpu.r[4] & 0xffffu;
    *cycles = cpu_native_block(p, 0xa4b10, 0xa4b1c);
    return true;
}

static u32 record_sign_count(psx *p)
{
    p->gte.data.sign_input = p->cpu.r[4];
    p->gte.data.sign_count = nr_sign_count(p->gte.data.sign_input);
    return p->gte.data.sign_count;
}

static bool count_sign_bits(psx *p, u64 *cycles)
{
    if (!fits_before_event(p, 32)) return false;
    p->cpu.r[2] = record_sign_count(p);
    *cycles = cpu_native_block(p, 0xa4d80, 0xa4d98);
    return true;
}

/* Integer square root using the disc's signed lookup table. */
static bool root_lookup(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, bits = nr_sign_count(r[4]), even = bits & ~1u;
    u32 index, addr, sample;
    s32 scale;
    if (!fits_before_event(p, 128)) return false;
    if (bits == 32) {
        record_sign_count(p);
        r[1] = 32;
        r[2] = 0;
        *cycles = cpu_native_block(p, 0xa49d0, 0xa49ec);
        *cycles += cpu_native_block(p, 0xa4a5c, 0xa4a64);
        return true;
    }
    index = even >= 24 ? r[4] << (even - 24) : (u32)((s32)r[4] >> (24 - even));
    index = (index - 64) << 1;
    addr = 0x800adcf0u + index;
    if (!span(p, addr, 2, 2)) return false;
    sample = signed_half(psx_ram_r16(p, addr));
    scale = (19 - (s32)even) >> 1;
    record_sign_count(p);
    r[1] = 0xfffffffeu;
    r[8] = bits & 1;
    r[9] = (u32)(scale < 0 ? -scale : scale);
    r[10] = even;
    r[11] = even >= 24 ? 24 : 24 - even;
    r[12] = index;
    r[13] = sample;
    r[2] = scale < 0 ? sample >> r[9] : sample << r[9];
    *cycles = cpu_native_block(p, 0xa49d0, even >= 24 ? 0xa4a1c : 0xa4a10);
    *cycles += cpu_native_block(p, even >= 24 ? 0xa4a24 : 0xa4a18, scale < 0 ? 0xa4a44 : 0xa4a50);
    if (scale < 0) *cycles += cpu_native_block(p, 0xa4a50, 0xa4a5c);
    *cycles += load_time(addr);
    return true;
}

/* Normalize the magnitude, then unpack the table's mantissa and exponent. */
static bool scaled_lookup(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, table = r[28] + 0x4c4, stack = r[29] - 8;
    u32 bits = nr_sign_count(r[4]) & ~1u, shift = bits < 22 ? 22 - bits : 0;
    u32 addr, packed;
    s64 sum;
    if (!fits_before_event(p, 112) || !span(p, stack, 4, 4) || !span(p, table, 4, 4) ||
        psx_ram_ptr(p, stack) == psx_ram_ptr(p, table)) return false;
    sum = (s64)(s32)psx_ram_r32(p, table) + (s32)((u32)((s32)r[4] >> shift) << 1);
    if (sum < INT32_MIN || sum > INT32_MAX) return false;
    addr = (u32)sum;
    if (!span(p, addr, 2, 2) || psx_ram_ptr(p, stack) == psx_ram_ptr(p, addr & ~3u))
        return false;
    packed = psx_ram_r16(p, addr);
    psx_ram_w32(p, stack, r[31]);
    record_sign_count(p);
    r[8] = 0xfffffffeu;
    r[9] = packed & 31;
    r[10] = shift >> 1;
    r[11] = addr;
    r[4] = (packed >> 5) << r[9];
    r[2] = (u32)((s32)r[4] >> r[10]);
    *cycles = cpu_native_block(p, 0x18448, shift ? 0x18474 : 0x18478);
    *cycles += cpu_native_block(p, 0x18478, 0x184b0);
    *cycles += load_time(table) + load_time(addr) + load_time(stack);
    return true;
}

static bool shade_single(psx *p, u64 *cycles)
{
    u32 a = p->cpu.r[4];
    if (!fits_before_event(p, 64) || !span(p, a, 8, 4)) return false;
    p->gte.data.vertex[0].xy = psx_ram_r32(p, a);
    p->gte.data.vertex[0].z = signed_half(psx_ram_r32(p, a + 4));
    gte_shade_vertex(&p->gte);
    p->cpu.r[2] = p->gte.data.rgb[2];
    *cycles = cpu_native_block(p, 0x18d8c, 0x18dac) + 17 + 2 * load_time(a);
    return true;
}

static bool prepare_shading(psx *p, u64 *cycles)
{
    if (!fits_before_event(p, 24)) return false;
    p->gte.data.color = p->cpu.r[5];
    p->cpu.r[4] = p->cpu.r[5] = 32;
    *cycles = cpu_native_block(p, 0x18f2c, 0x18f38);
    p->ovr_resume = 0x80018f38u;
    return true;
}

static bool transform_offset(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, src = r[2], out = r[29] + 0x50;
    if (!fits_before_event(p, 72) || !span(p, src, 8, 4) || !span(p, out, 6, 2))
        return false;
    transform_short(p, src, out, true);
    r[2] = out;
    r[12] = p->gte.data.ir[1];
    r[13] = p->gte.data.ir[2];
    r[14] = p->gte.data.ir[3];
    *cycles = cpu_native_block(p, 0x3a638, 0x3a668) + 8 + 2 * load_time(src);
    p->ovr_resume = 0x8003a668u;
    return true;
}

/* Project one linked-list item. The original screen bounds checks follow
 * the delayed read of the projected coordinates. */
static bool project_list_item(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, item = r[7], level;
    if (!fits_before_event(p, 112) || !span(p, item, 26, 4)) return false;
    p->gte.data.vertex[0].xy = psx_ram_r32(p, item + 4);
    p->gte.data.vertex[0].z = signed_half(psx_ram_r32(p, item + 8));
    level = psx_ram_r16(p, item + 24) >> 13;
    gte_project_vertex(&p->gte);
    r[8] = psx_ram_r32(p, item + 20);
    r[9] = level ? level : 1;
    r[10] = r[9] << 16;
    *cycles = cpu_native_block(p, 0x3b7fc, level ? 0x3b820 : 0x3b824);
    *cycles += 15 + 4 * load_time(item);
    if (r[5] < r[4]) {
        *cycles += cpu_native_block(p, 0x3b824, 0x3b82c);
        p->ovr_resume = 0x8003b8b8u;
    } else {
        r[11] = gte_read_ctrl(&p->gte, 31) & r[2];
        r[12] = p->gte.data.depth[3] & 0xffffu;
        r[7] = psx_ram_r32(p, item);
        *cycles += cpu_native_block(p, 0x3b824, r[11] ? 0x3b844 : 0x3b848) + load_time(item);
        if (r[11]) p->ovr_resume = 0x8003b8b4u;
        else {
            p->cpu.pend_reg = 11;
            p->cpu.pend_val = p->gte.data.screen[2];
            p->ovr_resume = 0x8003b848u;
        }
    }
    return true;
}

static void vector_input(psx_gte *g, u32 xy, u32 z)
{
    g->data.vertex[0].xy = xy;
    g->data.vertex[0].z = signed_half(z);
}

static bool project_one(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, src = r[4], dst = r[5];
    if (!fits_before_event(p, 64) || !span(p, src, 8, 4) || !span(p, dst, 8, 4))
        return false;
    vector_input(&p->gte, psx_ram_r32(p, src), psx_ram_r32(p, src + 4));
    gte_project_vertex(&p->gte);
    psx_ram_w32(p, dst, p->gte.data.screen[2]);
    psx_ram_w32(p, dst + 4, p->gte.data.depth[3]);
    r[2] = gte_read_ctrl(&p->gte, 31);
    *cycles = cpu_native_block(p, 0x10234, 0x1025c) + 15 + 2 * load_time(src);
    return true;
}

static bool transform_wide_one(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, src = r[4], dst = r[5], shift = r[6] & 31;
    psx_gte state;
    u32 i;
    if (!fits_before_event(p, 96) || !span(p, src, 8, 4) || !span(p, dst, 12, 4))
        return false;
    state = p->gte;
    vector_input(&state, psx_ram_r32(p, src), psx_ram_r32(p, src + 4));
    gte_transform_vertex(&state);
    if (!shift && state.data.mac[2] == 0x80000000u) return false;
    p->gte = state;
    for (i = 0; i < 3; ++i) {
        u32 value = (u32)((s32)state.data.mac[i + 1] >> shift);
        psx_ram_w32(p, dst + 4 * i, i == 1 ? 0u - value : value);
    }
    *cycles = cpu_native_block(p, 0x16784, 0x167c8) + 8 + 2 * load_time(src);
    return true;
}

/* Lists prefetch the next vertex before writing the current result. */
static bool rotate_list(psx *p, u64 *cycles, bool wide)
{
    u32 *r = p->cpu.r, src = r[4], dst = r[5], count = r[6], step = wide ? 12 : 8;
    u32 start = wide ? 0x1006c : 0x1010c, loop = wide ? 0x10094 : 0x10118;
    u32 end = wide ? 0x10104 : 0x10164, x, y, z, i;
    if (!count || count > 4096 || !fits_before_event(p, 120 + 55 * count) ||
        !span(p, src, step * (count + 1), 4) || !span(p, dst, step * count, wide ? 4 : 2))
        return false;
    x = psx_ram_r32(p, src);
    y = psx_ram_r32(p, src + 4);
    z = wide ? psx_ram_r32(p, src + 8) : 0;
    *cycles = cpu_native_block(p, start, loop) + ((u64)count + 1) * (step / 4) * load_time(src);
    for (i = 0; i < count; ++i) {
        u32 j;
        if (wide) vector_input(&p->gte, ((x >> 4) & 65535) | ((y >> 4) << 16), z >> 4);
        else vector_input(&p->gte, x, y);
        gte_rotate_vertex(&p->gte);
        src += step;
        x = psx_ram_r32(p, src);
        y = psx_ram_r32(p, src + 4);
        if (wide) z = psx_ram_r32(p, src + 8);
        for (j = 0; j < 3; ++j) {
            u32 v = p->gte.data.ir[j + 1];
            if (j == 1) v = 0u - v;
            if (wide) psx_ram_w32(p, dst + j * 4, v << 4);
            else psx_ram_w16(p, dst + j * 2, (u16)v);
        }
        dst += step;
        *cycles += cpu_native_block(p, loop, end) + 8;
    }
    *cycles += cpu_native_block(p, end, end + 8);
    r[4] = src;
    r[5] = dst;
    r[6] = 0;
    return true;
}

static bool rotate_wide_list(psx *p, u64 *cycles) { return rotate_list(p, cycles, true); }
static bool rotate_short_list(psx *p, u64 *cycles) { return rotate_list(p, cycles, false); }

static bool project_list(psx *p, u64 *cycles, bool scaled, u32 offset)
{
    u32 *r = p->cpu.r, src = r[4], dst = r[5], codes = r[6], count = r[7];
    u32 sx = 2u * p->scratch[4], sy = 2u * p->scratch[5], shift = 16, depth_shift = 0;
    u32 xy, z, i;
    if (!count || count > 4096 || !fits_before_event(p, 185 + 70 * count) ||
        !span(p, src, 8 * (count + 1), 4) || !span(p, dst, 8 * count, 4) ||
        !span(p, codes, count, 1)) return false;
    if (scaled) {
        u32 arg = r[29] + 16, n;
        if (!span(p, arg, 4, 4)) return false;
        n = psx_ram_r32(p, arg);
        if (n > 15) return false;
        shift += n;
        depth_shift = (4u - n) & 31;
        *cycles = cpu_native_block(p, 0x16190 + offset, 0x161cc + offset) + load_time(arg);
        r[2] = shift;
    } else {
        *cycles = cpu_native_block(p, 0x1016c, 0x10198);
        r[2] = 0;
    }
    *cycles += 2 + (count + 1) * 2 * load_time(src);
    xy = psx_ram_r32(p, src);
    z = psx_ram_r32(p, src + 4);
    for (i = 0; i < count; ++i) {
        u32 flags, screen, code = 1;
        if (scaled) {
            u32 x = (u32)((s32)(xy << 16) >> shift);
            u32 y = (u32)((s32)xy >> shift);
            vector_input(&p->gte, (x & 65535) | (y << 16), (u32)((s32)(z << 16) >> shift));
        } else vector_input(&p->gte, xy, z);
        gte_project_vertex(&p->gte);
        src += 8;
        xy = psx_ram_r32(p, src);
        z = psx_ram_r32(p, src + 4);
        flags = gte_read_ctrl(&p->gte, 31);
        screen = p->gte.data.screen[2];
        if (!scaled) r[2] |= flags;
        if (!(flags & 0x01c66000u)) {
            code = ((screen & 65535) < sx ? 64u : 0u) | ((screen >> 16) < sy ? 128u : 0u);
            if (scaled) {
                r[3] = screen >> 16;
                psx_ram_w16(p, dst + 4, (u16)((s32)p->gte.data.mac[3] >> depth_shift));
            } else {
                psx_ram_w32(p, dst + 4, p->gte.data.depth[3]);
                if (p->gte.data.depth[3] < 32) code |= 1;
            }
            psx_ram_w32(p, dst, screen);
        }
        psx_ram_w8(p, codes++, (u8)code);
        dst += 8;
        *cycles += 15;
        if (scaled) {
            *cycles += cpu_native_block(p, 0x161cc + offset, flags & 0x01c66000u ? 0x16220 + offset : 0x16250 + offset);
            *cycles += cpu_native_block(p, 0x16250 + offset, 0x16258 + offset);
        } else {
            *cycles += cpu_native_block(p, 0x10198, 0x101e8);
            *cycles += flags & 0x01c66000u ? cpu_native_block(p, 0x101e8, 0x101f4)
                                          : cpu_native_block(p, 0x101f4, 0x1022c);
        }
    }
    if (!scaled) *cycles += cpu_native_block(p, 0x10198, 0x101a0);
    *cycles += scaled ? cpu_native_block(p, 0x16258 + offset, 0x16260 + offset) : cpu_native_block(p, 0x1022c, 0x10234);
    r[4] = src;
    r[5] = dst;
    r[6] = codes;
    r[7] = 0;
    return true;
}

static bool project_depth_list(psx *p, u64 *cycles) { return project_list(p, cycles, false, 0); }
static bool project_scaled_list(psx *p, u64 *cycles) { return project_list(p, cycles, true, 0); }

/* These axis loaders leave the current translation untouched. */
static bool load_axes_only(psx *p, u64 *cycles, bool columns, u32 pc)
{
    u32 a = p->cpu.r[4];
    u32 axis[9], i;
    if (!fits_before_event(p, 180) || !span(p, a, 36, 4)) return false;
    for (i = 0; i < 9; ++i) {
        u32 index = columns ? i / 3 + 3 * (i % 3) : i;
        u32 value = psx_ram_r32(p, a + 4 * index);
        if (i / 3 == 1) {
            if (value == 0x80000000u) return false;
            value = 0u - value;
        }
        axis[i] = (value >> 4) & 0xffff;
    }
    for (i = 0; i < 4; ++i)
        p->gte.control.rotation.packed[i] = axis[2 * i] | (axis[2 * i + 1] << 16);
    p->gte.control.rotation.packed[4] = signed_half(axis[8]);
    *cycles = cpu_native_block(p, pc, pc + 168) + 9 * load_time(a);
    return true;
}

static bool load_axis_columns(psx *p, u64 *cycles)
{
    return load_axes_only(p, cycles, true, 0x15880);
}

static bool load_axis_rows(psx *p, u64 *cycles)
{
    return load_axes_only(p, cycles, false, 0x1596c);
}

static bool translation_at(psx *p, u64 *cycles, u32 pc)
{
    u32 a = p->cpu.r[4], shift = p->cpu.r[5] & 31, y;
    if (!fits_before_event(p, 64) || !span(p, a, 12, 4)) return false;
    y = psx_ram_r32(p, a + 4);
    if (y == 0x80000000u) return false;
    p->gte.control.translation[0] = (u32)((s32)psx_ram_r32(p, a) >> shift);
    p->gte.control.translation[1] = (u32)((s32)(0u - y) >> shift);
    p->gte.control.translation[2] = (u32)((s32)psx_ram_r32(p, a + 8) >> shift);
    *cycles = cpu_native_block(p, pc, pc + 48) + 3 * load_time(a);
    return true;
}

static bool clear_translation(psx *p, u64 *cycles)
{
    unsigned i;
    if (!fits_before_event(p, 32)) return false;
    for (i = 0; i < 3; ++i) p->gte.control.translation[i] = 0;
    *cycles = cpu_native_block(p, 0x15958, 0x1596c);
    return true;
}

/* Keep the next vector prefetched even on the last iteration. */
static bool rotate_prefetched(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, src = r[4] + 12, dst = r[5];
    if (!fits_before_event(p, 128) || !span(p, src, 12, 4) || !span(p, dst, 8, 4) ||
        r[6] == 0x80000000u || (s32)r[4] > INT32_MAX - 12 || (s32)dst > INT32_MAX - 12)
        return false;
    p->gte.data.vertex[0].xy = r[8];
    p->gte.data.vertex[0].z = signed_half(r[10]);
    gte_rotate_vertex(&p->gte);
    r[4] = src;
    r[5] += 12;
    --r[6];
    r[9] = (psx_ram_r32(p, src + 4) >> 4) << 16;
    r[8] = ((psx_ram_r32(p, src) >> 4) & 0xffff) | r[9];
    r[10] = (u32)((s32)psx_ram_r32(p, src + 8) >> 4);
    r[11] = p->gte.data.ir[1] << 4;
    r[12] = (0u - p->gte.data.ir[2]) << 4;
    r[13] = p->gte.data.ir[3] << 4;
    psx_ram_w32(p, dst, r[11]);
    psx_ram_w32(p, dst + 4, r[12]);
    *cycles = cpu_native_block(p, 0x1520c, 0x15270) + 8 + 3 * load_time(src);
    p->ovr_resume = 0x80015270u;
    return true;
}

static bool project_prefetched(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, src = r[4] + 8, dst = r[6] + 8;
    if (!fits_before_event(p, 108) || !span(p, src, 6, 4) || !span(p, dst, 8, 4) ||
        (s32)r[4] > INT32_MAX - 8 || r[5] == INT32_MAX || (s32)r[6] > INT32_MAX - 20 ||
        r[11] == 0x80000000u) return false;
    p->gte.data.vertex[0].xy = r[2];
    p->gte.data.vertex[0].z = signed_half(r[14]);
    gte_project_vertex(&p->gte);
    r[4] = src;
    r[12] = psx_ram_r32(p, src);
    --r[11];
    ++r[5];
    r[14] = signed_half(psx_ram_r16(p, src + 4));
    r[6] += 20;
    r[2] = gte_read_ctrl(&p->gte, 31) & r[15];
    r[3] = 32;
    if (!r[2]) {
        r[13] = p->gte.data.screen[2];
        psx_ram_w32(p, dst + 4, p->gte.data.depth[3]);
        psx_ram_w32(p, dst, r[13]);
    }
    *cycles = cpu_native_block(p, 0x63b6c, r[2] ? 0x63ba8 : 0x63bb4) + 15 + 2 * load_time(src);
    p->ovr_resume = r[2] ? 0x80063bf0u : 0x80063bb4u;
    return true;
}

static bool shift_translation(psx *p, u64 *cycles)
{
    return translation_at(p, cycles, 0x15928);
}

static bool object_axes(psx *p, u64 *cycles)
{
    return load_axes_only(p, cycles, true, 0x4852c);
}

static bool paired_axes(psx *p, u64 *cycles)
{
    return load_axes_only(p, cycles, true, 0x4edf0);
}

static bool shifted_translation(psx *p, u64 *cycles)
{
    return translation_at(p, cycles, 0x485d4);
}

/* Prefetch the following vector before stores, including the last iteration.
 * The paired output reverses all vectors except the final one. */
static bool rotate_vectors(psx *p, u64 *cycles, bool paired)
{
    u32 *r = p->cpu.r, src = r[4], dst = r[5], other = r[6], i, j, v[3];
    u32 n = r[paired ? 7 : 6];
    u32 pc = paired ? 0x4ee98 : 0x48490, exit_pc = paired ? 0x4ef4c : 0x48524;
    psx_gte *g = &p->gte;
    if ((s32)n <= 0) n = 0;
    if (n > 4096 || !fits_before_event(p, 72 + n * 125) ||
        !span(p, src, n ? (n + 1) * 12 : 4, 4) ||
        (n && (!span(p, dst, n * 12, 4) || (paired && !span(p, other, n * 12, 4)))))
        return false;
    *cycles = cpu_native_block(p, pc, pc + (n ? 40 : 8)) + (u64)(n ? 3 : 1) * load_time(src);
    if (n) for (j = 0; j < 3; ++j) v[j] = psx_ram_r32(p, src + j * 4) >> 4;
    for (i = 0; i < n; ++i) {
        g->data.vertex[0].xy = (v[0] & 0xffffu) | (v[1] << 16);
        g->data.vertex[0].z = signed_half(v[2]);
        gte_rotate_vertex(g);
        src += 12;
        for (j = 0; j < 3; ++j) v[j] = psx_ram_r32(p, src + j * 4) >> 4;
        for (j = 0; j < 3; ++j) {
            u32 out = g->data.ir[j + 1] << 4;
            if (j == 1) out = 0u - out;
            psx_ram_w32(p, dst + j * 4, out);
        }
        if (paired) {
            for (j = 0; j < 3; ++j) {
                u32 out = g->data.ir[j + 1] << 4;
                if ((j == 1) != (i + 1 < n)) out = 0u - out;
                psx_ram_w32(p, other + j * 4, out);
            }
            other += 12;
        }
        dst += 12;
        *cycles += 8 + 3 * load_time(src);
        if (paired && i + 1 == n) {
            *cycles += cpu_native_block(p, pc + 40, 0x4ef30);
            *cycles += cpu_native_block(p, 0x4ef3c, exit_pc);
        } else *cycles += cpu_native_block(p, pc + 40, exit_pc);
    }
    *cycles += cpu_native_block(p, exit_pc, exit_pc + 8);
    if (n) {
        r[4] = src;
        r[5] = dst;
        r[6] = paired ? other : 0;
        if (paired) r[7] = 0;
    }
    return true;
}

static bool rotate_object_vectors(psx *p, u64 *cycles)
{
    return rotate_vectors(p, cycles, false);
}

static bool rotate_paired_vectors(psx *p, u64 *cycles)
{
    return rotate_vectors(p, cycles, true);
}

static bool project_object_vertices(psx *p, u64 *cycles)
{
    return project_list(p, cycles, true, 0x48654 - 0x16190);
}

static bool camera_q16(psx *p, u64 *cycles)
{
    return camera_matrix(p, cycles, 0x1025c, 4, true);
}

static bool axes_q16(psx *p, u64 *cycles)
{
    return camera_matrix(p, cycles, 0x1032c, 4, false);
}

static bool camera_q14(psx *p, u64 *cycles)
{
    return camera_matrix(p, cycles, 0x1de5c, 2, true);
}

static bool transform_depth(psx *p, u64 *cycles, u32 pc)
{
    u32 *r = p->cpu.r, shift = r[6] & 31;
    psx_gte state;
    s32 x, y, z;
    s64 depth;
    if (!fits_before_event(p, 96) || !span(p, r[4], 8, 4) || !span(p, r[5], 6, 2))
        return false;
    state = p->gte;
    state.data.vertex[0].xy = psx_ram_r32(p, r[4]);
    state.data.vertex[0].z = signed_half(psx_ram_r32(p, r[4] + 4));
    gte_transform_vertex(&state);
    x = (s32)state.data.mac[1] >> shift;
    y = (s32)state.data.mac[2] >> shift;
    z = (s32)state.data.mac[3] >> shift;
    depth = (s64)z + ((s32)r[7] >> shift);
    if (depth < INT32_MIN || depth > INT32_MAX || y == INT32_MIN) return false;
    state.data.sign_input = (u32)depth;
    state.data.sign_count = nr_sign_count((u32)depth);
    p->gte = state;
    r[2] = state.data.sign_count;
    r[7] = (u32)depth;
    psx_ram_w16(p, r[5], (u16)x);
    psx_ram_w16(p, r[5] + 2, (u16)-y);
    psx_ram_w16(p, r[5] + 4, (u16)z);
    *cycles = cpu_native_block(p, pc, pc + 80) + 8 + 2 * load_time(r[4]);
    return true;
}

static bool vertex_depth(psx *p, u64 *cycles)
{
    return transform_depth(p, cycles, 0x16140);
}

static bool model_depth(psx *p, u64 *cycles)
{
    return transform_depth(p, cycles, 0x48604);
}

/* A pair of Q16 vectors is reduced to Q12 for the cross product. */
static bool cross_wide(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, i;
    if (!fits_before_event(p, 150) || !span(p, r[4], 12, 4) ||
        !span(p, r[5], 12, 4) || !span(p, r[6], 12, 4)) return false;
    for (i = 0; i < 3; ++i) {
        u32 axis = (u32)((s32)psx_ram_r32(p, r[4] + 4 * i) >> 4);
        p->gte.control.rotation.packed[2 * i] = i == 2 ? signed_half(axis) : axis;
        p->gte.data.ir[i + 1] = signed_half(psx_ram_r32(p, r[5] + 4 * i) >> 4);
    }
    gte_cross_q12(&p->gte);
    for (i = 0; i < 3; ++i)
        psx_ram_w32(p, r[6] + 4 * i, p->gte.data.mac[i + 1] << 4);
    *cycles = cpu_native_block(p, 0x103e4, 0x10468) + 6 + 3 * (load_time(r[4]) + load_time(r[5]));
    return true;
}

static bool project_with_cue(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r;
    psx_gte *g = &p->gte;
    if (!fits_before_event(p, 96) || !span(p, r[4], 8, 4) ||
        !span(p, r[5], 6, 4) || !span(p, r[7], 4, 4)) return false;
    g->data.vertex[0].xy = psx_ram_r32(p, r[4]);
    g->data.vertex[0].z = signed_half(psx_ram_r32(p, r[4] + 4));
    g->control.cue_scale = signed_half(r[6]);
    g->control.cue_offset = 0;
    gte_project_vertex(g);
    r[2] = gte_read_ctrl(g, 31) & 0xffffe000u;
    psx_ram_w16(p, r[5] + 4, (u16)g->data.ir[3]);
    if (!r[2]) {
        psx_ram_w32(p, r[5], g->data.screen[2]);
        psx_ram_w32(p, r[7], g->data.mac[0] >> 15);
    }
    *cycles = cpu_native_block(p, 0x3c184, r[2] ? 0x3c1b8 : 0x3c1c8) + 15 + 2 * load_time(r[4]);
    *cycles += cpu_native_block(p, 0x3c1c8, 0x3c1d0);
    return true;
}

/* Lighting consumes complete triples. The next triple is prefetched before
 * writing the current colors, including the final padded group. */
static bool shade_triples(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, src = r[4], dst = r[5], count = r[6], i;
    bool resume = p->cpu.pc == 0x80015a2cu;
    /* The loop tests the count after each triple, so it runs at least once. */
    u32 iterations = (s32)count > 0 ? (count + 2) / 3 : 1;
    if (!fits_before_event(p, resume ? 150 : 210) || (s32)count > 65535 || (s32)count < -65535 ||
        !span(p, src, (iterations + 1) * 24, 4) ||
        !span(p, dst, iterations * 12, 4)) return false;
    *cycles = 0;
    if (!resume) {
        *cycles = cpu_native_block(p, 0x15a14, 0x15a2c) + 6 * load_time(src);
        for (i = 0; i < 6; ++i) r[8 + i] = psx_ram_r32(p, src + 4 * i);
    }
    do {
        for (i = 0; i < 3; ++i) {
            p->gte.data.vertex[i].xy = r[8 + i * 2];
            p->gte.data.vertex[i].z = signed_half(r[9 + i * 2]);
        }
        gte_shade_triple(&p->gte);
        src += 24;
        for (i = 0; i < 6; ++i) r[8 + i] = psx_ram_r32(p, src + 4 * i);
        for (i = 0; i < 3; ++i) psx_ram_w32(p, dst + 4 * i, p->gte.data.rgb[i]);
        dst += 12;
        count -= 3;
        *cycles += cpu_native_block(p, 0x15a2c, 0x15a80) + 39 + 6 * load_time(src);
    } while ((s32)count > 0 && fits_before_event(p, *cycles + 150));
    r[4] = src; r[5] = dst; r[6] = count;
    if ((s32)count > 0) p->ovr_resume = 0x80015a2cu;
    else *cycles += cpu_native_block(p, 0x15a80, 0x15a88);
    return true;
}

static u64 product_delay(psx *p, u32 value, u32 first, u32 end, u32 load)
{
    u64 elapsed = cpu_native_block(p, first, end) + load;
    u32 latency = cpu_native_mult_cost(value);
    return elapsed > latency ? elapsed : latency;
}

/* Reflect the supplied direction about each normal and map the rotated
 * result to two texture coordinates. A loop boundary is a safe resume point. */
static bool reflection_uv(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, src = r[4], count = r[5], dst = r[7], i;
    bool resume = p->cpu.pc == 0x80015ab0u;
    psx_gte *g = &p->gte;
    if (!fits_before_event(p, resume ? 230 : 320) || !count || count > 65535 ||
        !span(p, src, count * 8 + 4, 2) || !span(p, dst, count * 2, 1)) return false;
    *cycles = 0;
    if (!resume) {
        if (!span(p, r[6], 8, 2)) return false;
        for (i = 0; i < 3; ++i) {
            r[8 + i] = signed_half(psx_ram_r16(p, r[6] + 2 * i));
            g->control.translation[i] = 4096;
        }
        r[2] = signed_half(psx_ram_r16(p, r[6] + 6));
        r[11] = signed_half(psx_ram_r16(p, src));
        r[12] = signed_half(psx_ram_r16(p, src + 2));
        *cycles = cpu_native_block(p, 0x15a88, 0x15ab0) + 4 * load_time(r[6]) + 2 * load_time(src);
    }
    do {
        s64 z = (s64)(s32)r[10] * (s16)psx_ram_r16(p, src + 4);
        s64 xy = (s64)(s32)r[8] * (s32)r[11] + (s64)(s32)r[9] * (s32)r[12];
        s64 dot = xy + z;
        u32 u, v;
        if (xy > INT32_MAX || xy < INT32_MIN || dot > INT32_MAX || dot < INT32_MIN) break;
        r[13] = signed_half(psx_ram_r16(p, src + 4));
        for (i = 0; i < 3; ++i) {
            g->data.mac[i + 1] = 0u - r[8 + i];
            g->data.ir[i + 1] = r[11 + i];
        }
        g->data.ir[0] = signed_half((u32)(dot >> 11));
        gte_scale_q12(g, true);
        gte_rotate_positive(g);
        u = g->data.ir[1];
        v = g->data.ir[3];
        src += 8;
        r[11] = signed_half(psx_ram_r16(p, src));
        r[12] = signed_half(psx_ram_r16(p, src + 2));
        psx_ram_w8(p, dst, (u8)(r[2] + ((u < 8063 ? u : 8063) >> 6)));
        psx_ram_w8(p, dst + 1, (u8)(129 + ((v < 8063 ? v : 8063) >> 6)));
        *cycles += cpu_native_block(p, 0x15ab0, 0x15ab4);
        *cycles += product_delay(p, r[8], 0x15ab4, 0x15ac0, load_time(src));
        *cycles += cpu_native_block(p, 0x15ac0, 0x15acc);
        *cycles += product_delay(p, r[9], 0x15acc, 0x15ae8, 0);
        *cycles += cpu_native_block(p, 0x15ae8, 0x15af4);
        *cycles += product_delay(p, r[10], 0x15af4, 0x15b08, 0);
        *cycles += cpu_native_block(p, 0x15b08, u < 8063 ? 0x15b40 : 0x15b44) + 13 + 2 * load_time(src);
        *cycles += cpu_native_block(p, 0x15b44, v < 8063 ? 0x15b4c : 0x15b50);
        *cycles += cpu_native_block(p, 0x15b50, 0x15b6c);
        p->cpu.lo = (u32)z;
        p->cpu.hi = (u32)((u64)z >> 32);
        dst += 2;
        --count;
    } while (count && fits_before_event(p, *cycles + 230));
    if (!*cycles) return false;
    r[4] = src; r[5] = count; r[7] = dst;
    if (count) p->ovr_resume = 0x80015ab0u;
    else *cycles += cpu_native_block(p, 0x15b6c, 0x15b74);
    return true;
}

/* Rotate a list of Q16 vectors while preserving the final prefetch. */
static bool rotate_mesh_list(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, n = (s32)r[6] > 0 ? r[6] : 0;
    u32 src = r[4], dst = r[5];
    if (n > 4096 || !fits_before_event(p, 96 + 54 * n) ||
        !span(p, src, n ? 12 * (n + 1) : 4, 4) ||
        (n && !span(p, dst, 12 * n, 4))) return false;
    r[8] = psx_ram_r32(p, src);
    *cycles = cpu_native_block(p, 0x151e4, n ? 0x1520c : 0x151ec) + load_time(src);
    if (n) {
        r[9] = (psx_ram_r32(p, src + 4) >> 4) << 16;
        r[8] = ((r[8] >> 4) & 65535) | r[9];
        r[10] = (u32)((s32)psx_ram_r32(p, src + 8) >> 4);
        *cycles += 2 * load_time(src);
        do {
            u64 step;
            if (!rotate_prefetched(p, &step)) {
                p->ovr_resume = 0x8001520cu;
                return true;
            }
            psx_ram_w32(p, r[5] - 4, r[13]);
            *cycles += step + cpu_native_block(p, 0x15270, 0x15278);
        } while (--n);
        p->ovr_resume = 0;
    }
    *cycles += cpu_native_block(p, 0x15278, 0x15280);
    return true;
}

/* Emit one projected sprite at a time, yielding between linked items. */
static bool sprite_step(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, bytes = r[6] ? 24 : 16;
    if (!fits_before_event(p, 200) || !span(p, r[5] - bytes, bytes, 4) ||
        !project_list_item(p, cycles)) return false;
    if (p->ovr_resume == 0x8003b8b8u) {
        *cycles += cpu_native_block(p, 0x3b8b8, 0x3b8c4);
        r[2] = r[5];
        p->ovr_resume = 0;
        return true;
    }
    if (p->ovr_resume == 0x8003b848u) {
        u32 end;
        s32 x, y;
        r[11] = p->cpu.pend_val;
        p->cpu.pend_reg = 0;
        x = (s16)r[11];
        y = (s32)r[11] >> 16;
        r[15] = y < 240;
        if (y < 0) end = 0x3b858;
        else if (y >= 240) {
            r[15] = r[11] << 16;
            end = 0x3b860;
        } else {
            r[15] = x < 320;
            if (x < 0) end = 0x3b86c;
            else {
                r[8] >>= 8;
                if (x >= 320) end = 0x3b874;
                else {
                    if (r[6]) {
                        r[5] -= 8;
                        r[3] = 0x01000000u | r[12];
                        psx_ram_w32(p, r[5], r[3]);
                        psx_ram_w32(p, r[5] + 4, r[13]);
                    }
                    r[5] -= 16;
                    r[12] |= r[14];
                    r[15] = (r[6] ? 0x62000000u : 0x60000000u) | r[8];
                    r[9] |= r[10];
                    psx_ram_w32(p, r[5], r[12]);
                    psx_ram_w32(p, r[5] + 4, r[15]);
                    psx_ram_w32(p, r[5] + 8, r[11]);
                    psx_ram_w32(p, r[5] + 12, r[9]);
                    end = r[6] ? 0x3b8b4 : 0x3b87c;
                    if (!r[6]) *cycles += cpu_native_block(p, 0x3b894, 0x3b8b4);
                }
            }
        }
        *cycles += cpu_native_block(p, 0x3b848, end);
    }
    r[2] = r[5];
    *cycles += cpu_native_block(p, 0x3b8b4, r[7] ? 0x3b8bc : 0x3b8c4);
    p->ovr_resume = r[7] ? 0x8003b7fcu : 0;
    return true;
}

static bool sprite_list(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r;
    if (!fits_before_event(p, 48)) return false;
    if (!r[7]) {
        r[2] = r[5];
        *cycles = cpu_native_block(p, 0x3b7dc, 0x3b7e8);
        *cycles += cpu_native_block(p, 0x3b8b8, 0x3b8c4);
    } else {
        r[2] = 0x01c66000u;
        r[13] = 0xe1000620u;
        r[14] = 0x03000000u;
        *cycles = cpu_native_block(p, 0x3b7dc, 0x3b7fc);
        p->ovr_resume = 0x8003b7fcu;
    }
    return true;
}

/* The projection loop receives an already loaded vector. */
static bool sector_vertex_step(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, out = r[5];
    u64 step;
    if ((p->cpu.pend_reg && p->cpu.pend_reg != 14) || !event_window(p, 150) || !span(p, out, 1, 1) ||
        !span(p, r[29], 4, 4) || !span(p, r[4] + 8, 6, 4) ||
        !span(p, r[6] + 8, 8, 4) || r[11] > 255 ||
        (s32)r[6] > INT32_MAX - 20 || (s32)r[4] > INT32_MAX - 8 ||
        r[5] == INT32_MAX) return false;
    /* The camera coordinates have been shifted right by seven bits. */
    if ((s32)r[8] < -16777216 || (s32)r[8] >= 16777216 ||
        (s32)r[9] < -16777216 || (s32)r[9] >= 16777216 ||
        (s32)r[10] < -16777216 || (s32)r[10] >= 16777216) return false;
    r[2] = (((r[12] >> 16) - r[9]) << 16) | ((r[12] - r[8]) & 65535);
    if (p->cpu.pend_reg) {
        r[14] = p->cpu.pend_val;
        p->cpu.pend_reg = 0;
    }
    r[14] -= r[10];
    *cycles = cpu_native_block(p, 0x63b4c, 0x63b6c);
    if (!project_prefetched(p, &step)) {
        p->ovr_resume = 0x80063b6cu;
        return true;
    }
    *cycles += step;
    if (!r[2]) {
        u32 x = r[13] & 65535, y = r[13] >> 16;
        r[3] = y < r[16] ? 0 : 16;
        r[13] = x < r[7];
        r[2] = 0;
        *cycles += cpu_native_block(p, 0x63bb4, r[3] ? 0x63bd0 : 0x63bd4);
        *cycles += cpu_native_block(p, 0x63bd4, 0x63bf0);
    }
    psx_ram_w8(p, out, (u8)r[3]);
    if ((s32)r[11] > 0) {
        *cycles += cpu_native_block(p, 0x63bf0, 0x63bf8);
        p->ovr_resume = 0x80063b4cu;
    } else {
        r[16] = psx_ram_r32(p, r[29]);
        *cycles += cpu_native_block(p, 0x63bf0, 0x63c08) + load_time(r[29]);
        r[29] += 4;
        p->ovr_resume = 0;
    }
    return true;
}

static bool sector_vertex_list(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, frame = r[29] - 4, arg = r[4], object, src, gp = r[28] + 0x824;
    if (!fits_before_event(p, 172) || !span(p, frame, 4, 4) ||
        !span(p, arg, 29, 4) || !span(p, gp, 4, 4)) return false;
    object = psx_ram_r32(p, 0x800af6d4u);
    src = psx_ram_r32(p, arg + 4);
    if (!span(p, object + 96, 12, 4) || !span(p, src, 6, 4) ||
        psx_ram_ptr(p, frame) == psx_ram_ptr(p, 0x800af6d4u) ||
        psx_ram_ptr(p, frame) == psx_ram_ptr(p, arg + 4)) return false;
    r[29] = frame;
    psx_ram_w32(p, frame, r[16]);
    r[6] = psx_ram_r32(p, gp);
    r[5] = 0x1f80000cu;
    r[7] = 2u * p->scratch[4];
    r[16] = 2u * p->scratch[5];
    r[8] = (u32)((s32)psx_ram_r32(p, object + 96) >> 7);
    r[9] = (u32)((s32)psx_ram_r32(p, object + 100) >> 7);
    r[10] = (u32)((s32)psx_ram_r32(p, object + 104) >> 7);
    r[11] = psx_ram_r8(p, arg + 28);
    r[4] = src;
    r[15] = 0xffffe000u;
    r[12] = psx_ram_r32(p, src);
    p->cpu.pend_reg = 14;
    p->cpu.pend_val = signed_half(psx_ram_r16(p, src + 4));
    *cycles = cpu_native_block(p, 0x63af4, 0x63b4c) + 7 + load_time(gp) +
              3 * load_time(object + 96) + 2 * load_time(arg) + 2 * load_time(src);
    p->ovr_resume = 0x80063b4cu;
    return true;
}

/* Each ribbon stage ends at a call or a bounded packet boundary. The
 * original link register points to the next native stage after the call. */
static bool ribbon_call(psx *p, u64 *cycles, u32 start, u32 end, u32 callee, u32 loads)
{
    *cycles = cpu_native_block(p, start, end) + loads;
    p->cpu.r[31] = 0x80000000u | end;
    p->ovr_resume = 0x80000000u | callee;
    return true;
}

static bool ribbon_packet(psx *p, u64 *cycles, bool lower)
{
    u32 *r = p->cpu.r, sp = r[29], pc = lower ? 0x19198 : 0x190b8;
    u32 next = lower ? 0x19270 : 0x19198, a = r[18] + (lower ? 2 : 0);
    u32 b = r[21] + (lower ? 2 : 0), l = r[16] + (lower ? 16 : 0);
    u32 h = r[17] + (lower ? 16 : 0), color, addr, top, flags, cost;
    bool fallback;
    if (!fits_before_event(p, 320) || !span(p, a, 2, 1) || !span(p, b, 2, 1) ||
        !span(p, l, 16, 4) || !span(p, h, 16, 4) || !span(p, sp + 236, 4, 4))
        return false;
    flags = psx_ram_r8(p, a) | psx_ram_r8(p, a + 1) | psx_ram_r8(p, b) | psx_ram_r8(p, b + 1);
    cost = 2 * load_time(a) + 2 * load_time(b);
    if ((flags & 0xc1) != 0xc0) {
        r[2] = 0xc0;
        r[3] = flags & 0xc1;
        r[4] = psx_ram_r8(p, b + 1);
        *cycles = cpu_native_block(p, pc, pc + 48) + cost;
    } else {
        top = psx_ram_r32(p, 0x800af5f0u);
        fallback = top - 36 < psx_ram_r32(p, 0x800af5e8u);
        addr = fallback ? psx_ram_r32(p, 0x800af5e0u) : top - 36;
        if (!span(p, addr, 36, 4)) return false;
        if (!fallback) psx_ram_w32(p, 0x800af5f0u, addr);
        r[1] = 0x800b0000u;
        r[5] = addr;
        r[4] = signed_half(psx_ram_r16(p, h + 12));
        color = signed_half(psx_ram_r16(p, l + 4)) + signed_half(psx_ram_r16(p, l + 12)) +
                signed_half(psx_ram_r16(p, h + 4)) + r[4];
        psx_ram_w32(p, addr, 0x08000000u | (u32)((s32)color >> 2));
        psx_ram_w32(p, addr + 8, psx_ram_r32(p, l));
        psx_ram_w32(p, addr + 16, psx_ram_r32(p, l + 8));
        psx_ram_w32(p, addr + 24, psx_ram_r32(p, h));
        r[3] = psx_ram_r32(p, h + 8);
        if (!lower) r[8] = psx_ram_r32(p, sp + 236);
        r[2] = lower ? 0x380f0f0fu : r[8] | 0x38000000u;
        psx_ram_w32(p, addr + 28, lower ? r[2] : r[30]);
        psx_ram_w32(p, addr + 20, lower ? r[2] : r[30]);
        psx_ram_w32(p, addr + 12, r[2]);
        psx_ram_w32(p, addr + 4, r[2]);
        psx_ram_w32(p, addr + 32, r[3]);
        cost += (fallback ? 15 : 10) + 4 * (load_time(l) + load_time(h));
        if (!lower) cost += load_time(sp);
        *cycles = cpu_native_block(p, pc, pc + (fallback ? 104 : 88));
        *cycles += cpu_native_block(p, pc + 104, next) + cost;
    }
    p->ovr_resume = 0x80000000u | next;
    return true;
}

static bool ribbon_dispatch(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, pc = p->cpu.pc & 0x1fffffffu, sp = r[29], obj, i, cost;
    if (pc == 0x18ef0) sp -= 280;
    if (!fits_before_event(p, 148) || !span(p, sp, 284, 4)) return false;
    cost = load_time(sp);
    obj = psx_ram_r32(p, sp + 280);
    switch (pc) {
    case 0x18ef0:
        r[29] = sp;
        for (i = 0; i < 8; ++i) psx_ram_w32(p, sp + 240 + i * 4, r[16 + i]);
        psx_ram_w32(p, sp + 272, r[30]);
        psx_ram_w32(p, sp + 276, r[31]);
        psx_ram_w32(p, sp + 280, r[4]);
        r[16] = r[6];
        r[2] = 0x38000000u;
        p->gte.data.color = r[5] | r[2];
        r[4] = r[5] = r[6] = 32;
        return ribbon_call(p, cycles, pc, 0x18f40, 0xa4ad0, 0);
    case 0x18f40:
        r[4] = 0x800aa4a8u;
        return ribbon_call(p, cycles, pc, 0x18f4c, 0xa4aa0, 0);
    case 0x18f4c:
        r[8] = obj;
        for (i = 212; i < 224; i += 4) psx_ram_w32(p, sp + i, 0);
        psx_ram_w16(p, sp + 224, 0);
        r[4] = r[17] = obj + 60;
        return ribbon_call(p, cycles, pc, 0x18f6c, 0x1596c, cost);
    case 0x18f6c:
        r[4] = r[16];
        r[5] = r[16] = sp + 208;
        r[6] = 1;
        return ribbon_call(p, cycles, pc, 0x18f80, 0x1010c, 0);
    case 0x18f80:
        r[4] = r[16];
        return ribbon_call(p, cycles, pc, 0x18f88, 0xa4a70, 0);
    case 0x18f88:
        r[4] = r[17];
        r[5] = sp + 16;
        return ribbon_call(p, cycles, pc, 0x18f94, 0x16828, 0);
    case 0x18f94:
        if (!span(p, obj, 60, 4)) return false;
        r[17] = sp + 80; r[21] = sp + 192; r[4] = sp + 16;
        r[16] = sp + 112; r[8] = obj; r[18] = sp + 196;
        r[2] = (psx_ram_r16(p, obj) - 1u) << 4;
        r[3] = psx_ram_r32(p, obj + 52);
        r[19] = r[3] + r[2];
        return ribbon_call(p, cycles, pc, 0x18fc4, 0x1025c, cost + 2 * load_time(obj));
    case 0x18fc4:
        r[4] = r[19]; r[5] = r[17]; r[6] = r[21]; r[7] = 2;
        return ribbon_call(p, cycles, pc, 0x18fd8, 0x1016c, 0);
    case 0x18fd8:
    case 0x19078: {
        bool first = pc == 0x18fd8;
        u32 src = r[19];
        if (!span(p, src, 14, 2) || (!first && r[20] != src + 12)) return false;
        r[4] = sp + 64;
        r[5] = first ? sp + 96 : r[16] + 16;
        r[6] = first ? sp + 194 : r[18] + 2;
        r[7] = 2;
        for (i = 0; i < 4; ++i) {
            u32 v = psx_ram_r16(p, src + i * 4);
            r[first ? 2 : 3] = v;
            if (!(i & 1)) psx_ram_w16(p, sp + 66 + i * 4, 0);
            psx_ram_w16(p, sp + 64 + i * 4, (u16)v);
        }
        if (!first) psx_ram_w32(p, sp + 236, r[2]);
        return ribbon_call(p, cycles, pc, first ? 0x19014 : 0x190b8, 0x1016c, 4 * load_time(src));
    }
    case 0x19014:
        if (!span(p, obj, 60, 4)) return false;
        r[8] = obj;
        r[19] = psx_ram_r32(p, obj + 52);
        r[2] = psx_ram_r32(p, obj + 56);
        r[4] = r[2] + 8 * psx_ram_r16(p, obj) - 8;
        return ribbon_call(p, cycles, pc, 0x19038, 0x18d8c, cost + 3 * load_time(obj));
    case 0x19038:
        if (!span(p, obj, 60, 4)) return false;
        r[8] = obj;
        r[30] = r[2];
        r[22] = psx_ram_r16(p, obj);
        r[23] = psx_ram_r32(p, obj + 56);
        r[2] = r[22] - signed_half(psx_ram_r16(p, obj + 2));
        psx_ram_w32(p, sp + 232, r[2]);
        if (r[22]) r[20] = r[19] + 12;
        *cycles = cpu_native_block(p, pc, r[22] ? 0x1905c : 0x19058) + cost + 3 * load_time(obj);
        p->ovr_resume = r[22] ? 0x8001905cu : 0x800192d8u;
        return true;
    case 0x1905c:
        r[4] = r[19]; r[5] = r[16]; r[6] = r[18]; r[7] = 2;
        return ribbon_call(p, cycles, pc, 0x19070, 0x1016c, 0);
    case 0x19070:
        r[4] = r[23];
        return ribbon_call(p, cycles, pc, 0x19078, 0x18d8c, 0);
    case 0x190b8: case 0x19198:
        return ribbon_packet(p, cycles, pc == 0x19198);
    case 0x19270:
        r[8] = psx_ram_r32(p, sp + 232);
        r[2] = r[17];
        if (r[8] != r[22]) {
            *cycles = cpu_native_block(p, pc, 0x19280) + cost;
            p->ovr_resume = 0x800192acu;
            return true;
        }
        r[8] = obj;
        r[4] = obj + 4; r[5] = r[16] + 32; r[6] = r[18] + 4; r[7] = 6;
        return ribbon_call(p, cycles, pc, 0x19298, 0x1016c, 2 * cost);
    case 0x19298:
        r[4] = r[16]; r[5] = r[18]; r[6] = 0x8f8f;
        return ribbon_call(p, cycles, pc, 0x192a8, 0x18dac, 0);
    case 0x192a8: case 0x192ac:
        if (pc == 0x192a8) r[2] = r[17];
        r[17] = r[16]; r[16] = r[2];
        r[2] = r[21]; r[21] = r[18]; r[18] = r[2];
        r[30] = psx_ram_r32(p, sp + 236);
        --r[22]; r[20] += 16; r[19] += 16; r[23] += 8;
        *cycles = cpu_native_block(p, pc, 0x192d8) + cost;
        p->ovr_resume = (s32)r[22] > 0 ? 0x8001905cu : 0x800192d8u;
        return true;
    case 0x192d8:
        r[31] = psx_ram_r32(p, sp + 276);
        r[30] = psx_ram_r32(p, sp + 272);
        for (i = 0; i < 8; ++i) r[16 + i] = psx_ram_r32(p, sp + 240 + i * 4);
        r[29] = sp + 280;
        *cycles = cpu_native_block(p, pc, 0x1930c) + 10 * cost;
        return true;
    default: return false;
    }
}

/* The descending packet arenas write at most 92 bytes per face.
 * Save only the actual destination if timing requires a speculative step. */
typedef struct {
    u8 *target;
    u8 bytes[92];
    u32 size;
} packet_backup;

static void save_packet(packet_backup *backup, psx *p, u32 addr, u32 size)
{
    if (!backup) return;
    backup->target = psx_ram_ptr(p, addr);
    backup->size = size;
    memcpy(backup->bytes, backup->target, size);
}

/* Build a textured or untextured polygon packet in the descending arena. */
static bool strip_face(psx *p, u64 *cycles, packet_backup *backup)
{
    u32 *r = p->cpu.r, i, face = r[17], pos[4], xy[4], colors[4], indices, ids;
    u32 any = 0, common = 255, end = 0x63d14, cost, uv, page, tail, bytes, out, cmd;
    bool tri, textured, flat, overflow;
    s32 depth = 0;
    if (!span(p, face, 20, 4) ||
        r[24] != face + 16 || r[19] != 0x1f80000c || !span(p, r[25], 1024, 4))
        return false;
    indices = psx_ram_r32(p, face);
    ids = psx_ram_r32(p, face + 4);
    uv = psx_ram_r32(p, face + 8);
    page = psx_ram_r32(p, face + 12);
    tail = psx_ram_r32(p, face + 16);
    for (i = 0; i < 4; ++i) {
        u32 index = (indices >> (8 * i)) & 255;
        u32 flags = p->scratch[12 + index];
        pos[i] = r[18] + 20 * index;
        if (!span(p, pos[i], 14, 4)) return false;
        any |= flags;
        common &= flags;
    }
    tri = pos[2] == pos[3];
    textured = uv >> 16;
    flat = textured && (page & 0x08000000u);
    bytes = (flat ? 32 : textured ? 40 : 28) + (tri ? 0 : textured && !flat ? 12 : 8);
    out = r[8] - bytes;
    overflow = out < r[16];
    if (overflow) out = r[7];
    if (!span(p, out, bytes, 4)) return false;
    cost = load_time(face) + 4;
    if (any & 32) goto rejected;
    end = 0x63d20;
    if (common & 30) goto rejected;
    for (i = 0; i < 4; ++i) {
        xy[i] = psx_ram_r32(p, pos[i] + 8);
        cost += load_time(pos[i]);
    }
    clip_begin(p, xy[0], xy[1], xy[3]);
    end = 0x63d60;
    cost += 8;
    if ((s32)winding(p, r[22]) <= 0) {
        end = 0x63d68;
        if (!tri) goto rejected;
        p->gte.data.screen[0] = xy[2];
        cost += 8;
        end = 0x63d90;
        if ((s32)winding(p, r[22]) >= 0) goto rejected;
    }
    *cycles = cpu_native_block(p, 0x63c70, end) + cost;
    *cycles += cpu_native_block(p, 0x63d90, textured ? 0x63db0 : 0x63da4);
    if (textured && flat) {
        *cycles += cpu_native_block(p, 0x63db0, tri ? 0x63db8 : overflow ? 0x63dc8 : 0x63dd0);
        if (tri) *cycles += cpu_native_block(p, 0x63dd0, overflow ? 0x63de8 : 0x63de0);
        else if (overflow) *cycles += cpu_native_block(p, 0x63e18, 0x63e20);
    } else {
        u32 pc = textured ? 0x63de8 : 0x63e20;
        *cycles += cpu_native_block(p, pc, pc + 8);
        pc += tri ? 32 : 8;
        *cycles += cpu_native_block(p, pc, pc + (overflow ? 24 : 16));
    }
    save_packet(backup, p, out, bytes);
    if (!overflow) r[8] = out;
    *cycles += cpu_native_block(p, !overflow && (!flat || tri) ? 0x63e58 : 0x63e5c,
                                !textured ? 0x63e80 : flat ? 0x63ed0 : 0x63e9c);
    if (flat) *cycles += cpu_native_block(p, tri ? 0x63ee8 : 0x63ed0, tri ? 0x63ef8 : 0x63ee8);
    else if (textured) {
        *cycles += cpu_native_block(p, 0x63ef8, tri ? 0x63f50 : 0x63f78);
        if (tri) *cycles += cpu_native_block(p, 0x63f78, 0x63f88);
    } else {
        *cycles += cpu_native_block(p, 0x63f88, tri ? 0x63fc8 : 0x63fec);
        if (tri) *cycles += cpu_native_block(p, 0x63fec, 0x63ff8);
    }
    *cycles += (3 + textured) * load_time(face) + (flat ? 1 : tri ? 3 : 4) * load_time(r[25]);
    for (i = 0; i < 4; ++i) {
        colors[i] = psx_ram_r32(p, r[25] + 4 * ((ids >> (i * 8)) & 255));
        depth += (s16)psx_ram_r16(p, pos[i] + 12);
        *cycles += load_time(pos[i]);
    }
    cmd = (flat ? 0x24u : textured ? 0x34u : 0x30u) | (tri ? 0 : 8);
    if (textured) cmd |= (uv >> 31) << 1;
    for (i = 0; i < (tri ? 3u : 4u); ++i) {
        u32 vertex = out + 8 + i * (textured && !flat ? 12 : 8);
        if (!flat && i) psx_ram_w32(p, vertex - 4, colors[i]);
        psx_ram_w32(p, vertex, xy[i < 2 ? i : 5 - i]);
        if (textured) {
            if (!i) psx_ram_w32(p, vertex + 4, uv & 0x7fffffffu);
            else if (i == 1) psx_ram_w32(p, vertex + 4, page & ~0x08000000u);
            else psx_ram_w16(p, vertex + 4, (u16)(i == 2 ? tail >> 16 : tail));
        }
    }
    psx_ram_w32(p, out + 4, colors[0] | (cmd << 24));
    psx_ram_w32(p, out, ((bytes / 4 - 1) << 24) | (u32)(32768 + (depth >> 2)));
    *cycles += cpu_native_block(p, 0x63ff8, 0x64034);
    goto advance;
rejected:
    *cycles = cpu_native_block(p, 0x63c70, end) + cost;
advance:
    *cycles += cpu_native_block(p, 0x64034, 0x64044);
    r[17] += 20;
    r[24] += 20;
    r[2] = r[17] < r[23];
    p->ovr_resume = r[2] ? 0x80063c70u : 0x80064044u;
    return true;
}

static bool strip_start(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, sp = r[29] - 32, global = r[28], ptr, i;
    if (!fits_before_event(p, 144) || !span(p, sp, 32, 4) ||
        !span(p, global + 0x7f4, 52, 4)) return false;
    ptr = psx_ram_r32(p, global + 0x7f4);
    if (!span(p, ptr, 4, 4)) return false;
    for (i = 0; i < 8; ++i) psx_ram_w32(p, sp + 4 * i, r[16 + i]);
    r[29] = sp;
    r[8] = psx_ram_r32(p, 0x800af5f0u);
    r[16] = psx_ram_r32(p, 0x800af5e8u);
    r[17] = r[4];
    r[18] = psx_ram_r32(p, global + 0x824);
    r[19] = 0x1f80000c;
    r[22] = r[7];
    r[23] = r[5];
    r[7] = psx_ram_r32(p, 0x800af5e0u);
    r[25] = psx_ram_r32(p, ptr);
    r[2] = ptr;
    r[3] = r[4] < r[5];
    if (r[3]) r[24] = r[4] + 16;
    *cycles = cpu_native_block(p, 0x63c08, r[3] ? 0x63c70 : 0x63c6c) +
              15 + 2 * load_time(global + 0x7f4) + load_time(ptr);
    p->ovr_resume = r[3] ? 0x80063c70u : 0x80064044u;
    return true;
}

static bool strip_finish(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, sp = r[29], i;
    if (!fits_before_event(p, 106) || !span(p, sp, 32, 4)) return false;
    r[1] = 0x800b0000u;
    psx_ram_w32(p, 0x800af5f0u, r[8]);
    for (i = 0; i < 8; ++i) r[16 + i] = psx_ram_r32(p, sp + 4 * i);
    r[29] += 32;
    *cycles = cpu_native_block(p, 0x64044, 0x64078) + 8 * load_time(sp);
    return true;
}

static bool mesh_start(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, sp = r[29] - 40, src = r[4], global = r[28] + 0x488;
    u32 object, data, list, flags, i;
    if (!fits_before_event(p, 185) || !span(p, sp, 40, 4) ||
        !span(p, src, 75, 4) || !span(p, global, 4, 4)) return false;
    object = psx_ram_r32(p, src) + 36;
    data = psx_ram_r32(p, global);
    if (!span(p, object, 4, 4) || !span(p, data + 0x980, 4, 4)) return false;
    list = psx_ram_r32(p, object);
    if (!span(p, list, 4, 4)) return false;
    for (i = 0; i < 8; ++i) psx_ram_w32(p, sp + 4 * i, r[16 + i]);
    psx_ram_w32(p, sp + 32, r[30]);
    psx_ram_w32(p, sp + 36, r[31]);
    r[29] = sp;
    r[31] = psx_ram_r32(p, 0x800af5f0u);
    r[30] = psx_ram_r32(p, 0x800af5e8u);
    r[18] = 0x1f80000c;
    r[19] = psx_ram_r32(p, data + 0x980);
    r[20] = data + 0xb18;
    r[22] = psx_ram_r32(p, list);
    r[23] = list + 4;
    flags = psx_ram_r8(p, src + 74);
    r[2] = flags & 64;
    r[4] = r[6] ? flags >> 7 : flags;
    r[8] = data;
    r[9] = list;
    *cycles = 10 + load_time(src) + load_time(src + 74) + load_time(object) +
              load_time(global) + load_time(list) + load_time(data + 0x980);
    if (r[6] && r[2]) {
        u32 page = psx_ram_r32(p, 0x800af910u + 4 * (flags >> 7));
        r[4] = page;
        r[8] = 0xffff0000u;
        r[11] = 0x800af910u;
        r[21] = data + 0x800;
        r[16] = page << 16;
        r[17] = page & 0xffff0000u;
        *cycles += 5;
    }
    *cycles += cpu_native_block(p, 0x15b74, !r[6] ? 0x15be0 : !r[2] ? 0x15be8 : 0x15c0c);
    p->ovr_resume = 0x80015c0cu;
    return true;
}

static bool mesh_face(psx *p, u64 *cycles, packet_backup *backup)
{
    u32 *r = p->cpu.r, face = r[23], flags, indices, ids, xy[4], pos[4], col[4], tex[4];
    u32 i, out, cost, end = 0x15c74, any = 0, tail, tag;
    s32 depth = 0;
    bool tri, gouraud, overlay, indexed;
    if (!span(p, face, 24, 4) ||
        r[18] != 0x1f80000cu || (s32)face > INT32_MAX - 24) return false;
    indices = psx_ram_r32(p, face + 16);
    flags = psx_ram_r32(p, face);
    ids = psx_ram_r32(p, face + 20);
    tail = psx_ram_r32(p, face + 12);
    gouraud = !!(flags & 16);
    indexed = !!(flags & 0x20000u);
    overlay = gouraud && r[6] && (flags & 0x10000u);
    for (i = 0; i < 4; ++i) {
        u32 index = (indices >> (8 * i)) & 255;
        pos[i] = r[19] + 8 * index;
        if (!span(p, pos[i], 6, 4)) return false;
        any |= p->scratch[12 + index];
        xy[i] = psx_ram_r32(p, pos[i]);
    }
    tri = pos[2] == pos[3];
    if (any == 192 && r[31] - 92 >= r[30]) {
        if (!span(p, r[31] - 92, 92, 4) ||
            ((gouraud || indexed) && !span(p, r[20], 1024, 4)) ||
            (overlay && !span(p, r[21], 512, 2))) return false;
    }
    --r[22];
    cost = load_time(face) + 4 + load_time(pos[0]);
    r[2] = any;
    if (any & 1) goto rejected;
    end = 0x15c7c;
    if (any != 192) goto rejected;
    cost += load_time(pos[1]) + load_time(pos[2]) + load_time(pos[3]) + load_time(face) + 8;
    clip_begin(p, xy[0], xy[1], xy[3]);
    r[4] = winding(p, r[5]);
    if (r[31] - 92 < r[30]) {
        *cycles = cpu_native_block(p, 0x15c0c, 0x15cb8) + cost;
        p->ovr_resume = 0x80015f10u;
        return true;
    }
    r[2] = flags & 16;
    cost += load_time(pos[0] + 4);
    end = 0x15cd0;
    if ((s32)r[4] <= 0) {
        p->gte.data.screen[0] = xy[2];
        end = 0x15cdc;
        if (tri) goto rejected;
        cost += 8;
        r[4] = winding(p, r[5]);
        end = 0x15cf8;
        if ((s32)r[4] >= 0) {
            cost += load_time(pos[1] + 4);
            goto rejected;
        }
    }
    *cycles = cpu_native_block(p, 0x15c0c, end) + cost;
    *cycles += cpu_native_block(p, end == 0x15cf8 ? 0x15cf8 : 0x15cf4, 0x15d1c) + 4 * load_time(face);
    for (i = 0; i < 4; ++i) {
        u32 id = (ids >> (i * 8)) & 255;
        if (i) *cycles += load_time(pos[i] + 4);
        depth += (s16)psx_ram_r16(p, pos[i] + 4);
        if (gouraud || indexed) col[i] = psx_ram_r32(p, r[20] + 4 * id);
        if (overlay) tex[i] = psx_ram_r16(p, r[21] + 2 * id);
    }
    tag = (u32)depth >> 2;
    out = r[31] - (gouraud ? (tri ? 40 : 52) : (tri ? 32 : 40));
    save_packet(backup, p, r[31] - 92, 92);
    r[31] = out;
    psx_ram_w32(p, out, tag | ((gouraud ? (tri ? 9u : 12u) : (tri ? 7u : 9u)) << 24));
    psx_ram_w32(p, out + 4, (flags << 24) | (gouraud || indexed ? col[0] : ids >> 8));
    for (i = 0; i < (tri ? 3u : 4u); ++i) {
        u32 dst = out + 8 + i * (gouraud ? 12 : 8), v = i < 2 ? i : 5 - i;
        if (gouraud && i) psx_ram_w32(p, dst - 4, col[v]);
        psx_ram_w32(p, dst, xy[v]);
        if (i < 2) psx_ram_w32(p, dst + 4, psx_ram_r32(p, face + 4 + i * 4));
        else psx_ram_w16(p, dst + 4, (u16)(i == 2 ? tail >> 16 : tail));
    }
    if (gouraud) {
        *cycles += cpu_native_block(p, 0x15d1c, tri ? 0x15d24 : 0x15d34);
        *cycles += cpu_native_block(p, tri ? 0x15d34 : 0x15d38, !r[6] ? 0x15d74 : !overlay ? 0x15d84 : tri ? 0x15d8c : 0x15db4);
        r[2] = tail >> 16;
        if (overlay) {
            *cycles += cpu_native_block(p, tri ? 0x15db4 : 0x15dbc, 0x15e28) + (u64)(tri ? 3 : 4) * load_time(r[21]);
            r[31] -= tri ? 32 : 40;
            out = r[31];
            psx_ram_w32(p, out, tag | (tri ? 0x07000000u : 0x09000000u));
            psx_ram_w32(p, out + 4, (tri ? 0x26000000u : 0x2e000000u) | (r[6] << ((flags >> 18) & 1)));
            for (i = 0; i < (tri ? 3u : 4u); ++i) {
                u32 dst = out + 8 + i * 8, v = i < 2 ? i : 5 - i;
                psx_ram_w32(p, dst, xy[v]);
                if (i < 2) psx_ram_w32(p, dst + 4, tex[v] | r[17 - i]);
                else psx_ram_w16(p, dst + 4, (u16)tex[v]);
            }
        }
        *cycles += cpu_native_block(p, 0x15e28, tri ? 0x15e78 : 0x15e88) + (u64)(tri ? 3 : 4) * load_time(r[20]);
    } else {
        *cycles += cpu_native_block(p, 0x15e88, tri ? 0x15e90 : 0x15ea0);
        *cycles += cpu_native_block(p, tri ? 0x15ea0 : 0x15ea4, indexed ? 0x15ee0 : 0x15ed0);
        *cycles += cpu_native_block(p, 0x15ee0, tri ? 0x15f04 : 0x15f08);
        if (indexed) *cycles += load_time(r[20]);
        r[2] = indexed ? r[20] + 4 * (ids & 255) : ids;
    }
    goto advance;
rejected:
    *cycles = cpu_native_block(p, 0x15c0c, end) + cost;
advance:
    r[23] += 24;
    *cycles += cpu_native_block(p, 0x15f08, 0x15f10);
    p->ovr_resume = (s32)r[22] > 0 ? 0x80015c0cu : 0x80015f10u;
    return true;
}

static bool emit_packet(psx *p, u64 *cycles, bool mesh)
{
    packet_backup backup;
    psx_cpu cpu;
    psx_gte gte;
    u32 phase;
    bool ok;
    if (!fits_before_event(p, 12)) return false;
    if (event_window(p, mesh ? 640 : 560))
        return mesh ? mesh_face(p, cycles, NULL) : strip_face(p, cycles, NULL);
    backup.size = 0;
    cpu = p->cpu;
    gte = p->gte;
    phase = p->oc_count;
    ok = mesh ? mesh_face(p, cycles, &backup) : strip_face(p, cycles, &backup);
    if (ok && *cycles < p->next_event - p->cycles) return true;
    if (backup.size) memcpy(backup.target, backup.bytes, backup.size);
    p->cpu = cpu;
    p->gte = gte;
    p->oc_count = phase;
    p->ovr_resume = 0;
    *cycles = 0;
    return false;
}

static bool strip_packet(psx *p, u64 *cycles)
{
    return emit_packet(p, cycles, false);
}

static bool mesh_packet(psx *p, u64 *cycles)
{
    return emit_packet(p, cycles, true);
}

static bool mesh_finish(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, sp = r[29], i;
    if (!fits_before_event(p, 128) || !span(p, sp, 40, 4)) return false;
    r[1] = 0x800b0000u;
    psx_ram_w32(p, 0x800af5f0u, r[31]);
    for (i = 0; i < 8; ++i) r[16 + i] = psx_ram_r32(p, sp + 4 * i);
    r[30] = psx_ram_r32(p, sp + 32);
    r[31] = psx_ram_r32(p, sp + 36);
    r[29] += 40;
    *cycles = cpu_native_block(p, 0x15f10, 0x15f4c) + 10 * load_time(sp);
    return true;
}

/* Prepare a local position, transform it, then classify the projected
 * coordinates. The three sites differ in storage and rejection targets. */
static bool camera_relative(psx *p, u64 *cycles, u32 pc, u32 stack_offset,
                            u32 object, u32 rejected, bool indirect)
{
    u32 *r = p->cpu.r, vertex = r[29] + stack_offset;
    u32 camera, position, end = pc + (indirect ? 184 : 172), i;
    u64 cost;
    if (!fits_before_event(p, 224) || !span(p, vertex, 12, 4)) return false;
    camera = psx_ram_r32(p, 0x800af6d4u) + 0x60;
    if (indirect) {
        u32 field = object + 16;
        if (r[20] != vertex || !span(p, field, 4, 4)) return false;
        /* Refuse stack aliases that could change the repeated pointer read. */
        if (load_time(field) == load_time(vertex) &&
            (psx_ram_ptr(p, field) == psx_ram_ptr(p, vertex) ||
             psx_ram_ptr(p, field) == psx_ram_ptr(p, vertex + 4))) return false;
        position = psx_ram_r32(p, field) + 0x58;
    } else position = object + 0x28;
    if (!span(p, position, 12, 4) || !span(p, camera, 12, 4)) return false;
    for (i = 0; i < 3; ++i) {
        u32 delta = psx_ram_r32(p, position + 4 * i) - psx_ram_r32(p, camera + 4 * i);
        psx_ram_w16(p, vertex + 2 * i, (u16)(delta >> 4));
    }
    if (!indirect) r[6] = vertex;
    transform_short(p, vertex, vertex, true);
    r[12] = gte_read_ctrl(&p->gte, 31);
    r[13] = p->gte.data.ir[2];
    r[14] = p->gte.data.ir[3];
    psx_ram_w32(p, vertex + 8, r[12]);
    r[4] = 0x01c66000u;
    r[2] = 0u - (u16)r[13];
    r[3] = r[12] & r[4];
    psx_ram_w16(p, vertex + 2, (u16)r[2]);
    cost = 5 + 8 + 4 * load_time(vertex) + 3 * (load_time(position) + load_time(camera));
    if (indirect) cost += 3 * load_time(object + 16);
    *cycles = cpu_native_block(p, pc, end) + cost;
    p->ovr_resume = r[3] ? rejected : 0x80000000u + end;
    return true;
}

static bool camera_relative_b(psx *p, u64 *cycles)
{
    return camera_relative(p, cycles, 0x397e8, 0x40, p->cpu.r[16], 0x80039a10u, true);
}

/* Visibility list update. Each helper stops before an external call, a
 * scheduler boundary or a branch target shared with another path. */
static bool visibility_next(psx *p, u64 *cycles, u32 first, u32 end, u32 loads, u32 next)
{
    *cycles = cpu_native_block(p, first, end) + loads;
    p->ovr_resume = 0x80000000u | next;
    return true;
}

static bool visibility_start(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, sp = r[29] - 104, i;
    if (!fits_before_event(p, 64) || !span(p, sp, 104, 4)) return false;
    r[29] = sp;
    r[4] = 0;
    r[5] = sp + 16;
    psx_ram_w32(p, sp + 100, r[31]);
    for (i = 0; i < 5; ++i) psx_ram_w32(p, sp + 80 + 4*i, r[16+i]);
    r[31] = 0x8003960cu;
    return visibility_next(p, cycles, 0x395e4, 0x3960c, 0, 0x35914);
}

static bool visibility_second(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r;
    if (!fits_before_event(p, 64)) return false;
    r[2] = psx_ram_r8(p, 0x800af708u);
    r[18] = 0;
    if (!r[2]) return visibility_next(p, cycles, 0x3960c, 0x39620, 5, 0x3962c);
    r[4] = 1;
    r[5] = r[29] + 32;
    r[31] = 0x8003962cu;
    return visibility_next(p, cycles, 0x3960c, 0x3962c, 5, 0x35914);
}

static bool visibility_head(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, head = r[28] + 336;
    if (!fits_before_event(p, 48) || !span(p, head, 4, 4)) return false;
    r[16] = psx_ram_r32(p, head);
    r[20] = r[29] + 64;
    if (r[16]) r[4] = 0x800b0000u;
    return visibility_next(p, cycles, 0x3962c, r[16] ? 0x39640 : 0x3963c,
                           load_time(head), r[16] ? 0x39640 : 0x39a5c);
}

static bool visibility_item(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, node = r[16], slot, table = r[4] + 0x2320;
    if (!fits_before_event(p, 64) || !span(p, node, 12, 4)) return false;
    slot = table + (psx_ram_r32(p, node + 8) << 10);
    if (!span(p, slot + 4 * psx_ram_r8(p, node + 4), 4, 4)) return false;
    r[4] = table;
    r[3] = slot;
    r[2] = slot + 4 * psx_ram_r8(p, node + 4);
    r[17] = psx_ram_r32(p, r[2]);
    r[19] = psx_ram_r32(p, node);
    return visibility_next(p, cycles, 0x39640, 0x3966c, 3 * load_time(node) + load_time(r[2]),
                           r[17] ? 0x3966c : 0x39a50);
}

static bool visibility_owner(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, node = r[16], object, tag, id, link = r[18] ? r[18] : r[28] + 336;
    if (!fits_before_event(p, 96) || !span(p, node, 24, 4)) return false;
    object = psx_ram_r32(p, node + 16);
    if (!object) {
        r[4] = 0;
        return visibility_next(p, cycles, 0x3966c, 0x3967c, load_time(node), 0x396f8);
    }
    if (!span(p, object + 12, 4, 4)) return false;
    tag = psx_ram_r32(p, object + 12);
    id = psx_ram_r32(p, node + 20);
    if (id != tag && !span(p, link, 4, 4)) return false;
    r[4] = object;
    r[3] = tag;
    r[2] = id;
    if (id == tag)
        return visibility_next(p, cycles, 0x3966c, 0x39690, 2*load_time(node)+load_time(object+12), 0x396b8);
    psx_ram_w32(p, link, r[19]);
    psx_ram_w32(p, node, 0);
    r[4] = node;
    r[31] = 0x800396b0u;
    *cycles = cpu_native_block(p, 0x3966c, r[18] ? 0x396a0 : 0x39698);
    *cycles += cpu_native_block(p, r[18] ? 0x396a4 : 0x396a0, 0x396b0);
    *cycles += 2 * load_time(node) + load_time(object + 12);
    p->ovr_resume = 0x8001745cu;
    return true;
}

/* Resolve the origin from the owner, its attachment, or the table.
 * The second view repeats the same calculation with the other camera. */
static bool visibility_delta(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, start = p->cpu.pc & 0x1fffffu, node = r[16], sp = r[29];
    bool second = start == 0x39900;
    u32 base = second ? 0x39950 : 0x396f8, out = sp + 48, view = sp + (second ? 32 : 16);
    u32 owner, attachment = 0, source, i, loads = 0;
    bool attached = false;
    if (!fits_before_event(p, 192) || !span(p, sp, 60, 4) || !span(p, node, 28, 4)) return false;
    if (load_time(node) == load_time(out)) {
        u32 mask = load_time(node) == 5 ? PSX_RAM_SIZE - 1 : PSX_SCRATCH_SIZE - 1;
        if (((node + 16 - out) & mask) < 8 || ((node + 24 - out) & mask) < 8) return false;
    }
    owner = second ? psx_ram_r32(p, node + 16) : (start == 0x396b8 ? r[4] : 0);
    if (second) loads += load_time(node);
    if (owner) {
        if (owner != psx_ram_r32(p, node + 16)) return false;
        source = owner + 88;
        loads += 2 * load_time(node);
    } else {
        attachment = psx_ram_r32(p, node + 24);
        loads += load_time(node);
        if (attachment) {
            if (!span(p, attachment + 73, 1, 1)) return false;
            attached = (psx_ram_r8(p, attachment + 73) & 4) != 0;
            loads += load_time(attachment + 73);
        }
        source = attached ? attachment + 16 : r[17] + 8;
        if (attached) loads += 2 * load_time(node);
    }
    if (!span(p, source, 12, 4)) return false;
    for (i = 0; i < 3; ++i) {
        r[3] = psx_ram_r32(p, view + 4*i);
        r[2] = psx_ram_r32(p, source + 4*i) - r[3];
        psx_ram_w32(p, out + 4*i, r[2]);
    }
    *cycles = loads + 3 * (load_time(source) + load_time(view));
    if (owner) *cycles += cpu_native_block(p, start, base);
    else {
        if (second) *cycles += cpu_native_block(p, start, start + 16);
        *cycles += cpu_native_block(p, base, base + (attached ? 100 : attachment ? 36 : 16));
        if (!attached) *cycles += cpu_native_block(p, base + 100, base + 156);
    }
    *cycles += cpu_native_block(p, base + 156, base + (second ? 168 : 160));
    if (second) {
        r[4] = out;
        r[31] = 0x800399f8u;
    }
    p->ovr_resume = second ? 0x80019608u : 0x80039798u;
    return true;
}

static bool visibility_classify(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, flags, object = 0, loads;
    if (!fits_before_event(p, 128) || !span(p, r[17]+50, 2, 2)) return false;
    flags = psx_ram_r16(p, r[17]+50);
    loads = load_time(r[17]+50);
    if (!(flags & 0x4000)) {
        if (!span(p, r[16]+16, 4, 4)) return false;
        object = psx_ram_r32(p, r[16]+16);
        loads += load_time(r[16]+16);
        if (object && (flags & 0x400) && !span(p, object+122, 1, 1)) return false;
    }
    r[3] = flags;
    r[18] = 0;
    if (flags & 0x4000) {
        r[2] = 0x4000;
        return visibility_next(p, cycles, 0x39798, 0x397ac, loads, 0x39a0c);
    }
    r[4] = object;
    r[2] = flags & 0x400;
    if (!object) return visibility_next(p, cycles, 0x39798, 0x397bc, loads, 0x398cc);
    if (flags & 0x400) {
        r[2] = psx_ram_r8(p, object+122);
        r[18] = r[2] & 10;
        return visibility_next(p, cycles, 0x39798, 0x397d0, loads+load_time(object+122), 0x39a10);
    }
    r[2] = flags & 8;
    *cycles = cpu_native_block(p, 0x39798, 0x397c4) + loads;
    *cycles += cpu_native_block(p, 0x397d0, r[2] ? 0x397e8 : 0x397d8);
    if (r[2]) {
        r[4] = psx_ram_r32(p, 0x800af6d4u) + 12;
        r[31] = 0x800397e8u;
        *cycles += 5;
    }
    p->ovr_resume = r[2] ? 0x8001032cu : 0x800398ccu;
    return true;
}

static bool visibility_bounds(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, field = r[16]+16, object;
    if (!fits_before_event(p, 48) || !span(p, field, 4, 4)) return false;
    object = psx_ram_r32(p, field);
    if (!span(p, object + 112, 4, 4)) return false;
    r[2] = object;
    r[5] = psx_ram_r32(p, object + 112);
    r[4] = r[20];
    r[31] = 0x800398b4u;
    return visibility_next(p, cycles, 0x398a0, 0x398b4, load_time(field)+load_time(object+112), 0x193e0);
}

static bool visibility_bounds_result(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r;
    if (!fits_before_event(p, 40)) return false;
    r[2] &= 255;
    r[3] = 2;
    if (r[2] == 2) r[18] = 1;
    return visibility_next(p, cycles, 0x398b4, r[2] == 2 ? 0x398cc : 0x398c4, 0, 0x39a10);
}

static bool visibility_distance(psx *p, u64 *cycles)
{
    if (!fits_before_event(p, 32)) return false;
    p->cpu.r[4] = p->cpu.r[29]+48;
    p->cpu.r[31] = 0x800398d4u;
    return visibility_next(p, cycles, 0x398cc, 0x398d4, 0, 0x19608);
}

static bool visibility_distance_result(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r;
    if (!fits_before_event(p, 64)) return false;
    r[3] = (s32)r[2] > 131071;
    if (!r[3]) r[18] = 1;
    r[2] = psx_ram_r8(p, 0x800af708u);
    *cycles = cpu_native_block(p, 0x398d4, r[3] ? 0x398e8 : 0x398ec);
    *cycles += cpu_native_block(p, 0x398ec, 0x39900) + 5;
    p->ovr_resume = r[2] ? 0x80039900u : 0x80039a10u;
    return true;
}

static bool visibility_second_result(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r;
    if (!fits_before_event(p, 40)) return false;
    r[3] = (s32)r[2] > 131071;
    if (!r[3]) r[18] = 1;
    return visibility_next(p, cycles, 0x399f8, r[3] ? 0x39a0c : 0x39a10, 0, 0x39a10);
}

static bool visibility_toggle(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, first = p->cpu.pc & 0x1fffffu, flag = r[16]+28;
    bool visible;
    if (!fits_before_event(p, 96) || !span(p, flag, 1, 1)) return false;
    visible = first == 0x39a0c || r[18] != 0;
    r[2] = psx_ram_r8(p, flag) & 1;
    r[18] = r[16];
    *cycles = cpu_native_block(p, first, r[2] ? 0x39a2c : 0x39a24) + load_time(flag);
    if (!r[2]) *cycles += cpu_native_block(p, 0x39a3c, 0x39a44);
    if (r[2] == (u32)visible) p->ovr_resume = 0x80039a50u;
    else {
        r[4] = r[16];
        r[31] = visible ? 0x80039a4cu : 0x80039a34u;
        p->ovr_resume = visible ? 0x80039474u : 0x800394f8u;
        *cycles += visible ? cpu_native_block(p, 0x39a44, 0x39a4c) : cpu_native_block(p, 0x39a2c, 0x39a34);
    }
    return true;
}

static bool visibility_advance(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, first = p->cpu.pc & 0x1fffffu;
    if (!fits_before_event(p, 48)) return false;
    if (first == 0x39a34 || first == 0x39a4c) r[18] = r[16];
    r[16] = r[19];
    r[4] = 0x800b0000u;
    if (first == 0x396b0)
        *cycles = cpu_native_block(p, first, 0x396b8) + cpu_native_block(p, 0x39a54, 0x39a5c);
    else if (first == 0x39a34)
        *cycles = cpu_native_block(p, first, 0x39a3c) + cpu_native_block(p, 0x39a50, 0x39a5c);
    else *cycles = cpu_native_block(p, first, 0x39a5c);
    p->ovr_resume = r[16] ? 0x80039640u : 0x80039a5cu;
    return true;
}

static bool visibility_finish(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, sp = r[29], i;
    if (!fits_before_event(p, 80) || !span(p, sp, 104, 4)) return false;
    r[31] = psx_ram_r32(p, sp+100);
    for (i = 0; i < 5; ++i) r[16+i] = psx_ram_r32(p, sp + 80 + 4*i);
    r[29] += 104;
    *cycles = cpu_native_block(p, 0x39a5c, 0x39a80) + 6 * load_time(sp);
    return true;
}

/* Busy waits observe RAM changed by device events. Batch complete iterations
 * and preserve the final partial iteration at the event boundary. The first pass pays cache misses,
 * subsequent passes touch the same lines. */
static bool poll_window(const psx *p)
{
    return !p->cpu.pend_reg && !(p->cpu.cop0[C0_SR] & 0x10000u) &&
           p->cycles_per_instr == 1 && p->cpu_overclock <= 1 &&
           p->next_event > p->cycles && p->next_event != UINT64_MAX;
}

/* At the end of a batch the same cache lines are still resident. Stop
 * before any branch whose delay slot would straddle the event. A load
 * finishing exactly at the boundary must remain pending for the next op. */
static void finish_flag_poll(psx *p, u64 room, u64 *cycles)
{
    p->cpu.r[2] = 0x800b0000u;
    if (room < 7) {
        *cycles = 1;
        p->ovr_resume = 0x8001a3acu;
    } else if (room == 7) {
        p->cpu.pend_reg = 2;
        p->cpu.pend_val = psx_ram_r8(p, 0x800af720u);
        *cycles = 7;
        p->ovr_resume = 0x8001a3b0u;
    } else {
        p->cpu.r[2] = psx_ram_r8(p, 0x800af720u);
        *cycles = 8;
        p->ovr_resume = 0x8001a3b4u;
    }
}

static void finish_counter_poll(psx *p, u32 slot, u32 remaining, u64 room, u64 *cycles)
{
    u32 *r = p->cpu.r;
    u32 read = 1 + load_time(slot), branch = 2 * read + 6;
    u32 tick = psx_ram_r32(p, 0x800adad0u);
    if (room == read) {
        p->cpu.pend_reg = 2;
        p->cpu.pend_val = remaining;
        *cycles = read;
        p->ovr_resume = 0x800a0b34u;
    } else if (room <= read + 2) {
        r[2] = room == read + 1 ? remaining : remaining - 1;
        *cycles = room;
        p->ovr_resume = room == read + 1 ? 0x800a0b38u : 0x800a0b3cu;
    } else {
        r[2] = remaining - 1;
        psx_ram_w32(p, slot, r[2]);
        if (room < branch - 3) {
            *cycles = read + 3;
            p->ovr_resume = 0x800a0b40u;
        } else if (room == branch - 3) {
            p->cpu.pend_reg = 2;
            p->cpu.pend_val = r[2];
            *cycles = branch - 3;
            p->ovr_resume = 0x800a0b44u;
        } else if (room < branch) {
            *cycles = branch - 2;
            p->ovr_resume = 0x800a0b48u;
        } else if (room == branch) {
            *cycles = branch;
            p->ovr_resume = 0x800a0b78u;
        } else {
            r[2] = 0x800b0000u;
            if (room < branch + 7) {
                *cycles = branch + 1;
                p->ovr_resume = 0x800a0b7cu;
            } else if (room == branch + 7) {
                p->cpu.pend_reg = 2;
                p->cpu.pend_val = tick;
                *cycles = branch + 7;
                p->ovr_resume = 0x800a0b80u;
            } else if (room == branch + 8) {
                r[2] = tick;
                *cycles = branch + 8;
                p->ovr_resume = 0x800a0b84u;
            } else {
                r[2] = (s32)tick < (s32)r[4];
                *cycles = branch + 9;
                p->ovr_resume = 0x800a0b88u;
            }
        }
    }
}

/* registers a routine that waits on interrupts or devices (see no_verify) */
static void add_poll(psx *p, u32 addr, psx_native_fn fn, const char *name)
{
    int before = p->novr;
    psx_override_add(p, addr, fn, name, false);
    if (p->novr > before) p->ovr[before].no_verify = true;
}

static bool wait_for_flag(psx *p, u64 *cycles)
{
    psx_cpu before;
    u64 room, first;
    u32 flag;
    if (!poll_window(p)) return false;
    room = p->next_event - p->cycles;
    before = p->cpu;
    first = cpu_native_block(p, 0x1a3a8, 0x1a3bc) + 5;
    if (first > room) {
        if (first != 10) { p->cpu = before; return false; }
        finish_flag_poll(p, room, cycles);
        return true;
    }
    flag = psx_ram_r8(p, 0x800af720u);
    p->cpu.r[2] = flag;
    *cycles = first + (flag ? ((room - first) / 10) * 10 : 0);
    p->ovr_resume = flag ? 0x8001a3a8u : 0x8001a3bcu;
    return true;
}

static bool wait_for_counter(psx *p, u64 *cycles)
{
    psx_cpu before;
    u32 *r = p->cpu.r, slot = r[29] + 16, tick = 0x800adad0u;
    u32 remaining, repeat, stride;
    u64 first, room, extra;
    if (!poll_window(p) || r[3] != UINT32_MAX || !span(p, slot, 4, 4) ||
        psx_ram_ptr(p, slot) == psx_ram_ptr(p, tick)) return false;
    room = p->next_event - p->cycles;
    /* A load that crosses the event completes before it is dispatched. */
    if (room < 1 + load_time(slot)) room = 1 + load_time(slot);
    remaining = psx_ram_r32(p, slot);
    before = p->cpu;
    first = cpu_native_block(p, 0xa0b30, 0xa0b50) + 2 * load_time(slot);
    if (remaining) first += cpu_native_block(p, 0xa0b78, 0xa0b90) + 5;
    if (first > room) {
        if (first != (remaining ? 19u : 8u) + 2 * load_time(slot)) {
            p->cpu = before;
            return false;
        }
        finish_counter_poll(p, slot, remaining, room, cycles);
        return true;
    }
    if (!remaining) {
        r[2] = UINT32_MAX;
        psx_ram_w32(p, slot, UINT32_MAX);
        p->ovr_resume = 0x800a0b50u;
        *cycles = first;
        return true;
    }
    repeat = (s32)psx_ram_r32(p, tick) < (s32)r[4];
    stride = 19 + 2 * load_time(slot);
    extra = repeat ? (room - first) / stride : 0;
    if (extra >= remaining) extra = remaining - 1;
    psx_ram_w32(p, slot, remaining - 1 - (u32)extra);
    r[2] = repeat;
    *cycles = first + extra * stride;
    p->ovr_resume = repeat ? 0x800a0b30u : 0x800a0b90u;
    /* Consume the warm partial iteration here, without redispatching.
     * Leave the timeout branch to the separate zero-count path. */
    if (repeat && remaining > extra + 1 && room > *cycles) {
        u64 tail, left = room - *cycles;
        if (left < 1 + load_time(slot)) left = 1 + load_time(slot);
        finish_counter_poll(p, slot, remaining - 1 - (u32)extra, left, &tail);
        *cycles += tail;
    }
    return true;
}

/* Assemble a shaded textured quad in the descending packet arena. */
static bool emit_subdivision(psx *p, u64 *cycles)
{
    const u32 arena = 0x1f800000u;
    u32 *r = p->cpu.r, dst = psx_ram_r32(p, arena + 24) - 52;
    u32 floor = psx_ram_r32(p, arena + 20), i, uv[4], colors[4], xy[4], page;
    s32 depth = 0;
    if (!fits_before_event(p, 36) || !span(p, r[4] + 12, 2, 2)) return false;
    if (dst < floor) {
        r[2] = dst;
        r[3] = floor;
        r[8] = signed_half(psx_ram_r16(p, r[4] + 12));
        r[15] = arena;
        *cycles = cpu_native_block(p, 0x62888, 0x628a4) + 2 + load_time(r[4] + 12);
        *cycles += cpu_native_block(p, 0x62968, 0x62970);
        return true;
    }
    if (!fits_before_event(p, 256) || !span(p, dst, 52, 4) ||
        (dst & 0x1fffffffu) >= 0x800000u) return false;
    for (i = 0; i < 4; ++i) {
        u32 a = r[4 + i];
        if (!span(p, a, 20, 4)) return false;
        if ((a & 0x1fffffffu) < 0x800000u) {
            u32 offset = a & (PSX_RAM_SIZE - 1), out = dst & (PSX_RAM_SIZE - 1);
            if (offset < out + 52 && out < offset + 20) return false;
        } else if (a - arena < 28 && a - arena + 20 > 24) return false;
        depth += (s16)psx_ram_r16(p, a + 12);
        uv[i] = psx_ram_r16(p, a + 6);
        colors[i] = psx_ram_r32(p, a + 16);
        xy[i] = psx_ram_r32(p, a + 8);
    }
    page = psx_ram_r16(p, arena + 12);
    r[2] = dst;
    r[3] = uv[3];
    psx_ram_w32(p, arena + 24, dst);
    psx_ram_w32(p, dst, 0x0c000000u | (u32)((depth >> 2) + p->scratch[17]));
    colors[0] |= 0x3c000000u | ((page & 0x8000u) << 10);
    uv[0] |= (page & 0x7fffu) << 16;
    uv[1] |= (u32)psx_ram_r16(p, arena + 14) << 16;
    *cycles = cpu_native_block(p, 0x62888, 0x62970) + 5;
    for (i = 0; i < 4; ++i) {
        u32 out = dst + 4 + 12 * (i < 2 ? i : 5 - i);
        r[8 + i] = colors[i];
        r[12 + i] = xy[i];
        psx_ram_w32(p, out, colors[i]);
        psx_ram_w32(p, out + 4, xy[i]);
        if (i < 2) psx_ram_w32(p, out + 8, uv[i]);
        else psx_ram_w16(p, out + 8, (u16)uv[i]);
        *cycles += 4 * load_time(r[4 + i]);
    }
    return true;
}

/* Timer 1 advances only on HBlank in this mode. The event boundary
 * guarantees both counter samples agree. Timestamp the device reads
 * individually, leaving the final charge to the override dispatcher. */
static bool video_timer(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, frame = r[29] - 40, sample, origin, delta, status;
    u64 start = p->cycles, gpu_at, timer_at, cost;
    psx_cpu before;
    bool ticks = (s32)r[4] < 0, elapsed = r[4] == 1;
    bool partial, prologue_only = false;
    /* The interrupt handler uses the low stack. */
    bool stack = (frame >= 0x800c0000u && frame <= 0x801fffd8u) ||
                 (frame >= 0x800ac9a8u && frame <= 0x800adad0u - 40);
    if (!poll_window(p) || !(p->timers[1].mode & 0x100) ||
        psx_ram_r32(p, 0x800ac998u) != 0x1f801814u ||
        psx_ram_r32(p, 0x800ac99cu) != 0x1f801110u ||
        !stack || (frame & 3)) return false;
    before = p->cpu;
    gpu_at = cpu_native_block(p, 0xa0990, 0xa09b4) + 10 + 3;
    timer_at = gpu_at + cpu_native_block(p, 0xa09b4, 0xa09c8) + 3 + 5 + 3;
    cost = timer_at + cpu_native_block(p, 0xa09c8, 0xa09f0) + 10;
    if (ticks) cost += cpu_native_block(p, 0xa09f0, 0xa0a00) + 5;
    if (elapsed) cost += cpu_native_block(p, 0xa0a00, 0xa0a0c);
    if (ticks || elapsed)
        cost += cpu_native_block(p, elapsed ? 0xa0af0 : 0xa0af4, 0xa0b08) + 15;
    /* When an event interrupts the call, stop before device access or
     * after the stable pair, never between the two counter reads. */
    partial = cost > p->next_event - start;
    if (partial) {
        p->cpu = before;
        cost = cpu_native_block(p, 0xa0990, 0xa09d4) + 24;
        if (cost > p->next_event - start) {
            p->cpu = before;
            cost = cpu_native_block(p, 0xa0990, 0xa09b0) + 10;
            if (cost > p->next_event - start) { p->cpu = before; return false; }
            prologue_only = true;
            r[2] = 0x1f801814u;
            p->ovr_resume = 0x800a09b0u;
        }
    }
    psx_ram_w32(p, frame + 32, r[31]);
    psx_ram_w32(p, frame + 28, r[17]);
    psx_ram_w32(p, frame + 24, r[16]);
    r[5] = 0x1f801110u;
    *cycles = cost;
    if (prologue_only) {
        r[29] = frame;
        return true;
    }
    p->cycles = start + gpu_at;
    status = gpu_read(p, 1);
    p->cycles = start + timer_at;
    sample = timers_read(p, 0x1f801110u);
    p->cycles = start;
    origin = psx_ram_r32(p, 0x800ac9a0u);
    delta = sample - origin;
    psx_ram_w32(p, frame + 16, sample);
    if (partial) {
        r[2] = r[3] = sample;
        r[16] = status;
        r[29] = frame;
        p->ovr_resume = 0x800a09d4u;
        return true;
    }
    r[3] = origin;
    if (ticks) r[2] = psx_ram_r32(p, 0x800adad0u);
    else if (elapsed) r[2] = delta & 0xffff;
    else {
        r[2] = delta;
        r[16] = status;
        r[17] = delta & 0xffff;
        r[29] = frame;
        p->ovr_resume = 0x800a0a00u;
    }
    return true;
}

/* Polling fast paths. The slow state-change handler remains a separate
 * continuation. None of the polled words can change between device events
 * unless the caller aliases them with its own stack frame. */
static bool status_address(psx *p, u32 *addr)
{
    *addr = psx_ram_r32(p, 0x800aa598u) + 0x900;
    return span(p, *addr, 4, 4);
}

static bool read_status(psx *p, u64 *cycles)
{
    u32 addr;
    psx_cpu before;
    if (!poll_window(p) || !status_address(p, &addr))
        return false;
    before = p->cpu;
    *cycles = cpu_native_block(p, 0x1f560, 0x1f578) + 5 + load_time(addr);
    if (*cycles > p->next_event - p->cycles) {
        p->cpu = before;
        return false;
    }
    p->cpu.r[2] = psx_ram_r32(p, addr);
    return true;
}

static bool sync_status_cost(psx *p, u64 *cycles, u64 reserve)
{
    u32 *r = p->cpu.r, frame = r[29] - 24, addr, value, previous, current, old;
    const u32 state = 0x800b7068u;
    psx_cpu before;
    if (!poll_window(p) || !span(p, frame, 24, 4) || !status_address(p, &addr)) return false;
    /* Accept only the usual high RAM stack, disjoint from the globals. */
    if ((frame & 0x1fffffu) < 0xc0000u || (frame & 0x1fffffffu) >= 0x800000u ||
        (addr & 0x1fffffu) == ((frame + 16) & 0x1fffffu) ||
        (addr & 0x1fffffu) == ((frame + 20) & 0x1fffffu)) return false;
    value = psx_ram_r32(p, addr);
    previous = psx_ram_r32(p, state + 0x1cb4);
    current = psx_ram_r8(p, state + 0x1cbd);
    old = psx_ram_r8(p, state + 0x1cbe);
    before = p->cpu;
    *cycles = cpu_native_block(p, 0x9358c, 0x935a0);
    *cycles += cpu_native_block(p, 0x1f560, 0x1f578) + 5 + load_time(addr);
    *cycles += cpu_native_block(p, 0x935a0, 0x935b8) + 5;
    if (value == previous) {
        *cycles += cpu_native_block(p, 0x93710, current == old ? 0x9372c : 0x93734) + 20;
        *cycles += cpu_native_block(p, 0x93734, 0x93748) + 10;
    }
    if (*cycles + reserve > p->next_event - p->cycles) {
        p->cpu = before;
        if (reserve) return false;
        *cycles = cpu_native_block(p, 0x9358c, 0x935a0);
        if (*cycles > p->next_event - p->cycles) { p->cpu = before; return false; }
        psx_ram_w32(p, frame + 20, r[31]);
        psx_ram_w32(p, frame + 16, r[16]);
        r[29] = frame;
        r[4] = 0;
        r[31] = 0x800935a0u;
        p->ovr_resume = 0x8001f560u;
        return true;
    }
    psx_ram_w32(p, frame + 20, r[31]);
    psx_ram_w32(p, frame + 16, r[16]);
    if (value != previous) {
        r[2] = 0x800b0000u;
        r[3] = state;
        r[4] = previous;
        r[16] = value;
        r[29] = frame;
        r[31] = 0x800935a0u;
        p->ovr_resume = 0x800935b8u;
    } else {
        if (current != old) {
            psx_ram_w8(p, state + 0x1cbf, (u8)old);
            psx_ram_w8(p, state + 0x1cbe, (u8)current);
        }
        r[2] = value;
        r[3] = (u32)(s32)(s8)current;
        r[4] = old;
        r[5] = state;
        r[6] = current;
    }
    return true;
}

static bool sync_status(psx *p, u64 *cycles)
{
    return sync_status_cost(p, cycles, 0);
}

static bool poll_status(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, addr;
    u64 first, cost, room;
    bool repeat, pending;
    s32 command;
    psx_cpu before;
    if (!poll_window(p) || r[2] || r[18] != 0x800b7068u || !status_address(p, &addr) ||
        psx_ram_r32(p, addr) != psx_ram_r32(p, 0x800b8d1cu) ||
        psx_ram_r8(p, 0x800b8d25u) != psx_ram_r8(p, 0x800b8d26u)) return false;
    /* State 1 also tests the pending command byte; only its idle value
     * (neither -6 nor -1) keeps the plain wait. */
    pending = psx_ram_r8(p, 0x800b8d24u) == 1;
    command = (s8)psx_ram_r8(p, 0x800b8d25u);
    if (pending && (command == -6 || command == -1)) return false;
    room = p->next_event - p->cycles;
    before = p->cpu;
    first = cpu_native_block(p, 0x90e1c, 0x90e2c);
    first += cpu_native_block(p, 0x90e2c, 0x90e3c) + 5;
    if (pending) {
        first += cpu_native_block(p, 0x90e3c, 0x90e4c) + 5;
        first += cpu_native_block(p, 0x90e5c, 0x90e64);
    }
    first += cpu_native_block(p, 0x90e9c, 0x90eb4) + 5;
    /* Caller and callee occupy disjoint cache lines. */
    if (!sync_status_cost(p, &cost, first)) {
        /* Stop at the call boundary if the whole iteration cannot fit. */
        p->cpu = before;
        *cycles = cpu_native_block(p, 0x90e1c, 0x90e2c);
        if (*cycles > room) { p->cpu = before; return false; }
        r[31] = 0x80090e2cu;
        p->ovr_resume = 0x8009358cu;
        return true;
    }
    first += cost;
    r[31] = 0x80090e2cu;
    psx_ram_w32(p, r[29] - 4, r[31]);
    r[3] = (u32)(s32)(s8)psx_ram_r8(p, pending ? 0x800b8d25u : 0x800b8d24u);
    r[2] = r[19] & 255;
    repeat = (s32)psx_ram_r32(p, 0x800af714u) < (s32)r[17];
    *cycles = first;
    if (repeat && !r[2] && first < room) {
        /* Warm iterations: six more instructions and one load in state 1. */
        u32 stride = 14 + 10 + 29 + 40 + load_time(addr) + (pending ? 11 : 0);
        *cycles += ((room - first - 1) / stride) * stride;
    }
    p->ovr_resume = repeat ? 0x80090e1cu : 0x80090eb4u;
    return true;
}

/* At most 33 instructions and four RAM loads. Only inspect the
 * instruction cache when the worst cold path would not fit. */
static bool packet_fits(const psx *p, u64 room)
{
    u32 pc, bound = 53;
    if (room >= 116) return true;
    for (pc = 0x1a1c8; pc < 0x1a24c; pc = (pc & ~15u) + 16) {
        u32 line = (pc >> 4) & 255;
        if (p->cpu.ic_tag[line] != ((pc & ~4095u) | 1u) ||
            !(p->cpu.ic_valid[line] & (1u << ((pc >> 2) & 3)))) bound += 7;
    }
    return room >= bound;
}

/* Rebuild the ordering table one complete packet at a time. Preserve
 * the prefetched tag when the next packet overlaps a list head. */
static bool order_packets(psx *p, u64 *cycles)
{
    u32 *r = p->cpu.r, src = r[4], tag, peak, key, bucket, next, head, offset;
    bool resume = p->cpu.pc == 0x8001a1c8u;
    if (!poll_window(p) || !span(p, src, 4, 4) ||
        (!resume && p->next_event - p->cycles < 24)) return false;
    if (resume && (r[10] != 0xffffffu || r[11] != 0xff000000u)) return false;
    *cycles = 0;
    if (!resume) {
        r[9] = psx_ram_r32(p, src);
        r[10] = 0xffffffu;
        r[11] = 0xff000000u;
        r[2] = 0;
        *cycles = cpu_native_block(p, 0x1a1b4, 0x1a1c8) + load_time(src);
    }
    peak = r[2];
    while (p->next_event - p->cycles - *cycles >= 3) {
        u64 room = p->next_event - p->cycles - *cycles;
        bool partial = !packet_fits(p, room);
        u32 table = 0, shift = 0, rank = 0;
        s64 sum;
        tag = r[9];
        key = tag & 0xffffffu;
        next = src + ((tag >> 24) + 1) * 4;
        if ((s32)src > INT32_MAX - (s32)(next - src) || !span(p, next, 4, 4)) break;
        if (key) {
            sum = (s64)(s32)r[7] + 2 * (key >> 12);
            if (sum > INT32_MAX || !span(p, (u32)sum, 34, 2)) break;
            table = (u32)sum;
            shift = psx_ram_r16(p, table + 32);
            rank = psx_ram_r16(p, table) + (key >> (shift & 31));
        }
        offset = rank << 2;
        sum = (s64)(s32)r[6] + (s32)offset;
        if (sum < INT32_MIN || sum > INT32_MAX || !span(p, (u32)sum, 4, 4)) break;
        bucket = (u32)sum;
        if (partial) {
            /* The tag branch and depth calculation have independent
             * boundaries before any ordering table writes. */
            psx_cpu saved = p->cpu;
            u64 prefix = cpu_native_block(p, 0x1a1c8, 0x1a1d4);
            if (prefix > room) { p->cpu = saved; break; }
            r[8] = key;
            r[12] = tag & 0xff000000u;
            *cycles += prefix;
            p->ovr_resume = key ? 0x8001a1d4u : 0x8001a200u;
            if (key) {
                bool higher = (s32)peak < (s32)rank;
                saved = p->cpu;
                u64 depth = cpu_native_block(p, 0x1a1d4, higher ? 0x1a200 : 0x1a1fc)
                            + 2 * load_time(table);
                if (depth > room - prefix) { p->cpu = saved; return true; }
                r[3] = higher;
                if (higher) r[2] = rank;
                r[8] = offset;
                r[13] = rank;
                r[14] = shift;
                *cycles += depth;
                p->ovr_resume = 0x8001a200u;
            }
            return true;
        }
        head = psx_ram_r32(p, bucket);
        *cycles += cpu_native_block(p, 0x1a1c8, 0x1a1d4);
        if (key) {
            r[3] = (s32)peak < (s32)rank;
            if (r[3]) peak = rank;
            *cycles += cpu_native_block(p, 0x1a1d4, r[3] ? 0x1a200 : 0x1a1fc) + 2 * load_time(table);
        }
        r[9] = psx_ram_r32(p, next);
        r[8] = bucket;
        r[13] = head;
        r[14] = src;
        r[12] = src & 0xffffffu;
        r[15] = (head & 0xff000000u) | r[12];
        psx_ram_w32(p, src, (tag & 0xff000000u) | (head & 0xffffffu));
        psx_ram_w32(p, bucket, r[15]);
        r[1] = (s32)next < (s32)r[5];
        r[2] = peak;
        r[4] = src = next;
        *cycles += cpu_native_block(p, 0x1a200, 0x1a244) + load_time(bucket) + load_time(next);
        if (!r[1]) {
            *cycles += cpu_native_block(p, 0x1a244, 0x1a24c);
            return true;
        }
    }
    if (!*cycles) return false;
    p->ovr_resume = 0x8001a1c8u;
    return true;
}

void nr_register_geometry_trials(psx *p)
{
    static const struct {
        u32 address, size, crc;
        psx_native_fn fn;
        const char *name;
    } routines[] = {
        {0x8001655cu, 344, 0xbe3d210eu, normalize_vector, "NormalizeVector"},
        {0x8003af54u, 212, 0xed3810beu, blend_vectors, "BlendVectors"},
        {0x800647f4u, 420, 0xef217219u, terrain_face, "TerrainFace"},
        {0x80064998u, 308, 0xe6b24378u, terrain_height, "TerrainHeight"},
        {0x800688c8u, 336, 0x976a9d66u, project_batch, "ProjectBatch"},
        {0x800184b0u, 332, 0x362d834au, normalize_wide, "NormalizeWide"},
        {0x80014c9cu, 244, 0x55a30d5fu, rebuild_basis, "RebuildBasis"},
        {0x80016260u, 116, 0x58bcec9bu, load_lighting, "LoadLighting"},
        {0x80063470u, 844, 0x89dbea8fu, project_sector, "ProjectSector"},
        {0x80065844u, 1700, 0x48df3586u, terrain_segment, "TerrainSegment"},
        {0x800103e4u, 132, 0xe3950681u, cross_wide, "CrossWide"},
        {0x8003c184u, 76, 0x90ebb616u, project_with_cue, "ProjectWithCue"},
        {0x80015a14u, 116, 0xb9a2cf48u, shade_triples, "ShadeTriples"},
        {0x80015a88u, 236, 0xb9477144u, reflection_uv, "ReflectionUV"},
        {0x800626b8u, 464, 0x3a19db73u, project_in_place, "ProjectInPlace"},
        {0x8001025cu, 208, 0xacb62e33u, camera_q16, "CameraQ16"},
        {0x8001032cu, 184, 0x423ee7d6u, axes_q16, "AxesQ16"},
        {0x8001de5cu, 208, 0xe5b4df75u, camera_q14, "CameraQ14"},
        {0x80016140u, 80, 0x22e0c3bdu, vertex_depth, "VertexDepth"},
        {0x80048604u, 80, 0x22e0c3bdu, model_depth, "ModelDepth"},
        {0x800638e4u, 68, 0xaf84e06cu, rotate_short, "RotateShort"},
        {0x800a4948u, 128, 0xbd8a45adu, begin_geometry, "BeginGeometry"},
        {0x80038374u, 60, 0x8cafd4e7u, transform_local_a, "LocalTransformA"},
        {0x80039844u, 60, 0xb987907bu, transform_local_b, "LocalTransformB"},
        {0x8003bac0u, 60, 0x7c271545u, transform_local_c, "LocalTransformC"},
        {0x800a4a70u, 48, 0xaa01805eu, light_matrix, "LightMatrix"},
        {0x80015c80u, 112, 0xc55593aau, try_clip_mesh, "ClipMesh"},
        {0x80062d5cu, 84, 0xd491dc96u, try_clip_quad, "ClipQuad"},
        {0x80063030u, 112, 0xd924b900u, try_clip_sector, "ClipSector"},
        {0x80063d28u, 96, 0x4bedc29bu, try_clip_strip, "ClipStrip"},
        {0x800a4aa0u, 48, 0x6a06c3beu, configure_color_matrix, "ColorMatrix"},
        {0x800a4ad0u, 32, 0x611ca81du, configure_ambient, "AmbientColor"},
        {0x800a4af0u, 24, 0x054d7e9fu, configure_center, "ScreenCenter"},
        {0x800a4b10u, 12, 0xe2955bf7u, configure_focal, "FocalLength"},
        {0x800a4d80u, 24, 0xbce97000u, count_sign_bits, "CountSignBits"},
        {0x800a49d0u, 148, 0xa3bed6bbu, root_lookup, "RootLookup"},
        {0x80018448u, 104, 0xc53ed2e9u, scaled_lookup, "ScaledLookup"},
        {0x80018d8cu, 32, 0x772da9c5u, shade_single, "ShadeSingle"},
        {0x80018f2cu, 12, 0x752c00e5u, prepare_shading, "PrepareShading"},
        {0x8003a638u, 48, 0xbeee7bd7u, transform_offset, "TransformOffset"},
        {0x8003b7fcu, 76, 0xbeee67ddu, sprite_step, "SpriteStep"},
        {0x8001006cu, 160, 0xa5d65602u, rotate_wide_list, "RotateWideList"},
        {0x8001010cu, 96, 0x18fbd106u, rotate_short_list, "RotateShortList"},
        {0x8001016cu, 200, 0xe4229a40u, project_depth_list, "ProjectDepthList"},
        {0x80010234u, 40, 0x188b71bfu, project_one, "ProjectOne"},
        {0x80016190u, 208, 0x53a9e8e9u, project_scaled_list, "ProjectScaledList"},
        {0x80016784u, 68, 0x61335e62u, transform_wide_one, "TransformWideOne"},
        {0x80015880u, 168, 0x68c15737u, load_axis_columns, "LoadAxisColumns"},
        {0x8001596cu, 168, 0x3a3793b1u, load_axis_rows, "LoadAxisRows"},
        {0x80015928u, 48, 0x823855fcu, shift_translation, "ShiftTranslation"},
        {0x80015958u, 20, 0x6bfec893u, clear_translation, "ClearTranslation"},
        {0x8001520cu, 100, 0x6c5922d7u, rotate_prefetched, "RotatePrefetched"},
        {0x80063b6cu, 72, 0x27ca9570u, project_prefetched, "ProjectPrefetched"},
        {0x80048490u, 156, 0xd391a7a7u, rotate_object_vectors, "RotateObjectVectors"},
        {0x8004852cu, 168, 0x68c15737u, object_axes, "ObjectAxes"},
        {0x800485d4u, 48, 0x823855fcu, shifted_translation, "ShiftedTranslation"},
        {0x80048654u, 208, 0x53a9e8e9u, project_object_vertices, "ProjectObjectVertices"},
        {0x8004edf0u, 168, 0x7523f86eu, paired_axes, "PairedAxes"},
        {0x8004ee98u, 188, 0x820af0b3u, rotate_paired_vectors, "RotatePairedVectors"},
        {0x800151e4u, 156, 0x7b50f9c1u, rotate_mesh_list, "RotateMeshList"},
        {0x8003b7dcu, 232, 0xb7e278dcu, sprite_list, "SpriteList"},
        {0x80063af4u, 276, 0xe629aa72u, sector_vertex_list, "SectorVertexList"},
        {0x80018ef0u, 1052, 0x47e4a2c0u, ribbon_dispatch, "Ribbon"},
        {0x80063c08u, 1136, 0xd64e04e7u, strip_start, "StripStart"},
        {0x80015b74u, 984, 0xcc9b0887u, mesh_start, "MeshStart"},
        {0x800397e8u, 184, 0xc195697bu, camera_relative_b, "CameraRelativeB"},
        {0x800395e4u, 40, 0x4ab26eb3u, visibility_start, "VisibilityStart395E4"},
        {0x8003960cu, 32, 0x7eb38779u, visibility_second, "VisibilitySecond3960C"},
        {0x8003962cu, 20, 0x89ce987cu, visibility_head, "VisibilityHead3962C"},
        {0x80039640u, 44, 0x39c46e70u, visibility_item, "VisibilityItem39640"},
        {0x8003966cu, 68, 0x7a9fa35cu, visibility_owner, "VisibilityOwner3966C"},
        {0x800396b0u, 940, 0x6106b969u, visibility_advance, "VisibilityAdvance396B0"},
        {0x800396b8u, 224, 0xba0ad1eau, visibility_delta, "VisibilityDelta396B8"},
        {0x800396f8u, 160, 0x2e1c8416u, visibility_delta, "VisibilityDelta396F8"},
        {0x80039798u, 80, 0x70c6adfeu, visibility_classify, "VisibilityClassify39798"},
        {0x800398a0u, 20, 0xae1e2bcau, visibility_bounds, "VisibilityBounds398A0"},
        {0x800398b4u, 24, 0xc1e916f7u, visibility_bounds_result, "VisibilityBounds_Result398B4"},
        {0x800398ccu, 8, 0xf708e7aau, visibility_distance, "VisibilityDistance398CC"},
        {0x800398d4u, 44, 0xd4f92b2bu, visibility_distance_result, "VisibilityDistance_Result398D4"},
        {0x80039900u, 248, 0xb900a882u, visibility_delta, "VisibilityDelta39900"},
        {0x800399f8u, 24, 0xfb8f86b1u, visibility_second_result, "VisibilitySecond_Result399F8"},
        {0x80039a0cu, 68, 0xe60fe064u, visibility_toggle, "VisibilityToggle39A0C"},
        {0x80039a10u, 64, 0x990dac94u, visibility_toggle, "VisibilityToggle39A10"},
        {0x80039a34u, 40, 0xc2959a2eu, visibility_advance, "VisibilityAdvance39A34"},
        {0x80039a4cu, 16, 0xfc4cfbdeu, visibility_advance, "VisibilityAdvance39A4C"},
        {0x80039a50u, 12, 0xb8cc46b7u, visibility_advance, "VisibilityAdvance39A50"},
        {0x80039a5cu, 36, 0x5a3ea73du, visibility_finish, "VisibilityFinish39A5C"}
    };
    size_t i;
    for (i = 0; i < NR_ARRAY_COUNT(routines); ++i) {
        u32 address = routines[i].address;
        if (nr_crc32(0, psx_ram_ptr(p, address), routines[i].size) != routines[i].crc) {
            NR_WARN("native", "Signature mismatch for %s at %08X", routines[i].name, address);
            continue;
        }
        psx_override_add(p, address, routines[i].fn, routines[i].name, false);
        if (routines[i].fn == ribbon_dispatch) {
            static const u32 resume[] = {
                0x18f40, 0x18f4c, 0x18f6c, 0x18f80, 0x18f88, 0x18f94, 0x18fc4,
                0x18fd8, 0x19014, 0x19038, 0x1905c, 0x19070, 0x19078, 0x190b8,
                0x19198, 0x19270, 0x19298, 0x192a8, 0x192ac, 0x192d8
            };
            size_t j;
            for (j = 0; j < NR_ARRAY_COUNT(resume); ++j)
                psx_override_add(p, 0x80000000u + resume[j], ribbon_dispatch, "RibbonStep", false);
        }
        if (routines[i].fn == sector_vertex_list)
            psx_override_add(p, 0x80063b4cu, sector_vertex_step, "SectorVertexStep", false);
        if (routines[i].fn == strip_start) {
            psx_override_add(p, 0x80063c70u, strip_packet, "StripPacket", false);
            psx_override_add(p, 0x80064044u, strip_finish, "StripFinish", false);
        }
        if (routines[i].fn == mesh_start) {
            psx_override_add(p, 0x80015c0cu, mesh_packet, "MeshPacket", false);
            psx_override_add(p, 0x80015f10u, mesh_finish, "MeshFinish", false);
        }
        if (routines[i].fn == begin_geometry)
            psx_override_add(p, 0x800a4958u, finish_geometry, "FinishGeometry", false);
        if (routines[i].fn == project_in_place)
            psx_override_add(p, 0x80062708u, project_in_place, "ProjectInPlaceLoop", false);
        if (routines[i].fn == shade_triples)
            psx_override_add(p, 0x80015a2cu, shade_triples, "ShadeLoop", false);
        if (routines[i].fn == reflection_uv)
            psx_override_add(p, 0x80015ab0u, reflection_uv, "ReflectionLoop", false);
        /* The full routine CRC also covers both loop entry points. */
        if (routines[i].fn == project_sector) {
            psx_override_add(p, 0x80063514u, project_sector, "SectorDetailLoop", false);
            psx_override_add(p, 0x800636d4u, project_sector, "SectorSimpleLoop", false);
        }
    }
    /* ObjectVisibility, ObjectDispatch, ObjectEffects, SubdivideFace,
     * SectorFaces and the race paths (terrain edges and sides, CD-ROM
     * command and status, pad and serial I/O, text lookup, sprite packets,
     * dithering, disc transfer, ...) run through the instruction models
     * (step_ranges.c, scripts/gen_steps.py MODEL_ONLY), decoded from the
     * user's disc: the repository holds no translation of them. */
    if (nr_crc32(0, psx_ram_ptr(p, 0x8001a3a8u), 20) == 0xde1dee0au)
        add_poll(p, 0x8001a3a8u, wait_for_flag, "WaitForFlag");
    if (nr_crc32(0, psx_ram_ptr(p, 0x800a0b30u), 96) == 0xb3d9fb3eu)
        add_poll(p, 0x800a0b30u, wait_for_counter, "WaitForCounter");
    if (nr_crc32(0, psx_ram_ptr(p, 0x80062888u), 232) == 0xeb22b595u)
        psx_override_add(p, 0x80062888u, emit_subdivision, "EmitSubdivision", false);
    if (nr_crc32(0, psx_ram_ptr(p, 0x8001f560u), 24) == 0x006d5814u) {
        add_poll(p, 0x8001f560u, read_status, "ReadStatus");
        if (nr_crc32(0, psx_ram_ptr(p, 0x8009358cu), 444) == 0x5d9a5492u) {
            add_poll(p, 0x8009358cu, sync_status, "SyncStatus");
            if (nr_crc32(0, psx_ram_ptr(p, 0x80090e1cu), 152) == 0xfa7e8c55u)
                add_poll(p, 0x80090e1cu, poll_status, "PollStatus");
        }
    }
    if (nr_crc32(0, psx_ram_ptr(p, 0x8001a1b4u), 152) == 0xbd2d551du) {
        add_poll(p, 0x8001a1b4u, order_packets, "OrderPackets");
        add_poll(p, 0x8001a1c8u, order_packets, "OrderPacketsLoop");
    }
    if (nr_crc32(0, psx_ram_ptr(p, 0x800a0990u), 376) == 0x4e18ae94u) {
        int before = p->novr;
        add_poll(p, 0x800a0990u, video_timer, "VideoTimer");
        if (p->novr > before) p->ovr[before].watch = PSX_EV_ALL; /* GPU status and line-clocked timer 1 */
    }
    nr_register_steps(p);
}
