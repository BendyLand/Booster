# `bctx` — Pure C11 Port of Boost.Context

A zero-dependency ISO C11 (+ x86-64 System V ABI / POSIX) implementation of **Boost.Context**, providing ~10 ns user-space symmetric context switching (`fcontext_t`), guard-page protected stack allocators, symmetric continuations (`boost::context::fiber`), and structured coroutines/generators.

## Architecture & Feature Overview

1. **Low-Level Symmetric `fcontext` Switching (`bctx_t`, `bctx_transfer_t`)**
   - `bctx_make`: Initializes a 16-byte-aligned x86-64 System V ABI stack frame with zero global assembly labels (safe for single-header `static` unity builds).
   - `bctx_jump`: Register-only symmetric context switch (`rbp`, `rbx`, `r12`–`r15`, `rip`) transferring `{ prev_ctx, data }` in ~15 instructions without kernel traps or signal-mask syscalls.
   - `bctx_ontop`: Boost.Context `ontop_fcontext` — switches to `target`'s stack and executes an `ontop_fn` callback on top of `target`'s stack frame before resuming `target`.
2. **Stack Allocators (`bctx_stack_t`)**
   - `BCTX_STACK_FIXEDSIZE` (`fixedsize_stack`): 16-byte-aligned stacks allocated via `booster_alloc_t` (plugs directly into `c/container` PMR arenas or the default heap).
   - `BCTX_STACK_PROTECTED` (`protected_fixedsize_stack`): `mmap`-backed stacks with an `mprotect(..., PROT_NONE)` hardware guard page at the bottom of the downward-growing stack.
3. **High-Level Continuations & Structured Coroutines**
   - `bctx_fiber_t` (`boost::context::fiber` / `continuation`): Symmetric continuations supporting external `bctx_fiber_resume`, `bctx_fiber_resume_with` (`ontop`), `bctx_fiber_suspend`, and direct 1-hop `bctx_fiber_transfer` (`A -> B -> C -> A`).
   - `bctx_coro_t`: Structured coroutine/generator API (`bctx_coro_create`, `bctx_coro_resume`, `bctx_coro_yield`, `bctx_coro_is_done`, `bctx_coro_destroy`) with AddressSanitizer fiber-switch annotations (`__sanitizer_start_switch_fiber` / `__sanitizer_finish_switch_fiber`).

## Dual Distribution

1. **Single-Header-Only**: `single_header/bctx.h` (`#define BCTX_HEADER_ONLY` or `#define BCTX_IMPLEMENTATION`)
2. **Single Linkable Shared Library**: `build/libbctx.so` + `include/bctx.h`

## Building & Testing

```bash
make          # Builds build/libbctx.so and generates single_header/bctx.h
make test     # Runs test suite against both libbctx.so and single_header/bctx.h
make clean    # Removes build/
```
