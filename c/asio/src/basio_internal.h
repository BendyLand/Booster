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

#include "basio.h"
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
