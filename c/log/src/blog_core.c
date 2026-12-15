/*
 * blog_core.c - Allocator, levels, UTC ISO-8601 timestamps, TLS scopes/attrs/ring,
 *               logger lifecycle, and structured record emission
 */

#include "blog_internal.h"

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
