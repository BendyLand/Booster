/*
 * bhash2_fast.c - FNV-1a (32/64), xxHash (XXH32/XXH64), and SipHash (2-4 / 1-3)
 */

#include "bhash2_internal.h"

/* =========================================================================
 * 2A. FNV-1a (32-bit and 64-bit)
 * ========================================================================= */
BHASH2_API void bhash2_fnv1a32_init(bhash2_fnv1a32_t *h) {
    if (!h) return;
    h->initial = BHASH2_FNV1A32_OFFSET;
    h->state   = BHASH2_FNV1A32_OFFSET;
}

BHASH2_API void bhash2_fnv1a32_init_seeded(bhash2_fnv1a32_t *h, uint32_t seed) {
    if (!h) return;
    uint32_t st = BHASH2_FNV1A32_OFFSET;
    uint8_t sb[4];
    bhash2_store_le32(sb, seed);
    for (size_t i = 0u; i < 4u; ++i) {
        st ^= (uint32_t)sb[i];
        st *= BHASH2_FNV1A32_PRIME;
    }
    h->initial = st;
    h->state   = st;
}

BHASH2_API void bhash2_fnv1a32_reset(bhash2_fnv1a32_t *h) {
    if (h) h->state = h->initial;
}

BHASH2_API void bhash2_fnv1a32_update(bhash2_fnv1a32_t *h, const void *data, size_t len) {
    if (!h || (len > 0u && !data)) return;
    const uint8_t *p = (const uint8_t *)data;
    uint32_t st = h->state;
    for (size_t i = 0u; i < len; ++i) {
        st ^= (uint32_t)p[i];
        st *= BHASH2_FNV1A32_PRIME;
    }
    h->state = st;
}

BHASH2_API uint32_t bhash2_fnv1a32_result(const bhash2_fnv1a32_t *h) {
    return h ? h->state : 0u;
}

BHASH2_API uint32_t bhash2_fnv1a32_oneshot(const void *data, size_t len) {
    bhash2_fnv1a32_t h;
    bhash2_fnv1a32_init(&h);
    bhash2_fnv1a32_update(&h, data, len);
    return bhash2_fnv1a32_result(&h);
}

BHASH2_API void bhash2_fnv1a64_init(bhash2_fnv1a64_t *h) {
    if (!h) return;
    h->initial = BHASH2_FNV1A64_OFFSET;
    h->state   = BHASH2_FNV1A64_OFFSET;
}

BHASH2_API void bhash2_fnv1a64_init_seeded(bhash2_fnv1a64_t *h, uint64_t seed) {
    if (!h) return;
    uint64_t st = BHASH2_FNV1A64_OFFSET;
    uint8_t sb[8];
    bhash2_store_le64(sb, seed);
    for (size_t i = 0u; i < 8u; ++i) {
        st ^= (uint64_t)sb[i];
        st *= BHASH2_FNV1A64_PRIME;
    }
    h->initial = st;
    h->state   = st;
}

BHASH2_API void bhash2_fnv1a64_reset(bhash2_fnv1a64_t *h) {
    if (h) h->state = h->initial;
}

BHASH2_API void bhash2_fnv1a64_update(bhash2_fnv1a64_t *h, const void *data, size_t len) {
    if (!h || (len > 0u && !data)) return;
    const uint8_t *p = (const uint8_t *)data;
    uint64_t st = h->state;
    for (size_t i = 0u; i < len; ++i) {
        st ^= (uint64_t)p[i];
        st *= BHASH2_FNV1A64_PRIME;
    }
    h->state = st;
}

BHASH2_API uint64_t bhash2_fnv1a64_result(const bhash2_fnv1a64_t *h) {
    return h ? h->state : 0ull;
}

BHASH2_API uint64_t bhash2_fnv1a64_oneshot(const void *data, size_t len) {
    bhash2_fnv1a64_t h;
    bhash2_fnv1a64_init(&h);
    bhash2_fnv1a64_update(&h, data, len);
    return bhash2_fnv1a64_result(&h);
}

/* =========================================================================
 * 2B. xxHash (XXH32 and XXH64)
 * ========================================================================= */
#define BHASH2_XXH_PRIME32_1 0x9E3779B1u
#define BHASH2_XXH_PRIME32_2 0x85EBCA77u
#define BHASH2_XXH_PRIME32_3 0xC2B2AE3Du
#define BHASH2_XXH_PRIME32_4 0x27D4EB2Fu
#define BHASH2_XXH_PRIME32_5 0x165667B1u

#define BHASH2_XXH_PRIME64_1 0x9E3779B185EBCA87ull
#define BHASH2_XXH_PRIME64_2 0xC2B2AE3D27D4EB4Full
#define BHASH2_XXH_PRIME64_3 0x165667B19E3779F9ull
#define BHASH2_XXH_PRIME64_4 0x85EBCA77C2B2AE63ull
#define BHASH2_XXH_PRIME64_5 0x27D4EB2F165667C5ull

static inline uint32_t bhash2_xxh32_round(uint32_t acc, uint32_t input) {
    acc += input * BHASH2_XXH_PRIME32_2;
    acc  = bhash2_rotl32(acc, 13u);
    acc *= BHASH2_XXH_PRIME32_1;
    return acc;
}

static inline uint64_t bhash2_xxh64_round(uint64_t acc, uint64_t input) {
    acc += input * BHASH2_XXH_PRIME64_2;
    acc  = bhash2_rotl64(acc, 31u);
    acc *= BHASH2_XXH_PRIME64_1;
    return acc;
}

static inline uint64_t bhash2_xxh64_merge_round(uint64_t acc, uint64_t val) {
    val  = bhash2_xxh64_round(0ull, val);
    acc ^= val;
    acc  = acc * BHASH2_XXH_PRIME64_1 + BHASH2_XXH_PRIME64_4;
    return acc;
}

BHASH2_API void bhash2_xxh32_init(bhash2_xxh32_t *h, uint32_t seed) {
    if (!h) return;
    h->seed = seed;
    bhash2_xxh32_reset(h);
}

BHASH2_API void bhash2_xxh32_reset(bhash2_xxh32_t *h) {
    if (!h) return;
    h->total_len = 0ull;
    h->v1        = h->seed + BHASH2_XXH_PRIME32_1 + BHASH2_XXH_PRIME32_2;
    h->v2        = h->seed + BHASH2_XXH_PRIME32_2;
    h->v3        = h->seed;
    h->v4        = h->seed - BHASH2_XXH_PRIME32_1;
    h->mem_size  = 0u;
}

BHASH2_API void bhash2_xxh32_update(bhash2_xxh32_t *h, const void *data, size_t len) {
    if (!h || len == 0u || !data) return;
    const uint8_t *p = (const uint8_t *)data;
    h->total_len += (uint64_t)len;

    if (h->mem_size + len < 16u) {
        memcpy(h->mem + h->mem_size, p, len);
        h->mem_size += len;
        return;
    }

    if (h->mem_size > 0u) {
        size_t fill = 16u - h->mem_size;
        memcpy(h->mem + h->mem_size, p, fill);
        h->v1 = bhash2_xxh32_round(h->v1, bhash2_load_le32(h->mem + 0u));
        h->v2 = bhash2_xxh32_round(h->v2, bhash2_load_le32(h->mem + 4u));
        h->v3 = bhash2_xxh32_round(h->v3, bhash2_load_le32(h->mem + 8u));
        h->v4 = bhash2_xxh32_round(h->v4, bhash2_load_le32(h->mem + 12u));
        p += fill;
        len -= fill;
        h->mem_size = 0u;
    }

    if (len >= 16u) {
        uint32_t v1 = h->v1;
        uint32_t v2 = h->v2;
        uint32_t v3 = h->v3;
        uint32_t v4 = h->v4;
        while (len >= 16u) {
            v1 = bhash2_xxh32_round(v1, bhash2_load_le32(p + 0u));
            v2 = bhash2_xxh32_round(v2, bhash2_load_le32(p + 4u));
            v3 = bhash2_xxh32_round(v3, bhash2_load_le32(p + 8u));
            v4 = bhash2_xxh32_round(v4, bhash2_load_le32(p + 12u));
            p   += 16u;
            len -= 16u;
        }
        h->v1 = v1;
        h->v2 = v2;
        h->v3 = v3;
        h->v4 = v4;
    }

    if (len > 0u) {
        memcpy(h->mem, p, len);
        h->mem_size = len;
    }
}

BHASH2_API uint32_t bhash2_xxh32_result(const bhash2_xxh32_t *h) {
    if (!h) return 0u;
    uint32_t h32;
    if (h->total_len >= 16ull) {
        h32 = bhash2_rotl32(h->v1, 1u) +
              bhash2_rotl32(h->v2, 7u) +
              bhash2_rotl32(h->v3, 12u) +
              bhash2_rotl32(h->v4, 18u);
    } else {
        h32 = h->seed + BHASH2_XXH_PRIME32_5;
    }
    h32 += (uint32_t)h->total_len;

    const uint8_t *p = h->mem;
    size_t rem = h->mem_size;
    while (rem >= 4u) {
        h32 += bhash2_load_le32(p) * BHASH2_XXH_PRIME32_3;
        h32  = bhash2_rotl32(h32, 17u) * BHASH2_XXH_PRIME32_4;
        p   += 4u;
        rem -= 4u;
    }
    while (rem > 0u) {
        h32 += ((uint32_t)(*p)) * BHASH2_XXH_PRIME32_5;
        h32  = bhash2_rotl32(h32, 11u) * BHASH2_XXH_PRIME32_1;
        p++;
        rem--;
    }

    h32 ^= h32 >> 15;
    h32 *= BHASH2_XXH_PRIME32_2;
    h32 ^= h32 >> 13;
    h32 *= BHASH2_XXH_PRIME32_3;
    h32 ^= h32 >> 16;
    return h32;
}

BHASH2_API uint32_t bhash2_xxh32_oneshot(const void *data, size_t len, uint32_t seed) {
    bhash2_xxh32_t h;
    bhash2_xxh32_init(&h, seed);
    bhash2_xxh32_update(&h, data, len);
    return bhash2_xxh32_result(&h);
}

BHASH2_API void bhash2_xxh64_init(bhash2_xxh64_t *h, uint64_t seed) {
    if (!h) return;
    h->seed = seed;
    bhash2_xxh64_reset(h);
}

BHASH2_API void bhash2_xxh64_reset(bhash2_xxh64_t *h) {
    if (!h) return;
    h->total_len = 0ull;
    h->v1        = h->seed + BHASH2_XXH_PRIME64_1 + BHASH2_XXH_PRIME64_2;
    h->v2        = h->seed + BHASH2_XXH_PRIME64_2;
    h->v3        = h->seed;
    h->v4        = h->seed - BHASH2_XXH_PRIME64_1;
    h->mem_size  = 0u;
}

BHASH2_API void bhash2_xxh64_update(bhash2_xxh64_t *h, const void *data, size_t len) {
    if (!h || len == 0u || !data) return;
    const uint8_t *p = (const uint8_t *)data;
    h->total_len += (uint64_t)len;

    if (h->mem_size + len < 32u) {
        memcpy(h->mem + h->mem_size, p, len);
        h->mem_size += len;
        return;
    }

    if (h->mem_size > 0u) {
        size_t fill = 32u - h->mem_size;
        memcpy(h->mem + h->mem_size, p, fill);
        h->v1 = bhash2_xxh64_round(h->v1, bhash2_load_le64(h->mem + 0u));
        h->v2 = bhash2_xxh64_round(h->v2, bhash2_load_le64(h->mem + 8u));
        h->v3 = bhash2_xxh64_round(h->v3, bhash2_load_le64(h->mem + 16u));
        h->v4 = bhash2_xxh64_round(h->v4, bhash2_load_le64(h->mem + 24u));
        p += fill;
        len -= fill;
        h->mem_size = 0u;
    }

    if (len >= 32u) {
        uint64_t v1 = h->v1;
        uint64_t v2 = h->v2;
        uint64_t v3 = h->v3;
        uint64_t v4 = h->v4;
        while (len >= 32u) {
            v1 = bhash2_xxh64_round(v1, bhash2_load_le64(p + 0u));
            v2 = bhash2_xxh64_round(v2, bhash2_load_le64(p + 8u));
            v3 = bhash2_xxh64_round(v3, bhash2_load_le64(p + 16u));
            v4 = bhash2_xxh64_round(v4, bhash2_load_le64(p + 24u));
            p   += 32u;
            len -= 32u;
        }
        h->v1 = v1;
        h->v2 = v2;
        h->v3 = v3;
        h->v4 = v4;
    }

    if (len > 0u) {
        memcpy(h->mem, p, len);
        h->mem_size = len;
    }
}

BHASH2_API uint64_t bhash2_xxh64_result(const bhash2_xxh64_t *h) {
    if (!h) return 0ull;
    uint64_t h64;
    if (h->total_len >= 32ull) {
        h64 = bhash2_rotl64(h->v1, 1u) +
              bhash2_rotl64(h->v2, 7u) +
              bhash2_rotl64(h->v3, 12u) +
              bhash2_rotl64(h->v4, 18u);
        h64 = bhash2_xxh64_merge_round(h64, h->v1);
        h64 = bhash2_xxh64_merge_round(h64, h->v2);
        h64 = bhash2_xxh64_merge_round(h64, h->v3);
        h64 = bhash2_xxh64_merge_round(h64, h->v4);
    } else {
        h64 = h->seed + BHASH2_XXH_PRIME64_5;
    }
    h64 += h->total_len;

    const uint8_t *p = h->mem;
    size_t rem = h->mem_size;
    while (rem >= 8u) {
        uint64_t k1 = bhash2_xxh64_round(0ull, bhash2_load_le64(p));
        h64 ^= k1;
        h64  = bhash2_rotl64(h64, 27u) * BHASH2_XXH_PRIME64_1 + BHASH2_XXH_PRIME64_4;
        p   += 8u;
        rem -= 8u;
    }
    if (rem >= 4u) {
        h64 ^= ((uint64_t)bhash2_load_le32(p)) * BHASH2_XXH_PRIME64_1;
        h64  = bhash2_rotl64(h64, 23u) * BHASH2_XXH_PRIME64_2 + BHASH2_XXH_PRIME64_3;
        p   += 4u;
        rem -= 4u;
    }
    while (rem > 0u) {
        h64 ^= ((uint64_t)(*p)) * BHASH2_XXH_PRIME64_5;
        h64  = bhash2_rotl64(h64, 11u) * BHASH2_XXH_PRIME64_1;
        p++;
        rem--;
    }

    h64 ^= h64 >> 33;
    h64 *= BHASH2_XXH_PRIME64_2;
    h64 ^= h64 >> 29;
    h64 *= BHASH2_XXH_PRIME64_3;
    h64 ^= h64 >> 32;
    return h64;
}

BHASH2_API uint64_t bhash2_xxh64_oneshot(const void *data, size_t len, uint64_t seed) {
    bhash2_xxh64_t h;
    bhash2_xxh64_init(&h, seed);
    bhash2_xxh64_update(&h, data, len);
    return bhash2_xxh64_result(&h);
}

/* =========================================================================
 * 2C. SipHash (SipHash-2-4 and SipHash-1-3, 128-bit Key)
 * ========================================================================= */
static inline void bhash2_sipround(uint64_t *v0, uint64_t *v1, uint64_t *v2, uint64_t *v3) {
    *v0 += *v1;
    *v1  = bhash2_rotl64(*v1, 13u);
    *v1 ^= *v0;
    *v0  = bhash2_rotl64(*v0, 32u);

    *v2 += *v3;
    *v3  = bhash2_rotl64(*v3, 16u);
    *v3 ^= *v2;

    *v0 += *v3;
    *v3  = bhash2_rotl64(*v3, 21u);
    *v3 ^= *v0;

    *v2 += *v1;
    *v1  = bhash2_rotl64(*v1, 17u);
    *v1 ^= *v2;
    *v2  = bhash2_rotl64(*v2, 32u);
}

static void bhash2_siphash_setup(
    bhash2_siphash_t *h,
    uint64_t          k0,
    uint64_t          k1,
    uint8_t           c_rounds,
    uint8_t           d_rounds)
{
    if (!h) return;
    h->k0       = k0;
    h->k1       = k1;
    h->c_rounds = c_rounds;
    h->d_rounds = d_rounds;
    bhash2_siphash_reset(h);
}

BHASH2_API void bhash2_siphash24_init_keys(bhash2_siphash_t *h, uint64_t k0, uint64_t k1) {
    bhash2_siphash_setup(h, k0, k1, 2u, 4u);
}

BHASH2_API void bhash2_siphash24_init(bhash2_siphash_t *h, const uint8_t key[BHASH2_SIPHASH_KEY_SIZE]) {
    uint64_t k0 = key ? bhash2_load_le64(key) : 0ull;
    uint64_t k1 = key ? bhash2_load_le64(key + 8u) : 0ull;
    bhash2_siphash_setup(h, k0, k1, 2u, 4u);
}

BHASH2_API void bhash2_siphash13_init_keys(bhash2_siphash_t *h, uint64_t k0, uint64_t k1) {
    bhash2_siphash_setup(h, k0, k1, 1u, 3u);
}

BHASH2_API void bhash2_siphash13_init(bhash2_siphash_t *h, const uint8_t key[BHASH2_SIPHASH_KEY_SIZE]) {
    uint64_t k0 = key ? bhash2_load_le64(key) : 0ull;
    uint64_t k1 = key ? bhash2_load_le64(key + 8u) : 0ull;
    bhash2_siphash_setup(h, k0, k1, 1u, 3u);
}

BHASH2_API void bhash2_siphash_reset(bhash2_siphash_t *h) {
    if (!h) return;
    h->v0        = 0x736f6d6570736575ull ^ h->k0;
    h->v1        = 0x646f72616e646f6dull ^ h->k1;
    h->v2        = 0x6c7967656e657261ull ^ h->k0;
    h->v3        = 0x7465646279746573ull ^ h->k1;
    h->total_len = 0ull;
    h->tail_len  = 0u;
}

BHASH2_API void bhash2_siphash_update(bhash2_siphash_t *h, const void *data, size_t len) {
    if (!h || len == 0u || !data) return;
    const uint8_t *p = (const uint8_t *)data;
    h->total_len += (uint64_t)len;

    if (h->tail_len + len < 8u) {
        memcpy(h->tail + h->tail_len, p, len);
        h->tail_len += len;
        return;
    }

    uint64_t v0 = h->v0;
    uint64_t v1 = h->v1;
    uint64_t v2 = h->v2;
    uint64_t v3 = h->v3;
    uint8_t  c  = h->c_rounds;

    if (h->tail_len > 0u) {
        size_t fill = 8u - h->tail_len;
        memcpy(h->tail + h->tail_len, p, fill);
        uint64_t m = bhash2_load_le64(h->tail);
        v3 ^= m;
        for (uint8_t r = 0u; r < c; ++r) {
            bhash2_sipround(&v0, &v1, &v2, &v3);
        }
        v0 ^= m;
        p += fill;
        len -= fill;
        h->tail_len = 0u;
    }

    while (len >= 8u) {
        uint64_t m = bhash2_load_le64(p);
        v3 ^= m;
        for (uint8_t r = 0u; r < c; ++r) {
            bhash2_sipround(&v0, &v1, &v2, &v3);
        }
        v0 ^= m;
        p   += 8u;
        len -= 8u;
    }

    h->v0 = v0;
    h->v1 = v1;
    h->v2 = v2;
    h->v3 = v3;

    if (len > 0u) {
        memcpy(h->tail, p, len);
        h->tail_len = len;
    }
}

BHASH2_API uint64_t bhash2_siphash_result(const bhash2_siphash_t *h) {
    if (!h) return 0ull;
    uint64_t v0 = h->v0;
    uint64_t v1 = h->v1;
    uint64_t v2 = h->v2;
    uint64_t v3 = h->v3;

    uint64_t b = (h->total_len & 0xffull) << 56;
    for (size_t i = 0u; i < h->tail_len; ++i) {
        b |= ((uint64_t)h->tail[i]) << (8u * i);
    }

    v3 ^= b;
    for (uint8_t r = 0u; r < h->c_rounds; ++r) {
        bhash2_sipround(&v0, &v1, &v2, &v3);
    }
    v0 ^= b;

    v2 ^= 0xffull;
    for (uint8_t r = 0u; r < h->d_rounds; ++r) {
        bhash2_sipround(&v0, &v1, &v2, &v3);
    }

    return v0 ^ v1 ^ v2 ^ v3;
}

BHASH2_API uint64_t bhash2_siphash24_oneshot(
    const void   *data,
    size_t        len,
    const uint8_t key[BHASH2_SIPHASH_KEY_SIZE])
{
    bhash2_siphash_t h;
    bhash2_siphash24_init(&h, key);
    bhash2_siphash_update(&h, data, len);
    return bhash2_siphash_result(&h);
}

BHASH2_API uint64_t bhash2_siphash13_oneshot(
    const void   *data,
    size_t        len,
    const uint8_t key[BHASH2_SIPHASH_KEY_SIZE])
{
    bhash2_siphash_t h;
    bhash2_siphash13_init(&h, key);
    bhash2_siphash_update(&h, data, len);
    return bhash2_siphash_result(&h);
}
