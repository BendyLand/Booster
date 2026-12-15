/*
 * blog_internal.h - Internal data structures & helpers for Boost.Log C11 port
 */

#ifndef BLOG_INTERNAL_H_INCLUDED
#define BLOG_INTERNAL_H_INCLUDED

#include "blog.h"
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
