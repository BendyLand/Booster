/*
 * blog_format.c - Built-in BLOG_FMT_TEXT and BLOG_FMT_JSONL formatters
 */

#include "blog_internal.h"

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
