/* Minimal worker pool (POSIX threads or Win32), used by the software
 * renderer to rasterise horizontal bands in parallel. */
#ifndef NR_THREAD_H
#define NR_THREAD_H

#include "common.h"

typedef void (*nr_job_fn)(void *ctx, int index);
typedef struct nr_pool nr_pool;

/* logical processors this program may use */
int nr_cpu_count(void);
/* keeps this program and those it starts to this share of the computer's
 * processors: the first ones (the fast ones where they differ), or the last
 * ones. Returns how many it may use now (at least one). */
int nr_cpu_share(int percent, bool last);
/* the same with the last ones, below the priority of what the user is doing.
 * For tests and tools. */
int nr_cpu_limit(int percent);
void nr_sleep_ms(int ms);
/* threads = 0 -> one per logical CPU (at most 16) */
nr_pool *nr_pool_new(int threads);
void nr_pool_free(nr_pool *p);
int nr_pool_size(const nr_pool *p);
/* Runs fn(ctx, i) for i in [0, n) on the pool (the caller participates) and
 * returns when all calls have finished. */
void nr_pool_run(nr_pool *p, int n, nr_job_fn fn, void *ctx);

/* One long-lived thread for a stream of work (the audio processing): fn(ctx)
 * runs on it after each kick and returns when it has nothing left to do.
 * The lock protects the data shared with fn. */
typedef struct nr_worker nr_worker;
typedef void (*nr_worker_fn)(void *ctx);
nr_worker *nr_worker_new(nr_worker_fn fn, void *ctx);   /* NULL if no thread can start */
void nr_worker_kick(nr_worker *w);                      /* new work: fn runs again */
void nr_worker_sync(nr_worker *w);                      /* returns once fn ran after the last kick */
void nr_worker_free(nr_worker *w);                      /* finishes the work, stops the thread */
void nr_worker_lock(nr_worker *w);
void nr_worker_unlock(nr_worker *w);
/* With the lock held: sleeps until nr_worker_signal and has the lock again.
 * It may also wake up for no reason: ask again for what was waited for. */
void nr_worker_wait(nr_worker *w);
void nr_worker_signal(nr_worker *w);                    /* with the lock held too */

#endif
