/*
 * bintr.h - Pure C Port of Boost.Intrusive (100% Zero-Allocation Containers)
 *
 * Zero-dependency, zero-heap-allocation ISO C11 intrusive containers where
 * link hooks live directly inside caller structs and parent structs are
 * recovered via `BINTR_CONTAINER_OF(hook_ptr, Type, member)` (`offsetof`):
 *   1. `bintr_list_t`:      Circular doubly-linked list (O(1) push/pop/insert/
 *                           erase/unlink/splice, reverse, O(N log N) merge sort).
 *   2. `bintr_slist_t`:     Singly-linked list with cached tail (`cache_last`,
 *                           O(1) push_front/push_back/pop_front, merge sort).
 *   3. `bintr_rbtree_t`:    Intrusive Red-Black tree (unique & multi keys,
 *                           find, lower/upper_bound, equal_range, O(1) node
 *                           erase/replace, in-order iteration, RB verifier).
 *   4. `bintr_avltree_t`:   Intrusive AVL height-balanced tree (unique & multi
 *                           keys, LL/RR/LR/RL rotations, bounds, AVL verifier).
 *   5. `bintr_hashtable_t`: Caller-bucket-backed intrusive hash table with
 *                           cached 64-bit hash (`store_hash<true>`) for O(N)
 *                           keyless rehash, unique & multi keys, and iterators.
 */

#ifndef BINTR_H_INCLUDED
#define BINTR_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BINTR_API
#  if defined(BINTR_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BINTR_API static __attribute__((unused))
#    else
#      define BINTR_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BINTR_SHARED_BUILD)
#      define BINTR_API __declspec(dllexport)
#    elif defined(BINTR_SHARED)
#      define BINTR_API __declspec(dllimport)
#    else
#      define BINTR_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BINTR_API __attribute__((visibility("default")))
#  else
#    define BINTR_API
#  endif
#endif

/* -------------------------------------------------------------------------
 * Shared Zero-Dependency Allocator Callback Struct (`booster_alloc_t`)
 * (Defined for cross-module signature uniformity; `bintr` itself performs
 *  zero heap allocations!)
 * ------------------------------------------------------------------------- */
#ifndef BOOSTER_ALLOC_T_DEFINED
#define BOOSTER_ALLOC_T_DEFINED
typedef struct booster_alloc {
    void *(*alloc_fn)(size_t bytes, size_t align, void *ctx);
    void  (*free_fn)(void *ptr, size_t bytes, size_t align, void *ctx);
    void *ctx;
} booster_alloc_t;
#endif

/* Recover enclosing struct from embedded hook pointer via standard `offsetof` */
#define BINTR_CONTAINER_OF(hook_ptr, type, member) \
    ((type *)((char *)(hook_ptr) - offsetof(type, member)))

#define BINTR_CONTAINER_OF_CONST(hook_ptr, type, member) \
    ((const type *)((const char *)(hook_ptr) - offsetof(type, member)))

/* =========================================================================
 * 1. Intrusive Doubly-Linked `list` (`bintr_list_t`)
 * ========================================================================= */
typedef struct bintr_list_hook {
    struct bintr_list_hook *prev;
    struct bintr_list_hook *next;
} bintr_list_hook_t;

typedef struct bintr_list {
    bintr_list_hook_t root; /* Circular sentinel (`root.next == first`, `root.prev == last`) */
    size_t            count;
} bintr_list_t;

typedef int (*bintr_list_cmp_fn)(const bintr_list_hook_t *a, const bintr_list_hook_t *b, void *ctx);

static inline void bintr_list_hook_init(bintr_list_hook_t *h) {
    if (h) { h->prev = NULL; h->next = NULL; }
}
static inline bool bintr_list_hook_is_linked(const bintr_list_hook_t *h) {
    return h && h->next != NULL && h->prev != NULL;
}

BINTR_API void               bintr_list_init(bintr_list_t *list);
BINTR_API void               bintr_list_clear(bintr_list_t *list);
BINTR_API bool               bintr_list_empty(const bintr_list_t *list);
BINTR_API size_t             bintr_list_size(const bintr_list_t *list);

BINTR_API bintr_list_hook_t *bintr_list_front(const bintr_list_t *list);
BINTR_API bintr_list_hook_t *bintr_list_back(const bintr_list_t *list);
BINTR_API bintr_list_hook_t *bintr_list_next(const bintr_list_t *list, const bintr_list_hook_t *cur);
BINTR_API bintr_list_hook_t *bintr_list_prev(const bintr_list_t *list, const bintr_list_hook_t *cur);

BINTR_API void               bintr_list_push_front(bintr_list_t *list, bintr_list_hook_t *node);
BINTR_API void               bintr_list_push_back(bintr_list_t *list, bintr_list_hook_t *node);
BINTR_API bintr_list_hook_t *bintr_list_pop_front(bintr_list_t *list);
BINTR_API bintr_list_hook_t *bintr_list_pop_back(bintr_list_t *list);
BINTR_API void               bintr_list_insert_before(bintr_list_t *list, bintr_list_hook_t *pos, bintr_list_hook_t *node);
BINTR_API void               bintr_list_insert_after(bintr_list_t *list, bintr_list_hook_t *pos, bintr_list_hook_t *node);
BINTR_API void               bintr_list_erase(bintr_list_t *list, bintr_list_hook_t *node);
/* Auto-unlink a node without a `list` pointer (`auto_unlink` mode when caller doesn't need `list->count`) */
BINTR_API void               bintr_list_hook_unlink(bintr_list_hook_t *node);

/* O(1) splice all elements of `src` before `pos` (pass `pos == &dst->root` to splice at back) */
BINTR_API void               bintr_list_splice(bintr_list_t *dst, bintr_list_hook_t *pos, bintr_list_t *src);
BINTR_API void               bintr_list_reverse(bintr_list_t *list);
BINTR_API void               bintr_list_sort(bintr_list_t *list, bintr_list_cmp_fn cmp, void *ctx);

/* =========================================================================
 * 2. Intrusive Singly-Linked `slist` with Cached Tail (`bintr_slist_t`)
 * ========================================================================= */
typedef struct bintr_slist_hook {
    struct bintr_slist_hook *next;
} bintr_slist_hook_t;

typedef struct bintr_slist {
    bintr_slist_hook_t *head;
    bintr_slist_hook_t *tail;
    size_t              count;
} bintr_slist_t;

typedef int (*bintr_slist_cmp_fn)(const bintr_slist_hook_t *a, const bintr_slist_hook_t *b, void *ctx);

static inline void bintr_slist_hook_init(bintr_slist_hook_t *h) {
    if (h) h->next = NULL;
}

BINTR_API void                bintr_slist_init(bintr_slist_t *list);
BINTR_API void                bintr_slist_clear(bintr_slist_t *list);
BINTR_API bool                bintr_slist_empty(const bintr_slist_t *list);
BINTR_API size_t              bintr_slist_size(const bintr_slist_t *list);

BINTR_API bintr_slist_hook_t *bintr_slist_front(const bintr_slist_t *list);
BINTR_API bintr_slist_hook_t *bintr_slist_back(const bintr_slist_t *list);
BINTR_API void                bintr_slist_push_front(bintr_slist_t *list, bintr_slist_hook_t *node);
BINTR_API void                bintr_slist_push_back(bintr_slist_t *list, bintr_slist_hook_t *node);
BINTR_API bintr_slist_hook_t *bintr_slist_pop_front(bintr_slist_t *list);
BINTR_API void                bintr_slist_insert_after(bintr_slist_t *list, bintr_slist_hook_t *prev, bintr_slist_hook_t *node);
BINTR_API bintr_slist_hook_t *bintr_slist_erase_after(bintr_slist_t *list, bintr_slist_hook_t *prev);
BINTR_API bool                bintr_slist_remove(bintr_slist_t *list, bintr_slist_hook_t *target);
BINTR_API void                bintr_slist_reverse(bintr_slist_t *list);
BINTR_API void                bintr_slist_sort(bintr_slist_t *list, bintr_slist_cmp_fn cmp, void *ctx);

/* =========================================================================
 * 3. Intrusive Red-Black Tree (`bintr_rbtree_t`)
 * ========================================================================= */
typedef struct bintr_rb_hook {
    struct bintr_rb_hook *parent;
    struct bintr_rb_hook *left;
    struct bintr_rb_hook *right;
    uint8_t               color; /* 0 = RED, 1 = BLACK */
} bintr_rb_hook_t;

typedef int (*bintr_rb_node_cmp_fn)(const bintr_rb_hook_t *a, const bintr_rb_hook_t *b, void *ctx);
typedef int (*bintr_rb_key_cmp_fn)(const void *key, const bintr_rb_hook_t *node, void *ctx);

typedef struct bintr_rbtree {
    bintr_rb_hook_t     *root;
    size_t               count;
    bintr_rb_node_cmp_fn node_cmp;
    bintr_rb_key_cmp_fn  key_cmp;
    void                *cmp_ctx;
} bintr_rbtree_t;

static inline void bintr_rb_hook_init(bintr_rb_hook_t *h) {
    if (h) { h->parent = NULL; h->left = NULL; h->right = NULL; h->color = 0; }
}

BINTR_API void             bintr_rbtree_init(
    bintr_rbtree_t      *tree,
    bintr_rb_node_cmp_fn node_cmp,
    bintr_rb_key_cmp_fn  key_cmp,
    void                *cmp_ctx);
BINTR_API void             bintr_rbtree_clear(bintr_rbtree_t *tree);
BINTR_API bool             bintr_rbtree_empty(const bintr_rbtree_t *tree);
BINTR_API size_t           bintr_rbtree_size(const bintr_rbtree_t *tree);

/* `insert_unique`: returns true if inserted, false (and sets `*out_existing`) if duplicate key */
BINTR_API bool             bintr_rbtree_insert_unique(
    bintr_rbtree_t   *tree,
    bintr_rb_hook_t  *node,
    bintr_rb_hook_t **out_existing);
BINTR_API void             bintr_rbtree_insert_equal(bintr_rbtree_t *tree, bintr_rb_hook_t *node);

BINTR_API void             bintr_rbtree_erase(bintr_rbtree_t *tree, bintr_rb_hook_t *node);
BINTR_API size_t           bintr_rbtree_erase_key(bintr_rbtree_t *tree, const void *key);
BINTR_API void             bintr_rbtree_replace_node(bintr_rbtree_t *tree, bintr_rb_hook_t *victim, bintr_rb_hook_t *replacement);

BINTR_API bintr_rb_hook_t *bintr_rbtree_find(const bintr_rbtree_t *tree, const void *key);
BINTR_API bintr_rb_hook_t *bintr_rbtree_lower_bound(const bintr_rbtree_t *tree, const void *key);
BINTR_API bintr_rb_hook_t *bintr_rbtree_upper_bound(const bintr_rbtree_t *tree, const void *key);

BINTR_API bintr_rb_hook_t *bintr_rbtree_first(const bintr_rbtree_t *tree);
BINTR_API bintr_rb_hook_t *bintr_rbtree_last(const bintr_rbtree_t *tree);
BINTR_API bintr_rb_hook_t *bintr_rbtree_next(const bintr_rb_hook_t *node);
BINTR_API bintr_rb_hook_t *bintr_rbtree_prev(const bintr_rb_hook_t *node);
BINTR_API bool             bintr_rbtree_verify(const bintr_rbtree_t *tree);

/* =========================================================================
 * 4. Intrusive AVL Height-Balanced Tree (`bintr_avltree_t`)
 * ========================================================================= */
typedef struct bintr_avl_hook {
    struct bintr_avl_hook *parent;
    struct bintr_avl_hook *left;
    struct bintr_avl_hook *right;
    int32_t                height;
} bintr_avl_hook_t;

typedef int (*bintr_avl_node_cmp_fn)(const bintr_avl_hook_t *a, const bintr_avl_hook_t *b, void *ctx);
typedef int (*bintr_avl_key_cmp_fn)(const void *key, const bintr_avl_hook_t *node, void *ctx);

typedef struct bintr_avltree {
    bintr_avl_hook_t     *root;
    size_t                count;
    bintr_avl_node_cmp_fn node_cmp;
    bintr_avl_key_cmp_fn  key_cmp;
    void                 *cmp_ctx;
} bintr_avltree_t;

static inline void bintr_avl_hook_init(bintr_avl_hook_t *h) {
    if (h) { h->parent = NULL; h->left = NULL; h->right = NULL; h->height = 1; }
}

BINTR_API void              bintr_avltree_init(
    bintr_avltree_t      *tree,
    bintr_avl_node_cmp_fn node_cmp,
    bintr_avl_key_cmp_fn  key_cmp,
    void                 *cmp_ctx);
BINTR_API void              bintr_avltree_clear(bintr_avltree_t *tree);
BINTR_API bool              bintr_avltree_empty(const bintr_avltree_t *tree);
BINTR_API size_t            bintr_avltree_size(const bintr_avltree_t *tree);

BINTR_API bool              bintr_avltree_insert_unique(
    bintr_avltree_t   *tree,
    bintr_avl_hook_t  *node,
    bintr_avl_hook_t **out_existing);
BINTR_API void              bintr_avltree_insert_equal(bintr_avltree_t *tree, bintr_avl_hook_t *node);

BINTR_API void              bintr_avltree_erase(bintr_avltree_t *tree, bintr_avl_hook_t *node);
BINTR_API size_t            bintr_avltree_erase_key(bintr_avltree_t *tree, const void *key);

BINTR_API bintr_avl_hook_t *bintr_avltree_find(const bintr_avltree_t *tree, const void *key);
BINTR_API bintr_avl_hook_t *bintr_avltree_lower_bound(const bintr_avltree_t *tree, const void *key);
BINTR_API bintr_avl_hook_t *bintr_avltree_upper_bound(const bintr_avltree_t *tree, const void *key);

BINTR_API bintr_avl_hook_t *bintr_avltree_first(const bintr_avltree_t *tree);
BINTR_API bintr_avl_hook_t *bintr_avltree_last(const bintr_avltree_t *tree);
BINTR_API bintr_avl_hook_t *bintr_avltree_next(const bintr_avl_hook_t *node);
BINTR_API bintr_avl_hook_t *bintr_avltree_prev(const bintr_avl_hook_t *node);
BINTR_API bool              bintr_avltree_verify(const bintr_avltree_t *tree);

/* =========================================================================
 * 5. Intrusive Zero-Allocation Hash Table (`bintr_hashtable_t`)
 *    Uses caller-provided bucket array + cached 64-bit hash in hook!
 * ========================================================================= */
typedef struct bintr_hash_hook {
    struct bintr_hash_hook *next;
    uint64_t                hash; /* Cached hash (`store_hash<true>`) */
} bintr_hash_hook_t;

typedef struct bintr_hbucket {
    bintr_hash_hook_t *head;
} bintr_hbucket_t;

typedef uint64_t (*bintr_node_hash_fn)(const bintr_hash_hook_t *node, void *ctx);
typedef uint64_t (*bintr_key_hash_fn)(const void *key, void *ctx);
typedef bool     (*bintr_node_eq_fn)(const bintr_hash_hook_t *a, const bintr_hash_hook_t *b, void *ctx);
typedef bool     (*bintr_key_node_eq_fn)(const void *key, const bintr_hash_hook_t *node, void *ctx);

typedef struct bintr_hashtable {
    bintr_hbucket_t     *buckets;
    size_t               bucket_count;
    size_t               count;
    bintr_node_hash_fn   node_hash;
    bintr_key_hash_fn    key_hash;
    bintr_node_eq_fn     node_eq;
    bintr_key_node_eq_fn key_eq;
    void                *cb_ctx;
} bintr_hashtable_t;

typedef struct bintr_hash_iter {
    const bintr_hashtable_t *ht;
    size_t                   bucket_idx;
    bintr_hash_hook_t       *cur;
} bintr_hash_iter_t;

static inline void bintr_hash_hook_init(bintr_hash_hook_t *h) {
    if (h) { h->next = NULL; h->hash = 0; }
}

BINTR_API bool               bintr_hashtable_init(
    bintr_hashtable_t   *ht,
    bintr_hbucket_t     *buckets,
    size_t               bucket_count,
    bintr_node_hash_fn   node_hash,
    bintr_key_hash_fn    key_hash,
    bintr_node_eq_fn     node_eq,
    bintr_key_node_eq_fn key_eq,
    void                *cb_ctx);

BINTR_API void               bintr_hashtable_clear(bintr_hashtable_t *ht);
BINTR_API bool               bintr_hashtable_empty(const bintr_hashtable_t *ht);
BINTR_API size_t             bintr_hashtable_size(const bintr_hashtable_t *ht);
BINTR_API size_t             bintr_hashtable_bucket_count(const bintr_hashtable_t *ht);

/* Rehashes into a new caller-provided bucket array in O(N) using cached `node->hash`! */
BINTR_API bool               bintr_hashtable_rehash(
    bintr_hashtable_t *ht,
    bintr_hbucket_t   *new_buckets,
    size_t             new_bucket_count);

BINTR_API bool               bintr_hashtable_insert_unique(
    bintr_hashtable_t  *ht,
    bintr_hash_hook_t  *node,
    bintr_hash_hook_t **out_existing);
BINTR_API void               bintr_hashtable_insert_equal(bintr_hashtable_t *ht, bintr_hash_hook_t *node);

BINTR_API bintr_hash_hook_t *bintr_hashtable_find(const bintr_hashtable_t *ht, const void *key);
BINTR_API size_t             bintr_hashtable_count(const bintr_hashtable_t *ht, const void *key);
BINTR_API bool               bintr_hashtable_erase(bintr_hashtable_t *ht, bintr_hash_hook_t *node);
BINTR_API size_t             bintr_hashtable_erase_key(bintr_hashtable_t *ht, const void *key);

BINTR_API void               bintr_hash_iter_init(bintr_hash_iter_t *it, const bintr_hashtable_t *ht);
BINTR_API bintr_hash_hook_t *bintr_hash_iter_next(bintr_hash_iter_t *it);

#ifdef __cplusplus
}
#endif

#endif /* BINTR_H_INCLUDED */
