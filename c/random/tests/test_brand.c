#ifdef USE_SINGLE_HEADER
#  define BRAND_HEADER_ONLY
#  include "brand.h"
#else
#  include "brand.h"
#endif

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static int g_checks = 0;
static int g_failed = 0;

#define CHECK(expr)                                                            \
    do {                                                                       \
        g_checks++;                                                            \
        if (!(expr)) {                                                         \
            g_failed++;                                                        \
            fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #expr);  \
        }                                                                      \
    } while (0)

static void test_prng_reference_vectors_and_jumps(void) {
    /* SplitMix64 exact reference vectors for seed 0x123456789ABCDEF0 */
    brand_splitmix64_t sm;
    brand_splitmix64_seed(&sm, 0x123456789ABCDEF0ULL);
    CHECK(brand_splitmix64_next(&sm) == 0x161922c645ce50e8ULL);
    CHECK(brand_splitmix64_next(&sm) == 0xad760cafa1697b60ULL);
    CHECK(brand_splitmix64_next(&sm) == 0x3501ff44902ca50dULL);
    CHECK(brand_splitmix64_next(&sm) == 0x417cb9a826d831dfULL);

    /* xoshiro256** 1.0 exact reference vectors seeded from SplitMix64(0x123456789ABCDEF0) */
    brand_xoshiro256ss_t xo;
    brand_xoshiro256ss_seed(&xo, 0x123456789ABCDEF0ULL);
    CHECK(brand_xoshiro256ss_next(&xo) == 0xe01d6fafc557f1b9ULL);
    CHECK(brand_xoshiro256ss_next(&xo) == 0xbd627ebe4406b404ULL);
    CHECK(brand_xoshiro256ss_next(&xo) == 0x2c23132b578b57dbULL);
    CHECK(brand_xoshiro256ss_next(&xo) == 0x2e8b319d4d1f276aULL);

    /* Reject all-zero state in xoshiro256** */
    const uint64_t zero_state[4] = {0ULL, 0ULL, 0ULL, 0ULL};
    CHECK(!brand_xoshiro256ss_seed_state(&xo, zero_state));

    /* Verify jump() & long_jump() determinism and commutativity:
     * jump(next(s)) must equal next(jump(s)) because both are powers of the linear transition T! */
    brand_xoshiro256ss_t j1, j2;
    brand_xoshiro256ss_seed(&j1, 777ULL);
    brand_xoshiro256ss_seed(&j2, 777ULL);
    (void)brand_xoshiro256ss_next(&j1);
    brand_xoshiro256ss_jump(&j1);

    brand_xoshiro256ss_jump(&j2);
    (void)brand_xoshiro256ss_next(&j2);
    CHECK(brand_xoshiro256ss_next(&j1) == brand_xoshiro256ss_next(&j2));

    brand_xoshiro256ss_seed(&j1, 888ULL);
    brand_xoshiro256ss_seed(&j2, 888ULL);
    (void)brand_xoshiro256ss_next(&j1);
    brand_xoshiro256ss_long_jump(&j1);

    brand_xoshiro256ss_long_jump(&j2);
    (void)brand_xoshiro256ss_next(&j2);
    CHECK(brand_xoshiro256ss_next(&j1) == brand_xoshiro256ss_next(&j2));

    /* Melissa O'Neill's published PCG32 reference vectors for pcg32_srandom_r(42, 54) */
    brand_pcg32_t pcg;
    brand_pcg32_seed(&pcg, 42ULL, 54ULL);
    CHECK(brand_pcg32_next(&pcg) == 0xa15c02b7u);
    CHECK(brand_pcg32_next(&pcg) == 0x7b47f409u);
    CHECK(brand_pcg32_next(&pcg) == 0xba1d3330u);
    CHECK(brand_pcg32_next(&pcg) == 0x83d2f293u);
    CHECK(brand_pcg32_next(&pcg) == 0xbfa4784bu);
    CHECK(brand_pcg32_next(&pcg) == 0xcbed606eu);

    /* PCG32 O(log N) jump-ahead & modular rewind */
    brand_pcg32_t p_step, p_jump;
    brand_pcg32_seed(&p_step, 42ULL, 54ULL);
    brand_pcg32_seed(&p_jump, 42ULL, 54ULL);
    for (size_t i = 0; i < 1000u; ++i) {
        (void)brand_pcg32_next(&p_step);
    }
    brand_pcg32_advance(&p_jump, 1000ULL);
    CHECK(p_step.state == p_jump.state);
    CHECK(brand_pcg32_next(&p_step) == brand_pcg32_next(&p_jump));

    /* Rewind 1001 steps back to initial state after seed(42, 54) */
    brand_pcg32_advance(&p_jump, 0ULL - 1001ULL);
    CHECK(brand_pcg32_next(&p_jump) == 0xa15c02b7u);

    /* OS entropy seeding */
    CHECK(brand_xoshiro256ss_seed_os(&xo) == 0);
    CHECK(brand_pcg32_seed_os(&pcg) == 0);
}

static void test_distributions(void) {
    brand_xoshiro256ss_t xo;
    brand_xoshiro256ss_seed(&xo, 20261214ULL);
    brand_rng_t rng = brand_rng_from_xoshiro(&xo);

    /* Unbiased uniform integer bounds & chi-squared uniformity over 7 buckets */
    size_t counts[7] = {0};
    const size_t n_trials = 70000u;
    for (size_t i = 0; i < n_trials; ++i) {
        uint64_t v = brand_uniform_u64_bound(rng, 7ULL);
        CHECK(v < 7ULL);
        counts[v]++;
    }
    for (size_t b = 0; b < 7u; ++b) {
        /* Expected = 10000, stddev = sqrt(10000 * 6/7) ~= 92.6; +/- 500 is >5.4 sigma */
        CHECK(counts[b] > 9500u && counts[b] < 10500u);
    }

    /* Signed int64 range including negative bounds and full INT64_MIN..INT64_MAX */
    for (size_t i = 0; i < 500u; ++i) {
        int64_t sv = brand_uniform_i64(rng, -10, 10);
        CHECK(sv >= -10 && sv <= 10);
    }
    int64_t full_i64 = brand_uniform_i64(rng, INT64_MIN, INT64_MAX);
    (void)full_i64;
    CHECK(brand_uniform_u64(rng, 42ULL, 42ULL) == 42ULL);

    /* Uniform double [0, 1) and [-5.0, 5.0) */
    double f_sum = 0.0;
    for (size_t i = 0; i < 20000u; ++i) {
        double u = brand_uniform_f64_01(rng);
        CHECK(u >= 0.0 && u < 1.0);
        f_sum += u;

        double r = brand_uniform_f64(rng, -5.0, 5.0);
        CHECK(r >= -5.0 && r < 5.0);
    }
    double f_mean = f_sum / 20000.0;
    CHECK(fabs(f_mean - 0.5) < 0.015);

    /* Normal / Gaussian N(mean = 10.0, stddev = 2.5) empirical mean & variance */
    brand_normal_t norm;
    brand_normal_init(&norm, 10.0, 2.5);
    const size_t n_norm = 50000u;
    double sum = 0.0;
    double sum_sq = 0.0;
    for (size_t i = 0; i < n_norm; ++i) {
        double x = brand_normal_sample(&norm, rng);
        sum += x;
        sum_sq += x * x;
    }
    double emp_mean = sum / (double)n_norm;
    double emp_var  = (sum_sq / (double)n_norm) - (emp_mean * emp_mean);
    CHECK(fabs(emp_mean - 10.0) < 0.05);
    CHECK(fabs(emp_var - 6.25) < 0.15); /* 2.5^2 == 6.25 */

    brand_normal_reset(&norm);
    CHECK(!norm.has_spare);
    double os_val = brand_normal_oneshot(rng, 0.0, 1.0);
    CHECK(isfinite(os_val));

    /* Bernoulli(0.3), Exponential(2.0), and Discrete({1, 2, 7}) */
    size_t bern_true = 0u;
    double exp_sum = 0.0;
    size_t disc_counts[3] = {0};
    const double weights[3] = {1.0, 2.0, 7.0};

    for (size_t i = 0; i < 20000u; ++i) {
        if (brand_bernoulli(rng, 0.3)) {
            bern_true++;
        }
        double e = brand_exponential(rng, 2.0);
        CHECK(e >= 0.0);
        exp_sum += e;

        size_t idx = brand_discrete_sample(rng, weights, 3u);
        CHECK(idx < 3u);
        disc_counts[idx]++;
    }
    CHECK(fabs(((double)bern_true / 20000.0) - 0.3) < 0.015);
    CHECK(fabs((exp_sum / 20000.0) - 0.5) < 0.025); /* E[Exp(2)] = 1/2 */
    CHECK(fabs(((double)disc_counts[2] / 20000.0) - 0.7) < 0.02);
}

static void test_shuffle_and_reservoir_sampling(void) {
    brand_pcg32_t pcg;
    brand_pcg32_seed(&pcg, 99991ULL, 7ULL);
    brand_rng_t rng = brand_rng_from_pcg32(&pcg);

    /* Fisher-Yates shuffle preserves exact permutation set and distributes positions uniformly */
    uint32_t deck[52];
    for (uint32_t i = 0; i < 52u; ++i) {
        deck[i] = i;
    }
    brand_shuffle(deck, 52u, sizeof(uint32_t), rng);

    bool seen[52] = {false};
    size_t moved = 0u;
    for (uint32_t i = 0; i < 52u; ++i) {
        CHECK(deck[i] < 52u && !seen[deck[i]]);
        seen[deck[i]] = true;
        if (deck[i] != i) {
            moved++;
        }
    }
    CHECK(moved > 40u);

    /* Bit-for-bit equivalence between streaming brand_reservoir_push and batch brand_reservoir_sample_array */
    uint32_t stream_data[5000];
    for (uint32_t i = 0; i < 5000u; ++i) {
        stream_data[i] = i + 1000u;
    }

    brand_xoshiro256ss_t r_stream, r_batch;
    brand_xoshiro256ss_seed(&r_stream, 0xABCDEF0123456789ULL);
    brand_xoshiro256ss_seed(&r_batch,  0xABCDEF0123456789ULL);

    uint32_t res_stream_buf[16] = {0};
    uint32_t res_batch_buf[16]  = {0};

    brand_reservoir_t res;
    brand_reservoir_init(&res, res_stream_buf, 16u, sizeof(uint32_t), brand_rng_from_xoshiro(&r_stream));
    for (size_t i = 0; i < 5000u; ++i) {
        (void)brand_reservoir_push(&res, &stream_data[i]);
    }
    CHECK(brand_reservoir_count(&res) == 16u);

    size_t got = brand_reservoir_sample_array(
        stream_data, 5000u, res_batch_buf, 16u, sizeof(uint32_t), brand_rng_from_xoshiro(&r_batch));
    CHECK(got == 16u);
    CHECK(memcmp(res_stream_buf, res_batch_buf, sizeof(res_stream_buf)) == 0);

    /* Statistical uniformity of Algorithm L Reservoir Sampling:
     * Sample k = 4 items from N = 16 items across 32,000 trials.
     * Exact inclusion probability for every item 0..15 is 4/16 = 0.25 -> expected count = 8000! */
    const uint32_t pop[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
    size_t freq[16] = {0};
    const size_t trials = 32000u;

    for (size_t t = 0; t < trials; ++t) {
        uint32_t sample[4];
        brand_reservoir_t rt;
        brand_reservoir_init(&rt, sample, 4u, sizeof(uint32_t), rng);
        for (size_t i = 0; i < 16u; ++i) {
            (void)brand_reservoir_push(&rt, &pop[i]);
        }
        /* Also ensure all 4 chosen elements in a trial are distinct */
        for (size_t a = 0; a < 4u; ++a) {
            CHECK(sample[a] < 16u);
            freq[sample[a]]++;
            for (size_t b = a + 1u; b < 4u; ++b) {
                CHECK(sample[a] != sample[b]);
            }
        }
    }

    for (size_t i = 0; i < 16u; ++i) {
        /* Expected = 8000, stddev = sqrt(32000 * 0.25 * 0.75) ~= 77.5; +/- 450 is ~5.8 sigma */
        CHECK(freq[i] > 7550u && freq[i] < 8450u);
    }
}

int main(void) {
    test_prng_reference_vectors_and_jumps();
    test_distributions();
    test_shuffle_and_reservoir_sampling();

    if (g_failed != 0) {
        fprintf(stderr, "FAILED: %d/%d assertions failed.\n", g_failed, g_checks);
        return 1;
    }
    printf("OK: %d/%d assertions passed.\n", g_checks, g_checks);
    return 0;
}
