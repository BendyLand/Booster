# `basio` — Pure C11 Port of Boost.Asio

A zero-dependency ISO C11 + POSIX/Linux implementation of **Boost.Asio** providing a proactor-over-reactor asynchronous I/O engine (`epoll` + `poll` fallback), min-heap nanosecond timers, non-blocking TCP/UDP/Unix-domain sockets, `signalfd` signal handling, a fixed work-stealing `thread_pool`, and a bounded cross-thread + async `channel`.

## Architecture & Feature Overview

1. **Reactor Event Loop (`basio_ctx_t` / `boost::asio::io_context`)**
   - Linux `epoll` backend (`EPOLL_CLOEXEC`) with an automatic / selectable POSIX `poll()` fallback (`-DBASIO_FORCE_POLL`).
   - Thread-safe handler posting (`basio_ctx_post`) with non-blocking wakeup pipe, `executor_work_guard` (`basio_ctx_work_acquire` / `release`), `run`, `run_one`, `poll`, `poll_one`, `run_for`, `stop`, `restart`, and low-level FD readiness waits (`basio_ctx_async_wait_fd`).
2. **Min-Heap Nanosecond Steady Timer Queue (`basio_timer_t` / `steady_timer`)**
   - `CLOCK_MONOTONIC` nanosecond deadlines (`basio_now_ns`), O(log N) binary min-heap insertion & token cancellation (`ECANCELED`), and exact timeout calculation for `epoll_wait` / `poll`.
3. **Non-Blocking TCP, UDP, and Unix-Domain Sockets + Composed Async Operations**
   - `basio_endpoint_t` supporting IPv4, IPv6, and Unix-domain filesystem paths.
   - `basio_acceptor_t`: non-blocking TCP & Unix stream acceptors (`async_accept`, `try_accept`, ephemeral port resolution via `local_endpoint`).
   - `basio_socket_t`: non-blocking TCP & Unix stream sockets (`async_connect`, `async_read_some`, `async_write_some`, composed `basio_async_read_exact`, composed `basio_async_write_all`, and `basio_unix_socketpair`).
   - `basio_udp_t`: non-blocking UDP datagram sockets (`async_sendto`, `async_recvfrom`, `try_sendto`, `try_recvfrom`).
4. **Signal FD Handling (`basio_signal_set_t` / `signal_set`)**
   - Integrates Linux `signalfd` (`SFD_NONBLOCK | SFD_CLOEXEC`) directly into the reactor loop (with a portable POSIX self-pipe fallback).
5. **Work-Stealing `thread_pool` & Bounded `channel` (`basio_thread_pool_t`, `basio_channel_t`)**
   - Fixed-size thread pool where each worker owns a local double-ended ring deque (LIFO local pops for cache locality + FIFO cross-worker stealing + `basio_pool_wait`).
   - Bounded MPMC ring `basio_channel_t` supporting blocking `send`/`recv`, `try_send`/`try_recv`, `timed_send`/`timed_recv`, `close`, AND non-blocking reactor `async_send`/`async_recv` handoff across threads and event loops.
6. **Zero-Dependency Shared Allocator ABI (`booster_alloc_t`)**
   - Shares the standalone `booster_alloc_t` `(bytes, align, ctx)` callback signature so `c/container` PMR allocators plug directly into `basio_*` without casts or sibling `#include`s.

## Dual Distribution

1. **Single-Header-Only**: `single_header/basio.h` (`#define BASIO_HEADER_ONLY` or `#define BASIO_IMPLEMENTATION`, link with `-pthread`)
2. **Single Linkable Shared Library**: `build/libbasio.so` + `include/basio.h`

## Building & Testing

```bash
make          # Builds build/libbasio.so and generates single_header/basio.h
make test     # Runs test suite against both libbasio.so and single_header/basio.h
make clean    # Removes build/
```
