# `bsort` — Pure C11 (+ POSIX `pthreads`) Port of Boost.Sort

Zero-dependency ISO C11 implementation of **Boost.Sort** (`pdqsort`, `spreadsort`, `spinsort`, `block_indirect_sort`, and `parallel_stable_sort`), sharing only the repo-wide `booster_alloc_t` polymorphic allocator callback signature.

## Features & Algorithmic Guarantees

| Family | Functions | Worst-Case Time | Best-Case Time | Auxiliary Space | Stable |
| :--- | :--- | :---: | :---: | :---: | :---: |
| **Comparators & Query** | `bsort_cmp_{i32,u32,i64,u64,f32,f64,cstr}`, `bsort_is_sorted` | $O(N)$ | $O(1)$ | $O(1)$ | — |
| **Pattern-Defeating Quicksort** | `bsort_pdqsort`, `bsort_pdqsort_{i32,u32,i64,u64,f32,f64}` | $O(N \log N)$ | $O(N)$ | $O(\log N)$ stack, **0 heap** | No |
| **Integer Spreadsort** | `bsort_spreadsort_{u32,i32,u64,i64}`, `bsort_spreadsort_by_u64` | $O(N \min(K/S, \log N))$ | $O(N)$ | $O(2^S)$ bins (~33 KB) | No |
| **Float Spreadsort** | `bsort_spreadsort_{f32,f64}` | $O(N \min(K/S, \log N))$ | $O(N)$ | $O(2^S)$ bins (~33 KB) | No |
| **String Spreadsort** | `bsort_spreadsort_cstr`, `bsort_spreadsort_by_str` | $O(N \cdot L + N \log N)$ | $O(N)$ | 257 bins + task stack | No |
| **Adaptive Stable Sort** | `bsort_spinsort` | $O(N \log N)$ | $O(N)$ | $\lfloor N / 2 \rfloor$ elements | **Yes** |
| **Parallel Low-Memory Sort** | `bsort_block_indirect_sort` | $O(\frac{N \log N}{P})$ | $O(N / P)$ | $O(P \cdot B)$ blocks | No |
| **Parallel Stable Sort** | `bsort_parallel_stable_sort` | $O(\frac{N \log N}{P})$ | $O(N / P)$ | $N$ elements | **Yes** |

### Key Implementation Highlights
1. **Orson Peters' `pdqsort`**: Tukey's ninther (`N > 128`) & median-of-3 pivot selection, `partition_left` equal-key grouping ($O(N)$ on duplicate-heavy inputs), `partial_insertion_sort` ($O(N)$ on sorted/nearly-sorted inputs), xorshift pattern-breaking swaps on unbalanced partitions, deterministic heapsort fallback guaranteeing $O(N \log N)$ worst-case, and branchless **BlockOffsets** partitioning for typed scalar fast paths.
2. **Steven Ross's `spreadsort`**: Min/max range scan, adaptive MSB radix binning (`8..11` bits per pass, or 1-pass pigeonhole when range $\le 2048$) with in-place American Flag cycle-leader permutation and `pdqsort` fallback on small/sparse buckets. Float spreadsort uses strict-aliasing-safe `memcpy` IEEE-754 sign-magnitude bit bijection + $O(N)$ `NaN` tail partitioning (`-inf < -1.0 < -0.0 <= +0.0 < +1.0 < +inf < NaN`). String spreadsort uses 257-bucket (`'\0'`/end-of-slice sentinel + `0..255` unsigned bytes) American Flag radix with Longest Common Prefix (LCP) skipping.
3. **Francisco José Tapia's `spinsort`, `block_indirect_sort`, & `parallel_stable_sort`**: `spinsort` detects natural ascending and strictly-descending runs with galloping `upper_bound`/`lower_bound` merge trimming in $\lfloor N/2 \rfloor$ scratch memory. Parallel algorithms use a persistent generation-barrier `pthread` worker pool with zero worker-thread allocator calls (safe with non-thread-safe PMR arenas!) and exact $O(\log N)$ co-ranking across disjoint output slices.

## Dual Distribution Usage

### Option 1: Compiled Shared Library (`build/libbsort.so`)
```sh
make
cc -std=c11 -O2 app.c -Ic/sort/include -Lc/sort/build -lbsort -Wl,-rpath,'$ORIGIN' -pthread
```

### Option 2: Amalgamated Single Header (`single_header/bsort.h`)
```c
/* Single-TU static linkage: */
#define BSORT_HEADER_ONLY
#include "bsort.h"

/* Or multi-TU stb-style (in exactly one .c file): */
#define BSORT_IMPLEMENTATION
#include "bsort.h"
```

## Build & Test
```sh
make -C c/sort test
```
