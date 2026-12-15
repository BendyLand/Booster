/*
 * bmp.h - Pure C11 Port of Boost.Multiprecision (`cpp_int`)
 *
 * Zero-dependency ISO C11 arbitrary-precision signed integer library sharing
 * only the common `booster_alloc_t` callback struct signature:
 *   1. Sign-Magnitude Base-2^32 Representation (`bmp_int_t`):
 *      - Little-endian `uint32_t` limbs, canonical zero (`size == 0`,
 *        `neg == false` -- never `-0`), full operand/output aliasing safety.
 *   2. Fast Multi-Limb Arithmetic:
 *      - O(n) addition, subtraction, negation, absolute value.
 *      - O(n * m) schoolbook multiplication with automatic crossover to
 *        O(n^1.585) Karatsuba multiplication at 32 limbs (1024 bits).
 *      - C11/C++ truncating-toward-zero division & remainder (`q * den + r == num`),
 *        combining fast O(n) single-limb division with Knuth TAOCP Vol. 2
 *        Section 4.3.1 Algorithm D multi-limb division.
 *   3. Exponentiation, Number Theory, Bitwise Ops, & Fast String I/O:
 *      - Binary exponentiation (`bmp_pow_u32`) and modular exponentiation
 *        (`bmp_powm`, canonical residue in `[0, |mod| - 1]`).
 *      - Euclidean `bmp_gcd` and overflow-free `bmp_lcm`.
 *      - Infinite-precision two's-complement bitwise & shift operations
 *        (`bmp_shl_bits`, `bmp_shr_bits`, `bmp_bit_and`, `bmp_bit_or`,
 *        `bmp_bit_xor`), matching Python `int` and Boost `cpp_int` `& | ^`.
 *      - Base 2..36 parsing (`bmp_init_str`, `bmp_set_str`, `base == 0`
 *        auto-detection) and chunked formatting (`bmp_to_string`,
 *        `bmp_to_string_alloc`, `bmp_string_free`).
 */

#ifndef BMP_H_INCLUDED
#define BMP_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BMP_API
#  if defined(BMP_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BMP_API static __attribute__((unused))
#    else
#      define BMP_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BMP_SHARED_BUILD)
#      define BMP_API __declspec(dllexport)
#    elif defined(BMP_SHARED)
#      define BMP_API __declspec(dllimport)
#    else
#      define BMP_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BMP_API __attribute__((visibility("default")))
#  else
#    define BMP_API
#  endif
#endif

/* -------------------------------------------------------------------------
 * Shared Zero-Dependency Allocator Callback Struct (`booster_alloc_t`)
 * ------------------------------------------------------------------------- */
#ifndef BOOSTER_ALLOC_T_DEFINED
#define BOOSTER_ALLOC_T_DEFINED
typedef struct booster_alloc {
    void *(*alloc_fn)(size_t bytes, size_t align, void *ctx);
    void  (*free_fn)(void *ptr, size_t bytes, size_t align, void *ctx);
    void *ctx;
} booster_alloc_t;
#endif

typedef booster_alloc_t bmp_alloc_t;

BMP_API bmp_alloc_t *bmp_default_alloc(void);

/* -------------------------------------------------------------------------
 * Error Codes
 * ------------------------------------------------------------------------- */
typedef enum bmp_err {
    BMP_OK = 0,
    BMP_ERR_INVALID_ARG,
    BMP_ERR_OOM,
    BMP_ERR_DIV_BY_ZERO,
    BMP_ERR_PARSE,
    BMP_ERR_BUFFER_TOO_SMALL,
    BMP_ERR_NEGATIVE_EXP,
    BMP_ERR_OUT_OF_RANGE
} bmp_err_t;

BMP_API const char *bmp_err_str(bmp_err_t err);

/* -------------------------------------------------------------------------
 * Arbitrary-Precision Integer (`bmp_int_t` = `boost::multiprecision::cpp_int`)
 *
 * Invariants:
 *   - `limbs[0 .. size - 1]` stores the magnitude in little-endian base 2^32.
 *   - When the value is 0, `size == 0` and `neg == false` (zero is never -0).
 *   - When `size > 0`, the most-significant limb `limbs[size - 1]` is non-zero.
 * ------------------------------------------------------------------------- */
#define BMP_KARATSUBA_THRESHOLD 32u

typedef struct bmp_int {
    uint32_t    *limbs;
    size_t       size;
    size_t       cap;
    bool         neg;
    bmp_alloc_t *alloc;
} bmp_int_t;

/* -------------------------------------------------------------------------
 * 1. Lifecycle, Assignment, & 64-Bit Conversions
 * ------------------------------------------------------------------------- */
BMP_API bmp_err_t bmp_init(bmp_int_t *x, bmp_alloc_t *alloc);
BMP_API bmp_err_t bmp_init_i64(bmp_int_t *x, int64_t val, bmp_alloc_t *alloc);
BMP_API bmp_err_t bmp_init_u64(bmp_int_t *x, uint64_t val, bmp_alloc_t *alloc);
BMP_API bmp_err_t bmp_init_str(bmp_int_t *x, const char *str, int base, bmp_alloc_t *alloc);

BMP_API bmp_err_t bmp_set_i64(bmp_int_t *x, int64_t val);
BMP_API bmp_err_t bmp_set_u64(bmp_int_t *x, uint64_t val);
BMP_API bmp_err_t bmp_set_str(bmp_int_t *x, const char *str, int base);

BMP_API bmp_err_t bmp_copy(bmp_int_t *dst, const bmp_int_t *src);
BMP_API void      bmp_swap(bmp_int_t *a, bmp_int_t *b);
BMP_API void      bmp_destroy(bmp_int_t *x);

BMP_API bmp_err_t bmp_to_i64(const bmp_int_t *x, int64_t *out);
BMP_API bmp_err_t bmp_to_u64(const bmp_int_t *x, uint64_t *out);

/* -------------------------------------------------------------------------
 * 2. Comparisons & Magnitude Bit Inspection / Mutation
 * ------------------------------------------------------------------------- */
BMP_API int    bmp_cmp(const bmp_int_t *a, const bmp_int_t *b);
BMP_API int    bmp_cmp_abs(const bmp_int_t *a, const bmp_int_t *b);
BMP_API int    bmp_cmp_i64(const bmp_int_t *a, int64_t b);
BMP_API bool   bmp_is_zero(const bmp_int_t *x);
BMP_API int    bmp_sign(const bmp_int_t *x);

/* Magnitude bit inspection and mutation (operates on |x|; 0 has bit_length 0). */
BMP_API size_t    bmp_bit_length(const bmp_int_t *x);
BMP_API bool      bmp_test_bit(const bmp_int_t *x, size_t bit_idx);
BMP_API bmp_err_t bmp_set_bit(bmp_int_t *x, size_t bit_idx, bool val);

/* -------------------------------------------------------------------------
 * 3. Arithmetic Operations (Full Aliasing Support)
 *
 * `bmp_divmod`, `bmp_div`, and `bmp_mod` follow C11 / C++ `cpp_int`
 * truncating-toward-zero division semantics:
 *   `q * den + r == num`, where `r == 0` or `bmp_sign(r) == bmp_sign(num)`.
 *   Either `q` or `r` (but not both) may be NULL in `bmp_divmod`.
 * ------------------------------------------------------------------------- */
BMP_API bmp_err_t bmp_add(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b);
BMP_API bmp_err_t bmp_sub(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b);
BMP_API bmp_err_t bmp_neg(bmp_int_t *dst, const bmp_int_t *a);
BMP_API bmp_err_t bmp_abs(bmp_int_t *dst, const bmp_int_t *a);

BMP_API bmp_err_t bmp_mul(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b);

BMP_API bmp_err_t bmp_divmod(
    bmp_int_t       *q,
    bmp_int_t       *r,
    const bmp_int_t *num,
    const bmp_int_t *den
);
BMP_API bmp_err_t bmp_div(bmp_int_t *q, const bmp_int_t *num, const bmp_int_t *den);
BMP_API bmp_err_t bmp_mod(bmp_int_t *r, const bmp_int_t *num, const bmp_int_t *den);

/* -------------------------------------------------------------------------
 * 4. Exponentiation & Number Theory
 *
 * - `bmp_pow_u32`: `0^0 == 1`.
 * - `bmp_powm`: computes `base^exp mod |mod|` as a canonical non-negative
 *   residue in `[0, |mod| - 1]`. Negative `base` is reduced modulo `|mod|`
 *   into `[0, |mod| - 1]` first. Returns `BMP_ERR_DIV_BY_ZERO` if `mod == 0`,
 *   `BMP_ERR_NEGATIVE_EXP` if `exp < 0`, and `0` when `|mod| == 1`.
 * - `bmp_gcd` / `bmp_lcm`: always non-negative (`gcd(0, 0) == 0`,
 *   `lcm(a, 0) == 0`).
 * ------------------------------------------------------------------------- */
BMP_API bmp_err_t bmp_pow_u32(bmp_int_t *dst, const bmp_int_t *base, uint32_t exp);
BMP_API bmp_err_t bmp_powm(
    bmp_int_t       *dst,
    const bmp_int_t *base,
    const bmp_int_t *exp,
    const bmp_int_t *mod
);
BMP_API bmp_err_t bmp_gcd(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b);
BMP_API bmp_err_t bmp_lcm(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b);

/* -------------------------------------------------------------------------
 * 5. Bitwise & Shift Operations (Infinite Two's-Complement Semantics)
 *
 * All bitwise and shift operations treat negative integers according to their
 * infinite-precision two's-complement representation (matching Python `int`
 * and Boost.Multiprecision `cpp_int` `&`, `|`, `^`, `<<`, `>>`):
 *   - `bmp_shl_bits(dst, src, bits)`: `src * 2^bits` (preserves sign of `src`).
 *   - `bmp_shr_bits(dst, src, bits)`: arithmetic floor right shift
 *     `floor(src / 2^bits)` (e.g., `(-7) >> 2 == -2`, `(-1) >> 100 == -1`).
 *   - `bmp_bit_and`, `bmp_bit_or`, `bmp_bit_xor`: infinite sign-extended
 *     two's-complement `&`, `|`, `^` (where `-x` has bits `~(x - 1)`).
 * ------------------------------------------------------------------------- */
BMP_API bmp_err_t bmp_shl_bits(bmp_int_t *dst, const bmp_int_t *src, size_t bits);
BMP_API bmp_err_t bmp_shr_bits(bmp_int_t *dst, const bmp_int_t *src, size_t bits);
BMP_API bmp_err_t bmp_bit_and(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b);
BMP_API bmp_err_t bmp_bit_or(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b);
BMP_API bmp_err_t bmp_bit_xor(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b);

/* -------------------------------------------------------------------------
 * 6. String Formatting (`base` in `2..36`, lowercase `0-9a-z`)
 *
 * - `bmp_to_string`: writes NUL-terminated string into `buf[0 .. buf_cap - 1]`.
 *   Always stores the required string length (excluding `'\0'`) in
 *   `*opt_out_len` when `opt_out_len != NULL`. If `buf_cap < len + 1`
 *   (including length queries with `buf == NULL && buf_cap == 0`), returns
 *   `BMP_ERR_BUFFER_TOO_SMALL` with `*opt_out_len` set to `len`.
 * - `bmp_to_string_alloc`: allocates an exact-sized NUL-terminated buffer via
 *   `alloc` (or `x->alloc` / `bmp_default_alloc()` if `alloc == NULL`). Free
 *   the returned buffer with `bmp_string_free(str, alloc)`.
 * ------------------------------------------------------------------------- */
BMP_API bmp_err_t bmp_to_string(
    const bmp_int_t *x,
    int              base,
    char            *buf,
    size_t           buf_cap,
    size_t          *opt_out_len
);

BMP_API char *bmp_to_string_alloc(
    const bmp_int_t *x,
    int              base,
    bmp_alloc_t     *alloc,
    size_t          *opt_out_len
);

BMP_API void bmp_string_free(char *str, bmp_alloc_t *alloc);

#ifdef __cplusplus
}
#endif

#endif /* BMP_H_INCLUDED */
