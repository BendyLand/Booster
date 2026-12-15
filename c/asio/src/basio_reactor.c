/*
 * basio_reactor.c - io_context reactor (epoll + poll fallback), min-heap
 *                   nanosecond steady_timer queue, and signalfd signal_set
 */

#include "basio_internal.h"
#include <stdio.h>

/* -------------------------------------------------------------------------
 * Default Allocator & Monotonic Nanosecond Clock
 * ------------------------------------------------------------------------- */
static void *ba_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0) bytes = 1u;
    if (align <= 16u) {
        return malloc(bytes);
    }
    if ((align & (align - 1u)) != 0) {
        size_t p = 16u;
        while (p < align) p <<= 1u;
        align = p;
    }
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) return NULL;
    uintptr_t start = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    return (void *)aligned;
}

static void ba_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) return;
    if (align <= 16u) {
        free(ptr);
    } else {
        free(((void **)ptr)[-1]);
    }
}

static basio_alloc_t g_basio_default_alloc = { ba_default_alloc_fn, ba_default_free_fn, NULL };

BASIO_API basio_alloc_t *basio_default_alloc(void) {
    return &g_basio_default_alloc;
}

BASIO_API uint64_t basio_now_ns(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (uint64_t)ts.tv_sec * BASIO_NS_PER_SEC + (uint64_t)ts.tv_nsec;
}

/* -------------------------------------------------------------------------
 * Internal Reactor Data Structures
 * ------------------------------------------------------------------------- */
typedef enum {
    BA_TASK_POST = 0,
    BA_TASK_WAIT,
    BA_TASK_IO,
    BA_TASK_SIG
} ba_task_kind_t;

typedef struct ba_task {
    struct ba_task *next;
    ba_task_kind_t  kind;
    int             err;
    int             signum;
    size_t          bytes;
    void           *ud;
    union {
        basio_post_fn   post_fn;
        basio_wait_cb   wait_cb;
        basio_io_cb     io_cb;
        basio_signal_cb sig_cb;
    } fn;
} ba_task_t;

typedef struct {
    bool          in_epoll;
    bool          has_read;
    bool          has_write;
    basio_wait_cb read_cb;
    void         *read_ud;
    basio_wait_cb write_cb;
    void         *write_ud;
} ba_fd_slot_t;

typedef struct {
    uint64_t       deadline_ns;
    uint64_t       token;
    basio_timer_t *owner;
    basio_wait_cb  cb;
    void          *ud;
} ba_timer_node_t;

struct basio_ctx {
    basio_alloc_t   *alloc;
    pthread_mutex_t  mtx;
    int              wake_pipe[2];
    bool             wake_pending;
    bool             stopped;
    size_t           work_guards;

#if defined(BASIO_USE_EPOLL)
    int              epoll_fd;
#else
    struct pollfd   *poll_fds;
    size_t           poll_cap;
#endif

    ba_fd_slot_t    *fd_slots;
    size_t           fd_cap;
    size_t           active_fd_waits;

    ba_timer_node_t *timer_heap;
    size_t           timer_count;
    size_t           timer_cap;
    uint64_t         next_timer_token;

    ba_task_t       *task_head;
    ba_task_t       *task_tail;
    size_t           task_count;
    ba_task_t       *free_tasks;
};

BASIO_INTERNAL basio_alloc_t *basio_priv_ctx_alloc(const basio_ctx_t *ctx) {
    return ctx ? ctx->alloc : basio_default_alloc();
}

/* Must be called with `ctx->mtx` held */
static void ba_wake_reactor_locked(basio_ctx_t *ctx) {
    if (!ctx->wake_pending && ctx->wake_pipe[1] >= 0) {
        ctx->wake_pending = true;
        uint8_t byte = 1u;
        ssize_t r = write(ctx->wake_pipe[1], &byte, 1u);
        (void)r;
    }
}

/* Must be called with `ctx->mtx` held */
static void ba_drain_wake_pipe_locked(basio_ctx_t *ctx) {
    uint8_t buf[64];
    while (read(ctx->wake_pipe[0], buf, sizeof(buf)) > 0) {}
    ctx->wake_pending = false;
}

static ba_task_t *ba_alloc_task_locked(basio_ctx_t *ctx) {
    if (ctx->free_tasks) {
        ba_task_t *t = ctx->free_tasks;
        ctx->free_tasks = t->next;
        memset(t, 0, sizeof(*t));
        return t;
    }
    ba_task_t *t = (ba_task_t *)ba_alloc(ctx->alloc, sizeof(ba_task_t));
    if (t) memset(t, 0, sizeof(*t));
    return t;
}

static void ba_enqueue_task_locked(basio_ctx_t *ctx, ba_task_t *t, bool wake) {
    t->next = NULL;
    if (ctx->task_tail) {
        ctx->task_tail->next = t;
    } else {
        ctx->task_head = t;
    }
    ctx->task_tail = t;
    ctx->task_count++;
    if (wake) {
        ba_wake_reactor_locked(ctx);
    }
}

static ba_task_t *ba_dequeue_task_locked(basio_ctx_t *ctx) {
    ba_task_t *t = ctx->task_head;
    if (!t) return NULL;
    ctx->task_head = t->next;
    if (!ctx->task_head) ctx->task_tail = NULL;
    ctx->task_count--;
    t->next = NULL;
    return t;
}

static bool ba_has_outstanding_work_locked(const basio_ctx_t *ctx) {
    return ctx->task_count > 0 ||
           ctx->active_fd_waits > 0 ||
           ctx->timer_count > 0 ||
           ctx->work_guards > 0;
}

/* -------------------------------------------------------------------------
 * `basio_ctx_t` Creation, Destruction, & Task Posting
 * ------------------------------------------------------------------------- */
BASIO_API basio_ctx_t *basio_ctx_create(basio_alloc_t *alloc) {
    basio_alloc_t *a = ba_resolve_alloc(alloc);
    basio_ctx_t *ctx = (basio_ctx_t *)ba_alloc(a, sizeof(basio_ctx_t));
    if (!ctx) return NULL;
    memset(ctx, 0, sizeof(*ctx));
    ctx->alloc        = a;
    ctx->wake_pipe[0] = -1;
    ctx->wake_pipe[1] = -1;

    if (pthread_mutex_init(&ctx->mtx, NULL) != 0) {
        ba_free(a, ctx, sizeof(basio_ctx_t));
        return NULL;
    }

    if (pipe(ctx->wake_pipe) != 0 ||
        !ba_set_nonblock_cloexec(ctx->wake_pipe[0]) ||
        !ba_set_nonblock_cloexec(ctx->wake_pipe[1]))
    {
        if (ctx->wake_pipe[0] >= 0) close(ctx->wake_pipe[0]);
        if (ctx->wake_pipe[1] >= 0) close(ctx->wake_pipe[1]);
        pthread_mutex_destroy(&ctx->mtx);
        ba_free(a, ctx, sizeof(basio_ctx_t));
        return NULL;
    }

#if defined(BASIO_USE_EPOLL)
    ctx->epoll_fd = epoll_create1(EPOLL_CLOEXEC);
    if (ctx->epoll_fd < 0) {
        close(ctx->wake_pipe[0]);
        close(ctx->wake_pipe[1]);
        pthread_mutex_destroy(&ctx->mtx);
        ba_free(a, ctx, sizeof(basio_ctx_t));
        return NULL;
    }
    struct epoll_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.events  = EPOLLIN;
    ev.data.fd = ctx->wake_pipe[0];
    if (epoll_ctl(ctx->epoll_fd, EPOLL_CTL_ADD, ctx->wake_pipe[0], &ev) != 0) {
        close(ctx->epoll_fd);
        close(ctx->wake_pipe[0]);
        close(ctx->wake_pipe[1]);
        pthread_mutex_destroy(&ctx->mtx);
        ba_free(a, ctx, sizeof(basio_ctx_t));
        return NULL;
    }
#endif

    return ctx;
}

BASIO_API void basio_ctx_destroy(basio_ctx_t *ctx) {
    if (!ctx) return;
    basio_alloc_t *a = ctx->alloc;

#if defined(BASIO_USE_EPOLL)
    if (ctx->epoll_fd >= 0) close(ctx->epoll_fd);
#else
    if (ctx->poll_fds) {
        ba_free(a, ctx->poll_fds, ctx->poll_cap * sizeof(struct pollfd));
    }
#endif
    if (ctx->wake_pipe[0] >= 0) close(ctx->wake_pipe[0]);
    if (ctx->wake_pipe[1] >= 0) close(ctx->wake_pipe[1]);

    if (ctx->fd_slots) {
        ba_free(a, ctx->fd_slots, ctx->fd_cap * sizeof(ba_fd_slot_t));
    }
    if (ctx->timer_heap) {
        ba_free(a, ctx->timer_heap, ctx->timer_cap * sizeof(ba_timer_node_t));
    }

    ba_task_t *t = ctx->task_head;
    while (t) {
        ba_task_t *next = t->next;
        ba_free(a, t, sizeof(ba_task_t));
        t = next;
    }
    t = ctx->free_tasks;
    while (t) {
        ba_task_t *next = t->next;
        ba_free(a, t, sizeof(ba_task_t));
        t = next;
    }

    pthread_mutex_destroy(&ctx->mtx);
    ba_free(a, ctx, sizeof(basio_ctx_t));
}

BASIO_API const char *basio_ctx_backend_name(const basio_ctx_t *ctx) {
    (void)ctx;
#if defined(BASIO_USE_EPOLL)
    return "epoll";
#else
    return "poll";
#endif
}

BASIO_API bool basio_ctx_post(basio_ctx_t *ctx, basio_post_fn fn, void *user_data) {
    if (!ctx || !fn) return false;
    pthread_mutex_lock(&ctx->mtx);
    ba_task_t *t = ba_alloc_task_locked(ctx);
    if (!t) {
        pthread_mutex_unlock(&ctx->mtx);
        return false;
    }
    t->kind       = BA_TASK_POST;
    t->fn.post_fn = fn;
    t->ud         = user_data;
    ba_enqueue_task_locked(ctx, t, true);
    pthread_mutex_unlock(&ctx->mtx);
    return true;
}

BASIO_INTERNAL bool basio_priv_ctx_post_wait_cb(basio_ctx_t *ctx, basio_wait_cb cb, int err, void *ud) {
    if (!ctx || !cb) return false;
    pthread_mutex_lock(&ctx->mtx);
    ba_task_t *t = ba_alloc_task_locked(ctx);
    if (!t) {
        pthread_mutex_unlock(&ctx->mtx);
        return false;
    }
    t->kind       = BA_TASK_WAIT;
    t->fn.wait_cb = cb;
    t->err        = err;
    t->ud         = ud;
    ba_enqueue_task_locked(ctx, t, true);
    pthread_mutex_unlock(&ctx->mtx);
    return true;
}

BASIO_INTERNAL bool basio_priv_ctx_post_io_cb(basio_ctx_t *ctx, basio_io_cb cb, int err, size_t n, void *ud) {
    if (!ctx || !cb) return false;
    pthread_mutex_lock(&ctx->mtx);
    ba_task_t *t = ba_alloc_task_locked(ctx);
    if (!t) {
        pthread_mutex_unlock(&ctx->mtx);
        return false;
    }
    t->kind     = BA_TASK_IO;
    t->fn.io_cb = cb;
    t->err      = err;
    t->bytes    = n;
    t->ud       = ud;
    ba_enqueue_task_locked(ctx, t, true);
    pthread_mutex_unlock(&ctx->mtx);
    return true;
}

static bool ba_ctx_post_sig_cb(basio_ctx_t *ctx, basio_signal_cb cb, int err, int signum, void *ud) {
    if (!ctx || !cb) return false;
    pthread_mutex_lock(&ctx->mtx);
    ba_task_t *t = ba_alloc_task_locked(ctx);
    if (!t) {
        pthread_mutex_unlock(&ctx->mtx);
        return false;
    }
    t->kind      = BA_TASK_SIG;
    t->fn.sig_cb = cb;
    t->err       = err;
    t->signum    = signum;
    t->ud        = ud;
    ba_enqueue_task_locked(ctx, t, true);
    pthread_mutex_unlock(&ctx->mtx);
    return true;
}

BASIO_API void basio_ctx_work_acquire(basio_ctx_t *ctx) {
    if (!ctx) return;
    pthread_mutex_lock(&ctx->mtx);
    ctx->work_guards++;
    pthread_mutex_unlock(&ctx->mtx);
}

BASIO_API void basio_ctx_work_release(basio_ctx_t *ctx) {
    if (!ctx) return;
    pthread_mutex_lock(&ctx->mtx);
    if (ctx->work_guards > 0) {
        ctx->work_guards--;
        if (ctx->work_guards == 0) {
            ba_wake_reactor_locked(ctx);
        }
    }
    pthread_mutex_unlock(&ctx->mtx);
}

BASIO_API void basio_ctx_stop(basio_ctx_t *ctx) {
    if (!ctx) return;
    pthread_mutex_lock(&ctx->mtx);
    ctx->stopped = true;
    ba_wake_reactor_locked(ctx);
    pthread_mutex_unlock(&ctx->mtx);
}

BASIO_API bool basio_ctx_stopped(const basio_ctx_t *ctx) {
    if (!ctx) return true;
    pthread_mutex_lock((pthread_mutex_t *)&ctx->mtx);
    bool s = ctx->stopped;
    pthread_mutex_unlock((pthread_mutex_t *)&ctx->mtx);
    return s;
}

BASIO_API void basio_ctx_restart(basio_ctx_t *ctx) {
    if (!ctx) return;
    pthread_mutex_lock(&ctx->mtx);
    ctx->stopped = false;
    pthread_mutex_unlock(&ctx->mtx);
}

/* -------------------------------------------------------------------------
 * FD Slot Registration (`epoll` & `poll`)
 * ------------------------------------------------------------------------- */
static bool ba_ensure_fd_slot_locked(basio_ctx_t *ctx, int fd) {
    if (fd < 0) return false;
    size_t ufd = (size_t)fd;
    if (ufd < ctx->fd_cap) return true;
    size_t ncap = (ctx->fd_cap == 0) ? 32u : ctx->fd_cap;
    while (ncap <= ufd) ncap *= 2u;

    ba_fd_slot_t *ns = (ba_fd_slot_t *)ba_alloc(ctx->alloc, ncap * sizeof(ba_fd_slot_t));
    if (!ns) return false;
    memset(ns, 0, ncap * sizeof(ba_fd_slot_t));
    if (ctx->fd_cap > 0) {
        memcpy(ns, ctx->fd_slots, ctx->fd_cap * sizeof(ba_fd_slot_t));
        ba_free(ctx->alloc, ctx->fd_slots, ctx->fd_cap * sizeof(ba_fd_slot_t));
    }
    ctx->fd_slots = ns;
    ctx->fd_cap   = ncap;
    return true;
}

static bool ba_sync_fd_backend_locked(basio_ctx_t *ctx, int fd, ba_fd_slot_t *slot) {
#if defined(BASIO_USE_EPOLL)
    uint32_t events = 0;
    if (slot->has_read)  events |= EPOLLIN | EPOLLRDHUP;
    if (slot->has_write) events |= EPOLLOUT;

    if (events == 0) {
        if (slot->in_epoll) {
            (void)epoll_ctl(ctx->epoll_fd, EPOLL_CTL_DEL, fd, NULL);
            slot->in_epoll = false;
        }
        return true;
    }

    struct epoll_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.events  = events;
    ev.data.fd = fd;
    int op = slot->in_epoll ? EPOLL_CTL_MOD : EPOLL_CTL_ADD;
    if (epoll_ctl(ctx->epoll_fd, op, fd, &ev) != 0) {
        return false;
    }
    slot->in_epoll = true;
    return true;
#else
    (void)ctx;
    (void)fd;
    (void)slot;
    return true;
#endif
}

BASIO_API bool basio_ctx_async_wait_fd(
    basio_ctx_t  *ctx,
    int           fd,
    basio_fd_ev_t ev,
    basio_wait_cb cb,
    void         *user_data)
{
    if (!ctx || fd < 0 || !cb || (ev != BASIO_WAIT_READ && ev != BASIO_WAIT_WRITE)) {
        return false;
    }
    pthread_mutex_lock(&ctx->mtx);
    if (!ba_ensure_fd_slot_locked(ctx, fd)) {
        pthread_mutex_unlock(&ctx->mtx);
        return false;
    }

    ba_fd_slot_t *slot = &ctx->fd_slots[fd];
    /* Cancel any prior wait in the same direction */
    if (ev == BASIO_WAIT_READ && slot->has_read) {
        ba_task_t *ct = ba_alloc_task_locked(ctx);
        if (ct) {
            ct->kind       = BA_TASK_WAIT;
            ct->fn.wait_cb = slot->read_cb;
            ct->err        = ECANCELED;
            ct->ud         = slot->read_ud;
            ba_enqueue_task_locked(ctx, ct, false);
        }
        slot->has_read = false;
        ctx->active_fd_waits--;
    } else if (ev == BASIO_WAIT_WRITE && slot->has_write) {
        ba_task_t *ct = ba_alloc_task_locked(ctx);
        if (ct) {
            ct->kind       = BA_TASK_WAIT;
            ct->fn.wait_cb = slot->write_cb;
            ct->err        = ECANCELED;
            ct->ud         = slot->write_ud;
            ba_enqueue_task_locked(ctx, ct, false);
        }
        slot->has_write = false;
        ctx->active_fd_waits--;
    }

    if (ev == BASIO_WAIT_READ) {
        slot->has_read = true;
        slot->read_cb  = cb;
        slot->read_ud  = user_data;
    } else {
        slot->has_write = true;
        slot->write_cb  = cb;
        slot->write_ud  = user_data;
    }
    ctx->active_fd_waits++;

    if (!ba_sync_fd_backend_locked(ctx, fd, slot)) {
        if (ev == BASIO_WAIT_READ) slot->has_read = false;
        else                       slot->has_write = false;
        ctx->active_fd_waits--;
        pthread_mutex_unlock(&ctx->mtx);
        return false;
    }

    ba_wake_reactor_locked(ctx);
    pthread_mutex_unlock(&ctx->mtx);
    return true;
}

BASIO_API size_t basio_ctx_cancel_fd(basio_ctx_t *ctx, int fd) {
    if (!ctx || fd < 0) return 0;
    pthread_mutex_lock(&ctx->mtx);
    if ((size_t)fd >= ctx->fd_cap) {
        pthread_mutex_unlock(&ctx->mtx);
        return 0;
    }
    ba_fd_slot_t *slot = &ctx->fd_slots[fd];
    size_t cancelled = 0;

    if (slot->has_read) {
        ba_task_t *t = ba_alloc_task_locked(ctx);
        if (t) {
            t->kind       = BA_TASK_WAIT;
            t->fn.wait_cb = slot->read_cb;
            t->err        = ECANCELED;
            t->ud         = slot->read_ud;
            ba_enqueue_task_locked(ctx, t, false);
        }
        slot->has_read = false;
        slot->read_cb  = NULL;
        slot->read_ud  = NULL;
        ctx->active_fd_waits--;
        cancelled++;
    }
    if (slot->has_write) {
        ba_task_t *t = ba_alloc_task_locked(ctx);
        if (t) {
            t->kind       = BA_TASK_WAIT;
            t->fn.wait_cb = slot->write_cb;
            t->err        = ECANCELED;
            t->ud         = slot->write_ud;
            ba_enqueue_task_locked(ctx, t, false);
        }
        slot->has_write = false;
        slot->write_cb  = NULL;
        slot->write_ud  = NULL;
        ctx->active_fd_waits--;
        cancelled++;
    }

    if (cancelled > 0 || slot->in_epoll) {
        (void)ba_sync_fd_backend_locked(ctx, fd, slot);
        if (cancelled > 0) ba_wake_reactor_locked(ctx);
    }
    pthread_mutex_unlock(&ctx->mtx);
    return cancelled;
}

/* -------------------------------------------------------------------------
 * Min-Heap Nanosecond Timer Queue (`basio_timer_t`)
 * ------------------------------------------------------------------------- */
static bool ba_timer_less(const ba_timer_node_t *a, const ba_timer_node_t *b) {
    if (a->deadline_ns != b->deadline_ns) return a->deadline_ns < b->deadline_ns;
    return a->token < b->token;
}

static void ba_heap_sift_up(ba_timer_node_t *heap, size_t idx) {
    while (idx > 0) {
        size_t parent = (idx - 1u) / 2u;
        if (!ba_timer_less(&heap[idx], &heap[parent])) break;
        ba_timer_node_t tmp = heap[parent];
        heap[parent] = heap[idx];
        heap[idx]    = tmp;
        idx          = parent;
    }
}

static void ba_heap_sift_down(ba_timer_node_t *heap, size_t count, size_t idx) {
    for (;;) {
        size_t left  = idx * 2u + 1u;
        size_t right = idx * 2u + 2u;
        size_t best  = idx;
        if (left < count && ba_timer_less(&heap[left], &heap[best]))   best = left;
        if (right < count && ba_timer_less(&heap[right], &heap[best])) best = right;
        if (best == idx) break;
        ba_timer_node_t tmp = heap[idx];
        heap[idx]  = heap[best];
        heap[best] = tmp;
        idx        = best;
    }
}

static void ba_heap_remove_at_locked(basio_ctx_t *ctx, size_t idx) {
    size_t last = --ctx->timer_count;
    if (idx < last) {
        ctx->timer_heap[idx] = ctx->timer_heap[last];
        ba_heap_sift_up(ctx->timer_heap, idx);
        ba_heap_sift_down(ctx->timer_heap, ctx->timer_count, idx);
    }
}

static size_t ba_cancel_timer_token_locked(basio_ctx_t *ctx, uint64_t token) {
    if (token == 0) return 0;
    for (size_t i = 0; i < ctx->timer_count; ++i) {
        if (ctx->timer_heap[i].token == token) {
            ba_timer_node_t removed = ctx->timer_heap[i];
            if (removed.owner && removed.owner->active_token == token) {
                removed.owner->active_token = 0;
            }
            ba_heap_remove_at_locked(ctx, i);
            ba_task_t *t = ba_alloc_task_locked(ctx);
            if (t) {
                t->kind       = BA_TASK_WAIT;
                t->fn.wait_cb = removed.cb;
                t->err        = ECANCELED;
                t->ud         = removed.ud;
                ba_enqueue_task_locked(ctx, t, true);
            }
            return 1u;
        }
    }
    return 0;
}

BASIO_API void basio_timer_init(basio_timer_t *tmr, basio_ctx_t *ctx) {
    if (!tmr) return;
    tmr->ctx          = ctx;
    tmr->deadline_ns  = 0;
    tmr->active_token = 0;
}

BASIO_API void basio_timer_destroy(basio_timer_t *tmr) {
    if (!tmr) return;
    (void)basio_timer_cancel(tmr);
    tmr->ctx = NULL;
}

BASIO_API size_t basio_timer_cancel(basio_timer_t *tmr) {
    if (!tmr || !tmr->ctx || tmr->active_token == 0) return 0;
    basio_ctx_t *ctx = tmr->ctx;
    pthread_mutex_lock(&ctx->mtx);
    uint64_t tok = tmr->active_token;
    tmr->active_token = 0;
    size_t c = ba_cancel_timer_token_locked(ctx, tok);
    pthread_mutex_unlock(&ctx->mtx);
    return c;
}

BASIO_API size_t basio_timer_expires_at(basio_timer_t *tmr, uint64_t abs_deadline_ns) {
    if (!tmr) return 0;
    size_t cancelled = basio_timer_cancel(tmr);
    tmr->deadline_ns = abs_deadline_ns;
    return cancelled;
}

BASIO_API size_t basio_timer_expires_after(basio_timer_t *tmr, uint64_t delay_ns) {
    return basio_timer_expires_at(tmr, basio_now_ns() + delay_ns);
}

BASIO_API bool basio_timer_async_wait(basio_timer_t *tmr, basio_wait_cb cb, void *user_data) {
    if (!tmr || !tmr->ctx || !cb) return false;
    basio_ctx_t *ctx = tmr->ctx;

    pthread_mutex_lock(&ctx->mtx);
    if (tmr->active_token != 0) {
        (void)ba_cancel_timer_token_locked(ctx, tmr->active_token);
        tmr->active_token = 0;
    }

    if (ctx->timer_count == ctx->timer_cap) {
        size_t ncap = (ctx->timer_cap == 0) ? 16u : (ctx->timer_cap * 2u);
        ba_timer_node_t *nh = (ba_timer_node_t *)ba_alloc(ctx->alloc, ncap * sizeof(ba_timer_node_t));
        if (!nh) {
            pthread_mutex_unlock(&ctx->mtx);
            return false;
        }
        if (ctx->timer_count > 0) {
            memcpy(nh, ctx->timer_heap, ctx->timer_count * sizeof(ba_timer_node_t));
        }
        if (ctx->timer_heap) {
            ba_free(ctx->alloc, ctx->timer_heap, ctx->timer_cap * sizeof(ba_timer_node_t));
        }
        ctx->timer_heap = nh;
        ctx->timer_cap  = ncap;
    }

    uint64_t tok = ++ctx->next_timer_token;
    if (tok == 0) tok = ++ctx->next_timer_token;
    tmr->active_token = tok;

    size_t idx = ctx->timer_count++;
    ctx->timer_heap[idx].deadline_ns = tmr->deadline_ns;
    ctx->timer_heap[idx].token       = tok;
    ctx->timer_heap[idx].owner       = tmr;
    ctx->timer_heap[idx].cb          = cb;
    ctx->timer_heap[idx].ud          = user_data;
    ba_heap_sift_up(ctx->timer_heap, idx);

    /* If new timer became the earliest root deadline, wake reactor to shorten timeout */
    if (ctx->timer_heap[0].token == tok) {
        ba_wake_reactor_locked(ctx);
    }
    pthread_mutex_unlock(&ctx->mtx);
    return true;
}

/* Move all expired timers (`deadline_ns <= now_ns`) from min-heap to ready task queue */
static void ba_collect_expired_timers_locked(basio_ctx_t *ctx, uint64_t now_ns) {
    while (ctx->timer_count > 0 && ctx->timer_heap[0].deadline_ns <= now_ns) {
        ba_timer_node_t top = ctx->timer_heap[0];
        if (top.owner && top.owner->active_token == top.token) {
            top.owner->active_token = 0;
        }
        ba_heap_remove_at_locked(ctx, 0);

        ba_task_t *t = ba_alloc_task_locked(ctx);
        if (t) {
            t->kind       = BA_TASK_WAIT;
            t->fn.wait_cb = top.cb;
            t->err        = 0;
            t->ud         = top.ud;
            ba_enqueue_task_locked(ctx, t, false);
        }
    }
}

/* -------------------------------------------------------------------------
 * Core Reactor Poll Step (`epoll_wait` / `poll`) & Event Loop Drivers
 * ------------------------------------------------------------------------- */
static void ba_dispatch_fd_ready_locked(basio_ctx_t *ctx, int fd, bool can_read, bool can_write) {
    if (fd == ctx->wake_pipe[0]) {
        ba_drain_wake_pipe_locked(ctx);
        return;
    }
    if (fd < 0 || (size_t)fd >= ctx->fd_cap) return;

    ba_fd_slot_t *slot = &ctx->fd_slots[fd];
    bool changed = false;

    if (can_read && slot->has_read) {
        basio_wait_cb cb = slot->read_cb;
        void         *ud = slot->read_ud;
        slot->has_read   = false;
        slot->read_cb    = NULL;
        slot->read_ud    = NULL;
        ctx->active_fd_waits--;
        changed = true;

        ba_task_t *t = ba_alloc_task_locked(ctx);
        if (t) {
            t->kind       = BA_TASK_WAIT;
            t->fn.wait_cb = cb;
            t->err        = 0;
            t->ud         = ud;
            ba_enqueue_task_locked(ctx, t, false);
        }
    }

    if (can_write && slot->has_write) {
        basio_wait_cb cb = slot->write_cb;
        void         *ud = slot->write_ud;
        slot->has_write  = false;
        slot->write_cb   = NULL;
        slot->write_ud   = NULL;
        ctx->active_fd_waits--;
        changed = true;

        ba_task_t *t = ba_alloc_task_locked(ctx);
        if (t) {
            t->kind       = BA_TASK_WAIT;
            t->fn.wait_cb = cb;
            t->err        = 0;
            t->ud         = ud;
            ba_enqueue_task_locked(ctx, t, false);
        }
    }

    if (changed) {
        (void)ba_sync_fd_backend_locked(ctx, fd, slot);
    }
}

/* Wait once on OS reactor (`max_wait_ns == UINT64_MAX` => indefinite until timer/event, `0` => non-blocking) */
static void ba_reactor_poll_once(basio_ctx_t *ctx, uint64_t max_wait_ns) {
    pthread_mutex_lock(&ctx->mtx);
    uint64_t now = basio_now_ns();
    ba_collect_expired_timers_locked(ctx, now);

    int timeout_ms = 0;
    if (ctx->task_count > 0 || ctx->stopped) {
        timeout_ms = 0;
    } else {
        uint64_t wait_ns = max_wait_ns;
        if (ctx->timer_count > 0) {
            uint64_t next_dl = ctx->timer_heap[0].deadline_ns;
            uint64_t rem = (next_dl > now) ? (next_dl - now) : 0;
            if (rem < wait_ns) wait_ns = rem;
        }
        if (wait_ns == UINT64_MAX) {
            timeout_ms = -1;
        } else if (wait_ns == 0) {
            timeout_ms = 0;
        } else {
            /* Round up sub-millisecond waits to 1ms so we don't busy-spin before deadline */
            uint64_t ms = (wait_ns + BASIO_NS_PER_MS - 1ULL) / BASIO_NS_PER_MS;
            timeout_ms = (ms > (uint64_t)INT_MAX) ? INT_MAX : (int)ms;
        }
    }

#if defined(BASIO_USE_EPOLL)
    int epfd = ctx->epoll_fd;
    pthread_mutex_unlock(&ctx->mtx);

    struct epoll_event events[64];
    int n = epoll_wait(epfd, events, 64, timeout_ms);

    pthread_mutex_lock(&ctx->mtx);
    if (n > 0) {
        for (int i = 0; i < n; ++i) {
            uint32_t ev = events[i].events;
            bool r = (ev & (EPOLLIN | EPOLLRDHUP | EPOLLERR | EPOLLHUP)) != 0;
            bool w = (ev & (EPOLLOUT | EPOLLERR | EPOLLHUP)) != 0;
            ba_dispatch_fd_ready_locked(ctx, events[i].data.fd, r, w);
        }
    }
    ba_collect_expired_timers_locked(ctx, basio_now_ns());
    pthread_mutex_unlock(&ctx->mtx);
#else
    /* Portable POSIX `poll()` backend */
    size_t needed = 1u + ctx->active_fd_waits;
    if (needed > ctx->poll_cap) {
        size_t ncap = (ctx->poll_cap == 0) ? 32u : ctx->poll_cap;
        while (ncap < needed) ncap *= 2u;
        struct pollfd *np = (struct pollfd *)ba_alloc(ctx->alloc, ncap * sizeof(struct pollfd));
        if (np) {
            if (ctx->poll_fds) {
                ba_free(ctx->alloc, ctx->poll_fds, ctx->poll_cap * sizeof(struct pollfd));
            }
            ctx->poll_fds = np;
            ctx->poll_cap = ncap;
        }
    }

    size_t nfds = 0;
    if (ctx->poll_fds && ctx->poll_cap > 0) {
        ctx->poll_fds[0].fd      = ctx->wake_pipe[0];
        ctx->poll_fds[0].events  = POLLIN;
        ctx->poll_fds[0].revents = 0;
        nfds = 1u;

        for (size_t fd = 0; fd < ctx->fd_cap && nfds < ctx->poll_cap; ++fd) {
            const ba_fd_slot_t *sl = &ctx->fd_slots[fd];
            if (!sl->has_read && !sl->has_write) continue;
            short ev = 0;
            if (sl->has_read)  ev |= POLLIN;
            if (sl->has_write) ev |= POLLOUT;
            ctx->poll_fds[nfds].fd      = (int)fd;
            ctx->poll_fds[nfds].events  = ev;
            ctx->poll_fds[nfds].revents = 0;
            nfds++;
        }
    }

    /* Snapshot poll array onto stack/temp buffer before unlocking so re-entrant changes are safe */
    struct pollfd stack_pfds[64];
    struct pollfd *pbuf = stack_pfds;
    size_t pbuf_heap_bytes = 0;
    if (nfds > 64u) {
        pbuf_heap_bytes = nfds * sizeof(struct pollfd);
        pbuf = (struct pollfd *)ba_alloc(ctx->alloc, pbuf_heap_bytes);
        if (!pbuf) {
            pbuf = stack_pfds;
            nfds = 64u;
            pbuf_heap_bytes = 0;
        }
    }
    if (nfds > 0 && ctx->poll_fds) {
        memcpy(pbuf, ctx->poll_fds, nfds * sizeof(struct pollfd));
    }
    pthread_mutex_unlock(&ctx->mtx);

    int n = (nfds > 0) ? poll(pbuf, (nfds_t)nfds, timeout_ms) : 0;

    pthread_mutex_lock(&ctx->mtx);
    if (n > 0) {
        for (size_t i = 0; i < nfds; ++i) {
            short rev = pbuf[i].revents;
            if (rev == 0) continue;
            bool r = (rev & (POLLIN | POLLERR | POLLHUP | POLLNVAL)) != 0;
            bool w = (rev & (POLLOUT | POLLERR | POLLHUP | POLLNVAL)) != 0;
            ba_dispatch_fd_ready_locked(ctx, pbuf[i].fd, r, w);
        }
    }
    if (pbuf_heap_bytes > 0) {
        ba_free(ctx->alloc, pbuf, pbuf_heap_bytes);
    }
    ba_collect_expired_timers_locked(ctx, basio_now_ns());
    pthread_mutex_unlock(&ctx->mtx);
#endif
}

static void ba_execute_task(basio_ctx_t *ctx, ba_task_t *t) {
    ba_task_t copy = *t;
    pthread_mutex_lock(&ctx->mtx);
    t->next = ctx->free_tasks;
    ctx->free_tasks = t;
    pthread_mutex_unlock(&ctx->mtx);

    switch (copy.kind) {
        case BA_TASK_POST:
            if (copy.fn.post_fn) copy.fn.post_fn(copy.ud);
            break;
        case BA_TASK_WAIT:
            if (copy.fn.wait_cb) copy.fn.wait_cb(copy.err, copy.ud);
            break;
        case BA_TASK_IO:
            if (copy.fn.io_cb) copy.fn.io_cb(copy.err, copy.bytes, copy.ud);
            break;
        case BA_TASK_SIG:
            if (copy.fn.sig_cb) copy.fn.sig_cb(copy.err, copy.signum, copy.ud);
            break;
    }
}

static size_t ba_drive_loop(basio_ctx_t *ctx, size_t max_handlers, bool nonblocking, uint64_t stop_deadline_ns) {
    if (!ctx) return 0;
    size_t executed = 0;

    for (;;) {
        pthread_mutex_lock(&ctx->mtx);
        if (ctx->stopped) {
            pthread_mutex_unlock(&ctx->mtx);
            break;
        }
        ba_collect_expired_timers_locked(ctx, basio_now_ns());
        ba_task_t *t = ba_dequeue_task_locked(ctx);
        if (t) {
            pthread_mutex_unlock(&ctx->mtx);
            ba_execute_task(ctx, t);
            executed++;
            if (executed >= max_handlers) break;
            continue;
        }
        if (!ba_has_outstanding_work_locked(ctx)) {
            ctx->stopped = true;
            pthread_mutex_unlock(&ctx->mtx);
            break;
        }
        pthread_mutex_unlock(&ctx->mtx);

        uint64_t wait_ns = UINT64_MAX;
        if (nonblocking) {
            wait_ns = 0;
        } else if (stop_deadline_ns != UINT64_MAX) {
            uint64_t now = basio_now_ns();
            if (now >= stop_deadline_ns) break;
            wait_ns = stop_deadline_ns - now;
        }

        ba_reactor_poll_once(ctx, wait_ns);

        /* In non-blocking `poll` / `poll_one` mode, if still no ready tasks after 0-ms OS poll, exit */
        if (nonblocking) {
            pthread_mutex_lock(&ctx->mtx);
            bool empty = (ctx->task_count == 0);
            pthread_mutex_unlock(&ctx->mtx);
            if (empty) break;
        } else if (stop_deadline_ns != UINT64_MAX && basio_now_ns() >= stop_deadline_ns) {
            pthread_mutex_lock(&ctx->mtx);
            bool empty = (ctx->task_count == 0);
            pthread_mutex_unlock(&ctx->mtx);
            if (empty) break;
        }
    }
    return executed;
}

BASIO_API size_t basio_ctx_run(basio_ctx_t *ctx) {
    return ba_drive_loop(ctx, SIZE_MAX, false, UINT64_MAX);
}

BASIO_API size_t basio_ctx_run_one(basio_ctx_t *ctx) {
    return ba_drive_loop(ctx, 1u, false, UINT64_MAX);
}

BASIO_API size_t basio_ctx_poll(basio_ctx_t *ctx) {
    return ba_drive_loop(ctx, SIZE_MAX, true, UINT64_MAX);
}

BASIO_API size_t basio_ctx_poll_one(basio_ctx_t *ctx) {
    return ba_drive_loop(ctx, 1u, true, UINT64_MAX);
}

BASIO_API size_t basio_ctx_run_for(basio_ctx_t *ctx, uint64_t duration_ns) {
    return ba_drive_loop(ctx, SIZE_MAX, false, basio_now_ns() + duration_ns);
}

/* -------------------------------------------------------------------------
 * Signal FD Handling (`basio_signal_set_t`)
 * ------------------------------------------------------------------------- */
struct basio_signal_set_impl {
    basio_ctx_t    *ctx;
    sigset_t        mask;
    int             sfd;
    bool            waiting;
    basio_signal_cb cb;
    void           *ud;
#if !defined(BASIO_USE_SIGNALFD)
    int             pipe_fds[2];
#endif
};

#if !defined(BASIO_USE_SIGNALFD)
static int g_sig_pipe_wr = -1;
static void ba_posix_sig_handler(int signo) {
    int saved = errno;
    if (g_sig_pipe_wr >= 0) {
        uint8_t b = (uint8_t)signo;
        ssize_t r = write(g_sig_pipe_wr, &b, 1u);
        (void)r;
    }
    errno = saved;
}
#endif

static void ba_sigset_on_fd_ready(int err, void *user_data) {
    basio_signal_set_impl_t *im = (basio_signal_set_impl_t *)user_data;
    if (!im || !im->waiting) return;

    if (err != 0) {
        basio_signal_cb cb = im->cb;
        void           *ud = im->ud;
        im->waiting = false;
        im->cb      = NULL;
        im->ud      = NULL;
        if (cb) cb(err, 0, ud);
        return;
    }

#if defined(BASIO_USE_SIGNALFD)
    struct signalfd_siginfo fdsi;
    ssize_t n = read(im->sfd, &fdsi, sizeof(fdsi));
    if (n == (ssize_t)sizeof(fdsi)) {
        basio_signal_cb cb = im->cb;
        void           *ud = im->ud;
        im->waiting = false;
        im->cb      = NULL;
        im->ud      = NULL;
        if (cb) cb(0, (int)fdsi.ssi_signo, ud);
    } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        /* Spurious wakeup: re-arm */
        (void)basio_ctx_async_wait_fd(im->ctx, im->sfd, BASIO_WAIT_READ, ba_sigset_on_fd_ready, im);
    } else {
        int e = (n < 0) ? errno : EIO;
        basio_signal_cb cb = im->cb;
        void           *ud = im->ud;
        im->waiting = false;
        im->cb      = NULL;
        im->ud      = NULL;
        if (cb) cb(e, 0, ud);
    }
#else
    uint8_t sig_byte = 0;
    ssize_t n = read(im->pipe_fds[0], &sig_byte, 1u);
    if (n == 1) {
        basio_signal_cb cb = im->cb;
        void           *ud = im->ud;
        im->waiting = false;
        im->cb      = NULL;
        im->ud      = NULL;
        if (cb) cb(0, (int)sig_byte, ud);
    } else {
        (void)basio_ctx_async_wait_fd(im->ctx, im->pipe_fds[0], BASIO_WAIT_READ, ba_sigset_on_fd_ready, im);
    }
#endif
}

BASIO_API bool basio_signal_set_init(basio_signal_set_t *ss, basio_ctx_t *ctx) {
    if (!ss || !ctx) return false;
    basio_alloc_t *a = basio_priv_ctx_alloc(ctx);
    basio_signal_set_impl_t *im = (basio_signal_set_impl_t *)ba_alloc(a, sizeof(basio_signal_set_impl_t));
    if (!im) return false;
    memset(im, 0, sizeof(*im));
    im->ctx = ctx;
    sigemptyset(&im->mask);
    im->sfd = -1;

#if defined(BASIO_USE_SIGNALFD)
    im->sfd = signalfd(-1, &im->mask, SFD_NONBLOCK | SFD_CLOEXEC);
    if (im->sfd < 0) {
        ba_free(a, im, sizeof(basio_signal_set_impl_t));
        return false;
    }
#else
    if (pipe(im->pipe_fds) != 0 ||
        !ba_set_nonblock_cloexec(im->pipe_fds[0]) ||
        !ba_set_nonblock_cloexec(im->pipe_fds[1]))
    {
        ba_free(a, im, sizeof(basio_signal_set_impl_t));
        return false;
    }
    im->sfd       = im->pipe_fds[0];
    g_sig_pipe_wr = im->pipe_fds[1];
#endif

    ss->impl = im;
    return true;
}

BASIO_API void basio_signal_set_destroy(basio_signal_set_t *ss) {
    if (!ss || !ss->impl) return;
    basio_signal_set_impl_t *im = ss->impl;
    (void)basio_signal_set_cancel(ss);
#if defined(BASIO_USE_SIGNALFD)
    if (im->sfd >= 0) close(im->sfd);
#else
    if (im->pipe_fds[0] >= 0) close(im->pipe_fds[0]);
    if (im->pipe_fds[1] >= 0) close(im->pipe_fds[1]);
#endif
    ba_free(basio_priv_ctx_alloc(im->ctx), im, sizeof(basio_signal_set_impl_t));
    ss->impl = NULL;
}

BASIO_API bool basio_signal_set_add(basio_signal_set_t *ss, int signum) {
    if (!ss || !ss->impl || signum <= 0) return false;
    basio_signal_set_impl_t *im = ss->impl;
    if (sigaddset(&im->mask, signum) != 0) return false;

#if defined(BASIO_USE_SIGNALFD)
    sigset_t one;
    sigemptyset(&one);
    sigaddset(&one, signum);
    (void)pthread_sigmask(SIG_BLOCK, &one, NULL);
    return signalfd(im->sfd, &im->mask, SFD_NONBLOCK | SFD_CLOEXEC) >= 0;
#else
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = ba_posix_sig_handler;
    sa.sa_flags   = SA_RESTART;
    return sigaction(signum, &sa, NULL) == 0;
#endif
}

BASIO_API bool basio_signal_set_remove(basio_signal_set_t *ss, int signum) {
    if (!ss || !ss->impl || signum <= 0) return false;
    basio_signal_set_impl_t *im = ss->impl;
    if (sigdelset(&im->mask, signum) != 0) return false;
#if defined(BASIO_USE_SIGNALFD)
    return signalfd(im->sfd, &im->mask, SFD_NONBLOCK | SFD_CLOEXEC) >= 0;
#else
    return true;
#endif
}

BASIO_API bool basio_signal_set_clear(basio_signal_set_t *ss) {
    if (!ss || !ss->impl) return false;
    basio_signal_set_impl_t *im = ss->impl;
    sigemptyset(&im->mask);
#if defined(BASIO_USE_SIGNALFD)
    return signalfd(im->sfd, &im->mask, SFD_NONBLOCK | SFD_CLOEXEC) >= 0;
#else
    return true;
#endif
}

BASIO_API size_t basio_signal_set_cancel(basio_signal_set_t *ss) {
    if (!ss || !ss->impl || !ss->impl->waiting) return 0;
    basio_signal_set_impl_t *im = ss->impl;
    size_t c = basio_ctx_cancel_fd(im->ctx, im->sfd);
    if (c == 0 && im->waiting && im->cb) {
        basio_signal_cb cb = im->cb;
        void           *ud = im->ud;
        im->waiting = false;
        im->cb      = NULL;
        im->ud      = NULL;
        (void)ba_ctx_post_sig_cb(im->ctx, cb, ECANCELED, 0, ud);
        return 1u;
    }
    return c;
}

BASIO_API bool basio_signal_set_async_wait(basio_signal_set_t *ss, basio_signal_cb cb, void *user_data) {
    if (!ss || !ss->impl || !cb) return false;
    basio_signal_set_impl_t *im = ss->impl;
    if (im->waiting) {
        (void)basio_signal_set_cancel(ss);
    }

#if defined(BASIO_USE_SIGNALFD)
    /* Fast check if a queued signal is already readable in signalfd */
    struct signalfd_siginfo fdsi;
    ssize_t n = read(im->sfd, &fdsi, sizeof(fdsi));
    if (n == (ssize_t)sizeof(fdsi)) {
        return ba_ctx_post_sig_cb(im->ctx, cb, 0, (int)fdsi.ssi_signo, user_data);
    }
#endif

    im->waiting = true;
    im->cb      = cb;
    im->ud      = user_data;
    if (!basio_ctx_async_wait_fd(im->ctx, im->sfd, BASIO_WAIT_READ, ba_sigset_on_fd_ready, im)) {
        im->waiting = false;
        im->cb      = NULL;
        im->ud      = NULL;
        return false;
    }
    return true;
}
