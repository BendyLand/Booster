/*
 * single_header/brand.h - Single-Header Pure C11 Boost.Random Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -lm):
 *     In ONE .c file before including this header:
 *       #define BRAND_IMPLEMENTATION
 *       #include "brand.h"
 *     In all other files:
 *       #include "brand.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -lm):
 *       #define BRAND_HEADER_ONLY
 *       #include "brand.h"
 */
#ifdef BRAND_HEADER_ONLY
#  ifndef BRAND_STATIC
#    define BRAND_STATIC
#  endif
#  ifndef BRAND_IMPLEMENTATION
#    define BRAND_IMPLEMENTATION
#  endif
#endif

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

#ifdef BRAND_IMPLEMENTATION
#ifndef BRAND_IMPLEMENTATION_INCLUDED
#define BRAND_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BRAND_AMALGAMATED 1

/* --- Begin brand_internal.h --- */
#ifndef BRAND_INTERNAL_H
#define BRAND_INTERNAL_H


#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static inline uint64_t brand_rotl64(uint64_t x, unsigned int k) {
    return (x << k) | (x >> (64u - k));
}

/* Open-interval uniform double in (0.0, 1.0) strictly excluding 0.0 and 1.0 (for log) */
static inline double brand_uniform_open01(brand_rng_t rng) {
    /* Map 53-bit integer in [0, 2^53 - 1] to ((k + 0.5) / 2^53) in (0, 1) */
    uint64_t u53 = rng.next_u64(rng.ctx) >> 11;
    return ((double)u53 + 0.5) * (1.0 / 9007199254740992.0);
}

static inline void brand_memswap(uint8_t *a, uint8_t *b, size_t n) {
    if (a == b) {
        return;
    }
    uint8_t tmp[64];
    while (n >= sizeof(tmp)) {
        memcpy(tmp, a, sizeof(tmp));
        memcpy(a, b, sizeof(tmp));
        memcpy(b, tmp, sizeof(tmp));
        a += sizeof(tmp);
        b += sizeof(tmp);
        n -= sizeof(tmp);
    }
    if (n > 0u) {
        memcpy(tmp, a, n);
        memcpy(a, b, n);
        memcpy(b, tmp, n);
    }
}

#endif /* BRAND_INTERNAL_H */
/* --- End brand_internal.h --- */

/* --- Begin brand.c --- */
/* --- OS Entropy Helper --- */

BRAND_API int brand_os_entropy(void *out, size_t len) {
    if (!out && len > 0u) {
        return -1;
    }
    if (len == 0u) {
        return 0;
    }
    FILE *fp = fopen("/dev/urandom", "rb");
    if (!fp) {
        return -1;
    }
    size_t got = fread(out, 1u, len, fp);
    fclose(fp);
    return (got == len) ? 0 : -1;
}

/* --- SplitMix64 --- */

BRAND_API void brand_splitmix64_seed(brand_splitmix64_t *rng, uint64_t seed) {
    if (!rng) {
        return;
    }
    rng->state = seed;
}

BRAND_API uint64_t brand_splitmix64_next(brand_splitmix64_t *rng) {
    uint64_t z = (rng->state += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

static uint64_t brand_splitmix64_vtable_next(void *ctx) {
    return brand_splitmix64_next((brand_splitmix64_t *)ctx);
}

BRAND_API brand_rng_t brand_rng_from_splitmix64(brand_splitmix64_t *rng) {
    brand_rng_t view;
    view.next_u64 = brand_splitmix64_vtable_next;
    view.ctx      = rng;
    return view;
}

/* --- xoshiro256** 1.0 --- */

BRAND_API void brand_xoshiro256ss_seed(brand_xoshiro256ss_t *rng, uint64_t seed) {
    if (!rng) {
        return;
    }
    brand_splitmix64_t sm;
    brand_splitmix64_seed(&sm, seed);
    rng->s[0] = brand_splitmix64_next(&sm);
    rng->s[1] = brand_splitmix64_next(&sm);
    rng->s[2] = brand_splitmix64_next(&sm);
    rng->s[3] = brand_splitmix64_next(&sm);
}

BRAND_API bool brand_xoshiro256ss_seed_state(brand_xoshiro256ss_t *rng, const uint64_t state[4]) {
    if (!rng || !state) {
        return false;
    }
    if ((state[0] | state[1] | state[2] | state[3]) == 0ULL) {
        return false; /* All-zero state is invalid for xoshiro */
    }
    memcpy(rng->s, state, sizeof(rng->s));
    return true;
}

BRAND_API int brand_xoshiro256ss_seed_os(brand_xoshiro256ss_t *rng) {
    if (!rng) {
        return -1;
    }
    for (int attempt = 0; attempt < 4; ++attempt) {
        if (brand_os_entropy(rng->s, sizeof(rng->s)) != 0) {
            return -1;
        }
        if ((rng->s[0] | rng->s[1] | rng->s[2] | rng->s[3]) != 0ULL) {
            return 0;
        }
    }
    return -1;
}

BRAND_API uint64_t brand_xoshiro256ss_next(brand_xoshiro256ss_t *rng) {
    const uint64_t result = brand_rotl64(rng->s[1] * 5ULL, 7u) * 9ULL;
    const uint64_t t      = rng->s[1] << 17;

    rng->s[2] ^= rng->s[0];
    rng->s[3] ^= rng->s[1];
    rng->s[1] ^= rng->s[2];
    rng->s[0] ^= rng->s[3];
    rng->s[2] ^= t;
    rng->s[3]  = brand_rotl64(rng->s[3], 45u);
    return result;
}

static void brand_xoshiro256ss_apply_jump(brand_xoshiro256ss_t *rng, const uint64_t poly[4]) {
    uint64_t s0 = 0ULL;
    uint64_t s1 = 0ULL;
    uint64_t s2 = 0ULL;
    uint64_t s3 = 0ULL;

    for (size_t i = 0; i < 4u; ++i) {
        for (unsigned int b = 0; b < 64u; ++b) {
            if ((poly[i] & (1ULL << b)) != 0ULL) {
                s0 ^= rng->s[0];
                s1 ^= rng->s[1];
                s2 ^= rng->s[2];
                s3 ^= rng->s[3];
            }
            (void)brand_xoshiro256ss_next(rng);
        }
    }
    rng->s[0] = s0;
    rng->s[1] = s1;
    rng->s[2] = s2;
    rng->s[3] = s3;
}

BRAND_API void brand_xoshiro256ss_jump(brand_xoshiro256ss_t *rng) {
    static const uint64_t k_jump[4] = {
        0x180ec6d33cfd0abaULL, 0xd5a61266f0c9392cULL,
        0xa9582618e03fc9aaULL, 0x39abdc4529b1661cULL
    };
    if (!rng) {
        return;
    }
    brand_xoshiro256ss_apply_jump(rng, k_jump);
}

BRAND_API void brand_xoshiro256ss_long_jump(brand_xoshiro256ss_t *rng) {
    static const uint64_t k_long_jump[4] = {
        0x76e15d3efefdcbbfULL, 0xc5004e441c522fb3ULL,
        0x77710069854ee241ULL, 0x39109bb02acbe635ULL
    };
    if (!rng) {
        return;
    }
    brand_xoshiro256ss_apply_jump(rng, k_long_jump);
}

static uint64_t brand_xoshiro_vtable_next(void *ctx) {
    return brand_xoshiro256ss_next((brand_xoshiro256ss_t *)ctx);
}

BRAND_API brand_rng_t brand_rng_from_xoshiro(brand_xoshiro256ss_t *rng) {
    brand_rng_t view;
    view.next_u64 = brand_xoshiro_vtable_next;
    view.ctx      = rng;
    return view;
}

/* --- PCG32 (PCG-XSH-RR 64/32) --- */

#define BRAND_PCG32_MULT 6364136223846793005ULL

BRAND_API uint32_t brand_pcg32_next(brand_pcg32_t *rng) {
    uint64_t oldstate = rng->state;
    rng->state = oldstate * BRAND_PCG32_MULT + rng->inc;
    uint32_t xorshifted = (uint32_t)(((oldstate >> 18u) ^ oldstate) >> 27u);
    uint32_t rot = (uint32_t)(oldstate >> 59u);
    return (xorshifted >> rot) | (xorshifted << ((0u - rot) & 31u));
}

BRAND_API uint64_t brand_pcg32_next64(brand_pcg32_t *rng) {
    uint64_t hi = (uint64_t)brand_pcg32_next(rng);
    uint64_t lo = (uint64_t)brand_pcg32_next(rng);
    return (hi << 32) | lo;
}

BRAND_API void brand_pcg32_seed(brand_pcg32_t *rng, uint64_t initstate, uint64_t initseq) {
    if (!rng) {
        return;
    }
    rng->state = 0ULL;
    rng->inc   = (initseq << 1u) | 1ULL;
    (void)brand_pcg32_next(rng);
    rng->state += initstate;
    (void)brand_pcg32_next(rng);
}

BRAND_API int brand_pcg32_seed_os(brand_pcg32_t *rng) {
    if (!rng) {
        return -1;
    }
    uint64_t seeds[2];
    if (brand_os_entropy(seeds, sizeof(seeds)) != 0) {
        return -1;
    }
    brand_pcg32_seed(rng, seeds[0], seeds[1]);
    return 0;
}

/* Brown's O(log delta) LCG jump-ahead algorithm */
BRAND_API void brand_pcg32_advance(brand_pcg32_t *rng, uint64_t delta) {
    if (!rng) {
        return;
    }
    uint64_t cur_mult = BRAND_PCG32_MULT;
    uint64_t cur_plus = rng->inc;
    uint64_t acc_mult = 1ULL;
    uint64_t acc_plus = 0ULL;

    while (delta > 0ULL) {
        if ((delta & 1ULL) != 0ULL) {
            acc_mult *= cur_mult;
            acc_plus  = acc_plus * cur_mult + cur_plus;
        }
        cur_plus = (cur_mult + 1ULL) * cur_plus;
        cur_mult *= cur_mult;
        delta >>= 1;
    }
    rng->state = acc_mult * rng->state + acc_plus;
}

static uint64_t brand_pcg32_vtable_next(void *ctx) {
    return brand_pcg32_next64((brand_pcg32_t *)ctx);
}

BRAND_API brand_rng_t brand_rng_from_pcg32(brand_pcg32_t *rng) {
    brand_rng_t view;
    view.next_u64 = brand_pcg32_vtable_next;
    view.ctx      = rng;
    return view;
}

/* --- Distributions --- */

BRAND_API uint64_t brand_uniform_u64_bound(brand_rng_t rng, uint64_t bound) {
    if (bound <= 1ULL) {
        return 0ULL;
    }
    /* threshold = (2^64) % bound via unsigned modular negation */
    uint64_t threshold = (0ULL - bound) % bound;
    for (;;) {
        uint64_t r = rng.next_u64(rng.ctx);
        if (r >= threshold) {
            return r % bound;
        }
    }
}

BRAND_API uint64_t brand_uniform_u64(brand_rng_t rng, uint64_t min_val, uint64_t max_val) {
    if (min_val >= max_val) {
        return min_val;
    }
    uint64_t span = max_val - min_val;
    if (span == UINT64_MAX) {
        return rng.next_u64(rng.ctx);
    }
    return min_val + brand_uniform_u64_bound(rng, span + 1ULL);
}

BRAND_API int64_t brand_uniform_i64(brand_rng_t rng, int64_t min_val, int64_t max_val) {
    if (min_val >= max_val) {
        return min_val;
    }
    /* Map signed int64_t monotonically to unsigned uint64_t by flipping sign bit */
    const uint64_t sign_flip = 1ULL << 63;
    uint64_t u_min = (uint64_t)min_val ^ sign_flip;
    uint64_t u_max = (uint64_t)max_val ^ sign_flip;
    uint64_t u_res = brand_uniform_u64(rng, u_min, u_max) ^ sign_flip;
    int64_t out;
    memcpy(&out, &u_res, sizeof(out));
    return out;
}

BRAND_API double brand_uniform_f64_01(brand_rng_t rng) {
    return (double)(rng.next_u64(rng.ctx) >> 11) * (1.0 / 9007199254740992.0);
}

BRAND_API double brand_uniform_f64(brand_rng_t rng, double min_val, double max_val) {
    if (min_val >= max_val) {
        return min_val;
    }
    double u = brand_uniform_f64_01(rng);
    double r = min_val + (max_val - min_val) * u;
    return (r >= max_val) ? min_val : r;
}

BRAND_API void brand_normal_init(brand_normal_t *dist, double mean, double stddev) {
    if (!dist) {
        return;
    }
    dist->mean      = mean;
    dist->stddev    = stddev;
    dist->spare     = 0.0;
    dist->has_spare = false;
}

BRAND_API void brand_normal_reset(brand_normal_t *dist) {
    if (!dist) {
        return;
    }
    dist->spare     = 0.0;
    dist->has_spare = false;
}

/* Marsaglia Polar method generating pairs of independent N(0, 1) variates */
BRAND_API double brand_normal_sample(brand_normal_t *dist, brand_rng_t rng) {
    if (!dist) {
        return 0.0;
    }
    if (dist->has_spare) {
        dist->has_spare = false;
        return dist->mean + dist->stddev * dist->spare;
    }

    double u, v, s;
    do {
        u = 2.0 * brand_uniform_f64_01(rng) - 1.0;
        v = 2.0 * brand_uniform_f64_01(rng) - 1.0;
        s = u * u + v * v;
    } while (s >= 1.0 || s == 0.0);

    double mul = sqrt(-2.0 * log(s) / s);
    dist->spare     = v * mul;
    dist->has_spare = true;
    return dist->mean + dist->stddev * (u * mul);
}

BRAND_API double brand_normal_oneshot(brand_rng_t rng, double mean, double stddev) {
    brand_normal_t tmp;
    brand_normal_init(&tmp, mean, stddev);
    return brand_normal_sample(&tmp, rng);
}

BRAND_API bool brand_bernoulli(brand_rng_t rng, double p) {
    if (p <= 0.0) {
        return false;
    }
    if (p >= 1.0) {
        return true;
    }
    return brand_uniform_f64_01(rng) < p;
}

BRAND_API double brand_exponential(brand_rng_t rng, double lambda) {
    if (lambda <= 0.0) {
        return 0.0;
    }
    return -log(brand_uniform_open01(rng)) / lambda;
}

BRAND_API size_t brand_discrete_sample(brand_rng_t rng, const double *weights, size_t count) {
    if (!weights || count == 0u) {
        return 0u;
    }
    double total = 0.0;
    for (size_t i = 0; i < count; ++i) {
        if (weights[i] > 0.0) {
            total += weights[i];
        }
    }
    if (total <= 0.0) {
        return (size_t)brand_uniform_u64_bound(rng, (uint64_t)count);
    }
    double target = brand_uniform_f64_01(rng) * total;
    double acc    = 0.0;
    size_t last_positive = 0u;
    for (size_t i = 0; i < count; ++i) {
        if (weights[i] > 0.0) {
            last_positive = i;
            acc += weights[i];
            if (target < acc) {
                return i;
            }
        }
    }
    return last_positive;
}

/* --- Fisher-Yates Shuffle & Li's Algorithm L Reservoir Sampling --- */

BRAND_API void brand_shuffle(void *base, size_t count, size_t elem_size, brand_rng_t rng) {
    if (!base || count <= 1u || elem_size == 0u) {
        return;
    }
    uint8_t *bytes = (uint8_t *)base;
    for (size_t i = count - 1u; i > 0u; --i) {
        size_t j = (size_t)brand_uniform_u64_bound(rng, (uint64_t)(i + 1u));
        brand_memswap(bytes + i * elem_size, bytes + j * elem_size, elem_size);
    }
}

static void brand_reservoir_advance_jump(brand_reservoir_t *res) {
    double denom = log(1.0 - res->w);
    if (denom >= 0.0) {
        res->next_pick = SIZE_MAX;
        return;
    }
    double skip_f = floor(log(brand_uniform_open01(res->rng)) / denom);
    if (!(skip_f >= 0.0) || skip_f >= (double)(SIZE_MAX - res->seen - 1u)) {
        res->next_pick = SIZE_MAX;
        return;
    }
    res->next_pick = res->seen + 1u + (size_t)skip_f;
}

BRAND_API void brand_reservoir_init(brand_reservoir_t *res,
                                    void *buf,
                                    size_t capacity_k,
                                    size_t elem_size,
                                    brand_rng_t rng) {
    if (!res) {
        return;
    }
    res->buf        = buf;
    res->capacity_k = capacity_k;
    res->elem_size  = elem_size;
    res->seen       = 0u;
    res->next_pick  = 0u;
    res->w          = 1.0;
    res->rng        = rng;
}

BRAND_API bool brand_reservoir_push(brand_reservoir_t *res, const void *elem) {
    if (!res || !elem || !res->buf || res->capacity_k == 0u || res->elem_size == 0u) {
        return false;
    }
    uint8_t *dst = (uint8_t *)res->buf;

    if (res->seen < res->capacity_k) {
        memcpy(dst + res->seen * res->elem_size, elem, res->elem_size);
        res->seen++;
        if (res->seen == res->capacity_k) {
            /* Initialize Algorithm L state so next_pick is computed for indices >= k */
            res->w = exp(log(brand_uniform_open01(res->rng)) / (double)res->capacity_k);
            /* Temporarily adjust `seen` by -1 so `seen + 1 + skip` starts at index `k` */
            res->seen--;
            brand_reservoir_advance_jump(res);
            res->seen++;
        }
        return true;
    }

    if (res->seen == res->next_pick) {
        size_t slot = (size_t)brand_uniform_u64_bound(res->rng, (uint64_t)res->capacity_k);
        memcpy(dst + slot * res->elem_size, elem, res->elem_size);
        res->w *= exp(log(brand_uniform_open01(res->rng)) / (double)res->capacity_k);
        brand_reservoir_advance_jump(res);
        res->seen++;
        return true;
    }

    res->seen++;
    return false;
}

BRAND_API size_t brand_reservoir_count(const brand_reservoir_t *res) {
    if (!res) {
        return 0u;
    }
    return (res->seen < res->capacity_k) ? res->seen : res->capacity_k;
}

BRAND_API size_t brand_reservoir_sample_array(const void *src,
                                              size_t n,
                                              void *dst_buf,
                                              size_t k,
                                              size_t elem_size,
                                              brand_rng_t rng) {
    if (!src || !dst_buf || n == 0u || k == 0u || elem_size == 0u) {
        return 0u;
    }
    const uint8_t *s_bytes = (const uint8_t *)src;
    uint8_t *d_bytes       = (uint8_t *)dst_buf;

    if (n <= k) {
        memcpy(d_bytes, s_bytes, n * elem_size);
        return n;
    }

    /* Fast random-access Algorithm L directly over src[0..n) */
    memcpy(d_bytes, s_bytes, k * elem_size);
    double w = exp(log(brand_uniform_open01(rng)) / (double)k);
    size_t idx = k - 1u;

    for (;;) {
        double denom = log(1.0 - w);
        if (denom >= 0.0) {
            break;
        }
        double skip_f = floor(log(brand_uniform_open01(rng)) / denom);
        if (!(skip_f >= 0.0) || skip_f >= (double)(n - idx - 1u)) {
            break;
        }
        idx += 1u + (size_t)skip_f;
        size_t slot = (size_t)brand_uniform_u64_bound(rng, (uint64_t)k);
        memcpy(d_bytes + slot * elem_size, s_bytes + idx * elem_size, elem_size);
        w *= exp(log(brand_uniform_open01(rng)) / (double)k);
    }
    return k;
}
/* --- End brand.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BRAND_IMPLEMENTATION_INCLUDED */
#endif /* BRAND_IMPLEMENTATION */
