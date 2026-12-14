# `bfs` — Pure C Boost.Filesystem Port (`c/filesystem`)

A pure ISO C11 + POSIX.1-2008 implementation of **Boost.Filesystem** (v4 / C++17 semantics), distributed as both a **single-header-only library** (`single_header/bfs.h`) and a **single linkable compiled shared library** (`build/libbfs.so`).

---

## Architectural Mapping from Boost.Filesystem

| Boost.Filesystem Component | `bfs` (`c/filesystem`) | Pure C Approach |
|---|---|---|
| `boost::filesystem::path` (`path.hpp`) | `src/bfs_path.c` | Dynamic arbitrary-length `bfs_path_t` with non-allocating `bfs_sv_t` decomposition slices (`root_*`, `parent_path`, `filename`, `stem`, `extension`), `append` (`/=` with absolute-rhs override), `replace_extension`, element iterator, element-wise `compare`, `lexically_normal`, `lexically_relative`, and `lexically_proximate`. |
| `operations.hpp` & `file_status.hpp` | `src/bfs_ops.c` | Non-throwing `int *out_err` (`errno`) operational API covering `status` / `symlink_status`, type & `is_empty` queries, `permissions`, `file_size`, `hard_link_count`, `last_write_time`, `space`, `equivalent`, `current_path`, `temp_directory_path`, `unique_path` (`/dev/urandom` hex substitution), `absolute`, `canonical`, `weakly_canonical`, `relative`, `proximate`, `create_directory`/`create_directories`, symlinks/hardlinks, `copy_file` / recursive `copy` with `bfs_copy_options_t`, `rename`, `remove`, `remove_all`, and `resize_file`. |
| `directory.hpp` (`directory_entry`, `directory_iterator`, `recursive_directory_iterator`) | `src/bfs_dir.c` | Cached `bfs_dir_entry_t`, single-level `bfs_dir_iter_t`, and explicit heap-stack `bfs_rec_dir_iter_t` supporting `depth()`, `pop()`, `disable_recursion_pending()`, `bfs_directory_options_t`, and ancestor `(st_dev, st_ino)` symlink-cycle detection. |

---

## Building & Testing

### Using Make
```bash
cd c/filesystem
make          # Outputs a single linkable build/libbfs.so (and updates single_header/bfs.h)
make test     # Runs the full test suite against BOTH build/libbfs.so and single_header/bfs.h
```

### Using CMake
```bash
cd c/filesystem
cmake -B build_cmake
cmake --build build_cmake
```

---

## Distribution Options

### 1. Single-Header-Only (`single_header/bfs.h`)
```c
#define BFS_HEADER_ONLY
#include "bfs.h"
```
Or multi-TU `stb`-style (`#define BFS_IMPLEMENTATION` in one `.c` file before system headers).

### 2. Compiled Shared Library (`build/libbfs.so` + `include/bfs.h`)
```bash
gcc -std=c11 app.c -Ic/filesystem/include -Lc/filesystem/build -lbfs -Wl,-rpath,'$ORIGIN' -o app
```
