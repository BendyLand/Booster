#ifdef USE_SINGLE_HEADER
#  define BGEOM_HEADER_ONLY
#  include "bgeom.h"
#else
#  include "bgeom.h"
#endif

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks = 0;
static int g_fails  = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond); \
        g_fails++; \
    } \
} while (0)

#define CHECK_NEAR(a, b, tol) CHECK(fabs((double)(a) - (double)(b)) <= (tol))

/* -------------------------------------------------------------------------
 * Tracking Allocator (`booster_alloc_t` / `bgeom_alloc_t`)
 * ------------------------------------------------------------------------- */
typedef struct {
    size_t active_blocks;
    size_t active_bytes;
} track_ctx_t;

static void *track_alloc_fn(size_t bytes, size_t align, void *ctx) {
    track_ctx_t *t = (track_ctx_t *)ctx;
    if (bytes == 0) bytes = 1u;
    if (align < 16u) align = 16u;
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) return NULL;
    uintptr_t start = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    t->active_blocks++;
    t->active_bytes += bytes;
    return (void *)aligned;
}

static void track_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)align;
    track_ctx_t *t = (track_ctx_t *)ctx;
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    t->active_blocks--;
    t->active_bytes -= bytes;
    free(((void **)ptr)[-1]);
}

/* -------------------------------------------------------------------------
 * 1. Primitives, Distances, AABB, & Segment Intersections
 * ------------------------------------------------------------------------- */
static void test_primitives_and_segments(void) {
    CHECK(strcmp(bgeom_err_str(BGEOM_OK), "ok") == 0);

    bgeom_point_t p0 = bgeom_point(0.0, 0.0);
    bgeom_point_t p1 = bgeom_point(3.0, 4.0);
    CHECK_NEAR(bgeom_distance_point_point(p0, p1), 5.0, 1e-12);

    bgeom_segment_t seg = bgeom_segment(bgeom_point(0.0, 0.0), bgeom_point(10.0, 0.0));
    CHECK_NEAR(bgeom_distance_point_segment(bgeom_point(4.0, 3.0), seg), 3.0, 1e-12);
    CHECK_NEAR(bgeom_distance_point_segment(bgeom_point(-3.0, 4.0), seg), 5.0, 1e-12);
    CHECK_NEAR(bgeom_distance_point_segment(bgeom_point(13.0, 4.0), seg), 5.0, 1e-12);

    bgeom_box_t box = bgeom_box(1.0, 2.0, 5.0, 6.0);
    CHECK_NEAR(bgeom_box_area(box), 16.0, 1e-12);
    CHECK(bgeom_box_contains_point(box, bgeom_point(3.0, 4.0)));
    CHECK(bgeom_box_contains_point(box, bgeom_point(1.0, 2.0)));
    CHECK(!bgeom_box_contains_point(box, bgeom_point(0.9, 4.0)));
    CHECK_NEAR(bgeom_distance_point_box(bgeom_point(3.0, 4.0), box), 0.0, 1e-12);
    CHECK_NEAR(bgeom_distance_point_box(bgeom_point(-2.0, -2.0), box), 5.0, 1e-12);
    CHECK_NEAR(bgeom_distance_point_box(bgeom_point(8.0, 4.0), box), 3.0, 1e-12);

    bgeom_box_t box2 = bgeom_box(5.0, 6.0, 8.0, 10.0);
    CHECK(bgeom_box_intersects(box, box2));
    CHECK(!bgeom_box_intersects(box, bgeom_box(5.1, 6.0, 8.0, 10.0)));
    bgeom_box_t merged = bgeom_box_expand(box, box2);
    CHECK_NEAR(merged.min.x, 1.0, 1e-12);
    CHECK_NEAR(merged.min.y, 2.0, 1e-12);
    CHECK_NEAR(merged.max.x, 8.0, 1e-12);
    CHECK_NEAR(merged.max.y, 10.0, 1e-12);

    /* Proper segment crossing */
    bgeom_point_t hit = bgeom_point(0.0, 0.0);
    CHECK(bgeom_segment_intersects(
        bgeom_segment(bgeom_point(0.0, 0.0), bgeom_point(4.0, 4.0)),
        bgeom_segment(bgeom_point(0.0, 4.0), bgeom_point(4.0, 0.0)),
        &hit));
    CHECK_NEAR(hit.x, 2.0, 1e-12);
    CHECK_NEAR(hit.y, 2.0, 1e-12);

    /* T-junction intersection */
    CHECK(bgeom_segment_intersects(
        bgeom_segment(bgeom_point(0.0, 0.0), bgeom_point(6.0, 0.0)),
        bgeom_segment(bgeom_point(2.5, 0.0), bgeom_point(2.5, 5.0)),
        &hit));
    CHECK_NEAR(hit.x, 2.5, 1e-12);
    CHECK_NEAR(hit.y, 0.0, 1e-12);

    /* Collinear overlap & collinear endpoint touch */
    bgeom_point_t ov0 = bgeom_point(0.0, 0.0);
    bgeom_point_t ov1 = bgeom_point(0.0, 0.0);
    bgeom_seg_hit_t kind = bgeom_segment_intersect_ex(
        bgeom_segment(bgeom_point(0.0, 0.0), bgeom_point(5.0, 5.0)),
        bgeom_segment(bgeom_point(2.0, 2.0), bgeom_point(8.0, 8.0)),
        &ov0, &ov1);
    CHECK(kind == BGEOM_SEG_OVERLAP);
    CHECK_NEAR(ov0.x, 2.0, 1e-12);
    CHECK_NEAR(ov1.x, 5.0, 1e-12);

    kind = bgeom_segment_intersect_ex(
        bgeom_segment(bgeom_point(0.0, 0.0), bgeom_point(2.0, 2.0)),
        bgeom_segment(bgeom_point(2.0, 2.0), bgeom_point(4.0, 4.0)),
        &ov0, &ov1);
    CHECK(kind == BGEOM_SEG_POINT);
    CHECK_NEAR(ov0.x, 2.0, 1e-12);
    CHECK_NEAR(ov0.y, 2.0, 1e-12);

    /* Collinear disjoint & parallel disjoint */
    CHECK(!bgeom_segment_intersects(
        bgeom_segment(bgeom_point(0.0, 0.0), bgeom_point(2.0, 2.0)),
        bgeom_segment(bgeom_point(2.1, 2.1), bgeom_point(4.0, 4.0)),
        &hit));
    CHECK(!bgeom_segment_intersects(
        bgeom_segment(bgeom_point(0.0, 0.0), bgeom_point(4.0, 0.0)),
        bgeom_segment(bgeom_point(0.0, 1.0), bgeom_point(4.0, 1.0)),
        &hit));
}

/* -------------------------------------------------------------------------
 * 2. Polygon Properties, Winding Correction, Point-in-Poly, & Convex Hull
 * ------------------------------------------------------------------------- */
static void test_polygons_and_convex_hull(bgeom_alloc_t *alloc) {
    /* Deliberately CW square with duplicate consecutive & closing vertices */
    const bgeom_point_t cw_sq[] = {
        { 0.0, 0.0 },
        { 0.0, 4.0 },
        { 0.0, 4.0 },
        { 3.0, 4.0 },
        { 3.0, 0.0 },
        { 0.0, 0.0 }
    };
    bgeom_poly_t poly;
    CHECK(bgeom_poly_from_points(&poly, cw_sq, sizeof(cw_sq) / sizeof(cw_sq[0]), alloc) == BGEOM_OK);
    CHECK(bgeom_poly_signed_area(&poly) < 0.0);

    bgeom_poly_correct(&poly);
    CHECK(poly.count == 4u);
    CHECK_NEAR(bgeom_poly_signed_area(&poly), 12.0, 1e-12);
    CHECK_NEAR(bgeom_poly_area(&poly), 12.0, 1e-12);
    CHECK_NEAR(bgeom_poly_perimeter(&poly), 14.0, 1e-12);

    bgeom_point_t cen = bgeom_point(0.0, 0.0);
    CHECK(bgeom_poly_centroid(&poly, &cen));
    CHECK_NEAR(cen.x, 1.5, 1e-12);
    CHECK_NEAR(cen.y, 2.0, 1e-12);

    bgeom_box_t env;
    CHECK(bgeom_poly_envelope(&poly, &env));
    CHECK_NEAR(env.min.x, 0.0, 1e-12);
    CHECK_NEAR(env.max.x, 3.0, 1e-12);
    CHECK_NEAR(env.max.y, 4.0, 1e-12);

    /* Concave U-polygon point-in-polygon tests */
    const bgeom_point_t u_pts[] = {
        { 0.0, 0.0 }, { 6.0, 0.0 }, { 6.0, 6.0 }, { 4.0, 6.0 },
        { 4.0, 2.0 }, { 2.0, 2.0 }, { 2.0, 6.0 }, { 0.0, 6.0 }
    };
    bgeom_poly_t upoly;
    CHECK(bgeom_poly_from_points(&upoly, u_pts, sizeof(u_pts) / sizeof(u_pts[0]), alloc) == BGEOM_OK);
    CHECK_NEAR(bgeom_poly_area(&upoly), 28.0, 1e-12);
    CHECK(bgeom_poly_contains_point(&upoly, bgeom_point(1.0, 4.0)) == BGEOM_INSIDE);
    CHECK(bgeom_poly_contains_point(&upoly, bgeom_point(5.0, 4.0)) == BGEOM_INSIDE);
    CHECK(bgeom_poly_contains_point(&upoly, bgeom_point(3.0, 1.0)) == BGEOM_INSIDE);
    CHECK(bgeom_poly_contains_point(&upoly, bgeom_point(3.0, 4.0)) == BGEOM_OUTSIDE); /* Concave notch */
    CHECK(bgeom_poly_contains_point(&upoly, bgeom_point(-1.0, 3.0)) == BGEOM_OUTSIDE);
    CHECK(bgeom_poly_contains_point(&upoly, bgeom_point(2.0, 4.0)) == BGEOM_BOUNDARY);
    CHECK(bgeom_poly_contains_point(&upoly, bgeom_point(6.0, 6.0)) == BGEOM_BOUNDARY);

    /* Andrew's Monotone Chain convex hull on 200 deterministic points */
    bgeom_point_t cloud[205];
    uint32_t rng = 0x12345678u;
    for (size_t i = 0; i < 200u; ++i) {
        rng = rng * 1664525u + 1013904223u;
        double rx = ((double)(rng & 0xFFFFu) / 65535.0) * 20.0 - 10.0;
        rng = rng * 1664525u + 1013904223u;
        double ry = ((double)(rng & 0xFFFFu) / 65535.0) * 20.0 - 10.0;
        cloud[i] = bgeom_point(rx, ry);
    }
    /* Pin exact outer square corners + collinear boundary midpoint */
    cloud[200] = bgeom_point(-12.0, -12.0);
    cloud[201] = bgeom_point( 12.0, -12.0);
    cloud[202] = bgeom_point( 12.0,  12.0);
    cloud[203] = bgeom_point(-12.0,  12.0);
    cloud[204] = bgeom_point(  0.0, -12.0);

    bgeom_poly_t hull;
    CHECK(bgeom_convex_hull(cloud, 205u, &hull, alloc) == BGEOM_OK);
    CHECK(hull.count == 4u);
    CHECK_NEAR(bgeom_poly_area(&hull), 576.0, 1e-10);
    for (size_t i = 0; i < 205u; ++i) {
        CHECK(bgeom_poly_contains_point(&hull, cloud[i]) != BGEOM_OUTSIDE);
    }
    for (size_t i = 0; i < hull.count; ++i) {
        bgeom_point_t a = hull.pts[i];
        bgeom_point_t b = hull.pts[(i + 1u) % hull.count];
        bgeom_point_t c = hull.pts[(i + 2u) % hull.count];
        CHECK(bgeom_orient2d(a, b, c) > 0.0);
    }

    bgeom_poly_destroy(&hull);
    bgeom_poly_destroy(&upoly);
    bgeom_poly_destroy(&poly);
}

/* -------------------------------------------------------------------------
 * 3. Sutherland-Hodgman Convex Clipping & General 2D Polygon Booleans
 * ------------------------------------------------------------------------- */
static void test_polygon_booleans(bgeom_alloc_t *alloc) {
    /* 3A. Sutherland-Hodgman: diamond |x| + |y| <= 1.5 clipped to [-1, 1]^2
     * Diamond area = 0.5 * 3 * 3 = 4.5. Four clipped triangle tips each have
     * base = 1.0 (from -0.5 to 0.5) and height = 0.5 => 4 * 0.25 = 1.0 removed => 3.5!
     */
    const bgeom_point_t sq_pts[] = {
        { -1.0, -1.0 }, { 1.0, -1.0 }, { 1.0, 1.0 }, { -1.0, 1.0 }
    };
    const bgeom_point_t dia_pts[] = {
        { 1.5, 0.0 }, { 0.0, 1.5 }, { -1.5, 0.0 }, { 0.0, -1.5 }
    };
    bgeom_poly_t sq, dia, clipped;
    CHECK(bgeom_poly_from_points(&sq, sq_pts, 4u, alloc) == BGEOM_OK);
    CHECK(bgeom_poly_from_points(&dia, dia_pts, 4u, alloc) == BGEOM_OK);
    CHECK(bgeom_convex_intersect(&dia, &sq, &clipped, alloc) == BGEOM_OK);
    CHECK(clipped.count == 8u);
    CHECK_NEAR(bgeom_poly_area(&clipped), 3.5, 1e-10);

    /* Cross-check general boolean intersection on same diamond & square */
    bgeom_multi_poly_t mp;
    CHECK(bgeom_poly_boolean(&dia, &sq, BGEOM_BOOL_INTERSECTION, &mp, alloc) == BGEOM_OK);
    CHECK(mp.count == 1u);
    CHECK(mp.polys[0].count == 8u);
    CHECK_NEAR(bgeom_multi_poly_area(&mp), 3.5, 1e-10);
    bgeom_multi_poly_destroy(&mp);

    CHECK(bgeom_poly_boolean(&dia, &sq, BGEOM_BOOL_UNION, &mp, alloc) == BGEOM_OK);
    CHECK(mp.count == 1u);
    /* Area(sq) = 4.0, Area(dia) = 4.5, Intersection = 3.5 => Union = 5.0 */
    CHECK_NEAR(bgeom_multi_poly_area(&mp), 5.0, 1e-10);
    bgeom_multi_poly_destroy(&mp);

    CHECK(bgeom_poly_boolean(&dia, &sq, BGEOM_BOOL_DIFFERENCE, &mp, alloc) == BGEOM_OK);
    /* Four separate corner triangles of area 0.25 each => 4 rings, total area 1.0! */
    CHECK(mp.count == 4u);
    CHECK_NEAR(bgeom_multi_poly_area(&mp), 1.0, 1e-10);
    bgeom_multi_poly_destroy(&mp);

    /* 3B. Overlapping squares [0,2]^2 and [1,3]^2 */
    const bgeom_point_t a_pts[] = { {0,0}, {2,0}, {2,2}, {0,2} };
    const bgeom_point_t b_pts[] = { {1,1}, {3,1}, {3,3}, {1,3} };
    bgeom_poly_t pa, pb;
    CHECK(bgeom_poly_from_points(&pa, a_pts, 4u, alloc) == BGEOM_OK);
    CHECK(bgeom_poly_from_points(&pb, b_pts, 4u, alloc) == BGEOM_OK);

    CHECK(bgeom_poly_boolean(&pa, &pb, BGEOM_BOOL_INTERSECTION, &mp, alloc) == BGEOM_OK);
    CHECK(mp.count == 1u && mp.polys[0].count == 4u);
    CHECK_NEAR(bgeom_multi_poly_area(&mp), 1.0, 1e-10);
    bgeom_multi_poly_destroy(&mp);

    CHECK(bgeom_poly_boolean(&pa, &pb, BGEOM_BOOL_UNION, &mp, alloc) == BGEOM_OK);
    CHECK(mp.count == 1u && mp.polys[0].count == 8u);
    CHECK_NEAR(bgeom_multi_poly_area(&mp), 7.0, 1e-10);
    bgeom_multi_poly_destroy(&mp);

    CHECK(bgeom_poly_boolean(&pa, &pb, BGEOM_BOOL_DIFFERENCE, &mp, alloc) == BGEOM_OK);
    CHECK(mp.count == 1u && mp.polys[0].count == 6u);
    CHECK_NEAR(bgeom_multi_poly_area(&mp), 3.0, 1e-10);
    bgeom_multi_poly_destroy(&mp);

    /* 3C. Concave U-polygon intersected with horizontal bar => 2 disjoint squares */
    const bgeom_point_t u_pts[] = {
        { 0.0, 0.0 }, { 6.0, 0.0 }, { 6.0, 6.0 }, { 4.0, 6.0 },
        { 4.0, 2.0 }, { 2.0, 2.0 }, { 2.0, 6.0 }, { 0.0, 6.0 }
    };
    const bgeom_point_t bar_pts[] = {
        { -1.0, 3.0 }, { 7.0, 3.0 }, { 7.0, 5.0 }, { -1.0, 5.0 }
    };
    bgeom_poly_t upoly, bar;
    CHECK(bgeom_poly_from_points(&upoly, u_pts, 8u, alloc) == BGEOM_OK);
    CHECK(bgeom_poly_from_points(&bar, bar_pts, 4u, alloc) == BGEOM_OK);

    bgeom_multi_poly_t u_inter, u_union, u_diff, bar_diff;
    CHECK(bgeom_poly_boolean(&upoly, &bar, BGEOM_BOOL_INTERSECTION, &u_inter, alloc) == BGEOM_OK);
    CHECK(bgeom_poly_boolean(&upoly, &bar, BGEOM_BOOL_UNION,        &u_union, alloc) == BGEOM_OK);
    CHECK(bgeom_poly_boolean(&upoly, &bar, BGEOM_BOOL_DIFFERENCE,   &u_diff,  alloc) == BGEOM_OK);
    CHECK(bgeom_poly_boolean(&bar, &upoly, BGEOM_BOOL_DIFFERENCE,   &bar_diff, alloc) == BGEOM_OK);

    CHECK(u_inter.count == 2u); /* Left arm [0,2]x[3,5] + right arm [4,6]x[3,5] */
    CHECK_NEAR(bgeom_multi_poly_area(&u_inter), 8.0, 1e-10);
    /* Exact set-theoretic measure identities */
    double area_u   = bgeom_poly_area(&upoly); /* 28.0 */
    double area_bar = bgeom_poly_area(&bar);   /* 16.0 */
    CHECK_NEAR(bgeom_multi_poly_area(&u_union) + bgeom_multi_poly_area(&u_inter),
               area_u + area_bar, 1e-9);
    CHECK_NEAR(bgeom_multi_poly_area(&u_diff) + bgeom_multi_poly_area(&u_inter),
               area_u, 1e-9);
    CHECK_NEAR(bgeom_multi_poly_area(&bar_diff) + bgeom_multi_poly_area(&u_inter),
               area_bar, 1e-9);
    CHECK(bar_diff.count == 3u); /* Left overhang + middle notch + right overhang */

    bgeom_multi_poly_destroy(&u_inter);
    bgeom_multi_poly_destroy(&u_union);
    bgeom_multi_poly_destroy(&u_diff);
    bgeom_multi_poly_destroy(&bar_diff);

    /* 3D. Shared-wall collinear edge case: [0,1]x[0,1] and [1,2]x[0,1] */
    const bgeom_point_t w1_pts[] = { {0,0}, {1,0}, {1,1}, {0,1} };
    const bgeom_point_t w2_pts[] = { {1,0}, {2,0}, {2,1}, {1,1} };
    bgeom_poly_t w1, w2;
    CHECK(bgeom_poly_from_points(&w1, w1_pts, 4u, alloc) == BGEOM_OK);
    CHECK(bgeom_poly_from_points(&w2, w2_pts, 4u, alloc) == BGEOM_OK);

    CHECK(bgeom_poly_boolean(&w1, &w2, BGEOM_BOOL_INTERSECTION, &mp, alloc) == BGEOM_OK);
    CHECK(mp.count == 0u);
    bgeom_multi_poly_destroy(&mp);

    CHECK(bgeom_poly_boolean(&w1, &w2, BGEOM_BOOL_UNION, &mp, alloc) == BGEOM_OK);
    CHECK(mp.count == 1u && mp.polys[0].count == 4u);
    CHECK_NEAR(bgeom_multi_poly_area(&mp), 2.0, 1e-10);
    bgeom_multi_poly_destroy(&mp);

    CHECK(bgeom_poly_boolean(&w1, &w2, BGEOM_BOOL_DIFFERENCE, &mp, alloc) == BGEOM_OK);
    CHECK(mp.count == 1u && mp.polys[0].count == 4u);
    CHECK_NEAR(bgeom_multi_poly_area(&mp), 1.0, 1e-10);
    bgeom_multi_poly_destroy(&mp);

    /* 3E. Interior hole: [0,3]^2 \ [1,2]^2 => area 9 - 1 = 8 */
    const bgeom_point_t outer_pts[] = { {0,0}, {3,0}, {3,3}, {0,3} };
    const bgeom_point_t inner_pts[] = { {1,1}, {2,1}, {2,2}, {1,2} };
    bgeom_poly_t outer_p, inner_p;
    CHECK(bgeom_poly_from_points(&outer_p, outer_pts, 4u, alloc) == BGEOM_OK);
    CHECK(bgeom_poly_from_points(&inner_p, inner_pts, 4u, alloc) == BGEOM_OK);
    CHECK(bgeom_poly_boolean(&outer_p, &inner_p, BGEOM_BOOL_DIFFERENCE, &mp, alloc) == BGEOM_OK);
    CHECK(mp.count == 2u);
    CHECK_NEAR(bgeom_multi_poly_area(&mp), 8.0, 1e-10);
    bgeom_multi_poly_destroy(&mp);

    bgeom_poly_destroy(&outer_p);
    bgeom_poly_destroy(&inner_p);
    bgeom_poly_destroy(&w1);
    bgeom_poly_destroy(&w2);
    bgeom_poly_destroy(&upoly);
    bgeom_poly_destroy(&bar);
    bgeom_poly_destroy(&pa);
    bgeom_poly_destroy(&pb);
    bgeom_poly_destroy(&clipped);
    bgeom_poly_destroy(&dia);
    bgeom_poly_destroy(&sq);
}

/* -------------------------------------------------------------------------
 * 4. Spatial R-Tree Cross-Checked Against Brute-Force Over 1,000 Random Boxes
 * ------------------------------------------------------------------------- */
typedef struct {
    bgeom_box_t box;
    uint64_t    id;
    bool        alive;
} ref_entry_t;

typedef struct {
    double   dist_sq;
    uint64_t id;
} ref_knn_t;

static int cmp_u64_asc(const void *a, const void *b) {
    uint64_t va = *(const uint64_t *)a;
    uint64_t vb = *(const uint64_t *)b;
    return (va > vb) - (va < vb);
}

static int cmp_ref_knn(const void *a, const void *b) {
    const ref_knn_t *ka = (const ref_knn_t *)a;
    const ref_knn_t *kb = (const ref_knn_t *)b;
    if (ka->dist_sq < kb->dist_sq) return -1;
    if (ka->dist_sq > kb->dist_sq) return 1;
    return (ka->id > kb->id) - (ka->id < kb->id);
}

static uint32_t next_u32(uint32_t *state) {
    *state = (*state) * 1664525u + 1013904223u;
    return *state;
}

static double next_uniform(uint32_t *state, double lo, double hi) {
    double t = (double)(next_u32(state) & 0xFFFFFFu) / (double)0xFFFFFFu;
    return lo + t * (hi - lo);
}

static void verify_rtree_vs_bruteforce(
    const bgeom_rtree_t *tree,
    const ref_entry_t   *refs,
    size_t               n_refs,
    uint32_t            *rng)
{
    uint64_t rt_ids[1024];
    uint64_t bf_ids[1024];
    ref_knn_t bf_knn[1024];

    /* 30 random range queries */
    for (int q = 0; q < 30; ++q) {
        double x0 = next_uniform(rng, -10.0, 100.0);
        double y0 = next_uniform(rng, -10.0, 100.0);
        double w  = next_uniform(rng, 1.0, 35.0);
        double h  = next_uniform(rng, 1.0, 35.0);
        bgeom_box_t qbox = bgeom_box(x0, y0, x0 + w, y0 + h);

        size_t rt_n = bgeom_rtree_query_intersects(tree, qbox, rt_ids, 1024u);
        size_t rt_cnt_only = bgeom_rtree_query_intersects(tree, qbox, NULL, 0u);
        CHECK(rt_n == rt_cnt_only);

        size_t bf_n = 0;
        for (size_t i = 0; i < n_refs; ++i) {
            if (refs[i].alive && bgeom_box_intersects(refs[i].box, qbox)) {
                bf_ids[bf_n++] = refs[i].id;
            }
        }
        CHECK(rt_n == bf_n);
        if (rt_n == bf_n && rt_n > 0) {
            qsort(rt_ids, rt_n, sizeof(uint64_t), cmp_u64_asc);
            qsort(bf_ids, bf_n, sizeof(uint64_t), cmp_u64_asc);
            CHECK(memcmp(rt_ids, bf_ids, rt_n * sizeof(uint64_t)) == 0);
        }
    }

    /* 30 random KNN queries across varying k */
    const size_t ks[] = { 1u, 5u, 17u, 40u };
    for (int q = 0; q < 30; ++q) {
        bgeom_point_t pt = bgeom_point(
            next_uniform(rng, -20.0, 120.0),
            next_uniform(rng, -20.0, 120.0));
        size_t k = ks[(size_t)q % (sizeof(ks) / sizeof(ks[0]))];

        size_t bf_n = 0;
        for (size_t i = 0; i < n_refs; ++i) {
            if (!refs[i].alive) continue;
            bf_knn[bf_n].dist_sq = bgeom_distance_sq_point_box(pt, refs[i].box);
            bf_knn[bf_n].id      = refs[i].id;
            bf_n++;
        }
        qsort(bf_knn, bf_n, sizeof(ref_knn_t), cmp_ref_knn);
        size_t expected_k = (k < bf_n) ? k : bf_n;

        size_t rt_k = bgeom_rtree_query_nearest(tree, pt, k, rt_ids);
        CHECK(rt_k == expected_k);
        if (rt_k == expected_k) {
            bool all_eq = true;
            for (size_t j = 0; j < rt_k; ++j) {
                if (rt_ids[j] != bf_knn[j].id) {
                    all_eq = false;
                    break;
                }
            }
            CHECK(all_eq);
        }
    }
}

static void test_spatial_rtree_1000(bgeom_alloc_t *alloc) {
    enum { NUM_BOXES = 1000 };
    ref_entry_t *refs = (ref_entry_t *)malloc(NUM_BOXES * sizeof(ref_entry_t));
    CHECK(refs != NULL);
    if (!refs) return;

    bgeom_rtree_t tree;
    bgeom_rtree_init(&tree, alloc);
    CHECK(bgeom_rtree_size(&tree) == 0u);

    uint32_t rng = 0xCAFEBABEu;
    for (size_t i = 0; i < NUM_BOXES; ++i) {
        double x = next_uniform(&rng, 0.0, 100.0);
        double y = next_uniform(&rng, 0.0, 100.0);
        double w = next_uniform(&rng, 0.2, 8.0);
        double h = next_uniform(&rng, 0.2, 8.0);
        refs[i].box   = bgeom_box(x, y, x + w, y + h);
        refs[i].id    = (uint64_t)(10000u + i);
        refs[i].alive = true;
        CHECK(bgeom_rtree_insert(&tree, refs[i].box, refs[i].id) == BGEOM_OK);
    }
    CHECK(bgeom_rtree_size(&tree) == NUM_BOXES);

    /* Cross-check range & KNN over all 1,000 boxes */
    verify_rtree_vs_bruteforce(&tree, refs, NUM_BOXES, &rng);

    /* Remove 450 boxes (exercising CondenseTree leaf & internal node reinsertion) */
    for (size_t step = 0; step < 450u; ++step) {
        size_t idx = (step * 7u + 3u) % NUM_BOXES;
        while (!refs[idx].alive) idx = (idx + 1u) % NUM_BOXES;
        CHECK(bgeom_rtree_remove(&tree, refs[idx].box, refs[idx].id));
        /* Removing again must return false */
        CHECK(!bgeom_rtree_remove(&tree, refs[idx].box, refs[idx].id));
        refs[idx].alive = false;
    }
    CHECK(bgeom_rtree_size(&tree) == 550u);

    /* Cross-check range & KNN over remaining 550 boxes */
    verify_rtree_vs_bruteforce(&tree, refs, NUM_BOXES, &rng);

    /* Remove all remaining 550 boxes down to empty */
    for (size_t i = 0; i < NUM_BOXES; ++i) {
        if (refs[i].alive) {
            CHECK(bgeom_rtree_remove(&tree, refs[i].box, refs[i].id));
            refs[i].alive = false;
        }
    }
    CHECK(bgeom_rtree_size(&tree) == 0u);
    uint64_t dummy = 0;
    CHECK(bgeom_rtree_query_intersects(&tree, bgeom_box(0, 0, 100, 100), &dummy, 1u) == 0u);
    CHECK(bgeom_rtree_query_nearest(&tree, bgeom_point(50, 50), 1u, &dummy) == 0u);

    bgeom_rtree_destroy(&tree);
    free(refs);
}

int main(void) {
    track_ctx_t track = { 0, 0 };
    bgeom_alloc_t alloc = { track_alloc_fn, track_free_fn, &track };

    test_primitives_and_segments();
    test_polygons_and_convex_hull(&alloc);
    test_polygon_booleans(&alloc);
    test_spatial_rtree_1000(&alloc);

    CHECK(track.active_blocks == 0u);
    CHECK(track.active_bytes  == 0u);

    if (g_fails != 0) {
        fprintf(stderr, "FAILED %d / %d assertions\n", g_fails, g_checks);
        return 1;
    }
    printf("PASSED all %d assertions (bgeom)\n", g_checks);
    return 0;
}
