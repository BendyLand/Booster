# `bcbuf` — Pure C11 Port of Boost.Circular_Buffer + Virtual-Memory Mirrored Ring

A zero-dependency ISO C11 (+ Linux/POSIX `mmap` & `memfd_create`) implementation of **Boost.Circular_Buffer** pairing a generic typed overwriting ring buffer (`bcbuf_ring_t`) with a hardware page-table mirrored zero-copy byte ring (`bcbuf_vring_t`).

## Architecture & Feature Overview

1. **Generic Typed Overwriting Ring Buffer (`bcbuf_ring_t` = `boost::circular_buffer<T>`)**
   - Fixed-capacity overwriting semantics: `push_back` overwrites `front` when full; `push_front` overwrites `back` when full.
   - Full `Boost.Circular_Buffer` surface: `init`, `destroy`, `clear`, `size`, `capacity`, `reserve` (`capacity - size`), `empty`, `full`, `pop_back`, `pop_front`, `at`, `front`, `back`.
   - Split & linearized array access: `array_one`, `array_two`, `is_linearized`, zero-allocation O(N) in-place 3-reversal `linearize`, `rotate` (O(1) when full), `set_capacity` (front-preserving), and `rset_capacity` (back-preserving).
   - Pluggable custom allocator support via the shared `booster_alloc_t` ABI.
2. **Virtual-Memory Mirrored Byte Ring (`bcbuf_vring_t`)**
   - Allocates an anonymous shared-memory backing descriptor via `memfd_create` (with unlinked `/dev/shm` fallback) and maps two identical `MAP_SHARED | MAP_FIXED` views back-to-back inside a single `2 * capacity` `MAP_ANONYMOUS` virtual address reservation.
   - Exposes `bcbuf_vring_write_ptr` / `bcbuf_vring_commit_write` and `bcbuf_vring_read_ptr` / `bcbuf_vring_consume_read` so writers and parsers always see a single contiguous slice across physical wrap-around boundaries without split `memcpy`s or bounce buffers.

## Dual Distribution

1. **Single-Header-Only**: `single_header/bcbuf.h` (`#define BCBUF_HEADER_ONLY` or `#define BCBUF_IMPLEMENTATION`)
2. **Single Linkable Shared Library**: `build/libbcbuf.so` + `include/bcbuf.h`

## Building & Testing

```bash
make          # Builds build/libbcbuf.so and generates single_header/bcbuf.h
make test     # Runs test suite against both libbcbuf.so and single_header/bcbuf.h
make clean    # Removes build/
```
