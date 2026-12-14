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
