/*
 * bgeom_internal.h - Internal memory & geometry helpers for Boost.Geometry C11 port
 */

#ifndef BGEOM_INTERNAL_H_INCLUDED
#define BGEOM_INTERNAL_H_INCLUDED

#include "bgeom.h"
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef BGEOM_INTERNAL
#  if defined(BGEOM_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BGEOM_INTERNAL static __attribute__((unused))
#    else
#      define BGEOM_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BGEOM_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BGEOM_INTERNAL
#  endif
#endif

#define BGEOM_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

static inline bgeom_alloc_t *bgeom_resolve_alloc(bgeom_alloc_t *a) {
    return a ? a : bgeom_default_alloc();
}

static inline void *bgeom_alloc_mem(bgeom_alloc_t *a, size_t bytes) {
    if (bytes == 0) bytes = 1u;
    return a->alloc_fn(bytes, BGEOM_DEFAULT_ALIGN, a->ctx);
}

static inline void bgeom_free_mem(bgeom_alloc_t *a, void *ptr, size_t bytes) {
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    a->free_fn(ptr, bytes, BGEOM_DEFAULT_ALIGN, a->ctx);
}

static inline double bgeom_min_d(double a, double b) {
    return (a < b) ? a : b;
}

static inline double bgeom_max_d(double a, double b) {
    return (a > b) ? a : b;
}

static inline double bgeom_clamp_d(double v, double lo, double hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

/* R-tree node definition shared with internal tree operations */
struct bgeom_rtree_node {
    bool        is_leaf;
    uint32_t    count;
    bgeom_box_t mbr[BGEOM_RTREE_MAX_ENTRIES + 1u];
    union {
        uint64_t                 ids[BGEOM_RTREE_MAX_ENTRIES + 1u];
        struct bgeom_rtree_node *children[BGEOM_RTREE_MAX_ENTRIES + 1u];
    } u;
};

#endif /* BGEOM_INTERNAL_H_INCLUDED */
