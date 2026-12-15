/*
 * bunord_node.c - 16-way open-addressing pointer-stable unordered_node_map & set
 *
 * Mirrors Boost.Unordered <boost/unordered/unordered_node_map.hpp> &
 * <boost/unordered/unordered_node_set.hpp> (`val_size == 0`).
 */

#include "bunord_internal.h"

static inline void *bu_node_val(const bunord_node_map_t *m, void *node) {
    return (m->val_size > 0) ? (void *)((unsigned char *)node + m->val_offset) : node;
}

BUNORD_API bool bunord_node_map_init(
    bunord_node_map_t *m,
    size_t             key_size,
    size_t             val_size,
    bunord_hash_fn     hash_fn,
    bunord_eq_fn       eq_fn,
    void              *cb_ctx,
    bunord_alloc_t    *alloc)
{
    if (!m || key_size == 0) return false;
    size_t val_off    = (val_size > 0) ? bu_align_up(key_size, BUNORD_PRIV_DEFAULT_ALIGN) : key_size;
    size_t node_bytes = (val_size > 0) ? bu_align_up(val_off + val_size, BUNORD_PRIV_DEFAULT_ALIGN) : key_size;

    m->ctrl        = NULL;
    m->nodes       = NULL;
    m->num_groups  = 0;
    m->size        = 0;
    m->growth_left = 0;
    m->key_size    = key_size;
    m->val_size    = val_size;
    m->val_offset  = val_off;
    m->node_bytes  = node_bytes;
    m->hash_fn     = hash_fn;
    m->eq_fn       = eq_fn;
    m->cb_ctx      = cb_ctx;
    m->alloc       = bu_resolve_alloc(alloc);
    return true;
}

BUNORD_API void bunord_node_map_clear(bunord_node_map_t *m) {
    if (!m) return;
    if (m->ctrl && m->num_groups > 0) {
        size_t cap = m->num_groups * BUNORD_PRIV_GROUP_WIDTH;
        for (size_t i = 0; i < cap; ++i) {
            if (bu_ctrl_is_occupied(m->ctrl[i]) && m->nodes[i]) {
                bu_free(m->alloc, m->nodes[i], m->node_bytes, BUNORD_PRIV_DEFAULT_ALIGN);
                m->nodes[i] = NULL;
            }
        }
        memset(m->ctrl, BUNORD_PRIV_CTRL_EMPTY, cap);
        m->growth_left = m->num_groups * 14u;
    } else {
        m->growth_left = 0;
    }
    m->size = 0;
}

BUNORD_API void bunord_node_map_destroy(bunord_node_map_t *m) {
    if (!m) return;
    bunord_node_map_clear(m);
    if (m->ctrl) {
        size_t cap = m->num_groups * BUNORD_PRIV_GROUP_WIDTH;
        bu_free(m->alloc, m->ctrl, cap, 16u);
        bu_free(m->alloc, m->nodes, cap * sizeof(void *), BUNORD_PRIV_DEFAULT_ALIGN);
    }
    m->ctrl        = NULL;
    m->nodes       = NULL;
    m->num_groups  = 0;
    m->growth_left = 0;
}

BUNORD_API size_t bunord_node_map_size(const bunord_node_map_t *m)     { return m ? m->size : 0; }
BUNORD_API bool   bunord_node_map_empty(const bunord_node_map_t *m)    { return !m || m->size == 0; }
BUNORD_API size_t bunord_node_map_capacity(const bunord_node_map_t *m) { return m ? (m->num_groups * BUNORD_PRIV_GROUP_WIDTH) : 0; }

static size_t bu_node_find_slot(const bunord_node_map_t *m, const void *key, uint64_t hash) {
    if (m->num_groups == 0) return SIZE_MAX;
    const size_t mask = m->num_groups - 1u;
    const uint8_t h2  = bu_h2_tag(hash);
    size_t g = (size_t)hash & mask;
    size_t step = 0;

    for (;;) {
        const uint8_t *grp = m->ctrl + g * BUNORD_PRIV_GROUP_WIDTH;
        uint32_t hit_mask = bu_group_match_h2(grp, h2);
        while (hit_mask != 0) {
            unsigned int bit = bu_ctz32(hit_mask);
            size_t idx = g * BUNORD_PRIV_GROUP_WIDTH + bit;
            if (bu_eval_eq(m->nodes[idx], key, m->key_size, m->eq_fn, m->cb_ctx)) {
                return idx;
            }
            hit_mask &= (hit_mask - 1u);
        }
        if (bu_group_match_empty(grp) != 0) {
            return SIZE_MAX;
        }
        step++;
        g = (g + step) & mask;
    }
}

static size_t bu_node_find_insert_slot(const uint8_t *ctrl, size_t num_groups, uint64_t hash) {
    const size_t mask = num_groups - 1u;
    size_t g = (size_t)hash & mask;
    size_t step = 0;
    for (;;) {
        const uint8_t *grp = ctrl + g * BUNORD_PRIV_GROUP_WIDTH;
        uint32_t avail = bu_group_match_empty_or_deleted(grp);
        if (avail != 0) {
            return g * BUNORD_PRIV_GROUP_WIDTH + bu_ctz32(avail);
        }
        step++;
        g = (g + step) & mask;
    }
}

static bool bu_node_rehash_groups(bunord_node_map_t *m, size_t new_groups) {
    size_t min_g = bu_groups_for_elements(m->size);
    if (new_groups < min_g) new_groups = min_g;
    size_t g = 1u;
    while (g < new_groups) g <<= 1u;
    new_groups = g;

    size_t new_cap = new_groups * BUNORD_PRIV_GROUP_WIDTH;
    uint8_t *new_ctrl = (uint8_t *)bu_alloc(m->alloc, new_cap, 16u);
    if (!new_ctrl) return false;
    void **new_nodes = (void **)bu_alloc(m->alloc, new_cap * sizeof(void *), BUNORD_PRIV_DEFAULT_ALIGN);
    if (!new_nodes) {
        bu_free(m->alloc, new_ctrl, new_cap, 16u);
        return false;
    }
    memset(new_ctrl, BUNORD_PRIV_CTRL_EMPTY, new_cap);
    memset(new_nodes, 0, new_cap * sizeof(void *));

    /* Transfer existing node pointers directly without moving/reallocating node memory! */
    size_t old_cap = m->num_groups * BUNORD_PRIV_GROUP_WIDTH;
    for (size_t i = 0; i < old_cap; ++i) {
        if (bu_ctrl_is_occupied(m->ctrl[i])) {
            void *node = m->nodes[i];
            uint64_t h = bu_eval_hash(node, m->key_size, m->hash_fn, m->cb_ctx);
            size_t dst = bu_node_find_insert_slot(new_ctrl, new_groups, h);
            new_ctrl[dst] = bu_h2_tag(h);
            new_nodes[dst] = node;
        }
    }

    if (m->ctrl) {
        bu_free(m->alloc, m->ctrl, old_cap, 16u);
        bu_free(m->alloc, m->nodes, old_cap * sizeof(void *), BUNORD_PRIV_DEFAULT_ALIGN);
    }
    m->ctrl        = new_ctrl;
    m->nodes       = new_nodes;
    m->num_groups  = new_groups;
    m->growth_left = (new_groups * 14u) - m->size;
    return true;
}

BUNORD_API bool bunord_node_map_reserve(bunord_node_map_t *m, size_t min_elements) {
    if (!m) return false;
    if (min_elements == 0 && m->num_groups == 0) return true;
    size_t need_g = bu_groups_for_elements(min_elements);
    if (need_g <= m->num_groups) return true;
    return bu_node_rehash_groups(m, need_g);
}

BUNORD_API bool bunord_node_map_rehash(bunord_node_map_t *m, size_t min_buckets) {
    if (!m) return false;
    size_t need_g = (min_buckets + BUNORD_PRIV_GROUP_WIDTH - 1u) / BUNORD_PRIV_GROUP_WIDTH;
    if (need_g == 0) need_g = 1u;
    return bu_node_rehash_groups(m, need_g);
}

static void *bu_node_insert_impl(
    bunord_node_map_t *m,
    const void        *key,
    const void        *val,
    bool               assign_if_exists,
    bool              *out_inserted)
{
    if (out_inserted) *out_inserted = false;
    if (!m || !key || (m->val_size > 0 && !val)) return NULL;

    uint64_t h = bu_eval_hash(key, m->key_size, m->hash_fn, m->cb_ctx);
    if (m->num_groups > 0) {
        size_t existing = bu_node_find_slot(m, key, h);
        if (existing != SIZE_MAX) {
            void *node = m->nodes[existing];
            if (assign_if_exists && m->val_size > 0) {
                memcpy((unsigned char *)node + m->val_offset, val, m->val_size);
            }
            return bu_node_val(m, node);
        }
    }

    if (m->growth_left == 0) {
        size_t next_g = (m->num_groups == 0)
                        ? 1u
                        : ((m->size < m->num_groups * 7u) ? m->num_groups : (m->num_groups * 2u));
        if (!bu_node_rehash_groups(m, next_g)) return NULL;
    }

    void *node = bu_alloc(m->alloc, m->node_bytes, BUNORD_PRIV_DEFAULT_ALIGN);
    if (!node) return NULL;
    memcpy(node, key, m->key_size);
    if (m->val_size > 0) {
        memcpy((unsigned char *)node + m->val_offset, val, m->val_size);
    }

    size_t idx = bu_node_find_insert_slot(m->ctrl, m->num_groups, h);
    if (m->ctrl[idx] == BUNORD_PRIV_CTRL_EMPTY) {
        m->growth_left--;
    }
    m->ctrl[idx]  = bu_h2_tag(h);
    m->nodes[idx] = node;
    m->size++;
    if (out_inserted) *out_inserted = true;
    return bu_node_val(m, node);
}

BUNORD_API void *bunord_node_map_insert(bunord_node_map_t *m, const void *key, const void *val, bool *out_inserted) {
    return bu_node_insert_impl(m, key, val, false, out_inserted);
}

BUNORD_API void *bunord_node_map_insert_or_assign(bunord_node_map_t *m, const void *key, const void *val, bool *out_inserted) {
    return bu_node_insert_impl(m, key, val, true, out_inserted);
}

BUNORD_API void *bunord_node_map_get(const bunord_node_map_t *m, const void *key) {
    if (!m || !key || m->size == 0) return NULL;
    uint64_t h = bu_eval_hash(key, m->key_size, m->hash_fn, m->cb_ctx);
    size_t idx = bu_node_find_slot(m, key, h);
    return (idx == SIZE_MAX) ? NULL : bu_node_val(m, m->nodes[idx]);
}

BUNORD_API const void *bunord_node_map_find_key(const bunord_node_map_t *m, const void *key) {
    if (!m || !key || m->size == 0) return NULL;
    uint64_t h = bu_eval_hash(key, m->key_size, m->hash_fn, m->cb_ctx);
    size_t idx = bu_node_find_slot(m, key, h);
    return (idx == SIZE_MAX) ? NULL : (const void *)m->nodes[idx];
}

BUNORD_API bool bunord_node_map_contains(const bunord_node_map_t *m, const void *key) {
    return bunord_node_map_find_key(m, key) != NULL;
}

BUNORD_API bool bunord_node_map_erase(bunord_node_map_t *m, const void *key) {
    if (!m || !key || m->size == 0) return false;
    uint64_t h = bu_eval_hash(key, m->key_size, m->hash_fn, m->cb_ctx);
    size_t idx = bu_node_find_slot(m, key, h);
    if (idx == SIZE_MAX) return false;

    bu_free(m->alloc, m->nodes[idx], m->node_bytes, BUNORD_PRIV_DEFAULT_ALIGN);
    m->nodes[idx] = NULL;

    size_t g = idx / BUNORD_PRIV_GROUP_WIDTH;
    if (bu_group_match_empty(m->ctrl + g * BUNORD_PRIV_GROUP_WIDTH) != 0) {
        m->ctrl[idx] = BUNORD_PRIV_CTRL_EMPTY;
        m->growth_left++;
    } else {
        m->ctrl[idx] = BUNORD_PRIV_CTRL_DELETED;
    }
    m->size--;
    return true;
}

BUNORD_API void bunord_node_iter_init(bunord_node_iter_t *it, const bunord_node_map_t *m) {
    if (!it) return;
    it->map   = m;
    it->index = 0;
    it->key   = NULL;
    it->val   = NULL;
}

BUNORD_API bool bunord_node_iter_next(bunord_node_iter_t *it) {
    if (!it || !it->map || !it->map->ctrl) return false;
    const bunord_node_map_t *m = it->map;
    size_t cap = m->num_groups * BUNORD_PRIV_GROUP_WIDTH;
    while (it->index < cap) {
        size_t i = it->index++;
        if (bu_ctrl_is_occupied(m->ctrl[i])) {
            void *node = m->nodes[i];
            it->key = node;
            it->val = bu_node_val(m, node);
            return true;
        }
    }
    it->key = NULL;
    it->val = NULL;
    return false;
}
