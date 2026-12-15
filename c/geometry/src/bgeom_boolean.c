/*
 * bgeom_boolean.c - Sutherland-Hodgman convex clipping & general 2D polygon booleans
 */

#include "bgeom_internal.h"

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
