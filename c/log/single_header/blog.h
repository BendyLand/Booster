/*
 * single_header/blog.h - Single-Header Pure C11 (+ POSIX pthreads) Boost.Log Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -pthread):
 *     In ONE .c file before including this header:
 *       #define BLOG_IMPLEMENTATION
 *       #include "blog.h"
 *     In all other files:
 *       #include "blog.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -pthread):
 *       #define BLOG_HEADER_ONLY
 *       #include "blog.h"
 */
#ifdef BLOG_HEADER_ONLY
#  ifndef BLOG_STATIC
#    define BLOG_STATIC
#  endif
#  ifndef BLOG_IMPLEMENTATION
#    define BLOG_IMPLEMENTATION
#  endif
#endif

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

#ifdef BLOG_IMPLEMENTATION
#ifndef BLOG_IMPLEMENTATION_INCLUDED
#define BLOG_IMPLEMENTATION_INCLUDED

#define BLOG_AMALGAMATED 1

/* --- Begin blog_internal.h --- */
/*
 * blog_internal.h - Internal data structures & helpers for Boost.Log C11 port
 */

#ifndef BLOG_INTERNAL_H_INCLUDED
#define BLOG_INTERNAL_H_INCLUDED

#include <inttypes.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef BLOG_INTERNAL
#  if defined(BLOG_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BLOG_INTERNAL static __attribute__((unused))
#    else
#      define BLOG_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BLOG_INTERNAL extern __attribute__((visibility("hidden")))
#  else
#    define BLOG_INTERNAL extern
#  endif
#endif

#define BLOG_DEFAULT_ALIGN      (sizeof(void *) > 8u ? sizeof(void *) : 8u)
#define BLOG_CHANNEL_CAP        64u
#define BLOG_TLS_MAX_ATTRS      16u
#define BLOG_TLS_MAX_SCOPES     16u
#define BLOG_TLS_KEY_CAP        64u
#define BLOG_TLS_STR_VAL_CAP    128u
#define BLOG_TLS_SCOPE_CAP      64u
#define BLOG_TLS_RING_CAP       64u
#define BLOG_ENTRY_MAX_ATTRS    24u
#define BLOG_ENTRY_MAX_SCOPES   16u
#define BLOG_ENTRY_MSG_CAP      512u
#define BLOG_ENTRY_POOL_CAP     768u
#define BLOG_FMT_STACK_CAP      2048u

static inline blog_alloc_t *blog_resolve_alloc(blog_alloc_t *a) {
    return a ? a : blog_default_alloc();
}

static inline void *blog_alloc_mem(blog_alloc_t *a, size_t bytes) {
    if (bytes == 0u) {
        bytes = 1u;
    }
    return a->alloc_fn(bytes, BLOG_DEFAULT_ALIGN, a->ctx);
}

static inline void blog_free_mem(blog_alloc_t *a, void *ptr, size_t bytes) {
    if (!ptr) {
        return;
    }
    if (bytes == 0u) {
        bytes = 1u;
    }
    a->free_fn(ptr, bytes, BLOG_DEFAULT_ALIGN, a->ctx);
}

static inline void blog_copy_cstr_trunc(char *dst, size_t dst_cap, const char *src) {
    if (dst_cap == 0u) {
        return;
    }
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t len = strlen(src);
    if (len >= dst_cap) {
        len = dst_cap - 1u;
    }
    if (len > 0u) {
        memcpy(dst, src, len);
    }
    dst[len] = '\0';
}

/* -------------------------------------------------------------------------
 * Self-Contained Packed Record Snapshot (`blog_entry_t`)
 * Used by both the `_Thread_local` flight-recorder ring and the async queue
 * so queued records own all string data without per-record heap mallocs.
 * ------------------------------------------------------------------------- */
typedef struct blog_packed_attr {
    uint16_t key_off;
    uint8_t  type;
    uint8_t  is_null_str;
    union {
        uint16_t str_off;
        int64_t  i64;
        uint64_t u64;
        double   f64;
        bool     b;
    } v;
} blog_packed_attr_t;

typedef struct blog_entry {
    uint64_t           timestamp_ns;
    blog_level_t       level;
    uint32_t           tid;
    int                line;
    uint16_t           message_len;
    uint16_t           pool_used;
    uint16_t           channel_off;
    uint16_t           file_off;
    uint16_t           func_off;
    uint8_t            has_file;
    uint8_t            has_func;
    uint8_t            attr_count;
    uint8_t            scope_depth;
    uint16_t           scope_off[BLOG_ENTRY_MAX_SCOPES];
    blog_packed_attr_t attrs[BLOG_ENTRY_MAX_ATTRS];
    char               message[BLOG_ENTRY_MSG_CAP];
    char               str_pool[BLOG_ENTRY_POOL_CAP];
} blog_entry_t;

/* -------------------------------------------------------------------------
 * Sink & Logger Internal Structures
 * ------------------------------------------------------------------------- */
typedef enum blog_sink_kind {
    BLOG_SINK_FP            = 0,
    BLOG_SINK_MEM           = 1,
    BLOG_SINK_ROTATING_FILE = 2,
    BLOG_SINK_CALLBACK      = 3
} blog_sink_kind_t;

struct blog_sink {
    blog_logger_t     *owner;
    blog_sink_kind_t   kind;
    atomic_int         min_level;
    blog_fmt_kind_t    fmt_kind;
    uint32_t           text_flags;
    blog_filter_fn     filter_fn;
    void              *filter_ctx;
    blog_formatter_fn  custom_fmt_fn;
    void              *custom_fmt_ctx;
    struct blog_sink  *next;
    union {
        struct {
            FILE *fp;
            bool  close_on_destroy;
        } fp_sink;
        struct {
            blog_mem_sink_t *ms;
        } mem_sink;
        struct {
            FILE  *fp;
            char  *base_path;
            size_t base_path_alloc_len;
            size_t max_file_bytes;
            size_t max_backup_files;
            size_t current_bytes;
        } rot_sink;
        struct {
            blog_sink_cb_fn cb;
            void           *ctx;
        } cb_sink;
    } u;
};

struct blog_logger {
    atomic_int           min_level;
    char                 channel[BLOG_CHANNEL_CAP];
    blog_alloc_t        *alloc;

    pthread_mutex_t      sink_mtx;
    blog_sink_t         *sinks_head;
    blog_sink_t         *sinks_tail;
    size_t               sink_count;

    atomic_bool          async_enabled;
    atomic_int           overflow_policy;
    atomic_uint_fast64_t dropped_count;
    pthread_mutex_t      queue_mtx;
    pthread_cond_t       cond_not_empty;
    pthread_cond_t       cond_not_full;
    pthread_cond_t       cond_flushed;
    pthread_t            worker_thread;
    bool                 worker_started;
    bool                 shutting_down;
    blog_entry_t        *queue;
    size_t               queue_cap;
    size_t               queue_head;
    size_t               queue_tail;
    size_t               queue_count;
    uint64_t             enqueued_seq;
    uint64_t             processed_seq;
};

/* -------------------------------------------------------------------------
 * Internal Cross-TU Prototypes
 * ------------------------------------------------------------------------- */
BLOG_INTERNAL void blog_pack_record_to_entry(
    const blog_record_t *rec,
    blog_entry_t        *out_entry);

BLOG_INTERNAL void blog_unpack_entry_to_record(
    const blog_entry_t *entry,
    blog_record_t      *out_rec,
    blog_attr_t        *attr_scratch,
    const char        **scope_scratch);

BLOG_INTERNAL void blog_sinks_dispatch_record(
    blog_logger_t       *logger,
    const blog_record_t *rec);

BLOG_INTERNAL void blog_sinks_dispatch_entry(
    blog_logger_t      *logger,
    const blog_entry_t *entry);

BLOG_INTERNAL void blog_sinks_flush_all_locked(blog_logger_t *logger);
BLOG_INTERNAL void blog_sinks_destroy_all_locked(blog_logger_t *logger);

BLOG_INTERNAL void blog_async_enqueue_or_dispatch(
    blog_logger_t      *logger,
    const blog_entry_t *entry);

BLOG_INTERNAL void blog_async_wait_drained(blog_logger_t *logger);
BLOG_INTERNAL void blog_async_shutdown(blog_logger_t *logger);

#ifdef __cplusplus
}
#endif

#endif /* BLOG_INTERNAL_H_INCLUDED */
/* --- End blog_internal.h --- */

#ifdef __cplusplus
extern "C" {
#endif

/* --- Begin blog_core.c --- */
/*
 * blog_core.c - Allocator, levels, UTC ISO-8601 timestamps, TLS scopes/attrs/ring,
 *               logger lifecycle, and structured record emission
 */


/* -------------------------------------------------------------------------
 * Default Allocator
 * ------------------------------------------------------------------------- */
static void *blog_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0u) {
        bytes = 1u;
    }
    if (align <= 16u) {
        return malloc(bytes);
    }
    if ((align & (align - 1u)) != 0u) {
        size_t p = 16u;
        while (p < align) {
            p <<= 1u;
        }
        align = p;
    }
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) {
        return NULL;
    }
    uintptr_t start = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    return (void *)aligned;
}

static void blog_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) {
        return;
    }
    if (align <= 16u) {
        free(ptr);
    } else {
        free(((void **)ptr)[-1]);
    }
}

static blog_alloc_t blog_g_default_alloc = {
    blog_default_alloc_fn,
    blog_default_free_fn,
    NULL
};

BLOG_API blog_alloc_t *blog_default_alloc(void) {
    return &blog_g_default_alloc;
}

/* -------------------------------------------------------------------------
 * Severity Levels
 * ------------------------------------------------------------------------- */
BLOG_API const char *blog_level_to_str(blog_level_t level) {
    switch (level) {
        case BLOG_LEVEL_TRACE: return "TRACE";
        case BLOG_LEVEL_DEBUG: return "DEBUG";
        case BLOG_LEVEL_INFO:  return "INFO";
        case BLOG_LEVEL_WARN:  return "WARN";
        case BLOG_LEVEL_ERROR: return "ERROR";
        case BLOG_LEVEL_FATAL: return "FATAL";
        case BLOG_LEVEL_OFF:   return "OFF";
        default:               return "UNKNOWN";
    }
}

static char blog_ascii_upper(char c) {
    if (c >= 'a' && c <= 'z') {
        return (char)(c - ('a' - 'A'));
    }
    return c;
}

static bool blog_cstr_ieq(const char *a, const char *b) {
    if (!a || !b) {
        return false;
    }
    while (*a && *b) {
        if (blog_ascii_upper(*a) != blog_ascii_upper(*b)) {
            return false;
        }
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0');
}

BLOG_API bool blog_level_from_str(const char *str, blog_level_t *out_level) {
    if (!str || !out_level) {
        return false;
    }
    if (blog_cstr_ieq(str, "TRACE")) {
        *out_level = BLOG_LEVEL_TRACE;
        return true;
    }
    if (blog_cstr_ieq(str, "DEBUG")) {
        *out_level = BLOG_LEVEL_DEBUG;
        return true;
    }
    if (blog_cstr_ieq(str, "INFO")) {
        *out_level = BLOG_LEVEL_INFO;
        return true;
    }
    if (blog_cstr_ieq(str, "WARN") || blog_cstr_ieq(str, "WARNING")) {
        *out_level = BLOG_LEVEL_WARN;
        return true;
    }
    if (blog_cstr_ieq(str, "ERROR") || blog_cstr_ieq(str, "ERR")) {
        *out_level = BLOG_LEVEL_ERROR;
        return true;
    }
    if (blog_cstr_ieq(str, "FATAL") || blog_cstr_ieq(str, "CRITICAL")) {
        *out_level = BLOG_LEVEL_FATAL;
        return true;
    }
    if (blog_cstr_ieq(str, "OFF")) {
        *out_level = BLOG_LEVEL_OFF;
        return true;
    }
    return false;
}

/* -------------------------------------------------------------------------
 * Self-Contained UTC Nanosecond Clock, Proleptic Gregorian ISO-8601, & Thread ID
 * ------------------------------------------------------------------------- */
BLOG_API uint64_t blog_now_utc_ns(void) {
    struct timespec ts;
    if (timespec_get(&ts, TIME_UTC) == TIME_UTC) {
        return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
    }
    return 0ULL;
}

static void blog_put_2digits(char *dst, uint32_t val) {
    dst[0] = (char)('0' + ((val / 10u) % 10u));
    dst[1] = (char)('0' + (val % 10u));
}

static void blog_put_4digits(char *dst, uint32_t val) {
    dst[0] = (char)('0' + ((val / 1000u) % 10u));
    dst[1] = (char)('0' + ((val / 100u) % 10u));
    dst[2] = (char)('0' + ((val / 10u) % 10u));
    dst[3] = (char)('0' + (val % 10u));
}

static void blog_put_6digits(char *dst, uint32_t val) {
    dst[0] = (char)('0' + ((val / 100000u) % 10u));
    dst[1] = (char)('0' + ((val / 10000u) % 10u));
    dst[2] = (char)('0' + ((val / 1000u) % 10u));
    dst[3] = (char)('0' + ((val / 100u) % 10u));
    dst[4] = (char)('0' + ((val / 10u) % 10u));
    dst[5] = (char)('0' + (val % 10u));
}

BLOG_API size_t blog_format_timestamp_iso8601(uint64_t timestamp_ns, char *buf, size_t buf_cap) {
    if (!buf || buf_cap == 0u) {
        return 0u;
    }

    uint64_t total_sec = timestamp_ns / 1000000000ULL;
    uint32_t usec      = (uint32_t)((timestamp_ns % 1000000000ULL) / 1000ULL);
    int64_t  days      = (int64_t)(total_sec / 86400ULL);
    uint32_t rem_sec   = (uint32_t)(total_sec % 86400ULL);

    uint32_t hour   = rem_sec / 3600u;
    uint32_t minute = (rem_sec % 3600u) / 60u;
    uint32_t second = rem_sec % 60u;

    /* Howard Hinnant's proleptic Gregorian civil-from-days algorithm */
    int64_t  z   = days + 719468LL;
    int64_t  era = (z >= 0 ? z : z - 146096LL) / 146097LL;
    uint32_t doe = (uint32_t)(z - era * 146097LL);
    uint32_t yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    int64_t  yr  = (int64_t)yoe + era * 400LL;
    uint32_t doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    uint32_t mp  = (5u * doy + 2u) / 153u;
    uint32_t dy  = doy - (153u * mp + 2u) / 5u + 1u;
    uint32_t mo  = (mp < 10u) ? (mp + 3u) : (mp - 9u);
    if (mo <= 2u) {
        yr += 1LL;
    }

    uint32_t yr_u = (yr < 0LL) ? 0u : ((yr > 9999LL) ? 9999u : (uint32_t)yr);

    char tmp[28];
    blog_put_4digits(tmp + 0, yr_u);
    tmp[4] = '-';
    blog_put_2digits(tmp + 5, mo);
    tmp[7] = '-';
    blog_put_2digits(tmp + 8, dy);
    tmp[10] = 'T';
    blog_put_2digits(tmp + 11, hour);
    tmp[13] = ':';
    blog_put_2digits(tmp + 14, minute);
    tmp[16] = ':';
    blog_put_2digits(tmp + 17, second);
    tmp[19] = '.';
    blog_put_6digits(tmp + 20, usec);
    tmp[26] = 'Z';
    tmp[27] = '\0';

    size_t copy_len = 27u;
    if (copy_len >= buf_cap) {
        copy_len = buf_cap - 1u;
    }
    if (copy_len > 0u) {
        memcpy(buf, tmp, copy_len);
    }
    buf[copy_len] = '\0';
    return copy_len;
}

static atomic_uint             blog_g_next_tid     = 1u;
static _Thread_local uint32_t  blog_tls_cached_tid = 0u;

BLOG_API uint32_t blog_current_tid(void) {
    if (blog_tls_cached_tid == 0u) {
        blog_tls_cached_tid = (uint32_t)atomic_fetch_add_explicit(
            &blog_g_next_tid, 1u, memory_order_relaxed);
    }
    return blog_tls_cached_tid;
}

/* -------------------------------------------------------------------------
 * Thread-Local Scoped Attributes, Named Scopes, & Flight-Recorder Ring
 * ------------------------------------------------------------------------- */
typedef struct blog_tls_attr_slot {
    char             key[BLOG_TLS_KEY_CAP];
    blog_attr_type_t type;
    bool             str_is_null;
    char             str_val[BLOG_TLS_STR_VAL_CAP];
    union {
        int64_t  i64;
        uint64_t u64;
        double   f64;
        bool     b;
    } scalar;
} blog_tls_attr_slot_t;

typedef struct blog_tls_state {
    blog_tls_attr_slot_t attrs[BLOG_TLS_MAX_ATTRS];
    size_t               attr_count;
    char                 scopes[BLOG_TLS_MAX_SCOPES][BLOG_TLS_SCOPE_CAP];
    size_t               scope_depth;
    bool                 ring_enabled;
    bool                 ring_flushing;
    bool                 ring_auto_flush_init;
    blog_level_t         ring_auto_flush_level;
    size_t               ring_head;
    size_t               ring_count;
    blog_entry_t         ring[BLOG_TLS_RING_CAP];
} blog_tls_state_t;

static _Thread_local blog_tls_state_t blog_tls_state;

BLOG_API bool blog_tls_push_attr(blog_attr_t attr) {
    if (!attr.key || attr.key[0] == '\0') {
        return false;
    }
    if (blog_tls_state.attr_count >= BLOG_TLS_MAX_ATTRS) {
        return false;
    }
    blog_tls_attr_slot_t *slot = &blog_tls_state.attrs[blog_tls_state.attr_count];
    blog_copy_cstr_trunc(slot->key, sizeof(slot->key), attr.key);
    slot->type = attr.type;
    slot->str_is_null = false;
    if (attr.type == BLOG_ATTR_STR) {
        if (!attr.val.str) {
            slot->str_is_null = true;
            slot->str_val[0] = '\0';
        } else {
            blog_copy_cstr_trunc(slot->str_val, sizeof(slot->str_val), attr.val.str);
        }
    } else if (attr.type == BLOG_ATTR_I64) {
        slot->scalar.i64 = attr.val.i64;
    } else if (attr.type == BLOG_ATTR_U64) {
        slot->scalar.u64 = attr.val.u64;
    } else if (attr.type == BLOG_ATTR_F64) {
        slot->scalar.f64 = attr.val.f64;
    } else if (attr.type == BLOG_ATTR_BOOL) {
        slot->scalar.b = attr.val.b;
    }
    blog_tls_state.attr_count++;
    return true;
}

BLOG_API bool blog_tls_pop_attr(void) {
    if (blog_tls_state.attr_count == 0u) {
        return false;
    }
    blog_tls_state.attr_count--;
    return true;
}

BLOG_API void blog_tls_clear_attrs(void) {
    blog_tls_state.attr_count = 0u;
}

BLOG_API size_t blog_tls_attr_depth(void) {
    return blog_tls_state.attr_count;
}

BLOG_API bool blog_tls_push_scope(const char *scope_name) {
    if (!scope_name || scope_name[0] == '\0') {
        return false;
    }
    if (blog_tls_state.scope_depth >= BLOG_TLS_MAX_SCOPES) {
        return false;
    }
    blog_copy_cstr_trunc(
        blog_tls_state.scopes[blog_tls_state.scope_depth],
        BLOG_TLS_SCOPE_CAP,
        scope_name);
    blog_tls_state.scope_depth++;
    return true;
}

BLOG_API bool blog_tls_pop_scope(void) {
    if (blog_tls_state.scope_depth == 0u) {
        return false;
    }
    blog_tls_state.scope_depth--;
    return true;
}

BLOG_API void blog_tls_clear_scopes(void) {
    blog_tls_state.scope_depth = 0u;
}

BLOG_API size_t blog_tls_scope_depth(void) {
    return blog_tls_state.scope_depth;
}

BLOG_API void blog_tls_ring_enable(bool enabled) {
    blog_tls_state.ring_enabled = enabled;
}

BLOG_API bool blog_tls_ring_is_enabled(void) {
    return blog_tls_state.ring_enabled;
}

BLOG_API void blog_tls_ring_set_auto_flush_level(blog_level_t trigger_level) {
    blog_tls_state.ring_auto_flush_level = trigger_level;
    blog_tls_state.ring_auto_flush_init  = true;
}

BLOG_API size_t blog_tls_ring_count(void) {
    return blog_tls_state.ring_count;
}

BLOG_API void blog_tls_ring_clear(void) {
    blog_tls_state.ring_head  = 0u;
    blog_tls_state.ring_count = 0u;
}

BLOG_API size_t blog_tls_ring_flush(blog_logger_t *logger) {
    if (!logger || blog_tls_state.ring_count == 0u || blog_tls_state.ring_flushing) {
        return 0u;
    }
    blog_tls_state.ring_flushing = true;
    size_t count = blog_tls_state.ring_count;
    size_t head  = blog_tls_state.ring_head;
    bool is_async = atomic_load_explicit(&logger->async_enabled, memory_order_acquire);

    for (size_t i = 0u; i < count; ++i) {
        size_t slot = (head + i) % BLOG_TLS_RING_CAP;
        const blog_entry_t *entry = &blog_tls_state.ring[slot];
        if (is_async) {
            blog_async_enqueue_or_dispatch(logger, entry);
        } else {
            blog_sinks_dispatch_entry(logger, entry);
        }
    }

    blog_tls_state.ring_head     = 0u;
    blog_tls_state.ring_count    = 0u;
    blog_tls_state.ring_flushing = false;
    return count;
}

/* -------------------------------------------------------------------------
 * Packing & Unpacking `blog_record_t` <-> `blog_entry_t`
 * ------------------------------------------------------------------------- */
static uint16_t blog_pool_push(blog_entry_t *entry, const char *str, size_t max_chars) {
    if (!str || str[0] == '\0') {
        return 0u;
    }
    size_t len = strlen(str);
    if (len > max_chars) {
        len = max_chars;
    }
    if ((size_t)entry->pool_used + len + 1u > BLOG_ENTRY_POOL_CAP) {
        size_t avail = (entry->pool_used < BLOG_ENTRY_POOL_CAP)
            ? (BLOG_ENTRY_POOL_CAP - (size_t)entry->pool_used - 1u)
            : 0u;
        if (avail == 0u) {
            return 0u;
        }
        len = avail;
    }
    uint16_t off = entry->pool_used;
    memcpy(entry->str_pool + off, str, len);
    entry->str_pool[off + len] = '\0';
    entry->pool_used = (uint16_t)(entry->pool_used + len + 1u);
    return off;
}

BLOG_INTERNAL void blog_pack_record_to_entry(
    const blog_record_t *rec,
    blog_entry_t        *out_entry)
{
    out_entry->timestamp_ns = rec->timestamp_ns;
    out_entry->level        = rec->level;
    out_entry->tid          = rec->tid;
    out_entry->line         = rec->line;

    /* Offset 0 in str_pool is always the NUL empty-string sentinel */
    out_entry->str_pool[0]  = '\0';
    out_entry->pool_used    = 1u;

    size_t msg_len = rec->message ? rec->message_len : 0u;
    if (msg_len >= BLOG_ENTRY_MSG_CAP) {
        msg_len = BLOG_ENTRY_MSG_CAP - 1u;
    }
    if (msg_len > 0u) {
        memcpy(out_entry->message, rec->message, msg_len);
    }
    out_entry->message[msg_len] = '\0';
    out_entry->message_len = (uint16_t)msg_len;

    out_entry->channel_off = blog_pool_push(out_entry, rec->channel, BLOG_CHANNEL_CAP - 1u);

    if (rec->file) {
        size_t flen = strlen(rec->file);
        const char *fsrc = (flen > 127u) ? (rec->file + (flen - 127u)) : rec->file;
        out_entry->has_file = 1u;
        out_entry->file_off = blog_pool_push(out_entry, fsrc, 127u);
    } else {
        out_entry->has_file = 0u;
        out_entry->file_off = 0u;
    }

    if (rec->func) {
        out_entry->has_func = 1u;
        out_entry->func_off = blog_pool_push(out_entry, rec->func, 63u);
    } else {
        out_entry->has_func = 0u;
        out_entry->func_off = 0u;
    }

    size_t sdepth = rec->scope_depth;
    if (sdepth > BLOG_ENTRY_MAX_SCOPES) {
        sdepth = BLOG_ENTRY_MAX_SCOPES;
    }
    for (size_t i = 0u; i < sdepth; ++i) {
        out_entry->scope_off[i] = blog_pool_push(out_entry, rec->scopes[i], BLOG_TLS_SCOPE_CAP - 1u);
    }
    out_entry->scope_depth = (uint8_t)sdepth;

    size_t acount = rec->attr_count;
    if (acount > BLOG_ENTRY_MAX_ATTRS) {
        acount = BLOG_ENTRY_MAX_ATTRS;
    }
    uint8_t packed_n = 0u;
    for (size_t i = 0u; i < acount; ++i) {
        const blog_attr_t *src = &rec->attrs[i];
        if (!src->key || src->key[0] == '\0') {
            continue;
        }
        uint16_t koff = blog_pool_push(out_entry, src->key, BLOG_TLS_KEY_CAP - 1u);
        if (koff == 0u) {
            break; /* str_pool exhausted */
        }
        blog_packed_attr_t *dst = &out_entry->attrs[packed_n];
        dst->key_off     = koff;
        dst->type        = (uint8_t)src->type;
        dst->is_null_str = 0u;
        if (src->type == BLOG_ATTR_STR) {
            if (!src->val.str) {
                dst->is_null_str = 1u;
                dst->v.str_off   = 0u;
            } else {
                dst->v.str_off = blog_pool_push(out_entry, src->val.str, BLOG_TLS_STR_VAL_CAP - 1u);
            }
        } else if (src->type == BLOG_ATTR_I64) {
            dst->v.i64 = src->val.i64;
        } else if (src->type == BLOG_ATTR_U64) {
            dst->v.u64 = src->val.u64;
        } else if (src->type == BLOG_ATTR_F64) {
            dst->v.f64 = src->val.f64;
        } else if (src->type == BLOG_ATTR_BOOL) {
            dst->v.b = src->val.b;
        }
        packed_n++;
    }
    out_entry->attr_count = packed_n;
}

BLOG_INTERNAL void blog_unpack_entry_to_record(
    const blog_entry_t *entry,
    blog_record_t      *out_rec,
    blog_attr_t        *attr_scratch,
    const char        **scope_scratch)
{
    out_rec->timestamp_ns = entry->timestamp_ns;
    out_rec->level        = entry->level;
    out_rec->tid          = entry->tid;
    out_rec->channel      = entry->str_pool + entry->channel_off;
    out_rec->file         = entry->has_file ? (entry->str_pool + entry->file_off) : NULL;
    out_rec->line         = entry->line;
    out_rec->func         = entry->has_func ? (entry->str_pool + entry->func_off) : NULL;
    out_rec->message      = entry->message;
    out_rec->message_len  = (size_t)entry->message_len;

    for (uint8_t i = 0u; i < entry->attr_count; ++i) {
        const blog_packed_attr_t *pa = &entry->attrs[i];
        attr_scratch[i].key  = entry->str_pool + pa->key_off;
        attr_scratch[i].type = (blog_attr_type_t)pa->type;
        if (attr_scratch[i].type == BLOG_ATTR_STR) {
            attr_scratch[i].val.str = pa->is_null_str ? NULL : (entry->str_pool + pa->v.str_off);
        } else if (attr_scratch[i].type == BLOG_ATTR_I64) {
            attr_scratch[i].val.i64 = pa->v.i64;
        } else if (attr_scratch[i].type == BLOG_ATTR_U64) {
            attr_scratch[i].val.u64 = pa->v.u64;
        } else if (attr_scratch[i].type == BLOG_ATTR_F64) {
            attr_scratch[i].val.f64 = pa->v.f64;
        } else if (attr_scratch[i].type == BLOG_ATTR_BOOL) {
            attr_scratch[i].val.b = pa->v.b;
        }
    }
    out_rec->attrs      = (entry->attr_count > 0u) ? attr_scratch : NULL;
    out_rec->attr_count = (size_t)entry->attr_count;

    for (uint8_t i = 0u; i < entry->scope_depth; ++i) {
        scope_scratch[i] = entry->str_pool + entry->scope_off[i];
    }
    out_rec->scopes      = (entry->scope_depth > 0u) ? scope_scratch : NULL;
    out_rec->scope_depth = (size_t)entry->scope_depth;
}

/* -------------------------------------------------------------------------
 * Logger Lifecycle & Severity Gate
 * ------------------------------------------------------------------------- */
BLOG_API blog_logger_t *blog_logger_create(
    const char   *channel,
    blog_level_t  min_level,
    blog_alloc_t *alloc)
{
    if ((int)min_level < (int)BLOG_LEVEL_TRACE || (int)min_level > (int)BLOG_LEVEL_OFF) {
        return NULL;
    }
    blog_alloc_t *resolved = blog_resolve_alloc(alloc);
    blog_logger_t *lg = (blog_logger_t *)blog_alloc_mem(resolved, sizeof(blog_logger_t));
    if (!lg) {
        return NULL;
    }
    memset(lg, 0, sizeof(*lg));
    lg->alloc = resolved;
    atomic_init(&lg->min_level, (int)min_level);
    atomic_init(&lg->async_enabled, false);
    atomic_init(&lg->overflow_policy, (int)BLOG_OVERFLOW_BLOCK);
    atomic_init(&lg->dropped_count, 0ULL);
    blog_copy_cstr_trunc(lg->channel, sizeof(lg->channel), channel ? channel : "");

    if (pthread_mutex_init(&lg->sink_mtx, NULL) != 0) {
        blog_free_mem(resolved, lg, sizeof(blog_logger_t));
        return NULL;
    }
    if (pthread_mutex_init(&lg->queue_mtx, NULL) != 0) {
        pthread_mutex_destroy(&lg->sink_mtx);
        blog_free_mem(resolved, lg, sizeof(blog_logger_t));
        return NULL;
    }
    if (pthread_cond_init(&lg->cond_not_empty, NULL) != 0) {
        pthread_mutex_destroy(&lg->queue_mtx);
        pthread_mutex_destroy(&lg->sink_mtx);
        blog_free_mem(resolved, lg, sizeof(blog_logger_t));
        return NULL;
    }
    if (pthread_cond_init(&lg->cond_not_full, NULL) != 0) {
        pthread_cond_destroy(&lg->cond_not_empty);
        pthread_mutex_destroy(&lg->queue_mtx);
        pthread_mutex_destroy(&lg->sink_mtx);
        blog_free_mem(resolved, lg, sizeof(blog_logger_t));
        return NULL;
    }
    if (pthread_cond_init(&lg->cond_flushed, NULL) != 0) {
        pthread_cond_destroy(&lg->cond_not_full);
        pthread_cond_destroy(&lg->cond_not_empty);
        pthread_mutex_destroy(&lg->queue_mtx);
        pthread_mutex_destroy(&lg->sink_mtx);
        blog_free_mem(resolved, lg, sizeof(blog_logger_t));
        return NULL;
    }
    return lg;
}

BLOG_API void blog_logger_destroy(blog_logger_t *logger) {
    if (!logger) {
        return;
    }
    blog_async_shutdown(logger);

    pthread_mutex_lock(&logger->sink_mtx);
    blog_sinks_destroy_all_locked(logger);
    pthread_mutex_unlock(&logger->sink_mtx);

    pthread_cond_destroy(&logger->cond_flushed);
    pthread_cond_destroy(&logger->cond_not_full);
    pthread_cond_destroy(&logger->cond_not_empty);
    pthread_mutex_destroy(&logger->queue_mtx);
    pthread_mutex_destroy(&logger->sink_mtx);

    blog_alloc_t *a = logger->alloc;
    blog_free_mem(a, logger, sizeof(blog_logger_t));
}

BLOG_API void blog_logger_set_level(blog_logger_t *logger, blog_level_t min_level) {
    if (!logger) {
        return;
    }
    if ((int)min_level < (int)BLOG_LEVEL_TRACE) {
        min_level = BLOG_LEVEL_TRACE;
    } else if ((int)min_level > (int)BLOG_LEVEL_OFF) {
        min_level = BLOG_LEVEL_OFF;
    }
    atomic_store_explicit(&logger->min_level, (int)min_level, memory_order_relaxed);
}

BLOG_API blog_level_t blog_logger_get_level(const blog_logger_t *logger) {
    if (!logger) {
        return BLOG_LEVEL_OFF;
    }
    return (blog_level_t)atomic_load_explicit(&logger->min_level, memory_order_relaxed);
}

BLOG_API const char *blog_logger_channel(const blog_logger_t *logger) {
    if (!logger) {
        return "";
    }
    return logger->channel;
}

BLOG_API bool blog_logger_should_log(const blog_logger_t *logger, blog_level_t level) {
    if (!logger) {
        return false;
    }
    if ((int)level < (int)BLOG_LEVEL_TRACE || (int)level >= (int)BLOG_LEVEL_OFF) {
        return false;
    }
    int min_lvl = atomic_load_explicit(&logger->min_level, memory_order_relaxed);
    return (int)level >= min_lvl;
}

BLOG_API void blog_logger_flush(blog_logger_t *logger) {
    if (!logger) {
        return;
    }
    blog_async_wait_drained(logger);

    pthread_mutex_lock(&logger->sink_mtx);
    blog_sinks_flush_all_locked(logger);
    pthread_mutex_unlock(&logger->sink_mtx);
}

/* -------------------------------------------------------------------------
 * Attribute Merging & Record Emission
 * ------------------------------------------------------------------------- */
static void blog_merge_one_attr(
    blog_attr_t *merged,
    size_t      *merged_count,
    size_t       merged_cap,
    blog_attr_t  item)
{
    if (!item.key || item.key[0] == '\0') {
        return;
    }
    for (size_t i = 0u; i < *merged_count; ++i) {
        if (strcmp(merged[i].key, item.key) == 0) {
            merged[i] = item;
            return;
        }
    }
    if (*merged_count < merged_cap) {
        merged[*merged_count] = item;
        (*merged_count)++;
    }
}

static void blog_emit_core(
    blog_logger_t     *logger,
    blog_level_t       level,
    const char        *file,
    int                line,
    const char        *func,
    const blog_attr_t *attrs,
    size_t             attr_count,
    const char        *msg_str,
    size_t             msg_len)
{
    uint64_t ts_ns = blog_now_utc_ns();
    uint32_t tid   = blog_current_tid();

    blog_attr_t merged_attrs[BLOG_ENTRY_MAX_ATTRS];
    size_t      merged_count = 0u;

    /* 1. Merge thread-local scoped attributes (outermost -> innermost) */
    for (size_t i = 0u; i < blog_tls_state.attr_count; ++i) {
        const blog_tls_attr_slot_t *slot = &blog_tls_state.attrs[i];
        blog_attr_t a;
        a.key  = slot->key;
        a.type = slot->type;
        if (slot->type == BLOG_ATTR_STR) {
            a.val.str = slot->str_is_null ? NULL : slot->str_val;
        } else if (slot->type == BLOG_ATTR_I64) {
            a.val.i64 = slot->scalar.i64;
        } else if (slot->type == BLOG_ATTR_U64) {
            a.val.u64 = slot->scalar.u64;
        } else if (slot->type == BLOG_ATTR_F64) {
            a.val.f64 = slot->scalar.f64;
        } else {
            a.val.b = slot->scalar.b;
        }
        blog_merge_one_attr(merged_attrs, &merged_count, BLOG_ENTRY_MAX_ATTRS, a);
    }

    /* 2. Merge per-record attributes (overriding same-named TLS keys) */
    if (attrs && attr_count > 0u) {
        for (size_t i = 0u; i < attr_count; ++i) {
            blog_merge_one_attr(merged_attrs, &merged_count, BLOG_ENTRY_MAX_ATTRS, attrs[i]);
        }
    }

    const char *scope_ptrs[BLOG_TLS_MAX_SCOPES];
    size_t      sdepth = blog_tls_state.scope_depth;
    for (size_t i = 0u; i < sdepth; ++i) {
        scope_ptrs[i] = blog_tls_state.scopes[i];
    }

    blog_record_t rec;
    rec.timestamp_ns = ts_ns;
    rec.level        = level;
    rec.tid          = tid;
    rec.channel      = logger->channel;
    rec.file         = file;
    rec.line         = line;
    rec.func         = func;
    rec.message      = msg_str ? msg_str : "";
    rec.message_len  = msg_str ? msg_len : 0u;
    rec.attrs        = (merged_count > 0u) ? merged_attrs : NULL;
    rec.attr_count   = merged_count;
    rec.scopes       = (sdepth > 0u) ? scope_ptrs : NULL;
    rec.scope_depth  = sdepth;

    /* Check lock-free thread-local flight-recorder ring mode */
    if (blog_tls_state.ring_enabled && !blog_tls_state.ring_flushing) {
        size_t slot;
        if (blog_tls_state.ring_count < BLOG_TLS_RING_CAP) {
            slot = (blog_tls_state.ring_head + blog_tls_state.ring_count) % BLOG_TLS_RING_CAP;
            blog_tls_state.ring_count++;
        } else {
            slot = blog_tls_state.ring_head;
            blog_tls_state.ring_head = (blog_tls_state.ring_head + 1u) % BLOG_TLS_RING_CAP;
        }
        blog_pack_record_to_entry(&rec, &blog_tls_state.ring[slot]);

        blog_level_t auto_lvl = blog_tls_state.ring_auto_flush_init
            ? blog_tls_state.ring_auto_flush_level
            : BLOG_LEVEL_OFF;
        if ((int)auto_lvl < (int)BLOG_LEVEL_OFF && (int)level >= (int)auto_lvl) {
            (void)blog_tls_ring_flush(logger);
        }
        return;
    }

    /* Check async worker queue vs synchronous dispatch */
    if (atomic_load_explicit(&logger->async_enabled, memory_order_acquire)) {
        blog_entry_t entry;
        blog_pack_record_to_entry(&rec, &entry);
        blog_async_enqueue_or_dispatch(logger, &entry);
    } else {
        blog_sinks_dispatch_record(logger, &rec);
    }
}

BLOG_API void blog_emit_attrs(
    blog_logger_t     *logger,
    blog_level_t       level,
    const char        *file,
    int                line,
    const char        *func,
    const blog_attr_t *attrs,
    size_t             attr_count,
    const char        *msg)
{
    if (!blog_logger_should_log(logger, level)) {
        return;
    }
    const char *safe_msg = msg ? msg : "";
    blog_emit_core(logger, level, file, line, func, attrs, attr_count, safe_msg, strlen(safe_msg));
}

BLOG_API void blog_emit(
    blog_logger_t *logger,
    blog_level_t   level,
    const char    *file,
    int            line,
    const char    *func,
    const char    *msg)
{
    blog_emit_attrs(logger, level, file, line, func, NULL, 0u, msg);
}

BLOG_API void blog_vemitf_attrs(
    blog_logger_t     *logger,
    blog_level_t       level,
    const char        *file,
    int                line,
    const char        *func,
    const blog_attr_t *attrs,
    size_t             attr_count,
    const char        *fmt,
    va_list            ap)
{
    if (!blog_logger_should_log(logger, level)) {
        return;
    }
    if (!fmt) {
        blog_emit_core(logger, level, file, line, func, attrs, attr_count, "", 0u);
        return;
    }

    char stack_buf[1024];
    va_list ap_copy;
    va_copy(ap_copy, ap);
    int n = vsnprintf(stack_buf, sizeof(stack_buf), fmt, ap_copy);
    va_end(ap_copy);

    if (n < 0) {
        blog_emit_core(logger, level, file, line, func, attrs, attr_count, "", 0u);
        return;
    }
    if ((size_t)n < sizeof(stack_buf)) {
        blog_emit_core(logger, level, file, line, func, attrs, attr_count, stack_buf, (size_t)n);
        return;
    }

    /* Large message: allocate full buffer via logger->alloc */
    size_t dyn_cap = (size_t)n + 1u;
    char *dyn_buf = (char *)blog_alloc_mem(logger->alloc, dyn_cap);
    if (!dyn_buf) {
        stack_buf[sizeof(stack_buf) - 1u] = '\0';
        blog_emit_core(
            logger, level, file, line, func, attrs, attr_count,
            stack_buf, sizeof(stack_buf) - 1u);
        return;
    }
    va_list ap_dyn;
    va_copy(ap_dyn, ap);
    (void)vsnprintf(dyn_buf, dyn_cap, fmt, ap_dyn);
    va_end(ap_dyn);

    blog_emit_core(logger, level, file, line, func, attrs, attr_count, dyn_buf, (size_t)n);
    blog_free_mem(logger->alloc, dyn_buf, dyn_cap);
}

BLOG_API void blog_emitf_attrs(
    blog_logger_t     *logger,
    blog_level_t       level,
    const char        *file,
    int                line,
    const char        *func,
    const blog_attr_t *attrs,
    size_t             attr_count,
    const char        *fmt,
    ...)
{
    if (!blog_logger_should_log(logger, level)) {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    blog_vemitf_attrs(logger, level, file, line, func, attrs, attr_count, fmt, ap);
    va_end(ap);
}

BLOG_API void blog_emitf(
    blog_logger_t *logger,
    blog_level_t   level,
    const char    *file,
    int            line,
    const char    *func,
    const char    *fmt,
    ...)
{
    if (!blog_logger_should_log(logger, level)) {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    blog_vemitf_attrs(logger, level, file, line, func, NULL, 0u, fmt, ap);
    va_end(ap);
}
/* --- End blog_core.c --- */

/* --- Begin blog_async.c --- */
/*
 * blog_async.c - Bounded MPSC background worker queue for async logging
 */


static void *blog_async_worker_main(void *arg) {
    blog_logger_t *lg = (blog_logger_t *)arg;

    for (;;) {
        pthread_mutex_lock(&lg->queue_mtx);
        while (lg->queue_count == 0u && !lg->shutting_down) {
            pthread_cond_wait(&lg->cond_not_empty, &lg->queue_mtx);
        }
        if (lg->queue_count == 0u && lg->shutting_down) {
            pthread_cond_broadcast(&lg->cond_flushed);
            pthread_mutex_unlock(&lg->queue_mtx);
            break;
        }

        blog_entry_t item = lg->queue[lg->queue_head];
        lg->queue_head = (lg->queue_head + 1u) % lg->queue_cap;
        lg->queue_count--;
        pthread_cond_signal(&lg->cond_not_full);
        pthread_mutex_unlock(&lg->queue_mtx);

        blog_sinks_dispatch_entry(lg, &item);

        pthread_mutex_lock(&lg->queue_mtx);
        lg->processed_seq++;
        if (lg->processed_seq >= lg->enqueued_seq || lg->queue_count == 0u) {
            pthread_cond_broadcast(&lg->cond_flushed);
        }
        pthread_mutex_unlock(&lg->queue_mtx);
    }

    return NULL;
}

BLOG_API bool blog_logger_enable_async(blog_logger_t *logger, size_t queue_capacity) {
    if (!logger || queue_capacity == 0u) {
        return false;
    }

    pthread_mutex_lock(&logger->queue_mtx);
    if (logger->worker_started) {
        pthread_mutex_unlock(&logger->queue_mtx);
        return true;
    }
    if (queue_capacity > (SIZE_MAX / sizeof(blog_entry_t))) {
        pthread_mutex_unlock(&logger->queue_mtx);
        return false;
    }

    size_t alloc_bytes = queue_capacity * sizeof(blog_entry_t);
    blog_entry_t *q = (blog_entry_t *)blog_alloc_mem(logger->alloc, alloc_bytes);
    if (!q) {
        pthread_mutex_unlock(&logger->queue_mtx);
        return false;
    }

    logger->queue          = q;
    logger->queue_cap      = queue_capacity;
    logger->queue_head     = 0u;
    logger->queue_tail     = 0u;
    logger->queue_count    = 0u;
    logger->enqueued_seq   = 0ULL;
    logger->processed_seq  = 0ULL;
    logger->shutting_down  = false;

    if (pthread_create(&logger->worker_thread, NULL, blog_async_worker_main, logger) != 0) {
        blog_free_mem(logger->alloc, q, alloc_bytes);
        logger->queue     = NULL;
        logger->queue_cap = 0u;
        pthread_mutex_unlock(&logger->queue_mtx);
        return false;
    }

    logger->worker_started = true;
    atomic_store_explicit(&logger->async_enabled, true, memory_order_release);
    pthread_mutex_unlock(&logger->queue_mtx);
    return true;
}

BLOG_API bool blog_logger_is_async(const blog_logger_t *logger) {
    if (!logger) {
        return false;
    }
    return atomic_load_explicit(&logger->async_enabled, memory_order_acquire);
}

BLOG_API void blog_logger_set_overflow_policy(
    blog_logger_t         *logger,
    blog_overflow_policy_t policy)
{
    if (!logger) {
        return;
    }
    if (policy != BLOG_OVERFLOW_BLOCK && policy != BLOG_OVERFLOW_DROP_NEWEST) {
        return;
    }
    atomic_store_explicit(&logger->overflow_policy, (int)policy, memory_order_relaxed);
}

BLOG_API blog_overflow_policy_t blog_logger_get_overflow_policy(const blog_logger_t *logger) {
    if (!logger) {
        return BLOG_OVERFLOW_BLOCK;
    }
    return (blog_overflow_policy_t)atomic_load_explicit(
        &logger->overflow_policy, memory_order_relaxed);
}

BLOG_API uint64_t blog_logger_dropped_count(const blog_logger_t *logger) {
    if (!logger) {
        return 0ULL;
    }
    return (uint64_t)atomic_load_explicit(&logger->dropped_count, memory_order_relaxed);
}

BLOG_INTERNAL void blog_async_enqueue_or_dispatch(
    blog_logger_t      *logger,
    const blog_entry_t *entry)
{
    pthread_mutex_lock(&logger->queue_mtx);
    if (!logger->worker_started || logger->shutting_down) {
        pthread_mutex_unlock(&logger->queue_mtx);
        blog_sinks_dispatch_entry(logger, entry);
        return;
    }

    if (logger->queue_count == logger->queue_cap) {
        int pol = atomic_load_explicit(&logger->overflow_policy, memory_order_relaxed);
        if (pol == (int)BLOG_OVERFLOW_DROP_NEWEST) {
            atomic_fetch_add_explicit(&logger->dropped_count, 1ULL, memory_order_relaxed);
            pthread_mutex_unlock(&logger->queue_mtx);
            return;
        }
        while (logger->queue_count == logger->queue_cap && !logger->shutting_down) {
            pthread_cond_wait(&logger->cond_not_full, &logger->queue_mtx);
        }
        if (logger->shutting_down) {
            pthread_mutex_unlock(&logger->queue_mtx);
            return;
        }
    }

    logger->queue[logger->queue_tail] = *entry;
    logger->queue_tail = (logger->queue_tail + 1u) % logger->queue_cap;
    logger->queue_count++;
    logger->enqueued_seq++;
    pthread_cond_signal(&logger->cond_not_empty);
    pthread_mutex_unlock(&logger->queue_mtx);
}

BLOG_INTERNAL void blog_async_wait_drained(blog_logger_t *logger) {
    if (!atomic_load_explicit(&logger->async_enabled, memory_order_acquire)) {
        return;
    }
    pthread_mutex_lock(&logger->queue_mtx);
    if (logger->worker_started) {
        uint64_t target = logger->enqueued_seq;
        while (logger->processed_seq < target && logger->worker_started) {
            pthread_cond_wait(&logger->cond_flushed, &logger->queue_mtx);
        }
    }
    pthread_mutex_unlock(&logger->queue_mtx);
}

BLOG_INTERNAL void blog_async_shutdown(blog_logger_t *logger) {
    pthread_mutex_lock(&logger->queue_mtx);
    if (!logger->worker_started) {
        pthread_mutex_unlock(&logger->queue_mtx);
        return;
    }
    logger->shutting_down = true;
    atomic_store_explicit(&logger->async_enabled, false, memory_order_release);
    pthread_cond_broadcast(&logger->cond_not_empty);
    pthread_cond_broadcast(&logger->cond_not_full);
    pthread_t th = logger->worker_thread;
    pthread_mutex_unlock(&logger->queue_mtx);

    (void)pthread_join(th, NULL);

    pthread_mutex_lock(&logger->queue_mtx);
    if (logger->queue) {
        blog_free_mem(logger->alloc, logger->queue, logger->queue_cap * sizeof(blog_entry_t));
        logger->queue     = NULL;
        logger->queue_cap = 0u;
    }
    logger->worker_started = false;
    logger->shutting_down  = false;
    pthread_mutex_unlock(&logger->queue_mtx);
}
/* --- End blog_async.c --- */

/* --- Begin blog_format.c --- */
/*
 * blog_format.c - Built-in BLOG_FMT_TEXT and BLOG_FMT_JSONL formatters
 */


typedef struct blog_buf_writer {
    char  *buf;
    size_t cap;
    size_t len;
} blog_buf_writer_t;

static void blog_bw_init(blog_buf_writer_t *w, char *buf, size_t cap) {
    w->buf = buf;
    w->cap = cap;
    w->len = 0u;
    if (buf && cap > 0u) {
        buf[0] = '\0';
    }
}

static void blog_bw_putc(blog_buf_writer_t *w, char ch) {
    if (!w->buf || w->cap < 2u) {
        return;
    }
    if (w->len + 1u < w->cap) {
        w->buf[w->len++] = ch;
        w->buf[w->len]   = '\0';
    }
}

static void blog_bw_putn(blog_buf_writer_t *w, const char *s, size_t n) {
    if (!w->buf || w->cap < 2u || !s || n == 0u) {
        return;
    }
    size_t avail = (w->len + 1u < w->cap) ? (w->cap - 1u - w->len) : 0u;
    if (avail == 0u) {
        return;
    }
    if (n > avail) {
        n = avail;
    }
    memcpy(w->buf + w->len, s, n);
    w->len += n;
    w->buf[w->len] = '\0';
}

static void blog_bw_puts(blog_buf_writer_t *w, const char *s) {
    if (!s) {
        return;
    }
    blog_bw_putn(w, s, strlen(s));
}

static void blog_bw_finish_newline(blog_buf_writer_t *w) {
    if (!w->buf || w->cap == 0u) {
        return;
    }
    if (w->cap == 1u) {
        w->buf[0] = '\0';
        w->len    = 0u;
        return;
    }
    if (w->len == 0u || w->buf[w->len - 1u] != '\n') {
        if (w->len + 1u < w->cap) {
            w->buf[w->len++] = '\n';
            w->buf[w->len]   = '\0';
        } else {
            w->buf[w->cap - 2u] = '\n';
            w->buf[w->cap - 1u] = '\0';
            w->len = w->cap - 1u;
        }
    }
}

static bool blog_f64_is_finite(double d) {
    uint64_t bits = 0ULL;
    memcpy(&bits, &d, sizeof(bits));
    return (bits & 0x7FF0000000000000ULL) != 0x7FF0000000000000ULL;
}

static const char *blog_level_ansi_color(blog_level_t level) {
    switch (level) {
        case BLOG_LEVEL_TRACE: return "\x1b[90m";
        case BLOG_LEVEL_DEBUG: return "\x1b[36m";
        case BLOG_LEVEL_INFO:  return "\x1b[32m";
        case BLOG_LEVEL_WARN:  return "\x1b[33m";
        case BLOG_LEVEL_ERROR: return "\x1b[31m";
        case BLOG_LEVEL_FATAL: return "\x1b[1;35m";
        default:               return "\x1b[0m";
    }
}

static bool blog_text_str_needs_quotes(const char *s) {
    if (s[0] == '\0') {
        return true;
    }
    for (const unsigned char *p = (const unsigned char *)s; *p != 0u; ++p) {
        unsigned char c = *p;
        if (c <= 0x20u || c == '"' || c == '\\' || c == '=') {
            return true;
        }
    }
    return false;
}

static void blog_bw_put_escaped_quoted(blog_buf_writer_t *w, const char *s) {
    static const char blog_hex_digits[] = "0123456789abcdef";
    blog_bw_putc(w, '"');
    if (s) {
        for (const unsigned char *p = (const unsigned char *)s; *p != 0u; ++p) {
            unsigned char c = *p;
            switch (c) {
                case '"':  blog_bw_putn(w, "\\\"", 2u); break;
                case '\\': blog_bw_putn(w, "\\\\", 2u); break;
                case '\b': blog_bw_putn(w, "\\b",  2u); break;
                case '\f': blog_bw_putn(w, "\\f",  2u); break;
                case '\n': blog_bw_putn(w, "\\n",  2u); break;
                case '\r': blog_bw_putn(w, "\\r",  2u); break;
                case '\t': blog_bw_putn(w, "\\t",  2u); break;
                default:
                    if (c < 0x20u) {
                        char esc[6];
                        esc[0] = '\\';
                        esc[1] = 'u';
                        esc[2] = '0';
                        esc[3] = '0';
                        esc[4] = blog_hex_digits[(c >> 4u) & 0x0Fu];
                        esc[5] = blog_hex_digits[c & 0x0Fu];
                        blog_bw_putn(w, esc, 6u);
                    } else {
                        blog_bw_putc(w, (char)c);
                    }
                    break;
            }
        }
    }
    blog_bw_putc(w, '"');
}

static void blog_bw_put_attr_val_text(blog_buf_writer_t *w, const blog_attr_t *a) {
    char num_buf[64];
    switch (a->type) {
        case BLOG_ATTR_STR:
            if (!a->val.str) {
                blog_bw_putn(w, "null", 4u);
            } else if (blog_text_str_needs_quotes(a->val.str)) {
                blog_bw_put_escaped_quoted(w, a->val.str);
            } else {
                blog_bw_puts(w, a->val.str);
            }
            break;
        case BLOG_ATTR_I64: {
            int n = snprintf(num_buf, sizeof(num_buf), "%" PRId64, a->val.i64);
            if (n > 0) {
                blog_bw_putn(w, num_buf, (size_t)n);
            }
            break;
        }
        case BLOG_ATTR_U64: {
            int n = snprintf(num_buf, sizeof(num_buf), "%" PRIu64, a->val.u64);
            if (n > 0) {
                blog_bw_putn(w, num_buf, (size_t)n);
            }
            break;
        }
        case BLOG_ATTR_F64: {
            int n = snprintf(num_buf, sizeof(num_buf), "%.12g", a->val.f64);
            if (n > 0) {
                blog_bw_putn(w, num_buf, (size_t)n);
            }
            break;
        }
        case BLOG_ATTR_BOOL:
            if (a->val.b) {
                blog_bw_putn(w, "true", 4u);
            } else {
                blog_bw_putn(w, "false", 5u);
            }
            break;
    }
}

/*
 * Built-in `BLOG_FMT_TEXT`:
 * `[2026-12-14T20:25:00.123456Z] [INFO] [tid:1] [channel] (file:line) message key=val scope=a->b\n`
 */
BLOG_API size_t blog_format_text(
    const blog_record_t *rec,
    uint32_t             text_flags,
    char                *buf,
    size_t               buf_cap)
{
    if (!rec || !buf || buf_cap == 0u) {
        return 0u;
    }

    blog_buf_writer_t w;
    blog_bw_init(&w, buf, buf_cap);

    char ts_buf[32];
    size_t ts_len = blog_format_timestamp_iso8601(rec->timestamp_ns, ts_buf, sizeof(ts_buf));
    blog_bw_putc(&w, '[');
    blog_bw_putn(&w, ts_buf, ts_len);
    blog_bw_putn(&w, "] [", 3u);

    if ((text_flags & (uint32_t)BLOG_TEXT_COLOR) != 0u) {
        blog_bw_puts(&w, blog_level_ansi_color(rec->level));
        blog_bw_puts(&w, blog_level_to_str(rec->level));
        blog_bw_putn(&w, "\x1b[0m", 4u);
    } else {
        blog_bw_puts(&w, blog_level_to_str(rec->level));
    }
    blog_bw_putn(&w, "] [tid:", 7u);

    char num_buf[32];
    int tid_n = snprintf(num_buf, sizeof(num_buf), "%" PRIu32, rec->tid);
    if (tid_n > 0) {
        blog_bw_putn(&w, num_buf, (size_t)tid_n);
    }
    blog_bw_putn(&w, "] ", 2u);

    if ((text_flags & (uint32_t)BLOG_TEXT_CHANNEL) != 0u &&
        rec->channel && rec->channel[0] != '\0')
    {
        blog_bw_putc(&w, '[');
        blog_bw_puts(&w, rec->channel);
        blog_bw_putn(&w, "] ", 2u);
    }

    if ((text_flags & (uint32_t)BLOG_TEXT_SOURCE_LOC) != 0u &&
        rec->file && rec->file[0] != '\0')
    {
        blog_bw_putc(&w, '(');
        blog_bw_puts(&w, rec->file);
        blog_bw_putc(&w, ':');
        int ln_n = snprintf(num_buf, sizeof(num_buf), "%d", rec->line);
        if (ln_n > 0) {
            blog_bw_putn(&w, num_buf, (size_t)ln_n);
        }
        blog_bw_putn(&w, ") ", 2u);
    }

    if (rec->message && rec->message_len > 0u) {
        blog_bw_putn(&w, rec->message, rec->message_len);
    }

    if ((text_flags & (uint32_t)BLOG_TEXT_ATTRS) != 0u &&
        rec->attrs && rec->attr_count > 0u)
    {
        for (size_t i = 0u; i < rec->attr_count; ++i) {
            const blog_attr_t *a = &rec->attrs[i];
            if (!a->key || a->key[0] == '\0') {
                continue;
            }
            blog_bw_putc(&w, ' ');
            blog_bw_puts(&w, a->key);
            blog_bw_putc(&w, '=');
            blog_bw_put_attr_val_text(&w, a);
        }
    }

    if ((text_flags & (uint32_t)BLOG_TEXT_SCOPE) != 0u &&
        rec->scopes && rec->scope_depth > 0u)
    {
        blog_bw_putn(&w, " scope=", 7u);
        for (size_t i = 0u; i < rec->scope_depth; ++i) {
            if (i > 0u) {
                blog_bw_putn(&w, "->", 2u);
            }
            blog_bw_puts(&w, rec->scopes[i] ? rec->scopes[i] : "");
        }
    }

    blog_bw_finish_newline(&w);
    return w.len;
}

/*
 * Built-in `BLOG_FMT_JSONL`:
 * `{"ts":"...","level":"INFO","tid":1,"channel":"...","msg":"...","attrs":{...}}\n`
 */
BLOG_API size_t blog_format_jsonl(
    const blog_record_t *rec,
    char                *buf,
    size_t               buf_cap)
{
    if (!rec || !buf || buf_cap == 0u) {
        return 0u;
    }

    blog_buf_writer_t w;
    blog_bw_init(&w, buf, buf_cap);

    char ts_buf[32];
    size_t ts_len = blog_format_timestamp_iso8601(rec->timestamp_ns, ts_buf, sizeof(ts_buf));

    blog_bw_putn(&w, "{\"ts\":\"", 7u);
    blog_bw_putn(&w, ts_buf, ts_len);
    blog_bw_putn(&w, "\",\"level\":\"", 11u);
    blog_bw_puts(&w, blog_level_to_str(rec->level));
    blog_bw_putn(&w, "\",\"tid\":", 8u);

    char num_buf[64];
    int tid_n = snprintf(num_buf, sizeof(num_buf), "%" PRIu32, rec->tid);
    if (tid_n > 0) {
        blog_bw_putn(&w, num_buf, (size_t)tid_n);
    }

    blog_bw_putn(&w, ",\"channel\":", 11u);
    blog_bw_put_escaped_quoted(&w, rec->channel ? rec->channel : "");

    blog_bw_putn(&w, ",\"msg\":", 7u);
    blog_bw_put_escaped_quoted(&w, rec->message ? rec->message : "");

    blog_bw_putn(&w, ",\"attrs\":{", 10u);
    if (rec->attrs && rec->attr_count > 0u) {
        bool first = true;
        for (size_t i = 0u; i < rec->attr_count; ++i) {
            const blog_attr_t *a = &rec->attrs[i];
            if (!a->key || a->key[0] == '\0') {
                continue;
            }
            if (!first) {
                blog_bw_putc(&w, ',');
            }
            first = false;
            blog_bw_put_escaped_quoted(&w, a->key);
            blog_bw_putc(&w, ':');
            switch (a->type) {
                case BLOG_ATTR_STR:
                    if (!a->val.str) {
                        blog_bw_putn(&w, "null", 4u);
                    } else {
                        blog_bw_put_escaped_quoted(&w, a->val.str);
                    }
                    break;
                case BLOG_ATTR_I64: {
                    int n = snprintf(num_buf, sizeof(num_buf), "%" PRId64, a->val.i64);
                    if (n > 0) {
                        blog_bw_putn(&w, num_buf, (size_t)n);
                    }
                    break;
                }
                case BLOG_ATTR_U64: {
                    int n = snprintf(num_buf, sizeof(num_buf), "%" PRIu64, a->val.u64);
                    if (n > 0) {
                        blog_bw_putn(&w, num_buf, (size_t)n);
                    }
                    break;
                }
                case BLOG_ATTR_F64:
                    if (blog_f64_is_finite(a->val.f64)) {
                        int n = snprintf(num_buf, sizeof(num_buf), "%.15g", a->val.f64);
                        if (n > 0) {
                            blog_bw_putn(&w, num_buf, (size_t)n);
                        }
                    } else {
                        blog_bw_putn(&w, "null", 4u);
                    }
                    break;
                case BLOG_ATTR_BOOL:
                    if (a->val.b) {
                        blog_bw_putn(&w, "true", 4u);
                    } else {
                        blog_bw_putn(&w, "false", 5u);
                    }
                    break;
            }
        }
    }
    blog_bw_putc(&w, '}');

    if (rec->scopes && rec->scope_depth > 0u) {
        blog_bw_putn(&w, ",\"scope\":[", 10u);
        for (size_t i = 0u; i < rec->scope_depth; ++i) {
            if (i > 0u) {
                blog_bw_putc(&w, ',');
            }
            blog_bw_put_escaped_quoted(&w, rec->scopes[i] ? rec->scopes[i] : "");
        }
        blog_bw_putc(&w, ']');
    }

    if (rec->file && rec->file[0] != '\0') {
        blog_bw_putn(&w, ",\"file\":", 8u);
        blog_bw_put_escaped_quoted(&w, rec->file);
        blog_bw_putn(&w, ",\"line\":", 8u);
        int ln_n = snprintf(num_buf, sizeof(num_buf), "%d", rec->line);
        if (ln_n > 0) {
            blog_bw_putn(&w, num_buf, (size_t)ln_n);
        }
    }

    blog_bw_putn(&w, "}\n", 2u);
    blog_bw_finish_newline(&w);
    return w.len;
}
/* --- End blog_format.c --- */

/* --- Begin blog_sinks.c --- */
/*
 * blog_sinks.c - Console/FILE*, In-Memory Ring, Rotating File, & Callback Sinks
 */


/* -------------------------------------------------------------------------
 * In-Memory Ring / Capture Buffer Sink (`blog_mem_sink_t`)
 * ------------------------------------------------------------------------- */
BLOG_API bool blog_mem_sink_init(
    blog_mem_sink_t *ms,
    size_t           max_lines,
    size_t           max_line_bytes,
    blog_alloc_t    *alloc)
{
    if (!ms) {
        return false;
    }
    memset(ms, 0, sizeof(*ms));
    if (max_lines == 0u) {
        max_lines = 64u;
    }
    if (max_line_bytes < 2u) {
        max_line_bytes = 512u;
    }
    if (max_lines > (SIZE_MAX / max_line_bytes) ||
        max_lines > (SIZE_MAX / sizeof(size_t)))
    {
        return false;
    }

    blog_alloc_t *a = blog_resolve_alloc(alloc);
    size_t buf_bytes = max_lines * max_line_bytes;
    size_t len_bytes = max_lines * sizeof(size_t);

    char   *lbuf  = (char *)blog_alloc_mem(a, buf_bytes);
    size_t *llens = (size_t *)blog_alloc_mem(a, len_bytes);
    if (!lbuf || !llens) {
        if (lbuf) {
            blog_free_mem(a, lbuf, buf_bytes);
        }
        if (llens) {
            blog_free_mem(a, llens, len_bytes);
        }
        return false;
    }
    if (pthread_mutex_init(&ms->mtx, NULL) != 0) {
        blog_free_mem(a, lbuf, buf_bytes);
        blog_free_mem(a, llens, len_bytes);
        return false;
    }

    memset(lbuf, 0, buf_bytes);
    memset(llens, 0, len_bytes);

    ms->lines_buf      = lbuf;
    ms->line_lens      = llens;
    ms->max_lines      = max_lines;
    ms->max_line_bytes = max_line_bytes;
    ms->head           = 0u;
    ms->count          = 0u;
    ms->total_logged   = 0ULL;
    ms->alloc          = a;
    ms->initialized    = true;
    return true;
}

BLOG_API void blog_mem_sink_destroy(blog_mem_sink_t *ms) {
    if (!ms || !ms->initialized) {
        return;
    }
    pthread_mutex_destroy(&ms->mtx);
    blog_free_mem(ms->alloc, ms->lines_buf, ms->max_lines * ms->max_line_bytes);
    blog_free_mem(ms->alloc, ms->line_lens, ms->max_lines * sizeof(size_t));
    memset(ms, 0, sizeof(*ms));
}

BLOG_API void blog_mem_sink_clear(blog_mem_sink_t *ms) {
    if (!ms || !ms->initialized) {
        return;
    }
    pthread_mutex_lock(&ms->mtx);
    ms->head         = 0u;
    ms->count        = 0u;
    ms->total_logged = 0ULL;
    pthread_mutex_unlock(&ms->mtx);
}

BLOG_API size_t blog_mem_sink_count(blog_mem_sink_t *ms) {
    if (!ms || !ms->initialized) {
        return 0u;
    }
    pthread_mutex_lock(&ms->mtx);
    size_t c = ms->count;
    pthread_mutex_unlock(&ms->mtx);
    return c;
}

BLOG_API uint64_t blog_mem_sink_total_logged(blog_mem_sink_t *ms) {
    if (!ms || !ms->initialized) {
        return 0ULL;
    }
    pthread_mutex_lock(&ms->mtx);
    uint64_t tot = ms->total_logged;
    pthread_mutex_unlock(&ms->mtx);
    return tot;
}

BLOG_API size_t blog_mem_sink_copy_line(
    blog_mem_sink_t *ms,
    size_t           line_idx,
    char            *out_buf,
    size_t           buf_cap)
{
    if (!ms || !ms->initialized) {
        return 0u;
    }
    pthread_mutex_lock(&ms->mtx);
    if (line_idx >= ms->count) {
        if (out_buf && buf_cap > 0u) {
            out_buf[0] = '\0';
        }
        pthread_mutex_unlock(&ms->mtx);
        return 0u;
    }
    size_t slot = (ms->head + line_idx) % ms->max_lines;
    const char *src = ms->lines_buf + (slot * ms->max_line_bytes);
    size_t slen = ms->line_lens[slot];
    if (out_buf && buf_cap > 0u) {
        size_t clen = (slen < buf_cap) ? slen : (buf_cap - 1u);
        if (clen > 0u) {
            memcpy(out_buf, src, clen);
        }
        out_buf[clen] = '\0';
    }
    pthread_mutex_unlock(&ms->mtx);
    return slen;
}

BLOG_API const char *blog_mem_sink_peek_line(const blog_mem_sink_t *ms, size_t line_idx) {
    if (!ms || !ms->initialized || line_idx >= ms->count) {
        return NULL;
    }
    size_t slot = (ms->head + line_idx) % ms->max_lines;
    return ms->lines_buf + (slot * ms->max_line_bytes);
}

BLOG_API bool blog_mem_sink_contains(blog_mem_sink_t *ms, const char *substr) {
    if (!ms || !ms->initialized || !substr) {
        return false;
    }
    pthread_mutex_lock(&ms->mtx);
    bool found = false;
    for (size_t i = 0u; i < ms->count; ++i) {
        size_t slot = (ms->head + i) % ms->max_lines;
        const char *line_ptr = ms->lines_buf + (slot * ms->max_line_bytes);
        if (strstr(line_ptr, substr) != NULL) {
            found = true;
            break;
        }
    }
    pthread_mutex_unlock(&ms->mtx);
    return found;
}

static void blog_mem_sink_append(blog_mem_sink_t *ms, const char *line_str, size_t line_len) {
    if (!ms || !ms->initialized || !line_str) {
        return;
    }
    pthread_mutex_lock(&ms->mtx);
    size_t slot;
    if (ms->count < ms->max_lines) {
        slot = (ms->head + ms->count) % ms->max_lines;
        ms->count++;
    } else {
        slot = ms->head;
        ms->head = (ms->head + 1u) % ms->max_lines;
    }
    char *dst = ms->lines_buf + (slot * ms->max_line_bytes);
    size_t clen = (line_len < ms->max_line_bytes) ? line_len : (ms->max_line_bytes - 1u);
    if (clen > 0u) {
        memcpy(dst, line_str, clen);
    }
    dst[clen] = '\0';
    ms->line_lens[slot] = clen;
    ms->total_logged++;
    pthread_mutex_unlock(&ms->mtx);
}

/* -------------------------------------------------------------------------
 * Rotating File Sink Mechanics
 * ------------------------------------------------------------------------- */
static void blog_rotate_file_now(blog_sink_t *sink, blog_alloc_t *alloc) {
    if (sink->u.rot_sink.fp) {
        (void)fflush(sink->u.rot_sink.fp);
        (void)fclose(sink->u.rot_sink.fp);
        sink->u.rot_sink.fp = NULL;
    }

    const char *base = sink->u.rot_sink.base_path;
    size_t max_bkp   = sink->u.rot_sink.max_backup_files;
    size_t path_cap  = sink->u.rot_sink.base_path_alloc_len + 32u;

    char  stack_src[512];
    char  stack_dst[512];
    char *dyn_paths = NULL;
    char *p_src = stack_src;
    char *p_dst = stack_dst;

    if (path_cap > sizeof(stack_src)) {
        dyn_paths = (char *)blog_alloc_mem(alloc, path_cap * 2u);
        if (dyn_paths) {
            p_src = dyn_paths;
            p_dst = dyn_paths + path_cap;
        }
    }

    if (max_bkp == 0u) {
        (void)remove(base);
    } else if (path_cap <= sizeof(stack_src) || dyn_paths != NULL) {
        (void)snprintf(p_dst, path_cap, "%s.%zu", base, max_bkp);
        (void)remove(p_dst);

        for (size_t k = max_bkp; k > 1u; --k) {
            (void)snprintf(p_src, path_cap, "%s.%zu", base, k - 1u);
            (void)snprintf(p_dst, path_cap, "%s.%zu", base, k);
            (void)rename(p_src, p_dst);
        }

        (void)snprintf(p_dst, path_cap, "%s.1", base);
        (void)rename(base, p_dst);
    }

    if (dyn_paths) {
        blog_free_mem(alloc, dyn_paths, path_cap * 2u);
    }

    sink->u.rot_sink.fp            = fopen(base, "wb");
    sink->u.rot_sink.current_bytes = 0u;
}

/* -------------------------------------------------------------------------
 * Sink Creation, Destruction, & Registration
 * ------------------------------------------------------------------------- */
static blog_sink_t *blog_sink_alloc_base(
    blog_logger_t   *logger,
    blog_sink_kind_t kind,
    blog_level_t     min_level,
    blog_fmt_kind_t  fmt)
{
    if (!logger) {
        return NULL;
    }
    if ((int)min_level < (int)BLOG_LEVEL_TRACE) {
        min_level = BLOG_LEVEL_TRACE;
    } else if ((int)min_level > (int)BLOG_LEVEL_OFF) {
        min_level = BLOG_LEVEL_OFF;
    }
    blog_sink_t *s = (blog_sink_t *)blog_alloc_mem(logger->alloc, sizeof(blog_sink_t));
    if (!s) {
        return NULL;
    }
    memset(s, 0, sizeof(*s));
    s->owner      = logger;
    s->kind       = kind;
    atomic_init(&s->min_level, (int)min_level);
    s->fmt_kind   = fmt;
    s->text_flags = (uint32_t)BLOG_TEXT_DEFAULT;
    return s;
}

static void blog_logger_attach_sink(blog_logger_t *logger, blog_sink_t *sink) {
    pthread_mutex_lock(&logger->sink_mtx);
    sink->next = NULL;
    if (!logger->sinks_head) {
        logger->sinks_head = sink;
        logger->sinks_tail = sink;
    } else {
        logger->sinks_tail->next = sink;
        logger->sinks_tail       = sink;
    }
    logger->sink_count++;
    pthread_mutex_unlock(&logger->sink_mtx);
}

static void blog_sink_destroy_single(blog_logger_t *logger, blog_sink_t *s) {
    if (s->kind == BLOG_SINK_FP) {
        if (s->u.fp_sink.fp) {
            (void)fflush(s->u.fp_sink.fp);
            if (s->u.fp_sink.close_on_destroy) {
                (void)fclose(s->u.fp_sink.fp);
            }
        }
    } else if (s->kind == BLOG_SINK_ROTATING_FILE) {
        if (s->u.rot_sink.fp) {
            (void)fflush(s->u.rot_sink.fp);
            (void)fclose(s->u.rot_sink.fp);
        }
        if (s->u.rot_sink.base_path) {
            blog_free_mem(logger->alloc, s->u.rot_sink.base_path, s->u.rot_sink.base_path_alloc_len);
        }
    }
    blog_free_mem(logger->alloc, s, sizeof(blog_sink_t));
}

BLOG_API blog_sink_t *blog_sink_add_fp(
    blog_logger_t  *logger,
    FILE           *fp,
    bool            close_on_destroy,
    blog_level_t    min_level,
    blog_fmt_kind_t fmt)
{
    if (!logger || !fp) {
        return NULL;
    }
    blog_sink_t *s = blog_sink_alloc_base(logger, BLOG_SINK_FP, min_level, fmt);
    if (!s) {
        return NULL;
    }
    s->u.fp_sink.fp               = fp;
    s->u.fp_sink.close_on_destroy = close_on_destroy;
    blog_logger_attach_sink(logger, s);
    return s;
}

BLOG_API blog_sink_t *blog_sink_add_console(
    blog_logger_t  *logger,
    bool            use_stderr,
    blog_level_t    min_level,
    blog_fmt_kind_t fmt)
{
    FILE *target_fp = use_stderr ? stderr : stdout;
    return blog_sink_add_fp(logger, target_fp, false, min_level, fmt);
}

BLOG_API blog_sink_t *blog_sink_add_mem(
    blog_logger_t   *logger,
    blog_mem_sink_t *ms,
    blog_level_t     min_level,
    blog_fmt_kind_t  fmt)
{
    if (!logger || !ms || !ms->initialized) {
        return NULL;
    }
    blog_sink_t *s = blog_sink_alloc_base(logger, BLOG_SINK_MEM, min_level, fmt);
    if (!s) {
        return NULL;
    }
    s->u.mem_sink.ms = ms;
    blog_logger_attach_sink(logger, s);
    return s;
}

BLOG_API blog_sink_t *blog_sink_add_rotating_file(
    blog_logger_t  *logger,
    const char     *base_path,
    size_t          max_file_bytes,
    size_t          max_backup_files,
    blog_level_t    min_level,
    blog_fmt_kind_t fmt)
{
    if (!logger || !base_path || base_path[0] == '\0' || max_file_bytes == 0u) {
        return NULL;
    }
    FILE *fp = fopen(base_path, "ab");
    if (!fp) {
        return NULL;
    }
    size_t cur_bytes = 0u;
    if (fseek(fp, 0L, SEEK_END) == 0) {
        long pos = ftell(fp);
        if (pos > 0L) {
            cur_bytes = (size_t)pos;
        }
    }

    size_t path_alloc = strlen(base_path) + 1u;
    char *path_copy = (char *)blog_alloc_mem(logger->alloc, path_alloc);
    if (!path_copy) {
        (void)fclose(fp);
        return NULL;
    }
    memcpy(path_copy, base_path, path_alloc);

    blog_sink_t *s = blog_sink_alloc_base(logger, BLOG_SINK_ROTATING_FILE, min_level, fmt);
    if (!s) {
        blog_free_mem(logger->alloc, path_copy, path_alloc);
        (void)fclose(fp);
        return NULL;
    }
    s->u.rot_sink.fp                  = fp;
    s->u.rot_sink.base_path           = path_copy;
    s->u.rot_sink.base_path_alloc_len = path_alloc;
    s->u.rot_sink.max_file_bytes      = max_file_bytes;
    s->u.rot_sink.max_backup_files    = max_backup_files;
    s->u.rot_sink.current_bytes       = cur_bytes;
    blog_logger_attach_sink(logger, s);
    return s;
}

BLOG_API blog_sink_t *blog_sink_add_callback(
    blog_logger_t  *logger,
    blog_sink_cb_fn cb,
    void           *ctx,
    blog_level_t    min_level,
    blog_fmt_kind_t fmt)
{
    if (!logger || !cb) {
        return NULL;
    }
    blog_sink_t *s = blog_sink_alloc_base(logger, BLOG_SINK_CALLBACK, min_level, fmt);
    if (!s) {
        return NULL;
    }
    s->u.cb_sink.cb  = cb;
    s->u.cb_sink.ctx = ctx;
    blog_logger_attach_sink(logger, s);
    return s;
}

/* -------------------------------------------------------------------------
 * Per-Sink Configuration & Removal
 * ------------------------------------------------------------------------- */
BLOG_API void blog_sink_set_level(blog_sink_t *sink, blog_level_t min_level) {
    if (!sink) {
        return;
    }
    if ((int)min_level < (int)BLOG_LEVEL_TRACE) {
        min_level = BLOG_LEVEL_TRACE;
    } else if ((int)min_level > (int)BLOG_LEVEL_OFF) {
        min_level = BLOG_LEVEL_OFF;
    }
    atomic_store_explicit(&sink->min_level, (int)min_level, memory_order_relaxed);
}

BLOG_API blog_level_t blog_sink_get_level(const blog_sink_t *sink) {
    if (!sink) {
        return BLOG_LEVEL_OFF;
    }
    return (blog_level_t)atomic_load_explicit(&sink->min_level, memory_order_relaxed);
}

BLOG_API void blog_sink_set_filter(blog_sink_t *sink, blog_filter_fn filter, void *ctx) {
    if (!sink || !sink->owner) {
        return;
    }
    pthread_mutex_lock(&sink->owner->sink_mtx);
    sink->filter_fn  = filter;
    sink->filter_ctx = ctx;
    pthread_mutex_unlock(&sink->owner->sink_mtx);
}

BLOG_API void blog_sink_set_text_flags(blog_sink_t *sink, uint32_t text_flags) {
    if (!sink || !sink->owner) {
        return;
    }
    pthread_mutex_lock(&sink->owner->sink_mtx);
    sink->text_flags = text_flags;
    pthread_mutex_unlock(&sink->owner->sink_mtx);
}

BLOG_API uint32_t blog_sink_get_text_flags(const blog_sink_t *sink) {
    if (!sink || !sink->owner) {
        return 0u;
    }
    pthread_mutex_lock(&sink->owner->sink_mtx);
    uint32_t fl = sink->text_flags;
    pthread_mutex_unlock(&sink->owner->sink_mtx);
    return fl;
}

BLOG_API void blog_sink_set_custom_formatter(
    blog_sink_t      *sink,
    blog_formatter_fn formatter,
    void             *ctx)
{
    if (!sink || !sink->owner) {
        return;
    }
    pthread_mutex_lock(&sink->owner->sink_mtx);
    sink->custom_fmt_fn  = formatter;
    sink->custom_fmt_ctx = ctx;
    if (formatter) {
        sink->fmt_kind = BLOG_FMT_CUSTOM;
    }
    pthread_mutex_unlock(&sink->owner->sink_mtx);
}

BLOG_API bool blog_logger_remove_sink(blog_logger_t *logger, blog_sink_t *sink) {
    if (!logger || !sink) {
        return false;
    }
    pthread_mutex_lock(&logger->sink_mtx);
    blog_sink_t *prev = NULL;
    blog_sink_t *cur  = logger->sinks_head;
    while (cur) {
        if (cur == sink) {
            if (prev) {
                prev->next = cur->next;
            } else {
                logger->sinks_head = cur->next;
            }
            if (logger->sinks_tail == cur) {
                logger->sinks_tail = prev;
            }
            logger->sink_count--;
            blog_sink_destroy_single(logger, cur);
            pthread_mutex_unlock(&logger->sink_mtx);
            return true;
        }
        prev = cur;
        cur  = cur->next;
    }
    pthread_mutex_unlock(&logger->sink_mtx);
    return false;
}

BLOG_API size_t blog_logger_sink_count(blog_logger_t *logger) {
    if (!logger) {
        return 0u;
    }
    pthread_mutex_lock(&logger->sink_mtx);
    size_t c = logger->sink_count;
    pthread_mutex_unlock(&logger->sink_mtx);
    return c;
}

/* -------------------------------------------------------------------------
 * Sink Dispatch, Flush, & Cleanup
 * ------------------------------------------------------------------------- */
BLOG_INTERNAL void blog_sinks_dispatch_record(
    blog_logger_t       *logger,
    const blog_record_t *rec)
{
    char   stack_fmt[BLOG_FMT_STACK_CAP];
    char  *dyn_fmt = NULL;
    char  *fmt_buf = stack_fmt;
    size_t fmt_cap = sizeof(stack_fmt);

    if (rec->message_len + 512u >= sizeof(stack_fmt)) {
        size_t need = rec->message_len + 1024u;
        dyn_fmt = (char *)blog_alloc_mem(logger->alloc, need);
        if (dyn_fmt) {
            fmt_buf = dyn_fmt;
            fmt_cap = need;
        }
    }

    pthread_mutex_lock(&logger->sink_mtx);
    for (blog_sink_t *s = logger->sinks_head; s != NULL; s = s->next) {
        int s_lvl = atomic_load_explicit(&s->min_level, memory_order_relaxed);
        if ((int)rec->level < s_lvl || s_lvl >= (int)BLOG_LEVEL_OFF) {
            continue;
        }
        if (s->filter_fn && !s->filter_fn(rec, s->filter_ctx)) {
            continue;
        }

        size_t flen = 0u;
        if (s->fmt_kind == BLOG_FMT_JSONL) {
            flen = blog_format_jsonl(rec, fmt_buf, fmt_cap);
        } else if (s->fmt_kind == BLOG_FMT_CUSTOM && s->custom_fmt_fn) {
            fmt_buf[0] = '\0';
            flen = s->custom_fmt_fn(rec, fmt_buf, fmt_cap, s->custom_fmt_ctx);
            fmt_buf[fmt_cap - 1u] = '\0';
            if (flen >= fmt_cap) {
                flen = strlen(fmt_buf);
            }
        } else {
            flen = blog_format_text(rec, s->text_flags, fmt_buf, fmt_cap);
        }

        switch (s->kind) {
            case BLOG_SINK_FP:
                if (s->u.fp_sink.fp && flen > 0u) {
                    (void)fwrite(fmt_buf, 1u, flen, s->u.fp_sink.fp);
                    (void)fflush(s->u.fp_sink.fp);
                }
                break;

            case BLOG_SINK_MEM:
                blog_mem_sink_append(s->u.mem_sink.ms, fmt_buf, flen);
                break;

            case BLOG_SINK_ROTATING_FILE:
                if (s->u.rot_sink.current_bytes > 0u &&
                    s->u.rot_sink.current_bytes + flen > s->u.rot_sink.max_file_bytes)
                {
                    blog_rotate_file_now(s, logger->alloc);
                }
                if (s->u.rot_sink.fp && flen > 0u) {
                    size_t w = fwrite(fmt_buf, 1u, flen, s->u.rot_sink.fp);
                    (void)fflush(s->u.rot_sink.fp);
                    s->u.rot_sink.current_bytes += w;
                }
                break;

            case BLOG_SINK_CALLBACK:
                if (s->u.cb_sink.cb) {
                    s->u.cb_sink.cb(rec, fmt_buf, flen, s->u.cb_sink.ctx);
                }
                break;
        }
    }
    pthread_mutex_unlock(&logger->sink_mtx);

    if (dyn_fmt) {
        blog_free_mem(logger->alloc, dyn_fmt, fmt_cap);
    }
}

BLOG_INTERNAL void blog_sinks_dispatch_entry(
    blog_logger_t      *logger,
    const blog_entry_t *entry)
{
    blog_record_t rec;
    blog_attr_t   attr_scratch[BLOG_ENTRY_MAX_ATTRS];
    const char   *scope_scratch[BLOG_ENTRY_MAX_SCOPES];
    blog_unpack_entry_to_record(entry, &rec, attr_scratch, scope_scratch);
    blog_sinks_dispatch_record(logger, &rec);
}

BLOG_INTERNAL void blog_sinks_flush_all_locked(blog_logger_t *logger) {
    for (blog_sink_t *s = logger->sinks_head; s != NULL; s = s->next) {
        if (s->kind == BLOG_SINK_FP && s->u.fp_sink.fp) {
            (void)fflush(s->u.fp_sink.fp);
        } else if (s->kind == BLOG_SINK_ROTATING_FILE && s->u.rot_sink.fp) {
            (void)fflush(s->u.rot_sink.fp);
        }
    }
}

BLOG_INTERNAL void blog_sinks_destroy_all_locked(blog_logger_t *logger) {
    blog_sink_t *cur = logger->sinks_head;
    while (cur) {
        blog_sink_t *nxt = cur->next;
        blog_sink_destroy_single(logger, cur);
        cur = nxt;
    }
    logger->sinks_head = NULL;
    logger->sinks_tail = NULL;
    logger->sink_count = 0u;
}
/* --- End blog_sinks.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BLOG_IMPLEMENTATION_INCLUDED */
#endif /* BLOG_IMPLEMENTATION */
