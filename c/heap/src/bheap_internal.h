/*
 * bheap_internal.h - Internal alignment, overflow, and allocator helpers
 */

#ifndef BHEAP_INTERNAL_H_INCLUDED
#define BHEAP_INTERNAL_H_INCLUDED

#include "bheap.h"

#include <stdlib.h>
#include <string.h>

#ifndef BHEAP_INTERNAL
#  if defined(BHEAP_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BHEAP_INTERNAL static __attribute__((unused))
#    else
#      define BHEAP_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BHEAP_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BHEAP_INTERNAL
#  endif
#endif

#define BHEAP_DEFAULT_ALIGN 16u

#define BHEAP_PAIR_PAYLOAD_OFFSET \
    ((sizeof(bheap_pair_node_t) + (BHEAP_DEFAULT_ALIGN - 1u)) & ~(size_t)(BHEAP_DEFAULT_ALIGN - 1u))

static inline bheap_alloc_t *bheap_resolve_alloc(bheap_alloc_t *a) {
    return a ? a : bheap_default_alloc();
}

static inline void *bheap_mem_alloc(bheap_alloc_t *a, size_t bytes) {
    if (bytes == 0u) {
        bytes = 1u;
    }
    return a->alloc_fn(bytes, BHEAP_DEFAULT_ALIGN, a->ctx);
}

static inline void bheap_mem_free(bheap_alloc_t *a, void *ptr, size_t bytes) {
    if (!ptr) {
        return;
    }
    if (bytes == 0u) {
        bytes = 1u;
    }
    a->free_fn(ptr, bytes, BHEAP_DEFAULT_ALIGN, a->ctx);
}

static inline bool bheap_mul_overflow(size_t a, size_t b, size_t *out) {
    if (a != 0u && b > SIZE_MAX / a) {
        return true;
    }
    *out = a * b;
    return false;
}

#endif /* BHEAP_INTERNAL_H_INCLUDED */
