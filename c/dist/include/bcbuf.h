/*
 * single_header/bcbuf.h - Single-Header Pure C11 Boost.Circular_Buffer Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file (before any system headers):
 *       #define BCBUF_IMPLEMENTATION
 *       #include "bcbuf.h"
 *     In all other files:
 *       #include "bcbuf.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BCBUF_HEADER_ONLY
 *       #include "bcbuf.h"
 */
#ifdef BCBUF_HEADER_ONLY
#  ifndef BCBUF_STATIC
#    define BCBUF_STATIC
#  endif
#  ifndef BCBUF_IMPLEMENTATION
#    define BCBUF_IMPLEMENTATION
#  endif
#endif

#ifdef BCBUF_IMPLEMENTATION
#  if !defined(_GNU_SOURCE)
#    define _GNU_SOURCE 1
#  endif
#endif

/*
 * bcbuf.h - Pure C11 (+ Linux/POSIX mmap) Port of Boost.Circular_Buffer
 *
 * Combines two complementary ring buffer abstractions:
 *   1. `bcbuf_ring_t` (`boost::circular_buffer<T>`):
 *      Generic typed fixed-capacity overwriting ring buffer backed by
 *      `booster_alloc_t`, supporting `push_back` (overwrites front when full),
 *      `push_front` (overwrites back when full), `pop_back`, `pop_front`,
 *      random-access `at`, `front`, `back`, `array_one`/`array_two` contiguous
 *      span views, `is_linearized`, zero-allocation O(N) in-place `linearize`,
 *      `rotate`, `set_capacity`, and `rset_capacity`.
 *   2. `bcbuf_vring_t` (Virtual-Memory Mirrored Byte Ring):
 *      Page-granularity byte ring backed by `memfd_create` (with `/dev/shm`
 *      fallback) mapped twice back-to-back into a contiguous `2 * capacity`
 *      virtual address reservation (`MAP_ANONYMOUS` + two `MAP_SHARED | MAP_FIXED`
 *      views), exposing zero-copy contiguous `write_ptr` and `read_ptr` slices
 *      even across physical wrap-around boundaries.
 */

#ifndef BCBUF_H_INCLUDED
#define BCBUF_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BCBUF_API
#  if defined(BCBUF_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BCBUF_API static __attribute__((unused))
#    else
#      define BCBUF_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BCBUF_SHARED_BUILD)
#      define BCBUF_API __declspec(dllexport)
#    elif defined(BCBUF_SHARED)
#      define BCBUF_API __declspec(dllimport)
#    else
#      define BCBUF_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BCBUF_API __attribute__((visibility("default")))
#  else
#    define BCBUF_API
#  endif
#endif

/* -------------------------------------------------------------------------
 * Shared Zero-Dependency Allocator Callback Struct (`booster_alloc_t`)
 * ------------------------------------------------------------------------- */
#ifndef BOOSTER_ALLOC_T_DEFINED
#define BOOSTER_ALLOC_T_DEFINED
typedef struct booster_alloc {
    void *(*alloc_fn)(size_t bytes, size_t align, void *ctx);
    void  (*free_fn)(void *ptr, size_t bytes, size_t align, void *ctx);
    void *ctx;
} booster_alloc_t;
#endif

typedef booster_alloc_t bcbuf_alloc_t;

BCBUF_API bcbuf_alloc_t *bcbuf_default_alloc(void);

/* -------------------------------------------------------------------------
 * Error Codes
 * ------------------------------------------------------------------------- */
typedef enum bcbuf_err {
    BCBUF_OK = 0,
    BCBUF_ERR_INVALID_ARG,
    BCBUF_ERR_OOM,
    BCBUF_ERR_EMPTY,
    BCBUF_ERR_OUT_OF_RANGE,
    BCBUF_ERR_OVERFLOW,
    BCBUF_ERR_MMAP
} bcbuf_err_t;

BCBUF_API const char *bcbuf_err_str(bcbuf_err_t err);

/* =========================================================================
 * Part A: Generic Typed Overwriting Ring Buffer (`boost::circular_buffer`)
 * ========================================================================= */
typedef struct bcbuf_span {
    void  *ptr;
    size_t count;
} bcbuf_span_t;

typedef struct bcbuf_const_span {
    const void *ptr;
    size_t      count;
} bcbuf_const_span_t;

typedef struct bcbuf_ring {
    uint8_t       *buf;
    size_t         elem_size;
    size_t         capacity;
    size_t         size;
    size_t         head;
    bcbuf_alloc_t *alloc;
} bcbuf_ring_t;

BCBUF_API bcbuf_err_t bcbuf_ring_init(bcbuf_ring_t  *cb,
                                      size_t         capacity,
                                      size_t         elem_size,
                                      bcbuf_alloc_t *alloc);
BCBUF_API void        bcbuf_ring_destroy(bcbuf_ring_t *cb);
BCBUF_API void        bcbuf_ring_clear(bcbuf_ring_t *cb);

BCBUF_API size_t bcbuf_ring_size(const bcbuf_ring_t *cb);
BCBUF_API size_t bcbuf_ring_capacity(const bcbuf_ring_t *cb);
BCBUF_API size_t bcbuf_ring_reserve(const bcbuf_ring_t *cb);
BCBUF_API bool   bcbuf_ring_empty(const bcbuf_ring_t *cb);
BCBUF_API bool   bcbuf_ring_full(const bcbuf_ring_t *cb);

/* Overwriting push: overwrites front on `push_back` when full, back on `push_front` when full */
BCBUF_API bcbuf_err_t bcbuf_ring_push_back(bcbuf_ring_t *cb, const void *elem);
BCBUF_API bcbuf_err_t bcbuf_ring_push_front(bcbuf_ring_t *cb, const void *elem);

/* Removal (`out_elem` is optional and may be NULL) */
BCBUF_API bcbuf_err_t bcbuf_ring_pop_back(bcbuf_ring_t *cb, void *out_elem);
BCBUF_API bcbuf_err_t bcbuf_ring_pop_front(bcbuf_ring_t *cb, void *out_elem);

/* Random & endpoint element access */
BCBUF_API void       *bcbuf_ring_at(bcbuf_ring_t *cb, size_t index);
BCBUF_API const void *bcbuf_ring_at_const(const bcbuf_ring_t *cb, size_t index);
BCBUF_API void       *bcbuf_ring_front(bcbuf_ring_t *cb);
BCBUF_API const void *bcbuf_ring_front_const(const bcbuf_ring_t *cb);
BCBUF_API void       *bcbuf_ring_back(bcbuf_ring_t *cb);
BCBUF_API const void *bcbuf_ring_back_const(const bcbuf_ring_t *cb);

/* Contiguous array views (`boost::circular_buffer::array_one` / `array_two`) */
BCBUF_API bcbuf_span_t       bcbuf_ring_array_one(bcbuf_ring_t *cb);
BCBUF_API bcbuf_const_span_t bcbuf_ring_array_one_const(const bcbuf_ring_t *cb);
BCBUF_API bcbuf_span_t       bcbuf_ring_array_two(bcbuf_ring_t *cb);
BCBUF_API bcbuf_const_span_t bcbuf_ring_array_two_const(const bcbuf_ring_t *cb);

/* Linearization, rotation, & dynamic capacity adjustment */
BCBUF_API bool        bcbuf_ring_is_linearized(const bcbuf_ring_t *cb);
BCBUF_API void       *bcbuf_ring_linearize(bcbuf_ring_t *cb);
BCBUF_API bcbuf_err_t bcbuf_ring_rotate(bcbuf_ring_t *cb, size_t new_front_index);
BCBUF_API bcbuf_err_t bcbuf_ring_set_capacity(bcbuf_ring_t *cb, size_t new_capacity);
BCBUF_API bcbuf_err_t bcbuf_ring_rset_capacity(bcbuf_ring_t *cb, size_t new_capacity);

/* =========================================================================
 * Part B: Virtual-Memory Mirrored Byte Ring (`bcbuf_vring_t`)
 * ========================================================================= */
typedef struct bcbuf_vring {
    uint8_t *base;
    size_t   capacity;
    size_t   head;
    size_t   size;
    int      fd;
} bcbuf_vring_t;

BCBUF_API size_t      bcbuf_vring_page_size(void);
BCBUF_API bcbuf_err_t bcbuf_vring_init(bcbuf_vring_t *vr, size_t min_capacity);
BCBUF_API void        bcbuf_vring_destroy(bcbuf_vring_t *vr);
BCBUF_API void        bcbuf_vring_clear(bcbuf_vring_t *vr);

BCBUF_API size_t bcbuf_vring_capacity(const bcbuf_vring_t *vr);
BCBUF_API size_t bcbuf_vring_readable_bytes(const bcbuf_vring_t *vr);
BCBUF_API size_t bcbuf_vring_writable_bytes(const bcbuf_vring_t *vr);
BCBUF_API bool   bcbuf_vring_empty(const bcbuf_vring_t *vr);
BCBUF_API bool   bcbuf_vring_full(const bcbuf_vring_t *vr);

/* Zero-copy contiguous virtual slices (always contiguous across wrap-around) */
BCBUF_API uint8_t       *bcbuf_vring_write_ptr(bcbuf_vring_t *vr);
BCBUF_API bcbuf_err_t    bcbuf_vring_commit_write(bcbuf_vring_t *vr, size_t n);
BCBUF_API const uint8_t *bcbuf_vring_read_ptr(const bcbuf_vring_t *vr);
BCBUF_API bcbuf_err_t    bcbuf_vring_consume_read(bcbuf_vring_t *vr, size_t n);

/* Convenience single-memcpy read/write/peek helpers */
BCBUF_API size_t bcbuf_vring_write(bcbuf_vring_t *vr, const void *data, size_t len);
BCBUF_API size_t bcbuf_vring_read(bcbuf_vring_t *vr, void *out, size_t len);
BCBUF_API size_t bcbuf_vring_peek(const bcbuf_vring_t *vr, void *out, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* BCBUF_H_INCLUDED */

#ifdef BCBUF_IMPLEMENTATION
#ifndef BCBUF_IMPLEMENTATION_INCLUDED
#define BCBUF_IMPLEMENTATION_INCLUDED

#define BCBUF_AMALGAMATED 1

/* --- Begin bcbuf_internal.h --- */
/*
 * bcbuf_internal.h - Internal allocator, overflow, and mmap helpers
 */

#ifndef BCBUF_INTERNAL_H_INCLUDED
#define BCBUF_INTERNAL_H_INCLUDED

#ifndef _GNU_SOURCE
#  define _GNU_SOURCE 1
#endif


#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#ifndef BCBUF_INTERNAL
#  if defined(BCBUF_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BCBUF_INTERNAL static __attribute__((unused))
#    else
#      define BCBUF_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BCBUF_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BCBUF_INTERNAL
#  endif
#endif

#define BCBUF_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

static inline bcbuf_alloc_t *bcbuf_resolve_alloc(bcbuf_alloc_t *a) {
    return a ? a : bcbuf_default_alloc();
}

static inline void *bcbuf_mem_alloc(bcbuf_alloc_t *a, size_t bytes) {
    if (bytes == 0u) {
        bytes = 1u;
    }
    return a->alloc_fn(bytes, BCBUF_DEFAULT_ALIGN, a->ctx);
}

static inline void bcbuf_mem_free(bcbuf_alloc_t *a, void *ptr, size_t bytes) {
    if (!ptr) {
        return;
    }
    if (bytes == 0u) {
        bytes = 1u;
    }
    a->free_fn(ptr, bytes, BCBUF_DEFAULT_ALIGN, a->ctx);
}

static inline bool bcbuf_mul_overflow(size_t a, size_t b, size_t *out) {
    if (a != 0u && b > SIZE_MAX / a) {
        return true;
    }
    *out = a * b;
    return false;
}

#endif /* BCBUF_INTERNAL_H_INCLUDED */
/* --- End bcbuf_internal.h --- */

#ifdef __cplusplus
extern "C" {
#endif

/* --- Begin bcbuf_ring.c --- */
/*
 * bcbuf_ring.c - Generic typed fixed-capacity overwriting Boost.Circular_Buffer
 */


/* -------------------------------------------------------------------------
 * Default Allocator & Error Strings
 * ------------------------------------------------------------------------- */
static void *bcbuf_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0u) {
        bytes = 1u;
    }
    if (align <= 16u) {
        return malloc(bytes);
    }
    if ((align & (align - 1u)) != 0u) {
        size_t p = 16u;
        while (p < align) {
            p <<= 1u;
        }
        align = p;
    }
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) {
        return NULL;
    }
    uintptr_t start   = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    return (void *)aligned;
}

static void bcbuf_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) {
        return;
    }
    if (align <= 16u) {
        free(ptr);
    } else {
        free(((void **)ptr)[-1]);
    }
}

static bcbuf_alloc_t g_bcbuf_default_alloc = {
    bcbuf_default_alloc_fn,
    bcbuf_default_free_fn,
    NULL
};

BCBUF_API bcbuf_alloc_t *bcbuf_default_alloc(void) {
    return &g_bcbuf_default_alloc;
}

BCBUF_API const char *bcbuf_err_str(bcbuf_err_t err) {
    switch (err) {
        case BCBUF_OK:               return "ok";
        case BCBUF_ERR_INVALID_ARG:  return "invalid argument";
        case BCBUF_ERR_OOM:          return "out of memory";
        case BCBUF_ERR_EMPTY:        return "circular buffer is empty";
        case BCBUF_ERR_OUT_OF_RANGE: return "index out of range";
        case BCBUF_ERR_OVERFLOW:     return "byte count exceeds available ring window";
        case BCBUF_ERR_MMAP:         return "virtual memory ring mapping failed";
        default:                     return "error";
    }
}

/* -------------------------------------------------------------------------
 * Internal Helpers for Element Indexing & Zero-Alloc In-Place Rotation
 * ------------------------------------------------------------------------- */
static inline size_t bcbuf_phys_index(const bcbuf_ring_t *cb, size_t logical_idx) {
    size_t rem = cb->capacity - cb->head;
    if (logical_idx < rem) {
        return cb->head + logical_idx;
    }
    return logical_idx - rem;
}

static inline uint8_t *bcbuf_slot_ptr(const bcbuf_ring_t *cb, size_t phys_idx) {
    return cb->buf + phys_idx * cb->elem_size;
}

static void bcbuf_swap_elem_bytes(uint8_t *a, uint8_t *b, size_t elem_size) {
    uint8_t tmp[64];
    size_t  off = 0u;
    while (off < elem_size) {
        size_t chunk = elem_size - off;
        if (chunk > sizeof(tmp)) {
            chunk = sizeof(tmp);
        }
        memcpy(tmp, a + off, chunk);
        memcpy(a + off, b + off, chunk);
        memcpy(b + off, tmp, chunk);
        off += chunk;
    }
}

static void bcbuf_reverse_range(uint8_t *base, size_t lo, size_t hi, size_t elem_size) {
    if (hi <= lo + 1u) {
        return;
    }
    size_t i = lo;
    size_t j = hi - 1u;
    while (i < j) {
        bcbuf_swap_elem_bytes(base + i * elem_size, base + j * elem_size, elem_size);
        i++;
        j--;
    }
}

static void bcbuf_rotate_array_left(uint8_t *base, size_t count, size_t shift, size_t elem_size) {
    if (count <= 1u || shift == 0u || shift >= count) {
        return;
    }
    bcbuf_reverse_range(base, 0u, shift, elem_size);
    bcbuf_reverse_range(base, shift, count, elem_size);
    bcbuf_reverse_range(base, 0u, count, elem_size);
}

/* -------------------------------------------------------------------------
 * Lifecycle & Capacity Queries
 * ------------------------------------------------------------------------- */
BCBUF_API bcbuf_err_t bcbuf_ring_init(bcbuf_ring_t  *cb,
                                      size_t         capacity,
                                      size_t         elem_size,
                                      bcbuf_alloc_t *alloc) {
    if (!cb || elem_size == 0u) {
        return BCBUF_ERR_INVALID_ARG;
    }
    size_t total_bytes = 0u;
    if (bcbuf_mul_overflow(capacity, elem_size, &total_bytes)) {
        return BCBUF_ERR_OVERFLOW;
    }

    memset(cb, 0, sizeof(*cb));
    cb->elem_size = elem_size;
    cb->capacity  = capacity;
    cb->alloc     = bcbuf_resolve_alloc(alloc);

    if (capacity > 0u) {
        cb->buf = (uint8_t *)bcbuf_mem_alloc(cb->alloc, total_bytes);
        if (!cb->buf) {
            memset(cb, 0, sizeof(*cb));
            return BCBUF_ERR_OOM;
        }
    }
    return BCBUF_OK;
}

BCBUF_API void bcbuf_ring_destroy(bcbuf_ring_t *cb) {
    if (!cb) {
        return;
    }
    if (cb->buf && cb->alloc) {
        bcbuf_mem_free(cb->alloc, cb->buf, cb->capacity * cb->elem_size);
    }
    memset(cb, 0, sizeof(*cb));
}

BCBUF_API void bcbuf_ring_clear(bcbuf_ring_t *cb) {
    if (!cb) {
        return;
    }
    cb->head = 0u;
    cb->size = 0u;
}

BCBUF_API size_t bcbuf_ring_size(const bcbuf_ring_t *cb) {
    return cb ? cb->size : 0u;
}

BCBUF_API size_t bcbuf_ring_capacity(const bcbuf_ring_t *cb) {
    return cb ? cb->capacity : 0u;
}

BCBUF_API size_t bcbuf_ring_reserve(const bcbuf_ring_t *cb) {
    return cb ? (cb->capacity - cb->size) : 0u;
}

BCBUF_API bool bcbuf_ring_empty(const bcbuf_ring_t *cb) {
    return !cb || cb->size == 0u;
}

BCBUF_API bool bcbuf_ring_full(const bcbuf_ring_t *cb) {
    return !cb || cb->size == cb->capacity;
}

/* -------------------------------------------------------------------------
 * Overwriting Push & Pop Operations
 * ------------------------------------------------------------------------- */
BCBUF_API bcbuf_err_t bcbuf_ring_push_back(bcbuf_ring_t *cb, const void *elem) {
    if (!cb || !elem || cb->elem_size == 0u) {
        return BCBUF_ERR_INVALID_ARG;
    }
    if (cb->capacity == 0u) {
        /* Matches boost::circular_buffer(0): push_back is a no-op */
        return BCBUF_OK;
    }
    if (cb->size < cb->capacity) {
        size_t tail = bcbuf_phys_index(cb, cb->size);
        memcpy(bcbuf_slot_ptr(cb, tail), elem, cb->elem_size);
        cb->size++;
    } else {
        /* Buffer full: overwrite front element and advance head */
        memcpy(bcbuf_slot_ptr(cb, cb->head), elem, cb->elem_size);
        cb->head++;
        if (cb->head == cb->capacity) {
            cb->head = 0u;
        }
    }
    return BCBUF_OK;
}

BCBUF_API bcbuf_err_t bcbuf_ring_push_front(bcbuf_ring_t *cb, const void *elem) {
    if (!cb || !elem || cb->elem_size == 0u) {
        return BCBUF_ERR_INVALID_ARG;
    }
    if (cb->capacity == 0u) {
        return BCBUF_OK;
    }
    cb->head = (cb->head == 0u) ? (cb->capacity - 1u) : (cb->head - 1u);
    memcpy(bcbuf_slot_ptr(cb, cb->head), elem, cb->elem_size);
    if (cb->size < cb->capacity) {
        cb->size++;
    }
    return BCBUF_OK;
}

BCBUF_API bcbuf_err_t bcbuf_ring_pop_front(bcbuf_ring_t *cb, void *out_elem) {
    if (!cb) {
        return BCBUF_ERR_INVALID_ARG;
    }
    if (cb->size == 0u) {
        return BCBUF_ERR_EMPTY;
    }
    if (out_elem) {
        memcpy(out_elem, bcbuf_slot_ptr(cb, cb->head), cb->elem_size);
    }
    cb->head++;
    if (cb->head == cb->capacity) {
        cb->head = 0u;
    }
    cb->size--;
    if (cb->size == 0u) {
        cb->head = 0u;
    }
    return BCBUF_OK;
}

BCBUF_API bcbuf_err_t bcbuf_ring_pop_back(bcbuf_ring_t *cb, void *out_elem) {
    if (!cb) {
        return BCBUF_ERR_INVALID_ARG;
    }
    if (cb->size == 0u) {
        return BCBUF_ERR_EMPTY;
    }
    size_t back_phys = bcbuf_phys_index(cb, cb->size - 1u);
    if (out_elem) {
        memcpy(out_elem, bcbuf_slot_ptr(cb, back_phys), cb->elem_size);
    }
    cb->size--;
    if (cb->size == 0u) {
        cb->head = 0u;
    }
    return BCBUF_OK;
}

/* -------------------------------------------------------------------------
 * Element & Contiguous Span Accessors
 * ------------------------------------------------------------------------- */
BCBUF_API void *bcbuf_ring_at(bcbuf_ring_t *cb, size_t index) {
    if (!cb || index >= cb->size) {
        return NULL;
    }
    return bcbuf_slot_ptr(cb, bcbuf_phys_index(cb, index));
}

BCBUF_API const void *bcbuf_ring_at_const(const bcbuf_ring_t *cb, size_t index) {
    if (!cb || index >= cb->size) {
        return NULL;
    }
    return bcbuf_slot_ptr(cb, bcbuf_phys_index(cb, index));
}

BCBUF_API void *bcbuf_ring_front(bcbuf_ring_t *cb) {
    if (!cb || cb->size == 0u) {
        return NULL;
    }
    return bcbuf_slot_ptr(cb, cb->head);
}

BCBUF_API const void *bcbuf_ring_front_const(const bcbuf_ring_t *cb) {
    if (!cb || cb->size == 0u) {
        return NULL;
    }
    return bcbuf_slot_ptr(cb, cb->head);
}

BCBUF_API void *bcbuf_ring_back(bcbuf_ring_t *cb) {
    if (!cb || cb->size == 0u) {
        return NULL;
    }
    return bcbuf_slot_ptr(cb, bcbuf_phys_index(cb, cb->size - 1u));
}

BCBUF_API const void *bcbuf_ring_back_const(const bcbuf_ring_t *cb) {
    if (!cb || cb->size == 0u) {
        return NULL;
    }
    return bcbuf_slot_ptr(cb, bcbuf_phys_index(cb, cb->size - 1u));
}

BCBUF_API bcbuf_span_t bcbuf_ring_array_one(bcbuf_ring_t *cb) {
    bcbuf_span_t s = { NULL, 0u };
    if (!cb || cb->size == 0u) {
        return s;
    }
    size_t unsplit = cb->capacity - cb->head;
    s.ptr   = bcbuf_slot_ptr(cb, cb->head);
    s.count = (cb->size < unsplit) ? cb->size : unsplit;
    return s;
}

BCBUF_API bcbuf_const_span_t bcbuf_ring_array_one_const(const bcbuf_ring_t *cb) {
    bcbuf_const_span_t s = { NULL, 0u };
    if (!cb || cb->size == 0u) {
        return s;
    }
    size_t unsplit = cb->capacity - cb->head;
    s.ptr   = bcbuf_slot_ptr(cb, cb->head);
    s.count = (cb->size < unsplit) ? cb->size : unsplit;
    return s;
}

BCBUF_API bcbuf_span_t bcbuf_ring_array_two(bcbuf_ring_t *cb) {
    bcbuf_span_t s = { NULL, 0u };
    if (!cb || cb->size == 0u) {
        return s;
    }
    size_t unsplit = cb->capacity - cb->head;
    if (cb->size > unsplit) {
        s.ptr   = cb->buf;
        s.count = cb->size - unsplit;
    }
    return s;
}

BCBUF_API bcbuf_const_span_t bcbuf_ring_array_two_const(const bcbuf_ring_t *cb) {
    bcbuf_const_span_t s = { NULL, 0u };
    if (!cb || cb->size == 0u) {
        return s;
    }
    size_t unsplit = cb->capacity - cb->head;
    if (cb->size > unsplit) {
        s.ptr   = cb->buf;
        s.count = cb->size - unsplit;
    }
    return s;
}

/* -------------------------------------------------------------------------
 * Linearization, Rotation, & Capacity Resizing
 * ------------------------------------------------------------------------- */
BCBUF_API bool bcbuf_ring_is_linearized(const bcbuf_ring_t *cb) {
    if (!cb) {
        return true;
    }
    return cb->size == 0u || (cb->head + cb->size <= cb->capacity);
}

BCBUF_API void *bcbuf_ring_linearize(bcbuf_ring_t *cb) {
    if (!cb || cb->size == 0u) {
        if (cb) {
            cb->head = 0u;
        }
        return NULL;
    }
    if (cb->head == 0u) {
        return cb->buf;
    }
    if (cb->head + cb->size <= cb->capacity) {
        memmove(cb->buf, bcbuf_slot_ptr(cb, cb->head), cb->size * cb->elem_size);
        cb->head = 0u;
        return cb->buf;
    }
    /* Wrapped across physical boundary: rotate full physical buffer left by `head` */
    bcbuf_rotate_array_left(cb->buf, cb->capacity, cb->head, cb->elem_size);
    cb->head = 0u;
    return cb->buf;
}

BCBUF_API bcbuf_err_t bcbuf_ring_rotate(bcbuf_ring_t *cb, size_t new_front_index) {
    if (!cb) {
        return BCBUF_ERR_INVALID_ARG;
    }
    if (new_front_index > cb->size) {
        return BCBUF_ERR_OUT_OF_RANGE;
    }
    if (cb->size <= 1u || new_front_index == 0u || new_front_index == cb->size) {
        return BCBUF_OK;
    }
    if (cb->size == cb->capacity) {
        /* O(1) rotation when buffer is full */
        cb->head = bcbuf_phys_index(cb, new_front_index);
        return BCBUF_OK;
    }
    (void)bcbuf_ring_linearize(cb);
    bcbuf_rotate_array_left(cb->buf, cb->size, new_front_index, cb->elem_size);
    return BCBUF_OK;
}

static bcbuf_err_t bcbuf_ring_resize_impl(bcbuf_ring_t *cb, size_t new_capacity, bool keep_back) {
    if (!cb || cb->elem_size == 0u) {
        return BCBUF_ERR_INVALID_ARG;
    }
    if (new_capacity == cb->capacity) {
        return BCBUF_OK;
    }

    size_t new_bytes = 0u;
    if (bcbuf_mul_overflow(new_capacity, cb->elem_size, &new_bytes)) {
        return BCBUF_ERR_OVERFLOW;
    }

    uint8_t *new_buf = NULL;
    if (new_capacity > 0u) {
        new_buf = (uint8_t *)bcbuf_mem_alloc(cb->alloc, new_bytes);
        if (!new_buf) {
            return BCBUF_ERR_OOM;
        }
    }

    size_t keep_count = (cb->size < new_capacity) ? cb->size : new_capacity;
    size_t start_logical = (keep_back && cb->size > keep_count)
                               ? (cb->size - keep_count)
                               : 0u;

    for (size_t i = 0u; i < keep_count; ++i) {
        size_t phys = bcbuf_phys_index(cb, start_logical + i);
        memcpy(new_buf + i * cb->elem_size, bcbuf_slot_ptr(cb, phys), cb->elem_size);
    }

    if (cb->buf) {
        bcbuf_mem_free(cb->alloc, cb->buf, cb->capacity * cb->elem_size);
    }
    cb->buf      = new_buf;
    cb->capacity = new_capacity;
    cb->size     = keep_count;
    cb->head     = 0u;
    return BCBUF_OK;
}

BCBUF_API bcbuf_err_t bcbuf_ring_set_capacity(bcbuf_ring_t *cb, size_t new_capacity) {
    return bcbuf_ring_resize_impl(cb, new_capacity, false);
}

BCBUF_API bcbuf_err_t bcbuf_ring_rset_capacity(bcbuf_ring_t *cb, size_t new_capacity) {
    return bcbuf_ring_resize_impl(cb, new_capacity, true);
}
/* --- End bcbuf_ring.c --- */

/* --- Begin bcbuf_vring.c --- */
/*
 * bcbuf_vring.c - Virtual-memory double-mapped mirrored byte ring buffer
 */


static unsigned int g_bcbuf_shm_seq = 0u;

BCBUF_API size_t bcbuf_vring_page_size(void) {
    long ps = sysconf(_SC_PAGESIZE);
    return (ps > 0) ? (size_t)ps : 4096u;
}

static int bcbuf_create_backing_fd(void) {
    int fd = -1;
#if defined(__linux__)
    fd = memfd_create("bcbuf_vring", MFD_CLOEXEC);
    if (fd >= 0) {
        return fd;
    }
#endif
    /* Fallback to unlinked POSIX shared-memory file in /dev/shm or /tmp */
    const char *dirs[2] = { "/dev/shm", "/tmp" };
    pid_t       pid     = getpid();
    for (size_t d = 0u; d < 2u; ++d) {
        for (unsigned int attempt = 0u; attempt < 16u; ++attempt) {
            char         path[128];
            unsigned int seq = ++g_bcbuf_shm_seq;
            (void)snprintf(path,
                           sizeof(path),
                           "%s/bcbuf_vring_%d_%u_%u",
                           dirs[d],
                           (int)pid,
                           seq,
                           attempt);
            fd = open(path, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
            if (fd >= 0) {
                (void)unlink(path);
                return fd;
            }
        }
    }
    return -1;
}

BCBUF_API bcbuf_err_t bcbuf_vring_init(bcbuf_vring_t *vr, size_t min_capacity) {
    if (!vr) {
        return BCBUF_ERR_INVALID_ARG;
    }
    memset(vr, 0, sizeof(*vr));
    vr->fd = -1;

    size_t page_sz = bcbuf_vring_page_size();
    size_t req     = (min_capacity == 0u) ? page_sz : min_capacity;

    /* Round `req` up to an exact multiple of `page_sz` */
    size_t rem = req % page_sz;
    size_t cap = req;
    if (rem != 0u) {
        size_t add = page_sz - rem;
        if (req > SIZE_MAX - add) {
            return BCBUF_ERR_OVERFLOW;
        }
        cap = req + add;
    }
    if (cap > SIZE_MAX / 2u || cap > (size_t)LLONG_MAX) {
        return BCBUF_ERR_OVERFLOW;
    }

    int fd = bcbuf_create_backing_fd();
    if (fd < 0) {
        return BCBUF_ERR_MMAP;
    }
    if (ftruncate(fd, (off_t)cap) != 0) {
        (void)close(fd);
        return BCBUF_ERR_MMAP;
    }

    /* Reserve `2 * cap` contiguous virtual address space */
    void *reserve = mmap(NULL, 2u * cap, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (reserve == MAP_FAILED) {
        (void)close(fd);
        return BCBUF_ERR_MMAP;
    }

    uint8_t *base = (uint8_t *)reserve;
    void *view1 = mmap(base, cap, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fd, 0);
    if (view1 == MAP_FAILED) {
        (void)munmap(base, 2u * cap);
        (void)close(fd);
        return BCBUF_ERR_MMAP;
    }

    void *view2 = mmap(base + cap, cap, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fd, 0);
    if (view2 == MAP_FAILED) {
        (void)munmap(base, 2u * cap);
        (void)close(fd);
        return BCBUF_ERR_MMAP;
    }

    vr->base     = base;
    vr->capacity = cap;
    vr->head     = 0u;
    vr->size     = 0u;
    vr->fd       = fd;
    return BCBUF_OK;
}

BCBUF_API void bcbuf_vring_destroy(bcbuf_vring_t *vr) {
    if (!vr) {
        return;
    }
    if (vr->base && vr->capacity > 0u) {
        (void)munmap(vr->base, 2u * vr->capacity);
    }
    if (vr->fd >= 0) {
        (void)close(vr->fd);
    }
    memset(vr, 0, sizeof(*vr));
    vr->fd = -1;
}

BCBUF_API void bcbuf_vring_clear(bcbuf_vring_t *vr) {
    if (!vr) {
        return;
    }
    vr->head = 0u;
    vr->size = 0u;
}

BCBUF_API size_t bcbuf_vring_capacity(const bcbuf_vring_t *vr) {
    return vr ? vr->capacity : 0u;
}

BCBUF_API size_t bcbuf_vring_readable_bytes(const bcbuf_vring_t *vr) {
    return vr ? vr->size : 0u;
}

BCBUF_API size_t bcbuf_vring_writable_bytes(const bcbuf_vring_t *vr) {
    return (vr && vr->capacity >= vr->size) ? (vr->capacity - vr->size) : 0u;
}

BCBUF_API bool bcbuf_vring_empty(const bcbuf_vring_t *vr) {
    return !vr || vr->size == 0u;
}

BCBUF_API bool bcbuf_vring_full(const bcbuf_vring_t *vr) {
    return !vr || vr->size == vr->capacity;
}

BCBUF_API uint8_t *bcbuf_vring_write_ptr(bcbuf_vring_t *vr) {
    if (!vr || !vr->base || vr->capacity == 0u) {
        return NULL;
    }
    size_t tail = (vr->head + vr->size) % vr->capacity;
    return vr->base + tail;
}

BCBUF_API bcbuf_err_t bcbuf_vring_commit_write(bcbuf_vring_t *vr, size_t n) {
    if (!vr || !vr->base) {
        return BCBUF_ERR_INVALID_ARG;
    }
    if (n > vr->capacity - vr->size) {
        return BCBUF_ERR_OVERFLOW;
    }
    vr->size += n;
    return BCBUF_OK;
}

BCBUF_API const uint8_t *bcbuf_vring_read_ptr(const bcbuf_vring_t *vr) {
    if (!vr || !vr->base || vr->capacity == 0u) {
        return NULL;
    }
    return vr->base + vr->head;
}

BCBUF_API bcbuf_err_t bcbuf_vring_consume_read(bcbuf_vring_t *vr, size_t n) {
    if (!vr || !vr->base) {
        return BCBUF_ERR_INVALID_ARG;
    }
    if (n > vr->size) {
        return BCBUF_ERR_OVERFLOW;
    }
    vr->head = (vr->head + n) % vr->capacity;
    vr->size -= n;
    if (vr->size == 0u) {
        vr->head = 0u;
    }
    return BCBUF_OK;
}

BCBUF_API size_t bcbuf_vring_write(bcbuf_vring_t *vr, const void *data, size_t len) {
    if (!vr || !vr->base || (!data && len > 0u)) {
        return 0u;
    }
    size_t avail = vr->capacity - vr->size;
    size_t n     = (len < avail) ? len : avail;
    if (n > 0u) {
        memcpy(bcbuf_vring_write_ptr(vr), data, n);
        vr->size += n;
    }
    return n;
}

BCBUF_API size_t bcbuf_vring_peek(const bcbuf_vring_t *vr, void *out, size_t len) {
    if (!vr || !vr->base || (!out && len > 0u)) {
        return 0u;
    }
    size_t n = (len < vr->size) ? len : vr->size;
    if (n > 0u) {
        memcpy(out, bcbuf_vring_read_ptr(vr), n);
    }
    return n;
}

BCBUF_API size_t bcbuf_vring_read(bcbuf_vring_t *vr, void *out, size_t len) {
    size_t n = bcbuf_vring_peek(vr, out, len);
    if (n > 0u) {
        (void)bcbuf_vring_consume_read(vr, n);
    }
    return n;
}
/* --- End bcbuf_vring.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BCBUF_IMPLEMENTATION_INCLUDED */
#endif /* BCBUF_IMPLEMENTATION */
