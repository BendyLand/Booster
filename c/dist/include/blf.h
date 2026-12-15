/*
 * single_header/blf.h - Single-Header Pure C11 Boost.Lockfree + Circular_Buffer Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BLF_IMPLEMENTATION
 *       #include "blf.h"
 *     In all other files:
 *       #include "blf.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BLF_HEADER_ONLY
 *       #include "blf.h"
 */
#ifdef BLF_HEADER_ONLY
#  ifndef BLF_STATIC
#    define BLF_STATIC
#  endif
#  ifndef BLF_IMPLEMENTATION
#    define BLF_IMPLEMENTATION
#  endif
#endif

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

#ifdef BLF_IMPLEMENTATION
#ifndef BLF_IMPLEMENTATION_INCLUDED
#define BLF_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BLF_AMALGAMATED 1

/* --- Begin blf_internal.h --- */
/*
 * blf_internal.h - Internal helpers for pure C11 Boost.Lockfree + Circular_Buffer port
 */

#ifndef BLF_INTERNAL_H_INCLUDED
#define BLF_INTERNAL_H_INCLUDED

#include <stdlib.h>
#include <string.h>

#ifndef BLF_INTERNAL
#  if defined(BLF_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BLF_INTERNAL static __attribute__((unused))
#    else
#      define BLF_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BLF_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BLF_INTERNAL
#  endif
#endif

#define BLF_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

static inline blf_alloc_t *blf_resolve_alloc(blf_alloc_t *a) {
    return a ? a : blf_default_alloc();
}

static inline void *blf_alloc(blf_alloc_t *a, size_t bytes, size_t align) {
    if (bytes == 0) bytes = 1u;
    if (align < BLF_DEFAULT_ALIGN) align = BLF_DEFAULT_ALIGN;
    return a->alloc_fn(bytes, align, a->ctx);
}

static inline void blf_free(blf_alloc_t *a, void *ptr, size_t bytes, size_t align) {
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    if (align < BLF_DEFAULT_ALIGN) align = BLF_DEFAULT_ALIGN;
    a->free_fn(ptr, bytes, align, a->ctx);
}

static inline size_t blf_next_pow2(size_t n) {
    size_t p = 2u;
    while (p < n) p <<= 1u;
    return p;
}

static inline bool blf_is_pow2(size_t n) {
    return n >= 2u && (n & (n - 1u)) == 0;
}

#endif /* BLF_INTERNAL_H_INCLUDED */
/* --- End blf_internal.h --- */

/* --- Begin blf_queues_stack.c --- */
/*
 * blf_queues_stack.c - C11 <stdatomic.h> wait-free spsc_queue, lock-free Vyukov
 *                      bounded MPMC queue, and ABA-safe lock-free MPMC stack
 */


/* -------------------------------------------------------------------------
 * Default Allocator (`booster_alloc_t` compatible)
 * ------------------------------------------------------------------------- */
static void *blf_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0) bytes = 1u;
    if (align <= 16u) return malloc(bytes);
    if ((align & (align - 1u)) != 0) {
        size_t p = 16u;
        while (p < align) p <<= 1u;
        align = p;
    }
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) return NULL;
    uintptr_t start = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    return (void *)aligned;
}

static void blf_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) return;
    if (align <= 16u) free(ptr);
    else              free(((void **)ptr)[-1]);
}

static blf_alloc_t g_blf_default_alloc = { blf_default_alloc_fn, blf_default_free_fn, NULL };

BLF_API blf_alloc_t *blf_default_alloc(void) {
    return &g_blf_default_alloc;
}

/* =========================================================================
 * 1. Wait-Free Single-Producer / Single-Consumer Ring (`blf_spsc_t`)
 * ========================================================================= */
BLF_API bool blf_spsc_init_static(blf_spsc_t *q, size_t elem_size, void *static_buf, size_t static_cap) {
    if (!q || elem_size == 0 || !static_buf || !blf_is_pow2(static_cap)) return false;
    memset(q, 0, sizeof(*q));
    q->buf       = (uint8_t *)static_buf;
    q->elem_size = elem_size;
    q->cap       = static_cap;
    q->mask      = static_cap - 1u;
    q->alloc     = NULL;
    atomic_init(&q->write_pos, 0);
    atomic_init(&q->read_pos, 0);
    return true;
}

BLF_API bool blf_spsc_init(blf_spsc_t *q, size_t elem_size, size_t min_capacity, blf_alloc_t *alloc) {
    if (!q || elem_size == 0) return false;
    size_t cap = blf_next_pow2(min_capacity < 2u ? 2u : min_capacity);
    blf_alloc_t *a = blf_resolve_alloc(alloc);
    void *buf = blf_alloc(a, cap * elem_size, 64u);
    if (!buf) return false;
    (void)blf_spsc_init_static(q, elem_size, buf, cap);
    q->alloc = a;
    return true;
}

BLF_API void blf_spsc_destroy(blf_spsc_t *q) {
    if (!q) return;
    if (q->alloc && q->buf) {
        blf_free(q->alloc, q->buf, q->cap * q->elem_size, 64u);
    }
    memset(q, 0, sizeof(*q));
}

BLF_API void blf_spsc_reset(blf_spsc_t *q) {
    if (!q) return;
    q->read_cache  = 0;
    q->write_cache = 0;
    atomic_store_explicit(&q->write_pos, 0, memory_order_relaxed);
    atomic_store_explicit(&q->read_pos, 0, memory_order_relaxed);
}

BLF_API size_t blf_spsc_capacity(const blf_spsc_t *q) {
    return q ? q->cap : 0;
}

BLF_API size_t blf_spsc_read_available(const blf_spsc_t *q) {
    if (!q) return 0;
    size_t w = atomic_load_explicit(&q->write_pos, memory_order_acquire);
    size_t r = atomic_load_explicit(&q->read_pos, memory_order_acquire);
    return w - r;
}

BLF_API size_t blf_spsc_write_available(const blf_spsc_t *q) {
    if (!q) return 0;
    return q->cap - blf_spsc_read_available(q);
}

BLF_API bool blf_spsc_empty(const blf_spsc_t *q) {
    return blf_spsc_read_available(q) == 0;
}

BLF_API bool blf_spsc_push(blf_spsc_t *q, const void *elem) {
    if (!q || !elem) return false;
    size_t w = atomic_load_explicit(&q->write_pos, memory_order_relaxed);
    if (w - q->read_cache == q->cap) {
        q->read_cache = atomic_load_explicit(&q->read_pos, memory_order_acquire);
        if (w - q->read_cache == q->cap) {
            return false; /* Full */
        }
    }
    size_t slot = w & q->mask;
    memcpy(q->buf + slot * q->elem_size, elem, q->elem_size);
    atomic_store_explicit(&q->write_pos, w + 1u, memory_order_release);
    return true;
}

BLF_API size_t blf_spsc_push_many(blf_spsc_t *q, const void *elems, size_t count) {
    if (!q || !elems || count == 0) return 0;
    size_t w = atomic_load_explicit(&q->write_pos, memory_order_relaxed);
    size_t avail = q->cap - (w - q->read_cache);
    if (avail < count) {
        q->read_cache = atomic_load_explicit(&q->read_pos, memory_order_acquire);
        avail = q->cap - (w - q->read_cache);
    }
    size_t n = (count < avail) ? count : avail;
    if (n == 0) return 0;

    size_t start_slot = w & q->mask;
    size_t first_part = q->cap - start_slot;
    if (first_part > n) first_part = n;
    size_t second_part = n - first_part;

    const uint8_t *src = (const uint8_t *)elems;
    memcpy(q->buf + start_slot * q->elem_size, src, first_part * q->elem_size);
    if (second_part > 0) {
        memcpy(q->buf, src + first_part * q->elem_size, second_part * q->elem_size);
    }

    atomic_store_explicit(&q->write_pos, w + n, memory_order_release);
    return n;
}

BLF_API bool blf_spsc_pop(blf_spsc_t *q, void *out_elem) {
    if (!q) return false;
    size_t r = atomic_load_explicit(&q->read_pos, memory_order_relaxed);
    if (q->write_cache - r == 0) {
        q->write_cache = atomic_load_explicit(&q->write_pos, memory_order_acquire);
        if (q->write_cache - r == 0) {
            return false; /* Empty */
        }
    }
    size_t slot = r & q->mask;
    if (out_elem) {
        memcpy(out_elem, q->buf + slot * q->elem_size, q->elem_size);
    }
    atomic_store_explicit(&q->read_pos, r + 1u, memory_order_release);
    return true;
}

BLF_API size_t blf_spsc_pop_many(blf_spsc_t *q, void *out_elems, size_t max_count) {
    if (!q || max_count == 0) return 0;
    size_t r = atomic_load_explicit(&q->read_pos, memory_order_relaxed);
    size_t avail = q->write_cache - r;
    if (avail < max_count) {
        q->write_cache = atomic_load_explicit(&q->write_pos, memory_order_acquire);
        avail = q->write_cache - r;
    }
    size_t n = (max_count < avail) ? max_count : avail;
    if (n == 0) return 0;

    if (out_elems) {
        size_t start_slot = r & q->mask;
        size_t first_part = q->cap - start_slot;
        if (first_part > n) first_part = n;
        size_t second_part = n - first_part;

        uint8_t *dst = (uint8_t *)out_elems;
        memcpy(dst, q->buf + start_slot * q->elem_size, first_part * q->elem_size);
        if (second_part > 0) {
            memcpy(dst + first_part * q->elem_size, q->buf, second_part * q->elem_size);
        }
    }

    atomic_store_explicit(&q->read_pos, r + n, memory_order_release);
    return n;
}

BLF_API const void *blf_spsc_front(blf_spsc_t *q) {
    if (!q) return NULL;
    size_t r = atomic_load_explicit(&q->read_pos, memory_order_relaxed);
    if (q->write_cache - r == 0) {
        q->write_cache = atomic_load_explicit(&q->write_pos, memory_order_acquire);
        if (q->write_cache - r == 0) return NULL;
    }
    return q->buf + (r & q->mask) * q->elem_size;
}

BLF_API bool blf_spsc_consume_one(blf_spsc_t *q, blf_consume_fn fn, void *user_ctx) {
    const void *front = blf_spsc_front(q);
    if (!front) return false;
    if (fn) fn(front, user_ctx);
    size_t r = atomic_load_explicit(&q->read_pos, memory_order_relaxed);
    atomic_store_explicit(&q->read_pos, r + 1u, memory_order_release);
    return true;
}

BLF_API size_t blf_spsc_consume_all(blf_spsc_t *q, blf_consume_fn fn, void *user_ctx) {
    if (!q) return 0;
    size_t consumed = 0;
    while (blf_spsc_consume_one(q, fn, user_ctx)) {
        consumed++;
    }
    return consumed;
}

/* =========================================================================
 * 2. Lock-Free Bounded MPMC Queue (`blf_mpmc_t` — Vyukov Sequence Ring)
 * ========================================================================= */
BLF_API size_t blf_mpmc_cell_stride(size_t elem_size) {
    size_t align = sizeof(_Atomic size_t);
    if (align < BLF_DEFAULT_ALIGN) align = BLF_DEFAULT_ALIGN;
    size_t hdr = (sizeof(_Atomic size_t) + align - 1u) & ~(align - 1u);
    size_t pay = (elem_size + align - 1u) & ~(align - 1u);
    return hdr + (pay > 0 ? pay : align);
}

static inline _Atomic size_t *blf_mpmc_cell_seq(const blf_mpmc_t *q, size_t idx) {
    return (_Atomic size_t *)(void *)(q->cells + idx * q->cell_stride);
}

static inline uint8_t *blf_mpmc_cell_data(const blf_mpmc_t *q, size_t idx) {
    size_t align = sizeof(_Atomic size_t);
    if (align < BLF_DEFAULT_ALIGN) align = BLF_DEFAULT_ALIGN;
    size_t hdr = (sizeof(_Atomic size_t) + align - 1u) & ~(align - 1u);
    return q->cells + idx * q->cell_stride + hdr;
}

BLF_API bool blf_mpmc_init_static(blf_mpmc_t *q, size_t elem_size, void *static_buf, size_t static_cap) {
    if (!q || elem_size == 0 || !static_buf || !blf_is_pow2(static_cap)) return false;
    memset(q, 0, sizeof(*q));
    q->cells       = (uint8_t *)static_buf;
    q->elem_size   = elem_size;
    q->cell_stride = blf_mpmc_cell_stride(elem_size);
    q->cap         = static_cap;
    q->mask        = static_cap - 1u;
    q->alloc       = NULL;

    for (size_t i = 0; i < static_cap; ++i) {
        atomic_init(blf_mpmc_cell_seq(q, i), i);
    }
    atomic_init(&q->enqueue_pos, 0);
    atomic_init(&q->dequeue_pos, 0);
    return true;
}

BLF_API bool blf_mpmc_init(blf_mpmc_t *q, size_t elem_size, size_t min_capacity, blf_alloc_t *alloc) {
    if (!q || elem_size == 0) return false;
    size_t cap    = blf_next_pow2(min_capacity < 2u ? 2u : min_capacity);
    size_t stride = blf_mpmc_cell_stride(elem_size);
    blf_alloc_t *a = blf_resolve_alloc(alloc);
    void *buf = blf_alloc(a, cap * stride, 64u);
    if (!buf) return false;
    (void)blf_mpmc_init_static(q, elem_size, buf, cap);
    q->alloc = a;
    return true;
}

BLF_API void blf_mpmc_destroy(blf_mpmc_t *q) {
    if (!q) return;
    if (q->alloc && q->cells) {
        blf_free(q->alloc, q->cells, q->cap * q->cell_stride, 64u);
    }
    memset(q, 0, sizeof(*q));
}

BLF_API size_t blf_mpmc_capacity(const blf_mpmc_t *q) {
    return q ? q->cap : 0;
}

BLF_API bool blf_mpmc_empty(const blf_mpmc_t *q) {
    if (!q) return true;
    size_t pos = atomic_load_explicit(&q->dequeue_pos, memory_order_acquire);
    size_t seq = atomic_load_explicit(blf_mpmc_cell_seq(q, pos & q->mask), memory_order_acquire);
    intptr_t diff = (intptr_t)seq - (intptr_t)(pos + 1u);
    return diff < 0;
}

BLF_API bool blf_mpmc_push(blf_mpmc_t *q, const void *elem) {
    if (!q || !elem) return false;
    size_t pos = atomic_load_explicit(&q->enqueue_pos, memory_order_relaxed);

    for (;;) {
        size_t slot = pos & q->mask;
        _Atomic size_t *seq_ptr = blf_mpmc_cell_seq(q, slot);
        size_t seq = atomic_load_explicit(seq_ptr, memory_order_acquire);
        intptr_t diff = (intptr_t)seq - (intptr_t)pos;

        if (diff == 0) {
            if (atomic_compare_exchange_weak_explicit(
                    &q->enqueue_pos, &pos, pos + 1u,
                    memory_order_relaxed, memory_order_relaxed))
            {
                memcpy(blf_mpmc_cell_data(q, slot), elem, q->elem_size);
                atomic_store_explicit(seq_ptr, pos + 1u, memory_order_release);
                return true;
            }
        } else if (diff < 0) {
            return false; /* Queue full */
        } else {
            pos = atomic_load_explicit(&q->enqueue_pos, memory_order_relaxed);
        }
    }
}

BLF_API bool blf_mpmc_pop(blf_mpmc_t *q, void *out_elem) {
    if (!q) return false;
    size_t pos = atomic_load_explicit(&q->dequeue_pos, memory_order_relaxed);

    for (;;) {
        size_t slot = pos & q->mask;
        _Atomic size_t *seq_ptr = blf_mpmc_cell_seq(q, slot);
        size_t seq = atomic_load_explicit(seq_ptr, memory_order_acquire);
        intptr_t diff = (intptr_t)seq - (intptr_t)(pos + 1u);

        if (diff == 0) {
            if (atomic_compare_exchange_weak_explicit(
                    &q->dequeue_pos, &pos, pos + 1u,
                    memory_order_relaxed, memory_order_relaxed))
            {
                if (out_elem) {
                    memcpy(out_elem, blf_mpmc_cell_data(q, slot), q->elem_size);
                }
                atomic_store_explicit(seq_ptr, pos + q->mask + 1u, memory_order_release);
                return true;
            }
        } else if (diff < 0) {
            return false; /* Queue empty */
        } else {
            pos = atomic_load_explicit(&q->dequeue_pos, memory_order_relaxed);
        }
    }
}

/* =========================================================================
 * 3. Lock-Free ABA-Safe MPMC Stack (`blf_stack_t`)
 * ========================================================================= */
#define BLF_STACK_NIL 0xFFFFFFFFu

static inline uint64_t blf_pack_head(uint32_t tag, uint32_t idx) {
    return ((uint64_t)tag << 32u) | (uint64_t)idx;
}

static inline uint32_t blf_head_idx(uint64_t packed) {
    return (uint32_t)(packed & 0xFFFFFFFFULL);
}

static inline uint32_t blf_head_tag(uint64_t packed) {
    return (uint32_t)(packed >> 32u);
}

BLF_API size_t blf_stack_node_stride(size_t elem_size) {
    size_t align = BLF_DEFAULT_ALIGN;
    size_t hdr   = (sizeof(_Atomic uint32_t) + align - 1u) & ~(align - 1u);
    size_t pay   = (elem_size + align - 1u) & ~(align - 1u);
    return hdr + (pay > 0 ? pay : align);
}

static inline _Atomic uint32_t *blf_stack_node_next(const blf_stack_t *st, uint32_t idx) {
    return (_Atomic uint32_t *)(void *)(st->nodes + (size_t)idx * st->node_stride);
}

static inline uint8_t *blf_stack_node_data(const blf_stack_t *st, uint32_t idx) {
    size_t align = BLF_DEFAULT_ALIGN;
    size_t hdr   = (sizeof(_Atomic uint32_t) + align - 1u) & ~(align - 1u);
    return st->nodes + (size_t)idx * st->node_stride + hdr;
}

BLF_API bool blf_stack_init_static(blf_stack_t *st, size_t elem_size, void *static_buf, size_t capacity) {
    if (!st || elem_size == 0 || !static_buf || capacity == 0 || capacity >= (size_t)BLF_STACK_NIL) {
        return false;
    }
    memset(st, 0, sizeof(*st));
    st->nodes       = (uint8_t *)static_buf;
    st->elem_size   = elem_size;
    st->node_stride = blf_stack_node_stride(elem_size);
    st->cap         = capacity;
    st->alloc       = NULL;

    for (size_t i = 0; i < capacity; ++i) {
        uint32_t next_idx = (i + 1u < capacity) ? (uint32_t)(i + 1u) : BLF_STACK_NIL;
        atomic_init(blf_stack_node_next(st, (uint32_t)i), next_idx);
    }
    atomic_init(&st->top, blf_pack_head(0u, BLF_STACK_NIL));
    atomic_init(&st->free_head, blf_pack_head(0u, 0u));
    return true;
}

BLF_API bool blf_stack_init(blf_stack_t *st, size_t elem_size, size_t capacity, blf_alloc_t *alloc) {
    if (!st || elem_size == 0 || capacity == 0 || capacity >= (size_t)BLF_STACK_NIL) return false;
    size_t stride  = blf_stack_node_stride(elem_size);
    blf_alloc_t *a = blf_resolve_alloc(alloc);
    void *buf = blf_alloc(a, capacity * stride, 64u);
    if (!buf) return false;
    (void)blf_stack_init_static(st, elem_size, buf, capacity);
    st->alloc = a;
    return true;
}

BLF_API void blf_stack_destroy(blf_stack_t *st) {
    if (!st) return;
    if (st->alloc && st->nodes) {
        blf_free(st->alloc, st->nodes, st->cap * st->node_stride, 64u);
    }
    memset(st, 0, sizeof(*st));
}

BLF_API size_t blf_stack_capacity(const blf_stack_t *st) {
    return st ? st->cap : 0;
}

BLF_API bool blf_stack_empty(const blf_stack_t *st) {
    if (!st) return true;
    uint64_t t = atomic_load_explicit(&st->top, memory_order_acquire);
    return blf_head_idx(t) == BLF_STACK_NIL;
}

static bool blf_stack_alloc_node(blf_stack_t *st, uint32_t *out_idx) {
    uint64_t head = atomic_load_explicit(&st->free_head, memory_order_acquire);
    for (;;) {
        uint32_t idx = blf_head_idx(head);
        if (idx == BLF_STACK_NIL) return false;
        uint32_t next = atomic_load_explicit(blf_stack_node_next(st, idx), memory_order_relaxed);
        uint64_t desired = blf_pack_head(blf_head_tag(head) + 1u, next);
        if (atomic_compare_exchange_weak_explicit(
                &st->free_head, &head, desired,
                memory_order_acquire, memory_order_acquire))
        {
            *out_idx = idx;
            return true;
        }
    }
}

static void blf_stack_free_node(blf_stack_t *st, uint32_t idx) {
    uint64_t head = atomic_load_explicit(&st->free_head, memory_order_relaxed);
    for (;;) {
        atomic_store_explicit(blf_stack_node_next(st, idx), blf_head_idx(head), memory_order_relaxed);
        uint64_t desired = blf_pack_head(blf_head_tag(head) + 1u, idx);
        /* Release ensures caller's read of payload happens-before a future push recycles `idx` */
        if (atomic_compare_exchange_weak_explicit(
                &st->free_head, &head, desired,
                memory_order_release, memory_order_relaxed))
        {
            return;
        }
    }
}

BLF_API bool blf_stack_push(blf_stack_t *st, const void *elem) {
    if (!st || !elem) return false;
    uint32_t idx = BLF_STACK_NIL;
    if (!blf_stack_alloc_node(st, &idx)) return false;

    memcpy(blf_stack_node_data(st, idx), elem, st->elem_size);

    uint64_t old_top = atomic_load_explicit(&st->top, memory_order_relaxed);
    for (;;) {
        atomic_store_explicit(blf_stack_node_next(st, idx), blf_head_idx(old_top), memory_order_relaxed);
        uint64_t new_top = blf_pack_head(blf_head_tag(old_top) + 1u, idx);
        if (atomic_compare_exchange_weak_explicit(
                &st->top, &old_top, new_top,
                memory_order_release, memory_order_relaxed))
        {
            return true;
        }
    }
}

BLF_API bool blf_stack_pop(blf_stack_t *st, void *out_elem) {
    if (!st) return false;
    uint64_t old_top = atomic_load_explicit(&st->top, memory_order_acquire);
    for (;;) {
        uint32_t idx = blf_head_idx(old_top);
        if (idx == BLF_STACK_NIL) return false;
        uint32_t next = atomic_load_explicit(blf_stack_node_next(st, idx), memory_order_relaxed);
        uint64_t new_top = blf_pack_head(blf_head_tag(old_top) + 1u, next);
        if (atomic_compare_exchange_weak_explicit(
                &st->top, &old_top, new_top,
                memory_order_acquire, memory_order_acquire))
        {
            if (out_elem) {
                memcpy(out_elem, blf_stack_node_data(st, idx), st->elem_size);
            }
            blf_stack_free_node(st, idx);
            return true;
        }
    }
}
/* --- End blf_queues_stack.c --- */

/* --- Begin blf_ring.c --- */
/*
 * blf_ring.c - Overwriting power-of-two ring buffer & Boost.Circular_Buffer
 */


/* =========================================================================
 * 4A. Overwriting Power-of-Two Bitmask Ring Buffer (`blf_p2ring_t`)
 * ========================================================================= */
BLF_API bool blf_p2ring_init_static(
    blf_p2ring_t *r,
    size_t        elem_size,
    void         *static_buf,
    size_t        power_of_two_cap)
{
    if (!r || elem_size == 0 || !static_buf || !blf_is_pow2(power_of_two_cap)) return false;
    r->buf       = (uint8_t *)static_buf;
    r->elem_size = elem_size;
    r->cap       = power_of_two_cap;
    r->mask      = power_of_two_cap - 1u;
    r->head      = 0;
    r->count     = 0;
    r->alloc     = NULL;
    return true;
}

BLF_API bool blf_p2ring_init(blf_p2ring_t *r, size_t elem_size, size_t min_capacity, blf_alloc_t *alloc) {
    if (!r || elem_size == 0) return false;
    size_t cap     = blf_next_pow2(min_capacity < 2u ? 2u : min_capacity);
    blf_alloc_t *a = blf_resolve_alloc(alloc);
    void *buf = blf_alloc(a, cap * elem_size, BLF_DEFAULT_ALIGN);
    if (!buf) return false;
    (void)blf_p2ring_init_static(r, elem_size, buf, cap);
    r->alloc = a;
    return true;
}

BLF_API void blf_p2ring_destroy(blf_p2ring_t *r) {
    if (!r) return;
    if (r->alloc && r->buf) {
        blf_free(r->alloc, r->buf, r->cap * r->elem_size, BLF_DEFAULT_ALIGN);
    }
    memset(r, 0, sizeof(*r));
}

BLF_API void   blf_p2ring_clear(blf_p2ring_t *r)          { if (r) { r->head = 0; r->count = 0; } }
BLF_API size_t blf_p2ring_size(const blf_p2ring_t *r)     { return r ? r->count : 0; }
BLF_API size_t blf_p2ring_capacity(const blf_p2ring_t *r) { return r ? r->cap : 0; }
BLF_API bool   blf_p2ring_empty(const blf_p2ring_t *r)    { return !r || r->count == 0; }
BLF_API bool   blf_p2ring_full(const blf_p2ring_t *r)     { return r && r->count == r->cap; }

BLF_API void blf_p2ring_push_back(blf_p2ring_t *r, const void *elem, bool *out_overwrote) {
    if (out_overwrote) *out_overwrote = false;
    if (!r || !elem) return;

    if (r->count == r->cap) {
        /* Overwrite oldest slot at `head` and advance `head` */
        memcpy(r->buf + r->head * r->elem_size, elem, r->elem_size);
        r->head = (r->head + 1u) & r->mask;
        if (out_overwrote) *out_overwrote = true;
    } else {
        size_t tail = (r->head + r->count) & r->mask;
        memcpy(r->buf + tail * r->elem_size, elem, r->elem_size);
        r->count++;
    }
}

BLF_API void blf_p2ring_push_front(blf_p2ring_t *r, const void *elem, bool *out_overwrote) {
    if (out_overwrote) *out_overwrote = false;
    if (!r || !elem) return;

    r->head = (r->head - 1u) & r->mask;
    memcpy(r->buf + r->head * r->elem_size, elem, r->elem_size);
    if (r->count == r->cap) {
        if (out_overwrote) *out_overwrote = true;
    } else {
        r->count++;
    }
}

BLF_API bool blf_p2ring_pop_front(blf_p2ring_t *r, void *out_elem) {
    if (!r || r->count == 0) return false;
    if (out_elem) {
        memcpy(out_elem, r->buf + r->head * r->elem_size, r->elem_size);
    }
    r->head = (r->head + 1u) & r->mask;
    r->count--;
    return true;
}

BLF_API bool blf_p2ring_pop_back(blf_p2ring_t *r, void *out_elem) {
    if (!r || r->count == 0) return false;
    r->count--;
    size_t tail = (r->head + r->count) & r->mask;
    if (out_elem) {
        memcpy(out_elem, r->buf + tail * r->elem_size, r->elem_size);
    }
    return true;
}

BLF_API void *blf_p2ring_at_mut(blf_p2ring_t *r, size_t logical_idx) {
    if (!r || logical_idx >= r->count) return NULL;
    size_t phys = (r->head + logical_idx) & r->mask;
    return r->buf + phys * r->elem_size;
}

BLF_API const void *blf_p2ring_at(const blf_p2ring_t *r, size_t logical_idx) {
    if (!r || logical_idx >= r->count) return NULL;
    size_t phys = (r->head + logical_idx) & r->mask;
    return r->buf + phys * r->elem_size;
}

BLF_API const void *blf_p2ring_front(const blf_p2ring_t *r) {
    return blf_p2ring_at(r, 0);
}

BLF_API const void *blf_p2ring_back(const blf_p2ring_t *r) {
    return (r && r->count > 0) ? blf_p2ring_at(r, r->count - 1u) : NULL;
}

/* =========================================================================
 * 4B. General Overwriting `Boost.Circular_Buffer` (`blf_cbuf_t`)
 * ========================================================================= */
BLF_API bool blf_cbuf_init(blf_cbuf_t *cb, size_t elem_size, size_t capacity, blf_alloc_t *alloc) {
    if (!cb || elem_size == 0) return false;
    memset(cb, 0, sizeof(*cb));
    cb->elem_size = elem_size;
    cb->cap       = capacity;
    cb->alloc     = blf_resolve_alloc(alloc);
    if (capacity > 0) {
        cb->buf = (uint8_t *)blf_alloc(cb->alloc, capacity * elem_size, BLF_DEFAULT_ALIGN);
        if (!cb->buf) {
            cb->cap = 0;
            return false;
        }
    }
    return true;
}

BLF_API void blf_cbuf_destroy(blf_cbuf_t *cb) {
    if (!cb) return;
    if (cb->buf && cb->cap > 0) {
        blf_free(cb->alloc, cb->buf, cb->cap * cb->elem_size, BLF_DEFAULT_ALIGN);
    }
    memset(cb, 0, sizeof(*cb));
}

BLF_API void   blf_cbuf_clear(blf_cbuf_t *cb)          { if (cb) { cb->head = 0; cb->count = 0; } }
BLF_API size_t blf_cbuf_size(const blf_cbuf_t *cb)     { return cb ? cb->count : 0; }
BLF_API size_t blf_cbuf_capacity(const blf_cbuf_t *cb) { return cb ? cb->cap : 0; }
BLF_API bool   blf_cbuf_empty(const blf_cbuf_t *cb)    { return !cb || cb->count == 0; }
BLF_API bool   blf_cbuf_full(const blf_cbuf_t *cb)     { return cb && cb->count == cb->cap; }

BLF_API bool blf_cbuf_set_capacity(blf_cbuf_t *cb, size_t new_cap) {
    if (!cb) return false;
    if (new_cap == cb->cap) return true;

    if (new_cap == 0) {
        if (cb->buf) blf_free(cb->alloc, cb->buf, cb->cap * cb->elem_size, BLF_DEFAULT_ALIGN);
        cb->buf   = NULL;
        cb->cap   = 0;
        cb->head  = 0;
        cb->count = 0;
        return true;
    }

    uint8_t *nb = (uint8_t *)blf_alloc(cb->alloc, new_cap * cb->elem_size, BLF_DEFAULT_ALIGN);
    if (!nb) return false;

    size_t keep = (cb->count < new_cap) ? cb->count : new_cap;
    for (size_t i = 0; i < keep; ++i) {
        const void *src = blf_cbuf_at(cb, i);
        memcpy(nb + i * cb->elem_size, src, cb->elem_size);
    }
    if (cb->buf && cb->cap > 0) {
        blf_free(cb->alloc, cb->buf, cb->cap * cb->elem_size, BLF_DEFAULT_ALIGN);
    }
    cb->buf   = nb;
    cb->cap   = new_cap;
    cb->head  = 0;
    cb->count = keep;
    return true;
}

BLF_API void blf_cbuf_push_back(blf_cbuf_t *cb, const void *elem, bool *out_overwrote) {
    if (out_overwrote) *out_overwrote = false;
    if (!cb || !elem || cb->cap == 0) return;

    if (cb->count == cb->cap) {
        memcpy(cb->buf + cb->head * cb->elem_size, elem, cb->elem_size);
        cb->head = (cb->head + 1u == cb->cap) ? 0 : (cb->head + 1u);
        if (out_overwrote) *out_overwrote = true;
    } else {
        size_t tail = (cb->head + cb->count) % cb->cap;
        memcpy(cb->buf + tail * cb->elem_size, elem, cb->elem_size);
        cb->count++;
    }
}

BLF_API void blf_cbuf_push_front(blf_cbuf_t *cb, const void *elem, bool *out_overwrote) {
    if (out_overwrote) *out_overwrote = false;
    if (!cb || !elem || cb->cap == 0) return;

    cb->head = (cb->head == 0) ? (cb->cap - 1u) : (cb->head - 1u);
    memcpy(cb->buf + cb->head * cb->elem_size, elem, cb->elem_size);
    if (cb->count == cb->cap) {
        if (out_overwrote) *out_overwrote = true;
    } else {
        cb->count++;
    }
}

BLF_API bool blf_cbuf_pop_front(blf_cbuf_t *cb, void *out_elem) {
    if (!cb || cb->count == 0) return false;
    if (out_elem) {
        memcpy(out_elem, cb->buf + cb->head * cb->elem_size, cb->elem_size);
    }
    cb->head = (cb->head + 1u == cb->cap) ? 0 : (cb->head + 1u);
    cb->count--;
    if (cb->count == 0) cb->head = 0;
    return true;
}

BLF_API bool blf_cbuf_pop_back(blf_cbuf_t *cb, void *out_elem) {
    if (!cb || cb->count == 0) return false;
    cb->count--;
    size_t tail = (cb->head + cb->count) % cb->cap;
    if (out_elem) {
        memcpy(out_elem, cb->buf + tail * cb->elem_size, cb->elem_size);
    }
    if (cb->count == 0) cb->head = 0;
    return true;
}

BLF_API void *blf_cbuf_at_mut(blf_cbuf_t *cb, size_t logical_idx) {
    if (!cb || logical_idx >= cb->count) return NULL;
    size_t phys = (cb->head + logical_idx) % cb->cap;
    return cb->buf + phys * cb->elem_size;
}

BLF_API const void *blf_cbuf_at(const blf_cbuf_t *cb, size_t logical_idx) {
    if (!cb || logical_idx >= cb->count) return NULL;
    size_t phys = (cb->head + logical_idx) % cb->cap;
    return cb->buf + phys * cb->elem_size;
}

BLF_API const void *blf_cbuf_front(const blf_cbuf_t *cb) {
    return blf_cbuf_at(cb, 0);
}

BLF_API const void *blf_cbuf_back(const blf_cbuf_t *cb) {
    return (cb && cb->count > 0) ? blf_cbuf_at(cb, cb->count - 1u) : NULL;
}

BLF_API blf_cbuf_span_t blf_cbuf_array_one(const blf_cbuf_t *cb) {
    blf_cbuf_span_t sp = { NULL, 0 };
    if (!cb || cb->count == 0) return sp;
    size_t to_end = cb->cap - cb->head;
    sp.ptr   = cb->buf + cb->head * cb->elem_size;
    sp.count = (cb->count < to_end) ? cb->count : to_end;
    return sp;
}

BLF_API blf_cbuf_span_t blf_cbuf_array_two(const blf_cbuf_t *cb) {
    blf_cbuf_span_t sp = { NULL, 0 };
    if (!cb || cb->count == 0) return sp;
    size_t to_end = cb->cap - cb->head;
    if (cb->count > to_end) {
        sp.ptr   = cb->buf;
        sp.count = cb->count - to_end;
    }
    return sp;
}

BLF_API bool blf_cbuf_is_linearized(const blf_cbuf_t *cb) {
    if (!cb || cb->count == 0) return true;
    return cb->head == 0;
}

/* In-place O(N) byte-reversal block rotation (`reverse(0, mid)`, `reverse(mid, n)`, `reverse(0, n)`) */
static void blf_reverse_elems(uint8_t *base, size_t elem_size, size_t lo, size_t hi) {
    if (hi <= lo + 1u) return;
    size_t i = lo;
    size_t j = hi - 1u;
    uint8_t tmp[64];
    while (i < j) {
        uint8_t *pa = base + i * elem_size;
        uint8_t *pb = base + j * elem_size;
        size_t rem  = elem_size;
        size_t off  = 0;
        while (rem > 0) {
            size_t chunk = (rem < sizeof(tmp)) ? rem : sizeof(tmp);
            memcpy(tmp, pa + off, chunk);
            memcpy(pa + off, pb + off, chunk);
            memcpy(pb + off, tmp, chunk);
            off += chunk;
            rem -= chunk;
        }
        i++;
        j--;
    }
}

BLF_API void *blf_cbuf_linearize(blf_cbuf_t *cb) {
    if (!cb || cb->count == 0) return NULL;
    if (cb->head == 0) return cb->buf;

    /* If non-wrapped (`head + count <= cap`), simple memmove shifts straight to index 0! */
    if (cb->head + cb->count <= cb->cap) {
        memmove(cb->buf, cb->buf + cb->head * cb->elem_size, cb->count * cb->elem_size);
        cb->head = 0;
        return cb->buf;
    }

    /* Wrapped across `cap`: if full (`count == cap`), rotate `[0..cap)` by `head` in O(N) in-place!
     * If partially full & wrapped (`tail < head`), first compact the empty gap `[tail..head)`
     * by shifting `[head..cap)` left to `tail`, then rotate `[0..count)` by `tail`! */
    size_t tail      = (cb->head + cb->count) % cb->cap;
    size_t high_cnt  = cb->cap - cb->head;
    if (cb->count < cb->cap) {
        memmove(cb->buf + tail * cb->elem_size,
                cb->buf + cb->head * cb->elem_size,
                high_cnt * cb->elem_size);
        /* Now `cb->buf[0..tail)` is array_two and `cb->buf[tail..count)` is array_one! */
        blf_reverse_elems(cb->buf, cb->elem_size, 0, tail);
        blf_reverse_elems(cb->buf, cb->elem_size, tail, cb->count);
        blf_reverse_elems(cb->buf, cb->elem_size, 0, cb->count);
    } else {
        blf_reverse_elems(cb->buf, cb->elem_size, 0, cb->head);
        blf_reverse_elems(cb->buf, cb->elem_size, cb->head, cb->cap);
        blf_reverse_elems(cb->buf, cb->elem_size, 0, cb->cap);
    }
    cb->head = 0;
    return cb->buf;
}

BLF_API bool blf_cbuf_rotate(blf_cbuf_t *cb, size_t new_begin_logical_idx) {
    if (!cb) return false;
    if (cb->count == 0 || new_begin_logical_idx == 0) return true;
    if (new_begin_logical_idx >= cb->count) return false;

    if (cb->count == cb->cap) {
        /* O(1) rotation when buffer is full! */
        cb->head = (cb->head + new_begin_logical_idx) % cb->cap;
        return true;
    }

    (void)blf_cbuf_linearize(cb);
    blf_reverse_elems(cb->buf, cb->elem_size, 0, new_begin_logical_idx);
    blf_reverse_elems(cb->buf, cb->elem_size, new_begin_logical_idx, cb->count);
    blf_reverse_elems(cb->buf, cb->elem_size, 0, cb->count);
    return true;
}
/* --- End blf_ring.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BLF_IMPLEMENTATION_INCLUDED */
#endif /* BLF_IMPLEMENTATION */
