/*
 * bheap_pairing.c - Mutable 3-pointer Sleator-Tarjan Pairing Heap
 */

#include "bheap_internal.h"

static inline uint8_t *bheap_pair_payload(bheap_pair_node_t *n) {
    return (uint8_t *)n + BHEAP_PAIR_PAYLOAD_OFFSET;
}

static inline const uint8_t *bheap_pair_payload_const(const bheap_pair_node_t *n) {
    return (const uint8_t *)n + BHEAP_PAIR_PAYLOAD_OFFSET;
}

static bheap_pair_node_t *bheap_pair_alloc_node(bheap_pairing_t *h) {
    bheap_pair_node_t *n = NULL;
    if (h->free_list != NULL) {
        n            = h->free_list;
        h->free_list = n->next;
    } else {
        n = (bheap_pair_node_t *)bheap_mem_alloc(h->alloc, h->node_bytes);
        if (!n) {
            return NULL;
        }
    }
    n->child = NULL;
    n->next  = NULL;
    n->prev  = NULL;
    return n;
}

static void bheap_pair_recycle_node(bheap_pairing_t *h, bheap_pair_node_t *n) {
    n->child     = NULL;
    n->prev      = NULL;
    n->next      = h->free_list;
    h->free_list = n;
}

/*
 * O(1) link of two detached trees `a` and `b` (`a != NULL && b != NULL`).
 * Tie-breaking (`<= 0`) makes `b` the new leftmost child of `a`.
 */
static bheap_pair_node_t *bheap_pair_link(const bheap_pairing_t *h,
                                          bheap_pair_node_t     *a,
                                          bheap_pair_node_t     *b) {
    if (!a) return b;
    if (!b) return a;

    int c = h->cmp(bheap_pair_payload_const(a), bheap_pair_payload_const(b), h->user_ctx);
    if (c <= 0) {
        b->prev = a;
        b->next = a->child;
        if (a->child) {
            a->child->prev = b;
        }
        a->child = b;
        a->prev  = NULL;
        a->next  = NULL;
        return a;
    } else {
        a->prev = b;
        a->next = b->child;
        if (b->child) {
            b->child->prev = a;
        }
        b->child = a;
        b->prev  = NULL;
        b->next  = NULL;
        return b;
    }
}

/*
 * O(1) cut of a non-root node from its parent or left sibling.
 * In the 3-pointer pairing-heap representation, `node->prev->child == node`
 * holds if and only if `node` is the leftmost child of its parent `node->prev`.
 */
static void bheap_pair_cut(bheap_pair_node_t *node) {
    bheap_pair_node_t *p = node->prev;
    if (p != NULL) {
        if (p->child == node) {
            p->child = node->next;
        } else {
            p->next = node->next;
        }
    }
    if (node->next != NULL) {
        node->next->prev = p;
    }
    node->prev = NULL;
    node->next = NULL;
}

/*
 * Iterative (zero-recursion, zero-allocation) Two-Pass Pairing Meld:
 *   Pass 1 (left-to-right): pairs adjacent siblings (c0,c1), (c2,c3), ...
 *     pushing each melded tree onto `stack` via `next`.
 *   Pass 2 (right-to-left): pops trees from `stack` and melds into `acc`.
 */
static bheap_pair_node_t *bheap_pair_combine_siblings(const bheap_pairing_t *h,
                                                      bheap_pair_node_t     *first) {
    if (!first) {
        return NULL;
    }
    first->prev = NULL;
    if (!first->next) {
        return first;
    }

    bheap_pair_node_t *stack = NULL;
    bheap_pair_node_t *cur   = first;

    /* Pass 1: left-to-right pairwise link */
    while (cur != NULL) {
        bheap_pair_node_t *a = cur;
        bheap_pair_node_t *b = a->next;
        if (b != NULL) {
            cur = b->next;
            a->prev = NULL;
            a->next = NULL;
            b->prev = NULL;
            b->next = NULL;
            bheap_pair_node_t *paired = bheap_pair_link(h, a, b);
            paired->next = stack;
            stack        = paired;
        } else {
            cur = NULL;
            a->prev = NULL;
            a->next = stack;
            stack   = a;
        }
    }

    /* Pass 2: right-to-left cumulative link */
    bheap_pair_node_t *acc = stack;
    stack                  = stack->next;
    acc->next              = NULL;
    acc->prev              = NULL;

    while (stack != NULL) {
        bheap_pair_node_t *item = stack;
        stack                   = stack->next;
        item->next              = NULL;
        item->prev              = NULL;
        acc                     = bheap_pair_link(h, item, acc);
    }
    return acc;
}

/* Iterative O(N) O(1)-space tree recycle (rotates child chains into next chain) */
static void bheap_pair_recycle_tree(bheap_pairing_t *h, bheap_pair_node_t *root) {
    bheap_pair_node_t *cur = root;
    while (cur != NULL) {
        if (cur->child != NULL) {
            bheap_pair_node_t *ch = cur->child;
            cur->child            = ch->next;
            ch->next              = cur->next;
            cur->next             = ch;
        } else {
            bheap_pair_node_t *nxt = cur->next;
            bheap_pair_recycle_node(h, cur);
            cur = nxt;
        }
    }
}

/* -------------------------------------------------------------------------
 * Public Pairing Heap API
 * ------------------------------------------------------------------------- */
BHEAP_API bheap_err_t bheap_pairing_init(bheap_pairing_t *h,
                                         size_t           elem_size,
                                         bheap_cmp_fn     cmp,
                                         void            *user_ctx,
                                         bheap_alloc_t   *alloc) {
    if (!h || elem_size == 0u || !cmp) {
        return BHEAP_ERR_INVALID_ARG;
    }
    if (elem_size > SIZE_MAX - BHEAP_PAIR_PAYLOAD_OFFSET) {
        return BHEAP_ERR_OVERFLOW;
    }

    memset(h, 0, sizeof(*h));
    h->elem_size  = elem_size;
    h->node_bytes = BHEAP_PAIR_PAYLOAD_OFFSET + elem_size;
    h->cmp        = cmp;
    h->user_ctx   = user_ctx;
    h->alloc      = bheap_resolve_alloc(alloc);
    return BHEAP_OK;
}

BHEAP_API void bheap_pairing_clear(bheap_pairing_t *h) {
    if (!h) {
        return;
    }
    bheap_pair_recycle_tree(h, h->root);
    h->root = NULL;
    h->size = 0u;
}

BHEAP_API void bheap_pairing_destroy(bheap_pairing_t *h) {
    if (!h) {
        return;
    }
    bheap_pairing_clear(h);
    bheap_pair_node_t *cur = h->free_list;
    while (cur != NULL) {
        bheap_pair_node_t *nxt = cur->next;
        bheap_mem_free(h->alloc, cur, h->node_bytes);
        cur = nxt;
    }
    memset(h, 0, sizeof(*h));
}

BHEAP_API size_t bheap_pairing_size(const bheap_pairing_t *h) {
    return h ? h->size : 0u;
}

BHEAP_API bool bheap_pairing_empty(const bheap_pairing_t *h) {
    return !h || h->size == 0u;
}

BHEAP_API const void *bheap_pairing_top(const bheap_pairing_t *h) {
    if (!h || !h->root) {
        return NULL;
    }
    return bheap_pair_payload_const(h->root);
}

BHEAP_API const void *bheap_pairing_handle_value(const bheap_pairing_t     *h,
                                                 const bheap_pair_handle_t *handle) {
    if (!h || !handle) {
        return NULL;
    }
    return bheap_pair_payload_const(handle);
}

BHEAP_API bheap_err_t bheap_pairing_push(bheap_pairing_t      *h,
                                         const void           *elem,
                                         bheap_pair_handle_t **out_handle) {
    if (!h || !elem || h->elem_size == 0u) {
        return BHEAP_ERR_INVALID_ARG;
    }
    bheap_pair_node_t *node = bheap_pair_alloc_node(h);
    if (!node) {
        if (out_handle) *out_handle = NULL;
        return BHEAP_ERR_OOM;
    }
    memcpy(bheap_pair_payload(node), elem, h->elem_size);
    h->root = h->root ? bheap_pair_link(h, h->root, node) : node;
    h->size++;
    if (out_handle) {
        *out_handle = node;
    }
    return BHEAP_OK;
}

BHEAP_API bheap_err_t bheap_pairing_pop(bheap_pairing_t *h, void *out_elem) {
    if (!h) {
        return BHEAP_ERR_INVALID_ARG;
    }
    if (!h->root) {
        return BHEAP_ERR_EMPTY;
    }
    bheap_pair_node_t *old_root = h->root;
    if (out_elem) {
        memcpy(out_elem, bheap_pair_payload_const(old_root), h->elem_size);
    }
    bheap_pair_node_t *children = old_root->child;
    old_root->child             = NULL;
    h->root                     = bheap_pair_combine_siblings(h, children);
    bheap_pair_recycle_node(h, old_root);
    h->size--;
    return BHEAP_OK;
}

BHEAP_API bheap_err_t bheap_pairing_merge(bheap_pairing_t *dst, bheap_pairing_t *src) {
    if (!dst || !src) {
        return BHEAP_ERR_INVALID_ARG;
    }
    if (dst == src) {
        return BHEAP_OK;
    }
    if (dst->elem_size != src->elem_size ||
        dst->cmp != src->cmp ||
        dst->user_ctx != src->user_ctx ||
        dst->alloc != src->alloc) {
        return BHEAP_ERR_INCOMPATIBLE;
    }
    if (!src->root) {
        return BHEAP_OK;
    }
    dst->root = dst->root ? bheap_pair_link(dst, dst->root, src->root) : src->root;
    dst->size += src->size;
    src->root = NULL;
    src->size = 0u;
    return BHEAP_OK;
}

static void bheap_pair_move_up(bheap_pairing_t *h,
                               bheap_pair_node_t *handle,
                               const void *new_elem) {
    memcpy(bheap_pair_payload(handle), new_elem, h->elem_size);
    if (handle != h->root) {
        bheap_pair_cut(handle);
        h->root = bheap_pair_link(h, h->root, handle);
    }
}

static void bheap_pair_move_down(bheap_pairing_t *h,
                                 bheap_pair_node_t *handle,
                                 const void *new_elem) {
    memcpy(bheap_pair_payload(handle), new_elem, h->elem_size);
    bheap_pair_node_t *children = handle->child;
    handle->child               = NULL;
    bheap_pair_node_t *sub      = bheap_pair_combine_siblings(h, children);

    if (handle == h->root) {
        h->root = sub ? bheap_pair_link(h, handle, sub) : handle;
    } else {
        bheap_pair_cut(handle);
        if (sub) {
            h->root = bheap_pair_link(h, h->root, sub);
        }
        h->root = bheap_pair_link(h, h->root, handle);
    }
}

BHEAP_API bheap_err_t bheap_pairing_decrease_key(bheap_pairing_t     *h,
                                                 bheap_pair_handle_t *handle,
                                                 const void          *new_elem) {
    if (!h || !handle || !new_elem || !h->root) {
        return BHEAP_ERR_INVALID_ARG;
    }
    int c = h->cmp(new_elem, bheap_pair_payload_const(handle), h->user_ctx);
    if (c <= 0) {
        bheap_pair_move_up(h, handle, new_elem);
    } else {
        bheap_pair_move_down(h, handle, new_elem);
    }
    return BHEAP_OK;
}

BHEAP_API bheap_err_t bheap_pairing_increase_key(bheap_pairing_t     *h,
                                                 bheap_pair_handle_t *handle,
                                                 const void          *new_elem) {
    if (!h || !handle || !new_elem || !h->root) {
        return BHEAP_ERR_INVALID_ARG;
    }
    int c = h->cmp(new_elem, bheap_pair_payload_const(handle), h->user_ctx);
    if (c >= 0) {
        bheap_pair_move_down(h, handle, new_elem);
    } else {
        bheap_pair_move_up(h, handle, new_elem);
    }
    return BHEAP_OK;
}

BHEAP_API bheap_err_t bheap_pairing_update(bheap_pairing_t     *h,
                                           bheap_pair_handle_t *handle,
                                           const void          *new_elem) {
    if (!h || !handle || !new_elem || !h->root) {
        return BHEAP_ERR_INVALID_ARG;
    }
    int c = h->cmp(new_elem, bheap_pair_payload_const(handle), h->user_ctx);
    if (c < 0) {
        bheap_pair_move_up(h, handle, new_elem);
    } else if (c > 0) {
        bheap_pair_move_down(h, handle, new_elem);
    } else {
        memcpy(bheap_pair_payload(handle), new_elem, h->elem_size);
    }
    return BHEAP_OK;
}

BHEAP_API bheap_err_t bheap_pairing_erase(bheap_pairing_t     *h,
                                          bheap_pair_handle_t *handle,
                                          void                *out_elem) {
    if (!h || !handle) {
        return BHEAP_ERR_INVALID_ARG;
    }
    if (!h->root) {
        return BHEAP_ERR_EMPTY;
    }
    if (handle == h->root) {
        return bheap_pairing_pop(h, out_elem);
    }
    if (out_elem) {
        memcpy(out_elem, bheap_pair_payload_const(handle), h->elem_size);
    }
    bheap_pair_cut(handle);
    bheap_pair_node_t *children = handle->child;
    handle->child               = NULL;
    bheap_pair_node_t *sub      = bheap_pair_combine_siblings(h, children);
    if (sub) {
        h->root = bheap_pair_link(h, h->root, sub);
    }
    bheap_pair_recycle_node(h, handle);
    h->size--;
    return BHEAP_OK;
}
