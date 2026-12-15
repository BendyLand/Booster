/*
 * bmp_arith.c - Addition, subtraction, schoolbook & Karatsuba multiplication,
 *               and single-limb + Knuth TAOCP Vol. 2 Sec. 4.3.1 Algorithm D division
 */

#include "bmp_internal.h"

/* -------------------------------------------------------------------------
 * Raw Unsigned Limb Addition & Subtraction
 * ------------------------------------------------------------------------- */
BMP_INTERNAL size_t bmp_limbs_add(
    uint32_t       *out,
    const uint32_t *a,
    size_t          an,
    const uint32_t *b,
    size_t          bn
) {
    if (an < bn) {
        const uint32_t *tp = a; a = b; b = tp;
        size_t tn = an; an = bn; bn = tn;
    }
    uint64_t carry = 0ULL;
    for (size_t i = 0; i < bn; ++i) {
        uint64_t s = (uint64_t)a[i] + (uint64_t)b[i] + carry;
        out[i] = (uint32_t)s;
        carry  = s >> 32;
    }
    for (size_t i = bn; i < an; ++i) {
        uint64_t s = (uint64_t)a[i] + carry;
        out[i] = (uint32_t)s;
        carry  = s >> 32;
    }
    size_t rlen = an;
    if (carry > 0ULL) {
        out[an] = (uint32_t)carry;
        rlen = an + 1u;
    }
    while (rlen > 0 && out[rlen - 1u] == 0u) {
        rlen--;
    }
    return rlen;
}

/* Precondition: unsigned magnitude of (a, an) >= (b, bn) and an >= bn. */
BMP_INTERNAL size_t bmp_limbs_sub(
    uint32_t       *out,
    const uint32_t *a,
    size_t          an,
    const uint32_t *b,
    size_t          bn
) {
    uint64_t borrow = 0ULL;
    for (size_t i = 0; i < bn; ++i) {
        uint64_t av = (uint64_t)a[i];
        uint64_t bv = (uint64_t)b[i] + borrow;
        out[i] = (uint32_t)(av - bv);
        borrow = (av < bv) ? 1ULL : 0ULL;
    }
    for (size_t i = bn; i < an; ++i) {
        uint64_t av = (uint64_t)a[i];
        uint64_t bv = borrow;
        out[i] = (uint32_t)(av - bv);
        borrow = (av < bv) ? 1ULL : 0ULL;
    }
    size_t rlen = an;
    while (rlen > 0 && out[rlen - 1u] == 0u) {
        rlen--;
    }
    return rlen;
}

BMP_INTERNAL uint32_t bmp_limbs_div_u32_inplace(uint32_t *limbs, size_t *io_size, uint32_t div) {
    uint64_t rem = 0ULL;
    size_t i = *io_size;
    while (i-- > 0) {
        uint64_t cur = (rem << 32) | (uint64_t)limbs[i];
        limbs[i] = (uint32_t)(cur / (uint64_t)div);
        rem      = cur % (uint64_t)div;
    }
    while (*io_size > 0 && limbs[*io_size - 1u] == 0u) {
        (*io_size)--;
    }
    return (uint32_t)rem;
}

/* -------------------------------------------------------------------------
 * Signed Addition, Subtraction, Negation, & Absolute Value
 * ------------------------------------------------------------------------- */
static bmp_err_t bmp_add_signed(
    bmp_int_t       *dst,
    const bmp_int_t *a,
    bool             a_neg,
    const bmp_int_t *b,
    bool             b_neg
) {
    size_t an = a->size;
    size_t bn = b->size;
    if (an == 0u && bn == 0u) {
        dst->size = 0u;
        dst->neg  = false;
        return BMP_OK;
    }
    if (an == 0u) {
        bool res_neg = b_neg;
        bmp_err_t err = bmp_copy(dst, b);
        if (err != BMP_OK) return err;
        dst->neg = (dst->size > 0u) ? res_neg : false;
        return BMP_OK;
    }
    if (bn == 0u) {
        bool res_neg = a_neg;
        bmp_err_t err = bmp_copy(dst, a);
        if (err != BMP_OK) return err;
        dst->neg = (dst->size > 0u) ? res_neg : false;
        return BMP_OK;
    }

    if (a_neg == b_neg) {
        size_t max_n = (an > bn) ? an : bn;
        if (max_n == SIZE_MAX) return BMP_ERR_OOM;
        bmp_err_t err = bmp_reserve_limbs(dst, max_n + 1u);
        if (err != BMP_OK) return err;
        dst->size = bmp_limbs_add(dst->limbs, a->limbs, an, b->limbs, bn);
        dst->neg  = (dst->size > 0u) ? a_neg : false;
        bmp_normalize(dst);
        return BMP_OK;
    }

    int cmp = bmp_limbs_cmp(a->limbs, an, b->limbs, bn);
    if (cmp == 0) {
        dst->size = 0u;
        dst->neg  = false;
        return BMP_OK;
    }
    if (cmp > 0) {
        bmp_err_t err = bmp_reserve_limbs(dst, an);
        if (err != BMP_OK) return err;
        dst->size = bmp_limbs_sub(dst->limbs, a->limbs, an, b->limbs, bn);
        dst->neg  = (dst->size > 0u) ? a_neg : false;
    } else {
        bmp_err_t err = bmp_reserve_limbs(dst, bn);
        if (err != BMP_OK) return err;
        dst->size = bmp_limbs_sub(dst->limbs, b->limbs, bn, a->limbs, an);
        dst->neg  = (dst->size > 0u) ? b_neg : false;
    }
    bmp_normalize(dst);
    return BMP_OK;
}

BMP_API bmp_err_t bmp_add(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b) {
    if (!dst || !a || !b) return BMP_ERR_INVALID_ARG;
    dst->alloc = bmp_resolve_alloc(dst->alloc);
    bool a_neg = (a->size > 0u) && a->neg;
    bool b_neg = (b->size > 0u) && b->neg;
    return bmp_add_signed(dst, a, a_neg, b, b_neg);
}

BMP_API bmp_err_t bmp_sub(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b) {
    if (!dst || !a || !b) return BMP_ERR_INVALID_ARG;
    dst->alloc = bmp_resolve_alloc(dst->alloc);
    bool a_neg = (a->size > 0u) && a->neg;
    bool b_neg = (b->size > 0u) ? (!b->neg) : false;
    return bmp_add_signed(dst, a, a_neg, b, b_neg);
}

BMP_API bmp_err_t bmp_neg(bmp_int_t *dst, const bmp_int_t *a) {
    if (!dst || !a) return BMP_ERR_INVALID_ARG;
    bool was_neg = a->neg;
    bmp_err_t err = bmp_copy(dst, a);
    if (err != BMP_OK) return err;
    dst->neg = (dst->size > 0u) ? (!was_neg) : false;
    return BMP_OK;
}

BMP_API bmp_err_t bmp_abs(bmp_int_t *dst, const bmp_int_t *a) {
    if (!dst || !a) return BMP_ERR_INVALID_ARG;
    bmp_err_t err = bmp_copy(dst, a);
    if (err != BMP_OK) return err;
    dst->neg = false;
    return BMP_OK;
}

/* -------------------------------------------------------------------------
 * Multiplication: Schoolbook O(n * m) + Karatsuba O(n^1.585)
 * ------------------------------------------------------------------------- */
static void bmp_mul_schoolbook(
    uint32_t       *out,
    const uint32_t *a,
    size_t          an,
    const uint32_t *b,
    size_t          bn
) {
    memset(out, 0, (an + bn) * sizeof(uint32_t));
    for (size_t i = 0; i < an; ++i) {
        uint64_t ai = (uint64_t)a[i];
        if (ai == 0ULL) continue;
        uint64_t carry = 0ULL;
        for (size_t j = 0; j < bn; ++j) {
            uint64_t prod = ai * (uint64_t)b[j] + (uint64_t)out[i + j] + carry;
            out[i + j] = (uint32_t)prod;
            carry      = prod >> 32;
        }
        out[i + bn] = (uint32_t)carry;
    }
}

static size_t bmp_karatsuba_scratch_needed(size_t max_n) {
    /* Each recursion level k uses <= 2 * n_k + 8 limbs and halves n_k (+2).
     * 6 * max_n + 512 strictly bounds the geometric sum for all limb sizes. */
    if (max_n > (SIZE_MAX - 512u) / 6u) return 0u;
    return 6u * max_n + 512u;
}

/* Writes exact product into `out[0 .. an + bn - 1]` (zero-padded to an + bn). */
static void bmp_karatsuba_rec(
    uint32_t       *out,
    const uint32_t *a,
    size_t          an,
    const uint32_t *b,
    size_t          bn,
    uint32_t       *scratch,
    size_t          scratch_cap
) {
    size_t total_out = an + bn;
    while (an > 0u && a[an - 1u] == 0u) an--;
    while (bn > 0u && b[bn - 1u] == 0u) bn--;

    if (an == 0u || bn == 0u) {
        memset(out, 0, total_out * sizeof(uint32_t));
        return;
    }

    size_t active_out = an + bn;
    if (active_out < total_out) {
        memset(out + active_out, 0, (total_out - active_out) * sizeof(uint32_t));
    }

    if (an < bn) {
        const uint32_t *tp = a; a = b; b = tp;
        size_t tn = an; an = bn; bn = tn;
    }

    if (bn < BMP_KARATSUBA_THRESHOLD) {
        bmp_mul_schoolbook(out, a, an, b, bn);
        return;
    }

    size_t m = an / 2u;
    size_t a1_len = an - m;

    /* Unbalanced case: b fits wholly within the lower split width m. */
    if (bn <= m) {
        size_t p1_len = a1_len + bn;
        if (scratch_cap < p1_len) {
            bmp_mul_schoolbook(out, a, an, b, bn);
            return;
        }
        bmp_karatsuba_rec(out, a, m, b, bn, scratch, scratch_cap);
        memset(out + m + bn, 0, (an - m) * sizeof(uint32_t));

        uint32_t *p1 = scratch;
        bmp_karatsuba_rec(p1, a + m, a1_len, b, bn, scratch + p1_len, scratch_cap - p1_len);

        uint64_t carry = 0ULL;
        for (size_t i = 0; i < p1_len; ++i) {
            uint64_t s = (uint64_t)out[m + i] + (uint64_t)p1[i] + carry;
            out[m + i] = (uint32_t)s;
            carry      = s >> 32;
        }
        return;
    }

    /* Balanced Karatsuba:
     *   a = a0 + a1 * B^m,  b = b0 + b1 * B^m
     *   z0 = a0 * b0,  z2 = a1 * b1,  z1 = (a0 + a1) * (b0 + b1) - z0 - z2
     *   a * b = z0 + z1 * B^m + z2 * B^(2m) */
    size_t b1_len = bn - m;
    size_t sa_cap = a1_len + 1u;
    size_t sb_cap = ((m > b1_len) ? m : b1_len) + 1u;
    size_t z1_cap = sa_cap + sb_cap;
    size_t local_need = sa_cap + sb_cap + z1_cap;

    if (scratch_cap < local_need) {
        bmp_mul_schoolbook(out, a, an, b, bn);
        return;
    }

    uint32_t *sa = scratch;
    uint32_t *sb = sa + sa_cap;
    uint32_t *z1 = sb + sb_cap;
    uint32_t *next_scratch = z1 + z1_cap;
    size_t    next_cap     = scratch_cap - local_need;

    /* Compute z0 into out[0 .. 2m - 1] and z2 into out[2m .. an + bn - 1] */
    bmp_karatsuba_rec(out, a, m, b, m, next_scratch, next_cap);
    bmp_karatsuba_rec(out + 2u * m, a + m, a1_len, b + m, b1_len, next_scratch, next_cap);

    size_t sa_len = bmp_limbs_add(sa, a, m, a + m, a1_len);
    size_t sb_len = bmp_limbs_add(sb, b, m, b + m, b1_len);
    size_t z1_len = 0u;
    if (sa_len > 0u && sb_len > 0u) {
        z1_len = sa_len + sb_len;
        bmp_karatsuba_rec(z1, sa, sa_len, sb, sb_len, next_scratch, next_cap);
        while (z1_len > 0u && z1[z1_len - 1u] == 0u) z1_len--;
    }

    /* Normalize z0 and z2 slice lengths before subtracting from z1 */
    size_t z0_len = 2u * m;
    while (z0_len > 0u && out[z0_len - 1u] == 0u) z0_len--;
    if (z0_len > 0u) {
        z1_len = bmp_limbs_sub(z1, z1, z1_len, out, z0_len);
    }

    const uint32_t *z2 = out + 2u * m;
    size_t z2_len = a1_len + b1_len;
    while (z2_len > 0u && z2[z2_len - 1u] == 0u) z2_len--;
    if (z2_len > 0u) {
        z1_len = bmp_limbs_sub(z1, z1, z1_len, z2, z2_len);
    }

    /* Accumulate z1 * B^m into out[m .. an + bn - 1] */
    uint64_t carry = 0ULL;
    for (size_t i = 0; i < z1_len; ++i) {
        uint64_t s = (uint64_t)out[m + i] + (uint64_t)z1[i] + carry;
        out[m + i] = (uint32_t)s;
        carry      = s >> 32;
    }
    for (size_t i = m + z1_len; carry > 0ULL && i < active_out; ++i) {
        uint64_t s = (uint64_t)out[i] + carry;
        out[i] = (uint32_t)s;
        carry  = s >> 32;
    }
}

BMP_API bmp_err_t bmp_mul(bmp_int_t *dst, const bmp_int_t *a, const bmp_int_t *b) {
    if (!dst || !a || !b) return BMP_ERR_INVALID_ARG;
    dst->alloc = bmp_resolve_alloc(dst->alloc);

    if (a->size == 0u || b->size == 0u) {
        dst->size = 0u;
        dst->neg  = false;
        return BMP_OK;
    }

    size_t an = a->size;
    size_t bn = b->size;
    if (an > SIZE_MAX - bn) return BMP_ERR_OOM;
    size_t out_cap = an + bn;
    bool res_neg = (a->neg != b->neg);

    bmp_int_t prod;
    bmp_init(&prod, dst->alloc);
    bmp_err_t err = bmp_reserve_limbs(&prod, out_cap);
    if (err != BMP_OK) return err;

    size_t min_n = (an < bn) ? an : bn;
    size_t max_n = (an > bn) ? an : bn;

    if (min_n < BMP_KARATSUBA_THRESHOLD) {
        if (an >= bn) {
            bmp_mul_schoolbook(prod.limbs, a->limbs, an, b->limbs, bn);
        } else {
            bmp_mul_schoolbook(prod.limbs, b->limbs, bn, a->limbs, an);
        }
    } else {
        size_t scratch_limbs = bmp_karatsuba_scratch_needed(max_n);
        if (scratch_limbs == 0u || scratch_limbs > SIZE_MAX / sizeof(uint32_t)) {
            bmp_destroy(&prod);
            return BMP_ERR_OOM;
        }
        uint32_t *scratch = (uint32_t *)bmp_raw_alloc(dst->alloc, scratch_limbs * sizeof(uint32_t));
        if (!scratch) {
            bmp_destroy(&prod);
            return BMP_ERR_OOM;
        }
        bmp_karatsuba_rec(prod.limbs, a->limbs, an, b->limbs, bn, scratch, scratch_limbs);
        bmp_raw_free(dst->alloc, scratch, scratch_limbs * sizeof(uint32_t));
    }

    prod.size = out_cap;
    prod.neg  = res_neg;
    bmp_normalize(&prod);
    return bmp_replace_with_temp(dst, &prod);
}

/* -------------------------------------------------------------------------
 * Division & Remainder: Single-Limb Fast Path + Knuth Algorithm D (TAOCP 4.3.1)
 * ------------------------------------------------------------------------- */
static bmp_err_t bmp_knuth_div_limbs(
    uint32_t       *q_out,
    uint32_t       *r_out,
    const uint32_t *u,
    size_t          m,
    const uint32_t *v,
    size_t          n,
    bmp_alloc_t    *alloc
) {
    /* Preconditions: m >= n >= 2, v[n - 1] != 0.
     * Allocate normalized dividend un[0 .. m] (m + 1 limbs) and divisor vn[0 .. n - 1]. */
    if (m > SIZE_MAX - n - 2u || (m + n + 1u) > SIZE_MAX / sizeof(uint32_t)) {
        return BMP_ERR_OOM;
    }
    size_t work_limbs = (m + 1u) + n;
    uint32_t *work = (uint32_t *)bmp_raw_alloc(alloc, work_limbs * sizeof(uint32_t));
    if (!work) return BMP_ERR_OOM;

    uint32_t *un = work;
    uint32_t *vn = work + (m + 1u);

    /* D1. Normalize so MSB of vn[n - 1] is 1 (vn[n - 1] >= 2^31). */
    uint32_t s = bmp_clz32(v[n - 1u]);
    if (s == 0u) {
        memcpy(vn, v, n * sizeof(uint32_t));
        memcpy(un, u, m * sizeof(uint32_t));
        un[m] = 0u;
    } else {
        uint32_t carry = 0u;
        for (size_t i = 0; i < n; ++i) {
            vn[i] = (v[i] << s) | carry;
            carry = v[i] >> (32u - s);
        }
        carry = 0u;
        for (size_t i = 0; i < m; ++i) {
            un[i] = (u[i] << s) | carry;
            carry = u[i] >> (32u - s);
        }
        un[m] = carry;
    }

    uint64_t vn1 = (uint64_t)vn[n - 1u];
    uint64_t vn2 = (uint64_t)vn[n - 2u];

    /* D2. Loop j from m - n down to 0 */
    size_t jj = m - n + 1u;
    while (jj-- > 0u) {
        size_t j = jj;

        /* D3. Compute trial quotient digit qhat and remainder rhat */
        uint64_t num_hi = ((uint64_t)un[j + n] << 32) | (uint64_t)un[j + n - 1u];
        uint64_t qhat   = num_hi / vn1;
        uint64_t rhat   = num_hi % vn1;

        while (qhat >= BMP_LIMB_BASE ||
               qhat * vn2 > ((rhat << 32) | (uint64_t)un[j + n - 2u])) {
            qhat--;
            rhat += vn1;
            if (rhat >= BMP_LIMB_BASE) break;
        }

        /* D4. Multiply and subtract qhat * vn[0 .. n - 1] from un[j .. j + n].
         * Inductive invariant: k_carry <= qhat <= 2^32 - 1 at every step i. */
        uint64_t k_carry = 0ULL;
        for (size_t i = 0; i < n; ++i) {
            uint64_t p     = qhat * (uint64_t)vn[i] + k_carry;
            k_carry        = p >> 32;
            uint32_t p_lo  = (uint32_t)p;
            uint32_t u_cur = un[j + i];
            un[j + i]      = u_cur - p_lo;
            if (u_cur < p_lo) {
                k_carry++;
            }
        }
        bool borrow = ((uint64_t)un[j + n] < k_carry);
        un[j + n]   = (uint32_t)((uint64_t)un[j + n] - k_carry);

        /* D5 & D6. Test remainder; if negative (borrow), decrement qhat & add back vn */
        if (borrow) {
            qhat--;
            uint64_t add_carry = 0ULL;
            for (size_t i = 0; i < n; ++i) {
                uint64_t sum = (uint64_t)un[j + i] + (uint64_t)vn[i] + add_carry;
                un[j + i]    = (uint32_t)sum;
                add_carry    = sum >> 32;
            }
            un[j + n] = (uint32_t)((uint64_t)un[j + n] + add_carry);
        }

        if (q_out) {
            q_out[j] = (uint32_t)qhat;
        }
    }

    /* D8. Unnormalize remainder into r_out[0 .. n - 1] */
    if (r_out) {
        if (s == 0u) {
            memcpy(r_out, un, n * sizeof(uint32_t));
        } else {
            for (size_t i = 0; i < n - 1u; ++i) {
                r_out[i] = (un[i] >> s) | (un[i + 1u] << (32u - s));
            }
            r_out[n - 1u] = un[n - 1u] >> s;
        }
    }

    bmp_raw_free(alloc, work, work_limbs * sizeof(uint32_t));
    return BMP_OK;
}

BMP_API bmp_err_t bmp_divmod(
    bmp_int_t       *q,
    bmp_int_t       *r,
    const bmp_int_t *num,
    const bmp_int_t *den
) {
    if (!num || !den || (!q && !r)) return BMP_ERR_INVALID_ARG;
    if (q && q == r) return BMP_ERR_INVALID_ARG;
    if (den->size == 0u) return BMP_ERR_DIV_BY_ZERO;

    bmp_alloc_t *q_alloc = q ? bmp_resolve_alloc(q->alloc) : NULL;
    bmp_alloc_t *r_alloc = r ? bmp_resolve_alloc(r->alloc) : NULL;
    bmp_alloc_t *scratch_alloc = q_alloc ? q_alloc : r_alloc;
    if (q) q->alloc = q_alloc;
    if (r) r->alloc = r_alloc;

    /* Fast cases: num == 0 or |num| < |den| */
    if (num->size == 0u) {
        if (q) { q->size = 0u; q->neg = false; }
        if (r) { r->size = 0u; r->neg = false; }
        return BMP_OK;
    }

    int mag_cmp = bmp_cmp_abs(num, den);
    if (mag_cmp < 0) {
        if (r) {
            /* Copy num into r BEFORE zeroing q in case q aliases num! */
            bmp_err_t err = bmp_copy(r, num);
            if (err != BMP_OK) return err;
        }
        if (q) {
            q->size = 0u;
            q->neg  = false;
        }
        return BMP_OK;
    }

    bool q_neg = (num->neg != den->neg);
    bool r_neg = num->neg;

    if (mag_cmp == 0) {
        if (q) {
            bmp_err_t err = bmp_set_i64(q, q_neg ? -1 : 1);
            if (err != BMP_OK) return err;
        }
        if (r) {
            r->size = 0u;
            r->neg  = false;
        }
        return BMP_OK;
    }

    size_t m = num->size;
    size_t n = den->size;

    bmp_int_t q_tmp;
    bmp_int_t r_tmp;
    bmp_init(&q_tmp, q_alloc ? q_alloc : scratch_alloc);
    bmp_init(&r_tmp, r_alloc ? r_alloc : scratch_alloc);

    /* Single-limb divisor fast path: O(m) 64-by-32 division */
    if (n == 1u) {
        uint32_t d0 = den->limbs[0];
        bmp_err_t err = bmp_reserve_limbs(&q_tmp, m);
        if (err != BMP_OK) return err;
        memcpy(q_tmp.limbs, num->limbs, m * sizeof(uint32_t));
        q_tmp.size = m;
        uint32_t rem0 = bmp_limbs_div_u32_inplace(q_tmp.limbs, &q_tmp.size, d0);
        q_tmp.neg = (q_tmp.size > 0u) ? q_neg : false;
        bmp_normalize(&q_tmp);

        if (r) {
            err = bmp_set_u64(&r_tmp, (uint64_t)rem0);
            if (err != BMP_OK) {
                bmp_destroy(&q_tmp);
                bmp_destroy(&r_tmp);
                return err;
            }
            r_tmp.neg = (r_tmp.size > 0u) ? r_neg : false;
            bmp_normalize(&r_tmp);
        }
    } else {
        /* Multi-limb divisor: Knuth Algorithm D */
        size_t q_cap = m - n + 1u;
        if (q) {
            bmp_err_t err = bmp_reserve_limbs(&q_tmp, q_cap);
            if (err != BMP_OK) return err;
        }
        if (r) {
            bmp_err_t err = bmp_reserve_limbs(&r_tmp, n);
            if (err != BMP_OK) {
                bmp_destroy(&q_tmp);
                return err;
            }
        }

        bmp_err_t err = bmp_knuth_div_limbs(
            q ? q_tmp.limbs : NULL,
            r ? r_tmp.limbs : NULL,
            num->limbs, m,
            den->limbs, n,
            scratch_alloc
        );
        if (err != BMP_OK) {
            bmp_destroy(&q_tmp);
            bmp_destroy(&r_tmp);
            return err;
        }

        if (q) {
            q_tmp.size = q_cap;
            q_tmp.neg  = q_neg;
            bmp_normalize(&q_tmp);
        }
        if (r) {
            r_tmp.size = n;
            r_tmp.neg  = r_neg;
            bmp_normalize(&r_tmp);
        }
    }

    if (q) {
        bmp_err_t err = bmp_replace_with_temp(q, &q_tmp);
        if (err != BMP_OK) {
            bmp_destroy(&r_tmp);
            return err;
        }
    } else {
        bmp_destroy(&q_tmp);
    }

    if (r) {
        bmp_err_t err = bmp_replace_with_temp(r, &r_tmp);
        if (err != BMP_OK) return err;
    } else {
        bmp_destroy(&r_tmp);
    }
    return BMP_OK;
}

BMP_API bmp_err_t bmp_div(bmp_int_t *q, const bmp_int_t *num, const bmp_int_t *den) {
    if (!q) return BMP_ERR_INVALID_ARG;
    return bmp_divmod(q, NULL, num, den);
}

BMP_API bmp_err_t bmp_mod(bmp_int_t *r, const bmp_int_t *num, const bmp_int_t *den) {
    if (!r) return BMP_ERR_INVALID_ARG;
    return bmp_divmod(NULL, r, num, den);
}
