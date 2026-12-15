/*
 * single_header/basio.h - Single-Header Pure C Boost.Asio Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -pthread):
 *     In ONE .c file (before any system headers):
 *       #define BASIO_IMPLEMENTATION
 *       #include "basio.h"
 *     In all other files:
 *       #include "basio.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -pthread):
 *       #define BASIO_HEADER_ONLY
 *       #include "basio.h"
 */
#ifdef BASIO_HEADER_ONLY
#  ifndef BASIO_STATIC
#    define BASIO_STATIC
#  endif
#  ifndef BASIO_IMPLEMENTATION
#    define BASIO_IMPLEMENTATION
#  endif
#endif

#ifdef BASIO_IMPLEMENTATION
#  ifndef _XOPEN_SOURCE
#    define _XOPEN_SOURCE 700
#  endif
#  ifndef _DEFAULT_SOURCE
#    define _DEFAULT_SOURCE 1
#  endif
#endif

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

#ifdef BASIO_IMPLEMENTATION
#ifndef BASIO_IMPLEMENTATION_INCLUDED
#define BASIO_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BASIO_AMALGAMATED 1

/* --- Begin basio_internal.h --- */
/*
 * basio_internal.h - Internal POSIX/Linux definitions for Boost.Asio C port
 */

#ifndef BASIO_INTERNAL_H_INCLUDED
#define BASIO_INTERNAL_H_INCLUDED

#ifndef _XOPEN_SOURCE
#  define _XOPEN_SOURCE 700
#endif
#ifndef _DEFAULT_SOURCE
#  define _DEFAULT_SOURCE 1
#endif

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#if defined(__linux__) && !defined(BASIO_FORCE_POLL)
#  include <sys/epoll.h>
#  define BASIO_USE_EPOLL 1
#endif

#if defined(__linux__)
#  include <sys/signalfd.h>
#  define BASIO_USE_SIGNALFD 1
#endif

#ifndef BASIO_INTERNAL
#  if defined(BASIO_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BASIO_INTERNAL static __attribute__((unused))
#    else
#      define BASIO_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BASIO_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BASIO_INTERNAL
#  endif
#endif

#define BASIO_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

static inline basio_alloc_t *ba_resolve_alloc(basio_alloc_t *a) {
    return a ? a : basio_default_alloc();
}

static inline void *ba_alloc(basio_alloc_t *a, size_t bytes) {
    if (bytes == 0) bytes = 1u;
    return a->alloc_fn(bytes, BASIO_DEFAULT_ALIGN, a->ctx);
}

static inline void ba_free(basio_alloc_t *a, void *ptr, size_t bytes) {
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    a->free_fn(ptr, bytes, BASIO_DEFAULT_ALIGN, a->ctx);
}

static inline bool ba_set_nonblock_cloexec(int fd) {
    if (fd < 0) return false;
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl < 0) return false;
    if (fcntl(fd, F_SETFL, fl | O_NONBLOCK) < 0) return false;
    int fdfl = fcntl(fd, F_GETFD, 0);
    if (fdfl >= 0) {
        (void)fcntl(fd, F_SETFD, fdfl | FD_CLOEXEC);
    }
    return true;
}

/* Internal cross-file functions on `basio_ctx_t` */
BASIO_INTERNAL basio_alloc_t *basio_priv_ctx_alloc(const basio_ctx_t *ctx);
BASIO_INTERNAL bool           basio_priv_ctx_post_wait_cb(basio_ctx_t *ctx, basio_wait_cb cb, int err, void *ud);
BASIO_INTERNAL bool           basio_priv_ctx_post_io_cb(basio_ctx_t *ctx, basio_io_cb cb, int err, size_t n, void *ud);
BASIO_INTERNAL void           basio_priv_endpoint_from_sockaddr(const struct sockaddr *sa, socklen_t salen, basio_endpoint_t *out_ep);

#endif /* BASIO_INTERNAL_H_INCLUDED */
/* --- End basio_internal.h --- */

/* --- Begin basio_reactor.c --- */
/*
 * basio_reactor.c - io_context reactor (epoll + poll fallback), min-heap
 *                   nanosecond steady_timer queue, and signalfd signal_set
 */

#include <stdio.h>

/* -------------------------------------------------------------------------
 * Default Allocator & Monotonic Nanosecond Clock
 * ------------------------------------------------------------------------- */
static void *ba_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0) bytes = 1u;
    if (align <= 16u) {
        return malloc(bytes);
    }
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

static void ba_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) return;
    if (align <= 16u) {
        free(ptr);
    } else {
        free(((void **)ptr)[-1]);
    }
}

static basio_alloc_t g_basio_default_alloc = { ba_default_alloc_fn, ba_default_free_fn, NULL };

BASIO_API basio_alloc_t *basio_default_alloc(void) {
    return &g_basio_default_alloc;
}

BASIO_API uint64_t basio_now_ns(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (uint64_t)ts.tv_sec * BASIO_NS_PER_SEC + (uint64_t)ts.tv_nsec;
}

/* -------------------------------------------------------------------------
 * Internal Reactor Data Structures
 * ------------------------------------------------------------------------- */
typedef enum {
    BA_TASK_POST = 0,
    BA_TASK_WAIT,
    BA_TASK_IO,
    BA_TASK_SIG
} ba_task_kind_t;

typedef struct ba_task {
    struct ba_task *next;
    ba_task_kind_t  kind;
    int             err;
    int             signum;
    size_t          bytes;
    void           *ud;
    union {
        basio_post_fn   post_fn;
        basio_wait_cb   wait_cb;
        basio_io_cb     io_cb;
        basio_signal_cb sig_cb;
    } fn;
} ba_task_t;

typedef struct {
    bool          in_epoll;
    bool          has_read;
    bool          has_write;
    basio_wait_cb read_cb;
    void         *read_ud;
    basio_wait_cb write_cb;
    void         *write_ud;
} ba_fd_slot_t;

typedef struct {
    uint64_t       deadline_ns;
    uint64_t       token;
    basio_timer_t *owner;
    basio_wait_cb  cb;
    void          *ud;
} ba_timer_node_t;

struct basio_ctx {
    basio_alloc_t   *alloc;
    pthread_mutex_t  mtx;
    int              wake_pipe[2];
    bool             wake_pending;
    bool             stopped;
    size_t           work_guards;

#if defined(BASIO_USE_EPOLL)
    int              epoll_fd;
#else
    struct pollfd   *poll_fds;
    size_t           poll_cap;
#endif

    ba_fd_slot_t    *fd_slots;
    size_t           fd_cap;
    size_t           active_fd_waits;

    ba_timer_node_t *timer_heap;
    size_t           timer_count;
    size_t           timer_cap;
    uint64_t         next_timer_token;

    ba_task_t       *task_head;
    ba_task_t       *task_tail;
    size_t           task_count;
    ba_task_t       *free_tasks;
};

BASIO_INTERNAL basio_alloc_t *basio_priv_ctx_alloc(const basio_ctx_t *ctx) {
    return ctx ? ctx->alloc : basio_default_alloc();
}

/* Must be called with `ctx->mtx` held */
static void ba_wake_reactor_locked(basio_ctx_t *ctx) {
    if (!ctx->wake_pending && ctx->wake_pipe[1] >= 0) {
        ctx->wake_pending = true;
        uint8_t byte = 1u;
        ssize_t r = write(ctx->wake_pipe[1], &byte, 1u);
        (void)r;
    }
}

/* Must be called with `ctx->mtx` held */
static void ba_drain_wake_pipe_locked(basio_ctx_t *ctx) {
    uint8_t buf[64];
    while (read(ctx->wake_pipe[0], buf, sizeof(buf)) > 0) {}
    ctx->wake_pending = false;
}

static ba_task_t *ba_alloc_task_locked(basio_ctx_t *ctx) {
    if (ctx->free_tasks) {
        ba_task_t *t = ctx->free_tasks;
        ctx->free_tasks = t->next;
        memset(t, 0, sizeof(*t));
        return t;
    }
    ba_task_t *t = (ba_task_t *)ba_alloc(ctx->alloc, sizeof(ba_task_t));
    if (t) memset(t, 0, sizeof(*t));
    return t;
}

static void ba_enqueue_task_locked(basio_ctx_t *ctx, ba_task_t *t, bool wake) {
    t->next = NULL;
    if (ctx->task_tail) {
        ctx->task_tail->next = t;
    } else {
        ctx->task_head = t;
    }
    ctx->task_tail = t;
    ctx->task_count++;
    if (wake) {
        ba_wake_reactor_locked(ctx);
    }
}

static ba_task_t *ba_dequeue_task_locked(basio_ctx_t *ctx) {
    ba_task_t *t = ctx->task_head;
    if (!t) return NULL;
    ctx->task_head = t->next;
    if (!ctx->task_head) ctx->task_tail = NULL;
    ctx->task_count--;
    t->next = NULL;
    return t;
}

static bool ba_has_outstanding_work_locked(const basio_ctx_t *ctx) {
    return ctx->task_count > 0 ||
           ctx->active_fd_waits > 0 ||
           ctx->timer_count > 0 ||
           ctx->work_guards > 0;
}

/* -------------------------------------------------------------------------
 * `basio_ctx_t` Creation, Destruction, & Task Posting
 * ------------------------------------------------------------------------- */
BASIO_API basio_ctx_t *basio_ctx_create(basio_alloc_t *alloc) {
    basio_alloc_t *a = ba_resolve_alloc(alloc);
    basio_ctx_t *ctx = (basio_ctx_t *)ba_alloc(a, sizeof(basio_ctx_t));
    if (!ctx) return NULL;
    memset(ctx, 0, sizeof(*ctx));
    ctx->alloc        = a;
    ctx->wake_pipe[0] = -1;
    ctx->wake_pipe[1] = -1;

    if (pthread_mutex_init(&ctx->mtx, NULL) != 0) {
        ba_free(a, ctx, sizeof(basio_ctx_t));
        return NULL;
    }

    if (pipe(ctx->wake_pipe) != 0 ||
        !ba_set_nonblock_cloexec(ctx->wake_pipe[0]) ||
        !ba_set_nonblock_cloexec(ctx->wake_pipe[1]))
    {
        if (ctx->wake_pipe[0] >= 0) close(ctx->wake_pipe[0]);
        if (ctx->wake_pipe[1] >= 0) close(ctx->wake_pipe[1]);
        pthread_mutex_destroy(&ctx->mtx);
        ba_free(a, ctx, sizeof(basio_ctx_t));
        return NULL;
    }

#if defined(BASIO_USE_EPOLL)
    ctx->epoll_fd = epoll_create1(EPOLL_CLOEXEC);
    if (ctx->epoll_fd < 0) {
        close(ctx->wake_pipe[0]);
        close(ctx->wake_pipe[1]);
        pthread_mutex_destroy(&ctx->mtx);
        ba_free(a, ctx, sizeof(basio_ctx_t));
        return NULL;
    }
    struct epoll_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.events  = EPOLLIN;
    ev.data.fd = ctx->wake_pipe[0];
    if (epoll_ctl(ctx->epoll_fd, EPOLL_CTL_ADD, ctx->wake_pipe[0], &ev) != 0) {
        close(ctx->epoll_fd);
        close(ctx->wake_pipe[0]);
        close(ctx->wake_pipe[1]);
        pthread_mutex_destroy(&ctx->mtx);
        ba_free(a, ctx, sizeof(basio_ctx_t));
        return NULL;
    }
#endif

    return ctx;
}

BASIO_API void basio_ctx_destroy(basio_ctx_t *ctx) {
    if (!ctx) return;
    basio_alloc_t *a = ctx->alloc;

#if defined(BASIO_USE_EPOLL)
    if (ctx->epoll_fd >= 0) close(ctx->epoll_fd);
#else
    if (ctx->poll_fds) {
        ba_free(a, ctx->poll_fds, ctx->poll_cap * sizeof(struct pollfd));
    }
#endif
    if (ctx->wake_pipe[0] >= 0) close(ctx->wake_pipe[0]);
    if (ctx->wake_pipe[1] >= 0) close(ctx->wake_pipe[1]);

    if (ctx->fd_slots) {
        ba_free(a, ctx->fd_slots, ctx->fd_cap * sizeof(ba_fd_slot_t));
    }
    if (ctx->timer_heap) {
        ba_free(a, ctx->timer_heap, ctx->timer_cap * sizeof(ba_timer_node_t));
    }

    ba_task_t *t = ctx->task_head;
    while (t) {
        ba_task_t *next = t->next;
        ba_free(a, t, sizeof(ba_task_t));
        t = next;
    }
    t = ctx->free_tasks;
    while (t) {
        ba_task_t *next = t->next;
        ba_free(a, t, sizeof(ba_task_t));
        t = next;
    }

    pthread_mutex_destroy(&ctx->mtx);
    ba_free(a, ctx, sizeof(basio_ctx_t));
}

BASIO_API const char *basio_ctx_backend_name(const basio_ctx_t *ctx) {
    (void)ctx;
#if defined(BASIO_USE_EPOLL)
    return "epoll";
#else
    return "poll";
#endif
}

BASIO_API bool basio_ctx_post(basio_ctx_t *ctx, basio_post_fn fn, void *user_data) {
    if (!ctx || !fn) return false;
    pthread_mutex_lock(&ctx->mtx);
    ba_task_t *t = ba_alloc_task_locked(ctx);
    if (!t) {
        pthread_mutex_unlock(&ctx->mtx);
        return false;
    }
    t->kind       = BA_TASK_POST;
    t->fn.post_fn = fn;
    t->ud         = user_data;
    ba_enqueue_task_locked(ctx, t, true);
    pthread_mutex_unlock(&ctx->mtx);
    return true;
}

BASIO_INTERNAL bool basio_priv_ctx_post_wait_cb(basio_ctx_t *ctx, basio_wait_cb cb, int err, void *ud) {
    if (!ctx || !cb) return false;
    pthread_mutex_lock(&ctx->mtx);
    ba_task_t *t = ba_alloc_task_locked(ctx);
    if (!t) {
        pthread_mutex_unlock(&ctx->mtx);
        return false;
    }
    t->kind       = BA_TASK_WAIT;
    t->fn.wait_cb = cb;
    t->err        = err;
    t->ud         = ud;
    ba_enqueue_task_locked(ctx, t, true);
    pthread_mutex_unlock(&ctx->mtx);
    return true;
}

BASIO_INTERNAL bool basio_priv_ctx_post_io_cb(basio_ctx_t *ctx, basio_io_cb cb, int err, size_t n, void *ud) {
    if (!ctx || !cb) return false;
    pthread_mutex_lock(&ctx->mtx);
    ba_task_t *t = ba_alloc_task_locked(ctx);
    if (!t) {
        pthread_mutex_unlock(&ctx->mtx);
        return false;
    }
    t->kind     = BA_TASK_IO;
    t->fn.io_cb = cb;
    t->err      = err;
    t->bytes    = n;
    t->ud       = ud;
    ba_enqueue_task_locked(ctx, t, true);
    pthread_mutex_unlock(&ctx->mtx);
    return true;
}

static bool ba_ctx_post_sig_cb(basio_ctx_t *ctx, basio_signal_cb cb, int err, int signum, void *ud) {
    if (!ctx || !cb) return false;
    pthread_mutex_lock(&ctx->mtx);
    ba_task_t *t = ba_alloc_task_locked(ctx);
    if (!t) {
        pthread_mutex_unlock(&ctx->mtx);
        return false;
    }
    t->kind      = BA_TASK_SIG;
    t->fn.sig_cb = cb;
    t->err       = err;
    t->signum    = signum;
    t->ud        = ud;
    ba_enqueue_task_locked(ctx, t, true);
    pthread_mutex_unlock(&ctx->mtx);
    return true;
}

BASIO_API void basio_ctx_work_acquire(basio_ctx_t *ctx) {
    if (!ctx) return;
    pthread_mutex_lock(&ctx->mtx);
    ctx->work_guards++;
    pthread_mutex_unlock(&ctx->mtx);
}

BASIO_API void basio_ctx_work_release(basio_ctx_t *ctx) {
    if (!ctx) return;
    pthread_mutex_lock(&ctx->mtx);
    if (ctx->work_guards > 0) {
        ctx->work_guards--;
        if (ctx->work_guards == 0) {
            ba_wake_reactor_locked(ctx);
        }
    }
    pthread_mutex_unlock(&ctx->mtx);
}

BASIO_API void basio_ctx_stop(basio_ctx_t *ctx) {
    if (!ctx) return;
    pthread_mutex_lock(&ctx->mtx);
    ctx->stopped = true;
    ba_wake_reactor_locked(ctx);
    pthread_mutex_unlock(&ctx->mtx);
}

BASIO_API bool basio_ctx_stopped(const basio_ctx_t *ctx) {
    if (!ctx) return true;
    pthread_mutex_lock((pthread_mutex_t *)&ctx->mtx);
    bool s = ctx->stopped;
    pthread_mutex_unlock((pthread_mutex_t *)&ctx->mtx);
    return s;
}

BASIO_API void basio_ctx_restart(basio_ctx_t *ctx) {
    if (!ctx) return;
    pthread_mutex_lock(&ctx->mtx);
    ctx->stopped = false;
    pthread_mutex_unlock(&ctx->mtx);
}

/* -------------------------------------------------------------------------
 * FD Slot Registration (`epoll` & `poll`)
 * ------------------------------------------------------------------------- */
static bool ba_ensure_fd_slot_locked(basio_ctx_t *ctx, int fd) {
    if (fd < 0) return false;
    size_t ufd = (size_t)fd;
    if (ufd < ctx->fd_cap) return true;
    size_t ncap = (ctx->fd_cap == 0) ? 32u : ctx->fd_cap;
    while (ncap <= ufd) ncap *= 2u;

    ba_fd_slot_t *ns = (ba_fd_slot_t *)ba_alloc(ctx->alloc, ncap * sizeof(ba_fd_slot_t));
    if (!ns) return false;
    memset(ns, 0, ncap * sizeof(ba_fd_slot_t));
    if (ctx->fd_cap > 0) {
        memcpy(ns, ctx->fd_slots, ctx->fd_cap * sizeof(ba_fd_slot_t));
        ba_free(ctx->alloc, ctx->fd_slots, ctx->fd_cap * sizeof(ba_fd_slot_t));
    }
    ctx->fd_slots = ns;
    ctx->fd_cap   = ncap;
    return true;
}

static bool ba_sync_fd_backend_locked(basio_ctx_t *ctx, int fd, ba_fd_slot_t *slot) {
#if defined(BASIO_USE_EPOLL)
    uint32_t events = 0;
    if (slot->has_read)  events |= EPOLLIN | EPOLLRDHUP;
    if (slot->has_write) events |= EPOLLOUT;

    if (events == 0) {
        if (slot->in_epoll) {
            (void)epoll_ctl(ctx->epoll_fd, EPOLL_CTL_DEL, fd, NULL);
            slot->in_epoll = false;
        }
        return true;
    }

    struct epoll_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.events  = events;
    ev.data.fd = fd;
    int op = slot->in_epoll ? EPOLL_CTL_MOD : EPOLL_CTL_ADD;
    if (epoll_ctl(ctx->epoll_fd, op, fd, &ev) != 0) {
        return false;
    }
    slot->in_epoll = true;
    return true;
#else
    (void)ctx;
    (void)fd;
    (void)slot;
    return true;
#endif
}

BASIO_API bool basio_ctx_async_wait_fd(
    basio_ctx_t  *ctx,
    int           fd,
    basio_fd_ev_t ev,
    basio_wait_cb cb,
    void         *user_data)
{
    if (!ctx || fd < 0 || !cb || (ev != BASIO_WAIT_READ && ev != BASIO_WAIT_WRITE)) {
        return false;
    }
    pthread_mutex_lock(&ctx->mtx);
    if (!ba_ensure_fd_slot_locked(ctx, fd)) {
        pthread_mutex_unlock(&ctx->mtx);
        return false;
    }

    ba_fd_slot_t *slot = &ctx->fd_slots[fd];
    /* Cancel any prior wait in the same direction */
    if (ev == BASIO_WAIT_READ && slot->has_read) {
        ba_task_t *ct = ba_alloc_task_locked(ctx);
        if (ct) {
            ct->kind       = BA_TASK_WAIT;
            ct->fn.wait_cb = slot->read_cb;
            ct->err        = ECANCELED;
            ct->ud         = slot->read_ud;
            ba_enqueue_task_locked(ctx, ct, false);
        }
        slot->has_read = false;
        ctx->active_fd_waits--;
    } else if (ev == BASIO_WAIT_WRITE && slot->has_write) {
        ba_task_t *ct = ba_alloc_task_locked(ctx);
        if (ct) {
            ct->kind       = BA_TASK_WAIT;
            ct->fn.wait_cb = slot->write_cb;
            ct->err        = ECANCELED;
            ct->ud         = slot->write_ud;
            ba_enqueue_task_locked(ctx, ct, false);
        }
        slot->has_write = false;
        ctx->active_fd_waits--;
    }

    if (ev == BASIO_WAIT_READ) {
        slot->has_read = true;
        slot->read_cb  = cb;
        slot->read_ud  = user_data;
    } else {
        slot->has_write = true;
        slot->write_cb  = cb;
        slot->write_ud  = user_data;
    }
    ctx->active_fd_waits++;

    if (!ba_sync_fd_backend_locked(ctx, fd, slot)) {
        if (ev == BASIO_WAIT_READ) slot->has_read = false;
        else                       slot->has_write = false;
        ctx->active_fd_waits--;
        pthread_mutex_unlock(&ctx->mtx);
        return false;
    }

    ba_wake_reactor_locked(ctx);
    pthread_mutex_unlock(&ctx->mtx);
    return true;
}

BASIO_API size_t basio_ctx_cancel_fd(basio_ctx_t *ctx, int fd) {
    if (!ctx || fd < 0) return 0;
    pthread_mutex_lock(&ctx->mtx);
    if ((size_t)fd >= ctx->fd_cap) {
        pthread_mutex_unlock(&ctx->mtx);
        return 0;
    }
    ba_fd_slot_t *slot = &ctx->fd_slots[fd];
    size_t cancelled = 0;

    if (slot->has_read) {
        ba_task_t *t = ba_alloc_task_locked(ctx);
        if (t) {
            t->kind       = BA_TASK_WAIT;
            t->fn.wait_cb = slot->read_cb;
            t->err        = ECANCELED;
            t->ud         = slot->read_ud;
            ba_enqueue_task_locked(ctx, t, false);
        }
        slot->has_read = false;
        slot->read_cb  = NULL;
        slot->read_ud  = NULL;
        ctx->active_fd_waits--;
        cancelled++;
    }
    if (slot->has_write) {
        ba_task_t *t = ba_alloc_task_locked(ctx);
        if (t) {
            t->kind       = BA_TASK_WAIT;
            t->fn.wait_cb = slot->write_cb;
            t->err        = ECANCELED;
            t->ud         = slot->write_ud;
            ba_enqueue_task_locked(ctx, t, false);
        }
        slot->has_write = false;
        slot->write_cb  = NULL;
        slot->write_ud  = NULL;
        ctx->active_fd_waits--;
        cancelled++;
    }

    if (cancelled > 0 || slot->in_epoll) {
        (void)ba_sync_fd_backend_locked(ctx, fd, slot);
        if (cancelled > 0) ba_wake_reactor_locked(ctx);
    }
    pthread_mutex_unlock(&ctx->mtx);
    return cancelled;
}

/* -------------------------------------------------------------------------
 * Min-Heap Nanosecond Timer Queue (`basio_timer_t`)
 * ------------------------------------------------------------------------- */
static bool ba_timer_less(const ba_timer_node_t *a, const ba_timer_node_t *b) {
    if (a->deadline_ns != b->deadline_ns) return a->deadline_ns < b->deadline_ns;
    return a->token < b->token;
}

static void ba_heap_sift_up(ba_timer_node_t *heap, size_t idx) {
    while (idx > 0) {
        size_t parent = (idx - 1u) / 2u;
        if (!ba_timer_less(&heap[idx], &heap[parent])) break;
        ba_timer_node_t tmp = heap[parent];
        heap[parent] = heap[idx];
        heap[idx]    = tmp;
        idx          = parent;
    }
}

static void ba_heap_sift_down(ba_timer_node_t *heap, size_t count, size_t idx) {
    for (;;) {
        size_t left  = idx * 2u + 1u;
        size_t right = idx * 2u + 2u;
        size_t best  = idx;
        if (left < count && ba_timer_less(&heap[left], &heap[best]))   best = left;
        if (right < count && ba_timer_less(&heap[right], &heap[best])) best = right;
        if (best == idx) break;
        ba_timer_node_t tmp = heap[idx];
        heap[idx]  = heap[best];
        heap[best] = tmp;
        idx        = best;
    }
}

static void ba_heap_remove_at_locked(basio_ctx_t *ctx, size_t idx) {
    size_t last = --ctx->timer_count;
    if (idx < last) {
        ctx->timer_heap[idx] = ctx->timer_heap[last];
        ba_heap_sift_up(ctx->timer_heap, idx);
        ba_heap_sift_down(ctx->timer_heap, ctx->timer_count, idx);
    }
}

static size_t ba_cancel_timer_token_locked(basio_ctx_t *ctx, uint64_t token) {
    if (token == 0) return 0;
    for (size_t i = 0; i < ctx->timer_count; ++i) {
        if (ctx->timer_heap[i].token == token) {
            ba_timer_node_t removed = ctx->timer_heap[i];
            if (removed.owner && removed.owner->active_token == token) {
                removed.owner->active_token = 0;
            }
            ba_heap_remove_at_locked(ctx, i);
            ba_task_t *t = ba_alloc_task_locked(ctx);
            if (t) {
                t->kind       = BA_TASK_WAIT;
                t->fn.wait_cb = removed.cb;
                t->err        = ECANCELED;
                t->ud         = removed.ud;
                ba_enqueue_task_locked(ctx, t, true);
            }
            return 1u;
        }
    }
    return 0;
}

BASIO_API void basio_timer_init(basio_timer_t *tmr, basio_ctx_t *ctx) {
    if (!tmr) return;
    tmr->ctx          = ctx;
    tmr->deadline_ns  = 0;
    tmr->active_token = 0;
}

BASIO_API void basio_timer_destroy(basio_timer_t *tmr) {
    if (!tmr) return;
    (void)basio_timer_cancel(tmr);
    tmr->ctx = NULL;
}

BASIO_API size_t basio_timer_cancel(basio_timer_t *tmr) {
    if (!tmr || !tmr->ctx || tmr->active_token == 0) return 0;
    basio_ctx_t *ctx = tmr->ctx;
    pthread_mutex_lock(&ctx->mtx);
    uint64_t tok = tmr->active_token;
    tmr->active_token = 0;
    size_t c = ba_cancel_timer_token_locked(ctx, tok);
    pthread_mutex_unlock(&ctx->mtx);
    return c;
}

BASIO_API size_t basio_timer_expires_at(basio_timer_t *tmr, uint64_t abs_deadline_ns) {
    if (!tmr) return 0;
    size_t cancelled = basio_timer_cancel(tmr);
    tmr->deadline_ns = abs_deadline_ns;
    return cancelled;
}

BASIO_API size_t basio_timer_expires_after(basio_timer_t *tmr, uint64_t delay_ns) {
    return basio_timer_expires_at(tmr, basio_now_ns() + delay_ns);
}

BASIO_API bool basio_timer_async_wait(basio_timer_t *tmr, basio_wait_cb cb, void *user_data) {
    if (!tmr || !tmr->ctx || !cb) return false;
    basio_ctx_t *ctx = tmr->ctx;

    pthread_mutex_lock(&ctx->mtx);
    if (tmr->active_token != 0) {
        (void)ba_cancel_timer_token_locked(ctx, tmr->active_token);
        tmr->active_token = 0;
    }

    if (ctx->timer_count == ctx->timer_cap) {
        size_t ncap = (ctx->timer_cap == 0) ? 16u : (ctx->timer_cap * 2u);
        ba_timer_node_t *nh = (ba_timer_node_t *)ba_alloc(ctx->alloc, ncap * sizeof(ba_timer_node_t));
        if (!nh) {
            pthread_mutex_unlock(&ctx->mtx);
            return false;
        }
        if (ctx->timer_count > 0) {
            memcpy(nh, ctx->timer_heap, ctx->timer_count * sizeof(ba_timer_node_t));
        }
        if (ctx->timer_heap) {
            ba_free(ctx->alloc, ctx->timer_heap, ctx->timer_cap * sizeof(ba_timer_node_t));
        }
        ctx->timer_heap = nh;
        ctx->timer_cap  = ncap;
    }

    uint64_t tok = ++ctx->next_timer_token;
    if (tok == 0) tok = ++ctx->next_timer_token;
    tmr->active_token = tok;

    size_t idx = ctx->timer_count++;
    ctx->timer_heap[idx].deadline_ns = tmr->deadline_ns;
    ctx->timer_heap[idx].token       = tok;
    ctx->timer_heap[idx].owner       = tmr;
    ctx->timer_heap[idx].cb          = cb;
    ctx->timer_heap[idx].ud          = user_data;
    ba_heap_sift_up(ctx->timer_heap, idx);

    /* If new timer became the earliest root deadline, wake reactor to shorten timeout */
    if (ctx->timer_heap[0].token == tok) {
        ba_wake_reactor_locked(ctx);
    }
    pthread_mutex_unlock(&ctx->mtx);
    return true;
}

/* Move all expired timers (`deadline_ns <= now_ns`) from min-heap to ready task queue */
static void ba_collect_expired_timers_locked(basio_ctx_t *ctx, uint64_t now_ns) {
    while (ctx->timer_count > 0 && ctx->timer_heap[0].deadline_ns <= now_ns) {
        ba_timer_node_t top = ctx->timer_heap[0];
        if (top.owner && top.owner->active_token == top.token) {
            top.owner->active_token = 0;
        }
        ba_heap_remove_at_locked(ctx, 0);

        ba_task_t *t = ba_alloc_task_locked(ctx);
        if (t) {
            t->kind       = BA_TASK_WAIT;
            t->fn.wait_cb = top.cb;
            t->err        = 0;
            t->ud         = top.ud;
            ba_enqueue_task_locked(ctx, t, false);
        }
    }
}

/* -------------------------------------------------------------------------
 * Core Reactor Poll Step (`epoll_wait` / `poll`) & Event Loop Drivers
 * ------------------------------------------------------------------------- */
static void ba_dispatch_fd_ready_locked(basio_ctx_t *ctx, int fd, bool can_read, bool can_write) {
    if (fd == ctx->wake_pipe[0]) {
        ba_drain_wake_pipe_locked(ctx);
        return;
    }
    if (fd < 0 || (size_t)fd >= ctx->fd_cap) return;

    ba_fd_slot_t *slot = &ctx->fd_slots[fd];
    bool changed = false;

    if (can_read && slot->has_read) {
        basio_wait_cb cb = slot->read_cb;
        void         *ud = slot->read_ud;
        slot->has_read   = false;
        slot->read_cb    = NULL;
        slot->read_ud    = NULL;
        ctx->active_fd_waits--;
        changed = true;

        ba_task_t *t = ba_alloc_task_locked(ctx);
        if (t) {
            t->kind       = BA_TASK_WAIT;
            t->fn.wait_cb = cb;
            t->err        = 0;
            t->ud         = ud;
            ba_enqueue_task_locked(ctx, t, false);
        }
    }

    if (can_write && slot->has_write) {
        basio_wait_cb cb = slot->write_cb;
        void         *ud = slot->write_ud;
        slot->has_write  = false;
        slot->write_cb   = NULL;
        slot->write_ud   = NULL;
        ctx->active_fd_waits--;
        changed = true;

        ba_task_t *t = ba_alloc_task_locked(ctx);
        if (t) {
            t->kind       = BA_TASK_WAIT;
            t->fn.wait_cb = cb;
            t->err        = 0;
            t->ud         = ud;
            ba_enqueue_task_locked(ctx, t, false);
        }
    }

    if (changed) {
        (void)ba_sync_fd_backend_locked(ctx, fd, slot);
    }
}

/* Wait once on OS reactor (`max_wait_ns == UINT64_MAX` => indefinite until timer/event, `0` => non-blocking) */
static void ba_reactor_poll_once(basio_ctx_t *ctx, uint64_t max_wait_ns) {
    pthread_mutex_lock(&ctx->mtx);
    uint64_t now = basio_now_ns();
    ba_collect_expired_timers_locked(ctx, now);

    int timeout_ms = 0;
    if (ctx->task_count > 0 || ctx->stopped) {
        timeout_ms = 0;
    } else {
        uint64_t wait_ns = max_wait_ns;
        if (ctx->timer_count > 0) {
            uint64_t next_dl = ctx->timer_heap[0].deadline_ns;
            uint64_t rem = (next_dl > now) ? (next_dl - now) : 0;
            if (rem < wait_ns) wait_ns = rem;
        }
        if (wait_ns == UINT64_MAX) {
            timeout_ms = -1;
        } else if (wait_ns == 0) {
            timeout_ms = 0;
        } else {
            /* Round up sub-millisecond waits to 1ms so we don't busy-spin before deadline */
            uint64_t ms = (wait_ns + BASIO_NS_PER_MS - 1ULL) / BASIO_NS_PER_MS;
            timeout_ms = (ms > (uint64_t)INT_MAX) ? INT_MAX : (int)ms;
        }
    }

#if defined(BASIO_USE_EPOLL)
    int epfd = ctx->epoll_fd;
    pthread_mutex_unlock(&ctx->mtx);

    struct epoll_event events[64];
    int n = epoll_wait(epfd, events, 64, timeout_ms);

    pthread_mutex_lock(&ctx->mtx);
    if (n > 0) {
        for (int i = 0; i < n; ++i) {
            uint32_t ev = events[i].events;
            bool r = (ev & (EPOLLIN | EPOLLRDHUP | EPOLLERR | EPOLLHUP)) != 0;
            bool w = (ev & (EPOLLOUT | EPOLLERR | EPOLLHUP)) != 0;
            ba_dispatch_fd_ready_locked(ctx, events[i].data.fd, r, w);
        }
    }
    ba_collect_expired_timers_locked(ctx, basio_now_ns());
    pthread_mutex_unlock(&ctx->mtx);
#else
    /* Portable POSIX `poll()` backend */
    size_t needed = 1u + ctx->active_fd_waits;
    if (needed > ctx->poll_cap) {
        size_t ncap = (ctx->poll_cap == 0) ? 32u : ctx->poll_cap;
        while (ncap < needed) ncap *= 2u;
        struct pollfd *np = (struct pollfd *)ba_alloc(ctx->alloc, ncap * sizeof(struct pollfd));
        if (np) {
            if (ctx->poll_fds) {
                ba_free(ctx->alloc, ctx->poll_fds, ctx->poll_cap * sizeof(struct pollfd));
            }
            ctx->poll_fds = np;
            ctx->poll_cap = ncap;
        }
    }

    size_t nfds = 0;
    if (ctx->poll_fds && ctx->poll_cap > 0) {
        ctx->poll_fds[0].fd      = ctx->wake_pipe[0];
        ctx->poll_fds[0].events  = POLLIN;
        ctx->poll_fds[0].revents = 0;
        nfds = 1u;

        for (size_t fd = 0; fd < ctx->fd_cap && nfds < ctx->poll_cap; ++fd) {
            const ba_fd_slot_t *sl = &ctx->fd_slots[fd];
            if (!sl->has_read && !sl->has_write) continue;
            short ev = 0;
            if (sl->has_read)  ev |= POLLIN;
            if (sl->has_write) ev |= POLLOUT;
            ctx->poll_fds[nfds].fd      = (int)fd;
            ctx->poll_fds[nfds].events  = ev;
            ctx->poll_fds[nfds].revents = 0;
            nfds++;
        }
    }

    /* Snapshot poll array onto stack/temp buffer before unlocking so re-entrant changes are safe */
    struct pollfd stack_pfds[64];
    struct pollfd *pbuf = stack_pfds;
    size_t pbuf_heap_bytes = 0;
    if (nfds > 64u) {
        pbuf_heap_bytes = nfds * sizeof(struct pollfd);
        pbuf = (struct pollfd *)ba_alloc(ctx->alloc, pbuf_heap_bytes);
        if (!pbuf) {
            pbuf = stack_pfds;
            nfds = 64u;
            pbuf_heap_bytes = 0;
        }
    }
    if (nfds > 0 && ctx->poll_fds) {
        memcpy(pbuf, ctx->poll_fds, nfds * sizeof(struct pollfd));
    }
    pthread_mutex_unlock(&ctx->mtx);

    int n = (nfds > 0) ? poll(pbuf, (nfds_t)nfds, timeout_ms) : 0;

    pthread_mutex_lock(&ctx->mtx);
    if (n > 0) {
        for (size_t i = 0; i < nfds; ++i) {
            short rev = pbuf[i].revents;
            if (rev == 0) continue;
            bool r = (rev & (POLLIN | POLLERR | POLLHUP | POLLNVAL)) != 0;
            bool w = (rev & (POLLOUT | POLLERR | POLLHUP | POLLNVAL)) != 0;
            ba_dispatch_fd_ready_locked(ctx, pbuf[i].fd, r, w);
        }
    }
    if (pbuf_heap_bytes > 0) {
        ba_free(ctx->alloc, pbuf, pbuf_heap_bytes);
    }
    ba_collect_expired_timers_locked(ctx, basio_now_ns());
    pthread_mutex_unlock(&ctx->mtx);
#endif
}

static void ba_execute_task(basio_ctx_t *ctx, ba_task_t *t) {
    ba_task_t copy = *t;
    pthread_mutex_lock(&ctx->mtx);
    t->next = ctx->free_tasks;
    ctx->free_tasks = t;
    pthread_mutex_unlock(&ctx->mtx);

    switch (copy.kind) {
        case BA_TASK_POST:
            if (copy.fn.post_fn) copy.fn.post_fn(copy.ud);
            break;
        case BA_TASK_WAIT:
            if (copy.fn.wait_cb) copy.fn.wait_cb(copy.err, copy.ud);
            break;
        case BA_TASK_IO:
            if (copy.fn.io_cb) copy.fn.io_cb(copy.err, copy.bytes, copy.ud);
            break;
        case BA_TASK_SIG:
            if (copy.fn.sig_cb) copy.fn.sig_cb(copy.err, copy.signum, copy.ud);
            break;
    }
}

static size_t ba_drive_loop(basio_ctx_t *ctx, size_t max_handlers, bool nonblocking, uint64_t stop_deadline_ns) {
    if (!ctx) return 0;
    size_t executed = 0;

    for (;;) {
        pthread_mutex_lock(&ctx->mtx);
        if (ctx->stopped) {
            pthread_mutex_unlock(&ctx->mtx);
            break;
        }
        ba_collect_expired_timers_locked(ctx, basio_now_ns());
        ba_task_t *t = ba_dequeue_task_locked(ctx);
        if (t) {
            pthread_mutex_unlock(&ctx->mtx);
            ba_execute_task(ctx, t);
            executed++;
            if (executed >= max_handlers) break;
            continue;
        }
        if (!ba_has_outstanding_work_locked(ctx)) {
            ctx->stopped = true;
            pthread_mutex_unlock(&ctx->mtx);
            break;
        }
        pthread_mutex_unlock(&ctx->mtx);

        uint64_t wait_ns = UINT64_MAX;
        if (nonblocking) {
            wait_ns = 0;
        } else if (stop_deadline_ns != UINT64_MAX) {
            uint64_t now = basio_now_ns();
            if (now >= stop_deadline_ns) break;
            wait_ns = stop_deadline_ns - now;
        }

        ba_reactor_poll_once(ctx, wait_ns);

        /* In non-blocking `poll` / `poll_one` mode, if still no ready tasks after 0-ms OS poll, exit */
        if (nonblocking) {
            pthread_mutex_lock(&ctx->mtx);
            bool empty = (ctx->task_count == 0);
            pthread_mutex_unlock(&ctx->mtx);
            if (empty) break;
        } else if (stop_deadline_ns != UINT64_MAX && basio_now_ns() >= stop_deadline_ns) {
            pthread_mutex_lock(&ctx->mtx);
            bool empty = (ctx->task_count == 0);
            pthread_mutex_unlock(&ctx->mtx);
            if (empty) break;
        }
    }
    return executed;
}

BASIO_API size_t basio_ctx_run(basio_ctx_t *ctx) {
    return ba_drive_loop(ctx, SIZE_MAX, false, UINT64_MAX);
}

BASIO_API size_t basio_ctx_run_one(basio_ctx_t *ctx) {
    return ba_drive_loop(ctx, 1u, false, UINT64_MAX);
}

BASIO_API size_t basio_ctx_poll(basio_ctx_t *ctx) {
    return ba_drive_loop(ctx, SIZE_MAX, true, UINT64_MAX);
}

BASIO_API size_t basio_ctx_poll_one(basio_ctx_t *ctx) {
    return ba_drive_loop(ctx, 1u, true, UINT64_MAX);
}

BASIO_API size_t basio_ctx_run_for(basio_ctx_t *ctx, uint64_t duration_ns) {
    return ba_drive_loop(ctx, SIZE_MAX, false, basio_now_ns() + duration_ns);
}

/* -------------------------------------------------------------------------
 * Signal FD Handling (`basio_signal_set_t`)
 * ------------------------------------------------------------------------- */
struct basio_signal_set_impl {
    basio_ctx_t    *ctx;
    sigset_t        mask;
    int             sfd;
    bool            waiting;
    basio_signal_cb cb;
    void           *ud;
#if !defined(BASIO_USE_SIGNALFD)
    int             pipe_fds[2];
#endif
};

#if !defined(BASIO_USE_SIGNALFD)
static int g_sig_pipe_wr = -1;
static void ba_posix_sig_handler(int signo) {
    int saved = errno;
    if (g_sig_pipe_wr >= 0) {
        uint8_t b = (uint8_t)signo;
        ssize_t r = write(g_sig_pipe_wr, &b, 1u);
        (void)r;
    }
    errno = saved;
}
#endif

static void ba_sigset_on_fd_ready(int err, void *user_data) {
    basio_signal_set_impl_t *im = (basio_signal_set_impl_t *)user_data;
    if (!im || !im->waiting) return;

    if (err != 0) {
        basio_signal_cb cb = im->cb;
        void           *ud = im->ud;
        im->waiting = false;
        im->cb      = NULL;
        im->ud      = NULL;
        if (cb) cb(err, 0, ud);
        return;
    }

#if defined(BASIO_USE_SIGNALFD)
    struct signalfd_siginfo fdsi;
    ssize_t n = read(im->sfd, &fdsi, sizeof(fdsi));
    if (n == (ssize_t)sizeof(fdsi)) {
        basio_signal_cb cb = im->cb;
        void           *ud = im->ud;
        im->waiting = false;
        im->cb      = NULL;
        im->ud      = NULL;
        if (cb) cb(0, (int)fdsi.ssi_signo, ud);
    } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        /* Spurious wakeup: re-arm */
        (void)basio_ctx_async_wait_fd(im->ctx, im->sfd, BASIO_WAIT_READ, ba_sigset_on_fd_ready, im);
    } else {
        int e = (n < 0) ? errno : EIO;
        basio_signal_cb cb = im->cb;
        void           *ud = im->ud;
        im->waiting = false;
        im->cb      = NULL;
        im->ud      = NULL;
        if (cb) cb(e, 0, ud);
    }
#else
    uint8_t sig_byte = 0;
    ssize_t n = read(im->pipe_fds[0], &sig_byte, 1u);
    if (n == 1) {
        basio_signal_cb cb = im->cb;
        void           *ud = im->ud;
        im->waiting = false;
        im->cb      = NULL;
        im->ud      = NULL;
        if (cb) cb(0, (int)sig_byte, ud);
    } else {
        (void)basio_ctx_async_wait_fd(im->ctx, im->pipe_fds[0], BASIO_WAIT_READ, ba_sigset_on_fd_ready, im);
    }
#endif
}

BASIO_API bool basio_signal_set_init(basio_signal_set_t *ss, basio_ctx_t *ctx) {
    if (!ss || !ctx) return false;
    basio_alloc_t *a = basio_priv_ctx_alloc(ctx);
    basio_signal_set_impl_t *im = (basio_signal_set_impl_t *)ba_alloc(a, sizeof(basio_signal_set_impl_t));
    if (!im) return false;
    memset(im, 0, sizeof(*im));
    im->ctx = ctx;
    sigemptyset(&im->mask);
    im->sfd = -1;

#if defined(BASIO_USE_SIGNALFD)
    im->sfd = signalfd(-1, &im->mask, SFD_NONBLOCK | SFD_CLOEXEC);
    if (im->sfd < 0) {
        ba_free(a, im, sizeof(basio_signal_set_impl_t));
        return false;
    }
#else
    if (pipe(im->pipe_fds) != 0 ||
        !ba_set_nonblock_cloexec(im->pipe_fds[0]) ||
        !ba_set_nonblock_cloexec(im->pipe_fds[1]))
    {
        ba_free(a, im, sizeof(basio_signal_set_impl_t));
        return false;
    }
    im->sfd       = im->pipe_fds[0];
    g_sig_pipe_wr = im->pipe_fds[1];
#endif

    ss->impl = im;
    return true;
}

BASIO_API void basio_signal_set_destroy(basio_signal_set_t *ss) {
    if (!ss || !ss->impl) return;
    basio_signal_set_impl_t *im = ss->impl;
    (void)basio_signal_set_cancel(ss);
#if defined(BASIO_USE_SIGNALFD)
    if (im->sfd >= 0) close(im->sfd);
#else
    if (im->pipe_fds[0] >= 0) close(im->pipe_fds[0]);
    if (im->pipe_fds[1] >= 0) close(im->pipe_fds[1]);
#endif
    ba_free(basio_priv_ctx_alloc(im->ctx), im, sizeof(basio_signal_set_impl_t));
    ss->impl = NULL;
}

BASIO_API bool basio_signal_set_add(basio_signal_set_t *ss, int signum) {
    if (!ss || !ss->impl || signum <= 0) return false;
    basio_signal_set_impl_t *im = ss->impl;
    if (sigaddset(&im->mask, signum) != 0) return false;

#if defined(BASIO_USE_SIGNALFD)
    sigset_t one;
    sigemptyset(&one);
    sigaddset(&one, signum);
    (void)pthread_sigmask(SIG_BLOCK, &one, NULL);
    return signalfd(im->sfd, &im->mask, SFD_NONBLOCK | SFD_CLOEXEC) >= 0;
#else
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = ba_posix_sig_handler;
    sa.sa_flags   = SA_RESTART;
    return sigaction(signum, &sa, NULL) == 0;
#endif
}

BASIO_API bool basio_signal_set_remove(basio_signal_set_t *ss, int signum) {
    if (!ss || !ss->impl || signum <= 0) return false;
    basio_signal_set_impl_t *im = ss->impl;
    if (sigdelset(&im->mask, signum) != 0) return false;
#if defined(BASIO_USE_SIGNALFD)
    return signalfd(im->sfd, &im->mask, SFD_NONBLOCK | SFD_CLOEXEC) >= 0;
#else
    return true;
#endif
}

BASIO_API bool basio_signal_set_clear(basio_signal_set_t *ss) {
    if (!ss || !ss->impl) return false;
    basio_signal_set_impl_t *im = ss->impl;
    sigemptyset(&im->mask);
#if defined(BASIO_USE_SIGNALFD)
    return signalfd(im->sfd, &im->mask, SFD_NONBLOCK | SFD_CLOEXEC) >= 0;
#else
    return true;
#endif
}

BASIO_API size_t basio_signal_set_cancel(basio_signal_set_t *ss) {
    if (!ss || !ss->impl || !ss->impl->waiting) return 0;
    basio_signal_set_impl_t *im = ss->impl;
    size_t c = basio_ctx_cancel_fd(im->ctx, im->sfd);
    if (c == 0 && im->waiting && im->cb) {
        basio_signal_cb cb = im->cb;
        void           *ud = im->ud;
        im->waiting = false;
        im->cb      = NULL;
        im->ud      = NULL;
        (void)ba_ctx_post_sig_cb(im->ctx, cb, ECANCELED, 0, ud);
        return 1u;
    }
    return c;
}

BASIO_API bool basio_signal_set_async_wait(basio_signal_set_t *ss, basio_signal_cb cb, void *user_data) {
    if (!ss || !ss->impl || !cb) return false;
    basio_signal_set_impl_t *im = ss->impl;
    if (im->waiting) {
        (void)basio_signal_set_cancel(ss);
    }

#if defined(BASIO_USE_SIGNALFD)
    /* Fast check if a queued signal is already readable in signalfd */
    struct signalfd_siginfo fdsi;
    ssize_t n = read(im->sfd, &fdsi, sizeof(fdsi));
    if (n == (ssize_t)sizeof(fdsi)) {
        return ba_ctx_post_sig_cb(im->ctx, cb, 0, (int)fdsi.ssi_signo, user_data);
    }
#endif

    im->waiting = true;
    im->cb      = cb;
    im->ud      = user_data;
    if (!basio_ctx_async_wait_fd(im->ctx, im->sfd, BASIO_WAIT_READ, ba_sigset_on_fd_ready, im)) {
        im->waiting = false;
        im->cb      = NULL;
        im->ud      = NULL;
        return false;
    }
    return true;
}
/* --- End basio_reactor.c --- */

/* --- Begin basio_net.c --- */
/*
 * basio_net.c - Endpoints & non-blocking TCP, UDP, and Unix-domain sockets
 */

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
/* --- End basio_net.c --- */

/* --- Begin basio_concurrency.c --- */
/*
 * basio_concurrency.c - Fixed work-stealing thread_pool & bounded sync/async channel
 */


/* =========================================================================
 * 1. Fixed Work-Stealing `thread_pool` (`basio_thread_pool_t`)
 * ========================================================================= */
typedef struct {
    basio_post_fn fn;
    void         *arg;
} ba_pool_job_t;

typedef struct {
    pthread_t            tid;
    bool                 started;
    size_t               index;
    basio_thread_pool_t *pool;

    /* Leaf lock protecting double-ended work-stealing ring buffer */
    pthread_mutex_t      dq_mtx;
    ba_pool_job_t       *ring;
    size_t               cap;
    size_t               head;
    size_t               count;
} ba_worker_t;

struct basio_thread_pool {
    basio_alloc_t   *alloc;
    ba_worker_t     *workers;
    size_t           num_threads;

    /* Top-level lock (`sleep_mtx -> dq_mtx`, never reversed) */
    pthread_mutex_t  sleep_mtx;
    pthread_cond_t   work_cv;
    pthread_cond_t   idle_cv;
    size_t           in_flight;
    size_t           rr_cursor;
    bool             stopping;
    bool             threads_joined;
};

static bool ba_dq_push_back(basio_alloc_t *a, ba_worker_t *w, basio_post_fn fn, void *arg) {
    pthread_mutex_lock(&w->dq_mtx);
    if (w->count == w->cap) {
        size_t ncap = (w->cap == 0) ? 32u : (w->cap * 2u);
        ba_pool_job_t *nr = (ba_pool_job_t *)ba_alloc(a, ncap * sizeof(ba_pool_job_t));
        if (!nr) {
            pthread_mutex_unlock(&w->dq_mtx);
            return false;
        }
        for (size_t i = 0; i < w->count; ++i) {
            nr[i] = w->ring[(w->head + i) % w->cap];
        }
        if (w->ring) {
            ba_free(a, w->ring, w->cap * sizeof(ba_pool_job_t));
        }
        w->ring = nr;
        w->cap  = ncap;
        w->head = 0;
    }
    size_t tail = (w->head + w->count) % w->cap;
    w->ring[tail].fn  = fn;
    w->ring[tail].arg = arg;
    w->count++;
    pthread_mutex_unlock(&w->dq_mtx);
    return true;
}

/* Local worker pops LIFO from tail for cache locality */
static bool ba_dq_pop_local_lifo(ba_worker_t *w, ba_pool_job_t *out_job) {
    pthread_mutex_lock(&w->dq_mtx);
    if (w->count == 0) {
        pthread_mutex_unlock(&w->dq_mtx);
        return false;
    }
    w->count--;
    size_t tail = (w->head + w->count) % w->cap;
    *out_job = w->ring[tail];
    pthread_mutex_unlock(&w->dq_mtx);
    return true;
}

/* Peer worker steals FIFO from head for coarse-grained parallelism */
static bool ba_dq_steal_fifo(ba_worker_t *victim, ba_pool_job_t *out_job) {
    pthread_mutex_lock(&victim->dq_mtx);
    if (victim->count == 0) {
        pthread_mutex_unlock(&victim->dq_mtx);
        return false;
    }
    *out_job = victim->ring[victim->head];
    victim->head = (victim->head + 1u) % victim->cap;
    victim->count--;
    pthread_mutex_unlock(&victim->dq_mtx);
    return true;
}

static bool ba_any_deque_nonempty_locked(basio_thread_pool_t *pool) {
    for (size_t i = 0; i < pool->num_threads; ++i) {
        pthread_mutex_lock(&pool->workers[i].dq_mtx);
        size_t c = pool->workers[i].count;
        pthread_mutex_unlock(&pool->workers[i].dq_mtx);
        if (c > 0) return true;
    }
    return false;
}

static void *ba_pool_worker_main(void *arg) {
    ba_worker_t *me = (ba_worker_t *)arg;
    basio_thread_pool_t *pool = me->pool;
    const size_t n = pool->num_threads;

    for (;;) {
        ba_pool_job_t job;
        bool got = ba_dq_pop_local_lifo(me, &job);
        if (!got) {
            for (size_t step = 1u; step < n; ++step) {
                size_t peer = (me->index + step) % n;
                if (ba_dq_steal_fifo(&pool->workers[peer], &job)) {
                    got = true;
                    break;
                }
            }
        }

        if (got) {
            if (job.fn) {
                job.fn(job.arg);
            }
            pthread_mutex_lock(&pool->sleep_mtx);
            if (pool->in_flight > 0) {
                pool->in_flight--;
                if (pool->in_flight == 0) {
                    pthread_cond_broadcast(&pool->idle_cv);
                }
            }
            pthread_mutex_unlock(&pool->sleep_mtx);
            continue;
        }

        pthread_mutex_lock(&pool->sleep_mtx);
        if (pool->stopping) {
            pthread_mutex_unlock(&pool->sleep_mtx);
            break;
        }
        if (ba_any_deque_nonempty_locked(pool)) {
            pthread_mutex_unlock(&pool->sleep_mtx);
            continue;
        }
        pthread_cond_wait(&pool->work_cv, &pool->sleep_mtx);
        pthread_mutex_unlock(&pool->sleep_mtx);
    }
    return NULL;
}

BASIO_API basio_thread_pool_t *basio_pool_create(size_t num_threads, basio_alloc_t *alloc) {
    if (num_threads == 0) num_threads = 4u;
    basio_alloc_t *a = ba_resolve_alloc(alloc);

    basio_thread_pool_t *pool = (basio_thread_pool_t *)ba_alloc(a, sizeof(basio_thread_pool_t));
    if (!pool) return NULL;
    memset(pool, 0, sizeof(*pool));
    pool->alloc       = a;
    pool->num_threads = num_threads;

    if (pthread_mutex_init(&pool->sleep_mtx, NULL) != 0) {
        ba_free(a, pool, sizeof(basio_thread_pool_t));
        return NULL;
    }
    if (pthread_cond_init(&pool->work_cv, NULL) != 0) {
        pthread_mutex_destroy(&pool->sleep_mtx);
        ba_free(a, pool, sizeof(basio_thread_pool_t));
        return NULL;
    }
    if (pthread_cond_init(&pool->idle_cv, NULL) != 0) {
        pthread_cond_destroy(&pool->work_cv);
        pthread_mutex_destroy(&pool->sleep_mtx);
        ba_free(a, pool, sizeof(basio_thread_pool_t));
        return NULL;
    }

    pool->workers = (ba_worker_t *)ba_alloc(a, num_threads * sizeof(ba_worker_t));
    if (!pool->workers) {
        pthread_cond_destroy(&pool->idle_cv);
        pthread_cond_destroy(&pool->work_cv);
        pthread_mutex_destroy(&pool->sleep_mtx);
        ba_free(a, pool, sizeof(basio_thread_pool_t));
        return NULL;
    }
    memset(pool->workers, 0, num_threads * sizeof(ba_worker_t));

    for (size_t i = 0; i < num_threads; ++i) {
        pool->workers[i].index = i;
        pool->workers[i].pool  = pool;
        if (pthread_mutex_init(&pool->workers[i].dq_mtx, NULL) != 0) {
            for (size_t k = 0; k < i; ++k) pthread_mutex_destroy(&pool->workers[k].dq_mtx);
            ba_free(a, pool->workers, num_threads * sizeof(ba_worker_t));
            pthread_cond_destroy(&pool->idle_cv);
            pthread_cond_destroy(&pool->work_cv);
            pthread_mutex_destroy(&pool->sleep_mtx);
            ba_free(a, pool, sizeof(basio_thread_pool_t));
            return NULL;
        }
    }

    for (size_t i = 0; i < num_threads; ++i) {
        if (pthread_create(&pool->workers[i].tid, NULL, ba_pool_worker_main, &pool->workers[i]) != 0) {
            basio_pool_stop(pool);
            for (size_t k = 0; k < num_threads; ++k) {
                pthread_mutex_destroy(&pool->workers[k].dq_mtx);
            }
            ba_free(a, pool->workers, num_threads * sizeof(ba_worker_t));
            pthread_cond_destroy(&pool->idle_cv);
            pthread_cond_destroy(&pool->work_cv);
            pthread_mutex_destroy(&pool->sleep_mtx);
            ba_free(a, pool, sizeof(basio_thread_pool_t));
            return NULL;
        }
        pool->workers[i].started = true;
    }

    return pool;
}

BASIO_API size_t basio_pool_num_threads(const basio_thread_pool_t *pool) {
    return pool ? pool->num_threads : 0;
}

BASIO_API bool basio_pool_post(basio_thread_pool_t *pool, basio_post_fn fn, void *arg) {
    if (!pool || !fn) return false;

    pthread_t self = pthread_self();
    size_t target = SIZE_MAX;
    for (size_t i = 0; i < pool->num_threads; ++i) {
        if (pool->workers[i].started && pthread_equal(self, pool->workers[i].tid)) {
            target = i;
            break;
        }
    }

    pthread_mutex_lock(&pool->sleep_mtx);
    if (pool->stopping) {
        pthread_mutex_unlock(&pool->sleep_mtx);
        return false;
    }
    pool->in_flight++;
    if (target == SIZE_MAX) {
        target = pool->rr_cursor % pool->num_threads;
        pool->rr_cursor++;
    }
    pthread_mutex_unlock(&pool->sleep_mtx);

    if (!ba_dq_push_back(pool->alloc, &pool->workers[target], fn, arg)) {
        pthread_mutex_lock(&pool->sleep_mtx);
        pool->in_flight--;
        if (pool->in_flight == 0) pthread_cond_broadcast(&pool->idle_cv);
        pthread_mutex_unlock(&pool->sleep_mtx);
        return false;
    }

    pthread_mutex_lock(&pool->sleep_mtx);
    pthread_cond_signal(&pool->work_cv);
    pthread_mutex_unlock(&pool->sleep_mtx);
    return true;
}

BASIO_API void basio_pool_wait(basio_thread_pool_t *pool) {
    if (!pool) return;
    pthread_mutex_lock(&pool->sleep_mtx);
    while (!pool->stopping && pool->in_flight > 0) {
        pthread_cond_wait(&pool->idle_cv, &pool->sleep_mtx);
    }
    pthread_mutex_unlock(&pool->sleep_mtx);
}

BASIO_API void basio_pool_stop(basio_thread_pool_t *pool) {
    if (!pool) return;
    pthread_mutex_lock(&pool->sleep_mtx);
    if (pool->threads_joined) {
        pthread_mutex_unlock(&pool->sleep_mtx);
        return;
    }
    pool->stopping = true;

    /* Discard any unstarted queued tasks so workers exit immediately */
    for (size_t i = 0; i < pool->num_threads; ++i) {
        pthread_mutex_lock(&pool->workers[i].dq_mtx);
        size_t dropped = pool->workers[i].count;
        pool->workers[i].count = 0;
        pool->workers[i].head  = 0;
        pthread_mutex_unlock(&pool->workers[i].dq_mtx);
        if (pool->in_flight >= dropped) pool->in_flight -= dropped;
        else                            pool->in_flight = 0;
    }

    pool->threads_joined = true;
    pthread_cond_broadcast(&pool->work_cv);
    pthread_cond_broadcast(&pool->idle_cv);
    pthread_mutex_unlock(&pool->sleep_mtx);

    for (size_t i = 0; i < pool->num_threads; ++i) {
        if (pool->workers[i].started) {
            (void)pthread_join(pool->workers[i].tid, NULL);
            pool->workers[i].started = false;
        }
    }
}

BASIO_API void basio_pool_destroy(basio_thread_pool_t *pool) {
    if (!pool) return;
    basio_alloc_t *a = pool->alloc;
    basio_pool_wait(pool);
    basio_pool_stop(pool);

    for (size_t i = 0; i < pool->num_threads; ++i) {
        if (pool->workers[i].ring) {
            ba_free(a, pool->workers[i].ring, pool->workers[i].cap * sizeof(ba_pool_job_t));
        }
        pthread_mutex_destroy(&pool->workers[i].dq_mtx);
    }
    ba_free(a, pool->workers, pool->num_threads * sizeof(ba_worker_t));
    pthread_cond_destroy(&pool->idle_cv);
    pthread_cond_destroy(&pool->work_cv);
    pthread_mutex_destroy(&pool->sleep_mtx);
    ba_free(a, pool, sizeof(basio_thread_pool_t));
}

/* =========================================================================
 * 2. Bounded MPMC Sync + Reactor Async `channel` (`basio_channel_t`)
 * ========================================================================= */
typedef struct ba_chan_waiter {
    struct ba_chan_waiter *next;
    basio_ctx_t           *ctx;
    basio_wait_cb          cb;
    void                  *ud;
    void                  *dst_buf; /* Used for async_recv; for async_send, payload follows struct */
} ba_chan_waiter_t;

struct basio_channel {
    basio_alloc_t    *alloc;
    pthread_mutex_t   mtx;
    pthread_cond_t    not_full_cv;
    pthread_cond_t    not_empty_cv;
    uint8_t          *ring;
    size_t            elem_size;
    size_t            capacity;
    size_t            head;
    size_t            count;
    bool              closed;

    ba_chan_waiter_t *tx_head;
    ba_chan_waiter_t *tx_tail;
    ba_chan_waiter_t *rx_head;
    ba_chan_waiter_t *rx_tail;
};

static struct timespec ba_realtime_deadline(uint64_t timeout_ns) {
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) {
        ts.tv_sec = 0;
        ts.tv_nsec = 0;
    }
    uint64_t total_ns = (uint64_t)ts.tv_nsec + (timeout_ns % BASIO_NS_PER_SEC);
    ts.tv_sec += (time_t)(timeout_ns / BASIO_NS_PER_SEC) + (time_t)(total_ns / BASIO_NS_PER_SEC);
    ts.tv_nsec = (long)(total_ns % BASIO_NS_PER_SEC);
    return ts;
}

static void ba_complete_chan_waiter(basio_alloc_t *a, size_t alloc_bytes, ba_chan_waiter_t *w, int err) {
    basio_ctx_t  *ctx = w->ctx;
    basio_wait_cb cb  = w->cb;
    void         *ud  = w->ud;
    ba_free(a, w, alloc_bytes);
    /* Post completion BEFORE releasing work guard so `ctx` never sees 0 outstanding work prematurely */
    (void)basio_priv_ctx_post_wait_cb(ctx, cb, err, ud);
    basio_ctx_work_release(ctx);
}

BASIO_API basio_channel_t *basio_channel_create(size_t elem_size, size_t capacity, basio_alloc_t *alloc) {
    if (elem_size == 0 || capacity == 0) return NULL;
    basio_alloc_t *a = ba_resolve_alloc(alloc);

    basio_channel_t *ch = (basio_channel_t *)ba_alloc(a, sizeof(basio_channel_t));
    if (!ch) return NULL;
    memset(ch, 0, sizeof(*ch));
    ch->alloc     = a;
    ch->elem_size = elem_size;
    ch->capacity  = capacity;

    ch->ring = (uint8_t *)ba_alloc(a, elem_size * capacity);
    if (!ch->ring) {
        ba_free(a, ch, sizeof(basio_channel_t));
        return NULL;
    }

    if (pthread_mutex_init(&ch->mtx, NULL) != 0) {
        ba_free(a, ch->ring, elem_size * capacity);
        ba_free(a, ch, sizeof(basio_channel_t));
        return NULL;
    }
    if (pthread_cond_init(&ch->not_full_cv, NULL) != 0) {
        pthread_mutex_destroy(&ch->mtx);
        ba_free(a, ch->ring, elem_size * capacity);
        ba_free(a, ch, sizeof(basio_channel_t));
        return NULL;
    }
    if (pthread_cond_init(&ch->not_empty_cv, NULL) != 0) {
        pthread_cond_destroy(&ch->not_full_cv);
        pthread_mutex_destroy(&ch->mtx);
        ba_free(a, ch->ring, elem_size * capacity);
        ba_free(a, ch, sizeof(basio_channel_t));
        return NULL;
    }
    return ch;
}

BASIO_API void basio_channel_close(basio_channel_t *ch) {
    if (!ch) return;
    pthread_mutex_lock(&ch->mtx);
    ch->closed = true;
    ba_chan_waiter_t *tx_list = ch->tx_head;
    ba_chan_waiter_t *rx_list = ch->rx_head;
    ch->tx_head = ch->tx_tail = NULL;
    ch->rx_head = ch->rx_tail = NULL;
    pthread_cond_broadcast(&ch->not_full_cv);
    pthread_cond_broadcast(&ch->not_empty_cv);
    pthread_mutex_unlock(&ch->mtx);

    size_t tx_bytes = sizeof(ba_chan_waiter_t) + ch->elem_size;
    while (tx_list) {
        ba_chan_waiter_t *next = tx_list->next;
        ba_complete_chan_waiter(ch->alloc, tx_bytes, tx_list, EPIPE);
        tx_list = next;
    }
    while (rx_list) {
        ba_chan_waiter_t *next = rx_list->next;
        ba_complete_chan_waiter(ch->alloc, sizeof(ba_chan_waiter_t), rx_list, EPIPE);
        rx_list = next;
    }
}

BASIO_API void basio_channel_destroy(basio_channel_t *ch) {
    if (!ch) return;
    basio_alloc_t *a = ch->alloc;
    basio_channel_close(ch);
    pthread_cond_destroy(&ch->not_empty_cv);
    pthread_cond_destroy(&ch->not_full_cv);
    pthread_mutex_destroy(&ch->mtx);
    ba_free(a, ch->ring, ch->elem_size * ch->capacity);
    ba_free(a, ch, sizeof(basio_channel_t));
}

BASIO_API bool basio_channel_is_open(const basio_channel_t *ch) {
    if (!ch) return false;
    pthread_mutex_lock((pthread_mutex_t *)&ch->mtx);
    bool open = !ch->closed;
    pthread_mutex_unlock((pthread_mutex_t *)&ch->mtx);
    return open;
}

BASIO_API size_t basio_channel_size(const basio_channel_t *ch) {
    if (!ch) return 0;
    pthread_mutex_lock((pthread_mutex_t *)&ch->mtx);
    size_t n = ch->count;
    pthread_mutex_unlock((pthread_mutex_t *)&ch->mtx);
    return n;
}

BASIO_API size_t basio_channel_capacity(const basio_channel_t *ch) {
    return ch ? ch->capacity : 0;
}

static int ba_chan_send_impl(basio_channel_t *ch, const void *elem, bool block, bool timed, uint64_t timeout_ns) {
    if (!ch || !elem) return EINVAL;
    struct timespec dl;
    if (block && timed) {
        dl = ba_realtime_deadline(timeout_ns);
    }

    pthread_mutex_lock(&ch->mtx);
    for (;;) {
        if (ch->closed) {
            pthread_mutex_unlock(&ch->mtx);
            return EPIPE;
        }
        /* Direct handoff to a parked async_recv waiter */
        if (ch->rx_head) {
            ba_chan_waiter_t *rw = ch->rx_head;
            ch->rx_head = rw->next;
            if (!ch->rx_head) ch->rx_tail = NULL;
            if (rw->dst_buf) memcpy(rw->dst_buf, elem, ch->elem_size);
            pthread_mutex_unlock(&ch->mtx);
            ba_complete_chan_waiter(ch->alloc, sizeof(ba_chan_waiter_t), rw, 0);
            return 0;
        }
        if (ch->count < ch->capacity) {
            size_t tail = (ch->head + ch->count) % ch->capacity;
            memcpy(ch->ring + tail * ch->elem_size, elem, ch->elem_size);
            ch->count++;
            pthread_cond_signal(&ch->not_empty_cv);
            pthread_mutex_unlock(&ch->mtx);
            return 0;
        }
        if (!block) {
            pthread_mutex_unlock(&ch->mtx);
            return EAGAIN;
        }
        if (timed) {
            int rc = pthread_cond_timedwait(&ch->not_full_cv, &ch->mtx, &dl);
            if (rc == ETIMEDOUT) {
                pthread_mutex_unlock(&ch->mtx);
                return ETIMEDOUT;
            }
        } else {
            pthread_cond_wait(&ch->not_full_cv, &ch->mtx);
        }
    }
}

static int ba_chan_recv_impl(basio_channel_t *ch, void *out_elem, bool block, bool timed, uint64_t timeout_ns) {
    if (!ch || !out_elem) return EINVAL;
    struct timespec dl;
    if (block && timed) {
        dl = ba_realtime_deadline(timeout_ns);
    }

    pthread_mutex_lock(&ch->mtx);
    for (;;) {
        if (ch->count > 0) {
            memcpy(out_elem, ch->ring + ch->head * ch->elem_size, ch->elem_size);
            ch->head = (ch->head + 1u) % ch->capacity;
            ch->count--;

            /* Promote a parked async_send waiter into the newly freed ring slot */
            ba_chan_waiter_t *tw = ch->tx_head;
            if (tw) {
                ch->tx_head = tw->next;
                if (!ch->tx_head) ch->tx_tail = NULL;
                size_t tail = (ch->head + ch->count) % ch->capacity;
                memcpy(ch->ring + tail * ch->elem_size, (const uint8_t *)(tw + 1), ch->elem_size);
                ch->count++;
                pthread_mutex_unlock(&ch->mtx);
                ba_complete_chan_waiter(ch->alloc, sizeof(ba_chan_waiter_t) + ch->elem_size, tw, 0);
                return 0;
            }

            pthread_cond_signal(&ch->not_full_cv);
            pthread_mutex_unlock(&ch->mtx);
            return 0;
        }
        if (ch->closed) {
            pthread_mutex_unlock(&ch->mtx);
            return EPIPE;
        }
        if (!block) {
            pthread_mutex_unlock(&ch->mtx);
            return EAGAIN;
        }
        if (timed) {
            int rc = pthread_cond_timedwait(&ch->not_empty_cv, &ch->mtx, &dl);
            if (rc == ETIMEDOUT) {
                pthread_mutex_unlock(&ch->mtx);
                return ETIMEDOUT;
            }
        } else {
            pthread_cond_wait(&ch->not_empty_cv, &ch->mtx);
        }
    }
}

BASIO_API int basio_channel_try_send(basio_channel_t *ch, const void *elem) {
    return ba_chan_send_impl(ch, elem, false, false, 0);
}

BASIO_API int basio_channel_try_recv(basio_channel_t *ch, void *out_elem) {
    return ba_chan_recv_impl(ch, out_elem, false, false, 0);
}

BASIO_API int basio_channel_send(basio_channel_t *ch, const void *elem) {
    return ba_chan_send_impl(ch, elem, true, false, 0);
}

BASIO_API int basio_channel_recv(basio_channel_t *ch, void *out_elem) {
    return ba_chan_recv_impl(ch, out_elem, true, false, 0);
}

BASIO_API int basio_channel_timed_send(basio_channel_t *ch, const void *elem, uint64_t timeout_ns) {
    return ba_chan_send_impl(ch, elem, true, true, timeout_ns);
}

BASIO_API int basio_channel_timed_recv(basio_channel_t *ch, void *out_elem, uint64_t timeout_ns) {
    return ba_chan_recv_impl(ch, out_elem, true, true, timeout_ns);
}

BASIO_API bool basio_channel_async_send(
    basio_channel_t *ch,
    basio_ctx_t     *ctx,
    const void      *elem,
    basio_wait_cb    cb,
    void            *user_data)
{
    if (!ch || !ctx || !elem || !cb) return false;

    pthread_mutex_lock(&ch->mtx);
    if (ch->closed) {
        pthread_mutex_unlock(&ch->mtx);
        return basio_priv_ctx_post_wait_cb(ctx, cb, EPIPE, user_data);
    }
    if (ch->rx_head) {
        ba_chan_waiter_t *rw = ch->rx_head;
        ch->rx_head = rw->next;
        if (!ch->rx_head) ch->rx_tail = NULL;
        if (rw->dst_buf) memcpy(rw->dst_buf, elem, ch->elem_size);
        pthread_mutex_unlock(&ch->mtx);
        ba_complete_chan_waiter(ch->alloc, sizeof(ba_chan_waiter_t), rw, 0);
        return basio_priv_ctx_post_wait_cb(ctx, cb, 0, user_data);
    }
    if (ch->count < ch->capacity) {
        size_t tail = (ch->head + ch->count) % ch->capacity;
        memcpy(ch->ring + tail * ch->elem_size, elem, ch->elem_size);
        ch->count++;
        pthread_cond_signal(&ch->not_empty_cv);
        pthread_mutex_unlock(&ch->mtx);
        return basio_priv_ctx_post_wait_cb(ctx, cb, 0, user_data);
    }

    /* Channel is full: enqueue async_send waiter with embedded element copy */
    size_t wbytes = sizeof(ba_chan_waiter_t) + ch->elem_size;
    ba_chan_waiter_t *w = (ba_chan_waiter_t *)ba_alloc(ch->alloc, wbytes);
    if (!w) {
        pthread_mutex_unlock(&ch->mtx);
        return false;
    }
    w->next    = NULL;
    w->ctx     = ctx;
    w->cb      = cb;
    w->ud      = user_data;
    w->dst_buf = NULL;
    memcpy((uint8_t *)(w + 1), elem, ch->elem_size);

    basio_ctx_work_acquire(ctx);
    if (ch->tx_tail) ch->tx_tail->next = w;
    else             ch->tx_head       = w;
    ch->tx_tail = w;
    pthread_mutex_unlock(&ch->mtx);
    return true;
}

BASIO_API bool basio_channel_async_recv(
    basio_channel_t *ch,
    basio_ctx_t     *ctx,
    void            *out_elem,
    basio_wait_cb    cb,
    void            *user_data)
{
    if (!ch || !ctx || !out_elem || !cb) return false;

    pthread_mutex_lock(&ch->mtx);
    if (ch->count > 0) {
        memcpy(out_elem, ch->ring + ch->head * ch->elem_size, ch->elem_size);
        ch->head = (ch->head + 1u) % ch->capacity;
        ch->count--;

        ba_chan_waiter_t *tw = ch->tx_head;
        if (tw) {
            ch->tx_head = tw->next;
            if (!ch->tx_head) ch->tx_tail = NULL;
            size_t tail = (ch->head + ch->count) % ch->capacity;
            memcpy(ch->ring + tail * ch->elem_size, (const uint8_t *)(tw + 1), ch->elem_size);
            ch->count++;
            pthread_mutex_unlock(&ch->mtx);
            ba_complete_chan_waiter(ch->alloc, sizeof(ba_chan_waiter_t) + ch->elem_size, tw, 0);
            return basio_priv_ctx_post_wait_cb(ctx, cb, 0, user_data);
        }

        pthread_cond_signal(&ch->not_full_cv);
        pthread_mutex_unlock(&ch->mtx);
        return basio_priv_ctx_post_wait_cb(ctx, cb, 0, user_data);
    }

    if (ch->closed) {
        pthread_mutex_unlock(&ch->mtx);
        return basio_priv_ctx_post_wait_cb(ctx, cb, EPIPE, user_data);
    }

    /* Channel is empty: enqueue async_recv waiter */
    ba_chan_waiter_t *w = (ba_chan_waiter_t *)ba_alloc(ch->alloc, sizeof(ba_chan_waiter_t));
    if (!w) {
        pthread_mutex_unlock(&ch->mtx);
        return false;
    }
    w->next    = NULL;
    w->ctx     = ctx;
    w->cb      = cb;
    w->ud      = user_data;
    w->dst_buf = out_elem;

    basio_ctx_work_acquire(ctx);
    if (ch->rx_tail) ch->rx_tail->next = w;
    else             ch->rx_head       = w;
    ch->rx_tail = w;
    pthread_mutex_unlock(&ch->mtx);
    return true;
}
/* --- End basio_concurrency.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BASIO_IMPLEMENTATION_INCLUDED */
#endif /* BASIO_IMPLEMENTATION */
