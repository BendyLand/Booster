# `bicl` — Pure C11 Port of Boost.ICL (Interval Container Library)

A zero-dependency ISO C11 implementation of **Boost.ICL** providing discrete `int64_t` half-open `[lower, upper)` interval algebra, all three Boost.ICL interval set boundary semantics (`interval_set`, `separate_interval_set`, `split_interval_set`), and an aggregate-on-overlap `interval_map` with automatic identity absorption and equal-value segment coalescing.

## Architecture & Feature Overview

1. **Discrete `int64_t` Intervals (`bicl_interval_t`)**
   - Half-open `[lower, upper)` canonical representation with constructors for right-open `[a, b)`, closed `[a, b]`, left-open `(a, b]`, and open `(a, b)` bounds.
   - Predicates & algebra: `bicl_ival_is_empty`, `bicl_ival_equal`, `bicl_ival_contains_point`, `bicl_ival_contains`, `bicl_ival_intersects`, `bicl_ival_touches`, `bicl_ival_intersect`, `bicl_ival_hull`, and overflow-safe `bicl_ival_length`.
2. **Three Boost.ICL Interval Set Semantics ($O(\log n)$ Binary-Searched Storage)**
   - `bicl_interval_set_t` (*Joining*): Coalesces both overlapping and touching intervals (`[1, 3) + [3, 5) -> [1, 5)`).
   - `bicl_separate_interval_set_t` (*Separate*): Coalesces strictly overlapping intervals (`[1, 4) + [3, 6) -> [1, 6)`), while preserving touching interval boundaries (`[1, 3) + [3, 5)` remains `[1, 3), [3, 5)`).
   - `bicl_split_interval_set_t` (*Split*): Preserves every interval boundary by splitting overlaps into elementary non-overlapping pieces (`[1, 5) + [3, 7) -> [1, 3), [3, 5), [5, 7)`).
   - Set algebra & queries: `contains_point`, `contains_interval`, `intersects_interval`, zero-copy $O(\log n)$ `find_overlapping` slice queries, `iterative_size`, `cardinality`, `hull`, `intersect_with`, `symmetric_difference` (`flip`), `equal`, `bicl_set_element_equal`, and `bicl_set_contains_set`.
3. **Aggregate-on-Overlap Interval Map (`bicl_interval_map_t`)**
   - Maps disjoint `[lower, upper)` segments to `int64_t` values with default additive (`+=` / `-=`) aggregation, optional custom `bicl_combine_fn` callbacks, Boost.ICL `partial_absorber` / `partial_enricher` / `total_absorber` / `total_enricher` traits, automatic identity (`0`) absorption, and adjacent equal-value coalescing.
   - Operations: `add`, `subtract`, `set` (overwrite), `erase` (cut), $O(\log n)$ `query_point` and `overlap_range`, `iterative_size`, `cardinality`, `hull`, `equal`, and segment iteration.
4. **Zero-Dependency Shared Allocator ABI (`booster_alloc_t`)**
   - Plugs directly into `c/container` PMR arenas without cross-module `#include` dependencies.

## Dual Distribution

1. **Single-Header-Only**: `single_header/bicl.h` (`#define BICL_HEADER_ONLY` or `#define BICL_IMPLEMENTATION`)
2. **Single Linkable Shared Library**: `build/libbicl.so` + `include/bicl.h`

## Building & Testing

```bash
make          # Builds build/libbicl.so and generates single_header/bicl.h
make test     # Runs test suite against both libbicl.so and single_header/bicl.h
make clean    # Removes build/
```
