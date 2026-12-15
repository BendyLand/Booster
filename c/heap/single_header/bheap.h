/*
 * single_header/bheap.h - Single-Header Pure C11 Boost.Heap Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BHEAP_IMPLEMENTATION
 *       #include "bheap.h"
 *     In all other files:
 *       #include "bheap.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BHEAP_HEADER_ONLY
 *       #include "bheap.h"
 */
#ifdef BHEAP_HEADER_ONLY
#  ifndef BHEAP_STATIC
#    define BHEAP_STATIC
#  endif
#  ifndef BHEAP_IMPLEMENTATION
#    define BHEAP_IMPLEMENTATION
#  endif
#endif

/*
 * bheap.h - Pure ISO C11 Port of Boost.Heap
 *
 * Zero-dependency ISO C11 priority queue & mutable heap library sharing
 * the standalone `booster_alloc_t` callback signature:
 *   1. Comparator Convention (`bheap_cmp_fn`):
 *      - `cmp(a, b, user_ctx) < 0` means `a` has HIGHER priority than `b`
 *        (appears closer to `top()`).
 *      - Thus `<` yields a Min-Heap (Dijkstra / timers) and `>` yields a
 *        Max-Heap (`std::priority_queue` / `boost::heap` default).
 *      - Built-in min & max comparators for `int32_t`, `int64_t`, `uint64_t`,
 *        and `double` are provided out of the box.
 *   2. Mutable Pairing Heap (`bheap_pairing_t` = `boost::heap::pairing_heap`):
 *      - Node-pooled 3-pointer Sleator-Tarjan pairing heap returning stable
 *        opaque `bheap_pair_handle_t *` handles on `push`.
 *      - O(1) `top`, O(1) `push`, O(1) `merge` (melding two heaps),
 *        O(log n) amortized iterative two-pass `pop` (non-recursive!),
 *        O(1) `decrease_key` (toward `top()`), O(log n) amortized
 *        `increase_key` (away from `top()`), automatic `update`, and `erase`.
 *   3. Mutable D-ary Heap (`bheap_dary_t` = `boost::heap::d_ary_heap`):
 *      - Cache-friendly contiguous array heap with configurable arity `d >= 2`
 *        (e.g. 2, 4, 8, 16) and optional generation-checked stable handle
 *        tracking (`bheap_dary_handle_t` indirection slot table).
 *      - Supports `push`, `top`, `pop`, `decrease_key`, `increase_key`,
 *        `update`, `erase`, and `reserve`.
 */

#ifndef BHEAP_H_INCLUDED
#define BHEAP_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BHEAP_API
#  if defined(BHEAP_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BHEAP_API static __attribute__((unused))
#    else
#      define BHEAP_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BHEAP_SHARED_BUILD)
#      define BHEAP_API __declspec(dllexport)
#    elif defined(BHEAP_SHARED)
#      define BHEAP_API __declspec(dllimport)
#    else
#      define BHEAP_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BHEAP_API __attribute__((visibility("default")))
#  else
#    define BHEAP_API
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

typedef booster_alloc_t bheap_alloc_t;

BHEAP_API bheap_alloc_t *bheap_default_alloc(void);

/* -------------------------------------------------------------------------
 * Error Codes & Comparator Callback
 * ------------------------------------------------------------------------- */
typedef enum bheap_err {
    BHEAP_OK = 0,
    BHEAP_ERR_INVALID_ARG,
    BHEAP_ERR_OOM,
    BHEAP_ERR_EMPTY,
    BHEAP_ERR_INCOMPATIBLE,
    BHEAP_ERR_STALE_HANDLE,
    BHEAP_ERR_OVERFLOW
} bheap_err_t;

BHEAP_API const char *bheap_err_str(bheap_err_t err);

/*
 * `cmp(a, b, user_ctx) < 0` => `a` has higher priority than `b` (closer to `top()`).
 *   - Min-heap: return (*a < *b) ? -1 : ((*a > *b) ? 1 : 0);
 *   - Max-heap: return (*a > *b) ? -1 : ((*a < *b) ? 1 : 0);
 */
typedef int (*bheap_cmp_fn)(const void *a, const void *b, void *user_ctx);

/* Built-in convenience comparators */
BHEAP_API int bheap_cmp_i32_min(const void *a, const void *b, void *user_ctx);
BHEAP_API int bheap_cmp_i32_max(const void *a, const void *b, void *user_ctx);
BHEAP_API int bheap_cmp_i64_min(const void *a, const void *b, void *user_ctx);
BHEAP_API int bheap_cmp_i64_max(const void *a, const void *b, void *user_ctx);
BHEAP_API int bheap_cmp_u64_min(const void *a, const void *b, void *user_ctx);
BHEAP_API int bheap_cmp_u64_max(const void *a, const void *b, void *user_ctx);
BHEAP_API int bheap_cmp_f64_min(const void *a, const void *b, void *user_ctx);
BHEAP_API int bheap_cmp_f64_max(const void *a, const void *b, void *user_ctx);

/* =========================================================================
 * 1. Mutable Pairing Heap (`bheap_pairing_t` = `boost::heap::pairing_heap`)
 * ========================================================================= */
typedef struct bheap_pair_node {
    struct bheap_pair_node *child;
    struct bheap_pair_node *next;
    struct bheap_pair_node *prev;
} bheap_pair_node_t;

typedef bheap_pair_node_t bheap_pair_handle_t;

typedef struct bheap_pairing {
    bheap_pair_node_t *root;
    bheap_pair_node_t *free_list;
    size_t             size;
    size_t             elem_size;
    size_t             node_bytes;
    bheap_cmp_fn       cmp;
    void              *user_ctx;
    bheap_alloc_t     *alloc;
} bheap_pairing_t;

BHEAP_API bheap_err_t bheap_pairing_init(bheap_pairing_t *h,
                                         size_t           elem_size,
                                         bheap_cmp_fn     cmp,
                                         void            *user_ctx,
                                         bheap_alloc_t   *alloc);
BHEAP_API void        bheap_pairing_destroy(bheap_pairing_t *h);
BHEAP_API void        bheap_pairing_clear(bheap_pairing_t *h);

BHEAP_API size_t      bheap_pairing_size(const bheap_pairing_t *h);
BHEAP_API bool        bheap_pairing_empty(const bheap_pairing_t *h);
BHEAP_API const void *bheap_pairing_top(const bheap_pairing_t *h);
BHEAP_API const void *bheap_pairing_handle_value(const bheap_pairing_t     *h,
                                                 const bheap_pair_handle_t *handle);

BHEAP_API bheap_err_t bheap_pairing_push(bheap_pairing_t      *h,
                                         const void           *elem,
                                         bheap_pair_handle_t **out_handle);
BHEAP_API bheap_err_t bheap_pairing_pop(bheap_pairing_t *h, void *out_elem);

/* O(1) heap meld: merges all elements of `src` into `dst`, leaving `src` empty */
BHEAP_API bheap_err_t bheap_pairing_merge(bheap_pairing_t *dst, bheap_pairing_t *src);

/*
 * Key mutation via stable opaque `bheap_pair_handle_t *`:
 *   - `decrease_key`: fast O(1) cut-and-link when `new_elem` has higher priority
 *     (`cmp(new_elem, old_elem) <= 0`, moving toward `top()`).
 *   - `increase_key`: O(log n) amortized children-meld when `new_elem` has lower
 *     priority (`cmp(new_elem, old_elem) >= 0`, moving away from `top()`).
 *   - `update`: inspects `cmp(new_elem, old_elem)` and automatically selects up/down.
 */
BHEAP_API bheap_err_t bheap_pairing_decrease_key(bheap_pairing_t     *h,
                                                 bheap_pair_handle_t *handle,
                                                 const void          *new_elem);
BHEAP_API bheap_err_t bheap_pairing_increase_key(bheap_pairing_t     *h,
                                                 bheap_pair_handle_t *handle,
                                                 const void          *new_elem);
BHEAP_API bheap_err_t bheap_pairing_update(bheap_pairing_t     *h,
                                           bheap_pair_handle_t *handle,
                                           const void          *new_elem);
BHEAP_API bheap_err_t bheap_pairing_erase(bheap_pairing_t     *h,
                                          bheap_pair_handle_t *handle,
                                          void                *out_elem);

/* =========================================================================
 * 2. Mutable D-ary Heap (`bheap_dary_t` = `boost::heap::d_ary_heap`)
 * ========================================================================= */
typedef struct bheap_dary_slot {
    size_t   pos_or_next;
    uint64_t gen;
    bool     in_use;
} bheap_dary_slot_t;

typedef struct bheap_dary_handle {
    size_t   slot;
    uint64_t gen;
} bheap_dary_handle_t;

#define BHEAP_DARY_INVALID_SLOT SIZE_MAX

typedef struct bheap_dary {
    uint8_t           *data;
    uint8_t           *scratch;
    size_t            *heap_to_slot;
    bheap_dary_slot_t *slots;
    size_t             arity;
    size_t             elem_size;
    size_t             size;
    size_t             capacity;
    size_t             slots_cap;
    size_t             free_slot_head;
    bool               track_handles;
    bheap_cmp_fn       cmp;
    void              *user_ctx;
    bheap_alloc_t     *alloc;
} bheap_dary_t;

BHEAP_API bheap_err_t bheap_dary_init(bheap_dary_t  *h,
                                      size_t         arity,
                                      size_t         elem_size,
                                      bool           track_handles,
                                      bheap_cmp_fn   cmp,
                                      void          *user_ctx,
                                      bheap_alloc_t *alloc);
BHEAP_API void        bheap_dary_destroy(bheap_dary_t *h);
BHEAP_API void        bheap_dary_clear(bheap_dary_t *h);
BHEAP_API bheap_err_t bheap_dary_reserve(bheap_dary_t *h, size_t min_capacity);

BHEAP_API size_t      bheap_dary_size(const bheap_dary_t *h);
BHEAP_API size_t      bheap_dary_capacity(const bheap_dary_t *h);
BHEAP_API size_t      bheap_dary_arity(const bheap_dary_t *h);
BHEAP_API bool        bheap_dary_empty(const bheap_dary_t *h);
BHEAP_API const void *bheap_dary_top(const bheap_dary_t *h);

BHEAP_API bool        bheap_dary_handle_is_valid(const bheap_dary_t *h,
                                                 bheap_dary_handle_t handle);
BHEAP_API const void *bheap_dary_handle_value(const bheap_dary_t *h,
                                              bheap_dary_handle_t handle);

BHEAP_API bheap_err_t bheap_dary_push(bheap_dary_t        *h,
                                      const void          *elem,
                                      bheap_dary_handle_t *out_handle);
BHEAP_API bheap_err_t bheap_dary_pop(bheap_dary_t *h, void *out_elem);

BHEAP_API bheap_err_t bheap_dary_decrease_key(bheap_dary_t        *h,
                                              bheap_dary_handle_t  handle,
                                              const void          *new_elem);
BHEAP_API bheap_err_t bheap_dary_increase_key(bheap_dary_t        *h,
                                              bheap_dary_handle_t  handle,
                                              const void          *new_elem);
BHEAP_API bheap_err_t bheap_dary_update(bheap_dary_t        *h,
                                        bheap_dary_handle_t  handle,
                                        const void          *new_elem);
BHEAP_API bheap_err_t bheap_dary_erase(bheap_dary_t        *h,
                                       bheap_dary_handle_t  handle,
                                       void                *out_elem);

#ifdef __cplusplus
}
#endif

#endif /* BHEAP_H_INCLUDED */

#ifdef BHEAP_IMPLEMENTATION
#ifndef BHEAP_IMPLEMENTATION_INCLUDED
#define BHEAP_IMPLEMENTATION_INCLUDED

#define BHEAP_AMALGAMATED 1

/* --- Begin bheap_internal.h --- */
/*
 * bheap_internal.h - Internal alignment, overflow, and allocator helpers
 */

#ifndef BHEAP_INTERNAL_H_INCLUDED
#define BHEAP_INTERNAL_H_INCLUDED


#include <stdlib.h>
#include <string.h>

#ifndef BHEAP_INTERNAL
#  if defined(BHEAP_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BHEAP_INTERNAL static __attribute__((unused))
#    else
#      define BHEAP_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BHEAP_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BHEAP_INTERNAL
#  endif
#endif

#define BHEAP_DEFAULT_ALIGN 16u

#define BHEAP_PAIR_PAYLOAD_OFFSET \
    ((sizeof(bheap_pair_node_t) + (BHEAP_DEFAULT_ALIGN - 1u)) & ~(size_t)(BHEAP_DEFAULT_ALIGN - 1u))

static inline bheap_alloc_t *bheap_resolve_alloc(bheap_alloc_t *a) {
    return a ? a : bheap_default_alloc();
}

static inline void *bheap_mem_alloc(bheap_alloc_t *a, size_t bytes) {
    if (bytes == 0u) {
        bytes = 1u;
    }
    return a->alloc_fn(bytes, BHEAP_DEFAULT_ALIGN, a->ctx);
}

static inline void bheap_mem_free(bheap_alloc_t *a, void *ptr, size_t bytes) {
    if (!ptr) {
        return;
    }
    if (bytes == 0u) {
        bytes = 1u;
    }
    a->free_fn(ptr, bytes, BHEAP_DEFAULT_ALIGN, a->ctx);
}

static inline bool bheap_mul_overflow(size_t a, size_t b, size_t *out) {
    if (a != 0u && b > SIZE_MAX / a) {
        return true;
    }
    *out = a * b;
    return false;
}

#endif /* BHEAP_INTERNAL_H_INCLUDED */
/* --- End bheap_internal.h --- */

#ifdef __cplusplus
extern "C" {
#endif

/* --- Begin bheap_common.c --- */
/*
 * bheap_common.c - Default allocator, error strings, and built-in comparators
 */


static void *bheap_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0u) {
        bytes = 1u;
    }
    if (align <= 16u) {
        return malloc(bytes);
    }
    if ((align & (align - 1u)) != 0u) {
        size_t p = 16u;
        while (p < align) {
            p <<= 1u;
        }
        align = p;
    }
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) {
        return NULL;
    }
    uintptr_t start   = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    return (void *)aligned;
}

static void bheap_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) {
        return;
    }
    if (align <= 16u) {
        free(ptr);
    } else {
        free(((void **)ptr)[-1]);
    }
}

static bheap_alloc_t g_bheap_default_alloc = {
    bheap_default_alloc_fn,
    bheap_default_free_fn,
    NULL
};

BHEAP_API bheap_alloc_t *bheap_default_alloc(void) {
    return &g_bheap_default_alloc;
}

BHEAP_API const char *bheap_err_str(bheap_err_t err) {
    switch (err) {
        case BHEAP_OK:               return "ok";
        case BHEAP_ERR_INVALID_ARG:  return "invalid argument";
        case BHEAP_ERR_OOM:          return "out of memory";
        case BHEAP_ERR_EMPTY:        return "heap is empty";
        case BHEAP_ERR_INCOMPATIBLE: return "incompatible heaps for merge";
        case BHEAP_ERR_STALE_HANDLE: return "invalid or stale heap handle";
        case BHEAP_ERR_OVERFLOW:     return "size overflow";
        default:                     return "error";
    }
}

/* -------------------------------------------------------------------------
 * Built-in Numeric Comparators (`< 0` => higher priority / closer to `top()`)
 * ------------------------------------------------------------------------- */
BHEAP_API int bheap_cmp_i32_min(const void *a, const void *b, void *user_ctx) {
    (void)user_ctx;
    int32_t va = *(const int32_t *)a;
    int32_t vb = *(const int32_t *)b;
    return (va < vb) ? -1 : ((va > vb) ? 1 : 0);
}

BHEAP_API int bheap_cmp_i32_max(const void *a, const void *b, void *user_ctx) {
    (void)user_ctx;
    int32_t va = *(const int32_t *)a;
    int32_t vb = *(const int32_t *)b;
    return (va > vb) ? -1 : ((va < vb) ? 1 : 0);
}

BHEAP_API int bheap_cmp_i64_min(const void *a, const void *b, void *user_ctx) {
    (void)user_ctx;
    int64_t va = *(const int64_t *)a;
    int64_t vb = *(const int64_t *)b;
    return (va < vb) ? -1 : ((va > vb) ? 1 : 0);
}

BHEAP_API int bheap_cmp_i64_max(const void *a, const void *b, void *user_ctx) {
    (void)user_ctx;
    int64_t va = *(const int64_t *)a;
    int64_t vb = *(const int64_t *)b;
    return (va > vb) ? -1 : ((va < vb) ? 1 : 0);
}

BHEAP_API int bheap_cmp_u64_min(const void *a, const void *b, void *user_ctx) {
    (void)user_ctx;
    uint64_t va = *(const uint64_t *)a;
    uint64_t vb = *(const uint64_t *)b;
    return (va < vb) ? -1 : ((va > vb) ? 1 : 0);
}

BHEAP_API int bheap_cmp_u64_max(const void *a, const void *b, void *user_ctx) {
    (void)user_ctx;
    uint64_t va = *(const uint64_t *)a;
    uint64_t vb = *(const uint64_t *)b;
    return (va > vb) ? -1 : ((va < vb) ? 1 : 0);
}

BHEAP_API int bheap_cmp_f64_min(const void *a, const void *b, void *user_ctx) {
    (void)user_ctx;
    double va = *(const double *)a;
    double vb = *(const double *)b;
    return (va < vb) ? -1 : ((va > vb) ? 1 : 0);
}

BHEAP_API int bheap_cmp_f64_max(const void *a, const void *b, void *user_ctx) {
    (void)user_ctx;
    double va = *(const double *)a;
    double vb = *(const double *)b;
    return (va > vb) ? -1 : ((va < vb) ? 1 : 0);
}
/* --- End bheap_common.c --- */

/* --- Begin bheap_pairing.c --- */
/*
 * bheap_pairing.c - Mutable 3-pointer Sleator-Tarjan Pairing Heap
 */


static inline uint8_t *bheap_pair_payload(bheap_pair_node_t *n) {
    return (uint8_t *)n + BHEAP_PAIR_PAYLOAD_OFFSET;
}

static inline const uint8_t *bheap_pair_payload_const(const bheap_pair_node_t *n) {
    return (const uint8_t *)n + BHEAP_PAIR_PAYLOAD_OFFSET;
}

static bheap_pair_node_t *bheap_pair_alloc_node(bheap_pairing_t *h) {
    bheap_pair_node_t *n = NULL;
    if (h->free_list != NULL) {
        n            = h->free_list;
        h->free_list = n->next;
    } else {
        n = (bheap_pair_node_t *)bheap_mem_alloc(h->alloc, h->node_bytes);
        if (!n) {
            return NULL;
        }
    }
    n->child = NULL;
    n->next  = NULL;
    n->prev  = NULL;
    return n;
}

static void bheap_pair_recycle_node(bheap_pairing_t *h, bheap_pair_node_t *n) {
    n->child     = NULL;
    n->prev      = NULL;
    n->next      = h->free_list;
    h->free_list = n;
}

/*
 * O(1) link of two detached trees `a` and `b` (`a != NULL && b != NULL`).
 * Tie-breaking (`<= 0`) makes `b` the new leftmost child of `a`.
 */
static bheap_pair_node_t *bheap_pair_link(const bheap_pairing_t *h,
                                          bheap_pair_node_t     *a,
                                          bheap_pair_node_t     *b) {
    if (!a) return b;
    if (!b) return a;

    int c = h->cmp(bheap_pair_payload_const(a), bheap_pair_payload_const(b), h->user_ctx);
    if (c <= 0) {
        b->prev = a;
        b->next = a->child;
        if (a->child) {
            a->child->prev = b;
        }
        a->child = b;
        a->prev  = NULL;
        a->next  = NULL;
        return a;
    } else {
        a->prev = b;
        a->next = b->child;
        if (b->child) {
            b->child->prev = a;
        }
        b->child = a;
        b->prev  = NULL;
        b->next  = NULL;
        return b;
    }
}

/*
 * O(1) cut of a non-root node from its parent or left sibling.
 * In the 3-pointer pairing-heap representation, `node->prev->child == node`
 * holds if and only if `node` is the leftmost child of its parent `node->prev`.
 */
static void bheap_pair_cut(bheap_pair_node_t *node) {
    bheap_pair_node_t *p = node->prev;
    if (p != NULL) {
        if (p->child == node) {
            p->child = node->next;
        } else {
            p->next = node->next;
        }
    }
    if (node->next != NULL) {
        node->next->prev = p;
    }
    node->prev = NULL;
    node->next = NULL;
}

/*
 * Iterative (zero-recursion, zero-allocation) Two-Pass Pairing Meld:
 *   Pass 1 (left-to-right): pairs adjacent siblings (c0,c1), (c2,c3), ...
 *     pushing each melded tree onto `stack` via `next`.
 *   Pass 2 (right-to-left): pops trees from `stack` and melds into `acc`.
 */
static bheap_pair_node_t *bheap_pair_combine_siblings(const bheap_pairing_t *h,
                                                      bheap_pair_node_t     *first) {
    if (!first) {
        return NULL;
    }
    first->prev = NULL;
    if (!first->next) {
        return first;
    }

    bheap_pair_node_t *stack = NULL;
    bheap_pair_node_t *cur   = first;

    /* Pass 1: left-to-right pairwise link */
    while (cur != NULL) {
        bheap_pair_node_t *a = cur;
        bheap_pair_node_t *b = a->next;
        if (b != NULL) {
            cur = b->next;
            a->prev = NULL;
            a->next = NULL;
            b->prev = NULL;
            b->next = NULL;
            bheap_pair_node_t *paired = bheap_pair_link(h, a, b);
            paired->next = stack;
            stack        = paired;
        } else {
            cur = NULL;
            a->prev = NULL;
            a->next = stack;
            stack   = a;
        }
    }

    /* Pass 2: right-to-left cumulative link */
    bheap_pair_node_t *acc = stack;
    stack                  = stack->next;
    acc->next              = NULL;
    acc->prev              = NULL;

    while (stack != NULL) {
        bheap_pair_node_t *item = stack;
        stack                   = stack->next;
        item->next              = NULL;
        item->prev              = NULL;
        acc                     = bheap_pair_link(h, item, acc);
    }
    return acc;
}

/* Iterative O(N) O(1)-space tree recycle (rotates child chains into next chain) */
static void bheap_pair_recycle_tree(bheap_pairing_t *h, bheap_pair_node_t *root) {
    bheap_pair_node_t *cur = root;
    while (cur != NULL) {
        if (cur->child != NULL) {
            bheap_pair_node_t *ch = cur->child;
            cur->child            = ch->next;
            ch->next              = cur->next;
            cur->next             = ch;
        } else {
            bheap_pair_node_t *nxt = cur->next;
            bheap_pair_recycle_node(h, cur);
            cur = nxt;
        }
    }
}

/* -------------------------------------------------------------------------
 * Public Pairing Heap API
 * ------------------------------------------------------------------------- */
BHEAP_API bheap_err_t bheap_pairing_init(bheap_pairing_t *h,
                                         size_t           elem_size,
                                         bheap_cmp_fn     cmp,
                                         void            *user_ctx,
                                         bheap_alloc_t   *alloc) {
    if (!h || elem_size == 0u || !cmp) {
        return BHEAP_ERR_INVALID_ARG;
    }
    if (elem_size > SIZE_MAX - BHEAP_PAIR_PAYLOAD_OFFSET) {
        return BHEAP_ERR_OVERFLOW;
    }

    memset(h, 0, sizeof(*h));
    h->elem_size  = elem_size;
    h->node_bytes = BHEAP_PAIR_PAYLOAD_OFFSET + elem_size;
    h->cmp        = cmp;
    h->user_ctx   = user_ctx;
    h->alloc      = bheap_resolve_alloc(alloc);
    return BHEAP_OK;
}

BHEAP_API void bheap_pairing_clear(bheap_pairing_t *h) {
    if (!h) {
        return;
    }
    bheap_pair_recycle_tree(h, h->root);
    h->root = NULL;
    h->size = 0u;
}

BHEAP_API void bheap_pairing_destroy(bheap_pairing_t *h) {
    if (!h) {
        return;
    }
    bheap_pairing_clear(h);
    bheap_pair_node_t *cur = h->free_list;
    while (cur != NULL) {
        bheap_pair_node_t *nxt = cur->next;
        bheap_mem_free(h->alloc, cur, h->node_bytes);
        cur = nxt;
    }
    memset(h, 0, sizeof(*h));
}

BHEAP_API size_t bheap_pairing_size(const bheap_pairing_t *h) {
    return h ? h->size : 0u;
}

BHEAP_API bool bheap_pairing_empty(const bheap_pairing_t *h) {
    return !h || h->size == 0u;
}

BHEAP_API const void *bheap_pairing_top(const bheap_pairing_t *h) {
    if (!h || !h->root) {
        return NULL;
    }
    return bheap_pair_payload_const(h->root);
}

BHEAP_API const void *bheap_pairing_handle_value(const bheap_pairing_t     *h,
                                                 const bheap_pair_handle_t *handle) {
    if (!h || !handle) {
        return NULL;
    }
    return bheap_pair_payload_const(handle);
}

BHEAP_API bheap_err_t bheap_pairing_push(bheap_pairing_t      *h,
                                         const void           *elem,
                                         bheap_pair_handle_t **out_handle) {
    if (!h || !elem || h->elem_size == 0u) {
        return BHEAP_ERR_INVALID_ARG;
    }
    bheap_pair_node_t *node = bheap_pair_alloc_node(h);
    if (!node) {
        if (out_handle) *out_handle = NULL;
        return BHEAP_ERR_OOM;
    }
    memcpy(bheap_pair_payload(node), elem, h->elem_size);
    h->root = h->root ? bheap_pair_link(h, h->root, node) : node;
    h->size++;
    if (out_handle) {
        *out_handle = node;
    }
    return BHEAP_OK;
}

BHEAP_API bheap_err_t bheap_pairing_pop(bheap_pairing_t *h, void *out_elem) {
    if (!h) {
        return BHEAP_ERR_INVALID_ARG;
    }
    if (!h->root) {
        return BHEAP_ERR_EMPTY;
    }
    bheap_pair_node_t *old_root = h->root;
    if (out_elem) {
        memcpy(out_elem, bheap_pair_payload_const(old_root), h->elem_size);
    }
    bheap_pair_node_t *children = old_root->child;
    old_root->child             = NULL;
    h->root                     = bheap_pair_combine_siblings(h, children);
    bheap_pair_recycle_node(h, old_root);
    h->size--;
    return BHEAP_OK;
}

BHEAP_API bheap_err_t bheap_pairing_merge(bheap_pairing_t *dst, bheap_pairing_t *src) {
    if (!dst || !src) {
        return BHEAP_ERR_INVALID_ARG;
    }
    if (dst == src) {
        return BHEAP_OK;
    }
    if (dst->elem_size != src->elem_size ||
        dst->cmp != src->cmp ||
        dst->user_ctx != src->user_ctx ||
        dst->alloc != src->alloc) {
        return BHEAP_ERR_INCOMPATIBLE;
    }
    if (!src->root) {
        return BHEAP_OK;
    }
    dst->root = dst->root ? bheap_pair_link(dst, dst->root, src->root) : src->root;
    dst->size += src->size;
    src->root = NULL;
    src->size = 0u;
    return BHEAP_OK;
}

static void bheap_pair_move_up(bheap_pairing_t *h,
                               bheap_pair_node_t *handle,
                               const void *new_elem) {
    memcpy(bheap_pair_payload(handle), new_elem, h->elem_size);
    if (handle != h->root) {
        bheap_pair_cut(handle);
        h->root = bheap_pair_link(h, h->root, handle);
    }
}

static void bheap_pair_move_down(bheap_pairing_t *h,
                                 bheap_pair_node_t *handle,
                                 const void *new_elem) {
    memcpy(bheap_pair_payload(handle), new_elem, h->elem_size);
    bheap_pair_node_t *children = handle->child;
    handle->child               = NULL;
    bheap_pair_node_t *sub      = bheap_pair_combine_siblings(h, children);

    if (handle == h->root) {
        h->root = sub ? bheap_pair_link(h, handle, sub) : handle;
    } else {
        bheap_pair_cut(handle);
        if (sub) {
            h->root = bheap_pair_link(h, h->root, sub);
        }
        h->root = bheap_pair_link(h, h->root, handle);
    }
}

BHEAP_API bheap_err_t bheap_pairing_decrease_key(bheap_pairing_t     *h,
                                                 bheap_pair_handle_t *handle,
                                                 const void          *new_elem) {
    if (!h || !handle || !new_elem || !h->root) {
        return BHEAP_ERR_INVALID_ARG;
    }
    int c = h->cmp(new_elem, bheap_pair_payload_const(handle), h->user_ctx);
    if (c <= 0) {
        bheap_pair_move_up(h, handle, new_elem);
    } else {
        bheap_pair_move_down(h, handle, new_elem);
    }
    return BHEAP_OK;
}

BHEAP_API bheap_err_t bheap_pairing_increase_key(bheap_pairing_t     *h,
                                                 bheap_pair_handle_t *handle,
                                                 const void          *new_elem) {
    if (!h || !handle || !new_elem || !h->root) {
        return BHEAP_ERR_INVALID_ARG;
    }
    int c = h->cmp(new_elem, bheap_pair_payload_const(handle), h->user_ctx);
    if (c >= 0) {
        bheap_pair_move_down(h, handle, new_elem);
    } else {
        bheap_pair_move_up(h, handle, new_elem);
    }
    return BHEAP_OK;
}

BHEAP_API bheap_err_t bheap_pairing_update(bheap_pairing_t     *h,
                                           bheap_pair_handle_t *handle,
                                           const void          *new_elem) {
    if (!h || !handle || !new_elem || !h->root) {
        return BHEAP_ERR_INVALID_ARG;
    }
    int c = h->cmp(new_elem, bheap_pair_payload_const(handle), h->user_ctx);
    if (c < 0) {
        bheap_pair_move_up(h, handle, new_elem);
    } else if (c > 0) {
        bheap_pair_move_down(h, handle, new_elem);
    } else {
        memcpy(bheap_pair_payload(handle), new_elem, h->elem_size);
    }
    return BHEAP_OK;
}

BHEAP_API bheap_err_t bheap_pairing_erase(bheap_pairing_t     *h,
                                          bheap_pair_handle_t *handle,
                                          void                *out_elem) {
    if (!h || !handle) {
        return BHEAP_ERR_INVALID_ARG;
    }
    if (!h->root) {
        return BHEAP_ERR_EMPTY;
    }
    if (handle == h->root) {
        return bheap_pairing_pop(h, out_elem);
    }
    if (out_elem) {
        memcpy(out_elem, bheap_pair_payload_const(handle), h->elem_size);
    }
    bheap_pair_cut(handle);
    bheap_pair_node_t *children = handle->child;
    handle->child               = NULL;
    bheap_pair_node_t *sub      = bheap_pair_combine_siblings(h, children);
    if (sub) {
        h->root = bheap_pair_link(h, h->root, sub);
    }
    bheap_pair_recycle_node(h, handle);
    h->size--;
    return BHEAP_OK;
}
/* --- End bheap_pairing.c --- */

/* --- Begin bheap_dary.c --- */
/*
 * bheap_dary.c - Contiguous configurable-arity D-ary Heap with stable handles
 */


static inline uint8_t *bheap_dary_elem_ptr(const bheap_dary_t *h, size_t pos) {
    return h->data + pos * h->elem_size;
}

static bheap_err_t bheap_dary_grow_slots(bheap_dary_t *h, size_t min_slots) {
    if (min_slots <= h->slots_cap) {
        return BHEAP_OK;
    }
    size_t new_cap = (h->slots_cap == 0u) ? 16u : h->slots_cap;
    while (new_cap < min_slots) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = min_slots;
            break;
        }
        new_cap *= 2u;
    }

    size_t new_bytes = 0u;
    if (bheap_mul_overflow(new_cap, sizeof(bheap_dary_slot_t), &new_bytes)) {
        return BHEAP_ERR_OVERFLOW;
    }

    bheap_dary_slot_t *new_slots = (bheap_dary_slot_t *)bheap_mem_alloc(h->alloc, new_bytes);
    if (!new_slots) {
        return BHEAP_ERR_OOM;
    }

    if (h->slots && h->slots_cap > 0u) {
        memcpy(new_slots, h->slots, h->slots_cap * sizeof(bheap_dary_slot_t));
        bheap_mem_free(h->alloc, h->slots, h->slots_cap * sizeof(bheap_dary_slot_t));
    }

    /* Link newly added slots onto `free_slot_head` in ascending order */
    for (size_t i = new_cap; i > h->slots_cap; --i) {
        size_t idx                 = i - 1u;
        new_slots[idx].pos_or_next = h->free_slot_head;
        new_slots[idx].gen         = 1u;
        new_slots[idx].in_use      = false;
        h->free_slot_head          = idx;
    }

    h->slots     = new_slots;
    h->slots_cap = new_cap;
    return BHEAP_OK;
}

static bheap_err_t bheap_dary_acquire_slot(bheap_dary_t *h, size_t heap_pos, size_t *out_slot) {
    if (h->free_slot_head == BHEAP_DARY_INVALID_SLOT) {
        bheap_err_t err = bheap_dary_grow_slots(h, h->slots_cap + 1u);
        if (err != BHEAP_OK) {
            return err;
        }
    }
    size_t s                  = h->free_slot_head;
    h->free_slot_head         = h->slots[s].pos_or_next;
    h->slots[s].pos_or_next   = heap_pos;
    h->slots[s].in_use        = true;
    h->heap_to_slot[heap_pos] = s;
    *out_slot                 = s;
    return BHEAP_OK;
}

static void bheap_dary_release_slot(bheap_dary_t *h, size_t s) {
    h->slots[s].in_use      = false;
    h->slots[s].gen        += 1u;
    h->slots[s].pos_or_next = h->free_slot_head;
    h->free_slot_head       = s;
}

static void bheap_dary_sift_up(bheap_dary_t *h, size_t pos) {
    if (pos == 0u) {
        return;
    }
    const size_t d           = h->arity;
    const size_t esz         = h->elem_size;
    uint8_t     *moving_elem = h->scratch;
    size_t       moving_slot = h->track_handles ? h->heap_to_slot[pos] : 0u;

    memcpy(moving_elem, bheap_dary_elem_ptr(h, pos), esz);

    size_t hole = pos;
    while (hole > 0u) {
        size_t   parent     = (hole - 1u) / d;
        uint8_t *parent_ptr = bheap_dary_elem_ptr(h, parent);
        if (h->cmp(moving_elem, parent_ptr, h->user_ctx) >= 0) {
            break;
        }
        memcpy(bheap_dary_elem_ptr(h, hole), parent_ptr, esz);
        if (h->track_handles) {
            size_t pslot                 = h->heap_to_slot[parent];
            h->heap_to_slot[hole]        = pslot;
            h->slots[pslot].pos_or_next  = hole;
        }
        hole = parent;
    }

    if (hole != pos) {
        memcpy(bheap_dary_elem_ptr(h, hole), moving_elem, esz);
        if (h->track_handles) {
            h->heap_to_slot[hole]             = moving_slot;
            h->slots[moving_slot].pos_or_next = hole;
        }
    }
}

static void bheap_dary_sift_down(bheap_dary_t *h, size_t pos) {
    const size_t n = h->size;
    if (pos >= n) {
        return;
    }
    const size_t d           = h->arity;
    const size_t esz         = h->elem_size;
    uint8_t     *moving_elem = h->scratch;
    size_t       moving_slot = h->track_handles ? h->heap_to_slot[pos] : 0u;

    memcpy(moving_elem, bheap_dary_elem_ptr(h, pos), esz);

    size_t hole = pos;
    for (;;) {
        /* Guard `hole * d + 1` against overflow */
        if (hole > (n - 1u) / d) {
            break;
        }
        size_t first_child = hole * d + 1u;
        if (first_child >= n) {
            break;
        }
        size_t max_rem  = n - first_child;
        size_t span     = (max_rem < d) ? max_rem : d;
        size_t best     = first_child;
        uint8_t *best_p = bheap_dary_elem_ptr(h, best);

        for (size_t k = 1u; k < span; ++k) {
            size_t   cand   = first_child + k;
            uint8_t *cand_p = bheap_dary_elem_ptr(h, cand);
            if (h->cmp(cand_p, best_p, h->user_ctx) < 0) {
                best   = cand;
                best_p = cand_p;
            }
        }

        if (h->cmp(best_p, moving_elem, h->user_ctx) >= 0) {
            break;
        }

        memcpy(bheap_dary_elem_ptr(h, hole), best_p, esz);
        if (h->track_handles) {
            size_t bslot                = h->heap_to_slot[best];
            h->heap_to_slot[hole]       = bslot;
            h->slots[bslot].pos_or_next = hole;
        }
        hole = best;
    }

    if (hole != pos) {
        memcpy(bheap_dary_elem_ptr(h, hole), moving_elem, esz);
        if (h->track_handles) {
            h->heap_to_slot[hole]             = moving_slot;
            h->slots[moving_slot].pos_or_next = hole;
        }
    }
}

static void bheap_dary_restore_at(bheap_dary_t *h, size_t pos) {
    if (pos > 0u) {
        size_t parent = (pos - 1u) / h->arity;
        if (h->cmp(bheap_dary_elem_ptr(h, pos), bheap_dary_elem_ptr(h, parent), h->user_ctx) < 0) {
            bheap_dary_sift_up(h, pos);
            return;
        }
    }
    bheap_dary_sift_down(h, pos);
}

/* -------------------------------------------------------------------------
 * Public D-ary Heap API
 * ------------------------------------------------------------------------- */
BHEAP_API bheap_err_t bheap_dary_init(bheap_dary_t  *h,
                                      size_t         arity,
                                      size_t         elem_size,
                                      bool           track_handles,
                                      bheap_cmp_fn   cmp,
                                      void          *user_ctx,
                                      bheap_alloc_t *alloc) {
    if (!h || arity < 2u || elem_size == 0u || !cmp) {
        return BHEAP_ERR_INVALID_ARG;
    }
    memset(h, 0, sizeof(*h));
    h->arity          = arity;
    h->elem_size      = elem_size;
    h->track_handles  = track_handles;
    h->free_slot_head = BHEAP_DARY_INVALID_SLOT;
    h->cmp            = cmp;
    h->user_ctx       = user_ctx;
    h->alloc          = bheap_resolve_alloc(alloc);

    h->scratch = (uint8_t *)bheap_mem_alloc(h->alloc, elem_size);
    if (!h->scratch) {
        memset(h, 0, sizeof(*h));
        return BHEAP_ERR_OOM;
    }
    return BHEAP_OK;
}

BHEAP_API void bheap_dary_clear(bheap_dary_t *h) {
    if (!h) {
        return;
    }
    if (h->track_handles && h->heap_to_slot && h->slots) {
        for (size_t i = 0u; i < h->size; ++i) {
            bheap_dary_release_slot(h, h->heap_to_slot[i]);
        }
    }
    h->size = 0u;
}

BHEAP_API void bheap_dary_destroy(bheap_dary_t *h) {
    if (!h) {
        return;
    }
    if (h->alloc) {
        if (h->data) {
            bheap_mem_free(h->alloc, h->data, h->capacity * h->elem_size);
        }
        if (h->scratch) {
            bheap_mem_free(h->alloc, h->scratch, h->elem_size);
        }
        if (h->heap_to_slot) {
            bheap_mem_free(h->alloc, h->heap_to_slot, h->capacity * sizeof(size_t));
        }
        if (h->slots) {
            bheap_mem_free(h->alloc, h->slots, h->slots_cap * sizeof(bheap_dary_slot_t));
        }
    }
    memset(h, 0, sizeof(*h));
}

BHEAP_API bheap_err_t bheap_dary_reserve(bheap_dary_t *h, size_t min_capacity) {
    if (!h || h->elem_size == 0u) {
        return BHEAP_ERR_INVALID_ARG;
    }
    if (min_capacity <= h->capacity) {
        return BHEAP_OK;
    }

    size_t new_cap = (h->capacity == 0u) ? 16u : h->capacity;
    while (new_cap < min_capacity) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = min_capacity;
            break;
        }
        new_cap *= 2u;
    }

    size_t data_bytes = 0u;
    if (bheap_mul_overflow(new_cap, h->elem_size, &data_bytes)) {
        return BHEAP_ERR_OVERFLOW;
    }

    size_t map_bytes = 0u;
    if (h->track_handles && bheap_mul_overflow(new_cap, sizeof(size_t), &map_bytes)) {
        return BHEAP_ERR_OVERFLOW;
    }

    uint8_t *new_data = (uint8_t *)bheap_mem_alloc(h->alloc, data_bytes);
    if (!new_data) {
        return BHEAP_ERR_OOM;
    }

    size_t *new_map = NULL;
    if (h->track_handles) {
        new_map = (size_t *)bheap_mem_alloc(h->alloc, map_bytes);
        if (!new_map) {
            bheap_mem_free(h->alloc, new_data, data_bytes);
            return BHEAP_ERR_OOM;
        }
        bheap_err_t serr = bheap_dary_grow_slots(h, new_cap);
        if (serr != BHEAP_OK) {
            bheap_mem_free(h->alloc, new_map, map_bytes);
            bheap_mem_free(h->alloc, new_data, data_bytes);
            return serr;
        }
    }

    if (h->size > 0u) {
        memcpy(new_data, h->data, h->size * h->elem_size);
        if (h->track_handles) {
            memcpy(new_map, h->heap_to_slot, h->size * sizeof(size_t));
        }
    }

    if (h->data) {
        bheap_mem_free(h->alloc, h->data, h->capacity * h->elem_size);
    }
    if (h->heap_to_slot) {
        bheap_mem_free(h->alloc, h->heap_to_slot, h->capacity * sizeof(size_t));
    }

    h->data         = new_data;
    h->heap_to_slot = new_map;
    h->capacity     = new_cap;
    return BHEAP_OK;
}

BHEAP_API size_t bheap_dary_size(const bheap_dary_t *h) {
    return h ? h->size : 0u;
}

BHEAP_API size_t bheap_dary_capacity(const bheap_dary_t *h) {
    return h ? h->capacity : 0u;
}

BHEAP_API size_t bheap_dary_arity(const bheap_dary_t *h) {
    return h ? h->arity : 0u;
}

BHEAP_API bool bheap_dary_empty(const bheap_dary_t *h) {
    return !h || h->size == 0u;
}

BHEAP_API const void *bheap_dary_top(const bheap_dary_t *h) {
    if (!h || h->size == 0u) {
        return NULL;
    }
    return h->data;
}

BHEAP_API bool bheap_dary_handle_is_valid(const bheap_dary_t *h, bheap_dary_handle_t handle) {
    if (!h || !h->track_handles || !h->slots || handle.slot >= h->slots_cap) {
        return false;
    }
    const bheap_dary_slot_t *s = &h->slots[handle.slot];
    return s->in_use && s->gen == handle.gen && s->pos_or_next < h->size;
}

BHEAP_API const void *bheap_dary_handle_value(const bheap_dary_t *h, bheap_dary_handle_t handle) {
    if (!bheap_dary_handle_is_valid(h, handle)) {
        return NULL;
    }
    return bheap_dary_elem_ptr(h, h->slots[handle.slot].pos_or_next);
}

BHEAP_API bheap_err_t bheap_dary_push(bheap_dary_t        *h,
                                      const void          *elem,
                                      bheap_dary_handle_t *out_handle) {
    if (!h || !elem || h->elem_size == 0u) {
        return BHEAP_ERR_INVALID_ARG;
    }
    if (h->size == h->capacity) {
        bheap_err_t err = bheap_dary_reserve(h, h->size + 1u);
        if (err != BHEAP_OK) {
            return err;
        }
    }

    size_t pos  = h->size;
    size_t slot = BHEAP_DARY_INVALID_SLOT;
    if (h->track_handles) {
        bheap_err_t serr = bheap_dary_acquire_slot(h, pos, &slot);
        if (serr != BHEAP_OK) {
            return serr;
        }
    }

    memcpy(bheap_dary_elem_ptr(h, pos), elem, h->elem_size);
    h->size++;
    bheap_dary_sift_up(h, pos);

    if (out_handle) {
        if (h->track_handles) {
            out_handle->slot = slot;
            out_handle->gen  = h->slots[slot].gen;
        } else {
            out_handle->slot = BHEAP_DARY_INVALID_SLOT;
            out_handle->gen  = 0u;
        }
    }
    return BHEAP_OK;
}

BHEAP_API bheap_err_t bheap_dary_pop(bheap_dary_t *h, void *out_elem) {
    if (!h) {
        return BHEAP_ERR_INVALID_ARG;
    }
    if (h->size == 0u) {
        return BHEAP_ERR_EMPTY;
    }
    if (out_elem) {
        memcpy(out_elem, h->data, h->elem_size);
    }
    if (h->track_handles) {
        bheap_dary_release_slot(h, h->heap_to_slot[0]);
    }
    h->size--;
    if (h->size > 0u) {
        memcpy(h->data, bheap_dary_elem_ptr(h, h->size), h->elem_size);
        if (h->track_handles) {
            size_t moved_slot                 = h->heap_to_slot[h->size];
            h->heap_to_slot[0]                = moved_slot;
            h->slots[moved_slot].pos_or_next  = 0u;
        }
        bheap_dary_sift_down(h, 0u);
    }
    return BHEAP_OK;
}

BHEAP_API bheap_err_t bheap_dary_update(bheap_dary_t        *h,
                                        bheap_dary_handle_t  handle,
                                        const void          *new_elem) {
    if (!h || !new_elem) {
        return BHEAP_ERR_INVALID_ARG;
    }
    if (!bheap_dary_handle_is_valid(h, handle)) {
        return BHEAP_ERR_STALE_HANDLE;
    }
    size_t   pos = h->slots[handle.slot].pos_or_next;
    uint8_t *cur = bheap_dary_elem_ptr(h, pos);
    int      c   = h->cmp(new_elem, cur, h->user_ctx);
    memcpy(cur, new_elem, h->elem_size);
    if (c < 0) {
        bheap_dary_sift_up(h, pos);
    } else if (c > 0) {
        bheap_dary_sift_down(h, pos);
    }
    return BHEAP_OK;
}

BHEAP_API bheap_err_t bheap_dary_decrease_key(bheap_dary_t        *h,
                                              bheap_dary_handle_t  handle,
                                              const void          *new_elem) {
    return bheap_dary_update(h, handle, new_elem);
}

BHEAP_API bheap_err_t bheap_dary_increase_key(bheap_dary_t        *h,
                                              bheap_dary_handle_t  handle,
                                              const void          *new_elem) {
    return bheap_dary_update(h, handle, new_elem);
}

BHEAP_API bheap_err_t bheap_dary_erase(bheap_dary_t        *h,
                                       bheap_dary_handle_t  handle,
                                       void                *out_elem) {
    if (!h) {
        return BHEAP_ERR_INVALID_ARG;
    }
    if (!bheap_dary_handle_is_valid(h, handle)) {
        return BHEAP_ERR_STALE_HANDLE;
    }
    size_t pos = h->slots[handle.slot].pos_or_next;
    if (out_elem) {
        memcpy(out_elem, bheap_dary_elem_ptr(h, pos), h->elem_size);
    }
    bheap_dary_release_slot(h, handle.slot);
    h->size--;
    if (pos < h->size) {
        memcpy(bheap_dary_elem_ptr(h, pos), bheap_dary_elem_ptr(h, h->size), h->elem_size);
        size_t moved_slot                = h->heap_to_slot[h->size];
        h->heap_to_slot[pos]             = moved_slot;
        h->slots[moved_slot].pos_or_next = pos;
        bheap_dary_restore_at(h, pos);
    }
    return BHEAP_OK;
}
/* --- End bheap_dary.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BHEAP_IMPLEMENTATION_INCLUDED */
#endif /* BHEAP_IMPLEMENTATION */
