/*
 * single_header/bgeom.h - Single-Header Pure C11 Boost.Geometry Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -lm):
 *     In ONE .c file before including this header:
 *       #define BGEOM_IMPLEMENTATION
 *       #include "bgeom.h"
 *     In all other files:
 *       #include "bgeom.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -lm):
 *       #define BGEOM_HEADER_ONLY
 *       #include "bgeom.h"
 */
#ifdef BGEOM_HEADER_ONLY
#  ifndef BGEOM_STATIC
#    define BGEOM_STATIC
#  endif
#  ifndef BGEOM_IMPLEMENTATION
#    define BGEOM_IMPLEMENTATION
#  endif
#endif

/*
 * bgeom.h - Pure C11 Port of Boost.Geometry
 *
 * Zero-dependency ISO C11 computational geometry & spatial indexing library
 * (sharing only the common `booster_alloc_t` callback struct signature):
 *   1. 2D Primitives & Exact Geometric Predicates:
 *      - `bgeom_point_t`, `bgeom_segment_t`, `bgeom_box_t` (AABB),
 *        `bgeom_poly_t` (dynamic vertex ring), `bgeom_multi_poly_t`.
 *      - Distances (`point_point`, `point_segment`, `point_box`), box queries,
 *        orientation & exact/collinear `bgeom_segment_intersects`.
 *   2. Polygon Algorithms & Convex Hull:
 *      - `bgeom_poly_signed_area`, `bgeom_poly_area`, `bgeom_poly_perimeter`,
 *        `bgeom_poly_centroid`, `bgeom_poly_envelope`, `bgeom_poly_correct`
 *        (CCW outer winding & duplicate-vertex cleanup),
 *        `bgeom_poly_contains_point` (`BGEOM_OUTSIDE`, `BGEOM_BOUNDARY`,
 *        `BGEOM_INSIDE`), and `bgeom_convex_hull` (Andrew's Monotone Chain
 *        O(n log n)).
 *   3. 2D Polygon Boolean Operations:
 *      - `bgeom_convex_intersect`: Sutherland-Hodgman convex clipping.
 *      - `bgeom_poly_boolean`: General simple-polygon `BGEOM_BOOL_INTERSECTION`,
 *        `BGEOM_BOOL_UNION`, and `BGEOM_BOOL_DIFFERENCE` via canonical planar
 *        edge-intersection graph subdivision & minimal-face traversal.
 *   4. Dynamic Balanced Spatial R-Tree (`bgeom_rtree_t` = `index::rtree`):
 *      - `max_entries = 8` with Guttman quadratic node splitting, `insert`,
 *        `remove` (CondenseTree + level-preserving reinsertion), `size`,
 *        `query_intersects` (AABB range search), and `query_nearest`
 *        (branch-and-bound min-MINDIST priority-queue KNN search).
 */

#ifndef BGEOM_H_INCLUDED
#define BGEOM_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BGEOM_API
#  if defined(BGEOM_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BGEOM_API static __attribute__((unused))
#    else
#      define BGEOM_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BGEOM_SHARED_BUILD)
#      define BGEOM_API __declspec(dllexport)
#    elif defined(BGEOM_SHARED)
#      define BGEOM_API __declspec(dllimport)
#    else
#      define BGEOM_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BGEOM_API __attribute__((visibility("default")))
#  else
#    define BGEOM_API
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

typedef booster_alloc_t bgeom_alloc_t;

BGEOM_API bgeom_alloc_t *bgeom_default_alloc(void);

/* -------------------------------------------------------------------------
 * Constants & Error Codes
 * ------------------------------------------------------------------------- */
#define BGEOM_EPSILON           1e-12
#define BGEOM_RTREE_MAX_ENTRIES 8u
#define BGEOM_RTREE_MIN_ENTRIES 3u

typedef enum bgeom_err {
    BGEOM_OK = 0,
    BGEOM_ERR_INVALID_ARG,
    BGEOM_ERR_OOM,
    BGEOM_ERR_DEGENERATE
} bgeom_err_t;

BGEOM_API const char *bgeom_err_str(bgeom_err_t err);

/* =========================================================================
 * 1. 2D Geometric Primitives (`point`, `segment`, `box`, `poly`, `multi_poly`)
 * ========================================================================= */
typedef struct bgeom_point {
    double x;
    double y;
} bgeom_point_t;

typedef struct bgeom_segment {
    bgeom_point_t a;
    bgeom_point_t b;
} bgeom_segment_t;

typedef struct bgeom_box {
    bgeom_point_t min;
    bgeom_point_t max;
} bgeom_box_t;

typedef struct bgeom_poly {
    bgeom_point_t *pts;
    size_t         count;
    size_t         cap;
    bgeom_alloc_t *alloc;
} bgeom_poly_t;

typedef struct bgeom_multi_poly {
    bgeom_poly_t  *polys;
    size_t         count;
    size_t         cap;
    bgeom_alloc_t *alloc;
} bgeom_multi_poly_t;

static inline bgeom_point_t bgeom_point(double x, double y) {
    bgeom_point_t p;
    p.x = x;
    p.y = y;
    return p;
}

static inline bgeom_segment_t bgeom_segment(bgeom_point_t a, bgeom_point_t b) {
    bgeom_segment_t s;
    s.a = a;
    s.b = b;
    return s;
}

static inline bgeom_box_t bgeom_box(double min_x, double min_y, double max_x, double max_y) {
    bgeom_box_t b;
    b.min.x = min_x;
    b.min.y = min_y;
    b.max.x = max_x;
    b.max.y = max_y;
    return b;
}

/* Dynamic Polygon Ring Lifecycle */
BGEOM_API void        bgeom_poly_init(bgeom_poly_t *poly, bgeom_alloc_t *alloc);
BGEOM_API bgeom_err_t bgeom_poly_from_points(
    bgeom_poly_t        *poly,
    const bgeom_point_t *pts,
    size_t               count,
    bgeom_alloc_t       *alloc);
BGEOM_API void        bgeom_poly_destroy(bgeom_poly_t *poly);
BGEOM_API void        bgeom_poly_clear(bgeom_poly_t *poly);
BGEOM_API bgeom_err_t bgeom_poly_reserve(bgeom_poly_t *poly, size_t min_cap);
BGEOM_API bgeom_err_t bgeom_poly_push(bgeom_poly_t *poly, bgeom_point_t pt);
BGEOM_API bgeom_err_t bgeom_poly_copy(bgeom_poly_t *dst, const bgeom_poly_t *src, bgeom_alloc_t *alloc);

/* Multi-Polygon Lifecycle */
BGEOM_API void        bgeom_multi_poly_init(bgeom_multi_poly_t *mp, bgeom_alloc_t *alloc);
BGEOM_API void        bgeom_multi_poly_destroy(bgeom_multi_poly_t *mp);
BGEOM_API void        bgeom_multi_poly_clear(bgeom_multi_poly_t *mp);
BGEOM_API bgeom_err_t bgeom_multi_poly_push_move(bgeom_multi_poly_t *mp, bgeom_poly_t *poly);
BGEOM_API double      bgeom_multi_poly_area(const bgeom_multi_poly_t *mp);

/* =========================================================================
 * 2. Core Distances, AABB Queries, & Segment Intersection
 * ========================================================================= */
BGEOM_API bool        bgeom_point_approx_eq(bgeom_point_t a, bgeom_point_t b, double eps);
BGEOM_API double      bgeom_distance_sq_point_point(bgeom_point_t a, bgeom_point_t b);
BGEOM_API double      bgeom_distance_point_point(bgeom_point_t a, bgeom_point_t b);
BGEOM_API double      bgeom_distance_sq_point_segment(bgeom_point_t p, bgeom_segment_t seg);
BGEOM_API double      bgeom_distance_point_segment(bgeom_point_t p, bgeom_segment_t seg);
BGEOM_API double      bgeom_distance_sq_point_box(bgeom_point_t p, bgeom_box_t box);
BGEOM_API double      bgeom_distance_point_box(bgeom_point_t p, bgeom_box_t box);

/* Axis-Aligned Bounding Box (AABB) Operations */
BGEOM_API bgeom_box_t bgeom_box_empty(void);
BGEOM_API bool        bgeom_box_is_valid(bgeom_box_t box);
BGEOM_API bgeom_box_t bgeom_box_expand_point(bgeom_box_t box, bgeom_point_t p);
BGEOM_API bgeom_box_t bgeom_box_expand(bgeom_box_t a, bgeom_box_t b);
BGEOM_API bool        bgeom_box_intersects(bgeom_box_t a, bgeom_box_t b);
BGEOM_API bool        bgeom_box_contains_point(bgeom_box_t box, bgeom_point_t p);
BGEOM_API double      bgeom_box_area(bgeom_box_t box);

/* Orientation & Exact/Collinear Segment Intersection */
BGEOM_API double      bgeom_orient2d(bgeom_point_t a, bgeom_point_t b, bgeom_point_t c);

typedef enum bgeom_seg_hit {
    BGEOM_SEG_DISJOINT = 0,
    BGEOM_SEG_POINT    = 1,
    BGEOM_SEG_OVERLAP  = 2
} bgeom_seg_hit_t;

BGEOM_API bgeom_seg_hit_t bgeom_segment_intersect_ex(
    bgeom_segment_t s1,
    bgeom_segment_t s2,
    bgeom_point_t  *opt_out_p0,
    bgeom_point_t  *opt_out_p1);

BGEOM_API bool bgeom_segment_intersects(
    bgeom_segment_t s1,
    bgeom_segment_t s2,
    bgeom_point_t  *opt_out_pt);

/* =========================================================================
 * 3. Polygon Properties, Point-in-Polygon, & Convex Hull
 * ========================================================================= */
typedef enum bgeom_point_loc {
    BGEOM_OUTSIDE  = 0,
    BGEOM_BOUNDARY = 1,
    BGEOM_INSIDE   = 2
} bgeom_point_loc_t;

/* Signed shoelace area (> 0 for CCW, < 0 for CW) */
BGEOM_API double            bgeom_poly_signed_area(const bgeom_poly_t *poly);
BGEOM_API double            bgeom_poly_area(const bgeom_poly_t *poly);
BGEOM_API double            bgeom_poly_perimeter(const bgeom_poly_t *poly);
BGEOM_API bool              bgeom_poly_centroid(const bgeom_poly_t *poly, bgeom_point_t *out_centroid);
BGEOM_API bool              bgeom_poly_envelope(const bgeom_poly_t *poly, bgeom_box_t *out_box);

/* Enforces CCW outer winding and removes duplicate consecutive/closing vertices */
BGEOM_API void              bgeom_poly_correct(bgeom_poly_t *poly);

/* Exact boundary test + ray-casting Jordan curve point-in-polygon predicate */
BGEOM_API bgeom_point_loc_t bgeom_poly_contains_point(const bgeom_poly_t *poly, bgeom_point_t pt);

/* Andrew's Monotone Chain O(n log n) CCW convex hull */
BGEOM_API bgeom_err_t       bgeom_convex_hull(
    const bgeom_point_t *pts,
    size_t               count,
    bgeom_poly_t        *out_hull,
    bgeom_alloc_t       *alloc);

/* =========================================================================
 * 4. 2D Polygon Boolean Operations
 * ========================================================================= */
/* Sutherland-Hodgman O(N * M) convex polygon clipping (`out_poly` initialized by caller or freshly written) */
BGEOM_API bgeom_err_t bgeom_convex_intersect(
    const bgeom_poly_t *subject,
    const bgeom_poly_t *convex_clip,
    bgeom_poly_t       *out_poly,
    bgeom_alloc_t      *alloc);

typedef enum bgeom_bool_op {
    BGEOM_BOOL_INTERSECTION = 0,
    BGEOM_BOOL_UNION        = 1,
    BGEOM_BOOL_DIFFERENCE   = 2
} bgeom_bool_op_t;

/*
 * General simple-polygon boolean operations (`A op B`):
 *   Produces 0, 1, or multiple output polygon rings in `out_result`
 *   (CCW outer boundary rings; if `A \ B` punches an interior hole strictly
 *   inside `A`, the hole ring has CW winding so `bgeom_multi_poly_area` is exact).
 */
BGEOM_API bgeom_err_t bgeom_poly_boolean(
    const bgeom_poly_t *a,
    const bgeom_poly_t *b,
    bgeom_bool_op_t     op,
    bgeom_multi_poly_t *out_result,
    bgeom_alloc_t      *alloc);

/* =========================================================================
 * 5. Spatial R-Tree (`bgeom_rtree_t` = `boost::geometry::index::rtree`)
 * ========================================================================= */
typedef struct bgeom_rtree_node bgeom_rtree_node_t;

typedef struct bgeom_rtree {
    bgeom_rtree_node_t *root;
    size_t              num_items;
    uint32_t            height;
    bgeom_alloc_t      *alloc;
} bgeom_rtree_t;

BGEOM_API void        bgeom_rtree_init(bgeom_rtree_t *tree, bgeom_alloc_t *alloc);
BGEOM_API void        bgeom_rtree_destroy(bgeom_rtree_t *tree);
BGEOM_API void        bgeom_rtree_clear(bgeom_rtree_t *tree);
BGEOM_API size_t      bgeom_rtree_size(const bgeom_rtree_t *tree);

BGEOM_API bgeom_err_t bgeom_rtree_insert(bgeom_rtree_t *tree, bgeom_box_t bbox, uint64_t id);
BGEOM_API bool        bgeom_rtree_remove(bgeom_rtree_t *tree, bgeom_box_t bbox, uint64_t id);

/*
 * Range query: finds entries whose AABB intersects `query_box`.
 *   - If `out_ids != NULL`, writes up to `cap` matching IDs and returns the
 *     number of IDs written (`<= cap`).
 *   - If `out_ids == NULL`, counts and returns the total number of matches.
 */
BGEOM_API size_t bgeom_rtree_query_intersects(
    const bgeom_rtree_t *tree,
    bgeom_box_t          query_box,
    uint64_t            *out_ids,
    size_t               cap);

/*
 * Branch-and-bound min-MINDIST priority-queue K-Nearest Neighbors search:
 *   Writes up to `k` nearest entry IDs ordered by `(min_dist_sq ASC, id ASC)`
 *   into `out_ids` and returns the number of neighbors found (`min(k, size)`).
 */
BGEOM_API size_t bgeom_rtree_query_nearest(
    const bgeom_rtree_t *tree,
    bgeom_point_t        point,
    size_t               k,
    uint64_t            *out_ids);

#ifdef __cplusplus
}
#endif

#endif /* BGEOM_H_INCLUDED */

#ifdef BGEOM_IMPLEMENTATION
#ifndef BGEOM_IMPLEMENTATION_INCLUDED
#define BGEOM_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BGEOM_AMALGAMATED 1

/* --- Begin bgeom_internal.h --- */
/*
 * bgeom_internal.h - Internal memory & geometry helpers for Boost.Geometry C11 port
 */

#ifndef BGEOM_INTERNAL_H_INCLUDED
#define BGEOM_INTERNAL_H_INCLUDED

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
/* --- End bgeom_internal.h --- */

/* --- Begin bgeom_prim_poly.c --- */
/*
 * bgeom_prim_poly.c - Default allocator, 2D primitives, predicates, polygons, and convex hull
 */


/* -------------------------------------------------------------------------
 * Default Allocator & Error Strings
 * ------------------------------------------------------------------------- */
static void *bgeom_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0) bytes = 1u;
    if (align <= 16u) return malloc(bytes);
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

static void bgeom_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) return;
    if (align <= 16u) free(ptr);
    else              free(((void **)ptr)[-1]);
}

static bgeom_alloc_t g_bgeom_default_alloc = {
    bgeom_default_alloc_fn,
    bgeom_default_free_fn,
    NULL
};

BGEOM_API bgeom_alloc_t *bgeom_default_alloc(void) {
    return &g_bgeom_default_alloc;
}

BGEOM_API const char *bgeom_err_str(bgeom_err_t err) {
    switch (err) {
        case BGEOM_OK:              return "ok";
        case BGEOM_ERR_INVALID_ARG: return "invalid argument";
        case BGEOM_ERR_OOM:         return "out of memory";
        case BGEOM_ERR_DEGENERATE:  return "degenerate geometry";
        default:                    return "error";
    }
}

/* -------------------------------------------------------------------------
 * Dynamic Polygon & Multi-Polygon Lifecycle
 * ------------------------------------------------------------------------- */
BGEOM_API void bgeom_poly_init(bgeom_poly_t *poly, bgeom_alloc_t *alloc) {
    if (!poly) return;
    poly->pts   = NULL;
    poly->count = 0;
    poly->cap   = 0;
    poly->alloc = bgeom_resolve_alloc(alloc);
}

BGEOM_API void bgeom_poly_destroy(bgeom_poly_t *poly) {
    if (!poly) return;
    bgeom_alloc_t *a = bgeom_resolve_alloc(poly->alloc);
    if (poly->pts) {
        bgeom_free_mem(a, poly->pts, poly->cap * sizeof(bgeom_point_t));
    }
    poly->pts   = NULL;
    poly->count = 0;
    poly->cap   = 0;
}

BGEOM_API void bgeom_poly_clear(bgeom_poly_t *poly) {
    if (!poly) return;
    poly->count = 0;
}

BGEOM_API bgeom_err_t bgeom_poly_reserve(bgeom_poly_t *poly, size_t min_cap) {
    if (!poly) return BGEOM_ERR_INVALID_ARG;
    poly->alloc = bgeom_resolve_alloc(poly->alloc);
    if (min_cap <= poly->cap) return BGEOM_OK;
    size_t new_cap = poly->cap ? poly->cap * 2u : 8u;
    if (new_cap < min_cap) new_cap = min_cap;
    bgeom_point_t *npts = (bgeom_point_t *)bgeom_alloc_mem(
        poly->alloc, new_cap * sizeof(bgeom_point_t));
    if (!npts) return BGEOM_ERR_OOM;
    if (poly->pts) {
        if (poly->count > 0) {
            memcpy(npts, poly->pts, poly->count * sizeof(bgeom_point_t));
        }
        bgeom_free_mem(poly->alloc, poly->pts, poly->cap * sizeof(bgeom_point_t));
    }
    poly->pts = npts;
    poly->cap = new_cap;
    return BGEOM_OK;
}

BGEOM_API bgeom_err_t bgeom_poly_push(bgeom_poly_t *poly, bgeom_point_t pt) {
    if (!poly) return BGEOM_ERR_INVALID_ARG;
    if (poly->count == poly->cap) {
        bgeom_err_t err = bgeom_poly_reserve(poly, poly->count + 1u);
        if (err != BGEOM_OK) return err;
    }
    poly->pts[poly->count++] = pt;
    return BGEOM_OK;
}

BGEOM_API bgeom_err_t bgeom_poly_from_points(
    bgeom_poly_t        *poly,
    const bgeom_point_t *pts,
    size_t               count,
    bgeom_alloc_t       *alloc)
{
    if (!poly || (count > 0 && !pts)) return BGEOM_ERR_INVALID_ARG;
    bgeom_poly_init(poly, alloc);
    if (count == 0) return BGEOM_OK;
    bgeom_err_t err = bgeom_poly_reserve(poly, count);
    if (err != BGEOM_OK) return err;
    memcpy(poly->pts, pts, count * sizeof(bgeom_point_t));
    poly->count = count;
    return BGEOM_OK;
}

BGEOM_API bgeom_err_t bgeom_poly_copy(
    bgeom_poly_t       *dst,
    const bgeom_poly_t *src,
    bgeom_alloc_t      *alloc)
{
    if (!dst || !src) return BGEOM_ERR_INVALID_ARG;
    return bgeom_poly_from_points(dst, src->pts, src->count, alloc ? alloc : src->alloc);
}

BGEOM_API void bgeom_multi_poly_init(bgeom_multi_poly_t *mp, bgeom_alloc_t *alloc) {
    if (!mp) return;
    mp->polys = NULL;
    mp->count = 0;
    mp->cap   = 0;
    mp->alloc = bgeom_resolve_alloc(alloc);
}

BGEOM_API void bgeom_multi_poly_clear(bgeom_multi_poly_t *mp) {
    if (!mp) return;
    for (size_t i = 0; i < mp->count; ++i) {
        bgeom_poly_destroy(&mp->polys[i]);
    }
    mp->count = 0;
}

BGEOM_API void bgeom_multi_poly_destroy(bgeom_multi_poly_t *mp) {
    if (!mp) return;
    bgeom_multi_poly_clear(mp);
    bgeom_alloc_t *a = bgeom_resolve_alloc(mp->alloc);
    if (mp->polys) {
        bgeom_free_mem(a, mp->polys, mp->cap * sizeof(bgeom_poly_t));
    }
    mp->polys = NULL;
    mp->cap   = 0;
}

BGEOM_API bgeom_err_t bgeom_multi_poly_push_move(bgeom_multi_poly_t *mp, bgeom_poly_t *poly) {
    if (!mp || !poly) return BGEOM_ERR_INVALID_ARG;
    mp->alloc = bgeom_resolve_alloc(mp->alloc);
    if (mp->count == mp->cap) {
        size_t new_cap = mp->cap ? mp->cap * 2u : 4u;
        bgeom_poly_t *npolys = (bgeom_poly_t *)bgeom_alloc_mem(
            mp->alloc, new_cap * sizeof(bgeom_poly_t));
        if (!npolys) return BGEOM_ERR_OOM;
        if (mp->polys) {
            if (mp->count > 0) {
                memcpy(npolys, mp->polys, mp->count * sizeof(bgeom_poly_t));
            }
            bgeom_free_mem(mp->alloc, mp->polys, mp->cap * sizeof(bgeom_poly_t));
        }
        mp->polys = npolys;
        mp->cap   = new_cap;
    }
    mp->polys[mp->count++] = *poly;
    poly->pts   = NULL;
    poly->count = 0;
    poly->cap   = 0;
    return BGEOM_OK;
}

BGEOM_API double bgeom_multi_poly_area(const bgeom_multi_poly_t *mp) {
    if (!mp) return 0.0;
    double total = 0.0;
    for (size_t i = 0; i < mp->count; ++i) {
        total += bgeom_poly_signed_area(&mp->polys[i]);
    }
    return fabs(total);
}

/* -------------------------------------------------------------------------
 * Distances & AABB Operations
 * ------------------------------------------------------------------------- */
BGEOM_API bool bgeom_point_approx_eq(bgeom_point_t a, bgeom_point_t b, double eps) {
    double dx = a.x - b.x;
    double dy = a.y - b.y;
    return (dx * dx + dy * dy) <= (eps * eps);
}

BGEOM_API double bgeom_distance_sq_point_point(bgeom_point_t a, bgeom_point_t b) {
    double dx = a.x - b.x;
    double dy = a.y - b.y;
    return dx * dx + dy * dy;
}

BGEOM_API double bgeom_distance_point_point(bgeom_point_t a, bgeom_point_t b) {
    return hypot(a.x - b.x, a.y - b.y);
}

BGEOM_API double bgeom_distance_sq_point_segment(bgeom_point_t p, bgeom_segment_t seg) {
    double vx = seg.b.x - seg.a.x;
    double vy = seg.b.y - seg.a.y;
    double wx = p.x - seg.a.x;
    double wy = p.y - seg.a.y;
    double len_sq = vx * vx + vy * vy;
    if (len_sq <= 0.0) {
        return wx * wx + wy * wy;
    }
    double t = (wx * vx + wy * vy) / len_sq;
    t = bgeom_clamp_d(t, 0.0, 1.0);
    double cx = seg.a.x + t * vx;
    double cy = seg.a.y + t * vy;
    double dx = p.x - cx;
    double dy = p.y - cy;
    return dx * dx + dy * dy;
}

BGEOM_API double bgeom_distance_point_segment(bgeom_point_t p, bgeom_segment_t seg) {
    return sqrt(bgeom_distance_sq_point_segment(p, seg));
}

BGEOM_API double bgeom_distance_sq_point_box(bgeom_point_t p, bgeom_box_t box) {
    if (!bgeom_box_is_valid(box)) return INFINITY;
    double dx = 0.0;
    if (p.x < box.min.x)      dx = box.min.x - p.x;
    else if (p.x > box.max.x) dx = p.x - box.max.x;

    double dy = 0.0;
    if (p.y < box.min.y)      dy = box.min.y - p.y;
    else if (p.y > box.max.y) dy = p.y - box.max.y;

    return dx * dx + dy * dy;
}

BGEOM_API double bgeom_distance_point_box(bgeom_point_t p, bgeom_box_t box) {
    double dsq = bgeom_distance_sq_point_box(p, box);
    return isfinite(dsq) ? sqrt(dsq) : INFINITY;
}

BGEOM_API bgeom_box_t bgeom_box_empty(void) {
    return bgeom_box(DBL_MAX, DBL_MAX, -DBL_MAX, -DBL_MAX);
}

BGEOM_API bool bgeom_box_is_valid(bgeom_box_t box) {
    return (box.min.x <= box.max.x) && (box.min.y <= box.max.y);
}

BGEOM_API bgeom_box_t bgeom_box_expand_point(bgeom_box_t box, bgeom_point_t p) {
    if (!bgeom_box_is_valid(box)) {
        return bgeom_box(p.x, p.y, p.x, p.y);
    }
    return bgeom_box(
        bgeom_min_d(box.min.x, p.x),
        bgeom_min_d(box.min.y, p.y),
        bgeom_max_d(box.max.x, p.x),
        bgeom_max_d(box.max.y, p.y));
}

BGEOM_API bgeom_box_t bgeom_box_expand(bgeom_box_t a, bgeom_box_t b) {
    if (!bgeom_box_is_valid(a)) return b;
    if (!bgeom_box_is_valid(b)) return a;
    return bgeom_box(
        bgeom_min_d(a.min.x, b.min.x),
        bgeom_min_d(a.min.y, b.min.y),
        bgeom_max_d(a.max.x, b.max.x),
        bgeom_max_d(a.max.y, b.max.y));
}

BGEOM_API bool bgeom_box_intersects(bgeom_box_t a, bgeom_box_t b) {
    if (!bgeom_box_is_valid(a) || !bgeom_box_is_valid(b)) return false;
    return (a.min.x <= b.max.x) && (a.max.x >= b.min.x) &&
           (a.min.y <= b.max.y) && (a.max.y >= b.min.y);
}

BGEOM_API bool bgeom_box_contains_point(bgeom_box_t box, bgeom_point_t p) {
    if (!bgeom_box_is_valid(box)) return false;
    return (p.x >= box.min.x) && (p.x <= box.max.x) &&
           (p.y >= box.min.y) && (p.y <= box.max.y);
}

BGEOM_API double bgeom_box_area(bgeom_box_t box) {
    if (!bgeom_box_is_valid(box)) return 0.0;
    return (box.max.x - box.min.x) * (box.max.y - box.min.y);
}

/* -------------------------------------------------------------------------
 * Orientation & Exact / Collinear Segment Intersection
 * ------------------------------------------------------------------------- */
BGEOM_API double bgeom_orient2d(bgeom_point_t a, bgeom_point_t b, bgeom_point_t c) {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

BGEOM_API bgeom_seg_hit_t bgeom_segment_intersect_ex(
    bgeom_segment_t s1,
    bgeom_segment_t s2,
    bgeom_point_t  *opt_out_p0,
    bgeom_point_t  *opt_out_p1)
{
    double rx = s1.b.x - s1.a.x;
    double ry = s1.b.y - s1.a.y;
    double sx = s2.b.x - s2.a.x;
    double sy = s2.b.y - s2.a.y;

    double len1_sq = rx * rx + ry * ry;
    double len2_sq = sx * sx + sy * sy;

    /* Degenerate point-segment cases */
    if (len1_sq <= BGEOM_EPSILON * BGEOM_EPSILON) {
        if (bgeom_distance_sq_point_segment(s1.a, s2) <= BGEOM_EPSILON * BGEOM_EPSILON) {
            if (opt_out_p0) *opt_out_p0 = s1.a;
            if (opt_out_p1) *opt_out_p1 = s1.a;
            return BGEOM_SEG_POINT;
        }
        return BGEOM_SEG_DISJOINT;
    }
    if (len2_sq <= BGEOM_EPSILON * BGEOM_EPSILON) {
        if (bgeom_distance_sq_point_segment(s2.a, s1) <= BGEOM_EPSILON * BGEOM_EPSILON) {
            if (opt_out_p0) *opt_out_p0 = s2.a;
            if (opt_out_p1) *opt_out_p1 = s2.a;
            return BGEOM_SEG_POINT;
        }
        return BGEOM_SEG_DISJOINT;
    }

    double scale = bgeom_max_d(1.0, bgeom_max_d(fabs(rx) + fabs(ry), fabs(sx) + fabs(sy)));
    double eps_pt = BGEOM_EPSILON * scale;

    /* AABB quick reject */
    double min1x = bgeom_min_d(s1.a.x, s1.b.x) - eps_pt;
    double max1x = bgeom_max_d(s1.a.x, s1.b.x) + eps_pt;
    double min1y = bgeom_min_d(s1.a.y, s1.b.y) - eps_pt;
    double max1y = bgeom_max_d(s1.a.y, s1.b.y) + eps_pt;
    double min2x = bgeom_min_d(s2.a.x, s2.b.x);
    double max2x = bgeom_max_d(s2.a.x, s2.b.x);
    double min2y = bgeom_min_d(s2.a.y, s2.b.y);
    double max2y = bgeom_max_d(s2.a.y, s2.b.y);
    if (max1x < min2x || min1x > max2x || max1y < min2y || min1y > max2y) {
        return BGEOM_SEG_DISJOINT;
    }

    double qpx = s2.a.x - s1.a.x;
    double qpy = s2.a.y - s1.a.y;
    double rxs = rx * sy - ry * sx;
    double qpxr = qpx * ry - qpy * rx;
    double col_eps = BGEOM_EPSILON * scale * scale;

    if (fabs(rxs) <= col_eps) {
        /* Parallel or collinear */
        if (fabs(qpxr) > col_eps) {
            return BGEOM_SEG_DISJOINT;
        }
        double t0 = (qpx * rx + qpy * ry) / len1_sq;
        double t1 = t0 + (sx * rx + sy * ry) / len1_sq;
        double tmin = bgeom_min_d(t0, t1);
        double tmax = bgeom_max_d(t0, t1);
        double lo = bgeom_max_d(0.0, tmin);
        double hi = bgeom_min_d(1.0, tmax);
        if (lo > hi + BGEOM_EPSILON) {
            return BGEOM_SEG_DISJOINT;
        }
        lo = bgeom_clamp_d(lo, 0.0, 1.0);
        hi = bgeom_clamp_d(hi, 0.0, 1.0);
        bgeom_point_t p0 = bgeom_point(s1.a.x + lo * rx, s1.a.y + lo * ry);
        bgeom_point_t p1 = bgeom_point(s1.a.x + hi * rx, s1.a.y + hi * ry);
        if (opt_out_p0) *opt_out_p0 = p0;
        if (opt_out_p1) *opt_out_p1 = p1;
        if (bgeom_point_approx_eq(p0, p1, eps_pt)) {
            return BGEOM_SEG_POINT;
        }
        return BGEOM_SEG_OVERLAP;
    }

    /* Non-parallel lines: check exact endpoint coincidence first for zero rounding drift */
    if (bgeom_point_approx_eq(s1.a, s2.a, eps_pt) || bgeom_point_approx_eq(s1.a, s2.b, eps_pt)) {
        if (opt_out_p0) *opt_out_p0 = s1.a;
        if (opt_out_p1) *opt_out_p1 = s1.a;
        return BGEOM_SEG_POINT;
    }
    if (bgeom_point_approx_eq(s1.b, s2.a, eps_pt) || bgeom_point_approx_eq(s1.b, s2.b, eps_pt)) {
        if (opt_out_p0) *opt_out_p0 = s1.b;
        if (opt_out_p1) *opt_out_p1 = s1.b;
        return BGEOM_SEG_POINT;
    }

    double qpxs = qpx * sy - qpy * sx;
    double t = qpxs / rxs;
    double u = qpxr / rxs;
    if (t >= -BGEOM_EPSILON && t <= 1.0 + BGEOM_EPSILON &&
        u >= -BGEOM_EPSILON && u <= 1.0 + BGEOM_EPSILON)
    {
        t = bgeom_clamp_d(t, 0.0, 1.0);
        bgeom_point_t hit = bgeom_point(s1.a.x + t * rx, s1.a.y + t * ry);
        if (opt_out_p0) *opt_out_p0 = hit;
        if (opt_out_p1) *opt_out_p1 = hit;
        return BGEOM_SEG_POINT;
    }

    return BGEOM_SEG_DISJOINT;
}

BGEOM_API bool bgeom_segment_intersects(
    bgeom_segment_t s1,
    bgeom_segment_t s2,
    bgeom_point_t  *opt_out_pt)
{
    return bgeom_segment_intersect_ex(s1, s2, opt_out_pt, NULL) != BGEOM_SEG_DISJOINT;
}

/* -------------------------------------------------------------------------
 * Polygon Properties, Winding Correction, & Point-in-Polygon
 * ------------------------------------------------------------------------- */
BGEOM_API double bgeom_poly_signed_area(const bgeom_poly_t *poly) {
    if (!poly || poly->count < 3u) return 0.0;
    /* Translate relative to pts[0] for numerical stability far from origin */
    double ox = poly->pts[0].x;
    double oy = poly->pts[0].y;
    double sum2 = 0.0;
    size_t n = poly->count;
    for (size_t i = 0; i < n; ++i) {
        size_t j = (i + 1u == n) ? 0u : (i + 1u);
        double xi = poly->pts[i].x - ox;
        double yi = poly->pts[i].y - oy;
        double xj = poly->pts[j].x - ox;
        double yj = poly->pts[j].y - oy;
        sum2 += (xi * yj - xj * yi);
    }
    return 0.5 * sum2;
}

BGEOM_API double bgeom_poly_area(const bgeom_poly_t *poly) {
    return fabs(bgeom_poly_signed_area(poly));
}

BGEOM_API double bgeom_poly_perimeter(const bgeom_poly_t *poly) {
    if (!poly || poly->count < 2u) return 0.0;
    size_t n = poly->count;
    if (n == 2u) {
        return 2.0 * bgeom_distance_point_point(poly->pts[0], poly->pts[1]);
    }
    double perim = 0.0;
    for (size_t i = 0; i < n; ++i) {
        size_t j = (i + 1u == n) ? 0u : (i + 1u);
        perim += bgeom_distance_point_point(poly->pts[i], poly->pts[j]);
    }
    return perim;
}

BGEOM_API bool bgeom_poly_centroid(const bgeom_poly_t *poly, bgeom_point_t *out_centroid) {
    if (!poly || !out_centroid || poly->count == 0) return false;
    if (poly->count == 1u) {
        *out_centroid = poly->pts[0];
        return true;
    }
    if (poly->count == 2u) {
        *out_centroid = bgeom_point(
            0.5 * (poly->pts[0].x + poly->pts[1].x),
            0.5 * (poly->pts[0].y + poly->pts[1].y));
        return true;
    }
    double ox = poly->pts[0].x;
    double oy = poly->pts[0].y;
    double area2 = 0.0;
    double cx_acc = 0.0;
    double cy_acc = 0.0;
    size_t n = poly->count;
    for (size_t i = 0; i < n; ++i) {
        size_t j = (i + 1u == n) ? 0u : (i + 1u);
        double xi = poly->pts[i].x - ox;
        double yi = poly->pts[i].y - oy;
        double xj = poly->pts[j].x - ox;
        double yj = poly->pts[j].y - oy;
        double cross = xi * yj - xj * yi;
        area2  += cross;
        cx_acc += (xi + xj) * cross;
        cy_acc += (yi + yj) * cross;
    }
    if (fabs(area2) <= BGEOM_EPSILON) {
        return false;
    }
    *out_centroid = bgeom_point(
        ox + cx_acc / (3.0 * area2),
        oy + cy_acc / (3.0 * area2));
    return true;
}

BGEOM_API bool bgeom_poly_envelope(const bgeom_poly_t *poly, bgeom_box_t *out_box) {
    if (!poly || !out_box || poly->count == 0) return false;
    bgeom_box_t box = bgeom_box_empty();
    for (size_t i = 0; i < poly->count; ++i) {
        box = bgeom_box_expand_point(box, poly->pts[i]);
    }
    *out_box = box;
    return true;
}

BGEOM_API void bgeom_poly_correct(bgeom_poly_t *poly) {
    if (!poly || poly->count == 0) return;

    /* 1. Compact consecutive duplicate vertices */
    size_t write = 1u;
    for (size_t i = 1u; i < poly->count; ++i) {
        if (!bgeom_point_approx_eq(poly->pts[i], poly->pts[write - 1u], BGEOM_EPSILON)) {
            poly->pts[write++] = poly->pts[i];
        }
    }
    /* 2. Remove duplicate closing vertex matching pts[0] */
    while (write > 1u && bgeom_point_approx_eq(poly->pts[write - 1u], poly->pts[0], BGEOM_EPSILON)) {
        write--;
    }
    poly->count = write;

    /* 3. Enforce CCW outer winding (signed area > 0) */
    if (poly->count >= 3u && bgeom_poly_signed_area(poly) < 0.0) {
        size_t lo = 1u;
        size_t hi = poly->count - 1u;
        while (lo < hi) {
            bgeom_point_t tmp = poly->pts[lo];
            poly->pts[lo] = poly->pts[hi];
            poly->pts[hi] = tmp;
            lo++;
            hi--;
        }
    }
}

BGEOM_API bgeom_point_loc_t bgeom_poly_contains_point(const bgeom_poly_t *poly, bgeom_point_t pt) {
    if (!poly || poly->count == 0) return BGEOM_OUTSIDE;
    if (poly->count == 1u) {
        return bgeom_point_approx_eq(poly->pts[0], pt, BGEOM_EPSILON)
                   ? BGEOM_BOUNDARY
                   : BGEOM_OUTSIDE;
    }
    if (poly->count == 2u) {
        bgeom_segment_t seg = bgeom_segment(poly->pts[0], poly->pts[1]);
        return (bgeom_distance_sq_point_segment(pt, seg) <= BGEOM_EPSILON * BGEOM_EPSILON)
                   ? BGEOM_BOUNDARY
                   : BGEOM_OUTSIDE;
    }

    size_t n = poly->count;
    /* Exact boundary check across all edges first */
    for (size_t i = 0; i < n; ++i) {
        size_t j = (i + 1u == n) ? 0u : (i + 1u);
        bgeom_segment_t edge = bgeom_segment(poly->pts[i], poly->pts[j]);
        if (bgeom_distance_sq_point_segment(pt, edge) <= BGEOM_EPSILON * BGEOM_EPSILON) {
            return BGEOM_BOUNDARY;
        }
    }

    /* Jordan curve ray-casting test along +X ray */
    bool inside = false;
    for (size_t i = 0, j = n - 1u; i < n; j = i++) {
        double xi = poly->pts[i].x;
        double yi = poly->pts[i].y;
        double xj = poly->pts[j].x;
        double yj = poly->pts[j].y;
        if ((yi > pt.y) != (yj > pt.y)) {
            double x_hit = (xj - xi) * (pt.y - yi) / (yj - yi) + xi;
            if (pt.x < x_hit) {
                inside = !inside;
            }
        }
    }
    return inside ? BGEOM_INSIDE : BGEOM_OUTSIDE;
}

/* -------------------------------------------------------------------------
 * Convex Hull (Andrew's Monotone Chain O(n log n) via in-place Heapsort)
 * ------------------------------------------------------------------------- */
static bool bgeom_pt_less_xy(bgeom_point_t a, bgeom_point_t b) {
    if (a.x != b.x) return a.x < b.x;
    return a.y < b.y;
}

static void bgeom_pts_sift_down(bgeom_point_t *arr, size_t start, size_t end) {
    size_t root = start;
    for (;;) {
        size_t child = root * 2u + 1u;
        if (child >= end) break;
        if (child + 1u < end && bgeom_pt_less_xy(arr[child], arr[child + 1u])) {
            child++;
        }
        if (!bgeom_pt_less_xy(arr[root], arr[child])) break;
        bgeom_point_t tmp = arr[root];
        arr[root] = arr[child];
        arr[child] = tmp;
        root = child;
    }
}

static void bgeom_heapsort_pts(bgeom_point_t *arr, size_t n) {
    if (n < 2u) return;
    for (size_t i = n / 2u; i > 0; --i) {
        bgeom_pts_sift_down(arr, i - 1u, n);
    }
    for (size_t end = n - 1u; end > 0; --end) {
        bgeom_point_t tmp = arr[0];
        arr[0] = arr[end];
        arr[end] = tmp;
        bgeom_pts_sift_down(arr, 0, end);
    }
}

BGEOM_API bgeom_err_t bgeom_convex_hull(
    const bgeom_point_t *pts,
    size_t               count,
    bgeom_poly_t        *out_hull,
    bgeom_alloc_t       *alloc)
{
    if (!out_hull || (count > 0 && !pts)) return BGEOM_ERR_INVALID_ARG;
    bgeom_alloc_t *a = bgeom_resolve_alloc(alloc);
    bgeom_poly_init(out_hull, a);
    if (count == 0) return BGEOM_OK;

    bgeom_point_t *sorted = (bgeom_point_t *)bgeom_alloc_mem(a, count * sizeof(bgeom_point_t));
    if (!sorted) return BGEOM_ERR_OOM;
    memcpy(sorted, pts, count * sizeof(bgeom_point_t));
    bgeom_heapsort_pts(sorted, count);

    /* Deduplicate sorted points */
    size_t uniq = 1u;
    for (size_t i = 1u; i < count; ++i) {
        if (!bgeom_point_approx_eq(sorted[i], sorted[uniq - 1u], BGEOM_EPSILON)) {
            sorted[uniq++] = sorted[i];
        }
    }

    if (uniq <= 2u) {
        bgeom_err_t err = bgeom_poly_reserve(out_hull, uniq);
        if (err != BGEOM_OK) {
            bgeom_free_mem(a, sorted, count * sizeof(bgeom_point_t));
            return err;
        }
        memcpy(out_hull->pts, sorted, uniq * sizeof(bgeom_point_t));
        out_hull->count = uniq;
        bgeom_free_mem(a, sorted, count * sizeof(bgeom_point_t));
        return BGEOM_OK;
    }

    bgeom_point_t *hull = (bgeom_point_t *)bgeom_alloc_mem(a, (2u * uniq) * sizeof(bgeom_point_t));
    if (!hull) {
        bgeom_free_mem(a, sorted, count * sizeof(bgeom_point_t));
        return BGEOM_ERR_OOM;
    }

    size_t k = 0;
    /* Lower hull */
    for (size_t i = 0; i < uniq; ++i) {
        while (k >= 2u && bgeom_orient2d(hull[k - 2u], hull[k - 1u], sorted[i]) <= BGEOM_EPSILON) {
            k--;
        }
        hull[k++] = sorted[i];
    }
    /* Upper hull */
    size_t lower_k = k + 1u;
    for (size_t i = uniq - 1u; i > 0; --i) {
        bgeom_point_t p = sorted[i - 1u];
        while (k >= lower_k && bgeom_orient2d(hull[k - 2u], hull[k - 1u], p) <= BGEOM_EPSILON) {
            k--;
        }
        hull[k++] = p;
    }
    k--; /* Last point duplicates sorted[0] */

    bgeom_err_t err = bgeom_poly_reserve(out_hull, k);
    if (err == BGEOM_OK) {
        memcpy(out_hull->pts, hull, k * sizeof(bgeom_point_t));
        out_hull->count = k;
    }

    bgeom_free_mem(a, hull, (2u * uniq) * sizeof(bgeom_point_t));
    bgeom_free_mem(a, sorted, count * sizeof(bgeom_point_t));
    return err;
}
/* --- End bgeom_prim_poly.c --- */

/* --- Begin bgeom_boolean.c --- */
/*
 * bgeom_boolean.c - Sutherland-Hodgman convex clipping & general 2D polygon booleans
 */


#define BGEOM_TWO_PI 6.28318530717958647692

/* -------------------------------------------------------------------------
 * 1. Sutherland-Hodgman Convex Polygon Intersection (`bgeom_convex_intersect`)
 * ------------------------------------------------------------------------- */
static bgeom_point_t bgeom_sh_line_intersect(
    bgeom_point_t s,
    bgeom_point_t e,
    bgeom_point_t c0,
    bgeom_point_t c1)
{
    double ds = bgeom_orient2d(c0, c1, s);
    double de = bgeom_orient2d(c0, c1, e);
    double denom = ds - de;
    if (fabs(denom) <= BGEOM_EPSILON) {
        return s;
    }
    double t = bgeom_clamp_d(ds / denom, 0.0, 1.0);
    return bgeom_point(s.x + t * (e.x - s.x), s.y + t * (e.y - s.y));
}

BGEOM_API bgeom_err_t bgeom_convex_intersect(
    const bgeom_poly_t *subject,
    const bgeom_poly_t *convex_clip,
    bgeom_poly_t       *out_poly,
    bgeom_alloc_t      *alloc)
{
    if (!subject || !convex_clip || !out_poly) return BGEOM_ERR_INVALID_ARG;
    bgeom_alloc_t *a = bgeom_resolve_alloc(alloc);
    bgeom_poly_init(out_poly, a);

    if (subject->count < 3u || convex_clip->count < 3u) {
        return BGEOM_OK;
    }

    bgeom_poly_t cur;
    bgeom_poly_t clip;
    bgeom_poly_t next;
    bgeom_poly_init(&cur, a);
    bgeom_poly_init(&clip, a);
    bgeom_poly_init(&next, a);

    bgeom_err_t err = bgeom_poly_copy(&cur, subject, a);
    if (err != BGEOM_OK) goto cleanup;
    err = bgeom_poly_copy(&clip, convex_clip, a);
    if (err != BGEOM_OK) goto cleanup;

    bgeom_poly_correct(&cur);
    bgeom_poly_correct(&clip);
    if (cur.count < 3u || clip.count < 3u ||
        bgeom_poly_area(&cur) <= BGEOM_EPSILON ||
        bgeom_poly_area(&clip) <= BGEOM_EPSILON)
    {
        err = BGEOM_OK;
        goto cleanup;
    }

    for (size_t ci = 0; ci < clip.count; ++ci) {
        if (cur.count == 0) break;
        bgeom_point_t c0 = clip.pts[ci];
        bgeom_point_t c1 = clip.pts[(ci + 1u == clip.count) ? 0u : (ci + 1u)];
        double edge_len = bgeom_distance_point_point(c0, c1);
        double half_eps = BGEOM_EPSILON * bgeom_max_d(1.0, edge_len);

        bgeom_poly_clear(&next);
        bgeom_point_t s = cur.pts[cur.count - 1u];
        bool s_in = (bgeom_orient2d(c0, c1, s) >= -half_eps);

        for (size_t si = 0; si < cur.count; ++si) {
            bgeom_point_t e = cur.pts[si];
            bool e_in = (bgeom_orient2d(c0, c1, e) >= -half_eps);

            if (e_in) {
                if (!s_in) {
                    err = bgeom_poly_push(&next, bgeom_sh_line_intersect(s, e, c0, c1));
                    if (err != BGEOM_OK) goto cleanup;
                }
                err = bgeom_poly_push(&next, e);
                if (err != BGEOM_OK) goto cleanup;
            } else if (s_in) {
                err = bgeom_poly_push(&next, bgeom_sh_line_intersect(s, e, c0, c1));
                if (err != BGEOM_OK) goto cleanup;
            }
            s = e;
            s_in = e_in;
        }

        /* Swap cur and next */
        bgeom_poly_t tmp = cur;
        cur  = next;
        next = tmp;
    }

    bgeom_poly_correct(&cur);
    if (cur.count >= 3u && bgeom_poly_area(&cur) > BGEOM_EPSILON) {
        *out_poly = cur;
        bgeom_poly_init(&cur, a);
    }

cleanup:
    bgeom_poly_destroy(&cur);
    bgeom_poly_destroy(&clip);
    bgeom_poly_destroy(&next);
    return err;
}

/* -------------------------------------------------------------------------
 * 2. General Simple-Polygon Boolean Operations (`bgeom_poly_boolean`)
 *    Canonical Planar Arrangement Subdivision + Minimal-Face Cycle Tracing
 * ------------------------------------------------------------------------- */
typedef struct {
    bgeom_point_t *pts;
    size_t         count;
    size_t         cap;
    bgeom_alloc_t *alloc;
} bgeom_vtab_t;

typedef struct {
    uint32_t u;
    uint32_t v;
    bool     used;
} bgeom_dedge_t;

typedef struct {
    bgeom_dedge_t *data;
    size_t         count;
    size_t         cap;
    bgeom_alloc_t *alloc;
} bgeom_dedge_vec_t;

typedef struct {
    double   t;
    uint32_t vid;
} bgeom_edge_split_t;

static bool bgeom_vtab_intern(bgeom_vtab_t *vt, bgeom_point_t pt, double eps, uint32_t *out_id) {
    double eps_sq = eps * eps;
    for (size_t i = 0; i < vt->count; ++i) {
        if (bgeom_distance_sq_point_point(vt->pts[i], pt) <= eps_sq) {
            if (out_id) *out_id = (uint32_t)i;
            return true;
        }
    }
    if (vt->count == vt->cap) {
        size_t new_cap = vt->cap ? vt->cap * 2u : 32u;
        bgeom_point_t *npts = (bgeom_point_t *)bgeom_alloc_mem(
            vt->alloc, new_cap * sizeof(bgeom_point_t));
        if (!npts) return false;
        if (vt->pts) {
            if (vt->count > 0) memcpy(npts, vt->pts, vt->count * sizeof(bgeom_point_t));
            bgeom_free_mem(vt->alloc, vt->pts, vt->cap * sizeof(bgeom_point_t));
        }
        vt->pts = npts;
        vt->cap = new_cap;
    }
    uint32_t id = (uint32_t)vt->count;
    vt->pts[vt->count++] = pt;
    if (out_id) *out_id = id;
    return true;
}

static void bgeom_vtab_destroy(bgeom_vtab_t *vt) {
    if (vt->pts) {
        bgeom_free_mem(vt->alloc, vt->pts, vt->cap * sizeof(bgeom_point_t));
    }
    vt->pts   = NULL;
    vt->count = 0;
    vt->cap   = 0;
}

static bool bgeom_dvec_has(const bgeom_dedge_vec_t *vec, uint32_t u, uint32_t v) {
    for (size_t i = 0; i < vec->count; ++i) {
        if (vec->data[i].u == u && vec->data[i].v == v) return true;
    }
    return false;
}

static bool bgeom_dvec_push_unique(bgeom_dedge_vec_t *vec, uint32_t u, uint32_t v) {
    if (u == v) return true;
    if (bgeom_dvec_has(vec, u, v)) return true;
    if (vec->count == vec->cap) {
        size_t new_cap = vec->cap ? vec->cap * 2u : 32u;
        bgeom_dedge_t *ndata = (bgeom_dedge_t *)bgeom_alloc_mem(
            vec->alloc, new_cap * sizeof(bgeom_dedge_t));
        if (!ndata) return false;
        if (vec->data) {
            if (vec->count > 0) memcpy(ndata, vec->data, vec->count * sizeof(bgeom_dedge_t));
            bgeom_free_mem(vec->alloc, vec->data, vec->cap * sizeof(bgeom_dedge_t));
        }
        vec->data = ndata;
        vec->cap  = new_cap;
    }
    bgeom_dedge_t e;
    e.u    = u;
    e.v    = v;
    e.used = false;
    vec->data[vec->count++] = e;
    return true;
}

static void bgeom_dvec_destroy(bgeom_dedge_vec_t *vec) {
    if (vec->data) {
        bgeom_free_mem(vec->alloc, vec->data, vec->cap * sizeof(bgeom_dedge_t));
    }
    vec->data  = NULL;
    vec->count = 0;
    vec->cap   = 0;
}

static bool bgeom_subdivide_poly(
    const bgeom_poly_t *poly,
    const bgeom_vtab_t *vt,
    double              weld_eps,
    bgeom_dedge_vec_t  *out_edges,
    bgeom_alloc_t      *alloc)
{
    if (vt->count == 0) return true;
    bgeom_edge_split_t *splits = (bgeom_edge_split_t *)bgeom_alloc_mem(
        alloc, vt->count * sizeof(bgeom_edge_split_t));
    if (!splits) return false;

    double eps_sq = weld_eps * weld_eps;
    size_t n = poly->count;

    for (size_t i = 0; i < n; ++i) {
        bgeom_point_t p0 = poly->pts[i];
        bgeom_point_t p1 = poly->pts[(i + 1u == n) ? 0u : (i + 1u)];
        double dx = p1.x - p0.x;
        double dy = p1.y - p0.y;
        double len_sq = dx * dx + dy * dy;
        if (len_sq <= eps_sq) continue;

        bgeom_segment_t seg = bgeom_segment(p0, p1);
        size_t ns = 0;
        for (size_t k = 0; k < vt->count; ++k) {
            if (bgeom_distance_sq_point_segment(vt->pts[k], seg) <= eps_sq) {
                double t = ((vt->pts[k].x - p0.x) * dx + (vt->pts[k].y - p0.y) * dy) / len_sq;
                splits[ns].t   = bgeom_clamp_d(t, 0.0, 1.0);
                splits[ns].vid = (uint32_t)k;
                ns++;
            }
        }

        /* Insertion sort splits along parameter t */
        for (size_t a = 1u; a < ns; ++a) {
            bgeom_edge_split_t key = splits[a];
            size_t b = a;
            while (b > 0 && splits[b - 1u].t > key.t) {
                splits[b] = splits[b - 1u];
                b--;
            }
            splits[b] = key;
        }

        for (size_t a = 0; a + 1u < ns; ++a) {
            if (splits[a].vid != splits[a + 1u].vid) {
                if (!bgeom_dvec_push_unique(out_edges, splits[a].vid, splits[a + 1u].vid)) {
                    bgeom_free_mem(alloc, splits, vt->count * sizeof(bgeom_edge_split_t));
                    return false;
                }
            }
        }
    }

    bgeom_free_mem(alloc, splits, vt->count * sizeof(bgeom_edge_split_t));
    return true;
}

static void bgeom_simplify_ring(bgeom_poly_t *ring, double weld_eps) {
    bool changed = true;
    while (changed && ring->count >= 3u) {
        changed = false;
        /* 1. Remove consecutive duplicates */
        size_t w = 1u;
        for (size_t i = 1u; i < ring->count; ++i) {
            if (!bgeom_point_approx_eq(ring->pts[i], ring->pts[w - 1u], weld_eps)) {
                ring->pts[w++] = ring->pts[i];
            } else {
                changed = true;
            }
        }
        while (w > 1u && bgeom_point_approx_eq(ring->pts[w - 1u], ring->pts[0], weld_eps)) {
            w--;
            changed = true;
        }
        ring->count = w;
        if (ring->count < 3u) break;

        /* 2. Remove collinear intermediate vertices or 180-degree hair spikes */
        size_t n = ring->count;
        for (size_t i = 0; i < n; ++i) {
            bgeom_point_t prev = ring->pts[(i + n - 1u) % n];
            bgeom_point_t curr = ring->pts[i];
            bgeom_point_t next = ring->pts[(i + 1u) % n];
            double dx1 = curr.x - prev.x;
            double dy1 = curr.y - prev.y;
            double dx2 = next.x - curr.x;
            double dy2 = next.y - curr.y;
            double l1 = hypot(dx1, dy1);
            double l2 = hypot(dx2, dy2);
            double cross = fabs(dx1 * dy2 - dy1 * dx2);
            if (l1 <= weld_eps || l2 <= weld_eps || cross <= 1e-9 * l1 * l2) {
                for (size_t j = i; j + 1u < n; ++j) {
                    ring->pts[j] = ring->pts[j + 1u];
                }
                ring->count--;
                changed = true;
                break;
            }
        }
    }
}

BGEOM_API bgeom_err_t bgeom_poly_boolean(
    const bgeom_poly_t *a,
    const bgeom_poly_t *b,
    bgeom_bool_op_t     op,
    bgeom_multi_poly_t *out_result,
    bgeom_alloc_t      *alloc)
{
    if (!a || !b || !out_result) return BGEOM_ERR_INVALID_ARG;
    if (op != BGEOM_BOOL_INTERSECTION &&
        op != BGEOM_BOOL_UNION &&
        op != BGEOM_BOOL_DIFFERENCE)
    {
        return BGEOM_ERR_INVALID_ARG;
    }

    bgeom_alloc_t *al = bgeom_resolve_alloc(alloc);
    bgeom_multi_poly_init(out_result, al);

    bgeom_poly_t pa;
    bgeom_poly_t pb;
    bgeom_poly_init(&pa, al);
    bgeom_poly_init(&pb, al);

    bgeom_err_t err = bgeom_poly_copy(&pa, a, al);
    if (err != BGEOM_OK) goto done_polys;
    err = bgeom_poly_copy(&pb, b, al);
    if (err != BGEOM_OK) goto done_polys;

    bgeom_poly_correct(&pa);
    bgeom_poly_correct(&pb);

    bool a_valid = (pa.count >= 3u && bgeom_poly_area(&pa) > BGEOM_EPSILON);
    bool b_valid = (pb.count >= 3u && bgeom_poly_area(&pb) > BGEOM_EPSILON);

    if (!a_valid && !b_valid) {
        err = BGEOM_OK;
        goto done_polys;
    }
    if (!a_valid) {
        if (op == BGEOM_BOOL_UNION) {
            err = bgeom_multi_poly_push_move(out_result, &pb);
        }
        goto done_polys;
    }
    if (!b_valid) {
        if (op == BGEOM_BOOL_UNION || op == BGEOM_BOOL_DIFFERENCE) {
            err = bgeom_multi_poly_push_move(out_result, &pa);
        }
        goto done_polys;
    }

    bgeom_box_t env_a;
    bgeom_box_t env_b;
    bgeom_poly_envelope(&pa, &env_a);
    bgeom_poly_envelope(&pb, &env_b);

    /* Fast disjoint AABB path */
    if (!bgeom_box_intersects(env_a, env_b)) {
        if (op == BGEOM_BOOL_UNION) {
            err = bgeom_multi_poly_push_move(out_result, &pa);
            if (err == BGEOM_OK) err = bgeom_multi_poly_push_move(out_result, &pb);
        } else if (op == BGEOM_BOOL_DIFFERENCE) {
            err = bgeom_multi_poly_push_move(out_result, &pa);
        }
        goto done_polys;
    }

    bgeom_box_t env_all = bgeom_box_expand(env_a, env_b);
    double span = bgeom_max_d(env_all.max.x - env_all.min.x, env_all.max.y - env_all.min.y);
    double weld_eps = 1e-8 * bgeom_max_d(1.0, span);

    bgeom_vtab_t vtab = { NULL, 0, 0, al };
    bgeom_dedge_vec_t edges_a = { NULL, 0, 0, al };
    bgeom_dedge_vec_t edges_b = { NULL, 0, 0, al };
    bgeom_dedge_vec_t sel     = { NULL, 0, 0, al };

    /* 1. Intern all vertices of A and B + all pairwise edge intersections */
    for (size_t i = 0; i < pa.count; ++i) {
        if (!bgeom_vtab_intern(&vtab, pa.pts[i], weld_eps, NULL)) {
            err = BGEOM_ERR_OOM;
            goto done_arr;
        }
    }
    for (size_t j = 0; j < pb.count; ++j) {
        if (!bgeom_vtab_intern(&vtab, pb.pts[j], weld_eps, NULL)) {
            err = BGEOM_ERR_OOM;
            goto done_arr;
        }
    }
    for (size_t i = 0; i < pa.count; ++i) {
        bgeom_segment_t sa = bgeom_segment(
            pa.pts[i], pa.pts[(i + 1u == pa.count) ? 0u : (i + 1u)]);
        for (size_t j = 0; j < pb.count; ++j) {
            bgeom_segment_t sb = bgeom_segment(
                pb.pts[j], pb.pts[(j + 1u == pb.count) ? 0u : (j + 1u)]);
            bgeom_point_t p0;
            bgeom_point_t p1;
            bgeom_seg_hit_t hit = bgeom_segment_intersect_ex(sa, sb, &p0, &p1);
            if (hit == BGEOM_SEG_POINT) {
                if (!bgeom_vtab_intern(&vtab, p0, weld_eps, NULL)) {
                    err = BGEOM_ERR_OOM;
                    goto done_arr;
                }
            } else if (hit == BGEOM_SEG_OVERLAP) {
                if (!bgeom_vtab_intern(&vtab, p0, weld_eps, NULL) ||
                    !bgeom_vtab_intern(&vtab, p1, weld_eps, NULL))
                {
                    err = BGEOM_ERR_OOM;
                    goto done_arr;
                }
            }
        }
    }

    /* 2. Subdivide edges of A and B over unified canonical vertex table */
    if (!bgeom_subdivide_poly(&pa, &vtab, weld_eps, &edges_a, al) ||
        !bgeom_subdivide_poly(&pb, &vtab, weld_eps, &edges_b, al))
    {
        err = BGEOM_ERR_OOM;
        goto done_arr;
    }

    /* 3. Classify atomic directed sub-edges for the target boolean operation */
    for (size_t i = 0; i < edges_a.count; ++i) {
        uint32_t u = edges_a.data[i].u;
        uint32_t v = edges_a.data[i].v;
        bool same_b = bgeom_dvec_has(&edges_b, u, v);
        bool opp_b  = bgeom_dvec_has(&edges_b, v, u);
        bool keep   = false;

        if (same_b) {
            keep = (op == BGEOM_BOOL_INTERSECTION || op == BGEOM_BOOL_UNION);
        } else if (opp_b) {
            keep = (op == BGEOM_BOOL_DIFFERENCE);
        } else {
            bgeom_point_t mid = bgeom_point(
                0.5 * (vtab.pts[u].x + vtab.pts[v].x),
                0.5 * (vtab.pts[u].y + vtab.pts[v].y));
            bgeom_point_loc_t loc = bgeom_poly_contains_point(&pb, mid);
            if (op == BGEOM_BOOL_INTERSECTION) {
                keep = (loc == BGEOM_INSIDE);
            } else {
                keep = (loc == BGEOM_OUTSIDE);
            }
        }

        if (keep && !bgeom_dvec_push_unique(&sel, u, v)) {
            err = BGEOM_ERR_OOM;
            goto done_arr;
        }
    }

    for (size_t j = 0; j < edges_b.count; ++j) {
        uint32_t u = edges_b.data[j].u;
        uint32_t v = edges_b.data[j].v;
        if (bgeom_dvec_has(&edges_a, u, v) || bgeom_dvec_has(&edges_a, v, u)) {
            continue; /* Shared edge already resolved above */
        }
        bgeom_point_t mid = bgeom_point(
            0.5 * (vtab.pts[u].x + vtab.pts[v].x),
            0.5 * (vtab.pts[u].y + vtab.pts[v].y));
        bgeom_point_loc_t loc = bgeom_poly_contains_point(&pa, mid);

        if (op == BGEOM_BOOL_INTERSECTION && loc == BGEOM_INSIDE) {
            if (!bgeom_dvec_push_unique(&sel, u, v)) {
                err = BGEOM_ERR_OOM;
                goto done_arr;
            }
        } else if (op == BGEOM_BOOL_UNION && loc == BGEOM_OUTSIDE) {
            if (!bgeom_dvec_push_unique(&sel, u, v)) {
                err = BGEOM_ERR_OOM;
                goto done_arr;
            }
        } else if (op == BGEOM_BOOL_DIFFERENCE && loc == BGEOM_INSIDE) {
            /* Reverse orientation of B so interior of A \ B lies on the left */
            if (!bgeom_dvec_push_unique(&sel, v, u)) {
                err = BGEOM_ERR_OOM;
                goto done_arr;
            }
        }
    }

    /* 4. Trace minimal-interior closed polygon rings from selected directed edges */
    for (size_t start_idx = 0; start_idx < sel.count; ++start_idx) {
        if (sel.data[start_idx].used) continue;

        bgeom_poly_t ring;
        bgeom_poly_init(&ring, al);

        uint32_t start_v = sel.data[start_idx].u;
        uint32_t prev_v  = start_v;
        uint32_t cur_v   = sel.data[start_idx].v;
        sel.data[start_idx].used = true;

        err = bgeom_poly_push(&ring, vtab.pts[start_v]);
        if (err != BGEOM_OK) {
            bgeom_poly_destroy(&ring);
            goto done_arr;
        }

        bool closed = false;
        size_t guard = 0;
        while (guard <= sel.count + 1u) {
            guard++;
            if (cur_v == start_v) {
                closed = true;
                break;
            }
            err = bgeom_poly_push(&ring, vtab.pts[cur_v]);
            if (err != BGEOM_OK) {
                bgeom_poly_destroy(&ring);
                goto done_arr;
            }

            /* Pick unused outgoing edge (cur_v -> next_v) with smallest CW angle from (prev_v - cur_v) */
            double bx = vtab.pts[prev_v].x - vtab.pts[cur_v].x;
            double by = vtab.pts[prev_v].y - vtab.pts[cur_v].y;
            size_t best_e = SIZE_MAX;
            double best_cw = 1e30;

            for (size_t k = 0; k < sel.count; ++k) {
                if (sel.data[k].used || sel.data[k].u != cur_v) continue;
                uint32_t cand_v = sel.data[k].v;
                double fx = vtab.pts[cand_v].x - vtab.pts[cur_v].x;
                double fy = vtab.pts[cand_v].y - vtab.pts[cur_v].y;
                double cross = bx * fy - by * fx;
                double dot   = bx * fx + by * fy;
                double cw    = atan2(-cross, dot);
                if (cw <= 1e-12) cw += BGEOM_TWO_PI;
                if (cw < best_cw) {
                    best_cw = cw;
                    best_e  = k;
                }
            }

            if (best_e == SIZE_MAX) {
                break;
            }
            sel.data[best_e].used = true;
            prev_v = cur_v;
            cur_v  = sel.data[best_e].v;
        }

        if (closed) {
            bgeom_simplify_ring(&ring, weld_eps);
            if (ring.count >= 3u && bgeom_poly_area(&ring) > weld_eps * weld_eps) {
                err = bgeom_multi_poly_push_move(out_result, &ring);
                if (err != BGEOM_OK) {
                    bgeom_poly_destroy(&ring);
                    goto done_arr;
                }
            }
        }
        bgeom_poly_destroy(&ring);
    }

done_arr:
    bgeom_dvec_destroy(&sel);
    bgeom_dvec_destroy(&edges_b);
    bgeom_dvec_destroy(&edges_a);
    bgeom_vtab_destroy(&vtab);
done_polys:
    bgeom_poly_destroy(&pa);
    bgeom_poly_destroy(&pb);
    return err;
}
/* --- End bgeom_boolean.c --- */

/* --- Begin bgeom_rtree.c --- */
/*
 * bgeom_rtree.c - Dynamic balanced spatial R-tree (quadratic split, CondenseTree remove, range & KNN)
 */


/* -------------------------------------------------------------------------
 * Node Allocation & Bounding-Box Helpers
 * ------------------------------------------------------------------------- */
static bgeom_rtree_node_t *bgeom_rtree_alloc_node(bgeom_alloc_t *a, bool is_leaf) {
    bgeom_rtree_node_t *n = (bgeom_rtree_node_t *)bgeom_alloc_mem(a, sizeof(bgeom_rtree_node_t));
    if (!n) return NULL;
    memset(n, 0, sizeof(*n));
    n->is_leaf = is_leaf;
    n->count   = 0;
    return n;
}

static void bgeom_rtree_free_subtree(bgeom_alloc_t *a, bgeom_rtree_node_t *n) {
    if (!n) return;
    if (!n->is_leaf) {
        for (uint32_t i = 0; i < n->count; ++i) {
            bgeom_rtree_free_subtree(a, n->u.children[i]);
        }
    }
    bgeom_free_mem(a, n, sizeof(bgeom_rtree_node_t));
}

static bgeom_box_t bgeom_rtree_node_mbr(const bgeom_rtree_node_t *n) {
    bgeom_box_t b = bgeom_box_empty();
    for (uint32_t i = 0; i < n->count; ++i) {
        b = bgeom_box_expand(b, n->mbr[i]);
    }
    return b;
}

static double bgeom_rtree_enlargement(bgeom_box_t cur, bgeom_box_t add) {
    bgeom_box_t merged = bgeom_box_expand(cur, add);
    return bgeom_box_area(merged) - bgeom_box_area(cur);
}

static bool bgeom_rtree_box_eq(bgeom_box_t a, bgeom_box_t b) {
    return fabs(a.min.x - b.min.x) <= BGEOM_EPSILON &&
           fabs(a.min.y - b.min.y) <= BGEOM_EPSILON &&
           fabs(a.max.x - b.max.x) <= BGEOM_EPSILON &&
           fabs(a.max.y - b.max.y) <= BGEOM_EPSILON;
}

/* -------------------------------------------------------------------------
 * Lifecycle & Size
 * ------------------------------------------------------------------------- */
BGEOM_API void bgeom_rtree_init(bgeom_rtree_t *tree, bgeom_alloc_t *alloc) {
    if (!tree) return;
    tree->root      = NULL;
    tree->num_items = 0;
    tree->height    = 0;
    tree->alloc     = bgeom_resolve_alloc(alloc);
}

BGEOM_API void bgeom_rtree_clear(bgeom_rtree_t *tree) {
    if (!tree) return;
    bgeom_alloc_t *a = bgeom_resolve_alloc(tree->alloc);
    bgeom_rtree_free_subtree(a, tree->root);
    tree->root      = NULL;
    tree->num_items = 0;
    tree->height    = 0;
}

BGEOM_API void bgeom_rtree_destroy(bgeom_rtree_t *tree) {
    bgeom_rtree_clear(tree);
}

BGEOM_API size_t bgeom_rtree_size(const bgeom_rtree_t *tree) {
    return tree ? tree->num_items : 0u;
}

/* -------------------------------------------------------------------------
 * Guttman Quadratic Split (splits 9 entries in `node` into `node` and `*out_sibling`)
 * ------------------------------------------------------------------------- */
static bgeom_err_t bgeom_rtree_quadratic_split(
    bgeom_alloc_t       *alloc,
    bgeom_rtree_node_t  *node,
    bgeom_rtree_node_t **out_sibling)
{
    uint32_t total = node->count; /* BGEOM_RTREE_MAX_ENTRIES + 1 (9) */
    bgeom_rtree_node_t *sib = bgeom_rtree_alloc_node(alloc, node->is_leaf);
    if (!sib) return BGEOM_ERR_OOM;

    /* Copy temporary 9 entries */
    bgeom_box_t saved_mbr[BGEOM_RTREE_MAX_ENTRIES + 1u];
    uint64_t saved_ids[BGEOM_RTREE_MAX_ENTRIES + 1u];
    bgeom_rtree_node_t *saved_ch[BGEOM_RTREE_MAX_ENTRIES + 1u];
    bool taken[BGEOM_RTREE_MAX_ENTRIES + 1u];

    for (uint32_t i = 0; i < total; ++i) {
        saved_mbr[i] = node->mbr[i];
        if (node->is_leaf) {
            saved_ids[i] = node->u.ids[i];
            saved_ch[i]  = NULL;
        } else {
            saved_ids[i] = 0;
            saved_ch[i]  = node->u.children[i];
        }
        taken[i] = false;
    }

    /* 1. PickSeeds: pair (s0, s1) maximizing dead space */
    uint32_t seed0 = 0;
    uint32_t seed1 = 1u;
    double worst_waste = -DBL_MAX;
    for (uint32_t i = 0; i < total; ++i) {
        double area_i = bgeom_box_area(saved_mbr[i]);
        for (uint32_t j = i + 1u; j < total; ++j) {
            bgeom_box_t comb = bgeom_box_expand(saved_mbr[i], saved_mbr[j]);
            double waste = bgeom_box_area(comb) - area_i - bgeom_box_area(saved_mbr[j]);
            if (waste > worst_waste) {
                worst_waste = waste;
                seed0 = i;
                seed1 = j;
            }
        }
    }

    node->count  = 1u;
    node->mbr[0] = saved_mbr[seed0];
    if (node->is_leaf) node->u.ids[0] = saved_ids[seed0];
    else               node->u.children[0] = saved_ch[seed0];
    taken[seed0] = true;
    bgeom_box_t box0 = saved_mbr[seed0];

    sib->count  = 1u;
    sib->mbr[0] = saved_mbr[seed1];
    if (sib->is_leaf) sib->u.ids[0] = saved_ids[seed1];
    else              sib->u.children[0] = saved_ch[seed1];
    taken[seed1] = true;
    bgeom_box_t box1 = saved_mbr[seed1];

    uint32_t remaining = total - 2u;

    /* 2. Distribute remaining entries */
    while (remaining > 0) {
        /* Enforce minimum fill guarantee */
        if (node->count + remaining == BGEOM_RTREE_MIN_ENTRIES) {
            for (uint32_t i = 0; i < total; ++i) {
                if (taken[i]) continue;
                uint32_t idx = node->count++;
                node->mbr[idx] = saved_mbr[i];
                if (node->is_leaf) node->u.ids[idx] = saved_ids[i];
                else               node->u.children[idx] = saved_ch[i];
                taken[i] = true;
            }
            break;
        }
        if (sib->count + remaining == BGEOM_RTREE_MIN_ENTRIES) {
            for (uint32_t i = 0; i < total; ++i) {
                if (taken[i]) continue;
                uint32_t idx = sib->count++;
                sib->mbr[idx] = saved_mbr[i];
                if (sib->is_leaf) sib->u.ids[idx] = saved_ids[i];
                else              sib->u.children[idx] = saved_ch[i];
                taken[i] = true;
            }
            break;
        }

        /* PickNext: entry maximizing |d0 - d1| */
        uint32_t best_i = UINT32_MAX;
        double max_diff = -1.0;
        double best_d0  = 0.0;
        double best_d1  = 0.0;

        for (uint32_t i = 0; i < total; ++i) {
            if (taken[i]) continue;
            double d0 = bgeom_rtree_enlargement(box0, saved_mbr[i]);
            double d1 = bgeom_rtree_enlargement(box1, saved_mbr[i]);
            double diff = fabs(d0 - d1);
            if (diff > max_diff) {
                max_diff = diff;
                best_i   = i;
                best_d0  = d0;
                best_d1  = d1;
            }
        }

        bool to_node;
        if (best_d0 < best_d1) {
            to_node = true;
        } else if (best_d1 < best_d0) {
            to_node = false;
        } else {
            double a0 = bgeom_box_area(box0);
            double a1 = bgeom_box_area(box1);
            if (a0 < a1)      to_node = true;
            else if (a1 < a0) to_node = false;
            else              to_node = (node->count <= sib->count);
        }

        if (to_node) {
            uint32_t idx = node->count++;
            node->mbr[idx] = saved_mbr[best_i];
            if (node->is_leaf) node->u.ids[idx] = saved_ids[best_i];
            else               node->u.children[idx] = saved_ch[best_i];
            box0 = bgeom_box_expand(box0, saved_mbr[best_i]);
        } else {
            uint32_t idx = sib->count++;
            sib->mbr[idx] = saved_mbr[best_i];
            if (sib->is_leaf) sib->u.ids[idx] = saved_ids[best_i];
            else              sib->u.children[idx] = saved_ch[best_i];
            box1 = bgeom_box_expand(box1, saved_mbr[best_i]);
        }
        taken[best_i] = true;
        remaining--;
    }

    *out_sibling = sib;
    return BGEOM_OK;
}

/* -------------------------------------------------------------------------
 * Level-Aware Insertion (`target_level == 0` for leaves, `> 0` for subtree reinsert)
 * ------------------------------------------------------------------------- */
static uint32_t bgeom_rtree_choose_child(const bgeom_rtree_node_t *node, bgeom_box_t bbox) {
    uint32_t best = 0;
    double best_enl  = DBL_MAX;
    double best_area = DBL_MAX;

    for (uint32_t i = 0; i < node->count; ++i) {
        double enl  = bgeom_rtree_enlargement(node->mbr[i], bbox);
        double area = bgeom_box_area(node->mbr[i]);
        if (enl < best_enl || (enl == best_enl && area < best_area)) {
            best_enl  = enl;
            best_area = area;
            best      = i;
        }
    }
    return best;
}

static bgeom_err_t bgeom_rtree_insert_rec(
    bgeom_alloc_t       *alloc,
    bgeom_rtree_node_t  *node,
    uint32_t             cur_level,
    uint32_t             target_level,
    bgeom_box_t          bbox,
    uint64_t             item_id,
    bgeom_rtree_node_t  *item_child,
    bgeom_rtree_node_t **out_split)
{
    *out_split = NULL;

    if (cur_level == target_level) {
        uint32_t idx = node->count++;
        node->mbr[idx] = bbox;
        if (node->is_leaf) {
            node->u.ids[idx] = item_id;
        } else {
            node->u.children[idx] = item_child;
        }
        if (node->count > BGEOM_RTREE_MAX_ENTRIES) {
            return bgeom_rtree_quadratic_split(alloc, node, out_split);
        }
        return BGEOM_OK;
    }

    uint32_t chosen = bgeom_rtree_choose_child(node, bbox);
    bgeom_rtree_node_t *child_split = NULL;
    bgeom_err_t err = bgeom_rtree_insert_rec(
        alloc,
        node->u.children[chosen],
        cur_level - 1u,
        target_level,
        bbox,
        item_id,
        item_child,
        &child_split);
    if (err != BGEOM_OK) return err;

    node->mbr[chosen] = bgeom_rtree_node_mbr(node->u.children[chosen]);

    if (child_split) {
        uint32_t idx = node->count++;
        node->mbr[idx]        = bgeom_rtree_node_mbr(child_split);
        node->u.children[idx] = child_split;
        if (node->count > BGEOM_RTREE_MAX_ENTRIES) {
            return bgeom_rtree_quadratic_split(alloc, node, out_split);
        }
    }
    return BGEOM_OK;
}

static bgeom_err_t bgeom_rtree_insert_at_level(
    bgeom_rtree_t      *tree,
    uint32_t            target_level,
    bgeom_box_t         bbox,
    uint64_t            item_id,
    bgeom_rtree_node_t *item_child)
{
    bgeom_alloc_t *a = bgeom_resolve_alloc(tree->alloc);

    if (!tree->root) {
        bgeom_rtree_node_t *root = bgeom_rtree_alloc_node(a, true);
        if (!root) return BGEOM_ERR_OOM;
        root->count    = 1u;
        root->mbr[0]   = bbox;
        root->u.ids[0] = item_id;
        tree->root     = root;
        tree->height   = 1u;
        return BGEOM_OK;
    }

    bgeom_rtree_node_t *root_split = NULL;
    bgeom_err_t err = bgeom_rtree_insert_rec(
        a,
        tree->root,
        tree->height - 1u,
        target_level,
        bbox,
        item_id,
        item_child,
        &root_split);
    if (err != BGEOM_OK) return err;

    if (root_split) {
        bgeom_rtree_node_t *new_root = bgeom_rtree_alloc_node(a, false);
        if (!new_root) {
            bgeom_rtree_free_subtree(a, root_split);
            return BGEOM_ERR_OOM;
        }
        new_root->count         = 2u;
        new_root->mbr[0]        = bgeom_rtree_node_mbr(tree->root);
        new_root->u.children[0] = tree->root;
        new_root->mbr[1]        = bgeom_rtree_node_mbr(root_split);
        new_root->u.children[1] = root_split;
        tree->root = new_root;
        tree->height++;
    }
    return BGEOM_OK;
}

BGEOM_API bgeom_err_t bgeom_rtree_insert(bgeom_rtree_t *tree, bgeom_box_t bbox, uint64_t id) {
    if (!tree || !bgeom_box_is_valid(bbox)) return BGEOM_ERR_INVALID_ARG;
    bgeom_err_t err = bgeom_rtree_insert_at_level(tree, 0u, bbox, id, NULL);
    if (err == BGEOM_OK) {
        tree->num_items++;
    }
    return err;
}

/* -------------------------------------------------------------------------
 * Removal (`FindLeaf` + `CondenseTree` with level-preserving reinsertion)
 * ------------------------------------------------------------------------- */
typedef struct {
    bgeom_rtree_node_t *node;
    uint32_t            level;
} bgeom_orphan_t;

typedef struct {
    bgeom_orphan_t *items;
    size_t          count;
    size_t          cap;
    bgeom_alloc_t  *alloc;
} bgeom_orphan_list_t;

static bool bgeom_orphan_push(bgeom_orphan_list_t *list, bgeom_rtree_node_t *node, uint32_t level) {
    if (list->count == list->cap) {
        size_t ncap = list->cap ? list->cap * 2u : 16u;
        bgeom_orphan_t *nitems = (bgeom_orphan_t *)bgeom_alloc_mem(
            list->alloc, ncap * sizeof(bgeom_orphan_t));
        if (!nitems) return false;
        if (list->items) {
            if (list->count > 0) memcpy(nitems, list->items, list->count * sizeof(bgeom_orphan_t));
            bgeom_free_mem(list->alloc, list->items, list->cap * sizeof(bgeom_orphan_t));
        }
        list->items = nitems;
        list->cap   = ncap;
    }
    list->items[list->count].node  = node;
    list->items[list->count].level = level;
    list->count++;
    return true;
}

static void bgeom_node_erase_at(bgeom_rtree_node_t *node, uint32_t idx) {
    uint32_t last = node->count - 1u;
    if (idx != last) {
        node->mbr[idx] = node->mbr[last];
        if (node->is_leaf) node->u.ids[idx] = node->u.ids[last];
        else               node->u.children[idx] = node->u.children[last];
    }
    node->count--;
}

static bool bgeom_rtree_remove_rec(
    bgeom_rtree_node_t  *node,
    uint32_t             cur_level,
    bgeom_box_t          bbox,
    uint64_t             id,
    bgeom_orphan_list_t *orphans)
{
    if (node->is_leaf) {
        for (uint32_t i = 0; i < node->count; ++i) {
            if (node->u.ids[i] == id && bgeom_rtree_box_eq(node->mbr[i], bbox)) {
                bgeom_node_erase_at(node, i);
                return true;
            }
        }
        return false;
    }

    for (uint32_t i = 0; i < node->count; ++i) {
        if (!bgeom_box_intersects(node->mbr[i], bbox)) continue;
        bgeom_rtree_node_t *child = node->u.children[i];
        if (bgeom_rtree_remove_rec(child, cur_level - 1u, bbox, id, orphans)) {
            if (child->count < BGEOM_RTREE_MIN_ENTRIES) {
                bgeom_node_erase_at(node, i);
                (void)bgeom_orphan_push(orphans, child, cur_level - 1u);
            } else {
                node->mbr[i] = bgeom_rtree_node_mbr(child);
            }
            return true;
        }
    }
    return false;
}

BGEOM_API bool bgeom_rtree_remove(bgeom_rtree_t *tree, bgeom_box_t bbox, uint64_t id) {
    if (!tree || !tree->root || !bgeom_box_is_valid(bbox)) return false;
    bgeom_alloc_t *a = bgeom_resolve_alloc(tree->alloc);

    bgeom_orphan_list_t orphans = { NULL, 0, 0, a };
    bool found = bgeom_rtree_remove_rec(tree->root, tree->height - 1u, bbox, id, &orphans);
    if (!found) {
        if (orphans.items) {
            bgeom_free_mem(a, orphans.items, orphans.cap * sizeof(bgeom_orphan_t));
        }
        return false;
    }

    /* Reinsert orphaned entries from highest level down to leaf level 0 */
    for (size_t idx = orphans.count; idx > 0; --idx) {
        bgeom_rtree_node_t *onode = orphans.items[idx - 1u].node;
        uint32_t olevel           = orphans.items[idx - 1u].level;
        for (uint32_t k = 0; k < onode->count; ++k) {
            if (onode->is_leaf) {
                (void)bgeom_rtree_insert_at_level(
                    tree, 0u, onode->mbr[k], onode->u.ids[k], NULL);
            } else {
                (void)bgeom_rtree_insert_at_level(
                    tree, olevel, onode->mbr[k], 0u, onode->u.children[k]);
            }
        }
        bgeom_free_mem(a, onode, sizeof(bgeom_rtree_node_t));
    }

    if (orphans.items) {
        bgeom_free_mem(a, orphans.items, orphans.cap * sizeof(bgeom_orphan_t));
    }

    /* Collapse single-child internal root nodes */
    while (tree->root && !tree->root->is_leaf && tree->root->count == 1u) {
        bgeom_rtree_node_t *old_root = tree->root;
        tree->root = old_root->u.children[0];
        tree->height--;
        bgeom_free_mem(a, old_root, sizeof(bgeom_rtree_node_t));
    }

    if (tree->root && tree->root->count == 0) {
        bgeom_free_mem(a, tree->root, sizeof(bgeom_rtree_node_t));
        tree->root   = NULL;
        tree->height = 0;
    }

    tree->num_items--;
    return true;
}

/* -------------------------------------------------------------------------
 * Range Query (`bgeom_rtree_query_intersects`)
 * ------------------------------------------------------------------------- */
static void bgeom_rtree_range_rec(
    const bgeom_rtree_node_t *node,
    bgeom_box_t               qbox,
    uint64_t                 *out_ids,
    size_t                    cap,
    size_t                   *io_count)
{
    if (!node) return;
    if (out_ids && *io_count >= cap) return;

    if (node->is_leaf) {
        for (uint32_t i = 0; i < node->count; ++i) {
            if (bgeom_box_intersects(node->mbr[i], qbox)) {
                if (out_ids) {
                    if (*io_count < cap) {
                        out_ids[(*io_count)++] = node->u.ids[i];
                    }
                    if (*io_count >= cap) return;
                } else {
                    (*io_count)++;
                }
            }
        }
        return;
    }

    for (uint32_t i = 0; i < node->count; ++i) {
        if (bgeom_box_intersects(node->mbr[i], qbox)) {
            bgeom_rtree_range_rec(node->u.children[i], qbox, out_ids, cap, io_count);
            if (out_ids && *io_count >= cap) return;
        }
    }
}

BGEOM_API size_t bgeom_rtree_query_intersects(
    const bgeom_rtree_t *tree,
    bgeom_box_t          query_box,
    uint64_t            *out_ids,
    size_t               cap)
{
    if (!tree || !tree->root || !bgeom_box_is_valid(query_box)) return 0u;
    if (out_ids && cap == 0) return 0u;
    size_t count = 0;
    bgeom_rtree_range_rec(tree->root, query_box, out_ids, cap, &count);
    return count;
}

/* -------------------------------------------------------------------------
 * Branch-and-Bound Min-MINDIST Priority Queue KNN (`bgeom_rtree_query_nearest`)
 * ------------------------------------------------------------------------- */
typedef struct {
    double                    dist_sq;
    uint64_t                  id;
    const bgeom_rtree_node_t *node; /* NULL => data item; non-NULL => tree node */
} bgeom_knn_entry_t;

typedef struct {
    bgeom_knn_entry_t *data;
    size_t             size;
    size_t             cap;
    bgeom_alloc_t     *alloc;
} bgeom_knn_heap_t;

static bool bgeom_knn_less(bgeom_knn_entry_t a, bgeom_knn_entry_t b) {
    if (a.dist_sq != b.dist_sq) {
        return a.dist_sq < b.dist_sq;
    }
    /* Expand nodes before emitting data items at identical MINDIST */
    bool a_is_node = (a.node != NULL);
    bool b_is_node = (b.node != NULL);
    if (a_is_node != b_is_node) {
        return a_is_node;
    }
    if (!a_is_node) {
        return a.id < b.id;
    }
    return (uintptr_t)a.node < (uintptr_t)b.node;
}

static bool bgeom_knn_push(bgeom_knn_heap_t *h, bgeom_knn_entry_t item) {
    if (h->size == h->cap) {
        size_t ncap = h->cap ? h->cap * 2u : 64u;
        bgeom_knn_entry_t *ndata = (bgeom_knn_entry_t *)bgeom_alloc_mem(
            h->alloc, ncap * sizeof(bgeom_knn_entry_t));
        if (!ndata) return false;
        if (h->data) {
            if (h->size > 0) memcpy(ndata, h->data, h->size * sizeof(bgeom_knn_entry_t));
            bgeom_free_mem(h->alloc, h->data, h->cap * sizeof(bgeom_knn_entry_t));
        }
        h->data = ndata;
        h->cap  = ncap;
    }
    size_t idx = h->size++;
    h->data[idx] = item;
    while (idx > 0) {
        size_t parent = (idx - 1u) / 2u;
        if (!bgeom_knn_less(h->data[idx], h->data[parent])) break;
        bgeom_knn_entry_t tmp = h->data[idx];
        h->data[idx]    = h->data[parent];
        h->data[parent] = tmp;
        idx = parent;
    }
    return true;
}

static bgeom_knn_entry_t bgeom_knn_pop(bgeom_knn_heap_t *h) {
    bgeom_knn_entry_t top = h->data[0];
    h->size--;
    if (h->size > 0) {
        h->data[0] = h->data[h->size];
        size_t idx = 0;
        for (;;) {
            size_t l = idx * 2u + 1u;
            size_t r = idx * 2u + 2u;
            size_t best = idx;
            if (l < h->size && bgeom_knn_less(h->data[l], h->data[best])) best = l;
            if (r < h->size && bgeom_knn_less(h->data[r], h->data[best])) best = r;
            if (best == idx) break;
            bgeom_knn_entry_t tmp = h->data[idx];
            h->data[idx]  = h->data[best];
            h->data[best] = tmp;
            idx = best;
        }
    }
    return top;
}

BGEOM_API size_t bgeom_rtree_query_nearest(
    const bgeom_rtree_t *tree,
    bgeom_point_t        point,
    size_t               k,
    uint64_t            *out_ids)
{
    if (!tree || !tree->root || k == 0 || !out_ids) return 0u;
    bgeom_alloc_t *a = bgeom_resolve_alloc(tree->alloc);

    bgeom_knn_heap_t heap = { NULL, 0, 0, a };
    bgeom_knn_entry_t root_ent;
    root_ent.dist_sq = 0.0;
    root_ent.id      = 0;
    root_ent.node    = tree->root;
    if (!bgeom_knn_push(&heap, root_ent)) {
        return 0u;
    }

    size_t found = 0;
    while (heap.size > 0 && found < k) {
        bgeom_knn_entry_t cur = bgeom_knn_pop(&heap);
        if (!cur.node) {
            out_ids[found++] = cur.id;
            continue;
        }

        const bgeom_rtree_node_t *n = cur.node;
        if (n->is_leaf) {
            for (uint32_t i = 0; i < n->count; ++i) {
                bgeom_knn_entry_t item;
                item.dist_sq = bgeom_distance_sq_point_box(point, n->mbr[i]);
                item.id      = n->u.ids[i];
                item.node    = NULL;
                if (!bgeom_knn_push(&heap, item)) goto cleanup;
            }
        } else {
            for (uint32_t i = 0; i < n->count; ++i) {
                bgeom_knn_entry_t child_ent;
                child_ent.dist_sq = bgeom_distance_sq_point_box(point, n->mbr[i]);
                child_ent.id      = 0;
                child_ent.node    = n->u.children[i];
                if (!bgeom_knn_push(&heap, child_ent)) goto cleanup;
            }
        }
    }

cleanup:
    if (heap.data) {
        bgeom_free_mem(a, heap.data, heap.cap * sizeof(bgeom_knn_entry_t));
    }
    return found;
}
/* --- End bgeom_rtree.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BGEOM_IMPLEMENTATION_INCLUDED */
#endif /* BGEOM_IMPLEMENTATION */
