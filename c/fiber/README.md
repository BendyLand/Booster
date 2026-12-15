# `bfiber` — Pure C11 Port of Boost.Fiber

A standalone zero-dependency ISO C11 (+ x86-64 System V ABI / POSIX) cooperative `M:1` user-space fiber scheduler and synchronization library modeled on **Boost.Fiber**. Embeds its own `bfiber_`-prefixed context switcher so `single_header/bfiber.h` has zero `#include` dependency on `c/context` and coexists seamlessly with `single_header/bctx.h` in unity builds.

## Architecture & Feature Overview

1. **Cooperative User-Space `M:1` Fiber Scheduler (`bfiber_sched_t`)**
   - `bfiber_sched_init`, `bfiber_sched_destroy`, `bfiber_spawn`, `bfiber_run`, `bfiber_run_one`.
   - `this_fiber` operations: `bfiber_self()`, `bfiber_id()`, `bfiber_yield()`, `bfiber_sleep_ns()` / `bfiber_sleep_ms()` (O(log N) indexed binary min-heap timer queue that never blocks ready fibers), and `bfiber_join()`.
   - Immediate stack reclamation upon fiber completion + AddressSanitizer fiber-switch annotations.
2. **Fiber-Aware Cooperative Synchronization Primitives (Zero OS Thread Blocking)**
   - `bfiber_mutex_t` (`boost::fibers::mutex`): FIFO waiter queue with direct ownership handoff (`lock`, `try_lock`, `unlock`) and self-deadlock detection.
   - `bfiber_cond_t` (`boost::fibers::condition_variable`): `wait`, `wait_for_ns` / `wait_for_ms` (with O(log N) timer cancellation on early notification and O(1) waiter unlink on timeout), `notify_one`, and `notify_all`.
   - `bfiber_barrier_t` (`boost::fibers::barrier`): Reusable cyclic barrier across arbitrary multi-phase parallel stages.
   - `bfiber_channel_t` (`boost::fibers::buffered_channel`): Bounded MPMC ring-buffer channel (`capacity >= 1`) supporting `push`, `try_push`, `pop`, `try_pop`, and `close` (waking all blocked producers and consumers with `BFIBER_CHANNEL_CLOSED`).

## Dual Distribution

1. **Single-Header-Only**: `single_header/bfiber.h` (`#define BFIBER_HEADER_ONLY` or `#define BFIBER_IMPLEMENTATION`)
2. **Single Linkable Shared Library**: `build/libbfiber.so` + `include/bfiber.h`

## Building & Testing

```bash
make          # Builds build/libbfiber.so and generates single_header/bfiber.h
make test     # Runs test suite against both libbfiber.so and single_header/bfiber.h
make clean    # Removes build/
```
