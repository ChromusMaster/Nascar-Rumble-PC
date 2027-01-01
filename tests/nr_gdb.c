/* nr_gdb: this engine behind the GDB remote protocol, as the emulators offer
 * it, so that one script drives and reads both the same way
 * (scripts/ref_compare.py, docs/TESTS.md).
 *
 *   NR_DISC=game.cue nr_gdb [--port N] [--trials] [options of nrengine_headless]
 *
 * It waits for one connection on 127.0.0.1, does what it says and ends with
 * it. What it understands: ? g m M Z0 z0 c D k, and the monitor command
 * "screenshot FILE.png" and "save FILE.nrs". A breakpoint stops before the
 * instruction at its address, outside of a branch delay slot. */
#include "../src/app/app.h"
#include "../src/native/geometry.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET sock;
#define BAD_SOCK INVALID_SOCKET
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int sock;
#define BAD_SOCK (-1)
#define closesocket close
#endif

#define PACKET 0x4000
#define BREAKS 32

static sock g_s = BAD_SOCK;
static char g_in[PACKET * 2 + 16], g_out[PACKET * 2 + 16];
static int g_have;
static struct { u32 addr; bool on; } g_break[BREAKS];
static bool g_end;
static nr_app g_app;

static bool put(const char *d, size_t n)
{
    while (n > 0) {
        int k = send(g_s, d, (int)n, 0);
        if (k <= 0) return false;
        d += k; n -= (size_t)k;
    }
    return true;
}

static void answer(const char *text)
{
    size_t n = strlen(text), i;
    unsigned sum = 0;
    char end[4];
    for (i = 0; i < n; i++) sum += (unsigned char)text[i];
    snprintf(end, sizeof(end), "#%02x", sum & 255);
    g_end |= !put("$", 1) || !put(text, n) || !put(end, 3);
}

/* the next packet, without its frame; NULL: the connection ended */
static char *packet(void)
{
    static char p[sizeof(g_in)];
    for (;;) {
        char *s = (char *)memchr(g_in, '$', (size_t)g_have), *e = s ? (char *)memchr(s, '#', (size_t)(g_in + g_have - s)) : NULL;
        int k;
        if (e && e + 3 <= g_in + g_have) {
            memcpy(p, s + 1, (size_t)(e - s - 1));
            p[e - s - 1] = 0;
            g_have -= (int)(e + 3 - g_in);
            memmove(g_in, e + 3, (size_t)g_have);
            return put("+", 1) ? p : NULL;
        }
        if (g_have == (int)sizeof(g_in)) return NULL;
        k = recv(g_s, g_in + g_have, (int)sizeof(g_in) - g_have, 0);
        if (k <= 0) return NULL;
        g_have += k;
    }
}

static u8 *at(psx *p, u32 addr, u32 n)
{
    if ((addr & 0x1FFFFC00u) == 0x1F800000u) return (addr & 0x3FFu) + n <= PSX_SCRATCH_SIZE ? p->scratch + (addr & 0x3FFu) : NULL;
    if ((addr & 0x1FFFFFFFu) >= PSX_RAM_SIZE || n > PSX_RAM_SIZE - (addr & 0x1FFFFFFFu)) return NULL;
    return p->ram + (addr & 0x1FFFFFFFu);
}

static int hex(char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }

static bool hit(psx *p, u64 *cycles);

/* stopped: answers until it has to go on */
static void serve(psx *p, u32 pc)
{
    static const char digit[] = "0123456789abcdef";
    while (!g_end) {
        char *q = packet();
        unsigned addr = 0, n = 0;
        u32 i;
        u8 *m;
        if (!q) { g_end = true; return; }
        switch (q[0]) {
        case '?': answer("S05"); break;
        case 'c': return;
        case 'D': answer("OK"); g_end = true; return;
        case 'k': g_end = true; return;
        case 'g': {
            u32 r[73] = { 0 };
            for (i = 0; i < 32; i++) r[i] = p->cpu.r[i];
            r[32] = p->cpu.cop0[12]; r[33] = p->cpu.lo; r[34] = p->cpu.hi; r[35] = p->cpu.cop0[8]; r[36] = p->cpu.cop0[13]; r[37] = pc;
            for (i = 0; i < 73 * 4; i++) { u8 b = (u8)(r[i / 4] >> (8 * (i % 4))); g_out[i * 2] = digit[b >> 4]; g_out[i * 2 + 1] = digit[b & 15]; }
            g_out[73 * 8] = 0;
            answer(g_out);
            break;
        }
        case 'm':
            if (sscanf(q + 1, "%x,%x", &addr, &n) != 2 || n > PACKET / 2 || !(m = at(p, addr, n))) { answer("E00"); break; }
            for (i = 0; i < n; i++) { g_out[i * 2] = digit[m[i] >> 4]; g_out[i * 2 + 1] = digit[m[i] & 15]; }
            g_out[n * 2] = 0;
            answer(g_out);
            break;
        case 'M': {
            const char *d = strchr(q, ':');
            if (!d || sscanf(q + 1, "%x,%x", &addr, &n) != 2 || strlen(d + 1) != (size_t)n * 2 || !at(p, addr, n)) { answer("E00"); break; }
            for (i = 0, d++; i < n && hex(d[i * 2]) >= 0 && hex(d[i * 2 + 1]) >= 0; i++) {
                const u8 b = (u8)(hex(d[i * 2]) * 16 + hex(d[i * 2 + 1]));
                if ((addr & 0x1FFFFC00u) == 0x1F800000u) p->scratch[(addr & 0x3FFu) + i] = b;
                else psx_ram_w8(p, 0x80000000u | ((addr + i) & 0x1FFFFFFFu), b);
            }
            answer(i == n ? "OK" : "E00");
            break;
        }
        case 'Z':
        case 'z':
            if (q[1] != '0' || sscanf(q + 2, ",%x", &addr) != 1) { answer(""); break; }
            for (i = 0; i < BREAKS && g_break[i].addr != addr; i++) { }
            if (q[0] == 'z') { if (i < BREAKS) g_break[i].on = false; answer("OK"); break; }
            if (i == BREAKS) {
                for (i = 0; i < BREAKS && g_break[i].addr; i++) { }
                if (i == BREAKS) { answer("E00"); break; }
                g_break[i].addr = addr;
                psx_override_add(p, addr, hit, "breakpoint", true);
            }
            g_break[i].on = true;
            answer("OK");
            break;
        case 'q':
            /* monitor commands: screenshot FILE.png, save FILE.nrs (a snapshot for --load-state) */
            if (strncmp(q, "qRcmd,", 6) == 0) {
                char cmd[1200];
                for (n = 0; n + 1 < sizeof(cmd) && hex(q[6 + n * 2]) >= 0 && hex(q[7 + n * 2]) >= 0; n++) cmd[n] = (char)(hex(q[6 + n * 2]) * 16 + hex(q[7 + n * 2]));
                cmd[n] = 0;
                if (strncmp(cmd, "save ", 5) == 0) answer(nr_app_save_state(&g_app, cmd + 5) ? "OK" : "E00");
                else answer(strncmp(cmd, "screenshot ", 11) == 0 && nr_app_screenshot(&g_app, cmd + 11) ? "OK" : "E00");
                break;
            }
            answer(strncmp(q, "qSupported", 10) == 0 ? "PacketSize=4000" : "");
            break;
        default: answer(""); break;
        }
    }
}

static bool hit(psx *p, u64 *cycles)
{
    int i;
    (void)cycles;
    for (i = 0; i < BREAKS && (!g_break[i].on || (g_break[i].addr & 0x1FFFFFFFu) != (p->cpu.pc & 0x1FFFFFFFu)); i++) { }
    if (i == BREAKS || g_end) return false;
    answer("S05");
    serve(p, p->cpu.pc);
    return false;
}

int main(int argc, char **argv)
{
    struct sockaddr_in to;
    sock l;
    int port = 2346, i, k = 1, yes = 1;
    bool trials = false;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) port = atoi(argv[++i]);
        else if (strcmp(argv[i], "--trials") == 0) trials = true;
        else argv[k++] = argv[i];
    }
    nr_options_default(&g_app.opt);
    g_app.opt.physics_step = 0;              /* like the console */
    g_app.opt.headless = true;
    g_app.opt.log_level = NR_LOG_ERROR;
    g_app.opt.threads = 1;
    g_app.opt.memcard_path[0][0] = 0;
    if (getenv("NR_DISC")) nr_strlcpy(g_app.opt.disc_path, getenv("NR_DISC"), sizeof(g_app.opt.disc_path));
    if (!nr_options_parse(&g_app.opt, k, argv)) return 2;
    if (!nr_app_start(&g_app)) return 1;
    if (trials) nr_register_geometry_trials(g_app.p);
#ifdef _WIN32
    { WSADATA w; if (WSAStartup(0x0202, &w)) return 1; }
#endif
    l = socket(AF_INET, SOCK_STREAM, 0);
    memset(&to, 0, sizeof(to));
    to.sin_family = AF_INET; to.sin_port = htons((unsigned short)port); to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (l == BAD_SOCK || bind(l, (struct sockaddr *)&to, sizeof(to)) || listen(l, 1)) { fprintf(stderr, "nr_gdb: port %d cannot be used\n", port); return 1; }
    printf("nr_gdb: waiting on 127.0.0.1:%d\n", port);
    fflush(stdout);
    g_s = accept(l, NULL, NULL);
    closesocket(l);
    if (g_s == BAD_SOCK) return 1;
    setsockopt(g_s, IPPROTO_TCP, TCP_NODELAY, (const char *)&yes, sizeof(yes));
    serve(g_app.p, g_app.p->cpu.pc);
    while (!g_end && !g_app.p->halted) nr_app_frame(&g_app);
    if (g_app.p->halted) fprintf(stderr, "nr_gdb: the machine stopped at %08X\n", g_app.p->cpu.pc);
    closesocket(g_s);
    nr_app_shutdown(&g_app);
    return 0;
}
