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
