# `bipc` — Pure C Boost.Interprocess Port (`c/interprocess`)

A pure ISO C11 + POSIX.1-2008 implementation of **Boost.Interprocess**, distributed as both a **single-header-only library** (`single_header/bipc.h`) and a **single linkable compiled shared library** (`build/libbipc.so`).

---

## Architectural Mapping from Boost.Interprocess

| Boost.Interprocess Component | `bipc` (`c/interprocess`) | Pure C Approach |
|---|---|---|
| `shared_memory_object`, `anonymous_shared_memory`, `file_mapping`, `mapped_region` | `src/bipc_shm.c` | POSIX `shm_open`/`mmap` wrappers with automatic page-alignment adjustment for unaligned region offsets, `BIPC_COPY_ON_WRITE` (`MAP_PRIVATE`), `msync` flushing, and atomic 3-state `OPEN_OR_CREATE` initialization handshakes. |
| `offset_ptr<T>` | `include/bipc.h` | Address-independent `bipc_offset_ptr_t` storing signed byte distance from `&self` (using Boost's `offset == 1` `NULL` sentinel so `offset == 0` self-references remain valid across processes mapped at different virtual addresses). |
| `interprocess_mutex`, `interprocess_recursive_mutex`, `interprocess_condition`, `interprocess_semaphore`, `interprocess_sharable_mutex`, `named_*`, `file_lock` | `src/bipc_sync.c` | Anonymous `PTHREAD_PROCESS_SHARED` (and robust-enabled) mutexes/condvars/rwlocks/semaphores placeable directly inside shared memory, SHM-backed OS-wide `named_mutex`/`named_cond`/`named_sharable_mutex`, POSIX `named_sem`, and `fcntl` `file_lock`. |
| `managed_shared_memory` & `managed_mapped_file` | `src/bipc_managed.c` | Pure offset-based 16-byte-aligned **best-fit** heap with $O(1)$ bidirectional free-block coalescing, process-safe named/anonymous object directory (`construct`, `find_or_construct`, `find`, `destroy`, `destroy_ptr`), `check_sanity`, and offline `grow`. |
| `message_queue` | `src/bipc_mq.c` | Shared-memory binary max-heap ordered by `(priority DESC, seq ASC)` for priority + strict-FIFO tie-breaking, with `send`, `try_send`, `timed_send`, `receive`, `try_receive`, and `timed_receive`. |

---

## Building & Testing

### Using Make
```bash
cd c/interprocess
make          # Outputs a single linkable build/libbipc.so (and updates single_header/bipc.h)
make test     # Runs the multi-process test suite against BOTH build/libbipc.so and single_header/bipc.h
```

### Using CMake
```bash
cd c/interprocess
cmake -B build_cmake
cmake --build build_cmake
```

---

## Distribution Options

### 1. Single-Header-Only (`single_header/bipc.h`)
Link with `-pthread`:
```c
#define BIPC_HEADER_ONLY
#include "bipc.h"
```
Or multi-TU `stb`-style (`#define BIPC_IMPLEMENTATION` in one `.c` file before system headers).

### 2. Compiled Shared Library (`build/libbipc.so` + `include/bipc.h`)
```bash
gcc -std=c11 app.c -Ic/interprocess/include -Lc/interprocess/build -lbipc -pthread -Wl,-rpath,'$ORIGIN' -o app
```
