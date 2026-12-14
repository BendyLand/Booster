/*
 * blf_internal.h - Internal helpers for pure C11 Boost.Lockfree + Circular_Buffer port
 */

#ifndef BLF_INTERNAL_H_INCLUDED
#define BLF_INTERNAL_H_INCLUDED

#include "blf.h"
#include <stdlib.h>
#include <string.h>

#ifndef BLF_INTERNAL
#  if defined(BLF_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BLF_INTERNAL static __attribute__((unused))
#    else
#      define BLF_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BLF_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BLF_INTERNAL
#  endif
#endif

#define BLF_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

static inline blf_alloc_t *blf_resolve_alloc(blf_alloc_t *a) {
    return a ? a : blf_default_alloc();
}

static inline void *blf_alloc(blf_alloc_t *a, size_t bytes, size_t align) {
    if (bytes == 0) bytes = 1u;
    if (align < BLF_DEFAULT_ALIGN) align = BLF_DEFAULT_ALIGN;
    return a->alloc_fn(bytes, align, a->ctx);
}

static inline void blf_free(blf_alloc_t *a, void *ptr, size_t bytes, size_t align) {
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    if (align < BLF_DEFAULT_ALIGN) align = BLF_DEFAULT_ALIGN;
    a->free_fn(ptr, bytes, align, a->ctx);
}

static inline size_t blf_next_pow2(size_t n) {
    size_t p = 2u;
    while (p < n) p <<= 1u;
    return p;
}

static inline bool blf_is_pow2(size_t n) {
    return n >= 2u && (n & (n - 1u)) == 0;
}

#endif /* BLF_INTERNAL_H_INCLUDED */
