/*
 * bcont_assoc.c - Ordered flat & Red-Black Tree associative containers
 *
 * Mirrors Boost.Container:
 *   - flat_map, flat_multimap, flat_set, flat_multiset (contiguous sorted vector + nth/index_of)
 *   - map, multimap, set, multiset (balanced Red-Black Tree with node stability)
 */

#include "bcont_internal.h"

/* =========================================================================
 * 1. Flat Associative Containers (bcont_flat_map_t)
 * ========================================================================= */
BCONT_API bool bcont_flat_map_init(
    bcont_flat_map_t *fm,
    size_t            key_size,
    size_t            val_size,
    bcont_cmp_fn      cmp,
    void             *cmp_ctx,
    bool              allow_multi,
    bcont_alloc_t    *alloc)
{
    if (!fm || key_size == 0 || !cmp) return false;
    size_t val_off = (val_size > 0) ? bc_align_ptr(key_size) : key_size;
    size_t stride  = (val_size > 0) ? bc_align_ptr(val_off + val_size) : key_size;

    if (!bcont_vec_init(&fm->storage, stride, alloc)) return false;
    fm->key_size    = key_size;
    fm->val_size    = val_size;
    fm->val_offset  = val_off;
    fm->stride      = stride;
    fm->cmp         = cmp;
    fm->cmp_ctx     = cmp_ctx;
    fm->allow_multi = allow_multi;
    return true;
}

BCONT_API void   bcont_flat_map_destroy(bcont_flat_map_t *fm)      { if (fm) bcont_vec_destroy(&fm->storage); }
BCONT_API void   bcont_flat_map_clear(bcont_flat_map_t *fm)        { if (fm) bcont_vec_clear(&fm->storage); }
BCONT_API size_t bcont_flat_map_size(const bcont_flat_map_t *fm)   { return fm ? fm->storage.size : 0; }
BCONT_API bool   bcont_flat_map_reserve(bcont_flat_map_t *fm, size_t cap) { return fm && bcont_vec_reserve(&fm->storage, cap); }

BCONT_API size_t bcont_flat_map_lower_bound(const bcont_flat_map_t *fm, const void *key) {
    if (!fm || !key) return 0;
    size_t lo = 0;
    size_t hi = fm->storage.size;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        const void *mk = fm->storage.data + mid * fm->stride;
        if (fm->cmp(mk, key, fm->cmp_ctx) < 0) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return lo;
}

BCONT_API size_t bcont_flat_map_upper_bound(const bcont_flat_map_t *fm, const void *key) {
    if (!fm || !key) return 0;
    size_t lo = 0;
    size_t hi = fm->storage.size;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        const void *mk = fm->storage.data + mid * fm->stride;
        if (fm->cmp(key, mk, fm->cmp_ctx) < 0) {
            hi = mid;
        } else {
            lo = mid + 1u;
        }
    }
    return lo;
}

BCONT_API size_t bcont_flat_map_index_of(const bcont_flat_map_t *fm, const void *key) {
    if (!fm || !key) return BCONT_NPOS;
    size_t idx = bcont_flat_map_lower_bound(fm, key);
    if (idx < fm->storage.size) {
        const void *k = fm->storage.data + idx * fm->stride;
        if (fm->cmp(k, key, fm->cmp_ctx) == 0) {
            return idx;
        }
    }
    return BCONT_NPOS;
}

BCONT_API const void *bcont_flat_map_nth_key(const bcont_flat_map_t *fm, size_t idx) {
    if (!fm || idx >= fm->storage.size) return NULL;
    return fm->storage.data + idx * fm->stride;
}

BCONT_API void *bcont_flat_map_nth_val(const bcont_flat_map_t *fm, size_t idx) {
    if (!fm || idx >= fm->storage.size) return NULL;
    unsigned char *slot = fm->storage.data + idx * fm->stride;
    return (fm->val_size > 0) ? (void *)(slot + fm->val_offset) : (void *)slot;
}

BCONT_API void *bcont_flat_map_get(const bcont_flat_map_t *fm, const void *key) {
    size_t idx = bcont_flat_map_index_of(fm, key);
    return (idx == BCONT_NPOS) ? NULL : bcont_flat_map_nth_val(fm, idx);
}

BCONT_API bool bcont_flat_map_contains(const bcont_flat_map_t *fm, const void *key) {
    return bcont_flat_map_index_of(fm, key) != BCONT_NPOS;
}

BCONT_API size_t bcont_flat_map_count(const bcont_flat_map_t *fm, const void *key) {
    if (!fm || !key) return 0;
    size_t lo = bcont_flat_map_lower_bound(fm, key);
    size_t hi = bcont_flat_map_upper_bound(fm, key);
    return hi - lo;
}

static bool bc_flat_insert_impl(
    bcont_flat_map_t *fm,
    const void       *key,
    const void       *val,
    bool              assign_if_exists,
    bool             *out_inserted)
{
    if (out_inserted) *out_inserted = false;
    if (!fm || !key || (fm->val_size > 0 && !val)) return false;

    size_t pos;
    if (fm->allow_multi) {
        pos = bcont_flat_map_upper_bound(fm, key);
    } else {
        pos = bcont_flat_map_lower_bound(fm, key);
        if (pos < fm->storage.size) {
            unsigned char *existing = fm->storage.data + pos * fm->stride;
            if (fm->cmp(existing, key, fm->cmp_ctx) == 0) {
                if (assign_if_exists && fm->val_size > 0) {
                    memcpy(existing + fm->val_offset, val, fm->val_size);
                }
                return true;
            }
        }
    }

    unsigned char sbuf[256];
    unsigned char *entry = (fm->stride <= sizeof(sbuf))
                           ? sbuf
                           : (unsigned char *)bc_alloc(fm->storage.alloc, fm->stride);
    if (!entry) return false;
    memset(entry, 0, fm->stride);
    memcpy(entry, key, fm->key_size);
    if (fm->val_size > 0) {
        memcpy(entry + fm->val_offset, val, fm->val_size);
    }

    bool ok = bcont_vec_insert(&fm->storage, pos, entry, 1u);
    if (entry != sbuf) bc_free(fm->storage.alloc, entry, fm->stride);
    if (ok && out_inserted) *out_inserted = true;
    return ok;
}

BCONT_API bool bcont_flat_map_insert(bcont_flat_map_t *fm, const void *key, const void *val, bool *out_inserted) {
    return bc_flat_insert_impl(fm, key, val, false, out_inserted);
}

BCONT_API bool bcont_flat_map_insert_or_assign(bcont_flat_map_t *fm, const void *key, const void *val, bool *out_inserted) {
    return bc_flat_insert_impl(fm, key, val, true, out_inserted);
}

BCONT_API size_t bcont_flat_map_erase_key(bcont_flat_map_t *fm, const void *key) {
    if (!fm || !key) return 0;
    size_t lo = bcont_flat_map_lower_bound(fm, key);
    size_t hi = bcont_flat_map_upper_bound(fm, key);
    size_t cnt = hi - lo;
    if (cnt > 0) (void)bcont_vec_erase(&fm->storage, lo, cnt);
    return cnt;
}

BCONT_API bool bcont_flat_map_erase_at(bcont_flat_map_t *fm, size_t idx) {
    return fm && bcont_vec_erase(&fm->storage, idx, 1u);
}

/* =========================================================================
 * 2. Red-Black Tree Associative Containers (bcont_tree_map_t)
 * ========================================================================= */
static inline bool bc_rb_is_red(const bcont_tree_node_t *n) {
    return n != NULL && n->is_red != 0;
}

static inline const void *bc_rb_key(const bcont_tree_map_t *tm, const bcont_tree_node_t *n) {
    return (const unsigned char *)n + tm->key_offset;
}

static inline void *bc_rb_val(const bcont_tree_map_t *tm, bcont_tree_node_t *n) {
    return (unsigned char *)n + ((tm->val_size > 0) ? tm->val_offset : tm->key_offset);
}

BCONT_API bool bcont_tree_map_init(
    bcont_tree_map_t *tm,
    size_t            key_size,
    size_t            val_size,
    bcont_cmp_fn      cmp,
    void             *cmp_ctx,
    bool              allow_multi,
    bcont_alloc_t    *alloc)
{
    if (!tm || key_size == 0 || !cmp) return false;
    size_t key_off = bc_align_ptr(sizeof(bcont_tree_node_t));
    size_t val_off = (val_size > 0) ? bc_align_ptr(key_off + key_size) : (key_off + key_size);
    size_t total   = (val_size > 0) ? bc_align_ptr(val_off + val_size) : bc_align_ptr(key_off + key_size);

    tm->root        = NULL;
    tm->size        = 0;
    tm->key_size    = key_size;
    tm->val_size    = val_size;
    tm->key_offset  = key_off;
    tm->val_offset  = val_off;
    tm->node_bytes  = total;
    tm->cmp         = cmp;
    tm->cmp_ctx     = cmp_ctx;
    tm->alloc       = bc_resolve_alloc(alloc);
    tm->allow_multi = allow_multi;
    return true;
}

BCONT_API void bcont_tree_map_clear(bcont_tree_map_t *tm) {
    if (!tm) return;
    /* Iterative post-order O(N) teardown without recursion */
    bcont_tree_node_t *cur = tm->root;
    while (cur) {
        if (cur->left) {
            cur = cur->left;
        } else if (cur->right) {
            cur = cur->right;
        } else {
            bcont_tree_node_t *p = cur->parent;
            if (p) {
                if (p->left == cur) p->left = NULL;
                else p->right = NULL;
            }
            bc_free(tm->alloc, cur, tm->node_bytes);
            cur = p;
        }
    }
    tm->root = NULL;
    tm->size = 0;
}

BCONT_API void bcont_tree_map_destroy(bcont_tree_map_t *tm) {
    bcont_tree_map_clear(tm);
}

BCONT_API size_t bcont_tree_map_size(const bcont_tree_map_t *tm) {
    return tm ? tm->size : 0;
}

static void bc_rb_rotate_left(bcont_tree_map_t *tm, bcont_tree_node_t *x) {
    bcont_tree_node_t *y = x->right;
    x->right = y->left;
    if (y->left) y->left->parent = x;
    y->parent = x->parent;
    if (!x->parent) tm->root = y;
    else if (x == x->parent->left) x->parent->left = y;
    else x->parent->right = y;
    y->left = x;
    x->parent = y;
}

static void bc_rb_rotate_right(bcont_tree_map_t *tm, bcont_tree_node_t *x) {
    bcont_tree_node_t *y = x->left;
    x->left = y->right;
    if (y->right) y->right->parent = x;
    y->parent = x->parent;
    if (!x->parent) tm->root = y;
    else if (x == x->parent->right) x->parent->right = y;
    else x->parent->left = y;
    y->right = x;
    x->parent = y;
}

static void bc_rb_insert_fixup(bcont_tree_map_t *tm, bcont_tree_node_t *z) {
    while (z->parent && z->parent->is_red) {
        bcont_tree_node_t *gp = z->parent->parent;
        if (z->parent == gp->left) {
            bcont_tree_node_t *uncle = gp->right;
            if (bc_rb_is_red(uncle)) {
                z->parent->is_red = 0;
                uncle->is_red = 0;
                gp->is_red = 1;
                z = gp;
            } else {
                if (z == z->parent->right) {
                    z = z->parent;
                    bc_rb_rotate_left(tm, z);
                }
                z->parent->is_red = 0;
                gp->is_red = 1;
                bc_rb_rotate_right(tm, gp);
            }
        } else {
            bcont_tree_node_t *uncle = gp->left;
            if (bc_rb_is_red(uncle)) {
                z->parent->is_red = 0;
                uncle->is_red = 0;
                gp->is_red = 1;
                z = gp;
            } else {
                if (z == z->parent->left) {
                    z = z->parent;
                    bc_rb_rotate_right(tm, z);
                }
                z->parent->is_red = 0;
                gp->is_red = 1;
                bc_rb_rotate_left(tm, gp);
            }
        }
    }
    if (tm->root) tm->root->is_red = 0;
}

static bcont_tree_node_t *bc_tree_insert_impl(
    bcont_tree_map_t *tm,
    const void       *key,
    const void       *val,
    bool              assign_if_exists,
    bool             *out_inserted)
{
    if (out_inserted) *out_inserted = false;
    if (!tm || !key || (tm->val_size > 0 && !val)) return NULL;

    bcont_tree_node_t *parent = NULL;
    bcont_tree_node_t *cur = tm->root;
    int last_cmp = 0;

    while (cur) {
        parent = cur;
        last_cmp = tm->cmp(key, bc_rb_key(tm, cur), tm->cmp_ctx);
        if (last_cmp == 0 && !tm->allow_multi) {
            if (assign_if_exists && tm->val_size > 0) {
                memcpy(bc_rb_val(tm, cur), val, tm->val_size);
            }
            return cur;
        }
        if (last_cmp < 0) cur = cur->left;
        else cur = cur->right; /* Equal multi-keys insert on right to preserve insertion order */
    }

    bcont_tree_node_t *node = (bcont_tree_node_t *)bc_alloc(tm->alloc, tm->node_bytes);
    if (!node) return NULL;
    node->parent = parent;
    node->left   = NULL;
    node->right  = NULL;
    node->is_red = 1;
    memcpy((unsigned char *)node + tm->key_offset, key, tm->key_size);
    if (tm->val_size > 0) {
        memcpy((unsigned char *)node + tm->val_offset, val, tm->val_size);
    }

    if (!parent) tm->root = node;
    else if (last_cmp < 0) parent->left = node;
    else parent->right = node;

    tm->size++;
    bc_rb_insert_fixup(tm, node);
    if (out_inserted) *out_inserted = true;
    return node;
}

BCONT_API bcont_tree_node_t *bcont_tree_map_insert(bcont_tree_map_t *tm, const void *key, const void *val, bool *out_inserted) {
    return bc_tree_insert_impl(tm, key, val, false, out_inserted);
}

BCONT_API bcont_tree_node_t *bcont_tree_map_insert_or_assign(bcont_tree_map_t *tm, const void *key, const void *val, bool *out_inserted) {
    return bc_tree_insert_impl(tm, key, val, true, out_inserted);
}

BCONT_API bcont_tree_node_t *bcont_tree_map_lower_bound(const bcont_tree_map_t *tm, const void *key) {
    if (!tm || !key) return NULL;
    bcont_tree_node_t *res = NULL;
    bcont_tree_node_t *cur = tm->root;
    while (cur) {
        if (tm->cmp(bc_rb_key(tm, cur), key, tm->cmp_ctx) < 0) {
            cur = cur->right;
        } else {
            res = cur;
            cur = cur->left;
        }
    }
    return res;
}

BCONT_API bcont_tree_node_t *bcont_tree_map_upper_bound(const bcont_tree_map_t *tm, const void *key) {
    if (!tm || !key) return NULL;
    bcont_tree_node_t *res = NULL;
    bcont_tree_node_t *cur = tm->root;
    while (cur) {
        if (tm->cmp(key, bc_rb_key(tm, cur), tm->cmp_ctx) < 0) {
            res = cur;
            cur = cur->left;
        } else {
            cur = cur->right;
        }
    }
    return res;
}

BCONT_API bcont_tree_node_t *bcont_tree_map_find_node(const bcont_tree_map_t *tm, const void *key) {
    bcont_tree_node_t *lb = bcont_tree_map_lower_bound(tm, key);
    if (lb && tm->cmp(bc_rb_key(tm, lb), key, tm->cmp_ctx) == 0) {
        return lb;
    }
    return NULL;
}

BCONT_API void *bcont_tree_map_get(const bcont_tree_map_t *tm, const void *key) {
    bcont_tree_node_t *n = bcont_tree_map_find_node(tm, key);
    return n ? bc_rb_val(tm, n) : NULL;
}

BCONT_API bool bcont_tree_map_contains(const bcont_tree_map_t *tm, const void *key) {
    return bcont_tree_map_find_node(tm, key) != NULL;
}

BCONT_API size_t bcont_tree_map_count(const bcont_tree_map_t *tm, const void *key) {
    if (!tm || !key) return 0;
    bcont_tree_node_t *cur = bcont_tree_map_lower_bound(tm, key);
    bcont_tree_node_t *end = bcont_tree_map_upper_bound(tm, key);
    size_t cnt = 0;
    while (cur != end) {
        cnt++;
        cur = bcont_tree_map_next(cur);
    }
    return cnt;
}

BCONT_API bcont_tree_node_t *bcont_tree_map_first(const bcont_tree_map_t *tm) {
    if (!tm || !tm->root) return NULL;
    bcont_tree_node_t *cur = tm->root;
    while (cur->left) cur = cur->left;
    return cur;
}

BCONT_API bcont_tree_node_t *bcont_tree_map_last(const bcont_tree_map_t *tm) {
    if (!tm || !tm->root) return NULL;
    bcont_tree_node_t *cur = tm->root;
    while (cur->right) cur = cur->right;
    return cur;
}

BCONT_API bcont_tree_node_t *bcont_tree_map_next(const bcont_tree_node_t *node) {
    if (!node) return NULL;
    if (node->right) {
        bcont_tree_node_t *cur = node->right;
        while (cur->left) cur = cur->left;
        return cur;
    }
    const bcont_tree_node_t *cur = node;
    bcont_tree_node_t *p = cur->parent;
    while (p && cur == p->right) {
        cur = p;
        p = p->parent;
    }
    return p;
}

BCONT_API bcont_tree_node_t *bcont_tree_map_prev(const bcont_tree_node_t *node) {
    if (!node) return NULL;
    if (node->left) {
        bcont_tree_node_t *cur = node->left;
        while (cur->right) cur = cur->right;
        return cur;
    }
    const bcont_tree_node_t *cur = node;
    bcont_tree_node_t *p = cur->parent;
    while (p && cur == p->left) {
        cur = p;
        p = p->parent;
    }
    return p;
}

BCONT_API const void *bcont_tree_map_node_key(const bcont_tree_map_t *tm, const bcont_tree_node_t *node) {
    return (tm && node) ? bc_rb_key(tm, node) : NULL;
}

BCONT_API void *bcont_tree_map_node_val(const bcont_tree_map_t *tm, bcont_tree_node_t *node) {
    return (tm && node) ? bc_rb_val(tm, node) : NULL;
}

static void bc_rb_transplant(bcont_tree_map_t *tm, bcont_tree_node_t *u, bcont_tree_node_t *v) {
    if (!u->parent) tm->root = v;
    else if (u == u->parent->left) u->parent->left = v;
    else u->parent->right = v;
    if (v) v->parent = u->parent;
}

static void bc_rb_erase_fixup(bcont_tree_map_t *tm, bcont_tree_node_t *x, bcont_tree_node_t *x_parent) {
    while (x != tm->root && !bc_rb_is_red(x)) {
        if (x == x_parent->left) {
            bcont_tree_node_t *w = x_parent->right;
            if (bc_rb_is_red(w)) {
                w->is_red = 0;
                x_parent->is_red = 1;
                bc_rb_rotate_left(tm, x_parent);
                w = x_parent->right;
            }
            if (!bc_rb_is_red(w->left) && !bc_rb_is_red(w->right)) {
                w->is_red = 1;
                x = x_parent;
                x_parent = x->parent;
            } else {
                if (!bc_rb_is_red(w->right)) {
                    if (w->left) w->left->is_red = 0;
                    w->is_red = 1;
                    bc_rb_rotate_right(tm, w);
                    w = x_parent->right;
                }
                w->is_red = x_parent->is_red;
                x_parent->is_red = 0;
                if (w->right) w->right->is_red = 0;
                bc_rb_rotate_left(tm, x_parent);
                x = tm->root;
                break;
            }
        } else {
            bcont_tree_node_t *w = x_parent->left;
            if (bc_rb_is_red(w)) {
                w->is_red = 0;
                x_parent->is_red = 1;
                bc_rb_rotate_right(tm, x_parent);
                w = x_parent->left;
            }
            if (!bc_rb_is_red(w->right) && !bc_rb_is_red(w->left)) {
                w->is_red = 1;
                x = x_parent;
                x_parent = x->parent;
            } else {
                if (!bc_rb_is_red(w->left)) {
                    if (w->right) w->right->is_red = 0;
                    w->is_red = 1;
                    bc_rb_rotate_left(tm, w);
                    w = x_parent->left;
                }
                w->is_red = x_parent->is_red;
                x_parent->is_red = 0;
                if (w->left) w->left->is_red = 0;
                bc_rb_rotate_right(tm, x_parent);
                x = tm->root;
                break;
            }
        }
    }
    if (x) x->is_red = 0;
}

BCONT_API void bcont_tree_map_erase_node(bcont_tree_map_t *tm, bcont_tree_node_t *z) {
    if (!tm || !z || tm->size == 0) return;

    bcont_tree_node_t *y = z;
    uint8_t y_orig_red = y->is_red;
    bcont_tree_node_t *x = NULL;
    bcont_tree_node_t *x_parent = NULL;

    if (!z->left) {
        x = z->right;
        x_parent = z->parent;
        bc_rb_transplant(tm, z, z->right);
    } else if (!z->right) {
        x = z->left;
        x_parent = z->parent;
        bc_rb_transplant(tm, z, z->left);
    } else {
        y = z->right;
        while (y->left) y = y->left;
        y_orig_red = y->is_red;
        x = y->right;
        if (y->parent == z) {
            x_parent = y;
        } else {
            x_parent = y->parent;
            bc_rb_transplant(tm, y, y->right);
            y->right = z->right;
            y->right->parent = y;
        }
        bc_rb_transplant(tm, z, y);
        y->left = z->left;
        y->left->parent = y;
        y->is_red = z->is_red;
    }

    bc_free(tm->alloc, z, tm->node_bytes);
    tm->size--;

    if (tm->root && !y_orig_red) {
        bc_rb_erase_fixup(tm, x, x_parent);
    } else if (tm->root) {
        tm->root->is_red = 0;
    }
}

BCONT_API size_t bcont_tree_map_erase_key(bcont_tree_map_t *tm, const void *key) {
    if (!tm || !key) return 0;
    size_t erased = 0;
    bcont_tree_node_t *cur = bcont_tree_map_lower_bound(tm, key);
    while (cur && tm->cmp(bc_rb_key(tm, cur), key, tm->cmp_ctx) == 0) {
        bcont_tree_node_t *next = bcont_tree_map_next(cur);
        bcont_tree_map_erase_node(tm, cur);
        erased++;
        cur = next;
    }
    return erased;
}

static bool bc_rb_verify_rec(
    const bcont_tree_map_t  *tm,
    const bcont_tree_node_t *n,
    const bcont_tree_node_t *expected_parent,
    size_t                  *out_black_height,
    size_t                  *io_count)
{
    if (!n) {
        *out_black_height = 1u;
        return true;
    }
    if (n->parent != expected_parent) return false;
    if (n->is_red && (bc_rb_is_red(n->left) || bc_rb_is_red(n->right))) return false;

    if (n->left) {
        int c = tm->cmp(bc_rb_key(tm, n->left), bc_rb_key(tm, n), tm->cmp_ctx);
        if (tm->allow_multi ? (c > 0) : (c >= 0)) return false;
    }
    if (n->right) {
        int c = tm->cmp(bc_rb_key(tm, n), bc_rb_key(tm, n->right), tm->cmp_ctx);
        if (tm->allow_multi ? (c > 0) : (c >= 0)) return false;
    }

    (*io_count)++;
    size_t bh_l = 0, bh_r = 0;
    if (!bc_rb_verify_rec(tm, n->left, n, &bh_l, io_count)) return false;
    if (!bc_rb_verify_rec(tm, n->right, n, &bh_r, io_count)) return false;
    if (bh_l != bh_r) return false;

    *out_black_height = bh_l + (n->is_red ? 0u : 1u);
    return true;
}

BCONT_API bool bcont_tree_map_verify_rb(const bcont_tree_map_t *tm) {
    if (!tm) return false;
    if (!tm->root) return tm->size == 0;
    if (tm->root->is_red) return false;
    size_t bh = 0, cnt = 0;
    if (!bc_rb_verify_rec(tm, tm->root, NULL, &bh, &cnt)) return false;
    return cnt == tm->size;
}
