/*
 * bcont_vec.c - Contiguous & specialized vectors + SSO string
 *
 * Mirrors Boost.Container:
 *   - vector, small_vector, static_vector, devector, stable_vector, string
 */

#include "bcont_internal.h"

/* =========================================================================
 * 1. vector (bcont_vec_t)
 * ========================================================================= */
BCONT_API bool bcont_vec_init(bcont_vec_t *v, size_t elem_size, bcont_alloc_t *alloc) {
    if (!v || elem_size == 0) return false;
    v->data = NULL;
    v->size = 0;
    v->cap = 0;
    v->elem_size = elem_size;
    v->alloc = bc_resolve_alloc(alloc);
    return true;
}

BCONT_API void bcont_vec_destroy(bcont_vec_t *v) {
    if (!v) return;
    if (v->data) {
        bc_free(v->alloc, v->data, v->cap * v->elem_size);
    }
    v->data = NULL;
    v->size = 0;
    v->cap = 0;
}

BCONT_API void   bcont_vec_clear(bcont_vec_t *v)            { if (v) v->size = 0; }
BCONT_API size_t bcont_vec_size(const bcont_vec_t *v)       { return v ? v->size : 0; }
BCONT_API size_t bcont_vec_capacity(const bcont_vec_t *v)   { return v ? v->cap : 0; }
BCONT_API bool   bcont_vec_empty(const bcont_vec_t *v)      { return !v || v->size == 0; }
BCONT_API void  *bcont_vec_data(const bcont_vec_t *v)       { return v ? v->data : NULL; }

BCONT_API void *bcont_vec_at(const bcont_vec_t *v, size_t idx) {
    if (!v || idx >= v->size) return NULL;
    return v->data + idx * v->elem_size;
}

BCONT_API void *bcont_vec_front(const bcont_vec_t *v) {
    return (v && v->size > 0) ? v->data : NULL;
}

BCONT_API void *bcont_vec_back(const bcont_vec_t *v) {
    return (v && v->size > 0) ? (v->data + (v->size - 1u) * v->elem_size) : NULL;
}

BCONT_API bool bcont_vec_reserve(bcont_vec_t *v, size_t new_cap) {
    if (!v) return false;
    if (new_cap <= v->cap) return true;
    unsigned char *nd = (unsigned char *)bc_alloc(v->alloc, new_cap * v->elem_size);
    if (!nd) return false;
    if (v->size > 0 && v->data) {
        memcpy(nd, v->data, v->size * v->elem_size);
    }
    if (v->data) {
        bc_free(v->alloc, v->data, v->cap * v->elem_size);
    }
    v->data = nd;
    v->cap = new_cap;
    return true;
}

BCONT_API bool bcont_vec_shrink_to_fit(bcont_vec_t *v) {
    if (!v) return false;
    if (v->size == v->cap) return true;
    if (v->size == 0) {
        bc_free(v->alloc, v->data, v->cap * v->elem_size);
        v->data = NULL;
        v->cap = 0;
        return true;
    }
    unsigned char *nd = (unsigned char *)bc_alloc(v->alloc, v->size * v->elem_size);
    if (!nd) return false;
    memcpy(nd, v->data, v->size * v->elem_size);
    bc_free(v->alloc, v->data, v->cap * v->elem_size);
    v->data = nd;
    v->cap = v->size;
    return true;
}

BCONT_API bool bcont_vec_resize(bcont_vec_t *v, size_t new_size, const void *fill_elem) {
    if (!v) return false;
    if (new_size <= v->size) {
        v->size = new_size;
        return true;
    }
    if (new_size > v->cap) {
        size_t ncap = v->cap ? v->cap * 2u : 8u;
        if (ncap < new_size) ncap = new_size;
        if (!bcont_vec_reserve(v, ncap)) return false;
    }
    if (fill_elem) {
        for (size_t i = v->size; i < new_size; ++i) {
            memcpy(v->data + i * v->elem_size, fill_elem, v->elem_size);
        }
    } else {
        memset(v->data + v->size * v->elem_size, 0, (new_size - v->size) * v->elem_size);
    }
    v->size = new_size;
    return true;
}

BCONT_API bool bcont_vec_push_back(bcont_vec_t *v, const void *elem) {
    return bcont_vec_insert(v, v ? v->size : 0, elem, 1u);
}

BCONT_API bool bcont_vec_pop_back(bcont_vec_t *v, void *out_elem) {
    if (!v || v->size == 0) return false;
    v->size--;
    if (out_elem) memcpy(out_elem, v->data + v->size * v->elem_size, v->elem_size);
    return true;
}

BCONT_API bool bcont_vec_insert(bcont_vec_t *v, size_t idx, const void *elems, size_t count) {
    if (!v || idx > v->size || (count > 0 && !elems)) return false;
    if (count == 0) return true;

    /* Copy input temporarily if `elems` aliases inside `v->data` */
    unsigned char *alias_buf = NULL;
    if (v->data && (const unsigned char *)elems >= v->data &&
        (const unsigned char *)elems < v->data + v->cap * v->elem_size) {
        alias_buf = (unsigned char *)bc_alloc(v->alloc, count * v->elem_size);
        if (!alias_buf) return false;
        memcpy(alias_buf, elems, count * v->elem_size);
        elems = alias_buf;
    }

    if (v->size + count > v->cap) {
        size_t ncap = v->cap ? v->cap * 2u : 8u;
        while (ncap < v->size + count) ncap *= 2u;
        if (!bcont_vec_reserve(v, ncap)) {
            if (alias_buf) bc_free(v->alloc, alias_buf, count * v->elem_size);
            return false;
        }
    }

    if (idx < v->size) {
        memmove(v->data + (idx + count) * v->elem_size,
                v->data + idx * v->elem_size,
                (v->size - idx) * v->elem_size);
    }
    memcpy(v->data + idx * v->elem_size, elems, count * v->elem_size);
    v->size += count;

    if (alias_buf) bc_free(v->alloc, alias_buf, count * v->elem_size);
    return true;
}

BCONT_API bool bcont_vec_erase(bcont_vec_t *v, size_t idx, size_t count) {
    if (!v || idx > v->size || count > v->size - idx) return false;
    if (count == 0) return true;
    size_t tail = v->size - (idx + count);
    if (tail > 0) {
        memmove(v->data + idx * v->elem_size,
                v->data + (idx + count) * v->elem_size,
                tail * v->elem_size);
    }
    v->size -= count;
    return true;
}

/* =========================================================================
 * 2. small_vector (bcont_small_vec_t - SBO inline buffer + heap spillover)
 * ========================================================================= */
BCONT_API bool bcont_small_vec_init(
    bcont_small_vec_t *sv,
    size_t             elem_size,
    void              *inline_buf,
    size_t             inline_cap_elems,
    bcont_alloc_t     *alloc)
{
    if (!sv || elem_size == 0 || (inline_cap_elems > 0 && !inline_buf)) return false;
    sv->inline_buf = (unsigned char *)inline_buf;
    sv->inline_cap = inline_buf ? inline_cap_elems : 0;
    sv->data       = sv->inline_buf;
    sv->size       = 0;
    sv->cap        = sv->inline_cap;
    sv->elem_size  = elem_size;
    sv->alloc      = bc_resolve_alloc(alloc);
    return true;
}

BCONT_API void bcont_small_vec_destroy(bcont_small_vec_t *sv) {
    if (!sv) return;
    if (sv->data && sv->data != sv->inline_buf) {
        bc_free(sv->alloc, sv->data, sv->cap * sv->elem_size);
    }
    sv->data = sv->inline_buf;
    sv->cap  = sv->inline_cap;
    sv->size = 0;
}

BCONT_API void   bcont_small_vec_clear(bcont_small_vec_t *sv)            { if (sv) sv->size = 0; }
BCONT_API size_t bcont_small_vec_size(const bcont_small_vec_t *sv)       { return sv ? sv->size : 0; }
BCONT_API size_t bcont_small_vec_capacity(const bcont_small_vec_t *sv)   { return sv ? sv->cap : 0; }
BCONT_API bool   bcont_small_vec_is_inline(const bcont_small_vec_t *sv)  { return sv && sv->data == sv->inline_buf; }
BCONT_API void  *bcont_small_vec_data(const bcont_small_vec_t *sv)       { return sv ? sv->data : NULL; }

BCONT_API void *bcont_small_vec_at(const bcont_small_vec_t *sv, size_t idx) {
    if (!sv || idx >= sv->size) return NULL;
    return sv->data + idx * sv->elem_size;
}

BCONT_API bool bcont_small_vec_reserve(bcont_small_vec_t *sv, size_t new_cap) {
    if (!sv) return false;
    if (new_cap <= sv->cap) return true;
    unsigned char *nd = (unsigned char *)bc_alloc(sv->alloc, new_cap * sv->elem_size);
    if (!nd) return false;
    if (sv->size > 0 && sv->data) {
        memcpy(nd, sv->data, sv->size * sv->elem_size);
    }
    if (sv->data && sv->data != sv->inline_buf) {
        bc_free(sv->alloc, sv->data, sv->cap * sv->elem_size);
    }
    sv->data = nd;
    sv->cap  = new_cap;
    return true;
}

BCONT_API bool bcont_small_vec_shrink_to_fit(bcont_small_vec_t *sv) {
    if (!sv) return false;
    if (sv->data == sv->inline_buf) return true;
    if (sv->size <= sv->inline_cap) {
        /* Move back into inline SBO buffer! */
        if (sv->size > 0) {
            memcpy(sv->inline_buf, sv->data, sv->size * sv->elem_size);
        }
        bc_free(sv->alloc, sv->data, sv->cap * sv->elem_size);
        sv->data = sv->inline_buf;
        sv->cap  = sv->inline_cap;
        return true;
    }
    if (sv->size == sv->cap) return true;
    unsigned char *nd = (unsigned char *)bc_alloc(sv->alloc, sv->size * sv->elem_size);
    if (!nd) return false;
    memcpy(nd, sv->data, sv->size * sv->elem_size);
    bc_free(sv->alloc, sv->data, sv->cap * sv->elem_size);
    sv->data = nd;
    sv->cap  = sv->size;
    return true;
}

BCONT_API bool bcont_small_vec_insert(bcont_small_vec_t *sv, size_t idx, const void *elem) {
    if (!sv || !elem || idx > sv->size) return false;
    if (sv->size == sv->cap) {
        size_t ncap = sv->cap ? sv->cap * 2u : 8u;
        if (!bcont_small_vec_reserve(sv, ncap)) return false;
    }
    if (idx < sv->size) {
        memmove(sv->data + (idx + 1u) * sv->elem_size,
                sv->data + idx * sv->elem_size,
                (sv->size - idx) * sv->elem_size);
    }
    memcpy(sv->data + idx * sv->elem_size, elem, sv->elem_size);
    sv->size++;
    return true;
}

BCONT_API bool bcont_small_vec_push_back(bcont_small_vec_t *sv, const void *elem) {
    return bcont_small_vec_insert(sv, sv ? sv->size : 0, elem);
}

BCONT_API bool bcont_small_vec_pop_back(bcont_small_vec_t *sv, void *out_elem) {
    if (!sv || sv->size == 0) return false;
    sv->size--;
    if (out_elem) memcpy(out_elem, sv->data + sv->size * sv->elem_size, sv->elem_size);
    return true;
}

BCONT_API bool bcont_small_vec_erase(bcont_small_vec_t *sv, size_t idx) {
    if (!sv || idx >= sv->size) return false;
    if (idx + 1u < sv->size) {
        memmove(sv->data + idx * sv->elem_size,
                sv->data + (idx + 1u) * sv->elem_size,
                (sv->size - idx - 1u) * sv->elem_size);
    }
    sv->size--;
    return true;
}

/* =========================================================================
 * 3. static_vector (bcont_static_vec_t - zero heap fixed capacity)
 * ========================================================================= */
BCONT_API bool bcont_static_vec_init(bcont_static_vec_t *stv, size_t elem_size, void *storage_buf, size_t max_cap_elems) {
    if (!stv || elem_size == 0 || (max_cap_elems > 0 && !storage_buf)) return false;
    stv->buf       = (unsigned char *)storage_buf;
    stv->size      = 0;
    stv->max_cap   = max_cap_elems;
    stv->elem_size = elem_size;
    return true;
}

BCONT_API void   bcont_static_vec_clear(bcont_static_vec_t *stv)          { if (stv) stv->size = 0; }
BCONT_API size_t bcont_static_vec_size(const bcont_static_vec_t *stv)     { return stv ? stv->size : 0; }
BCONT_API size_t bcont_static_vec_capacity(const bcont_static_vec_t *stv) { return stv ? stv->max_cap : 0; }
BCONT_API bool   bcont_static_vec_full(const bcont_static_vec_t *stv)     { return stv && stv->size == stv->max_cap; }
BCONT_API void  *bcont_static_vec_data(const bcont_static_vec_t *stv)     { return stv ? stv->buf : NULL; }

BCONT_API void *bcont_static_vec_at(const bcont_static_vec_t *stv, size_t idx) {
    if (!stv || idx >= stv->size) return NULL;
    return stv->buf + idx * stv->elem_size;
}

BCONT_API bool bcont_static_vec_insert(bcont_static_vec_t *stv, size_t idx, const void *elem) {
    if (!stv || !elem || idx > stv->size || stv->size >= stv->max_cap) return false;
    if (idx < stv->size) {
        memmove(stv->buf + (idx + 1u) * stv->elem_size,
                stv->buf + idx * stv->elem_size,
                (stv->size - idx) * stv->elem_size);
    }
    memcpy(stv->buf + idx * stv->elem_size, elem, stv->elem_size);
    stv->size++;
    return true;
}

BCONT_API bool bcont_static_vec_push_back(bcont_static_vec_t *stv, const void *elem) {
    return bcont_static_vec_insert(stv, stv ? stv->size : 0, elem);
}

BCONT_API bool bcont_static_vec_pop_back(bcont_static_vec_t *stv, void *out_elem) {
    if (!stv || stv->size == 0) return false;
    stv->size--;
    if (out_elem) memcpy(out_elem, stv->buf + stv->size * stv->elem_size, stv->elem_size);
    return true;
}

BCONT_API bool bcont_static_vec_erase(bcont_static_vec_t *stv, size_t idx) {
    if (!stv || idx >= stv->size) return false;
    if (idx + 1u < stv->size) {
        memmove(stv->buf + idx * stv->elem_size,
                stv->buf + (idx + 1u) * stv->elem_size,
                (stv->size - idx - 1u) * stv->elem_size);
    }
    stv->size--;
    return true;
}

/* =========================================================================
 * 4. devector (bcont_devector_t - double-ended contiguous vector)
 * ========================================================================= */
BCONT_API bool bcont_devector_init(bcont_devector_t *dv, size_t elem_size, bcont_alloc_t *alloc) {
    if (!dv || elem_size == 0) return false;
    dv->buf = NULL;
    dv->cap = 0;
    dv->front_idx = 0;
    dv->size = 0;
    dv->elem_size = elem_size;
    dv->alloc = bc_resolve_alloc(alloc);
    return true;
}

BCONT_API void bcont_devector_destroy(bcont_devector_t *dv) {
    if (!dv) return;
    if (dv->buf) bc_free(dv->alloc, dv->buf, dv->cap * dv->elem_size);
    dv->buf = NULL;
    dv->cap = 0;
    dv->front_idx = 0;
    dv->size = 0;
}

BCONT_API void bcont_devector_clear(bcont_devector_t *dv) {
    if (!dv) return;
    dv->size = 0;
    dv->front_idx = dv->cap / 2u;
}

BCONT_API size_t bcont_devector_size(const bcont_devector_t *dv) {
    return dv ? dv->size : 0;
}

BCONT_API size_t bcont_devector_front_free_capacity(const bcont_devector_t *dv) {
    return dv ? dv->front_idx : 0;
}

BCONT_API size_t bcont_devector_back_free_capacity(const bcont_devector_t *dv) {
    return dv ? (dv->cap - (dv->front_idx + dv->size)) : 0;
}

BCONT_API void *bcont_devector_data(const bcont_devector_t *dv) {
    if (!dv || !dv->buf) return NULL;
    return dv->buf + dv->front_idx * dv->elem_size;
}

BCONT_API void *bcont_devector_at(const bcont_devector_t *dv, size_t idx) {
    if (!dv || idx >= dv->size) return NULL;
    return dv->buf + (dv->front_idx + idx) * dv->elem_size;
}

static bool bc_devector_grow_or_recenter(bcont_devector_t *dv, bool need_front) {
    /* If slack >= size exists on the opposite side, recenter in-place without allocation */
    if (dv->cap > dv->size + 1u) {
        size_t free_total = dv->cap - dv->size;
        size_t new_front  = need_front ? ((free_total + 1u) / 2u) : (free_total / 2u);
        if ((need_front && new_front > 0) || (!need_front && new_front + dv->size < dv->cap)) {
            if (dv->size > 0) {
                memmove(dv->buf + new_front * dv->elem_size,
                        dv->buf + dv->front_idx * dv->elem_size,
                        dv->size * dv->elem_size);
            }
            dv->front_idx = new_front;
            return true;
        }
    }

    size_t ncap = dv->cap ? dv->cap * 2u : 16u;
    unsigned char *nb = (unsigned char *)bc_alloc(dv->alloc, ncap * dv->elem_size);
    if (!nb) return false;

    size_t free_total = ncap - dv->size;
    size_t new_front  = need_front ? ((free_total + 1u) / 2u) : (free_total / 2u);
    if (dv->size > 0 && dv->buf) {
        memcpy(nb + new_front * dv->elem_size,
               dv->buf + dv->front_idx * dv->elem_size,
               dv->size * dv->elem_size);
    }
    if (dv->buf) bc_free(dv->alloc, dv->buf, dv->cap * dv->elem_size);
    dv->buf = nb;
    dv->cap = ncap;
    dv->front_idx = new_front;
    return true;
}

BCONT_API bool bcont_devector_push_front(bcont_devector_t *dv, const void *elem) {
    if (!dv || !elem) return false;
    if (dv->front_idx == 0) {
        if (!bc_devector_grow_or_recenter(dv, true)) return false;
    }
    dv->front_idx--;
    memcpy(dv->buf + dv->front_idx * dv->elem_size, elem, dv->elem_size);
    dv->size++;
    return true;
}

BCONT_API bool bcont_devector_push_back(bcont_devector_t *dv, const void *elem) {
    if (!dv || !elem) return false;
    if (dv->front_idx + dv->size >= dv->cap) {
        if (!bc_devector_grow_or_recenter(dv, false)) return false;
    }
    memcpy(dv->buf + (dv->front_idx + dv->size) * dv->elem_size, elem, dv->elem_size);
    dv->size++;
    return true;
}

BCONT_API bool bcont_devector_pop_front(bcont_devector_t *dv, void *out_elem) {
    if (!dv || dv->size == 0) return false;
    if (out_elem) memcpy(out_elem, dv->buf + dv->front_idx * dv->elem_size, dv->elem_size);
    dv->front_idx++;
    dv->size--;
    return true;
}

BCONT_API bool bcont_devector_pop_back(bcont_devector_t *dv, void *out_elem) {
    if (!dv || dv->size == 0) return false;
    dv->size--;
    if (out_elem) memcpy(out_elem, dv->buf + (dv->front_idx + dv->size) * dv->elem_size, dv->elem_size);
    return true;
}

/* =========================================================================
 * 5. stable_vector (bcont_stable_vec_t - O(1) random access + pointer stability)
 * ========================================================================= */
BCONT_API bool bcont_stable_vec_init(bcont_stable_vec_t *sv, size_t elem_size, bcont_alloc_t *alloc) {
    if (!sv || elem_size == 0) return false;
    sv->slots = NULL;
    sv->size = 0;
    sv->cap = 0;
    sv->elem_size = elem_size;
    sv->alloc = bc_resolve_alloc(alloc);
    return true;
}

BCONT_API void bcont_stable_vec_clear(bcont_stable_vec_t *sv) {
    if (!sv) return;
    for (size_t i = 0; i < sv->size; ++i) {
        bc_free(sv->alloc, sv->slots[i], sv->elem_size);
    }
    sv->size = 0;
}

BCONT_API void bcont_stable_vec_destroy(bcont_stable_vec_t *sv) {
    if (!sv) return;
    bcont_stable_vec_clear(sv);
    if (sv->slots) {
        bc_free(sv->alloc, sv->slots, sv->cap * sizeof(void *));
    }
    sv->slots = NULL;
    sv->cap = 0;
}

BCONT_API size_t bcont_stable_vec_size(const bcont_stable_vec_t *sv) {
    return sv ? sv->size : 0;
}

BCONT_API void *bcont_stable_vec_at(const bcont_stable_vec_t *sv, size_t idx) {
    if (!sv || idx >= sv->size) return NULL;
    return sv->slots[idx];
}

BCONT_API bool bcont_stable_vec_reserve(bcont_stable_vec_t *sv, size_t new_cap) {
    if (!sv) return false;
    if (new_cap <= sv->cap) return true;
    void **ns = (void **)bc_alloc(sv->alloc, new_cap * sizeof(void *));
    if (!ns) return false;
    if (sv->size > 0 && sv->slots) {
        memcpy(ns, sv->slots, sv->size * sizeof(void *));
    }
    if (sv->slots) {
        bc_free(sv->alloc, sv->slots, sv->cap * sizeof(void *));
    }
    sv->slots = ns;
    sv->cap = new_cap;
    return true;
}

BCONT_API void *bcont_stable_vec_insert(bcont_stable_vec_t *sv, size_t idx, const void *elem) {
    if (!sv || !elem || idx > sv->size) return NULL;
    if (sv->size == sv->cap) {
        size_t ncap = sv->cap ? sv->cap * 2u : 8u;
        if (!bcont_stable_vec_reserve(sv, ncap)) return NULL;
    }
    void *node = bc_alloc(sv->alloc, sv->elem_size);
    if (!node) return NULL;
    memcpy(node, elem, sv->elem_size);

    if (idx < sv->size) {
        memmove(&sv->slots[idx + 1u], &sv->slots[idx], (sv->size - idx) * sizeof(void *));
    }
    sv->slots[idx] = node;
    sv->size++;
    return node;
}

BCONT_API void *bcont_stable_vec_push_back(bcont_stable_vec_t *sv, const void *elem) {
    return bcont_stable_vec_insert(sv, sv ? sv->size : 0, elem);
}

BCONT_API bool bcont_stable_vec_pop_back(bcont_stable_vec_t *sv, void *out_elem) {
    if (!sv || sv->size == 0) return false;
    sv->size--;
    if (out_elem) memcpy(out_elem, sv->slots[sv->size], sv->elem_size);
    bc_free(sv->alloc, sv->slots[sv->size], sv->elem_size);
    return true;
}

BCONT_API bool bcont_stable_vec_erase(bcont_stable_vec_t *sv, size_t idx) {
    if (!sv || idx >= sv->size) return false;
    bc_free(sv->alloc, sv->slots[idx], sv->elem_size);
    if (idx + 1u < sv->size) {
        memmove(&sv->slots[idx], &sv->slots[idx + 1u], (sv->size - idx - 1u) * sizeof(void *));
    }
    sv->size--;
    return true;
}

/* =========================================================================
 * 6. string with Small String Optimization (bcont_string_t)
 * ========================================================================= */
static inline char *bc_str_mut(bcont_string_t *s) {
    return s->is_heap ? s->heap_ptr : s->sso_buf;
}

BCONT_API void bcont_string_init(bcont_string_t *s, bcont_alloc_t *alloc) {
    if (!s) return;
    s->alloc = bc_resolve_alloc(alloc);
    s->len = 0;
    s->heap_cap = 0;
    s->heap_ptr = NULL;
    s->sso_buf[0] = '\0';
    s->is_heap = false;
}

BCONT_API bool bcont_string_from(bcont_string_t *s, const char *cstr, bcont_alloc_t *alloc) {
    bcont_string_init(s, alloc);
    return bcont_string_assign(s, cstr ? cstr : "");
}

BCONT_API void bcont_string_destroy(bcont_string_t *s) {
    if (!s) return;
    if (s->is_heap && s->heap_ptr) {
        bc_free(s->alloc, s->heap_ptr, s->heap_cap + 1u);
    }
    s->heap_ptr = NULL;
    s->heap_cap = 0;
    s->len = 0;
    s->sso_buf[0] = '\0';
    s->is_heap = false;
}

BCONT_API void bcont_string_clear(bcont_string_t *s) {
    if (!s) return;
    s->len = 0;
    bc_str_mut(s)[0] = '\0';
}

BCONT_API const char *bcont_string_c_str(const bcont_string_t *s) {
    if (!s) return "";
    return s->is_heap ? s->heap_ptr : s->sso_buf;
}

BCONT_API size_t bcont_string_len(const bcont_string_t *s) {
    return s ? s->len : 0;
}

BCONT_API size_t bcont_string_capacity(const bcont_string_t *s) {
    if (!s) return 0;
    return s->is_heap ? s->heap_cap : BCONT_SSO_CAP;
}

BCONT_API bool bcont_string_is_sso(const bcont_string_t *s) {
    return s && !s->is_heap;
}

static bool bc_str_reserve(bcont_string_t *s, size_t need_len) {
    size_t cur_cap = bcont_string_capacity(s);
    if (need_len <= cur_cap) return true;

    size_t ncap = cur_cap * 2u;
    if (ncap < need_len) ncap = need_len;

    char *nb = (char *)bc_alloc(s->alloc, ncap + 1u);
    if (!nb) return false;
    if (s->len > 0) memcpy(nb, bcont_string_c_str(s), s->len);
    nb[s->len] = '\0';

    if (s->is_heap && s->heap_ptr) {
        bc_free(s->alloc, s->heap_ptr, s->heap_cap + 1u);
    }
    s->heap_ptr = nb;
    s->heap_cap = ncap;
    s->is_heap  = true;
    return true;
}

BCONT_API bool bcont_string_assign(bcont_string_t *s, const char *cstr) {
    if (!s) return false;
    if (!cstr) cstr = "";
    size_t n = strlen(cstr);
    s->len = 0;
    if (!bc_str_reserve(s, n)) return false;
    char *dst = bc_str_mut(s);
    if (n > 0) memmove(dst, cstr, n);
    dst[n] = '\0';
    s->len = n;
    return true;
}

BCONT_API bool bcont_string_append_n(bcont_string_t *s, const char *data, size_t n) {
    if (!s || (n > 0 && !data)) return false;
    if (n == 0) return true;
    if (!bc_str_reserve(s, s->len + n)) return false;
    char *dst = bc_str_mut(s);
    memcpy(dst + s->len, data, n);
    s->len += n;
    dst[s->len] = '\0';
    return true;
}

BCONT_API bool bcont_string_append(bcont_string_t *s, const char *cstr) {
    if (!cstr) return true;
    return bcont_string_append_n(s, cstr, strlen(cstr));
}

BCONT_API bool bcont_string_insert(bcont_string_t *s, size_t pos, const char *cstr) {
    if (!s || pos > s->len || !cstr) return false;
    size_t n = strlen(cstr);
    if (n == 0) return true;
    if (!bc_str_reserve(s, s->len + n)) return false;
    char *dst = bc_str_mut(s);
    if (pos < s->len) {
        memmove(dst + pos + n, dst + pos, s->len - pos);
    }
    memcpy(dst + pos, cstr, n);
    s->len += n;
    dst[s->len] = '\0';
    return true;
}

BCONT_API bool bcont_string_erase(bcont_string_t *s, size_t pos, size_t count) {
    if (!s || pos > s->len) return false;
    if (count > s->len - pos) count = s->len - pos;
    if (count == 0) return true;
    char *dst = bc_str_mut(s);
    size_t tail = s->len - (pos + count);
    if (tail > 0) memmove(dst + pos, dst + pos + count, tail);
    s->len -= count;
    dst[s->len] = '\0';
    return true;
}

BCONT_API size_t bcont_string_find(const bcont_string_t *s, const char *needle, size_t start_pos) {
    if (!s || !needle || start_pos > s->len) return BCONT_NPOS;
    const char *hay = bcont_string_c_str(s);
    const char *hit = strstr(hay + start_pos, needle);
    return hit ? (size_t)(hit - hay) : BCONT_NPOS;
}

BCONT_API bool bcont_string_shrink_to_fit(bcont_string_t *s) {
    if (!s || !s->is_heap) return true;
    if (s->len <= BCONT_SSO_CAP) {
        if (s->len > 0) memcpy(s->sso_buf, s->heap_ptr, s->len);
        s->sso_buf[s->len] = '\0';
        bc_free(s->alloc, s->heap_ptr, s->heap_cap + 1u);
        s->heap_ptr = NULL;
        s->heap_cap = 0;
        s->is_heap = false;
        return true;
    }
    if (s->len == s->heap_cap) return true;
    char *nb = (char *)bc_alloc(s->alloc, s->len + 1u);
    if (!nb) return false;
    memcpy(nb, s->heap_ptr, s->len + 1u);
    bc_free(s->alloc, s->heap_ptr, s->heap_cap + 1u);
    s->heap_ptr = nb;
    s->heap_cap = s->len;
    return true;
}
