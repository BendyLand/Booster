/*
 * burl_internal.h - Internal definitions for Boost.URL C port
 */

#ifndef BURL_INTERNAL_H_INCLUDED
#define BURL_INTERNAL_H_INCLUDED

#include "burl.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#ifndef BURL_INTERNAL
#  if defined(BURL_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BURL_INTERNAL static __attribute__((unused))
#    else
#      define BURL_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BURL_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BURL_INTERNAL
#  endif
#endif

#define BURL_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

static inline burl_alloc_t *bu_url_resolve_alloc(burl_alloc_t *a) {
    return a ? a : burl_default_alloc();
}

static inline void *bu_url_alloc(burl_alloc_t *a, size_t bytes) {
    if (bytes == 0) bytes = 1u;
    return a->alloc_fn(bytes, BURL_DEFAULT_ALIGN, a->ctx);
}

static inline void bu_url_free(burl_alloc_t *a, void *ptr, size_t bytes) {
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    a->free_fn(ptr, bytes, BURL_DEFAULT_ALIGN, a->ctx);
}

#endif /* BURL_INTERNAL_H_INCLUDED */
