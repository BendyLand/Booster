/*
 * btest_internal.h - Internal memory, buffer-builder, and jump helpers for `btest`
 */

#ifndef BTEST_INTERNAL_H_INCLUDED
#define BTEST_INTERNAL_H_INCLUDED

#if !defined(_XOPEN_SOURCE) && !defined(_GNU_SOURCE) && !defined(_DEFAULT_SOURCE)
#  define _XOPEN_SOURCE 700
#endif

#include "btest.h"

#include <ctype.h>
#include <float.h>
#include <inttypes.h>
#include <math.h>
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef BTEST_INTERNAL
#  if defined(BTEST_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BTEST_INTERNAL static __attribute__((unused))
#    else
#      define BTEST_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BTEST_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BTEST_INTERNAL
#  endif
#endif

#define BTEST_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)
#define BTEST_DEFAULT_SEED  0x9E3779B97F4A7C15ULL

/* Detect whether POSIX `sigaction` + `sigaltstack` + `sigsetjmp` are visible */
#if defined(SA_ONSTACK) && defined(SA_NODEFER)
#  define BTEST_HAVE_POSIX_SIGACTION 1
#else
#  define BTEST_HAVE_POSIX_SIGACTION 0
#endif

typedef struct btest_jmp_frame {
#if BTEST_HAVE_POSIX_SIGACTION
    sigjmp_buf env;
#else
    jmp_buf    env;
#endif
} btest_jmp_frame_t;

static inline btest_alloc_t *btest_resolve_alloc(btest_alloc_t *a) {
    return a ? a : btest_default_alloc();
}

static inline void *btest_alloc_mem(btest_alloc_t *a, size_t bytes) {
    btest_alloc_t *ra = btest_resolve_alloc(a);
    if (bytes == 0) bytes = 1u;
    return ra->alloc_fn(bytes, BTEST_DEFAULT_ALIGN, ra->ctx);
}

static inline void btest_free_mem(btest_alloc_t *a, void *ptr, size_t bytes) {
    btest_alloc_t *ra;
    if (!ptr) return;
    ra = btest_resolve_alloc(a);
    if (bytes == 0) bytes = 1u;
    ra->free_fn(ptr, bytes, BTEST_DEFAULT_ALIGN, ra->ctx);
}

static inline char *btest_strdup_alloc(btest_alloc_t *a, const char *s) {
    size_t n;
    char *copy;
    if (!s) return NULL;
    n = strlen(s);
    copy = (char *)btest_alloc_mem(a, n + 1u);
    if (!copy) return NULL;
    memcpy(copy, s, n + 1u);
    return copy;
}

static inline void btest_strfree_alloc(btest_alloc_t *a, char *s) {
    if (!s) return;
    btest_free_mem(a, s, strlen(s) + 1u);
}

/* -------------------------------------------------------------------------
 * Dynamic String Builder (`btest_sbuf_t`) backed by `btest_alloc_t`
 * ------------------------------------------------------------------------- */
typedef struct btest_sbuf {
    btest_alloc_t *alloc;
    char          *data;
    size_t         len;
    size_t         cap;
    bool           oom;
} btest_sbuf_t;

static inline void btest_sbuf_init(btest_sbuf_t *sb, btest_alloc_t *a) {
    sb->alloc = btest_resolve_alloc(a);
    sb->data  = NULL;
    sb->len   = 0;
    sb->cap   = 0;
    sb->oom   = false;
}

static inline void btest_sbuf_destroy(btest_sbuf_t *sb) {
    if (sb->data) {
        btest_free_mem(sb->alloc, sb->data, sb->cap);
    }
    sb->data = NULL;
    sb->len  = 0;
    sb->cap  = 0;
}

static inline bool btest_sbuf_reserve(btest_sbuf_t *sb, size_t needed) {
    size_t ncap;
    char *nd;
    if (sb->oom) return false;
    if (needed <= sb->cap) return true;
    ncap = (sb->cap == 0) ? 128u : sb->cap;
    while (ncap < needed) {
        if (ncap > (SIZE_MAX / 2u)) {
            ncap = needed;
            break;
        }
        ncap *= 2u;
    }
    nd = (char *)btest_alloc_mem(sb->alloc, ncap);
    if (!nd) {
        sb->oom = true;
        return false;
    }
    if (sb->data && sb->len > 0) {
        memcpy(nd, sb->data, sb->len);
    }
    nd[sb->len] = '\0';
    if (sb->data) {
        btest_free_mem(sb->alloc, sb->data, sb->cap);
    }
    sb->data = nd;
    sb->cap  = ncap;
    return true;
}

static inline void btest_sbuf_append_n(btest_sbuf_t *sb, const char *s, size_t n) {
    if (n == 0 || sb->oom) return;
    if (!btest_sbuf_reserve(sb, sb->len + n + 1u)) return;
    memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
}

static inline void btest_sbuf_append_str(btest_sbuf_t *sb, const char *s) {
    if (!s) return;
    btest_sbuf_append_n(sb, s, strlen(s));
}

static inline void btest_sbuf_append_char(btest_sbuf_t *sb, char c) {
    btest_sbuf_append_n(sb, &c, 1u);
}

BTEST_INTERNAL void        btest_sbuf_printf(btest_sbuf_t *sb, const char *fmt, ...);
BTEST_INTERNAL btest_err_t btest_sbuf_emit(
    const btest_sbuf_t *sb,
    FILE               *opt_stream,
    char               *opt_buf,
    size_t              buf_cap,
    size_t             *opt_out_len);

/* Cross-TU failure recorder & REQUIRE unwinder implemented in `btest_runner.c` */
BTEST_INTERNAL void btest_record_check_pass(btest_ctx_t *ctx);
BTEST_INTERNAL void btest_record_failure(
    btest_ctx_t *ctx,
    const char  *file,
    int          line,
    bool         is_fatal,
    int          signal_num,
    const char  *expr,
    const char  *detail);
BTEST_INTERNAL void btest_abort_case_now(btest_ctx_t *ctx);

#ifdef __cplusplus
}
#endif

#endif /* BTEST_INTERNAL_H_INCLUDED */
