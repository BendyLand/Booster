/*
 * bcont_internal.h - Internal allocator & memory helpers for c/container
 */

#ifndef BCONT_INTERNAL_H_INCLUDED
#define BCONT_INTERNAL_H_INCLUDED

#include "bcont.h"
#include <stdlib.h>
#include <string.h>

#ifndef BCONT_INTERNAL
#  if defined(BCONT_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BCONT_INTERNAL static __attribute__((unused))
#    else
#      define BCONT_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BCONT_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BCONT_INTERNAL
#  endif
#endif

static inline size_t bc_align_ptr(size_t n) {
    const size_t a = sizeof(void *) > 8u ? sizeof(void *) : 8u;
    return (n + (a - 1u)) & ~(a - 1u);
}

static inline bcont_alloc_t *bc_resolve_alloc(bcont_alloc_t *a) {
    return a ? a : bcont_default_alloc();
}

static inline void *bc_alloc(bcont_alloc_t *a, size_t bytes) {
    if (bytes == 0) bytes = 1u;
    return a->alloc_fn(bytes, a->ctx);
}

static inline void bc_free(bcont_alloc_t *a, void *ptr, size_t bytes) {
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    a->free_fn(ptr, bytes, a->ctx);
}

#endif /* BCONT_INTERNAL_H_INCLUDED */
