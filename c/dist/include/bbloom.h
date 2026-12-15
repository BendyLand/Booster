/*
 * single_header/bbloom.h - Single-Header Pure C11 Boost.Bloom Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -lm):
 *     In ONE .c file before including this header:
 *       #define BBLOOM_IMPLEMENTATION
 *       #include "bbloom.h"
 *     In all other files:
 *       #include "bbloom.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -lm):
 *       #define BBLOOM_HEADER_ONLY
 *       #include "bbloom.h"
 */
#ifdef BBLOOM_HEADER_ONLY
#  ifndef BBLOOM_STATIC
#    define BBLOOM_STATIC
#  endif
#  ifndef BBLOOM_IMPLEMENTATION
#    define BBLOOM_IMPLEMENTATION
#  endif
#endif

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

#ifdef BBLOOM_IMPLEMENTATION
#ifndef BBLOOM_IMPLEMENTATION_INCLUDED
#define BBLOOM_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BBLOOM_AMALGAMATED 1

/* --- Begin bbloom_internal.h --- */
/*
 * bbloom_internal.h - 128-bit folded multiply, fast range reduction, & block probing
 */

#ifndef BBLOOM_INTERNAL_H_INCLUDED
#define BBLOOM_INTERNAL_H_INCLUDED

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef BBLOOM_INTERNAL
#  if defined(BBLOOM_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BBLOOM_INTERNAL static __attribute__((unused))
#    else
#      define BBLOOM_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BBLOOM_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BBLOOM_INTERNAL
#  endif
#endif

#define BBLOOM_SERIAL_HEADER_BYTES 32u
#define BBLOOM_SERIAL_MAGIC        UINT32_C(0x4d4c4242) /* "BBLM" in LE */
#define BBLOOM_SERIAL_VERSION      UINT32_C(1)

static inline bbloom_alloc_t *bbloom_resolve_alloc(bbloom_alloc_t *a) {
    return a ? a : bbloom_default_alloc();
}

/* Portable 64x64 -> 128-bit unsigned multiplication */
static inline void bbloom_umul128(uint64_t a, uint64_t b, uint64_t *out_hi, uint64_t *out_lo) {
    uint64_t a_lo = (uint32_t)a;
    uint64_t a_hi = a >> 32u;
    uint64_t b_lo = (uint32_t)b;
    uint64_t b_hi = b >> 32u;

    uint64_t p0 = a_lo * b_lo;
    uint64_t p1 = a_lo * b_hi;
    uint64_t p2 = a_hi * b_lo;
    uint64_t p3 = a_hi * b_hi;

    uint64_t mid = (p0 >> 32u) + (uint32_t)p1 + (uint32_t)p2;
    *out_hi = p3 + (p1 >> 32u) + (p2 >> 32u) + (mid >> 32u);
    *out_lo = (p0 & UINT64_C(0xffffffff)) | (mid << 32u);
}

static inline uint64_t bbloom_mum64(uint64_t a, uint64_t b) {
    uint64_t hi = 0u;
    uint64_t lo = 0u;
    bbloom_umul128(a, b, &hi, &lo);
    return hi ^ lo;
}

/* Lemire fast range reduction: maps uniform 64-bit `hash` into `[0, n)` without division */
static inline size_t bbloom_fast_range(uint64_t hash, size_t n) {
    uint64_t hi = 0u;
    uint64_t lo = 0u;
    bbloom_umul128(hash, (uint64_t)n, &hi, &lo);
    return (size_t)hi;
}

/* Bijective SplitMix64 / Moremur avalanche mixer */
static inline uint64_t bbloom_mix64(uint64_t x) {
    x ^= x >> 30u;
    x *= UINT64_C(0xbf58476d1ce4e5b9);
    x ^= x >> 27u;
    x *= UINT64_C(0x94d049bb133111eb);
    x ^= x >> 31u;
    return x;
}

static inline uint32_t bbloom_popcount64(uint64_t x) {
#if defined(__GNUC__) || defined(__clang__)
    return (uint32_t)__builtin_popcountll(x);
#else
    x = x - ((x >> 1u) & UINT64_C(0x5555555555555555));
    x = (x & UINT64_C(0x3333333333333333)) + ((x >> 2u) & UINT64_C(0x3333333333333333));
    x = (x + (x >> 4u)) & UINT64_C(0x0f0f0f0f0f0f0f0f);
    return (uint32_t)((x * UINT64_C(0x0101010101010101)) >> 56u);
#endif
}

/* Little-endian helpers for portable hashing & serialization */
static inline uint32_t bbloom_read_le32(const uint8_t *p) {
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8u) |
           ((uint32_t)p[2] << 16u) |
           ((uint32_t)p[3] << 24u);
}

static inline uint64_t bbloom_read_le64(const uint8_t *p) {
    return ((uint64_t)bbloom_read_le32(p)) |
           ((uint64_t)bbloom_read_le32(p + 4) << 32u);
}

static inline void bbloom_write_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8u) & 0xffu);
    p[2] = (uint8_t)((v >> 16u) & 0xffu);
    p[3] = (uint8_t)((v >> 24u) & 0xffu);
}

static inline void bbloom_write_le64(uint8_t *p, uint64_t v) {
    bbloom_write_le32(p, (uint32_t)(v & UINT64_C(0xffffffff)));
    bbloom_write_le32(p + 4, (uint32_t)(v >> 32u));
}

/* In-line 512-bit block insert & probe (`1 <= k <= 16`) */
static inline void bbloom_block_insert(bbloom_block_t *blk, uint64_t hash, uint32_t k) {
    /*
     * Derive up to 3 independent 64-bit probe streams (`7` x 9-bit coordinates per 64-bit word).
     * Notice `hash` itself was used via `bbloom_fast_range` (its top bits) to pick the block,
     * so mixing `hash ^ GOLDEN` decouples in-block bit selection completely from block index!
     */
    uint64_t s = bbloom_mix64(hash ^ UINT64_C(0x9e3779b97f4a7c15));
    uint32_t avail = 7u;
    uint64_t cur   = s;
    for (uint32_t i = 0u; i < k; ++i) {
        if (avail == 0u) {
            s     = bbloom_mix64(s + UINT64_C(0x9e3779b97f4a7c15));
            cur   = s;
            avail = 7u;
        }
        uint32_t bit_idx = (uint32_t)(cur & 511u);
        blk->words[bit_idx >> 6u] |= (UINT64_C(1) << (bit_idx & 63u));
        cur >>= 9u;
        avail--;
    }
}

static inline bool bbloom_block_may_contain(const bbloom_block_t *blk, uint64_t hash, uint32_t k) {
    uint64_t s = bbloom_mix64(hash ^ UINT64_C(0x9e3779b97f4a7c15));
    uint32_t avail = 7u;
    uint64_t cur   = s;
    for (uint32_t i = 0u; i < k; ++i) {
        if (avail == 0u) {
            s     = bbloom_mix64(s + UINT64_C(0x9e3779b97f4a7c15));
            cur   = s;
            avail = 7u;
        }
        uint32_t bit_idx = (uint32_t)(cur & 511u);
        if ((blk->words[bit_idx >> 6u] & (UINT64_C(1) << (bit_idx & 63u))) == 0u) {
            return false;
        }
        cur >>= 9u;
        avail--;
    }
    return true;
}

#endif /* BBLOOM_INTERNAL_H_INCLUDED */
/* --- End bbloom_internal.h --- */

/* --- Begin bbloom_hash.c --- */
/*
 * bbloom_hash.c - Portable high-avalanche 64-bit byte-slice hashing (wyhash-style 128-bit mum)
 */


#define BBLOOM_HASH_P0 UINT64_C(0xa0761d6478bd642f)
#define BBLOOM_HASH_P1 UINT64_C(0xe7037ed1a0b428db)
#define BBLOOM_HASH_P2 UINT64_C(0x8ebc6af09c88c6e3)
#define BBLOOM_HASH_P3 UINT64_C(0x589965cc75374cc3)

static inline uint64_t bbloom_read_small(const uint8_t *p, size_t k) {
    /* k in 1..3 */
    return ((uint64_t)p[0] << 16u) |
           ((uint64_t)p[k >> 1u] << 8u) |
           ((uint64_t)p[k - 1u]);
}

BBLOOM_API uint64_t bbloom_hash_bytes(const void *data, size_t len, uint64_t seed) {
    const uint8_t *p = (const uint8_t *)data;
    seed ^= bbloom_mum64(seed ^ BBLOOM_HASH_P0, BBLOOM_HASH_P1);

    uint64_t a = 0u;
    uint64_t b = 0u;

    if (len == 0u || !p) {
        return bbloom_mum64(BBLOOM_HASH_P1 ^ seed, BBLOOM_HASH_P2);
    }

    if (len <= 16u) {
        if (len >= 4u) {
            a = ((uint64_t)bbloom_read_le32(p) << 32u) |
                (uint64_t)bbloom_read_le32(p + ((len >> 3u) << 2u));
            b = ((uint64_t)bbloom_read_le32(p + len - 4u) << 32u) |
                (uint64_t)bbloom_read_le32(p + len - 4u - ((len >> 3u) << 2u));
        } else {
            a = bbloom_read_small(p, len);
            b = 0u;
        }
    } else {
        size_t i = len;
        if (i > 48u) {
            uint64_t see1 = seed;
            uint64_t see2 = seed;
            do {
                seed = bbloom_mum64(bbloom_read_le64(p)      ^ BBLOOM_HASH_P1, bbloom_read_le64(p + 8u)  ^ seed);
                see1 = bbloom_mum64(bbloom_read_le64(p + 16u) ^ BBLOOM_HASH_P2, bbloom_read_le64(p + 24u) ^ see1);
                see2 = bbloom_mum64(bbloom_read_le64(p + 32u) ^ BBLOOM_HASH_P3, bbloom_read_le64(p + 40u) ^ see2);
                p += 48u;
                i -= 48u;
            } while (i > 48u);
            seed ^= see1 ^ see2;
        }
        while (i > 16u) {
            seed = bbloom_mum64(bbloom_read_le64(p) ^ BBLOOM_HASH_P1, bbloom_read_le64(p + 8u) ^ seed);
            p += 16u;
            i -= 16u;
        }
        a = bbloom_read_le64(p + i - 16u);
        b = bbloom_read_le64(p + i - 8u);
    }

    a ^= BBLOOM_HASH_P1;
    b ^= seed;
    bbloom_umul128(a, b, &b, &a);
    return bbloom_mum64(a ^ BBLOOM_HASH_P0 ^ (uint64_t)len, b ^ BBLOOM_HASH_P1);
}
/* --- End bbloom_hash.c --- */

/* --- Begin bbloom_filter.c --- */
/*
 * bbloom_filter.c - 64-byte aligned allocator, Poisson blocked-Bloom optimal
 *                   sizing, lifecycle, single & bulk batch insert / lookup
 */


/* -------------------------------------------------------------------------
 * Default 64-Byte-Capable Allocator & Error Strings
 * ------------------------------------------------------------------------- */
static void *bbloom_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0u) bytes = 1u;
    if (align <= _Alignof(max_align_t)) {
        return malloc(bytes);
    }
    if ((align & (align - 1u)) != 0u) {
        size_t p = _Alignof(max_align_t);
        while (p < align) p <<= 1u;
        align = p;
    }
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) return NULL;
    uintptr_t start   = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    return (void *)aligned;
}

static void bbloom_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) return;
    if (align <= _Alignof(max_align_t)) {
        free(ptr);
    } else {
        free(((void **)ptr)[-1]);
    }
}

static bbloom_alloc_t bbloom_g_default_alloc = {
    bbloom_default_alloc_fn,
    bbloom_default_free_fn,
    NULL
};

BBLOOM_API bbloom_alloc_t *bbloom_default_alloc(void) {
    return &bbloom_g_default_alloc;
}

BBLOOM_API const char *bbloom_err_str(bbloom_err_t err) {
    switch (err) {
        case BBLOOM_OK:                   return "ok";
        case BBLOOM_ERR_INVALID_ARG:      return "invalid argument";
        case BBLOOM_ERR_OOM:              return "out of memory";
        case BBLOOM_ERR_INCOMPATIBLE:     return "incompatible bloom filter configuration";
        case BBLOOM_ERR_BUFFER_TOO_SMALL: return "output buffer too small";
        case BBLOOM_ERR_CORRUPT_DATA:     return "corrupt serialized bloom filter";
        default:                          return "error";
    }
}

/* -------------------------------------------------------------------------
 * Poisson 512-Bit Cache-Line-Blocked False-Positive Rate Model
 * ------------------------------------------------------------------------- */
static inline double bbloom_inblock_fpr(uint32_t j_items, uint32_t k) {
    if (j_items == 0u) {
        return 0.0;
    }
    /* (1 - (1 - 1/512)^(k * j))^k */
    const double log_stay_zero = -0.0019550348358525033; /* ln(511.0 / 512.0) */
    double p_zero = exp(log_stay_zero * (double)k * (double)j_items);
    double p_one  = 1.0 - p_zero;
    if (p_one <= 0.0) return 0.0;
    return pow(p_one, (double)k);
}

static double bbloom_blocked_fpr(double bits_per_item, uint32_t k) {
    const double lambda = 512.0 / bits_per_item;
    if (lambda <= 0.0) {
        return 0.0;
    }

    uint32_t j0 = (lambda >= 1.0) ? (uint32_t)floor(lambda) : 0u;
    double log_p0 = (j0 == 0u)
        ? (-lambda)
        : (-lambda + (double)j0 * log(lambda) - lgamma((double)j0 + 1.0));
    double p0 = exp(log_p0);

    double total = p0 * bbloom_inblock_fpr(j0, k);
    const double cutoff = p0 * 1e-15;

    /* Sum upward j = j0 + 1, j0 + 2, ... */
    double p_up = p0;
    for (uint32_t j = j0 + 1u; j <= j0 + 4096u; ++j) {
        p_up *= lambda / (double)j;
        total += p_up * bbloom_inblock_fpr(j, k);
        if (p_up < cutoff && j > j0 + 8u) {
            break;
        }
    }

    /* Sum downward j = j0 - 1, ..., 1 (j == 0 contributes 0 to FPR) */
    double p_dn = p0;
    for (uint32_t j = j0; j > 1u; --j) {
        p_dn *= (double)j / lambda;
        total += p_dn * bbloom_inblock_fpr(j - 1u, k);
        if (p_dn < cutoff) {
            break;
        }
    }

    return total;
}

static double bbloom_best_fpr_for_c(double bits_per_item, uint32_t *out_best_k) {
    /* Unblocked optimum k ~= c * ln(2); search neighbors in [1, 16] */
    int k_est = (int)floor(bits_per_item * 0.6931471805599453 + 0.5);
    if (k_est < (int)BBLOOM_MIN_PROBES) k_est = (int)BBLOOM_MIN_PROBES;
    if (k_est > (int)BBLOOM_MAX_PROBES) k_est = (int)BBLOOM_MAX_PROBES;

    int k_lo = (k_est > 3) ? (k_est - 3) : (int)BBLOOM_MIN_PROBES;
    int k_hi = (k_est + 3 <= (int)BBLOOM_MAX_PROBES) ? (k_est + 3) : (int)BBLOOM_MAX_PROBES;

    double   best_fpr = 2.0;
    uint32_t best_k   = (uint32_t)k_est;
    for (int k = k_lo; k <= k_hi; ++k) {
        double f = bbloom_blocked_fpr(bits_per_item, (uint32_t)k);
        if (f < best_fpr) {
            best_fpr = f;
            best_k   = (uint32_t)k;
        }
    }
    if (out_best_k) {
        *out_best_k = best_k;
    }
    return best_fpr;
}

/* =========================================================================
 * 1. Construction, Optimal Sizing, & Lifecycle
 * ========================================================================= */
BBLOOM_API bbloom_err_t bbloom_optimal_params(
    size_t    expected_items,
    double    false_positive_rate,
    size_t   *out_num_blocks,
    uint32_t *out_k_probes)
{
    if (!out_num_blocks || !out_k_probes ||
        isnan(false_positive_rate) ||
        !(false_positive_rate > 0.0 && false_positive_rate < 1.0))
    {
        return BBLOOM_ERR_INVALID_ARG;
    }

    if (expected_items == 0u) {
        *out_num_blocks = 1u;
        double k_raw = floor(-log(false_positive_rate) / 0.6931471805599453 + 0.5);
        if (k_raw < (double)BBLOOM_MIN_PROBES) k_raw = (double)BBLOOM_MIN_PROBES;
        if (k_raw > (double)BBLOOM_MAX_PROBES) k_raw = (double)BBLOOM_MAX_PROBES;
        *out_k_probes = (uint32_t)k_raw;
        return BBLOOM_OK;
    }

    /* Unblocked Shannon lower bound c_min = -ln(p) / (ln 2)^2 */
    const double ln2_sq = 0.4804530139182014;
    double c_lo = -log(false_positive_rate) / ln2_sq;
    if (c_lo < 0.5) {
        c_lo = 0.5;
    }

    uint32_t k_pick = 1u;
    double   c_hi   = c_lo;
    while (c_hi < 4096.0 && bbloom_best_fpr_for_c(c_hi, &k_pick) > false_positive_rate) {
        c_lo = c_hi;
        c_hi *= 1.5;
    }

    if (c_hi > c_lo) {
        for (int iter = 0; iter < 28; ++iter) {
            double mid = 0.5 * (c_lo + c_hi);
            if (bbloom_best_fpr_for_c(mid, &k_pick) <= false_positive_rate) {
                c_hi = mid;
            } else {
                c_lo = mid;
            }
        }
    }

    double total_bits_f = ceil((double)expected_items * c_hi);
    if (total_bits_f >= (double)(SIZE_MAX - 512u)) {
        return BBLOOM_ERR_OOM;
    }
    size_t total_bits = (size_t)total_bits_f;
    size_t nblocks    = (total_bits + 511u) / 512u;
    if (nblocks == 0u) {
        nblocks = 1u;
    }

    double actual_c = ((double)nblocks * 512.0) / (double)expected_items;
    (void)bbloom_best_fpr_for_c(actual_c, &k_pick);

    *out_num_blocks = nblocks;
    *out_k_probes   = k_pick;
    return BBLOOM_OK;
}

BBLOOM_API bbloom_err_t bbloom_init_blocks(
    bbloom_filter_t *bf,
    size_t           num_blocks,
    uint32_t         k_probes,
    uint64_t         seed,
    bbloom_alloc_t  *alloc)
{
    if (!bf || num_blocks == 0u ||
        k_probes < BBLOOM_MIN_PROBES || k_probes > BBLOOM_MAX_PROBES)
    {
        return BBLOOM_ERR_INVALID_ARG;
    }
    if (num_blocks > (SIZE_MAX / sizeof(bbloom_block_t))) {
        return BBLOOM_ERR_OOM;
    }

    memset(bf, 0, sizeof(*bf));
    bbloom_alloc_t *a = bbloom_resolve_alloc(alloc);
    size_t bytes = num_blocks * sizeof(bbloom_block_t);

    bbloom_block_t *mem = (bbloom_block_t *)a->alloc_fn(bytes, BBLOOM_ALIGN, a->ctx);
    if (!mem) {
        return BBLOOM_ERR_OOM;
    }
    memset(mem, 0, bytes);

    bf->blocks     = mem;
    bf->num_blocks = num_blocks;
    bf->k_probes   = k_probes;
    bf->seed       = seed;
    bf->alloc      = a;
    return BBLOOM_OK;
}

BBLOOM_API bbloom_err_t bbloom_init_fpr(
    bbloom_filter_t *bf,
    size_t           expected_items,
    double           false_positive_rate,
    uint64_t         seed,
    bbloom_alloc_t  *alloc)
{
    if (!bf) {
        return BBLOOM_ERR_INVALID_ARG;
    }
    size_t   nblocks  = 0u;
    uint32_t k_probes = 0u;
    bbloom_err_t err = bbloom_optimal_params(
        expected_items, false_positive_rate, &nblocks, &k_probes);
    if (err != BBLOOM_OK) {
        return err;
    }
    return bbloom_init_blocks(bf, nblocks, k_probes, seed, alloc);
}

BBLOOM_API bbloom_err_t bbloom_clone(
    bbloom_filter_t       *dst,
    const bbloom_filter_t *src,
    bbloom_alloc_t        *alloc)
{
    if (!dst || !src || !src->blocks || src->num_blocks == 0u) {
        return BBLOOM_ERR_INVALID_ARG;
    }
    bbloom_alloc_t *use_alloc = alloc ? alloc : src->alloc;
    bbloom_err_t err = bbloom_init_blocks(
        dst, src->num_blocks, src->k_probes, src->seed, use_alloc);
    if (err != BBLOOM_OK) {
        return err;
    }
    memcpy(dst->blocks, src->blocks, src->num_blocks * sizeof(bbloom_block_t));
    return BBLOOM_OK;
}

BBLOOM_API void bbloom_destroy(bbloom_filter_t *bf) {
    if (!bf) {
        return;
    }
    if (bf->blocks && bf->alloc) {
        bf->alloc->free_fn(
            bf->blocks,
            bf->num_blocks * sizeof(bbloom_block_t),
            BBLOOM_ALIGN,
            bf->alloc->ctx);
    }
    memset(bf, 0, sizeof(*bf));
}

BBLOOM_API void bbloom_clear(bbloom_filter_t *bf) {
    if (!bf || !bf->blocks || bf->num_blocks == 0u) {
        return;
    }
    memset(bf->blocks, 0, bf->num_blocks * sizeof(bbloom_block_t));
}

/* =========================================================================
 * 2. Single-Element & Bulk Batch Operations
 * ========================================================================= */
BBLOOM_API void bbloom_insert_hash(bbloom_filter_t *bf, uint64_t hash) {
    if (!bf || !bf->blocks || bf->num_blocks == 0u) {
        return;
    }
    size_t idx = bbloom_fast_range(hash, bf->num_blocks);
    bbloom_block_insert(&bf->blocks[idx], hash, bf->k_probes);
}

BBLOOM_API bool bbloom_may_contain_hash(const bbloom_filter_t *bf, uint64_t hash) {
    if (!bf || !bf->blocks || bf->num_blocks == 0u) {
        return false;
    }
    size_t idx = bbloom_fast_range(hash, bf->num_blocks);
    return bbloom_block_may_contain(&bf->blocks[idx], hash, bf->k_probes);
}

BBLOOM_API void bbloom_insert(bbloom_filter_t *bf, const void *data, size_t len) {
    if (!bf || !bf->blocks || bf->num_blocks == 0u) {
        return;
    }
    uint64_t h = bbloom_hash_bytes(data, len, bf->seed);
    size_t idx = bbloom_fast_range(h, bf->num_blocks);
    bbloom_block_insert(&bf->blocks[idx], h, bf->k_probes);
}

BBLOOM_API bool bbloom_may_contain(const bbloom_filter_t *bf, const void *data, size_t len) {
    if (!bf || !bf->blocks || bf->num_blocks == 0u) {
        return false;
    }
    uint64_t h = bbloom_hash_bytes(data, len, bf->seed);
    size_t idx = bbloom_fast_range(h, bf->num_blocks);
    return bbloom_block_may_contain(&bf->blocks[idx], h, bf->k_probes);
}

BBLOOM_API bbloom_err_t bbloom_insert_hashes(
    bbloom_filter_t *bf,
    const uint64_t  *hashes,
    size_t           count)
{
    if (!bf || !bf->blocks || bf->num_blocks == 0u || (count > 0u && !hashes)) {
        return BBLOOM_ERR_INVALID_ARG;
    }
    const size_t   nb = bf->num_blocks;
    const uint32_t k  = bf->k_probes;
    for (size_t i = 0u; i < count; ++i) {
        uint64_t h   = hashes[i];
        size_t   idx = bbloom_fast_range(h, nb);
        bbloom_block_insert(&bf->blocks[idx], h, k);
    }
    return BBLOOM_OK;
}

BBLOOM_API size_t bbloom_may_contain_hashes(
    const bbloom_filter_t *bf,
    const uint64_t        *hashes,
    size_t                 count,
    bool                  *out_results)
{
    if (!bf || !bf->blocks || bf->num_blocks == 0u || (count > 0u && !hashes)) {
        return 0u;
    }
    const size_t   nb   = bf->num_blocks;
    const uint32_t k    = bf->k_probes;
    size_t         hits = 0u;
    for (size_t i = 0u; i < count; ++i) {
        uint64_t h   = hashes[i];
        size_t   idx = bbloom_fast_range(h, nb);
        bool     hit = bbloom_block_may_contain(&bf->blocks[idx], h, k);
        if (out_results) {
            out_results[i] = hit;
        }
        hits += hit ? 1u : 0u;
    }
    return hits;
}

BBLOOM_API bbloom_err_t bbloom_insert_batch(
    bbloom_filter_t      *bf,
    const bbloom_slice_t *items,
    size_t                count)
{
    if (!bf || !bf->blocks || bf->num_blocks == 0u || (count > 0u && !items)) {
        return BBLOOM_ERR_INVALID_ARG;
    }
    const size_t   nb   = bf->num_blocks;
    const uint32_t k    = bf->k_probes;
    const uint64_t seed = bf->seed;
    for (size_t i = 0u; i < count; ++i) {
        uint64_t h   = bbloom_hash_bytes(items[i].data, items[i].len, seed);
        size_t   idx = bbloom_fast_range(h, nb);
        bbloom_block_insert(&bf->blocks[idx], h, k);
    }
    return BBLOOM_OK;
}

BBLOOM_API size_t bbloom_may_contain_batch(
    const bbloom_filter_t *bf,
    const bbloom_slice_t  *items,
    size_t                 count,
    bool                  *out_results)
{
    if (!bf || !bf->blocks || bf->num_blocks == 0u || (count > 0u && !items)) {
        return 0u;
    }
    const size_t   nb   = bf->num_blocks;
    const uint32_t k    = bf->k_probes;
    const uint64_t seed = bf->seed;
    size_t         hits = 0u;
    for (size_t i = 0u; i < count; ++i) {
        uint64_t h   = bbloom_hash_bytes(items[i].data, items[i].len, seed);
        size_t   idx = bbloom_fast_range(h, nb);
        bool     hit = bbloom_block_may_contain(&bf->blocks[idx], h, k);
        if (out_results) {
            out_results[i] = hit;
        }
        hits += hit ? 1u : 0u;
    }
    return hits;
}
/* --- End bbloom_filter.c --- */

/* --- Begin bbloom_ops.c --- */
/*
 * bbloom_ops.c - Set algebra (union/intersect), block-adjusted Swamidass-Baldi
 *                cardinality estimation, metrics, & binary serialization
 */


/* =========================================================================
 * 1. Set Algebra & Equality
 * ========================================================================= */
static bool bbloom_compatible(const bbloom_filter_t *a, const bbloom_filter_t *b) {
    return a && b && a->blocks && b->blocks &&
           a->num_blocks > 0u &&
           a->num_blocks == b->num_blocks &&
           a->k_probes == b->k_probes &&
           a->seed == b->seed;
}

BBLOOM_API bbloom_err_t bbloom_merge_union(bbloom_filter_t *dst, const bbloom_filter_t *src) {
    if (!dst || !src) {
        return BBLOOM_ERR_INVALID_ARG;
    }
    if (!bbloom_compatible(dst, src)) {
        return BBLOOM_ERR_INCOMPATIBLE;
    }
    for (size_t b = 0u; b < dst->num_blocks; ++b) {
        for (size_t w = 0u; w < BBLOOM_BLOCK_WORDS; ++w) {
            dst->blocks[b].words[w] |= src->blocks[b].words[w];
        }
    }
    return BBLOOM_OK;
}

BBLOOM_API bbloom_err_t bbloom_intersect(bbloom_filter_t *dst, const bbloom_filter_t *src) {
    if (!dst || !src) {
        return BBLOOM_ERR_INVALID_ARG;
    }
    if (!bbloom_compatible(dst, src)) {
        return BBLOOM_ERR_INCOMPATIBLE;
    }
    for (size_t b = 0u; b < dst->num_blocks; ++b) {
        for (size_t w = 0u; w < BBLOOM_BLOCK_WORDS; ++w) {
            dst->blocks[b].words[w] &= src->blocks[b].words[w];
        }
    }
    return BBLOOM_OK;
}

BBLOOM_API bool bbloom_eq(const bbloom_filter_t *a, const bbloom_filter_t *b) {
    if (!bbloom_compatible(a, b)) {
        return false;
    }
    return memcmp(a->blocks, b->blocks, a->num_blocks * sizeof(bbloom_block_t)) == 0;
}

/* =========================================================================
 * 2. Swamidass-Baldi Block-Adjusted Cardinality Estimation & Metrics
 * ========================================================================= */
BBLOOM_API size_t bbloom_popcount(const bbloom_filter_t *bf) {
    if (!bf || !bf->blocks || bf->num_blocks == 0u) {
        return 0u;
    }
    size_t total = 0u;
    for (size_t b = 0u; b < bf->num_blocks; ++b) {
        const uint64_t *w = bf->blocks[b].words;
        for (size_t i = 0u; i < BBLOOM_BLOCK_WORDS; ++i) {
            total += (size_t)bbloom_popcount64(w[i]);
        }
    }
    return total;
}

BBLOOM_API double bbloom_estimated_count(const bbloom_filter_t *bf) {
    if (!bf || !bf->blocks || bf->num_blocks == 0u || bf->k_probes == 0u) {
        return 0.0;
    }
    /*
     * Block-adjusted Swamidass-Baldi MLE:
     *   Within each 512-bit block b with X_b set bits, each probe independently
     *   touches a bit with probability 1/512, so E[1 - X_b/512] = (511/512)^(k * n_b),
     *   giving n_hat_b = ln(1 - X_b / 512) / (k * ln(511 / 512)).
     *   Summing per-block estimates across all blocks avoids Jensen bias from
     *   Poisson load variance across blocks!
     */
    const double inv_denom = 1.0 / ((double)bf->k_probes * 0.0019550348358525033);
    double total_est = 0.0;

    for (size_t b = 0u; b < bf->num_blocks; ++b) {
        const uint64_t *w = bf->blocks[b].words;
        uint32_t xb = 0u;
        for (size_t i = 0u; i < BBLOOM_BLOCK_WORDS; ++i) {
            xb += bbloom_popcount64(w[i]);
        }
        if (xb == 0u) {
            continue;
        }
        double zero_frac = (xb < BBLOOM_BLOCK_BITS)
            ? (1.0 - ((double)xb / 512.0))
            : (0.5 / 512.0); /* continuity clamp for saturated 512/512 block */
        total_est += (-log(zero_frac)) * inv_denom;
    }
    return total_est;
}

BBLOOM_API double bbloom_fill_ratio(const bbloom_filter_t *bf) {
    size_t bits = bbloom_bit_size(bf);
    if (bits == 0u) {
        return 0.0;
    }
    return (double)bbloom_popcount(bf) / (double)bits;
}

BBLOOM_API size_t bbloom_byte_size(const bbloom_filter_t *bf) {
    return (bf && bf->blocks) ? (bf->num_blocks * BBLOOM_BLOCK_BYTES) : 0u;
}

BBLOOM_API size_t bbloom_bit_size(const bbloom_filter_t *bf) {
    return (bf && bf->blocks) ? (bf->num_blocks * BBLOOM_BLOCK_BITS) : 0u;
}

BBLOOM_API size_t bbloom_num_blocks(const bbloom_filter_t *bf) {
    return (bf && bf->blocks) ? bf->num_blocks : 0u;
}

BBLOOM_API uint32_t bbloom_k_probes(const bbloom_filter_t *bf) {
    return bf ? bf->k_probes : 0u;
}

BBLOOM_API uint64_t bbloom_seed(const bbloom_filter_t *bf) {
    return bf ? bf->seed : 0u;
}

/* =========================================================================
 * 3. Portable Little-Endian Binary Serialization
 * ========================================================================= */
BBLOOM_API size_t bbloom_serialized_size(const bbloom_filter_t *bf) {
    if (!bf || !bf->blocks || bf->num_blocks == 0u) {
        return 0u;
    }
    return BBLOOM_SERIAL_HEADER_BYTES + (bf->num_blocks * BBLOOM_BLOCK_BYTES);
}

BBLOOM_API bbloom_err_t bbloom_serialize(
    const bbloom_filter_t *bf,
    uint8_t               *out_buf,
    size_t                 buf_cap,
    size_t                *out_written)
{
    if (!bf || !bf->blocks || bf->num_blocks == 0u) {
        return BBLOOM_ERR_INVALID_ARG;
    }
    size_t needed = bbloom_serialized_size(bf);
    if (out_written) {
        *out_written = needed;
    }
    if (!out_buf) {
        return out_written ? BBLOOM_OK : BBLOOM_ERR_INVALID_ARG;
    }
    if (buf_cap < needed) {
        return BBLOOM_ERR_BUFFER_TOO_SMALL;
    }

    bbloom_write_le32(out_buf + 0u,  BBLOOM_SERIAL_MAGIC);
    bbloom_write_le32(out_buf + 4u,  BBLOOM_SERIAL_VERSION);
    bbloom_write_le64(out_buf + 8u,  (uint64_t)bf->num_blocks);
    bbloom_write_le32(out_buf + 16u, bf->k_probes);
    bbloom_write_le32(out_buf + 20u, 0u);
    bbloom_write_le64(out_buf + 24u, bf->seed);

    uint8_t *p = out_buf + BBLOOM_SERIAL_HEADER_BYTES;
    for (size_t b = 0u; b < bf->num_blocks; ++b) {
        for (size_t w = 0u; w < BBLOOM_BLOCK_WORDS; ++w) {
            bbloom_write_le64(p, bf->blocks[b].words[w]);
            p += 8u;
        }
    }
    return BBLOOM_OK;
}

BBLOOM_API bbloom_err_t bbloom_deserialize(
    bbloom_filter_t *bf,
    const uint8_t   *buf,
    size_t           buf_len,
    bbloom_alloc_t  *alloc)
{
    if (!bf || !buf) {
        return BBLOOM_ERR_INVALID_ARG;
    }
    if (buf_len < BBLOOM_SERIAL_HEADER_BYTES) {
        return BBLOOM_ERR_CORRUPT_DATA;
    }

    uint32_t magic    = bbloom_read_le32(buf + 0u);
    uint32_t version  = bbloom_read_le32(buf + 4u);
    uint64_t nblk64   = bbloom_read_le64(buf + 8u);
    uint32_t k_probes = bbloom_read_le32(buf + 16u);
    uint32_t flags    = bbloom_read_le32(buf + 20u);
    uint64_t seed     = bbloom_read_le64(buf + 24u);

    if (magic != BBLOOM_SERIAL_MAGIC ||
        version != BBLOOM_SERIAL_VERSION ||
        flags != 0u ||
        nblk64 == 0u ||
        k_probes < BBLOOM_MIN_PROBES ||
        k_probes > BBLOOM_MAX_PROBES)
    {
        return BBLOOM_ERR_CORRUPT_DATA;
    }
    if (nblk64 > (uint64_t)((SIZE_MAX - BBLOOM_SERIAL_HEADER_BYTES) / BBLOOM_BLOCK_BYTES)) {
        return BBLOOM_ERR_CORRUPT_DATA;
    }

    size_t nblocks = (size_t)nblk64;
    size_t needed  = BBLOOM_SERIAL_HEADER_BYTES + (nblocks * BBLOOM_BLOCK_BYTES);
    if (buf_len < needed) {
        return BBLOOM_ERR_CORRUPT_DATA;
    }

    bbloom_err_t err = bbloom_init_blocks(bf, nblocks, k_probes, seed, alloc);
    if (err != BBLOOM_OK) {
        return err;
    }

    const uint8_t *p = buf + BBLOOM_SERIAL_HEADER_BYTES;
    for (size_t b = 0u; b < nblocks; ++b) {
        for (size_t w = 0u; w < BBLOOM_BLOCK_WORDS; ++w) {
            bf->blocks[b].words[w] = bbloom_read_le64(p);
            p += 8u;
        }
    }
    return BBLOOM_OK;
}
/* --- End bbloom_ops.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BBLOOM_IMPLEMENTATION_INCLUDED */
#endif /* BBLOOM_IMPLEMENTATION */
