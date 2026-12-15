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
