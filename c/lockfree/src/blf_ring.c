/*
 * blf_ring.c - Overwriting power-of-two ring buffer & Boost.Circular_Buffer
 */

#include "blf_internal.h"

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
