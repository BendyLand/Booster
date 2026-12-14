#ifdef USE_SINGLE_HEADER
#  define BCRC_HEADER_ONLY
#  include "bcrc.h"
#else
#  include "bcrc.h"
#endif

#include <stdio.h>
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

static void test_standard_rocksoft_check_vectors(void) {
    static const char k_check_str[] = "123456789";
    const size_t n = 9u;

    /* Official Rocksoft / Boost.CRC check values for "123456789" */
    CHECK(bcrc32(k_check_str, n) == 0xCBF43926u);
    CHECK(bcrc32c(k_check_str, n) == 0xE3069283u);
    CHECK(bcrc64_xz(k_check_str, n) == 0x995DC9BBDF1939FAULL);
    CHECK(bcrc64_ecma(k_check_str, n) == 0x6C40DF5F0B497347ULL);

    /* Empty buffer CRCs */
    CHECK(bcrc32("", 0u) == 0x00000000u);
    CHECK(bcrc32c("", 0u) == 0x00000000u);
    CHECK(bcrc64_xz("", 0u) == 0x0000000000000000ULL);
    CHECK(bcrc64_ecma("", 0u) == 0x0000000000000000ULL);

    /* Boost.CRC 16-bit & 32/64-bit generic presets vs bitwise oracle */
    CHECK(bcrc_generic_compute(bcrc_spec_crc16_arc(), k_check_str, n) == 0xBB3Du);
    CHECK(bcrc_bitwise_compute(bcrc_spec_crc16_arc(), k_check_str, n) == 0xBB3Du);

    CHECK(bcrc_generic_compute(bcrc_spec_crc16_ccitt_false(), k_check_str, n) == 0x29B1u);
    CHECK(bcrc_bitwise_compute(bcrc_spec_crc16_ccitt_false(), k_check_str, n) == 0x29B1u);

    CHECK(bcrc_generic_compute(bcrc_spec_crc16_xmodem(), k_check_str, n) == 0x31C3u);
    CHECK(bcrc_bitwise_compute(bcrc_spec_crc16_xmodem(), k_check_str, n) == 0x31C3u);

    CHECK(bcrc_generic_compute(bcrc_spec_crc32_ieee(), k_check_str, n) == 0xCBF43926u);
    CHECK(bcrc_generic_compute(bcrc_spec_crc32c(), k_check_str, n) == 0xE3069283u);
    CHECK(bcrc_generic_compute(bcrc_spec_crc64_xz(), k_check_str, n) == 0x995DC9BBDF1939FAULL);
    CHECK(bcrc_generic_compute(bcrc_spec_crc64_ecma(), k_check_str, n) == 0x6C40DF5F0B497347ULL);

    /* Sub-byte & exotic CRC widths: CRC-5/USB ("123456789" -> 0x19) & CRC-7/MMC (-> 0x75) & CRC-24/OpenPGP (-> 0x21CF02) */
    bcrc_spec_t crc5_usb = {5u, 0x05ULL, 0x1FULL, 0x1FULL, true, true};
    CHECK(bcrc_generic_compute(crc5_usb, k_check_str, n) == 0x19ULL);
    CHECK(bcrc_bitwise_compute(crc5_usb, k_check_str, n) == 0x19ULL);

    bcrc_spec_t crc7_mmc = {7u, 0x09ULL, 0x00ULL, 0x00ULL, false, false};
    CHECK(bcrc_generic_compute(crc7_mmc, k_check_str, n) == 0x75ULL);
    CHECK(bcrc_bitwise_compute(crc7_mmc, k_check_str, n) == 0x75ULL);

    bcrc_spec_t crc24_pgp = {24u, 0x864CFBULL, 0xB704CEULL, 0x000000ULL, false, false};
    CHECK(bcrc_generic_compute(crc24_pgp, k_check_str, n) == 0x21CF02ULL);
    CHECK(bcrc_bitwise_compute(crc24_pgp, k_check_str, n) == 0x21CF02ULL);
}

static void test_sliced_by_8_unaligned_and_chunked_streaming(void) {
    uint8_t raw[256];
    uint64_t rng = 0x9E3779B97F4A7C15ULL;
    for (size_t i = 0; i < sizeof(raw); ++i) {
        rng ^= rng >> 12;
        rng ^= rng << 25;
        rng ^= rng >> 27;
        raw[i] = (uint8_t)((rng * 0x2545F4914F6CDD1DULL) >> 56);
    }

    /* Test every length 0..137 across unaligned start offsets 0..7 against bitwise oracle */
    for (size_t off = 0; off < 8u; ++off) {
        const uint8_t *buf = raw + off;
        for (size_t len = 0; len <= 137u; ++len) {
            uint32_t c32   = bcrc32(buf, len);
            uint32_t c32c  = bcrc32c(buf, len);
            uint64_t c64xz = bcrc64_xz(buf, len);
            uint64_t c64ec = bcrc64_ecma(buf, len);

            CHECK(c32   == (uint32_t)bcrc_bitwise_compute(bcrc_spec_crc32_ieee(), buf, len));
            CHECK(c32c  == (uint32_t)bcrc_bitwise_compute(bcrc_spec_crc32c(),     buf, len));
            CHECK(c64xz == bcrc_bitwise_compute(bcrc_spec_crc64_xz(),   buf, len));
            CHECK(c64ec == bcrc_bitwise_compute(bcrc_spec_crc64_ecma(), buf, len));
        }
    }

    /* Multi-chunk incremental streaming (1, 3, 7, 16, 31-byte irregular chunks) */
    static const size_t k_steps[] = {1u, 3u, 7u, 16u, 31u};
    for (size_t s = 0; s < sizeof(k_steps) / sizeof(k_steps[0]); ++s) {
        size_t step = k_steps[s];
        uint32_t st32   = bcrc32_init();
        uint32_t st32c  = bcrc32c_init();
        uint64_t st64xz = bcrc64_xz_init();
        uint64_t st64ec = bcrc64_ecma_init();

        size_t pos = 0;
        while (pos < sizeof(raw)) {
            size_t take = (sizeof(raw) - pos < step) ? (sizeof(raw) - pos) : step;
            st32   = bcrc32_update(st32, raw + pos, take);
            st32c  = bcrc32c_update(st32c, raw + pos, take);
            st64xz = bcrc64_xz_update(st64xz, raw + pos, take);
            st64ec = bcrc64_ecma_update(st64ec, raw + pos, take);
            pos += take;
        }

        CHECK(bcrc32_final(st32)     == bcrc32(raw, sizeof(raw)));
        CHECK(bcrc32c_final(st32c)   == bcrc32c(raw, sizeof(raw)));
        CHECK(bcrc64_xz_final(st64xz) == bcrc64_xz(raw, sizeof(raw)));
        CHECK(bcrc64_ecma_final(st64ec) == bcrc64_ecma(raw, sizeof(raw)));
    }
}

static void test_gf2_crc_combine(void) {
    uint8_t msg[199];
    for (size_t i = 0; i < sizeof(msg); ++i) {
        msg[i] = (uint8_t)(i * 37u + 11u);
    }

    const uint32_t full32   = bcrc32(msg, sizeof(msg));
    const uint32_t full32c  = bcrc32c(msg, sizeof(msg));
    const uint64_t full64xz = bcrc64_xz(msg, sizeof(msg));

    for (size_t split = 0; split <= sizeof(msg); ++split) {
        size_t len_b = sizeof(msg) - split;

        uint32_t a32 = bcrc32(msg, split);
        uint32_t b32 = bcrc32(msg + split, len_b);
        CHECK(bcrc32_combine(a32, b32, (uint64_t)len_b) == full32);

        uint32_t a32c = bcrc32c(msg, split);
        uint32_t b32c = bcrc32c(msg + split, len_b);
        CHECK(bcrc32c_combine(a32c, b32c, (uint64_t)len_b) == full32c);

        uint64_t a64 = bcrc64_xz(msg, split);
        uint64_t b64 = bcrc64_xz(msg + split, len_b);
        CHECK(bcrc64_xz_combine(a64, b64, (uint64_t)len_b) == full64xz);
    }
}

int main(void) {
    test_standard_rocksoft_check_vectors();
    test_sliced_by_8_unaligned_and_chunked_streaming();
    test_gf2_crc_combine();

    if (g_failed != 0) {
        fprintf(stderr, "FAILED: %d/%d assertions failed.\n", g_failed, g_checks);
        return 1;
    }
    printf("OK: %d/%d assertions passed.\n", g_checks, g_checks);
    return 0;
}
