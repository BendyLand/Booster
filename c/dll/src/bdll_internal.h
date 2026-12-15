/*
 * bdll_internal.h - Internal POSIX/Linux dlfcn helpers for Boost.DLL C11 port
 */

#ifndef BDLL_INTERNAL_H_INCLUDED
#define BDLL_INTERNAL_H_INCLUDED

#ifndef _GNU_SOURCE
#  define _GNU_SOURCE 1
#endif

#include "bdll.h"

#include <dlfcn.h>
#include <errno.h>
#include <limits.h>
#include <link.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef BDLL_INTERNAL
#  if defined(BDLL_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BDLL_INTERNAL static __attribute__((unused))
#    else
#      define BDLL_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BDLL_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BDLL_INTERNAL
#  endif
#endif

_Static_assert(sizeof(void (*)(void)) == sizeof(void *),
               "POSIX dlsym requires function pointer size == object pointer size");

BDLL_INTERNAL void       bdll_set_error(bdll_shared_lib_t *lib, const char *msg);
BDLL_INTERNAL bdll_err_t bdll_copy_path(const char *src, char *buf, size_t buf_size);
BDLL_INTERNAL bdll_err_t bdll_canonicalize_path(const char *raw_path, char *buf, size_t buf_size);
BDLL_INTERNAL void       bdll_resolve_handle_location(void *handle,
                                                      const char *fallback_path,
                                                      char *out_buf,
                                                      size_t out_size);

#endif /* BDLL_INTERNAL_H_INCLUDED */
