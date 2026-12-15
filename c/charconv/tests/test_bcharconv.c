#ifdef USE_SINGLE_HEADER
#  define BCHARCONV_HEADER_ONLY
#  include "bcharconv.h"
#else
#  include "bcharconv.h"
#endif

#include <float.h>
#include <limits.h>
#include <locale.h>
#include <math.h>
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

static uint64_t f64_bits(double v) {
    uint64_t u = 0;
    memcpy(&u, &v, sizeof(u));
    return u;
}

static double bits_f64(uint64_t u) {
    double v = 0.0;
    memcpy(&v, &u, sizeof(v));
    return v;
}

static uint32_t f32_bits(float v) {
    uint32_t u = 0;
    memcpy(&u, &v, sizeof(u));
    return u;
}

static float bits_f32(uint32_t u) {
    float v = 0.0f;
    memcpy(&v, &u, sizeof(v));
    return v;
}

/* -------------------------------------------------------------------------
 * 1. Integer `to_chars` & `from_chars` Tests (All Widths & Bases 2..36)
 * ------------------------------------------------------------------------- */
static void test_integers(void) {
    char buf[128];

    CHECK(strcmp(bcharconv_err_str(BCHARCONV_OK), "ok") == 0);
    CHECK(bcharconv_err_str(BCHARCONV_INVALID_ARGUMENT) != NULL);

    /* Base 2..36 round-trip for i64 and u64 */
    const int64_t i64_vals[] = {
        0, 1, -1, 42, -42, 127, -128, 32767, -32768,
        INT32_MAX, INT32_MIN, INT64_MAX, INT64_MIN
    };
    for (int base = 2; base <= 36; ++base) {
        for (size_t i = 0; i < sizeof(i64_vals) / sizeof(i64_vals[0]); ++i) {
            memset(buf, 0x5a, sizeof(buf));
            bcharconv_to_chars_result_t tr = bcharconv_to_chars_i64(buf, buf + 80, i64_vals[i], base);
            CHECK(tr.ec == BCHARCONV_OK);
            CHECK(*tr.ptr == 0x5a); /* Never writes NUL past end */

            int64_t parsed = 999;
            bcharconv_from_chars_result_t fr = bcharconv_from_chars_i64(buf, tr.ptr, &parsed, base);
            CHECK(fr.ec == BCHARCONV_OK);
            CHECK(fr.ptr == tr.ptr);
            CHECK(parsed == i64_vals[i]);
        }

        const uint64_t u64_vals[] = {
            0u, 1u, 255u, 65535u, UINT32_MAX, UINT64_C(9223372036854775808), UINT64_MAX
        };
        for (size_t i = 0; i < sizeof(u64_vals) / sizeof(u64_vals[0]); ++i) {
            bcharconv_to_chars_result_t tr = bcharconv_to_chars_u64(buf, buf + 80, u64_vals[i], base);
            CHECK(tr.ec == BCHARCONV_OK);
            uint64_t parsed = 777u;
            bcharconv_from_chars_result_t fr = bcharconv_from_chars_u64(buf, tr.ptr, &parsed, base);
            CHECK(fr.ec == BCHARCONV_OK);
            CHECK(fr.ptr == tr.ptr);
            CHECK(parsed == u64_vals[i]);
        }
    }

    /* Uppercase digits accepted in from_chars */
    {
        const char *hex_up = "DEADBEEFCAFEBABE";
        uint64_t v = 0;
        bcharconv_from_chars_result_t fr = bcharconv_from_chars_u64(
            hex_up, hex_up + strlen(hex_up), &v, 16);
        CHECK(fr.ec == BCHARCONV_OK && v == UINT64_C(0xdeadbeefcafebabe));
    }

    /* Exact boundary & overflow checks for i8/u8/i16/u16/i32/u32/i64/u64 */
    {
        int8_t v8 = 42;
        const char *lit_i8_min = "-128";
        bcharconv_from_chars_result_t r = bcharconv_from_chars_i8(lit_i8_min, lit_i8_min + 4, &v8, 10);
        CHECK(r.ec == BCHARCONV_OK && v8 == -128);
        v8 = 42;
        const char *ov8 = "-129xyz";
        r = bcharconv_from_chars_i8(ov8, ov8 + 7, &v8, 10);
        CHECK(r.ec == BCHARCONV_RESULT_OUT_OF_RANGE && v8 == 42 && r.ptr == ov8 + 4);

        uint8_t u8 = 11;
        const char *ovu8 = "256!";
        r = bcharconv_from_chars_u8(ovu8, ovu8 + 4, &u8, 10);
        CHECK(r.ec == BCHARCONV_RESULT_OUT_OF_RANGE && u8 == 11 && r.ptr == ovu8 + 3);
        const char *lit_u8_max = "255";
        r = bcharconv_from_chars_u8(lit_u8_max, lit_u8_max + 3, &u8, 10);
        CHECK(r.ec == BCHARCONV_OK && u8 == 255);

        int16_t v16 = 9;
        const char *lit_i16_min = "-32768";
        const char *lit_i16_ov  = "32768";
        CHECK(bcharconv_from_chars_i16(lit_i16_min, lit_i16_min + 6, &v16, 10).ec == BCHARCONV_OK && v16 == -32768);
        CHECK(bcharconv_from_chars_i16(lit_i16_ov, lit_i16_ov + 5, &v16, 10).ec == BCHARCONV_RESULT_OUT_OF_RANGE && v16 == -32768);

        uint16_t u16 = 9;
        const char *lit_u16_max = "65535";
        const char *lit_u16_ov  = "65536";
        CHECK(bcharconv_from_chars_u16(lit_u16_max, lit_u16_max + 5, &u16, 10).ec == BCHARCONV_OK && u16 == 65535u);
        CHECK(bcharconv_from_chars_u16(lit_u16_ov, lit_u16_ov + 5, &u16, 10).ec == BCHARCONV_RESULT_OUT_OF_RANGE && u16 == 65535u);

        int32_t v32 = 9;
        const char *lit_i32_min = "-2147483648";
        const char *lit_i32_ov  = "-2147483649";
        CHECK(bcharconv_from_chars_i32(lit_i32_min, lit_i32_min + 11, &v32, 10).ec == BCHARCONV_OK && v32 == INT32_MIN);
        CHECK(bcharconv_from_chars_i32(lit_i32_ov, lit_i32_ov + 11, &v32, 10).ec == BCHARCONV_RESULT_OUT_OF_RANGE && v32 == INT32_MIN);

        uint32_t u32 = 9;
        const char *lit_u32_max = "4294967295";
        const char *lit_u32_ov  = "4294967296";
        CHECK(bcharconv_from_chars_u32(lit_u32_max, lit_u32_max + 10, &u32, 10).ec == BCHARCONV_OK && u32 == UINT32_MAX);
        CHECK(bcharconv_from_chars_u32(lit_u32_ov, lit_u32_ov + 10, &u32, 10).ec == BCHARCONV_RESULT_OUT_OF_RANGE && u32 == UINT32_MAX);

        int64_t v64 = 123;
        const char *ov64_neg = "-9223372036854775809end";
        r = bcharconv_from_chars_i64(ov64_neg, ov64_neg + strlen(ov64_neg), &v64, 10);
        CHECK(r.ec == BCHARCONV_RESULT_OUT_OF_RANGE && v64 == 123 && strcmp(r.ptr, "end") == 0);

        const char *ov64_pos = "9223372036854775808";
        r = bcharconv_from_chars_i64(ov64_pos, ov64_pos + strlen(ov64_pos), &v64, 10);
        CHECK(r.ec == BCHARCONV_RESULT_OUT_OF_RANGE && v64 == 123);

        uint64_t u64 = 55;
        const char *ovu64 = "18446744073709551616";
        r = bcharconv_from_chars_u64(ovu64, ovu64 + strlen(ovu64), &u64, 10);
        CHECK(r.ec == BCHARCONV_RESULT_OUT_OF_RANGE && u64 == 55);
    }

    /* Grammar rejection: leading whitespace, '+', lone '-', negative unsigned, invalid base */
    {
        int32_t v = 77;
        const char *s1 = " 42";
        bcharconv_from_chars_result_t r = bcharconv_from_chars_i32(s1, s1 + 3, &v, 10);
        CHECK(r.ec == BCHARCONV_INVALID_ARGUMENT && r.ptr == s1 && v == 77);

        const char *s2 = "+42";
        r = bcharconv_from_chars_i32(s2, s2 + 3, &v, 10);
        CHECK(r.ec == BCHARCONV_INVALID_ARGUMENT && r.ptr == s2 && v == 77);

        const char *s3 = "-";
        r = bcharconv_from_chars_i32(s3, s3 + 1, &v, 10);
        CHECK(r.ec == BCHARCONV_INVALID_ARGUMENT && r.ptr == s3 && v == 77);

        const char *s4 = "-abc";
        r = bcharconv_from_chars_i32(s4, s4 + 4, &v, 10);
        CHECK(r.ec == BCHARCONV_INVALID_ARGUMENT && r.ptr == s4 && v == 77);

        uint32_t uv = 88;
        const char *s5 = "-1";
        r = bcharconv_from_chars_u32(s5, s5 + 2, &uv, 10);
        CHECK(r.ec == BCHARCONV_INVALID_ARGUMENT && r.ptr == s5 && uv == 88);

        /* 0x10 in base 16 parses "0" and stops at 'x' */
        const char *s6 = "0x10";
        r = bcharconv_from_chars_u32(s6, s6 + 4, &uv, 16);
        CHECK(r.ec == BCHARCONV_OK && uv == 0u && r.ptr == s6 + 1);

        CHECK(bcharconv_to_chars_i32(buf, buf + 16, 10, 1).ec == BCHARCONV_INVALID_ARGUMENT);
        CHECK(bcharconv_to_chars_i32(buf, buf + 16, 10, 37).ec == BCHARCONV_INVALID_ARGUMENT);
    }

    /* Buffer too small + C11 _Generic macros */
    {
        char small[5];
        memset(small, '?', sizeof(small));
        int32_t x = -1234; /* needs 5 bytes */
        bcharconv_to_chars_result_t tr = BCHARCONV_TO_CHARS_INT(small, small + 4, x, 10);
        CHECK(tr.ec == BCHARCONV_VALUE_TOO_LARGE && tr.ptr == small + 4);
        CHECK(small[4] == '?');

        tr = BCHARCONV_TO_CHARS_INT(small, small + 5, x, 10);
        CHECK(tr.ec == BCHARCONV_OK && tr.ptr == small + 5 && memcmp(small, "-1234", 5) == 0);

        int32_t y = 0;
        bcharconv_from_chars_result_t fr = BCHARCONV_FROM_CHARS_INT(small, small + 5, &y, 10);
        CHECK(fr.ec == BCHARCONV_OK && y == -1234);
    }
}

/* -------------------------------------------------------------------------
 * 2. IEEE-754 `double` & `float` Shortest Round-Trip & Precision Formatting
 * ------------------------------------------------------------------------- */
static void check_f64_roundtrip(double v) {
    char buf[64];
    bcharconv_to_chars_result_t tr = bcharconv_to_chars_f64(buf, buf + sizeof(buf), v);
    CHECK(tr.ec == BCHARCONV_OK);

    double parsed = 0.0;
    bcharconv_from_chars_result_t fr = bcharconv_from_chars_f64(
        buf, tr.ptr, &parsed, BCHARCONV_FMT_GENERAL);
    CHECK(fr.ec == BCHARCONV_OK);
    CHECK(fr.ptr == tr.ptr);
    CHECK(f64_bits(parsed) == f64_bits(v));

    /* Also test HEX round-trip */
    tr = bcharconv_to_chars_f64_fmt(buf, buf + sizeof(buf), v, BCHARCONV_FMT_HEX);
    CHECK(tr.ec == BCHARCONV_OK);
    fr = bcharconv_from_chars_f64(buf, tr.ptr, &parsed, BCHARCONV_FMT_HEX);
    CHECK(fr.ec == BCHARCONV_OK && fr.ptr == tr.ptr);
    CHECK(f64_bits(parsed) == f64_bits(v));
}

static void check_f32_roundtrip(float v) {
    char buf[64];
    bcharconv_to_chars_result_t tr = bcharconv_to_chars_f32(buf, buf + sizeof(buf), v);
    CHECK(tr.ec == BCHARCONV_OK);

    float parsed = 0.0f;
    bcharconv_from_chars_result_t fr = bcharconv_from_chars_f32(
        buf, tr.ptr, &parsed, BCHARCONV_FMT_GENERAL);
    CHECK(fr.ec == BCHARCONV_OK);
    CHECK(fr.ptr == tr.ptr);
    CHECK(f32_bits(parsed) == f32_bits(v));

    /* Also test HEX round-trip */
    tr = bcharconv_to_chars_f32_fmt(buf, buf + sizeof(buf), v, BCHARCONV_FMT_HEX);
    CHECK(tr.ec == BCHARCONV_OK);
    fr = bcharconv_from_chars_f32(buf, tr.ptr, &parsed, BCHARCONV_FMT_HEX);
    CHECK(fr.ec == BCHARCONV_OK && fr.ptr == tr.ptr);
    CHECK(f32_bits(parsed) == f32_bits(v));
}

static void test_float_shortest_and_formats(void) {
    char buf[128];

    /* Attempt comma-decimal locale to verify complete locale independence */
    (void)setlocale(LC_NUMERIC, "de_DE.UTF-8");

    /* Exact shortest outputs */
    struct { double val; const char *expect; } exact_f64[] = {
        { 0.0,   "0" },
        { -0.0,  "-0" },
        { 0.1,   "0.1" },
        { 0.2,   "0.2" },
        { 0.3,   "0.3" },
        { 1.0,   "1" },
        { 10000.0,  "10000" },
        { 100000.0, "1e+05" },
        { 0.001,    "0.001" },
        { 0.0001,   "1e-04" },
        { 123456.0, "123456" },
    };
    for (size_t i = 0; i < sizeof(exact_f64) / sizeof(exact_f64[0]); ++i) {
        bcharconv_to_chars_result_t tr = bcharconv_to_chars_f64(buf, buf + sizeof(buf), exact_f64[i].val);
        CHECK(tr.ec == BCHARCONV_OK);
        *tr.ptr = '\0';
        CHECK(strcmp(buf, exact_f64[i].expect) == 0);
        check_f64_roundtrip(exact_f64[i].val);
    }

    /* Shortest f32 outputs (0.1f is "0.1", NOT 17-digit double promotion!) */
    {
        bcharconv_to_chars_result_t tr = bcharconv_to_chars_f32(buf, buf + sizeof(buf), 0.1f);
        CHECK(tr.ec == BCHARCONV_OK);
        *tr.ptr = '\0';
        CHECK(strcmp(buf, "0.1") == 0);

        tr = bcharconv_to_chars_f32(buf, buf + sizeof(buf), 0.3f);
        CHECK(tr.ec == BCHARCONV_OK);
        *tr.ptr = '\0';
        CHECK(strcmp(buf, "0.3") == 0);
    }

    /* Extreme IEEE-754 f64 & f32 constants (subnormals, min/max normals, powers of 2) */
    const double edge_f64[] = {
        DBL_MIN, -DBL_MIN, DBL_MAX, -DBL_MAX,
        bits_f64(UINT64_C(1)),                      /* DBL_TRUE_MIN (~4.94e-324) */
        bits_f64(UINT64_C(0x000fffffffffffff)),     /* Max subnormal */
        bits_f64(UINT64_C(0x0010000000000001)),     /* DBL_MIN + 1 ULP */
        1e23, 1e-100, 1e-308, 3.14159265358979323846,
        0.5, 0.25, 0.125, 9007199254740991.0, 9007199254740992.0
    };
    for (size_t i = 0; i < sizeof(edge_f64) / sizeof(edge_f64[0]); ++i) {
        check_f64_roundtrip(edge_f64[i]);
    }

    const float edge_f32[] = {
        FLT_MIN, -FLT_MIN, FLT_MAX, -FLT_MAX,
        bits_f32(1u),                  /* FLT_TRUE_MIN */
        bits_f32(0x007fffffu),         /* Max f32 subnormal */
        0.1f, 0.2f, 0.3f, 3.1415927f, 1e20f, 1e-38f
    };
    for (size_t i = 0; i < sizeof(edge_f32) / sizeof(edge_f32[0]); ++i) {
        check_f32_roundtrip(edge_f32[i]);
    }

    /* 1,500 deterministic xorshift64 random f64 & f32 round-trip checks */
    uint64_t rng = UINT64_C(0x9e3779b97f4a7c15);
    for (int i = 0; i < 1500; ++i) {
        rng ^= rng << 13u;
        rng ^= rng >> 7u;
        rng ^= rng << 17u;
        if (((rng >> 52u) & UINT64_C(0x7ff)) != UINT64_C(0x7ff)) {
            check_f64_roundtrip(bits_f64(rng));
        }
        uint32_t r32 = (uint32_t)(rng >> 19u);
        if (((r32 >> 23u) & 0xffu) != 0xffu) {
            check_f32_roundtrip(bits_f32(r32));
        }
    }

    /* Precision-specified FIXED, SCIENTIFIC, GENERAL, HEX + exact RNE ties */
    {
        /* 0.125 rounded to 2 fixed digits -> exact tie with even '2' -> "0.12" */
        bcharconv_to_chars_result_t tr = bcharconv_to_chars_f64_prec(
            buf, buf + sizeof(buf), 0.125, BCHARCONV_FMT_FIXED, 2);
        CHECK(tr.ec == BCHARCONV_OK);
        *tr.ptr = '\0';
        CHECK(strcmp(buf, "0.12") == 0);

        /* 0.375 rounded to 2 fixed digits -> exact tie with odd '7' -> "0.38" */
        tr = bcharconv_to_chars_f64_prec(buf, buf + sizeof(buf), 0.375, BCHARCONV_FMT_FIXED, 2);
        CHECK(tr.ec == BCHARCONV_OK);
        *tr.ptr = '\0';
        CHECK(strcmp(buf, "0.38") == 0);

        /* Carry propagation across 9.99 -> "10.0" in FIXED and "1.0e+01" in SCIENTIFIC */
        tr = bcharconv_to_chars_f64_prec(buf, buf + sizeof(buf), 9.99, BCHARCONV_FMT_FIXED, 1);
        CHECK(tr.ec == BCHARCONV_OK);
        *tr.ptr = '\0';
        CHECK(strcmp(buf, "10.0") == 0);

        tr = bcharconv_to_chars_f64_prec(buf, buf + sizeof(buf), 9.99, BCHARCONV_FMT_SCIENTIFIC, 1);
        CHECK(tr.ec == BCHARCONV_OK);
        *tr.ptr = '\0';
        CHECK(strcmp(buf, "1.0e+01") == 0);

        /* GENERAL with precision strips trailing zeros */
        tr = bcharconv_to_chars_f64_prec(buf, buf + sizeof(buf), 12.3400, BCHARCONV_FMT_GENERAL, 6);
        CHECK(tr.ec == BCHARCONV_OK);
        *tr.ptr = '\0';
        CHECK(strcmp(buf, "12.34") == 0);

        /* HEX shortest & precision */
        tr = bcharconv_to_chars_f64_fmt(buf, buf + sizeof(buf), 1.5, BCHARCONV_FMT_HEX);
        CHECK(tr.ec == BCHARCONV_OK);
        *tr.ptr = '\0';
        CHECK(strcmp(buf, "1.8p+0") == 0);

        tr = bcharconv_to_chars_f64_prec(buf, buf + sizeof(buf), 1.5, BCHARCONV_FMT_HEX, 3);
        CHECK(tr.ec == BCHARCONV_OK);
        *tr.ptr = '\0';
        CHECK(strcmp(buf, "1.800p+0") == 0);

        /* Special values */
        tr = bcharconv_to_chars_f64(buf, buf + sizeof(buf), INFINITY);
        *tr.ptr = '\0';
        CHECK(strcmp(buf, "inf") == 0);

        tr = bcharconv_to_chars_f64(buf, buf + sizeof(buf), -INFINITY);
        *tr.ptr = '\0';
        CHECK(strcmp(buf, "-inf") == 0);

        tr = bcharconv_to_chars_f64(buf, buf + sizeof(buf), bits_f64(UINT64_C(0x7ff8000000000000)));
        *tr.ptr = '\0';
        CHECK(strcmp(buf, "nan") == 0);

        tr = bcharconv_to_chars_f64(buf, buf + sizeof(buf), bits_f64(UINT64_C(0xfff8000000000000)));
        *tr.ptr = '\0';
        CHECK(strcmp(buf, "-nan") == 0);
    }

    (void)setlocale(LC_NUMERIC, "C");
}

/* -------------------------------------------------------------------------
 * 3. IEEE-754 `from_chars` Boundary Ties, Subnormals, Overflow, & Grammar
 * ------------------------------------------------------------------------- */
static void test_float_parsing_edges(void) {
    double d = 0.0;
    float  f = 0.0f;

    /* Exact 2^53 + 1 tie-to-even (9007199254740992) vs 2^53 + 3 tie-to-even (9007199254740996) */
    {
        const char *s_tie_even = "9007199254740993";
        bcharconv_from_chars_result_t r = bcharconv_from_chars_f64(
            s_tie_even, s_tie_even + strlen(s_tie_even), &d, BCHARCONV_FMT_GENERAL);
        CHECK(r.ec == BCHARCONV_OK && d == 9007199254740992.0);

        const char *s_tie_odd = "9007199254740995";
        r = bcharconv_from_chars_f64(
            s_tie_odd, s_tie_odd + strlen(s_tie_odd), &d, BCHARCONV_FMT_GENERAL);
        CHECK(r.ec == BCHARCONV_OK && d == 9007199254740996.0);
    }

    /* Exact 0.5 * DBL_TRUE_MIN hex & 800-digit decimal halfway tie vs +epsilon */
    {
        const char *hex_half = "1p-1075";
        bcharconv_from_chars_result_t r = bcharconv_from_chars_f64(
            hex_half, hex_half + strlen(hex_half), &d, BCHARCONV_FMT_HEX);
        CHECK(r.ec == BCHARCONV_RESULT_OUT_OF_RANGE && f64_bits(d) == UINT64_C(0));

        const char *hex_above = "1.0000000000001p-1075";
        r = bcharconv_from_chars_f64(
            hex_above, hex_above + strlen(hex_above), &d, BCHARCONV_FMT_HEX);
        CHECK(r.ec == BCHARCONV_OK && f64_bits(d) == UINT64_C(1));

        /* Subnormal decimal 5e-324 -> DBL_TRUE_MIN (OK), 1e-324 -> underflow 0.0 (RESULT_OUT_OF_RANGE) */
        const char *sub_ok = "5e-324";
        r = bcharconv_from_chars_f64(sub_ok, sub_ok + strlen(sub_ok), &d, BCHARCONV_FMT_GENERAL);
        CHECK(r.ec == BCHARCONV_OK && f64_bits(d) == UINT64_C(1));

        const char *sub_uf = "-1e-324";
        r = bcharconv_from_chars_f64(sub_uf, sub_uf + strlen(sub_uf), &d, BCHARCONV_FMT_GENERAL);
        CHECK(r.ec == BCHARCONV_RESULT_OUT_OF_RANGE && f64_bits(d) == UINT64_C(0x8000000000000000));

        /* Overflow -> +-INFINITY + RESULT_OUT_OF_RANGE */
        const char *ovf = "-1e309";
        r = bcharconv_from_chars_f64(ovf, ovf + strlen(ovf), &d, BCHARCONV_FMT_GENERAL);
        CHECK(r.ec == BCHARCONV_RESULT_OUT_OF_RANGE && isinf(d) && signbit(d));

        const char *ovf32 = "1e39";
        r = bcharconv_from_chars_f32(ovf32, ovf32 + strlen(ovf32), &f, BCHARCONV_FMT_GENERAL);
        CHECK(r.ec == BCHARCONV_RESULT_OUT_OF_RANGE && isinf(f) && !signbit(f));
    }

    /* Long 820-digit decimal string (tests sticky truncation in HPD) */
    {
        char big[840];
        big[0] = '0';
        big[1] = '.';
        big[2] = '5';
        memset(big + 3, '0', 810u);
        big[813] = '1'; /* strictly > 0.5 by 10^-812! */
        /* 0.5000...001 should round UP above 0.5? Wait: 0.5 itself is exact in IEEE-754,
         * test 1.00000000000000011102230246251565404236316680908203125 (1 + 2^-53 exact tie)! */
        const char *tie_1_ulp =
            "1.00000000000000011102230246251565404236316680908203125";
        bcharconv_from_chars_result_t r = bcharconv_from_chars_f64(
            tie_1_ulp, tie_1_ulp + strlen(tie_1_ulp), &d, BCHARCONV_FMT_GENERAL);
        CHECK(r.ec == BCHARCONV_OK && d == 1.0); /* exact tie rounds to even 1.0 */

        char tie_plus[900];
        size_t base_len = strlen(tie_1_ulp);
        memcpy(tie_plus, tie_1_ulp, base_len);
        memset(tie_plus + base_len, '0', 800u);
        tie_plus[base_len + 800u] = '1';
        r = bcharconv_from_chars_f64(
            tie_plus, tie_plus + base_len + 801u, &d, BCHARCONV_FMT_GENERAL);
        CHECK(r.ec == BCHARCONV_OK && f64_bits(d) == UINT64_C(0x3ff0000000000001));
    }

    /* Special tokens & format grammar enforcement */
    {
        const char *s_inf = "infinit";
        bcharconv_from_chars_result_t r = bcharconv_from_chars_f64(
            s_inf, s_inf + 7, &d, BCHARCONV_FMT_GENERAL);
        CHECK(r.ec == BCHARCONV_OK && isinf(d) && !signbit(d) && r.ptr == s_inf + 3);

        const char *s_inf2 = "-InFiNiTy!";
        r = bcharconv_from_chars_f64(s_inf2, s_inf2 + 10, &d, BCHARCONV_FMT_GENERAL);
        CHECK(r.ec == BCHARCONV_OK && isinf(d) && signbit(d) && r.ptr == s_inf2 + 9);

        const char *s_nan1 = "NaN(payload_42)rest";
        r = bcharconv_from_chars_f64(s_nan1, s_nan1 + strlen(s_nan1), &d, BCHARCONV_FMT_GENERAL);
        CHECK(r.ec == BCHARCONV_OK && isnan(d) && strcmp(r.ptr, "rest") == 0);

        const char *s_nan2 = "-nan(unclosed";
        r = bcharconv_from_chars_f64(s_nan2, s_nan2 + strlen(s_nan2), &d, BCHARCONV_FMT_GENERAL);
        CHECK(r.ec == BCHARCONV_OK && isnan(d) && signbit(d) && strcmp(r.ptr, "(unclosed") == 0);

        /* FIXED stops before exponent */
        const char *s_fix = "2.5e3";
        r = bcharconv_from_chars_f64(s_fix, s_fix + 5, &d, BCHARCONV_FMT_FIXED);
        CHECK(r.ec == BCHARCONV_OK && d == 2.5 && strcmp(r.ptr, "e3") == 0);

        /* SCIENTIFIC rejects missing exponent */
        d = 99.0;
        const char *s_noexp = "2.5";
        r = bcharconv_from_chars_f64(s_noexp, s_noexp + 3, &d, BCHARCONV_FMT_SCIENTIFIC);
        CHECK(r.ec == BCHARCONV_INVALID_ARGUMENT && r.ptr == s_noexp && d == 99.0);

        /* Leading '+' and leading space rejected */
        const char *s_plus  = "+2.5";
        const char *s_space = " 2.5";
        r = bcharconv_from_chars_f64(s_plus, s_plus + 4, &d, BCHARCONV_FMT_GENERAL);
        CHECK(r.ec == BCHARCONV_INVALID_ARGUMENT && d == 99.0);
        r = bcharconv_from_chars_f64(s_space, s_space + 4, &d, BCHARCONV_FMT_GENERAL);
        CHECK(r.ec == BCHARCONV_INVALID_ARGUMENT && d == 99.0);
    }
}

int main(void) {
    test_integers();
    test_float_shortest_and_formats();
    test_float_parsing_edges();

    if (g_fails != 0) {
        fprintf(stderr, "FAILED %d / %d assertions\n", g_fails, g_checks);
        return 1;
    }
    printf("All %d assertions in test_bcharconv passed!\n", g_checks);
    return 0;
}
