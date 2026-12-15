/*
 * blog_sinks.c - Console/FILE*, In-Memory Ring, Rotating File, & Callback Sinks
 */

#include "blog_internal.h"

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
