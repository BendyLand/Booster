/*
 * single_header/bcont.h - Single-Header Pure C Boost.Container Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BCONT_IMPLEMENTATION
 *       #include "bcont.h"
 *     In all other files:
 *       #include "bcont.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BCONT_HEADER_ONLY
 *       #include "bcont.h"
 */
#ifdef BCONT_HEADER_ONLY
#  ifndef BCONT_STATIC
#    define BCONT_STATIC
#  endif
#  ifndef BCONT_IMPLEMENTATION
#    define BCONT_IMPLEMENTATION
#  endif
#endif

/*
 * bcont.h - Pure C Port of Boost.Container
 *
 * Recreates Ion Gaztanaga's Boost.Container library in pure ISO C11:
 *   1. Polymorphic Memory Resources (boost/container/pmr/):
 *      bcont_alloc_t interface, default new_delete allocator, null allocator,
 *      bcont_monotonic_t (monotonic_buffer_resource with optional stack buffer),
 *      and bcont_pool_t (unsynchronized_pool_resource slab allocator).
 *   2. Vector & String Family:
 *      - bcont_vec_t        (vector)
 *      - bcont_small_vec_t  (small_vector with inline Small Buffer Optimization)
 *      - bcont_static_vec_t (static_vector with fixed capacity, zero heap)
 *      - bcont_devector_t   (devector: amortized O(1) push_front & push_back, contiguous)
 *      - bcont_stable_vec_t (stable_vector: O(1) random access + pointer stability)
 *      - bcont_string_t     (string with 23-byte Small String Optimization)
 *   3. Segmented & Linked Sequence Containers:
 *      - bcont_deque_t      (segmented block-map deque: push_front/back pointer stability)
 *      - bcont_list_t       (doubly-linked list with O(1) splice, reverse, O(N log N) sort)
 *      - bcont_slist_t      (singly-linked slist with reverse & O(N log N) sort)
 *   4. Ordered Associative Containers (Unique & Multi, Map & Set):
 *      - bcont_flat_map_t   (flat_map / flat_multimap / flat_set / flat_multiset + nth/index_of)
 *      - bcont_tree_map_t   (Red-Black Tree map / multimap / set / multiset)
 */

#ifndef BCONT_H_INCLUDED
#define BCONT_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BCONT_API
#  if defined(BCONT_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BCONT_API static __attribute__((unused))
#    else
#      define BCONT_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BCONT_SHARED_BUILD)
#      define BCONT_API __declspec(dllexport)
#    elif defined(BCONT_SHARED)
#      define BCONT_API __declspec(dllimport)
#    else
#      define BCONT_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BCONT_API __attribute__((visibility("default")))
#  else
#    define BCONT_API
#  endif
#endif

#define BCONT_NPOS ((size_t)-1)

typedef int (*bcont_cmp_fn)(const void *a, const void *b, void *ctx);

/* Built-in key comparators */
BCONT_API int bcont_cmp_i32(const void *a, const void *b, void *ctx);
BCONT_API int bcont_cmp_i64(const void *a, const void *b, void *ctx);
BCONT_API int bcont_cmp_u64(const void *a, const void *b, void *ctx);
BCONT_API int bcont_cmp_cstr(const void *a, const void *b, void *ctx);

/* =========================================================================
 * 1. Polymorphic Memory Resources (boost::container::pmr)
 *    Uses the common zero-dependency `booster_alloc_t` ABI so PMR arenas
 *    interoperate directly with sibling libraries (unordered, json, graph).
 * ========================================================================= */
#ifndef BOOSTER_ALLOC_T_DEFINED
#define BOOSTER_ALLOC_T_DEFINED
typedef struct booster_alloc {
    void *(*alloc_fn)(size_t bytes, size_t align, void *ctx);
    void  (*free_fn)(void *ptr, size_t bytes, size_t align, void *ctx);
    void *ctx;
} booster_alloc_t;
#endif

typedef booster_alloc_t bcont_alloc_t;

BCONT_API bcont_alloc_t *bcont_default_alloc(void);
BCONT_API bcont_alloc_t *bcont_null_alloc(void);

/* monotonic_buffer_resource */
typedef struct bcont_mono_chunk bcont_mono_chunk_t;

typedef struct bcont_monotonic {
    bcont_alloc_t       as_alloc;
    unsigned char      *init_buf;
    size_t              init_cap;
    size_t              init_used;
    bcont_mono_chunk_t *chunks;
    size_t              next_chunk_sz;
    bcont_alloc_t      *upstream;
} bcont_monotonic_t;

BCONT_API void           bcont_monotonic_init(bcont_monotonic_t *m, void *initial_buf, size_t initial_size, bcont_alloc_t *upstream);
BCONT_API bcont_alloc_t *bcont_monotonic_alloc(bcont_monotonic_t *m);
BCONT_API void           bcont_monotonic_release(bcont_monotonic_t *m);
BCONT_API void           bcont_monotonic_destroy(bcont_monotonic_t *m);

/* unsynchronized_pool_resource */
#define BCONT_POOL_NUM_CLASSES 8
typedef struct bcont_pool {
    bcont_alloc_t      as_alloc;
    bcont_monotonic_t  arena;
    void              *free_lists[BCONT_POOL_NUM_CLASSES]; /* 16,32,64,128,256,512,1024,2048 */
    bcont_alloc_t     *upstream;
} bcont_pool_t;

BCONT_API void           bcont_pool_init(bcont_pool_t *pool, bcont_alloc_t *upstream);
BCONT_API bcont_alloc_t *bcont_pool_alloc(bcont_pool_t *pool);
BCONT_API void           bcont_pool_release(bcont_pool_t *pool);
BCONT_API void           bcont_pool_destroy(bcont_pool_t *pool);

/* =========================================================================
 * 2. Vector & String Family
 * ========================================================================= */
/* 2a. vector (bcont_vec_t) */
typedef struct bcont_vec {
    unsigned char *data;
    size_t         size;
    size_t         cap;
    size_t         elem_size;
    bcont_alloc_t *alloc;
} bcont_vec_t;

BCONT_API bool        bcont_vec_init(bcont_vec_t *v, size_t elem_size, bcont_alloc_t *alloc);
BCONT_API void        bcont_vec_destroy(bcont_vec_t *v);
BCONT_API void        bcont_vec_clear(bcont_vec_t *v);
BCONT_API size_t      bcont_vec_size(const bcont_vec_t *v);
BCONT_API size_t      bcont_vec_capacity(const bcont_vec_t *v);
BCONT_API bool        bcont_vec_empty(const bcont_vec_t *v);
BCONT_API void       *bcont_vec_data(const bcont_vec_t *v);
BCONT_API void       *bcont_vec_at(const bcont_vec_t *v, size_t idx);
BCONT_API void       *bcont_vec_front(const bcont_vec_t *v);
BCONT_API void       *bcont_vec_back(const bcont_vec_t *v);
BCONT_API bool        bcont_vec_reserve(bcont_vec_t *v, size_t new_cap);
BCONT_API bool        bcont_vec_shrink_to_fit(bcont_vec_t *v);
BCONT_API bool        bcont_vec_resize(bcont_vec_t *v, size_t new_size, const void *fill_elem);
BCONT_API bool        bcont_vec_push_back(bcont_vec_t *v, const void *elem);
BCONT_API bool        bcont_vec_pop_back(bcont_vec_t *v, void *out_elem);
BCONT_API bool        bcont_vec_insert(bcont_vec_t *v, size_t idx, const void *elems, size_t count);
BCONT_API bool        bcont_vec_erase(bcont_vec_t *v, size_t idx, size_t count);

/* 2b. small_vector (bcont_small_vec_t - inline SBO buffer + heap spillover) */
typedef struct bcont_small_vec {
    unsigned char *data;
    size_t         size;
    size_t         cap;
    size_t         elem_size;
    unsigned char *inline_buf;
    size_t         inline_cap;
    bcont_alloc_t *alloc;
} bcont_small_vec_t;

BCONT_API bool   bcont_small_vec_init(bcont_small_vec_t *sv, size_t elem_size, void *inline_buf, size_t inline_cap_elems, bcont_alloc_t *alloc);
BCONT_API void   bcont_small_vec_destroy(bcont_small_vec_t *sv);
BCONT_API void   bcont_small_vec_clear(bcont_small_vec_t *sv);
BCONT_API size_t bcont_small_vec_size(const bcont_small_vec_t *sv);
BCONT_API size_t bcont_small_vec_capacity(const bcont_small_vec_t *sv);
BCONT_API bool   bcont_small_vec_is_inline(const bcont_small_vec_t *sv);
BCONT_API void  *bcont_small_vec_data(const bcont_small_vec_t *sv);
BCONT_API void  *bcont_small_vec_at(const bcont_small_vec_t *sv, size_t idx);
BCONT_API bool   bcont_small_vec_reserve(bcont_small_vec_t *sv, size_t new_cap);
BCONT_API bool   bcont_small_vec_shrink_to_fit(bcont_small_vec_t *sv);
BCONT_API bool   bcont_small_vec_push_back(bcont_small_vec_t *sv, const void *elem);
BCONT_API bool   bcont_small_vec_pop_back(bcont_small_vec_t *sv, void *out_elem);
BCONT_API bool   bcont_small_vec_insert(bcont_small_vec_t *sv, size_t idx, const void *elem);
BCONT_API bool   bcont_small_vec_erase(bcont_small_vec_t *sv, size_t idx);

/* 2c. static_vector (bcont_static_vec_t - strictly fixed capacity, zero heap) */
typedef struct bcont_static_vec {
    unsigned char *buf;
    size_t         size;
    size_t         max_cap;
    size_t         elem_size;
} bcont_static_vec_t;

BCONT_API bool   bcont_static_vec_init(bcont_static_vec_t *stv, size_t elem_size, void *storage_buf, size_t max_cap_elems);
BCONT_API void   bcont_static_vec_clear(bcont_static_vec_t *stv);
BCONT_API size_t bcont_static_vec_size(const bcont_static_vec_t *stv);
BCONT_API size_t bcont_static_vec_capacity(const bcont_static_vec_t *stv);
BCONT_API bool   bcont_static_vec_full(const bcont_static_vec_t *stv);
BCONT_API void  *bcont_static_vec_data(const bcont_static_vec_t *stv);
BCONT_API void  *bcont_static_vec_at(const bcont_static_vec_t *stv, size_t idx);
BCONT_API bool   bcont_static_vec_push_back(bcont_static_vec_t *stv, const void *elem);
BCONT_API bool   bcont_static_vec_pop_back(bcont_static_vec_t *stv, void *out_elem);
BCONT_API bool   bcont_static_vec_insert(bcont_static_vec_t *stv, size_t idx, const void *elem);
BCONT_API bool   bcont_static_vec_erase(bcont_static_vec_t *stv, size_t idx);

/* 2d. devector (bcont_devector_t - double-ended contiguous vector) */
typedef struct bcont_devector {
    unsigned char *buf;
    size_t         cap;
    size_t         front_idx;
    size_t         size;
    size_t         elem_size;
    bcont_alloc_t *alloc;
} bcont_devector_t;

BCONT_API bool   bcont_devector_init(bcont_devector_t *dv, size_t elem_size, bcont_alloc_t *alloc);
BCONT_API void   bcont_devector_destroy(bcont_devector_t *dv);
BCONT_API void   bcont_devector_clear(bcont_devector_t *dv);
BCONT_API size_t bcont_devector_size(const bcont_devector_t *dv);
BCONT_API size_t bcont_devector_front_free_capacity(const bcont_devector_t *dv);
BCONT_API size_t bcont_devector_back_free_capacity(const bcont_devector_t *dv);
BCONT_API void  *bcont_devector_data(const bcont_devector_t *dv);
BCONT_API void  *bcont_devector_at(const bcont_devector_t *dv, size_t idx);
BCONT_API bool   bcont_devector_push_front(bcont_devector_t *dv, const void *elem);
BCONT_API bool   bcont_devector_push_back(bcont_devector_t *dv, const void *elem);
BCONT_API bool   bcont_devector_pop_front(bcont_devector_t *dv, void *out_elem);
BCONT_API bool   bcont_devector_pop_back(bcont_devector_t *dv, void *out_elem);

/* 2e. stable_vector (bcont_stable_vec_t - O(1) random access + pointer stability) */
typedef struct bcont_stable_vec {
    void         **slots;
    size_t         size;
    size_t         cap;
    size_t         elem_size;
    bcont_alloc_t *alloc;
} bcont_stable_vec_t;

BCONT_API bool   bcont_stable_vec_init(bcont_stable_vec_t *sv, size_t elem_size, bcont_alloc_t *alloc);
BCONT_API void   bcont_stable_vec_destroy(bcont_stable_vec_t *sv);
BCONT_API void   bcont_stable_vec_clear(bcont_stable_vec_t *sv);
BCONT_API size_t bcont_stable_vec_size(const bcont_stable_vec_t *sv);
BCONT_API void  *bcont_stable_vec_at(const bcont_stable_vec_t *sv, size_t idx);
BCONT_API bool   bcont_stable_vec_reserve(bcont_stable_vec_t *sv, size_t new_cap);
BCONT_API void  *bcont_stable_vec_push_back(bcont_stable_vec_t *sv, const void *elem);
BCONT_API bool   bcont_stable_vec_pop_back(bcont_stable_vec_t *sv, void *out_elem);
BCONT_API void  *bcont_stable_vec_insert(bcont_stable_vec_t *sv, size_t idx, const void *elem);
BCONT_API bool   bcont_stable_vec_erase(bcont_stable_vec_t *sv, size_t idx);

/* 2f. string with Small String Optimization (bcont_string_t) */
#define BCONT_SSO_CAP 23u
typedef struct bcont_string {
    bcont_alloc_t *alloc;
    size_t         len;
    size_t         heap_cap;
    char          *heap_ptr;
    char           sso_buf[BCONT_SSO_CAP + 1u];
    bool           is_heap;
} bcont_string_t;

BCONT_API void        bcont_string_init(bcont_string_t *s, bcont_alloc_t *alloc);
BCONT_API bool        bcont_string_from(bcont_string_t *s, const char *cstr, bcont_alloc_t *alloc);
BCONT_API void        bcont_string_destroy(bcont_string_t *s);
BCONT_API void        bcont_string_clear(bcont_string_t *s);
BCONT_API const char *bcont_string_c_str(const bcont_string_t *s);
BCONT_API size_t      bcont_string_len(const bcont_string_t *s);
BCONT_API size_t      bcont_string_capacity(const bcont_string_t *s);
BCONT_API bool        bcont_string_is_sso(const bcont_string_t *s);
BCONT_API bool        bcont_string_assign(bcont_string_t *s, const char *cstr);
BCONT_API bool        bcont_string_append(bcont_string_t *s, const char *cstr);
BCONT_API bool        bcont_string_append_n(bcont_string_t *s, const char *data, size_t n);
BCONT_API bool        bcont_string_insert(bcont_string_t *s, size_t pos, const char *cstr);
BCONT_API bool        bcont_string_erase(bcont_string_t *s, size_t pos, size_t count);
BCONT_API size_t      bcont_string_find(const bcont_string_t *s, const char *needle, size_t start_pos);
BCONT_API bool        bcont_string_shrink_to_fit(bcont_string_t *s);

/* =========================================================================
 * 3. Segmented Deque, Doubly-Linked List & Singly-Linked Slist
 * ========================================================================= */
/* 3a. Segmented block-map deque (bcont_deque_t: push_front/back preserve elem pointers) */
typedef struct bcont_deque {
    unsigned char **blocks;
    size_t          map_cap;
    size_t          start_block;
    size_t          start_offset;
    size_t          size;
    size_t          elem_size;
    size_t          elems_per_block;
    bcont_alloc_t  *alloc;
} bcont_deque_t;

BCONT_API bool   bcont_deque_init(bcont_deque_t *dq, size_t elem_size, bcont_alloc_t *alloc);
BCONT_API void   bcont_deque_destroy(bcont_deque_t *dq);
BCONT_API void   bcont_deque_clear(bcont_deque_t *dq);
BCONT_API size_t bcont_deque_size(const bcont_deque_t *dq);
BCONT_API bool   bcont_deque_empty(const bcont_deque_t *dq);
BCONT_API void  *bcont_deque_at(const bcont_deque_t *dq, size_t idx);
BCONT_API void  *bcont_deque_front(const bcont_deque_t *dq);
BCONT_API void  *bcont_deque_back(const bcont_deque_t *dq);
BCONT_API bool   bcont_deque_push_front(bcont_deque_t *dq, const void *elem);
BCONT_API bool   bcont_deque_push_back(bcont_deque_t *dq, const void *elem);
BCONT_API bool   bcont_deque_pop_front(bcont_deque_t *dq, void *out_elem);
BCONT_API bool   bcont_deque_pop_back(bcont_deque_t *dq, void *out_elem);

/* 3b. Doubly-linked list (bcont_list_t) */
typedef struct bcont_list_node {
    struct bcont_list_node *prev;
    struct bcont_list_node *next;
} bcont_list_node_t;

typedef struct bcont_list {
    bcont_list_node_t sentinel;
    size_t            size;
    size_t            elem_size;
    bcont_alloc_t    *alloc;
} bcont_list_t;

BCONT_API bool               bcont_list_init(bcont_list_t *l, size_t elem_size, bcont_alloc_t *alloc);
BCONT_API void               bcont_list_destroy(bcont_list_t *l);
BCONT_API void               bcont_list_clear(bcont_list_t *l);
BCONT_API size_t             bcont_list_size(const bcont_list_t *l);
BCONT_API bool               bcont_list_empty(const bcont_list_t *l);
BCONT_API bcont_list_node_t *bcont_list_first(const bcont_list_t *l);
BCONT_API bcont_list_node_t *bcont_list_last(const bcont_list_t *l);
BCONT_API bcont_list_node_t *bcont_list_next(const bcont_list_t *l, const bcont_list_node_t *node);
BCONT_API bcont_list_node_t *bcont_list_prev(const bcont_list_t *l, const bcont_list_node_t *node);
BCONT_API void              *bcont_list_data(bcont_list_node_t *node);
BCONT_API bcont_list_node_t *bcont_list_push_front(bcont_list_t *l, const void *elem);
BCONT_API bcont_list_node_t *bcont_list_push_back(bcont_list_t *l, const void *elem);
BCONT_API bool               bcont_list_pop_front(bcont_list_t *l, void *out_elem);
BCONT_API bool               bcont_list_pop_back(bcont_list_t *l, void *out_elem);
BCONT_API bcont_list_node_t *bcont_list_insert_before(bcont_list_t *l, bcont_list_node_t *pos, const void *elem);
BCONT_API void               bcont_list_erase(bcont_list_t *l, bcont_list_node_t *node);
BCONT_API void               bcont_list_splice_all(bcont_list_t *dst, bcont_list_node_t *pos, bcont_list_t *src);
BCONT_API void               bcont_list_reverse(bcont_list_t *l);
BCONT_API void               bcont_list_sort(bcont_list_t *l, bcont_cmp_fn cmp, void *ctx);

/* 3c. Singly-linked slist (bcont_slist_t) */
typedef struct bcont_slist_node {
    struct bcont_slist_node *next;
} bcont_slist_node_t;

typedef struct bcont_slist {
    bcont_slist_node_t *head;
    size_t              size;
    size_t              elem_size;
    bcont_alloc_t      *alloc;
} bcont_slist_t;

BCONT_API bool                bcont_slist_init(bcont_slist_t *sl, size_t elem_size, bcont_alloc_t *alloc);
BCONT_API void                bcont_slist_destroy(bcont_slist_t *sl);
BCONT_API void                bcont_slist_clear(bcont_slist_t *sl);
BCONT_API size_t              bcont_slist_size(const bcont_slist_t *sl);
BCONT_API bcont_slist_node_t *bcont_slist_first(const bcont_slist_t *sl);
BCONT_API bcont_slist_node_t *bcont_slist_next(const bcont_slist_node_t *node);
BCONT_API void               *bcont_slist_data(bcont_slist_node_t *node);
BCONT_API bcont_slist_node_t *bcont_slist_push_front(bcont_slist_t *sl, const void *elem);
BCONT_API bool                bcont_slist_pop_front(bcont_slist_t *sl, void *out_elem);
BCONT_API bcont_slist_node_t *bcont_slist_insert_after(bcont_slist_t *sl, bcont_slist_node_t *pos, const void *elem);
BCONT_API bool                bcont_slist_erase_after(bcont_slist_t *sl, bcont_slist_node_t *pos);
BCONT_API void                bcont_slist_reverse(bcont_slist_t *sl);
BCONT_API void                bcont_slist_sort(bcont_slist_t *sl, bcont_cmp_fn cmp, void *ctx);

/* =========================================================================
 * 4. Associative Containers: Flat Map/Set & Red-Black Tree Map/Set
 *    Pass `val_size == 0` for set / multiset, `val_size > 0` for map / multimap.
 *    Pass `allow_multi == true` for multiset / multimap.
 * ========================================================================= */
/* 4a. flat_map / flat_set / flat_multimap / flat_multiset (bcont_flat_map_t) */
typedef struct bcont_flat_map {
    bcont_vec_t  storage;
    size_t       key_size;
    size_t       val_size;
    size_t       val_offset;
    size_t       stride;
    bcont_cmp_fn cmp;
    void        *cmp_ctx;
    bool         allow_multi;
} bcont_flat_map_t;

BCONT_API bool   bcont_flat_map_init(bcont_flat_map_t *fm, size_t key_size, size_t val_size, bcont_cmp_fn cmp, void *cmp_ctx, bool allow_multi, bcont_alloc_t *alloc);
BCONT_API void   bcont_flat_map_destroy(bcont_flat_map_t *fm);
BCONT_API void   bcont_flat_map_clear(bcont_flat_map_t *fm);
BCONT_API size_t bcont_flat_map_size(const bcont_flat_map_t *fm);
BCONT_API bool   bcont_flat_map_reserve(bcont_flat_map_t *fm, size_t cap);
BCONT_API bool   bcont_flat_map_insert(bcont_flat_map_t *fm, const void *key, const void *val, bool *out_inserted);
BCONT_API bool   bcont_flat_map_insert_or_assign(bcont_flat_map_t *fm, const void *key, const void *val, bool *out_inserted);
BCONT_API void  *bcont_flat_map_get(const bcont_flat_map_t *fm, const void *key); /* Returns value ptr (or key ptr for set), NULL if missing */
BCONT_API bool   bcont_flat_map_contains(const bcont_flat_map_t *fm, const void *key);
BCONT_API size_t bcont_flat_map_count(const bcont_flat_map_t *fm, const void *key);
BCONT_API size_t bcont_flat_map_lower_bound(const bcont_flat_map_t *fm, const void *key);
BCONT_API size_t bcont_flat_map_upper_bound(const bcont_flat_map_t *fm, const void *key);
BCONT_API size_t bcont_flat_map_index_of(const bcont_flat_map_t *fm, const void *key); /* Boost flat_map::index_of */
BCONT_API const void *bcont_flat_map_nth_key(const bcont_flat_map_t *fm, size_t idx);  /* Boost flat_map::nth      */
BCONT_API void       *bcont_flat_map_nth_val(const bcont_flat_map_t *fm, size_t idx);
BCONT_API size_t      bcont_flat_map_erase_key(bcont_flat_map_t *fm, const void *key);
BCONT_API bool        bcont_flat_map_erase_at(bcont_flat_map_t *fm, size_t idx);

/* 4b. Red-Black Tree map / set / multimap / multiset (bcont_tree_map_t) */
typedef struct bcont_tree_node {
    struct bcont_tree_node *parent;
    struct bcont_tree_node *left;
    struct bcont_tree_node *right;
    uint8_t                 is_red;
} bcont_tree_node_t;

typedef struct bcont_tree_map {
    bcont_tree_node_t *root;
    size_t             size;
    size_t             key_size;
    size_t             val_size;
    size_t             key_offset;
    size_t             val_offset;
    size_t             node_bytes;
    bcont_cmp_fn       cmp;
    void              *cmp_ctx;
    bcont_alloc_t     *alloc;
    bool               allow_multi;
} bcont_tree_map_t;

BCONT_API bool               bcont_tree_map_init(bcont_tree_map_t *tm, size_t key_size, size_t val_size, bcont_cmp_fn cmp, void *cmp_ctx, bool allow_multi, bcont_alloc_t *alloc);
BCONT_API void               bcont_tree_map_destroy(bcont_tree_map_t *tm);
BCONT_API void               bcont_tree_map_clear(bcont_tree_map_t *tm);
BCONT_API size_t             bcont_tree_map_size(const bcont_tree_map_t *tm);
BCONT_API bcont_tree_node_t *bcont_tree_map_insert(bcont_tree_map_t *tm, const void *key, const void *val, bool *out_inserted);
BCONT_API bcont_tree_node_t *bcont_tree_map_insert_or_assign(bcont_tree_map_t *tm, const void *key, const void *val, bool *out_inserted);
BCONT_API bcont_tree_node_t *bcont_tree_map_find_node(const bcont_tree_map_t *tm, const void *key);
BCONT_API void              *bcont_tree_map_get(const bcont_tree_map_t *tm, const void *key);
BCONT_API bool               bcont_tree_map_contains(const bcont_tree_map_t *tm, const void *key);
BCONT_API size_t             bcont_tree_map_count(const bcont_tree_map_t *tm, const void *key);
BCONT_API bcont_tree_node_t *bcont_tree_map_lower_bound(const bcont_tree_map_t *tm, const void *key);
BCONT_API bcont_tree_node_t *bcont_tree_map_upper_bound(const bcont_tree_map_t *tm, const void *key);
BCONT_API bcont_tree_node_t *bcont_tree_map_first(const bcont_tree_map_t *tm);
BCONT_API bcont_tree_node_t *bcont_tree_map_last(const bcont_tree_map_t *tm);
BCONT_API bcont_tree_node_t *bcont_tree_map_next(const bcont_tree_node_t *node);
BCONT_API bcont_tree_node_t *bcont_tree_map_prev(const bcont_tree_node_t *node);
BCONT_API const void        *bcont_tree_map_node_key(const bcont_tree_map_t *tm, const bcont_tree_node_t *node);
BCONT_API void              *bcont_tree_map_node_val(const bcont_tree_map_t *tm, bcont_tree_node_t *node);
BCONT_API void               bcont_tree_map_erase_node(bcont_tree_map_t *tm, bcont_tree_node_t *node);
BCONT_API size_t             bcont_tree_map_erase_key(bcont_tree_map_t *tm, const void *key);
BCONT_API bool               bcont_tree_map_verify_rb(const bcont_tree_map_t *tm);

#ifdef __cplusplus
}
#endif

#endif /* BCONT_H_INCLUDED */

#ifdef BCONT_IMPLEMENTATION
#ifndef BCONT_IMPLEMENTATION_INCLUDED
#define BCONT_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BCONT_AMALGAMATED 1

/* --- Begin bcont_internal.h --- */
/*
 * bcont_internal.h - Internal allocator & memory helpers for c/container
 */

#ifndef BCONT_INTERNAL_H_INCLUDED
#define BCONT_INTERNAL_H_INCLUDED

#include <stdlib.h>
#include <string.h>

#ifndef BCONT_INTERNAL
#  if defined(BCONT_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BCONT_INTERNAL static __attribute__((unused))
#    else
#      define BCONT_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BCONT_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BCONT_INTERNAL
#  endif
#endif

#define BCONT_PRIV_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

static inline size_t bc_align_up(size_t n, size_t align) {
    if (align < sizeof(void *)) align = sizeof(void *);
    /* Round non-power-of-two alignments up conservatively if ever passed */
    if ((align & (align - 1u)) != 0) {
        size_t p = sizeof(void *);
        while (p < align) p <<= 1u;
        align = p;
    }
    return (n + (align - 1u)) & ~(align - 1u);
}

static inline size_t bc_align_ptr(size_t n) {
    return bc_align_up(n, BCONT_PRIV_DEFAULT_ALIGN);
}

static inline bcont_alloc_t *bc_resolve_alloc(bcont_alloc_t *a) {
    return a ? a : bcont_default_alloc();
}

static inline void *bc_alloc_aligned(bcont_alloc_t *a, size_t bytes, size_t align) {
    if (bytes == 0) bytes = 1u;
    if (align == 0) align = BCONT_PRIV_DEFAULT_ALIGN;
    return a->alloc_fn(bytes, align, a->ctx);
}

static inline void *bc_alloc(bcont_alloc_t *a, size_t bytes) {
    return bc_alloc_aligned(a, bytes, BCONT_PRIV_DEFAULT_ALIGN);
}

static inline void bc_free_aligned(bcont_alloc_t *a, void *ptr, size_t bytes, size_t align) {
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    if (align == 0) align = BCONT_PRIV_DEFAULT_ALIGN;
    a->free_fn(ptr, bytes, align, a->ctx);
}

static inline void bc_free(bcont_alloc_t *a, void *ptr, size_t bytes) {
    bc_free_aligned(a, ptr, bytes, BCONT_PRIV_DEFAULT_ALIGN);
}

#endif /* BCONT_INTERNAL_H_INCLUDED */
/* --- End bcont_internal.h --- */

/* --- Begin bcont_pmr.c --- */
/*
 * bcont_pmr.c - Polymorphic memory resources & built-in comparators
 *
 * Mirrors Boost.Container <boost/container/pmr/...>:
 *   - new_delete_resource (bcont_default_alloc)
 *   - null_memory_resource (bcont_null_alloc)
 *   - monotonic_buffer_resource (bcont_monotonic_t)
 *   - unsynchronized_pool_resource (bcont_pool_t)
 */


/* -------------------------------------------------------------------------
 * Built-in Comparators
 * ------------------------------------------------------------------------- */
BCONT_API int bcont_cmp_i32(const void *a, const void *b, void *ctx) {
    (void)ctx;
    int32_t x = *(const int32_t *)a;
    int32_t y = *(const int32_t *)b;
    return (x < y) ? -1 : (x > y ? 1 : 0);
}

BCONT_API int bcont_cmp_i64(const void *a, const void *b, void *ctx) {
    (void)ctx;
    int64_t x = *(const int64_t *)a;
    int64_t y = *(const int64_t *)b;
    return (x < y) ? -1 : (x > y ? 1 : 0);
}

BCONT_API int bcont_cmp_u64(const void *a, const void *b, void *ctx) {
    (void)ctx;
    uint64_t x = *(const uint64_t *)a;
    uint64_t y = *(const uint64_t *)b;
    return (x < y) ? -1 : (x > y ? 1 : 0);
}

BCONT_API int bcont_cmp_cstr(const void *a, const void *b, void *ctx) {
    (void)ctx;
    const char *sa = *(const char *const *)a;
    const char *sb = *(const char *const *)b;
    if (!sa && !sb) return 0;
    if (!sa) return -1;
    if (!sb) return 1;
    return strcmp(sa, sb);
}

/* -------------------------------------------------------------------------
 * Default (new_delete) & Null Memory Resources
 * ------------------------------------------------------------------------- */
static void *bc_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0) bytes = 1u;
    if (align <= 16u) {
        return malloc(bytes);
    }
    /* Over-allocate with header storing raw pointer for arbitrary >16 alignment */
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

static void bc_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) return;
    if (align <= 16u) {
        free(ptr);
    } else {
        free(((void **)ptr)[-1]);
    }
}

static void *bc_null_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)align;
    (void)ctx;
    return NULL;
}

static void bc_null_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)ptr;
    (void)bytes;
    (void)align;
    (void)ctx;
}

static bcont_alloc_t g_default_alloc = { bc_default_alloc_fn, bc_default_free_fn, NULL };
static bcont_alloc_t g_null_alloc    = { bc_null_alloc_fn,    bc_null_free_fn,    NULL };

BCONT_API bcont_alloc_t *bcont_default_alloc(void) { return &g_default_alloc; }
BCONT_API bcont_alloc_t *bcont_null_alloc(void)    { return &g_null_alloc; }

/* -------------------------------------------------------------------------
 * monotonic_buffer_resource (bcont_monotonic_t)
 * ------------------------------------------------------------------------- */
struct bcont_mono_chunk {
    struct bcont_mono_chunk *next;
    size_t                   total_alloc_bytes;
    size_t                   alloc_align;
    size_t                   cap;
    size_t                   used;
};

static void *bc_mono_try_suballoc(unsigned char *base, size_t cap, size_t *io_used, size_t bytes, size_t align) {
    uintptr_t cur = (uintptr_t)(base + *io_used);
    uintptr_t aligned = (cur + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    size_t pad = (size_t)(aligned - cur);
    if (*io_used + pad + bytes > cap) return NULL;
    *io_used += pad + bytes;
    return (void *)aligned;
}

static void *bc_mono_alloc_fn(size_t bytes, size_t align, void *ctx) {
    bcont_monotonic_t *m = (bcont_monotonic_t *)ctx;
    if (bytes == 0) bytes = 1u;
    if (align < BCONT_PRIV_DEFAULT_ALIGN) align = BCONT_PRIV_DEFAULT_ALIGN;
    if ((align & (align - 1u)) != 0) {
        size_t p = BCONT_PRIV_DEFAULT_ALIGN;
        while (p < align) p <<= 1u;
        align = p;
    }

    /* 1. Try initial caller-supplied buffer first */
    if (m->init_buf) {
        void *p = bc_mono_try_suballoc(m->init_buf, m->init_cap, &m->init_used, bytes, align);
        if (p) return p;
    }

    /* 2. Try current active chunk */
    size_t hdr_sz = bc_align_ptr(sizeof(bcont_mono_chunk_t));
    if (m->chunks) {
        unsigned char *base = (unsigned char *)m->chunks + hdr_sz;
        void *p = bc_mono_try_suballoc(base, m->chunks->cap, &m->chunks->used, bytes, align);
        if (p) return p;
    }

    /* 3. Request new chunk from upstream allocator */
    size_t payload_cap = m->next_chunk_sz;
    if (payload_cap < bytes + align) payload_cap = bytes + align;
    size_t total = hdr_sz + payload_cap;

    bcont_mono_chunk_t *ch = (bcont_mono_chunk_t *)bc_alloc_aligned(m->upstream, total, BCONT_PRIV_DEFAULT_ALIGN);
    if (!ch) return NULL;
    ch->next = m->chunks;
    ch->total_alloc_bytes = total;
    ch->alloc_align = BCONT_PRIV_DEFAULT_ALIGN;
    ch->cap = payload_cap;
    ch->used = 0;
    m->chunks = ch;

    if (m->next_chunk_sz < (1u << 20)) {
        m->next_chunk_sz = payload_cap * 2u;
    }
    unsigned char *base = (unsigned char *)ch + hdr_sz;
    return bc_mono_try_suballoc(base, ch->cap, &ch->used, bytes, align);
}

static void bc_mono_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    /* Monotonic buffer resource no-ops individual deallocations */
    (void)ptr;
    (void)bytes;
    (void)align;
    (void)ctx;
}

BCONT_API void bcont_monotonic_init(
    bcont_monotonic_t *m,
    void              *initial_buf,
    size_t             initial_size,
    bcont_alloc_t     *upstream)
{
    if (!m) return;
    m->as_alloc.alloc_fn = bc_mono_alloc_fn;
    m->as_alloc.free_fn  = bc_mono_free_fn;
    m->as_alloc.ctx      = m;
    m->init_buf          = (unsigned char *)initial_buf;
    m->init_cap          = initial_buf ? initial_size : 0;
    m->init_used         = 0;
    m->chunks            = NULL;
    m->next_chunk_sz     = (initial_size >= 256u) ? (initial_size * 2u) : 1024u;
    m->upstream          = bc_resolve_alloc(upstream);
}

BCONT_API bcont_alloc_t *bcont_monotonic_alloc(bcont_monotonic_t *m) {
    return m ? &m->as_alloc : NULL;
}

BCONT_API void bcont_monotonic_release(bcont_monotonic_t *m) {
    if (!m) return;
    bcont_mono_chunk_t *ch = m->chunks;
    while (ch) {
        bcont_mono_chunk_t *next = ch->next;
        bc_free_aligned(m->upstream, ch, ch->total_alloc_bytes, ch->alloc_align);
        ch = next;
    }
    m->chunks = NULL;
    m->init_used = 0;
}

BCONT_API void bcont_monotonic_destroy(bcont_monotonic_t *m) {
    bcont_monotonic_release(m);
}

/* -------------------------------------------------------------------------
 * unsynchronized_pool_resource (bcont_pool_t)
 *   Size classes: 16, 32, 64, 128, 256, 512, 1024, 2048; >2048 -> upstream.
 * ------------------------------------------------------------------------- */
static int bc_pool_class(size_t bytes, size_t *out_class_sz) {
    size_t cls = 16u;
    for (int i = 0; i < BCONT_POOL_NUM_CLASSES; ++i) {
        if (bytes <= cls) {
            *out_class_sz = cls;
            return i;
        }
        cls <<= 1u;
    }
    return -1;
}

static void *bc_pool_alloc_fn(size_t bytes, size_t align, void *ctx) {
    bcont_pool_t *pool = (bcont_pool_t *)ctx;
    size_t req = (bytes > align) ? bytes : align;
    size_t cls_sz = 0;
    int idx = bc_pool_class(req > 0 ? req : 1u, &cls_sz);
    if (idx < 0) {
        return bc_alloc_aligned(pool->upstream, bytes, align);
    }
    if (pool->free_lists[idx]) {
        void *blk = pool->free_lists[idx];
        pool->free_lists[idx] = *(void **)blk;
        return blk;
    }
    return bc_alloc_aligned(bcont_monotonic_alloc(&pool->arena), cls_sz, cls_sz);
}

static void bc_pool_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    if (!ptr) return;
    bcont_pool_t *pool = (bcont_pool_t *)ctx;
    size_t req = (bytes > align) ? bytes : align;
    size_t cls_sz = 0;
    int idx = bc_pool_class(req > 0 ? req : 1u, &cls_sz);
    if (idx < 0) {
        bc_free_aligned(pool->upstream, ptr, bytes, align);
        return;
    }
    *(void **)ptr = pool->free_lists[idx];
    pool->free_lists[idx] = ptr;
}

BCONT_API void bcont_pool_init(bcont_pool_t *pool, bcont_alloc_t *upstream) {
    if (!pool) return;
    pool->upstream = bc_resolve_alloc(upstream);
    pool->as_alloc.alloc_fn = bc_pool_alloc_fn;
    pool->as_alloc.free_fn  = bc_pool_free_fn;
    pool->as_alloc.ctx      = pool;
    memset(pool->free_lists, 0, sizeof(pool->free_lists));
    bcont_monotonic_init(&pool->arena, NULL, 4096u, pool->upstream);
}

BCONT_API bcont_alloc_t *bcont_pool_alloc(bcont_pool_t *pool) {
    return pool ? &pool->as_alloc : NULL;
}

BCONT_API void bcont_pool_release(bcont_pool_t *pool) {
    if (!pool) return;
    memset(pool->free_lists, 0, sizeof(pool->free_lists));
    bcont_monotonic_release(&pool->arena);
}

BCONT_API void bcont_pool_destroy(bcont_pool_t *pool) {
    bcont_pool_release(pool);
}
/* --- End bcont_pmr.c --- */

/* --- Begin bcont_vec.c --- */
/*
 * bcont_vec.c - Contiguous & specialized vectors + SSO string
 *
 * Mirrors Boost.Container:
 *   - vector, small_vector, static_vector, devector, stable_vector, string
 */


/* =========================================================================
 * 1. vector (bcont_vec_t)
 * ========================================================================= */
BCONT_API bool bcont_vec_init(bcont_vec_t *v, size_t elem_size, bcont_alloc_t *alloc) {
    if (!v || elem_size == 0) return false;
    v->data = NULL;
    v->size = 0;
    v->cap = 0;
    v->elem_size = elem_size;
    v->alloc = bc_resolve_alloc(alloc);
    return true;
}

BCONT_API void bcont_vec_destroy(bcont_vec_t *v) {
    if (!v) return;
    if (v->data) {
        bc_free(v->alloc, v->data, v->cap * v->elem_size);
    }
    v->data = NULL;
    v->size = 0;
    v->cap = 0;
}

BCONT_API void   bcont_vec_clear(bcont_vec_t *v)            { if (v) v->size = 0; }
BCONT_API size_t bcont_vec_size(const bcont_vec_t *v)       { return v ? v->size : 0; }
BCONT_API size_t bcont_vec_capacity(const bcont_vec_t *v)   { return v ? v->cap : 0; }
BCONT_API bool   bcont_vec_empty(const bcont_vec_t *v)      { return !v || v->size == 0; }
BCONT_API void  *bcont_vec_data(const bcont_vec_t *v)       { return v ? v->data : NULL; }

BCONT_API void *bcont_vec_at(const bcont_vec_t *v, size_t idx) {
    if (!v || idx >= v->size) return NULL;
    return v->data + idx * v->elem_size;
}

BCONT_API void *bcont_vec_front(const bcont_vec_t *v) {
    return (v && v->size > 0) ? v->data : NULL;
}

BCONT_API void *bcont_vec_back(const bcont_vec_t *v) {
    return (v && v->size > 0) ? (v->data + (v->size - 1u) * v->elem_size) : NULL;
}

BCONT_API bool bcont_vec_reserve(bcont_vec_t *v, size_t new_cap) {
    if (!v) return false;
    if (new_cap <= v->cap) return true;
    unsigned char *nd = (unsigned char *)bc_alloc(v->alloc, new_cap * v->elem_size);
    if (!nd) return false;
    if (v->size > 0 && v->data) {
        memcpy(nd, v->data, v->size * v->elem_size);
    }
    if (v->data) {
        bc_free(v->alloc, v->data, v->cap * v->elem_size);
    }
    v->data = nd;
    v->cap = new_cap;
    return true;
}

BCONT_API bool bcont_vec_shrink_to_fit(bcont_vec_t *v) {
    if (!v) return false;
    if (v->size == v->cap) return true;
    if (v->size == 0) {
        bc_free(v->alloc, v->data, v->cap * v->elem_size);
        v->data = NULL;
        v->cap = 0;
        return true;
    }
    unsigned char *nd = (unsigned char *)bc_alloc(v->alloc, v->size * v->elem_size);
    if (!nd) return false;
    memcpy(nd, v->data, v->size * v->elem_size);
    bc_free(v->alloc, v->data, v->cap * v->elem_size);
    v->data = nd;
    v->cap = v->size;
    return true;
}

BCONT_API bool bcont_vec_resize(bcont_vec_t *v, size_t new_size, const void *fill_elem) {
    if (!v) return false;
    if (new_size <= v->size) {
        v->size = new_size;
        return true;
    }
    if (new_size > v->cap) {
        size_t ncap = v->cap ? v->cap * 2u : 8u;
        if (ncap < new_size) ncap = new_size;
        if (!bcont_vec_reserve(v, ncap)) return false;
    }
    if (fill_elem) {
        for (size_t i = v->size; i < new_size; ++i) {
            memcpy(v->data + i * v->elem_size, fill_elem, v->elem_size);
        }
    } else {
        memset(v->data + v->size * v->elem_size, 0, (new_size - v->size) * v->elem_size);
    }
    v->size = new_size;
    return true;
}

BCONT_API bool bcont_vec_push_back(bcont_vec_t *v, const void *elem) {
    return bcont_vec_insert(v, v ? v->size : 0, elem, 1u);
}

BCONT_API bool bcont_vec_pop_back(bcont_vec_t *v, void *out_elem) {
    if (!v || v->size == 0) return false;
    v->size--;
    if (out_elem) memcpy(out_elem, v->data + v->size * v->elem_size, v->elem_size);
    return true;
}

BCONT_API bool bcont_vec_insert(bcont_vec_t *v, size_t idx, const void *elems, size_t count) {
    if (!v || idx > v->size || (count > 0 && !elems)) return false;
    if (count == 0) return true;

    /* Copy input temporarily if `elems` aliases inside `v->data` */
    unsigned char *alias_buf = NULL;
    if (v->data && (const unsigned char *)elems >= v->data &&
        (const unsigned char *)elems < v->data + v->cap * v->elem_size) {
        alias_buf = (unsigned char *)bc_alloc(v->alloc, count * v->elem_size);
        if (!alias_buf) return false;
        memcpy(alias_buf, elems, count * v->elem_size);
        elems = alias_buf;
    }

    if (v->size + count > v->cap) {
        size_t ncap = v->cap ? v->cap * 2u : 8u;
        while (ncap < v->size + count) ncap *= 2u;
        if (!bcont_vec_reserve(v, ncap)) {
            if (alias_buf) bc_free(v->alloc, alias_buf, count * v->elem_size);
            return false;
        }
    }

    if (idx < v->size) {
        memmove(v->data + (idx + count) * v->elem_size,
                v->data + idx * v->elem_size,
                (v->size - idx) * v->elem_size);
    }
    memcpy(v->data + idx * v->elem_size, elems, count * v->elem_size);
    v->size += count;

    if (alias_buf) bc_free(v->alloc, alias_buf, count * v->elem_size);
    return true;
}

BCONT_API bool bcont_vec_erase(bcont_vec_t *v, size_t idx, size_t count) {
    if (!v || idx > v->size || count > v->size - idx) return false;
    if (count == 0) return true;
    size_t tail = v->size - (idx + count);
    if (tail > 0) {
        memmove(v->data + idx * v->elem_size,
                v->data + (idx + count) * v->elem_size,
                tail * v->elem_size);
    }
    v->size -= count;
    return true;
}

/* =========================================================================
 * 2. small_vector (bcont_small_vec_t - SBO inline buffer + heap spillover)
 * ========================================================================= */
BCONT_API bool bcont_small_vec_init(
    bcont_small_vec_t *sv,
    size_t             elem_size,
    void              *inline_buf,
    size_t             inline_cap_elems,
    bcont_alloc_t     *alloc)
{
    if (!sv || elem_size == 0 || (inline_cap_elems > 0 && !inline_buf)) return false;
    sv->inline_buf = (unsigned char *)inline_buf;
    sv->inline_cap = inline_buf ? inline_cap_elems : 0;
    sv->data       = sv->inline_buf;
    sv->size       = 0;
    sv->cap        = sv->inline_cap;
    sv->elem_size  = elem_size;
    sv->alloc      = bc_resolve_alloc(alloc);
    return true;
}

BCONT_API void bcont_small_vec_destroy(bcont_small_vec_t *sv) {
    if (!sv) return;
    if (sv->data && sv->data != sv->inline_buf) {
        bc_free(sv->alloc, sv->data, sv->cap * sv->elem_size);
    }
    sv->data = sv->inline_buf;
    sv->cap  = sv->inline_cap;
    sv->size = 0;
}

BCONT_API void   bcont_small_vec_clear(bcont_small_vec_t *sv)            { if (sv) sv->size = 0; }
BCONT_API size_t bcont_small_vec_size(const bcont_small_vec_t *sv)       { return sv ? sv->size : 0; }
BCONT_API size_t bcont_small_vec_capacity(const bcont_small_vec_t *sv)   { return sv ? sv->cap : 0; }
BCONT_API bool   bcont_small_vec_is_inline(const bcont_small_vec_t *sv)  { return sv && sv->data == sv->inline_buf; }
BCONT_API void  *bcont_small_vec_data(const bcont_small_vec_t *sv)       { return sv ? sv->data : NULL; }

BCONT_API void *bcont_small_vec_at(const bcont_small_vec_t *sv, size_t idx) {
    if (!sv || idx >= sv->size) return NULL;
    return sv->data + idx * sv->elem_size;
}

BCONT_API bool bcont_small_vec_reserve(bcont_small_vec_t *sv, size_t new_cap) {
    if (!sv) return false;
    if (new_cap <= sv->cap) return true;
    unsigned char *nd = (unsigned char *)bc_alloc(sv->alloc, new_cap * sv->elem_size);
    if (!nd) return false;
    if (sv->size > 0 && sv->data) {
        memcpy(nd, sv->data, sv->size * sv->elem_size);
    }
    if (sv->data && sv->data != sv->inline_buf) {
        bc_free(sv->alloc, sv->data, sv->cap * sv->elem_size);
    }
    sv->data = nd;
    sv->cap  = new_cap;
    return true;
}

BCONT_API bool bcont_small_vec_shrink_to_fit(bcont_small_vec_t *sv) {
    if (!sv) return false;
    if (sv->data == sv->inline_buf) return true;
    if (sv->size <= sv->inline_cap) {
        /* Move back into inline SBO buffer! */
        if (sv->size > 0) {
            memcpy(sv->inline_buf, sv->data, sv->size * sv->elem_size);
        }
        bc_free(sv->alloc, sv->data, sv->cap * sv->elem_size);
        sv->data = sv->inline_buf;
        sv->cap  = sv->inline_cap;
        return true;
    }
    if (sv->size == sv->cap) return true;
    unsigned char *nd = (unsigned char *)bc_alloc(sv->alloc, sv->size * sv->elem_size);
    if (!nd) return false;
    memcpy(nd, sv->data, sv->size * sv->elem_size);
    bc_free(sv->alloc, sv->data, sv->cap * sv->elem_size);
    sv->data = nd;
    sv->cap  = sv->size;
    return true;
}

BCONT_API bool bcont_small_vec_insert(bcont_small_vec_t *sv, size_t idx, const void *elem) {
    if (!sv || !elem || idx > sv->size) return false;
    if (sv->size == sv->cap) {
        size_t ncap = sv->cap ? sv->cap * 2u : 8u;
        if (!bcont_small_vec_reserve(sv, ncap)) return false;
    }
    if (idx < sv->size) {
        memmove(sv->data + (idx + 1u) * sv->elem_size,
                sv->data + idx * sv->elem_size,
                (sv->size - idx) * sv->elem_size);
    }
    memcpy(sv->data + idx * sv->elem_size, elem, sv->elem_size);
    sv->size++;
    return true;
}

BCONT_API bool bcont_small_vec_push_back(bcont_small_vec_t *sv, const void *elem) {
    return bcont_small_vec_insert(sv, sv ? sv->size : 0, elem);
}

BCONT_API bool bcont_small_vec_pop_back(bcont_small_vec_t *sv, void *out_elem) {
    if (!sv || sv->size == 0) return false;
    sv->size--;
    if (out_elem) memcpy(out_elem, sv->data + sv->size * sv->elem_size, sv->elem_size);
    return true;
}

BCONT_API bool bcont_small_vec_erase(bcont_small_vec_t *sv, size_t idx) {
    if (!sv || idx >= sv->size) return false;
    if (idx + 1u < sv->size) {
        memmove(sv->data + idx * sv->elem_size,
                sv->data + (idx + 1u) * sv->elem_size,
                (sv->size - idx - 1u) * sv->elem_size);
    }
    sv->size--;
    return true;
}

/* =========================================================================
 * 3. static_vector (bcont_static_vec_t - zero heap fixed capacity)
 * ========================================================================= */
BCONT_API bool bcont_static_vec_init(bcont_static_vec_t *stv, size_t elem_size, void *storage_buf, size_t max_cap_elems) {
    if (!stv || elem_size == 0 || (max_cap_elems > 0 && !storage_buf)) return false;
    stv->buf       = (unsigned char *)storage_buf;
    stv->size      = 0;
    stv->max_cap   = max_cap_elems;
    stv->elem_size = elem_size;
    return true;
}

BCONT_API void   bcont_static_vec_clear(bcont_static_vec_t *stv)          { if (stv) stv->size = 0; }
BCONT_API size_t bcont_static_vec_size(const bcont_static_vec_t *stv)     { return stv ? stv->size : 0; }
BCONT_API size_t bcont_static_vec_capacity(const bcont_static_vec_t *stv) { return stv ? stv->max_cap : 0; }
BCONT_API bool   bcont_static_vec_full(const bcont_static_vec_t *stv)     { return stv && stv->size == stv->max_cap; }
BCONT_API void  *bcont_static_vec_data(const bcont_static_vec_t *stv)     { return stv ? stv->buf : NULL; }

BCONT_API void *bcont_static_vec_at(const bcont_static_vec_t *stv, size_t idx) {
    if (!stv || idx >= stv->size) return NULL;
    return stv->buf + idx * stv->elem_size;
}

BCONT_API bool bcont_static_vec_insert(bcont_static_vec_t *stv, size_t idx, const void *elem) {
    if (!stv || !elem || idx > stv->size || stv->size >= stv->max_cap) return false;
    if (idx < stv->size) {
        memmove(stv->buf + (idx + 1u) * stv->elem_size,
                stv->buf + idx * stv->elem_size,
                (stv->size - idx) * stv->elem_size);
    }
    memcpy(stv->buf + idx * stv->elem_size, elem, stv->elem_size);
    stv->size++;
    return true;
}

BCONT_API bool bcont_static_vec_push_back(bcont_static_vec_t *stv, const void *elem) {
    return bcont_static_vec_insert(stv, stv ? stv->size : 0, elem);
}

BCONT_API bool bcont_static_vec_pop_back(bcont_static_vec_t *stv, void *out_elem) {
    if (!stv || stv->size == 0) return false;
    stv->size--;
    if (out_elem) memcpy(out_elem, stv->buf + stv->size * stv->elem_size, stv->elem_size);
    return true;
}

BCONT_API bool bcont_static_vec_erase(bcont_static_vec_t *stv, size_t idx) {
    if (!stv || idx >= stv->size) return false;
    if (idx + 1u < stv->size) {
        memmove(stv->buf + idx * stv->elem_size,
                stv->buf + (idx + 1u) * stv->elem_size,
                (stv->size - idx - 1u) * stv->elem_size);
    }
    stv->size--;
    return true;
}

/* =========================================================================
 * 4. devector (bcont_devector_t - double-ended contiguous vector)
 * ========================================================================= */
BCONT_API bool bcont_devector_init(bcont_devector_t *dv, size_t elem_size, bcont_alloc_t *alloc) {
    if (!dv || elem_size == 0) return false;
    dv->buf = NULL;
    dv->cap = 0;
    dv->front_idx = 0;
    dv->size = 0;
    dv->elem_size = elem_size;
    dv->alloc = bc_resolve_alloc(alloc);
    return true;
}

BCONT_API void bcont_devector_destroy(bcont_devector_t *dv) {
    if (!dv) return;
    if (dv->buf) bc_free(dv->alloc, dv->buf, dv->cap * dv->elem_size);
    dv->buf = NULL;
    dv->cap = 0;
    dv->front_idx = 0;
    dv->size = 0;
}

BCONT_API void bcont_devector_clear(bcont_devector_t *dv) {
    if (!dv) return;
    dv->size = 0;
    dv->front_idx = dv->cap / 2u;
}

BCONT_API size_t bcont_devector_size(const bcont_devector_t *dv) {
    return dv ? dv->size : 0;
}

BCONT_API size_t bcont_devector_front_free_capacity(const bcont_devector_t *dv) {
    return dv ? dv->front_idx : 0;
}

BCONT_API size_t bcont_devector_back_free_capacity(const bcont_devector_t *dv) {
    return dv ? (dv->cap - (dv->front_idx + dv->size)) : 0;
}

BCONT_API void *bcont_devector_data(const bcont_devector_t *dv) {
    if (!dv || !dv->buf) return NULL;
    return dv->buf + dv->front_idx * dv->elem_size;
}

BCONT_API void *bcont_devector_at(const bcont_devector_t *dv, size_t idx) {
    if (!dv || idx >= dv->size) return NULL;
    return dv->buf + (dv->front_idx + idx) * dv->elem_size;
}

static bool bc_devector_grow_or_recenter(bcont_devector_t *dv, bool need_front) {
    /* If slack >= size exists on the opposite side, recenter in-place without allocation */
    if (dv->cap > dv->size + 1u) {
        size_t free_total = dv->cap - dv->size;
        size_t new_front  = need_front ? ((free_total + 1u) / 2u) : (free_total / 2u);
        if ((need_front && new_front > 0) || (!need_front && new_front + dv->size < dv->cap)) {
            if (dv->size > 0) {
                memmove(dv->buf + new_front * dv->elem_size,
                        dv->buf + dv->front_idx * dv->elem_size,
                        dv->size * dv->elem_size);
            }
            dv->front_idx = new_front;
            return true;
        }
    }

    size_t ncap = dv->cap ? dv->cap * 2u : 16u;
    unsigned char *nb = (unsigned char *)bc_alloc(dv->alloc, ncap * dv->elem_size);
    if (!nb) return false;

    size_t free_total = ncap - dv->size;
    size_t new_front  = need_front ? ((free_total + 1u) / 2u) : (free_total / 2u);
    if (dv->size > 0 && dv->buf) {
        memcpy(nb + new_front * dv->elem_size,
               dv->buf + dv->front_idx * dv->elem_size,
               dv->size * dv->elem_size);
    }
    if (dv->buf) bc_free(dv->alloc, dv->buf, dv->cap * dv->elem_size);
    dv->buf = nb;
    dv->cap = ncap;
    dv->front_idx = new_front;
    return true;
}

BCONT_API bool bcont_devector_push_front(bcont_devector_t *dv, const void *elem) {
    if (!dv || !elem) return false;
    if (dv->front_idx == 0) {
        if (!bc_devector_grow_or_recenter(dv, true)) return false;
    }
    dv->front_idx--;
    memcpy(dv->buf + dv->front_idx * dv->elem_size, elem, dv->elem_size);
    dv->size++;
    return true;
}

BCONT_API bool bcont_devector_push_back(bcont_devector_t *dv, const void *elem) {
    if (!dv || !elem) return false;
    if (dv->front_idx + dv->size >= dv->cap) {
        if (!bc_devector_grow_or_recenter(dv, false)) return false;
    }
    memcpy(dv->buf + (dv->front_idx + dv->size) * dv->elem_size, elem, dv->elem_size);
    dv->size++;
    return true;
}

BCONT_API bool bcont_devector_pop_front(bcont_devector_t *dv, void *out_elem) {
    if (!dv || dv->size == 0) return false;
    if (out_elem) memcpy(out_elem, dv->buf + dv->front_idx * dv->elem_size, dv->elem_size);
    dv->front_idx++;
    dv->size--;
    return true;
}

BCONT_API bool bcont_devector_pop_back(bcont_devector_t *dv, void *out_elem) {
    if (!dv || dv->size == 0) return false;
    dv->size--;
    if (out_elem) memcpy(out_elem, dv->buf + (dv->front_idx + dv->size) * dv->elem_size, dv->elem_size);
    return true;
}

/* =========================================================================
 * 5. stable_vector (bcont_stable_vec_t - O(1) random access + pointer stability)
 * ========================================================================= */
BCONT_API bool bcont_stable_vec_init(bcont_stable_vec_t *sv, size_t elem_size, bcont_alloc_t *alloc) {
    if (!sv || elem_size == 0) return false;
    sv->slots = NULL;
    sv->size = 0;
    sv->cap = 0;
    sv->elem_size = elem_size;
    sv->alloc = bc_resolve_alloc(alloc);
    return true;
}

BCONT_API void bcont_stable_vec_clear(bcont_stable_vec_t *sv) {
    if (!sv) return;
    for (size_t i = 0; i < sv->size; ++i) {
        bc_free(sv->alloc, sv->slots[i], sv->elem_size);
    }
    sv->size = 0;
}

BCONT_API void bcont_stable_vec_destroy(bcont_stable_vec_t *sv) {
    if (!sv) return;
    bcont_stable_vec_clear(sv);
    if (sv->slots) {
        bc_free(sv->alloc, sv->slots, sv->cap * sizeof(void *));
    }
    sv->slots = NULL;
    sv->cap = 0;
}

BCONT_API size_t bcont_stable_vec_size(const bcont_stable_vec_t *sv) {
    return sv ? sv->size : 0;
}

BCONT_API void *bcont_stable_vec_at(const bcont_stable_vec_t *sv, size_t idx) {
    if (!sv || idx >= sv->size) return NULL;
    return sv->slots[idx];
}

BCONT_API bool bcont_stable_vec_reserve(bcont_stable_vec_t *sv, size_t new_cap) {
    if (!sv) return false;
    if (new_cap <= sv->cap) return true;
    void **ns = (void **)bc_alloc(sv->alloc, new_cap * sizeof(void *));
    if (!ns) return false;
    if (sv->size > 0 && sv->slots) {
        memcpy(ns, sv->slots, sv->size * sizeof(void *));
    }
    if (sv->slots) {
        bc_free(sv->alloc, sv->slots, sv->cap * sizeof(void *));
    }
    sv->slots = ns;
    sv->cap = new_cap;
    return true;
}

BCONT_API void *bcont_stable_vec_insert(bcont_stable_vec_t *sv, size_t idx, const void *elem) {
    if (!sv || !elem || idx > sv->size) return NULL;
    if (sv->size == sv->cap) {
        size_t ncap = sv->cap ? sv->cap * 2u : 8u;
        if (!bcont_stable_vec_reserve(sv, ncap)) return NULL;
    }
    void *node = bc_alloc(sv->alloc, sv->elem_size);
    if (!node) return NULL;
    memcpy(node, elem, sv->elem_size);

    if (idx < sv->size) {
        memmove(&sv->slots[idx + 1u], &sv->slots[idx], (sv->size - idx) * sizeof(void *));
    }
    sv->slots[idx] = node;
    sv->size++;
    return node;
}

BCONT_API void *bcont_stable_vec_push_back(bcont_stable_vec_t *sv, const void *elem) {
    return bcont_stable_vec_insert(sv, sv ? sv->size : 0, elem);
}

BCONT_API bool bcont_stable_vec_pop_back(bcont_stable_vec_t *sv, void *out_elem) {
    if (!sv || sv->size == 0) return false;
    sv->size--;
    if (out_elem) memcpy(out_elem, sv->slots[sv->size], sv->elem_size);
    bc_free(sv->alloc, sv->slots[sv->size], sv->elem_size);
    return true;
}

BCONT_API bool bcont_stable_vec_erase(bcont_stable_vec_t *sv, size_t idx) {
    if (!sv || idx >= sv->size) return false;
    bc_free(sv->alloc, sv->slots[idx], sv->elem_size);
    if (idx + 1u < sv->size) {
        memmove(&sv->slots[idx], &sv->slots[idx + 1u], (sv->size - idx - 1u) * sizeof(void *));
    }
    sv->size--;
    return true;
}

/* =========================================================================
 * 6. string with Small String Optimization (bcont_string_t)
 * ========================================================================= */
static inline char *bc_str_mut(bcont_string_t *s) {
    return s->is_heap ? s->heap_ptr : s->sso_buf;
}

BCONT_API void bcont_string_init(bcont_string_t *s, bcont_alloc_t *alloc) {
    if (!s) return;
    s->alloc = bc_resolve_alloc(alloc);
    s->len = 0;
    s->heap_cap = 0;
    s->heap_ptr = NULL;
    s->sso_buf[0] = '\0';
    s->is_heap = false;
}

BCONT_API bool bcont_string_from(bcont_string_t *s, const char *cstr, bcont_alloc_t *alloc) {
    bcont_string_init(s, alloc);
    return bcont_string_assign(s, cstr ? cstr : "");
}

BCONT_API void bcont_string_destroy(bcont_string_t *s) {
    if (!s) return;
    if (s->is_heap && s->heap_ptr) {
        bc_free(s->alloc, s->heap_ptr, s->heap_cap + 1u);
    }
    s->heap_ptr = NULL;
    s->heap_cap = 0;
    s->len = 0;
    s->sso_buf[0] = '\0';
    s->is_heap = false;
}

BCONT_API void bcont_string_clear(bcont_string_t *s) {
    if (!s) return;
    s->len = 0;
    bc_str_mut(s)[0] = '\0';
}

BCONT_API const char *bcont_string_c_str(const bcont_string_t *s) {
    if (!s) return "";
    return s->is_heap ? s->heap_ptr : s->sso_buf;
}

BCONT_API size_t bcont_string_len(const bcont_string_t *s) {
    return s ? s->len : 0;
}

BCONT_API size_t bcont_string_capacity(const bcont_string_t *s) {
    if (!s) return 0;
    return s->is_heap ? s->heap_cap : BCONT_SSO_CAP;
}

BCONT_API bool bcont_string_is_sso(const bcont_string_t *s) {
    return s && !s->is_heap;
}

static bool bc_str_reserve(bcont_string_t *s, size_t need_len) {
    size_t cur_cap = bcont_string_capacity(s);
    if (need_len <= cur_cap) return true;

    size_t ncap = cur_cap * 2u;
    if (ncap < need_len) ncap = need_len;

    char *nb = (char *)bc_alloc(s->alloc, ncap + 1u);
    if (!nb) return false;
    if (s->len > 0) memcpy(nb, bcont_string_c_str(s), s->len);
    nb[s->len] = '\0';

    if (s->is_heap && s->heap_ptr) {
        bc_free(s->alloc, s->heap_ptr, s->heap_cap + 1u);
    }
    s->heap_ptr = nb;
    s->heap_cap = ncap;
    s->is_heap  = true;
    return true;
}

BCONT_API bool bcont_string_assign(bcont_string_t *s, const char *cstr) {
    if (!s) return false;
    if (!cstr) cstr = "";
    size_t n = strlen(cstr);
    s->len = 0;
    if (!bc_str_reserve(s, n)) return false;
    char *dst = bc_str_mut(s);
    if (n > 0) memmove(dst, cstr, n);
    dst[n] = '\0';
    s->len = n;
    return true;
}

BCONT_API bool bcont_string_append_n(bcont_string_t *s, const char *data, size_t n) {
    if (!s || (n > 0 && !data)) return false;
    if (n == 0) return true;
    if (!bc_str_reserve(s, s->len + n)) return false;
    char *dst = bc_str_mut(s);
    memcpy(dst + s->len, data, n);
    s->len += n;
    dst[s->len] = '\0';
    return true;
}

BCONT_API bool bcont_string_append(bcont_string_t *s, const char *cstr) {
    if (!cstr) return true;
    return bcont_string_append_n(s, cstr, strlen(cstr));
}

BCONT_API bool bcont_string_insert(bcont_string_t *s, size_t pos, const char *cstr) {
    if (!s || pos > s->len || !cstr) return false;
    size_t n = strlen(cstr);
    if (n == 0) return true;
    if (!bc_str_reserve(s, s->len + n)) return false;
    char *dst = bc_str_mut(s);
    if (pos < s->len) {
        memmove(dst + pos + n, dst + pos, s->len - pos);
    }
    memcpy(dst + pos, cstr, n);
    s->len += n;
    dst[s->len] = '\0';
    return true;
}

BCONT_API bool bcont_string_erase(bcont_string_t *s, size_t pos, size_t count) {
    if (!s || pos > s->len) return false;
    if (count > s->len - pos) count = s->len - pos;
    if (count == 0) return true;
    char *dst = bc_str_mut(s);
    size_t tail = s->len - (pos + count);
    if (tail > 0) memmove(dst + pos, dst + pos + count, tail);
    s->len -= count;
    dst[s->len] = '\0';
    return true;
}

BCONT_API size_t bcont_string_find(const bcont_string_t *s, const char *needle, size_t start_pos) {
    if (!s || !needle || start_pos > s->len) return BCONT_NPOS;
    const char *hay = bcont_string_c_str(s);
    const char *hit = strstr(hay + start_pos, needle);
    return hit ? (size_t)(hit - hay) : BCONT_NPOS;
}

BCONT_API bool bcont_string_shrink_to_fit(bcont_string_t *s) {
    if (!s || !s->is_heap) return true;
    if (s->len <= BCONT_SSO_CAP) {
        if (s->len > 0) memcpy(s->sso_buf, s->heap_ptr, s->len);
        s->sso_buf[s->len] = '\0';
        bc_free(s->alloc, s->heap_ptr, s->heap_cap + 1u);
        s->heap_ptr = NULL;
        s->heap_cap = 0;
        s->is_heap = false;
        return true;
    }
    if (s->len == s->heap_cap) return true;
    char *nb = (char *)bc_alloc(s->alloc, s->len + 1u);
    if (!nb) return false;
    memcpy(nb, s->heap_ptr, s->len + 1u);
    bc_free(s->alloc, s->heap_ptr, s->heap_cap + 1u);
    s->heap_ptr = nb;
    s->heap_cap = s->len;
    return true;
}
/* --- End bcont_vec.c --- */

/* --- Begin bcont_list_deque.c --- */
/*
 * bcont_list_deque.c - Segmented deque, doubly-linked list & singly-linked slist
 *
 * Mirrors Boost.Container:
 *   - boost/container/deque.hpp (chunked block-map preserving element addresses on push)
 *   - boost/container/list.hpp  (O(1) splice, reverse, in-place O(N log N) merge sort)
 *   - boost/container/slist.hpp (minimal 1-pointer singly-linked list + merge sort)
 */


/* =========================================================================
 * 1. Segmented Block-Map Deque (bcont_deque_t)
 * ========================================================================= */
BCONT_API bool bcont_deque_init(bcont_deque_t *dq, size_t elem_size, bcont_alloc_t *alloc) {
    if (!dq || elem_size == 0) return false;
    memset(dq, 0, sizeof(*dq));
    dq->elem_size = elem_size;
    dq->elems_per_block = (512u / elem_size >= 8u) ? (512u / elem_size) : 8u;
    dq->alloc = bc_resolve_alloc(alloc);
    return true;
}

BCONT_API void bcont_deque_destroy(bcont_deque_t *dq) {
    if (!dq) return;
    if (dq->blocks) {
        size_t chunk_bytes = dq->elems_per_block * dq->elem_size;
        for (size_t i = 0; i < dq->map_cap; ++i) {
            if (dq->blocks[i]) {
                bc_free(dq->alloc, dq->blocks[i], chunk_bytes);
            }
        }
        bc_free(dq->alloc, dq->blocks, dq->map_cap * sizeof(unsigned char *));
    }
    dq->blocks = NULL;
    dq->map_cap = 0;
    dq->start_block = 0;
    dq->start_offset = 0;
    dq->size = 0;
}

BCONT_API void bcont_deque_clear(bcont_deque_t *dq) {
    if (!dq) return;
    dq->size = 0;
    if (dq->map_cap > 0) {
        dq->start_block = dq->map_cap / 2u;
        dq->start_offset = dq->elems_per_block / 2u;
    }
}

BCONT_API size_t bcont_deque_size(const bcont_deque_t *dq)  { return dq ? dq->size : 0; }
BCONT_API bool   bcont_deque_empty(const bcont_deque_t *dq) { return !dq || dq->size == 0; }

BCONT_API void *bcont_deque_at(const bcont_deque_t *dq, size_t idx) {
    if (!dq || idx >= dq->size) return NULL;
    size_t rel = dq->start_offset + idx;
    size_t blk = dq->start_block + (rel / dq->elems_per_block);
    size_t off = rel % dq->elems_per_block;
    return dq->blocks[blk] + off * dq->elem_size;
}

BCONT_API void *bcont_deque_front(const bcont_deque_t *dq) {
    return bcont_deque_at(dq, 0);
}

BCONT_API void *bcont_deque_back(const bcont_deque_t *dq) {
    return (dq && dq->size > 0) ? bcont_deque_at(dq, dq->size - 1u) : NULL;
}

static bool bc_deque_ensure_initial(bcont_deque_t *dq) {
    if (dq->map_cap > 0) {
        if (!dq->blocks[dq->start_block]) {
            dq->blocks[dq->start_block] = (unsigned char *)bc_alloc(
                dq->alloc, dq->elems_per_block * dq->elem_size);
            if (!dq->blocks[dq->start_block]) return false;
        }
        return true;
    }
    size_t init_map = 8u;
    unsigned char **map = (unsigned char **)bc_alloc(dq->alloc, init_map * sizeof(unsigned char *));
    if (!map) return false;
    memset(map, 0, init_map * sizeof(unsigned char *));

    size_t mid = init_map / 2u;
    map[mid] = (unsigned char *)bc_alloc(dq->alloc, dq->elems_per_block * dq->elem_size);
    if (!map[mid]) {
        bc_free(dq->alloc, map, init_map * sizeof(unsigned char *));
        return false;
    }

    dq->blocks = map;
    dq->map_cap = init_map;
    dq->start_block = mid;
    dq->start_offset = dq->elems_per_block / 2u;
    return true;
}

static bool bc_deque_grow_map(bcont_deque_t *dq) {
    size_t used_blocks = 1u;
    if (dq->size > 0) {
        size_t end_rel = dq->start_offset + dq->size - 1u;
        used_blocks = (end_rel / dq->elems_per_block) + 1u;
    }

    size_t ncap = dq->map_cap * 2u;
    unsigned char **nmap = (unsigned char **)bc_alloc(dq->alloc, ncap * sizeof(unsigned char *));
    if (!nmap) return false;
    memset(nmap, 0, ncap * sizeof(unsigned char *));

    size_t new_start = (ncap - used_blocks) / 2u;
    /* Move ALL allocated block pointers (preserving chunk reuse & element addresses!) */
    for (size_t i = 0; i < dq->map_cap; ++i) {
        if (i >= dq->start_block && i < dq->start_block + used_blocks) {
            nmap[new_start + (i - dq->start_block)] = dq->blocks[i];
        } else if (dq->blocks[i]) {
            bc_free(dq->alloc, dq->blocks[i], dq->elems_per_block * dq->elem_size);
        }
    }
    bc_free(dq->alloc, dq->blocks, dq->map_cap * sizeof(unsigned char *));
    dq->blocks = nmap;
    dq->map_cap = ncap;
    dq->start_block = new_start;
    return true;
}

BCONT_API bool bcont_deque_push_front(bcont_deque_t *dq, const void *elem) {
    if (!dq || !elem) return false;
    if (!bc_deque_ensure_initial(dq)) return false;

    if (dq->size == 0) {
        memcpy(dq->blocks[dq->start_block] + dq->start_offset * dq->elem_size, elem, dq->elem_size);
        dq->size = 1u;
        return true;
    }

    if (dq->start_offset > 0) {
        dq->start_offset--;
    } else {
        if (dq->start_block == 0) {
            if (!bc_deque_grow_map(dq)) return false;
        }
        size_t prev_blk = dq->start_block - 1u;
        if (!dq->blocks[prev_blk]) {
            dq->blocks[prev_blk] = (unsigned char *)bc_alloc(
                dq->alloc, dq->elems_per_block * dq->elem_size);
            if (!dq->blocks[prev_blk]) return false;
        }
        dq->start_block = prev_blk;
        dq->start_offset = dq->elems_per_block - 1u;
    }

    memcpy(dq->blocks[dq->start_block] + dq->start_offset * dq->elem_size, elem, dq->elem_size);
    dq->size++;
    return true;
}

BCONT_API bool bcont_deque_push_back(bcont_deque_t *dq, const void *elem) {
    if (!dq || !elem) return false;
    if (!bc_deque_ensure_initial(dq)) return false;

    size_t rel = dq->start_offset + dq->size;
    size_t blk = dq->start_block + (rel / dq->elems_per_block);
    size_t off = rel % dq->elems_per_block;

    if (blk >= dq->map_cap) {
        if (!bc_deque_grow_map(dq)) return false;
        blk = dq->start_block + (rel / dq->elems_per_block);
    }
    if (!dq->blocks[blk]) {
        dq->blocks[blk] = (unsigned char *)bc_alloc(dq->alloc, dq->elems_per_block * dq->elem_size);
        if (!dq->blocks[blk]) return false;
    }

    memcpy(dq->blocks[blk] + off * dq->elem_size, elem, dq->elem_size);
    dq->size++;
    return true;
}

BCONT_API bool bcont_deque_pop_front(bcont_deque_t *dq, void *out_elem) {
    if (!dq || dq->size == 0) return false;
    if (out_elem) {
        memcpy(out_elem, dq->blocks[dq->start_block] + dq->start_offset * dq->elem_size, dq->elem_size);
    }
    dq->size--;
    if (dq->size == 0) {
        dq->start_offset = dq->elems_per_block / 2u;
    } else {
        dq->start_offset++;
        if (dq->start_offset == dq->elems_per_block) {
            dq->start_offset = 0;
            dq->start_block++;
        }
    }
    return true;
}

BCONT_API bool bcont_deque_pop_back(bcont_deque_t *dq, void *out_elem) {
    if (!dq || dq->size == 0) return false;
    if (out_elem) {
        memcpy(out_elem, bcont_deque_at(dq, dq->size - 1u), dq->elem_size);
    }
    dq->size--;
    if (dq->size == 0) {
        dq->start_offset = dq->elems_per_block / 2u;
    }
    return true;
}

/* =========================================================================
 * 2. Doubly-Linked List (bcont_list_t)
 * ========================================================================= */
#define BCONT_PRIV_LIST_HDR_SZ bc_align_ptr(sizeof(bcont_list_node_t))

BCONT_API bool bcont_list_init(bcont_list_t *l, size_t elem_size, bcont_alloc_t *alloc) {
    if (!l || elem_size == 0) return false;
    l->sentinel.prev = &l->sentinel;
    l->sentinel.next = &l->sentinel;
    l->size = 0;
    l->elem_size = elem_size;
    l->alloc = bc_resolve_alloc(alloc);
    return true;
}

BCONT_API void bcont_list_clear(bcont_list_t *l) {
    if (!l) return;
    bcont_list_node_t *cur = l->sentinel.next;
    size_t nbytes = BCONT_PRIV_LIST_HDR_SZ + l->elem_size;
    while (cur != &l->sentinel) {
        bcont_list_node_t *nx = cur->next;
        bc_free(l->alloc, cur, nbytes);
        cur = nx;
    }
    l->sentinel.prev = &l->sentinel;
    l->sentinel.next = &l->sentinel;
    l->size = 0;
}

BCONT_API void bcont_list_destroy(bcont_list_t *l) {
    bcont_list_clear(l);
}

BCONT_API size_t bcont_list_size(const bcont_list_t *l)  { return l ? l->size : 0; }
BCONT_API bool   bcont_list_empty(const bcont_list_t *l) { return !l || l->size == 0; }

BCONT_API bcont_list_node_t *bcont_list_first(const bcont_list_t *l) {
    if (!l || l->size == 0) return NULL;
    return l->sentinel.next;
}

BCONT_API bcont_list_node_t *bcont_list_last(const bcont_list_t *l) {
    if (!l || l->size == 0) return NULL;
    return l->sentinel.prev;
}

BCONT_API bcont_list_node_t *bcont_list_next(const bcont_list_t *l, const bcont_list_node_t *node) {
    if (!l || !node || node->next == &l->sentinel) return NULL;
    return node->next;
}

BCONT_API bcont_list_node_t *bcont_list_prev(const bcont_list_t *l, const bcont_list_node_t *node) {
    if (!l || !node || node->prev == &l->sentinel) return NULL;
    return node->prev;
}

BCONT_API void *bcont_list_data(bcont_list_node_t *node) {
    return node ? (void *)((unsigned char *)node + BCONT_PRIV_LIST_HDR_SZ) : NULL;
}

BCONT_API bcont_list_node_t *bcont_list_insert_before(bcont_list_t *l, bcont_list_node_t *pos, const void *elem) {
    if (!l || !elem) return NULL;
    if (!pos) pos = &l->sentinel;

    size_t nbytes = BCONT_PRIV_LIST_HDR_SZ + l->elem_size;
    bcont_list_node_t *node = (bcont_list_node_t *)bc_alloc(l->alloc, nbytes);
    if (!node) return NULL;
    memcpy((unsigned char *)node + BCONT_PRIV_LIST_HDR_SZ, elem, l->elem_size);

    node->prev = pos->prev;
    node->next = pos;
    pos->prev->next = node;
    pos->prev = node;
    l->size++;
    return node;
}

BCONT_API bcont_list_node_t *bcont_list_push_front(bcont_list_t *l, const void *elem) {
    return l ? bcont_list_insert_before(l, l->sentinel.next, elem) : NULL;
}

BCONT_API bcont_list_node_t *bcont_list_push_back(bcont_list_t *l, const void *elem) {
    return l ? bcont_list_insert_before(l, &l->sentinel, elem) : NULL;
}

BCONT_API void bcont_list_erase(bcont_list_t *l, bcont_list_node_t *node) {
    if (!l || !node || node == &l->sentinel || l->size == 0) return;
    node->prev->next = node->next;
    node->next->prev = node->prev;
    bc_free(l->alloc, node, BCONT_PRIV_LIST_HDR_SZ + l->elem_size);
    l->size--;
}

BCONT_API bool bcont_list_pop_front(bcont_list_t *l, void *out_elem) {
    if (!l || l->size == 0) return false;
    bcont_list_node_t *n = l->sentinel.next;
    if (out_elem) memcpy(out_elem, bcont_list_data(n), l->elem_size);
    bcont_list_erase(l, n);
    return true;
}

BCONT_API bool bcont_list_pop_back(bcont_list_t *l, void *out_elem) {
    if (!l || l->size == 0) return false;
    bcont_list_node_t *n = l->sentinel.prev;
    if (out_elem) memcpy(out_elem, bcont_list_data(n), l->elem_size);
    bcont_list_erase(l, n);
    return true;
}

BCONT_API void bcont_list_splice_all(bcont_list_t *dst, bcont_list_node_t *pos, bcont_list_t *src) {
    if (!dst || !src || dst == src || src->size == 0) return;
    if (!pos) pos = &dst->sentinel;

    bcont_list_node_t *first = src->sentinel.next;
    bcont_list_node_t *last  = src->sentinel.prev;

    first->prev = pos->prev;
    last->next  = pos;
    pos->prev->next = first;
    pos->prev       = last;

    dst->size += src->size;
    src->sentinel.prev = &src->sentinel;
    src->sentinel.next = &src->sentinel;
    src->size = 0;
}

BCONT_API void bcont_list_reverse(bcont_list_t *l) {
    if (!l || l->size < 2u) return;
    bcont_list_node_t *cur = &l->sentinel;
    do {
        bcont_list_node_t *tmp = cur->next;
        cur->next = cur->prev;
        cur->prev = tmp;
        cur = tmp;
    } while (cur != &l->sentinel);
}

static bcont_list_node_t *bc_list_merge(
    bcont_list_node_t *a,
    bcont_list_node_t *b,
    bcont_cmp_fn       cmp,
    void              *ctx)
{
    bcont_list_node_t dummy;
    bcont_list_node_t *tail = &dummy;
    dummy.next = NULL;

    while (a && b) {
        if (cmp(bcont_list_data(b), bcont_list_data(a), ctx) < 0) {
            tail->next = b;
            b = b->next;
        } else {
            tail->next = a;
            a = a->next;
        }
        tail = tail->next;
    }
    tail->next = a ? a : b;
    return dummy.next;
}

static bcont_list_node_t *bc_list_mergesort_rec(bcont_list_node_t *head, bcont_cmp_fn cmp, void *ctx) {
    if (!head || !head->next) return head;
    bcont_list_node_t *slow = head;
    bcont_list_node_t *fast = head->next;
    while (fast && fast->next) {
        slow = slow->next;
        fast = fast->next->next;
    }
    bcont_list_node_t *mid = slow->next;
    slow->next = NULL;
    bcont_list_node_t *left  = bc_list_mergesort_rec(head, cmp, ctx);
    bcont_list_node_t *right = bc_list_mergesort_rec(mid, cmp, ctx);
    return bc_list_merge(left, right, cmp, ctx);
}

BCONT_API void bcont_list_sort(bcont_list_t *l, bcont_cmp_fn cmp, void *ctx) {
    if (!l || l->size < 2u || !cmp) return;
    /* Break circular ring into NULL-terminated chain, merge-sort, restore prev links */
    bcont_list_node_t *head = l->sentinel.next;
    l->sentinel.prev->next = NULL;

    head = bc_list_mergesort_rec(head, cmp, ctx);

    bcont_list_node_t *prev = &l->sentinel;
    bcont_list_node_t *cur  = head;
    while (cur) {
        cur->prev = prev;
        prev->next = cur;
        prev = cur;
        cur = cur->next;
    }
    prev->next = &l->sentinel;
    l->sentinel.prev = prev;
}

/* =========================================================================
 * 3. Singly-Linked Slist (bcont_slist_t)
 * ========================================================================= */
#define BCONT_PRIV_SLIST_HDR_SZ bc_align_ptr(sizeof(bcont_slist_node_t))

BCONT_API bool bcont_slist_init(bcont_slist_t *sl, size_t elem_size, bcont_alloc_t *alloc) {
    if (!sl || elem_size == 0) return false;
    sl->head = NULL;
    sl->size = 0;
    sl->elem_size = elem_size;
    sl->alloc = bc_resolve_alloc(alloc);
    return true;
}

BCONT_API void bcont_slist_clear(bcont_slist_t *sl) {
    if (!sl) return;
    bcont_slist_node_t *cur = sl->head;
    size_t nbytes = BCONT_PRIV_SLIST_HDR_SZ + sl->elem_size;
    while (cur) {
        bcont_slist_node_t *nx = cur->next;
        bc_free(sl->alloc, cur, nbytes);
        cur = nx;
    }
    sl->head = NULL;
    sl->size = 0;
}

BCONT_API void bcont_slist_destroy(bcont_slist_t *sl) {
    bcont_slist_clear(sl);
}

BCONT_API size_t              bcont_slist_size(const bcont_slist_t *sl)       { return sl ? sl->size : 0; }
BCONT_API bcont_slist_node_t *bcont_slist_first(const bcont_slist_t *sl)      { return sl ? sl->head : NULL; }
BCONT_API bcont_slist_node_t *bcont_slist_next(const bcont_slist_node_t *n)   { return n ? n->next : NULL; }
BCONT_API void               *bcont_slist_data(bcont_slist_node_t *n)         { return n ? (void *)((unsigned char *)n + BCONT_PRIV_SLIST_HDR_SZ) : NULL; }

BCONT_API bcont_slist_node_t *bcont_slist_push_front(bcont_slist_t *sl, const void *elem) {
    if (!sl || !elem) return NULL;
    bcont_slist_node_t *node = (bcont_slist_node_t *)bc_alloc(sl->alloc, BCONT_PRIV_SLIST_HDR_SZ + sl->elem_size);
    if (!node) return NULL;
    memcpy((unsigned char *)node + BCONT_PRIV_SLIST_HDR_SZ, elem, sl->elem_size);
    node->next = sl->head;
    sl->head = node;
    sl->size++;
    return node;
}

BCONT_API bool bcont_slist_pop_front(bcont_slist_t *sl, void *out_elem) {
    if (!sl || !sl->head) return false;
    bcont_slist_node_t *n = sl->head;
    if (out_elem) memcpy(out_elem, bcont_slist_data(n), sl->elem_size);
    sl->head = n->next;
    bc_free(sl->alloc, n, BCONT_PRIV_SLIST_HDR_SZ + sl->elem_size);
    sl->size--;
    return true;
}

BCONT_API bcont_slist_node_t *bcont_slist_insert_after(bcont_slist_t *sl, bcont_slist_node_t *pos, const void *elem) {
    if (!sl || !elem) return NULL;
    if (!pos) return bcont_slist_push_front(sl, elem);
    bcont_slist_node_t *node = (bcont_slist_node_t *)bc_alloc(sl->alloc, BCONT_PRIV_SLIST_HDR_SZ + sl->elem_size);
    if (!node) return NULL;
    memcpy((unsigned char *)node + BCONT_PRIV_SLIST_HDR_SZ, elem, sl->elem_size);
    node->next = pos->next;
    pos->next = node;
    sl->size++;
    return node;
}

BCONT_API bool bcont_slist_erase_after(bcont_slist_t *sl, bcont_slist_node_t *pos) {
    if (!sl || !pos || !pos->next) return false;
    bcont_slist_node_t *victim = pos->next;
    pos->next = victim->next;
    bc_free(sl->alloc, victim, BCONT_PRIV_SLIST_HDR_SZ + sl->elem_size);
    sl->size--;
    return true;
}

BCONT_API void bcont_slist_reverse(bcont_slist_t *sl) {
    if (!sl || sl->size < 2u) return;
    bcont_slist_node_t *prev = NULL;
    bcont_slist_node_t *cur  = sl->head;
    while (cur) {
        bcont_slist_node_t *nx = cur->next;
        cur->next = prev;
        prev = cur;
        cur = nx;
    }
    sl->head = prev;
}

static bcont_slist_node_t *bc_slist_merge(
    bcont_slist_node_t *a,
    bcont_slist_node_t *b,
    bcont_cmp_fn        cmp,
    void               *ctx)
{
    bcont_slist_node_t dummy;
    bcont_slist_node_t *tail = &dummy;
    dummy.next = NULL;

    while (a && b) {
        if (cmp(bcont_slist_data(b), bcont_slist_data(a), ctx) < 0) {
            tail->next = b;
            b = b->next;
        } else {
            tail->next = a;
            a = a->next;
        }
        tail = tail->next;
    }
    tail->next = a ? a : b;
    return dummy.next;
}

static bcont_slist_node_t *bc_slist_sort_rec(bcont_slist_node_t *head, bcont_cmp_fn cmp, void *ctx) {
    if (!head || !head->next) return head;
    bcont_slist_node_t *slow = head;
    bcont_slist_node_t *fast = head->next;
    while (fast && fast->next) {
        slow = slow->next;
        fast = fast->next->next;
    }
    bcont_slist_node_t *mid = slow->next;
    slow->next = NULL;
    return bc_slist_merge(bc_slist_sort_rec(head, cmp, ctx),
                          bc_slist_sort_rec(mid, cmp, ctx),
                          cmp, ctx);
}

BCONT_API void bcont_slist_sort(bcont_slist_t *sl, bcont_cmp_fn cmp, void *ctx) {
    if (!sl || sl->size < 2u || !cmp) return;
    sl->head = bc_slist_sort_rec(sl->head, cmp, ctx);
}
/* --- End bcont_list_deque.c --- */

/* --- Begin bcont_assoc.c --- */
/*
 * bcont_assoc.c - Ordered flat & Red-Black Tree associative containers
 *
 * Mirrors Boost.Container:
 *   - flat_map, flat_multimap, flat_set, flat_multiset (contiguous sorted vector + nth/index_of)
 *   - map, multimap, set, multiset (balanced Red-Black Tree with node stability)
 */


/* =========================================================================
 * 1. Flat Associative Containers (bcont_flat_map_t)
 * ========================================================================= */
BCONT_API bool bcont_flat_map_init(
    bcont_flat_map_t *fm,
    size_t            key_size,
    size_t            val_size,
    bcont_cmp_fn      cmp,
    void             *cmp_ctx,
    bool              allow_multi,
    bcont_alloc_t    *alloc)
{
    if (!fm || key_size == 0 || !cmp) return false;
    size_t val_off = (val_size > 0) ? bc_align_ptr(key_size) : key_size;
    size_t stride  = (val_size > 0) ? bc_align_ptr(val_off + val_size) : key_size;

    if (!bcont_vec_init(&fm->storage, stride, alloc)) return false;
    fm->key_size    = key_size;
    fm->val_size    = val_size;
    fm->val_offset  = val_off;
    fm->stride      = stride;
    fm->cmp         = cmp;
    fm->cmp_ctx     = cmp_ctx;
    fm->allow_multi = allow_multi;
    return true;
}

BCONT_API void   bcont_flat_map_destroy(bcont_flat_map_t *fm)      { if (fm) bcont_vec_destroy(&fm->storage); }
BCONT_API void   bcont_flat_map_clear(bcont_flat_map_t *fm)        { if (fm) bcont_vec_clear(&fm->storage); }
BCONT_API size_t bcont_flat_map_size(const bcont_flat_map_t *fm)   { return fm ? fm->storage.size : 0; }
BCONT_API bool   bcont_flat_map_reserve(bcont_flat_map_t *fm, size_t cap) { return fm && bcont_vec_reserve(&fm->storage, cap); }

BCONT_API size_t bcont_flat_map_lower_bound(const bcont_flat_map_t *fm, const void *key) {
    if (!fm || !key) return 0;
    size_t lo = 0;
    size_t hi = fm->storage.size;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        const void *mk = fm->storage.data + mid * fm->stride;
        if (fm->cmp(mk, key, fm->cmp_ctx) < 0) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return lo;
}

BCONT_API size_t bcont_flat_map_upper_bound(const bcont_flat_map_t *fm, const void *key) {
    if (!fm || !key) return 0;
    size_t lo = 0;
    size_t hi = fm->storage.size;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        const void *mk = fm->storage.data + mid * fm->stride;
        if (fm->cmp(key, mk, fm->cmp_ctx) < 0) {
            hi = mid;
        } else {
            lo = mid + 1u;
        }
    }
    return lo;
}

BCONT_API size_t bcont_flat_map_index_of(const bcont_flat_map_t *fm, const void *key) {
    if (!fm || !key) return BCONT_NPOS;
    size_t idx = bcont_flat_map_lower_bound(fm, key);
    if (idx < fm->storage.size) {
        const void *k = fm->storage.data + idx * fm->stride;
        if (fm->cmp(k, key, fm->cmp_ctx) == 0) {
            return idx;
        }
    }
    return BCONT_NPOS;
}

BCONT_API const void *bcont_flat_map_nth_key(const bcont_flat_map_t *fm, size_t idx) {
    if (!fm || idx >= fm->storage.size) return NULL;
    return fm->storage.data + idx * fm->stride;
}

BCONT_API void *bcont_flat_map_nth_val(const bcont_flat_map_t *fm, size_t idx) {
    if (!fm || idx >= fm->storage.size) return NULL;
    unsigned char *slot = fm->storage.data + idx * fm->stride;
    return (fm->val_size > 0) ? (void *)(slot + fm->val_offset) : (void *)slot;
}

BCONT_API void *bcont_flat_map_get(const bcont_flat_map_t *fm, const void *key) {
    size_t idx = bcont_flat_map_index_of(fm, key);
    return (idx == BCONT_NPOS) ? NULL : bcont_flat_map_nth_val(fm, idx);
}

BCONT_API bool bcont_flat_map_contains(const bcont_flat_map_t *fm, const void *key) {
    return bcont_flat_map_index_of(fm, key) != BCONT_NPOS;
}

BCONT_API size_t bcont_flat_map_count(const bcont_flat_map_t *fm, const void *key) {
    if (!fm || !key) return 0;
    size_t lo = bcont_flat_map_lower_bound(fm, key);
    size_t hi = bcont_flat_map_upper_bound(fm, key);
    return hi - lo;
}

static bool bc_flat_insert_impl(
    bcont_flat_map_t *fm,
    const void       *key,
    const void       *val,
    bool              assign_if_exists,
    bool             *out_inserted)
{
    if (out_inserted) *out_inserted = false;
    if (!fm || !key || (fm->val_size > 0 && !val)) return false;

    size_t pos;
    if (fm->allow_multi) {
        pos = bcont_flat_map_upper_bound(fm, key);
    } else {
        pos = bcont_flat_map_lower_bound(fm, key);
        if (pos < fm->storage.size) {
            unsigned char *existing = fm->storage.data + pos * fm->stride;
            if (fm->cmp(existing, key, fm->cmp_ctx) == 0) {
                if (assign_if_exists && fm->val_size > 0) {
                    memcpy(existing + fm->val_offset, val, fm->val_size);
                }
                return true;
            }
        }
    }

    unsigned char sbuf[256];
    unsigned char *entry = (fm->stride <= sizeof(sbuf))
                           ? sbuf
                           : (unsigned char *)bc_alloc(fm->storage.alloc, fm->stride);
    if (!entry) return false;
    memset(entry, 0, fm->stride);
    memcpy(entry, key, fm->key_size);
    if (fm->val_size > 0) {
        memcpy(entry + fm->val_offset, val, fm->val_size);
    }

    bool ok = bcont_vec_insert(&fm->storage, pos, entry, 1u);
    if (entry != sbuf) bc_free(fm->storage.alloc, entry, fm->stride);
    if (ok && out_inserted) *out_inserted = true;
    return ok;
}

BCONT_API bool bcont_flat_map_insert(bcont_flat_map_t *fm, const void *key, const void *val, bool *out_inserted) {
    return bc_flat_insert_impl(fm, key, val, false, out_inserted);
}

BCONT_API bool bcont_flat_map_insert_or_assign(bcont_flat_map_t *fm, const void *key, const void *val, bool *out_inserted) {
    return bc_flat_insert_impl(fm, key, val, true, out_inserted);
}

BCONT_API size_t bcont_flat_map_erase_key(bcont_flat_map_t *fm, const void *key) {
    if (!fm || !key) return 0;
    size_t lo = bcont_flat_map_lower_bound(fm, key);
    size_t hi = bcont_flat_map_upper_bound(fm, key);
    size_t cnt = hi - lo;
    if (cnt > 0) (void)bcont_vec_erase(&fm->storage, lo, cnt);
    return cnt;
}

BCONT_API bool bcont_flat_map_erase_at(bcont_flat_map_t *fm, size_t idx) {
    return fm && bcont_vec_erase(&fm->storage, idx, 1u);
}

/* =========================================================================
 * 2. Red-Black Tree Associative Containers (bcont_tree_map_t)
 * ========================================================================= */
static inline bool bc_rb_is_red(const bcont_tree_node_t *n) {
    return n != NULL && n->is_red != 0;
}

static inline const void *bc_rb_key(const bcont_tree_map_t *tm, const bcont_tree_node_t *n) {
    return (const unsigned char *)n + tm->key_offset;
}

static inline void *bc_rb_val(const bcont_tree_map_t *tm, bcont_tree_node_t *n) {
    return (unsigned char *)n + ((tm->val_size > 0) ? tm->val_offset : tm->key_offset);
}

BCONT_API bool bcont_tree_map_init(
    bcont_tree_map_t *tm,
    size_t            key_size,
    size_t            val_size,
    bcont_cmp_fn      cmp,
    void             *cmp_ctx,
    bool              allow_multi,
    bcont_alloc_t    *alloc)
{
    if (!tm || key_size == 0 || !cmp) return false;
    size_t key_off = bc_align_ptr(sizeof(bcont_tree_node_t));
    size_t val_off = (val_size > 0) ? bc_align_ptr(key_off + key_size) : (key_off + key_size);
    size_t total   = (val_size > 0) ? bc_align_ptr(val_off + val_size) : bc_align_ptr(key_off + key_size);

    tm->root        = NULL;
    tm->size        = 0;
    tm->key_size    = key_size;
    tm->val_size    = val_size;
    tm->key_offset  = key_off;
    tm->val_offset  = val_off;
    tm->node_bytes  = total;
    tm->cmp         = cmp;
    tm->cmp_ctx     = cmp_ctx;
    tm->alloc       = bc_resolve_alloc(alloc);
    tm->allow_multi = allow_multi;
    return true;
}

BCONT_API void bcont_tree_map_clear(bcont_tree_map_t *tm) {
    if (!tm) return;
    /* Iterative post-order O(N) teardown without recursion */
    bcont_tree_node_t *cur = tm->root;
    while (cur) {
        if (cur->left) {
            cur = cur->left;
        } else if (cur->right) {
            cur = cur->right;
        } else {
            bcont_tree_node_t *p = cur->parent;
            if (p) {
                if (p->left == cur) p->left = NULL;
                else p->right = NULL;
            }
            bc_free(tm->alloc, cur, tm->node_bytes);
            cur = p;
        }
    }
    tm->root = NULL;
    tm->size = 0;
}

BCONT_API void bcont_tree_map_destroy(bcont_tree_map_t *tm) {
    bcont_tree_map_clear(tm);
}

BCONT_API size_t bcont_tree_map_size(const bcont_tree_map_t *tm) {
    return tm ? tm->size : 0;
}

static void bc_rb_rotate_left(bcont_tree_map_t *tm, bcont_tree_node_t *x) {
    bcont_tree_node_t *y = x->right;
    x->right = y->left;
    if (y->left) y->left->parent = x;
    y->parent = x->parent;
    if (!x->parent) tm->root = y;
    else if (x == x->parent->left) x->parent->left = y;
    else x->parent->right = y;
    y->left = x;
    x->parent = y;
}

static void bc_rb_rotate_right(bcont_tree_map_t *tm, bcont_tree_node_t *x) {
    bcont_tree_node_t *y = x->left;
    x->left = y->right;
    if (y->right) y->right->parent = x;
    y->parent = x->parent;
    if (!x->parent) tm->root = y;
    else if (x == x->parent->right) x->parent->right = y;
    else x->parent->left = y;
    y->right = x;
    x->parent = y;
}

static void bc_rb_insert_fixup(bcont_tree_map_t *tm, bcont_tree_node_t *z) {
    while (z->parent && z->parent->is_red) {
        bcont_tree_node_t *gp = z->parent->parent;
        if (z->parent == gp->left) {
            bcont_tree_node_t *uncle = gp->right;
            if (bc_rb_is_red(uncle)) {
                z->parent->is_red = 0;
                uncle->is_red = 0;
                gp->is_red = 1;
                z = gp;
            } else {
                if (z == z->parent->right) {
                    z = z->parent;
                    bc_rb_rotate_left(tm, z);
                }
                z->parent->is_red = 0;
                gp->is_red = 1;
                bc_rb_rotate_right(tm, gp);
            }
        } else {
            bcont_tree_node_t *uncle = gp->left;
            if (bc_rb_is_red(uncle)) {
                z->parent->is_red = 0;
                uncle->is_red = 0;
                gp->is_red = 1;
                z = gp;
            } else {
                if (z == z->parent->left) {
                    z = z->parent;
                    bc_rb_rotate_right(tm, z);
                }
                z->parent->is_red = 0;
                gp->is_red = 1;
                bc_rb_rotate_left(tm, gp);
            }
        }
    }
    if (tm->root) tm->root->is_red = 0;
}

static bcont_tree_node_t *bc_tree_insert_impl(
    bcont_tree_map_t *tm,
    const void       *key,
    const void       *val,
    bool              assign_if_exists,
    bool             *out_inserted)
{
    if (out_inserted) *out_inserted = false;
    if (!tm || !key || (tm->val_size > 0 && !val)) return NULL;

    bcont_tree_node_t *parent = NULL;
    bcont_tree_node_t *cur = tm->root;
    int last_cmp = 0;

    while (cur) {
        parent = cur;
        last_cmp = tm->cmp(key, bc_rb_key(tm, cur), tm->cmp_ctx);
        if (last_cmp == 0 && !tm->allow_multi) {
            if (assign_if_exists && tm->val_size > 0) {
                memcpy(bc_rb_val(tm, cur), val, tm->val_size);
            }
            return cur;
        }
        if (last_cmp < 0) cur = cur->left;
        else cur = cur->right; /* Equal multi-keys insert on right to preserve insertion order */
    }

    bcont_tree_node_t *node = (bcont_tree_node_t *)bc_alloc(tm->alloc, tm->node_bytes);
    if (!node) return NULL;
    node->parent = parent;
    node->left   = NULL;
    node->right  = NULL;
    node->is_red = 1;
    memcpy((unsigned char *)node + tm->key_offset, key, tm->key_size);
    if (tm->val_size > 0) {
        memcpy((unsigned char *)node + tm->val_offset, val, tm->val_size);
    }

    if (!parent) tm->root = node;
    else if (last_cmp < 0) parent->left = node;
    else parent->right = node;

    tm->size++;
    bc_rb_insert_fixup(tm, node);
    if (out_inserted) *out_inserted = true;
    return node;
}

BCONT_API bcont_tree_node_t *bcont_tree_map_insert(bcont_tree_map_t *tm, const void *key, const void *val, bool *out_inserted) {
    return bc_tree_insert_impl(tm, key, val, false, out_inserted);
}

BCONT_API bcont_tree_node_t *bcont_tree_map_insert_or_assign(bcont_tree_map_t *tm, const void *key, const void *val, bool *out_inserted) {
    return bc_tree_insert_impl(tm, key, val, true, out_inserted);
}

BCONT_API bcont_tree_node_t *bcont_tree_map_lower_bound(const bcont_tree_map_t *tm, const void *key) {
    if (!tm || !key) return NULL;
    bcont_tree_node_t *res = NULL;
    bcont_tree_node_t *cur = tm->root;
    while (cur) {
        if (tm->cmp(bc_rb_key(tm, cur), key, tm->cmp_ctx) < 0) {
            cur = cur->right;
        } else {
            res = cur;
            cur = cur->left;
        }
    }
    return res;
}

BCONT_API bcont_tree_node_t *bcont_tree_map_upper_bound(const bcont_tree_map_t *tm, const void *key) {
    if (!tm || !key) return NULL;
    bcont_tree_node_t *res = NULL;
    bcont_tree_node_t *cur = tm->root;
    while (cur) {
        if (tm->cmp(key, bc_rb_key(tm, cur), tm->cmp_ctx) < 0) {
            res = cur;
            cur = cur->left;
        } else {
            cur = cur->right;
        }
    }
    return res;
}

BCONT_API bcont_tree_node_t *bcont_tree_map_find_node(const bcont_tree_map_t *tm, const void *key) {
    bcont_tree_node_t *lb = bcont_tree_map_lower_bound(tm, key);
    if (lb && tm->cmp(bc_rb_key(tm, lb), key, tm->cmp_ctx) == 0) {
        return lb;
    }
    return NULL;
}

BCONT_API void *bcont_tree_map_get(const bcont_tree_map_t *tm, const void *key) {
    bcont_tree_node_t *n = bcont_tree_map_find_node(tm, key);
    return n ? bc_rb_val(tm, n) : NULL;
}

BCONT_API bool bcont_tree_map_contains(const bcont_tree_map_t *tm, const void *key) {
    return bcont_tree_map_find_node(tm, key) != NULL;
}

BCONT_API size_t bcont_tree_map_count(const bcont_tree_map_t *tm, const void *key) {
    if (!tm || !key) return 0;
    bcont_tree_node_t *cur = bcont_tree_map_lower_bound(tm, key);
    bcont_tree_node_t *end = bcont_tree_map_upper_bound(tm, key);
    size_t cnt = 0;
    while (cur != end) {
        cnt++;
        cur = bcont_tree_map_next(cur);
    }
    return cnt;
}

BCONT_API bcont_tree_node_t *bcont_tree_map_first(const bcont_tree_map_t *tm) {
    if (!tm || !tm->root) return NULL;
    bcont_tree_node_t *cur = tm->root;
    while (cur->left) cur = cur->left;
    return cur;
}

BCONT_API bcont_tree_node_t *bcont_tree_map_last(const bcont_tree_map_t *tm) {
    if (!tm || !tm->root) return NULL;
    bcont_tree_node_t *cur = tm->root;
    while (cur->right) cur = cur->right;
    return cur;
}

BCONT_API bcont_tree_node_t *bcont_tree_map_next(const bcont_tree_node_t *node) {
    if (!node) return NULL;
    if (node->right) {
        bcont_tree_node_t *cur = node->right;
        while (cur->left) cur = cur->left;
        return cur;
    }
    const bcont_tree_node_t *cur = node;
    bcont_tree_node_t *p = cur->parent;
    while (p && cur == p->right) {
        cur = p;
        p = p->parent;
    }
    return p;
}

BCONT_API bcont_tree_node_t *bcont_tree_map_prev(const bcont_tree_node_t *node) {
    if (!node) return NULL;
    if (node->left) {
        bcont_tree_node_t *cur = node->left;
        while (cur->right) cur = cur->right;
        return cur;
    }
    const bcont_tree_node_t *cur = node;
    bcont_tree_node_t *p = cur->parent;
    while (p && cur == p->left) {
        cur = p;
        p = p->parent;
    }
    return p;
}

BCONT_API const void *bcont_tree_map_node_key(const bcont_tree_map_t *tm, const bcont_tree_node_t *node) {
    return (tm && node) ? bc_rb_key(tm, node) : NULL;
}

BCONT_API void *bcont_tree_map_node_val(const bcont_tree_map_t *tm, bcont_tree_node_t *node) {
    return (tm && node) ? bc_rb_val(tm, node) : NULL;
}

static void bc_rb_transplant(bcont_tree_map_t *tm, bcont_tree_node_t *u, bcont_tree_node_t *v) {
    if (!u->parent) tm->root = v;
    else if (u == u->parent->left) u->parent->left = v;
    else u->parent->right = v;
    if (v) v->parent = u->parent;
}

static void bc_rb_erase_fixup(bcont_tree_map_t *tm, bcont_tree_node_t *x, bcont_tree_node_t *x_parent) {
    while (x != tm->root && !bc_rb_is_red(x)) {
        if (x == x_parent->left) {
            bcont_tree_node_t *w = x_parent->right;
            if (bc_rb_is_red(w)) {
                w->is_red = 0;
                x_parent->is_red = 1;
                bc_rb_rotate_left(tm, x_parent);
                w = x_parent->right;
            }
            if (!bc_rb_is_red(w->left) && !bc_rb_is_red(w->right)) {
                w->is_red = 1;
                x = x_parent;
                x_parent = x->parent;
            } else {
                if (!bc_rb_is_red(w->right)) {
                    if (w->left) w->left->is_red = 0;
                    w->is_red = 1;
                    bc_rb_rotate_right(tm, w);
                    w = x_parent->right;
                }
                w->is_red = x_parent->is_red;
                x_parent->is_red = 0;
                if (w->right) w->right->is_red = 0;
                bc_rb_rotate_left(tm, x_parent);
                x = tm->root;
                break;
            }
        } else {
            bcont_tree_node_t *w = x_parent->left;
            if (bc_rb_is_red(w)) {
                w->is_red = 0;
                x_parent->is_red = 1;
                bc_rb_rotate_right(tm, x_parent);
                w = x_parent->left;
            }
            if (!bc_rb_is_red(w->right) && !bc_rb_is_red(w->left)) {
                w->is_red = 1;
                x = x_parent;
                x_parent = x->parent;
            } else {
                if (!bc_rb_is_red(w->left)) {
                    if (w->right) w->right->is_red = 0;
                    w->is_red = 1;
                    bc_rb_rotate_left(tm, w);
                    w = x_parent->left;
                }
                w->is_red = x_parent->is_red;
                x_parent->is_red = 0;
                if (w->left) w->left->is_red = 0;
                bc_rb_rotate_right(tm, x_parent);
                x = tm->root;
                break;
            }
        }
    }
    if (x) x->is_red = 0;
}

BCONT_API void bcont_tree_map_erase_node(bcont_tree_map_t *tm, bcont_tree_node_t *z) {
    if (!tm || !z || tm->size == 0) return;

    bcont_tree_node_t *y = z;
    uint8_t y_orig_red = y->is_red;
    bcont_tree_node_t *x = NULL;
    bcont_tree_node_t *x_parent = NULL;

    if (!z->left) {
        x = z->right;
        x_parent = z->parent;
        bc_rb_transplant(tm, z, z->right);
    } else if (!z->right) {
        x = z->left;
        x_parent = z->parent;
        bc_rb_transplant(tm, z, z->left);
    } else {
        y = z->right;
        while (y->left) y = y->left;
        y_orig_red = y->is_red;
        x = y->right;
        if (y->parent == z) {
            x_parent = y;
        } else {
            x_parent = y->parent;
            bc_rb_transplant(tm, y, y->right);
            y->right = z->right;
            y->right->parent = y;
        }
        bc_rb_transplant(tm, z, y);
        y->left = z->left;
        y->left->parent = y;
        y->is_red = z->is_red;
    }

    bc_free(tm->alloc, z, tm->node_bytes);
    tm->size--;

    if (tm->root && !y_orig_red) {
        bc_rb_erase_fixup(tm, x, x_parent);
    } else if (tm->root) {
        tm->root->is_red = 0;
    }
}

BCONT_API size_t bcont_tree_map_erase_key(bcont_tree_map_t *tm, const void *key) {
    if (!tm || !key) return 0;
    size_t erased = 0;
    bcont_tree_node_t *cur = bcont_tree_map_lower_bound(tm, key);
    while (cur && tm->cmp(bc_rb_key(tm, cur), key, tm->cmp_ctx) == 0) {
        bcont_tree_node_t *next = bcont_tree_map_next(cur);
        bcont_tree_map_erase_node(tm, cur);
        erased++;
        cur = next;
    }
    return erased;
}

static bool bc_rb_verify_rec(
    const bcont_tree_map_t  *tm,
    const bcont_tree_node_t *n,
    const bcont_tree_node_t *expected_parent,
    size_t                  *out_black_height,
    size_t                  *io_count)
{
    if (!n) {
        *out_black_height = 1u;
        return true;
    }
    if (n->parent != expected_parent) return false;
    if (n->is_red && (bc_rb_is_red(n->left) || bc_rb_is_red(n->right))) return false;

    if (n->left) {
        int c = tm->cmp(bc_rb_key(tm, n->left), bc_rb_key(tm, n), tm->cmp_ctx);
        if (tm->allow_multi ? (c > 0) : (c >= 0)) return false;
    }
    if (n->right) {
        int c = tm->cmp(bc_rb_key(tm, n), bc_rb_key(tm, n->right), tm->cmp_ctx);
        if (tm->allow_multi ? (c > 0) : (c >= 0)) return false;
    }

    (*io_count)++;
    size_t bh_l = 0, bh_r = 0;
    if (!bc_rb_verify_rec(tm, n->left, n, &bh_l, io_count)) return false;
    if (!bc_rb_verify_rec(tm, n->right, n, &bh_r, io_count)) return false;
    if (bh_l != bh_r) return false;

    *out_black_height = bh_l + (n->is_red ? 0u : 1u);
    return true;
}

BCONT_API bool bcont_tree_map_verify_rb(const bcont_tree_map_t *tm) {
    if (!tm) return false;
    if (!tm->root) return tm->size == 0;
    if (tm->root->is_red) return false;
    size_t bh = 0, cnt = 0;
    if (!bc_rb_verify_rec(tm, tm->root, NULL, &bh, &cnt)) return false;
    return cnt == tm->size;
}
/* --- End bcont_assoc.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BCONT_IMPLEMENTATION_INCLUDED */
#endif /* BCONT_IMPLEMENTATION */
