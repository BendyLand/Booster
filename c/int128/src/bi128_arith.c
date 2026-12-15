/*
 * bi128_arith.c - 128-bit arithmetic, exact division/modulo, overflow checks, & comparisons
 */

#include "bi128_internal.h"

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
