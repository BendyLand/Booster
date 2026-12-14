/*
 * bfs_ops.c - OS filesystem operations (boost/filesystem/operations.hpp)
 */

#include "bfs_internal.h"

BFS_INTERNAL bfs_file_status_t bfs_statbuf_to_status(const struct stat *sb) {
    bfs_file_status_t st;
    st.permissions = (bfs_perms_t)(sb->st_mode & BFS_PERM_MASK);
    if (S_ISREG(sb->st_mode))       st.type = BFS_TYPE_REGULAR;
    else if (S_ISDIR(sb->st_mode))  st.type = BFS_TYPE_DIRECTORY;
    else if (S_ISLNK(sb->st_mode))  st.type = BFS_TYPE_SYMLINK;
    else if (S_ISBLK(sb->st_mode))  st.type = BFS_TYPE_BLOCK;
    else if (S_ISCHR(sb->st_mode))  st.type = BFS_TYPE_CHARACTER;
    else if (S_ISFIFO(sb->st_mode)) st.type = BFS_TYPE_FIFO;
    else if (S_ISSOCK(sb->st_mode)) st.type = BFS_TYPE_SOCKET;
    else                            st.type = BFS_TYPE_UNKNOWN;
    return st;
}

/* -------------------------------------------------------------------------
 * 1. Status & Type Predicates
 * ------------------------------------------------------------------------- */
BFS_API bfs_file_status_t bfs_status(const char *path, int *out_err) {
    bfs_file_status_t st = { BFS_TYPE_NONE, BFS_PERM_UNKNOWN };
    if (!path) {
        bfs_set_err(out_err, EINVAL);
        return st;
    }
    struct stat sb;
    if (stat(path, &sb) != 0) {
        int e = errno;
        if (e == ENOENT || e == ENOTDIR) {
            st.type = BFS_TYPE_NOT_FOUND;
            bfs_set_err(out_err, 0);
        } else {
            bfs_set_err(out_err, e);
        }
        return st;
    }
    bfs_set_err(out_err, 0);
    return bfs_statbuf_to_status(&sb);
}

BFS_API bfs_file_status_t bfs_symlink_status(const char *path, int *out_err) {
    bfs_file_status_t st = { BFS_TYPE_NONE, BFS_PERM_UNKNOWN };
    if (!path) {
        bfs_set_err(out_err, EINVAL);
        return st;
    }
    struct stat sb;
    if (lstat(path, &sb) != 0) {
        int e = errno;
        if (e == ENOENT || e == ENOTDIR) {
            st.type = BFS_TYPE_NOT_FOUND;
            bfs_set_err(out_err, 0);
        } else {
            bfs_set_err(out_err, e);
        }
        return st;
    }
    bfs_set_err(out_err, 0);
    return bfs_statbuf_to_status(&sb);
}

BFS_API bool bfs_status_known(bfs_file_status_t st) {
    return st.type != BFS_TYPE_NONE;
}

BFS_API bool bfs_exists_status(bfs_file_status_t st) {
    return bfs_status_known(st) && st.type != BFS_TYPE_NOT_FOUND;
}

BFS_API bool bfs_exists(const char *path, int *out_err) {
    return bfs_exists_status(bfs_status(path, out_err));
}

BFS_API bool bfs_is_regular_file(const char *path, int *out_err) {
    return bfs_status(path, out_err).type == BFS_TYPE_REGULAR;
}

BFS_API bool bfs_is_directory(const char *path, int *out_err) {
    return bfs_status(path, out_err).type == BFS_TYPE_DIRECTORY;
}

BFS_API bool bfs_is_symlink(const char *path, int *out_err) {
    return bfs_symlink_status(path, out_err).type == BFS_TYPE_SYMLINK;
}

BFS_API bool bfs_is_block_file(const char *path, int *out_err) {
    return bfs_status(path, out_err).type == BFS_TYPE_BLOCK;
}

BFS_API bool bfs_is_character_file(const char *path, int *out_err) {
    return bfs_status(path, out_err).type == BFS_TYPE_CHARACTER;
}

BFS_API bool bfs_is_fifo(const char *path, int *out_err) {
    return bfs_status(path, out_err).type == BFS_TYPE_FIFO;
}

BFS_API bool bfs_is_socket(const char *path, int *out_err) {
    return bfs_status(path, out_err).type == BFS_TYPE_SOCKET;
}

BFS_API bool bfs_is_other(const char *path, int *out_err) {
    bfs_file_status_t st = bfs_status(path, out_err);
    return bfs_exists_status(st) &&
           st.type != BFS_TYPE_REGULAR &&
           st.type != BFS_TYPE_DIRECTORY &&
           st.type != BFS_TYPE_SYMLINK;
}

BFS_API bool bfs_is_empty(const char *path, bool *out_empty, int *out_err) {
    if (out_empty) *out_empty = false;
    if (!path || !out_empty) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    struct stat sb;
    if (stat(path, &sb) != 0) {
        bfs_set_err(out_err, errno);
        return false;
    }
    if (S_ISDIR(sb.st_mode)) {
        DIR *d = opendir(path);
        if (!d) {
            bfs_set_err(out_err, errno);
            return false;
        }
        bool empty = true;
        struct dirent *de;
        errno = 0;
        while ((de = readdir(d)) != NULL) {
            if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
            empty = false;
            break;
        }
        int re_err = errno;
        closedir(d);
        if (re_err != 0) {
            bfs_set_err(out_err, re_err);
            return false;
        }
        *out_empty = empty;
        bfs_set_err(out_err, 0);
        return true;
    }
    *out_empty = (sb.st_size == 0);
    bfs_set_err(out_err, 0);
    return true;
}

/* -------------------------------------------------------------------------
 * 2. Path Resolution & Unique / Temp / Current Path
 * ------------------------------------------------------------------------- */
BFS_API bool bfs_current_path(bfs_path_t *out, int *out_err) {
    if (!out) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    bfs_path_init(out);
    size_t cap = 256u;
    for (;;) {
        if (!bfs_path_reserve(out, cap)) {
            bfs_path_free(out);
            bfs_set_err(out_err, ENOMEM);
            return false;
        }
        if (getcwd(out->buf, out->cap) != NULL) {
            out->len = strlen(out->buf);
            bfs_set_err(out_err, 0);
            return true;
        }
        if (errno != ERANGE) {
            int e = errno;
            bfs_path_free(out);
            bfs_set_err(out_err, e);
            return false;
        }
        cap *= 2u;
    }
}

BFS_API bool bfs_set_current_path(const char *path, int *out_err) {
    if (!path) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    if (chdir(path) != 0) {
        bfs_set_err(out_err, errno);
        return false;
    }
    bfs_set_err(out_err, 0);
    return true;
}

BFS_API bool bfs_temp_directory_path(bfs_path_t *out, int *out_err) {
    if (!out) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    const char *envs[] = { "TMPDIR", "TMP", "TEMP", "TEMPDIR" };
    const char *chosen = NULL;
    for (size_t i = 0; i < 4u; ++i) {
        const char *val = getenv(envs[i]);
        if (val && val[0] != '\0') {
            chosen = val;
            break;
        }
    }
    if (!chosen) chosen = "/tmp";

    int err = 0;
    if (!bfs_is_directory(chosen, &err)) {
        bfs_set_err(out_err, err ? err : ENOTDIR);
        return false;
    }
    if (!bfs_path_from(out, chosen)) {
        bfs_set_err(out_err, ENOMEM);
        return false;
    }
    bfs_set_err(out_err, 0);
    return true;
}

BFS_API bool bfs_unique_path(const char *model, bfs_path_t *out, int *out_err) {
    if (!out) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    if (!model) model = "%%%%-%%%%-%%%%-%%%%";
    size_t mlen = strlen(model);
    if (!bfs_path_from_n(out, model, mlen)) {
        bfs_set_err(out_err, ENOMEM);
        return false;
    }

    size_t pct_count = 0;
    for (size_t i = 0; i < mlen; ++i) {
        if (model[i] == '%') pct_count++;
    }
    if (pct_count == 0) {
        bfs_set_err(out_err, 0);
        return true;
    }

    size_t byte_count = (pct_count + 1u) / 2u;
    uint8_t *rnd = (uint8_t *)malloc(byte_count);
    if (!rnd) {
        bfs_path_free(out);
        bfs_set_err(out_err, ENOMEM);
        return false;
    }

    bool got_urandom = false;
    int fd = open("/dev/urandom", O_RDONLY);
    if (fd >= 0) {
        size_t total = 0;
        while (total < byte_count) {
            ssize_t r = read(fd, rnd + total, byte_count - total);
            if (r <= 0) break;
            total += (size_t)r;
        }
        close(fd);
        got_urandom = (total == byte_count);
    }
    if (!got_urandom) {
        uint64_t seed = (uint64_t)time(NULL) ^ ((uint64_t)getpid() << 16) ^ (uint64_t)(uintptr_t)rnd;
        for (size_t i = 0; i < byte_count; ++i) {
            seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
            rnd[i] = (uint8_t)(seed >> 32);
        }
    }

    const char *hex = "0123456789abcdef";
    size_t nib = 0;
    for (size_t i = 0; i < mlen; ++i) {
        if (out->buf[i] == '%') {
            uint8_t b = rnd[nib / 2u];
            uint8_t v = (nib & 1u) ? (b & 0x0Fu) : ((b >> 4u) & 0x0Fu);
            out->buf[i] = hex[v];
            nib++;
        }
    }
    free(rnd);
    bfs_set_err(out_err, 0);
    return true;
}

BFS_API bool bfs_absolute(const char *path, bfs_path_t *out, int *out_err) {
    if (!path || !out) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    if (path[0] == '\0') {
        bfs_path_init(out);
        if (!bfs_path_assign_n(out, "", 0)) {
            bfs_set_err(out_err, ENOMEM);
            return false;
        }
        bfs_set_err(out_err, 0);
        return true;
    }
    if (bfs_is_sep(path[0])) {
        if (!bfs_path_from(out, path)) {
            bfs_set_err(out_err, ENOMEM);
            return false;
        }
        bfs_set_err(out_err, 0);
        return true;
    }
    if (!bfs_current_path(out, out_err)) {
        return false;
    }
    if (!bfs_path_append(out, path)) {
        bfs_path_free(out);
        bfs_set_err(out_err, ENOMEM);
        return false;
    }
    bfs_set_err(out_err, 0);
    return true;
}

BFS_API bool bfs_canonical(const char *path, bfs_path_t *out, int *out_err) {
    if (!path || !out) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    char *resolved = realpath(path, NULL);
    if (!resolved) {
        bfs_set_err(out_err, errno);
        return false;
    }
    bool ok = bfs_path_from(out, resolved);
    free(resolved);
    if (!ok) {
        bfs_set_err(out_err, ENOMEM);
        return false;
    }
    bfs_set_err(out_err, 0);
    return true;
}

BFS_API bool bfs_weakly_canonical(const char *path, bfs_path_t *out, int *out_err) {
    if (!path || !out) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    if (path[0] == '\0') {
        if (!bfs_path_from(out, "")) {
            bfs_set_err(out_err, ENOMEM);
            return false;
        }
        bfs_set_err(out_err, 0);
        return true;
    }

    /* Fast path: entire path exists */
    if (bfs_exists(path, NULL)) {
        return bfs_canonical(path, out, out_err);
    }

    bfs_path_t abs_p;
    if (!bfs_absolute(path, &abs_p, out_err)) {
        return false;
    }

    /* Collect path elements and find longest existing prefix */
    bfs_path_iter_t it;
    bfs_path_t probe, canon_prefix;
    bfs_path_init(&probe);
    bfs_path_init(&canon_prefix);

    bool in_existing = true;
    bool ok = true;
    if (bfs_path_iter_first(&abs_p, &it)) {
        do {
            if (it.current.len == 0) continue;
            if (in_existing) {
                bfs_path_t next_probe;
                if (!bfs_path_clone(&next_probe, &probe) ||
                    !bfs_path_append_n(&next_probe, it.current.data, it.current.len)) {
                    bfs_path_free(&next_probe);
                    ok = false;
                    break;
                }
                if (bfs_exists(bfs_path_c_str(&next_probe), NULL)) {
                    bfs_path_free(&probe);
                    probe = next_probe;
                } else {
                    bfs_path_free(&next_probe);
                    in_existing = false;
                    if (!bfs_path_empty(&probe)) {
                        if (!bfs_canonical(bfs_path_c_str(&probe), &canon_prefix, NULL)) {
                            ok = bfs_path_clone(&canon_prefix, &probe);
                        }
                    }
                    ok = ok && bfs_path_append_n(&canon_prefix, it.current.data, it.current.len);
                }
            } else {
                ok = ok && bfs_path_append_n(&canon_prefix, it.current.data, it.current.len);
            }
        } while (ok && bfs_path_iter_next(&it));
    }

    if (ok && in_existing) {
        if (!bfs_canonical(bfs_path_c_str(&probe), &canon_prefix, NULL)) {
            ok = bfs_path_clone(&canon_prefix, &probe);
        }
    }

    bfs_path_free(&abs_p);
    bfs_path_free(&probe);

    if (!ok) {
        bfs_path_free(&canon_prefix);
        bfs_set_err(out_err, ENOMEM);
        return false;
    }

    ok = bfs_path_lexically_normal(&canon_prefix, out);
    bfs_path_free(&canon_prefix);
    if (!ok) {
        bfs_set_err(out_err, ENOMEM);
        return false;
    }
    bfs_set_err(out_err, 0);
    return true;
}

BFS_API bool bfs_relative(const char *path, const char *base, bfs_path_t *out, int *out_err) {
    if (!path || !base || !out) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    bfs_path_t wp, wb;
    if (!bfs_weakly_canonical(path, &wp, out_err)) return false;
    if (!bfs_weakly_canonical(base, &wb, out_err)) {
        bfs_path_free(&wp);
        return false;
    }
    bool ok = bfs_path_lexically_relative(&wp, &wb, out);
    bfs_path_free(&wp);
    bfs_path_free(&wb);
    if (!ok) {
        bfs_set_err(out_err, ENOMEM);
        return false;
    }
    bfs_set_err(out_err, 0);
    return true;
}

BFS_API bool bfs_proximate(const char *path, const char *base, bfs_path_t *out, int *out_err) {
    if (!path || !base || !out) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    bfs_path_t wp, wb;
    if (!bfs_weakly_canonical(path, &wp, out_err)) return false;
    if (!bfs_weakly_canonical(base, &wb, out_err)) {
        bfs_path_free(&wp);
        return false;
    }
    bool ok = bfs_path_lexically_proximate(&wp, &wb, out);
    bfs_path_free(&wp);
    bfs_path_free(&wb);
    if (!ok) {
        bfs_set_err(out_err, ENOMEM);
        return false;
    }
    bfs_set_err(out_err, 0);
    return true;
}

/* -------------------------------------------------------------------------
 * 3. Directory & Link Creation
 * ------------------------------------------------------------------------- */
static bool bfs_mkdir_mode(const char *path, mode_t mode, bool *out_created, int *out_err) {
    if (out_created) *out_created = false;
    if (!path || path[0] == '\0') {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    if (mkdir(path, mode) == 0) {
        if (out_created) *out_created = true;
        bfs_set_err(out_err, 0);
        return true;
    }
    int e = errno;
    if (e == EEXIST) {
        struct stat sb;
        if (stat(path, &sb) == 0 && S_ISDIR(sb.st_mode)) {
            bfs_set_err(out_err, 0);
            return true;
        }
    }
    bfs_set_err(out_err, e);
    return false;
}

BFS_API bool bfs_create_directory(const char *path, bool *out_created, int *out_err) {
    return bfs_mkdir_mode(path, 0777, out_created, out_err);
}

BFS_API bool bfs_create_directory_with_attrs(
    const char *path,
    const char *existing_template,
    bool       *out_created,
    int        *out_err)
{
    if (!existing_template) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    struct stat sb;
    if (stat(existing_template, &sb) != 0) {
        bfs_set_err(out_err, errno);
        return false;
    }
    if (!S_ISDIR(sb.st_mode)) {
        bfs_set_err(out_err, ENOTDIR);
        return false;
    }
    return bfs_mkdir_mode(path, sb.st_mode & 07777, out_created, out_err);
}

BFS_API bool bfs_create_directories(const char *path, bool *out_created, int *out_err) {
    if (out_created) *out_created = false;
    if (!path || path[0] == '\0') {
        bfs_set_err(out_err, EINVAL);
        return false;
    }

    bfs_path_t p, norm;
    if (!bfs_path_from(&p, path)) {
        bfs_set_err(out_err, ENOMEM);
        return false;
    }
    if (!bfs_path_lexically_normal(&p, &norm)) {
        bfs_path_free(&p);
        bfs_set_err(out_err, ENOMEM);
        return false;
    }
    bfs_path_free(&p);

    if (bfs_is_directory(bfs_path_c_str(&norm), NULL)) {
        bfs_path_free(&norm);
        bfs_set_err(out_err, 0);
        return true;
    }

    bfs_path_t cur;
    bfs_path_init(&cur);
    bfs_path_iter_t it;
    bool last_created = false;

    if (bfs_path_iter_first(&norm, &it)) {
        do {
            if (it.current.len == 0 || bfs_sv_eq(it.current, ".")) continue;
            if (!bfs_path_append_n(&cur, it.current.data, it.current.len)) {
                bfs_path_free(&cur);
                bfs_path_free(&norm);
                bfs_set_err(out_err, ENOMEM);
                return false;
            }
            if (bfs_sv_eq(it.current, "/") || bfs_sv_eq(it.current, "..")) continue;

            int err = 0;
            bool step_created = false;
            if (!bfs_create_directory(bfs_path_c_str(&cur), &step_created, &err)) {
                bfs_path_free(&cur);
                bfs_path_free(&norm);
                bfs_set_err(out_err, err);
                return false;
            }
            last_created = step_created;
        } while (bfs_path_iter_next(&it));
    }

    bfs_path_free(&cur);
    bfs_path_free(&norm);
    if (out_created) *out_created = last_created;
    bfs_set_err(out_err, 0);
    return true;
}

BFS_API bool bfs_create_symlink(const char *target, const char *link_path, int *out_err) {
    if (!target || !link_path) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    if (symlink(target, link_path) != 0) {
        bfs_set_err(out_err, errno);
        return false;
    }
    bfs_set_err(out_err, 0);
    return true;
}

BFS_API bool bfs_create_directory_symlink(const char *target, const char *link_path, int *out_err) {
    return bfs_create_symlink(target, link_path, out_err);
}

BFS_API bool bfs_create_hard_link(const char *target, const char *link_path, int *out_err) {
    if (!target || !link_path) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    if (link(target, link_path) != 0) {
        bfs_set_err(out_err, errno);
        return false;
    }
    bfs_set_err(out_err, 0);
    return true;
}

BFS_API bool bfs_read_symlink(const char *link_path, bfs_path_t *out, int *out_err) {
    if (!link_path || !out) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    bfs_path_init(out);
    size_t cap = 256u;
    for (;;) {
        if (!bfs_path_reserve(out, cap)) {
            bfs_path_free(out);
            bfs_set_err(out_err, ENOMEM);
            return false;
        }
        ssize_t n = readlink(link_path, out->buf, out->cap - 1u);
        if (n < 0) {
            int e = errno;
            bfs_path_free(out);
            bfs_set_err(out_err, e);
            return false;
        }
        if ((size_t)n < out->cap - 1u) {
            out->buf[n] = '\0';
            out->len = (size_t)n;
            bfs_set_err(out_err, 0);
            return true;
        }
        cap *= 2u;
    }
}

/* -------------------------------------------------------------------------
 * 4. Copy, Move, Remove, Resize
 * ------------------------------------------------------------------------- */
BFS_API bool bfs_copy_symlink(const char *existing_symlink, const char *new_symlink, int *out_err) {
    bfs_path_t target;
    if (!bfs_read_symlink(existing_symlink, &target, out_err)) {
        return false;
    }
    bool ok = bfs_create_symlink(bfs_path_c_str(&target), new_symlink, out_err);
    bfs_path_free(&target);
    return ok;
}

BFS_API bool bfs_copy_file(
    const char        *from,
    const char        *to,
    bfs_copy_options_t options,
    bool              *out_copied,
    int               *out_err)
{
    if (out_copied) *out_copied = false;
    if (!from || !to) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }

    struct stat sb_from;
    if (stat(from, &sb_from) != 0) {
        bfs_set_err(out_err, errno);
        return false;
    }
    if (!S_ISREG(sb_from.st_mode)) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }

    struct stat sb_to;
    bool to_exists = (stat(to, &sb_to) == 0);
    if (to_exists) {
        if (sb_from.st_dev == sb_to.st_dev && sb_from.st_ino == sb_to.st_ino) {
            bfs_set_err(out_err, EEXIST);
            return false;
        }
        if (!S_ISREG(sb_to.st_mode)) {
            bfs_set_err(out_err, EEXIST);
            return false;
        }
        if (options & BFS_COPY_SKIP_EXISTING) {
            bfs_set_err(out_err, 0);
            return true;
        }
        if (options & BFS_COPY_UPDATE_EXISTING) {
            if (sb_from.st_mtime <= sb_to.st_mtime) {
                bfs_set_err(out_err, 0);
                return true;
            }
        } else if (!(options & BFS_COPY_OVERWRITE_EXISTING)) {
            bfs_set_err(out_err, EEXIST);
            return false;
        }
    }

    int in_fd = open(from, O_RDONLY);
    if (in_fd < 0) {
        bfs_set_err(out_err, errno);
        return false;
    }

    int open_flags = O_WRONLY | O_CREAT | (to_exists ? O_TRUNC : O_EXCL);
    int out_fd = open(to, open_flags, sb_from.st_mode & 07777);
    if (out_fd < 0) {
        int e = errno;
        close(in_fd);
        bfs_set_err(out_err, e);
        return false;
    }

    uint8_t buf[32768];
    bool ok = true;
    int copy_err = 0;
    for (;;) {
        ssize_t r = read(in_fd, buf, sizeof(buf));
        if (r < 0) {
            if (errno == EINTR) continue;
            copy_err = errno;
            ok = false;
            break;
        }
        if (r == 0) break;
        size_t written = 0;
        while (written < (size_t)r) {
            ssize_t w = write(out_fd, buf + written, (size_t)r - written);
            if (w < 0) {
                if (errno == EINTR) continue;
                copy_err = errno;
                ok = false;
                break;
            }
            written += (size_t)w;
        }
        if (!ok) break;
    }

    if (ok) {
        (void)fchmod(out_fd, sb_from.st_mode & 07777);
    }
    close(out_fd);
    close(in_fd);

    if (!ok) {
        bfs_set_err(out_err, copy_err);
        return false;
    }
    if (out_copied) *out_copied = true;
    bfs_set_err(out_err, 0);
    return true;
}

static bool bfs_copy_impl(const char *from, const char *to, bfs_copy_options_t options, bool is_root_call, int *out_err) {
    struct stat sb_from;
    int st_rc = ((options & BFS_COPY_COPY_SYMLINKS) || (options & BFS_COPY_SKIP_SYMLINKS) || (options & BFS_COPY_CREATE_SYMLINKS))
                ? lstat(from, &sb_from)
                : stat(from, &sb_from);
    if (st_rc != 0) {
        bfs_set_err(out_err, errno);
        return false;
    }

    struct stat sb_to;
    bool to_exists = (lstat(to, &sb_to) == 0);
    if (to_exists && sb_from.st_dev == sb_to.st_dev && sb_from.st_ino == sb_to.st_ino) {
        bfs_set_err(out_err, EEXIST);
        return false;
    }

    if (S_ISLNK(sb_from.st_mode)) {
        if (options & BFS_COPY_SKIP_SYMLINKS) {
            bfs_set_err(out_err, 0);
            return true;
        }
        if (!to_exists && (options & BFS_COPY_COPY_SYMLINKS)) {
            return bfs_copy_symlink(from, to, out_err);
        }
        bfs_set_err(out_err, to_exists ? EEXIST : EINVAL);
        return false;
    }

    if (S_ISREG(sb_from.st_mode)) {
        if (options & BFS_COPY_DIRECTORIES_ONLY) {
            bfs_set_err(out_err, 0);
            return true;
        }
        if (options & BFS_COPY_CREATE_SYMLINKS) {
            return bfs_create_symlink(from, to, out_err);
        }
        if (options & BFS_COPY_CREATE_HARD_LINKS) {
            return bfs_create_hard_link(from, to, out_err);
        }
        if (to_exists && S_ISDIR(sb_to.st_mode)) {
            bfs_path_t fp, dest;
            if (!bfs_path_from(&fp, from) || !bfs_path_from(&dest, to)) {
                bfs_path_free(&fp);
                bfs_path_free(&dest);
                bfs_set_err(out_err, ENOMEM);
                return false;
            }
            bfs_sv_t fn = bfs_path_filename(&fp);
            bool ok = bfs_path_append_n(&dest, fn.data, fn.len) &&
                      bfs_copy_file(from, bfs_path_c_str(&dest), options, NULL, out_err);
            bfs_path_free(&fp);
            bfs_path_free(&dest);
            return ok;
        }
        return bfs_copy_file(from, to, options, NULL, out_err);
    }

    if (S_ISDIR(sb_from.st_mode)) {
        if (options & BFS_COPY_CREATE_SYMLINKS) {
            bfs_set_err(out_err, EISDIR);
            return false;
        }
        if (!to_exists) {
            if (!bfs_create_directory_with_attrs(to, from, NULL, out_err)) {
                return false;
            }
        }
        if (!(options & BFS_COPY_RECURSIVE) && !is_root_call) {
            bfs_set_err(out_err, 0);
            return true;
        }

        DIR *d = opendir(from);
        if (!d) {
            bfs_set_err(out_err, errno);
            return false;
        }
        struct dirent *de;
        bool ok = true;
        while ((de = readdir(d)) != NULL) {
            if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
            bfs_path_t child_from, child_to;
            if (!bfs_path_from(&child_from, from) || !bfs_path_append(&child_from, de->d_name) ||
                !bfs_path_from(&child_to, to)     || !bfs_path_append(&child_to, de->d_name)) {
                bfs_path_free(&child_from);
                bfs_path_free(&child_to);
                bfs_set_err(out_err, ENOMEM);
                ok = false;
                break;
            }
            struct stat csb;
            if (!(options & BFS_COPY_RECURSIVE) &&
                lstat(bfs_path_c_str(&child_from), &csb) == 0 && S_ISDIR(csb.st_mode)) {
                /* Non-recursive directory copy skips subdirectories */
                bfs_path_free(&child_from);
                bfs_path_free(&child_to);
                continue;
            }
            ok = bfs_copy_impl(bfs_path_c_str(&child_from), bfs_path_c_str(&child_to), options, false, out_err);
            bfs_path_free(&child_from);
            bfs_path_free(&child_to);
            if (!ok) break;
        }
        closedir(d);
        if (ok) bfs_set_err(out_err, 0);
        return ok;
    }

    bfs_set_err(out_err, ENOTSUP);
    return false;
}

BFS_API bool bfs_copy(const char *from, const char *to, bfs_copy_options_t options, int *out_err) {
    if (!from || !to) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    return bfs_copy_impl(from, to, options, true, out_err);
}

BFS_API bool bfs_rename(const char *old_path, const char *new_path, int *out_err) {
    if (!old_path || !new_path) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    if (rename(old_path, new_path) != 0) {
        bfs_set_err(out_err, errno);
        return false;
    }
    bfs_set_err(out_err, 0);
    return true;
}

BFS_API bool bfs_remove(const char *path, bool *out_removed, int *out_err) {
    if (out_removed) *out_removed = false;
    if (!path) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }

    struct stat sb;
    if (lstat(path, &sb) != 0) {
        int e = errno;
        if (e == ENOENT || e == ENOTDIR) {
            bfs_set_err(out_err, 0);
            return true;
        }
        bfs_set_err(out_err, e);
        return false;
    }

    int rc = S_ISDIR(sb.st_mode) ? rmdir(path) : unlink(path);
    if (rc != 0) {
        int e = errno;
        if (e == ENOENT) {
            bfs_set_err(out_err, 0);
            return true;
        }
        bfs_set_err(out_err, e);
        return false;
    }
    if (out_removed) *out_removed = true;
    bfs_set_err(out_err, 0);
    return true;
}

static bool bfs_remove_all_rec(const char *path, uint64_t *count, int *out_err) {
    struct stat sb;
    if (lstat(path, &sb) != 0) {
        int e = errno;
        if (e == ENOENT || e == ENOTDIR) {
            bfs_set_err(out_err, 0);
            return true;
        }
        bfs_set_err(out_err, e);
        return false;
    }

    if (S_ISDIR(sb.st_mode)) {
        DIR *d = opendir(path);
        if (!d) {
            bfs_set_err(out_err, errno);
            return false;
        }
        struct dirent *de;
        while ((de = readdir(d)) != NULL) {
            if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
            bfs_path_t child;
            if (!bfs_path_from(&child, path) || !bfs_path_append(&child, de->d_name)) {
                bfs_path_free(&child);
                closedir(d);
                bfs_set_err(out_err, ENOMEM);
                return false;
            }
            bool ok = bfs_remove_all_rec(bfs_path_c_str(&child), count, out_err);
            bfs_path_free(&child);
            if (!ok) {
                closedir(d);
                return false;
            }
        }
        closedir(d);
        if (rmdir(path) != 0) {
            bfs_set_err(out_err, errno);
            return false;
        }
        (*count)++;
        bfs_set_err(out_err, 0);
        return true;
    }

    if (unlink(path) != 0) {
        if (errno == ENOENT) {
            bfs_set_err(out_err, 0);
            return true;
        }
        bfs_set_err(out_err, errno);
        return false;
    }
    (*count)++;
    bfs_set_err(out_err, 0);
    return true;
}

BFS_API bool bfs_remove_all(const char *path, uint64_t *out_removed_count, int *out_err) {
    if (out_removed_count) *out_removed_count = 0;
    if (!path) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    uint64_t cnt = 0;
    bool ok = bfs_remove_all_rec(path, &cnt, out_err);
    if (out_removed_count) *out_removed_count = cnt;
    return ok;
}

BFS_API bool bfs_resize_file(const char *path, uint64_t new_size, int *out_err) {
    if (!path) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    if (truncate(path, (off_t)new_size) != 0) {
        bfs_set_err(out_err, errno);
        return false;
    }
    bfs_set_err(out_err, 0);
    return true;
}

/* -------------------------------------------------------------------------
 * 5. Metadata, Permissions, Equivalence, Disk Space & File I/O
 * ------------------------------------------------------------------------- */
BFS_API bool bfs_file_size(const char *path, uint64_t *out_size, int *out_err) {
    if (!path || !out_size) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    struct stat sb;
    if (stat(path, &sb) != 0) {
        bfs_set_err(out_err, errno);
        return false;
    }
    if (!S_ISREG(sb.st_mode)) {
        bfs_set_err(out_err, S_ISDIR(sb.st_mode) ? EISDIR : EINVAL);
        return false;
    }
    *out_size = (uint64_t)sb.st_size;
    bfs_set_err(out_err, 0);
    return true;
}

BFS_API bool bfs_hard_link_count(const char *path, uint64_t *out_count, int *out_err) {
    if (!path || !out_count) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    struct stat sb;
    if (stat(path, &sb) != 0) {
        bfs_set_err(out_err, errno);
        return false;
    }
    *out_count = (uint64_t)sb.st_nlink;
    bfs_set_err(out_err, 0);
    return true;
}

BFS_API bool bfs_last_write_time(const char *path, time_t *out_mtime, int *out_err) {
    if (!path || !out_mtime) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    struct stat sb;
    if (stat(path, &sb) != 0) {
        bfs_set_err(out_err, errno);
        return false;
    }
    *out_mtime = sb.st_mtime;
    bfs_set_err(out_err, 0);
    return true;
}

BFS_API bool bfs_set_last_write_time(const char *path, time_t new_mtime, int *out_err) {
    if (!path) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    struct timespec ts[2];
    ts[0].tv_sec = 0;
    ts[0].tv_nsec = UTIME_OMIT;
    ts[1].tv_sec = new_mtime;
    ts[1].tv_nsec = 0;
    if (utimensat(AT_FDCWD, path, ts, 0) != 0) {
        bfs_set_err(out_err, errno);
        return false;
    }
    bfs_set_err(out_err, 0);
    return true;
}

BFS_API bool bfs_permissions(const char *path, bfs_perms_t perms, bfs_perm_options_t opts, int *out_err) {
    if (!path) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    bfs_perm_options_t action = opts & (BFS_PERM_OPT_REPLACE | BFS_PERM_OPT_ADD | BFS_PERM_OPT_REMOVE);
    if (action == 0) action = BFS_PERM_OPT_REPLACE;

    bool nofollow = (opts & BFS_PERM_OPT_NOFOLLOW) != 0;
    mode_t target_mode = (mode_t)(perms & BFS_PERM_MASK);

    if (action == BFS_PERM_OPT_ADD || action == BFS_PERM_OPT_REMOVE) {
        struct stat sb;
        int rc = nofollow ? lstat(path, &sb) : stat(path, &sb);
        if (rc != 0) {
            bfs_set_err(out_err, errno);
            return false;
        }
        mode_t cur = sb.st_mode & BFS_PERM_MASK;
        target_mode = (action == BFS_PERM_OPT_ADD) ? (cur | target_mode) : (cur & ~target_mode);
    }

    int rc = fchmodat(AT_FDCWD, path, target_mode, nofollow ? AT_SYMLINK_NOFOLLOW : 0);
    if (rc != 0) {
        bfs_set_err(out_err, errno);
        return false;
    }
    bfs_set_err(out_err, 0);
    return true;
}

BFS_API bool bfs_equivalent(const char *path1, const char *path2, bool *out_equiv, int *out_err) {
    if (out_equiv) *out_equiv = false;
    if (!path1 || !path2 || !out_equiv) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    struct stat sb1, sb2;
    if (stat(path1, &sb1) != 0) {
        bfs_set_err(out_err, errno);
        return false;
    }
    if (stat(path2, &sb2) != 0) {
        bfs_set_err(out_err, errno);
        return false;
    }
    *out_equiv = (sb1.st_dev == sb2.st_dev) && (sb1.st_ino == sb2.st_ino);
    bfs_set_err(out_err, 0);
    return true;
}

BFS_API bool bfs_space(const char *path, bfs_space_info_t *out_space, int *out_err) {
    if (!path || !out_space) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    struct statvfs vfs;
    if (statvfs(path, &vfs) != 0) {
        bfs_set_err(out_err, errno);
        return false;
    }
    uint64_t frsize = (uint64_t)vfs.f_frsize;
    out_space->capacity  = (uint64_t)vfs.f_blocks * frsize;
    out_space->free      = (uint64_t)vfs.f_bfree  * frsize;
    out_space->available = (uint64_t)vfs.f_bavail * frsize;
    bfs_set_err(out_err, 0);
    return true;
}

BFS_API char *bfs_read_file(const char *path, size_t *out_len, int *out_err) {
    if (out_len) *out_len = 0;
    if (!path) {
        bfs_set_err(out_err, EINVAL);
        return NULL;
    }
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        bfs_set_err(out_err, errno);
        return NULL;
    }

    size_t cap = 4096u;
    struct stat sb;
    if (fstat(fd, &sb) == 0 && S_ISREG(sb.st_mode) && sb.st_size >= 0) {
        cap = (size_t)sb.st_size + 1u;
    }
    char *buf = (char *)malloc(cap);
    if (!buf) {
        close(fd);
        bfs_set_err(out_err, ENOMEM);
        return NULL;
    }

    size_t len = 0;
    for (;;) {
        if (len + 1u >= cap) {
            cap *= 2u;
            char *nb = (char *)realloc(buf, cap);
            if (!nb) {
                free(buf);
                close(fd);
                bfs_set_err(out_err, ENOMEM);
                return NULL;
            }
            buf = nb;
        }
        ssize_t r = read(fd, buf + len, cap - 1u - len);
        if (r < 0) {
            if (errno == EINTR) continue;
            int e = errno;
            free(buf);
            close(fd);
            bfs_set_err(out_err, e);
            return NULL;
        }
        if (r == 0) break;
        len += (size_t)r;
    }
    close(fd);
    buf[len] = '\0';
    if (out_len) *out_len = len;
    bfs_set_err(out_err, 0);
    return buf;
}

BFS_API bool bfs_write_file(const char *path, const void *data, size_t len, int *out_err) {
    if (!path || (len > 0 && !data)) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) {
        bfs_set_err(out_err, errno);
        return false;
    }
    const uint8_t *p = (const uint8_t *)data;
    size_t written = 0;
    while (written < len) {
        ssize_t w = write(fd, p + written, len - written);
        if (w < 0) {
            if (errno == EINTR) continue;
            int e = errno;
            close(fd);
            bfs_set_err(out_err, e);
            return false;
        }
        written += (size_t)w;
    }
    close(fd);
    bfs_set_err(out_err, 0);
    return true;
}
