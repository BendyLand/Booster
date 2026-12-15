# `bcharconv` — Pure C11 Port of Boost.Charconv

A zero-dependency, zero-allocation, locale-independent ISO C11 implementation of **Boost.Charconv** (`to_chars` and `from_chars`) for signed/unsigned integers (`8`..`64` bits across bases `2..36`) and IEEE-754 `float` / `double`.

## Architecture & Feature Overview

1. **Exact Integer `to_chars` & `from_chars` (`i8`, `u8`, `i16`, `u16`, `i32`, `u32`, `i64`, `u64`)**
   - Supports every radix in `2..36` without NUL-termination side effects.
   - Strict C++17 / Boost.Charconv `from_chars` grammar: rejects leading whitespace and leading `+`, leaves `*out_value` untouched on `BCHARCONV_INVALID_ARGUMENT` or `BCHARCONV_RESULT_OUT_OF_RANGE`, and handles `INT8_MIN`..`INT64_MIN` and `UINT64_MAX` boundaries without UB.
   - C11 `_Generic` convenience macros `BCHARCONV_TO_CHARS_INT` and `BCHARCONV_FROM_CHARS_INT`.
2. **Shortest Round-Trip & Arbitrary-Precision IEEE-754 `to_chars` (`f32` & `f64`)**
   - Shortest exact round-trip formatting (`bcharconv_to_chars_f64`, `bcharconv_to_chars_f32`, and `*_fmt`) powered by Raffaello Giulietti's 128-bit **Schubfach** interval scaling algorithm.
   - Arbitrary-precision `FIXED`, `SCIENTIFIC`, `GENERAL`, and `HEX` formatting (`*_prec`) computed via exact stack-only High-Precision Decimal (HPD) round-to-nearest-even — completely immune to process `LC_NUMERIC` locale settings (`setlocale(LC_ALL, "de_DE.UTF-8")` has zero effect).
3. **Fast & Exact Locale-Independent IEEE-754 `from_chars` (`f32` & `f64`)**
   - Fast **Eisel-Lemire** 64x64->128 mantissa scaling using a precomputed normalized 128-bit `5^q` table (`q` in `[-348, +348]`), backed by exact stack-only HPD decimal-shift rounding for halfway ties, subnormals, and multi-hundred-digit inputs.
   - Supports `FIXED`, `SCIENTIFIC`, `GENERAL`, and `HEX` formats, negative zero, subnormals, `inf`/`infinity`, and `nan`/`nan(...)`, reporting `BCHARCONV_RESULT_OUT_OF_RANGE` on overflow and underflow-to-zero.

## Dual Distribution

1. **Single-Header-Only**: `single_header/bcharconv.h` (`#define BCHARCONV_HEADER_ONLY` or `#define BCHARCONV_IMPLEMENTATION`)
2. **Single Linkable Shared Library**: `build/libbcharconv.so` + `include/bcharconv.h`

## Building & Testing

```bash
make          # Builds build/libbcharconv.so and generates single_header/bcharconv.h
make test     # Runs test suite against both libbcharconv.so and single_header/bcharconv.h
make clean    # Removes build/
```
