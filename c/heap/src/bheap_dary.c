/*
 * bheap_dary.c - Contiguous configurable-arity D-ary Heap with stable handles
 */

#include "bheap_internal.h"

static inline uint8_t *bheap_dary_elem_ptr(const bheap_dary_t *h, size_t pos) {
    return h->data + pos * h->elem_size;
}

static bheap_err_t bheap_dary_grow_slots(bheap_dary_t *h, size_t min_slots) {
    if (min_slots <= h->slots_cap) {
        return BHEAP_OK;
    }
    size_t new_cap = (h->slots_cap == 0u) ? 16u : h->slots_cap;
    while (new_cap < min_slots) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = min_slots;
            break;
        }
        new_cap *= 2u;
    }

    size_t new_bytes = 0u;
    if (bheap_mul_overflow(new_cap, sizeof(bheap_dary_slot_t), &new_bytes)) {
        return BHEAP_ERR_OVERFLOW;
    }

    bheap_dary_slot_t *new_slots = (bheap_dary_slot_t *)bheap_mem_alloc(h->alloc, new_bytes);
    if (!new_slots) {
        return BHEAP_ERR_OOM;
    }

    if (h->slots && h->slots_cap > 0u) {
        memcpy(new_slots, h->slots, h->slots_cap * sizeof(bheap_dary_slot_t));
        bheap_mem_free(h->alloc, h->slots, h->slots_cap * sizeof(bheap_dary_slot_t));
    }

    /* Link newly added slots onto `free_slot_head` in ascending order */
    for (size_t i = new_cap; i > h->slots_cap; --i) {
        size_t idx                 = i - 1u;
        new_slots[idx].pos_or_next = h->free_slot_head;
        new_slots[idx].gen         = 1u;
        new_slots[idx].in_use      = false;
        h->free_slot_head          = idx;
    }

    h->slots     = new_slots;
    h->slots_cap = new_cap;
    return BHEAP_OK;
}

static bheap_err_t bheap_dary_acquire_slot(bheap_dary_t *h, size_t heap_pos, size_t *out_slot) {
    if (h->free_slot_head == BHEAP_DARY_INVALID_SLOT) {
        bheap_err_t err = bheap_dary_grow_slots(h, h->slots_cap + 1u);
        if (err != BHEAP_OK) {
            return err;
        }
    }
    size_t s                  = h->free_slot_head;
    h->free_slot_head         = h->slots[s].pos_or_next;
    h->slots[s].pos_or_next   = heap_pos;
    h->slots[s].in_use        = true;
    h->heap_to_slot[heap_pos] = s;
    *out_slot                 = s;
    return BHEAP_OK;
}

static void bheap_dary_release_slot(bheap_dary_t *h, size_t s) {
    h->slots[s].in_use      = false;
    h->slots[s].gen        += 1u;
    h->slots[s].pos_or_next = h->free_slot_head;
    h->free_slot_head       = s;
}

static void bheap_dary_sift_up(bheap_dary_t *h, size_t pos) {
    if (pos == 0u) {
        return;
    }
    const size_t d           = h->arity;
    const size_t esz         = h->elem_size;
    uint8_t     *moving_elem = h->scratch;
    size_t       moving_slot = h->track_handles ? h->heap_to_slot[pos] : 0u;

    memcpy(moving_elem, bheap_dary_elem_ptr(h, pos), esz);

    size_t hole = pos;
    while (hole > 0u) {
        size_t   parent     = (hole - 1u) / d;
        uint8_t *parent_ptr = bheap_dary_elem_ptr(h, parent);
        if (h->cmp(moving_elem, parent_ptr, h->user_ctx) >= 0) {
            break;
        }
        memcpy(bheap_dary_elem_ptr(h, hole), parent_ptr, esz);
        if (h->track_handles) {
            size_t pslot                 = h->heap_to_slot[parent];
            h->heap_to_slot[hole]        = pslot;
            h->slots[pslot].pos_or_next  = hole;
        }
        hole = parent;
    }

    if (hole != pos) {
        memcpy(bheap_dary_elem_ptr(h, hole), moving_elem, esz);
        if (h->track_handles) {
            h->heap_to_slot[hole]             = moving_slot;
            h->slots[moving_slot].pos_or_next = hole;
        }
    }
}

static void bheap_dary_sift_down(bheap_dary_t *h, size_t pos) {
    const size_t n = h->size;
    if (pos >= n) {
        return;
    }
    const size_t d           = h->arity;
    const size_t esz         = h->elem_size;
    uint8_t     *moving_elem = h->scratch;
    size_t       moving_slot = h->track_handles ? h->heap_to_slot[pos] : 0u;

    memcpy(moving_elem, bheap_dary_elem_ptr(h, pos), esz);

    size_t hole = pos;
    for (;;) {
        /* Guard `hole * d + 1` against overflow */
        if (hole > (n - 1u) / d) {
            break;
        }
        size_t first_child = hole * d + 1u;
        if (first_child >= n) {
            break;
        }
        size_t max_rem  = n - first_child;
        size_t span     = (max_rem < d) ? max_rem : d;
        size_t best     = first_child;
        uint8_t *best_p = bheap_dary_elem_ptr(h, best);

        for (size_t k = 1u; k < span; ++k) {
            size_t   cand   = first_child + k;
            uint8_t *cand_p = bheap_dary_elem_ptr(h, cand);
            if (h->cmp(cand_p, best_p, h->user_ctx) < 0) {
                best   = cand;
                best_p = cand_p;
            }
        }

        if (h->cmp(best_p, moving_elem, h->user_ctx) >= 0) {
            break;
        }

        memcpy(bheap_dary_elem_ptr(h, hole), best_p, esz);
        if (h->track_handles) {
            size_t bslot                = h->heap_to_slot[best];
            h->heap_to_slot[hole]       = bslot;
            h->slots[bslot].pos_or_next = hole;
        }
        hole = best;
    }

    if (hole != pos) {
        memcpy(bheap_dary_elem_ptr(h, hole), moving_elem, esz);
        if (h->track_handles) {
            h->heap_to_slot[hole]             = moving_slot;
            h->slots[moving_slot].pos_or_next = hole;
        }
    }
}

static void bheap_dary_restore_at(bheap_dary_t *h, size_t pos) {
    if (pos > 0u) {
        size_t parent = (pos - 1u) / h->arity;
        if (h->cmp(bheap_dary_elem_ptr(h, pos), bheap_dary_elem_ptr(h, parent), h->user_ctx) < 0) {
            bheap_dary_sift_up(h, pos);
            return;
        }
    }
    bheap_dary_sift_down(h, pos);
}

/* -------------------------------------------------------------------------
 * Public D-ary Heap API
 * ------------------------------------------------------------------------- */
BHEAP_API bheap_err_t bheap_dary_init(bheap_dary_t  *h,
                                      size_t         arity,
                                      size_t         elem_size,
                                      bool           track_handles,
                                      bheap_cmp_fn   cmp,
                                      void          *user_ctx,
                                      bheap_alloc_t *alloc) {
    if (!h || arity < 2u || elem_size == 0u || !cmp) {
        return BHEAP_ERR_INVALID_ARG;
    }
    memset(h, 0, sizeof(*h));
    h->arity          = arity;
    h->elem_size      = elem_size;
    h->track_handles  = track_handles;
    h->free_slot_head = BHEAP_DARY_INVALID_SLOT;
    h->cmp            = cmp;
    h->user_ctx       = user_ctx;
    h->alloc          = bheap_resolve_alloc(alloc);

    h->scratch = (uint8_t *)bheap_mem_alloc(h->alloc, elem_size);
    if (!h->scratch) {
        memset(h, 0, sizeof(*h));
        return BHEAP_ERR_OOM;
    }
    return BHEAP_OK;
}

BHEAP_API void bheap_dary_clear(bheap_dary_t *h) {
    if (!h) {
        return;
    }
    if (h->track_handles && h->heap_to_slot && h->slots) {
        for (size_t i = 0u; i < h->size; ++i) {
            bheap_dary_release_slot(h, h->heap_to_slot[i]);
        }
    }
    h->size = 0u;
}

BHEAP_API void bheap_dary_destroy(bheap_dary_t *h) {
    if (!h) {
        return;
    }
    if (h->alloc) {
        if (h->data) {
            bheap_mem_free(h->alloc, h->data, h->capacity * h->elem_size);
        }
        if (h->scratch) {
            bheap_mem_free(h->alloc, h->scratch, h->elem_size);
        }
        if (h->heap_to_slot) {
            bheap_mem_free(h->alloc, h->heap_to_slot, h->capacity * sizeof(size_t));
        }
        if (h->slots) {
            bheap_mem_free(h->alloc, h->slots, h->slots_cap * sizeof(bheap_dary_slot_t));
        }
    }
    memset(h, 0, sizeof(*h));
}

BHEAP_API bheap_err_t bheap_dary_reserve(bheap_dary_t *h, size_t min_capacity) {
    if (!h || h->elem_size == 0u) {
        return BHEAP_ERR_INVALID_ARG;
    }
    if (min_capacity <= h->capacity) {
        return BHEAP_OK;
    }

    size_t new_cap = (h->capacity == 0u) ? 16u : h->capacity;
    while (new_cap < min_capacity) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = min_capacity;
            break;
        }
        new_cap *= 2u;
    }

    size_t data_bytes = 0u;
    if (bheap_mul_overflow(new_cap, h->elem_size, &data_bytes)) {
        return BHEAP_ERR_OVERFLOW;
    }

    size_t map_bytes = 0u;
    if (h->track_handles && bheap_mul_overflow(new_cap, sizeof(size_t), &map_bytes)) {
        return BHEAP_ERR_OVERFLOW;
    }

    uint8_t *new_data = (uint8_t *)bheap_mem_alloc(h->alloc, data_bytes);
    if (!new_data) {
        return BHEAP_ERR_OOM;
    }

    size_t *new_map = NULL;
    if (h->track_handles) {
        new_map = (size_t *)bheap_mem_alloc(h->alloc, map_bytes);
        if (!new_map) {
            bheap_mem_free(h->alloc, new_data, data_bytes);
            return BHEAP_ERR_OOM;
        }
        bheap_err_t serr = bheap_dary_grow_slots(h, new_cap);
        if (serr != BHEAP_OK) {
            bheap_mem_free(h->alloc, new_map, map_bytes);
            bheap_mem_free(h->alloc, new_data, data_bytes);
            return serr;
        }
    }

    if (h->size > 0u) {
        memcpy(new_data, h->data, h->size * h->elem_size);
        if (h->track_handles) {
            memcpy(new_map, h->heap_to_slot, h->size * sizeof(size_t));
        }
    }

    if (h->data) {
        bheap_mem_free(h->alloc, h->data, h->capacity * h->elem_size);
    }
    if (h->heap_to_slot) {
        bheap_mem_free(h->alloc, h->heap_to_slot, h->capacity * sizeof(size_t));
    }

    h->data         = new_data;
    h->heap_to_slot = new_map;
    h->capacity     = new_cap;
    return BHEAP_OK;
}

BHEAP_API size_t bheap_dary_size(const bheap_dary_t *h) {
    return h ? h->size : 0u;
}

BHEAP_API size_t bheap_dary_capacity(const bheap_dary_t *h) {
    return h ? h->capacity : 0u;
}

BHEAP_API size_t bheap_dary_arity(const bheap_dary_t *h) {
    return h ? h->arity : 0u;
}

BHEAP_API bool bheap_dary_empty(const bheap_dary_t *h) {
    return !h || h->size == 0u;
}

BHEAP_API const void *bheap_dary_top(const bheap_dary_t *h) {
    if (!h || h->size == 0u) {
        return NULL;
    }
    return h->data;
}

BHEAP_API bool bheap_dary_handle_is_valid(const bheap_dary_t *h, bheap_dary_handle_t handle) {
    if (!h || !h->track_handles || !h->slots || handle.slot >= h->slots_cap) {
        return false;
    }
    const bheap_dary_slot_t *s = &h->slots[handle.slot];
    return s->in_use && s->gen == handle.gen && s->pos_or_next < h->size;
}

BHEAP_API const void *bheap_dary_handle_value(const bheap_dary_t *h, bheap_dary_handle_t handle) {
    if (!bheap_dary_handle_is_valid(h, handle)) {
        return NULL;
    }
    return bheap_dary_elem_ptr(h, h->slots[handle.slot].pos_or_next);
}

BHEAP_API bheap_err_t bheap_dary_push(bheap_dary_t        *h,
                                      const void          *elem,
                                      bheap_dary_handle_t *out_handle) {
    if (!h || !elem || h->elem_size == 0u) {
        return BHEAP_ERR_INVALID_ARG;
    }
    if (h->size == h->capacity) {
        bheap_err_t err = bheap_dary_reserve(h, h->size + 1u);
        if (err != BHEAP_OK) {
            return err;
        }
    }

    size_t pos  = h->size;
    size_t slot = BHEAP_DARY_INVALID_SLOT;
    if (h->track_handles) {
        bheap_err_t serr = bheap_dary_acquire_slot(h, pos, &slot);
        if (serr != BHEAP_OK) {
            return serr;
        }
    }

    memcpy(bheap_dary_elem_ptr(h, pos), elem, h->elem_size);
    h->size++;
    bheap_dary_sift_up(h, pos);

    if (out_handle) {
        if (h->track_handles) {
            out_handle->slot = slot;
            out_handle->gen  = h->slots[slot].gen;
        } else {
            out_handle->slot = BHEAP_DARY_INVALID_SLOT;
            out_handle->gen  = 0u;
        }
    }
    return BHEAP_OK;
}

BHEAP_API bheap_err_t bheap_dary_pop(bheap_dary_t *h, void *out_elem) {
    if (!h) {
        return BHEAP_ERR_INVALID_ARG;
    }
    if (h->size == 0u) {
        return BHEAP_ERR_EMPTY;
    }
    if (out_elem) {
        memcpy(out_elem, h->data, h->elem_size);
    }
    if (h->track_handles) {
        bheap_dary_release_slot(h, h->heap_to_slot[0]);
    }
    h->size--;
    if (h->size > 0u) {
        memcpy(h->data, bheap_dary_elem_ptr(h, h->size), h->elem_size);
        if (h->track_handles) {
            size_t moved_slot                 = h->heap_to_slot[h->size];
            h->heap_to_slot[0]                = moved_slot;
            h->slots[moved_slot].pos_or_next  = 0u;
        }
        bheap_dary_sift_down(h, 0u);
    }
    return BHEAP_OK;
}

BHEAP_API bheap_err_t bheap_dary_update(bheap_dary_t        *h,
                                        bheap_dary_handle_t  handle,
                                        const void          *new_elem) {
    if (!h || !new_elem) {
        return BHEAP_ERR_INVALID_ARG;
    }
    if (!bheap_dary_handle_is_valid(h, handle)) {
        return BHEAP_ERR_STALE_HANDLE;
    }
    size_t   pos = h->slots[handle.slot].pos_or_next;
    uint8_t *cur = bheap_dary_elem_ptr(h, pos);
    int      c   = h->cmp(new_elem, cur, h->user_ctx);
    memcpy(cur, new_elem, h->elem_size);
    if (c < 0) {
        bheap_dary_sift_up(h, pos);
    } else if (c > 0) {
        bheap_dary_sift_down(h, pos);
    }
    return BHEAP_OK;
}

BHEAP_API bheap_err_t bheap_dary_decrease_key(bheap_dary_t        *h,
                                              bheap_dary_handle_t  handle,
                                              const void          *new_elem) {
    return bheap_dary_update(h, handle, new_elem);
}

BHEAP_API bheap_err_t bheap_dary_increase_key(bheap_dary_t        *h,
                                              bheap_dary_handle_t  handle,
                                              const void          *new_elem) {
    return bheap_dary_update(h, handle, new_elem);
}

BHEAP_API bheap_err_t bheap_dary_erase(bheap_dary_t        *h,
                                       bheap_dary_handle_t  handle,
                                       void                *out_elem) {
    if (!h) {
        return BHEAP_ERR_INVALID_ARG;
    }
    if (!bheap_dary_handle_is_valid(h, handle)) {
        return BHEAP_ERR_STALE_HANDLE;
    }
    size_t pos = h->slots[handle.slot].pos_or_next;
    if (out_elem) {
        memcpy(out_elem, bheap_dary_elem_ptr(h, pos), h->elem_size);
    }
    bheap_dary_release_slot(h, handle.slot);
    h->size--;
    if (pos < h->size) {
        memcpy(bheap_dary_elem_ptr(h, pos), bheap_dary_elem_ptr(h, h->size), h->elem_size);
        size_t moved_slot                = h->heap_to_slot[h->size];
        h->heap_to_slot[pos]             = moved_slot;
        h->slots[moved_slot].pos_or_next = pos;
        bheap_dary_restore_at(h, pos);
    }
    return BHEAP_OK;
}
