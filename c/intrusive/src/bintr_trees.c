/*
 * bintr_trees.c - Zero-allocation intrusive Red-Black tree & AVL tree
 */

#include "bintr_internal.h"

/* =========================================================================
 * 3. Intrusive Red-Black Tree (`bintr_rbtree_t`)
 * ========================================================================= */
static inline bool rb_is_red(const bintr_rb_hook_t *n) {
    return n != NULL && n->color == BINTR_RB_RED;
}

static inline bool rb_is_black(const bintr_rb_hook_t *n) {
    return n == NULL || n->color == BINTR_RB_BLACK;
}

static void rb_rotate_left(bintr_rbtree_t *t, bintr_rb_hook_t *x) {
    bintr_rb_hook_t *y = x->right;
    x->right = y->left;
    if (y->left) y->left->parent = x;
    y->parent = x->parent;
    if (!x->parent)             t->root = y;
    else if (x == x->parent->left) x->parent->left = y;
    else                        x->parent->right = y;
    y->left   = x;
    x->parent = y;
}

static void rb_rotate_right(bintr_rbtree_t *t, bintr_rb_hook_t *y) {
    bintr_rb_hook_t *x = y->left;
    y->left = x->right;
    if (x->right) x->right->parent = y;
    x->parent = y->parent;
    if (!y->parent)             t->root = x;
    else if (y == y->parent->left) y->parent->left = x;
    else                        y->parent->right = x;
    x->right  = y;
    y->parent = x;
}

static void rb_insert_fixup(bintr_rbtree_t *t, bintr_rb_hook_t *z) {
    while (rb_is_red(z->parent)) {
        bintr_rb_hook_t *p  = z->parent;
        bintr_rb_hook_t *gp = p->parent;
        if (p == gp->left) {
            bintr_rb_hook_t *u = gp->right;
            if (rb_is_red(u)) {
                p->color  = BINTR_RB_BLACK;
                u->color  = BINTR_RB_BLACK;
                gp->color = BINTR_RB_RED;
                z         = gp;
            } else {
                if (z == p->right) {
                    z = p;
                    rb_rotate_left(t, z);
                    p  = z->parent;
                    gp = p->parent;
                }
                p->color  = BINTR_RB_BLACK;
                gp->color = BINTR_RB_RED;
                rb_rotate_right(t, gp);
            }
        } else {
            bintr_rb_hook_t *u = gp->left;
            if (rb_is_red(u)) {
                p->color  = BINTR_RB_BLACK;
                u->color  = BINTR_RB_BLACK;
                gp->color = BINTR_RB_RED;
                z         = gp;
            } else {
                if (z == p->left) {
                    z = p;
                    rb_rotate_right(t, z);
                    p  = z->parent;
                    gp = p->parent;
                }
                p->color  = BINTR_RB_BLACK;
                gp->color = BINTR_RB_RED;
                rb_rotate_left(t, gp);
            }
        }
    }
    if (t->root) t->root->color = BINTR_RB_BLACK;
}

/* Swap structural links + color between two-child victim `z` and its leftmost right descendant `y` */
static void rb_swap_with_succ_safe(bintr_rbtree_t *t, bintr_rb_hook_t *z, bintr_rb_hook_t *y) {
    uint8_t tmp_c = z->color;
    z->color      = y->color;
    y->color      = tmp_c;

    bintr_rb_hook_t *zp = z->parent;
    bintr_rb_hook_t *zl = z->left;
    bintr_rb_hook_t *zr = z->right;
    bintr_rb_hook_t *yp = y->parent;
    bintr_rb_hook_t *yr = y->right; /* y->left is NULL */

    y->parent = zp;
    if (!zp)                t->root   = y;
    else if (zp->left == z) zp->left  = y;
    else                    zp->right = y;

    y->left    = zl;
    zl->parent = y;

    if (y == zr) {
        y->right  = z;
        z->parent = y;
    } else {
        y->right   = zr;
        zr->parent = y;
        yp->left   = z;
        z->parent  = yp;
    }
    z->left  = NULL;
    z->right = yr;
    if (yr) yr->parent = z;
}

static void rb_delete_fixup(bintr_rbtree_t *t, bintr_rb_hook_t *x, bintr_rb_hook_t *x_parent) {
    while (x != t->root && rb_is_black(x)) {
        if (x == x_parent->left) {
            bintr_rb_hook_t *w = x_parent->right;
            if (rb_is_red(w)) {
                w->color        = BINTR_RB_BLACK;
                x_parent->color = BINTR_RB_RED;
                rb_rotate_left(t, x_parent);
                w = x_parent->right;
            }
            if (rb_is_black(w->left) && rb_is_black(w->right)) {
                w->color = BINTR_RB_RED;
                x        = x_parent;
                x_parent = x->parent;
            } else {
                if (rb_is_black(w->right)) {
                    if (w->left) w->left->color = BINTR_RB_BLACK;
                    w->color = BINTR_RB_RED;
                    rb_rotate_right(t, w);
                    w = x_parent->right;
                }
                w->color        = x_parent->color;
                x_parent->color = BINTR_RB_BLACK;
                if (w->right) w->right->color = BINTR_RB_BLACK;
                rb_rotate_left(t, x_parent);
                x = t->root;
                break;
            }
        } else {
            bintr_rb_hook_t *w = x_parent->left;
            if (rb_is_red(w)) {
                w->color        = BINTR_RB_BLACK;
                x_parent->color = BINTR_RB_RED;
                rb_rotate_right(t, x_parent);
                w = x_parent->left;
            }
            if (rb_is_black(w->right) && rb_is_black(w->left)) {
                w->color = BINTR_RB_RED;
                x        = x_parent;
                x_parent = x->parent;
            } else {
                if (rb_is_black(w->left)) {
                    if (w->right) w->right->color = BINTR_RB_BLACK;
                    w->color = BINTR_RB_RED;
                    rb_rotate_left(t, w);
                    w = x_parent->left;
                }
                w->color        = x_parent->color;
                x_parent->color = BINTR_RB_BLACK;
                if (w->left) w->left->color = BINTR_RB_BLACK;
                rb_rotate_right(t, x_parent);
                x = t->root;
                break;
            }
        }
    }
    if (x) x->color = BINTR_RB_BLACK;
}

BINTR_API void bintr_rbtree_init(
    bintr_rbtree_t      *tree,
    bintr_rb_node_cmp_fn node_cmp,
    bintr_rb_key_cmp_fn  key_cmp,
    void                *cmp_ctx)
{
    if (!tree) return;
    tree->root     = NULL;
    tree->count    = 0;
    tree->node_cmp = node_cmp;
    tree->key_cmp  = key_cmp;
    tree->cmp_ctx  = cmp_ctx;
}

BINTR_API void bintr_rbtree_clear(bintr_rbtree_t *tree) {
    if (!tree) return;
    /* Iterative post-order unlink (O(N) time, O(1) space!) */
    bintr_rb_hook_t *cur = tree->root;
    while (cur) {
        if (cur->left) {
            cur = cur->left;
        } else if (cur->right) {
            cur = cur->right;
        } else {
            bintr_rb_hook_t *p = cur->parent;
            if (p) {
                if (p->left == cur) p->left = NULL;
                else                p->right = NULL;
            }
            cur->parent = NULL;
            cur->color  = BINTR_RB_RED;
            cur         = p;
        }
    }
    tree->root  = NULL;
    tree->count = 0;
}

BINTR_API bool   bintr_rbtree_empty(const bintr_rbtree_t *tree) { return !tree || tree->count == 0; }
BINTR_API size_t bintr_rbtree_size(const bintr_rbtree_t *tree)  { return tree ? tree->count : 0; }

BINTR_API bool bintr_rbtree_insert_unique(
    bintr_rbtree_t   *tree,
    bintr_rb_hook_t  *node,
    bintr_rb_hook_t **out_existing)
{
    if (out_existing) *out_existing = NULL;
    if (!tree || !node || !tree->node_cmp) return false;

    bintr_rb_hook_t *parent = NULL;
    bintr_rb_hook_t *cur    = tree->root;
    int last_cmp = 0;

    while (cur) {
        parent   = cur;
        last_cmp = tree->node_cmp(node, cur, tree->cmp_ctx);
        if (last_cmp == 0) {
            if (out_existing) *out_existing = cur;
            return false;
        }
        cur = (last_cmp < 0) ? cur->left : cur->right;
    }

    node->parent = parent;
    node->left   = NULL;
    node->right  = NULL;
    node->color  = BINTR_RB_RED;

    if (!parent)           tree->root    = node;
    else if (last_cmp < 0) parent->left  = node;
    else                   parent->right = node;

    tree->count++;
    rb_insert_fixup(tree, node);
    return true;
}

BINTR_API void bintr_rbtree_insert_equal(bintr_rbtree_t *tree, bintr_rb_hook_t *node) {
    if (!tree || !node || !tree->node_cmp) return;

    bintr_rb_hook_t *parent = NULL;
    bintr_rb_hook_t *cur    = tree->root;
    bool go_left = false;

    while (cur) {
        parent = cur;
        int c  = tree->node_cmp(node, cur, tree->cmp_ctx);
        go_left = (c < 0); /* Equal keys go right to preserve insertion order */
        cur = go_left ? cur->left : cur->right;
    }

    node->parent = parent;
    node->left   = NULL;
    node->right  = NULL;
    node->color  = BINTR_RB_RED;

    if (!parent)      tree->root    = node;
    else if (go_left) parent->left  = node;
    else              parent->right = node;

    tree->count++;
    rb_insert_fixup(tree, node);
}

BINTR_API void bintr_rbtree_erase(bintr_rbtree_t *tree, bintr_rb_hook_t *z) {
    if (!tree || !z || tree->count == 0) return;

    if (z->left && z->right) {
        bintr_rb_hook_t *succ = z->right;
        while (succ->left) succ = succ->left;
        rb_swap_with_succ_safe(tree, z, succ);
    }

    /* Now `z` has at most one child */
    bintr_rb_hook_t *child    = z->left ? z->left : z->right;
    bintr_rb_hook_t *z_parent = z->parent;
    uint8_t removed_color     = z->color;

    if (child) child->parent = z_parent;
    if (!z_parent)               tree->root      = child;
    else if (z == z_parent->left) z_parent->left = child;
    else                         z_parent->right = child;

    z->parent = NULL;
    z->left   = NULL;
    z->right  = NULL;
    tree->count--;

    if (removed_color == BINTR_RB_BLACK && tree->root) {
        rb_delete_fixup(tree, child, z_parent);
    } else if (tree->root) {
        tree->root->color = BINTR_RB_BLACK;
    }
}

BINTR_API void bintr_rbtree_replace_node(
    bintr_rbtree_t  *tree,
    bintr_rb_hook_t *victim,
    bintr_rb_hook_t *replacement)
{
    if (!tree || !victim || !replacement || victim == replacement) return;
    *replacement = *victim;
    if (replacement->left)  replacement->left->parent  = replacement;
    if (replacement->right) replacement->right->parent = replacement;
    if (!replacement->parent)                       tree->root = replacement;
    else if (replacement->parent->left == victim)   replacement->parent->left = replacement;
    else                                            replacement->parent->right = replacement;
    victim->parent = victim->left = victim->right = NULL;
}

BINTR_API bintr_rb_hook_t *bintr_rbtree_lower_bound(const bintr_rbtree_t *tree, const void *key) {
    if (!tree || !tree->key_cmp) return NULL;
    bintr_rb_hook_t *res = NULL;
    bintr_rb_hook_t *cur = tree->root;
    while (cur) {
        /* `key_cmp(key, cur) <= 0` means `cur >= key` */
        if (tree->key_cmp(key, cur, tree->cmp_ctx) <= 0) {
            res = cur;
            cur = cur->left;
        } else {
            cur = cur->right;
        }
    }
    return res;
}

BINTR_API bintr_rb_hook_t *bintr_rbtree_upper_bound(const bintr_rbtree_t *tree, const void *key) {
    if (!tree || !tree->key_cmp) return NULL;
    bintr_rb_hook_t *res = NULL;
    bintr_rb_hook_t *cur = tree->root;
    while (cur) {
        /* `key_cmp(key, cur) < 0` means `cur > key` */
        if (tree->key_cmp(key, cur, tree->cmp_ctx) < 0) {
            res = cur;
            cur = cur->left;
        } else {
            cur = cur->right;
        }
    }
    return res;
}

BINTR_API bintr_rb_hook_t *bintr_rbtree_find(const bintr_rbtree_t *tree, const void *key) {
    bintr_rb_hook_t *lb = bintr_rbtree_lower_bound(tree, key);
    if (lb && tree->key_cmp(key, lb, tree->cmp_ctx) == 0) return lb;
    return NULL;
}

BINTR_API size_t bintr_rbtree_erase_key(bintr_rbtree_t *tree, const void *key) {
    if (!tree || !tree->key_cmp) return 0;
    size_t erased = 0;
    bintr_rb_hook_t *cur = bintr_rbtree_lower_bound(tree, key);
    while (cur && tree->key_cmp(key, cur, tree->cmp_ctx) == 0) {
        bintr_rb_hook_t *next = bintr_rbtree_next(cur);
        bintr_rbtree_erase(tree, cur);
        erased++;
        cur = next;
    }
    return erased;
}

BINTR_API bintr_rb_hook_t *bintr_rbtree_first(const bintr_rbtree_t *tree) {
    if (!tree || !tree->root) return NULL;
    bintr_rb_hook_t *n = tree->root;
    while (n->left) n = n->left;
    return n;
}

BINTR_API bintr_rb_hook_t *bintr_rbtree_last(const bintr_rbtree_t *tree) {
    if (!tree || !tree->root) return NULL;
    bintr_rb_hook_t *n = tree->root;
    while (n->right) n = n->right;
    return n;
}

BINTR_API bintr_rb_hook_t *bintr_rbtree_next(const bintr_rb_hook_t *node) {
    if (!node) return NULL;
    if (node->right) {
        bintr_rb_hook_t *n = node->right;
        while (n->left) n = n->left;
        return n;
    }
    const bintr_rb_hook_t *cur = node;
    bintr_rb_hook_t *p = cur->parent;
    while (p && cur == p->right) {
        cur = p;
        p   = p->parent;
    }
    return p;
}

BINTR_API bintr_rb_hook_t *bintr_rbtree_prev(const bintr_rb_hook_t *node) {
    if (!node) return NULL;
    if (node->left) {
        bintr_rb_hook_t *n = node->left;
        while (n->right) n = n->right;
        return n;
    }
    const bintr_rb_hook_t *cur = node;
    bintr_rb_hook_t *p = cur->parent;
    while (p && cur == p->left) {
        cur = p;
        p   = p->parent;
    }
    return p;
}

static int rb_verify_rec(const bintr_rbtree_t *t, const bintr_rb_hook_t *n, const bintr_rb_hook_t *expected_p, size_t *visited) {
    if (!n) return 1;
    if (n->parent != expected_p) return -1;
    if (rb_is_red(n) && (rb_is_red(n->left) || rb_is_red(n->right))) return -1;
    if (n->left && t->node_cmp(n->left, n, t->cmp_ctx) > 0) return -1;
    if (n->right && t->node_cmp(n, n->right, t->cmp_ctx) > 0) return -1;

    (*visited)++;
    int bl = rb_verify_rec(t, n->left, n, visited);
    if (bl < 0) return -1;
    int br = rb_verify_rec(t, n->right, n, visited);
    if (br < 0 || bl != br) return -1;
    return bl + (rb_is_black(n) ? 1 : 0);
}

BINTR_API bool bintr_rbtree_verify(const bintr_rbtree_t *tree) {
    if (!tree) return false;
    if (!tree->root) return tree->count == 0;
    if (rb_is_red(tree->root)) return false;
    size_t visited = 0;
    int bh = rb_verify_rec(tree, tree->root, NULL, &visited);
    return bh > 0 && visited == tree->count;
}

/* =========================================================================
 * 4. Intrusive AVL Height-Balanced Tree (`bintr_avltree_t`)
 * ========================================================================= */
static inline int32_t avl_h(const bintr_avl_hook_t *n) {
    return n ? n->height : 0;
}

static inline void avl_update_h(bintr_avl_hook_t *n) {
    int32_t hl = avl_h(n->left);
    int32_t hr = avl_h(n->right);
    n->height  = 1 + (hl > hr ? hl : hr);
}

static inline int32_t avl_bf(const bintr_avl_hook_t *n) {
    return n ? (avl_h(n->left) - avl_h(n->right)) : 0;
}

static bintr_avl_hook_t *avl_rotate_left(bintr_avltree_t *t, bintr_avl_hook_t *x) {
    bintr_avl_hook_t *y = x->right;
    x->right = y->left;
    if (y->left) y->left->parent = x;
    y->parent = x->parent;
    if (!x->parent)              t->root         = y;
    else if (x == x->parent->left) x->parent->left = y;
    else                         x->parent->right = y;
    y->left   = x;
    x->parent = y;
    avl_update_h(x);
    avl_update_h(y);
    return y;
}

static bintr_avl_hook_t *avl_rotate_right(bintr_avltree_t *t, bintr_avl_hook_t *y) {
    bintr_avl_hook_t *x = y->left;
    y->left = x->right;
    if (x->right) x->right->parent = y;
    x->parent = y->parent;
    if (!y->parent)              t->root         = x;
    else if (y == y->parent->left) y->parent->left = x;
    else                         y->parent->right = x;
    x->right  = y;
    y->parent = x;
    avl_update_h(y);
    avl_update_h(x);
    return x;
}

static void avl_rebalance_up(bintr_avltree_t *t, bintr_avl_hook_t *cur) {
    while (cur) {
        avl_update_h(cur);
        int32_t bf = avl_bf(cur);
        if (bf > 1) {
            if (avl_bf(cur->left) < 0) {
                (void)avl_rotate_left(t, cur->left);
            }
            cur = avl_rotate_right(t, cur);
        } else if (bf < -1) {
            if (avl_bf(cur->right) > 0) {
                (void)avl_rotate_right(t, cur->right);
            }
            cur = avl_rotate_left(t, cur);
        }
        cur = cur->parent;
    }
}

static void avl_swap_with_succ(bintr_avltree_t *t, bintr_avl_hook_t *z, bintr_avl_hook_t *y) {
    int32_t tmp_h = z->height;
    z->height     = y->height;
    y->height     = tmp_h;

    bintr_avl_hook_t *zp = z->parent;
    bintr_avl_hook_t *zl = z->left;
    bintr_avl_hook_t *zr = z->right;
    bintr_avl_hook_t *yp = y->parent;
    bintr_avl_hook_t *yr = y->right;

    y->parent = zp;
    if (!zp)                t->root   = y;
    else if (zp->left == z) zp->left  = y;
    else                    zp->right = y;

    y->left    = zl;
    zl->parent = y;

    if (y == zr) {
        y->right  = z;
        z->parent = y;
    } else {
        y->right   = zr;
        zr->parent = y;
        yp->left   = z;
        z->parent  = yp;
    }
    z->left  = NULL;
    z->right = yr;
    if (yr) yr->parent = z;
}

BINTR_API void bintr_avltree_init(
    bintr_avltree_t      *tree,
    bintr_avl_node_cmp_fn node_cmp,
    bintr_avl_key_cmp_fn  key_cmp,
    void                 *cmp_ctx)
{
    if (!tree) return;
    tree->root     = NULL;
    tree->count    = 0;
    tree->node_cmp = node_cmp;
    tree->key_cmp  = key_cmp;
    tree->cmp_ctx  = cmp_ctx;
}

BINTR_API void bintr_avltree_clear(bintr_avltree_t *tree) {
    if (!tree) return;
    bintr_avl_hook_t *cur = tree->root;
    while (cur) {
        if (cur->left) {
            cur = cur->left;
        } else if (cur->right) {
            cur = cur->right;
        } else {
            bintr_avl_hook_t *p = cur->parent;
            if (p) {
                if (p->left == cur) p->left = NULL;
                else                p->right = NULL;
            }
            cur->parent = NULL;
            cur->height = 1;
            cur         = p;
        }
    }
    tree->root  = NULL;
    tree->count = 0;
}

BINTR_API bool   bintr_avltree_empty(const bintr_avltree_t *tree) { return !tree || tree->count == 0; }
BINTR_API size_t bintr_avltree_size(const bintr_avltree_t *tree)  { return tree ? tree->count : 0; }

BINTR_API bool bintr_avltree_insert_unique(
    bintr_avltree_t   *tree,
    bintr_avl_hook_t  *node,
    bintr_avl_hook_t **out_existing)
{
    if (out_existing) *out_existing = NULL;
    if (!tree || !node || !tree->node_cmp) return false;

    bintr_avl_hook_t *parent = NULL;
    bintr_avl_hook_t *cur    = tree->root;
    int last_cmp = 0;

    while (cur) {
        parent   = cur;
        last_cmp = tree->node_cmp(node, cur, tree->cmp_ctx);
        if (last_cmp == 0) {
            if (out_existing) *out_existing = cur;
            return false;
        }
        cur = (last_cmp < 0) ? cur->left : cur->right;
    }

    node->parent = parent;
    node->left   = NULL;
    node->right  = NULL;
    node->height = 1;

    if (!parent)           tree->root    = node;
    else if (last_cmp < 0) parent->left  = node;
    else                   parent->right = node;

    tree->count++;
    avl_rebalance_up(tree, parent);
    return true;
}

BINTR_API void bintr_avltree_insert_equal(bintr_avltree_t *tree, bintr_avl_hook_t *node) {
    if (!tree || !node || !tree->node_cmp) return;

    bintr_avl_hook_t *parent = NULL;
    bintr_avl_hook_t *cur    = tree->root;
    bool go_left = false;

    while (cur) {
        parent  = cur;
        int c   = tree->node_cmp(node, cur, tree->cmp_ctx);
        go_left = (c < 0);
        cur     = go_left ? cur->left : cur->right;
    }

    node->parent = parent;
    node->left   = NULL;
    node->right  = NULL;
    node->height = 1;

    if (!parent)      tree->root    = node;
    else if (go_left) parent->left  = node;
    else              parent->right = node;

    tree->count++;
    avl_rebalance_up(tree, parent);
}

BINTR_API void bintr_avltree_erase(bintr_avltree_t *tree, bintr_avl_hook_t *z) {
    if (!tree || !z || tree->count == 0) return;

    if (z->left && z->right) {
        bintr_avl_hook_t *succ = z->right;
        while (succ->left) succ = succ->left;
        avl_swap_with_succ(tree, z, succ);
    }

    bintr_avl_hook_t *child    = z->left ? z->left : z->right;
    bintr_avl_hook_t *z_parent = z->parent;

    if (child) child->parent = z_parent;
    if (!z_parent)                tree->root      = child;
    else if (z == z_parent->left) z_parent->left  = child;
    else                          z_parent->right = child;

    z->parent = NULL;
    z->left   = NULL;
    z->right  = NULL;
    z->height = 1;
    tree->count--;

    if (z_parent) {
        avl_rebalance_up(tree, z_parent);
    }
}

BINTR_API bintr_avl_hook_t *bintr_avltree_lower_bound(const bintr_avltree_t *tree, const void *key) {
    if (!tree || !tree->key_cmp) return NULL;
    bintr_avl_hook_t *res = NULL;
    bintr_avl_hook_t *cur = tree->root;
    while (cur) {
        if (tree->key_cmp(key, cur, tree->cmp_ctx) <= 0) {
            res = cur;
            cur = cur->left;
        } else {
            cur = cur->right;
        }
    }
    return res;
}

BINTR_API bintr_avl_hook_t *bintr_avltree_upper_bound(const bintr_avltree_t *tree, const void *key) {
    if (!tree || !tree->key_cmp) return NULL;
    bintr_avl_hook_t *res = NULL;
    bintr_avl_hook_t *cur = tree->root;
    while (cur) {
        if (tree->key_cmp(key, cur, tree->cmp_ctx) < 0) {
            res = cur;
            cur = cur->left;
        } else {
            cur = cur->right;
        }
    }
    return res;
}

BINTR_API bintr_avl_hook_t *bintr_avltree_find(const bintr_avltree_t *tree, const void *key) {
    bintr_avl_hook_t *lb = bintr_avltree_lower_bound(tree, key);
    if (lb && tree->key_cmp(key, lb, tree->cmp_ctx) == 0) return lb;
    return NULL;
}

BINTR_API size_t bintr_avltree_erase_key(bintr_avltree_t *tree, const void *key) {
    if (!tree || !tree->key_cmp) return 0;
    size_t erased = 0;
    bintr_avl_hook_t *cur = bintr_avltree_lower_bound(tree, key);
    while (cur && tree->key_cmp(key, cur, tree->cmp_ctx) == 0) {
        bintr_avl_hook_t *next = bintr_avltree_next(cur);
        bintr_avltree_erase(tree, cur);
        erased++;
        cur = next;
    }
    return erased;
}

BINTR_API bintr_avl_hook_t *bintr_avltree_first(const bintr_avltree_t *tree) {
    if (!tree || !tree->root) return NULL;
    bintr_avl_hook_t *n = tree->root;
    while (n->left) n = n->left;
    return n;
}

BINTR_API bintr_avl_hook_t *bintr_avltree_last(const bintr_avltree_t *tree) {
    if (!tree || !tree->root) return NULL;
    bintr_avl_hook_t *n = tree->root;
    while (n->right) n = n->right;
    return n;
}

BINTR_API bintr_avl_hook_t *bintr_avltree_next(const bintr_avl_hook_t *node) {
    if (!node) return NULL;
    if (node->right) {
        bintr_avl_hook_t *n = node->right;
        while (n->left) n = n->left;
        return n;
    }
    const bintr_avl_hook_t *cur = node;
    bintr_avl_hook_t *p = cur->parent;
    while (p && cur == p->right) {
        cur = p;
        p   = p->parent;
    }
    return p;
}

BINTR_API bintr_avl_hook_t *bintr_avltree_prev(const bintr_avl_hook_t *node) {
    if (!node) return NULL;
    if (node->left) {
        bintr_avl_hook_t *n = node->left;
        while (n->right) n = n->right;
        return n;
    }
    const bintr_avl_hook_t *cur = node;
    bintr_avl_hook_t *p = cur->parent;
    while (p && cur == p->left) {
        cur = p;
        p   = p->parent;
    }
    return p;
}

static int32_t avl_verify_rec(const bintr_avltree_t *t, const bintr_avl_hook_t *n, const bintr_avl_hook_t *expected_p, size_t *visited) {
    if (!n) return 0;
    if (n->parent != expected_p) return -1;
    if (n->left && t->node_cmp(n->left, n, t->cmp_ctx) > 0) return -1;
    if (n->right && t->node_cmp(n, n->right, t->cmp_ctx) > 0) return -1;

    (*visited)++;
    int32_t hl = avl_verify_rec(t, n->left, n, visited);
    if (hl < 0) return -1;
    int32_t hr = avl_verify_rec(t, n->right, n, visited);
    if (hr < 0) return -1;
    int32_t bf = hl - hr;
    if (bf < -1 || bf > 1) return -1;
    int32_t real_h = 1 + (hl > hr ? hl : hr);
    if (n->height != real_h) return -1;
    return real_h;
}

BINTR_API bool bintr_avltree_verify(const bintr_avltree_t *tree) {
    if (!tree) return false;
    if (!tree->root) return tree->count == 0;
    size_t visited = 0;
    int32_t h = avl_verify_rec(tree, tree->root, NULL, &visited);
    return h > 0 && visited == tree->count;
}
