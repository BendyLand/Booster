/*
 * basio_net.c - Endpoints & non-blocking TCP, UDP, and Unix-domain sockets
 */

#include "basio_internal.h"
#include <stdio.h>

#ifdef MSG_NOSIGNAL
#  define BASIO_PRIV_SEND_FLAGS MSG_NOSIGNAL
#else
#  define BASIO_PRIV_SEND_FLAGS 0
#endif

/* -------------------------------------------------------------------------
 * Endpoint Construction & Formatting (IPv4, IPv6, Unix-Domain)
 * ------------------------------------------------------------------------- */
static int ba_family_to_af(basio_family_t fam) {
    switch (fam) {
        case BASIO_AF_IPV4: return AF_INET;
        case BASIO_AF_IPV6: return AF_INET6;
        case BASIO_AF_UNIX: return AF_UNIX;
        default:            return AF_UNSPEC;
    }
}

BASIO_INTERNAL void basio_priv_endpoint_from_sockaddr(
    const struct sockaddr *sa,
    socklen_t              salen,
    basio_endpoint_t      *out_ep)
{
    if (!out_ep) return;
    memset(out_ep, 0, sizeof(*out_ep));
    if (!sa || salen == 0) return;

    size_t copy_len = (salen <= sizeof(out_ep->raw_addr)) ? (size_t)salen : sizeof(out_ep->raw_addr);
    memcpy(out_ep->raw_addr, sa, copy_len);
    out_ep->raw_len = (uint32_t)copy_len;

    if (sa->sa_family == AF_INET && salen >= (socklen_t)sizeof(struct sockaddr_in)) {
        const struct sockaddr_in *in4 = (const struct sockaddr_in *)sa;
        out_ep->family = BASIO_AF_IPV4;
        out_ep->port   = ntohs(in4->sin_port);
    } else if (sa->sa_family == AF_INET6 && salen >= (socklen_t)sizeof(struct sockaddr_in6)) {
        const struct sockaddr_in6 *in6 = (const struct sockaddr_in6 *)sa;
        out_ep->family = BASIO_AF_IPV6;
        out_ep->port   = ntohs(in6->sin6_port);
    } else if (sa->sa_family == AF_UNIX) {
        out_ep->family = BASIO_AF_UNIX;
        out_ep->port   = 0;
    }
}

BASIO_API bool basio_endpoint_ipv4(const char *ip_or_null, uint16_t port, basio_endpoint_t *out_ep) {
    if (!out_ep) return false;
    memset(out_ep, 0, sizeof(*out_ep));

    struct sockaddr_in in4;
    memset(&in4, 0, sizeof(in4));
    in4.sin_family = AF_INET;
    in4.sin_port   = htons(port);

    if (!ip_or_null || ip_or_null[0] == '\0') {
        in4.sin_addr.s_addr = htonl(INADDR_ANY);
    } else if (inet_pton(AF_INET, ip_or_null, &in4.sin_addr) != 1) {
        return false;
    }

    out_ep->family  = BASIO_AF_IPV4;
    out_ep->port    = port;
    out_ep->raw_len = (uint32_t)sizeof(in4);
    memcpy(out_ep->raw_addr, &in4, sizeof(in4));
    return true;
}

BASIO_API bool basio_endpoint_ipv6(const char *ip6_or_null, uint16_t port, basio_endpoint_t *out_ep) {
    if (!out_ep) return false;
    memset(out_ep, 0, sizeof(*out_ep));

    struct sockaddr_in6 in6;
    memset(&in6, 0, sizeof(in6));
    in6.sin6_family = AF_INET6;
    in6.sin6_port   = htons(port);

    if (!ip6_or_null || ip6_or_null[0] == '\0') {
        in6.sin6_addr = in6addr_any;
    } else if (inet_pton(AF_INET6, ip6_or_null, &in6.sin6_addr) != 1) {
        return false;
    }

    out_ep->family  = BASIO_AF_IPV6;
    out_ep->port    = port;
    out_ep->raw_len = (uint32_t)sizeof(in6);
    memcpy(out_ep->raw_addr, &in6, sizeof(in6));
    return true;
}

BASIO_API bool basio_endpoint_unix(const char *path, basio_endpoint_t *out_ep) {
    if (!path || path[0] == '\0' || !out_ep) return false;
    struct sockaddr_un un;
    memset(&un, 0, sizeof(un));
    size_t plen = strlen(path);
    if (plen >= sizeof(un.sun_path)) return false;

    un.sun_family = AF_UNIX;
    memcpy(un.sun_path, path, plen + 1u);

    memset(out_ep, 0, sizeof(*out_ep));
    out_ep->family  = BASIO_AF_UNIX;
    out_ep->port    = 0;
    out_ep->raw_len = (uint32_t)(offsetof(struct sockaddr_un, sun_path) + plen + 1u);
    memcpy(out_ep->raw_addr, &un, out_ep->raw_len);
    return true;
}

BASIO_API uint16_t basio_endpoint_port(const basio_endpoint_t *ep) {
    return ep ? ep->port : 0;
}

BASIO_API size_t basio_endpoint_to_str(const basio_endpoint_t *ep, char *buf, size_t buf_cap) {
    char tmp[160];
    tmp[0] = '\0';
    if (ep) {
        if (ep->family == BASIO_AF_IPV4) {
            struct sockaddr_in in4;
            memcpy(&in4, ep->raw_addr, sizeof(in4));
            char ip[INET_ADDRSTRLEN];
            if (inet_ntop(AF_INET, &in4.sin_addr, ip, sizeof(ip))) {
                (void)snprintf(tmp, sizeof(tmp), "%s:%u", ip, (unsigned)ep->port);
            }
        } else if (ep->family == BASIO_AF_IPV6) {
            struct sockaddr_in6 in6;
            memcpy(&in6, ep->raw_addr, sizeof(in6));
            char ip6[INET6_ADDRSTRLEN];
            if (inet_ntop(AF_INET6, &in6.sin6_addr, ip6, sizeof(ip6))) {
                (void)snprintf(tmp, sizeof(tmp), "[%s]:%u", ip6, (unsigned)ep->port);
            }
        } else if (ep->family == BASIO_AF_UNIX) {
            struct sockaddr_un un;
            memset(&un, 0, sizeof(un));
            size_t clen = ep->raw_len <= sizeof(un) ? ep->raw_len : sizeof(un);
            memcpy(&un, ep->raw_addr, clen);
            (void)snprintf(tmp, sizeof(tmp), "unix:%s", un.sun_path);
        }
    }
    size_t len = strlen(tmp);
    if (buf && buf_cap > 0) {
        size_t copy = (len < buf_cap) ? len : (buf_cap - 1u);
        memcpy(buf, tmp, copy);
        buf[copy] = '\0';
    }
    return len;
}

static bool ba_query_fd_endpoint(int fd, bool peer, basio_endpoint_t *out_ep) {
    if (fd < 0 || !out_ep) return false;
    struct sockaddr_storage ss;
    socklen_t slen = (socklen_t)sizeof(ss);
    memset(&ss, 0, sizeof(ss));
    int rc = peer ? getpeername(fd, (struct sockaddr *)&ss, &slen)
                  : getsockname(fd, (struct sockaddr *)&ss, &slen);
    if (rc != 0) return false;
    basio_priv_endpoint_from_sockaddr((const struct sockaddr *)&ss, slen, out_ep);
    return true;
}

/* -------------------------------------------------------------------------
 * Non-Blocking Stream Socket (`basio_socket_t`: TCP & Unix Stream)
 * ------------------------------------------------------------------------- */
BASIO_API void basio_socket_init(basio_socket_t *sock, basio_ctx_t *ctx) {
    if (!sock) return;
    memset(sock, 0, sizeof(*sock));
    sock->ctx = ctx;
    sock->fd  = -1;
}

BASIO_API bool basio_socket_is_open(const basio_socket_t *sock) {
    return sock && sock->fd >= 0;
}

BASIO_API int basio_socket_native_fd(const basio_socket_t *sock) {
    return sock ? sock->fd : -1;
}

BASIO_API size_t basio_socket_cancel(basio_socket_t *sock) {
    if (!sock || !sock->ctx || sock->fd < 0) return 0;
    return basio_ctx_cancel_fd(sock->ctx, sock->fd);
}

BASIO_API void basio_socket_close(basio_socket_t *sock) {
    if (!sock) return;
    if (sock->fd >= 0) {
        if (sock->ctx) {
            (void)basio_ctx_cancel_fd(sock->ctx, sock->fd);
        }
        close(sock->fd);
        sock->fd = -1;
    }
    sock->family = BASIO_AF_UNSPEC;
}

BASIO_API bool basio_socket_set_nodelay(basio_socket_t *sock, bool enable) {
    if (!sock || sock->fd < 0) return false;
    int flag = enable ? 1 : 0;
    return setsockopt(sock->fd, IPPROTO_TCP, TCP_NODELAY, &flag, (socklen_t)sizeof(flag)) == 0;
}

BASIO_API bool basio_socket_local_endpoint(const basio_socket_t *sock, basio_endpoint_t *out_ep) {
    return sock ? ba_query_fd_endpoint(sock->fd, false, out_ep) : false;
}

BASIO_API bool basio_socket_remote_endpoint(const basio_socket_t *sock, basio_endpoint_t *out_ep) {
    return sock ? ba_query_fd_endpoint(sock->fd, true, out_ep) : false;
}

BASIO_API bool basio_unix_socketpair(basio_ctx_t *ctx, basio_socket_t *out_a, basio_socket_t *out_b) {
    if (!ctx || !out_a || !out_b) return false;
    int fds[2] = { -1, -1 };
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0) return false;
    if (!ba_set_nonblock_cloexec(fds[0]) || !ba_set_nonblock_cloexec(fds[1])) {
        close(fds[0]);
        close(fds[1]);
        return false;
    }
    basio_socket_init(out_a, ctx);
    basio_socket_init(out_b, ctx);
    out_a->fd     = fds[0];
    out_a->family = BASIO_AF_UNIX;
    out_b->fd     = fds[1];
    out_b->family = BASIO_AF_UNIX;
    return true;
}

BASIO_API int basio_socket_try_read_some(basio_socket_t *sock, void *buf, size_t len, size_t *out_n) {
    if (out_n) *out_n = 0;
    if (!sock || sock->fd < 0 || (len > 0 && !buf)) return EBADF;
    if (len == 0) return 0;

    for (;;) {
        ssize_t n = recv(sock->fd, buf, len, 0);
        if (n > 0) {
            if (out_n) *out_n = (size_t)n;
            return 0;
        }
        if (n == 0) {
            return BASIO_ERR_EOF;
        }
        if (errno == EINTR) continue;
        return errno;
    }
}

BASIO_API int basio_socket_try_write_some(basio_socket_t *sock, const void *buf, size_t len, size_t *out_n) {
    if (out_n) *out_n = 0;
    if (!sock || sock->fd < 0 || (len > 0 && !buf)) return EBADF;
    if (len == 0) return 0;

    for (;;) {
        ssize_t n = send(sock->fd, buf, len, BASIO_PRIV_SEND_FLAGS);
        if (n >= 0) {
            if (out_n) *out_n = (size_t)n;
            return 0;
        }
        if (errno == EINTR) continue;
        return errno;
    }
}

/* --- Async Connect --- */
static void ba_sock_on_connect_ready(int err, void *user_data) {
    basio_socket_t *sock = (basio_socket_t *)user_data;
    if (!sock || !sock->connecting) return;

    basio_wait_cb cb = sock->conn_cb;
    void         *ud = sock->conn_ud;
    sock->connecting = false;
    sock->conn_cb    = NULL;
    sock->conn_ud    = NULL;

    if (err == 0 && sock->fd >= 0) {
        int so_err = 0;
        socklen_t slen = (socklen_t)sizeof(so_err);
        if (getsockopt(sock->fd, SOL_SOCKET, SO_ERROR, &so_err, &slen) != 0) {
            err = errno;
        } else {
            err = so_err;
        }
    }
    if (cb) cb(err, ud);
}

BASIO_API bool basio_socket_async_connect(
    basio_socket_t         *sock,
    const basio_endpoint_t *peer_ep,
    basio_wait_cb           cb,
    void                   *user_data)
{
    if (!sock || !sock->ctx || !peer_ep || !cb) return false;
    int af = ba_family_to_af(peer_ep->family);
    if (af == AF_UNSPEC) return false;

    if (sock->fd >= 0) {
        basio_socket_close(sock);
    }
    int fd = socket(af, SOCK_STREAM, 0);
    if (fd < 0) return false;
    if (!ba_set_nonblock_cloexec(fd)) {
        close(fd);
        return false;
    }
    sock->fd     = fd;
    sock->family = peer_ep->family;

    int rc = connect(fd, (const struct sockaddr *)peer_ep->raw_addr, (socklen_t)peer_ep->raw_len);
    if (rc == 0) {
        return basio_priv_ctx_post_wait_cb(sock->ctx, cb, 0, user_data);
    }
    if (errno == EINPROGRESS || errno == EINTR) {
        sock->connecting = true;
        sock->conn_cb    = cb;
        sock->conn_ud    = user_data;
        if (!basio_ctx_async_wait_fd(sock->ctx, fd, BASIO_WAIT_WRITE, ba_sock_on_connect_ready, sock)) {
            sock->connecting = false;
            sock->conn_cb    = NULL;
            sock->conn_ud    = NULL;
            basio_socket_close(sock);
            return false;
        }
        return true;
    }

    int err = errno;
    return basio_priv_ctx_post_wait_cb(sock->ctx, cb, err, user_data);
}

/* --- Async Read Some & Composed `async_read_exact` --- */
static void ba_sock_on_read_ready(int err, void *user_data) {
    basio_socket_t *sock = (basio_socket_t *)user_data;
    if (!sock || !sock->rx_cb) return;

    if (err != 0) {
        basio_io_cb cb = sock->rx_cb;
        void       *ud = sock->rx_ud;
        size_t    done = sock->rx_done;
        sock->rx_cb = NULL;
        sock->rx_ud = NULL;
        cb(err, done, ud);
        return;
    }

    for (;;) {
        size_t rem = sock->rx_total - sock->rx_done;
        size_t got = 0;
        int rc = basio_socket_try_read_some(sock, sock->rx_buf + sock->rx_done, rem, &got);
        if (rc == 0) {
            sock->rx_done += got;
            if (!sock->rx_exact || sock->rx_done >= sock->rx_total) {
                basio_io_cb cb = sock->rx_cb;
                void       *ud = sock->rx_ud;
                size_t    done = sock->rx_done;
                sock->rx_cb = NULL;
                sock->rx_ud = NULL;
                cb(0, done, ud);
                return;
            }
            /* Keep draining non-blocking buffer before re-arming reactor */
            continue;
        }
        if (rc == EAGAIN || rc == EWOULDBLOCK) {
            if (!basio_ctx_async_wait_fd(sock->ctx, sock->fd, BASIO_WAIT_READ, ba_sock_on_read_ready, sock)) {
                basio_io_cb cb = sock->rx_cb;
                void       *ud = sock->rx_ud;
                size_t    done = sock->rx_done;
                sock->rx_cb = NULL;
                sock->rx_ud = NULL;
                cb(EIO, done, ud);
            }
            return;
        }
        /* EOF or socket error */
        basio_io_cb cb = sock->rx_cb;
        void       *ud = sock->rx_ud;
        size_t    done = sock->rx_done;
        sock->rx_cb = NULL;
        sock->rx_ud = NULL;
        cb(rc, done, ud);
        return;
    }
}

static bool ba_sock_start_read(
    basio_socket_t *sock,
    void           *buf,
    size_t          len,
    bool            exact,
    basio_io_cb     cb,
    void           *user_data)
{
    if (!sock || !sock->ctx || sock->fd < 0 || !cb || (len > 0 && !buf)) return false;
    if (len == 0) {
        return basio_priv_ctx_post_io_cb(sock->ctx, cb, 0, 0, user_data);
    }
    sock->rx_buf   = (uint8_t *)buf;
    sock->rx_total = len;
    sock->rx_done  = 0;
    sock->rx_exact = exact;
    sock->rx_cb    = cb;
    sock->rx_ud    = user_data;
    return basio_ctx_async_wait_fd(sock->ctx, sock->fd, BASIO_WAIT_READ, ba_sock_on_read_ready, sock);
}

BASIO_API bool basio_socket_async_read_some(
    basio_socket_t *sock,
    void           *buf,
    size_t          len,
    basio_io_cb     cb,
    void           *user_data)
{
    return ba_sock_start_read(sock, buf, len, false, cb, user_data);
}

BASIO_API bool basio_async_read_exact(
    basio_socket_t *sock,
    void           *buf,
    size_t          exact_bytes,
    basio_io_cb     cb,
    void           *user_data)
{
    return ba_sock_start_read(sock, buf, exact_bytes, true, cb, user_data);
}

/* --- Async Write Some & Composed `async_write_all` --- */
static void ba_sock_on_write_ready(int err, void *user_data) {
    basio_socket_t *sock = (basio_socket_t *)user_data;
    if (!sock || !sock->tx_cb) return;

    if (err != 0) {
        basio_io_cb cb = sock->tx_cb;
        void       *ud = sock->tx_ud;
        size_t    done = sock->tx_done;
        sock->tx_cb = NULL;
        sock->tx_ud = NULL;
        cb(err, done, ud);
        return;
    }

    for (;;) {
        size_t rem = sock->tx_total - sock->tx_done;
        size_t sent = 0;
        int rc = basio_socket_try_write_some(sock, sock->tx_buf + sock->tx_done, rem, &sent);
        if (rc == 0) {
            sock->tx_done += sent;
            if (!sock->tx_all || sock->tx_done >= sock->tx_total) {
                basio_io_cb cb = sock->tx_cb;
                void       *ud = sock->tx_ud;
                size_t    done = sock->tx_done;
                sock->tx_cb = NULL;
                sock->tx_ud = NULL;
                cb(0, done, ud);
                return;
            }
            continue;
        }
        if (rc == EAGAIN || rc == EWOULDBLOCK) {
            if (!basio_ctx_async_wait_fd(sock->ctx, sock->fd, BASIO_WAIT_WRITE, ba_sock_on_write_ready, sock)) {
                basio_io_cb cb = sock->tx_cb;
                void       *ud = sock->tx_ud;
                size_t    done = sock->tx_done;
                sock->tx_cb = NULL;
                sock->tx_ud = NULL;
                cb(EIO, done, ud);
            }
            return;
        }
        basio_io_cb cb = sock->tx_cb;
        void       *ud = sock->tx_ud;
        size_t    done = sock->tx_done;
        sock->tx_cb = NULL;
        sock->tx_ud = NULL;
        cb(rc, done, ud);
        return;
    }
}

static bool ba_sock_start_write(
    basio_socket_t *sock,
    const void     *buf,
    size_t          len,
    bool            write_all,
    basio_io_cb     cb,
    void           *user_data)
{
    if (!sock || !sock->ctx || sock->fd < 0 || !cb || (len > 0 && !buf)) return false;
    if (len == 0) {
        return basio_priv_ctx_post_io_cb(sock->ctx, cb, 0, 0, user_data);
    }
    sock->tx_buf   = (const uint8_t *)buf;
    sock->tx_total = len;
    sock->tx_done  = 0;
    sock->tx_all   = write_all;
    sock->tx_cb    = cb;
    sock->tx_ud    = user_data;
    return basio_ctx_async_wait_fd(sock->ctx, sock->fd, BASIO_WAIT_WRITE, ba_sock_on_write_ready, sock);
}

BASIO_API bool basio_socket_async_write_some(
    basio_socket_t *sock,
    const void     *buf,
    size_t          len,
    basio_io_cb     cb,
    void           *user_data)
{
    return ba_sock_start_write(sock, buf, len, false, cb, user_data);
}

BASIO_API bool basio_async_write_all(
    basio_socket_t *sock,
    const void     *buf,
    size_t          total_bytes,
    basio_io_cb     cb,
    void           *user_data)
{
    return ba_sock_start_write(sock, buf, total_bytes, true, cb, user_data);
}

/* -------------------------------------------------------------------------
 * Non-Blocking Stream Acceptor (`basio_acceptor_t`: TCP & Unix Stream)
 * ------------------------------------------------------------------------- */
BASIO_API void basio_acceptor_init(basio_acceptor_t *acc, basio_ctx_t *ctx) {
    if (!acc) return;
    memset(acc, 0, sizeof(*acc));
    acc->ctx = ctx;
    acc->fd  = -1;
}

BASIO_API size_t basio_acceptor_cancel(basio_acceptor_t *acc) {
    if (!acc || !acc->ctx || acc->fd < 0) return 0;
    return basio_ctx_cancel_fd(acc->ctx, acc->fd);
}

BASIO_API void basio_acceptor_close(basio_acceptor_t *acc) {
    if (!acc) return;
    if (acc->fd >= 0) {
        if (acc->ctx) (void)basio_ctx_cancel_fd(acc->ctx, acc->fd);
        close(acc->fd);
        acc->fd = -1;
    }
    acc->family = BASIO_AF_UNSPEC;
}

BASIO_API bool basio_acceptor_open_bind_listen(
    basio_acceptor_t       *acc,
    const basio_endpoint_t *bind_ep,
    int                     backlog,
    bool                    reuse_addr)
{
    if (!acc || !acc->ctx || !bind_ep) return false;
    int af = ba_family_to_af(bind_ep->family);
    if (af == AF_UNSPEC) return false;

    if (acc->fd >= 0) basio_acceptor_close(acc);

    int fd = socket(af, SOCK_STREAM, 0);
    if (fd < 0) return false;
    if (!ba_set_nonblock_cloexec(fd)) {
        close(fd);
        return false;
    }

    if (reuse_addr && (af == AF_INET || af == AF_INET6)) {
        int opt = 1;
        (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, (socklen_t)sizeof(opt));
    }

    if (bind(fd, (const struct sockaddr *)bind_ep->raw_addr, (socklen_t)bind_ep->raw_len) != 0) {
        close(fd);
        return false;
    }
    if (listen(fd, (backlog > 0) ? backlog : SOMAXCONN) != 0) {
        close(fd);
        return false;
    }

    acc->fd     = fd;
    acc->family = bind_ep->family;
    return true;
}

BASIO_API bool basio_acceptor_local_endpoint(const basio_acceptor_t *acc, basio_endpoint_t *out_ep) {
    return acc ? ba_query_fd_endpoint(acc->fd, false, out_ep) : false;
}

BASIO_API int basio_acceptor_try_accept(
    basio_acceptor_t *acc,
    basio_socket_t   *out_client,
    basio_endpoint_t *out_peer_ep)
{
    if (!acc || acc->fd < 0 || !out_client) return EBADF;
    struct sockaddr_storage ss;
    socklen_t slen = (socklen_t)sizeof(ss);
    memset(&ss, 0, sizeof(ss));

    for (;;) {
        int cfd = accept(acc->fd, (struct sockaddr *)&ss, &slen);
        if (cfd >= 0) {
            if (!ba_set_nonblock_cloexec(cfd)) {
                int e = errno;
                close(cfd);
                return e ? e : EIO;
            }
            if (out_client->fd >= 0) basio_socket_close(out_client);
            basio_socket_init(out_client, acc->ctx);
            out_client->fd     = cfd;
            out_client->family = acc->family;
            if (out_peer_ep) {
                basio_priv_endpoint_from_sockaddr((const struct sockaddr *)&ss, slen, out_peer_ep);
            }
            return 0;
        }
        if (errno == EINTR) continue;
        return errno;
    }
}

static void ba_acc_on_read_ready(int err, void *user_data) {
    basio_acceptor_t *acc = (basio_acceptor_t *)user_data;
    if (!acc || !acc->pending_cb) return;

    if (err != 0) {
        basio_wait_cb cb = acc->pending_cb;
        void         *ud = acc->pending_ud;
        acc->pending_cb   = NULL;
        acc->pending_ud   = NULL;
        acc->pending_sock = NULL;
        acc->pending_ep   = NULL;
        cb(err, ud);
        return;
    }

    int rc = basio_acceptor_try_accept(acc, acc->pending_sock, acc->pending_ep);
    if (rc == EAGAIN || rc == EWOULDBLOCK) {
        (void)basio_ctx_async_wait_fd(acc->ctx, acc->fd, BASIO_WAIT_READ, ba_acc_on_read_ready, acc);
        return;
    }

    basio_wait_cb cb = acc->pending_cb;
    void         *ud = acc->pending_ud;
    acc->pending_cb   = NULL;
    acc->pending_ud   = NULL;
    acc->pending_sock = NULL;
    acc->pending_ep   = NULL;
    cb(rc, ud);
}

BASIO_API bool basio_acceptor_async_accept(
    basio_acceptor_t *acc,
    basio_socket_t   *out_client,
    basio_endpoint_t *out_peer_ep,
    basio_wait_cb     cb,
    void             *user_data)
{
    if (!acc || !acc->ctx || acc->fd < 0 || !out_client || !cb) return false;
    acc->pending_sock = out_client;
    acc->pending_ep   = out_peer_ep;
    acc->pending_cb   = cb;
    acc->pending_ud   = user_data;
    return basio_ctx_async_wait_fd(acc->ctx, acc->fd, BASIO_WAIT_READ, ba_acc_on_read_ready, acc);
}

/* -------------------------------------------------------------------------
 * Non-Blocking UDP Datagram Socket (`basio_udp_t`)
 * ------------------------------------------------------------------------- */
BASIO_API void basio_udp_init(basio_udp_t *udp, basio_ctx_t *ctx) {
    if (!udp) return;
    memset(udp, 0, sizeof(*udp));
    udp->ctx = ctx;
    udp->fd  = -1;
}

BASIO_API size_t basio_udp_cancel(basio_udp_t *udp) {
    if (!udp || !udp->ctx || udp->fd < 0) return 0;
    return basio_ctx_cancel_fd(udp->ctx, udp->fd);
}

BASIO_API void basio_udp_close(basio_udp_t *udp) {
    if (!udp) return;
    if (udp->fd >= 0) {
        if (udp->ctx) (void)basio_ctx_cancel_fd(udp->ctx, udp->fd);
        close(udp->fd);
        udp->fd = -1;
    }
    udp->family = BASIO_AF_UNSPEC;
}

BASIO_API bool basio_udp_open(basio_udp_t *udp, basio_family_t family) {
    if (!udp || !udp->ctx) return false;
    int af = ba_family_to_af(family);
    if (af != AF_INET && af != AF_INET6 && af != AF_UNIX) return false;
    if (udp->fd >= 0) basio_udp_close(udp);

    int fd = socket(af, SOCK_DGRAM, 0);
    if (fd < 0) return false;
    if (!ba_set_nonblock_cloexec(fd)) {
        close(fd);
        return false;
    }
    udp->fd     = fd;
    udp->family = family;
    return true;
}

BASIO_API bool basio_udp_open_bind(basio_udp_t *udp, const basio_endpoint_t *bind_ep, bool reuse_addr) {
    if (!udp || !bind_ep) return false;
    if (!basio_udp_open(udp, bind_ep->family)) return false;
    if (reuse_addr && (bind_ep->family == BASIO_AF_IPV4 || bind_ep->family == BASIO_AF_IPV6)) {
        int opt = 1;
        (void)setsockopt(udp->fd, SOL_SOCKET, SO_REUSEADDR, &opt, (socklen_t)sizeof(opt));
    }
    if (bind(udp->fd, (const struct sockaddr *)bind_ep->raw_addr, (socklen_t)bind_ep->raw_len) != 0) {
        basio_udp_close(udp);
        return false;
    }
    return true;
}

BASIO_API bool basio_udp_local_endpoint(const basio_udp_t *udp, basio_endpoint_t *out_ep) {
    return udp ? ba_query_fd_endpoint(udp->fd, false, out_ep) : false;
}

BASIO_API int basio_udp_try_sendto(
    basio_udp_t            *udp,
    const void             *buf,
    size_t                  len,
    const basio_endpoint_t *dest_ep,
    size_t                 *out_n)
{
    if (out_n) *out_n = 0;
    if (!udp || udp->fd < 0 || !dest_ep || (len > 0 && !buf)) return EBADF;
    for (;;) {
        ssize_t n = sendto(udp->fd, buf, len, BASIO_PRIV_SEND_FLAGS,
                           (const struct sockaddr *)dest_ep->raw_addr,
                           (socklen_t)dest_ep->raw_len);
        if (n >= 0) {
            if (out_n) *out_n = (size_t)n;
            return 0;
        }
        if (errno == EINTR) continue;
        return errno;
    }
}

BASIO_API int basio_udp_try_recvfrom(
    basio_udp_t      *udp,
    void             *buf,
    size_t            len,
    basio_endpoint_t *out_sender_ep,
    size_t           *out_n)
{
    if (out_n) *out_n = 0;
    if (!udp || udp->fd < 0 || (len > 0 && !buf)) return EBADF;
    struct sockaddr_storage ss;
    socklen_t slen = (socklen_t)sizeof(ss);
    memset(&ss, 0, sizeof(ss));
    for (;;) {
        ssize_t n = recvfrom(udp->fd, buf, len, 0, (struct sockaddr *)&ss, &slen);
        if (n >= 0) {
            if (out_n) *out_n = (size_t)n;
            if (out_sender_ep) {
                basio_priv_endpoint_from_sockaddr((const struct sockaddr *)&ss, slen, out_sender_ep);
            }
            return 0;
        }
        if (errno == EINTR) continue;
        return errno;
    }
}

static void ba_udp_on_tx_ready(int err, void *user_data) {
    basio_udp_t *udp = (basio_udp_t *)user_data;
    if (!udp || !udp->tx_cb) return;

    if (err != 0) {
        basio_io_cb cb = udp->tx_cb;
        void       *ud = udp->tx_ud;
        udp->tx_cb = NULL;
        udp->tx_ud = NULL;
        cb(err, 0, ud);
        return;
    }

    size_t sent = 0;
    int rc = basio_udp_try_sendto(udp, udp->tx_buf, udp->tx_len, &udp->tx_dest, &sent);
    if (rc == EAGAIN || rc == EWOULDBLOCK) {
        (void)basio_ctx_async_wait_fd(udp->ctx, udp->fd, BASIO_WAIT_WRITE, ba_udp_on_tx_ready, udp);
        return;
    }
    basio_io_cb cb = udp->tx_cb;
    void       *ud = udp->tx_ud;
    udp->tx_cb = NULL;
    udp->tx_ud = NULL;
    cb(rc, sent, ud);
}

static void ba_udp_on_rx_ready(int err, void *user_data) {
    basio_udp_t *udp = (basio_udp_t *)user_data;
    if (!udp || !udp->rx_cb) return;

    if (err != 0) {
        basio_io_cb cb = udp->rx_cb;
        void       *ud = udp->rx_ud;
        udp->rx_cb = NULL;
        udp->rx_ud = NULL;
        cb(err, 0, ud);
        return;
    }

    size_t got = 0;
    int rc = basio_udp_try_recvfrom(udp, udp->rx_buf, udp->rx_len, udp->rx_sender, &got);
    if (rc == EAGAIN || rc == EWOULDBLOCK) {
        (void)basio_ctx_async_wait_fd(udp->ctx, udp->fd, BASIO_WAIT_READ, ba_udp_on_rx_ready, udp);
        return;
    }
    basio_io_cb cb = udp->rx_cb;
    void       *ud = udp->rx_ud;
    udp->rx_cb = NULL;
    udp->rx_ud = NULL;
    cb(rc, got, ud);
}

BASIO_API bool basio_udp_async_sendto(
    basio_udp_t            *udp,
    const void             *buf,
    size_t                  len,
    const basio_endpoint_t *dest_ep,
    basio_io_cb             cb,
    void                   *user_data)
{
    if (!udp || !udp->ctx || udp->fd < 0 || !dest_ep || !cb || (len > 0 && !buf)) return false;
    udp->tx_buf  = buf;
    udp->tx_len  = len;
    udp->tx_dest = *dest_ep;
    udp->tx_cb   = cb;
    udp->tx_ud   = user_data;
    return basio_ctx_async_wait_fd(udp->ctx, udp->fd, BASIO_WAIT_WRITE, ba_udp_on_tx_ready, udp);
}

BASIO_API bool basio_udp_async_recvfrom(
    basio_udp_t      *udp,
    void             *buf,
    size_t            len,
    basio_endpoint_t *out_sender_ep,
    basio_io_cb       cb,
    void             *user_data)
{
    if (!udp || !udp->ctx || udp->fd < 0 || !cb || (len > 0 && !buf)) return false;
    udp->rx_buf    = buf;
    udp->rx_len    = len;
    udp->rx_sender = out_sender_ep;
    udp->rx_cb     = cb;
    udp->rx_ud     = user_data;
    return basio_ctx_async_wait_fd(udp->ctx, udp->fd, BASIO_WAIT_READ, ba_udp_on_rx_ready, udp);
}
