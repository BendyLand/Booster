#ifndef BCRC_INTERNAL_H
#define BCRC_INTERNAL_H

#include "bcrc.h"

#include <stdatomic.h>
#include <string.h>

static inline uint32_t bcrc_load_le32(const uint8_t *p) {
    return ((uint32_t)p[0])       |
           ((uint32_t)p[1] << 8)  |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static inline uint64_t bcrc_load_le64(const uint8_t *p) {
    return ((uint64_t)p[0])       |
           ((uint64_t)p[1] << 8)  |
           ((uint64_t)p[2] << 16) |
           ((uint64_t)p[3] << 24) |
           ((uint64_t)p[4] << 32) |
           ((uint64_t)p[5] << 40) |
           ((uint64_t)p[6] << 48) |
           ((uint64_t)p[7] << 56);
}

static inline uint64_t bcrc_load_be64(const uint8_t *p) {
    return ((uint64_t)p[0] << 56) |
           ((uint64_t)p[1] << 48) |
           ((uint64_t)p[2] << 40) |
           ((uint64_t)p[3] << 32) |
           ((uint64_t)p[4] << 24) |
           ((uint64_t)p[5] << 16) |
           ((uint64_t)p[6] << 8)  |
           ((uint64_t)p[7]);
}

static inline uint64_t bcrc_width_mask(uint8_t width) {
    if (width >= 64u) {
        return UINT64_MAX;
    }
    return (1ULL << width) - 1ULL;
}

static inline uint64_t bcrc_reflect_bits(uint64_t v, uint8_t width) {
    uint64_t out = 0ULL;
    for (uint8_t i = 0; i < width; ++i) {
        out = (out << 1) | (v & 1ULL);
        v >>= 1;
    }
    return out;
}

#endif /* BCRC_INTERNAL_H */
