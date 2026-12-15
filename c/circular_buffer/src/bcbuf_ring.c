/*
 * bcbuf_ring.c - Generic typed fixed-capacity overwriting Boost.Circular_Buffer
 */

#include "bcbuf_internal.h"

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
