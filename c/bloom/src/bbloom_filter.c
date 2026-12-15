/*
 * bbloom_filter.c - 64-byte aligned allocator, Poisson blocked-Bloom optimal
 *                   sizing, lifecycle, single & bulk batch insert / lookup
 */

#include "bbloom_internal.h"

/* -------------------------------------------------------------------------
 * Default 64-Byte-Capable Allocator & Error Strings
 * ------------------------------------------------------------------------- */
static void *bbloom_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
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

static void bbloom_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) return;
    if (align <= _Alignof(max_align_t)) {
        free(ptr);
    } else {
        free(((void **)ptr)[-1]);
    }
}

static bbloom_alloc_t bbloom_g_default_alloc = {
    bbloom_default_alloc_fn,
    bbloom_default_free_fn,
    NULL
};

BBLOOM_API bbloom_alloc_t *bbloom_default_alloc(void) {
    return &bbloom_g_default_alloc;
}

BBLOOM_API const char *bbloom_err_str(bbloom_err_t err) {
    switch (err) {
        case BBLOOM_OK:                   return "ok";
        case BBLOOM_ERR_INVALID_ARG:      return "invalid argument";
        case BBLOOM_ERR_OOM:              return "out of memory";
        case BBLOOM_ERR_INCOMPATIBLE:     return "incompatible bloom filter configuration";
        case BBLOOM_ERR_BUFFER_TOO_SMALL: return "output buffer too small";
        case BBLOOM_ERR_CORRUPT_DATA:     return "corrupt serialized bloom filter";
        default:                          return "error";
    }
}

/* -------------------------------------------------------------------------
 * Poisson 512-Bit Cache-Line-Blocked False-Positive Rate Model
 * ------------------------------------------------------------------------- */
static inline double bbloom_inblock_fpr(uint32_t j_items, uint32_t k) {
    if (j_items == 0u) {
        return 0.0;
    }
    /* (1 - (1 - 1/512)^(k * j))^k */
    const double log_stay_zero = -0.0019550348358525033; /* ln(511.0 / 512.0) */
    double p_zero = exp(log_stay_zero * (double)k * (double)j_items);
    double p_one  = 1.0 - p_zero;
    if (p_one <= 0.0) return 0.0;
    return pow(p_one, (double)k);
}

static double bbloom_blocked_fpr(double bits_per_item, uint32_t k) {
    const double lambda = 512.0 / bits_per_item;
    if (lambda <= 0.0) {
        return 0.0;
    }

    uint32_t j0 = (lambda >= 1.0) ? (uint32_t)floor(lambda) : 0u;
    double log_p0 = (j0 == 0u)
        ? (-lambda)
        : (-lambda + (double)j0 * log(lambda) - lgamma((double)j0 + 1.0));
    double p0 = exp(log_p0);

    double total = p0 * bbloom_inblock_fpr(j0, k);
    const double cutoff = p0 * 1e-15;

    /* Sum upward j = j0 + 1, j0 + 2, ... */
    double p_up = p0;
    for (uint32_t j = j0 + 1u; j <= j0 + 4096u; ++j) {
        p_up *= lambda / (double)j;
        total += p_up * bbloom_inblock_fpr(j, k);
        if (p_up < cutoff && j > j0 + 8u) {
            break;
        }
    }

    /* Sum downward j = j0 - 1, ..., 1 (j == 0 contributes 0 to FPR) */
    double p_dn = p0;
    for (uint32_t j = j0; j > 1u; --j) {
        p_dn *= (double)j / lambda;
        total += p_dn * bbloom_inblock_fpr(j - 1u, k);
        if (p_dn < cutoff) {
            break;
        }
    }

    return total;
}

static double bbloom_best_fpr_for_c(double bits_per_item, uint32_t *out_best_k) {
    /* Unblocked optimum k ~= c * ln(2); search neighbors in [1, 16] */
    int k_est = (int)floor(bits_per_item * 0.6931471805599453 + 0.5);
    if (k_est < (int)BBLOOM_MIN_PROBES) k_est = (int)BBLOOM_MIN_PROBES;
    if (k_est > (int)BBLOOM_MAX_PROBES) k_est = (int)BBLOOM_MAX_PROBES;

    int k_lo = (k_est > 3) ? (k_est - 3) : (int)BBLOOM_MIN_PROBES;
    int k_hi = (k_est + 3 <= (int)BBLOOM_MAX_PROBES) ? (k_est + 3) : (int)BBLOOM_MAX_PROBES;

    double   best_fpr = 2.0;
    uint32_t best_k   = (uint32_t)k_est;
    for (int k = k_lo; k <= k_hi; ++k) {
        double f = bbloom_blocked_fpr(bits_per_item, (uint32_t)k);
        if (f < best_fpr) {
            best_fpr = f;
            best_k   = (uint32_t)k;
        }
    }
    if (out_best_k) {
        *out_best_k = best_k;
    }
    return best_fpr;
}

/* =========================================================================
 * 1. Construction, Optimal Sizing, & Lifecycle
 * ========================================================================= */
BBLOOM_API bbloom_err_t bbloom_optimal_params(
    size_t    expected_items,
    double    false_positive_rate,
    size_t   *out_num_blocks,
    uint32_t *out_k_probes)
{
    if (!out_num_blocks || !out_k_probes ||
        isnan(false_positive_rate) ||
        !(false_positive_rate > 0.0 && false_positive_rate < 1.0))
    {
        return BBLOOM_ERR_INVALID_ARG;
    }

    if (expected_items == 0u) {
        *out_num_blocks = 1u;
        double k_raw = floor(-log(false_positive_rate) / 0.6931471805599453 + 0.5);
        if (k_raw < (double)BBLOOM_MIN_PROBES) k_raw = (double)BBLOOM_MIN_PROBES;
        if (k_raw > (double)BBLOOM_MAX_PROBES) k_raw = (double)BBLOOM_MAX_PROBES;
        *out_k_probes = (uint32_t)k_raw;
        return BBLOOM_OK;
    }

    /* Unblocked Shannon lower bound c_min = -ln(p) / (ln 2)^2 */
    const double ln2_sq = 0.4804530139182014;
    double c_lo = -log(false_positive_rate) / ln2_sq;
    if (c_lo < 0.5) {
        c_lo = 0.5;
    }

    uint32_t k_pick = 1u;
    double   c_hi   = c_lo;
    while (c_hi < 4096.0 && bbloom_best_fpr_for_c(c_hi, &k_pick) > false_positive_rate) {
        c_lo = c_hi;
        c_hi *= 1.5;
    }

    if (c_hi > c_lo) {
        for (int iter = 0; iter < 28; ++iter) {
            double mid = 0.5 * (c_lo + c_hi);
            if (bbloom_best_fpr_for_c(mid, &k_pick) <= false_positive_rate) {
                c_hi = mid;
            } else {
                c_lo = mid;
            }
        }
    }

    double total_bits_f = ceil((double)expected_items * c_hi);
    if (total_bits_f >= (double)(SIZE_MAX - 512u)) {
        return BBLOOM_ERR_OOM;
    }
    size_t total_bits = (size_t)total_bits_f;
    size_t nblocks    = (total_bits + 511u) / 512u;
    if (nblocks == 0u) {
        nblocks = 1u;
    }

    double actual_c = ((double)nblocks * 512.0) / (double)expected_items;
    (void)bbloom_best_fpr_for_c(actual_c, &k_pick);

    *out_num_blocks = nblocks;
    *out_k_probes   = k_pick;
    return BBLOOM_OK;
}

BBLOOM_API bbloom_err_t bbloom_init_blocks(
    bbloom_filter_t *bf,
    size_t           num_blocks,
    uint32_t         k_probes,
    uint64_t         seed,
    bbloom_alloc_t  *alloc)
{
    if (!bf || num_blocks == 0u ||
        k_probes < BBLOOM_MIN_PROBES || k_probes > BBLOOM_MAX_PROBES)
    {
        return BBLOOM_ERR_INVALID_ARG;
    }
    if (num_blocks > (SIZE_MAX / sizeof(bbloom_block_t))) {
        return BBLOOM_ERR_OOM;
    }

    memset(bf, 0, sizeof(*bf));
    bbloom_alloc_t *a = bbloom_resolve_alloc(alloc);
    size_t bytes = num_blocks * sizeof(bbloom_block_t);

    bbloom_block_t *mem = (bbloom_block_t *)a->alloc_fn(bytes, BBLOOM_ALIGN, a->ctx);
    if (!mem) {
        return BBLOOM_ERR_OOM;
    }
    memset(mem, 0, bytes);

    bf->blocks     = mem;
    bf->num_blocks = num_blocks;
    bf->k_probes   = k_probes;
    bf->seed       = seed;
    bf->alloc      = a;
    return BBLOOM_OK;
}

BBLOOM_API bbloom_err_t bbloom_init_fpr(
    bbloom_filter_t *bf,
    size_t           expected_items,
    double           false_positive_rate,
    uint64_t         seed,
    bbloom_alloc_t  *alloc)
{
    if (!bf) {
        return BBLOOM_ERR_INVALID_ARG;
    }
    size_t   nblocks  = 0u;
    uint32_t k_probes = 0u;
    bbloom_err_t err = bbloom_optimal_params(
        expected_items, false_positive_rate, &nblocks, &k_probes);
    if (err != BBLOOM_OK) {
        return err;
    }
    return bbloom_init_blocks(bf, nblocks, k_probes, seed, alloc);
}

BBLOOM_API bbloom_err_t bbloom_clone(
    bbloom_filter_t       *dst,
    const bbloom_filter_t *src,
    bbloom_alloc_t        *alloc)
{
    if (!dst || !src || !src->blocks || src->num_blocks == 0u) {
        return BBLOOM_ERR_INVALID_ARG;
    }
    bbloom_alloc_t *use_alloc = alloc ? alloc : src->alloc;
    bbloom_err_t err = bbloom_init_blocks(
        dst, src->num_blocks, src->k_probes, src->seed, use_alloc);
    if (err != BBLOOM_OK) {
        return err;
    }
    memcpy(dst->blocks, src->blocks, src->num_blocks * sizeof(bbloom_block_t));
    return BBLOOM_OK;
}

BBLOOM_API void bbloom_destroy(bbloom_filter_t *bf) {
    if (!bf) {
        return;
    }
    if (bf->blocks && bf->alloc) {
        bf->alloc->free_fn(
            bf->blocks,
            bf->num_blocks * sizeof(bbloom_block_t),
            BBLOOM_ALIGN,
            bf->alloc->ctx);
    }
    memset(bf, 0, sizeof(*bf));
}

BBLOOM_API void bbloom_clear(bbloom_filter_t *bf) {
    if (!bf || !bf->blocks || bf->num_blocks == 0u) {
        return;
    }
    memset(bf->blocks, 0, bf->num_blocks * sizeof(bbloom_block_t));
}

/* =========================================================================
 * 2. Single-Element & Bulk Batch Operations
 * ========================================================================= */
BBLOOM_API void bbloom_insert_hash(bbloom_filter_t *bf, uint64_t hash) {
    if (!bf || !bf->blocks || bf->num_blocks == 0u) {
        return;
    }
    size_t idx = bbloom_fast_range(hash, bf->num_blocks);
    bbloom_block_insert(&bf->blocks[idx], hash, bf->k_probes);
}

BBLOOM_API bool bbloom_may_contain_hash(const bbloom_filter_t *bf, uint64_t hash) {
    if (!bf || !bf->blocks || bf->num_blocks == 0u) {
        return false;
    }
    size_t idx = bbloom_fast_range(hash, bf->num_blocks);
    return bbloom_block_may_contain(&bf->blocks[idx], hash, bf->k_probes);
}

BBLOOM_API void bbloom_insert(bbloom_filter_t *bf, const void *data, size_t len) {
    if (!bf || !bf->blocks || bf->num_blocks == 0u) {
        return;
    }
    uint64_t h = bbloom_hash_bytes(data, len, bf->seed);
    size_t idx = bbloom_fast_range(h, bf->num_blocks);
    bbloom_block_insert(&bf->blocks[idx], h, bf->k_probes);
}

BBLOOM_API bool bbloom_may_contain(const bbloom_filter_t *bf, const void *data, size_t len) {
    if (!bf || !bf->blocks || bf->num_blocks == 0u) {
        return false;
    }
    uint64_t h = bbloom_hash_bytes(data, len, bf->seed);
    size_t idx = bbloom_fast_range(h, bf->num_blocks);
    return bbloom_block_may_contain(&bf->blocks[idx], h, bf->k_probes);
}

BBLOOM_API bbloom_err_t bbloom_insert_hashes(
    bbloom_filter_t *bf,
    const uint64_t  *hashes,
    size_t           count)
{
    if (!bf || !bf->blocks || bf->num_blocks == 0u || (count > 0u && !hashes)) {
        return BBLOOM_ERR_INVALID_ARG;
    }
    const size_t   nb = bf->num_blocks;
    const uint32_t k  = bf->k_probes;
    for (size_t i = 0u; i < count; ++i) {
        uint64_t h   = hashes[i];
        size_t   idx = bbloom_fast_range(h, nb);
        bbloom_block_insert(&bf->blocks[idx], h, k);
    }
    return BBLOOM_OK;
}

BBLOOM_API size_t bbloom_may_contain_hashes(
    const bbloom_filter_t *bf,
    const uint64_t        *hashes,
    size_t                 count,
    bool                  *out_results)
{
    if (!bf || !bf->blocks || bf->num_blocks == 0u || (count > 0u && !hashes)) {
        return 0u;
    }
    const size_t   nb   = bf->num_blocks;
    const uint32_t k    = bf->k_probes;
    size_t         hits = 0u;
    for (size_t i = 0u; i < count; ++i) {
        uint64_t h   = hashes[i];
        size_t   idx = bbloom_fast_range(h, nb);
        bool     hit = bbloom_block_may_contain(&bf->blocks[idx], h, k);
        if (out_results) {
            out_results[i] = hit;
        }
        hits += hit ? 1u : 0u;
    }
    return hits;
}

BBLOOM_API bbloom_err_t bbloom_insert_batch(
    bbloom_filter_t      *bf,
    const bbloom_slice_t *items,
    size_t                count)
{
    if (!bf || !bf->blocks || bf->num_blocks == 0u || (count > 0u && !items)) {
        return BBLOOM_ERR_INVALID_ARG;
    }
    const size_t   nb   = bf->num_blocks;
    const uint32_t k    = bf->k_probes;
    const uint64_t seed = bf->seed;
    for (size_t i = 0u; i < count; ++i) {
        uint64_t h   = bbloom_hash_bytes(items[i].data, items[i].len, seed);
        size_t   idx = bbloom_fast_range(h, nb);
        bbloom_block_insert(&bf->blocks[idx], h, k);
    }
    return BBLOOM_OK;
}

BBLOOM_API size_t bbloom_may_contain_batch(
    const bbloom_filter_t *bf,
    const bbloom_slice_t  *items,
    size_t                 count,
    bool                  *out_results)
{
    if (!bf || !bf->blocks || bf->num_blocks == 0u || (count > 0u && !items)) {
        return 0u;
    }
    const size_t   nb   = bf->num_blocks;
    const uint32_t k    = bf->k_probes;
    const uint64_t seed = bf->seed;
    size_t         hits = 0u;
    for (size_t i = 0u; i < count; ++i) {
        uint64_t h   = bbloom_hash_bytes(items[i].data, items[i].len, seed);
        size_t   idx = bbloom_fast_range(h, nb);
        bool     hit = bbloom_block_may_contain(&bf->blocks[idx], h, k);
        if (out_results) {
            out_results[i] = hit;
        }
        hits += hit ? 1u : 0u;
    }
    return hits;
}
