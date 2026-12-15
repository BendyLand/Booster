/*
 * bicl_internal.h - Internal binary-search & memory helpers for Boost.ICL C11 port
 */

#ifndef BICL_INTERNAL_H_INCLUDED
#define BICL_INTERNAL_H_INCLUDED

#include "bicl.h"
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
