# `bstack` — Pure C11 Port of Boost.Stacktrace

A zero-allocation ISO C11 (+ POSIX/Linux `<unwind.h>` & `dladdr`) port of **Boost.Stacktrace** providing fixed-capacity stack capture, frame symbol/module inspection, human-readable formatting, and async-signal-safe binary crash dumping (`safe_dump_to`).

## Architecture & Feature Overview

1. **Zero-Allocation Stack Capture (`bstack_trace_t`)**
   - `bstack_capture(out, skip, max_depth)`: Captures up to `BSTACK_MAX_FRAMES` (64) instruction pointers directly into a fixed-size value struct via `_Unwind_Backtrace` & `_Unwind_GetIPInfo` with zero heap allocations.
   - `bstack_size`, `bstack_empty`, `bstack_frame_addr`, `bstack_equal`, and `bstack_hash` (FNV-1a).
2. **Frame Symbol & Module Resolution (`bstack_frame_info_t`)**
   - `bstack_resolve_frame(addr, out)`: Queries `dladdr` to populate `address`, `symbol_name`, `module_path`, `symbol_base`, `module_base`, and `offset_from_symbol`.
3. **Human-Readable Stacktrace Formatting**
   - `bstack_frame_to_string` & `bstack_to_string`: Formats multi-frame traces as `#0 0x... in func+0x... at module` with strict bounds checking and truncation reporting.
4. **Async-Signal-Safe Crash Dumping (`boost::stacktrace::safe_dump_to`)**
   - `bstack_safe_dump_to_fd` & `bstack_safe_dump_to_file`: Safe to invoke inside `SIGSEGV`, `SIGABRT`, or `SIGBUS` signal handlers — uses only stack storage and async-signal-safe POSIX `open`/`write`/`close` while preserving `errno`.
   - `bstack_read_safe_dump` & `bstack_read_safe_dump_file`: Validates magic/pointer-width headers and reconstructs `bstack_trace_t` for post-mortem symbolization.

## Dual Distribution

1. **Single-Header-Only**: `single_header/bstack.h` (`#define BSTACK_HEADER_ONLY` or `#define BSTACK_IMPLEMENTATION`, link with `-ldl`, plus `-rdynamic` to export executable symbols)
2. **Single Linkable Shared Library**: `build/libbstack.so` + `include/bstack.h`

## Building & Testing

```bash
make          # Builds build/libbstack.so and generates single_header/bstack.h
make test     # Runs test suite against both libbstack.so and single_header/bstack.h
make clean    # Removes build/
```
