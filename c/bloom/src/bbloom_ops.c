/*
 * bbloom_ops.c - Set algebra (union/intersect), block-adjusted Swamidass-Baldi
 *                cardinality estimation, metrics, & binary serialization
 */

#include "bbloom_internal.h"

/* =========================================================================
 * 1. Set Algebra & Equality
 * ========================================================================= */
static bool bbloom_compatible(const bbloom_filter_t *a, const bbloom_filter_t *b) {
    return a && b && a->blocks && b->blocks &&
           a->num_blocks > 0u &&
           a->num_blocks == b->num_blocks &&
           a->k_probes == b->k_probes &&
           a->seed == b->seed;
}

BBLOOM_API bbloom_err_t bbloom_merge_union(bbloom_filter_t *dst, const bbloom_filter_t *src) {
    if (!dst || !src) {
        return BBLOOM_ERR_INVALID_ARG;
    }
    if (!bbloom_compatible(dst, src)) {
        return BBLOOM_ERR_INCOMPATIBLE;
    }
    for (size_t b = 0u; b < dst->num_blocks; ++b) {
        for (size_t w = 0u; w < BBLOOM_BLOCK_WORDS; ++w) {
            dst->blocks[b].words[w] |= src->blocks[b].words[w];
        }
    }
    return BBLOOM_OK;
}

BBLOOM_API bbloom_err_t bbloom_intersect(bbloom_filter_t *dst, const bbloom_filter_t *src) {
    if (!dst || !src) {
        return BBLOOM_ERR_INVALID_ARG;
    }
    if (!bbloom_compatible(dst, src)) {
        return BBLOOM_ERR_INCOMPATIBLE;
    }
    for (size_t b = 0u; b < dst->num_blocks; ++b) {
        for (size_t w = 0u; w < BBLOOM_BLOCK_WORDS; ++w) {
            dst->blocks[b].words[w] &= src->blocks[b].words[w];
        }
    }
    return BBLOOM_OK;
}

BBLOOM_API bool bbloom_eq(const bbloom_filter_t *a, const bbloom_filter_t *b) {
    if (!bbloom_compatible(a, b)) {
        return false;
    }
    return memcmp(a->blocks, b->blocks, a->num_blocks * sizeof(bbloom_block_t)) == 0;
}

/* =========================================================================
 * 2. Swamidass-Baldi Block-Adjusted Cardinality Estimation & Metrics
 * ========================================================================= */
BBLOOM_API size_t bbloom_popcount(const bbloom_filter_t *bf) {
    if (!bf || !bf->blocks || bf->num_blocks == 0u) {
        return 0u;
    }
    size_t total = 0u;
    for (size_t b = 0u; b < bf->num_blocks; ++b) {
        const uint64_t *w = bf->blocks[b].words;
        for (size_t i = 0u; i < BBLOOM_BLOCK_WORDS; ++i) {
            total += (size_t)bbloom_popcount64(w[i]);
        }
    }
    return total;
}

BBLOOM_API double bbloom_estimated_count(const bbloom_filter_t *bf) {
    if (!bf || !bf->blocks || bf->num_blocks == 0u || bf->k_probes == 0u) {
        return 0.0;
    }
    /*
     * Block-adjusted Swamidass-Baldi MLE:
     *   Within each 512-bit block b with X_b set bits, each probe independently
     *   touches a bit with probability 1/512, so E[1 - X_b/512] = (511/512)^(k * n_b),
     *   giving n_hat_b = ln(1 - X_b / 512) / (k * ln(511 / 512)).
     *   Summing per-block estimates across all blocks avoids Jensen bias from
     *   Poisson load variance across blocks!
     */
    const double inv_denom = 1.0 / ((double)bf->k_probes * 0.0019550348358525033);
    double total_est = 0.0;

    for (size_t b = 0u; b < bf->num_blocks; ++b) {
        const uint64_t *w = bf->blocks[b].words;
        uint32_t xb = 0u;
        for (size_t i = 0u; i < BBLOOM_BLOCK_WORDS; ++i) {
            xb += bbloom_popcount64(w[i]);
        }
        if (xb == 0u) {
            continue;
        }
        double zero_frac = (xb < BBLOOM_BLOCK_BITS)
            ? (1.0 - ((double)xb / 512.0))
            : (0.5 / 512.0); /* continuity clamp for saturated 512/512 block */
        total_est += (-log(zero_frac)) * inv_denom;
    }
    return total_est;
}

BBLOOM_API double bbloom_fill_ratio(const bbloom_filter_t *bf) {
    size_t bits = bbloom_bit_size(bf);
    if (bits == 0u) {
        return 0.0;
    }
    return (double)bbloom_popcount(bf) / (double)bits;
}

BBLOOM_API size_t bbloom_byte_size(const bbloom_filter_t *bf) {
    return (bf && bf->blocks) ? (bf->num_blocks * BBLOOM_BLOCK_BYTES) : 0u;
}

BBLOOM_API size_t bbloom_bit_size(const bbloom_filter_t *bf) {
    return (bf && bf->blocks) ? (bf->num_blocks * BBLOOM_BLOCK_BITS) : 0u;
}

BBLOOM_API size_t bbloom_num_blocks(const bbloom_filter_t *bf) {
    return (bf && bf->blocks) ? bf->num_blocks : 0u;
}

BBLOOM_API uint32_t bbloom_k_probes(const bbloom_filter_t *bf) {
    return bf ? bf->k_probes : 0u;
}

BBLOOM_API uint64_t bbloom_seed(const bbloom_filter_t *bf) {
    return bf ? bf->seed : 0u;
}

/* =========================================================================
 * 3. Portable Little-Endian Binary Serialization
 * ========================================================================= */
BBLOOM_API size_t bbloom_serialized_size(const bbloom_filter_t *bf) {
    if (!bf || !bf->blocks || bf->num_blocks == 0u) {
        return 0u;
    }
    return BBLOOM_SERIAL_HEADER_BYTES + (bf->num_blocks * BBLOOM_BLOCK_BYTES);
}

BBLOOM_API bbloom_err_t bbloom_serialize(
    const bbloom_filter_t *bf,
    uint8_t               *out_buf,
    size_t                 buf_cap,
    size_t                *out_written)
{
    if (!bf || !bf->blocks || bf->num_blocks == 0u) {
        return BBLOOM_ERR_INVALID_ARG;
    }
    size_t needed = bbloom_serialized_size(bf);
    if (out_written) {
        *out_written = needed;
    }
    if (!out_buf) {
        return out_written ? BBLOOM_OK : BBLOOM_ERR_INVALID_ARG;
    }
    if (buf_cap < needed) {
        return BBLOOM_ERR_BUFFER_TOO_SMALL;
    }

    bbloom_write_le32(out_buf + 0u,  BBLOOM_SERIAL_MAGIC);
    bbloom_write_le32(out_buf + 4u,  BBLOOM_SERIAL_VERSION);
    bbloom_write_le64(out_buf + 8u,  (uint64_t)bf->num_blocks);
    bbloom_write_le32(out_buf + 16u, bf->k_probes);
    bbloom_write_le32(out_buf + 20u, 0u);
    bbloom_write_le64(out_buf + 24u, bf->seed);

    uint8_t *p = out_buf + BBLOOM_SERIAL_HEADER_BYTES;
    for (size_t b = 0u; b < bf->num_blocks; ++b) {
        for (size_t w = 0u; w < BBLOOM_BLOCK_WORDS; ++w) {
            bbloom_write_le64(p, bf->blocks[b].words[w]);
            p += 8u;
        }
    }
    return BBLOOM_OK;
}

BBLOOM_API bbloom_err_t bbloom_deserialize(
    bbloom_filter_t *bf,
    const uint8_t   *buf,
    size_t           buf_len,
    bbloom_alloc_t  *alloc)
{
    if (!bf || !buf) {
        return BBLOOM_ERR_INVALID_ARG;
    }
    if (buf_len < BBLOOM_SERIAL_HEADER_BYTES) {
        return BBLOOM_ERR_CORRUPT_DATA;
    }

    uint32_t magic    = bbloom_read_le32(buf + 0u);
    uint32_t version  = bbloom_read_le32(buf + 4u);
    uint64_t nblk64   = bbloom_read_le64(buf + 8u);
    uint32_t k_probes = bbloom_read_le32(buf + 16u);
    uint32_t flags    = bbloom_read_le32(buf + 20u);
    uint64_t seed     = bbloom_read_le64(buf + 24u);

    if (magic != BBLOOM_SERIAL_MAGIC ||
        version != BBLOOM_SERIAL_VERSION ||
        flags != 0u ||
        nblk64 == 0u ||
        k_probes < BBLOOM_MIN_PROBES ||
        k_probes > BBLOOM_MAX_PROBES)
    {
        return BBLOOM_ERR_CORRUPT_DATA;
    }
    if (nblk64 > (uint64_t)((SIZE_MAX - BBLOOM_SERIAL_HEADER_BYTES) / BBLOOM_BLOCK_BYTES)) {
        return BBLOOM_ERR_CORRUPT_DATA;
    }

    size_t nblocks = (size_t)nblk64;
    size_t needed  = BBLOOM_SERIAL_HEADER_BYTES + (nblocks * BBLOOM_BLOCK_BYTES);
    if (buf_len < needed) {
        return BBLOOM_ERR_CORRUPT_DATA;
    }

    bbloom_err_t err = bbloom_init_blocks(bf, nblocks, k_probes, seed, alloc);
    if (err != BBLOOM_OK) {
        return err;
    }

    const uint8_t *p = buf + BBLOOM_SERIAL_HEADER_BYTES;
    for (size_t b = 0u; b < nblocks; ++b) {
        for (size_t w = 0u; w < BBLOOM_BLOCK_WORDS; ++w) {
            bf->blocks[b].words[w] = bbloom_read_le64(p);
            p += 8u;
        }
    }
    return BBLOOM_OK;
}
