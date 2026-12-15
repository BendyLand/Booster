/*
 * bgraph_traverse.c - Non-recursive BFS, DFS, cycle detection, topological
 *                     sort, and Tarjan's Strongly Connected Components
 */

#include "bgraph_internal.h"

/* =========================================================================
 * 1. Breadth-First Search (`bgraph_bfs`)
 * ========================================================================= */
BGRAPH_API bgraph_err_t bgraph_bfs(
    bgraph_view_t          g,
    uint32_t               source,
    uint32_t              *out_dist_hops,
    uint32_t              *out_parent,
    uint32_t              *out_order,
    uint32_t              *out_visited,
    bgraph_visit_vertex_fn visitor,
    void                  *user_ctx,
    bgraph_alloc_t        *scratch_alloc)
{
    if (out_visited) *out_visited = 0;
    if (!bg_view_valid(g)) return BGRAPH_ERR_INVALID_ARG;
    uint32_t V = bgraph_view_num_vertices(g);
    if (source >= V) return BGRAPH_ERR_OUT_OF_RANGE;

    bgraph_alloc_t *a = bg_resolve_alloc(scratch_alloc);
    uint32_t *queue = (uint32_t *)bg_alloc(a, (size_t)V * sizeof(uint32_t));
    if (!queue) return BGRAPH_ERR_OOM;

    uint32_t *dist = out_dist_hops;
    bool own_dist  = (dist == NULL);
    if (own_dist) {
        dist = (uint32_t *)bg_alloc(a, (size_t)V * sizeof(uint32_t));
        if (!dist) {
            bg_free(a, queue, (size_t)V * sizeof(uint32_t));
            return BGRAPH_ERR_OOM;
        }
    }

    for (uint32_t i = 0; i < V; ++i) {
        dist[i] = UINT32_MAX;
        if (out_parent) out_parent[i] = BGRAPH_INVALID_VERTEX;
    }

    uint32_t qhead = 0, qtail = 0;
    dist[source]   = 0;
    queue[qtail++] = source;

    while (qhead < qtail) {
        uint32_t u = queue[qhead++];
        if (out_order) out_order[qhead - 1u] = u;
        if (visitor && !visitor(u, dist[u], user_ctx)) {
            break;
        }

        uint32_t deg = bg_out_deg(g, u);
        for (uint32_t i = 0; i < deg; ++i) {
            uint32_t v = 0;
            double w   = 0.0;
            bg_out_arc(g, u, i, &v, &w);
            if (dist[v] == UINT32_MAX) {
                dist[v] = dist[u] + 1u;
                if (out_parent) out_parent[v] = u;
                queue[qtail++] = v;
            }
        }
    }

    if (out_visited) *out_visited = qhead;
    if (own_dist) bg_free(a, dist, (size_t)V * sizeof(uint32_t));
    bg_free(a, queue, (size_t)V * sizeof(uint32_t));
    return BGRAPH_OK;
}

/* =========================================================================
 * 2. Non-Recursive Depth-First Search (`bgraph_dfs_from`, `bgraph_dfs`)
 * ========================================================================= */
#define BGRAPH_PRIV_COLOR_WHITE 0u
#define BGRAPH_PRIV_COLOR_GRAY  1u
#define BGRAPH_PRIV_COLOR_BLACK 2u

typedef struct {
    uint32_t u;
    uint32_t next_arc;
} bg_dfs_frame_t;

static bgraph_err_t bg_dfs_core(
    bgraph_view_t   g,
    bool            single_source,
    uint32_t        source,
    uint32_t       *out_discover,
    uint32_t       *out_finish,
    uint32_t       *out_parent,
    uint32_t       *out_preorder,
    uint32_t       *out_visited,
    bool           *out_cycle_detected,
    uint32_t       *out_postorder,
    bgraph_alloc_t *scratch_alloc)
{
    if (out_visited) *out_visited = 0;
    if (out_cycle_detected) *out_cycle_detected = false;
    if (!bg_view_valid(g)) return BGRAPH_ERR_INVALID_ARG;

    uint32_t V = bgraph_view_num_vertices(g);
    if (single_source && source >= V) return BGRAPH_ERR_OUT_OF_RANGE;
    if (V == 0) return BGRAPH_OK;

    bgraph_alloc_t *a = bg_resolve_alloc(scratch_alloc);
    uint8_t *color    = (uint8_t *)bg_alloc(a, (size_t)V);
    uint32_t *par     = out_parent ? out_parent : (uint32_t *)bg_alloc(a, (size_t)V * sizeof(uint32_t));
    bg_dfs_frame_t *st = (bg_dfs_frame_t *)bg_alloc(a, (size_t)V * sizeof(bg_dfs_frame_t));

    if (!color || !par || !st) {
        if (color) bg_free(a, color, (size_t)V);
        if (!out_parent && par) bg_free(a, par, (size_t)V * sizeof(uint32_t));
        if (st) bg_free(a, st, (size_t)V * sizeof(bg_dfs_frame_t));
        return BGRAPH_ERR_OOM;
    }

    memset(color, BGRAPH_PRIV_COLOR_WHITE, (size_t)V);
    for (uint32_t i = 0; i < V; ++i) {
        par[i] = BGRAPH_INVALID_VERTEX;
        if (out_discover) out_discover[i] = 0;
        if (out_finish)   out_finish[i]   = 0;
    }

    bool is_dir        = bgraph_view_is_directed(g);
    uint32_t timer     = 0;
    uint32_t pre_cnt   = 0;
    uint32_t post_cnt  = 0;

    uint32_t root_begin = single_source ? source : 0u;
    uint32_t root_end   = single_source ? (source + 1u) : V;

    for (uint32_t root = root_begin; root < root_end; ++root) {
        if (color[root] != BGRAPH_PRIV_COLOR_WHITE) continue;

        color[root] = BGRAPH_PRIV_COLOR_GRAY;
        ++timer;
        if (out_discover) out_discover[root] = timer;
        if (out_preorder) out_preorder[pre_cnt] = root;
        pre_cnt++;

        uint32_t top = 0;
        st[top].u        = root;
        st[top].next_arc = 0;
        top++;

        while (top > 0) {
            bg_dfs_frame_t *fr = &st[top - 1u];
            uint32_t u   = fr->u;
            uint32_t deg = bg_out_deg(g, u);

            if (fr->next_arc >= deg) {
                color[u] = BGRAPH_PRIV_COLOR_BLACK;
                ++timer;
                if (out_finish)    out_finish[u]             = timer;
                if (out_postorder) out_postorder[post_cnt++] = u;
                top--;
                continue;
            }

            /* For undirected cycle checks, track parallel multiedges to `par[u]` */
            uint32_t v = 0;
            double   w = 0.0;
            uint32_t arc_idx = fr->next_arc++;
            bg_out_arc(g, u, arc_idx, &v, &w);

            if (color[v] == BGRAPH_PRIV_COLOR_WHITE) {
                par[v]   = u;
                color[v] = BGRAPH_PRIV_COLOR_GRAY;
                ++timer;
                if (out_discover) out_discover[v] = timer;
                if (out_preorder) out_preorder[pre_cnt] = v;
                pre_cnt++;

                st[top].u        = v;
                st[top].next_arc = 0;
                top++;
            } else if (color[v] == BGRAPH_PRIV_COLOR_GRAY) {
                if (is_dir) {
                    if (out_cycle_detected) *out_cycle_detected = true;
                } else if (u == v || v != par[u]) {
                    if (out_cycle_detected) *out_cycle_detected = true;
                } else {
                    /* Check if there was ALREADY a previous arc from `u` to `par[u]` (parallel undirected edge) */
                    for (uint32_t prev = 0; prev < arc_idx; ++prev) {
                        uint32_t pv = 0;
                        double pw   = 0.0;
                        bg_out_arc(g, u, prev, &pv, &pw);
                        if (pv == v) {
                            if (out_cycle_detected) *out_cycle_detected = true;
                            break;
                        }
                    }
                }
            }
        }
    }

    if (out_visited) *out_visited = pre_cnt;

    bg_free(a, st, (size_t)V * sizeof(bg_dfs_frame_t));
    if (!out_parent) bg_free(a, par, (size_t)V * sizeof(uint32_t));
    bg_free(a, color, (size_t)V);
    return BGRAPH_OK;
}

BGRAPH_API bgraph_err_t bgraph_dfs_from(
    bgraph_view_t   g,
    uint32_t        source,
    uint32_t       *out_parent,
    uint32_t       *out_preorder,
    uint32_t       *out_visited,
    bgraph_alloc_t *scratch_alloc)
{
    return bg_dfs_core(g, true, source, NULL, NULL, out_parent, out_preorder,
                       out_visited, NULL, NULL, scratch_alloc);
}

BGRAPH_API bgraph_err_t bgraph_dfs(
    bgraph_view_t   g,
    uint32_t       *out_discover_time,
    uint32_t       *out_finish_time,
    uint32_t       *out_parent,
    uint32_t       *out_preorder,
    bgraph_alloc_t *scratch_alloc)
{
    return bg_dfs_core(g, false, 0, out_discover_time, out_finish_time, out_parent,
                       out_preorder, NULL, NULL, NULL, scratch_alloc);
}

/* =========================================================================
 * 3. Cycle Detection & Topological Sort (`bgraph_has_cycle`, `bgraph_toposort`)
 * ========================================================================= */
BGRAPH_API bgraph_err_t bgraph_has_cycle(
    bgraph_view_t   g,
    bool           *out_has_cycle,
    bgraph_alloc_t *scratch_alloc)
{
    if (!out_has_cycle) return BGRAPH_ERR_INVALID_ARG;
    return bg_dfs_core(g, false, 0, NULL, NULL, NULL, NULL, NULL,
                       out_has_cycle, NULL, scratch_alloc);
}

BGRAPH_API bgraph_err_t bgraph_toposort(
    bgraph_view_t   g,
    uint32_t       *out_order,
    bgraph_alloc_t *scratch_alloc)
{
    if (!bg_view_valid(g)) return BGRAPH_ERR_INVALID_ARG;
    if (!bgraph_view_is_directed(g)) return BGRAPH_ERR_UNDIRECTED_NOT_ALLOWED;

    uint32_t V = bgraph_view_num_vertices(g);
    if (V == 0) return BGRAPH_OK;
    if (!out_order) return BGRAPH_ERR_INVALID_ARG;

    bool has_cycle = false;
    bgraph_err_t err = bg_dfs_core(g, false, 0, NULL, NULL, NULL, NULL, NULL,
                                   &has_cycle, out_order, scratch_alloc);
    if (err != BGRAPH_OK) return err;
    if (has_cycle) return BGRAPH_ERR_HAS_CYCLE;

    /* Reverse post-order in-place to yield topological order */
    for (uint32_t i = 0; i < V / 2u; ++i) {
        uint32_t tmp          = out_order[i];
        out_order[i]          = out_order[V - 1u - i];
        out_order[V - 1u - i] = tmp;
    }
    return BGRAPH_OK;
}

/* =========================================================================
 * 4. Non-Recursive Tarjan's Strongly Connected Components (`bgraph_tarjan_scc`)
 * ========================================================================= */
BGRAPH_API bgraph_err_t bgraph_tarjan_scc(
    bgraph_view_t   g,
    uint32_t       *out_component,
    uint32_t       *out_num_components,
    bgraph_alloc_t *scratch_alloc)
{
    if (out_num_components) *out_num_components = 0;
    if (!bg_view_valid(g) || !out_num_components) return BGRAPH_ERR_INVALID_ARG;

    uint32_t V = bgraph_view_num_vertices(g);
    if (V == 0) return BGRAPH_OK;
    if (!out_component) return BGRAPH_ERR_INVALID_ARG;

    bgraph_alloc_t *a      = bg_resolve_alloc(scratch_alloc);
    uint32_t *disc         = (uint32_t *)bg_alloc(a, (size_t)V * sizeof(uint32_t));
    uint32_t *low          = (uint32_t *)bg_alloc(a, (size_t)V * sizeof(uint32_t));
    uint32_t *scc_stack    = (uint32_t *)bg_alloc(a, (size_t)V * sizeof(uint32_t));
    uint8_t  *on_stack     = (uint8_t *)bg_alloc(a, (size_t)V);
    bg_dfs_frame_t *cstack = (bg_dfs_frame_t *)bg_alloc(a, (size_t)V * sizeof(bg_dfs_frame_t));

    if (!disc || !low || !scc_stack || !on_stack || !cstack) {
        if (disc)      bg_free(a, disc, (size_t)V * sizeof(uint32_t));
        if (low)       bg_free(a, low, (size_t)V * sizeof(uint32_t));
        if (scc_stack) bg_free(a, scc_stack, (size_t)V * sizeof(uint32_t));
        if (on_stack)  bg_free(a, on_stack, (size_t)V);
        if (cstack)    bg_free(a, cstack, (size_t)V * sizeof(bg_dfs_frame_t));
        return BGRAPH_ERR_OOM;
    }

    memset(disc, 0, (size_t)V * sizeof(uint32_t));
    memset(low, 0, (size_t)V * sizeof(uint32_t));
    memset(on_stack, 0, (size_t)V);

    uint32_t timer    = 0;
    uint32_t scc_top  = 0;
    uint32_t num_sccs = 0;

    for (uint32_t root = 0; root < V; ++root) {
        if (disc[root] != 0) continue;

        disc[root]           = ++timer;
        low[root]            = disc[root];
        scc_stack[scc_top++] = root;
        on_stack[root]       = 1u;

        uint32_t call_top = 0;
        cstack[call_top].u        = root;
        cstack[call_top].next_arc = 0;
        call_top++;

        while (call_top > 0) {
            bg_dfs_frame_t *fr = &cstack[call_top - 1u];
            uint32_t u   = fr->u;
            uint32_t deg = bg_out_deg(g, u);

            if (fr->next_arc >= deg) {
                if (low[u] == disc[u]) {
                    for (;;) {
                        uint32_t w = scc_stack[--scc_top];
                        on_stack[w]      = 0;
                        out_component[w] = num_sccs;
                        if (w == u) break;
                    }
                    num_sccs++;
                }
                call_top--;
                if (call_top > 0) {
                    uint32_t parent_u = cstack[call_top - 1u].u;
                    if (low[u] < low[parent_u]) {
                        low[parent_u] = low[u];
                    }
                }
                continue;
            }

            uint32_t v = 0;
            double   w = 0.0;
            bg_out_arc(g, u, fr->next_arc++, &v, &w);

            if (disc[v] == 0) {
                disc[v]              = ++timer;
                low[v]               = disc[v];
                scc_stack[scc_top++] = v;
                on_stack[v]          = 1u;

                cstack[call_top].u        = v;
                cstack[call_top].next_arc = 0;
                call_top++;
            } else if (on_stack[v]) {
                if (disc[v] < low[u]) {
                    low[u] = disc[v];
                }
            }
        }
    }

    *out_num_components = num_sccs;

    bg_free(a, cstack, (size_t)V * sizeof(bg_dfs_frame_t));
    bg_free(a, on_stack, (size_t)V);
    bg_free(a, scc_stack, (size_t)V * sizeof(uint32_t));
    bg_free(a, low, (size_t)V * sizeof(uint32_t));
    bg_free(a, disc, (size_t)V * sizeof(uint32_t));
    return BGRAPH_OK;
}
