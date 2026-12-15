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
