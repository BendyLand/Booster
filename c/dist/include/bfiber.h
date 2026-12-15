/*
 * single_header/bfiber.h - Single-Header Pure C11 Boost.Fiber Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BFIBER_IMPLEMENTATION
 *       #include "bfiber.h"
 *     In all other files:
 *       #include "bfiber.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BFIBER_HEADER_ONLY
 *       #include "bfiber.h"
 */
#ifdef BFIBER_HEADER_ONLY
#  ifndef BFIBER_STATIC
#    define BFIBER_STATIC
#  endif
#  ifndef BFIBER_IMPLEMENTATION
#    define BFIBER_IMPLEMENTATION
#  endif
#endif

/*
 * bfiber.h - Pure C11 (+ x86-64 System V ABI / POSIX) Port of Boost.Fiber
 *
 * Standalone zero-dependency cooperative M:1 user-space fiber runtime (embeds
 * its own `bfiber_`-prefixed x86-64 context-switch primitive so `bfiber.h` has
 * zero `#include` dependency on `c/context` and never collides with `bctx.h` in
 * unity builds):
 *   1. Cooperative User-Space M:1 Fiber Scheduler (`bfiber_sched_t`):
 *      - `bfiber_sched_init`, `bfiber_sched_destroy`, `bfiber_spawn`,
 *        `bfiber_run`, `bfiber_run_one`.
 *      - Inside any fiber: `bfiber_self`, `bfiber_id`, `bfiber_yield`,
 *        `bfiber_sleep_ns`, `bfiber_sleep_ms` (O(log N) indexed timer min-heap
 *        without blocking ready fibers), and `bfiber_join`.
 *   2. Fiber-Aware Cooperative Synchronization Primitives (Zero OS Blocking):
 *      - `bfiber_mutex_t`: FIFO cooperative mutex (`init`, `lock`, `try_lock`, `unlock`).
 *      - `bfiber_cond_t`: Cooperative condition variable (`wait`, `wait_for_ms`,
 *        `notify_one`, `notify_all`).
 *      - `bfiber_barrier_t`: Reusable cyclic cooperative barrier (`init`, `wait`).
 *      - `bfiber_channel_t`: Bounded buffered MPMC channel (`capacity >= 1`:
 *        `push`, `try_push`, `pop`, `try_pop`, `close` waking waiters with
 *        `BFIBER_CHANNEL_CLOSED`).
 */

#ifndef BFIBER_H_INCLUDED
#define BFIBER_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BFIBER_API
#  if defined(BFIBER_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BFIBER_API static __attribute__((unused))
#    else
#      define BFIBER_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BFIBER_SHARED_BUILD)
#      define BFIBER_API __declspec(dllexport)
#    elif defined(BFIBER_SHARED)
#      define BFIBER_API __declspec(dllimport)
#    else
#      define BFIBER_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BFIBER_API __attribute__((visibility("default")))
#  else
#    define BFIBER_API
#  endif
#endif

/* -------------------------------------------------------------------------
 * Shared Zero-Dependency Allocator Callback Struct (`booster_alloc_t`)
 * ------------------------------------------------------------------------- */
#ifndef BOOSTER_ALLOC_T_DEFINED
#define BOOSTER_ALLOC_T_DEFINED
typedef struct booster_alloc {
    void *(*alloc_fn)(size_t bytes, size_t align, void *ctx);
    void  (*free_fn)(void *ptr, size_t bytes, size_t align, void *ctx);
    void *ctx;
} booster_alloc_t;
#endif

typedef booster_alloc_t bfiber_alloc_t;

BFIBER_API bfiber_alloc_t *bfiber_default_alloc(void);

/* -------------------------------------------------------------------------
 * Error & Status Codes
 * ------------------------------------------------------------------------- */
typedef enum bfiber_err {
    BFIBER_OK = 0,
    BFIBER_ERR_INVALID_ARG,
    BFIBER_ERR_OOM,
    BFIBER_ERR_STACK_TOO_SMALL,
    BFIBER_ERR_NOT_IN_FIBER,
    BFIBER_ERR_DEADLOCK,
    BFIBER_ERR_TIMEOUT,
    BFIBER_ERR_ALREADY_JOINED,
    BFIBER_CHANNEL_FULL,
    BFIBER_CHANNEL_EMPTY,
    BFIBER_CHANNEL_CLOSED
} bfiber_err_t;

BFIBER_API const char *bfiber_err_str(bfiber_err_t err);

/* =========================================================================
 * 1. Cooperative M:1 Fiber Scheduler (`bfiber_sched_t`)
 * ========================================================================= */
#define BFIBER_INVALID_ID         ((uint64_t)0u)
#define BFIBER_DEFAULT_STACK_SIZE ((size_t)65536u)
#define BFIBER_MIN_STACK_SIZE     ((size_t)16384u)

typedef uint64_t             bfiber_id_t;
typedef struct bfiber_task  *bfiber_handle_t;
typedef void               (*bfiber_fn_t)(void *arg);

typedef struct bfiber_wait_list {
    struct bfiber_task *head;
    struct bfiber_task *tail;
} bfiber_wait_list_t;

typedef struct bfiber_sched {
    void               *sched_ctx;
    struct bfiber_task *current;
    bfiber_wait_list_t  ready_queue;
    struct bfiber_task *all_head;
    struct bfiber_task **timer_heap;
    size_t              timer_size;
    size_t              timer_cap;
    uint64_t            timer_seq;
    uint64_t            next_fiber_id;
    size_t              active_count;
    uint64_t            context_switches;
    uint64_t            last_now_ns;
    bfiber_alloc_t     *alloc;
    void               *sched_asan_fake;
    const void         *sched_asan_bottom;
    size_t              sched_asan_size;
    bool                has_sched_asan_bounds;
} bfiber_sched_t;

BFIBER_API bfiber_err_t bfiber_sched_init(bfiber_sched_t *sched, bfiber_alloc_t *alloc);
BFIBER_API void         bfiber_sched_destroy(bfiber_sched_t *sched);

/*
 * `bfiber_spawn`:
 *   Creates a new fiber scheduled on `sched`'s FIFO ready queue.
 *   - `stack_size == 0` uses `BFIBER_DEFAULT_STACK_SIZE` (64 KiB).
 *   - `out_handle` may be `NULL` for detached fibers or non-NULL to join/inspect.
 */
BFIBER_API bfiber_err_t bfiber_spawn(
    bfiber_sched_t  *sched,
    bfiber_fn_t      fn,
    void            *arg,
    size_t           stack_size,
    bfiber_handle_t *out_handle);

/* Runs all ready fibers + timer heap until every fiber completes (or deadlock) */
BFIBER_API bfiber_err_t bfiber_run(bfiber_sched_t *sched);

/* Executes at most one ready fiber quantum (waking/waiting on due timers); returns false when idle/done */
BFIBER_API bool         bfiber_run_one(bfiber_sched_t *sched);

BFIBER_API size_t       bfiber_sched_active_count(const bfiber_sched_t *sched);
BFIBER_API uint64_t     bfiber_sched_switch_count(const bfiber_sched_t *sched);

/* Operations invoked inside any running fiber (`bfiber_this_fiber::*`) */
BFIBER_API bfiber_handle_t bfiber_self(void);
BFIBER_API bfiber_id_t     bfiber_id(void);
BFIBER_API bfiber_id_t     bfiber_handle_id(bfiber_handle_t handle);
BFIBER_API bool            bfiber_is_done(bfiber_handle_t handle);
BFIBER_API void            bfiber_yield(void);
BFIBER_API bfiber_err_t    bfiber_sleep_ns(uint64_t ns);
BFIBER_API bfiber_err_t    bfiber_sleep_ms(uint64_t ms);
BFIBER_API bfiber_err_t    bfiber_join(bfiber_handle_t handle);

/* =========================================================================
 * 2. Cooperative Synchronization Primitives (`mutex`, `cond`, `barrier`, `channel`)
 * ========================================================================= */

/* 2A. Cooperative FIFO Mutex (`boost::fibers::mutex`) */
typedef struct bfiber_mutex {
    struct bfiber_task *owner;
    bfiber_wait_list_t  waiters;
} bfiber_mutex_t;

BFIBER_API bfiber_err_t bfiber_mutex_init(bfiber_mutex_t *mtx);
BFIBER_API void         bfiber_mutex_destroy(bfiber_mutex_t *mtx);
BFIBER_API bfiber_err_t bfiber_mutex_lock(bfiber_mutex_t *mtx);
BFIBER_API bool         bfiber_mutex_try_lock(bfiber_mutex_t *mtx);
BFIBER_API bfiber_err_t bfiber_mutex_unlock(bfiber_mutex_t *mtx);

/* 2B. Cooperative Condition Variable (`boost::fibers::condition_variable`) */
typedef struct bfiber_cond {
    bfiber_wait_list_t waiters;
} bfiber_cond_t;

BFIBER_API bfiber_err_t bfiber_cond_init(bfiber_cond_t *cond);
BFIBER_API void         bfiber_cond_destroy(bfiber_cond_t *cond);
BFIBER_API bfiber_err_t bfiber_cond_wait(bfiber_cond_t *cond, bfiber_mutex_t *mtx);
BFIBER_API bfiber_err_t bfiber_cond_wait_for_ns(bfiber_cond_t *cond, bfiber_mutex_t *mtx, uint64_t timeout_ns);
BFIBER_API bfiber_err_t bfiber_cond_wait_for_ms(bfiber_cond_t *cond, bfiber_mutex_t *mtx, uint64_t timeout_ms);
BFIBER_API void         bfiber_cond_notify_one(bfiber_cond_t *cond);
BFIBER_API void         bfiber_cond_notify_all(bfiber_cond_t *cond);

/* 2C. Reusable Cooperative Cyclic Barrier (`boost::fibers::barrier`) */
typedef struct bfiber_barrier {
    uint32_t           threshold;
    uint32_t           waiting;
    uint64_t           generation;
    bfiber_wait_list_t waiters;
} bfiber_barrier_t;

BFIBER_API bfiber_err_t bfiber_barrier_init(bfiber_barrier_t *barrier, uint32_t count);
BFIBER_API void         bfiber_barrier_destroy(bfiber_barrier_t *barrier);
BFIBER_API bfiber_err_t bfiber_barrier_wait(bfiber_barrier_t *barrier, bool *opt_is_leader);

/* 2D. Bounded MPMC Fiber Channel (`boost::fibers::buffered_channel`) */
typedef struct bfiber_channel {
    uint8_t           *buffer;
    size_t             elem_size;
    size_t             capacity;
    size_t             head;
    size_t             tail;
    size_t             count;
    bool               closed;
    bfiber_wait_list_t send_waiters;
    bfiber_wait_list_t recv_waiters;
    bfiber_alloc_t    *alloc;
} bfiber_channel_t;

BFIBER_API bfiber_err_t bfiber_channel_init(
    bfiber_channel_t *ch,
    size_t            elem_size,
    size_t            capacity, /* >= 1 */
    bfiber_alloc_t   *alloc);

BFIBER_API void         bfiber_channel_destroy(bfiber_channel_t *ch);
BFIBER_API void         bfiber_channel_close(bfiber_channel_t *ch);
BFIBER_API bool         bfiber_channel_is_closed(const bfiber_channel_t *ch);

BFIBER_API bfiber_err_t bfiber_channel_push(bfiber_channel_t *ch, const void *elem);
BFIBER_API bfiber_err_t bfiber_channel_try_push(bfiber_channel_t *ch, const void *elem);
BFIBER_API bfiber_err_t bfiber_channel_pop(bfiber_channel_t *ch, void *out_elem);
BFIBER_API bfiber_err_t bfiber_channel_try_pop(bfiber_channel_t *ch, void *out_elem);

#ifdef __cplusplus
}
#endif

#endif /* BFIBER_H_INCLUDED */

#ifdef BFIBER_IMPLEMENTATION
#ifndef BFIBER_IMPLEMENTATION_INCLUDED
#define BFIBER_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BFIBER_AMALGAMATED 1

/* --- Begin bfiber_internal.h --- */
/*
 * bfiber_internal.h - Internal task control block, embedded x86-64 context primitive,
 * intrusive doubly-linked wait queues, & ASan hooks for Boost.Fiber C port
 */

#ifndef BFIBER_INTERNAL_H_INCLUDED
#define BFIBER_INTERNAL_H_INCLUDED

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
/* --- End bfiber_internal.h --- */

/* --- Begin bfiber_ctx.c --- */
/*
 * bfiber_ctx.c - Standalone `bfiber_`-prefixed x86-64 System V ABI context switcher
 *
 * Self-contained with zero dependency on `c/context` so `single_header/bfiber.h`
 * is 100% standalone and unity-build safe alongside `single_header/bctx.h`.
 */


/* -------------------------------------------------------------------------
 * Default 16-Byte Aligned Heap Allocator (`booster_alloc_t`)
 * ------------------------------------------------------------------------- */
static void *bfiber_std_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0u) bytes = 1u;
    if (align < BFIBER_DEFAULT_ALIGN) align = BFIBER_DEFAULT_ALIGN;
    if ((align & (align - 1u)) != 0u) {
        size_t p = BFIBER_DEFAULT_ALIGN;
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

static void bfiber_std_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)align;
    (void)ctx;
    if (!ptr) return;
    free(((void **)ptr)[-1]);
}

static bfiber_alloc_t bfiber_g_default_alloc = {
    bfiber_std_alloc_fn,
    bfiber_std_free_fn,
    NULL
};

BFIBER_API bfiber_alloc_t *bfiber_default_alloc(void) {
    return &bfiber_g_default_alloc;
}

BFIBER_API const char *bfiber_err_str(bfiber_err_t err) {
    switch (err) {
        case BFIBER_OK:                 return "ok";
        case BFIBER_ERR_INVALID_ARG:    return "invalid argument";
        case BFIBER_ERR_OOM:            return "out of memory";
        case BFIBER_ERR_STACK_TOO_SMALL:return "stack size too small";
        case BFIBER_ERR_NOT_IN_FIBER:   return "operation requires running fiber context";
        case BFIBER_ERR_DEADLOCK:       return "deadlock detected";
        case BFIBER_ERR_TIMEOUT:        return "timed out";
        case BFIBER_ERR_ALREADY_JOINED: return "fiber already joined";
        case BFIBER_CHANNEL_FULL:       return "channel full";
        case BFIBER_CHANNEL_EMPTY:      return "channel empty";
        case BFIBER_CHANNEL_CLOSED:     return "channel closed";
        default:                        return "unknown bfiber error";
    }
}

/* -------------------------------------------------------------------------
 * x86-64 System V ABI Naked Inline-Assembly Context Primitives
 * ------------------------------------------------------------------------- */
static BFIBER_NO_SANITIZE __attribute__((naked, noinline, unused))
void bfiber_asm_exit_stub(void) {
    __asm__ __volatile__ (
        "andq $-16, %rsp\n\t"
        "call abort@PLT\n\t"
        "hlt\n\t"
    );
}

static BFIBER_NO_SANITIZE __attribute__((naked, noinline, unused))
void bfiber_asm_trampoline(void) {
    __asm__ __volatile__ (
        "popq %r8\n\t"
        "movq %rax, %rdi\n\t"
        "movq %rdx, %rsi\n\t"
        "jmp  *%r8\n\t"
    );
}

static BFIBER_NO_SANITIZE __attribute__((naked, noinline, unused))
bfiber_transfer_t bfiber_asm_jump(
    __attribute__((unused)) bfiber_ctx_t target,
    __attribute__((unused)) void *data) {
    __asm__ __volatile__ (
        "pushq %rbp\n\t"
        "pushq %rbx\n\t"
        "pushq %r12\n\t"
        "pushq %r13\n\t"
        "pushq %r14\n\t"
        "pushq %r15\n\t"
        "movq  %rsp, %rax\n\t"
        "movq  %rdi, %rsp\n\t"
        "movq  %rsi, %rdx\n\t"
        "popq  %r15\n\t"
        "popq  %r14\n\t"
        "popq  %r13\n\t"
        "popq  %r12\n\t"
        "popq  %rbx\n\t"
        "popq  %rbp\n\t"
        "ret\n\t"
    );
}

BFIBER_INTERNAL bfiber_ctx_t bfiber_ctx_make(void *stack_base, size_t stack_size, bfiber_ctx_fn_t fn) {
    if (!stack_base || !fn || stack_size < 128u) {
        return NULL;
    }
    uintptr_t bottom = (uintptr_t)stack_base;
    uintptr_t top = (bottom + stack_size) & ~(uintptr_t)15u;
    if (top < bottom || (top - bottom) < 72u) {
        return NULL;
    }
    uint64_t *sp = (uint64_t *)top;
    *(--sp) = (uint64_t)(uintptr_t)&bfiber_asm_exit_stub;
    *(--sp) = (uint64_t)(uintptr_t)fn;
    *(--sp) = (uint64_t)(uintptr_t)&bfiber_asm_trampoline;
    *(--sp) = 0u; /* rbp */
    *(--sp) = 0u; /* rbx */
    *(--sp) = 0u; /* r12 */
    *(--sp) = 0u; /* r13 */
    *(--sp) = 0u; /* r14 */
    *(--sp) = 0u; /* r15 */
    return (bfiber_ctx_t)sp;
}

BFIBER_INTERNAL BFIBER_NO_SANITIZE bfiber_transfer_t bfiber_ctx_jump(bfiber_ctx_t target, void *data) {
    return bfiber_asm_jump(target, data);
}
/* --- End bfiber_ctx.c --- */

/* --- Begin bfiber_sched.c --- */
/*
 * bfiber_sched.c - Cooperative M:1 fiber scheduler, O(log N) indexed timer min-heap,
 * `bfiber_self`, `bfiber_yield`, `bfiber_sleep_ns` / `bfiber_sleep_ms`, & `bfiber_join`
 */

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
/* --- End bfiber_sched.c --- */

/* --- Begin bfiber_sync.c --- */
/*
 * bfiber_sync.c - Fiber-aware cooperative synchronization primitives:
 *   `bfiber_mutex_t`, `bfiber_cond_t`, `bfiber_barrier_t`, & `bfiber_channel_t`
 */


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
/* --- End bfiber_sync.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BFIBER_IMPLEMENTATION_INCLUDED */
#endif /* BFIBER_IMPLEMENTATION */
