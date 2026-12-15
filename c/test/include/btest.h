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
