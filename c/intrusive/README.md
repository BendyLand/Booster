# `bintr` — Pure C11 Port of Boost.Intrusive

A 100% zero-heap-allocation, zero-dependency ISO C11 implementation of **Boost.Intrusive** where link hooks live directly inside caller structs via `BINTR_CONTAINER_OF(hook_ptr, Type, member)` (`offsetof`), allowing a single object to participate simultaneously in multiple ordered, sequential, and hashed containers without dynamic allocation.

## Architecture & Feature Overview

1. **Intrusive Circular Doubly-Linked `list` (`bintr_list_t`)**
   - O(1) `push_front`, `push_back`, `pop_front`, `pop_back`, `insert_before`, `insert_after`, `erase`, standalone `bintr_list_hook_unlink` (`auto_unlink`), O(1) `splice`, `reverse`, and bottom-up non-recursive O(N log N) merge `sort`.
2. **Intrusive Singly-Linked `slist` with Cached Tail (`bintr_slist_t`)**
   - `cache_last<true>` design giving O(1) `push_front`, O(1) `push_back`, and O(1) `pop_front`, plus `insert_after`, `erase_after`, `remove`, `reverse`, and non-recursive O(N log N) merge `sort`.
3. **Intrusive Red-Black Tree (`bintr_rbtree_t`)**
   - Supports unique (`insert_unique`) and duplicate (`insert_equal`) keys, `find`, `lower_bound`, `upper_bound`, pointer-preserving two-child link-swap `erase`, O(1) `replace_node`, `first`/`last`/`next`/`prev` in-order traversal, and `bintr_rbtree_verify`.
4. **Intrusive AVL Height-Balanced Tree (`bintr_avltree_t`)**
   - Strict `|-1, 0, +1|` height-balanced search tree with LL/RR/LR/RL rotations, unique & multi keys, `find`, `lower_bound`, `upper_bound`, link-swap `erase`, in-order traversal, and `bintr_avltree_verify`.
5. **Intrusive Zero-Allocation Hash Table (`bintr_hashtable_t`)**
   - Operates over caller-supplied `bintr_hbucket_t[]` arrays and caches the 64-bit hash inside `bintr_hash_hook_t` (`store_hash<true>`) so `bintr_hashtable_rehash` migrates buckets in O(N) without recomputing a single hash.

## Dual Distribution

1. **Single-Header-Only**: `single_header/bintr.h` (`#define BINTR_HEADER_ONLY` or `#define BINTR_IMPLEMENTATION`)
2. **Single Linkable Shared Library**: `build/libbintr.so` + `include/bintr.h`

## Building & Testing

```bash
make          # Builds build/libbintr.so and generates single_header/bintr.h
make test     # Runs test suite against both libbintr.so and single_header/bintr.h
make clean    # Removes build/
```
