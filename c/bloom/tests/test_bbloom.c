#ifdef USE_SINGLE_HEADER
#  define BBLOOM_HEADER_ONLY
#  include "bbloom.h"
#else
#  include "bbloom.h"
#endif

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks = 0;
static int g_fails  = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond); \
        g_fails++; \
    } \
} while (0)

/* -------------------------------------------------------------------------
 * Tracking 64-Byte-Capable Allocator (`booster_alloc_t` / `bbloom_alloc_t`)
 * ------------------------------------------------------------------------- */
typedef struct {
    size_t active_blocks;
    size_t active_bytes;
    size_t last_align;
} track_ctx_t;

static void *track_alloc_fn(size_t bytes, size_t align, void *ctx) {
    track_ctx_t *t = (track_ctx_t *)ctx;
    if (bytes == 0u) bytes = 1u;
    if (align < 16u) align = 16u;
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) return NULL;
    uintptr_t start   = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    t->active_blocks++;
    t->active_bytes += bytes;
    t->last_align    = align;
    return (void *)aligned;
}

static void track_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)align;
    track_ctx_t *t = (track_ctx_t *)ctx;
    if (!ptr) return;
    if (bytes == 0u) bytes = 1u;
    t->active_blocks--;
    t->active_bytes -= bytes;
    free(((void **)ptr)[-1]);
}

static uint32_t popcnt64(uint64_t x) {
    uint32_t c = 0u;
    while (x != 0u) {
        x &= (x - 1u);
        c++;
    }
    return c;
}

/* -------------------------------------------------------------------------
 * 1. Hash Quality, 64-Byte Alignment, Empirical FPR, & Cardinality Estimate
 * ------------------------------------------------------------------------- */
static void test_hash_alignment_fpr_and_cardinality(void) {
    CHECK(strcmp(bbloom_err_str(BBLOOM_OK), "ok") == 0);
    CHECK(bbloom_default_alloc() != NULL);

    /* Hash determinism, multi-length coverage, & avalanche check */
    uint8_t payload[260];
    for (size_t i = 0u; i < sizeof(payload); ++i) {
        payload[i] = (uint8_t)(i * 37u + 11u);
    }
    const size_t lens[] = { 0u, 1u, 2u, 3u, 4u, 7u, 8u, 15u, 16u, 17u, 32u, 48u, 49u, 128u, 256u };
    for (size_t i = 0u; i < sizeof(lens) / sizeof(lens[0]); ++i) {
        uint64_t h1 = bbloom_hash_bytes(payload, lens[i], UINT64_C(42));
        uint64_t h2 = bbloom_hash_bytes(payload, lens[i], UINT64_C(42));
        uint64_t h3 = bbloom_hash_bytes(payload, lens[i], UINT64_C(43));
        CHECK(h1 == h2);
        CHECK(h1 != h3);
    }

    /* 1-bit flip avalanche across 64 bytes */
    uint32_t total_flipped_bits = 0u;
    uint64_t base_h = bbloom_hash_bytes(payload, 64u, UINT64_C(0x123456789abcdef0));
    for (size_t b = 0u; b < 64u; ++b) {
        payload[b] ^= 0x01u;
        uint64_t mod_h = bbloom_hash_bytes(payload, 64u, UINT64_C(0x123456789abcdef0));
        total_flipped_bits += popcnt64(base_h ^ mod_h);
        payload[b] ^= 0x01u;
    }
    double avg_flip = (double)total_flipped_bits / 64.0;
    CHECK(avg_flip > 24.0 && avg_flip < 40.0);

    /* Verify 64-byte alignment on default allocator AND tracking allocator */
    {
        bbloom_filter_t def_bf;
        CHECK(bbloom_init_blocks(&def_bf, 5u, 7u, UINT64_C(1), NULL) == BBLOOM_OK);
        CHECK(((uintptr_t)def_bf.blocks & 63u) == 0u);
        CHECK(bbloom_byte_size(&def_bf) == 5u * 64u);
        CHECK(bbloom_bit_size(&def_bf) == 5u * 512u);
        bbloom_destroy(&def_bf);
    }

    track_ctx_t tctx = { 0u, 0u, 0u };
    bbloom_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    /* Empirical FPR & Swamidass-Baldi cardinality test at target FPR = 0.005 (0.5%) */
    const size_t N_ITEMS  = 10000u;
    const size_t N_PROBES = 40000u;
    bbloom_filter_t bf;
    CHECK(bbloom_init_fpr(&bf, N_ITEMS, 0.005, UINT64_C(0xcafebabe12345678), &talloc) == BBLOOM_OK);
    CHECK(tctx.last_align == BBLOOM_ALIGN);
    CHECK(((uintptr_t)bf.blocks & 63u) == 0u);
    CHECK(bbloom_num_blocks(&bf) > 0u);
    CHECK(bbloom_k_probes(&bf) >= BBLOOM_MIN_PROBES && bbloom_k_probes(&bf) <= BBLOOM_MAX_PROBES);
    CHECK(bbloom_seed(&bf) == UINT64_C(0xcafebabe12345678));
    CHECK(bbloom_popcount(&bf) == 0u);
    CHECK(bbloom_fill_ratio(&bf) == 0.0);
    CHECK(bbloom_estimated_count(&bf) == 0.0);

    for (uint64_t i = 0u; i < N_ITEMS; ++i) {
        bbloom_insert(&bf, &i, sizeof(i));
    }

    /* Zero false negatives allowed */
    for (uint64_t i = 0u; i < N_ITEMS; ++i) {
        CHECK(bbloom_may_contain(&bf, &i, sizeof(i)));
    }

    /* Empirical false positive rate check */
    size_t false_positives = 0u;
    for (uint64_t i = N_ITEMS; i < N_ITEMS + N_PROBES; ++i) {
        if (bbloom_may_contain(&bf, &i, sizeof(i))) {
            false_positives++;
        }
    }
    double emp_fpr = (double)false_positives / (double)N_PROBES;
    CHECK(emp_fpr < 0.008); /* target 0.005, well below 0.008 */

    /* Block-adjusted Swamidass-Baldi cardinality estimate within +-4% of 10,000 */
    double est = bbloom_estimated_count(&bf);
    CHECK(est > 9600.0 && est < 10400.0);
    double fill = bbloom_fill_ratio(&bf);
    CHECK(fill > 0.25 && fill < 0.75);

    bbloom_clear(&bf);
    CHECK(bbloom_popcount(&bf) == 0u && bbloom_estimated_count(&bf) == 0.0);
    bbloom_destroy(&bf);
    CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);
}

/* -------------------------------------------------------------------------
 * 2. All Probe Counts (1..16), Bulk Batch Ops, Union / Intersect, & Serialization
 * ------------------------------------------------------------------------- */
static void test_probes_batches_algebra_and_serialization(void) {
    track_ctx_t tctx = { 0u, 0u, 0u };
    bbloom_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    /* Exercise every k_probes in 1..16 (spans 1, 2, and 3 x 64-bit probe streams) */
    for (uint32_t k = BBLOOM_MIN_PROBES; k <= BBLOOM_MAX_PROBES; ++k) {
        bbloom_filter_t f;
        CHECK(bbloom_init_blocks(&f, 8u, k, UINT64_C(99), &talloc) == BBLOOM_OK);
        for (uint64_t x = 0u; x < 100u; ++x) {
            uint64_t h = bbloom_hash_bytes(&x, sizeof(x), UINT64_C(99));
            bbloom_insert_hash(&f, h);
            CHECK(bbloom_may_contain_hash(&f, h));
        }
        bbloom_destroy(&f);
    }

    /* Bulk batch operations (slices and raw hashes) */
    bbloom_filter_t bf_a, bf_b;
    CHECK(bbloom_init_fpr(&bf_a, 500u, 0.01, UINT64_C(777), &talloc) == BBLOOM_OK);
    CHECK(bbloom_init_blocks(
        &bf_b, bbloom_num_blocks(&bf_a), bbloom_k_probes(&bf_a), UINT64_C(777), &talloc) == BBLOOM_OK);

    uint64_t keys[300];
    bbloom_slice_t slices[300];
    for (size_t i = 0u; i < 300u; ++i) {
        keys[i]        = (uint64_t)(i + 1000u);
        slices[i].data = &keys[i];
        slices[i].len  = sizeof(uint64_t);
    }

    /* bf_a gets [0..199], bf_b gets [100..299] */
    CHECK(bbloom_insert_batch(&bf_a, &slices[0], 200u) == BBLOOM_OK);
    CHECK(bbloom_insert_batch(&bf_b, &slices[100], 200u) == BBLOOM_OK);

    bool results[300];
    CHECK(bbloom_may_contain_batch(&bf_a, &slices[0], 200u, results) == 200u);
    for (size_t i = 0u; i < 200u; ++i) {
        CHECK(results[i]);
    }

    /* Direct batch hash API */
    uint64_t raw_hashes[16];
    bool     hash_hits[16];
    for (size_t i = 0u; i < 16u; ++i) {
        raw_hashes[i] = bbloom_hash_bytes(&i, sizeof(i), UINT64_C(12345));
    }
    bbloom_filter_t hf;
    CHECK(bbloom_init_blocks(&hf, 4u, 6u, 0u, &talloc) == BBLOOM_OK);
    CHECK(bbloom_insert_hashes(&hf, raw_hashes, 16u) == BBLOOM_OK);
    CHECK(bbloom_may_contain_hashes(&hf, raw_hashes, 16u, hash_hits) == 16u);
    bbloom_destroy(&hf);

    /* Clone + merge_union (|=) contains all 300 keys */
    bbloom_filter_t bf_union;
    CHECK(bbloom_clone(&bf_union, &bf_a, &talloc) == BBLOOM_OK);
    CHECK(bbloom_eq(&bf_union, &bf_a));
    CHECK(bbloom_merge_union(&bf_union, &bf_b) == BBLOOM_OK);
    CHECK(bbloom_may_contain_batch(&bf_union, slices, 300u, NULL) == 300u);

    /* Clone + intersect (&=) contains overlap [100..199] */
    bbloom_filter_t bf_inter;
    CHECK(bbloom_clone(&bf_inter, &bf_a, &talloc) == BBLOOM_OK);
    CHECK(bbloom_intersect(&bf_inter, &bf_b) == BBLOOM_OK);
    CHECK(bbloom_may_contain_batch(&bf_inter, &slices[100], 100u, NULL) == 100u);
    CHECK(bbloom_popcount(&bf_inter) <= bbloom_popcount(&bf_a));

    /* Binary serialization & deserialization + corrupt buffer checks */
    size_t ser_len = bbloom_serialized_size(&bf_union);
    CHECK(ser_len == 32u + bbloom_byte_size(&bf_union));

    size_t queried = 0u;
    CHECK(bbloom_serialize(&bf_union, NULL, 0u, &queried) == BBLOOM_OK && queried == ser_len);

    uint8_t *buf = (uint8_t *)malloc(ser_len);
    CHECK(buf != NULL);
    CHECK(bbloom_serialize(&bf_union, buf, ser_len - 1u, NULL) == BBLOOM_ERR_BUFFER_TOO_SMALL);
    CHECK(bbloom_serialize(&bf_union, buf, ser_len, &queried) == BBLOOM_OK && queried == ser_len);

    bbloom_filter_t restored;
    CHECK(bbloom_deserialize(&restored, buf, ser_len, &talloc) == BBLOOM_OK);
    CHECK(bbloom_eq(&restored, &bf_union));
    CHECK(bbloom_may_contain_batch(&restored, slices, 300u, NULL) == 300u);
    bbloom_destroy(&restored);

    /* Corrupt truncated buffer & corrupt magic rejected without leaking */
    CHECK(bbloom_deserialize(&restored, buf, ser_len - 1u, &talloc) == BBLOOM_ERR_CORRUPT_DATA);
    buf[0] ^= 0xffu;
    CHECK(bbloom_deserialize(&restored, buf, ser_len, &talloc) == BBLOOM_ERR_CORRUPT_DATA);
    free(buf);

    /* Validation & incompatible filter checks */
    bbloom_filter_t bad;
    CHECK(bbloom_init_fpr(&bad, 100u, 0.0, 0u, &talloc) == BBLOOM_ERR_INVALID_ARG);
    CHECK(bbloom_init_fpr(&bad, 100u, 1.0, 0u, &talloc) == BBLOOM_ERR_INVALID_ARG);
    CHECK(bbloom_init_blocks(&bad, 0u, 5u, 0u, &talloc) == BBLOOM_ERR_INVALID_ARG);
    CHECK(bbloom_init_blocks(&bad, 4u, 0u, 0u, &talloc) == BBLOOM_ERR_INVALID_ARG);
    CHECK(bbloom_init_blocks(&bad, 4u, 17u, 0u, &talloc) == BBLOOM_ERR_INVALID_ARG);

    bbloom_filter_t diff_seed;
    CHECK(bbloom_init_blocks(
        &diff_seed, bbloom_num_blocks(&bf_a), bbloom_k_probes(&bf_a), UINT64_C(888), &talloc) == BBLOOM_OK);
    CHECK(bbloom_merge_union(&bf_a, &diff_seed) == BBLOOM_ERR_INCOMPATIBLE);
    CHECK(bbloom_intersect(&bf_a, &diff_seed) == BBLOOM_ERR_INCOMPATIBLE);

    bbloom_destroy(&diff_seed);
    bbloom_destroy(&bf_inter);
    bbloom_destroy(&bf_union);
    bbloom_destroy(&bf_b);
    bbloom_destroy(&bf_a);
    CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);
}

int main(void) {
    test_hash_alignment_fpr_and_cardinality();
    test_probes_batches_algebra_and_serialization();

    if (g_fails != 0) {
        fprintf(stderr, "FAILED %d / %d assertions\n", g_fails, g_checks);
        return 1;
    }
    printf("All %d assertions in test_bbloom passed!\n", g_checks);
    return 0;
}
