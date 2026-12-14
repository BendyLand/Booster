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
