# `bgraph` — Pure C11 Port of Boost.Graph (BGL)

A zero-dependency ISO C11 implementation of **Boost.Graph** pairing a mutable adjacency list (`adjacency_list`) and a frozen Compressed Sparse Row (`compressed_sparse_row_graph`) representation behind a unified zero-overhead view (`bgraph_view_t`) across traversal, connectivity, shortest-path, and minimum-spanning-tree algorithms.

## Architecture & Feature Overview

1. **Dual Graph Representations & Unified View (`bgraph_adj_t`, `bgraph_csr_t`, `bgraph_view_t`)**
   - `bgraph_adj_t`: Mutable directed or undirected adjacency list supporting dynamic `add_vertex`, `add_edge`, `remove_edge`, `clear_vertex`, and optional inline bundled vertex & edge properties.
   - `bgraph_csr_t`: Frozen cache-contiguous Compressed Sparse Row graph built in O(V + E) from raw edge arrays (`bgraph_csr_from_edges`) or frozen directly from `bgraph_adj_t` (`bgraph_csr_from_adj`).
   - `bgraph_view_t`: Zero-overhead handle (`bgraph_view_adj` / `bgraph_view_csr`) accepted by every algorithm.
2. **Non-Recursive Traversals, DAG, & Connectivity**
   - `bgraph_bfs`: Breadth-First Search with hop distances, predecessor tree, discovery ordering, and early-stop visitor hook.
   - `bgraph_dfs` / `bgraph_dfs_from`: Explicit-stack 3-color Depth-First Search (immune to stack overflow on deep chains) computing discovery/finish timestamps, parents, and preorder.
   - `bgraph_has_cycle` & `bgraph_toposort`: Cycle detection (both directed and undirected, including parallel multiedges) and DAG topological ordering.
   - `bgraph_tarjan_scc`: Explicit-stack O(V + E) Tarjan's Strongly Connected Components producing reverse-topological condensation component IDs.
3. **Shortest Paths & Minimum Spanning Trees**
   - `bgraph_dijkstra`: O((V + E) log V) Dijkstra using an O(V) indexed binary min-heap with `decrease_key`, plus `bgraph_reconstruct_path`.
   - `bgraph_bellman_ford`: Negative-weight shortest paths with early-exit relaxation and reachable negative-cycle detection.
   - `bgraph_astar`: Heuristic point-to-point A* search over an O(V) indexed min-heap.
   - `bgraph_kruskal_mst` & `bgraph_prim_mst`: Minimum Spanning Tree / Forest via Union-Find + in-place heapsort (Kruskal) and O(V) indexed min-heap (Prim).
4. **Zero-Dependency Shared Allocator ABI (`booster_alloc_t`)**
   - Shares the standalone `booster_alloc_t` `(bytes, align, ctx)` callback signature so `c/container` PMR arenas plug directly into both graph storage and algorithm `scratch_alloc` parameters without casts or sibling `#include`s.

## Dual Distribution

1. **Single-Header-Only**: `single_header/bgraph.h` (`#define BGRAPH_HEADER_ONLY` or `#define BGRAPH_IMPLEMENTATION`, link with `-lm`)
2. **Single Linkable Shared Library**: `build/libbgraph.so` + `include/bgraph.h`

## Building & Testing

```bash
make          # Builds build/libbgraph.so and generates single_header/bgraph.h
make test     # Runs test suite against both libbgraph.so and single_header/bgraph.h
make clean    # Removes build/
```
