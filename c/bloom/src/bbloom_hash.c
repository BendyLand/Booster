/*
 * bbloom_hash.c - Portable high-avalanche 64-bit byte-slice hashing (wyhash-style 128-bit mum)
 */

#include "bbloom_internal.h"

#define BBLOOM_HASH_P0 UINT64_C(0xa0761d6478bd642f)
#define BBLOOM_HASH_P1 UINT64_C(0xe7037ed1a0b428db)
#define BBLOOM_HASH_P2 UINT64_C(0x8ebc6af09c88c6e3)
#define BBLOOM_HASH_P3 UINT64_C(0x589965cc75374cc3)

static inline uint64_t bbloom_read_small(const uint8_t *p, size_t k) {
    /* k in 1..3 */
    return ((uint64_t)p[0] << 16u) |
           ((uint64_t)p[k >> 1u] << 8u) |
           ((uint64_t)p[k - 1u]);
}

BBLOOM_API uint64_t bbloom_hash_bytes(const void *data, size_t len, uint64_t seed) {
    const uint8_t *p = (const uint8_t *)data;
    seed ^= bbloom_mum64(seed ^ BBLOOM_HASH_P0, BBLOOM_HASH_P1);

    uint64_t a = 0u;
    uint64_t b = 0u;

    if (len == 0u || !p) {
        return bbloom_mum64(BBLOOM_HASH_P1 ^ seed, BBLOOM_HASH_P2);
    }

    if (len <= 16u) {
        if (len >= 4u) {
            a = ((uint64_t)bbloom_read_le32(p) << 32u) |
                (uint64_t)bbloom_read_le32(p + ((len >> 3u) << 2u));
            b = ((uint64_t)bbloom_read_le32(p + len - 4u) << 32u) |
                (uint64_t)bbloom_read_le32(p + len - 4u - ((len >> 3u) << 2u));
        } else {
            a = bbloom_read_small(p, len);
            b = 0u;
        }
    } else {
        size_t i = len;
        if (i > 48u) {
            uint64_t see1 = seed;
            uint64_t see2 = seed;
            do {
                seed = bbloom_mum64(bbloom_read_le64(p)      ^ BBLOOM_HASH_P1, bbloom_read_le64(p + 8u)  ^ seed);
                see1 = bbloom_mum64(bbloom_read_le64(p + 16u) ^ BBLOOM_HASH_P2, bbloom_read_le64(p + 24u) ^ see1);
                see2 = bbloom_mum64(bbloom_read_le64(p + 32u) ^ BBLOOM_HASH_P3, bbloom_read_le64(p + 40u) ^ see2);
                p += 48u;
                i -= 48u;
            } while (i > 48u);
            seed ^= see1 ^ see2;
        }
        while (i > 16u) {
            seed = bbloom_mum64(bbloom_read_le64(p) ^ BBLOOM_HASH_P1, bbloom_read_le64(p + 8u) ^ seed);
            p += 16u;
            i -= 16u;
        }
        a = bbloom_read_le64(p + i - 16u);
        b = bbloom_read_le64(p + i - 8u);
    }

    a ^= BBLOOM_HASH_P1;
    b ^= seed;
    bbloom_umul128(a, b, &b, &a);
    return bbloom_mum64(a ^ BBLOOM_HASH_P0 ^ (uint64_t)len, b ^ BBLOOM_HASH_P1);
}
