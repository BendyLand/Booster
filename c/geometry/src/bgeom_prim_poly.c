/*
 * bgeom_prim_poly.c - Default allocator, 2D primitives, predicates, polygons, and convex hull
 */

#include "bgeom_internal.h"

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
