#include "timsort.h"
#include "common.h"
#include <pthread.h>
#include <time.h>
#include <errno.h>

typedef struct {
    int *a, *tmp;
    size_t n, chunks, workers;
    pthread_mutex_t lock;
    pthread_cond_t work, finished;
    size_t generation, width, pending, tasks;
    int stopping;
} Pool;

typedef struct {
    Pool *pool;
    size_t id;
} Worker;

/* Non-overlapping, almost equal chunks, even if n is not divisible by P. */
static size_t boundary(const Pool *p, size_t i) {
    if (i > p->chunks) i = p->chunks;
    return (p->n / p->chunks) * i + (p->n % p->chunks) * i / p->chunks;
}

static void *worker_main(void *arg) {
    Worker *w = arg;
    Pool *p = w->pool;
    size_t seen = 0;
    for (;;) {
        thread_check(pthread_mutex_lock(&p->lock), "mutex lock");
        while (!p->stopping && seen == p->generation)
            thread_check(pthread_cond_wait(&p->work, &p->lock), "cond wait");
        if (p->stopping) {
            thread_check(pthread_mutex_unlock(&p->lock), "mutex unlock");
            return 0;
        }
        seen = p->generation;
        size_t width = p->width, tasks = p->tasks;
        thread_check(pthread_mutex_unlock(&p->lock), "mutex unlock");

        if (w->id < tasks) {
            if (width == 0) {
                size_t l = boundary(p, w->id), r = boundary(p, w->id + 1);
                timsort(p->a + l, p->tmp + l, r - l);
            } else {
                size_t first = 2 * width * w->id;
                merge_runs(p->a, p->tmp, boundary(p, first),
                           boundary(p, first + width),
                           boundary(p, first + 2 * width));
            }
        }

        /* All workers acknowledge each stage before it can change. */
        thread_check(pthread_mutex_lock(&p->lock), "mutex lock");
        if (--p->pending == 0)
            thread_check(pthread_cond_signal(&p->finished), "cond signal");
        thread_check(pthread_mutex_unlock(&p->lock), "mutex unlock");
    }
}

static void stage(Pool *p, size_t width, size_t tasks) {
    thread_check(pthread_mutex_lock(&p->lock), "mutex lock");
    p->width = width;
    p->tasks = tasks;
    p->pending = p->workers;
    ++p->generation;
    thread_check(pthread_cond_broadcast(&p->work), "cond broadcast");
    while (p->pending != 0)
        thread_check(pthread_cond_wait(&p->finished, &p->lock), "cond wait");
    thread_check(pthread_mutex_unlock(&p->lock), "mutex unlock");
}

static void stop_pool(Pool *p, pthread_t *threads, size_t created) {
    thread_check(pthread_mutex_lock(&p->lock), "mutex lock");
    p->stopping = 1;
    thread_check(pthread_cond_broadcast(&p->work), "cond broadcast");
    thread_check(pthread_mutex_unlock(&p->lock), "mutex unlock");
    for (size_t i = 0; i < created; ++i)
        thread_check(pthread_join(threads[i], 0), "pthread_join");
    thread_check(pthread_cond_destroy(&p->finished), "cond destroy");
    thread_check(pthread_cond_destroy(&p->work), "cond destroy");
    thread_check(pthread_mutex_destroy(&p->lock), "mutex destroy");
}

void parallel_timsort(int *a, int *tmp, size_t n, size_t threads,
                      unsigned observe_seconds) {
    Pool p = {0};
    p.a = a; p.tmp = tmp; p.n = n;
    p.workers = threads;
    p.chunks = n < threads ? n : threads;
    pthread_t *ids = allocate(threads * sizeof *ids);
    Worker *args = allocate(threads * sizeof *args);
    thread_check(pthread_mutex_init(&p.lock, 0), "mutex init");
    thread_check(pthread_cond_init(&p.work, 0), "cond init");
    thread_check(pthread_cond_init(&p.finished, 0), "cond init");

    pthread_attr_t attr;
    thread_check(pthread_attr_init(&attr), "attr init");
    thread_check(pthread_attr_setstacksize(&attr, 256 * 1024), "stack size");
    size_t created = 0;
    for (; created < threads; ++created) {
        args[created] = (Worker){&p, created};
        if (pthread_create(&ids[created], &attr, worker_main, &args[created])) break;
    }
    thread_check(pthread_attr_destroy(&attr), "attr destroy");
    if (created != threads) {
        stop_pool(&p, ids, created);
        release(args, threads * sizeof *args);
        release(ids, threads * sizeof *ids);
        fail("pthread_create: cannot create requested worker count");
    }

    /* Optional pause ONLY for demonstrating the OS thread count. */
    if (observe_seconds) {
        print_text(1, "PID=");
        print_u64((uint64_t)getpid());
        print_text(1, "\nWORKERS=");
        print_u64((uint64_t)threads);
        print_text(1, "\n");
        struct timespec delay = {(time_t)observe_seconds, 0};
        while (nanosleep(&delay, &delay) < 0) {
            if (errno != EINTR) fail("nanosleep");
        }
    }

    stage(&p, 0, p.chunks);
    for (size_t width = 1; width < p.chunks; width *= 2) {
        size_t tasks = (p.chunks + 2 * width - 1) / (2 * width);
        stage(&p, width, tasks);
    }
    stop_pool(&p, ids, created);
    release(args, threads * sizeof *args);
    release(ids, threads * sizeof *ids);
}
