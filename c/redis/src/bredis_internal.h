/*
 * bredis_internal.h - Internal helpers for pure C11 Boost.Redis port
 */

#ifndef BREDIS_INTERNAL_H_INCLUDED
#define BREDIS_INTERNAL_H_INCLUDED

#include "bredis.h"
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef BREDIS_INTERNAL
#  if defined(BREDIS_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BREDIS_INTERNAL static __attribute__((unused))
#    else
#      define BREDIS_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BREDIS_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BREDIS_INTERNAL
#  endif
#endif

#define BREDIS_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

#define BREDIS_DEF_MAX_DEPTH          64u
#define BREDIS_DEF_MAX_BULK_BYTES     (64u * 1024u * 1024u)
#define BREDIS_DEF_MAX_LINE_BYTES     (64u * 1024u)
#define BREDIS_DEF_MAX_ARRAY_ELEMENTS (1024u * 1024u)

static inline bredis_alloc_t *bredis_resolve_alloc(bredis_alloc_t *a) {
    return a ? a : bredis_default_alloc();
}

static inline void *bredis_mem_alloc(bredis_alloc_t *a, size_t bytes) {
    if (bytes == 0u) bytes = 1u;
    return a->alloc_fn(bytes, BREDIS_DEFAULT_ALIGN, a->ctx);
}

static inline void bredis_mem_free(bredis_alloc_t *a, void *ptr, size_t bytes) {
    if (!ptr) return;
    if (bytes == 0u) bytes = 1u;
    a->free_fn(ptr, bytes, BREDIS_DEFAULT_ALIGN, a->ctx);
}

static inline bool bredis_buf_reserve(
    bredis_alloc_t *a,
    char          **buf,
    size_t          len,
    size_t         *cap,
    size_t          need) {
    if (need <= *cap) return true;
    size_t new_cap = (*cap == 0u) ? 64u : *cap;
    while (new_cap < need) {
        if (new_cap > (SIZE_MAX / 2u)) {
            new_cap = need;
            break;
        }
        new_cap *= 2u;
    }
    char *nb = (char *)bredis_mem_alloc(a, new_cap);
    if (!nb) return false;
    if (*buf && len > 0u) {
        memcpy(nb, *buf, len);
    }
    if (*buf) {
        bredis_mem_free(a, *buf, *cap);
    }
    *buf = nb;
    *cap = new_cap;
    return true;
}

BREDIS_INTERNAL void bredis_node_destroy_contents(bredis_node_t *node, bredis_alloc_t *a);

#endif /* BREDIS_INTERNAL_H_INCLUDED */
