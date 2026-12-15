/*
 * bredis_session.c - Pipelined Request Builder, Multiplexer Session & POSIX I/O
 */

#include "bredis_internal.h"

#if defined(__unix__) || defined(__APPLE__)
#  include <errno.h>
#  include <fcntl.h>
#  include <sys/socket.h>
#  include <unistd.h>
#endif

/* =========================================================================
 * 1. Pipelined Request Builder (`bredis_request_t`)
 * ========================================================================= */
static size_t bredis_u64_to_dec(uint64_t val, char out[24]) {
    char rev[24];
    size_t n = 0u;
    if (val == 0ULL) {
        out[0] = '0';
        return 1u;
    }
    while (val > 0ULL) {
        rev[n++] = (char)('0' + (val % 10ULL));
        val /= 10ULL;
    }
    for (size_t i = 0u; i < n; ++i) {
        out[i] = rev[n - 1u - i];
    }
    return n;
}

BREDIS_API void bredis_req_init(bredis_request_t *req, bredis_alloc_t *alloc) {
    if (!req) return;
    memset(req, 0, sizeof(*req));
    req->alloc = bredis_resolve_alloc(alloc);
}

BREDIS_API void bredis_req_clear(bredis_request_t *req) {
    if (!req) return;
    req->len       = 0u;
    req->cmd_count = 0u;
}

BREDIS_API void bredis_req_destroy(bredis_request_t *req) {
    if (!req) return;
    bredis_alloc_t *a = bredis_resolve_alloc(req->alloc);
    if (req->buf) {
        bredis_mem_free(a, req->buf, req->cap);
    }
    memset(req, 0, sizeof(*req));
}

BREDIS_API bool bredis_req_push_args(
    bredis_request_t   *req,
    size_t              argc,
    const char *const  *argv,
    const size_t       *arg_lens) {
    if (!req || argc == 0u || !argv) return false;

    char num_buf[24];
    size_t hdr_digits = bredis_u64_to_dec((uint64_t)argc, num_buf);
    size_t needed = 1u + hdr_digits + 2u; /* `*<argc>\r\n` */

    for (size_t i = 0u; i < argc; ++i) {
        size_t alen = 0u;
        if (arg_lens) {
            alen = arg_lens[i];
            if (alen > 0u && !argv[i]) return false;
        } else {
            if (!argv[i]) return false;
            alen = strlen(argv[i]);
        }
        size_t dlen = bredis_u64_to_dec((uint64_t)alen, num_buf);
        size_t part = 1u + dlen + 2u + alen + 2u; /* `$<len>\r\n<bytes>\r\n` */
        if (needed > SIZE_MAX - part) return false;
        needed += part;
    }

    if (req->len > SIZE_MAX - needed) return false;
    bredis_alloc_t *a = bredis_resolve_alloc(req->alloc);
    if (!bredis_buf_reserve(a, &req->buf, req->len, &req->cap, req->len + needed + 1u)) {
        return false;
    }

    char *dst = req->buf + req->len;
    *dst++ = '*';
    hdr_digits = bredis_u64_to_dec((uint64_t)argc, num_buf);
    memcpy(dst, num_buf, hdr_digits);
    dst += hdr_digits;
    *dst++ = '\r';
    *dst++ = '\n';

    for (size_t i = 0u; i < argc; ++i) {
        size_t alen = arg_lens ? arg_lens[i] : strlen(argv[i]);
        *dst++ = '$';
        size_t dlen = bredis_u64_to_dec((uint64_t)alen, num_buf);
        memcpy(dst, num_buf, dlen);
        dst += dlen;
        *dst++ = '\r';
        *dst++ = '\n';
        if (alen > 0u) {
            memcpy(dst, argv[i], alen);
            dst += alen;
        }
        *dst++ = '\r';
        *dst++ = '\n';
    }

    *dst = '\0';
    req->len += needed;
    req->cmd_count++;
    return true;
}

BREDIS_API bool bredis_req_push_strs(
    bredis_request_t   *req,
    size_t              count,
    const char *const  *cstrs) {
    return bredis_req_push_args(req, count, cstrs, NULL);
}

BREDIS_API bool bredis_req_hello3(
    bredis_request_t *req,
    const char       *user,
    const char       *pass,
    const char       *client_name) {
    if (!req) return false;
    const char *argv[7];
    size_t argc = 0u;
    argv[argc++] = "HELLO";
    argv[argc++] = "3";
    if (pass) {
        argv[argc++] = "AUTH";
        argv[argc++] = (user && user[0] != '\0') ? user : "default";
        argv[argc++] = pass;
    }
    if (client_name && client_name[0] != '\0') {
        argv[argc++] = "SETNAME";
        argv[argc++] = client_name;
    }
    return bredis_req_push_strs(req, argc, argv);
}

BREDIS_API bool bredis_req_ping(bredis_request_t *req, const char *opt_msg) {
    if (!req) return false;
    if (opt_msg) {
        const char *argv[2] = { "PING", opt_msg };
        return bredis_req_push_strs(req, 2u, argv);
    }
    const char *argv[1] = { "PING" };
    return bredis_req_push_strs(req, 1u, argv);
}

BREDIS_API bool bredis_req_get(bredis_request_t *req, const char *key) {
    if (!req || !key) return false;
    const char *argv[2] = { "GET", key };
    return bredis_req_push_strs(req, 2u, argv);
}

BREDIS_API bool bredis_req_set(
    bredis_request_t *req,
    const char       *key,
    const void       *val,
    size_t            val_len) {
    if (!req || !key || (!val && val_len > 0u)) return false;
    const char *argv[3] = { "SET", key, (const char *)val };
    size_t lens[3] = { 3u, strlen(key), val_len };
    return bredis_req_push_args(req, 3u, argv, lens);
}

BREDIS_API bool bredis_req_hset(
    bredis_request_t *req,
    const char       *key,
    const char       *field,
    const void       *val,
    size_t            val_len) {
    if (!req || !key || !field || (!val && val_len > 0u)) return false;
    const char *argv[4] = { "HSET", key, field, (const char *)val };
    size_t lens[4] = { 4u, strlen(key), strlen(field), val_len };
    return bredis_req_push_args(req, 4u, argv, lens);
}

BREDIS_API bool bredis_req_subscribe(
    bredis_request_t  *req,
    size_t             channel_count,
    const char *const *channels) {
    if (!req || channel_count == 0u || !channels) return false;
    bredis_alloc_t *a = bredis_resolve_alloc(req->alloc);
    size_t argc = 1u + channel_count;
    const char **argv = (const char **)bredis_mem_alloc(a, argc * sizeof(const char *));
    if (!argv) return false;
    argv[0] = "SUBSCRIBE";
    for (size_t i = 0u; i < channel_count; ++i) {
        if (!channels[i]) {
            bredis_mem_free(a, (void *)argv, argc * sizeof(const char *));
            return false;
        }
        argv[i + 1u] = channels[i];
    }
    bool ok = bredis_req_push_strs(req, argc, argv);
    bredis_mem_free(a, (void *)argv, argc * sizeof(const char *));
    return ok;
}

BREDIS_API const char *bredis_req_data(const bredis_request_t *req) {
    return (req && req->buf) ? req->buf : "";
}

BREDIS_API size_t bredis_req_size(const bredis_request_t *req) {
    return req ? req->len : 0u;
}

BREDIS_API size_t bredis_req_command_count(const bredis_request_t *req) {
    return req ? req->cmd_count : 0u;
}

/* =========================================================================
 * 2. Ring-Buffer Node Queue & Multiplexer Session (`bredis_conn_state_t`)
 * ========================================================================= */
static bool bredis_queue_push(
    bredis_alloc_t      *a,
    bredis_node_queue_t *q,
    bredis_node_t       *node) {
    if (q->count == q->cap) {
        size_t new_cap = (q->cap == 0u) ? 16u : (q->cap * 2u);
        bredis_node_t **ni = (bredis_node_t **)bredis_mem_alloc(
            a, new_cap * sizeof(bredis_node_t *));
        if (!ni) return false;
        for (size_t i = 0u; i < q->count; ++i) {
            ni[i] = q->items[(q->head + i) % q->cap];
        }
        if (q->items) {
            bredis_mem_free(a, q->items, q->cap * sizeof(bredis_node_t *));
        }
        q->items = ni;
        q->head  = 0u;
        q->cap   = new_cap;
    }
    size_t tail = (q->head + q->count) % q->cap;
    q->items[tail] = node;
    q->count++;
    return true;
}

static bredis_node_t *bredis_queue_pop(bredis_node_queue_t *q) {
    if (!q || q->count == 0u) return NULL;
    bredis_node_t *n = q->items[q->head];
    q->head = (q->head + 1u) % q->cap;
    q->count--;
    if (q->count == 0u) {
        q->head = 0u;
    }
    return n;
}

static void bredis_queue_clear(bredis_node_queue_t *q) {
    while (q->count > 0u) {
        bredis_node_t *n = bredis_queue_pop(q);
        bredis_node_free(n);
    }
    q->head = 0u;
}

static void bredis_queue_destroy(bredis_alloc_t *a, bredis_node_queue_t *q) {
    bredis_queue_clear(q);
    if (q->items) {
        bredis_mem_free(a, q->items, q->cap * sizeof(bredis_node_t *));
        q->items = NULL;
        q->cap   = 0u;
    }
}

BREDIS_API void bredis_conn_init(
    bredis_conn_state_t        *conn,
    const bredis_parser_opts_t *opts,
    bredis_alloc_t             *alloc) {
    if (!conn) return;
    memset(conn, 0, sizeof(*conn));
    conn->alloc = bredis_resolve_alloc(alloc);
    bredis_parser_init(&conn->parser, opts, conn->alloc);
}

BREDIS_API void bredis_conn_reset(bredis_conn_state_t *conn) {
    if (!conn) return;
    bredis_parser_reset(&conn->parser);
    conn->tx_offset = 0u;
    conn->tx_len    = 0u;
    conn->in_flight = 0u;
    bredis_queue_clear(&conn->replies);
    bredis_queue_clear(&conn->pushes);
}

BREDIS_API void bredis_conn_destroy(bredis_conn_state_t *conn) {
    if (!conn) return;
    bredis_alloc_t *a = bredis_resolve_alloc(conn->alloc);
    bredis_parser_destroy(&conn->parser);
    bredis_queue_destroy(a, &conn->replies);
    bredis_queue_destroy(a, &conn->pushes);
    if (conn->tx_buf) {
        bredis_mem_free(a, conn->tx_buf, conn->tx_cap);
        conn->tx_buf = NULL;
        conn->tx_cap = 0u;
    }
    memset(conn, 0, sizeof(*conn));
}

BREDIS_API void bredis_conn_set_push_callback(
    bredis_conn_state_t *conn,
    bredis_push_cb_fn    cb,
    void                *user_ctx,
    bool                 also_enqueue) {
    if (!conn) return;
    conn->push_cb                = cb;
    conn->push_cb_ctx            = user_ctx;
    conn->enqueue_pushes_with_cb = also_enqueue;
}

BREDIS_API bool bredis_conn_enqueue_request(
    bredis_conn_state_t    *conn,
    const bredis_request_t *req) {
    if (!conn || !req || req->cmd_count == 0u || req->len == 0u) return false;
    bredis_alloc_t *a = bredis_resolve_alloc(conn->alloc);

    /* Compact already-transmitted prefix if needed */
    if (conn->tx_offset > 0u) {
        size_t rem = conn->tx_len - conn->tx_offset;
        if (rem > 0u) {
            memmove(conn->tx_buf, conn->tx_buf + conn->tx_offset, rem);
        }
        conn->tx_len    = rem;
        conn->tx_offset = 0u;
    }

    if (conn->tx_len > SIZE_MAX - req->len) return false;
    if (conn->in_flight > SIZE_MAX - req->cmd_count) return false;
    if (!bredis_buf_reserve(a, &conn->tx_buf, conn->tx_len, &conn->tx_cap, conn->tx_len + req->len)) {
        return false;
    }
    memcpy(conn->tx_buf + conn->tx_len, req->buf, req->len);
    conn->tx_len    += req->len;
    conn->in_flight += req->cmd_count;
    return true;
}

BREDIS_API const char *bredis_conn_tx_data(const bredis_conn_state_t *conn) {
    if (!conn || !conn->tx_buf || conn->tx_offset >= conn->tx_len) return "";
    return conn->tx_buf + conn->tx_offset;
}

BREDIS_API size_t bredis_conn_tx_size(const bredis_conn_state_t *conn) {
    if (!conn || conn->tx_offset >= conn->tx_len) return 0u;
    return conn->tx_len - conn->tx_offset;
}

BREDIS_API void bredis_conn_tx_consume(bredis_conn_state_t *conn, size_t bytes_sent) {
    if (!conn) return;
    size_t avail = bredis_conn_tx_size(conn);
    if (bytes_sent >= avail) {
        conn->tx_offset = 0u;
        conn->tx_len    = 0u;
    } else {
        conn->tx_offset += bytes_sent;
    }
}

BREDIS_API bredis_parse_status_t bredis_conn_rx_feed(
    bredis_conn_state_t *conn,
    const void          *data,
    size_t               len) {
    if (!conn || (!data && len > 0u)) return BREDIS_PARSE_ERR_INVALID_ARG;
    bredis_alloc_t *a = bredis_resolve_alloc(conn->alloc);
    const char *ptr = (const char *)data;
    size_t rem = len;

    while (rem > 0u) {
        size_t consumed = 0u;
        bredis_node_t *node = NULL;
        bredis_parse_status_t st = bredis_parser_feed(
            &conn->parser, ptr, rem, &consumed, &node);
        ptr += consumed;
        rem -= consumed;

        if (st == BREDIS_PARSE_NEED_MORE) {
            return BREDIS_PARSE_NEED_MORE;
        }
        if (st != BREDIS_PARSE_OK) {
            return st;
        }

        if (node->type == BREDIS_TYPE_PUSH) {
            if (conn->push_cb) {
                conn->push_cb(node, conn->push_cb_ctx);
            }
            if (!conn->push_cb || conn->enqueue_pushes_with_cb) {
                if (!bredis_queue_push(a, &conn->pushes, node)) {
                    bredis_node_free(node);
                    return BREDIS_PARSE_ERR_OOM;
                }
            } else {
                bredis_node_free(node);
            }
        } else {
            if (conn->in_flight == 0u) {
                bredis_node_free(node);
                return BREDIS_PARSE_ERR_PROTOCOL;
            }
            if (!bredis_queue_push(a, &conn->replies, node)) {
                bredis_node_free(node);
                return BREDIS_PARSE_ERR_OOM;
            }
            conn->in_flight--;
        }
    }

    return BREDIS_PARSE_OK;
}

BREDIS_API size_t bredis_conn_in_flight(const bredis_conn_state_t *conn) {
    return conn ? conn->in_flight : 0u;
}

BREDIS_API size_t bredis_conn_reply_count(const bredis_conn_state_t *conn) {
    return conn ? conn->replies.count : 0u;
}

BREDIS_API size_t bredis_conn_push_count(const bredis_conn_state_t *conn) {
    return conn ? conn->pushes.count : 0u;
}

BREDIS_API bredis_node_t *bredis_conn_pop_reply(bredis_conn_state_t *conn) {
    return conn ? bredis_queue_pop(&conn->replies) : NULL;
}

BREDIS_API bredis_node_t *bredis_conn_pop_push(bredis_conn_state_t *conn) {
    return conn ? bredis_queue_pop(&conn->pushes) : NULL;
}

/* =========================================================================
 * 3. Optional POSIX Non-Blocking Loopback / Descriptor Transport Helpers
 * ========================================================================= */
#if defined(__unix__) || defined(__APPLE__)

static bool bredis_set_nonblock_fd(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return false;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

BREDIS_API bool bredis_socketpair_nonblock(int out_fds[2]) {
    if (!out_fds) return false;
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, out_fds) != 0) {
        return false;
    }
    if (!bredis_set_nonblock_fd(out_fds[0]) || !bredis_set_nonblock_fd(out_fds[1])) {
        close(out_fds[0]);
        close(out_fds[1]);
        return false;
    }
    return true;
}

BREDIS_API bredis_parse_status_t bredis_conn_flush_fd(
    bredis_conn_state_t *conn,
    int                  fd,
    size_t              *out_written) {
    if (out_written) *out_written = 0u;
    if (!conn || fd < 0) return BREDIS_PARSE_ERR_INVALID_ARG;

    size_t total = 0u;
    while (bredis_conn_tx_size(conn) > 0u) {
        const char *ptr = bredis_conn_tx_data(conn);
        size_t      rem = bredis_conn_tx_size(conn);
        ssize_t n = write(fd, ptr, rem);
        if (n > 0) {
            bredis_conn_tx_consume(conn, (size_t)n);
            total += (size_t)n;
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            if (out_written) *out_written = total;
            return BREDIS_PARSE_NEED_MORE;
        } else {
            if (out_written) *out_written = total;
            return BREDIS_PARSE_ERR_IO;
        }
    }
    if (out_written) *out_written = total;
    return BREDIS_PARSE_OK;
}

BREDIS_API bredis_parse_status_t bredis_conn_read_fd(
    bredis_conn_state_t *conn,
    int                  fd,
    size_t              *out_read,
    bool                *out_eof) {
    if (out_read) *out_read = 0u;
    if (out_eof)  *out_eof  = false;
    if (!conn || fd < 0) return BREDIS_PARSE_ERR_INVALID_ARG;

    char   buf[4096];
    size_t total = 0u;
    for (;;) {
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n > 0) {
            total += (size_t)n;
            bredis_parse_status_t st = bredis_conn_rx_feed(conn, buf, (size_t)n);
            if (st != BREDIS_PARSE_OK && st != BREDIS_PARSE_NEED_MORE) {
                if (out_read) *out_read = total;
                return st;
            }
        } else if (n == 0) {
            if (out_eof)  *out_eof  = true;
            if (out_read) *out_read = total;
            return BREDIS_PARSE_OK;
        } else if (errno == EINTR) {
            continue;
        } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
            if (out_read) *out_read = total;
            return BREDIS_PARSE_OK;
        } else {
            if (out_read) *out_read = total;
            return BREDIS_PARSE_ERR_IO;
        }
    }
}

#endif /* __unix__ || __APPLE__ */
