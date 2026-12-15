# `bhash2` — Pure C11 Port of Boost.Hash2 (Unified Streaming Hash Framework)

A zero-dependency, zero-allocation ISO C11 implementation of **Boost.Hash2** combining direct stack-allocated concrete streaming hashers with a unified polymorphic `bhash2_hasher_t` vtable and endian-deterministic `hash_append` primitives.

## Architecture & Feature Overview

1. **Unified Polymorphic Hasher (`bhash2_hasher_t`) & Concrete Zero-Overhead Contexts**
   - Every algorithm exposes both direct concrete structs/functions (`init`, `update`, `result`, `reset`, `oneshot`) and a zero-allocation `bhash2_hasher_from_*` polymorphic adapter (`update`, `result_u32`, `result_u64`, `result_bytes`, `reset`).
2. **Non-Cryptographic & Keyed PRF Algorithms**
   - **FNV-1a**: `bhash2_fnv1a32_t` (32-bit) and `bhash2_fnv1a64_t` (64-bit), seeded and unseeded.
   - **xxHash**: `bhash2_xxh32_t` (`XXH32`, 16-byte stripe accumulators) and `bhash2_xxh64_t` (`XXH64`, 32-byte stripe accumulators) matching official Yann Collet test vectors.
   - **SipHash**: `bhash2_siphash_t` supporting both **SipHash-2-4** and **SipHash-1-3** with 128-bit keys (`uint8_t[16]` or `(k0, k1)`), verified against Aumasson & Bernstein's 64-entry reference table.
3. **Cryptographic Digests & Keyed MACs**
   - **SHA-2 (NIST FIPS 180-4)**: `bhash2_sha256_t` (32-byte digest) and `bhash2_sha512_t` (64-byte digest, 128-bit bit counter).
   - **HMAC (RFC 4231 / `boost::hash2::hmac`)**: `bhash2_hmac_sha256_t` and `bhash2_hmac_sha512_t` with precomputed inner/outer midstates for $O(1)$ `reset()`.
4. **Endian-Deterministic `hash_append` (`bhash2_append_*`)**
   - Canonical little-endian serialization for `bool`, `u8`, `u16`, `u32`, `u64`, `i8`, `i16`, `i32`, `i64`, `f32`, `f64` (with `-0.0 == +0.0` canonicalization per Boost.Hash2), `bytes`, length-framed `sized_bytes`, and `str`.

## Dual Distribution

1. **Single-Header-Only**: `single_header/bhash2.h` (`#define BHASH2_HEADER_ONLY` or `#define BHASH2_IMPLEMENTATION`)
2. **Single Linkable Shared Library**: `build/libbhash2.so` + `include/bhash2.h`

## Building & Testing

```bash
make          # Builds build/libbhash2.so and generates single_header/bhash2.h
make test     # Runs test suite against both libbhash2.so and single_header/bhash2.h
make clean    # Removes build/
```
