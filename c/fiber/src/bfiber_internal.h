/*
 * bfiber_internal.h - Internal task control block, embedded x86-64 context primitive,
 * intrusive doubly-linked wait queues, & ASan hooks for Boost.Fiber C port
 */

#ifndef BFIBER_INTERNAL_H_INCLUDED
#define BFIBER_INTERNAL_H_INCLUDED

#include "bfiber.h"
#include <stdlib.h>
#include <string.h>

#if !defined(__x86_64__) && !defined(_M_X64)
#  error "bfiber currently requires x86-64 System V ABI"
#endif

#ifndef BFIBER_INTERNAL
#  if defined(BFIBER_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BFIBER_INTERNAL static __attribute__((unused))
#    else
#      define BFIBER_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BFIBER_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BFIBER_INTERNAL
#  endif
#endif

/* -------------------------------------------------------------------------
 * AddressSanitizer Fiber-Switch & Unpoison Hooks
 * ------------------------------------------------------------------------- */
#if defined(__SANITIZE_ADDRESS__)
#  define BFIBER_HAS_ASAN 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define BFIBER_HAS_ASAN 1
#  endif
#endif

#ifdef BFIBER_HAS_ASAN
#  define BFIBER_NO_SANITIZE __attribute__((no_sanitize_address))
void __sanitizer_start_switch_fiber(void **fake_stack_save, const void *bottom, size_t size);
void __sanitizer_finish_switch_fiber(void *fake_stack_save, const void **bottom_old, size_t *size_old);
void __asan_unpoison_memory_region(void const volatile *addr, size_t size);
#else
#  define BFIBER_NO_SANITIZE
#endif

#define BFIBER_DEFAULT_ALIGN 16u

typedef void *bfiber_ctx_t;

typedef struct bfiber_transfer {
    bfiber_ctx_t prev_ctx;
    void        *data;
} bfiber_transfer_t;

typedef void (*bfiber_ctx_fn_t)(bfiber_transfer_t transfer);

typedef enum bfiber_state {
    BFIBER_STATE_READY = 0,
    BFIBER_STATE_RUNNING,
    BFIBER_STATE_SLEEPING,
    BFIBER_STATE_BLOCKED,
    BFIBER_STATE_DONE
} bfiber_state_t;

struct bfiber_task {
    bfiber_ctx_t        ctx;
    bfiber_sched_t     *sched;
    bfiber_fn_t         fn;
    void               *arg;
    void               *stack_base;
    size_t              stack_size;
    bfiber_id_t         id;
    bfiber_state_t      state;
    bool                started;
    bool                joined;
    struct bfiber_task *all_next;
    struct bfiber_task *q_prev;
    struct bfiber_task *q_next;
    bfiber_wait_list_t  join_waiters;
    uint64_t            sleep_deadline_ns;
    uint64_t            sleep_seq;
    size_t              timer_heap_idx;
    bfiber_cond_t      *waiting_cond;
    bool                timed_out;
    const void         *chan_src_ptr;
    void               *chan_dst_ptr;
    bfiber_err_t        chan_result;
    void               *asan_fake_stack;
};

/* -------------------------------------------------------------------------
 * Allocator & ASan Inline Helpers
 * ------------------------------------------------------------------------- */
static inline bfiber_alloc_t *bfiber_resolve_alloc(bfiber_alloc_t *a) {
    return a ? a : bfiber_default_alloc();
}

static inline void *bfiber_mem_alloc(bfiber_alloc_t *a, size_t bytes, size_t align) {
    if (bytes == 0u) bytes = 1u;
    if (align < BFIBER_DEFAULT_ALIGN) align = BFIBER_DEFAULT_ALIGN;
    return a->alloc_fn(bytes, align, a->ctx);
}

static inline void bfiber_mem_free(bfiber_alloc_t *a, void *ptr, size_t bytes, size_t align) {
    if (!ptr) return;
    if (bytes == 0u) bytes = 1u;
    if (align < BFIBER_DEFAULT_ALIGN) align = BFIBER_DEFAULT_ALIGN;
    a->free_fn(ptr, bytes, align, a->ctx);
}

static inline void bfiber_asan_unpoison(const void *addr, size_t size) {
#ifdef BFIBER_HAS_ASAN
    if (addr && size > 0u) {
        __asan_unpoison_memory_region(addr, size);
    }
#else
    (void)addr;
    (void)size;
#endif
}

static inline void bfiber_asan_start_switch(void **fake_save, const void *bottom, size_t size) {
#ifdef BFIBER_HAS_ASAN
    __sanitizer_start_switch_fiber(fake_save, bottom, size);
#else
    (void)fake_save;
    (void)bottom;
    (void)size;
#endif
}

static inline void bfiber_asan_finish_switch(void *fake_restore, const void **old_bottom, size_t *old_size) {
#ifdef BFIBER_HAS_ASAN
    __sanitizer_finish_switch_fiber(fake_restore, old_bottom, old_size);
#else
    (void)fake_restore;
    if (old_bottom) *old_bottom = NULL;
    if (old_size) *old_size = 0u;
#endif
}

/* -------------------------------------------------------------------------
 * Intrusive Doubly-Linked FIFO Wait List Helpers (`q_prev` / `q_next`)
 * ------------------------------------------------------------------------- */
static inline void bfiber_wlist_push_back(bfiber_wait_list_t *list, struct bfiber_task *task) {
    task->q_next = NULL;
    task->q_prev = list->tail;
    if (list->tail) {
        list->tail->q_next = task;
    } else {
        list->head = task;
    }
    list->tail = task;
}

static inline struct bfiber_task *bfiber_wlist_pop_front(bfiber_wait_list_t *list) {
    struct bfiber_task *t = list->head;
    if (!t) return NULL;
    list->head = t->q_next;
    if (list->head) {
        list->head->q_prev = NULL;
    } else {
        list->tail = NULL;
    }
    t->q_next = NULL;
    t->q_prev = NULL;
    return t;
}

static inline void bfiber_wlist_unlink(bfiber_wait_list_t *list, struct bfiber_task *task) {
    if (task->q_prev) {
        task->q_prev->q_next = task->q_next;
    } else if (list->head == task) {
        list->head = task->q_next;
    }
    if (task->q_next) {
        task->q_next->q_prev = task->q_prev;
    } else if (list->tail == task) {
        list->tail = task->q_prev;
    }
    task->q_prev = NULL;
    task->q_next = NULL;
}

/* -------------------------------------------------------------------------
 * Internal Embedded Context & Scheduler Hooks
 * ------------------------------------------------------------------------- */
BFIBER_INTERNAL bfiber_ctx_t      bfiber_ctx_make(void *stack_base, size_t stack_size, bfiber_ctx_fn_t fn);
BFIBER_INTERNAL bfiber_transfer_t bfiber_ctx_jump(bfiber_ctx_t target, void *data);

BFIBER_INTERNAL uint64_t    bfiber_sched_now_ns(bfiber_sched_t *sched);
BFIBER_INTERNAL void        bfiber_sched_enqueue_ready(bfiber_sched_t *sched, struct bfiber_task *task);
BFIBER_INTERNAL void        bfiber_sched_suspend_current(struct bfiber_task *self, bfiber_state_t next_state);
BFIBER_INTERNAL bfiber_err_t bfiber_timer_push(bfiber_sched_t *sched, struct bfiber_task *task, uint64_t deadline_ns);
BFIBER_INTERNAL void        bfiber_timer_remove(bfiber_sched_t *sched, struct bfiber_task *task);

#endif /* BFIBER_INTERNAL_H_INCLUDED */
