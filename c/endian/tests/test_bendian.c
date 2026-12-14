#ifdef USE_SINGLE_HEADER
#  define BENDIAN_HEADER_ONLY
#  include "bendian.h"
#else
#  include "bendian.h"
#endif

#include <limits.h>
#include <stdalign.h>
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

/* Verify 1-byte alignment and zero padding in wire-format structs using pure C11 */
typedef struct wire_packet_hdr_t {
    uint8_t              tag;
    bendian_be_u24_buf_t payload_len;
    bendian_be_u16_buf_t stream_id;
    bendian_be_u64_buf_t timestamp_ns;
    bendian_le_i24_buf_t sample_delta;
    bendian_le_u32_buf_t crc32;
} wire_packet_hdr_t;

_Static_assert(alignof(bendian_be_u64_buf_t) == 1, "buffer struct must have alignof 1");
_Static_assert(sizeof(wire_packet_hdr_t) == (1 + 3 + 2 + 8 + 3 + 4), "wire struct must have zero padding");

static void test_byte_reversal_and_native_order(void) {
    bendian_order_t ord = bendian_native_order();
    CHECK(ord == BENDIAN_ORDER_LITTLE || ord == BENDIAN_ORDER_BIG);
#if defined(BENDIAN_IS_LITTLE) && BENDIAN_IS_LITTLE
    CHECK(ord == BENDIAN_ORDER_LITTLE);
#endif

    CHECK(bendian_reverse_u16(0x1234u) == 0x3412u);
    CHECK(bendian_reverse_u24(0x00123456u) == 0x00563412u);
    CHECK(bendian_reverse_u32(0x12345678u) == 0x78563412u);
    CHECK(bendian_reverse_u64(0x0123456789ABCDEFULL) == 0xEFCDAB8967452301ULL);

    CHECK(bendian_reverse_i16((int16_t)-2) == (int16_t)0xFEFF);
    CHECK(bendian_reverse_i32(bendian_reverse_i32(-123456789)) == -123456789);
    CHECK(bendian_reverse_i64(bendian_reverse_i64(-987654321012345LL)) == -987654321012345LL);

    /* Native <-> Big / Little round-trip */
    const uint16_t v16 = 0xCAFEu;
    const uint32_t v32 = 0xDEADBEEFu;
    const uint64_t v64 = 0x0102030405060708ULL;

    CHECK(bendian_be_to_native_u16(bendian_native_to_be_u16(v16)) == v16);
    CHECK(bendian_be_to_native_u32(bendian_native_to_be_u32(v32)) == v32);
    CHECK(bendian_be_to_native_u64(bendian_native_to_be_u64(v64)) == v64);

    CHECK(bendian_le_to_native_u16(bendian_native_to_le_u16(v16)) == v16);
    CHECK(bendian_le_to_native_u32(bendian_native_to_le_u32(v32)) == v32);
    CHECK(bendian_le_to_native_u64(bendian_native_to_le_u64(v64)) == v64);

    /* Verify memory representation of native_to_be matches big-endian byte layout */
    uint32_t be32 = bendian_native_to_be_u32(0x11223344u);
    CHECK(bendian_load_be_u32(&be32) == 0x11223344u);
    uint32_t le32 = bendian_native_to_le_u32(0x11223344u);
    CHECK(bendian_load_le_u32(&le32) == 0x11223344u);
}

static void test_unaligned_unsigned_loads_and_stores(void) {
    uint8_t scratch[32];

    for (size_t off = 0; off < 8u; ++off) {
        /* 16-bit */
        memset(scratch, 0xAA, sizeof(scratch));
        bendian_store_be_u16(scratch + off, 0x1234u);
        CHECK(scratch[off] == 0x12u && scratch[off + 1] == 0x34u);
        CHECK(scratch[off + 2] == 0xAAu);
        CHECK(bendian_load_be_u16(scratch + off) == 0x1234u);

        memset(scratch, 0x55, sizeof(scratch));
        bendian_store_le_u16(scratch + off, 0x1234u);
        CHECK(scratch[off] == 0x34u && scratch[off + 1] == 0x12u);
        CHECK(scratch[off + 2] == 0x55u);
        CHECK(bendian_load_le_u16(scratch + off) == 0x1234u);

        /* 24-bit (3-byte exact footprint, no 4th byte clobber) */
        memset(scratch, 0xEE, sizeof(scratch));
        bendian_store_be_u24(scratch + off, 0x00A1B2C3u);
        CHECK(scratch[off] == 0xA1u && scratch[off + 1] == 0xB2u && scratch[off + 2] == 0xC3u);
        CHECK(scratch[off + 3] == 0xEEu);
        CHECK(bendian_load_be_u24(scratch + off) == 0x00A1B2C3u);

        memset(scratch, 0xDD, sizeof(scratch));
        bendian_store_le_u24(scratch + off, 0x00A1B2C3u);
        CHECK(scratch[off] == 0xC3u && scratch[off + 1] == 0xB2u && scratch[off + 2] == 0xA1u);
        CHECK(scratch[off + 3] == 0xDDu);
        CHECK(bendian_load_le_u24(scratch + off) == 0x00A1B2C3u);

        /* 32-bit */
        memset(scratch, 0xCC, sizeof(scratch));
        bendian_store_be_u32(scratch + off, 0x89ABCDEFu);
        CHECK(scratch[off] == 0x89u && scratch[off + 3] == 0xEFu);
        CHECK(scratch[off + 4] == 0xCCu);
        CHECK(bendian_load_be_u32(scratch + off) == 0x89ABCDEFu);

        bendian_store_le_u32(scratch + off, 0x89ABCDEFu);
        CHECK(scratch[off] == 0xEFu && scratch[off + 3] == 0x89u);
        CHECK(bendian_load_le_u32(scratch + off) == 0x89ABCDEFu);

        /* 64-bit */
        memset(scratch, 0x77, sizeof(scratch));
        bendian_store_be_u64(scratch + off, 0x0123456789ABCDEFULL);
        CHECK(scratch[off] == 0x01u && scratch[off + 7] == 0xEFu);
        CHECK(scratch[off + 8] == 0x77u);
        CHECK(bendian_load_be_u64(scratch + off) == 0x0123456789ABCDEFULL);

        bendian_store_le_u64(scratch + off, 0x0123456789ABCDEFULL);
        CHECK(scratch[off] == 0xEFu && scratch[off + 7] == 0x01u);
        CHECK(bendian_load_le_u64(scratch + off) == 0x0123456789ABCDEFULL);
    }
}

static void test_unaligned_signed_and_float(void) {
    uint8_t scratch[32];

    const int16_t i16_vals[] = {INT16_MIN, -12345, -1, 0, 1, 12345, INT16_MAX};
    const int32_t i24_vals[] = {-8388608, -1234567, -256, -1, 0, 1, 256, 1234567, 8388607};
    const int32_t i32_vals[] = {INT32_MIN, -987654321, -1, 0, 1, 987654321, INT32_MAX};
    const int64_t i64_vals[] = {INT64_MIN, -12345678901234567LL, -1, 0, 1, 12345678901234567LL, INT64_MAX};

    for (size_t off = 0; off < 8u; ++off) {
        for (size_t i = 0; i < sizeof(i16_vals) / sizeof(i16_vals[0]); ++i) {
            bendian_store_be_i16(scratch + off, i16_vals[i]);
            CHECK(bendian_load_be_i16(scratch + off) == i16_vals[i]);
            bendian_store_le_i16(scratch + off, i16_vals[i]);
            CHECK(bendian_load_le_i16(scratch + off) == i16_vals[i]);
        }

        for (size_t i = 0; i < sizeof(i24_vals) / sizeof(i24_vals[0]); ++i) {
            bendian_store_be_i24(scratch + off, i24_vals[i]);
            CHECK(bendian_load_be_i24(scratch + off) == i24_vals[i]);
            bendian_store_le_i24(scratch + off, i24_vals[i]);
            CHECK(bendian_load_le_i24(scratch + off) == i24_vals[i]);
        }

        for (size_t i = 0; i < sizeof(i32_vals) / sizeof(i32_vals[0]); ++i) {
            bendian_store_be_i32(scratch + off, i32_vals[i]);
            CHECK(bendian_load_be_i32(scratch + off) == i32_vals[i]);
            bendian_store_le_i32(scratch + off, i32_vals[i]);
            CHECK(bendian_load_le_i32(scratch + off) == i32_vals[i]);
        }

        for (size_t i = 0; i < sizeof(i64_vals) / sizeof(i64_vals[0]); ++i) {
            bendian_store_be_i64(scratch + off, i64_vals[i]);
            CHECK(bendian_load_be_i64(scratch + off) == i64_vals[i]);
            bendian_store_le_i64(scratch + off, i64_vals[i]);
            CHECK(bendian_load_le_i64(scratch + off) == i64_vals[i]);
        }

        /* IEEE-754 float (1.5f == 0x3FC00000) & double (-3.125 == 0xC009000000000000) */
        bendian_store_be_f32(scratch + off, 1.5f);
        CHECK(scratch[off] == 0x3Fu && scratch[off + 1] == 0xC0u &&
              scratch[off + 2] == 0x00u && scratch[off + 3] == 0x00u);
        CHECK(bendian_load_be_f32(scratch + off) == 1.5f);

        bendian_store_le_f32(scratch + off, 1.5f);
        CHECK(scratch[off] == 0x00u && scratch[off + 3] == 0x3Fu);
        CHECK(bendian_load_le_f32(scratch + off) == 1.5f);

        bendian_store_be_f64(scratch + off, -3.125);
        CHECK(scratch[off] == 0xC0u && scratch[off + 1] == 0x09u);
        CHECK(bendian_load_be_f64(scratch + off) == -3.125);

        bendian_store_le_f64(scratch + off, -3.125);
        CHECK(scratch[off + 7] == 0xC0u && scratch[off + 6] == 0x09u);
        CHECK(bendian_load_le_f64(scratch + off) == -3.125);
    }
}

static void test_wire_header_buffer_structs(void) {
    wire_packet_hdr_t hdr;
    memset(&hdr, 0, sizeof(hdr));

    hdr.tag = 0x42u;
    bendian_store_be_u24(hdr.payload_len.bytes, 1048575u);
    bendian_store_be_u16(hdr.stream_id.bytes, 0x1337u);
    bendian_store_be_u64(hdr.timestamp_ns.bytes, 1735689600123456789ULL);
    bendian_store_le_i24(hdr.sample_delta.bytes, -524287);
    bendian_store_le_u32(hdr.crc32.bytes, 0xCBF43926u);

    uint8_t wire[sizeof(wire_packet_hdr_t)];
    memcpy(wire, &hdr, sizeof(wire));

    const wire_packet_hdr_t *parsed = (const wire_packet_hdr_t *)wire;
    CHECK(parsed->tag == 0x42u);
    CHECK(bendian_load_be_u24(parsed->payload_len.bytes) == 1048575u);
    CHECK(bendian_load_be_u16(parsed->stream_id.bytes) == 0x1337u);
    CHECK(bendian_load_be_u64(parsed->timestamp_ns.bytes) == 1735689600123456789ULL);
    CHECK(bendian_load_le_i24(parsed->sample_delta.bytes) == -524287);
    CHECK(bendian_load_le_u32(parsed->crc32.bytes) == 0xCBF43926u);
}

int main(void) {
    test_byte_reversal_and_native_order();
    test_unaligned_unsigned_loads_and_stores();
    test_unaligned_signed_and_float();
    test_wire_header_buffer_structs();

    if (g_failed != 0) {
        fprintf(stderr, "FAILED: %d/%d assertions failed.\n", g_failed, g_checks);
        return 1;
    }
    printf("OK: %d/%d assertions passed.\n", g_checks, g_checks);
    return 0;
}
