#ifndef BRAND_INTERNAL_H
#define BRAND_INTERNAL_H

#include "brand.h"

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
