/*
 * bstack_safedump.c - Async-signal-safe binary stacktrace dump & reader
 */

#include "bstack_internal.h"

/* Async-signal-safe full write loop (uses only POSIX `write`) */
static bool bstack_write_all_safe(int fd, const void *data, size_t len) {
    const uint8_t *p   = (const uint8_t *)data;
    size_t         off = 0u;
    while (off < len) {
        ssize_t w = write(fd, p + off, len - off);
        if (w < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (w == 0) {
            return false;
        }
        off += (size_t)w;
    }
    return true;
}

static bool bstack_read_all(int fd, void *data, size_t len) {
    uint8_t *p   = (uint8_t *)data;
    size_t   off = 0u;
    while (off < len) {
        ssize_t r = read(fd, p + off, len - off);
        if (r < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (r == 0) {
            return false;
        }
        off += (size_t)r;
    }
    return true;
}

static size_t bstack_dump_trace_to_fd(int fd, const bstack_trace_t *tr) {
    bstack_dump_hdr_t hdr;
    hdr.magic    = BSTACK_DUMP_MAGIC;
    hdr.ptr_size = (uint64_t)sizeof(const void *);
    hdr.count    = (uint64_t)tr->count;

    if (!bstack_write_all_safe(fd, &hdr, sizeof(hdr))) {
        return 0u;
    }
    if (tr->count > 0u) {
        size_t payload_bytes = tr->count * sizeof(const void *);
        if (!bstack_write_all_safe(fd, tr->frames, payload_bytes)) {
            return 0u;
        }
    }
    return tr->count;
}

BSTACK_API BSTACK_NOINLINE size_t bstack_safe_dump_to_fd(int fd, size_t skip) {
    if (fd < 0) {
        return 0u;
    }
    int saved_errno = errno;

    bstack_trace_t tr;
    memset(&tr, 0, sizeof(tr));
    /* Skip `bstack_capture_raw` and `bstack_safe_dump_to_fd` (`skip + 2`) */
    bstack_capture_raw(&tr, skip + 2u, BSTACK_MAX_FRAMES);

    size_t dumped = bstack_dump_trace_to_fd(fd, &tr);
    errno = saved_errno;
    return dumped;
}

BSTACK_API BSTACK_NOINLINE size_t bstack_safe_dump_to_file(const char *path, size_t skip) {
    if (!path || path[0] == '\0') {
        return 0u;
    }
    int saved_errno = errno;

    bstack_trace_t tr;
    memset(&tr, 0, sizeof(tr));
    /* Skip `bstack_capture_raw` and `bstack_safe_dump_to_file` (`skip + 2`) */
    bstack_capture_raw(&tr, skip + 2u, BSTACK_MAX_FRAMES);

    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) {
        errno = saved_errno;
        return 0u;
    }
    size_t dumped = bstack_dump_trace_to_fd(fd, &tr);
    (void)close(fd);
    errno = saved_errno;
    return dumped;
}

BSTACK_API bstack_err_t bstack_read_safe_dump(int fd, bstack_trace_t *out) {
    if (fd < 0 || !out) {
        return BSTACK_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

    bstack_dump_hdr_t hdr;
    if (!bstack_read_all(fd, &hdr, sizeof(hdr))) {
        return BSTACK_ERR_IO;
    }
    if (hdr.magic != BSTACK_DUMP_MAGIC ||
        hdr.ptr_size != (uint64_t)sizeof(const void *) ||
        hdr.count > (uint64_t)BSTACK_MAX_FRAMES) {
        return BSTACK_ERR_BAD_FORMAT;
    }

    size_t count = (size_t)hdr.count;
    if (count > 0u) {
        if (!bstack_read_all(fd, out->frames, count * sizeof(const void *))) {
            memset(out, 0, sizeof(*out));
            return BSTACK_ERR_IO;
        }
    }
    out->count = count;
    return BSTACK_OK;
}

BSTACK_API bstack_err_t bstack_read_safe_dump_file(const char *path, bstack_trace_t *out) {
    if (!path || path[0] == '\0' || !out) {
        return BSTACK_ERR_INVALID_ARG;
    }
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        memset(out, 0, sizeof(*out));
        return BSTACK_ERR_IO;
    }
    bstack_err_t err = bstack_read_safe_dump(fd, out);
    (void)close(fd);
    return err;
}
