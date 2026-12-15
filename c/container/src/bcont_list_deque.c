/*
 * bcont_list_deque.c - Segmented deque, doubly-linked list & singly-linked slist
 *
 * Mirrors Boost.Container:
 *   - boost/container/deque.hpp (chunked block-map preserving element addresses on push)
 *   - boost/container/list.hpp  (O(1) splice, reverse, in-place O(N log N) merge sort)
 *   - boost/container/slist.hpp (minimal 1-pointer singly-linked list + merge sort)
 */

#include "bcont_internal.h"

/* =========================================================================
 * 1. Segmented Block-Map Deque (bcont_deque_t)
 * ========================================================================= */
BCONT_API bool bcont_deque_init(bcont_deque_t *dq, size_t elem_size, bcont_alloc_t *alloc) {
    if (!dq || elem_size == 0) return false;
    memset(dq, 0, sizeof(*dq));
    dq->elem_size = elem_size;
    dq->elems_per_block = (512u / elem_size >= 8u) ? (512u / elem_size) : 8u;
    dq->alloc = bc_resolve_alloc(alloc);
    return true;
}

BCONT_API void bcont_deque_destroy(bcont_deque_t *dq) {
    if (!dq) return;
    if (dq->blocks) {
        size_t chunk_bytes = dq->elems_per_block * dq->elem_size;
        for (size_t i = 0; i < dq->map_cap; ++i) {
            if (dq->blocks[i]) {
                bc_free(dq->alloc, dq->blocks[i], chunk_bytes);
            }
        }
        bc_free(dq->alloc, dq->blocks, dq->map_cap * sizeof(unsigned char *));
    }
    dq->blocks = NULL;
    dq->map_cap = 0;
    dq->start_block = 0;
    dq->start_offset = 0;
    dq->size = 0;
}

BCONT_API void bcont_deque_clear(bcont_deque_t *dq) {
    if (!dq) return;
    dq->size = 0;
    if (dq->map_cap > 0) {
        dq->start_block = dq->map_cap / 2u;
        dq->start_offset = dq->elems_per_block / 2u;
    }
}

BCONT_API size_t bcont_deque_size(const bcont_deque_t *dq)  { return dq ? dq->size : 0; }
BCONT_API bool   bcont_deque_empty(const bcont_deque_t *dq) { return !dq || dq->size == 0; }

BCONT_API void *bcont_deque_at(const bcont_deque_t *dq, size_t idx) {
    if (!dq || idx >= dq->size) return NULL;
    size_t rel = dq->start_offset + idx;
    size_t blk = dq->start_block + (rel / dq->elems_per_block);
    size_t off = rel % dq->elems_per_block;
    return dq->blocks[blk] + off * dq->elem_size;
}

BCONT_API void *bcont_deque_front(const bcont_deque_t *dq) {
    return bcont_deque_at(dq, 0);
}

BCONT_API void *bcont_deque_back(const bcont_deque_t *dq) {
    return (dq && dq->size > 0) ? bcont_deque_at(dq, dq->size - 1u) : NULL;
}

static bool bc_deque_ensure_initial(bcont_deque_t *dq) {
    if (dq->map_cap > 0) {
        if (!dq->blocks[dq->start_block]) {
            dq->blocks[dq->start_block] = (unsigned char *)bc_alloc(
                dq->alloc, dq->elems_per_block * dq->elem_size);
            if (!dq->blocks[dq->start_block]) return false;
        }
        return true;
    }
    size_t init_map = 8u;
    unsigned char **map = (unsigned char **)bc_alloc(dq->alloc, init_map * sizeof(unsigned char *));
    if (!map) return false;
    memset(map, 0, init_map * sizeof(unsigned char *));

    size_t mid = init_map / 2u;
    map[mid] = (unsigned char *)bc_alloc(dq->alloc, dq->elems_per_block * dq->elem_size);
    if (!map[mid]) {
        bc_free(dq->alloc, map, init_map * sizeof(unsigned char *));
        return false;
    }

    dq->blocks = map;
    dq->map_cap = init_map;
    dq->start_block = mid;
    dq->start_offset = dq->elems_per_block / 2u;
    return true;
}

static bool bc_deque_grow_map(bcont_deque_t *dq) {
    size_t used_blocks = 1u;
    if (dq->size > 0) {
        size_t end_rel = dq->start_offset + dq->size - 1u;
        used_blocks = (end_rel / dq->elems_per_block) + 1u;
    }

    size_t ncap = dq->map_cap * 2u;
    unsigned char **nmap = (unsigned char **)bc_alloc(dq->alloc, ncap * sizeof(unsigned char *));
    if (!nmap) return false;
    memset(nmap, 0, ncap * sizeof(unsigned char *));

    size_t new_start = (ncap - used_blocks) / 2u;
    /* Move ALL allocated block pointers (preserving chunk reuse & element addresses!) */
    for (size_t i = 0; i < dq->map_cap; ++i) {
        if (i >= dq->start_block && i < dq->start_block + used_blocks) {
            nmap[new_start + (i - dq->start_block)] = dq->blocks[i];
        } else if (dq->blocks[i]) {
            bc_free(dq->alloc, dq->blocks[i], dq->elems_per_block * dq->elem_size);
        }
    }
    bc_free(dq->alloc, dq->blocks, dq->map_cap * sizeof(unsigned char *));
    dq->blocks = nmap;
    dq->map_cap = ncap;
    dq->start_block = new_start;
    return true;
}

BCONT_API bool bcont_deque_push_front(bcont_deque_t *dq, const void *elem) {
    if (!dq || !elem) return false;
    if (!bc_deque_ensure_initial(dq)) return false;

    if (dq->size == 0) {
        memcpy(dq->blocks[dq->start_block] + dq->start_offset * dq->elem_size, elem, dq->elem_size);
        dq->size = 1u;
        return true;
    }

    if (dq->start_offset > 0) {
        dq->start_offset--;
    } else {
        if (dq->start_block == 0) {
            if (!bc_deque_grow_map(dq)) return false;
        }
        size_t prev_blk = dq->start_block - 1u;
        if (!dq->blocks[prev_blk]) {
            dq->blocks[prev_blk] = (unsigned char *)bc_alloc(
                dq->alloc, dq->elems_per_block * dq->elem_size);
            if (!dq->blocks[prev_blk]) return false;
        }
        dq->start_block = prev_blk;
        dq->start_offset = dq->elems_per_block - 1u;
    }

    memcpy(dq->blocks[dq->start_block] + dq->start_offset * dq->elem_size, elem, dq->elem_size);
    dq->size++;
    return true;
}

BCONT_API bool bcont_deque_push_back(bcont_deque_t *dq, const void *elem) {
    if (!dq || !elem) return false;
    if (!bc_deque_ensure_initial(dq)) return false;

    size_t rel = dq->start_offset + dq->size;
    size_t blk = dq->start_block + (rel / dq->elems_per_block);
    size_t off = rel % dq->elems_per_block;

    if (blk >= dq->map_cap) {
        if (!bc_deque_grow_map(dq)) return false;
        blk = dq->start_block + (rel / dq->elems_per_block);
    }
    if (!dq->blocks[blk]) {
        dq->blocks[blk] = (unsigned char *)bc_alloc(dq->alloc, dq->elems_per_block * dq->elem_size);
        if (!dq->blocks[blk]) return false;
    }

    memcpy(dq->blocks[blk] + off * dq->elem_size, elem, dq->elem_size);
    dq->size++;
    return true;
}

BCONT_API bool bcont_deque_pop_front(bcont_deque_t *dq, void *out_elem) {
    if (!dq || dq->size == 0) return false;
    if (out_elem) {
        memcpy(out_elem, dq->blocks[dq->start_block] + dq->start_offset * dq->elem_size, dq->elem_size);
    }
    dq->size--;
    if (dq->size == 0) {
        dq->start_offset = dq->elems_per_block / 2u;
    } else {
        dq->start_offset++;
        if (dq->start_offset == dq->elems_per_block) {
            dq->start_offset = 0;
            dq->start_block++;
        }
    }
    return true;
}

BCONT_API bool bcont_deque_pop_back(bcont_deque_t *dq, void *out_elem) {
    if (!dq || dq->size == 0) return false;
    if (out_elem) {
        memcpy(out_elem, bcont_deque_at(dq, dq->size - 1u), dq->elem_size);
    }
    dq->size--;
    if (dq->size == 0) {
        dq->start_offset = dq->elems_per_block / 2u;
    }
    return true;
}

/* =========================================================================
 * 2. Doubly-Linked List (bcont_list_t)
 * ========================================================================= */
#define BCONT_PRIV_LIST_HDR_SZ bc_align_ptr(sizeof(bcont_list_node_t))

BCONT_API bool bcont_list_init(bcont_list_t *l, size_t elem_size, bcont_alloc_t *alloc) {
    if (!l || elem_size == 0) return false;
    l->sentinel.prev = &l->sentinel;
    l->sentinel.next = &l->sentinel;
    l->size = 0;
    l->elem_size = elem_size;
    l->alloc = bc_resolve_alloc(alloc);
    return true;
}

BCONT_API void bcont_list_clear(bcont_list_t *l) {
    if (!l) return;
    bcont_list_node_t *cur = l->sentinel.next;
    size_t nbytes = BCONT_PRIV_LIST_HDR_SZ + l->elem_size;
    while (cur != &l->sentinel) {
        bcont_list_node_t *nx = cur->next;
        bc_free(l->alloc, cur, nbytes);
        cur = nx;
    }
    l->sentinel.prev = &l->sentinel;
    l->sentinel.next = &l->sentinel;
    l->size = 0;
}

BCONT_API void bcont_list_destroy(bcont_list_t *l) {
    bcont_list_clear(l);
}

BCONT_API size_t bcont_list_size(const bcont_list_t *l)  { return l ? l->size : 0; }
BCONT_API bool   bcont_list_empty(const bcont_list_t *l) { return !l || l->size == 0; }

BCONT_API bcont_list_node_t *bcont_list_first(const bcont_list_t *l) {
    if (!l || l->size == 0) return NULL;
    return l->sentinel.next;
}

BCONT_API bcont_list_node_t *bcont_list_last(const bcont_list_t *l) {
    if (!l || l->size == 0) return NULL;
    return l->sentinel.prev;
}

BCONT_API bcont_list_node_t *bcont_list_next(const bcont_list_t *l, const bcont_list_node_t *node) {
    if (!l || !node || node->next == &l->sentinel) return NULL;
    return node->next;
}

BCONT_API bcont_list_node_t *bcont_list_prev(const bcont_list_t *l, const bcont_list_node_t *node) {
    if (!l || !node || node->prev == &l->sentinel) return NULL;
    return node->prev;
}

BCONT_API void *bcont_list_data(bcont_list_node_t *node) {
    return node ? (void *)((unsigned char *)node + BCONT_PRIV_LIST_HDR_SZ) : NULL;
}

BCONT_API bcont_list_node_t *bcont_list_insert_before(bcont_list_t *l, bcont_list_node_t *pos, const void *elem) {
    if (!l || !elem) return NULL;
    if (!pos) pos = &l->sentinel;

    size_t nbytes = BCONT_PRIV_LIST_HDR_SZ + l->elem_size;
    bcont_list_node_t *node = (bcont_list_node_t *)bc_alloc(l->alloc, nbytes);
    if (!node) return NULL;
    memcpy((unsigned char *)node + BCONT_PRIV_LIST_HDR_SZ, elem, l->elem_size);

    node->prev = pos->prev;
    node->next = pos;
    pos->prev->next = node;
    pos->prev = node;
    l->size++;
    return node;
}

BCONT_API bcont_list_node_t *bcont_list_push_front(bcont_list_t *l, const void *elem) {
    return l ? bcont_list_insert_before(l, l->sentinel.next, elem) : NULL;
}

BCONT_API bcont_list_node_t *bcont_list_push_back(bcont_list_t *l, const void *elem) {
    return l ? bcont_list_insert_before(l, &l->sentinel, elem) : NULL;
}

BCONT_API void bcont_list_erase(bcont_list_t *l, bcont_list_node_t *node) {
    if (!l || !node || node == &l->sentinel || l->size == 0) return;
    node->prev->next = node->next;
    node->next->prev = node->prev;
    bc_free(l->alloc, node, BCONT_PRIV_LIST_HDR_SZ + l->elem_size);
    l->size--;
}

BCONT_API bool bcont_list_pop_front(bcont_list_t *l, void *out_elem) {
    if (!l || l->size == 0) return false;
    bcont_list_node_t *n = l->sentinel.next;
    if (out_elem) memcpy(out_elem, bcont_list_data(n), l->elem_size);
    bcont_list_erase(l, n);
    return true;
}

BCONT_API bool bcont_list_pop_back(bcont_list_t *l, void *out_elem) {
    if (!l || l->size == 0) return false;
    bcont_list_node_t *n = l->sentinel.prev;
    if (out_elem) memcpy(out_elem, bcont_list_data(n), l->elem_size);
    bcont_list_erase(l, n);
    return true;
}

BCONT_API void bcont_list_splice_all(bcont_list_t *dst, bcont_list_node_t *pos, bcont_list_t *src) {
    if (!dst || !src || dst == src || src->size == 0) return;
    if (!pos) pos = &dst->sentinel;

    bcont_list_node_t *first = src->sentinel.next;
    bcont_list_node_t *last  = src->sentinel.prev;

    first->prev = pos->prev;
    last->next  = pos;
    pos->prev->next = first;
    pos->prev       = last;

    dst->size += src->size;
    src->sentinel.prev = &src->sentinel;
    src->sentinel.next = &src->sentinel;
    src->size = 0;
}

BCONT_API void bcont_list_reverse(bcont_list_t *l) {
    if (!l || l->size < 2u) return;
    bcont_list_node_t *cur = &l->sentinel;
    do {
        bcont_list_node_t *tmp = cur->next;
        cur->next = cur->prev;
        cur->prev = tmp;
        cur = tmp;
    } while (cur != &l->sentinel);
}

static bcont_list_node_t *bc_list_merge(
    bcont_list_node_t *a,
    bcont_list_node_t *b,
    bcont_cmp_fn       cmp,
    void              *ctx)
{
    bcont_list_node_t dummy;
    bcont_list_node_t *tail = &dummy;
    dummy.next = NULL;

    while (a && b) {
        if (cmp(bcont_list_data(b), bcont_list_data(a), ctx) < 0) {
            tail->next = b;
            b = b->next;
        } else {
            tail->next = a;
            a = a->next;
        }
        tail = tail->next;
    }
    tail->next = a ? a : b;
    return dummy.next;
}

static bcont_list_node_t *bc_list_mergesort_rec(bcont_list_node_t *head, bcont_cmp_fn cmp, void *ctx) {
    if (!head || !head->next) return head;
    bcont_list_node_t *slow = head;
    bcont_list_node_t *fast = head->next;
    while (fast && fast->next) {
        slow = slow->next;
        fast = fast->next->next;
    }
    bcont_list_node_t *mid = slow->next;
    slow->next = NULL;
    bcont_list_node_t *left  = bc_list_mergesort_rec(head, cmp, ctx);
    bcont_list_node_t *right = bc_list_mergesort_rec(mid, cmp, ctx);
    return bc_list_merge(left, right, cmp, ctx);
}

BCONT_API void bcont_list_sort(bcont_list_t *l, bcont_cmp_fn cmp, void *ctx) {
    if (!l || l->size < 2u || !cmp) return;
    /* Break circular ring into NULL-terminated chain, merge-sort, restore prev links */
    bcont_list_node_t *head = l->sentinel.next;
    l->sentinel.prev->next = NULL;

    head = bc_list_mergesort_rec(head, cmp, ctx);

    bcont_list_node_t *prev = &l->sentinel;
    bcont_list_node_t *cur  = head;
    while (cur) {
        cur->prev = prev;
        prev->next = cur;
        prev = cur;
        cur = cur->next;
    }
    prev->next = &l->sentinel;
    l->sentinel.prev = prev;
}

/* =========================================================================
 * 3. Singly-Linked Slist (bcont_slist_t)
 * ========================================================================= */
#define BCONT_PRIV_SLIST_HDR_SZ bc_align_ptr(sizeof(bcont_slist_node_t))

BCONT_API bool bcont_slist_init(bcont_slist_t *sl, size_t elem_size, bcont_alloc_t *alloc) {
    if (!sl || elem_size == 0) return false;
    sl->head = NULL;
    sl->size = 0;
    sl->elem_size = elem_size;
    sl->alloc = bc_resolve_alloc(alloc);
    return true;
}

BCONT_API void bcont_slist_clear(bcont_slist_t *sl) {
    if (!sl) return;
    bcont_slist_node_t *cur = sl->head;
    size_t nbytes = BCONT_PRIV_SLIST_HDR_SZ + sl->elem_size;
    while (cur) {
        bcont_slist_node_t *nx = cur->next;
        bc_free(sl->alloc, cur, nbytes);
        cur = nx;
    }
    sl->head = NULL;
    sl->size = 0;
}

BCONT_API void bcont_slist_destroy(bcont_slist_t *sl) {
    bcont_slist_clear(sl);
}

BCONT_API size_t              bcont_slist_size(const bcont_slist_t *sl)       { return sl ? sl->size : 0; }
BCONT_API bcont_slist_node_t *bcont_slist_first(const bcont_slist_t *sl)      { return sl ? sl->head : NULL; }
BCONT_API bcont_slist_node_t *bcont_slist_next(const bcont_slist_node_t *n)   { return n ? n->next : NULL; }
BCONT_API void               *bcont_slist_data(bcont_slist_node_t *n)         { return n ? (void *)((unsigned char *)n + BCONT_PRIV_SLIST_HDR_SZ) : NULL; }

BCONT_API bcont_slist_node_t *bcont_slist_push_front(bcont_slist_t *sl, const void *elem) {
    if (!sl || !elem) return NULL;
    bcont_slist_node_t *node = (bcont_slist_node_t *)bc_alloc(sl->alloc, BCONT_PRIV_SLIST_HDR_SZ + sl->elem_size);
    if (!node) return NULL;
    memcpy((unsigned char *)node + BCONT_PRIV_SLIST_HDR_SZ, elem, sl->elem_size);
    node->next = sl->head;
    sl->head = node;
    sl->size++;
    return node;
}

BCONT_API bool bcont_slist_pop_front(bcont_slist_t *sl, void *out_elem) {
    if (!sl || !sl->head) return false;
    bcont_slist_node_t *n = sl->head;
    if (out_elem) memcpy(out_elem, bcont_slist_data(n), sl->elem_size);
    sl->head = n->next;
    bc_free(sl->alloc, n, BCONT_PRIV_SLIST_HDR_SZ + sl->elem_size);
    sl->size--;
    return true;
}

BCONT_API bcont_slist_node_t *bcont_slist_insert_after(bcont_slist_t *sl, bcont_slist_node_t *pos, const void *elem) {
    if (!sl || !elem) return NULL;
    if (!pos) return bcont_slist_push_front(sl, elem);
    bcont_slist_node_t *node = (bcont_slist_node_t *)bc_alloc(sl->alloc, BCONT_PRIV_SLIST_HDR_SZ + sl->elem_size);
    if (!node) return NULL;
    memcpy((unsigned char *)node + BCONT_PRIV_SLIST_HDR_SZ, elem, sl->elem_size);
    node->next = pos->next;
    pos->next = node;
    sl->size++;
    return node;
}

BCONT_API bool bcont_slist_erase_after(bcont_slist_t *sl, bcont_slist_node_t *pos) {
    if (!sl || !pos || !pos->next) return false;
    bcont_slist_node_t *victim = pos->next;
    pos->next = victim->next;
    bc_free(sl->alloc, victim, BCONT_PRIV_SLIST_HDR_SZ + sl->elem_size);
    sl->size--;
    return true;
}

BCONT_API void bcont_slist_reverse(bcont_slist_t *sl) {
    if (!sl || sl->size < 2u) return;
    bcont_slist_node_t *prev = NULL;
    bcont_slist_node_t *cur  = sl->head;
    while (cur) {
        bcont_slist_node_t *nx = cur->next;
        cur->next = prev;
        prev = cur;
        cur = nx;
    }
    sl->head = prev;
}

static bcont_slist_node_t *bc_slist_merge(
    bcont_slist_node_t *a,
    bcont_slist_node_t *b,
    bcont_cmp_fn        cmp,
    void               *ctx)
{
    bcont_slist_node_t dummy;
    bcont_slist_node_t *tail = &dummy;
    dummy.next = NULL;

    while (a && b) {
        if (cmp(bcont_slist_data(b), bcont_slist_data(a), ctx) < 0) {
            tail->next = b;
            b = b->next;
        } else {
            tail->next = a;
            a = a->next;
        }
        tail = tail->next;
    }
    tail->next = a ? a : b;
    return dummy.next;
}

static bcont_slist_node_t *bc_slist_sort_rec(bcont_slist_node_t *head, bcont_cmp_fn cmp, void *ctx) {
    if (!head || !head->next) return head;
    bcont_slist_node_t *slow = head;
    bcont_slist_node_t *fast = head->next;
    while (fast && fast->next) {
        slow = slow->next;
        fast = fast->next->next;
    }
    bcont_slist_node_t *mid = slow->next;
    slow->next = NULL;
    return bc_slist_merge(bc_slist_sort_rec(head, cmp, ctx),
                          bc_slist_sort_rec(mid, cmp, ctx),
                          cmp, ctx);
}

BCONT_API void bcont_slist_sort(bcont_slist_t *sl, bcont_cmp_fn cmp, void *ctx) {
    if (!sl || sl->size < 2u || !cmp) return;
    sl->head = bc_slist_sort_rec(sl->head, cmp, ctx);
}
