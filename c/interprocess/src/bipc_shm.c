/*
 * bipc_shm.c - Shared memory objects, file mappings & mapped regions
 *
 * Mirrors Boost.Interprocess:
 *   - boost/interprocess/shared_memory_object.hpp
 *   - boost/interprocess/anonymous_shared_memory.hpp
 *   - boost/interprocess/file_mapping.hpp
 *   - boost/interprocess/mapped_region.hpp
 */

#include "bipc_internal.h"

BIPC_API const char *bipc_strerror(int err_code) {
    if (err_code == 0) return "Success";
    return strerror(err_code);
}

BIPC_API size_t bipc_get_page_size(void) {
    long ps = sysconf(_SC_PAGESIZE);
    return (ps > 0) ? (size_t)ps : 4096u;
}

BIPC_INTERNAL char *bipc_priv_make_posix_ipc_name(const char *prefix, const char *name) {
    if (!name || name[0] == '\0') return NULL;
    while (*name == '/') name++;
    if (*name == '\0') return NULL;

    const char *pfx = prefix ? prefix : "/";
    size_t plen = strlen(pfx);
    size_t nlen = strlen(name);
    char *out = (char *)malloc(plen + nlen + 1u);
    if (!out) return NULL;
    memcpy(out, pfx, plen);
    memcpy(out + plen, name, nlen);
    /* Sanitize any interior '/' in name to '_' for strict POSIX shm_open portability */
    for (size_t i = plen; i < plen + nlen; ++i) {
        if (out[i] == '/') out[i] = '_';
    }
    out[plen + nlen] = '\0';
    return out;
}

/* -------------------------------------------------------------------------
 * 1. shared_memory_object (bipc_shm_t)
 * ------------------------------------------------------------------------- */
BIPC_API void bipc_shm_init(bipc_shm_t *shm) {
    if (!shm) return;
    shm->fd = -1;
    shm->shm_name = NULL;
    shm->mode = BIPC_READ_ONLY;
}

BIPC_API bool bipc_shm_open(
    bipc_shm_t        *shm,
    bipc_open_mode_t   open_mode,
    const char        *name,
    bipc_access_mode_t access,
    int               *out_err)
{
    if (!shm || !name) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    bipc_shm_init(shm);

    char *pname = bipc_priv_make_posix_ipc_name("/", name);
    if (!pname) {
        bi_set_err(out_err, EINVAL);
        return false;
    }

    int oflags = (access == BIPC_READ_WRITE) ? O_RDWR : O_RDONLY;
    if (open_mode == BIPC_CREATE_ONLY) {
        oflags |= (O_CREAT | O_EXCL);
    } else if (open_mode == BIPC_OPEN_OR_CREATE) {
        oflags |= O_CREAT;
    }

    int fd = shm_open(pname, oflags, 0666);
    if (fd < 0) {
        int e = errno;
        free(pname);
        bi_set_err(out_err, e);
        return false;
    }

    int fd_flags = fcntl(fd, F_GETFD);
    if (fd_flags >= 0) (void)fcntl(fd, F_SETFD, fd_flags | FD_CLOEXEC);

    shm->fd = fd;
    shm->shm_name = pname;
    shm->mode = access;
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API bool bipc_shm_truncate(bipc_shm_t *shm, size_t size, int *out_err) {
    if (!shm || shm->fd < 0) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    if (ftruncate(shm->fd, (off_t)size) != 0) {
        bi_set_err(out_err, errno);
        return false;
    }
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API bool bipc_shm_get_size(const bipc_shm_t *shm, size_t *out_size, int *out_err) {
    if (!shm || shm->fd < 0 || !out_size) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    struct stat sb;
    if (fstat(shm->fd, &sb) != 0) {
        bi_set_err(out_err, errno);
        return false;
    }
    *out_size = (size_t)sb.st_size;
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API void bipc_shm_close(bipc_shm_t *shm) {
    if (!shm) return;
    if (shm->fd >= 0) {
        close(shm->fd);
        shm->fd = -1;
    }
    free(shm->shm_name);
    shm->shm_name = NULL;
}

BIPC_API bool bipc_shm_remove(const char *name) {
    char *pname = bipc_priv_make_posix_ipc_name("/", name);
    if (!pname) return false;
    bool ok = (shm_unlink(pname) == 0);
    free(pname);
    return ok;
}

/* -------------------------------------------------------------------------
 * 2. file_mapping (bipc_file_mapping_t)
 * ------------------------------------------------------------------------- */
BIPC_API void bipc_file_mapping_init(bipc_file_mapping_t *fm) {
    if (!fm) return;
    fm->fd = -1;
    fm->file_path = NULL;
    fm->mode = BIPC_READ_ONLY;
}

BIPC_API bool bipc_file_mapping_open(
    bipc_file_mapping_t *fm,
    const char          *file_path,
    bipc_access_mode_t   access,
    int                 *out_err)
{
    if (!fm || !file_path) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    bipc_file_mapping_init(fm);

    int oflags = (access == BIPC_READ_WRITE) ? O_RDWR : O_RDONLY;
    int fd = open(file_path, oflags);
    if (fd < 0) {
        bi_set_err(out_err, errno);
        return false;
    }
    int fd_flags = fcntl(fd, F_GETFD);
    if (fd_flags >= 0) (void)fcntl(fd, F_SETFD, fd_flags | FD_CLOEXEC);

    size_t plen = strlen(file_path);
    char *cp = (char *)malloc(plen + 1u);
    if (!cp) {
        close(fd);
        bi_set_err(out_err, ENOMEM);
        return false;
    }
    memcpy(cp, file_path, plen + 1u);

    fm->fd = fd;
    fm->file_path = cp;
    fm->mode = access;
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API void bipc_file_mapping_close(bipc_file_mapping_t *fm) {
    if (!fm) return;
    if (fm->fd >= 0) {
        close(fm->fd);
        fm->fd = -1;
    }
    free(fm->file_path);
    fm->file_path = NULL;
}

BIPC_API bool bipc_file_mapping_remove(const char *file_path) {
    if (!file_path) return false;
    return unlink(file_path) == 0;
}

/* -------------------------------------------------------------------------
 * 3. mapped_region & anonymous_shared_memory (bipc_mapped_region_t)
 * ------------------------------------------------------------------------- */
BIPC_API void bipc_mapped_region_init(bipc_mapped_region_t *reg) {
    if (!reg) return;
    reg->base_map = NULL;
    reg->mapped_len = 0;
    reg->user_addr = NULL;
    reg->user_size = 0;
    reg->mode = BIPC_READ_ONLY;
}

static bool bi_map_fd(
    bipc_mapped_region_t *reg,
    int                   fd,
    bipc_access_mode_t    access,
    size_t                offset,
    size_t                size,
    int                  *out_err)
{
    if (!reg || fd < 0) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    bipc_mapped_region_init(reg);

    if (size == 0) {
        struct stat sb;
        if (fstat(fd, &sb) != 0) {
            bi_set_err(out_err, errno);
            return false;
        }
        if ((size_t)sb.st_size <= offset) {
            bi_set_err(out_err, EINVAL);
            return false;
        }
        size = (size_t)sb.st_size - offset;
    }

    size_t page = bipc_get_page_size();
    size_t page_off = offset % page;
    off_t  aligned_off = (off_t)(offset - page_off);
    size_t total_len = size + page_off;

    int prot = PROT_READ;
    int mflags = MAP_SHARED;
    if (access == BIPC_READ_WRITE) {
        prot |= PROT_WRITE;
        mflags = MAP_SHARED;
    } else if (access == BIPC_COPY_ON_WRITE) {
        prot |= PROT_WRITE;
        mflags = MAP_PRIVATE;
    }

    void *base = mmap(NULL, total_len, prot, mflags, fd, aligned_off);
    if (base == MAP_FAILED) {
        bi_set_err(out_err, errno);
        return false;
    }

    reg->base_map = base;
    reg->mapped_len = total_len;
    reg->user_addr = (char *)base + page_off;
    reg->user_size = size;
    reg->mode = access;
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API bool bipc_mapped_region_from_shm(
    bipc_mapped_region_t *reg,
    const bipc_shm_t     *shm,
    bipc_access_mode_t    access,
    size_t                offset,
    size_t                size,
    int                  *out_err)
{
    if (!shm) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    return bi_map_fd(reg, shm->fd, access, offset, size, out_err);
}

BIPC_API bool bipc_mapped_region_from_file(
    bipc_mapped_region_t      *reg,
    const bipc_file_mapping_t *fm,
    bipc_access_mode_t         access,
    size_t                     offset,
    size_t                     size,
    int                       *out_err)
{
    if (!fm) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    return bi_map_fd(reg, fm->fd, access, offset, size, out_err);
}

BIPC_API bool bipc_anonymous_shared_memory(bipc_mapped_region_t *reg, size_t size, int *out_err) {
    if (!reg || size == 0) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    bipc_mapped_region_init(reg);

    void *base = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) {
        bi_set_err(out_err, errno);
        return false;
    }
    reg->base_map = base;
    reg->mapped_len = size;
    reg->user_addr = base;
    reg->user_size = size;
    reg->mode = BIPC_READ_WRITE;
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API void *bipc_mapped_region_addr(const bipc_mapped_region_t *reg) {
    return reg ? reg->user_addr : NULL;
}

BIPC_API size_t bipc_mapped_region_size(const bipc_mapped_region_t *reg) {
    return reg ? reg->user_size : 0;
}

BIPC_API bool bipc_mapped_region_flush(
    bipc_mapped_region_t *reg,
    size_t                offset,
    size_t                num_bytes,
    bool                  async,
    int                  *out_err)
{
    if (!reg || !reg->base_map || offset > reg->user_size) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    if (num_bytes == 0 || offset + num_bytes > reg->user_size) {
        num_bytes = reg->user_size - offset;
    }
    if (num_bytes == 0) {
        bi_set_err(out_err, 0);
        return true;
    }

    size_t page = bipc_get_page_size();
    uintptr_t raw_addr = (uintptr_t)reg->user_addr + offset;
    uintptr_t aligned  = raw_addr & ~(uintptr_t)(page - 1u);
    size_t    adj_len  = num_bytes + (size_t)(raw_addr - aligned);

    if (msync((void *)aligned, adj_len, async ? MS_ASYNC : MS_SYNC) != 0) {
        bi_set_err(out_err, errno);
        return false;
    }
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API void bipc_mapped_region_unmap(bipc_mapped_region_t *reg) {
    if (!reg) return;
    if (reg->base_map && reg->mapped_len > 0) {
        (void)munmap(reg->base_map, reg->mapped_len);
    }
    bipc_mapped_region_init(reg);
}

/* -------------------------------------------------------------------------
 * Race-Free OPEN_OR_CREATE Shared Block Helper (used by named sync, managed, mq)
 * ------------------------------------------------------------------------- */
BIPC_INTERNAL bool bipc_priv_open_or_create_shm_block(
    bipc_shm_t           *shm,
    bipc_mapped_region_t *reg,
    bipc_open_mode_t      mode,
    const char           *prefix,
    const char           *name,
    size_t                create_size,
    bool                 *out_created,
    int                  *out_err)
{
    if (out_created) *out_created = false;
    bipc_shm_init(shm);
    bipc_mapped_region_init(reg);

    char *pname = bipc_priv_make_posix_ipc_name(prefix, name);
    if (!pname) {
        bi_set_err(out_err, EINVAL);
        return false;
    }

    bool created = false;
    int fd = -1;

    if (mode == BIPC_CREATE_ONLY || mode == BIPC_OPEN_OR_CREATE) {
        fd = shm_open(pname, O_RDWR | O_CREAT | O_EXCL, 0666);
        if (fd >= 0) {
            created = true;
            if (ftruncate(fd, (off_t)create_size) != 0) {
                int e = errno;
                close(fd);
                (void)shm_unlink(pname);
                free(pname);
                bi_set_err(out_err, e);
                return false;
            }
        } else if (mode == BIPC_CREATE_ONLY || errno != EEXIST) {
            int e = errno;
            free(pname);
            bi_set_err(out_err, e);
            return false;
        }
    }

    if (fd < 0) {
        /* OPEN_ONLY or OPEN_OR_CREATE after losing O_EXCL race */
        fd = shm_open(pname, O_RDWR, 0666);
        if (fd < 0) {
            int e = errno;
            free(pname);
            bi_set_err(out_err, e);
            return false;
        }
        /* Wait briefly if winner hasn't completed ftruncate yet */
        struct stat sb;
        for (int tries = 0; tries < 5000; ++tries) {
            if (fstat(fd, &sb) == 0 && sb.st_size > 0) break;
            bi_sleep_us(200);
        }
    }

    int fd_flags = fcntl(fd, F_GETFD);
    if (fd_flags >= 0) (void)fcntl(fd, F_SETFD, fd_flags | FD_CLOEXEC);

    shm->fd = fd;
    shm->shm_name = pname;
    shm->mode = BIPC_READ_WRITE;

    if (!bipc_mapped_region_from_shm(reg, shm, BIPC_READ_WRITE, 0, created ? create_size : 0, out_err)) {
        if (created) (void)shm_unlink(pname);
        bipc_shm_close(shm);
        return false;
    }

    if (out_created) *out_created = created;
    bi_set_err(out_err, 0);
    return true;
}

BIPC_INTERNAL bool bipc_priv_wait_for_init(const uint32_t *init_state, int *out_err) {
    for (int tries = 0; tries < 25000; ++tries) {
        uint32_t st = bi_atomic_load_u32(init_state);
        if (st == BIPC_PRIV_INIT_DONE) {
            bi_set_err(out_err, 0);
            return true;
        }
        if (st == BIPC_PRIV_INIT_FAILED) {
            bi_set_err(out_err, EIO);
            return false;
        }
        bi_sleep_us(200);
    }
    bi_set_err(out_err, ETIMEDOUT);
    return false;
}
