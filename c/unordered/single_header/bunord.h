/*
 * single_header/bunord.h - Single-Header Pure C Boost.Unordered + Container_Hash Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -pthread):
 *     In ONE .c file (before any system headers):
 *       #define BUNORD_IMPLEMENTATION
 *       #include "bunord.h"
 *     In all other files:
 *       #include "bunord.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -pthread):
 *       #define BUNORD_HEADER_ONLY
 *       #include "bunord.h"
 */
#ifdef BUNORD_HEADER_ONLY
#  ifndef BUNORD_STATIC
#    define BUNORD_STATIC
#  endif
#  ifndef BUNORD_IMPLEMENTATION
#    define BUNORD_IMPLEMENTATION
#  endif
#endif

#ifdef BUNORD_IMPLEMENTATION
#  ifndef _XOPEN_SOURCE
#    define _XOPEN_SOURCE 700
#  endif
#endif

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

#ifdef BUNORD_IMPLEMENTATION
#ifndef BUNORD_IMPLEMENTATION_INCLUDED
#define BUNORD_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BUNORD_AMALGAMATED 1

/* --- Begin bunord_internal.h --- */
/*
 * bunord_internal.h - 16-way Swiss/FOA control-byte group probing (SSE2 + SWAR)
 *
 * Mirrors Boost.Unordered's open-addressing FOA group metadata design:
 *   - 16 control bytes per group, 16-byte aligned.
 *   - Occupied slots store 7-bit h2 tag (0x00..0x7F, high bit 0).
 *   - Empty slots store 0x80 (10000000).
 *   - Deleted tombstones store 0xFE (11111110).
 *   - Max load factor: 7/8 (14 elements per 16-slot group = 87.5%).
 */

#ifndef BUNORD_INTERNAL_H_INCLUDED
#define BUNORD_INTERNAL_H_INCLUDED

#ifndef _XOPEN_SOURCE
#  define _XOPEN_SOURCE 700
#endif

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#if defined(__SSE2__) && !defined(BUNORD_FORCE_SWAR)
#  include <emmintrin.h>
#  define BUNORD_PRIV_USE_SSE2 1
#endif

#ifndef BUNORD_INTERNAL
#  if defined(BUNORD_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BUNORD_INTERNAL static __attribute__((unused))
#    else
#      define BUNORD_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BUNORD_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BUNORD_INTERNAL
#  endif
#endif

#define BUNORD_PRIV_GROUP_WIDTH   16u
#define BUNORD_PRIV_CTRL_EMPTY    ((uint8_t)0x80u)
#define BUNORD_PRIV_CTRL_DELETED  ((uint8_t)0xFEu)
#define BUNORD_PRIV_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

static inline bool bu_ctrl_is_occupied(uint8_t c) {
    return (c & 0x80u) == 0;
}

static inline bool bu_ctrl_is_empty_or_deleted(uint8_t c) {
    return (c & 0x80u) != 0;
}

static inline uint8_t bu_h2_tag(uint64_t hash) {
    return (uint8_t)(hash >> 57u); /* Top 7 bits in 0x00..0x7F */
}

static inline size_t bu_align_up(size_t n, size_t align) {
    if (align < BUNORD_PRIV_DEFAULT_ALIGN) align = BUNORD_PRIV_DEFAULT_ALIGN;
    return (n + (align - 1u)) & ~(align - 1u);
}

static inline bunord_alloc_t *bu_resolve_alloc(bunord_alloc_t *a) {
    return a ? a : bunord_default_alloc();
}

static inline void *bu_alloc(bunord_alloc_t *a, size_t bytes, size_t align) {
    if (bytes == 0) bytes = 1u;
    if (align == 0) align = BUNORD_PRIV_DEFAULT_ALIGN;
    return a->alloc_fn(bytes, align, a->ctx);
}

static inline void bu_free(bunord_alloc_t *a, void *ptr, size_t bytes, size_t align) {
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    if (align == 0) align = BUNORD_PRIV_DEFAULT_ALIGN;
    a->free_fn(ptr, bytes, align, a->ctx);
}

static inline uint64_t bu_eval_hash(
    const void    *key,
    size_t         key_size,
    bunord_hash_fn hash_fn,
    void          *ctx)
{
    uint64_t h = hash_fn ? hash_fn(key, ctx) : bunord_hash_bytes(key, key_size, 0);
    /* Final SplitMix64 mix ensures top 7 bits (h2) and low bits (h1) are decorrelated
     * even if caller provides an identity integer hash! */
    h ^= h >> 30u;
    h *= 0xbf58476d1ce4e5b9ULL;
    h ^= h >> 27u;
    h *= 0x94d049bb133111ebULL;
    h ^= h >> 31u;
    return h;
}

static inline bool bu_eval_eq(
    const void  *a,
    const void  *b,
    size_t       key_size,
    bunord_eq_fn eq_fn,
    void        *ctx)
{
    return eq_fn ? eq_fn(a, b, ctx) : (memcmp(a, b, key_size) == 0);
}

/* -------------------------------------------------------------------------
 * 16-Way Parallel Group Bitmask Matchers (SSE2 fast path + portable C11 SWAR)
 *   Returns a 16-bit mask where bit `i` (0..15) is 1 iff `group[i]` matches.
 * ------------------------------------------------------------------------- */
static inline unsigned int bu_ctz32(uint32_t mask) {
#if defined(__GNUC__) || defined(__clang__)
    return (unsigned int)__builtin_ctz(mask);
#else
    unsigned int c = 0;
    while ((mask & 1u) == 0) { mask >>= 1u; c++; }
    return c;
#endif
}

static inline uint32_t bu_group_match_h2(const uint8_t *grp, uint8_t h2) {
#if defined(BUNORD_PRIV_USE_SSE2)
    __m128i ctrl = _mm_loadu_si128((const __m128i *)grp);
    __m128i needle = _mm_set1_epi8((char)h2);
    return (uint32_t)_mm_movemask_epi8(_mm_cmpeq_epi8(ctrl, needle));
#else
    uint64_t lo = 0, hi = 0;
    for (int i = 0; i < 8; ++i) {
        lo |= ((uint64_t)grp[i]) << (i * 8);
        hi |= ((uint64_t)grp[i + 8]) << (i * 8);
    }
    const uint64_t ones = 0x0101010101010101ULL;
    const uint64_t msbs = 0x8080808080808080ULL;
    uint64_t pat = (uint64_t)h2 * ones;
    uint64_t d0 = lo ^ pat;
    uint64_t d1 = hi ^ pat;
    uint64_t m0 = (~lo & msbs) & ((d0 - ones) & ~d0 & msbs);
    uint64_t m1 = (~hi & msbs) & ((d1 - ones) & ~d1 & msbs);
    uint32_t b0 = (uint32_t)((((m0 >> 7u) & ones) * 0x0102040810204080ULL) >> 56u) & 0xFFu;
    uint32_t b1 = (uint32_t)((((m1 >> 7u) & ones) * 0x0102040810204080ULL) >> 56u) & 0xFFu;
    return b0 | (b1 << 8u);
#endif
}

static inline uint32_t bu_group_match_empty(const uint8_t *grp) {
#if defined(BUNORD_PRIV_USE_SSE2)
    __m128i ctrl = _mm_loadu_si128((const __m128i *)grp);
    __m128i empty = _mm_set1_epi8((char)BUNORD_PRIV_CTRL_EMPTY);
    return (uint32_t)_mm_movemask_epi8(_mm_cmpeq_epi8(ctrl, empty));
#else
    uint64_t lo = 0, hi = 0;
    for (int i = 0; i < 8; ++i) {
        lo |= ((uint64_t)grp[i]) << (i * 8);
        hi |= ((uint64_t)grp[i + 8]) << (i * 8);
    }
    const uint64_t ones = 0x0101010101010101ULL;
    const uint64_t msbs = 0x8080808080808080ULL;
    uint64_t m0 = (lo & ~(lo << 1u)) & msbs;
    uint64_t m1 = (hi & ~(hi << 1u)) & msbs;
    uint32_t b0 = (uint32_t)((((m0 >> 7u) & ones) * 0x0102040810204080ULL) >> 56u) & 0xFFu;
    uint32_t b1 = (uint32_t)((((m1 >> 7u) & ones) * 0x0102040810204080ULL) >> 56u) & 0xFFu;
    return b0 | (b1 << 8u);
#endif
}

static inline uint32_t bu_group_match_empty_or_deleted(const uint8_t *grp) {
#if defined(BUNORD_PRIV_USE_SSE2)
    __m128i ctrl = _mm_loadu_si128((const __m128i *)grp);
    return (uint32_t)_mm_movemask_epi8(ctrl);
#else
    uint64_t lo = 0, hi = 0;
    for (int i = 0; i < 8; ++i) {
        lo |= ((uint64_t)grp[i]) << (i * 8);
        hi |= ((uint64_t)grp[i + 8]) << (i * 8);
    }
    const uint64_t ones = 0x0101010101010101ULL;
    const uint64_t msbs = 0x8080808080808080ULL;
    uint64_t m0 = lo & msbs;
    uint64_t m1 = hi & msbs;
    uint32_t b0 = (uint32_t)((((m0 >> 7u) & ones) * 0x0102040810204080ULL) >> 56u) & 0xFFu;
    uint32_t b1 = (uint32_t)((((m1 >> 7u) & ones) * 0x0102040810204080ULL) >> 56u) & 0xFFu;
    return b0 | (b1 << 8u);
#endif
}

static inline size_t bu_groups_for_elements(size_t min_elems) {
    /* 14 elements max per 16-slot group (87.5% load factor) */
    if (min_elems == 0) return 1u;
    size_t need_groups = (min_elems + 13u) / 14u;
    size_t g = 1u;
    while (g < need_groups) g <<= 1u;
    return g;
}

#endif /* BUNORD_INTERNAL_H_INCLUDED */
/* --- End bunord_internal.h --- */

/* --- Begin bunord_hash.c --- */
/*
 * bunord_hash.c - Default allocator & Boost.Container_Hash primitives
 */


/* -------------------------------------------------------------------------
 * Default Allocator (`booster_alloc_t` compatible)
 * ------------------------------------------------------------------------- */
static void *bu_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0) bytes = 1u;
    if (align <= 16u) {
        return malloc(bytes);
    }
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

static void bu_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) return;
    if (align <= 16u) {
        free(ptr);
    } else {
        free(((void **)ptr)[-1]);
    }
}

static bunord_alloc_t g_bunord_default_alloc = { bu_default_alloc_fn, bu_default_free_fn, NULL };

BUNORD_API bunord_alloc_t *bunord_default_alloc(void) {
    return &g_bunord_default_alloc;
}

/* -------------------------------------------------------------------------
 * Fast Unaligned-Safe 64-bit Byte Mixer & Boost.Container_Hash Suite
 * ------------------------------------------------------------------------- */
static inline uint64_t bu_mix64(uint64_t x) {
    x ^= x >> 30u;
    x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27u;
    x *= 0x94d049bb133111ebULL;
    x ^= x >> 31u;
    return x;
}

static inline uint64_t bu_read64_le(const uint8_t *p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= ((uint64_t)p[i]) << (i * 8);
    return v;
}

static inline uint32_t bu_read32_le(const uint8_t *p) {
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v |= ((uint32_t)p[i]) << (i * 8);
    return v;
}

BUNORD_API uint64_t bunord_hash_bytes(const void *data, size_t len, uint64_t seed) {
    const uint64_t k0 = 0x9e3779b97f4a7c15ULL;
    const uint64_t k1 = 0xbf58476d1ce4e5b9ULL;
    const uint64_t k2 = 0x94d049bb133111ebULL;

    const uint8_t *p = (const uint8_t *)data;
    uint64_t h = seed ^ (len * k0);

    if (len == 0 || !p) {
        return bu_mix64(h ^ k2);
    }

    while (len >= 16u) {
        uint64_t v0 = bu_read64_le(p) * k1;
        uint64_t v1 = bu_read64_le(p + 8u) * k2;
        v0 = (v0 << 31u) | (v0 >> 33u);
        v1 = (v1 << 33u) | (v1 >> 31u);
        h ^= v0;
        h = ((h << 27u) | (h >> 37u)) * k0 + v1;
        p += 16u;
        len -= 16u;
    }

    if (len >= 8u) {
        h ^= bu_read64_le(p) * k1;
        h = ((h << 29u) | (h >> 35u)) * k2;
        p += 8u;
        len -= 8u;
    }

    if (len >= 4u) {
        h ^= (uint64_t)bu_read32_le(p) * k0;
        h = ((h << 23u) | (h >> 41u)) * k1;
        p += 4u;
        len -= 4u;
    }

    uint64_t tail = 0;
    for (size_t i = 0; i < len; ++i) {
        tail |= ((uint64_t)p[i]) << (i * 8u);
    }
    if (len > 0) {
        h ^= tail * k2;
    }

    return bu_mix64(h);
}

/* Modern Boost 1.81+ `boost::hash_combine` 64-bit avalanche mixer */
BUNORD_API uint64_t bunord_hash_combine(uint64_t seed, uint64_t value) {
    return bu_mix64(seed + 0x9e3779b97f4a7c15ULL + value);
}

BUNORD_API uint64_t bunord_hash_range(
    const void    *base,
    size_t         count,
    size_t         elem_size,
    bunord_hash_fn elem_hash,
    void          *ctx)
{
    uint64_t seed = 0;
    if (!base || elem_size == 0) return seed;
    const uint8_t *p = (const uint8_t *)base;
    for (size_t i = 0; i < count; ++i) {
        const void *el = p + i * elem_size;
        uint64_t hv = elem_hash ? elem_hash(el, ctx) : bunord_hash_bytes(el, elem_size, 0);
        seed = bunord_hash_combine(seed, hv);
    }
    return seed;
}

BUNORD_API uint64_t bunord_hash_u64(uint64_t x) {
    return bu_mix64(x);
}

BUNORD_API uint64_t bunord_hash_i64(int64_t x) {
    return bu_mix64((uint64_t)x);
}

BUNORD_API uint64_t bunord_hash_u32(uint32_t x) {
    return bu_mix64((uint64_t)x);
}

BUNORD_API uint64_t bunord_hash_i32(int32_t x) {
    return bu_mix64((uint64_t)(int64_t)x);
}

BUNORD_API uint64_t bunord_hash_f64(double d) {
    /* Canonicalize -0.0 and +0.0 to identical hash per boost::hash<double> */
    if (d == 0.0) return bu_mix64(0);
    uint64_t bits = 0;
    memcpy(&bits, &d, sizeof(bits));
    return bu_mix64(bits);
}

BUNORD_API uint64_t bunord_hash_ptr(const void *p) {
    return bu_mix64((uint64_t)(uintptr_t)p);
}

BUNORD_API uint64_t bunord_hash_cstr(const char *s) {
    if (!s) return 0;
    return bunord_hash_bytes(s, strlen(s), 0);
}

/* Callback adapters */
BUNORD_API uint64_t bunord_cb_hash_cstr(const void *key_cstr_ptr, void *ctx) {
    (void)ctx;
    const char *s = *(const char *const *)key_cstr_ptr;
    return bunord_hash_cstr(s);
}

BUNORD_API bool bunord_cb_eq_cstr(const void *a_cstr_ptr, const void *b_cstr_ptr, void *ctx) {
    (void)ctx;
    const char *sa = *(const char *const *)a_cstr_ptr;
    const char *sb = *(const char *const *)b_cstr_ptr;
    if (sa == sb) return true;
    if (!sa || !sb) return false;
    return strcmp(sa, sb) == 0;
}

BUNORD_API uint64_t bunord_cb_hash_i32(const void *key, void *ctx) {
    (void)ctx;
    return bunord_hash_i32(*(const int32_t *)key);
}

BUNORD_API uint64_t bunord_cb_hash_i64(const void *key, void *ctx) {
    (void)ctx;
    return bunord_hash_i64(*(const int64_t *)key);
}

BUNORD_API uint64_t bunord_cb_hash_u64(const void *key, void *ctx) {
    (void)ctx;
    return bunord_hash_u64(*(const uint64_t *)key);
}
/* --- End bunord_hash.c --- */

/* --- Begin bunord_flat.c --- */
/*
 * bunord_flat.c - 16-way Swiss/FOA open-addressing unordered_flat_map & set
 *
 * Mirrors Boost.Unordered <boost/unordered/unordered_flat_map.hpp> &
 * <boost/unordered/unordered_flat_set.hpp> (`val_size == 0`).
 */


static inline unsigned char *bu_flat_slot(const bunord_flat_map_t *m, size_t slot_idx) {
    return m->slots + slot_idx * m->slot_stride;
}

static inline void *bu_flat_slot_val(const bunord_flat_map_t *m, unsigned char *slot) {
    return (m->val_size > 0) ? (void *)(slot + m->val_offset) : (void *)slot;
}

BUNORD_API bool bunord_flat_map_init(
    bunord_flat_map_t *m,
    size_t             key_size,
    size_t             val_size,
    bunord_hash_fn     hash_fn,
    bunord_eq_fn       eq_fn,
    void              *cb_ctx,
    bunord_alloc_t    *alloc)
{
    if (!m || key_size == 0) return false;
    size_t val_off = (val_size > 0) ? bu_align_up(key_size, BUNORD_PRIV_DEFAULT_ALIGN) : key_size;
    size_t stride  = (val_size > 0) ? bu_align_up(val_off + val_size, BUNORD_PRIV_DEFAULT_ALIGN) : key_size;

    m->ctrl        = NULL;
    m->slots       = NULL;
    m->num_groups  = 0;
    m->size        = 0;
    m->growth_left = 0;
    m->key_size    = key_size;
    m->val_size    = val_size;
    m->val_offset  = val_off;
    m->slot_stride = stride;
    m->hash_fn     = hash_fn;
    m->eq_fn       = eq_fn;
    m->cb_ctx      = cb_ctx;
    m->alloc       = bu_resolve_alloc(alloc);
    return true;
}

BUNORD_API void bunord_flat_map_destroy(bunord_flat_map_t *m) {
    if (!m) return;
    if (m->ctrl) {
        size_t cap = m->num_groups * BUNORD_PRIV_GROUP_WIDTH;
        bu_free(m->alloc, m->ctrl, cap, 16u);
        bu_free(m->alloc, m->slots, cap * m->slot_stride, BUNORD_PRIV_DEFAULT_ALIGN);
    }
    m->ctrl        = NULL;
    m->slots       = NULL;
    m->num_groups  = 0;
    m->size        = 0;
    m->growth_left = 0;
}

BUNORD_API void bunord_flat_map_clear(bunord_flat_map_t *m) {
    if (!m) return;
    m->size = 0;
    if (m->ctrl && m->num_groups > 0) {
        memset(m->ctrl, BUNORD_PRIV_CTRL_EMPTY, m->num_groups * BUNORD_PRIV_GROUP_WIDTH);
        m->growth_left = m->num_groups * 14u;
    } else {
        m->growth_left = 0;
    }
}

BUNORD_API size_t bunord_flat_map_size(const bunord_flat_map_t *m)     { return m ? m->size : 0; }
BUNORD_API bool   bunord_flat_map_empty(const bunord_flat_map_t *m)    { return !m || m->size == 0; }
BUNORD_API size_t bunord_flat_map_capacity(const bunord_flat_map_t *m) { return m ? (m->num_groups * BUNORD_PRIV_GROUP_WIDTH) : 0; }
BUNORD_API size_t bunord_flat_map_max_load(const bunord_flat_map_t *m) { return m ? (m->num_groups * 14u) : 0; }

BUNORD_API double bunord_flat_map_load_factor(const bunord_flat_map_t *m) {
    size_t cap = bunord_flat_map_capacity(m);
    return (cap > 0) ? ((double)m->size / (double)cap) : 0.0;
}

/* Locate existing key slot index, or SIZE_MAX if absent */
static size_t bu_flat_find_slot(const bunord_flat_map_t *m, const void *key, uint64_t hash) {
    if (m->num_groups == 0) return SIZE_MAX;
    const size_t mask = m->num_groups - 1u;
    const uint8_t h2  = bu_h2_tag(hash);
    size_t g = (size_t)hash & mask;
    size_t step = 0;

    for (;;) {
        const uint8_t *grp = m->ctrl + g * BUNORD_PRIV_GROUP_WIDTH;
        uint32_t hit_mask = bu_group_match_h2(grp, h2);
        while (hit_mask != 0) {
            unsigned int bit = bu_ctz32(hit_mask);
            size_t slot_idx = g * BUNORD_PRIV_GROUP_WIDTH + bit;
            const unsigned char *slot = bu_flat_slot(m, slot_idx);
            if (bu_eval_eq(slot, key, m->key_size, m->eq_fn, m->cb_ctx)) {
                return slot_idx;
            }
            hit_mask &= (hit_mask - 1u);
        }
        if (bu_group_match_empty(grp) != 0) {
            return SIZE_MAX;
        }
        step++;
        g = (g + step) & mask;
    }
}

/* Locate first available (EMPTY or DELETED) slot along probe chain for a non-present key */
static size_t bu_flat_find_insert_slot(const uint8_t *ctrl, size_t num_groups, uint64_t hash) {
    const size_t mask = num_groups - 1u;
    size_t g = (size_t)hash & mask;
    size_t step = 0;
    for (;;) {
        const uint8_t *grp = ctrl + g * BUNORD_PRIV_GROUP_WIDTH;
        uint32_t avail = bu_group_match_empty_or_deleted(grp);
        if (avail != 0) {
            return g * BUNORD_PRIV_GROUP_WIDTH + bu_ctz32(avail);
        }
        step++;
        g = (g + step) & mask;
    }
}

static bool bu_flat_rehash_groups(bunord_flat_map_t *m, size_t new_groups) {
    /* Ensure power-of-two >= 1 capable of holding m->size */
    size_t min_g = bu_groups_for_elements(m->size);
    if (new_groups < min_g) new_groups = min_g;
    size_t g = 1u;
    while (g < new_groups) g <<= 1u;
    new_groups = g;

    size_t new_cap = new_groups * BUNORD_PRIV_GROUP_WIDTH;
    uint8_t *new_ctrl = (uint8_t *)bu_alloc(m->alloc, new_cap, 16u);
    if (!new_ctrl) return false;
    unsigned char *new_slots = (unsigned char *)bu_alloc(m->alloc, new_cap * m->slot_stride, BUNORD_PRIV_DEFAULT_ALIGN);
    if (!new_slots) {
        bu_free(m->alloc, new_ctrl, new_cap, 16u);
        return false;
    }
    memset(new_ctrl, BUNORD_PRIV_CTRL_EMPTY, new_cap);

    size_t old_cap = m->num_groups * BUNORD_PRIV_GROUP_WIDTH;
    for (size_t i = 0; i < old_cap; ++i) {
        if (bu_ctrl_is_occupied(m->ctrl[i])) {
            const unsigned char *old_slot = bu_flat_slot(m, i);
            uint64_t h = bu_eval_hash(old_slot, m->key_size, m->hash_fn, m->cb_ctx);
            size_t dst_idx = bu_flat_find_insert_slot(new_ctrl, new_groups, h);
            new_ctrl[dst_idx] = bu_h2_tag(h);
            memcpy(new_slots + dst_idx * m->slot_stride, old_slot, m->slot_stride);
        }
    }

    if (m->ctrl) {
        bu_free(m->alloc, m->ctrl, old_cap, 16u);
        bu_free(m->alloc, m->slots, old_cap * m->slot_stride, BUNORD_PRIV_DEFAULT_ALIGN);
    }

    m->ctrl        = new_ctrl;
    m->slots       = new_slots;
    m->num_groups  = new_groups;
    m->growth_left = (new_groups * 14u) - m->size;
    return true;
}

BUNORD_API bool bunord_flat_map_reserve(bunord_flat_map_t *m, size_t min_elements) {
    if (!m) return false;
    if (min_elements == 0 && m->num_groups == 0) return true;
    size_t need_g = bu_groups_for_elements(min_elements);
    if (need_g <= m->num_groups) return true;
    return bu_flat_rehash_groups(m, need_g);
}

BUNORD_API bool bunord_flat_map_rehash(bunord_flat_map_t *m, size_t min_buckets) {
    if (!m) return false;
    size_t need_g = (min_buckets + BUNORD_PRIV_GROUP_WIDTH - 1u) / BUNORD_PRIV_GROUP_WIDTH;
    if (need_g == 0) need_g = 1u;
    return bu_flat_rehash_groups(m, need_g);
}

static bool bu_flat_insert_impl(
    bunord_flat_map_t *m,
    const void        *key,
    const void        *val,
    bool               assign_if_exists,
    bool              *out_inserted)
{
    if (out_inserted) *out_inserted = false;
    if (!m || !key || (m->val_size > 0 && !val)) return false;

    uint64_t h = bu_eval_hash(key, m->key_size, m->hash_fn, m->cb_ctx);

    if (m->num_groups > 0) {
        size_t existing = bu_flat_find_slot(m, key, h);
        if (existing != SIZE_MAX) {
            if (assign_if_exists && m->val_size > 0) {
                memcpy(bu_flat_slot(m, existing) + m->val_offset, val, m->val_size);
            }
            return true;
        }
    }

    if (m->growth_left == 0) {
        /* If mostly tombstones (size < max_load / 2), compact at same group count; else double */
        size_t next_g = (m->num_groups == 0)
                        ? 1u
                        : ((m->size < m->num_groups * 7u) ? m->num_groups : (m->num_groups * 2u));
        if (!bu_flat_rehash_groups(m, next_g)) return false;
    }

    size_t idx = bu_flat_find_insert_slot(m->ctrl, m->num_groups, h);
    uint8_t prev_ctrl = m->ctrl[idx];
    if (prev_ctrl == BUNORD_PRIV_CTRL_EMPTY) {
        m->growth_left--;
    }
    m->ctrl[idx] = bu_h2_tag(h);

    unsigned char *slot = bu_flat_slot(m, idx);
    memcpy(slot, key, m->key_size);
    if (m->val_size > 0) {
        memcpy(slot + m->val_offset, val, m->val_size);
    }
    m->size++;
    if (out_inserted) *out_inserted = true;
    return true;
}

BUNORD_API bool bunord_flat_map_insert(bunord_flat_map_t *m, const void *key, const void *val, bool *out_inserted) {
    return bu_flat_insert_impl(m, key, val, false, out_inserted);
}

BUNORD_API bool bunord_flat_map_insert_or_assign(bunord_flat_map_t *m, const void *key, const void *val, bool *out_inserted) {
    return bu_flat_insert_impl(m, key, val, true, out_inserted);
}

BUNORD_API void *bunord_flat_map_get(const bunord_flat_map_t *m, const void *key) {
    if (!m || !key || m->size == 0) return NULL;
    uint64_t h = bu_eval_hash(key, m->key_size, m->hash_fn, m->cb_ctx);
    size_t idx = bu_flat_find_slot(m, key, h);
    if (idx == SIZE_MAX) return NULL;
    return bu_flat_slot_val(m, bu_flat_slot(m, idx));
}

BUNORD_API const void *bunord_flat_map_find_key(const bunord_flat_map_t *m, const void *key) {
    if (!m || !key || m->size == 0) return NULL;
    uint64_t h = bu_eval_hash(key, m->key_size, m->hash_fn, m->cb_ctx);
    size_t idx = bu_flat_find_slot(m, key, h);
    return (idx == SIZE_MAX) ? NULL : (const void *)bu_flat_slot(m, idx);
}

BUNORD_API bool bunord_flat_map_contains(const bunord_flat_map_t *m, const void *key) {
    return bunord_flat_map_find_key(m, key) != NULL;
}

BUNORD_API bool bunord_flat_map_erase(bunord_flat_map_t *m, const void *key) {
    if (!m || !key || m->size == 0) return false;
    uint64_t h = bu_eval_hash(key, m->key_size, m->hash_fn, m->cb_ctx);
    size_t idx = bu_flat_find_slot(m, key, h);
    if (idx == SIZE_MAX) return false;

    /* Swiss-table optimization: if the group already has at least one EMPTY slot,
     * no probe chain ever overflowed past this group, so we can reset straight to
     * BUNORD_PRIV_CTRL_EMPTY and reclaim growth_left immediately without creating a tombstone! */
    size_t g = idx / BUNORD_PRIV_GROUP_WIDTH;
    if (bu_group_match_empty(m->ctrl + g * BUNORD_PRIV_GROUP_WIDTH) != 0) {
        m->ctrl[idx] = BUNORD_PRIV_CTRL_EMPTY;
        m->growth_left++;
    } else {
        m->ctrl[idx] = BUNORD_PRIV_CTRL_DELETED;
    }
    m->size--;
    return true;
}

BUNORD_API void bunord_flat_iter_init(bunord_flat_iter_t *it, const bunord_flat_map_t *m) {
    if (!it) return;
    it->map   = m;
    it->index = 0;
    it->key   = NULL;
    it->val   = NULL;
}

BUNORD_API bool bunord_flat_iter_next(bunord_flat_iter_t *it) {
    if (!it || !it->map || !it->map->ctrl) return false;
    const bunord_flat_map_t *m = it->map;
    size_t cap = m->num_groups * BUNORD_PRIV_GROUP_WIDTH;
    while (it->index < cap) {
        size_t i = it->index++;
        if (bu_ctrl_is_occupied(m->ctrl[i])) {
            unsigned char *slot = bu_flat_slot(m, i);
            it->key = slot;
            it->val = bu_flat_slot_val(m, slot);
            return true;
        }
    }
    it->key = NULL;
    it->val = NULL;
    return false;
}
/* --- End bunord_flat.c --- */

/* --- Begin bunord_node.c --- */
/*
 * bunord_node.c - 16-way open-addressing pointer-stable unordered_node_map & set
 *
 * Mirrors Boost.Unordered <boost/unordered/unordered_node_map.hpp> &
 * <boost/unordered/unordered_node_set.hpp> (`val_size == 0`).
 */


static inline void *bu_node_val(const bunord_node_map_t *m, void *node) {
    return (m->val_size > 0) ? (void *)((unsigned char *)node + m->val_offset) : node;
}

BUNORD_API bool bunord_node_map_init(
    bunord_node_map_t *m,
    size_t             key_size,
    size_t             val_size,
    bunord_hash_fn     hash_fn,
    bunord_eq_fn       eq_fn,
    void              *cb_ctx,
    bunord_alloc_t    *alloc)
{
    if (!m || key_size == 0) return false;
    size_t val_off    = (val_size > 0) ? bu_align_up(key_size, BUNORD_PRIV_DEFAULT_ALIGN) : key_size;
    size_t node_bytes = (val_size > 0) ? bu_align_up(val_off + val_size, BUNORD_PRIV_DEFAULT_ALIGN) : key_size;

    m->ctrl        = NULL;
    m->nodes       = NULL;
    m->num_groups  = 0;
    m->size        = 0;
    m->growth_left = 0;
    m->key_size    = key_size;
    m->val_size    = val_size;
    m->val_offset  = val_off;
    m->node_bytes  = node_bytes;
    m->hash_fn     = hash_fn;
    m->eq_fn       = eq_fn;
    m->cb_ctx      = cb_ctx;
    m->alloc       = bu_resolve_alloc(alloc);
    return true;
}

BUNORD_API void bunord_node_map_clear(bunord_node_map_t *m) {
    if (!m) return;
    if (m->ctrl && m->num_groups > 0) {
        size_t cap = m->num_groups * BUNORD_PRIV_GROUP_WIDTH;
        for (size_t i = 0; i < cap; ++i) {
            if (bu_ctrl_is_occupied(m->ctrl[i]) && m->nodes[i]) {
                bu_free(m->alloc, m->nodes[i], m->node_bytes, BUNORD_PRIV_DEFAULT_ALIGN);
                m->nodes[i] = NULL;
            }
        }
        memset(m->ctrl, BUNORD_PRIV_CTRL_EMPTY, cap);
        m->growth_left = m->num_groups * 14u;
    } else {
        m->growth_left = 0;
    }
    m->size = 0;
}

BUNORD_API void bunord_node_map_destroy(bunord_node_map_t *m) {
    if (!m) return;
    bunord_node_map_clear(m);
    if (m->ctrl) {
        size_t cap = m->num_groups * BUNORD_PRIV_GROUP_WIDTH;
        bu_free(m->alloc, m->ctrl, cap, 16u);
        bu_free(m->alloc, m->nodes, cap * sizeof(void *), BUNORD_PRIV_DEFAULT_ALIGN);
    }
    m->ctrl        = NULL;
    m->nodes       = NULL;
    m->num_groups  = 0;
    m->growth_left = 0;
}

BUNORD_API size_t bunord_node_map_size(const bunord_node_map_t *m)     { return m ? m->size : 0; }
BUNORD_API bool   bunord_node_map_empty(const bunord_node_map_t *m)    { return !m || m->size == 0; }
BUNORD_API size_t bunord_node_map_capacity(const bunord_node_map_t *m) { return m ? (m->num_groups * BUNORD_PRIV_GROUP_WIDTH) : 0; }

static size_t bu_node_find_slot(const bunord_node_map_t *m, const void *key, uint64_t hash) {
    if (m->num_groups == 0) return SIZE_MAX;
    const size_t mask = m->num_groups - 1u;
    const uint8_t h2  = bu_h2_tag(hash);
    size_t g = (size_t)hash & mask;
    size_t step = 0;

    for (;;) {
        const uint8_t *grp = m->ctrl + g * BUNORD_PRIV_GROUP_WIDTH;
        uint32_t hit_mask = bu_group_match_h2(grp, h2);
        while (hit_mask != 0) {
            unsigned int bit = bu_ctz32(hit_mask);
            size_t idx = g * BUNORD_PRIV_GROUP_WIDTH + bit;
            if (bu_eval_eq(m->nodes[idx], key, m->key_size, m->eq_fn, m->cb_ctx)) {
                return idx;
            }
            hit_mask &= (hit_mask - 1u);
        }
        if (bu_group_match_empty(grp) != 0) {
            return SIZE_MAX;
        }
        step++;
        g = (g + step) & mask;
    }
}

static size_t bu_node_find_insert_slot(const uint8_t *ctrl, size_t num_groups, uint64_t hash) {
    const size_t mask = num_groups - 1u;
    size_t g = (size_t)hash & mask;
    size_t step = 0;
    for (;;) {
        const uint8_t *grp = ctrl + g * BUNORD_PRIV_GROUP_WIDTH;
        uint32_t avail = bu_group_match_empty_or_deleted(grp);
        if (avail != 0) {
            return g * BUNORD_PRIV_GROUP_WIDTH + bu_ctz32(avail);
        }
        step++;
        g = (g + step) & mask;
    }
}

static bool bu_node_rehash_groups(bunord_node_map_t *m, size_t new_groups) {
    size_t min_g = bu_groups_for_elements(m->size);
    if (new_groups < min_g) new_groups = min_g;
    size_t g = 1u;
    while (g < new_groups) g <<= 1u;
    new_groups = g;

    size_t new_cap = new_groups * BUNORD_PRIV_GROUP_WIDTH;
    uint8_t *new_ctrl = (uint8_t *)bu_alloc(m->alloc, new_cap, 16u);
    if (!new_ctrl) return false;
    void **new_nodes = (void **)bu_alloc(m->alloc, new_cap * sizeof(void *), BUNORD_PRIV_DEFAULT_ALIGN);
    if (!new_nodes) {
        bu_free(m->alloc, new_ctrl, new_cap, 16u);
        return false;
    }
    memset(new_ctrl, BUNORD_PRIV_CTRL_EMPTY, new_cap);
    memset(new_nodes, 0, new_cap * sizeof(void *));

    /* Transfer existing node pointers directly without moving/reallocating node memory! */
    size_t old_cap = m->num_groups * BUNORD_PRIV_GROUP_WIDTH;
    for (size_t i = 0; i < old_cap; ++i) {
        if (bu_ctrl_is_occupied(m->ctrl[i])) {
            void *node = m->nodes[i];
            uint64_t h = bu_eval_hash(node, m->key_size, m->hash_fn, m->cb_ctx);
            size_t dst = bu_node_find_insert_slot(new_ctrl, new_groups, h);
            new_ctrl[dst] = bu_h2_tag(h);
            new_nodes[dst] = node;
        }
    }

    if (m->ctrl) {
        bu_free(m->alloc, m->ctrl, old_cap, 16u);
        bu_free(m->alloc, m->nodes, old_cap * sizeof(void *), BUNORD_PRIV_DEFAULT_ALIGN);
    }
    m->ctrl        = new_ctrl;
    m->nodes       = new_nodes;
    m->num_groups  = new_groups;
    m->growth_left = (new_groups * 14u) - m->size;
    return true;
}

BUNORD_API bool bunord_node_map_reserve(bunord_node_map_t *m, size_t min_elements) {
    if (!m) return false;
    if (min_elements == 0 && m->num_groups == 0) return true;
    size_t need_g = bu_groups_for_elements(min_elements);
    if (need_g <= m->num_groups) return true;
    return bu_node_rehash_groups(m, need_g);
}

BUNORD_API bool bunord_node_map_rehash(bunord_node_map_t *m, size_t min_buckets) {
    if (!m) return false;
    size_t need_g = (min_buckets + BUNORD_PRIV_GROUP_WIDTH - 1u) / BUNORD_PRIV_GROUP_WIDTH;
    if (need_g == 0) need_g = 1u;
    return bu_node_rehash_groups(m, need_g);
}

static void *bu_node_insert_impl(
    bunord_node_map_t *m,
    const void        *key,
    const void        *val,
    bool               assign_if_exists,
    bool              *out_inserted)
{
    if (out_inserted) *out_inserted = false;
    if (!m || !key || (m->val_size > 0 && !val)) return NULL;

    uint64_t h = bu_eval_hash(key, m->key_size, m->hash_fn, m->cb_ctx);
    if (m->num_groups > 0) {
        size_t existing = bu_node_find_slot(m, key, h);
        if (existing != SIZE_MAX) {
            void *node = m->nodes[existing];
            if (assign_if_exists && m->val_size > 0) {
                memcpy((unsigned char *)node + m->val_offset, val, m->val_size);
            }
            return bu_node_val(m, node);
        }
    }

    if (m->growth_left == 0) {
        size_t next_g = (m->num_groups == 0)
                        ? 1u
                        : ((m->size < m->num_groups * 7u) ? m->num_groups : (m->num_groups * 2u));
        if (!bu_node_rehash_groups(m, next_g)) return NULL;
    }

    void *node = bu_alloc(m->alloc, m->node_bytes, BUNORD_PRIV_DEFAULT_ALIGN);
    if (!node) return NULL;
    memcpy(node, key, m->key_size);
    if (m->val_size > 0) {
        memcpy((unsigned char *)node + m->val_offset, val, m->val_size);
    }

    size_t idx = bu_node_find_insert_slot(m->ctrl, m->num_groups, h);
    if (m->ctrl[idx] == BUNORD_PRIV_CTRL_EMPTY) {
        m->growth_left--;
    }
    m->ctrl[idx]  = bu_h2_tag(h);
    m->nodes[idx] = node;
    m->size++;
    if (out_inserted) *out_inserted = true;
    return bu_node_val(m, node);
}

BUNORD_API void *bunord_node_map_insert(bunord_node_map_t *m, const void *key, const void *val, bool *out_inserted) {
    return bu_node_insert_impl(m, key, val, false, out_inserted);
}

BUNORD_API void *bunord_node_map_insert_or_assign(bunord_node_map_t *m, const void *key, const void *val, bool *out_inserted) {
    return bu_node_insert_impl(m, key, val, true, out_inserted);
}

BUNORD_API void *bunord_node_map_get(const bunord_node_map_t *m, const void *key) {
    if (!m || !key || m->size == 0) return NULL;
    uint64_t h = bu_eval_hash(key, m->key_size, m->hash_fn, m->cb_ctx);
    size_t idx = bu_node_find_slot(m, key, h);
    return (idx == SIZE_MAX) ? NULL : bu_node_val(m, m->nodes[idx]);
}

BUNORD_API const void *bunord_node_map_find_key(const bunord_node_map_t *m, const void *key) {
    if (!m || !key || m->size == 0) return NULL;
    uint64_t h = bu_eval_hash(key, m->key_size, m->hash_fn, m->cb_ctx);
    size_t idx = bu_node_find_slot(m, key, h);
    return (idx == SIZE_MAX) ? NULL : (const void *)m->nodes[idx];
}

BUNORD_API bool bunord_node_map_contains(const bunord_node_map_t *m, const void *key) {
    return bunord_node_map_find_key(m, key) != NULL;
}

BUNORD_API bool bunord_node_map_erase(bunord_node_map_t *m, const void *key) {
    if (!m || !key || m->size == 0) return false;
    uint64_t h = bu_eval_hash(key, m->key_size, m->hash_fn, m->cb_ctx);
    size_t idx = bu_node_find_slot(m, key, h);
    if (idx == SIZE_MAX) return false;

    bu_free(m->alloc, m->nodes[idx], m->node_bytes, BUNORD_PRIV_DEFAULT_ALIGN);
    m->nodes[idx] = NULL;

    size_t g = idx / BUNORD_PRIV_GROUP_WIDTH;
    if (bu_group_match_empty(m->ctrl + g * BUNORD_PRIV_GROUP_WIDTH) != 0) {
        m->ctrl[idx] = BUNORD_PRIV_CTRL_EMPTY;
        m->growth_left++;
    } else {
        m->ctrl[idx] = BUNORD_PRIV_CTRL_DELETED;
    }
    m->size--;
    return true;
}

BUNORD_API void bunord_node_iter_init(bunord_node_iter_t *it, const bunord_node_map_t *m) {
    if (!it) return;
    it->map   = m;
    it->index = 0;
    it->key   = NULL;
    it->val   = NULL;
}

BUNORD_API bool bunord_node_iter_next(bunord_node_iter_t *it) {
    if (!it || !it->map || !it->map->ctrl) return false;
    const bunord_node_map_t *m = it->map;
    size_t cap = m->num_groups * BUNORD_PRIV_GROUP_WIDTH;
    while (it->index < cap) {
        size_t i = it->index++;
        if (bu_ctrl_is_occupied(m->ctrl[i])) {
            void *node = m->nodes[i];
            it->key = node;
            it->val = bu_node_val(m, node);
            return true;
        }
    }
    it->key = NULL;
    it->val = NULL;
    return false;
}
/* --- End bunord_node.c --- */

/* --- Begin bunord_concurrent.c --- */
/*
 * bunord_concurrent.c - Sharded rwlock concurrent_flat_map & concurrent_flat_set
 *
 * Mirrors Boost.Unordered <boost/unordered/concurrent_flat_map.hpp> &
 * <boost/unordered/concurrent_flat_set.hpp>:
 *   - Power-of-two cache-line-aligned shards, each guarded by pthread_rwlock_t
 *     and backed by a 16-way Swiss/FOA `bunord_flat_map_t`.
 *   - Uses different hash bit-range (bits 32..55) for shard routing so keys
 *     within a shard retain uncorrelated low bits (h1) and top 7 bits (h2)!
 */


/*
 * Reader-writer lock wrapper: uses native POSIX `pthread_rwlock_t` whenever
 * exposed by `<pthread.h>`, and falls back to a writer-fair `pthread_mutex_t`
 * + `pthread_cond_t` RWLock if a single-header TU included ISO C11 headers
 * before `bunord.h` without `_XOPEN_SOURCE`.
 */
#ifdef PTHREAD_RWLOCK_INITIALIZER
typedef pthread_rwlock_t bu_rwlock_t;
static inline int  bu_rwlock_init(bu_rwlock_t *l)    { return pthread_rwlock_init(l, NULL); }
static inline void bu_rwlock_destroy(bu_rwlock_t *l) { pthread_rwlock_destroy(l); }
static inline void bu_rwlock_rdlock(bu_rwlock_t *l)  { pthread_rwlock_rdlock(l); }
static inline void bu_rwlock_wrlock(bu_rwlock_t *l)  { pthread_rwlock_wrlock(l); }
static inline void bu_rwlock_unlock(bu_rwlock_t *l)  { pthread_rwlock_unlock(l); }
#else
typedef struct {
    pthread_mutex_t mtx;
    pthread_cond_t  cv;
    size_t          readers;
    size_t          writers_waiting;
    bool            writer_active;
} bu_rwlock_t;

static inline int bu_rwlock_init(bu_rwlock_t *l) {
    if (pthread_mutex_init(&l->mtx, NULL) != 0) return -1;
    if (pthread_cond_init(&l->cv, NULL) != 0) {
        pthread_mutex_destroy(&l->mtx);
        return -1;
    }
    l->readers = 0;
    l->writers_waiting = 0;
    l->writer_active = false;
    return 0;
}
static inline void bu_rwlock_destroy(bu_rwlock_t *l) {
    pthread_cond_destroy(&l->cv);
    pthread_mutex_destroy(&l->mtx);
}
static inline void bu_rwlock_rdlock(bu_rwlock_t *l) {
    pthread_mutex_lock(&l->mtx);
    while (l->writer_active || l->writers_waiting > 0) {
        pthread_cond_wait(&l->cv, &l->mtx);
    }
    l->readers++;
    pthread_mutex_unlock(&l->mtx);
}
static inline void bu_rwlock_wrlock(bu_rwlock_t *l) {
    pthread_mutex_lock(&l->mtx);
    l->writers_waiting++;
    while (l->writer_active || l->readers > 0) {
        pthread_cond_wait(&l->cv, &l->mtx);
    }
    l->writers_waiting--;
    l->writer_active = true;
    pthread_mutex_unlock(&l->mtx);
}
static inline void bu_rwlock_unlock(bu_rwlock_t *l) {
    pthread_mutex_lock(&l->mtx);
    if (l->writer_active) {
        l->writer_active = false;
    } else {
        l->readers--;
    }
    pthread_cond_broadcast(&l->cv);
    pthread_mutex_unlock(&l->mtx);
}
#endif

/* Pad each shard to 64-byte alignment to avoid false sharing across CPU cores */
struct bunord_cflat_shard {
    bu_rwlock_t       rwlock;
    bunord_flat_map_t table;
};

static inline size_t bu_select_shard(const bunord_cflat_map_t *cm, const void *key) {
    uint64_t h = bu_eval_hash(key, cm->key_size, cm->hash_fn, cm->cb_ctx);
    return (size_t)((h >> 32u) & (uint64_t)cm->shard_mask);
}

BUNORD_API bool bunord_cflat_map_init(
    bunord_cflat_map_t *cm,
    size_t              key_size,
    size_t              val_size,
    size_t              num_shards,
    bunord_hash_fn      hash_fn,
    bunord_eq_fn        eq_fn,
    void               *cb_ctx,
    bunord_alloc_t     *alloc)
{
    if (!cm || key_size == 0) return false;
    if (num_shards == 0) num_shards = BUNORD_DEFAULT_SHARDS;
    size_t p2 = 1u;
    while (p2 < num_shards) p2 <<= 1u;
    num_shards = p2;

    bunord_alloc_t *resolved = bu_resolve_alloc(alloc);
    bunord_cflat_shard_t *shards = (bunord_cflat_shard_t *)bu_alloc(
        resolved, num_shards * sizeof(bunord_cflat_shard_t), 64u);
    if (!shards) return false;

    for (size_t i = 0; i < num_shards; ++i) {
        if (bu_rwlock_init(&shards[i].rwlock) != 0) {
            for (size_t k = 0; k < i; ++k) {
                bunord_flat_map_destroy(&shards[k].table);
                bu_rwlock_destroy(&shards[k].rwlock);
            }
            bu_free(resolved, shards, num_shards * sizeof(bunord_cflat_shard_t), 64u);
            return false;
        }
        (void)bunord_flat_map_init(&shards[i].table, key_size, val_size, hash_fn, eq_fn, cb_ctx, resolved);
    }

    cm->shards     = shards;
    cm->num_shards = num_shards;
    cm->shard_mask = num_shards - 1u;
    cm->key_size   = key_size;
    cm->val_size   = val_size;
    cm->hash_fn    = hash_fn;
    cm->eq_fn      = eq_fn;
    cm->cb_ctx     = cb_ctx;
    cm->alloc      = resolved;
    return true;
}

BUNORD_API void bunord_cflat_map_destroy(bunord_cflat_map_t *cm) {
    if (!cm || !cm->shards) return;
    for (size_t i = 0; i < cm->num_shards; ++i) {
        bunord_flat_map_destroy(&cm->shards[i].table);
        bu_rwlock_destroy(&cm->shards[i].rwlock);
    }
    bu_free(cm->alloc, cm->shards, cm->num_shards * sizeof(bunord_cflat_shard_t), 64u);
    cm->shards = NULL;
    cm->num_shards = 0;
    cm->shard_mask = 0;
}

BUNORD_API void bunord_cflat_map_clear(bunord_cflat_map_t *cm) {
    if (!cm || !cm->shards) return;
    for (size_t i = 0; i < cm->num_shards; ++i) {
        bu_rwlock_wrlock(&cm->shards[i].rwlock);
        bunord_flat_map_clear(&cm->shards[i].table);
        bu_rwlock_unlock(&cm->shards[i].rwlock);
    }
}

BUNORD_API size_t bunord_cflat_map_size(const bunord_cflat_map_t *cm) {
    if (!cm || !cm->shards) return 0;
    size_t total = 0;
    for (size_t i = 0; i < cm->num_shards; ++i) {
        bu_rwlock_rdlock(&cm->shards[i].rwlock);
        total += cm->shards[i].table.size;
        bu_rwlock_unlock(&cm->shards[i].rwlock);
    }
    return total;
}

BUNORD_API bool bunord_cflat_map_empty(const bunord_cflat_map_t *cm) {
    return bunord_cflat_map_size(cm) == 0;
}

BUNORD_API bool bunord_cflat_map_reserve(bunord_cflat_map_t *cm, size_t total_min_elements) {
    if (!cm || !cm->shards) return false;
    size_t per_shard = (total_min_elements + cm->num_shards - 1u) / cm->num_shards;
    bool ok = true;
    for (size_t i = 0; i < cm->num_shards; ++i) {
        bu_rwlock_wrlock(&cm->shards[i].rwlock);
        if (!bunord_flat_map_reserve(&cm->shards[i].table, per_shard)) ok = false;
        bu_rwlock_unlock(&cm->shards[i].rwlock);
        if (!ok) break;
    }
    return ok;
}

/* -------------------------------------------------------------------------
 * Concurrent Shared-Lock Read & Visitation Operations
 * ------------------------------------------------------------------------- */
BUNORD_API bool bunord_cflat_map_contains(const bunord_cflat_map_t *cm, const void *key) {
    if (!cm || !cm->shards || !key) return false;
    bunord_cflat_shard_t *sh = &cm->shards[bu_select_shard(cm, key)];
    bu_rwlock_rdlock(&sh->rwlock);
    bool found = bunord_flat_map_contains(&sh->table, key);
    bu_rwlock_unlock(&sh->rwlock);
    return found;
}

BUNORD_API bool bunord_cflat_map_get_copy(const bunord_cflat_map_t *cm, const void *key, void *out_val) {
    if (!cm || !cm->shards || !key) return false;
    bunord_cflat_shard_t *sh = &cm->shards[bu_select_shard(cm, key)];
    bu_rwlock_rdlock(&sh->rwlock);
    const void *v = bunord_flat_map_get(&sh->table, key);
    bool found = (v != NULL);
    if (found && out_val && cm->val_size > 0) {
        memcpy(out_val, v, cm->val_size);
    }
    bu_rwlock_unlock(&sh->rwlock);
    return found;
}

BUNORD_API size_t bunord_cflat_map_visit(
    const bunord_cflat_map_t *cm,
    const void               *key,
    bunord_visit_const_fn     fn,
    void                     *user_ctx)
{
    if (!cm || !cm->shards || !key) return 0;
    bunord_cflat_shard_t *sh = &cm->shards[bu_select_shard(cm, key)];
    bu_rwlock_rdlock(&sh->rwlock);
    const void *kptr = bunord_flat_map_find_key(&sh->table, key);
    size_t visited = 0;
    if (kptr) {
        const void *vptr = (cm->val_size > 0)
                           ? (const void *)((const unsigned char *)kptr + sh->table.val_offset)
                           : kptr;
        if (fn) fn(kptr, vptr, user_ctx);
        visited = 1u;
    }
    bu_rwlock_unlock(&sh->rwlock);
    return visited;
}

BUNORD_API size_t bunord_cflat_map_visit_all(
    const bunord_cflat_map_t *cm,
    bunord_visit_const_fn     fn,
    void                     *user_ctx)
{
    if (!cm || !cm->shards) return 0;
    size_t visited = 0;
    for (size_t i = 0; i < cm->num_shards; ++i) {
        bunord_cflat_shard_t *sh = &cm->shards[i];
        bu_rwlock_rdlock(&sh->rwlock);
        bunord_flat_iter_t it;
        bunord_flat_iter_init(&it, &sh->table);
        while (bunord_flat_iter_next(&it)) {
            if (fn) fn(it.key, it.val, user_ctx);
            visited++;
        }
        bu_rwlock_unlock(&sh->rwlock);
    }
    return visited;
}

/* -------------------------------------------------------------------------
 * Concurrent Exclusive-Lock Mutation Operations
 * ------------------------------------------------------------------------- */
BUNORD_API size_t bunord_cflat_map_visit_mut(
    bunord_cflat_map_t *cm,
    const void         *key,
    bunord_visit_mut_fn fn,
    void               *user_ctx)
{
    if (!cm || !cm->shards || !key) return 0;
    bunord_cflat_shard_t *sh = &cm->shards[bu_select_shard(cm, key)];
    bu_rwlock_wrlock(&sh->rwlock);
    const void *kptr = bunord_flat_map_find_key(&sh->table, key);
    size_t visited = 0;
    if (kptr) {
        void *vptr = (cm->val_size > 0)
                     ? (void *)((unsigned char *)(uintptr_t)kptr + sh->table.val_offset)
                     : (void *)(uintptr_t)kptr;
        if (fn) fn(kptr, vptr, user_ctx);
        visited = 1u;
    }
    bu_rwlock_unlock(&sh->rwlock);
    return visited;
}

BUNORD_API size_t bunord_cflat_map_visit_all_mut(
    bunord_cflat_map_t *cm,
    bunord_visit_mut_fn fn,
    void               *user_ctx)
{
    if (!cm || !cm->shards) return 0;
    size_t visited = 0;
    for (size_t i = 0; i < cm->num_shards; ++i) {
        bunord_cflat_shard_t *sh = &cm->shards[i];
        bu_rwlock_wrlock(&sh->rwlock);
        bunord_flat_iter_t it;
        bunord_flat_iter_init(&it, &sh->table);
        while (bunord_flat_iter_next(&it)) {
            if (fn) fn(it.key, it.val, user_ctx);
            visited++;
        }
        bu_rwlock_unlock(&sh->rwlock);
    }
    return visited;
}

BUNORD_API bool bunord_cflat_map_insert(
    bunord_cflat_map_t *cm,
    const void         *key,
    const void         *val,
    bool               *out_inserted)
{
    if (out_inserted) *out_inserted = false;
    if (!cm || !cm->shards || !key) return false;
    bunord_cflat_shard_t *sh = &cm->shards[bu_select_shard(cm, key)];
    bu_rwlock_wrlock(&sh->rwlock);
    bool ok = bunord_flat_map_insert(&sh->table, key, val, out_inserted);
    bu_rwlock_unlock(&sh->rwlock);
    return ok;
}

BUNORD_API bool bunord_cflat_map_insert_or_assign(
    bunord_cflat_map_t *cm,
    const void         *key,
    const void         *val,
    bool               *out_inserted)
{
    if (out_inserted) *out_inserted = false;
    if (!cm || !cm->shards || !key) return false;
    bunord_cflat_shard_t *sh = &cm->shards[bu_select_shard(cm, key)];
    bu_rwlock_wrlock(&sh->rwlock);
    bool ok = bunord_flat_map_insert_or_assign(&sh->table, key, val, out_inserted);
    bu_rwlock_unlock(&sh->rwlock);
    return ok;
}

BUNORD_API bool bunord_cflat_map_insert_or_visit(
    bunord_cflat_map_t *cm,
    const void         *key,
    const void         *val,
    bunord_visit_mut_fn fn,
    void               *user_ctx,
    bool               *out_inserted)
{
    if (out_inserted) *out_inserted = false;
    if (!cm || !cm->shards || !key) return false;
    bunord_cflat_shard_t *sh = &cm->shards[bu_select_shard(cm, key)];
    bu_rwlock_wrlock(&sh->rwlock);

    bool ins = false;
    bool ok = bunord_flat_map_insert(&sh->table, key, val, &ins);
    if (ok && !ins && fn) {
        const void *kptr = bunord_flat_map_find_key(&sh->table, key);
        if (kptr) {
            void *vptr = (cm->val_size > 0)
                         ? (void *)((unsigned char *)(uintptr_t)kptr + sh->table.val_offset)
                         : (void *)(uintptr_t)kptr;
            fn(kptr, vptr, user_ctx);
        }
    }
    if (out_inserted) *out_inserted = ins;
    bu_rwlock_unlock(&sh->rwlock);
    return ok;
}

BUNORD_API bool bunord_cflat_map_erase(bunord_cflat_map_t *cm, const void *key) {
    if (!cm || !cm->shards || !key) return false;
    bunord_cflat_shard_t *sh = &cm->shards[bu_select_shard(cm, key)];
    bu_rwlock_wrlock(&sh->rwlock);
    bool erased = bunord_flat_map_erase(&sh->table, key);
    bu_rwlock_unlock(&sh->rwlock);
    return erased;
}

BUNORD_API bool bunord_cflat_map_erase_if_key(
    bunord_cflat_map_t *cm,
    const void         *key,
    bunord_kv_pred_fn   pred,
    void               *user_ctx)
{
    if (!cm || !cm->shards || !key || !pred) return false;
    bunord_cflat_shard_t *sh = &cm->shards[bu_select_shard(cm, key)];
    bu_rwlock_wrlock(&sh->rwlock);
    bool erased = false;
    const void *kptr = bunord_flat_map_find_key(&sh->table, key);
    if (kptr) {
        const void *vptr = (cm->val_size > 0)
                           ? (const void *)((const unsigned char *)kptr + sh->table.val_offset)
                           : kptr;
        if (pred(kptr, vptr, user_ctx)) {
            erased = bunord_flat_map_erase(&sh->table, key);
        }
    }
    bu_rwlock_unlock(&sh->rwlock);
    return erased;
}

BUNORD_API size_t bunord_cflat_map_erase_if(
    bunord_cflat_map_t *cm,
    bunord_kv_pred_fn   pred,
    void               *user_ctx)
{
    if (!cm || !cm->shards || !pred) return 0;
    size_t erased = 0;
    for (size_t s = 0; s < cm->num_shards; ++s) {
        bunord_cflat_shard_t *sh = &cm->shards[s];
        bu_rwlock_wrlock(&sh->rwlock);
        bunord_flat_map_t *m = &sh->table;
        if (m->ctrl && m->size > 0) {
            size_t cap = m->num_groups * BUNORD_PRIV_GROUP_WIDTH;
            for (size_t i = 0; i < cap; ++i) {
                if (!bu_ctrl_is_occupied(m->ctrl[i])) continue;
                unsigned char *slot = m->slots + i * m->slot_stride;
                const void *vptr = (m->val_size > 0) ? (const void *)(slot + m->val_offset) : (const void *)slot;
                if (pred(slot, vptr, user_ctx)) {
                    size_t g = i / BUNORD_PRIV_GROUP_WIDTH;
                    if (bu_group_match_empty(m->ctrl + g * BUNORD_PRIV_GROUP_WIDTH) != 0) {
                        m->ctrl[i] = BUNORD_PRIV_CTRL_EMPTY;
                        m->growth_left++;
                    } else {
                        m->ctrl[i] = BUNORD_PRIV_CTRL_DELETED;
                    }
                    m->size--;
                    erased++;
                }
            }
        }
        bu_rwlock_unlock(&sh->rwlock);
    }
    return erased;
}
/* --- End bunord_concurrent.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BUNORD_IMPLEMENTATION_INCLUDED */
#endif /* BUNORD_IMPLEMENTATION */
