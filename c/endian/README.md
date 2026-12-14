# Boost.Endian in Pure C11 (`bendian`)

A self-contained ISO C11 port of **Boost.Endian** (`boost::endian`) providing strict-aliasing-safe, alignment-agnostic big-endian and little-endian wire primitives for binary protocols and file headers.

## Features

- **Unaligned 16 / 24 / 32 / 64-Bit Load & Store**: Big-endian and little-endian unsigned (`u16`, `u24`, `u32`, `u64`) and two's-complement signed (`i16`, sign-extending `i24`, `i32`, `i64`) helpers plus IEEE-754 `f32`/`f64` load/store at arbitrary byte offsets.
- **Byte Reversal & Conditional Native Conversion**: `bendian_reverse_u16/u24/u32/u64`, `bendian_reverse_i16/i32/i64`, and `bendian_native_to_be_*` / `bendian_native_to_le_*` / `bendian_be_to_native_*` / `bendian_le_to_native_*`.
- **1-Byte-Aligned Wire Buffer Structs**: `bendian_be_u{16,24,32,64}_buf_t`, `bendian_le_u{16,24,32,64}_buf_t`, and signed equivalents for zero-padding protocol headers in pure ISO C11 without `#pragma pack`.

## Building & Testing

```bash
make          # Builds build/libbendian.so and generates single_header/bendian.h
make test     # Runs test suite against both shared library and single-header
```
