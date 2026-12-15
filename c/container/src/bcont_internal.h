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

#define BCONT_PRIV_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

static inline size_t bc_align_up(size_t n, size_t align) {
    if (align < sizeof(void *)) align = sizeof(void *);
    /* Round non-power-of-two alignments up conservatively if ever passed */
    if ((align & (align - 1u)) != 0) {
        size_t p = sizeof(void *);
        while (p < align) p <<= 1u;
        align = p;
    }
    return (n + (align - 1u)) & ~(align - 1u);
}

static inline size_t bc_align_ptr(size_t n) {
    return bc_align_up(n, BCONT_PRIV_DEFAULT_ALIGN);
}

static inline bcont_alloc_t *bc_resolve_alloc(bcont_alloc_t *a) {
    return a ? a : bcont_default_alloc();
}

static inline void *bc_alloc_aligned(bcont_alloc_t *a, size_t bytes, size_t align) {
    if (bytes == 0) bytes = 1u;
    if (align == 0) align = BCONT_PRIV_DEFAULT_ALIGN;
    return a->alloc_fn(bytes, align, a->ctx);
}

static inline void *bc_alloc(bcont_alloc_t *a, size_t bytes) {
    return bc_alloc_aligned(a, bytes, BCONT_PRIV_DEFAULT_ALIGN);
}

static inline void bc_free_aligned(bcont_alloc_t *a, void *ptr, size_t bytes, size_t align) {
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    if (align == 0) align = BCONT_PRIV_DEFAULT_ALIGN;
    a->free_fn(ptr, bytes, align, a->ctx);
}

static inline void bc_free(bcont_alloc_t *a, void *ptr, size_t bytes) {
    bc_free_aligned(a, ptr, bytes, BCONT_PRIV_DEFAULT_ALIGN);
}

#endif /* BCONT_INTERNAL_H_INCLUDED */
