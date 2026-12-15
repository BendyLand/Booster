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
