/* Serial I/O 0 (controller/memory card port). Reference: psx-spx
 * "Controllers and Memory Cards". The game talks to the controllers itself
 * through these registers (its library, not the kernel, whose InitPAD2 the HLE
 * services directly): a digital pad, or a DualShock with its sticks, its
 * configuration mode and its two motors. Memory cards are serviced by the HLE
 * kernel (file level); on the SIO bus they answer "not connected". */
#include "psx.h"

#include <string.h>

void sio_reset(psx *p)
{
    psx_sio *s = &p->sio;
    u16 b0 = s->buttons[0], b1 = s->buttons[1];
    bool c0 = s->pad_connected[0], c1 = s->pad_connected[1];
    memset(s, 0, sizeof(*s));
    s->stat = 0x0005; /* TX ready 1+2 */
    s->buttons[0] = b0 ? b0 : 0xFFFF;
    s->buttons[1] = b1 ? b1 : 0xFFFF;
    s->pad_connected[0] = c0;
    s->pad_connected[1] = c1;
}

static void set_motors(psx *p, int port, u8 small, u8 large)
{
    if (p->sio.shock[port].small == small && p->sio.shock[port].large == large) return;
    p->sio.shock[port].small = small; p->sio.shock[port].large = large;
    if (p->host.pad_rumble) p->host.pad_rumble(p->host.user, port, small, large);
}

/* A DualShock: byte `step` (3 to 8) of an answer, and what the console sent with
 * it. Commands 44h to 4Dh exist only in configuration mode. */
static u8 shock_byte(psx *p, int port, u8 tx, u16 btn, const u8 stick[4])
{
    psx_sio *s = &p->sio;
    const int k = s->step - 3;
    const u8 cmd = s->shock[port].cmd;
    u8 *out = s->shock[port].out, r = 0;
    if (cmd == 0x42 || (cmd == 0x43 && !s->shock[port].config)) {
        r = k == 0 ? (u8)btn : k == 1 ? (u8)(btn >> 8) : stick[k - 2];
        if (cmd == 0x42) {
            const u8 m = s->shock[port].motor[k];
            if (m == 0) set_motors(p, port, tx & 1 ? 0xFF : 0, s->shock[port].large);
            else if (m == 1) set_motors(p, port, s->shock[port].small, tx);
        } else if (k == 0 && tx == 1) out[0] = 1;             /* configuration from the next exchange on */
        return r;
    }
    switch (cmd) {
    case 0x43: if (k == 0 && tx == 0) out[0] = 2; return 0;     /* and out of it */
    case 0x44:
        if (k == 0) out[1] = tx;
        if (k == 1) {
            if (out[1] < 2) s->shock[port].analog = out[1] == 1;
            if (tx == 2 || tx == 3) s->shock[port].locked = tx == 3;
        }
        return 0;
    case 0x45: { static const u8 a[6] = { 1, 2, 0, 2, 1, 0 }; return k == 2 ? s->shock[port].analog : a[k]; }
    case 0x46: {
        static const u8 a[2][6] = { { 0, 0, 1, 2, 0, 0x0A }, { 0, 0, 1, 1, 1, 0x14 } };
        if (k == 0) out[1] = tx;
        return k >= 2 && out[1] < 2 ? a[out[1]][k] : 0;
    }
    case 0x47: { static const u8 a[6] = { 0, 0, 2, 0, 1, 0 }; return a[k]; }
    case 0x4C:
        if (k == 0) out[1] = tx;
        return k == 3 ? (out[1] == 0 ? 4 : out[1] == 1 ? 7 : 0) : 0;
    case 0x4D:
        r = s->shock[port].motor[k];
        s->shock[port].motor[k] = tx;
        if (k == 5) {
            int i;
            bool any = false;
            for (i = 0; i < 6; i++) any |= s->shock[port].motor[i] < 2;
            if (!any) set_motors(p, port, 0, 0);
        }
        return r;
    default: return 0;
    }
}

static u8 pad_byte(psx *p, int port, u8 tx, bool *ack)
{
    psx_sio *s = &p->sio;
    u16 btn = p->host.read_pad ? p->host.read_pad(p->host.user, port) : 0xFFFF;
    bool conn = p->host.pad_connected ? p->host.pad_connected(p->host.user, port) : (port == 0);
    u8 stick[4] = { 0x80, 0x80, 0x80, 0x80 }, r;
    const bool shock = p->host.pad_sticks && p->host.pad_sticks(p->host.user, port, stick);
    *ack = false;
    if (shock != s->shock[port].on) {
        /* plugged in, or another controller: like switched on, with the light as its owner wants it */
        set_motors(p, port, 0, 0);
        memset(&s->shock[port], 0, sizeof(s->shock[port]));
        memset(s->shock[port].motor, 0xFF, sizeof(s->shock[port].motor));
        s->shock[port].on = s->shock[port].analog = shock;
    }
    if (!conn) { s->device = -1; return 0xFF; }
    switch (s->step) {
    case 0:
        if (tx != 0x01) { s->device = -1; return 0xFF; }
        s->device = 1; s->step = 1; *ack = true; return 0xFF;
    case 1:
        if (tx != 0x42 && !(shock && (tx == 0x43 || (s->shock[port].config && tx >= 0x40 && tx <= 0x4F)))) { s->step = 0; s->device = -1; return 0xFF; }
        s->step = 2; *ack = true;
        if (!shock) return 0x41;
        s->shock[port].cmd = tx;
        memset(s->shock[port].out, 0, sizeof(s->shock[port].out));
        return s->shock[port].config ? 0xF3 : s->shock[port].analog ? 0x73 : 0x41;
    case 2: s->step = 3; *ack = true; return 0x5A;
    default: {
        /* one word of buttons, and the sticks or the six bytes of an answer */
        const int last = shock && (s->shock[port].config || s->shock[port].analog) ? 8 : 4;
        if (s->step > last) { s->step = 0; return 0xFF; }
        r = shock ? shock_byte(p, port, tx, btn, stick) : s->step == 3 ? (u8)btn : (u8)(btn >> 8);
        if (s->step < last) { s->step++; *ack = true; return r; }
        s->step = 0; s->device = 0;
        if (shock && s->shock[port].cmd == 0x43 && s->shock[port].out[0]) s->shock[port].config = s->shock[port].out[0] == 1;
        return r;
    }
    }
}

u32 sio_read(psx *p, u32 addr, int width)
{
    psx_sio *s = &p->sio;
    u32 off = addr & 0x1F;
    (void)width;
    if (addr & 0x10) {
        /* SIO1 (serial port): nothing connected */
        if (off == 0x14) return 0x0005;
        return 0;
    }
    switch (off) {
    case 0x0: {
        u8 v = s->rx_full ? s->rx : 0xFF;
        s->rx_full = false;
        return v;
    }
    case 0x4: {
        u32 st = 0x0005;
        if (s->rx_full) st |= 0x0002;
        if (s->ack_pending) st |= 0x0200;
        return st;
    }
    case 0x8: return s->mode;
    case 0xA: return s->ctrl;
    case 0xE: return s->baud;
    default: return 0;
    }
}

void sio_write(psx *p, u32 addr, u32 v, int width)
{
    psx_sio *s = &p->sio;
    u32 off = addr & 0x1F;
    (void)width;
    if (addr & 0x10) return;
    switch (off) {
    case 0x0: { /* TX data */
        bool ack = false;
        int port = (s->ctrl >> 13) & 1;
        if (!(s->ctrl & 2)) { s->rx = 0xFF; s->rx_full = true; break; }
        if (s->device == 0 || s->device == 1) s->rx = pad_byte(p, port, (u8)v, &ack);
        else s->rx = 0xFF;
        s->rx_full = true;
        if (ack) psx_schedule(p, EV_SIO, 1088);
        break;
    }
    case 0x8: s->mode = (u16)v; break;
    case 0xA:
        s->ctrl = (u16)v;
        if (v & 0x40) { /* reset */ s->step = 0; s->device = 0; s->rx_full = false; s->ack_pending = false; }
        if (v & 0x10) { s->ack_pending = false; } /* acknowledge IRQ */
        if (!(v & 2)) { s->step = 0; s->device = 0; }
        break;
    case 0xE: s->baud = (u16)v; break;
    default: break;
    }
}

void sio_event(psx *p)
{
    psx_sio *s = &p->sio;
    s->ack_pending = true;
    if (s->ctrl & 0x1000) psx_irq(p, IRQ_SIO0);
}
