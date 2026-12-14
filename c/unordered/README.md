# `bunord` — Pure C11 Port of Boost.Unordered + Boost.Container_Hash

A zero-dependency ISO C11 implementation of modern **Boost.Unordered** (Boost 1.81+ open-addressing flat/node tables & Boost 1.83+ concurrent flat tables) and **Boost.Container_Hash**.

## Architecture & Feature Overview

1. **`Boost.Container_Hash` (`bunord_hash_*`)**
   - Unaligned-safe 64-bit byte mixer (`bunord_hash_bytes`), modern 64-bit avalanche `bunord_hash_combine`, `bunord_hash_range`, scalar/pointer/C-string hashes (`bunord_hash_u64`, `i64`, `u32`, `i32`, `f64` with `-0.0 == +0.0` canonicalization, `ptr`, `cstr`), and ready-made table callback adapters (`bunord_cb_hash_cstr`, `bunord_cb_eq_cstr`, `bunord_cb_hash_i32`, `i64`, `u64`).
2. **16-Way Open-Addressing `unordered_flat_map` & `unordered_flat_set` (`bunord_flat_map_t`)**
   - 16-byte aligned metadata control groups storing 7-bit `h2` hash tags (`0x00..0x7F`), `EMPTY` (`0x80`), and `DELETED` (`0xFE`) sentinels.
   - Hardware-accelerated SSE2 16-way parallel group probing (`_mm_cmpeq_epi8` + `_mm_movemask_epi8`) with an automatic, endian-independent 64-bit SWAR fallback (`-DBUNORD_FORCE_SWAR`).
   - Triangular group probing, 87.5% (`14/16`) max load factor, tombstone-free erasure in non-full groups, automatic in-place tombstone compaction under heavy churn, and zero value overhead in set mode (`val_size == 0`).
3. **Pointer-Stable `unordered_node_map` & `unordered_node_set` (`bunord_node_map_t`)**
   - Combines 16-way metadata group probing with individually allocated key/value nodes so element pointers remain permanently valid across insertions and rehashes.
4. **Thread-Safe `concurrent_flat_map` & `concurrent_flat_set` (`bunord_cflat_map_t`)**
   - Power-of-two cache-line-aligned shards guarded by per-shard `pthread_rwlock_t` reader-writer locks and routed by decorrelated upper-middle hash bits.
   - Boost 1.83+ visitation API (`visit`, `visit_mut`, `visit_all`, `visit_all_mut`, atomic `insert_or_visit`, `get_copy`, `erase_if_key`, `erase_if`) preventing dangling pointer races under concurrent rehashing.
5. **Cross-Module Zero-Dependency Allocator Compatibility (`booster_alloc_t`)**
   - Shares the common `booster_alloc_t` `(bytes, align, ctx)` callback struct signature (guarded by `BOOSTER_ALLOC_T_DEFINED`) so `c/container` PMR allocators (`bcont_monotonic_alloc`, `bcont_pool_alloc`) plug directly into `bunord_*_init` with zero cross-header `#include` coupling.

## Dual Distribution

1. **Single-Header-Only**: `single_header/bunord.h`
   - Single TU: `#define BUNORD_HEADER_ONLY` before `#include "bunord.h"` (compile/link with `-pthread`).
   - Multi-TU (`stb`-style): `#define BUNORD_IMPLEMENTATION` in one `.c` file before `#include "bunord.h"`.
2. **Single Linkable Shared Library**: `build/libbunord.so` + `include/bunord.h`

## Building & Testing

```bash
make          # Builds build/libbunord.so and generates single_header/bunord.h
make test     # Runs single-threaded & multi-threaded tests against both distributions
make clean    # Removes build/
```
