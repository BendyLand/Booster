/*
 * bhash2_append.c - Polymorphic bhash2_hasher_t vtables and structured hash_append helpers
 */

#include "bhash2_internal.h"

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
