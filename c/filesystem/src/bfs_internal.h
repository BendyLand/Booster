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

#include "bfs.h"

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
