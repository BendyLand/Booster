# `bdbitset` — Pure C11 Port of Boost.Dynamic_Bitset

A zero-dependency ISO C11 implementation of **Boost.Dynamic_Bitset** storing runtime-sized bitsets packed into `uint64_t` blocks with strict unused-high-bit sanitization, hardware-accelerated `popcount` and `ctz` bit scanning, and pluggable `booster_alloc_t` memory management.

## Architecture & Feature Overview

1. **Sanitized 64-Bit Word-Packed Storage (`bdbitset_t`)**
   - Every mutating operation (`init_from_u64`, `init_from_blocks`, `resize`, `pop_back`, `append_block`, `set_all`, `flip_all`, `and/or/xor/sub_assign`, `shift_left/right_assign`) enforces zeroed unused high bits in the final `uint64_t` block so whole-word scans run branch-free at 64 bits per cycle.
   - Construction from bit count + fill value (`bdbitset_init`), 64-bit integer (`bdbitset_init_from_u64`), MSB-first string with default `'0'`/`'1'` or custom characters (`bdbitset_init_from_string`), raw block arrays (`bdbitset_init_from_blocks`), and deep `bdbitset_clone`.
2. **Dynamic Resizing & Unaligned Block Appending**
   - `bdbitset_resize(bs, num_bits, value)`, `bdbitset_reserve`, `bdbitset_clear`, `bdbitset_push_back`, `bdbitset_pop_back`, and `bdbitset_append_block` (appending 64 bits across arbitrary non-64-aligned bit offsets).
3. **Bitwise Algebra, Arbitrary Cross-Word Shifts, & Set Relations**
   - `and_assign`, `or_assign`, `xor_assign`, `sub_assign` (`a &= ~b`), and arbitrary bit shifts (`shift_left_assign`, `shift_right_assign`) across multi-word boundaries.
   - `is_subset_of`, `is_proper_subset_of`, `intersects`, `eq`, and `cmp` (MSB-first lexicographical ordering matching `boost::dynamic_bitset::operator<` across equal and unequal sizes).
4. **Hardware-Accelerated Popcount & Set-Bit Iteration**
   - `bdbitset_count` via `__builtin_popcountll` (with portable SWAR fallback) and `bdbitset_find_first` / `bdbitset_find_next` via `__builtin_ctzll` (`BDBITSET_NPOS` sentinel).
   - `bdbitset_to_u64` (returning `BDBITSET_ERR_OVERFLOW` iff any set bit has index `>= 64`) and `bdbitset_to_string`.

## Dual Distribution

1. **Single-Header-Only**: `single_header/bdbitset.h` (`#define BDBITSET_HEADER_ONLY` or `#define BDBITSET_IMPLEMENTATION`)
2. **Single Linkable Shared Library**: `build/libbdbitset.so` + `include/bdbitset.h`

## Building & Testing

```bash
make          # Builds build/libbdbitset.so and generates single_header/bdbitset.h
make test     # Runs test suite against both libbdbitset.so and single_header/bdbitset.h
make clean    # Removes build/
```
