/*
 * bunord.h - Pure C Port of Boost.Unordered + Boost.Container_Hash
 *
 * Zero-dependency ISO C11 implementation (sharing only the common
 * `booster_alloc_t` callback struct signature so `c/container` PMR arenas
 * plug directly into `c/unordered` without cross-header dependencies):
 *   1. Built-in Fast Hashing (Boost.Container_Hash):
 *      64-bit unaligned-safe byte mixer, scalar/pointer/float/C-string hashes,
 *      `bunord_hash_combine`, and `bunord_hash_range`.
 *   2. Open-Addressing 16-Way Metadata Hash Tables:
 *      - `bunord_flat_map_t` (`unordered_flat_map` & `unordered_flat_set` when
 *        `val_size == 0`): 16-byte control groups (7-bit h2 tags + SSE2 /
 *        portable 64-bit SWAR parallel group probing) with triangular probing
 *        and 87.5% max load factor.
 *      - `bunord_node_map_t` (`unordered_node_map` & `unordered_node_set` when
 *        `val_size == 0`): 16-way open-addressed metadata + node-pointer slots
 *        guaranteeing key/value pointer stability across inserts and rehashes.
 *   3. Thread-Safe Concurrent Hash Table:
 *      - `bunord_cflat_map_t` (`concurrent_flat_map` & `concurrent_flat_set`):
 *        power-of-two sharded 16-way flat tables with per-shard reader-writer
 *        locks and Boost 1.83+ visitation API (`visit`, `visit_mut`,
 *        `insert_or_visit`, `get_copy`, `erase_if`, `visit_all`).
 */

#ifndef BUNORD_H_INCLUDED
#define BUNORD_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BUNORD_API
#  if defined(BUNORD_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BUNORD_API static __attribute__((unused))
#    else
#      define BUNORD_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BUNORD_SHARED_BUILD)
#      define BUNORD_API __declspec(dllexport)
#    elif defined(BUNORD_SHARED)
#      define BUNORD_API __declspec(dllimport)
#    else
#      define BUNORD_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BUNORD_API __attribute__((visibility("default")))
#  else
#    define BUNORD_API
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

typedef booster_alloc_t bunord_alloc_t;

BUNORD_API bunord_alloc_t *bunord_default_alloc(void);

/* Generic Hash & Key-Equality Callbacks
 * Note: Passing `hash_fn == NULL` hashes `key_size` bytes via `bunord_hash_bytes`;
 *       passing `eq_fn == NULL` compares `key_size` bytes via `memcmp`. */
typedef uint64_t (*bunord_hash_fn)(const void *key, void *ctx);
typedef bool     (*bunord_eq_fn)(const void *key_a, const void *key_b, void *ctx);

/* =========================================================================
 * 1. Boost.Container_Hash Primitives
 * ========================================================================= */
BUNORD_API uint64_t bunord_hash_bytes(const void *data, size_t len, uint64_t seed);
BUNORD_API uint64_t bunord_hash_combine(uint64_t seed, uint64_t value);
BUNORD_API uint64_t bunord_hash_range(const void *base, size_t count, size_t elem_size, bunord_hash_fn elem_hash, void *ctx);

BUNORD_API uint64_t bunord_hash_u64(uint64_t x);
BUNORD_API uint64_t bunord_hash_i64(int64_t x);
BUNORD_API uint64_t bunord_hash_u32(uint32_t x);
BUNORD_API uint64_t bunord_hash_i32(int32_t x);
BUNORD_API uint64_t bunord_hash_f64(double d); /* Canonicalizes -0.0 == +0.0 */
BUNORD_API uint64_t bunord_hash_ptr(const void *p);
BUNORD_API uint64_t bunord_hash_cstr(const char *s);

/* Ready-to-use callback adapters for C-string pointer keys (`const char *`) & scalars */
BUNORD_API uint64_t bunord_cb_hash_cstr(const void *key_cstr_ptr, void *ctx);
BUNORD_API bool     bunord_cb_eq_cstr(const void *a_cstr_ptr, const void *b_cstr_ptr, void *ctx);
BUNORD_API uint64_t bunord_cb_hash_i32(const void *key, void *ctx);
BUNORD_API uint64_t bunord_cb_hash_i64(const void *key, void *ctx);
BUNORD_API uint64_t bunord_cb_hash_u64(const void *key, void *ctx);

/* =========================================================================
 * 2. Open-Addressing 16-Way `unordered_flat_map` & `unordered_flat_set`
 *    Pass `val_size == 0` for `unordered_flat_set` (zero value overhead).
 * ========================================================================= */
typedef struct bunord_flat_map {
    uint8_t        *ctrl;       /* 16-byte aligned metadata array (num_groups * 16) */
    unsigned char  *slots;      /* Inline [key][val] array (capacity * slot_stride) */
    size_t          num_groups; /* Power of 2 (0 when empty)                        */
    size_t          size;       /* Active element count                             */
    size_t          growth_left;/* Remaining empty slots before rehash/compaction   */
    size_t          key_size;
    size_t          val_size;
    size_t          val_offset;
    size_t          slot_stride;
    bunord_hash_fn  hash_fn;
    bunord_eq_fn    eq_fn;
    void           *cb_ctx;
    bunord_alloc_t *alloc;
} bunord_flat_map_t;

typedef struct bunord_flat_iter {
    const bunord_flat_map_t *map;
    size_t                   index;
    const void              *key;
    void                    *val; /* Points to key when val_size == 0 (set mode) */
} bunord_flat_iter_t;

BUNORD_API bool   bunord_flat_map_init(
    bunord_flat_map_t *m,
    size_t             key_size,
    size_t             val_size,
    bunord_hash_fn     hash_fn, /* NULL => bunord_hash_bytes */
    bunord_eq_fn       eq_fn,   /* NULL => memcmp            */
    void              *cb_ctx,
    bunord_alloc_t    *alloc);  /* NULL => bunord_default_alloc() */

BUNORD_API void   bunord_flat_map_destroy(bunord_flat_map_t *m);
BUNORD_API void   bunord_flat_map_clear(bunord_flat_map_t *m);
BUNORD_API size_t bunord_flat_map_size(const bunord_flat_map_t *m);
BUNORD_API bool   bunord_flat_map_empty(const bunord_flat_map_t *m);
BUNORD_API size_t bunord_flat_map_capacity(const bunord_flat_map_t *m);
BUNORD_API size_t bunord_flat_map_max_load(const bunord_flat_map_t *m);
BUNORD_API double bunord_flat_map_load_factor(const bunord_flat_map_t *m);

BUNORD_API bool   bunord_flat_map_reserve(bunord_flat_map_t *m, size_t min_elements);
BUNORD_API bool   bunord_flat_map_rehash(bunord_flat_map_t *m, size_t min_buckets);

BUNORD_API bool        bunord_flat_map_insert(bunord_flat_map_t *m, const void *key, const void *val, bool *out_inserted);
BUNORD_API bool        bunord_flat_map_insert_or_assign(bunord_flat_map_t *m, const void *key, const void *val, bool *out_inserted);
BUNORD_API void       *bunord_flat_map_get(const bunord_flat_map_t *m, const void *key);
BUNORD_API const void *bunord_flat_map_find_key(const bunord_flat_map_t *m, const void *key);
BUNORD_API bool        bunord_flat_map_contains(const bunord_flat_map_t *m, const void *key);
BUNORD_API bool        bunord_flat_map_erase(bunord_flat_map_t *m, const void *key);

BUNORD_API void bunord_flat_iter_init(bunord_flat_iter_t *it, const bunord_flat_map_t *m);
BUNORD_API bool bunord_flat_iter_next(bunord_flat_iter_t *it);

/* =========================================================================
 * 3. Pointer-Stable `unordered_node_map` & `unordered_node_set`
 *    Same 16-way control-byte lookup speed, with individually allocated
 *    nodes so key & value pointers NEVER invalidate across inserts/rehashes.
 * ========================================================================= */
typedef struct bunord_node_map {
    uint8_t        *ctrl;
    void          **nodes;      /* Array of node pointers (num_groups * 16) */
    size_t          num_groups;
    size_t          size;
    size_t          growth_left;
    size_t          key_size;
    size_t          val_size;
    size_t          val_offset;
    size_t          node_bytes;
    bunord_hash_fn  hash_fn;
    bunord_eq_fn    eq_fn;
    void           *cb_ctx;
    bunord_alloc_t *alloc;
} bunord_node_map_t;

typedef struct bunord_node_iter {
    const bunord_node_map_t *map;
    size_t                   index;
    const void              *key;
    void                    *val;
} bunord_node_iter_t;

BUNORD_API bool   bunord_node_map_init(
    bunord_node_map_t *m,
    size_t             key_size,
    size_t             val_size,
    bunord_hash_fn     hash_fn,
    bunord_eq_fn       eq_fn,
    void              *cb_ctx,
    bunord_alloc_t    *alloc);

BUNORD_API void   bunord_node_map_destroy(bunord_node_map_t *m);
BUNORD_API void   bunord_node_map_clear(bunord_node_map_t *m);
BUNORD_API size_t bunord_node_map_size(const bunord_node_map_t *m);
BUNORD_API bool   bunord_node_map_empty(const bunord_node_map_t *m);
BUNORD_API size_t bunord_node_map_capacity(const bunord_node_map_t *m);

BUNORD_API bool   bunord_node_map_reserve(bunord_node_map_t *m, size_t min_elements);
BUNORD_API bool   bunord_node_map_rehash(bunord_node_map_t *m, size_t min_buckets);

/* Returns stable pointer to value (or key when val_size == 0), or NULL on OOM */
BUNORD_API void       *bunord_node_map_insert(bunord_node_map_t *m, const void *key, const void *val, bool *out_inserted);
BUNORD_API void       *bunord_node_map_insert_or_assign(bunord_node_map_t *m, const void *key, const void *val, bool *out_inserted);
BUNORD_API void       *bunord_node_map_get(const bunord_node_map_t *m, const void *key);
BUNORD_API const void *bunord_node_map_find_key(const bunord_node_map_t *m, const void *key);
BUNORD_API bool        bunord_node_map_contains(const bunord_node_map_t *m, const void *key);
BUNORD_API bool        bunord_node_map_erase(bunord_node_map_t *m, const void *key);

BUNORD_API void bunord_node_iter_init(bunord_node_iter_t *it, const bunord_node_map_t *m);
BUNORD_API bool bunord_node_iter_next(bunord_node_iter_t *it);

/* =========================================================================
 * 4. Thread-Safe `concurrent_flat_map` & `concurrent_flat_set`
 *    Striped power-of-two shards with per-shard reader-writer locks and
 *    Boost 1.83+ visitation semantics.
 * ========================================================================= */
#define BUNORD_DEFAULT_SHARDS 64u

typedef void (*bunord_visit_const_fn)(const void *key, const void *val, void *user_ctx);
typedef void (*bunord_visit_mut_fn)(const void *key, void *val, void *user_ctx);
typedef bool (*bunord_kv_pred_fn)(const void *key, const void *val, void *user_ctx);

typedef struct bunord_cflat_shard bunord_cflat_shard_t;

typedef struct bunord_cflat_map {
    bunord_cflat_shard_t *shards;
    size_t                num_shards; /* Power of 2 */
    size_t                shard_mask;
    size_t                key_size;
    size_t                val_size;
    bunord_hash_fn        hash_fn;
    bunord_eq_fn          eq_fn;
    void                 *cb_ctx;
    bunord_alloc_t       *alloc;
} bunord_cflat_map_t;

BUNORD_API bool   bunord_cflat_map_init(
    bunord_cflat_map_t *cm,
    size_t              key_size,
    size_t              val_size,
    size_t              num_shards, /* 0 => BUNORD_DEFAULT_SHARDS (64), rounded to power of 2 */
    bunord_hash_fn      hash_fn,
    bunord_eq_fn        eq_fn,
    void               *cb_ctx,
    bunord_alloc_t     *alloc);

BUNORD_API void   bunord_cflat_map_destroy(bunord_cflat_map_t *cm);
BUNORD_API void   bunord_cflat_map_clear(bunord_cflat_map_t *cm);
BUNORD_API size_t bunord_cflat_map_size(const bunord_cflat_map_t *cm);
BUNORD_API bool   bunord_cflat_map_empty(const bunord_cflat_map_t *cm);
BUNORD_API bool   bunord_cflat_map_reserve(bunord_cflat_map_t *cm, size_t total_min_elements);

/* Shared-lock read operations */
BUNORD_API bool   bunord_cflat_map_contains(const bunord_cflat_map_t *cm, const void *key);
BUNORD_API bool   bunord_cflat_map_get_copy(const bunord_cflat_map_t *cm, const void *key, void *out_val);
BUNORD_API size_t bunord_cflat_map_visit(const bunord_cflat_map_t *cm, const void *key, bunord_visit_const_fn fn, void *user_ctx);
BUNORD_API size_t bunord_cflat_map_visit_all(const bunord_cflat_map_t *cm, bunord_visit_const_fn fn, void *user_ctx);

/* Exclusive-lock shard write/mutation operations */
BUNORD_API size_t bunord_cflat_map_visit_mut(bunord_cflat_map_t *cm, const void *key, bunord_visit_mut_fn fn, void *user_ctx);
BUNORD_API size_t bunord_cflat_map_visit_all_mut(bunord_cflat_map_t *cm, bunord_visit_mut_fn fn, void *user_ctx);
BUNORD_API bool   bunord_cflat_map_insert(bunord_cflat_map_t *cm, const void *key, const void *val, bool *out_inserted);
BUNORD_API bool   bunord_cflat_map_insert_or_assign(bunord_cflat_map_t *cm, const void *key, const void *val, bool *out_inserted);

/* Atomically inserts `(key, val)` if absent, or invokes `fn(key, existing_val, user_ctx)` if present! */
BUNORD_API bool   bunord_cflat_map_insert_or_visit(
    bunord_cflat_map_t *cm,
    const void         *key,
    const void         *val,
    bunord_visit_mut_fn fn,
    void               *user_ctx,
    bool               *out_inserted);

BUNORD_API bool   bunord_cflat_map_erase(bunord_cflat_map_t *cm, const void *key);
BUNORD_API bool   bunord_cflat_map_erase_if_key(bunord_cflat_map_t *cm, const void *key, bunord_kv_pred_fn pred, void *user_ctx);
BUNORD_API size_t bunord_cflat_map_erase_if(bunord_cflat_map_t *cm, bunord_kv_pred_fn pred, void *user_ctx);

#ifdef __cplusplus
}
#endif

#endif /* BUNORD_H_INCLUDED */
