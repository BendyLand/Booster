/*
 * balgo_internal.h - Internal helpers for pure C Boost.Algorithm port
 */

#ifndef BALGO_INTERNAL_H_INCLUDED
#define BALGO_INTERNAL_H_INCLUDED

#include "balgo.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#ifndef BALGO_INTERNAL
#  if defined(BALGO_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BALGO_INTERNAL static __attribute__((unused))
#    else
#      define BALGO_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BALGO_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BALGO_INTERNAL
#  endif
#endif

static inline const unsigned char *ba_cptr(const void *base, size_t idx, size_t elem_size) {
    return (const unsigned char *)base + (idx * elem_size);
}

static inline unsigned char *ba_ptr(void *base, size_t idx, size_t elem_size) {
    return (unsigned char *)base + (idx * elem_size);
}

static inline bool ba_elem_eq(
    const void *a,
    const void *b,
    size_t      elem_size,
    balgo_eq_fn eq,
    void       *ctx)
{
    if (eq) return eq(a, b, ctx);
    return memcmp(a, b, elem_size) == 0;
}

static inline uint64_t ba_fnv1a(const void *data, size_t len) {
    const unsigned char *p = (const unsigned char *)data;
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < len; ++i) {
        h ^= (uint64_t)p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static inline void ba_swap_bytes(void *a, void *b, size_t elem_size) {
    if (a == b) return;
    unsigned char *pa = (unsigned char *)a;
    unsigned char *pb = (unsigned char *)b;
    unsigned char tmp[64];
    while (elem_size > 0) {
        size_t chunk = (elem_size < sizeof(tmp)) ? elem_size : sizeof(tmp);
        memcpy(tmp, pa, chunk);
        memcpy(pa, pb, chunk);
        memcpy(pb, tmp, chunk);
        pa += chunk;
        pb += chunk;
        elem_size -= chunk;
    }
}

static inline unsigned char ba_ascii_tolower(unsigned char c) {
    return (c >= 'A' && c <= 'Z') ? (unsigned char)(c + ('a' - 'A')) : c;
}

static inline unsigned char ba_ascii_toupper(unsigned char c) {
    return (c >= 'a' && c <= 'z') ? (unsigned char)(c - ('a' - 'A')) : c;
}

static inline bool ba_ascii_isspace(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

#endif /* BALGO_INTERNAL_H_INCLUDED */
