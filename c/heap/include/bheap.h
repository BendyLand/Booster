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
