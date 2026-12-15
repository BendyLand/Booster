/*
 * test_bsort.c - Exhaustive Test Suite for Boost.Sort Pure C11 Port (`bsort`)
 */

#ifdef USE_SINGLE_HEADER
#  define BSORT_HEADER_ONLY
#  include "bsort.h"
#else
#  include "bsort.h"
#endif

#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t g_assertions = 0u;
static size_t g_tests_run  = 0u;

#define ASSERT_TRUE(cond)                                                        \
    do {                                                                         \
        g_assertions++;                                                          \
        if (!(cond)) {                                                           \
            fprintf(stderr, "ASSERT_TRUE failed at %s:%d: %s\n",                 \
                    __FILE__, __LINE__, #cond);                                  \
            exit(1);                                                             \
        }                                                                        \
    } while (0)

#define ASSERT_EQ(a, b)                                                          \
    do {                                                                         \
        g_assertions++;                                                          \
        if ((a) != (b)) {                                                        \
            fprintf(stderr, "ASSERT_EQ failed at %s:%d: %s != %s\n",             \
                    __FILE__, __LINE__, #a, #b);                                 \
            exit(1);                                                             \
        }                                                                        \
    } while (0)

#define RUN_TEST(fn)                                                             \
    do {                                                                         \
        g_tests_run++;                                                           \
        fn();                                                                    \
        printf("  [PASS] %s\n", #fn);                                            \
    } while (0)

/* -------------------------------------------------------------------------
 * Deterministic SplitMix64 PRNG
 * ------------------------------------------------------------------------- */
static uint64_t rng_next_u64(uint64_t *state) {
    uint64_t z = (*state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30u)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27u)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31u);
}

/* -------------------------------------------------------------------------
 * Tracking & Failing Custom `booster_alloc_t`
 * ------------------------------------------------------------------------- */
typedef struct tracking_alloc_ctx {
    size_t active_blocks;
    size_t active_bytes;
    size_t total_allocs;
    size_t fail_after; /* 0 = never fail, N = fail on N-th allocation (1-based) */
} tracking_alloc_ctx_t;

static void *tracking_alloc_fn(size_t bytes, size_t align, void *raw_ctx) {
    tracking_alloc_ctx_t *tctx = (tracking_alloc_ctx_t *)raw_ctx;
    void                 *ptr;
    (void)align;
    tctx->total_allocs++;
    if (tctx->fail_after > 0u && tctx->total_allocs >= tctx->fail_after) {
        return NULL;
    }
    ptr = malloc(bytes == 0u ? 1u : bytes);
    if (ptr) {
        tctx->active_blocks++;
        tctx->active_bytes += bytes;
    }
    return ptr;
}

static void tracking_free_fn(void *ptr, size_t bytes, size_t align, void *raw_ctx) {
    tracking_alloc_ctx_t *tctx = (tracking_alloc_ctx_t *)raw_ctx;
    (void)align;
    if (!ptr) {
        return;
    }
    ASSERT_TRUE(tctx->active_blocks > 0u);
    ASSERT_TRUE(tctx->active_bytes >= bytes);
    tctx->active_blocks--;
    tctx->active_bytes -= bytes;
    free(ptr);
}

static bsort_alloc_t make_tracking_alloc(tracking_alloc_ctx_t *tctx, size_t fail_after) {
    bsort_alloc_t a;
    memset(tctx, 0, sizeof(*tctx));
    tctx->fail_after = fail_after;
    a.alloc_fn       = tracking_alloc_fn;
    a.free_fn        = tracking_free_fn;
    a.ctx            = tctx;
    return a;
}

/* -------------------------------------------------------------------------
 * 1. Comparators, Error Strings & Edge-Case Validation Tests
 * ------------------------------------------------------------------------- */
static void test_comparators_and_validation(void) {
    int32_t  i32_vals[4] = { INT32_MIN, -1, 0, INT32_MAX };
    uint32_t u32_vals[4] = { 0u, 1u, 42u, UINT32_MAX };
    int64_t  i64_vals[4] = { INT64_MIN, -5ll, 0ll, INT64_MAX };
    uint64_t u64_vals[4] = { 0ull, 1ull, 999ull, UINT64_MAX };
    const char *strs[4]  = { NULL, "", "alpha", "beta" };
    uint32_t pos_nan_u32 = 0x7FC00001u;
    uint32_t neg_nan_u32 = 0xFFC00002u;
    uint64_t pos_nan_u64 = 0x7FF8000000000001ull;
    uint64_t neg_nan_u64 = 0xFFF8000000000002ull;
    float    f32_pos_nan;
    float    f32_neg_nan;
    double   f64_pos_nan;
    double   f64_neg_nan;

    memcpy(&f32_pos_nan, &pos_nan_u32, sizeof(float));
    memcpy(&f32_neg_nan, &neg_nan_u32, sizeof(float));
    memcpy(&f64_pos_nan, &pos_nan_u64, sizeof(double));
    memcpy(&f64_neg_nan, &neg_nan_u64, sizeof(double));

    ASSERT_TRUE(strcmp(bsort_err_str(BSORT_OK), "ok") == 0);
    ASSERT_TRUE(bsort_err_str(BSORT_ERR_INVALID_ARG) != NULL);
    ASSERT_TRUE(bsort_err_str(BSORT_ERR_OOM) != NULL);
    ASSERT_TRUE(bsort_err_str(BSORT_ERR_THREAD) != NULL);
    ASSERT_TRUE(bsort_default_alloc() != NULL);

    ASSERT_TRUE(bsort_is_sorted(i32_vals, 4u, sizeof(int32_t), bsort_cmp_i32, NULL));
    ASSERT_TRUE(bsort_is_sorted(u32_vals, 4u, sizeof(uint32_t), bsort_cmp_u32, NULL));
    ASSERT_TRUE(bsort_is_sorted(i64_vals, 4u, sizeof(int64_t), bsort_cmp_i64, NULL));
    ASSERT_TRUE(bsort_is_sorted(u64_vals, 4u, sizeof(uint64_t), bsort_cmp_u64, NULL));
    ASSERT_TRUE(bsort_is_sorted(strs, 4u, sizeof(const char *), bsort_cmp_cstr, NULL));

    /* Total order check for IEEE-754 f32 & f64 */
    {
        float f32_ord[8];
        double f64_ord[8];
        f32_ord[0] = -INFINITY;
        f32_ord[1] = -1.0f;
        f32_ord[2] = -0.0f;
        f32_ord[3] = +0.0f;
        f32_ord[4] = +1.0f;
        f32_ord[5] = +INFINITY;
        f32_ord[6] = f32_neg_nan;
        f32_ord[7] = f32_pos_nan;
        ASSERT_TRUE(bsort_is_sorted(f32_ord, 8u, sizeof(float), bsort_cmp_f32, NULL));
        ASSERT_TRUE(bsort_cmp_f32(&f32_ord[2], &f32_ord[3], NULL) < 0);
        ASSERT_EQ(bsort_cmp_f32(&f32_ord[6], &f32_ord[7], NULL), 0);

        f64_ord[0] = -INFINITY;
        f64_ord[1] = -1.0;
        f64_ord[2] = -0.0;
        f64_ord[3] = +0.0;
        f64_ord[4] = +1.0;
        f64_ord[5] = +INFINITY;
        f64_ord[6] = f64_neg_nan;
        f64_ord[7] = f64_pos_nan;
        ASSERT_TRUE(bsort_is_sorted(f64_ord, 8u, sizeof(double), bsort_cmp_f64, NULL));
        ASSERT_TRUE(bsort_cmp_f64(&f64_ord[2], &f64_ord[3], NULL) < 0);
        ASSERT_EQ(bsort_cmp_f64(&f64_ord[6], &f64_ord[7], NULL), 0);
    }

    /* Invalid argument checks */
    ASSERT_TRUE(bsort_is_sorted(NULL, 0u, sizeof(int32_t), bsort_cmp_i32, NULL));
    ASSERT_TRUE(!bsort_is_sorted(NULL, 2u, sizeof(int32_t), bsort_cmp_i32, NULL));
    ASSERT_TRUE(!bsort_is_sorted(i32_vals, 2u, 0u, bsort_cmp_i32, NULL));
    ASSERT_TRUE(!bsort_is_sorted(i32_vals, 2u, sizeof(int32_t), NULL, NULL));

    ASSERT_EQ(bsort_pdqsort(NULL, 0u, sizeof(int32_t), bsort_cmp_i32, NULL), BSORT_OK);
    ASSERT_EQ(bsort_pdqsort(NULL, 5u, sizeof(int32_t), bsort_cmp_i32, NULL), BSORT_ERR_INVALID_ARG);
    ASSERT_EQ(bsort_pdqsort(i32_vals, 4u, 0u, bsort_cmp_i32, NULL), BSORT_ERR_INVALID_ARG);
    ASSERT_EQ(bsort_pdqsort(i32_vals, 4u, sizeof(int32_t), NULL, NULL), BSORT_ERR_INVALID_ARG);
    ASSERT_EQ(bsort_pdqsort_i32(NULL, 0u), BSORT_OK);
    ASSERT_EQ(bsort_pdqsort_i32(NULL, 3u), BSORT_ERR_INVALID_ARG);
    ASSERT_EQ(bsort_spreadsort_i32(NULL, 3u, NULL), BSORT_ERR_INVALID_ARG);
    ASSERT_EQ(bsort_spinsort(NULL, 3u, sizeof(int32_t), bsort_cmp_i32, NULL, NULL), BSORT_ERR_INVALID_ARG);
    ASSERT_EQ(bsort_block_indirect_sort(NULL, 3u, sizeof(int32_t), bsort_cmp_i32, NULL, 2u, NULL), BSORT_ERR_INVALID_ARG);
    ASSERT_EQ(bsort_parallel_stable_sort(NULL, 3u, sizeof(int32_t), bsort_cmp_i32, NULL, 2u, NULL), BSORT_ERR_INVALID_ARG);
}

/* -------------------------------------------------------------------------
 * 2. Adversarial `pdqsort` Pattern Tests & Large Element Structs (> 64 B)
 * ------------------------------------------------------------------------- */
typedef struct big_item {
    int64_t key;
    uint8_t payload[88]; /* total 96 bytes > 64-byte chunk buffer! */
} big_item_t;

static int cmp_big_item(const void *a, const void *b, void *ctx) {
    const big_item_t *ia = (const big_item_t *)a;
    const big_item_t *ib = (const big_item_t *)b;
    int               dir = ctx ? (*(const int *)ctx) : 1;
    int               rc  = (ia->key > ib->key) - (ia->key < ib->key);
    return rc * dir;
}

static void fill_pattern_i32(int32_t *arr, size_t n, int pat, uint64_t *rng) {
    for (size_t i = 0u; i < n; ++i) {
        switch (pat) {
        case 0: /* Uniform random */
            arr[i] = (int32_t)rng_next_u64(rng);
            break;
        case 1: /* Already sorted */
            arr[i] = (int32_t)i;
            break;
        case 2: /* Reverse sorted */
            arr[i] = (int32_t)(n - i);
            break;
        case 3: /* All equal */
            arr[i] = 42;
            break;
        case 4: /* Few unique keys (modulo 5) -> tests `partition_left` */
            arr[i] = (int32_t)(rng_next_u64(rng) % 5ull) - 2;
            break;
        case 5: /* Organ-pipe (ascending then descending) */
            arr[i] = (i < n / 2u) ? (int32_t)i : (int32_t)(n - i);
            break;
        case 6: /* Sawtooth */
            arr[i] = (int32_t)(i % 23u);
            break;
        case 7: /* Median-of-3 killer pattern */
            if (i < n / 2u) {
                arr[i] = (i % 2u == 0u) ? (int32_t)(i + 1u)
                                        : (int32_t)(n / 2u + i + (n / 2u) % 2u);
            } else {
                arr[i] = (int32_t)((i - n / 2u + 1u) * 2u);
            }
            break;
        default: /* Nearly sorted (3 swaps) */
            arr[i] = (int32_t)i;
            break;
        }
    }
    if (pat == 8 && n >= 20u) {
        int32_t t      = arr[3];
        arr[3]         = arr[n - 4u];
        arr[n - 4u]    = t;
        t              = arr[n / 3u];
        arr[n / 3u]    = arr[n / 2u];
        arr[n / 2u]    = t;
    }
}

static int std_qsort_i32_cmp(const void *a, const void *b) {
    int32_t va = *(const int32_t *)a;
    int32_t vb = *(const int32_t *)b;
    return (va > vb) - (va < vb);
}

static void test_pdqsort_patterns_and_typed(void) {
    const size_t sizes[] = { 0u, 1u, 2u, 3u, 7u, 23u, 24u, 25u, 128u, 129u, 513u, 4099u };
    uint64_t     rng     = 0x123456789ABCDEF0ull;

    for (size_t si = 0u; si < sizeof(sizes) / sizeof(sizes[0]); ++si) {
        size_t   n   = sizes[si];
        int32_t *a1  = (int32_t *)malloc((n + 1u) * sizeof(int32_t));
        int32_t *a2  = (int32_t *)malloc((n + 1u) * sizeof(int32_t));
        int32_t *ref = (int32_t *)malloc((n + 1u) * sizeof(int32_t));
        ASSERT_TRUE(a1 && a2 && ref);

        for (int pat = 0; pat <= 8; ++pat) {
            fill_pattern_i32(ref, n, pat, &rng);
            memcpy(a1, ref, n * sizeof(int32_t));
            memcpy(a2, ref, n * sizeof(int32_t));

            if (n > 0u) {
                qsort(ref, n, sizeof(int32_t), std_qsort_i32_cmp);
            }
            /* Sort `a1` with generic pdqsort, `a2` with typed branchless pdqsort_i32 */
            ASSERT_EQ(bsort_pdqsort(a1, n, sizeof(int32_t), bsort_cmp_i32, NULL), BSORT_OK);
            ASSERT_EQ(bsort_pdqsort_i32(a2, n), BSORT_OK);

            ASSERT_TRUE(bsort_is_sorted(a1, n, sizeof(int32_t), bsort_cmp_i32, NULL));
            ASSERT_TRUE(bsort_is_sorted(a2, n, sizeof(int32_t), bsort_cmp_i32, NULL));
            if (n > 0u) {
                ASSERT_EQ(memcmp(a1, ref, n * sizeof(int32_t)), 0);
                ASSERT_EQ(memcmp(a2, ref, n * sizeof(int32_t)), 0);
            }
        }

        free(a1);
        free(a2);
        free(ref);
    }

    /* Typed u32, i64, u64, f32, f64 on 3000 elements (exceeds BlockOffsets 128 threshold) */
    {
        const size_t n   = 3000u;
        uint32_t    *vu  = (uint32_t *)malloc(n * sizeof(uint32_t));
        int64_t     *vi6 = (int64_t *)malloc(n * sizeof(int64_t));
        uint64_t    *vu6 = (uint64_t *)malloc(n * sizeof(uint64_t));
        float       *vf3 = (float *)malloc(n * sizeof(float));
        double      *vf6 = (double *)malloc(n * sizeof(double));
        ASSERT_TRUE(vu && vi6 && vu6 && vf3 && vf6);

        for (size_t i = 0u; i < n; ++i) {
            uint64_t r = rng_next_u64(&rng);
            vu[i]  = (uint32_t)r;
            vi6[i] = (int64_t)r;
            vu6[i] = r;
            if (i % 97u == 0u) {
                uint32_t nan32 = (i % 2u == 0u) ? 0x7FC00001u : 0xFFC00001u;
                memcpy(&vf3[i], &nan32, sizeof(float));
                vf6[i] = (double)vf3[i];
            } else if (i % 53u == 0u) {
                vf3[i] = (i % 2u == 0u) ? -0.0f : +0.0f;
                vf6[i] = (i % 2u == 0u) ? -0.0  : +0.0;
            } else {
                vf3[i] = (float)((int32_t)(r & 0xFFFFu) - 32768) * 0.125f;
                vf6[i] = (double)((int64_t)(r & 0xFFFFFFFFull) - 2147483648ll) * 0.0625;
            }
        }

        ASSERT_EQ(bsort_pdqsort_u32(vu, n), BSORT_OK);
        ASSERT_EQ(bsort_pdqsort_i64(vi6, n), BSORT_OK);
        ASSERT_EQ(bsort_pdqsort_u64(vu6, n), BSORT_OK);
        ASSERT_EQ(bsort_pdqsort_f32(vf3, n), BSORT_OK);
        ASSERT_EQ(bsort_pdqsort_f64(vf6, n), BSORT_OK);

        ASSERT_TRUE(bsort_is_sorted(vu, n, sizeof(uint32_t), bsort_cmp_u32, NULL));
        ASSERT_TRUE(bsort_is_sorted(vi6, n, sizeof(int64_t), bsort_cmp_i64, NULL));
        ASSERT_TRUE(bsort_is_sorted(vu6, n, sizeof(uint64_t), bsort_cmp_u64, NULL));
        ASSERT_TRUE(bsort_is_sorted(vf3, n, sizeof(float), bsort_cmp_f32, NULL));
        ASSERT_TRUE(bsort_is_sorted(vf6, n, sizeof(double), bsort_cmp_f64, NULL));

        free(vu);
        free(vi6);
        free(vu6);
        free(vf3);
        free(vf6);
    }

    /* Large struct (`sizeof(big_item_t) == 96 > 64`) + context comparator */
    {
        const size_t n   = 600u;
        int          dir = -1; /* descending order via ctx! */
        big_item_t  *big = (big_item_t *)malloc(n * sizeof(big_item_t));
        ASSERT_TRUE(big != NULL);

        for (size_t i = 0u; i < n; ++i) {
            big[i].key = (int64_t)(rng_next_u64(&rng) % 400ull) - 200ll;
            memset(big[i].payload, (int)(big[i].key & 0xFF), sizeof(big[i].payload));
        }

        ASSERT_EQ(bsort_pdqsort(big, n, sizeof(big_item_t), cmp_big_item, &dir), BSORT_OK);
        ASSERT_TRUE(bsort_is_sorted(big, n, sizeof(big_item_t), cmp_big_item, &dir));
        for (size_t i = 0u; i < n; ++i) {
            uint8_t expected = (uint8_t)(big[i].key & 0xFF);
            ASSERT_EQ(big[i].payload[0], expected);
            ASSERT_EQ(big[i].payload[87], expected);
        }
        free(big);
    }
}

/* -------------------------------------------------------------------------
 * 3. Integer, Struct-Projected, Float, and String `spreadsort` Tests
 * ------------------------------------------------------------------------- */
typedef struct kv_record {
    uint64_t primary;
    int32_t  secondary;
    uint32_t checksum;
} kv_record_t;

static uint64_t kv_key_fn(const void *elem, void *ctx) {
    const kv_record_t *r   = (const kv_record_t *)elem;
    uint64_t           xor_mask = ctx ? (*(const uint64_t *)ctx) : 0ull;
    return r->primary ^ xor_mask;
}

static int kv_tie_cmp(const void *a, const void *b, void *ctx) {
    const kv_record_t *ra = (const kv_record_t *)a;
    const kv_record_t *rb = (const kv_record_t *)b;
    (void)ctx;
    return (ra->secondary > rb->secondary) - (ra->secondary < rb->secondary);
}

static int kv_full_verify_cmp(const void *a, const void *b, void *ctx) {
    uint64_t ka = kv_key_fn(a, ctx);
    uint64_t kb = kv_key_fn(b, ctx);
    if (ka < kb) return -1;
    if (ka > kb) return 1;
    return kv_tie_cmp(a, b, NULL);
}

static void test_integer_and_float_spreadsort(void) {
    const size_t         n   = 12000u;
    uint64_t             rng = 0xCAFEBABE12345678ull;
    tracking_alloc_ctx_t tctx;
    bsort_alloc_t        alloc = make_tracking_alloc(&tctx, 0u);

    /* Integer spreadsort: u32, i32, u64, i64 (including extreme values + sparse outlier) */
    {
        uint32_t *au32 = (uint32_t *)malloc(n * sizeof(uint32_t));
        int32_t  *ai32 = (int32_t *)malloc(n * sizeof(int32_t));
        uint64_t *au64 = (uint64_t *)malloc(n * sizeof(uint64_t));
        int64_t  *ai64 = (int64_t *)malloc(n * sizeof(int64_t));
        uint32_t *ru32 = (uint32_t *)malloc(n * sizeof(uint32_t));
        int32_t  *ri32 = (int32_t *)malloc(n * sizeof(int32_t));
        uint64_t *ru64 = (uint64_t *)malloc(n * sizeof(uint64_t));
        int64_t  *ri64 = (int64_t *)malloc(n * sizeof(int64_t));
        ASSERT_TRUE(au32 && ai32 && au64 && ai64 && ru32 && ri32 && ru64 && ri64);

        for (size_t i = 0u; i < n; ++i) {
            uint64_t r = rng_next_u64(&rng);
            au32[i] = (uint32_t)r;
            ai32[i] = (int32_t)r;
            /* Dense cluster + extreme outliers to exercise multi-pass MSB shift + pigeonhole */
            if (i == 0u) {
                au64[i] = 0ull;
                ai64[i] = INT64_MIN;
            } else if (i == 1u) {
                au64[i] = UINT64_MAX;
                ai64[i] = INT64_MAX;
            } else if (i < n / 2u) {
                au64[i] = 1000000ull + (r % 500ull);
                ai64[i] = -500ll + (int64_t)(r % 1000ull);
            } else {
                au64[i] = r;
                ai64[i] = (int64_t)r;
            }
        }
        ai32[0] = INT32_MIN;
        ai32[1] = INT32_MAX;
        au32[0] = 0u;
        au32[1] = UINT32_MAX;

        memcpy(ru32, au32, n * sizeof(uint32_t));
        memcpy(ri32, ai32, n * sizeof(int32_t));
        memcpy(ru64, au64, n * sizeof(uint64_t));
        memcpy(ri64, ai64, n * sizeof(int64_t));

        bsort_pdqsort_u32(ru32, n);
        bsort_pdqsort_i32(ri32, n);
        bsort_pdqsort_u64(ru64, n);
        bsort_pdqsort_i64(ri64, n);

        ASSERT_EQ(bsort_spreadsort_u32(au32, n, &alloc), BSORT_OK);
        ASSERT_EQ(bsort_spreadsort_i32(ai32, n, &alloc), BSORT_OK);
        ASSERT_EQ(bsort_spreadsort_u64(au64, n, &alloc), BSORT_OK);
        ASSERT_EQ(bsort_spreadsort_i64(ai64, n, &alloc), BSORT_OK);

        ASSERT_EQ(memcmp(au32, ru32, n * sizeof(uint32_t)), 0);
        ASSERT_EQ(memcmp(ai32, ri32, n * sizeof(int32_t)), 0);
        ASSERT_EQ(memcmp(au64, ru64, n * sizeof(uint64_t)), 0);
        ASSERT_EQ(memcmp(ai64, ri64, n * sizeof(int64_t)), 0);
        ASSERT_EQ(tctx.active_blocks, 0u);
        ASSERT_EQ(tctx.active_bytes, 0u);

        free(au32);
        free(ai32);
        free(au64);
        free(ai64);
        free(ru32);
        free(ri32);
        free(ru64);
        free(ri64);
    }

    /* Generic struct key-projection `bsort_spreadsort_by_u64` with tie_cmp */
    {
        const size_t m        = 4000u;
        uint64_t     xor_mask = 0x55AA55AA55AA55AAull;
        kv_record_t *recs     = (kv_record_t *)malloc(m * sizeof(kv_record_t));
        ASSERT_TRUE(recs != NULL);

        for (size_t i = 0u; i < m; ++i) {
            uint64_t r      = rng_next_u64(&rng);
            recs[i].primary   = (r % 120ull) << 20u;
            recs[i].secondary = (int32_t)(rng_next_u64(&rng) % 50ull) - 25;
            recs[i].checksum  = (uint32_t)(recs[i].primary ^ (uint64_t)(uint32_t)recs[i].secondary);
        }

        ASSERT_EQ(
            bsort_spreadsort_by_u64(
                recs, m, sizeof(kv_record_t),
                kv_key_fn, &xor_mask,
                kv_tie_cmp, NULL,
                &alloc),
            BSORT_OK);
        ASSERT_TRUE(bsort_is_sorted(recs, m, sizeof(kv_record_t), kv_full_verify_cmp, &xor_mask));
        for (size_t i = 0u; i < m; ++i) {
            uint32_t cs = (uint32_t)(recs[i].primary ^ (uint64_t)(uint32_t)recs[i].secondary);
            ASSERT_EQ(recs[i].checksum, cs);
        }
        ASSERT_EQ(tctx.active_blocks, 0u);
        free(recs);
    }

    /* Float spreadsort: f32 & f64 with -inf, subnormals, -0.0, +0.0, +inf, -NaN, +NaN */
    {
        const size_t m   = 8000u;
        float       *af3 = (float *)malloc(m * sizeof(float));
        float       *rf3 = (float *)malloc(m * sizeof(float));
        double      *af6 = (double *)malloc(m * sizeof(double));
        double      *rf6 = (double *)malloc(m * sizeof(double));
        ASSERT_TRUE(af3 && rf3 && af6 && rf6);

        for (size_t i = 0u; i < m; ++i) {
            uint64_t r = rng_next_u64(&rng);
            if (i % 41u == 0u) {
                uint32_t n32 = (i % 2u == 0u) ? 0x7FC01234u : 0xFFC05678u;
                uint64_t n64 = (i % 2u == 0u) ? 0x7FF8000012345678ull : 0xFFF8000087654321ull;
                memcpy(&af3[i], &n32, sizeof(float));
                memcpy(&af6[i], &n64, sizeof(double));
            } else if (i % 37u == 0u) {
                af3[i] = (i % 2u == 0u) ? -0.0f : +0.0f;
                af6[i] = (i % 2u == 0u) ? -0.0  : +0.0;
            } else if (i % 89u == 0u) {
                af3[i] = (i % 2u == 0u) ? -INFINITY : +INFINITY;
                af6[i] = (i % 2u == 0u) ? -INFINITY : +INFINITY;
            } else if (i % 113u == 0u) {
                af3[i] = (i % 2u == 0u) ? -FLT_TRUE_MIN : +FLT_TRUE_MIN;
                af6[i] = (i % 2u == 0u) ? -DBL_TRUE_MIN : +DBL_TRUE_MIN;
            } else {
                af3[i] = (float)((int32_t)(r & 0xFFFFFFu) - 8388608) * 1e-3f;
                af6[i] = (double)((int64_t)(r & 0xFFFFFFFFFFFFull) - (1ll << 47)) * 1e-6;
            }
        }

        memcpy(rf3, af3, m * sizeof(float));
        memcpy(rf6, af6, m * sizeof(double));
        bsort_pdqsort_f32(rf3, m);
        bsort_pdqsort_f64(rf6, m);

        ASSERT_EQ(bsort_spreadsort_f32(af3, m, &alloc), BSORT_OK);
        ASSERT_EQ(bsort_spreadsort_f64(af6, m, &alloc), BSORT_OK);

        ASSERT_TRUE(bsort_is_sorted(af3, m, sizeof(float), bsort_cmp_f32, NULL));
        ASSERT_TRUE(bsort_is_sorted(af6, m, sizeof(double), bsort_cmp_f64, NULL));

        for (size_t i = 0u; i < m; ++i) {
            ASSERT_EQ(bsort_cmp_f32(&af3[i], &rf3[i], NULL), 0);
            ASSERT_EQ(bsort_cmp_f64(&af6[i], &rf6[i], NULL), 0);
        }
        ASSERT_EQ(tctx.active_blocks, 0u);

        free(af3);
        free(rf3);
        free(af6);
        free(rf6);
    }
}

typedef struct slice_record {
    const char *ptr;
    size_t      len;
    int32_t     tag;
} slice_record_t;

static bsort_str_view_t slice_key_fn(const void *elem, void *ctx) {
    const slice_record_t *sr = (const slice_record_t *)elem;
    bsort_str_view_t      v;
    (void)ctx;
    v.data = sr->ptr;
    v.len  = sr->len;
    return v;
}

static int slice_tie_cmp(const void *a, const void *b, void *ctx) {
    const slice_record_t *sa = (const slice_record_t *)a;
    const slice_record_t *sb = (const slice_record_t *)b;
    (void)ctx;
    return (sa->tag > sb->tag) - (sa->tag < sb->tag);
}

static int slice_full_cmp(const void *a, const void *b, void *ctx) {
    const slice_record_t *sa   = (const slice_record_t *)a;
    const slice_record_t *sb   = (const slice_record_t *)b;
    size_t                comm = (sa->len < sb->len) ? sa->len : sb->len;
    (void)ctx;
    if (comm > 0u) {
        int rc = memcmp(sa->ptr, sb->ptr, comm);
        if (rc != 0) {
            return (rc > 0) - (rc < 0);
        }
    }
    if (sa->len != sb->len) {
        return (sa->len > sb->len) - (sa->len < sb->len);
    }
    return slice_tie_cmp(a, b, NULL);
}

static void test_string_spreadsort(void) {
    const size_t         n   = 3500u;
    uint64_t             rng = 0xA5A5F0F011223344ull;
    tracking_alloc_ctx_t tctx;
    bsort_alloc_t        alloc = make_tracking_alloc(&tctx, 0u);
    char               (*pool)[64] = (char (*)[64])malloc(n * sizeof(*pool));
    const char         **arr       = (const char **)malloc(n * sizeof(const char *));
    const char         **ref       = (const char **)malloc(n * sizeof(const char *));
    ASSERT_TRUE(pool && arr && ref);

    for (size_t i = 0u; i < n; ++i) {
        uint64_t r = rng_next_u64(&rng);
        if (i % 199u == 0u) {
            arr[i] = NULL;
        } else if (i % 71u == 0u) {
            pool[i][0] = '\0';
            arr[i]     = pool[i];
        } else if (i < n / 3u) {
            /* Long shared prefix to exercise LCP skip */
            snprintf(pool[i], 64u, "https://boost.org/libs/sort/doc/%04u/%02u",
                     (unsigned int)(r % 200ull), (unsigned int)((r >> 16u) % 50ull));
            arr[i] = pool[i];
        } else {
            size_t slen = (size_t)(r % 28ull) + 1u;
            for (size_t k = 0u; k < slen; ++k) {
                pool[i][k] = (char)('a' + (rng_next_u64(&rng) % 26ull));
            }
            pool[i][slen] = '\0';
            arr[i]        = pool[i];
        }
    }

    memcpy(ref, arr, n * sizeof(const char *));
    bsort_pdqsort(ref, n, sizeof(const char *), bsort_cmp_cstr, NULL);
    ASSERT_EQ(bsort_spreadsort_cstr(arr, n, &alloc), BSORT_OK);
    ASSERT_TRUE(bsort_is_sorted(arr, n, sizeof(const char *), bsort_cmp_cstr, NULL));

    for (size_t i = 0u; i < n; ++i) {
        ASSERT_EQ(bsort_cmp_cstr(&arr[i], &ref[i], NULL), 0);
    }
    ASSERT_EQ(tctx.active_blocks, 0u);

    free(ref);
    free(arr);
    free(pool);

    /* Slice / embedded-NUL string key projection `bsort_spreadsort_by_str` */
    {
        static const char raw_blobs[6][8] = {
            { 'a', '\0', 'b', 'c', 0, 0, 0, 0 },
            { 'a', '\0', 'a', 'z', 0, 0, 0, 0 },
            { 'a', '\0', 0,   0,   0, 0, 0, 0 },
            { '\0', 'x', 0,   0,   0, 0, 0, 0 },
            { '\0', 'a', 0,   0,   0, 0, 0, 0 },
            { 'a', 'b',  'c', 0,   0, 0, 0, 0 }
        };
        static const size_t raw_lens[6] = { 4u, 4u, 2u, 2u, 2u, 3u };
        const size_t        m           = 1500u;
        slice_record_t     *srecs       = (slice_record_t *)malloc(m * sizeof(slice_record_t));
        ASSERT_TRUE(srecs != NULL);

        for (size_t i = 0u; i < m; ++i) {
            size_t pick  = (size_t)(rng_next_u64(&rng) % 7ull);
            srecs[i].tag = (int32_t)(rng_next_u64(&rng) % 40ull) - 20;
            if (pick == 6u) {
                srecs[i].ptr = NULL;
                srecs[i].len = 0u;
            } else {
                srecs[i].ptr = raw_blobs[pick];
                srecs[i].len = raw_lens[pick];
            }
        }

        ASSERT_EQ(
            bsort_spreadsort_by_str(
                srecs, m, sizeof(slice_record_t),
                slice_key_fn, NULL,
                slice_tie_cmp, NULL,
                &alloc),
            BSORT_OK);
        ASSERT_TRUE(bsort_is_sorted(srecs, m, sizeof(slice_record_t), slice_full_cmp, NULL));
        ASSERT_EQ(tctx.active_blocks, 0u);
        free(srecs);
    }
}

/* -------------------------------------------------------------------------
 * 4. Strict Stability & Multi-Threaded Parallel Sorts + OOM Tests
 * ------------------------------------------------------------------------- */
typedef struct stable_pair {
    int32_t  key;
    uint32_t seq; /* Original index `0 .. N - 1` */
} stable_pair_t;

static int cmp_stable_key_only(const void *a, const void *b, void *ctx) {
    const stable_pair_t *pa = (const stable_pair_t *)a;
    const stable_pair_t *pb = (const stable_pair_t *)b;
    (void)ctx;
    return (pa->key > pb->key) - (pa->key < pb->key);
}

static void assert_strictly_stable(const stable_pair_t *arr, size_t n, uint64_t expected_seq_sum) {
    uint64_t seq_sum = 0u;
    for (size_t i = 0u; i < n; ++i) {
        seq_sum += (uint64_t)arr[i].seq;
        if (i > 0u) {
            ASSERT_TRUE(arr[i - 1u].key <= arr[i].key);
            if (arr[i - 1u].key == arr[i].key) {
                ASSERT_TRUE(arr[i - 1u].seq < arr[i].seq);
            }
        }
    }
    ASSERT_EQ(seq_sum, expected_seq_sum);
}

static void test_spinsort_and_parallel_sorts(void) {
    const size_t         thread_counts[] = { 0u, 1u, 2u, 3u, 4u, 7u };
    const size_t         n               = 20000u;
    uint64_t             rng             = 0x9988776655443322ull;
    tracking_alloc_ctx_t tctx;
    bsort_alloc_t        alloc           = make_tracking_alloc(&tctx, 0u);
    stable_pair_t       *orig            = (stable_pair_t *)malloc(n * sizeof(stable_pair_t));
    stable_pair_t       *work            = (stable_pair_t *)malloc(n * sizeof(stable_pair_t));
    uint64_t             expected_sum    = ((uint64_t)(n - 1u) * (uint64_t)n) / 2ull;

    ASSERT_TRUE(orig && work);

    /* Heavy duplicate keys (`0..31`) to stress strict stability across all merge boundaries */
    for (size_t i = 0u; i < n; ++i) {
        orig[i].key = (int32_t)(rng_next_u64(&rng) % 32ull) - 16;
        orig[i].seq = (uint32_t)i;
    }

    /* 4a. `bsort_spinsort` on random duplicates, already-sorted, strictly-descending, & non-increasing */
    memcpy(work, orig, n * sizeof(stable_pair_t));
    ASSERT_EQ(bsort_spinsort(work, n, sizeof(stable_pair_t), cmp_stable_key_only, NULL, &alloc), BSORT_OK);
    assert_strictly_stable(work, n, expected_sum);
    ASSERT_EQ(tctx.active_blocks, 0u);

    /* Non-increasing WITH duplicate keys (critical stability trap if descending runs reversed naively!) */
    for (size_t i = 0u; i < 600u; ++i) {
        work[i].key = (int32_t)(300u - (i / 2u));
        work[i].seq = (uint32_t)i;
    }
    ASSERT_EQ(
        bsort_spinsort(work, 600u, sizeof(stable_pair_t), cmp_stable_key_only, NULL, &alloc),
        BSORT_OK);
    assert_strictly_stable(work, 600u, (599ull * 600ull) / 2ull);
    ASSERT_EQ(tctx.active_blocks, 0u);

    /* Strictly descending fast path (0 allocations!) */
    {
        tracking_alloc_ctx_t zero_ctx;
        bsort_alloc_t        zero_alloc = make_tracking_alloc(&zero_ctx, 1u); /* fails on 1st alloc! */
        for (size_t i = 0u; i < 500u; ++i) {
            work[i].key = (int32_t)(1000 - (int)i);
            work[i].seq = (uint32_t)i;
        }
        ASSERT_EQ(
            bsort_spinsort(work, 500u, sizeof(stable_pair_t), cmp_stable_key_only, NULL, &zero_alloc),
            BSORT_OK);
        assert_strictly_stable(work, 500u, (499ull * 500ull) / 2ull);
        ASSERT_EQ(zero_ctx.total_allocs, 0u);
    }

    /* 4b. `bsort_parallel_stable_sort` across thread counts 0, 1, 2, 3, 4, 7 */
    for (size_t ti = 0u; ti < sizeof(thread_counts) / sizeof(thread_counts[0]); ++ti) {
        size_t nt = thread_counts[ti];
        memcpy(work, orig, n * sizeof(stable_pair_t));
        ASSERT_EQ(
            bsort_parallel_stable_sort(
                work, n, sizeof(stable_pair_t), cmp_stable_key_only, NULL, nt, &alloc),
            BSORT_OK);
        assert_strictly_stable(work, n, expected_sum);
        ASSERT_EQ(tctx.active_blocks, 0u);
    }

    /* 4c. `bsort_block_indirect_sort` across thread counts 0, 1, 2, 3, 4, 7 (including > block_size!) */
    for (size_t ti = 0u; ti < sizeof(thread_counts) / sizeof(thread_counts[0]); ++ti) {
        size_t   nt      = thread_counts[ti];
        uint64_t seq_sum = 0u;
        memcpy(work, orig, n * sizeof(stable_pair_t));
        ASSERT_EQ(
            bsort_block_indirect_sort(
                work, n, sizeof(stable_pair_t), cmp_stable_key_only, NULL, nt, &alloc),
            BSORT_OK);
        ASSERT_TRUE(bsort_is_sorted(work, n, sizeof(stable_pair_t), cmp_stable_key_only, NULL));
        for (size_t i = 0u; i < n; ++i) {
            seq_sum += (uint64_t)work[i].seq;
        }
        /* Confirms multiset permutation integrity (no element lost or duplicated) */
        ASSERT_EQ(seq_sum, expected_sum);
        ASSERT_EQ(tctx.active_blocks, 0u);
    }

    /* 4d. Graceful OOM handling with failing custom `booster_alloc_t` */
    {
        tracking_alloc_ctx_t oom_ctx;
        bsort_alloc_t        oom_alloc = make_tracking_alloc(&oom_ctx, 1u);
        memcpy(work, orig, 1000u * sizeof(stable_pair_t));
        ASSERT_EQ(
            bsort_spinsort(work, 1000u, sizeof(stable_pair_t), cmp_stable_key_only, NULL, &oom_alloc),
            BSORT_ERR_OOM);
        ASSERT_EQ(oom_ctx.active_blocks, 0u);

        oom_alloc = make_tracking_alloc(&oom_ctx, 1u);
        ASSERT_EQ(
            bsort_parallel_stable_sort(
                work, 1000u, sizeof(stable_pair_t), cmp_stable_key_only, NULL, 4u, &oom_alloc),
            BSORT_ERR_OOM);
        ASSERT_EQ(oom_ctx.active_blocks, 0u);

        oom_alloc = make_tracking_alloc(&oom_ctx, 1u);
        ASSERT_EQ(
            bsort_block_indirect_sort(
                work, 1000u, sizeof(stable_pair_t), cmp_stable_key_only, NULL, 4u, &oom_alloc),
            BSORT_ERR_OOM);
        ASSERT_EQ(oom_ctx.active_blocks, 0u);

        oom_alloc = make_tracking_alloc(&oom_ctx, 2u); /* fail 2nd allocation inside ws_init */
        {
            int32_t tmp_i32[256];
            for (size_t i = 0u; i < 256u; ++i) {
                tmp_i32[i] = (int32_t)(256u - i);
            }
            ASSERT_EQ(bsort_spreadsort_i32(tmp_i32, 256u, &oom_alloc), BSORT_ERR_OOM);
            ASSERT_EQ(oom_ctx.active_blocks, 0u);
        }
    }

    free(work);
    free(orig);
}

int main(void) {
    printf("Running bsort test suite...\n");
    RUN_TEST(test_comparators_and_validation);
    RUN_TEST(test_pdqsort_patterns_and_typed);
    RUN_TEST(test_integer_and_float_spreadsort);
    RUN_TEST(test_string_spreadsort);
    RUN_TEST(test_spinsort_and_parallel_sorts);
    printf("All %zu test groups (%zu assertions) passed!\n", g_tests_run, g_assertions);
    return 0;
}
