/*
 * bi128.h - Pure C11 Port of Boost.Int128
 *
 * Zero-dependency ISO C11 128-bit unsigned (`bu128_t`) and two's-complement
 * signed (`bi128_t`) integer library with no compiler-extension 128-bit types:
 *   1. Types, Constants, & Checked 64-bit Conversions (`bu128_t`, `bi128_t`)
 *   2. Full Arithmetic, Exact Division/Modulo, & Checked Overflow Operations
 *   3. Bitwise Logic, UB-Free Arbitrarily-Wide Shifts, & Portable Bit Scans
 *   4. Three-Way & Equality Comparisons
 *   5. IEEE-754 `double` Conversions & Base 2..36 String Formatting/Parsing
 */

#ifndef BI128_H_INCLUDED
#define BI128_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BI128_API
#  if defined(BI128_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BI128_API static __attribute__((unused))
#    else
#      define BI128_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BI128_SHARED_BUILD)
#      define BI128_API __declspec(dllexport)
#    elif defined(BI128_SHARED)
#      define BI128_API __declspec(dllimport)
#    else
#      define BI128_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BI128_API __attribute__((visibility("default")))
#  else
#    define BI128_API
#  endif
#endif

/* =========================================================================
 * 1. Types, Constants, & Inline Constructors / Conversions
 * ========================================================================= */
typedef struct bu128 {
    uint64_t lo;
    uint64_t hi;
} bu128_t;

typedef struct bi128 {
    uint64_t lo;
    int64_t  hi;
} bi128_t;

static inline bu128_t bu128_make(uint64_t hi, uint64_t lo) {
    bu128_t r;
    r.lo = lo;
    r.hi = hi;
    return r;
}

static inline bi128_t bi128_make(int64_t hi, uint64_t lo) {
    bi128_t r;
    r.lo = lo;
    r.hi = hi;
    return r;
}

#ifdef __cplusplus
#  define BU128_ZERO (bu128_make(0ULL, 0ULL))
#  define BU128_MAX  (bu128_make(UINT64_MAX, UINT64_MAX))
#  define BI128_ZERO (bi128_make(0LL, 0ULL))
#  define BI128_MIN  (bi128_make(INT64_MIN, 0ULL))
#  define BI128_MAX  (bi128_make(INT64_MAX, UINT64_MAX))
#else
#  define BU128_ZERO ((bu128_t){ .lo = 0ULL, .hi = 0ULL })
#  define BU128_MAX  ((bu128_t){ .lo = UINT64_MAX, .hi = UINT64_MAX })
#  define BI128_ZERO ((bi128_t){ .lo = 0ULL, .hi = 0LL })
#  define BI128_MIN  ((bi128_t){ .lo = 0ULL, .hi = INT64_MIN })
#  define BI128_MAX  ((bi128_t){ .lo = UINT64_MAX, .hi = INT64_MAX })
#endif

/* Portable bit-preserving uint64_t -> int64_t reinterpretation without C UB */
static inline int64_t bi128_u64_to_i64_bits(uint64_t u) {
    if (u <= (uint64_t)INT64_MAX) {
        return (int64_t)u;
    }
    return (int64_t)(u - (uint64_t)INT64_MAX - 1ULL) + INT64_MIN;
}

static inline bu128_t bu128_from_u64(uint64_t v) {
    return bu128_make(0ULL, v);
}

static inline bu128_t bu128_from_i64(int64_t v) {
    return bu128_make((v < 0) ? UINT64_MAX : 0ULL, (uint64_t)v);
}

static inline bi128_t bi128_from_u64(uint64_t v) {
    return bi128_make(0LL, v);
}

static inline bi128_t bi128_from_i64(int64_t v) {
    return bi128_make((v < 0) ? -1LL : 0LL, (uint64_t)v);
}

static inline bi128_t bi128_from_u128(bu128_t v) {
    return bi128_make(bi128_u64_to_i64_bits(v.hi), v.lo);
}

static inline bu128_t bu128_from_i128(bi128_t v) {
    return bu128_make((uint64_t)v.hi, v.lo);
}

/*
 * Checked narrowing conversions to 64-bit integers:
 * Return `true` and store narrowed value in `*out` if `v` fits in target range;
 * return `false` (leaving `*out` untouched) on overflow or `out == NULL`.
 */
static inline bool bu128_to_u64_checked(bu128_t v, uint64_t *out) {
    if (!out || v.hi != 0ULL) {
        return false;
    }
    *out = v.lo;
    return true;
}

static inline bool bi128_to_i64_checked(bi128_t v, int64_t *out) {
    if (!out) {
        return false;
    }
    if (v.hi == 0LL && v.lo <= (uint64_t)INT64_MAX) {
        *out = (int64_t)v.lo;
        return true;
    }
    if (v.hi == -1LL && v.lo > (uint64_t)INT64_MAX) {
        *out = bi128_u64_to_i64_bits(v.lo);
        return true;
    }
    return false;
}

/* =========================================================================
 * 2. Full Arithmetic, Division/Modulo, & Checked Overflow Arithmetic
 * ========================================================================= */
BI128_API bu128_t bu128_add(bu128_t a, bu128_t b);
BI128_API bu128_t bu128_sub(bu128_t a, bu128_t b);
BI128_API bu128_t bu128_neg(bu128_t v);

BI128_API bi128_t bi128_add(bi128_t a, bi128_t b);
BI128_API bi128_t bi128_sub(bi128_t a, bi128_t b);
BI128_API bi128_t bi128_neg(bi128_t v);
/* Two's-complement abs: `bi128_abs(BI128_MIN)` wraps to `BI128_MIN` */
BI128_API bi128_t bi128_abs(bi128_t v);
/* Exact unsigned magnitude: `bi128_uabs(BI128_MIN)` returns `2^127` */
BI128_API bu128_t bi128_uabs(bi128_t v);

/* Exact 64x64 -> 128-bit product via 32-bit limb split */
BI128_API bu128_t bu128_mul64(uint64_t a, uint64_t b);
/* Low 128-bit wrapping multiplication */
BI128_API bu128_t bu128_mul(bu128_t a, bu128_t b);
BI128_API bi128_t bi128_mul(bi128_t a, bi128_t b);

/*
 * Division & Modulo:
 *   - `bu128_divmod`: returns `false` iff `den == 0` (`out_q` and `out_r` may be NULL).
 *   - `bi128_divmod`: truncates toward zero (`q * den + r == num`, `r` has sign of `num` or 0);
 *     returns `false` iff `den == 0` OR signed overflow `BI128_MIN / -1`.
 *   - Convenience `*_div` / `*_mod` return 0 on division by zero (and `BI128_MIN` / `0`
 *     respectively on `BI128_MIN / -1`).
 */
BI128_API bool    bu128_divmod(bu128_t num, bu128_t den, bu128_t *out_q, bu128_t *out_r);
BI128_API bu128_t bu128_div(bu128_t num, bu128_t den);
BI128_API bu128_t bu128_mod(bu128_t num, bu128_t den);

BI128_API bool    bi128_divmod(bi128_t num, bi128_t den, bi128_t *out_q, bi128_t *out_r);
BI128_API bi128_t bi128_div(bi128_t num, bi128_t den);
BI128_API bi128_t bi128_mod(bi128_t num, bi128_t den);

/*
 * Checked Overflow Arithmetic (matches `__builtin_*_overflow` convention):
 *   - Always writes the low-128-bit two's-complement wrapped result to `*out` (if non-NULL).
 *   - Returns `true` if mathematical overflow occurred, `false` if exact.
 */
BI128_API bool bu128_add_overflow(bu128_t a, bu128_t b, bu128_t *out);
BI128_API bool bu128_sub_overflow(bu128_t a, bu128_t b, bu128_t *out);
BI128_API bool bu128_mul_overflow(bu128_t a, bu128_t b, bu128_t *out);

BI128_API bool bi128_add_overflow(bi128_t a, bi128_t b, bi128_t *out);
BI128_API bool bi128_sub_overflow(bi128_t a, bi128_t b, bi128_t *out);
BI128_API bool bi128_mul_overflow(bi128_t a, bi128_t b, bi128_t *out);

/* =========================================================================
 * 3. Bitwise Logic, Shifts, & Portable Bit Scans
 * ========================================================================= */
BI128_API bu128_t bu128_and(bu128_t a, bu128_t b);
BI128_API bu128_t bu128_or(bu128_t a, bu128_t b);
BI128_API bu128_t bu128_xor(bu128_t a, bu128_t b);
BI128_API bu128_t bu128_not(bu128_t v);

BI128_API bi128_t bi128_and(bi128_t a, bi128_t b);
BI128_API bi128_t bi128_or(bi128_t a, bi128_t b);
BI128_API bi128_t bi128_xor(bi128_t a, bi128_t b);
BI128_API bi128_t bi128_not(bi128_t v);

/* Well-defined for ALL shift counts (including 0, 64, and >= 128) */
BI128_API bu128_t bu128_shl(bu128_t v, unsigned shift);
BI128_API bu128_t bu128_shr(bu128_t v, unsigned shift);

BI128_API bi128_t bi128_shl(bi128_t v, unsigned shift);
BI128_API bi128_t bi128_shr(bi128_t v, unsigned shift); /* Logical shift right    */
BI128_API bi128_t bi128_sar(bi128_t v, unsigned shift); /* Arithmetic shift right */

/* Pure C11 bit intrinsics (`clz(0) == 128`, `ctz(0) == 128`, `bit_width(0) == 0`) */
BI128_API int bu128_clz(bu128_t v);
BI128_API int bu128_ctz(bu128_t v);
BI128_API int bu128_popcount(bu128_t v);
BI128_API int bu128_bit_width(bu128_t v);

BI128_API int bi128_clz(bi128_t v);
BI128_API int bi128_ctz(bi128_t v);
BI128_API int bi128_popcount(bi128_t v);

/* =========================================================================
 * 4. Comparisons
 * ========================================================================= */
BI128_API int  bu128_cmp(bu128_t a, bu128_t b);
BI128_API bool bu128_eq(bu128_t a, bu128_t b);
BI128_API bool bu128_is_zero(bu128_t a);

BI128_API int  bi128_cmp(bi128_t a, bi128_t b);
BI128_API bool bi128_eq(bi128_t a, bi128_t b);
BI128_API bool bi128_is_zero(bi128_t a);
BI128_API bool bi128_is_neg(bi128_t a);

/* =========================================================================
 * 5. Floating-Point & Base 2..36 String Conversions
 * ========================================================================= */
BI128_API double bu128_to_double(bu128_t v);
BI128_API double bi128_to_double(bi128_t v);

BI128_API bool bu128_from_double(double d, bu128_t *out);
BI128_API bool bi128_from_double(double d, bi128_t *out);

BI128_API bool bu128_to_string(bu128_t v, int base, char *buf, size_t buf_cap);
BI128_API bool bi128_to_string(bi128_t v, int base, char *buf, size_t buf_cap);

BI128_API bool bu128_from_string(const char *str, int base, bu128_t *out);
BI128_API bool bi128_from_string(const char *str, int base, bi128_t *out);

#ifdef __cplusplus
}
#endif

#endif /* BI128_H_INCLUDED */
