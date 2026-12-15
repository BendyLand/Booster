/*
 * bcharconv_float_to.c - Exact locale-independent IEEE-754 float/double to_chars
 *   - Shortest round-trip decimal via 128-bit Schubfach scaling
 *   - Arbitrary-precision FIXED / SCIENTIFIC / GENERAL via exact stack HPD RNE
 *   - Shortest & precision HEX float formatting
 */

#include "bcharconv_internal.h"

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
