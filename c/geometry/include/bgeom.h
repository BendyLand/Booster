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
