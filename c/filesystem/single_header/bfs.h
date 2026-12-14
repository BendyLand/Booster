/*
 * single_header/bfs.h - Single-Header Pure C Boost.Filesystem Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file (before any system headers):
 *       #define BFS_IMPLEMENTATION
 *       #include "bfs.h"
 *     In all other files:
 *       #include "bfs.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BFS_HEADER_ONLY
 *       #include "bfs.h"
 */
#ifdef BFS_HEADER_ONLY
#  ifndef BFS_STATIC
#    define BFS_STATIC
#  endif
#  ifndef BFS_IMPLEMENTATION
#    define BFS_IMPLEMENTATION
#  endif
#endif

#ifdef BFS_IMPLEMENTATION
#  ifndef _XOPEN_SOURCE
#    define _XOPEN_SOURCE 700
#  endif
#  ifndef _DEFAULT_SOURCE
#    define _DEFAULT_SOURCE 1
#  endif
#endif

/*
 * bfs.h - Pure C Port of Boost.Filesystem
 *
 * Recreates Boost.Filesystem (v4 / C++17 semantics) in pure ISO C11 + POSIX:
 *   1. Lexical Path Engine (bfs_path_t):
 *      root_name, root_directory, root_path, relative_path, parent_path,
 *      filename, stem, extension, append (/=), concat (+=), remove_filename,
 *      replace_filename, replace_extension, component iterator, element-wise
 *      compare, lexically_normal, lexically_relative, lexically_proximate.
 *   2. Filesystem Operations & Metadata:
 *      status, symlink_status, exists, type predicates, is_empty, permissions,
 *      file_size, hard_link_count, last_write_time, space, equivalent,
 *      current_path, temp_directory_path, unique_path, absolute, canonical,
 *      weakly_canonical, relative, proximate, create_directory,
 *      create_directories, create_symlink, create_hard_link, read_symlink,
 *      copy_file, copy_symlink, copy (recursive & options), rename, remove,
 *      remove_all, resize_file, read_file, write_file.
 *   3. Directory Iterators:
 *      bfs_dir_entry_t, bfs_dir_iter_t, and explicit-stack bfs_rec_dir_iter_t
 *      with depth(), pop(), disable_recursion_pending(), directory_options,
 *      and symlink-cycle protection.
 */

#ifndef BFS_H_INCLUDED
#define BFS_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BFS_API
#  if defined(BFS_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BFS_API static __attribute__((unused))
#    else
#      define BFS_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BFS_SHARED_BUILD)
#      define BFS_API __declspec(dllexport)
#    elif defined(BFS_SHARED)
#      define BFS_API __declspec(dllimport)
#    else
#      define BFS_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BFS_API __attribute__((visibility("default")))
#  else
#    define BFS_API
#  endif
#endif

#define BFS_PREFERRED_SEPARATOR '/'

/* -------------------------------------------------------------------------
 * Core Types, Enums & Bitmasks (mirrors boost::filesystem)
 * ------------------------------------------------------------------------- */
typedef struct bfs_sv {
    const char *data;
    size_t      len;
} bfs_sv_t;

typedef struct bfs_path {
    char  *buf;
    size_t len;
    size_t cap;
} bfs_path_t;

typedef struct bfs_path_iter {
    const char *path_data;
    size_t      path_len;
    size_t      next_pos;
    size_t      root_name_len;
    bool        has_root_dir;
    bool        emitted_trailing_empty;
    bfs_sv_t    current;
} bfs_path_iter_t;

typedef enum bfs_file_type {
    BFS_TYPE_NONE = 0,
    BFS_TYPE_NOT_FOUND,
    BFS_TYPE_REGULAR,
    BFS_TYPE_DIRECTORY,
    BFS_TYPE_SYMLINK,
    BFS_TYPE_BLOCK,
    BFS_TYPE_CHARACTER,
    BFS_TYPE_FIFO,
    BFS_TYPE_SOCKET,
    BFS_TYPE_UNKNOWN
} bfs_file_type_t;

typedef uint32_t bfs_perms_t;
#define BFS_PERM_NONE         00000u
#define BFS_PERM_OWNER_READ   00400u
#define BFS_PERM_OWNER_WRITE  00200u
#define BFS_PERM_OWNER_EXEC   00100u
#define BFS_PERM_OWNER_ALL    00700u
#define BFS_PERM_GROUP_READ   00040u
#define BFS_PERM_GROUP_WRITE  00020u
#define BFS_PERM_GROUP_EXEC   00010u
#define BFS_PERM_GROUP_ALL    00070u
#define BFS_PERM_OTHERS_READ  00004u
#define BFS_PERM_OTHERS_WRITE 00002u
#define BFS_PERM_OTHERS_EXEC  00001u
#define BFS_PERM_OTHERS_ALL   00007u
#define BFS_PERM_ALL_ALL      00777u
#define BFS_PERM_SET_UID      04000u
#define BFS_PERM_SET_GID      02000u
#define BFS_PERM_STICKY_BIT   01000u
#define BFS_PERM_MASK         07777u
#define BFS_PERM_UNKNOWN      0xFFFFu

typedef uint32_t bfs_perm_options_t;
#define BFS_PERM_OPT_REPLACE  (1u << 0)
#define BFS_PERM_OPT_ADD      (1u << 1)
#define BFS_PERM_OPT_REMOVE   (1u << 2)
#define BFS_PERM_OPT_NOFOLLOW (1u << 3)

typedef uint32_t bfs_copy_options_t;
#define BFS_COPY_NONE               0u
#define BFS_COPY_SKIP_EXISTING      (1u << 0)
#define BFS_COPY_OVERWRITE_EXISTING (1u << 1)
#define BFS_COPY_UPDATE_EXISTING    (1u << 2)
#define BFS_COPY_RECURSIVE          (1u << 3)
#define BFS_COPY_COPY_SYMLINKS      (1u << 4)
#define BFS_COPY_SKIP_SYMLINKS      (1u << 5)
#define BFS_COPY_DIRECTORIES_ONLY   (1u << 6)
#define BFS_COPY_CREATE_SYMLINKS    (1u << 7)
#define BFS_COPY_CREATE_HARD_LINKS  (1u << 8)

typedef uint32_t bfs_directory_options_t;
#define BFS_DIR_NONE                     0u
#define BFS_DIR_FOLLOW_DIRECTORY_SYMLINK (1u << 0)
#define BFS_DIR_SKIP_PERMISSION_DENIED   (1u << 1)
#define BFS_DIR_SKIP_DANGLING_SYMLINKS   (1u << 2)
#define BFS_DIR_POP_ON_ERROR             (1u << 3)

typedef struct bfs_file_status {
    bfs_file_type_t type;
    bfs_perms_t     permissions;
} bfs_file_status_t;

typedef struct bfs_space_info {
    uint64_t capacity;
    uint64_t free;
    uint64_t available;
} bfs_space_info_t;

/* Error codes: 0 = success, >0 = POSIX errno value */
BFS_API const char *bfs_strerror(int err_code);

/* =========================================================================
 * 1. Path Manipulation & Lexical Operations (boost::filesystem::path)
 * ========================================================================= */
BFS_API void        bfs_path_init(bfs_path_t *p);
BFS_API bool        bfs_path_from(bfs_path_t *p, const char *cstr);
BFS_API bool        bfs_path_from_n(bfs_path_t *p, const char *data, size_t len);
BFS_API bool        bfs_path_from_sv(bfs_path_t *p, bfs_sv_t sv);
BFS_API bool        bfs_path_clone(bfs_path_t *dst, const bfs_path_t *src);
BFS_API bool        bfs_path_assign(bfs_path_t *p, const char *cstr);
BFS_API bool        bfs_path_assign_n(bfs_path_t *p, const char *data, size_t len);
BFS_API void        bfs_path_clear(bfs_path_t *p);
BFS_API void        bfs_path_free(bfs_path_t *p);

BFS_API const char *bfs_path_c_str(const bfs_path_t *p);
BFS_API size_t      bfs_path_len(const bfs_path_t *p);
BFS_API bool        bfs_path_empty(const bfs_path_t *p);
BFS_API char       *bfs_sv_strdup(bfs_sv_t sv);
BFS_API bool        bfs_sv_eq(bfs_sv_t sv, const char *cstr);

/* Modifiers: append (/=), concat (+=), remove_filename, replace_filename, replace_extension */
BFS_API bool bfs_path_append(bfs_path_t *p, const char *rhs);
BFS_API bool bfs_path_append_n(bfs_path_t *p, const char *rhs, size_t rhs_len);
BFS_API bool bfs_path_concat(bfs_path_t *p, const char *rhs);
BFS_API bool bfs_path_concat_n(bfs_path_t *p, const char *rhs, size_t rhs_len);
BFS_API void bfs_path_make_preferred(bfs_path_t *p);
BFS_API void bfs_path_remove_filename(bfs_path_t *p);
BFS_API bool bfs_path_replace_filename(bfs_path_t *p, const char *replacement);
BFS_API bool bfs_path_replace_extension(bfs_path_t *p, const char *new_extension);

/* Non-allocating decomposition views into `p` */
BFS_API bfs_sv_t bfs_path_root_name(const bfs_path_t *p);
BFS_API bfs_sv_t bfs_path_root_directory(const bfs_path_t *p);
BFS_API bfs_sv_t bfs_path_root_path(const bfs_path_t *p);
BFS_API bfs_sv_t bfs_path_relative_path(const bfs_path_t *p);
BFS_API bfs_sv_t bfs_path_parent_path(const bfs_path_t *p);
BFS_API bfs_sv_t bfs_path_filename(const bfs_path_t *p);
BFS_API bfs_sv_t bfs_path_stem(const bfs_path_t *p);
BFS_API bfs_sv_t bfs_path_extension(const bfs_path_t *p);

/* Queries */
BFS_API bool bfs_path_has_root_name(const bfs_path_t *p);
BFS_API bool bfs_path_has_root_directory(const bfs_path_t *p);
BFS_API bool bfs_path_has_root_path(const bfs_path_t *p);
BFS_API bool bfs_path_has_relative_path(const bfs_path_t *p);
BFS_API bool bfs_path_has_parent_path(const bfs_path_t *p);
BFS_API bool bfs_path_has_filename(const bfs_path_t *p);
BFS_API bool bfs_path_has_stem(const bfs_path_t *p);
BFS_API bool bfs_path_has_extension(const bfs_path_t *p);
BFS_API bool bfs_path_is_absolute(const bfs_path_t *p);
BFS_API bool bfs_path_is_relative(const bfs_path_t *p);

/* Path element iteration & lexical comparison */
BFS_API bool bfs_path_iter_first(const bfs_path_t *p, bfs_path_iter_t *it);
BFS_API bool bfs_path_iter_next(bfs_path_iter_t *it);
BFS_API int  bfs_path_compare(const bfs_path_t *a, const bfs_path_t *b);

/* Lexical normalization & relative paths (`out` is initialized/overwritten; safe if out != p) */
BFS_API bool bfs_path_lexically_normal(const bfs_path_t *p, bfs_path_t *out);
BFS_API bool bfs_path_lexically_relative(const bfs_path_t *p, const bfs_path_t *base, bfs_path_t *out);
BFS_API bool bfs_path_lexically_proximate(const bfs_path_t *p, const bfs_path_t *base, bfs_path_t *out);

/* =========================================================================
 * 2. Filesystem Operations (boost/filesystem/operations.hpp)
 *    All `out_err` parameters are optional (may be NULL). Return true on
 *    operational success (with *out_err == 0), false on error.
 * ========================================================================= */
BFS_API bfs_file_status_t bfs_status(const char *path, int *out_err);
BFS_API bfs_file_status_t bfs_symlink_status(const char *path, int *out_err);

BFS_API bool bfs_status_known(bfs_file_status_t st);
BFS_API bool bfs_exists_status(bfs_file_status_t st);
BFS_API bool bfs_exists(const char *path, int *out_err);
BFS_API bool bfs_is_regular_file(const char *path, int *out_err);
BFS_API bool bfs_is_directory(const char *path, int *out_err);
BFS_API bool bfs_is_symlink(const char *path, int *out_err);
BFS_API bool bfs_is_block_file(const char *path, int *out_err);
BFS_API bool bfs_is_character_file(const char *path, int *out_err);
BFS_API bool bfs_is_fifo(const char *path, int *out_err);
BFS_API bool bfs_is_socket(const char *path, int *out_err);
BFS_API bool bfs_is_other(const char *path, int *out_err);
BFS_API bool bfs_is_empty(const char *path, bool *out_empty, int *out_err);

/* Path resolution & system paths (`out` must be freed with bfs_path_free) */
BFS_API bool bfs_current_path(bfs_path_t *out, int *out_err);
BFS_API bool bfs_set_current_path(const char *path, int *out_err);
BFS_API bool bfs_temp_directory_path(bfs_path_t *out, int *out_err);
BFS_API bool bfs_unique_path(const char *model, bfs_path_t *out, int *out_err); /* NULL model => "%%%%-%%%%-%%%%-%%%%" */

BFS_API bool bfs_absolute(const char *path, bfs_path_t *out, int *out_err);
BFS_API bool bfs_canonical(const char *path, bfs_path_t *out, int *out_err);
BFS_API bool bfs_weakly_canonical(const char *path, bfs_path_t *out, int *out_err);
BFS_API bool bfs_relative(const char *path, const char *base, bfs_path_t *out, int *out_err);
BFS_API bool bfs_proximate(const char *path, const char *base, bfs_path_t *out, int *out_err);

/* Directory & Link Creation */
BFS_API bool bfs_create_directory(const char *path, bool *out_created, int *out_err);
BFS_API bool bfs_create_directory_with_attrs(const char *path, const char *existing_template, bool *out_created, int *out_err);
BFS_API bool bfs_create_directories(const char *path, bool *out_created, int *out_err);
BFS_API bool bfs_create_symlink(const char *target, const char *link_path, int *out_err);
BFS_API bool bfs_create_directory_symlink(const char *target, const char *link_path, int *out_err);
BFS_API bool bfs_create_hard_link(const char *target, const char *link_path, int *out_err);
BFS_API bool bfs_read_symlink(const char *link_path, bfs_path_t *out, int *out_err);

/* Copy, Move, Remove, Resize */
BFS_API bool bfs_copy_file(const char *from, const char *to, bfs_copy_options_t options, bool *out_copied, int *out_err);
BFS_API bool bfs_copy_symlink(const char *existing_symlink, const char *new_symlink, int *out_err);
BFS_API bool bfs_copy(const char *from, const char *to, bfs_copy_options_t options, int *out_err);
BFS_API bool bfs_rename(const char *old_path, const char *new_path, int *out_err);
BFS_API bool bfs_remove(const char *path, bool *out_removed, int *out_err);
BFS_API bool bfs_remove_all(const char *path, uint64_t *out_removed_count, int *out_err);
BFS_API bool bfs_resize_file(const char *path, uint64_t new_size, int *out_err);

/* Metadata, Permissions, Equivalence & Disk Space */
BFS_API bool bfs_file_size(const char *path, uint64_t *out_size, int *out_err);
BFS_API bool bfs_hard_link_count(const char *path, uint64_t *out_count, int *out_err);
BFS_API bool bfs_last_write_time(const char *path, time_t *out_mtime, int *out_err);
BFS_API bool bfs_set_last_write_time(const char *path, time_t new_mtime, int *out_err);
BFS_API bool bfs_permissions(const char *path, bfs_perms_t perms, bfs_perm_options_t opts, int *out_err);
BFS_API bool bfs_equivalent(const char *path1, const char *path2, bool *out_equiv, int *out_err);
BFS_API bool bfs_space(const char *path, bfs_space_info_t *out_space, int *out_err);

/* Whole-file convenience helpers (inspired by Boost string_file.hpp) */
BFS_API char *bfs_read_file(const char *path, size_t *out_len, int *out_err);
BFS_API bool  bfs_write_file(const char *path, const void *data, size_t len, int *out_err);

/* =========================================================================
 * 3. Directory Entries & Iterators (boost/filesystem/directory.hpp)
 * ========================================================================= */
typedef struct bfs_dir_entry {
    bfs_path_t        path;
    bfs_file_status_t status;
    bfs_file_status_t symlink_status;
} bfs_dir_entry_t;

BFS_API bool     bfs_entry_refresh(bfs_dir_entry_t *entry, int *out_err);
BFS_API bfs_sv_t bfs_entry_filename(const bfs_dir_entry_t *entry);

typedef struct bfs_dir_iter {
    void                   *dir_handle;
    bfs_path_t              base_dir;
    bfs_directory_options_t options;
    bfs_dir_entry_t         entry;
    bool                    active;
} bfs_dir_iter_t;

BFS_API bool                   bfs_dir_iter_open(bfs_dir_iter_t *it, const char *dir_path, bfs_directory_options_t options, int *out_err);
BFS_API bool                   bfs_dir_iter_next(bfs_dir_iter_t *it, int *out_err);
BFS_API const bfs_dir_entry_t *bfs_dir_iter_current(const bfs_dir_iter_t *it);
BFS_API void                   bfs_dir_iter_close(bfs_dir_iter_t *it);

typedef struct bfs_rec_dir_frame bfs_rec_dir_frame_t;

typedef struct bfs_rec_dir_iter {
    bfs_rec_dir_frame_t    *frames;
    size_t                  depth_count;
    size_t                  cap;
    bfs_directory_options_t options;
    bfs_dir_entry_t         entry;
    bool                    recursion_pending;
    bool                    has_current;
} bfs_rec_dir_iter_t;

BFS_API bool                   bfs_rec_dir_iter_open(bfs_rec_dir_iter_t *it, const char *root_path, bfs_directory_options_t options, int *out_err);
BFS_API bool                   bfs_rec_dir_iter_next(bfs_rec_dir_iter_t *it, int *out_err);
BFS_API const bfs_dir_entry_t *bfs_rec_dir_iter_current(const bfs_rec_dir_iter_t *it);
BFS_API int                    bfs_rec_dir_iter_depth(const bfs_rec_dir_iter_t *it);
BFS_API bool                   bfs_rec_dir_iter_recursion_pending(const bfs_rec_dir_iter_t *it);
BFS_API void                   bfs_rec_dir_iter_disable_recursion_pending(bfs_rec_dir_iter_t *it);
BFS_API bool                   bfs_rec_dir_iter_pop(bfs_rec_dir_iter_t *it, int *out_err);
BFS_API void                   bfs_rec_dir_iter_close(bfs_rec_dir_iter_t *it);

#ifdef __cplusplus
}
#endif

#endif /* BFS_H_INCLUDED */

#ifdef BFS_IMPLEMENTATION
#ifndef BFS_IMPLEMENTATION_INCLUDED
#define BFS_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BFS_AMALGAMATED 1

/* --- Begin bfs_internal.h --- */
/*
 * bfs_internal.h - Internal POSIX & path helpers for c/filesystem
 */

#ifndef BFS_INTERNAL_H_INCLUDED
#define BFS_INTERNAL_H_INCLUDED

#ifndef _XOPEN_SOURCE
#  define _XOPEN_SOURCE 700
#endif
#ifndef _DEFAULT_SOURCE
#  define _DEFAULT_SOURCE 1
#endif


#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/types.h>
#include <unistd.h>

#ifndef BFS_INTERNAL
#  if defined(BFS_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BFS_INTERNAL static __attribute__((unused))
#    else
#      define BFS_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BFS_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BFS_INTERNAL
#  endif
#endif

static inline bool bfs_is_sep(char c) {
#if defined(_WIN32)
    return c == '/' || c == '\\';
#else
    return c == '/';
#endif
}

static inline void bfs_set_err(int *out_err, int code) {
    if (out_err) *out_err = code;
}

BFS_INTERNAL bfs_file_status_t bfs_statbuf_to_status(const struct stat *sb);
BFS_INTERNAL bool              bfs_path_reserve(bfs_path_t *p, size_t need_cap);

#endif /* BFS_INTERNAL_H_INCLUDED */
/* --- End bfs_internal.h --- */

/* --- Begin bfs_path.c --- */
/*
 * bfs_path.c - Lexical path engine (boost::filesystem::path v4 / C++17)
 */


BFS_API const char *bfs_strerror(int err_code) {
    if (err_code == 0) return "Success";
    return strerror(err_code);
}

BFS_INTERNAL bool bfs_path_reserve(bfs_path_t *p, size_t need_cap) {
    if (!p) return false;
    if (need_cap <= p->cap && p->buf) return true;
    size_t new_cap = p->cap ? p->cap * 2u : 64u;
    while (new_cap < need_cap) new_cap *= 2u;
    char *nb = (char *)realloc(p->buf, new_cap);
    if (!nb) return false;
    p->buf = nb;
    p->cap = new_cap;
    return true;
}

BFS_API void bfs_path_init(bfs_path_t *p) {
    if (!p) return;
    p->buf = NULL;
    p->len = 0;
    p->cap = 0;
}

BFS_API bool bfs_path_assign_n(bfs_path_t *p, const char *data, size_t len) {
    if (!p || (len > 0 && !data)) return false;
    /* Handle aliasing when `data` points inside `p->buf` */
    if (p->buf && data >= p->buf && data <= p->buf + p->len) {
        size_t off = (size_t)(data - p->buf);
        if (off > 0 && len > 0) memmove(p->buf, p->buf + off, len);
        p->buf[len] = '\0';
        p->len = len;
        return true;
    }
    if (!bfs_path_reserve(p, len + 1u)) return false;
    if (len > 0) memcpy(p->buf, data, len);
    p->buf[len] = '\0';
    p->len = len;
    return true;
}

BFS_API bool bfs_path_assign(bfs_path_t *p, const char *cstr) {
    if (!cstr) cstr = "";
    return bfs_path_assign_n(p, cstr, strlen(cstr));
}

BFS_API bool bfs_path_from_n(bfs_path_t *p, const char *data, size_t len) {
    bfs_path_init(p);
    return bfs_path_assign_n(p, data, len);
}

BFS_API bool bfs_path_from(bfs_path_t *p, const char *cstr) {
    bfs_path_init(p);
    return bfs_path_assign(p, cstr);
}

BFS_API bool bfs_path_from_sv(bfs_path_t *p, bfs_sv_t sv) {
    bfs_path_init(p);
    return bfs_path_assign_n(p, sv.data ? sv.data : "", sv.len);
}

BFS_API bool bfs_path_clone(bfs_path_t *dst, const bfs_path_t *src) {
    if (!dst || !src) return false;
    bfs_path_init(dst);
    return bfs_path_assign_n(dst, bfs_path_c_str(src), src->len);
}

BFS_API void bfs_path_clear(bfs_path_t *p) {
    if (!p) return;
    if (p->buf) p->buf[0] = '\0';
    p->len = 0;
}

BFS_API void bfs_path_free(bfs_path_t *p) {
    if (!p) return;
    free(p->buf);
    p->buf = NULL;
    p->len = 0;
    p->cap = 0;
}

BFS_API const char *bfs_path_c_str(const bfs_path_t *p) {
    if (!p || !p->buf) return "";
    return p->buf;
}

BFS_API size_t bfs_path_len(const bfs_path_t *p) {
    return p ? p->len : 0;
}

BFS_API bool bfs_path_empty(const bfs_path_t *p) {
    return !p || p->len == 0;
}

BFS_API char *bfs_sv_strdup(bfs_sv_t sv) {
    char *out = (char *)malloc(sv.len + 1u);
    if (!out) return NULL;
    if (sv.len > 0 && sv.data) memcpy(out, sv.data, sv.len);
    out[sv.len] = '\0';
    return out;
}

BFS_API bool bfs_sv_eq(bfs_sv_t sv, const char *cstr) {
    if (!cstr) cstr = "";
    size_t clen = strlen(cstr);
    if (sv.len != clen) return false;
    return (clen == 0) || (memcmp(sv.data, cstr, clen) == 0);
}

/* -------------------------------------------------------------------------
 * Root / Prefix Parsing Helper
 * On POSIX, root_name is empty ("") and leading '/' (any count) forms
 * root_directory "/".
 * ------------------------------------------------------------------------- */
static void bfs_split_root(const char *s, size_t len, size_t *out_rname_len, size_t *out_rdir_end) {
    size_t rn = 0;
#if defined(_WIN32)
    if (len >= 2u &&
        ((s[0] >= 'a' && s[0] <= 'z') || (s[0] >= 'A' && s[0] <= 'Z')) &&
        s[1] == ':') {
        rn = 2u;
    }
#endif
    size_t rd = rn;
    while (rd < len && bfs_is_sep(s[rd])) {
        rd++;
    }
    *out_rname_len = rn;
    *out_rdir_end = rd;
}

/* -------------------------------------------------------------------------
 * Decomposition
 * ------------------------------------------------------------------------- */
BFS_API bfs_sv_t bfs_path_root_name(const bfs_path_t *p) {
    const char *s = bfs_path_c_str(p);
    size_t len = bfs_path_len(p);
    size_t rn = 0, rd = 0;
    bfs_split_root(s, len, &rn, &rd);
    bfs_sv_t sv = { s, rn };
    return sv;
}

BFS_API bfs_sv_t bfs_path_root_directory(const bfs_path_t *p) {
    const char *s = bfs_path_c_str(p);
    size_t len = bfs_path_len(p);
    size_t rn = 0, rd = 0;
    bfs_split_root(s, len, &rn, &rd);
    bfs_sv_t sv = { s + rn, (rd > rn) ? 1u : 0u };
    return sv;
}

BFS_API bfs_sv_t bfs_path_root_path(const bfs_path_t *p) {
    const char *s = bfs_path_c_str(p);
    size_t len = bfs_path_len(p);
    size_t rn = 0, rd = 0;
    bfs_split_root(s, len, &rn, &rd);
    /* Collapse multiple root slashes "///" to single "/" in root_path view */
    size_t rp_len = (rd > rn) ? (rn + 1u) : rn;
    bfs_sv_t sv = { s, rp_len };
    return sv;
}

BFS_API bfs_sv_t bfs_path_relative_path(const bfs_path_t *p) {
    const char *s = bfs_path_c_str(p);
    size_t len = bfs_path_len(p);
    size_t rn = 0, rd = 0;
    bfs_split_root(s, len, &rn, &rd);
    bfs_sv_t sv = { s + rd, len - rd };
    return sv;
}

BFS_API bfs_sv_t bfs_path_parent_path(const bfs_path_t *p) {
    const char *s = bfs_path_c_str(p);
    size_t len = bfs_path_len(p);
    size_t rn = 0, rd = 0;
    bfs_split_root(s, len, &rn, &rd);

    if (len == rd) {
        /* Path is empty or purely root ("/" or "///") => parent_path is root_path */
        return bfs_path_root_path(p);
    }

    /* Strip trailing filename (or trailing empty element if ends with '/') */
    size_t end = len;
    if (bfs_is_sep(s[end - 1u])) {
        end--; /* Remove the trailing empty element separator */
    } else {
        while (end > rd && !bfs_is_sep(s[end - 1u])) {
            end--;
        }
    }

    /* Strip non-root trailing separators */
    while (end > rd && bfs_is_sep(s[end - 1u])) {
        end--;
    }

    if (end == rd) {
        return bfs_path_root_path(p);
    }
    bfs_sv_t sv = { s, end };
    return sv;
}

BFS_API bfs_sv_t bfs_path_filename(const bfs_path_t *p) {
    const char *s = bfs_path_c_str(p);
    size_t len = bfs_path_len(p);
    size_t rn = 0, rd = 0;
    bfs_split_root(s, len, &rn, &rd);

    if (len == rd) {
        bfs_sv_t empty = { s + len, 0 };
        return empty;
    }
    if (bfs_is_sep(s[len - 1u])) {
        /* Boost v4 / C++17: trailing separator yields empty filename "" */
        bfs_sv_t empty = { s + len, 0 };
        return empty;
    }
    size_t start = len;
    while (start > rd && !bfs_is_sep(s[start - 1u])) {
        start--;
    }
    bfs_sv_t sv = { s + start, len - start };
    return sv;
}

BFS_API bfs_sv_t bfs_path_stem(const bfs_path_t *p) {
    bfs_sv_t fn = bfs_path_filename(p);
    if (fn.len == 0 || bfs_sv_eq(fn, ".") || bfs_sv_eq(fn, "..")) {
        return fn;
    }
    /* Find last '.' after index 0 (so ".hidden" has stem ".hidden" and ext "") */
    for (size_t i = fn.len; i > 1u; --i) {
        if (fn.data[i - 1u] == '.') {
            bfs_sv_t stem = { fn.data, i - 1u };
            return stem;
        }
    }
    return fn;
}

BFS_API bfs_sv_t bfs_path_extension(const bfs_path_t *p) {
    bfs_sv_t fn = bfs_path_filename(p);
    bfs_sv_t empty = { fn.data + fn.len, 0 };
    if (fn.len == 0 || bfs_sv_eq(fn, ".") || bfs_sv_eq(fn, "..")) {
        return empty;
    }
    for (size_t i = fn.len; i > 1u; --i) {
        if (fn.data[i - 1u] == '.') {
            bfs_sv_t ext = { fn.data + (i - 1u), fn.len - (i - 1u) };
            return ext;
        }
    }
    return empty;
}

/* -------------------------------------------------------------------------
 * Queries
 * ------------------------------------------------------------------------- */
BFS_API bool bfs_path_has_root_name(const bfs_path_t *p)      { return bfs_path_root_name(p).len > 0; }
BFS_API bool bfs_path_has_root_directory(const bfs_path_t *p) { return bfs_path_root_directory(p).len > 0; }
BFS_API bool bfs_path_has_root_path(const bfs_path_t *p)      { return bfs_path_root_path(p).len > 0; }
BFS_API bool bfs_path_has_relative_path(const bfs_path_t *p)  { return bfs_path_relative_path(p).len > 0; }
BFS_API bool bfs_path_has_parent_path(const bfs_path_t *p)    { return bfs_path_parent_path(p).len > 0; }
BFS_API bool bfs_path_has_filename(const bfs_path_t *p)       { return bfs_path_filename(p).len > 0; }
BFS_API bool bfs_path_has_stem(const bfs_path_t *p)           { return bfs_path_stem(p).len > 0; }
BFS_API bool bfs_path_has_extension(const bfs_path_t *p)      { return bfs_path_extension(p).len > 0; }

BFS_API bool bfs_path_is_absolute(const bfs_path_t *p) {
#if defined(_WIN32)
    return bfs_path_has_root_name(p) && bfs_path_has_root_directory(p);
#else
    return bfs_path_has_root_directory(p);
#endif
}

BFS_API bool bfs_path_is_relative(const bfs_path_t *p) {
    return !bfs_path_is_absolute(p);
}

/* -------------------------------------------------------------------------
 * Modifiers: append (/=), concat (+=), remove/replace filename & extension
 * ------------------------------------------------------------------------- */
BFS_API bool bfs_path_concat_n(bfs_path_t *p, const char *rhs, size_t rhs_len) {
    if (!p || (rhs_len > 0 && !rhs)) return false;
    if (rhs_len == 0) {
        if (!p->buf) return bfs_path_assign_n(p, "", 0);
        return true;
    }
    /* Copy rhs temporarily if it aliases p->buf */
    char *alias_copy = NULL;
    if (p->buf && rhs >= p->buf && rhs <= p->buf + p->len) {
        alias_copy = (char *)malloc(rhs_len);
        if (!alias_copy) return false;
        memcpy(alias_copy, rhs, rhs_len);
        rhs = alias_copy;
    }
    if (!bfs_path_reserve(p, p->len + rhs_len + 1u)) {
        free(alias_copy);
        return false;
    }
    memcpy(p->buf + p->len, rhs, rhs_len);
    p->len += rhs_len;
    p->buf[p->len] = '\0';
    free(alias_copy);
    return true;
}

BFS_API bool bfs_path_concat(bfs_path_t *p, const char *rhs) {
    if (!rhs) rhs = "";
    return bfs_path_concat_n(p, rhs, strlen(rhs));
}

BFS_API bool bfs_path_append_n(bfs_path_t *p, const char *rhs, size_t rhs_len) {
    if (!p || (rhs_len > 0 && !rhs)) return false;

    /* Check if rhs is absolute (e.g. starts with '/'): replaces *p per Boost v4 / C++17 */
    if (rhs_len > 0 && bfs_is_sep(rhs[0])) {
        return bfs_path_assign_n(p, rhs, rhs_len);
    }

    /* If p is non-empty and does not end in a separator, append '/' first */
    if (p->len > 0 && !bfs_is_sep(p->buf[p->len - 1u])) {
        if (!bfs_path_concat_n(p, "/", 1u)) return false;
    }
    return bfs_path_concat_n(p, rhs, rhs_len);
}

BFS_API bool bfs_path_append(bfs_path_t *p, const char *rhs) {
    if (!rhs) rhs = "";
    return bfs_path_append_n(p, rhs, strlen(rhs));
}

BFS_API void bfs_path_make_preferred(bfs_path_t *p) {
    if (!p || !p->buf) return;
    for (size_t i = 0; i < p->len; ++i) {
        if (bfs_is_sep(p->buf[i])) {
            p->buf[i] = BFS_PREFERRED_SEPARATOR;
        }
    }
}

BFS_API void bfs_path_remove_filename(bfs_path_t *p) {
    if (!p || p->len == 0) return;
    bfs_sv_t fn = bfs_path_filename(p);
    if (fn.len == 0) return;
    p->len -= fn.len;
    p->buf[p->len] = '\0';
}

BFS_API bool bfs_path_replace_filename(bfs_path_t *p, const char *replacement) {
    if (!p) return false;
    bfs_path_remove_filename(p);
    return bfs_path_append(p, replacement ? replacement : "");
}

BFS_API bool bfs_path_replace_extension(bfs_path_t *p, const char *new_extension) {
    if (!p) return false;
    bfs_sv_t ext = bfs_path_extension(p);
    if (ext.len > 0) {
        p->len -= ext.len;
        p->buf[p->len] = '\0';
    }
    if (!new_extension || new_extension[0] == '\0') {
        return true;
    }
    if (new_extension[0] != '.') {
        if (!bfs_path_concat_n(p, ".", 1u)) return false;
    }
    return bfs_path_concat(p, new_extension);
}

/* -------------------------------------------------------------------------
 * Path Element Iterator & Element-wise Comparison
 * ------------------------------------------------------------------------- */
BFS_API bool bfs_path_iter_first(const bfs_path_t *p, bfs_path_iter_t *it) {
    if (!p || !it) return false;
    memset(it, 0, sizeof(*it));
    it->path_data = bfs_path_c_str(p);
    it->path_len = bfs_path_len(p);
    if (it->path_len == 0) return false;

    size_t rn = 0, rd = 0;
    bfs_split_root(it->path_data, it->path_len, &rn, &rd);
    it->root_name_len = rn;
    it->has_root_dir = (rd > rn);

    if (rn > 0) {
        it->current.data = it->path_data;
        it->current.len = rn;
        it->next_pos = rn;
        return true;
    }
    if (it->has_root_dir) {
        it->current.data = "/";
        it->current.len = 1u;
        it->next_pos = rd;
        return true;
    }
    return bfs_path_iter_next(it);
}

BFS_API bool bfs_path_iter_next(bfs_path_iter_t *it) {
    if (!it || !it->path_data) return false;

    /* Emit root_directory right after root_name if applicable */
    if (it->root_name_len > 0 && it->next_pos == it->root_name_len && it->has_root_dir) {
        size_t rd = it->next_pos;
        while (rd < it->path_len && bfs_is_sep(it->path_data[rd])) rd++;
        it->current.data = "/";
        it->current.len = 1u;
        it->next_pos = rd;
        return true;
    }

    if (it->next_pos >= it->path_len) {
        /* Trailing non-root separator yields a final empty element "" in Boost v4 / C++17 */
        size_t rn = 0, rd = 0;
        bfs_split_root(it->path_data, it->path_len, &rn, &rd);
        if (!it->emitted_trailing_empty &&
            it->path_len > rd &&
            bfs_is_sep(it->path_data[it->path_len - 1u])) {
            it->emitted_trailing_empty = true;
            it->current.data = it->path_data + it->path_len;
            it->current.len = 0;
            return true;
        }
        return false;
    }

    size_t start = it->next_pos;
    size_t end = start;
    while (end < it->path_len && !bfs_is_sep(it->path_data[end])) {
        end++;
    }
    it->current.data = it->path_data + start;
    it->current.len = end - start;

    size_t next = end;
    while (next < it->path_len && bfs_is_sep(it->path_data[next])) {
        next++;
    }
    it->next_pos = next;
    return true;
}

BFS_API int bfs_path_compare(const bfs_path_t *a, const bfs_path_t *b) {
    bfs_path_iter_t ia, ib;
    bool ha = bfs_path_iter_first(a, &ia);
    bool hb = bfs_path_iter_first(b, &ib);

    while (ha && hb) {
        size_t min_l = (ia.current.len < ib.current.len) ? ia.current.len : ib.current.len;
        if (min_l > 0) {
            int cmp = memcmp(ia.current.data, ib.current.data, min_l);
            if (cmp != 0) return cmp;
        }
        if (ia.current.len != ib.current.len) {
            return (ia.current.len < ib.current.len) ? -1 : 1;
        }
        ha = bfs_path_iter_next(&ia);
        hb = bfs_path_iter_next(&ib);
    }
    if (!ha && !hb) return 0;
    return ha ? 1 : -1;
}

/* -------------------------------------------------------------------------
 * Lexical Normalization & Relative / Proximate Generation
 * ------------------------------------------------------------------------- */
BFS_API bool bfs_path_lexically_normal(const bfs_path_t *p, bfs_path_t *out) {
    if (!p || !out) return false;
    bfs_path_init(out);

    const char *s = bfs_path_c_str(p);
    size_t len = bfs_path_len(p);
    if (len == 0) {
        return bfs_path_assign_n(out, "", 0);
    }

    size_t rn = 0, rd = 0;
    bfs_split_root(s, len, &rn, &rd);
    bool has_root = (rd > rn);

    bfs_sv_t *stack = NULL;
    size_t top = 0, cap = 0;
    bool trailing_slash = false;

    size_t pos = rd;
    while (pos < len) {
        while (pos < len && bfs_is_sep(s[pos])) pos++;
        if (pos >= len) break;
        size_t end = pos;
        while (end < len && !bfs_is_sep(s[end])) end++;
        bfs_sv_t seg = { s + pos, end - pos };
        pos = end;

        if (bfs_sv_eq(seg, ".")) {
            trailing_slash = true;
        } else if (bfs_sv_eq(seg, "..")) {
            if (top > 0 && !bfs_sv_eq(stack[top - 1u], "..")) {
                top--;
                trailing_slash = true;
            } else if (!has_root) {
                if (top == cap) {
                    size_t ncap = cap ? cap * 2u : 8u;
                    bfs_sv_t *ns = (bfs_sv_t *)realloc(stack, ncap * sizeof(bfs_sv_t));
                    if (!ns) { free(stack); return false; }
                    stack = ns;
                    cap = ncap;
                }
                stack[top++] = seg;
                trailing_slash = false;
            } else {
                /* Drop ".." immediately following root directory */
                trailing_slash = false;
            }
        } else {
            if (top == cap) {
                size_t ncap = cap ? cap * 2u : 8u;
                bfs_sv_t *ns = (bfs_sv_t *)realloc(stack, ncap * sizeof(bfs_sv_t));
                if (!ns) { free(stack); return false; }
                stack = ns;
                cap = ncap;
            }
            stack[top++] = seg;
            trailing_slash = false;
        }
    }

    if (len > rd && bfs_is_sep(s[len - 1u])) {
        trailing_slash = true;
    }
    /* Step 6: if last filename is "..", remove any trailing '/' */
    if (top > 0 && bfs_sv_eq(stack[top - 1u], "..")) {
        trailing_slash = false;
    }

    bool ok = true;
    if (rn > 0) ok = ok && bfs_path_concat_n(out, s, rn);
    if (has_root) ok = ok && bfs_path_concat_n(out, "/", 1u);

    for (size_t i = 0; i < top && ok; ++i) {
        if (i > 0) ok = ok && bfs_path_concat_n(out, "/", 1u);
        ok = ok && bfs_path_concat_n(out, stack[i].data, stack[i].len);
    }

    if (ok && trailing_slash && top > 0) {
        ok = bfs_path_concat_n(out, "/", 1u);
    }
    if (ok && bfs_path_empty(out)) {
        ok = bfs_path_assign(out, ".");
    }

    free(stack);
    if (!ok) {
        bfs_path_free(out);
        return false;
    }
    return true;
}

static bool bfs_collect_elems(const bfs_path_t *p, bfs_sv_t **out_arr, size_t *out_cnt) {
    *out_arr = NULL;
    *out_cnt = 0;
    bfs_path_iter_t it;
    if (!bfs_path_iter_first(p, &it)) return true;

    size_t cap = 8u;
    bfs_sv_t *arr = (bfs_sv_t *)malloc(cap * sizeof(bfs_sv_t));
    if (!arr) return false;
    size_t cnt = 0;

    do {
        if (cnt == cap) {
            cap *= 2u;
            bfs_sv_t *na = (bfs_sv_t *)realloc(arr, cap * sizeof(bfs_sv_t));
            if (!na) { free(arr); return false; }
            arr = na;
        }
        arr[cnt++] = it.current;
    } while (bfs_path_iter_next(&it));

    *out_arr = arr;
    *out_cnt = cnt;
    return true;
}

BFS_API bool bfs_path_lexically_relative(const bfs_path_t *p, const bfs_path_t *base, bfs_path_t *out) {
    if (!p || !base || !out) return false;
    bfs_path_init(out);

    /* Root compatibility checks per C++17 [fs.path.gen] / Boost v4 */
    bfs_sv_t rn_p = bfs_path_root_name(p);
    bfs_sv_t rn_b = bfs_path_root_name(base);
    if (rn_p.len != rn_b.len || (rn_p.len > 0 && memcmp(rn_p.data, rn_b.data, rn_p.len) != 0) ||
        bfs_path_is_absolute(p) != bfs_path_is_absolute(base) ||
        (!bfs_path_has_root_directory(p) && bfs_path_has_root_directory(base))) {
        return bfs_path_assign_n(out, "", 0);
    }

    bfs_sv_t *ep = NULL, *eb = NULL;
    size_t np = 0, nb = 0;
    if (!bfs_collect_elems(p, &ep, &np) || !bfs_collect_elems(base, &eb, &nb)) {
        free(ep);
        free(eb);
        return false;
    }

    /* Find first mismatching element */
    size_t a = 0;
    while (a < np && a < nb) {
        if (ep[a].len != eb[a].len ||
            (ep[a].len > 0 && memcmp(ep[a].data, eb[a].data, ep[a].len) != 0)) {
            break;
        }
        a++;
    }

    if (a == np && a == nb) {
        free(ep);
        free(eb);
        return bfs_path_assign(out, ".");
    }

    /* Count remaining non-dot elements in base */
    int n = 0;
    for (size_t i = a; i < nb; ++i) {
        if (ep && (eb[i].len == 0 || bfs_sv_eq(eb[i], "."))) continue;
        if (bfs_sv_eq(eb[i], "..")) n--;
        else n++;
    }

    if (n == 0 && (a == np || (np - a == 1u && ep[a].len == 0))) {
        free(ep);
        free(eb);
        return bfs_path_assign(out, ".");
    }

    if (n < 0) {
        free(ep);
        free(eb);
        return bfs_path_assign_n(out, "", 0);
    }

    bool ok = bfs_path_assign_n(out, "", 0);
    for (int k = 0; k < n && ok; ++k) {
        ok = bfs_path_append(out, "..");
    }
    for (size_t i = a; i < np && ok; ++i) {
        if (ep[i].len == 0) {
            /* Preserve trailing separator if out is non-empty */
            if (!bfs_path_empty(out) && !bfs_is_sep(out->buf[out->len - 1u])) {
                ok = bfs_path_concat_n(out, "/", 1u);
            }
        } else {
            ok = bfs_path_append_n(out, ep[i].data, ep[i].len);
        }
    }

    free(ep);
    free(eb);
    if (!ok) {
        bfs_path_free(out);
        return false;
    }
    return true;
}

BFS_API bool bfs_path_lexically_proximate(const bfs_path_t *p, const bfs_path_t *base, bfs_path_t *out) {
    if (!bfs_path_lexically_relative(p, base, out)) return false;
    if (!bfs_path_empty(out)) return true;
    bfs_path_free(out);
    return bfs_path_clone(out, p);
}
/* --- End bfs_path.c --- */

/* --- Begin bfs_ops.c --- */
/*
 * bfs_ops.c - OS filesystem operations (boost/filesystem/operations.hpp)
 */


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
/* --- End bfs_ops.c --- */

/* --- Begin bfs_dir.c --- */
/*
 * bfs_dir.c - Directory entries, directory_iterator & recursive_directory_iterator
 *
 * Mirrors Boost.Filesystem <boost/filesystem/directory.hpp> using an explicit
 * heap-allocated directory frame stack and ancestor (dev, ino) symlink-cycle guard.
 */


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
/* --- End bfs_dir.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BFS_IMPLEMENTATION_INCLUDED */
#endif /* BFS_IMPLEMENTATION */
