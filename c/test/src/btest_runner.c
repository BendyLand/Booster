/*
 * btest_runner.c - Core unit test runner, Boost.Test wildcard filter,
 *                  POSIX execution_monitor signal isolation, and CLI driver
 */

#include "btest_internal.h"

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
