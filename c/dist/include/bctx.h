/*
 * single_header/bctx.h - Single-Header Pure C11 Boost.Context Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BCTX_IMPLEMENTATION
 *       #include "bctx.h"
 *     In all other files:
 *       #include "bctx.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BCTX_HEADER_ONLY
 *       #include "bctx.h"
 */
#ifdef BCTX_HEADER_ONLY
#  ifndef BCTX_STATIC
#    define BCTX_STATIC
#  endif
#  ifndef BCTX_IMPLEMENTATION
#    define BCTX_IMPLEMENTATION
#  endif
#endif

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

#ifdef BCTX_IMPLEMENTATION
#ifndef BCTX_IMPLEMENTATION_INCLUDED
#define BCTX_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BCTX_AMALGAMATED 1

/* --- Begin bctx_internal.h --- */
/*
 * bctx_internal.h - Internal allocator, ASan fiber hooks, & x86-64 helpers for Boost.Context C port
 */

#ifndef BCTX_INTERNAL_H_INCLUDED
#define BCTX_INTERNAL_H_INCLUDED

#include <stdlib.h>
#include <string.h>

#if !defined(__x86_64__) && !defined(_M_X64)
#  error "bctx currently requires x86-64 System V ABI"
#endif

#ifndef BCTX_INTERNAL
#  if defined(BCTX_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BCTX_INTERNAL static __attribute__((unused))
#    else
#      define BCTX_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BCTX_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BCTX_INTERNAL
#  endif
#endif

/* -------------------------------------------------------------------------
 * AddressSanitizer Fiber-Switch & Unpoison Hooks
 * ------------------------------------------------------------------------- */
#if defined(__SANITIZE_ADDRESS__)
#  define BCTX_HAS_ASAN 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define BCTX_HAS_ASAN 1
#  endif
#endif

#ifdef BCTX_HAS_ASAN
#  define BCTX_NO_SANITIZE __attribute__((no_sanitize_address))
void __sanitizer_start_switch_fiber(void **fake_stack_save, const void *bottom, size_t size);
void __sanitizer_finish_switch_fiber(void *fake_stack_save, const void **bottom_old, size_t *size_old);
void __asan_unpoison_memory_region(void const volatile *addr, size_t size);
#else
#  define BCTX_NO_SANITIZE
#endif

#define BCTX_DEFAULT_ALIGN 16u
#define BCTX_RAW_MIN_FRAME 128u

static inline bctx_alloc_t *bctx_resolve_alloc(bctx_alloc_t *a) {
    return a ? a : bctx_default_alloc();
}

static inline void *bctx_mem_alloc(bctx_alloc_t *a, size_t bytes, size_t align) {
    if (bytes == 0) bytes = 1u;
    if (align < BCTX_DEFAULT_ALIGN) align = BCTX_DEFAULT_ALIGN;
    return a->alloc_fn(bytes, align, a->ctx);
}

static inline void bctx_mem_free(bctx_alloc_t *a, void *ptr, size_t bytes, size_t align) {
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    if (align < BCTX_DEFAULT_ALIGN) align = BCTX_DEFAULT_ALIGN;
    a->free_fn(ptr, bytes, align, a->ctx);
}

static inline void bctx_asan_unpoison(const void *addr, size_t size) {
#ifdef BCTX_HAS_ASAN
    if (addr && size > 0) {
        __asan_unpoison_memory_region(addr, size);
    }
#else
    (void)addr;
    (void)size;
#endif
}

static inline void bctx_asan_start_switch(void **fake_save, const void *bottom, size_t size) {
#ifdef BCTX_HAS_ASAN
    __sanitizer_start_switch_fiber(fake_save, bottom, size);
#else
    (void)fake_save;
    (void)bottom;
    (void)size;
#endif
}

static inline void bctx_asan_finish_switch(void *fake_restore, const void **old_bottom, size_t *old_size) {
#ifdef BCTX_HAS_ASAN
    __sanitizer_finish_switch_fiber(fake_restore, old_bottom, old_size);
#else
    (void)fake_restore;
    if (old_bottom) *old_bottom = NULL;
    if (old_size) *old_size = 0;
#endif
}

#endif /* BCTX_INTERNAL_H_INCLUDED */
/* --- End bctx_internal.h --- */

/* --- Begin bctx_fcontext.c --- */
/*
 * bctx_fcontext.c - x86-64 System V ABI low-level symmetric fcontext switching
 */


/* -------------------------------------------------------------------------
 * Default 16-Byte Aligned Heap Allocator (`booster_alloc_t`)
 * ------------------------------------------------------------------------- */
static void *bctx_std_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0) bytes = 1u;
    if (align < BCTX_DEFAULT_ALIGN) align = BCTX_DEFAULT_ALIGN;
    if ((align & (align - 1u)) != 0u) {
        size_t p = BCTX_DEFAULT_ALIGN;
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

static void bctx_std_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)align;
    (void)ctx;
    if (!ptr) return;
    free(((void **)ptr)[-1]);
}

static bctx_alloc_t bctx_g_default_alloc = {
    bctx_std_alloc_fn,
    bctx_std_free_fn,
    NULL
};

BCTX_API bctx_alloc_t *bctx_default_alloc(void) {
    return &bctx_g_default_alloc;
}

BCTX_API const char *bctx_err_str(bctx_err_t err) {
    switch (err) {
        case BCTX_OK:                  return "ok";
        case BCTX_ERR_INVALID_ARG:     return "invalid argument";
        case BCTX_ERR_OOM:             return "out of memory";
        case BCTX_ERR_STACK_TOO_SMALL: return "stack size too small";
        case BCTX_ERR_ALREADY_DONE:    return "context/coroutine already completed";
        case BCTX_ERR_ACTIVE:          return "context/coroutine currently active";
        default:                       return "unknown bctx error";
    }
}

/* -------------------------------------------------------------------------
 * x86-64 System V ABI Naked Inline-Assembly Context Primitives
 *
 * Frame layout at saved `bctx_t` (`%rsp`, 8 mod 16):
 *   0(%rsp)  : r15
 *   8(%rsp)  : r14
 *   16(%rsp) : r13
 *   24(%rsp) : r12
 *   32(%rsp) : rbx
 *   40(%rsp) : rbp
 *   48(%rsp) : rip (return address or `&bctx_asm_trampoline`)
 *
 * For a newly initialized stack (`bctx_make`, `top % 16 == 0`):
 *   top - 8  : `&bctx_asm_exit_stub` (`(top - 8) % 16 == 8` at `fn` entry!)
 *   top - 16 : `fn` (`(top - 16) % 16 == 0` at `bctx_asm_trampoline`!)
 *   top - 24 : `&bctx_asm_trampoline`
 *   top - 72 : saved r15..rbp (zeroed, rbp = 0 terminates unwinders)
 * ------------------------------------------------------------------------- */
static BCTX_NO_SANITIZE __attribute__((naked, noinline, unused))
void bctx_asm_exit_stub(void) {
    __asm__ __volatile__ (
        "andq $-16, %rsp\n\t"
        "call abort@PLT\n\t"
        "hlt\n\t"
    );
}

static BCTX_NO_SANITIZE __attribute__((naked, noinline, unused))
void bctx_asm_trampoline(void) {
    __asm__ __volatile__ (
        "popq %r8\n\t"
        "movq %rax, %rdi\n\t"
        "movq %rdx, %rsi\n\t"
        "jmp  *%r8\n\t"
    );
}

static BCTX_NO_SANITIZE __attribute__((naked, noinline, unused))
bctx_transfer_t bctx_asm_jump(
    __attribute__((unused)) bctx_t target,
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

static BCTX_NO_SANITIZE __attribute__((naked, noinline, unused))
bctx_transfer_t bctx_asm_ontop(
    __attribute__((unused)) bctx_t target,
    __attribute__((unused)) void *data,
    __attribute__((unused)) bctx_ontop_fn_t ontop_fn) {
    __asm__ __volatile__ (
        "pushq %rbp\n\t"
        "pushq %rbx\n\t"
        "pushq %r12\n\t"
        "pushq %r13\n\t"
        "pushq %r14\n\t"
        "pushq %r15\n\t"
        "movq  %rsp, %rax\n\t"
        "movq  %rdi, %rsp\n\t"
        "popq  %r15\n\t"
        "popq  %r14\n\t"
        "popq  %r13\n\t"
        "popq  %r12\n\t"
        "popq  %rbx\n\t"
        "popq  %rbp\n\t"
        "subq  $8, %rsp\n\t"
        "movq  %rax, %rdi\n\t"
        "call  *%rdx\n\t"
        "addq  $8, %rsp\n\t"
        "ret\n\t"
    );
}

BCTX_API bctx_t bctx_make(void *stack_base, size_t stack_size, bctx_fn_t fn) {
    if (!stack_base || !fn || stack_size < BCTX_RAW_MIN_FRAME) {
        return NULL;
    }
    uintptr_t bottom = (uintptr_t)stack_base;
    uintptr_t top = (bottom + stack_size) & ~(uintptr_t)15u;
    if (top < bottom || (top - bottom) < 72u) {
        return NULL;
    }
    uint64_t *sp = (uint64_t *)top;
    *(--sp) = (uint64_t)(uintptr_t)&bctx_asm_exit_stub;
    *(--sp) = (uint64_t)(uintptr_t)fn;
    *(--sp) = (uint64_t)(uintptr_t)&bctx_asm_trampoline;
    *(--sp) = 0u; /* rbp */
    *(--sp) = 0u; /* rbx */
    *(--sp) = 0u; /* r12 */
    *(--sp) = 0u; /* r13 */
    *(--sp) = 0u; /* r14 */
    *(--sp) = 0u; /* r15 */
    return (bctx_t)sp;
}

BCTX_API BCTX_NO_SANITIZE bctx_transfer_t bctx_jump(bctx_t target, void *data) {
    return bctx_asm_jump(target, data);
}

BCTX_API BCTX_NO_SANITIZE bctx_transfer_t bctx_ontop(
    bctx_t          target,
    void           *data,
    bctx_ontop_fn_t ontop_fn) {
    if (!ontop_fn) {
        return bctx_asm_jump(target, data);
    }
    return bctx_asm_ontop(target, data, ontop_fn);
}
/* --- End bctx_fcontext.c --- */

/* --- Begin bctx_stack.c --- */
/*
 * bctx_stack.c - Fixed-size & guard-page protected stack allocators
 */

#include <sys/mman.h>
#include <unistd.h>

#ifndef BCTX_MAP_ANON_FLAG
#  if defined(MAP_ANONYMOUS)
#    define BCTX_MAP_ANON_FLAG MAP_ANONYMOUS
#  elif defined(MAP_ANON)
#    define BCTX_MAP_ANON_FLAG MAP_ANON
#  else
#    define BCTX_MAP_ANON_FLAG 0x20
#  endif
#endif

BCTX_API size_t bctx_page_size(void) {
    long pg = sysconf(_SC_PAGESIZE);
    return (pg > 0) ? (size_t)pg : 4096u;
}

BCTX_API size_t bctx_min_stack_size(void) {
    size_t pg = bctx_page_size();
    size_t min_sz = 16384u;
    return (pg * 2u > min_sz) ? (pg * 2u) : min_sz;
}

BCTX_API size_t bctx_default_stack_size(void) {
    size_t min_sz = bctx_min_stack_size();
    size_t def_sz = 65536u;
    return (def_sz > min_sz) ? def_sz : min_sz;
}

static size_t bctx_round_up(size_t val, size_t multiple) {
    if (multiple == 0u) return val;
    size_t rem = val % multiple;
    if (rem == 0u) return val;
    if (val > SIZE_MAX - (multiple - rem)) return 0u;
    return val + (multiple - rem);
}

BCTX_API bctx_err_t bctx_stack_alloc(
    bctx_stack_t     *out_stack,
    size_t            requested_size,
    bctx_stack_kind_t kind,
    bctx_alloc_t     *alloc) {
    if (!out_stack) return BCTX_ERR_INVALID_ARG;
    if (kind != BCTX_STACK_FIXEDSIZE && kind != BCTX_STACK_PROTECTED) {
        return BCTX_ERR_INVALID_ARG;
    }
    memset(out_stack, 0, sizeof(*out_stack));

    size_t sz = (requested_size == 0u) ? bctx_default_stack_size() : requested_size;
    size_t min_sz = bctx_min_stack_size();
    if (sz < min_sz) {
        return BCTX_ERR_STACK_TOO_SMALL;
    }

    if (kind == BCTX_STACK_FIXEDSIZE) {
        bctx_alloc_t *a = bctx_resolve_alloc(alloc);
        size_t aligned_sz = bctx_round_up(sz, BCTX_DEFAULT_ALIGN);
        if (aligned_sz == 0u) return BCTX_ERR_OOM;
        void *mem = bctx_mem_alloc(a, aligned_sz, BCTX_DEFAULT_ALIGN);
        if (!mem) return BCTX_ERR_OOM;
        bctx_asan_unpoison(mem, aligned_sz);
        out_stack->base        = mem;
        out_stack->size        = aligned_sz;
        out_stack->raw_mapping = mem;
        out_stack->raw_size    = aligned_sz;
        out_stack->kind        = BCTX_STACK_FIXEDSIZE;
        out_stack->alloc       = a;
        return BCTX_OK;
    }

    /* `BCTX_STACK_PROTECTED` (`protected_fixedsize_stack`):
     * Downward-growing stack on x86-64: place a 1-page `PROT_NONE` guard at
     * the bottom `[raw, raw + page)` and usable stack `[raw + page, raw + page + usable)`.
     */
    size_t page = bctx_page_size();
    size_t usable = bctx_round_up(sz, page);
    if (usable == 0u || usable > SIZE_MAX - page) {
        return BCTX_ERR_OOM;
    }
    size_t total = usable + page;
    void *raw = mmap(
        NULL,
        total,
        PROT_READ | PROT_WRITE,
        MAP_PRIVATE | BCTX_MAP_ANON_FLAG,
        -1,
        0);
    if (raw == MAP_FAILED) {
        return BCTX_ERR_OOM;
    }
    if (mprotect(raw, page, PROT_NONE) != 0) {
        munmap(raw, total);
        return BCTX_ERR_OOM;
    }
    void *usable_base = (void *)((uint8_t *)raw + page);
    bctx_asan_unpoison(usable_base, usable);

    out_stack->base        = usable_base;
    out_stack->size        = usable;
    out_stack->raw_mapping = raw;
    out_stack->raw_size    = total;
    out_stack->kind        = BCTX_STACK_PROTECTED;
    out_stack->alloc       = NULL;
    return BCTX_OK;
}

BCTX_API void bctx_stack_free(bctx_stack_t *stack) {
    if (!stack || !stack->raw_mapping) return;
    bctx_asan_unpoison(stack->base, stack->size);
    if (stack->kind == BCTX_STACK_PROTECTED) {
        munmap(stack->raw_mapping, stack->raw_size);
    } else {
        bctx_alloc_t *a = bctx_resolve_alloc(stack->alloc);
        bctx_mem_free(a, stack->raw_mapping, stack->raw_size, BCTX_DEFAULT_ALIGN);
    }
    memset(stack, 0, sizeof(*stack));
}
/* --- End bctx_stack.c --- */

/* --- Begin bctx_coro.c --- */
/*
 * bctx_coro.c - High-level continuations (`bctx_fiber_t`) & coroutines (`bctx_coro_t`)
 */


/* =========================================================================
 * 3A. High-Level Continuation (`bctx_fiber_t` = `boost::context::fiber`)
 * ========================================================================= */
struct bctx_fiber_caller {
    bctx_t      ctx;
    void       *asan_fake_stack;
    const void *asan_bottom;
    size_t      asan_size;
    bool        has_asan_bounds;
};

typedef struct bctx_fiber_pkt {
    bctx_fiber_t         *target;
    bctx_fiber_t         *from_fiber; /* NULL when resumed from external caller */
    bctx_fiber_caller_t  *caller;
    bctx_fiber_ontop_fn_t ontop_fn;
    void                 *data;
    bool                  asan_done;
} bctx_fiber_pkt_t;

static void bctx_fiber_complete_arrival(bctx_fiber_t *self, bctx_transfer_t t) {
    bctx_fiber_pkt_t *pkt = (bctx_fiber_pkt_t *)t.data;
    if (!pkt->asan_done) {
        const void *old_b = NULL;
        size_t old_s = 0u;
        bctx_asan_finish_switch(self->asan_fake_stack, &old_b, &old_s);
        if (pkt->caller && !pkt->caller->has_asan_bounds) {
            pkt->caller->asan_bottom     = old_b;
            pkt->caller->asan_size       = old_s;
            pkt->caller->has_asan_bounds = true;
        }
    }
    self->caller = pkt->caller;
    if (pkt->from_fiber) {
        pkt->from_fiber->ctx    = t.prev_ctx;
        pkt->from_fiber->active = false;
    } else if (pkt->caller) {
        pkt->caller->ctx = t.prev_ctx;
    }
    self->active  = true;
    self->started = true;
}

static void bctx_fiber_entry(bctx_transfer_t t) {
    bctx_fiber_pkt_t *pkt = (bctx_fiber_pkt_t *)t.data;
    bctx_fiber_t *self = pkt->target;
    bctx_fiber_complete_arrival(self, t);

    void *first_data = pkt->data;
    void *final_data = self->fn(self, first_data);

    self->done   = true;
    self->active = false;

    bctx_fiber_pkt_t ret_pkt;
    memset(&ret_pkt, 0, sizeof(ret_pkt));
    ret_pkt.from_fiber = self;
    ret_pkt.caller     = self->caller;
    ret_pkt.data       = final_data;

    bctx_asan_start_switch(NULL, self->caller->asan_bottom, self->caller->asan_size);
    bctx_jump(self->caller->ctx, &ret_pkt);
}

static bctx_transfer_t bctx_fiber_ontop_trampoline(bctx_transfer_t t) {
    bctx_fiber_pkt_t *pkt = (bctx_fiber_pkt_t *)t.data;
    bctx_fiber_t *self = pkt->target;

    const void *old_b = NULL;
    size_t old_s = 0u;
    bctx_asan_finish_switch(self->asan_fake_stack, &old_b, &old_s);
    if (pkt->caller && !pkt->caller->has_asan_bounds) {
        pkt->caller->asan_bottom     = old_b;
        pkt->caller->asan_size       = old_s;
        pkt->caller->has_asan_bounds = true;
    }
    pkt->asan_done = true;

    self->caller = pkt->caller;
    if (pkt->from_fiber) {
        pkt->from_fiber->ctx    = t.prev_ctx;
        pkt->from_fiber->active = false;
    } else if (pkt->caller) {
        pkt->caller->ctx = t.prev_ctx;
    }
    self->active = true;

    if (pkt->ontop_fn) {
        pkt->data = pkt->ontop_fn(self, pkt->data);
    }
    return t;
}

BCTX_API bctx_err_t bctx_fiber_init(
    bctx_fiber_t     *fiber,
    bctx_fiber_fn_t   fn,
    size_t            stack_size,
    bctx_stack_kind_t stack_kind,
    bctx_alloc_t     *alloc) {
    if (!fiber || !fn) return BCTX_ERR_INVALID_ARG;
    memset(fiber, 0, sizeof(*fiber));

    bctx_err_t err = bctx_stack_alloc(&fiber->stack, stack_size, stack_kind, alloc);
    if (err != BCTX_OK) return err;

    fiber->fn  = fn;
    fiber->ctx = bctx_make(fiber->stack.base, fiber->stack.size, bctx_fiber_entry);
    if (!fiber->ctx) {
        bctx_stack_free(&fiber->stack);
        return BCTX_ERR_STACK_TOO_SMALL;
    }
    return BCTX_OK;
}

BCTX_API void bctx_fiber_destroy(bctx_fiber_t *fiber) {
    if (!fiber) return;
#ifdef BCTX_HAS_ASAN
    if (fiber->started && !fiber->done && !fiber->active && fiber->ctx && fiber->asan_fake_stack) {
        /* Reclaim abandoned fiber's ASan fake stack before freeing stack memory */
        void *caller_fake = NULL;
        const void *old_b = NULL;
        size_t old_s = 0u;
        bctx_asan_start_switch(&caller_fake, fiber->stack.base, fiber->stack.size);
        bctx_asan_finish_switch(fiber->asan_fake_stack, &old_b, &old_s);
        bctx_asan_start_switch(NULL, old_b, old_s);
        bctx_asan_finish_switch(caller_fake, &old_b, &old_s);
        fiber->asan_fake_stack = NULL;
    }
#endif
    bctx_stack_free(&fiber->stack);
    memset(fiber, 0, sizeof(*fiber));
}

BCTX_API bool bctx_fiber_is_done(const bctx_fiber_t *fiber) {
    return fiber ? fiber->done : true;
}

BCTX_API bctx_err_t bctx_fiber_resume_with(
    bctx_fiber_t         *fiber,
    void                 *data,
    bctx_fiber_ontop_fn_t ontop_fn,
    void                **out_data) {
    if (!fiber) return BCTX_ERR_INVALID_ARG;
    if (fiber->done) return BCTX_ERR_ALREADY_DONE;
    if (!fiber->ctx) return BCTX_ERR_INVALID_ARG;
    if (fiber->active) return BCTX_ERR_ACTIVE;

    bctx_fiber_caller_t caller_rec;
    memset(&caller_rec, 0, sizeof(caller_rec));

    bctx_fiber_pkt_t pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.target     = fiber;
    pkt.from_fiber = NULL;
    pkt.caller     = &caller_rec;
    pkt.ontop_fn   = ontop_fn;
    pkt.data       = data;

    bctx_asan_start_switch(&caller_rec.asan_fake_stack, fiber->stack.base, fiber->stack.size);
    bctx_transfer_t ret;
    if (ontop_fn) {
        ret = bctx_ontop(fiber->ctx, &pkt, bctx_fiber_ontop_trampoline);
    } else {
        ret = bctx_jump(fiber->ctx, &pkt);
    }
    const void *old_b = NULL;
    size_t old_s = 0u;
    bctx_asan_finish_switch(caller_rec.asan_fake_stack, &old_b, &old_s);

    bctx_fiber_pkt_t *ret_pkt = (bctx_fiber_pkt_t *)ret.data;
    if (ret_pkt && ret_pkt->from_fiber) {
        bctx_fiber_t *last = ret_pkt->from_fiber;
        last->ctx    = last->done ? NULL : ret.prev_ctx;
        last->active = false;
    }
    if (out_data) {
        *out_data = ret_pkt ? ret_pkt->data : NULL;
    }
    return BCTX_OK;
}

BCTX_API bctx_err_t bctx_fiber_resume(
    bctx_fiber_t *fiber,
    void         *data,
    void        **out_data) {
    return bctx_fiber_resume_with(fiber, data, NULL, out_data);
}

BCTX_API void *bctx_fiber_suspend(bctx_fiber_t *self, void *yield_data) {
    if (!self || !self->caller) return NULL;
    bctx_fiber_pkt_t ret_pkt;
    memset(&ret_pkt, 0, sizeof(ret_pkt));
    ret_pkt.from_fiber = self;
    ret_pkt.caller     = self->caller;
    ret_pkt.data       = yield_data;

    self->active = false;
    bctx_asan_start_switch(
        &self->asan_fake_stack,
        self->caller->asan_bottom,
        self->caller->asan_size);
    bctx_transfer_t t = bctx_jump(self->caller->ctx, &ret_pkt);
    bctx_fiber_complete_arrival(self, t);
    return ((bctx_fiber_pkt_t *)t.data)->data;
}

BCTX_API void *bctx_fiber_transfer(bctx_fiber_t *from, bctx_fiber_t *to, void *data) {
    if (!from || !to || to->done || to->active) return NULL;
    if (from == to) return data;

    bctx_fiber_pkt_t pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.target     = to;
    pkt.from_fiber = from;
    pkt.caller     = from->caller;
    pkt.data       = data;

    bctx_asan_start_switch(&from->asan_fake_stack, to->stack.base, to->stack.size);
    bctx_transfer_t t = bctx_jump(to->ctx, &pkt);
    bctx_fiber_complete_arrival(from, t);
    return ((bctx_fiber_pkt_t *)t.data)->data;
}

/* =========================================================================
 * 3B. Structured Coroutine / Generator (`bctx_coro_t`)
 * ========================================================================= */
struct bctx_coro {
    bctx_t         ctx;
    bctx_t         caller_ctx;
    bctx_stack_t   stack;
    bctx_coro_fn_t fn;
    bctx_alloc_t  *alloc;
    void          *transfer_val;
    bool           done;
    bool           active;
    bctx_err_t     last_err;
    void          *asan_fake_stack;
    const void    *caller_asan_bottom;
    size_t         caller_asan_size;
};

static void bctx_coro_entry(bctx_transfer_t t) {
    bctx_coro_t *coro = (bctx_coro_t *)t.data;
    coro->caller_ctx = t.prev_ctx;
    bctx_asan_finish_switch(
        coro->asan_fake_stack,
        &coro->caller_asan_bottom,
        &coro->caller_asan_size);

    void *initial_arg = coro->transfer_val;
    void *final_ret   = coro->fn(coro, initial_arg);

    coro->transfer_val = final_ret;
    coro->done         = true;
    coro->active       = false;

    bctx_asan_start_switch(NULL, coro->caller_asan_bottom, coro->caller_asan_size);
    bctx_jump(coro->caller_ctx, coro);
}

BCTX_API bctx_coro_t *bctx_coro_create(
    bctx_coro_fn_t    fn,
    size_t            stack_size,
    bctx_stack_kind_t stack_kind,
    bctx_alloc_t     *alloc) {
    if (!fn) return NULL;
    bctx_alloc_t *a = bctx_resolve_alloc(alloc);
    bctx_coro_t *coro = (bctx_coro_t *)bctx_mem_alloc(a, sizeof(bctx_coro_t), BCTX_DEFAULT_ALIGN);
    if (!coro) return NULL;
    memset(coro, 0, sizeof(*coro));
    coro->fn       = fn;
    coro->alloc    = a;
    coro->last_err = BCTX_OK;

    bctx_err_t err = bctx_stack_alloc(&coro->stack, stack_size, stack_kind, a);
    if (err != BCTX_OK) {
        bctx_mem_free(a, coro, sizeof(bctx_coro_t), BCTX_DEFAULT_ALIGN);
        return NULL;
    }
    coro->ctx = bctx_make(coro->stack.base, coro->stack.size, bctx_coro_entry);
    if (!coro->ctx) {
        bctx_stack_free(&coro->stack);
        bctx_mem_free(a, coro, sizeof(bctx_coro_t), BCTX_DEFAULT_ALIGN);
        return NULL;
    }
    return coro;
}

BCTX_API bctx_coro_t *bctx_coro_create_default(bctx_coro_fn_t fn) {
    return bctx_coro_create(fn, 0u, BCTX_STACK_FIXEDSIZE, NULL);
}

BCTX_API void *bctx_coro_resume(bctx_coro_t *coro, void *arg) {
    if (!coro) return NULL;
    if (coro->done) {
        coro->last_err = BCTX_ERR_ALREADY_DONE;
        return NULL;
    }
    if (coro->active) {
        coro->last_err = BCTX_ERR_ACTIVE;
        return NULL;
    }
    coro->last_err     = BCTX_OK;
    coro->active       = true;
    coro->transfer_val = arg;

    void *caller_fake = NULL;
    bctx_asan_start_switch(&caller_fake, coro->stack.base, coro->stack.size);
    bctx_transfer_t t = bctx_jump(coro->ctx, coro);
    const void *old_b = NULL;
    size_t old_s = 0u;
    bctx_asan_finish_switch(caller_fake, &old_b, &old_s);

    coro->ctx    = coro->done ? NULL : t.prev_ctx;
    coro->active = false;
    return coro->transfer_val;
}

BCTX_API void *bctx_coro_yield(bctx_coro_t *coro, void *val) {
    if (!coro || !coro->active) return NULL;
    coro->transfer_val = val;

    bctx_asan_start_switch(
        &coro->asan_fake_stack,
        coro->caller_asan_bottom,
        coro->caller_asan_size);
    bctx_transfer_t t = bctx_jump(coro->caller_ctx, coro);
    coro->caller_ctx = t.prev_ctx;
    bctx_asan_finish_switch(
        coro->asan_fake_stack,
        &coro->caller_asan_bottom,
        &coro->caller_asan_size);

    return coro->transfer_val;
}

BCTX_API bool bctx_coro_is_done(const bctx_coro_t *coro) {
    return coro ? coro->done : true;
}

BCTX_API bctx_err_t bctx_coro_last_error(const bctx_coro_t *coro) {
    return coro ? coro->last_err : BCTX_ERR_INVALID_ARG;
}

BCTX_API void bctx_coro_destroy(bctx_coro_t *coro) {
    if (!coro) return;
#ifdef BCTX_HAS_ASAN
    if (!coro->done && !coro->active && coro->ctx && coro->asan_fake_stack) {
        void *caller_fake = NULL;
        const void *old_b = NULL;
        size_t old_s = 0u;
        bctx_asan_start_switch(&caller_fake, coro->stack.base, coro->stack.size);
        bctx_asan_finish_switch(coro->asan_fake_stack, &old_b, &old_s);
        bctx_asan_start_switch(NULL, old_b, old_s);
        bctx_asan_finish_switch(caller_fake, &old_b, &old_s);
        coro->asan_fake_stack = NULL;
    }
#endif
    bctx_alloc_t *a = coro->alloc;
    bctx_stack_free(&coro->stack);
    bctx_mem_free(a, coro, sizeof(bctx_coro_t), BCTX_DEFAULT_ALIGN);
}
/* --- End bctx_coro.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BCTX_IMPLEMENTATION_INCLUDED */
#endif /* BCTX_IMPLEMENTATION */
