/*
 * single_header/bi128.h - Single-Header Pure C11 Boost.Int128 Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -lm):
 *     In ONE .c file before including this header:
 *       #define BI128_IMPLEMENTATION
 *       #include "bi128.h"
 *     In all other files:
 *       #include "bi128.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -lm):
 *       #define BI128_HEADER_ONLY
 *       #include "bi128.h"
 */
#ifdef BI128_HEADER_ONLY
#  ifndef BI128_STATIC
#    define BI128_STATIC
#  endif
#  ifndef BI128_IMPLEMENTATION
#    define BI128_IMPLEMENTATION
#  endif
#endif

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

#ifdef BI128_IMPLEMENTATION
#ifndef BI128_IMPLEMENTATION_INCLUDED
#define BI128_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BI128_AMALGAMATED 1

/* --- Begin bi128_internal.h --- */
/*
 * bi128_internal.h - Internal portable 64-bit bit-scan & parsing helpers for Boost.Int128 C port
 */

#ifndef BI128_INTERNAL_H_INCLUDED
#define BI128_INTERNAL_H_INCLUDED

#include <math.h>
#include <string.h>

#ifndef BI128_INTERNAL
#  if defined(BI128_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BI128_INTERNAL static __attribute__((unused))
#    else
#      define BI128_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BI128_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BI128_INTERNAL
#  endif
#endif

#define BI128_SIGN_BIT_U64 0x8000000000000000ULL

/* Precondition: x != 0 */
static inline int bi128_internal_clz64_nonzero(uint64_t x) {
    int n = 0;
    if ((x >> 32) == 0ULL) { n += 32; x <<= 32; }
    if ((x >> 48) == 0ULL) { n += 16; x <<= 16; }
    if ((x >> 56) == 0ULL) { n += 8;  x <<= 8;  }
    if ((x >> 60) == 0ULL) { n += 4;  x <<= 4;  }
    if ((x >> 62) == 0ULL) { n += 2;  x <<= 2;  }
    if ((x >> 63) == 0ULL) { n += 1; }
    return n;
}

/* Precondition: x != 0 */
static inline int bi128_internal_ctz64_nonzero(uint64_t x) {
    int n = 0;
    if ((x & 0xFFFFFFFFULL) == 0ULL) { n += 32; x >>= 32; }
    if ((x & 0xFFFFULL) == 0ULL)     { n += 16; x >>= 16; }
    if ((x & 0xFFULL) == 0ULL)       { n += 8;  x >>= 8;  }
    if ((x & 0xFULL) == 0ULL)        { n += 4;  x >>= 4;  }
    if ((x & 0x3ULL) == 0ULL)        { n += 2;  x >>= 2;  }
    if ((x & 0x1ULL) == 0ULL)        { n += 1; }
    return n;
}

static inline int bi128_internal_popcount64(uint64_t x) {
    x = x - ((x >> 1) & 0x5555555555555555ULL);
    x = (x & 0x3333333333333333ULL) + ((x >> 2) & 0x3333333333333333ULL);
    x = (x + (x >> 4)) & 0x0F0F0F0F0F0F0F0FULL;
    return (int)((x * 0x0101010101010101ULL) >> 56);
}

static inline bool bi128_internal_is_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

static inline int bi128_internal_char_to_digit(unsigned char c) {
    if (c >= '0' && c <= '9') {
        return (int)(c - '0');
    }
    if (c >= 'a' && c <= 'z') {
        return 10 + (int)(c - 'a');
    }
    if (c >= 'A' && c <= 'Z') {
        return 10 + (int)(c - 'A');
    }
    return -1;
}

#endif /* BI128_INTERNAL_H_INCLUDED */
/* --- End bi128_internal.h --- */

/* --- Begin bi128_arith.c --- */
/*
 * bi128_arith.c - 128-bit arithmetic, exact division/modulo, overflow checks, & comparisons
 */


/* =========================================================================
 * Comparisons
 * ========================================================================= */
BI128_API int bu128_cmp(bu128_t a, bu128_t b) {
    if (a.hi != b.hi) {
        return (a.hi < b.hi) ? -1 : 1;
    }
    if (a.lo != b.lo) {
        return (a.lo < b.lo) ? -1 : 1;
    }
    return 0;
}

BI128_API bool bu128_eq(bu128_t a, bu128_t b) {
    return a.hi == b.hi && a.lo == b.lo;
}

BI128_API bool bu128_is_zero(bu128_t a) {
    return a.hi == 0ULL && a.lo == 0ULL;
}

BI128_API int bi128_cmp(bi128_t a, bi128_t b) {
    if (a.hi != b.hi) {
        return (a.hi < b.hi) ? -1 : 1;
    }
    if (a.lo != b.lo) {
        return (a.lo < b.lo) ? -1 : 1;
    }
    return 0;
}

BI128_API bool bi128_eq(bi128_t a, bi128_t b) {
    return a.hi == b.hi && a.lo == b.lo;
}

BI128_API bool bi128_is_zero(bi128_t a) {
    return a.hi == 0LL && a.lo == 0ULL;
}

BI128_API bool bi128_is_neg(bi128_t a) {
    return a.hi < 0LL;
}

/* =========================================================================
 * Addition, Subtraction, Negation, & Magnitude
 * ========================================================================= */
BI128_API bu128_t bu128_add(bu128_t a, bu128_t b) {
    uint64_t lo = a.lo + b.lo;
    uint64_t carry = (lo < a.lo) ? 1ULL : 0ULL;
    uint64_t hi = a.hi + b.hi + carry;
    return bu128_make(hi, lo);
}

BI128_API bu128_t bu128_sub(bu128_t a, bu128_t b) {
    uint64_t borrow = (a.lo < b.lo) ? 1ULL : 0ULL;
    uint64_t lo = a.lo - b.lo;
    uint64_t hi = a.hi - b.hi - borrow;
    return bu128_make(hi, lo);
}

BI128_API bu128_t bu128_neg(bu128_t v) {
    return bu128_sub(BU128_ZERO, v);
}

BI128_API bi128_t bi128_add(bi128_t a, bi128_t b) {
    return bi128_from_u128(bu128_add(bu128_from_i128(a), bu128_from_i128(b)));
}

BI128_API bi128_t bi128_sub(bi128_t a, bi128_t b) {
    return bi128_from_u128(bu128_sub(bu128_from_i128(a), bu128_from_i128(b)));
}

BI128_API bi128_t bi128_neg(bi128_t v) {
    return bi128_from_u128(bu128_neg(bu128_from_i128(v)));
}

BI128_API bu128_t bi128_uabs(bi128_t v) {
    bu128_t u = bu128_from_i128(v);
    return (v.hi < 0LL) ? bu128_neg(u) : u;
}

BI128_API bi128_t bi128_abs(bi128_t v) {
    return bi128_from_u128(bi128_uabs(v));
}

/* =========================================================================
 * Multiplication
 * ========================================================================= */
BI128_API bu128_t bu128_mul64(uint64_t a, uint64_t b) {
    uint64_t a_lo = a & 0xFFFFFFFFULL;
    uint64_t a_hi = a >> 32;
    uint64_t b_lo = b & 0xFFFFFFFFULL;
    uint64_t b_hi = b >> 32;

    uint64_t p0 = a_lo * b_lo;
    uint64_t p1 = a_lo * b_hi;
    uint64_t p2 = a_hi * b_lo;
    uint64_t p3 = a_hi * b_hi;

    uint64_t mid = (p0 >> 32) + (p1 & 0xFFFFFFFFULL) + (p2 & 0xFFFFFFFFULL);
    uint64_t lo  = (p0 & 0xFFFFFFFFULL) | (mid << 32);
    uint64_t hi  = p3 + (p1 >> 32) + (p2 >> 32) + (mid >> 32);
    return bu128_make(hi, lo);
}

BI128_API bu128_t bu128_mul(bu128_t a, bu128_t b) {
    bu128_t p = bu128_mul64(a.lo, b.lo);
    p.hi += a.lo * b.hi + a.hi * b.lo;
    return p;
}

BI128_API bi128_t bi128_mul(bi128_t a, bi128_t b) {
    return bi128_from_u128(bu128_mul(bu128_from_i128(a), bu128_from_i128(b)));
}

/* =========================================================================
 * Checked Overflow Arithmetic
 * ========================================================================= */
BI128_API bool bu128_add_overflow(bu128_t a, bu128_t b, bu128_t *out) {
    uint64_t lo = a.lo + b.lo;
    uint64_t c0 = (lo < a.lo) ? 1ULL : 0ULL;
    uint64_t hi1 = a.hi + b.hi;
    uint64_t c1 = (hi1 < a.hi) ? 1ULL : 0ULL;
    uint64_t hi = hi1 + c0;
    uint64_t c2 = (hi < hi1) ? 1ULL : 0ULL;
    if (out) {
        *out = bu128_make(hi, lo);
    }
    return (c1 | c2) != 0ULL;
}

BI128_API bool bu128_sub_overflow(bu128_t a, bu128_t b, bu128_t *out) {
    bu128_t res = bu128_sub(a, b);
    if (out) {
        *out = res;
    }
    return bu128_cmp(a, b) < 0;
}

BI128_API bool bu128_mul_overflow(bu128_t a, bu128_t b, bu128_t *out) {
    bu128_t p0 = bu128_mul64(a.lo, b.lo);
    bu128_t p1 = bu128_mul64(a.lo, b.hi);
    bu128_t p2 = bu128_mul64(a.hi, b.lo);

    uint64_t s1 = p0.hi + p1.lo;
    bool c1 = (s1 < p0.hi);
    uint64_t hi = s1 + p2.lo;
    bool c2 = (hi < s1);

    if (out) {
        *out = bu128_make(hi, p0.lo);
    }
    return (a.hi != 0ULL && b.hi != 0ULL) ||
           (p1.hi != 0ULL) ||
           (p2.hi != 0ULL) ||
           c1 || c2;
}

BI128_API bool bi128_add_overflow(bi128_t a, bi128_t b, bi128_t *out) {
    bi128_t r = bi128_add(a, b);
    uint64_t ah = (uint64_t)a.hi;
    uint64_t bh = (uint64_t)b.hi;
    uint64_t rh = (uint64_t)r.hi;
    if (out) {
        *out = r;
    }
    return (((~(ah ^ bh)) & (ah ^ rh)) & BI128_SIGN_BIT_U64) != 0ULL;
}

BI128_API bool bi128_sub_overflow(bi128_t a, bi128_t b, bi128_t *out) {
    bi128_t r = bi128_sub(a, b);
    uint64_t ah = (uint64_t)a.hi;
    uint64_t bh = (uint64_t)b.hi;
    uint64_t rh = (uint64_t)r.hi;
    if (out) {
        *out = r;
    }
    return (((ah ^ bh) & (ah ^ rh)) & BI128_SIGN_BIT_U64) != 0ULL;
}

BI128_API bool bi128_mul_overflow(bi128_t a, bi128_t b, bi128_t *out) {
    bi128_t wrapped = bi128_mul(a, b);
    if (out) {
        *out = wrapped;
    }
    if (bi128_is_zero(a) || bi128_is_zero(b)) {
        return false;
    }

    bu128_t ua = bi128_uabs(a);
    bu128_t ub = bi128_uabs(b);
    bu128_t umag;
    if (bu128_mul_overflow(ua, ub, &umag)) {
        return true;
    }

    bool neg = (a.hi < 0LL) != (b.hi < 0LL);
    if (!neg) {
        return (umag.hi & BI128_SIGN_BIT_U64) != 0ULL;
    }
    return bu128_cmp(umag, bu128_make(BI128_SIGN_BIT_U64, 0ULL)) > 0;
}

/* =========================================================================
 * Division & Modulo
 * ========================================================================= */
BI128_API bool bu128_divmod(bu128_t num, bu128_t den, bu128_t *out_q, bu128_t *out_r) {
    if (bu128_is_zero(den)) {
        return false;
    }

    int cmp = bu128_cmp(num, den);
    if (cmp < 0) {
        if (out_q) *out_q = BU128_ZERO;
        if (out_r) *out_r = num;
        return true;
    }
    if (cmp == 0) {
        if (out_q) *out_q = bu128_from_u64(1ULL);
        if (out_r) *out_r = BU128_ZERO;
        return true;
    }
    if (num.hi == 0ULL) {
        /* Since num > den > 0 and num.hi == 0, den.hi is also 0 */
        if (out_q) *out_q = bu128_from_u64(num.lo / den.lo);
        if (out_r) *out_r = bu128_from_u64(num.lo % den.lo);
        return true;
    }

    int shift = bu128_clz(den) - bu128_clz(num);
    bu128_t d = bu128_shl(den, (unsigned)shift);
    bu128_t q = BU128_ZERO;
    bu128_t r = num;

    for (int i = shift; i >= 0; --i) {
        q.hi = (q.hi << 1) | (q.lo >> 63);
        q.lo = (q.lo << 1);
        if (bu128_cmp(r, d) >= 0) {
            r = bu128_sub(r, d);
            q.lo |= 1ULL;
        }
        d.lo = (d.lo >> 1) | (d.hi << 63);
        d.hi = (d.hi >> 1);
    }

    if (out_q) *out_q = q;
    if (out_r) *out_r = r;
    return true;
}

BI128_API bu128_t bu128_div(bu128_t num, bu128_t den) {
    bu128_t q = BU128_ZERO;
    (void)bu128_divmod(num, den, &q, NULL);
    return q;
}

BI128_API bu128_t bu128_mod(bu128_t num, bu128_t den) {
    bu128_t r = BU128_ZERO;
    (void)bu128_divmod(num, den, NULL, &r);
    return r;
}

BI128_API bool bi128_divmod(bi128_t num, bi128_t den, bi128_t *out_q, bi128_t *out_r) {
    if (bi128_is_zero(den)) {
        return false;
    }
    if (bi128_eq(num, BI128_MIN) && den.hi == -1LL && den.lo == UINT64_MAX) {
        return false;
    }

    bu128_t unum = bi128_uabs(num);
    bu128_t uden = bi128_uabs(den);
    bu128_t uq = BU128_ZERO;
    bu128_t ur = BU128_ZERO;
    (void)bu128_divmod(unum, uden, &uq, &ur);

    bool q_neg = (num.hi < 0LL) != (den.hi < 0LL);
    bu128_t q_bits = q_neg ? bu128_neg(uq) : uq;
    bu128_t r_bits = (num.hi < 0LL) ? bu128_neg(ur) : ur;

    if (out_q) *out_q = bi128_from_u128(q_bits);
    if (out_r) *out_r = bi128_from_u128(r_bits);
    return true;
}

BI128_API bi128_t bi128_div(bi128_t num, bi128_t den) {
    bi128_t q = BI128_ZERO;
    if (!bi128_divmod(num, den, &q, NULL)) {
        if (bi128_eq(num, BI128_MIN) && den.hi == -1LL && den.lo == UINT64_MAX) {
            return BI128_MIN;
        }
        return BI128_ZERO;
    }
    return q;
}

BI128_API bi128_t bi128_mod(bi128_t num, bi128_t den) {
    bi128_t r = BI128_ZERO;
    (void)bi128_divmod(num, den, NULL, &r);
    return r;
}
/* --- End bi128_arith.c --- */

/* --- Begin bi128_bits_conv.c --- */
/*
 * bi128_bits_conv.c - Bitwise operations, UB-free shifts, bit scans, double & base-2..36 conversions
 */


/* =========================================================================
 * Bitwise Logic
 * ========================================================================= */
BI128_API bu128_t bu128_and(bu128_t a, bu128_t b) {
    return bu128_make(a.hi & b.hi, a.lo & b.lo);
}

BI128_API bu128_t bu128_or(bu128_t a, bu128_t b) {
    return bu128_make(a.hi | b.hi, a.lo | b.lo);
}

BI128_API bu128_t bu128_xor(bu128_t a, bu128_t b) {
    return bu128_make(a.hi ^ b.hi, a.lo ^ b.lo);
}

BI128_API bu128_t bu128_not(bu128_t v) {
    return bu128_make(~v.hi, ~v.lo);
}

BI128_API bi128_t bi128_and(bi128_t a, bi128_t b) {
    return bi128_from_u128(bu128_and(bu128_from_i128(a), bu128_from_i128(b)));
}

BI128_API bi128_t bi128_or(bi128_t a, bi128_t b) {
    return bi128_from_u128(bu128_or(bu128_from_i128(a), bu128_from_i128(b)));
}

BI128_API bi128_t bi128_xor(bi128_t a, bi128_t b) {
    return bi128_from_u128(bu128_xor(bu128_from_i128(a), bu128_from_i128(b)));
}

BI128_API bi128_t bi128_not(bi128_t v) {
    return bi128_from_u128(bu128_not(bu128_from_i128(v)));
}

/* =========================================================================
 * UB-Free Shifts (valid for all shift values 0..127 and >= 128)
 * ========================================================================= */
BI128_API bu128_t bu128_shl(bu128_t v, unsigned shift) {
    if (shift >= 128u) {
        return BU128_ZERO;
    }
    if (shift == 0u) {
        return v;
    }
    if (shift >= 64u) {
        return bu128_make(v.lo << (shift - 64u), 0ULL);
    }
    return bu128_make((v.hi << shift) | (v.lo >> (64u - shift)), v.lo << shift);
}

BI128_API bu128_t bu128_shr(bu128_t v, unsigned shift) {
    if (shift >= 128u) {
        return BU128_ZERO;
    }
    if (shift == 0u) {
        return v;
    }
    if (shift >= 64u) {
        return bu128_make(0ULL, v.hi >> (shift - 64u));
    }
    return bu128_make(v.hi >> shift, (v.lo >> shift) | (v.hi << (64u - shift)));
}

BI128_API bi128_t bi128_shl(bi128_t v, unsigned shift) {
    return bi128_from_u128(bu128_shl(bu128_from_i128(v), shift));
}

BI128_API bi128_t bi128_shr(bi128_t v, unsigned shift) {
    return bi128_from_u128(bu128_shr(bu128_from_i128(v), shift));
}

BI128_API bi128_t bi128_sar(bi128_t v, unsigned shift) {
    uint64_t fill = (v.hi < 0LL) ? UINT64_MAX : 0ULL;
    if (shift >= 128u) {
        return bi128_from_u128(bu128_make(fill, fill));
    }
    if (shift == 0u) {
        return v;
    }
    uint64_t uhi = (uint64_t)v.hi;
    if (shift >= 64u) {
        unsigned s = shift - 64u;
        uint64_t lo = (s == 0u) ? uhi : ((uhi >> s) | (fill << (64u - s)));
        return bi128_from_u128(bu128_make(fill, lo));
    }
    uint64_t lo = (v.lo >> shift) | (uhi << (64u - shift));
    uint64_t hi = (uhi >> shift) | (fill << (64u - shift));
    return bi128_from_u128(bu128_make(hi, lo));
}

/* =========================================================================
 * Portable C11 Bit Scans
 * ========================================================================= */
BI128_API int bu128_clz(bu128_t v) {
    if (v.hi != 0ULL) {
        return bi128_internal_clz64_nonzero(v.hi);
    }
    if (v.lo != 0ULL) {
        return 64 + bi128_internal_clz64_nonzero(v.lo);
    }
    return 128;
}

BI128_API int bu128_ctz(bu128_t v) {
    if (v.lo != 0ULL) {
        return bi128_internal_ctz64_nonzero(v.lo);
    }
    if (v.hi != 0ULL) {
        return 64 + bi128_internal_ctz64_nonzero(v.hi);
    }
    return 128;
}

BI128_API int bu128_popcount(bu128_t v) {
    return bi128_internal_popcount64(v.lo) + bi128_internal_popcount64(v.hi);
}

BI128_API int bu128_bit_width(bu128_t v) {
    return 128 - bu128_clz(v);
}

BI128_API int bi128_clz(bi128_t v) {
    return bu128_clz(bu128_from_i128(v));
}

BI128_API int bi128_ctz(bi128_t v) {
    return bu128_ctz(bu128_from_i128(v));
}

BI128_API int bi128_popcount(bi128_t v) {
    return bu128_popcount(bu128_from_i128(v));
}

/* =========================================================================
 * IEEE-754 `double` Conversions
 * ========================================================================= */
BI128_API double bu128_to_double(bu128_t v) {
    if (bu128_is_zero(v)) {
        return 0.0;
    }
    int bw = bu128_bit_width(v);
    if (bw <= 53) {
        return (double)v.lo;
    }
    /* Single exact IEEE-754 round-to-nearest-even across all 128 bits */
    unsigned shift = (unsigned)(bw - 53);
    uint64_t mant = bu128_shr(v, shift).lo;
    bu128_t rem = bu128_sub(v, bu128_shl(bu128_from_u64(mant), shift));
    bu128_t half = bu128_shl(bu128_from_u64(1ULL), shift - 1u);
    int cmp = bu128_cmp(rem, half);
    if (cmp > 0 || (cmp == 0 && (mant & 1ULL) != 0ULL)) {
        mant += 1ULL;
    }
    return ldexp((double)mant, (int)shift);
}

BI128_API double bi128_to_double(bi128_t v) {
    double mag = bu128_to_double(bi128_uabs(v));
    return (v.hi < 0LL) ? -mag : mag;
}

static bool bi128_internal_nonneg_trunc_double_to_u128(double t, bu128_t *out) {
    if (t == 0.0) {
        *out = BU128_ZERO;
        return true;
    }
    int exp = 0;
    double frac = frexp(t, &exp);
    uint64_t mant = (uint64_t)ldexp(frac, 53);
    if (exp >= 53) {
        *out = bu128_shl(bu128_from_u64(mant), (unsigned)(exp - 53));
    } else {
        *out = bu128_shr(bu128_from_u64(mant), (unsigned)(53 - exp));
    }
    return true;
}

BI128_API bool bu128_from_double(double d, bu128_t *out) {
    if (!out || !isfinite(d)) {
        return false;
    }
    double t = trunc(d);
    if (t < 0.0 || t >= ldexp(1.0, 128)) {
        return false;
    }
    return bi128_internal_nonneg_trunc_double_to_u128(t, out);
}

BI128_API bool bi128_from_double(double d, bi128_t *out) {
    if (!out || !isfinite(d)) {
        return false;
    }
    double t = trunc(d);
    double lim = ldexp(1.0, 127);
    if (t < -lim || t >= lim) {
        return false;
    }
    bu128_t mag = BU128_ZERO;
    (void)bi128_internal_nonneg_trunc_double_to_u128(fabs(t), &mag);
    if (t < 0.0) {
        *out = bi128_from_u128(bu128_neg(mag));
    } else {
        *out = bi128_from_u128(mag);
    }
    return true;
}

/* =========================================================================
 * Base 2..36 String Formatting & Parsing
 * ========================================================================= */
static const char bi128_internal_digits[37] = "0123456789abcdefghijklmnopqrstuvwxyz";

BI128_API bool bu128_to_string(bu128_t v, int base, char *buf, size_t buf_cap) {
    if (!buf || buf_cap == 0u || base < 2 || base > 36) {
        return false;
    }
    if (bu128_is_zero(v)) {
        if (buf_cap < 2u) {
            return false;
        }
        buf[0] = '0';
        buf[1] = '\0';
        return true;
    }

    char rev[132];
    size_t len = 0u;
    bu128_t b128 = bu128_from_u64((uint64_t)base);
    bu128_t cur = v;

    while (!bu128_is_zero(cur)) {
        bu128_t q = BU128_ZERO;
        bu128_t r = BU128_ZERO;
        (void)bu128_divmod(cur, b128, &q, &r);
        rev[len++] = bi128_internal_digits[r.lo];
        cur = q;
    }

    if (len + 1u > buf_cap) {
        return false;
    }
    for (size_t i = 0u; i < len; ++i) {
        buf[i] = rev[len - 1u - i];
    }
    buf[len] = '\0';
    return true;
}

BI128_API bool bi128_to_string(bi128_t v, int base, char *buf, size_t buf_cap) {
    if (!buf || buf_cap == 0u || base < 2 || base > 36) {
        return false;
    }
    if (v.hi < 0LL) {
        if (buf_cap < 3u) {
            return false;
        }
        if (!bu128_to_string(bi128_uabs(v), base, buf + 1, buf_cap - 1u)) {
            return false;
        }
        buf[0] = '-';
        return true;
    }
    return bu128_to_string(bu128_from_i128(v), base, buf, buf_cap);
}

static bool bi128_internal_parse_digits(const char *p, int base, bu128_t *out_mag) {
    int actual_base = base;
    if (base == 0) {
        if (p[0] == '0') {
            if (p[1] == 'x' || p[1] == 'X') {
                actual_base = 16;
                p += 2;
            } else if (p[1] == 'b' || p[1] == 'B') {
                actual_base = 2;
                p += 2;
            } else {
                actual_base = 8;
            }
        } else {
            actual_base = 10;
        }
    } else if (base == 16 && p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        p += 2;
    } else if (base == 2 && p[0] == '0' && (p[1] == 'b' || p[1] == 'B')) {
        p += 2;
    }

    if (*p == '\0') {
        return false;
    }

    bu128_t acc = BU128_ZERO;
    bu128_t b128 = bu128_from_u64((uint64_t)actual_base);

    for (; *p != '\0'; ++p) {
        int d = bi128_internal_char_to_digit((unsigned char)*p);
        if (d < 0 || d >= actual_base) {
            return false;
        }
        if (bu128_mul_overflow(acc, b128, &acc)) {
            return false;
        }
        if (bu128_add_overflow(acc, bu128_from_u64((uint64_t)d), &acc)) {
            return false;
        }
    }

    *out_mag = acc;
    return true;
}

BI128_API bool bu128_from_string(const char *str, int base, bu128_t *out) {
    if (!str || !out || (base != 0 && (base < 2 || base > 36))) {
        return false;
    }
    const char *p = str;
    while (bi128_internal_is_space((unsigned char)*p)) {
        ++p;
    }
    if (*p == '+') {
        ++p;
    } else if (*p == '-') {
        return false;
    }
    return bi128_internal_parse_digits(p, base, out);
}

BI128_API bool bi128_from_string(const char *str, int base, bi128_t *out) {
    if (!str || !out || (base != 0 && (base < 2 || base > 36))) {
        return false;
    }
    const char *p = str;
    while (bi128_internal_is_space((unsigned char)*p)) {
        ++p;
    }
    bool neg = false;
    if (*p == '+') {
        ++p;
    } else if (*p == '-') {
        neg = true;
        ++p;
    }

    bu128_t mag = BU128_ZERO;
    if (!bi128_internal_parse_digits(p, base, &mag)) {
        return false;
    }

    if (!neg) {
        if ((mag.hi & BI128_SIGN_BIT_U64) != 0ULL) {
            return false;
        }
        *out = bi128_from_u128(mag);
        return true;
    }

    if (bu128_cmp(mag, bu128_make(BI128_SIGN_BIT_U64, 0ULL)) > 0) {
        return false;
    }
    *out = bi128_from_u128(bu128_neg(mag));
    return true;
}
/* --- End bi128_bits_conv.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BI128_IMPLEMENTATION_INCLUDED */
#endif /* BI128_IMPLEMENTATION */
