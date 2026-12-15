/*
 * blog.h - Pure C11 (+ POSIX pthreads) Port of Boost.Log
 *
 * Zero-dependency ISO C11 structured, leveled, synchronous & asynchronous
 * logging library (sharing only the common `booster_alloc_t` callback struct
 * signature so `c/container` PMR allocators plug directly into `c/log`):
 *   1. Structured Leveled Logging Core (`blog_logger_t`, `blog_record_t`):
 *      - Fast C11 `<stdatomic.h>` severity check (`blog_logger_should_log`)
 *      - Per-record typed key-value attributes (`STR`, `I64`, `U64`, `F64`, `BOOL`)
 *      - Thread-local scoped attributes & named scopes (`blog_tls_push_attr`,
 *        `blog_tls_push_scope`) automatically merged into emitted records
 *      - Lock-free self-contained UTC proleptic Gregorian ISO-8601 timestamps
 *        (`YYYY-MM-DDTHH:MM:SS.ffffffZ`) and cached `_Thread_local` thread IDs
 *   2. Thread-Local Flight-Recorder Ring & Async Background Worker Queue:
 *      - Lock-free `_Thread_local` trace ring (`blog_tls_ring_enable`,
 *        `blog_tls_ring_flush`) for on-demand crash/error diagnostics
 *      - Bounded MPSC background worker thread (`blog_logger_enable_async`)
 *        with `BLOG_OVERFLOW_BLOCK` and `BLOG_OVERFLOW_DROP_NEWEST` policies
 *   3. Pluggable Formatters, Filters, & Sinks (`blog_sink_t`):
 *      - `BLOG_FMT_TEXT`, `BLOG_FMT_JSONL`, and custom `blog_formatter_fn`
 *      - Console/`FILE *`, thread-safe in-memory capture ring (`blog_mem_sink_t`),
 *        size-based rotating file sink (`base` -> `base.1` .. `base.N`), and
 *        custom callback sinks, each with independent level & filter predicate
 */

#ifndef BLOG_H_INCLUDED
#define BLOG_H_INCLUDED

#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage, Visibility, & Compiler Format-Check Macros
 * ------------------------------------------------------------------------- */
#ifndef BLOG_API
#  if defined(BLOG_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BLOG_API static __attribute__((unused))
#    else
#      define BLOG_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BLOG_SHARED_BUILD)
#      define BLOG_API __declspec(dllexport)
#    elif defined(BLOG_SHARED)
#      define BLOG_API __declspec(dllimport)
#    else
#      define BLOG_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BLOG_API __attribute__((visibility("default")))
#  else
#    define BLOG_API
#  endif
#endif

#ifndef BLOG_PRINTF_ATTR
#  if defined(__GNUC__) || defined(__clang__)
#    define BLOG_PRINTF_ATTR(fmt_idx, arg_idx) \
        __attribute__((__format__(__printf__, fmt_idx, arg_idx)))
#  else
#    define BLOG_PRINTF_ATTR(fmt_idx, arg_idx)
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

typedef booster_alloc_t blog_alloc_t;

BLOG_API blog_alloc_t *blog_default_alloc(void);

/* -------------------------------------------------------------------------
 * 1. Severity Levels, Timestamps, Thread IDs, & Typed Attributes
 * ------------------------------------------------------------------------- */
typedef enum blog_level {
    BLOG_LEVEL_TRACE = 0,
    BLOG_LEVEL_DEBUG = 1,
    BLOG_LEVEL_INFO  = 2,
    BLOG_LEVEL_WARN  = 3,
    BLOG_LEVEL_ERROR = 4,
    BLOG_LEVEL_FATAL = 5,
    BLOG_LEVEL_OFF   = 6
} blog_level_t;

BLOG_API const char *blog_level_to_str(blog_level_t level);
BLOG_API bool        blog_level_from_str(const char *str, blog_level_t *out_level);

/* Self-contained UTC nanosecond clock & proleptic Gregorian ISO-8601 formatter */
BLOG_API uint64_t blog_now_utc_ns(void);
BLOG_API size_t   blog_format_timestamp_iso8601(uint64_t timestamp_ns, char *buf, size_t buf_cap);
BLOG_API uint32_t blog_current_tid(void);

/* Structured Key-Value Attributes */
typedef enum blog_attr_type {
    BLOG_ATTR_STR  = 0,
    BLOG_ATTR_I64  = 1,
    BLOG_ATTR_U64  = 2,
    BLOG_ATTR_F64  = 3,
    BLOG_ATTR_BOOL = 4
} blog_attr_type_t;

typedef struct blog_attr {
    const char      *key;
    blog_attr_type_t type;
    union {
        const char *str;
        int64_t     i64;
        uint64_t    u64;
        double      f64;
        bool        b;
    } val;
} blog_attr_t;

static inline blog_attr_t blog_kv_str(const char *key, const char *val) {
    blog_attr_t a;
    a.key     = key;
    a.type    = BLOG_ATTR_STR;
    a.val.str = val;
    return a;
}

static inline blog_attr_t blog_kv_i64(const char *key, int64_t val) {
    blog_attr_t a;
    a.key     = key;
    a.type    = BLOG_ATTR_I64;
    a.val.i64 = val;
    return a;
}

static inline blog_attr_t blog_kv_u64(const char *key, uint64_t val) {
    blog_attr_t a;
    a.key     = key;
    a.type    = BLOG_ATTR_U64;
    a.val.u64 = val;
    return a;
}

static inline blog_attr_t blog_kv_f64(const char *key, double val) {
    blog_attr_t a;
    a.key     = key;
    a.type    = BLOG_ATTR_F64;
    a.val.f64 = val;
    return a;
}

static inline blog_attr_t blog_kv_bool(const char *key, bool val) {
    blog_attr_t a;
    a.key   = key;
    a.type  = BLOG_ATTR_BOOL;
    a.val.b = val;
    return a;
}

/* -------------------------------------------------------------------------
 * Log Record View (`blog_record_t`)
 * ------------------------------------------------------------------------- */
typedef struct blog_record {
    uint64_t           timestamp_ns;
    blog_level_t       level;
    uint32_t           tid;
    const char        *channel;
    const char        *file;
    int                line;
    const char        *func;
    const char        *message;
    size_t             message_len;
    const blog_attr_t *attrs;
    size_t             attr_count;
    const char *const *scopes;
    size_t             scope_depth;
} blog_record_t;

typedef struct blog_logger blog_logger_t;
typedef struct blog_sink   blog_sink_t;

/* -------------------------------------------------------------------------
 * Logger Lifecycle & Fast Atomic Severity Gate
 * ------------------------------------------------------------------------- */
BLOG_API blog_logger_t *blog_logger_create(
    const char   *channel,
    blog_level_t  min_level,
    blog_alloc_t *alloc);

BLOG_API void         blog_logger_destroy(blog_logger_t *logger);
BLOG_API void         blog_logger_set_level(blog_logger_t *logger, blog_level_t min_level);
BLOG_API blog_level_t blog_logger_get_level(const blog_logger_t *logger);
BLOG_API const char  *blog_logger_channel(const blog_logger_t *logger);
BLOG_API bool         blog_logger_should_log(const blog_logger_t *logger, blog_level_t level);
BLOG_API void         blog_logger_flush(blog_logger_t *logger);

/* -------------------------------------------------------------------------
 * Thread-Local Scoped Attributes & Named Scopes (`boost::log::attributes::named_scope`)
 * ------------------------------------------------------------------------- */
BLOG_API bool   blog_tls_push_attr(blog_attr_t attr);
BLOG_API bool   blog_tls_pop_attr(void);
BLOG_API void   blog_tls_clear_attrs(void);
BLOG_API size_t blog_tls_attr_depth(void);

BLOG_API bool   blog_tls_push_scope(const char *scope_name);
BLOG_API bool   blog_tls_pop_scope(void);
BLOG_API void   blog_tls_clear_scopes(void);
BLOG_API size_t blog_tls_scope_depth(void);

/* -------------------------------------------------------------------------
 * 2A. Per-Thread Flight-Recorder Ring Buffer (`_Thread_local` lock-free ring)
 * ------------------------------------------------------------------------- */
BLOG_API void   blog_tls_ring_enable(bool enabled);
BLOG_API bool   blog_tls_ring_is_enabled(void);
BLOG_API void   blog_tls_ring_set_auto_flush_level(blog_level_t trigger_level);
BLOG_API size_t blog_tls_ring_count(void);
BLOG_API void   blog_tls_ring_clear(void);
BLOG_API size_t blog_tls_ring_flush(blog_logger_t *logger);

/* -------------------------------------------------------------------------
 * 2B. Async Background Worker Queue Mode
 * ------------------------------------------------------------------------- */
typedef enum blog_overflow_policy {
    BLOG_OVERFLOW_BLOCK       = 0,
    BLOG_OVERFLOW_DROP_NEWEST = 1
} blog_overflow_policy_t;

BLOG_API bool                   blog_logger_enable_async(blog_logger_t *logger, size_t queue_capacity);
BLOG_API bool                   blog_logger_is_async(const blog_logger_t *logger);
BLOG_API void                   blog_logger_set_overflow_policy(blog_logger_t *logger, blog_overflow_policy_t policy);
BLOG_API blog_overflow_policy_t blog_logger_get_overflow_policy(const blog_logger_t *logger);
BLOG_API uint64_t               blog_logger_dropped_count(const blog_logger_t *logger);

/* -------------------------------------------------------------------------
 * Record Emission Functions & Strict ISO C11 Variadic Macros
 * ------------------------------------------------------------------------- */
BLOG_API void blog_emit(
    blog_logger_t *logger,
    blog_level_t   level,
    const char    *file,
    int            line,
    const char    *func,
    const char    *msg);

BLOG_API void blog_emit_attrs(
    blog_logger_t     *logger,
    blog_level_t       level,
    const char        *file,
    int                line,
    const char        *func,
    const blog_attr_t *attrs,
    size_t             attr_count,
    const char        *msg);

BLOG_API void blog_emitf(
    blog_logger_t *logger,
    blog_level_t   level,
    const char    *file,
    int            line,
    const char    *func,
    const char    *fmt,
    ...) BLOG_PRINTF_ATTR(6, 7);

BLOG_API void blog_emitf_attrs(
    blog_logger_t     *logger,
    blog_level_t       level,
    const char        *file,
    int                line,
    const char        *func,
    const blog_attr_t *attrs,
    size_t             attr_count,
    const char        *fmt,
    ...) BLOG_PRINTF_ATTR(8, 9);

BLOG_API void blog_vemitf_attrs(
    blog_logger_t     *logger,
    blog_level_t       level,
    const char        *file,
    int                line,
    const char        *func,
    const blog_attr_t *attrs,
    size_t             attr_count,
    const char        *fmt,
    va_list            ap);

/*
 * Strict ISO C11 variadic logging macros (no GNU `##__VA_ARGS__` needed):
 * Both `BLOG_INFO(lg, "hello")` and `BLOG_INFO(lg, "x=%d", 42)` compile
 * cleanly under `-std=c11 -Wpedantic -Werror`.
 */
#define BLOG_LOG(lg, lvl, ...) \
    blog_emitf((lg), (lvl), __FILE__, __LINE__, __func__, __VA_ARGS__)
#define BLOG_TRACE(lg, ...) \
    blog_emitf((lg), BLOG_LEVEL_TRACE, __FILE__, __LINE__, __func__, __VA_ARGS__)
#define BLOG_DEBUG(lg, ...) \
    blog_emitf((lg), BLOG_LEVEL_DEBUG, __FILE__, __LINE__, __func__, __VA_ARGS__)
#define BLOG_INFO(lg, ...) \
    blog_emitf((lg), BLOG_LEVEL_INFO, __FILE__, __LINE__, __func__, __VA_ARGS__)
#define BLOG_WARN(lg, ...) \
    blog_emitf((lg), BLOG_LEVEL_WARN, __FILE__, __LINE__, __func__, __VA_ARGS__)
#define BLOG_ERROR(lg, ...) \
    blog_emitf((lg), BLOG_LEVEL_ERROR, __FILE__, __LINE__, __func__, __VA_ARGS__)
#define BLOG_FATAL(lg, ...) \
    blog_emitf((lg), BLOG_LEVEL_FATAL, __FILE__, __LINE__, __func__, __VA_ARGS__)

#define BLOG_LOG_ATTRS(lg, lvl, attrs, count, ...) \
    blog_emitf_attrs((lg), (lvl), __FILE__, __LINE__, __func__, (attrs), (count), __VA_ARGS__)
#define BLOG_TRACE_ATTRS(lg, attrs, count, ...) \
    blog_emitf_attrs((lg), BLOG_LEVEL_TRACE, __FILE__, __LINE__, __func__, (attrs), (count), __VA_ARGS__)
#define BLOG_DEBUG_ATTRS(lg, attrs, count, ...) \
    blog_emitf_attrs((lg), BLOG_LEVEL_DEBUG, __FILE__, __LINE__, __func__, (attrs), (count), __VA_ARGS__)
#define BLOG_INFO_ATTRS(lg, attrs, count, ...) \
    blog_emitf_attrs((lg), BLOG_LEVEL_INFO, __FILE__, __LINE__, __func__, (attrs), (count), __VA_ARGS__)
#define BLOG_WARN_ATTRS(lg, attrs, count, ...) \
    blog_emitf_attrs((lg), BLOG_LEVEL_WARN, __FILE__, __LINE__, __func__, (attrs), (count), __VA_ARGS__)
#define BLOG_ERROR_ATTRS(lg, attrs, count, ...) \
    blog_emitf_attrs((lg), BLOG_LEVEL_ERROR, __FILE__, __LINE__, __func__, (attrs), (count), __VA_ARGS__)
#define BLOG_FATAL_ATTRS(lg, attrs, count, ...) \
    blog_emitf_attrs((lg), BLOG_LEVEL_FATAL, __FILE__, __LINE__, __func__, (attrs), (count), __VA_ARGS__)

/* -------------------------------------------------------------------------
 * 3. Formatters, Filters, & Pluggable Sinks (`blog_sink_t`)
 * ------------------------------------------------------------------------- */
typedef enum blog_fmt_kind {
    BLOG_FMT_TEXT   = 0,
    BLOG_FMT_JSONL  = 1,
    BLOG_FMT_CUSTOM = 2
} blog_fmt_kind_t;

typedef enum blog_text_flags {
    BLOG_TEXT_NONE       = 0u,
    BLOG_TEXT_SOURCE_LOC = (1u << 0),
    BLOG_TEXT_SCOPE      = (1u << 1),
    BLOG_TEXT_COLOR      = (1u << 2),
    BLOG_TEXT_CHANNEL    = (1u << 3),
    BLOG_TEXT_ATTRS      = (1u << 4),
    BLOG_TEXT_DEFAULT    = ((1u << 0) | (1u << 1) | (1u << 3) | (1u << 4))
} blog_text_flags_t;

/* Return `true` to accept record, `false` to filter it out for this sink */
typedef bool (*blog_filter_fn)(const blog_record_t *rec, void *ctx);

/*
 * Format `rec` into `buf` (size `buf_cap` >= 2), NUL-terminate, and return
 * the number of bytes written (excluding NUL).
 */
typedef size_t (*blog_formatter_fn)(
    const blog_record_t *rec,
    char                *buf,
    size_t               buf_cap,
    void                *ctx);

/* Custom callback sink handler */
typedef void (*blog_sink_cb_fn)(
    const blog_record_t *rec,
    const char          *formatted,
    size_t               formatted_len,
    void                *ctx);

/* Standalone built-in formatter functions (also usable directly) */
BLOG_API size_t blog_format_text(
    const blog_record_t *rec,
    uint32_t             text_flags,
    char                *buf,
    size_t               buf_cap);

BLOG_API size_t blog_format_jsonl(
    const blog_record_t *rec,
    char                *buf,
    size_t               buf_cap);

/* In-Memory Ring / Capture Buffer Sink (`blog_mem_sink_t`) */
typedef struct blog_mem_sink {
    pthread_mutex_t mtx;
    char           *lines_buf;
    size_t         *line_lens;
    size_t          max_lines;
    size_t          max_line_bytes;
    size_t          head;
    size_t          count;
    uint64_t        total_logged;
    blog_alloc_t   *alloc;
    bool            initialized;
} blog_mem_sink_t;

BLOG_API bool        blog_mem_sink_init(
    blog_mem_sink_t *ms,
    size_t           max_lines,
    size_t           max_line_bytes,
    blog_alloc_t    *alloc);

BLOG_API void        blog_mem_sink_destroy(blog_mem_sink_t *ms);
BLOG_API void        blog_mem_sink_clear(blog_mem_sink_t *ms);
BLOG_API size_t      blog_mem_sink_count(blog_mem_sink_t *ms);
BLOG_API uint64_t    blog_mem_sink_total_logged(blog_mem_sink_t *ms);
BLOG_API size_t      blog_mem_sink_copy_line(
    blog_mem_sink_t *ms,
    size_t           line_idx,
    char            *out_buf,
    size_t           buf_cap);
BLOG_API const char *blog_mem_sink_peek_line(const blog_mem_sink_t *ms, size_t line_idx);
BLOG_API bool        blog_mem_sink_contains(blog_mem_sink_t *ms, const char *substr);

/* Built-in Sink Registration */
BLOG_API blog_sink_t *blog_sink_add_console(
    blog_logger_t  *logger,
    bool            use_stderr,
    blog_level_t    min_level,
    blog_fmt_kind_t fmt);

BLOG_API blog_sink_t *blog_sink_add_fp(
    blog_logger_t  *logger,
    FILE           *fp,
    bool            close_on_destroy,
    blog_level_t    min_level,
    blog_fmt_kind_t fmt);

BLOG_API blog_sink_t *blog_sink_add_mem(
    blog_logger_t   *logger,
    blog_mem_sink_t *ms,
    blog_level_t     min_level,
    blog_fmt_kind_t  fmt);

BLOG_API blog_sink_t *blog_sink_add_rotating_file(
    blog_logger_t  *logger,
    const char     *base_path,
    size_t          max_file_bytes,
    size_t          max_backup_files,
    blog_level_t    min_level,
    blog_fmt_kind_t fmt);

BLOG_API blog_sink_t *blog_sink_add_callback(
    blog_logger_t  *logger,
    blog_sink_cb_fn cb,
    void           *ctx,
    blog_level_t    min_level,
    blog_fmt_kind_t fmt);

/* Per-Sink Configuration & Removal */
BLOG_API void         blog_sink_set_level(blog_sink_t *sink, blog_level_t min_level);
BLOG_API blog_level_t blog_sink_get_level(const blog_sink_t *sink);
BLOG_API void         blog_sink_set_filter(blog_sink_t *sink, blog_filter_fn filter, void *ctx);
BLOG_API void         blog_sink_set_text_flags(blog_sink_t *sink, uint32_t text_flags);
BLOG_API uint32_t     blog_sink_get_text_flags(const blog_sink_t *sink);
BLOG_API void         blog_sink_set_custom_formatter(
    blog_sink_t      *sink,
    blog_formatter_fn formatter,
    void             *ctx);

BLOG_API bool         blog_logger_remove_sink(blog_logger_t *logger, blog_sink_t *sink);
BLOG_API size_t       blog_logger_sink_count(blog_logger_t *logger);

#ifdef __cplusplus
}
#endif

#endif /* BLOG_H_INCLUDED */
