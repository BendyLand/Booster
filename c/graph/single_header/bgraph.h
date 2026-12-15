/*
 * single_header/bgraph.h - Single-Header Pure C11 Boost.Graph Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -lm):
 *     In ONE .c file before including this header:
 *       #define BGRAPH_IMPLEMENTATION
 *       #include "bgraph.h"
 *     In all other files:
 *       #include "bgraph.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -lm):
 *       #define BGRAPH_HEADER_ONLY
 *       #include "bgraph.h"
 */
#ifdef BGRAPH_HEADER_ONLY
#  ifndef BGRAPH_STATIC
#    define BGRAPH_STATIC
#  endif
#  ifndef BGRAPH_IMPLEMENTATION
#    define BGRAPH_IMPLEMENTATION
#  endif
#endif

/*
 * bgraph.h - Pure C11 Port of Boost.Graph (BGL)
 *
 * Zero-dependency ISO C11 implementation (sharing only the common
 * `booster_alloc_t` callback struct signature so `c/container` PMR arenas
 * plug directly into `c/graph` without cross-header dependencies):
 *   1. Dual Graph Representations + Unified Zero-Overhead View (`bgraph_view_t`):
 *      - `bgraph_adj_t`: Mutable directed/undirected adjacency list with
 *        dynamic vertex/edge insertion, edge removal, and optional bundled
 *        vertex & edge properties.
 *      - `bgraph_csr_t`: Frozen cache-contiguous Compressed Sparse Row (CSR)
 *        representation built in O(V + E) from edge lists or frozen from
 *        `bgraph_adj_t`.
 *   2. Non-Recursive Traversal, DAG, & Connectivity Algorithms:
 *      - Breadth-First Search (`bgraph_bfs`) with visitor hook
 *      - Depth-First Search (`bgraph_dfs`, `bgraph_dfs_from`)
 *      - Topological Sort & Cycle Detection (`bgraph_toposort`, `bgraph_has_cycle`)
 *      - Tarjan's Strongly Connected Components (`bgraph_tarjan_scc`)
 *   3. Shortest-Path & Minimum Spanning Tree Algorithms:
 *      - Dijkstra (`bgraph_dijkstra`) with O(V) indexed min-heap `decrease_key`
 *      - Bellman-Ford (`bgraph_bellman_ford`) with negative-cycle detection
 *      - A* Heuristic Search (`bgraph_astar`)
 *      - Kruskal's MST (`bgraph_kruskal_mst`, Union-Find + heapsort)
 *      - Prim's MST (`bgraph_prim_mst`, O(V) indexed min-heap)
 */

#ifndef BGRAPH_H_INCLUDED
#define BGRAPH_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BGRAPH_API
#  if defined(BGRAPH_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BGRAPH_API static __attribute__((unused))
#    else
#      define BGRAPH_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BGRAPH_SHARED_BUILD)
#      define BGRAPH_API __declspec(dllexport)
#    elif defined(BGRAPH_SHARED)
#      define BGRAPH_API __declspec(dllimport)
#    else
#      define BGRAPH_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BGRAPH_API __attribute__((visibility("default")))
#  else
#    define BGRAPH_API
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

typedef booster_alloc_t bgraph_alloc_t;

BGRAPH_API bgraph_alloc_t *bgraph_default_alloc(void);

/* -------------------------------------------------------------------------
 * Common Graph Types & Error Codes
 * ------------------------------------------------------------------------- */
#define BGRAPH_INVALID_VERTEX UINT32_MAX
#define BGRAPH_INVALID_EDGE   UINT32_MAX

typedef enum bgraph_err {
    BGRAPH_OK = 0,
    BGRAPH_ERR_INVALID_ARG,
    BGRAPH_ERR_OOM,
    BGRAPH_ERR_OUT_OF_RANGE,
    BGRAPH_ERR_UNDIRECTED_NOT_ALLOWED,
    BGRAPH_ERR_HAS_CYCLE,
    BGRAPH_ERR_NEGATIVE_WEIGHT,
    BGRAPH_ERR_NEGATIVE_CYCLE,
    BGRAPH_ERR_UNREACHABLE,
    BGRAPH_ERR_BUFFER_TOO_SMALL
} bgraph_err_t;

BGRAPH_API const char *bgraph_err_str(bgraph_err_t err);

typedef struct bgraph_edge {
    uint32_t u;
    uint32_t v;
    double   weight;
} bgraph_edge_t;

typedef struct bgraph_out_edge {
    uint32_t target;
    uint32_t edge_id;
    double   weight;
} bgraph_out_edge_t;

/* =========================================================================
 * 1A. Mutable Adjacency List (`bgraph_adj_t` = `boost::adjacency_list`)
 * ========================================================================= */
typedef struct bgraph_adj_vlist {
    bgraph_out_edge_t *edges;
    uint32_t           deg;
    uint32_t           cap;
} bgraph_adj_vlist_t;

typedef struct bgraph_adj {
    bool                is_directed;
    uint32_t            num_vertices;
    uint32_t            vertex_cap;
    uint32_t            num_edges;     /* Logical edges added */
    uint32_t            edge_prop_cap;
    bgraph_adj_vlist_t *adj;
    size_t              vprop_size;
    uint8_t            *vprops;
    size_t              eprop_size;
    uint8_t            *eprops;
    bgraph_alloc_t     *alloc;
} bgraph_adj_t;

BGRAPH_API bool     bgraph_adj_init(
    bgraph_adj_t   *g,
    bool            is_directed,
    uint32_t        initial_vertices,
    size_t          vertex_prop_size, /* 0 if none */
    size_t          edge_prop_size,   /* 0 if none */
    bgraph_alloc_t *alloc);

BGRAPH_API void     bgraph_adj_destroy(bgraph_adj_t *g);
BGRAPH_API void     bgraph_adj_clear(bgraph_adj_t *g);

BGRAPH_API uint32_t bgraph_adj_add_vertex(bgraph_adj_t *g, const void *opt_vprop);
BGRAPH_API bool     bgraph_adj_add_edge(
    bgraph_adj_t *g,
    uint32_t      u,
    uint32_t      v,
    double        weight,
    const void   *opt_eprop,
    uint32_t     *out_edge_id);

BGRAPH_API size_t   bgraph_adj_remove_edge(bgraph_adj_t *g, uint32_t u, uint32_t v);
BGRAPH_API void     bgraph_adj_clear_vertex(bgraph_adj_t *g, uint32_t u);

BGRAPH_API uint32_t bgraph_adj_num_vertices(const bgraph_adj_t *g);
BGRAPH_API uint32_t bgraph_adj_num_edges(const bgraph_adj_t *g);
BGRAPH_API uint32_t bgraph_adj_out_degree(const bgraph_adj_t *g, uint32_t u);
BGRAPH_API bool     bgraph_adj_has_edge(const bgraph_adj_t *g, uint32_t u, uint32_t v, double *out_weight);

BGRAPH_API void       *bgraph_adj_vertex_prop(bgraph_adj_t *g, uint32_t v);
BGRAPH_API const void *bgraph_adj_vertex_prop_const(const bgraph_adj_t *g, uint32_t v);
BGRAPH_API void       *bgraph_adj_edge_prop(bgraph_adj_t *g, uint32_t edge_id);
BGRAPH_API const void *bgraph_adj_edge_prop_const(const bgraph_adj_t *g, uint32_t edge_id);

/* =========================================================================
 * 1B. Frozen Compressed Sparse Row Graph (`bgraph_csr_t`) & Unified View
 * ========================================================================= */
typedef struct bgraph_csr {
    bool            is_directed;
    uint32_t        num_vertices;
    uint32_t        num_edges;   /* Logical edge count               */
    uint32_t        nnz;         /* Total directed arc entries       */
    uint32_t       *row_offsets; /* Length `num_vertices + 1`        */
    uint32_t       *col_indices; /* Length `nnz`                     */
    double         *weights;     /* Length `nnz`                     */
    bgraph_alloc_t *alloc;
} bgraph_csr_t;

BGRAPH_API bool     bgraph_csr_from_edges(
    bgraph_csr_t        *csr,
    bool                 is_directed,
    uint32_t             num_vertices,
    const bgraph_edge_t *edges,
    size_t               num_edges,
    bgraph_alloc_t      *alloc);

BGRAPH_API bool     bgraph_csr_from_adj(
    bgraph_csr_t       *csr,
    const bgraph_adj_t *adj,
    bgraph_alloc_t     *alloc);

BGRAPH_API void     bgraph_csr_destroy(bgraph_csr_t *csr);
BGRAPH_API uint32_t bgraph_csr_out_degree(const bgraph_csr_t *csr, uint32_t u);
BGRAPH_API bool     bgraph_csr_has_edge(const bgraph_csr_t *csr, uint32_t u, uint32_t v, double *out_weight);

/* Unified Graph View accepted by all algorithms */
typedef enum bgraph_repr_kind {
    BGRAPH_REPR_ADJ = 0,
    BGRAPH_REPR_CSR = 1
} bgraph_repr_kind_t;

typedef struct bgraph_view {
    bgraph_repr_kind_t kind;
    union {
        const bgraph_adj_t *adj;
        const bgraph_csr_t *csr;
    } ptr;
} bgraph_view_t;

static inline bgraph_view_t bgraph_view_adj(const bgraph_adj_t *adj) {
    bgraph_view_t v;
    v.kind    = BGRAPH_REPR_ADJ;
    v.ptr.adj = adj;
    return v;
}

static inline bgraph_view_t bgraph_view_csr(const bgraph_csr_t *csr) {
    bgraph_view_t v;
    v.kind    = BGRAPH_REPR_CSR;
    v.ptr.csr = csr;
    return v;
}

BGRAPH_API uint32_t bgraph_view_num_vertices(bgraph_view_t g);
BGRAPH_API uint32_t bgraph_view_num_edges(bgraph_view_t g);
BGRAPH_API bool     bgraph_view_is_directed(bgraph_view_t g);

/* =========================================================================
 * 2. Traversals, Topological Sort, Cycle Detection, & Tarjan's SCC
 * ========================================================================= */
/* Optional BFS visitor callback: return `false` to stop traversal early */
typedef bool (*bgraph_visit_vertex_fn)(uint32_t v, uint32_t dist_hops, void *user_ctx);

/*
 * `bgraph_bfs`:
 *   - `out_dist_hops` (optional, len V): hop count from `source` (`UINT32_MAX` if unreachable)
 *   - `out_parent`    (optional, len V): predecessor (`BGRAPH_INVALID_VERTEX` for root/unreachable)
 *   - `out_order`     (optional, len V): visited vertices in BFS discovery order
 *   - `out_visited`   (optional):        number of vertices discovered
 */
BGRAPH_API bgraph_err_t bgraph_bfs(
    bgraph_view_t          g,
    uint32_t               source,
    uint32_t              *out_dist_hops,
    uint32_t              *out_parent,
    uint32_t              *out_order,
    uint32_t              *out_visited,
    bgraph_visit_vertex_fn visitor,
    void                  *user_ctx,
    bgraph_alloc_t        *scratch_alloc);

/*
 * Non-recursive explicit-stack Depth-First Search:
 *   - `bgraph_dfs_from`: explores vertices reachable from `source`
 *   - `bgraph_dfs`:      explores entire forest across `0 .. V-1`
 */
BGRAPH_API bgraph_err_t bgraph_dfs_from(
    bgraph_view_t   g,
    uint32_t        source,
    uint32_t       *out_parent,        /* optional, len V */
    uint32_t       *out_preorder,      /* optional, len V */
    uint32_t       *out_visited,       /* optional */
    bgraph_alloc_t *scratch_alloc);

BGRAPH_API bgraph_err_t bgraph_dfs(
    bgraph_view_t   g,
    uint32_t       *out_discover_time, /* optional, len V (1-based timer) */
    uint32_t       *out_finish_time,   /* optional, len V (1-based timer) */
    uint32_t       *out_parent,        /* optional, len V */
    uint32_t       *out_preorder,      /* optional, len V */
    bgraph_alloc_t *scratch_alloc);

/* Cycle detection (works on both directed and undirected graphs!) */
BGRAPH_API bgraph_err_t bgraph_has_cycle(
    bgraph_view_t   g,
    bool           *out_has_cycle,
    bgraph_alloc_t *scratch_alloc);

/* Topological sort on directed graphs: returns `BGRAPH_ERR_HAS_CYCLE` if cyclic */
BGRAPH_API bgraph_err_t bgraph_toposort(
    bgraph_view_t   g,
    uint32_t       *out_order, /* len V: `u` precedes `v` for all `u -> v` */
    bgraph_alloc_t *scratch_alloc);

/*
 * Non-recursive Tarjan's Strongly Connected Components (O(V + E)):
 *   Assigns `out_component[v]` in `0 .. *out_num_components - 1`
 *   (components numbered in reverse topological order of condensation DAG).
 */
BGRAPH_API bgraph_err_t bgraph_tarjan_scc(
    bgraph_view_t   g,
    uint32_t       *out_component,      /* len V */
    uint32_t       *out_num_components,
    bgraph_alloc_t *scratch_alloc);

/* =========================================================================
 * 3. Shortest Paths (Dijkstra, Bellman-Ford, A*) & MST (Kruskal, Prim)
 * ========================================================================= */
/* Reconstructs `[source, ..., target]` from `parent[]` (`out_buf == NULL` queries path length) */
BGRAPH_API bgraph_err_t bgraph_reconstruct_path(
    const uint32_t *parent,
    uint32_t        num_vertices,
    uint32_t        source,
    uint32_t        target,
    uint32_t       *out_path,
    uint32_t        path_cap,
    uint32_t       *out_path_len);

/* Dijkstra single-source shortest paths (non-negative weights, O((V + E) log V)) */
BGRAPH_API bgraph_err_t bgraph_dijkstra(
    bgraph_view_t   g,
    uint32_t        source,
    double         *out_dist,   /* len V (`INFINITY` if unreachable) */
    uint32_t       *out_parent, /* optional, len V */
    bgraph_alloc_t *scratch_alloc);

/* Bellman-Ford shortest paths (supports negative weights; returns `BGRAPH_ERR_NEGATIVE_CYCLE` if reachable neg cycle) */
BGRAPH_API bgraph_err_t bgraph_bellman_ford(
    bgraph_view_t   g,
    uint32_t        source,
    double         *out_dist,               /* len V */
    uint32_t       *out_parent,             /* optional, len V */
    uint32_t       *out_neg_cycle_vertex,   /* optional: vertex affected by neg cycle */
    bgraph_alloc_t *scratch_alloc);

/* A* heuristic point-to-point shortest path (`heuristic` may be NULL => falls back to Dijkstra to `goal`) */
typedef double (*bgraph_heuristic_fn)(uint32_t u, uint32_t goal, void *user_ctx);

BGRAPH_API bgraph_err_t bgraph_astar(
    bgraph_view_t       g,
    uint32_t            start,
    uint32_t            goal,
    bgraph_heuristic_fn heuristic,
    void               *user_ctx,
    double             *out_cost,
    uint32_t           *out_parent, /* optional, len V */
    bgraph_alloc_t     *scratch_alloc);

/*
 * Minimum Spanning Tree / Forest (Kruskal & Prim):
 *   - `out_mst_edges` (optional, capacity >= `V > 0 ? V - 1 : 0`)
 *   - `out_edge_count`: number of MST edges selected (`V - 1` when connected)
 *   - `out_total_weight`: sum of selected MST edge weights
 *   - `out_is_connected` (optional): true iff graph has <= 1 connected component
 */
BGRAPH_API bgraph_err_t bgraph_kruskal_mst(
    bgraph_view_t   g,
    bgraph_edge_t  *out_mst_edges,
    uint32_t       *out_edge_count,
    double         *out_total_weight,
    bool           *out_is_connected,
    bgraph_alloc_t *scratch_alloc);

BGRAPH_API bgraph_err_t bgraph_prim_mst(
    bgraph_view_t   g,
    bgraph_edge_t  *out_mst_edges,
    uint32_t       *out_edge_count,
    double         *out_total_weight,
    bool           *out_is_connected,
    bgraph_alloc_t *scratch_alloc);

#ifdef __cplusplus
}
#endif

#endif /* BGRAPH_H_INCLUDED */

#ifdef BGRAPH_IMPLEMENTATION
#ifndef BGRAPH_IMPLEMENTATION_INCLUDED
#define BGRAPH_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BGRAPH_AMALGAMATED 1

/* --- Begin bgraph_internal.h --- */
/*
 * bgraph_internal.h - Internal neighbor accessors & indexed min-heap for Boost.Graph C port
 */

#ifndef BGRAPH_INTERNAL_H_INCLUDED
#define BGRAPH_INTERNAL_H_INCLUDED

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef BGRAPH_INTERNAL
#  if defined(BGRAPH_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BGRAPH_INTERNAL static __attribute__((unused))
#    else
#      define BGRAPH_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BGRAPH_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BGRAPH_INTERNAL
#  endif
#endif

#define BGRAPH_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

static inline bgraph_alloc_t *bg_resolve_alloc(bgraph_alloc_t *a) {
    return a ? a : bgraph_default_alloc();
}

static inline void *bg_alloc(bgraph_alloc_t *a, size_t bytes) {
    if (bytes == 0) bytes = 1u;
    return a->alloc_fn(bytes, BGRAPH_DEFAULT_ALIGN, a->ctx);
}

static inline void bg_free(bgraph_alloc_t *a, void *ptr, size_t bytes) {
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    a->free_fn(ptr, bytes, BGRAPH_DEFAULT_ALIGN, a->ctx);
}

static inline bool bg_view_valid(bgraph_view_t g) {
    return (g.kind == BGRAPH_REPR_ADJ) ? (g.ptr.adj != NULL) : (g.ptr.csr != NULL);
}

static inline uint32_t bg_out_deg(bgraph_view_t g, uint32_t u) {
    if (g.kind == BGRAPH_REPR_ADJ) {
        return g.ptr.adj->adj[u].deg;
    }
    return g.ptr.csr->row_offsets[u + 1u] - g.ptr.csr->row_offsets[u];
}

static inline void bg_out_arc(bgraph_view_t g, uint32_t u, uint32_t idx, uint32_t *out_v, double *out_w) {
    if (g.kind == BGRAPH_REPR_ADJ) {
        const bgraph_out_edge_t *e = &g.ptr.adj->adj[u].edges[idx];
        *out_v = e->target;
        *out_w = e->weight;
    } else {
        uint32_t off = g.ptr.csr->row_offsets[u] + idx;
        *out_v = g.ptr.csr->col_indices[off];
        *out_w = g.ptr.csr->weights[off];
    }
}

/* -------------------------------------------------------------------------
 * O(V) Indexed Binary Min-Heap (supports O(log V) `push_or_decrease_key`)
 * ------------------------------------------------------------------------- */
typedef struct {
    uint32_t *heap; /* Vertex IDs in heap order (`0 .. size - 1`)           */
    uint32_t *pos;  /* `pos[v]` = heap index of `v`, or `UINT32_MAX`        */
    double   *key;  /* Priority key `key[v]`                                */
    uint32_t  cap;
    uint32_t  size;
} bg_idx_heap_t;

static inline bool bg_iheap_init(bg_idx_heap_t *h, uint32_t num_v, bgraph_alloc_t *a) {
    memset(h, 0, sizeof(*h));
    h->cap = num_v;
    if (num_v == 0) return true;
    h->heap = (uint32_t *)bg_alloc(a, (size_t)num_v * sizeof(uint32_t));
    h->pos  = (uint32_t *)bg_alloc(a, (size_t)num_v * sizeof(uint32_t));
    h->key  = (double *)bg_alloc(a, (size_t)num_v * sizeof(double));
    if (!h->heap || !h->pos || !h->key) {
        if (h->heap) bg_free(a, h->heap, (size_t)num_v * sizeof(uint32_t));
        if (h->pos)  bg_free(a, h->pos, (size_t)num_v * sizeof(uint32_t));
        if (h->key)  bg_free(a, h->key, (size_t)num_v * sizeof(double));
        memset(h, 0, sizeof(*h));
        return false;
    }
    for (uint32_t i = 0; i < num_v; ++i) {
        h->pos[i] = UINT32_MAX;
        h->key[i] = INFINITY;
    }
    return true;
}

static inline void bg_iheap_destroy(bg_idx_heap_t *h, bgraph_alloc_t *a) {
    if (h->heap) bg_free(a, h->heap, (size_t)h->cap * sizeof(uint32_t));
    if (h->pos)  bg_free(a, h->pos, (size_t)h->cap * sizeof(uint32_t));
    if (h->key)  bg_free(a, h->key, (size_t)h->cap * sizeof(double));
    memset(h, 0, sizeof(*h));
}

static inline void bg_iheap_swap(bg_idx_heap_t *h, uint32_t i, uint32_t j) {
    uint32_t vi = h->heap[i];
    uint32_t vj = h->heap[j];
    h->heap[i]  = vj;
    h->heap[j]  = vi;
    h->pos[vi]  = j;
    h->pos[vj]  = i;
}

static inline void bg_iheap_sift_up(bg_idx_heap_t *h, uint32_t idx) {
    while (idx > 0) {
        uint32_t p = (idx - 1u) / 2u;
        if (h->key[h->heap[idx]] >= h->key[h->heap[p]]) break;
        bg_iheap_swap(h, idx, p);
        idx = p;
    }
}

static inline void bg_iheap_sift_down(bg_idx_heap_t *h, uint32_t idx) {
    for (;;) {
        uint32_t l = idx * 2u + 1u;
        uint32_t r = idx * 2u + 2u;
        uint32_t best = idx;
        if (l < h->size && h->key[h->heap[l]] < h->key[h->heap[best]]) best = l;
        if (r < h->size && h->key[h->heap[r]] < h->key[h->heap[best]]) best = r;
        if (best == idx) break;
        bg_iheap_swap(h, idx, best);
        idx = best;
    }
}

static inline void bg_iheap_push_or_decrease(bg_idx_heap_t *h, uint32_t v, double new_key) {
    h->key[v] = new_key;
    if (h->pos[v] == UINT32_MAX) {
        uint32_t idx  = h->size++;
        h->heap[idx]  = v;
        h->pos[v]     = idx;
        bg_iheap_sift_up(h, idx);
    } else {
        bg_iheap_sift_up(h, h->pos[v]);
    }
}

static inline uint32_t bg_iheap_pop_min(bg_idx_heap_t *h) {
    uint32_t top = h->heap[0];
    h->pos[top]  = UINT32_MAX;
    h->size--;
    if (h->size > 0) {
        uint32_t last = h->heap[h->size];
        h->heap[0]    = last;
        h->pos[last]  = 0;
        bg_iheap_sift_down(h, 0);
    }
    return top;
}

#endif /* BGRAPH_INTERNAL_H_INCLUDED */
/* --- End bgraph_internal.h --- */

/* --- Begin bgraph_repr.c --- */
/*
 * bgraph_repr.c - Default allocator, mutable adjacency_list, and frozen CSR graph
 */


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
/* --- End bgraph_repr.c --- */

/* --- Begin bgraph_traverse.c --- */
/*
 * bgraph_traverse.c - Non-recursive BFS, DFS, cycle detection, topological
 *                     sort, and Tarjan's Strongly Connected Components
 */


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
/* --- End bgraph_traverse.c --- */

/* --- Begin bgraph_paths_mst.c --- */
/*
 * bgraph_paths_mst.c - Dijkstra, Bellman-Ford, A*, Kruskal MST, and Prim MST
 */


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
/* --- End bgraph_paths_mst.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BGRAPH_IMPLEMENTATION_INCLUDED */
#endif /* BGRAPH_IMPLEMENTATION */
