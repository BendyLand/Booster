/*
 * bintr_lists_hash.c - Zero-allocation intrusive list, slist, and hashtable
 */

#include "bintr_internal.h"

/* =========================================================================
 * 1. Intrusive Circular Doubly-Linked `list` (`bintr_list_t`)
 * ========================================================================= */
BINTR_API void bintr_list_init(bintr_list_t *list) {
    if (!list) return;
    list->root.prev = &list->root;
    list->root.next = &list->root;
    list->count     = 0;
}

BINTR_API void bintr_list_clear(bintr_list_t *list) {
    if (!list) return;
    bintr_list_hook_t *cur = list->root.next;
    while (cur != &list->root) {
        bintr_list_hook_t *next = cur->next;
        cur->prev = NULL;
        cur->next = NULL;
        cur       = next;
    }
    list->root.prev = &list->root;
    list->root.next = &list->root;
    list->count     = 0;
}

BINTR_API bool bintr_list_empty(const bintr_list_t *list) {
    return !list || list->count == 0;
}

BINTR_API size_t bintr_list_size(const bintr_list_t *list) {
    return list ? list->count : 0;
}

BINTR_API bintr_list_hook_t *bintr_list_front(const bintr_list_t *list) {
    if (!list || list->count == 0) return NULL;
    return list->root.next;
}

BINTR_API bintr_list_hook_t *bintr_list_back(const bintr_list_t *list) {
    if (!list || list->count == 0) return NULL;
    return list->root.prev;
}

BINTR_API bintr_list_hook_t *bintr_list_next(const bintr_list_t *list, const bintr_list_hook_t *cur) {
    if (!list || !cur || cur->next == &list->root) return NULL;
    return cur->next;
}

BINTR_API bintr_list_hook_t *bintr_list_prev(const bintr_list_t *list, const bintr_list_hook_t *cur) {
    if (!list || !cur || cur->prev == &list->root) return NULL;
    return cur->prev;
}

BINTR_API void bintr_list_insert_before(bintr_list_t *list, bintr_list_hook_t *pos, bintr_list_hook_t *node) {
    if (!list || !pos || !node) return;
    bintr_list_hook_t *prev = pos->prev;
    node->next = pos;
    node->prev = prev;
    prev->next = node;
    pos->prev  = node;
    list->count++;
}

BINTR_API void bintr_list_insert_after(bintr_list_t *list, bintr_list_hook_t *pos, bintr_list_hook_t *node) {
    if (!list || !pos || !node) return;
    bintr_list_insert_before(list, pos->next, node);
}

BINTR_API void bintr_list_push_front(bintr_list_t *list, bintr_list_hook_t *node) {
    if (!list || !node) return;
    bintr_list_insert_before(list, list->root.next, node);
}

BINTR_API void bintr_list_push_back(bintr_list_t *list, bintr_list_hook_t *node) {
    if (!list || !node) return;
    bintr_list_insert_before(list, &list->root, node);
}

BINTR_API void bintr_list_hook_unlink(bintr_list_hook_t *node) {
    if (!node || !node->prev || !node->next) return;
    node->prev->next = node->next;
    node->next->prev = node->prev;
    node->prev = NULL;
    node->next = NULL;
}

BINTR_API void bintr_list_erase(bintr_list_t *list, bintr_list_hook_t *node) {
    if (!list || !node || list->count == 0 || node == &list->root) return;
    bintr_list_hook_unlink(node);
    list->count--;
}

BINTR_API bintr_list_hook_t *bintr_list_pop_front(bintr_list_t *list) {
    if (!list || list->count == 0) return NULL;
    bintr_list_hook_t *n = list->root.next;
    bintr_list_erase(list, n);
    return n;
}

BINTR_API bintr_list_hook_t *bintr_list_pop_back(bintr_list_t *list) {
    if (!list || list->count == 0) return NULL;
    bintr_list_hook_t *n = list->root.prev;
    bintr_list_erase(list, n);
    return n;
}

BINTR_API void bintr_list_splice(bintr_list_t *dst, bintr_list_hook_t *pos, bintr_list_t *src) {
    if (!dst || !src || dst == src || src->count == 0) return;
    if (!pos) pos = &dst->root;

    bintr_list_hook_t *first = src->root.next;
    bintr_list_hook_t *last  = src->root.prev;
    bintr_list_hook_t *before = pos->prev;

    before->next = first;
    first->prev  = before;
    last->next   = pos;
    pos->prev    = last;

    dst->count += src->count;
    src->root.prev = &src->root;
    src->root.next = &src->root;
    src->count     = 0;
}

BINTR_API void bintr_list_reverse(bintr_list_t *list) {
    if (!list || list->count <= 1u) return;
    bintr_list_hook_t *cur = &list->root;
    do {
        bintr_list_hook_t *tmp = cur->next;
        cur->next = cur->prev;
        cur->prev = tmp;
        cur = tmp;
    } while (cur != &list->root);
}

/* Bottom-up iterative O(N log N) merge sort (zero recursion, zero allocation) */
static bintr_list_hook_t *bi_list_merge_sorted(
    bintr_list_hook_t *a,
    bintr_list_hook_t *b,
    bintr_list_cmp_fn  cmp,
    void              *ctx)
{
    bintr_list_hook_t dummy;
    bintr_list_hook_t *tail = &dummy;
    dummy.next = NULL;

    while (a && b) {
        if (cmp(a, b, ctx) <= 0) {
            tail->next = a;
            a = a->next;
        } else {
            tail->next = b;
            b = b->next;
        }
        tail = tail->next;
    }
    tail->next = a ? a : b;
    return dummy.next;
}

BINTR_API void bintr_list_sort(bintr_list_t *list, bintr_list_cmp_fn cmp, void *ctx) {
    if (!list || !cmp || list->count <= 1u) return;

    /* Detach circular list into a NULL-terminated singly-linked chain */
    bintr_list_hook_t *head = list->root.next;
    list->root.prev->next = NULL;

    /* 64 merge bins handles up to 2^64 elements with O(1) stack space */
    bintr_list_hook_t *bins[64];
    memset(bins, 0, sizeof(bins));
    size_t max_bin = 0;

    while (head) {
        bintr_list_hook_t *carry = head;
        head = head->next;
        carry->next = NULL;

        size_t b = 0;
        while (b < 64u && bins[b] != NULL) {
            carry = bi_list_merge_sorted(bins[b], carry, cmp, ctx);
            bins[b] = NULL;
            b++;
        }
        if (b == 64u) b = 63u;
        bins[b] = carry;
        if (b > max_bin) max_bin = b;
    }

    bintr_list_hook_t *sorted = NULL;
    for (size_t b = 0; b <= max_bin; ++b) {
        if (bins[b]) {
            sorted = bi_list_merge_sorted(bins[b], sorted, cmp, ctx);
        }
    }

    /* Rebuild `prev` links and circular sentinel */
    bintr_list_hook_t *prev = &list->root;
    bintr_list_hook_t *cur  = sorted;
    while (cur) {
        cur->prev  = prev;
        prev->next = cur;
        prev       = cur;
        cur        = cur->next;
    }
    prev->next      = &list->root;
    list->root.prev = prev;
}

/* =========================================================================
 * 2. Intrusive Singly-Linked `slist` with Cached Tail (`bintr_slist_t`)
 * ========================================================================= */
BINTR_API void bintr_slist_init(bintr_slist_t *list) {
    if (!list) return;
    list->head  = NULL;
    list->tail  = NULL;
    list->count = 0;
}

BINTR_API void bintr_slist_clear(bintr_slist_t *list) {
    if (!list) return;
    bintr_slist_hook_t *cur = list->head;
    while (cur) {
        bintr_slist_hook_t *next = cur->next;
        cur->next = NULL;
        cur = next;
    }
    list->head  = NULL;
    list->tail  = NULL;
    list->count = 0;
}

BINTR_API bool bintr_slist_empty(const bintr_slist_t *list) {
    return !list || list->count == 0;
}

BINTR_API size_t bintr_slist_size(const bintr_slist_t *list) {
    return list ? list->count : 0;
}

BINTR_API bintr_slist_hook_t *bintr_slist_front(const bintr_slist_t *list) {
    return list ? list->head : NULL;
}

BINTR_API bintr_slist_hook_t *bintr_slist_back(const bintr_slist_t *list) {
    return list ? list->tail : NULL;
}

BINTR_API void bintr_slist_push_front(bintr_slist_t *list, bintr_slist_hook_t *node) {
    if (!list || !node) return;
    node->next = list->head;
    list->head = node;
    if (!list->tail) list->tail = node;
    list->count++;
}

BINTR_API void bintr_slist_push_back(bintr_slist_t *list, bintr_slist_hook_t *node) {
    if (!list || !node) return;
    node->next = NULL;
    if (list->tail) {
        list->tail->next = node;
        list->tail       = node;
    } else {
        list->head = list->tail = node;
    }
    list->count++;
}

BINTR_API bintr_slist_hook_t *bintr_slist_pop_front(bintr_slist_t *list) {
    if (!list || !list->head) return NULL;
    bintr_slist_hook_t *n = list->head;
    list->head = n->next;
    if (!list->head) list->tail = NULL;
    n->next = NULL;
    list->count--;
    return n;
}

BINTR_API void bintr_slist_insert_after(bintr_slist_t *list, bintr_slist_hook_t *prev, bintr_slist_hook_t *node) {
    if (!list || !node) return;
    if (!prev) {
        bintr_slist_push_front(list, node);
        return;
    }
    node->next = prev->next;
    prev->next = node;
    if (list->tail == prev) list->tail = node;
    list->count++;
}

BINTR_API bintr_slist_hook_t *bintr_slist_erase_after(bintr_slist_t *list, bintr_slist_hook_t *prev) {
    if (!list) return NULL;
    if (!prev) return bintr_slist_pop_front(list);
    bintr_slist_hook_t *victim = prev->next;
    if (!victim) return NULL;
    prev->next = victim->next;
    if (list->tail == victim) list->tail = prev;
    victim->next = NULL;
    list->count--;
    return victim;
}

BINTR_API bool bintr_slist_remove(bintr_slist_t *list, bintr_slist_hook_t *target) {
    if (!list || !target || !list->head) return false;
    if (list->head == target) {
        (void)bintr_slist_pop_front(list);
        return true;
    }
    bintr_slist_hook_t *prev = list->head;
    while (prev->next && prev->next != target) {
        prev = prev->next;
    }
    if (!prev->next) return false;
    (void)bintr_slist_erase_after(list, prev);
    return true;
}

BINTR_API void bintr_slist_reverse(bintr_slist_t *list) {
    if (!list || list->count <= 1u) return;
    bintr_slist_hook_t *old_head = list->head;
    bintr_slist_hook_t *prev     = NULL;
    bintr_slist_hook_t *cur      = list->head;
    while (cur) {
        bintr_slist_hook_t *next = cur->next;
        cur->next = prev;
        prev      = cur;
        cur       = next;
    }
    list->head = prev;
    list->tail = old_head;
}

static bintr_slist_hook_t *bi_slist_merge(
    bintr_slist_hook_t *a,
    bintr_slist_hook_t *b,
    bintr_slist_cmp_fn  cmp,
    void               *ctx)
{
    bintr_slist_hook_t dummy;
    bintr_slist_hook_t *tail = &dummy;
    dummy.next = NULL;

    while (a && b) {
        if (cmp(a, b, ctx) <= 0) {
            tail->next = a;
            a = a->next;
        } else {
            tail->next = b;
            b = b->next;
        }
        tail = tail->next;
    }
    tail->next = a ? a : b;
    return dummy.next;
}

BINTR_API void bintr_slist_sort(bintr_slist_t *list, bintr_slist_cmp_fn cmp, void *ctx) {
    if (!list || !cmp || list->count <= 1u) return;

    bintr_slist_hook_t *head = list->head;
    bintr_slist_hook_t *bins[64];
    memset(bins, 0, sizeof(bins));
    size_t max_bin = 0;

    while (head) {
        bintr_slist_hook_t *carry = head;
        head = head->next;
        carry->next = NULL;

        size_t b = 0;
        while (b < 64u && bins[b] != NULL) {
            carry = bi_slist_merge(bins[b], carry, cmp, ctx);
            bins[b] = NULL;
            b++;
        }
        if (b == 64u) b = 63u;
        bins[b] = carry;
        if (b > max_bin) max_bin = b;
    }

    bintr_slist_hook_t *sorted = NULL;
    for (size_t b = 0; b <= max_bin; ++b) {
        if (bins[b]) {
            sorted = bi_slist_merge(bins[b], sorted, cmp, ctx);
        }
    }

    list->head = sorted;
    bintr_slist_hook_t *t = sorted;
    while (t && t->next) t = t->next;
    list->tail = t;
}

/* =========================================================================
 * 5. Intrusive Zero-Allocation Hash Table (`bintr_hashtable_t`)
 * ========================================================================= */
BINTR_API bool bintr_hashtable_init(
    bintr_hashtable_t   *ht,
    bintr_hbucket_t     *buckets,
    size_t               bucket_count,
    bintr_node_hash_fn   node_hash,
    bintr_key_hash_fn    key_hash,
    bintr_node_eq_fn     node_eq,
    bintr_key_node_eq_fn key_eq,
    void                *cb_ctx)
{
    if (!ht || !buckets || bucket_count == 0 || !node_hash || !node_eq) return false;
    memset(buckets, 0, bucket_count * sizeof(bintr_hbucket_t));
    ht->buckets      = buckets;
    ht->bucket_count = bucket_count;
    ht->count        = 0;
    ht->node_hash    = node_hash;
    ht->key_hash     = key_hash;
    ht->node_eq      = node_eq;
    ht->key_eq       = key_eq;
    ht->cb_ctx       = cb_ctx;
    return true;
}

BINTR_API void bintr_hashtable_clear(bintr_hashtable_t *ht) {
    if (!ht || !ht->buckets) return;
    for (size_t i = 0; i < ht->bucket_count; ++i) {
        bintr_hash_hook_t *cur = ht->buckets[i].head;
        while (cur) {
            bintr_hash_hook_t *next = cur->next;
            cur->next = NULL;
            cur = next;
        }
        ht->buckets[i].head = NULL;
    }
    ht->count = 0;
}

BINTR_API bool   bintr_hashtable_empty(const bintr_hashtable_t *ht)        { return !ht || ht->count == 0; }
BINTR_API size_t bintr_hashtable_size(const bintr_hashtable_t *ht)         { return ht ? ht->count : 0; }
BINTR_API size_t bintr_hashtable_bucket_count(const bintr_hashtable_t *ht) { return ht ? ht->bucket_count : 0; }

BINTR_API bool bintr_hashtable_rehash(
    bintr_hashtable_t *ht,
    bintr_hbucket_t   *new_buckets,
    size_t             new_bucket_count)
{
    if (!ht || !new_buckets || new_bucket_count == 0 || new_buckets == ht->buckets) return false;
    memset(new_buckets, 0, new_bucket_count * sizeof(bintr_hbucket_t));

    for (size_t i = 0; i < ht->bucket_count; ++i) {
        bintr_hash_hook_t *cur = ht->buckets[i].head;
        ht->buckets[i].head = NULL;
        while (cur) {
            bintr_hash_hook_t *next = cur->next;
            /* Uses cached `cur->hash` without invoking hash callback! */
            size_t b = (size_t)(cur->hash % (uint64_t)new_bucket_count);
            cur->next = new_buckets[b].head;
            new_buckets[b].head = cur;
            cur = next;
        }
    }

    ht->buckets      = new_buckets;
    ht->bucket_count = new_bucket_count;
    return true;
}

BINTR_API bool bintr_hashtable_insert_unique(
    bintr_hashtable_t  *ht,
    bintr_hash_hook_t  *node,
    bintr_hash_hook_t **out_existing)
{
    if (out_existing) *out_existing = NULL;
    if (!ht || !node || ht->bucket_count == 0) return false;

    uint64_t h = ht->node_hash(node, ht->cb_ctx);
    size_t b   = (size_t)(h % (uint64_t)ht->bucket_count);

    for (bintr_hash_hook_t *cur = ht->buckets[b].head; cur != NULL; cur = cur->next) {
        if (cur->hash == h && ht->node_eq(cur, node, ht->cb_ctx)) {
            if (out_existing) *out_existing = cur;
            return false;
        }
    }

    node->hash = h;
    node->next = ht->buckets[b].head;
    ht->buckets[b].head = node;
    ht->count++;
    return true;
}

BINTR_API void bintr_hashtable_insert_equal(bintr_hashtable_t *ht, bintr_hash_hook_t *node) {
    if (!ht || !node || ht->bucket_count == 0) return;
    uint64_t h = ht->node_hash(node, ht->cb_ctx);
    size_t b   = (size_t)(h % (uint64_t)ht->bucket_count);

    node->hash = h;
    /* Group equal keys contiguously so multi-key iteration visits equal ranges together */
    for (bintr_hash_hook_t *cur = ht->buckets[b].head; cur != NULL; cur = cur->next) {
        if (cur->hash == h && ht->node_eq(cur, node, ht->cb_ctx)) {
            node->next = cur->next;
            cur->next  = node;
            ht->count++;
            return;
        }
    }

    node->next = ht->buckets[b].head;
    ht->buckets[b].head = node;
    ht->count++;
}

BINTR_API bintr_hash_hook_t *bintr_hashtable_find(const bintr_hashtable_t *ht, const void *key) {
    if (!ht || !ht->key_hash || !ht->key_eq || ht->count == 0) return NULL;
    uint64_t h = ht->key_hash(key, ht->cb_ctx);
    size_t b   = (size_t)(h % (uint64_t)ht->bucket_count);

    for (bintr_hash_hook_t *cur = ht->buckets[b].head; cur != NULL; cur = cur->next) {
        if (cur->hash == h && ht->key_eq(key, cur, ht->cb_ctx)) {
            return cur;
        }
    }
    return NULL;
}

BINTR_API size_t bintr_hashtable_count(const bintr_hashtable_t *ht, const void *key) {
    if (!ht || !ht->key_hash || !ht->key_eq || ht->count == 0) return 0;
    uint64_t h = ht->key_hash(key, ht->cb_ctx);
    size_t b   = (size_t)(h % (uint64_t)ht->bucket_count);
    size_t cnt = 0;
    for (bintr_hash_hook_t *cur = ht->buckets[b].head; cur != NULL; cur = cur->next) {
        if (cur->hash == h && ht->key_eq(key, cur, ht->cb_ctx)) {
            cnt++;
        }
    }
    return cnt;
}

BINTR_API bool bintr_hashtable_erase(bintr_hashtable_t *ht, bintr_hash_hook_t *node) {
    if (!ht || !node || ht->count == 0) return false;
    size_t b = (size_t)(node->hash % (uint64_t)ht->bucket_count);

    bintr_hash_hook_t **pp = &ht->buckets[b].head;
    while (*pp) {
        if (*pp == node) {
            *pp = node->next;
            node->next = NULL;
            ht->count--;
            return true;
        }
        pp = &(*pp)->next;
    }
    return false;
}

BINTR_API size_t bintr_hashtable_erase_key(bintr_hashtable_t *ht, const void *key) {
    if (!ht || !ht->key_hash || !ht->key_eq || ht->count == 0) return 0;
    uint64_t h = ht->key_hash(key, ht->cb_ctx);
    size_t b   = (size_t)(h % (uint64_t)ht->bucket_count);
    size_t erased = 0;

    bintr_hash_hook_t **pp = &ht->buckets[b].head;
    while (*pp) {
        bintr_hash_hook_t *cur = *pp;
        if (cur->hash == h && ht->key_eq(key, cur, ht->cb_ctx)) {
            *pp = cur->next;
            cur->next = NULL;
            ht->count--;
            erased++;
        } else {
            pp = &cur->next;
        }
    }
    return erased;
}

BINTR_API void bintr_hash_iter_init(bintr_hash_iter_t *it, const bintr_hashtable_t *ht) {
    if (!it) return;
    it->ht         = ht;
    it->bucket_idx = 0;
    it->cur        = NULL;
    if (!ht || ht->count == 0) return;
    for (size_t i = 0; i < ht->bucket_count; ++i) {
        if (ht->buckets[i].head) {
            it->bucket_idx = i;
            it->cur        = ht->buckets[i].head;
            break;
        }
    }
}

BINTR_API bintr_hash_hook_t *bintr_hash_iter_next(bintr_hash_iter_t *it) {
    if (!it || !it->ht || !it->cur) return NULL;
    bintr_hash_hook_t *out = it->cur;
    if (out->next) {
        it->cur = out->next;
        return out;
    }
    it->cur = NULL;
    for (size_t i = it->bucket_idx + 1u; i < it->ht->bucket_count; ++i) {
        if (it->ht->buckets[i].head) {
            it->bucket_idx = i;
            it->cur        = it->ht->buckets[i].head;
            break;
        }
    }
    return out;
}
