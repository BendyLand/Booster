/*
 * bbloom.h - Pure C11 Port of Boost.Bloom
 *
 * Modern 64-byte (512-bit, `8 x uint64_t`) cache-line-blocked probabilistic
 * Bloom filter (`bbloom_filter_t`) in zero-dependency ISO C11:
 *   1. Cache-Line-Blocked Storage (`BBLOOM_BLOCK_BYTES = 64`):
 *      - Every 512-bit block is 64-byte aligned via `booster_alloc_t`,
 *        bounding every insert and lookup to at most ONE cache line access.
 *      - Construction by `(expected_items, false_positive_rate)` using an
 *        exact Poisson blocked-Bloom model (`bbloom_init_fpr`) or explicit
 *        `(num_blocks, k_probes)` (`bbloom_init_blocks`, `k` in `1..16`).
 *   2. High-Avalanche 64-Bit Hash & Single / Bulk Batch Operations:
 *      - Portable endian-independent `bbloom_hash_bytes(data, len, seed)`
 *      - Direct `insert_hash` / `may_contain_hash` and `insert` / `may_contain`
 *      - Bulk batch operations (`insert_hashes`, `may_contain_hashes`,
 *        `insert_batch`, `may_contain_batch`)
 *   3. Set Algebra, Swamidass-Baldi Cardinality Estimation, & Serialization:
 *      - `clear`, `clone`, `merge_union` (`|=`), `intersect` (`&=`), `eq`
 *      - Block-adjusted Swamidass-Baldi `estimated_count`, `fill_ratio`,
 *        `popcount`, `byte_size`, `bit_size`
 *      - Portable little-endian binary `serialized_size`, `serialize`,
 *        and `deserialize`
 */

#ifndef BBLOOM_H_INCLUDED
#define BBLOOM_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BBLOOM_API
#  if defined(BBLOOM_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BBLOOM_API static __attribute__((unused))
#    else
#      define BBLOOM_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BBLOOM_SHARED_BUILD)
#      define BBLOOM_API __declspec(dllexport)
#    elif defined(BBLOOM_SHARED)
#      define BBLOOM_API __declspec(dllimport)
#    else
#      define BBLOOM_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BBLOOM_API __attribute__((visibility("default")))
#  else
#    define BBLOOM_API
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

typedef booster_alloc_t bbloom_alloc_t;

BBLOOM_API bbloom_alloc_t *bbloom_default_alloc(void);

/* -------------------------------------------------------------------------
 * Constants, Error Codes, & Cache-Line Block Types
 * ------------------------------------------------------------------------- */
#define BBLOOM_BLOCK_BYTES 64u
#define BBLOOM_BLOCK_BITS  512u
#define BBLOOM_BLOCK_WORDS 8u
#define BBLOOM_MIN_PROBES  1u
#define BBLOOM_MAX_PROBES  16u
#define BBLOOM_ALIGN       64u

typedef enum bbloom_err {
    BBLOOM_OK = 0,
    BBLOOM_ERR_INVALID_ARG,
    BBLOOM_ERR_OOM,
    BBLOOM_ERR_INCOMPATIBLE,
    BBLOOM_ERR_BUFFER_TOO_SMALL,
    BBLOOM_ERR_CORRUPT_DATA
} bbloom_err_t;

BBLOOM_API const char *bbloom_err_str(bbloom_err_t err);

typedef struct bbloom_block {
    uint64_t words[BBLOOM_BLOCK_WORDS];
} bbloom_block_t;

typedef struct bbloom_filter {
    bbloom_block_t *blocks;
    size_t          num_blocks;
    uint32_t        k_probes;
    uint64_t        seed;
    bbloom_alloc_t *alloc;
} bbloom_filter_t;

typedef struct bbloom_slice {
    const void *data;
    size_t      len;
} bbloom_slice_t;

/* =========================================================================
 * 1. Construction, Optimal Sizing, & Lifecycle
 * ========================================================================= */
BBLOOM_API bbloom_err_t bbloom_optimal_params(
    size_t    expected_items,
    double    false_positive_rate,
    size_t   *out_num_blocks,
    uint32_t *out_k_probes);

BBLOOM_API bbloom_err_t bbloom_init_fpr(
    bbloom_filter_t *bf,
    size_t           expected_items,
    double           false_positive_rate,
    uint64_t         seed,
    bbloom_alloc_t  *alloc);

BBLOOM_API bbloom_err_t bbloom_init_blocks(
    bbloom_filter_t *bf,
    size_t           num_blocks,
    uint32_t         k_probes,
    uint64_t         seed,
    bbloom_alloc_t  *alloc);

BBLOOM_API bbloom_err_t bbloom_clone(
    bbloom_filter_t       *dst,
    const bbloom_filter_t *src,
    bbloom_alloc_t        *alloc);

BBLOOM_API void bbloom_destroy(bbloom_filter_t *bf);
BBLOOM_API void bbloom_clear(bbloom_filter_t *bf);

/* =========================================================================
 * 2. Hashing, Single-Element, & Bulk Batch Operations
 * ========================================================================= */
BBLOOM_API uint64_t bbloom_hash_bytes(const void *data, size_t len, uint64_t seed);

BBLOOM_API void bbloom_insert_hash(bbloom_filter_t *bf, uint64_t hash);
BBLOOM_API bool bbloom_may_contain_hash(const bbloom_filter_t *bf, uint64_t hash);

BBLOOM_API void bbloom_insert(bbloom_filter_t *bf, const void *data, size_t len);
BBLOOM_API bool bbloom_may_contain(const bbloom_filter_t *bf, const void *data, size_t len);

/* Bulk batch insertion & query (`out_results` is optional; returns match count) */
BBLOOM_API bbloom_err_t bbloom_insert_hashes(
    bbloom_filter_t *bf,
    const uint64_t  *hashes,
    size_t           count);

BBLOOM_API size_t bbloom_may_contain_hashes(
    const bbloom_filter_t *bf,
    const uint64_t        *hashes,
    size_t                 count,
    bool                  *out_results);

BBLOOM_API bbloom_err_t bbloom_insert_batch(
    bbloom_filter_t      *bf,
    const bbloom_slice_t *items,
    size_t                count);

BBLOOM_API size_t bbloom_may_contain_batch(
    const bbloom_filter_t *bf,
    const bbloom_slice_t  *items,
    size_t                 count,
    bool                  *out_results);

/* =========================================================================
 * 3. Set Algebra, Cardinality Estimation, Metrics, & Binary Serialization
 * ========================================================================= */
BBLOOM_API bbloom_err_t bbloom_merge_union(bbloom_filter_t *dst, const bbloom_filter_t *src);
BBLOOM_API bbloom_err_t bbloom_intersect(bbloom_filter_t *dst, const bbloom_filter_t *src);
BBLOOM_API bool         bbloom_eq(const bbloom_filter_t *a, const bbloom_filter_t *b);

BBLOOM_API double   bbloom_estimated_count(const bbloom_filter_t *bf);
BBLOOM_API size_t   bbloom_popcount(const bbloom_filter_t *bf);
BBLOOM_API double   bbloom_fill_ratio(const bbloom_filter_t *bf);
BBLOOM_API size_t   bbloom_byte_size(const bbloom_filter_t *bf);
BBLOOM_API size_t   bbloom_bit_size(const bbloom_filter_t *bf);
BBLOOM_API size_t   bbloom_num_blocks(const bbloom_filter_t *bf);
BBLOOM_API uint32_t bbloom_k_probes(const bbloom_filter_t *bf);
BBLOOM_API uint64_t bbloom_seed(const bbloom_filter_t *bf);

BBLOOM_API size_t bbloom_serialized_size(const bbloom_filter_t *bf);

BBLOOM_API bbloom_err_t bbloom_serialize(
    const bbloom_filter_t *bf,
    uint8_t               *out_buf,
    size_t                 buf_cap,
    size_t                *out_written);

BBLOOM_API bbloom_err_t bbloom_deserialize(
    bbloom_filter_t *bf,
    const uint8_t   *buf,
    size_t           buf_len,
    bbloom_alloc_t  *alloc);

#ifdef __cplusplus
}
#endif

#endif /* BBLOOM_H_INCLUDED */
