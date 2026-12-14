# `balgo` — Pure C Boost.Algorithm Port (`c/algorithm`)

A pure ISO C11 implementation of **Boost.Algorithm** (including `<boost/algorithm/string.hpp>`) without C++ template instantiation overhead. Provides both a **single-header-only version** (`single_header/balgo.h`) and a **single linkable compiled shared library** (`build/libbalgo.so`).

---

## Architectural Mapping from Boost.Algorithm

| Boost.Algorithm Module | `balgo` (`c/algorithm`) | Pure C Approach |
|---|---|---|
| `searching/` (`boyer_moore`, `boyer_moore_horspool`, `knuth_morris_pratt`) | `src/balgo_search.c` | Precompiled reusable searchers (`balgo_bm_t`, `balgo_bmh_t`, `balgo_kmp_t`) and one-shot wrappers; mirrors `detail/bm_traits.hpp` with a zero-allocation 256-entry fast table for 1-byte types and an open-addressed hash skip table for arbitrary element types, plus Crochemore-Lecroq good-suffix shifts. |
| `cxx11/`, `cxx14/`, `gather`, `is_palindrome`, `apply_permutation`, `find_not`, `find_backward`, `minmax_element` | `src/balgo_sequence.c` | Generic `(base, count, elem_size)` operations with `void *ctx` closures and optional `balgo_eq_fn` defaulting to `memcmp` value equality. |
| `cxx17/` (`reduce`, `transform_reduce`, `inclusive_scan`, `exclusive_scan`, `for_each_n`), `clamp`, `is_clamped`, `power`, `hex` | `src/balgo_numeric_util.c` | Stack-first scratch buffers for zero-heap small-element reductions and in-place-safe scans, $O(\log n)$ monoid `balgo_power`, and `hex`/`hex_lower`/`unhex` with Boost's decode error semantics. |
| `string.hpp` (`trim`, `trim_all`, `case_conv`, `predicate`, `find`, `replace`, `erase`, `split`, `join`) | `src/balgo_string.c` | Non-owning `balgo_sv_t` string-view finders/splitters (with 256-bit charmaps and `token_compress`) plus in-place and `_copy` transformations. |

---

## Building & Testing

### Using Make
```bash
cd c/algorithm
make          # Outputs a single linkable build/libbalgo.so (and updates single_header/balgo.h)
make test     # Runs the full test suite against BOTH build/libbalgo.so and single_header/balgo.h
```

### Using CMake
```bash
cd c/algorithm
cmake -B build_cmake
cmake --build build_cmake
```

---

## Distribution Options

### 1. Single-Header-Only (`single_header/balgo.h`)
```c
#define BALGO_HEADER_ONLY
#include "balgo.h"
```
Or multi-TU `stb`-style (`#define BALGO_IMPLEMENTATION` in one `.c` file).

### 2. Compiled Shared Library (`build/libbalgo.so` + `include/balgo.h`)
```bash
gcc -std=c11 app.c -Ic/algorithm/include -Lc/algorithm/build -lbalgo -Wl,-rpath,'$ORIGIN' -o app
```
