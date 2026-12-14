/*
 * blf.h - Pure C11 Port of Boost.Lockfree + Boost.Circular_Buffer
 *
 * Zero-dependency ISO C11 `<stdatomic.h>` real-time & lock-free containers
 * (sharing only the common `booster_alloc_t` callback struct signature so
 * `c/container` PMR arenas plug directly into `c/lockfree`, while also
 * supporting 100% zero-malloc caller-provided static buffers):
 *   1. `blf_spsc_t` (`boost::lockfree::spsc_queue`):
 *      Wait-free single-producer / single-consumer power-of-two ring with
 *      cache-line-isolated acquire/release indices and batch `push_many` /
 *      `pop_many`.
 *   2. `blf_mpmc_t` (`boost::lockfree::queue` bounded MPMC):
 *      Lock-free multi-producer / multi-consumer Vyukov sequence-turn ring.
 *   3. `blf_stack_t` (`boost::lockfree::stack`):
 *      Lock-free ABA-immune MPMC Treiber stack using 64-bit `(tag32 | idx32)`
 *      atomic CAS over a pre-allocated node pool (zero runtime malloc).
 *   4. `blf_p2ring_t` & `blf_cbuf_t` (`Boost.Circular_Buffer`):
 *      Overwriting power-of-two bitmask ring buffer and general-capacity
 *      `circular_buffer` with `push_back`/`push_front` overwrite, O(1) random
 *      access, `set_capacity`, `array_one`/`array_two`, and in-place O(N)
 *      `linearize()` & `rotate()`.
 */

#ifndef BLF_H_INCLUDED
#define BLF_H_INCLUDED

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BLF_API
#  if defined(BLF_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BLF_API static __attribute__((unused))
#    else
#      define BLF_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BLF_SHARED_BUILD)
#      define BLF_API __declspec(dllexport)
#    elif defined(BLF_SHARED)
#      define BLF_API __declspec(dllimport)
#    else
#      define BLF_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BLF_API __attribute__((visibility("default")))
#  else
#    define BLF_API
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

typedef booster_alloc_t blf_alloc_t;

BLF_API blf_alloc_t *blf_default_alloc(void);

#define BLF_CACHELINE_PAD 64u

/* =========================================================================
 * 1. Wait-Free Single-Producer / Single-Consumer Ring (`blf_spsc_t`)
 * ========================================================================= */
typedef struct blf_spsc {
    uint8_t       *buf;
    size_t         elem_size;
    size_t         cap;       /* Power of 2 */
    size_t         mask;
    blf_alloc_t   *alloc;     /* NULL when initialized with caller static buffer */

    /* Producer cache line */
    uint8_t        pad_p0[BLF_CACHELINE_PAD];
    _Atomic size_t write_pos;
    size_t         read_cache;

    /* Consumer cache line */
    uint8_t        pad_c0[BLF_CACHELINE_PAD];
    _Atomic size_t read_pos;
    size_t         write_cache;
    uint8_t        pad_c1[BLF_CACHELINE_PAD];
} blf_spsc_t;

typedef void (*blf_consume_fn)(const void *elem, void *user_ctx);

/* Rounds `min_capacity` up to next power of 2 (`>= 2`) and allocates via `alloc` */
BLF_API bool        blf_spsc_init(blf_spsc_t *q, size_t elem_size, size_t min_capacity, blf_alloc_t *alloc);
/* Zero-malloc static initialization: `static_cap` MUST be a power of 2 (`>= 2`) and `buf` size `static_cap * elem_size` */
BLF_API bool        blf_spsc_init_static(blf_spsc_t *q, size_t elem_size, void *static_buf, size_t static_cap);
BLF_API void        blf_spsc_destroy(blf_spsc_t *q);
BLF_API void        blf_spsc_reset(blf_spsc_t *q);

BLF_API size_t      blf_spsc_capacity(const blf_spsc_t *q);
BLF_API size_t      blf_spsc_read_available(const blf_spsc_t *q);
BLF_API size_t      blf_spsc_write_available(const blf_spsc_t *q);
BLF_API bool        blf_spsc_empty(const blf_spsc_t *q);

/* Wait-free producer operations */
BLF_API bool        blf_spsc_push(blf_spsc_t *q, const void *elem);
BLF_API size_t      blf_spsc_push_many(blf_spsc_t *q, const void *elems, size_t count);

/* Wait-free consumer operations */
BLF_API bool        blf_spsc_pop(blf_spsc_t *q, void *out_elem);
BLF_API size_t      blf_spsc_pop_many(blf_spsc_t *q, void *out_elems, size_t max_count);
BLF_API const void *blf_spsc_front(blf_spsc_t *q);
BLF_API bool        blf_spsc_consume_one(blf_spsc_t *q, blf_consume_fn fn, void *user_ctx);
BLF_API size_t      blf_spsc_consume_all(blf_spsc_t *q, blf_consume_fn fn, void *user_ctx);

/* =========================================================================
 * 2. Lock-Free Bounded MPMC Queue (`blf_mpmc_t` — Vyukov Sequence Ring)
 * ========================================================================= */
typedef struct blf_mpmc {
    uint8_t       *cells;       /* Array of `cap` cells, each `cell_stride` bytes */
    size_t         elem_size;
    size_t         cell_stride; /* `sizeof(_Atomic size_t)` + aligned `elem_size` */
    size_t         cap;         /* Power of 2 (`>= 2`)                            */
    size_t         mask;
    blf_alloc_t   *alloc;

    uint8_t        pad_e0[BLF_CACHELINE_PAD];
    _Atomic size_t enqueue_pos;
    uint8_t        pad_d0[BLF_CACHELINE_PAD];
    _Atomic size_t dequeue_pos;
    uint8_t        pad_d1[BLF_CACHELINE_PAD];
} blf_mpmc_t;

BLF_API size_t blf_mpmc_cell_stride(size_t elem_size);
BLF_API bool   blf_mpmc_init(blf_mpmc_t *q, size_t elem_size, size_t min_capacity, blf_alloc_t *alloc);
/* Zero-malloc static init: `static_cap` power of 2 (`>= 2`), `static_buf` aligned to `sizeof(size_t)` of size `static_cap * blf_mpmc_cell_stride(elem_size)` */
BLF_API bool   blf_mpmc_init_static(blf_mpmc_t *q, size_t elem_size, void *static_buf, size_t static_cap);
BLF_API void   blf_mpmc_destroy(blf_mpmc_t *q);

BLF_API size_t blf_mpmc_capacity(const blf_mpmc_t *q);
BLF_API bool   blf_mpmc_empty(const blf_mpmc_t *q);
BLF_API bool   blf_mpmc_push(blf_mpmc_t *q, const void *elem);
BLF_API bool   blf_mpmc_pop(blf_mpmc_t *q, void *out_elem);

/* =========================================================================
 * 3. Lock-Free ABA-Safe MPMC Stack (`blf_stack_t`)
 * ========================================================================= */
typedef struct blf_stack {
    uint8_t         *nodes;       /* Pre-allocated node pool (`cap * node_stride`) */
    size_t           elem_size;
    size_t           node_stride;
    size_t           cap;
    blf_alloc_t     *alloc;

    uint8_t          pad_t0[BLF_CACHELINE_PAD];
    _Atomic uint64_t top;         /* `(tag32 << 32) | head_idx32` */
    uint8_t          pad_f0[BLF_CACHELINE_PAD];
    _Atomic uint64_t free_head;   /* `(tag32 << 32) | free_idx32` */
    uint8_t          pad_f1[BLF_CACHELINE_PAD];
} blf_stack_t;

BLF_API size_t blf_stack_node_stride(size_t elem_size);
BLF_API bool   blf_stack_init(blf_stack_t *st, size_t elem_size, size_t capacity, blf_alloc_t *alloc);
BLF_API bool   blf_stack_init_static(blf_stack_t *st, size_t elem_size, void *static_buf, size_t capacity);
BLF_API void   blf_stack_destroy(blf_stack_t *st);

BLF_API size_t blf_stack_capacity(const blf_stack_t *st);
BLF_API bool   blf_stack_empty(const blf_stack_t *st);
BLF_API bool   blf_stack_push(blf_stack_t *st, const void *elem);
BLF_API bool   blf_stack_pop(blf_stack_t *st, void *out_elem);

/* =========================================================================
 * 4A. Overwriting Power-of-Two Ring Buffer (`blf_p2ring_t`)
 * ========================================================================= */
typedef struct blf_p2ring {
    uint8_t     *buf;
    size_t       elem_size;
    size_t       cap;   /* Power of 2 */
    size_t       mask;
    size_t       head;
    size_t       count;
    blf_alloc_t *alloc;
} blf_p2ring_t;

BLF_API bool        blf_p2ring_init(blf_p2ring_t *r, size_t elem_size, size_t min_capacity, blf_alloc_t *alloc);
BLF_API bool        blf_p2ring_init_static(blf_p2ring_t *r, size_t elem_size, void *static_buf, size_t power_of_two_cap);
BLF_API void        blf_p2ring_destroy(blf_p2ring_t *r);
BLF_API void        blf_p2ring_clear(blf_p2ring_t *r);

BLF_API size_t      blf_p2ring_size(const blf_p2ring_t *r);
BLF_API size_t      blf_p2ring_capacity(const blf_p2ring_t *r);
BLF_API bool        blf_p2ring_empty(const blf_p2ring_t *r);
BLF_API bool        blf_p2ring_full(const blf_p2ring_t *r);

/* Overwrites oldest (`front`) when full! Sets `*out_overwrote = true` if an element was overwritten. */
BLF_API void        blf_p2ring_push_back(blf_p2ring_t *r, const void *elem, bool *out_overwrote);
/* Overwrites newest (`back`) when full! */
BLF_API void        blf_p2ring_push_front(blf_p2ring_t *r, const void *elem, bool *out_overwrote);
BLF_API bool        blf_p2ring_pop_front(blf_p2ring_t *r, void *out_elem);
BLF_API bool        blf_p2ring_pop_back(blf_p2ring_t *r, void *out_elem);

BLF_API void       *blf_p2ring_at_mut(blf_p2ring_t *r, size_t logical_idx);
BLF_API const void *blf_p2ring_at(const blf_p2ring_t *r, size_t logical_idx);
BLF_API const void *blf_p2ring_front(const blf_p2ring_t *r);
BLF_API const void *blf_p2ring_back(const blf_p2ring_t *r);

/* =========================================================================
 * 4B. General Overwriting `Boost.Circular_Buffer` (`blf_cbuf_t`)
 * ========================================================================= */
typedef struct blf_cbuf_span {
    void  *ptr;
    size_t count; /* Element count in this contiguous segment */
} blf_cbuf_span_t;

typedef struct blf_cbuf {
    uint8_t     *buf;
    size_t       elem_size;
    size_t       cap;
    size_t       head;
    size_t       count;
    blf_alloc_t *alloc;
} blf_cbuf_t;

BLF_API bool            blf_cbuf_init(blf_cbuf_t *cb, size_t elem_size, size_t capacity, blf_alloc_t *alloc);
BLF_API void            blf_cbuf_destroy(blf_cbuf_t *cb);
BLF_API void            blf_cbuf_clear(blf_cbuf_t *cb);

BLF_API size_t          blf_cbuf_size(const blf_cbuf_t *cb);
BLF_API size_t          blf_cbuf_capacity(const blf_cbuf_t *cb);
BLF_API bool            blf_cbuf_empty(const blf_cbuf_t *cb);
BLF_API bool            blf_cbuf_full(const blf_cbuf_t *cb);

/* `set_capacity` (`boost::circular_buffer::set_capacity`): resizes ring, preserving up to `new_cap` front elements */
BLF_API bool            blf_cbuf_set_capacity(blf_cbuf_t *cb, size_t new_cap);

BLF_API void            blf_cbuf_push_back(blf_cbuf_t *cb, const void *elem, bool *out_overwrote);
BLF_API void            blf_cbuf_push_front(blf_cbuf_t *cb, const void *elem, bool *out_overwrote);
BLF_API bool            blf_cbuf_pop_front(blf_cbuf_t *cb, void *out_elem);
BLF_API bool            blf_cbuf_pop_back(blf_cbuf_t *cb, void *out_elem);

BLF_API void           *blf_cbuf_at_mut(blf_cbuf_t *cb, size_t logical_idx);
BLF_API const void     *blf_cbuf_at(const blf_cbuf_t *cb, size_t logical_idx);
BLF_API const void     *blf_cbuf_front(const blf_cbuf_t *cb);
BLF_API const void     *blf_cbuf_back(const blf_cbuf_t *cb);

/* Contiguous array views & in-place O(N) `linearize()` + `rotate()` */
BLF_API blf_cbuf_span_t blf_cbuf_array_one(const blf_cbuf_t *cb);
BLF_API blf_cbuf_span_t blf_cbuf_array_two(const blf_cbuf_t *cb);
BLF_API bool            blf_cbuf_is_linearized(const blf_cbuf_t *cb);
BLF_API void           *blf_cbuf_linearize(blf_cbuf_t *cb);
BLF_API bool            blf_cbuf_rotate(blf_cbuf_t *cb, size_t new_begin_logical_idx);

#ifdef __cplusplus
}
#endif

#endif /* BLF_H_INCLUDED */
