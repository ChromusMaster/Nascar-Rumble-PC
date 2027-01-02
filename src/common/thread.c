#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE     /* sched_setaffinity */
#endif
#include "thread.h"

#include <stdlib.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef HANDLE nr_thr;
typedef CRITICAL_SECTION nr_mtx;
typedef CONDITION_VARIABLE nr_cnd;
#define MTX_INIT(m) InitializeCriticalSection(m)
#define MTX_FREE(m) DeleteCriticalSection(m)
#define MTX_LOCK(m) EnterCriticalSection(m)
#define MTX_UNLOCK(m) LeaveCriticalSection(m)
#define CND_INIT(c) InitializeConditionVariable(c)
#define CND_FREE(c) ((void)0)
#define CND_WAIT(c, m) SleepConditionVariableCS(c, m, INFINITE)
#define CND_BCAST(c) WakeAllConditionVariable(c)
#else
#include <pthread.h>
#include <sched.h>
#include <time.h>
#include <unistd.h>
typedef pthread_t nr_thr;
typedef pthread_mutex_t nr_mtx;
typedef pthread_cond_t nr_cnd;
#define MTX_INIT(m) pthread_mutex_init(m, NULL)
#define MTX_FREE(m) pthread_mutex_destroy(m)
#define MTX_LOCK(m) pthread_mutex_lock(m)
#define MTX_UNLOCK(m) pthread_mutex_unlock(m)
#define CND_INIT(c) pthread_cond_init(c, NULL)
#define CND_FREE(c) pthread_cond_destroy(c)
#define CND_WAIT(c, m) pthread_cond_wait(c, m)
#define CND_BCAST(c) pthread_cond_broadcast(c)
#endif

struct nr_pool {
    int nthreads;
    nr_thr thr[16];
    nr_mtx m;
    nr_cnd start, done;
    /* current job */
    nr_job_fn fn;
    void *ctx;
    int n, next, finished;
    unsigned generation;
    bool quit;
};

/* the processors this program may run on, not those of the computer */
int nr_cpu_count(void)
{
#ifdef _WIN32
    DWORD_PTR mine = 0, all = 0;
    int n = 0;
    if (GetProcessAffinityMask(GetCurrentProcess(), &mine, &all)) for (; mine; mine &= mine - 1) n++;
    if (!n) {
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        n = (int)si.dwNumberOfProcessors;
    }
    return n;
#else
    long n;
#ifdef __linux__
    cpu_set_t set;
    if (sched_getaffinity(0, sizeof(set), &set) == 0 && CPU_COUNT(&set) > 0) return CPU_COUNT(&set);
#endif
    n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? (int)n : 1;
#endif
}

int nr_cpu_share(int percent, bool last)
{
#ifdef _WIN32
    DWORD_PTR mine = 0, all = 0, bit;
    int n = 0, want;
    if (GetProcessAffinityMask(GetCurrentProcess(), &mine, &all)) {
        for (bit = all; bit; bit &= bit - 1) n++;
        want = n * percent / 100;
        if (want < 1) want = 1;
        /* side by side: neighbours share a core, which heats fewer of them */
        for (n = 0, bit = mine; bit; bit &= bit - 1) n++;
        if (last) for (; n > want; n--) mine &= mine - 1;
        else {
            DWORD_PTR keep = 0;
            for (bit = mine; want > 0 && bit; want--, bit &= bit - 1) keep |= bit & (~bit + 1);
            mine = keep;
        }
        SetProcessAffinityMask(GetCurrentProcess(), mine);
    }
#elif defined(__linux__)
    cpu_set_t set;
    long all = sysconf(_SC_NPROCESSORS_ONLN);
    if (sched_getaffinity(0, sizeof(set), &set) == 0) {
        int want = (int)(all * percent / 100), n = CPU_COUNT(&set), i;
        if (want < 1) want = 1;
        for (i = 0; i < CPU_SETSIZE && n > want; i++) {
            int c = last ? i : CPU_SETSIZE - 1 - i;
            if (CPU_ISSET(c, &set)) { CPU_CLR(c, &set); n--; }
        }
        sched_setaffinity(0, sizeof(set), &set);
    }
#else
    (void)percent;
    (void)last;
#endif
    return nr_cpu_count();
}

int nr_cpu_limit(int percent)
{
    int n = nr_cpu_share(percent, true);
#ifdef _WIN32
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
#else
    if (nice(5) == -1) { /* no matter */ }
#endif
    return n;
}

void nr_sleep_ms(int ms)
{
#ifdef _WIN32
    Sleep(ms > 0 ? (DWORD)ms : 0);
#else
    struct timespec t;
    t.tv_sec = ms / 1000;
    t.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&t, NULL);
#endif
}

/* takes and runs indices until none are left; called with the lock held */
static void drain(nr_pool *p)
{
    while (p->next < p->n) {
        int i = p->next++;
        nr_job_fn fn = p->fn;
        void *ctx = p->ctx;
        MTX_UNLOCK(&p->m);
        fn(ctx, i);
        MTX_LOCK(&p->m);
        if (++p->finished == p->n) CND_BCAST(&p->done);
    }
}

#ifdef _WIN32
static DWORD WINAPI worker(LPVOID arg)
#else
static void *worker(void *arg)
#endif
{
    nr_pool *p = (nr_pool *)arg;
    unsigned seen = 0;
    MTX_LOCK(&p->m);
    for (;;) {
        while (!p->quit && p->generation == seen) CND_WAIT(&p->start, &p->m);
        if (p->quit) break;
        seen = p->generation;
        drain(p);
    }
    MTX_UNLOCK(&p->m);
    return 0;
}

nr_pool *nr_pool_new(int threads)
{
    nr_pool *p = (nr_pool *)calloc(1, sizeof(nr_pool));
    int i;
    if (!p) return NULL;
    if (threads <= 0) threads = nr_cpu_count();
    if (threads > 16) threads = 16;
    MTX_INIT(&p->m);
    CND_INIT(&p->start);
    CND_INIT(&p->done);
    /* the calling thread works too, so start threads-1 helpers */
    for (i = 0; i < threads - 1; i++) {
#ifdef _WIN32
        p->thr[i] = CreateThread(NULL, 0, worker, p, 0, NULL);
        if (!p->thr[i]) break;
#else
        if (pthread_create(&p->thr[i], NULL, worker, p) != 0) break;
#endif
    }
    p->nthreads = i + 1;
    return p;
}

void nr_pool_free(nr_pool *p)
{
    int i;
    if (!p) return;
    MTX_LOCK(&p->m);
    p->quit = true;
    CND_BCAST(&p->start);
    MTX_UNLOCK(&p->m);
    for (i = 0; i < p->nthreads - 1; i++) {
#ifdef _WIN32
        WaitForSingleObject(p->thr[i], INFINITE);
        CloseHandle(p->thr[i]);
#else
        pthread_join(p->thr[i], NULL);
#endif
    }
    MTX_FREE(&p->m);
    CND_FREE(&p->start);
    CND_FREE(&p->done);
    free(p);
}

int nr_pool_size(const nr_pool *p) { return p ? p->nthreads : 1; }

void nr_pool_run(nr_pool *p, int n, nr_job_fn fn, void *ctx)
{
    int i;
    if (n <= 0) return;
    if (!p || p->nthreads <= 1 || n == 1) {
        for (i = 0; i < n; i++) fn(ctx, i);
        return;
    }
    MTX_LOCK(&p->m);
    p->fn = fn;
    p->ctx = ctx;
    p->n = n;
    p->next = 0;
    p->finished = 0;
    p->generation++;
    CND_BCAST(&p->start);
    drain(p);
    while (p->finished < p->n) CND_WAIT(&p->done, &p->m);
    MTX_UNLOCK(&p->m);
}

/* ------------------------------------------------------------------ worker */

struct nr_worker {
    nr_thr thr;
    nr_mtx m;           /* kicks, done, quit */
    nr_mtx data;        /* the user's shared data (nr_worker_lock) */
    nr_cnd wake, idle;
    nr_cnd news;        /* of the shared data (nr_worker_wait) */
    nr_worker_fn fn;
    void *ctx;
    unsigned kicks, done;
    bool quit;
};

#ifdef _WIN32
static DWORD WINAPI worker_main(LPVOID arg)
#else
static void *worker_main(void *arg)
#endif
{
    nr_worker *w = (nr_worker *)arg;
    MTX_LOCK(&w->m);
    for (;;) {
        unsigned target;
        while (!w->quit && w->done == w->kicks) CND_WAIT(&w->wake, &w->m);
        if (w->quit && w->done == w->kicks) break;
        target = w->kicks;
        MTX_UNLOCK(&w->m);
        w->fn(w->ctx);
        MTX_LOCK(&w->m);
        w->done = target;
        CND_BCAST(&w->idle);
    }
    MTX_UNLOCK(&w->m);
    return 0;
}

nr_worker *nr_worker_new(nr_worker_fn fn, void *ctx)
{
    nr_worker *w = (nr_worker *)calloc(1, sizeof(*w));
    if (!w) return NULL;
    w->fn = fn;
    w->ctx = ctx;
    MTX_INIT(&w->m);
    MTX_INIT(&w->data);
    CND_INIT(&w->wake);
    CND_INIT(&w->idle);
    CND_INIT(&w->news);
#ifdef _WIN32
    w->thr = CreateThread(NULL, 0, worker_main, w, 0, NULL);
    if (!w->thr) { MTX_FREE(&w->m); MTX_FREE(&w->data); free(w); return NULL; }
#else
    if (pthread_create(&w->thr, NULL, worker_main, w) != 0) {
        MTX_FREE(&w->m); MTX_FREE(&w->data); CND_FREE(&w->wake); CND_FREE(&w->idle); CND_FREE(&w->news); free(w);
        return NULL;
    }
#endif
    return w;
}

void nr_worker_kick(nr_worker *w)
{
    MTX_LOCK(&w->m);
    w->kicks++;
    CND_BCAST(&w->wake);
    MTX_UNLOCK(&w->m);
}

void nr_worker_sync(nr_worker *w)
{
    MTX_LOCK(&w->m);
    while (w->done != w->kicks) CND_WAIT(&w->idle, &w->m);
    MTX_UNLOCK(&w->m);
}

void nr_worker_free(nr_worker *w)
{
    if (!w) return;
    MTX_LOCK(&w->m);
    w->quit = true;
    CND_BCAST(&w->wake);
    MTX_UNLOCK(&w->m);
#ifdef _WIN32
    WaitForSingleObject(w->thr, INFINITE);
    CloseHandle(w->thr);
#else
    pthread_join(w->thr, NULL);
#endif
    MTX_FREE(&w->m);
    MTX_FREE(&w->data);
    CND_FREE(&w->wake);
    CND_FREE(&w->idle);
    CND_FREE(&w->news);
    free(w);
}

void nr_worker_lock(nr_worker *w) { MTX_LOCK(&w->data); }
void nr_worker_unlock(nr_worker *w) { MTX_UNLOCK(&w->data); }
void nr_worker_wait(nr_worker *w) { CND_WAIT(&w->news, &w->data); }
void nr_worker_signal(nr_worker *w) { CND_BCAST(&w->news); }
