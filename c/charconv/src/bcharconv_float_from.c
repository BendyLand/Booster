/*
 * bcharconv_float_from.c - Exact locale-independent IEEE-754 float/double from_chars
 *   - Fast Eisel-Lemire 64x64->128 mantissa scaling
 *   - Exact stack-only High-Precision Decimal (HPD) fallback for boundary ties & subnormals
 *   - Exact hexadecimal floating-point parser with round-to-nearest-even
 */

#include "bcharconv_internal.h"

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
