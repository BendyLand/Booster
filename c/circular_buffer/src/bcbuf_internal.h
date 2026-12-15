/*
 * bcbuf_internal.h - Internal allocator, overflow, and mmap helpers
 */

#ifndef BCBUF_INTERNAL_H_INCLUDED
#define BCBUF_INTERNAL_H_INCLUDED

#ifndef _GNU_SOURCE
#  define _GNU_SOURCE 1
#endif

#include "bcbuf.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#ifndef BCBUF_INTERNAL
#  if defined(BCBUF_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BCBUF_INTERNAL static __attribute__((unused))
#    else
#      define BCBUF_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BCBUF_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BCBUF_INTERNAL
#  endif
#endif

#define BCBUF_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

static inline bcbuf_alloc_t *bcbuf_resolve_alloc(bcbuf_alloc_t *a) {
    return a ? a : bcbuf_default_alloc();
}

static inline void *bcbuf_mem_alloc(bcbuf_alloc_t *a, size_t bytes) {
    if (bytes == 0u) {
        bytes = 1u;
    }
    return a->alloc_fn(bytes, BCBUF_DEFAULT_ALIGN, a->ctx);
}

static inline void bcbuf_mem_free(bcbuf_alloc_t *a, void *ptr, size_t bytes) {
    if (!ptr) {
        return;
    }
    if (bytes == 0u) {
        bytes = 1u;
    }
    a->free_fn(ptr, bytes, BCBUF_DEFAULT_ALIGN, a->ctx);
}

static inline bool bcbuf_mul_overflow(size_t a, size_t b, size_t *out) {
    if (a != 0u && b > SIZE_MAX / a) {
        return true;
    }
    *out = a * b;
    return false;
}

#endif /* BCBUF_INTERNAL_H_INCLUDED */
