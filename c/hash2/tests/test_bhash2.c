#ifdef USE_SINGLE_HEADER
#  define BHASH2_HEADER_ONLY
#  include "bhash2.h"
#else
#  include "bhash2.h"
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks = 0;
static int g_fails  = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond); \
        g_fails++; \
    } \
} while (0)

static int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return 0;
}

static bool match_hex(const uint8_t *bytes, size_t len, const char *hex) {
    if (strlen(hex) != len * 2u) return false;
    for (size_t i = 0u; i < len; ++i) {
        uint8_t expected = (uint8_t)((hex_nibble(hex[2u * i]) << 4) | hex_nibble(hex[2u * i + 1u]));
        if (bytes[i] != expected) return false;
    }
    return true;
}

/* -------------------------------------------------------------------------
 * 1. FNV-1a (32-bit & 64-bit)
 * ------------------------------------------------------------------------- */
static void test_fnv1a(void) {
    CHECK(bhash2_fnv1a32_oneshot("", 0u) == 0x811c9dc5u);
    CHECK(bhash2_fnv1a32_oneshot("a", 1u) == 0xe40c292cu);
    CHECK(bhash2_fnv1a32_oneshot("foobar", 6u) == 0xbf9cf968u);

    CHECK(bhash2_fnv1a64_oneshot("", 0u) == 0xcbf29ce484222325ull);
    CHECK(bhash2_fnv1a64_oneshot("a", 1u) == 0xaf63dc4c8601ec8cull);
    CHECK(bhash2_fnv1a64_oneshot("foobar", 6u) == 0x85944171f73967e8ull);

    /* Streaming & reset */
    bhash2_fnv1a32_t h32;
    bhash2_fnv1a32_init(&h32);
    bhash2_fnv1a32_update(&h32, "foo", 3u);
    bhash2_fnv1a32_update(&h32, "bar", 3u);
    CHECK(bhash2_fnv1a32_result(&h32) == 0xbf9cf968u);
    bhash2_fnv1a32_reset(&h32);
    CHECK(bhash2_fnv1a32_result(&h32) == 0x811c9dc5u);

    bhash2_fnv1a64_t h64;
    bhash2_fnv1a64_init_seeded(&h64, 0x123456789abcdef0ull);
    uint64_t s_empty = bhash2_fnv1a64_result(&h64);
    CHECK(s_empty != BHASH2_FNV1A64_OFFSET);
    bhash2_fnv1a64_update(&h64, "foobar", 6u);
    CHECK(bhash2_fnv1a64_result(&h64) != 0x85944171f73967e8ull);
    bhash2_fnv1a64_reset(&h64);
    CHECK(bhash2_fnv1a64_result(&h64) == s_empty);
}

/* -------------------------------------------------------------------------
 * 2. xxHash (XXH32 & XXH64) Official Yann Collet Reference Vectors
 * ------------------------------------------------------------------------- */
static void test_xxhash(void) {
    const uint32_t prime32 = 0x9E3779B1u;
    const uint64_t prime64 = 0x9E3779B185EBCA87ull;

    uint8_t sanity[222];
    uint64_t byte_gen = (uint64_t)prime32;
    for (size_t i = 0u; i < sizeof(sanity); ++i) {
        sanity[i] = (uint8_t)((byte_gen >> 56) & 0xffu);
        byte_gen *= prime64;
    }

    /* Official XXH32 reference vectors (0, 1, 14, 32, 222 bytes; unseeded & seeded) */
    CHECK(bhash2_xxh32_oneshot(sanity, 0u,   0u)      == 0x02CC5D05u);
    CHECK(bhash2_xxh32_oneshot(sanity, 0u,   prime32) == 0x36B78AE7u);
    CHECK(bhash2_xxh32_oneshot(sanity, 1u,   0u)      == 0xCF65B03Eu);
    CHECK(bhash2_xxh32_oneshot(sanity, 1u,   prime32) == 0xB4545AA4u);
    CHECK(bhash2_xxh32_oneshot(sanity, 14u,  0u)      == 0xB4EDF2ACu);
    CHECK(bhash2_xxh32_oneshot(sanity, 14u,  prime32) == 0x411B08E6u);
    CHECK(bhash2_xxh32_oneshot(sanity, 32u,  0u)      == 0x45B42398u);
    CHECK(bhash2_xxh32_oneshot(sanity, 32u,  prime32) == 0x513675B6u);
    CHECK(bhash2_xxh32_oneshot(sanity, 222u, 0u)      == 0xF5BDB5BEu);
    CHECK(bhash2_xxh32_oneshot(sanity, 222u, prime32) == 0xE95E0A6Bu);

    /* Official XXH64 reference vectors (0, 1, 14, 32, 222 bytes; unseeded & seeded) */
    CHECK(bhash2_xxh64_oneshot(sanity, 0u,   0ull)               == 0xEF46DB3751D8E999ull);
    CHECK(bhash2_xxh64_oneshot(sanity, 0u,   (uint64_t)prime32)  == 0xAC75FDA2929B17EFull);
    CHECK(bhash2_xxh64_oneshot(sanity, 1u,   0ull)               == 0xE934A84ADB052768ull);
    CHECK(bhash2_xxh64_oneshot(sanity, 1u,   (uint64_t)prime32)  == 0x5014607643A9B4C3ull);
    CHECK(bhash2_xxh64_oneshot(sanity, 14u,  0ull)               == 0xB89B3598E0BD0A0Aull);
    CHECK(bhash2_xxh64_oneshot(sanity, 14u,  (uint64_t)prime32)  == 0x9BB5720D90B3D7F1ull);
    CHECK(bhash2_xxh64_oneshot(sanity, 32u,  0ull)               == 0x91382F920A08001Cull);
    CHECK(bhash2_xxh64_oneshot(sanity, 32u,  (uint64_t)prime32)  == 0x134F5CE3D4DA1311ull);
    CHECK(bhash2_xxh64_oneshot(sanity, 222u, 0ull)               == 0x06CC5BD930BCEC3Aull);
    CHECK(bhash2_xxh64_oneshot(sanity, 222u, (uint64_t)prime32)  == 0x0B105469DF89AF66ull);

    /* Chunked streaming invariance across all stripe boundaries (1, 3, 7, 13, 17, 31, 33) */
    const size_t steps[7] = { 1u, 3u, 7u, 13u, 17u, 31u, 33u };
    bhash2_xxh32_t s32;
    bhash2_xxh64_t s64;
    bhash2_xxh32_init(&s32, prime32);
    bhash2_xxh64_init(&s64, (uint64_t)prime32);

    for (size_t si = 0u; si < 7u; ++si) {
        size_t step = steps[si];
        bhash2_xxh32_reset(&s32);
        bhash2_xxh64_reset(&s64);
        size_t off = 0u;
        while (off < sizeof(sanity)) {
            size_t chunk = (sizeof(sanity) - off < step) ? (sizeof(sanity) - off) : step;
            bhash2_xxh32_update(&s32, sanity + off, chunk);
            bhash2_xxh64_update(&s64, sanity + off, chunk);
            off += chunk;
        }
        CHECK(bhash2_xxh32_result(&s32) == 0xE95E0A6Bu);
        CHECK(bhash2_xxh64_result(&s64) == 0x0B105469DF89AF66ull);
    }
}

/* -------------------------------------------------------------------------
 * 3. SipHash-2-4 (64-Entry Official Aumasson & Bernstein Table) & SipHash-1-3
 * ------------------------------------------------------------------------- */
static void test_siphash(void) {
    /* Official 64-entry SipHash-2-4 test vector table (key = 00 01 ... 0f, msg = 00 .. i-1) */
    static const uint64_t official_sip24[64] = {
        0x726fdb47dd0e0e31ULL, 0x74f839c593dc67fdULL, 0x0d6c8009d9a94f5aULL, 0x85676696d7fb7e2dULL,
        0xcf2794e0277187b7ULL, 0x18765564cd99a68dULL, 0xcbc9466e58fee3ceULL, 0xab0200f58b01d137ULL,
        0x93f5f5799a932462ULL, 0x9e0082df0ba9e4b0ULL, 0x7a5dbbc594ddb9f3ULL, 0xf4b32f46226bada7ULL,
        0x751e8fbc860ee5fbULL, 0x14ea5627c0843d90ULL, 0xf723ca908e7af2eeULL, 0xa129ca6149be45e5ULL,
        0x3f2acc7f57c29bdbULL, 0x699ae9f52cbe4794ULL, 0x4bc1b3f0968dd39cULL, 0xbb6dc91da77961bdULL,
        0xbed65cf21aa2ee98ULL, 0xd0f2cbb02e3b67c7ULL, 0x93536795e3a33e88ULL, 0xa80c038ccd5ccec8ULL,
        0xb8ad50c6f649af94ULL, 0xbce192de8a85b8eaULL, 0x17d835b85bbb15f3ULL, 0x2f2e6163076bcfadULL,
        0xde4daaaca71dc9a5ULL, 0xa6a2506687956571ULL, 0xad87a3535c49ef28ULL, 0x32d892fad841c342ULL,
        0x7127512f72f27cceULL, 0xa7f32346f95978e3ULL, 0x12e0b01abb051238ULL, 0x15e034d40fa197aeULL,
        0x314dffbe0815a3b4ULL, 0x027990f029623981ULL, 0xcadcd4e59ef40c4dULL, 0x9abfd8766a33735cULL,
        0x0e3ea96b5304a7d0ULL, 0xad0c42d6fc585992ULL, 0x187306c89bc215a9ULL, 0xd4a60abcf3792b95ULL,
        0xf935451de4f21df2ULL, 0xa9538f0419755787ULL, 0xdb9acddff56ca510ULL, 0xd06c98cd5c0975ebULL,
        0xe612a3cb9ecba951ULL, 0xc766e62cfcadaf96ULL, 0xee64435a9752fe72ULL, 0xa192d576b245165aULL,
        0x0a8787bf8ecb74b2ULL, 0x81b3e73d20b49b6fULL, 0x7fa8220ba3b2eceaULL, 0x245731c13ca42499ULL,
        0xb78dbfaf3a8d83bdULL, 0xea1ad565322a1a0bULL, 0x60e61c23a3795013ULL, 0x6606d7e446282b93ULL,
        0x6ca4ecb15c5f91e1ULL, 0x9f626da15c9625f3ULL, 0xe51b38608ef25f57ULL, 0x958a324ceb064572ULL
    };

    uint8_t key[16];
    uint8_t msg[64];
    for (size_t i = 0u; i < 16u; ++i) key[i] = (uint8_t)i;
    for (size_t i = 0u; i < 64u; ++i) msg[i] = (uint8_t)i;

    bhash2_siphash_t stream24;
    bhash2_siphash24_init(&stream24, key);

    for (size_t len = 0u; len < 64u; ++len) {
        CHECK(bhash2_siphash24_oneshot(msg, len, key) == official_sip24[len]);
        /* Byte-by-byte streaming can also inspect intermediate result() at each prefix! */
        CHECK(bhash2_siphash_result(&stream24) == official_sip24[len]);
        bhash2_siphash_update(&stream24, &msg[len], 1u);
    }

    /* Explicit check of published paper vector (15 bytes 00..0e -> 0xa129ca6149be45e5) via k0/k1 */
    bhash2_siphash_t k24;
    bhash2_siphash24_init_keys(&k24, 0x0706050403020100ULL, 0x0f0e0d0c0b0a0908ULL);
    bhash2_siphash_update(&k24, msg, 15u);
    CHECK(bhash2_siphash_result(&k24) == 0xa129ca6149be45e5ULL);

    /* SipHash-1-3 vectors & streaming */
    CHECK(bhash2_siphash13_oneshot(msg, 0u,  key) == 0xabac0158050fc4dcULL);
    CHECK(bhash2_siphash13_oneshot(msg, 1u,  key) == 0xc9f49bf37d57ca93ULL);
    CHECK(bhash2_siphash13_oneshot(msg, 7u,  key) == 0xd3927d989bb11140ULL);
    CHECK(bhash2_siphash13_oneshot(msg, 8u,  key) == 0x369095118d299a8eULL);
    CHECK(bhash2_siphash13_oneshot(msg, 15u, key) == 0xd320d86d2a519956ULL);
    CHECK(bhash2_siphash13_oneshot(msg, 63u, key) == 0x9d199062b7bbb3a8ULL);

    bhash2_siphash_t s13;
    bhash2_siphash13_init_keys(&s13, 0x0706050403020100ULL, 0x0f0e0d0c0b0a0908ULL);
    bhash2_siphash_update(&s13, msg, 5u);
    bhash2_siphash_update(&s13, msg + 5u, 58u);
    CHECK(bhash2_siphash_result(&s13) == 0x9d199062b7bbb3a8ULL);
    bhash2_siphash_reset(&s13);
    CHECK(bhash2_siphash_result(&s13) == 0xabac0158050fc4dcULL);
}

/* -------------------------------------------------------------------------
 * 4. SHA-256 & SHA-512 Official NIST FIPS 180-4 Vectors
 * ------------------------------------------------------------------------- */
static void test_sha2(void) {
    uint8_t d256[BHASH2_SHA256_DIGEST_SIZE];
    uint8_t d512[BHASH2_SHA512_DIGEST_SIZE];

    const char *m_abc = "abc";
    const char *m_56  = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    const char *m_112 =
        "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmno"
        "ijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu";

    /* 1) Empty "" */
    bhash2_sha256_oneshot("", 0u, d256);
    CHECK(match_hex(d256, 32u,
        "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    bhash2_sha512_oneshot("", 0u, d512);
    CHECK(match_hex(d512, 64u,
        "cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce"
        "47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e"));

    /* 2) "abc" */
    bhash2_sha256_oneshot(m_abc, 3u, d256);
    CHECK(match_hex(d256, 32u,
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    bhash2_sha512_oneshot(m_abc, 3u, d512);
    CHECK(match_hex(d512, 64u,
        "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a"
        "2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f"));

    /* 3) 448-bit (56-byte, triggers two-block padding in SHA-256!) */
    bhash2_sha256_oneshot(m_56, 56u, d256);
    CHECK(match_hex(d256, 32u,
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
    bhash2_sha512_oneshot(m_56, 56u, d512);
    CHECK(match_hex(d512, 64u,
        "204a8fc6dda82f0a0ced7beb8e08a41657c16ef468b228a8279be331a703c335"
        "96fd15c13b1b07f9aa1d3bea57789ca031ad85c7a71dd70354ec631238ca3445"));

    /* 4) 896-bit (112-byte, triggers two-block padding in SHA-512!) */
    bhash2_sha256_oneshot(m_112, 112u, d256);
    CHECK(match_hex(d256, 32u,
        "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1"));
    bhash2_sha512_oneshot(m_112, 112u, d512);
    CHECK(match_hex(d512, 64u,
        "8e959b75dae313da8cf4f72814fc143f8f7779c6eb9f7fa17299aeadb6889018"
        "501d289e4900f7e4331b99dec4b5433ac7d329eeb6dd26545e96e55b874be909"));

    /* 5) Multi-block >128 bytes (1000 x 'a') streamed in odd 13-byte chunks */
    uint8_t a1000[1000];
    memset(a1000, 'a', sizeof(a1000));

    bhash2_sha256_t s256;
    bhash2_sha512_t s512;
    bhash2_sha256_init(&s256);
    bhash2_sha512_init(&s512);
    for (size_t off = 0u; off < sizeof(a1000); off += 13u) {
        size_t chunk = (sizeof(a1000) - off < 13u) ? (sizeof(a1000) - off) : 13u;
        bhash2_sha256_update(&s256, a1000 + off, chunk);
        bhash2_sha512_update(&s512, a1000 + off, chunk);
    }
    bhash2_sha256_final(&s256, d256);
    bhash2_sha512_final(&s512, d512);
    CHECK(match_hex(d256, 32u,
        "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3"));
    CHECK(match_hex(d512, 64u,
        "67ba5535a46e3f86dbfbed8cbbaf0125c76ed549ff8b0b9e03e0c88cf90fa634"
        "fa7b12b47d77b694de488ace8d9a65967dc96df599727d3292a8d9d447709c97"));

    /* Verify final() resets state back to empty digest */
    bhash2_sha256_result(&s256, d256);
    CHECK(match_hex(d256, 32u,
        "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
}

/* -------------------------------------------------------------------------
 * 5. HMAC-SHA256 & HMAC-SHA512 Official RFC 4231 Test Cases 1, 2, 3, 6, 7
 * ------------------------------------------------------------------------- */
static void test_hmac_rfc4231(void) {
    uint8_t out256[BHASH2_SHA256_DIGEST_SIZE];
    uint8_t out512[BHASH2_SHA512_DIGEST_SIZE];

    /* Test Case 1: key = 0x0b * 20, data = "Hi There" */
    uint8_t k1[20];
    memset(k1, 0x0b, sizeof(k1));
    bhash2_hmac_sha256_oneshot(k1, sizeof(k1), "Hi There", 8u, out256);
    CHECK(match_hex(out256, 32u,
        "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7"));
    bhash2_hmac_sha512_oneshot(k1, sizeof(k1), "Hi There", 8u, out512);
    CHECK(match_hex(out512, 64u,
        "87aa7cdea5ef619d4ff0b4241a1d6cb02379f4e2ce4ec2787ad0b30545e17cde"
        "daa833b7d6b8a702038b274eaea3f4e4be9d914eeb61f1702e696c203a126854"));

    /* Test Case 2: key = "Jefe", data = "what do ya want for nothing?" */
    const char *k2 = "Jefe";
    const char *d2 = "what do ya want for nothing?";
    bhash2_hmac_sha256_oneshot(k2, 4u, d2, 28u, out256);
    CHECK(match_hex(out256, 32u,
        "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843"));
    bhash2_hmac_sha512_oneshot(k2, 4u, d2, 28u, out512);
    CHECK(match_hex(out512, 64u,
        "164b7a7bfcf819e2e395fbe73b56e0a387bd64222e831fd610270cd7ea250554"
        "9758bf75c05a994a6d034f65f8f0e6fdcaeab1a34d4a6b4b636e070a38bce737"));

    /* Test Case 3: key = 0xaa * 20, data = 0xdd * 50 */
    uint8_t k3[20];
    uint8_t d3[50];
    memset(k3, 0xaa, sizeof(k3));
    memset(d3, 0xdd, sizeof(d3));
    bhash2_hmac_sha256_oneshot(k3, sizeof(k3), d3, sizeof(d3), out256);
    CHECK(match_hex(out256, 32u,
        "773ea91e36800e46854db8ebd09181a72959098b3ef8c122d9635514ced565fe"));
    bhash2_hmac_sha512_oneshot(k3, sizeof(k3), d3, sizeof(d3), out512);
    CHECK(match_hex(out512, 64u,
        "fa73b0089d56a284efb0f0756c890be9b1b5dbdd8ee81a3655f83e33b2279d39"
        "bf3e848279a722c806b485a47e67c807b946a337bee8942674278859e13292fb"));

    /* Test Case 6 (>128-byte key!): key = 0xaa * 131 */
    uint8_t k6[131];
    memset(k6, 0xaa, sizeof(k6));
    const char *d6 = "Test Using Larger Than Block-Size Key - Hash Key First";
    bhash2_hmac_sha256_oneshot(k6, sizeof(k6), d6, strlen(d6), out256);
    CHECK(match_hex(out256, 32u,
        "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54"));
    bhash2_hmac_sha512_oneshot(k6, sizeof(k6), d6, strlen(d6), out512);
    CHECK(match_hex(out512, 64u,
        "80b24263c7c1a3ebb71493c1dd7be8b49b46d1f41b4aeec1121b013783f8f352"
        "6b56d037e05f2598bd0fd2215d6a1e5295e64f73f63f0aec8b915a985d786598"));

    /* Test Case 7 (>128-byte key & >128-byte message!) streamed + reset reuse */
    const char *d7 =
        "This is a test using a larger than block-size key and a larger "
        "than block-size data. The key needs to be hashed before being "
        "used by the HMAC algorithm.";
    bhash2_hmac_sha256_t hm256;
    bhash2_hmac_sha512_t hm512;
    bhash2_hmac_sha256_init(&hm256, k6, sizeof(k6));
    bhash2_hmac_sha512_init(&hm512, k6, sizeof(k6));

    size_t d7_len = strlen(d7);
    for (size_t i = 0u; i < d7_len; i += 7u) {
        size_t chunk = (d7_len - i < 7u) ? (d7_len - i) : 7u;
        bhash2_hmac_sha256_update(&hm256, d7 + i, chunk);
        bhash2_hmac_sha512_update(&hm512, d7 + i, chunk);
    }
    bhash2_hmac_sha256_final(&hm256, out256);
    bhash2_hmac_sha512_final(&hm512, out512);
    CHECK(match_hex(out256, 32u,
        "9b09ffa71b942fcb27635fbcd5b0e944bfdc63644f0713938a7f51535c3a35e2"));
    CHECK(match_hex(out512, 64u,
        "e37b6a775dc87dbaa4dfa9f96e5e3ffddebd71f8867289865df5a32d20cdc944"
        "b6022cac3c4982b10d5eeb55c3e4de15134676fb6de0446065c97440fa8c6a58"));

    /* After final() auto-reset, reusing with d6 yields Test Case 6 without re-keying! */
    bhash2_hmac_sha256_update(&hm256, d6, strlen(d6));
    bhash2_hmac_sha256_result(&hm256, out256);
    CHECK(match_hex(out256, 32u,
        "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54"));
}

/* -------------------------------------------------------------------------
 * 6. Polymorphic bhash2_hasher_t & Structured hash_append Helpers
 * ------------------------------------------------------------------------- */
typedef struct {
    int64_t     id;
    double      score;
    const char *tag_a;
    const char *tag_b;
} sample_record_t;

static void hash_record(bhash2_hasher_t *h, const sample_record_t *rec) {
    bhash2_append_i64(h, rec->id);
    bhash2_append_f64(h, rec->score);
    bhash2_append_str(h, rec->tag_a);
    bhash2_append_str(h, rec->tag_b);
}

static void test_polymorphic_and_hash_append(void) {
    uint8_t sip_key[16] = { 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15 };

    bhash2_fnv1a32_t     c_fnv32;  bhash2_fnv1a32_init(&c_fnv32);
    bhash2_fnv1a64_t     c_fnv64;  bhash2_fnv1a64_init(&c_fnv64);
    bhash2_xxh32_t       c_xxh32;  bhash2_xxh32_init(&c_xxh32, 0u);
    bhash2_xxh64_t       c_xxh64;  bhash2_xxh64_init(&c_xxh64, 0ull);
    bhash2_siphash_t     c_sip;    bhash2_siphash24_init(&c_sip, sip_key);
    bhash2_sha256_t      c_sha256; bhash2_sha256_init(&c_sha256);
    bhash2_sha512_t      c_sha512; bhash2_sha512_init(&c_sha512);
    bhash2_hmac_sha256_t c_hm256;  bhash2_hmac_sha256_init(&c_hm256, "Jefe", 4u);
    bhash2_hmac_sha512_t c_hm512;  bhash2_hmac_sha512_init(&c_hm512, "Jefe", 4u);

    bhash2_hasher_t hashers[9] = {
        bhash2_hasher_from_fnv1a32(&c_fnv32),
        bhash2_hasher_from_fnv1a64(&c_fnv64),
        bhash2_hasher_from_xxh32(&c_xxh32),
        bhash2_hasher_from_xxh64(&c_xxh64),
        bhash2_hasher_from_siphash(&c_sip),
        bhash2_hasher_from_sha256(&c_sha256),
        bhash2_hasher_from_sha512(&c_sha512),
        bhash2_hasher_from_hmac_sha256(&c_hm256),
        bhash2_hasher_from_hmac_sha512(&c_hm512)
    };
    const size_t expected_sizes[9] = { 4u, 8u, 4u, 8u, 8u, 32u, 64u, 32u, 64u };

    /* Verify -0.0 == +0.0 canonicalization and string framing across ALL 9 algorithms! */
    sample_record_t rec_pos_zero = { -42,  0.0, "ab", "c" };
    sample_record_t rec_neg_zero = { -42, -0.0, "ab", "c" };
    sample_record_t rec_shifted  = { -42,  0.0, "a", "bc" };
    sample_record_t rec_nonzero  = { -42,  1.5, "ab", "c" };

    for (size_t i = 0u; i < 9u; ++i) {
        CHECK(bhash2_hasher_digest_size(&hashers[i]) == expected_sizes[i]);

        bhash2_hasher_reset(&hashers[i]);
        hash_record(&hashers[i], &rec_pos_zero);
        uint64_t h_pos64 = bhash2_hasher_result_u64(&hashers[i]);
        uint32_t h_pos32 = bhash2_hasher_result_u32(&hashers[i]);
        uint8_t  b_pos[64];
        size_t   nb = bhash2_hasher_result_bytes(&hashers[i], b_pos, sizeof(b_pos));
        CHECK(nb == expected_sizes[i]);

        bhash2_hasher_reset(&hashers[i]);
        hash_record(&hashers[i], &rec_neg_zero);
        uint64_t h_neg64 = bhash2_hasher_result_u64(&hashers[i]);
        uint32_t h_neg32 = bhash2_hasher_result_u32(&hashers[i]);
        uint8_t  b_neg[64];
        (void)bhash2_hasher_result_bytes(&hashers[i], b_neg, sizeof(b_neg));

        /* -0.0 MUST produce the exact same hash as +0.0 */
        CHECK(h_pos64 == h_neg64);
        CHECK(h_pos32 == h_neg32);
        CHECK(memcmp(b_pos, b_neg, sizeof(b_pos)) == 0);

        /* ("ab", "c") MUST NOT collide with ("a", "bc") */
        bhash2_hasher_reset(&hashers[i]);
        hash_record(&hashers[i], &rec_shifted);
        CHECK(bhash2_hasher_result_u64(&hashers[i]) != h_pos64);

        /* Non-zero float produces distinct digest */
        bhash2_hasher_reset(&hashers[i]);
        hash_record(&hashers[i], &rec_nonzero);
        CHECK(bhash2_hasher_result_u64(&hashers[i]) != h_pos64);
    }

    /* Float32 -0.0f == +0.0f canonicalization & exact endian-deterministic primitives */
    bhash2_xxh64_t x1;
    bhash2_xxh64_t x2;
    bhash2_xxh64_init(&x1, 0ull);
    bhash2_xxh64_init(&x2, 0ull);
    bhash2_hasher_t hx1 = bhash2_hasher_from_xxh64(&x1);
    bhash2_hasher_t hx2 = bhash2_hasher_from_xxh64(&x2);

    bhash2_append_f32(&hx1,  0.0f);
    bhash2_append_f32(&hx2, -0.0f);
    CHECK(bhash2_hasher_result_u64(&hx1) == bhash2_hasher_result_u64(&hx2));

    /* Exact little-endian byte stream equivalence test for u8/u16/u32/u64/bool */
    bhash2_hasher_reset(&hx1);
    bhash2_append_bool(&hx1, true);
    bhash2_append_u8(&hx1,  0x12u);
    bhash2_append_u16(&hx1, 0x3456u);
    bhash2_append_u32(&hx1, 0x789abcdeu);
    bhash2_append_u64(&hx1, 0x0123456789abcdefull);

    const uint8_t expected_le[16] = {
        0x01u,
        0x12u,
        0x56u, 0x34u,
        0xdeu, 0xbcu, 0x9au, 0x78u,
        0xefu, 0xcdu, 0xabu, 0x89u, 0x67u, 0x45u, 0x23u, 0x01u
    };
    CHECK(bhash2_hasher_result_u64(&hx1) == bhash2_xxh64_oneshot(expected_le, sizeof(expected_le), 0ull));
}

int main(void) {
    test_fnv1a();
    test_xxhash();
    test_siphash();
    test_sha2();
    test_hmac_rfc4231();
    test_polymorphic_and_hash_append();

    if (g_fails != 0) {
        fprintf(stderr, "bhash2 tests FAILED: %d / %d checks failed\n", g_fails, g_checks);
        return 1;
    }
    printf("bhash2 tests PASSED: %d / %d checks succeeded\n", g_checks, g_checks);
    return 0;
}
