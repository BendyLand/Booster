/*
 * bunord_hash.c - Default allocator & Boost.Container_Hash primitives
 */

#include "bunord_internal.h"

/* -------------------------------------------------------------------------
 * Default Allocator (`booster_alloc_t` compatible)
 * ------------------------------------------------------------------------- */
static void *bu_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0) bytes = 1u;
    if (align <= 16u) {
        return malloc(bytes);
    }
    if ((align & (align - 1u)) != 0) {
        size_t p = 16u;
        while (p < align) p <<= 1u;
        align = p;
    }
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) return NULL;
    uintptr_t start = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    return (void *)aligned;
}

static void bu_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) return;
    if (align <= 16u) {
        free(ptr);
    } else {
        free(((void **)ptr)[-1]);
    }
}

static bunord_alloc_t g_bunord_default_alloc = { bu_default_alloc_fn, bu_default_free_fn, NULL };

BUNORD_API bunord_alloc_t *bunord_default_alloc(void) {
    return &g_bunord_default_alloc;
}

/* -------------------------------------------------------------------------
 * Fast Unaligned-Safe 64-bit Byte Mixer & Boost.Container_Hash Suite
 * ------------------------------------------------------------------------- */
static inline uint64_t bu_mix64(uint64_t x) {
    x ^= x >> 30u;
    x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27u;
    x *= 0x94d049bb133111ebULL;
    x ^= x >> 31u;
    return x;
}

static inline uint64_t bu_read64_le(const uint8_t *p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= ((uint64_t)p[i]) << (i * 8);
    return v;
}

static inline uint32_t bu_read32_le(const uint8_t *p) {
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v |= ((uint32_t)p[i]) << (i * 8);
    return v;
}

BUNORD_API uint64_t bunord_hash_bytes(const void *data, size_t len, uint64_t seed) {
    const uint64_t k0 = 0x9e3779b97f4a7c15ULL;
    const uint64_t k1 = 0xbf58476d1ce4e5b9ULL;
    const uint64_t k2 = 0x94d049bb133111ebULL;

    const uint8_t *p = (const uint8_t *)data;
    uint64_t h = seed ^ (len * k0);

    if (len == 0 || !p) {
        return bu_mix64(h ^ k2);
    }

    while (len >= 16u) {
        uint64_t v0 = bu_read64_le(p) * k1;
        uint64_t v1 = bu_read64_le(p + 8u) * k2;
        v0 = (v0 << 31u) | (v0 >> 33u);
        v1 = (v1 << 33u) | (v1 >> 31u);
        h ^= v0;
        h = ((h << 27u) | (h >> 37u)) * k0 + v1;
        p += 16u;
        len -= 16u;
    }

    if (len >= 8u) {
        h ^= bu_read64_le(p) * k1;
        h = ((h << 29u) | (h >> 35u)) * k2;
        p += 8u;
        len -= 8u;
    }

    if (len >= 4u) {
        h ^= (uint64_t)bu_read32_le(p) * k0;
        h = ((h << 23u) | (h >> 41u)) * k1;
        p += 4u;
        len -= 4u;
    }

    uint64_t tail = 0;
    for (size_t i = 0; i < len; ++i) {
        tail |= ((uint64_t)p[i]) << (i * 8u);
    }
    if (len > 0) {
        h ^= tail * k2;
    }

    return bu_mix64(h);
}

/* Modern Boost 1.81+ `boost::hash_combine` 64-bit avalanche mixer */
BUNORD_API uint64_t bunord_hash_combine(uint64_t seed, uint64_t value) {
    return bu_mix64(seed + 0x9e3779b97f4a7c15ULL + value);
}

BUNORD_API uint64_t bunord_hash_range(
    const void    *base,
    size_t         count,
    size_t         elem_size,
    bunord_hash_fn elem_hash,
    void          *ctx)
{
    uint64_t seed = 0;
    if (!base || elem_size == 0) return seed;
    const uint8_t *p = (const uint8_t *)base;
    for (size_t i = 0; i < count; ++i) {
        const void *el = p + i * elem_size;
        uint64_t hv = elem_hash ? elem_hash(el, ctx) : bunord_hash_bytes(el, elem_size, 0);
        seed = bunord_hash_combine(seed, hv);
    }
    return seed;
}

BUNORD_API uint64_t bunord_hash_u64(uint64_t x) {
    return bu_mix64(x);
}

BUNORD_API uint64_t bunord_hash_i64(int64_t x) {
    return bu_mix64((uint64_t)x);
}

BUNORD_API uint64_t bunord_hash_u32(uint32_t x) {
    return bu_mix64((uint64_t)x);
}

BUNORD_API uint64_t bunord_hash_i32(int32_t x) {
    return bu_mix64((uint64_t)(int64_t)x);
}

BUNORD_API uint64_t bunord_hash_f64(double d) {
    /* Canonicalize -0.0 and +0.0 to identical hash per boost::hash<double> */
    if (d == 0.0) return bu_mix64(0);
    uint64_t bits = 0;
    memcpy(&bits, &d, sizeof(bits));
    return bu_mix64(bits);
}

BUNORD_API uint64_t bunord_hash_ptr(const void *p) {
    return bu_mix64((uint64_t)(uintptr_t)p);
}

BUNORD_API uint64_t bunord_hash_cstr(const char *s) {
    if (!s) return 0;
    return bunord_hash_bytes(s, strlen(s), 0);
}

/* Callback adapters */
BUNORD_API uint64_t bunord_cb_hash_cstr(const void *key_cstr_ptr, void *ctx) {
    (void)ctx;
    const char *s = *(const char *const *)key_cstr_ptr;
    return bunord_hash_cstr(s);
}

BUNORD_API bool bunord_cb_eq_cstr(const void *a_cstr_ptr, const void *b_cstr_ptr, void *ctx) {
    (void)ctx;
    const char *sa = *(const char *const *)a_cstr_ptr;
    const char *sb = *(const char *const *)b_cstr_ptr;
    if (sa == sb) return true;
    if (!sa || !sb) return false;
    return strcmp(sa, sb) == 0;
}

BUNORD_API uint64_t bunord_cb_hash_i32(const void *key, void *ctx) {
    (void)ctx;
    return bunord_hash_i32(*(const int32_t *)key);
}

BUNORD_API uint64_t bunord_cb_hash_i64(const void *key, void *ctx) {
    (void)ctx;
    return bunord_hash_i64(*(const int64_t *)key);
}

BUNORD_API uint64_t bunord_cb_hash_u64(const void *key, void *ctx) {
    (void)ctx;
    return bunord_hash_u64(*(const uint64_t *)key);
}
