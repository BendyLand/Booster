/*
 * bfiber_sched.c - Cooperative M:1 fiber scheduler, O(log N) indexed timer min-heap,
 * `bfiber_self`, `bfiber_yield`, `bfiber_sleep_ns` / `bfiber_sleep_ms`, & `bfiber_join`
 */

#include "bfiber_internal.h"
#include <sys/select.h>
#include <time.h>

static _Thread_local struct bfiber_task *bfiber_g_tls_current = NULL;

/* -------------------------------------------------------------------------
 * Monotonic Ratcheted Nanosecond Clock
 * ------------------------------------------------------------------------- */
BFIBER_INTERNAL uint64_t bfiber_sched_now_ns(bfiber_sched_t *sched) {
    struct timespec ts;
    uint64_t ns = 0u;
    if (timespec_get(&ts, TIME_UTC) == TIME_UTC) {
        ns = (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
    }
    if (sched) {
        if (ns < sched->last_now_ns) {
            ns = sched->last_now_ns;
        } else {
            sched->last_now_ns = ns;
        }
    }
    return ns;
}

/* -------------------------------------------------------------------------
 * O(log N) Indexed Binary Min-Heap for Sleeping & Timed-Wait Fibers
 * ------------------------------------------------------------------------- */
static inline bool bfiber_timer_less(const struct bfiber_task *a, const struct bfiber_task *b) {
    if (a->sleep_deadline_ns != b->sleep_deadline_ns) {
        return a->sleep_deadline_ns < b->sleep_deadline_ns;
    }
    return a->sleep_seq < b->sleep_seq;
}

static inline void bfiber_timer_swap(bfiber_sched_t *sched, size_t i, size_t j) {
    struct bfiber_task *ti = sched->timer_heap[i];
    struct bfiber_task *tj = sched->timer_heap[j];
    sched->timer_heap[i]   = tj;
    sched->timer_heap[j]   = ti;
    tj->timer_heap_idx     = i;
    ti->timer_heap_idx     = j;
}

static void bfiber_timer_sift_up(bfiber_sched_t *sched, size_t idx) {
    while (idx > 0u) {
        size_t parent = (idx - 1u) / 2u;
        if (!bfiber_timer_less(sched->timer_heap[idx], sched->timer_heap[parent])) {
            break;
        }
        bfiber_timer_swap(sched, idx, parent);
        idx = parent;
    }
}

static void bfiber_timer_sift_down(bfiber_sched_t *sched, size_t idx) {
    for (;;) {
        size_t l = idx * 2u + 1u;
        size_t r = idx * 2u + 2u;
        size_t best = idx;
        if (l < sched->timer_size && bfiber_timer_less(sched->timer_heap[l], sched->timer_heap[best])) {
            best = l;
        }
        if (r < sched->timer_size && bfiber_timer_less(sched->timer_heap[r], sched->timer_heap[best])) {
            best = r;
        }
        if (best == idx) break;
        bfiber_timer_swap(sched, idx, best);
        idx = best;
    }
}

BFIBER_INTERNAL bfiber_err_t bfiber_timer_push(
    bfiber_sched_t     *sched,
    struct bfiber_task *task,
    uint64_t            deadline_ns) {
    if (sched->timer_size == sched->timer_cap) {
        size_t new_cap = (sched->timer_cap == 0u) ? 16u : (sched->timer_cap * 2u);
        struct bfiber_task **new_arr = (struct bfiber_task **)bfiber_mem_alloc(
            sched->alloc,
            new_cap * sizeof(struct bfiber_task *),
            BFIBER_DEFAULT_ALIGN);
        if (!new_arr) return BFIBER_ERR_OOM;
        if (sched->timer_heap) {
            memcpy(new_arr, sched->timer_heap, sched->timer_size * sizeof(struct bfiber_task *));
            bfiber_mem_free(
                sched->alloc,
                sched->timer_heap,
                sched->timer_cap * sizeof(struct bfiber_task *),
                BFIBER_DEFAULT_ALIGN);
        }
        sched->timer_heap = new_arr;
        sched->timer_cap  = new_cap;
    }
    task->sleep_deadline_ns = deadline_ns;
    task->sleep_seq         = ++sched->timer_seq;
    size_t idx              = sched->timer_size++;
    sched->timer_heap[idx]  = task;
    task->timer_heap_idx    = idx;
    bfiber_timer_sift_up(sched, idx);
    return BFIBER_OK;
}

BFIBER_INTERNAL void bfiber_timer_remove(bfiber_sched_t *sched, struct bfiber_task *task) {
    size_t idx = task->timer_heap_idx;
    if (idx == SIZE_MAX || idx >= sched->timer_size) {
        return;
    }
    task->timer_heap_idx = SIZE_MAX;
    sched->timer_size--;
    if (idx < sched->timer_size) {
        struct bfiber_task *last = sched->timer_heap[sched->timer_size];
        sched->timer_heap[idx]   = last;
        last->timer_heap_idx     = idx;
        bfiber_timer_sift_up(sched, idx);
        bfiber_timer_sift_down(sched, idx);
    }
}

static size_t bfiber_sched_wake_expired_timers(bfiber_sched_t *sched, uint64_t now_ns) {
    size_t woken = 0u;
    while (sched->timer_size > 0u && sched->timer_heap[0]->sleep_deadline_ns <= now_ns) {
        struct bfiber_task *due = sched->timer_heap[0];
        bfiber_timer_remove(sched, due);
        if (due->waiting_cond) {
            bfiber_wlist_unlink(&due->waiting_cond->waiters, due);
            due->waiting_cond = NULL;
            due->timed_out    = true;
        }
        bfiber_sched_enqueue_ready(sched, due);
        woken++;
    }
    return woken;
}

/* -------------------------------------------------------------------------
 * Scheduler Ready Queue & Context Switching
 * ------------------------------------------------------------------------- */
BFIBER_INTERNAL void bfiber_sched_enqueue_ready(bfiber_sched_t *sched, struct bfiber_task *task) {
    task->state = BFIBER_STATE_READY;
    bfiber_wlist_push_back(&sched->ready_queue, task);
}

BFIBER_INTERNAL void bfiber_sched_suspend_current(struct bfiber_task *self, bfiber_state_t next_state) {
    bfiber_sched_t *sched = self->sched;
    self->state = next_state;

    bfiber_asan_start_switch(
        &self->asan_fake_stack,
        sched->sched_asan_bottom,
        sched->sched_asan_size);
    bfiber_transfer_t tr = bfiber_ctx_jump(sched->sched_ctx, self);
    sched->sched_ctx = tr.prev_ctx;

    const void *old_b = NULL;
    size_t old_s = 0u;
    bfiber_asan_finish_switch(self->asan_fake_stack, &old_b, &old_s);
    sched->sched_asan_bottom     = old_b;
    sched->sched_asan_size       = old_s;
    sched->has_sched_asan_bounds = true;
}

static void bfiber_task_entry(bfiber_transfer_t tr) {
    struct bfiber_task *self = (struct bfiber_task *)tr.data;
    bfiber_sched_t *sched = self->sched;
    sched->sched_ctx = tr.prev_ctx;

    const void *old_b = NULL;
    size_t old_s = 0u;
    bfiber_asan_finish_switch(self->asan_fake_stack, &old_b, &old_s);
    sched->sched_asan_bottom     = old_b;
    sched->sched_asan_size       = old_s;
    sched->has_sched_asan_bounds = true;

    self->started = true;
    self->fn(self->arg);
    self->state = BFIBER_STATE_DONE;

    bfiber_asan_start_switch(NULL, sched->sched_asan_bottom, sched->sched_asan_size);
    bfiber_ctx_jump(sched->sched_ctx, self);
}

static void bfiber_sched_dispatch(bfiber_sched_t *sched, struct bfiber_task *task) {
    struct bfiber_task *prev_tls = bfiber_g_tls_current;
    sched->current       = task;
    bfiber_g_tls_current = task;
    task->state          = BFIBER_STATE_RUNNING;
    sched->context_switches++;

    bfiber_asan_start_switch(&sched->sched_asan_fake, task->stack_base, task->stack_size);
    bfiber_transfer_t tr = bfiber_ctx_jump(task->ctx, task);
    const void *old_b = NULL;
    size_t old_s = 0u;
    bfiber_asan_finish_switch(sched->sched_asan_fake, &old_b, &old_s);

    task->ctx            = (task->state == BFIBER_STATE_DONE) ? NULL : tr.prev_ctx;
    sched->current       = NULL;
    bfiber_g_tls_current = prev_tls;

    if (task->state == BFIBER_STATE_DONE) {
        if (task->stack_base) {
            bfiber_asan_unpoison(task->stack_base, task->stack_size);
            bfiber_mem_free(sched->alloc, task->stack_base, task->stack_size, BFIBER_DEFAULT_ALIGN);
            task->stack_base = NULL;
        }
        for (;;) {
            struct bfiber_task *jw = bfiber_wlist_pop_front(&task->join_waiters);
            if (!jw) break;
            bfiber_sched_enqueue_ready(sched, jw);
        }
        if (sched->active_count > 0u) {
            sched->active_count--;
        }
    }
}

/* -------------------------------------------------------------------------
 * Public Scheduler Lifecycle & Execution API
 * ------------------------------------------------------------------------- */
BFIBER_API bfiber_err_t bfiber_sched_init(bfiber_sched_t *sched, bfiber_alloc_t *alloc) {
    if (!sched) return BFIBER_ERR_INVALID_ARG;
    memset(sched, 0, sizeof(*sched));
    sched->alloc = bfiber_resolve_alloc(alloc);
    return BFIBER_OK;
}

BFIBER_API void bfiber_sched_destroy(bfiber_sched_t *sched) {
    if (!sched) return;
    bfiber_alloc_t *a = bfiber_resolve_alloc(sched->alloc);

    struct bfiber_task *cur = sched->all_head;
    while (cur) {
        struct bfiber_task *next = cur->all_next;
#ifdef BFIBER_HAS_ASAN
        if (cur->started && cur->state != BFIBER_STATE_DONE && cur->asan_fake_stack) {
            void *caller_fake = NULL;
            const void *old_b = NULL;
            size_t old_s = 0u;
            bfiber_asan_start_switch(&caller_fake, cur->stack_base, cur->stack_size);
            bfiber_asan_finish_switch(cur->asan_fake_stack, &old_b, &old_s);
            bfiber_asan_start_switch(NULL, old_b, old_s);
            bfiber_asan_finish_switch(caller_fake, &old_b, &old_s);
            cur->asan_fake_stack = NULL;
        }
#endif
        if (cur->stack_base) {
            bfiber_asan_unpoison(cur->stack_base, cur->stack_size);
            bfiber_mem_free(a, cur->stack_base, cur->stack_size, BFIBER_DEFAULT_ALIGN);
        }
        bfiber_mem_free(a, cur, sizeof(struct bfiber_task), BFIBER_DEFAULT_ALIGN);
        cur = next;
    }

    if (sched->timer_heap) {
        bfiber_mem_free(
            a,
            sched->timer_heap,
            sched->timer_cap * sizeof(struct bfiber_task *),
            BFIBER_DEFAULT_ALIGN);
    }
    memset(sched, 0, sizeof(*sched));
}

BFIBER_API bfiber_err_t bfiber_spawn(
    bfiber_sched_t  *sched,
    bfiber_fn_t      fn,
    void            *arg,
    size_t           stack_size,
    bfiber_handle_t *out_handle) {
    if (!sched || !fn) return BFIBER_ERR_INVALID_ARG;

    size_t sz = (stack_size == 0u) ? BFIBER_DEFAULT_STACK_SIZE : stack_size;
    if (sz < BFIBER_MIN_STACK_SIZE) {
        return BFIBER_ERR_STACK_TOO_SMALL;
    }
    size_t rem = sz % BFIBER_DEFAULT_ALIGN;
    if (rem != 0u) {
        sz += (BFIBER_DEFAULT_ALIGN - rem);
    }

    bfiber_alloc_t *a = bfiber_resolve_alloc(sched->alloc);
    struct bfiber_task *task = (struct bfiber_task *)bfiber_mem_alloc(
        a,
        sizeof(struct bfiber_task),
        BFIBER_DEFAULT_ALIGN);
    if (!task) return BFIBER_ERR_OOM;
    memset(task, 0, sizeof(*task));

    void *stack_mem = bfiber_mem_alloc(a, sz, BFIBER_DEFAULT_ALIGN);
    if (!stack_mem) {
        bfiber_mem_free(a, task, sizeof(struct bfiber_task), BFIBER_DEFAULT_ALIGN);
        return BFIBER_ERR_OOM;
    }
    bfiber_asan_unpoison(stack_mem, sz);

    task->sched          = sched;
    task->fn             = fn;
    task->arg            = arg;
    task->stack_base     = stack_mem;
    task->stack_size     = sz;
    task->id             = ++sched->next_fiber_id;
    task->timer_heap_idx = SIZE_MAX;
    task->ctx            = bfiber_ctx_make(stack_mem, sz, bfiber_task_entry);
    if (!task->ctx) {
        bfiber_mem_free(a, stack_mem, sz, BFIBER_DEFAULT_ALIGN);
        bfiber_mem_free(a, task, sizeof(struct bfiber_task), BFIBER_DEFAULT_ALIGN);
        return BFIBER_ERR_STACK_TOO_SMALL;
    }

    task->all_next  = sched->all_head;
    sched->all_head = task;
    sched->active_count++;

    bfiber_sched_enqueue_ready(sched, task);
    if (out_handle) {
        *out_handle = task;
    }
    return BFIBER_OK;
}

BFIBER_API bool bfiber_run_one(bfiber_sched_t *sched) {
    if (!sched) return false;

    if (sched->timer_size > 0u) {
        bfiber_sched_wake_expired_timers(sched, bfiber_sched_now_ns(sched));
    }

    /* If no fiber is ready yet, wait until the earliest timer deadline */
    while (!sched->ready_queue.head && sched->timer_size > 0u) {
        uint64_t now = bfiber_sched_now_ns(sched);
        uint64_t next_dl = sched->timer_heap[0]->sleep_deadline_ns;
        if (next_dl > now) {
            uint64_t rem_ns = next_dl - now;
            if (rem_ns >= 100000ULL) {
                uint64_t wait_us = rem_ns / 1000ULL;
                struct timeval tv;
                tv.tv_sec  = (long)(wait_us / 1000000ULL);
                tv.tv_usec = (long)(wait_us % 1000000ULL);
                select(0, NULL, NULL, NULL, &tv);
            }
        }
        bfiber_sched_wake_expired_timers(sched, bfiber_sched_now_ns(sched));
    }

    struct bfiber_task *next = bfiber_wlist_pop_front(&sched->ready_queue);
    if (!next) {
        return false;
    }
    bfiber_sched_dispatch(sched, next);
    return true;
}

BFIBER_API bfiber_err_t bfiber_run(bfiber_sched_t *sched) {
    if (!sched) return BFIBER_ERR_INVALID_ARG;
    while (bfiber_run_one(sched)) {
        /* Keep driving ready fibers and due timers until idle */
    }
    return (sched->active_count == 0u) ? BFIBER_OK : BFIBER_ERR_DEADLOCK;
}

BFIBER_API size_t bfiber_sched_active_count(const bfiber_sched_t *sched) {
    return sched ? sched->active_count : 0u;
}

BFIBER_API uint64_t bfiber_sched_switch_count(const bfiber_sched_t *sched) {
    return sched ? sched->context_switches : 0u;
}

/* -------------------------------------------------------------------------
 * `this_fiber` Operations (`self`, `id`, `yield`, `sleep_ns`, `sleep_ms`, `join`)
 * ------------------------------------------------------------------------- */
BFIBER_API bfiber_handle_t bfiber_self(void) {
    return bfiber_g_tls_current;
}

BFIBER_API bfiber_id_t bfiber_id(void) {
    return bfiber_g_tls_current ? bfiber_g_tls_current->id : BFIBER_INVALID_ID;
}

BFIBER_API bfiber_id_t bfiber_handle_id(bfiber_handle_t handle) {
    return handle ? handle->id : BFIBER_INVALID_ID;
}

BFIBER_API bool bfiber_is_done(bfiber_handle_t handle) {
    return handle ? (handle->state == BFIBER_STATE_DONE) : true;
}

BFIBER_API void bfiber_yield(void) {
    struct bfiber_task *self = bfiber_g_tls_current;
    if (!self) return;
    bfiber_sched_enqueue_ready(self->sched, self);
    bfiber_sched_suspend_current(self, BFIBER_STATE_READY);
}

BFIBER_API bfiber_err_t bfiber_sleep_ns(uint64_t ns) {
    struct bfiber_task *self = bfiber_g_tls_current;
    if (!self) return BFIBER_ERR_NOT_IN_FIBER;
    if (ns == 0u) {
        bfiber_yield();
        return BFIBER_OK;
    }
    bfiber_sched_t *sched = self->sched;
    uint64_t now = bfiber_sched_now_ns(sched);
    uint64_t dl = (ns > UINT64_MAX - now) ? UINT64_MAX : (now + ns);
    bfiber_err_t err = bfiber_timer_push(sched, self, dl);
    if (err != BFIBER_OK) return err;

    bfiber_sched_suspend_current(self, BFIBER_STATE_SLEEPING);
    return BFIBER_OK;
}

BFIBER_API bfiber_err_t bfiber_sleep_ms(uint64_t ms) {
    uint64_t ns = (ms > UINT64_MAX / 1000000ULL) ? UINT64_MAX : (ms * 1000000ULL);
    return bfiber_sleep_ns(ns);
}

BFIBER_API bfiber_err_t bfiber_join(bfiber_handle_t handle) {
    if (!handle) return BFIBER_ERR_INVALID_ARG;
    struct bfiber_task *self = bfiber_g_tls_current;
    if (self == handle) {
        return BFIBER_ERR_DEADLOCK;
    }
    if (handle->joined) {
        return BFIBER_ERR_ALREADY_JOINED;
    }
    if (handle->state == BFIBER_STATE_DONE) {
        handle->joined = true;
        return BFIBER_OK;
    }
    if (self) {
        if (self->sched != handle->sched) {
            return BFIBER_ERR_INVALID_ARG;
        }
        bfiber_wlist_push_back(&handle->join_waiters, self);
        bfiber_sched_suspend_current(self, BFIBER_STATE_BLOCKED);
        handle->joined = true;
        return BFIBER_OK;
    }
    /* Called from external OS thread driving `handle->sched` */
    while (handle->state != BFIBER_STATE_DONE) {
        if (!bfiber_run_one(handle->sched)) {
            return BFIBER_ERR_DEADLOCK;
        }
    }
    handle->joined = true;
    return BFIBER_OK;
}
