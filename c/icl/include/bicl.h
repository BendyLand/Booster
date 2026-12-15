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
