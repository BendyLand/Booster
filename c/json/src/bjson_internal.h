/*
 * bjson_internal.h - Internal helpers for pure C11 Boost.JSON port
 */

#ifndef BJSON_INTERNAL_H_INCLUDED
#define BJSON_INTERNAL_H_INCLUDED

#include "bjson.h"
#include <ctype.h>
#include <errno.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#ifndef BJSON_INTERNAL
#  if defined(BJSON_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BJSON_INTERNAL static __attribute__((unused))
#    else
#      define BJSON_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BJSON_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BJSON_INTERNAL
#  endif
#endif

#define BJSON_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)
#define BJSON_OBJ_HASH_THRESHOLD 8u
#define BJSON_BUCKET_EMPTY       SIZE_MAX

static inline bjson_alloc_t *bj_resolve_alloc(bjson_alloc_t *a) {
    return a ? a : bjson_default_alloc();
}

static inline void *bj_alloc(bjson_alloc_t *a, size_t bytes, size_t align) {
    if (bytes == 0) bytes = 1u;
    if (align == 0) align = BJSON_DEFAULT_ALIGN;
    return a->alloc_fn(bytes, align, a->ctx);
}

static inline void bj_free(bjson_alloc_t *a, void *ptr, size_t bytes, size_t align) {
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    if (align == 0) align = BJSON_DEFAULT_ALIGN;
    a->free_fn(ptr, bytes, align, a->ctx);
}

/* Fast 64-bit FNV-1a + SplitMix64 avalanche for object key hash indexing */
static inline uint64_t bj_hash_str(const char *s, size_t len) {
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < len; ++i) {
        h ^= (uint8_t)s[i];
        h *= 1099511628211ULL;
    }
    h ^= h >> 30u;
    h *= 0xbf58476d1ce4e5b9ULL;
    h ^= h >> 27u;
    h *= 0x94d049bb133111ebULL;
    h ^= h >> 31u;
    return h;
}

/* Internal string helpers (`bjson_string_t`) */
BJSON_INTERNAL bool bjson_priv_str_init_n(bjson_alloc_t *a, bjson_string_t *s, const char *src, size_t len);
BJSON_INTERNAL void bjson_priv_str_destroy(bjson_alloc_t *a, bjson_string_t *s);

/* Internal error formatter */
BJSON_INTERNAL void bjson_priv_set_error(
    bjson_error_t   *err,
    bjson_err_code_t code,
    size_t           offset,
    size_t           line,
    size_t           col,
    const char      *fmt,
    ...);

#endif /* BJSON_INTERNAL_H_INCLUDED */
