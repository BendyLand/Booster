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
