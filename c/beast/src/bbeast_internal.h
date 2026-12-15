/*
 * bbeast_internal.h - Internal helpers for pure C11 Boost.Beast port
 */

#ifndef BBEAST_INTERNAL_H_INCLUDED
#define BBEAST_INTERNAL_H_INCLUDED

#include "bbeast.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef BBEAST_INTERNAL
#  if defined(BBEAST_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BBEAST_INTERNAL static __attribute__((unused))
#    else
#      define BBEAST_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BBEAST_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BBEAST_INTERNAL
#  endif
#endif

#define BBEAST_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

static inline bbeast_alloc_t *bb_resolve_alloc(bbeast_alloc_t *a) {
    return a ? a : bbeast_default_alloc();
}

static inline void *bb_alloc(bbeast_alloc_t *a, size_t bytes) {
    if (bytes == 0) bytes = 1u;
    return a->alloc_fn(bytes, BBEAST_DEFAULT_ALIGN, a->ctx);
}

static inline void bb_free(bbeast_alloc_t *a, void *ptr, size_t bytes) {
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    a->free_fn(ptr, bytes, BBEAST_DEFAULT_ALIGN, a->ctx);
}

static inline bool bb_ieq_n(const char *a, size_t alen, const char *b, size_t blen) {
    if (alen != blen) return false;
    for (size_t i = 0; i < alen; ++i) {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return false;
    }
    return true;
}

/* Check if comma-separated HTTP token header (e.g. `Upgrade, keep-alive`) contains `token` case-insensitively */
static inline bool bb_header_has_token(const char *val, size_t val_len, const char *token) {
    if (!val || !token) return false;
    size_t tlen = strlen(token);
    size_t i = 0;
    while (i < val_len) {
        while (i < val_len && (val[i] == ' ' || val[i] == '\t' || val[i] == ',')) i++;
        size_t start = i;
        while (i < val_len && val[i] != ',' && val[i] != ';') i++;
        size_t end = i;
        while (end > start && (val[end - 1u] == ' ' || val[end - 1u] == '\t')) end--;
        if (bb_ieq_n(val + start, end - start, token, tlen)) return true;
        while (i < val_len && val[i] != ',') i++;
    }
    return false;
}

BBEAST_INTERNAL bool bbeast_priv_push_header_list(
    bbeast_alloc_t   *a,
    bbeast_header_t **list,
    size_t           *cnt,
    size_t           *cap,
    const char       *name,
    size_t            name_len,
    const char       *val,
    size_t            val_len);

BBEAST_INTERNAL bool bbeast_priv_validate_utf8(const uint8_t *data, size_t len);

#endif /* BBEAST_INTERNAL_H_INCLUDED */
