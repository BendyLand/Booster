#ifdef USE_SINGLE_HEADER
#  define BGRAPH_HEADER_ONLY
#  include "bgraph.h"
#else
#  include "bgraph.h"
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

/* -------------------------------------------------------------------------
 * Tracking Allocator (`booster_alloc_t` / `bgraph_alloc_t`)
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
 * 1. Mutable Adjacency List Properties, Mutation, & CSR Freezing
 * ------------------------------------------------------------------------- */
typedef struct { char label[32]; } vprop_t;
typedef struct { int  bandwidth; } eprop_t;

static bool bfs_stop_at_depth1(uint32_t v, uint32_t dist_hops, void *ctx) {
    (void)v;
    (*(int *)ctx)++;
    return dist_hops < 1u;
}

static void test_representations_bfs_and_dfs(void) {
    track_ctx_t tctx = { 0, 0 };
    bgraph_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    bgraph_adj_t adj;
    CHECK(bgraph_adj_init(&adj, true, 0, sizeof(vprop_t), sizeof(eprop_t), &talloc));

    for (int i = 0; i < 6; ++i) {
        vprop_t vp;
        (void)snprintf(vp.label, sizeof(vp.label), "node_%d", i);
        CHECK(bgraph_adj_add_vertex(&adj, &vp) == (uint32_t)i);
    }
    const vprop_t *vp3 = (const vprop_t *)bgraph_adj_vertex_prop_const(&adj, 3u);
    CHECK(vp3 != NULL && strcmp(vp3->label, "node_3") == 0);

    eprop_t ep100 = { 100 };
    uint32_t e01 = 0;
    CHECK(bgraph_adj_add_edge(&adj, 0, 1, 1.0, &ep100, &e01));
    CHECK(bgraph_adj_add_edge(&adj, 0, 2, 1.0, NULL, NULL));
    CHECK(bgraph_adj_add_edge(&adj, 1, 3, 1.0, NULL, NULL));
    CHECK(bgraph_adj_add_edge(&adj, 2, 3, 1.0, NULL, NULL));
    CHECK(bgraph_adj_add_edge(&adj, 3, 4, 1.0, NULL, NULL));
    /* Vertex 5 left unreachable from 0; add & remove temporary edge 4->5 */
    CHECK(bgraph_adj_add_edge(&adj, 4, 5, 9.0, NULL, NULL));
    CHECK(bgraph_adj_has_edge(&adj, 4, 5, NULL));
    CHECK(bgraph_adj_remove_edge(&adj, 4, 5) == 1u);
    CHECK(!bgraph_adj_has_edge(&adj, 4, 5, NULL));

    const eprop_t *got_ep = (const eprop_t *)bgraph_adj_edge_prop_const(&adj, e01);
    CHECK(got_ep != NULL && got_ep->bandwidth == 100);

    /* Freeze into CSR and run BFS + DFS on BOTH views */
    bgraph_csr_t csr;
    CHECK(bgraph_csr_from_adj(&csr, &adj, &talloc));
    CHECK(bgraph_csr_out_degree(&csr, 0) == 2u);
    CHECK(bgraph_csr_has_edge(&csr, 0, 1, NULL));

    bgraph_view_t views[2] = { bgraph_view_adj(&adj), bgraph_view_csr(&csr) };
    for (int vi = 0; vi < 2; ++vi) {
        uint32_t dist[6], par[6], order[6], visited = 0;
        CHECK(bgraph_bfs(views[vi], 0, dist, par, order, &visited, NULL, NULL, &talloc) == BGRAPH_OK);
        CHECK(visited == 5u);
        CHECK(dist[0] == 0u && dist[1] == 1u && dist[2] == 1u && dist[3] == 2u && dist[4] == 3u);
        CHECK(dist[5] == UINT32_MAX && par[5] == BGRAPH_INVALID_VERTEX);

        int cb_calls = 0;
        CHECK(bgraph_bfs(views[vi], 0, NULL, NULL, NULL, NULL, bfs_stop_at_depth1, &cb_calls, &talloc) == BGRAPH_OK);
        CHECK(cb_calls == 2); /* Visits 0 (dist 0), then first neighbor at dist 1 returns false */

        uint32_t disc[6], fin[6], dpar[6], pre[6];
        CHECK(bgraph_dfs(views[vi], disc, fin, dpar, pre, &talloc) == BGRAPH_OK);
        /* DFS parenthesis invariant: for every tree child `v` of `p`, disc[p] < disc[v] < fin[v] < fin[p] */
        for (uint32_t v = 0; v < 6; ++v) {
            CHECK(disc[v] > 0 && fin[v] > disc[v]);
            if (dpar[v] != BGRAPH_INVALID_VERTEX) {
                uint32_t p = dpar[v];
                CHECK(disc[p] < disc[v] && fin[v] < fin[p]);
            }
        }
    }

    bgraph_csr_destroy(&csr);
    bgraph_adj_destroy(&adj);
    CHECK(tctx.active_blocks == 0 && tctx.active_bytes == 0);
}

/* -------------------------------------------------------------------------
 * 2. Topological Sort, Cycle Detection, & Non-Recursive Tarjan's SCC
 * ------------------------------------------------------------------------- */
static void test_toposort_cycles_and_tarjan_scc(void) {
    /* A. DAG Topological Sort + Cycle Detection */
    const bgraph_edge_t dag_edges[] = {
        { 5, 2, 1.0 }, { 5, 0, 1.0 }, { 4, 0, 1.0 },
        { 4, 1, 1.0 }, { 2, 3, 1.0 }, { 3, 1, 1.0 }
    };
    bgraph_csr_t dag_csr;
    CHECK(bgraph_csr_from_edges(&dag_csr, true, 6u, dag_edges, 6u, NULL));

    bool cyc = true;
    CHECK(bgraph_has_cycle(bgraph_view_csr(&dag_csr), &cyc, NULL) == BGRAPH_OK && !cyc);

    uint32_t topo[6], pos[6];
    CHECK(bgraph_toposort(bgraph_view_csr(&dag_csr), topo, NULL) == BGRAPH_OK);
    for (uint32_t i = 0; i < 6u; ++i) pos[topo[i]] = i;
    for (size_t e = 0; e < 6u; ++e) {
        CHECK(pos[dag_edges[e].u] < pos[dag_edges[e].v]);
    }
    bgraph_csr_destroy(&dag_csr);

    /* Add back-edge 1 -> 5 creating cycle 5 -> 2 -> 3 -> 1 -> 5 */
    bgraph_adj_t cyc_adj;
    CHECK(bgraph_adj_init(&cyc_adj, true, 6u, 0, 0, NULL));
    for (size_t e = 0; e < 6u; ++e) {
        CHECK(bgraph_adj_add_edge(&cyc_adj, dag_edges[e].u, dag_edges[e].v, 1.0, NULL, NULL));
    }
    CHECK(bgraph_adj_add_edge(&cyc_adj, 1, 5, 1.0, NULL, NULL));
    CHECK(bgraph_has_cycle(bgraph_view_adj(&cyc_adj), &cyc, NULL) == BGRAPH_OK && cyc);
    CHECK(bgraph_toposort(bgraph_view_adj(&cyc_adj), topo, NULL) == BGRAPH_ERR_HAS_CYCLE);
    bgraph_adj_destroy(&cyc_adj);

    /* Undirected tree (no cycle) vs undirected triangle (has cycle) */
    bgraph_adj_t utree;
    CHECK(bgraph_adj_init(&utree, false, 4u, 0, 0, NULL));
    CHECK(bgraph_adj_add_edge(&utree, 0, 1, 1.0, NULL, NULL));
    CHECK(bgraph_adj_add_edge(&utree, 1, 2, 1.0, NULL, NULL));
    CHECK(bgraph_adj_add_edge(&utree, 1, 3, 1.0, NULL, NULL));
    CHECK(bgraph_has_cycle(bgraph_view_adj(&utree), &cyc, NULL) == BGRAPH_OK && !cyc);
    CHECK(bgraph_adj_add_edge(&utree, 2, 3, 1.0, NULL, NULL)); /* Closes triangle 1-2-3 */
    CHECK(bgraph_has_cycle(bgraph_view_adj(&utree), &cyc, NULL) == BGRAPH_OK && cyc);
    bgraph_adj_destroy(&utree);

    /* B. Tarjan's Strongly Connected Components on 8-vertex 4-SCC condensation graph:
     *    SCC A = {0, 1, 2} (0->1->2->0), SCC B = {3, 4} (3<->4),
     *    SCC C = {5, 6} (5<->6), SCC D = {7} (sink),
     *    with cross edges A->B (2->3), A->C (1->5), B->D (4->7), C->D (6->7) */
    const bgraph_edge_t scc_edges[] = {
        { 0, 1, 1 }, { 1, 2, 1 }, { 2, 0, 1 },
        { 3, 4, 1 }, { 4, 3, 1 },
        { 5, 6, 1 }, { 6, 5, 1 },
        { 2, 3, 1 }, { 1, 5, 1 }, { 4, 7, 1 }, { 6, 7, 1 }
    };
    bgraph_csr_t scc_csr;
    CHECK(bgraph_csr_from_edges(&scc_csr, true, 8u, scc_edges, sizeof(scc_edges) / sizeof(scc_edges[0]), NULL));

    uint32_t comp[8], num_sccs = 0;
    CHECK(bgraph_tarjan_scc(bgraph_view_csr(&scc_csr), comp, &num_sccs, NULL) == BGRAPH_OK);
    CHECK(num_sccs == 4u);
    CHECK(comp[0] == comp[1] && comp[1] == comp[2]);
    CHECK(comp[3] == comp[4] && comp[3] != comp[0]);
    CHECK(comp[5] == comp[6] && comp[5] != comp[0] && comp[5] != comp[3]);
    CHECK(comp[7] != comp[0] && comp[7] != comp[3] && comp[7] != comp[5]);
    /* Tarjan reverse-topological property: sink {7} gets SCC 0, source {0,1,2} gets SCC 3! */
    CHECK(comp[7] == 0u && comp[0] == 3u);
    bgraph_csr_destroy(&scc_csr);

    /* Deep 4,000-vertex chain: proves explicit-stack DFS & Tarjan SCC never stack-overflow */
    enum { CHAIN_V = 4000 };
    bgraph_adj_t chain;
    CHECK(bgraph_adj_init(&chain, true, CHAIN_V, 0, 0, NULL));
    for (uint32_t i = 0; i + 1u < CHAIN_V; ++i) {
        CHECK(bgraph_adj_add_edge(&chain, i, i + 1u, 1.0, NULL, NULL));
    }
    uint32_t *chain_comp = (uint32_t *)malloc(CHAIN_V * sizeof(uint32_t));
    CHECK(chain_comp != NULL);
    uint32_t chain_sccs = 0;
    CHECK(bgraph_tarjan_scc(bgraph_view_adj(&chain), chain_comp, &chain_sccs, NULL) == BGRAPH_OK);
    CHECK(chain_sccs == CHAIN_V);
    free(chain_comp);
    bgraph_adj_destroy(&chain);
}

/* -------------------------------------------------------------------------
 * 3. Shortest Paths (Dijkstra, Bellman-Ford, A*) & MST (Kruskal vs Prim)
 * ------------------------------------------------------------------------- */
static double grid_manhattan_h(uint32_t u, uint32_t goal, void *ctx) {
    uint32_t cols = *(const uint32_t *)ctx;
    int ux = (int)(u % cols), uy = (int)(u / cols);
    int gx = (int)(goal % cols), gy = (int)(goal / cols);
    return (double)(abs(ux - gx) + abs(uy - gy));
}

static void test_shortest_paths_and_mst(void) {
    /* A. Dijkstra & Bellman-Ford on non-negative weighted graph */
    const bgraph_edge_t sp_edges[] = {
        { 0, 1, 10.0 }, { 0, 2, 3.0 },  { 1, 2, 1.0 }, { 1, 3, 2.0 },
        { 2, 1, 4.0 },  { 2, 3, 8.0 },  { 2, 4, 2.0 }, { 3, 4, 7.0 }, { 4, 3, 9.0 }
    };
    bgraph_csr_t sp_csr;
    CHECK(bgraph_csr_from_edges(&sp_csr, true, 5u, sp_edges, sizeof(sp_edges) / sizeof(sp_edges[0]), NULL));

    double d_dij[5], d_bf[5];
    uint32_t p_dij[5];
    CHECK(bgraph_dijkstra(bgraph_view_csr(&sp_csr), 0, d_dij, p_dij, NULL) == BGRAPH_OK);
    CHECK(bgraph_bellman_ford(bgraph_view_csr(&sp_csr), 0, d_bf, NULL, NULL, NULL) == BGRAPH_OK);

    /* Shortest from 0: 0=0, 2=3, 4=5 (0->2->4), 1=7 (0->2->1), 3=9 (0->2->1->3) */
    const double exp_d[5] = { 0.0, 7.0, 3.0, 9.0, 5.0 };
    for (int i = 0; i < 5; ++i) {
        CHECK(fabs(d_dij[i] - exp_d[i]) < 1e-12);
        CHECK(fabs(d_bf[i] - exp_d[i]) < 1e-12);
    }

    uint32_t path[8], plen = 0;
    CHECK(bgraph_reconstruct_path(p_dij, 5u, 0, 3, path, 8u, &plen) == BGRAPH_OK);
    CHECK(plen == 4u && path[0] == 0 && path[1] == 2 && path[2] == 1 && path[3] == 3);
    bgraph_csr_destroy(&sp_csr);

    /* B. Bellman-Ford negative edge weights & negative-cycle detection */
    bgraph_adj_t neg_g;
    CHECK(bgraph_adj_init(&neg_g, true, 4u, 0, 0, NULL));
    CHECK(bgraph_adj_add_edge(&neg_g, 0, 1, 5.0, NULL, NULL));
    CHECK(bgraph_adj_add_edge(&neg_g, 0, 2, 4.0, NULL, NULL));
    CHECK(bgraph_adj_add_edge(&neg_g, 1, 3, 3.0, NULL, NULL));
    CHECK(bgraph_adj_add_edge(&neg_g, 2, 1, -6.0, NULL, NULL)); /* 0->2->1 = -2, 0->2->1->3 = 1 */

    double nd[4];
    CHECK(bgraph_dijkstra(bgraph_view_adj(&neg_g), 0, nd, NULL, NULL) == BGRAPH_ERR_NEGATIVE_WEIGHT);
    CHECK(bgraph_bellman_ford(bgraph_view_adj(&neg_g), 0, nd, NULL, NULL, NULL) == BGRAPH_OK);
    CHECK(fabs(nd[1] - (-2.0)) < 1e-12 && fabs(nd[3] - 1.0) < 1e-12);

    /* Close negative cycle 3 -> 2 of weight 2 (`2 -> 1 (-6) -> 3 (+3) -> 2 (+2) = -1`) */
    CHECK(bgraph_adj_add_edge(&neg_g, 3, 2, 2.0, NULL, NULL));
    uint32_t cyc_v = BGRAPH_INVALID_VERTEX;
    CHECK(bgraph_bellman_ford(bgraph_view_adj(&neg_g), 0, nd, NULL, &cyc_v, NULL) == BGRAPH_ERR_NEGATIVE_CYCLE);
    CHECK(cyc_v != BGRAPH_INVALID_VERTEX);
    bgraph_adj_destroy(&neg_g);

    /* C. A* Heuristic Search on 8x8 Grid with vertical wall */
    uint32_t cols = 8u;
    bgraph_adj_t grid;
    CHECK(bgraph_adj_init(&grid, false, 64u, 0, 0, NULL));
    for (uint32_t y = 0; y < 8u; ++y) {
        for (uint32_t x = 0; x < 8u; ++x) {
            /* Wall blocking column x==3 for rows y==0..5 */
            if (x == 3u && y <= 5u) continue;
            uint32_t u = y * 8u + x;
            if (x + 1u < 8u && !(x + 1u == 3u && y <= 5u)) {
                CHECK(bgraph_adj_add_edge(&grid, u, u + 1u, 1.0, NULL, NULL));
            }
            if (y + 1u < 8u && !(x == 3u && y + 1u <= 5u)) {
                CHECK(bgraph_adj_add_edge(&grid, u, u + 8u, 1.0, NULL, NULL));
            }
        }
    }
    double astar_cost = 0.0, grid_dij[64];
    uint32_t astar_par[64];
    CHECK(bgraph_astar(bgraph_view_adj(&grid), 0u, 7u, grid_manhattan_h, &cols, &astar_cost, astar_par, NULL) == BGRAPH_OK);
    CHECK(bgraph_dijkstra(bgraph_view_adj(&grid), 0u, grid_dij, NULL, NULL) == BGRAPH_OK);
    /* Detour down to y=6 (+6), across 0..7 (+7), back up to y=0 (+6) = 19 steps! */
    CHECK(fabs(astar_cost - 19.0) < 1e-12 && fabs(astar_cost - grid_dij[7]) < 1e-12);
    bgraph_adj_destroy(&grid);

    /* D. Kruskal MST & Prim MST on CLRS 9-vertex undirected weighted graph (MST weight == 37) */
    const bgraph_edge_t clrs_edges[] = {
        { 0, 1, 4 },  { 0, 7, 8 },  { 1, 2, 8 },  { 1, 7, 11 },
        { 2, 3, 7 },  { 2, 8, 2 },  { 2, 5, 4 },  { 3, 4, 9 },
        { 3, 5, 14 }, { 4, 5, 10 }, { 5, 6, 2 },  { 6, 7, 1 },
        { 6, 8, 6 },  { 7, 8, 7 }
    };
    bgraph_adj_t mst_adj;
    CHECK(bgraph_adj_init(&mst_adj, false, 9u, 0, 0, NULL));
    for (size_t i = 0; i < sizeof(clrs_edges) / sizeof(clrs_edges[0]); ++i) {
        CHECK(bgraph_adj_add_edge(&mst_adj, clrs_edges[i].u, clrs_edges[i].v, clrs_edges[i].weight, NULL, NULL));
    }
    bgraph_csr_t mst_csr;
    CHECK(bgraph_csr_from_adj(&mst_csr, &mst_adj, NULL));

    bgraph_view_t mviews[2] = { bgraph_view_adj(&mst_adj), bgraph_view_csr(&mst_csr) };
    for (int i = 0; i < 2; ++i) {
        bgraph_edge_t k_edges[8], p_edges[8];
        uint32_t k_cnt = 0, p_cnt = 0;
        double k_w = 0.0, p_w = 0.0;
        bool k_conn = false, p_conn = false;

        CHECK(bgraph_kruskal_mst(mviews[i], k_edges, &k_cnt, &k_w, &k_conn, NULL) == BGRAPH_OK);
        CHECK(bgraph_prim_mst(mviews[i], p_edges, &p_cnt, &p_w, &p_conn, NULL) == BGRAPH_OK);

        CHECK(k_conn && p_conn);
        CHECK(k_cnt == 8u && p_cnt == 8u);
        CHECK(fabs(k_w - 37.0) < 1e-12 && fabs(p_w - 37.0) < 1e-12);
    }

    bgraph_csr_destroy(&mst_csr);
    bgraph_adj_destroy(&mst_adj);
}

int main(void) {
    test_representations_bfs_and_dfs();
    test_toposort_cycles_and_tarjan_scc();
    test_shortest_paths_and_mst();

    if (g_fails != 0) {
        fprintf(stderr, "FAILED: %d / %d assertions failed.\n", g_fails, g_checks);
        return 1;
    }
    printf("All %d assertions in test_bgraph passed!\n", g_checks);
    return 0;
}
