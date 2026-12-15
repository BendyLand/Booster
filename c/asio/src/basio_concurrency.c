/*
 * basio_concurrency.c - Fixed work-stealing thread_pool & bounded sync/async channel
 */

#include "basio_internal.h"

/* =========================================================================
 * 1. Fixed Work-Stealing `thread_pool` (`basio_thread_pool_t`)
 * ========================================================================= */
typedef struct {
    basio_post_fn fn;
    void         *arg;
} ba_pool_job_t;

typedef struct {
    pthread_t            tid;
    bool                 started;
    size_t               index;
    basio_thread_pool_t *pool;

    /* Leaf lock protecting double-ended work-stealing ring buffer */
    pthread_mutex_t      dq_mtx;
    ba_pool_job_t       *ring;
    size_t               cap;
    size_t               head;
    size_t               count;
} ba_worker_t;

struct basio_thread_pool {
    basio_alloc_t   *alloc;
    ba_worker_t     *workers;
    size_t           num_threads;

    /* Top-level lock (`sleep_mtx -> dq_mtx`, never reversed) */
    pthread_mutex_t  sleep_mtx;
    pthread_cond_t   work_cv;
    pthread_cond_t   idle_cv;
    size_t           in_flight;
    size_t           rr_cursor;
    bool             stopping;
    bool             threads_joined;
};

static bool ba_dq_push_back(basio_alloc_t *a, ba_worker_t *w, basio_post_fn fn, void *arg) {
    pthread_mutex_lock(&w->dq_mtx);
    if (w->count == w->cap) {
        size_t ncap = (w->cap == 0) ? 32u : (w->cap * 2u);
        ba_pool_job_t *nr = (ba_pool_job_t *)ba_alloc(a, ncap * sizeof(ba_pool_job_t));
        if (!nr) {
            pthread_mutex_unlock(&w->dq_mtx);
            return false;
        }
        for (size_t i = 0; i < w->count; ++i) {
            nr[i] = w->ring[(w->head + i) % w->cap];
        }
        if (w->ring) {
            ba_free(a, w->ring, w->cap * sizeof(ba_pool_job_t));
        }
        w->ring = nr;
        w->cap  = ncap;
        w->head = 0;
    }
    size_t tail = (w->head + w->count) % w->cap;
    w->ring[tail].fn  = fn;
    w->ring[tail].arg = arg;
    w->count++;
    pthread_mutex_unlock(&w->dq_mtx);
    return true;
}

/* Local worker pops LIFO from tail for cache locality */
static bool ba_dq_pop_local_lifo(ba_worker_t *w, ba_pool_job_t *out_job) {
    pthread_mutex_lock(&w->dq_mtx);
    if (w->count == 0) {
        pthread_mutex_unlock(&w->dq_mtx);
        return false;
    }
    w->count--;
    size_t tail = (w->head + w->count) % w->cap;
    *out_job = w->ring[tail];
    pthread_mutex_unlock(&w->dq_mtx);
    return true;
}

/* Peer worker steals FIFO from head for coarse-grained parallelism */
static bool ba_dq_steal_fifo(ba_worker_t *victim, ba_pool_job_t *out_job) {
    pthread_mutex_lock(&victim->dq_mtx);
    if (victim->count == 0) {
        pthread_mutex_unlock(&victim->dq_mtx);
        return false;
    }
    *out_job = victim->ring[victim->head];
    victim->head = (victim->head + 1u) % victim->cap;
    victim->count--;
    pthread_mutex_unlock(&victim->dq_mtx);
    return true;
}

static bool ba_any_deque_nonempty_locked(basio_thread_pool_t *pool) {
    for (size_t i = 0; i < pool->num_threads; ++i) {
        pthread_mutex_lock(&pool->workers[i].dq_mtx);
        size_t c = pool->workers[i].count;
        pthread_mutex_unlock(&pool->workers[i].dq_mtx);
        if (c > 0) return true;
    }
    return false;
}

static void *ba_pool_worker_main(void *arg) {
    ba_worker_t *me = (ba_worker_t *)arg;
    basio_thread_pool_t *pool = me->pool;
    const size_t n = pool->num_threads;

    for (;;) {
        ba_pool_job_t job;
        bool got = ba_dq_pop_local_lifo(me, &job);
        if (!got) {
            for (size_t step = 1u; step < n; ++step) {
                size_t peer = (me->index + step) % n;
                if (ba_dq_steal_fifo(&pool->workers[peer], &job)) {
                    got = true;
                    break;
                }
            }
        }

        if (got) {
            if (job.fn) {
                job.fn(job.arg);
            }
            pthread_mutex_lock(&pool->sleep_mtx);
            if (pool->in_flight > 0) {
                pool->in_flight--;
                if (pool->in_flight == 0) {
                    pthread_cond_broadcast(&pool->idle_cv);
                }
            }
            pthread_mutex_unlock(&pool->sleep_mtx);
            continue;
        }

        pthread_mutex_lock(&pool->sleep_mtx);
        if (pool->stopping) {
            pthread_mutex_unlock(&pool->sleep_mtx);
            break;
        }
        if (ba_any_deque_nonempty_locked(pool)) {
            pthread_mutex_unlock(&pool->sleep_mtx);
            continue;
        }
        pthread_cond_wait(&pool->work_cv, &pool->sleep_mtx);
        pthread_mutex_unlock(&pool->sleep_mtx);
    }
    return NULL;
}

BASIO_API basio_thread_pool_t *basio_pool_create(size_t num_threads, basio_alloc_t *alloc) {
    if (num_threads == 0) num_threads = 4u;
    basio_alloc_t *a = ba_resolve_alloc(alloc);

    basio_thread_pool_t *pool = (basio_thread_pool_t *)ba_alloc(a, sizeof(basio_thread_pool_t));
    if (!pool) return NULL;
    memset(pool, 0, sizeof(*pool));
    pool->alloc       = a;
    pool->num_threads = num_threads;

    if (pthread_mutex_init(&pool->sleep_mtx, NULL) != 0) {
        ba_free(a, pool, sizeof(basio_thread_pool_t));
        return NULL;
    }
    if (pthread_cond_init(&pool->work_cv, NULL) != 0) {
        pthread_mutex_destroy(&pool->sleep_mtx);
        ba_free(a, pool, sizeof(basio_thread_pool_t));
        return NULL;
    }
    if (pthread_cond_init(&pool->idle_cv, NULL) != 0) {
        pthread_cond_destroy(&pool->work_cv);
        pthread_mutex_destroy(&pool->sleep_mtx);
        ba_free(a, pool, sizeof(basio_thread_pool_t));
        return NULL;
    }

    pool->workers = (ba_worker_t *)ba_alloc(a, num_threads * sizeof(ba_worker_t));
    if (!pool->workers) {
        pthread_cond_destroy(&pool->idle_cv);
        pthread_cond_destroy(&pool->work_cv);
        pthread_mutex_destroy(&pool->sleep_mtx);
        ba_free(a, pool, sizeof(basio_thread_pool_t));
        return NULL;
    }
    memset(pool->workers, 0, num_threads * sizeof(ba_worker_t));

    for (size_t i = 0; i < num_threads; ++i) {
        pool->workers[i].index = i;
        pool->workers[i].pool  = pool;
        if (pthread_mutex_init(&pool->workers[i].dq_mtx, NULL) != 0) {
            for (size_t k = 0; k < i; ++k) pthread_mutex_destroy(&pool->workers[k].dq_mtx);
            ba_free(a, pool->workers, num_threads * sizeof(ba_worker_t));
            pthread_cond_destroy(&pool->idle_cv);
            pthread_cond_destroy(&pool->work_cv);
            pthread_mutex_destroy(&pool->sleep_mtx);
            ba_free(a, pool, sizeof(basio_thread_pool_t));
            return NULL;
        }
    }

    for (size_t i = 0; i < num_threads; ++i) {
        if (pthread_create(&pool->workers[i].tid, NULL, ba_pool_worker_main, &pool->workers[i]) != 0) {
            basio_pool_stop(pool);
            for (size_t k = 0; k < num_threads; ++k) {
                pthread_mutex_destroy(&pool->workers[k].dq_mtx);
            }
            ba_free(a, pool->workers, num_threads * sizeof(ba_worker_t));
            pthread_cond_destroy(&pool->idle_cv);
            pthread_cond_destroy(&pool->work_cv);
            pthread_mutex_destroy(&pool->sleep_mtx);
            ba_free(a, pool, sizeof(basio_thread_pool_t));
            return NULL;
        }
        pool->workers[i].started = true;
    }

    return pool;
}

BASIO_API size_t basio_pool_num_threads(const basio_thread_pool_t *pool) {
    return pool ? pool->num_threads : 0;
}

BASIO_API bool basio_pool_post(basio_thread_pool_t *pool, basio_post_fn fn, void *arg) {
    if (!pool || !fn) return false;

    pthread_t self = pthread_self();
    size_t target = SIZE_MAX;
    for (size_t i = 0; i < pool->num_threads; ++i) {
        if (pool->workers[i].started && pthread_equal(self, pool->workers[i].tid)) {
            target = i;
            break;
        }
    }

    pthread_mutex_lock(&pool->sleep_mtx);
    if (pool->stopping) {
        pthread_mutex_unlock(&pool->sleep_mtx);
        return false;
    }
    pool->in_flight++;
    if (target == SIZE_MAX) {
        target = pool->rr_cursor % pool->num_threads;
        pool->rr_cursor++;
    }
    pthread_mutex_unlock(&pool->sleep_mtx);

    if (!ba_dq_push_back(pool->alloc, &pool->workers[target], fn, arg)) {
        pthread_mutex_lock(&pool->sleep_mtx);
        pool->in_flight--;
        if (pool->in_flight == 0) pthread_cond_broadcast(&pool->idle_cv);
        pthread_mutex_unlock(&pool->sleep_mtx);
        return false;
    }

    pthread_mutex_lock(&pool->sleep_mtx);
    pthread_cond_signal(&pool->work_cv);
    pthread_mutex_unlock(&pool->sleep_mtx);
    return true;
}

BASIO_API void basio_pool_wait(basio_thread_pool_t *pool) {
    if (!pool) return;
    pthread_mutex_lock(&pool->sleep_mtx);
    while (!pool->stopping && pool->in_flight > 0) {
        pthread_cond_wait(&pool->idle_cv, &pool->sleep_mtx);
    }
    pthread_mutex_unlock(&pool->sleep_mtx);
}

BASIO_API void basio_pool_stop(basio_thread_pool_t *pool) {
    if (!pool) return;
    pthread_mutex_lock(&pool->sleep_mtx);
    if (pool->threads_joined) {
        pthread_mutex_unlock(&pool->sleep_mtx);
        return;
    }
    pool->stopping = true;

    /* Discard any unstarted queued tasks so workers exit immediately */
    for (size_t i = 0; i < pool->num_threads; ++i) {
        pthread_mutex_lock(&pool->workers[i].dq_mtx);
        size_t dropped = pool->workers[i].count;
        pool->workers[i].count = 0;
        pool->workers[i].head  = 0;
        pthread_mutex_unlock(&pool->workers[i].dq_mtx);
        if (pool->in_flight >= dropped) pool->in_flight -= dropped;
        else                            pool->in_flight = 0;
    }

    pool->threads_joined = true;
    pthread_cond_broadcast(&pool->work_cv);
    pthread_cond_broadcast(&pool->idle_cv);
    pthread_mutex_unlock(&pool->sleep_mtx);

    for (size_t i = 0; i < pool->num_threads; ++i) {
        if (pool->workers[i].started) {
            (void)pthread_join(pool->workers[i].tid, NULL);
            pool->workers[i].started = false;
        }
    }
}

BASIO_API void basio_pool_destroy(basio_thread_pool_t *pool) {
    if (!pool) return;
    basio_alloc_t *a = pool->alloc;
    basio_pool_wait(pool);
    basio_pool_stop(pool);

    for (size_t i = 0; i < pool->num_threads; ++i) {
        if (pool->workers[i].ring) {
            ba_free(a, pool->workers[i].ring, pool->workers[i].cap * sizeof(ba_pool_job_t));
        }
        pthread_mutex_destroy(&pool->workers[i].dq_mtx);
    }
    ba_free(a, pool->workers, pool->num_threads * sizeof(ba_worker_t));
    pthread_cond_destroy(&pool->idle_cv);
    pthread_cond_destroy(&pool->work_cv);
    pthread_mutex_destroy(&pool->sleep_mtx);
    ba_free(a, pool, sizeof(basio_thread_pool_t));
}

/* =========================================================================
 * 2. Bounded MPMC Sync + Reactor Async `channel` (`basio_channel_t`)
 * ========================================================================= */
typedef struct ba_chan_waiter {
    struct ba_chan_waiter *next;
    basio_ctx_t           *ctx;
    basio_wait_cb          cb;
    void                  *ud;
    void                  *dst_buf; /* Used for async_recv; for async_send, payload follows struct */
} ba_chan_waiter_t;

struct basio_channel {
    basio_alloc_t    *alloc;
    pthread_mutex_t   mtx;
    pthread_cond_t    not_full_cv;
    pthread_cond_t    not_empty_cv;
    uint8_t          *ring;
    size_t            elem_size;
    size_t            capacity;
    size_t            head;
    size_t            count;
    bool              closed;

    ba_chan_waiter_t *tx_head;
    ba_chan_waiter_t *tx_tail;
    ba_chan_waiter_t *rx_head;
    ba_chan_waiter_t *rx_tail;
};

static struct timespec ba_realtime_deadline(uint64_t timeout_ns) {
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) {
        ts.tv_sec = 0;
        ts.tv_nsec = 0;
    }
    uint64_t total_ns = (uint64_t)ts.tv_nsec + (timeout_ns % BASIO_NS_PER_SEC);
    ts.tv_sec += (time_t)(timeout_ns / BASIO_NS_PER_SEC) + (time_t)(total_ns / BASIO_NS_PER_SEC);
    ts.tv_nsec = (long)(total_ns % BASIO_NS_PER_SEC);
    return ts;
}

static void ba_complete_chan_waiter(basio_alloc_t *a, size_t alloc_bytes, ba_chan_waiter_t *w, int err) {
    basio_ctx_t  *ctx = w->ctx;
    basio_wait_cb cb  = w->cb;
    void         *ud  = w->ud;
    ba_free(a, w, alloc_bytes);
    /* Post completion BEFORE releasing work guard so `ctx` never sees 0 outstanding work prematurely */
    (void)basio_priv_ctx_post_wait_cb(ctx, cb, err, ud);
    basio_ctx_work_release(ctx);
}

BASIO_API basio_channel_t *basio_channel_create(size_t elem_size, size_t capacity, basio_alloc_t *alloc) {
    if (elem_size == 0 || capacity == 0) return NULL;
    basio_alloc_t *a = ba_resolve_alloc(alloc);

    basio_channel_t *ch = (basio_channel_t *)ba_alloc(a, sizeof(basio_channel_t));
    if (!ch) return NULL;
    memset(ch, 0, sizeof(*ch));
    ch->alloc     = a;
    ch->elem_size = elem_size;
    ch->capacity  = capacity;

    ch->ring = (uint8_t *)ba_alloc(a, elem_size * capacity);
    if (!ch->ring) {
        ba_free(a, ch, sizeof(basio_channel_t));
        return NULL;
    }

    if (pthread_mutex_init(&ch->mtx, NULL) != 0) {
        ba_free(a, ch->ring, elem_size * capacity);
        ba_free(a, ch, sizeof(basio_channel_t));
        return NULL;
    }
    if (pthread_cond_init(&ch->not_full_cv, NULL) != 0) {
        pthread_mutex_destroy(&ch->mtx);
        ba_free(a, ch->ring, elem_size * capacity);
        ba_free(a, ch, sizeof(basio_channel_t));
        return NULL;
    }
    if (pthread_cond_init(&ch->not_empty_cv, NULL) != 0) {
        pthread_cond_destroy(&ch->not_full_cv);
        pthread_mutex_destroy(&ch->mtx);
        ba_free(a, ch->ring, elem_size * capacity);
        ba_free(a, ch, sizeof(basio_channel_t));
        return NULL;
    }
    return ch;
}

BASIO_API void basio_channel_close(basio_channel_t *ch) {
    if (!ch) return;
    pthread_mutex_lock(&ch->mtx);
    ch->closed = true;
    ba_chan_waiter_t *tx_list = ch->tx_head;
    ba_chan_waiter_t *rx_list = ch->rx_head;
    ch->tx_head = ch->tx_tail = NULL;
    ch->rx_head = ch->rx_tail = NULL;
    pthread_cond_broadcast(&ch->not_full_cv);
    pthread_cond_broadcast(&ch->not_empty_cv);
    pthread_mutex_unlock(&ch->mtx);

    size_t tx_bytes = sizeof(ba_chan_waiter_t) + ch->elem_size;
    while (tx_list) {
        ba_chan_waiter_t *next = tx_list->next;
        ba_complete_chan_waiter(ch->alloc, tx_bytes, tx_list, EPIPE);
        tx_list = next;
    }
    while (rx_list) {
        ba_chan_waiter_t *next = rx_list->next;
        ba_complete_chan_waiter(ch->alloc, sizeof(ba_chan_waiter_t), rx_list, EPIPE);
        rx_list = next;
    }
}

BASIO_API void basio_channel_destroy(basio_channel_t *ch) {
    if (!ch) return;
    basio_alloc_t *a = ch->alloc;
    basio_channel_close(ch);
    pthread_cond_destroy(&ch->not_empty_cv);
    pthread_cond_destroy(&ch->not_full_cv);
    pthread_mutex_destroy(&ch->mtx);
    ba_free(a, ch->ring, ch->elem_size * ch->capacity);
    ba_free(a, ch, sizeof(basio_channel_t));
}

BASIO_API bool basio_channel_is_open(const basio_channel_t *ch) {
    if (!ch) return false;
    pthread_mutex_lock((pthread_mutex_t *)&ch->mtx);
    bool open = !ch->closed;
    pthread_mutex_unlock((pthread_mutex_t *)&ch->mtx);
    return open;
}

BASIO_API size_t basio_channel_size(const basio_channel_t *ch) {
    if (!ch) return 0;
    pthread_mutex_lock((pthread_mutex_t *)&ch->mtx);
    size_t n = ch->count;
    pthread_mutex_unlock((pthread_mutex_t *)&ch->mtx);
    return n;
}

BASIO_API size_t basio_channel_capacity(const basio_channel_t *ch) {
    return ch ? ch->capacity : 0;
}

static int ba_chan_send_impl(basio_channel_t *ch, const void *elem, bool block, bool timed, uint64_t timeout_ns) {
    if (!ch || !elem) return EINVAL;
    struct timespec dl;
    if (block && timed) {
        dl = ba_realtime_deadline(timeout_ns);
    }

    pthread_mutex_lock(&ch->mtx);
    for (;;) {
        if (ch->closed) {
            pthread_mutex_unlock(&ch->mtx);
            return EPIPE;
        }
        /* Direct handoff to a parked async_recv waiter */
        if (ch->rx_head) {
            ba_chan_waiter_t *rw = ch->rx_head;
            ch->rx_head = rw->next;
            if (!ch->rx_head) ch->rx_tail = NULL;
            if (rw->dst_buf) memcpy(rw->dst_buf, elem, ch->elem_size);
            pthread_mutex_unlock(&ch->mtx);
            ba_complete_chan_waiter(ch->alloc, sizeof(ba_chan_waiter_t), rw, 0);
            return 0;
        }
        if (ch->count < ch->capacity) {
            size_t tail = (ch->head + ch->count) % ch->capacity;
            memcpy(ch->ring + tail * ch->elem_size, elem, ch->elem_size);
            ch->count++;
            pthread_cond_signal(&ch->not_empty_cv);
            pthread_mutex_unlock(&ch->mtx);
            return 0;
        }
        if (!block) {
            pthread_mutex_unlock(&ch->mtx);
            return EAGAIN;
        }
        if (timed) {
            int rc = pthread_cond_timedwait(&ch->not_full_cv, &ch->mtx, &dl);
            if (rc == ETIMEDOUT) {
                pthread_mutex_unlock(&ch->mtx);
                return ETIMEDOUT;
            }
        } else {
            pthread_cond_wait(&ch->not_full_cv, &ch->mtx);
        }
    }
}

static int ba_chan_recv_impl(basio_channel_t *ch, void *out_elem, bool block, bool timed, uint64_t timeout_ns) {
    if (!ch || !out_elem) return EINVAL;
    struct timespec dl;
    if (block && timed) {
        dl = ba_realtime_deadline(timeout_ns);
    }

    pthread_mutex_lock(&ch->mtx);
    for (;;) {
        if (ch->count > 0) {
            memcpy(out_elem, ch->ring + ch->head * ch->elem_size, ch->elem_size);
            ch->head = (ch->head + 1u) % ch->capacity;
            ch->count--;

            /* Promote a parked async_send waiter into the newly freed ring slot */
            ba_chan_waiter_t *tw = ch->tx_head;
            if (tw) {
                ch->tx_head = tw->next;
                if (!ch->tx_head) ch->tx_tail = NULL;
                size_t tail = (ch->head + ch->count) % ch->capacity;
                memcpy(ch->ring + tail * ch->elem_size, (const uint8_t *)(tw + 1), ch->elem_size);
                ch->count++;
                pthread_mutex_unlock(&ch->mtx);
                ba_complete_chan_waiter(ch->alloc, sizeof(ba_chan_waiter_t) + ch->elem_size, tw, 0);
                return 0;
            }

            pthread_cond_signal(&ch->not_full_cv);
            pthread_mutex_unlock(&ch->mtx);
            return 0;
        }
        if (ch->closed) {
            pthread_mutex_unlock(&ch->mtx);
            return EPIPE;
        }
        if (!block) {
            pthread_mutex_unlock(&ch->mtx);
            return EAGAIN;
        }
        if (timed) {
            int rc = pthread_cond_timedwait(&ch->not_empty_cv, &ch->mtx, &dl);
            if (rc == ETIMEDOUT) {
                pthread_mutex_unlock(&ch->mtx);
                return ETIMEDOUT;
            }
        } else {
            pthread_cond_wait(&ch->not_empty_cv, &ch->mtx);
        }
    }
}

BASIO_API int basio_channel_try_send(basio_channel_t *ch, const void *elem) {
    return ba_chan_send_impl(ch, elem, false, false, 0);
}

BASIO_API int basio_channel_try_recv(basio_channel_t *ch, void *out_elem) {
    return ba_chan_recv_impl(ch, out_elem, false, false, 0);
}

BASIO_API int basio_channel_send(basio_channel_t *ch, const void *elem) {
    return ba_chan_send_impl(ch, elem, true, false, 0);
}

BASIO_API int basio_channel_recv(basio_channel_t *ch, void *out_elem) {
    return ba_chan_recv_impl(ch, out_elem, true, false, 0);
}

BASIO_API int basio_channel_timed_send(basio_channel_t *ch, const void *elem, uint64_t timeout_ns) {
    return ba_chan_send_impl(ch, elem, true, true, timeout_ns);
}

BASIO_API int basio_channel_timed_recv(basio_channel_t *ch, void *out_elem, uint64_t timeout_ns) {
    return ba_chan_recv_impl(ch, out_elem, true, true, timeout_ns);
}

BASIO_API bool basio_channel_async_send(
    basio_channel_t *ch,
    basio_ctx_t     *ctx,
    const void      *elem,
    basio_wait_cb    cb,
    void            *user_data)
{
    if (!ch || !ctx || !elem || !cb) return false;

    pthread_mutex_lock(&ch->mtx);
    if (ch->closed) {
        pthread_mutex_unlock(&ch->mtx);
        return basio_priv_ctx_post_wait_cb(ctx, cb, EPIPE, user_data);
    }
    if (ch->rx_head) {
        ba_chan_waiter_t *rw = ch->rx_head;
        ch->rx_head = rw->next;
        if (!ch->rx_head) ch->rx_tail = NULL;
        if (rw->dst_buf) memcpy(rw->dst_buf, elem, ch->elem_size);
        pthread_mutex_unlock(&ch->mtx);
        ba_complete_chan_waiter(ch->alloc, sizeof(ba_chan_waiter_t), rw, 0);
        return basio_priv_ctx_post_wait_cb(ctx, cb, 0, user_data);
    }
    if (ch->count < ch->capacity) {
        size_t tail = (ch->head + ch->count) % ch->capacity;
        memcpy(ch->ring + tail * ch->elem_size, elem, ch->elem_size);
        ch->count++;
        pthread_cond_signal(&ch->not_empty_cv);
        pthread_mutex_unlock(&ch->mtx);
        return basio_priv_ctx_post_wait_cb(ctx, cb, 0, user_data);
    }

    /* Channel is full: enqueue async_send waiter with embedded element copy */
    size_t wbytes = sizeof(ba_chan_waiter_t) + ch->elem_size;
    ba_chan_waiter_t *w = (ba_chan_waiter_t *)ba_alloc(ch->alloc, wbytes);
    if (!w) {
        pthread_mutex_unlock(&ch->mtx);
        return false;
    }
    w->next    = NULL;
    w->ctx     = ctx;
    w->cb      = cb;
    w->ud      = user_data;
    w->dst_buf = NULL;
    memcpy((uint8_t *)(w + 1), elem, ch->elem_size);

    basio_ctx_work_acquire(ctx);
    if (ch->tx_tail) ch->tx_tail->next = w;
    else             ch->tx_head       = w;
    ch->tx_tail = w;
    pthread_mutex_unlock(&ch->mtx);
    return true;
}

BASIO_API bool basio_channel_async_recv(
    basio_channel_t *ch,
    basio_ctx_t     *ctx,
    void            *out_elem,
    basio_wait_cb    cb,
    void            *user_data)
{
    if (!ch || !ctx || !out_elem || !cb) return false;

    pthread_mutex_lock(&ch->mtx);
    if (ch->count > 0) {
        memcpy(out_elem, ch->ring + ch->head * ch->elem_size, ch->elem_size);
        ch->head = (ch->head + 1u) % ch->capacity;
        ch->count--;

        ba_chan_waiter_t *tw = ch->tx_head;
        if (tw) {
            ch->tx_head = tw->next;
            if (!ch->tx_head) ch->tx_tail = NULL;
            size_t tail = (ch->head + ch->count) % ch->capacity;
            memcpy(ch->ring + tail * ch->elem_size, (const uint8_t *)(tw + 1), ch->elem_size);
            ch->count++;
            pthread_mutex_unlock(&ch->mtx);
            ba_complete_chan_waiter(ch->alloc, sizeof(ba_chan_waiter_t) + ch->elem_size, tw, 0);
            return basio_priv_ctx_post_wait_cb(ctx, cb, 0, user_data);
        }

        pthread_cond_signal(&ch->not_full_cv);
        pthread_mutex_unlock(&ch->mtx);
        return basio_priv_ctx_post_wait_cb(ctx, cb, 0, user_data);
    }

    if (ch->closed) {
        pthread_mutex_unlock(&ch->mtx);
        return basio_priv_ctx_post_wait_cb(ctx, cb, EPIPE, user_data);
    }

    /* Channel is empty: enqueue async_recv waiter */
    ba_chan_waiter_t *w = (ba_chan_waiter_t *)ba_alloc(ch->alloc, sizeof(ba_chan_waiter_t));
    if (!w) {
        pthread_mutex_unlock(&ch->mtx);
        return false;
    }
    w->next    = NULL;
    w->ctx     = ctx;
    w->cb      = cb;
    w->ud      = user_data;
    w->dst_buf = out_elem;

    basio_ctx_work_acquire(ctx);
    if (ch->rx_tail) ch->rx_tail->next = w;
    else             ch->rx_head       = w;
    ch->rx_tail = w;
    pthread_mutex_unlock(&ch->mtx);
    return true;
}
