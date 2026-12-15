/*
 * bhash2_crypto.c - SHA-256, SHA-512 (FIPS 180-4) and HMAC-SHA256, HMAC-SHA512 (RFC 4231)
 */

#include "bhash2_internal.h"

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
