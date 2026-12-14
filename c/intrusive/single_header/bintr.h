/*
 * single_header/bintr.h - Single-Header Pure C Boost.Intrusive Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BINTR_IMPLEMENTATION
 *       #include "bintr.h"
 *     In all other files:
 *       #include "bintr.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BINTR_HEADER_ONLY
 *       #include "bintr.h"
 */
#ifdef BINTR_HEADER_ONLY
#  ifndef BINTR_STATIC
#    define BINTR_STATIC
#  endif
#  ifndef BINTR_IMPLEMENTATION
#    define BINTR_IMPLEMENTATION
#  endif
#endif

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

#ifdef BINTR_IMPLEMENTATION
#ifndef BINTR_IMPLEMENTATION_INCLUDED
#define BINTR_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BINTR_AMALGAMATED 1

/* --- Begin bintr_internal.h --- */
/*
 * bintr_internal.h - Internal definitions for pure C11 Boost.Intrusive port
 */

#ifndef BINTR_INTERNAL_H_INCLUDED
#define BINTR_INTERNAL_H_INCLUDED

#include <string.h>

#ifndef BINTR_INTERNAL
#  if defined(BINTR_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BINTR_INTERNAL static __attribute__((unused))
#    else
#      define BINTR_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BINTR_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BINTR_INTERNAL
#  endif
#endif

#define BINTR_RB_RED   0u
#define BINTR_RB_BLACK 1u

#endif /* BINTR_INTERNAL_H_INCLUDED */
/* --- End bintr_internal.h --- */

/* --- Begin bintr_lists_hash.c --- */
/*
 * bintr_lists_hash.c - Zero-allocation intrusive list, slist, and hashtable
 */


/* =========================================================================
 * 1. Intrusive Circular Doubly-Linked `list` (`bintr_list_t`)
 * ========================================================================= */
BINTR_API void bintr_list_init(bintr_list_t *list) {
    if (!list) return;
    list->root.prev = &list->root;
    list->root.next = &list->root;
    list->count     = 0;
}

BINTR_API void bintr_list_clear(bintr_list_t *list) {
    if (!list) return;
    bintr_list_hook_t *cur = list->root.next;
    while (cur != &list->root) {
        bintr_list_hook_t *next = cur->next;
        cur->prev = NULL;
        cur->next = NULL;
        cur       = next;
    }
    list->root.prev = &list->root;
    list->root.next = &list->root;
    list->count     = 0;
}

BINTR_API bool bintr_list_empty(const bintr_list_t *list) {
    return !list || list->count == 0;
}

BINTR_API size_t bintr_list_size(const bintr_list_t *list) {
    return list ? list->count : 0;
}

BINTR_API bintr_list_hook_t *bintr_list_front(const bintr_list_t *list) {
    if (!list || list->count == 0) return NULL;
    return list->root.next;
}

BINTR_API bintr_list_hook_t *bintr_list_back(const bintr_list_t *list) {
    if (!list || list->count == 0) return NULL;
    return list->root.prev;
}

BINTR_API bintr_list_hook_t *bintr_list_next(const bintr_list_t *list, const bintr_list_hook_t *cur) {
    if (!list || !cur || cur->next == &list->root) return NULL;
    return cur->next;
}

BINTR_API bintr_list_hook_t *bintr_list_prev(const bintr_list_t *list, const bintr_list_hook_t *cur) {
    if (!list || !cur || cur->prev == &list->root) return NULL;
    return cur->prev;
}

BINTR_API void bintr_list_insert_before(bintr_list_t *list, bintr_list_hook_t *pos, bintr_list_hook_t *node) {
    if (!list || !pos || !node) return;
    bintr_list_hook_t *prev = pos->prev;
    node->next = pos;
    node->prev = prev;
    prev->next = node;
    pos->prev  = node;
    list->count++;
}

BINTR_API void bintr_list_insert_after(bintr_list_t *list, bintr_list_hook_t *pos, bintr_list_hook_t *node) {
    if (!list || !pos || !node) return;
    bintr_list_insert_before(list, pos->next, node);
}

BINTR_API void bintr_list_push_front(bintr_list_t *list, bintr_list_hook_t *node) {
    if (!list || !node) return;
    bintr_list_insert_before(list, list->root.next, node);
}

BINTR_API void bintr_list_push_back(bintr_list_t *list, bintr_list_hook_t *node) {
    if (!list || !node) return;
    bintr_list_insert_before(list, &list->root, node);
}

BINTR_API void bintr_list_hook_unlink(bintr_list_hook_t *node) {
    if (!node || !node->prev || !node->next) return;
    node->prev->next = node->next;
    node->next->prev = node->prev;
    node->prev = NULL;
    node->next = NULL;
}

BINTR_API void bintr_list_erase(bintr_list_t *list, bintr_list_hook_t *node) {
    if (!list || !node || list->count == 0 || node == &list->root) return;
    bintr_list_hook_unlink(node);
    list->count--;
}

BINTR_API bintr_list_hook_t *bintr_list_pop_front(bintr_list_t *list) {
    if (!list || list->count == 0) return NULL;
    bintr_list_hook_t *n = list->root.next;
    bintr_list_erase(list, n);
    return n;
}

BINTR_API bintr_list_hook_t *bintr_list_pop_back(bintr_list_t *list) {
    if (!list || list->count == 0) return NULL;
    bintr_list_hook_t *n = list->root.prev;
    bintr_list_erase(list, n);
    return n;
}

BINTR_API void bintr_list_splice(bintr_list_t *dst, bintr_list_hook_t *pos, bintr_list_t *src) {
    if (!dst || !src || dst == src || src->count == 0) return;
    if (!pos) pos = &dst->root;

    bintr_list_hook_t *first = src->root.next;
    bintr_list_hook_t *last  = src->root.prev;
    bintr_list_hook_t *before = pos->prev;

    before->next = first;
    first->prev  = before;
    last->next   = pos;
    pos->prev    = last;

    dst->count += src->count;
    src->root.prev = &src->root;
    src->root.next = &src->root;
    src->count     = 0;
}

BINTR_API void bintr_list_reverse(bintr_list_t *list) {
    if (!list || list->count <= 1u) return;
    bintr_list_hook_t *cur = &list->root;
    do {
        bintr_list_hook_t *tmp = cur->next;
        cur->next = cur->prev;
        cur->prev = tmp;
        cur = tmp;
    } while (cur != &list->root);
}

/* Bottom-up iterative O(N log N) merge sort (zero recursion, zero allocation) */
static bintr_list_hook_t *bi_list_merge_sorted(
    bintr_list_hook_t *a,
    bintr_list_hook_t *b,
    bintr_list_cmp_fn  cmp,
    void              *ctx)
{
    bintr_list_hook_t dummy;
    bintr_list_hook_t *tail = &dummy;
    dummy.next = NULL;

    while (a && b) {
        if (cmp(a, b, ctx) <= 0) {
            tail->next = a;
            a = a->next;
        } else {
            tail->next = b;
            b = b->next;
        }
        tail = tail->next;
    }
    tail->next = a ? a : b;
    return dummy.next;
}

BINTR_API void bintr_list_sort(bintr_list_t *list, bintr_list_cmp_fn cmp, void *ctx) {
    if (!list || !cmp || list->count <= 1u) return;

    /* Detach circular list into a NULL-terminated singly-linked chain */
    bintr_list_hook_t *head = list->root.next;
    list->root.prev->next = NULL;

    /* 64 merge bins handles up to 2^64 elements with O(1) stack space */
    bintr_list_hook_t *bins[64];
    memset(bins, 0, sizeof(bins));
    size_t max_bin = 0;

    while (head) {
        bintr_list_hook_t *carry = head;
        head = head->next;
        carry->next = NULL;

        size_t b = 0;
        while (b < 64u && bins[b] != NULL) {
            carry = bi_list_merge_sorted(bins[b], carry, cmp, ctx);
            bins[b] = NULL;
            b++;
        }
        if (b == 64u) b = 63u;
        bins[b] = carry;
        if (b > max_bin) max_bin = b;
    }

    bintr_list_hook_t *sorted = NULL;
    for (size_t b = 0; b <= max_bin; ++b) {
        if (bins[b]) {
            sorted = bi_list_merge_sorted(bins[b], sorted, cmp, ctx);
        }
    }

    /* Rebuild `prev` links and circular sentinel */
    bintr_list_hook_t *prev = &list->root;
    bintr_list_hook_t *cur  = sorted;
    while (cur) {
        cur->prev  = prev;
        prev->next = cur;
        prev       = cur;
        cur        = cur->next;
    }
    prev->next      = &list->root;
    list->root.prev = prev;
}

/* =========================================================================
 * 2. Intrusive Singly-Linked `slist` with Cached Tail (`bintr_slist_t`)
 * ========================================================================= */
BINTR_API void bintr_slist_init(bintr_slist_t *list) {
    if (!list) return;
    list->head  = NULL;
    list->tail  = NULL;
    list->count = 0;
}

BINTR_API void bintr_slist_clear(bintr_slist_t *list) {
    if (!list) return;
    bintr_slist_hook_t *cur = list->head;
    while (cur) {
        bintr_slist_hook_t *next = cur->next;
        cur->next = NULL;
        cur = next;
    }
    list->head  = NULL;
    list->tail  = NULL;
    list->count = 0;
}

BINTR_API bool bintr_slist_empty(const bintr_slist_t *list) {
    return !list || list->count == 0;
}

BINTR_API size_t bintr_slist_size(const bintr_slist_t *list) {
    return list ? list->count : 0;
}

BINTR_API bintr_slist_hook_t *bintr_slist_front(const bintr_slist_t *list) {
    return list ? list->head : NULL;
}

BINTR_API bintr_slist_hook_t *bintr_slist_back(const bintr_slist_t *list) {
    return list ? list->tail : NULL;
}

BINTR_API void bintr_slist_push_front(bintr_slist_t *list, bintr_slist_hook_t *node) {
    if (!list || !node) return;
    node->next = list->head;
    list->head = node;
    if (!list->tail) list->tail = node;
    list->count++;
}

BINTR_API void bintr_slist_push_back(bintr_slist_t *list, bintr_slist_hook_t *node) {
    if (!list || !node) return;
    node->next = NULL;
    if (list->tail) {
        list->tail->next = node;
        list->tail       = node;
    } else {
        list->head = list->tail = node;
    }
    list->count++;
}

BINTR_API bintr_slist_hook_t *bintr_slist_pop_front(bintr_slist_t *list) {
    if (!list || !list->head) return NULL;
    bintr_slist_hook_t *n = list->head;
    list->head = n->next;
    if (!list->head) list->tail = NULL;
    n->next = NULL;
    list->count--;
    return n;
}

BINTR_API void bintr_slist_insert_after(bintr_slist_t *list, bintr_slist_hook_t *prev, bintr_slist_hook_t *node) {
    if (!list || !node) return;
    if (!prev) {
        bintr_slist_push_front(list, node);
        return;
    }
    node->next = prev->next;
    prev->next = node;
    if (list->tail == prev) list->tail = node;
    list->count++;
}

BINTR_API bintr_slist_hook_t *bintr_slist_erase_after(bintr_slist_t *list, bintr_slist_hook_t *prev) {
    if (!list) return NULL;
    if (!prev) return bintr_slist_pop_front(list);
    bintr_slist_hook_t *victim = prev->next;
    if (!victim) return NULL;
    prev->next = victim->next;
    if (list->tail == victim) list->tail = prev;
    victim->next = NULL;
    list->count--;
    return victim;
}

BINTR_API bool bintr_slist_remove(bintr_slist_t *list, bintr_slist_hook_t *target) {
    if (!list || !target || !list->head) return false;
    if (list->head == target) {
        (void)bintr_slist_pop_front(list);
        return true;
    }
    bintr_slist_hook_t *prev = list->head;
    while (prev->next && prev->next != target) {
        prev = prev->next;
    }
    if (!prev->next) return false;
    (void)bintr_slist_erase_after(list, prev);
    return true;
}

BINTR_API void bintr_slist_reverse(bintr_slist_t *list) {
    if (!list || list->count <= 1u) return;
    bintr_slist_hook_t *old_head = list->head;
    bintr_slist_hook_t *prev     = NULL;
    bintr_slist_hook_t *cur      = list->head;
    while (cur) {
        bintr_slist_hook_t *next = cur->next;
        cur->next = prev;
        prev      = cur;
        cur       = next;
    }
    list->head = prev;
    list->tail = old_head;
}

static bintr_slist_hook_t *bi_slist_merge(
    bintr_slist_hook_t *a,
    bintr_slist_hook_t *b,
    bintr_slist_cmp_fn  cmp,
    void               *ctx)
{
    bintr_slist_hook_t dummy;
    bintr_slist_hook_t *tail = &dummy;
    dummy.next = NULL;

    while (a && b) {
        if (cmp(a, b, ctx) <= 0) {
            tail->next = a;
            a = a->next;
        } else {
            tail->next = b;
            b = b->next;
        }
        tail = tail->next;
    }
    tail->next = a ? a : b;
    return dummy.next;
}

BINTR_API void bintr_slist_sort(bintr_slist_t *list, bintr_slist_cmp_fn cmp, void *ctx) {
    if (!list || !cmp || list->count <= 1u) return;

    bintr_slist_hook_t *head = list->head;
    bintr_slist_hook_t *bins[64];
    memset(bins, 0, sizeof(bins));
    size_t max_bin = 0;

    while (head) {
        bintr_slist_hook_t *carry = head;
        head = head->next;
        carry->next = NULL;

        size_t b = 0;
        while (b < 64u && bins[b] != NULL) {
            carry = bi_slist_merge(bins[b], carry, cmp, ctx);
            bins[b] = NULL;
            b++;
        }
        if (b == 64u) b = 63u;
        bins[b] = carry;
        if (b > max_bin) max_bin = b;
    }

    bintr_slist_hook_t *sorted = NULL;
    for (size_t b = 0; b <= max_bin; ++b) {
        if (bins[b]) {
            sorted = bi_slist_merge(bins[b], sorted, cmp, ctx);
        }
    }

    list->head = sorted;
    bintr_slist_hook_t *t = sorted;
    while (t && t->next) t = t->next;
    list->tail = t;
}

/* =========================================================================
 * 5. Intrusive Zero-Allocation Hash Table (`bintr_hashtable_t`)
 * ========================================================================= */
BINTR_API bool bintr_hashtable_init(
    bintr_hashtable_t   *ht,
    bintr_hbucket_t     *buckets,
    size_t               bucket_count,
    bintr_node_hash_fn   node_hash,
    bintr_key_hash_fn    key_hash,
    bintr_node_eq_fn     node_eq,
    bintr_key_node_eq_fn key_eq,
    void                *cb_ctx)
{
    if (!ht || !buckets || bucket_count == 0 || !node_hash || !node_eq) return false;
    memset(buckets, 0, bucket_count * sizeof(bintr_hbucket_t));
    ht->buckets      = buckets;
    ht->bucket_count = bucket_count;
    ht->count        = 0;
    ht->node_hash    = node_hash;
    ht->key_hash     = key_hash;
    ht->node_eq      = node_eq;
    ht->key_eq       = key_eq;
    ht->cb_ctx       = cb_ctx;
    return true;
}

BINTR_API void bintr_hashtable_clear(bintr_hashtable_t *ht) {
    if (!ht || !ht->buckets) return;
    for (size_t i = 0; i < ht->bucket_count; ++i) {
        bintr_hash_hook_t *cur = ht->buckets[i].head;
        while (cur) {
            bintr_hash_hook_t *next = cur->next;
            cur->next = NULL;
            cur = next;
        }
        ht->buckets[i].head = NULL;
    }
    ht->count = 0;
}

BINTR_API bool   bintr_hashtable_empty(const bintr_hashtable_t *ht)        { return !ht || ht->count == 0; }
BINTR_API size_t bintr_hashtable_size(const bintr_hashtable_t *ht)         { return ht ? ht->count : 0; }
BINTR_API size_t bintr_hashtable_bucket_count(const bintr_hashtable_t *ht) { return ht ? ht->bucket_count : 0; }

BINTR_API bool bintr_hashtable_rehash(
    bintr_hashtable_t *ht,
    bintr_hbucket_t   *new_buckets,
    size_t             new_bucket_count)
{
    if (!ht || !new_buckets || new_bucket_count == 0 || new_buckets == ht->buckets) return false;
    memset(new_buckets, 0, new_bucket_count * sizeof(bintr_hbucket_t));

    for (size_t i = 0; i < ht->bucket_count; ++i) {
        bintr_hash_hook_t *cur = ht->buckets[i].head;
        ht->buckets[i].head = NULL;
        while (cur) {
            bintr_hash_hook_t *next = cur->next;
            /* Uses cached `cur->hash` without invoking hash callback! */
            size_t b = (size_t)(cur->hash % (uint64_t)new_bucket_count);
            cur->next = new_buckets[b].head;
            new_buckets[b].head = cur;
            cur = next;
        }
    }

    ht->buckets      = new_buckets;
    ht->bucket_count = new_bucket_count;
    return true;
}

BINTR_API bool bintr_hashtable_insert_unique(
    bintr_hashtable_t  *ht,
    bintr_hash_hook_t  *node,
    bintr_hash_hook_t **out_existing)
{
    if (out_existing) *out_existing = NULL;
    if (!ht || !node || ht->bucket_count == 0) return false;

    uint64_t h = ht->node_hash(node, ht->cb_ctx);
    size_t b   = (size_t)(h % (uint64_t)ht->bucket_count);

    for (bintr_hash_hook_t *cur = ht->buckets[b].head; cur != NULL; cur = cur->next) {
        if (cur->hash == h && ht->node_eq(cur, node, ht->cb_ctx)) {
            if (out_existing) *out_existing = cur;
            return false;
        }
    }

    node->hash = h;
    node->next = ht->buckets[b].head;
    ht->buckets[b].head = node;
    ht->count++;
    return true;
}

BINTR_API void bintr_hashtable_insert_equal(bintr_hashtable_t *ht, bintr_hash_hook_t *node) {
    if (!ht || !node || ht->bucket_count == 0) return;
    uint64_t h = ht->node_hash(node, ht->cb_ctx);
    size_t b   = (size_t)(h % (uint64_t)ht->bucket_count);

    node->hash = h;
    /* Group equal keys contiguously so multi-key iteration visits equal ranges together */
    for (bintr_hash_hook_t *cur = ht->buckets[b].head; cur != NULL; cur = cur->next) {
        if (cur->hash == h && ht->node_eq(cur, node, ht->cb_ctx)) {
            node->next = cur->next;
            cur->next  = node;
            ht->count++;
            return;
        }
    }

    node->next = ht->buckets[b].head;
    ht->buckets[b].head = node;
    ht->count++;
}

BINTR_API bintr_hash_hook_t *bintr_hashtable_find(const bintr_hashtable_t *ht, const void *key) {
    if (!ht || !ht->key_hash || !ht->key_eq || ht->count == 0) return NULL;
    uint64_t h = ht->key_hash(key, ht->cb_ctx);
    size_t b   = (size_t)(h % (uint64_t)ht->bucket_count);

    for (bintr_hash_hook_t *cur = ht->buckets[b].head; cur != NULL; cur = cur->next) {
        if (cur->hash == h && ht->key_eq(key, cur, ht->cb_ctx)) {
            return cur;
        }
    }
    return NULL;
}

BINTR_API size_t bintr_hashtable_count(const bintr_hashtable_t *ht, const void *key) {
    if (!ht || !ht->key_hash || !ht->key_eq || ht->count == 0) return 0;
    uint64_t h = ht->key_hash(key, ht->cb_ctx);
    size_t b   = (size_t)(h % (uint64_t)ht->bucket_count);
    size_t cnt = 0;
    for (bintr_hash_hook_t *cur = ht->buckets[b].head; cur != NULL; cur = cur->next) {
        if (cur->hash == h && ht->key_eq(key, cur, ht->cb_ctx)) {
            cnt++;
        }
    }
    return cnt;
}

BINTR_API bool bintr_hashtable_erase(bintr_hashtable_t *ht, bintr_hash_hook_t *node) {
    if (!ht || !node || ht->count == 0) return false;
    size_t b = (size_t)(node->hash % (uint64_t)ht->bucket_count);

    bintr_hash_hook_t **pp = &ht->buckets[b].head;
    while (*pp) {
        if (*pp == node) {
            *pp = node->next;
            node->next = NULL;
            ht->count--;
            return true;
        }
        pp = &(*pp)->next;
    }
    return false;
}

BINTR_API size_t bintr_hashtable_erase_key(bintr_hashtable_t *ht, const void *key) {
    if (!ht || !ht->key_hash || !ht->key_eq || ht->count == 0) return 0;
    uint64_t h = ht->key_hash(key, ht->cb_ctx);
    size_t b   = (size_t)(h % (uint64_t)ht->bucket_count);
    size_t erased = 0;

    bintr_hash_hook_t **pp = &ht->buckets[b].head;
    while (*pp) {
        bintr_hash_hook_t *cur = *pp;
        if (cur->hash == h && ht->key_eq(key, cur, ht->cb_ctx)) {
            *pp = cur->next;
            cur->next = NULL;
            ht->count--;
            erased++;
        } else {
            pp = &cur->next;
        }
    }
    return erased;
}

BINTR_API void bintr_hash_iter_init(bintr_hash_iter_t *it, const bintr_hashtable_t *ht) {
    if (!it) return;
    it->ht         = ht;
    it->bucket_idx = 0;
    it->cur        = NULL;
    if (!ht || ht->count == 0) return;
    for (size_t i = 0; i < ht->bucket_count; ++i) {
        if (ht->buckets[i].head) {
            it->bucket_idx = i;
            it->cur        = ht->buckets[i].head;
            break;
        }
    }
}

BINTR_API bintr_hash_hook_t *bintr_hash_iter_next(bintr_hash_iter_t *it) {
    if (!it || !it->ht || !it->cur) return NULL;
    bintr_hash_hook_t *out = it->cur;
    if (out->next) {
        it->cur = out->next;
        return out;
    }
    it->cur = NULL;
    for (size_t i = it->bucket_idx + 1u; i < it->ht->bucket_count; ++i) {
        if (it->ht->buckets[i].head) {
            it->bucket_idx = i;
            it->cur        = it->ht->buckets[i].head;
            break;
        }
    }
    return out;
}
/* --- End bintr_lists_hash.c --- */

/* --- Begin bintr_trees.c --- */
/*
 * bintr_trees.c - Zero-allocation intrusive Red-Black tree & AVL tree
 */


/* =========================================================================
 * 3. Intrusive Red-Black Tree (`bintr_rbtree_t`)
 * ========================================================================= */
static inline bool rb_is_red(const bintr_rb_hook_t *n) {
    return n != NULL && n->color == BINTR_RB_RED;
}

static inline bool rb_is_black(const bintr_rb_hook_t *n) {
    return n == NULL || n->color == BINTR_RB_BLACK;
}

static void rb_rotate_left(bintr_rbtree_t *t, bintr_rb_hook_t *x) {
    bintr_rb_hook_t *y = x->right;
    x->right = y->left;
    if (y->left) y->left->parent = x;
    y->parent = x->parent;
    if (!x->parent)             t->root = y;
    else if (x == x->parent->left) x->parent->left = y;
    else                        x->parent->right = y;
    y->left   = x;
    x->parent = y;
}

static void rb_rotate_right(bintr_rbtree_t *t, bintr_rb_hook_t *y) {
    bintr_rb_hook_t *x = y->left;
    y->left = x->right;
    if (x->right) x->right->parent = y;
    x->parent = y->parent;
    if (!y->parent)             t->root = x;
    else if (y == y->parent->left) y->parent->left = x;
    else                        y->parent->right = x;
    x->right  = y;
    y->parent = x;
}

static void rb_insert_fixup(bintr_rbtree_t *t, bintr_rb_hook_t *z) {
    while (rb_is_red(z->parent)) {
        bintr_rb_hook_t *p  = z->parent;
        bintr_rb_hook_t *gp = p->parent;
        if (p == gp->left) {
            bintr_rb_hook_t *u = gp->right;
            if (rb_is_red(u)) {
                p->color  = BINTR_RB_BLACK;
                u->color  = BINTR_RB_BLACK;
                gp->color = BINTR_RB_RED;
                z         = gp;
            } else {
                if (z == p->right) {
                    z = p;
                    rb_rotate_left(t, z);
                    p  = z->parent;
                    gp = p->parent;
                }
                p->color  = BINTR_RB_BLACK;
                gp->color = BINTR_RB_RED;
                rb_rotate_right(t, gp);
            }
        } else {
            bintr_rb_hook_t *u = gp->left;
            if (rb_is_red(u)) {
                p->color  = BINTR_RB_BLACK;
                u->color  = BINTR_RB_BLACK;
                gp->color = BINTR_RB_RED;
                z         = gp;
            } else {
                if (z == p->left) {
                    z = p;
                    rb_rotate_right(t, z);
                    p  = z->parent;
                    gp = p->parent;
                }
                p->color  = BINTR_RB_BLACK;
                gp->color = BINTR_RB_RED;
                rb_rotate_left(t, gp);
            }
        }
    }
    if (t->root) t->root->color = BINTR_RB_BLACK;
}

/* Swap structural links + color between two-child victim `z` and its leftmost right descendant `y` */
static void rb_swap_with_succ_safe(bintr_rbtree_t *t, bintr_rb_hook_t *z, bintr_rb_hook_t *y) {
    uint8_t tmp_c = z->color;
    z->color      = y->color;
    y->color      = tmp_c;

    bintr_rb_hook_t *zp = z->parent;
    bintr_rb_hook_t *zl = z->left;
    bintr_rb_hook_t *zr = z->right;
    bintr_rb_hook_t *yp = y->parent;
    bintr_rb_hook_t *yr = y->right; /* y->left is NULL */

    y->parent = zp;
    if (!zp)                t->root   = y;
    else if (zp->left == z) zp->left  = y;
    else                    zp->right = y;

    y->left    = zl;
    zl->parent = y;

    if (y == zr) {
        y->right  = z;
        z->parent = y;
    } else {
        y->right   = zr;
        zr->parent = y;
        yp->left   = z;
        z->parent  = yp;
    }
    z->left  = NULL;
    z->right = yr;
    if (yr) yr->parent = z;
}

static void rb_delete_fixup(bintr_rbtree_t *t, bintr_rb_hook_t *x, bintr_rb_hook_t *x_parent) {
    while (x != t->root && rb_is_black(x)) {
        if (x == x_parent->left) {
            bintr_rb_hook_t *w = x_parent->right;
            if (rb_is_red(w)) {
                w->color        = BINTR_RB_BLACK;
                x_parent->color = BINTR_RB_RED;
                rb_rotate_left(t, x_parent);
                w = x_parent->right;
            }
            if (rb_is_black(w->left) && rb_is_black(w->right)) {
                w->color = BINTR_RB_RED;
                x        = x_parent;
                x_parent = x->parent;
            } else {
                if (rb_is_black(w->right)) {
                    if (w->left) w->left->color = BINTR_RB_BLACK;
                    w->color = BINTR_RB_RED;
                    rb_rotate_right(t, w);
                    w = x_parent->right;
                }
                w->color        = x_parent->color;
                x_parent->color = BINTR_RB_BLACK;
                if (w->right) w->right->color = BINTR_RB_BLACK;
                rb_rotate_left(t, x_parent);
                x = t->root;
                break;
            }
        } else {
            bintr_rb_hook_t *w = x_parent->left;
            if (rb_is_red(w)) {
                w->color        = BINTR_RB_BLACK;
                x_parent->color = BINTR_RB_RED;
                rb_rotate_right(t, x_parent);
                w = x_parent->left;
            }
            if (rb_is_black(w->right) && rb_is_black(w->left)) {
                w->color = BINTR_RB_RED;
                x        = x_parent;
                x_parent = x->parent;
            } else {
                if (rb_is_black(w->left)) {
                    if (w->right) w->right->color = BINTR_RB_BLACK;
                    w->color = BINTR_RB_RED;
                    rb_rotate_left(t, w);
                    w = x_parent->left;
                }
                w->color        = x_parent->color;
                x_parent->color = BINTR_RB_BLACK;
                if (w->left) w->left->color = BINTR_RB_BLACK;
                rb_rotate_right(t, x_parent);
                x = t->root;
                break;
            }
        }
    }
    if (x) x->color = BINTR_RB_BLACK;
}

BINTR_API void bintr_rbtree_init(
    bintr_rbtree_t      *tree,
    bintr_rb_node_cmp_fn node_cmp,
    bintr_rb_key_cmp_fn  key_cmp,
    void                *cmp_ctx)
{
    if (!tree) return;
    tree->root     = NULL;
    tree->count    = 0;
    tree->node_cmp = node_cmp;
    tree->key_cmp  = key_cmp;
    tree->cmp_ctx  = cmp_ctx;
}

BINTR_API void bintr_rbtree_clear(bintr_rbtree_t *tree) {
    if (!tree) return;
    /* Iterative post-order unlink (O(N) time, O(1) space!) */
    bintr_rb_hook_t *cur = tree->root;
    while (cur) {
        if (cur->left) {
            cur = cur->left;
        } else if (cur->right) {
            cur = cur->right;
        } else {
            bintr_rb_hook_t *p = cur->parent;
            if (p) {
                if (p->left == cur) p->left = NULL;
                else                p->right = NULL;
            }
            cur->parent = NULL;
            cur->color  = BINTR_RB_RED;
            cur         = p;
        }
    }
    tree->root  = NULL;
    tree->count = 0;
}

BINTR_API bool   bintr_rbtree_empty(const bintr_rbtree_t *tree) { return !tree || tree->count == 0; }
BINTR_API size_t bintr_rbtree_size(const bintr_rbtree_t *tree)  { return tree ? tree->count : 0; }

BINTR_API bool bintr_rbtree_insert_unique(
    bintr_rbtree_t   *tree,
    bintr_rb_hook_t  *node,
    bintr_rb_hook_t **out_existing)
{
    if (out_existing) *out_existing = NULL;
    if (!tree || !node || !tree->node_cmp) return false;

    bintr_rb_hook_t *parent = NULL;
    bintr_rb_hook_t *cur    = tree->root;
    int last_cmp = 0;

    while (cur) {
        parent   = cur;
        last_cmp = tree->node_cmp(node, cur, tree->cmp_ctx);
        if (last_cmp == 0) {
            if (out_existing) *out_existing = cur;
            return false;
        }
        cur = (last_cmp < 0) ? cur->left : cur->right;
    }

    node->parent = parent;
    node->left   = NULL;
    node->right  = NULL;
    node->color  = BINTR_RB_RED;

    if (!parent)           tree->root    = node;
    else if (last_cmp < 0) parent->left  = node;
    else                   parent->right = node;

    tree->count++;
    rb_insert_fixup(tree, node);
    return true;
}

BINTR_API void bintr_rbtree_insert_equal(bintr_rbtree_t *tree, bintr_rb_hook_t *node) {
    if (!tree || !node || !tree->node_cmp) return;

    bintr_rb_hook_t *parent = NULL;
    bintr_rb_hook_t *cur    = tree->root;
    bool go_left = false;

    while (cur) {
        parent = cur;
        int c  = tree->node_cmp(node, cur, tree->cmp_ctx);
        go_left = (c < 0); /* Equal keys go right to preserve insertion order */
        cur = go_left ? cur->left : cur->right;
    }

    node->parent = parent;
    node->left   = NULL;
    node->right  = NULL;
    node->color  = BINTR_RB_RED;

    if (!parent)      tree->root    = node;
    else if (go_left) parent->left  = node;
    else              parent->right = node;

    tree->count++;
    rb_insert_fixup(tree, node);
}

BINTR_API void bintr_rbtree_erase(bintr_rbtree_t *tree, bintr_rb_hook_t *z) {
    if (!tree || !z || tree->count == 0) return;

    if (z->left && z->right) {
        bintr_rb_hook_t *succ = z->right;
        while (succ->left) succ = succ->left;
        rb_swap_with_succ_safe(tree, z, succ);
    }

    /* Now `z` has at most one child */
    bintr_rb_hook_t *child    = z->left ? z->left : z->right;
    bintr_rb_hook_t *z_parent = z->parent;
    uint8_t removed_color     = z->color;

    if (child) child->parent = z_parent;
    if (!z_parent)               tree->root      = child;
    else if (z == z_parent->left) z_parent->left = child;
    else                         z_parent->right = child;

    z->parent = NULL;
    z->left   = NULL;
    z->right  = NULL;
    tree->count--;

    if (removed_color == BINTR_RB_BLACK && tree->root) {
        rb_delete_fixup(tree, child, z_parent);
    } else if (tree->root) {
        tree->root->color = BINTR_RB_BLACK;
    }
}

BINTR_API void bintr_rbtree_replace_node(
    bintr_rbtree_t  *tree,
    bintr_rb_hook_t *victim,
    bintr_rb_hook_t *replacement)
{
    if (!tree || !victim || !replacement || victim == replacement) return;
    *replacement = *victim;
    if (replacement->left)  replacement->left->parent  = replacement;
    if (replacement->right) replacement->right->parent = replacement;
    if (!replacement->parent)                       tree->root = replacement;
    else if (replacement->parent->left == victim)   replacement->parent->left = replacement;
    else                                            replacement->parent->right = replacement;
    victim->parent = victim->left = victim->right = NULL;
}

BINTR_API bintr_rb_hook_t *bintr_rbtree_lower_bound(const bintr_rbtree_t *tree, const void *key) {
    if (!tree || !tree->key_cmp) return NULL;
    bintr_rb_hook_t *res = NULL;
    bintr_rb_hook_t *cur = tree->root;
    while (cur) {
        /* `key_cmp(key, cur) <= 0` means `cur >= key` */
        if (tree->key_cmp(key, cur, tree->cmp_ctx) <= 0) {
            res = cur;
            cur = cur->left;
        } else {
            cur = cur->right;
        }
    }
    return res;
}

BINTR_API bintr_rb_hook_t *bintr_rbtree_upper_bound(const bintr_rbtree_t *tree, const void *key) {
    if (!tree || !tree->key_cmp) return NULL;
    bintr_rb_hook_t *res = NULL;
    bintr_rb_hook_t *cur = tree->root;
    while (cur) {
        /* `key_cmp(key, cur) < 0` means `cur > key` */
        if (tree->key_cmp(key, cur, tree->cmp_ctx) < 0) {
            res = cur;
            cur = cur->left;
        } else {
            cur = cur->right;
        }
    }
    return res;
}

BINTR_API bintr_rb_hook_t *bintr_rbtree_find(const bintr_rbtree_t *tree, const void *key) {
    bintr_rb_hook_t *lb = bintr_rbtree_lower_bound(tree, key);
    if (lb && tree->key_cmp(key, lb, tree->cmp_ctx) == 0) return lb;
    return NULL;
}

BINTR_API size_t bintr_rbtree_erase_key(bintr_rbtree_t *tree, const void *key) {
    if (!tree || !tree->key_cmp) return 0;
    size_t erased = 0;
    bintr_rb_hook_t *cur = bintr_rbtree_lower_bound(tree, key);
    while (cur && tree->key_cmp(key, cur, tree->cmp_ctx) == 0) {
        bintr_rb_hook_t *next = bintr_rbtree_next(cur);
        bintr_rbtree_erase(tree, cur);
        erased++;
        cur = next;
    }
    return erased;
}

BINTR_API bintr_rb_hook_t *bintr_rbtree_first(const bintr_rbtree_t *tree) {
    if (!tree || !tree->root) return NULL;
    bintr_rb_hook_t *n = tree->root;
    while (n->left) n = n->left;
    return n;
}

BINTR_API bintr_rb_hook_t *bintr_rbtree_last(const bintr_rbtree_t *tree) {
    if (!tree || !tree->root) return NULL;
    bintr_rb_hook_t *n = tree->root;
    while (n->right) n = n->right;
    return n;
}

BINTR_API bintr_rb_hook_t *bintr_rbtree_next(const bintr_rb_hook_t *node) {
    if (!node) return NULL;
    if (node->right) {
        bintr_rb_hook_t *n = node->right;
        while (n->left) n = n->left;
        return n;
    }
    const bintr_rb_hook_t *cur = node;
    bintr_rb_hook_t *p = cur->parent;
    while (p && cur == p->right) {
        cur = p;
        p   = p->parent;
    }
    return p;
}

BINTR_API bintr_rb_hook_t *bintr_rbtree_prev(const bintr_rb_hook_t *node) {
    if (!node) return NULL;
    if (node->left) {
        bintr_rb_hook_t *n = node->left;
        while (n->right) n = n->right;
        return n;
    }
    const bintr_rb_hook_t *cur = node;
    bintr_rb_hook_t *p = cur->parent;
    while (p && cur == p->left) {
        cur = p;
        p   = p->parent;
    }
    return p;
}

static int rb_verify_rec(const bintr_rbtree_t *t, const bintr_rb_hook_t *n, const bintr_rb_hook_t *expected_p, size_t *visited) {
    if (!n) return 1;
    if (n->parent != expected_p) return -1;
    if (rb_is_red(n) && (rb_is_red(n->left) || rb_is_red(n->right))) return -1;
    if (n->left && t->node_cmp(n->left, n, t->cmp_ctx) > 0) return -1;
    if (n->right && t->node_cmp(n, n->right, t->cmp_ctx) > 0) return -1;

    (*visited)++;
    int bl = rb_verify_rec(t, n->left, n, visited);
    if (bl < 0) return -1;
    int br = rb_verify_rec(t, n->right, n, visited);
    if (br < 0 || bl != br) return -1;
    return bl + (rb_is_black(n) ? 1 : 0);
}

BINTR_API bool bintr_rbtree_verify(const bintr_rbtree_t *tree) {
    if (!tree) return false;
    if (!tree->root) return tree->count == 0;
    if (rb_is_red(tree->root)) return false;
    size_t visited = 0;
    int bh = rb_verify_rec(tree, tree->root, NULL, &visited);
    return bh > 0 && visited == tree->count;
}

/* =========================================================================
 * 4. Intrusive AVL Height-Balanced Tree (`bintr_avltree_t`)
 * ========================================================================= */
static inline int32_t avl_h(const bintr_avl_hook_t *n) {
    return n ? n->height : 0;
}

static inline void avl_update_h(bintr_avl_hook_t *n) {
    int32_t hl = avl_h(n->left);
    int32_t hr = avl_h(n->right);
    n->height  = 1 + (hl > hr ? hl : hr);
}

static inline int32_t avl_bf(const bintr_avl_hook_t *n) {
    return n ? (avl_h(n->left) - avl_h(n->right)) : 0;
}

static bintr_avl_hook_t *avl_rotate_left(bintr_avltree_t *t, bintr_avl_hook_t *x) {
    bintr_avl_hook_t *y = x->right;
    x->right = y->left;
    if (y->left) y->left->parent = x;
    y->parent = x->parent;
    if (!x->parent)              t->root         = y;
    else if (x == x->parent->left) x->parent->left = y;
    else                         x->parent->right = y;
    y->left   = x;
    x->parent = y;
    avl_update_h(x);
    avl_update_h(y);
    return y;
}

static bintr_avl_hook_t *avl_rotate_right(bintr_avltree_t *t, bintr_avl_hook_t *y) {
    bintr_avl_hook_t *x = y->left;
    y->left = x->right;
    if (x->right) x->right->parent = y;
    x->parent = y->parent;
    if (!y->parent)              t->root         = x;
    else if (y == y->parent->left) y->parent->left = x;
    else                         y->parent->right = x;
    x->right  = y;
    y->parent = x;
    avl_update_h(y);
    avl_update_h(x);
    return x;
}

static void avl_rebalance_up(bintr_avltree_t *t, bintr_avl_hook_t *cur) {
    while (cur) {
        avl_update_h(cur);
        int32_t bf = avl_bf(cur);
        if (bf > 1) {
            if (avl_bf(cur->left) < 0) {
                (void)avl_rotate_left(t, cur->left);
            }
            cur = avl_rotate_right(t, cur);
        } else if (bf < -1) {
            if (avl_bf(cur->right) > 0) {
                (void)avl_rotate_right(t, cur->right);
            }
            cur = avl_rotate_left(t, cur);
        }
        cur = cur->parent;
    }
}

static void avl_swap_with_succ(bintr_avltree_t *t, bintr_avl_hook_t *z, bintr_avl_hook_t *y) {
    int32_t tmp_h = z->height;
    z->height     = y->height;
    y->height     = tmp_h;

    bintr_avl_hook_t *zp = z->parent;
    bintr_avl_hook_t *zl = z->left;
    bintr_avl_hook_t *zr = z->right;
    bintr_avl_hook_t *yp = y->parent;
    bintr_avl_hook_t *yr = y->right;

    y->parent = zp;
    if (!zp)                t->root   = y;
    else if (zp->left == z) zp->left  = y;
    else                    zp->right = y;

    y->left    = zl;
    zl->parent = y;

    if (y == zr) {
        y->right  = z;
        z->parent = y;
    } else {
        y->right   = zr;
        zr->parent = y;
        yp->left   = z;
        z->parent  = yp;
    }
    z->left  = NULL;
    z->right = yr;
    if (yr) yr->parent = z;
}

BINTR_API void bintr_avltree_init(
    bintr_avltree_t      *tree,
    bintr_avl_node_cmp_fn node_cmp,
    bintr_avl_key_cmp_fn  key_cmp,
    void                 *cmp_ctx)
{
    if (!tree) return;
    tree->root     = NULL;
    tree->count    = 0;
    tree->node_cmp = node_cmp;
    tree->key_cmp  = key_cmp;
    tree->cmp_ctx  = cmp_ctx;
}

BINTR_API void bintr_avltree_clear(bintr_avltree_t *tree) {
    if (!tree) return;
    bintr_avl_hook_t *cur = tree->root;
    while (cur) {
        if (cur->left) {
            cur = cur->left;
        } else if (cur->right) {
            cur = cur->right;
        } else {
            bintr_avl_hook_t *p = cur->parent;
            if (p) {
                if (p->left == cur) p->left = NULL;
                else                p->right = NULL;
            }
            cur->parent = NULL;
            cur->height = 1;
            cur         = p;
        }
    }
    tree->root  = NULL;
    tree->count = 0;
}

BINTR_API bool   bintr_avltree_empty(const bintr_avltree_t *tree) { return !tree || tree->count == 0; }
BINTR_API size_t bintr_avltree_size(const bintr_avltree_t *tree)  { return tree ? tree->count : 0; }

BINTR_API bool bintr_avltree_insert_unique(
    bintr_avltree_t   *tree,
    bintr_avl_hook_t  *node,
    bintr_avl_hook_t **out_existing)
{
    if (out_existing) *out_existing = NULL;
    if (!tree || !node || !tree->node_cmp) return false;

    bintr_avl_hook_t *parent = NULL;
    bintr_avl_hook_t *cur    = tree->root;
    int last_cmp = 0;

    while (cur) {
        parent   = cur;
        last_cmp = tree->node_cmp(node, cur, tree->cmp_ctx);
        if (last_cmp == 0) {
            if (out_existing) *out_existing = cur;
            return false;
        }
        cur = (last_cmp < 0) ? cur->left : cur->right;
    }

    node->parent = parent;
    node->left   = NULL;
    node->right  = NULL;
    node->height = 1;

    if (!parent)           tree->root    = node;
    else if (last_cmp < 0) parent->left  = node;
    else                   parent->right = node;

    tree->count++;
    avl_rebalance_up(tree, parent);
    return true;
}

BINTR_API void bintr_avltree_insert_equal(bintr_avltree_t *tree, bintr_avl_hook_t *node) {
    if (!tree || !node || !tree->node_cmp) return;

    bintr_avl_hook_t *parent = NULL;
    bintr_avl_hook_t *cur    = tree->root;
    bool go_left = false;

    while (cur) {
        parent  = cur;
        int c   = tree->node_cmp(node, cur, tree->cmp_ctx);
        go_left = (c < 0);
        cur     = go_left ? cur->left : cur->right;
    }

    node->parent = parent;
    node->left   = NULL;
    node->right  = NULL;
    node->height = 1;

    if (!parent)      tree->root    = node;
    else if (go_left) parent->left  = node;
    else              parent->right = node;

    tree->count++;
    avl_rebalance_up(tree, parent);
}

BINTR_API void bintr_avltree_erase(bintr_avltree_t *tree, bintr_avl_hook_t *z) {
    if (!tree || !z || tree->count == 0) return;

    if (z->left && z->right) {
        bintr_avl_hook_t *succ = z->right;
        while (succ->left) succ = succ->left;
        avl_swap_with_succ(tree, z, succ);
    }

    bintr_avl_hook_t *child    = z->left ? z->left : z->right;
    bintr_avl_hook_t *z_parent = z->parent;

    if (child) child->parent = z_parent;
    if (!z_parent)                tree->root      = child;
    else if (z == z_parent->left) z_parent->left  = child;
    else                          z_parent->right = child;

    z->parent = NULL;
    z->left   = NULL;
    z->right  = NULL;
    z->height = 1;
    tree->count--;

    if (z_parent) {
        avl_rebalance_up(tree, z_parent);
    }
}

BINTR_API bintr_avl_hook_t *bintr_avltree_lower_bound(const bintr_avltree_t *tree, const void *key) {
    if (!tree || !tree->key_cmp) return NULL;
    bintr_avl_hook_t *res = NULL;
    bintr_avl_hook_t *cur = tree->root;
    while (cur) {
        if (tree->key_cmp(key, cur, tree->cmp_ctx) <= 0) {
            res = cur;
            cur = cur->left;
        } else {
            cur = cur->right;
        }
    }
    return res;
}

BINTR_API bintr_avl_hook_t *bintr_avltree_upper_bound(const bintr_avltree_t *tree, const void *key) {
    if (!tree || !tree->key_cmp) return NULL;
    bintr_avl_hook_t *res = NULL;
    bintr_avl_hook_t *cur = tree->root;
    while (cur) {
        if (tree->key_cmp(key, cur, tree->cmp_ctx) < 0) {
            res = cur;
            cur = cur->left;
        } else {
            cur = cur->right;
        }
    }
    return res;
}

BINTR_API bintr_avl_hook_t *bintr_avltree_find(const bintr_avltree_t *tree, const void *key) {
    bintr_avl_hook_t *lb = bintr_avltree_lower_bound(tree, key);
    if (lb && tree->key_cmp(key, lb, tree->cmp_ctx) == 0) return lb;
    return NULL;
}

BINTR_API size_t bintr_avltree_erase_key(bintr_avltree_t *tree, const void *key) {
    if (!tree || !tree->key_cmp) return 0;
    size_t erased = 0;
    bintr_avl_hook_t *cur = bintr_avltree_lower_bound(tree, key);
    while (cur && tree->key_cmp(key, cur, tree->cmp_ctx) == 0) {
        bintr_avl_hook_t *next = bintr_avltree_next(cur);
        bintr_avltree_erase(tree, cur);
        erased++;
        cur = next;
    }
    return erased;
}

BINTR_API bintr_avl_hook_t *bintr_avltree_first(const bintr_avltree_t *tree) {
    if (!tree || !tree->root) return NULL;
    bintr_avl_hook_t *n = tree->root;
    while (n->left) n = n->left;
    return n;
}

BINTR_API bintr_avl_hook_t *bintr_avltree_last(const bintr_avltree_t *tree) {
    if (!tree || !tree->root) return NULL;
    bintr_avl_hook_t *n = tree->root;
    while (n->right) n = n->right;
    return n;
}

BINTR_API bintr_avl_hook_t *bintr_avltree_next(const bintr_avl_hook_t *node) {
    if (!node) return NULL;
    if (node->right) {
        bintr_avl_hook_t *n = node->right;
        while (n->left) n = n->left;
        return n;
    }
    const bintr_avl_hook_t *cur = node;
    bintr_avl_hook_t *p = cur->parent;
    while (p && cur == p->right) {
        cur = p;
        p   = p->parent;
    }
    return p;
}

BINTR_API bintr_avl_hook_t *bintr_avltree_prev(const bintr_avl_hook_t *node) {
    if (!node) return NULL;
    if (node->left) {
        bintr_avl_hook_t *n = node->left;
        while (n->right) n = n->right;
        return n;
    }
    const bintr_avl_hook_t *cur = node;
    bintr_avl_hook_t *p = cur->parent;
    while (p && cur == p->left) {
        cur = p;
        p   = p->parent;
    }
    return p;
}

static int32_t avl_verify_rec(const bintr_avltree_t *t, const bintr_avl_hook_t *n, const bintr_avl_hook_t *expected_p, size_t *visited) {
    if (!n) return 0;
    if (n->parent != expected_p) return -1;
    if (n->left && t->node_cmp(n->left, n, t->cmp_ctx) > 0) return -1;
    if (n->right && t->node_cmp(n, n->right, t->cmp_ctx) > 0) return -1;

    (*visited)++;
    int32_t hl = avl_verify_rec(t, n->left, n, visited);
    if (hl < 0) return -1;
    int32_t hr = avl_verify_rec(t, n->right, n, visited);
    if (hr < 0) return -1;
    int32_t bf = hl - hr;
    if (bf < -1 || bf > 1) return -1;
    int32_t real_h = 1 + (hl > hr ? hl : hr);
    if (n->height != real_h) return -1;
    return real_h;
}

BINTR_API bool bintr_avltree_verify(const bintr_avltree_t *tree) {
    if (!tree) return false;
    if (!tree->root) return tree->count == 0;
    size_t visited = 0;
    int32_t h = avl_verify_rec(tree, tree->root, NULL, &visited);
    return h > 0 && visited == tree->count;
}
/* --- End bintr_trees.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BINTR_IMPLEMENTATION_INCLUDED */
#endif /* BINTR_IMPLEMENTATION */
