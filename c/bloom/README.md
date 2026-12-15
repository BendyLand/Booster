# `bbloom` — Pure C11 Port of Boost.Bloom

A zero-dependency ISO C11 implementation of **Boost.Bloom**: a modern 64-byte (`512`-bit, `8 x uint64_t`) cache-line-blocked probabilistic Bloom filter limiting every insert and lookup to a single CPU cache line while supporting custom `booster_alloc_t` allocators, bulk batch probing, set operations, cardinality estimation, and portable binary serialization.

## Architecture & Feature Overview

1. **64-Byte Cache-Line-Blocked Architecture (`bbloom_filter_t`)**
   - Allocates a 64-byte aligned array of 512-bit (`8 x uint64_t`) blocks via `booster_alloc_t` and maps 64-bit hashes to blocks without division via 128-bit Lemire fast range reduction.
   - `bbloom_init_fpr`: Computes optimal `(num_blocks, k_probes)` (`1 <= k <= 16`) using an exact Poisson blocked-Bloom false-positive rate solver so empirical FPR matches target rates even at `p <= 10^-3`.
   - `bbloom_init_blocks`: Direct low-level construction with explicit `(num_blocks, k_probes, seed)`.
2. **Built-In High-Avalanche 64-Bit Hash & Bulk Batch API**
   - `bbloom_hash_bytes(data, len, seed)`: Portable little-endian 128-bit folded-multiply hash.
   - Direct `insert_hash` / `may_contain_hash` and `insert` / `may_contain`, plus bulk `insert_hashes`, `may_contain_hashes`, `insert_batch`, and `may_contain_batch`.
3. **Set Algebra, Block-Adjusted Swamidass-Baldi Cardinality, & Serialization**
   - `clear`, `clone`, `merge_union` (`|=`), `intersect` (`&=`), and `eq`.
   - `bbloom_estimated_count`: Block-adjusted Swamidass-Baldi MLE summing per-block log-zero-fraction estimates to eliminate Poisson block-variance bias, plus `popcount`, `fill_ratio`, `byte_size`, and `bit_size`.
   - Portable little-endian binary format (`bbloom_serialized_size`, `bbloom_serialize`, `bbloom_deserialize`) with header validation.

## Dual Distribution

1. **Single-Header-Only**: `single_header/bbloom.h` (`#define BBLOOM_HEADER_ONLY` or `#define BBLOOM_IMPLEMENTATION`, link with `-lm`)
2. **Single Linkable Shared Library**: `build/libbbloom.so` + `include/bbloom.h`

## Building & Testing

```bash
make          # Builds build/libbbloom.so and generates single_header/bbloom.h
make test     # Runs test suite against both libbbloom.so and single_header/bbloom.h
make clean    # Removes build/
```
