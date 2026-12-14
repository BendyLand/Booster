# `blf` — Pure C11 Port of Boost.Lockfree + Boost.Circular_Buffer

A zero-dependency ISO C11 (`<stdatomic.h>`) implementation of **Boost.Lockfree** and **Boost.Circular_Buffer** for real-time, wait-free, lock-free, and fixed-memory ring workloads. Supports both 100% zero-malloc caller-provided static buffers (`*_init_static`) and dynamic/arena allocation via the shared `booster_alloc_t` callback signature.

## Architecture & Feature Overview

1. **Wait-Free `spsc_queue` (`blf_spsc_t`)**
   - Wait-free single-producer / single-consumer power-of-two ring using cache-line-padded (`64`-byte) acquire/release indices and local index caching to minimize cross-core cache coherency traffic.
   - Single-item `push`/`pop`, batch `push_many`/`pop_many`, `front`, `consume_one`/`consume_all`, `read_available`/`write_available`.
2. **Lock-Free Bounded MPMC Queue (`blf_mpmc_t`)**
   - Multi-producer / multi-consumer Dmitriy Vyukov per-slot sequence-turn power-of-two ring supporting arbitrary `elem_size` payloads with standard 64-bit C11 atomics (no 128-bit DWCAS / `-latomic` dependency).
3. **Lock-Free ABA-Safe MPMC Stack (`blf_stack_t`)**
   - Pre-allocated node pool Treiber stack packing `(32-bit ABA generation tag << 32) | 32-bit node_index` into native 64-bit `_Atomic uint64_t` `top` and `free_head` pointers — zero runtime `malloc` and ThreadSanitizer-verified happens-before memory ordering.
4. **Overwriting Power-of-Two Ring & `Boost.Circular_Buffer` (`blf_p2ring_t`, `blf_cbuf_t`)**
   - `blf_p2ring_t`: fast bitmask (`idx & mask`) overwriting ring buffer (`push_back` overwrites oldest `front`; `push_front` overwrites newest `back`).
   - `blf_cbuf_t`: general-capacity `Boost.Circular_Buffer` with `push_back`/`push_front` overwrite, `pop_front`/`pop_back`, O(1) `at`, `set_capacity`, `array_one`/`array_two` contiguous views, and in-place O(N) `linearize()` and `rotate()`.

## Dual Distribution

1. **Single-Header-Only**: `single_header/blf.h` (`#define BLF_HEADER_ONLY` or `#define BLF_IMPLEMENTATION`)
2. **Single Linkable Shared Library**: `build/libblf.so` + `include/blf.h`

## Building & Testing

```bash
make          # Builds build/libblf.so and generates single_header/blf.h
make test     # Runs single- & multi-threaded tests against both distributions
make clean    # Removes build/
```
