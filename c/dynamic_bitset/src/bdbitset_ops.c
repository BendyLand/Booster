/*
 * bdbitset_ops.c - Bitwise operators, cross-word shifts, set relations,
 *                  lexicographical MSB comparison, conversions, & ctz search
 */

#include "bdbitset_internal.h"

/* =========================================================================
 * 1. Bitwise In-Place Assignment Operators
 * ========================================================================= */
BDBITSET_API bdbitset_err_t bdbitset_and_assign(bdbitset_t *a, const bdbitset_t *b) {
    if (!a || !b) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (a->num_bits != b->num_bits) {
        return BDBITSET_ERR_SIZE_MISMATCH;
    }
    for (size_t i = 0u; i < a->num_blocks; ++i) {
        a->blocks[i] &= b->blocks[i];
    }
    bdbitset_sanitize(a);
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_or_assign(bdbitset_t *a, const bdbitset_t *b) {
    if (!a || !b) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (a->num_bits != b->num_bits) {
        return BDBITSET_ERR_SIZE_MISMATCH;
    }
    for (size_t i = 0u; i < a->num_blocks; ++i) {
        a->blocks[i] |= b->blocks[i];
    }
    bdbitset_sanitize(a);
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_xor_assign(bdbitset_t *a, const bdbitset_t *b) {
    if (!a || !b) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (a->num_bits != b->num_bits) {
        return BDBITSET_ERR_SIZE_MISMATCH;
    }
    for (size_t i = 0u; i < a->num_blocks; ++i) {
        a->blocks[i] ^= b->blocks[i];
    }
    bdbitset_sanitize(a);
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_sub_assign(bdbitset_t *a, const bdbitset_t *b) {
    if (!a || !b) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (a->num_bits != b->num_bits) {
        return BDBITSET_ERR_SIZE_MISMATCH;
    }
    for (size_t i = 0u; i < a->num_blocks; ++i) {
        a->blocks[i] &= ~b->blocks[i];
    }
    bdbitset_sanitize(a);
    return BDBITSET_OK;
}

/* =========================================================================
 * 2. Arbitrary Cross-Block Left & Right Bit Shifts
 * ========================================================================= */
BDBITSET_API bdbitset_err_t bdbitset_shift_left_assign(bdbitset_t *bs, size_t shift) {
    if (!bs) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (bs->num_bits == 0u || shift == 0u) {
        return BDBITSET_OK;
    }
    if (shift >= bs->num_bits) {
        memset(bs->blocks, 0x00, bs->num_blocks * sizeof(uint64_t));
        return BDBITSET_OK;
    }

    size_t   wshift = shift >> 6u;
    uint32_t bshift = (uint32_t)(shift & 63u);

    if (bshift == 0u) {
        for (size_t ii = bs->num_blocks; ii > wshift; --ii) {
            size_t i = ii - 1u;
            bs->blocks[i] = bs->blocks[i - wshift];
        }
    } else {
        uint32_t rshift = 64u - bshift;
        for (size_t ii = bs->num_blocks; ii > wshift + 1u; --ii) {
            size_t i = ii - 1u;
            bs->blocks[i] = (bs->blocks[i - wshift] << bshift) |
                            (bs->blocks[i - wshift - 1u] >> rshift);
        }
        bs->blocks[wshift] = bs->blocks[0] << bshift;
    }

    if (wshift > 0u) {
        memset(bs->blocks, 0x00, wshift * sizeof(uint64_t));
    }
    bdbitset_sanitize(bs);
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_shift_right_assign(bdbitset_t *bs, size_t shift) {
    if (!bs) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (bs->num_bits == 0u || shift == 0u) {
        return BDBITSET_OK;
    }
    if (shift >= bs->num_bits) {
        memset(bs->blocks, 0x00, bs->num_blocks * sizeof(uint64_t));
        return BDBITSET_OK;
    }

    size_t   wshift = shift >> 6u;
    uint32_t bshift = (uint32_t)(shift & 63u);
    size_t   limit  = bs->num_blocks - wshift;

    if (bshift == 0u) {
        for (size_t i = 0u; i < limit; ++i) {
            bs->blocks[i] = bs->blocks[i + wshift];
        }
    } else {
        uint32_t lshift = 64u - bshift;
        for (size_t i = 0u; i + 1u < limit; ++i) {
            bs->blocks[i] = (bs->blocks[i + wshift] >> bshift) |
                            (bs->blocks[i + wshift + 1u] << lshift);
        }
        bs->blocks[limit - 1u] = bs->blocks[bs->num_blocks - 1u] >> bshift;
    }

    if (wshift > 0u) {
        memset(&bs->blocks[limit], 0x00, wshift * sizeof(uint64_t));
    }
    bdbitset_sanitize(bs);
    return BDBITSET_OK;
}

/* =========================================================================
 * 3. Set Relations & Lexicographical MSB Comparison (`boost::dynamic_bitset`)
 * ========================================================================= */
BDBITSET_API bool bdbitset_is_subset_of(const bdbitset_t *a, const bdbitset_t *b) {
    if (!a || !b || a->num_bits != b->num_bits) {
        return false;
    }
    for (size_t i = 0u; i < a->num_blocks; ++i) {
        if ((a->blocks[i] & ~b->blocks[i]) != 0u) {
            return false;
        }
    }
    return true;
}

BDBITSET_API bool bdbitset_is_proper_subset_of(const bdbitset_t *a, const bdbitset_t *b) {
    if (!a || !b || a->num_bits != b->num_bits) {
        return false;
    }
    bool differs = false;
    for (size_t i = 0u; i < a->num_blocks; ++i) {
        if ((a->blocks[i] & ~b->blocks[i]) != 0u) {
            return false;
        }
        if (a->blocks[i] != b->blocks[i]) {
            differs = true;
        }
    }
    return differs;
}

BDBITSET_API bool bdbitset_intersects(const bdbitset_t *a, const bdbitset_t *b) {
    if (!a || !b || a->num_bits != b->num_bits) {
        return false;
    }
    for (size_t i = 0u; i < a->num_blocks; ++i) {
        if ((a->blocks[i] & b->blocks[i]) != 0u) {
            return true;
        }
    }
    return false;
}

BDBITSET_API bool bdbitset_eq(const bdbitset_t *a, const bdbitset_t *b) {
    if (!a || !b || a->num_bits != b->num_bits) {
        return false;
    }
    for (size_t i = 0u; i < a->num_blocks; ++i) {
        if (a->blocks[i] != b->blocks[i]) {
            return false;
        }
    }
    return true;
}

BDBITSET_API int bdbitset_cmp(const bdbitset_t *a, const bdbitset_t *b) {
    if (a == b) {
        return 0;
    }
    if (!a) return -1;
    if (!b) return 1;

    size_t asz = a->num_bits;
    size_t bsz = b->num_bits;
    if (asz == 0u && bsz == 0u) return 0;
    if (asz == 0u) return -1;
    if (bsz == 0u) return 1;

    if (asz == bsz) {
        for (size_t ii = a->num_blocks; ii > 0u; --ii) {
            size_t i = ii - 1u;
            if (a->blocks[i] < b->blocks[i]) return -1;
            if (a->blocks[i] > b->blocks[i]) return 1;
        }
        return 0;
    }

    /* Different sizes: lexicographical from MSB matching boost::dynamic_bitset::operator< */
    size_t min_sz = (asz < bsz) ? asz : bsz;
    for (size_t k = 0u; k < min_sz; ++k) {
        bool abit = bdbitset_test(a, asz - 1u - k);
        bool bbit = bdbitset_test(b, bsz - 1u - k);
        if (abit != bbit) {
            return abit ? 1 : -1;
        }
    }
    return (asz < bsz) ? -1 : 1;
}

/* =========================================================================
 * 4. Conversions (`to_u64`, `to_string`) & Fast `ctz` Search (`find_first`/`find_next`)
 * ========================================================================= */
BDBITSET_API bdbitset_err_t bdbitset_to_u64(const bdbitset_t *bs, uint64_t *out_value) {
    if (!bs || !out_value) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    for (size_t i = 1u; i < bs->num_blocks; ++i) {
        if (bs->blocks[i] != 0u) {
            return BDBITSET_ERR_OVERFLOW;
        }
    }
    *out_value = (bs->num_blocks > 0u) ? bs->blocks[0] : 0u;
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_to_string(
    const bdbitset_t *bs,
    char             *buf,
    size_t            buf_cap,
    char              zero_ch,
    char              one_ch,
    size_t           *out_len)
{
    if (!bs) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (zero_ch == '\0' && one_ch == '\0') {
        zero_ch = '0';
        one_ch  = '1';
    } else if (zero_ch == one_ch) {
        return BDBITSET_ERR_INVALID_ARG;
    }

    if (out_len) {
        *out_len = bs->num_bits;
    }
    if (!buf) {
        return out_len ? BDBITSET_OK : BDBITSET_ERR_INVALID_ARG;
    }
    if (buf_cap < bs->num_bits + 1u) {
        return BDBITSET_ERR_BUFFER_TOO_SMALL;
    }

    for (size_t i = 0u; i < bs->num_bits; ++i) {
        size_t bit_pos = bs->num_bits - 1u - i;
        bool   is_set  = ((bs->blocks[bit_pos >> 6u] >> (uint32_t)(bit_pos & 63u)) & UINT64_C(1)) != 0u;
        buf[i] = is_set ? one_ch : zero_ch;
    }
    buf[bs->num_bits] = '\0';
    return BDBITSET_OK;
}

BDBITSET_API size_t bdbitset_find_first(const bdbitset_t *bs) {
    if (!bs || bs->num_bits == 0u) {
        return BDBITSET_NPOS;
    }
    for (size_t i = 0u; i < bs->num_blocks; ++i) {
        uint64_t w = bs->blocks[i];
        if (w != 0u) {
            return (i << 6u) + (size_t)bdbitset_ctz64(w);
        }
    }
    return BDBITSET_NPOS;
}

BDBITSET_API size_t bdbitset_find_next(const bdbitset_t *bs, size_t prev_pos) {
    if (!bs || bs->num_bits == 0u || prev_pos == BDBITSET_NPOS) {
        return BDBITSET_NPOS;
    }
    size_t pos = prev_pos + 1u;
    if (pos >= bs->num_bits) {
        return BDBITSET_NPOS;
    }

    size_t   blk = pos >> 6u;
    uint32_t bit = (uint32_t)(pos & 63u);
    uint64_t w   = bs->blocks[blk] & (~UINT64_C(0) << bit);
    if (w != 0u) {
        return (blk << 6u) + (size_t)bdbitset_ctz64(w);
    }

    for (size_t i = blk + 1u; i < bs->num_blocks; ++i) {
        w = bs->blocks[i];
        if (w != 0u) {
            return (i << 6u) + (size_t)bdbitset_ctz64(w);
        }
    }
    return BDBITSET_NPOS;
}
