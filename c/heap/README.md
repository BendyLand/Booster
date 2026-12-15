# `bheap` — Pure C11 Port of Boost.Heap

A zero-dependency ISO C11 port of **Boost.Heap** providing both a node-pooled **Mutable Pairing Heap** (`pairing_heap`) with $O(1)$ melding and $O(1)$ `decrease_key`, and a cache-contiguous **Mutable D-ary Heap** (`d_ary_heap`) with configurable arity (`d >= 2`) and optional generation-checked handle tracking.

## Architecture & Feature Overview

1. **Comparator Convention (`bheap_cmp_fn`)**
   - `cmp(a, b, user_ctx) < 0` indicates `a` has higher priority than `b` (closer to `top()`), supporting min-heaps (`<`), max-heaps (`>`), and stateful `user_ctx` callbacks, plus built-in min/max comparators for `int32_t`, `int64_t`, `uint64_t`, and `double`.
2. **Mutable Pairing Heap (`bheap_pairing_t` = `boost::heap::pairing_heap`)**
   - 3-pointer Sleator-Tarjan left-child/right-sibling node representation with recycled free-list pooling over `booster_alloc_t` and 16-byte payload alignment.
   - Non-recursive (stack-overflow-proof) two-pass `pop`, $O(1)$ `top`, $O(1)$ `push` returning stable `bheap_pair_handle_t *`, $O(1)$ `merge` (melding two heaps while keeping all handles valid), $O(1)$ `decrease_key`, $O(\log n)$ amortized `increase_key`, automatic `update`, and arbitrary `erase`.
3. **Mutable D-ary Heap (`bheap_dary_t` = `boost::heap::d_ary_heap`)**
   - Contiguous array storage with configurable branching factor `arity >= 2` (e.g., `2`, `4`, `8`, `16`) and single-copy hole sifting.
   - Optional generation-counted handle slot table (`bheap_dary_handle_t`, zero overhead when `track_handles == false`) keeping handles valid across sifting and detecting stale/erased handles cleanly (`BHEAP_ERR_STALE_HANDLE`).
   - Full mutable interface: `push`, `top`, `pop`, `decrease_key`, `increase_key`, `update`, `erase`, and `reserve`.

## Dual Distribution

1. **Single-Header-Only**: `single_header/bheap.h` (`#define BHEAP_HEADER_ONLY` or `#define BHEAP_IMPLEMENTATION`)
2. **Single Linkable Shared Library**: `build/libbheap.so` + `include/bheap.h`

## Building & Testing

```bash
make          # Builds build/libbheap.so and generates single_header/bheap.h
make test     # Runs test suite against both libbheap.so and single_header/bheap.h
make clean    # Removes build/
```
