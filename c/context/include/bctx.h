/*
 * bctx.h - Pure C11 (+ x86-64 System V ABI / POSIX) Port of Boost.Context
 *
 * Zero-dependency implementation providing:
 *   1. Low-Level Symmetric `fcontext` Switching (`bctx_t`, `bctx_transfer_t`):
 *      - `bctx_make(stack_base, stack_size, fn)`: initializes a 16-byte-aligned
 *        x86-64 System V ABI execution context frame.
 *      - `bctx_jump(target, data)`: symmetric ~10 ns register-only context
 *        switch saving/restoring callee-saved registers (`rbp`, `rbx`, `r12-r15`).
 *      - `bctx_ontop(target, data, ontop_fn)`: Boost.Context `ontop_fcontext`,
 *        executing `ontop_fn` on top of `target`'s stack upon resumption.
 *   2. Stack Allocators (`bctx_stack_t`):
 *      - `BCTX_STACK_FIXEDSIZE`: `fixedsize_stack` backed by `booster_alloc_t`
 *        (plugs directly into `c/container` PMR arenas or default heap).
 *      - `BCTX_STACK_PROTECTED`: `protected_fixedsize_stack` backed by `mmap`
 *        with an `mprotect(..., PROT_NONE)` guard page at the stack bottom.
 *   3. High-Level Continuations & Coroutines:
 *      - `bctx_fiber_t` (`boost::context::fiber` / `continuation`): symmetric
 *        continuations supporting caller `resume`, `resume_with` (`ontop`),
 *        `suspend`, and direct fiber-to-fiber `transfer`.
 *      - `bctx_coro_t` (`boost::coroutines2` / structured generator):
 *        `bctx_coro_create`, `bctx_coro_resume`, `bctx_coro_yield`,
 *        `bctx_coro_is_done`, and `bctx_coro_destroy`.
 */

#ifndef BCTX_H_INCLUDED
#define BCTX_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BCTX_API
#  if defined(BCTX_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BCTX_API static __attribute__((unused))
#    else
#      define BCTX_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BCTX_SHARED_BUILD)
#      define BCTX_API __declspec(dllexport)
#    elif defined(BCTX_SHARED)
#      define BCTX_API __declspec(dllimport)
#    else
#      define BCTX_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BCTX_API __attribute__((visibility("default")))
#  else
#    define BCTX_API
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

typedef booster_alloc_t bctx_alloc_t;

BCTX_API bctx_alloc_t *bctx_default_alloc(void);

/* -------------------------------------------------------------------------
 * Error Codes
 * ------------------------------------------------------------------------- */
typedef enum bctx_err {
    BCTX_OK = 0,
    BCTX_ERR_INVALID_ARG,
    BCTX_ERR_OOM,
    BCTX_ERR_STACK_TOO_SMALL,
    BCTX_ERR_ALREADY_DONE,
    BCTX_ERR_ACTIVE
} bctx_err_t;

BCTX_API const char *bctx_err_str(bctx_err_t err);

/* =========================================================================
 * 1. Low-Level `fcontext` Symmetric Context Switching (`Boost.Context`)
 * ========================================================================= */
typedef void *bctx_t;

typedef struct bctx_transfer {
    bctx_t prev_ctx;
    void  *data;
} bctx_transfer_t;

typedef void            (*bctx_fn_t)(bctx_transfer_t transfer);
typedef bctx_transfer_t (*bctx_ontop_fn_t)(bctx_transfer_t transfer);

/*
 * `bctx_make`:
 *   Initializes a 16-byte-aligned x86-64 System V ABI context frame at the top
 *   of `[stack_base, (uint8_t *)stack_base + stack_size)` so jumping to the
 *   returned `bctx_t` invokes `fn(transfer)`. Returns `NULL` on invalid args.
 */
BCTX_API bctx_t bctx_make(void *stack_base, size_t stack_size, bctx_fn_t fn);

/*
 * `bctx_jump`:
 *   Suspends the calling execution context and switches symmetrically to
 *   `target`, passing `{ caller_ctx, data }`. When this context is later
 *   resumed, returns `{ resumer_ctx, resumer_data }`.
 */
BCTX_API bctx_transfer_t bctx_jump(bctx_t target, void *data);

/*
 * `bctx_ontop`:
 *   Boost.Context `ontop_fcontext` — suspends the calling context, switches onto
 *   `target`'s stack, restores `target`'s callee-saved registers, and invokes
 *   `ontop_fn({ caller_ctx, data })` on top of `target`'s stack before
 *   delivering `ontop_fn`'s returned `bctx_transfer_t` to `target`.
 */
BCTX_API bctx_transfer_t bctx_ontop(bctx_t target, void *data, bctx_ontop_fn_t ontop_fn);

/* =========================================================================
 * 2. Stack Allocators (`fixedsize_stack` & `protected_fixedsize_stack`)
 * ========================================================================= */
typedef enum bctx_stack_kind {
    BCTX_STACK_FIXEDSIZE = 0, /* Allocator / heap backed stack               */
    BCTX_STACK_PROTECTED = 1  /* `mmap` stack with bottom `PROT_NONE` guard  */
} bctx_stack_kind_t;

typedef struct bctx_stack {
    void             *base;        /* Lowest usable stack address             */
    size_t            size;        /* Usable stack byte count                 */
    void             *raw_mapping; /* Internal full allocation / mmap base    */
    size_t            raw_size;    /* Internal full allocation / mmap length  */
    bctx_stack_kind_t kind;
    bctx_alloc_t     *alloc;
} bctx_stack_t;

BCTX_API size_t     bctx_page_size(void);
BCTX_API size_t     bctx_min_stack_size(void);
BCTX_API size_t     bctx_default_stack_size(void);

BCTX_API bctx_err_t bctx_stack_alloc(
    bctx_stack_t     *out_stack,
    size_t            requested_size, /* 0 => `bctx_default_stack_size()` */
    bctx_stack_kind_t kind,
    bctx_alloc_t     *alloc);         /* NULL => `bctx_default_alloc()`   */

BCTX_API void       bctx_stack_free(bctx_stack_t *stack);

/* =========================================================================
 * 3A. High-Level Continuation (`bctx_fiber_t` = `boost::context::fiber`)
 * ========================================================================= */
typedef struct bctx_fiber        bctx_fiber_t;
typedef struct bctx_fiber_caller bctx_fiber_caller_t;

typedef void *(*bctx_fiber_fn_t)(bctx_fiber_t *self, void *first_data);
typedef void *(*bctx_fiber_ontop_fn_t)(bctx_fiber_t *target, void *data);

struct bctx_fiber {
    bctx_t               ctx;
    bctx_stack_t         stack;
    bctx_fiber_fn_t      fn;
    bctx_fiber_caller_t *caller;
    bool                 started;
    bool                 done;
    bool                 active;
    void                *asan_fake_stack;
};

BCTX_API bctx_err_t bctx_fiber_init(
    bctx_fiber_t     *fiber,
    bctx_fiber_fn_t   fn,
    size_t            stack_size,
    bctx_stack_kind_t stack_kind,
    bctx_alloc_t     *alloc);

BCTX_API void       bctx_fiber_destroy(bctx_fiber_t *fiber);
BCTX_API bool       bctx_fiber_is_done(const bctx_fiber_t *fiber);

/* Resume `fiber` from an external caller; writes yielded/final value to `*out_data` */
BCTX_API bctx_err_t bctx_fiber_resume(
    bctx_fiber_t *fiber,
    void         *data,
    void        **out_data);

/* Resume `fiber` and execute `ontop_fn` on top of `fiber`'s stack before continuing */
BCTX_API bctx_err_t bctx_fiber_resume_with(
    bctx_fiber_t         *fiber,
    void                 *data,
    bctx_fiber_ontop_fn_t ontop_fn,
    void                **out_data);

/* Inside `fiber`: suspend back to the external caller of `bctx_fiber_resume[_with]` */
BCTX_API void      *bctx_fiber_suspend(bctx_fiber_t *self, void *yield_data);

/* Inside `from`: symmetric 1-hop transfer directly to sibling `to` without bouncing to caller */
BCTX_API void      *bctx_fiber_transfer(bctx_fiber_t *from, bctx_fiber_t *to, void *data);

/* =========================================================================
 * 3B. Structured Coroutine / Generator (`bctx_coro_t`)
 * ========================================================================= */
typedef struct bctx_coro bctx_coro_t;

typedef void *(*bctx_coro_fn_t)(bctx_coro_t *coro, void *arg);

BCTX_API bctx_coro_t *bctx_coro_create(
    bctx_coro_fn_t    fn,
    size_t            stack_size, /* 0 => `bctx_default_stack_size()` */
    bctx_stack_kind_t stack_kind,
    bctx_alloc_t     *alloc);     /* NULL => `bctx_default_alloc()`   */

BCTX_API bctx_coro_t *bctx_coro_create_default(bctx_coro_fn_t fn);

BCTX_API void        *bctx_coro_resume(bctx_coro_t *coro, void *arg);
BCTX_API void        *bctx_coro_yield(bctx_coro_t *coro, void *val);
BCTX_API bool         bctx_coro_is_done(const bctx_coro_t *coro);
BCTX_API bctx_err_t   bctx_coro_last_error(const bctx_coro_t *coro);
BCTX_API void         bctx_coro_destroy(bctx_coro_t *coro);

#ifdef __cplusplus
}
#endif

#endif /* BCTX_H_INCLUDED */
