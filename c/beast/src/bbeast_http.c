/*
 * bbeast_http.c - Sans-I/O HTTP/1.1 message model, serializer, chunked encoder,
 *                 and incremental state-machine request/response parser
 */

#include "bbeast_internal.h"

/* -------------------------------------------------------------------------
 * Default Allocator & Error Strings
 * ------------------------------------------------------------------------- */
static void *bb_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0) bytes = 1u;
    if (align <= 16u) return malloc(bytes);
    if ((align & (align - 1u)) != 0) {
        size_t p = 16u;
        while (p < align) p <<= 1u;
        align = p;
    }
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) return NULL;
    uintptr_t start = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    return (void *)aligned;
}

static void bb_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) return;
    if (align <= 16u) free(ptr);
    else              free(((void **)ptr)[-1]);
}

static bbeast_alloc_t g_bbeast_default_alloc = { bb_default_alloc_fn, bb_default_free_fn, NULL };

BBEAST_API bbeast_alloc_t *bbeast_default_alloc(void) {
    return &g_bbeast_default_alloc;
}

BBEAST_API const char *bbeast_err_str(bbeast_err_t err) {
    switch (err) {
        case BBEAST_OK:                      return "ok";
        case BBEAST_ERR_NEED_MORE:           return "need more input bytes";
        case BBEAST_ERR_INVALID_ARG:         return "invalid argument";
        case BBEAST_ERR_OOM:                 return "out of memory";
        case BBEAST_ERR_BUFFER_TOO_SMALL:    return "output buffer too small";
        case BBEAST_ERR_BAD_LINE:            return "malformed HTTP line / CRLF";
        case BBEAST_ERR_BAD_METHOD:          return "invalid HTTP method";
        case BBEAST_ERR_BAD_TARGET:          return "invalid HTTP request-target";
        case BBEAST_ERR_BAD_VERSION:         return "unsupported or invalid HTTP version";
        case BBEAST_ERR_BAD_STATUS:          return "invalid HTTP status code";
        case BBEAST_ERR_BAD_HEADER:          return "malformed HTTP header field";
        case BBEAST_ERR_BAD_CONTENT_LENGTH:  return "invalid or conflicting Content-Length";
        case BBEAST_ERR_BAD_CHUNK:           return "malformed HTTP chunked encoding";
        case BBEAST_ERR_HEADER_LIMIT:        return "HTTP header size limit exceeded";
        case BBEAST_ERR_BODY_LIMIT:          return "HTTP body size limit exceeded";
        case BBEAST_ERR_UNEXPECTED_EOF:      return "unexpected EOF inside HTTP message";
        case BBEAST_ERR_WS_HANDSHAKE:        return "WebSocket upgrade handshake failed";
        case BBEAST_ERR_WS_PROTOCOL:         return "WebSocket protocol violation";
        case BBEAST_ERR_WS_MASK_REQUIRED:    return "client WebSocket frame must be masked";
        case BBEAST_ERR_WS_MASK_FORBIDDEN:   return "server WebSocket frame must not be masked";
        case BBEAST_ERR_WS_CONTROL_TOO_LARGE:return "WebSocket control frame exceeds 125 bytes";
        case BBEAST_ERR_WS_FRAGMENTED_CONTROL:return "WebSocket control frame cannot be fragmented";
        case BBEAST_ERR_WS_BAD_CONTINUATION: return "unexpected WebSocket continuation frame";
        case BBEAST_ERR_WS_FRAME_LIMIT:      return "WebSocket message size limit exceeded";
        case BBEAST_ERR_WS_INVALID_UTF8:     return "invalid UTF-8 in WebSocket text/close payload";
        case BBEAST_ERR_WS_BAD_CLOSE_CODE:   return "invalid RFC 6455 WebSocket close code";
        default:                             return "error";
    }
}

/* -------------------------------------------------------------------------
 * 1. HTTP/1.1 Message Model (`bbeast_http_msg_t`)
 * ------------------------------------------------------------------------- */
static char *bb_strndup(bbeast_alloc_t *a, const char *s, size_t n) {
    char *p = (char *)bb_alloc(a, n + 1u);
    if (!p) return NULL;
    if (n > 0 && s) memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static void bb_free_str(bbeast_alloc_t *a, char **p, size_t *len) {
    if (*p) {
        bb_free(a, *p, (*len) + 1u);
        *p = NULL;
    }
    *len = 0;
}

static void bb_free_headers(bbeast_alloc_t *a, bbeast_header_t **list, size_t *cnt, size_t *cap) {
    for (size_t i = 0; i < *cnt; ++i) {
        bb_free_str(a, &(*list)[i].name, &(*list)[i].name_len);
        bb_free_str(a, &(*list)[i].value, &(*list)[i].value_len);
    }
    if (*list) {
        bb_free(a, *list, (*cap) * sizeof(bbeast_header_t));
        *list = NULL;
    }
    *cnt = 0;
    *cap = 0;
}

BBEAST_INTERNAL bool bbeast_priv_push_header_list(
    bbeast_alloc_t   *a,
    bbeast_header_t **list,
    size_t           *cnt,
    size_t           *cap,
    const char       *name,
    size_t            name_len,
    const char       *val,
    size_t            val_len)
{
    if (*cnt == *cap) {
        size_t ncap = (*cap == 0) ? 8u : ((*cap) * 2u);
        bbeast_header_t *nl = (bbeast_header_t *)bb_alloc(a, ncap * sizeof(bbeast_header_t));
        if (!nl) return false;
        if (*cnt > 0) memcpy(nl, *list, (*cnt) * sizeof(bbeast_header_t));
        if (*list) bb_free(a, *list, (*cap) * sizeof(bbeast_header_t));
        *list = nl;
        *cap  = ncap;
    }
    char *nd = bb_strndup(a, name, name_len);
    if (!nd) return false;
    char *vd = bb_strndup(a, val, val_len);
    if (!vd) {
        bb_free(a, nd, name_len + 1u);
        return false;
    }
    bbeast_header_t *dst = &(*list)[(*cnt)++];
    dst->name      = nd;
    dst->name_len  = name_len;
    dst->value     = vd;
    dst->value_len = val_len;
    return true;
}

BBEAST_API void bbeast_http_msg_init(bbeast_http_msg_t *msg, bool is_request, bbeast_alloc_t *alloc) {
    if (!msg) return;
    memset(msg, 0, sizeof(*msg));
    msg->is_request    = is_request;
    msg->version_major = 1;
    msg->version_minor = 1;
    msg->status        = is_request ? 0 : 200;
    msg->alloc         = bb_resolve_alloc(alloc);
}

BBEAST_API void bbeast_http_msg_clear(bbeast_http_msg_t *msg) {
    if (!msg) return;
    bbeast_alloc_t *a = bb_resolve_alloc(msg->alloc);
    bb_free_str(a, &msg->method, &msg->method_len);
    bb_free_str(a, &msg->target, &msg->target_len);
    bb_free_str(a, &msg->reason, &msg->reason_len);
    for (size_t i = 0; i < msg->header_count; ++i) {
        bb_free_str(a, &msg->headers[i].name, &msg->headers[i].name_len);
        bb_free_str(a, &msg->headers[i].value, &msg->headers[i].value_len);
    }
    msg->header_count = 0;
    for (size_t i = 0; i < msg->trailer_count; ++i) {
        bb_free_str(a, &msg->trailers[i].name, &msg->trailers[i].name_len);
        bb_free_str(a, &msg->trailers[i].value, &msg->trailers[i].value_len);
    }
    msg->trailer_count = 0;
    msg->body_len      = 0;
    if (msg->body) msg->body[0] = '\0';
    msg->status        = msg->is_request ? 0 : 200;
    msg->version_major = 1;
    msg->version_minor = 1;
    msg->chunked       = false;
}

BBEAST_API void bbeast_http_msg_destroy(bbeast_http_msg_t *msg) {
    if (!msg) return;
    bbeast_alloc_t *a = bb_resolve_alloc(msg->alloc);
    bb_free_str(a, &msg->method, &msg->method_len);
    bb_free_str(a, &msg->target, &msg->target_len);
    bb_free_str(a, &msg->reason, &msg->reason_len);
    bb_free_headers(a, &msg->headers, &msg->header_count, &msg->header_cap);
    bb_free_headers(a, &msg->trailers, &msg->trailer_count, &msg->trailer_cap);
    if (msg->body) {
        bb_free(a, msg->body, msg->body_cap);
    }
    memset(msg, 0, sizeof(*msg));
}

BBEAST_API const char *bbeast_http_default_reason(int status) {
    switch (status) {
        case 100: return "Continue";
        case 101: return "Switching Protocols";
        case 200: return "OK";
        case 201: return "Created";
        case 202: return "Accepted";
        case 204: return "No Content";
        case 301: return "Moved Permanently";
        case 302: return "Found";
        case 304: return "Not Modified";
        case 400: return "Bad Request";
        case 401: return "Unauthorized";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 413: return "Payload Too Large";
        case 500: return "Internal Server Error";
        case 502: return "Bad Gateway";
        case 503: return "Service Unavailable";
        default:  return "OK";
    }
}

BBEAST_API bool bbeast_http_set_request(
    bbeast_http_msg_t *msg,
    const char        *method,
    const char        *target,
    int                minor_ver)
{
    if (!msg || !method || !target) return false;
    bbeast_alloc_t *a = bb_resolve_alloc(msg->alloc);
    size_t mlen = strlen(method);
    size_t tlen = strlen(target);
    char *mdup = bb_strndup(a, method, mlen);
    if (!mdup) return false;
    char *tdup = bb_strndup(a, target, tlen);
    if (!tdup) {
        bb_free(a, mdup, mlen + 1u);
        return false;
    }
    bb_free_str(a, &msg->method, &msg->method_len);
    bb_free_str(a, &msg->target, &msg->target_len);
    msg->is_request    = true;
    msg->method        = mdup;
    msg->method_len    = mlen;
    msg->target        = tdup;
    msg->target_len    = tlen;
    msg->version_major = 1;
    msg->version_minor = (minor_ver == 0) ? 0 : 1;
    return true;
}

BBEAST_API bool bbeast_http_set_response(
    bbeast_http_msg_t *msg,
    int                status,
    const char        *reason_or_null,
    int                minor_ver)
{
    if (!msg || status < 100 || status > 999) return false;
    bbeast_alloc_t *a = bb_resolve_alloc(msg->alloc);
    const char *r = reason_or_null ? reason_or_null : bbeast_http_default_reason(status);
    size_t rlen = strlen(r);
    char *rdup = bb_strndup(a, r, rlen);
    if (!rdup) return false;
    bb_free_str(a, &msg->reason, &msg->reason_len);
    msg->is_request    = false;
    msg->status        = status;
    msg->reason        = rdup;
    msg->reason_len    = rlen;
    msg->version_major = 1;
    msg->version_minor = (minor_ver == 0) ? 0 : 1;
    return true;
}

static const char *bb_find_in_headers(
    const bbeast_header_t *list,
    size_t                 count,
    const char            *name,
    size_t                *out_len)
{
    if (out_len) *out_len = 0;
    if (!list || !name) return NULL;
    size_t nlen = strlen(name);
    for (size_t i = 0; i < count; ++i) {
        if (bb_ieq_n(list[i].name, list[i].name_len, name, nlen)) {
            if (out_len) *out_len = list[i].value_len;
            return list[i].value;
        }
    }
    return NULL;
}

BBEAST_API const char *bbeast_http_get_header(const bbeast_http_msg_t *msg, const char *name, size_t *out_len) {
    return msg ? bb_find_in_headers(msg->headers, msg->header_count, name, out_len) : NULL;
}

BBEAST_API const char *bbeast_http_get_trailer(const bbeast_http_msg_t *msg, const char *name, size_t *out_len) {
    return msg ? bb_find_in_headers(msg->trailers, msg->trailer_count, name, out_len) : NULL;
}

BBEAST_API bool bbeast_http_add_header_n(
    bbeast_http_msg_t *msg,
    const char        *name,
    size_t             name_len,
    const char        *value,
    size_t             value_len)
{
    if (!msg || !name || name_len == 0 || (!value && value_len > 0)) return false;
    return bbeast_priv_push_header_list(bb_resolve_alloc(msg->alloc), &msg->headers,
                               &msg->header_count, &msg->header_cap,
                               name, name_len, value ? value : "", value_len);
}

BBEAST_API bool bbeast_http_add_header(bbeast_http_msg_t *msg, const char *name, const char *value) {
    if (!name || !value) return false;
    return bbeast_http_add_header_n(msg, name, strlen(name), value, strlen(value));
}

BBEAST_API bool bbeast_http_set_header(bbeast_http_msg_t *msg, const char *name, const char *value) {
    if (!msg || !name || !value) return false;
    bbeast_alloc_t *a = bb_resolve_alloc(msg->alloc);
    size_t nlen = strlen(name);
    size_t vlen = strlen(value);

    for (size_t i = 0; i < msg->header_count; ++i) {
        if (bb_ieq_n(msg->headers[i].name, msg->headers[i].name_len, name, nlen)) {
            char *vdup = bb_strndup(a, value, vlen);
            if (!vdup) return false;
            bb_free_str(a, &msg->headers[i].value, &msg->headers[i].value_len);
            msg->headers[i].value     = vdup;
            msg->headers[i].value_len = vlen;
            return true;
        }
    }
    return bbeast_http_add_header_n(msg, name, nlen, value, vlen);
}

BBEAST_API bool bbeast_http_append_body(bbeast_http_msg_t *msg, const void *data, size_t len) {
    if (!msg || (len > 0 && !data)) return false;
    if (len == 0) return true;
    bbeast_alloc_t *a = bb_resolve_alloc(msg->alloc);

    size_t needed = msg->body_len + len + 1u;
    if (needed > msg->body_cap) {
        size_t ncap = (msg->body_cap == 0) ? 128u : msg->body_cap;
        while (ncap < needed) ncap *= 2u;
        char *nb = (char *)bb_alloc(a, ncap);
        if (!nb) return false;
        if (msg->body_len > 0 && msg->body) {
            memcpy(nb, msg->body, msg->body_len);
        }
        if (msg->body) bb_free(a, msg->body, msg->body_cap);
        msg->body     = nb;
        msg->body_cap = ncap;
    }
    memcpy(msg->body + msg->body_len, data, len);
    msg->body_len += len;
    msg->body[msg->body_len] = '\0';
    return true;
}

BBEAST_API bool bbeast_http_set_body(bbeast_http_msg_t *msg, const void *data, size_t len) {
    if (!msg) return false;
    msg->body_len = 0;
    if (msg->body) msg->body[0] = '\0';
    return bbeast_http_append_body(msg, data, len);
}

BBEAST_API bool bbeast_http_keep_alive(const bbeast_http_msg_t *msg) {
    if (!msg) return false;
    size_t clen = 0;
    const char *conn = bbeast_http_get_header(msg, "Connection", &clen);
    if (conn) {
        if (bb_header_has_token(conn, clen, "close")) return false;
        if (bb_header_has_token(conn, clen, "keep-alive")) return true;
    }
    return msg->version_major > 1 || (msg->version_major == 1 && msg->version_minor >= 1);
}

/* -------------------------------------------------------------------------
 * HTTP/1.1 Serializer & Chunked Encoders
 * ------------------------------------------------------------------------- */
typedef struct {
    char  *buf;
    size_t cap;
    size_t len;
} bb_writer_t;

static void bb_w_putc(bb_writer_t *w, char c) {
    if (w->buf && w->cap > 0 && w->len + 1u < w->cap) {
        w->buf[w->len] = c;
    }
    w->len++;
}

static void bb_w_putn(bb_writer_t *w, const void *data, size_t n) {
    const char *s = (const char *)data;
    for (size_t i = 0; i < n; ++i) bb_w_putc(w, s[i]);
}

static void bb_w_puts(bb_writer_t *w, const char *s) {
    if (s) bb_w_putn(w, s, strlen(s));
}

BBEAST_API bbeast_err_t bbeast_http_encode_chunk(
    const void *data,
    size_t      len,
    char       *out_buf,
    size_t      out_cap,
    size_t     *out_len)
{
    if (out_len) *out_len = 0;
    if (len > 0 && !data) return BBEAST_ERR_INVALID_ARG;
    if (len == 0) {
        return bbeast_http_encode_final_chunk(NULL, 0, out_buf, out_cap, out_len);
    }

    char hex_hdr[32];
    int hn = snprintf(hex_hdr, sizeof(hex_hdr), "%zx\r\n", len);

    bb_writer_t w = { out_buf, out_cap, 0 };
    bb_w_putn(&w, hex_hdr, (size_t)hn);
    bb_w_putn(&w, data, len);
    bb_w_putn(&w, "\r\n", 2u);

    if (out_buf && out_cap > 0) {
        size_t nul = (w.len < out_cap) ? w.len : (out_cap - 1u);
        out_buf[nul] = '\0';
    }
    if (out_len) *out_len = w.len;
    if (out_buf && out_cap < w.len) return BBEAST_ERR_BUFFER_TOO_SMALL;
    return BBEAST_OK;
}

BBEAST_API bbeast_err_t bbeast_http_encode_final_chunk(
    const bbeast_header_t *trailers,
    size_t                 trailer_count,
    char                  *out_buf,
    size_t                 out_cap,
    size_t                *out_len)
{
    if (out_len) *out_len = 0;
    if (trailer_count > 0 && !trailers) return BBEAST_ERR_INVALID_ARG;

    bb_writer_t w = { out_buf, out_cap, 0 };
    bb_w_putn(&w, "0\r\n", 3u);
    for (size_t i = 0; i < trailer_count; ++i) {
        bb_w_putn(&w, trailers[i].name, trailers[i].name_len);
        bb_w_putn(&w, ": ", 2u);
        bb_w_putn(&w, trailers[i].value, trailers[i].value_len);
        bb_w_putn(&w, "\r\n", 2u);
    }
    bb_w_putn(&w, "\r\n", 2u);

    if (out_buf && out_cap > 0) {
        size_t nul = (w.len < out_cap) ? w.len : (out_cap - 1u);
        out_buf[nul] = '\0';
    }
    if (out_len) *out_len = w.len;
    if (out_buf && out_cap < w.len) return BBEAST_ERR_BUFFER_TOO_SMALL;
    return BBEAST_OK;
}

BBEAST_API bbeast_err_t bbeast_http_serialize(
    const bbeast_http_msg_t *msg,
    char                    *out_buf,
    size_t                   out_cap,
    size_t                  *out_len)
{
    if (out_len) *out_len = 0;
    if (!msg) return BBEAST_ERR_INVALID_ARG;

    bb_writer_t w = { out_buf, out_cap, 0 };
    char line_tmp[64];

    if (msg->is_request) {
        const char *m = msg->method ? msg->method : "GET";
        const char *t = msg->target ? msg->target : "/";
        bb_w_puts(&w, m);
        bb_w_putc(&w, ' ');
        bb_w_puts(&w, t);
        int vn = snprintf(line_tmp, sizeof(line_tmp), " HTTP/%d.%d\r\n",
                          msg->version_major, msg->version_minor);
        bb_w_putn(&w, line_tmp, (size_t)vn);
    } else {
        int status = (msg->status >= 100 && msg->status <= 999) ? msg->status : 200;
        const char *reason = msg->reason ? msg->reason : bbeast_http_default_reason(status);
        int vn = snprintf(line_tmp, sizeof(line_tmp), "HTTP/%d.%d %d ",
                          msg->version_major, msg->version_minor, status);
        bb_w_putn(&w, line_tmp, (size_t)vn);
        bb_w_puts(&w, reason);
        bb_w_putn(&w, "\r\n", 2u);
    }

    bool has_cl = (bbeast_http_get_header(msg, "Content-Length", NULL) != NULL);
    bool has_te = (bbeast_http_get_header(msg, "Transfer-Encoding", NULL) != NULL);

    for (size_t i = 0; i < msg->header_count; ++i) {
        bb_w_putn(&w, msg->headers[i].name, msg->headers[i].name_len);
        bb_w_putn(&w, ": ", 2u);
        bb_w_putn(&w, msg->headers[i].value, msg->headers[i].value_len);
        bb_w_putn(&w, "\r\n", 2u);
    }

    if (msg->chunked) {
        if (!has_te) {
            bb_w_puts(&w, "Transfer-Encoding: chunked\r\n");
        }
    } else if (!has_cl && !has_te) {
        bool bodyless_resp = !msg->is_request &&
                             ((msg->status >= 100 && msg->status < 200) ||
                              msg->status == 204 || msg->status == 304);
        if (msg->body_len > 0 || (!msg->is_request && !bodyless_resp)) {
            int cn = snprintf(line_tmp, sizeof(line_tmp), "Content-Length: %zu\r\n", msg->body_len);
            bb_w_putn(&w, line_tmp, (size_t)cn);
        }
    }

    bb_w_putn(&w, "\r\n", 2u);

    if (msg->chunked) {
        if (msg->body_len > 0) {
            char hex_hdr[32];
            int hn = snprintf(hex_hdr, sizeof(hex_hdr), "%zx\r\n", msg->body_len);
            bb_w_putn(&w, hex_hdr, (size_t)hn);
            bb_w_putn(&w, msg->body, msg->body_len);
            bb_w_putn(&w, "\r\n", 2u);
        }
        bb_w_putn(&w, "0\r\n", 3u);
        for (size_t i = 0; i < msg->trailer_count; ++i) {
            bb_w_putn(&w, msg->trailers[i].name, msg->trailers[i].name_len);
            bb_w_putn(&w, ": ", 2u);
            bb_w_putn(&w, msg->trailers[i].value, msg->trailers[i].value_len);
            bb_w_putn(&w, "\r\n", 2u);
        }
        bb_w_putn(&w, "\r\n", 2u);
    } else if (msg->body_len > 0) {
        bb_w_putn(&w, msg->body, msg->body_len);
    }

    if (out_buf && out_cap > 0) {
        size_t nul = (w.len < out_cap) ? w.len : (out_cap - 1u);
        out_buf[nul] = '\0';
    }
    if (out_len) *out_len = w.len;
    if (out_buf && out_cap <= w.len) return BBEAST_ERR_BUFFER_TOO_SMALL;
    return BBEAST_OK;
}

BBEAST_API char *bbeast_http_serialize_alloc(
    const bbeast_http_msg_t *msg,
    bbeast_alloc_t          *alloc,
    size_t                  *out_len)
{
    size_t need = 0;
    if (bbeast_http_serialize(msg, NULL, 0, &need) != BBEAST_OK) return NULL;
    bbeast_alloc_t *a = bb_resolve_alloc(alloc ? alloc : (msg ? msg->alloc : NULL));
    char *buf = (char *)bb_alloc(a, need + 1u);
    if (!buf) return NULL;
    (void)bbeast_http_serialize(msg, buf, need + 1u, out_len);
    return buf;
}

/* -------------------------------------------------------------------------
 * 2. Sans-I/O Incremental HTTP/1.1 State-Machine Parser
 * ------------------------------------------------------------------------- */
enum {
    HP_START_LINE = 0,
    HP_HEADERS,
    HP_FIXED_BODY,
    HP_CHUNK_SIZE,
    HP_CHUNK_DATA,
    HP_CHUNK_CRLF_R,
    HP_CHUNK_CRLF_N,
    HP_TRAILERS,
    HP_EOF_BODY,
    HP_DONE,
    HP_ERROR
};

static bool bb_is_tchar(char c) {
    unsigned char uc = (unsigned char)c;
    if (isalnum(uc)) return true;
    switch (c) {
        case '!': case '#': case '$': case '%': case '&': case '\'': case '*':
        case '+': case '-': case '.': case '^': case '_': case '`':  case '|': case '~':
            return true;
        default:
            return false;
    }
}

static bool bb_hp_line_push(bbeast_http_parser_t *p, char c) {
    bbeast_alloc_t *a = bb_resolve_alloc(p->msg.alloc);
    if (p->line_len + 2u > p->line_cap) {
        size_t ncap = (p->line_cap == 0) ? 128u : (p->line_cap * 2u);
        char *nb = (char *)bb_alloc(a, ncap);
        if (!nb) return false;
        if (p->line_len > 0) memcpy(nb, p->line_buf, p->line_len);
        if (p->line_buf) bb_free(a, p->line_buf, p->line_cap);
        p->line_buf = nb;
        p->line_cap = ncap;
    }
    p->line_buf[p->line_len++] = c;
    p->line_buf[p->line_len]   = '\0';
    return true;
}

static bbeast_err_t bb_parse_start_line(bbeast_http_parser_t *p, const char *line, size_t len) {
    bbeast_alloc_t *a = bb_resolve_alloc(p->msg.alloc);

    if (p->is_request) {
        /* `METHOD SP request-target SP HTTP/1.x` */
        const char *sp1 = (const char *)memchr(line, ' ', len);
        if (!sp1 || sp1 == line) return BBEAST_ERR_BAD_METHOD;
        size_t mlen = (size_t)(sp1 - line);
        for (size_t i = 0; i < mlen; ++i) {
            if (!bb_is_tchar(line[i])) return BBEAST_ERR_BAD_METHOD;
        }

        const char *tstart = sp1 + 1u;
        size_t rem = len - mlen - 1u;
        const char *sp2 = (const char *)memchr(tstart, ' ', rem);
        if (!sp2 || sp2 == tstart) return BBEAST_ERR_BAD_TARGET;
        size_t tlen = (size_t)(sp2 - tstart);
        for (size_t i = 0; i < tlen; ++i) {
            unsigned char uc = (unsigned char)tstart[i];
            if (uc <= 0x20u || uc == 0x7Fu) return BBEAST_ERR_BAD_TARGET;
        }

        const char *ver = sp2 + 1u;
        size_t vlen = len - (size_t)(ver - line);
        if (vlen != 8u || memcmp(ver, "HTTP/1.", 7u) != 0 || (ver[7] != '0' && ver[7] != '1')) {
            return BBEAST_ERR_BAD_VERSION;
        }

        p->msg.method = bb_strndup(a, line, mlen);
        p->msg.target = bb_strndup(a, tstart, tlen);
        if (!p->msg.method || !p->msg.target) return BBEAST_ERR_OOM;
        p->msg.method_len    = mlen;
        p->msg.target_len    = tlen;
        p->msg.version_major = 1;
        p->msg.version_minor = ver[7] - '0';
        return BBEAST_OK;
    }

    /* Status-line: `HTTP/1.x SP 3DIGIT [SP reason-phrase]` */
    if (len < 12u || memcmp(line, "HTTP/1.", 7u) != 0 ||
        (line[7] != '0' && line[7] != '1') || line[8] != ' ')
    {
        return BBEAST_ERR_BAD_VERSION;
    }
    if (!isdigit((unsigned char)line[9]) ||
        !isdigit((unsigned char)line[10]) ||
        !isdigit((unsigned char)line[11]))
    {
        return BBEAST_ERR_BAD_STATUS;
    }
    int status = (line[9] - '0') * 100 + (line[10] - '0') * 10 + (line[11] - '0');
    if (status < 100) return BBEAST_ERR_BAD_STATUS;

    const char *rstart = "";
    size_t rlen = 0;
    if (len > 12u) {
        if (line[12] != ' ') return BBEAST_ERR_BAD_STATUS;
        rstart = line + 13u;
        rlen   = len - 13u;
    }

    p->msg.version_major = 1;
    p->msg.version_minor = line[7] - '0';
    p->msg.status        = status;
    p->msg.reason        = bb_strndup(a, rstart, rlen);
    if (!p->msg.reason) return BBEAST_ERR_OOM;
    p->msg.reason_len    = rlen;
    return BBEAST_OK;
}

static bbeast_err_t bb_parse_header_field(
    bbeast_alloc_t   *a,
    bbeast_header_t **list,
    size_t           *cnt,
    size_t           *cap,
    const char       *line,
    size_t            len)
{
    const char *colon = (const char *)memchr(line, ':', len);
    if (!colon || colon == line) return BBEAST_ERR_BAD_HEADER;

    size_t nlen = (size_t)(colon - line);
    /* RFC 7230 Section 3.2.4: reject any whitespace before ':' */
    for (size_t i = 0; i < nlen; ++i) {
        if (!bb_is_tchar(line[i])) return BBEAST_ERR_BAD_HEADER;
    }

    size_t vs = nlen + 1u;
    while (vs < len && (line[vs] == ' ' || line[vs] == '\t')) vs++;
    size_t ve = len;
    while (ve > vs && (line[ve - 1u] == ' ' || line[ve - 1u] == '\t')) ve--;

    for (size_t i = vs; i < ve; ++i) {
        unsigned char uc = (unsigned char)line[i];
        if ((uc < 0x20u && uc != '\t') || uc == 0x7Fu) return BBEAST_ERR_BAD_HEADER;
    }

    if (!bbeast_priv_push_header_list(a, list, cnt, cap, line, nlen, line + vs, ve - vs)) {
        return BBEAST_ERR_OOM;
    }
    return BBEAST_OK;
}

static bbeast_err_t bb_finalize_headers(bbeast_http_parser_t *p) {
    p->headers_done       = true;
    p->has_content_length = false;
    p->content_length     = 0;
    bool has_te           = false;
    bool is_chunked       = false;

    for (size_t i = 0; i < p->msg.header_count; ++i) {
        const bbeast_header_t *h = &p->msg.headers[i];
        if (bb_ieq_n(h->name, h->name_len, "Transfer-Encoding", 17u)) {
            has_te = true;
            if (bb_header_has_token(h->value, h->value_len, "chunked")) {
                is_chunked = true;
            }
        } else if (bb_ieq_n(h->name, h->name_len, "Content-Length", 14u)) {
            if (h->value_len == 0) return BBEAST_ERR_BAD_CONTENT_LENGTH;
            uint64_t v = 0;
            for (size_t k = 0; k < h->value_len; ++k) {
                char c = h->value[k];
                if (c < '0' || c > '9') return BBEAST_ERR_BAD_CONTENT_LENGTH;
                uint64_t d = (uint64_t)(c - '0');
                if (v > (UINT64_MAX - d) / 10ULL) return BBEAST_ERR_BAD_CONTENT_LENGTH;
                v = v * 10ULL + d;
            }
            if (p->has_content_length && p->content_length != v) {
                return BBEAST_ERR_BAD_CONTENT_LENGTH;
            }
            p->has_content_length = true;
            p->content_length     = v;
        }
    }

    /* RFC 7230 Section 3.3.3: reject messages carrying both Transfer-Encoding & Content-Length */
    if (has_te && p->has_content_length) {
        return BBEAST_ERR_BAD_CONTENT_LENGTH;
    }
    if (has_te && !is_chunked) {
        return BBEAST_ERR_BAD_HEADER;
    }
    p->msg.chunked = is_chunked;

    /* Responses without message body (HEAD, 1xx, 204, 304) */
    if (!p->is_request &&
        (p->opts.skip_body ||
         (p->msg.status >= 100 && p->msg.status < 200) ||
         p->msg.status == 204 ||
         p->msg.status == 304))
    {
        p->complete = true;
        p->state    = HP_DONE;
        return BBEAST_OK;
    }

    if (is_chunked) {
        p->state    = HP_CHUNK_SIZE;
        p->line_len = 0;
        return BBEAST_OK;
    }

    if (p->has_content_length) {
        if (p->content_length > (uint64_t)p->opts.max_body_bytes) {
            return BBEAST_ERR_BODY_LIMIT;
        }
        if (p->content_length == 0) {
            p->complete = true;
            p->state    = HP_DONE;
        } else {
            p->body_remaining = p->content_length;
            p->state          = HP_FIXED_BODY;
        }
        return BBEAST_OK;
    }

    if (p->is_request) {
        p->complete = true;
        p->state    = HP_DONE;
        return BBEAST_OK;
    }

    /* Close-delimited HTTP response */
    p->state = HP_EOF_BODY;
    return BBEAST_OK;
}

BBEAST_API void bbeast_http_parser_init(
    bbeast_http_parser_t            *p,
    bool                             is_request,
    const bbeast_http_parser_opts_t *opts,
    bbeast_alloc_t                  *alloc)
{
    if (!p) return;
    memset(p, 0, sizeof(*p));
    p->is_request = is_request;
    if (opts) p->opts = *opts;
    if (p->opts.max_header_bytes == 0) p->opts.max_header_bytes = 16384u;
    if (p->opts.max_body_bytes == 0)   p->opts.max_body_bytes   = 16u * 1024u * 1024u;
    bbeast_http_msg_init(&p->msg, is_request, alloc);
    p->state = HP_START_LINE;
}

BBEAST_API void bbeast_http_parser_reset(bbeast_http_parser_t *p, bool is_request) {
    if (!p) return;
    p->is_request = is_request;
    p->msg.is_request = is_request;
    bbeast_http_msg_clear(&p->msg);
    p->state              = HP_START_LINE;
    p->headers_done       = false;
    p->complete           = false;
    p->line_len           = 0;
    p->header_bytes_seen  = 0;
    p->content_length     = 0;
    p->body_remaining     = 0;
    p->has_content_length = false;
    p->in_chunk_ext       = false;
}

BBEAST_API void bbeast_http_parser_destroy(bbeast_http_parser_t *p) {
    if (!p) return;
    bbeast_alloc_t *a = bb_resolve_alloc(p->msg.alloc);
    if (p->line_buf) bb_free(a, p->line_buf, p->line_cap);
    bbeast_http_msg_destroy(&p->msg);
    memset(p, 0, sizeof(*p));
}

BBEAST_API size_t bbeast_http_parser_consume(
    bbeast_http_parser_t *p,
    const void           *data,
    size_t                len,
    bbeast_err_t         *out_err)
{
    if (!p || (len > 0 && !data)) {
        if (out_err) *out_err = BBEAST_ERR_INVALID_ARG;
        return 0;
    }
    if (p->complete) {
        if (out_err) *out_err = BBEAST_OK;
        return 0;
    }

    const char *in = (const char *)data;
    size_t pos = 0;

    while (pos < len && p->state != HP_DONE && p->state != HP_ERROR) {
        /* Bulk body states */
        if (p->state == HP_FIXED_BODY || p->state == HP_CHUNK_DATA) {
            size_t avail = len - pos;
            size_t take  = ((uint64_t)avail < p->body_remaining) ? avail : (size_t)p->body_remaining;
            if (p->msg.body_len + take > p->opts.max_body_bytes) {
                p->state = HP_ERROR;
                if (out_err) *out_err = BBEAST_ERR_BODY_LIMIT;
                return pos;
            }
            if (!bbeast_http_append_body(&p->msg, in + pos, take)) {
                p->state = HP_ERROR;
                if (out_err) *out_err = BBEAST_ERR_OOM;
                return pos;
            }
            pos               += take;
            p->body_remaining -= take;
            if (p->body_remaining == 0) {
                if (p->state == HP_FIXED_BODY) {
                    p->complete = true;
                    p->state    = HP_DONE;
                    break;
                } else {
                    p->state = HP_CHUNK_CRLF_R;
                }
            }
            continue;
        }

        if (p->state == HP_EOF_BODY) {
            size_t avail = len - pos;
            if (p->msg.body_len + avail > p->opts.max_body_bytes) {
                p->state = HP_ERROR;
                if (out_err) *out_err = BBEAST_ERR_BODY_LIMIT;
                return pos;
            }
            if (!bbeast_http_append_body(&p->msg, in + pos, avail)) {
                p->state = HP_ERROR;
                if (out_err) *out_err = BBEAST_ERR_OOM;
                return pos;
            }
            pos += avail;
            break;
        }

        if (p->state == HP_CHUNK_CRLF_R) {
            if (in[pos++] != '\r') {
                p->state = HP_ERROR;
                if (out_err) *out_err = BBEAST_ERR_BAD_CHUNK;
                return pos;
            }
            p->state = HP_CHUNK_CRLF_N;
            continue;
        }

        if (p->state == HP_CHUNK_CRLF_N) {
            if (in[pos++] != '\n') {
                p->state = HP_ERROR;
                if (out_err) *out_err = BBEAST_ERR_BAD_CHUNK;
                return pos;
            }
            p->state    = HP_CHUNK_SIZE;
            p->line_len = 0;
            continue;
        }

        /* Line-oriented states (`HP_START_LINE`, `HP_HEADERS`, `HP_CHUNK_SIZE`, `HP_TRAILERS`) */
        char c = in[pos++];
        if (p->state == HP_START_LINE || p->state == HP_HEADERS || p->state == HP_TRAILERS) {
            p->header_bytes_seen++;
            if (p->header_bytes_seen > p->opts.max_header_bytes) {
                p->state = HP_ERROR;
                if (out_err) *out_err = BBEAST_ERR_HEADER_LIMIT;
                return pos;
            }
        }

        if (c != '\n') {
            if (!bb_hp_line_push(p, c)) {
                p->state = HP_ERROR;
                if (out_err) *out_err = BBEAST_ERR_OOM;
                return pos;
            }
            continue;
        }

        /* Require strict `\r\n` CRLF framing */
        if (p->line_len == 0 || p->line_buf[p->line_len - 1u] != '\r') {
            p->state = HP_ERROR;
            if (out_err) {
                *out_err = (p->state == HP_CHUNK_SIZE) ? BBEAST_ERR_BAD_CHUNK : BBEAST_ERR_BAD_LINE;
            }
            return pos;
        }
        p->line_len--;
        p->line_buf[p->line_len] = '\0';

        if (p->state == HP_START_LINE) {
            if (p->line_len == 0) {
                /* RFC 7230 Section 3.5: ignore empty CRLF line before start-line */
                continue;
            }
            bbeast_err_t err = bb_parse_start_line(p, p->line_buf, p->line_len);
            p->line_len = 0;
            if (err != BBEAST_OK) {
                p->state = HP_ERROR;
                if (out_err) *out_err = err;
                return pos;
            }
            p->state = HP_HEADERS;
            continue;
        }

        if (p->state == HP_HEADERS) {
            if (p->line_len == 0) {
                bbeast_err_t err = bb_finalize_headers(p);
                if (err != BBEAST_OK) {
                    p->state = HP_ERROR;
                    if (out_err) *out_err = err;
                    return pos;
                }
                continue;
            }
            bbeast_err_t err = bb_parse_header_field(
                bb_resolve_alloc(p->msg.alloc),
                &p->msg.headers, &p->msg.header_count, &p->msg.header_cap,
                p->line_buf, p->line_len);
            p->line_len = 0;
            if (err != BBEAST_OK) {
                p->state = HP_ERROR;
                if (out_err) *out_err = err;
                return pos;
            }
            continue;
        }

        if (p->state == HP_CHUNK_SIZE) {
            /* `1*HEXDIG [ *(SP/HTAB) ";" chunk-ext ]` */
            size_t i = 0;
            uint64_t csz = 0;
            size_t digits = 0;
            while (i < p->line_len) {
                char hc = p->line_buf[i];
                int hv = -1;
                if (hc >= '0' && hc <= '9')      hv = hc - '0';
                else if (hc >= 'a' && hc <= 'f') hv = 10 + (hc - 'a');
                else if (hc >= 'A' && hc <= 'F') hv = 10 + (hc - 'A');
                if (hv < 0) break;
                if (csz > (UINT64_MAX - (uint64_t)hv) / 16ULL) {
                    p->state = HP_ERROR;
                    if (out_err) *out_err = BBEAST_ERR_BAD_CHUNK;
                    return pos;
                }
                csz = (csz << 4u) | (uint64_t)hv;
                digits++;
                i++;
            }
            while (i < p->line_len && (p->line_buf[i] == ' ' || p->line_buf[i] == '\t')) i++;
            if (digits == 0 || (i < p->line_len && p->line_buf[i] != ';')) {
                p->state = HP_ERROR;
                if (out_err) *out_err = BBEAST_ERR_BAD_CHUNK;
                return pos;
            }
            p->line_len = 0;

            if (csz == 0) {
                p->state = HP_TRAILERS;
            } else {
                if ((uint64_t)p->msg.body_len + csz > (uint64_t)p->opts.max_body_bytes) {
                    p->state = HP_ERROR;
                    if (out_err) *out_err = BBEAST_ERR_BODY_LIMIT;
                    return pos;
                }
                p->body_remaining = csz;
                p->state          = HP_CHUNK_DATA;
            }
            continue;
        }

        if (p->state == HP_TRAILERS) {
            if (p->line_len == 0) {
                p->complete = true;
                p->state    = HP_DONE;
                break;
            }
            bbeast_err_t err = bb_parse_header_field(
                bb_resolve_alloc(p->msg.alloc),
                &p->msg.trailers, &p->msg.trailer_count, &p->msg.trailer_cap,
                p->line_buf, p->line_len);
            p->line_len = 0;
            if (err != BBEAST_OK) {
                p->state = HP_ERROR;
                if (out_err) *out_err = err;
                return pos;
            }
            continue;
        }
    }

    if (out_err) {
        *out_err = p->complete ? BBEAST_OK : BBEAST_ERR_NEED_MORE;
    }
    return pos;
}

BBEAST_API bbeast_err_t bbeast_http_parser_put_eof(bbeast_http_parser_t *p) {
    if (!p) return BBEAST_ERR_INVALID_ARG;
    if (p->complete) return BBEAST_OK;
    if (p->state == HP_EOF_BODY) {
        p->complete = true;
        p->state    = HP_DONE;
        return BBEAST_OK;
    }
    p->state = HP_ERROR;
    return BBEAST_ERR_UNEXPECTED_EOF;
}

BBEAST_API bool bbeast_http_parser_headers_done(const bbeast_http_parser_t *p) {
    return p && p->headers_done;
}

BBEAST_API bool bbeast_http_parser_done(const bbeast_http_parser_t *p) {
    return p && p->complete;
}

BBEAST_API const bbeast_http_msg_t *bbeast_http_parser_message(const bbeast_http_parser_t *p) {
    return p ? &p->msg : NULL;
}

BBEAST_API bool bbeast_http_parser_release(bbeast_http_parser_t *p, bbeast_http_msg_t *out_msg) {
    if (!p || !out_msg || !p->complete) return false;
    bbeast_alloc_t *a = p->msg.alloc;
    *out_msg = p->msg;
    bbeast_http_msg_init(&p->msg, p->is_request, a);
    bbeast_http_parser_reset(p, p->is_request);
    return true;
}
