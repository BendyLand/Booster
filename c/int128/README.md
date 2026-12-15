# `bi128` — Pure C11 Port of Boost.Int128

A zero-dependency, strictly conforming ISO C11 implementation of **Boost.Int128** providing 128-bit unsigned (`bu128_t`) and two's-complement signed (`bi128_t`) integers without relying on non-standard compiler extensions.

## Architecture & Feature Overview

1. **128-Bit Value Types, Constants, & Checked Conversions (`bu128_t`, `bi128_t`)**
   - Explicit two-limb `(lo, hi)` representations with `BU128_ZERO`, `BU128_MAX`, `BI128_ZERO`, `BI128_MIN`, and `BI128_MAX`.
   - Sign/zero-extending constructors (`bu128_from_u64`, `bu128_from_i64`, `bi128_from_u64`, `bi128_from_i64`), lossless bit-reinterpretation (`bi128_from_u128`, `bu128_from_i128`), and range-checked 64-bit narrowing (`bu128_to_u64_checked`, `bi128_to_i64_checked`).
2. **Full Arithmetic, Exact Division/Modulo, & Checked Overflow Arithmetic**
   - UB-free addition, subtraction, negation, `bi128_abs` (two's-complement wrap on `BI128_MIN`), and `bi128_uabs` (exact unsigned magnitude `2^127` for `BI128_MIN`).
   - Exact 64x64 -> 128-bit `bu128_mul64` via 32-bit limb splitting plus low-128-bit `bu128_mul` and `bi128_mul`.
   - Exact 128-bit unsigned and truncating-toward-zero signed `bu128_divmod` / `bi128_divmod` (cleanly rejecting `den == 0` and signed overflow `BI128_MIN / -1` while supporting all other `BI128_MIN` operands).
   - Exact overflow-detecting arithmetic (`bu128_add_overflow`, `bu128_sub_overflow`, `bu128_mul_overflow`, `bi128_add_overflow`, `bi128_sub_overflow`, `bi128_mul_overflow`) returning `true` iff mathematical overflow occurred while storing the wrapped low-128-bit result in `*out`.
3. **Bitwise Logic, Arbitrarily-Wide Shifts, & Portable Bit Scans**
   - Full bitwise logic (`and`, `or`, `xor`, `not`) and shifts (`bu128_shl`, `bu128_shr`, `bi128_shl`, `bi128_shr`, `bi128_sar`) well-defined for all shift counts (`0..127` and `>= 128`).
   - Pure C11 `clz`, `ctz`, `popcount`, and `bu128_bit_width` (`clz(0) == 128`, `ctz(0) == 128`).
4. **Comparisons, IEEE-754 `double`, & Base 2..36 String Conversions**
   - Three-way `bu128_cmp` / `bi128_cmp`, equality, zero, and sign predicates.
   - Single-round IEEE-754 round-to-nearest-even `bu128_to_double` / `bi128_to_double` and truncating range-checked `bu128_from_double` / `bi128_from_double`.
   - Base `2..36` lowercase formatting (`bu128_to_string`, `bi128_to_string`) and base `0` (`0x`/`0b`/octal/decimal) or `2..36` overflow-checked parsing (`bu128_from_string`, `bi128_from_string`).

## Dual Distribution

1. **Single-Header-Only**: `single_header/bi128.h` (`#define BI128_HEADER_ONLY` or `#define BI128_IMPLEMENTATION`, link with `-lm`)
2. **Single Linkable Shared Library**: `build/libbi128.so` + `include/bi128.h`

## Building & Testing

```bash
make          # Builds build/libbi128.so and generates single_header/bi128.h
make test     # Runs test suite against both libbi128.so and single_header/bi128.h
make clean    # Removes build/
```
