/*
 * bgraph_paths_mst.c - Dijkstra, Bellman-Ford, A*, Kruskal MST, and Prim MST
 */

#include "bgraph_internal.h"

/* =========================================================================
 * Path Reconstruction Helper
 * ========================================================================= */
BGRAPH_API bgraph_err_t bgraph_reconstruct_path(
    const uint32_t *parent,
    uint32_t        num_vertices,
    uint32_t        source,
    uint32_t        target,
    uint32_t       *out_path,
    uint32_t        path_cap,
    uint32_t       *out_path_len)
{
    if (out_path_len) *out_path_len = 0;
    if (!parent || source >= num_vertices || target >= num_vertices) {
        return BGRAPH_ERR_INVALID_ARG;
    }

    /* First pass: count hops backwards from `target` to `source` */
    uint32_t len = 1u;
    uint32_t cur = target;
    while (cur != source) {
        uint32_t p = parent[cur];
        if (p == BGRAPH_INVALID_VERTEX || p >= num_vertices || len > num_vertices) {
            return BGRAPH_ERR_UNREACHABLE;
        }
        cur = p;
        len++;
    }

    if (out_path_len) *out_path_len = len;
    if (!out_path) return BGRAPH_OK;
    if (path_cap < len) return BGRAPH_ERR_BUFFER_TOO_SMALL;

    cur = target;
    for (uint32_t i = len; i > 0; --i) {
        out_path[i - 1u] = cur;
        if (cur != source) cur = parent[cur];
    }
    return BGRAPH_OK;
}

/* =========================================================================
 * 1. Dijkstra Single-Source Shortest Paths (`bgraph_dijkstra`)
 * ========================================================================= */
BGRAPH_API bgraph_err_t bgraph_dijkstra(
    bgraph_view_t   g,
    uint32_t        source,
    double         *out_dist,
    uint32_t       *out_parent,
    bgraph_alloc_t *scratch_alloc)
{
    if (!bg_view_valid(g) || !out_dist) return BGRAPH_ERR_INVALID_ARG;
    uint32_t V = bgraph_view_num_vertices(g);
    if (source >= V) return BGRAPH_ERR_OUT_OF_RANGE;

    bgraph_alloc_t *a = bg_resolve_alloc(scratch_alloc);
    bg_idx_heap_t pq;
    if (!bg_iheap_init(&pq, V, a)) return BGRAPH_ERR_OOM;

    for (uint32_t i = 0; i < V; ++i) {
        out_dist[i] = INFINITY;
        if (out_parent) out_parent[i] = BGRAPH_INVALID_VERTEX;
    }

    out_dist[source] = 0.0;
    bg_iheap_push_or_decrease(&pq, source, 0.0);

    while (pq.size > 0) {
        uint32_t u = bg_iheap_pop_min(&pq);
        double du  = out_dist[u];

        uint32_t deg = bg_out_deg(g, u);
        for (uint32_t i = 0; i < deg; ++i) {
            uint32_t v = 0;
            double   w = 0.0;
            bg_out_arc(g, u, i, &v, &w);
            if (w < 0.0 || isnan(w)) {
                bg_iheap_destroy(&pq, a);
                return BGRAPH_ERR_NEGATIVE_WEIGHT;
            }
            double alt = du + w;
            if (alt < out_dist[v]) {
                out_dist[v] = alt;
                if (out_parent) out_parent[v] = u;
                bg_iheap_push_or_decrease(&pq, v, alt);
            }
        }
    }

    bg_iheap_destroy(&pq, a);
    return BGRAPH_OK;
}

/* =========================================================================
 * 2. Bellman-Ford Shortest Paths + Negative-Cycle Detection
 * ========================================================================= */
BGRAPH_API bgraph_err_t bgraph_bellman_ford(
    bgraph_view_t   g,
    uint32_t        source,
    double         *out_dist,
    uint32_t       *out_parent,
    uint32_t       *out_neg_cycle_vertex,
    bgraph_alloc_t *scratch_alloc)
{
    (void)scratch_alloc;
    if (out_neg_cycle_vertex) *out_neg_cycle_vertex = BGRAPH_INVALID_VERTEX;
    if (!bg_view_valid(g) || !out_dist) return BGRAPH_ERR_INVALID_ARG;
    uint32_t V = bgraph_view_num_vertices(g);
    if (source >= V) return BGRAPH_ERR_OUT_OF_RANGE;

    for (uint32_t i = 0; i < V; ++i) {
        out_dist[i] = INFINITY;
        if (out_parent) out_parent[i] = BGRAPH_INVALID_VERTEX;
    }
    out_dist[source] = 0.0;

    bool any_relaxed = false;
    uint32_t last_relaxed_v = BGRAPH_INVALID_VERTEX;

    for (uint32_t pass = 0; pass < V; ++pass) {
        any_relaxed    = false;
        last_relaxed_v = BGRAPH_INVALID_VERTEX;

        for (uint32_t u = 0; u < V; ++u) {
            double du = out_dist[u];
            if (!isfinite(du)) continue;

            uint32_t deg = bg_out_deg(g, u);
            for (uint32_t i = 0; i < deg; ++i) {
                uint32_t v = 0;
                double   w = 0.0;
                bg_out_arc(g, u, i, &v, &w);
                if (isnan(w)) return BGRAPH_ERR_INVALID_ARG;

                double alt = du + w;
                /* Guard against tiny floating-point rounding jitter on 0-cycles via 1e-15ulp check? Exact `<` for exact weights */
                if (alt < out_dist[v]) {
                    out_dist[v]    = alt;
                    if (out_parent) out_parent[v] = u;
                    any_relaxed    = true;
                    last_relaxed_v = v;
                }
            }
        }
        if (!any_relaxed) break;
    }

    if (any_relaxed) {
        if (out_neg_cycle_vertex) *out_neg_cycle_vertex = last_relaxed_v;
        return BGRAPH_ERR_NEGATIVE_CYCLE;
    }
    return BGRAPH_OK;
}

/* =========================================================================
 * 3. A* Heuristic Point-to-Point Shortest Path (`bgraph_astar`)
 * ========================================================================= */
BGRAPH_API bgraph_err_t bgraph_astar(
    bgraph_view_t       g,
    uint32_t            start,
    uint32_t            goal,
    bgraph_heuristic_fn heuristic,
    void               *user_ctx,
    double             *out_cost,
    uint32_t           *out_parent,
    bgraph_alloc_t     *scratch_alloc)
{
    if (out_cost) *out_cost = INFINITY;
    if (!bg_view_valid(g)) return BGRAPH_ERR_INVALID_ARG;
    uint32_t V = bgraph_view_num_vertices(g);
    if (start >= V || goal >= V) return BGRAPH_ERR_OUT_OF_RANGE;

    bgraph_alloc_t *a = bg_resolve_alloc(scratch_alloc);
    double *g_score = (double *)bg_alloc(a, (size_t)V * sizeof(double));
    if (!g_score) return BGRAPH_ERR_OOM;

    bg_idx_heap_t open;
    if (!bg_iheap_init(&open, V, a)) {
        bg_free(a, g_score, (size_t)V * sizeof(double));
        return BGRAPH_ERR_OOM;
    }

    for (uint32_t i = 0; i < V; ++i) {
        g_score[i] = INFINITY;
        if (out_parent) out_parent[i] = BGRAPH_INVALID_VERTEX;
    }

    g_score[start] = 0.0;
    double h0 = heuristic ? heuristic(start, goal, user_ctx) : 0.0;
    bg_iheap_push_or_decrease(&open, start, h0);

    bool found = false;
    while (open.size > 0) {
        uint32_t u = bg_iheap_pop_min(&open);
        if (u == goal) {
            found = true;
            break;
        }

        double gu = g_score[u];
        uint32_t deg = bg_out_deg(g, u);
        for (uint32_t i = 0; i < deg; ++i) {
            uint32_t v = 0;
            double   w = 0.0;
            bg_out_arc(g, u, i, &v, &w);
            if (w < 0.0 || isnan(w)) {
                bg_iheap_destroy(&open, a);
                bg_free(a, g_score, (size_t)V * sizeof(double));
                return BGRAPH_ERR_NEGATIVE_WEIGHT;
            }
            double tentative_g = gu + w;
            if (tentative_g < g_score[v]) {
                g_score[v] = tentative_g;
                if (out_parent) out_parent[v] = u;
                double hv = heuristic ? heuristic(v, goal, user_ctx) : 0.0;
                bg_iheap_push_or_decrease(&open, v, tentative_g + hv);
            }
        }
    }

    bgraph_err_t rc = BGRAPH_ERR_UNREACHABLE;
    if (found) {
        if (out_cost) *out_cost = g_score[goal];
        rc = BGRAPH_OK;
    }

    bg_iheap_destroy(&open, a);
    bg_free(a, g_score, (size_t)V * sizeof(double));
    return rc;
}

/* =========================================================================
 * 4. Kruskal's Minimum Spanning Tree / Forest (`bgraph_kruskal_mst`)
 * ========================================================================= */
static bool bg_edge_less(const bgraph_edge_t *a, const bgraph_edge_t *b) {
    if (a->weight != b->weight) return a->weight < b->weight;
    if (a->u != b->u) return a->u < b->u;
    return a->v < b->v;
}

static void bg_heapsort_edges(bgraph_edge_t *arr, size_t n) {
    if (n <= 1u) return;
    /* Build max-heap */
    for (size_t start = n / 2u; start > 0; --start) {
        size_t root = start - 1u;
        for (;;) {
            size_t child = root * 2u + 1u;
            if (child >= n) break;
            if (child + 1u < n && bg_edge_less(&arr[child], &arr[child + 1u])) {
                child++;
            }
            if (!bg_edge_less(&arr[root], &arr[child])) break;
            bgraph_edge_t tmp = arr[root];
            arr[root]  = arr[child];
            arr[child] = tmp;
            root       = child;
        }
    }
    /* Extract max repeatedly */
    for (size_t end = n - 1u; end > 0; --end) {
        bgraph_edge_t tmp = arr[end];
        arr[end] = arr[0];
        arr[0]   = tmp;

        size_t root = 0;
        for (;;) {
            size_t child = root * 2u + 1u;
            if (child >= end) break;
            if (child + 1u < end && bg_edge_less(&arr[child], &arr[child + 1u])) {
                child++;
            }
            if (!bg_edge_less(&arr[root], &arr[child])) break;
            bgraph_edge_t s = arr[root];
            arr[root]  = arr[child];
            arr[child] = s;
            root       = child;
        }
    }
}

static uint32_t bg_uf_find(uint32_t *parent, uint32_t x) {
    uint32_t root = x;
    while (parent[root] != root) {
        root = parent[root];
    }
    while (x != root) {
        uint32_t next = parent[x];
        parent[x] = root;
        x = next;
    }
    return root;
}

static bool bg_uf_union(uint32_t *parent, uint8_t *rank, uint32_t a, uint32_t b) {
    uint32_t ra = bg_uf_find(parent, a);
    uint32_t rb = bg_uf_find(parent, b);
    if (ra == rb) return false;
    if (rank[ra] < rank[rb]) {
        parent[ra] = rb;
    } else if (rank[ra] > rank[rb]) {
        parent[rb] = ra;
    } else {
        parent[rb] = ra;
        rank[ra]++;
    }
    return true;
}

BGRAPH_API bgraph_err_t bgraph_kruskal_mst(
    bgraph_view_t   g,
    bgraph_edge_t  *out_mst_edges,
    uint32_t       *out_edge_count,
    double         *out_total_weight,
    bool           *out_is_connected,
    bgraph_alloc_t *scratch_alloc)
{
    if (out_edge_count) *out_edge_count = 0;
    if (out_total_weight) *out_total_weight = 0.0;
    if (out_is_connected) *out_is_connected = true;
    if (!bg_view_valid(g)) return BGRAPH_ERR_INVALID_ARG;

    uint32_t V = bgraph_view_num_vertices(g);
    if (V <= 1u) return BGRAPH_OK;

    bool is_dir = bgraph_view_is_directed(g);
    size_t raw_edges = 0;
    for (uint32_t u = 0; u < V; ++u) {
        uint32_t deg = bg_out_deg(g, u);
        for (uint32_t i = 0; i < deg; ++i) {
            uint32_t v = 0;
            double   w = 0.0;
            bg_out_arc(g, u, i, &v, &w);
            if (u == v) continue;
            if (!is_dir && u > v) continue; /* Avoid duplicate undirected half-edge */
            raw_edges++;
        }
    }

    bgraph_alloc_t *a = bg_resolve_alloc(scratch_alloc);
    bgraph_edge_t *elist = NULL;
    if (raw_edges > 0) {
        elist = (bgraph_edge_t *)bg_alloc(a, raw_edges * sizeof(bgraph_edge_t));
        if (!elist) return BGRAPH_ERR_OOM;
    }

    uint32_t *uf_par  = (uint32_t *)bg_alloc(a, (size_t)V * sizeof(uint32_t));
    uint8_t  *uf_rank = (uint8_t *)bg_alloc(a, (size_t)V);
    if (!uf_par || !uf_rank) {
        if (elist)   bg_free(a, elist, raw_edges * sizeof(bgraph_edge_t));
        if (uf_par)  bg_free(a, uf_par, (size_t)V * sizeof(uint32_t));
        if (uf_rank) bg_free(a, uf_rank, (size_t)V);
        return BGRAPH_ERR_OOM;
    }

    size_t idx = 0;
    for (uint32_t u = 0; u < V; ++u) {
        uf_par[u]  = u;
        uf_rank[u] = 0;
        uint32_t deg = bg_out_deg(g, u);
        for (uint32_t i = 0; i < deg; ++i) {
            uint32_t v = 0;
            double   w = 0.0;
            bg_out_arc(g, u, i, &v, &w);
            if (u == v) continue;
            if (!is_dir && u > v) continue;
            elist[idx].u      = u;
            elist[idx].v      = v;
            elist[idx].weight = w;
            idx++;
        }
    }

    bg_heapsort_edges(elist, raw_edges);

    uint32_t chosen = 0;
    double   total  = 0.0;
    for (size_t i = 0; i < raw_edges && chosen < V - 1u; ++i) {
        if (bg_uf_union(uf_par, uf_rank, elist[i].u, elist[i].v)) {
            if (out_mst_edges) out_mst_edges[chosen] = elist[i];
            total += elist[i].weight;
            chosen++;
        }
    }

    if (out_edge_count)   *out_edge_count   = chosen;
    if (out_total_weight) *out_total_weight = total;
    if (out_is_connected) *out_is_connected = (chosen == V - 1u);

    bg_free(a, uf_rank, (size_t)V);
    bg_free(a, uf_par, (size_t)V * sizeof(uint32_t));
    if (elist) bg_free(a, elist, raw_edges * sizeof(bgraph_edge_t));
    return BGRAPH_OK;
}

/* =========================================================================
 * 5. Prim's Minimum Spanning Tree / Forest (`bgraph_prim_mst`)
 * ========================================================================= */
BGRAPH_API bgraph_err_t bgraph_prim_mst(
    bgraph_view_t   g,
    bgraph_edge_t  *out_mst_edges,
    uint32_t       *out_edge_count,
    double         *out_total_weight,
    bool           *out_is_connected,
    bgraph_alloc_t *scratch_alloc)
{
    if (out_edge_count) *out_edge_count = 0;
    if (out_total_weight) *out_total_weight = 0.0;
    if (out_is_connected) *out_is_connected = true;
    if (!bg_view_valid(g)) return BGRAPH_ERR_INVALID_ARG;

    uint32_t V = bgraph_view_num_vertices(g);
    if (V <= 1u) return BGRAPH_OK;

    bgraph_alloc_t *a  = bg_resolve_alloc(scratch_alloc);
    uint8_t  *in_mst   = (uint8_t *)bg_alloc(a, (size_t)V);
    uint32_t *best_src = (uint32_t *)bg_alloc(a, (size_t)V * sizeof(uint32_t));
    double   *best_w   = (double *)bg_alloc(a, (size_t)V * sizeof(double));
    if (!in_mst || !best_src || !best_w) {
        if (in_mst)   bg_free(a, in_mst, (size_t)V);
        if (best_src) bg_free(a, best_src, (size_t)V * sizeof(uint32_t));
        if (best_w)   bg_free(a, best_w, (size_t)V * sizeof(double));
        return BGRAPH_ERR_OOM;
    }

    bg_idx_heap_t pq;
    if (!bg_iheap_init(&pq, V, a)) {
        bg_free(a, best_w, (size_t)V * sizeof(double));
        bg_free(a, best_src, (size_t)V * sizeof(uint32_t));
        bg_free(a, in_mst, (size_t)V);
        return BGRAPH_ERR_OOM;
    }

    memset(in_mst, 0, (size_t)V);
    for (uint32_t i = 0; i < V; ++i) {
        best_src[i] = BGRAPH_INVALID_VERTEX;
        best_w[i]   = INFINITY;
    }

    uint32_t chosen     = 0;
    uint32_t components = 0;
    double   total      = 0.0;

    for (uint32_t seed = 0; seed < V; ++seed) {
        if (in_mst[seed]) continue;
        components++;
        best_w[seed] = 0.0;
        bg_iheap_push_or_decrease(&pq, seed, 0.0);

        while (pq.size > 0) {
            uint32_t u = bg_iheap_pop_min(&pq);
            if (in_mst[u]) continue;
            in_mst[u] = 1u;

            if (best_src[u] != BGRAPH_INVALID_VERTEX) {
                if (out_mst_edges) {
                    out_mst_edges[chosen].u      = best_src[u];
                    out_mst_edges[chosen].v      = u;
                    out_mst_edges[chosen].weight = best_w[u];
                }
                total += best_w[u];
                chosen++;
            }

            uint32_t deg = bg_out_deg(g, u);
            for (uint32_t i = 0; i < deg; ++i) {
                uint32_t v = 0;
                double   w = 0.0;
                bg_out_arc(g, u, i, &v, &w);
                if (!in_mst[v] && w < best_w[v]) {
                    best_w[v]   = w;
                    best_src[v] = u;
                    bg_iheap_push_or_decrease(&pq, v, w);
                }
            }
        }
    }

    if (out_edge_count)   *out_edge_count   = chosen;
    if (out_total_weight) *out_total_weight = total;
    if (out_is_connected) *out_is_connected = (components <= 1u);

    bg_iheap_destroy(&pq, a);
    bg_free(a, best_w, (size_t)V * sizeof(double));
    bg_free(a, best_src, (size_t)V * sizeof(uint32_t));
    bg_free(a, in_mst, (size_t)V);
    return BGRAPH_OK;
}
