/*
 * basio.h - Pure C Port of Boost.Asio
 *
 * Zero-dependency ISO C11 + POSIX/Linux implementation (sharing only the
 * common `booster_alloc_t` callback struct signature so `c/container` PMR
 * arenas plug directly into `c/asio` without cross-header dependencies):
 *   1. Reactor Event Loop (`basio_ctx_t` = `boost::asio::io_context`):
 *      Linux `epoll` backend with automatic / selectable POSIX `poll()`
 *      fallback (`-DBASIO_FORCE_POLL`), cross-thread wakeup pipe, posted
 *      completion queue (`post`), `work_guard`, `run`, `run_one`, `poll`,
 *      `poll_one`, and `run_for`.
 *   2. Min-Heap Nanosecond Steady Timer Queue (`basio_timer_t`):
 *      `CLOCK_MONOTONIC` nanosecond precision, O(log N) schedule & cancel.
 *   3. Non-Blocking TCP, UDP, and Unix-Domain Sockets + Composed Ops:
 *      `basio_endpoint_t` (IPv4, IPv6, Unix path), `basio_acceptor_t`
 *      (`async_accept`), `basio_socket_t` (`async_connect`, `async_read_some`,
 *      `async_write_some`, `basio_async_read_exact`, `basio_async_write_all`,
 *      `basio_unix_socketpair`), and `basio_udp_t` (`async_sendto`/`recvfrom`).
 *   4. Signal FD Handling (`basio_signal_set_t`):
 *      Linux `signalfd` reactor integration (with self-pipe fallback).
 *   5. Fixed Work-Stealing `thread_pool` & Bounded `channel`:
 *      Per-worker task deques with peer work stealing, plus bounded MPMC
 *      `basio_channel_t` supporting blocking, non-blocking, timed, and
 *      non-blocking reactor `async_send` / `async_recv` handoff.
 */

#ifndef BASIO_H_INCLUDED
#define BASIO_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BASIO_API
#  if defined(BASIO_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BASIO_API static __attribute__((unused))
#    else
#      define BASIO_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BASIO_SHARED_BUILD)
#      define BASIO_API __declspec(dllexport)
#    elif defined(BASIO_SHARED)
#      define BASIO_API __declspec(dllimport)
#    else
#      define BASIO_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BASIO_API __attribute__((visibility("default")))
#  else
#    define BASIO_API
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

typedef booster_alloc_t basio_alloc_t;

BASIO_API basio_alloc_t *basio_default_alloc(void);

/* Time Conversion Helpers (Nanoseconds on `CLOCK_MONOTONIC`) */
#define BASIO_NS_PER_US  1000ULL
#define BASIO_NS_PER_MS  1000000ULL
#define BASIO_NS_PER_SEC 1000000000ULL

BASIO_API uint64_t basio_now_ns(void);

/* Common Completion Callback Signatures (`err == 0` on success, else POSIX errno e.g. `ECANCELED`, `ECONNRESET`, `EOF == EPIPE/0`) */
#define BASIO_ERR_EOF (-1) /* Clean stream end-of-file when `async_read_exact` hits premature EOF */

typedef void (*basio_post_fn)(void *user_data);
typedef void (*basio_wait_cb)(int err, void *user_data);
typedef void (*basio_io_cb)(int err, size_t bytes_transferred, void *user_data);
typedef void (*basio_signal_cb)(int err, int signum, void *user_data);

/* =========================================================================
 * 1. `io_context` Reactor Event Loop (`basio_ctx_t`)
 * ========================================================================= */
typedef struct basio_ctx basio_ctx_t;

typedef enum basio_fd_ev {
    BASIO_WAIT_READ  = 1,
    BASIO_WAIT_WRITE = 2
} basio_fd_ev_t;

BASIO_API basio_ctx_t *basio_ctx_create(basio_alloc_t *alloc);
BASIO_API void         basio_ctx_destroy(basio_ctx_t *ctx);
BASIO_API const char  *basio_ctx_backend_name(const basio_ctx_t *ctx); /* "epoll" or "poll" */

/* Thread-safe handler posting & `executor_work_guard` */
BASIO_API bool   basio_ctx_post(basio_ctx_t *ctx, basio_post_fn fn, void *user_data);
BASIO_API void   basio_ctx_work_acquire(basio_ctx_t *ctx);
BASIO_API void   basio_ctx_work_release(basio_ctx_t *ctx);

/* Event loop drivers (return number of completion handlers executed) */
BASIO_API size_t basio_ctx_run(basio_ctx_t *ctx);
BASIO_API size_t basio_ctx_run_one(basio_ctx_t *ctx);
BASIO_API size_t basio_ctx_poll(basio_ctx_t *ctx);
BASIO_API size_t basio_ctx_poll_one(basio_ctx_t *ctx);
BASIO_API size_t basio_ctx_run_for(basio_ctx_t *ctx, uint64_t duration_ns);

BASIO_API void   basio_ctx_stop(basio_ctx_t *ctx);
BASIO_API bool   basio_ctx_stopped(const basio_ctx_t *ctx);
BASIO_API void   basio_ctx_restart(basio_ctx_t *ctx);

/* Low-level non-blocking FD readiness registration (`descriptor_base::async_wait`) */
BASIO_API bool   basio_ctx_async_wait_fd(
    basio_ctx_t  *ctx,
    int           fd,
    basio_fd_ev_t ev,
    basio_wait_cb cb,
    void         *user_data);
BASIO_API size_t basio_ctx_cancel_fd(basio_ctx_t *ctx, int fd);

/* =========================================================================
 * 2. Min-Heap Nanosecond Steady Timer (`basio_timer_t`)
 * ========================================================================= */
typedef struct basio_timer {
    basio_ctx_t *ctx;
    uint64_t     deadline_ns;
    uint64_t     active_token; /* Non-zero while registered in min-heap */
} basio_timer_t;

BASIO_API void   basio_timer_init(basio_timer_t *tmr, basio_ctx_t *ctx);
BASIO_API void   basio_timer_destroy(basio_timer_t *tmr);
/* Setting a new expiry cancels any pending `async_wait` with `ECANCELED` */
BASIO_API size_t basio_timer_expires_at(basio_timer_t *tmr, uint64_t abs_deadline_ns);
BASIO_API size_t basio_timer_expires_after(basio_timer_t *tmr, uint64_t delay_ns);
BASIO_API bool   basio_timer_async_wait(basio_timer_t *tmr, basio_wait_cb cb, void *user_data);
BASIO_API size_t basio_timer_cancel(basio_timer_t *tmr);

/* =========================================================================
 * 3. Signal FD Handling (`basio_signal_set_t`)
 * ========================================================================= */
typedef struct basio_signal_set_impl basio_signal_set_impl_t;

typedef struct basio_signal_set {
    basio_signal_set_impl_t *impl;
} basio_signal_set_t;

BASIO_API bool   basio_signal_set_init(basio_signal_set_t *ss, basio_ctx_t *ctx);
BASIO_API void   basio_signal_set_destroy(basio_signal_set_t *ss);
BASIO_API bool   basio_signal_set_add(basio_signal_set_t *ss, int signum);
BASIO_API bool   basio_signal_set_remove(basio_signal_set_t *ss, int signum);
BASIO_API bool   basio_signal_set_clear(basio_signal_set_t *ss);
BASIO_API bool   basio_signal_set_async_wait(basio_signal_set_t *ss, basio_signal_cb cb, void *user_data);
BASIO_API size_t basio_signal_set_cancel(basio_signal_set_t *ss);

/* =========================================================================
 * 4. Endpoints & Non-Blocking TCP, UDP, and Unix-Domain Sockets
 * ========================================================================= */
typedef enum basio_family {
    BASIO_AF_UNSPEC = 0,
    BASIO_AF_IPV4   = 1,
    BASIO_AF_IPV6   = 2,
    BASIO_AF_UNIX   = 3
} basio_family_t;

typedef struct basio_endpoint {
    basio_family_t family;
    uint16_t       port;
    uint8_t        raw_addr[128]; /* Holds `sockaddr_storage` cleanly without POSIX headers */
    uint32_t       raw_len;
} basio_endpoint_t;

/* Endpoint Constructors & Formatters */
BASIO_API bool     basio_endpoint_ipv4(const char *ip_or_null, uint16_t port, basio_endpoint_t *out_ep);
BASIO_API bool     basio_endpoint_ipv6(const char *ip6_or_null, uint16_t port, basio_endpoint_t *out_ep);
BASIO_API bool     basio_endpoint_unix(const char *path, basio_endpoint_t *out_ep);
BASIO_API uint16_t basio_endpoint_port(const basio_endpoint_t *ep);
BASIO_API size_t   basio_endpoint_to_str(const basio_endpoint_t *ep, char *buf, size_t buf_cap);

/* --- Non-Blocking Stream Socket (`basio_socket_t`: TCP IPv4/IPv6 & Unix Stream) --- */
typedef struct basio_socket {
    basio_ctx_t   *ctx;
    int            fd;
    basio_family_t family;

    /* Pending async read / read_exact state */
    uint8_t       *rx_buf;
    size_t         rx_total;
    size_t         rx_done;
    bool           rx_exact;
    basio_io_cb    rx_cb;
    void          *rx_ud;

    /* Pending async connect / write / write_all state */
    const uint8_t *tx_buf;
    size_t         tx_total;
    size_t         tx_done;
    bool           tx_all;
    bool           connecting;
    basio_wait_cb  conn_cb;
    void          *conn_ud;
    basio_io_cb    tx_cb;
    void          *tx_ud;
} basio_socket_t;

BASIO_API void   basio_socket_init(basio_socket_t *sock, basio_ctx_t *ctx);
BASIO_API void   basio_socket_close(basio_socket_t *sock);
BASIO_API bool   basio_socket_is_open(const basio_socket_t *sock);
BASIO_API int    basio_socket_native_fd(const basio_socket_t *sock);
BASIO_API size_t basio_socket_cancel(basio_socket_t *sock);
BASIO_API bool   basio_socket_set_nodelay(basio_socket_t *sock, bool enable);
BASIO_API bool   basio_socket_local_endpoint(const basio_socket_t *sock, basio_endpoint_t *out_ep);
BASIO_API bool   basio_socket_remote_endpoint(const basio_socket_t *sock, basio_endpoint_t *out_ep);

/* Create connected pair of non-blocking Unix-domain stream sockets (`local::connect_pair`) */
BASIO_API bool   basio_unix_socketpair(basio_ctx_t *ctx, basio_socket_t *out_a, basio_socket_t *out_b);

/* Non-blocking synchronous attempts (`0` = ok, `EAGAIN`/`EWOULDBLOCK` = retry, `BASIO_ERR_EOF` on 0-byte read) */
BASIO_API int    basio_socket_try_read_some(basio_socket_t *sock, void *buf, size_t len, size_t *out_n);
BASIO_API int    basio_socket_try_write_some(basio_socket_t *sock, const void *buf, size_t len, size_t *out_n);

/* Proactor Asynchronous Stream Operations */
BASIO_API bool   basio_socket_async_connect(
    basio_socket_t         *sock,
    const basio_endpoint_t *peer_ep,
    basio_wait_cb           cb,
    void                   *user_data);

BASIO_API bool   basio_socket_async_read_some(
    basio_socket_t *sock,
    void           *buf,
    size_t          len,
    basio_io_cb     cb,
    void           *user_data);

BASIO_API bool   basio_socket_async_write_some(
    basio_socket_t *sock,
    const void     *buf,
    size_t          len,
    basio_io_cb     cb,
    void           *user_data);

/* Composed Operations (`boost::asio::async_read` / `boost::asio::async_write`) */
BASIO_API bool   basio_async_read_exact(
    basio_socket_t *sock,
    void           *buf,
    size_t          exact_bytes,
    basio_io_cb     cb,
    void           *user_data);

BASIO_API bool   basio_async_write_all(
    basio_socket_t *sock,
    const void     *buf,
    size_t          total_bytes,
    basio_io_cb     cb,
    void           *user_data);

/* --- Non-Blocking Stream Acceptor (`basio_acceptor_t`: TCP & Unix Stream) --- */
typedef struct basio_acceptor {
    basio_ctx_t     *ctx;
    int              fd;
    basio_family_t   family;
    basio_socket_t  *pending_sock;
    basio_endpoint_t *pending_ep;
    basio_wait_cb    pending_cb;
    void            *pending_ud;
} basio_acceptor_t;

BASIO_API void   basio_acceptor_init(basio_acceptor_t *acc, basio_ctx_t *ctx);
BASIO_API bool   basio_acceptor_open_bind_listen(
    basio_acceptor_t       *acc,
    const basio_endpoint_t *bind_ep,
    int                     backlog,
    bool                    reuse_addr);
BASIO_API void   basio_acceptor_close(basio_acceptor_t *acc);
BASIO_API size_t basio_acceptor_cancel(basio_acceptor_t *acc);
BASIO_API bool   basio_acceptor_local_endpoint(const basio_acceptor_t *acc, basio_endpoint_t *out_ep);
BASIO_API int    basio_acceptor_try_accept(
    basio_acceptor_t *acc,
    basio_socket_t   *out_client,
    basio_endpoint_t *out_peer_ep);
BASIO_API bool   basio_acceptor_async_accept(
    basio_acceptor_t *acc,
    basio_socket_t   *out_client,
    basio_endpoint_t *out_peer_ep,
    basio_wait_cb     cb,
    void             *user_data);

/* --- Non-Blocking UDP Datagram Socket (`basio_udp_t`: IPv4 / IPv6) --- */
typedef struct basio_udp {
    basio_ctx_t      *ctx;
    int               fd;
    basio_family_t    family;

    void             *rx_buf;
    size_t            rx_len;
    basio_endpoint_t *rx_sender;
    basio_io_cb       rx_cb;
    void             *rx_ud;

    const void       *tx_buf;
    size_t            tx_len;
    basio_endpoint_t  tx_dest;
    basio_io_cb       tx_cb;
    void             *tx_ud;
} basio_udp_t;

BASIO_API void   basio_udp_init(basio_udp_t *udp, basio_ctx_t *ctx);
BASIO_API bool   basio_udp_open(basio_udp_t *udp, basio_family_t family);
BASIO_API bool   basio_udp_open_bind(basio_udp_t *udp, const basio_endpoint_t *bind_ep, bool reuse_addr);
BASIO_API void   basio_udp_close(basio_udp_t *udp);
BASIO_API size_t basio_udp_cancel(basio_udp_t *udp);
BASIO_API bool   basio_udp_local_endpoint(const basio_udp_t *udp, basio_endpoint_t *out_ep);

BASIO_API int    basio_udp_try_sendto(
    basio_udp_t            *udp,
    const void             *buf,
    size_t                  len,
    const basio_endpoint_t *dest_ep,
    size_t                 *out_n);

BASIO_API int    basio_udp_try_recvfrom(
    basio_udp_t      *udp,
    void             *buf,
    size_t            len,
    basio_endpoint_t *out_sender_ep,
    size_t           *out_n);

BASIO_API bool   basio_udp_async_sendto(
    basio_udp_t            *udp,
    const void             *buf,
    size_t                  len,
    const basio_endpoint_t *dest_ep,
    basio_io_cb             cb,
    void                   *user_data);

BASIO_API bool   basio_udp_async_recvfrom(
    basio_udp_t      *udp,
    void             *buf,
    size_t            len,
    basio_endpoint_t *out_sender_ep,
    basio_io_cb       cb,
    void             *user_data);

/* =========================================================================
 * 5. Fixed Work-Stealing `thread_pool` & Bounded `channel`
 * ========================================================================= */
typedef struct basio_thread_pool basio_thread_pool_t;
typedef struct basio_channel     basio_channel_t;

BASIO_API basio_thread_pool_t *basio_pool_create(size_t num_threads, basio_alloc_t *alloc);
BASIO_API void                 basio_pool_destroy(basio_thread_pool_t *pool);
BASIO_API size_t               basio_pool_num_threads(const basio_thread_pool_t *pool);
BASIO_API bool                 basio_pool_post(basio_thread_pool_t *pool, basio_post_fn fn, void *arg);
/* Blocks until all posted & child-posted tasks finish executing */
BASIO_API void                 basio_pool_wait(basio_thread_pool_t *pool);
/* Stops workers immediately without draining remaining queued tasks and joins threads */
BASIO_API void                 basio_pool_stop(basio_thread_pool_t *pool);

/* Bounded MPMC Channel (Sync + Timed + Reactor Async `async_send` / `async_recv`) */
BASIO_API basio_channel_t *basio_channel_create(size_t elem_size, size_t capacity, basio_alloc_t *alloc);
BASIO_API void             basio_channel_destroy(basio_channel_t *ch);
BASIO_API void             basio_channel_close(basio_channel_t *ch);
BASIO_API bool             basio_channel_is_open(const basio_channel_t *ch);
BASIO_API size_t           basio_channel_size(const basio_channel_t *ch);
BASIO_API size_t           basio_channel_capacity(const basio_channel_t *ch);

/* Return 0 on success, `EAGAIN` on full/empty (for try_*), `ETIMEDOUT`, or `EPIPE` when closed */
BASIO_API int  basio_channel_try_send(basio_channel_t *ch, const void *elem);
BASIO_API int  basio_channel_try_recv(basio_channel_t *ch, void *out_elem);
BASIO_API int  basio_channel_send(basio_channel_t *ch, const void *elem);
BASIO_API int  basio_channel_recv(basio_channel_t *ch, void *out_elem);
BASIO_API int  basio_channel_timed_send(basio_channel_t *ch, const void *elem, uint64_t timeout_ns);
BASIO_API int  basio_channel_timed_recv(basio_channel_t *ch, void *out_elem, uint64_t timeout_ns);

/* Non-blocking Reactor Handoff: completes on `ctx` with `err == 0` or `EPIPE`/`ECANCELED` */
BASIO_API bool basio_channel_async_send(
    basio_channel_t *ch,
    basio_ctx_t     *ctx,
    const void      *elem,
    basio_wait_cb    cb,
    void            *user_data);

BASIO_API bool basio_channel_async_recv(
    basio_channel_t *ch,
    basio_ctx_t     *ctx,
    void            *out_elem,
    basio_wait_cb    cb,
    void            *user_data);

#ifdef __cplusplus
}
#endif

#endif /* BASIO_H_INCLUDED */
