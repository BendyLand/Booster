/*
 * bgeom_rtree.c - Dynamic balanced spatial R-tree (quadratic split, CondenseTree remove, range & KNN)
 */

#include "bgeom_internal.h"

/* -------------------------------------------------------------------------
 * Node Allocation & Bounding-Box Helpers
 * ------------------------------------------------------------------------- */
static bgeom_rtree_node_t *bgeom_rtree_alloc_node(bgeom_alloc_t *a, bool is_leaf) {
    bgeom_rtree_node_t *n = (bgeom_rtree_node_t *)bgeom_alloc_mem(a, sizeof(bgeom_rtree_node_t));
    if (!n) return NULL;
    memset(n, 0, sizeof(*n));
    n->is_leaf = is_leaf;
    n->count   = 0;
    return n;
}

static void bgeom_rtree_free_subtree(bgeom_alloc_t *a, bgeom_rtree_node_t *n) {
    if (!n) return;
    if (!n->is_leaf) {
        for (uint32_t i = 0; i < n->count; ++i) {
            bgeom_rtree_free_subtree(a, n->u.children[i]);
        }
    }
    bgeom_free_mem(a, n, sizeof(bgeom_rtree_node_t));
}

static bgeom_box_t bgeom_rtree_node_mbr(const bgeom_rtree_node_t *n) {
    bgeom_box_t b = bgeom_box_empty();
    for (uint32_t i = 0; i < n->count; ++i) {
        b = bgeom_box_expand(b, n->mbr[i]);
    }
    return b;
}

static double bgeom_rtree_enlargement(bgeom_box_t cur, bgeom_box_t add) {
    bgeom_box_t merged = bgeom_box_expand(cur, add);
    return bgeom_box_area(merged) - bgeom_box_area(cur);
}

static bool bgeom_rtree_box_eq(bgeom_box_t a, bgeom_box_t b) {
    return fabs(a.min.x - b.min.x) <= BGEOM_EPSILON &&
           fabs(a.min.y - b.min.y) <= BGEOM_EPSILON &&
           fabs(a.max.x - b.max.x) <= BGEOM_EPSILON &&
           fabs(a.max.y - b.max.y) <= BGEOM_EPSILON;
}

/* -------------------------------------------------------------------------
 * Lifecycle & Size
 * ------------------------------------------------------------------------- */
BGEOM_API void bgeom_rtree_init(bgeom_rtree_t *tree, bgeom_alloc_t *alloc) {
    if (!tree) return;
    tree->root      = NULL;
    tree->num_items = 0;
    tree->height    = 0;
    tree->alloc     = bgeom_resolve_alloc(alloc);
}

BGEOM_API void bgeom_rtree_clear(bgeom_rtree_t *tree) {
    if (!tree) return;
    bgeom_alloc_t *a = bgeom_resolve_alloc(tree->alloc);
    bgeom_rtree_free_subtree(a, tree->root);
    tree->root      = NULL;
    tree->num_items = 0;
    tree->height    = 0;
}

BGEOM_API void bgeom_rtree_destroy(bgeom_rtree_t *tree) {
    bgeom_rtree_clear(tree);
}

BGEOM_API size_t bgeom_rtree_size(const bgeom_rtree_t *tree) {
    return tree ? tree->num_items : 0u;
}

/* -------------------------------------------------------------------------
 * Guttman Quadratic Split (splits 9 entries in `node` into `node` and `*out_sibling`)
 * ------------------------------------------------------------------------- */
static bgeom_err_t bgeom_rtree_quadratic_split(
    bgeom_alloc_t       *alloc,
    bgeom_rtree_node_t  *node,
    bgeom_rtree_node_t **out_sibling)
{
    uint32_t total = node->count; /* BGEOM_RTREE_MAX_ENTRIES + 1 (9) */
    bgeom_rtree_node_t *sib = bgeom_rtree_alloc_node(alloc, node->is_leaf);
    if (!sib) return BGEOM_ERR_OOM;

    /* Copy temporary 9 entries */
    bgeom_box_t saved_mbr[BGEOM_RTREE_MAX_ENTRIES + 1u];
    uint64_t saved_ids[BGEOM_RTREE_MAX_ENTRIES + 1u];
    bgeom_rtree_node_t *saved_ch[BGEOM_RTREE_MAX_ENTRIES + 1u];
    bool taken[BGEOM_RTREE_MAX_ENTRIES + 1u];

    for (uint32_t i = 0; i < total; ++i) {
        saved_mbr[i] = node->mbr[i];
        if (node->is_leaf) {
            saved_ids[i] = node->u.ids[i];
            saved_ch[i]  = NULL;
        } else {
            saved_ids[i] = 0;
            saved_ch[i]  = node->u.children[i];
        }
        taken[i] = false;
    }

    /* 1. PickSeeds: pair (s0, s1) maximizing dead space */
    uint32_t seed0 = 0;
    uint32_t seed1 = 1u;
    double worst_waste = -DBL_MAX;
    for (uint32_t i = 0; i < total; ++i) {
        double area_i = bgeom_box_area(saved_mbr[i]);
        for (uint32_t j = i + 1u; j < total; ++j) {
            bgeom_box_t comb = bgeom_box_expand(saved_mbr[i], saved_mbr[j]);
            double waste = bgeom_box_area(comb) - area_i - bgeom_box_area(saved_mbr[j]);
            if (waste > worst_waste) {
                worst_waste = waste;
                seed0 = i;
                seed1 = j;
            }
        }
    }

    node->count  = 1u;
    node->mbr[0] = saved_mbr[seed0];
    if (node->is_leaf) node->u.ids[0] = saved_ids[seed0];
    else               node->u.children[0] = saved_ch[seed0];
    taken[seed0] = true;
    bgeom_box_t box0 = saved_mbr[seed0];

    sib->count  = 1u;
    sib->mbr[0] = saved_mbr[seed1];
    if (sib->is_leaf) sib->u.ids[0] = saved_ids[seed1];
    else              sib->u.children[0] = saved_ch[seed1];
    taken[seed1] = true;
    bgeom_box_t box1 = saved_mbr[seed1];

    uint32_t remaining = total - 2u;

    /* 2. Distribute remaining entries */
    while (remaining > 0) {
        /* Enforce minimum fill guarantee */
        if (node->count + remaining == BGEOM_RTREE_MIN_ENTRIES) {
            for (uint32_t i = 0; i < total; ++i) {
                if (taken[i]) continue;
                uint32_t idx = node->count++;
                node->mbr[idx] = saved_mbr[i];
                if (node->is_leaf) node->u.ids[idx] = saved_ids[i];
                else               node->u.children[idx] = saved_ch[i];
                taken[i] = true;
            }
            break;
        }
        if (sib->count + remaining == BGEOM_RTREE_MIN_ENTRIES) {
            for (uint32_t i = 0; i < total; ++i) {
                if (taken[i]) continue;
                uint32_t idx = sib->count++;
                sib->mbr[idx] = saved_mbr[i];
                if (sib->is_leaf) sib->u.ids[idx] = saved_ids[i];
                else              sib->u.children[idx] = saved_ch[i];
                taken[i] = true;
            }
            break;
        }

        /* PickNext: entry maximizing |d0 - d1| */
        uint32_t best_i = UINT32_MAX;
        double max_diff = -1.0;
        double best_d0  = 0.0;
        double best_d1  = 0.0;

        for (uint32_t i = 0; i < total; ++i) {
            if (taken[i]) continue;
            double d0 = bgeom_rtree_enlargement(box0, saved_mbr[i]);
            double d1 = bgeom_rtree_enlargement(box1, saved_mbr[i]);
            double diff = fabs(d0 - d1);
            if (diff > max_diff) {
                max_diff = diff;
                best_i   = i;
                best_d0  = d0;
                best_d1  = d1;
            }
        }

        bool to_node;
        if (best_d0 < best_d1) {
            to_node = true;
        } else if (best_d1 < best_d0) {
            to_node = false;
        } else {
            double a0 = bgeom_box_area(box0);
            double a1 = bgeom_box_area(box1);
            if (a0 < a1)      to_node = true;
            else if (a1 < a0) to_node = false;
            else              to_node = (node->count <= sib->count);
        }

        if (to_node) {
            uint32_t idx = node->count++;
            node->mbr[idx] = saved_mbr[best_i];
            if (node->is_leaf) node->u.ids[idx] = saved_ids[best_i];
            else               node->u.children[idx] = saved_ch[best_i];
            box0 = bgeom_box_expand(box0, saved_mbr[best_i]);
        } else {
            uint32_t idx = sib->count++;
            sib->mbr[idx] = saved_mbr[best_i];
            if (sib->is_leaf) sib->u.ids[idx] = saved_ids[best_i];
            else              sib->u.children[idx] = saved_ch[best_i];
            box1 = bgeom_box_expand(box1, saved_mbr[best_i]);
        }
        taken[best_i] = true;
        remaining--;
    }

    *out_sibling = sib;
    return BGEOM_OK;
}

/* -------------------------------------------------------------------------
 * Level-Aware Insertion (`target_level == 0` for leaves, `> 0` for subtree reinsert)
 * ------------------------------------------------------------------------- */
static uint32_t bgeom_rtree_choose_child(const bgeom_rtree_node_t *node, bgeom_box_t bbox) {
    uint32_t best = 0;
    double best_enl  = DBL_MAX;
    double best_area = DBL_MAX;

    for (uint32_t i = 0; i < node->count; ++i) {
        double enl  = bgeom_rtree_enlargement(node->mbr[i], bbox);
        double area = bgeom_box_area(node->mbr[i]);
        if (enl < best_enl || (enl == best_enl && area < best_area)) {
            best_enl  = enl;
            best_area = area;
            best      = i;
        }
    }
    return best;
}

static bgeom_err_t bgeom_rtree_insert_rec(
    bgeom_alloc_t       *alloc,
    bgeom_rtree_node_t  *node,
    uint32_t             cur_level,
    uint32_t             target_level,
    bgeom_box_t          bbox,
    uint64_t             item_id,
    bgeom_rtree_node_t  *item_child,
    bgeom_rtree_node_t **out_split)
{
    *out_split = NULL;

    if (cur_level == target_level) {
        uint32_t idx = node->count++;
        node->mbr[idx] = bbox;
        if (node->is_leaf) {
            node->u.ids[idx] = item_id;
        } else {
            node->u.children[idx] = item_child;
        }
        if (node->count > BGEOM_RTREE_MAX_ENTRIES) {
            return bgeom_rtree_quadratic_split(alloc, node, out_split);
        }
        return BGEOM_OK;
    }

    uint32_t chosen = bgeom_rtree_choose_child(node, bbox);
    bgeom_rtree_node_t *child_split = NULL;
    bgeom_err_t err = bgeom_rtree_insert_rec(
        alloc,
        node->u.children[chosen],
        cur_level - 1u,
        target_level,
        bbox,
        item_id,
        item_child,
        &child_split);
    if (err != BGEOM_OK) return err;

    node->mbr[chosen] = bgeom_rtree_node_mbr(node->u.children[chosen]);

    if (child_split) {
        uint32_t idx = node->count++;
        node->mbr[idx]        = bgeom_rtree_node_mbr(child_split);
        node->u.children[idx] = child_split;
        if (node->count > BGEOM_RTREE_MAX_ENTRIES) {
            return bgeom_rtree_quadratic_split(alloc, node, out_split);
        }
    }
    return BGEOM_OK;
}

static bgeom_err_t bgeom_rtree_insert_at_level(
    bgeom_rtree_t      *tree,
    uint32_t            target_level,
    bgeom_box_t         bbox,
    uint64_t            item_id,
    bgeom_rtree_node_t *item_child)
{
    bgeom_alloc_t *a = bgeom_resolve_alloc(tree->alloc);

    if (!tree->root) {
        bgeom_rtree_node_t *root = bgeom_rtree_alloc_node(a, true);
        if (!root) return BGEOM_ERR_OOM;
        root->count    = 1u;
        root->mbr[0]   = bbox;
        root->u.ids[0] = item_id;
        tree->root     = root;
        tree->height   = 1u;
        return BGEOM_OK;
    }

    bgeom_rtree_node_t *root_split = NULL;
    bgeom_err_t err = bgeom_rtree_insert_rec(
        a,
        tree->root,
        tree->height - 1u,
        target_level,
        bbox,
        item_id,
        item_child,
        &root_split);
    if (err != BGEOM_OK) return err;

    if (root_split) {
        bgeom_rtree_node_t *new_root = bgeom_rtree_alloc_node(a, false);
        if (!new_root) {
            bgeom_rtree_free_subtree(a, root_split);
            return BGEOM_ERR_OOM;
        }
        new_root->count         = 2u;
        new_root->mbr[0]        = bgeom_rtree_node_mbr(tree->root);
        new_root->u.children[0] = tree->root;
        new_root->mbr[1]        = bgeom_rtree_node_mbr(root_split);
        new_root->u.children[1] = root_split;
        tree->root = new_root;
        tree->height++;
    }
    return BGEOM_OK;
}

BGEOM_API bgeom_err_t bgeom_rtree_insert(bgeom_rtree_t *tree, bgeom_box_t bbox, uint64_t id) {
    if (!tree || !bgeom_box_is_valid(bbox)) return BGEOM_ERR_INVALID_ARG;
    bgeom_err_t err = bgeom_rtree_insert_at_level(tree, 0u, bbox, id, NULL);
    if (err == BGEOM_OK) {
        tree->num_items++;
    }
    return err;
}

/* -------------------------------------------------------------------------
 * Removal (`FindLeaf` + `CondenseTree` with level-preserving reinsertion)
 * ------------------------------------------------------------------------- */
typedef struct {
    bgeom_rtree_node_t *node;
    uint32_t            level;
} bgeom_orphan_t;

typedef struct {
    bgeom_orphan_t *items;
    size_t          count;
    size_t          cap;
    bgeom_alloc_t  *alloc;
} bgeom_orphan_list_t;

static bool bgeom_orphan_push(bgeom_orphan_list_t *list, bgeom_rtree_node_t *node, uint32_t level) {
    if (list->count == list->cap) {
        size_t ncap = list->cap ? list->cap * 2u : 16u;
        bgeom_orphan_t *nitems = (bgeom_orphan_t *)bgeom_alloc_mem(
            list->alloc, ncap * sizeof(bgeom_orphan_t));
        if (!nitems) return false;
        if (list->items) {
            if (list->count > 0) memcpy(nitems, list->items, list->count * sizeof(bgeom_orphan_t));
            bgeom_free_mem(list->alloc, list->items, list->cap * sizeof(bgeom_orphan_t));
        }
        list->items = nitems;
        list->cap   = ncap;
    }
    list->items[list->count].node  = node;
    list->items[list->count].level = level;
    list->count++;
    return true;
}

static void bgeom_node_erase_at(bgeom_rtree_node_t *node, uint32_t idx) {
    uint32_t last = node->count - 1u;
    if (idx != last) {
        node->mbr[idx] = node->mbr[last];
        if (node->is_leaf) node->u.ids[idx] = node->u.ids[last];
        else               node->u.children[idx] = node->u.children[last];
    }
    node->count--;
}

static bool bgeom_rtree_remove_rec(
    bgeom_rtree_node_t  *node,
    uint32_t             cur_level,
    bgeom_box_t          bbox,
    uint64_t             id,
    bgeom_orphan_list_t *orphans)
{
    if (node->is_leaf) {
        for (uint32_t i = 0; i < node->count; ++i) {
            if (node->u.ids[i] == id && bgeom_rtree_box_eq(node->mbr[i], bbox)) {
                bgeom_node_erase_at(node, i);
                return true;
            }
        }
        return false;
    }

    for (uint32_t i = 0; i < node->count; ++i) {
        if (!bgeom_box_intersects(node->mbr[i], bbox)) continue;
        bgeom_rtree_node_t *child = node->u.children[i];
        if (bgeom_rtree_remove_rec(child, cur_level - 1u, bbox, id, orphans)) {
            if (child->count < BGEOM_RTREE_MIN_ENTRIES) {
                bgeom_node_erase_at(node, i);
                (void)bgeom_orphan_push(orphans, child, cur_level - 1u);
            } else {
                node->mbr[i] = bgeom_rtree_node_mbr(child);
            }
            return true;
        }
    }
    return false;
}

BGEOM_API bool bgeom_rtree_remove(bgeom_rtree_t *tree, bgeom_box_t bbox, uint64_t id) {
    if (!tree || !tree->root || !bgeom_box_is_valid(bbox)) return false;
    bgeom_alloc_t *a = bgeom_resolve_alloc(tree->alloc);

    bgeom_orphan_list_t orphans = { NULL, 0, 0, a };
    bool found = bgeom_rtree_remove_rec(tree->root, tree->height - 1u, bbox, id, &orphans);
    if (!found) {
        if (orphans.items) {
            bgeom_free_mem(a, orphans.items, orphans.cap * sizeof(bgeom_orphan_t));
        }
        return false;
    }

    /* Reinsert orphaned entries from highest level down to leaf level 0 */
    for (size_t idx = orphans.count; idx > 0; --idx) {
        bgeom_rtree_node_t *onode = orphans.items[idx - 1u].node;
        uint32_t olevel           = orphans.items[idx - 1u].level;
        for (uint32_t k = 0; k < onode->count; ++k) {
            if (onode->is_leaf) {
                (void)bgeom_rtree_insert_at_level(
                    tree, 0u, onode->mbr[k], onode->u.ids[k], NULL);
            } else {
                (void)bgeom_rtree_insert_at_level(
                    tree, olevel, onode->mbr[k], 0u, onode->u.children[k]);
            }
        }
        bgeom_free_mem(a, onode, sizeof(bgeom_rtree_node_t));
    }

    if (orphans.items) {
        bgeom_free_mem(a, orphans.items, orphans.cap * sizeof(bgeom_orphan_t));
    }

    /* Collapse single-child internal root nodes */
    while (tree->root && !tree->root->is_leaf && tree->root->count == 1u) {
        bgeom_rtree_node_t *old_root = tree->root;
        tree->root = old_root->u.children[0];
        tree->height--;
        bgeom_free_mem(a, old_root, sizeof(bgeom_rtree_node_t));
    }

    if (tree->root && tree->root->count == 0) {
        bgeom_free_mem(a, tree->root, sizeof(bgeom_rtree_node_t));
        tree->root   = NULL;
        tree->height = 0;
    }

    tree->num_items--;
    return true;
}

/* -------------------------------------------------------------------------
 * Range Query (`bgeom_rtree_query_intersects`)
 * ------------------------------------------------------------------------- */
static void bgeom_rtree_range_rec(
    const bgeom_rtree_node_t *node,
    bgeom_box_t               qbox,
    uint64_t                 *out_ids,
    size_t                    cap,
    size_t                   *io_count)
{
    if (!node) return;
    if (out_ids && *io_count >= cap) return;

    if (node->is_leaf) {
        for (uint32_t i = 0; i < node->count; ++i) {
            if (bgeom_box_intersects(node->mbr[i], qbox)) {
                if (out_ids) {
                    if (*io_count < cap) {
                        out_ids[(*io_count)++] = node->u.ids[i];
                    }
                    if (*io_count >= cap) return;
                } else {
                    (*io_count)++;
                }
            }
        }
        return;
    }

    for (uint32_t i = 0; i < node->count; ++i) {
        if (bgeom_box_intersects(node->mbr[i], qbox)) {
            bgeom_rtree_range_rec(node->u.children[i], qbox, out_ids, cap, io_count);
            if (out_ids && *io_count >= cap) return;
        }
    }
}

BGEOM_API size_t bgeom_rtree_query_intersects(
    const bgeom_rtree_t *tree,
    bgeom_box_t          query_box,
    uint64_t            *out_ids,
    size_t               cap)
{
    if (!tree || !tree->root || !bgeom_box_is_valid(query_box)) return 0u;
    if (out_ids && cap == 0) return 0u;
    size_t count = 0;
    bgeom_rtree_range_rec(tree->root, query_box, out_ids, cap, &count);
    return count;
}

/* -------------------------------------------------------------------------
 * Branch-and-Bound Min-MINDIST Priority Queue KNN (`bgeom_rtree_query_nearest`)
 * ------------------------------------------------------------------------- */
typedef struct {
    double                    dist_sq;
    uint64_t                  id;
    const bgeom_rtree_node_t *node; /* NULL => data item; non-NULL => tree node */
} bgeom_knn_entry_t;

typedef struct {
    bgeom_knn_entry_t *data;
    size_t             size;
    size_t             cap;
    bgeom_alloc_t     *alloc;
} bgeom_knn_heap_t;

static bool bgeom_knn_less(bgeom_knn_entry_t a, bgeom_knn_entry_t b) {
    if (a.dist_sq != b.dist_sq) {
        return a.dist_sq < b.dist_sq;
    }
    /* Expand nodes before emitting data items at identical MINDIST */
    bool a_is_node = (a.node != NULL);
    bool b_is_node = (b.node != NULL);
    if (a_is_node != b_is_node) {
        return a_is_node;
    }
    if (!a_is_node) {
        return a.id < b.id;
    }
    return (uintptr_t)a.node < (uintptr_t)b.node;
}

static bool bgeom_knn_push(bgeom_knn_heap_t *h, bgeom_knn_entry_t item) {
    if (h->size == h->cap) {
        size_t ncap = h->cap ? h->cap * 2u : 64u;
        bgeom_knn_entry_t *ndata = (bgeom_knn_entry_t *)bgeom_alloc_mem(
            h->alloc, ncap * sizeof(bgeom_knn_entry_t));
        if (!ndata) return false;
        if (h->data) {
            if (h->size > 0) memcpy(ndata, h->data, h->size * sizeof(bgeom_knn_entry_t));
            bgeom_free_mem(h->alloc, h->data, h->cap * sizeof(bgeom_knn_entry_t));
        }
        h->data = ndata;
        h->cap  = ncap;
    }
    size_t idx = h->size++;
    h->data[idx] = item;
    while (idx > 0) {
        size_t parent = (idx - 1u) / 2u;
        if (!bgeom_knn_less(h->data[idx], h->data[parent])) break;
        bgeom_knn_entry_t tmp = h->data[idx];
        h->data[idx]    = h->data[parent];
        h->data[parent] = tmp;
        idx = parent;
    }
    return true;
}

static bgeom_knn_entry_t bgeom_knn_pop(bgeom_knn_heap_t *h) {
    bgeom_knn_entry_t top = h->data[0];
    h->size--;
    if (h->size > 0) {
        h->data[0] = h->data[h->size];
        size_t idx = 0;
        for (;;) {
            size_t l = idx * 2u + 1u;
            size_t r = idx * 2u + 2u;
            size_t best = idx;
            if (l < h->size && bgeom_knn_less(h->data[l], h->data[best])) best = l;
            if (r < h->size && bgeom_knn_less(h->data[r], h->data[best])) best = r;
            if (best == idx) break;
            bgeom_knn_entry_t tmp = h->data[idx];
            h->data[idx]  = h->data[best];
            h->data[best] = tmp;
            idx = best;
        }
    }
    return top;
}

BGEOM_API size_t bgeom_rtree_query_nearest(
    const bgeom_rtree_t *tree,
    bgeom_point_t        point,
    size_t               k,
    uint64_t            *out_ids)
{
    if (!tree || !tree->root || k == 0 || !out_ids) return 0u;
    bgeom_alloc_t *a = bgeom_resolve_alloc(tree->alloc);

    bgeom_knn_heap_t heap = { NULL, 0, 0, a };
    bgeom_knn_entry_t root_ent;
    root_ent.dist_sq = 0.0;
    root_ent.id      = 0;
    root_ent.node    = tree->root;
    if (!bgeom_knn_push(&heap, root_ent)) {
        return 0u;
    }

    size_t found = 0;
    while (heap.size > 0 && found < k) {
        bgeom_knn_entry_t cur = bgeom_knn_pop(&heap);
        if (!cur.node) {
            out_ids[found++] = cur.id;
            continue;
        }

        const bgeom_rtree_node_t *n = cur.node;
        if (n->is_leaf) {
            for (uint32_t i = 0; i < n->count; ++i) {
                bgeom_knn_entry_t item;
                item.dist_sq = bgeom_distance_sq_point_box(point, n->mbr[i]);
                item.id      = n->u.ids[i];
                item.node    = NULL;
                if (!bgeom_knn_push(&heap, item)) goto cleanup;
            }
        } else {
            for (uint32_t i = 0; i < n->count; ++i) {
                bgeom_knn_entry_t child_ent;
                child_ent.dist_sq = bgeom_distance_sq_point_box(point, n->mbr[i]);
                child_ent.id      = 0;
                child_ent.node    = n->u.children[i];
                if (!bgeom_knn_push(&heap, child_ent)) goto cleanup;
            }
        }
    }

cleanup:
    if (heap.data) {
        bgeom_free_mem(a, heap.data, heap.cap * sizeof(bgeom_knn_entry_t));
    }
    return found;
}
