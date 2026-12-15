/*
 * single_header/bmp.h - Single-Header Pure C11 Boost.Multiprecision (cpp_int) Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -lm):
 *     In ONE .c file before including this header:
 *       #define BMP_IMPLEMENTATION
 *       #include "bmp.h"
 *     In all other files:
 *       #include "bmp.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -lm):
 *       #define BMP_HEADER_ONLY
 *       #include "bmp.h"
 */
#ifdef BMP_HEADER_ONLY
#  ifndef BMP_STATIC
#    define BMP_STATIC
#  endif
#  ifndef BMP_IMPLEMENTATION
#    define BMP_IMPLEMENTATION
#  endif
#endif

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

#ifdef BMP_IMPLEMENTATION
#ifndef BMP_IMPLEMENTATION_INCLUDED
#define BMP_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BMP_AMALGAMATED 1

/* --- Begin bmp_internal.h --- */
/*
 * bmp_internal.h - Internal limb helpers and memory management for Boost.Multiprecision C port
 */

#ifndef BMP_INTERNAL_H_INCLUDED
#define BMP_INTERNAL_H_INCLUDED

#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef BMP_INTERNAL
#  if defined(BMP_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BMP_INTERNAL static __attribute__((unused))
#    else
#      define BMP_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BMP_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BMP_INTERNAL
#  endif
#endif

#define BMP_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)
#define BMP_LIMB_BASE     0x100000000ULL

static inline bmp_alloc_t *bmp_resolve_alloc(bmp_alloc_t *a) {
    return a ? a : bmp_default_alloc();
}

static inline void *bmp_raw_alloc(bmp_alloc_t *a, size_t bytes) {
    bmp_alloc_t *ra = bmp_resolve_alloc(a);
    if (bytes == 0) bytes = 1u;
    return ra->alloc_fn(bytes, BMP_DEFAULT_ALIGN, ra->ctx);
}

static inline void bmp_raw_free(bmp_alloc_t *a, void *ptr, size_t bytes) {
    bmp_alloc_t *ra = bmp_resolve_alloc(a);
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    ra->free_fn(ptr, bytes, BMP_DEFAULT_ALIGN, ra->ctx);
}

static inline void bmp_normalize(bmp_int_t *x) {
    while (x->size > 0 && x->limbs[x->size - 1u] == 0u) {
        x->size--;
    }
    if (x->size == 0) {
        x->neg = false;
    }
}

static inline uint32_t bmp_clz32(uint32_t v) {
    if (v == 0u) return 32u;
#if defined(__GNUC__) || defined(__clang__)
    return (uint32_t)__builtin_clz(v);
#else
    uint32_t n = 0u;
    if ((v & 0xFFFF0000u) == 0u) { n += 16u; v <<= 16u; }
    if ((v & 0xFF000000u) == 0u) { n += 8u;  v <<= 8u;  }
    if ((v & 0xF0000000u) == 0u) { n += 4u;  v <<= 4u;  }
    if ((v & 0xC0000000u) == 0u) { n += 2u;  v <<= 2u;  }
    if ((v & 0x80000000u) == 0u) { n += 1u; }
    return n;
#endif
}

/* Move temporary `tmp` value into `dst`, keeping `dst`'s allocator if they
 * match, or copying limbs into `dst->alloc` if `tmp` used a different alloc. */
static inline bmp_err_t bmp_replace_with_temp(bmp_int_t *dst, bmp_int_t *tmp) {
    bmp_alloc_t *dst_alloc = bmp_resolve_alloc(dst->alloc);
    bmp_alloc_t *tmp_alloc = bmp_resolve_alloc(tmp->alloc);
    if (dst_alloc == tmp_alloc) {
        bmp_swap(dst, tmp);
        dst->alloc = dst_alloc;
        bmp_destroy(tmp);
        return BMP_OK;
    }
    bmp_err_t err = bmp_copy(dst, tmp);
    bmp_destroy(tmp);
    return err;
}

BMP_INTERNAL bmp_err_t bmp_reserve_limbs(bmp_int_t *x, size_t min_cap);

/* Raw unsigned limb comparisons & arithmetic helpers shared across TUs */
BMP_INTERNAL int bmp_limbs_cmp(const uint32_t *a, size_t an, const uint32_t *b, size_t bn);
BMP_INTERNAL size_t bmp_limbs_add(uint32_t *out, const uint32_t *a, size_t an, const uint32_t *b, size_t bn);
BMP_INTERNAL size_t bmp_limbs_sub(uint32_t *out, const uint32_t *a, size_t an, const uint32_t *b, size_t bn);
BMP_INTERNAL uint32_t bmp_limbs_div_u32_inplace(uint32_t *limbs, size_t *io_size, uint32_t div);

#endif /* BMP_INTERNAL_H_INCLUDED */
/* --- End bmp_internal.h --- */

/* --- Begin bmp_core.c --- */
/*
 * bmp_core.c - Allocator, lifecycle, string parsing, comparisons, and bit inspection
 */


/* -------------------------------------------------------------------------
 * Default Allocator & Error Strings
 * ------------------------------------------------------------------------- */
static void *bmp_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0) bytes = 1u;
    if (align <= 16u) return malloc(bytes);
    if ((align & (align - 1u)) != 0u) {
        size_t p = 16u;
        while (p < align) p <<= 1u;
        align = p;
    }
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) return NULL;
    uintptr_t start = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    return (void *)aligned;
}

static void bmp_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) return;
    if (align <= 16u) free(ptr);
    else              free(((void **)ptr)[-1]);
}

static bmp_alloc_t bmp_g_default_alloc = {
    bmp_default_alloc_fn,
    bmp_default_free_fn,
    NULL
};

BMP_API bmp_alloc_t *bmp_default_alloc(void) {
    return &bmp_g_default_alloc;
}

BMP_API const char *bmp_err_str(bmp_err_t err) {
    switch (err) {
        case BMP_OK:                   return "ok";
        case BMP_ERR_INVALID_ARG:      return "invalid argument";
        case BMP_ERR_OOM:              return "out of memory";
        case BMP_ERR_DIV_BY_ZERO:      return "division by zero";
        case BMP_ERR_PARSE:            return "invalid integer string";
        case BMP_ERR_BUFFER_TOO_SMALL: return "output buffer too small";
        case BMP_ERR_NEGATIVE_EXP:     return "negative exponent not allowed";
        case BMP_ERR_OUT_OF_RANGE:     return "value out of target integer range";
        default:                       return "error";
    }
}

/* -------------------------------------------------------------------------
 * Internal Capacity & Limb Helpers
 * ------------------------------------------------------------------------- */
BMP_INTERNAL bmp_err_t bmp_reserve_limbs(bmp_int_t *x, size_t min_cap) {
    x->alloc = bmp_resolve_alloc(x->alloc);
    if (min_cap <= x->cap) return BMP_OK;
    if (min_cap > SIZE_MAX / sizeof(uint32_t)) return BMP_ERR_OOM;

    size_t ncap = (x->cap == 0) ? 4u : x->cap;
    while (ncap < min_cap) {
        if (ncap > (SIZE_MAX / sizeof(uint32_t)) / 2u) {
            ncap = min_cap;
            break;
        }
        ncap *= 2u;
    }

    uint32_t *nlimbs = (uint32_t *)bmp_raw_alloc(x->alloc, ncap * sizeof(uint32_t));
    if (!nlimbs) return BMP_ERR_OOM;

    if (x->size > 0 && x->limbs) {
        memcpy(nlimbs, x->limbs, x->size * sizeof(uint32_t));
    }
    if (x->limbs) {
        bmp_raw_free(x->alloc, x->limbs, x->cap * sizeof(uint32_t));
    }
    x->limbs = nlimbs;
    x->cap   = ncap;
    return BMP_OK;
}

BMP_INTERNAL int bmp_limbs_cmp(const uint32_t *a, size_t an, const uint32_t *b, size_t bn) {
    while (an > 0 && a[an - 1u] == 0u) an--;
    while (bn > 0 && b[bn - 1u] == 0u) bn--;
    if (an != bn) return (an < bn) ? -1 : 1;
    size_t i = an;
    while (i-- > 0) {
        if (a[i] != b[i]) return (a[i] < b[i]) ? -1 : 1;
    }
    return 0;
}

/* -------------------------------------------------------------------------
 * 1. Lifecycle, Assignment, & 64-Bit Conversions
 * ------------------------------------------------------------------------- */
BMP_API bmp_err_t bmp_init(bmp_int_t *x, bmp_alloc_t *alloc) {
    if (!x) return BMP_ERR_INVALID_ARG;
    x->limbs = NULL;
    x->size  = 0;
    x->cap   = 0;
    x->neg   = false;
    x->alloc = bmp_resolve_alloc(alloc);
    return BMP_OK;
}

BMP_API bmp_err_t bmp_set_u64(bmp_int_t *x, uint64_t val) {
    if (!x) return BMP_ERR_INVALID_ARG;
    x->alloc = bmp_resolve_alloc(x->alloc);
    if (val == 0ULL) {
        x->size = 0;
        x->neg  = false;
        return BMP_OK;
    }
    size_t needed = (val > 0xFFFFFFFFULL) ? 2u : 1u;
    bmp_err_t err = bmp_reserve_limbs(x, needed);
    if (err != BMP_OK) return err;
    x->limbs[0] = (uint32_t)(val & 0xFFFFFFFFULL);
    if (needed == 2u) {
        x->limbs[1] = (uint32_t)(val >> 32);
    }
    x->size = needed;
    x->neg  = false;
    return BMP_OK;
}

BMP_API bmp_err_t bmp_set_i64(bmp_int_t *x, int64_t val) {
    if (!x) return BMP_ERR_INVALID_ARG;
    bool is_neg = (val < 0);
    uint64_t mag = is_neg ? (0ULL - (uint64_t)val) : (uint64_t)val;
    bmp_err_t err = bmp_set_u64(x, mag);
    if (err != BMP_OK) return err;
    x->neg = (x->size > 0) ? is_neg : false;
    return BMP_OK;
}

BMP_API bmp_err_t bmp_init_u64(bmp_int_t *x, uint64_t val, bmp_alloc_t *alloc) {
    bmp_err_t err = bmp_init(x, alloc);
    if (err != BMP_OK) return err;
    return bmp_set_u64(x, val);
}

BMP_API bmp_err_t bmp_init_i64(bmp_int_t *x, int64_t val, bmp_alloc_t *alloc) {
    bmp_err_t err = bmp_init(x, alloc);
    if (err != BMP_OK) return err;
    return bmp_set_i64(x, val);
}

static bool bmp_is_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

static int bmp_digit_value(unsigned char c) {
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 'a' && c <= 'z') return 10 + (int)(c - 'a');
    if (c >= 'A' && c <= 'Z') return 10 + (int)(c - 'A');
    return -1;
}

static bmp_err_t bmp_mul_add_u32(bmp_int_t *x, uint32_t mult, uint32_t addend) {
    uint64_t carry = (uint64_t)addend;
    for (size_t i = 0; i < x->size; ++i) {
        uint64_t cur = (uint64_t)x->limbs[i] * (uint64_t)mult + carry;
        x->limbs[i] = (uint32_t)cur;
        carry = cur >> 32;
    }
    if (carry > 0ULL) {
        bmp_err_t err = bmp_reserve_limbs(x, x->size + 1u);
        if (err != BMP_OK) return err;
        x->limbs[x->size++] = (uint32_t)carry;
    }
    bmp_normalize(x);
    return BMP_OK;
}

BMP_API bmp_err_t bmp_set_str(bmp_int_t *x, const char *str, int base) {
    if (!x || !str) return BMP_ERR_INVALID_ARG;
    if (base != 0 && (base < 2 || base > 36)) return BMP_ERR_INVALID_ARG;
    x->alloc = bmp_resolve_alloc(x->alloc);

    const char *p = str;
    while (bmp_is_space((unsigned char)*p)) {
        p++;
    }

    bool is_neg = false;
    if (*p == '+' || *p == '-') {
        is_neg = (*p == '-');
        p++;
    }

    if (*p == '\0') return BMP_ERR_PARSE;

    int actual_base = base;
    if (actual_base == 0) {
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
            actual_base = 16;
            p += 2;
        } else if (p[0] == '0' && (p[1] == 'b' || p[1] == 'B')) {
            actual_base = 2;
            p += 2;
        } else if (p[0] == '0') {
            actual_base = 8;
        } else {
            actual_base = 10;
        }
    } else if (actual_base == 16 && p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        p += 2;
    } else if (actual_base == 2 && p[0] == '0' && (p[1] == 'b' || p[1] == 'B')) {
        p += 2;
    }

    int first_d = bmp_digit_value((unsigned char)*p);
    if (first_d < 0 || first_d >= actual_base) {
        return BMP_ERR_PARSE;
    }

    /* Compute maximum digits per uint32_t batch: actual_base^batch_max <= 2^32 - 1 */
    size_t batch_max = 1u;
    uint64_t max_mult = (uint64_t)actual_base;
    while (max_mult * (uint64_t)actual_base <= 0xFFFFFFFFULL) {
        max_mult *= (uint64_t)actual_base;
        batch_max++;
    }

    bmp_int_t tmp;
    bmp_init(&tmp, x->alloc);

    while (*p != '\0') {
        uint32_t chunk_val  = 0u;
        uint32_t chunk_mult = 1u;
        size_t   count      = 0u;

        while (*p != '\0' && count < batch_max) {
            int d = bmp_digit_value((unsigned char)*p);
            if (d < 0 || d >= actual_base) {
                bmp_destroy(&tmp);
                return BMP_ERR_PARSE;
            }
            chunk_val  = chunk_val * (uint32_t)actual_base + (uint32_t)d;
            chunk_mult = chunk_mult * (uint32_t)actual_base;
            count++;
            p++;
        }

        bmp_err_t err = bmp_mul_add_u32(&tmp, chunk_mult, chunk_val);
        if (err != BMP_OK) {
            bmp_destroy(&tmp);
            return err;
        }
    }

    tmp.neg = (tmp.size > 0) ? is_neg : false;
    bmp_normalize(&tmp);
    return bmp_replace_with_temp(x, &tmp);
}

BMP_API bmp_err_t bmp_init_str(bmp_int_t *x, const char *str, int base, bmp_alloc_t *alloc) {
    bmp_err_t err = bmp_init(x, alloc);
    if (err != BMP_OK) return err;
    return bmp_set_str(x, str, base);
}

BMP_API bmp_err_t bmp_copy(bmp_int_t *dst, const bmp_int_t *src) {
    if (!dst || !src) return BMP_ERR_INVALID_ARG;
    dst->alloc = bmp_resolve_alloc(dst->alloc);
    if (dst == src) return BMP_OK;
    if (src->size == 0) {
        dst->size = 0;
        dst->neg  = false;
        return BMP_OK;
    }
    bmp_err_t err = bmp_reserve_limbs(dst, src->size);
    if (err != BMP_OK) return err;
    memcpy(dst->limbs, src->limbs, src->size * sizeof(uint32_t));
    dst->size = src->size;
    dst->neg  = src->neg;
    bmp_normalize(dst);
    return BMP_OK;
}

BMP_API void bmp_swap(bmp_int_t *a, bmp_int_t *b) {
    if (!a || !b || a == b) return;
    bmp_int_t tmp = *a;
    *a = *b;
    *b = tmp;
}

BMP_API void bmp_destroy(bmp_int_t *x) {
    if (!x) return;
    bmp_alloc_t *a = bmp_resolve_alloc(x->alloc);
    if (x->limbs) {
        bmp_raw_free(a, x->limbs, x->cap * sizeof(uint32_t));
    }
    x->limbs = NULL;
    x->size  = 0;
    x->cap   = 0;
    x->neg   = false;
}

BMP_API bmp_err_t bmp_to_u64(const bmp_int_t *x, uint64_t *out) {
    if (!x || !out) return BMP_ERR_INVALID_ARG;
    if (x->size == 0) {
        *out = 0ULL;
        return BMP_OK;
    }
    if (x->neg || x->size > 2u) {
        return BMP_ERR_OUT_OF_RANGE;
    }
    uint64_t v = (uint64_t)x->limbs[0];
    if (x->size == 2u) {
        v |= ((uint64_t)x->limbs[1] << 32);
    }
    *out = v;
    return BMP_OK;
}

BMP_API bmp_err_t bmp_to_i64(const bmp_int_t *x, int64_t *out) {
    if (!x || !out) return BMP_ERR_INVALID_ARG;
    if (x->size == 0) {
        *out = 0;
        return BMP_OK;
    }
    if (x->size > 2u) {
        return BMP_ERR_OUT_OF_RANGE;
    }
    uint64_t mag = (uint64_t)x->limbs[0];
    if (x->size == 2u) {
        mag |= ((uint64_t)x->limbs[1] << 32);
    }
    if (!x->neg) {
        if (mag > (uint64_t)INT64_MAX) return BMP_ERR_OUT_OF_RANGE;
        *out = (int64_t)mag;
        return BMP_OK;
    }
    uint64_t max_neg = (uint64_t)INT64_MAX + 1ULL;
    if (mag > max_neg) return BMP_ERR_OUT_OF_RANGE;
    if (mag == max_neg) {
        *out = INT64_MIN;
    } else {
        *out = -(int64_t)mag;
    }
    return BMP_OK;
}

/* -------------------------------------------------------------------------
 * 2. Comparisons & Magnitude Bit Inspection / Mutation
 * ------------------------------------------------------------------------- */
BMP_API bool bmp_is_zero(const bmp_int_t *x) {
    return !x || (x->size == 0);
}

BMP_API int bmp_sign(const bmp_int_t *x) {
    if (!x || x->size == 0) return 0;
    return x->neg ? -1 : 1;
}

BMP_API int bmp_cmp_abs(const bmp_int_t *a, const bmp_int_t *b) {
    size_t an = a ? a->size : 0u;
    size_t bn = b ? b->size : 0u;
    const uint32_t *al = (a && an > 0) ? a->limbs : NULL;
    const uint32_t *bl = (b && bn > 0) ? b->limbs : NULL;
    return bmp_limbs_cmp(al, an, bl, bn);
}

BMP_API int bmp_cmp(const bmp_int_t *a, const bmp_int_t *b) {
    int sa = bmp_sign(a);
    int sb = bmp_sign(b);
    if (sa != sb) return (sa < sb) ? -1 : 1;
    if (sa == 0)  return 0;
    int mag_cmp = bmp_cmp_abs(a, b);
    return (sa > 0) ? mag_cmp : -mag_cmp;
}

BMP_API int bmp_cmp_i64(const bmp_int_t *a, int64_t b) {
    uint32_t b_limbs[2] = { 0u, 0u };
    bmp_int_t b_tmp;
    b_tmp.limbs = b_limbs;
    b_tmp.cap   = 2u;
    b_tmp.alloc = NULL;
    if (b == 0) {
        b_tmp.size = 0u;
        b_tmp.neg  = false;
    } else {
        bool b_neg = (b < 0);
        uint64_t mag = b_neg ? (0ULL - (uint64_t)b) : (uint64_t)b;
        b_limbs[0] = (uint32_t)(mag & 0xFFFFFFFFULL);
        b_limbs[1] = (uint32_t)(mag >> 32);
        b_tmp.size = (b_limbs[1] != 0u) ? 2u : 1u;
        b_tmp.neg  = b_neg;
    }
    return bmp_cmp(a, &b_tmp);
}

BMP_API size_t bmp_bit_length(const bmp_int_t *x) {
    if (!x || x->size == 0) return 0u;
    uint32_t top = x->limbs[x->size - 1u];
    uint32_t top_bits = 32u - bmp_clz32(top);
    return (x->size - 1u) * 32u + (size_t)top_bits;
}

BMP_API bool bmp_test_bit(const bmp_int_t *x, size_t bit_idx) {
    if (!x || x->size == 0) return false;
    size_t limb_idx = bit_idx / 32u;
    if (limb_idx >= x->size) return false;
    uint32_t bit_off = (uint32_t)(bit_idx % 32u);
    return ((x->limbs[limb_idx] >> bit_off) & 1u) != 0u;
}

BMP_API bmp_err_t bmp_set_bit(bmp_int_t *x, size_t bit_idx, bool val) {
    if (!x) return BMP_ERR_INVALID_ARG;
    size_t limb_idx = bit_idx / 32u;
    uint32_t mask   = (uint32_t)1u << (uint32_t)(bit_idx % 32u);

    if (!val) {
        if (limb_idx >= x->size) return BMP_OK;
        x->limbs[limb_idx] &= ~mask;
        bmp_normalize(x);
        return BMP_OK;
    }

    if (limb_idx >= x->size) {
        if (limb_idx == SIZE_MAX) return BMP_ERR_OOM;
        bmp_err_t err = bmp_reserve_limbs(x, limb_idx + 1u);
        if (err != BMP_OK) return err;
        memset(x->limbs + x->size, 0, (limb_idx + 1u - x->size) * sizeof(uint32_t));
        x->size = limb_idx + 1u;
    }
    x->limbs[limb_idx] |= mask;
    bmp_normalize(x);
    return BMP_OK;
}
/* --- End bmp_core.c --- */

/* --- Begin bmp_arith.c --- */
/*
 * bmp_arith.c - Addition, subtraction, schoolbook & Karatsuba multiplication,
 *               and single-limb + Knuth TAOCP Vol. 2 Sec. 4.3.1 Algorithm D division
 */


/* -------------------------------------------------------------------------
 * Raw Unsigned Limb Addition & Subtraction
 * ------------------------------------------------------------------------- */
BMP_INTERNAL size_t bmp_limbs_add(
    uint32_t       *out,
    const uint32_t *a,
    size_t          an,
    const uint32_t *b,
    size_t          bn
) {
    if (an < bn) {
        const uint32_t *tp = a; a = b; b = tp;
        size_t tn = an; an = bn; bn = tn;
    }
    uint64_t carry = 0ULL;
    for (size_t i = 0; i < bn; ++i) {
        uint64_t s = (uint64_t)a[i] + (uint64_t)b[i] + carry;
        out[i] = (uint32_t)s;
        carry  = s >> 32;
    }
    for (size_t i = bn; i < an; ++i) {
        uint64_t s = (uint64_t)a[i] + carry;
        out[i] = (uint32_t)s;
        carry  = s >> 32;
    }
    size_t rlen = an;
    if (carry > 0ULL) {
        out[an] = (uint32_t)carry;
        rlen = an + 1u;
    }
    while (rlen > 0 && out[rlen - 1u] == 0u) {
        rlen--;
    }
    return rlen;
}

/* Precondition: unsigned magnitude of (a, an) >= (b, bn) and an >= bn. */
BMP_INTERNAL size_t bmp_limbs_sub(
    uint32_t       *out,
    const uint32_t *a,
    size_t          an,
    const uint32_t *b,
    size_t          bn
) {
    uint64_t borrow = 0ULL;
    for (size_t i = 0; i < bn; ++i) {
        uint64_t av = (uint64_t)a[i];
        uint64_t bv = (uint64_t)b[i] + borrow;
        out[i] = (uint32_t)(av - bv);
        borrow = (av < bv) ? 1ULL : 0ULL;
    }
    for (size_t i = bn; i < an; ++i) {
        uint64_t av = (uint64_t)a[i];
        uint64_t bv = borrow;
        out[i] = (uint32_t)(av - bv);
        borrow = (av < bv) ? 1ULL : 0ULL;
    }
    size_t rlen = an;
    while (rlen > 0 && out[rlen - 1u] == 0u) {
        rlen--;
    }
    return rlen;
}

BMP_INTERNAL uint32_t bmp_limbs_div_u32_inplace(uint32_t *limbs, size_t *io_size, uint32_t div) {
    uint64_t rem = 0ULL;
    size_t i = *io_size;
    while (i-- > 0) {
        uint64_t cur = (rem << 32) | (uint64_t)limbs[i];
        limbs[i] = (uint32_t)(cur / (uint64_t)div);
        rem      = cur % (uint64_t)div;
    }
    while (*io_size > 0 && limbs[*io_size - 1u] == 0u) {
        (*io_size)--;
    }
    return (uint32_t)rem;
}

/* -------------------------------------------------------------------------
 * Signed Addition, Subtraction, Negation, & Absolute Value
 * ------------------------------------------------------------------------- */
static bmp_err_t bmp_add_signed(
    bmp_int_t       *dst,
    const bmp_int_t *a,
    bool             a_neg,
    const bmp_int_t *b,
    bool             b_neg
) {
    size_t an = a->size;
    size_t bn = b->size;
    if (an == 0u && bn == 0u) {
        dst->size = 0u;
        dst->neg  = false;
        return BMP_OK;
    }
    if (an == 0u) {
        bool res_neg = b_neg;
        bmp_err_t err = bmp_copy(dst, b);
        if (err != BMP_OK) return err;
        dst->neg = (dst->size > 0u) ? res_neg : false;
        return BMP_OK;
    }
    if (bn == 0u) {
        bool res_neg = a_neg;
        bmp_err_t err = bmp_copy(dst, a);
        if (err != BMP_OK) return err;
        dst->neg = (dst->size > 0u) ? res_neg : false;
        return BMP_OK;
    }

    if (a_neg == b_neg) {
        size_t max_n = (an > bn) ? an : bn;
        if (max_n == SIZE_MAX) return BMP_ERR_OOM;
        bmp_err_t err = bmp_reserve_limbs(dst, max_n + 1u);
        if (err != BMP_OK) return err;
        dst->size = bmp_limbs_add(dst->limbs, a->limbs, an, b->limbs, bn);
        dst->neg  = (dst->size > 0u) ? a_neg : false;
        bmp_normalize(dst);
        return BMP_OK;
    }

    int cmp = bmp_limbs_cmp(a->limbs, an, b->limbs, bn);
    if (cmp == 0) {
        dst->size = 0u;
        dst->neg  = false;
        return BMP_OK;
    }
    if (cmp > 0) {
        bmp_err_t err = bmp_reserve_limbs(dst, an);
        if (err != BMP_OK) return err;
        dst->size = bmp_limbs_sub(dst->limbs, a->limbs, an, b->limbs, bn);
        dst->neg  = (dst->size > 0u) ? a_neg : false;
    } else {
        bmp_err_t err = bmp_reserve_limbs(dst, bn);
        if (err != BMP_OK) return err;
        dst->size = bmp_limbs_sub(dst->limbs, b->limbs, bn, a->limbs, an);
        dst->neg  = (dst->size > 0u) ? b_neg : false;
    }
    bmp_normalize(dst);
    return BMP_OK;
}

BMP_API bmp_err_t bmp_add(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b) {
    if (!dst || !a || !b) return BMP_ERR_INVALID_ARG;
    dst->alloc = bmp_resolve_alloc(dst->alloc);
    bool a_neg = (a->size > 0u) && a->neg;
    bool b_neg = (b->size > 0u) && b->neg;
    return bmp_add_signed(dst, a, a_neg, b, b_neg);
}

BMP_API bmp_err_t bmp_sub(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b) {
    if (!dst || !a || !b) return BMP_ERR_INVALID_ARG;
    dst->alloc = bmp_resolve_alloc(dst->alloc);
    bool a_neg = (a->size > 0u) && a->neg;
    bool b_neg = (b->size > 0u) ? (!b->neg) : false;
    return bmp_add_signed(dst, a, a_neg, b, b_neg);
}

BMP_API bmp_err_t bmp_neg(bmp_int_t *dst, const bmp_int_t *a) {
    if (!dst || !a) return BMP_ERR_INVALID_ARG;
    bool was_neg = a->neg;
    bmp_err_t err = bmp_copy(dst, a);
    if (err != BMP_OK) return err;
    dst->neg = (dst->size > 0u) ? (!was_neg) : false;
    return BMP_OK;
}

BMP_API bmp_err_t bmp_abs(bmp_int_t *dst, const bmp_int_t *a) {
    if (!dst || !a) return BMP_ERR_INVALID_ARG;
    bmp_err_t err = bmp_copy(dst, a);
    if (err != BMP_OK) return err;
    dst->neg = false;
    return BMP_OK;
}

/* -------------------------------------------------------------------------
 * Multiplication: Schoolbook O(n * m) + Karatsuba O(n^1.585)
 * ------------------------------------------------------------------------- */
static void bmp_mul_schoolbook(
    uint32_t       *out,
    const uint32_t *a,
    size_t          an,
    const uint32_t *b,
    size_t          bn
) {
    memset(out, 0, (an + bn) * sizeof(uint32_t));
    for (size_t i = 0; i < an; ++i) {
        uint64_t ai = (uint64_t)a[i];
        if (ai == 0ULL) continue;
        uint64_t carry = 0ULL;
        for (size_t j = 0; j < bn; ++j) {
            uint64_t prod = ai * (uint64_t)b[j] + (uint64_t)out[i + j] + carry;
            out[i + j] = (uint32_t)prod;
            carry      = prod >> 32;
        }
        out[i + bn] = (uint32_t)carry;
    }
}

static size_t bmp_karatsuba_scratch_needed(size_t max_n) {
    /* Each recursion level k uses <= 2 * n_k + 8 limbs and halves n_k (+2).
     * 6 * max_n + 512 strictly bounds the geometric sum for all limb sizes. */
    if (max_n > (SIZE_MAX - 512u) / 6u) return 0u;
    return 6u * max_n + 512u;
}

/* Writes exact product into `out[0 .. an + bn - 1]` (zero-padded to an + bn). */
static void bmp_karatsuba_rec(
    uint32_t       *out,
    const uint32_t *a,
    size_t          an,
    const uint32_t *b,
    size_t          bn,
    uint32_t       *scratch,
    size_t          scratch_cap
) {
    size_t total_out = an + bn;
    while (an > 0u && a[an - 1u] == 0u) an--;
    while (bn > 0u && b[bn - 1u] == 0u) bn--;

    if (an == 0u || bn == 0u) {
        memset(out, 0, total_out * sizeof(uint32_t));
        return;
    }

    size_t active_out = an + bn;
    if (active_out < total_out) {
        memset(out + active_out, 0, (total_out - active_out) * sizeof(uint32_t));
    }

    if (an < bn) {
        const uint32_t *tp = a; a = b; b = tp;
        size_t tn = an; an = bn; bn = tn;
    }

    if (bn < BMP_KARATSUBA_THRESHOLD) {
        bmp_mul_schoolbook(out, a, an, b, bn);
        return;
    }

    size_t m = an / 2u;
    size_t a1_len = an - m;

    /* Unbalanced case: b fits wholly within the lower split width m. */
    if (bn <= m) {
        size_t p1_len = a1_len + bn;
        if (scratch_cap < p1_len) {
            bmp_mul_schoolbook(out, a, an, b, bn);
            return;
        }
        bmp_karatsuba_rec(out, a, m, b, bn, scratch, scratch_cap);
        memset(out + m + bn, 0, (an - m) * sizeof(uint32_t));

        uint32_t *p1 = scratch;
        bmp_karatsuba_rec(p1, a + m, a1_len, b, bn, scratch + p1_len, scratch_cap - p1_len);

        uint64_t carry = 0ULL;
        for (size_t i = 0; i < p1_len; ++i) {
            uint64_t s = (uint64_t)out[m + i] + (uint64_t)p1[i] + carry;
            out[m + i] = (uint32_t)s;
            carry      = s >> 32;
        }
        return;
    }

    /* Balanced Karatsuba:
     *   a = a0 + a1 * B^m,  b = b0 + b1 * B^m
     *   z0 = a0 * b0,  z2 = a1 * b1,  z1 = (a0 + a1) * (b0 + b1) - z0 - z2
     *   a * b = z0 + z1 * B^m + z2 * B^(2m) */
    size_t b1_len = bn - m;
    size_t sa_cap = a1_len + 1u;
    size_t sb_cap = ((m > b1_len) ? m : b1_len) + 1u;
    size_t z1_cap = sa_cap + sb_cap;
    size_t local_need = sa_cap + sb_cap + z1_cap;

    if (scratch_cap < local_need) {
        bmp_mul_schoolbook(out, a, an, b, bn);
        return;
    }

    uint32_t *sa = scratch;
    uint32_t *sb = sa + sa_cap;
    uint32_t *z1 = sb + sb_cap;
    uint32_t *next_scratch = z1 + z1_cap;
    size_t    next_cap     = scratch_cap - local_need;

    /* Compute z0 into out[0 .. 2m - 1] and z2 into out[2m .. an + bn - 1] */
    bmp_karatsuba_rec(out, a, m, b, m, next_scratch, next_cap);
    bmp_karatsuba_rec(out + 2u * m, a + m, a1_len, b + m, b1_len, next_scratch, next_cap);

    size_t sa_len = bmp_limbs_add(sa, a, m, a + m, a1_len);
    size_t sb_len = bmp_limbs_add(sb, b, m, b + m, b1_len);
    size_t z1_len = 0u;
    if (sa_len > 0u && sb_len > 0u) {
        z1_len = sa_len + sb_len;
        bmp_karatsuba_rec(z1, sa, sa_len, sb, sb_len, next_scratch, next_cap);
        while (z1_len > 0u && z1[z1_len - 1u] == 0u) z1_len--;
    }

    /* Normalize z0 and z2 slice lengths before subtracting from z1 */
    size_t z0_len = 2u * m;
    while (z0_len > 0u && out[z0_len - 1u] == 0u) z0_len--;
    if (z0_len > 0u) {
        z1_len = bmp_limbs_sub(z1, z1, z1_len, out, z0_len);
    }

    const uint32_t *z2 = out + 2u * m;
    size_t z2_len = a1_len + b1_len;
    while (z2_len > 0u && z2[z2_len - 1u] == 0u) z2_len--;
    if (z2_len > 0u) {
        z1_len = bmp_limbs_sub(z1, z1, z1_len, z2, z2_len);
    }

    /* Accumulate z1 * B^m into out[m .. an + bn - 1] */
    uint64_t carry = 0ULL;
    for (size_t i = 0; i < z1_len; ++i) {
        uint64_t s = (uint64_t)out[m + i] + (uint64_t)z1[i] + carry;
        out[m + i] = (uint32_t)s;
        carry      = s >> 32;
    }
    for (size_t i = m + z1_len; carry > 0ULL && i < active_out; ++i) {
        uint64_t s = (uint64_t)out[i] + carry;
        out[i] = (uint32_t)s;
        carry  = s >> 32;
    }
}

BMP_API bmp_err_t bmp_mul(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b) {
    if (!dst || !a || !b) return BMP_ERR_INVALID_ARG;
    dst->alloc = bmp_resolve_alloc(dst->alloc);

    if (a->size == 0u || b->size == 0u) {
        dst->size = 0u;
        dst->neg  = false;
        return BMP_OK;
    }

    size_t an = a->size;
    size_t bn = b->size;
    if (an > SIZE_MAX - bn) return BMP_ERR_OOM;
    size_t out_cap = an + bn;
    bool res_neg = (a->neg != b->neg);

    bmp_int_t prod;
    bmp_init(&prod, dst->alloc);
    bmp_err_t err = bmp_reserve_limbs(&prod, out_cap);
    if (err != BMP_OK) return err;

    size_t min_n = (an < bn) ? an : bn;
    size_t max_n = (an > bn) ? an : bn;

    if (min_n < BMP_KARATSUBA_THRESHOLD) {
        if (an >= bn) {
            bmp_mul_schoolbook(prod.limbs, a->limbs, an, b->limbs, bn);
        } else {
            bmp_mul_schoolbook(prod.limbs, b->limbs, bn, a->limbs, an);
        }
    } else {
        size_t scratch_limbs = bmp_karatsuba_scratch_needed(max_n);
        if (scratch_limbs == 0u || scratch_limbs > SIZE_MAX / sizeof(uint32_t)) {
            bmp_destroy(&prod);
            return BMP_ERR_OOM;
        }
        uint32_t *scratch = (uint32_t *)bmp_raw_alloc(dst->alloc, scratch_limbs * sizeof(uint32_t));
        if (!scratch) {
            bmp_destroy(&prod);
            return BMP_ERR_OOM;
        }
        bmp_karatsuba_rec(prod.limbs, a->limbs, an, b->limbs, bn, scratch, scratch_limbs);
        bmp_raw_free(dst->alloc, scratch, scratch_limbs * sizeof(uint32_t));
    }

    prod.size = out_cap;
    prod.neg  = res_neg;
    bmp_normalize(&prod);
    return bmp_replace_with_temp(dst, &prod);
}

/* -------------------------------------------------------------------------
 * Division & Remainder: Single-Limb Fast Path + Knuth Algorithm D (TAOCP 4.3.1)
 * ------------------------------------------------------------------------- */
static bmp_err_t bmp_knuth_div_limbs(
    uint32_t       *q_out,
    uint32_t       *r_out,
    const uint32_t *u,
    size_t          m,
    const uint32_t *v,
    size_t          n,
    bmp_alloc_t    *alloc
) {
    /* Preconditions: m >= n >= 2, v[n - 1] != 0.
     * Allocate normalized dividend un[0 .. m] (m + 1 limbs) and divisor vn[0 .. n - 1]. */
    if (m > SIZE_MAX - n - 2u || (m + n + 1u) > SIZE_MAX / sizeof(uint32_t)) {
        return BMP_ERR_OOM;
    }
    size_t work_limbs = (m + 1u) + n;
    uint32_t *work = (uint32_t *)bmp_raw_alloc(alloc, work_limbs * sizeof(uint32_t));
    if (!work) return BMP_ERR_OOM;

    uint32_t *un = work;
    uint32_t *vn = work + (m + 1u);

    /* D1. Normalize so MSB of vn[n - 1] is 1 (vn[n - 1] >= 2^31). */
    uint32_t s = bmp_clz32(v[n - 1u]);
    if (s == 0u) {
        memcpy(vn, v, n * sizeof(uint32_t));
        memcpy(un, u, m * sizeof(uint32_t));
        un[m] = 0u;
    } else {
        uint32_t carry = 0u;
        for (size_t i = 0; i < n; ++i) {
            vn[i] = (v[i] << s) | carry;
            carry = v[i] >> (32u - s);
        }
        carry = 0u;
        for (size_t i = 0; i < m; ++i) {
            un[i] = (u[i] << s) | carry;
            carry = u[i] >> (32u - s);
        }
        un[m] = carry;
    }

    uint64_t vn1 = (uint64_t)vn[n - 1u];
    uint64_t vn2 = (uint64_t)vn[n - 2u];

    /* D2. Loop j from m - n down to 0 */
    size_t jj = m - n + 1u;
    while (jj-- > 0u) {
        size_t j = jj;

        /* D3. Compute trial quotient digit qhat and remainder rhat */
        uint64_t num_hi = ((uint64_t)un[j + n] << 32) | (uint64_t)un[j + n - 1u];
        uint64_t qhat   = num_hi / vn1;
        uint64_t rhat   = num_hi % vn1;

        while (qhat >= BMP_LIMB_BASE ||
               qhat * vn2 > ((rhat << 32) | (uint64_t)un[j + n - 2u])) {
            qhat--;
            rhat += vn1;
            if (rhat >= BMP_LIMB_BASE) break;
        }

        /* D4. Multiply and subtract qhat * vn[0 .. n - 1] from un[j .. j + n].
         * Inductive invariant: k_carry <= qhat <= 2^32 - 1 at every step i. */
        uint64_t k_carry = 0ULL;
        for (size_t i = 0; i < n; ++i) {
            uint64_t p     = qhat * (uint64_t)vn[i] + k_carry;
            k_carry        = p >> 32;
            uint32_t p_lo  = (uint32_t)p;
            uint32_t u_cur = un[j + i];
            un[j + i]      = u_cur - p_lo;
            if (u_cur < p_lo) {
                k_carry++;
            }
        }
        bool borrow = ((uint64_t)un[j + n] < k_carry);
        un[j + n]   = (uint32_t)((uint64_t)un[j + n] - k_carry);

        /* D5 & D6. Test remainder; if negative (borrow), decrement qhat & add back vn */
        if (borrow) {
            qhat--;
            uint64_t add_carry = 0ULL;
            for (size_t i = 0; i < n; ++i) {
                uint64_t sum = (uint64_t)un[j + i] + (uint64_t)vn[i] + add_carry;
                un[j + i]    = (uint32_t)sum;
                add_carry    = sum >> 32;
            }
            un[j + n] = (uint32_t)((uint64_t)un[j + n] + add_carry);
        }

        if (q_out) {
            q_out[j] = (uint32_t)qhat;
        }
    }

    /* D8. Unnormalize remainder into r_out[0 .. n - 1] */
    if (r_out) {
        if (s == 0u) {
            memcpy(r_out, un, n * sizeof(uint32_t));
        } else {
            for (size_t i = 0; i < n - 1u; ++i) {
                r_out[i] = (un[i] >> s) | (un[i + 1u] << (32u - s));
            }
            r_out[n - 1u] = un[n - 1u] >> s;
        }
    }

    bmp_raw_free(alloc, work, work_limbs * sizeof(uint32_t));
    return BMP_OK;
}

BMP_API bmp_err_t bmp_divmod(
    bmp_int_t       *q,
    bmp_int_t       *r,
    const bmp_int_t *num,
    const bmp_int_t *den
) {
    if (!num || !den || (!q && !r)) return BMP_ERR_INVALID_ARG;
    if (q && q == r) return BMP_ERR_INVALID_ARG;
    if (den->size == 0u) return BMP_ERR_DIV_BY_ZERO;

    bmp_alloc_t *q_alloc = q ? bmp_resolve_alloc(q->alloc) : NULL;
    bmp_alloc_t *r_alloc = r ? bmp_resolve_alloc(r->alloc) : NULL;
    bmp_alloc_t *scratch_alloc = q_alloc ? q_alloc : r_alloc;
    if (q) q->alloc = q_alloc;
    if (r) r->alloc = r_alloc;

    /* Fast cases: num == 0 or |num| < |den| */
    if (num->size == 0u) {
        if (q) { q->size = 0u; q->neg = false; }
        if (r) { r->size = 0u; r->neg = false; }
        return BMP_OK;
    }

    int mag_cmp = bmp_cmp_abs(num, den);
    if (mag_cmp < 0) {
        if (r) {
            /* Copy num into r BEFORE zeroing q in case q aliases num! */
            bmp_err_t err = bmp_copy(r, num);
            if (err != BMP_OK) return err;
        }
        if (q) {
            q->size = 0u;
            q->neg  = false;
        }
        return BMP_OK;
    }

    bool q_neg = (num->neg != den->neg);
    bool r_neg = num->neg;

    if (mag_cmp == 0) {
        if (q) {
            bmp_err_t err = bmp_set_i64(q, q_neg ? -1 : 1);
            if (err != BMP_OK) return err;
        }
        if (r) {
            r->size = 0u;
            r->neg  = false;
        }
        return BMP_OK;
    }

    size_t m = num->size;
    size_t n = den->size;

    bmp_int_t q_tmp;
    bmp_int_t r_tmp;
    bmp_init(&q_tmp, q_alloc ? q_alloc : scratch_alloc);
    bmp_init(&r_tmp, r_alloc ? r_alloc : scratch_alloc);

    /* Single-limb divisor fast path: O(m) 64-by-32 division */
    if (n == 1u) {
        uint32_t d0 = den->limbs[0];
        bmp_err_t err = bmp_reserve_limbs(&q_tmp, m);
        if (err != BMP_OK) return err;
        memcpy(q_tmp.limbs, num->limbs, m * sizeof(uint32_t));
        q_tmp.size = m;
        uint32_t rem0 = bmp_limbs_div_u32_inplace(q_tmp.limbs, &q_tmp.size, d0);
        q_tmp.neg = (q_tmp.size > 0u) ? q_neg : false;
        bmp_normalize(&q_tmp);

        if (r) {
            err = bmp_set_u64(&r_tmp, (uint64_t)rem0);
            if (err != BMP_OK) {
                bmp_destroy(&q_tmp);
                bmp_destroy(&r_tmp);
                return err;
            }
            r_tmp.neg = (r_tmp.size > 0u) ? r_neg : false;
            bmp_normalize(&r_tmp);
        }
    } else {
        /* Multi-limb divisor: Knuth Algorithm D */
        size_t q_cap = m - n + 1u;
        if (q) {
            bmp_err_t err = bmp_reserve_limbs(&q_tmp, q_cap);
            if (err != BMP_OK) return err;
        }
        if (r) {
            bmp_err_t err = bmp_reserve_limbs(&r_tmp, n);
            if (err != BMP_OK) {
                bmp_destroy(&q_tmp);
                return err;
            }
        }

        bmp_err_t err = bmp_knuth_div_limbs(
            q ? q_tmp.limbs : NULL,
            r ? r_tmp.limbs : NULL,
            num->limbs, m,
            den->limbs, n,
            scratch_alloc
        );
        if (err != BMP_OK) {
            bmp_destroy(&q_tmp);
            bmp_destroy(&r_tmp);
            return err;
        }

        if (q) {
            q_tmp.size = q_cap;
            q_tmp.neg  = q_neg;
            bmp_normalize(&q_tmp);
        }
        if (r) {
            r_tmp.size = n;
            r_tmp.neg  = r_neg;
            bmp_normalize(&r_tmp);
        }
    }

    if (q) {
        bmp_err_t err = bmp_replace_with_temp(q, &q_tmp);
        if (err != BMP_OK) {
            bmp_destroy(&r_tmp);
            return err;
        }
    } else {
        bmp_destroy(&q_tmp);
    }

    if (r) {
        bmp_err_t err = bmp_replace_with_temp(r, &r_tmp);
        if (err != BMP_OK) return err;
    } else {
        bmp_destroy(&r_tmp);
    }
    return BMP_OK;
}

BMP_API bmp_err_t bmp_div(bmp_int_t *q, const bmp_int_t *num, const bmp_int_t *den) {
    if (!q) return BMP_ERR_INVALID_ARG;
    return bmp_divmod(q, NULL, num, den);
}

BMP_API bmp_err_t bmp_mod(bmp_int_t *r, const bmp_int_t *num, const bmp_int_t *den) {
    if (!r) return BMP_ERR_INVALID_ARG;
    return bmp_divmod(NULL, r, num, den);
}
/* --- End bmp_arith.c --- */

/* --- Begin bmp_numtheory_io.c --- */
/*
 * bmp_numtheory_io.c - Binary & modular exponentiation, GCD/LCM, infinite
 *                      two's-complement bitwise/shift ops, and string formatting
 */


/* -------------------------------------------------------------------------
 * 4. Exponentiation & Number Theory
 * ------------------------------------------------------------------------- */
BMP_API bmp_err_t bmp_pow_u32(bmp_int_t *dst, const bmp_int_t *base, uint32_t exp) {
    if (!dst || !base) return BMP_ERR_INVALID_ARG;
    dst->alloc = bmp_resolve_alloc(dst->alloc);

    if (exp == 0u) {
        return bmp_set_u64(dst, 1ULL);
    }
    if (base->size == 0u) {
        dst->size = 0u;
        dst->neg  = false;
        return BMP_OK;
    }
    if (exp == 1u) {
        return bmp_copy(dst, base);
    }
    if (base->size == 1u && base->limbs[0] == 1u) {
        bool res_neg = base->neg && ((exp & 1u) != 0u);
        return bmp_set_i64(dst, res_neg ? -1 : 1);
    }

    bmp_int_t acc;
    bmp_int_t cur;
    bmp_init(&acc, dst->alloc);
    bmp_init(&cur, dst->alloc);

    bmp_err_t err = bmp_set_u64(&acc, 1ULL);
    if (err == BMP_OK) err = bmp_copy(&cur, base);
    if (err != BMP_OK) {
        bmp_destroy(&acc);
        bmp_destroy(&cur);
        return err;
    }

    uint32_t e = exp;
    while (e > 0u) {
        if ((e & 1u) != 0u) {
            err = bmp_mul(&acc, &acc, &cur);
            if (err != BMP_OK) {
                bmp_destroy(&acc);
                bmp_destroy(&cur);
                return err;
            }
        }
        e >>= 1u;
        if (e > 0u) {
            err = bmp_mul(&cur, &cur, &cur);
            if (err != BMP_OK) {
                bmp_destroy(&acc);
                bmp_destroy(&cur);
                return err;
            }
        }
    }

    bmp_destroy(&cur);
    return bmp_replace_with_temp(dst, &acc);
}

BMP_API bmp_err_t bmp_powm(
    bmp_int_t       *dst,
    const bmp_int_t *base,
    const bmp_int_t *exp,
    const bmp_int_t *mod
) {
    if (!dst || !base || !exp || !mod) return BMP_ERR_INVALID_ARG;
    dst->alloc = bmp_resolve_alloc(dst->alloc);

    if (mod->size == 0u) return BMP_ERR_DIV_BY_ZERO;
    if (exp->size > 0u && exp->neg) return BMP_ERR_NEGATIVE_EXP;

    /* Any integer modulo 1 is 0 (canonical residue in [0, |mod| - 1]). */
    if (mod->size == 1u && mod->limbs[0] == 1u) {
        dst->size = 0u;
        dst->neg  = false;
        return BMP_OK;
    }

    if (exp->size == 0u) {
        return bmp_set_u64(dst, 1ULL);
    }

    bmp_int_t m_abs;
    bmp_int_t b_red;
    bmp_int_t acc;
    bmp_init(&m_abs, dst->alloc);
    bmp_init(&b_red, dst->alloc);
    bmp_init(&acc, dst->alloc);

    bmp_err_t err = bmp_abs(&m_abs, mod);
    if (err == BMP_OK) err = bmp_mod(&b_red, base, &m_abs);
    if (err == BMP_OK && b_red.neg) {
        err = bmp_add(&b_red, &b_red, &m_abs);
    }
    if (err != BMP_OK) {
        bmp_destroy(&m_abs);
        bmp_destroy(&b_red);
        bmp_destroy(&acc);
        return err;
    }

    if (b_red.size == 0u) {
        bmp_destroy(&m_abs);
        bmp_destroy(&b_red);
        bmp_destroy(&acc);
        dst->size = 0u;
        dst->neg  = false;
        return BMP_OK;
    }

    /* Left-to-right binary modular exponentiation from MSB down to bit 0 */
    err = bmp_copy(&acc, &b_red);
    if (err != BMP_OK) {
        bmp_destroy(&m_abs);
        bmp_destroy(&b_red);
        bmp_destroy(&acc);
        return err;
    }

    size_t bl = bmp_bit_length(exp);
    size_t bit = bl - 1u;
    while (bit-- > 0u) {
        err = bmp_mul(&acc, &acc, &acc);
        if (err == BMP_OK) err = bmp_mod(&acc, &acc, &m_abs);
        if (err == BMP_OK && bmp_test_bit(exp, bit)) {
            err = bmp_mul(&acc, &acc, &b_red);
            if (err == BMP_OK) err = bmp_mod(&acc, &acc, &m_abs);
        }
        if (err != BMP_OK) {
            bmp_destroy(&m_abs);
            bmp_destroy(&b_red);
            bmp_destroy(&acc);
            return err;
        }
    }

    bmp_destroy(&m_abs);
    bmp_destroy(&b_red);
    return bmp_replace_with_temp(dst, &acc);
}

BMP_API bmp_err_t bmp_gcd(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b) {
    if (!dst || !a || !b) return BMP_ERR_INVALID_ARG;
    dst->alloc = bmp_resolve_alloc(dst->alloc);

    if (a->size == 0u) return bmp_abs(dst, b);
    if (b->size == 0u) return bmp_abs(dst, a);

    bmp_int_t u;
    bmp_int_t v;
    bmp_init(&u, dst->alloc);
    bmp_init(&v, dst->alloc);

    bmp_err_t err = bmp_abs(&u, a);
    if (err == BMP_OK) err = bmp_abs(&v, b);
    if (err != BMP_OK) {
        bmp_destroy(&u);
        bmp_destroy(&v);
        return err;
    }

    while (v.size > 0u) {
        err = bmp_mod(&u, &u, &v);
        if (err != BMP_OK) {
            bmp_destroy(&u);
            bmp_destroy(&v);
            return err;
        }
        bmp_swap(&u, &v);
    }

    u.neg = false;
    bmp_normalize(&u);
    bmp_destroy(&v);
    return bmp_replace_with_temp(dst, &u);
}

BMP_API bmp_err_t bmp_lcm(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b) {
    if (!dst || !a || !b) return BMP_ERR_INVALID_ARG;
    dst->alloc = bmp_resolve_alloc(dst->alloc);

    if (a->size == 0u || b->size == 0u) {
        dst->size = 0u;
        dst->neg  = false;
        return BMP_OK;
    }

    bmp_int_t g;
    bmp_int_t ua;
    bmp_int_t ub;
    bmp_init(&g, dst->alloc);
    bmp_init(&ua, dst->alloc);
    bmp_init(&ub, dst->alloc);

    bmp_err_t err = bmp_gcd(&g, a, b);
    if (err == BMP_OK) err = bmp_abs(&ua, a);
    if (err == BMP_OK) err = bmp_abs(&ub, b);
    if (err == BMP_OK) err = bmp_div(&ua, &ua, &g);
    if (err == BMP_OK) err = bmp_mul(&ua, &ua, &ub);

    bmp_destroy(&g);
    bmp_destroy(&ub);
    if (err != BMP_OK) {
        bmp_destroy(&ua);
        return err;
    }
    ua.neg = false;
    bmp_normalize(&ua);
    return bmp_replace_with_temp(dst, &ua);
}

/* -------------------------------------------------------------------------
 * 5. Bitwise & Shift Operations (Infinite Two's-Complement Semantics)
 * ------------------------------------------------------------------------- */
BMP_API bmp_err_t bmp_shl_bits(bmp_int_t *dst, const bmp_int_t *src, size_t bits) {
    if (!dst || !src) return BMP_ERR_INVALID_ARG;
    dst->alloc = bmp_resolve_alloc(dst->alloc);

    if (src->size == 0u || bits == 0u) {
        return bmp_copy(dst, src);
    }

    size_t limb_shift  = bits / 32u;
    uint32_t bit_shift = (uint32_t)(bits % 32u);
    size_t extra       = (bit_shift != 0u) ? 1u : 0u;
    if (limb_shift > SIZE_MAX - src->size - extra) return BMP_ERR_OOM;

    size_t out_cap = src->size + limb_shift + extra;
    bmp_int_t tmp;
    bmp_init(&tmp, dst->alloc);
    bmp_err_t err = bmp_reserve_limbs(&tmp, out_cap);
    if (err != BMP_OK) return err;

    if (limb_shift > 0u) {
        memset(tmp.limbs, 0, limb_shift * sizeof(uint32_t));
    }

    if (bit_shift == 0u) {
        memcpy(tmp.limbs + limb_shift, src->limbs, src->size * sizeof(uint32_t));
        tmp.size = src->size + limb_shift;
    } else {
        uint32_t carry = 0u;
        for (size_t i = 0; i < src->size; ++i) {
            uint32_t v = src->limbs[i];
            tmp.limbs[limb_shift + i] = (v << bit_shift) | carry;
            carry = v >> (32u - bit_shift);
        }
        tmp.size = src->size + limb_shift;
        if (carry != 0u) {
            tmp.limbs[tmp.size++] = carry;
        }
    }

    tmp.neg = src->neg;
    bmp_normalize(&tmp);
    return bmp_replace_with_temp(dst, &tmp);
}

BMP_API bmp_err_t bmp_shr_bits(bmp_int_t *dst, const bmp_int_t *src, size_t bits) {
    if (!dst || !src) return BMP_ERR_INVALID_ARG;
    dst->alloc = bmp_resolve_alloc(dst->alloc);

    if (src->size == 0u || bits == 0u) {
        return bmp_copy(dst, src);
    }

    size_t limb_shift  = bits / 32u;
    uint32_t bit_shift = (uint32_t)(bits % 32u);

    if (limb_shift >= src->size) {
        if (src->neg) {
            return bmp_set_i64(dst, -1);
        }
        dst->size = 0u;
        dst->neg  = false;
        return BMP_OK;
    }

    bool has_rem = false;
    if (src->neg) {
        for (size_t i = 0; i < limb_shift; ++i) {
            if (src->limbs[i] != 0u) {
                has_rem = true;
                break;
            }
        }
        if (!has_rem && bit_shift > 0u) {
            uint32_t mask = ((uint32_t)1u << bit_shift) - 1u;
            if ((src->limbs[limb_shift] & mask) != 0u) {
                has_rem = true;
            }
        }
    }

    size_t new_n = src->size - limb_shift;
    bmp_int_t tmp;
    bmp_init(&tmp, dst->alloc);
    bmp_err_t err = bmp_reserve_limbs(&tmp, new_n + 1u);
    if (err != BMP_OK) return err;

    if (bit_shift == 0u) {
        memcpy(tmp.limbs, src->limbs + limb_shift, new_n * sizeof(uint32_t));
    } else {
        for (size_t i = 0; i < new_n - 1u; ++i) {
            tmp.limbs[i] = (src->limbs[limb_shift + i] >> bit_shift) |
                           (src->limbs[limb_shift + i + 1u] << (32u - bit_shift));
        }
        tmp.limbs[new_n - 1u] = src->limbs[src->size - 1u] >> bit_shift;
    }
    tmp.size = new_n;

    if (has_rem) {
        uint64_t carry = 1ULL;
        for (size_t i = 0; i < tmp.size && carry > 0ULL; ++i) {
            uint64_t s = (uint64_t)tmp.limbs[i] + carry;
            tmp.limbs[i] = (uint32_t)s;
            carry = s >> 32;
        }
        if (carry > 0ULL) {
            tmp.limbs[tmp.size++] = (uint32_t)carry;
        }
    }

    tmp.neg = src->neg;
    bmp_normalize(&tmp);
    return bmp_replace_with_temp(dst, &tmp);
}

typedef enum bmp_bitop_kind {
    BMP_BITOP_AND = 0,
    BMP_BITOP_OR  = 1,
    BMP_BITOP_XOR = 2
} bmp_bitop_kind_t;

static uint32_t bmp_apply_bitop_u32(bmp_bitop_kind_t op, uint32_t x, uint32_t y) {
    switch (op) {
        case BMP_BITOP_AND: return x & y;
        case BMP_BITOP_OR:  return x | y;
        default:            return x ^ y;
    }
}

static bmp_err_t bmp_bitwise_twos_comp(
    bmp_int_t       *dst,
    const bmp_int_t *a,
    const bmp_int_t *b,
    bmp_bitop_kind_t op
) {
    if (!dst || !a || !b) return BMP_ERR_INVALID_ARG;
    dst->alloc = bmp_resolve_alloc(dst->alloc);

    size_t max_n = (a->size > b->size) ? a->size : b->size;
    if (max_n == 0u) {
        dst->size = 0u;
        dst->neg  = false;
        return BMP_OK;
    }
    if (max_n == SIZE_MAX) return BMP_ERR_OOM;

    bmp_int_t tmp;
    bmp_init(&tmp, dst->alloc);
    bmp_err_t err = bmp_reserve_limbs(&tmp, max_n + 1u);
    if (err != BMP_OK) return err;

    bool a_neg = (a->size > 0u) && a->neg;
    bool b_neg = (b->size > 0u) && b->neg;
    bool a_seen_nz = false;
    bool b_seen_nz = false;

    for (size_t i = 0; i < max_n; ++i) {
        uint32_t am = (i < a->size) ? a->limbs[i] : 0u;
        uint32_t bm = (i < b->size) ? b->limbs[i] : 0u;
        uint32_t atc;
        uint32_t btc;

        if (!a_neg) {
            atc = am;
        } else if (!a_seen_nz) {
            if (am == 0u) {
                atc = 0u;
            } else {
                atc = ~(am - 1u);
                a_seen_nz = true;
            }
        } else {
            atc = ~am;
        }

        if (!b_neg) {
            btc = bm;
        } else if (!b_seen_nz) {
            if (bm == 0u) {
                btc = 0u;
            } else {
                btc = ~(bm - 1u);
                b_seen_nz = true;
            }
        } else {
            btc = ~bm;
        }

        tmp.limbs[i] = bmp_apply_bitop_u32(op, atc, btc);
    }

    uint32_t a_ext = a_neg ? 0xFFFFFFFFu : 0u;
    uint32_t b_ext = b_neg ? 0xFFFFFFFFu : 0u;
    uint32_t r_ext = bmp_apply_bitop_u32(op, a_ext, b_ext);

    tmp.size = max_n;
    if (r_ext == 0u) {
        tmp.neg = false;
    } else {
        uint64_t carry = 1ULL;
        for (size_t i = 0; i < max_n; ++i) {
            uint64_t s = (uint64_t)(~tmp.limbs[i]) + carry;
            tmp.limbs[i] = (uint32_t)s;
            carry = s >> 32;
        }
        if (carry > 0ULL) {
            tmp.limbs[tmp.size++] = (uint32_t)carry;
        }
        tmp.neg = true;
    }

    bmp_normalize(&tmp);
    return bmp_replace_with_temp(dst, &tmp);
}

BMP_API bmp_err_t bmp_bit_and(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b) {
    return bmp_bitwise_twos_comp(dst, a, b, BMP_BITOP_AND);
}

BMP_API bmp_err_t bmp_bit_or(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b) {
    return bmp_bitwise_twos_comp(dst, a, b, BMP_BITOP_OR);
}

BMP_API bmp_err_t bmp_bit_xor(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b) {
    return bmp_bitwise_twos_comp(dst, a, b, BMP_BITOP_XOR);
}

/* -------------------------------------------------------------------------
 * 6. String Formatting (`bmp_to_string`, `bmp_to_string_alloc`, `bmp_string_free`)
 * ------------------------------------------------------------------------- */
static const char bmp_g_digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";

static uint32_t bmp_pow2_bits(int base) {
    switch (base) {
        case 2:  return 1u;
        case 4:  return 2u;
        case 8:  return 3u;
        case 16: return 4u;
        case 32: return 5u;
        default: return 0u;
    }
}

/* Core formatting engine:
 * If `alloc_out != NULL`, allocates an exact-sized NUL-terminated string using
 * `buf_alloc` and stores it in `*alloc_out`. Otherwise writes into `buf[0..buf_cap-1]`. */
static bmp_err_t bmp_format_impl(
    const bmp_int_t *x,
    int              base,
    char            *buf,
    size_t           buf_cap,
    bmp_alloc_t     *buf_alloc,
    char           **alloc_out,
    size_t          *opt_out_len
) {
    if (!x || base < 2 || base > 36) return BMP_ERR_INVALID_ARG;
    if (!alloc_out && !buf && buf_cap > 0u) return BMP_ERR_INVALID_ARG;

    if (x->size == 0u) {
        if (opt_out_len) *opt_out_len = 1u;
        char *dst = buf;
        if (alloc_out) {
            dst = (char *)bmp_raw_alloc(buf_alloc, 2u);
            if (!dst) return BMP_ERR_OOM;
            *alloc_out = dst;
        } else if (buf_cap < 2u) {
            return BMP_ERR_BUFFER_TOO_SMALL;
        }
        dst[0] = '0';
        dst[1] = '\0';
        return BMP_OK;
    }

    uint32_t k_bits = bmp_pow2_bits(base);
    if (k_bits != 0u) {
        size_t bl = bmp_bit_length(x);
        size_t num_digits = (bl + (size_t)k_bits - 1u) / (size_t)k_bits;
        size_t sign_len   = x->neg ? 1u : 0u;
        size_t total_len  = sign_len + num_digits;
        if (opt_out_len) *opt_out_len = total_len;

        char *dst = buf;
        if (alloc_out) {
            dst = (char *)bmp_raw_alloc(buf_alloc, total_len + 1u);
            if (!dst) return BMP_ERR_OOM;
            *alloc_out = dst;
        } else if (buf_cap < total_len + 1u) {
            return BMP_ERR_BUFFER_TOO_SMALL;
        }

        if (x->neg) dst[0] = '-';
        uint32_t mask = ((uint32_t)1u << k_bits) - 1u;
        for (size_t d = 0; d < num_digits; ++d) {
            size_t bit_pos   = d * (size_t)k_bits;
            size_t limb_i    = bit_pos / 32u;
            uint32_t bit_off = (uint32_t)(bit_pos % 32u);
            uint32_t val     = x->limbs[limb_i] >> bit_off;
            if (bit_off + k_bits > 32u && limb_i + 1u < x->size) {
                val |= (x->limbs[limb_i + 1u] << (32u - bit_off));
            }
            dst[total_len - 1u - d] = bmp_g_digits[val & mask];
        }
        dst[total_len] = '\0';
        return BMP_OK;
    }

    /* General base 2..36: divide by largest base^chunk_digits <= 2^32 - 1
     * (e.g. 10^9 for decimal). Each chunk extracts >= 26 bits. */
    uint32_t ubase = (uint32_t)base;
    size_t chunk_digits = 1u;
    uint64_t r = (uint64_t)ubase;
    while (r * (uint64_t)ubase <= 0xFFFFFFFFULL) {
        r *= (uint64_t)ubase;
        chunk_digits++;
    }
    uint32_t chunk_radix = (uint32_t)r;

    bmp_alloc_t *work_alloc = bmp_resolve_alloc(buf_alloc ? buf_alloc : x->alloc);
    size_t sz = x->size;
    size_t max_chunks = (sz * 32u) / 26u + 4u;

    uint32_t *tmp_limbs = (uint32_t *)bmp_raw_alloc(work_alloc, sz * sizeof(uint32_t));
    if (!tmp_limbs) return BMP_ERR_OOM;
    uint32_t *chunks = (uint32_t *)bmp_raw_alloc(work_alloc, max_chunks * sizeof(uint32_t));
    if (!chunks) {
        bmp_raw_free(work_alloc, tmp_limbs, sz * sizeof(uint32_t));
        return BMP_ERR_OOM;
    }

    memcpy(tmp_limbs, x->limbs, sz * sizeof(uint32_t));
    size_t work_sz = sz;
    size_t num_chunks = 0u;
    while (work_sz > 0u) {
        chunks[num_chunks++] = bmp_limbs_div_u32_inplace(tmp_limbs, &work_sz, chunk_radix);
    }

    uint32_t top = chunks[num_chunks - 1u];
    size_t top_digits = 0u;
    uint32_t t = top;
    do {
        top_digits++;
        t /= ubase;
    } while (t > 0u);

    size_t sign_len  = x->neg ? 1u : 0u;
    size_t total_len = sign_len + top_digits + (num_chunks - 1u) * chunk_digits;
    if (opt_out_len) *opt_out_len = total_len;

    char *dst = buf;
    if (alloc_out) {
        dst = (char *)bmp_raw_alloc(buf_alloc, total_len + 1u);
        if (!dst) {
            bmp_raw_free(work_alloc, chunks, max_chunks * sizeof(uint32_t));
            bmp_raw_free(work_alloc, tmp_limbs, sz * sizeof(uint32_t));
            return BMP_ERR_OOM;
        }
        *alloc_out = dst;
    } else if (buf_cap < total_len + 1u) {
        bmp_raw_free(work_alloc, chunks, max_chunks * sizeof(uint32_t));
        bmp_raw_free(work_alloc, tmp_limbs, sz * sizeof(uint32_t));
        return BMP_ERR_BUFFER_TOO_SMALL;
    }

    size_t pos = total_len;
    dst[pos] = '\0';
    for (size_t ci = 0; ci + 1u < num_chunks; ++ci) {
        uint32_t cv = chunks[ci];
        for (size_t d = 0; d < chunk_digits; ++d) {
            dst[--pos] = bmp_g_digits[cv % ubase];
            cv /= ubase;
        }
    }
    uint32_t cv = top;
    for (size_t d = 0; d < top_digits; ++d) {
        dst[--pos] = bmp_g_digits[cv % ubase];
        cv /= ubase;
    }
    if (x->neg) {
        dst[0] = '-';
    }

    bmp_raw_free(work_alloc, chunks, max_chunks * sizeof(uint32_t));
    bmp_raw_free(work_alloc, tmp_limbs, sz * sizeof(uint32_t));
    return BMP_OK;
}

BMP_API bmp_err_t bmp_to_string(
    const bmp_int_t *x,
    int              base,
    char            *buf,
    size_t           buf_cap,
    size_t          *opt_out_len
) {
    return bmp_format_impl(x, base, buf, buf_cap, x ? x->alloc : NULL, NULL, opt_out_len);
}

BMP_API char *bmp_to_string_alloc(
    const bmp_int_t *x,
    int              base,
    bmp_alloc_t     *alloc,
    size_t          *opt_out_len
) {
    if (!x) return NULL;
    bmp_alloc_t *ra = bmp_resolve_alloc(alloc ? alloc : x->alloc);
    char *out = NULL;
    bmp_err_t err = bmp_format_impl(x, base, NULL, 0u, ra, &out, opt_out_len);
    if (err != BMP_OK) return NULL;
    return out;
}

BMP_API void bmp_string_free(char *str, bmp_alloc_t *alloc) {
    if (!str) return;
    bmp_alloc_t *ra = bmp_resolve_alloc(alloc);
    size_t len = strlen(str);
    bmp_raw_free(ra, str, len + 1u);
}
/* --- End bmp_numtheory_io.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BMP_IMPLEMENTATION_INCLUDED */
#endif /* BMP_IMPLEMENTATION */
