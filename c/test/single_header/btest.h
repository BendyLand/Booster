/*
 * single_header/btest.h - Single-Header Pure C11 Boost.Test Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -lm):
 *     In ONE .c file before including this header:
 *       #define BTEST_IMPLEMENTATION
 *       #include "btest.h"
 *     In all other files:
 *       #include "btest.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -lm):
 *       #define BTEST_HEADER_ONLY
 *       #include "btest.h"
 */
#ifdef BTEST_HEADER_ONLY
#  ifndef BTEST_STATIC
#    define BTEST_STATIC
#  endif
#  ifndef BTEST_IMPLEMENTATION
#    define BTEST_IMPLEMENTATION
#  endif
#endif

/*
 * btest.h - Pure C11 (+ POSIX execution_monitor) Port of Boost.Test
 *
 * Zero-dependency ISO C11 implementation (sharing only the common
 * `booster_alloc_t` callback struct signature):
 *   1. Explicit-Context Unit Test Runner & Suite Hierarchy (`btest_runner_t`),
 *      fixtures (`setup_fn`, `teardown_fn`), parameterized data-driven cases,
 *      Boost.Test `--run_test` wildcard/exclude filter, and CLI runner.
 *   2. Rich Value-Printing Assertions (`BTEST_CHECK*` / `BTEST_REQUIRE*`),
 *      IEEE-754 floating-point relative/small/ULP tolerance, and structured
 *      multi-line unified/caret string diffs & side-by-side hex binary diffs.
 *   3. Signal & Crash Isolation (`boost::execution_monitor` via `sigaltstack`,
 *      `sigaction`, and `sigsetjmp`/`siglongjmp`).
 *   4. Property / Fuzz Runner with recorded draw tape and automatic
 *      counterexample shrinking (`btest_prop_run`, `btest_gen_*`).
 *   5. Monotonic Nanosecond Micro-Benchmark Harness (`btest_bench_run`,
 *      `btest_do_not_optimize`).
 *   6. Structured Reporters: Human-Readable (`btest_report_hrf`),
 *      JUnit XML (`btest_report_junit_xml`), and JSON (`btest_report_json`).
 */

#ifndef BTEST_H_INCLUDED
#define BTEST_H_INCLUDED

#if !defined(_XOPEN_SOURCE) && !defined(_GNU_SOURCE) && !defined(_DEFAULT_SOURCE)
#  define _XOPEN_SOURCE 700
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BTEST_API
#  if defined(BTEST_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BTEST_API static __attribute__((unused))
#    else
#      define BTEST_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BTEST_SHARED_BUILD)
#      define BTEST_API __declspec(dllexport)
#    elif defined(BTEST_SHARED)
#      define BTEST_API __declspec(dllimport)
#    else
#      define BTEST_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BTEST_API __attribute__((visibility("default")))
#  else
#    define BTEST_API
#  endif
#endif

/* -------------------------------------------------------------------------
 * Shared Zero-Dependency Allocator Callback Struct (`booster_alloc_t`)
 * ------------------------------------------------------------------------- */
#ifndef BOOSTER_ALLOC_T_DEFINED
#define BOOSTER_ALLOC_T_DEFINED
typedef struct booster_alloc {
    void *(*alloc_fn)(size_t bytes, size_t align, void *ctx);
    void  (*free_fn)(void *ptr, size_t bytes, size_t align, void *ctx);
    void *ctx;
} booster_alloc_t;
#endif

typedef booster_alloc_t btest_alloc_t;

BTEST_API btest_alloc_t *btest_default_alloc(void);

/* -------------------------------------------------------------------------
 * Error Codes & Signal Naming
 * ------------------------------------------------------------------------- */
typedef enum btest_err {
    BTEST_OK = 0,
    BTEST_ERR_INVALID_ARG,
    BTEST_ERR_OOM,
    BTEST_ERR_BUFFER_TOO_SMALL,
    BTEST_ERR_CLI_PARSE,
    BTEST_ERR_IO
} btest_err_t;

BTEST_API const char *btest_err_str(btest_err_t err);
BTEST_API const char *btest_signal_name(int sig);

/* =========================================================================
 * 1. Explicit-Context Unit Test Runner & Suite Hierarchy (`btest_runner_t`)
 * ========================================================================= */
typedef struct btest_ctx    btest_ctx_t;
typedef struct btest_runner btest_runner_t;

typedef void (*btest_case_fn)(btest_ctx_t *ctx);
typedef bool (*btest_fixture_setup_fn)(btest_ctx_t *ctx, void **out_fixture);
typedef void (*btest_fixture_teardown_fn)(btest_ctx_t *ctx, void *fixture);
typedef void (*btest_data_case_fn)(btest_ctx_t *ctx, const void *sample, size_t sample_index);

typedef enum btest_case_status {
    BTEST_CASE_NOT_RUN = 0,
    BTEST_CASE_PASSED  = 1,
    BTEST_CASE_FAILED  = 2,
    BTEST_CASE_CRASHED = 3,
    BTEST_CASE_SKIPPED = 4
} btest_case_status_t;

typedef enum btest_report_format {
    BTEST_REPORT_HRF   = 0,
    BTEST_REPORT_JUNIT = 1,
    BTEST_REPORT_JSON  = 2
} btest_report_format_t;

typedef struct btest_failure {
    char *file;
    int   line;
    bool  is_fatal;
    int   signal_num;
    char *expr;
    char *detail;
} btest_failure_t;

typedef struct btest_case {
    char                     *suite_name;
    char                     *case_name;
    char                     *full_name;
    btest_case_fn             case_fn;
    btest_fixture_setup_fn    setup_fn;
    btest_fixture_teardown_fn teardown_fn;
    btest_data_case_fn        data_fn;
    void                     *sample_copy;
    size_t                    sample_size;
    size_t                    sample_index;
    void                     *user_data;
    int                       expected_signal;

    /* Per-run results (populated by `btest_run` / `btest_run_cli`) */
    btest_case_status_t       status;
    uint64_t                  duration_ns;
    uint64_t                  checks_run;
    uint64_t                  checks_passed;
    uint64_t                  checks_failed;
    int                       caught_signal;
    btest_failure_t          *failures;
    size_t                    num_failures;
    size_t                    cap_failures;
} btest_case_t;

typedef struct btest_summary {
    size_t   total_registered;
    size_t   cases_run;
    size_t   cases_passed;
    size_t   cases_failed;
    size_t   cases_crashed;
    size_t   cases_skipped;
    uint64_t total_checks;
    uint64_t passed_checks;
    uint64_t failed_checks;
    uint64_t total_duration_ns;
} btest_summary_t;

struct btest_runner {
    btest_alloc_t  *alloc;
    btest_case_t   *cases;
    size_t          num_cases;
    size_t          cap_cases;
    bool            catch_signals;
    uint64_t        random_seed;
    btest_summary_t summary;
};

struct btest_ctx {
    btest_runner_t *runner;
    btest_case_t   *current_case;
    void           *fixture;
    void           *user_data;
    void           *jmp_frame;
};

BTEST_API bool btest_runner_init(btest_runner_t *runner, btest_alloc_t *alloc);
BTEST_API void btest_runner_destroy(btest_runner_t *runner);
BTEST_API void btest_runner_set_catch_signals(btest_runner_t *runner, bool enable);
BTEST_API void btest_runner_set_seed(btest_runner_t *runner, uint64_t seed);

/* Optional convenient default runner (`runner == NULL` in `btest_add_*` / `btest_run*` uses it) */
BTEST_API btest_runner_t *btest_default_runner(void);
BTEST_API void            btest_default_runner_reset(void);

/* Context accessors */
BTEST_API void       *btest_ctx_fixture(const btest_ctx_t *ctx);
BTEST_API void       *btest_ctx_user_data(const btest_ctx_t *ctx);
BTEST_API const char *btest_ctx_suite_name(const btest_ctx_t *ctx);
BTEST_API const char *btest_ctx_case_name(const btest_ctx_t *ctx);
BTEST_API uint64_t    btest_ctx_checks_run(const btest_ctx_t *ctx);
BTEST_API uint64_t    btest_ctx_checks_failed(const btest_ctx_t *ctx);
BTEST_API uint64_t    btest_ctx_seed(const btest_ctx_t *ctx);

/* Suite / case / fixture / parameterized / expected-signal registration */
BTEST_API bool btest_add_case(
    btest_runner_t *runner,
    const char     *suite,
    const char     *name,
    btest_case_fn   fn);

BTEST_API bool btest_add_case_ex(
    btest_runner_t *runner,
    const char     *suite,
    const char     *name,
    btest_case_fn   fn,
    void           *user_data);

BTEST_API bool btest_add_case_with_fixture(
    btest_runner_t           *runner,
    const char               *suite,
    const char               *name,
    btest_fixture_setup_fn    setup_fn,
    btest_case_fn             fn,
    btest_fixture_teardown_fn teardown_fn,
    void                     *user_data);

BTEST_API bool btest_add_data_case(
    btest_runner_t    *runner,
    const char        *suite,
    const char        *name_prefix,
    btest_data_case_fn fn,
    const void        *samples,
    size_t             sample_stride,
    size_t             num_samples);

BTEST_API bool btest_add_expected_signal_case(
    btest_runner_t *runner,
    const char     *suite,
    const char     *name,
    btest_case_fn   fn,
    int             expected_signal);

/*
 * Glob / wildcard test filter matching (mirrors `Boost.Test --run_test`):
 *   - Supports `*` (0 or more chars), `?` (single char), suite prefix match,
 *     comma-separated tokens, and `-exclude` (or `!exclude`) patterns.
 */
BTEST_API bool btest_filter_match(const char *filter_spec, const char *full_case_name);

/*
 * Executes matching cases (`filter_spec == NULL` or `""` runs all).
 * Returns total number of failed + crashed cases (`0` means all passed).
 */
BTEST_API size_t btest_run(btest_runner_t *runner, const char *filter_spec);

/*
 * CLI runner supporting:
 *   --run_test=<filter>
 *   --list_content
 *   --report_format=hrf|junit|json
 *   --no_catch_signals
 *   --seed=<u64>
 * Returns 0 on success, 1 if any test failed/crashed, 2 on invalid CLI arguments.
 */
BTEST_API int btest_run_cli(
    btest_runner_t    *runner,
    int                argc,
    const char *const *argv,
    FILE              *out_stream);

/* =========================================================================
 * 2. Rich Assertions, Floating-Point Tolerance & Structured Diffs
 * ========================================================================= */
typedef enum btest_cmp_op {
    BTEST_CMP_EQ = 0,
    BTEST_CMP_NE = 1,
    BTEST_CMP_LT = 2,
    BTEST_CMP_LE = 3,
    BTEST_CMP_GT = 4,
    BTEST_CMP_GE = 5
} btest_cmp_op_t;

/* Floating-point tolerance primitives */
BTEST_API bool     btest_float_close_rel(double a, double b, double rel_tol);
BTEST_API bool     btest_float_small(double val, double abs_tol);
BTEST_API uint64_t btest_float_ulp_dist(double a, double b);

/*
 * Structured multi-line unified/caret string diff & side-by-side hex binary diff.
 * Pass `out_buf == NULL` and `buf_cap == 0` with non-NULL `out_len` to query exact size.
 */
BTEST_API btest_err_t btest_diff_strings(
    const char *expected,
    const char *actual,
    char       *out_buf,
    size_t      buf_cap,
    size_t     *out_len);

BTEST_API btest_err_t btest_diff_bytes(
    const void *expected,
    size_t      expected_len,
    const void *actual,
    size_t      actual_len,
    char       *out_buf,
    size_t      buf_cap,
    size_t     *out_len);

/* Assertion backing functions (called by `BTEST_CHECK*` / `BTEST_REQUIRE*` macros) */
BTEST_API bool btest_assert_bool(
    btest_ctx_t *ctx,
    bool         cond,
    const char  *expr_str,
    const char  *opt_msg,
    const char  *file,
    int          line,
    bool         is_fatal);

BTEST_API bool btest_assert_cmp_i64(
    btest_ctx_t   *ctx,
    btest_cmp_op_t op,
    int64_t        lhs,
    int64_t        rhs,
    const char    *lhs_expr,
    const char    *rhs_expr,
    const char    *file,
    int            line,
    bool           is_fatal);

BTEST_API bool btest_assert_cmp_u64(
    btest_ctx_t   *ctx,
    btest_cmp_op_t op,
    uint64_t       lhs,
    uint64_t       rhs,
    const char    *lhs_expr,
    const char    *rhs_expr,
    const char    *file,
    int            line,
    bool           is_fatal);

BTEST_API bool btest_assert_cmp_ptr(
    btest_ctx_t   *ctx,
    btest_cmp_op_t op,
    uintptr_t      lhs_addr,
    uintptr_t      rhs_addr,
    const char    *lhs_expr,
    const char    *rhs_expr,
    const char    *file,
    int            line,
    bool           is_fatal);

BTEST_API bool btest_assert_eq_str(
    btest_ctx_t *ctx,
    bool         expect_equal,
    const char  *actual,
    const char  *expected,
    const char  *actual_expr,
    const char  *expected_expr,
    const char  *file,
    int          line,
    bool         is_fatal);

BTEST_API bool btest_assert_eq_mem(
    btest_ctx_t *ctx,
    const void  *actual,
    const void  *expected,
    size_t       len,
    const char  *actual_expr,
    const char  *expected_expr,
    const char  *file,
    int          line,
    bool         is_fatal);

BTEST_API bool btest_assert_close_f64(
    btest_ctx_t *ctx,
    double       lhs,
    double       rhs,
    double       rel_tol,
    const char  *lhs_expr,
    const char  *rhs_expr,
    const char  *file,
    int          line,
    bool         is_fatal);

BTEST_API bool btest_assert_small_f64(
    btest_ctx_t *ctx,
    double       val,
    double       abs_tol,
    const char  *val_expr,
    const char  *file,
    int          line,
    bool         is_fatal);

BTEST_API bool btest_assert_ulp_f64(
    btest_ctx_t *ctx,
    double       lhs,
    double       rhs,
    uint64_t     max_ulps,
    const char  *lhs_expr,
    const char  *rhs_expr,
    const char  *file,
    int          line,
    bool         is_fatal);

/*
 * Public Assertion Macros (zero macro-local variables -> zero `-Wshadow` risk
 * even when nested or placed consecutively in any scope).
 */
#define BTEST_CHECK(ctx, expr) \
    btest_assert_bool((ctx), (expr) ? true : false, #expr, NULL, __FILE__, __LINE__, false)

#define BTEST_REQUIRE(ctx, expr) \
    btest_assert_bool((ctx), (expr) ? true : false, #expr, NULL, __FILE__, __LINE__, true)

#define BTEST_CHECK_MSG(ctx, expr, msg) \
    btest_assert_bool((ctx), (expr) ? true : false, #expr, (msg), __FILE__, __LINE__, false)

#define BTEST_REQUIRE_MSG(ctx, expr, msg) \
    btest_assert_bool((ctx), (expr) ? true : false, #expr, (msg), __FILE__, __LINE__, true)

#define BTEST_ERROR(ctx, msg) \
    btest_assert_bool((ctx), false, "BTEST_ERROR", (msg), __FILE__, __LINE__, false)

#define BTEST_FAIL(ctx, msg) \
    btest_assert_bool((ctx), false, "BTEST_FAIL", (msg), __FILE__, __LINE__, true)

/* Signed 64-bit comparisons */
#define BTEST_CHECK_EQ_I64(ctx, a, b) \
    btest_assert_cmp_i64((ctx), BTEST_CMP_EQ, (int64_t)(a), (int64_t)(b), #a, #b, __FILE__, __LINE__, false)
#define BTEST_CHECK_NE_I64(ctx, a, b) \
    btest_assert_cmp_i64((ctx), BTEST_CMP_NE, (int64_t)(a), (int64_t)(b), #a, #b, __FILE__, __LINE__, false)
#define BTEST_CHECK_LT_I64(ctx, a, b) \
    btest_assert_cmp_i64((ctx), BTEST_CMP_LT, (int64_t)(a), (int64_t)(b), #a, #b, __FILE__, __LINE__, false)
#define BTEST_CHECK_LE_I64(ctx, a, b) \
    btest_assert_cmp_i64((ctx), BTEST_CMP_LE, (int64_t)(a), (int64_t)(b), #a, #b, __FILE__, __LINE__, false)
#define BTEST_CHECK_GT_I64(ctx, a, b) \
    btest_assert_cmp_i64((ctx), BTEST_CMP_GT, (int64_t)(a), (int64_t)(b), #a, #b, __FILE__, __LINE__, false)
#define BTEST_CHECK_GE_I64(ctx, a, b) \
    btest_assert_cmp_i64((ctx), BTEST_CMP_GE, (int64_t)(a), (int64_t)(b), #a, #b, __FILE__, __LINE__, false)

#define BTEST_REQUIRE_EQ_I64(ctx, a, b) \
    btest_assert_cmp_i64((ctx), BTEST_CMP_EQ, (int64_t)(a), (int64_t)(b), #a, #b, __FILE__, __LINE__, true)
#define BTEST_REQUIRE_NE_I64(ctx, a, b) \
    btest_assert_cmp_i64((ctx), BTEST_CMP_NE, (int64_t)(a), (int64_t)(b), #a, #b, __FILE__, __LINE__, true)
#define BTEST_REQUIRE_LT_I64(ctx, a, b) \
    btest_assert_cmp_i64((ctx), BTEST_CMP_LT, (int64_t)(a), (int64_t)(b), #a, #b, __FILE__, __LINE__, true)
#define BTEST_REQUIRE_LE_I64(ctx, a, b) \
    btest_assert_cmp_i64((ctx), BTEST_CMP_LE, (int64_t)(a), (int64_t)(b), #a, #b, __FILE__, __LINE__, true)
#define BTEST_REQUIRE_GT_I64(ctx, a, b) \
    btest_assert_cmp_i64((ctx), BTEST_CMP_GT, (int64_t)(a), (int64_t)(b), #a, #b, __FILE__, __LINE__, true)
#define BTEST_REQUIRE_GE_I64(ctx, a, b) \
    btest_assert_cmp_i64((ctx), BTEST_CMP_GE, (int64_t)(a), (int64_t)(b), #a, #b, __FILE__, __LINE__, true)

/* Unsigned 64-bit comparisons */
#define BTEST_CHECK_EQ_U64(ctx, a, b) \
    btest_assert_cmp_u64((ctx), BTEST_CMP_EQ, (uint64_t)(a), (uint64_t)(b), #a, #b, __FILE__, __LINE__, false)
#define BTEST_CHECK_NE_U64(ctx, a, b) \
    btest_assert_cmp_u64((ctx), BTEST_CMP_NE, (uint64_t)(a), (uint64_t)(b), #a, #b, __FILE__, __LINE__, false)
#define BTEST_CHECK_LT_U64(ctx, a, b) \
    btest_assert_cmp_u64((ctx), BTEST_CMP_LT, (uint64_t)(a), (uint64_t)(b), #a, #b, __FILE__, __LINE__, false)
#define BTEST_CHECK_LE_U64(ctx, a, b) \
    btest_assert_cmp_u64((ctx), BTEST_CMP_LE, (uint64_t)(a), (uint64_t)(b), #a, #b, __FILE__, __LINE__, false)
#define BTEST_CHECK_GT_U64(ctx, a, b) \
    btest_assert_cmp_u64((ctx), BTEST_CMP_GT, (uint64_t)(a), (uint64_t)(b), #a, #b, __FILE__, __LINE__, false)
#define BTEST_CHECK_GE_U64(ctx, a, b) \
    btest_assert_cmp_u64((ctx), BTEST_CMP_GE, (uint64_t)(a), (uint64_t)(b), #a, #b, __FILE__, __LINE__, false)

#define BTEST_REQUIRE_EQ_U64(ctx, a, b) \
    btest_assert_cmp_u64((ctx), BTEST_CMP_EQ, (uint64_t)(a), (uint64_t)(b), #a, #b, __FILE__, __LINE__, true)
#define BTEST_REQUIRE_NE_U64(ctx, a, b) \
    btest_assert_cmp_u64((ctx), BTEST_CMP_NE, (uint64_t)(a), (uint64_t)(b), #a, #b, __FILE__, __LINE__, true)
#define BTEST_REQUIRE_LT_U64(ctx, a, b) \
    btest_assert_cmp_u64((ctx), BTEST_CMP_LT, (uint64_t)(a), (uint64_t)(b), #a, #b, __FILE__, __LINE__, true)
#define BTEST_REQUIRE_LE_U64(ctx, a, b) \
    btest_assert_cmp_u64((ctx), BTEST_CMP_LE, (uint64_t)(a), (uint64_t)(b), #a, #b, __FILE__, __LINE__, true)
#define BTEST_REQUIRE_GT_U64(ctx, a, b) \
    btest_assert_cmp_u64((ctx), BTEST_CMP_GT, (uint64_t)(a), (uint64_t)(b), #a, #b, __FILE__, __LINE__, true)
#define BTEST_REQUIRE_GE_U64(ctx, a, b) \
    btest_assert_cmp_u64((ctx), BTEST_CMP_GE, (uint64_t)(a), (uint64_t)(b), #a, #b, __FILE__, __LINE__, true)

/* Pointer comparisons (for data pointers; avoids function-pointer casts under `-Wpedantic`) */
#define BTEST_CHECK_EQ_PTR(ctx, a, b) \
    btest_assert_cmp_ptr((ctx), BTEST_CMP_EQ, (uintptr_t)(const void *)(a), (uintptr_t)(const void *)(b), #a, #b, __FILE__, __LINE__, false)
#define BTEST_CHECK_NE_PTR(ctx, a, b) \
    btest_assert_cmp_ptr((ctx), BTEST_CMP_NE, (uintptr_t)(const void *)(a), (uintptr_t)(const void *)(b), #a, #b, __FILE__, __LINE__, false)
#define BTEST_CHECK_NULL(ctx, p) \
    btest_assert_cmp_ptr((ctx), BTEST_CMP_EQ, (uintptr_t)(const void *)(p), (uintptr_t)0u, #p, "NULL", __FILE__, __LINE__, false)
#define BTEST_CHECK_NOT_NULL(ctx, p) \
    btest_assert_cmp_ptr((ctx), BTEST_CMP_NE, (uintptr_t)(const void *)(p), (uintptr_t)0u, #p, "NULL", __FILE__, __LINE__, false)

#define BTEST_REQUIRE_EQ_PTR(ctx, a, b) \
    btest_assert_cmp_ptr((ctx), BTEST_CMP_EQ, (uintptr_t)(const void *)(a), (uintptr_t)(const void *)(b), #a, #b, __FILE__, __LINE__, true)
#define BTEST_REQUIRE_NE_PTR(ctx, a, b) \
    btest_assert_cmp_ptr((ctx), BTEST_CMP_NE, (uintptr_t)(const void *)(a), (uintptr_t)(const void *)(b), #a, #b, __FILE__, __LINE__, true)
#define BTEST_REQUIRE_NULL(ctx, p) \
    btest_assert_cmp_ptr((ctx), BTEST_CMP_EQ, (uintptr_t)(const void *)(p), (uintptr_t)0u, #p, "NULL", __FILE__, __LINE__, true)
#define BTEST_REQUIRE_NOT_NULL(ctx, p) \
    btest_assert_cmp_ptr((ctx), BTEST_CMP_NE, (uintptr_t)(const void *)(p), (uintptr_t)0u, #p, "NULL", __FILE__, __LINE__, true)

/* String & binary memory comparisons (emit unified/caret diff or hex diff on failure) */
#define BTEST_CHECK_EQ_STR(ctx, actual, expected) \
    btest_assert_eq_str((ctx), true, (actual), (expected), #actual, #expected, __FILE__, __LINE__, false)
#define BTEST_CHECK_NE_STR(ctx, actual, expected) \
    btest_assert_eq_str((ctx), false, (actual), (expected), #actual, #expected, __FILE__, __LINE__, false)
#define BTEST_REQUIRE_EQ_STR(ctx, actual, expected) \
    btest_assert_eq_str((ctx), true, (actual), (expected), #actual, #expected, __FILE__, __LINE__, true)
#define BTEST_REQUIRE_NE_STR(ctx, actual, expected) \
    btest_assert_eq_str((ctx), false, (actual), (expected), #actual, #expected, __FILE__, __LINE__, true)

#define BTEST_CHECK_EQ_MEM(ctx, actual, expected, len) \
    btest_assert_eq_mem((ctx), (actual), (expected), (size_t)(len), #actual, #expected, __FILE__, __LINE__, false)
#define BTEST_REQUIRE_EQ_MEM(ctx, actual, expected, len) \
    btest_assert_eq_mem((ctx), (actual), (expected), (size_t)(len), #actual, #expected, __FILE__, __LINE__, true)

/* Floating-point tolerance assertions */
#define BTEST_CHECK_CLOSE_F64(ctx, a, b, rel_tol) \
    btest_assert_close_f64((ctx), (double)(a), (double)(b), (double)(rel_tol), #a, #b, __FILE__, __LINE__, false)
#define BTEST_REQUIRE_CLOSE_F64(ctx, a, b, rel_tol) \
    btest_assert_close_f64((ctx), (double)(a), (double)(b), (double)(rel_tol), #a, #b, __FILE__, __LINE__, true)

#define BTEST_CHECK_SMALL_F64(ctx, val, abs_tol) \
    btest_assert_small_f64((ctx), (double)(val), (double)(abs_tol), #val, __FILE__, __LINE__, false)
#define BTEST_REQUIRE_SMALL_F64(ctx, val, abs_tol) \
    btest_assert_small_f64((ctx), (double)(val), (double)(abs_tol), #val, __FILE__, __LINE__, true)

#define BTEST_CHECK_ULP_F64(ctx, a, b, max_ulps) \
    btest_assert_ulp_f64((ctx), (double)(a), (double)(b), (uint64_t)(max_ulps), #a, #b, __FILE__, __LINE__, false)
#define BTEST_REQUIRE_ULP_F64(ctx, a, b, max_ulps) \
    btest_assert_ulp_f64((ctx), (double)(a), (double)(b), (uint64_t)(max_ulps), #a, #b, __FILE__, __LINE__, true)

/* =========================================================================
 * 3. Property / Fuzz Runner with Automatic Counterexample Shrinking
 * ========================================================================= */
typedef struct btest_gen btest_gen_t;

typedef struct btest_prop_config {
    uint32_t       num_trials;       /* 0 => default 100                     */
    uint64_t       seed;             /* 0 => deterministic default seed      */
    uint32_t       max_shrink_steps; /* 0 => default 500                     */
    btest_alloc_t *alloc;            /* NULL => `btest_default_alloc()`      */
} btest_prop_config_t;

typedef struct btest_prop_result {
    bool     passed;
    uint32_t trials_run;
    uint32_t failed_trial;
    uint32_t shrink_steps_used;
    uint32_t successful_shrinks;
    uint64_t failing_seed;
    char     original_counterexample[256];
    char     shrunk_counterexample[256];
} btest_prop_result_t;

typedef bool (*btest_prop_fn)(btest_gen_t *gen, void *user_ctx);

BTEST_API int64_t  btest_gen_i64_range(btest_gen_t *gen, int64_t lo, int64_t hi);
BTEST_API uint64_t btest_gen_u64_range(btest_gen_t *gen, uint64_t lo, uint64_t hi);
BTEST_API double   btest_gen_f64_range(btest_gen_t *gen, double lo, double hi);
BTEST_API bool     btest_gen_bool(btest_gen_t *gen);
BTEST_API size_t   btest_gen_bytes(btest_gen_t *gen, uint8_t *out_buf, size_t max_len);
/* `out_buf` must have space for at least `max_len + 1` bytes (NUL-terminated) */
BTEST_API size_t   btest_gen_ascii_str(btest_gen_t *gen, char *out_buf, size_t max_len);

BTEST_API btest_err_t btest_prop_run(
    const btest_prop_config_t *cfg,
    btest_prop_fn              prop_fn,
    void                      *user_ctx,
    btest_prop_result_t       *out_result);

BTEST_API bool btest_assert_prop(
    btest_ctx_t               *ctx,
    const btest_prop_config_t *cfg,
    btest_prop_fn              prop_fn,
    void                      *user_ctx,
    const char                *prop_expr,
    const char                *file,
    int                        line,
    bool                       is_fatal);

#define BTEST_CHECK_PROP(ctx, cfg_ptr, prop_fn, user_ctx) \
    btest_assert_prop((ctx), (cfg_ptr), (prop_fn), (user_ctx), #prop_fn, __FILE__, __LINE__, false)

#define BTEST_REQUIRE_PROP(ctx, cfg_ptr, prop_fn, user_ctx) \
    btest_assert_prop((ctx), (cfg_ptr), (prop_fn), (user_ctx), #prop_fn, __FILE__, __LINE__, true)

/* =========================================================================
 * 4. Monotonic Nanosecond Micro-Benchmark Harness
 * ========================================================================= */
typedef void (*btest_bench_fn)(void *user_ctx);

typedef struct btest_bench_result {
    const char *name;
    uint64_t    iterations;
    uint64_t    batch_size;
    uint32_t    num_samples;
    double      min_ns;
    double      median_ns;
    double      mean_ns;
    double      p95_ns;
    double      stddev_ns;
    double      ops_per_sec;
    double      bytes_per_sec;
} btest_bench_result_t;

static inline void btest_do_not_optimize(const void *btest_ptr) {
#if defined(__GNUC__) || defined(__clang__)
    __asm__ volatile("" : : "r,m"(btest_ptr) : "memory");
#else
    volatile const void *btest_sink = btest_ptr;
    (void)btest_sink;
#endif
}

BTEST_API uint64_t btest_clock_monotonic_ns(void);

BTEST_API btest_err_t btest_bench_run(
    const char           *name,
    btest_bench_fn        bench_fn,
    void                 *user_ctx,
    uint64_t              warmup_ns,
    uint64_t              target_time_ns,
    size_t                bytes_per_iter,
    btest_bench_result_t *out_res);

BTEST_API btest_err_t btest_bench_format(
    const btest_bench_result_t *res,
    char                       *out_buf,
    size_t                      buf_cap,
    size_t                     *out_len);

/* =========================================================================
 * 5. Structured Reporters (Human-Readable, JUnit XML, JSON)
 *    Write to `opt_stream` (if non-NULL), `opt_buf` (if non-NULL), and/or
 *    store total formatted byte length (excluding NUL) in `opt_out_len`.
 * ========================================================================= */
BTEST_API btest_err_t btest_report_hrf(
    const btest_runner_t *runner,
    FILE                 *opt_stream,
    char                 *opt_buf,
    size_t                buf_cap,
    size_t               *opt_out_len);

BTEST_API btest_err_t btest_report_junit_xml(
    const btest_runner_t *runner,
    FILE                 *opt_stream,
    char                 *opt_buf,
    size_t                buf_cap,
    size_t               *opt_out_len);

BTEST_API btest_err_t btest_report_json(
    const btest_runner_t *runner,
    FILE                 *opt_stream,
    char                 *opt_buf,
    size_t                buf_cap,
    size_t               *opt_out_len);

#ifdef __cplusplus
}
#endif

#endif /* BTEST_H_INCLUDED */

#ifdef BTEST_IMPLEMENTATION
#ifndef BTEST_IMPLEMENTATION_INCLUDED
#define BTEST_IMPLEMENTATION_INCLUDED

#define BTEST_AMALGAMATED 1

/* --- Begin btest_internal.h --- */
/*
 * btest_internal.h - Internal memory, buffer-builder, and jump helpers for `btest`
 */

#ifndef BTEST_INTERNAL_H_INCLUDED
#define BTEST_INTERNAL_H_INCLUDED

#if !defined(_XOPEN_SOURCE) && !defined(_GNU_SOURCE) && !defined(_DEFAULT_SOURCE)
#  define _XOPEN_SOURCE 700
#endif


#include <ctype.h>
#include <float.h>
#include <inttypes.h>
#include <math.h>
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef BTEST_INTERNAL
#  if defined(BTEST_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BTEST_INTERNAL static __attribute__((unused))
#    else
#      define BTEST_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BTEST_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BTEST_INTERNAL
#  endif
#endif

#define BTEST_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)
#define BTEST_DEFAULT_SEED  0x9E3779B97F4A7C15ULL

/* Detect whether POSIX `sigaction` + `sigaltstack` + `sigsetjmp` are visible */
#if defined(SA_ONSTACK) && defined(SA_NODEFER)
#  define BTEST_HAVE_POSIX_SIGACTION 1
#else
#  define BTEST_HAVE_POSIX_SIGACTION 0
#endif

typedef struct btest_jmp_frame {
#if BTEST_HAVE_POSIX_SIGACTION
    sigjmp_buf env;
#else
    jmp_buf    env;
#endif
} btest_jmp_frame_t;

static inline btest_alloc_t *btest_resolve_alloc(btest_alloc_t *a) {
    return a ? a : btest_default_alloc();
}

static inline void *btest_alloc_mem(btest_alloc_t *a, size_t bytes) {
    btest_alloc_t *ra = btest_resolve_alloc(a);
    if (bytes == 0) bytes = 1u;
    return ra->alloc_fn(bytes, BTEST_DEFAULT_ALIGN, ra->ctx);
}

static inline void btest_free_mem(btest_alloc_t *a, void *ptr, size_t bytes) {
    btest_alloc_t *ra;
    if (!ptr) return;
    ra = btest_resolve_alloc(a);
    if (bytes == 0) bytes = 1u;
    ra->free_fn(ptr, bytes, BTEST_DEFAULT_ALIGN, ra->ctx);
}

static inline char *btest_strdup_alloc(btest_alloc_t *a, const char *s) {
    size_t n;
    char *copy;
    if (!s) return NULL;
    n = strlen(s);
    copy = (char *)btest_alloc_mem(a, n + 1u);
    if (!copy) return NULL;
    memcpy(copy, s, n + 1u);
    return copy;
}

static inline void btest_strfree_alloc(btest_alloc_t *a, char *s) {
    if (!s) return;
    btest_free_mem(a, s, strlen(s) + 1u);
}

/* -------------------------------------------------------------------------
 * Dynamic String Builder (`btest_sbuf_t`) backed by `btest_alloc_t`
 * ------------------------------------------------------------------------- */
typedef struct btest_sbuf {
    btest_alloc_t *alloc;
    char          *data;
    size_t         len;
    size_t         cap;
    bool           oom;
} btest_sbuf_t;

static inline void btest_sbuf_init(btest_sbuf_t *sb, btest_alloc_t *a) {
    sb->alloc = btest_resolve_alloc(a);
    sb->data  = NULL;
    sb->len   = 0;
    sb->cap   = 0;
    sb->oom   = false;
}

static inline void btest_sbuf_destroy(btest_sbuf_t *sb) {
    if (sb->data) {
        btest_free_mem(sb->alloc, sb->data, sb->cap);
    }
    sb->data = NULL;
    sb->len  = 0;
    sb->cap  = 0;
}

static inline bool btest_sbuf_reserve(btest_sbuf_t *sb, size_t needed) {
    size_t ncap;
    char *nd;
    if (sb->oom) return false;
    if (needed <= sb->cap) return true;
    ncap = (sb->cap == 0) ? 128u : sb->cap;
    while (ncap < needed) {
        if (ncap > (SIZE_MAX / 2u)) {
            ncap = needed;
            break;
        }
        ncap *= 2u;
    }
    nd = (char *)btest_alloc_mem(sb->alloc, ncap);
    if (!nd) {
        sb->oom = true;
        return false;
    }
    if (sb->data && sb->len > 0) {
        memcpy(nd, sb->data, sb->len);
    }
    nd[sb->len] = '\0';
    if (sb->data) {
        btest_free_mem(sb->alloc, sb->data, sb->cap);
    }
    sb->data = nd;
    sb->cap  = ncap;
    return true;
}

static inline void btest_sbuf_append_n(btest_sbuf_t *sb, const char *s, size_t n) {
    if (n == 0 || sb->oom) return;
    if (!btest_sbuf_reserve(sb, sb->len + n + 1u)) return;
    memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
}

static inline void btest_sbuf_append_str(btest_sbuf_t *sb, const char *s) {
    if (!s) return;
    btest_sbuf_append_n(sb, s, strlen(s));
}

static inline void btest_sbuf_append_char(btest_sbuf_t *sb, char c) {
    btest_sbuf_append_n(sb, &c, 1u);
}

BTEST_INTERNAL void        btest_sbuf_printf(btest_sbuf_t *sb, const char *fmt, ...);
BTEST_INTERNAL btest_err_t btest_sbuf_emit(
    const btest_sbuf_t *sb,
    FILE               *opt_stream,
    char               *opt_buf,
    size_t              buf_cap,
    size_t             *opt_out_len);

/* Cross-TU failure recorder & REQUIRE unwinder implemented in `btest_runner.c` */
BTEST_INTERNAL void btest_record_check_pass(btest_ctx_t *ctx);
BTEST_INTERNAL void btest_record_failure(
    btest_ctx_t *ctx,
    const char  *file,
    int          line,
    bool         is_fatal,
    int          signal_num,
    const char  *expr,
    const char  *detail);
BTEST_INTERNAL void btest_abort_case_now(btest_ctx_t *ctx);

#ifdef __cplusplus
}
#endif

#endif /* BTEST_INTERNAL_H_INCLUDED */
/* --- End btest_internal.h --- */

#ifdef __cplusplus
extern "C" {
#endif

/* --- Begin btest_runner.c --- */
/*
 * btest_runner.c - Core unit test runner, Boost.Test wildcard filter,
 *                  POSIX execution_monitor signal isolation, and CLI driver
 */


/* -------------------------------------------------------------------------
 * Default Allocator, Error & Signal Strings, and String-Builder Utilities
 * ------------------------------------------------------------------------- */
static void *btest_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    void *raw;
    uintptr_t start;
    uintptr_t aligned;
    (void)ctx;
    if (bytes == 0) bytes = 1u;
    if (align <= 16u) return malloc(bytes);
    if ((align & (align - 1u)) != 0) {
        size_t p = 16u;
        while (p < align) p <<= 1u;
        align = p;
    }
    raw = malloc(bytes + align + sizeof(void *));
    if (!raw) return NULL;
    start   = (uintptr_t)raw + sizeof(void *);
    aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    return (void *)aligned;
}

static void btest_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) return;
    if (align <= 16u) free(ptr);
    else              free(((void **)ptr)[-1]);
}

static btest_alloc_t btest_g_default_alloc = {
    btest_default_alloc_fn,
    btest_default_free_fn,
    NULL
};

BTEST_API btest_alloc_t *btest_default_alloc(void) {
    return &btest_g_default_alloc;
}

BTEST_API const char *btest_err_str(btest_err_t err) {
    switch (err) {
        case BTEST_OK:                   return "ok";
        case BTEST_ERR_INVALID_ARG:      return "invalid argument";
        case BTEST_ERR_OOM:              return "out of memory";
        case BTEST_ERR_BUFFER_TOO_SMALL: return "output buffer too small";
        case BTEST_ERR_CLI_PARSE:        return "invalid command-line argument";
        case BTEST_ERR_IO:               return "stream I/O error";
        default:                         return "unknown error";
    }
}

BTEST_API const char *btest_signal_name(int sig_num) {
    switch (sig_num) {
        case SIGSEGV: return "SIGSEGV";
        case SIGABRT: return "SIGABRT";
        case SIGFPE:  return "SIGFPE";
        case SIGILL:  return "SIGILL";
#ifdef SIGBUS
        case SIGBUS:  return "SIGBUS";
#endif
#ifdef SIGTRAP
        case SIGTRAP: return "SIGTRAP";
#endif
#ifdef SIGUSR1
        case SIGUSR1: return "SIGUSR1";
#endif
#ifdef SIGUSR2
        case SIGUSR2: return "SIGUSR2";
#endif
#ifdef SIGALRM
        case SIGALRM: return "SIGALRM";
#endif
        case SIGINT:  return "SIGINT";
        case SIGTERM: return "SIGTERM";
        default:      return "SIGUNKNOWN";
    }
}

BTEST_INTERNAL void btest_sbuf_printf(btest_sbuf_t *sb, const char *fmt, ...) {
    char stack_buf[256];
    va_list ap;
    va_list ap_copy;
    int written;
    size_t needed;

    if (!sb || !fmt || sb->oom) return;
    va_start(ap, fmt);
    va_copy(ap_copy, ap);
    written = vsnprintf(stack_buf, sizeof(stack_buf), fmt, ap);
    va_end(ap);

    if (written < 0) {
        va_end(ap_copy);
        return;
    }
    needed = (size_t)written;
    if (needed < sizeof(stack_buf)) {
        va_end(ap_copy);
        btest_sbuf_append_n(sb, stack_buf, needed);
        return;
    }
    if (!btest_sbuf_reserve(sb, sb->len + needed + 1u)) {
        va_end(ap_copy);
        return;
    }
    (void)vsnprintf(sb->data + sb->len, needed + 1u, fmt, ap_copy);
    va_end(ap_copy);
    sb->len += needed;
}

BTEST_INTERNAL btest_err_t btest_sbuf_emit(
    const btest_sbuf_t *sb,
    FILE               *opt_stream,
    char               *opt_buf,
    size_t              buf_cap,
    size_t             *opt_out_len)
{
    const char *src;
    size_t n;

    if (!sb) return BTEST_ERR_INVALID_ARG;
    if (sb->oom) return BTEST_ERR_OOM;

    src = sb->data ? sb->data : "";
    n   = sb->len;

    if (opt_out_len) {
        *opt_out_len = n;
    }
    if (opt_stream && n > 0) {
        if (fwrite(src, 1u, n, opt_stream) != n) {
            return BTEST_ERR_IO;
        }
        (void)fflush(opt_stream);
    }
    if (opt_buf) {
        if (buf_cap == 0) {
            return BTEST_ERR_BUFFER_TOO_SMALL;
        }
        if (buf_cap <= n) {
            memcpy(opt_buf, src, buf_cap - 1u);
            opt_buf[buf_cap - 1u] = '\0';
            return BTEST_ERR_BUFFER_TOO_SMALL;
        }
        memcpy(opt_buf, src, n);
        opt_buf[n] = '\0';
    }
    return BTEST_OK;
}

/* -------------------------------------------------------------------------
 * Optional Default Runner & Runner Lifecycle
 * ------------------------------------------------------------------------- */
static btest_runner_t btest_g_default_runner;
static bool           btest_g_default_runner_inited = false;

BTEST_API btest_runner_t *btest_default_runner(void) {
    if (!btest_g_default_runner_inited) {
        (void)btest_runner_init(&btest_g_default_runner, NULL);
        btest_g_default_runner_inited = true;
    }
    return &btest_g_default_runner;
}

BTEST_API void btest_default_runner_reset(void) {
    if (btest_g_default_runner_inited) {
        btest_runner_destroy(&btest_g_default_runner);
        btest_g_default_runner_inited = false;
    }
}

static btest_runner_t *btest_resolve_runner(btest_runner_t *runner) {
    return runner ? runner : btest_default_runner();
}

static void btest_case_clear_failures(btest_alloc_t *a, btest_case_t *tc) {
    size_t i;
    if (!tc->failures) return;
    for (i = 0; i < tc->num_failures; ++i) {
        btest_strfree_alloc(a, tc->failures[i].file);
        btest_strfree_alloc(a, tc->failures[i].expr);
        btest_strfree_alloc(a, tc->failures[i].detail);
    }
    btest_free_mem(a, tc->failures, tc->cap_failures * sizeof(btest_failure_t));
    tc->failures     = NULL;
    tc->num_failures = 0;
    tc->cap_failures = 0;
}

static void btest_case_destroy(btest_alloc_t *a, btest_case_t *tc) {
    btest_case_clear_failures(a, tc);
    btest_strfree_alloc(a, tc->suite_name);
    btest_strfree_alloc(a, tc->case_name);
    btest_strfree_alloc(a, tc->full_name);
    if (tc->sample_copy) {
        btest_free_mem(a, tc->sample_copy, tc->sample_size);
    }
    memset(tc, 0, sizeof(*tc));
}

BTEST_API bool btest_runner_init(btest_runner_t *runner, btest_alloc_t *alloc) {
    if (!runner) return false;
    memset(runner, 0, sizeof(*runner));
    runner->alloc         = btest_resolve_alloc(alloc);
    runner->catch_signals = true;
    runner->random_seed   = BTEST_DEFAULT_SEED;
    return true;
}

BTEST_API void btest_runner_destroy(btest_runner_t *runner) {
    size_t i;
    if (!runner) return;
    if (runner->cases) {
        for (i = 0; i < runner->num_cases; ++i) {
            btest_case_destroy(runner->alloc, &runner->cases[i]);
        }
        btest_free_mem(runner->alloc, runner->cases, runner->cap_cases * sizeof(btest_case_t));
    }
    memset(runner, 0, sizeof(*runner));
}

BTEST_API void btest_runner_set_catch_signals(btest_runner_t *runner, bool enable) {
    btest_runner_t *r = btest_resolve_runner(runner);
    r->catch_signals = enable;
}

BTEST_API void btest_runner_set_seed(btest_runner_t *runner, uint64_t seed) {
    btest_runner_t *r = btest_resolve_runner(runner);
    r->random_seed = (seed != 0) ? seed : BTEST_DEFAULT_SEED;
}

/* -------------------------------------------------------------------------
 * Context Accessors
 * ------------------------------------------------------------------------- */
BTEST_API void *btest_ctx_fixture(const btest_ctx_t *ctx) {
    return ctx ? ctx->fixture : NULL;
}

BTEST_API void *btest_ctx_user_data(const btest_ctx_t *ctx) {
    return ctx ? ctx->user_data : NULL;
}

BTEST_API const char *btest_ctx_suite_name(const btest_ctx_t *ctx) {
    return (ctx && ctx->current_case) ? ctx->current_case->suite_name : "";
}

BTEST_API const char *btest_ctx_case_name(const btest_ctx_t *ctx) {
    return (ctx && ctx->current_case) ? ctx->current_case->case_name : "";
}

BTEST_API uint64_t btest_ctx_checks_run(const btest_ctx_t *ctx) {
    return (ctx && ctx->current_case) ? ctx->current_case->checks_run : 0u;
}

BTEST_API uint64_t btest_ctx_checks_failed(const btest_ctx_t *ctx) {
    return (ctx && ctx->current_case) ? ctx->current_case->checks_failed : 0u;
}

BTEST_API uint64_t btest_ctx_seed(const btest_ctx_t *ctx) {
    return (ctx && ctx->runner) ? ctx->runner->random_seed : BTEST_DEFAULT_SEED;
}

/* -------------------------------------------------------------------------
 * Suite / Case / Fixture / Data-Driven / Expected-Signal Registration
 * ------------------------------------------------------------------------- */
static bool btest_runner_reserve_cases(btest_runner_t *r, size_t min_cap) {
    size_t ncap;
    btest_case_t *nc;
    if (min_cap <= r->cap_cases) return true;
    ncap = (r->cap_cases == 0) ? 16u : r->cap_cases;
    while (ncap < min_cap) {
        if (ncap > (SIZE_MAX / 2u)) {
            ncap = min_cap;
            break;
        }
        ncap *= 2u;
    }
    nc = (btest_case_t *)btest_alloc_mem(r->alloc, ncap * sizeof(btest_case_t));
    if (!nc) return false;
    memset(nc, 0, ncap * sizeof(btest_case_t));
    if (r->cases) {
        if (r->num_cases > 0) {
            memcpy(nc, r->cases, r->num_cases * sizeof(btest_case_t));
        }
        btest_free_mem(r->alloc, r->cases, r->cap_cases * sizeof(btest_case_t));
    }
    r->cases     = nc;
    r->cap_cases = ncap;
    return true;
}

static bool btest_register_raw_case(
    btest_runner_t           *runner,
    const char               *suite,
    const char               *name,
    btest_fixture_setup_fn    setup_fn,
    btest_case_fn             case_fn,
    btest_fixture_teardown_fn teardown_fn,
    btest_data_case_fn        data_fn,
    const void               *sample_ptr,
    size_t                    sample_size,
    size_t                    sample_idx,
    void                     *user_data,
    int                       expected_sig)
{
    btest_runner_t *r;
    const char *eff_suite;
    size_t s_len;
    size_t n_len;
    size_t full_len;
    btest_case_t tc;

    if (!name || name[0] == '\0') return false;
    if (!case_fn && !data_fn) return false;

    r = btest_resolve_runner(runner);
    if (!btest_runner_reserve_cases(r, r->num_cases + 1u)) return false;

    eff_suite = (suite && suite[0] != '\0') ? suite : "default";
    s_len     = strlen(eff_suite);
    n_len     = strlen(name);
    full_len  = s_len + 1u + n_len;

    memset(&tc, 0, sizeof(tc));
    tc.suite_name = btest_strdup_alloc(r->alloc, eff_suite);
    tc.case_name  = btest_strdup_alloc(r->alloc, name);
    tc.full_name  = (char *)btest_alloc_mem(r->alloc, full_len + 1u);
    if (!tc.suite_name || !tc.case_name || !tc.full_name) {
        btest_case_destroy(r->alloc, &tc);
        return false;
    }
    memcpy(tc.full_name, eff_suite, s_len);
    tc.full_name[s_len] = '/';
    memcpy(tc.full_name + s_len + 1u, name, n_len + 1u);

    if (sample_ptr && sample_size > 0) {
        tc.sample_copy = btest_alloc_mem(r->alloc, sample_size);
        if (!tc.sample_copy) {
            btest_case_destroy(r->alloc, &tc);
            return false;
        }
        memcpy(tc.sample_copy, sample_ptr, sample_size);
        tc.sample_size = sample_size;
    }

    tc.case_fn         = case_fn;
    tc.setup_fn        = setup_fn;
    tc.teardown_fn     = teardown_fn;
    tc.data_fn         = data_fn;
    tc.sample_index    = sample_idx;
    tc.user_data       = user_data;
    tc.expected_signal = expected_sig;
    tc.status          = BTEST_CASE_NOT_RUN;

    r->cases[r->num_cases++] = tc;
    r->summary.total_registered = r->num_cases;
    return true;
}

BTEST_API bool btest_add_case(
    btest_runner_t *runner,
    const char     *suite,
    const char     *name,
    btest_case_fn   fn)
{
    return btest_register_raw_case(runner, suite, name, NULL, fn, NULL, NULL, NULL, 0, 0, NULL, 0);
}

BTEST_API bool btest_add_case_ex(
    btest_runner_t *runner,
    const char     *suite,
    const char     *name,
    btest_case_fn   fn,
    void           *user_data)
{
    return btest_register_raw_case(runner, suite, name, NULL, fn, NULL, NULL, NULL, 0, 0, user_data, 0);
}

BTEST_API bool btest_add_case_with_fixture(
    btest_runner_t           *runner,
    const char               *suite,
    const char               *name,
    btest_fixture_setup_fn    setup_fn,
    btest_case_fn             fn,
    btest_fixture_teardown_fn teardown_fn,
    void                     *user_data)
{
    return btest_register_raw_case(runner, suite, name, setup_fn, fn, teardown_fn, NULL, NULL, 0, 0, user_data, 0);
}

BTEST_API bool btest_add_data_case(
    btest_runner_t    *runner,
    const char        *suite,
    const char        *name_prefix,
    btest_data_case_fn fn,
    const void        *samples,
    size_t             sample_stride,
    size_t             num_samples)
{
    size_t i;
    const uint8_t *base;
    btest_runner_t *r;

    if (!name_prefix || name_prefix[0] == '\0' || !fn) return false;
    if (num_samples == 0) return true;
    if (!samples || sample_stride == 0) return false;

    r    = btest_resolve_runner(runner);
    base = (const uint8_t *)samples;
    for (i = 0; i < num_samples; ++i) {
        btest_sbuf_t name_sb;
        bool ok;
        btest_sbuf_init(&name_sb, r->alloc);
        btest_sbuf_printf(&name_sb, "%s[%zu]", name_prefix, i);
        if (name_sb.oom || !name_sb.data) {
            btest_sbuf_destroy(&name_sb);
            return false;
        }
        ok = btest_register_raw_case(
            r,
            suite,
            name_sb.data,
            NULL,
            NULL,
            NULL,
            fn,
            base + (i * sample_stride),
            sample_stride,
            i,
            NULL,
            0);
        btest_sbuf_destroy(&name_sb);
        if (!ok) return false;
    }
    return true;
}

BTEST_API bool btest_add_expected_signal_case(
    btest_runner_t *runner,
    const char     *suite,
    const char     *name,
    btest_case_fn   fn,
    int             expected_signal)
{
    if (expected_signal <= 0) return false;
    return btest_register_raw_case(
        runner, suite, name, NULL, fn, NULL, NULL, NULL, 0, 0, NULL, expected_signal);
}

/* -------------------------------------------------------------------------
 * Wildcard / Glob Filter (`btest_filter_match` = `Boost.Test --run_test`)
 * ------------------------------------------------------------------------- */
static bool btest_glob_match_span(
    const char *pat,
    size_t      pat_len,
    const char *str,
    size_t      str_len)
{
    size_t pi = 0;
    size_t si = 0;
    size_t star_pi = SIZE_MAX;
    size_t star_si = 0;

    while (si < str_len) {
        if (pi < pat_len && (pat[pi] == '?' || pat[pi] == str[si])) {
            ++pi;
            ++si;
        } else if (pi < pat_len && pat[pi] == '*') {
            star_pi = pi++;
            star_si = si;
        } else if (star_pi != SIZE_MAX) {
            pi = star_pi + 1u;
            si = ++star_si;
        } else {
            return false;
        }
    }
    while (pi < pat_len && pat[pi] == '*') {
        ++pi;
    }
    return pi == pat_len;
}

static bool btest_single_token_match(
    const char *tok,
    size_t      tok_len,
    const char *full_name,
    size_t      full_len)
{
    size_t i;
    bool has_slash = false;
    bool has_wild  = false;

    if (btest_glob_match_span(tok, tok_len, full_name, full_len)) {
        return true;
    }
    for (i = 0; i < tok_len; ++i) {
        if (tok[i] == '/') has_slash = true;
        if (tok[i] == '*' || tok[i] == '?') has_wild = true;
    }
    /* Plain suite token without slash or wildcards matches `<suite>/<anything>` */
    if (!has_slash && !has_wild && full_len > tok_len) {
        if (memcmp(full_name, tok, tok_len) == 0 && full_name[tok_len] == '/') {
            return true;
        }
    }
    /* Suite wildcard without slash (e.g. `math*`) also matches suite component before `/` */
    if (!has_slash && has_wild) {
        const char *slash = (const char *)memchr(full_name, '/', full_len);
        if (slash) {
            size_t suite_len = (size_t)(slash - full_name);
            if (btest_glob_match_span(tok, tok_len, full_name, suite_len)) {
                return true;
            }
        }
    }
    return false;
}

BTEST_API bool btest_filter_match(const char *filter_spec, const char *full_case_name) {
    size_t full_len;
    const char *p;
    bool has_include     = false;
    bool matched_include = false;

    if (!full_case_name) return false;
    if (!filter_spec || filter_spec[0] == '\0') return true;

    full_len = strlen(full_case_name);
    p        = filter_spec;

    while (*p != '\0') {
        const char *tok_start;
        const char *tok_end;
        size_t tok_len;
        bool is_exclude = false;

        while (*p == ' ' || *p == '\t' || *p == ',') ++p;
        if (*p == '\0') break;

        tok_start = p;
        while (*p != '\0' && *p != ',') ++p;
        tok_end = p;
        while (tok_end > tok_start && (tok_end[-1] == ' ' || tok_end[-1] == '\t')) {
            --tok_end;
        }

        if (tok_end > tok_start && (*tok_start == '-' || *tok_start == '!')) {
            is_exclude = true;
            ++tok_start;
            while (tok_start < tok_end && (*tok_start == ' ' || *tok_start == '\t')) {
                ++tok_start;
            }
        }

        tok_len = (size_t)(tok_end - tok_start);
        if (tok_len == 0) continue;

        if (is_exclude) {
            if (btest_single_token_match(tok_start, tok_len, full_case_name, full_len)) {
                return false;
            }
        } else {
            has_include = true;
            if (!matched_include &&
                btest_single_token_match(tok_start, tok_len, full_case_name, full_len)) {
                matched_include = true;
            }
        }
    }

    return has_include ? matched_include : true;
}

/* -------------------------------------------------------------------------
 * Failure Recording & `BTEST_REQUIRE` / Signal Unwinding
 * ------------------------------------------------------------------------- */
BTEST_INTERNAL void btest_record_check_pass(btest_ctx_t *ctx) {
    if (!ctx || !ctx->current_case) return;
    ctx->current_case->checks_run++;
    ctx->current_case->checks_passed++;
}

static bool btest_case_append_failure(
    btest_alloc_t *a,
    btest_case_t  *tc,
    const char    *file,
    int            line,
    bool           is_fatal,
    int            sig_num,
    const char    *expr,
    const char    *detail)
{
    if (tc->num_failures >= tc->cap_failures) {
        size_t ncap = (tc->cap_failures == 0) ? 4u : (tc->cap_failures * 2u);
        btest_failure_t *nf = (btest_failure_t *)btest_alloc_mem(
            a, ncap * sizeof(btest_failure_t));
        if (!nf) return false;
        memset(nf, 0, ncap * sizeof(btest_failure_t));
        if (tc->failures) {
            if (tc->num_failures > 0) {
                memcpy(nf, tc->failures, tc->num_failures * sizeof(btest_failure_t));
            }
            btest_free_mem(a, tc->failures, tc->cap_failures * sizeof(btest_failure_t));
        }
        tc->failures     = nf;
        tc->cap_failures = ncap;
    }
    {
        btest_failure_t *f = &tc->failures[tc->num_failures++];
        f->file       = btest_strdup_alloc(a, file ? file : "<unknown>");
        f->line       = line;
        f->is_fatal   = is_fatal;
        f->signal_num = sig_num;
        f->expr       = btest_strdup_alloc(a, expr ? expr : "");
        f->detail     = btest_strdup_alloc(a, detail ? detail : "");
    }
    return true;
}

BTEST_INTERNAL void btest_record_failure(
    btest_ctx_t *ctx,
    const char  *file,
    int          line,
    bool         is_fatal,
    int          sig_num,
    const char  *expr,
    const char  *detail)
{
    btest_case_t *tc;
    btest_alloc_t *a;

    if (!ctx || !ctx->current_case || !ctx->runner) return;
    tc = ctx->current_case;
    a  = ctx->runner->alloc;

    if (sig_num == 0) {
        tc->checks_run++;
        tc->checks_failed++;
    }
    (void)btest_case_append_failure(a, tc, file, line, is_fatal, sig_num, expr, detail);
}

BTEST_INTERNAL void btest_abort_case_now(btest_ctx_t *ctx) {
    if (ctx && ctx->jmp_frame != NULL) {
        btest_jmp_frame_t *jf = (btest_jmp_frame_t *)ctx->jmp_frame;
#if BTEST_HAVE_POSIX_SIGACTION
        siglongjmp(jf->env, 1);
#else
        longjmp(jf->env, 1);
#endif
    }
}

/* -------------------------------------------------------------------------
 * Signal / Crash Isolation (`boost::execution_monitor`)
 * ------------------------------------------------------------------------- */
static btest_jmp_frame_t * volatile btest_g_active_sig_jmp = NULL;
static volatile sig_atomic_t        btest_g_caught_signal  = 0;

static void btest_signal_handler(int sig_num) {
    btest_jmp_frame_t *jf = btest_g_active_sig_jmp;
    btest_g_caught_signal = (sig_atomic_t)sig_num;
    if (jf != NULL) {
        btest_g_active_sig_jmp = NULL;
#if BTEST_HAVE_POSIX_SIGACTION
        siglongjmp(jf->env, 2);
#else
        longjmp(jf->env, 2);
#endif
    }
}

#define BTEST_MAX_MONITORED_SIGS 8

typedef struct btest_sig_guard {
    int  sigs[BTEST_MAX_MONITORED_SIGS];
    int  count;
#if BTEST_HAVE_POSIX_SIGACTION
    struct sigaction old_sa[BTEST_MAX_MONITORED_SIGS];
    stack_t          old_ss;
    void            *alt_mem;
    size_t           alt_size;
    bool             alt_installed;
#else
    void (*old_handlers[BTEST_MAX_MONITORED_SIGS])(int);
#endif
} btest_sig_guard_t;

static void btest_sig_guard_add(btest_sig_guard_t *g, int sig_num) {
    int i;
    if (sig_num <= 0 || g->count >= BTEST_MAX_MONITORED_SIGS) return;
    for (i = 0; i < g->count; ++i) {
        if (g->sigs[i] == sig_num) return;
    }
    g->sigs[g->count++] = sig_num;
}

static void btest_sig_guard_install(
    btest_sig_guard_t *g,
    btest_alloc_t     *a,
    int                extra_expected_sig)
{
    int i;
    memset(g, 0, sizeof(*g));

    btest_sig_guard_add(g, SIGSEGV);
    btest_sig_guard_add(g, SIGABRT);
    btest_sig_guard_add(g, SIGFPE);
    btest_sig_guard_add(g, SIGILL);
#ifdef SIGBUS
    btest_sig_guard_add(g, SIGBUS);
#endif
    if (extra_expected_sig > 0) {
        btest_sig_guard_add(g, extra_expected_sig);
    }

#if BTEST_HAVE_POSIX_SIGACTION
    g->alt_size = 65536u;
#  ifdef SIGSTKSZ
    {
        long dyn_sz = (long)SIGSTKSZ;
        if (dyn_sz > 0 && (size_t)dyn_sz > g->alt_size) {
            g->alt_size = (size_t)dyn_sz;
        }
    }
#  endif
    g->alt_mem = btest_alloc_mem(a, g->alt_size);
    if (g->alt_mem) {
        stack_t ss;
        memset(&ss, 0, sizeof(ss));
        ss.ss_sp    = g->alt_mem;
        ss.ss_size  = g->alt_size;
        ss.ss_flags = 0;
        if (sigaltstack(&ss, &g->old_ss) == 0) {
            g->alt_installed = true;
        }
    }
    for (i = 0; i < g->count; ++i) {
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_handler = btest_signal_handler;
        (void)sigemptyset(&sa.sa_mask);
        sa.sa_flags = SA_ONSTACK | SA_NODEFER;
        (void)sigaction(g->sigs[i], &sa, &g->old_sa[i]);
    }
#else
    (void)a;
    for (i = 0; i < g->count; ++i) {
        g->old_handlers[i] = signal(g->sigs[i], btest_signal_handler);
    }
#endif
}

static void btest_sig_guard_restore(btest_sig_guard_t *g, btest_alloc_t *a) {
    int i;
#if BTEST_HAVE_POSIX_SIGACTION
    for (i = g->count - 1; i >= 0; --i) {
        (void)sigaction(g->sigs[i], &g->old_sa[i], NULL);
    }
    if (g->alt_installed) {
        if (!(g->old_ss.ss_flags & SS_DISABLE) && g->old_ss.ss_sp != NULL) {
            (void)sigaltstack(&g->old_ss, NULL);
        } else {
            stack_t dis;
            memset(&dis, 0, sizeof(dis));
            dis.ss_flags = SS_DISABLE;
            (void)sigaltstack(&dis, NULL);
        }
    }
    if (g->alt_mem) {
        btest_free_mem(a, g->alt_mem, g->alt_size);
        g->alt_mem = NULL;
    }
#else
    (void)a;
    for (i = g->count - 1; i >= 0; --i) {
        (void)signal(g->sigs[i], g->old_handlers[i]);
    }
#endif
}

/*
 * Dedicated `sigsetjmp` wrappers with `volatile` locals so GCC `-O2`/`-O3`
 * never emits `-Werror=clobbered`.
 */
static int btest_invoke_setup_protected(
    btest_ctx_t *ctx,
    bool         catch_sigs,
    bool        *out_setup_ok)
{
    btest_jmp_frame_t frame;
    btest_jmp_frame_t * volatile prev_sig_jmp = btest_g_active_sig_jmp;
    void * volatile prev_ctx_jmp = ctx->jmp_frame;
    volatile int jmp_rc;
    volatile bool setup_ret = true;

    ctx->jmp_frame = &frame;
    if (catch_sigs) {
        btest_g_active_sig_jmp = &frame;
    }
#if BTEST_HAVE_POSIX_SIGACTION
    jmp_rc = sigsetjmp(frame.env, 1);
#else
    jmp_rc = setjmp(frame.env);
#endif
    if (jmp_rc == 0) {
        void *fx = NULL;
        setup_ret = ctx->current_case->setup_fn(ctx, &fx);
        ctx->fixture = fx;
    }
    btest_g_active_sig_jmp = prev_sig_jmp;
    ctx->jmp_frame         = prev_ctx_jmp;
    *out_setup_ok          = (jmp_rc == 0) && setup_ret;
    return jmp_rc;
}

static int btest_invoke_body_protected(btest_ctx_t *ctx, bool catch_sigs) {
    btest_jmp_frame_t frame;
    btest_jmp_frame_t * volatile prev_sig_jmp = btest_g_active_sig_jmp;
    void * volatile prev_ctx_jmp = ctx->jmp_frame;
    volatile int jmp_rc;

    ctx->jmp_frame = &frame;
    if (catch_sigs) {
        btest_g_active_sig_jmp = &frame;
    }
#if BTEST_HAVE_POSIX_SIGACTION
    jmp_rc = sigsetjmp(frame.env, 1);
#else
    jmp_rc = setjmp(frame.env);
#endif
    if (jmp_rc == 0) {
        btest_case_t *tc = ctx->current_case;
        if (tc->data_fn) {
            tc->data_fn(ctx, tc->sample_copy, tc->sample_index);
        } else if (tc->case_fn) {
            tc->case_fn(ctx);
        }
    }
    btest_g_active_sig_jmp = prev_sig_jmp;
    ctx->jmp_frame         = prev_ctx_jmp;
    return jmp_rc;
}

static int btest_invoke_teardown_protected(btest_ctx_t *ctx, bool catch_sigs) {
    btest_jmp_frame_t frame;
    btest_jmp_frame_t * volatile prev_sig_jmp = btest_g_active_sig_jmp;
    void * volatile prev_ctx_jmp = ctx->jmp_frame;
    volatile int jmp_rc;

    ctx->jmp_frame = &frame;
    if (catch_sigs) {
        btest_g_active_sig_jmp = &frame;
    }
#if BTEST_HAVE_POSIX_SIGACTION
    jmp_rc = sigsetjmp(frame.env, 1);
#else
    jmp_rc = setjmp(frame.env);
#endif
    if (jmp_rc == 0) {
        ctx->current_case->teardown_fn(ctx, ctx->fixture);
    }
    btest_g_active_sig_jmp = prev_sig_jmp;
    ctx->jmp_frame         = prev_ctx_jmp;
    return jmp_rc;
}

static void btest_execute_case(btest_runner_t *r, btest_case_t *tc) {
    btest_ctx_t ctx;
    btest_sig_guard_t guard;
    bool use_sigs = r->catch_signals;
    bool setup_ok = true;
    int jmp_setup = 0;
    int jmp_body  = 0;
    int jmp_td    = 0;
    int caught_sig = 0;
    uint64_t t0;
    uint64_t t1;

    memset(&ctx, 0, sizeof(ctx));
    ctx.runner       = r;
    ctx.current_case = tc;
    ctx.user_data    = tc->user_data;

    btest_g_caught_signal = 0;
    if (use_sigs) {
        btest_sig_guard_install(&guard, r->alloc, tc->expected_signal);
    }

    t0 = btest_clock_monotonic_ns();

    if (tc->setup_fn) {
        jmp_setup = btest_invoke_setup_protected(&ctx, use_sigs, &setup_ok);
        if (jmp_setup == 2) {
            caught_sig = (int)btest_g_caught_signal;
        } else if (!setup_ok && tc->num_failures == 0) {
            (void)btest_case_append_failure(
                r->alloc, tc, "<fixture_setup>", 0, true, 0,
                "setup_fn", "fixture setup_fn returned false");
        }
    }

    if (setup_ok && jmp_setup == 0) {
        jmp_body = btest_invoke_body_protected(&ctx, use_sigs);
        if (jmp_body == 2) {
            caught_sig = (int)btest_g_caught_signal;
        }
    }

    if (tc->setup_fn && setup_ok && tc->teardown_fn) {
        btest_g_caught_signal = 0;
        jmp_td = btest_invoke_teardown_protected(&ctx, use_sigs);
        if (jmp_td == 2 && caught_sig == 0) {
            caught_sig = (int)btest_g_caught_signal;
        }
    }

    t1 = btest_clock_monotonic_ns();
    if (use_sigs) {
        btest_sig_guard_restore(&guard, r->alloc);
    }

    tc->duration_ns   = (t1 >= t0) ? (t1 - t0) : 0u;
    tc->caught_signal = caught_sig;

    if (tc->expected_signal > 0) {
        if (caught_sig == tc->expected_signal && tc->num_failures == 0) {
            tc->checks_run++;
            tc->checks_passed++;
            tc->status = BTEST_CASE_PASSED;
        } else if (caught_sig == 0) {
            btest_sbuf_t sb;
            btest_sbuf_init(&sb, r->alloc);
            btest_sbuf_printf(
                &sb, "expected fatal signal %d (%s), but test case returned normally",
                tc->expected_signal, btest_signal_name(tc->expected_signal));
            (void)btest_case_append_failure(
                r->alloc, tc, "<signal_monitor>", 0, true, tc->expected_signal,
                "expected_signal", sb.data ? sb.data : "missing expected signal");
            btest_sbuf_destroy(&sb);
            tc->checks_run++;
            tc->checks_failed++;
            tc->status = BTEST_CASE_FAILED;
        } else if (caught_sig != tc->expected_signal) {
            btest_sbuf_t sb;
            btest_sbuf_init(&sb, r->alloc);
            btest_sbuf_printf(
                &sb, "expected signal %d (%s), but caught signal %d (%s)",
                tc->expected_signal, btest_signal_name(tc->expected_signal),
                caught_sig, btest_signal_name(caught_sig));
            (void)btest_case_append_failure(
                r->alloc, tc, "<signal_monitor>", 0, true, caught_sig,
                "expected_signal", sb.data ? sb.data : "wrong signal caught");
            btest_sbuf_destroy(&sb);
            tc->status = BTEST_CASE_CRASHED;
        } else {
            tc->status = BTEST_CASE_FAILED;
        }
    } else {
        if (caught_sig != 0) {
            btest_sbuf_t sb;
            btest_sbuf_init(&sb, r->alloc);
            btest_sbuf_printf(
                &sb, "caught fatal signal %d (%s) via execution_monitor",
                caught_sig, btest_signal_name(caught_sig));
            (void)btest_case_append_failure(
                r->alloc, tc, "<signal_monitor>", 0, true, caught_sig,
                btest_signal_name(caught_sig),
                sb.data ? sb.data : "caught fatal signal");
            btest_sbuf_destroy(&sb);
            tc->status = BTEST_CASE_CRASHED;
        } else if (tc->checks_failed > 0 || tc->num_failures > 0 || !setup_ok) {
            tc->status = BTEST_CASE_FAILED;
        } else {
            tc->status = BTEST_CASE_PASSED;
        }
    }
}

BTEST_API size_t btest_run(btest_runner_t *runner, const char *filter_spec) {
    btest_runner_t *r = btest_resolve_runner(runner);
    size_t i;

    memset(&r->summary, 0, sizeof(r->summary));
    r->summary.total_registered = r->num_cases;

    for (i = 0; i < r->num_cases; ++i) {
        btest_case_t *tc = &r->cases[i];
        btest_case_clear_failures(r->alloc, tc);
        tc->duration_ns   = 0;
        tc->checks_run    = 0;
        tc->checks_passed = 0;
        tc->checks_failed = 0;
        tc->caught_signal = 0;

        if (!btest_filter_match(filter_spec, tc->full_name)) {
            tc->status = BTEST_CASE_SKIPPED;
            r->summary.cases_skipped++;
            continue;
        }

        r->summary.cases_run++;
        btest_execute_case(r, tc);

        r->summary.total_checks      += tc->checks_run;
        r->summary.passed_checks     += tc->checks_passed;
        r->summary.failed_checks     += tc->checks_failed;
        r->summary.total_duration_ns += tc->duration_ns;

        if (tc->status == BTEST_CASE_PASSED) {
            r->summary.cases_passed++;
        } else if (tc->status == BTEST_CASE_CRASHED) {
            r->summary.cases_crashed++;
        } else {
            r->summary.cases_failed++;
        }
    }

    return r->summary.cases_failed + r->summary.cases_crashed;
}

/* -------------------------------------------------------------------------
 * CLI Driver (`btest_run_cli`)
 * ------------------------------------------------------------------------- */
static bool btest_parse_u64_arg(const char *s, uint64_t *out_val) {
    char *endp = NULL;
    unsigned long long v;
    if (!s || s[0] == '\0' || s[0] == '-') return false;
    v = strtoull(s, &endp, 0);
    if (!endp || *endp != '\0') return false;
    *out_val = (uint64_t)v;
    return true;
}

static void btest_write_list_content(
    const btest_runner_t *r,
    const char           *filter_spec,
    FILE                 *out)
{
    size_t i;
    const char *prev_suite = NULL;

    if (!out) return;
    for (i = 0; i < r->num_cases; ++i) {
        const btest_case_t *tc = &r->cases[i];
        if (!btest_filter_match(filter_spec, tc->full_name)) continue;
        if (!prev_suite || strcmp(prev_suite, tc->suite_name) != 0) {
            fprintf(out, "%s*\n", tc->suite_name);
            prev_suite = tc->suite_name;
        }
        fprintf(out, "    %s\n", tc->case_name);
    }
    (void)fflush(out);
}

BTEST_API int btest_run_cli(
    btest_runner_t    *runner,
    int                argc,
    const char *const *argv,
    FILE              *out_stream)
{
    btest_runner_t *r = btest_resolve_runner(runner);
    FILE *out = out_stream ? out_stream : stdout;
    btest_report_format_t fmt = BTEST_REPORT_HRF;
    bool list_content  = false;
    bool saved_catch   = r->catch_signals;
    uint64_t saved_seed = r->random_seed;
    bool override_no_catch = false;
    bool override_seed     = false;
    uint64_t new_seed      = 0;
    btest_sbuf_t filter_sb;
    int i;
    size_t bad_count;

    btest_sbuf_init(&filter_sb, r->alloc);

    for (i = 1; i < argc; ++i) {
        const char *arg = argv ? argv[i] : NULL;
        if (!arg) continue;

        if (strcmp(arg, "--list_content") == 0) {
            list_content = true;
        } else if (strcmp(arg, "--no_catch_signals") == 0) {
            override_no_catch = true;
        } else if (strncmp(arg, "--run_test=", 11u) == 0) {
            if (filter_sb.len > 0) btest_sbuf_append_char(&filter_sb, ',');
            btest_sbuf_append_str(&filter_sb, arg + 11u);
        } else if (strcmp(arg, "--run_test") == 0 && (i + 1) < argc) {
            if (filter_sb.len > 0) btest_sbuf_append_char(&filter_sb, ',');
            btest_sbuf_append_str(&filter_sb, argv[++i]);
        } else if (strncmp(arg, "--report_format=", 16u) == 0) {
            const char *fstr = arg + 16u;
            if (strcmp(fstr, "hrf") == 0) {
                fmt = BTEST_REPORT_HRF;
            } else if (strcmp(fstr, "junit") == 0) {
                fmt = BTEST_REPORT_JUNIT;
            } else if (strcmp(fstr, "json") == 0) {
                fmt = BTEST_REPORT_JSON;
            } else {
                fprintf(out, "btest: unknown --report_format='%s' (expected hrf|junit|json)\n", fstr);
                btest_sbuf_destroy(&filter_sb);
                return 2;
            }
        } else if (strncmp(arg, "--seed=", 7u) == 0) {
            if (!btest_parse_u64_arg(arg + 7u, &new_seed)) {
                fprintf(out, "btest: invalid --seed='%s'\n", arg + 7u);
                btest_sbuf_destroy(&filter_sb);
                return 2;
            }
            override_seed = true;
        } else {
            fprintf(out, "btest: unrecognized option '%s'\n", arg);
            btest_sbuf_destroy(&filter_sb);
            return 2;
        }
    }

    if (list_content) {
        btest_write_list_content(r, filter_sb.data, out);
        btest_sbuf_destroy(&filter_sb);
        return 0;
    }

    if (override_no_catch) r->catch_signals = false;
    if (override_seed)     btest_runner_set_seed(r, new_seed);

    bad_count = btest_run(r, filter_sb.data);

    if (fmt == BTEST_REPORT_JUNIT) {
        (void)btest_report_junit_xml(r, out, NULL, 0, NULL);
    } else if (fmt == BTEST_REPORT_JSON) {
        (void)btest_report_json(r, out, NULL, 0, NULL);
    } else {
        (void)btest_report_hrf(r, out, NULL, 0, NULL);
    }

    if (override_no_catch) r->catch_signals = saved_catch;
    if (override_seed)     r->random_seed   = saved_seed;

    btest_sbuf_destroy(&filter_sb);
    return (bad_count == 0) ? 0 : 1;
}
/* --- End btest_runner.c --- */

/* --- Begin btest_assert_diff.c --- */
/*
 * btest_assert_diff.c - Rich assertions, IEEE-754 float tolerance & ULPs,
 *                       and structured string unified/caret & hex binary diffs
 */


/* -------------------------------------------------------------------------
 * Floating-Point Tolerance (`btest_float_close_rel`, `btest_float_small`, `btest_float_ulp_dist`)
 * ------------------------------------------------------------------------- */
BTEST_API bool btest_float_close_rel(double a, double b, double rel_tol) {
    double diff;
    double abs_a;
    double abs_b;
    double scale;

    if (isnan(a) || isnan(b) || isnan(rel_tol) || rel_tol < 0.0) {
        return false;
    }
    if (a == b) {
        return true;
    }
    if (isinf(a) || isinf(b)) {
        return false;
    }
    diff  = fabs(a - b);
    abs_a = fabs(a);
    abs_b = fabs(b);
    scale = (abs_a > abs_b) ? abs_a : abs_b;
    return diff <= (rel_tol * scale);
}

BTEST_API bool btest_float_small(double val, double abs_tol) {
    if (isnan(val) || isnan(abs_tol) || abs_tol < 0.0) {
        return false;
    }
    return fabs(val) <= abs_tol;
}

static uint64_t btest_f64_to_ordered_u64(double x) {
    uint64_t bits = 0;
    memcpy(&bits, &x, sizeof(bits));
    if ((bits >> 63u) != 0u) {
        return 0x8000000000000000ULL - (bits & 0x7FFFFFFFFFFFFFFFULL);
    }
    return 0x8000000000000000ULL + bits;
}

BTEST_API uint64_t btest_float_ulp_dist(double a, double b) {
    uint64_t oa;
    uint64_t ob;

    if (isnan(a) || isnan(b)) {
        return UINT64_MAX;
    }
    if (a == b) {
        return 0u;
    }
    if (isinf(a) || isinf(b)) {
        return UINT64_MAX;
    }
    oa = btest_f64_to_ordered_u64(a);
    ob = btest_f64_to_ordered_u64(b);
    return (oa > ob) ? (oa - ob) : (ob - oa);
}

/* -------------------------------------------------------------------------
 * Structured String & Binary Diffs (`btest_diff_strings`, `btest_diff_bytes`)
 * ------------------------------------------------------------------------- */
typedef struct btest_line_span {
    const char *ptr;
    size_t      len;
} btest_line_span_t;

static btest_line_span_t *btest_split_lines(
    btest_alloc_t *a,
    const char    *s,
    size_t        *out_count,
    size_t        *out_cap)
{
    size_t cap = 8u;
    size_t cnt = 0;
    const char *p = s;
    btest_line_span_t *arr = (btest_line_span_t *)btest_alloc_mem(
        a, cap * sizeof(btest_line_span_t));
    if (!arr) {
        *out_count = 0;
        *out_cap   = 0;
        return NULL;
    }

    for (;;) {
        const char *nl = strchr(p, '\n');
        size_t seg_len;
        if (cnt >= cap) {
            size_t ncap = cap * 2u;
            btest_line_span_t *na = (btest_line_span_t *)btest_alloc_mem(
                a, ncap * sizeof(btest_line_span_t));
            if (!na) {
                btest_free_mem(a, arr, cap * sizeof(btest_line_span_t));
                *out_count = 0;
                *out_cap   = 0;
                return NULL;
            }
            memcpy(na, arr, cnt * sizeof(btest_line_span_t));
            btest_free_mem(a, arr, cap * sizeof(btest_line_span_t));
            arr = na;
            cap = ncap;
        }
        if (nl) {
            seg_len = (size_t)(nl - p);
            if (seg_len > 0 && p[seg_len - 1u] == '\r') {
                --seg_len;
            }
            arr[cnt].ptr = p;
            arr[cnt].len = seg_len;
            ++cnt;
            p = nl + 1u;
        } else {
            seg_len = strlen(p);
            if (seg_len > 0 && p[seg_len - 1u] == '\r') {
                --seg_len;
            }
            arr[cnt].ptr = p;
            arr[cnt].len = seg_len;
            ++cnt;
            break;
        }
    }

    *out_count = cnt;
    *out_cap   = cap;
    return arr;
}

static void btest_append_escaped_line(btest_sbuf_t *sb, const char *p, size_t n) {
    size_t i;
    for (i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)p[i];
        if (c == '\t') {
            btest_sbuf_append_str(sb, "    ");
        } else if (c < 0x20u || c == 0x7Fu) {
            btest_sbuf_printf(sb, "\\x%02X", (unsigned int)c);
        } else {
            btest_sbuf_append_char(sb, (char)c);
        }
    }
}

static size_t btest_visual_col_width(const char *p, size_t byte_col) {
    size_t i;
    size_t col = 0;
    for (i = 0; i < byte_col; ++i) {
        unsigned char c = (unsigned char)p[i];
        if (c == '\t') col += 4u;
        else if (c < 0x20u || c == 0x7Fu) col += 4u;
        else col += 1u;
    }
    return col;
}

static void btest_format_strings_diff_into(
    btest_sbuf_t *sb,
    const char   *expected,
    const char   *actual)
{
    btest_line_span_t *exp_lines = NULL;
    btest_line_span_t *act_lines = NULL;
    size_t exp_cnt = 0, exp_cap = 0;
    size_t act_cnt = 0, act_cap = 0;
    size_t max_lines;
    size_t i;

    if (expected == actual) return;
    if (expected && actual && strcmp(expected, actual) == 0) return;

    if (!expected || !actual) {
        btest_sbuf_append_str(sb, "--- expected\n+++ actual\n");
        btest_sbuf_printf(sb, "- %s\n", expected ? expected : "<NULL>");
        btest_sbuf_printf(sb, "+ %s\n", actual ? actual : "<NULL>");
        return;
    }

    exp_lines = btest_split_lines(sb->alloc, expected, &exp_cnt, &exp_cap);
    act_lines = btest_split_lines(sb->alloc, actual, &act_cnt, &act_cap);
    if (!exp_lines || !act_lines) {
        if (exp_lines) btest_free_mem(sb->alloc, exp_lines, exp_cap * sizeof(btest_line_span_t));
        if (act_lines) btest_free_mem(sb->alloc, act_lines, act_cap * sizeof(btest_line_span_t));
        sb->oom = true;
        return;
    }

    btest_sbuf_printf(
        sb, "--- expected (%zu bytes, %zu lines)\n+++ actual   (%zu bytes, %zu lines)\n",
        strlen(expected), exp_cnt, strlen(actual), act_cnt);

    max_lines = (exp_cnt > act_cnt) ? exp_cnt : act_cnt;
    for (i = 0; i < max_lines; ++i) {
        bool have_e = (i < exp_cnt);
        bool have_a = (i < act_cnt);

        if (have_e && have_a &&
            exp_lines[i].len == act_lines[i].len &&
            memcmp(exp_lines[i].ptr, act_lines[i].ptr, exp_lines[i].len) == 0)
        {
            btest_sbuf_printf(sb, "  %4zu | ", i + 1u);
            btest_append_escaped_line(sb, exp_lines[i].ptr, exp_lines[i].len);
            btest_sbuf_append_char(sb, '\n');
            continue;
        }

        btest_sbuf_printf(sb, "@@ line %zu @@\n", i + 1u);
        if (have_e) {
            btest_sbuf_printf(sb, "- %4zu | ", i + 1u);
            btest_append_escaped_line(sb, exp_lines[i].ptr, exp_lines[i].len);
            btest_sbuf_append_char(sb, '\n');
        }
        if (have_a) {
            btest_sbuf_printf(sb, "+ %4zu | ", i + 1u);
            btest_append_escaped_line(sb, act_lines[i].ptr, act_lines[i].len);
            btest_sbuf_append_char(sb, '\n');
        }
        if (have_e && have_a) {
            size_t min_len = (exp_lines[i].len < act_lines[i].len)
                           ? exp_lines[i].len : act_lines[i].len;
            size_t max_len = (exp_lines[i].len > act_lines[i].len)
                           ? exp_lines[i].len : act_lines[i].len;
            size_t diff_col = 0;
            size_t vcol;
            size_t span;
            size_t k;
            while (diff_col < min_len &&
                   exp_lines[i].ptr[diff_col] == act_lines[i].ptr[diff_col]) {
                ++diff_col;
            }
            vcol = btest_visual_col_width(act_lines[i].ptr,
                       diff_col < act_lines[i].len ? diff_col : act_lines[i].len);
            btest_sbuf_append_str(sb, "         ");
            for (k = 0; k < vcol; ++k) btest_sbuf_append_char(sb, ' ');
            btest_sbuf_append_char(sb, '^');
            span = (max_len > diff_col + 1u) ? (max_len - diff_col - 1u) : 0u;
            if (span > 24u) span = 24u;
            for (k = 0; k < span; ++k) btest_sbuf_append_char(sb, '~');
            btest_sbuf_printf(sb, " (col %zu)\n", diff_col + 1u);
        }
    }

    btest_free_mem(sb->alloc, exp_lines, exp_cap * sizeof(btest_line_span_t));
    btest_free_mem(sb->alloc, act_lines, act_cap * sizeof(btest_line_span_t));
}

BTEST_API btest_err_t btest_diff_strings(
    const char *expected,
    const char *actual,
    char       *out_buf,
    size_t      buf_cap,
    size_t     *out_len)
{
    btest_sbuf_t sb;
    btest_err_t err;

    if (!out_buf && buf_cap > 0) return BTEST_ERR_INVALID_ARG;
    btest_sbuf_init(&sb, NULL);
    btest_format_strings_diff_into(&sb, expected, actual);
    err = btest_sbuf_emit(&sb, NULL, out_buf, buf_cap, out_len);
    btest_sbuf_destroy(&sb);
    return err;
}

static void btest_format_bytes_diff_into(
    btest_sbuf_t *sb,
    const void   *expected,
    size_t        expected_len,
    const void   *actual,
    size_t        actual_len)
{
    const uint8_t *eb = (const uint8_t *)expected;
    const uint8_t *ab = (const uint8_t *)actual;
    size_t max_len;
    size_t min_len;
    size_t first_diff = SIZE_MAX;
    size_t total_diffs = 0;
    size_t off;
    size_t i;

    if (!eb && expected_len > 0) {
        btest_sbuf_append_str(sb, "binary diff: expected pointer is NULL with non-zero length\n");
        return;
    }
    if (!ab && actual_len > 0) {
        btest_sbuf_append_str(sb, "binary diff: actual pointer is NULL with non-zero length\n");
        return;
    }

    max_len = (expected_len > actual_len) ? expected_len : actual_len;
    min_len = (expected_len < actual_len) ? expected_len : actual_len;

    for (i = 0; i < min_len; ++i) {
        if (eb[i] != ab[i]) {
            if (first_diff == SIZE_MAX) first_diff = i;
            ++total_diffs;
        }
    }
    if (expected_len != actual_len) {
        if (first_diff == SIZE_MAX) first_diff = min_len;
        total_diffs += (max_len - min_len);
    }
    if (total_diffs == 0) return;

    btest_sbuf_printf(
        sb,
        "Binary mismatch: expected %zu bytes, actual %zu bytes (%zu differing byte(s), first at offset 0x%04zx)\n",
        expected_len, actual_len, total_diffs, first_diff);
    btest_sbuf_append_str(
        sb,
        "Offset | Expected (hex)           | Actual (hex)             | ASCII (exp | act)\n"
        "-------+--------------------------+--------------------------+-------------------\n");

    for (off = 0; off < max_len; off += 8u) {
        bool row_diff = false;
        for (i = 0; i < 8u && (off + i) < max_len; ++i) {
            size_t idx = off + i;
            bool he = (idx < expected_len);
            bool ha = (idx < actual_len);
            if (he != ha || (he && ha && eb[idx] != ab[idx])) {
                row_diff = true;
                break;
            }
        }
        if (!row_diff) continue;

        btest_sbuf_printf(sb, "0x%04zx | ", off);
        for (i = 0; i < 8u; ++i) {
            size_t idx = off + i;
            if (idx < expected_len) btest_sbuf_printf(sb, "%02X ", (unsigned int)eb[idx]);
            else                    btest_sbuf_append_str(sb, "-- ");
        }
        btest_sbuf_append_str(sb, " | ");
        for (i = 0; i < 8u; ++i) {
            size_t idx = off + i;
            if (idx < actual_len) btest_sbuf_printf(sb, "%02X ", (unsigned int)ab[idx]);
            else                  btest_sbuf_append_str(sb, "-- ");
        }
        btest_sbuf_append_str(sb, " | ");
        for (i = 0; i < 8u; ++i) {
            size_t idx = off + i;
            if (idx < expected_len) {
                uint8_t c = eb[idx];
                btest_sbuf_append_char(sb, (c >= 0x20u && c <= 0x7Eu) ? (char)c : '.');
            } else {
                btest_sbuf_append_char(sb, ' ');
            }
        }
        btest_sbuf_append_str(sb, " | ");
        for (i = 0; i < 8u; ++i) {
            size_t idx = off + i;
            if (idx < actual_len) {
                uint8_t c = ab[idx];
                btest_sbuf_append_char(sb, (c >= 0x20u && c <= 0x7Eu) ? (char)c : '.');
            } else {
                btest_sbuf_append_char(sb, ' ');
            }
        }
        btest_sbuf_append_str(sb, "\n       | ");
        for (i = 0; i < 8u; ++i) {
            size_t idx = off + i;
            bool he = (idx < expected_len);
            bool ha = (idx < actual_len);
            bool d  = (idx < max_len) && (he != ha || (he && ha && eb[idx] != ab[idx]));
            btest_sbuf_append_str(sb, d ? "^^ " : "   ");
        }
        btest_sbuf_append_str(sb, " | ");
        for (i = 0; i < 8u; ++i) {
            size_t idx = off + i;
            bool he = (idx < expected_len);
            bool ha = (idx < actual_len);
            bool d  = (idx < max_len) && (he != ha || (he && ha && eb[idx] != ab[idx]));
            btest_sbuf_append_str(sb, d ? "^^ " : "   ");
        }
        btest_sbuf_append_str(sb, " |\n");
    }
}

BTEST_API btest_err_t btest_diff_bytes(
    const void *expected,
    size_t      expected_len,
    const void *actual,
    size_t      actual_len,
    char       *out_buf,
    size_t      buf_cap,
    size_t     *out_len)
{
    btest_sbuf_t sb;
    btest_err_t err;

    if (!out_buf && buf_cap > 0) return BTEST_ERR_INVALID_ARG;
    btest_sbuf_init(&sb, NULL);
    btest_format_bytes_diff_into(&sb, expected, expected_len, actual, actual_len);
    err = btest_sbuf_emit(&sb, NULL, out_buf, buf_cap, out_len);
    btest_sbuf_destroy(&sb);
    return err;
}

/* -------------------------------------------------------------------------
 * Assertion Backing Functions (`btest_assert_*`)
 * ------------------------------------------------------------------------- */
static const char *btest_cmp_op_str(btest_cmp_op_t op) {
    switch (op) {
        case BTEST_CMP_EQ: return "==";
        case BTEST_CMP_NE: return "!=";
        case BTEST_CMP_LT: return "<";
        case BTEST_CMP_LE: return "<=";
        case BTEST_CMP_GT: return ">";
        case BTEST_CMP_GE: return ">=";
        default:           return "?";
    }
}

BTEST_API bool btest_assert_bool(
    btest_ctx_t *ctx,
    bool         cond,
    const char  *expr_str,
    const char  *opt_msg,
    const char  *file,
    int          line,
    bool         is_fatal)
{
    btest_sbuf_t detail;
    if (cond) {
        btest_record_check_pass(ctx);
        return true;
    }
    btest_sbuf_init(&detail, ctx && ctx->runner ? ctx->runner->alloc : NULL);
    if (opt_msg && opt_msg[0] != '\0') {
        btest_sbuf_printf(&detail, "condition (%s) evaluated to false: %s",
                          expr_str ? expr_str : "false", opt_msg);
    } else {
        btest_sbuf_printf(&detail, "condition (%s) evaluated to false",
                          expr_str ? expr_str : "false");
    }
    btest_record_failure(
        ctx, file, line, is_fatal, 0, expr_str, detail.data ? detail.data : "check failed");
    btest_sbuf_destroy(&detail);
    if (is_fatal) btest_abort_case_now(ctx);
    return false;
}

BTEST_API bool btest_assert_cmp_i64(
    btest_ctx_t   *ctx,
    btest_cmp_op_t op,
    int64_t        lhs,
    int64_t        rhs,
    const char    *lhs_expr,
    const char    *rhs_expr,
    const char    *file,
    int            line,
    bool           is_fatal)
{
    bool ok = false;
    btest_alloc_t *a;
    btest_sbuf_t expr_sb;
    btest_sbuf_t detail_sb;

    switch (op) {
        case BTEST_CMP_EQ: ok = (lhs == rhs); break;
        case BTEST_CMP_NE: ok = (lhs != rhs); break;
        case BTEST_CMP_LT: ok = (lhs <  rhs); break;
        case BTEST_CMP_LE: ok = (lhs <= rhs); break;
        case BTEST_CMP_GT: ok = (lhs >  rhs); break;
        case BTEST_CMP_GE: ok = (lhs >= rhs); break;
    }
    if (ok) {
        btest_record_check_pass(ctx);
        return true;
    }

    a = (ctx && ctx->runner) ? ctx->runner->alloc : NULL;
    btest_sbuf_init(&expr_sb, a);
    btest_sbuf_init(&detail_sb, a);
    btest_sbuf_printf(&expr_sb, "%s %s %s", lhs_expr, btest_cmp_op_str(op), rhs_expr);
    btest_sbuf_printf(&detail_sb, "failed (%" PRId64 " %s %" PRId64 ") [lhs=%s, rhs=%s]",
                      lhs, btest_cmp_op_str(op), rhs, lhs_expr, rhs_expr);
    btest_record_failure(
        ctx, file, line, is_fatal, 0,
        expr_sb.data ? expr_sb.data : "",
        detail_sb.data ? detail_sb.data : "");
    btest_sbuf_destroy(&expr_sb);
    btest_sbuf_destroy(&detail_sb);
    if (is_fatal) btest_abort_case_now(ctx);
    return false;
}

BTEST_API bool btest_assert_cmp_u64(
    btest_ctx_t   *ctx,
    btest_cmp_op_t op,
    uint64_t       lhs,
    uint64_t       rhs,
    const char    *lhs_expr,
    const char    *rhs_expr,
    const char    *file,
    int            line,
    bool           is_fatal)
{
    bool ok = false;
    btest_alloc_t *a;
    btest_sbuf_t expr_sb;
    btest_sbuf_t detail_sb;

    switch (op) {
        case BTEST_CMP_EQ: ok = (lhs == rhs); break;
        case BTEST_CMP_NE: ok = (lhs != rhs); break;
        case BTEST_CMP_LT: ok = (lhs <  rhs); break;
        case BTEST_CMP_LE: ok = (lhs <= rhs); break;
        case BTEST_CMP_GT: ok = (lhs >  rhs); break;
        case BTEST_CMP_GE: ok = (lhs >= rhs); break;
    }
    if (ok) {
        btest_record_check_pass(ctx);
        return true;
    }

    a = (ctx && ctx->runner) ? ctx->runner->alloc : NULL;
    btest_sbuf_init(&expr_sb, a);
    btest_sbuf_init(&detail_sb, a);
    btest_sbuf_printf(&expr_sb, "%s %s %s", lhs_expr, btest_cmp_op_str(op), rhs_expr);
    btest_sbuf_printf(
        &detail_sb,
        "failed (%" PRIu64 " [0x%" PRIx64 "] %s %" PRIu64 " [0x%" PRIx64 "]) [lhs=%s, rhs=%s]",
        lhs, lhs, btest_cmp_op_str(op), rhs, rhs, lhs_expr, rhs_expr);
    btest_record_failure(
        ctx, file, line, is_fatal, 0,
        expr_sb.data ? expr_sb.data : "",
        detail_sb.data ? detail_sb.data : "");
    btest_sbuf_destroy(&expr_sb);
    btest_sbuf_destroy(&detail_sb);
    if (is_fatal) btest_abort_case_now(ctx);
    return false;
}

BTEST_API bool btest_assert_cmp_ptr(
    btest_ctx_t   *ctx,
    btest_cmp_op_t op,
    uintptr_t      lhs_addr,
    uintptr_t      rhs_addr,
    const char    *lhs_expr,
    const char    *rhs_expr,
    const char    *file,
    int            line,
    bool           is_fatal)
{
    bool ok = (op == BTEST_CMP_EQ) ? (lhs_addr == rhs_addr) : (lhs_addr != rhs_addr);
    btest_alloc_t *a;
    btest_sbuf_t expr_sb;
    btest_sbuf_t detail_sb;

    if (ok) {
        btest_record_check_pass(ctx);
        return true;
    }

    a = (ctx && ctx->runner) ? ctx->runner->alloc : NULL;
    btest_sbuf_init(&expr_sb, a);
    btest_sbuf_init(&detail_sb, a);
    btest_sbuf_printf(&expr_sb, "%s %s %s", lhs_expr, btest_cmp_op_str(op), rhs_expr);
    btest_sbuf_printf(&detail_sb, "pointer check failed (0x%" PRIxPTR " %s 0x%" PRIxPTR ")",
                      lhs_addr, btest_cmp_op_str(op), rhs_addr);
    btest_record_failure(
        ctx, file, line, is_fatal, 0,
        expr_sb.data ? expr_sb.data : "",
        detail_sb.data ? detail_sb.data : "");
    btest_sbuf_destroy(&expr_sb);
    btest_sbuf_destroy(&detail_sb);
    if (is_fatal) btest_abort_case_now(ctx);
    return false;
}

BTEST_API bool btest_assert_eq_str(
    btest_ctx_t *ctx,
    bool         expect_equal,
    const char  *actual,
    const char  *expected,
    const char  *actual_expr,
    const char  *expected_expr,
    const char  *file,
    int          line,
    bool         is_fatal)
{
    bool are_equal;
    bool ok;
    btest_alloc_t *a;
    btest_sbuf_t expr_sb;
    btest_sbuf_t detail_sb;

    if (actual == expected) {
        are_equal = true;
    } else if (!actual || !expected) {
        are_equal = false;
    } else {
        are_equal = (strcmp(actual, expected) == 0);
    }

    ok = expect_equal ? are_equal : !are_equal;
    if (ok) {
        btest_record_check_pass(ctx);
        return true;
    }

    a = (ctx && ctx->runner) ? ctx->runner->alloc : NULL;
    btest_sbuf_init(&expr_sb, a);
    btest_sbuf_init(&detail_sb, a);
    btest_sbuf_printf(&expr_sb, "%s %s %s",
                      actual_expr, expect_equal ? "==" : "!=", expected_expr);
    if (expect_equal) {
        btest_format_strings_diff_into(&detail_sb, expected, actual);
    } else {
        btest_sbuf_printf(&detail_sb, "strings unexpectedly equal: \"%s\"",
                          actual ? actual : "<NULL>");
    }
    btest_record_failure(
        ctx, file, line, is_fatal, 0,
        expr_sb.data ? expr_sb.data : "",
        detail_sb.data ? detail_sb.data : "");
    btest_sbuf_destroy(&expr_sb);
    btest_sbuf_destroy(&detail_sb);
    if (is_fatal) btest_abort_case_now(ctx);
    return false;
}

BTEST_API bool btest_assert_eq_mem(
    btest_ctx_t *ctx,
    const void  *actual,
    const void  *expected,
    size_t       len,
    const char  *actual_expr,
    const char  *expected_expr,
    const char  *file,
    int          line,
    bool         is_fatal)
{
    bool ok;
    btest_alloc_t *a;
    btest_sbuf_t expr_sb;
    btest_sbuf_t detail_sb;

    if (len == 0) {
        ok = true;
    } else if (!actual || !expected) {
        ok = (actual == expected);
    } else {
        ok = (memcmp(actual, expected, len) == 0);
    }

    if (ok) {
        btest_record_check_pass(ctx);
        return true;
    }

    a = (ctx && ctx->runner) ? ctx->runner->alloc : NULL;
    btest_sbuf_init(&expr_sb, a);
    btest_sbuf_init(&detail_sb, a);
    btest_sbuf_printf(&expr_sb, "memcmp(%s, %s, %zu) == 0", actual_expr, expected_expr, len);
    btest_format_bytes_diff_into(&detail_sb, expected, len, actual, len);
    btest_record_failure(
        ctx, file, line, is_fatal, 0,
        expr_sb.data ? expr_sb.data : "",
        detail_sb.data ? detail_sb.data : "");
    btest_sbuf_destroy(&expr_sb);
    btest_sbuf_destroy(&detail_sb);
    if (is_fatal) btest_abort_case_now(ctx);
    return false;
}

BTEST_API bool btest_assert_close_f64(
    btest_ctx_t *ctx,
    double       lhs,
    double       rhs,
    double       rel_tol,
    const char  *lhs_expr,
    const char  *rhs_expr,
    const char  *file,
    int          line,
    bool         is_fatal)
{
    btest_alloc_t *a;
    btest_sbuf_t expr_sb;
    btest_sbuf_t detail_sb;
    double abs_diff;

    if (btest_float_close_rel(lhs, rhs, rel_tol)) {
        btest_record_check_pass(ctx);
        return true;
    }

    a = (ctx && ctx->runner) ? ctx->runner->alloc : NULL;
    btest_sbuf_init(&expr_sb, a);
    btest_sbuf_init(&detail_sb, a);
    abs_diff = fabs(lhs - rhs);
    btest_sbuf_printf(&expr_sb, "close_rel(%s, %s, %.3e)", lhs_expr, rhs_expr, rel_tol);
    btest_sbuf_printf(
        &detail_sb,
        "float relative tolerance failed: %.17g vs %.17g (|diff|=%.17g, rel_tol=%.17g)",
        lhs, rhs, abs_diff, rel_tol);
    btest_record_failure(
        ctx, file, line, is_fatal, 0,
        expr_sb.data ? expr_sb.data : "",
        detail_sb.data ? detail_sb.data : "");
    btest_sbuf_destroy(&expr_sb);
    btest_sbuf_destroy(&detail_sb);
    if (is_fatal) btest_abort_case_now(ctx);
    return false;
}

BTEST_API bool btest_assert_small_f64(
    btest_ctx_t *ctx,
    double       val,
    double       abs_tol,
    const char  *val_expr,
    const char  *file,
    int          line,
    bool         is_fatal)
{
    btest_alloc_t *a;
    btest_sbuf_t expr_sb;
    btest_sbuf_t detail_sb;

    if (btest_float_small(val, abs_tol)) {
        btest_record_check_pass(ctx);
        return true;
    }

    a = (ctx && ctx->runner) ? ctx->runner->alloc : NULL;
    btest_sbuf_init(&expr_sb, a);
    btest_sbuf_init(&detail_sb, a);
    btest_sbuf_printf(&expr_sb, "|%s| <= %.3e", val_expr, abs_tol);
    btest_sbuf_printf(
        &detail_sb,
        "float smallness check failed: |%.17g| > %.17g", val, abs_tol);
    btest_record_failure(
        ctx, file, line, is_fatal, 0,
        expr_sb.data ? expr_sb.data : "",
        detail_sb.data ? detail_sb.data : "");
    btest_sbuf_destroy(&expr_sb);
    btest_sbuf_destroy(&detail_sb);
    if (is_fatal) btest_abort_case_now(ctx);
    return false;
}

BTEST_API bool btest_assert_ulp_f64(
    btest_ctx_t *ctx,
    double       lhs,
    double       rhs,
    uint64_t     max_ulps,
    const char  *lhs_expr,
    const char  *rhs_expr,
    const char  *file,
    int          line,
    bool         is_fatal)
{
    uint64_t dist = btest_float_ulp_dist(lhs, rhs);
    btest_alloc_t *a;
    btest_sbuf_t expr_sb;
    btest_sbuf_t detail_sb;

    if (dist <= max_ulps && dist != UINT64_MAX) {
        btest_record_check_pass(ctx);
        return true;
    }

    a = (ctx && ctx->runner) ? ctx->runner->alloc : NULL;
    btest_sbuf_init(&expr_sb, a);
    btest_sbuf_init(&detail_sb, a);
    btest_sbuf_printf(&expr_sb, "ulp_dist(%s, %s) <= %" PRIu64, lhs_expr, rhs_expr, max_ulps);
    if (dist == UINT64_MAX) {
        btest_sbuf_printf(
            &detail_sb,
            "float ULP check failed: %.17g vs %.17g (unordered/infinite, max_ulps=%" PRIu64 ")",
            lhs, rhs, max_ulps);
    } else {
        btest_sbuf_printf(
            &detail_sb,
            "float ULP check failed: %.17g vs %.17g (ulp_dist=%" PRIu64 " > max_ulps=%" PRIu64 ")",
            lhs, rhs, dist, max_ulps);
    }
    btest_record_failure(
        ctx, file, line, is_fatal, 0,
        expr_sb.data ? expr_sb.data : "",
        detail_sb.data ? detail_sb.data : "");
    btest_sbuf_destroy(&expr_sb);
    btest_sbuf_destroy(&detail_sb);
    if (is_fatal) btest_abort_case_now(ctx);
    return false;
}
/* --- End btest_assert_diff.c --- */

/* --- Begin btest_prop_bench.c --- */
/*
 * btest_prop_bench.c - Property/fuzz runner with automatic draw-tape shrinking
 *                      and monotonic nanosecond micro-benchmark harness
 */


/* =========================================================================
 * 1. Property / Fuzz Runner with Automatic Counterexample Shrinking
 * ========================================================================= */
typedef enum btest_draw_kind {
    BTEST_DRAW_I64   = 0,
    BTEST_DRAW_U64   = 1,
    BTEST_DRAW_F64   = 2,
    BTEST_DRAW_BYTES = 3,
    BTEST_DRAW_ASCII = 4
} btest_draw_kind_t;

typedef struct btest_draw_item {
    btest_draw_kind_t kind;
    uint64_t          code;      /* Shrunk toward 0 -> simplest domain value */
    int64_t           i64_lo;
    int64_t           i64_hi;
    uint64_t          u64_lo;
    uint64_t          u64_hi;
    double            f64_lo;
    double            f64_hi;
    uint8_t          *buf;
    size_t            buf_len;
    size_t            buf_cap;
} btest_draw_item_t;

struct btest_gen {
    btest_alloc_t     *alloc;
    uint64_t           prng_state;
    bool               replay_mode;
    btest_draw_item_t *items;
    size_t             num_items;
    size_t             cap_items;
    size_t             cursor;
    bool               oom;
};

/* SplitMix64 deterministic 64-bit PRNG */
static uint64_t btest_prng_next(uint64_t *state) {
    uint64_t z = (*state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30u)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27u)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31u);
}

static uint64_t btest_prng_uniform(uint64_t *state, uint64_t max_inclusive) {
    uint64_t bound;
    uint64_t threshold;
    if (max_inclusive == UINT64_MAX) {
        return btest_prng_next(state);
    }
    if (max_inclusive == 0u) {
        return 0u;
    }
    bound     = max_inclusive + 1u;
    threshold = (0u - bound) % bound;
    for (;;) {
        uint64_t r = btest_prng_next(state);
        if (r >= threshold) {
            return r % bound;
        }
    }
}

static void btest_draw_item_free(btest_alloc_t *a, btest_draw_item_t *it) {
    if (it->buf) {
        btest_free_mem(a, it->buf, it->buf_cap);
        it->buf     = NULL;
        it->buf_len = 0;
        it->buf_cap = 0;
    }
}

static void btest_gen_clear_items(btest_gen_t *gen) {
    size_t i;
    for (i = 0; i < gen->num_items; ++i) {
        btest_draw_item_free(gen->alloc, &gen->items[i]);
    }
    gen->num_items = 0;
    gen->cursor    = 0;
}

static void btest_gen_destroy(btest_gen_t *gen) {
    btest_gen_clear_items(gen);
    if (gen->items) {
        btest_free_mem(gen->alloc, gen->items, gen->cap_items * sizeof(btest_draw_item_t));
        gen->items     = NULL;
        gen->cap_items = 0;
    }
}

static btest_draw_item_t *btest_gen_push_item(btest_gen_t *gen, btest_draw_kind_t kind) {
    btest_draw_item_t *it;
    if (gen->oom) return NULL;
    if (gen->num_items >= gen->cap_items) {
        size_t ncap = (gen->cap_items == 0) ? 16u : (gen->cap_items * 2u);
        btest_draw_item_t *ni = (btest_draw_item_t *)btest_alloc_mem(
            gen->alloc, ncap * sizeof(btest_draw_item_t));
        if (!ni) {
            gen->oom = true;
            return NULL;
        }
        memset(ni, 0, ncap * sizeof(btest_draw_item_t));
        if (gen->items) {
            if (gen->num_items > 0) {
                memcpy(ni, gen->items, gen->num_items * sizeof(btest_draw_item_t));
            }
            btest_free_mem(gen->alloc, gen->items, gen->cap_items * sizeof(btest_draw_item_t));
        }
        gen->items     = ni;
        gen->cap_items = ncap;
    }
    it = &gen->items[gen->num_items++];
    memset(it, 0, sizeof(*it));
    it->kind = kind;
    return it;
}

static btest_draw_item_t *btest_gen_clone_items(
    btest_alloc_t           *a,
    const btest_draw_item_t *src,
    size_t                   count,
    bool                    *out_ok)
{
    size_t i;
    btest_draw_item_t *dst;
    if (count == 0) {
        *out_ok = true;
        return NULL;
    }
    dst = (btest_draw_item_t *)btest_alloc_mem(a, count * sizeof(btest_draw_item_t));
    if (!dst) {
        *out_ok = false;
        return NULL;
    }
    memset(dst, 0, count * sizeof(btest_draw_item_t));
    for (i = 0; i < count; ++i) {
        dst[i]         = src[i];
        dst[i].buf     = NULL;
        dst[i].buf_cap = 0;
        if (src[i].buf && src[i].buf_len > 0) {
            dst[i].buf = (uint8_t *)btest_alloc_mem(a, src[i].buf_len);
            if (!dst[i].buf) {
                size_t j;
                for (j = 0; j < i; ++j) btest_draw_item_free(a, &dst[j]);
                btest_free_mem(a, dst, count * sizeof(btest_draw_item_t));
                *out_ok = false;
                return NULL;
            }
            memcpy(dst[i].buf, src[i].buf, src[i].buf_len);
            dst[i].buf_cap = src[i].buf_len;
        }
    }
    *out_ok = true;
    return dst;
}

static void btest_free_cloned_items(btest_alloc_t *a, btest_draw_item_t *arr, size_t count) {
    size_t i;
    if (!arr) return;
    for (i = 0; i < count; ++i) btest_draw_item_free(a, &arr[i]);
    btest_free_mem(a, arr, count * sizeof(btest_draw_item_t));
}

/*
 * Bijective signed integer decoding from `code in [0, hi - lo]` such that
 * `code == 0` maps to the value in `[lo, hi]` closest to `0`, and decreasing
 * `code` shrinks `|val|` monotonically toward `0` (preferring `+k` over `-k`).
 */
static uint64_t btest_i64_span(int64_t lo, int64_t hi) {
    uint64_t ulo = (uint64_t)lo;
    uint64_t uhi = (uint64_t)hi;
    return uhi - ulo;
}

static int64_t btest_decode_i64(uint64_t code, int64_t lo, int64_t hi) {
    uint64_t span = btest_i64_span(lo, hi);
    if (span != UINT64_MAX && code > span) {
        code %= (span + 1u);
    }
    if (lo >= 0) {
        return (int64_t)((uint64_t)lo + code);
    }
    if (hi <= 0) {
        return (int64_t)((uint64_t)hi - code);
    }
    /* `lo < 0 && hi > 0`: zig-zag around 0 */
    {
        uint64_t pos_max = (uint64_t)hi;
        uint64_t neg_max = (uint64_t)(-(lo + 1)) + 1u;
        uint64_t m       = (pos_max < neg_max) ? pos_max : neg_max;
        if (code == 0u) return 0;
        if (m < (UINT64_MAX / 2u) && code <= 2u * m) {
            if ((code & 1u) != 0u) {
                return (int64_t)((code + 1u) / 2u);
            }
            return -(int64_t)(code / 2u);
        }
        if (m >= (UINT64_MAX / 2u)) {
            if ((code & 1u) != 0u) {
                return (int64_t)((code >> 1u) + 1u);
            }
            {
                uint64_t half = code >> 1u;
                return -(int64_t)(half - 1u) - 1;
            }
        }
        {
            uint64_t excess = code - 2u * m;
            if (pos_max > neg_max) {
                return (int64_t)(m + excess);
            }
            {
                uint64_t mag = m + excess;
                return -(int64_t)(mag - 1u) - 1;
            }
        }
    }
}

static uint64_t btest_decode_u64(uint64_t code, uint64_t lo, uint64_t hi) {
    uint64_t span = hi - lo;
    if (span != UINT64_MAX && code > span) {
        code %= (span + 1u);
    }
    return lo + code;
}

#define BTEST_F64_MAX_CODE ((uint64_t)1000000000000ULL)

static double btest_decode_f64(uint64_t code, double lo, double hi) {
    double anchor;
    double frac;

    if (lo >= hi) return lo;
    if (code > BTEST_F64_MAX_CODE) code %= (BTEST_F64_MAX_CODE + 1u);
    if (code == 0u) {
        if (lo <= 0.0 && hi >= 0.0) return 0.0;
        return (lo > 0.0) ? lo : hi;
    }

    if (lo < 0.0 && hi > 0.0) {
        bool go_pos = ((code & 1u) != 0u);
        uint64_t half = (code + 1u) / 2u;
        frac = (double)half / (double)(BTEST_F64_MAX_CODE / 2u);
        if (frac > 1.0) frac = 1.0;
        return go_pos ? (frac * hi) : (frac * lo);
    }

    anchor = (lo >= 0.0) ? lo : hi;
    frac   = (double)code / (double)BTEST_F64_MAX_CODE;
    if (lo >= 0.0) {
        return anchor + frac * (hi - lo);
    }
    return anchor - frac * (hi - lo);
}

BTEST_API int64_t btest_gen_i64_range(btest_gen_t *gen, int64_t lo, int64_t hi) {
    uint64_t span;
    uint64_t code;
    btest_draw_item_t *it;

    if (!gen) return lo;
    if (lo > hi) {
        int64_t tmp = lo;
        lo = hi;
        hi = tmp;
    }
    span = btest_i64_span(lo, hi);

    if (gen->replay_mode && gen->cursor < gen->num_items &&
        gen->items[gen->cursor].kind == BTEST_DRAW_I64)
    {
        it = &gen->items[gen->cursor++];
        it->i64_lo = lo;
        it->i64_hi = hi;
        return btest_decode_i64(it->code, lo, hi);
    }

    code = btest_prng_uniform(&gen->prng_state, span);
    it   = btest_gen_push_item(gen, BTEST_DRAW_I64);
    if (it) {
        it->code   = code;
        it->i64_lo = lo;
        it->i64_hi = hi;
    }
    gen->cursor = gen->num_items;
    return btest_decode_i64(code, lo, hi);
}

BTEST_API uint64_t btest_gen_u64_range(btest_gen_t *gen, uint64_t lo, uint64_t hi) {
    uint64_t span;
    uint64_t code;
    btest_draw_item_t *it;

    if (!gen) return lo;
    if (lo > hi) {
        uint64_t tmp = lo;
        lo = hi;
        hi = tmp;
    }
    span = hi - lo;

    if (gen->replay_mode && gen->cursor < gen->num_items &&
        gen->items[gen->cursor].kind == BTEST_DRAW_U64)
    {
        it = &gen->items[gen->cursor++];
        it->u64_lo = lo;
        it->u64_hi = hi;
        return btest_decode_u64(it->code, lo, hi);
    }

    code = btest_prng_uniform(&gen->prng_state, span);
    it   = btest_gen_push_item(gen, BTEST_DRAW_U64);
    if (it) {
        it->code   = code;
        it->u64_lo = lo;
        it->u64_hi = hi;
    }
    gen->cursor = gen->num_items;
    return btest_decode_u64(code, lo, hi);
}

BTEST_API double btest_gen_f64_range(btest_gen_t *gen, double lo, double hi) {
    uint64_t code;
    btest_draw_item_t *it;

    if (!gen) return lo;
    if (lo > hi) {
        double tmp = lo;
        lo = hi;
        hi = tmp;
    }

    if (gen->replay_mode && gen->cursor < gen->num_items &&
        gen->items[gen->cursor].kind == BTEST_DRAW_F64)
    {
        it = &gen->items[gen->cursor++];
        it->f64_lo = lo;
        it->f64_hi = hi;
        return btest_decode_f64(it->code, lo, hi);
    }

    code = btest_prng_uniform(&gen->prng_state, BTEST_F64_MAX_CODE);
    it   = btest_gen_push_item(gen, BTEST_DRAW_F64);
    if (it) {
        it->code   = code;
        it->f64_lo = lo;
        it->f64_hi = hi;
    }
    gen->cursor = gen->num_items;
    return btest_decode_f64(code, lo, hi);
}

BTEST_API bool btest_gen_bool(btest_gen_t *gen) {
    return btest_gen_u64_range(gen, 0u, 1u) != 0u;
}

BTEST_API size_t btest_gen_bytes(btest_gen_t *gen, uint8_t *out_buf, size_t max_len) {
    size_t len;
    size_t i;
    btest_draw_item_t *it;

    if (!gen || (!out_buf && max_len > 0)) return 0u;

    if (gen->replay_mode && gen->cursor < gen->num_items &&
        gen->items[gen->cursor].kind == BTEST_DRAW_BYTES)
    {
        it  = &gen->items[gen->cursor++];
        len = (it->buf_len <= max_len) ? it->buf_len : max_len;
        if (len > 0 && out_buf && it->buf) {
            memcpy(out_buf, it->buf, len);
        }
        return len;
    }

    len = (size_t)btest_prng_uniform(&gen->prng_state, (uint64_t)max_len);
    it  = btest_gen_push_item(gen, BTEST_DRAW_BYTES);
    if (!it) return 0u;

    if (len > 0) {
        it->buf = (uint8_t *)btest_alloc_mem(gen->alloc, len);
        if (!it->buf) {
            gen->oom = true;
            return 0u;
        }
        it->buf_len = len;
        it->buf_cap = len;
        for (i = 0; i < len; ++i) {
            it->buf[i] = (uint8_t)btest_prng_uniform(&gen->prng_state, 255u);
        }
        memcpy(out_buf, it->buf, len);
    }
    gen->cursor = gen->num_items;
    return len;
}

BTEST_API size_t btest_gen_ascii_str(btest_gen_t *gen, char *out_buf, size_t max_len) {
    size_t len;
    size_t i;
    btest_draw_item_t *it;

    if (!gen || !out_buf) return 0u;

    if (gen->replay_mode && gen->cursor < gen->num_items &&
        gen->items[gen->cursor].kind == BTEST_DRAW_ASCII)
    {
        it  = &gen->items[gen->cursor++];
        len = (it->buf_len <= max_len) ? it->buf_len : max_len;
        if (len > 0 && it->buf) {
            memcpy(out_buf, it->buf, len);
        }
        out_buf[len] = '\0';
        return len;
    }

    len = (size_t)btest_prng_uniform(&gen->prng_state, (uint64_t)max_len);
    it  = btest_gen_push_item(gen, BTEST_DRAW_ASCII);
    if (!it) {
        out_buf[0] = '\0';
        return 0u;
    }

    if (len > 0) {
        it->buf = (uint8_t *)btest_alloc_mem(gen->alloc, len);
        if (!it->buf) {
            gen->oom   = true;
            out_buf[0] = '\0';
            return 0u;
        }
        it->buf_len = len;
        it->buf_cap = len;
        for (i = 0; i < len; ++i) {
            /* Printable ASCII 0x20 .. 0x7E */
            it->buf[i] = (uint8_t)(0x20u + btest_prng_uniform(&gen->prng_state, 0x7Eu - 0x20u));
        }
        memcpy(out_buf, it->buf, len);
    }
    out_buf[len] = '\0';
    gen->cursor  = gen->num_items;
    return len;
}

static void btest_format_counterexample(
    const btest_draw_item_t *items,
    size_t                   count,
    char                    *out_buf,
    size_t                   buf_cap)
{
    btest_sbuf_t sb;
    size_t i;

    if (!out_buf || buf_cap == 0) return;
    btest_sbuf_init(&sb, NULL);
    btest_sbuf_append_char(&sb, '(');
    for (i = 0; i < count; ++i) {
        const btest_draw_item_t *it = &items[i];
        if (i > 0) btest_sbuf_append_str(&sb, ", ");
        switch (it->kind) {
            case BTEST_DRAW_I64:
                btest_sbuf_printf(&sb, "i64=%" PRId64,
                                  btest_decode_i64(it->code, it->i64_lo, it->i64_hi));
                break;
            case BTEST_DRAW_U64:
                btest_sbuf_printf(&sb, "u64=%" PRIu64,
                                  btest_decode_u64(it->code, it->u64_lo, it->u64_hi));
                break;
            case BTEST_DRAW_F64:
                btest_sbuf_printf(&sb, "f64=%.8g",
                                  btest_decode_f64(it->code, it->f64_lo, it->f64_hi));
                break;
            case BTEST_DRAW_BYTES: {
                size_t j;
                size_t show = (it->buf_len > 16u) ? 16u : it->buf_len;
                btest_sbuf_printf(&sb, "bytes[%zu]=0x", it->buf_len);
                for (j = 0; j < show; ++j) {
                    btest_sbuf_printf(&sb, "%02X", (unsigned int)it->buf[j]);
                }
                if (it->buf_len > show) btest_sbuf_append_str(&sb, "...");
                break;
            }
            case BTEST_DRAW_ASCII: {
                size_t j;
                size_t show = (it->buf_len > 32u) ? 32u : it->buf_len;
                btest_sbuf_printf(&sb, "str[%zu]=\"", it->buf_len);
                for (j = 0; j < show; ++j) {
                    char c = (char)it->buf[j];
                    if (c == '"' || c == '\\') btest_sbuf_append_char(&sb, '\\');
                    btest_sbuf_append_char(&sb, c);
                }
                if (it->buf_len > show) btest_sbuf_append_str(&sb, "...");
                btest_sbuf_append_char(&sb, '"');
                break;
            }
        }
    }
    btest_sbuf_append_char(&sb, ')');
    (void)btest_sbuf_emit(&sb, NULL, out_buf, buf_cap, NULL);
    btest_sbuf_destroy(&sb);
}

static bool btest_replay_fails(
    btest_gen_t       *gen,
    btest_draw_item_t *candidate_items,
    size_t             candidate_count,
    uint64_t           seed,
    btest_prop_fn      prop_fn,
    void              *user_ctx,
    uint32_t          *io_steps,
    uint32_t           max_steps)
{
    bool prop_ok;
    if (*io_steps >= max_steps) return false;
    (*io_steps)++;

    btest_gen_destroy(gen);
    {
        bool ok = false;
        gen->items = btest_gen_clone_items(gen->alloc, candidate_items, candidate_count, &ok);
        if (!ok) return false;
        gen->num_items = candidate_count;
        gen->cap_items = candidate_count;
    }
    gen->replay_mode = true;
    gen->cursor      = 0;
    gen->prng_state  = seed;

    prop_ok = prop_fn(gen, user_ctx);
    return !prop_ok;
}

BTEST_API btest_err_t btest_prop_run(
    const btest_prop_config_t *cfg,
    btest_prop_fn              prop_fn,
    void                      *user_ctx,
    btest_prop_result_t       *out_result)
{
    uint32_t num_trials;
    uint32_t max_shrink;
    uint64_t base_seed;
    btest_alloc_t *a;
    btest_gen_t gen;
    uint32_t trial;

    if (!prop_fn || !out_result) return BTEST_ERR_INVALID_ARG;
    memset(out_result, 0, sizeof(*out_result));

    num_trials = (cfg && cfg->num_trials > 0) ? cfg->num_trials : 100u;
    max_shrink = (cfg && cfg->max_shrink_steps > 0) ? cfg->max_shrink_steps : 500u;
    base_seed  = (cfg && cfg->seed != 0) ? cfg->seed : BTEST_DEFAULT_SEED;
    a          = btest_resolve_alloc(cfg ? cfg->alloc : NULL);

    memset(&gen, 0, sizeof(gen));
    gen.alloc = a;

    for (trial = 0; trial < num_trials; ++trial) {
        uint64_t trial_seed = base_seed ^ ((uint64_t)(trial + 1u) * 0x9E3779B97F4A7C15ULL);
        bool ok;

        btest_gen_clear_items(&gen);
        gen.replay_mode = false;
        gen.prng_state  = trial_seed;

        ok = prop_fn(&gen, user_ctx);
        if (gen.oom) {
            btest_gen_destroy(&gen);
            return BTEST_ERR_OOM;
        }
        out_result->trials_run = trial + 1u;

        if (!ok) {
            bool clone_ok = false;
            size_t best_count = gen.num_items;
            btest_draw_item_t *best = btest_gen_clone_items(a, gen.items, best_count, &clone_ok);
            uint32_t steps = 0;
            uint32_t shrinks = 0;
            bool improved = true;

            if (!clone_ok) {
                btest_gen_destroy(&gen);
                return BTEST_ERR_OOM;
            }

            out_result->passed       = false;
            out_result->failed_trial = trial;
            out_result->failing_seed = trial_seed;
            btest_format_counterexample(
                best, best_count,
                out_result->original_counterexample,
                sizeof(out_result->original_counterexample));

            /* Multi-pass coordinate & delta-debugging shrinker */
            while (improved && steps < max_shrink) {
                size_t idx;
                improved = false;

                for (idx = 0; idx < best_count && steps < max_shrink; ++idx) {
                    btest_draw_item_t *it = &best[idx];

                    if (it->kind == BTEST_DRAW_I64 ||
                        it->kind == BTEST_DRAW_U64 ||
                        it->kind == BTEST_DRAW_F64)
                    {
                        uint64_t orig_code = it->code;
                        if (orig_code == 0u) continue;

                        /* Try 0 immediately first */
                        it->code = 0u;
                        if (btest_replay_fails(
                                &gen, best, best_count, trial_seed,
                                prop_fn, user_ctx, &steps, max_shrink))
                        {
                            shrinks++;
                            improved = true;
                            continue;
                        }
                        it->code = orig_code;

                        /* Binary search in [1, orig_code) for minimal failing code */
                        {
                            uint64_t lo_c = 1u;
                            uint64_t hi_c = orig_code;
                            while (lo_c < hi_c && steps < max_shrink) {
                                uint64_t mid = lo_c + (hi_c - lo_c) / 2u;
                                it->code = mid;
                                if (btest_replay_fails(
                                        &gen, best, best_count, trial_seed,
                                        prop_fn, user_ctx, &steps, max_shrink))
                                {
                                    orig_code = mid;
                                    hi_c      = mid;
                                    shrinks++;
                                    improved  = true;
                                } else {
                                    lo_c = mid + 1u;
                                }
                            }
                            it->code = orig_code;
                        }
                    } else if (it->kind == BTEST_DRAW_BYTES || it->kind == BTEST_DRAW_ASCII) {
                        /* 1. Chunk deletion (ddmin style: empty, halves, quarters, single elements) */
                        if (it->buf_len > 0 && it->buf != NULL) {
                            size_t saved_len = it->buf_len;
                            uint8_t *saved = (uint8_t *)btest_alloc_mem(a, saved_len);
                            if (!saved) {
                                btest_free_cloned_items(a, best, best_count);
                                btest_gen_destroy(&gen);
                                return BTEST_ERR_OOM;
                            }
                            memcpy(saved, it->buf, saved_len);

                            /* Try empty buffer first */
                            it->buf_len = 0;
                            if (btest_replay_fails(
                                    &gen, best, best_count, trial_seed,
                                    prop_fn, user_ctx, &steps, max_shrink))
                            {
                                btest_free_mem(a, saved, saved_len);
                                shrinks++;
                                improved = true;
                                continue;
                            }
                            memcpy(it->buf, saved, saved_len);
                            it->buf_len = saved_len;

                            /* Delete chunks of decreasing size */
                            {
                                size_t chunk = (it->buf_len + 1u) / 2u;
                                while (chunk >= 1u && it->buf_len > 0 && steps < max_shrink) {
                                    size_t pos = 0;
                                    while (pos < it->buf_len && steps < max_shrink) {
                                        size_t rem = (pos + chunk <= it->buf_len)
                                                   ? chunk : (it->buf_len - pos);
                                        size_t cur_len = it->buf_len;
                                        memcpy(saved, it->buf, cur_len);
                                        if (pos + rem < cur_len) {
                                            memmove(it->buf + pos,
                                                    it->buf + pos + rem,
                                                    cur_len - (pos + rem));
                                        }
                                        it->buf_len = cur_len - rem;
                                        if (btest_replay_fails(
                                                &gen, best, best_count, trial_seed,
                                                prop_fn, user_ctx, &steps, max_shrink))
                                        {
                                            shrinks++;
                                            improved = true;
                                        } else {
                                            memcpy(it->buf, saved, cur_len);
                                            it->buf_len = cur_len;
                                            pos += chunk;
                                        }
                                    }
                                    if (chunk == 1u) break;
                                    chunk /= 2u;
                                }
                            }
                            btest_free_mem(a, saved, saved_len);
                        }

                        /* 2. Shrink individual byte/character values toward target ('a' or 0x00) */
                        {
                            uint8_t target = (it->kind == BTEST_DRAW_ASCII) ? (uint8_t)'a' : 0u;
                            size_t b_idx;
                            for (b_idx = 0; b_idx < it->buf_len && steps < max_shrink; ++b_idx) {
                                uint8_t orig_b = it->buf[b_idx];
                                if (orig_b == target) continue;
                                it->buf[b_idx] = target;
                                if (btest_replay_fails(
                                        &gen, best, best_count, trial_seed,
                                        prop_fn, user_ctx, &steps, max_shrink))
                                {
                                    shrinks++;
                                    improved = true;
                                } else {
                                    it->buf[b_idx] = orig_b;
                                }
                            }
                        }
                    }
                }
            }

            out_result->shrink_steps_used  = steps;
            out_result->successful_shrinks = shrinks;
            btest_format_counterexample(
                best, best_count,
                out_result->shrunk_counterexample,
                sizeof(out_result->shrunk_counterexample));

            btest_free_cloned_items(a, best, best_count);
            btest_gen_destroy(&gen);
            return BTEST_OK;
        }
    }

    out_result->passed = true;
    btest_gen_destroy(&gen);
    return BTEST_OK;
}

BTEST_API bool btest_assert_prop(
    btest_ctx_t               *ctx,
    const btest_prop_config_t *cfg,
    btest_prop_fn              prop_fn,
    void                      *user_ctx,
    const char                *prop_expr,
    const char                *file,
    int                        line,
    bool                       is_fatal)
{
    btest_prop_config_t eff_cfg;
    btest_prop_result_t res;
    btest_err_t err;
    btest_sbuf_t detail;

    memset(&eff_cfg, 0, sizeof(eff_cfg));
    if (cfg) eff_cfg = *cfg;
    if (eff_cfg.seed == 0 && ctx && ctx->runner) {
        eff_cfg.seed = ctx->runner->random_seed;
    }
    if (!eff_cfg.alloc && ctx && ctx->runner) {
        eff_cfg.alloc = ctx->runner->alloc;
    }

    err = btest_prop_run(&eff_cfg, prop_fn, user_ctx, &res);
    if (err == BTEST_OK && res.passed) {
        btest_record_check_pass(ctx);
        return true;
    }

    btest_sbuf_init(&detail, eff_cfg.alloc);
    if (err != BTEST_OK) {
        btest_sbuf_printf(&detail, "property runner error: %s", btest_err_str(err));
    } else {
        btest_sbuf_printf(
            &detail,
            "property failed on trial %u (seed=0x%" PRIx64 ", shrunk %u times in %u steps)\n"
            "  minimal counterexample:  %s\n"
            "  original counterexample: %s",
            res.failed_trial, res.failing_seed,
            res.successful_shrinks, res.shrink_steps_used,
            res.shrunk_counterexample, res.original_counterexample);
    }
    btest_record_failure(
        ctx, file, line, is_fatal, 0, prop_expr,
        detail.data ? detail.data : "property failed");
    btest_sbuf_destroy(&detail);
    if (is_fatal) btest_abort_case_now(ctx);
    return false;
}

/* =========================================================================
 * 2. Monotonic Nanosecond Micro-Benchmark Harness
 * ========================================================================= */
BTEST_API uint64_t btest_clock_monotonic_ns(void) {
    struct timespec ts;
#if defined(CLOCK_MONOTONIC)
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
        return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
    }
#endif
#if defined(TIME_UTC)
    if (timespec_get(&ts, TIME_UTC) == TIME_UTC) {
        return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
    }
#endif
    return (uint64_t)((double)clock() * (1000000000.0 / (double)CLOCKS_PER_SEC));
}

static void btest_sort_f64(double *arr, uint32_t n) {
    uint32_t i;
    for (i = 1u; i < n; ++i) {
        double key = arr[i];
        uint32_t j = i;
        while (j > 0u && arr[j - 1u] > key) {
            arr[j] = arr[j - 1u];
            --j;
        }
        arr[j] = key;
    }
}

#define BTEST_BENCH_MAX_SAMPLES 101u
#define BTEST_BENCH_MIN_SAMPLES  15u

BTEST_API btest_err_t btest_bench_run(
    const char           *name,
    btest_bench_fn        bench_fn,
    void                 *user_ctx,
    uint64_t              warmup_ns,
    uint64_t              target_time_ns,
    size_t                bytes_per_iter,
    btest_bench_result_t *out_res)
{
    double samples[BTEST_BENCH_MAX_SAMPLES];
    uint64_t batch_size = 1u;
    uint64_t warm_elapsed = 0u;
    uint64_t min_batch_ns;
    uint32_t desired_samples;
    uint32_t num_samples = 0u;
    uint64_t total_iters = 0u;
    uint64_t total_ns    = 0u;
    double sum_ns        = 0.0;
    double sum_sq        = 0.0;
    uint32_t s;

    if (!bench_fn || !out_res) return BTEST_ERR_INVALID_ARG;
    memset(out_res, 0, sizeof(*out_res));
    out_res->name = name ? name : "unnamed_bench";

    if (target_time_ns == 0u) {
        target_time_ns = 10000000ULL; /* default 10 ms */
    }

    desired_samples = 31u;
    min_batch_ns    = target_time_ns / (uint64_t)desired_samples;
    if (min_batch_ns < 5000ULL) {
        min_batch_ns = 5000ULL; /* >= 5 us per sample batch so clock overhead is negligible */
    }
    if (min_batch_ns > target_time_ns && target_time_ns >= 1000ULL) {
        min_batch_ns = target_time_ns;
    }

    /* Phase 1: Warmup & automatic batch-size calibration */
    for (;;) {
        uint64_t i;
        uint64_t t0 = btest_clock_monotonic_ns();
        for (i = 0; i < batch_size; ++i) {
            bench_fn(user_ctx);
        }
        uint64_t dt = btest_clock_monotonic_ns() - t0;
        warm_elapsed += dt;

        if (dt < min_batch_ns && batch_size < (1ULL << 30u)) {
            uint64_t factor = (dt > 0u) ? ((min_batch_ns / dt) + 1u) : 4u;
            if (factor < 2u)  factor = 2u;
            if (factor > 16u) factor = 16u;
            batch_size *= factor;
            if (warm_elapsed >= warmup_ns && dt >= 2000ULL) {
                break;
            }
            continue;
        }
        if (warm_elapsed >= warmup_ns) {
            break;
        }
    }

    /* Phase 2: Timed sample batches */
    while (num_samples < BTEST_BENCH_MAX_SAMPLES) {
        uint64_t i;
        uint64_t t0 = btest_clock_monotonic_ns();
        for (i = 0; i < batch_size; ++i) {
            bench_fn(user_ctx);
        }
        uint64_t dt = btest_clock_monotonic_ns() - t0;
        if (dt == 0u) dt = 1u;

        samples[num_samples++] = (double)dt / (double)batch_size;
        total_iters += batch_size;
        total_ns    += dt;

        if (num_samples >= BTEST_BENCH_MIN_SAMPLES && total_ns >= target_time_ns) {
            break;
        }
    }

    btest_sort_f64(samples, num_samples);

    for (s = 0; s < num_samples; ++s) {
        sum_ns += samples[s];
    }
    out_res->iterations  = total_iters;
    out_res->batch_size  = batch_size;
    out_res->num_samples = num_samples;
    out_res->min_ns      = samples[0];
    if ((num_samples & 1u) != 0u) {
        out_res->median_ns = samples[num_samples / 2u];
    } else {
        out_res->median_ns = 0.5 * (samples[(num_samples / 2u) - 1u] + samples[num_samples / 2u]);
    }
    out_res->mean_ns = sum_ns / (double)num_samples;
    {
        uint32_t p95_idx = (uint32_t)(((uint64_t)(num_samples - 1u) * 95u) / 100u);
        out_res->p95_ns = samples[p95_idx];
    }
    for (s = 0; s < num_samples; ++s) {
        double d = samples[s] - out_res->mean_ns;
        sum_sq += d * d;
    }
    out_res->stddev_ns = (num_samples > 1u)
                       ? sqrt(sum_sq / (double)(num_samples - 1u))
                       : 0.0;

    if (total_ns > 0u) {
        double sec = (double)total_ns * 1e-9;
        out_res->ops_per_sec   = (double)total_iters / sec;
        out_res->bytes_per_sec = out_res->ops_per_sec * (double)bytes_per_iter;
    }
    return BTEST_OK;
}

BTEST_API btest_err_t btest_bench_format(
    const btest_bench_result_t *res,
    char                       *out_buf,
    size_t                      buf_cap,
    size_t                     *out_len)
{
    btest_sbuf_t sb;
    btest_err_t err;

    if (!res || (!out_buf && buf_cap > 0)) return BTEST_ERR_INVALID_ARG;
    btest_sbuf_init(&sb, NULL);
    btest_sbuf_printf(
        &sb,
        "[BENCH] %-24s | iters=%-10" PRIu64 " | min=%8.2f ns | med=%8.2f ns | p95=%8.2f ns | +-%.2f ns | %.2e ops/s",
        res->name ? res->name : "bench",
        res->iterations,
        res->min_ns,
        res->median_ns,
        res->p95_ns,
        res->stddev_ns,
        res->ops_per_sec);
    if (res->bytes_per_sec > 0.0) {
        btest_sbuf_printf(&sb, " | %.2f MB/s", res->bytes_per_sec / (1024.0 * 1024.0));
    }
    err = btest_sbuf_emit(&sb, NULL, out_buf, buf_cap, out_len);
    btest_sbuf_destroy(&sb);
    return err;
}
/* --- End btest_prop_bench.c --- */

/* --- Begin btest_report.c --- */
/*
 * btest_report.c - Structured test reporters: Human-Readable (HRF), JUnit XML, and JSON
 */


static const char *btest_status_label_hrf(btest_case_status_t st) {
    switch (st) {
        case BTEST_CASE_PASSED:  return "PASS ";
        case BTEST_CASE_FAILED:  return "FAIL ";
        case BTEST_CASE_CRASHED: return "CRASH";
        case BTEST_CASE_SKIPPED: return "SKIP ";
        default:                 return "UNRUN";
    }
}

static const char *btest_status_label_json(btest_case_status_t st) {
    switch (st) {
        case BTEST_CASE_PASSED:  return "passed";
        case BTEST_CASE_FAILED:  return "failed";
        case BTEST_CASE_CRASHED: return "crashed";
        case BTEST_CASE_SKIPPED: return "skipped";
        default:                 return "not_run";
    }
}

static void btest_append_indented_multiline(btest_sbuf_t *sb, const char *text, const char *indent) {
    const char *p = text ? text : "";
    while (*p != '\0') {
        const char *nl = strchr(p, '\n');
        btest_sbuf_append_str(sb, indent);
        if (nl) {
            btest_sbuf_append_n(sb, p, (size_t)(nl - p) + 1u);
            p = nl + 1u;
        } else {
            btest_sbuf_append_str(sb, p);
            btest_sbuf_append_char(sb, '\n');
            break;
        }
    }
}

/* -------------------------------------------------------------------------
 * 1. Human-Readable Format (`btest_report_hrf`)
 * ------------------------------------------------------------------------- */
BTEST_API btest_err_t btest_report_hrf(
    const btest_runner_t *runner,
    FILE                 *opt_stream,
    char                 *opt_buf,
    size_t                buf_cap,
    size_t               *opt_out_len)
{
    btest_sbuf_t sb;
    btest_err_t err;
    size_t i;
    size_t j;

    if (!runner || (!opt_buf && buf_cap > 0)) return BTEST_ERR_INVALID_ARG;
    btest_sbuf_init(&sb, runner->alloc);

    btest_sbuf_printf(
        &sb,
        "=== btest execution report (%zu registered, %zu executed, %zu skipped) ===\n",
        runner->summary.total_registered,
        runner->summary.cases_run,
        runner->summary.cases_skipped);

    for (i = 0; i < runner->num_cases; ++i) {
        const btest_case_t *tc = &runner->cases[i];
        double dur_ms = (double)tc->duration_ns / 1000000.0;

        if (tc->status == BTEST_CASE_SKIPPED) continue;

        btest_sbuf_printf(
            &sb,
            "[%s] %-36s (%.3f ms, %" PRIu64 " check%s)\n",
            btest_status_label_hrf(tc->status),
            tc->full_name ? tc->full_name : "<unnamed>",
            dur_ms,
            tc->checks_run,
            (tc->checks_run == 1u) ? "" : "s");

        for (j = 0; j < tc->num_failures; ++j) {
            const btest_failure_t *f = &tc->failures[j];
            btest_sbuf_printf(
                &sb,
                "    %s:%d: %s%s%s\n",
                f->file ? f->file : "<unknown>",
                f->line,
                f->is_fatal ? "FATAL" : "ERROR",
                (f->expr && f->expr[0] != '\0') ? " in `" : "",
                (f->expr && f->expr[0] != '\0') ? f->expr : "");
            if (f->expr && f->expr[0] != '\0') {
                /* close backtick on previous line */
                sb.len--;
                btest_sbuf_append_str(&sb, "`\n");
            }
            if (f->detail && f->detail[0] != '\0') {
                btest_append_indented_multiline(&sb, f->detail, "      ");
            }
        }
    }

    btest_sbuf_printf(
        &sb,
        "----------------------------------------------------------------------\n"
        "Summary: %zu passed, %zu failed, %zu crashed, %zu skipped | "
        "Checks: %" PRIu64 " passed, %" PRIu64 " failed | Total: %.3f ms\n",
        runner->summary.cases_passed,
        runner->summary.cases_failed,
        runner->summary.cases_crashed,
        runner->summary.cases_skipped,
        runner->summary.passed_checks,
        runner->summary.failed_checks,
        (double)runner->summary.total_duration_ns / 1000000.0);

    err = btest_sbuf_emit(&sb, opt_stream, opt_buf, buf_cap, opt_out_len);
    btest_sbuf_destroy(&sb);
    return err;
}

/* -------------------------------------------------------------------------
 * 2. JUnit XML Format (`btest_report_junit_xml`)
 * ------------------------------------------------------------------------- */
static void btest_append_xml_escaped(btest_sbuf_t *sb, const char *s, bool is_attr) {
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    while (*p != '\0') {
        unsigned char c = *p++;
        switch (c) {
            case '&':  btest_sbuf_append_str(sb, "&amp;");  break;
            case '<':  btest_sbuf_append_str(sb, "&lt;");   break;
            case '>':  btest_sbuf_append_str(sb, "&gt;");   break;
            case '"':  btest_sbuf_append_str(sb, "&quot;"); break;
            case '\'': btest_sbuf_append_str(sb, "&apos;"); break;
            case '\n':
                if (is_attr) btest_sbuf_append_str(sb, "&#10;");
                else         btest_sbuf_append_char(sb, '\n');
                break;
            case '\r':
                if (is_attr) btest_sbuf_append_str(sb, "&#13;");
                break;
            case '\t':
                if (is_attr) btest_sbuf_append_str(sb, "&#9;");
                else         btest_sbuf_append_char(sb, '\t');
                break;
            default:
                /* Strip invalid XML 1.0 C0 control characters */
                if (c >= 0x20u) {
                    btest_sbuf_append_char(sb, (char)c);
                } else {
                    btest_sbuf_printf(sb, "\\x%02X", (unsigned int)c);
                }
                break;
        }
    }
}

BTEST_API btest_err_t btest_report_junit_xml(
    const btest_runner_t *runner,
    FILE                 *opt_stream,
    char                 *opt_buf,
    size_t                buf_cap,
    size_t               *opt_out_len)
{
    btest_sbuf_t sb;
    btest_err_t err;
    bool *visited = NULL;
    size_t i;
    size_t j;
    size_t k;

    if (!runner || (!opt_buf && buf_cap > 0)) return BTEST_ERR_INVALID_ARG;
    btest_sbuf_init(&sb, runner->alloc);

    if (runner->num_cases > 0) {
        visited = (bool *)btest_alloc_mem(runner->alloc, runner->num_cases * sizeof(bool));
        if (!visited) {
            btest_sbuf_destroy(&sb);
            return BTEST_ERR_OOM;
        }
        memset(visited, 0, runner->num_cases * sizeof(bool));
    }

    btest_sbuf_append_str(&sb, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
    btest_sbuf_printf(
        &sb,
        "<testsuites tests=\"%zu\" failures=\"%zu\" errors=\"%zu\" skipped=\"%zu\" time=\"%.6f\">\n",
        runner->summary.total_registered,
        runner->summary.cases_failed,
        runner->summary.cases_crashed,
        runner->summary.cases_skipped,
        (double)runner->summary.total_duration_ns * 1e-9);

    for (i = 0; i < runner->num_cases; ++i) {
        const char *suite;
        size_t s_tests    = 0;
        size_t s_failures = 0;
        size_t s_errors   = 0;
        size_t s_skipped  = 0;
        uint64_t s_ns     = 0;

        if (visited[i]) continue;
        suite = runner->cases[i].suite_name ? runner->cases[i].suite_name : "default";

        for (j = i; j < runner->num_cases; ++j) {
            const btest_case_t *tc = &runner->cases[j];
            const char *ts = tc->suite_name ? tc->suite_name : "default";
            if (strcmp(suite, ts) != 0) continue;
            s_tests++;
            s_ns += tc->duration_ns;
            if (tc->status == BTEST_CASE_FAILED)       s_failures++;
            else if (tc->status == BTEST_CASE_CRASHED) s_errors++;
            else if (tc->status == BTEST_CASE_SKIPPED) s_skipped++;
        }

        btest_sbuf_append_str(&sb, "  <testsuite name=\"");
        btest_append_xml_escaped(&sb, suite, true);
        btest_sbuf_printf(
            &sb,
            "\" tests=\"%zu\" failures=\"%zu\" errors=\"%zu\" skipped=\"%zu\" time=\"%.6f\">\n",
            s_tests, s_failures, s_errors, s_skipped, (double)s_ns * 1e-9);

        for (j = i; j < runner->num_cases; ++j) {
            const btest_case_t *tc = &runner->cases[j];
            const char *ts = tc->suite_name ? tc->suite_name : "default";
            if (strcmp(suite, ts) != 0) continue;
            visited[j] = true;

            btest_sbuf_append_str(&sb, "    <testcase classname=\"");
            btest_append_xml_escaped(&sb, suite, true);
            btest_sbuf_append_str(&sb, "\" name=\"");
            btest_append_xml_escaped(&sb, tc->case_name, true);
            btest_sbuf_printf(
                &sb, "\" assertions=\"%" PRIu64 "\" time=\"%.6f\"",
                tc->checks_run, (double)tc->duration_ns * 1e-9);

            if (tc->status == BTEST_CASE_PASSED || tc->status == BTEST_CASE_NOT_RUN) {
                btest_sbuf_append_str(&sb, "/>\n");
                continue;
            }

            btest_sbuf_append_str(&sb, ">\n");
            if (tc->status == BTEST_CASE_SKIPPED) {
                btest_sbuf_append_str(&sb, "      <skipped/>\n");
            }
            for (k = 0; k < tc->num_failures; ++k) {
                const btest_failure_t *f = &tc->failures[k];
                const char *tag = (f->signal_num > 0 && tc->status == BTEST_CASE_CRASHED)
                                ? "error" : "failure";
                const char *type_str = (f->signal_num > 0)
                                     ? btest_signal_name(f->signal_num)
                                     : (f->is_fatal ? "BTEST_REQUIRE" : "BTEST_CHECK");

                btest_sbuf_printf(&sb, "      <%s type=\"", tag);
                btest_append_xml_escaped(&sb, type_str, true);
                btest_sbuf_append_str(&sb, "\" message=\"");
                btest_append_xml_escaped(&sb, f->expr ? f->expr : "failure", true);
                btest_sbuf_append_str(&sb, "\">");
                btest_sbuf_printf(&sb, "%s:%d\n", f->file ? f->file : "<unknown>", f->line);
                btest_append_xml_escaped(&sb, f->detail ? f->detail : "", false);
                btest_sbuf_printf(&sb, "</%s>\n", tag);
            }
            btest_sbuf_append_str(&sb, "    </testcase>\n");
        }

        btest_sbuf_append_str(&sb, "  </testsuite>\n");
    }

    btest_sbuf_append_str(&sb, "</testsuites>\n");

    if (visited) {
        btest_free_mem(runner->alloc, visited, runner->num_cases * sizeof(bool));
    }

    err = btest_sbuf_emit(&sb, opt_stream, opt_buf, buf_cap, opt_out_len);
    btest_sbuf_destroy(&sb);
    return err;
}

/* -------------------------------------------------------------------------
 * 3. RFC 8259 JSON Format (`btest_report_json`)
 * ------------------------------------------------------------------------- */
static void btest_append_json_str(btest_sbuf_t *sb, const char *s) {
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    btest_sbuf_append_char(sb, '"');
    while (*p != '\0') {
        unsigned char c = *p++;
        switch (c) {
            case '"':  btest_sbuf_append_str(sb, "\\\""); break;
            case '\\': btest_sbuf_append_str(sb, "\\\\"); break;
            case '\b': btest_sbuf_append_str(sb, "\\b");  break;
            case '\f': btest_sbuf_append_str(sb, "\\f");  break;
            case '\n': btest_sbuf_append_str(sb, "\\n");  break;
            case '\r': btest_sbuf_append_str(sb, "\\r");  break;
            case '\t': btest_sbuf_append_str(sb, "\\t");  break;
            default:
                if (c < 0x20u) {
                    btest_sbuf_printf(sb, "\\u%04x", (unsigned int)c);
                } else {
                    btest_sbuf_append_char(sb, (char)c);
                }
                break;
        }
    }
    btest_sbuf_append_char(sb, '"');
}

BTEST_API btest_err_t btest_report_json(
    const btest_runner_t *runner,
    FILE                 *opt_stream,
    char                 *opt_buf,
    size_t                buf_cap,
    size_t               *opt_out_len)
{
    btest_sbuf_t sb;
    btest_err_t err;
    size_t i;
    size_t j;

    if (!runner || (!opt_buf && buf_cap > 0)) return BTEST_ERR_INVALID_ARG;
    btest_sbuf_init(&sb, runner->alloc);

    btest_sbuf_printf(
        &sb,
        "{\n"
        "  \"summary\": {\n"
        "    \"total_registered\": %zu,\n"
        "    \"cases_run\": %zu,\n"
        "    \"cases_passed\": %zu,\n"
        "    \"cases_failed\": %zu,\n"
        "    \"cases_crashed\": %zu,\n"
        "    \"cases_skipped\": %zu,\n"
        "    \"total_checks\": %" PRIu64 ",\n"
        "    \"passed_checks\": %" PRIu64 ",\n"
        "    \"failed_checks\": %" PRIu64 ",\n"
        "    \"total_duration_ns\": %" PRIu64 "\n"
        "  },\n"
        "  \"cases\": [",
        runner->summary.total_registered,
        runner->summary.cases_run,
        runner->summary.cases_passed,
        runner->summary.cases_failed,
        runner->summary.cases_crashed,
        runner->summary.cases_skipped,
        runner->summary.total_checks,
        runner->summary.passed_checks,
        runner->summary.failed_checks,
        runner->summary.total_duration_ns);

    for (i = 0; i < runner->num_cases; ++i) {
        const btest_case_t *tc = &runner->cases[i];
        btest_sbuf_append_str(&sb, (i == 0) ? "\n" : ",\n");
        btest_sbuf_append_str(&sb, "    {\n      \"suite\": ");
        btest_append_json_str(&sb, tc->suite_name);
        btest_sbuf_append_str(&sb, ",\n      \"name\": ");
        btest_append_json_str(&sb, tc->case_name);
        btest_sbuf_append_str(&sb, ",\n      \"full_name\": ");
        btest_append_json_str(&sb, tc->full_name);
        btest_sbuf_append_str(&sb, ",\n      \"status\": ");
        btest_append_json_str(&sb, btest_status_label_json(tc->status));
        btest_sbuf_printf(
            &sb,
            ",\n      \"duration_ns\": %" PRIu64
            ",\n      \"checks_run\": %" PRIu64
            ",\n      \"checks_passed\": %" PRIu64
            ",\n      \"checks_failed\": %" PRIu64
            ",\n      \"caught_signal\": %d"
            ",\n      \"failures\": [",
            tc->duration_ns,
            tc->checks_run,
            tc->checks_passed,
            tc->checks_failed,
            tc->caught_signal);

        for (j = 0; j < tc->num_failures; ++j) {
            const btest_failure_t *f = &tc->failures[j];
            btest_sbuf_append_str(&sb, (j == 0) ? "\n" : ",\n");
            btest_sbuf_append_str(&sb, "        {\n          \"file\": ");
            btest_append_json_str(&sb, f->file);
            btest_sbuf_printf(
                &sb,
                ",\n          \"line\": %d"
                ",\n          \"fatal\": %s"
                ",\n          \"signal\": %d"
                ",\n          \"expr\": ",
                f->line,
                f->is_fatal ? "true" : "false",
                f->signal_num);
            btest_append_json_str(&sb, f->expr);
            btest_sbuf_append_str(&sb, ",\n          \"detail\": ");
            btest_append_json_str(&sb, f->detail);
            btest_sbuf_append_str(&sb, "\n        }");
        }
        if (tc->num_failures > 0) {
            btest_sbuf_append_str(&sb, "\n      ");
        }
        btest_sbuf_append_str(&sb, "]\n    }");
    }

    if (runner->num_cases > 0) {
        btest_sbuf_append_char(&sb, '\n');
        btest_sbuf_append_str(&sb, "  ");
    }
    btest_sbuf_append_str(&sb, "]\n}\n");

    err = btest_sbuf_emit(&sb, opt_stream, opt_buf, buf_cap, opt_out_len);
    btest_sbuf_destroy(&sb);
    return err;
}
/* --- End btest_report.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BTEST_IMPLEMENTATION_INCLUDED */
#endif /* BTEST_IMPLEMENTATION */
