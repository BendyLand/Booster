# `bcont` — Pure C Boost.Container Port (`c/container`)

A pure ISO C11 implementation of **Boost.Container**, distributed as both a **single-header-only library** (`single_header/bcont.h`) and a **single linkable compiled shared library** (`build/libbcont.so`).

---

## Architectural Mapping from Boost.Container

| Boost.Container Component | `bcont` (`c/container`) | Pure C Approach |
|---|---|---|
| `pmr::memory_resource`, `monotonic_buffer_resource`, `unsynchronized_pool_resource`, `null_memory_resource` | `src/bcont_pmr.c` | Polymorphic `bcont_alloc_t` accepted by every container, supporting stack-buffer-first `bcont_monotonic_t` arenas and size-classed `bcont_pool_t` slab allocators. |
| `vector`, `small_vector`, `static_vector`, `devector`, `stable_vector`, `string` | `src/bcont_vec.c` | Contiguous `bcont_vec_t`, inline SBO `bcont_small_vec_t`, zero-heap `bcont_static_vec_t`, double-ended contiguous `bcont_devector_t`, pointer-stable random-access `bcont_stable_vec_t`, and 23-byte SSO `bcont_string_t`. |
| `deque`, `list`, `slist` | `src/bcont_list_deque.c` | Segmented 512-byte chunk-map `bcont_deque_t` (preserving element pointers on `push_front`/`push_back`), circular sentinel `bcont_list_t` ($O(1)$ `splice`, `reverse`, in-place $O(N \log N)$ merge sort), and minimal 1-pointer `bcont_slist_t`. |
| `flat_map`, `flat_multimap`, `flat_set`, `flat_multiset`, `map`, `multimap`, `set`, `multiset` | `src/bcont_assoc.c` | Contiguous binary-searched `bcont_flat_map_t` (including `nth` and `index_of`, zero value overhead when `val_size == 0`) and balanced **Red-Black Tree** `bcont_tree_map_t` with node-pointer stability across insertions and erasures. |

---

## Building & Testing

### Using Make
```bash
cd c/container
make          # Outputs a single linkable build/libbcont.so (and updates single_header/bcont.h)
make test     # Runs the full test suite against BOTH build/libbcont.so and single_header/bcont.h
```

### Using CMake
```bash
cd c/container
cmake -B build_cmake
cmake --build build_cmake
```

---

## Distribution Options

### 1. Single-Header-Only (`single_header/bcont.h`)
```c
#define BCONT_HEADER_ONLY
#include "bcont.h"
```
Or multi-TU `stb`-style (`#define BCONT_IMPLEMENTATION` in one `.c` file).

### 2. Compiled Shared Library (`build/libbcont.so` + `include/bcont.h`)
```bash
gcc -std=c11 app.c -Ic/container/include -Lc/container/build -lbcont -Wl,-rpath,'$ORIGIN' -o app
```
