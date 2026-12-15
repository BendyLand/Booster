/*
 * bcbuf_vring.c - Virtual-memory double-mapped mirrored byte ring buffer
 */

#include "bcbuf_internal.h"

static unsigned int g_bcbuf_shm_seq = 0u;

BCBUF_API size_t bcbuf_vring_page_size(void) {
    long ps = sysconf(_SC_PAGESIZE);
    return (ps > 0) ? (size_t)ps : 4096u;
}

static int bcbuf_create_backing_fd(void) {
    int fd = -1;
#if defined(__linux__)
    fd = memfd_create("bcbuf_vring", MFD_CLOEXEC);
    if (fd >= 0) {
        return fd;
    }
#endif
    /* Fallback to unlinked POSIX shared-memory file in /dev/shm or /tmp */
    const char *dirs[2] = { "/dev/shm", "/tmp" };
    pid_t       pid     = getpid();
    for (size_t d = 0u; d < 2u; ++d) {
        for (unsigned int attempt = 0u; attempt < 16u; ++attempt) {
            char         path[128];
            unsigned int seq = ++g_bcbuf_shm_seq;
            (void)snprintf(path,
                           sizeof(path),
                           "%s/bcbuf_vring_%d_%u_%u",
                           dirs[d],
                           (int)pid,
                           seq,
                           attempt);
            fd = open(path, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
            if (fd >= 0) {
                (void)unlink(path);
                return fd;
            }
        }
    }
    return -1;
}

BCBUF_API bcbuf_err_t bcbuf_vring_init(bcbuf_vring_t *vr, size_t min_capacity) {
    if (!vr) {
        return BCBUF_ERR_INVALID_ARG;
    }
    memset(vr, 0, sizeof(*vr));
    vr->fd = -1;

    size_t page_sz = bcbuf_vring_page_size();
    size_t req     = (min_capacity == 0u) ? page_sz : min_capacity;

    /* Round `req` up to an exact multiple of `page_sz` */
    size_t rem = req % page_sz;
    size_t cap = req;
    if (rem != 0u) {
        size_t add = page_sz - rem;
        if (req > SIZE_MAX - add) {
            return BCBUF_ERR_OVERFLOW;
        }
        cap = req + add;
    }
    if (cap > SIZE_MAX / 2u || cap > (size_t)LLONG_MAX) {
        return BCBUF_ERR_OVERFLOW;
    }

    int fd = bcbuf_create_backing_fd();
    if (fd < 0) {
        return BCBUF_ERR_MMAP;
    }
    if (ftruncate(fd, (off_t)cap) != 0) {
        (void)close(fd);
        return BCBUF_ERR_MMAP;
    }

    /* Reserve `2 * cap` contiguous virtual address space */
    void *reserve = mmap(NULL, 2u * cap, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (reserve == MAP_FAILED) {
        (void)close(fd);
        return BCBUF_ERR_MMAP;
    }

    uint8_t *base = (uint8_t *)reserve;
    void *view1 = mmap(base, cap, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fd, 0);
    if (view1 == MAP_FAILED) {
        (void)munmap(base, 2u * cap);
        (void)close(fd);
        return BCBUF_ERR_MMAP;
    }

    void *view2 = mmap(base + cap, cap, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fd, 0);
    if (view2 == MAP_FAILED) {
        (void)munmap(base, 2u * cap);
        (void)close(fd);
        return BCBUF_ERR_MMAP;
    }

    vr->base     = base;
    vr->capacity = cap;
    vr->head     = 0u;
    vr->size     = 0u;
    vr->fd       = fd;
    return BCBUF_OK;
}

BCBUF_API void bcbuf_vring_destroy(bcbuf_vring_t *vr) {
    if (!vr) {
        return;
    }
    if (vr->base && vr->capacity > 0u) {
        (void)munmap(vr->base, 2u * vr->capacity);
    }
    if (vr->fd >= 0) {
        (void)close(vr->fd);
    }
    memset(vr, 0, sizeof(*vr));
    vr->fd = -1;
}

BCBUF_API void bcbuf_vring_clear(bcbuf_vring_t *vr) {
    if (!vr) {
        return;
    }
    vr->head = 0u;
    vr->size = 0u;
}

BCBUF_API size_t bcbuf_vring_capacity(const bcbuf_vring_t *vr) {
    return vr ? vr->capacity : 0u;
}

BCBUF_API size_t bcbuf_vring_readable_bytes(const bcbuf_vring_t *vr) {
    return vr ? vr->size : 0u;
}

BCBUF_API size_t bcbuf_vring_writable_bytes(const bcbuf_vring_t *vr) {
    return (vr && vr->capacity >= vr->size) ? (vr->capacity - vr->size) : 0u;
}

BCBUF_API bool bcbuf_vring_empty(const bcbuf_vring_t *vr) {
    return !vr || vr->size == 0u;
}

BCBUF_API bool bcbuf_vring_full(const bcbuf_vring_t *vr) {
    return !vr || vr->size == vr->capacity;
}

BCBUF_API uint8_t *bcbuf_vring_write_ptr(bcbuf_vring_t *vr) {
    if (!vr || !vr->base || vr->capacity == 0u) {
        return NULL;
    }
    size_t tail = (vr->head + vr->size) % vr->capacity;
    return vr->base + tail;
}

BCBUF_API bcbuf_err_t bcbuf_vring_commit_write(bcbuf_vring_t *vr, size_t n) {
    if (!vr || !vr->base) {
        return BCBUF_ERR_INVALID_ARG;
    }
    if (n > vr->capacity - vr->size) {
        return BCBUF_ERR_OVERFLOW;
    }
    vr->size += n;
    return BCBUF_OK;
}

BCBUF_API const uint8_t *bcbuf_vring_read_ptr(const bcbuf_vring_t *vr) {
    if (!vr || !vr->base || vr->capacity == 0u) {
        return NULL;
    }
    return vr->base + vr->head;
}

BCBUF_API bcbuf_err_t bcbuf_vring_consume_read(bcbuf_vring_t *vr, size_t n) {
    if (!vr || !vr->base) {
        return BCBUF_ERR_INVALID_ARG;
    }
    if (n > vr->size) {
        return BCBUF_ERR_OVERFLOW;
    }
    vr->head = (vr->head + n) % vr->capacity;
    vr->size -= n;
    if (vr->size == 0u) {
        vr->head = 0u;
    }
    return BCBUF_OK;
}

BCBUF_API size_t bcbuf_vring_write(bcbuf_vring_t *vr, const void *data, size_t len) {
    if (!vr || !vr->base || (!data && len > 0u)) {
        return 0u;
    }
    size_t avail = vr->capacity - vr->size;
    size_t n     = (len < avail) ? len : avail;
    if (n > 0u) {
        memcpy(bcbuf_vring_write_ptr(vr), data, n);
        vr->size += n;
    }
    return n;
}

BCBUF_API size_t bcbuf_vring_peek(const bcbuf_vring_t *vr, void *out, size_t len) {
    if (!vr || !vr->base || (!out && len > 0u)) {
        return 0u;
    }
    size_t n = (len < vr->size) ? len : vr->size;
    if (n > 0u) {
        memcpy(out, bcbuf_vring_read_ptr(vr), n);
    }
    return n;
}

BCBUF_API size_t bcbuf_vring_read(bcbuf_vring_t *vr, void *out, size_t len) {
    size_t n = bcbuf_vring_peek(vr, out, len);
    if (n > 0u) {
        (void)bcbuf_vring_consume_read(vr, n);
    }
    return n;
}
