/*
 * bgraph_repr.c - Default allocator, mutable adjacency_list, and frozen CSR graph
 */

#include "bgraph_internal.h"

/* -------------------------------------------------------------------------
 * Default Allocator & Error Strings
 * ------------------------------------------------------------------------- */
static void *bg_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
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

static void bg_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) return;
    if (align <= 16u) free(ptr);
    else              free(((void **)ptr)[-1]);
}

static bgraph_alloc_t g_bgraph_default_alloc = { bg_default_alloc_fn, bg_default_free_fn, NULL };

BGRAPH_API bgraph_alloc_t *bgraph_default_alloc(void) {
    return &g_bgraph_default_alloc;
}

BGRAPH_API const char *bgraph_err_str(bgraph_err_t err) {
    switch (err) {
        case BGRAPH_OK:                         return "ok";
        case BGRAPH_ERR_INVALID_ARG:            return "invalid argument";
        case BGRAPH_ERR_OOM:                    return "out of memory";
        case BGRAPH_ERR_OUT_OF_RANGE:           return "vertex or edge index out of range";
        case BGRAPH_ERR_UNDIRECTED_NOT_ALLOWED: return "operation requires a directed graph";
        case BGRAPH_ERR_HAS_CYCLE:              return "graph contains a cycle";
        case BGRAPH_ERR_NEGATIVE_WEIGHT:        return "negative edge weight not allowed";
        case BGRAPH_ERR_NEGATIVE_CYCLE:         return "reachable negative-weight cycle detected";
        case BGRAPH_ERR_UNREACHABLE:            return "target vertex is unreachable";
        case BGRAPH_ERR_BUFFER_TOO_SMALL:       return "output buffer too small";
        default:                                return "error";
    }
}

/* =========================================================================
 * 1A. Mutable Adjacency List (`bgraph_adj_t`)
 * ========================================================================= */
static bool bg_adj_reserve_vertices(bgraph_adj_t *g, uint32_t min_cap) {
    if (min_cap <= g->vertex_cap) return true;
    uint32_t ncap = (g->vertex_cap == 0) ? 8u : g->vertex_cap;
    while (ncap < min_cap) {
        if (ncap > UINT32_MAX / 2u) { ncap = min_cap; break; }
        ncap *= 2u;
    }

    bgraph_adj_vlist_t *na = (bgraph_adj_vlist_t *)bg_alloc(
        g->alloc, (size_t)ncap * sizeof(bgraph_adj_vlist_t));
    if (!na) return false;
    memset(na, 0, (size_t)ncap * sizeof(bgraph_adj_vlist_t));

    uint8_t *nvp = NULL;
    if (g->vprop_size > 0) {
        nvp = (uint8_t *)bg_alloc(g->alloc, (size_t)ncap * g->vprop_size);
        if (!nvp) {
            bg_free(g->alloc, na, (size_t)ncap * sizeof(bgraph_adj_vlist_t));
            return false;
        }
        memset(nvp, 0, (size_t)ncap * g->vprop_size);
        if (g->num_vertices > 0 && g->vprops) {
            memcpy(nvp, g->vprops, (size_t)g->num_vertices * g->vprop_size);
        }
        if (g->vprops) {
            bg_free(g->alloc, g->vprops, (size_t)g->vertex_cap * g->vprop_size);
        }
        g->vprops = nvp;
    }

    if (g->num_vertices > 0 && g->adj) {
        memcpy(na, g->adj, (size_t)g->num_vertices * sizeof(bgraph_adj_vlist_t));
    }
    if (g->adj) {
        bg_free(g->alloc, g->adj, (size_t)g->vertex_cap * sizeof(bgraph_adj_vlist_t));
    }
    g->adj        = na;
    g->vertex_cap = ncap;
    return true;
}

BGRAPH_API bool bgraph_adj_init(
    bgraph_adj_t   *g,
    bool            is_directed,
    uint32_t        initial_vertices,
    size_t          vertex_prop_size,
    size_t          edge_prop_size,
    bgraph_alloc_t *alloc)
{
    if (!g) return false;
    memset(g, 0, sizeof(*g));
    g->is_directed = is_directed;
    g->vprop_size  = vertex_prop_size;
    g->eprop_size  = edge_prop_size;
    g->alloc       = bg_resolve_alloc(alloc);

    if (initial_vertices > 0) {
        if (!bg_adj_reserve_vertices(g, initial_vertices)) return false;
        g->num_vertices = initial_vertices;
    }
    return true;
}

BGRAPH_API void bgraph_adj_clear(bgraph_adj_t *g) {
    if (!g) return;
    for (uint32_t i = 0; i < g->num_vertices; ++i) {
        if (g->adj[i].edges) {
            bg_free(g->alloc, g->adj[i].edges, (size_t)g->adj[i].cap * sizeof(bgraph_out_edge_t));
            g->adj[i].edges = NULL;
            g->adj[i].deg   = 0;
            g->adj[i].cap   = 0;
        }
    }
    g->num_vertices = 0;
    g->num_edges    = 0;
}

BGRAPH_API void bgraph_adj_destroy(bgraph_adj_t *g) {
    if (!g) return;
    bgraph_adj_clear(g);
    if (g->adj) {
        bg_free(g->alloc, g->adj, (size_t)g->vertex_cap * sizeof(bgraph_adj_vlist_t));
    }
    if (g->vprops) {
        bg_free(g->alloc, g->vprops, (size_t)g->vertex_cap * g->vprop_size);
    }
    if (g->eprops) {
        bg_free(g->alloc, g->eprops, (size_t)g->edge_prop_cap * g->eprop_size);
    }
    memset(g, 0, sizeof(*g));
}

BGRAPH_API uint32_t bgraph_adj_add_vertex(bgraph_adj_t *g, const void *opt_vprop) {
    if (!g || g->num_vertices >= BGRAPH_INVALID_VERTEX - 1u) return BGRAPH_INVALID_VERTEX;
    if (!bg_adj_reserve_vertices(g, g->num_vertices + 1u)) return BGRAPH_INVALID_VERTEX;
    uint32_t v = g->num_vertices++;
    memset(&g->adj[v], 0, sizeof(g->adj[v]));
    if (g->vprop_size > 0) {
        uint8_t *dst = g->vprops + (size_t)v * g->vprop_size;
        if (opt_vprop) memcpy(dst, opt_vprop, g->vprop_size);
        else           memset(dst, 0, g->vprop_size);
    }
    return v;
}

static bool bg_vlist_push(bgraph_alloc_t *a, bgraph_adj_vlist_t *vl, uint32_t target, uint32_t eid, double w) {
    if (vl->deg == vl->cap) {
        uint32_t ncap = (vl->cap == 0) ? 4u : (vl->cap * 2u);
        bgraph_out_edge_t *ne = (bgraph_out_edge_t *)bg_alloc(a, (size_t)ncap * sizeof(bgraph_out_edge_t));
        if (!ne) return false;
        if (vl->deg > 0) memcpy(ne, vl->edges, (size_t)vl->deg * sizeof(bgraph_out_edge_t));
        if (vl->edges) bg_free(a, vl->edges, (size_t)vl->cap * sizeof(bgraph_out_edge_t));
        vl->edges = ne;
        vl->cap   = ncap;
    }
    vl->edges[vl->deg].target  = target;
    vl->edges[vl->deg].edge_id = eid;
    vl->edges[vl->deg].weight  = w;
    vl->deg++;
    return true;
}

BGRAPH_API bool bgraph_adj_add_edge(
    bgraph_adj_t *g,
    uint32_t      u,
    uint32_t      v,
    double        weight,
    const void   *opt_eprop,
    uint32_t     *out_edge_id)
{
    if (out_edge_id) *out_edge_id = BGRAPH_INVALID_EDGE;
    if (!g || u >= g->num_vertices || v >= g->num_vertices) return false;
    if (g->num_edges >= BGRAPH_INVALID_EDGE - 1u) return false;

    uint32_t eid = g->num_edges;
    if (g->eprop_size > 0) {
        if (eid >= g->edge_prop_cap) {
            uint32_t ncap = (g->edge_prop_cap == 0) ? 16u : (g->edge_prop_cap * 2u);
            uint8_t *nep = (uint8_t *)bg_alloc(g->alloc, (size_t)ncap * g->eprop_size);
            if (!nep) return false;
            memset(nep, 0, (size_t)ncap * g->eprop_size);
            if (eid > 0 && g->eprops) {
                memcpy(nep, g->eprops, (size_t)eid * g->eprop_size);
                bg_free(g->alloc, g->eprops, (size_t)g->edge_prop_cap * g->eprop_size);
            }
            g->eprops        = nep;
            g->edge_prop_cap = ncap;
        }
        uint8_t *dst = g->eprops + (size_t)eid * g->eprop_size;
        if (opt_eprop) memcpy(dst, opt_eprop, g->eprop_size);
        else           memset(dst, 0, g->eprop_size);
    }

    if (!bg_vlist_push(g->alloc, &g->adj[u], v, eid, weight)) return false;
    if (!g->is_directed && u != v) {
        if (!bg_vlist_push(g->alloc, &g->adj[v], u, eid, weight)) {
            g->adj[u].deg--;
            return false;
        }
    }

    g->num_edges++;
    if (out_edge_id) *out_edge_id = eid;
    return true;
}

static size_t bg_vlist_remove_target(bgraph_adj_vlist_t *vl, uint32_t target) {
    size_t removed = 0;
    uint32_t w = 0;
    for (uint32_t r = 0; r < vl->deg; ++r) {
        if (vl->edges[r].target == target) {
            removed++;
        } else {
            vl->edges[w++] = vl->edges[r];
        }
    }
    vl->deg = w;
    return removed;
}

BGRAPH_API size_t bgraph_adj_remove_edge(bgraph_adj_t *g, uint32_t u, uint32_t v) {
    if (!g || u >= g->num_vertices || v >= g->num_vertices) return 0;
    size_t rem = bg_vlist_remove_target(&g->adj[u], v);
    if (!g->is_directed && u != v) {
        (void)bg_vlist_remove_target(&g->adj[v], u);
    }
    if (rem <= g->num_edges) g->num_edges -= (uint32_t)rem;
    return rem;
}

BGRAPH_API void bgraph_adj_clear_vertex(bgraph_adj_t *g, uint32_t u) {
    if (!g || u >= g->num_vertices) return;
    uint32_t removed = g->adj[u].deg;
    g->adj[u].deg = 0;
    for (uint32_t i = 0; i < g->num_vertices; ++i) {
        if (i == u) continue;
        size_t r = bg_vlist_remove_target(&g->adj[i], u);
        if (g->is_directed) removed += (uint32_t)r;
    }
    if (removed <= g->num_edges) g->num_edges -= removed;
    else                         g->num_edges = 0;
}

BGRAPH_API uint32_t bgraph_adj_num_vertices(const bgraph_adj_t *g) { return g ? g->num_vertices : 0; }
BGRAPH_API uint32_t bgraph_adj_num_edges(const bgraph_adj_t *g)    { return g ? g->num_edges : 0; }

BGRAPH_API uint32_t bgraph_adj_out_degree(const bgraph_adj_t *g, uint32_t u) {
    return (g && u < g->num_vertices) ? g->adj[u].deg : 0;
}

BGRAPH_API bool bgraph_adj_has_edge(const bgraph_adj_t *g, uint32_t u, uint32_t v, double *out_weight) {
    if (!g || u >= g->num_vertices || v >= g->num_vertices) return false;
    const bgraph_adj_vlist_t *vl = &g->adj[u];
    for (uint32_t i = 0; i < vl->deg; ++i) {
        if (vl->edges[i].target == v) {
            if (out_weight) *out_weight = vl->edges[i].weight;
            return true;
        }
    }
    return false;
}

BGRAPH_API void *bgraph_adj_vertex_prop(bgraph_adj_t *g, uint32_t v) {
    if (!g || g->vprop_size == 0 || v >= g->num_vertices) return NULL;
    return g->vprops + (size_t)v * g->vprop_size;
}

BGRAPH_API const void *bgraph_adj_vertex_prop_const(const bgraph_adj_t *g, uint32_t v) {
    if (!g || g->vprop_size == 0 || v >= g->num_vertices) return NULL;
    return g->vprops + (size_t)v * g->vprop_size;
}

BGRAPH_API void *bgraph_adj_edge_prop(bgraph_adj_t *g, uint32_t edge_id) {
    if (!g || g->eprop_size == 0 || edge_id >= g->edge_prop_cap) return NULL;
    return g->eprops + (size_t)edge_id * g->eprop_size;
}

BGRAPH_API const void *bgraph_adj_edge_prop_const(const bgraph_adj_t *g, uint32_t edge_id) {
    if (!g || g->eprop_size == 0 || edge_id >= g->edge_prop_cap) return NULL;
    return g->eprops + (size_t)edge_id * g->eprop_size;
}

/* =========================================================================
 * 1B. Frozen Compressed Sparse Row Graph (`bgraph_csr_t`) & View Queries
 * ========================================================================= */
BGRAPH_API bool bgraph_csr_from_edges(
    bgraph_csr_t        *csr,
    bool                 is_directed,
    uint32_t             num_vertices,
    const bgraph_edge_t *edges,
    size_t               num_edges,
    bgraph_alloc_t      *alloc)
{
    if (!csr || (num_edges > 0 && !edges)) return false;
    memset(csr, 0, sizeof(*csr));
    bgraph_alloc_t *a = bg_resolve_alloc(alloc);

    size_t nnz = 0;
    for (size_t i = 0; i < num_edges; ++i) {
        if (edges[i].u >= num_vertices || edges[i].v >= num_vertices) return false;
        nnz += (!is_directed && edges[i].u != edges[i].v) ? 2u : 1u;
    }
    if (nnz >= (size_t)UINT32_MAX) return false;

    uint32_t *row_off = (uint32_t *)bg_alloc(a, ((size_t)num_vertices + 1u) * sizeof(uint32_t));
    if (!row_off) return false;
    memset(row_off, 0, ((size_t)num_vertices + 1u) * sizeof(uint32_t));

    uint32_t *cols = NULL;
    double   *wgts = NULL;
    if (nnz > 0) {
        cols = (uint32_t *)bg_alloc(a, nnz * sizeof(uint32_t));
        wgts = (double *)bg_alloc(a, nnz * sizeof(double));
        if (!cols || !wgts) {
            bg_free(a, row_off, ((size_t)num_vertices + 1u) * sizeof(uint32_t));
            if (cols) bg_free(a, cols, nnz * sizeof(uint32_t));
            if (wgts) bg_free(a, wgts, nnz * sizeof(double));
            return false;
        }
    }

    /* Pass 1: count degrees */
    for (size_t i = 0; i < num_edges; ++i) {
        row_off[edges[i].u + 1u]++;
        if (!is_directed && edges[i].u != edges[i].v) {
            row_off[edges[i].v + 1u]++;
        }
    }
    /* Prefix sum */
    for (uint32_t v = 0; v < num_vertices; ++v) {
        row_off[v + 1u] += row_off[v];
    }

    /* Pass 2: scatter arcs using temporary write cursors */
    if (nnz > 0 && num_vertices > 0) {
        uint32_t *cursor = (uint32_t *)bg_alloc(a, (size_t)num_vertices * sizeof(uint32_t));
        if (!cursor) {
            bg_free(a, row_off, ((size_t)num_vertices + 1u) * sizeof(uint32_t));
            bg_free(a, cols, nnz * sizeof(uint32_t));
            bg_free(a, wgts, nnz * sizeof(double));
            return false;
        }
        memcpy(cursor, row_off, (size_t)num_vertices * sizeof(uint32_t));

        for (size_t i = 0; i < num_edges; ++i) {
            uint32_t u = edges[i].u;
            uint32_t v = edges[i].v;
            uint32_t p = cursor[u]++;
            cols[p] = v;
            wgts[p] = edges[i].weight;

            if (!is_directed && u != v) {
                uint32_t q = cursor[v]++;
                cols[q] = u;
                wgts[q] = edges[i].weight;
            }
        }
        bg_free(a, cursor, (size_t)num_vertices * sizeof(uint32_t));
    }

    csr->is_directed  = is_directed;
    csr->num_vertices = num_vertices;
    csr->num_edges    = (uint32_t)num_edges;
    csr->nnz          = (uint32_t)nnz;
    csr->row_offsets  = row_off;
    csr->col_indices  = cols;
    csr->weights      = wgts;
    csr->alloc        = a;
    return true;
}

BGRAPH_API bool bgraph_csr_from_adj(
    bgraph_csr_t       *csr,
    const bgraph_adj_t *adj,
    bgraph_alloc_t     *alloc)
{
    if (!csr || !adj) return false;
    memset(csr, 0, sizeof(*csr));
    bgraph_alloc_t *a = bg_resolve_alloc(alloc ? alloc : adj->alloc);

    uint32_t V = adj->num_vertices;
    size_t nnz = 0;
    for (uint32_t u = 0; u < V; ++u) {
        nnz += adj->adj[u].deg;
    }

    uint32_t *row_off = (uint32_t *)bg_alloc(a, ((size_t)V + 1u) * sizeof(uint32_t));
    if (!row_off) return false;

    uint32_t *cols = NULL;
    double   *wgts = NULL;
    if (nnz > 0) {
        cols = (uint32_t *)bg_alloc(a, nnz * sizeof(uint32_t));
        wgts = (double *)bg_alloc(a, nnz * sizeof(double));
        if (!cols || !wgts) {
            bg_free(a, row_off, ((size_t)V + 1u) * sizeof(uint32_t));
            if (cols) bg_free(a, cols, nnz * sizeof(uint32_t));
            if (wgts) bg_free(a, wgts, nnz * sizeof(double));
            return false;
        }
    }

    uint32_t cursor = 0;
    for (uint32_t u = 0; u < V; ++u) {
        row_off[u] = cursor;
        const bgraph_adj_vlist_t *vl = &adj->adj[u];
        for (uint32_t i = 0; i < vl->deg; ++i) {
            cols[cursor] = vl->edges[i].target;
            wgts[cursor] = vl->edges[i].weight;
            cursor++;
        }
    }
    row_off[V] = cursor;

    csr->is_directed  = adj->is_directed;
    csr->num_vertices = V;
    csr->num_edges    = adj->num_edges;
    csr->nnz          = (uint32_t)nnz;
    csr->row_offsets  = row_off;
    csr->col_indices  = cols;
    csr->weights      = wgts;
    csr->alloc        = a;
    return true;
}

BGRAPH_API void bgraph_csr_destroy(bgraph_csr_t *csr) {
    if (!csr) return;
    if (csr->row_offsets) {
        bg_free(csr->alloc, csr->row_offsets, ((size_t)csr->num_vertices + 1u) * sizeof(uint32_t));
    }
    if (csr->col_indices && csr->nnz > 0) {
        bg_free(csr->alloc, csr->col_indices, (size_t)csr->nnz * sizeof(uint32_t));
    }
    if (csr->weights && csr->nnz > 0) {
        bg_free(csr->alloc, csr->weights, (size_t)csr->nnz * sizeof(double));
    }
    memset(csr, 0, sizeof(*csr));
}

BGRAPH_API uint32_t bgraph_csr_out_degree(const bgraph_csr_t *csr, uint32_t u) {
    if (!csr || u >= csr->num_vertices) return 0;
    return csr->row_offsets[u + 1u] - csr->row_offsets[u];
}

BGRAPH_API bool bgraph_csr_has_edge(const bgraph_csr_t *csr, uint32_t u, uint32_t v, double *out_weight) {
    if (!csr || u >= csr->num_vertices || v >= csr->num_vertices) return false;
    for (uint32_t i = csr->row_offsets[u]; i < csr->row_offsets[u + 1u]; ++i) {
        if (csr->col_indices[i] == v) {
            if (out_weight) *out_weight = csr->weights[i];
            return true;
        }
    }
    return false;
}

BGRAPH_API uint32_t bgraph_view_num_vertices(bgraph_view_t g) {
    if (!bg_view_valid(g)) return 0;
    return (g.kind == BGRAPH_REPR_ADJ) ? g.ptr.adj->num_vertices : g.ptr.csr->num_vertices;
}

BGRAPH_API uint32_t bgraph_view_num_edges(bgraph_view_t g) {
    if (!bg_view_valid(g)) return 0;
    return (g.kind == BGRAPH_REPR_ADJ) ? g.ptr.adj->num_edges : g.ptr.csr->num_edges;
}

BGRAPH_API bool bgraph_view_is_directed(bgraph_view_t g) {
    if (!bg_view_valid(g)) return false;
    return (g.kind == BGRAPH_REPR_ADJ) ? g.ptr.adj->is_directed : g.ptr.csr->is_directed;
}
