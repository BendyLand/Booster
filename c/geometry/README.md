# `bgeom` — Pure C11 Port of Boost.Geometry

A zero-dependency ISO C11 implementation of **Boost.Geometry** providing 2D computational geometry primitives, exact orientation & segment-intersection predicates, polygon algorithms, general 2D polygon boolean operations, and a dynamic balanced spatial R-tree (`boost::geometry::index::rtree`).

## Architecture & Feature Overview

1. **2D Geometric Primitives & Exact Predicates**
   - `bgeom_point_t`, `bgeom_segment_t`, `bgeom_box_t` (AABB), `bgeom_poly_t` (dynamic vertex ring), and `bgeom_multi_poly_t`.
   - Distances (`bgeom_distance_point_point`, `bgeom_distance_point_segment`, `bgeom_distance_point_box`), AABB expansion/intersection/containment/area, `bgeom_orient2d`, and exact/collinear `bgeom_segment_intersects` (`bgeom_segment_intersect_ex`).
2. **Polygon Algorithms & Convex Hull**
   - `bgeom_poly_signed_area`, `bgeom_poly_area`, `bgeom_poly_perimeter`, `bgeom_poly_centroid` (origin-shifted Green's theorem), `bgeom_poly_envelope`, `bgeom_poly_correct` (CCW winding & duplicate cleanup), `bgeom_poly_contains_point` (`BGEOM_OUTSIDE`, `BGEOM_BOUNDARY`, `BGEOM_INSIDE`), and $O(n \log n)$ Andrew's Monotone Chain `bgeom_convex_hull`.
3. **2D Polygon Boolean Operations**
   - `bgeom_convex_intersect`: Sutherland-Hodgman convex clipping.
   - `bgeom_poly_boolean`: General simple-polygon `BGEOM_BOOL_INTERSECTION`, `BGEOM_BOOL_UNION`, and `BGEOM_BOOL_DIFFERENCE` via canonical planar edge-intersection subdivision and minimal-interior face traversal (supporting multi-component outputs, shared collinear edges, and interior hole rings).
4. **Spatial R-Tree (`bgeom_rtree_t` = `index::rtree`)**
   - Dynamic balanced R-tree (`BGEOM_RTREE_MAX_ENTRIES = 8`) with Guttman quadratic node splitting, level-preserving `CondenseTree` deletion (`bgeom_rtree_remove`), AABB range queries (`bgeom_rtree_query_intersects`), and branch-and-bound min-MINDIST priority-queue KNN search (`bgeom_rtree_query_nearest`).
5. **Zero-Dependency Shared Allocator ABI (`booster_alloc_t`)**
   - Shares the standalone `booster_alloc_t` `(bytes, align, ctx)` callback struct so arena and tracking allocators plug directly into dynamic polygons, boolean results, and R-trees without sibling `#include`s.

## Dual Distribution

1. **Single-Header-Only**: `single_header/bgeom.h` (`#define BGEOM_HEADER_ONLY` or `#define BGEOM_IMPLEMENTATION`, link with `-lm`)
2. **Single Linkable Shared Library**: `build/libbgeom.so` + `include/bgeom.h`

## Building & Testing

```bash
make          # Builds build/libbgeom.so and generates single_header/bgeom.h
make test     # Runs test suite against both libbgeom.so and single_header/bgeom.h
make clean    # Removes build/
```
