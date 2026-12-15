/*
 * bi128_bits_conv.c - Bitwise operations, UB-free shifts, bit scans, double & base-2..36 conversions
 */

#include "bi128_internal.h"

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
