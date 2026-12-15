# `bmp` — Pure C11 Port of Boost.Multiprecision (`cpp_int`)

A zero-dependency ISO C11 implementation of **Boost.Multiprecision `cpp_int`** providing arbitrary-precision signed integer arithmetic, Karatsuba multiplication, Knuth Algorithm D multi-limb division, modular exponentiation, number theory, infinite two's-complement bitwise operations, and base 2..36 formatting/parsing.

## Architecture & Feature Overview

1. **Canonical Sign-Magnitude Base-$2^{32}$ Representation (`bmp_int_t`)**
   - Little-endian `uint32_t` limbs using strictly portable ISO C11 `uint64_t` limb products and divisions (no non-standard `__int128`).
   - Canonical zero invariant (`size == 0`, `neg == false` — zero is never `-0`) enforced after every mutating operation.
   - Full aliasing support across all unary, binary, and ternary operations (e.g. `bmp_add(&a, &a, &a)`, `bmp_mul(&a, &a, &a)`, `bmp_divmod(&a, &r, &a, &b)`, `bmp_powm(&r, &r, &e, &m)`).
2. **Fast Multi-Limb Arithmetic**
   - `bmp_add`, `bmp_sub`, `bmp_neg`, `bmp_abs`: $O(n)$ multi-limb signed addition and subtraction.
   - `bmp_mul`: $O(n \cdot m)$ schoolbook multiplication for small operands with automatic crossover at `BMP_KARATSUBA_THRESHOLD` (32 limbs = 1024 bits) to $O(n^{1.585})$ Karatsuba multiplication using a single pre-allocated scratch workspace.
   - `bmp_divmod`, `bmp_div`, `bmp_mod`: C11 / C++ `cpp_int` truncating-toward-zero semantics (`q * den + r == num`, `r == 0` or `bmp_sign(r) == bmp_sign(num)`), combining an $O(n)$ single-limb fast path with **Knuth TAOCP Vol. 2 Section 4.3.1 Algorithm D** base-$2^{32}$ multi-limb division (normalization, 64-by-32 trial quotient `qhat` with 2-limb refinement, borrow detection, add-back correction, and remainder unnormalization).
3. **Exponentiation, Number Theory, Bitwise Semantics, & Fast I/O**
   - `bmp_pow_u32` & `bmp_powm`: Binary exponentiation (`0^0 == 1`) and binary modular exponentiation (`base^exp mod |mod|` returning canonical residue in `[0, |mod| - 1]`, handling negative bases and `|mod| == 1` -> `0`).
   - `bmp_gcd` & `bmp_lcm`: Euclidean GCD and overflow-free LCM (`(|a| / gcd(a, b)) * |b|`).
   - **Infinite Two's-Complement Bitwise & Shift Semantics**: `bmp_shl_bits`, `bmp_shr_bits`, `bmp_bit_and`, `bmp_bit_or`, and `bmp_bit_xor` treat negative integers according to their infinite sign-extended two's-complement bit pattern (`-x` has bits `~(x - 1)`), matching Python `int` and Boost `cpp_int` (`&`, `|`, `^`, `<<`, `>>` floor arithmetic right shift). Magnitude bit helpers (`bmp_bit_length`, `bmp_test_bit`, `bmp_set_bit`) inspect and mutate `|x|` directly.
   - `bmp_init_str`, `bmp_set_str`, `bmp_to_string`, `bmp_to_string_alloc`, `bmp_string_free`: Base 2..36 (and `base == 0` `0x`/`0b`/`0` auto-detect) chunked parsing and formatting ($10^9$ radix chunks for decimal and direct $O(n)$ bit-slice extraction for power-of-2 bases 2, 4, 8, 16, 32).
4. **Zero-Dependency Shared Allocator ABI (`booster_alloc_t`)**
   - Shares the standalone `booster_alloc_t` `(bytes, align, ctx)` callback signature so `c/container` PMR arenas plug directly into `bmp_int_t` and `bmp_to_string_alloc` without sibling `#include` dependencies.

## Dual Distribution

1. **Single-Header-Only**: `single_header/bmp.h` (`#define BMP_HEADER_ONLY` or `#define BMP_IMPLEMENTATION`, link with `-lm`)
2. **Single Linkable Shared Library**: `build/libbmp.so` + `include/bmp.h`

## Building & Testing

```bash
make          # Builds build/libbmp.so and generates single_header/bmp.h
make test     # Runs test suite against both libbmp.so and single_header/bmp.h
make clean    # Removes build/
```
