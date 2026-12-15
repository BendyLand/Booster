/*
 * bproc_pipe.c - OS pipes, SIGPIPE-safe pipe I/O & stdio redirection builders
 *
 * Mirrors Boost.Process:
 *   - boost/process/pipe.hpp
 *   - boost/process/v2/stdio.hpp
 */

#include "bproc_internal.h"

BPROC_INTERNAL ssize_t bproc_priv_write_nosigpipe(int fd, const void *buf, size_t len) {
    sigset_t pipe_set, old_set, pending_before;
    sigemptyset(&pipe_set);
    sigaddset(&pipe_set, SIGPIPE);
    sigemptyset(&pending_before);
    (void)sigpending(&pending_before);
    bool was_pending = sigismember(&pending_before, SIGPIPE) == 1;

    bool blocked_here = false;
    if (sigprocmask(SIG_BLOCK, &pipe_set, &old_set) == 0) {
        blocked_here = (sigismember(&old_set, SIGPIPE) == 0);
    }

    ssize_t rc;
    do {
        rc = write(fd, buf, len);
    } while (rc < 0 && errno == EINTR);
    int saved_err = errno;

    if (blocked_here) {
        if (rc < 0 && saved_err == EPIPE && !was_pending) {
            struct timespec ts = { 0, 0 };
            (void)sigtimedwait(&pipe_set, NULL, &ts);
        }
        (void)sigprocmask(SIG_SETMASK, &old_set, NULL);
    }

    errno = saved_err;
    return rc;
}

BPROC_API void bproc_pipe_init(bproc_pipe_t *p) {
    if (!p) return;
    p->read_fd = -1;
    p->write_fd = -1;
}

BPROC_API bool bproc_pipe_open(bproc_pipe_t *p, int *out_err) {
    if (!p) {
        bp_set_err(out_err, EINVAL);
        return false;
    }
    int fds[2];
    if (pipe(fds) != 0) {
        bp_set_err(out_err, errno);
        return false;
    }
    (void)bp_set_cloexec(fds[0], true);
    (void)bp_set_cloexec(fds[1], true);
    p->read_fd = fds[0];
    p->write_fd = fds[1];
    bp_set_err(out_err, 0);
    return true;
}

BPROC_API void bproc_pipe_close_read(bproc_pipe_t *p) {
    if (p && p->read_fd >= 0) {
        close(p->read_fd);
        p->read_fd = -1;
    }
}

BPROC_API void bproc_pipe_close_write(bproc_pipe_t *p) {
    if (p && p->write_fd >= 0) {
        close(p->write_fd);
        p->write_fd = -1;
    }
}

BPROC_API void bproc_pipe_close(bproc_pipe_t *p) {
    bproc_pipe_close_read(p);
    bproc_pipe_close_write(p);
}

BPROC_API bool bproc_pipe_is_open(const bproc_pipe_t *p) {
    return p && (p->read_fd >= 0 || p->write_fd >= 0);
}

BPROC_API bool bproc_pipe_read(bproc_pipe_t *p, void *buf, size_t count, size_t *out_read, int *out_err) {
    if (out_read) *out_read = 0;
    if (!p || p->read_fd < 0 || (count > 0 && !buf)) {
        bp_set_err(out_err, EINVAL);
        return false;
    }
    ssize_t r;
    do {
        r = read(p->read_fd, buf, count);
    } while (r < 0 && errno == EINTR);
    if (r < 0) {
        bp_set_err(out_err, errno);
        return false;
    }
    if (out_read) *out_read = (size_t)r;
    bp_set_err(out_err, 0);
    return true;
}

BPROC_API char *bproc_pipe_read_all(bproc_pipe_t *p, size_t *out_len, int *out_err) {
    if (out_len) *out_len = 0;
    if (!p || p->read_fd < 0) {
        bp_set_err(out_err, EINVAL);
        return NULL;
    }

    size_t cap = 4096u;
    size_t len = 0;
    char *buf = (char *)malloc(cap);
    if (!buf) {
        bp_set_err(out_err, ENOMEM);
        return NULL;
    }

    for (;;) {
        if (len + 1u >= cap) {
            cap *= 2u;
            char *nb = (char *)realloc(buf, cap);
            if (!nb) {
                free(buf);
                bp_set_err(out_err, ENOMEM);
                return NULL;
            }
            buf = nb;
        }
        size_t got = 0;
        if (!bproc_pipe_read(p, buf + len, cap - 1u - len, &got, out_err)) {
            free(buf);
            return NULL;
        }
        if (got == 0) break;
        len += got;
    }

    buf[len] = '\0';
    if (out_len) *out_len = len;
    bp_set_err(out_err, 0);
    return buf;
}

BPROC_API bool bproc_pipe_write(bproc_pipe_t *p, const void *buf, size_t count, size_t *out_written, int *out_err) {
    if (out_written) *out_written = 0;
    if (!p || p->write_fd < 0 || (count > 0 && !buf)) {
        bp_set_err(out_err, EINVAL);
        return false;
    }
    ssize_t w = bproc_priv_write_nosigpipe(p->write_fd, buf, count);
    if (w < 0) {
        bp_set_err(out_err, errno);
        return false;
    }
    if (out_written) *out_written = (size_t)w;
    bp_set_err(out_err, 0);
    return true;
}

BPROC_API bool bproc_pipe_write_all(bproc_pipe_t *p, const void *buf, size_t count, int *out_err) {
    if (!p || p->write_fd < 0 || (count > 0 && !buf)) {
        bp_set_err(out_err, EINVAL);
        return false;
    }
    const uint8_t *ptr = (const uint8_t *)buf;
    size_t total = 0;
    while (total < count) {
        size_t w = 0;
        if (!bproc_pipe_write(p, ptr + total, count - total, &w, out_err)) {
            return false;
        }
        total += w;
    }
    bp_set_err(out_err, 0);
    return true;
}

/* -------------------------------------------------------------------------
 * Redirection & Config Initializers
 * ------------------------------------------------------------------------- */
BPROC_API bproc_redirect_t bproc_redirect_inherit(void) {
    bproc_redirect_t r;
    memset(&r, 0, sizeof(r));
    r.kind = BPROC_REDIR_INHERIT;
    r.fd = -1;
    return r;
}

BPROC_API bproc_redirect_t bproc_redirect_null(void) {
    bproc_redirect_t r = bproc_redirect_inherit();
    r.kind = BPROC_REDIR_NULL;
    return r;
}

BPROC_API bproc_redirect_t bproc_redirect_close(void) {
    bproc_redirect_t r = bproc_redirect_inherit();
    r.kind = BPROC_REDIR_CLOSE;
    return r;
}

BPROC_API bproc_redirect_t bproc_redirect_fd(int fd) {
    bproc_redirect_t r = bproc_redirect_inherit();
    r.kind = BPROC_REDIR_FD;
    r.fd = fd;
    return r;
}

BPROC_API bproc_redirect_t bproc_redirect_file(const char *path, bool append) {
    bproc_redirect_t r = bproc_redirect_inherit();
    r.kind = BPROC_REDIR_FILE;
    r.file_path = path;
    r.append = append;
    return r;
}

BPROC_API bproc_redirect_t bproc_redirect_pipe_read(bproc_pipe_t *p, bool auto_close_parent_read) {
    bproc_redirect_t r = bproc_redirect_inherit();
    r.kind = BPROC_REDIR_PIPE_READ;
    r.pipe = p;
    r.auto_close_parent_end = auto_close_parent_read;
    return r;
}

BPROC_API bproc_redirect_t bproc_redirect_pipe_write(bproc_pipe_t *p, bool auto_close_parent_write) {
    bproc_redirect_t r = bproc_redirect_inherit();
    r.kind = BPROC_REDIR_PIPE_WRITE;
    r.pipe = p;
    r.auto_close_parent_end = auto_close_parent_write;
    return r;
}

BPROC_API bproc_redirect_t bproc_redirect_stderr_to_stdout(void) {
    bproc_redirect_t r = bproc_redirect_inherit();
    r.kind = BPROC_REDIR_MERGE_STDOUT;
    return r;
}

BPROC_API bproc_redirect_t bproc_redirect_stdout_to_stderr(void) {
    bproc_redirect_t r = bproc_redirect_inherit();
    r.kind = BPROC_REDIR_MERGE_STDERR;
    return r;
}

BPROC_API void bproc_config_init(bproc_config_t *cfg) {
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->stdio.in  = bproc_redirect_inherit();
    cfg->stdio.out = bproc_redirect_inherit();
    cfg->stdio.err = bproc_redirect_inherit();
    cfg->search_path = true; /* Match Boost convenient executable resolution */
}
