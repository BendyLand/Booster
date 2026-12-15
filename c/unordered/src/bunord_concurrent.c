/*
 * bunord_concurrent.c - Sharded rwlock concurrent_flat_map & concurrent_flat_set
 *
 * Mirrors Boost.Unordered <boost/unordered/concurrent_flat_map.hpp> &
 * <boost/unordered/concurrent_flat_set.hpp>:
 *   - Power-of-two cache-line-aligned shards, each guarded by pthread_rwlock_t
 *     and backed by a 16-way Swiss/FOA `bunord_flat_map_t`.
 *   - Uses different hash bit-range (bits 32..55) for shard routing so keys
 *     within a shard retain uncorrelated low bits (h1) and top 7 bits (h2)!
 */

#include "bunord_internal.h"

/*
 * Reader-writer lock wrapper: uses native POSIX `pthread_rwlock_t` whenever
 * exposed by `<pthread.h>`, and falls back to a writer-fair `pthread_mutex_t`
 * + `pthread_cond_t` RWLock if a single-header TU included ISO C11 headers
 * before `bunord.h` without `_XOPEN_SOURCE`.
 */
#ifdef PTHREAD_RWLOCK_INITIALIZER
typedef pthread_rwlock_t bu_rwlock_t;
static inline int  bu_rwlock_init(bu_rwlock_t *l)    { return pthread_rwlock_init(l, NULL); }
static inline void bu_rwlock_destroy(bu_rwlock_t *l) { pthread_rwlock_destroy(l); }
static inline void bu_rwlock_rdlock(bu_rwlock_t *l)  { pthread_rwlock_rdlock(l); }
static inline void bu_rwlock_wrlock(bu_rwlock_t *l)  { pthread_rwlock_wrlock(l); }
static inline void bu_rwlock_unlock(bu_rwlock_t *l)  { pthread_rwlock_unlock(l); }
#else
typedef struct {
    pthread_mutex_t mtx;
    pthread_cond_t  cv;
    size_t          readers;
    size_t          writers_waiting;
    bool            writer_active;
} bu_rwlock_t;

static inline int bu_rwlock_init(bu_rwlock_t *l) {
    if (pthread_mutex_init(&l->mtx, NULL) != 0) return -1;
    if (pthread_cond_init(&l->cv, NULL) != 0) {
        pthread_mutex_destroy(&l->mtx);
        return -1;
    }
    l->readers = 0;
    l->writers_waiting = 0;
    l->writer_active = false;
    return 0;
}
static inline void bu_rwlock_destroy(bu_rwlock_t *l) {
    pthread_cond_destroy(&l->cv);
    pthread_mutex_destroy(&l->mtx);
}
static inline void bu_rwlock_rdlock(bu_rwlock_t *l) {
    pthread_mutex_lock(&l->mtx);
    while (l->writer_active || l->writers_waiting > 0) {
        pthread_cond_wait(&l->cv, &l->mtx);
    }
    l->readers++;
    pthread_mutex_unlock(&l->mtx);
}
static inline void bu_rwlock_wrlock(bu_rwlock_t *l) {
    pthread_mutex_lock(&l->mtx);
    l->writers_waiting++;
    while (l->writer_active || l->readers > 0) {
        pthread_cond_wait(&l->cv, &l->mtx);
    }
    l->writers_waiting--;
    l->writer_active = true;
    pthread_mutex_unlock(&l->mtx);
}
static inline void bu_rwlock_unlock(bu_rwlock_t *l) {
    pthread_mutex_lock(&l->mtx);
    if (l->writer_active) {
        l->writer_active = false;
    } else {
        l->readers--;
    }
    pthread_cond_broadcast(&l->cv);
    pthread_mutex_unlock(&l->mtx);
}
#endif

/* Pad each shard to 64-byte alignment to avoid false sharing across CPU cores */
struct bunord_cflat_shard {
    bu_rwlock_t       rwlock;
    bunord_flat_map_t table;
};

static inline size_t bu_select_shard(const bunord_cflat_map_t *cm, const void *key) {
    uint64_t h = bu_eval_hash(key, cm->key_size, cm->hash_fn, cm->cb_ctx);
    return (size_t)((h >> 32u) & (uint64_t)cm->shard_mask);
}

BUNORD_API bool bunord_cflat_map_init(
    bunord_cflat_map_t *cm,
    size_t              key_size,
    size_t              val_size,
    size_t              num_shards,
    bunord_hash_fn      hash_fn,
    bunord_eq_fn        eq_fn,
    void               *cb_ctx,
    bunord_alloc_t     *alloc)
{
    if (!cm || key_size == 0) return false;
    if (num_shards == 0) num_shards = BUNORD_DEFAULT_SHARDS;
    size_t p2 = 1u;
    while (p2 < num_shards) p2 <<= 1u;
    num_shards = p2;

    bunord_alloc_t *resolved = bu_resolve_alloc(alloc);
    bunord_cflat_shard_t *shards = (bunord_cflat_shard_t *)bu_alloc(
        resolved, num_shards * sizeof(bunord_cflat_shard_t), 64u);
    if (!shards) return false;

    for (size_t i = 0; i < num_shards; ++i) {
        if (bu_rwlock_init(&shards[i].rwlock) != 0) {
            for (size_t k = 0; k < i; ++k) {
                bunord_flat_map_destroy(&shards[k].table);
                bu_rwlock_destroy(&shards[k].rwlock);
            }
            bu_free(resolved, shards, num_shards * sizeof(bunord_cflat_shard_t), 64u);
            return false;
        }
        (void)bunord_flat_map_init(&shards[i].table, key_size, val_size, hash_fn, eq_fn, cb_ctx, resolved);
    }

    cm->shards     = shards;
    cm->num_shards = num_shards;
    cm->shard_mask = num_shards - 1u;
    cm->key_size   = key_size;
    cm->val_size   = val_size;
    cm->hash_fn    = hash_fn;
    cm->eq_fn      = eq_fn;
    cm->cb_ctx     = cb_ctx;
    cm->alloc      = resolved;
    return true;
}

BUNORD_API void bunord_cflat_map_destroy(bunord_cflat_map_t *cm) {
    if (!cm || !cm->shards) return;
    for (size_t i = 0; i < cm->num_shards; ++i) {
        bunord_flat_map_destroy(&cm->shards[i].table);
        bu_rwlock_destroy(&cm->shards[i].rwlock);
    }
    bu_free(cm->alloc, cm->shards, cm->num_shards * sizeof(bunord_cflat_shard_t), 64u);
    cm->shards = NULL;
    cm->num_shards = 0;
    cm->shard_mask = 0;
}

BUNORD_API void bunord_cflat_map_clear(bunord_cflat_map_t *cm) {
    if (!cm || !cm->shards) return;
    for (size_t i = 0; i < cm->num_shards; ++i) {
        bu_rwlock_wrlock(&cm->shards[i].rwlock);
        bunord_flat_map_clear(&cm->shards[i].table);
        bu_rwlock_unlock(&cm->shards[i].rwlock);
    }
}

BUNORD_API size_t bunord_cflat_map_size(const bunord_cflat_map_t *cm) {
    if (!cm || !cm->shards) return 0;
    size_t total = 0;
    for (size_t i = 0; i < cm->num_shards; ++i) {
        bu_rwlock_rdlock(&cm->shards[i].rwlock);
        total += cm->shards[i].table.size;
        bu_rwlock_unlock(&cm->shards[i].rwlock);
    }
    return total;
}

BUNORD_API bool bunord_cflat_map_empty(const bunord_cflat_map_t *cm) {
    return bunord_cflat_map_size(cm) == 0;
}

BUNORD_API bool bunord_cflat_map_reserve(bunord_cflat_map_t *cm, size_t total_min_elements) {
    if (!cm || !cm->shards) return false;
    size_t per_shard = (total_min_elements + cm->num_shards - 1u) / cm->num_shards;
    bool ok = true;
    for (size_t i = 0; i < cm->num_shards; ++i) {
        bu_rwlock_wrlock(&cm->shards[i].rwlock);
        if (!bunord_flat_map_reserve(&cm->shards[i].table, per_shard)) ok = false;
        bu_rwlock_unlock(&cm->shards[i].rwlock);
        if (!ok) break;
    }
    return ok;
}

/* -------------------------------------------------------------------------
 * Concurrent Shared-Lock Read & Visitation Operations
 * ------------------------------------------------------------------------- */
BUNORD_API bool bunord_cflat_map_contains(const bunord_cflat_map_t *cm, const void *key) {
    if (!cm || !cm->shards || !key) return false;
    bunord_cflat_shard_t *sh = &cm->shards[bu_select_shard(cm, key)];
    bu_rwlock_rdlock(&sh->rwlock);
    bool found = bunord_flat_map_contains(&sh->table, key);
    bu_rwlock_unlock(&sh->rwlock);
    return found;
}

BUNORD_API bool bunord_cflat_map_get_copy(const bunord_cflat_map_t *cm, const void *key, void *out_val) {
    if (!cm || !cm->shards || !key) return false;
    bunord_cflat_shard_t *sh = &cm->shards[bu_select_shard(cm, key)];
    bu_rwlock_rdlock(&sh->rwlock);
    const void *v = bunord_flat_map_get(&sh->table, key);
    bool found = (v != NULL);
    if (found && out_val && cm->val_size > 0) {
        memcpy(out_val, v, cm->val_size);
    }
    bu_rwlock_unlock(&sh->rwlock);
    return found;
}

BUNORD_API size_t bunord_cflat_map_visit(
    const bunord_cflat_map_t *cm,
    const void               *key,
    bunord_visit_const_fn     fn,
    void                     *user_ctx)
{
    if (!cm || !cm->shards || !key) return 0;
    bunord_cflat_shard_t *sh = &cm->shards[bu_select_shard(cm, key)];
    bu_rwlock_rdlock(&sh->rwlock);
    const void *kptr = bunord_flat_map_find_key(&sh->table, key);
    size_t visited = 0;
    if (kptr) {
        const void *vptr = (cm->val_size > 0)
                           ? (const void *)((const unsigned char *)kptr + sh->table.val_offset)
                           : kptr;
        if (fn) fn(kptr, vptr, user_ctx);
        visited = 1u;
    }
    bu_rwlock_unlock(&sh->rwlock);
    return visited;
}

BUNORD_API size_t bunord_cflat_map_visit_all(
    const bunord_cflat_map_t *cm,
    bunord_visit_const_fn     fn,
    void                     *user_ctx)
{
    if (!cm || !cm->shards) return 0;
    size_t visited = 0;
    for (size_t i = 0; i < cm->num_shards; ++i) {
        bunord_cflat_shard_t *sh = &cm->shards[i];
        bu_rwlock_rdlock(&sh->rwlock);
        bunord_flat_iter_t it;
        bunord_flat_iter_init(&it, &sh->table);
        while (bunord_flat_iter_next(&it)) {
            if (fn) fn(it.key, it.val, user_ctx);
            visited++;
        }
        bu_rwlock_unlock(&sh->rwlock);
    }
    return visited;
}

/* -------------------------------------------------------------------------
 * Concurrent Exclusive-Lock Mutation Operations
 * ------------------------------------------------------------------------- */
BUNORD_API size_t bunord_cflat_map_visit_mut(
    bunord_cflat_map_t *cm,
    const void         *key,
    bunord_visit_mut_fn fn,
    void               *user_ctx)
{
    if (!cm || !cm->shards || !key) return 0;
    bunord_cflat_shard_t *sh = &cm->shards[bu_select_shard(cm, key)];
    bu_rwlock_wrlock(&sh->rwlock);
    const void *kptr = bunord_flat_map_find_key(&sh->table, key);
    size_t visited = 0;
    if (kptr) {
        void *vptr = (cm->val_size > 0)
                     ? (void *)((unsigned char *)(uintptr_t)kptr + sh->table.val_offset)
                     : (void *)(uintptr_t)kptr;
        if (fn) fn(kptr, vptr, user_ctx);
        visited = 1u;
    }
    bu_rwlock_unlock(&sh->rwlock);
    return visited;
}

BUNORD_API size_t bunord_cflat_map_visit_all_mut(
    bunord_cflat_map_t *cm,
    bunord_visit_mut_fn fn,
    void               *user_ctx)
{
    if (!cm || !cm->shards) return 0;
    size_t visited = 0;
    for (size_t i = 0; i < cm->num_shards; ++i) {
        bunord_cflat_shard_t *sh = &cm->shards[i];
        bu_rwlock_wrlock(&sh->rwlock);
        bunord_flat_iter_t it;
        bunord_flat_iter_init(&it, &sh->table);
        while (bunord_flat_iter_next(&it)) {
            if (fn) fn(it.key, it.val, user_ctx);
            visited++;
        }
        bu_rwlock_unlock(&sh->rwlock);
    }
    return visited;
}

BUNORD_API bool bunord_cflat_map_insert(
    bunord_cflat_map_t *cm,
    const void         *key,
    const void         *val,
    bool               *out_inserted)
{
    if (out_inserted) *out_inserted = false;
    if (!cm || !cm->shards || !key) return false;
    bunord_cflat_shard_t *sh = &cm->shards[bu_select_shard(cm, key)];
    bu_rwlock_wrlock(&sh->rwlock);
    bool ok = bunord_flat_map_insert(&sh->table, key, val, out_inserted);
    bu_rwlock_unlock(&sh->rwlock);
    return ok;
}

BUNORD_API bool bunord_cflat_map_insert_or_assign(
    bunord_cflat_map_t *cm,
    const void         *key,
    const void         *val,
    bool               *out_inserted)
{
    if (out_inserted) *out_inserted = false;
    if (!cm || !cm->shards || !key) return false;
    bunord_cflat_shard_t *sh = &cm->shards[bu_select_shard(cm, key)];
    bu_rwlock_wrlock(&sh->rwlock);
    bool ok = bunord_flat_map_insert_or_assign(&sh->table, key, val, out_inserted);
    bu_rwlock_unlock(&sh->rwlock);
    return ok;
}

BUNORD_API bool bunord_cflat_map_insert_or_visit(
    bunord_cflat_map_t *cm,
    const void         *key,
    const void         *val,
    bunord_visit_mut_fn fn,
    void               *user_ctx,
    bool               *out_inserted)
{
    if (out_inserted) *out_inserted = false;
    if (!cm || !cm->shards || !key) return false;
    bunord_cflat_shard_t *sh = &cm->shards[bu_select_shard(cm, key)];
    bu_rwlock_wrlock(&sh->rwlock);

    bool ins = false;
    bool ok = bunord_flat_map_insert(&sh->table, key, val, &ins);
    if (ok && !ins && fn) {
        const void *kptr = bunord_flat_map_find_key(&sh->table, key);
        if (kptr) {
            void *vptr = (cm->val_size > 0)
                         ? (void *)((unsigned char *)(uintptr_t)kptr + sh->table.val_offset)
                         : (void *)(uintptr_t)kptr;
            fn(kptr, vptr, user_ctx);
        }
    }
    if (out_inserted) *out_inserted = ins;
    bu_rwlock_unlock(&sh->rwlock);
    return ok;
}

BUNORD_API bool bunord_cflat_map_erase(bunord_cflat_map_t *cm, const void *key) {
    if (!cm || !cm->shards || !key) return false;
    bunord_cflat_shard_t *sh = &cm->shards[bu_select_shard(cm, key)];
    bu_rwlock_wrlock(&sh->rwlock);
    bool erased = bunord_flat_map_erase(&sh->table, key);
    bu_rwlock_unlock(&sh->rwlock);
    return erased;
}

BUNORD_API bool bunord_cflat_map_erase_if_key(
    bunord_cflat_map_t *cm,
    const void         *key,
    bunord_kv_pred_fn   pred,
    void               *user_ctx)
{
    if (!cm || !cm->shards || !key || !pred) return false;
    bunord_cflat_shard_t *sh = &cm->shards[bu_select_shard(cm, key)];
    bu_rwlock_wrlock(&sh->rwlock);
    bool erased = false;
    const void *kptr = bunord_flat_map_find_key(&sh->table, key);
    if (kptr) {
        const void *vptr = (cm->val_size > 0)
                           ? (const void *)((const unsigned char *)kptr + sh->table.val_offset)
                           : kptr;
        if (pred(kptr, vptr, user_ctx)) {
            erased = bunord_flat_map_erase(&sh->table, key);
        }
    }
    bu_rwlock_unlock(&sh->rwlock);
    return erased;
}

BUNORD_API size_t bunord_cflat_map_erase_if(
    bunord_cflat_map_t *cm,
    bunord_kv_pred_fn   pred,
    void               *user_ctx)
{
    if (!cm || !cm->shards || !pred) return 0;
    size_t erased = 0;
    for (size_t s = 0; s < cm->num_shards; ++s) {
        bunord_cflat_shard_t *sh = &cm->shards[s];
        bu_rwlock_wrlock(&sh->rwlock);
        bunord_flat_map_t *m = &sh->table;
        if (m->ctrl && m->size > 0) {
            size_t cap = m->num_groups * BUNORD_PRIV_GROUP_WIDTH;
            for (size_t i = 0; i < cap; ++i) {
                if (!bu_ctrl_is_occupied(m->ctrl[i])) continue;
                unsigned char *slot = m->slots + i * m->slot_stride;
                const void *vptr = (m->val_size > 0) ? (const void *)(slot + m->val_offset) : (const void *)slot;
                if (pred(slot, vptr, user_ctx)) {
                    size_t g = i / BUNORD_PRIV_GROUP_WIDTH;
                    if (bu_group_match_empty(m->ctrl + g * BUNORD_PRIV_GROUP_WIDTH) != 0) {
                        m->ctrl[i] = BUNORD_PRIV_CTRL_EMPTY;
                        m->growth_left++;
                    } else {
                        m->ctrl[i] = BUNORD_PRIV_CTRL_DELETED;
                    }
                    m->size--;
                    erased++;
                }
            }
        }
        bu_rwlock_unlock(&sh->rwlock);
    }
    return erased;
}
