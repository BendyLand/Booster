/*
 * bgraph_internal.h - Internal neighbor accessors & indexed min-heap for Boost.Graph C port
 */

#ifndef BGRAPH_INTERNAL_H_INCLUDED
#define BGRAPH_INTERNAL_H_INCLUDED

#include "bgraph.h"
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef BGRAPH_INTERNAL
#  if defined(BGRAPH_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BGRAPH_INTERNAL static __attribute__((unused))
#    else
#      define BGRAPH_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BGRAPH_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BGRAPH_INTERNAL
#  endif
#endif

#define BGRAPH_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

static inline bgraph_alloc_t *bg_resolve_alloc(bgraph_alloc_t *a) {
    return a ? a : bgraph_default_alloc();
}

static inline void *bg_alloc(bgraph_alloc_t *a, size_t bytes) {
    if (bytes == 0) bytes = 1u;
    return a->alloc_fn(bytes, BGRAPH_DEFAULT_ALIGN, a->ctx);
}

static inline void bg_free(bgraph_alloc_t *a, void *ptr, size_t bytes) {
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    a->free_fn(ptr, bytes, BGRAPH_DEFAULT_ALIGN, a->ctx);
}

static inline bool bg_view_valid(bgraph_view_t g) {
    return (g.kind == BGRAPH_REPR_ADJ) ? (g.ptr.adj != NULL) : (g.ptr.csr != NULL);
}

static inline uint32_t bg_out_deg(bgraph_view_t g, uint32_t u) {
    if (g.kind == BGRAPH_REPR_ADJ) {
        return g.ptr.adj->adj[u].deg;
    }
    return g.ptr.csr->row_offsets[u + 1u] - g.ptr.csr->row_offsets[u];
}

static inline void bg_out_arc(bgraph_view_t g, uint32_t u, uint32_t idx, uint32_t *out_v, double *out_w) {
    if (g.kind == BGRAPH_REPR_ADJ) {
        const bgraph_out_edge_t *e = &g.ptr.adj->adj[u].edges[idx];
        *out_v = e->target;
        *out_w = e->weight;
    } else {
        uint32_t off = g.ptr.csr->row_offsets[u] + idx;
        *out_v = g.ptr.csr->col_indices[off];
        *out_w = g.ptr.csr->weights[off];
    }
}

/* -------------------------------------------------------------------------
 * O(V) Indexed Binary Min-Heap (supports O(log V) `push_or_decrease_key`)
 * ------------------------------------------------------------------------- */
typedef struct {
    uint32_t *heap; /* Vertex IDs in heap order (`0 .. size - 1`)           */
    uint32_t *pos;  /* `pos[v]` = heap index of `v`, or `UINT32_MAX`        */
    double   *key;  /* Priority key `key[v]`                                */
    uint32_t  cap;
    uint32_t  size;
} bg_idx_heap_t;

static inline bool bg_iheap_init(bg_idx_heap_t *h, uint32_t num_v, bgraph_alloc_t *a) {
    memset(h, 0, sizeof(*h));
    h->cap = num_v;
    if (num_v == 0) return true;
    h->heap = (uint32_t *)bg_alloc(a, (size_t)num_v * sizeof(uint32_t));
    h->pos  = (uint32_t *)bg_alloc(a, (size_t)num_v * sizeof(uint32_t));
    h->key  = (double *)bg_alloc(a, (size_t)num_v * sizeof(double));
    if (!h->heap || !h->pos || !h->key) {
        if (h->heap) bg_free(a, h->heap, (size_t)num_v * sizeof(uint32_t));
        if (h->pos)  bg_free(a, h->pos, (size_t)num_v * sizeof(uint32_t));
        if (h->key)  bg_free(a, h->key, (size_t)num_v * sizeof(double));
        memset(h, 0, sizeof(*h));
        return false;
    }
    for (uint32_t i = 0; i < num_v; ++i) {
        h->pos[i] = UINT32_MAX;
        h->key[i] = INFINITY;
    }
    return true;
}

static inline void bg_iheap_destroy(bg_idx_heap_t *h, bgraph_alloc_t *a) {
    if (h->heap) bg_free(a, h->heap, (size_t)h->cap * sizeof(uint32_t));
    if (h->pos)  bg_free(a, h->pos, (size_t)h->cap * sizeof(uint32_t));
    if (h->key)  bg_free(a, h->key, (size_t)h->cap * sizeof(double));
    memset(h, 0, sizeof(*h));
}

static inline void bg_iheap_swap(bg_idx_heap_t *h, uint32_t i, uint32_t j) {
    uint32_t vi = h->heap[i];
    uint32_t vj = h->heap[j];
    h->heap[i]  = vj;
    h->heap[j]  = vi;
    h->pos[vi]  = j;
    h->pos[vj]  = i;
}

static inline void bg_iheap_sift_up(bg_idx_heap_t *h, uint32_t idx) {
    while (idx > 0) {
        uint32_t p = (idx - 1u) / 2u;
        if (h->key[h->heap[idx]] >= h->key[h->heap[p]]) break;
        bg_iheap_swap(h, idx, p);
        idx = p;
    }
}

static inline void bg_iheap_sift_down(bg_idx_heap_t *h, uint32_t idx) {
    for (;;) {
        uint32_t l = idx * 2u + 1u;
        uint32_t r = idx * 2u + 2u;
        uint32_t best = idx;
        if (l < h->size && h->key[h->heap[l]] < h->key[h->heap[best]]) best = l;
        if (r < h->size && h->key[h->heap[r]] < h->key[h->heap[best]]) best = r;
        if (best == idx) break;
        bg_iheap_swap(h, idx, best);
        idx = best;
    }
}

static inline void bg_iheap_push_or_decrease(bg_idx_heap_t *h, uint32_t v, double new_key) {
    h->key[v] = new_key;
    if (h->pos[v] == UINT32_MAX) {
        uint32_t idx  = h->size++;
        h->heap[idx]  = v;
        h->pos[v]     = idx;
        bg_iheap_sift_up(h, idx);
    } else {
        bg_iheap_sift_up(h, h->pos[v]);
    }
}

static inline uint32_t bg_iheap_pop_min(bg_idx_heap_t *h) {
    uint32_t top = h->heap[0];
    h->pos[top]  = UINT32_MAX;
    h->size--;
    if (h->size > 0) {
        uint32_t last = h->heap[h->size];
        h->heap[0]    = last;
        h->pos[last]  = 0;
        bg_iheap_sift_down(h, 0);
    }
    return top;
}

#endif /* BGRAPH_INTERNAL_H_INCLUDED */
