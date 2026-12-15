/*
 * bproc_internal.h - Internal POSIX helpers for pure C Boost.Process port
 */

#ifndef BPROC_INTERNAL_H_INCLUDED
#define BPROC_INTERNAL_H_INCLUDED

#ifndef _XOPEN_SOURCE
#  define _XOPEN_SOURCE 700
#endif
#ifndef _DEFAULT_SOURCE
#  define _DEFAULT_SOURCE 1
#endif

#include "bproc.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifndef BPROC_INTERNAL
#  if defined(BPROC_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BPROC_INTERNAL static __attribute__((unused))
#    else
#      define BPROC_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BPROC_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BPROC_INTERNAL
#  endif
#endif

extern char **environ;

static inline void bp_set_err(int *out_err, int code) {
    if (out_err) *out_err = code;
}

static inline bool bp_set_cloexec(int fd, bool enable) {
    int flags = fcntl(fd, F_GETFD);
    if (flags < 0) return false;
    int nflags = enable ? (flags | FD_CLOEXEC) : (flags & ~FD_CLOEXEC);
    return fcntl(fd, F_SETFD, nflags) == 0;
}

static inline bool bp_set_nonblock(int fd, bool enable) {
    int flags = fcntl(fd, F_GETFL);
    if (flags < 0) return false;
    int nflags = enable ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK);
    return fcntl(fd, F_SETFL, nflags) == 0;
}

/* Safe write avoiding fatal SIGPIPE on broken pipe without altering global sigaction */
BPROC_INTERNAL ssize_t bproc_priv_write_nosigpipe(int fd, const void *buf, size_t len);

#endif /* BPROC_INTERNAL_H_INCLUDED */
