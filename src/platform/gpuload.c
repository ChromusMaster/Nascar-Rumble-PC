/* Work of the graphics card for this program (see gpuload.h). */
#include "gpuload.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>

typedef PDH_STATUS (WINAPI *open_fn)(LPCWSTR, DWORD_PTR, PDH_HQUERY *);
typedef PDH_STATUS (WINAPI *add_fn)(PDH_HQUERY, LPCWSTR, DWORD_PTR, PDH_HCOUNTER *);
typedef PDH_STATUS (WINAPI *collect_fn)(PDH_HQUERY);
typedef PDH_STATUS (WINAPI *array_fn)(PDH_HCOUNTER, LPDWORD, LPDWORD, PPDH_RAW_COUNTER_ITEM_W);
typedef PDH_STATUS (WINAPI *close_fn)(PDH_HQUERY);

/* the clock of the card, from the driver interface of Windows (d3dkmthk.h,
 * which not every compiler brings) */
typedef struct { LUID luid; UINT adapter; } kmt_open;
typedef struct { UINT adapter; int type; void *data; UINT size; } kmt_query;
typedef struct { UINT adapter; } kmt_close;
typedef struct {
    UINT32 node, physical;
    ULONGLONG clock, clock_max, clock_max_oc;     /* Hz */
    ULONG voltage, voltage_max, voltage_max_oc;
    ULONGLONG latency;
} kmt_node;
#define KMT_NODE_PERF_DATA 61
typedef LONG (WINAPI *kmt_open_fn)(kmt_open *);
typedef LONG (WINAPI *kmt_query_fn)(const kmt_query *);
typedef LONG (WINAPI *kmt_close_fn)(const kmt_close *);

#define ENGINES 64
#define CARDS 4

struct nr_gpuload {
    HMODULE dll;
    PDH_HQUERY query;
    PDH_HCOUNTER counter;
    collect_fn collect;
    array_fn array;
    close_fn close;
    wchar_t mine[32];               /* how the names of this program's engines begin */
    size_t nmine;
    BYTE *buf;
    DWORD cap;
    /* an engine is not listed while it is not in use: what it did is kept */
    struct { wchar_t name[128]; LONGLONG worked; int card; } e[ENGINES];
    int ne;
    HMODULE gdi;
    kmt_open_fn kopen;
    kmt_query_fn kquery;
    kmt_close_fn kclose;
    struct { LUID luid; UINT physical, handle; } card[CARDS];
    int nc;
    double work;
};

/* the card of an engine: "pid_1_luid_0x00000000_0x0000D182_phys_0_eng_0_engtype_3D"; -1: unknown */
static int card_of(nr_gpuload *g, const wchar_t *name)
{
    const wchar_t *p = wcsstr(name, L"luid_");
    unsigned long hi, lo, phys;
    kmt_open o;
    int k;
    if (!p || !g->kopen || swscanf(p, L"luid_0x%lx_0x%lx_phys_%lu", &hi, &lo, &phys) != 3) return -1;
    for (k = 0; k < g->nc; k++) if (g->card[k].luid.LowPart == lo && g->card[k].luid.HighPart == (LONG)hi && g->card[k].physical == phys) return k;
    if (g->nc == CARDS) return -1;
    memset(&o, 0, sizeof(o));
    o.luid.LowPart = lo;
    o.luid.HighPart = (LONG)hi;
    if (g->kopen(&o) != 0) return -1;
    g->card[g->nc].luid = o.luid;
    g->card[g->nc].physical = (UINT)phys;
    g->card[g->nc].handle = o.adapter;
    return g->nc++;
}

/* how fast the card runs now, of the most it can; 1 when it does not tell */
static double clock_of(const nr_gpuload *g, int card)
{
    kmt_node n;
    kmt_query q;
    ULONGLONG top;
    if (card < 0) return 1.0;
    memset(&n, 0, sizeof(n));
    n.physical = g->card[card].physical;            /* node 0 draws */
    q.adapter = g->card[card].handle;
    q.type = KMT_NODE_PERF_DATA;
    q.data = &n;
    q.size = sizeof(n);
    if (g->kquery(&q) != 0) return 1.0;
    top = n.clock_max_oc > n.clock_max ? n.clock_max_oc : n.clock_max;
    return n.clock && top && n.clock < top ? (double)n.clock / (double)top : 1.0;
}

nr_gpuload *nr_gpuload_open(void)
{
    nr_gpuload *g = (nr_gpuload *)calloc(1, sizeof(*g));
    open_fn open;
    add_fn add;
    if (!g) return NULL;
    g->dll = LoadLibraryExA("pdh.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (g->dll) {
        open = (open_fn)(void (*)(void))GetProcAddress(g->dll, "PdhOpenQueryW");
        add = (add_fn)(void (*)(void))GetProcAddress(g->dll, "PdhAddEnglishCounterW");
        g->collect = (collect_fn)(void (*)(void))GetProcAddress(g->dll, "PdhCollectQueryData");
        g->array = (array_fn)(void (*)(void))GetProcAddress(g->dll, "PdhGetRawCounterArrayW");
        g->close = (close_fn)(void (*)(void))GetProcAddress(g->dll, "PdhCloseQuery");
        if (open && add && g->collect && g->array && g->close && open(NULL, 0, &g->query) == ERROR_SUCCESS) {
            _snwprintf(g->mine, NR_ARRAY_COUNT(g->mine) - 1, L"pid_%lu_", (unsigned long)GetCurrentProcessId());
            g->nmine = wcslen(g->mine);
            if (add(g->query, L"\\GPU Engine(*)\\Running Time", 0, &g->counter) == ERROR_SUCCESS && g->collect(g->query) == ERROR_SUCCESS) {
                g->gdi = LoadLibraryExA("gdi32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
                if (g->gdi) {
                    g->kopen = (kmt_open_fn)(void (*)(void))GetProcAddress(g->gdi, "D3DKMTOpenAdapterFromLuid");
                    g->kquery = (kmt_query_fn)(void (*)(void))GetProcAddress(g->gdi, "D3DKMTQueryAdapterInfo");
                    g->kclose = (kmt_close_fn)(void (*)(void))GetProcAddress(g->gdi, "D3DKMTCloseAdapter");
                    if (!g->kquery || !g->kclose) g->kopen = NULL;
                }
                return g;
            }
            g->close(g->query);
        }
        FreeLibrary(g->dll);
    }
    free(g);
    return NULL;
}

void nr_gpuload_close(nr_gpuload *g)
{
    int k;
    if (!g) return;
    for (k = 0; k < g->nc; k++) {
        kmt_close c;
        c.adapter = g->card[k].handle;
        g->kclose(&c);
    }
    if (g->gdi) FreeLibrary(g->gdi);
    g->close(g->query);
    FreeLibrary(g->dll);
    free(g->buf);
    free(g);
}

double nr_gpuload_worked(nr_gpuload *g)
{
    DWORD size = g->cap, n = 0, i;
    LONGLONG more[CARDS + 1] = { 0 };         /* since the last time, per card; [0] unknown ones */
    PDH_STATUS r;
    int k;
    if (g->collect(g->query) == ERROR_SUCCESS) {
        r = g->array(g->counter, &size, &n, (PPDH_RAW_COUNTER_ITEM_W)(void *)g->buf);
        if (r == (PDH_STATUS)PDH_MORE_DATA) {
            BYTE *b;
            size += 16384;                    /* engines come and go */
            b = (BYTE *)realloc(g->buf, size);
            if (b) { g->buf = b; g->cap = size; r = g->array(g->counter, &size, &n, (PPDH_RAW_COUNTER_ITEM_W)(void *)g->buf); }
        }
        for (i = 0; r == ERROR_SUCCESS && g->buf && i < n; i++) {
            const PDH_RAW_COUNTER_ITEM_W *it = (const PDH_RAW_COUNTER_ITEM_W *)(const void *)g->buf + i;
            if (wcsncmp(it->szName, g->mine, g->nmine) != 0) continue;
            for (k = 0; k < g->ne; k++) if (wcscmp(g->e[k].name, it->szName) == 0) break;
            if (k == g->ne) {
                if (k == ENGINES || wcslen(it->szName) >= NR_ARRAY_COUNT(g->e[0].name)) continue;
                wcscpy(g->e[k].name, it->szName);
                g->e[k].card = card_of(g, it->szName);
                g->ne++;
            }
            if (it->RawValue.FirstValue > g->e[k].worked) {
                more[g->e[k].card + 1] += it->RawValue.FirstValue - g->e[k].worked;
                g->e[k].worked = it->RawValue.FirstValue;
            }
        }
    }
    for (k = 0; k <= g->nc; k++) if (more[k]) g->work += (double)more[k] / 1e7 * clock_of(g, k - 1);     /* in units of 100 ns */
    return g->work;
}

#elif defined(__linux__)

#include <dirent.h>

struct nr_gpuload { double last; };

/* The drivers write "drm-engine-<name>: <n> ns" for every open file of the
 * card, and "drm-client-id:" to tell copies of the same one apart. */
static bool sum_files(double *seconds)
{
    DIR *d = opendir("/proc/self/fdinfo");
    struct dirent *e;
    unsigned long long client[32], sum = 0;
    int nc = 0, k;
    bool any = false;
    if (!d) return false;
    while ((e = readdir(d)) != NULL) {
        char path[300], line[256];
        unsigned long long id = 0, ns, mine = 0;
        bool drm = false, has_id = false;
        FILE *f;
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        snprintf(path, sizeof(path), "/proc/self/fdinfo/%s", e->d_name);
        f = fopen(path, "r");
        if (!f) continue;
        while (fgets(line, sizeof(line), f)) {
            const char *colon = strchr(line, ':');
            if (sscanf(line, "drm-client-id: %llu", &id) == 1) has_id = true;
            else if (colon && strncmp(line, "drm-engine-", 11) == 0 && strncmp(line, "drm-engine-capacity-", 20) != 0 &&
                     strstr(colon, " ns") && sscanf(colon + 1, "%llu", &ns) == 1) { mine += ns; drm = true; }
        }
        fclose(f);
        if (!drm) continue;
        any = true;
        if (has_id) {
            for (k = 0; k < nc; k++) if (client[k] == id) break;
            if (k < nc) continue;
            if (nc < (int)NR_ARRAY_COUNT(client)) client[nc++] = id;
        }
        sum += mine;
    }
    closedir(d);
    *seconds = (double)sum / 1e9;
    return any;
}

nr_gpuload *nr_gpuload_open(void)
{
    double s;
    return sum_files(&s) ? (nr_gpuload *)calloc(1, sizeof(nr_gpuload)) : NULL;
}

void nr_gpuload_close(nr_gpuload *g) { free(g); }

double nr_gpuload_worked(nr_gpuload *g)
{
    double s;
    if (sum_files(&s) && s > g->last) g->last = s;
    return g->last;
}

#else

struct nr_gpuload { int none; };
nr_gpuload *nr_gpuload_open(void) { return NULL; }
void nr_gpuload_close(nr_gpuload *g) { free(g); }
double nr_gpuload_worked(nr_gpuload *g) { (void)g; return 0.0; }

#endif
