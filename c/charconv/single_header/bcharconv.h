/*
 * single_header/bcharconv.h - Single-Header Pure C11 Boost.Charconv Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BCHARCONV_IMPLEMENTATION
 *       #include "bcharconv.h"
 *     In all other files:
 *       #include "bcharconv.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BCHARCONV_HEADER_ONLY
 *       #include "bcharconv.h"
 */
#ifdef BCHARCONV_HEADER_ONLY
#  ifndef BCHARCONV_STATIC
#    define BCHARCONV_STATIC
#  endif
#  ifndef BCHARCONV_IMPLEMENTATION
#    define BCHARCONV_IMPLEMENTATION
#  endif
#endif

/*
 * bcharconv.h - Pure C11 Port of Boost.Charconv
 *
 * Zero-allocation, locale-independent high-speed numeric conversions
 * (`to_chars` and `from_chars`) in pure ISO C11:
 *   1. Exact Signed & Unsigned Integer Conversions (`i8`..`u64`):
 *      - Arbitrary bases `2..36`
 *      - Strict C++17 / Boost.Charconv `from_chars` grammar (no leading
 *        whitespace, no leading `+` sign, exact `INT*_MIN` / `UINT*_MAX`
 *        overflow detection without modifying output on failure).
 *   2. Exact IEEE-754 `float` (`f32`) & `double` (`f64`) Conversions:
 *      - Formats: `FIXED`, `SCIENTIFIC`, `HEX`, `GENERAL`
 *      - Shortest exact round-trip formatting via 128-bit Schubfach scaling
 *      - Arbitrary precision decimal & hexadecimal formatting via exact
 *        stack-only High-Precision Decimal (HPD) round-to-nearest-even
 *      - Fast Eisel-Lemire 64x64->128 mantissa scaling parser backed by exact
 *        HPD fallback for halfway ties, subnormals, and long decimals
 *      - Zero `strtod`, `strtof`, or `snprintf` locale dependence
 */

#ifndef BCHARCONV_H_INCLUDED
#define BCHARCONV_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BCHARCONV_API
#  if defined(BCHARCONV_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BCHARCONV_API static __attribute__((unused))
#    else
#      define BCHARCONV_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BCHARCONV_SHARED_BUILD)
#      define BCHARCONV_API __declspec(dllexport)
#    elif defined(BCHARCONV_SHARED)
#      define BCHARCONV_API __declspec(dllimport)
#    else
#      define BCHARCONV_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BCHARCONV_API __attribute__((visibility("default")))
#  else
#    define BCHARCONV_API
#  endif
#endif

/* -------------------------------------------------------------------------
 * Error Codes, Format Specifiers, & Result Structs
 * ------------------------------------------------------------------------- */
typedef enum bcharconv_errc {
    BCHARCONV_OK = 0,
    BCHARCONV_INVALID_ARGUMENT,
    BCHARCONV_RESULT_OUT_OF_RANGE,
    BCHARCONV_VALUE_TOO_LARGE
} bcharconv_errc_t;

BCHARCONV_API const char *bcharconv_err_str(bcharconv_errc_t ec);

typedef enum bcharconv_chars_format {
    BCHARCONV_FMT_SCIENTIFIC = 1,
    BCHARCONV_FMT_FIXED      = 2,
    BCHARCONV_FMT_GENERAL    = 3, /* BCHARCONV_FMT_FIXED | BCHARCONV_FMT_SCIENTIFIC */
    BCHARCONV_FMT_HEX        = 4
} bcharconv_chars_format_t;

typedef struct bcharconv_to_chars_result {
    char            *ptr;
    bcharconv_errc_t ec;
} bcharconv_to_chars_result_t;

typedef struct bcharconv_from_chars_result {
    const char      *ptr;
    bcharconv_errc_t ec;
} bcharconv_from_chars_result_t;

/* =========================================================================
 * 1. Integer `to_chars` (Bases 2..36, Lowercase 'a'..'z', Never NUL-Terminates)
 * ========================================================================= */
BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_i8(
    char *first, char *last, int8_t value, int base);
BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_u8(
    char *first, char *last, uint8_t value, int base);
BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_i16(
    char *first, char *last, int16_t value, int base);
BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_u16(
    char *first, char *last, uint16_t value, int base);
BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_i32(
    char *first, char *last, int32_t value, int base);
BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_u32(
    char *first, char *last, uint32_t value, int base);
BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_i64(
    char *first, char *last, int64_t value, int base);
BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_u64(
    char *first, char *last, uint64_t value, int base);

/* =========================================================================
 * 2. Integer `from_chars` (Bases 2..36, No Leading Whitespace or '+')
 * ========================================================================= */
BCHARCONV_API bcharconv_from_chars_result_t bcharconv_from_chars_i8(
    const char *first, const char *last, int8_t *out_value, int base);
BCHARCONV_API bcharconv_from_chars_result_t bcharconv_from_chars_u8(
    const char *first, const char *last, uint8_t *out_value, int base);
BCHARCONV_API bcharconv_from_chars_result_t bcharconv_from_chars_i16(
    const char *first, const char *last, int16_t *out_value, int base);
BCHARCONV_API bcharconv_from_chars_result_t bcharconv_from_chars_u16(
    const char *first, const char *last, uint16_t *out_value, int base);
BCHARCONV_API bcharconv_from_chars_result_t bcharconv_from_chars_i32(
    const char *first, const char *last, int32_t *out_value, int base);
BCHARCONV_API bcharconv_from_chars_result_t bcharconv_from_chars_u32(
    const char *first, const char *last, uint32_t *out_value, int base);
BCHARCONV_API bcharconv_from_chars_result_t bcharconv_from_chars_i64(
    const char *first, const char *last, int64_t *out_value, int base);
BCHARCONV_API bcharconv_from_chars_result_t bcharconv_from_chars_u64(
    const char *first, const char *last, uint64_t *out_value, int base);

#if !defined(__cplusplus) && defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 201112L)
#define BCHARCONV_TO_CHARS_INT(first, last, val, base) \
    _Generic((val), \
        int8_t:   bcharconv_to_chars_i8, \
        uint8_t:  bcharconv_to_chars_u8, \
        int16_t:  bcharconv_to_chars_i16, \
        uint16_t: bcharconv_to_chars_u16, \
        int32_t:  bcharconv_to_chars_i32, \
        uint32_t: bcharconv_to_chars_u32, \
        int64_t:  bcharconv_to_chars_i64, \
        uint64_t: bcharconv_to_chars_u64  \
    )((first), (last), (val), (base))

#define BCHARCONV_FROM_CHARS_INT(first, last, out_ptr, base) \
    _Generic((out_ptr), \
        int8_t *:   bcharconv_from_chars_i8, \
        uint8_t *:  bcharconv_from_chars_u8, \
        int16_t *:  bcharconv_from_chars_i16, \
        uint16_t *: bcharconv_from_chars_u16, \
        int32_t *:  bcharconv_from_chars_i32, \
        uint32_t *: bcharconv_from_chars_u32, \
        int64_t *:  bcharconv_from_chars_i64, \
        uint64_t *: bcharconv_from_chars_u64  \
    )((first), (last), (out_ptr), (base))
#endif

/* =========================================================================
 * 3. IEEE-754 `float` & `double` `to_chars` (Shortest & Precision-Specified)
 * ========================================================================= */
/* Shortest exact round-trip representation (picks shorter of fixed/scientific) */
BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_f32(
    char *first, char *last, float value);
BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_f64(
    char *first, char *last, double value);

/* Shortest exact round-trip representation in `FIXED`, `SCIENTIFIC`, `HEX`, or `GENERAL` */
BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_f32_fmt(
    char *first, char *last, float value, bcharconv_chars_format_t fmt);
BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_f64_fmt(
    char *first, char *last, double value, bcharconv_chars_format_t fmt);

/* Precision-specified representation (`FIXED`, `SCIENTIFIC`, `HEX`, or `GENERAL`) */
BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_f32_prec(
    char *first, char *last, float value, bcharconv_chars_format_t fmt, int precision);
BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_f64_prec(
    char *first, char *last, double value, bcharconv_chars_format_t fmt, int precision);

/* =========================================================================
 * 4. IEEE-754 `float` & `double` `from_chars` (Locale-Independent Exact RNE)
 * ========================================================================= */
BCHARCONV_API bcharconv_from_chars_result_t bcharconv_from_chars_f32(
    const char *first, const char *last, float *out_value, bcharconv_chars_format_t fmt);
BCHARCONV_API bcharconv_from_chars_result_t bcharconv_from_chars_f64(
    const char *first, const char *last, double *out_value, bcharconv_chars_format_t fmt);

#ifdef __cplusplus
}
#endif

#endif /* BCHARCONV_H_INCLUDED */

#ifdef BCHARCONV_IMPLEMENTATION
#ifndef BCHARCONV_IMPLEMENTATION_INCLUDED
#define BCHARCONV_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BCHARCONV_AMALGAMATED 1

/* --- Begin bcharconv_internal.h --- */
/*
 * bcharconv_internal.h - Pure C11 128-bit arithmetic, pow5 tables, and HPD helpers
 */

#ifndef BCHARCONV_INTERNAL_H_INCLUDED
#define BCHARCONV_INTERNAL_H_INCLUDED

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
/* --- End bcharconv_internal.h --- */

/* --- Begin bcharconv_tables.c --- */
/*
 * bcharconv_tables.c - Precomputed 128-bit pow5 table and stack-only HPD routines
 */


static const bcharconv_u128_t bcharconv_g_pow5_table[BCHARCONV_POW5_COUNT] = {
    { UINT64_C(0xfa8fd5a0081c0288), UINT64_C(0x1732c869cd60e453) },
    { UINT64_C(0x9c99e58405118195), UINT64_C(0x0e7fbd42205c8eb4) },
    { UINT64_C(0xc3c05ee50655e1fa), UINT64_C(0x521fac92a873b261) },
    { UINT64_C(0xf4b0769e47eb5a78), UINT64_C(0xe6a797b752909ef9) },
    { UINT64_C(0x98ee4a22ecf3188b), UINT64_C(0x9028bed2939a635c) },
    { UINT64_C(0xbf29dcaba82fdeae), UINT64_C(0x7432ee873880fc33) },
    { UINT64_C(0xeef453d6923bd65a), UINT64_C(0x113faa2906a13b3f) },
    { UINT64_C(0x9558b4661b6565f8), UINT64_C(0x4ac7ca59a424c507) },
    { UINT64_C(0xbaaee17fa23ebf76), UINT64_C(0x5d79bcf00d2df649) },
    { UINT64_C(0xe95a99df8ace6f53), UINT64_C(0xf4d82c2c107973dc) },
    { UINT64_C(0x91d8a02bb6c10594), UINT64_C(0x79071b9b8a4be869) },
    { UINT64_C(0xb64ec836a47146f9), UINT64_C(0x9748e2826cdee284) },
    { UINT64_C(0xe3e27a444d8d98b7), UINT64_C(0xfd1b1b2308169b25) },
    { UINT64_C(0x8e6d8c6ab0787f72), UINT64_C(0xfe30f0f5e50e20f7) },
    { UINT64_C(0xb208ef855c969f4f), UINT64_C(0xbdbd2d335e51a935) },
    { UINT64_C(0xde8b2b66b3bc4723), UINT64_C(0xad2c788035e61382) },
    { UINT64_C(0x8b16fb203055ac76), UINT64_C(0x4c3bcb5021afcc31) },
    { UINT64_C(0xaddcb9e83c6b1793), UINT64_C(0xdf4abe242a1bbf3d) },
    { UINT64_C(0xd953e8624b85dd78), UINT64_C(0xd71d6dad34a2af0d) },
    { UINT64_C(0x87d4713d6f33aa6b), UINT64_C(0x8672648c40e5ad68) },
    { UINT64_C(0xa9c98d8ccb009506), UINT64_C(0x680efdaf511f18c2) },
    { UINT64_C(0xd43bf0effdc0ba48), UINT64_C(0x0212bd1b2566def2) },
    { UINT64_C(0x84a57695fe98746d), UINT64_C(0x014bb630f7604b57) },
    { UINT64_C(0xa5ced43b7e3e9188), UINT64_C(0x419ea3bd35385e2d) },
    { UINT64_C(0xcf42894a5dce35ea), UINT64_C(0x52064cac828675b9) },
    { UINT64_C(0x818995ce7aa0e1b2), UINT64_C(0x7343efebd1940993) },
    { UINT64_C(0xa1ebfb4219491a1f), UINT64_C(0x1014ebe6c5f90bf8) },
    { UINT64_C(0xca66fa129f9b60a6), UINT64_C(0xd41a26e077774ef6) },
    { UINT64_C(0xfd00b897478238d0), UINT64_C(0x8920b098955522b4) },
    { UINT64_C(0x9e20735e8cb16382), UINT64_C(0x55b46e5f5d5535b0) },
    { UINT64_C(0xc5a890362fddbc62), UINT64_C(0xeb2189f734aa831d) },
    { UINT64_C(0xf712b443bbd52b7b), UINT64_C(0xa5e9ec7501d523e4) },
    { UINT64_C(0x9a6bb0aa55653b2d), UINT64_C(0x47b233c92125366e) },
    { UINT64_C(0xc1069cd4eabe89f8), UINT64_C(0x999ec0bb696e840a) },
    { UINT64_C(0xf148440a256e2c76), UINT64_C(0xc00670ea43ca250d) },
    { UINT64_C(0x96cd2a865764dbca), UINT64_C(0x380406926a5e5728) },
    { UINT64_C(0xbc807527ed3e12bc), UINT64_C(0xc605083704f5ecf2) },
    { UINT64_C(0xeba09271e88d976b), UINT64_C(0xf7864a44c633682e) },
    { UINT64_C(0x93445b8731587ea3), UINT64_C(0x7ab3ee6afbe0211d) },
    { UINT64_C(0xb8157268fdae9e4c), UINT64_C(0x5960ea05bad82964) },
    { UINT64_C(0xe61acf033d1a45df), UINT64_C(0x6fb92487298e33bd) },
    { UINT64_C(0x8fd0c16206306bab), UINT64_C(0xa5d3b6d479f8e056) },
    { UINT64_C(0xb3c4f1ba87bc8696), UINT64_C(0x8f48a4899877186c) },
    { UINT64_C(0xe0b62e2929aba83c), UINT64_C(0x331acdabfe94de87) },
    { UINT64_C(0x8c71dcd9ba0b4925), UINT64_C(0x9ff0c08b7f1d0b14) },
    { UINT64_C(0xaf8e5410288e1b6f), UINT64_C(0x07ecf0ae5ee44dd9) },
    { UINT64_C(0xdb71e91432b1a24a), UINT64_C(0xc9e82cd9f69d6150) },
    { UINT64_C(0x892731ac9faf056e), UINT64_C(0xbe311c083a225cd2) },
    { UINT64_C(0xab70fe17c79ac6ca), UINT64_C(0x6dbd630a48aaf406) },
    { UINT64_C(0xd64d3d9db981787d), UINT64_C(0x092cbbccdad5b108) },
    { UINT64_C(0x85f0468293f0eb4e), UINT64_C(0x25bbf56008c58ea5) },
    { UINT64_C(0xa76c582338ed2621), UINT64_C(0xaf2af2b80af6f24e) },
    { UINT64_C(0xd1476e2c07286faa), UINT64_C(0x1af5af660db4aee1) },
    { UINT64_C(0x82cca4db847945ca), UINT64_C(0x50d98d9fc890ed4d) },
    { UINT64_C(0xa37fce126597973c), UINT64_C(0xe50ff107bab528a0) },
    { UINT64_C(0xcc5fc196fefd7d0c), UINT64_C(0x1e53ed49a96272c8) },
    { UINT64_C(0xff77b1fcbebcdc4f), UINT64_C(0x25e8e89c13bb0f7a) },
    { UINT64_C(0x9faacf3df73609b1), UINT64_C(0x77b191618c54e9ac) },
    { UINT64_C(0xc795830d75038c1d), UINT64_C(0xd59df5b9ef6a2417) },
    { UINT64_C(0xf97ae3d0d2446f25), UINT64_C(0x4b0573286b44ad1d) },
    { UINT64_C(0x9becce62836ac577), UINT64_C(0x4ee367f9430aec32) },
    { UINT64_C(0xc2e801fb244576d5), UINT64_C(0x229c41f793cda73f) },
    { UINT64_C(0xf3a20279ed56d48a), UINT64_C(0x6b43527578c1110f) },
    { UINT64_C(0x9845418c345644d6), UINT64_C(0x830a13896b78aaa9) },
    { UINT64_C(0xbe5691ef416bd60c), UINT64_C(0x23cc986bc656d553) },
    { UINT64_C(0xedec366b11c6cb8f), UINT64_C(0x2cbfbe86b7ec8aa8) },
    { UINT64_C(0x94b3a202eb1c3f39), UINT64_C(0x7bf7d71432f3d6a9) },
    { UINT64_C(0xb9e08a83a5e34f07), UINT64_C(0xdaf5ccd93fb0cc53) },
    { UINT64_C(0xe858ad248f5c22c9), UINT64_C(0xd1b3400f8f9cff68) },
    { UINT64_C(0x91376c36d99995be), UINT64_C(0x23100809b9c21fa1) },
    { UINT64_C(0xb58547448ffffb2d), UINT64_C(0xabd40a0c2832a78a) },
    { UINT64_C(0xe2e69915b3fff9f9), UINT64_C(0x16c90c8f323f516c) },
    { UINT64_C(0x8dd01fad907ffc3b), UINT64_C(0xae3da7d97f6792e3) },
    { UINT64_C(0xb1442798f49ffb4a), UINT64_C(0x99cd11cfdf41779c) },
    { UINT64_C(0xdd95317f31c7fa1d), UINT64_C(0x40405643d711d583) },
    { UINT64_C(0x8a7d3eef7f1cfc52), UINT64_C(0x482835ea666b2572) },
    { UINT64_C(0xad1c8eab5ee43b66), UINT64_C(0xda3243650005eecf) },
    { UINT64_C(0xd863b256369d4a40), UINT64_C(0x90bed43e40076a82) },
    { UINT64_C(0x873e4f75e2224e68), UINT64_C(0x5a7744a6e804a291) },
    { UINT64_C(0xa90de3535aaae202), UINT64_C(0x711515d0a205cb36) },
    { UINT64_C(0xd3515c2831559a83), UINT64_C(0x0d5a5b44ca873e03) },
    { UINT64_C(0x8412d9991ed58091), UINT64_C(0xe858790afe9486c2) },
    { UINT64_C(0xa5178fff668ae0b6), UINT64_C(0x626e974dbe39a872) },
    { UINT64_C(0xce5d73ff402d98e3), UINT64_C(0xfb0a3d212dc8128f) },
    { UINT64_C(0x80fa687f881c7f8e), UINT64_C(0x7ce66634bc9d0b99) },
    { UINT64_C(0xa139029f6a239f72), UINT64_C(0x1c1fffc1ebc44e80) },
    { UINT64_C(0xc987434744ac874e), UINT64_C(0xa327ffb266b56220) },
    { UINT64_C(0xfbe9141915d7a922), UINT64_C(0x4bf1ff9f0062baa8) },
    { UINT64_C(0x9d71ac8fada6c9b5), UINT64_C(0x6f773fc3603db4a9) },
    { UINT64_C(0xc4ce17b399107c22), UINT64_C(0xcb550fb4384d21d3) },
    { UINT64_C(0xf6019da07f549b2b), UINT64_C(0x7e2a53a146606a48) },
    { UINT64_C(0x99c102844f94e0fb), UINT64_C(0x2eda7444cbfc426d) },
    { UINT64_C(0xc0314325637a1939), UINT64_C(0xfa911155fefb5308) },
    { UINT64_C(0xf03d93eebc589f88), UINT64_C(0x793555ab7eba27ca) },
    { UINT64_C(0x96267c7535b763b5), UINT64_C(0x4bc1558b2f3458de) },
    { UINT64_C(0xbbb01b9283253ca2), UINT64_C(0x9eb1aaedfb016f16) },
    { UINT64_C(0xea9c227723ee8bcb), UINT64_C(0x465e15a979c1cadc) },
    { UINT64_C(0x92a1958a7675175f), UINT64_C(0x0bfacd89ec191ec9) },
    { UINT64_C(0xb749faed14125d36), UINT64_C(0xcef980ec671f667b) },
    { UINT64_C(0xe51c79a85916f484), UINT64_C(0x82b7e12780e7401a) },
    { UINT64_C(0x8f31cc0937ae58d2), UINT64_C(0xd1b2ecb8b0908810) },
    { UINT64_C(0xb2fe3f0b8599ef07), UINT64_C(0x861fa7e6dcb4aa15) },
    { UINT64_C(0xdfbdcece67006ac9), UINT64_C(0x67a791e093e1d49a) },
    { UINT64_C(0x8bd6a141006042bd), UINT64_C(0xe0c8bb2c5c6d24e0) },
    { UINT64_C(0xaecc49914078536d), UINT64_C(0x58fae9f773886e18) },
    { UINT64_C(0xda7f5bf590966848), UINT64_C(0xaf39a475506a899e) },
    { UINT64_C(0x888f99797a5e012d), UINT64_C(0x6d8406c952429603) },
    { UINT64_C(0xaab37fd7d8f58178), UINT64_C(0xc8e5087ba6d33b83) },
    { UINT64_C(0xd5605fcdcf32e1d6), UINT64_C(0xfb1e4a9a90880a64) },
    { UINT64_C(0x855c3be0a17fcd26), UINT64_C(0x5cf2eea09a55067f) },
    { UINT64_C(0xa6b34ad8c9dfc06f), UINT64_C(0xf42faa48c0ea481e) },
    { UINT64_C(0xd0601d8efc57b08b), UINT64_C(0xf13b94daf124da26) },
    { UINT64_C(0x823c12795db6ce57), UINT64_C(0x76c53d08d6b70858) },
    { UINT64_C(0xa2cb1717b52481ed), UINT64_C(0x54768c4b0c64ca6e) },
    { UINT64_C(0xcb7ddcdda26da268), UINT64_C(0xa9942f5dcf7dfd09) },
    { UINT64_C(0xfe5d54150b090b02), UINT64_C(0xd3f93b35435d7c4c) },
    { UINT64_C(0x9efa548d26e5a6e1), UINT64_C(0xc47bc5014a1a6daf) },
    { UINT64_C(0xc6b8e9b0709f109a), UINT64_C(0x359ab6419ca1091b) },
    { UINT64_C(0xf867241c8cc6d4c0), UINT64_C(0xc30163d203c94b62) },
    { UINT64_C(0x9b407691d7fc44f8), UINT64_C(0x79e0de63425dcf1d) },
    { UINT64_C(0xc21094364dfb5636), UINT64_C(0x985915fc12f542e4) },
    { UINT64_C(0xf294b943e17a2bc4), UINT64_C(0x3e6f5b7b17b2939d) },
    { UINT64_C(0x979cf3ca6cec5b5a), UINT64_C(0xa705992ceecf9c42) },
    { UINT64_C(0xbd8430bd08277231), UINT64_C(0x50c6ff782a838353) },
    { UINT64_C(0xece53cec4a314ebd), UINT64_C(0xa4f8bf5635246428) },
    { UINT64_C(0x940f4613ae5ed136), UINT64_C(0x871b7795e136be99) },
    { UINT64_C(0xb913179899f68584), UINT64_C(0x28e2557b59846e3f) },
    { UINT64_C(0xe757dd7ec07426e5), UINT64_C(0x331aeada2fe589cf) },
    { UINT64_C(0x9096ea6f3848984f), UINT64_C(0x3ff0d2c85def7621) },
    { UINT64_C(0xb4bca50b065abe63), UINT64_C(0x0fed077a756b53a9) },
    { UINT64_C(0xe1ebce4dc7f16dfb), UINT64_C(0xd3e8495912c62894) },
    { UINT64_C(0x8d3360f09cf6e4bd), UINT64_C(0x64712dd7abbbd95c) },
    { UINT64_C(0xb080392cc4349dec), UINT64_C(0xbd8d794d96aacfb3) },
    { UINT64_C(0xdca04777f541c567), UINT64_C(0xecf0d7a0fc5583a0) },
    { UINT64_C(0x89e42caaf9491b60), UINT64_C(0xf41686c49db57244) },
    { UINT64_C(0xac5d37d5b79b6239), UINT64_C(0x311c2875c522ced5) },
    { UINT64_C(0xd77485cb25823ac7), UINT64_C(0x7d633293366b828b) },
    { UINT64_C(0x86a8d39ef77164bc), UINT64_C(0xae5dff9c02033197) },
    { UINT64_C(0xa8530886b54dbdeb), UINT64_C(0xd9f57f830283fdfc) },
    { UINT64_C(0xd267caa862a12d66), UINT64_C(0xd072df63c324fd7b) },
    { UINT64_C(0x8380dea93da4bc60), UINT64_C(0x4247cb9e59f71e6d) },
    { UINT64_C(0xa46116538d0deb78), UINT64_C(0x52d9be85f074e608) },
    { UINT64_C(0xcd795be870516656), UINT64_C(0x67902e276c921f8b) },
    { UINT64_C(0x806bd9714632dff6), UINT64_C(0x00ba1cd8a3db53b6) },
    { UINT64_C(0xa086cfcd97bf97f3), UINT64_C(0x80e8a40eccd228a4) },
    { UINT64_C(0xc8a883c0fdaf7df0), UINT64_C(0x6122cd128006b2cd) },
    { UINT64_C(0xfad2a4b13d1b5d6c), UINT64_C(0x796b805720085f81) },
    { UINT64_C(0x9cc3a6eec6311a63), UINT64_C(0xcbe3303674053bb0) },
    { UINT64_C(0xc3f490aa77bd60fc), UINT64_C(0xbedbfc4411068a9c) },
    { UINT64_C(0xf4f1b4d515acb93b), UINT64_C(0xee92fb5515482d44) },
    { UINT64_C(0x991711052d8bf3c5), UINT64_C(0x751bdd152d4d1c4a) },
    { UINT64_C(0xbf5cd54678eef0b6), UINT64_C(0xd262d45a78a0635d) },
    { UINT64_C(0xef340a98172aace4), UINT64_C(0x86fb897116c87c34) },
    { UINT64_C(0x9580869f0e7aac0e), UINT64_C(0xd45d35e6ae3d4da0) },
    { UINT64_C(0xbae0a846d2195712), UINT64_C(0x8974836059cca109) },
    { UINT64_C(0xe998d258869facd7), UINT64_C(0x2bd1a438703fc94b) },
    { UINT64_C(0x91ff83775423cc06), UINT64_C(0x7b6306a34627ddcf) },
    { UINT64_C(0xb67f6455292cbf08), UINT64_C(0x1a3bc84c17b1d542) },
    { UINT64_C(0xe41f3d6a7377eeca), UINT64_C(0x20caba5f1d9e4a93) },
    { UINT64_C(0x8e938662882af53e), UINT64_C(0x547eb47b7282ee9c) },
    { UINT64_C(0xb23867fb2a35b28d), UINT64_C(0xe99e619a4f23aa43) },
    { UINT64_C(0xdec681f9f4c31f31), UINT64_C(0x6405fa00e2ec94d4) },
    { UINT64_C(0x8b3c113c38f9f37e), UINT64_C(0xde83bc408dd3dd04) },
    { UINT64_C(0xae0b158b4738705e), UINT64_C(0x9624ab50b148d445) },
    { UINT64_C(0xd98ddaee19068c76), UINT64_C(0x3badd624dd9b0957) },
    { UINT64_C(0x87f8a8d4cfa417c9), UINT64_C(0xe54ca5d70a80e5d6) },
    { UINT64_C(0xa9f6d30a038d1dbc), UINT64_C(0x5e9fcf4ccd211f4c) },
    { UINT64_C(0xd47487cc8470652b), UINT64_C(0x7647c3200069671f) },
    { UINT64_C(0x84c8d4dfd2c63f3b), UINT64_C(0x29ecd9f40041e073) },
    { UINT64_C(0xa5fb0a17c777cf09), UINT64_C(0xf468107100525890) },
    { UINT64_C(0xcf79cc9db955c2cc), UINT64_C(0x7182148d4066eeb4) },
    { UINT64_C(0x81ac1fe293d599bf), UINT64_C(0xc6f14cd848405530) },
    { UINT64_C(0xa21727db38cb002f), UINT64_C(0xb8ada00e5a506a7c) },
    { UINT64_C(0xca9cf1d206fdc03b), UINT64_C(0xa6d90811f0e4851c) },
    { UINT64_C(0xfd442e4688bd304a), UINT64_C(0x908f4a166d1da663) },
    { UINT64_C(0x9e4a9cec15763e2e), UINT64_C(0x9a598e4e043287fe) },
    { UINT64_C(0xc5dd44271ad3cdba), UINT64_C(0x40eff1e1853f29fd) },
    { UINT64_C(0xf7549530e188c128), UINT64_C(0xd12bee59e68ef47c) },
    { UINT64_C(0x9a94dd3e8cf578b9), UINT64_C(0x82bb74f8301958ce) },
    { UINT64_C(0xc13a148e3032d6e7), UINT64_C(0xe36a52363c1faf01) },
    { UINT64_C(0xf18899b1bc3f8ca1), UINT64_C(0xdc44e6c3cb279ac1) },
    { UINT64_C(0x96f5600f15a7b7e5), UINT64_C(0x29ab103a5ef8c0b9) },
    { UINT64_C(0xbcb2b812db11a5de), UINT64_C(0x7415d448f6b6f0e7) },
    { UINT64_C(0xebdf661791d60f56), UINT64_C(0x111b495b3464ad21) },
    { UINT64_C(0x936b9fcebb25c995), UINT64_C(0xcab10dd900beec34) },
    { UINT64_C(0xb84687c269ef3bfb), UINT64_C(0x3d5d514f40eea742) },
    { UINT64_C(0xe65829b3046b0afa), UINT64_C(0x0cb4a5a3112a5112) },
    { UINT64_C(0x8ff71a0fe2c2e6dc), UINT64_C(0x47f0e785eaba72ab) },
    { UINT64_C(0xb3f4e093db73a093), UINT64_C(0x59ed216765690f56) },
    { UINT64_C(0xe0f218b8d25088b8), UINT64_C(0x306869c13ec3532c) },
    { UINT64_C(0x8c974f7383725573), UINT64_C(0x1e414218c73a13fb) },
    { UINT64_C(0xafbd2350644eeacf), UINT64_C(0xe5d1929ef90898fa) },
    { UINT64_C(0xdbac6c247d62a583), UINT64_C(0xdf45f746b74abf39) },
    { UINT64_C(0x894bc396ce5da772), UINT64_C(0x6b8bba8c328eb783) },
    { UINT64_C(0xab9eb47c81f5114f), UINT64_C(0x066ea92f3f326564) },
    { UINT64_C(0xd686619ba27255a2), UINT64_C(0xc80a537b0efefebd) },
    { UINT64_C(0x8613fd0145877585), UINT64_C(0xbd06742ce95f5f36) },
    { UINT64_C(0xa798fc4196e952e7), UINT64_C(0x2c48113823b73704) },
    { UINT64_C(0xd17f3b51fca3a7a0), UINT64_C(0xf75a15862ca504c5) },
    { UINT64_C(0x82ef85133de648c4), UINT64_C(0x9a984d73dbe722fb) },
    { UINT64_C(0xa3ab66580d5fdaf5), UINT64_C(0xc13e60d0d2e0ebba) },
    { UINT64_C(0xcc963fee10b7d1b3), UINT64_C(0x318df905079926a8) },
    { UINT64_C(0xffbbcfe994e5c61f), UINT64_C(0xfdf17746497f7052) },
    { UINT64_C(0x9fd561f1fd0f9bd3), UINT64_C(0xfeb6ea8bedefa633) },
    { UINT64_C(0xc7caba6e7c5382c8), UINT64_C(0xfe64a52ee96b8fc0) },
    { UINT64_C(0xf9bd690a1b68637b), UINT64_C(0x3dfdce7aa3c673b0) },
    { UINT64_C(0x9c1661a651213e2d), UINT64_C(0x06bea10ca65c084e) },
    { UINT64_C(0xc31bfa0fe5698db8), UINT64_C(0x486e494fcff30a62) },
    { UINT64_C(0xf3e2f893dec3f126), UINT64_C(0x5a89dba3c3efccfa) },
    { UINT64_C(0x986ddb5c6b3a76b7), UINT64_C(0xf89629465a75e01c) },
    { UINT64_C(0xbe89523386091465), UINT64_C(0xf6bbb397f1135823) },
    { UINT64_C(0xee2ba6c0678b597f), UINT64_C(0x746aa07ded582e2c) },
    { UINT64_C(0x94db483840b717ef), UINT64_C(0xa8c2a44eb4571cdc) },
    { UINT64_C(0xba121a4650e4ddeb), UINT64_C(0x92f34d62616ce413) },
    { UINT64_C(0xe896a0d7e51e1566), UINT64_C(0x77b020baf9c81d17) },
    { UINT64_C(0x915e2486ef32cd60), UINT64_C(0x0ace1474dc1d122e) },
    { UINT64_C(0xb5b5ada8aaff80b8), UINT64_C(0x0d819992132456ba) },
    { UINT64_C(0xe3231912d5bf60e6), UINT64_C(0x10e1fff697ed6c69) },
    { UINT64_C(0x8df5efabc5979c8f), UINT64_C(0xca8d3ffa1ef463c1) },
    { UINT64_C(0xb1736b96b6fd83b3), UINT64_C(0xbd308ff8a6b17cb2) },
    { UINT64_C(0xddd0467c64bce4a0), UINT64_C(0xac7cb3f6d05ddbde) },
    { UINT64_C(0x8aa22c0dbef60ee4), UINT64_C(0x6bcdf07a423aa96b) },
    { UINT64_C(0xad4ab7112eb3929d), UINT64_C(0x86c16c98d2c953c6) },
    { UINT64_C(0xd89d64d57a607744), UINT64_C(0xe871c7bf077ba8b7) },
    { UINT64_C(0x87625f056c7c4a8b), UINT64_C(0x11471cd764ad4972) },
    { UINT64_C(0xa93af6c6c79b5d2d), UINT64_C(0xd598e40d3dd89bcf) },
    { UINT64_C(0xd389b47879823479), UINT64_C(0x4aff1d108d4ec2c3) },
    { UINT64_C(0x843610cb4bf160cb), UINT64_C(0xcedf722a585139ba) },
    { UINT64_C(0xa54394fe1eedb8fe), UINT64_C(0xc2974eb4ee658828) },
    { UINT64_C(0xce947a3da6a9273e), UINT64_C(0x733d226229feea32) },
    { UINT64_C(0x811ccc668829b887), UINT64_C(0x0806357d5a3f525f) },
    { UINT64_C(0xa163ff802a3426a8), UINT64_C(0xca07c2dcb0cf26f7) },
    { UINT64_C(0xc9bcff6034c13052), UINT64_C(0xfc89b393dd02f0b5) },
    { UINT64_C(0xfc2c3f3841f17c67), UINT64_C(0xbbac2078d443ace2) },
    { UINT64_C(0x9d9ba7832936edc0), UINT64_C(0xd54b944b84aa4c0d) },
    { UINT64_C(0xc5029163f384a931), UINT64_C(0x0a9e795e65d4df11) },
    { UINT64_C(0xf64335bcf065d37d), UINT64_C(0x4d4617b5ff4a16d5) },
    { UINT64_C(0x99ea0196163fa42e), UINT64_C(0x504bced1bf8e4e45) },
    { UINT64_C(0xc06481fb9bcf8d39), UINT64_C(0xe45ec2862f71e1d6) },
    { UINT64_C(0xf07da27a82c37088), UINT64_C(0x5d767327bb4e5a4c) },
    { UINT64_C(0x964e858c91ba2655), UINT64_C(0x3a6a07f8d510f86f) },
    { UINT64_C(0xbbe226efb628afea), UINT64_C(0x890489f70a55368b) },
    { UINT64_C(0xeadab0aba3b2dbe5), UINT64_C(0x2b45ac74ccea842e) },
    { UINT64_C(0x92c8ae6b464fc96f), UINT64_C(0x3b0b8bc90012929d) },
    { UINT64_C(0xb77ada0617e3bbcb), UINT64_C(0x09ce6ebb40173744) },
    { UINT64_C(0xe55990879ddcaabd), UINT64_C(0xcc420a6a101d0515) },
    { UINT64_C(0x8f57fa54c2a9eab6), UINT64_C(0x9fa946824a12232d) },
    { UINT64_C(0xb32df8e9f3546564), UINT64_C(0x47939822dc96abf9) },
    { UINT64_C(0xdff9772470297ebd), UINT64_C(0x59787e2b93bc56f7) },
    { UINT64_C(0x8bfbea76c619ef36), UINT64_C(0x57eb4edb3c55b65a) },
    { UINT64_C(0xaefae51477a06b03), UINT64_C(0xede622920b6b23f1) },
    { UINT64_C(0xdab99e59958885c4), UINT64_C(0xe95fab368e45eced) },
    { UINT64_C(0x88b402f7fd75539b), UINT64_C(0x11dbcb0218ebb414) },
    { UINT64_C(0xaae103b5fcd2a881), UINT64_C(0xd652bdc29f26a119) },
    { UINT64_C(0xd59944a37c0752a2), UINT64_C(0x4be76d3346f0495f) },
    { UINT64_C(0x857fcae62d8493a5), UINT64_C(0x6f70a4400c562ddb) },
    { UINT64_C(0xa6dfbd9fb8e5b88e), UINT64_C(0xcb4ccd500f6bb952) },
    { UINT64_C(0xd097ad07a71f26b2), UINT64_C(0x7e2000a41346a7a7) },
    { UINT64_C(0x825ecc24c873782f), UINT64_C(0x8ed400668c0c28c8) },
    { UINT64_C(0xa2f67f2dfa90563b), UINT64_C(0x728900802f0f32fa) },
    { UINT64_C(0xcbb41ef979346bca), UINT64_C(0x4f2b40a03ad2ffb9) },
    { UINT64_C(0xfea126b7d78186bc), UINT64_C(0xe2f610c84987bfa8) },
    { UINT64_C(0x9f24b832e6b0f436), UINT64_C(0x0dd9ca7d2df4d7c9) },
    { UINT64_C(0xc6ede63fa05d3143), UINT64_C(0x91503d1c79720dbb) },
    { UINT64_C(0xf8a95fcf88747d94), UINT64_C(0x75a44c6397ce912a) },
    { UINT64_C(0x9b69dbe1b548ce7c), UINT64_C(0xc986afbe3ee11aba) },
    { UINT64_C(0xc24452da229b021b), UINT64_C(0xfbe85badce996168) },
    { UINT64_C(0xf2d56790ab41c2a2), UINT64_C(0xfae27299423fb9c3) },
    { UINT64_C(0x97c560ba6b0919a5), UINT64_C(0xdccd879fc967d41a) },
    { UINT64_C(0xbdb6b8e905cb600f), UINT64_C(0x5400e987bbc1c920) },
    { UINT64_C(0xed246723473e3813), UINT64_C(0x290123e9aab23b68) },
    { UINT64_C(0x9436c0760c86e30b), UINT64_C(0xf9a0b6720aaf6521) },
    { UINT64_C(0xb94470938fa89bce), UINT64_C(0xf808e40e8d5b3e69) },
    { UINT64_C(0xe7958cb87392c2c2), UINT64_C(0xb60b1d1230b20e04) },
    { UINT64_C(0x90bd77f3483bb9b9), UINT64_C(0xb1c6f22b5e6f48c2) },
    { UINT64_C(0xb4ecd5f01a4aa828), UINT64_C(0x1e38aeb6360b1af3) },
    { UINT64_C(0xe2280b6c20dd5232), UINT64_C(0x25c6da63c38de1b0) },
    { UINT64_C(0x8d590723948a535f), UINT64_C(0x579c487e5a38ad0e) },
    { UINT64_C(0xb0af48ec79ace837), UINT64_C(0x2d835a9df0c6d851) },
    { UINT64_C(0xdcdb1b2798182244), UINT64_C(0xf8e431456cf88e65) },
    { UINT64_C(0x8a08f0f8bf0f156b), UINT64_C(0x1b8e9ecb641b58ff) },
    { UINT64_C(0xac8b2d36eed2dac5), UINT64_C(0xe272467e3d222f3f) },
    { UINT64_C(0xd7adf884aa879177), UINT64_C(0x5b0ed81dcc6abb0f) },
    { UINT64_C(0x86ccbb52ea94baea), UINT64_C(0x98e947129fc2b4e9) },
    { UINT64_C(0xa87fea27a539e9a5), UINT64_C(0x3f2398d747b36224) },
    { UINT64_C(0xd29fe4b18e88640e), UINT64_C(0x8eec7f0d19a03aad) },
    { UINT64_C(0x83a3eeeef9153e89), UINT64_C(0x1953cf68300424ac) },
    { UINT64_C(0xa48ceaaab75a8e2b), UINT64_C(0x5fa8c3423c052dd7) },
    { UINT64_C(0xcdb02555653131b6), UINT64_C(0x3792f412cb06794d) },
    { UINT64_C(0x808e17555f3ebf11), UINT64_C(0xe2bbd88bbee40bd0) },
    { UINT64_C(0xa0b19d2ab70e6ed6), UINT64_C(0x5b6aceaeae9d0ec4) },
    { UINT64_C(0xc8de047564d20a8b), UINT64_C(0xf245825a5a445275) },
    { UINT64_C(0xfb158592be068d2e), UINT64_C(0xeed6e2f0f0d56712) },
    { UINT64_C(0x9ced737bb6c4183d), UINT64_C(0x55464dd69685606b) },
    { UINT64_C(0xc428d05aa4751e4c), UINT64_C(0xaa97e14c3c26b886) },
    { UINT64_C(0xf53304714d9265df), UINT64_C(0xd53dd99f4b3066a8) },
    { UINT64_C(0x993fe2c6d07b7fab), UINT64_C(0xe546a8038efe4029) },
    { UINT64_C(0xbf8fdb78849a5f96), UINT64_C(0xde98520472bdd033) },
    { UINT64_C(0xef73d256a5c0f77c), UINT64_C(0x963e66858f6d4440) },
    { UINT64_C(0x95a8637627989aad), UINT64_C(0xdde7001379a44aa8) },
    { UINT64_C(0xbb127c53b17ec159), UINT64_C(0x5560c018580d5d52) },
    { UINT64_C(0xe9d71b689dde71af), UINT64_C(0xaab8f01e6e10b4a6) },
    { UINT64_C(0x9226712162ab070d), UINT64_C(0xcab3961304ca70e8) },
    { UINT64_C(0xb6b00d69bb55c8d1), UINT64_C(0x3d607b97c5fd0d22) },
    { UINT64_C(0xe45c10c42a2b3b05), UINT64_C(0x8cb89a7db77c506a) },
    { UINT64_C(0x8eb98a7a9a5b04e3), UINT64_C(0x77f3608e92adb242) },
    { UINT64_C(0xb267ed1940f1c61c), UINT64_C(0x55f038b237591ed3) },
    { UINT64_C(0xdf01e85f912e37a3), UINT64_C(0x6b6c46dec52f6688) },
    { UINT64_C(0x8b61313bbabce2c6), UINT64_C(0x2323ac4b3b3da015) },
    { UINT64_C(0xae397d8aa96c1b77), UINT64_C(0xabec975e0a0d081a) },
    { UINT64_C(0xd9c7dced53c72255), UINT64_C(0x96e7bd358c904a21) },
    { UINT64_C(0x881cea14545c7575), UINT64_C(0x7e50d64177da2e54) },
    { UINT64_C(0xaa242499697392d2), UINT64_C(0xdde50bd1d5d0b9e9) },
    { UINT64_C(0xd4ad2dbfc3d07787), UINT64_C(0x955e4ec64b44e864) },
    { UINT64_C(0x84ec3c97da624ab4), UINT64_C(0xbd5af13bef0b113e) },
    { UINT64_C(0xa6274bbdd0fadd61), UINT64_C(0xecb1ad8aeacdd58e) },
    { UINT64_C(0xcfb11ead453994ba), UINT64_C(0x67de18eda5814af2) },
    { UINT64_C(0x81ceb32c4b43fcf4), UINT64_C(0x80eacf948770ced7) },
    { UINT64_C(0xa2425ff75e14fc31), UINT64_C(0xa1258379a94d028d) },
    { UINT64_C(0xcad2f7f5359a3b3e), UINT64_C(0x096ee45813a04330) },
    { UINT64_C(0xfd87b5f28300ca0d), UINT64_C(0x8bca9d6e188853fc) },
    { UINT64_C(0x9e74d1b791e07e48), UINT64_C(0x775ea264cf55347d) },
    { UINT64_C(0xc612062576589dda), UINT64_C(0x95364afe032a819d) },
    { UINT64_C(0xf79687aed3eec551), UINT64_C(0x3a83ddbd83f52204) },
    { UINT64_C(0x9abe14cd44753b52), UINT64_C(0xc4926a9672793542) },
    { UINT64_C(0xc16d9a0095928a27), UINT64_C(0x75b7053c0f178293) },
    { UINT64_C(0xf1c90080baf72cb1), UINT64_C(0x5324c68b12dd6338) },
    { UINT64_C(0x971da05074da7bee), UINT64_C(0xd3f6fc16ebca5e03) },
    { UINT64_C(0xbce5086492111aea), UINT64_C(0x88f4bb1ca6bcf584) },
    { UINT64_C(0xec1e4a7db69561a5), UINT64_C(0x2b31e9e3d06c32e5) },
    { UINT64_C(0x9392ee8e921d5d07), UINT64_C(0x3aff322e62439fcf) },
    { UINT64_C(0xb877aa3236a4b449), UINT64_C(0x09befeb9fad487c2) },
    { UINT64_C(0xe69594bec44de15b), UINT64_C(0x4c2ebe687989a9b3) },
    { UINT64_C(0x901d7cf73ab0acd9), UINT64_C(0x0f9d37014bf60a10) },
    { UINT64_C(0xb424dc35095cd80f), UINT64_C(0x538484c19ef38c94) },
    { UINT64_C(0xe12e13424bb40e13), UINT64_C(0x2865a5f206b06fb9) },
    { UINT64_C(0x8cbccc096f5088cb), UINT64_C(0xf93f87b7442e45d3) },
    { UINT64_C(0xafebff0bcb24aafe), UINT64_C(0xf78f69a51539d748) },
    { UINT64_C(0xdbe6fecebdedd5be), UINT64_C(0xb573440e5a884d1b) },
    { UINT64_C(0x89705f4136b4a597), UINT64_C(0x31680a88f8953030) },
    { UINT64_C(0xabcc77118461cefc), UINT64_C(0xfdc20d2b36ba7c3d) },
    { UINT64_C(0xd6bf94d5e57a42bc), UINT64_C(0x3d32907604691b4c) },
    { UINT64_C(0x8637bd05af6c69b5), UINT64_C(0xa63f9a49c2c1b10f) },
    { UINT64_C(0xa7c5ac471b478423), UINT64_C(0x0fcf80dc33721d53) },
    { UINT64_C(0xd1b71758e219652b), UINT64_C(0xd3c36113404ea4a8) },
    { UINT64_C(0x83126e978d4fdf3b), UINT64_C(0x645a1cac083126e9) },
    { UINT64_C(0xa3d70a3d70a3d70a), UINT64_C(0x3d70a3d70a3d70a3) },
    { UINT64_C(0xcccccccccccccccc), UINT64_C(0xcccccccccccccccc) },
    { UINT64_C(0x8000000000000000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0xa000000000000000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0xc800000000000000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0xfa00000000000000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0x9c40000000000000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0xc350000000000000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0xf424000000000000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0x9896800000000000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0xbebc200000000000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0xee6b280000000000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0x9502f90000000000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0xba43b74000000000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0xe8d4a51000000000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0x9184e72a00000000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0xb5e620f480000000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0xe35fa931a0000000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0x8e1bc9bf04000000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0xb1a2bc2ec5000000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0xde0b6b3a76400000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0x8ac7230489e80000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0xad78ebc5ac620000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0xd8d726b7177a8000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0x878678326eac9000), UINT64_C(0x0000000000000000) },
    { UINT64_C(0xa968163f0a57b400), UINT64_C(0x0000000000000000) },
    { UINT64_C(0xd3c21bcecceda100), UINT64_C(0x0000000000000000) },
    { UINT64_C(0x84595161401484a0), UINT64_C(0x0000000000000000) },
    { UINT64_C(0xa56fa5b99019a5c8), UINT64_C(0x0000000000000000) },
    { UINT64_C(0xcecb8f27f4200f3a), UINT64_C(0x0000000000000000) },
    { UINT64_C(0x813f3978f8940984), UINT64_C(0x4000000000000000) },
    { UINT64_C(0xa18f07d736b90be5), UINT64_C(0x5000000000000000) },
    { UINT64_C(0xc9f2c9cd04674ede), UINT64_C(0xa400000000000000) },
    { UINT64_C(0xfc6f7c4045812296), UINT64_C(0x4d00000000000000) },
    { UINT64_C(0x9dc5ada82b70b59d), UINT64_C(0xf020000000000000) },
    { UINT64_C(0xc5371912364ce305), UINT64_C(0x6c28000000000000) },
    { UINT64_C(0xf684df56c3e01bc6), UINT64_C(0xc732000000000000) },
    { UINT64_C(0x9a130b963a6c115c), UINT64_C(0x3c7f400000000000) },
    { UINT64_C(0xc097ce7bc90715b3), UINT64_C(0x4b9f100000000000) },
    { UINT64_C(0xf0bdc21abb48db20), UINT64_C(0x1e86d40000000000) },
    { UINT64_C(0x96769950b50d88f4), UINT64_C(0x1314448000000000) },
    { UINT64_C(0xbc143fa4e250eb31), UINT64_C(0x17d955a000000000) },
    { UINT64_C(0xeb194f8e1ae525fd), UINT64_C(0x5dcfab0800000000) },
    { UINT64_C(0x92efd1b8d0cf37be), UINT64_C(0x5aa1cae500000000) },
    { UINT64_C(0xb7abc627050305ad), UINT64_C(0xf14a3d9e40000000) },
    { UINT64_C(0xe596b7b0c643c719), UINT64_C(0x6d9ccd05d0000000) },
    { UINT64_C(0x8f7e32ce7bea5c6f), UINT64_C(0xe4820023a2000000) },
    { UINT64_C(0xb35dbf821ae4f38b), UINT64_C(0xdda2802c8a800000) },
    { UINT64_C(0xe0352f62a19e306e), UINT64_C(0xd50b2037ad200000) },
    { UINT64_C(0x8c213d9da502de45), UINT64_C(0x4526f422cc340000) },
    { UINT64_C(0xaf298d050e4395d6), UINT64_C(0x9670b12b7f410000) },
    { UINT64_C(0xdaf3f04651d47b4c), UINT64_C(0x3c0cdd765f114000) },
    { UINT64_C(0x88d8762bf324cd0f), UINT64_C(0xa5880a69fb6ac800) },
    { UINT64_C(0xab0e93b6efee0053), UINT64_C(0x8eea0d047a457a00) },
    { UINT64_C(0xd5d238a4abe98068), UINT64_C(0x72a4904598d6d880) },
    { UINT64_C(0x85a36366eb71f041), UINT64_C(0x47a6da2b7f864750) },
    { UINT64_C(0xa70c3c40a64e6c51), UINT64_C(0x999090b65f67d924) },
    { UINT64_C(0xd0cf4b50cfe20765), UINT64_C(0xfff4b4e3f741cf6d) },
    { UINT64_C(0x82818f1281ed449f), UINT64_C(0xbff8f10e7a8921a4) },
    { UINT64_C(0xa321f2d7226895c7), UINT64_C(0xaff72d52192b6a0d) },
    { UINT64_C(0xcbea6f8ceb02bb39), UINT64_C(0x9bf4f8a69f764490) },
    { UINT64_C(0xfee50b7025c36a08), UINT64_C(0x02f236d04753d5b4) },
    { UINT64_C(0x9f4f2726179a2245), UINT64_C(0x01d762422c946590) },
    { UINT64_C(0xc722f0ef9d80aad6), UINT64_C(0x424d3ad2b7b97ef5) },
    { UINT64_C(0xf8ebad2b84e0d58b), UINT64_C(0xd2e0898765a7deb2) },
    { UINT64_C(0x9b934c3b330c8577), UINT64_C(0x63cc55f49f88eb2f) },
    { UINT64_C(0xc2781f49ffcfa6d5), UINT64_C(0x3cbf6b71c76b25fb) },
    { UINT64_C(0xf316271c7fc3908a), UINT64_C(0x8bef464e3945ef7a) },
    { UINT64_C(0x97edd871cfda3a56), UINT64_C(0x97758bf0e3cbb5ac) },
    { UINT64_C(0xbde94e8e43d0c8ec), UINT64_C(0x3d52eeed1cbea317) },
    { UINT64_C(0xed63a231d4c4fb27), UINT64_C(0x4ca7aaa863ee4bdd) },
    { UINT64_C(0x945e455f24fb1cf8), UINT64_C(0x8fe8caa93e74ef6a) },
    { UINT64_C(0xb975d6b6ee39e436), UINT64_C(0xb3e2fd538e122b44) },
    { UINT64_C(0xe7d34c64a9c85d44), UINT64_C(0x60dbbca87196b616) },
    { UINT64_C(0x90e40fbeea1d3a4a), UINT64_C(0xbc8955e946fe31cd) },
    { UINT64_C(0xb51d13aea4a488dd), UINT64_C(0x6babab6398bdbe41) },
    { UINT64_C(0xe264589a4dcdab14), UINT64_C(0xc696963c7eed2dd1) },
    { UINT64_C(0x8d7eb76070a08aec), UINT64_C(0xfc1e1de5cf543ca2) },
    { UINT64_C(0xb0de65388cc8ada8), UINT64_C(0x3b25a55f43294bcb) },
    { UINT64_C(0xdd15fe86affad912), UINT64_C(0x49ef0eb713f39ebe) },
    { UINT64_C(0x8a2dbf142dfcc7ab), UINT64_C(0x6e3569326c784337) },
    { UINT64_C(0xacb92ed9397bf996), UINT64_C(0x49c2c37f07965404) },
    { UINT64_C(0xd7e77a8f87daf7fb), UINT64_C(0xdc33745ec97be906) },
    { UINT64_C(0x86f0ac99b4e8dafd), UINT64_C(0x69a028bb3ded71a3) },
    { UINT64_C(0xa8acd7c0222311bc), UINT64_C(0xc40832ea0d68ce0c) },
    { UINT64_C(0xd2d80db02aabd62b), UINT64_C(0xf50a3fa490c30190) },
    { UINT64_C(0x83c7088e1aab65db), UINT64_C(0x792667c6da79e0fa) },
    { UINT64_C(0xa4b8cab1a1563f52), UINT64_C(0x577001b891185938) },
    { UINT64_C(0xcde6fd5e09abcf26), UINT64_C(0xed4c0226b55e6f86) },
    { UINT64_C(0x80b05e5ac60b6178), UINT64_C(0x544f8158315b05b4) },
    { UINT64_C(0xa0dc75f1778e39d6), UINT64_C(0x696361ae3db1c721) },
    { UINT64_C(0xc913936dd571c84c), UINT64_C(0x03bc3a19cd1e38e9) },
    { UINT64_C(0xfb5878494ace3a5f), UINT64_C(0x04ab48a04065c723) },
    { UINT64_C(0x9d174b2dcec0e47b), UINT64_C(0x62eb0d64283f9c76) },
    { UINT64_C(0xc45d1df942711d9a), UINT64_C(0x3ba5d0bd324f8394) },
    { UINT64_C(0xf5746577930d6500), UINT64_C(0xca8f44ec7ee36479) },
    { UINT64_C(0x9968bf6abbe85f20), UINT64_C(0x7e998b13cf4e1ecb) },
    { UINT64_C(0xbfc2ef456ae276e8), UINT64_C(0x9e3fedd8c321a67e) },
    { UINT64_C(0xefb3ab16c59b14a2), UINT64_C(0xc5cfe94ef3ea101e) },
    { UINT64_C(0x95d04aee3b80ece5), UINT64_C(0xbba1f1d158724a12) },
    { UINT64_C(0xbb445da9ca61281f), UINT64_C(0x2a8a6e45ae8edc97) },
    { UINT64_C(0xea1575143cf97226), UINT64_C(0xf52d09d71a3293bd) },
    { UINT64_C(0x924d692ca61be758), UINT64_C(0x593c2626705f9c56) },
    { UINT64_C(0xb6e0c377cfa2e12e), UINT64_C(0x6f8b2fb00c77836c) },
    { UINT64_C(0xe498f455c38b997a), UINT64_C(0x0b6dfb9c0f956447) },
    { UINT64_C(0x8edf98b59a373fec), UINT64_C(0x4724bd4189bd5eac) },
    { UINT64_C(0xb2977ee300c50fe7), UINT64_C(0x58edec91ec2cb657) },
    { UINT64_C(0xdf3d5e9bc0f653e1), UINT64_C(0x2f2967b66737e3ed) },
    { UINT64_C(0x8b865b215899f46c), UINT64_C(0xbd79e0d20082ee74) },
    { UINT64_C(0xae67f1e9aec07187), UINT64_C(0xecd8590680a3aa11) },
    { UINT64_C(0xda01ee641a708de9), UINT64_C(0xe80e6f4820cc9495) },
    { UINT64_C(0x884134fe908658b2), UINT64_C(0x3109058d147fdcdd) },
    { UINT64_C(0xaa51823e34a7eede), UINT64_C(0xbd4b46f0599fd415) },
    { UINT64_C(0xd4e5e2cdc1d1ea96), UINT64_C(0x6c9e18ac7007c91a) },
    { UINT64_C(0x850fadc09923329e), UINT64_C(0x03e2cf6bc604ddb0) },
    { UINT64_C(0xa6539930bf6bff45), UINT64_C(0x84db8346b786151c) },
    { UINT64_C(0xcfe87f7cef46ff16), UINT64_C(0xe612641865679a63) },
    { UINT64_C(0x81f14fae158c5f6e), UINT64_C(0x4fcb7e8f3f60c07e) },
    { UINT64_C(0xa26da3999aef7749), UINT64_C(0xe3be5e330f38f09d) },
    { UINT64_C(0xcb090c8001ab551c), UINT64_C(0x5cadf5bfd3072cc5) },
    { UINT64_C(0xfdcb4fa002162a63), UINT64_C(0x73d9732fc7c8f7f6) },
    { UINT64_C(0x9e9f11c4014dda7e), UINT64_C(0x2867e7fddcdd9afa) },
    { UINT64_C(0xc646d63501a1511d), UINT64_C(0xb281e1fd541501b8) },
    { UINT64_C(0xf7d88bc24209a565), UINT64_C(0x1f225a7ca91a4226) },
    { UINT64_C(0x9ae757596946075f), UINT64_C(0x3375788de9b06958) },
    { UINT64_C(0xc1a12d2fc3978937), UINT64_C(0x0052d6b1641c83ae) },
    { UINT64_C(0xf209787bb47d6b84), UINT64_C(0xc0678c5dbd23a49a) },
    { UINT64_C(0x9745eb4d50ce6332), UINT64_C(0xf840b7ba963646e0) },
    { UINT64_C(0xbd176620a501fbff), UINT64_C(0xb650e5a93bc3d898) },
    { UINT64_C(0xec5d3fa8ce427aff), UINT64_C(0xa3e51f138ab4cebe) },
    { UINT64_C(0x93ba47c980e98cdf), UINT64_C(0xc66f336c36b10137) },
    { UINT64_C(0xb8a8d9bbe123f017), UINT64_C(0xb80b0047445d4184) },
    { UINT64_C(0xe6d3102ad96cec1d), UINT64_C(0xa60dc059157491e5) },
    { UINT64_C(0x9043ea1ac7e41392), UINT64_C(0x87c89837ad68db2f) },
    { UINT64_C(0xb454e4a179dd1877), UINT64_C(0x29babe4598c311fb) },
    { UINT64_C(0xe16a1dc9d8545e94), UINT64_C(0xf4296dd6fef3d67a) },
    { UINT64_C(0x8ce2529e2734bb1d), UINT64_C(0x1899e4a65f58660c) },
    { UINT64_C(0xb01ae745b101e9e4), UINT64_C(0x5ec05dcff72e7f8f) },
    { UINT64_C(0xdc21a1171d42645d), UINT64_C(0x76707543f4fa1f73) },
    { UINT64_C(0x899504ae72497eba), UINT64_C(0x6a06494a791c53a8) },
    { UINT64_C(0xabfa45da0edbde69), UINT64_C(0x0487db9d17636892) },
    { UINT64_C(0xd6f8d7509292d603), UINT64_C(0x45a9d2845d3c42b6) },
    { UINT64_C(0x865b86925b9bc5c2), UINT64_C(0x0b8a2392ba45a9b2) },
    { UINT64_C(0xa7f26836f282b732), UINT64_C(0x8e6cac7768d7141e) },
    { UINT64_C(0xd1ef0244af2364ff), UINT64_C(0x3207d795430cd926) },
    { UINT64_C(0x8335616aed761f1f), UINT64_C(0x7f44e6bd49e807b8) },
    { UINT64_C(0xa402b9c5a8d3a6e7), UINT64_C(0x5f16206c9c6209a6) },
    { UINT64_C(0xcd036837130890a1), UINT64_C(0x36dba887c37a8c0f) },
    { UINT64_C(0x802221226be55a64), UINT64_C(0xc2494954da2c9789) },
    { UINT64_C(0xa02aa96b06deb0fd), UINT64_C(0xf2db9baa10b7bd6c) },
    { UINT64_C(0xc83553c5c8965d3d), UINT64_C(0x6f92829494e5acc7) },
    { UINT64_C(0xfa42a8b73abbf48c), UINT64_C(0xcb772339ba1f17f9) },
    { UINT64_C(0x9c69a97284b578d7), UINT64_C(0xff2a760414536efb) },
    { UINT64_C(0xc38413cf25e2d70d), UINT64_C(0xfef5138519684aba) },
    { UINT64_C(0xf46518c2ef5b8cd1), UINT64_C(0x7eb258665fc25d69) },
    { UINT64_C(0x98bf2f79d5993802), UINT64_C(0xef2f773ffbd97a61) },
    { UINT64_C(0xbeeefb584aff8603), UINT64_C(0xaafb550ffacfd8fa) },
    { UINT64_C(0xeeaaba2e5dbf6784), UINT64_C(0x95ba2a53f983cf38) },
    { UINT64_C(0x952ab45cfa97a0b2), UINT64_C(0xdd945a747bf26183) },
    { UINT64_C(0xba756174393d88df), UINT64_C(0x94f971119aeef9e4) },
    { UINT64_C(0xe912b9d1478ceb17), UINT64_C(0x7a37cd5601aab85d) },
    { UINT64_C(0x91abb422ccb812ee), UINT64_C(0xac62e055c10ab33a) },
    { UINT64_C(0xb616a12b7fe617aa), UINT64_C(0x577b986b314d6009) },
    { UINT64_C(0xe39c49765fdf9d94), UINT64_C(0xed5a7e85fda0b80b) },
    { UINT64_C(0x8e41ade9fbebc27d), UINT64_C(0x14588f13be847307) },
    { UINT64_C(0xb1d219647ae6b31c), UINT64_C(0x596eb2d8ae258fc8) },
    { UINT64_C(0xde469fbd99a05fe3), UINT64_C(0x6fca5f8ed9aef3bb) },
    { UINT64_C(0x8aec23d680043bee), UINT64_C(0x25de7bb9480d5854) },
    { UINT64_C(0xada72ccc20054ae9), UINT64_C(0xaf561aa79a10ae6a) },
    { UINT64_C(0xd910f7ff28069da4), UINT64_C(0x1b2ba1518094da04) },
    { UINT64_C(0x87aa9aff79042286), UINT64_C(0x90fb44d2f05d0842) },
    { UINT64_C(0xa99541bf57452b28), UINT64_C(0x353a1607ac744a53) },
    { UINT64_C(0xd3fa922f2d1675f2), UINT64_C(0x42889b8997915ce8) },
    { UINT64_C(0x847c9b5d7c2e09b7), UINT64_C(0x69956135febada11) },
    { UINT64_C(0xa59bc234db398c25), UINT64_C(0x43fab9837e699095) },
    { UINT64_C(0xcf02b2c21207ef2e), UINT64_C(0x94f967e45e03f4bb) },
    { UINT64_C(0x8161afb94b44f57d), UINT64_C(0x1d1be0eebac278f5) },
    { UINT64_C(0xa1ba1ba79e1632dc), UINT64_C(0x6462d92a69731732) },
    { UINT64_C(0xca28a291859bbf93), UINT64_C(0x7d7b8f7503cfdcfe) },
    { UINT64_C(0xfcb2cb35e702af78), UINT64_C(0x5cda735244c3d43e) },
    { UINT64_C(0x9defbf01b061adab), UINT64_C(0x3a0888136afa64a7) },
    { UINT64_C(0xc56baec21c7a1916), UINT64_C(0x088aaa1845b8fdd0) },
    { UINT64_C(0xf6c69a72a3989f5b), UINT64_C(0x8aad549e57273d45) },
    { UINT64_C(0x9a3c2087a63f6399), UINT64_C(0x36ac54e2f678864b) },
    { UINT64_C(0xc0cb28a98fcf3c7f), UINT64_C(0x84576a1bb416a7dd) },
    { UINT64_C(0xf0fdf2d3f3c30b9f), UINT64_C(0x656d44a2a11c51d5) },
    { UINT64_C(0x969eb7c47859e743), UINT64_C(0x9f644ae5a4b1b325) },
    { UINT64_C(0xbc4665b596706114), UINT64_C(0x873d5d9f0dde1fee) },
    { UINT64_C(0xeb57ff22fc0c7959), UINT64_C(0xa90cb506d155a7ea) },
    { UINT64_C(0x9316ff75dd87cbd8), UINT64_C(0x09a7f12442d588f2) },
    { UINT64_C(0xb7dcbf5354e9bece), UINT64_C(0x0c11ed6d538aeb2f) },
    { UINT64_C(0xe5d3ef282a242e81), UINT64_C(0x8f1668c8a86da5fa) },
    { UINT64_C(0x8fa475791a569d10), UINT64_C(0xf96e017d694487bc) },
    { UINT64_C(0xb38d92d760ec4455), UINT64_C(0x37c981dcc395a9ac) },
    { UINT64_C(0xe070f78d3927556a), UINT64_C(0x85bbe253f47b1417) },
    { UINT64_C(0x8c469ab843b89562), UINT64_C(0x93956d7478ccec8e) },
    { UINT64_C(0xaf58416654a6babb), UINT64_C(0x387ac8d1970027b2) },
    { UINT64_C(0xdb2e51bfe9d0696a), UINT64_C(0x06997b05fcc0319e) },
    { UINT64_C(0x88fcf317f22241e2), UINT64_C(0x441fece3bdf81f03) },
    { UINT64_C(0xab3c2fddeeaad25a), UINT64_C(0xd527e81cad7626c3) },
    { UINT64_C(0xd60b3bd56a5586f1), UINT64_C(0x8a71e223d8d3b074) },
    { UINT64_C(0x85c7056562757456), UINT64_C(0xf6872d5667844e49) },
    { UINT64_C(0xa738c6bebb12d16c), UINT64_C(0xb428f8ac016561db) },
    { UINT64_C(0xd106f86e69d785c7), UINT64_C(0xe13336d701beba52) },
    { UINT64_C(0x82a45b450226b39c), UINT64_C(0xecc0024661173473) },
    { UINT64_C(0xa34d721642b06084), UINT64_C(0x27f002d7f95d0190) },
    { UINT64_C(0xcc20ce9bd35c78a5), UINT64_C(0x31ec038df7b441f4) },
    { UINT64_C(0xff290242c83396ce), UINT64_C(0x7e67047175a15271) },
    { UINT64_C(0x9f79a169bd203e41), UINT64_C(0x0f0062c6e984d386) },
    { UINT64_C(0xc75809c42c684dd1), UINT64_C(0x52c07b78a3e60868) },
    { UINT64_C(0xf92e0c3537826145), UINT64_C(0xa7709a56ccdf8a82) },
    { UINT64_C(0x9bbcc7a142b17ccb), UINT64_C(0x88a66076400bb691) },
    { UINT64_C(0xc2abf989935ddbfe), UINT64_C(0x6acff893d00ea435) },
    { UINT64_C(0xf356f7ebf83552fe), UINT64_C(0x0583f6b8c4124d43) },
    { UINT64_C(0x98165af37b2153de), UINT64_C(0xc3727a337a8b704a) },
    { UINT64_C(0xbe1bf1b059e9a8d6), UINT64_C(0x744f18c0592e4c5c) },
    { UINT64_C(0xeda2ee1c7064130c), UINT64_C(0x1162def06f79df73) },
    { UINT64_C(0x9485d4d1c63e8be7), UINT64_C(0x8addcb5645ac2ba8) },
    { UINT64_C(0xb9a74a0637ce2ee1), UINT64_C(0x6d953e2bd7173692) },
    { UINT64_C(0xe8111c87c5c1ba99), UINT64_C(0xc8fa8db6ccdd0437) },
    { UINT64_C(0x910ab1d4db9914a0), UINT64_C(0x1d9c9892400a22a2) },
    { UINT64_C(0xb54d5e4a127f59c8), UINT64_C(0x2503beb6d00cab4b) },
    { UINT64_C(0xe2a0b5dc971f303a), UINT64_C(0x2e44ae64840fd61d) },
    { UINT64_C(0x8da471a9de737e24), UINT64_C(0x5ceaecfed289e5d2) },
    { UINT64_C(0xb10d8e1456105dad), UINT64_C(0x7425a83e872c5f47) },
    { UINT64_C(0xdd50f1996b947518), UINT64_C(0xd12f124e28f77719) },
    { UINT64_C(0x8a5296ffe33cc92f), UINT64_C(0x82bd6b70d99aaa6f) },
    { UINT64_C(0xace73cbfdc0bfb7b), UINT64_C(0x636cc64d1001550b) },
    { UINT64_C(0xd8210befd30efa5a), UINT64_C(0x3c47f7e05401aa4e) },
    { UINT64_C(0x8714a775e3e95c78), UINT64_C(0x65acfaec34810a71) },
    { UINT64_C(0xa8d9d1535ce3b396), UINT64_C(0x7f1839a741a14d0d) },
    { UINT64_C(0xd31045a8341ca07c), UINT64_C(0x1ede48111209a050) },
    { UINT64_C(0x83ea2b892091e44d), UINT64_C(0x934aed0aab460432) },
    { UINT64_C(0xa4e4b66b68b65d60), UINT64_C(0xf81da84d5617853f) },
    { UINT64_C(0xce1de40642e3f4b9), UINT64_C(0x36251260ab9d668e) },
    { UINT64_C(0x80d2ae83e9ce78f3), UINT64_C(0xc1d72b7c6b426019) },
    { UINT64_C(0xa1075a24e4421730), UINT64_C(0xb24cf65b8612f81f) },
    { UINT64_C(0xc94930ae1d529cfc), UINT64_C(0xdee033f26797b627) },
    { UINT64_C(0xfb9b7cd9a4a7443c), UINT64_C(0x169840ef017da3b1) },
    { UINT64_C(0x9d412e0806e88aa5), UINT64_C(0x8e1f289560ee864e) },
    { UINT64_C(0xc491798a08a2ad4e), UINT64_C(0xf1a6f2bab92a27e2) },
    { UINT64_C(0xf5b5d7ec8acb58a2), UINT64_C(0xae10af696774b1db) },
    { UINT64_C(0x9991a6f3d6bf1765), UINT64_C(0xacca6da1e0a8ef29) },
    { UINT64_C(0xbff610b0cc6edd3f), UINT64_C(0x17fd090a58d32af3) },
    { UINT64_C(0xeff394dcff8a948e), UINT64_C(0xddfc4b4cef07f5b0) },
    { UINT64_C(0x95f83d0a1fb69cd9), UINT64_C(0x4abdaf101564f98e) },
    { UINT64_C(0xbb764c4ca7a4440f), UINT64_C(0x9d6d1ad41abe37f1) },
    { UINT64_C(0xea53df5fd18d5513), UINT64_C(0x84c86189216dc5ed) },
    { UINT64_C(0x92746b9be2f8552c), UINT64_C(0x32fd3cf5b4e49bb4) },
    { UINT64_C(0xb7118682dbb66a77), UINT64_C(0x3fbc8c33221dc2a1) },
    { UINT64_C(0xe4d5e82392a40515), UINT64_C(0x0fabaf3feaa5334a) },
    { UINT64_C(0x8f05b1163ba6832d), UINT64_C(0x29cb4d87f2a7400e) },
    { UINT64_C(0xb2c71d5bca9023f8), UINT64_C(0x743e20e9ef511012) },
    { UINT64_C(0xdf78e4b2bd342cf6), UINT64_C(0x914da9246b255416) },
    { UINT64_C(0x8bab8eefb6409c1a), UINT64_C(0x1ad089b6c2f7548e) },
    { UINT64_C(0xae9672aba3d0c320), UINT64_C(0xa184ac2473b529b1) },
    { UINT64_C(0xda3c0f568cc4f3e8), UINT64_C(0xc9e5d72d90a2741e) },
    { UINT64_C(0x8865899617fb1871), UINT64_C(0x7e2fa67c7a658892) },
    { UINT64_C(0xaa7eebfb9df9de8d), UINT64_C(0xddbb901b98feeab7) },
    { UINT64_C(0xd51ea6fa85785631), UINT64_C(0x552a74227f3ea565) },
    { UINT64_C(0x8533285c936b35de), UINT64_C(0xd53a88958f87275f) },
    { UINT64_C(0xa67ff273b8460356), UINT64_C(0x8a892abaf368f137) },
    { UINT64_C(0xd01fef10a657842c), UINT64_C(0x2d2b7569b0432d85) },
    { UINT64_C(0x8213f56a67f6b29b), UINT64_C(0x9c3b29620e29fc73) },
    { UINT64_C(0xa298f2c501f45f42), UINT64_C(0x8349f3ba91b47b8f) },
    { UINT64_C(0xcb3f2f7642717713), UINT64_C(0x241c70a936219a73) },
    { UINT64_C(0xfe0efb53d30dd4d7), UINT64_C(0xed238cd383aa0110) },
    { UINT64_C(0x9ec95d1463e8a506), UINT64_C(0xf4363804324a40aa) },
    { UINT64_C(0xc67bb4597ce2ce48), UINT64_C(0xb143c6053edcd0d5) },
    { UINT64_C(0xf81aa16fdc1b81da), UINT64_C(0xdd94b7868e94050a) },
    { UINT64_C(0x9b10a4e5e9913128), UINT64_C(0xca7cf2b4191c8326) },
    { UINT64_C(0xc1d4ce1f63f57d72), UINT64_C(0xfd1c2f611f63a3f0) },
    { UINT64_C(0xf24a01a73cf2dccf), UINT64_C(0xbc633b39673c8cec) },
    { UINT64_C(0x976e41088617ca01), UINT64_C(0xd5be0503e085d813) },
    { UINT64_C(0xbd49d14aa79dbc82), UINT64_C(0x4b2d8644d8a74e18) },
    { UINT64_C(0xec9c459d51852ba2), UINT64_C(0xddf8e7d60ed1219e) },
    { UINT64_C(0x93e1ab8252f33b45), UINT64_C(0xcabb90e5c942b503) },
    { UINT64_C(0xb8da1662e7b00a17), UINT64_C(0x3d6a751f3b936243) },
    { UINT64_C(0xe7109bfba19c0c9d), UINT64_C(0x0cc512670a783ad4) },
    { UINT64_C(0x906a617d450187e2), UINT64_C(0x27fb2b80668b24c5) },
    { UINT64_C(0xb484f9dc9641e9da), UINT64_C(0xb1f9f660802dedf6) },
    { UINT64_C(0xe1a63853bbd26451), UINT64_C(0x5e7873f8a0396973) },
    { UINT64_C(0x8d07e33455637eb2), UINT64_C(0xdb0b487b6423e1e8) },
    { UINT64_C(0xb049dc016abc5e5f), UINT64_C(0x91ce1a9a3d2cda62) },
    { UINT64_C(0xdc5c5301c56b75f7), UINT64_C(0x7641a140cc7810fb) },
    { UINT64_C(0x89b9b3e11b6329ba), UINT64_C(0xa9e904c87fcb0a9d) },
    { UINT64_C(0xac2820d9623bf429), UINT64_C(0x546345fa9fbdcd44) },
    { UINT64_C(0xd732290fbacaf133), UINT64_C(0xa97c177947ad4095) },
    { UINT64_C(0x867f59a9d4bed6c0), UINT64_C(0x49ed8eabcccc485d) },
    { UINT64_C(0xa81f301449ee8c70), UINT64_C(0x5c68f256bfff5a74) },
    { UINT64_C(0xd226fc195c6a2f8c), UINT64_C(0x73832eec6fff3111) },
    { UINT64_C(0x83585d8fd9c25db7), UINT64_C(0xc831fd53c5ff7eab) },
    { UINT64_C(0xa42e74f3d032f525), UINT64_C(0xba3e7ca8b77f5e55) },
    { UINT64_C(0xcd3a1230c43fb26f), UINT64_C(0x28ce1bd2e55f35eb) },
    { UINT64_C(0x80444b5e7aa7cf85), UINT64_C(0x7980d163cf5b81b3) },
    { UINT64_C(0xa0555e361951c366), UINT64_C(0xd7e105bcc332621f) },
    { UINT64_C(0xc86ab5c39fa63440), UINT64_C(0x8dd9472bf3fefaa7) },
    { UINT64_C(0xfa856334878fc150), UINT64_C(0xb14f98f6f0feb951) },
    { UINT64_C(0x9c935e00d4b9d8d2), UINT64_C(0x6ed1bf9a569f33d3) },
    { UINT64_C(0xc3b8358109e84f07), UINT64_C(0x0a862f80ec4700c8) },
    { UINT64_C(0xf4a642e14c6262c8), UINT64_C(0xcd27bb612758c0fa) },
    { UINT64_C(0x98e7e9cccfbd7dbd), UINT64_C(0x8038d51cb897789c) },
    { UINT64_C(0xbf21e44003acdd2c), UINT64_C(0xe0470a63e6bd56c3) },
    { UINT64_C(0xeeea5d5004981478), UINT64_C(0x1858ccfce06cac74) },
    { UINT64_C(0x95527a5202df0ccb), UINT64_C(0x0f37801e0c43ebc8) },
    { UINT64_C(0xbaa718e68396cffd), UINT64_C(0xd30560258f54e6ba) },
    { UINT64_C(0xe950df20247c83fd), UINT64_C(0x47c6b82ef32a2069) },
    { UINT64_C(0x91d28b7416cdd27e), UINT64_C(0x4cdc331d57fa5441) },
    { UINT64_C(0xb6472e511c81471d), UINT64_C(0xe0133fe4adf8e952) },
    { UINT64_C(0xe3d8f9e563a198e5), UINT64_C(0x58180fddd97723a6) },
    { UINT64_C(0x8e679c2f5e44ff8f), UINT64_C(0x570f09eaa7ea7648) },
    { UINT64_C(0xb201833b35d63f73), UINT64_C(0x2cd2cc6551e513da) },
    { UINT64_C(0xde81e40a034bcf4f), UINT64_C(0xf8077f7ea65e58d1) },
    { UINT64_C(0x8b112e86420f6191), UINT64_C(0xfb04afaf27faf782) },
    { UINT64_C(0xadd57a27d29339f6), UINT64_C(0x79c5db9af1f9b563) },
    { UINT64_C(0xd94ad8b1c7380874), UINT64_C(0x18375281ae7822bc) },
    { UINT64_C(0x87cec76f1c830548), UINT64_C(0x8f2293910d0b15b5) },
    { UINT64_C(0xa9c2794ae3a3c69a), UINT64_C(0xb2eb3875504ddb22) },
    { UINT64_C(0xd433179d9c8cb841), UINT64_C(0x5fa60692a46151eb) },
    { UINT64_C(0x849feec281d7f328), UINT64_C(0xdbc7c41ba6bcd333) },
    { UINT64_C(0xa5c7ea73224deff3), UINT64_C(0x12b9b522906c0800) },
    { UINT64_C(0xcf39e50feae16bef), UINT64_C(0xd768226b34870a00) },
    { UINT64_C(0x81842f29f2cce375), UINT64_C(0xe6a1158300d46640) },
    { UINT64_C(0xa1e53af46f801c53), UINT64_C(0x60495ae3c1097fd0) },
    { UINT64_C(0xca5e89b18b602368), UINT64_C(0x385bb19cb14bdfc4) },
    { UINT64_C(0xfcf62c1dee382c42), UINT64_C(0x46729e03dd9ed7b5) },
    { UINT64_C(0x9e19db92b4e31ba9), UINT64_C(0x6c07a2c26a8346d1) },
    { UINT64_C(0xc5a05277621be293), UINT64_C(0xc7098b7305241885) },
    { UINT64_C(0xf70867153aa2db38), UINT64_C(0xb8cbee4fc66d1ea7) },
    { UINT64_C(0x9a65406d44a5c903), UINT64_C(0x737f74f1dc043328) },
    { UINT64_C(0xc0fe908895cf3b44), UINT64_C(0x505f522e53053ff2) },
    { UINT64_C(0xf13e34aabb430a15), UINT64_C(0x647726b9e7c68fef) },
    { UINT64_C(0x96c6e0eab509e64d), UINT64_C(0x5eca783430dc19f5) },
    { UINT64_C(0xbc789925624c5fe0), UINT64_C(0xb67d16413d132072) },
    { UINT64_C(0xeb96bf6ebadf77d8), UINT64_C(0xe41c5bd18c57e88f) },
    { UINT64_C(0x933e37a534cbaae7), UINT64_C(0x8e91b962f7b6f159) },
    { UINT64_C(0xb80dc58e81fe95a1), UINT64_C(0x723627bbb5a4adb0) },
    { UINT64_C(0xe61136f2227e3b09), UINT64_C(0xcec3b1aaa30dd91c) },
    { UINT64_C(0x8fcac257558ee4e6), UINT64_C(0x213a4f0aa5e8a7b1) },
    { UINT64_C(0xb3bd72ed2af29e1f), UINT64_C(0xa988e2cd4f62d19d) },
    { UINT64_C(0xe0accfa875af45a7), UINT64_C(0x93eb1b80a33b8605) },
    { UINT64_C(0x8c6c01c9498d8b88), UINT64_C(0xbc72f130660533c3) },
    { UINT64_C(0xaf87023b9bf0ee6a), UINT64_C(0xeb8fad7c7f8680b4) },
    { UINT64_C(0xdb68c2ca82ed2a05), UINT64_C(0xa67398db9f6820e1) },
    { UINT64_C(0x892179be91d43a43), UINT64_C(0x88083f8943a1148c) },
    { UINT64_C(0xab69d82e364948d4), UINT64_C(0x6a0a4f6b948959b0) },
    { UINT64_C(0xd6444e39c3db9b09), UINT64_C(0x848ce34679abb01c) },
    { UINT64_C(0x85eab0e41a6940e5), UINT64_C(0xf2d80e0c0c0b4e11) },
    { UINT64_C(0xa7655d1d2103911f), UINT64_C(0x6f8e118f0f0e2195) },
    { UINT64_C(0xd13eb46469447567), UINT64_C(0x4b7195f2d2d1a9fb) },
    { UINT64_C(0x82c730bec1cac960), UINT64_C(0x8f26fdb7c3c30a3d) }
};

BCHARCONV_INTERNAL bcharconv_u128_t bcharconv_pow5_get(int q) {
    return bcharconv_g_pow5_table[q - BCHARCONV_POW5_MIN_EXP];
}

static void bcharconv_hpd_trim_trailing(bcharconv_hpd_t *d) {
    while (d->num_digits > 0 && d->digits[d->num_digits - 1] == 0u) {
        d->num_digits--;
    }
    if (d->num_digits == 0 && !d->truncated) {
        d->dec_pt = 0;
    }
}

BCHARCONV_INTERNAL void bcharconv_hpd_from_u64(bcharconv_hpd_t *d, uint64_t v) {
    d->num_digits = 0;
    d->dec_pt     = 0;
    d->truncated  = false;
    if (v == 0u) {
        return;
    }
    uint8_t rev[24];
    int n = 0;
    while (v != 0u) {
        rev[n++] = (uint8_t)(v % 10u);
        v /= 10u;
    }
    d->dec_pt = n;
    int out = 0;
    for (int i = n - 1; i >= 0; --i) {
        d->digits[out++] = rev[i];
    }
    d->num_digits = out;
    bcharconv_hpd_trim_trailing(d);
}

static void bcharconv_hpd_lshift_step(bcharconv_hpd_t *d, uint32_t k) {
    if (d->num_digits == 0) {
        return;
    }
    uint8_t tmp[BCHARCONV_HPD_CAP + 16];
    int write_pos = (int)sizeof(tmp);
    uint64_t carry = 0u;

    for (int i = d->num_digits - 1; i >= 0; --i) {
        uint64_t acc = ((uint64_t)d->digits[i] << k) + carry;
        write_pos--;
        tmp[write_pos] = (uint8_t)(acc % 10u);
        carry = acc / 10u;
    }

    int extra_lead = 0;
    while (carry != 0u) {
        write_pos--;
        tmp[write_pos] = (uint8_t)(carry % 10u);
        carry /= 10u;
        extra_lead++;
    }

    d->dec_pt += extra_lead;
    int total = (int)sizeof(tmp) - write_pos;
    int keep  = (total > BCHARCONV_HPD_CAP) ? BCHARCONV_HPD_CAP : total;
    if (total > BCHARCONV_HPD_CAP) {
        for (int i = BCHARCONV_HPD_CAP; i < total; ++i) {
            if (tmp[write_pos + i] != 0u) {
                d->truncated = true;
                break;
            }
        }
    }
    memcpy(d->digits, &tmp[write_pos], (size_t)keep);
    d->num_digits = keep;
    bcharconv_hpd_trim_trailing(d);
}

static void bcharconv_hpd_rshift_step(bcharconv_hpd_t *d, uint32_t k) {
    if (d->num_digits == 0) {
        return;
    }
    uint8_t tmp[BCHARCONV_HPD_CAP];
    int out_len = 0;
    int32_t new_dec_pt = d->dec_pt;
    uint64_t mask = (UINT64_C(1) << k) - UINT64_C(1);
    uint64_t rem  = 0u;

    for (int i = 0; i < d->num_digits; ++i) {
        uint64_t cur = rem * 10u + (uint64_t)d->digits[i];
        uint8_t q = (uint8_t)(cur >> k);
        rem = cur & mask;
        if (out_len == 0 && q == 0u) {
            new_dec_pt--;
        } else if (out_len < BCHARCONV_HPD_CAP) {
            tmp[out_len++] = q;
        } else if (q != 0u) {
            d->truncated = true;
        }
    }

    while (rem != 0u) {
        if (out_len >= BCHARCONV_HPD_CAP) {
            d->truncated = true;
            break;
        }
        uint64_t cur = rem * 10u;
        uint8_t q = (uint8_t)(cur >> k);
        rem = cur & mask;
        if (out_len == 0 && q == 0u) {
            new_dec_pt--;
        } else {
            tmp[out_len++] = q;
        }
    }

    if (out_len > 0) {
        memcpy(d->digits, tmp, (size_t)out_len);
    }
    d->num_digits = out_len;
    d->dec_pt     = new_dec_pt;
    bcharconv_hpd_trim_trailing(d);
}

BCHARCONV_INTERNAL void bcharconv_hpd_shift_pow2(bcharconv_hpd_t *d, int shift) {
    if (d->num_digits == 0 || shift == 0) {
        return;
    }
    if (shift > 0) {
        int rem = shift;
        while (rem > 0) {
            uint32_t step = (rem > 29) ? 29u : (uint32_t)rem;
            bcharconv_hpd_lshift_step(d, step);
            rem -= (int)step;
        }
    } else {
        int rem = -shift;
        while (rem > 0) {
            uint32_t step = (rem > 29) ? 29u : (uint32_t)rem;
            bcharconv_hpd_rshift_step(d, step);
            rem -= (int)step;
        }
    }
}

BCHARCONV_INTERNAL uint64_t bcharconv_hpd_round_int(const bcharconv_hpd_t *d) {
    if (d->num_digits == 0 && !d->truncated) {
        return 0u;
    }
    if (d->dec_pt > 18) {
        return UINT64_MAX;
    }

    uint64_t val = 0u;
    if (d->dec_pt > 0) {
        for (int32_t i = 0; i < d->dec_pt; ++i) {
            uint8_t dig = (i < d->num_digits) ? d->digits[i] : 0u;
            val = val * 10u + (uint64_t)dig;
        }
    }

    int32_t f_idx = d->dec_pt;
    if (f_idx < 0) {
        return val;
    }
    uint8_t f0 = (f_idx < d->num_digits) ? d->digits[f_idx] : 0u;
    if (f0 > 5u) {
        return val + UINT64_C(1);
    }
    if (f0 < 5u) {
        return val;
    }
    bool has_tail = d->truncated || (d->num_digits > f_idx + 1);
    if (has_tail) {
        return val + UINT64_C(1);
    }
    return val + (val & UINT64_C(1));
}
/* --- End bcharconv_tables.c --- */

/* --- Begin bcharconv_int.c --- */
/*
 * bcharconv_int.c - Locale-independent integer to_chars and from_chars (bases 2..36)
 */


static const char bcharconv_digits_lower[36] = {
    '0', '1', '2', '3', '4', '5', '6', '7', '8', '9',
    'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j',
    'k', 'l', 'm', 'n', 'o', 'p', 'q', 'r', 's', 't',
    'u', 'v', 'w', 'x', 'y', 'z'
};

BCHARCONV_API const char *bcharconv_err_str(bcharconv_errc_t ec) {
    switch (ec) {
        case BCHARCONV_OK:                  return "ok";
        case BCHARCONV_INVALID_ARGUMENT:    return "invalid argument";
        case BCHARCONV_RESULT_OUT_OF_RANGE: return "result out of range";
        case BCHARCONV_VALUE_TOO_LARGE:     return "value too large for buffer";
        default:                            return "error";
    }
}

static inline int bcharconv_char_to_digit(unsigned char c) {
    if (c >= (unsigned char)'0' && c <= (unsigned char)'9') {
        return (int)(c - (unsigned char)'0');
    }
    if (c >= (unsigned char)'a' && c <= (unsigned char)'z') {
        return (int)(c - (unsigned char)'a') + 10;
    }
    if (c >= (unsigned char)'A' && c <= (unsigned char)'Z') {
        return (int)(c - (unsigned char)'A') + 10;
    }
    return -1;
}

static bcharconv_to_chars_result_t bcharconv_u64_to_chars_impl(
    char *first, char *last, uint64_t mag, bool neg, int base)
{
    bcharconv_to_chars_result_t res;
    if (!first || !last || first > last || base < 2 || base > 36) {
        res.ptr = last;
        res.ec  = BCHARCONV_INVALID_ARGUMENT;
        return res;
    }

    char tmp[68];
    size_t idx = sizeof(tmp);
    uint32_t ubase = (uint32_t)base;

    if (ubase == 10u) {
        do {
            idx--;
            tmp[idx] = (char)('0' + (mag % 10u));
            mag /= 10u;
        } while (mag != 0u);
    } else if ((ubase & (ubase - 1u)) == 0u) {
        uint32_t shift = 1u;
        while ((1u << shift) < ubase) {
            shift++;
        }
        uint64_t mask = (uint64_t)(ubase - 1u);
        do {
            idx--;
            tmp[idx] = bcharconv_digits_lower[mag & mask];
            mag >>= shift;
        } while (mag != 0u);
    } else {
        do {
            idx--;
            tmp[idx] = bcharconv_digits_lower[mag % ubase];
            mag /= ubase;
        } while (mag != 0u);
    }

    if (neg) {
        idx--;
        tmp[idx] = '-';
    }

    size_t needed = sizeof(tmp) - idx;
    size_t cap    = (size_t)(last - first);
    if (needed > cap) {
        res.ptr = last;
        res.ec  = BCHARCONV_VALUE_TOO_LARGE;
        return res;
    }

    memcpy(first, &tmp[idx], needed);
    res.ptr = first + needed;
    res.ec  = BCHARCONV_OK;
    return res;
}

static bcharconv_from_chars_result_t bcharconv_from_chars_int_impl(
    const char *first,
    const char *last,
    int         base,
    bool        is_signed,
    uint64_t    pos_max,
    uint64_t    neg_max,
    uint64_t   *out_mag,
    bool       *out_neg)
{
    bcharconv_from_chars_result_t res;
    if (!first || !last || first > last || !out_mag || !out_neg || base < 2 || base > 36) {
        res.ptr = first;
        res.ec  = BCHARCONV_INVALID_ARGUMENT;
        return res;
    }
    if (first == last) {
        res.ptr = first;
        res.ec  = BCHARCONV_INVALID_ARGUMENT;
        return res;
    }

    const char *p = first;
    bool neg = false;
    if (is_signed && *p == '-') {
        neg = true;
        p++;
        if (p == last) {
            res.ptr = first;
            res.ec  = BCHARCONV_INVALID_ARGUMENT;
            return res;
        }
    }

    int first_d = bcharconv_char_to_digit((unsigned char)*p);
    if (first_d < 0 || first_d >= base) {
        res.ptr = first;
        res.ec  = BCHARCONV_INVALID_ARGUMENT;
        return res;
    }

    uint64_t limit    = neg ? neg_max : pos_max;
    uint64_t ubase    = (uint64_t)base;
    uint64_t cutoff   = limit / ubase;
    uint64_t cutlim   = limit % ubase;
    uint64_t acc      = 0u;
    bool     overflow = false;

    while (p < last) {
        int d = bcharconv_char_to_digit((unsigned char)*p);
        if (d < 0 || d >= base) {
            break;
        }
        uint64_t ud = (uint64_t)d;
        if (!overflow) {
            if (acc > cutoff || (acc == cutoff && ud > cutlim)) {
                overflow = true;
            } else {
                acc = acc * ubase + ud;
            }
        }
        p++;
    }

    if (overflow) {
        res.ptr = p;
        res.ec  = BCHARCONV_RESULT_OUT_OF_RANGE;
        return res;
    }

    *out_mag = acc;
    *out_neg = neg;
    res.ptr  = p;
    res.ec   = BCHARCONV_OK;
    return res;
}

/* -------------------------------------------------------------------------
 * Public Integer `to_chars` Entry Points
 * ------------------------------------------------------------------------- */
BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_i8(
    char *first, char *last, int8_t value, int base)
{
    bool neg = (value < 0);
    uint64_t mag = neg ? (UINT64_C(0) - (uint64_t)(int64_t)value) : (uint64_t)value;
    return bcharconv_u64_to_chars_impl(first, last, mag, neg, base);
}

BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_u8(
    char *first, char *last, uint8_t value, int base)
{
    return bcharconv_u64_to_chars_impl(first, last, (uint64_t)value, false, base);
}

BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_i16(
    char *first, char *last, int16_t value, int base)
{
    bool neg = (value < 0);
    uint64_t mag = neg ? (UINT64_C(0) - (uint64_t)(int64_t)value) : (uint64_t)value;
    return bcharconv_u64_to_chars_impl(first, last, mag, neg, base);
}

BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_u16(
    char *first, char *last, uint16_t value, int base)
{
    return bcharconv_u64_to_chars_impl(first, last, (uint64_t)value, false, base);
}

BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_i32(
    char *first, char *last, int32_t value, int base)
{
    bool neg = (value < 0);
    uint64_t mag = neg ? (UINT64_C(0) - (uint64_t)(int64_t)value) : (uint64_t)value;
    return bcharconv_u64_to_chars_impl(first, last, mag, neg, base);
}

BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_u32(
    char *first, char *last, uint32_t value, int base)
{
    return bcharconv_u64_to_chars_impl(first, last, (uint64_t)value, false, base);
}

BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_i64(
    char *first, char *last, int64_t value, int base)
{
    bool neg = (value < 0);
    uint64_t mag = neg ? (UINT64_C(0) - (uint64_t)value) : (uint64_t)value;
    return bcharconv_u64_to_chars_impl(first, last, mag, neg, base);
}

BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_u64(
    char *first, char *last, uint64_t value, int base)
{
    return bcharconv_u64_to_chars_impl(first, last, value, false, base);
}

/* -------------------------------------------------------------------------
 * Public Integer `from_chars` Entry Points
 * ------------------------------------------------------------------------- */
BCHARCONV_API bcharconv_from_chars_result_t bcharconv_from_chars_i8(
    const char *first, const char *last, int8_t *out_value, int base)
{
    if (!out_value) {
        bcharconv_from_chars_result_t r = { first, BCHARCONV_INVALID_ARGUMENT };
        return r;
    }
    uint64_t mag = 0;
    bool neg = false;
    bcharconv_from_chars_result_t r = bcharconv_from_chars_int_impl(
        first, last, base, true, UINT64_C(127), UINT64_C(128), &mag, &neg);
    if (r.ec == BCHARCONV_OK) {
        *out_value = neg ? (int8_t)(-(int16_t)mag) : (int8_t)mag;
    }
    return r;
}

BCHARCONV_API bcharconv_from_chars_result_t bcharconv_from_chars_u8(
    const char *first, const char *last, uint8_t *out_value, int base)
{
    if (!out_value) {
        bcharconv_from_chars_result_t r = { first, BCHARCONV_INVALID_ARGUMENT };
        return r;
    }
    uint64_t mag = 0;
    bool neg = false;
    bcharconv_from_chars_result_t r = bcharconv_from_chars_int_impl(
        first, last, base, false, UINT64_C(255), 0u, &mag, &neg);
    if (r.ec == BCHARCONV_OK) {
        *out_value = (uint8_t)mag;
    }
    return r;
}

BCHARCONV_API bcharconv_from_chars_result_t bcharconv_from_chars_i16(
    const char *first, const char *last, int16_t *out_value, int base)
{
    if (!out_value) {
        bcharconv_from_chars_result_t r = { first, BCHARCONV_INVALID_ARGUMENT };
        return r;
    }
    uint64_t mag = 0;
    bool neg = false;
    bcharconv_from_chars_result_t r = bcharconv_from_chars_int_impl(
        first, last, base, true, UINT64_C(32767), UINT64_C(32768), &mag, &neg);
    if (r.ec == BCHARCONV_OK) {
        *out_value = neg ? (int16_t)(-(int32_t)mag) : (int16_t)mag;
    }
    return r;
}

BCHARCONV_API bcharconv_from_chars_result_t bcharconv_from_chars_u16(
    const char *first, const char *last, uint16_t *out_value, int base)
{
    if (!out_value) {
        bcharconv_from_chars_result_t r = { first, BCHARCONV_INVALID_ARGUMENT };
        return r;
    }
    uint64_t mag = 0;
    bool neg = false;
    bcharconv_from_chars_result_t r = bcharconv_from_chars_int_impl(
        first, last, base, false, UINT64_C(65535), 0u, &mag, &neg);
    if (r.ec == BCHARCONV_OK) {
        *out_value = (uint16_t)mag;
    }
    return r;
}

BCHARCONV_API bcharconv_from_chars_result_t bcharconv_from_chars_i32(
    const char *first, const char *last, int32_t *out_value, int base)
{
    if (!out_value) {
        bcharconv_from_chars_result_t r = { first, BCHARCONV_INVALID_ARGUMENT };
        return r;
    }
    uint64_t mag = 0;
    bool neg = false;
    bcharconv_from_chars_result_t r = bcharconv_from_chars_int_impl(
        first, last, base, true, UINT64_C(2147483647), UINT64_C(2147483648), &mag, &neg);
    if (r.ec == BCHARCONV_OK) {
        *out_value = neg ? (int32_t)(-(int64_t)mag) : (int32_t)mag;
    }
    return r;
}

BCHARCONV_API bcharconv_from_chars_result_t bcharconv_from_chars_u32(
    const char *first, const char *last, uint32_t *out_value, int base)
{
    if (!out_value) {
        bcharconv_from_chars_result_t r = { first, BCHARCONV_INVALID_ARGUMENT };
        return r;
    }
    uint64_t mag = 0;
    bool neg = false;
    bcharconv_from_chars_result_t r = bcharconv_from_chars_int_impl(
        first, last, base, false, UINT64_C(4294967295), 0u, &mag, &neg);
    if (r.ec == BCHARCONV_OK) {
        *out_value = (uint32_t)mag;
    }
    return r;
}

BCHARCONV_API bcharconv_from_chars_result_t bcharconv_from_chars_i64(
    const char *first, const char *last, int64_t *out_value, int base)
{
    if (!out_value) {
        bcharconv_from_chars_result_t r = { first, BCHARCONV_INVALID_ARGUMENT };
        return r;
    }
    uint64_t mag = 0;
    bool neg = false;
    bcharconv_from_chars_result_t r = bcharconv_from_chars_int_impl(
        first, last, base, true,
        UINT64_C(9223372036854775807),
        UINT64_C(9223372036854775808),
        &mag, &neg);
    if (r.ec == BCHARCONV_OK) {
        if (neg) {
            if (mag == UINT64_C(9223372036854775808)) {
                *out_value = INT64_MIN;
            } else {
                *out_value = -(int64_t)mag;
            }
        } else {
            *out_value = (int64_t)mag;
        }
    }
    return r;
}

BCHARCONV_API bcharconv_from_chars_result_t bcharconv_from_chars_u64(
    const char *first, const char *last, uint64_t *out_value, int base)
{
    if (!out_value) {
        bcharconv_from_chars_result_t r = { first, BCHARCONV_INVALID_ARGUMENT };
        return r;
    }
    uint64_t mag = 0;
    bool neg = false;
    bcharconv_from_chars_result_t r = bcharconv_from_chars_int_impl(
        first, last, base, false, UINT64_MAX, 0u, &mag, &neg);
    if (r.ec == BCHARCONV_OK) {
        *out_value = mag;
    }
    return r;
}
/* --- End bcharconv_int.c --- */

/* --- Begin bcharconv_float_to.c --- */
/*
 * bcharconv_float_to.c - Exact locale-independent IEEE-754 float/double to_chars
 *   - Shortest round-trip decimal via 128-bit Schubfach scaling
 *   - Arbitrary-precision FIXED / SCIENTIFIC / GENERAL via exact stack HPD RNE
 *   - Shortest & precision HEX float formatting
 */


/* -------------------------------------------------------------------------
 * Bounded Output Sink
 * ------------------------------------------------------------------------- */
typedef struct bcharconv_sink {
    char *first;
    char *cur;
    char *last;
    bool  overflow;
} bcharconv_sink_t;

static inline void bcharconv_sink_init(bcharconv_sink_t *s, char *first, char *last) {
    s->first    = first;
    s->cur      = first;
    s->last     = last;
    s->overflow = false;
}

static inline void bcharconv_sink_putc(bcharconv_sink_t *s, char ch) {
    if (s->cur < s->last) {
        *(s->cur++) = ch;
    } else {
        s->overflow = true;
    }
}

static inline void bcharconv_sink_puts(bcharconv_sink_t *s, const char *str, size_t len) {
    size_t rem = (size_t)(s->last - s->cur);
    if (len <= rem) {
        if (len > 0) {
            memcpy(s->cur, str, len);
            s->cur += len;
        }
    } else {
        if (rem > 0) {
            memcpy(s->cur, str, rem);
            s->cur += rem;
        }
        s->overflow = true;
    }
}

static inline void bcharconv_sink_putn(bcharconv_sink_t *s, char ch, size_t count) {
    size_t rem = (size_t)(s->last - s->cur);
    if (count <= rem) {
        if (count > 0) {
            memset(s->cur, (unsigned char)ch, count);
            s->cur += count;
        }
    } else {
        if (rem > 0) {
            memset(s->cur, (unsigned char)ch, rem);
            s->cur += rem;
        }
        s->overflow = true;
    }
}

static inline bcharconv_to_chars_result_t bcharconv_sink_finish(const bcharconv_sink_t *s) {
    bcharconv_to_chars_result_t r;
    if (s->overflow) {
        r.ptr = s->last;
        r.ec  = BCHARCONV_VALUE_TOO_LARGE;
    } else {
        r.ptr = s->cur;
        r.ec  = BCHARCONV_OK;
    }
    return r;
}

static void bcharconv_emit_exp(bcharconv_sink_t *s, char marker, int exp_val, int min_digits) {
    bcharconv_sink_putc(s, marker);
    if (exp_val < 0) {
        bcharconv_sink_putc(s, '-');
        exp_val = -exp_val;
    } else {
        bcharconv_sink_putc(s, '+');
    }
    char buf[16];
    int n = 0;
    do {
        buf[n++] = (char)('0' + (exp_val % 10));
        exp_val /= 10;
    } while (exp_val > 0);
    while (n < min_digits) {
        buf[n++] = '0';
    }
    for (int i = n - 1; i >= 0; --i) {
        bcharconv_sink_putc(s, buf[i]);
    }
}

/* -------------------------------------------------------------------------
 * 1. Schubfach 128-bit Shortest Exact Round-Trip Decimal Scaling
 * ------------------------------------------------------------------------- */
static uint64_t bcharconv_rodd64(
    uint64_t g1, uint64_t g0, uint64_t cp, int shift, bool added_one)
{
    /*
     * Computes ((cp * (g1 * 2^64 + g0)) >> shift) with bit 0 sticky.
     * Across all IEEE-754 f32/f64 exponents, `shift` is strictly in [124, 127].
     * When `added_one` is true, `g` is `floor(...) + 1`, so an exact integer
     * product produces a 192-bit remainder strictly `< cp` (`w1_low == 0 && w0 < cp`).
     */
    bcharconv_u128_t x = bcharconv_umul128(g0, cp);
    bcharconv_u128_t y = bcharconv_umul128(g1, cp);

    uint64_t w0    = x.lo;
    uint64_t w1    = y.lo + x.hi;
    uint64_t carry = (w1 < y.lo) ? UINT64_C(1) : UINT64_C(0);
    uint64_t w2    = y.hi + carry;

    uint32_t s1          = (uint32_t)(shift - 64); /* 60..63 */
    uint64_t q_out       = (w2 << (64u - s1)) | (w1 >> s1);
    uint64_t low_mask    = (UINT64_C(1) << s1) - UINT64_C(1);
    bool     rem_nonzero = added_one
        ? (((w1 & low_mask) != 0u) || (w0 >= cp))
        : (((w1 & low_mask) | w0) != 0u);
    uint64_t sticky      = (((q_out & UINT64_C(1)) != 0u) || rem_nonzero) ? UINT64_C(1) : UINT64_C(0);
    return (q_out & ~UINT64_C(1)) | sticky;
}

static void bcharconv_schubfach(
    uint64_t  c,
    int       q,
    bool      lower_half,
    uint64_t *out_mant,
    int      *out_exp10)
{
    int k = lower_half ? bcharconv_floor_log10_pow2_3_4(q) : bcharconv_floor_log10_pow2(q);
    int neg_k = -k;
    bcharconv_u128_t p5 = bcharconv_pow5_get(neg_k);
    uint64_t g1 = p5.hi;
    uint64_t g0 = p5.lo;
    bool added_one = !(neg_k >= 0 && neg_k <= 55);
    if (added_one) {
        g0 += UINT64_C(1);
        if (g0 == 0u) {
            g1 += UINT64_C(1);
        }
    }

    int e2    = bcharconv_pow5_e2(neg_k);
    int shift = 128 - (q - k + e2);

    uint64_t cbl = (UINT64_C(4) * c) - (lower_half ? UINT64_C(1) : UINT64_C(2));
    uint64_t cb  = UINT64_C(4) * c;
    uint64_t cbr = (UINT64_C(4) * c) + UINT64_C(2);

    uint64_t vbl = bcharconv_rodd64(g1, g0, cbl, shift, added_one);
    uint64_t vb  = bcharconv_rodd64(g1, g0, cb,  shift, added_one);
    uint64_t vbr = bcharconv_rodd64(g1, g0, cbr, shift, added_one);

    uint64_t inc  = ((c & UINT64_C(1)) == 0u) ? UINT64_C(0) : UINT64_C(1);
    uint64_t lo10 = (vbl + inc + UINT64_C(39)) / UINT64_C(40);
    uint64_t up10 = (vbr - inc) / UINT64_C(40);
    if (lo10 <= up10) {
        *out_mant  = up10;
        *out_exp10 = k + 1;
        return;
    }

    uint64_t lo1 = (vbl + inc + UINT64_C(3)) >> 2u;
    uint64_t up1 = (vbr - inc) >> 2u;
    if (lo1 == up1) {
        *out_mant  = lo1;
        *out_exp10 = k;
        return;
    }

    uint64_t mid4 = (lo1 << 2u) + UINT64_C(2);
    if (vb < mid4) {
        *out_mant = lo1;
    } else if (vb > mid4) {
        *out_mant = up1;
    } else {
        *out_mant = ((lo1 & UINT64_C(1)) == 0u) ? lo1 : up1;
    }
    *out_exp10 = k;
}

static int bcharconv_unpack_shortest_digits(uint64_t mant, int *io_exp10, char out_digits[24]) {
    while (mant >= 10u && (mant % 10u) == 0u) {
        mant /= 10u;
        (*io_exp10)++;
    }
    char rev[24];
    int n = 0;
    do {
        rev[n++] = (char)('0' + (mant % 10u));
        mant /= 10u;
    } while (mant != 0u);
    for (int i = 0; i < n; ++i) {
        out_digits[i] = rev[n - 1 - i];
    }
    return n;
}

static void bcharconv_emit_shortest_sci(
    bcharconv_sink_t *s, const char *digits, int num_digits, int sci_exp)
{
    bcharconv_sink_putc(s, digits[0]);
    if (num_digits > 1) {
        bcharconv_sink_putc(s, '.');
        bcharconv_sink_puts(s, digits + 1, (size_t)(num_digits - 1));
    }
    bcharconv_emit_exp(s, 'e', sci_exp, 2);
}

static void bcharconv_emit_shortest_fixed(
    bcharconv_sink_t *s, const char *digits, int num_digits, int exp10)
{
    int dec_pt = num_digits + exp10;
    if (exp10 >= 0) {
        bcharconv_sink_puts(s, digits, (size_t)num_digits);
        bcharconv_sink_putn(s, '0', (size_t)exp10);
    } else if (dec_pt > 0) {
        bcharconv_sink_puts(s, digits, (size_t)dec_pt);
        bcharconv_sink_putc(s, '.');
        bcharconv_sink_puts(s, digits + dec_pt, (size_t)(num_digits - dec_pt));
    } else {
        bcharconv_sink_puts(s, "0.", 2u);
        bcharconv_sink_putn(s, '0', (size_t)(-dec_pt));
        bcharconv_sink_puts(s, digits, (size_t)num_digits);
    }
}

static size_t bcharconv_shortest_fixed_len(int num_digits, int exp10) {
    int dec_pt = num_digits + exp10;
    if (exp10 >= 0) {
        return (size_t)(num_digits + exp10);
    }
    if (dec_pt > 0) {
        return (size_t)(num_digits + 1);
    }
    return (size_t)(2 + (-dec_pt) + num_digits);
}

static size_t bcharconv_shortest_sci_len(int num_digits, int sci_exp) {
    int aexp = (sci_exp < 0) ? -sci_exp : sci_exp;
    size_t exp_digits = (aexp >= 100) ? 3u : 2u;
    size_t sig_len    = (num_digits > 1) ? (size_t)(num_digits + 1) : 1u;
    return sig_len + 2u + exp_digits;
}

/* -------------------------------------------------------------------------
 * 2. Hexadecimal Floating-Point Formatting (Shortest & Precision)
 * ------------------------------------------------------------------------- */
static const char bcharconv_hex_lower[16] = {
    '0', '1', '2', '3', '4', '5', '6', '7',
    '8', '9', 'a', 'b', 'c', 'd', 'e', 'f'
};

static void bcharconv_emit_hex_float(
    bcharconv_sink_t *s,
    bool              is_zero,
    uint64_t          frac_nibbles, /* Top `num_nibbles` hex digits (52 bits=13 nibbles, 24 bits=6 nibbles) */
    int               num_nibbles,
    int               lead_digit,   /* 0 or 1 */
    int               bin_exp,
    int               precision)    /* < 0 for shortest */
{
    if (is_zero) {
        bcharconv_sink_putc(s, '0');
        if (precision > 0) {
            bcharconv_sink_putc(s, '.');
            bcharconv_sink_putn(s, '0', (size_t)precision);
        }
        bcharconv_emit_exp(s, 'p', 0, 1);
        return;
    }

    if (precision < 0) {
        /* Shortest exact hex representation */
        bcharconv_sink_putc(s, bcharconv_hex_lower[lead_digit & 15]);
        int active = num_nibbles;
        while (active > 0 && ((frac_nibbles >> (uint32_t)((num_nibbles - active) * 4)) & 0xfu) == 0u) {
            active--;
        }
        if (active > 0) {
            bcharconv_sink_putc(s, '.');
            for (int i = 0; i < active; ++i) {
                uint32_t shift = (uint32_t)((num_nibbles - 1 - i) * 4);
                bcharconv_sink_putc(s, bcharconv_hex_lower[(frac_nibbles >> shift) & 0xfu]);
            }
        }
        bcharconv_emit_exp(s, 'p', bin_exp, 1);
        return;
    }

    /* Precision-specified hex float with exact round-to-nearest-even */
    int lead = lead_digit;
    uint64_t rounded_frac = frac_nibbles;
    int keep = (precision < num_nibbles) ? precision : num_nibbles;
    if (keep < num_nibbles) {
        uint32_t drop_bits = (uint32_t)((num_nibbles - keep) * 4);
        uint64_t half      = UINT64_C(1) << (drop_bits - 1u);
        uint64_t mask      = (UINT64_C(1) << drop_bits) - UINT64_C(1);
        uint64_t rem       = frac_nibbles & mask;
        uint64_t q         = frac_nibbles >> drop_bits;
        bool round_up = false;
        if (rem > half) {
            round_up = true;
        } else if (rem == half) {
            uint64_t lsb = (keep > 0) ? (q & UINT64_C(1)) : ((uint64_t)lead & UINT64_C(1));
            round_up = (lsb != 0u);
        }
        if (round_up) {
            if (keep == 0) {
                lead++;
            } else {
                q += UINT64_C(1);
                uint64_t limit = UINT64_C(1) << (uint32_t)(keep * 4);
                if (q >= limit) {
                    q = 0u;
                    lead++;
                }
            }
        }
        rounded_frac = q;
    }

    bcharconv_sink_putc(s, bcharconv_hex_lower[lead & 15]);
    if (precision > 0) {
        bcharconv_sink_putc(s, '.');
        for (int i = 0; i < keep; ++i) {
            uint32_t shift = (uint32_t)((keep - 1 - i) * 4);
            bcharconv_sink_putc(s, bcharconv_hex_lower[(rounded_frac >> shift) & 0xfu]);
        }
        if (precision > num_nibbles) {
            bcharconv_sink_putn(s, '0', (size_t)(precision - num_nibbles));
        }
    }
    bcharconv_emit_exp(s, 'p', bin_exp, 1);
}

/* -------------------------------------------------------------------------
 * 3. Arbitrary-Precision Decimal Formatting via Exact Stack HPD + RNE
 * ------------------------------------------------------------------------- */
static void bcharconv_hpd_round_sig(bcharconv_hpd_t *d, int keep_digits) {
    if (d->num_digits == 0) {
        return;
    }
    if (keep_digits >= d->num_digits && !d->truncated) {
        return;
    }
    if (keep_digits < 0) {
        d->num_digits = 0;
        d->dec_pt     = 0;
        d->truncated  = false;
        return;
    }
    if (keep_digits == 0) {
        uint8_t r = d->digits[0];
        bool has_tail = d->truncated || (d->num_digits > 1);
        if (r > 5u || (r == 5u && has_tail)) {
            d->digits[0]  = 1u;
            d->num_digits = 1;
            d->dec_pt    += 1;
        } else {
            /* Preceding digit is 0 (even), so exact 0.5 tie rounds down to 0 */
            d->num_digits = 0;
            d->dec_pt     = 0;
        }
        d->truncated = false;
        return;
    }

    uint8_t r    = (keep_digits < d->num_digits) ? d->digits[keep_digits] : 0u;
    uint8_t prev = d->digits[keep_digits - 1];
    bool has_tail = d->truncated || (d->num_digits > keep_digits + 1);
    bool round_up = false;
    if (r > 5u) {
        round_up = true;
    } else if (r == 5u) {
        round_up = has_tail ? true : ((prev & 1u) != 0u);
    }

    d->num_digits = keep_digits;
    d->truncated  = false;

    if (round_up) {
        int i = keep_digits - 1;
        while (i >= 0) {
            if (d->digits[i] < 9u) {
                d->digits[i]++;
                break;
            }
            d->digits[i] = 0u;
            i--;
        }
        if (i < 0) {
            d->digits[0]  = 1u;
            d->num_digits = 1;
            d->dec_pt    += 1;
        }
    }
    while (d->num_digits > 0 && d->digits[d->num_digits - 1] == 0u) {
        d->num_digits--;
    }
}

static void bcharconv_emit_hpd_fixed(bcharconv_sink_t *s, const bcharconv_hpd_t *d, int precision) {
    if (d->num_digits == 0) {
        bcharconv_sink_putc(s, '0');
        if (precision > 0) {
            bcharconv_sink_putc(s, '.');
            bcharconv_sink_putn(s, '0', (size_t)precision);
        }
        return;
    }

    if (d->dec_pt > 0) {
        for (int32_t i = 0; i < d->dec_pt; ++i) {
            uint8_t dig = (i < d->num_digits) ? d->digits[i] : 0u;
            bcharconv_sink_putc(s, (char)('0' + dig));
        }
    } else {
        bcharconv_sink_putc(s, '0');
    }

    if (precision > 0) {
        bcharconv_sink_putc(s, '.');
        int lead_zeros = (d->dec_pt < 0) ? (int)(-d->dec_pt) : 0;
        if (lead_zeros >= precision) {
            bcharconv_sink_putn(s, '0', (size_t)precision);
            return;
        }
        if (lead_zeros > 0) {
            bcharconv_sink_putn(s, '0', (size_t)lead_zeros);
        }
        int rem = precision - lead_zeros;
        int start_idx = (d->dec_pt > 0) ? (int)d->dec_pt : 0;
        for (int i = 0; i < rem; ++i) {
            int idx = start_idx + i;
            uint8_t dig = (idx < d->num_digits) ? d->digits[idx] : 0u;
            bcharconv_sink_putc(s, (char)('0' + dig));
        }
    }
}

static void bcharconv_emit_hpd_sci(bcharconv_sink_t *s, const bcharconv_hpd_t *d, int precision) {
    if (d->num_digits == 0) {
        bcharconv_sink_putc(s, '0');
        if (precision > 0) {
            bcharconv_sink_putc(s, '.');
            bcharconv_sink_putn(s, '0', (size_t)precision);
        }
        bcharconv_emit_exp(s, 'e', 0, 2);
        return;
    }

    int sci_exp = (int)d->dec_pt - 1;
    bcharconv_sink_putc(s, (char)('0' + d->digits[0]));
    if (precision > 0) {
        bcharconv_sink_putc(s, '.');
        for (int i = 1; i <= precision; ++i) {
            uint8_t dig = (i < d->num_digits) ? d->digits[i] : 0u;
            bcharconv_sink_putc(s, (char)('0' + dig));
        }
    }
    bcharconv_emit_exp(s, 'e', sci_exp, 2);
}

static bcharconv_to_chars_result_t bcharconv_format_float_common(
    char                    *first,
    char                    *last,
    bool                     neg,
    bool                     is_inf,
    bool                     is_nan,
    bool                     is_zero,
    uint64_t                 c_mant,
    int                      q_exp2,
    bool                     lower_half,
    uint64_t                 hex_nibbles,
    int                      num_hex_nibbles,
    int                      hex_lead,
    int                      hex_bin_exp,
    bcharconv_chars_format_t fmt,
    bool                     has_fmt,
    bool                     has_prec,
    int                      precision)
{
    if (!first || !last || first > last) {
        bcharconv_to_chars_result_t bad = { last, BCHARCONV_INVALID_ARGUMENT };
        return bad;
    }
    if (has_fmt &&
        fmt != BCHARCONV_FMT_SCIENTIFIC &&
        fmt != BCHARCONV_FMT_FIXED &&
        fmt != BCHARCONV_FMT_GENERAL &&
        fmt != BCHARCONV_FMT_HEX)
    {
        bcharconv_to_chars_result_t bad = { last, BCHARCONV_INVALID_ARGUMENT };
        return bad;
    }

    bcharconv_sink_t s;
    bcharconv_sink_init(&s, first, last);
    if (neg) {
        bcharconv_sink_putc(&s, '-');
    }

    if (is_nan) {
        bcharconv_sink_puts(&s, "nan", 3u);
        return bcharconv_sink_finish(&s);
    }
    if (is_inf) {
        bcharconv_sink_puts(&s, "inf", 3u);
        return bcharconv_sink_finish(&s);
    }

    if (has_fmt && fmt == BCHARCONV_FMT_HEX) {
        int hex_prec = has_prec ? (precision < 0 ? 6 : precision) : -1;
        bcharconv_emit_hex_float(
            &s, is_zero, hex_nibbles, num_hex_nibbles, hex_lead, hex_bin_exp, hex_prec);
        return bcharconv_sink_finish(&s);
    }

    if (!has_prec) {
        /* Shortest exact round-trip formatting */
        if (is_zero) {
            if (has_fmt && fmt == BCHARCONV_FMT_SCIENTIFIC) {
                bcharconv_sink_puts(&s, "0e+00", 5u);
            } else {
                bcharconv_sink_putc(&s, '0');
            }
            return bcharconv_sink_finish(&s);
        }

        uint64_t dec_mant = 0u;
        int      exp10    = 0;
        bcharconv_schubfach(c_mant, q_exp2, lower_half, &dec_mant, &exp10);

        char digits[24];
        int num_digits = bcharconv_unpack_shortest_digits(dec_mant, &exp10, digits);
        int sci_exp    = exp10 + num_digits - 1;

        if (!has_fmt) {
            size_t flen = bcharconv_shortest_fixed_len(num_digits, exp10);
            size_t slen = bcharconv_shortest_sci_len(num_digits, sci_exp);
            if (flen <= slen) {
                bcharconv_emit_shortest_fixed(&s, digits, num_digits, exp10);
            } else {
                bcharconv_emit_shortest_sci(&s, digits, num_digits, sci_exp);
            }
        } else if (fmt == BCHARCONV_FMT_FIXED) {
            bcharconv_emit_shortest_fixed(&s, digits, num_digits, exp10);
        } else if (fmt == BCHARCONV_FMT_SCIENTIFIC) {
            bcharconv_emit_shortest_sci(&s, digits, num_digits, sci_exp);
        } else {
            /* GENERAL shortest: %g threshold [-4, max(6, num_digits)) preserving all round-trip digits */
            int gen_upper = (num_digits > 6) ? num_digits : 6;
            if (sci_exp >= -4 && sci_exp < gen_upper) {
                bcharconv_emit_shortest_fixed(&s, digits, num_digits, exp10);
            } else {
                bcharconv_emit_shortest_sci(&s, digits, num_digits, sci_exp);
            }
        }
        return bcharconv_sink_finish(&s);
    }

    /* Precision-specified decimal formatting via exact HPD + round-to-nearest-even */
    int prec = (precision < 0) ? 6 : precision;
    bcharconv_hpd_t hpd;
    if (is_zero) {
        hpd.num_digits = 0;
        hpd.dec_pt     = 0;
        hpd.truncated  = false;
    } else {
        bcharconv_hpd_from_u64(&hpd, c_mant);
        bcharconv_hpd_shift_pow2(&hpd, q_exp2);
    }

    if (fmt == BCHARCONV_FMT_FIXED) {
        if (!is_zero) {
            int keep = (int)hpd.dec_pt + prec;
            bcharconv_hpd_round_sig(&hpd, keep);
        }
        bcharconv_emit_hpd_fixed(&s, &hpd, prec);
    } else if (fmt == BCHARCONV_FMT_SCIENTIFIC) {
        if (!is_zero) {
            bcharconv_hpd_round_sig(&hpd, 1 + prec);
        }
        bcharconv_emit_hpd_sci(&s, &hpd, prec);
    } else {
        /* GENERAL with precision (%.*g rules: precision == 0 treated as 1, trailing zeros stripped) */
        int gprec = (prec == 0) ? 1 : prec;
        if (is_zero) {
            bcharconv_sink_putc(&s, '0');
        } else {
            bcharconv_hpd_round_sig(&hpd, gprec);
            int sci_exp = (hpd.num_digits == 0) ? 0 : ((int)hpd.dec_pt - 1);
            if (sci_exp >= -4 && sci_exp < gprec) {
                int frac_digits = (hpd.num_digits > (int)hpd.dec_pt)
                    ? (hpd.num_digits - (int)hpd.dec_pt)
                    : 0;
                bcharconv_emit_hpd_fixed(&s, &hpd, frac_digits);
            } else {
                int sci_frac = (hpd.num_digits > 1) ? (hpd.num_digits - 1) : 0;
                bcharconv_emit_hpd_sci(&s, &hpd, sci_frac);
            }
        }
    }

    return bcharconv_sink_finish(&s);
}

/* -------------------------------------------------------------------------
 * Public `f64` & `f32` `to_chars` Entry Points
 * ------------------------------------------------------------------------- */
static bcharconv_to_chars_result_t bcharconv_f64_dispatch(
    char *first, char *last, double value,
    bcharconv_chars_format_t fmt, bool has_fmt, bool has_prec, int precision)
{
    uint64_t bits   = bcharconv_f64_to_bits(value);
    bool     neg    = ((bits >> 63u) != 0u);
    uint32_t iexp   = (uint32_t)((bits >> 52u) & UINT64_C(0x7ff));
    uint64_t mant   = bits & UINT64_C(0xfffffffffffff);
    bool     is_inf = (iexp == 0x7ffu && mant == 0u);
    bool     is_nan = (iexp == 0x7ffu && mant != 0u);
    bool     is_zero = (iexp == 0u && mant == 0u);

    uint64_t c_mant     = (iexp != 0u) ? (UINT64_C(0x10000000000000) | mant) : mant;
    int      q_exp2     = (iexp != 0u) ? ((int)iexp - 1075) : -1074;
    bool     lower_half = (mant == 0u && iexp > 1u);
    int      hex_lead   = (iexp != 0u) ? 1 : 0;
    int      hex_exp    = (iexp != 0u) ? ((int)iexp - 1023) : -1022;

    return bcharconv_format_float_common(
        first, last, neg, is_inf, is_nan, is_zero,
        c_mant, q_exp2, lower_half,
        mant, 13, hex_lead, hex_exp,
        fmt, has_fmt, has_prec, precision);
}

static bcharconv_to_chars_result_t bcharconv_f32_dispatch(
    char *first, char *last, float value,
    bcharconv_chars_format_t fmt, bool has_fmt, bool has_prec, int precision)
{
    uint32_t bits    = bcharconv_f32_to_bits(value);
    bool     neg     = ((bits >> 31u) != 0u);
    uint32_t iexp    = (bits >> 23u) & 0xffu;
    uint32_t mant    = bits & 0x7fffffu;
    bool     is_inf  = (iexp == 0xffu && mant == 0u);
    bool     is_nan  = (iexp == 0xffu && mant != 0u);
    bool     is_zero = (iexp == 0u && mant == 0u);

    uint64_t c_mant     = (iexp != 0u) ? (uint64_t)(0x800000u | mant) : (uint64_t)mant;
    int      q_exp2     = (iexp != 0u) ? ((int)iexp - 150) : -149;
    bool     lower_half = (mant == 0u && iexp > 1u);
    int      hex_lead   = (iexp != 0u) ? 1 : 0;
    int      hex_exp    = (iexp != 0u) ? ((int)iexp - 127) : -126;
    uint64_t hex_nib    = ((uint64_t)mant) << 1u; /* 23 fraction bits -> 6 hex nibbles (24 bits) */

    return bcharconv_format_float_common(
        first, last, neg, is_inf, is_nan, is_zero,
        c_mant, q_exp2, lower_half,
        hex_nib, 6, hex_lead, hex_exp,
        fmt, has_fmt, has_prec, precision);
}

BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_f32(
    char *first, char *last, float value)
{
    return bcharconv_f32_dispatch(first, last, value, BCHARCONV_FMT_GENERAL, false, false, 0);
}

BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_f64(
    char *first, char *last, double value)
{
    return bcharconv_f64_dispatch(first, last, value, BCHARCONV_FMT_GENERAL, false, false, 0);
}

BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_f32_fmt(
    char *first, char *last, float value, bcharconv_chars_format_t fmt)
{
    return bcharconv_f32_dispatch(first, last, value, fmt, true, false, 0);
}

BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_f64_fmt(
    char *first, char *last, double value, bcharconv_chars_format_t fmt)
{
    return bcharconv_f64_dispatch(first, last, value, fmt, true, false, 0);
}

BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_f32_prec(
    char *first, char *last, float value, bcharconv_chars_format_t fmt, int precision)
{
    return bcharconv_f32_dispatch(first, last, value, fmt, true, true, precision);
}

BCHARCONV_API bcharconv_to_chars_result_t bcharconv_to_chars_f64_prec(
    char *first, char *last, double value, bcharconv_chars_format_t fmt, int precision)
{
    return bcharconv_f64_dispatch(first, last, value, fmt, true, true, precision);
}
/* --- End bcharconv_float_to.c --- */

/* --- Begin bcharconv_float_from.c --- */
/*
 * bcharconv_float_from.c - Exact locale-independent IEEE-754 float/double from_chars
 *   - Fast Eisel-Lemire 64x64->128 mantissa scaling
 *   - Exact stack-only High-Precision Decimal (HPD) fallback for boundary ties & subnormals
 *   - Exact hexadecimal floating-point parser with round-to-nearest-even
 */


static inline unsigned char bcharconv_ascii_lower(unsigned char c) {
    if (c >= (unsigned char)'A' && c <= (unsigned char)'Z') {
        return (unsigned char)(c + ((unsigned char)'a' - (unsigned char)'A'));
    }
    return c;
}

static inline bool bcharconv_is_digit(unsigned char c) {
    return c >= (unsigned char)'0' && c <= (unsigned char)'9';
}

static inline int bcharconv_hex_val(unsigned char c) {
    if (c >= (unsigned char)'0' && c <= (unsigned char)'9') {
        return (int)(c - (unsigned char)'0');
    }
    if (c >= (unsigned char)'a' && c <= (unsigned char)'f') {
        return (int)(c - (unsigned char)'a') + 10;
    }
    if (c >= (unsigned char)'A' && c <= (unsigned char)'F') {
        return (int)(c - (unsigned char)'A') + 10;
    }
    return -1;
}

static inline bool bcharconv_is_nchar(unsigned char c) {
    return (c >= (unsigned char)'0' && c <= (unsigned char)'9') ||
           (c >= (unsigned char)'a' && c <= (unsigned char)'z') ||
           (c >= (unsigned char)'A' && c <= (unsigned char)'Z') ||
           (c == (unsigned char)'_');
}

/* -------------------------------------------------------------------------
 * Target IEEE-754 Format Parameters (`f64` vs `f32`)
 * ------------------------------------------------------------------------- */
typedef struct bcharconv_ieee_spec {
    int p_bits;        /* 53 for f64, 24 for f32 */
    int bias;          /* 1023 for f64, 127 for f32 */
    int max_biased;    /* 2046 for f64, 254 for f32 */
    int max_sci_exp10; /* 309 for f64, 39 for f32 */
    int min_sci_exp10; /* -325 for f64, -46 for f32 */
    int el_base_shift; /* 9 for f64 (64 - 53 - 2), 38 for f32 (64 - 24 - 2) */
} bcharconv_ieee_spec_t;

static const bcharconv_ieee_spec_t bcharconv_spec_f64 = {
    53, 1023, 2046, 309, -325, 9
};

static const bcharconv_ieee_spec_t bcharconv_spec_f32 = {
    24, 127, 254, 39, -46, 38
};

typedef enum bcharconv_fp_status {
    BCHARCONV_FP_EXACT_OK = 0,
    BCHARCONV_FP_OVERFLOW,
    BCHARCONV_FP_UNDERFLOW
} bcharconv_fp_status_t;

static uint64_t bcharconv_pack_ieee(
    const bcharconv_ieee_spec_t *spec,
    bool                         neg,
    uint32_t                     biased_exp,
    uint64_t                     mant_frac)
{
    uint32_t frac_bits = (uint32_t)(spec->p_bits - 1);
    uint32_t exp_bits  = (spec->p_bits == 53) ? 11u : 8u;
    uint64_t sign_bit  = neg ? (UINT64_C(1) << (frac_bits + exp_bits)) : UINT64_C(0);
    return sign_bit | ((uint64_t)biased_exp << frac_bits) | mant_frac;
}

static uint64_t bcharconv_pack_zero(const bcharconv_ieee_spec_t *spec, bool neg) {
    return bcharconv_pack_ieee(spec, neg, 0u, 0u);
}

static uint64_t bcharconv_pack_inf(const bcharconv_ieee_spec_t *spec, bool neg) {
    uint32_t inf_exp = (uint32_t)(spec->max_biased + 1);
    return bcharconv_pack_ieee(spec, neg, inf_exp, 0u);
}

static uint64_t bcharconv_pack_qnan(const bcharconv_ieee_spec_t *spec, bool neg) {
    uint32_t nan_exp  = (uint32_t)(spec->max_biased + 1);
    uint64_t quiet_bit = UINT64_C(1) << (uint32_t)(spec->p_bits - 2);
    return bcharconv_pack_ieee(spec, neg, nan_exp, quiet_bit);
}

/* -------------------------------------------------------------------------
 * 1. Special Value Matcher (`inf`, `infinity`, `nan`, `nan(...)`)
 * ------------------------------------------------------------------------- */
static bool bcharconv_try_parse_special(
    const char                  *p,
    const char                  *last,
    bool                         neg,
    const bcharconv_ieee_spec_t *spec,
    const char                 **out_end,
    uint64_t                    *out_bits)
{
    if ((last - p) < 3) {
        return false;
    }
    unsigned char c0 = bcharconv_ascii_lower((unsigned char)p[0]);
    unsigned char c1 = bcharconv_ascii_lower((unsigned char)p[1]);
    unsigned char c2 = bcharconv_ascii_lower((unsigned char)p[2]);

    if (c0 == 'i' && c1 == 'n' && c2 == 'f') {
        p += 3;
        if ((last - p) >= 5 &&
            bcharconv_ascii_lower((unsigned char)p[0]) == 'i' &&
            bcharconv_ascii_lower((unsigned char)p[1]) == 'n' &&
            bcharconv_ascii_lower((unsigned char)p[2]) == 'i' &&
            bcharconv_ascii_lower((unsigned char)p[3]) == 't' &&
            bcharconv_ascii_lower((unsigned char)p[4]) == 'y')
        {
            p += 5;
        }
        *out_end  = p;
        *out_bits = bcharconv_pack_inf(spec, neg);
        return true;
    }

    if (c0 == 'n' && c1 == 'a' && c2 == 'n') {
        p += 3;
        if (p < last && *p == '(') {
            const char *q = p + 1;
            while (q < last && bcharconv_is_nchar((unsigned char)*q)) {
                q++;
            }
            if (q < last && *q == ')') {
                p = q + 1;
            }
        }
        *out_end  = p;
        *out_bits = bcharconv_pack_qnan(spec, neg);
        return true;
    }

    return false;
}

/* -------------------------------------------------------------------------
 * 2. Hexadecimal Float Parser (`BCHARCONV_FMT_HEX`, Exact RNE)
 * ------------------------------------------------------------------------- */
static bcharconv_from_chars_result_t bcharconv_parse_hex_float(
    const char                  *first,
    const char                  *p,
    const char                  *last,
    bool                         neg,
    const bcharconv_ieee_spec_t *spec,
    uint64_t                    *out_bits)
{
    bcharconv_from_chars_result_t res;

    bool     seen_digit   = false;
    bool     seen_nonzero = false;
    uint64_t mant         = 0u;
    int      n_collected  = 0;
    bool     sticky       = false;
    int64_t  first_nib_exp = 0;
    int64_t  cur_nib_pos   = 0;

    /* Integer hex digits before '.' */
    const char *int_start = p;
    while (p < last && bcharconv_hex_val((unsigned char)*p) >= 0) {
        p++;
    }
    int64_t int_count = (int64_t)(p - int_start);
    if (int_count > 0) {
        seen_digit  = true;
        cur_nib_pos = int_count - 1;
        for (const char *q = int_start; q < p; ++q, --cur_nib_pos) {
            int hv = bcharconv_hex_val((unsigned char)*q);
            if (!seen_nonzero) {
                if (hv == 0) continue;
                seen_nonzero  = true;
                first_nib_exp = cur_nib_pos;
            }
            if (n_collected < 16) {
                mant = (mant << 4u) | (uint64_t)hv;
                n_collected++;
            } else if (hv != 0) {
                sticky = true;
            }
        }
    }

    /* Fractional hex digits after '.' */
    if (p < last && *p == '.') {
        p++;
        int64_t frac_pos = -1;
        while (p < last) {
            int hv = bcharconv_hex_val((unsigned char)*p);
            if (hv < 0) break;
            seen_digit = true;
            if (!seen_nonzero) {
                if (hv != 0) {
                    seen_nonzero  = true;
                    first_nib_exp = frac_pos;
                    mant          = (uint64_t)hv;
                    n_collected   = 1;
                }
            } else if (n_collected < 16) {
                mant = (mant << 4u) | (uint64_t)hv;
                n_collected++;
            } else if (hv != 0) {
                sticky = true;
            }
            frac_pos--;
            p++;
        }
    }

    if (!seen_digit) {
        res.ptr = first;
        res.ec  = BCHARCONV_INVALID_ARGUMENT;
        return res;
    }

    /* Optional binary exponent [pP][+-]?[0-9]+ */
    int64_t p_exp = 0;
    if (p < last && (*p == 'p' || *p == 'P')) {
        const char *ep = p + 1;
        bool exp_neg = false;
        if (ep < last && (*ep == '+' || *ep == '-')) {
            exp_neg = (*ep == '-');
            ep++;
        }
        if (ep < last && bcharconv_is_digit((unsigned char)*ep)) {
            int64_t eacc = 0;
            while (ep < last && bcharconv_is_digit((unsigned char)*ep)) {
                if (eacc < INT64_C(10000000)) {
                    eacc = eacc * 10 + (int64_t)(*ep - '0');
                }
                ep++;
            }
            p_exp = exp_neg ? -eacc : eacc;
            p     = ep;
        }
    }

    if (!seen_nonzero) {
        *out_bits = bcharconv_pack_zero(spec, neg);
        res.ptr   = p;
        res.ec    = BCHARCONV_OK;
        return res;
    }

    /* Normalize mantissa so MSB is at bit 63 */
    if (n_collected < 16) {
        mant <<= (uint32_t)((16 - n_collected) * 4);
    }
    uint32_t lz = bcharconv_clz64(mant); /* 0..3 */
    if (lz > 0u) {
        mant <<= lz;
    }
    int64_t msb_exp2 = (first_nib_exp * INT64_C(4)) + (int64_t)(3 - (int)lz) + p_exp;

    if (msb_exp2 + (int64_t)spec->bias > (int64_t)spec->max_biased) {
        *out_bits = bcharconv_pack_inf(spec, neg);
        res.ptr   = p;
        res.ec    = BCHARCONV_RESULT_OUT_OF_RANGE;
        return res;
    }

    int emin = 1 - spec->bias;
    int64_t keep64 = (msb_exp2 + (int64_t)spec->bias >= 1)
        ? (int64_t)spec->p_bits
        : (msb_exp2 - (int64_t)(emin - spec->p_bits));

    if (keep64 < 0) {
        *out_bits = bcharconv_pack_zero(spec, neg);
        res.ptr   = p;
        res.ec    = BCHARCONV_RESULT_OUT_OF_RANGE;
        return res;
    }

    if (keep64 == 0) {
        /* MSB of `mant` is at bit 63, which represents 0.5 * ULP_subnormal */
        bool strictly_above_half = ((mant & UINT64_C(0x7fffffffffffffff)) != 0u) || sticky;
        if (strictly_above_half) {
            *out_bits = bcharconv_pack_ieee(spec, neg, 0u, UINT64_C(1));
            res.ptr   = p;
            res.ec    = BCHARCONV_OK;
        } else {
            *out_bits = bcharconv_pack_zero(spec, neg);
            res.ptr   = p;
            res.ec    = BCHARCONV_RESULT_OUT_OF_RANGE;
        }
        return res;
    }

    int      keep      = (int)keep64; /* 1 .. spec->p_bits */
    uint32_t drop      = (uint32_t)(64 - keep);
    uint64_t q         = mant >> drop;
    uint64_t round_bit = (mant >> (drop - 1u)) & UINT64_C(1);
    uint64_t tail_mask = (drop > 1u) ? ((UINT64_C(1) << (drop - 1u)) - UINT64_C(1)) : UINT64_C(0);
    bool     has_tail  = ((mant & tail_mask) != 0u) || sticky;

    if (round_bit != 0u && (has_tail || ((q & UINT64_C(1)) != 0u))) {
        q += UINT64_C(1);
    }

    int biased = (msb_exp2 + (int64_t)spec->bias >= 1) ? (int)(msb_exp2 + (int64_t)spec->bias) : 0;
    if (biased >= 1) {
        if (q >= (UINT64_C(1) << (uint32_t)spec->p_bits)) {
            q >>= 1u;
            biased++;
            if (biased > spec->max_biased) {
                *out_bits = bcharconv_pack_inf(spec, neg);
                res.ptr   = p;
                res.ec    = BCHARCONV_RESULT_OUT_OF_RANGE;
                return res;
            }
        }
        uint64_t frac_mask = (UINT64_C(1) << (uint32_t)(spec->p_bits - 1)) - UINT64_C(1);
        *out_bits = bcharconv_pack_ieee(spec, neg, (uint32_t)biased, q & frac_mask);
    } else {
        /* Subnormal (may promote to smallest normal if q == 1 << (p_bits - 1)) */
        if (q >= (UINT64_C(1) << (uint32_t)(spec->p_bits - 1))) {
            *out_bits = bcharconv_pack_ieee(spec, neg, 1u, 0u);
        } else {
            *out_bits = bcharconv_pack_ieee(spec, neg, 0u, q);
        }
    }

    res.ptr = p;
    res.ec  = BCHARCONV_OK;
    return res;
}

/* -------------------------------------------------------------------------
 * 3. Eisel-Lemire 128-bit Decimal Fast Path + Exact HPD Fallback
 * ------------------------------------------------------------------------- */
static bool bcharconv_eisel_lemire(
    uint64_t                     w,
    int                          q,
    bool                         neg,
    const bcharconv_ieee_spec_t *spec,
    uint64_t                    *out_bits)
{
    if (q < BCHARCONV_POW5_MIN_EXP || q > BCHARCONV_POW5_MAX_EXP) {
        return false;
    }

    uint32_t         lz   = bcharconv_clz64(w);
    uint64_t         wn   = w << lz;
    bcharconv_u128_t p5   = bcharconv_pow5_get(q);
    int              e2   = bcharconv_pow5_e2(q);
    bcharconv_u128_t z    = bcharconv_umul128(wn, p5.hi);
    uint32_t         up   = (uint32_t)(z.hi >> 63u);
    uint32_t         sh   = (uint32_t)spec->el_base_shift + up;
    uint64_t         mask = (UINT64_C(1) << sh) - UINT64_C(1);

    int exp2   = q + e2 - (int)lz + 62 + (int)up;
    int biased = exp2 + spec->bias;
    if (biased <= 0 || biased >= spec->max_biased) {
        return false;
    }

    if ((z.hi & mask) == mask || (z.hi & mask) == 0u) {
        /* Refine with second 64x64->128 product wn * p5.lo */
        bcharconv_u128_t r   = bcharconv_umul128(wn, p5.lo);
        uint64_t         zlo = z.lo + r.hi;
        if (zlo < z.lo) {
            z.hi += UINT64_C(1);
            if ((z.hi >> 63u) > up) {
                up = 1u;
                sh = (uint32_t)spec->el_base_shift + 1u;
                mask = (UINT64_C(1) << sh) - UINT64_C(1);
                biased++;
                if (biased >= spec->max_biased) {
                    return false;
                }
            }
        }
        z.lo = zlo;
        if ((z.hi & mask) == mask) {
            /* Could still carry if z.lo + 1 overflows */
            if (z.lo >= UINT64_MAX - wn) {
                return false;
            }
        }
        if ((z.hi & mask) == 0u && z.lo <= wn) {
            /* Indistinguishable from an exact halfway tie; defer to HPD */
            return false;
        }
    }

    uint64_t sig_plus_round = z.hi >> sh;
    uint64_t mant = (sig_plus_round >> 1u) + (sig_plus_round & UINT64_C(1));
    if (mant >= (UINT64_C(1) << (uint32_t)spec->p_bits)) {
        mant >>= 1u;
        biased++;
        if (biased > spec->max_biased) {
            return false;
        }
    }

    uint64_t frac_mask = (UINT64_C(1) << (uint32_t)(spec->p_bits - 1)) - UINT64_C(1);
    *out_bits = bcharconv_pack_ieee(spec, neg, (uint32_t)biased, mant & frac_mask);
    return true;
}

static uint64_t bcharconv_hpd_peek_int_clamped(const bcharconv_hpd_t *d) {
    if (d->num_digits == 0 || d->dec_pt <= 0) {
        return 0u;
    }
    if (d->dec_pt > 18) {
        return UINT64_MAX;
    }
    uint64_t v = 0u;
    for (int32_t i = 0; i < d->dec_pt; ++i) {
        uint8_t dig = (i < d->num_digits) ? d->digits[i] : 0u;
        v = v * 10u + (uint64_t)dig;
    }
    return v;
}

static bcharconv_fp_status_t bcharconv_hpd_to_ieee(
    const char                  *int_begin,
    const char                  *int_end,
    const char                  *frac_begin,
    const char                  *frac_end,
    int                          sci_exp10,
    bool                         neg,
    const bcharconv_ieee_spec_t *spec,
    uint64_t                    *out_bits)
{
    bcharconv_hpd_t d;
    d.num_digits = 0;
    d.dec_pt     = (int32_t)(sci_exp10 + 1);
    d.truncated  = false;

    const int max_load = 800;
    bool seen_nz = false;
    for (const char *q = int_begin; q < int_end; ++q) {
        uint8_t dig = (uint8_t)(*q - '0');
        if (!seen_nz) {
            if (dig == 0u) continue;
            seen_nz = true;
        }
        if (d.num_digits < max_load) {
            d.digits[d.num_digits++] = dig;
        } else if (dig != 0u) {
            d.truncated = true;
        }
    }
    for (const char *q = frac_begin; q < frac_end; ++q) {
        uint8_t dig = (uint8_t)(*q - '0');
        if (!seen_nz) {
            if (dig == 0u) continue;
            seen_nz = true;
        }
        if (d.num_digits < max_load) {
            d.digits[d.num_digits++] = dig;
        } else if (dig != 0u) {
            d.truncated = true;
        }
    }
    while (d.num_digits > 0 && d.digits[d.num_digits - 1] == 0u) {
        d.num_digits--;
    }

    /* floor(sci_exp10 * log2(10)) = floor(sci_exp10 * log2(5)) + sci_exp10 */
    int est_exp2 = (bcharconv_pow5_e2(sci_exp10) - 1) + sci_exp10;
    int emin_ulp = (1 - spec->bias) - (spec->p_bits - 1);
    int ulp_exp2 = est_exp2 - (spec->p_bits - 1);
    if (ulp_exp2 < emin_ulp) {
        ulp_exp2 = emin_ulp;
    }

    bcharconv_hpd_shift_pow2(&d, -ulp_exp2);

    uint64_t upper_lim = UINT64_C(1) << (uint32_t)spec->p_bits;
    uint64_t lower_lim = UINT64_C(1) << (uint32_t)(spec->p_bits - 1);

    while (bcharconv_hpd_peek_int_clamped(&d) >= upper_lim) {
        bcharconv_hpd_shift_pow2(&d, -1);
        ulp_exp2++;
    }
    while (ulp_exp2 > emin_ulp && bcharconv_hpd_peek_int_clamped(&d) < lower_lim) {
        bcharconv_hpd_shift_pow2(&d, 1);
        ulp_exp2--;
    }

    uint64_t mant = bcharconv_hpd_round_int(&d);
    if (mant >= upper_lim) {
        mant >>= 1u;
        ulp_exp2++;
    }

    if (mant == 0u) {
        *out_bits = bcharconv_pack_zero(spec, neg);
        return BCHARCONV_FP_UNDERFLOW;
    }

    if (ulp_exp2 == emin_ulp && mant < lower_lim) {
        *out_bits = bcharconv_pack_ieee(spec, neg, 0u, mant);
        return BCHARCONV_FP_EXACT_OK;
    }

    int biased = ulp_exp2 + (spec->p_bits - 1) + spec->bias;
    if (biased > spec->max_biased) {
        *out_bits = bcharconv_pack_inf(spec, neg);
        return BCHARCONV_FP_OVERFLOW;
    }

    *out_bits = bcharconv_pack_ieee(spec, neg, (uint32_t)biased, mant & (lower_lim - UINT64_C(1)));
    return BCHARCONV_FP_EXACT_OK;
}

static bcharconv_from_chars_result_t bcharconv_parse_float_common(
    const char                  *first,
    const char                  *last,
    bcharconv_chars_format_t     fmt,
    const bcharconv_ieee_spec_t *spec,
    uint64_t                    *out_bits)
{
    bcharconv_from_chars_result_t res;
    if (!first || !last || first > last || !out_bits) {
        res.ptr = first;
        res.ec  = BCHARCONV_INVALID_ARGUMENT;
        return res;
    }
    if (fmt != BCHARCONV_FMT_SCIENTIFIC &&
        fmt != BCHARCONV_FMT_FIXED &&
        fmt != BCHARCONV_FMT_GENERAL &&
        fmt != BCHARCONV_FMT_HEX)
    {
        res.ptr = first;
        res.ec  = BCHARCONV_INVALID_ARGUMENT;
        return res;
    }
    if (first == last) {
        res.ptr = first;
        res.ec  = BCHARCONV_INVALID_ARGUMENT;
        return res;
    }

    const char *p = first;
    bool neg = false;
    if (*p == '-') {
        neg = true;
        p++;
        if (p == last) {
            res.ptr = first;
            res.ec  = BCHARCONV_INVALID_ARGUMENT;
            return res;
        }
    }

    /* Check special values: inf / infinity / nan / nan(...) */
    const char *spec_end = NULL;
    if (bcharconv_try_parse_special(p, last, neg, spec, &spec_end, out_bits)) {
        res.ptr = spec_end;
        res.ec  = BCHARCONV_OK;
        return res;
    }

    if (fmt == BCHARCONV_FMT_HEX) {
        return bcharconv_parse_hex_float(first, p, last, neg, spec, out_bits);
    }

    /* Decimal significand */
    const char *int_begin = p;
    while (p < last && bcharconv_is_digit((unsigned char)*p)) {
        p++;
    }
    const char *int_end = p;

    const char *frac_begin = p;
    const char *frac_end   = p;
    if (p < last && *p == '.') {
        p++;
        frac_begin = p;
        while (p < last && bcharconv_is_digit((unsigned char)*p)) {
            p++;
        }
        frac_end = p;
    }

    if (int_begin == int_end && frac_begin == frac_end) {
        res.ptr = first;
        res.ec  = BCHARCONV_INVALID_ARGUMENT;
        return res;
    }

    /* Exponent according to FIXED / SCIENTIFIC / GENERAL */
    int64_t exp10 = 0;
    bool    has_exp = false;
    if (fmt != BCHARCONV_FMT_FIXED && p < last && (*p == 'e' || *p == 'E')) {
        const char *ep = p + 1;
        bool exp_neg = false;
        if (ep < last && (*ep == '+' || *ep == '-')) {
            exp_neg = (*ep == '-');
            ep++;
        }
        if (ep < last && bcharconv_is_digit((unsigned char)*ep)) {
            int64_t eacc = 0;
            while (ep < last && bcharconv_is_digit((unsigned char)*ep)) {
                if (eacc < INT64_C(10000000)) {
                    eacc = eacc * 10 + (int64_t)(*ep - '0');
                }
                ep++;
            }
            exp10   = exp_neg ? -eacc : eacc;
            p       = ep;
            has_exp = true;
        }
    }

    if (fmt == BCHARCONV_FMT_SCIENTIFIC && !has_exp) {
        res.ptr = first;
        res.ec  = BCHARCONV_INVALID_ARGUMENT;
        return res;
    }

    /* Collect first 19 significant digits and scientific exponent */
    uint64_t w19         = 0u;
    int      n_w19       = 0;
    bool     more_nz     = false;
    bool     seen_nz     = false;
    int64_t  first_d_exp = 0;
    int64_t  cur_pos     = (int64_t)(int_end - int_begin) - 1;

    for (const char *q = int_begin; q < int_end; ++q, --cur_pos) {
        uint32_t dig = (uint32_t)(*q - '0');
        if (!seen_nz) {
            if (dig == 0u) continue;
            seen_nz     = true;
            first_d_exp = cur_pos;
        }
        if (n_w19 < 19) {
            w19 = w19 * UINT64_C(10) + (uint64_t)dig;
            n_w19++;
        } else if (dig != 0u) {
            more_nz = true;
        }
    }

    int64_t frac_pos = -1;
    for (const char *q = frac_begin; q < frac_end; ++q, --frac_pos) {
        uint32_t dig = (uint32_t)(*q - '0');
        if (!seen_nz) {
            if (dig == 0u) continue;
            seen_nz     = true;
            first_d_exp = frac_pos;
        }
        if (n_w19 < 19) {
            w19 = w19 * UINT64_C(10) + (uint64_t)dig;
            n_w19++;
        } else if (dig != 0u) {
            more_nz = true;
        }
    }

    if (!seen_nz) {
        *out_bits = bcharconv_pack_zero(spec, neg);
        res.ptr   = p;
        res.ec    = BCHARCONV_OK;
        return res;
    }

    int64_t sci_exp64 = first_d_exp + exp10;
    if (sci_exp64 > (int64_t)spec->max_sci_exp10) {
        *out_bits = bcharconv_pack_inf(spec, neg);
        res.ptr   = p;
        res.ec    = BCHARCONV_RESULT_OUT_OF_RANGE;
        return res;
    }
    if (sci_exp64 < (int64_t)spec->min_sci_exp10) {
        *out_bits = bcharconv_pack_zero(spec, neg);
        res.ptr   = p;
        res.ec    = BCHARCONV_RESULT_OUT_OF_RANGE;
        return res;
    }

    int sci_exp10 = (int)sci_exp64;
    int q19       = sci_exp10 - (n_w19 - 1);

    if (!more_nz && bcharconv_eisel_lemire(w19, q19, neg, spec, out_bits)) {
        res.ptr = p;
        res.ec  = BCHARCONV_OK;
        return res;
    }

    bcharconv_fp_status_t st = bcharconv_hpd_to_ieee(
        int_begin, int_end, frac_begin, frac_end, sci_exp10, neg, spec, out_bits);
    res.ptr = p;
    res.ec  = (st == BCHARCONV_FP_EXACT_OK) ? BCHARCONV_OK : BCHARCONV_RESULT_OUT_OF_RANGE;
    return res;
}

/* -------------------------------------------------------------------------
 * Public `f64` & `f32` `from_chars` Entry Points
 * ------------------------------------------------------------------------- */
BCHARCONV_API bcharconv_from_chars_result_t bcharconv_from_chars_f64(
    const char              *first,
    const char              *last,
    double                  *out_value,
    bcharconv_chars_format_t fmt)
{
    if (!out_value) {
        bcharconv_from_chars_result_t bad = { first, BCHARCONV_INVALID_ARGUMENT };
        return bad;
    }
    uint64_t bits = 0u;
    bcharconv_from_chars_result_t r = bcharconv_parse_float_common(
        first, last, fmt, &bcharconv_spec_f64, &bits);
    if (r.ec == BCHARCONV_OK || r.ec == BCHARCONV_RESULT_OUT_OF_RANGE) {
        *out_value = bcharconv_bits_to_f64(bits);
    }
    return r;
}

BCHARCONV_API bcharconv_from_chars_result_t bcharconv_from_chars_f32(
    const char              *first,
    const char              *last,
    float                   *out_value,
    bcharconv_chars_format_t fmt)
{
    if (!out_value) {
        bcharconv_from_chars_result_t bad = { first, BCHARCONV_INVALID_ARGUMENT };
        return bad;
    }
    uint64_t bits = 0u;
    bcharconv_from_chars_result_t r = bcharconv_parse_float_common(
        first, last, fmt, &bcharconv_spec_f32, &bits);
    if (r.ec == BCHARCONV_OK || r.ec == BCHARCONV_RESULT_OUT_OF_RANGE) {
        *out_value = bcharconv_bits_to_f32((uint32_t)bits);
    }
    return r;
}
/* --- End bcharconv_float_from.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BCHARCONV_IMPLEMENTATION_INCLUDED */
#endif /* BCHARCONV_IMPLEMENTATION */
