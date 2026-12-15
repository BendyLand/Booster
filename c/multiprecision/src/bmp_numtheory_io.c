/*
 * bmp_numtheory_io.c - Binary & modular exponentiation, GCD/LCM, infinite
 *                      two's-complement bitwise/shift ops, and string formatting
 */

#include "bmp_internal.h"

/* -------------------------------------------------------------------------
 * 4. Exponentiation & Number Theory
 * ------------------------------------------------------------------------- */
BMP_API bmp_err_t bmp_pow_u32(bmp_int_t *dst, const bmp_int_t *base, uint32_t exp) {
    if (!dst || !base) return BMP_ERR_INVALID_ARG;
    dst->alloc = bmp_resolve_alloc(dst->alloc);

    if (exp == 0u) {
        return bmp_set_u64(dst, 1ULL);
    }
    if (base->size == 0u) {
        dst->size = 0u;
        dst->neg  = false;
        return BMP_OK;
    }
    if (exp == 1u) {
        return bmp_copy(dst, base);
    }
    if (base->size == 1u && base->limbs[0] == 1u) {
        bool res_neg = base->neg && ((exp & 1u) != 0u);
        return bmp_set_i64(dst, res_neg ? -1 : 1);
    }

    bmp_int_t acc;
    bmp_int_t cur;
    bmp_init(&acc, dst->alloc);
    bmp_init(&cur, dst->alloc);

    bmp_err_t err = bmp_set_u64(&acc, 1ULL);
    if (err == BMP_OK) err = bmp_copy(&cur, base);
    if (err != BMP_OK) {
        bmp_destroy(&acc);
        bmp_destroy(&cur);
        return err;
    }

    uint32_t e = exp;
    while (e > 0u) {
        if ((e & 1u) != 0u) {
            err = bmp_mul(&acc, &acc, &cur);
            if (err != BMP_OK) {
                bmp_destroy(&acc);
                bmp_destroy(&cur);
                return err;
            }
        }
        e >>= 1u;
        if (e > 0u) {
            err = bmp_mul(&cur, &cur, &cur);
            if (err != BMP_OK) {
                bmp_destroy(&acc);
                bmp_destroy(&cur);
                return err;
            }
        }
    }

    bmp_destroy(&cur);
    return bmp_replace_with_temp(dst, &acc);
}

BMP_API bmp_err_t bmp_powm(
    bmp_int_t       *dst,
    const bmp_int_t *base,
    const bmp_int_t *exp,
    const bmp_int_t *mod
) {
    if (!dst || !base || !exp || !mod) return BMP_ERR_INVALID_ARG;
    dst->alloc = bmp_resolve_alloc(dst->alloc);

    if (mod->size == 0u) return BMP_ERR_DIV_BY_ZERO;
    if (exp->size > 0u && exp->neg) return BMP_ERR_NEGATIVE_EXP;

    /* Any integer modulo 1 is 0 (canonical residue in [0, |mod| - 1]). */
    if (mod->size == 1u && mod->limbs[0] == 1u) {
        dst->size = 0u;
        dst->neg  = false;
        return BMP_OK;
    }

    if (exp->size == 0u) {
        return bmp_set_u64(dst, 1ULL);
    }

    bmp_int_t m_abs;
    bmp_int_t b_red;
    bmp_int_t acc;
    bmp_init(&m_abs, dst->alloc);
    bmp_init(&b_red, dst->alloc);
    bmp_init(&acc, dst->alloc);

    bmp_err_t err = bmp_abs(&m_abs, mod);
    if (err == BMP_OK) err = bmp_mod(&b_red, base, &m_abs);
    if (err == BMP_OK && b_red.neg) {
        err = bmp_add(&b_red, &b_red, &m_abs);
    }
    if (err != BMP_OK) {
        bmp_destroy(&m_abs);
        bmp_destroy(&b_red);
        bmp_destroy(&acc);
        return err;
    }

    if (b_red.size == 0u) {
        bmp_destroy(&m_abs);
        bmp_destroy(&b_red);
        bmp_destroy(&acc);
        dst->size = 0u;
        dst->neg  = false;
        return BMP_OK;
    }

    /* Left-to-right binary modular exponentiation from MSB down to bit 0 */
    err = bmp_copy(&acc, &b_red);
    if (err != BMP_OK) {
        bmp_destroy(&m_abs);
        bmp_destroy(&b_red);
        bmp_destroy(&acc);
        return err;
    }

    size_t bl = bmp_bit_length(exp);
    size_t bit = bl - 1u;
    while (bit-- > 0u) {
        err = bmp_mul(&acc, &acc, &acc);
        if (err == BMP_OK) err = bmp_mod(&acc, &acc, &m_abs);
        if (err == BMP_OK && bmp_test_bit(exp, bit)) {
            err = bmp_mul(&acc, &acc, &b_red);
            if (err == BMP_OK) err = bmp_mod(&acc, &acc, &m_abs);
        }
        if (err != BMP_OK) {
            bmp_destroy(&m_abs);
            bmp_destroy(&b_red);
            bmp_destroy(&acc);
            return err;
        }
    }

    bmp_destroy(&m_abs);
    bmp_destroy(&b_red);
    return bmp_replace_with_temp(dst, &acc);
}

BMP_API bmp_err_t bmp_gcd(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b) {
    if (!dst || !a || !b) return BMP_ERR_INVALID_ARG;
    dst->alloc = bmp_resolve_alloc(dst->alloc);

    if (a->size == 0u) return bmp_abs(dst, b);
    if (b->size == 0u) return bmp_abs(dst, a);

    bmp_int_t u;
    bmp_int_t v;
    bmp_init(&u, dst->alloc);
    bmp_init(&v, dst->alloc);

    bmp_err_t err = bmp_abs(&u, a);
    if (err == BMP_OK) err = bmp_abs(&v, b);
    if (err != BMP_OK) {
        bmp_destroy(&u);
        bmp_destroy(&v);
        return err;
    }

    while (v.size > 0u) {
        err = bmp_mod(&u, &u, &v);
        if (err != BMP_OK) {
            bmp_destroy(&u);
            bmp_destroy(&v);
            return err;
        }
        bmp_swap(&u, &v);
    }

    u.neg = false;
    bmp_normalize(&u);
    bmp_destroy(&v);
    return bmp_replace_with_temp(dst, &u);
}

BMP_API bmp_err_t bmp_lcm(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b) {
    if (!dst || !a || !b) return BMP_ERR_INVALID_ARG;
    dst->alloc = bmp_resolve_alloc(dst->alloc);

    if (a->size == 0u || b->size == 0u) {
        dst->size = 0u;
        dst->neg  = false;
        return BMP_OK;
    }

    bmp_int_t g;
    bmp_int_t ua;
    bmp_int_t ub;
    bmp_init(&g, dst->alloc);
    bmp_init(&ua, dst->alloc);
    bmp_init(&ub, dst->alloc);

    bmp_err_t err = bmp_gcd(&g, a, b);
    if (err == BMP_OK) err = bmp_abs(&ua, a);
    if (err == BMP_OK) err = bmp_abs(&ub, b);
    if (err == BMP_OK) err = bmp_div(&ua, &ua, &g);
    if (err == BMP_OK) err = bmp_mul(&ua, &ua, &ub);

    bmp_destroy(&g);
    bmp_destroy(&ub);
    if (err != BMP_OK) {
        bmp_destroy(&ua);
        return err;
    }
    ua.neg = false;
    bmp_normalize(&ua);
    return bmp_replace_with_temp(dst, &ua);
}

/* -------------------------------------------------------------------------
 * 5. Bitwise & Shift Operations (Infinite Two's-Complement Semantics)
 * ------------------------------------------------------------------------- */
BMP_API bmp_err_t bmp_shl_bits(bmp_int_t *dst, const bmp_int_t *src, size_t bits) {
    if (!dst || !src) return BMP_ERR_INVALID_ARG;
    dst->alloc = bmp_resolve_alloc(dst->alloc);

    if (src->size == 0u || bits == 0u) {
        return bmp_copy(dst, src);
    }

    size_t limb_shift  = bits / 32u;
    uint32_t bit_shift = (uint32_t)(bits % 32u);
    size_t extra       = (bit_shift != 0u) ? 1u : 0u;
    if (limb_shift > SIZE_MAX - src->size - extra) return BMP_ERR_OOM;

    size_t out_cap = src->size + limb_shift + extra;
    bmp_int_t tmp;
    bmp_init(&tmp, dst->alloc);
    bmp_err_t err = bmp_reserve_limbs(&tmp, out_cap);
    if (err != BMP_OK) return err;

    if (limb_shift > 0u) {
        memset(tmp.limbs, 0, limb_shift * sizeof(uint32_t));
    }

    if (bit_shift == 0u) {
        memcpy(tmp.limbs + limb_shift, src->limbs, src->size * sizeof(uint32_t));
        tmp.size = src->size + limb_shift;
    } else {
        uint32_t carry = 0u;
        for (size_t i = 0; i < src->size; ++i) {
            uint32_t v = src->limbs[i];
            tmp.limbs[limb_shift + i] = (v << bit_shift) | carry;
            carry = v >> (32u - bit_shift);
        }
        tmp.size = src->size + limb_shift;
        if (carry != 0u) {
            tmp.limbs[tmp.size++] = carry;
        }
    }

    tmp.neg = src->neg;
    bmp_normalize(&tmp);
    return bmp_replace_with_temp(dst, &tmp);
}

BMP_API bmp_err_t bmp_shr_bits(bmp_int_t *dst, const bmp_int_t *src, size_t bits) {
    if (!dst || !src) return BMP_ERR_INVALID_ARG;
    dst->alloc = bmp_resolve_alloc(dst->alloc);

    if (src->size == 0u || bits == 0u) {
        return bmp_copy(dst, src);
    }

    size_t limb_shift  = bits / 32u;
    uint32_t bit_shift = (uint32_t)(bits % 32u);

    if (limb_shift >= src->size) {
        if (src->neg) {
            return bmp_set_i64(dst, -1);
        }
        dst->size = 0u;
        dst->neg  = false;
        return BMP_OK;
    }

    bool has_rem = false;
    if (src->neg) {
        for (size_t i = 0; i < limb_shift; ++i) {
            if (src->limbs[i] != 0u) {
                has_rem = true;
                break;
            }
        }
        if (!has_rem && bit_shift > 0u) {
            uint32_t mask = ((uint32_t)1u << bit_shift) - 1u;
            if ((src->limbs[limb_shift] & mask) != 0u) {
                has_rem = true;
            }
        }
    }

    size_t new_n = src->size - limb_shift;
    bmp_int_t tmp;
    bmp_init(&tmp, dst->alloc);
    bmp_err_t err = bmp_reserve_limbs(&tmp, new_n + 1u);
    if (err != BMP_OK) return err;

    if (bit_shift == 0u) {
        memcpy(tmp.limbs, src->limbs + limb_shift, new_n * sizeof(uint32_t));
    } else {
        for (size_t i = 0; i < new_n - 1u; ++i) {
            tmp.limbs[i] = (src->limbs[limb_shift + i] >> bit_shift) |
                           (src->limbs[limb_shift + i + 1u] << (32u - bit_shift));
        }
        tmp.limbs[new_n - 1u] = src->limbs[src->size - 1u] >> bit_shift;
    }
    tmp.size = new_n;

    if (has_rem) {
        uint64_t carry = 1ULL;
        for (size_t i = 0; i < tmp.size && carry > 0ULL; ++i) {
            uint64_t s = (uint64_t)tmp.limbs[i] + carry;
            tmp.limbs[i] = (uint32_t)s;
            carry = s >> 32;
        }
        if (carry > 0ULL) {
            tmp.limbs[tmp.size++] = (uint32_t)carry;
        }
    }

    tmp.neg = src->neg;
    bmp_normalize(&tmp);
    return bmp_replace_with_temp(dst, &tmp);
}

typedef enum bmp_bitop_kind {
    BMP_BITOP_AND = 0,
    BMP_BITOP_OR  = 1,
    BMP_BITOP_XOR = 2
} bmp_bitop_kind_t;

static uint32_t bmp_apply_bitop_u32(bmp_bitop_kind_t op, uint32_t x, uint32_t y) {
    switch (op) {
        case BMP_BITOP_AND: return x & y;
        case BMP_BITOP_OR:  return x | y;
        default:            return x ^ y;
    }
}

static bmp_err_t bmp_bitwise_twos_comp(
    bmp_int_t       *dst,
    const bmp_int_t *a,
    const bmp_int_t *b,
    bmp_bitop_kind_t op
) {
    if (!dst || !a || !b) return BMP_ERR_INVALID_ARG;
    dst->alloc = bmp_resolve_alloc(dst->alloc);

    size_t max_n = (a->size > b->size) ? a->size : b->size;
    if (max_n == 0u) {
        dst->size = 0u;
        dst->neg  = false;
        return BMP_OK;
    }
    if (max_n == SIZE_MAX) return BMP_ERR_OOM;

    bmp_int_t tmp;
    bmp_init(&tmp, dst->alloc);
    bmp_err_t err = bmp_reserve_limbs(&tmp, max_n + 1u);
    if (err != BMP_OK) return err;

    bool a_neg = (a->size > 0u) && a->neg;
    bool b_neg = (b->size > 0u) && b->neg;
    bool a_seen_nz = false;
    bool b_seen_nz = false;

    for (size_t i = 0; i < max_n; ++i) {
        uint32_t am = (i < a->size) ? a->limbs[i] : 0u;
        uint32_t bm = (i < b->size) ? b->limbs[i] : 0u;
        uint32_t atc;
        uint32_t btc;

        if (!a_neg) {
            atc = am;
        } else if (!a_seen_nz) {
            if (am == 0u) {
                atc = 0u;
            } else {
                atc = ~(am - 1u);
                a_seen_nz = true;
            }
        } else {
            atc = ~am;
        }

        if (!b_neg) {
            btc = bm;
        } else if (!b_seen_nz) {
            if (bm == 0u) {
                btc = 0u;
            } else {
                btc = ~(bm - 1u);
                b_seen_nz = true;
            }
        } else {
            btc = ~bm;
        }

        tmp.limbs[i] = bmp_apply_bitop_u32(op, atc, btc);
    }

    uint32_t a_ext = a_neg ? 0xFFFFFFFFu : 0u;
    uint32_t b_ext = b_neg ? 0xFFFFFFFFu : 0u;
    uint32_t r_ext = bmp_apply_bitop_u32(op, a_ext, b_ext);

    tmp.size = max_n;
    if (r_ext == 0u) {
        tmp.neg = false;
    } else {
        uint64_t carry = 1ULL;
        for (size_t i = 0; i < max_n; ++i) {
            uint64_t s = (uint64_t)(~tmp.limbs[i]) + carry;
            tmp.limbs[i] = (uint32_t)s;
            carry = s >> 32;
        }
        if (carry > 0ULL) {
            tmp.limbs[tmp.size++] = (uint32_t)carry;
        }
        tmp.neg = true;
    }

    bmp_normalize(&tmp);
    return bmp_replace_with_temp(dst, &tmp);
}

BMP_API bmp_err_t bmp_bit_and(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b) {
    return bmp_bitwise_twos_comp(dst, a, b, BMP_BITOP_AND);
}

BMP_API bmp_err_t bmp_bit_or(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b) {
    return bmp_bitwise_twos_comp(dst, a, b, BMP_BITOP_OR);
}

BMP_API bmp_err_t bmp_bit_xor(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b) {
    return bmp_bitwise_twos_comp(dst, a, b, BMP_BITOP_XOR);
}

/* -------------------------------------------------------------------------
 * 6. String Formatting (`bmp_to_string`, `bmp_to_string_alloc`, `bmp_string_free`)
 * ------------------------------------------------------------------------- */
static const char bmp_g_digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";

static uint32_t bmp_pow2_bits(int base) {
    switch (base) {
        case 2:  return 1u;
        case 4:  return 2u;
        case 8:  return 3u;
        case 16: return 4u;
        case 32: return 5u;
        default: return 0u;
    }
}

/* Core formatting engine:
 * If `alloc_out != NULL`, allocates an exact-sized NUL-terminated string using
 * `buf_alloc` and stores it in `*alloc_out`. Otherwise writes into `buf[0..buf_cap-1]`. */
static bmp_err_t bmp_format_impl(
    const bmp_int_t *x,
    int              base,
    char            *buf,
    size_t           buf_cap,
    bmp_alloc_t     *buf_alloc,
    char           **alloc_out,
    size_t          *opt_out_len
) {
    if (!x || base < 2 || base > 36) return BMP_ERR_INVALID_ARG;
    if (!alloc_out && !buf && buf_cap > 0u) return BMP_ERR_INVALID_ARG;

    if (x->size == 0u) {
        if (opt_out_len) *opt_out_len = 1u;
        char *dst = buf;
        if (alloc_out) {
            dst = (char *)bmp_raw_alloc(buf_alloc, 2u);
            if (!dst) return BMP_ERR_OOM;
            *alloc_out = dst;
        } else if (buf_cap < 2u) {
            return BMP_ERR_BUFFER_TOO_SMALL;
        }
        dst[0] = '0';
        dst[1] = '\0';
        return BMP_OK;
    }

    uint32_t k_bits = bmp_pow2_bits(base);
    if (k_bits != 0u) {
        size_t bl = bmp_bit_length(x);
        size_t num_digits = (bl + (size_t)k_bits - 1u) / (size_t)k_bits;
        size_t sign_len   = x->neg ? 1u : 0u;
        size_t total_len  = sign_len + num_digits;
        if (opt_out_len) *opt_out_len = total_len;

        char *dst = buf;
        if (alloc_out) {
            dst = (char *)bmp_raw_alloc(buf_alloc, total_len + 1u);
            if (!dst) return BMP_ERR_OOM;
            *alloc_out = dst;
        } else if (buf_cap < total_len + 1u) {
            return BMP_ERR_BUFFER_TOO_SMALL;
        }

        if (x->neg) dst[0] = '-';
        uint32_t mask = ((uint32_t)1u << k_bits) - 1u;
        for (size_t d = 0; d < num_digits; ++d) {
            size_t bit_pos   = d * (size_t)k_bits;
            size_t limb_i    = bit_pos / 32u;
            uint32_t bit_off = (uint32_t)(bit_pos % 32u);
            uint32_t val     = x->limbs[limb_i] >> bit_off;
            if (bit_off + k_bits > 32u && limb_i + 1u < x->size) {
                val |= (x->limbs[limb_i + 1u] << (32u - bit_off));
            }
            dst[total_len - 1u - d] = bmp_g_digits[val & mask];
        }
        dst[total_len] = '\0';
        return BMP_OK;
    }

    /* General base 2..36: divide by largest base^chunk_digits <= 2^32 - 1
     * (e.g. 10^9 for decimal). Each chunk extracts >= 26 bits. */
    uint32_t ubase = (uint32_t)base;
    size_t chunk_digits = 1u;
    uint64_t r = (uint64_t)ubase;
    while (r * (uint64_t)ubase <= 0xFFFFFFFFULL) {
        r *= (uint64_t)ubase;
        chunk_digits++;
    }
    uint32_t chunk_radix = (uint32_t)r;

    bmp_alloc_t *work_alloc = bmp_resolve_alloc(buf_alloc ? buf_alloc : x->alloc);
    size_t sz = x->size;
    size_t max_chunks = (sz * 32u) / 26u + 4u;

    uint32_t *tmp_limbs = (uint32_t *)bmp_raw_alloc(work_alloc, sz * sizeof(uint32_t));
    if (!tmp_limbs) return BMP_ERR_OOM;
    uint32_t *chunks = (uint32_t *)bmp_raw_alloc(work_alloc, max_chunks * sizeof(uint32_t));
    if (!chunks) {
        bmp_raw_free(work_alloc, tmp_limbs, sz * sizeof(uint32_t));
        return BMP_ERR_OOM;
    }

    memcpy(tmp_limbs, x->limbs, sz * sizeof(uint32_t));
    size_t work_sz = sz;
    size_t num_chunks = 0u;
    while (work_sz > 0u) {
        chunks[num_chunks++] = bmp_limbs_div_u32_inplace(tmp_limbs, &work_sz, chunk_radix);
    }

    uint32_t top = chunks[num_chunks - 1u];
    size_t top_digits = 0u;
    uint32_t t = top;
    do {
        top_digits++;
        t /= ubase;
    } while (t > 0u);

    size_t sign_len  = x->neg ? 1u : 0u;
    size_t total_len = sign_len + top_digits + (num_chunks - 1u) * chunk_digits;
    if (opt_out_len) *opt_out_len = total_len;

    char *dst = buf;
    if (alloc_out) {
        dst = (char *)bmp_raw_alloc(buf_alloc, total_len + 1u);
        if (!dst) {
            bmp_raw_free(work_alloc, chunks, max_chunks * sizeof(uint32_t));
            bmp_raw_free(work_alloc, tmp_limbs, sz * sizeof(uint32_t));
            return BMP_ERR_OOM;
        }
        *alloc_out = dst;
    } else if (buf_cap < total_len + 1u) {
        bmp_raw_free(work_alloc, chunks, max_chunks * sizeof(uint32_t));
        bmp_raw_free(work_alloc, tmp_limbs, sz * sizeof(uint32_t));
        return BMP_ERR_BUFFER_TOO_SMALL;
    }

    size_t pos = total_len;
    dst[pos] = '\0';
    for (size_t ci = 0; ci + 1u < num_chunks; ++ci) {
        uint32_t cv = chunks[ci];
        for (size_t d = 0; d < chunk_digits; ++d) {
            dst[--pos] = bmp_g_digits[cv % ubase];
            cv /= ubase;
        }
    }
    uint32_t cv = top;
    for (size_t d = 0; d < top_digits; ++d) {
        dst[--pos] = bmp_g_digits[cv % ubase];
        cv /= ubase;
    }
    if (x->neg) {
        dst[0] = '-';
    }

    bmp_raw_free(work_alloc, chunks, max_chunks * sizeof(uint32_t));
    bmp_raw_free(work_alloc, tmp_limbs, sz * sizeof(uint32_t));
    return BMP_OK;
}

BMP_API bmp_err_t bmp_to_string(
    const bmp_int_t *x,
    int              base,
    char            *buf,
    size_t           buf_cap,
    size_t          *opt_out_len
) {
    return bmp_format_impl(x, base, buf, buf_cap, x ? x->alloc : NULL, NULL, opt_out_len);
}

BMP_API char *bmp_to_string_alloc(
    const bmp_int_t *x,
    int              base,
    bmp_alloc_t     *alloc,
    size_t          *opt_out_len
) {
    if (!x) return NULL;
    bmp_alloc_t *ra = bmp_resolve_alloc(alloc ? alloc : x->alloc);
    char *out = NULL;
    bmp_err_t err = bmp_format_impl(x, base, NULL, 0u, ra, &out, opt_out_len);
    if (err != BMP_OK) return NULL;
    return out;
}

BMP_API void bmp_string_free(char *str, bmp_alloc_t *alloc) {
    if (!str) return;
    bmp_alloc_t *ra = bmp_resolve_alloc(alloc);
    size_t len = strlen(str);
    bmp_raw_free(ra, str, len + 1u);
}
