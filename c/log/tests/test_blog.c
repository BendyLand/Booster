/*
 * test_blog.c - Exhaustive unit & concurrency tests for Pure C11 Boost.Log (`blog`)
 *
 * Includes <math.h> BEFORE "blog.h" to verify zero `-Wshadow` conflicts with
 * `double log(double)` in 40-header unity builds.
 */

#include <math.h>

#ifdef USE_SINGLE_HEADER
#  define BLOG_HEADER_ONLY
#  include "blog.h"
#else
#  include "blog.h"
#endif

#include <inttypes.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int blog_test_checks = 0;
static int blog_test_fails  = 0;

#define BLOG_CHECK(cond) do { \
    blog_test_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond); \
        blog_test_fails++; \
    } \
} while (0)

/* -------------------------------------------------------------------------
 * Thread-Safe Tracking Custom Allocator (`booster_alloc_t` / `blog_alloc_t`)
 * ------------------------------------------------------------------------- */
typedef struct blog_track_ctx {
    atomic_size_t active_blocks;
    atomic_size_t active_bytes;
    atomic_size_t total_allocs;
} blog_track_ctx_t;

static void blog_track_init(blog_track_ctx_t *t) {
    atomic_init(&t->active_blocks, 0u);
    atomic_init(&t->active_bytes, 0u);
    atomic_init(&t->total_allocs, 0u);
}

static void *blog_track_alloc_fn(size_t bytes, size_t align, void *ctx) {
    blog_track_ctx_t *t = (blog_track_ctx_t *)ctx;
    if (bytes == 0u) {
        bytes = 1u;
    }
    if (align < 16u) {
        align = 16u;
    }
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) {
        return NULL;
    }
    uintptr_t start = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    atomic_fetch_add_explicit(&t->active_blocks, 1u, memory_order_relaxed);
    atomic_fetch_add_explicit(&t->active_bytes, bytes, memory_order_relaxed);
    atomic_fetch_add_explicit(&t->total_allocs, 1u, memory_order_relaxed);
    return (void *)aligned;
}

static void blog_track_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)align;
    blog_track_ctx_t *t = (blog_track_ctx_t *)ctx;
    if (!ptr) {
        return;
    }
    if (bytes == 0u) {
        bytes = 1u;
    }
    atomic_fetch_sub_explicit(&t->active_blocks, 1u, memory_order_relaxed);
    atomic_fetch_sub_explicit(&t->active_bytes, bytes, memory_order_relaxed);
    free(((void **)ptr)[-1]);
}

/* -------------------------------------------------------------------------
 * 1. Levels, Proleptic Gregorian ISO-8601 Timestamps, & Thread IDs
 * ------------------------------------------------------------------------- */
static void *blog_tid_probe_thread(void *arg) {
    uint32_t *out_tid = (uint32_t *)arg;
    uint32_t t1 = blog_current_tid();
    uint32_t t2 = blog_current_tid();
    if (t1 == t2) {
        *out_tid = t1;
    } else {
        *out_tid = 0u;
    }
    return NULL;
}

static void blog_test_levels_and_timestamps(void) {
    /* Ensure <math.h> log() is visible in scope with zero shadowing (no -lm needed at -O0) */
    BLOG_CHECK(sizeof(log(1.0)) == sizeof(double));

    BLOG_CHECK(strcmp(blog_level_to_str(BLOG_LEVEL_TRACE), "TRACE") == 0);
    BLOG_CHECK(strcmp(blog_level_to_str(BLOG_LEVEL_DEBUG), "DEBUG") == 0);
    BLOG_CHECK(strcmp(blog_level_to_str(BLOG_LEVEL_INFO),  "INFO") == 0);
    BLOG_CHECK(strcmp(blog_level_to_str(BLOG_LEVEL_WARN),  "WARN") == 0);
    BLOG_CHECK(strcmp(blog_level_to_str(BLOG_LEVEL_ERROR), "ERROR") == 0);
    BLOG_CHECK(strcmp(blog_level_to_str(BLOG_LEVEL_FATAL), "FATAL") == 0);
    BLOG_CHECK(strcmp(blog_level_to_str(BLOG_LEVEL_OFF),   "OFF") == 0);
    BLOG_CHECK(strcmp(blog_level_to_str((blog_level_t)99), "UNKNOWN") == 0);

    blog_level_t parsed = BLOG_LEVEL_OFF;
    BLOG_CHECK(blog_level_from_str("trace", &parsed) && parsed == BLOG_LEVEL_TRACE);
    BLOG_CHECK(blog_level_from_str("DeBuG", &parsed) && parsed == BLOG_LEVEL_DEBUG);
    BLOG_CHECK(blog_level_from_str("INFO",  &parsed) && parsed == BLOG_LEVEL_INFO);
    BLOG_CHECK(blog_level_from_str("warn",  &parsed) && parsed == BLOG_LEVEL_WARN);
    BLOG_CHECK(blog_level_from_str("WARNING", &parsed) && parsed == BLOG_LEVEL_WARN);
    BLOG_CHECK(blog_level_from_str("error", &parsed) && parsed == BLOG_LEVEL_ERROR);
    BLOG_CHECK(blog_level_from_str("ERR",   &parsed) && parsed == BLOG_LEVEL_ERROR);
    BLOG_CHECK(blog_level_from_str("fatal", &parsed) && parsed == BLOG_LEVEL_FATAL);
    BLOG_CHECK(blog_level_from_str("Critical", &parsed) && parsed == BLOG_LEVEL_FATAL);
    BLOG_CHECK(blog_level_from_str("off",   &parsed) && parsed == BLOG_LEVEL_OFF);
    BLOG_CHECK(!blog_level_from_str("bogus", &parsed));
    BLOG_CHECK(!blog_level_from_str(NULL, &parsed));
    BLOG_CHECK(!blog_level_from_str("INFO", NULL));

    char ts[32];
    size_t n = blog_format_timestamp_iso8601(0ULL, ts, sizeof(ts));
    BLOG_CHECK(n == 27u);
    BLOG_CHECK(strcmp(ts, "1970-01-01T00:00:00.000000Z") == 0);

    /* 2026-12-14T20:25:00.123456Z */
    n = blog_format_timestamp_iso8601(1797279900123456789ULL, ts, sizeof(ts));
    BLOG_CHECK(n == 27u);
    BLOG_CHECK(strcmp(ts, "2026-12-14T20:25:00.123456Z") == 0);

    /* Leap day 2024-02-29T23:59:59.999999Z */
    n = blog_format_timestamp_iso8601(1709251199999999000ULL, ts, sizeof(ts));
    BLOG_CHECK(n == 27u);
    BLOG_CHECK(strcmp(ts, "2024-02-29T23:59:59.999999Z") == 0);

    /* Century leap day 2000-02-29T12:00:00.000000Z */
    n = blog_format_timestamp_iso8601(951825600000000000ULL, ts, sizeof(ts));
    BLOG_CHECK(n == 27u);
    BLOG_CHECK(strcmp(ts, "2000-02-29T12:00:00.000000Z") == 0);

    /* Century non-leap 2100-03-01T00:00:00.000000Z */
    n = blog_format_timestamp_iso8601(4107542400000000000ULL, ts, sizeof(ts));
    BLOG_CHECK(n == 27u);
    BLOG_CHECK(strcmp(ts, "2100-03-01T00:00:00.000000Z") == 0);

    /* Truncation & NULL safety */
    char short_ts[11];
    n = blog_format_timestamp_iso8601(1797279900123456000ULL, short_ts, sizeof(short_ts));
    BLOG_CHECK(n == 10u);
    BLOG_CHECK(strcmp(short_ts, "2026-12-14") == 0);
    BLOG_CHECK(blog_format_timestamp_iso8601(0ULL, NULL, 10u) == 0u);
    BLOG_CHECK(blog_format_timestamp_iso8601(0ULL, ts, 0u) == 0u);

    uint64_t now_ns = blog_now_utc_ns();
    BLOG_CHECK(now_ns > 1577836800000000000ULL); /* > 2020-01-01 */

    uint32_t main_tid = blog_current_tid();
    BLOG_CHECK(main_tid >= 1u);
    BLOG_CHECK(blog_current_tid() == main_tid);

    pthread_t th;
    uint32_t child_tid = 0u;
    BLOG_CHECK(pthread_create(&th, NULL, blog_tid_probe_thread, &child_tid) == 0);
    (void)pthread_join(th, NULL);
    BLOG_CHECK(child_tid >= 1u && child_tid != main_tid);
}

/* -------------------------------------------------------------------------
 * 2. Atomic Severity Gate, Macros, & Large Synchronous Messages
 * ------------------------------------------------------------------------- */
typedef struct blog_cb_counter {
    size_t       calls;
    blog_level_t last_level;
    size_t       last_msg_len;
} blog_cb_counter_t;

static void blog_count_sink_cb(
    const blog_record_t *rec,
    const char          *formatted,
    size_t               formatted_len,
    void                *ctx)
{
    (void)formatted;
    (void)formatted_len;
    blog_cb_counter_t *c = (blog_cb_counter_t *)ctx;
    c->calls++;
    c->last_level   = rec->level;
    c->last_msg_len = rec->message_len;
}

static void blog_test_severity_gate_and_macros(void) {
    blog_track_ctx_t trk;
    blog_track_init(&trk);
    blog_alloc_t alloc = { blog_track_alloc_fn, blog_track_free_fn, &trk };

    BLOG_CHECK(blog_logger_create("bad", (blog_level_t)99, &alloc) == NULL);

    blog_logger_t *lg = blog_logger_create("core", BLOG_LEVEL_INFO, &alloc);
    BLOG_CHECK(lg != NULL);
    BLOG_CHECK(strcmp(blog_logger_channel(lg), "core") == 0);
    BLOG_CHECK(blog_logger_get_level(lg) == BLOG_LEVEL_INFO);

    BLOG_CHECK(!blog_logger_should_log(lg, BLOG_LEVEL_TRACE));
    BLOG_CHECK(!blog_logger_should_log(lg, BLOG_LEVEL_DEBUG));
    BLOG_CHECK(blog_logger_should_log(lg, BLOG_LEVEL_INFO));
    BLOG_CHECK(blog_logger_should_log(lg, BLOG_LEVEL_WARN));
    BLOG_CHECK(blog_logger_should_log(lg, BLOG_LEVEL_ERROR));
    BLOG_CHECK(blog_logger_should_log(lg, BLOG_LEVEL_FATAL));
    BLOG_CHECK(!blog_logger_should_log(lg, BLOG_LEVEL_OFF));
    BLOG_CHECK(!blog_logger_should_log(NULL, BLOG_LEVEL_FATAL));

    blog_cb_counter_t cnt = { 0u, BLOG_LEVEL_OFF, 0u };
    blog_sink_t *sk = blog_sink_add_callback(
        lg, blog_count_sink_cb, &cnt, BLOG_LEVEL_TRACE, BLOG_FMT_TEXT);
    BLOG_CHECK(sk != NULL);
    BLOG_CHECK(blog_logger_sink_count(lg) == 1u);

    /* Strict ISO C11 variadic macros: both 0 extra args and N extra args */
    BLOG_TRACE(lg, "filtered plain trace");
    BLOG_DEBUG(lg, "filtered formatted debug %d", 123);
    BLOG_CHECK(cnt.calls == 0u);

    BLOG_INFO(lg, "plain info message");
    BLOG_CHECK(cnt.calls == 1u && cnt.last_level == BLOG_LEVEL_INFO);

    BLOG_WARN(lg, "formatted warn x=%d s=%s", 42, "hello");
    BLOG_ERROR(lg, "error plain");
    BLOG_FATAL(lg, "fatal code=%u", 500u);
    BLOG_LOG(lg, BLOG_LEVEL_INFO, "generic log macro");
    BLOG_CHECK(cnt.calls == 5u && cnt.last_level == BLOG_LEVEL_INFO);

    /* Dynamic level adjustment to OFF blocks everything */
    blog_logger_set_level(lg, BLOG_LEVEL_OFF);
    BLOG_FATAL(lg, "must not pass OFF");
    BLOG_CHECK(cnt.calls == 5u);

    /* Enable TRACE and emit a large >2000-byte message exercising dynamic alloc path */
    blog_logger_set_level(lg, BLOG_LEVEL_TRACE);
    char big_payload[2400];
    memset(big_payload, 'A', sizeof(big_payload) - 1u);
    big_payload[sizeof(big_payload) - 1u] = '\0';

    blog_mem_sink_t ms;
    BLOG_CHECK(blog_mem_sink_init(&ms, 4u, 3000u, &alloc));
    BLOG_CHECK(blog_sink_add_mem(lg, &ms, BLOG_LEVEL_TRACE, BLOG_FMT_TEXT) != NULL);

    BLOG_TRACE(lg, "BIG:%s:END", big_payload);
    BLOG_CHECK(cnt.calls == 6u);
    BLOG_CHECK(cnt.last_msg_len == 2407u);
    BLOG_CHECK(blog_mem_sink_contains(&ms, ":END"));

    blog_logger_destroy(lg);
    blog_mem_sink_destroy(&ms);

    BLOG_CHECK(atomic_load(&trk.active_blocks) == 0u);
    BLOG_CHECK(atomic_load(&trk.active_bytes) == 0u);
    BLOG_CHECK(atomic_load(&trk.total_allocs) > 0u);
}

/* -------------------------------------------------------------------------
 * 3. Structured Attributes, TLS Scoped Attributes, & Named Scopes
 * ------------------------------------------------------------------------- */
static void blog_test_attrs_and_scopes(void) {
    blog_track_ctx_t trk;
    blog_track_init(&trk);
    blog_alloc_t alloc = { blog_track_alloc_fn, blog_track_free_fn, &trk };

    blog_tls_clear_attrs();
    blog_tls_clear_scopes();

    blog_logger_t *lg = blog_logger_create("http", BLOG_LEVEL_TRACE, &alloc);
    blog_mem_sink_t ms_text;
    blog_mem_sink_t ms_json;
    BLOG_CHECK(blog_mem_sink_init(&ms_text, 16u, 1024u, &alloc));
    BLOG_CHECK(blog_mem_sink_init(&ms_json, 16u, 1024u, &alloc));

    BLOG_CHECK(blog_sink_add_mem(lg, &ms_text, BLOG_LEVEL_TRACE, BLOG_FMT_TEXT) != NULL);
    BLOG_CHECK(blog_sink_add_mem(lg, &ms_json, BLOG_LEVEL_TRACE, BLOG_FMT_JSONL) != NULL);

    /* Push TLS attributes & scopes from mutable stack buffers to verify value copy */
    char tmp_key[32];
    char tmp_val[32];
    char tmp_scope[32];
    strcpy(tmp_key, "req_id");
    strcpy(tmp_val, "req-100");
    strcpy(tmp_scope, "http_server");

    BLOG_CHECK(blog_tls_push_attr(blog_kv_str(tmp_key, tmp_val)));
    BLOG_CHECK(blog_tls_push_attr(blog_kv_str("env", "staging")));
    BLOG_CHECK(blog_tls_push_scope(tmp_scope));
    BLOG_CHECK(blog_tls_push_scope("auth_middleware"));

    /* Mutate caller stack buffers immediately after push */
    strcpy(tmp_key, "corrupted");
    strcpy(tmp_val, "corrupted");
    strcpy(tmp_scope, "corrupted");

    /* Inner TLS attr with same key "env" overrides outer "staging" -> "prod" */
    BLOG_CHECK(blog_tls_push_attr(blog_kv_str("env", "prod")));
    BLOG_CHECK(blog_tls_attr_depth() == 3u);
    BLOG_CHECK(blog_tls_scope_depth() == 2u);

    blog_attr_t rec_attrs[6];
    rec_attrs[0] = blog_kv_i64("status", -200);
    rec_attrs[1] = blog_kv_u64("bytes", 9876543210ULL);
    rec_attrs[2] = blog_kv_f64("ms", 12.5);
    rec_attrs[3] = blog_kv_bool("cached", true);
    rec_attrs[4] = blog_kv_str("note", "hello \"world\"\nline2");
    rec_attrs[5] = blog_kv_str("req_id", "req-override"); /* overrides TLS req_id */

    BLOG_INFO_ATTRS(lg, rec_attrs, 6u, "Request completed %d", 1);

    BLOG_CHECK(blog_mem_sink_count(&ms_text) == 1u);
    BLOG_CHECK(blog_mem_sink_count(&ms_json) == 1u);

    const char *tline = blog_mem_sink_peek_line(&ms_text, 0u);
    const char *jline = blog_mem_sink_peek_line(&ms_json, 0u);
    BLOG_CHECK(tline != NULL && jline != NULL);

    /* Verify TEXT format structure */
    BLOG_CHECK(strstr(tline, "[INFO] [tid:") != NULL);
    BLOG_CHECK(strstr(tline, "[http] (") != NULL);
    BLOG_CHECK(strstr(tline, "Request completed 1") != NULL);
    BLOG_CHECK(strstr(tline, "req_id=req-override") != NULL);
    BLOG_CHECK(strstr(tline, "req-100") == NULL);
    BLOG_CHECK(strstr(tline, "env=prod") != NULL);
    BLOG_CHECK(strstr(tline, "env=staging") == NULL);
    BLOG_CHECK(strstr(tline, "status=-200") != NULL);
    BLOG_CHECK(strstr(tline, "bytes=9876543210") != NULL);
    BLOG_CHECK(strstr(tline, "ms=12.5") != NULL);
    BLOG_CHECK(strstr(tline, "cached=true") != NULL);
    BLOG_CHECK(strstr(tline, "note=\"hello \\\"world\\\"\\nline2\"") != NULL);
    BLOG_CHECK(strstr(tline, "scope=http_server->auth_middleware\n") != NULL);

    /* Verify JSONL format & escaping */
    BLOG_CHECK(strstr(jline, "\"level\":\"INFO\"") != NULL);
    BLOG_CHECK(strstr(jline, "\"channel\":\"http\"") != NULL);
    BLOG_CHECK(strstr(jline, "\"msg\":\"Request completed 1\"") != NULL);
    BLOG_CHECK(strstr(jline, "\"req_id\":\"req-override\"") != NULL);
    BLOG_CHECK(strstr(jline, "\"env\":\"prod\"") != NULL);
    BLOG_CHECK(strstr(jline, "\"status\":-200") != NULL);
    BLOG_CHECK(strstr(jline, "\"bytes\":9876543210") != NULL);
    BLOG_CHECK(strstr(jline, "\"ms\":12.5") != NULL);
    BLOG_CHECK(strstr(jline, "\"cached\":true") != NULL);
    BLOG_CHECK(strstr(jline, "\"note\":\"hello \\\"world\\\"\\nline2\"") != NULL);
    BLOG_CHECK(strstr(jline, "\"scope\":[\"http_server\",\"auth_middleware\"]") != NULL);
    BLOG_CHECK(jline[strlen(jline) - 1u] == '\n');

    /* Test NaN/Inf F64 & NULL STR serialization in JSONL (must emit valid `null`) */
    blog_tls_clear_attrs();
    blog_tls_clear_scopes();
    blog_mem_sink_clear(&ms_json);

    blog_attr_t edge_attrs[3];
    edge_attrs[0] = blog_kv_f64("nan_val", NAN);
    edge_attrs[1] = blog_kv_f64("inf_val", INFINITY);
    edge_attrs[2] = blog_kv_str("null_str", NULL);
    blog_emit_attrs(lg, BLOG_LEVEL_WARN, "edge.c", 77, "fn", edge_attrs, 3u, "ctrl:\x01\t\\");

    const char *jedge = blog_mem_sink_peek_line(&ms_json, 0u);
    BLOG_CHECK(jedge != NULL);
    BLOG_CHECK(strstr(jedge, "\"msg\":\"ctrl:\\u0001\\t\\\\\"") != NULL);
    BLOG_CHECK(strstr(jedge, "\"nan_val\":null") != NULL);
    BLOG_CHECK(strstr(jedge, "\"inf_val\":null") != NULL);
    BLOG_CHECK(strstr(jedge, "\"null_str\":null") != NULL);

    /* Test TLS stack bounds & pop underflow safety */
    BLOG_CHECK(!blog_tls_pop_attr());
    BLOG_CHECK(!blog_tls_pop_scope());
    BLOG_CHECK(!blog_tls_push_attr(blog_kv_i64(NULL, 1)));
    BLOG_CHECK(!blog_tls_push_scope(NULL));
    BLOG_CHECK(!blog_tls_push_scope(""));

    for (size_t i = 0u; i < 16u; ++i) {
        BLOG_CHECK(blog_tls_push_scope("s"));
        BLOG_CHECK(blog_tls_push_attr(blog_kv_i64("k", (int64_t)i)));
    }
    BLOG_CHECK(!blog_tls_push_scope("overflow"));
    BLOG_CHECK(!blog_tls_push_attr(blog_kv_i64("k", 99)));
    for (size_t i = 0u; i < 16u; ++i) {
        BLOG_CHECK(blog_tls_pop_scope());
        BLOG_CHECK(blog_tls_pop_attr());
    }
    BLOG_CHECK(blog_tls_scope_depth() == 0u);
    BLOG_CHECK(blog_tls_attr_depth() == 0u);

    blog_logger_destroy(lg);
    blog_mem_sink_destroy(&ms_text);
    blog_mem_sink_destroy(&ms_json);
    BLOG_CHECK(atomic_load(&trk.active_blocks) == 0u);
    BLOG_CHECK(atomic_load(&trk.active_bytes) == 0u);
}

/* -------------------------------------------------------------------------
 * 4. Filters, Text Flags, Custom Formatters, FILE* Sink, & Mem Ring Wrap
 * ------------------------------------------------------------------------- */
static bool blog_tenant_filter(const blog_record_t *rec, void *ctx) {
    const char *want = (const char *)ctx;
    for (size_t i = 0u; i < rec->attr_count; ++i) {
        if (strcmp(rec->attrs[i].key, "tenant") == 0 &&
            rec->attrs[i].type == BLOG_ATTR_STR &&
            rec->attrs[i].val.str != NULL &&
            strcmp(rec->attrs[i].val.str, want) == 0)
        {
            return true;
        }
    }
    return false;
}

static size_t blog_custom_pipe_fmt(
    const blog_record_t *rec,
    char                *buf,
    size_t               buf_cap,
    void                *ctx)
{
    const char *prefix = (const char *)ctx;
    int n = snprintf(
        buf, buf_cap, "%s|%s|%s\n",
        prefix, blog_level_to_str(rec->level), rec->message);
    return (n > 0) ? (size_t)n : 0u;
}

static void blog_test_filters_formatters_and_sinks(void) {
    blog_track_ctx_t trk;
    blog_track_init(&trk);
    blog_alloc_t alloc = { blog_track_alloc_fn, blog_track_free_fn, &trk };

    blog_logger_t *lg = blog_logger_create("svc", BLOG_LEVEL_TRACE, &alloc);

    /* Sink A: Custom filter + custom formatter */
    blog_mem_sink_t ms_filtered;
    BLOG_CHECK(blog_mem_sink_init(&ms_filtered, 8u, 256u, &alloc));
    blog_sink_t *sk_filt = blog_sink_add_mem(lg, &ms_filtered, BLOG_LEVEL_INFO, BLOG_FMT_TEXT);
    blog_sink_set_filter(sk_filt, blog_tenant_filter, (void *)"acme");
    blog_sink_set_custom_formatter(sk_filt, blog_custom_pipe_fmt, (void *)"CUST");

    /* Sink B: Text flags (ANSI color ON, source loc OFF, scope OFF) */
    blog_mem_sink_t ms_color;
    BLOG_CHECK(blog_mem_sink_init(&ms_color, 8u, 256u, &alloc));
    blog_sink_t *sk_color = blog_sink_add_mem(lg, &ms_color, BLOG_LEVEL_WARN, BLOG_FMT_TEXT);
    blog_sink_set_text_flags(sk_color, (uint32_t)(BLOG_TEXT_COLOR | BLOG_TEXT_CHANNEL));
    BLOG_CHECK(blog_sink_get_text_flags(sk_color) == (uint32_t)(BLOG_TEXT_COLOR | BLOG_TEXT_CHANNEL));

    /* Sink C: FILE* sink via tmpfile() */
    FILE *tfp = tmpfile();
    BLOG_CHECK(tfp != NULL);
    blog_sink_t *sk_fp = blog_sink_add_fp(lg, tfp, false, BLOG_LEVEL_ERROR, BLOG_FMT_TEXT);
    BLOG_CHECK(sk_fp != NULL);

    /* Sink D: Console sink added and immediately removed */
    blog_sink_t *sk_con = blog_sink_add_console(lg, false, BLOG_LEVEL_FATAL, BLOG_FMT_TEXT);
    BLOG_CHECK(sk_con != NULL);
    BLOG_CHECK(blog_logger_sink_count(lg) == 4u);
    BLOG_CHECK(blog_logger_remove_sink(lg, sk_con));
    BLOG_CHECK(blog_logger_sink_count(lg) == 3u);

    blog_tls_push_scope("hidden_scope");
    blog_attr_t a_other = blog_kv_str("tenant", "other");
    blog_attr_t a_acme  = blog_kv_str("tenant", "acme");

    BLOG_INFO_ATTRS(lg, &a_other, 1u, "ignored by all");
    BLOG_INFO_ATTRS(lg, &a_acme,  1u, "accepted by filtered");
    BLOG_DEBUG_ATTRS(lg, &a_acme, 1u, "below sk_filt INFO level");
    BLOG_ERROR_ATTRS(lg, &a_acme, 1u, "boom");
    blog_tls_pop_scope();

    /* Check Sink A */
    BLOG_CHECK(blog_mem_sink_count(&ms_filtered) == 2u);
    BLOG_CHECK(strcmp(blog_mem_sink_peek_line(&ms_filtered, 0u), "CUST|INFO|accepted by filtered\n") == 0);
    BLOG_CHECK(strcmp(blog_mem_sink_peek_line(&ms_filtered, 1u), "CUST|ERROR|boom\n") == 0);

    /* Check Sink B (ANSI color present, source loc & scope omitted) */
    BLOG_CHECK(blog_mem_sink_count(&ms_color) == 1u);
    const char *cline = blog_mem_sink_peek_line(&ms_color, 0u);
    BLOG_CHECK(strstr(cline, "\x1b[31mERROR\x1b[0m") != NULL);
    BLOG_CHECK(strstr(cline, "hidden_scope") == NULL);
    BLOG_CHECK(strstr(cline, "test_blog.c") == NULL);

    /* Check Sink C (FILE* received only ERROR) */
    blog_logger_flush(lg);
    rewind(tfp);
    char fp_content[512];
    size_t nread = fread(fp_content, 1u, sizeof(fp_content) - 1u, tfp);
    fp_content[nread] = '\0';
    BLOG_CHECK(nread > 0u);
    BLOG_CHECK(strstr(fp_content, "boom") != NULL);
    BLOG_CHECK(strstr(fp_content, "accepted by filtered") == NULL);
    (void)fclose(tfp);
    BLOG_CHECK(blog_logger_remove_sink(lg, sk_fp));

    /* Check In-Memory Ring Wrap-Around (capacity 4, write 10 lines) */
    blog_mem_sink_t ms_ring;
    BLOG_CHECK(blog_mem_sink_init(&ms_ring, 4u, 128u, &alloc));
    blog_sink_t *sk_ring = blog_sink_add_mem(lg, &ms_ring, BLOG_LEVEL_INFO, BLOG_FMT_TEXT);
    blog_sink_set_level(sk_filt, BLOG_LEVEL_OFF);
    blog_sink_set_level(sk_color, BLOG_LEVEL_OFF);
    BLOG_CHECK(blog_sink_get_level(sk_filt) == BLOG_LEVEL_OFF);
    (void)sk_ring;

    for (int i = 0; i < 10; ++i) {
        BLOG_INFO(lg, "ring_msg_%d", i);
    }
    BLOG_CHECK(blog_mem_sink_count(&ms_ring) == 4u);
    BLOG_CHECK(blog_mem_sink_total_logged(&ms_ring) == 10ULL);

    char copy_buf[128];
    for (size_t i = 0u; i < 4u; ++i) {
        size_t clen = blog_mem_sink_copy_line(&ms_ring, i, copy_buf, sizeof(copy_buf));
        BLOG_CHECK(clen > 0u);
        char expected_tag[32];
        (void)snprintf(expected_tag, sizeof(expected_tag), "ring_msg_%zu", i + 6u);
        BLOG_CHECK(strstr(copy_buf, expected_tag) != NULL);
    }
    BLOG_CHECK(blog_mem_sink_copy_line(&ms_ring, 99u, copy_buf, sizeof(copy_buf)) == 0u);

    blog_logger_destroy(lg);
    blog_mem_sink_destroy(&ms_filtered);
    blog_mem_sink_destroy(&ms_color);
    blog_mem_sink_destroy(&ms_ring);
    BLOG_CHECK(atomic_load(&trk.active_blocks) == 0u);
    BLOG_CHECK(atomic_load(&trk.active_bytes) == 0u);
}

/* -------------------------------------------------------------------------
 * 5. Per-Thread Flight-Recorder Ring Buffer (`blog_tls_ring_*`)
 * ------------------------------------------------------------------------- */
static void blog_test_tls_flight_recorder(void) {
    blog_logger_t *lg = blog_logger_create("flight", BLOG_LEVEL_TRACE, NULL);
    blog_mem_sink_t ms;
    BLOG_CHECK(blog_mem_sink_init(&ms, 128u, 256u, NULL));
    BLOG_CHECK(blog_sink_add_mem(lg, &ms, BLOG_LEVEL_TRACE, BLOG_FMT_TEXT) != NULL);

    blog_tls_ring_clear();
    blog_tls_ring_set_auto_flush_level(BLOG_LEVEL_OFF);
    blog_tls_ring_enable(true);
    BLOG_CHECK(blog_tls_ring_is_enabled());

    /* Emit 100 trace messages into the 64-slot thread-local ring */
    for (int i = 0; i < 100; ++i) {
        BLOG_TRACE(lg, "step_%03d", i);
    }
    /* Zero messages hit the sink while buffered */
    BLOG_CHECK(blog_mem_sink_count(&ms) == 0u);
    BLOG_CHECK(blog_tls_ring_count() == 64u);

    /* Flush ring on demand: oldest retained is step_036, newest is step_099 */
    size_t flushed = blog_tls_ring_flush(lg);
    BLOG_CHECK(flushed == 64u);
    BLOG_CHECK(blog_tls_ring_count() == 0u);
    BLOG_CHECK(blog_mem_sink_count(&ms) == 64u);
    BLOG_CHECK(strstr(blog_mem_sink_peek_line(&ms, 0u),  "step_036") != NULL);
    BLOG_CHECK(strstr(blog_mem_sink_peek_line(&ms, 63u), "step_099") != NULL);

    /* Test clear without flushing */
    blog_mem_sink_clear(&ms);
    BLOG_DEBUG(lg, "discard_me_1");
    BLOG_DEBUG(lg, "discard_me_2");
    BLOG_CHECK(blog_tls_ring_count() == 2u);
    blog_tls_ring_clear();
    BLOG_CHECK(blog_tls_ring_count() == 0u);
    BLOG_CHECK(blog_mem_sink_count(&ms) == 0u);

    /* Test automatic flight-recorder dump when ERROR occurs */
    blog_tls_ring_set_auto_flush_level(BLOG_LEVEL_ERROR);
    BLOG_TRACE(lg, "crumb_1");
    BLOG_DEBUG(lg, "crumb_2");
    BLOG_INFO(lg,  "crumb_3");
    BLOG_CHECK(blog_mem_sink_count(&ms) == 0u);
    BLOG_CHECK(blog_tls_ring_count() == 3u);

    BLOG_ERROR(lg, "crash_detected");
    BLOG_CHECK(blog_tls_ring_count() == 0u);
    BLOG_CHECK(blog_mem_sink_count(&ms) == 4u);
    BLOG_CHECK(strstr(blog_mem_sink_peek_line(&ms, 0u), "crumb_1") != NULL);
    BLOG_CHECK(strstr(blog_mem_sink_peek_line(&ms, 3u), "crash_detected") != NULL);

    blog_tls_ring_set_auto_flush_level(BLOG_LEVEL_OFF);
    blog_tls_ring_enable(false);
    BLOG_CHECK(!blog_tls_ring_is_enabled());

    blog_logger_destroy(lg);
    blog_mem_sink_destroy(&ms);
}

/* -------------------------------------------------------------------------
 * 6. Size-Based Rotating File Sink (`blog_sink_add_rotating_file`)
 * ------------------------------------------------------------------------- */
static long blog_file_size_and_read(const char *path, char *out_buf, size_t buf_cap) {
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        if (out_buf && buf_cap > 0u) {
            out_buf[0] = '\0';
        }
        return -1L;
    }
    (void)fseek(fp, 0L, SEEK_END);
    long sz = ftell(fp);
    (void)fseek(fp, 0L, SEEK_SET);
    if (out_buf && buf_cap > 0u) {
        size_t n = fread(out_buf, 1u, buf_cap - 1u, fp);
        out_buf[n] = '\0';
    }
    (void)fclose(fp);
    return sz;
}

static void blog_cleanup_rot_files(const char *base_path, size_t max_bkp) {
    (void)remove(base_path);
    char p[512];
    for (size_t i = 1u; i <= max_bkp + 2u; ++i) {
        (void)snprintf(p, sizeof(p), "%s.%zu", base_path, i);
        (void)remove(p);
    }
}

static void blog_test_rotating_file_sink(void) {
    blog_track_ctx_t trk;
    blog_track_init(&trk);
    blog_alloc_t alloc = { blog_track_alloc_fn, blog_track_free_fn, &trk };

    const char *base = "/tmp/blog_test_rot.log";
    blog_cleanup_rot_files(base, 4u);

    blog_logger_t *lg = blog_logger_create("rot", BLOG_LEVEL_INFO, &alloc);
    const size_t max_bytes = 220u;
    const size_t max_bkps  = 3u;

    blog_sink_t *sk = blog_sink_add_rotating_file(
        lg, base, max_bytes, max_bkps, BLOG_LEVEL_INFO, BLOG_FMT_TEXT);
    BLOG_CHECK(sk != NULL);
    blog_sink_set_text_flags(sk, (uint32_t)BLOG_TEXT_NONE);

    /* Each line without channel/source/attrs is ~55 bytes -> ~3-4 lines per 220B file */
    for (int i = 0; i < 20; ++i) {
        BLOG_INFO(lg, "rot_record_%02d", i);
    }
    blog_logger_flush(lg);
    blog_logger_destroy(lg);

    char content0[512];
    char content1[512];
    char content2[512];
    char content3[512];
    char path_bkp[512];

    long sz0 = blog_file_size_and_read(base, content0, sizeof(content0));
    (void)snprintf(path_bkp, sizeof(path_bkp), "%s.1", base);
    long sz1 = blog_file_size_and_read(path_bkp, content1, sizeof(content1));
    (void)snprintf(path_bkp, sizeof(path_bkp), "%s.2", base);
    long sz2 = blog_file_size_and_read(path_bkp, content2, sizeof(content2));
    (void)snprintf(path_bkp, sizeof(path_bkp), "%s.3", base);
    long sz3 = blog_file_size_and_read(path_bkp, content3, sizeof(content3));
    (void)snprintf(path_bkp, sizeof(path_bkp), "%s.4", base);
    long sz4 = blog_file_size_and_read(path_bkp, NULL, 0u);

    BLOG_CHECK(sz0 > 0L && (size_t)sz0 <= max_bytes);
    BLOG_CHECK(sz1 > 0L && (size_t)sz1 <= max_bytes);
    BLOG_CHECK(sz2 > 0L && (size_t)sz2 <= max_bytes);
    BLOG_CHECK(sz3 > 0L && (size_t)sz3 <= max_bytes);
    BLOG_CHECK(sz4 == -1L); /* Backup .4 must not exist when max_backup_files == 3 */

    /* Most recent message rot_record_19 must be in active base file */
    BLOG_CHECK(strstr(content0, "rot_record_19") != NULL);
    /* Oldest message rot_record_00 must have aged out past .3 */
    BLOG_CHECK(strstr(content0, "rot_record_00") == NULL);
    BLOG_CHECK(strstr(content1, "rot_record_00") == NULL);
    BLOG_CHECK(strstr(content2, "rot_record_00") == NULL);
    BLOG_CHECK(strstr(content3, "rot_record_00") == NULL);

    blog_cleanup_rot_files(base, 4u);
    BLOG_CHECK(atomic_load(&trk.active_blocks) == 0u);
    BLOG_CHECK(atomic_load(&trk.active_bytes) == 0u);
}

/* -------------------------------------------------------------------------
 * 7. Async Background Worker Queue & Deterministic Overflow Backpressure
 * ------------------------------------------------------------------------- */
typedef struct blog_gate_sink_ctx {
    pthread_mutex_t mtx;
    pthread_cond_t  entered_cv;
    pthread_cond_t  release_cv;
    bool            gate_active;
    bool            worker_inside;
    size_t          delivered;
} blog_gate_sink_ctx_t;

static void blog_gated_sink_cb(
    const blog_record_t *rec,
    const char          *formatted,
    size_t               formatted_len,
    void                *ctx)
{
    (void)rec;
    (void)formatted;
    (void)formatted_len;
    blog_gate_sink_ctx_t *g = (blog_gate_sink_ctx_t *)ctx;
    pthread_mutex_lock(&g->mtx);
    if (g->gate_active) {
        g->worker_inside = true;
        pthread_cond_broadcast(&g->entered_cv);
        while (g->gate_active) {
            pthread_cond_wait(&g->release_cv, &g->mtx);
        }
    }
    g->delivered++;
    pthread_mutex_unlock(&g->mtx);
}

static void blog_test_async_and_backpressure(void) {
    blog_track_ctx_t trk;
    blog_track_init(&trk);
    blog_alloc_t alloc = { blog_track_alloc_fn, blog_track_free_fn, &trk };

    /* 7A: Lossless BLOG_OVERFLOW_BLOCK with bounded queue capacity 8 */
    blog_logger_t *lg = blog_logger_create("async_lossless", BLOG_LEVEL_DEBUG, &alloc);
    blog_mem_sink_t ms;
    BLOG_CHECK(blog_mem_sink_init(&ms, 600u, 256u, &alloc));
    BLOG_CHECK(blog_sink_add_mem(lg, &ms, BLOG_LEVEL_DEBUG, BLOG_FMT_JSONL) != NULL);

    BLOG_CHECK(!blog_logger_is_async(lg));
    BLOG_CHECK(!blog_logger_enable_async(lg, 0u));
    BLOG_CHECK(blog_logger_enable_async(lg, 8u));
    BLOG_CHECK(blog_logger_is_async(lg));
    BLOG_CHECK(blog_logger_get_overflow_policy(lg) == BLOG_OVERFLOW_BLOCK);

    for (int i = 0; i < 400; ++i) {
        blog_attr_t kv = blog_kv_i64("seq", (int64_t)i);
        BLOG_DEBUG_ATTRS(lg, &kv, 1u, "async_item_%d", i);
    }
    blog_logger_flush(lg);

    BLOG_CHECK(blog_logger_dropped_count(lg) == 0ULL);
    BLOG_CHECK(blog_mem_sink_count(&ms) == 400u);
    BLOG_CHECK(strstr(blog_mem_sink_peek_line(&ms, 0u), "\"seq\":0") != NULL);
    BLOG_CHECK(strstr(blog_mem_sink_peek_line(&ms, 399u), "\"seq\":399") != NULL);

    blog_logger_destroy(lg);
    blog_mem_sink_destroy(&ms);

    /* 7B: Deterministic BLOG_OVERFLOW_DROP_NEWEST test via mutex/condvar gate */
    blog_gate_sink_ctx_t gate;
    pthread_mutex_init(&gate.mtx, NULL);
    pthread_cond_init(&gate.entered_cv, NULL);
    pthread_cond_init(&gate.release_cv, NULL);
    gate.gate_active   = true;
    gate.worker_inside = false;
    gate.delivered     = 0u;

    blog_logger_t *lg_drop = blog_logger_create("async_drop", BLOG_LEVEL_INFO, &alloc);
    BLOG_CHECK(blog_sink_add_callback(
        lg_drop, blog_gated_sink_cb, &gate, BLOG_LEVEL_INFO, BLOG_FMT_TEXT) != NULL);
    blog_logger_set_overflow_policy(lg_drop, BLOG_OVERFLOW_DROP_NEWEST);
    BLOG_CHECK(blog_logger_get_overflow_policy(lg_drop) == BLOG_OVERFLOW_DROP_NEWEST);
    BLOG_CHECK(blog_logger_enable_async(lg_drop, 4u));

    /* First message enters worker and pauses inside sink callback */
    BLOG_INFO(lg_drop, "trigger_gate");
    pthread_mutex_lock(&gate.mtx);
    while (!gate.worker_inside) {
        pthread_cond_wait(&gate.entered_cv, &gate.mtx);
    }
    pthread_mutex_unlock(&gate.mtx);

    /* Worker is paused outside queue_mtx; burst 20 more into 4-slot queue -> 4 queued, 16 dropped */
    for (int i = 0; i < 20; ++i) {
        BLOG_INFO(lg_drop, "burst_%d", i);
    }
    BLOG_CHECK(blog_logger_dropped_count(lg_drop) == 16ULL);

    /* Release gate and flush */
    pthread_mutex_lock(&gate.mtx);
    gate.gate_active = false;
    pthread_cond_broadcast(&gate.release_cv);
    pthread_mutex_unlock(&gate.mtx);

    blog_logger_flush(lg_drop);
    BLOG_CHECK(gate.delivered == 5u);
    BLOG_CHECK(gate.delivered + (size_t)blog_logger_dropped_count(lg_drop) == 21u);

    blog_logger_destroy(lg_drop);
    pthread_cond_destroy(&gate.release_cv);
    pthread_cond_destroy(&gate.entered_cv);
    pthread_mutex_destroy(&gate.mtx);

    BLOG_CHECK(atomic_load(&trk.active_blocks) == 0u);
    BLOG_CHECK(atomic_load(&trk.active_bytes) == 0u);
}

/* -------------------------------------------------------------------------
 * 8. Multi-Threaded Stress Test (8+ Threads: Sync + Async + Rotation + TLS Rings)
 * ------------------------------------------------------------------------- */
typedef struct blog_stress_arg {
    blog_logger_t *lg;
    int            worker_idx;
    int            iters;
    bool           use_tls_ring;
} blog_stress_arg_t;

static void *blog_stress_worker(void *arg) {
    blog_stress_arg_t *sa = (blog_stress_arg_t *)arg;

    char scope_name[32];
    (void)snprintf(scope_name, sizeof(scope_name), "worker_%d", sa->worker_idx);
    blog_tls_push_scope(scope_name);
    blog_tls_push_attr(blog_kv_i64("wid", (int64_t)sa->worker_idx));

    if (sa->use_tls_ring) {
        blog_tls_ring_enable(true);
    }

    for (int i = 0; i < sa->iters; ++i) {
        blog_attr_t iter_kv = blog_kv_i64("iter", (int64_t)i);
        BLOG_INFO_ATTRS(sa->lg, &iter_kv, 1u, "msg w=%d i=%d", sa->worker_idx, i);
        if (sa->use_tls_ring && ((i + 1) % 16 == 0)) {
            (void)blog_tls_ring_flush(sa->lg);
        }
    }

    if (sa->use_tls_ring) {
        (void)blog_tls_ring_flush(sa->lg);
        blog_tls_ring_enable(false);
    }

    blog_tls_pop_attr();
    blog_tls_pop_scope();
    return NULL;
}

static void blog_verify_mt_lines(blog_mem_sink_t *ms, size_t expected_lines) {
    size_t cnt = blog_mem_sink_count(ms);
    BLOG_CHECK(cnt == expected_lines);
    for (size_t i = 0u; i < cnt; ++i) {
        const char *ln = blog_mem_sink_peek_line(ms, i);
        BLOG_CHECK(ln != NULL);
        size_t slen = strlen(ln);
        BLOG_CHECK(slen > 20u && ln[slen - 1u] == '\n');

        /* Verify thread-local attr `wid=X` and `scope=worker_X` match `msg w=X` */
        const char *w_pos = strstr(ln, "msg w=");
        BLOG_CHECK(w_pos != NULL);
        if (w_pos) {
            int msg_w = atoi(w_pos + 6);
            char expected_wid[32];
            char expected_scope[48];
            (void)snprintf(expected_wid, sizeof(expected_wid), "wid=%d", msg_w);
            (void)snprintf(expected_scope, sizeof(expected_scope), "scope=worker_%d", msg_w);
            BLOG_CHECK(strstr(ln, expected_wid) != NULL);
            BLOG_CHECK(strstr(ln, expected_scope) != NULL);
        }
    }
}

static void blog_test_multithreaded_stress(void) {
    enum { NUM_THREADS = 10, ITERS_PER_THREAD = 200 };
    const size_t total_expected = (size_t)(NUM_THREADS * ITERS_PER_THREAD);

    blog_track_ctx_t trk;
    blog_track_init(&trk);
    blog_alloc_t alloc = { blog_track_alloc_fn, blog_track_free_fn, &trk };

    /* Phase A: 10 threads concurrent synchronous logging + rotating file */
    const char *sync_rot_path = "/tmp/blog_mt_sync.log";
    blog_cleanup_rot_files(sync_rot_path, 4u);

    blog_logger_t *lg_sync = blog_logger_create("mt_sync", BLOG_LEVEL_INFO, &alloc);
    blog_mem_sink_t ms_sync;
    BLOG_CHECK(blog_mem_sink_init(&ms_sync, total_expected + 16u, 256u, &alloc));
    BLOG_CHECK(blog_sink_add_mem(lg_sync, &ms_sync, BLOG_LEVEL_INFO, BLOG_FMT_TEXT) != NULL);
    BLOG_CHECK(blog_sink_add_rotating_file(
        lg_sync, sync_rot_path, 4096u, 3u, BLOG_LEVEL_INFO, BLOG_FMT_JSONL) != NULL);

    pthread_t threads[NUM_THREADS];
    blog_stress_arg_t args[NUM_THREADS];

    for (int t = 0; t < NUM_THREADS; ++t) {
        args[t].lg           = lg_sync;
        args[t].worker_idx   = t;
        args[t].iters        = ITERS_PER_THREAD;
        args[t].use_tls_ring = false;
        BLOG_CHECK(pthread_create(&threads[t], NULL, blog_stress_worker, &args[t]) == 0);
    }
    for (int t = 0; t < NUM_THREADS; ++t) {
        (void)pthread_join(threads[t], NULL);
    }

    blog_logger_flush(lg_sync);
    BLOG_CHECK(blog_mem_sink_total_logged(&ms_sync) == (uint64_t)total_expected);
    blog_verify_mt_lines(&ms_sync, total_expected);

    long sync_fsz = blog_file_size_and_read(sync_rot_path, NULL, 0u);
    BLOG_CHECK(sync_fsz >= 0L && (size_t)sync_fsz <= 4096u);

    blog_logger_destroy(lg_sync);
    blog_mem_sink_destroy(&ms_sync);
    blog_cleanup_rot_files(sync_rot_path, 4u);

    /* Phase B: 10 threads concurrent ASYNC MPSC queue + TLS flight-recorder rings + rotation */
    const char *async_rot_path = "/tmp/blog_mt_async.log";
    blog_cleanup_rot_files(async_rot_path, 4u);

    blog_logger_t *lg_async = blog_logger_create("mt_async", BLOG_LEVEL_INFO, &alloc);
    blog_mem_sink_t ms_async;
    BLOG_CHECK(blog_mem_sink_init(&ms_async, total_expected + 16u, 256u, &alloc));
    BLOG_CHECK(blog_sink_add_mem(lg_async, &ms_async, BLOG_LEVEL_INFO, BLOG_FMT_TEXT) != NULL);
    BLOG_CHECK(blog_sink_add_rotating_file(
        lg_async, async_rot_path, 4096u, 3u, BLOG_LEVEL_INFO, BLOG_FMT_TEXT) != NULL);
    BLOG_CHECK(blog_logger_enable_async(lg_async, 32u));

    for (int t = 0; t < NUM_THREADS; ++t) {
        args[t].lg           = lg_async;
        args[t].worker_idx   = t;
        args[t].iters        = ITERS_PER_THREAD;
        args[t].use_tls_ring = (t % 2 == 1); /* Odd threads batch via lock-free TLS ring */
        BLOG_CHECK(pthread_create(&threads[t], NULL, blog_stress_worker, &args[t]) == 0);
    }
    for (int t = 0; t < NUM_THREADS; ++t) {
        (void)pthread_join(threads[t], NULL);
    }

    blog_logger_flush(lg_async);
    BLOG_CHECK(blog_logger_dropped_count(lg_async) == 0ULL);
    BLOG_CHECK(blog_mem_sink_total_logged(&ms_async) == (uint64_t)total_expected);
    blog_verify_mt_lines(&ms_async, total_expected);

    blog_logger_destroy(lg_async);
    blog_mem_sink_destroy(&ms_async);
    blog_cleanup_rot_files(async_rot_path, 4u);

    BLOG_CHECK(atomic_load(&trk.active_blocks) == 0u);
    BLOG_CHECK(atomic_load(&trk.active_bytes) == 0u);
}

int main(void) {
    blog_test_levels_and_timestamps();
    blog_test_severity_gate_and_macros();
    blog_test_attrs_and_scopes();
    blog_test_filters_formatters_and_sinks();
    blog_test_tls_flight_recorder();
    blog_test_rotating_file_sink();
    blog_test_async_and_backpressure();
    blog_test_multithreaded_stress();

    if (blog_test_fails == 0) {
        printf("PASS: %d/%d assertions succeeded.\n", blog_test_checks, blog_test_checks);
        return 0;
    }
    fprintf(stderr, "FAILED: %d/%d assertions failed.\n", blog_test_fails, blog_test_checks);
    return 1;
}
