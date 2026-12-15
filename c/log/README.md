# `blog` — Pure C11 Port of Boost.Log

A zero-dependency ISO C11 (+ POSIX `pthread`) implementation of **Boost.Log**, featuring fast C11 atomic severity gating, typed structured attributes, thread-local scoped attributes & named scopes, lock-free thread-local flight-recorder ring buffering, bounded MPSC asynchronous worker logging, pluggable filters/formatters (`TEXT`, `JSONL`, custom), and rotating file sinks.

## Architecture & Feature Overview

1. **Structured Leveled Logging Core (`blog_logger_t`, `blog_record_t`, `blog_level_t`)**
   - Severity levels `BLOG_LEVEL_TRACE` through `BLOG_LEVEL_FATAL` + `BLOG_LEVEL_OFF` (`blog_level_to_str`, `blog_level_from_str`).
   - Relaxed C11 `<stdatomic.h>` severity check (`blog_logger_should_log`) ensuring filtered `TRACE`/`DEBUG` calls perform zero string formatting, zero clock queries, and zero mutex locking.
   - Typed per-record key-value attributes (`STR`, `I64`, `U64`, `F64`, `BOOL` via `blog_kv_*`) combined with **Thread-Local Scoped Attributes** (`blog_tls_push_attr` / `blog_tls_pop_attr`) and **Named Scopes** (`blog_tls_push_scope` / `blog_tls_pop_scope`, mirroring `boost::log::attributes::named_scope`), with automatic inner-scope / per-record key override deduplication.
   - Self-contained thread-safe UTC nanosecond timestamps formatted via proleptic Gregorian civil-from-days ISO-8601 math (`YYYY-MM-DDTHH:MM:SS.ffffffZ`, zero `gmtime`/`localtime` global state) + cached `_Thread_local` sequential thread IDs.
2. **Thread-Local Flight-Recorder Ring & Async Background Sink Queue**
   - **Lock-Free `_Thread_local` Flight-Recorder Ring**: `blog_tls_ring_enable`, `blog_tls_ring_count`, `blog_tls_ring_clear`, `blog_tls_ring_set_auto_flush_level`, and `blog_tls_ring_flush` buffer recent thread-local trace records with zero lock contention and flush them to sinks only on demand or upon an error trigger.
   - **Async Background Worker Mode**: `blog_logger_enable_async` spawns a dedicated `pthread_t` consumer draining a bounded MPSC ring queue off the caller hot path, supporting `BLOG_OVERFLOW_BLOCK` and `BLOG_OVERFLOW_DROP_NEWEST` (`blog_logger_dropped_count`), deterministic sequence-barrier `blog_logger_flush`, and lossless drain on `blog_logger_destroy`.
3. **Pluggable Filters, Formatters, & Sinks (`blog_sink_t`)**
   - Per-sink atomic minimum severity level and custom filter predicate (`blog_filter_fn`).
   - Built-in formatters: `BLOG_FMT_TEXT` (configurable source location, scope chain, channel, attributes, and ANSI colors), `BLOG_FMT_JSONL` (RFC 8259 escaped single-line JSON objects), and custom `blog_formatter_fn`.
   - Built-in sinks: Console/`FILE *` (`blog_sink_add_console`, `blog_sink_add_fp`), thread-safe In-Memory Capture Ring (`blog_mem_sink_t` + `blog_sink_add_mem`), Size-Based Rotating File Sink (`blog_sink_add_rotating_file`: `base` -> `base.1` -> ... -> `base.N`), and Custom Callback Sink (`blog_sink_add_callback`).
4. **Cross-Module Zero-Dependency Allocator Compatibility (`booster_alloc_t`)**
   - Shares the common `booster_alloc_t` `(bytes, align, ctx)` callback struct signature (guarded by `BOOSTER_ALLOC_T_DEFINED`) so `c/container` PMR allocators plug directly into `blog_logger_create` and `blog_mem_sink_init`.

## Dual Distribution

1. **Single-Header-Only**: `single_header/blog.h`
   - Single TU: `#define BLOG_HEADER_ONLY` before `#include "blog.h"` (compile/link with `-pthread`).
   - Multi-TU (`stb`-style): `#define BLOG_IMPLEMENTATION` in one `.c` file before `#include "blog.h"`.
2. **Single Linkable Shared Library**: `build/libblog.so` + `include/blog.h`

## Building & Testing

```bash
make          # Builds build/libblog.so and generates single_header/blog.h
make test     # Runs single-threaded & multi-threaded tests against both distributions
make clean    # Removes build/
```
