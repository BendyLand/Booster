#ifdef USE_SINGLE_HEADER
#  define BTEST_HEADER_ONLY
#  include "btest.h"
#else
#  include "btest.h"
#endif

#include <float.h>
#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* -------------------------------------------------------------------------
 * Tracking Allocator (`booster_alloc_t` / `btest_alloc_t`)
 * ------------------------------------------------------------------------- */
typedef struct {
    size_t active_blocks;
    size_t active_bytes;
    size_t total_allocs;
} track_alloc_ctx_t;

static void *track_alloc_fn(size_t bytes, size_t align, void *ctx) {
    track_alloc_ctx_t *t = (track_alloc_ctx_t *)ctx;
    void *raw;
    uintptr_t start;
    uintptr_t aligned;

    if (bytes == 0) bytes = 1u;
    if (align < 16u) align = 16u;
    raw = malloc(bytes + align + sizeof(void *));
    if (!raw) return NULL;
    start   = (uintptr_t)raw + sizeof(void *);
    aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;

    t->active_blocks++;
    t->active_bytes += bytes;
    t->total_allocs++;
    return (void *)aligned;
}

static void track_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    track_alloc_ctx_t *t = (track_alloc_ctx_t *)ctx;
    (void)align;
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    t->active_blocks--;
    t->active_bytes -= bytes;
    free(((void **)ptr)[-1]);
}

#if defined(__SANITIZE_ADDRESS__)
#  define TEST_UNDER_ASAN 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define TEST_UNDER_ASAN 1
#  endif
#endif
#ifndef TEST_UNDER_ASAN
#  define TEST_UNDER_ASAN 0
#endif

static bool can_test_sigsegv(void) {
#if TEST_UNDER_ASAN
    const char *opts = getenv("ASAN_OPTIONS");
    if (opts && (strstr(opts, "allow_user_segv_handler=0") != NULL ||
                 strstr(opts, "handle_segv=2") != NULL)) {
        return false;
    }
    return true;
#else
    return true;
#endif
}

/* =========================================================================
 * Helper Inner Test Cases (exercising failures, REQUIRE unwinding, fixtures,
 * data-driven cases, and intentional fatal signals on isolated inner runners)
 * ========================================================================= */
typedef struct {
    int setup_count;
    int body_count;
    int teardown_count;
    int after_require_count;
} inner_probe_t;

static void inner_case_pass(btest_ctx_t *ctx) {
    int local_val = 21;
    BTEST_CHECK(ctx, local_val == 21);
    BTEST_CHECK_EQ_I64(ctx, local_val * 2, 42);
    BTEST_CHECK_NE_I64(ctx, -5, 5);
    BTEST_CHECK_LT_I64(ctx, -10, -2);
    BTEST_CHECK_LE_I64(ctx, -10, -10);
    BTEST_CHECK_GT_I64(ctx, 100, 99);
    BTEST_CHECK_GE_I64(ctx, 100, 100);
    BTEST_CHECK_EQ_U64(ctx, 0xCAFEBABEULL, 0xCAFEBABEULL);
}

static void inner_case_nonfatal_failures(btest_ctx_t *ctx) {
    uint8_t a[4] = { 0x10, 0x20, 0x30, 0x40 };
    uint8_t b[4] = { 0x10, 0x99, 0x30, 0x40 };
    /* All three non-fatal checks must execute in sequence */
    BTEST_CHECK_EQ_I64(ctx, 10, 20);
    BTEST_CHECK_EQ_STR(ctx, "alpha\nbeta_actual\ngamma", "alpha\nbeta_expected\ngamma");
    BTEST_CHECK_EQ_MEM(ctx, a, b, sizeof(a));
}

static void inner_case_require_aborts_only_self(btest_ctx_t *ctx) {
    inner_probe_t *p = (inner_probe_t *)btest_ctx_user_data(ctx);
    p->body_count++;
    BTEST_CHECK_EQ_I64(ctx, 1, 1);
    BTEST_REQUIRE_EQ_I64(ctx, 7, 99);
    /* Must never reach this line! */
    p->after_require_count++;
}

static void inner_case_runs_after_require(btest_ctx_t *ctx) {
    inner_probe_t *p = (inner_probe_t *)btest_ctx_user_data(ctx);
    p->body_count++;
    BTEST_REQUIRE(ctx, p->after_require_count == 0);
}

typedef struct {
    int magic;
} sample_fixture_t;

static bool inner_fixture_setup(btest_ctx_t *ctx, void **out_fx) {
    inner_probe_t *p = (inner_probe_t *)btest_ctx_user_data(ctx);
    sample_fixture_t *fx = (sample_fixture_t *)malloc(sizeof(sample_fixture_t));
    BTEST_REQUIRE_NOT_NULL(ctx, fx);
    fx->magic = 0x1234;
    p->setup_count++;
    *out_fx = fx;
    return true;
}

static void inner_fixture_body_abort(btest_ctx_t *ctx) {
    inner_probe_t *p = (inner_probe_t *)btest_ctx_user_data(ctx);
    sample_fixture_t *fx = (sample_fixture_t *)btest_ctx_fixture(ctx);
    BTEST_REQUIRE_NOT_NULL(ctx, fx);
    BTEST_CHECK_EQ_I64(ctx, fx->magic, 0x1234);
    p->body_count++;
    /* Abort via REQUIRE: teardown MUST still execute and free `fx`! */
    BTEST_REQUIRE_MSG(ctx, false, "intentional fixture body abort");
    p->after_require_count++;
}

static void inner_fixture_teardown(btest_ctx_t *ctx, void *raw_fx) {
    inner_probe_t *p = (inner_probe_t *)btest_ctx_user_data(ctx);
    sample_fixture_t *fx = (sample_fixture_t *)raw_fx;
    BTEST_CHECK_NOT_NULL(ctx, fx);
    if (fx) {
        BTEST_CHECK_EQ_I64(ctx, fx->magic, 0x1234);
        free(fx);
    }
    p->teardown_count++;
}

static void inner_raise_sigabrt(btest_ctx_t *ctx) {
    (void)ctx;
    (void)raise(SIGABRT);
}

static void inner_raise_sigfpe(btest_ctx_t *ctx) {
    (void)ctx;
    (void)raise(SIGFPE);
}

static void inner_raise_sigill(btest_ctx_t *ctx) {
    (void)ctx;
    (void)raise(SIGILL);
}

static void inner_raise_sigsegv(btest_ctx_t *ctx) {
    (void)ctx;
    (void)raise(SIGSEGV);
}

static void inner_missing_signal(btest_ctx_t *ctx) {
    BTEST_CHECK_EQ_I64(ctx, 2 + 2, 4);
}

/* =========================================================================
 * Outer Self-Hosted Test Suites
 * ========================================================================= */

/* 1. Typed Assertions & Shadow-Hygiene Suite */
static void test_typed_assertions(btest_ctx_t *ctx) {
    int x = 10;
    int y = 20;
    const char *s1 = "booster_c11_test";
    const char *s2 = "booster_c11_test";
    const uint8_t buf1[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    const uint8_t buf2[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };

    BTEST_CHECK(ctx, true);
    BTEST_REQUIRE(ctx, 1 + 1 == 2);
    BTEST_CHECK_MSG(ctx, x < y, "x should be smaller than y");
    BTEST_REQUIRE_MSG(ctx, y > x, "y should exceed x");

    /* Signed 64-bit */
    BTEST_CHECK_EQ_I64(ctx, INT64_MIN, INT64_MIN);
    BTEST_CHECK_NE_I64(ctx, INT64_MIN, INT64_MAX);
    BTEST_CHECK_LT_I64(ctx, INT64_MIN, 0);
    BTEST_CHECK_LE_I64(ctx, -42, -42);
    BTEST_CHECK_GT_I64(ctx, INT64_MAX, 0);
    BTEST_CHECK_GE_I64(ctx, 0, -1);
    BTEST_REQUIRE_EQ_I64(ctx, x + y, 30);
    BTEST_REQUIRE_NE_I64(ctx, x, y);
    BTEST_REQUIRE_LT_I64(ctx, x, y);
    BTEST_REQUIRE_LE_I64(ctx, x, 10);
    BTEST_REQUIRE_GT_I64(ctx, y, x);
    BTEST_REQUIRE_GE_I64(ctx, y, 20);

    /* Unsigned 64-bit */
    BTEST_CHECK_EQ_U64(ctx, UINT64_MAX, UINT64_MAX);
    BTEST_CHECK_NE_U64(ctx, 0u, UINT64_MAX);
    BTEST_CHECK_LT_U64(ctx, 0u, 1u);
    BTEST_CHECK_LE_U64(ctx, 5u, 5u);
    BTEST_CHECK_GT_U64(ctx, UINT64_MAX, 1u);
    BTEST_CHECK_GE_U64(ctx, 9u, 9u);
    BTEST_REQUIRE_EQ_U64(ctx, 1024u, 1024u);
    BTEST_REQUIRE_NE_U64(ctx, 1u, 2u);
    BTEST_REQUIRE_LT_U64(ctx, 7u, 8u);
    BTEST_REQUIRE_LE_U64(ctx, 8u, 8u);
    BTEST_REQUIRE_GT_U64(ctx, 9u, 8u);
    BTEST_REQUIRE_GE_U64(ctx, 9u, 9u);

    /* Pointers */
    BTEST_CHECK_EQ_PTR(ctx, &x, &x);
    BTEST_CHECK_NE_PTR(ctx, &x, &y);
    BTEST_CHECK_NULL(ctx, NULL);
    BTEST_CHECK_NOT_NULL(ctx, &x);
    BTEST_REQUIRE_EQ_PTR(ctx, &y, &y);
    BTEST_REQUIRE_NE_PTR(ctx, &x, &y);
    BTEST_REQUIRE_NULL(ctx, NULL);
    BTEST_REQUIRE_NOT_NULL(ctx, &y);

    /* Strings & Memory */
    BTEST_CHECK_EQ_STR(ctx, s1, s2);
    BTEST_CHECK_NE_STR(ctx, s1, "other");
    BTEST_REQUIRE_EQ_STR(ctx, "exact", "exact");
    BTEST_REQUIRE_NE_STR(ctx, "exact", "different");
    BTEST_CHECK_EQ_MEM(ctx, buf1, buf2, sizeof(buf1));
    BTEST_REQUIRE_EQ_MEM(ctx, buf1, buf2, sizeof(buf1));

    /* Verify nested scope usage triggers zero `-Wshadow` warnings */
    {
        int nested = 77;
        BTEST_CHECK(ctx, BTEST_CHECK_EQ_I64(ctx, nested, 77));
    }

    BTEST_CHECK_EQ_STR(ctx, btest_ctx_suite_name(ctx), "assertions");
    BTEST_CHECK_EQ_STR(ctx, btest_ctx_case_name(ctx), "typed_comparisons");
    BTEST_CHECK_EQ_U64(ctx, btest_ctx_checks_failed(ctx), 0u);
    BTEST_CHECK_GT_U64(ctx, btest_ctx_checks_run(ctx), 30u);
}

/* 2. Floating-Point Tolerance & IEEE-754 ULP Distance Suite */
static void test_float_tolerance(btest_ctx_t *ctx) {
    double one      = 1.0;
    double one_ulp1 = nextafter(1.0, 2.0);
    double one_ulp3 = nextafter(nextafter(one_ulp1, 2.0), 2.0);
    double pos_zero = +0.0;
    double neg_zero = -0.0;
    double min_sub  = nextafter(0.0, 1.0);
    double nmin_sub = nextafter(0.0, -1.0);
    double nan_val  = NAN;
    double inf_val  = INFINITY;

    BTEST_CHECK(ctx, btest_float_close_rel(100.0, 100.0005, 1e-5));
    BTEST_CHECK(ctx, !btest_float_close_rel(100.0, 100.5, 1e-5));
    BTEST_CHECK(ctx, btest_float_close_rel(pos_zero, neg_zero, 0.0));
    BTEST_CHECK(ctx, !btest_float_close_rel(0.0, 1e-12, 1e-6));
    BTEST_CHECK(ctx, !btest_float_close_rel(nan_val, 1.0, 1.0));
    BTEST_CHECK(ctx, !btest_float_close_rel(1.0, inf_val, 1.0));
    BTEST_CHECK(ctx, btest_float_close_rel(inf_val, inf_val, 0.0));

    BTEST_CHECK(ctx, btest_float_small(1e-13, 1e-12));
    BTEST_CHECK(ctx, !btest_float_small(1e-11, 1e-12));
    BTEST_CHECK(ctx, !btest_float_small(nan_val, 1.0));

    /* Exact IEEE-754 ULP distances across +0/-0 and subnormal sign boundary */
    BTEST_CHECK_EQ_U64(ctx, btest_float_ulp_dist(pos_zero, neg_zero), 0u);
    BTEST_CHECK_EQ_U64(ctx, btest_float_ulp_dist(0.0, min_sub), 1u);
    BTEST_CHECK_EQ_U64(ctx, btest_float_ulp_dist(0.0, nmin_sub), 1u);
    BTEST_CHECK_EQ_U64(ctx, btest_float_ulp_dist(nmin_sub, min_sub), 2u);
    BTEST_CHECK_EQ_U64(ctx, btest_float_ulp_dist(one, one_ulp1), 1u);
    BTEST_CHECK_EQ_U64(ctx, btest_float_ulp_dist(one, one_ulp3), 3u);
    BTEST_CHECK_EQ_U64(ctx, btest_float_ulp_dist(one, nan_val), UINT64_MAX);
    BTEST_CHECK_EQ_U64(ctx, btest_float_ulp_dist(DBL_MAX, inf_val), UINT64_MAX);

    BTEST_CHECK_CLOSE_F64(ctx, 3.14159265, 3.14159260, 1e-7);
    BTEST_REQUIRE_CLOSE_F64(ctx, -2.7182818, -2.7182819, 1e-6);
    BTEST_CHECK_SMALL_F64(ctx, 1e-15, 1e-12);
    BTEST_REQUIRE_SMALL_F64(ctx, -5e-13, 1e-12);
    BTEST_CHECK_ULP_F64(ctx, one, one_ulp3, 3u);
    BTEST_REQUIRE_ULP_F64(ctx, nmin_sub, min_sub, 2u);
}

/* 3. Structured String & Binary Diff Formatters Suite */
static void test_diffs(btest_ctx_t *ctx) {
    char buf[2048];
    char tiny[12];
    size_t queried_len = 0;
    size_t actual_len  = 0;
    const char *exp_s  = "header_ok\nvalue = 42\nfooter_ok";
    const char *act_s  = "header_ok\nvalue = 999\nfooter_ok";
    const uint8_t exp_b[12] = {
        0x48, 0x45, 0x41, 0x44, 0x00, 0x01, 0x02, 0x03,
        0xDE, 0xAD, 0xBE, 0xEF
    };
    const uint8_t act_b[14] = {
        0x48, 0x45, 0x58, 0x44, 0x00, 0x01, 0x02, 0x03,
        0xDE, 0xAD, 0xCA, 0xFE, 0x11, 0x22
    };

    /* Exact size query (`out_buf == NULL, buf_cap == 0`) */
    BTEST_REQUIRE_EQ_I64(ctx,
        btest_diff_strings(exp_s, act_s, NULL, 0, &queried_len), BTEST_OK);
    BTEST_CHECK_GT_U64(ctx, queried_len, 40u);

    /* Truncation check */
    BTEST_CHECK_EQ_I64(ctx,
        btest_diff_strings(exp_s, act_s, tiny, sizeof(tiny), NULL),
        BTEST_ERR_BUFFER_TOO_SMALL);
    BTEST_CHECK_EQ_U64(ctx, strlen(tiny), sizeof(tiny) - 1u);

    /* Full multi-line unified + caret diff */
    BTEST_REQUIRE_EQ_I64(ctx,
        btest_diff_strings(exp_s, act_s, buf, sizeof(buf), &actual_len), BTEST_OK);
    BTEST_CHECK_EQ_U64(ctx, actual_len, queried_len);
    BTEST_CHECK(ctx, strstr(buf, "--- expected") != NULL);
    BTEST_CHECK(ctx, strstr(buf, "+++ actual") != NULL);
    BTEST_CHECK(ctx, strstr(buf, "@@ line 2 @@") != NULL);
    BTEST_CHECK(ctx, strstr(buf, "-    2 | value = 42") != NULL);
    BTEST_CHECK(ctx, strstr(buf, "+    2 | value = 999") != NULL);
    BTEST_CHECK(ctx, strstr(buf, "^~~ (col 9)") != NULL);

    /* Equal strings produce empty diff */
    BTEST_REQUIRE_EQ_I64(ctx,
        btest_diff_strings("same", "same", buf, sizeof(buf), &actual_len), BTEST_OK);
    BTEST_CHECK_EQ_U64(ctx, actual_len, 0u);

    /* Side-by-side hex + ASCII + caret binary diff */
    BTEST_REQUIRE_EQ_I64(ctx,
        btest_diff_bytes(exp_b, sizeof(exp_b), act_b, sizeof(act_b),
                         buf, sizeof(buf), &actual_len),
        BTEST_OK);
    BTEST_CHECK_GT_U64(ctx, actual_len, 80u);
    BTEST_CHECK(ctx, strstr(buf, "first at offset 0x0002") != NULL);
    BTEST_CHECK(ctx, strstr(buf, "0x0000 |") != NULL);
    BTEST_CHECK(ctx, strstr(buf, "0x0008 |") != NULL);
    BTEST_CHECK(ctx, strstr(buf, "HEAD.... | HEXD....") != NULL);
    BTEST_CHECK(ctx, strstr(buf, "^^") != NULL);
}

/* 4. Wildcard / Exclude Filter (`btest_filter_match` = `Boost.Test --run_test`) */
static void test_wildcard_filters(btest_ctx_t *ctx) {
    BTEST_CHECK(ctx, btest_filter_match(NULL, "math/float_edge_1"));
    BTEST_CHECK(ctx, btest_filter_match("", "math/float_edge_1"));
    BTEST_CHECK(ctx, btest_filter_match("*", "math/float_edge_1"));

    /* Exact prompt example */
    BTEST_CHECK(ctx, btest_filter_match("math/*_edge*", "math/float_edge_1"));
    BTEST_CHECK(ctx, !btest_filter_match("math/*_edge*", "math/float_basic"));

    /* Single-char `?` wildcard */
    BTEST_CHECK(ctx, btest_filter_match("math/case_?", "math/case_1"));
    BTEST_CHECK(ctx, !btest_filter_match("math/case_?", "math/case_10"));

    /* Suite-name shorthand (`--run_test=math`) */
    BTEST_CHECK(ctx, btest_filter_match("math", "math/sin"));
    BTEST_CHECK(ctx, !btest_filter_match("math", "math_ext/sin"));

    /* Comma-separated includes + `-exclude` patterns */
    BTEST_CHECK(ctx, btest_filter_match("math/*, graph/*, -math/slow_*", "math/fast_1"));
    BTEST_CHECK(ctx, btest_filter_match("math/*, graph/*, -math/slow_*", "graph/bfs"));
    BTEST_CHECK(ctx, !btest_filter_match("math/*, graph/*, -math/slow_*", "math/slow_big"));
    BTEST_CHECK(ctx, !btest_filter_match("math/*, graph/*, -math/slow_*", "io/file"));

    /* Pure exclude list (`-flaky/<all>,-slow`) includes everything else */
    BTEST_CHECK(ctx, btest_filter_match("-flaky/*, -slow", "core/init"));
    BTEST_CHECK(ctx, !btest_filter_match("-flaky/*, -slow", "flaky/net"));
    BTEST_CHECK(ctx, !btest_filter_match("-flaky/*, -slow", "slow/heavy"));
}

/* 5. Parameterized / Data-Driven Cases */
typedef struct {
    int a;
    int b;
    int expected_gcd;
} gcd_sample_t;

static int compute_gcd(int a, int b) {
    if (a < 0) a = -a;
    if (b < 0) b = -b;
    while (b != 0) {
        int t = a % b;
        a = b;
        b = t;
    }
    return a;
}

static void data_case_gcd(btest_ctx_t *ctx, const void *raw_sample, size_t idx) {
    const gcd_sample_t *s = (const gcd_sample_t *)raw_sample;
    BTEST_REQUIRE_NOT_NULL(ctx, s);
    BTEST_CHECK_LT_U64(ctx, idx, 4u);
    BTEST_CHECK_EQ_I64(ctx, compute_gcd(s->a, s->b), s->expected_gcd);
}

/* 6. Inner Runner Verification: Failures, REQUIRE Isolation, Fixtures, Signal Recovery, Reporters & CLI */
static void test_inner_runner_isolation_and_reporters(btest_ctx_t *ctx) {
    track_alloc_ctx_t track = { 0, 0, 0 };
    btest_alloc_t talloc    = { track_alloc_fn, track_free_fn, &track };
    btest_runner_t inner;
    inner_probe_t probe     = { 0, 0, 0, 0 };
    size_t bad;
    char *hrf_buf   = NULL;
    char *xml_buf   = NULL;
    char *json_buf  = NULL;
    size_t hrf_len  = 0;
    size_t xml_len  = 0;
    size_t json_len = 0;

    BTEST_REQUIRE(ctx, btest_runner_init(&inner, &talloc));

    BTEST_REQUIRE(ctx, btest_add_case(&inner, "core", "pass_case", inner_case_pass));
    BTEST_REQUIRE(ctx, btest_add_case(&inner, "core", "nonfatal_case", inner_case_nonfatal_failures));
    BTEST_REQUIRE(ctx, btest_add_case_ex(&inner, "core", "require_abort", inner_case_require_aborts_only_self, &probe));
    BTEST_REQUIRE(ctx, btest_add_case_ex(&inner, "core", "after_require", inner_case_runs_after_require, &probe));
    BTEST_REQUIRE(ctx, btest_add_case_with_fixture(
        &inner, "fixture", "abort_with_cleanup",
        inner_fixture_setup, inner_fixture_body_abort, inner_fixture_teardown, &probe));

    /* Unexpected signal crash cases (runner must catch signal, record crash, and keep going!) */
    BTEST_REQUIRE(ctx, btest_add_case(&inner, "signals", "unexpected_abrt", inner_raise_sigabrt));
    BTEST_REQUIRE(ctx, btest_add_case(&inner, "signals", "unexpected_fpe", inner_raise_sigfpe));
    if (can_test_sigsegv()) {
        BTEST_REQUIRE(ctx, btest_add_case(&inner, "signals", "unexpected_segv", inner_raise_sigsegv));
    }

    /* Expected signal cases (pass when expected signal fires, fail when missing!) */
    BTEST_REQUIRE(ctx, btest_add_expected_signal_case(
        &inner, "signals", "expect_abrt_ok", inner_raise_sigabrt, SIGABRT));
    BTEST_REQUIRE(ctx, btest_add_expected_signal_case(
        &inner, "signals", "expect_ill_ok", inner_raise_sigill, SIGILL));
    if (can_test_sigsegv()) {
        BTEST_REQUIRE(ctx, btest_add_expected_signal_case(
            &inner, "signals", "expect_segv_ok", inner_raise_sigsegv, SIGSEGV));
    }
    BTEST_REQUIRE(ctx, btest_add_expected_signal_case(
        &inner, "signals", "expect_fpe_missing", inner_missing_signal, SIGFPE));

    /* Case that will be skipped by exclude filter */
    BTEST_REQUIRE(ctx, btest_add_case(&inner, "skip_me", "never_run", inner_case_pass));

    bad = btest_run(&inner, "-skip_me/*");
    {
        size_t expected_crashes = can_test_sigsegv() ? 3u : 2u;
        size_t expected_passed  = can_test_sigsegv() ? 5u : 4u;
        size_t expected_failed  = 4u; /* nonfatal_case, require_abort, abort_with_cleanup, expect_fpe_missing */

        BTEST_CHECK_EQ_U64(ctx, inner.summary.cases_skipped, 1u);
        BTEST_CHECK_EQ_U64(ctx, inner.summary.cases_passed, expected_passed);
        BTEST_CHECK_EQ_U64(ctx, inner.summary.cases_failed, expected_failed);
        BTEST_CHECK_EQ_U64(ctx, inner.summary.cases_crashed, expected_crashes);
        BTEST_CHECK_EQ_U64(ctx, bad, expected_failed + expected_crashes);
    }

    /* Verify REQUIRE unwound immediately AND fixture teardown still ran! */
    BTEST_CHECK_EQ_I64(ctx, probe.after_require_count, 0);
    BTEST_CHECK_EQ_I64(ctx, probe.body_count, 3);
    BTEST_CHECK_EQ_I64(ctx, probe.setup_count, 1);
    BTEST_CHECK_EQ_I64(ctx, probe.teardown_count, 1);

    /* Verify HRF, JUnit XML, and JSON reporters into caller buffers */
    BTEST_REQUIRE_EQ_I64(ctx, btest_report_hrf(&inner, NULL, NULL, 0, &hrf_len), BTEST_OK);
    hrf_buf = (char *)malloc(hrf_len + 1u);
    BTEST_REQUIRE_NOT_NULL(ctx, hrf_buf);
    BTEST_REQUIRE_EQ_I64(ctx, btest_report_hrf(&inner, NULL, hrf_buf, hrf_len + 1u, NULL), BTEST_OK);
    BTEST_CHECK(ctx, strstr(hrf_buf, "[PASS ] core/pass_case") != NULL);
    BTEST_CHECK(ctx, strstr(hrf_buf, "[FAIL ] core/nonfatal_case") != NULL);
    BTEST_CHECK(ctx, strstr(hrf_buf, "[CRASH] signals/unexpected_abrt") != NULL);
    BTEST_CHECK(ctx, strstr(hrf_buf, "SIGABRT") != NULL);

    BTEST_REQUIRE_EQ_I64(ctx, btest_report_junit_xml(&inner, NULL, NULL, 0, &xml_len), BTEST_OK);
    xml_buf = (char *)malloc(xml_len + 1u);
    BTEST_REQUIRE_NOT_NULL(ctx, xml_buf);
    BTEST_REQUIRE_EQ_I64(ctx, btest_report_junit_xml(&inner, NULL, xml_buf, xml_len + 1u, NULL), BTEST_OK);
    BTEST_CHECK(ctx, strstr(xml_buf, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>") != NULL);
    BTEST_CHECK(ctx, strstr(xml_buf, "<testsuite name=\"core\"") != NULL);
    BTEST_CHECK(ctx, strstr(xml_buf, "<error type=\"SIGABRT\"") != NULL);
    BTEST_CHECK(ctx, strstr(xml_buf, "<skipped/>") != NULL);

    BTEST_REQUIRE_EQ_I64(ctx, btest_report_json(&inner, NULL, NULL, 0, &json_len), BTEST_OK);
    json_buf = (char *)malloc(json_len + 1u);
    BTEST_REQUIRE_NOT_NULL(ctx, json_buf);
    BTEST_REQUIRE_EQ_I64(ctx, btest_report_json(&inner, NULL, json_buf, json_len + 1u, NULL), BTEST_OK);
    BTEST_CHECK(ctx, strstr(json_buf, "\"summary\": {") != NULL);
    BTEST_CHECK(ctx, strstr(json_buf, "\"status\": \"crashed\"") != NULL);
    BTEST_CHECK(ctx, strstr(json_buf, "\"status\": \"skipped\"") != NULL);

    free(hrf_buf);
    free(xml_buf);
    free(json_buf);

    /* Verify CLI runner (`--list_content`, `--run_test`, `--report_format=json`, `--seed`, error code) */
    {
        FILE *tmp = tmpfile();
        BTEST_REQUIRE_NOT_NULL(ctx, tmp);

        {
            const char *argv_list[] = { "prog", "--list_content", "--run_test=core/*" };
            int rc = btest_run_cli(&inner, 3, argv_list, tmp);
            BTEST_CHECK_EQ_I64(ctx, rc, 0);
        }
        {
            const char *argv_pass[] = {
                "prog", "--run_test=core/pass_case", "--report_format=json", "--seed=0x12345"
            };
            int rc = btest_run_cli(&inner, 4, argv_pass, tmp);
            BTEST_CHECK_EQ_I64(ctx, rc, 0);
            BTEST_CHECK_EQ_U64(ctx, inner.summary.cases_run, 1u);
            BTEST_CHECK_EQ_U64(ctx, inner.summary.cases_passed, 1u);
        }
        {
            const char *argv_fail[] = { "prog", "--run_test=core/nonfatal_case", "--report_format=junit" };
            int rc = btest_run_cli(&inner, 3, argv_fail, tmp);
            BTEST_CHECK_EQ_I64(ctx, rc, 1);
        }
        {
            const char *argv_bad[] = { "prog", "--report_format=yaml" };
            int rc = btest_run_cli(&inner, 2, argv_bad, tmp);
            BTEST_CHECK_EQ_I64(ctx, rc, 2);
        }

        fclose(tmp);
    }

    btest_runner_destroy(&inner);
    /* Custom tracking allocator MUST show zero leaked blocks and zero leaked bytes */
    BTEST_CHECK_EQ_U64(ctx, track.active_blocks, 0u);
    BTEST_CHECK_EQ_U64(ctx, track.active_bytes, 0u);
    BTEST_CHECK_GT_U64(ctx, track.total_allocs, 10u);
}

/* 7. Property / Fuzz Runner & Counterexample Shrinking Suite */
static bool prop_gcd_divides_both(btest_gen_t *gen, void *user_ctx) {
    int64_t a = btest_gen_i64_range(gen, -100000, 100000);
    int64_t b = btest_gen_i64_range(gen, -100000, 100000);
    uint64_t u = btest_gen_u64_range(gen, 10u, 50u);
    double  f = btest_gen_f64_range(gen, -10.0, 10.0);
    bool    flag = btest_gen_bool(gen);
    int g = compute_gcd((int)a, (int)b);
    (void)user_ctx;
    (void)flag;
    if (u < 10u || u > 50u) return false;
    if (!(f >= -10.0 && f <= 10.0)) return false;
    if (g == 0) return (a == 0 && b == 0);
    return (a % g == 0) && (b % g == 0);
}

/* Intentional failing integer property: fails iff `x >= 42 && y <= -7` -> minimal is `(42, -7)`! */
static bool prop_fail_threshold_pair(btest_gen_t *gen, void *user_ctx) {
    int64_t x = btest_gen_i64_range(gen, -500, 500);
    int64_t y = btest_gen_i64_range(gen, -500, 500);
    (void)user_ctx;
    return !(x >= 42 && y <= -7);
}

/* Intentional failing ASCII string property: fails iff string contains `'!'` -> minimal is `"!"`! */
static bool prop_fail_on_bang_char(btest_gen_t *gen, void *user_ctx) {
    char s[49];
    size_t n = btest_gen_ascii_str(gen, s, 48u);
    size_t i;
    (void)user_ctx;
    for (i = 0; i < n; ++i) {
        if (s[i] == '!') return false;
    }
    return true;
}

/* Intentional failing byte-slice property: fails iff len >= 3 and sum of bytes >= 300 */
static bool prop_fail_byte_slice(btest_gen_t *gen, void *user_ctx) {
    uint8_t buf[24];
    size_t n = btest_gen_bytes(gen, buf, sizeof(buf));
    uint64_t sum = 0;
    size_t i;
    (void)user_ctx;
    for (i = 0; i < n; ++i) sum += buf[i];
    return !(n >= 3u && sum >= 300u);
}

static void test_property_shrinking(btest_ctx_t *ctx) {
    track_alloc_ctx_t track = { 0, 0, 0 };
    btest_alloc_t talloc    = { track_alloc_fn, track_free_fn, &track };
    btest_prop_config_t cfg;
    btest_prop_result_t res;

    memset(&cfg, 0, sizeof(cfg));
    cfg.num_trials       = 250u;
    cfg.seed             = 0xC0FFEE123456789ULL;
    cfg.max_shrink_steps = 600u;
    cfg.alloc            = &talloc;

    /* 1. Passing property via macro */
    BTEST_CHECK_PROP(ctx, &cfg, prop_gcd_divides_both, NULL);

    /* 2. Shrinking 2D signed integer threshold `x >= 42 && y <= -7` -> exact `(i64=42, i64=-7)` */
    cfg.num_trials = 2000u;
    BTEST_REQUIRE_EQ_I64(ctx,
        btest_prop_run(&cfg, prop_fail_threshold_pair, NULL, &res), BTEST_OK);
    BTEST_REQUIRE(ctx, !res.passed);
    BTEST_CHECK_GT_U64(ctx, res.successful_shrinks, 0u);
    BTEST_CHECK_EQ_STR(ctx, res.shrunk_counterexample, "(i64=42, i64=-7)");

    /* 3. Shrinking ASCII string failure containing `'!'` -> exact minimal `(str[1]="!")` */
    cfg.num_trials = 2000u;
    BTEST_REQUIRE_EQ_I64(ctx,
        btest_prop_run(&cfg, prop_fail_on_bang_char, NULL, &res), BTEST_OK);
    BTEST_REQUIRE(ctx, !res.passed);
    BTEST_CHECK_EQ_STR(ctx, res.shrunk_counterexample, "(str[1]=\"!\")");

    /* 4. Shrinking byte slice `len >= 3 && sum >= 300` -> shrinks length down to 3 */
    cfg.num_trials = 2000u;
    BTEST_REQUIRE_EQ_I64(ctx,
        btest_prop_run(&cfg, prop_fail_byte_slice, NULL, &res), BTEST_OK);
    BTEST_REQUIRE(ctx, !res.passed);
    BTEST_CHECK(ctx, strncmp(res.shrunk_counterexample, "(bytes[3]=", 10u) == 0);

    /* Zero memory leaks in property shrinker */
    BTEST_CHECK_EQ_U64(ctx, track.active_blocks, 0u);
    BTEST_CHECK_EQ_U64(ctx, track.active_bytes, 0u);
}

/* 8. Monotonic Micro-Benchmark Harness Suite */
typedef struct {
    uint8_t  data[256];
    uint64_t acc;
} bench_workload_t;

static void bench_fnv1a_256(void *user_ctx) {
    bench_workload_t *w = (bench_workload_t *)user_ctx;
    uint64_t h = 1469598103934665603ULL;
    size_t i;
    for (i = 0; i < sizeof(w->data); ++i) {
        h ^= (uint64_t)w->data[i];
        h *= 1099511628211ULL;
    }
    w->acc ^= h;
    btest_do_not_optimize(&w->acc);
}

static void test_micro_benchmark(btest_ctx_t *ctx) {
    bench_workload_t wl;
    btest_bench_result_t res;
    char line[256];
    size_t len = 0;
    size_t i;

    for (i = 0; i < sizeof(wl.data); ++i) {
        wl.data[i] = (uint8_t)(i * 31u + 7u);
    }
    wl.acc = 0;

    BTEST_REQUIRE_EQ_I64(ctx,
        btest_bench_run(
            "fnv1a_256B",
            bench_fnv1a_256,
            &wl,
            1000000ULL, /* 1 ms warmup   */
            4000000ULL, /* 4 ms sampling */
            sizeof(wl.data),
            &res),
        BTEST_OK);

    BTEST_CHECK_EQ_STR(ctx, res.name, "fnv1a_256B");
    BTEST_CHECK_GT_U64(ctx, res.iterations, 0u);
    BTEST_CHECK_GE_U64(ctx, res.num_samples, 15u);
    BTEST_CHECK(ctx, res.min_ns > 0.0);
    BTEST_CHECK(ctx, res.min_ns <= res.median_ns);
    BTEST_CHECK(ctx, res.median_ns <= res.p95_ns);
    BTEST_CHECK(ctx, res.mean_ns >= res.min_ns);
    BTEST_CHECK(ctx, res.stddev_ns >= 0.0);
    BTEST_CHECK(ctx, res.ops_per_sec > 0.0);
    BTEST_CHECK(ctx, res.bytes_per_sec > res.ops_per_sec * 255.0);

    BTEST_REQUIRE_EQ_I64(ctx,
        btest_bench_format(&res, line, sizeof(line), &len), BTEST_OK);
    BTEST_CHECK_GT_U64(ctx, len, 30u);
    BTEST_CHECK(ctx, strstr(line, "fnv1a_256B") != NULL);
    BTEST_CHECK(ctx, strstr(line, "MB/s") != NULL);
}

/* 9. Optional Default Runner Convenience Check */
static void default_runner_smoke(btest_ctx_t *ctx) {
    BTEST_CHECK_EQ_I64(ctx, 6 * 7, 42);
}

static void test_optional_default_runner(btest_ctx_t *ctx) {
    btest_default_runner_reset();
    BTEST_REQUIRE(ctx, btest_add_case(NULL, "smoke", "answer", default_runner_smoke));
    BTEST_CHECK_EQ_U64(ctx, btest_run(NULL, NULL), 0u);
    BTEST_CHECK_EQ_U64(ctx, btest_default_runner()->summary.cases_passed, 1u);
    btest_default_runner_reset();
}

int main(int argc, char **argv) {
    track_alloc_ctx_t outer_track = { 0, 0, 0 };
    btest_alloc_t outer_alloc     = { track_alloc_fn, track_free_fn, &outer_track };
    btest_runner_t runner;
    static const gcd_sample_t gcd_samples[4] = {
        { 48,  18,  6 },
        { 101, 103, 1 },
        { -54, 24,  6 },
        { 0,   17, 17 }
    };
    int exit_code;

    if (!btest_runner_init(&runner, &outer_alloc)) {
        fprintf(stderr, "Failed to initialize outer btest_runner_t\n");
        return 1;
    }

    (void)btest_add_case(&runner, "assertions", "typed_comparisons", test_typed_assertions);
    (void)btest_add_case(&runner, "assertions", "float_tolerance_and_ulp", test_float_tolerance);
    (void)btest_add_case(&runner, "diffs", "string_and_binary_diffs", test_diffs);
    (void)btest_add_case(&runner, "filters", "boost_run_test_wildcards", test_wildcard_filters);
    (void)btest_add_data_case(
        &runner, "parameterized", "gcd_table",
        data_case_gcd, gcd_samples, sizeof(gcd_samples[0]), 4u);
    (void)btest_add_case(
        &runner, "isolation", "failures_signals_fixtures_reporters_cli",
        test_inner_runner_isolation_and_reporters);
    (void)btest_add_case(&runner, "property", "fuzz_and_shrinking", test_property_shrinking);
    (void)btest_add_case(&runner, "benchmark", "monotonic_nanosecond_harness", test_micro_benchmark);
    (void)btest_add_case(&runner, "runner", "optional_default_runner", test_optional_default_runner);

    exit_code = btest_run_cli(&runner, argc, (const char *const *)argv, stdout);
    btest_runner_destroy(&runner);

    if (outer_track.active_blocks != 0 || outer_track.active_bytes != 0) {
        fprintf(stderr, "LEAK DETECTED in outer runner: %zu blocks (%zu bytes)\n",
                outer_track.active_blocks, outer_track.active_bytes);
        return 1;
    }
    return exit_code;
}
