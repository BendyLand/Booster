# `bproc` — Pure C Boost.Process Port (`c/process`)

A pure ISO C11 + POSIX.1-2008 implementation of **Boost.Process** (combining v1 and v2 capabilities), distributed as both a **single-header-only library** (`single_header/bproc.h`) and a **single linkable compiled shared library** (`build/libbproc.so`).

---

## Architectural Mapping from Boost.Process

| Boost.Process Component | `bproc` (`c/process`) | Pure C Approach |
|---|---|---|
| `environment`, `this_process`, `search_path`, `shell` | `src/bproc_env.c` | Mutable `bproc_env_t` (`KEY=VALUE` environment block initialized empty or cloned from `environ`), `bproc_this_id()`, `bproc_shell_path()`, and `PATH`-scanning `bproc_search_path()`. |
| `pipe`, `process_stdio`, `std_in` / `std_out` / `std_err`, `null` | `src/bproc_pipe.c` | `FD_CLOEXEC`-hygienic `bproc_pipe_t` with `SIGPIPE`-safe writes (without mutating global signal handlers) and `bproc_stdio_t` designated-style redirectors (`inherit`, `null`, `close`, `file` truncate/append, `pipe`, `fd`, and `2>&1` / `1>&2` merging). |
| `child` / `v2::process`, `start_dir`, `limits`, `group`, `system`, `spawn` | `src/bproc_process.c` | Synchronous `FD_CLOEXEC` error-pipe reporting of `chdir`/`rlimit`/`execve` failures back to the parent, `wait`/`wait_for`, Boost v2 three-tier signaling (`interrupt` `SIGINT`, `request_exit` `SIGTERM`, `terminate` `SIGKILL`), POSIX process groups (`bproc_group_t`), `bproc_system`, zombie-free double-fork `bproc_spawn`, `poll()`-multiplexed `bproc_capture`, and multi-stage `bproc_pipeline`. |

---

## Building & Testing

### Using Make
```bash
cd c/process
make          # Outputs a single linkable build/libbproc.so (and updates single_header/bproc.h)
make test     # Runs the full test suite against BOTH build/libbproc.so and single_header/bproc.h
```

### Using CMake
```bash
cd c/process
cmake -B build_cmake
cmake --build build_cmake
```

---

## Distribution Options

### 1. Single-Header-Only (`single_header/bproc.h`)
```c
#define BPROC_HEADER_ONLY
#include "bproc.h"
```
Or multi-TU `stb`-style (`#define BPROC_IMPLEMENTATION` in one `.c` file before system headers).

### 2. Compiled Shared Library (`build/libbproc.so` + `include/bproc.h`)
```bash
gcc -std=c11 app.c -Ic/process/include -Lc/process/build -lbproc -Wl,-rpath,'$ORIGIN' -o app
```
