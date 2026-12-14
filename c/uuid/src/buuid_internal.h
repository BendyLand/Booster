#ifndef BUUID_INTERNAL_H
#define BUUID_INTERNAL_H

#include "buuid.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

static inline uint32_t buuid_rotl32(uint32_t x, unsigned int n) {
    return (uint32_t)((x << n) | (x >> (32u - n)));
}

static inline uint32_t buuid_load_be32(const uint8_t p[4]) {
    return ((uint32_t)p[0] << 24) |
           ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  |
           ((uint32_t)p[3]);
}

static inline void buuid_store_be32(uint8_t p[4], uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xFFu);
    p[1] = (uint8_t)((v >> 16) & 0xFFu);
    p[2] = (uint8_t)((v >> 8) & 0xFFu);
    p[3] = (uint8_t)(v & 0xFFu);
}

static inline uint64_t buuid_load_be64(const uint8_t p[8]) {
    return ((uint64_t)p[0] << 56) |
           ((uint64_t)p[1] << 48) |
           ((uint64_t)p[2] << 40) |
           ((uint64_t)p[3] << 32) |
           ((uint64_t)p[4] << 24) |
           ((uint64_t)p[5] << 16) |
           ((uint64_t)p[6] << 8)  |
           ((uint64_t)p[7]);
}

#endif /* BUUID_INTERNAL_H */
