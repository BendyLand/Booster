/*
 * bfs_dir.c - Directory entries, directory_iterator & recursive_directory_iterator
 *
 * Mirrors Boost.Filesystem <boost/filesystem/directory.hpp> using an explicit
 * heap-allocated directory frame stack and ancestor (dev, ino) symlink-cycle guard.
 */

#include "bfs_internal.h"

/* -------------------------------------------------------------------------
 * Directory Entry Helpers
 * ------------------------------------------------------------------------- */
BFS_API bool bfs_entry_refresh(bfs_dir_entry_t *entry, int *out_err) {
    if (!entry) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    const char *p = bfs_path_c_str(&entry->path);
    int err_sym = 0;
    entry->symlink_status = bfs_symlink_status(p, &err_sym);
    if (err_sym != 0) {
        entry->status.type = BFS_TYPE_NONE;
        entry->status.permissions = BFS_PERM_UNKNOWN;
        bfs_set_err(out_err, err_sym);
        return false;
    }
    if (entry->symlink_status.type == BFS_TYPE_SYMLINK) {
        int err_st = 0;
        entry->status = bfs_status(p, &err_st);
        /* Note: A dangling symlink has symlink_status == SYMLINK and status == NOT_FOUND (err_st == 0) */
        bfs_set_err(out_err, err_st);
        return err_st == 0;
    } else {
        entry->status = entry->symlink_status;
        bfs_set_err(out_err, 0);
        return true;
    }
}

BFS_API bfs_sv_t bfs_entry_filename(const bfs_dir_entry_t *entry) {
    if (!entry) {
        bfs_sv_t empty = { "", 0 };
        return empty;
    }
    return bfs_path_filename(&entry->path);
}

static void bfs_entry_init(bfs_dir_entry_t *e) {
    bfs_path_init(&e->path);
    e->status.type = BFS_TYPE_NONE;
    e->status.permissions = BFS_PERM_UNKNOWN;
    e->symlink_status = e->status;
}

static void bfs_entry_free(bfs_dir_entry_t *e) {
    bfs_path_free(&e->path);
    e->status.type = BFS_TYPE_NONE;
    e->symlink_status.type = BFS_TYPE_NONE;
}

/* -------------------------------------------------------------------------
 * Single-Level Directory Iterator (boost::filesystem::directory_iterator)
 * ------------------------------------------------------------------------- */
BFS_API bool bfs_dir_iter_open(
    bfs_dir_iter_t         *it,
    const char             *dir_path,
    bfs_directory_options_t options,
    int                    *out_err)
{
    if (!it || !dir_path) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    memset(it, 0, sizeof(*it));
    it->options = options;
    bfs_entry_init(&it->entry);

    DIR *d = opendir(dir_path);
    if (!d) {
        int e = errno;
        if ((e == EACCES || e == EPERM) && (options & BFS_DIR_SKIP_PERMISSION_DENIED)) {
            it->active = false;
            bfs_set_err(out_err, 0);
            return true;
        }
        bfs_set_err(out_err, e);
        return false;
    }

    if (!bfs_path_from(&it->base_dir, dir_path)) {
        closedir(d);
        bfs_set_err(out_err, ENOMEM);
        return false;
    }

    it->dir_handle = (void *)d;
    it->active = true;
    bfs_set_err(out_err, 0);
    return true;
}

BFS_API bool bfs_dir_iter_next(bfs_dir_iter_t *it, int *out_err) {
    if (!it || !it->active || !it->dir_handle) {
        bfs_set_err(out_err, 0);
        return false;
    }

    DIR *d = (DIR *)it->dir_handle;
    for (;;) {
        errno = 0;
        struct dirent *de = readdir(d);
        if (!de) {
            int e = errno;
            it->active = false;
            bfs_set_err(out_err, e);
            return false;
        }
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) {
            continue;
        }

        if (!bfs_path_assign_n(&it->entry.path, bfs_path_c_str(&it->base_dir), it->base_dir.len) ||
            !bfs_path_append(&it->entry.path, de->d_name)) {
            bfs_set_err(out_err, ENOMEM);
            return false;
        }

        int ref_err = 0;
        if (!bfs_entry_refresh(&it->entry, &ref_err)) {
            if ((ref_err == EACCES || ref_err == EPERM) &&
                (it->options & BFS_DIR_SKIP_PERMISSION_DENIED)) {
                continue;
            }
            /* Still yield entry with unknown status if stat failed on child */
        }
        bfs_set_err(out_err, 0);
        return true;
    }
}

BFS_API const bfs_dir_entry_t *bfs_dir_iter_current(const bfs_dir_iter_t *it) {
    if (!it || !it->active) return NULL;
    return &it->entry;
}

BFS_API void bfs_dir_iter_close(bfs_dir_iter_t *it) {
    if (!it) return;
    if (it->dir_handle) {
        closedir((DIR *)it->dir_handle);
        it->dir_handle = NULL;
    }
    bfs_path_free(&it->base_dir);
    bfs_entry_free(&it->entry);
    it->active = false;
}

/* -------------------------------------------------------------------------
 * Recursive Directory Iterator (boost::filesystem::recursive_directory_iterator)
 * ------------------------------------------------------------------------- */
struct bfs_rec_dir_frame {
    DIR       *dir;
    bfs_path_t dir_path;
    dev_t      dev;
    ino_t      ino;
};

static bool bfs_rec_push_dir(bfs_rec_dir_iter_t *it, const char *dir_path, int *out_err, bool *out_skipped) {
    if (out_skipped) *out_skipped = false;

    struct stat sb;
    if (stat(dir_path, &sb) != 0) {
        int e = errno;
        if ((e == ENOENT || e == ELOOP) && (it->options & BFS_DIR_SKIP_DANGLING_SYMLINKS)) {
            if (out_skipped) *out_skipped = true;
            bfs_set_err(out_err, 0);
            return true;
        }
        if ((e == EACCES || e == EPERM) && (it->options & BFS_DIR_SKIP_PERMISSION_DENIED)) {
            if (out_skipped) *out_skipped = true;
            bfs_set_err(out_err, 0);
            return true;
        }
        bfs_set_err(out_err, e);
        return false;
    }

    /* Prevent symlink cycles by checking active ancestor (st_dev, st_ino) */
    for (size_t i = 0; i < it->depth_count; ++i) {
        if (it->frames[i].dev == sb.st_dev && it->frames[i].ino == sb.st_ino) {
            if (out_skipped) *out_skipped = true;
            bfs_set_err(out_err, 0);
            return true;
        }
    }

    DIR *d = opendir(dir_path);
    if (!d) {
        int e = errno;
        if ((e == EACCES || e == EPERM) && (it->options & BFS_DIR_SKIP_PERMISSION_DENIED)) {
            if (out_skipped) *out_skipped = true;
            bfs_set_err(out_err, 0);
            return true;
        }
        bfs_set_err(out_err, e);
        return false;
    }

    if (it->depth_count == it->cap) {
        size_t ncap = it->cap ? it->cap * 2u : 8u;
        bfs_rec_dir_frame_t *nf = (bfs_rec_dir_frame_t *)realloc(
            it->frames, ncap * sizeof(bfs_rec_dir_frame_t));
        if (!nf) {
            closedir(d);
            bfs_set_err(out_err, ENOMEM);
            return false;
        }
        it->frames = nf;
        it->cap = ncap;
    }

    bfs_rec_dir_frame_t *fr = &it->frames[it->depth_count];
    fr->dir = d;
    fr->dev = sb.st_dev;
    fr->ino = sb.st_ino;
    if (!bfs_path_from(&fr->dir_path, dir_path)) {
        closedir(d);
        bfs_set_err(out_err, ENOMEM);
        return false;
    }
    it->depth_count++;
    bfs_set_err(out_err, 0);
    return true;
}

static void bfs_rec_pop_top_frame(bfs_rec_dir_iter_t *it) {
    if (it->depth_count == 0) return;
    it->depth_count--;
    bfs_rec_dir_frame_t *fr = &it->frames[it->depth_count];
    if (fr->dir) closedir(fr->dir);
    bfs_path_free(&fr->dir_path);
}

BFS_API bool bfs_rec_dir_iter_open(
    bfs_rec_dir_iter_t     *it,
    const char             *root_path,
    bfs_directory_options_t options,
    int                    *out_err)
{
    if (!it || !root_path) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    memset(it, 0, sizeof(*it));
    it->options = options;
    bfs_entry_init(&it->entry);

    bool skipped = false;
    if (!bfs_rec_push_dir(it, root_path, out_err, &skipped)) {
        return false;
    }
    bfs_set_err(out_err, 0);
    return true;
}

BFS_API bool bfs_rec_dir_iter_next(bfs_rec_dir_iter_t *it, int *out_err) {
    if (!it) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }

    /* Descend into previous directory entry if recursion_pending is true */
    if (it->has_current && it->recursion_pending) {
        it->recursion_pending = false;
        bool should_descend = false;
        if (it->entry.symlink_status.type == BFS_TYPE_DIRECTORY) {
            should_descend = true;
        } else if (it->entry.symlink_status.type == BFS_TYPE_SYMLINK &&
                   (it->options & BFS_DIR_FOLLOW_DIRECTORY_SYMLINK) &&
                   it->entry.status.type == BFS_TYPE_DIRECTORY) {
            should_descend = true;
        }

        if (should_descend) {
            int push_err = 0;
            bool skipped = false;
            if (!bfs_rec_push_dir(it, bfs_path_c_str(&it->entry.path), &push_err, &skipped)) {
                if (!(it->options & BFS_DIR_POP_ON_ERROR)) {
                    it->has_current = false;
                    bfs_set_err(out_err, push_err);
                    return false;
                }
            }
        }
    }

    while (it->depth_count > 0) {
        bfs_rec_dir_frame_t *top = &it->frames[it->depth_count - 1u];
        errno = 0;
        struct dirent *de = readdir(top->dir);
        if (!de) {
            int e = errno;
            bfs_rec_pop_top_frame(it);
            if (e != 0 && !(it->options & BFS_DIR_POP_ON_ERROR)) {
                it->has_current = false;
                bfs_set_err(out_err, e);
                return false;
            }
            continue;
        }
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) {
            continue;
        }

        if (!bfs_path_assign_n(&it->entry.path, bfs_path_c_str(&top->dir_path), top->dir_path.len) ||
            !bfs_path_append(&it->entry.path, de->d_name)) {
            it->has_current = false;
            bfs_set_err(out_err, ENOMEM);
            return false;
        }

        int ref_err = 0;
        (void)bfs_entry_refresh(&it->entry, &ref_err);

        it->has_current = true;
        it->recursion_pending = (it->entry.symlink_status.type == BFS_TYPE_DIRECTORY) ||
                                (it->entry.symlink_status.type == BFS_TYPE_SYMLINK &&
                                 (it->options & BFS_DIR_FOLLOW_DIRECTORY_SYMLINK) &&
                                 it->entry.status.type == BFS_TYPE_DIRECTORY);
        bfs_set_err(out_err, 0);
        return true;
    }

    it->has_current = false;
    it->recursion_pending = false;
    bfs_set_err(out_err, 0);
    return false;
}

BFS_API const bfs_dir_entry_t *bfs_rec_dir_iter_current(const bfs_rec_dir_iter_t *it) {
    if (!it || !it->has_current) return NULL;
    return &it->entry;
}

BFS_API int bfs_rec_dir_iter_depth(const bfs_rec_dir_iter_t *it) {
    if (!it || it->depth_count == 0) return 0;
    return (int)(it->depth_count - 1u);
}

BFS_API bool bfs_rec_dir_iter_recursion_pending(const bfs_rec_dir_iter_t *it) {
    return it ? it->recursion_pending : false;
}

BFS_API void bfs_rec_dir_iter_disable_recursion_pending(bfs_rec_dir_iter_t *it) {
    if (it) it->recursion_pending = false;
}

BFS_API bool bfs_rec_dir_iter_pop(bfs_rec_dir_iter_t *it, int *out_err) {
    if (!it || it->depth_count == 0) {
        bfs_set_err(out_err, EINVAL);
        return false;
    }
    bfs_rec_pop_top_frame(it);
    it->recursion_pending = false;
    if (it->depth_count == 0) {
        it->has_current = false;
        bfs_set_err(out_err, 0);
        return true;
    }
    /* Advance to the next sibling entry in the parent frame (matching Boost pop()) */
    (void)bfs_rec_dir_iter_next(it, out_err);
    return true;
}

BFS_API void bfs_rec_dir_iter_close(bfs_rec_dir_iter_t *it) {
    if (!it) return;
    while (it->depth_count > 0) {
        bfs_rec_pop_top_frame(it);
    }
    free(it->frames);
    it->frames = NULL;
    it->cap = 0;
    bfs_entry_free(&it->entry);
    it->has_current = false;
    it->recursion_pending = false;
}
