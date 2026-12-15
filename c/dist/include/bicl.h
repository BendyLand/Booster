/*
 * single_header/bicl.h - Single-Header Pure C11 Boost.ICL Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BICL_IMPLEMENTATION
 *       #include "bicl.h"
 *     In all other files:
 *       #include "bicl.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BICL_HEADER_ONLY
 *       #include "bicl.h"
 */
#ifdef BICL_HEADER_ONLY
#  ifndef BICL_STATIC
#    define BICL_STATIC
#  endif
#  ifndef BICL_IMPLEMENTATION
#    define BICL_IMPLEMENTATION
#  endif
#endif

/*
 * bicl.h - Pure C11 Port of Boost.ICL (Interval Container Library)
 *
 * Zero-dependency ISO C11 implementation providing:
 *   1. Discrete int64_t half-open [lower, upper) intervals (bicl_interval_t)
 *      with constructors for right-open [a, b), closed [a, b], left-open (a, b],
 *      and open (a, b) bounds, containment, intersection, touching, hull, and length.
 *   2. Three Boost.ICL Interval Set Semantics (O(log n) binary-searched storage):
 *      - bicl_interval_set_t          (Joining/Coalescing overlapping & touching)
 *      - bicl_separate_interval_set_t (Merges overlaps, preserves touching boundaries)
 *      - bicl_split_interval_set_t    (Splits overlaps, preserves all boundaries)
 *   3. Aggregate-on-Overlap Interval Map (bicl_interval_map_t):
 *      - Disjoint [lower, upper) -> int64_t segments with additive += / -=
 *        aggregation by default, custom combine callbacks, identity absorption,
 *        and automatic coalescing of adjacent equal-valued segments.
 */

#ifndef BICL_H_INCLUDED
#define BICL_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BICL_API
#  if defined(BICL_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BICL_API static __attribute__((unused))
#    else
#      define BICL_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BICL_SHARED_BUILD)
#      define BICL_API __declspec(dllexport)
#    elif defined(BICL_SHARED)
#      define BICL_API __declspec(dllimport)
#    else
#      define BICL_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BICL_API __attribute__((visibility("default")))
#  else
#    define BICL_API
#  endif
#endif

/* -------------------------------------------------------------------------
 * Shared Zero-Dependency Allocator Callback Struct (booster_alloc_t)
 * ------------------------------------------------------------------------- */
#ifndef BOOSTER_ALLOC_T_DEFINED
#define BOOSTER_ALLOC_T_DEFINED
typedef struct booster_alloc {
    void *(*alloc_fn)(size_t bytes, size_t align, void *ctx);
    void  (*free_fn)(void *ptr, size_t bytes, size_t align, void *ctx);
    void *ctx;
} booster_alloc_t;
#endif

typedef booster_alloc_t bicl_alloc_t;

BICL_API bicl_alloc_t *bicl_default_alloc(void);

/* -------------------------------------------------------------------------
 * Error Codes
 * ------------------------------------------------------------------------- */
typedef enum bicl_err {
    BICL_OK = 0,
    BICL_ERR_INVALID_ARG,
    BICL_ERR_OOM,
    BICL_ERR_OUT_OF_RANGE
} bicl_err_t;

BICL_API const char *bicl_err_str(bicl_err_t err);

/* =========================================================================
 * 1. Discrete Half-Open [lower, upper) Intervals (bicl_interval_t)
 * ========================================================================= */
typedef struct bicl_interval {
    int64_t lower;
    int64_t upper;
} bicl_interval_t;

typedef struct bicl_interval_slice {
    const bicl_interval_t *items;
    size_t                 count;
    size_t                 first_index;
} bicl_interval_slice_t;

BICL_API bicl_interval_t bicl_ival_empty(void);
BICL_API bicl_interval_t bicl_ival_right_open(int64_t lower, int64_t upper);
BICL_API bicl_interval_t bicl_ival_closed(int64_t lower, int64_t upper);
BICL_API bicl_interval_t bicl_ival_left_open(int64_t lower, int64_t upper);
BICL_API bicl_interval_t bicl_ival_open(int64_t lower, int64_t upper);

BICL_API bool            bicl_ival_is_empty(bicl_interval_t iv);
BICL_API bool            bicl_ival_equal(bicl_interval_t a, bicl_interval_t b);
BICL_API bool            bicl_ival_contains_point(bicl_interval_t iv, int64_t x);
BICL_API bool            bicl_ival_contains(bicl_interval_t outer, bicl_interval_t inner);
BICL_API bool            bicl_ival_intersects(bicl_interval_t a, bicl_interval_t b);
BICL_API bool            bicl_ival_touches(bicl_interval_t a, bicl_interval_t b);
BICL_API bicl_interval_t bicl_ival_intersect(bicl_interval_t a, bicl_interval_t b);
BICL_API bicl_interval_t bicl_ival_hull(bicl_interval_t a, bicl_interval_t b);
BICL_API uint64_t        bicl_ival_length(bicl_interval_t iv);

/* =========================================================================
 * 2. Interval Sets: Joining, Separate, and Split Semantics
 * ========================================================================= */

/* 2A. Joining / Coalescing Interval Set (boost::icl::interval_set) */
typedef struct bicl_interval_set {
    bicl_interval_t *data;
    size_t           count;
    size_t           cap;
    bicl_alloc_t    *alloc;
} bicl_interval_set_t;

/* 2B. Separate Interval Set (boost::icl::separate_interval_set) */
typedef struct bicl_separate_interval_set {
    bicl_interval_t *data;
    size_t           count;
    size_t           cap;
    bicl_alloc_t    *alloc;
} bicl_separate_interval_set_t;

/* 2C. Split Interval Set (boost::icl::split_interval_set) */
typedef struct bicl_split_interval_set {
    bicl_interval_t *data;
    size_t           count;
    size_t           cap;
    bicl_alloc_t    *alloc;
} bicl_split_interval_set_t;

/* Read-only view across any of the three interval set containers */
typedef struct bicl_set_view {
    const bicl_interval_t *data;
    size_t                 count;
} bicl_set_view_t;

/* Iterator for interval sets */
typedef struct bicl_set_iter {
    const bicl_interval_t *data;
    size_t                 count;
    size_t                 index;
} bicl_set_iter_t;

BICL_API bicl_set_view_t bicl_view_iset(const bicl_interval_set_t *s);
BICL_API bicl_set_view_t bicl_view_sep_set(const bicl_separate_interval_set_t *s);
BICL_API bicl_set_view_t bicl_view_split_set(const bicl_split_interval_set_t *s);

BICL_API bicl_set_iter_t bicl_set_iter_begin(bicl_set_view_t view);
BICL_API bool            bicl_set_iter_next(bicl_set_iter_t *it, bicl_interval_t *out_iv);

/* Cross-container elementwise equality & subset queries */
BICL_API bool bicl_set_element_equal(bicl_set_view_t a, bicl_set_view_t b);
BICL_API bool bicl_set_contains_set(bicl_set_view_t super_set, bicl_set_view_t sub_set);

/* --- Joining Interval Set (bicl_interval_set_t) --- */
BICL_API void                  bicl_iset_init(bicl_interval_set_t *s, bicl_alloc_t *alloc);
BICL_API void                  bicl_iset_destroy(bicl_interval_set_t *s);
BICL_API void                  bicl_iset_clear(bicl_interval_set_t *s);
BICL_API bicl_err_t            bicl_iset_add(bicl_interval_set_t *s, bicl_interval_t iv);
BICL_API bicl_err_t            bicl_iset_subtract(bicl_interval_set_t *s, bicl_interval_t iv);
BICL_API bool                  bicl_iset_contains_point(const bicl_interval_set_t *s, int64_t x);
BICL_API bool                  bicl_iset_contains_interval(const bicl_interval_set_t *s, bicl_interval_t iv);
BICL_API bool                  bicl_iset_intersects_interval(const bicl_interval_set_t *s, bicl_interval_t iv);
BICL_API bicl_interval_slice_t bicl_iset_find_overlapping(const bicl_interval_set_t *s, bicl_interval_t query);
BICL_API size_t                bicl_iset_iterative_size(const bicl_interval_set_t *s);
BICL_API uint64_t              bicl_iset_cardinality(const bicl_interval_set_t *s);
BICL_API bicl_interval_t       bicl_iset_hull(const bicl_interval_set_t *s);
BICL_API bicl_err_t            bicl_iset_intersect_with(bicl_interval_set_t *s, const bicl_interval_set_t *other);
BICL_API bicl_err_t            bicl_iset_intersect_interval(bicl_interval_set_t *s, bicl_interval_t iv);
BICL_API bicl_err_t            bicl_iset_symmetric_difference(bicl_interval_set_t *s, const bicl_interval_set_t *other);
BICL_API bicl_err_t            bicl_iset_flip_interval(bicl_interval_set_t *s, bicl_interval_t iv);
BICL_API bool                  bicl_iset_equal(const bicl_interval_set_t *a, const bicl_interval_set_t *b);
BICL_API bicl_interval_t       bicl_iset_at(const bicl_interval_set_t *s, size_t idx);

/* --- Separate Interval Set (bicl_separate_interval_set_t) --- */
BICL_API void                  bicl_sep_set_init(bicl_separate_interval_set_t *s, bicl_alloc_t *alloc);
BICL_API void                  bicl_sep_set_destroy(bicl_separate_interval_set_t *s);
BICL_API void                  bicl_sep_set_clear(bicl_separate_interval_set_t *s);
BICL_API bicl_err_t            bicl_sep_set_add(bicl_separate_interval_set_t *s, bicl_interval_t iv);
BICL_API bicl_err_t            bicl_sep_set_subtract(bicl_separate_interval_set_t *s, bicl_interval_t iv);
BICL_API bool                  bicl_sep_set_contains_point(const bicl_separate_interval_set_t *s, int64_t x);
BICL_API bool                  bicl_sep_set_contains_interval(const bicl_separate_interval_set_t *s, bicl_interval_t iv);
BICL_API bool                  bicl_sep_set_intersects_interval(const bicl_separate_interval_set_t *s, bicl_interval_t iv);
BICL_API bicl_interval_slice_t bicl_sep_set_find_overlapping(const bicl_separate_interval_set_t *s, bicl_interval_t query);
BICL_API size_t                bicl_sep_set_iterative_size(const bicl_separate_interval_set_t *s);
BICL_API uint64_t              bicl_sep_set_cardinality(const bicl_separate_interval_set_t *s);
BICL_API bicl_interval_t       bicl_sep_set_hull(const bicl_separate_interval_set_t *s);
BICL_API bicl_err_t            bicl_sep_set_intersect_with(bicl_separate_interval_set_t *s, const bicl_separate_interval_set_t *other);
BICL_API bicl_err_t            bicl_sep_set_intersect_interval(bicl_separate_interval_set_t *s, bicl_interval_t iv);
BICL_API bicl_err_t            bicl_sep_set_symmetric_difference(bicl_separate_interval_set_t *s, const bicl_separate_interval_set_t *other);
BICL_API bicl_err_t            bicl_sep_set_flip_interval(bicl_separate_interval_set_t *s, bicl_interval_t iv);
BICL_API bool                  bicl_sep_set_equal(const bicl_separate_interval_set_t *a, const bicl_separate_interval_set_t *b);
BICL_API bicl_interval_t       bicl_sep_set_at(const bicl_separate_interval_set_t *s, size_t idx);

/* --- Split Interval Set (bicl_split_interval_set_t) --- */
BICL_API void                  bicl_split_set_init(bicl_split_interval_set_t *s, bicl_alloc_t *alloc);
BICL_API void                  bicl_split_set_destroy(bicl_split_interval_set_t *s);
BICL_API void                  bicl_split_set_clear(bicl_split_interval_set_t *s);
BICL_API bicl_err_t            bicl_split_set_add(bicl_split_interval_set_t *s, bicl_interval_t iv);
BICL_API bicl_err_t            bicl_split_set_subtract(bicl_split_interval_set_t *s, bicl_interval_t iv);
BICL_API bool                  bicl_split_set_contains_point(const bicl_split_interval_set_t *s, int64_t x);
BICL_API bool                  bicl_split_set_contains_interval(const bicl_split_interval_set_t *s, bicl_interval_t iv);
BICL_API bool                  bicl_split_set_intersects_interval(const bicl_split_interval_set_t *s, bicl_interval_t iv);
BICL_API bicl_interval_slice_t bicl_split_set_find_overlapping(const bicl_split_interval_set_t *s, bicl_interval_t query);
BICL_API size_t                bicl_split_set_iterative_size(const bicl_split_interval_set_t *s);
BICL_API uint64_t              bicl_split_set_cardinality(const bicl_split_interval_set_t *s);
BICL_API bicl_interval_t       bicl_split_set_hull(const bicl_split_interval_set_t *s);
BICL_API bicl_err_t            bicl_split_set_intersect_with(bicl_split_interval_set_t *s, const bicl_split_interval_set_t *other);
BICL_API bicl_err_t            bicl_split_set_intersect_interval(bicl_split_interval_set_t *s, bicl_interval_t iv);
BICL_API bicl_err_t            bicl_split_set_symmetric_difference(bicl_split_interval_set_t *s, const bicl_split_interval_set_t *other);
BICL_API bicl_err_t            bicl_split_set_flip_interval(bicl_split_interval_set_t *s, bicl_interval_t iv);
BICL_API bool                  bicl_split_set_equal(const bicl_split_interval_set_t *a, const bicl_split_interval_set_t *b);
BICL_API bicl_interval_t       bicl_split_set_at(const bicl_split_interval_set_t *s, size_t idx);

/* =========================================================================
 * 3. Aggregate-on-Overlap Interval Map (bicl_interval_map_t)
 * ========================================================================= */
typedef struct bicl_map_segment {
    bicl_interval_t interval;
    int64_t         value;
} bicl_map_segment_t;

typedef struct bicl_map_slice {
    const bicl_map_segment_t *items;
    size_t                    count;
    size_t                    first_index;
} bicl_map_slice_t;

typedef struct bicl_map_iter {
    const bicl_map_segment_t *data;
    size_t                    count;
    size_t                    index;
} bicl_map_iter_t;

typedef int64_t (*bicl_combine_fn)(int64_t current, int64_t delta, void *user_ctx);

typedef enum bicl_map_traits {
    BICL_MAP_PARTIAL_ABSORBER = 0, /* Default: absorbs identity, subtract ignores unmapped gaps */
    BICL_MAP_PARTIAL_ENRICHER = 1, /* Retains identity segments, subtract ignores unmapped gaps */
    BICL_MAP_TOTAL_ABSORBER   = 2, /* Absorbs identity, subtract combines identity on gaps      */
    BICL_MAP_TOTAL_ENRICHER   = 3  /* Retains identity segments, subtract combines on gaps      */
} bicl_map_traits_t;

typedef struct bicl_interval_map {
    bicl_map_segment_t *data;
    size_t              count;
    size_t              cap;
    bicl_combine_fn     add_fn;
    bicl_combine_fn     sub_fn;
    int64_t             identity;
    bicl_map_traits_t   traits;
    void               *user_ctx;
    bicl_alloc_t       *alloc;
} bicl_interval_map_t;

/* Initializes an additive (+= / -=) interval map with identity = 0 and partial_absorber traits */
BICL_API void bicl_imap_init(bicl_interval_map_t *m, bicl_alloc_t *alloc);

/* Initializes an interval map with custom combine callbacks, identity value, and Boost.ICL traits */
BICL_API void bicl_imap_init_custom(
    bicl_interval_map_t *m,
    bicl_combine_fn      add_fn,
    bicl_combine_fn      sub_fn,
    int64_t              identity,
    bicl_map_traits_t    traits,
    void                *user_ctx,
    bicl_alloc_t        *alloc);

BICL_API void               bicl_imap_destroy(bicl_interval_map_t *m);
BICL_API void               bicl_imap_clear(bicl_interval_map_t *m);
BICL_API bicl_err_t         bicl_imap_add(bicl_interval_map_t *m, bicl_interval_t iv, int64_t val);
BICL_API bicl_err_t         bicl_imap_subtract(bicl_interval_map_t *m, bicl_interval_t iv, int64_t val);
BICL_API bicl_err_t         bicl_imap_set(bicl_interval_map_t *m, bicl_interval_t iv, int64_t val);
BICL_API bicl_err_t         bicl_imap_erase(bicl_interval_map_t *m, bicl_interval_t iv);
BICL_API bool               bicl_imap_query_point(const bicl_interval_map_t *m, int64_t x, int64_t *out_val);
BICL_API bool               bicl_imap_contains_point(const bicl_interval_map_t *m, int64_t x);
BICL_API bool               bicl_imap_intersects_interval(const bicl_interval_map_t *m, bicl_interval_t query);
BICL_API bicl_map_slice_t   bicl_imap_overlap_range(const bicl_interval_map_t *m, bicl_interval_t query);
BICL_API size_t             bicl_imap_iterative_size(const bicl_interval_map_t *m);
BICL_API uint64_t           bicl_imap_cardinality(const bicl_interval_map_t *m);
BICL_API bicl_interval_t    bicl_imap_hull(const bicl_interval_map_t *m);
BICL_API bool               bicl_imap_equal(const bicl_interval_map_t *a, const bicl_interval_map_t *b);
BICL_API bicl_map_segment_t bicl_imap_at(const bicl_interval_map_t *m, size_t idx);
BICL_API bicl_map_iter_t    bicl_imap_iter_begin(const bicl_interval_map_t *m);
BICL_API bool               bicl_imap_iter_next(bicl_map_iter_t *it, bicl_map_segment_t *out_seg);

#ifdef __cplusplus
}
#endif

#endif /* BICL_H_INCLUDED */

#ifdef BICL_IMPLEMENTATION
#ifndef BICL_IMPLEMENTATION_INCLUDED
#define BICL_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BICL_AMALGAMATED 1

/* --- Begin bicl_internal.h --- */
/*
 * bicl_internal.h - Internal binary-search & memory helpers for Boost.ICL C11 port
 */

#ifndef BICL_INTERNAL_H_INCLUDED
#define BICL_INTERNAL_H_INCLUDED

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#ifndef BICL_INTERNAL
#  if defined(BICL_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BICL_INTERNAL static __attribute__((unused))
#    else
#      define BICL_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BICL_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BICL_INTERNAL
#  endif
#endif

#define BICL_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

typedef enum bicl_set_mode {
    BICL_SET_MODE_JOIN     = 0,
    BICL_SET_MODE_SEPARATE = 1,
    BICL_SET_MODE_SPLIT    = 2
} bicl_set_mode_t;

typedef struct bicl_raw_set {
    bicl_interval_t *data;
    size_t           count;
    size_t           cap;
    bicl_alloc_t    *alloc;
} bicl_raw_set_t;

static inline int64_t bicl_min_i64(int64_t a, int64_t b) {
    return (a < b) ? a : b;
}

static inline int64_t bicl_max_i64(int64_t a, int64_t b) {
    return (a > b) ? a : b;
}

static inline bicl_alloc_t *bicl_resolve_alloc(bicl_alloc_t *a) {
    return a ? a : bicl_default_alloc();
}

static inline void *bicl_mem_alloc(bicl_alloc_t *a, size_t bytes) {
    bicl_alloc_t *ra = bicl_resolve_alloc(a);
    if (bytes == 0u) bytes = 1u;
    return ra->alloc_fn(bytes, BICL_DEFAULT_ALIGN, ra->ctx);
}

static inline void bicl_mem_free(bicl_alloc_t *a, void *ptr, size_t bytes) {
    bicl_alloc_t *ra = bicl_resolve_alloc(a);
    if (!ptr) return;
    if (bytes == 0u) bytes = 1u;
    ra->free_fn(ptr, bytes, BICL_DEFAULT_ALIGN, ra->ctx);
}

/* Smallest index i in [0, count] such that data[i].upper > x */
static inline size_t bicl_bsearch_upper_gt(const bicl_interval_t *data, size_t count, int64_t x) {
    size_t lo = 0u;
    size_t hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        if (data[mid].upper <= x) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return lo;
}

/* Smallest index i in [0, count] such that data[i].upper >= x */
static inline size_t bicl_bsearch_upper_ge(const bicl_interval_t *data, size_t count, int64_t x) {
    size_t lo = 0u;
    size_t hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        if (data[mid].upper < x) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return lo;
}

/* Smallest index i in [0, count] such that data[i].lower >= x */
static inline size_t bicl_bsearch_lower_ge(const bicl_interval_t *data, size_t count, int64_t x) {
    size_t lo = 0u;
    size_t hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        if (data[mid].lower < x) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return lo;
}

/* Smallest index i in [0, count] such that data[i].lower > x */
static inline size_t bicl_bsearch_lower_gt(const bicl_interval_t *data, size_t count, int64_t x) {
    size_t lo = 0u;
    size_t hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        if (data[mid].lower <= x) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return lo;
}

/* Smallest index i in [0, count] such that data[i].interval.upper > x */
static inline size_t bicl_map_bsearch_upper_gt(const bicl_map_segment_t *data, size_t count, int64_t x) {
    size_t lo = 0u;
    size_t hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        if (data[mid].interval.upper <= x) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return lo;
}

/* Smallest index i in [0, count] such that data[i].interval.lower >= x */
static inline size_t bicl_map_bsearch_lower_ge(const bicl_map_segment_t *data, size_t count, int64_t x) {
    size_t lo = 0u;
    size_t hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        if (data[mid].interval.lower < x) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return lo;
}

#endif /* BICL_INTERNAL_H_INCLUDED */
/* --- End bicl_internal.h --- */

/* --- Begin bicl_interval.c --- */
/*
 * bicl_interval.c - Default allocator, error strings, and discrete interval algebra
 */


static void *bicl_stdlib_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)align;
    (void)ctx;
    if (bytes == 0u) bytes = 1u;
    return malloc(bytes);
}

static void bicl_stdlib_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)align;
    (void)ctx;
    free(ptr);
}

static bicl_alloc_t bicl_g_default_alloc = {
    bicl_stdlib_alloc_fn,
    bicl_stdlib_free_fn,
    NULL
};

BICL_API bicl_alloc_t *bicl_default_alloc(void) {
    return &bicl_g_default_alloc;
}

BICL_API const char *bicl_err_str(bicl_err_t err) {
    switch (err) {
        case BICL_OK:               return "ok";
        case BICL_ERR_INVALID_ARG:  return "invalid argument";
        case BICL_ERR_OOM:          return "out of memory";
        case BICL_ERR_OUT_OF_RANGE: return "index out of range";
        default:                    return "unknown error";
    }
}

BICL_API bicl_interval_t bicl_ival_empty(void) {
    bicl_interval_t iv = { 0, 0 };
    return iv;
}

BICL_API bicl_interval_t bicl_ival_right_open(int64_t lower, int64_t upper) {
    if (lower >= upper) {
        return bicl_ival_empty();
    }
    bicl_interval_t iv = { lower, upper };
    return iv;
}

BICL_API bicl_interval_t bicl_ival_closed(int64_t lower, int64_t upper) {
    if (lower > upper || upper == INT64_MAX) {
        if (lower > upper) {
            return bicl_ival_empty();
        }
        return bicl_ival_right_open(lower, INT64_MAX);
    }
    return bicl_ival_right_open(lower, upper + 1);
}

BICL_API bicl_interval_t bicl_ival_left_open(int64_t lower, int64_t upper) {
    if (lower >= upper || lower == INT64_MAX) {
        return bicl_ival_empty();
    }
    int64_t hi = (upper == INT64_MAX) ? INT64_MAX : (upper + 1);
    return bicl_ival_right_open(lower + 1, hi);
}

BICL_API bicl_interval_t bicl_ival_open(int64_t lower, int64_t upper) {
    if (lower >= upper || lower == INT64_MAX) {
        return bicl_ival_empty();
    }
    return bicl_ival_right_open(lower + 1, upper);
}

BICL_API bool bicl_ival_is_empty(bicl_interval_t iv) {
    return iv.lower >= iv.upper;
}

BICL_API bool bicl_ival_equal(bicl_interval_t a, bicl_interval_t b) {
    bool ea = bicl_ival_is_empty(a);
    bool eb = bicl_ival_is_empty(b);
    if (ea && eb) return true;
    if (ea != eb) return false;
    return a.lower == b.lower && a.upper == b.upper;
}

BICL_API bool bicl_ival_contains_point(bicl_interval_t iv, int64_t x) {
    return (iv.lower < iv.upper) && (x >= iv.lower) && (x < iv.upper);
}

BICL_API bool bicl_ival_contains(bicl_interval_t outer, bicl_interval_t inner) {
    if (bicl_ival_is_empty(inner)) return true;
    if (bicl_ival_is_empty(outer)) return false;
    return (outer.lower <= inner.lower) && (inner.upper <= outer.upper);
}

BICL_API bool bicl_ival_intersects(bicl_interval_t a, bicl_interval_t b) {
    if (bicl_ival_is_empty(a) || bicl_ival_is_empty(b)) return false;
    return (a.lower < b.upper) && (b.lower < a.upper);
}

BICL_API bool bicl_ival_touches(bicl_interval_t a, bicl_interval_t b) {
    if (bicl_ival_is_empty(a) || bicl_ival_is_empty(b)) return false;
    return (a.upper == b.lower) || (b.upper == a.lower);
}

BICL_API bicl_interval_t bicl_ival_intersect(bicl_interval_t a, bicl_interval_t b) {
    if (bicl_ival_is_empty(a) || bicl_ival_is_empty(b)) {
        return bicl_ival_empty();
    }
    int64_t lo = bicl_max_i64(a.lower, b.lower);
    int64_t hi = bicl_min_i64(a.upper, b.upper);
    return bicl_ival_right_open(lo, hi);
}

BICL_API bicl_interval_t bicl_ival_hull(bicl_interval_t a, bicl_interval_t b) {
    if (bicl_ival_is_empty(a)) return bicl_ival_is_empty(b) ? bicl_ival_empty() : b;
    if (bicl_ival_is_empty(b)) return a;
    int64_t lo = bicl_min_i64(a.lower, b.lower);
    int64_t hi = bicl_max_i64(a.upper, b.upper);
    return bicl_ival_right_open(lo, hi);
}

BICL_API uint64_t bicl_ival_length(bicl_interval_t iv) {
    if (iv.lower >= iv.upper) return 0u;
    return (uint64_t)iv.upper - (uint64_t)iv.lower;
}
/* --- End bicl_interval.c --- */

/* --- Begin bicl_set.c --- */
/*
 * bicl_set.c - Boost.ICL interval_set, separate_interval_set, and split_interval_set
 */


static bicl_raw_set_t bicl_to_raw_iset(const bicl_interval_set_t *s) {
    bicl_raw_set_t r = { s->data, s->count, s->cap, s->alloc };
    return r;
}

static void bicl_from_raw_iset(bicl_interval_set_t *s, bicl_raw_set_t r) {
    s->data  = r.data;
    s->count = r.count;
    s->cap   = r.cap;
    s->alloc = r.alloc;
}

static bicl_raw_set_t bicl_to_raw_sep(const bicl_separate_interval_set_t *s) {
    bicl_raw_set_t r = { s->data, s->count, s->cap, s->alloc };
    return r;
}

static void bicl_from_raw_sep(bicl_separate_interval_set_t *s, bicl_raw_set_t r) {
    s->data  = r.data;
    s->count = r.count;
    s->cap   = r.cap;
    s->alloc = r.alloc;
}

static bicl_raw_set_t bicl_to_raw_split(const bicl_split_interval_set_t *s) {
    bicl_raw_set_t r = { s->data, s->count, s->cap, s->alloc };
    return r;
}

static void bicl_from_raw_split(bicl_split_interval_set_t *s, bicl_raw_set_t r) {
    s->data  = r.data;
    s->count = r.count;
    s->cap   = r.cap;
    s->alloc = r.alloc;
}

static void bicl_raw_init(bicl_raw_set_t *s, bicl_alloc_t *alloc) {
    s->data  = NULL;
    s->count = 0u;
    s->cap   = 0u;
    s->alloc = bicl_resolve_alloc(alloc);
}

static void bicl_raw_destroy(bicl_raw_set_t *s) {
    if (s->data) {
        bicl_mem_free(s->alloc, s->data, s->cap * sizeof(bicl_interval_t));
    }
    s->data  = NULL;
    s->count = 0u;
    s->cap   = 0u;
}

static bicl_err_t bicl_raw_reserve(bicl_raw_set_t *s, size_t min_cap) {
    if (min_cap <= s->cap) return BICL_OK;
    size_t new_cap = (s->cap > 0u) ? s->cap : 8u;
    while (new_cap < min_cap) {
        if (new_cap > (SIZE_MAX / (2u * sizeof(bicl_interval_t)))) {
            new_cap = min_cap;
            break;
        }
        new_cap *= 2u;
    }
    bicl_interval_t *new_data = (bicl_interval_t *)bicl_mem_alloc(
        s->alloc, new_cap * sizeof(bicl_interval_t));
    if (!new_data) return BICL_ERR_OOM;

    if (s->count > 0u && s->data) {
        memcpy(new_data, s->data, s->count * sizeof(bicl_interval_t));
    }
    if (s->data) {
        bicl_mem_free(s->alloc, s->data, s->cap * sizeof(bicl_interval_t));
    }
    s->data = new_data;
    s->cap  = new_cap;
    return BICL_OK;
}

static bicl_err_t bicl_raw_splice(
    bicl_raw_set_t        *s,
    size_t                 first,
    size_t                 last,
    const bicl_interval_t *repl,
    size_t                 repl_count)
{
    size_t old_len   = last - first;
    size_t new_count = s->count - old_len + repl_count;
    bicl_err_t err   = bicl_raw_reserve(s, new_count);
    if (err != BICL_OK) return err;

    if (last < s->count && repl_count != old_len) {
        memmove(
            &s->data[first + repl_count],
            &s->data[last],
            (s->count - last) * sizeof(bicl_interval_t));
    }
    if (repl_count > 0u && repl) {
        memcpy(&s->data[first], repl, repl_count * sizeof(bicl_interval_t));
    }
    s->count = new_count;
    return BICL_OK;
}

static bicl_err_t bicl_raw_add(bicl_raw_set_t *s, bicl_interval_t iv, bicl_set_mode_t mode) {
    if (bicl_ival_is_empty(iv)) return BICL_OK;

    if (mode == BICL_SET_MODE_JOIN) {
        size_t first = bicl_bsearch_upper_ge(s->data, s->count, iv.lower);
        size_t last  = bicl_bsearch_lower_gt(s->data, s->count, iv.upper);
        bicl_interval_t merged = iv;
        if (first < last) {
            merged.lower = bicl_min_i64(iv.lower, s->data[first].lower);
            merged.upper = bicl_max_i64(iv.upper, s->data[last - 1u].upper);
        }
        return bicl_raw_splice(s, first, last, &merged, 1u);
    }

    if (mode == BICL_SET_MODE_SEPARATE) {
        size_t first = bicl_bsearch_upper_gt(s->data, s->count, iv.lower);
        size_t last  = bicl_bsearch_lower_ge(s->data, s->count, iv.upper);
        bicl_interval_t merged = iv;
        if (first < last) {
            merged.lower = bicl_min_i64(iv.lower, s->data[first].lower);
            merged.upper = bicl_max_i64(iv.upper, s->data[last - 1u].upper);
        }
        return bicl_raw_splice(s, first, last, &merged, 1u);
    }

    /* BICL_SET_MODE_SPLIT: preserve all existing and incoming boundaries */
    size_t first = bicl_bsearch_upper_gt(s->data, s->count, iv.lower);
    size_t last  = bicl_bsearch_lower_ge(s->data, s->count, iv.upper);
    if (first == last) {
        return bicl_raw_splice(s, first, first, &iv, 1u);
    }

    size_t max_pieces = 2u * (last - first) + 3u;
    bicl_interval_t stack_buf[32];
    bicl_interval_t *pieces = stack_buf;
    if (max_pieces > 32u) {
        pieces = (bicl_interval_t *)bicl_mem_alloc(
            s->alloc, max_pieces * sizeof(bicl_interval_t));
        if (!pieces) return BICL_ERR_OOM;
    }

    size_t pcount = 0u;
    if (s->data[first].lower < iv.lower) {
        pieces[pcount++] = bicl_ival_right_open(s->data[first].lower, iv.lower);
    }

    int64_t cur = iv.lower;
    for (size_t i = first; i < last; ++i) {
        int64_t ov_lo = bicl_max_i64(iv.lower, s->data[i].lower);
        int64_t ov_hi = bicl_min_i64(iv.upper, s->data[i].upper);
        if (cur < ov_lo) {
            pieces[pcount++] = bicl_ival_right_open(cur, ov_lo);
        }
        pieces[pcount++] = bicl_ival_right_open(ov_lo, ov_hi);
        cur = ov_hi;
    }
    if (cur < iv.upper) {
        pieces[pcount++] = bicl_ival_right_open(cur, iv.upper);
    }
    if (s->data[last - 1u].upper > iv.upper) {
        pieces[pcount++] = bicl_ival_right_open(iv.upper, s->data[last - 1u].upper);
    }

    bicl_err_t err = bicl_raw_splice(s, first, last, pieces, pcount);
    if (pieces != stack_buf) {
        bicl_mem_free(s->alloc, pieces, max_pieces * sizeof(bicl_interval_t));
    }
    return err;
}

static bicl_err_t bicl_raw_subtract(bicl_raw_set_t *s, bicl_interval_t iv) {
    if (bicl_ival_is_empty(iv) || s->count == 0u) return BICL_OK;

    size_t first = bicl_bsearch_upper_gt(s->data, s->count, iv.lower);
    size_t last  = bicl_bsearch_lower_ge(s->data, s->count, iv.upper);
    if (first == last) return BICL_OK;

    bicl_interval_t rem[2];
    size_t rcount = 0u;
    if (s->data[first].lower < iv.lower) {
        rem[rcount++] = bicl_ival_right_open(s->data[first].lower, iv.lower);
    }
    if (s->data[last - 1u].upper > iv.upper) {
        rem[rcount++] = bicl_ival_right_open(iv.upper, s->data[last - 1u].upper);
    }
    return bicl_raw_splice(s, first, last, rem, rcount);
}

static bool bicl_raw_contains_point(const bicl_interval_t *data, size_t count, int64_t x) {
    size_t idx = bicl_bsearch_upper_gt(data, count, x);
    return (idx < count) && (data[idx].lower <= x);
}

static bool bicl_raw_contains_interval(const bicl_interval_t *data, size_t count, bicl_interval_t iv) {
    if (bicl_ival_is_empty(iv)) return true;
    size_t idx = bicl_bsearch_upper_gt(data, count, iv.lower);
    if (idx >= count || data[idx].lower > iv.lower) return false;

    int64_t cur = data[idx].upper;
    while (cur < iv.upper) {
        idx++;
        if (idx >= count || data[idx].lower != cur) return false;
        cur = data[idx].upper;
    }
    return true;
}

static bool bicl_raw_intersects_interval(const bicl_interval_t *data, size_t count, bicl_interval_t iv) {
    if (bicl_ival_is_empty(iv)) return false;
    size_t idx = bicl_bsearch_upper_gt(data, count, iv.lower);
    return (idx < count) && (data[idx].lower < iv.upper);
}

static bicl_interval_slice_t bicl_raw_find_overlapping(
    const bicl_interval_t *data,
    size_t                 count,
    bicl_interval_t        query)
{
    bicl_interval_slice_t slice = { NULL, 0u, 0u };
    if (bicl_ival_is_empty(query) || count == 0u) return slice;

    size_t first = bicl_bsearch_upper_gt(data, count, query.lower);
    size_t last  = bicl_bsearch_lower_ge(data, count, query.upper);
    if (first >= last) return slice;

    slice.items       = &data[first];
    slice.count       = last - first;
    slice.first_index = first;
    return slice;
}

static uint64_t bicl_raw_cardinality(const bicl_interval_t *data, size_t count) {
    uint64_t total = 0u;
    for (size_t i = 0u; i < count; ++i) {
        total += bicl_ival_length(data[i]);
    }
    return total;
}

static bicl_interval_t bicl_raw_hull(const bicl_interval_t *data, size_t count) {
    if (count == 0u) return bicl_ival_empty();
    return bicl_ival_right_open(data[0].lower, data[count - 1u].upper);
}

static void bicl_emit_interval(
    bicl_interval_t *out,
    size_t          *out_count,
    bicl_interval_t  seg,
    bicl_set_mode_t  mode)
{
    if (bicl_ival_is_empty(seg)) return;
    if (mode == BICL_SET_MODE_JOIN && *out_count > 0u &&
        out[*out_count - 1u].upper == seg.lower)
    {
        out[*out_count - 1u].upper = seg.upper;
    } else {
        out[*out_count] = seg;
        (*out_count)++;
    }
}

static bicl_err_t bicl_raw_intersect_lists(
    bicl_raw_set_t        *s,
    const bicl_interval_t *other_data,
    size_t                 other_count,
    bicl_set_mode_t        mode)
{
    if (s->count == 0u || other_count == 0u) {
        s->count = 0u;
        return BICL_OK;
    }

    size_t max_out = s->count + other_count;
    bicl_interval_t *out = (bicl_interval_t *)bicl_mem_alloc(
        s->alloc, max_out * sizeof(bicl_interval_t));
    if (!out) return BICL_ERR_OOM;

    size_t out_count = 0u;
    size_t i = 0u;
    size_t j = 0u;
    while (i < s->count && j < other_count) {
        int64_t lo = bicl_max_i64(s->data[i].lower, other_data[j].lower);
        int64_t hi = bicl_min_i64(s->data[i].upper, other_data[j].upper);
        if (lo < hi) {
            bicl_emit_interval(out, &out_count, bicl_ival_right_open(lo, hi), mode);
        }
        if (s->data[i].upper < other_data[j].upper) {
            i++;
        } else if (other_data[j].upper < s->data[i].upper) {
            j++;
        } else {
            i++;
            j++;
        }
    }

    bicl_err_t err = bicl_raw_reserve(s, out_count);
    if (err == BICL_OK) {
        if (out_count > 0u) {
            memcpy(s->data, out, out_count * sizeof(bicl_interval_t));
        }
        s->count = out_count;
    }
    bicl_mem_free(s->alloc, out, max_out * sizeof(bicl_interval_t));
    return err;
}

static bicl_err_t bicl_raw_symdiff_lists(
    bicl_raw_set_t        *s,
    const bicl_interval_t *other_data,
    size_t                 other_count,
    bicl_set_mode_t        mode)
{
    if (other_count == 0u) return BICL_OK;

    size_t max_out = 2u * (s->count + other_count) + 2u;
    bicl_interval_t *out = (bicl_interval_t *)bicl_mem_alloc(
        s->alloc, max_out * sizeof(bicl_interval_t));
    if (!out) return BICL_ERR_OOM;

    size_t out_count = 0u;
    size_t i = 0u;
    size_t j = 0u;
    bool   have_a = (s->count > 0u);
    bool   have_b = (other_count > 0u);
    bicl_interval_t a = have_a ? s->data[0] : bicl_ival_empty();
    bicl_interval_t b = have_b ? other_data[0] : bicl_ival_empty();

    while (have_a || have_b) {
        if (!have_b) {
            bicl_emit_interval(out, &out_count, a, mode);
            i++;
            have_a = (i < s->count);
            if (have_a) a = s->data[i];
        } else if (!have_a) {
            bicl_emit_interval(out, &out_count, b, mode);
            j++;
            have_b = (j < other_count);
            if (have_b) b = other_data[j];
        } else if (a.upper <= b.lower) {
            bicl_emit_interval(out, &out_count, a, mode);
            i++;
            have_a = (i < s->count);
            if (have_a) a = s->data[i];
        } else if (b.upper <= a.lower) {
            bicl_emit_interval(out, &out_count, b, mode);
            j++;
            have_b = (j < other_count);
            if (have_b) b = other_data[j];
        } else {
            if (a.lower < b.lower) {
                bicl_emit_interval(out, &out_count, bicl_ival_right_open(a.lower, b.lower), mode);
                a.lower = b.lower;
            } else if (b.lower < a.lower) {
                bicl_emit_interval(out, &out_count, bicl_ival_right_open(b.lower, a.lower), mode);
                b.lower = a.lower;
            }
            int64_t common_end = bicl_min_i64(a.upper, b.upper);
            a.lower = common_end;
            b.lower = common_end;
            if (a.lower >= a.upper) {
                i++;
                have_a = (i < s->count);
                if (have_a) a = s->data[i];
            }
            if (b.lower >= b.upper) {
                j++;
                have_b = (j < other_count);
                if (have_b) b = other_data[j];
            }
        }
    }

    bicl_err_t err = bicl_raw_reserve(s, out_count);
    if (err == BICL_OK) {
        if (out_count > 0u) {
            memcpy(s->data, out, out_count * sizeof(bicl_interval_t));
        }
        s->count = out_count;
    }
    bicl_mem_free(s->alloc, out, max_out * sizeof(bicl_interval_t));
    return err;
}

static bool bicl_raw_exact_equal(
    const bicl_interval_t *a_data,
    size_t                 a_count,
    const bicl_interval_t *b_data,
    size_t                 b_count)
{
    if (a_count != b_count) return false;
    for (size_t i = 0u; i < a_count; ++i) {
        if (a_data[i].lower != b_data[i].lower || a_data[i].upper != b_data[i].upper) {
            return false;
        }
    }
    return true;
}

/* -------------------------------------------------------------------------
 * Views, Iterators, and Cross-Container Set Queries
 * ------------------------------------------------------------------------- */
BICL_API bicl_set_view_t bicl_view_iset(const bicl_interval_set_t *s) {
    bicl_set_view_t v = { s ? s->data : NULL, s ? s->count : 0u };
    return v;
}

BICL_API bicl_set_view_t bicl_view_sep_set(const bicl_separate_interval_set_t *s) {
    bicl_set_view_t v = { s ? s->data : NULL, s ? s->count : 0u };
    return v;
}

BICL_API bicl_set_view_t bicl_view_split_set(const bicl_split_interval_set_t *s) {
    bicl_set_view_t v = { s ? s->data : NULL, s ? s->count : 0u };
    return v;
}

BICL_API bicl_set_iter_t bicl_set_iter_begin(bicl_set_view_t view) {
    bicl_set_iter_t it = { view.data, view.count, 0u };
    return it;
}

BICL_API bool bicl_set_iter_next(bicl_set_iter_t *it, bicl_interval_t *out_iv) {
    if (!it || it->index >= it->count) return false;
    if (out_iv) *out_iv = it->data[it->index];
    it->index++;
    return true;
}

static bool bicl_next_coalesced_span(bicl_set_view_t v, size_t *idx, bicl_interval_t *out_span) {
    if (*idx >= v.count) return false;
    bicl_interval_t span = v.data[*idx];
    (*idx)++;
    while (*idx < v.count && v.data[*idx].lower == span.upper) {
        span.upper = v.data[*idx].upper;
        (*idx)++;
    }
    *out_span = span;
    return true;
}

BICL_API bool bicl_set_element_equal(bicl_set_view_t a, bicl_set_view_t b) {
    size_t ia = 0u;
    size_t ib = 0u;
    for (;;) {
        bicl_interval_t sa;
        bicl_interval_t sb;
        bool ha = bicl_next_coalesced_span(a, &ia, &sa);
        bool hb = bicl_next_coalesced_span(b, &ib, &sb);
        if (!ha && !hb) return true;
        if (ha != hb) return false;
        if (sa.lower != sb.lower || sa.upper != sb.upper) return false;
    }
}

BICL_API bool bicl_set_contains_set(bicl_set_view_t super_set, bicl_set_view_t sub_set) {
    size_t i_sub = 0u;
    bicl_interval_t sub_span;
    while (bicl_next_coalesced_span(sub_set, &i_sub, &sub_span)) {
        if (!bicl_raw_contains_interval(super_set.data, super_set.count, sub_span)) {
            return false;
        }
    }
    return true;
}

/* -------------------------------------------------------------------------
 * 2A. Joining Interval Set (bicl_interval_set_t)
 * ------------------------------------------------------------------------- */
BICL_API void bicl_iset_init(bicl_interval_set_t *s, bicl_alloc_t *alloc) {
    if (!s) return;
    bicl_raw_set_t r;
    bicl_raw_init(&r, alloc);
    bicl_from_raw_iset(s, r);
}

BICL_API void bicl_iset_destroy(bicl_interval_set_t *s) {
    if (!s) return;
    bicl_raw_set_t r = bicl_to_raw_iset(s);
    bicl_raw_destroy(&r);
    bicl_from_raw_iset(s, r);
}

BICL_API void bicl_iset_clear(bicl_interval_set_t *s) {
    if (s) s->count = 0u;
}

BICL_API bicl_err_t bicl_iset_add(bicl_interval_set_t *s, bicl_interval_t iv) {
    if (!s) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_iset(s);
    bicl_err_t err = bicl_raw_add(&r, iv, BICL_SET_MODE_JOIN);
    bicl_from_raw_iset(s, r);
    return err;
}

BICL_API bicl_err_t bicl_iset_subtract(bicl_interval_set_t *s, bicl_interval_t iv) {
    if (!s) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_iset(s);
    bicl_err_t err = bicl_raw_subtract(&r, iv);
    bicl_from_raw_iset(s, r);
    return err;
}

BICL_API bool bicl_iset_contains_point(const bicl_interval_set_t *s, int64_t x) {
    return s ? bicl_raw_contains_point(s->data, s->count, x) : false;
}

BICL_API bool bicl_iset_contains_interval(const bicl_interval_set_t *s, bicl_interval_t iv) {
    return s ? bicl_raw_contains_interval(s->data, s->count, iv) : bicl_ival_is_empty(iv);
}

BICL_API bool bicl_iset_intersects_interval(const bicl_interval_set_t *s, bicl_interval_t iv) {
    return s ? bicl_raw_intersects_interval(s->data, s->count, iv) : false;
}

BICL_API bicl_interval_slice_t bicl_iset_find_overlapping(
    const bicl_interval_set_t *s,
    bicl_interval_t            query)
{
    if (!s) {
        bicl_interval_slice_t empty = { NULL, 0u, 0u };
        return empty;
    }
    return bicl_raw_find_overlapping(s->data, s->count, query);
}

BICL_API size_t bicl_iset_iterative_size(const bicl_interval_set_t *s) {
    return s ? s->count : 0u;
}

BICL_API uint64_t bicl_iset_cardinality(const bicl_interval_set_t *s) {
    return s ? bicl_raw_cardinality(s->data, s->count) : 0u;
}

BICL_API bicl_interval_t bicl_iset_hull(const bicl_interval_set_t *s) {
    return s ? bicl_raw_hull(s->data, s->count) : bicl_ival_empty();
}

BICL_API bicl_err_t bicl_iset_intersect_with(
    bicl_interval_set_t       *s,
    const bicl_interval_set_t *other)
{
    if (!s || !other) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_iset(s);
    bicl_err_t err = bicl_raw_intersect_lists(&r, other->data, other->count, BICL_SET_MODE_JOIN);
    bicl_from_raw_iset(s, r);
    return err;
}

BICL_API bicl_err_t bicl_iset_intersect_interval(bicl_interval_set_t *s, bicl_interval_t iv) {
    if (!s) return BICL_ERR_INVALID_ARG;
    if (bicl_ival_is_empty(iv)) {
        s->count = 0u;
        return BICL_OK;
    }
    bicl_raw_set_t r = bicl_to_raw_iset(s);
    bicl_err_t err = bicl_raw_intersect_lists(&r, &iv, 1u, BICL_SET_MODE_JOIN);
    bicl_from_raw_iset(s, r);
    return err;
}

BICL_API bicl_err_t bicl_iset_symmetric_difference(
    bicl_interval_set_t       *s,
    const bicl_interval_set_t *other)
{
    if (!s || !other) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_iset(s);
    bicl_err_t err = bicl_raw_symdiff_lists(&r, other->data, other->count, BICL_SET_MODE_JOIN);
    bicl_from_raw_iset(s, r);
    return err;
}

BICL_API bicl_err_t bicl_iset_flip_interval(bicl_interval_set_t *s, bicl_interval_t iv) {
    if (!s) return BICL_ERR_INVALID_ARG;
    if (bicl_ival_is_empty(iv)) return BICL_OK;
    bicl_raw_set_t r = bicl_to_raw_iset(s);
    bicl_err_t err = bicl_raw_symdiff_lists(&r, &iv, 1u, BICL_SET_MODE_JOIN);
    bicl_from_raw_iset(s, r);
    return err;
}

BICL_API bool bicl_iset_equal(const bicl_interval_set_t *a, const bicl_interval_set_t *b) {
    if (!a || !b) return a == b;
    return bicl_raw_exact_equal(a->data, a->count, b->data, b->count);
}

BICL_API bicl_interval_t bicl_iset_at(const bicl_interval_set_t *s, size_t idx) {
    if (!s || idx >= s->count) return bicl_ival_empty();
    return s->data[idx];
}

/* -------------------------------------------------------------------------
 * 2B. Separate Interval Set (bicl_separate_interval_set_t)
 * ------------------------------------------------------------------------- */
BICL_API void bicl_sep_set_init(bicl_separate_interval_set_t *s, bicl_alloc_t *alloc) {
    if (!s) return;
    bicl_raw_set_t r;
    bicl_raw_init(&r, alloc);
    bicl_from_raw_sep(s, r);
}

BICL_API void bicl_sep_set_destroy(bicl_separate_interval_set_t *s) {
    if (!s) return;
    bicl_raw_set_t r = bicl_to_raw_sep(s);
    bicl_raw_destroy(&r);
    bicl_from_raw_sep(s, r);
}

BICL_API void bicl_sep_set_clear(bicl_separate_interval_set_t *s) {
    if (s) s->count = 0u;
}

BICL_API bicl_err_t bicl_sep_set_add(bicl_separate_interval_set_t *s, bicl_interval_t iv) {
    if (!s) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_sep(s);
    bicl_err_t err = bicl_raw_add(&r, iv, BICL_SET_MODE_SEPARATE);
    bicl_from_raw_sep(s, r);
    return err;
}

BICL_API bicl_err_t bicl_sep_set_subtract(bicl_separate_interval_set_t *s, bicl_interval_t iv) {
    if (!s) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_sep(s);
    bicl_err_t err = bicl_raw_subtract(&r, iv);
    bicl_from_raw_sep(s, r);
    return err;
}

BICL_API bool bicl_sep_set_contains_point(const bicl_separate_interval_set_t *s, int64_t x) {
    return s ? bicl_raw_contains_point(s->data, s->count, x) : false;
}

BICL_API bool bicl_sep_set_contains_interval(
    const bicl_separate_interval_set_t *s,
    bicl_interval_t                     iv)
{
    return s ? bicl_raw_contains_interval(s->data, s->count, iv) : bicl_ival_is_empty(iv);
}

BICL_API bool bicl_sep_set_intersects_interval(
    const bicl_separate_interval_set_t *s,
    bicl_interval_t                     iv)
{
    return s ? bicl_raw_intersects_interval(s->data, s->count, iv) : false;
}

BICL_API bicl_interval_slice_t bicl_sep_set_find_overlapping(
    const bicl_separate_interval_set_t *s,
    bicl_interval_t                     query)
{
    if (!s) {
        bicl_interval_slice_t empty = { NULL, 0u, 0u };
        return empty;
    }
    return bicl_raw_find_overlapping(s->data, s->count, query);
}

BICL_API size_t bicl_sep_set_iterative_size(const bicl_separate_interval_set_t *s) {
    return s ? s->count : 0u;
}

BICL_API uint64_t bicl_sep_set_cardinality(const bicl_separate_interval_set_t *s) {
    return s ? bicl_raw_cardinality(s->data, s->count) : 0u;
}

BICL_API bicl_interval_t bicl_sep_set_hull(const bicl_separate_interval_set_t *s) {
    return s ? bicl_raw_hull(s->data, s->count) : bicl_ival_empty();
}

BICL_API bicl_err_t bicl_sep_set_intersect_with(
    bicl_separate_interval_set_t       *s,
    const bicl_separate_interval_set_t *other)
{
    if (!s || !other) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_sep(s);
    bicl_err_t err = bicl_raw_intersect_lists(&r, other->data, other->count, BICL_SET_MODE_SEPARATE);
    bicl_from_raw_sep(s, r);
    return err;
}

BICL_API bicl_err_t bicl_sep_set_intersect_interval(
    bicl_separate_interval_set_t *s,
    bicl_interval_t               iv)
{
    if (!s) return BICL_ERR_INVALID_ARG;
    if (bicl_ival_is_empty(iv)) {
        s->count = 0u;
        return BICL_OK;
    }
    bicl_raw_set_t r = bicl_to_raw_sep(s);
    bicl_err_t err = bicl_raw_intersect_lists(&r, &iv, 1u, BICL_SET_MODE_SEPARATE);
    bicl_from_raw_sep(s, r);
    return err;
}

BICL_API bicl_err_t bicl_sep_set_symmetric_difference(
    bicl_separate_interval_set_t       *s,
    const bicl_separate_interval_set_t *other)
{
    if (!s || !other) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_sep(s);
    bicl_err_t err = bicl_raw_symdiff_lists(&r, other->data, other->count, BICL_SET_MODE_SEPARATE);
    bicl_from_raw_sep(s, r);
    return err;
}

BICL_API bicl_err_t bicl_sep_set_flip_interval(
    bicl_separate_interval_set_t *s,
    bicl_interval_t               iv)
{
    if (!s) return BICL_ERR_INVALID_ARG;
    if (bicl_ival_is_empty(iv)) return BICL_OK;
    bicl_raw_set_t r = bicl_to_raw_sep(s);
    bicl_err_t err = bicl_raw_symdiff_lists(&r, &iv, 1u, BICL_SET_MODE_SEPARATE);
    bicl_from_raw_sep(s, r);
    return err;
}

BICL_API bool bicl_sep_set_equal(
    const bicl_separate_interval_set_t *a,
    const bicl_separate_interval_set_t *b)
{
    if (!a || !b) return a == b;
    return bicl_raw_exact_equal(a->data, a->count, b->data, b->count);
}

BICL_API bicl_interval_t bicl_sep_set_at(const bicl_separate_interval_set_t *s, size_t idx) {
    if (!s || idx >= s->count) return bicl_ival_empty();
    return s->data[idx];
}

/* -------------------------------------------------------------------------
 * 2C. Split Interval Set (bicl_split_interval_set_t)
 * ------------------------------------------------------------------------- */
BICL_API void bicl_split_set_init(bicl_split_interval_set_t *s, bicl_alloc_t *alloc) {
    if (!s) return;
    bicl_raw_set_t r;
    bicl_raw_init(&r, alloc);
    bicl_from_raw_split(s, r);
}

BICL_API void bicl_split_set_destroy(bicl_split_interval_set_t *s) {
    if (!s) return;
    bicl_raw_set_t r = bicl_to_raw_split(s);
    bicl_raw_destroy(&r);
    bicl_from_raw_split(s, r);
}

BICL_API void bicl_split_set_clear(bicl_split_interval_set_t *s) {
    if (s) s->count = 0u;
}

BICL_API bicl_err_t bicl_split_set_add(bicl_split_interval_set_t *s, bicl_interval_t iv) {
    if (!s) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_split(s);
    bicl_err_t err = bicl_raw_add(&r, iv, BICL_SET_MODE_SPLIT);
    bicl_from_raw_split(s, r);
    return err;
}

BICL_API bicl_err_t bicl_split_set_subtract(bicl_split_interval_set_t *s, bicl_interval_t iv) {
    if (!s) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_split(s);
    bicl_err_t err = bicl_raw_subtract(&r, iv);
    bicl_from_raw_split(s, r);
    return err;
}

BICL_API bool bicl_split_set_contains_point(const bicl_split_interval_set_t *s, int64_t x) {
    return s ? bicl_raw_contains_point(s->data, s->count, x) : false;
}

BICL_API bool bicl_split_set_contains_interval(
    const bicl_split_interval_set_t *s,
    bicl_interval_t                  iv)
{
    return s ? bicl_raw_contains_interval(s->data, s->count, iv) : bicl_ival_is_empty(iv);
}

BICL_API bool bicl_split_set_intersects_interval(
    const bicl_split_interval_set_t *s,
    bicl_interval_t                  iv)
{
    return s ? bicl_raw_intersects_interval(s->data, s->count, iv) : false;
}

BICL_API bicl_interval_slice_t bicl_split_set_find_overlapping(
    const bicl_split_interval_set_t *s,
    bicl_interval_t                  query)
{
    if (!s) {
        bicl_interval_slice_t empty = { NULL, 0u, 0u };
        return empty;
    }
    return bicl_raw_find_overlapping(s->data, s->count, query);
}

BICL_API size_t bicl_split_set_iterative_size(const bicl_split_interval_set_t *s) {
    return s ? s->count : 0u;
}

BICL_API uint64_t bicl_split_set_cardinality(const bicl_split_interval_set_t *s) {
    return s ? bicl_raw_cardinality(s->data, s->count) : 0u;
}

BICL_API bicl_interval_t bicl_split_set_hull(const bicl_split_interval_set_t *s) {
    return s ? bicl_raw_hull(s->data, s->count) : bicl_ival_empty();
}

BICL_API bicl_err_t bicl_split_set_intersect_with(
    bicl_split_interval_set_t       *s,
    const bicl_split_interval_set_t *other)
{
    if (!s || !other) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_split(s);
    bicl_err_t err = bicl_raw_intersect_lists(&r, other->data, other->count, BICL_SET_MODE_SPLIT);
    bicl_from_raw_split(s, r);
    return err;
}

BICL_API bicl_err_t bicl_split_set_intersect_interval(
    bicl_split_interval_set_t *s,
    bicl_interval_t            iv)
{
    if (!s) return BICL_ERR_INVALID_ARG;
    if (bicl_ival_is_empty(iv)) {
        s->count = 0u;
        return BICL_OK;
    }
    bicl_raw_set_t r = bicl_to_raw_split(s);
    bicl_err_t err = bicl_raw_intersect_lists(&r, &iv, 1u, BICL_SET_MODE_SPLIT);
    bicl_from_raw_split(s, r);
    return err;
}

BICL_API bicl_err_t bicl_split_set_symmetric_difference(
    bicl_split_interval_set_t       *s,
    const bicl_split_interval_set_t *other)
{
    if (!s || !other) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_split(s);
    bicl_err_t err = bicl_raw_symdiff_lists(&r, other->data, other->count, BICL_SET_MODE_SPLIT);
    bicl_from_raw_split(s, r);
    return err;
}

BICL_API bicl_err_t bicl_split_set_flip_interval(
    bicl_split_interval_set_t *s,
    bicl_interval_t            iv)
{
    if (!s) return BICL_ERR_INVALID_ARG;
    if (bicl_ival_is_empty(iv)) return BICL_OK;
    bicl_raw_set_t r = bicl_to_raw_split(s);
    bicl_err_t err = bicl_raw_symdiff_lists(&r, &iv, 1u, BICL_SET_MODE_SPLIT);
    bicl_from_raw_split(s, r);
    return err;
}

BICL_API bool bicl_split_set_equal(
    const bicl_split_interval_set_t *a,
    const bicl_split_interval_set_t *b)
{
    if (!a || !b) return a == b;
    return bicl_raw_exact_equal(a->data, a->count, b->data, b->count);
}

BICL_API bicl_interval_t bicl_split_set_at(const bicl_split_interval_set_t *s, size_t idx) {
    if (!s || idx >= s->count) return bicl_ival_empty();
    return s->data[idx];
}
/* --- End bicl_set.c --- */

/* --- Begin bicl_map.c --- */
/*
 * bicl_map.c - Aggregate-on-overlap Boost.ICL interval_map implementation
 */


static int64_t bicl_default_add_fn(int64_t current, int64_t delta, void *user_ctx) {
    (void)user_ctx;
    return current + delta;
}

static int64_t bicl_default_sub_fn(int64_t current, int64_t delta, void *user_ctx) {
    (void)user_ctx;
    return current - delta;
}

static bool bicl_traits_absorbs(bicl_map_traits_t traits) {
    return (traits == BICL_MAP_PARTIAL_ABSORBER) || (traits == BICL_MAP_TOTAL_ABSORBER);
}

static bool bicl_traits_is_total(bicl_map_traits_t traits) {
    return (traits == BICL_MAP_TOTAL_ABSORBER) || (traits == BICL_MAP_TOTAL_ENRICHER);
}

static bicl_err_t bicl_imap_reserve(bicl_interval_map_t *m, size_t min_cap) {
    if (min_cap <= m->cap) return BICL_OK;
    size_t new_cap = (m->cap > 0u) ? m->cap : 8u;
    while (new_cap < min_cap) {
        if (new_cap > (SIZE_MAX / (2u * sizeof(bicl_map_segment_t)))) {
            new_cap = min_cap;
            break;
        }
        new_cap *= 2u;
    }
    bicl_map_segment_t *new_data = (bicl_map_segment_t *)bicl_mem_alloc(
        m->alloc, new_cap * sizeof(bicl_map_segment_t));
    if (!new_data) return BICL_ERR_OOM;

    if (m->count > 0u && m->data) {
        memcpy(new_data, m->data, m->count * sizeof(bicl_map_segment_t));
    }
    if (m->data) {
        bicl_mem_free(m->alloc, m->data, m->cap * sizeof(bicl_map_segment_t));
    }
    m->data = new_data;
    m->cap  = new_cap;
    return BICL_OK;
}

static bicl_err_t bicl_imap_splice(
    bicl_interval_map_t      *m,
    size_t                    first,
    size_t                    last,
    const bicl_map_segment_t *repl,
    size_t                    repl_count)
{
    size_t old_len   = last - first;
    size_t new_count = m->count - old_len + repl_count;
    bicl_err_t err   = bicl_imap_reserve(m, new_count);
    if (err != BICL_OK) return err;

    if (last < m->count && repl_count != old_len) {
        memmove(
            &m->data[first + repl_count],
            &m->data[last],
            (m->count - last) * sizeof(bicl_map_segment_t));
    }
    if (repl_count > 0u && repl) {
        memcpy(&m->data[first], repl, repl_count * sizeof(bicl_map_segment_t));
    }
    m->count = new_count;
    return BICL_OK;
}

static void bicl_push_coalesce_seg(
    bicl_map_segment_t *pieces,
    size_t             *pcount,
    bicl_interval_t     iv,
    int64_t             val,
    bool                absorbs,
    int64_t             identity)
{
    if (bicl_ival_is_empty(iv)) return;
    if (absorbs && val == identity) return;

    if (*pcount > 0u &&
        pieces[*pcount - 1u].interval.upper == iv.lower &&
        pieces[*pcount - 1u].value == val)
    {
        pieces[*pcount - 1u].interval.upper = iv.upper;
    } else {
        pieces[*pcount].interval = iv;
        pieces[*pcount].value    = val;
        (*pcount)++;
    }
}

static bicl_err_t bicl_imap_apply(
    bicl_interval_map_t *m,
    bicl_interval_t      iv,
    int64_t              val,
    bool                 is_subtract)
{
    if (!m) return BICL_ERR_INVALID_ARG;
    if (bicl_ival_is_empty(iv)) return BICL_OK;

    bicl_combine_fn fn = is_subtract ? m->sub_fn : m->add_fn;
    if (!fn) return BICL_ERR_INVALID_ARG;

    bool absorbs  = bicl_traits_absorbs(m->traits);
    bool is_total = bicl_traits_is_total(m->traits);

    size_t first = bicl_map_bsearch_upper_gt(m->data, m->count, iv.lower);
    size_t last  = bicl_map_bsearch_lower_ge(m->data, m->count, iv.upper);

    /* Fast no-op when subtracting on an unmapped gap in a partial map */
    if (is_subtract && !is_total && first == last) {
        return BICL_OK;
    }

    size_t rep_first  = (first > 0u) ? (first - 1u) : 0u;
    size_t rep_last   = (last < m->count) ? (last + 1u) : m->count;
    size_t max_pieces = 2u * (last - first) + 5u;

    bicl_map_segment_t stack_buf[32];
    bicl_map_segment_t *pieces = stack_buf;
    if (max_pieces > 32u) {
        pieces = (bicl_map_segment_t *)bicl_mem_alloc(
            m->alloc, max_pieces * sizeof(bicl_map_segment_t));
        if (!pieces) return BICL_ERR_OOM;
    }

    size_t pcount = 0u;
    if (first > 0u) {
        bicl_push_coalesce_seg(
            pieces, &pcount,
            m->data[first - 1u].interval,
            m->data[first - 1u].value,
            false, m->identity);
    }

    if (first < last && m->data[first].interval.lower < iv.lower) {
        bicl_push_coalesce_seg(
            pieces, &pcount,
            bicl_ival_right_open(m->data[first].interval.lower, iv.lower),
            m->data[first].value,
            false, m->identity);
    }

    int64_t cur = iv.lower;
    for (size_t i = first; i < last; ++i) {
        int64_t ov_lo = bicl_max_i64(iv.lower, m->data[i].interval.lower);
        int64_t ov_hi = bicl_min_i64(iv.upper, m->data[i].interval.upper);
        if (cur < ov_lo) {
            if (!is_subtract || is_total) {
                int64_t v_gap = fn(m->identity, val, m->user_ctx);
                bicl_push_coalesce_seg(
                    pieces, &pcount,
                    bicl_ival_right_open(cur, ov_lo),
                    v_gap, absorbs, m->identity);
            }
        }
        int64_t v_ov = fn(m->data[i].value, val, m->user_ctx);
        bicl_push_coalesce_seg(
            pieces, &pcount,
            bicl_ival_right_open(ov_lo, ov_hi),
            v_ov, absorbs, m->identity);
        cur = ov_hi;
    }

    if (cur < iv.upper) {
        if (!is_subtract || is_total) {
            int64_t v_tail = fn(m->identity, val, m->user_ctx);
            bicl_push_coalesce_seg(
                pieces, &pcount,
                bicl_ival_right_open(cur, iv.upper),
                v_tail, absorbs, m->identity);
        }
    }

    if (first < last && m->data[last - 1u].interval.upper > iv.upper) {
        bicl_push_coalesce_seg(
            pieces, &pcount,
            bicl_ival_right_open(iv.upper, m->data[last - 1u].interval.upper),
            m->data[last - 1u].value,
            false, m->identity);
    }

    if (last < m->count) {
        bicl_push_coalesce_seg(
            pieces, &pcount,
            m->data[last].interval,
            m->data[last].value,
            false, m->identity);
    }

    bicl_err_t err = bicl_imap_splice(m, rep_first, rep_last, pieces, pcount);
    if (pieces != stack_buf) {
        bicl_mem_free(m->alloc, pieces, max_pieces * sizeof(bicl_map_segment_t));
    }
    return err;
}

BICL_API void bicl_imap_init(bicl_interval_map_t *m, bicl_alloc_t *alloc) {
    bicl_imap_init_custom(
        m,
        bicl_default_add_fn,
        bicl_default_sub_fn,
        0,
        BICL_MAP_PARTIAL_ABSORBER,
        NULL,
        alloc);
}

BICL_API void bicl_imap_init_custom(
    bicl_interval_map_t *m,
    bicl_combine_fn      add_fn,
    bicl_combine_fn      sub_fn,
    int64_t              identity,
    bicl_map_traits_t    traits,
    void                *user_ctx,
    bicl_alloc_t        *alloc)
{
    if (!m) return;
    m->data     = NULL;
    m->count    = 0u;
    m->cap      = 0u;
    m->add_fn   = add_fn ? add_fn : bicl_default_add_fn;
    m->sub_fn   = sub_fn ? sub_fn : bicl_default_sub_fn;
    m->identity = identity;
    m->traits   = traits;
    m->user_ctx = user_ctx;
    m->alloc    = bicl_resolve_alloc(alloc);
}

BICL_API void bicl_imap_destroy(bicl_interval_map_t *m) {
    if (!m) return;
    if (m->data) {
        bicl_mem_free(m->alloc, m->data, m->cap * sizeof(bicl_map_segment_t));
    }
    m->data  = NULL;
    m->count = 0u;
    m->cap   = 0u;
}

BICL_API void bicl_imap_clear(bicl_interval_map_t *m) {
    if (m) m->count = 0u;
}

BICL_API bicl_err_t bicl_imap_add(bicl_interval_map_t *m, bicl_interval_t iv, int64_t val) {
    return bicl_imap_apply(m, iv, val, false);
}

BICL_API bicl_err_t bicl_imap_subtract(bicl_interval_map_t *m, bicl_interval_t iv, int64_t val) {
    return bicl_imap_apply(m, iv, val, true);
}

BICL_API bicl_err_t bicl_imap_erase(bicl_interval_map_t *m, bicl_interval_t iv) {
    if (!m) return BICL_ERR_INVALID_ARG;
    if (bicl_ival_is_empty(iv) || m->count == 0u) return BICL_OK;

    size_t first = bicl_map_bsearch_upper_gt(m->data, m->count, iv.lower);
    size_t last  = bicl_map_bsearch_lower_ge(m->data, m->count, iv.upper);
    if (first == last) return BICL_OK;

    bicl_map_segment_t rem[2];
    size_t rcount = 0u;
    if (m->data[first].interval.lower < iv.lower) {
        rem[rcount].interval = bicl_ival_right_open(m->data[first].interval.lower, iv.lower);
        rem[rcount].value    = m->data[first].value;
        rcount++;
    }
    if (m->data[last - 1u].interval.upper > iv.upper) {
        rem[rcount].interval = bicl_ival_right_open(iv.upper, m->data[last - 1u].interval.upper);
        rem[rcount].value    = m->data[last - 1u].value;
        rcount++;
    }
    return bicl_imap_splice(m, first, last, rem, rcount);
}

BICL_API bicl_err_t bicl_imap_set(bicl_interval_map_t *m, bicl_interval_t iv, int64_t val) {
    if (!m) return BICL_ERR_INVALID_ARG;
    if (bicl_ival_is_empty(iv)) return BICL_OK;

    bool absorbs = bicl_traits_absorbs(m->traits);
    if (absorbs && val == m->identity) {
        return bicl_imap_erase(m, iv);
    }

    size_t first     = bicl_map_bsearch_upper_gt(m->data, m->count, iv.lower);
    size_t last      = bicl_map_bsearch_lower_ge(m->data, m->count, iv.upper);
    size_t rep_first = (first > 0u) ? (first - 1u) : 0u;
    size_t rep_last  = (last < m->count) ? (last + 1u) : m->count;

    bicl_map_segment_t pieces[5];
    size_t pcount = 0u;

    if (first > 0u) {
        bicl_push_coalesce_seg(
            pieces, &pcount,
            m->data[first - 1u].interval,
            m->data[first - 1u].value,
            false, m->identity);
    }
    if (first < last && m->data[first].interval.lower < iv.lower) {
        bicl_push_coalesce_seg(
            pieces, &pcount,
            bicl_ival_right_open(m->data[first].interval.lower, iv.lower),
            m->data[first].value,
            false, m->identity);
    }

    bicl_push_coalesce_seg(pieces, &pcount, iv, val, absorbs, m->identity);

    if (first < last && m->data[last - 1u].interval.upper > iv.upper) {
        bicl_push_coalesce_seg(
            pieces, &pcount,
            bicl_ival_right_open(iv.upper, m->data[last - 1u].interval.upper),
            m->data[last - 1u].value,
            false, m->identity);
    }
    if (last < m->count) {
        bicl_push_coalesce_seg(
            pieces, &pcount,
            m->data[last].interval,
            m->data[last].value,
            false, m->identity);
    }

    return bicl_imap_splice(m, rep_first, rep_last, pieces, pcount);
}

BICL_API bool bicl_imap_query_point(const bicl_interval_map_t *m, int64_t x, int64_t *out_val) {
    if (!m) {
        if (out_val) *out_val = 0;
        return false;
    }
    size_t idx = bicl_map_bsearch_upper_gt(m->data, m->count, x);
    if (idx < m->count && m->data[idx].interval.lower <= x) {
        if (out_val) *out_val = m->data[idx].value;
        return true;
    }
    if (out_val) *out_val = m->identity;
    return false;
}

BICL_API bool bicl_imap_contains_point(const bicl_interval_map_t *m, int64_t x) {
    return bicl_imap_query_point(m, x, NULL);
}

BICL_API bool bicl_imap_intersects_interval(const bicl_interval_map_t *m, bicl_interval_t query) {
    if (!m || bicl_ival_is_empty(query) || m->count == 0u) return false;
    size_t idx = bicl_map_bsearch_upper_gt(m->data, m->count, query.lower);
    return (idx < m->count) && (m->data[idx].interval.lower < query.upper);
}

BICL_API bicl_map_slice_t bicl_imap_overlap_range(
    const bicl_interval_map_t *m,
    bicl_interval_t            query)
{
    bicl_map_slice_t slice = { NULL, 0u, 0u };
    if (!m || bicl_ival_is_empty(query) || m->count == 0u) return slice;

    size_t first = bicl_map_bsearch_upper_gt(m->data, m->count, query.lower);
    size_t last  = bicl_map_bsearch_lower_ge(m->data, m->count, query.upper);
    if (first >= last) return slice;

    slice.items       = &m->data[first];
    slice.count       = last - first;
    slice.first_index = first;
    return slice;
}

BICL_API size_t bicl_imap_iterative_size(const bicl_interval_map_t *m) {
    return m ? m->count : 0u;
}

BICL_API uint64_t bicl_imap_cardinality(const bicl_interval_map_t *m) {
    if (!m) return 0u;
    uint64_t total = 0u;
    for (size_t i = 0u; i < m->count; ++i) {
        total += bicl_ival_length(m->data[i].interval);
    }
    return total;
}

BICL_API bicl_interval_t bicl_imap_hull(const bicl_interval_map_t *m) {
    if (!m || m->count == 0u) return bicl_ival_empty();
    return bicl_ival_right_open(m->data[0].interval.lower, m->data[m->count - 1u].interval.upper);
}

BICL_API bool bicl_imap_equal(const bicl_interval_map_t *a, const bicl_interval_map_t *b) {
    if (!a || !b) return a == b;
    if (a->count != b->count) return false;
    for (size_t i = 0u; i < a->count; ++i) {
        if (a->data[i].interval.lower != b->data[i].interval.lower ||
            a->data[i].interval.upper != b->data[i].interval.upper ||
            a->data[i].value != b->data[i].value)
        {
            return false;
        }
    }
    return true;
}

BICL_API bicl_map_segment_t bicl_imap_at(const bicl_interval_map_t *m, size_t idx) {
    if (!m || idx >= m->count) {
        bicl_map_segment_t empty = { bicl_ival_empty(), m ? m->identity : 0 };
        return empty;
    }
    return m->data[idx];
}

BICL_API bicl_map_iter_t bicl_imap_iter_begin(const bicl_interval_map_t *m) {
    bicl_map_iter_t it = { m ? m->data : NULL, m ? m->count : 0u, 0u };
    return it;
}

BICL_API bool bicl_imap_iter_next(bicl_map_iter_t *it, bicl_map_segment_t *out_seg) {
    if (!it || it->index >= it->count) return false;
    if (out_seg) *out_seg = it->data[it->index];
    it->index++;
    return true;
}
/* --- End bicl_map.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BICL_IMPLEMENTATION_INCLUDED */
#endif /* BICL_IMPLEMENTATION */
