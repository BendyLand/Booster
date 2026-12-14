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
