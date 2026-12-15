/*
 * single_header/bhash2.h - Single-Header Pure C11 Boost.Hash2 Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BHASH2_IMPLEMENTATION
 *       #include "bhash2.h"
 *     In all other files:
 *       #include "bhash2.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BHASH2_HEADER_ONLY
 *       #include "bhash2.h"
 */
#ifdef BHASH2_HEADER_ONLY
#  ifndef BHASH2_STATIC
#    define BHASH2_STATIC
#  endif
#  ifndef BHASH2_IMPLEMENTATION
#    define BHASH2_IMPLEMENTATION
#  endif
#endif

/*
 * bhash2.h - Pure C11 Port of Boost.Hash2 (Unified Streaming Hash Framework)
 *
 * Zero-dependency ISO C11 implementation providing:
 *   1. Unified polymorphic streaming hasher interface (bhash2_hasher_t + vtable)
 *   2. Direct zero-overhead concrete streaming & one-shot implementations:
 *      - FNV-1a:  bhash2_fnv1a32_t, bhash2_fnv1a64_t
 *      - xxHash:  bhash2_xxh32_t (XXH32), bhash2_xxh64_t (XXH64)
 *      - SipHash: bhash2_siphash_t (SipHash-2-4 and SipHash-1-3, 128-bit key)
 *      - SHA-2:   bhash2_sha256_t (FIPS 180-4), bhash2_sha512_t (FIPS 180-4)
 *      - HMAC:    bhash2_hmac_sha256_t, bhash2_hmac_sha512_t (RFC 4231)
 *   3. Endian-deterministic structured hash_append helpers (bhash2_append_*),
 *      including IEEE-754 -0.0 == +0.0 canonicalization per Boost.Hash2.
 */

#ifndef BHASH2_H_INCLUDED
#define BHASH2_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BHASH2_API
#  if defined(BHASH2_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BHASH2_API static __attribute__((unused))
#    else
#      define BHASH2_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BHASH2_SHARED_BUILD)
#      define BHASH2_API __declspec(dllexport)
#    elif defined(BHASH2_SHARED)
#      define BHASH2_API __declspec(dllimport)
#    else
#      define BHASH2_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BHASH2_API __attribute__((visibility("default")))
#  else
#    define BHASH2_API
#  endif
#endif

/* -------------------------------------------------------------------------
 * Digest & Block Size Constants
 * ------------------------------------------------------------------------- */
#define BHASH2_SHA256_BLOCK_SIZE  64u
#define BHASH2_SHA256_DIGEST_SIZE 32u
#define BHASH2_SHA512_BLOCK_SIZE  128u
#define BHASH2_SHA512_DIGEST_SIZE 64u
#define BHASH2_SIPHASH_KEY_SIZE   16u

/* =========================================================================
 * 1. Unified Polymorphic Streaming Hasher Interface (bhash2_hasher_t)
 * ========================================================================= */
typedef struct bhash2_vtable {
    void     (*update)(void *ctx, const void *data, size_t len);
    uint32_t (*result_u32)(void *ctx);
    uint64_t (*result_u64)(void *ctx);
    size_t   (*result_bytes)(void *ctx, uint8_t *out, size_t out_len);
    void     (*reset)(void *ctx);
    size_t   digest_size;
} bhash2_vtable_t;

typedef struct bhash2_hasher {
    const bhash2_vtable_t *vt;
    void                  *ctx;
} bhash2_hasher_t;

BHASH2_API void     bhash2_hasher_update(bhash2_hasher_t *h, const void *data, size_t len);
BHASH2_API uint32_t bhash2_hasher_result_u32(bhash2_hasher_t *h);
BHASH2_API uint64_t bhash2_hasher_result_u64(bhash2_hasher_t *h);
BHASH2_API size_t   bhash2_hasher_result_bytes(bhash2_hasher_t *h, uint8_t *out, size_t out_len);
BHASH2_API void     bhash2_hasher_reset(bhash2_hasher_t *h);
BHASH2_API size_t   bhash2_hasher_digest_size(const bhash2_hasher_t *h);

/* =========================================================================
 * 2A. FNV-1a (32-bit and 64-bit)
 * ========================================================================= */
#define BHASH2_FNV1A32_OFFSET 0x811c9dc5u
#define BHASH2_FNV1A32_PRIME  0x01000193u
#define BHASH2_FNV1A64_OFFSET 0xcbf29ce484222325ull
#define BHASH2_FNV1A64_PRIME  0x00000100000001b3ull

typedef struct bhash2_fnv1a32 {
    uint32_t state;
    uint32_t initial;
} bhash2_fnv1a32_t;

typedef struct bhash2_fnv1a64 {
    uint64_t state;
    uint64_t initial;
} bhash2_fnv1a64_t;

BHASH2_API void            bhash2_fnv1a32_init(bhash2_fnv1a32_t *h);
BHASH2_API void            bhash2_fnv1a32_init_seeded(bhash2_fnv1a32_t *h, uint32_t seed);
BHASH2_API void            bhash2_fnv1a32_reset(bhash2_fnv1a32_t *h);
BHASH2_API void            bhash2_fnv1a32_update(bhash2_fnv1a32_t *h, const void *data, size_t len);
BHASH2_API uint32_t        bhash2_fnv1a32_result(const bhash2_fnv1a32_t *h);
BHASH2_API uint32_t        bhash2_fnv1a32_oneshot(const void *data, size_t len);
BHASH2_API bhash2_hasher_t bhash2_hasher_from_fnv1a32(bhash2_fnv1a32_t *h);

BHASH2_API void            bhash2_fnv1a64_init(bhash2_fnv1a64_t *h);
BHASH2_API void            bhash2_fnv1a64_init_seeded(bhash2_fnv1a64_t *h, uint64_t seed);
BHASH2_API void            bhash2_fnv1a64_reset(bhash2_fnv1a64_t *h);
BHASH2_API void            bhash2_fnv1a64_update(bhash2_fnv1a64_t *h, const void *data, size_t len);
BHASH2_API uint64_t        bhash2_fnv1a64_result(const bhash2_fnv1a64_t *h);
BHASH2_API uint64_t        bhash2_fnv1a64_oneshot(const void *data, size_t len);
BHASH2_API bhash2_hasher_t bhash2_hasher_from_fnv1a64(bhash2_fnv1a64_t *h);

/* =========================================================================
 * 2B. xxHash (XXH32 and XXH64)
 * ========================================================================= */
typedef struct bhash2_xxh32 {
    uint64_t total_len;
    uint32_t seed;
    uint32_t v1;
    uint32_t v2;
    uint32_t v3;
    uint32_t v4;
    uint8_t  mem[16];
    size_t   mem_size;
} bhash2_xxh32_t;

typedef struct bhash2_xxh64 {
    uint64_t total_len;
    uint64_t seed;
    uint64_t v1;
    uint64_t v2;
    uint64_t v3;
    uint64_t v4;
    uint8_t  mem[32];
    size_t   mem_size;
} bhash2_xxh64_t;

BHASH2_API void            bhash2_xxh32_init(bhash2_xxh32_t *h, uint32_t seed);
BHASH2_API void            bhash2_xxh32_reset(bhash2_xxh32_t *h);
BHASH2_API void            bhash2_xxh32_update(bhash2_xxh32_t *h, const void *data, size_t len);
BHASH2_API uint32_t        bhash2_xxh32_result(const bhash2_xxh32_t *h);
BHASH2_API uint32_t        bhash2_xxh32_oneshot(const void *data, size_t len, uint32_t seed);
BHASH2_API bhash2_hasher_t bhash2_hasher_from_xxh32(bhash2_xxh32_t *h);

BHASH2_API void            bhash2_xxh64_init(bhash2_xxh64_t *h, uint64_t seed);
BHASH2_API void            bhash2_xxh64_reset(bhash2_xxh64_t *h);
BHASH2_API void            bhash2_xxh64_update(bhash2_xxh64_t *h, const void *data, size_t len);
BHASH2_API uint64_t        bhash2_xxh64_result(const bhash2_xxh64_t *h);
BHASH2_API uint64_t        bhash2_xxh64_oneshot(const void *data, size_t len, uint64_t seed);
BHASH2_API bhash2_hasher_t bhash2_hasher_from_xxh64(bhash2_xxh64_t *h);

/* =========================================================================
 * 2C. SipHash (SipHash-2-4 and SipHash-1-3, 128-bit Key)
 * ========================================================================= */
typedef struct bhash2_siphash {
    uint64_t k0;
    uint64_t k1;
    uint64_t v0;
    uint64_t v1;
    uint64_t v2;
    uint64_t v3;
    uint64_t total_len;
    uint8_t  tail[8];
    size_t   tail_len;
    uint8_t  c_rounds;
    uint8_t  d_rounds;
} bhash2_siphash_t;

BHASH2_API void bhash2_siphash24_init(bhash2_siphash_t *h, const uint8_t key[BHASH2_SIPHASH_KEY_SIZE]);
BHASH2_API void bhash2_siphash24_init_keys(bhash2_siphash_t *h, uint64_t k0, uint64_t k1);
BHASH2_API void bhash2_siphash13_init(bhash2_siphash_t *h, const uint8_t key[BHASH2_SIPHASH_KEY_SIZE]);
BHASH2_API void bhash2_siphash13_init_keys(bhash2_siphash_t *h, uint64_t k0, uint64_t k1);

BHASH2_API void            bhash2_siphash_reset(bhash2_siphash_t *h);
BHASH2_API void            bhash2_siphash_update(bhash2_siphash_t *h, const void *data, size_t len);
BHASH2_API uint64_t        bhash2_siphash_result(const bhash2_siphash_t *h);
BHASH2_API uint64_t        bhash2_siphash24_oneshot(
    const void   *data,
    size_t        len,
    const uint8_t key[BHASH2_SIPHASH_KEY_SIZE]);
BHASH2_API uint64_t        bhash2_siphash13_oneshot(
    const void   *data,
    size_t        len,
    const uint8_t key[BHASH2_SIPHASH_KEY_SIZE]);
BHASH2_API bhash2_hasher_t bhash2_hasher_from_siphash(bhash2_siphash_t *h);

/* =========================================================================
 * 2D. SHA-2 (SHA-256 and SHA-512 per NIST FIPS 180-4)
 * ========================================================================= */
typedef struct bhash2_sha256 {
    uint32_t state[8];
    uint64_t total_bytes;
    uint8_t  buf[BHASH2_SHA256_BLOCK_SIZE];
    size_t   buf_len;
} bhash2_sha256_t;

typedef struct bhash2_sha512 {
    uint64_t state[8];
    uint64_t total_bytes_lo;
    uint64_t total_bytes_hi;
    uint8_t  buf[BHASH2_SHA512_BLOCK_SIZE];
    size_t   buf_len;
} bhash2_sha512_t;

BHASH2_API void bhash2_sha256_init(bhash2_sha256_t *h);
BHASH2_API void bhash2_sha256_reset(bhash2_sha256_t *h);
BHASH2_API void bhash2_sha256_update(bhash2_sha256_t *h, const void *data, size_t len);
BHASH2_API void bhash2_sha256_result(const bhash2_sha256_t *h, uint8_t out[BHASH2_SHA256_DIGEST_SIZE]);
BHASH2_API void bhash2_sha256_final(bhash2_sha256_t *h, uint8_t out[BHASH2_SHA256_DIGEST_SIZE]);
BHASH2_API void bhash2_sha256_oneshot(const void *data, size_t len, uint8_t out[BHASH2_SHA256_DIGEST_SIZE]);
BHASH2_API bhash2_hasher_t bhash2_hasher_from_sha256(bhash2_sha256_t *h);

BHASH2_API void bhash2_sha512_init(bhash2_sha512_t *h);
BHASH2_API void bhash2_sha512_reset(bhash2_sha512_t *h);
BHASH2_API void bhash2_sha512_update(bhash2_sha512_t *h, const void *data, size_t len);
BHASH2_API void bhash2_sha512_result(const bhash2_sha512_t *h, uint8_t out[BHASH2_SHA512_DIGEST_SIZE]);
BHASH2_API void bhash2_sha512_final(bhash2_sha512_t *h, uint8_t out[BHASH2_SHA512_DIGEST_SIZE]);
BHASH2_API void bhash2_sha512_oneshot(const void *data, size_t len, uint8_t out[BHASH2_SHA512_DIGEST_SIZE]);
BHASH2_API bhash2_hasher_t bhash2_hasher_from_sha512(bhash2_sha512_t *h);

/* =========================================================================
 * 2E. HMAC (HMAC-SHA256 and HMAC-SHA512 per RFC 4231 / boost::hash2::hmac)
 * ========================================================================= */
typedef struct bhash2_hmac_sha256 {
    bhash2_sha256_t inner;
    bhash2_sha256_t inner_init;
    bhash2_sha256_t outer_init;
} bhash2_hmac_sha256_t;

typedef struct bhash2_hmac_sha512 {
    bhash2_sha512_t inner;
    bhash2_sha512_t inner_init;
    bhash2_sha512_t outer_init;
} bhash2_hmac_sha512_t;

BHASH2_API void bhash2_hmac_sha256_init(bhash2_hmac_sha256_t *h, const void *key, size_t key_len);
BHASH2_API void bhash2_hmac_sha256_reset(bhash2_hmac_sha256_t *h);
BHASH2_API void bhash2_hmac_sha256_update(bhash2_hmac_sha256_t *h, const void *data, size_t len);
BHASH2_API void bhash2_hmac_sha256_result(
    const bhash2_hmac_sha256_t *h,
    uint8_t                     out[BHASH2_SHA256_DIGEST_SIZE]);
BHASH2_API void bhash2_hmac_sha256_final(
    bhash2_hmac_sha256_t *h,
    uint8_t               out[BHASH2_SHA256_DIGEST_SIZE]);
BHASH2_API void bhash2_hmac_sha256_oneshot(
    const void *key,
    size_t      key_len,
    const void *data,
    size_t      data_len,
    uint8_t     out[BHASH2_SHA256_DIGEST_SIZE]);
BHASH2_API bhash2_hasher_t bhash2_hasher_from_hmac_sha256(bhash2_hmac_sha256_t *h);

BHASH2_API void bhash2_hmac_sha512_init(bhash2_hmac_sha512_t *h, const void *key, size_t key_len);
BHASH2_API void bhash2_hmac_sha512_reset(bhash2_hmac_sha512_t *h);
BHASH2_API void bhash2_hmac_sha512_update(bhash2_hmac_sha512_t *h, const void *data, size_t len);
BHASH2_API void bhash2_hmac_sha512_result(
    const bhash2_hmac_sha512_t *h,
    uint8_t                     out[BHASH2_SHA512_DIGEST_SIZE]);
BHASH2_API void bhash2_hmac_sha512_final(
    bhash2_hmac_sha512_t *h,
    uint8_t               out[BHASH2_SHA512_DIGEST_SIZE]);
BHASH2_API void bhash2_hmac_sha512_oneshot(
    const void *key,
    size_t      key_len,
    const void *data,
    size_t      data_len,
    uint8_t     out[BHASH2_SHA512_DIGEST_SIZE]);
BHASH2_API bhash2_hasher_t bhash2_hasher_from_hmac_sha512(bhash2_hmac_sha512_t *h);

/* =========================================================================
 * 3. Endian-Deterministic Structured hash_append Helpers
 * ========================================================================= */
BHASH2_API void bhash2_append_bool(bhash2_hasher_t *h, bool v);
BHASH2_API void bhash2_append_u8(bhash2_hasher_t *h, uint8_t v);
BHASH2_API void bhash2_append_u16(bhash2_hasher_t *h, uint16_t v);
BHASH2_API void bhash2_append_u32(bhash2_hasher_t *h, uint32_t v);
BHASH2_API void bhash2_append_u64(bhash2_hasher_t *h, uint64_t v);
BHASH2_API void bhash2_append_i8(bhash2_hasher_t *h, int8_t v);
BHASH2_API void bhash2_append_i16(bhash2_hasher_t *h, int16_t v);
BHASH2_API void bhash2_append_i32(bhash2_hasher_t *h, int32_t v);
BHASH2_API void bhash2_append_i64(bhash2_hasher_t *h, int64_t v);
BHASH2_API void bhash2_append_f32(bhash2_hasher_t *h, float v);
BHASH2_API void bhash2_append_f64(bhash2_hasher_t *h, double v);
BHASH2_API void bhash2_append_bytes(bhash2_hasher_t *h, const void *data, size_t len);
BHASH2_API void bhash2_append_sized_bytes(bhash2_hasher_t *h, const void *data, size_t len);
BHASH2_API void bhash2_append_str(bhash2_hasher_t *h, const char *cstr);

#ifdef __cplusplus
}
#endif

#endif /* BHASH2_H_INCLUDED */

#ifdef BHASH2_IMPLEMENTATION
#ifndef BHASH2_IMPLEMENTATION_INCLUDED
#define BHASH2_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BHASH2_AMALGAMATED 1

/* --- Begin bhash2_internal.h --- */
/*
 * bhash2_internal.h - Unaligned endian-safe load/store & bit-rotation helpers
 */

#ifndef BHASH2_INTERNAL_H_INCLUDED
#define BHASH2_INTERNAL_H_INCLUDED

#include <string.h>

#ifndef BHASH2_INTERNAL
#  if defined(BHASH2_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BHASH2_INTERNAL static __attribute__((unused))
#    else
#      define BHASH2_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BHASH2_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BHASH2_INTERNAL
#  endif
#endif

static inline uint32_t bhash2_rotl32(uint32_t x, unsigned int r) {
    return (x << (r & 31u)) | (x >> ((32u - r) & 31u));
}

static inline uint32_t bhash2_rotr32(uint32_t x, unsigned int r) {
    return (x >> (r & 31u)) | (x << ((32u - r) & 31u));
}

static inline uint64_t bhash2_rotl64(uint64_t x, unsigned int r) {
    return (x << (r & 63u)) | (x >> ((64u - r) & 63u));
}

static inline uint64_t bhash2_rotr64(uint64_t x, unsigned int r) {
    return (x >> (r & 63u)) | (x << ((64u - r) & 63u));
}

static inline uint32_t bhash2_load_le32(const uint8_t *p) {
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static inline uint64_t bhash2_load_le64(const uint8_t *p) {
    return ((uint64_t)p[0]) |
           ((uint64_t)p[1] << 8) |
           ((uint64_t)p[2] << 16) |
           ((uint64_t)p[3] << 24) |
           ((uint64_t)p[4] << 32) |
           ((uint64_t)p[5] << 40) |
           ((uint64_t)p[6] << 48) |
           ((uint64_t)p[7] << 56);
}

static inline void bhash2_store_le16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
}

static inline void bhash2_store_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static inline void bhash2_store_le64(uint8_t *p, uint64_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
    p[4] = (uint8_t)((v >> 32) & 0xffu);
    p[5] = (uint8_t)((v >> 40) & 0xffu);
    p[6] = (uint8_t)((v >> 48) & 0xffu);
    p[7] = (uint8_t)((v >> 56) & 0xffu);
}

static inline uint32_t bhash2_load_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) |
           ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) |
           ((uint32_t)p[3]);
}

static inline uint64_t bhash2_load_be64(const uint8_t *p) {
    return ((uint64_t)p[0] << 56) |
           ((uint64_t)p[1] << 48) |
           ((uint64_t)p[2] << 40) |
           ((uint64_t)p[3] << 32) |
           ((uint64_t)p[4] << 24) |
           ((uint64_t)p[5] << 16) |
           ((uint64_t)p[6] << 8) |
           ((uint64_t)p[7]);
}

static inline void bhash2_store_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xffu);
    p[1] = (uint8_t)((v >> 16) & 0xffu);
    p[2] = (uint8_t)((v >> 8) & 0xffu);
    p[3] = (uint8_t)(v & 0xffu);
}

static inline void bhash2_store_be64(uint8_t *p, uint64_t v) {
    p[0] = (uint8_t)((v >> 56) & 0xffu);
    p[1] = (uint8_t)((v >> 48) & 0xffu);
    p[2] = (uint8_t)((v >> 40) & 0xffu);
    p[3] = (uint8_t)((v >> 32) & 0xffu);
    p[4] = (uint8_t)((v >> 24) & 0xffu);
    p[5] = (uint8_t)((v >> 16) & 0xffu);
    p[6] = (uint8_t)((v >> 8) & 0xffu);
    p[7] = (uint8_t)(v & 0xffu);
}

#endif /* BHASH2_INTERNAL_H_INCLUDED */
/* --- End bhash2_internal.h --- */

/* --- Begin bhash2_fast.c --- */
/*
 * bhash2_fast.c - FNV-1a (32/64), xxHash (XXH32/XXH64), and SipHash (2-4 / 1-3)
 */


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
/* --- End bhash2_fast.c --- */

/* --- Begin bhash2_crypto.c --- */
/*
 * bhash2_crypto.c - SHA-256, SHA-512 (FIPS 180-4) and HMAC-SHA256, HMAC-SHA512 (RFC 4231)
 */


/* =========================================================================
 * 2D.1 SHA-256 (NIST FIPS 180-4)
 * ========================================================================= */
static const uint32_t bhash2_sha256_k[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
    0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
    0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
    0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
    0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

static inline uint32_t bhash2_sha256_ch(uint32_t x, uint32_t y, uint32_t z) {
    return (x & y) ^ ((~x) & z);
}

static inline uint32_t bhash2_sha256_maj(uint32_t x, uint32_t y, uint32_t z) {
    return (x & y) ^ (x & z) ^ (y & z);
}

static inline uint32_t bhash2_sha256_big_sig0(uint32_t x) {
    return bhash2_rotr32(x, 2u) ^ bhash2_rotr32(x, 13u) ^ bhash2_rotr32(x, 22u);
}

static inline uint32_t bhash2_sha256_big_sig1(uint32_t x) {
    return bhash2_rotr32(x, 6u) ^ bhash2_rotr32(x, 11u) ^ bhash2_rotr32(x, 25u);
}

static inline uint32_t bhash2_sha256_small_sig0(uint32_t x) {
    return bhash2_rotr32(x, 7u) ^ bhash2_rotr32(x, 18u) ^ (x >> 3);
}

static inline uint32_t bhash2_sha256_small_sig1(uint32_t x) {
    return bhash2_rotr32(x, 17u) ^ bhash2_rotr32(x, 19u) ^ (x >> 10);
}

static void bhash2_sha256_compress(uint32_t state[8], const uint8_t block[64]) {
    uint32_t w[64];
    for (size_t i = 0u; i < 16u; ++i) {
        w[i] = bhash2_load_be32(block + 4u * i);
    }
    for (size_t i = 16u; i < 64u; ++i) {
        w[i] = bhash2_sha256_small_sig1(w[i - 2u]) +
               w[i - 7u] +
               bhash2_sha256_small_sig0(w[i - 15u]) +
               w[i - 16u];
    }

    uint32_t a = state[0];
    uint32_t b = state[1];
    uint32_t c = state[2];
    uint32_t d = state[3];
    uint32_t e = state[4];
    uint32_t f = state[5];
    uint32_t g = state[6];
    uint32_t h = state[7];

    for (size_t i = 0u; i < 64u; ++i) {
        uint32_t t1 = h + bhash2_sha256_big_sig1(e) + bhash2_sha256_ch(e, f, g) +
                      bhash2_sha256_k[i] + w[i];
        uint32_t t2 = bhash2_sha256_big_sig0(a) + bhash2_sha256_maj(a, b, c);
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
}

BHASH2_API void bhash2_sha256_init(bhash2_sha256_t *h) {
    if (!h) return;
    h->state[0]    = 0x6a09e667u;
    h->state[1]    = 0xbb67ae85u;
    h->state[2]    = 0x3c6ef372u;
    h->state[3]    = 0xa54ff53au;
    h->state[4]    = 0x510e527fu;
    h->state[5]    = 0x9b05688cu;
    h->state[6]    = 0x1f83d9abu;
    h->state[7]    = 0x5be0cd19u;
    h->total_bytes = 0ull;
    h->buf_len     = 0u;
}

BHASH2_API void bhash2_sha256_reset(bhash2_sha256_t *h) {
    bhash2_sha256_init(h);
}

BHASH2_API void bhash2_sha256_update(bhash2_sha256_t *h, const void *data, size_t len) {
    if (!h || len == 0u || !data) return;
    const uint8_t *p = (const uint8_t *)data;
    h->total_bytes += (uint64_t)len;

    if (h->buf_len > 0u) {
        size_t need = BHASH2_SHA256_BLOCK_SIZE - h->buf_len;
        if (len < need) {
            memcpy(h->buf + h->buf_len, p, len);
            h->buf_len += len;
            return;
        }
        memcpy(h->buf + h->buf_len, p, need);
        bhash2_sha256_compress(h->state, h->buf);
        p   += need;
        len -= need;
        h->buf_len = 0u;
    }

    while (len >= BHASH2_SHA256_BLOCK_SIZE) {
        bhash2_sha256_compress(h->state, p);
        p   += BHASH2_SHA256_BLOCK_SIZE;
        len -= BHASH2_SHA256_BLOCK_SIZE;
    }

    if (len > 0u) {
        memcpy(h->buf, p, len);
        h->buf_len = len;
    }
}

BHASH2_API void bhash2_sha256_result(
    const bhash2_sha256_t *h,
    uint8_t                out[BHASH2_SHA256_DIGEST_SIZE])
{
    if (!out) return;
    if (!h) {
        memset(out, 0, BHASH2_SHA256_DIGEST_SIZE);
        return;
    }

    bhash2_sha256_t tmp = *h;
    uint64_t bit_len = tmp.total_bytes << 3;

    tmp.buf[tmp.buf_len++] = 0x80u;
    if (tmp.buf_len > 56u) {
        memset(tmp.buf + tmp.buf_len, 0, BHASH2_SHA256_BLOCK_SIZE - tmp.buf_len);
        bhash2_sha256_compress(tmp.state, tmp.buf);
        tmp.buf_len = 0u;
    }
    memset(tmp.buf + tmp.buf_len, 0, 56u - tmp.buf_len);
    bhash2_store_be64(tmp.buf + 56u, bit_len);
    bhash2_sha256_compress(tmp.state, tmp.buf);

    for (size_t i = 0u; i < 8u; ++i) {
        bhash2_store_be32(out + 4u * i, tmp.state[i]);
    }
}

BHASH2_API void bhash2_sha256_final(
    bhash2_sha256_t *h,
    uint8_t          out[BHASH2_SHA256_DIGEST_SIZE])
{
    bhash2_sha256_result(h, out);
    bhash2_sha256_reset(h);
}

BHASH2_API void bhash2_sha256_oneshot(
    const void *data,
    size_t      len,
    uint8_t     out[BHASH2_SHA256_DIGEST_SIZE])
{
    bhash2_sha256_t h;
    bhash2_sha256_init(&h);
    bhash2_sha256_update(&h, data, len);
    bhash2_sha256_result(&h, out);
}

/* =========================================================================
 * 2D.2 SHA-512 (NIST FIPS 180-4)
 * ========================================================================= */
static const uint64_t bhash2_sha512_k[80] = {
    0x428a2f98d728ae22ull, 0x7137449123ef65cdull, 0xb5c0fbcfec4d3b2full, 0xe9b5dba58189dbbcull,
    0x3956c25bf348b538ull, 0x59f111f1b605d019ull, 0x923f82a4af194f9bull, 0xab1c5ed5da6d8118ull,
    0xd807aa98a3030242ull, 0x12835b0145706fbeull, 0x243185be4ee4b28cull, 0x550c7dc3d5ffb4e2ull,
    0x72be5d74f27b896full, 0x80deb1fe3b1696b1ull, 0x9bdc06a725c71235ull, 0xc19bf174cf692694ull,
    0xe49b69c19ef14ad2ull, 0xefbe4786384f25e3ull, 0x0fc19dc68b8cd5b5ull, 0x240ca1cc77ac9c65ull,
    0x2de92c6f592b0275ull, 0x4a7484aa6ea6e483ull, 0x5cb0a9dcbd41fbd4ull, 0x76f988da831153b5ull,
    0x983e5152ee66dfabull, 0xa831c66d2db43210ull, 0xb00327c898fb213full, 0xbf597fc7beef0ee4ull,
    0xc6e00bf33da88fc2ull, 0xd5a79147930aa725ull, 0x06ca6351e003826full, 0x142929670a0e6e70ull,
    0x27b70a8546d22ffcull, 0x2e1b21385c26c926ull, 0x4d2c6dfc5ac42aedull, 0x53380d139d95b3dfull,
    0x650a73548baf63deull, 0x766a0abb3c77b2a8ull, 0x81c2c92e47edaee6ull, 0x92722c851482353bull,
    0xa2bfe8a14cf10364ull, 0xa81a664bbc423001ull, 0xc24b8b70d0f89791ull, 0xc76c51a30654be30ull,
    0xd192e819d6ef5218ull, 0xd69906245565a910ull, 0xf40e35855771202aull, 0x106aa07032bbd1b8ull,
    0x19a4c116b8d2d0c8ull, 0x1e376c085141ab53ull, 0x2748774cdf8eeb99ull, 0x34b0bcb5e19b48a8ull,
    0x391c0cb3c5c95a63ull, 0x4ed8aa4ae3418acbull, 0x5b9cca4f7763e373ull, 0x682e6ff3d6b2b8a3ull,
    0x748f82ee5defb2fcull, 0x78a5636f43172f60ull, 0x84c87814a1f0ab72ull, 0x8cc702081a6439ecull,
    0x90befffa23631e28ull, 0xa4506cebde82bde9ull, 0xbef9a3f7b2c67915ull, 0xc67178f2e372532bull,
    0xca273eceea26619cull, 0xd186b8c721c0c207ull, 0xeada7dd6cde0eb1eull, 0xf57d4f7fee6ed178ull,
    0x06f067aa72176fbaull, 0x0a637dc5a2c898a6ull, 0x113f9804bef90daeull, 0x1b710b35131c471bull,
    0x28db77f523047d84ull, 0x32caab7b40c72493ull, 0x3c9ebe0a15c9bebcull, 0x431d67c49c100d4cull,
    0x4cc5d4becb3e42b6ull, 0x597f299cfc657e2aull, 0x5fcb6fab3ad6faecull, 0x6c44198c4a475817ull
};

static inline uint64_t bhash2_sha512_ch(uint64_t x, uint64_t y, uint64_t z) {
    return (x & y) ^ ((~x) & z);
}

static inline uint64_t bhash2_sha512_maj(uint64_t x, uint64_t y, uint64_t z) {
    return (x & y) ^ (x & z) ^ (y & z);
}

static inline uint64_t bhash2_sha512_big_sig0(uint64_t x) {
    return bhash2_rotr64(x, 28u) ^ bhash2_rotr64(x, 34u) ^ bhash2_rotr64(x, 39u);
}

static inline uint64_t bhash2_sha512_big_sig1(uint64_t x) {
    return bhash2_rotr64(x, 14u) ^ bhash2_rotr64(x, 18u) ^ bhash2_rotr64(x, 41u);
}

static inline uint64_t bhash2_sha512_small_sig0(uint64_t x) {
    return bhash2_rotr64(x, 1u) ^ bhash2_rotr64(x, 8u) ^ (x >> 7);
}

static inline uint64_t bhash2_sha512_small_sig1(uint64_t x) {
    return bhash2_rotr64(x, 19u) ^ bhash2_rotr64(x, 61u) ^ (x >> 6);
}

static void bhash2_sha512_compress(uint64_t state[8], const uint8_t block[128]) {
    uint64_t w[80];
    for (size_t i = 0u; i < 16u; ++i) {
        w[i] = bhash2_load_be64(block + 8u * i);
    }
    for (size_t i = 16u; i < 80u; ++i) {
        w[i] = bhash2_sha512_small_sig1(w[i - 2u]) +
               w[i - 7u] +
               bhash2_sha512_small_sig0(w[i - 15u]) +
               w[i - 16u];
    }

    uint64_t a = state[0];
    uint64_t b = state[1];
    uint64_t c = state[2];
    uint64_t d = state[3];
    uint64_t e = state[4];
    uint64_t f = state[5];
    uint64_t g = state[6];
    uint64_t h = state[7];

    for (size_t i = 0u; i < 80u; ++i) {
        uint64_t t1 = h + bhash2_sha512_big_sig1(e) + bhash2_sha512_ch(e, f, g) +
                      bhash2_sha512_k[i] + w[i];
        uint64_t t2 = bhash2_sha512_big_sig0(a) + bhash2_sha512_maj(a, b, c);
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
}

BHASH2_API void bhash2_sha512_init(bhash2_sha512_t *h) {
    if (!h) return;
    h->state[0]       = 0x6a09e667f3bcc908ull;
    h->state[1]       = 0xbb67ae8584caa73bull;
    h->state[2]       = 0x3c6ef372fe94f82bull;
    h->state[3]       = 0xa54ff53a5f1d36f1ull;
    h->state[4]       = 0x510e527fade682d1ull;
    h->state[5]       = 0x9b05688c2b3e6c1full;
    h->state[6]       = 0x1f83d9abfb41bd6bull;
    h->state[7]       = 0x5be0cd19137e2179ull;
    h->total_bytes_lo = 0ull;
    h->total_bytes_hi = 0ull;
    h->buf_len        = 0u;
}

BHASH2_API void bhash2_sha512_reset(bhash2_sha512_t *h) {
    bhash2_sha512_init(h);
}

BHASH2_API void bhash2_sha512_update(bhash2_sha512_t *h, const void *data, size_t len) {
    if (!h || len == 0u || !data) return;
    const uint8_t *p = (const uint8_t *)data;
    uint64_t prev_lo = h->total_bytes_lo;
    h->total_bytes_lo += (uint64_t)len;
    if (h->total_bytes_lo < prev_lo) {
        h->total_bytes_hi++;
    }

    if (h->buf_len > 0u) {
        size_t need = BHASH2_SHA512_BLOCK_SIZE - h->buf_len;
        if (len < need) {
            memcpy(h->buf + h->buf_len, p, len);
            h->buf_len += len;
            return;
        }
        memcpy(h->buf + h->buf_len, p, need);
        bhash2_sha512_compress(h->state, h->buf);
        p   += need;
        len -= need;
        h->buf_len = 0u;
    }

    while (len >= BHASH2_SHA512_BLOCK_SIZE) {
        bhash2_sha512_compress(h->state, p);
        p   += BHASH2_SHA512_BLOCK_SIZE;
        len -= BHASH2_SHA512_BLOCK_SIZE;
    }

    if (len > 0u) {
        memcpy(h->buf, p, len);
        h->buf_len = len;
    }
}

BHASH2_API void bhash2_sha512_result(
    const bhash2_sha512_t *h,
    uint8_t                out[BHASH2_SHA512_DIGEST_SIZE])
{
    if (!out) return;
    if (!h) {
        memset(out, 0, BHASH2_SHA512_DIGEST_SIZE);
        return;
    }

    bhash2_sha512_t tmp = *h;
    uint64_t bit_hi = (tmp.total_bytes_hi << 3) | (tmp.total_bytes_lo >> 61);
    uint64_t bit_lo = (tmp.total_bytes_lo << 3);

    tmp.buf[tmp.buf_len++] = 0x80u;
    if (tmp.buf_len > 112u) {
        memset(tmp.buf + tmp.buf_len, 0, BHASH2_SHA512_BLOCK_SIZE - tmp.buf_len);
        bhash2_sha512_compress(tmp.state, tmp.buf);
        tmp.buf_len = 0u;
    }
    memset(tmp.buf + tmp.buf_len, 0, 112u - tmp.buf_len);
    bhash2_store_be64(tmp.buf + 112u, bit_hi);
    bhash2_store_be64(tmp.buf + 120u, bit_lo);
    bhash2_sha512_compress(tmp.state, tmp.buf);

    for (size_t i = 0u; i < 8u; ++i) {
        bhash2_store_be64(out + 8u * i, tmp.state[i]);
    }
}

BHASH2_API void bhash2_sha512_final(
    bhash2_sha512_t *h,
    uint8_t          out[BHASH2_SHA512_DIGEST_SIZE])
{
    bhash2_sha512_result(h, out);
    bhash2_sha512_reset(h);
}

BHASH2_API void bhash2_sha512_oneshot(
    const void *data,
    size_t      len,
    uint8_t     out[BHASH2_SHA512_DIGEST_SIZE])
{
    bhash2_sha512_t h;
    bhash2_sha512_init(&h);
    bhash2_sha512_update(&h, data, len);
    bhash2_sha512_result(&h, out);
}

/* =========================================================================
 * 2E. HMAC-SHA256 & HMAC-SHA512 (RFC 4231 / boost::hash2::hmac)
 * ========================================================================= */
BHASH2_API void bhash2_hmac_sha256_init(bhash2_hmac_sha256_t *h, const void *key, size_t key_len) {
    if (!h) return;
    uint8_t k_block[BHASH2_SHA256_BLOCK_SIZE];
    memset(k_block, 0, sizeof(k_block));

    if (key_len > BHASH2_SHA256_BLOCK_SIZE) {
        bhash2_sha256_oneshot(key, key_len, k_block);
    } else if (key_len > 0u && key) {
        memcpy(k_block, key, key_len);
    }

    uint8_t ipad[BHASH2_SHA256_BLOCK_SIZE];
    uint8_t opad[BHASH2_SHA256_BLOCK_SIZE];
    for (size_t i = 0u; i < BHASH2_SHA256_BLOCK_SIZE; ++i) {
        ipad[i] = (uint8_t)(k_block[i] ^ 0x36u);
        opad[i] = (uint8_t)(k_block[i] ^ 0x5cu);
    }

    bhash2_sha256_init(&h->inner_init);
    bhash2_sha256_update(&h->inner_init, ipad, sizeof(ipad));

    bhash2_sha256_init(&h->outer_init);
    bhash2_sha256_update(&h->outer_init, opad, sizeof(opad));

    h->inner = h->inner_init;
}

BHASH2_API void bhash2_hmac_sha256_reset(bhash2_hmac_sha256_t *h) {
    if (h) h->inner = h->inner_init;
}

BHASH2_API void bhash2_hmac_sha256_update(
    bhash2_hmac_sha256_t *h,
    const void           *data,
    size_t                len)
{
    if (h) bhash2_sha256_update(&h->inner, data, len);
}

BHASH2_API void bhash2_hmac_sha256_result(
    const bhash2_hmac_sha256_t *h,
    uint8_t                     out[BHASH2_SHA256_DIGEST_SIZE])
{
    if (!out) return;
    if (!h) {
        memset(out, 0, BHASH2_SHA256_DIGEST_SIZE);
        return;
    }

    uint8_t inner_digest[BHASH2_SHA256_DIGEST_SIZE];
    bhash2_sha256_result(&h->inner, inner_digest);

    bhash2_sha256_t outer = h->outer_init;
    bhash2_sha256_update(&outer, inner_digest, sizeof(inner_digest));
    bhash2_sha256_result(&outer, out);
}

BHASH2_API void bhash2_hmac_sha256_final(
    bhash2_hmac_sha256_t *h,
    uint8_t               out[BHASH2_SHA256_DIGEST_SIZE])
{
    bhash2_hmac_sha256_result(h, out);
    bhash2_hmac_sha256_reset(h);
}

BHASH2_API void bhash2_hmac_sha256_oneshot(
    const void *key,
    size_t      key_len,
    const void *data,
    size_t      data_len,
    uint8_t     out[BHASH2_SHA256_DIGEST_SIZE])
{
    bhash2_hmac_sha256_t h;
    bhash2_hmac_sha256_init(&h, key, key_len);
    bhash2_hmac_sha256_update(&h, data, data_len);
    bhash2_hmac_sha256_result(&h, out);
}

BHASH2_API void bhash2_hmac_sha512_init(bhash2_hmac_sha512_t *h, const void *key, size_t key_len) {
    if (!h) return;
    uint8_t k_block[BHASH2_SHA512_BLOCK_SIZE];
    memset(k_block, 0, sizeof(k_block));

    if (key_len > BHASH2_SHA512_BLOCK_SIZE) {
        bhash2_sha512_oneshot(key, key_len, k_block);
    } else if (key_len > 0u && key) {
        memcpy(k_block, key, key_len);
    }

    uint8_t ipad[BHASH2_SHA512_BLOCK_SIZE];
    uint8_t opad[BHASH2_SHA512_BLOCK_SIZE];
    for (size_t i = 0u; i < BHASH2_SHA512_BLOCK_SIZE; ++i) {
        ipad[i] = (uint8_t)(k_block[i] ^ 0x36u);
        opad[i] = (uint8_t)(k_block[i] ^ 0x5cu);
    }

    bhash2_sha512_init(&h->inner_init);
    bhash2_sha512_update(&h->inner_init, ipad, sizeof(ipad));

    bhash2_sha512_init(&h->outer_init);
    bhash2_sha512_update(&h->outer_init, opad, sizeof(opad));

    h->inner = h->inner_init;
}

BHASH2_API void bhash2_hmac_sha512_reset(bhash2_hmac_sha512_t *h) {
    if (h) h->inner = h->inner_init;
}

BHASH2_API void bhash2_hmac_sha512_update(
    bhash2_hmac_sha512_t *h,
    const void           *data,
    size_t                len)
{
    if (h) bhash2_sha512_update(&h->inner, data, len);
}

BHASH2_API void bhash2_hmac_sha512_result(
    const bhash2_hmac_sha512_t *h,
    uint8_t                     out[BHASH2_SHA512_DIGEST_SIZE])
{
    if (!out) return;
    if (!h) {
        memset(out, 0, BHASH2_SHA512_DIGEST_SIZE);
        return;
    }

    uint8_t inner_digest[BHASH2_SHA512_DIGEST_SIZE];
    bhash2_sha512_result(&h->inner, inner_digest);

    bhash2_sha512_t outer = h->outer_init;
    bhash2_sha512_update(&outer, inner_digest, sizeof(inner_digest));
    bhash2_sha512_result(&outer, out);
}

BHASH2_API void bhash2_hmac_sha512_final(
    bhash2_hmac_sha512_t *h,
    uint8_t               out[BHASH2_SHA512_DIGEST_SIZE])
{
    bhash2_hmac_sha512_result(h, out);
    bhash2_hmac_sha512_reset(h);
}

BHASH2_API void bhash2_hmac_sha512_oneshot(
    const void *key,
    size_t      key_len,
    const void *data,
    size_t      data_len,
    uint8_t     out[BHASH2_SHA512_DIGEST_SIZE])
{
    bhash2_hmac_sha512_t h;
    bhash2_hmac_sha512_init(&h, key, key_len);
    bhash2_hmac_sha512_update(&h, data, data_len);
    bhash2_hmac_sha512_result(&h, out);
}
/* --- End bhash2_crypto.c --- */

/* --- Begin bhash2_append.c --- */
/*
 * bhash2_append.c - Polymorphic bhash2_hasher_t vtables and structured hash_append helpers
 */


/* =========================================================================
 * 1. Polymorphic Hasher Dispatch
 * ========================================================================= */
BHASH2_API void bhash2_hasher_update(bhash2_hasher_t *h, const void *data, size_t len) {
    if (h && h->vt && h->vt->update) {
        h->vt->update(h->ctx, data, len);
    }
}

BHASH2_API uint32_t bhash2_hasher_result_u32(bhash2_hasher_t *h) {
    if (h && h->vt && h->vt->result_u32) {
        return h->vt->result_u32(h->ctx);
    }
    return 0u;
}

BHASH2_API uint64_t bhash2_hasher_result_u64(bhash2_hasher_t *h) {
    if (h && h->vt && h->vt->result_u64) {
        return h->vt->result_u64(h->ctx);
    }
    return 0ull;
}

BHASH2_API size_t bhash2_hasher_result_bytes(bhash2_hasher_t *h, uint8_t *out, size_t out_len) {
    if (h && h->vt && h->vt->result_bytes) {
        return h->vt->result_bytes(h->ctx, out, out_len);
    }
    if (out && out_len > 0u) {
        memset(out, 0, out_len);
    }
    return 0u;
}

BHASH2_API void bhash2_hasher_reset(bhash2_hasher_t *h) {
    if (h && h->vt && h->vt->reset) {
        h->vt->reset(h->ctx);
    }
}

BHASH2_API size_t bhash2_hasher_digest_size(const bhash2_hasher_t *h) {
    return (h && h->vt) ? h->vt->digest_size : 0u;
}

static size_t bhash2_copy_digest_bytes(
    const uint8_t *src,
    size_t         src_len,
    uint8_t       *out,
    size_t         out_len)
{
    if (out && out_len > 0u) {
        size_t n = (out_len < src_len) ? out_len : src_len;
        memcpy(out, src, n);
        if (out_len > n) {
            memset(out + n, 0, out_len - n);
        }
    }
    return src_len;
}

/* =========================================================================
 * 2. Vtable Adapters for All Concrete Hashers
 * ========================================================================= */

/* --- FNV-1a 32 --- */
static void bhash2_vt_fnv1a32_update(void *ctx, const void *data, size_t len) {
    bhash2_fnv1a32_update((bhash2_fnv1a32_t *)ctx, data, len);
}
static uint32_t bhash2_vt_fnv1a32_u32(void *ctx) {
    return bhash2_fnv1a32_result((const bhash2_fnv1a32_t *)ctx);
}
static uint64_t bhash2_vt_fnv1a32_u64(void *ctx) {
    return (uint64_t)bhash2_fnv1a32_result((const bhash2_fnv1a32_t *)ctx);
}
static size_t bhash2_vt_fnv1a32_bytes(void *ctx, uint8_t *out, size_t out_len) {
    uint8_t buf[4];
    bhash2_store_le32(buf, bhash2_fnv1a32_result((const bhash2_fnv1a32_t *)ctx));
    return bhash2_copy_digest_bytes(buf, 4u, out, out_len);
}
static void bhash2_vt_fnv1a32_reset(void *ctx) {
    bhash2_fnv1a32_reset((bhash2_fnv1a32_t *)ctx);
}
static const bhash2_vtable_t bhash2_g_vt_fnv1a32 = {
    bhash2_vt_fnv1a32_update,
    bhash2_vt_fnv1a32_u32,
    bhash2_vt_fnv1a32_u64,
    bhash2_vt_fnv1a32_bytes,
    bhash2_vt_fnv1a32_reset,
    4u
};
BHASH2_API bhash2_hasher_t bhash2_hasher_from_fnv1a32(bhash2_fnv1a32_t *h) {
    bhash2_hasher_t res = { &bhash2_g_vt_fnv1a32, h };
    return res;
}

/* --- FNV-1a 64 --- */
static void bhash2_vt_fnv1a64_update(void *ctx, const void *data, size_t len) {
    bhash2_fnv1a64_update((bhash2_fnv1a64_t *)ctx, data, len);
}
static uint32_t bhash2_vt_fnv1a64_u32(void *ctx) {
    return (uint32_t)bhash2_fnv1a64_result((const bhash2_fnv1a64_t *)ctx);
}
static uint64_t bhash2_vt_fnv1a64_u64(void *ctx) {
    return bhash2_fnv1a64_result((const bhash2_fnv1a64_t *)ctx);
}
static size_t bhash2_vt_fnv1a64_bytes(void *ctx, uint8_t *out, size_t out_len) {
    uint8_t buf[8];
    bhash2_store_le64(buf, bhash2_fnv1a64_result((const bhash2_fnv1a64_t *)ctx));
    return bhash2_copy_digest_bytes(buf, 8u, out, out_len);
}
static void bhash2_vt_fnv1a64_reset(void *ctx) {
    bhash2_fnv1a64_reset((bhash2_fnv1a64_t *)ctx);
}
static const bhash2_vtable_t bhash2_g_vt_fnv1a64 = {
    bhash2_vt_fnv1a64_update,
    bhash2_vt_fnv1a64_u32,
    bhash2_vt_fnv1a64_u64,
    bhash2_vt_fnv1a64_bytes,
    bhash2_vt_fnv1a64_reset,
    8u
};
BHASH2_API bhash2_hasher_t bhash2_hasher_from_fnv1a64(bhash2_fnv1a64_t *h) {
    bhash2_hasher_t res = { &bhash2_g_vt_fnv1a64, h };
    return res;
}

/* --- XXH32 --- */
static void bhash2_vt_xxh32_update(void *ctx, const void *data, size_t len) {
    bhash2_xxh32_update((bhash2_xxh32_t *)ctx, data, len);
}
static uint32_t bhash2_vt_xxh32_u32(void *ctx) {
    return bhash2_xxh32_result((const bhash2_xxh32_t *)ctx);
}
static uint64_t bhash2_vt_xxh32_u64(void *ctx) {
    return (uint64_t)bhash2_xxh32_result((const bhash2_xxh32_t *)ctx);
}
static size_t bhash2_vt_xxh32_bytes(void *ctx, uint8_t *out, size_t out_len) {
    uint8_t buf[4];
    bhash2_store_le32(buf, bhash2_xxh32_result((const bhash2_xxh32_t *)ctx));
    return bhash2_copy_digest_bytes(buf, 4u, out, out_len);
}
static void bhash2_vt_xxh32_reset(void *ctx) {
    bhash2_xxh32_reset((bhash2_xxh32_t *)ctx);
}
static const bhash2_vtable_t bhash2_g_vt_xxh32 = {
    bhash2_vt_xxh32_update,
    bhash2_vt_xxh32_u32,
    bhash2_vt_xxh32_u64,
    bhash2_vt_xxh32_bytes,
    bhash2_vt_xxh32_reset,
    4u
};
BHASH2_API bhash2_hasher_t bhash2_hasher_from_xxh32(bhash2_xxh32_t *h) {
    bhash2_hasher_t res = { &bhash2_g_vt_xxh32, h };
    return res;
}

/* --- XXH64 --- */
static void bhash2_vt_xxh64_update(void *ctx, const void *data, size_t len) {
    bhash2_xxh64_update((bhash2_xxh64_t *)ctx, data, len);
}
static uint32_t bhash2_vt_xxh64_u32(void *ctx) {
    return (uint32_t)bhash2_xxh64_result((const bhash2_xxh64_t *)ctx);
}
static uint64_t bhash2_vt_xxh64_u64(void *ctx) {
    return bhash2_xxh64_result((const bhash2_xxh64_t *)ctx);
}
static size_t bhash2_vt_xxh64_bytes(void *ctx, uint8_t *out, size_t out_len) {
    uint8_t buf[8];
    bhash2_store_le64(buf, bhash2_xxh64_result((const bhash2_xxh64_t *)ctx));
    return bhash2_copy_digest_bytes(buf, 8u, out, out_len);
}
static void bhash2_vt_xxh64_reset(void *ctx) {
    bhash2_xxh64_reset((bhash2_xxh64_t *)ctx);
}
static const bhash2_vtable_t bhash2_g_vt_xxh64 = {
    bhash2_vt_xxh64_update,
    bhash2_vt_xxh64_u32,
    bhash2_vt_xxh64_u64,
    bhash2_vt_xxh64_bytes,
    bhash2_vt_xxh64_reset,
    8u
};
BHASH2_API bhash2_hasher_t bhash2_hasher_from_xxh64(bhash2_xxh64_t *h) {
    bhash2_hasher_t res = { &bhash2_g_vt_xxh64, h };
    return res;
}

/* --- SipHash --- */
static void bhash2_vt_siphash_update(void *ctx, const void *data, size_t len) {
    bhash2_siphash_update((bhash2_siphash_t *)ctx, data, len);
}
static uint32_t bhash2_vt_siphash_u32(void *ctx) {
    return (uint32_t)bhash2_siphash_result((const bhash2_siphash_t *)ctx);
}
static uint64_t bhash2_vt_siphash_u64(void *ctx) {
    return bhash2_siphash_result((const bhash2_siphash_t *)ctx);
}
static size_t bhash2_vt_siphash_bytes(void *ctx, uint8_t *out, size_t out_len) {
    uint8_t buf[8];
    bhash2_store_le64(buf, bhash2_siphash_result((const bhash2_siphash_t *)ctx));
    return bhash2_copy_digest_bytes(buf, 8u, out, out_len);
}
static void bhash2_vt_siphash_reset(void *ctx) {
    bhash2_siphash_reset((bhash2_siphash_t *)ctx);
}
static const bhash2_vtable_t bhash2_g_vt_siphash = {
    bhash2_vt_siphash_update,
    bhash2_vt_siphash_u32,
    bhash2_vt_siphash_u64,
    bhash2_vt_siphash_bytes,
    bhash2_vt_siphash_reset,
    8u
};
BHASH2_API bhash2_hasher_t bhash2_hasher_from_siphash(bhash2_siphash_t *h) {
    bhash2_hasher_t res = { &bhash2_g_vt_siphash, h };
    return res;
}

/* --- SHA-256 --- */
static void bhash2_vt_sha256_update(void *ctx, const void *data, size_t len) {
    bhash2_sha256_update((bhash2_sha256_t *)ctx, data, len);
}
static uint32_t bhash2_vt_sha256_u32(void *ctx) {
    uint8_t digest[BHASH2_SHA256_DIGEST_SIZE];
    bhash2_sha256_result((const bhash2_sha256_t *)ctx, digest);
    return bhash2_load_le32(digest);
}
static uint64_t bhash2_vt_sha256_u64(void *ctx) {
    uint8_t digest[BHASH2_SHA256_DIGEST_SIZE];
    bhash2_sha256_result((const bhash2_sha256_t *)ctx, digest);
    return bhash2_load_le64(digest);
}
static size_t bhash2_vt_sha256_bytes(void *ctx, uint8_t *out, size_t out_len) {
    uint8_t digest[BHASH2_SHA256_DIGEST_SIZE];
    bhash2_sha256_result((const bhash2_sha256_t *)ctx, digest);
    return bhash2_copy_digest_bytes(digest, BHASH2_SHA256_DIGEST_SIZE, out, out_len);
}
static void bhash2_vt_sha256_reset(void *ctx) {
    bhash2_sha256_reset((bhash2_sha256_t *)ctx);
}
static const bhash2_vtable_t bhash2_g_vt_sha256 = {
    bhash2_vt_sha256_update,
    bhash2_vt_sha256_u32,
    bhash2_vt_sha256_u64,
    bhash2_vt_sha256_bytes,
    bhash2_vt_sha256_reset,
    BHASH2_SHA256_DIGEST_SIZE
};
BHASH2_API bhash2_hasher_t bhash2_hasher_from_sha256(bhash2_sha256_t *h) {
    bhash2_hasher_t res = { &bhash2_g_vt_sha256, h };
    return res;
}

/* --- SHA-512 --- */
static void bhash2_vt_sha512_update(void *ctx, const void *data, size_t len) {
    bhash2_sha512_update((bhash2_sha512_t *)ctx, data, len);
}
static uint32_t bhash2_vt_sha512_u32(void *ctx) {
    uint8_t digest[BHASH2_SHA512_DIGEST_SIZE];
    bhash2_sha512_result((const bhash2_sha512_t *)ctx, digest);
    return bhash2_load_le32(digest);
}
static uint64_t bhash2_vt_sha512_u64(void *ctx) {
    uint8_t digest[BHASH2_SHA512_DIGEST_SIZE];
    bhash2_sha512_result((const bhash2_sha512_t *)ctx, digest);
    return bhash2_load_le64(digest);
}
static size_t bhash2_vt_sha512_bytes(void *ctx, uint8_t *out, size_t out_len) {
    uint8_t digest[BHASH2_SHA512_DIGEST_SIZE];
    bhash2_sha512_result((const bhash2_sha512_t *)ctx, digest);
    return bhash2_copy_digest_bytes(digest, BHASH2_SHA512_DIGEST_SIZE, out, out_len);
}
static void bhash2_vt_sha512_reset(void *ctx) {
    bhash2_sha512_reset((bhash2_sha512_t *)ctx);
}
static const bhash2_vtable_t bhash2_g_vt_sha512 = {
    bhash2_vt_sha512_update,
    bhash2_vt_sha512_u32,
    bhash2_vt_sha512_u64,
    bhash2_vt_sha512_bytes,
    bhash2_vt_sha512_reset,
    BHASH2_SHA512_DIGEST_SIZE
};
BHASH2_API bhash2_hasher_t bhash2_hasher_from_sha512(bhash2_sha512_t *h) {
    bhash2_hasher_t res = { &bhash2_g_vt_sha512, h };
    return res;
}

/* --- HMAC-SHA256 --- */
static void bhash2_vt_hmac_sha256_update(void *ctx, const void *data, size_t len) {
    bhash2_hmac_sha256_update((bhash2_hmac_sha256_t *)ctx, data, len);
}
static uint32_t bhash2_vt_hmac_sha256_u32(void *ctx) {
    uint8_t digest[BHASH2_SHA256_DIGEST_SIZE];
    bhash2_hmac_sha256_result((const bhash2_hmac_sha256_t *)ctx, digest);
    return bhash2_load_le32(digest);
}
static uint64_t bhash2_vt_hmac_sha256_u64(void *ctx) {
    uint8_t digest[BHASH2_SHA256_DIGEST_SIZE];
    bhash2_hmac_sha256_result((const bhash2_hmac_sha256_t *)ctx, digest);
    return bhash2_load_le64(digest);
}
static size_t bhash2_vt_hmac_sha256_bytes(void *ctx, uint8_t *out, size_t out_len) {
    uint8_t digest[BHASH2_SHA256_DIGEST_SIZE];
    bhash2_hmac_sha256_result((const bhash2_hmac_sha256_t *)ctx, digest);
    return bhash2_copy_digest_bytes(digest, BHASH2_SHA256_DIGEST_SIZE, out, out_len);
}
static void bhash2_vt_hmac_sha256_reset(void *ctx) {
    bhash2_hmac_sha256_reset((bhash2_hmac_sha256_t *)ctx);
}
static const bhash2_vtable_t bhash2_g_vt_hmac_sha256 = {
    bhash2_vt_hmac_sha256_update,
    bhash2_vt_hmac_sha256_u32,
    bhash2_vt_hmac_sha256_u64,
    bhash2_vt_hmac_sha256_bytes,
    bhash2_vt_hmac_sha256_reset,
    BHASH2_SHA256_DIGEST_SIZE
};
BHASH2_API bhash2_hasher_t bhash2_hasher_from_hmac_sha256(bhash2_hmac_sha256_t *h) {
    bhash2_hasher_t res = { &bhash2_g_vt_hmac_sha256, h };
    return res;
}

/* --- HMAC-SHA512 --- */
static void bhash2_vt_hmac_sha512_update(void *ctx, const void *data, size_t len) {
    bhash2_hmac_sha512_update((bhash2_hmac_sha512_t *)ctx, data, len);
}
static uint32_t bhash2_vt_hmac_sha512_u32(void *ctx) {
    uint8_t digest[BHASH2_SHA512_DIGEST_SIZE];
    bhash2_hmac_sha512_result((const bhash2_hmac_sha512_t *)ctx, digest);
    return bhash2_load_le32(digest);
}
static uint64_t bhash2_vt_hmac_sha512_u64(void *ctx) {
    uint8_t digest[BHASH2_SHA512_DIGEST_SIZE];
    bhash2_hmac_sha512_result((const bhash2_hmac_sha512_t *)ctx, digest);
    return bhash2_load_le64(digest);
}
static size_t bhash2_vt_hmac_sha512_bytes(void *ctx, uint8_t *out, size_t out_len) {
    uint8_t digest[BHASH2_SHA512_DIGEST_SIZE];
    bhash2_hmac_sha512_result((const bhash2_hmac_sha512_t *)ctx, digest);
    return bhash2_copy_digest_bytes(digest, BHASH2_SHA512_DIGEST_SIZE, out, out_len);
}
static void bhash2_vt_hmac_sha512_reset(void *ctx) {
    bhash2_hmac_sha512_reset((bhash2_hmac_sha512_t *)ctx);
}
static const bhash2_vtable_t bhash2_g_vt_hmac_sha512 = {
    bhash2_vt_hmac_sha512_update,
    bhash2_vt_hmac_sha512_u32,
    bhash2_vt_hmac_sha512_u64,
    bhash2_vt_hmac_sha512_bytes,
    bhash2_vt_hmac_sha512_reset,
    BHASH2_SHA512_DIGEST_SIZE
};
BHASH2_API bhash2_hasher_t bhash2_hasher_from_hmac_sha512(bhash2_hmac_sha512_t *h) {
    bhash2_hasher_t res = { &bhash2_g_vt_hmac_sha512, h };
    return res;
}

/* =========================================================================
 * 3. Endian-Deterministic Structured hash_append Helpers
 * ========================================================================= */
BHASH2_API void bhash2_append_bool(bhash2_hasher_t *h, bool v) {
    uint8_t b = v ? 1u : 0u;
    bhash2_hasher_update(h, &b, 1u);
}

BHASH2_API void bhash2_append_u8(bhash2_hasher_t *h, uint8_t v) {
    bhash2_hasher_update(h, &v, 1u);
}

BHASH2_API void bhash2_append_u16(bhash2_hasher_t *h, uint16_t v) {
    uint8_t buf[2];
    bhash2_store_le16(buf, v);
    bhash2_hasher_update(h, buf, 2u);
}

BHASH2_API void bhash2_append_u32(bhash2_hasher_t *h, uint32_t v) {
    uint8_t buf[4];
    bhash2_store_le32(buf, v);
    bhash2_hasher_update(h, buf, 4u);
}

BHASH2_API void bhash2_append_u64(bhash2_hasher_t *h, uint64_t v) {
    uint8_t buf[8];
    bhash2_store_le64(buf, v);
    bhash2_hasher_update(h, buf, 8u);
}

BHASH2_API void bhash2_append_i8(bhash2_hasher_t *h, int8_t v) {
    bhash2_append_u8(h, (uint8_t)v);
}

BHASH2_API void bhash2_append_i16(bhash2_hasher_t *h, int16_t v) {
    bhash2_append_u16(h, (uint16_t)v);
}

BHASH2_API void bhash2_append_i32(bhash2_hasher_t *h, int32_t v) {
    bhash2_append_u32(h, (uint32_t)v);
}

BHASH2_API void bhash2_append_i64(bhash2_hasher_t *h, int64_t v) {
    bhash2_append_u64(h, (uint64_t)v);
}

BHASH2_API void bhash2_append_f32(bhash2_hasher_t *h, float v) {
    uint32_t bits = 0u;
    memcpy(&bits, &v, sizeof(bits));
    if (bits == 0x80000000u) {
        bits = 0u; /* Canonicalize -0.0f == +0.0f per Boost.Hash2 */
    }
    bhash2_append_u32(h, bits);
}

BHASH2_API void bhash2_append_f64(bhash2_hasher_t *h, double v) {
    uint64_t bits = 0ull;
    memcpy(&bits, &v, sizeof(bits));
    if (bits == 0x8000000000000000ull) {
        bits = 0ull; /* Canonicalize -0.0 == +0.0 per Boost.Hash2 */
    }
    bhash2_append_u64(h, bits);
}

BHASH2_API void bhash2_append_bytes(bhash2_hasher_t *h, const void *data, size_t len) {
    if (len > 0u && data) {
        bhash2_hasher_update(h, data, len);
    }
}

BHASH2_API void bhash2_append_sized_bytes(bhash2_hasher_t *h, const void *data, size_t len) {
    if (len > 0u && data) {
        bhash2_hasher_update(h, data, len);
    }
    bhash2_append_u64(h, (uint64_t)len);
}

BHASH2_API void bhash2_append_str(bhash2_hasher_t *h, const char *cstr) {
    size_t len = cstr ? strlen(cstr) : 0u;
    bhash2_append_sized_bytes(h, cstr, len);
}
/* --- End bhash2_append.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BHASH2_IMPLEMENTATION_INCLUDED */
#endif /* BHASH2_IMPLEMENTATION */
