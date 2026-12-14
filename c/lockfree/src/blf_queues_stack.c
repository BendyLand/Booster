/*
 * blf_queues_stack.c - C11 <stdatomic.h> wait-free spsc_queue, lock-free Vyukov
 *                      bounded MPMC queue, and ABA-safe lock-free MPMC stack
 */

#include "blf_internal.h"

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
