/*
 * bdbitset_core.c - Allocator, lifecycle, dynamic sizing, bit mutation, & queries
 */

#include "bdbitset_internal.h"

/* -------------------------------------------------------------------------
 * Default Allocator & Error Strings
 * ------------------------------------------------------------------------- */
static void *bdbitset_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0u) bytes = 1u;
    if (align <= _Alignof(max_align_t)) {
        return malloc(bytes);
    }
    if ((align & (align - 1u)) != 0u) {
        size_t p = _Alignof(max_align_t);
        while (p < align) p <<= 1u;
        align = p;
    }
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) return NULL;
    uintptr_t start   = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    return (void *)aligned;
}

static void bdbitset_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) return;
    if (align <= _Alignof(max_align_t)) {
        free(ptr);
    } else {
        free(((void **)ptr)[-1]);
    }
}

static bdbitset_alloc_t bdbitset_g_default_alloc = {
    bdbitset_default_alloc_fn,
    bdbitset_default_free_fn,
    NULL
};

BDBITSET_API bdbitset_alloc_t *bdbitset_default_alloc(void) {
    return &bdbitset_g_default_alloc;
}

BDBITSET_API const char *bdbitset_err_str(bdbitset_err_t err) {
    switch (err) {
        case BDBITSET_OK:                   return "ok";
        case BDBITSET_ERR_INVALID_ARG:      return "invalid argument";
        case BDBITSET_ERR_OOM:              return "out of memory";
        case BDBITSET_ERR_OUT_OF_RANGE:     return "bit index out of range";
        case BDBITSET_ERR_SIZE_MISMATCH:    return "bitset size mismatch";
        case BDBITSET_ERR_OVERFLOW:         return "bitset value overflows uint64_t";
        case BDBITSET_ERR_BUFFER_TOO_SMALL: return "output buffer too small";
        default:                            return "error";
    }
}

/* -------------------------------------------------------------------------
 * Capacity Management
 * ------------------------------------------------------------------------- */
BDBITSET_INTERNAL bdbitset_err_t bdbitset_ensure_block_cap(bdbitset_t *bs, size_t min_blocks) {
    if (min_blocks <= bs->block_cap) {
        return BDBITSET_OK;
    }
    if (min_blocks > (SIZE_MAX / sizeof(uint64_t))) {
        return BDBITSET_ERR_OOM;
    }
    size_t new_cap = (bs->block_cap == 0u) ? 2u : bs->block_cap;
    while (new_cap < min_blocks) {
        if (new_cap > (SIZE_MAX / (2u * sizeof(uint64_t)))) {
            new_cap = min_blocks;
            break;
        }
        new_cap *= 2u;
    }

    uint64_t *new_buf = (uint64_t *)bdbitset_mem_alloc(bs->alloc, new_cap * sizeof(uint64_t));
    if (!new_buf) {
        return BDBITSET_ERR_OOM;
    }
    if (bs->blocks && bs->num_blocks > 0u) {
        memcpy(new_buf, bs->blocks, bs->num_blocks * sizeof(uint64_t));
    }
    if (bs->blocks) {
        bdbitset_mem_free(bs->alloc, bs->blocks, bs->block_cap * sizeof(uint64_t));
    }
    bs->blocks    = new_buf;
    bs->block_cap = new_cap;
    return BDBITSET_OK;
}

/* =========================================================================
 * 1. Construction, Cloning, & Destruction
 * ========================================================================= */
BDBITSET_API bdbitset_err_t bdbitset_init(
    bdbitset_t       *bs,
    size_t            num_bits,
    bool              initial_value,
    bdbitset_alloc_t *alloc)
{
    if (!bs) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    memset(bs, 0, sizeof(*bs));
    bs->alloc = bdbitset_resolve_alloc(alloc);

    size_t nblocks = bdbitset_calc_blocks(num_bits);
    if (nblocks > 0u) {
        bdbitset_err_t err = bdbitset_ensure_block_cap(bs, nblocks);
        if (err != BDBITSET_OK) {
            memset(bs, 0, sizeof(*bs));
            return err;
        }
        memset(bs->blocks, initial_value ? 0xff : 0x00, nblocks * sizeof(uint64_t));
    }
    bs->num_bits   = num_bits;
    bs->num_blocks = nblocks;
    bdbitset_sanitize(bs);
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_init_from_u64(
    bdbitset_t       *bs,
    size_t            num_bits,
    uint64_t          value,
    bdbitset_alloc_t *alloc)
{
    bdbitset_err_t err = bdbitset_init(bs, num_bits, false, alloc);
    if (err != BDBITSET_OK) {
        return err;
    }
    if (num_bits > 0u) {
        bs->blocks[0] = value;
        bdbitset_sanitize(bs);
    }
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_init_from_string(
    bdbitset_t       *bs,
    const char       *str,
    size_t            str_len,
    char              zero_ch,
    char              one_ch,
    bdbitset_alloc_t *alloc)
{
    if (!bs || (str_len > 0u && !str)) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (zero_ch == '\0' && one_ch == '\0') {
        zero_ch = '0';
        one_ch  = '1';
    } else if (zero_ch == one_ch) {
        return BDBITSET_ERR_INVALID_ARG;
    }

    for (size_t i = 0u; i < str_len; ++i) {
        if (str[i] != zero_ch && str[i] != one_ch) {
            return BDBITSET_ERR_INVALID_ARG;
        }
    }

    bdbitset_err_t err = bdbitset_init(bs, str_len, false, alloc);
    if (err != BDBITSET_OK) {
        return err;
    }

    /* MSB-first: str[0] maps to bit (str_len - 1), str[str_len - 1] maps to bit 0 */
    for (size_t i = 0u; i < str_len; ++i) {
        if (str[i] == one_ch) {
            size_t bit_pos = str_len - 1u - i;
            bs->blocks[bit_pos >> 6u] |= (UINT64_C(1) << (uint32_t)(bit_pos & 63u));
        }
    }
    bdbitset_sanitize(bs);
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_init_from_blocks(
    bdbitset_t       *bs,
    const uint64_t   *blocks,
    size_t            num_blocks,
    size_t            num_bits,
    bdbitset_alloc_t *alloc)
{
    if (!bs || (num_blocks > 0u && !blocks)) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    bdbitset_err_t err = bdbitset_init(bs, num_bits, false, alloc);
    if (err != BDBITSET_OK) {
        return err;
    }
    size_t copy_blocks = (num_blocks < bs->num_blocks) ? num_blocks : bs->num_blocks;
    if (copy_blocks > 0u) {
        memcpy(bs->blocks, blocks, copy_blocks * sizeof(uint64_t));
    }
    bdbitset_sanitize(bs);
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_clone(
    bdbitset_t       *dst,
    const bdbitset_t *src,
    bdbitset_alloc_t *alloc)
{
    if (!dst || !src) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    bdbitset_alloc_t *use_alloc = alloc ? alloc : src->alloc;
    return bdbitset_init_from_blocks(dst, src->blocks, src->num_blocks, src->num_bits, use_alloc);
}

BDBITSET_API void bdbitset_destroy(bdbitset_t *bs) {
    if (!bs) {
        return;
    }
    if (bs->blocks && bs->alloc) {
        bdbitset_mem_free(bs->alloc, bs->blocks, bs->block_cap * sizeof(uint64_t));
    }
    memset(bs, 0, sizeof(*bs));
}

/* =========================================================================
 * 2. Dynamic Sizing & Appending
 * ========================================================================= */
BDBITSET_API bdbitset_err_t bdbitset_reserve(bdbitset_t *bs, size_t bit_capacity) {
    if (!bs || !bs->alloc) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    return bdbitset_ensure_block_cap(bs, bdbitset_calc_blocks(bit_capacity));
}

BDBITSET_API bdbitset_err_t bdbitset_resize(bdbitset_t *bs, size_t num_bits, bool value) {
    if (!bs || !bs->alloc) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    size_t old_bits   = bs->num_bits;
    size_t old_blocks = bs->num_blocks;
    size_t new_blocks = bdbitset_calc_blocks(num_bits);

    if (new_blocks > bs->block_cap) {
        bdbitset_err_t err = bdbitset_ensure_block_cap(bs, new_blocks);
        if (err != BDBITSET_OK) {
            return err;
        }
    }

    if (num_bits > old_bits) {
        if (value) {
            size_t extra = old_bits & 63u;
            if (extra != 0u && old_blocks > 0u) {
                bs->blocks[old_blocks - 1u] |= ~bdbitset_high_mask(extra);
            }
            if (new_blocks > old_blocks) {
                memset(&bs->blocks[old_blocks], 0xff, (new_blocks - old_blocks) * sizeof(uint64_t));
            }
        } else {
            /* Unused high bits of blocks[old_blocks - 1] are already 0 by invariant */
            if (new_blocks > old_blocks) {
                memset(&bs->blocks[old_blocks], 0x00, (new_blocks - old_blocks) * sizeof(uint64_t));
            }
        }
    }

    bs->num_bits   = num_bits;
    bs->num_blocks = new_blocks;
    bdbitset_sanitize(bs);
    return BDBITSET_OK;
}

BDBITSET_API void bdbitset_clear(bdbitset_t *bs) {
    if (!bs) {
        return;
    }
    bs->num_bits   = 0u;
    bs->num_blocks = 0u;
}

BDBITSET_API bdbitset_err_t bdbitset_push_back(bdbitset_t *bs, bool value) {
    if (!bs || !bs->alloc) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (bs->num_bits == SIZE_MAX) {
        return BDBITSET_ERR_OOM;
    }
    size_t pos        = bs->num_bits;
    size_t new_bits   = pos + 1u;
    size_t new_blocks = bdbitset_calc_blocks(new_bits);
    if (new_blocks > bs->block_cap) {
        bdbitset_err_t err = bdbitset_ensure_block_cap(bs, new_blocks);
        if (err != BDBITSET_OK) {
            return err;
        }
    }
    if (new_blocks > bs->num_blocks) {
        bs->blocks[new_blocks - 1u] = 0u;
    }
    if (value) {
        bs->blocks[pos >> 6u] |= (UINT64_C(1) << (uint32_t)(pos & 63u));
    } else {
        bs->blocks[pos >> 6u] &= ~(UINT64_C(1) << (uint32_t)(pos & 63u));
    }
    bs->num_bits   = new_bits;
    bs->num_blocks = new_blocks;
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_pop_back(bdbitset_t *bs) {
    if (!bs) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (bs->num_bits == 0u) {
        return BDBITSET_ERR_OUT_OF_RANGE;
    }
    bs->num_bits--;
    bs->num_blocks = bdbitset_calc_blocks(bs->num_bits);
    bdbitset_sanitize(bs);
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_append_block(bdbitset_t *bs, uint64_t block) {
    if (!bs || !bs->alloc) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (bs->num_bits > SIZE_MAX - 64u) {
        return BDBITSET_ERR_OOM;
    }
    size_t old_bits   = bs->num_bits;
    size_t new_bits   = old_bits + 64u;
    size_t new_blocks = bdbitset_calc_blocks(new_bits);
    bdbitset_err_t err = bdbitset_ensure_block_cap(bs, new_blocks);
    if (err != BDBITSET_OK) {
        return err;
    }

    size_t off = old_bits & 63u;
    size_t idx = old_bits >> 6u;
    if (off == 0u) {
        bs->blocks[idx] = block;
    } else {
        bs->blocks[idx]      |= (block << (uint32_t)off);
        bs->blocks[idx + 1u]  = (block >> (uint32_t)(64u - off));
    }

    bs->num_bits   = new_bits;
    bs->num_blocks = new_blocks;
    bdbitset_sanitize(bs);
    return BDBITSET_OK;
}

/* =========================================================================
 * 3. Single-Bit & Whole-Set Mutation / Queries
 * ========================================================================= */
BDBITSET_API bdbitset_err_t bdbitset_set(bdbitset_t *bs, size_t pos, bool value) {
    if (!bs) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (pos >= bs->num_bits) {
        return BDBITSET_ERR_OUT_OF_RANGE;
    }
    uint64_t mask = UINT64_C(1) << (uint32_t)(pos & 63u);
    if (value) {
        bs->blocks[pos >> 6u] |= mask;
    } else {
        bs->blocks[pos >> 6u] &= ~mask;
    }
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_set_all(bdbitset_t *bs) {
    if (!bs) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (bs->num_blocks > 0u) {
        memset(bs->blocks, 0xff, bs->num_blocks * sizeof(uint64_t));
        bdbitset_sanitize(bs);
    }
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_reset(bdbitset_t *bs, size_t pos) {
    return bdbitset_set(bs, pos, false);
}

BDBITSET_API bdbitset_err_t bdbitset_reset_all(bdbitset_t *bs) {
    if (!bs) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (bs->num_blocks > 0u) {
        memset(bs->blocks, 0x00, bs->num_blocks * sizeof(uint64_t));
    }
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_flip(bdbitset_t *bs, size_t pos) {
    if (!bs) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (pos >= bs->num_bits) {
        return BDBITSET_ERR_OUT_OF_RANGE;
    }
    bs->blocks[pos >> 6u] ^= (UINT64_C(1) << (uint32_t)(pos & 63u));
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_flip_all(bdbitset_t *bs) {
    if (!bs) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    for (size_t i = 0u; i < bs->num_blocks; ++i) {
        bs->blocks[i] = ~bs->blocks[i];
    }
    bdbitset_sanitize(bs);
    return BDBITSET_OK;
}

BDBITSET_API bool bdbitset_test(const bdbitset_t *bs, size_t pos) {
    if (!bs || pos >= bs->num_bits) {
        return false;
    }
    return ((bs->blocks[pos >> 6u] >> (uint32_t)(pos & 63u)) & UINT64_C(1)) != 0u;
}

BDBITSET_API bdbitset_err_t bdbitset_test_set(
    bdbitset_t *bs, size_t pos, bool value, bool *out_prev)
{
    if (!bs) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (pos >= bs->num_bits) {
        return BDBITSET_ERR_OUT_OF_RANGE;
    }
    uint64_t mask = UINT64_C(1) << (uint32_t)(pos & 63u);
    bool prev = (bs->blocks[pos >> 6u] & mask) != 0u;
    if (out_prev) {
        *out_prev = prev;
    }
    if (value) {
        bs->blocks[pos >> 6u] |= mask;
    } else {
        bs->blocks[pos >> 6u] &= ~mask;
    }
    return BDBITSET_OK;
}

BDBITSET_API bool bdbitset_any(const bdbitset_t *bs) {
    if (!bs) {
        return false;
    }
    for (size_t i = 0u; i < bs->num_blocks; ++i) {
        if (bs->blocks[i] != 0u) {
            return true;
        }
    }
    return false;
}

BDBITSET_API bool bdbitset_none(const bdbitset_t *bs) {
    return !bdbitset_any(bs);
}

BDBITSET_API bool bdbitset_all(const bdbitset_t *bs) {
    if (!bs) {
        return false;
    }
    if (bs->num_bits == 0u) {
        return true;
    }
    size_t full_blocks = bs->num_bits >> 6u;
    for (size_t i = 0u; i < full_blocks; ++i) {
        if (bs->blocks[i] != UINT64_MAX) {
            return false;
        }
    }
    size_t extra = bs->num_bits & 63u;
    if (extra != 0u) {
        if (bs->blocks[full_blocks] != bdbitset_high_mask(extra)) {
            return false;
        }
    }
    return true;
}

BDBITSET_API size_t bdbitset_count(const bdbitset_t *bs) {
    if (!bs) {
        return 0u;
    }
    size_t total = 0u;
    for (size_t i = 0u; i < bs->num_blocks; ++i) {
        total += (size_t)bdbitset_popcount64(bs->blocks[i]);
    }
    return total;
}

BDBITSET_API size_t bdbitset_size(const bdbitset_t *bs) {
    return bs ? bs->num_bits : 0u;
}

BDBITSET_API size_t bdbitset_num_blocks(const bdbitset_t *bs) {
    return bs ? bs->num_blocks : 0u;
}

BDBITSET_API bool bdbitset_empty(const bdbitset_t *bs) {
    return !bs || (bs->num_bits == 0u);
}

BDBITSET_API const uint64_t *bdbitset_raw_blocks(const bdbitset_t *bs) {
    return (bs && bs->num_blocks > 0u) ? bs->blocks : NULL;
}
