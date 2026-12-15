/*
 * single_header/bsort.h - Single-Header Pure C11 (+ POSIX pthreads) Boost.Sort Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -pthread):
 *     In ONE .c file before including this header:
 *       #define BSORT_IMPLEMENTATION
 *       #include "bsort.h"
 *     In all other files:
 *       #include "bsort.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -pthread):
 *       #define BSORT_HEADER_ONLY
 *       #include "bsort.h"
 */
#ifdef BSORT_HEADER_ONLY
#  ifndef BSORT_STATIC
#    define BSORT_STATIC
#  endif
#  ifndef BSORT_IMPLEMENTATION
#    define BSORT_IMPLEMENTATION
#  endif
#endif

#if defined(BSORT_IMPLEMENTATION) && !defined(_XOPEN_SOURCE)
#  define _XOPEN_SOURCE 700
#endif

/*
 * bsort.h - Pure C11 (+ POSIX pthreads) Port of Boost.Sort
 *
 * Zero-dependency ISO C11 implementation (sharing only the common
 * `booster_alloc_t` callback struct signature so `c/container` PMR arenas
 * plug directly into `c/sort` without cross-header dependencies):
 *   1. Comparator & Built-in Scalar Comparators:
 *      - `bsort_cmp_i32`, `bsort_cmp_u32`, `bsort_cmp_i64`, `bsort_cmp_u64`
 *      - `bsort_cmp_f32`, `bsort_cmp_f64` (strict total order up to NaN
 *        equivalence: `-inf < -1.0 < -0.0 < +0.0 < +1.0 < +inf < NaN`)
 *      - `bsort_cmp_cstr`, `bsort_is_sorted`
 *   2. Pattern-Defeating Quicksort (`pdqsort` - Orson Peters):
 *      - Generic zero-heap-allocation `bsort_pdqsort`
 *      - Typed branchless fast paths: `bsort_pdqsort_i32`, `bsort_pdqsort_u32`,
 *        `bsort_pdqsort_i64`, `bsort_pdqsort_u64`, `bsort_pdqsort_f32`,
 *        `bsort_pdqsort_f64`
 *   3. Hybrid MSB Radix + Comparison `spreadsort` (Steven Ross):
 *      - Integer: `bsort_spreadsort_u32`, `bsort_spreadsort_i32`,
 *        `bsort_spreadsort_u64`, `bsort_spreadsort_i64`,
 *        `bsort_spreadsort_by_u64`
 *      - Float: `bsort_spreadsort_f32`, `bsort_spreadsort_f64` (IEEE-754
 *        strict-aliasing-safe `memcpy` sign-magnitude bijection + NaN tail)
 *      - String: `bsort_spreadsort_cstr`, `bsort_spreadsort_by_str`
 *        (257-bucket American Flag radix with LCP skipping & `pdqsort` fallback)
 *   4. Adaptive Stable Sort & Multi-Threaded Parallel Sorts (F. J. Tapia):
 *      - `bsort_spinsort`: adaptive natural-run stable sort (N/2 scratch)
 *      - `bsort_block_indirect_sort`: multi-threaded `pdqsort` + low-memory
 *        parallel block-buffered rotation merge
 *      - `bsort_parallel_stable_sort`: multi-threaded `spinsort` + parallel
 *        exact co-ranked stable merge
 */

#ifndef BSORT_H_INCLUDED
#define BSORT_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BSORT_API
#  if defined(BSORT_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BSORT_API static __attribute__((unused))
#    else
#      define BSORT_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BSORT_SHARED_BUILD)
#      define BSORT_API __declspec(dllexport)
#    elif defined(BSORT_SHARED)
#      define BSORT_API __declspec(dllimport)
#    else
#      define BSORT_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BSORT_API __attribute__((visibility("default")))
#  else
#    define BSORT_API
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

typedef booster_alloc_t bsort_alloc_t;

BSORT_API bsort_alloc_t *bsort_default_alloc(void);

/* -------------------------------------------------------------------------
 * Error Codes
 * ------------------------------------------------------------------------- */
typedef enum bsort_err {
    BSORT_OK = 0,
    BSORT_ERR_INVALID_ARG,
    BSORT_ERR_OOM,
    BSORT_ERR_THREAD
} bsort_err_t;

BSORT_API const char *bsort_err_str(bsort_err_t err);

/* =========================================================================
 * 1. Comparator & Built-in Scalar Comparators
 * ========================================================================= */

/*
 * Generic comparator callback:
 *   `< 0` means `*a` precedes `*b`
 *   `== 0` means `*a` and `*b` are equivalent
 *   `> 0` means `*a` follows `*b`
 */
typedef int (*bsort_cmp_fn)(const void *a, const void *b, void *ctx);

BSORT_API int bsort_cmp_i32(const void *a, const void *b, void *ctx);
BSORT_API int bsort_cmp_u32(const void *a, const void *b, void *ctx);
BSORT_API int bsort_cmp_i64(const void *a, const void *b, void *ctx);
BSORT_API int bsort_cmp_u64(const void *a, const void *b, void *ctx);

/*
 * Total-order IEEE-754 floating-point comparators:
 * `-inf < -1.0 < -0.0 <= +0.0 < +1.0 < +inf < NaN`
 * (`-0.0` precedes `+0.0`, and all NaNs are placed deterministically at the end).
 */
BSORT_API int bsort_cmp_f32(const void *a, const void *b, void *ctx);
BSORT_API int bsort_cmp_f64(const void *a, const void *b, void *ctx);

/*
 * C-string comparator for arrays of `const char *` / `char *` pointers.
 * `NULL` pointers compare less than non-`NULL` strings.
 */
BSORT_API int bsort_cmp_cstr(const void *a, const void *b, void *ctx);

/*
 * Returns true iff `base[0 .. count)` is sorted in non-decreasing order
 * according to `cmp` (or `count <= 1` with valid arguments).
 */
BSORT_API bool bsort_is_sorted(
    const void  *base,
    size_t       count,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx);

/* =========================================================================
 * 2. Pattern-Defeating Quicksort (`pdqsort` - Orson Peters)
 * ========================================================================= */

/*
 * Generic zero-heap-allocation Pattern-Defeating Quicksort.
 * Worst-case O(N log N) time, O(log N) bounded stack frames, O(N) on
 * already-sorted, reverse-sorted, nearly-sorted, and few-unique-keys inputs.
 */
BSORT_API bsort_err_t bsort_pdqsort(
    void        *base,
    size_t       count,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx);

/* Specialized typed branchless BlockOffsets fast paths */
BSORT_API bsort_err_t bsort_pdqsort_i32(int32_t  *arr, size_t count);
BSORT_API bsort_err_t bsort_pdqsort_u32(uint32_t *arr, size_t count);
BSORT_API bsort_err_t bsort_pdqsort_i64(int64_t  *arr, size_t count);
BSORT_API bsort_err_t bsort_pdqsort_u64(uint64_t *arr, size_t count);
BSORT_API bsort_err_t bsort_pdqsort_f32(float    *arr, size_t count);
BSORT_API bsort_err_t bsort_pdqsort_f64(double   *arr, size_t count);

/* =========================================================================
 * 3. Hybrid Radix + Comparison `spreadsort` (Steven Ross)
 * ========================================================================= */

/* Integer Spreadsort (`alloc == NULL` uses `bsort_default_alloc()`) */
BSORT_API bsort_err_t bsort_spreadsort_u32(
    uint32_t      *arr,
    size_t         count,
    bsort_alloc_t *alloc);

BSORT_API bsort_err_t bsort_spreadsort_i32(
    int32_t       *arr,
    size_t         count,
    bsort_alloc_t *alloc);

BSORT_API bsort_err_t bsort_spreadsort_u64(
    uint64_t      *arr,
    size_t         count,
    bsort_alloc_t *alloc);

BSORT_API bsort_err_t bsort_spreadsort_i64(
    int64_t       *arr,
    size_t         count,
    bsort_alloc_t *alloc);

/* Generic struct key-projection Integer Spreadsort */
typedef uint64_t (*bsort_u64_key_fn)(const void *elem, void *ctx);

BSORT_API bsort_err_t bsort_spreadsort_by_u64(
    void            *base,
    size_t           count,
    size_t           elem_size,
    bsort_u64_key_fn key_fn,
    void            *ctx,
    bsort_cmp_fn     tie_cmp, /* optional: NULL if key_fn alone orders items */
    void            *tie_ctx,
    bsort_alloc_t   *alloc);

/*
 * Float Spreadsort using strict-aliasing-safe IEEE-754 sign-magnitude
 * bijection (`-inf < -1.0 < -0.0 <= +0.0 < +1.0 < +inf < NaN`).
 */
BSORT_API bsort_err_t bsort_spreadsort_f32(
    float         *arr,
    size_t         count,
    bsort_alloc_t *alloc);

BSORT_API bsort_err_t bsort_spreadsort_f64(
    double        *arr,
    size_t         count,
    bsort_alloc_t *alloc);

/*
 * String Spreadsort (257-bucket MSB American Flag radix with LCP skipping
 * and comparison `pdqsort` fallback).
 */
BSORT_API bsort_err_t bsort_spreadsort_cstr(
    const char   **arr,
    size_t         count,
    bsort_alloc_t *alloc);

typedef struct bsort_str_view {
    const char *data;
    size_t      len;
} bsort_str_view_t;

typedef bsort_str_view_t (*bsort_str_key_fn)(const void *elem, void *ctx);

BSORT_API bsort_err_t bsort_spreadsort_by_str(
    void            *base,
    size_t           count,
    size_t           elem_size,
    bsort_str_key_fn key_fn,
    void            *ctx,
    bsort_cmp_fn     tie_cmp, /* optional: NULL if string key alone orders */
    void            *tie_ctx,
    bsort_alloc_t   *alloc);

/* =========================================================================
 * 4. Adaptive Stable Sort (`spinsort`) & Multi-Threaded Parallel Sorts
 * ========================================================================= */

/*
 * Adaptive stable merge sort detecting existing ascending and strictly
 * descending runs (O(N) on nearly-sorted inputs, floor(N/2) auxiliary buffer).
 */
BSORT_API bsort_err_t bsort_spinsort(
    void          *base,
    size_t         count,
    size_t         elem_size,
    bsort_cmp_fn   cmp,
    void          *ctx,
    bsort_alloc_t *alloc);

/*
 * Multi-threaded unstable sort (`num_threads == 0` auto-detects hardware
 * threads or defaults to 4): parallel chunk `pdqsort` + low-memory parallel
 * block-buffered rotation merge.
 */
BSORT_API bsort_err_t bsort_block_indirect_sort(
    void          *base,
    size_t         count,
    size_t         elem_size,
    bsort_cmp_fn   cmp,
    void          *ctx,
    size_t         num_threads,
    bsort_alloc_t *alloc);

/*
 * Multi-threaded stable sort (`num_threads == 0` auto-detects hardware
 * threads or defaults to 4): parallel chunk `spinsort` + parallel exact
 * co-ranked stable merge.
 */
BSORT_API bsort_err_t bsort_parallel_stable_sort(
    void          *base,
    size_t         count,
    size_t         elem_size,
    bsort_cmp_fn   cmp,
    void          *ctx,
    size_t         num_threads,
    bsort_alloc_t *alloc);

#ifdef __cplusplus
}
#endif

#endif /* BSORT_H_INCLUDED */

#ifdef BSORT_IMPLEMENTATION
#ifndef BSORT_IMPLEMENTATION_INCLUDED
#define BSORT_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BSORT_AMALGAMATED 1

/* --- Begin bsort_internal.h --- */
/*
 * bsort_internal.h - Internal helpers, strict-aliasing swaps, and IEEE-754 bijection
 */

#ifndef BSORT_INTERNAL_H_INCLUDED
#define BSORT_INTERNAL_H_INCLUDED

#ifndef _XOPEN_SOURCE
#  define _XOPEN_SOURCE 700
#endif

#include <limits.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#if defined(__unix__) || defined(__APPLE__)
#  include <unistd.h>
#endif

#ifndef BSORT_INTERNAL
#  if defined(BSORT_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BSORT_INTERNAL static __attribute__((unused))
#    else
#      define BSORT_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BSORT_INTERNAL extern __attribute__((visibility("hidden")))
#  else
#    define BSORT_INTERNAL extern
#  endif
#endif

#define BSORT_PRIV_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)
#define BSORT_PRIV_SWAP_CHUNK    64u

static inline bsort_alloc_t *bsort_priv_resolve_alloc(bsort_alloc_t *alloc) {
    return alloc ? alloc : bsort_default_alloc();
}

static inline bool bsort_priv_mul_overflow(size_t a, size_t b, size_t *out) {
    if (a != 0u && b > SIZE_MAX / a) {
        return true;
    }
    *out = a * b;
    return false;
}

static inline void *bsort_priv_alloc(bsort_alloc_t *alloc, size_t bytes) {
    size_t req = (bytes == 0u) ? 1u : bytes;
    return alloc->alloc_fn(req, BSORT_PRIV_DEFAULT_ALIGN, alloc->ctx);
}

static inline void bsort_priv_free(bsort_alloc_t *alloc, void *ptr, size_t bytes) {
    size_t req;
    if (!ptr) {
        return;
    }
    req = (bytes == 0u) ? 1u : bytes;
    alloc->free_fn(ptr, req, BSORT_PRIV_DEFAULT_ALIGN, alloc->ctx);
}

/* -------------------------------------------------------------------------
 * Zero-Heap Strict-Aliasing-Safe Byte Swap & Reverse Helpers
 * ------------------------------------------------------------------------- */
static inline void bsort_priv_swap_bytes(
    uint8_t *pa,
    uint8_t *pb,
    size_t   elem_size)
{
    uint8_t tmp[BSORT_PRIV_SWAP_CHUNK];
    size_t  rem;
    if (pa == pb) {
        return;
    }
    if (elem_size == 4u) {
        uint32_t va;
        uint32_t vb;
        memcpy(&va, pa, 4u);
        memcpy(&vb, pb, 4u);
        memcpy(pa, &vb, 4u);
        memcpy(pb, &va, 4u);
        return;
    }
    if (elem_size == 8u) {
        uint64_t va;
        uint64_t vb;
        memcpy(&va, pa, 8u);
        memcpy(&vb, pb, 8u);
        memcpy(pa, &vb, 8u);
        memcpy(pb, &va, 8u);
        return;
    }
    if (elem_size <= BSORT_PRIV_SWAP_CHUNK) {
        memcpy(tmp, pa, elem_size);
        memcpy(pa, pb, elem_size);
        memcpy(pb, tmp, elem_size);
        return;
    }
    rem = elem_size;
    while (rem > 0u) {
        size_t chunk = (rem > BSORT_PRIV_SWAP_CHUNK) ? BSORT_PRIV_SWAP_CHUNK : rem;
        memcpy(tmp, pa, chunk);
        memcpy(pa, pb, chunk);
        memcpy(pb, tmp, chunk);
        pa  += chunk;
        pb  += chunk;
        rem -= chunk;
    }
}

static inline void bsort_priv_reverse_range(
    uint8_t *base,
    size_t   lo,
    size_t   hi,
    size_t   elem_size)
{
    if (hi <= lo + 1u) {
        return;
    }
    hi--;
    while (lo < hi) {
        bsort_priv_swap_bytes(
            base + lo * elem_size,
            base + hi * elem_size,
            elem_size);
        lo++;
        hi--;
    }
}

static inline void bsort_priv_rotate_range(
    uint8_t *base,
    size_t   lo,
    size_t   mid,
    size_t   hi,
    size_t   elem_size)
{
    if (lo >= mid || mid >= hi) {
        return;
    }
    bsort_priv_reverse_range(base, lo, mid, elem_size);
    bsort_priv_reverse_range(base, mid, hi, elem_size);
    bsort_priv_reverse_range(base, lo, hi, elem_size);
}

/* -------------------------------------------------------------------------
 * Integer Floor-Log2 Helpers
 * ------------------------------------------------------------------------- */
static inline unsigned int bsort_priv_ilog2_u64(uint64_t val) {
    unsigned int bits = 0u;
    if (val == 0u) {
        return 0u;
    }
#if defined(__GNUC__) || defined(__clang__)
    bits = (unsigned int)(63 - __builtin_clzll((unsigned long long)val));
#else
    while (val > 1u) {
        val >>= 1u;
        bits++;
    }
#endif
    return bits;
}

static inline unsigned int bsort_priv_ilog2_size(size_t val) {
    return bsort_priv_ilog2_u64((uint64_t)val);
}

/* -------------------------------------------------------------------------
 * IEEE-754 Order-Preserving Sign-Magnitude Bijection (`memcpy`-safe)
 *
 * Maps every `float` / `double` to an unsigned key such that:
 *   `-inf < -1.0 < -subnormal < -0.0 < +0.0 < +subnormal < +1.0 < +inf < NaN`
 * All NaNs (positive/negative, quiet/signaling) map to `UINT32_MAX` /
 * `UINT64_MAX`, so NaNs compare equivalent and strictly greater than `+inf`.
 * ------------------------------------------------------------------------- */
static inline bool bsort_priv_f32_bits_is_nan(uint32_t bits) {
    return (bits & 0x7FFFFFFFu) > 0x7F800000u;
}

static inline bool bsort_priv_f64_bits_is_nan(uint64_t bits) {
    return (bits & 0x7FFFFFFFFFFFFFFFull) > 0x7FF0000000000000ull;
}

static inline bool bsort_priv_f32_is_nan(float val) {
    uint32_t bits;
    memcpy(&bits, &val, sizeof(bits));
    return bsort_priv_f32_bits_is_nan(bits);
}

static inline bool bsort_priv_f64_is_nan(double val) {
    uint64_t bits;
    memcpy(&bits, &val, sizeof(bits));
    return bsort_priv_f64_bits_is_nan(bits);
}

static inline uint32_t bsort_priv_f32_non_nan_key(float val) {
    uint32_t bits;
    memcpy(&bits, &val, sizeof(bits));
    return ((bits >> 31u) != 0u) ? (~bits) : (bits ^ 0x80000000u);
}

static inline uint64_t bsort_priv_f64_non_nan_key(double val) {
    uint64_t bits;
    memcpy(&bits, &val, sizeof(bits));
    return ((bits >> 63u) != 0u) ? (~bits) : (bits ^ 0x8000000000000000ull);
}

static inline uint32_t bsort_priv_f32_total_key(float val) {
    uint32_t bits;
    memcpy(&bits, &val, sizeof(bits));
    if (bsort_priv_f32_bits_is_nan(bits)) {
        return 0xFFFFFFFFu;
    }
    return ((bits >> 31u) != 0u) ? (~bits) : (bits ^ 0x80000000u);
}

static inline uint64_t bsort_priv_f64_total_key(double val) {
    uint64_t bits;
    memcpy(&bits, &val, sizeof(bits));
    if (bsort_priv_f64_bits_is_nan(bits)) {
        return 0xFFFFFFFFFFFFFFFFull;
    }
    return ((bits >> 63u) != 0u) ? (~bits) : (bits ^ 0x8000000000000000ull);
}

#endif /* BSORT_INTERNAL_H_INCLUDED */
/* --- End bsort_internal.h --- */

/* --- Begin bsort_common.c --- */
/*
 * bsort_common.c - Default allocator, error strings, built-in comparators, and is_sorted
 */


/* -------------------------------------------------------------------------
 * Default Allocator (`malloc` / `free`)
 * ------------------------------------------------------------------------- */
static void *bsort_priv_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)align;
    (void)ctx;
    return malloc(bytes == 0u ? 1u : bytes);
}

static void bsort_priv_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)align;
    (void)ctx;
    free(ptr);
}

static bsort_alloc_t bsort_priv_default_allocator = {
    bsort_priv_default_alloc_fn,
    bsort_priv_default_free_fn,
    NULL
};

BSORT_API bsort_alloc_t *bsort_default_alloc(void) {
    return &bsort_priv_default_allocator;
}

/* -------------------------------------------------------------------------
 * Error Strings
 * ------------------------------------------------------------------------- */
BSORT_API const char *bsort_err_str(bsort_err_t err) {
    switch (err) {
    case BSORT_OK:              return "ok";
    case BSORT_ERR_INVALID_ARG: return "invalid argument";
    case BSORT_ERR_OOM:         return "out of memory";
    case BSORT_ERR_THREAD:      return "thread creation or synchronization error";
    default:                    return "unknown bsort error";
    }
}

/* -------------------------------------------------------------------------
 * Built-in Scalar & C-String Comparators
 * ------------------------------------------------------------------------- */
BSORT_API int bsort_cmp_i32(const void *a, const void *b, void *ctx) {
    int32_t va;
    int32_t vb;
    (void)ctx;
    memcpy(&va, a, sizeof(va));
    memcpy(&vb, b, sizeof(vb));
    return (va > vb) - (va < vb);
}

BSORT_API int bsort_cmp_u32(const void *a, const void *b, void *ctx) {
    uint32_t va;
    uint32_t vb;
    (void)ctx;
    memcpy(&va, a, sizeof(va));
    memcpy(&vb, b, sizeof(vb));
    return (va > vb) - (va < vb);
}

BSORT_API int bsort_cmp_i64(const void *a, const void *b, void *ctx) {
    int64_t va;
    int64_t vb;
    (void)ctx;
    memcpy(&va, a, sizeof(va));
    memcpy(&vb, b, sizeof(vb));
    return (va > vb) - (va < vb);
}

BSORT_API int bsort_cmp_u64(const void *a, const void *b, void *ctx) {
    uint64_t va;
    uint64_t vb;
    (void)ctx;
    memcpy(&va, a, sizeof(va));
    memcpy(&vb, b, sizeof(vb));
    return (va > vb) - (va < vb);
}

BSORT_API int bsort_cmp_f32(const void *a, const void *b, void *ctx) {
    float    fa;
    float    fb;
    uint32_t ka;
    uint32_t kb;
    (void)ctx;
    memcpy(&fa, a, sizeof(fa));
    memcpy(&fb, b, sizeof(fb));
    ka = bsort_priv_f32_total_key(fa);
    kb = bsort_priv_f32_total_key(fb);
    return (ka > kb) - (ka < kb);
}

BSORT_API int bsort_cmp_f64(const void *a, const void *b, void *ctx) {
    double   fa;
    double   fb;
    uint64_t ka;
    uint64_t kb;
    (void)ctx;
    memcpy(&fa, a, sizeof(fa));
    memcpy(&fb, b, sizeof(fb));
    ka = bsort_priv_f64_total_key(fa);
    kb = bsort_priv_f64_total_key(fb);
    return (ka > kb) - (ka < kb);
}

BSORT_API int bsort_cmp_cstr(const void *a, const void *b, void *ctx) {
    const char *sa;
    const char *sb;
    int         rc;
    (void)ctx;
    memcpy(&sa, a, sizeof(sa));
    memcpy(&sb, b, sizeof(sb));
    if (sa == sb) {
        return 0;
    }
    if (!sa) {
        return -1;
    }
    if (!sb) {
        return 1;
    }
    rc = strcmp(sa, sb);
    return (rc > 0) - (rc < 0);
}

/* -------------------------------------------------------------------------
 * Sortedness Check (`bsort_is_sorted`)
 * ------------------------------------------------------------------------- */
BSORT_API bool bsort_is_sorted(
    const void  *base,
    size_t       count,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx)
{
    const uint8_t *bytes;
    size_t         i;
    if (elem_size == 0u || !cmp) {
        return false;
    }
    if (count <= 1u) {
        return (count == 0u) || (base != NULL);
    }
    if (!base) {
        return false;
    }
    bytes = (const uint8_t *)base;
    for (i = 1u; i < count; ++i) {
        if (cmp(bytes + i * elem_size, bytes + (i - 1u) * elem_size, ctx) < 0) {
            return false;
        }
    }
    return true;
}
/* --- End bsort_common.c --- */

/* --- Begin bsort_pdqsort.c --- */
/*
 * bsort_pdqsort.c - Pattern-Defeating Quicksort (Orson Peters / Boost.Sort)
 *
 * Implements:
 *   - Generic zero-heap-allocation `bsort_pdqsort`
 *   - Typed branchless BlockOffsets fast paths:
 *     `bsort_pdqsort_i32`, `bsort_pdqsort_u32`, `bsort_pdqsort_i64`,
 *     `bsort_pdqsort_u64`, `bsort_pdqsort_f32`, `bsort_pdqsort_f64`
 */


#define BSORT_PRIV_PDQ_INSERT_LIMIT   24u
#define BSORT_PRIV_PDQ_NINTHER_LIMIT  128u
#define BSORT_PRIV_PDQ_PARTIAL_MOVES  8u
#define BSORT_PRIV_PDQ_BLOCK_SIZE     64u
#define BSORT_PRIV_PDQ_MAX_STACK      64u

typedef struct bsort_priv_pdq_frame {
    size_t       lo;
    size_t       hi;
    unsigned int bad_allowed;
    bool         leftmost;
} bsort_priv_pdq_frame_t;

/* =========================================================================
 * 1. Generic Zero-Heap-Allocation `bsort_pdqsort`
 * ========================================================================= */

static void bsort_priv_pdq_insertion_sort(
    uint8_t     *base,
    size_t       lo,
    size_t       hi,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx)
{
    size_t i;
    if (hi <= lo + 1u) {
        return;
    }
    if (elem_size <= BSORT_PRIV_SWAP_CHUNK) {
        uint8_t tmp[BSORT_PRIV_SWAP_CHUNK];
        for (i = lo + 1u; i < hi; ++i) {
            size_t j = i;
            if (cmp(base + i * elem_size, base + (i - 1u) * elem_size, ctx) >= 0) {
                continue;
            }
            memcpy(tmp, base + i * elem_size, elem_size);
            do {
                memcpy(base + j * elem_size, base + (j - 1u) * elem_size, elem_size);
                j--;
            } while (j > lo && cmp(tmp, base + (j - 1u) * elem_size, ctx) < 0);
            memcpy(base + j * elem_size, tmp, elem_size);
        }
    } else {
        for (i = lo + 1u; i < hi; ++i) {
            size_t j = i;
            while (j > lo && cmp(base + j * elem_size, base + (j - 1u) * elem_size, ctx) < 0) {
                bsort_priv_swap_bytes(
                    base + j * elem_size,
                    base + (j - 1u) * elem_size,
                    elem_size);
                j--;
            }
        }
    }
}

static bool bsort_priv_pdq_partial_insertion_sort(
    uint8_t     *base,
    size_t       lo,
    size_t       hi,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx)
{
    size_t moves = 0u;
    size_t i;
    if (hi <= lo + 1u) {
        return true;
    }
    if (elem_size <= BSORT_PRIV_SWAP_CHUNK) {
        uint8_t tmp[BSORT_PRIV_SWAP_CHUNK];
        for (i = lo + 1u; i < hi; ++i) {
            size_t j = i;
            if (cmp(base + i * elem_size, base + (i - 1u) * elem_size, ctx) >= 0) {
                continue;
            }
            if (moves >= BSORT_PRIV_PDQ_PARTIAL_MOVES) {
                return false;
            }
            memcpy(tmp, base + i * elem_size, elem_size);
            do {
                memcpy(base + j * elem_size, base + (j - 1u) * elem_size, elem_size);
                j--;
                moves++;
            } while (j > lo && cmp(tmp, base + (j - 1u) * elem_size, ctx) < 0);
            memcpy(base + j * elem_size, tmp, elem_size);
            if (moves > BSORT_PRIV_PDQ_PARTIAL_MOVES) {
                return false;
            }
        }
    } else {
        for (i = lo + 1u; i < hi; ++i) {
            size_t j = i;
            if (cmp(base + i * elem_size, base + (i - 1u) * elem_size, ctx) >= 0) {
                continue;
            }
            while (j > lo && cmp(base + j * elem_size, base + (j - 1u) * elem_size, ctx) < 0) {
                bsort_priv_swap_bytes(
                    base + j * elem_size,
                    base + (j - 1u) * elem_size,
                    elem_size);
                j--;
                moves++;
                if (moves > BSORT_PRIV_PDQ_PARTIAL_MOVES) {
                    return false;
                }
            }
        }
    }
    return true;
}

static void bsort_priv_pdq_sift_down(
    uint8_t     *sub,
    size_t       root,
    size_t       heap_len,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx)
{
    for (;;) {
        size_t child = 2u * root + 1u;
        if (child >= heap_len) {
            break;
        }
        if (child + 1u < heap_len &&
            cmp(sub + child * elem_size, sub + (child + 1u) * elem_size, ctx) < 0)
        {
            child++;
        }
        if (cmp(sub + root * elem_size, sub + child * elem_size, ctx) >= 0) {
            break;
        }
        bsort_priv_swap_bytes(sub + root * elem_size, sub + child * elem_size, elem_size);
        root = child;
    }
}

static void bsort_priv_pdq_heapsort(
    uint8_t     *sub,
    size_t       len,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx)
{
    size_t i;
    if (len <= 1u) {
        return;
    }
    for (i = len / 2u; i > 0u; --i) {
        bsort_priv_pdq_sift_down(sub, i - 1u, len, elem_size, cmp, ctx);
    }
    for (i = len - 1u; i > 0u; --i) {
        bsort_priv_swap_bytes(sub, sub + i * elem_size, elem_size);
        bsort_priv_pdq_sift_down(sub, 0u, i, elem_size, cmp, ctx);
    }
}

static inline void bsort_priv_pdq_sort2(
    uint8_t     *a,
    uint8_t     *b,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx)
{
    if (cmp(b, a, ctx) < 0) {
        bsort_priv_swap_bytes(a, b, elem_size);
    }
}

static inline void bsort_priv_pdq_sort3(
    uint8_t     *a,
    uint8_t     *b,
    uint8_t     *c,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx)
{
    bsort_priv_pdq_sort2(a, b, elem_size, cmp, ctx);
    bsort_priv_pdq_sort2(b, c, elem_size, cmp, ctx);
    bsort_priv_pdq_sort2(a, b, elem_size, cmp, ctx);
}

static void bsort_priv_pdq_break_patterns(
    uint8_t *base,
    size_t   lo,
    size_t   hi,
    size_t   elem_size)
{
    size_t len = hi - lo;
    if (len >= 8u) {
        uint64_t rng = (uint64_t)len;
        size_t   modulus;
        size_t   pos;
        unsigned int sh = bsort_priv_ilog2_size(len) + 1u;
        modulus = (sh >= (sizeof(size_t) * 8u)) ? SIZE_MAX : ((size_t)1u << sh);
        pos = lo + (len / 4u) * 2u;
        for (size_t k = 0u; k < 3u; ++k) {
            size_t other;
            rng ^= rng << 13u;
            rng ^= rng >> 7u;
            rng ^= rng << 17u;
            other = (size_t)(rng & (uint64_t)(modulus - 1u));
            if (other >= len) {
                other -= len;
            }
            bsort_priv_swap_bytes(
                base + (pos - 1u + k) * elem_size,
                base + (lo + other) * elem_size,
                elem_size);
        }
    }
}

static size_t bsort_priv_pdq_partition_right(
    uint8_t     *base,
    size_t       lo,
    size_t       hi,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx,
    bool        *out_already_partitioned)
{
    uint8_t *piv   = base + lo * elem_size;
    size_t   first = lo + 1u;
    size_t   last  = hi;
    size_t   pivot_pos;

    while (first < hi && cmp(base + first * elem_size, piv, ctx) < 0) {
        first++;
    }
    while (first < last && cmp(base + (last - 1u) * elem_size, piv, ctx) >= 0) {
        last--;
    }
    *out_already_partitioned = (first >= last);

    while (first < last) {
        bsort_priv_swap_bytes(
            base + first * elem_size,
            base + (last - 1u) * elem_size,
            elem_size);
        first++;
        last--;
        while (first < last && cmp(base + first * elem_size, piv, ctx) < 0) {
            first++;
        }
        while (first < last && cmp(base + (last - 1u) * elem_size, piv, ctx) >= 0) {
            last--;
        }
    }

    pivot_pos = first - 1u;
    bsort_priv_swap_bytes(piv, base + pivot_pos * elem_size, elem_size);
    return pivot_pos;
}

static size_t bsort_priv_pdq_partition_left(
    uint8_t     *base,
    size_t       lo,
    size_t       hi,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx)
{
    uint8_t *piv   = base + lo * elem_size;
    size_t   first = lo + 1u;
    size_t   last  = hi - 1u;
    size_t   pivot_pos;

    for (;;) {
        while (first <= last && cmp(piv, base + first * elem_size, ctx) >= 0) {
            first++;
        }
        while (first <= last && cmp(piv, base + last * elem_size, ctx) < 0) {
            last--;
        }
        if (first >= last) {
            break;
        }
        bsort_priv_swap_bytes(
            base + first * elem_size,
            base + last * elem_size,
            elem_size);
        first++;
        last--;
    }

    pivot_pos = first - 1u;
    bsort_priv_swap_bytes(piv, base + pivot_pos * elem_size, elem_size);
    return pivot_pos;
}

BSORT_API bsort_err_t bsort_pdqsort(
    void        *base,
    size_t       count,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx)
{
    bsort_priv_pdq_frame_t stack[BSORT_PRIV_PDQ_MAX_STACK];
    size_t                 sp = 0u;
    uint8_t               *bytes;
    size_t                 lo;
    size_t                 hi;
    unsigned int           bad_allowed;
    bool                   leftmost;

    if (elem_size == 0u || !cmp) {
        return BSORT_ERR_INVALID_ARG;
    }
    if (count == 0u) {
        return BSORT_OK;
    }
    if (!base) {
        return BSORT_ERR_INVALID_ARG;
    }
    if (count == 1u) {
        return BSORT_OK;
    }

    bytes       = (uint8_t *)base;
    lo          = 0u;
    hi          = count;
    bad_allowed = bsort_priv_ilog2_size(count) + 1u;
    leftmost    = true;

    for (;;) {
        for (;;) {
            size_t len = hi - lo;
            size_t s2  = len / 2u;
            size_t pivot_pos;
            size_t l_size;
            size_t r_size;
            bool   already_partitioned;
            bool   highly_unbalanced;

            if (len < BSORT_PRIV_PDQ_INSERT_LIMIT) {
                bsort_priv_pdq_insertion_sort(bytes, lo, hi, elem_size, cmp, ctx);
                break;
            }

            if (len > BSORT_PRIV_PDQ_NINTHER_LIMIT) {
                bsort_priv_pdq_sort3(
                    bytes + lo * elem_size,
                    bytes + (lo + s2) * elem_size,
                    bytes + (hi - 1u) * elem_size,
                    elem_size, cmp, ctx);
                bsort_priv_pdq_sort3(
                    bytes + (lo + 1u) * elem_size,
                    bytes + (lo + s2 - 1u) * elem_size,
                    bytes + (hi - 2u) * elem_size,
                    elem_size, cmp, ctx);
                bsort_priv_pdq_sort3(
                    bytes + (lo + 2u) * elem_size,
                    bytes + (lo + s2 + 1u) * elem_size,
                    bytes + (hi - 3u) * elem_size,
                    elem_size, cmp, ctx);
                bsort_priv_pdq_sort3(
                    bytes + (lo + s2 - 1u) * elem_size,
                    bytes + (lo + s2) * elem_size,
                    bytes + (lo + s2 + 1u) * elem_size,
                    elem_size, cmp, ctx);
                bsort_priv_swap_bytes(
                    bytes + lo * elem_size,
                    bytes + (lo + s2) * elem_size,
                    elem_size);
            } else {
                bsort_priv_pdq_sort3(
                    bytes + (lo + s2) * elem_size,
                    bytes + lo * elem_size,
                    bytes + (hi - 1u) * elem_size,
                    elem_size, cmp, ctx);
            }

            /* Equal-key fast path (`partition_left`) */
            if (!leftmost &&
                cmp(bytes + (lo - 1u) * elem_size, bytes + lo * elem_size, ctx) >= 0)
            {
                pivot_pos = bsort_priv_pdq_partition_left(bytes, lo, hi, elem_size, cmp, ctx);
                lo = pivot_pos + 1u;
                continue;
            }

            pivot_pos = bsort_priv_pdq_partition_right(
                bytes, lo, hi, elem_size, cmp, ctx, &already_partitioned);

            l_size = pivot_pos - lo;
            r_size = hi - (pivot_pos + 1u);
            highly_unbalanced = (l_size < len / 8u) || (r_size < len / 8u);

            if (highly_unbalanced) {
                if (bad_allowed <= 1u) {
                    bsort_priv_pdq_heapsort(bytes + lo * elem_size, len, elem_size, cmp, ctx);
                    break;
                }
                bad_allowed--;
                if (l_size >= BSORT_PRIV_PDQ_INSERT_LIMIT) {
                    bsort_priv_pdq_break_patterns(bytes, lo, pivot_pos, elem_size);
                }
                if (r_size >= BSORT_PRIV_PDQ_INSERT_LIMIT) {
                    bsort_priv_pdq_break_patterns(bytes, pivot_pos + 1u, hi, elem_size);
                }
            } else if (already_partitioned) {
                bool l_done = bsort_priv_pdq_partial_insertion_sort(
                    bytes, lo, pivot_pos, elem_size, cmp, ctx);
                bool r_done = bsort_priv_pdq_partial_insertion_sort(
                    bytes, pivot_pos + 1u, hi, elem_size, cmp, ctx);
                if (l_done && r_done) {
                    break;
                }
                if (l_done) {
                    lo       = pivot_pos + 1u;
                    leftmost = false;
                    continue;
                }
                if (r_done) {
                    hi = pivot_pos;
                    continue;
                }
            }

            /* Push larger partition onto explicit stack; tail-loop on smaller */
            if (l_size < r_size) {
                if (r_size > 1u && sp < BSORT_PRIV_PDQ_MAX_STACK) {
                    stack[sp].lo          = pivot_pos + 1u;
                    stack[sp].hi          = hi;
                    stack[sp].bad_allowed = bad_allowed;
                    stack[sp].leftmost    = false;
                    sp++;
                }
                hi = pivot_pos;
            } else {
                if (l_size > 1u && sp < BSORT_PRIV_PDQ_MAX_STACK) {
                    stack[sp].lo          = lo;
                    stack[sp].hi          = pivot_pos;
                    stack[sp].bad_allowed = bad_allowed;
                    stack[sp].leftmost    = leftmost;
                    sp++;
                }
                lo       = pivot_pos + 1u;
                leftmost = false;
            }
        }

        if (sp == 0u) {
            break;
        }
        sp--;
        lo          = stack[sp].lo;
        hi          = stack[sp].hi;
        bad_allowed = stack[sp].bad_allowed;
        leftmost    = stack[sp].leftmost;
    }

    return BSORT_OK;
}

/* =========================================================================
 * 2. Specialized Typed Branchless `pdqsort` Fast Paths
 * ========================================================================= */

#define BSORT_PRIV_SCALAR_LT(a, b) ((a) < (b))
#define BSORT_PRIV_F32_LT(a, b)    (bsort_priv_f32_total_key(a) < bsort_priv_f32_total_key(b))
#define BSORT_PRIV_F64_LT(a, b)    (bsort_priv_f64_total_key(a) < bsort_priv_f64_total_key(b))

#define BSORT_PRIV_DEFINE_TYPED_PDQSORT(SUFFIX, TYPE, LT_EXPR)                         \
static void bsort_priv_tpdq_insert_##SUFFIX(TYPE *arr, size_t lo, size_t hi) {         \
    for (size_t i = lo + 1u; i < hi; ++i) {                                            \
        TYPE   val = arr[i];                                                           \
        size_t j   = i;                                                                \
        if (!LT_EXPR(val, arr[i - 1u])) {                                              \
            continue;                                                                  \
        }                                                                              \
        do {                                                                           \
            arr[j] = arr[j - 1u];                                                      \
            j--;                                                                       \
        } while (j > lo && LT_EXPR(val, arr[j - 1u]));                                 \
        arr[j] = val;                                                                  \
    }                                                                                  \
}                                                                                      \
                                                                                       \
static bool bsort_priv_tpdq_partial_insert_##SUFFIX(TYPE *arr, size_t lo, size_t hi) { \
    size_t moves = 0u;                                                                 \
    for (size_t i = lo + 1u; i < hi; ++i) {                                            \
        TYPE   val = arr[i];                                                           \
        size_t j   = i;                                                                \
        if (!LT_EXPR(val, arr[i - 1u])) {                                              \
            continue;                                                                  \
        }                                                                              \
        if (moves >= BSORT_PRIV_PDQ_PARTIAL_MOVES) {                                   \
            return false;                                                              \
        }                                                                              \
        do {                                                                           \
            arr[j] = arr[j - 1u];                                                      \
            j--;                                                                       \
            moves++;                                                                   \
        } while (j > lo && LT_EXPR(val, arr[j - 1u]));                                 \
        arr[j] = val;                                                                  \
        if (moves > BSORT_PRIV_PDQ_PARTIAL_MOVES) {                                    \
            return false;                                                              \
        }                                                                              \
    }                                                                                  \
    return true;                                                                       \
}                                                                                      \
                                                                                       \
static void bsort_priv_tpdq_sift_down_##SUFFIX(TYPE *sub, size_t root, size_t len) {   \
    TYPE val = sub[root];                                                              \
    for (;;) {                                                                         \
        size_t child = 2u * root + 1u;                                                 \
        if (child >= len) {                                                            \
            break;                                                                     \
        }                                                                              \
        if (child + 1u < len && LT_EXPR(sub[child], sub[child + 1u])) {                \
            child++;                                                                   \
        }                                                                              \
        if (!LT_EXPR(val, sub[child])) {                                               \
            break;                                                                     \
        }                                                                              \
        sub[root] = sub[child];                                                        \
        root      = child;                                                             \
    }                                                                                  \
    sub[root] = val;                                                                   \
}                                                                                      \
                                                                                       \
static void bsort_priv_tpdq_heapsort_##SUFFIX(TYPE *sub, size_t len) {                 \
    if (len <= 1u) {                                                                   \
        return;                                                                        \
    }                                                                                  \
    for (size_t i = len / 2u; i > 0u; --i) {                                           \
        bsort_priv_tpdq_sift_down_##SUFFIX(sub, i - 1u, len);                          \
    }                                                                                  \
    for (size_t i = len - 1u; i > 0u; --i) {                                           \
        TYPE sw = sub[0];                                                              \
        sub[0]  = sub[i];                                                              \
        sub[i]  = sw;                                                                  \
        bsort_priv_tpdq_sift_down_##SUFFIX(sub, 0u, i);                                \
    }                                                                                  \
}                                                                                      \
                                                                                       \
static inline void bsort_priv_tpdq_sort2_##SUFFIX(TYPE *a, TYPE *b) {                  \
    if (LT_EXPR(*b, *a)) {                                                             \
        TYPE sw = *a;                                                                  \
        *a      = *b;                                                                  \
        *b      = sw;                                                                  \
    }                                                                                  \
}                                                                                      \
                                                                                       \
static inline void bsort_priv_tpdq_sort3_##SUFFIX(TYPE *a, TYPE *b, TYPE *c) {         \
    bsort_priv_tpdq_sort2_##SUFFIX(a, b);                                              \
    bsort_priv_tpdq_sort2_##SUFFIX(b, c);                                              \
    bsort_priv_tpdq_sort2_##SUFFIX(a, b);                                              \
}                                                                                      \
                                                                                       \
static void bsort_priv_tpdq_break_patterns_##SUFFIX(TYPE *arr, size_t lo, size_t hi) { \
    size_t len = hi - lo;                                                              \
    if (len >= 8u) {                                                                   \
        uint64_t     rng  = (uint64_t)len;                                             \
        unsigned int sh   = bsort_priv_ilog2_size(len) + 1u;                           \
        size_t       modu = (sh >= (sizeof(size_t) * 8u))                              \
                          ? SIZE_MAX : ((size_t)1u << sh);                             \
        size_t       pos  = lo + (len / 4u) * 2u;                                      \
        for (size_t k = 0u; k < 3u; ++k) {                                             \
            size_t other;                                                              \
            TYPE   sw;                                                                 \
            rng  ^= rng << 13u;                                                        \
            rng  ^= rng >> 7u;                                                         \
            rng  ^= rng << 17u;                                                        \
            other = (size_t)(rng & (uint64_t)(modu - 1u));                             \
            if (other >= len) {                                                        \
                other -= len;                                                          \
            }                                                                          \
            sw                  = arr[pos - 1u + k];                                   \
            arr[pos - 1u + k]   = arr[lo + other];                                     \
            arr[lo + other]     = sw;                                                  \
        }                                                                              \
    }                                                                                  \
}                                                                                      \
                                                                                       \
static size_t bsort_priv_tpdq_part_right_##SUFFIX(                                     \
    TYPE  *arr,                                                                        \
    size_t lo,                                                                         \
    size_t hi,                                                                         \
    bool  *out_already_partitioned)                                                    \
{                                                                                      \
    TYPE   piv   = arr[lo];                                                            \
    size_t first = lo + 1u;                                                            \
    size_t last  = hi;                                                                 \
    size_t pivot_pos;                                                                  \
                                                                                       \
    while (first < hi && LT_EXPR(arr[first], piv)) {                                   \
        first++;                                                                       \
    }                                                                                  \
    while (first < last && !LT_EXPR(arr[last - 1u], piv)) {                            \
        last--;                                                                        \
    }                                                                                  \
    *out_already_partitioned = (first >= last);                                        \
                                                                                       \
    if (!*out_already_partitioned) {                                                   \
        unsigned char offsets_l[BSORT_PRIV_PDQ_BLOCK_SIZE];                            \
        unsigned char offsets_r[BSORT_PRIV_PDQ_BLOCK_SIZE];                            \
        size_t        num_l   = 0u;                                                    \
        size_t        num_r   = 0u;                                                    \
        size_t        start_l = 0u;                                                    \
        size_t        start_r = 0u;                                                    \
        TYPE          sw0     = arr[first];                                            \
        arr[first]            = arr[last - 1u];                                        \
        arr[last - 1u]        = sw0;                                                   \
        first++;                                                                       \
        last--;                                                                        \
                                                                                       \
        while ((last - first) >= (2u * BSORT_PRIV_PDQ_BLOCK_SIZE)) {                   \
            size_t num;                                                                \
            if (num_l == 0u) {                                                         \
                start_l = 0u;                                                          \
                for (unsigned char bi = 0u; bi < BSORT_PRIV_PDQ_BLOCK_SIZE;) {         \
                    offsets_l[num_l] = bi;                                             \
                    num_l += (size_t)(!LT_EXPR(arr[first + bi], piv));                 \
                    bi++;                                                              \
                    offsets_l[num_l] = bi;                                             \
                    num_l += (size_t)(!LT_EXPR(arr[first + bi], piv));                 \
                    bi++;                                                              \
                    offsets_l[num_l] = bi;                                             \
                    num_l += (size_t)(!LT_EXPR(arr[first + bi], piv));                 \
                    bi++;                                                              \
                    offsets_l[num_l] = bi;                                             \
                    num_l += (size_t)(!LT_EXPR(arr[first + bi], piv));                 \
                    bi++;                                                              \
                }                                                                      \
            }                                                                          \
            if (num_r == 0u) {                                                         \
                start_r = 0u;                                                          \
                for (unsigned char bi = 0u; bi < BSORT_PRIV_PDQ_BLOCK_SIZE;) {         \
                    offsets_r[num_r] = bi;                                             \
                    num_r += (size_t)(LT_EXPR(arr[last - 1u - bi], piv));              \
                    bi++;                                                              \
                    offsets_r[num_r] = bi;                                             \
                    num_r += (size_t)(LT_EXPR(arr[last - 1u - bi], piv));              \
                    bi++;                                                              \
                    offsets_r[num_r] = bi;                                             \
                    num_r += (size_t)(LT_EXPR(arr[last - 1u - bi], piv));              \
                    bi++;                                                              \
                    offsets_r[num_r] = bi;                                             \
                    num_r += (size_t)(LT_EXPR(arr[last - 1u - bi], piv));              \
                    bi++;                                                              \
                }                                                                      \
            }                                                                          \
            num = (num_l < num_r) ? num_l : num_r;                                     \
            if (num > 0u) {                                                            \
                TYPE ctmp = arr[first + offsets_l[start_l]];                           \
                arr[first + offsets_l[start_l]] =                                      \
                    arr[last - 1u - offsets_r[start_r]];                               \
                for (size_t k = 1u; k < num; ++k) {                                    \
                    arr[last - 1u - offsets_r[start_r + k - 1u]] =                     \
                        arr[first + offsets_l[start_l + k]];                           \
                    arr[first + offsets_l[start_l + k]] =                              \
                        arr[last - 1u - offsets_r[start_r + k]];                       \
                }                                                                      \
                arr[last - 1u - offsets_r[start_r + num - 1u]] = ctmp;                 \
            }                                                                          \
            num_l -= num;                                                              \
            num_r -= num;                                                              \
            if (num_l == 0u) {                                                         \
                first += BSORT_PRIV_PDQ_BLOCK_SIZE;                                    \
            } else {                                                                   \
                start_l += num;                                                        \
            }                                                                          \
            if (num_r == 0u) {                                                         \
                last -= BSORT_PRIV_PDQ_BLOCK_SIZE;                                     \
            } else {                                                                   \
                start_r += num;                                                        \
            }                                                                          \
        }                                                                              \
        if (num_l > 0u) {                                                              \
            first += (size_t)offsets_l[start_l];                                       \
        }                                                                              \
        if (num_r > 0u) {                                                              \
            last -= (size_t)offsets_r[start_r];                                        \
        }                                                                              \
        for (;;) {                                                                     \
            TYPE sw;                                                                   \
            while (first < last && LT_EXPR(arr[first], piv)) {                         \
                first++;                                                               \
            }                                                                          \
            while (first < last && !LT_EXPR(arr[last - 1u], piv)) {                    \
                last--;                                                                \
            }                                                                          \
            if (first >= last) {                                                       \
                break;                                                                 \
            }                                                                          \
            sw             = arr[first];                                               \
            arr[first]     = arr[last - 1u];                                           \
            arr[last - 1u] = sw;                                                       \
            first++;                                                                   \
            last--;                                                                    \
        }                                                                              \
    }                                                                                  \
                                                                                       \
    pivot_pos      = first - 1u;                                                       \
    arr[lo]        = arr[pivot_pos];                                                   \
    arr[pivot_pos] = piv;                                                              \
    return pivot_pos;                                                                  \
}                                                                                      \
                                                                                       \
static size_t bsort_priv_tpdq_part_left_##SUFFIX(TYPE *arr, size_t lo, size_t hi) {    \
    TYPE   piv   = arr[lo];                                                            \
    size_t first = lo + 1u;                                                            \
    size_t last  = hi - 1u;                                                            \
    size_t pivot_pos;                                                                  \
    for (;;) {                                                                         \
        TYPE sw;                                                                       \
        while (first <= last && !LT_EXPR(piv, arr[first])) {                           \
            first++;                                                                   \
        }                                                                              \
        while (first <= last && LT_EXPR(piv, arr[last])) {                             \
            last--;                                                                    \
        }                                                                              \
        if (first >= last) {                                                           \
            break;                                                                     \
        }                                                                              \
        sw         = arr[first];                                                       \
        arr[first] = arr[last];                                                        \
        arr[last]  = sw;                                                               \
        first++;                                                                       \
        last--;                                                                        \
    }                                                                                  \
    pivot_pos      = first - 1u;                                                       \
    arr[lo]        = arr[pivot_pos];                                                   \
    arr[pivot_pos] = piv;                                                              \
    return pivot_pos;                                                                  \
}                                                                                      \
                                                                                       \
BSORT_API bsort_err_t bsort_pdqsort_##SUFFIX(TYPE *arr, size_t count) {                \
    bsort_priv_pdq_frame_t stack[BSORT_PRIV_PDQ_MAX_STACK];                            \
    size_t                 sp = 0u;                                                    \
    size_t                 lo;                                                         \
    size_t                 hi;                                                         \
    unsigned int           bad_allowed;                                                \
    bool                   leftmost;                                                   \
                                                                                       \
    if (count == 0u) {                                                                 \
        return BSORT_OK;                                                               \
    }                                                                                  \
    if (!arr) {                                                                        \
        return BSORT_ERR_INVALID_ARG;                                                  \
    }                                                                                  \
    if (count == 1u) {                                                                 \
        return BSORT_OK;                                                               \
    }                                                                                  \
                                                                                       \
    lo          = 0u;                                                                  \
    hi          = count;                                                               \
    bad_allowed = bsort_priv_ilog2_size(count) + 1u;                                   \
    leftmost    = true;                                                                \
                                                                                       \
    for (;;) {                                                                         \
        for (;;) {                                                                     \
            size_t len = hi - lo;                                                      \
            size_t s2  = len / 2u;                                                     \
            size_t pivot_pos;                                                          \
            size_t l_size;                                                             \
            size_t r_size;                                                             \
            bool   already_partitioned;                                                \
            bool   highly_unbalanced;                                                  \
                                                                                       \
            if (len < BSORT_PRIV_PDQ_INSERT_LIMIT) {                                   \
                bsort_priv_tpdq_insert_##SUFFIX(arr, lo, hi);                          \
                break;                                                                 \
            }                                                                          \
            if (len > BSORT_PRIV_PDQ_NINTHER_LIMIT) {                                  \
                TYPE sw;                                                               \
                bsort_priv_tpdq_sort3_##SUFFIX(&arr[lo], &arr[lo + s2], &arr[hi - 1u]);\
                bsort_priv_tpdq_sort3_##SUFFIX(                                        \
                    &arr[lo + 1u], &arr[lo + s2 - 1u], &arr[hi - 2u]);                 \
                bsort_priv_tpdq_sort3_##SUFFIX(                                        \
                    &arr[lo + 2u], &arr[lo + s2 + 1u], &arr[hi - 3u]);                 \
                bsort_priv_tpdq_sort3_##SUFFIX(                                        \
                    &arr[lo + s2 - 1u], &arr[lo + s2], &arr[lo + s2 + 1u]);            \
                sw           = arr[lo];                                                \
                arr[lo]      = arr[lo + s2];                                           \
                arr[lo + s2] = sw;                                                     \
            } else {                                                                   \
                bsort_priv_tpdq_sort3_##SUFFIX(&arr[lo + s2], &arr[lo], &arr[hi - 1u]);\
            }                                                                          \
                                                                                       \
            if (!leftmost && !LT_EXPR(arr[lo - 1u], arr[lo])) {                        \
                pivot_pos = bsort_priv_tpdq_part_left_##SUFFIX(arr, lo, hi);           \
                lo        = pivot_pos + 1u;                                            \
                continue;                                                              \
            }                                                                          \
                                                                                       \
            pivot_pos = bsort_priv_tpdq_part_right_##SUFFIX(                           \
                arr, lo, hi, &already_partitioned);                                    \
            l_size = pivot_pos - lo;                                                   \
            r_size = hi - (pivot_pos + 1u);                                            \
            highly_unbalanced = (l_size < len / 8u) || (r_size < len / 8u);            \
                                                                                       \
            if (highly_unbalanced) {                                                   \
                if (bad_allowed <= 1u) {                                               \
                    bsort_priv_tpdq_heapsort_##SUFFIX(arr + lo, len);                  \
                    break;                                                             \
                }                                                                      \
                bad_allowed--;                                                         \
                if (l_size >= BSORT_PRIV_PDQ_INSERT_LIMIT) {                           \
                    bsort_priv_tpdq_break_patterns_##SUFFIX(arr, lo, pivot_pos);       \
                }                                                                      \
                if (r_size >= BSORT_PRIV_PDQ_INSERT_LIMIT) {                           \
                    bsort_priv_tpdq_break_patterns_##SUFFIX(arr, pivot_pos + 1u, hi);  \
                }                                                                      \
            } else if (already_partitioned) {                                          \
                bool l_done = bsort_priv_tpdq_partial_insert_##SUFFIX(                 \
                    arr, lo, pivot_pos);                                               \
                bool r_done = bsort_priv_tpdq_partial_insert_##SUFFIX(                 \
                    arr, pivot_pos + 1u, hi);                                          \
                if (l_done && r_done) {                                                \
                    break;                                                             \
                }                                                                      \
                if (l_done) {                                                          \
                    lo       = pivot_pos + 1u;                                         \
                    leftmost = false;                                                  \
                    continue;                                                          \
                }                                                                      \
                if (r_done) {                                                          \
                    hi = pivot_pos;                                                    \
                    continue;                                                          \
                }                                                                      \
            }                                                                          \
                                                                                       \
            if (l_size < r_size) {                                                     \
                if (r_size > 1u && sp < BSORT_PRIV_PDQ_MAX_STACK) {                    \
                    stack[sp].lo          = pivot_pos + 1u;                            \
                    stack[sp].hi          = hi;                                        \
                    stack[sp].bad_allowed = bad_allowed;                               \
                    stack[sp].leftmost    = false;                                     \
                    sp++;                                                              \
                }                                                                      \
                hi = pivot_pos;                                                        \
            } else {                                                                   \
                if (l_size > 1u && sp < BSORT_PRIV_PDQ_MAX_STACK) {                    \
                    stack[sp].lo          = lo;                                        \
                    stack[sp].hi          = pivot_pos;                                 \
                    stack[sp].bad_allowed = bad_allowed;                               \
                    stack[sp].leftmost    = leftmost;                                  \
                    sp++;                                                              \
                }                                                                      \
                lo       = pivot_pos + 1u;                                             \
                leftmost = false;                                                      \
            }                                                                          \
        }                                                                              \
                                                                                       \
        if (sp == 0u) {                                                                \
            break;                                                                     \
        }                                                                              \
        sp--;                                                                          \
        lo          = stack[sp].lo;                                                    \
        hi          = stack[sp].hi;                                                    \
        bad_allowed = stack[sp].bad_allowed;                                           \
        leftmost    = stack[sp].leftmost;                                              \
    }                                                                                  \
                                                                                       \
    return BSORT_OK;                                                                   \
}

BSORT_PRIV_DEFINE_TYPED_PDQSORT(i32, int32_t,  BSORT_PRIV_SCALAR_LT)
BSORT_PRIV_DEFINE_TYPED_PDQSORT(u32, uint32_t, BSORT_PRIV_SCALAR_LT)
BSORT_PRIV_DEFINE_TYPED_PDQSORT(i64, int64_t,  BSORT_PRIV_SCALAR_LT)
BSORT_PRIV_DEFINE_TYPED_PDQSORT(u64, uint64_t, BSORT_PRIV_SCALAR_LT)
BSORT_PRIV_DEFINE_TYPED_PDQSORT(f32, float,    BSORT_PRIV_F32_LT)
BSORT_PRIV_DEFINE_TYPED_PDQSORT(f64, double,   BSORT_PRIV_F64_LT)
/* --- End bsort_pdqsort.c --- */

/* --- Begin bsort_spreadsort.c --- */
/*
 * bsort_spreadsort.c - Hybrid MSB Radix + Comparison Spreadsort (Steven Ross)
 *
 * Implements:
 *   - Integer Spreadsort: `bsort_spreadsort_u32`, `bsort_spreadsort_i32`,
 *     `bsort_spreadsort_u64`, `bsort_spreadsort_i64`, `bsort_spreadsort_by_u64`
 *   - Float Spreadsort:   `bsort_spreadsort_f32`, `bsort_spreadsort_f64`
 *   - String Spreadsort:  `bsort_spreadsort_cstr`, `bsort_spreadsort_by_str`
 */


#define BSORT_PRIV_SPREAD_MIN_COUNT  64u
#define BSORT_PRIV_SPREAD_MAX_BINS   2052u
#define BSORT_PRIV_SPREAD_MAX_PASSES 8u
#define BSORT_PRIV_SPREAD_INIT_STACK 256u

#define BSORT_PRIV_STR_MIN_COUNT     32u
#define BSORT_PRIV_STR_NUM_BINS      257u
#define BSORT_PRIV_STR_MAX_DEPTH     512u

typedef struct bsort_priv_spread_task {
    size_t       off;
    size_t       len;
    unsigned int pass;
} bsort_priv_spread_task_t;

typedef struct bsort_priv_str_task {
    size_t off;
    size_t len;
    size_t depth;
} bsort_priv_str_task_t;

typedef struct bsort_priv_spread_ws {
    bsort_alloc_t            *alloc;
    size_t                   *bin_start;
    size_t                   *bin_cur;
    bsort_priv_spread_task_t *tasks;
    size_t                    task_cap;
    size_t                    task_len;
} bsort_priv_spread_ws_t;

static bsort_err_t bsort_priv_spread_ws_init(
    bsort_priv_spread_ws_t *ws,
    size_t                  max_bins,
    bsort_alloc_t          *user_alloc)
{
    bsort_alloc_t *a = bsort_priv_resolve_alloc(user_alloc);
    memset(ws, 0, sizeof(*ws));
    ws->alloc     = a;
    ws->bin_start = (size_t *)bsort_priv_alloc(a, (max_bins + 1u) * sizeof(size_t));
    ws->bin_cur   = (size_t *)bsort_priv_alloc(a, (max_bins + 1u) * sizeof(size_t));
    ws->tasks     = (bsort_priv_spread_task_t *)bsort_priv_alloc(
        a, BSORT_PRIV_SPREAD_INIT_STACK * sizeof(bsort_priv_spread_task_t));
    if (!ws->bin_start || !ws->bin_cur || !ws->tasks) {
        bsort_priv_free(a, ws->bin_start, (max_bins + 1u) * sizeof(size_t));
        bsort_priv_free(a, ws->bin_cur, (max_bins + 1u) * sizeof(size_t));
        bsort_priv_free(
            a, ws->tasks, BSORT_PRIV_SPREAD_INIT_STACK * sizeof(bsort_priv_spread_task_t));
        memset(ws, 0, sizeof(*ws));
        return BSORT_ERR_OOM;
    }
    ws->task_cap = BSORT_PRIV_SPREAD_INIT_STACK;
    ws->task_len = 0u;
    return BSORT_OK;
}

static void bsort_priv_spread_ws_destroy(bsort_priv_spread_ws_t *ws, size_t max_bins) {
    if (!ws->alloc) {
        return;
    }
    bsort_priv_free(ws->alloc, ws->bin_start, (max_bins + 1u) * sizeof(size_t));
    bsort_priv_free(ws->alloc, ws->bin_cur, (max_bins + 1u) * sizeof(size_t));
    bsort_priv_free(
        ws->alloc, ws->tasks, ws->task_cap * sizeof(bsort_priv_spread_task_t));
    memset(ws, 0, sizeof(*ws));
}

static bsort_err_t bsort_priv_spread_ws_push(
    bsort_priv_spread_ws_t *ws,
    size_t                  off,
    size_t                  len,
    unsigned int            pass)
{
    if (ws->task_len == ws->task_cap) {
        size_t                    new_cap = ws->task_cap * 2u;
        size_t                    new_bytes;
        bsort_priv_spread_task_t * grown;
        if (bsort_priv_mul_overflow(new_cap, sizeof(bsort_priv_spread_task_t), &new_bytes)) {
            return BSORT_ERR_OOM;
        }
        grown = (bsort_priv_spread_task_t *)bsort_priv_alloc(ws->alloc, new_bytes);
        if (!grown) {
            return BSORT_ERR_OOM;
        }
        memcpy(grown, ws->tasks, ws->task_len * sizeof(bsort_priv_spread_task_t));
        bsort_priv_free(
            ws->alloc, ws->tasks, ws->task_cap * sizeof(bsort_priv_spread_task_t));
        ws->tasks    = grown;
        ws->task_cap = new_cap;
    }
    ws->tasks[ws->task_len].off  = off;
    ws->tasks[ws->task_len].len  = len;
    ws->tasks[ws->task_len].pass = pass;
    ws->task_len++;
    return BSORT_OK;
}

/*
 * Computes adaptive MSB radix shift (`8..11` bits per pass when `log_range > 11`,
 * or exact pigeonhole `shift = 0` when `log_range <= 11`).
 * Returns false if sparse key density favors comparison fallback (`pdqsort`).
 */
static bool bsort_priv_spread_pick_shift(
    uint64_t      min_u,
    uint64_t      max_u,
    size_t        len,
    unsigned int  pass,
    unsigned int *out_shift)
{
    uint64_t     diff      = max_u - min_u;
    unsigned int log_range = bsort_priv_ilog2_u64(diff) + 1u;
    unsigned int log_n     = bsort_priv_ilog2_size(len);
    unsigned int target_bits;

    if (pass >= BSORT_PRIV_SPREAD_MAX_PASSES) {
        return false;
    }
    if (log_range <= 11u) {
        *out_shift = 0u;
        return true;
    }
    /* Sparse key-range vs element-count comparison threshold */
    if (len < 2048u && log_range > (log_n * 6u)) {
        return false;
    }
    if (log_n <= 10u) {
        target_bits = 8u;
    } else if (log_n == 11u) {
        target_bits = 9u;
    } else if (log_n == 12u) {
        target_bits = 10u;
    } else {
        target_bits = 11u;
    }
    *out_shift = log_range - target_bits;
    return true;
}

/* =========================================================================
 * 1. Typed Scalar Integer & Float Spreadsort Template
 * ========================================================================= */

#define BSORT_PRIV_KEY_U32(x) ((uint64_t)(uint32_t)(x))
#define BSORT_PRIV_KEY_I32(x) ((uint64_t)((uint32_t)(x) ^ 0x80000000u))
#define BSORT_PRIV_KEY_U64(x) ((uint64_t)(x))
#define BSORT_PRIV_KEY_I64(x) (((uint64_t)(x)) ^ 0x8000000000000000ull)
#define BSORT_PRIV_KEY_F32(x) ((uint64_t)bsort_priv_f32_non_nan_key(x))
#define BSORT_PRIV_KEY_F64(x) (bsort_priv_f64_non_nan_key(x))

#define BSORT_PRIV_DEFINE_SCALAR_SPREADSORT(SUFFIX, TYPE, KEY_EXPR, PDQ_FN)             \
static bsort_err_t bsort_priv_spread_core_##SUFFIX(                                     \
    TYPE          *arr,                                                                 \
    size_t         count,                                                               \
    bsort_alloc_t *alloc)                                                               \
{                                                                                       \
    bsort_priv_spread_ws_t ws;                                                          \
    bsort_err_t            err;                                                         \
                                                                                        \
    if (count < BSORT_PRIV_SPREAD_MIN_COUNT) {                                          \
        return PDQ_FN(arr, count);                                                      \
    }                                                                                   \
                                                                                        \
    err = bsort_priv_spread_ws_init(&ws, BSORT_PRIV_SPREAD_MAX_BINS, alloc);            \
    if (err != BSORT_OK) {                                                              \
        return err;                                                                     \
    }                                                                                   \
    err = bsort_priv_spread_ws_push(&ws, 0u, count, 0u);                                \
    if (err != BSORT_OK) {                                                              \
        bsort_priv_spread_ws_destroy(&ws, BSORT_PRIV_SPREAD_MAX_BINS);                  \
        return err;                                                                     \
    }                                                                                   \
                                                                                        \
    while (ws.task_len > 0u) {                                                          \
        bsort_priv_spread_task_t cur = ws.tasks[--ws.task_len];                         \
        TYPE                    *sub = arr + cur.off;                                   \
        size_t                   len = cur.len;                                         \
        uint64_t                 min_u;                                                 \
        uint64_t                 max_u;                                                 \
        uint64_t                 prev_u;                                                \
        bool                     sorted = true;                                         \
        unsigned int             shift  = 0u;                                           \
        uint64_t                 min_sh;                                                \
        size_t                   bin_count;                                             \
        size_t                   acc;                                                   \
                                                                                        \
        if (len < BSORT_PRIV_SPREAD_MIN_COUNT) {                                        \
            PDQ_FN(sub, len);                                                           \
            continue;                                                                   \
        }                                                                               \
                                                                                        \
        min_u  = KEY_EXPR(sub[0]);                                                      \
        max_u  = min_u;                                                                 \
        prev_u = min_u;                                                                 \
        for (size_t i = 1u; i < len; ++i) {                                             \
            uint64_t ku = KEY_EXPR(sub[i]);                                             \
            if (ku < prev_u) {                                                          \
                sorted = false;                                                         \
            }                                                                           \
            if (ku < min_u) {                                                           \
                min_u = ku;                                                             \
            } else if (ku > max_u) {                                                    \
                max_u = ku;                                                             \
            }                                                                           \
            prev_u = ku;                                                                \
        }                                                                               \
        if (sorted || min_u == max_u) {                                                 \
            continue;                                                                   \
        }                                                                               \
                                                                                        \
        if (!bsort_priv_spread_pick_shift(min_u, max_u, len, cur.pass, &shift)) {       \
            PDQ_FN(sub, len);                                                           \
            continue;                                                                   \
        }                                                                               \
                                                                                        \
        min_sh    = min_u >> shift;                                                     \
        bin_count = (size_t)((max_u >> shift) - min_sh) + 1u;                           \
        if (bin_count <= 1u || bin_count > BSORT_PRIV_SPREAD_MAX_BINS) {                \
            PDQ_FN(sub, len);                                                           \
            continue;                                                                   \
        }                                                                               \
                                                                                        \
        memset(ws.bin_cur, 0, bin_count * sizeof(size_t));                              \
        for (size_t i = 0u; i < len; ++i) {                                             \
            size_t b = (size_t)((KEY_EXPR(sub[i]) >> shift) - min_sh);                  \
            ws.bin_cur[b]++;                                                            \
        }                                                                               \
                                                                                        \
        acc = 0u;                                                                       \
        for (size_t b = 0u; b < bin_count; ++b) {                                       \
            size_t cnt      = ws.bin_cur[b];                                            \
            ws.bin_start[b] = acc;                                                      \
            ws.bin_cur[b]   = acc;                                                      \
            acc            += cnt;                                                      \
        }                                                                               \
        ws.bin_start[bin_count] = len;                                                  \
                                                                                        \
        /* In-place American Flag cycle-leader permutation */                           \
        for (size_t b = 0u; b < bin_count; ++b) {                                       \
            size_t b_end = ws.bin_start[b + 1u];                                        \
            while (ws.bin_cur[b] < b_end) {                                             \
                TYPE   val = sub[ws.bin_cur[b]];                                        \
                size_t tb  = (size_t)((KEY_EXPR(val) >> shift) - min_sh);               \
                while (tb != b) {                                                       \
                    size_t dst = ws.bin_cur[tb]++;                                      \
                    TYPE   sw  = sub[dst];                                              \
                    sub[dst]   = val;                                                   \
                    val        = sw;                                                    \
                    tb         = (size_t)((KEY_EXPR(val) >> shift) - min_sh);           \
                }                                                                       \
                sub[ws.bin_cur[b]++] = val;                                             \
            }                                                                           \
        }                                                                               \
                                                                                        \
        if (shift > 0u) {                                                               \
            for (size_t b = 0u; b < bin_count; ++b) {                                   \
                size_t b_off = ws.bin_start[b];                                         \
                size_t b_len = ws.bin_start[b + 1u] - b_off;                            \
                if (b_len <= 1u) {                                                      \
                    continue;                                                           \
                }                                                                       \
                if (b_len < BSORT_PRIV_SPREAD_MIN_COUNT) {                              \
                    PDQ_FN(sub + b_off, b_len);                                         \
                } else {                                                                \
                    err = bsort_priv_spread_ws_push(                                    \
                        &ws, cur.off + b_off, b_len, cur.pass + 1u);                    \
                    if (err != BSORT_OK) {                                              \
                        bsort_priv_spread_ws_destroy(&ws, BSORT_PRIV_SPREAD_MAX_BINS);  \
                        return err;                                                     \
                    }                                                                   \
                }                                                                       \
            }                                                                           \
        }                                                                               \
    }                                                                                   \
                                                                                        \
    bsort_priv_spread_ws_destroy(&ws, BSORT_PRIV_SPREAD_MAX_BINS);                      \
    return BSORT_OK;                                                                    \
}

BSORT_PRIV_DEFINE_SCALAR_SPREADSORT(u32, uint32_t, BSORT_PRIV_KEY_U32, bsort_pdqsort_u32)
BSORT_PRIV_DEFINE_SCALAR_SPREADSORT(i32, int32_t,  BSORT_PRIV_KEY_I32, bsort_pdqsort_i32)
BSORT_PRIV_DEFINE_SCALAR_SPREADSORT(u64, uint64_t, BSORT_PRIV_KEY_U64, bsort_pdqsort_u64)
BSORT_PRIV_DEFINE_SCALAR_SPREADSORT(i64, int64_t,  BSORT_PRIV_KEY_I64, bsort_pdqsort_i64)
BSORT_PRIV_DEFINE_SCALAR_SPREADSORT(f32, float,    BSORT_PRIV_KEY_F32, bsort_pdqsort_f32)
BSORT_PRIV_DEFINE_SCALAR_SPREADSORT(f64, double,   BSORT_PRIV_KEY_F64, bsort_pdqsort_f64)

BSORT_API bsort_err_t bsort_spreadsort_u32(
    uint32_t      *arr,
    size_t         count,
    bsort_alloc_t *alloc)
{
    if (count == 0u) {
        return BSORT_OK;
    }
    if (!arr) {
        return BSORT_ERR_INVALID_ARG;
    }
    return bsort_priv_spread_core_u32(arr, count, alloc);
}

BSORT_API bsort_err_t bsort_spreadsort_i32(
    int32_t       *arr,
    size_t         count,
    bsort_alloc_t *alloc)
{
    if (count == 0u) {
        return BSORT_OK;
    }
    if (!arr) {
        return BSORT_ERR_INVALID_ARG;
    }
    return bsort_priv_spread_core_i32(arr, count, alloc);
}

BSORT_API bsort_err_t bsort_spreadsort_u64(
    uint64_t      *arr,
    size_t         count,
    bsort_alloc_t *alloc)
{
    if (count == 0u) {
        return BSORT_OK;
    }
    if (!arr) {
        return BSORT_ERR_INVALID_ARG;
    }
    return bsort_priv_spread_core_u64(arr, count, alloc);
}

BSORT_API bsort_err_t bsort_spreadsort_i64(
    int64_t       *arr,
    size_t         count,
    bsort_alloc_t *alloc)
{
    if (count == 0u) {
        return BSORT_OK;
    }
    if (!arr) {
        return BSORT_ERR_INVALID_ARG;
    }
    return bsort_priv_spread_core_i64(arr, count, alloc);
}

/* =========================================================================
 * 2. Float Spreadsort (`bsort_spreadsort_f32` & `bsort_spreadsort_f64`)
 *
 * Partitions all `NaN` values cleanly to `[valid_count .. count)` in O(N),
 * then runs IEEE-754 sign-magnitude bijection `spreadsort` on `[0 .. valid_count)`.
 * ========================================================================= */
BSORT_API bsort_err_t bsort_spreadsort_f32(
    float         *arr,
    size_t         count,
    bsort_alloc_t *alloc)
{
    size_t valid_end;
    size_t idx;
    if (count == 0u) {
        return BSORT_OK;
    }
    if (!arr) {
        return BSORT_ERR_INVALID_ARG;
    }
    valid_end = count;
    idx       = 0u;
    while (idx < valid_end) {
        if (bsort_priv_f32_is_nan(arr[idx])) {
            float sw;
            valid_end--;
            sw             = arr[idx];
            arr[idx]       = arr[valid_end];
            arr[valid_end] = sw;
        } else {
            idx++;
        }
    }
    if (valid_end <= 1u) {
        return BSORT_OK;
    }
    return bsort_priv_spread_core_f32(arr, valid_end, alloc);
}

BSORT_API bsort_err_t bsort_spreadsort_f64(
    double        *arr,
    size_t         count,
    bsort_alloc_t *alloc)
{
    size_t valid_end;
    size_t idx;
    if (count == 0u) {
        return BSORT_OK;
    }
    if (!arr) {
        return BSORT_ERR_INVALID_ARG;
    }
    valid_end = count;
    idx       = 0u;
    while (idx < valid_end) {
        if (bsort_priv_f64_is_nan(arr[idx])) {
            double sw;
            valid_end--;
            sw             = arr[idx];
            arr[idx]       = arr[valid_end];
            arr[valid_end] = sw;
        } else {
            idx++;
        }
    }
    if (valid_end <= 1u) {
        return BSORT_OK;
    }
    return bsort_priv_spread_core_f64(arr, valid_end, alloc);
}

/* =========================================================================
 * 3. Generic Struct Key-Projection Spreadsort (`bsort_spreadsort_by_u64`)
 * ========================================================================= */
typedef struct bsort_priv_u64_proj_ctx {
    bsort_u64_key_fn key_fn;
    void            *key_ctx;
    bsort_cmp_fn     tie_cmp;
    void            *tie_ctx;
} bsort_priv_u64_proj_ctx_t;

static int bsort_priv_u64_proj_cmp(const void *a, const void *b, void *raw_ctx) {
    const bsort_priv_u64_proj_ctx_t *pctx = (const bsort_priv_u64_proj_ctx_t *)raw_ctx;
    uint64_t                         ka   = pctx->key_fn(a, pctx->key_ctx);
    uint64_t                         kb   = pctx->key_fn(b, pctx->key_ctx);
    if (ka < kb) {
        return -1;
    }
    if (ka > kb) {
        return 1;
    }
    return pctx->tie_cmp ? pctx->tie_cmp(a, b, pctx->tie_ctx) : 0;
}

BSORT_API bsort_err_t bsort_spreadsort_by_u64(
    void            *base,
    size_t           count,
    size_t           elem_size,
    bsort_u64_key_fn key_fn,
    void            *ctx,
    bsort_cmp_fn     tie_cmp,
    void            *tie_ctx,
    bsort_alloc_t   *alloc)
{
    bsort_priv_u64_proj_ctx_t pctx;
    bsort_priv_spread_ws_t    ws;
    bsort_err_t               err;
    uint8_t                  *bytes;

    if (elem_size == 0u || !key_fn) {
        return BSORT_ERR_INVALID_ARG;
    }
    if (count == 0u) {
        return BSORT_OK;
    }
    if (!base) {
        return BSORT_ERR_INVALID_ARG;
    }
    if (count == 1u) {
        return BSORT_OK;
    }

    pctx.key_fn  = key_fn;
    pctx.key_ctx = ctx;
    pctx.tie_cmp = tie_cmp;
    pctx.tie_ctx = tie_ctx;

    if (count < BSORT_PRIV_SPREAD_MIN_COUNT) {
        return bsort_pdqsort(base, count, elem_size, bsort_priv_u64_proj_cmp, &pctx);
    }

    err = bsort_priv_spread_ws_init(&ws, BSORT_PRIV_SPREAD_MAX_BINS, alloc);
    if (err != BSORT_OK) {
        return err;
    }
    err = bsort_priv_spread_ws_push(&ws, 0u, count, 0u);
    if (err != BSORT_OK) {
        bsort_priv_spread_ws_destroy(&ws, BSORT_PRIV_SPREAD_MAX_BINS);
        return err;
    }

    bytes = (uint8_t *)base;

    while (ws.task_len > 0u) {
        bsort_priv_spread_task_t cur    = ws.tasks[--ws.task_len];
        uint8_t                 *sub    = bytes + cur.off * elem_size;
        size_t                   len    = cur.len;
        bool                     sorted = true;
        uint64_t                 min_u;
        uint64_t                 max_u;
        unsigned int             shift  = 0u;
        uint64_t                 min_sh;
        size_t                   bin_count;
        size_t                   acc;

        if (len < BSORT_PRIV_SPREAD_MIN_COUNT) {
            bsort_pdqsort(sub, len, elem_size, bsort_priv_u64_proj_cmp, &pctx);
            continue;
        }

        min_u = key_fn(sub, ctx);
        max_u = min_u;
        for (size_t i = 1u; i < len; ++i) {
            const uint8_t *prev_ptr = sub + (i - 1u) * elem_size;
            const uint8_t *curr_ptr = sub + i * elem_size;
            uint64_t       ku       = key_fn(curr_ptr, ctx);
            if (sorted && bsort_priv_u64_proj_cmp(curr_ptr, prev_ptr, &pctx) < 0) {
                sorted = false;
            }
            if (ku < min_u) {
                min_u = ku;
            } else if (ku > max_u) {
                max_u = ku;
            }
        }
        if (sorted) {
            continue;
        }
        if (min_u == max_u) {
            if (tie_cmp) {
                bsort_pdqsort(sub, len, elem_size, tie_cmp, tie_ctx);
            }
            continue;
        }

        if (!bsort_priv_spread_pick_shift(min_u, max_u, len, cur.pass, &shift)) {
            bsort_pdqsort(sub, len, elem_size, bsort_priv_u64_proj_cmp, &pctx);
            continue;
        }

        min_sh    = min_u >> shift;
        bin_count = (size_t)((max_u >> shift) - min_sh) + 1u;
        if (bin_count <= 1u || bin_count > BSORT_PRIV_SPREAD_MAX_BINS) {
            bsort_pdqsort(sub, len, elem_size, bsort_priv_u64_proj_cmp, &pctx);
            continue;
        }

        memset(ws.bin_cur, 0, bin_count * sizeof(size_t));
        for (size_t i = 0u; i < len; ++i) {
            uint64_t ku = key_fn(sub + i * elem_size, ctx);
            size_t   b  = (size_t)((ku >> shift) - min_sh);
            ws.bin_cur[b]++;
        }

        acc = 0u;
        for (size_t b = 0u; b < bin_count; ++b) {
            size_t cnt      = ws.bin_cur[b];
            ws.bin_start[b] = acc;
            ws.bin_cur[b]   = acc;
            acc            += cnt;
        }
        ws.bin_start[bin_count] = len;

        for (size_t b = 0u; b < bin_count; ++b) {
            size_t b_end = ws.bin_start[b + 1u];
            while (ws.bin_cur[b] < b_end) {
                size_t   cur_slot = ws.bin_cur[b];
                uint8_t *slot_ptr = sub + cur_slot * elem_size;
                size_t   tb       = (size_t)((key_fn(slot_ptr, ctx) >> shift) - min_sh);
                while (tb != b) {
                    size_t dst_slot = ws.bin_cur[tb]++;
                    bsort_priv_swap_bytes(
                        slot_ptr,
                        sub + dst_slot * elem_size,
                        elem_size);
                    tb = (size_t)((key_fn(slot_ptr, ctx) >> shift) - min_sh);
                }
                ws.bin_cur[b]++;
            }
        }

        for (size_t b = 0u; b < bin_count; ++b) {
            size_t b_off = ws.bin_start[b];
            size_t b_len = ws.bin_start[b + 1u] - b_off;
            if (b_len <= 1u) {
                continue;
            }
            if (shift == 0u) {
                if (tie_cmp) {
                    bsort_pdqsort(sub + b_off * elem_size, b_len, elem_size, tie_cmp, tie_ctx);
                }
            } else if (b_len < BSORT_PRIV_SPREAD_MIN_COUNT) {
                bsort_pdqsort(
                    sub + b_off * elem_size,
                    b_len,
                    elem_size,
                    bsort_priv_u64_proj_cmp,
                    &pctx);
            } else {
                err = bsort_priv_spread_ws_push(
                    &ws, cur.off + b_off, b_len, cur.pass + 1u);
                if (err != BSORT_OK) {
                    bsort_priv_spread_ws_destroy(&ws, BSORT_PRIV_SPREAD_MAX_BINS);
                    return err;
                }
            }
        }
    }

    bsort_priv_spread_ws_destroy(&ws, BSORT_PRIV_SPREAD_MAX_BINS);
    return BSORT_OK;
}

/* =========================================================================
 * 4. String Spreadsort (`bsort_spreadsort_cstr` & `bsort_spreadsort_by_str`)
 *
 * Uses 257-bucket MSB American Flag radix partitioning:
 *   - Bucket `0`: end-of-string sentinel (`depth >= len` or `s[depth] == '\0'`)
 *   - Buckets `1..256`: `1 + (uint8_t)ch` covering unsigned bytes `0x00..0xFF`
 * Includes LCP (Longest Common Prefix) skipping and depth-offset `pdqsort`
 * comparison fallback.
 * ========================================================================= */

typedef struct bsort_priv_str_ws {
    bsort_alloc_t         *alloc;
    size_t                 bin_start[BSORT_PRIV_STR_NUM_BINS + 1u];
    size_t                 bin_cur[BSORT_PRIV_STR_NUM_BINS + 1u];
    bsort_priv_str_task_t *tasks;
    size_t                 task_cap;
    size_t                 task_len;
} bsort_priv_str_ws_t;

static bsort_err_t bsort_priv_str_ws_init(
    bsort_priv_str_ws_t *ws,
    bsort_alloc_t       *user_alloc)
{
    bsort_alloc_t *a = bsort_priv_resolve_alloc(user_alloc);
    memset(ws, 0, sizeof(*ws));
    ws->alloc = a;
    ws->tasks = (bsort_priv_str_task_t *)bsort_priv_alloc(
        a, BSORT_PRIV_SPREAD_INIT_STACK * sizeof(bsort_priv_str_task_t));
    if (!ws->tasks) {
        memset(ws, 0, sizeof(*ws));
        return BSORT_ERR_OOM;
    }
    ws->task_cap = BSORT_PRIV_SPREAD_INIT_STACK;
    ws->task_len = 0u;
    return BSORT_OK;
}

static void bsort_priv_str_ws_destroy(bsort_priv_str_ws_t *ws) {
    if (!ws->alloc) {
        return;
    }
    bsort_priv_free(
        ws->alloc, ws->tasks, ws->task_cap * sizeof(bsort_priv_str_task_t));
    memset(ws, 0, sizeof(*ws));
}

static bsort_err_t bsort_priv_str_ws_push(
    bsort_priv_str_ws_t *ws,
    size_t               off,
    size_t               len,
    size_t               depth)
{
    if (ws->task_len == ws->task_cap) {
        size_t                 new_cap = ws->task_cap * 2u;
        size_t                 new_bytes;
        bsort_priv_str_task_t *grown;
        if (bsort_priv_mul_overflow(new_cap, sizeof(bsort_priv_str_task_t), &new_bytes)) {
            return BSORT_ERR_OOM;
        }
        grown = (bsort_priv_str_task_t *)bsort_priv_alloc(ws->alloc, new_bytes);
        if (!grown) {
            return BSORT_ERR_OOM;
        }
        memcpy(grown, ws->tasks, ws->task_len * sizeof(bsort_priv_str_task_t));
        bsort_priv_free(
            ws->alloc, ws->tasks, ws->task_cap * sizeof(bsort_priv_str_task_t));
        ws->tasks    = grown;
        ws->task_cap = new_cap;
    }
    ws->tasks[ws->task_len].off   = off;
    ws->tasks[ws->task_len].len   = len;
    ws->tasks[ws->task_len].depth = depth;
    ws->task_len++;
    return BSORT_OK;
}

static int bsort_priv_cstr_depth_cmp(const void *a, const void *b, void *raw_ctx) {
    size_t      depth = *(const size_t *)raw_ctx;
    const char *sa;
    const char *sb;
    int         rc;
    memcpy(&sa, a, sizeof(sa));
    memcpy(&sb, b, sizeof(sb));
    rc = strcmp(sa + depth, sb + depth);
    return (rc > 0) - (rc < 0);
}

static inline size_t bsort_priv_cstr_bucket(const char *s, size_t depth) {
    unsigned char ch = (unsigned char)s[depth];
    return (ch == 0u) ? 0u : ((size_t)ch + 1u);
}

BSORT_API bsort_err_t bsort_spreadsort_cstr(
    const char   **arr,
    size_t         count,
    bsort_alloc_t *alloc)
{
    bsort_priv_str_ws_t ws;
    bsort_err_t         err;
    size_t              non_null_start = 0u;
    size_t              non_null_len;

    if (count == 0u) {
        return BSORT_OK;
    }
    if (!arr) {
        return BSORT_ERR_INVALID_ARG;
    }
    if (count == 1u) {
        return BSORT_OK;
    }

    /* Partition NULL pointers to the front (`NULL < non-NULL`, matching `bsort_cmp_cstr`) */
    for (size_t i = 0u; i < count; ++i) {
        if (!arr[i]) {
            const char *sw     = arr[non_null_start];
            arr[non_null_start] = arr[i];
            arr[i]             = sw;
            non_null_start++;
        }
    }

    non_null_len = count - non_null_start;
    if (non_null_len <= 1u) {
        return BSORT_OK;
    }
    if (non_null_len < BSORT_PRIV_STR_MIN_COUNT) {
        size_t d0 = 0u;
        return bsort_pdqsort(
            arr + non_null_start,
            non_null_len,
            sizeof(const char *),
            bsort_priv_cstr_depth_cmp,
            &d0);
    }

    err = bsort_priv_str_ws_init(&ws, alloc);
    if (err != BSORT_OK) {
        return err;
    }
    err = bsort_priv_str_ws_push(&ws, non_null_start, non_null_len, 0u);
    if (err != BSORT_OK) {
        bsort_priv_str_ws_destroy(&ws);
        return err;
    }

    while (ws.task_len > 0u) {
        bsort_priv_str_task_t cur   = ws.tasks[--ws.task_len];
        const char          **sub   = arr + cur.off;
        size_t                len   = cur.len;
        size_t                depth = cur.depth;
        size_t                min_b = 0u;
        size_t                max_b = 0u;
        bool                  done  = false;
        size_t                acc;

        if (len < BSORT_PRIV_STR_MIN_COUNT || depth >= BSORT_PRIV_STR_MAX_DEPTH) {
            bsort_pdqsort(
                sub, len, sizeof(const char *), bsort_priv_cstr_depth_cmp, &depth);
            continue;
        }

        /* LCP common-prefix skip loop */
        while (depth < BSORT_PRIV_STR_MAX_DEPTH) {
            min_b = bsort_priv_cstr_bucket(sub[0], depth);
            max_b = min_b;
            for (size_t i = 1u; i < len; ++i) {
                size_t b = bsort_priv_cstr_bucket(sub[i], depth);
                if (b < min_b) {
                    min_b = b;
                } else if (b > max_b) {
                    max_b = b;
                }
            }
            if (min_b != max_b) {
                break;
            }
            if (min_b == 0u) {
                /* All strings terminated at `depth`: completely equal */
                done = true;
                break;
            }
            depth++;
        }
        if (done) {
            continue;
        }
        if (depth >= BSORT_PRIV_STR_MAX_DEPTH) {
            bsort_pdqsort(
                sub, len, sizeof(const char *), bsort_priv_cstr_depth_cmp, &depth);
            continue;
        }

        for (size_t b = min_b; b <= max_b; ++b) {
            ws.bin_cur[b] = 0u;
        }
        for (size_t i = 0u; i < len; ++i) {
            ws.bin_cur[bsort_priv_cstr_bucket(sub[i], depth)]++;
        }

        acc = 0u;
        for (size_t b = min_b; b <= max_b; ++b) {
            size_t cnt      = ws.bin_cur[b];
            ws.bin_start[b] = acc;
            ws.bin_cur[b]   = acc;
            acc            += cnt;
        }
        ws.bin_start[max_b + 1u] = len;

        for (size_t b = min_b; b <= max_b; ++b) {
            size_t b_end = ws.bin_start[b + 1u];
            while (ws.bin_cur[b] < b_end) {
                const char *val = sub[ws.bin_cur[b]];
                size_t      tb  = bsort_priv_cstr_bucket(val, depth);
                while (tb != b) {
                    size_t      dst = ws.bin_cur[tb]++;
                    const char *sw  = sub[dst];
                    sub[dst]        = val;
                    val             = sw;
                    tb              = bsort_priv_cstr_bucket(val, depth);
                }
                sub[ws.bin_cur[b]++] = val;
            }
        }

        /* Bucket 0 contains strings ending at `depth` (already equal); recurse on 1..max_b */
        for (size_t b = (min_b == 0u ? 1u : min_b); b <= max_b; ++b) {
            size_t b_off      = ws.bin_start[b];
            size_t b_len      = ws.bin_start[b + 1u] - b_off;
            size_t next_depth = depth + 1u;
            if (b_len <= 1u) {
                continue;
            }
            if (b_len < BSORT_PRIV_STR_MIN_COUNT || next_depth >= BSORT_PRIV_STR_MAX_DEPTH) {
                bsort_pdqsort(
                    sub + b_off,
                    b_len,
                    sizeof(const char *),
                    bsort_priv_cstr_depth_cmp,
                    &next_depth);
            } else {
                err = bsort_priv_str_ws_push(&ws, cur.off + b_off, b_len, next_depth);
                if (err != BSORT_OK) {
                    bsort_priv_str_ws_destroy(&ws);
                    return err;
                }
            }
        }
    }

    bsort_priv_str_ws_destroy(&ws);
    return BSORT_OK;
}

typedef struct bsort_priv_str_proj_ctx {
    bsort_str_key_fn key_fn;
    void            *key_ctx;
    bsort_cmp_fn     tie_cmp;
    void            *tie_ctx;
    size_t           depth;
} bsort_priv_str_proj_ctx_t;

static int bsort_priv_str_proj_cmp(const void *a, const void *b, void *raw_ctx) {
    const bsort_priv_str_proj_ctx_t *pctx  = (const bsort_priv_str_proj_ctx_t *)raw_ctx;
    bsort_str_view_t                 va    = pctx->key_fn(a, pctx->key_ctx);
    bsort_str_view_t                 vb    = pctx->key_fn(b, pctx->key_ctx);
    size_t                           depth = pctx->depth;
    size_t                           off_a = (depth < va.len) ? depth : va.len;
    size_t                           off_b = (depth < vb.len) ? depth : vb.len;
    size_t                           rem_a = va.len - off_a;
    size_t                           rem_b = vb.len - off_b;
    size_t                           comm  = (rem_a < rem_b) ? rem_a : rem_b;

    if (comm > 0u) {
        int rc = memcmp(va.data + off_a, vb.data + off_b, comm);
        if (rc < 0) {
            return -1;
        }
        if (rc > 0) {
            return 1;
        }
    }
    if (rem_a < rem_b) {
        return -1;
    }
    if (rem_a > rem_b) {
        return 1;
    }
    return pctx->tie_cmp ? pctx->tie_cmp(a, b, pctx->tie_ctx) : 0;
}

static inline size_t bsort_priv_str_view_bucket(bsort_str_view_t v, size_t depth) {
    if (depth >= v.len || !v.data) {
        return 0u;
    }
    return (size_t)((unsigned char)v.data[depth]) + 1u;
}

BSORT_API bsort_err_t bsort_spreadsort_by_str(
    void            *base,
    size_t           count,
    size_t           elem_size,
    bsort_str_key_fn key_fn,
    void            *ctx,
    bsort_cmp_fn     tie_cmp,
    void            *tie_ctx,
    bsort_alloc_t   *alloc)
{
    bsort_priv_str_proj_ctx_t pctx;
    bsort_priv_str_ws_t       ws;
    bsort_err_t               err;
    uint8_t                  *bytes;

    if (elem_size == 0u || !key_fn) {
        return BSORT_ERR_INVALID_ARG;
    }
    if (count == 0u) {
        return BSORT_OK;
    }
    if (!base) {
        return BSORT_ERR_INVALID_ARG;
    }
    if (count == 1u) {
        return BSORT_OK;
    }

    pctx.key_fn  = key_fn;
    pctx.key_ctx = ctx;
    pctx.tie_cmp = tie_cmp;
    pctx.tie_ctx = tie_ctx;
    pctx.depth   = 0u;

    if (count < BSORT_PRIV_STR_MIN_COUNT) {
        return bsort_pdqsort(base, count, elem_size, bsort_priv_str_proj_cmp, &pctx);
    }

    err = bsort_priv_str_ws_init(&ws, alloc);
    if (err != BSORT_OK) {
        return err;
    }
    err = bsort_priv_str_ws_push(&ws, 0u, count, 0u);
    if (err != BSORT_OK) {
        bsort_priv_str_ws_destroy(&ws);
        return err;
    }

    bytes = (uint8_t *)base;

    while (ws.task_len > 0u) {
        bsort_priv_str_task_t cur   = ws.tasks[--ws.task_len];
        uint8_t              *sub   = bytes + cur.off * elem_size;
        size_t                len   = cur.len;
        size_t                depth = cur.depth;
        size_t                min_b = 0u;
        size_t                max_b = 0u;
        bool                  done  = false;
        size_t                acc;

        if (len < BSORT_PRIV_STR_MIN_COUNT || depth >= BSORT_PRIV_STR_MAX_DEPTH) {
            pctx.depth = depth;
            bsort_pdqsort(sub, len, elem_size, bsort_priv_str_proj_cmp, &pctx);
            continue;
        }

        while (depth < BSORT_PRIV_STR_MAX_DEPTH) {
            min_b = bsort_priv_str_view_bucket(key_fn(sub, ctx), depth);
            max_b = min_b;
            for (size_t i = 1u; i < len; ++i) {
                size_t b = bsort_priv_str_view_bucket(
                    key_fn(sub + i * elem_size, ctx), depth);
                if (b < min_b) {
                    min_b = b;
                } else if (b > max_b) {
                    max_b = b;
                }
            }
            if (min_b != max_b) {
                break;
            }
            if (min_b == 0u) {
                if (tie_cmp) {
                    bsort_pdqsort(sub, len, elem_size, tie_cmp, tie_ctx);
                }
                done = true;
                break;
            }
            depth++;
        }
        if (done) {
            continue;
        }
        if (depth >= BSORT_PRIV_STR_MAX_DEPTH) {
            pctx.depth = depth;
            bsort_pdqsort(sub, len, elem_size, bsort_priv_str_proj_cmp, &pctx);
            continue;
        }

        for (size_t b = min_b; b <= max_b; ++b) {
            ws.bin_cur[b] = 0u;
        }
        for (size_t i = 0u; i < len; ++i) {
            size_t b = bsort_priv_str_view_bucket(
                key_fn(sub + i * elem_size, ctx), depth);
            ws.bin_cur[b]++;
        }

        acc = 0u;
        for (size_t b = min_b; b <= max_b; ++b) {
            size_t cnt      = ws.bin_cur[b];
            ws.bin_start[b] = acc;
            ws.bin_cur[b]   = acc;
            acc            += cnt;
        }
        ws.bin_start[max_b + 1u] = len;

        for (size_t b = min_b; b <= max_b; ++b) {
            size_t b_end = ws.bin_start[b + 1u];
            while (ws.bin_cur[b] < b_end) {
                size_t   cur_slot = ws.bin_cur[b];
                uint8_t *slot_ptr = sub + cur_slot * elem_size;
                size_t   tb       = bsort_priv_str_view_bucket(key_fn(slot_ptr, ctx), depth);
                while (tb != b) {
                    size_t dst_slot = ws.bin_cur[tb]++;
                    bsort_priv_swap_bytes(
                        slot_ptr,
                        sub + dst_slot * elem_size,
                        elem_size);
                    tb = bsort_priv_str_view_bucket(key_fn(slot_ptr, ctx), depth);
                }
                ws.bin_cur[b]++;
            }
        }

        if (min_b == 0u && tie_cmp) {
            size_t b0_len = ws.bin_start[1];
            if (b0_len > 1u) {
                bsort_pdqsort(sub, b0_len, elem_size, tie_cmp, tie_ctx);
            }
        }

        for (size_t b = (min_b == 0u ? 1u : min_b); b <= max_b; ++b) {
            size_t b_off      = ws.bin_start[b];
            size_t b_len      = ws.bin_start[b + 1u] - b_off;
            size_t next_depth = depth + 1u;
            if (b_len <= 1u) {
                continue;
            }
            if (b_len < BSORT_PRIV_STR_MIN_COUNT || next_depth >= BSORT_PRIV_STR_MAX_DEPTH) {
                pctx.depth = next_depth;
                bsort_pdqsort(
                    sub + b_off * elem_size,
                    b_len,
                    elem_size,
                    bsort_priv_str_proj_cmp,
                    &pctx);
            } else {
                err = bsort_priv_str_ws_push(&ws, cur.off + b_off, b_len, next_depth);
                if (err != BSORT_OK) {
                    bsort_priv_str_ws_destroy(&ws);
                    return err;
                }
            }
        }
    }

    bsort_priv_str_ws_destroy(&ws);
    return BSORT_OK;
}
/* --- End bsort_spreadsort.c --- */

/* --- Begin bsort_parallel.c --- */
/*
 * bsort_parallel.c - Adaptive Stable `spinsort` & Multi-Threaded Parallel Sorts
 *
 * Implements:
 *   - `bsort_spinsort`: Adaptive natural-run stable merge sort (O(N) on
 *     sorted/reverse/nearly-sorted inputs, floor(N/2) auxiliary scratch buffer)
 *   - `bsort_block_indirect_sort`: Multi-threaded `pdqsort` chunk sort +
 *     low-memory O(P * B) parallel co-rank rotation block merge
 *   - `bsort_parallel_stable_sort`: Multi-threaded `spinsort` chunk sort +
 *     parallel exact co-ranked ping-pong stable merge
 */


#define BSORT_PRIV_SPIN_MIN_RUN      32u
#define BSORT_PRIV_SPIN_MAX_RUNS     80u
#define BSORT_PRIV_PAR_MAX_THREADS   64u
#define BSORT_PRIV_PAR_MIN_PER_THR   64u
#define BSORT_PRIV_PAR_AUTO_MIN      1024u
#define BSORT_PRIV_BLOCK_BUF_ELEMS   2048u

/* =========================================================================
 * 1. Binary Search & Co-Ranking Helpers (100% Stable Tie-Breaking)
 * ========================================================================= */

static size_t bsort_priv_lower_bound(
    const uint8_t *base,
    size_t         lo,
    size_t         hi,
    const uint8_t *key_ptr,
    size_t         elem_size,
    bsort_cmp_fn   cmp,
    void          *ctx)
{
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        if (cmp(base + mid * elem_size, key_ptr, ctx) < 0) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return lo;
}

static size_t bsort_priv_upper_bound(
    const uint8_t *base,
    size_t         lo,
    size_t         hi,
    const uint8_t *key_ptr,
    size_t         elem_size,
    bsort_cmp_fn   cmp,
    void          *ctx)
{
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        if (cmp(key_ptr, base + mid * elem_size, ctx) < 0) {
            hi = mid;
        } else {
            lo = mid + 1u;
        }
    }
    return lo;
}

/*
 * Exact O(log(min(len_a, len_b))) stable co-ranking:
 * Finds `ia` in `[max(0, out_k - len_b) .. min(len_a, out_k)]` and
 * `ib = out_k - ia` such that `A[0..ia)` and `B[0..ib)` form the exact first
 * `out_k` elements of the stable merge of `A[0..len_a)` and `B[0..len_b)`.
 */
static void bsort_priv_corank_stable(
    const uint8_t *run_a,
    size_t         len_a,
    const uint8_t *run_b,
    size_t         len_b,
    size_t         out_k,
    size_t         elem_size,
    bsort_cmp_fn   cmp,
    void          *ctx,
    size_t        *out_ia,
    size_t        *out_ib)
{
    size_t lo = (out_k > len_b) ? (out_k - len_b) : 0u;
    size_t hi = (out_k < len_a) ? out_k : len_a;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        size_t jb  = out_k - 1u - mid;
        if (cmp(run_b + jb * elem_size, run_a + mid * elem_size, ctx) >= 0) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    *out_ia = lo;
    *out_ib = out_k - lo;
}

/* =========================================================================
 * 2. Adaptive Stable Sort (`bsort_spinsort`)
 * ========================================================================= */

static void bsort_priv_binary_insert_sort(
    uint8_t     *base,
    size_t       lo,
    size_t       sorted_end,
    size_t       hi,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx)
{
    size_t i;
    if (sorted_end <= lo) {
        sorted_end = lo + 1u;
    }
    if (elem_size <= BSORT_PRIV_SWAP_CHUNK) {
        uint8_t tmp[BSORT_PRIV_SWAP_CHUNK];
        for (i = sorted_end; i < hi; ++i) {
            size_t ins;
            if (cmp(base + i * elem_size, base + (i - 1u) * elem_size, ctx) >= 0) {
                continue;
            }
            ins = bsort_priv_upper_bound(
                base, lo, i, base + i * elem_size, elem_size, cmp, ctx);
            memcpy(tmp, base + i * elem_size, elem_size);
            memmove(
                base + (ins + 1u) * elem_size,
                base + ins * elem_size,
                (i - ins) * elem_size);
            memcpy(base + ins * elem_size, tmp, elem_size);
        }
    } else {
        for (i = sorted_end; i < hi; ++i) {
            size_t ins;
            if (cmp(base + i * elem_size, base + (i - 1u) * elem_size, ctx) >= 0) {
                continue;
            }
            ins = bsort_priv_upper_bound(
                base, lo, i, base + i * elem_size, elem_size, cmp, ctx);
            for (size_t j = i; j > ins; --j) {
                bsort_priv_swap_bytes(
                    base + j * elem_size,
                    base + (j - 1u) * elem_size,
                    elem_size);
            }
        }
    }
}

/*
 * Scans natural run starting at `lo`:
 *   - Non-decreasing run: `cmp(a[k], a[k - 1]) >= 0`
 *   - Strictly decreasing run: `cmp(a[k], a[k - 1]) < 0`, reversed in-place
 *     (strict inequality guarantees 100% stability under reversal!)
 */
static size_t bsort_priv_next_natural_run(
    uint8_t     *base,
    size_t       lo,
    size_t       hi,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx)
{
    size_t run_hi = lo + 1u;
    if (run_hi >= hi) {
        return hi;
    }
    if (cmp(base + run_hi * elem_size, base + lo * elem_size, ctx) < 0) {
        run_hi++;
        while (run_hi < hi &&
               cmp(base + run_hi * elem_size, base + (run_hi - 1u) * elem_size, ctx) < 0)
        {
            run_hi++;
        }
        bsort_priv_reverse_range(base, lo, run_hi, elem_size);
    } else {
        run_hi++;
        while (run_hi < hi &&
               cmp(base + run_hi * elem_size, base + (run_hi - 1u) * elem_size, ctx) >= 0)
        {
            run_hi++;
        }
    }
    return run_hi;
}

/*
 * Merges adjacent sorted runs `[lo .. mid)` and `[mid .. hi)` stably in-place
 * using `aux` (capacity >= `min(mid - lo, hi - mid)` elements).
 */
static void bsort_priv_merge_with_half_buf(
    uint8_t     *base,
    size_t       lo,
    size_t       mid,
    size_t       hi,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx,
    uint8_t     *aux)
{
    size_t new_lo;
    size_t new_hi;
    size_t len1;
    size_t len2;

    if (lo >= mid || mid >= hi) {
        return;
    }
    if (cmp(base + mid * elem_size, base + (mid - 1u) * elem_size, ctx) >= 0) {
        return;
    }

    new_lo = bsort_priv_upper_bound(
        base, lo, mid, base + mid * elem_size, elem_size, cmp, ctx);
    new_hi = bsort_priv_lower_bound(
        base, mid, hi, base + (mid - 1u) * elem_size, elem_size, cmp, ctx);

    len1 = mid - new_lo;
    len2 = new_hi - mid;
    if (len1 == 0u || len2 == 0u) {
        return;
    }

    if (len1 <= len2) {
        size_t i = 0u;
        size_t j = mid;
        size_t d = new_lo;
        memcpy(aux, base + new_lo * elem_size, len1 * elem_size);
        while (i < len1 && j < new_hi) {
            if (cmp(base + j * elem_size, aux + i * elem_size, ctx) < 0) {
                memcpy(base + d * elem_size, base + j * elem_size, elem_size);
                j++;
            } else {
                memcpy(base + d * elem_size, aux + i * elem_size, elem_size);
                i++;
            }
            d++;
        }
        if (i < len1) {
            memcpy(base + d * elem_size, aux + i * elem_size, (len1 - i) * elem_size);
        }
    } else {
        size_t i = mid;
        size_t j = len2;
        size_t d = new_hi;
        memcpy(aux, base + mid * elem_size, len2 * elem_size);
        while (i > new_lo && j > 0u) {
            d--;
            if (cmp(aux + (j - 1u) * elem_size, base + (i - 1u) * elem_size, ctx) < 0) {
                memcpy(base + d * elem_size, base + (i - 1u) * elem_size, elem_size);
                i--;
            } else {
                memcpy(base + d * elem_size, aux + (j - 1u) * elem_size, elem_size);
                j--;
            }
        }
        if (j > 0u) {
            memcpy(base + new_lo * elem_size, aux, j * elem_size);
        }
    }
}

static size_t bsort_priv_compute_min_run(size_t n) {
    size_t r = 0u;
    while (n >= BSORT_PRIV_SPIN_MIN_RUN * 2u) {
        r |= (n & 1u);
        n >>= 1u;
    }
    return n + r;
}

/*
 * Core `spinsort` operating with a caller-supplied scratch buffer `aux`
 * of capacity >= `(count / 2)` elements.
 */
static void bsort_priv_spinsort_with_buf(
    uint8_t     *bytes,
    size_t       count,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx,
    uint8_t     *aux)
{
    size_t run_base[BSORT_PRIV_SPIN_MAX_RUNS];
    size_t run_len[BSORT_PRIV_SPIN_MAX_RUNS];
    size_t num_runs = 0u;
    size_t min_run;
    size_t cursor = 0u;

    if (count <= 1u) {
        return;
    }
    if (count <= BSORT_PRIV_SPIN_MIN_RUN) {
        size_t nat = bsort_priv_next_natural_run(bytes, 0u, count, elem_size, cmp, ctx);
        if (nat < count) {
            bsort_priv_binary_insert_sort(bytes, 0u, nat, count, elem_size, cmp, ctx);
        }
        return;
    }

    min_run = bsort_priv_compute_min_run(count);

    while (cursor < count) {
        size_t nat_end = bsort_priv_next_natural_run(
            bytes, cursor, count, elem_size, cmp, ctx);
        size_t rlen    = nat_end - cursor;

        if (rlen < min_run) {
            size_t force = (count - cursor < min_run) ? (count - cursor) : min_run;
            bsort_priv_binary_insert_sort(
                bytes, cursor, nat_end, cursor + force, elem_size, cmp, ctx);
            rlen = force;
        }

        run_base[num_runs] = cursor;
        run_len[num_runs]  = rlen;
        num_runs++;
        cursor += rlen;

        /* Maintain TimSort/SpinSort balanced run-stack invariants */
        while (num_runs > 1u) {
            size_t top = num_runs - 1u;
            bool   merge_needed = false;
            size_t m_idx        = top - 1u;

            if (num_runs >= 3u && run_len[top - 2u] <= run_len[top - 1u] + run_len[top]) {
                merge_needed = true;
                if (run_len[top - 2u] < run_len[top]) {
                    m_idx = top - 2u;
                }
            } else if (run_len[top - 1u] <= run_len[top]) {
                merge_needed = true;
            } else if (num_runs >= 4u &&
                       run_len[top - 3u] <= run_len[top - 2u] + run_len[top - 1u])
            {
                merge_needed = true;
                m_idx        = top - 2u;
            }

            if (!merge_needed) {
                break;
            }

            bsort_priv_merge_with_half_buf(
                bytes,
                run_base[m_idx],
                run_base[m_idx + 1u],
                run_base[m_idx + 1u] + run_len[m_idx + 1u],
                elem_size,
                cmp,
                ctx,
                aux);
            run_len[m_idx] += run_len[m_idx + 1u];
            if (m_idx + 2u == num_runs) {
                /* Merged top two runs */
            } else {
                run_base[m_idx + 1u] = run_base[m_idx + 2u];
                run_len[m_idx + 1u]  = run_len[m_idx + 2u];
            }
            num_runs--;
        }
    }

    while (num_runs > 1u) {
        size_t m_idx = num_runs - 2u;
        if (num_runs >= 3u && run_len[num_runs - 3u] < run_len[num_runs - 1u]) {
            m_idx = num_runs - 3u;
        }
        bsort_priv_merge_with_half_buf(
            bytes,
            run_base[m_idx],
            run_base[m_idx + 1u],
            run_base[m_idx + 1u] + run_len[m_idx + 1u],
            elem_size,
            cmp,
            ctx,
            aux);
        run_len[m_idx] += run_len[m_idx + 1u];
        if (m_idx + 2u < num_runs) {
            run_base[m_idx + 1u] = run_base[m_idx + 2u];
            run_len[m_idx + 1u]  = run_len[m_idx + 2u];
        }
        num_runs--;
    }
}

BSORT_API bsort_err_t bsort_spinsort(
    void          *base,
    size_t         count,
    size_t         elem_size,
    bsort_cmp_fn   cmp,
    void          *ctx,
    bsort_alloc_t *alloc)
{
    uint8_t       *bytes;
    size_t         first_run_end;
    size_t         half_elems;
    size_t         aux_bytes;
    bsort_alloc_t *a;
    uint8_t       *aux;

    if (elem_size == 0u || !cmp) {
        return BSORT_ERR_INVALID_ARG;
    }
    if (count == 0u) {
        return BSORT_OK;
    }
    if (!base) {
        return BSORT_ERR_INVALID_ARG;
    }
    if (count == 1u) {
        return BSORT_OK;
    }

    bytes = (uint8_t *)base;

    /* Fast path: single natural ascending or strictly-descending run -> O(N), 0 allocs */
    first_run_end = bsort_priv_next_natural_run(bytes, 0u, count, elem_size, cmp, ctx);
    if (first_run_end == count) {
        return BSORT_OK;
    }
    if (count <= BSORT_PRIV_SPIN_MIN_RUN) {
        bsort_priv_binary_insert_sort(bytes, 0u, first_run_end, count, elem_size, cmp, ctx);
        return BSORT_OK;
    }

    half_elems = count / 2u;
    if (bsort_priv_mul_overflow(half_elems, elem_size, &aux_bytes)) {
        return BSORT_ERR_OOM;
    }
    a   = bsort_priv_resolve_alloc(alloc);
    aux = (uint8_t *)bsort_priv_alloc(a, aux_bytes);
    if (!aux) {
        return BSORT_ERR_OOM;
    }

    bsort_priv_spinsort_with_buf(bytes, count, elem_size, cmp, ctx, aux);

    bsort_priv_free(a, aux, aux_bytes);
    return BSORT_OK;
}

/* =========================================================================
 * 3. POSIX Thread Pool with Generation Barrier Synchronization
 * ========================================================================= */

static size_t bsort_priv_resolve_threads(size_t requested, size_t count) {
    size_t hw = 4u;
    size_t nthr;
    if (requested == 1u) {
        return 1u;
    }
    if (requested == 0u) {
        if (count < BSORT_PRIV_PAR_AUTO_MIN) {
            return 1u;
        }
#if defined(_SC_NPROCESSORS_ONLN)
        {
            long detected = sysconf(_SC_NPROCESSORS_ONLN);
            if (detected > 0) {
                hw = (size_t)detected;
            }
        }
#endif
        nthr = hw;
    } else {
        nthr = requested;
    }
    if (nthr > BSORT_PRIV_PAR_MAX_THREADS) {
        nthr = BSORT_PRIV_PAR_MAX_THREADS;
    }
    if (count < nthr * BSORT_PRIV_PAR_MIN_PER_THR) {
        nthr = count / BSORT_PRIV_PAR_MIN_PER_THR;
        if (nthr < 1u) {
            nthr = 1u;
        }
    }
    return nthr;
}

typedef void (*bsort_priv_stage_fn)(size_t tid, size_t num_threads, void *stage_ctx);

struct bsort_priv_pool;

typedef struct bsort_priv_worker_arg {
    struct bsort_priv_pool *pool;
    size_t                  tid;
} bsort_priv_worker_arg_t;

typedef struct bsort_priv_pool {
    pthread_t               threads[BSORT_PRIV_PAR_MAX_THREADS];
    bsort_priv_worker_arg_t args[BSORT_PRIV_PAR_MAX_THREADS];
    size_t                  num_threads;
    size_t                  spawned;
    pthread_mutex_t         mtx;
    pthread_cond_t          cv_work;
    pthread_cond_t          cv_done;
    uint64_t                generation;
    size_t                  active_remaining;
    bool                    stop;
    bsort_priv_stage_fn     stage_fn;
    void                   *stage_ctx;
} bsort_priv_pool_t;

static void *bsort_priv_worker_entry(void *raw_arg) {
    bsort_priv_worker_arg_t *warg = (bsort_priv_worker_arg_t *)raw_arg;
    bsort_priv_pool_t       *pool = warg->pool;
    size_t                   tid  = warg->tid;
    uint64_t                 seen = 0u;

    for (;;) {
        bsort_priv_stage_fn fn;
        void               *sctx;

        pthread_mutex_lock(&pool->mtx);
        while (!pool->stop && pool->generation == seen) {
            pthread_cond_wait(&pool->cv_work, &pool->mtx);
        }
        if (pool->stop) {
            pthread_mutex_unlock(&pool->mtx);
            break;
        }
        seen = pool->generation;
        fn   = pool->stage_fn;
        sctx = pool->stage_ctx;
        pthread_mutex_unlock(&pool->mtx);

        fn(tid, pool->num_threads, sctx);

        pthread_mutex_lock(&pool->mtx);
        pool->active_remaining--;
        if (pool->active_remaining == 0u) {
            pthread_cond_signal(&pool->cv_done);
        }
        pthread_mutex_unlock(&pool->mtx);
    }
    return NULL;
}

static bsort_err_t bsort_priv_pool_init(bsort_priv_pool_t *pool, size_t num_threads) {
    memset(pool, 0, sizeof(*pool));
    pool->num_threads = num_threads;

    if (pthread_mutex_init(&pool->mtx, NULL) != 0) {
        return BSORT_ERR_THREAD;
    }
    if (pthread_cond_init(&pool->cv_work, NULL) != 0) {
        pthread_mutex_destroy(&pool->mtx);
        return BSORT_ERR_THREAD;
    }
    if (pthread_cond_init(&pool->cv_done, NULL) != 0) {
        pthread_cond_destroy(&pool->cv_work);
        pthread_mutex_destroy(&pool->mtx);
        return BSORT_ERR_THREAD;
    }

    for (size_t i = 1u; i < num_threads; ++i) {
        pool->args[i].pool = pool;
        pool->args[i].tid  = i;
        if (pthread_create(&pool->threads[i - 1u], NULL, bsort_priv_worker_entry, &pool->args[i]) != 0) {
            pthread_mutex_lock(&pool->mtx);
            pool->stop = true;
            pthread_cond_broadcast(&pool->cv_work);
            pthread_mutex_unlock(&pool->mtx);
            for (size_t j = 0u; j < pool->spawned; ++j) {
                pthread_join(pool->threads[j], NULL);
            }
            pthread_cond_destroy(&pool->cv_done);
            pthread_cond_destroy(&pool->cv_work);
            pthread_mutex_destroy(&pool->mtx);
            return BSORT_ERR_THREAD;
        }
        pool->spawned++;
    }
    return BSORT_OK;
}

static void bsort_priv_pool_exec(
    bsort_priv_pool_t  *pool,
    bsort_priv_stage_fn fn,
    void               *sctx)
{
    pthread_mutex_lock(&pool->mtx);
    pool->stage_fn         = fn;
    pool->stage_ctx        = sctx;
    pool->active_remaining = pool->num_threads - 1u;
    pool->generation++;
    pthread_cond_broadcast(&pool->cv_work);
    pthread_mutex_unlock(&pool->mtx);

    /* Caller executes thread 0 slice concurrently */
    fn(0u, pool->num_threads, sctx);

    pthread_mutex_lock(&pool->mtx);
    while (pool->active_remaining > 0u) {
        pthread_cond_wait(&pool->cv_done, &pool->mtx);
    }
    pthread_mutex_unlock(&pool->mtx);
}

static void bsort_priv_pool_destroy(bsort_priv_pool_t *pool) {
    pthread_mutex_lock(&pool->mtx);
    pool->stop = true;
    pthread_cond_broadcast(&pool->cv_work);
    pthread_mutex_unlock(&pool->mtx);

    for (size_t i = 0u; i < pool->spawned; ++i) {
        pthread_join(pool->threads[i], NULL);
    }
    pthread_cond_destroy(&pool->cv_done);
    pthread_cond_destroy(&pool->cv_work);
    pthread_mutex_destroy(&pool->mtx);
}

/* =========================================================================
 * 4. Multi-Threaded Stable Sort (`bsort_parallel_stable_sort`)
 * ========================================================================= */

typedef struct bsort_priv_pss_ctx {
    uint8_t     *bytes;
    uint8_t     *aux;
    size_t       count;
    size_t       elem_size;
    bsort_cmp_fn cmp;
    void        *user_ctx;
    size_t       chunk_off[BSORT_PRIV_PAR_MAX_THREADS + 1u];
    const uint8_t *merge_src;
    uint8_t       *merge_dst;
    size_t         merge_step;
} bsort_priv_pss_ctx_t;

static void bsort_priv_pss_sort_chunks_stage(
    size_t tid,
    size_t num_threads,
    void  *raw_ctx)
{
    bsort_priv_pss_ctx_t *pctx  = (bsort_priv_pss_ctx_t *)raw_ctx;
    size_t                c_lo  = pctx->chunk_off[tid];
    size_t                c_hi  = pctx->chunk_off[tid + 1u];
    size_t                c_len = c_hi - c_lo;
    (void)num_threads;
    if (c_len <= 1u) {
        return;
    }
    bsort_priv_spinsort_with_buf(
        pctx->bytes + c_lo * pctx->elem_size,
        c_len,
        pctx->elem_size,
        pctx->cmp,
        pctx->user_ctx,
        pctx->aux + c_lo * pctx->elem_size);
}

static void bsort_priv_seq_stable_merge_to_dst(
    const uint8_t *run_a,
    size_t         len_a,
    const uint8_t *run_b,
    size_t         len_b,
    uint8_t       *dst,
    size_t         elem_size,
    bsort_cmp_fn   cmp,
    void          *ctx)
{
    size_t ia = 0u;
    size_t ib = 0u;
    size_t d  = 0u;
    while (ia < len_a && ib < len_b) {
        if (cmp(run_b + ib * elem_size, run_a + ia * elem_size, ctx) < 0) {
            memcpy(dst + d * elem_size, run_b + ib * elem_size, elem_size);
            ib++;
        } else {
            memcpy(dst + d * elem_size, run_a + ia * elem_size, elem_size);
            ia++;
        }
        d++;
    }
    if (ia < len_a) {
        memcpy(dst + d * elem_size, run_a + ia * elem_size, (len_a - ia) * elem_size);
    } else if (ib < len_b) {
        memcpy(dst + d * elem_size, run_b + ib * elem_size, (len_b - ib) * elem_size);
    }
}

static void bsort_priv_pss_merge_round_stage(
    size_t tid,
    size_t num_threads,
    void  *raw_ctx)
{
    bsort_priv_pss_ctx_t *pctx      = (bsort_priv_pss_ctx_t *)raw_ctx;
    size_t                count     = pctx->count;
    size_t                es        = pctx->elem_size;
    size_t                step      = pctx->merge_step;
    const uint8_t        *src       = pctx->merge_src;
    uint8_t              *dst       = pctx->merge_dst;
    size_t                g_lo      = (tid * count) / num_threads;
    size_t                g_hi      = ((tid + 1u) * count) / num_threads;

    if (g_lo >= g_hi) {
        return;
    }

    for (size_t c = 0u; c < num_threads; c += 2u * step) {
        size_t c_mid  = (c + step < num_threads) ? (c + step) : num_threads;
        size_t c_end  = (c + 2u * step < num_threads) ? (c + 2u * step) : num_threads;
        size_t seg_lo = pctx->chunk_off[c];
        size_t seg_md = pctx->chunk_off[c_mid];
        size_t seg_hi = pctx->chunk_off[c_end];
        size_t sub_lo;
        size_t sub_hi;

        if (seg_hi <= g_lo || seg_lo >= g_hi) {
            continue;
        }
        sub_lo = (g_lo > seg_lo) ? g_lo : seg_lo;
        sub_hi = (g_hi < seg_hi) ? g_hi : seg_hi;
        if (sub_lo >= sub_hi) {
            continue;
        }

        if (seg_md >= seg_hi) {
            memcpy(
                dst + sub_lo * es,
                src + sub_lo * es,
                (sub_hi - sub_lo) * es);
        } else {
            size_t len_a = seg_md - seg_lo;
            size_t len_b = seg_hi - seg_md;
            size_t k0    = sub_lo - seg_lo;
            size_t k1    = sub_hi - seg_lo;
            size_t ia0;
            size_t ib0;
            size_t ia1;
            size_t ib1;

            bsort_priv_corank_stable(
                src + seg_lo * es, len_a,
                src + seg_md * es, len_b,
                k0, es, pctx->cmp, pctx->user_ctx,
                &ia0, &ib0);
            bsort_priv_corank_stable(
                src + seg_lo * es, len_a,
                src + seg_md * es, len_b,
                k1, es, pctx->cmp, pctx->user_ctx,
                &ia1, &ib1);

            bsort_priv_seq_stable_merge_to_dst(
                src + (seg_lo + ia0) * es, ia1 - ia0,
                src + (seg_md + ib0) * es, ib1 - ib0,
                dst + sub_lo * es,
                es, pctx->cmp, pctx->user_ctx);
        }
    }
}

static void bsort_priv_pss_copyback_stage(
    size_t tid,
    size_t num_threads,
    void  *raw_ctx)
{
    bsort_priv_pss_ctx_t *pctx = (bsort_priv_pss_ctx_t *)raw_ctx;
    size_t                g_lo = (tid * pctx->count) / num_threads;
    size_t                g_hi = ((tid + 1u) * pctx->count) / num_threads;
    if (g_hi > g_lo) {
        memcpy(
            pctx->bytes + g_lo * pctx->elem_size,
            pctx->aux + g_lo * pctx->elem_size,
            (g_hi - g_lo) * pctx->elem_size);
    }
}

BSORT_API bsort_err_t bsort_parallel_stable_sort(
    void          *base,
    size_t         count,
    size_t         elem_size,
    bsort_cmp_fn   cmp,
    void          *ctx,
    size_t         num_threads,
    bsort_alloc_t *alloc)
{
    size_t               nthr;
    size_t               aux_bytes;
    bsort_alloc_t       *a;
    uint8_t             *aux;
    bsort_priv_pool_t    pool;
    bsort_priv_pss_ctx_t pctx;
    bsort_err_t          err;
    uint8_t             *cur_src;
    uint8_t             *cur_dst;

    if (elem_size == 0u || !cmp) {
        return BSORT_ERR_INVALID_ARG;
    }
    if (count == 0u) {
        return BSORT_OK;
    }
    if (!base) {
        return BSORT_ERR_INVALID_ARG;
    }
    if (count == 1u) {
        return BSORT_OK;
    }

    nthr = bsort_priv_resolve_threads(num_threads, count);
    if (nthr <= 1u) {
        return bsort_spinsort(base, count, elem_size, cmp, ctx, alloc);
    }

    if (bsort_priv_mul_overflow(count, elem_size, &aux_bytes)) {
        return BSORT_ERR_OOM;
    }
    a   = bsort_priv_resolve_alloc(alloc);
    aux = (uint8_t *)bsort_priv_alloc(a, aux_bytes);
    if (!aux) {
        return BSORT_ERR_OOM;
    }

    err = bsort_priv_pool_init(&pool, nthr);
    if (err != BSORT_OK) {
        bsort_priv_free(a, aux, aux_bytes);
        return err;
    }

    memset(&pctx, 0, sizeof(pctx));
    pctx.bytes     = (uint8_t *)base;
    pctx.aux       = aux;
    pctx.count     = count;
    pctx.elem_size = elem_size;
    pctx.cmp       = cmp;
    pctx.user_ctx  = ctx;

    for (size_t t = 0u; t <= nthr; ++t) {
        pctx.chunk_off[t] = (t * count) / nthr;
    }

    /* Phase 1: Parallel chunk `spinsort` */
    bsort_priv_pool_exec(&pool, bsort_priv_pss_sort_chunks_stage, &pctx);

    /* Phase 2: Parallel exact co-ranked ping-pong stable merge rounds */
    cur_src = pctx.bytes;
    cur_dst = pctx.aux;
    for (size_t step = 1u; step < nthr; step *= 2u) {
        uint8_t *tmp_buf;
        pctx.merge_src  = cur_src;
        pctx.merge_dst  = cur_dst;
        pctx.merge_step = step;
        bsort_priv_pool_exec(&pool, bsort_priv_pss_merge_round_stage, &pctx);
        tmp_buf = cur_src;
        cur_src = cur_dst;
        cur_dst = tmp_buf;
    }

    if (cur_src != pctx.bytes) {
        bsort_priv_pool_exec(&pool, bsort_priv_pss_copyback_stage, &pctx);
    }

    bsort_priv_pool_destroy(&pool);
    bsort_priv_free(a, aux, aux_bytes);
    return BSORT_OK;
}

/* =========================================================================
 * 5. Multi-Threaded Low-Memory Sort (`bsort_block_indirect_sort`)
 *
 * Mirrors Francisco Jose Tapia's `boost::sort::block_indirect_sort` profile:
 *   - Phase 1: Parallel `bsort_pdqsort` across `P` disjoint chunks.
 *   - Phase 2: Low-memory O(P * B) parallel co-rank rotation split +
 *     per-thread block-buffered SymMerge (avoids O(N) auxiliary buffer!).
 * ========================================================================= */

#define BSORT_PRIV_BIS_MAX_TASKS (BSORT_PRIV_PAR_MAX_THREADS * 4u)

typedef struct bsort_priv_merge_task {
    size_t lo;
    size_t mid;
    size_t hi;
} bsort_priv_merge_task_t;

typedef struct bsort_priv_bis_ctx {
    uint8_t                *bytes;
    uint8_t                *block_scratch;
    size_t                  per_thr_elems;
    size_t                  count;
    size_t                  elem_size;
    bsort_cmp_fn            cmp;
    void                   *user_ctx;
    size_t                  chunk_off[BSORT_PRIV_PAR_MAX_THREADS + 1u];
    bsort_priv_merge_task_t tasks_a[BSORT_PRIV_BIS_MAX_TASKS];
    bsort_priv_merge_task_t tasks_b[BSORT_PRIV_BIS_MAX_TASKS];
    bsort_priv_merge_task_t *cur_tasks;
    bsort_priv_merge_task_t *next_tasks;
    size_t                   num_tasks;
} bsort_priv_bis_ctx_t;

/*
 * Iterative/bounded-depth SymMerge using a small fixed block buffer of
 * `buf_cap` elements (`O(B)` auxiliary space).
 */
static void bsort_priv_symmerge_buffered(
    uint8_t     *bytes,
    size_t       lo,
    size_t       mid,
    size_t       hi,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx,
    uint8_t     *buf,
    size_t       buf_cap)
{
    bsort_priv_merge_task_t stack[64];
    size_t                  sp = 0u;

    stack[sp].lo  = lo;
    stack[sp].mid = mid;
    stack[sp].hi  = hi;
    sp++;

    while (sp > 0u) {
        bsort_priv_merge_task_t t = stack[--sp];
        size_t                  len1;
        size_t                  len2;

        if (t.lo >= t.mid || t.mid >= t.hi) {
            continue;
        }
        if (cmp(bytes + t.mid * elem_size, bytes + (t.mid - 1u) * elem_size, ctx) >= 0) {
            continue;
        }

        t.lo = bsort_priv_upper_bound(
            bytes, t.lo, t.mid, bytes + t.mid * elem_size, elem_size, cmp, ctx);
        t.hi = bsort_priv_lower_bound(
            bytes, t.mid, t.hi, bytes + (t.mid - 1u) * elem_size, elem_size, cmp, ctx);

        len1 = t.mid - t.lo;
        len2 = t.hi - t.mid;
        if (len1 == 0u || len2 == 0u) {
            continue;
        }

        if ((len1 <= len2 && len1 <= buf_cap) || (len2 < len1 && len2 <= buf_cap)) {
            bsort_priv_merge_with_half_buf(
                bytes, t.lo, t.mid, t.hi, elem_size, cmp, ctx, buf);
            continue;
        }

        if (len1 == 1u && len2 == 1u) {
            bsort_priv_swap_bytes(
                bytes + t.lo * elem_size,
                bytes + t.mid * elem_size,
                elem_size);
            continue;
        }

        /* Co-rank midpoint split + zero-allocation block rotation */
        {
            size_t half_k = (len1 + len2) / 2u;
            size_t ia;
            size_t ib;
            size_t split_pos;

            bsort_priv_corank_stable(
                bytes + t.lo * elem_size,  len1,
                bytes + t.mid * elem_size, len2,
                half_k, elem_size, cmp, ctx,
                &ia, &ib);

            bsort_priv_rotate_range(bytes, t.lo + ia, t.mid, t.mid + ib, elem_size);
            split_pos = t.lo + half_k;

            if (sp + 2u <= 64u) {
                stack[sp].lo  = split_pos;
                stack[sp].mid = split_pos + (len1 - ia);
                stack[sp].hi  = t.hi;
                sp++;

                stack[sp].lo  = t.lo;
                stack[sp].mid = t.lo + ia;
                stack[sp].hi  = split_pos;
                sp++;
            } else {
                /* Fallback pure rotation if stack cap ever reached */
                bsort_priv_symmerge_buffered(
                    bytes, t.lo, t.lo + ia, split_pos,
                    elem_size, cmp, ctx, buf, buf_cap);
                bsort_priv_symmerge_buffered(
                    bytes, split_pos, split_pos + (len1 - ia), t.hi,
                    elem_size, cmp, ctx, buf, buf_cap);
            }
        }
    }
}

static void bsort_priv_bis_pdqsort_stage(
    size_t tid,
    size_t num_threads,
    void  *raw_ctx)
{
    bsort_priv_bis_ctx_t *bctx  = (bsort_priv_bis_ctx_t *)raw_ctx;
    size_t                c_lo  = bctx->chunk_off[tid];
    size_t                c_hi  = bctx->chunk_off[tid + 1u];
    size_t                c_len = c_hi - c_lo;
    (void)num_threads;
    if (c_len <= 1u) {
        return;
    }
    bsort_pdqsort(
        bctx->bytes + c_lo * bctx->elem_size,
        c_len,
        bctx->elem_size,
        bctx->cmp,
        bctx->user_ctx);
}

/*
 * Splits each disjoint merge task `cur_tasks[i]` (`0 .. num_tasks - 1`) in
 * parallel into two equal-sized disjoint sub-tasks `next_tasks[2*i]` and
 * `next_tasks[2*i + 1]` via co-rank midpoint rotation.
 */
static void bsort_priv_bis_split_tasks_stage(
    size_t tid,
    size_t num_threads,
    void  *raw_ctx)
{
    bsort_priv_bis_ctx_t *bctx = (bsort_priv_bis_ctx_t *)raw_ctx;
    size_t                es   = bctx->elem_size;

    for (size_t idx = tid; idx < bctx->num_tasks; idx += num_threads) {
        bsort_priv_merge_task_t t    = bctx->cur_tasks[idx];
        size_t                  len1 = (t.mid > t.lo) ? (t.mid - t.lo) : 0u;
        size_t                  len2 = (t.hi > t.mid) ? (t.hi - t.mid) : 0u;

        if (len1 == 0u || len2 == 0u) {
            bctx->next_tasks[2u * idx]      = t;
            bctx->next_tasks[2u * idx + 1u].lo  = t.hi;
            bctx->next_tasks[2u * idx + 1u].mid = t.hi;
            bctx->next_tasks[2u * idx + 1u].hi  = t.hi;
        } else {
            size_t half_k = (len1 + len2) / 2u;
            size_t ia;
            size_t ib;
            size_t split_pos;

            bsort_priv_corank_stable(
                bctx->bytes + t.lo * es,  len1,
                bctx->bytes + t.mid * es, len2,
                half_k, es, bctx->cmp, bctx->user_ctx,
                &ia, &ib);

            bsort_priv_rotate_range(bctx->bytes, t.lo + ia, t.mid, t.mid + ib, es);
            split_pos = t.lo + half_k;

            bctx->next_tasks[2u * idx].lo  = t.lo;
            bctx->next_tasks[2u * idx].mid = t.lo + ia;
            bctx->next_tasks[2u * idx].hi  = split_pos;

            bctx->next_tasks[2u * idx + 1u].lo  = split_pos;
            bctx->next_tasks[2u * idx + 1u].mid = split_pos + (len1 - ia);
            bctx->next_tasks[2u * idx + 1u].hi  = t.hi;
        }
    }
}

static void bsort_priv_bis_leaf_merge_stage(
    size_t tid,
    size_t num_threads,
    void  *raw_ctx)
{
    bsort_priv_bis_ctx_t *bctx    = (bsort_priv_bis_ctx_t *)raw_ctx;
    uint8_t              *thr_buf = bctx->block_scratch +
                                    (tid * bctx->per_thr_elems * bctx->elem_size);

    for (size_t idx = tid; idx < bctx->num_tasks; idx += num_threads) {
        bsort_priv_merge_task_t t = bctx->cur_tasks[idx];
        bsort_priv_symmerge_buffered(
            bctx->bytes,
            t.lo,
            t.mid,
            t.hi,
            bctx->elem_size,
            bctx->cmp,
            bctx->user_ctx,
            thr_buf,
            bctx->per_thr_elems);
    }
}

BSORT_API bsort_err_t bsort_block_indirect_sort(
    void          *base,
    size_t         count,
    size_t         elem_size,
    bsort_cmp_fn   cmp,
    void          *ctx,
    size_t         num_threads,
    bsort_alloc_t *alloc)
{
    size_t               nthr;
    size_t               per_thr_elems;
    size_t               total_buf_elems;
    size_t               scratch_bytes;
    bsort_alloc_t       *a;
    uint8_t             *scratch;
    bsort_priv_pool_t    pool;
    bsort_priv_bis_ctx_t bctx;
    bsort_err_t          err;

    if (elem_size == 0u || !cmp) {
        return BSORT_ERR_INVALID_ARG;
    }
    if (count == 0u) {
        return BSORT_OK;
    }
    if (!base) {
        return BSORT_ERR_INVALID_ARG;
    }
    if (count == 1u) {
        return BSORT_OK;
    }

    nthr = bsort_priv_resolve_threads(num_threads, count);
    if (nthr <= 1u) {
        return bsort_pdqsort(base, count, elem_size, cmp, ctx);
    }

    per_thr_elems = BSORT_PRIV_BLOCK_BUF_ELEMS;
    if (per_thr_elems > (count / nthr) + 1u) {
        per_thr_elems = (count / nthr) + 1u;
    }
    if (bsort_priv_mul_overflow(nthr, per_thr_elems, &total_buf_elems) ||
        bsort_priv_mul_overflow(total_buf_elems, elem_size, &scratch_bytes))
    {
        return BSORT_ERR_OOM;
    }

    a       = bsort_priv_resolve_alloc(alloc);
    scratch = (uint8_t *)bsort_priv_alloc(a, scratch_bytes);
    if (!scratch) {
        return BSORT_ERR_OOM;
    }

    err = bsort_priv_pool_init(&pool, nthr);
    if (err != BSORT_OK) {
        bsort_priv_free(a, scratch, scratch_bytes);
        return err;
    }

    memset(&bctx, 0, sizeof(bctx));
    bctx.bytes         = (uint8_t *)base;
    bctx.block_scratch = scratch;
    bctx.per_thr_elems = per_thr_elems;
    bctx.count         = count;
    bctx.elem_size     = elem_size;
    bctx.cmp           = cmp;
    bctx.user_ctx      = ctx;

    for (size_t t = 0u; t <= nthr; ++t) {
        bctx.chunk_off[t] = (t * count) / nthr;
    }

    /* Phase 1: Parallel chunk `pdqsort` */
    bsort_priv_pool_exec(&pool, bsort_priv_bis_pdqsort_stage, &bctx);

    /* Phase 2: Low-memory O(P * B) parallel co-rank rotation block merge */
    for (size_t step = 1u; step < nthr; step *= 2u) {
        size_t ntasks = 0u;
        bctx.cur_tasks  = bctx.tasks_a;
        bctx.next_tasks = bctx.tasks_b;

        for (size_t c = 0u; c + step < nthr; c += 2u * step) {
            size_t c_mid = c + step;
            size_t c_end = (c + 2u * step < nthr) ? (c + 2u * step) : nthr;
            bctx.cur_tasks[ntasks].lo  = bctx.chunk_off[c];
            bctx.cur_tasks[ntasks].mid = bctx.chunk_off[c_mid];
            bctx.cur_tasks[ntasks].hi  = bctx.chunk_off[c_end];
            ntasks++;
        }
        bctx.num_tasks = ntasks;

        /* Subdivide tasks in parallel until all `nthr` threads are saturated */
        while (bctx.num_tasks > 0u &&
               bctx.num_tasks < nthr &&
               (bctx.num_tasks * 2u) <= BSORT_PRIV_BIS_MAX_TASKS)
        {
            bsort_priv_merge_task_t *sw_tasks;
            bsort_priv_pool_exec(&pool, bsort_priv_bis_split_tasks_stage, &bctx);
            sw_tasks        = bctx.cur_tasks;
            bctx.cur_tasks  = bctx.next_tasks;
            bctx.next_tasks = sw_tasks;
            bctx.num_tasks *= 2u;
        }

        if (bctx.num_tasks > 0u) {
            bsort_priv_pool_exec(&pool, bsort_priv_bis_leaf_merge_stage, &bctx);
        }
    }

    bsort_priv_pool_destroy(&pool);
    bsort_priv_free(a, scratch, scratch_bytes);
    return BSORT_OK;
}
/* --- End bsort_parallel.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BSORT_IMPLEMENTATION_INCLUDED */
#endif /* BSORT_IMPLEMENTATION */
