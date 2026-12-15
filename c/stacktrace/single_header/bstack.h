/*
 * single_header/bstack.h - Single-Header Pure C11 Boost.Stacktrace Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -ldl, optionally -rdynamic):
 *     In ONE .c file (before any system headers):
 *       #define BSTACK_IMPLEMENTATION
 *       #include "bstack.h"
 *     In all other files:
 *       #include "bstack.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -ldl):
 *       #define BSTACK_HEADER_ONLY
 *       #include "bstack.h"
 */
#ifdef BSTACK_HEADER_ONLY
#  ifndef BSTACK_STATIC
#    define BSTACK_STATIC
#  endif
#  ifndef BSTACK_IMPLEMENTATION
#    define BSTACK_IMPLEMENTATION
#  endif
#endif

#ifdef BSTACK_IMPLEMENTATION
#  if !defined(_GNU_SOURCE)
#    define _GNU_SOURCE 1
#  endif
#endif

/*
 * bstack.h - Pure C11 (+ POSIX/Linux unwind & dladdr) Port of Boost.Stacktrace
 *
 * Zero-allocation stack backtrace capture, symbol/module resolution,
 * human-readable formatting, and async-signal-safe crash dumping:
 *   1. Allocation-Free Stack Capture (`bstack_trace_t`, up to `BSTACK_MAX_FRAMES`):
 *      - `bstack_capture(out, skip, max_depth)` via Itanium ABI `_Unwind_Backtrace`
 *      - `bstack_size`, `bstack_empty`, `bstack_frame_addr`, `bstack_equal`, `bstack_hash`
 *   2. Frame Symbol & Module Inspection (`bstack_frame_info_t`):
 *      - `bstack_resolve_frame(addr, out)` via `dladdr`
 *   3. Human-Readable Stacktrace Formatting:
 *      - `bstack_frame_to_string` & `bstack_to_string` (`#0 0x... in func+0x... at module`)
 *   4. Async-Signal-Safe Crash Dumping (`boost::stacktrace::safe_dump_to`):
 *      - `bstack_safe_dump_to_fd` & `bstack_safe_dump_to_file` (uses only stack
 *        memory and async-signal-safe `open`/`write`/`close` — zero `malloc`)
 *      - `bstack_read_safe_dump` & `bstack_read_safe_dump_file`
 */

#ifndef BSTACK_H_INCLUDED
#define BSTACK_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BSTACK_API
#  if defined(BSTACK_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BSTACK_API static __attribute__((unused))
#    else
#      define BSTACK_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BSTACK_SHARED_BUILD)
#      define BSTACK_API __declspec(dllexport)
#    elif defined(BSTACK_SHARED)
#      define BSTACK_API __declspec(dllimport)
#    else
#      define BSTACK_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BSTACK_API __attribute__((visibility("default")))
#  else
#    define BSTACK_API
#  endif
#endif

#if defined(__GNUC__) || defined(__clang__)
#  define BSTACK_NOINLINE __attribute__((noinline))
#else
#  define BSTACK_NOINLINE
#endif

/* -------------------------------------------------------------------------
 * Constants & Error Codes
 * ------------------------------------------------------------------------- */
#define BSTACK_MAX_FRAMES 64u
#define BSTACK_DEPTH_ALL  BSTACK_MAX_FRAMES
#define BSTACK_SYM_MAX    256u
#define BSTACK_PATH_MAX   512u
#define BSTACK_DUMP_MAGIC UINT64_C(0x4253544B444D5031) /* "BSTKDMP1" */

typedef enum bstack_err {
    BSTACK_OK = 0,
    BSTACK_ERR_INVALID_ARG,
    BSTACK_ERR_UNRESOLVED,
    BSTACK_ERR_BUFFER_TOO_SMALL,
    BSTACK_ERR_IO,
    BSTACK_ERR_BAD_FORMAT
} bstack_err_t;

BSTACK_API const char *bstack_err_str(bstack_err_t err);

/* -------------------------------------------------------------------------
 * Stacktrace & Resolved Frame Structures
 * ------------------------------------------------------------------------- */
typedef struct bstack_trace {
    const void *frames[BSTACK_MAX_FRAMES];
    size_t      count;
} bstack_trace_t;

typedef struct bstack_frame_info {
    const void *address;
    const void *symbol_base;
    const void *module_base;
    ptrdiff_t   offset_from_symbol;
    char        symbol_name[BSTACK_SYM_MAX];
    char        module_path[BSTACK_PATH_MAX];
    bool        has_symbol;
    bool        has_module;
} bstack_frame_info_t;

/* -------------------------------------------------------------------------
 * 1. Stack Capture & Container Operations
 * ------------------------------------------------------------------------- */
BSTACK_API BSTACK_NOINLINE bstack_err_t bstack_capture(bstack_trace_t *out,
                                                       size_t          skip,
                                                       size_t          max_depth);

BSTACK_API size_t      bstack_size(const bstack_trace_t *tr);
BSTACK_API bool        bstack_empty(const bstack_trace_t *tr);
BSTACK_API const void *bstack_frame_addr(const bstack_trace_t *tr, size_t index);
BSTACK_API bool        bstack_equal(const bstack_trace_t *a, const bstack_trace_t *b);
BSTACK_API uint64_t    bstack_hash(const bstack_trace_t *tr);

/* -------------------------------------------------------------------------
 * 2. Frame Symbol & Module Inspection + String Formatting
 * ------------------------------------------------------------------------- */
BSTACK_API bstack_err_t bstack_resolve_frame(const void *addr, bstack_frame_info_t *out);

BSTACK_API bstack_err_t bstack_frame_to_string(const void *addr,
                                               size_t      index,
                                               char       *buf,
                                               size_t      buf_size,
                                               size_t     *out_written);

BSTACK_API bstack_err_t bstack_to_string(const bstack_trace_t *tr,
                                         char                 *buf,
                                         size_t                buf_size);

/* -------------------------------------------------------------------------
 * 3. Async-Signal-Safe Crash Dumping (`boost::stacktrace::safe_dump_to`)
 * ------------------------------------------------------------------------- */
BSTACK_API BSTACK_NOINLINE size_t bstack_safe_dump_to_fd(int fd, size_t skip);
BSTACK_API BSTACK_NOINLINE size_t bstack_safe_dump_to_file(const char *path, size_t skip);

BSTACK_API bstack_err_t bstack_read_safe_dump(int fd, bstack_trace_t *out);
BSTACK_API bstack_err_t bstack_read_safe_dump_file(const char *path, bstack_trace_t *out);

#ifdef __cplusplus
}
#endif

#endif /* BSTACK_H_INCLUDED */

#ifdef BSTACK_IMPLEMENTATION
#ifndef BSTACK_IMPLEMENTATION_INCLUDED
#define BSTACK_IMPLEMENTATION_INCLUDED

#define BSTACK_AMALGAMATED 1

/* --- Begin bstack_internal.h --- */
/*
 * bstack_internal.h - Internal unwind, dladdr, and safe-dump definitions
 */

#ifndef BSTACK_INTERNAL_H_INCLUDED
#define BSTACK_INTERNAL_H_INCLUDED

#ifndef _GNU_SOURCE
#  define _GNU_SOURCE 1
#endif


#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <unwind.h>

#ifndef BSTACK_INTERNAL
#  if defined(BSTACK_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BSTACK_INTERNAL static __attribute__((unused))
#    else
#      define BSTACK_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BSTACK_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BSTACK_INTERNAL
#  endif
#endif

typedef struct bstack_dump_hdr {
    uint64_t magic;
    uint64_t ptr_size;
    uint64_t count;
} bstack_dump_hdr_t;

BSTACK_INTERNAL BSTACK_NOINLINE void bstack_capture_raw(bstack_trace_t *out,
                                                        size_t          internal_skip,
                                                        size_t          max_depth);

#endif /* BSTACK_INTERNAL_H_INCLUDED */
/* --- End bstack_internal.h --- */

#ifdef __cplusplus
extern "C" {
#endif

/* --- Begin bstack_capture.c --- */
/*
 * bstack_capture.c - Zero-allocation stack backtrace capture via _Unwind_Backtrace
 */


typedef struct bstack_unwind_ctx {
    const void **frames;
    size_t       count;
    size_t       skip_remaining;
    size_t       limit;
} bstack_unwind_ctx_t;

static _Unwind_Reason_Code bstack_unwind_cb(struct _Unwind_Context *uw_ctx, void *arg) {
    bstack_unwind_ctx_t *ctx = (bstack_unwind_ctx_t *)arg;
    int ip_before_insn = 0;
    uintptr_t ip = (uintptr_t)_Unwind_GetIPInfo(uw_ctx, &ip_before_insn);
    if (ip == 0u) {
        return _URC_END_OF_STACK;
    }
    if (!ip_before_insn && ip > 1u) {
        /*
         * Normal `call` frames push the return address (one byte past the call
         * instruction). Subtract 1 so `dladdr` resolves the calling function
         * even for noreturn tail calls at the end of a function body.
         * Signal trampoline frames set `ip_before_insn = 1` and keep exact IP.
         */
        ip -= 1u;
    }

    if (ctx->skip_remaining > 0u) {
        ctx->skip_remaining--;
        return _URC_NO_REASON;
    }

    if (ctx->count < ctx->limit) {
        ctx->frames[ctx->count++] = (const void *)ip;
    }
    if (ctx->count >= ctx->limit) {
        return _URC_END_OF_STACK;
    }
    return _URC_NO_REASON;
}

BSTACK_INTERNAL BSTACK_NOINLINE void bstack_capture_raw(bstack_trace_t *out,
                                                        size_t          internal_skip,
                                                        size_t          max_depth) {
    out->count = 0u;
    size_t cap = max_depth;
    if (cap > BSTACK_MAX_FRAMES) {
        cap = BSTACK_MAX_FRAMES;
    }
    if (cap == 0u) {
        return;
    }

    bstack_unwind_ctx_t ctx;
    ctx.frames         = out->frames;
    ctx.count          = 0u;
    ctx.skip_remaining = internal_skip;
    ctx.limit          = cap;

    (void)_Unwind_Backtrace(bstack_unwind_cb, &ctx);
    out->count = ctx.count;
}

BSTACK_API BSTACK_NOINLINE bstack_err_t bstack_capture(bstack_trace_t *out,
                                                       size_t          skip,
                                                       size_t          max_depth) {
    if (!out) {
        return BSTACK_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    /* Skip `bstack_capture_raw` and `bstack_capture` itself (`skip + 2`) */
    bstack_capture_raw(out, skip + 2u, max_depth);
    volatile size_t bstack_tail_guard = out->count;
    (void)bstack_tail_guard;
    return BSTACK_OK;
}

BSTACK_API size_t bstack_size(const bstack_trace_t *tr) {
    return tr ? tr->count : 0u;
}

BSTACK_API bool bstack_empty(const bstack_trace_t *tr) {
    return !tr || tr->count == 0u;
}

BSTACK_API const void *bstack_frame_addr(const bstack_trace_t *tr, size_t index) {
    if (!tr || index >= tr->count || index >= BSTACK_MAX_FRAMES) {
        return NULL;
    }
    return tr->frames[index];
}

BSTACK_API bool bstack_equal(const bstack_trace_t *a, const bstack_trace_t *b) {
    if (a == b) {
        return true;
    }
    if (!a || !b || a->count != b->count) {
        return false;
    }
    for (size_t i = 0u; i < a->count; ++i) {
        if (a->frames[i] != b->frames[i]) {
            return false;
        }
    }
    return true;
}

BSTACK_API uint64_t bstack_hash(const bstack_trace_t *tr) {
    uint64_t h = UINT64_C(14695981039346656037);
    if (!tr) {
        return h;
    }
    for (size_t i = 0u; i < tr->count && i < BSTACK_MAX_FRAMES; ++i) {
        uintptr_t v = (uintptr_t)tr->frames[i];
        for (size_t b = 0u; b < sizeof(v); ++b) {
            uint8_t byte = (uint8_t)((v >> (b * 8u)) & 0xFFu);
            h ^= (uint64_t)byte;
            h *= UINT64_C(1099511628211);
        }
    }
    return h;
}

BSTACK_API const char *bstack_err_str(bstack_err_t err) {
    switch (err) {
        case BSTACK_OK:                   return "ok";
        case BSTACK_ERR_INVALID_ARG:      return "invalid argument";
        case BSTACK_ERR_UNRESOLVED:       return "frame address could not be resolved";
        case BSTACK_ERR_BUFFER_TOO_SMALL: return "output buffer too small";
        case BSTACK_ERR_IO:               return "input/output error";
        case BSTACK_ERR_BAD_FORMAT:       return "corrupt or incompatible stacktrace dump";
        default:                          return "error";
    }
}
/* --- End bstack_capture.c --- */

/* --- Begin bstack_resolve.c --- */
/*
 * bstack_resolve.c - Frame symbol/module lookup via dladdr and text formatting
 */


static void bstack_copy_trunc(char *dst, size_t dst_cap, const char *src) {
    if (!dst || dst_cap == 0u) {
        return;
    }
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t len = strlen(src);
    if (len >= dst_cap) {
        len = dst_cap - 1u;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

BSTACK_API bstack_err_t bstack_resolve_frame(const void *addr, bstack_frame_info_t *out) {
    if (!out) {
        return BSTACK_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    out->address = addr;
    if (!addr) {
        return BSTACK_ERR_INVALID_ARG;
    }

    Dl_info info;
    memset(&info, 0, sizeof(info));
    if (dladdr(addr, &info) == 0) {
        return BSTACK_ERR_UNRESOLVED;
    }

    out->module_base = info.dli_fbase;
    if (info.dli_fname != NULL && info.dli_fname[0] != '\0') {
        bstack_copy_trunc(out->module_path, sizeof(out->module_path), info.dli_fname);
        out->has_module = true;
    }

    out->symbol_base = info.dli_saddr;
    if (info.dli_sname != NULL && info.dli_sname[0] != '\0') {
        bstack_copy_trunc(out->symbol_name, sizeof(out->symbol_name), info.dli_sname);
        out->has_symbol = true;
        if (info.dli_saddr != NULL) {
            out->offset_from_symbol =
                (ptrdiff_t)((const uint8_t *)addr - (const uint8_t *)info.dli_saddr);
        }
    }

    return (out->has_module || out->has_symbol) ? BSTACK_OK : BSTACK_ERR_UNRESOLVED;
}

BSTACK_API bstack_err_t bstack_frame_to_string(const void *addr,
                                               size_t      index,
                                               char       *buf,
                                               size_t      buf_size,
                                               size_t     *out_written) {
    if (!buf || buf_size == 0u) {
        return BSTACK_ERR_INVALID_ARG;
    }

    bstack_frame_info_t info;
    (void)bstack_resolve_frame(addr, &info);

    uintptr_t uaddr = (uintptr_t)addr;
    int       n     = 0;

    if (info.has_symbol && info.has_module) {
        unsigned long long off = (info.offset_from_symbol >= 0)
                                     ? (unsigned long long)info.offset_from_symbol
                                     : 0ULL;
        n = snprintf(buf,
                     buf_size,
                     "#%zu 0x%" PRIxPTR " in %s+0x%llx at %s",
                     index,
                     uaddr,
                     info.symbol_name,
                     off,
                     info.module_path);
    } else if (info.has_module) {
        n = snprintf(buf,
                     buf_size,
                     "#%zu 0x%" PRIxPTR " in <unknown> at %s",
                     index,
                     uaddr,
                     info.module_path);
    } else {
        n = snprintf(buf, buf_size, "#%zu 0x%" PRIxPTR " in <unknown>", index, uaddr);
    }

    if (n < 0) {
        buf[0] = '\0';
        if (out_written) *out_written = 0u;
        return BSTACK_ERR_IO;
    }
    if ((size_t)n >= buf_size) {
        if (out_written) *out_written = buf_size - 1u;
        return BSTACK_ERR_BUFFER_TOO_SMALL;
    }
    if (out_written) {
        *out_written = (size_t)n;
    }
    return BSTACK_OK;
}

BSTACK_API bstack_err_t bstack_to_string(const bstack_trace_t *tr,
                                         char                 *buf,
                                         size_t                buf_size) {
    if (!tr || !buf || buf_size == 0u) {
        return BSTACK_ERR_INVALID_ARG;
    }
    buf[0] = '\0';
    if (tr->count == 0u) {
        return BSTACK_OK;
    }

    size_t pos   = 0u;
    size_t limit = (tr->count <= BSTACK_MAX_FRAMES) ? tr->count : BSTACK_MAX_FRAMES;

    for (size_t i = 0u; i < limit; ++i) {
        size_t      rem     = buf_size - pos;
        size_t      written = 0u;
        bstack_err_t err    = bstack_frame_to_string(tr->frames[i], i, buf + pos, rem, &written);
        pos += written;
        if (err != BSTACK_OK) {
            return err;
        }
        if (pos + 1u >= buf_size) {
            buf[buf_size - 1u] = '\0';
            return BSTACK_ERR_BUFFER_TOO_SMALL;
        }
        buf[pos++] = '\n';
        buf[pos]   = '\0';
    }
    return BSTACK_OK;
}
/* --- End bstack_resolve.c --- */

/* --- Begin bstack_safedump.c --- */
/*
 * bstack_safedump.c - Async-signal-safe binary stacktrace dump & reader
 */


/* Async-signal-safe full write loop (uses only POSIX `write`) */
static bool bstack_write_all_safe(int fd, const void *data, size_t len) {
    const uint8_t *p   = (const uint8_t *)data;
    size_t         off = 0u;
    while (off < len) {
        ssize_t w = write(fd, p + off, len - off);
        if (w < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (w == 0) {
            return false;
        }
        off += (size_t)w;
    }
    return true;
}

static bool bstack_read_all(int fd, void *data, size_t len) {
    uint8_t *p   = (uint8_t *)data;
    size_t   off = 0u;
    while (off < len) {
        ssize_t r = read(fd, p + off, len - off);
        if (r < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (r == 0) {
            return false;
        }
        off += (size_t)r;
    }
    return true;
}

static size_t bstack_dump_trace_to_fd(int fd, const bstack_trace_t *tr) {
    bstack_dump_hdr_t hdr;
    hdr.magic    = BSTACK_DUMP_MAGIC;
    hdr.ptr_size = (uint64_t)sizeof(const void *);
    hdr.count    = (uint64_t)tr->count;

    if (!bstack_write_all_safe(fd, &hdr, sizeof(hdr))) {
        return 0u;
    }
    if (tr->count > 0u) {
        size_t payload_bytes = tr->count * sizeof(const void *);
        if (!bstack_write_all_safe(fd, tr->frames, payload_bytes)) {
            return 0u;
        }
    }
    return tr->count;
}

BSTACK_API BSTACK_NOINLINE size_t bstack_safe_dump_to_fd(int fd, size_t skip) {
    if (fd < 0) {
        return 0u;
    }
    int saved_errno = errno;

    bstack_trace_t tr;
    memset(&tr, 0, sizeof(tr));
    /* Skip `bstack_capture_raw` and `bstack_safe_dump_to_fd` (`skip + 2`) */
    bstack_capture_raw(&tr, skip + 2u, BSTACK_MAX_FRAMES);

    size_t dumped = bstack_dump_trace_to_fd(fd, &tr);
    errno = saved_errno;
    return dumped;
}

BSTACK_API BSTACK_NOINLINE size_t bstack_safe_dump_to_file(const char *path, size_t skip) {
    if (!path || path[0] == '\0') {
        return 0u;
    }
    int saved_errno = errno;

    bstack_trace_t tr;
    memset(&tr, 0, sizeof(tr));
    /* Skip `bstack_capture_raw` and `bstack_safe_dump_to_file` (`skip + 2`) */
    bstack_capture_raw(&tr, skip + 2u, BSTACK_MAX_FRAMES);

    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) {
        errno = saved_errno;
        return 0u;
    }
    size_t dumped = bstack_dump_trace_to_fd(fd, &tr);
    (void)close(fd);
    errno = saved_errno;
    return dumped;
}

BSTACK_API bstack_err_t bstack_read_safe_dump(int fd, bstack_trace_t *out) {
    if (fd < 0 || !out) {
        return BSTACK_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

    bstack_dump_hdr_t hdr;
    if (!bstack_read_all(fd, &hdr, sizeof(hdr))) {
        return BSTACK_ERR_IO;
    }
    if (hdr.magic != BSTACK_DUMP_MAGIC ||
        hdr.ptr_size != (uint64_t)sizeof(const void *) ||
        hdr.count > (uint64_t)BSTACK_MAX_FRAMES) {
        return BSTACK_ERR_BAD_FORMAT;
    }

    size_t count = (size_t)hdr.count;
    if (count > 0u) {
        if (!bstack_read_all(fd, out->frames, count * sizeof(const void *))) {
            memset(out, 0, sizeof(*out));
            return BSTACK_ERR_IO;
        }
    }
    out->count = count;
    return BSTACK_OK;
}

BSTACK_API bstack_err_t bstack_read_safe_dump_file(const char *path, bstack_trace_t *out) {
    if (!path || path[0] == '\0' || !out) {
        return BSTACK_ERR_INVALID_ARG;
    }
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        memset(out, 0, sizeof(*out));
        return BSTACK_ERR_IO;
    }
    bstack_err_t err = bstack_read_safe_dump(fd, out);
    (void)close(fd);
    return err;
}
/* --- End bstack_safedump.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BSTACK_IMPLEMENTATION_INCLUDED */
#endif /* BSTACK_IMPLEMENTATION */
