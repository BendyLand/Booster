#ifdef USE_SINGLE_HEADER
#  define BUUID_HEADER_ONLY
#  include "buuid.h"
#else
#  include "buuid.h"
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks = 0;
static int g_failed = 0;

#define CHECK(expr)                                                            \
    do {                                                                       \
        g_checks++;                                                            \
        if (!(expr)) {                                                         \
            g_failed++;                                                        \
            fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #expr);  \
        }                                                                      \
    } while (0)

typedef struct det_rng_t {
    uint64_t state;
} det_rng_t;

static int det_entropy_cb(uint8_t *out, size_t len, void *ctx) {
    det_rng_t *r = (det_rng_t *)ctx;
    for (size_t i = 0; i < len; ++i) {
        /* SplitMix64 step */
        uint64_t z = (r->state += 0x9e3779b97f4a7c15ULL);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        z = z ^ (z >> 31);
        out[i] = (uint8_t)(z & 0xFFu);
    }
    return 0;
}

static int failing_entropy_cb(uint8_t *out, size_t len, void *ctx) {
    (void)out;
    (void)len;
    (void)ctx;
    return -1;
}

static void test_nil_max_and_namespaces(void) {
    buuid_t nil = buuid_nil();
    buuid_t mx  = buuid_max();

    CHECK(buuid_is_nil(nil));
    CHECK(!buuid_is_max(nil));
    CHECK(buuid_is_max(mx));
    CHECK(!buuid_is_nil(mx));
    CHECK(buuid_version(nil) == BUUID_VERSION_UNKNOWN);
    CHECK(buuid_version(mx) == BUUID_VERSION_UNKNOWN);
    CHECK(buuid_cmp(nil, mx) < 0);
    CHECK(buuid_cmp(mx, nil) > 0);
    CHECK(buuid_cmp(nil, nil) == 0);
    CHECK(buuid_eq(nil, nil));
    CHECK(!buuid_eq(nil, mx));

    char s[BUUID_BRACED_BUF_SIZE];
    CHECK(buuid_to_string(nil, s, sizeof(s)) == 36);
    CHECK(strcmp(s, "00000000-0000-0000-0000-000000000000") == 0);
    CHECK(buuid_to_string(mx, s, sizeof(s)) == 36);
    CHECK(strcmp(s, "ffffffff-ffff-ffff-ffff-ffffffffffff") == 0);

    CHECK(buuid_to_string(buuid_ns_dns(), s, sizeof(s)) == 36);
    CHECK(strcmp(s, "6ba7b810-9dad-11d1-80b4-00c04fd430c8") == 0);
    CHECK(buuid_to_string(buuid_ns_url(), s, sizeof(s)) == 36);
    CHECK(strcmp(s, "6ba7b811-9dad-11d1-80b4-00c04fd430c8") == 0);
    CHECK(buuid_to_string(buuid_ns_oid(), s, sizeof(s)) == 36);
    CHECK(strcmp(s, "6ba7b812-9dad-11d1-80b4-00c04fd430c8") == 0);
    CHECK(buuid_to_string(buuid_ns_x500(), s, sizeof(s)) == 36);
    CHECK(strcmp(s, "6ba7b814-9dad-11d1-80b4-00c04fd430c8") == 0);

    CHECK(buuid_version(buuid_ns_dns()) == BUUID_VERSION_TIME_BASED);
    CHECK(buuid_variant(buuid_ns_dns()) == BUUID_VARIANT_RFC_4122);
}

static void test_string_and_binary_conversions(void) {
    const uint8_t raw[16] = {
        0x01u, 0x23u, 0x45u, 0x67u, 0x89u, 0xabu, 0x4cu, 0xdeu,
        0x8fu, 0x01u, 0x23u, 0x45u, 0x67u, 0x89u, 0xabu, 0xcdu
    };
    buuid_t u = buuid_from_bytes(raw);
    uint8_t out_raw[16];
    buuid_to_bytes(u, out_raw);
    CHECK(memcmp(raw, out_raw, 16u) == 0);

    char buf[64];
    CHECK(buuid_to_string(u, buf, 36) == -1); /* 1 byte too small for NUL */
    CHECK(buuid_to_string(u, buf, 37) == 36);
    CHECK(strcmp(buf, "01234567-89ab-4cde-8f01-23456789abcd") == 0);

    CHECK(buuid_to_string_upper(u, buf, sizeof(buf)) == 36);
    CHECK(strcmp(buf, "01234567-89AB-4CDE-8F01-23456789ABCD") == 0);

    CHECK(buuid_to_hex(u, buf, 32, false) == -1);
    CHECK(buuid_to_hex(u, buf, 33, false) == 32);
    CHECK(strcmp(buf, "0123456789ab4cde8f0123456789abcd") == 0);

    CHECK(buuid_to_hex(u, buf, sizeof(buf), true) == 32);
    CHECK(strcmp(buf, "0123456789AB4CDE8F0123456789ABCD") == 0);

    CHECK(buuid_to_braced(u, buf, 38, false) == -1);
    CHECK(buuid_to_braced(u, buf, 39, false) == 38);
    CHECK(strcmp(buf, "{01234567-89ab-4cde-8f01-23456789abcd}") == 0);

    /* Parse all valid formats */
    buuid_t p;
    CHECK(buuid_parse("01234567-89ab-4cde-8f01-23456789abcd", &p) && buuid_eq(p, u));
    CHECK(buuid_parse("01234567-89AB-4CDE-8F01-23456789ABCD", &p) && buuid_eq(p, u));
    CHECK(buuid_parse("{01234567-89ab-4cde-8f01-23456789abcd}", &p) && buuid_eq(p, u));
    CHECK(buuid_parse("{0123456789ab4cde8f0123456789abcd}", &p) && buuid_eq(p, u));
    CHECK(buuid_parse("0123456789ab4cde8f0123456789abcd", &p) && buuid_eq(p, u));
    CHECK(buuid_parse("urn:uuid:01234567-89ab-4cde-8f01-23456789abcd", &p) && buuid_eq(p, u));
    CHECK(buuid_parse("URN:UUID:01234567-89AB-4CDE-8F01-23456789ABCD", &p) && buuid_eq(p, u));

    /* Reject malformed inputs */
    CHECK(!buuid_parse(NULL, &p));
    CHECK(!buuid_parse("", &p));
    CHECK(!buuid_parse("01234567-89ab-4cde-8f01-23456789abc", &p));
    CHECK(!buuid_parse("01234567-89ab-4cde-8f01-23456789abcde", &p));
    CHECK(!buuid_parse("01234567-89ab-4cde-8f01-23456789abcg", &p));
    CHECK(!buuid_parse("{01234567-89ab-4cde-8f01-23456789abcd", &p));
    CHECK(!buuid_parse("01234567-89ab-4cde-8f01-23456789abcd}", &p));
    CHECK(!buuid_parse("{{01234567-89ab-4cde-8f01-23456789abcd}}", &p));
    CHECK(!buuid_parse("012345678-9ab-4cde-8f01-23456789abcd", &p));
    CHECK(!buuid_parse("urn:test:01234567-89ab-4cde-8f01-23456789abcd", &p));

    /* Swap & hash */
    buuid_t a = buuid_ns_dns();
    buuid_t b = buuid_ns_url();
    CHECK(buuid_hash(a) != buuid_hash(b));
    buuid_swap(&a, &b);
    CHECK(buuid_eq(a, buuid_ns_url()));
    CHECK(buuid_eq(b, buuid_ns_dns()));

    /* Variant decoding coverage */
    buuid_t v_ncs = u;
    v_ncs.data[8] = 0x7Fu;
    CHECK(buuid_variant(v_ncs) == BUUID_VARIANT_NCS);
    buuid_t v_ms = u;
    v_ms.data[8] = 0xDFu;
    CHECK(buuid_variant(v_ms) == BUUID_VARIANT_MICROSOFT);
    buuid_t v_fut = u;
    v_fut.data[8] = 0xFFu;
    CHECK(buuid_variant(v_fut) == BUUID_VARIANT_FUTURE);
}

static void test_uuid_v4(void) {
    /* RFC 9562 Appendix A.3 style random bytes -> version 4 & variant 10xx */
    const uint8_t rfc_rnd[16] = {
        0x91u, 0x91u, 0x08u, 0xf7u, 0x52u, 0xd1u, 0xf3u, 0x20u,
        0x1bu, 0xa2u, 0x3du, 0x4au, 0x8du, 0x7bu, 0xd8u, 0x16u
    };
    buuid_t u = buuid_v4_from_random(rfc_rnd);
    CHECK(buuid_version(u) == BUUID_VERSION_RANDOM_NUMBER_BASED);
    CHECK(buuid_variant(u) == BUUID_VARIANT_RFC_4122);
    CHECK((u.data[6] & 0xF0u) == 0x40u);
    CHECK((u.data[8] & 0xC0u) == 0x80u);

    /* Custom deterministic callback */
    det_rng_t rng = {0x123456789ABCDEF0ULL};
    buuid_t c1, c2;
    CHECK(buuid_v4_gen_custom(&c1, det_entropy_cb, &rng) == 0);
    CHECK(buuid_v4_gen_custom(&c2, det_entropy_cb, &rng) == 0);
    CHECK(!buuid_eq(c1, c2));
    CHECK(buuid_version(c1) == BUUID_VERSION_RANDOM_NUMBER_BASED);
    CHECK(buuid_variant(c1) == BUUID_VARIANT_RFC_4122);
    CHECK(buuid_v4_gen_custom(&c1, failing_entropy_cb, NULL) != 0);

    /* OS entropy uniqueness across 64 samples */
    buuid_t samples[64];
    for (size_t i = 0; i < 64u; ++i) {
        CHECK(buuid_v4_gen(&samples[i]) == 0);
        CHECK(!buuid_is_nil(samples[i]));
        CHECK(buuid_version(samples[i]) == BUUID_VERSION_RANDOM_NUMBER_BASED);
        CHECK(buuid_variant(samples[i]) == BUUID_VARIANT_RFC_4122);
        for (size_t j = 0; j < i; ++j) {
            CHECK(!buuid_eq(samples[i], samples[j]));
        }
    }
}

static void test_uuid_v5(void) {
    char s[BUUID_STR_BUF_SIZE];

    /* Official RFC 4122 / RFC 9562 / Python uuid5 reference test vectors */
    buuid_t u_example = buuid_v5_gen_str(buuid_ns_dns(), "www.example.com");
    CHECK(buuid_version(u_example) == BUUID_VERSION_NAME_BASED_SHA1);
    CHECK(buuid_variant(u_example) == BUUID_VARIANT_RFC_4122);
    CHECK(buuid_to_string(u_example, s, sizeof(s)) == 36);
    CHECK(strcmp(s, "2ed6657d-e927-568b-95e1-2665a8aea6a2") == 0);

    buuid_t u_py = buuid_v5_gen_str(buuid_ns_dns(), "python.org");
    CHECK(buuid_to_string(u_py, s, sizeof(s)) == 36);
    CHECK(strcmp(s, "886313e1-3b8a-5372-9b90-0c9aee199e5d") == 0);

    buuid_t u_url = buuid_v5_gen_str(buuid_ns_url(), "https://boost.org/");
    CHECK(buuid_to_string(u_url, s, sizeof(s)) == 36);
    CHECK(strcmp(s, "c0600caf-66d7-58a5-91c5-323d292ee176") == 0);

    buuid_t u_oid = buuid_v5_gen_str(buuid_ns_oid(), "1.3.6.1.4.1");
    CHECK(buuid_to_string(u_oid, s, sizeof(s)) == 36);
    CHECK(strcmp(s, "106dd502-8b3e-50db-80ed-1134f5c18eae") == 0);

    buuid_t u_x500 = buuid_v5_gen_str(buuid_ns_x500(), "CN=John Doe");
    CHECK(buuid_to_string(u_x500, s, sizeof(s)) == 36);
    CHECK(strcmp(s, "92ba6da8-4ce1-50c0-a6f7-22211cfc7f4d") == 0);

    buuid_t u_empty = buuid_v5_gen_str(buuid_ns_dns(), "");
    CHECK(buuid_to_string(u_empty, s, sizeof(s)) == 36);
    CHECK(strcmp(s, "4ebd0208-8328-5d69-8c44-ec50939c0967") == 0);

    /* Multi-block SHA-1 (>64 bytes) one-shot vs byte-by-byte streaming */
    char hundred_a[100];
    memset(hundred_a, 'A', sizeof(hundred_a));
    buuid_t u_100 = buuid_v5_gen(buuid_ns_dns(), hundred_a, sizeof(hundred_a));
    CHECK(buuid_to_string(u_100, s, sizeof(s)) == 36);
    CHECK(strcmp(s, "a37774ca-d2e2-51ac-ae90-a63886e2ef18") == 0);

    buuid_v5_ctx_t ctx;
    buuid_v5_init(&ctx, buuid_ns_dns());
    for (size_t i = 0; i < sizeof(hundred_a); ++i) {
        buuid_v5_update(&ctx, &hundred_a[i], 1u);
    }
    buuid_t u_stream = buuid_v5_final(&ctx);
    CHECK(buuid_eq(u_100, u_stream));
}

static void test_uuid_v7(void) {
    char s[BUUID_STR_BUF_SIZE];

    /* RFC 9562 Appendix A.6 official UUIDv7 test vector */
    const uint64_t rfc_ts = 0x017F22E279B0ULL; /* 1645557742000 ms */
    const uint16_t rfc_ra = 0x0CC3u;
    const uint8_t  rfc_rb[8] = {
        0x18u, 0xC4u, 0xDCu, 0x0Cu, 0x0Cu, 0x07u, 0x39u, 0x8Fu
    };
    buuid_t v7 = buuid_v7_from_parts(rfc_ts, rfc_ra, rfc_rb);
    CHECK(buuid_version(v7) == BUUID_VERSION_TIME_ORDERED_EPOCH);
    CHECK(buuid_variant(v7) == BUUID_VARIANT_RFC_9562);
    CHECK(buuid_to_string(v7, s, sizeof(s)) == 36);
    CHECK(strcmp(s, "017f22e2-79b0-7cc3-98c4-dc0c0c07398f") == 0);

    uint64_t extracted_ts = 0;
    CHECK(buuid_v7_timestamp_ms(v7, &extracted_ts));
    CHECK(extracted_ts == rfc_ts);
    CHECK(!buuid_v7_timestamp_ms(buuid_ns_dns(), &extracted_ts));

    /* Stateful monotonic UUIDv7 generator: burst of 5000 UUIDs in the SAME millisecond
     * plus simulated clock regression must remain strictly monotonically increasing! */
    buuid_v7_state_t st;
    buuid_v7_state_init(&st);
    det_rng_t rng = {0xCAFEBABEDEADBEEFULL};

    buuid_t prev = buuid_nil();
    const uint64_t base_ts = 1735689600000ULL;
    for (size_t i = 0; i < 5000u; ++i) {
        uint8_t rnd[10];
        det_entropy_cb(rnd, sizeof(rnd), &rng);
        /* Simulate occasional clock rollback on odd iterations after 1000 */
        uint64_t ts = (i > 1000u && (i % 2u == 1u)) ? (base_ts - 50ULL) : base_ts;
        buuid_t curr;
        CHECK(buuid_v7_state_next_at(&st, ts, rnd, &curr) == 0);
        CHECK(buuid_version(curr) == BUUID_VERSION_TIME_ORDERED_EPOCH);
        CHECK(buuid_variant(curr) == BUUID_VARIANT_RFC_9562);
        CHECK(buuid_cmp(prev, curr) < 0);

        /* Canonical strings must also sort identically to binary comparison */
        char sp[BUUID_STR_BUF_SIZE];
        char sc[BUUID_STR_BUF_SIZE];
        buuid_to_string(prev, sp, sizeof(sp));
        buuid_to_string(curr, sc, sizeof(sc));
        CHECK(strcmp(sp, sc) < 0);
        prev = curr;
    }

    /* Live OS clock & entropy UUIDv7 monotonicity */
    buuid_v7_state_t live_st;
    buuid_v7_state_init(&live_st);
    buuid_t live_prev = buuid_nil();
    for (size_t i = 0; i < 64u; ++i) {
        buuid_t curr;
        CHECK(buuid_v7_state_next(&live_st, &curr) == 0);
        CHECK(buuid_cmp(live_prev, curr) < 0);
        uint64_t ts_ms = 0;
        CHECK(buuid_v7_timestamp_ms(curr, &ts_ms));
        CHECK(ts_ms > 1700000000000ULL);
        live_prev = curr;
    }

    buuid_t oneshot;
    CHECK(buuid_v7_gen(&oneshot) == 0);
    CHECK(buuid_version(oneshot) == BUUID_VERSION_TIME_ORDERED_EPOCH);

    buuid_t custom_v7;
    CHECK(buuid_v7_gen_custom(&custom_v7, rfc_ts, det_entropy_cb, &rng) == 0);
    CHECK(buuid_version(custom_v7) == BUUID_VERSION_TIME_ORDERED_EPOCH);
    CHECK(buuid_v7_timestamp_ms(custom_v7, &extracted_ts) && extracted_ts == rfc_ts);
    CHECK(buuid_v7_gen_custom(&custom_v7, rfc_ts, failing_entropy_cb, NULL) != 0);
}

int main(void) {
    test_nil_max_and_namespaces();
    test_string_and_binary_conversions();
    test_uuid_v4();
    test_uuid_v5();
    test_uuid_v7();

    if (g_failed != 0) {
        fprintf(stderr, "FAILED: %d/%d assertions failed.\n", g_failed, g_checks);
        return 1;
    }
    printf("OK: %d/%d assertions passed.\n", g_checks, g_checks);
    return 0;
}
