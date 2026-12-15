/*
 * bcharconv_internal.h - Pure C11 128-bit arithmetic, pow5 tables, and HPD helpers
 */

#ifndef BCHARCONV_INTERNAL_H_INCLUDED
#define BCHARCONV_INTERNAL_H_INCLUDED

#include "bcharconv.h"
#include <limits.h>
#include <string.h>

#ifndef BCHARCONV_INTERNAL
#  if defined(BCHARCONV_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BCHARCONV_INTERNAL static __attribute__((unused))
#    else
#      define BCHARCONV_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BCHARCONV_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BCHARCONV_INTERNAL
#  endif
#endif

/* -------------------------------------------------------------------------
 * Portable 128-bit Unsigned Integer & Bit Manipulation Helpers
 * ------------------------------------------------------------------------- */
typedef struct bcharconv_u128 {
    uint64_t hi;
    uint64_t lo;
} bcharconv_u128_t;

static inline bcharconv_u128_t bcharconv_umul128(uint64_t a, uint64_t b) {
    uint64_t a_lo = (uint32_t)a;
    uint64_t a_hi = a >> 32u;
    uint64_t b_lo = (uint32_t)b;
    uint64_t b_hi = b >> 32u;

    uint64_t p0 = a_lo * b_lo;
    uint64_t p1 = a_lo * b_hi;
    uint64_t p2 = a_hi * b_lo;
    uint64_t p3 = a_hi * b_hi;

    uint64_t mid = (p0 >> 32u) + (uint32_t)p1 + (uint32_t)p2;
    bcharconv_u128_t r;
    r.hi = p3 + (p1 >> 32u) + (p2 >> 32u) + (mid >> 32u);
    r.lo = (p0 & UINT64_C(0xffffffff)) | (mid << 32u);
    return r;
}

static inline uint32_t bcharconv_clz64(uint64_t x) {
    if (x == 0) return 64u;
#if defined(__GNUC__) || defined(__clang__)
    return (uint32_t)__builtin_clzll(x);
#else
    uint32_t n = 0u;
    if ((x & UINT64_C(0xffffffff00000000)) == 0) { n += 32u; x <<= 32u; }
    if ((x & UINT64_C(0xffff000000000000)) == 0) { n += 16u; x <<= 16u; }
    if ((x & UINT64_C(0xff00000000000000)) == 0) { n += 8u;  x <<= 8u;  }
    if ((x & UINT64_C(0xf000000000000000)) == 0) { n += 4u;  x <<= 4u;  }
    if ((x & UINT64_C(0xc000000000000000)) == 0) { n += 2u;  x <<= 2u;  }
    if ((x & UINT64_C(0x8000000000000000)) == 0) { n += 1u; }
    return n;
#endif
}

static inline uint64_t bcharconv_f64_to_bits(double v) {
    uint64_t u = 0;
    memcpy(&u, &v, sizeof(u));
    return u;
}

static inline double bcharconv_bits_to_f64(uint64_t u) {
    double v = 0.0;
    memcpy(&v, &u, sizeof(v));
    return v;
}

static inline uint32_t bcharconv_f32_to_bits(float v) {
    uint32_t u = 0;
    memcpy(&u, &v, sizeof(u));
    return u;
}

static inline float bcharconv_bits_to_f32(uint32_t u) {
    float v = 0.0f;
    memcpy(&v, &u, sizeof(v));
    return v;
}

/* -------------------------------------------------------------------------
 * Fixed-Point Base-10 / Base-2 Logarithm Bounds (Exact for |e| <= 1100, |q| <= 348)
 * ------------------------------------------------------------------------- */
static inline int bcharconv_pow5_e2(int q) {
    /* Exact floor(q * log2(5)) + 1 for q in [-348, +348] */
    if (q >= 0) {
        return (int)(((uint32_t)q * 152170u) >> 16u) + 1;
    } else {
        uint32_t uq = (uint32_t)(-q);
        return -(int)(((uq * 152170u) + 65535u) >> 16u) + 1;
    }
}

static inline int bcharconv_floor_log10_pow2(int e) {
    /* Exact floor(e * log10(2)) for |e| <= 1100 */
    if (e >= 0) {
        return (int)(((uint32_t)e * 78913u) >> 18u);
    } else {
        uint32_t ue = (uint32_t)(-e);
        return -(int)(((ue * 78913u) + 262143u) >> 18u);
    }
}

static inline int bcharconv_floor_log10_pow2_3_4(int e) {
    /* Exact floor(log10(3 * 2^(e - 2))) for |e| <= 1100 */
    int64_t num = (int64_t)e * INT64_C(315653) - INT64_C(131008);
    if (num >= 0) {
        return (int)((uint64_t)num >> 20u);
    } else {
        uint64_t un = (uint64_t)(-num);
        return -(int)((un + UINT64_C(1048575)) >> 20u);
    }
}

/* -------------------------------------------------------------------------
 * Precomputed Normalized 128-bit `5^q` Table for `q` in [-348, +348]
 * ------------------------------------------------------------------------- */
#define BCHARCONV_POW5_MIN_EXP (-348)
#define BCHARCONV_POW5_MAX_EXP 348
#define BCHARCONV_POW5_COUNT   (BCHARCONV_POW5_MAX_EXP - BCHARCONV_POW5_MIN_EXP + 1)

BCHARCONV_INTERNAL bcharconv_u128_t bcharconv_pow5_get(int q);

/* -------------------------------------------------------------------------
 * Stack-Only High-Precision Decimal (HPD) for Exact Rounding & Formatting
 *   Value = (0 . digits[0] digits[1] ... digits[num_digits - 1]) * 10^dec_pt
 *   with sticky `truncated` flag for any nonzero digits beyond `BCHARCONV_HPD_CAP`.
 * ------------------------------------------------------------------------- */
#define BCHARCONV_HPD_CAP 832

typedef struct bcharconv_hpd {
    int32_t num_digits;
    int32_t dec_pt;
    bool    truncated;
    uint8_t digits[BCHARCONV_HPD_CAP];
} bcharconv_hpd_t;

BCHARCONV_INTERNAL void     bcharconv_hpd_from_u64(bcharconv_hpd_t *d, uint64_t v);
BCHARCONV_INTERNAL void     bcharconv_hpd_shift_pow2(bcharconv_hpd_t *d, int shift);
BCHARCONV_INTERNAL uint64_t bcharconv_hpd_round_int(const bcharconv_hpd_t *d);

#endif /* BCHARCONV_INTERNAL_H_INCLUDED */
