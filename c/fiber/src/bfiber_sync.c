/*
 * bfiber_sync.c - Fiber-aware cooperative synchronization primitives:
 *   `bfiber_mutex_t`, `bfiber_cond_t`, `bfiber_barrier_t`, & `bfiber_channel_t`
 */

#include "bfiber_internal.h"

/* =========================================================================
 * 2A. Cooperative FIFO Mutex (`bfiber_mutex_t`)
 * ========================================================================= */
BFIBER_API bfiber_err_t bfiber_mutex_init(bfiber_mutex_t *mtx) {
    if (!mtx) return BFIBER_ERR_INVALID_ARG;
    memset(mtx, 0, sizeof(*mtx));
    return BFIBER_OK;
}

BFIBER_API void bfiber_mutex_destroy(bfiber_mutex_t *mtx) {
    if (!mtx) return;
    memset(mtx, 0, sizeof(*mtx));
}

BFIBER_API bool bfiber_mutex_try_lock(bfiber_mutex_t *mtx) {
    struct bfiber_task *self = bfiber_self();
    if (!mtx || !self) return false;
    if (mtx->owner != NULL) return false;
    mtx->owner = self;
    return true;
}

BFIBER_API bfiber_err_t bfiber_mutex_lock(bfiber_mutex_t *mtx) {
    if (!mtx) return BFIBER_ERR_INVALID_ARG;
    struct bfiber_task *self = bfiber_self();
    if (!self) return BFIBER_ERR_NOT_IN_FIBER;
    if (mtx->owner == self) return BFIBER_ERR_DEADLOCK;

    if (mtx->owner == NULL) {
        mtx->owner = self;
        return BFIBER_OK;
    }
    bfiber_wlist_push_back(&mtx->waiters, self);
    bfiber_sched_suspend_current(self, BFIBER_STATE_BLOCKED);
    /* Direct FIFO ownership handoff from `bfiber_mutex_unlock` set `mtx->owner = self` */
    return BFIBER_OK;
}

BFIBER_API bfiber_err_t bfiber_mutex_unlock(bfiber_mutex_t *mtx) {
    if (!mtx) return BFIBER_ERR_INVALID_ARG;
    struct bfiber_task *self = bfiber_self();
    if (!self) return BFIBER_ERR_NOT_IN_FIBER;
    if (mtx->owner != self) return BFIBER_ERR_INVALID_ARG;

    struct bfiber_task *next = bfiber_wlist_pop_front(&mtx->waiters);
    if (next) {
        mtx->owner = next;
        bfiber_sched_enqueue_ready(next->sched, next);
    } else {
        mtx->owner = NULL;
    }
    return BFIBER_OK;
}

/* =========================================================================
 * 2B. Cooperative Condition Variable (`bfiber_cond_t`)
 * ========================================================================= */
BFIBER_API bfiber_err_t bfiber_cond_init(bfiber_cond_t *cond) {
    if (!cond) return BFIBER_ERR_INVALID_ARG;
    memset(cond, 0, sizeof(*cond));
    return BFIBER_OK;
}

BFIBER_API void bfiber_cond_destroy(bfiber_cond_t *cond) {
    if (!cond) return;
    memset(cond, 0, sizeof(*cond));
}

BFIBER_API bfiber_err_t bfiber_cond_wait(bfiber_cond_t *cond, bfiber_mutex_t *mtx) {
    if (!cond || !mtx) return BFIBER_ERR_INVALID_ARG;
    struct bfiber_task *self = bfiber_self();
    if (!self) return BFIBER_ERR_NOT_IN_FIBER;
    if (mtx->owner != self) return BFIBER_ERR_INVALID_ARG;

    self->waiting_cond = cond;
    self->timed_out    = false;
    bfiber_wlist_push_back(&cond->waiters, self);

    bfiber_err_t uerr = bfiber_mutex_unlock(mtx);
    if (uerr != BFIBER_OK) {
        bfiber_wlist_unlink(&cond->waiters, self);
        self->waiting_cond = NULL;
        return uerr;
    }

    bfiber_sched_suspend_current(self, BFIBER_STATE_BLOCKED);
    return bfiber_mutex_lock(mtx);
}

BFIBER_API bfiber_err_t bfiber_cond_wait_for_ns(
    bfiber_cond_t  *cond,
    bfiber_mutex_t *mtx,
    uint64_t        timeout_ns) {
    if (!cond || !mtx) return BFIBER_ERR_INVALID_ARG;
    struct bfiber_task *self = bfiber_self();
    if (!self) return BFIBER_ERR_NOT_IN_FIBER;
    if (mtx->owner != self) return BFIBER_ERR_INVALID_ARG;

    if (timeout_ns == 0u) {
        return BFIBER_ERR_TIMEOUT;
    }

    bfiber_sched_t *sched = self->sched;
    uint64_t now = bfiber_sched_now_ns(sched);
    uint64_t dl = (timeout_ns > UINT64_MAX - now) ? UINT64_MAX : (now + timeout_ns);

    bfiber_err_t terr = bfiber_timer_push(sched, self, dl);
    if (terr != BFIBER_OK) return terr;

    self->waiting_cond = cond;
    self->timed_out    = false;
    bfiber_wlist_push_back(&cond->waiters, self);

    bfiber_err_t uerr = bfiber_mutex_unlock(mtx);
    if (uerr != BFIBER_OK) {
        bfiber_wlist_unlink(&cond->waiters, self);
        self->waiting_cond = NULL;
        bfiber_timer_remove(sched, self);
        return uerr;
    }

    bfiber_sched_suspend_current(self, BFIBER_STATE_BLOCKED);

    bool did_timeout = self->timed_out;
    bfiber_err_t lerr = bfiber_mutex_lock(mtx);
    if (lerr != BFIBER_OK) return lerr;
    return did_timeout ? BFIBER_ERR_TIMEOUT : BFIBER_OK;
}

BFIBER_API bfiber_err_t bfiber_cond_wait_for_ms(
    bfiber_cond_t  *cond,
    bfiber_mutex_t *mtx,
    uint64_t        timeout_ms) {
    uint64_t ns = (timeout_ms > UINT64_MAX / 1000000ULL) ? UINT64_MAX : (timeout_ms * 1000000ULL);
    return bfiber_cond_wait_for_ns(cond, mtx, ns);
}

BFIBER_API void bfiber_cond_notify_one(bfiber_cond_t *cond) {
    if (!cond) return;
    struct bfiber_task *w = bfiber_wlist_pop_front(&cond->waiters);
    if (!w) return;
    w->waiting_cond = NULL;
    w->timed_out    = false;
    if (w->timer_heap_idx != SIZE_MAX) {
        bfiber_timer_remove(w->sched, w);
    }
    bfiber_sched_enqueue_ready(w->sched, w);
}

BFIBER_API void bfiber_cond_notify_all(bfiber_cond_t *cond) {
    if (!cond) return;
    for (;;) {
        struct bfiber_task *w = bfiber_wlist_pop_front(&cond->waiters);
        if (!w) break;
        w->waiting_cond = NULL;
        w->timed_out    = false;
        if (w->timer_heap_idx != SIZE_MAX) {
            bfiber_timer_remove(w->sched, w);
        }
        bfiber_sched_enqueue_ready(w->sched, w);
    }
}

/* =========================================================================
 * 2C. Reusable Cooperative Cyclic Barrier (`bfiber_barrier_t`)
 * ========================================================================= */
BFIBER_API bfiber_err_t bfiber_barrier_init(bfiber_barrier_t *barrier, uint32_t count) {
    if (!barrier || count == 0u) return BFIBER_ERR_INVALID_ARG;
    memset(barrier, 0, sizeof(*barrier));
    barrier->threshold = count;
    return BFIBER_OK;
}

BFIBER_API void bfiber_barrier_destroy(bfiber_barrier_t *barrier) {
    if (!barrier) return;
    memset(barrier, 0, sizeof(*barrier));
}

BFIBER_API bfiber_err_t bfiber_barrier_wait(bfiber_barrier_t *barrier, bool *opt_is_leader) {
    if (!barrier || barrier->threshold == 0u) return BFIBER_ERR_INVALID_ARG;
    struct bfiber_task *self = bfiber_self();
    if (!self) return BFIBER_ERR_NOT_IN_FIBER;

    if (barrier->waiting + 1u == barrier->threshold) {
        barrier->waiting = 0u;
        barrier->generation++;
        for (;;) {
            struct bfiber_task *w = bfiber_wlist_pop_front(&barrier->waiters);
            if (!w) break;
            bfiber_sched_enqueue_ready(w->sched, w);
        }
        if (opt_is_leader) *opt_is_leader = true;
        return BFIBER_OK;
    }

    barrier->waiting++;
    if (opt_is_leader) *opt_is_leader = false;
    bfiber_wlist_push_back(&barrier->waiters, self);
    bfiber_sched_suspend_current(self, BFIBER_STATE_BLOCKED);
    return BFIBER_OK;
}

/* =========================================================================
 * 2D. Bounded MPMC Fiber Channel (`bfiber_channel_t`)
 * ========================================================================= */
BFIBER_API bfiber_err_t bfiber_channel_init(
    bfiber_channel_t *ch,
    size_t            elem_size,
    size_t            capacity,
    bfiber_alloc_t   *alloc) {
    if (!ch || elem_size == 0u || capacity == 0u) {
        return BFIBER_ERR_INVALID_ARG;
    }
    if (elem_size > SIZE_MAX / capacity) {
        return BFIBER_ERR_OOM;
    }
    memset(ch, 0, sizeof(*ch));
    bfiber_alloc_t *a = bfiber_resolve_alloc(alloc);
    size_t buf_bytes = elem_size * capacity;
    uint8_t *buf = (uint8_t *)bfiber_mem_alloc(a, buf_bytes, BFIBER_DEFAULT_ALIGN);
    if (!buf) return BFIBER_ERR_OOM;

    ch->buffer    = buf;
    ch->elem_size = elem_size;
    ch->capacity  = capacity;
    ch->alloc     = a;
    return BFIBER_OK;
}

BFIBER_API void bfiber_channel_destroy(bfiber_channel_t *ch) {
    if (!ch) return;
    if (ch->buffer) {
        bfiber_alloc_t *a = bfiber_resolve_alloc(ch->alloc);
        bfiber_mem_free(a, ch->buffer, ch->elem_size * ch->capacity, BFIBER_DEFAULT_ALIGN);
    }
    memset(ch, 0, sizeof(*ch));
}

BFIBER_API void bfiber_channel_close(bfiber_channel_t *ch) {
    if (!ch || ch->closed) return;
    ch->closed = true;

    for (;;) {
        struct bfiber_task *sw = bfiber_wlist_pop_front(&ch->send_waiters);
        if (!sw) break;
        sw->chan_result  = BFIBER_CHANNEL_CLOSED;
        sw->chan_src_ptr = NULL;
        bfiber_sched_enqueue_ready(sw->sched, sw);
    }
    for (;;) {
        struct bfiber_task *rw = bfiber_wlist_pop_front(&ch->recv_waiters);
        if (!rw) break;
        rw->chan_result  = BFIBER_CHANNEL_CLOSED;
        rw->chan_dst_ptr = NULL;
        bfiber_sched_enqueue_ready(rw->sched, rw);
    }
}

BFIBER_API bool bfiber_channel_is_closed(const bfiber_channel_t *ch) {
    return ch ? ch->closed : true;
}

BFIBER_API bfiber_err_t bfiber_channel_try_push(bfiber_channel_t *ch, const void *elem) {
    if (!ch || !elem) return BFIBER_ERR_INVALID_ARG;
    if (ch->closed) return BFIBER_CHANNEL_CLOSED;

    /* Direct handoff if a consumer is already blocked waiting on empty channel */
    struct bfiber_task *rw = bfiber_wlist_pop_front(&ch->recv_waiters);
    if (rw) {
        if (rw->chan_dst_ptr) {
            memcpy(rw->chan_dst_ptr, elem, ch->elem_size);
        }
        rw->chan_dst_ptr = NULL;
        rw->chan_result  = BFIBER_OK;
        bfiber_sched_enqueue_ready(rw->sched, rw);
        return BFIBER_OK;
    }

    if (ch->count < ch->capacity) {
        memcpy(ch->buffer + (ch->tail * ch->elem_size), elem, ch->elem_size);
        ch->tail = (ch->tail + 1u) % ch->capacity;
        ch->count++;
        return BFIBER_OK;
    }
    return BFIBER_CHANNEL_FULL;
}

BFIBER_API bfiber_err_t bfiber_channel_push(bfiber_channel_t *ch, const void *elem) {
    if (!ch || !elem) return BFIBER_ERR_INVALID_ARG;
    bfiber_err_t res = bfiber_channel_try_push(ch, elem);
    if (res != BFIBER_CHANNEL_FULL) {
        return res;
    }
    struct bfiber_task *self = bfiber_self();
    if (!self) return BFIBER_ERR_NOT_IN_FIBER;

    self->chan_src_ptr = elem;
    self->chan_result  = BFIBER_OK;
    bfiber_wlist_push_back(&ch->send_waiters, self);
    bfiber_sched_suspend_current(self, BFIBER_STATE_BLOCKED);
    return self->chan_result;
}

BFIBER_API bfiber_err_t bfiber_channel_try_pop(bfiber_channel_t *ch, void *out_elem) {
    if (!ch) return BFIBER_ERR_INVALID_ARG;

    if (ch->count > 0u) {
        if (out_elem) {
            memcpy(out_elem, ch->buffer + (ch->head * ch->elem_size), ch->elem_size);
        }
        ch->head = (ch->head + 1u) % ch->capacity;
        ch->count--;

        /* Eagerly pull earliest blocked producer into freed ring slot to preserve FIFO */
        if (!ch->closed) {
            struct bfiber_task *sw = bfiber_wlist_pop_front(&ch->send_waiters);
            if (sw) {
                memcpy(ch->buffer + (ch->tail * ch->elem_size), sw->chan_src_ptr, ch->elem_size);
                ch->tail = (ch->tail + 1u) % ch->capacity;
                ch->count++;
                sw->chan_src_ptr = NULL;
                sw->chan_result  = BFIBER_OK;
                bfiber_sched_enqueue_ready(sw->sched, sw);
            }
        }
        return BFIBER_OK;
    }

    if (ch->closed) return BFIBER_CHANNEL_CLOSED;
    return BFIBER_CHANNEL_EMPTY;
}

BFIBER_API bfiber_err_t bfiber_channel_pop(bfiber_channel_t *ch, void *out_elem) {
    if (!ch) return BFIBER_ERR_INVALID_ARG;
    bfiber_err_t res = bfiber_channel_try_pop(ch, out_elem);
    if (res != BFIBER_CHANNEL_EMPTY) {
        return res;
    }
    struct bfiber_task *self = bfiber_self();
    if (!self) return BFIBER_ERR_NOT_IN_FIBER;

    self->chan_dst_ptr = out_elem;
    self->chan_result  = BFIBER_OK;
    bfiber_wlist_push_back(&ch->recv_waiters, self);
    bfiber_sched_suspend_current(self, BFIBER_STATE_BLOCKED);
    return self->chan_result;
}
