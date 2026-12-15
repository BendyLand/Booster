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
