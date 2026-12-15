/*
 * bcharconv_int.c - Locale-independent integer to_chars and from_chars (bases 2..36)
 */

#include "bcharconv_internal.h"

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
