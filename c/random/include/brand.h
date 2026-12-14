#ifndef BRAND_H
#define BRAND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef BRAND_API
#  if defined(BRAND_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BRAND_API static __attribute__((unused))
#    else
#      define BRAND_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BRAND_SHARED_BUILD)
#      define BRAND_API __declspec(dllexport)
#    elif defined(BRAND_SHARED)
#      define BRAND_API __declspec(dllimport)
#    else
#      define BRAND_API
#    endif
#  elif defined(BRAND_SHARED_BUILD) && (defined(__GNUC__) || defined(__clang__))
#    define BRAND_API __attribute__((visibility("default")))
#  else
#    define BRAND_API
#  endif
#endif

/* --- Explicit-State PRNG Engines (Zero Global rand() State) --- */

/* Sebastiano Vigna's SplitMix64 (64-bit seeder & fast stream) */
typedef struct brand_splitmix64_t {
    uint64_t state;
} brand_splitmix64_t;

/* David Blackman & Sebastiano Vigna's xoshiro256** 1.0 (256-bit state, 64-bit output) */
typedef struct brand_xoshiro256ss_t {
    uint64_t s[4];
} brand_xoshiro256ss_t;

/* Melissa O'Neill's PCG-XSH-RR 64/32 (pcg32: 64-bit state + 63-bit stream selector, 32-bit output) */
typedef struct brand_pcg32_t {
    uint64_t state;
    uint64_t inc;
} brand_pcg32_t;

/* Zero-allocation polymorphic 64-bit uniform random bit generator view */
typedef struct brand_rng_t {
    uint64_t (*next_u64)(void *ctx);
    void      *ctx;
} brand_rng_t;

/* Stateful Marsaglia Polar normal (Gaussian) distribution (thread-safe per instance) */
typedef struct brand_normal_t {
    double mean;
    double stddev;
    double spare;
    bool   has_spare;
} brand_normal_t;

/* Streaming Algorithm L reservoir sampler (O(k * (1 + log(N/k))) PRNG draws, caller buffer) */
typedef struct brand_reservoir_t {
    void       *buf;
    size_t      capacity_k;
    size_t      elem_size;
    size_t      seen;
    size_t      next_pick;
    double      w;
    brand_rng_t rng;
} brand_reservoir_t;

/* --- OS Entropy Helper --- */

BRAND_API int brand_os_entropy(void *out, size_t len);

/* --- SplitMix64 --- */

BRAND_API void        brand_splitmix64_seed(brand_splitmix64_t *rng, uint64_t seed);
BRAND_API uint64_t    brand_splitmix64_next(brand_splitmix64_t *rng);
BRAND_API brand_rng_t brand_rng_from_splitmix64(brand_splitmix64_t *rng);

/* --- xoshiro256** --- */

BRAND_API void        brand_xoshiro256ss_seed(brand_xoshiro256ss_t *rng, uint64_t seed);
BRAND_API bool        brand_xoshiro256ss_seed_state(brand_xoshiro256ss_t *rng, const uint64_t state[4]);
BRAND_API int         brand_xoshiro256ss_seed_os(brand_xoshiro256ss_t *rng);
BRAND_API uint64_t    brand_xoshiro256ss_next(brand_xoshiro256ss_t *rng);
/* Advances state by 2^128 calls (produces 2^128 non-overlapping substreams) */
BRAND_API void        brand_xoshiro256ss_jump(brand_xoshiro256ss_t *rng);
/* Advances state by 2^192 calls (produces 2^64 non-overlapping distributed streams) */
BRAND_API void        brand_xoshiro256ss_long_jump(brand_xoshiro256ss_t *rng);
BRAND_API brand_rng_t brand_rng_from_xoshiro(brand_xoshiro256ss_t *rng);

/* --- PCG32 (PCG-XSH-RR 64/32) --- */

BRAND_API void        brand_pcg32_seed(brand_pcg32_t *rng, uint64_t initstate, uint64_t initseq);
BRAND_API int         brand_pcg32_seed_os(brand_pcg32_t *rng);
BRAND_API uint32_t    brand_pcg32_next(brand_pcg32_t *rng);
BRAND_API uint64_t    brand_pcg32_next64(brand_pcg32_t *rng);
/* O(log delta) jump-ahead / rewind (wrapping mod 2^64) */
BRAND_API void        brand_pcg32_advance(brand_pcg32_t *rng, uint64_t delta);
BRAND_API brand_rng_t brand_rng_from_pcg32(brand_pcg32_t *rng);

/* --- Distributions (Boost.Random equivalents) --- */

/* Unbiased uniform integer in [0, bound) (returns 0 if bound <= 1) */
BRAND_API uint64_t brand_uniform_u64_bound(brand_rng_t rng, uint64_t bound);
/* Unbiased uniform integer in inclusive [min_val, max_val] */
BRAND_API uint64_t brand_uniform_u64(brand_rng_t rng, uint64_t min_val, uint64_t max_val);
BRAND_API int64_t  brand_uniform_i64(brand_rng_t rng, int64_t min_val, int64_t max_val);

/* 53-bit uniform IEEE-754 double in [0.0, 1.0) and [min_val, max_val) */
BRAND_API double   brand_uniform_f64_01(brand_rng_t rng);
BRAND_API double   brand_uniform_f64(brand_rng_t rng, double min_val, double max_val);

/* Normal / Gaussian N(mean, stddev^2) */
BRAND_API void     brand_normal_init(brand_normal_t *dist, double mean, double stddev);
BRAND_API void     brand_normal_reset(brand_normal_t *dist);
BRAND_API double   brand_normal_sample(brand_normal_t *dist, brand_rng_t rng);
BRAND_API double   brand_normal_oneshot(brand_rng_t rng, double mean, double stddev);

/* Bernoulli(p), Exponential(lambda), and Weighted Discrete index in [0, count) */
BRAND_API bool     brand_bernoulli(brand_rng_t rng, double p);
BRAND_API double   brand_exponential(brand_rng_t rng, double lambda);
BRAND_API size_t   brand_discrete_sample(brand_rng_t rng, const double *weights, size_t count);

/* --- Fisher-Yates Shuffle & Algorithm L Reservoir Sampling --- */

BRAND_API void   brand_shuffle(void *base, size_t count, size_t elem_size, brand_rng_t rng);

BRAND_API void   brand_reservoir_init(brand_reservoir_t *res,
                                      void *buf,
                                      size_t capacity_k,
                                      size_t elem_size,
                                      brand_rng_t rng);
/* Push one streamed item into the reservoir; returns true if accepted into reservoir */
BRAND_API bool   brand_reservoir_push(brand_reservoir_t *res, const void *elem);
/* Current number of elements stored in `res->buf` (min(seen, capacity_k)) */
BRAND_API size_t brand_reservoir_count(const brand_reservoir_t *res);

/* One-shot reservoir sample of `k` elements from `src[0..n)` into `dst_buf[0..min(k,n))` */
BRAND_API size_t brand_reservoir_sample_array(const void *src,
                                              size_t n,
                                              void *dst_buf,
                                              size_t k,
                                              size_t elem_size,
                                              brand_rng_t rng);

#ifdef __cplusplus
}
#endif

#endif /* BRAND_H */
