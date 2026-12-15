/*
 * bbloom_internal.h - 128-bit folded multiply, fast range reduction, & block probing
 */

#ifndef BBLOOM_INTERNAL_H_INCLUDED
#define BBLOOM_INTERNAL_H_INCLUDED

#include "bbloom.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef BBLOOM_INTERNAL
#  if defined(BBLOOM_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BBLOOM_INTERNAL static __attribute__((unused))
#    else
#      define BBLOOM_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BBLOOM_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BBLOOM_INTERNAL
#  endif
#endif

#define BBLOOM_SERIAL_HEADER_BYTES 32u
#define BBLOOM_SERIAL_MAGIC        UINT32_C(0x4d4c4242) /* "BBLM" in LE */
#define BBLOOM_SERIAL_VERSION      UINT32_C(1)

static inline bbloom_alloc_t *bbloom_resolve_alloc(bbloom_alloc_t *a) {
    return a ? a : bbloom_default_alloc();
}

/* Portable 64x64 -> 128-bit unsigned multiplication */
static inline void bbloom_umul128(uint64_t a, uint64_t b, uint64_t *out_hi, uint64_t *out_lo) {
    uint64_t a_lo = (uint32_t)a;
    uint64_t a_hi = a >> 32u;
    uint64_t b_lo = (uint32_t)b;
    uint64_t b_hi = b >> 32u;

    uint64_t p0 = a_lo * b_lo;
    uint64_t p1 = a_lo * b_hi;
    uint64_t p2 = a_hi * b_lo;
    uint64_t p3 = a_hi * b_hi;

    uint64_t mid = (p0 >> 32u) + (uint32_t)p1 + (uint32_t)p2;
    *out_hi = p3 + (p1 >> 32u) + (p2 >> 32u) + (mid >> 32u);
    *out_lo = (p0 & UINT64_C(0xffffffff)) | (mid << 32u);
}

static inline uint64_t bbloom_mum64(uint64_t a, uint64_t b) {
    uint64_t hi = 0u;
    uint64_t lo = 0u;
    bbloom_umul128(a, b, &hi, &lo);
    return hi ^ lo;
}

/* Lemire fast range reduction: maps uniform 64-bit `hash` into `[0, n)` without division */
static inline size_t bbloom_fast_range(uint64_t hash, size_t n) {
    uint64_t hi = 0u;
    uint64_t lo = 0u;
    bbloom_umul128(hash, (uint64_t)n, &hi, &lo);
    return (size_t)hi;
}

/* Bijective SplitMix64 / Moremur avalanche mixer */
static inline uint64_t bbloom_mix64(uint64_t x) {
    x ^= x >> 30u;
    x *= UINT64_C(0xbf58476d1ce4e5b9);
    x ^= x >> 27u;
    x *= UINT64_C(0x94d049bb133111eb);
    x ^= x >> 31u;
    return x;
}

static inline uint32_t bbloom_popcount64(uint64_t x) {
#if defined(__GNUC__) || defined(__clang__)
    return (uint32_t)__builtin_popcountll(x);
#else
    x = x - ((x >> 1u) & UINT64_C(0x5555555555555555));
    x = (x & UINT64_C(0x3333333333333333)) + ((x >> 2u) & UINT64_C(0x3333333333333333));
    x = (x + (x >> 4u)) & UINT64_C(0x0f0f0f0f0f0f0f0f);
    return (uint32_t)((x * UINT64_C(0x0101010101010101)) >> 56u);
#endif
}

/* Little-endian helpers for portable hashing & serialization */
static inline uint32_t bbloom_read_le32(const uint8_t *p) {
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8u) |
           ((uint32_t)p[2] << 16u) |
           ((uint32_t)p[3] << 24u);
}

static inline uint64_t bbloom_read_le64(const uint8_t *p) {
    return ((uint64_t)bbloom_read_le32(p)) |
           ((uint64_t)bbloom_read_le32(p + 4) << 32u);
}

static inline void bbloom_write_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8u) & 0xffu);
    p[2] = (uint8_t)((v >> 16u) & 0xffu);
    p[3] = (uint8_t)((v >> 24u) & 0xffu);
}

static inline void bbloom_write_le64(uint8_t *p, uint64_t v) {
    bbloom_write_le32(p, (uint32_t)(v & UINT64_C(0xffffffff)));
    bbloom_write_le32(p + 4, (uint32_t)(v >> 32u));
}

/* In-line 512-bit block insert & probe (`1 <= k <= 16`) */
static inline void bbloom_block_insert(bbloom_block_t *blk, uint64_t hash, uint32_t k) {
    /*
     * Derive up to 3 independent 64-bit probe streams (`7` x 9-bit coordinates per 64-bit word).
     * Notice `hash` itself was used via `bbloom_fast_range` (its top bits) to pick the block,
     * so mixing `hash ^ GOLDEN` decouples in-block bit selection completely from block index!
     */
    uint64_t s = bbloom_mix64(hash ^ UINT64_C(0x9e3779b97f4a7c15));
    uint32_t avail = 7u;
    uint64_t cur   = s;
    for (uint32_t i = 0u; i < k; ++i) {
        if (avail == 0u) {
            s     = bbloom_mix64(s + UINT64_C(0x9e3779b97f4a7c15));
            cur   = s;
            avail = 7u;
        }
        uint32_t bit_idx = (uint32_t)(cur & 511u);
        blk->words[bit_idx >> 6u] |= (UINT64_C(1) << (bit_idx & 63u));
        cur >>= 9u;
        avail--;
    }
}

static inline bool bbloom_block_may_contain(const bbloom_block_t *blk, uint64_t hash, uint32_t k) {
    uint64_t s = bbloom_mix64(hash ^ UINT64_C(0x9e3779b97f4a7c15));
    uint32_t avail = 7u;
    uint64_t cur   = s;
    for (uint32_t i = 0u; i < k; ++i) {
        if (avail == 0u) {
            s     = bbloom_mix64(s + UINT64_C(0x9e3779b97f4a7c15));
            cur   = s;
            avail = 7u;
        }
        uint32_t bit_idx = (uint32_t)(cur & 511u);
        if ((blk->words[bit_idx >> 6u] & (UINT64_C(1) << (bit_idx & 63u))) == 0u) {
            return false;
        }
        cur >>= 9u;
        avail--;
    }
    return true;
}

#endif /* BBLOOM_INTERNAL_H_INCLUDED */
