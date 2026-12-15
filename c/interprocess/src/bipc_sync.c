/*
 * bipc_sync.c - Anonymous & named process-shared synchronization + file_lock
 *
 * Mirrors Boost.Interprocess:
 *   - interprocess_mutex, interprocess_recursive_mutex, interprocess_condition,
 *     interprocess_semaphore, interprocess_sharable_mutex
 *   - named_mutex, named_condition, named_sharable_mutex, named_semaphore
 *   - file_lock
 */

#include "bipc_internal.h"

/* -------------------------------------------------------------------------
 * 1. Anonymous Process-Shared Mutex & Recursive Mutex
 * ------------------------------------------------------------------------- */
static bool bi_init_pthread_mtx(pthread_mutex_t *mtx, bool recursive, int *out_err) {
    pthread_mutexattr_t attr;
    int rc = pthread_mutexattr_init(&attr);
    if (rc != 0) {
        bi_set_err(out_err, rc);
        return false;
    }
    rc = pthread_mutexattr_setpshared(&attr, PTHREAD_PROCESS_SHARED);
    if (rc == 0 && recursive) {
        rc = pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    }
#if defined(PTHREAD_MUTEX_ROBUST)
    if (rc == 0) {
        (void)pthread_mutexattr_setrobust(&attr, PTHREAD_MUTEX_ROBUST);
    }
#endif
    if (rc == 0) {
        rc = pthread_mutex_init(mtx, &attr);
    }
    pthread_mutexattr_destroy(&attr);
    bi_set_err(out_err, rc);
    return rc == 0;
}

static bool bi_lock_pthread_mtx(pthread_mutex_t *mtx, int *out_err) {
    int rc = pthread_mutex_lock(mtx);
#if defined(EOWNERDEAD)
    if (rc == EOWNERDEAD) {
        (void)pthread_mutex_consistent(mtx);
        rc = 0;
    }
#endif
    bi_set_err(out_err, rc);
    return rc == 0;
}

static bool bi_trylock_pthread_mtx(pthread_mutex_t *mtx, bool *out_locked, int *out_err) {
    if (out_locked) *out_locked = false;
    int rc = pthread_mutex_trylock(mtx);
#if defined(EOWNERDEAD)
    if (rc == EOWNERDEAD) {
        (void)pthread_mutex_consistent(mtx);
        rc = 0;
    }
#endif
    if (rc == 0) {
        if (out_locked) *out_locked = true;
        bi_set_err(out_err, 0);
        return true;
    }
    if (rc == EBUSY) {
        bi_set_err(out_err, 0);
        return true;
    }
    bi_set_err(out_err, rc);
    return false;
}

static bool bi_timedlock_pthread_mtx(pthread_mutex_t *mtx, uint64_t timeout_ms, bool *out_locked, int *out_err) {
    if (out_locked) *out_locked = false;
    struct timespec ts;
    bi_realtime_deadline(timeout_ms, &ts);
    int rc = pthread_mutex_timedlock(mtx, &ts);
#if defined(EOWNERDEAD)
    if (rc == EOWNERDEAD) {
        (void)pthread_mutex_consistent(mtx);
        rc = 0;
    }
#endif
    if (rc == 0) {
        if (out_locked) *out_locked = true;
        bi_set_err(out_err, 0);
        return true;
    }
    if (rc == ETIMEDOUT) {
        bi_set_err(out_err, 0);
        return true;
    }
    bi_set_err(out_err, rc);
    return false;
}

BIPC_API bool bipc_mutex_init(bipc_mutex_t *m, int *out_err) {
    if (!m) { bi_set_err(out_err, EINVAL); return false; }
    return bi_init_pthread_mtx(&m->mtx, false, out_err);
}
BIPC_API void bipc_mutex_destroy(bipc_mutex_t *m) { if (m) pthread_mutex_destroy(&m->mtx); }
BIPC_API bool bipc_mutex_lock(bipc_mutex_t *m, int *out_err) {
    if (!m) { bi_set_err(out_err, EINVAL); return false; }
    return bi_lock_pthread_mtx(&m->mtx, out_err);
}
BIPC_API bool bipc_mutex_try_lock(bipc_mutex_t *m, bool *out_locked, int *out_err) {
    if (!m) { bi_set_err(out_err, EINVAL); return false; }
    return bi_trylock_pthread_mtx(&m->mtx, out_locked, out_err);
}
BIPC_API bool bipc_mutex_timed_lock(bipc_mutex_t *m, uint64_t timeout_ms, bool *out_locked, int *out_err) {
    if (!m) { bi_set_err(out_err, EINVAL); return false; }
    return bi_timedlock_pthread_mtx(&m->mtx, timeout_ms, out_locked, out_err);
}
BIPC_API bool bipc_mutex_unlock(bipc_mutex_t *m, int *out_err) {
    if (!m) { bi_set_err(out_err, EINVAL); return false; }
    int rc = pthread_mutex_unlock(&m->mtx);
    bi_set_err(out_err, rc);
    return rc == 0;
}

BIPC_API bool bipc_recursive_mutex_init(bipc_recursive_mutex_t *m, int *out_err) {
    if (!m) { bi_set_err(out_err, EINVAL); return false; }
    return bi_init_pthread_mtx(&m->mtx, true, out_err);
}
BIPC_API void bipc_recursive_mutex_destroy(bipc_recursive_mutex_t *m) { if (m) pthread_mutex_destroy(&m->mtx); }
BIPC_API bool bipc_recursive_mutex_lock(bipc_recursive_mutex_t *m, int *out_err) {
    if (!m) { bi_set_err(out_err, EINVAL); return false; }
    return bi_lock_pthread_mtx(&m->mtx, out_err);
}
BIPC_API bool bipc_recursive_mutex_try_lock(bipc_recursive_mutex_t *m, bool *out_locked, int *out_err) {
    if (!m) { bi_set_err(out_err, EINVAL); return false; }
    return bi_trylock_pthread_mtx(&m->mtx, out_locked, out_err);
}
BIPC_API bool bipc_recursive_mutex_timed_lock(bipc_recursive_mutex_t *m, uint64_t timeout_ms, bool *out_locked, int *out_err) {
    if (!m) { bi_set_err(out_err, EINVAL); return false; }
    return bi_timedlock_pthread_mtx(&m->mtx, timeout_ms, out_locked, out_err);
}
BIPC_API bool bipc_recursive_mutex_unlock(bipc_recursive_mutex_t *m, int *out_err) {
    if (!m) { bi_set_err(out_err, EINVAL); return false; }
    int rc = pthread_mutex_unlock(&m->mtx);
    bi_set_err(out_err, rc);
    return rc == 0;
}

/* -------------------------------------------------------------------------
 * 2. Anonymous Process-Shared Condition Variable
 * ------------------------------------------------------------------------- */
BIPC_API bool bipc_cond_init(bipc_cond_t *c, int *out_err) {
    if (!c) { bi_set_err(out_err, EINVAL); return false; }
    pthread_condattr_t attr;
    int rc = pthread_condattr_init(&attr);
    if (rc != 0) { bi_set_err(out_err, rc); return false; }
    rc = pthread_condattr_setpshared(&attr, PTHREAD_PROCESS_SHARED);
    if (rc == 0) rc = pthread_cond_init(&c->cond, &attr);
    pthread_condattr_destroy(&attr);
    bi_set_err(out_err, rc);
    return rc == 0;
}

BIPC_API void bipc_cond_destroy(bipc_cond_t *c) {
    if (c) pthread_cond_destroy(&c->cond);
}

BIPC_API bool bipc_cond_notify_one(bipc_cond_t *c, int *out_err) {
    if (!c) { bi_set_err(out_err, EINVAL); return false; }
    int rc = pthread_cond_signal(&c->cond);
    bi_set_err(out_err, rc);
    return rc == 0;
}

BIPC_API bool bipc_cond_notify_all(bipc_cond_t *c, int *out_err) {
    if (!c) { bi_set_err(out_err, EINVAL); return false; }
    int rc = pthread_cond_broadcast(&c->cond);
    bi_set_err(out_err, rc);
    return rc == 0;
}

BIPC_API bool bipc_cond_wait(bipc_cond_t *c, bipc_mutex_t *m, int *out_err) {
    if (!c || !m) { bi_set_err(out_err, EINVAL); return false; }
    int rc = pthread_cond_wait(&c->cond, &m->mtx);
#if defined(EOWNERDEAD)
    if (rc == EOWNERDEAD) {
        (void)pthread_mutex_consistent(&m->mtx);
        rc = 0;
    }
#endif
    bi_set_err(out_err, rc);
    return rc == 0;
}

BIPC_API bool bipc_cond_timed_wait(
    bipc_cond_t  *c,
    bipc_mutex_t *m,
    uint64_t      timeout_ms,
    bool         *out_notified,
    int          *out_err)
{
    if (out_notified) *out_notified = false;
    if (!c || !m) { bi_set_err(out_err, EINVAL); return false; }
    struct timespec ts;
    bi_realtime_deadline(timeout_ms, &ts);
    int rc = pthread_cond_timedwait(&c->cond, &m->mtx, &ts);
#if defined(EOWNERDEAD)
    if (rc == EOWNERDEAD) {
        (void)pthread_mutex_consistent(&m->mtx);
        rc = 0;
    }
#endif
    if (rc == 0) {
        if (out_notified) *out_notified = true;
        bi_set_err(out_err, 0);
        return true;
    }
    if (rc == ETIMEDOUT) {
        bi_set_err(out_err, 0);
        return true;
    }
    bi_set_err(out_err, rc);
    return false;
}

/* -------------------------------------------------------------------------
 * 3. Anonymous Process-Shared Semaphore
 * ------------------------------------------------------------------------- */
BIPC_API bool bipc_sem_init(bipc_sem_t *s, unsigned int initial_count, int *out_err) {
    if (!s) { bi_set_err(out_err, EINVAL); return false; }
    if (sem_init(&s->sem, 1, initial_count) != 0) {
        bi_set_err(out_err, errno);
        return false;
    }
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API void bipc_sem_destroy(bipc_sem_t *s) {
    if (s) (void)sem_destroy(&s->sem);
}

static bool bi_sem_post_raw(sem_t *sem, int *out_err) {
    if (sem_post(sem) != 0) {
        bi_set_err(out_err, errno);
        return false;
    }
    bi_set_err(out_err, 0);
    return true;
}

static bool bi_sem_wait_raw(sem_t *sem, int *out_err) {
    while (sem_wait(sem) != 0) {
        if (errno == EINTR) continue;
        bi_set_err(out_err, errno);
        return false;
    }
    bi_set_err(out_err, 0);
    return true;
}

static bool bi_sem_trywait_raw(sem_t *sem, bool *out_acquired, int *out_err) {
    if (out_acquired) *out_acquired = false;
    while (sem_trywait(sem) != 0) {
        if (errno == EINTR) continue;
        if (errno == EAGAIN) {
            bi_set_err(out_err, 0);
            return true;
        }
        bi_set_err(out_err, errno);
        return false;
    }
    if (out_acquired) *out_acquired = true;
    bi_set_err(out_err, 0);
    return true;
}

static bool bi_sem_timedwait_raw(sem_t *sem, uint64_t timeout_ms, bool *out_acquired, int *out_err) {
    if (out_acquired) *out_acquired = false;
    struct timespec ts;
    bi_realtime_deadline(timeout_ms, &ts);
    while (sem_timedwait(sem, &ts) != 0) {
        if (errno == EINTR) continue;
        if (errno == ETIMEDOUT) {
            bi_set_err(out_err, 0);
            return true;
        }
        bi_set_err(out_err, errno);
        return false;
    }
    if (out_acquired) *out_acquired = true;
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API bool bipc_sem_post(bipc_sem_t *s, int *out_err) {
    if (!s) { bi_set_err(out_err, EINVAL); return false; }
    return bi_sem_post_raw(&s->sem, out_err);
}
BIPC_API bool bipc_sem_wait(bipc_sem_t *s, int *out_err) {
    if (!s) { bi_set_err(out_err, EINVAL); return false; }
    return bi_sem_wait_raw(&s->sem, out_err);
}
BIPC_API bool bipc_sem_try_wait(bipc_sem_t *s, bool *out_acquired, int *out_err) {
    if (!s) { bi_set_err(out_err, EINVAL); return false; }
    return bi_sem_trywait_raw(&s->sem, out_acquired, out_err);
}
BIPC_API bool bipc_sem_timed_wait(bipc_sem_t *s, uint64_t timeout_ms, bool *out_acquired, int *out_err) {
    if (!s) { bi_set_err(out_err, EINVAL); return false; }
    return bi_sem_timedwait_raw(&s->sem, timeout_ms, out_acquired, out_err);
}

/* -------------------------------------------------------------------------
 * 4. Anonymous Process-Shared Sharable Mutex (Reader-Writer Lock)
 * ------------------------------------------------------------------------- */
BIPC_API bool bipc_sharable_mutex_init(bipc_sharable_mutex_t *rw, int *out_err) {
    if (!rw) { bi_set_err(out_err, EINVAL); return false; }
    pthread_rwlockattr_t attr;
    int rc = pthread_rwlockattr_init(&attr);
    if (rc != 0) { bi_set_err(out_err, rc); return false; }
    rc = pthread_rwlockattr_setpshared(&attr, PTHREAD_PROCESS_SHARED);
    if (rc == 0) rc = pthread_rwlock_init(&rw->rwlock, &attr);
    pthread_rwlockattr_destroy(&attr);
    bi_set_err(out_err, rc);
    return rc == 0;
}

BIPC_API void bipc_sharable_mutex_destroy(bipc_sharable_mutex_t *rw) {
    if (rw) pthread_rwlock_destroy(&rw->rwlock);
}

BIPC_API bool bipc_sharable_mutex_lock(bipc_sharable_mutex_t *rw, int *out_err) {
    if (!rw) { bi_set_err(out_err, EINVAL); return false; }
    int rc = pthread_rwlock_wrlock(&rw->rwlock);
    bi_set_err(out_err, rc);
    return rc == 0;
}

BIPC_API bool bipc_sharable_mutex_try_lock(bipc_sharable_mutex_t *rw, bool *out_locked, int *out_err) {
    if (out_locked) *out_locked = false;
    if (!rw) { bi_set_err(out_err, EINVAL); return false; }
    int rc = pthread_rwlock_trywrlock(&rw->rwlock);
    if (rc == 0) { if (out_locked) *out_locked = true; bi_set_err(out_err, 0); return true; }
    if (rc == EBUSY) { bi_set_err(out_err, 0); return true; }
    bi_set_err(out_err, rc);
    return false;
}

BIPC_API bool bipc_sharable_mutex_timed_lock(bipc_sharable_mutex_t *rw, uint64_t timeout_ms, bool *out_locked, int *out_err) {
    if (out_locked) *out_locked = false;
    if (!rw) { bi_set_err(out_err, EINVAL); return false; }
    struct timespec ts;
    bi_realtime_deadline(timeout_ms, &ts);
    int rc = pthread_rwlock_timedwrlock(&rw->rwlock, &ts);
    if (rc == 0) { if (out_locked) *out_locked = true; bi_set_err(out_err, 0); return true; }
    if (rc == ETIMEDOUT) { bi_set_err(out_err, 0); return true; }
    bi_set_err(out_err, rc);
    return false;
}

BIPC_API bool bipc_sharable_mutex_unlock(bipc_sharable_mutex_t *rw, int *out_err) {
    if (!rw) { bi_set_err(out_err, EINVAL); return false; }
    int rc = pthread_rwlock_unlock(&rw->rwlock);
    bi_set_err(out_err, rc);
    return rc == 0;
}

BIPC_API bool bipc_sharable_mutex_lock_sharable(bipc_sharable_mutex_t *rw, int *out_err) {
    if (!rw) { bi_set_err(out_err, EINVAL); return false; }
    int rc = pthread_rwlock_rdlock(&rw->rwlock);
    bi_set_err(out_err, rc);
    return rc == 0;
}

BIPC_API bool bipc_sharable_mutex_try_lock_sharable(bipc_sharable_mutex_t *rw, bool *out_locked, int *out_err) {
    if (out_locked) *out_locked = false;
    if (!rw) { bi_set_err(out_err, EINVAL); return false; }
    int rc = pthread_rwlock_tryrdlock(&rw->rwlock);
    if (rc == 0) { if (out_locked) *out_locked = true; bi_set_err(out_err, 0); return true; }
    if (rc == EBUSY) { bi_set_err(out_err, 0); return true; }
    bi_set_err(out_err, rc);
    return false;
}

BIPC_API bool bipc_sharable_mutex_timed_lock_sharable(bipc_sharable_mutex_t *rw, uint64_t timeout_ms, bool *out_locked, int *out_err) {
    if (out_locked) *out_locked = false;
    if (!rw) { bi_set_err(out_err, EINVAL); return false; }
    struct timespec ts;
    bi_realtime_deadline(timeout_ms, &ts);
    int rc = pthread_rwlock_timedrdlock(&rw->rwlock, &ts);
    if (rc == 0) { if (out_locked) *out_locked = true; bi_set_err(out_err, 0); return true; }
    if (rc == ETIMEDOUT) { bi_set_err(out_err, 0); return true; }
    bi_set_err(out_err, rc);
    return false;
}

BIPC_API bool bipc_sharable_mutex_unlock_sharable(bipc_sharable_mutex_t *rw, int *out_err) {
    return bipc_sharable_mutex_unlock(rw, out_err);
}

/* -------------------------------------------------------------------------
 * 5. Named OS-Wide Synchronization Primitives (SHM-backed & POSIX sem_open)
 * ------------------------------------------------------------------------- */
#define BIPC_PRIV_PFX_NMTX  "/bipc_nmtx_"
#define BIPC_PRIV_PFX_NCOND "/bipc_ncnd_"
#define BIPC_PRIV_PFX_NRW   "/bipc_nrwl_"

typedef struct bi_nmtx_blk {
    uint32_t     init_state;
    uint32_t     pad;
    bipc_mutex_t mtx;
} bi_nmtx_blk_t;

typedef struct bi_ncond_blk {
    uint32_t    init_state;
    uint32_t    pad;
    bipc_cond_t cond;
} bi_ncond_blk_t;

typedef struct bi_nrw_blk {
    uint32_t              init_state;
    uint32_t              pad;
    bipc_sharable_mutex_t rw;
} bi_nrw_blk_t;

BIPC_API bool bipc_named_mutex_open(bipc_named_mutex_t *nm, bipc_open_mode_t mode, const char *name, int *out_err) {
    if (!nm || !name) { bi_set_err(out_err, EINVAL); return false; }
    bool created = false;
    if (!bipc_priv_open_or_create_shm_block(&nm->shm, &nm->reg, mode, BIPC_PRIV_PFX_NMTX, name,
                                     sizeof(bi_nmtx_blk_t), &created, out_err)) {
        return false;
    }
    bi_nmtx_blk_t *blk = (bi_nmtx_blk_t *)bipc_mapped_region_addr(&nm->reg);
    if (created) {
        if (!bipc_mutex_init(&blk->mtx, out_err)) {
            bi_atomic_store_u32(&blk->init_state, BIPC_PRIV_INIT_FAILED);
            (void)bipc_named_mutex_remove(name);
            bipc_named_mutex_close(nm);
            return false;
        }
        bi_atomic_store_u32(&blk->init_state, BIPC_PRIV_INIT_DONE);
        return true;
    }
    if (!bipc_priv_wait_for_init(&blk->init_state, out_err)) {
        bipc_named_mutex_close(nm);
        return false;
    }
    return true;
}

static bipc_mutex_t *bi_nmtx_ptr(bipc_named_mutex_t *nm) {
    if (!nm || !nm->reg.user_addr) return NULL;
    return &((bi_nmtx_blk_t *)nm->reg.user_addr)->mtx;
}

BIPC_API bool bipc_named_mutex_lock(bipc_named_mutex_t *nm, int *out_err) { return bipc_mutex_lock(bi_nmtx_ptr(nm), out_err); }
BIPC_API bool bipc_named_mutex_try_lock(bipc_named_mutex_t *nm, bool *out_locked, int *out_err) { return bipc_mutex_try_lock(bi_nmtx_ptr(nm), out_locked, out_err); }
BIPC_API bool bipc_named_mutex_timed_lock(bipc_named_mutex_t *nm, uint64_t timeout_ms, bool *out_locked, int *out_err) { return bipc_mutex_timed_lock(bi_nmtx_ptr(nm), timeout_ms, out_locked, out_err); }
BIPC_API bool bipc_named_mutex_unlock(bipc_named_mutex_t *nm, int *out_err) { return bipc_mutex_unlock(bi_nmtx_ptr(nm), out_err); }

BIPC_API void bipc_named_mutex_close(bipc_named_mutex_t *nm) {
    if (!nm) return;
    bipc_mapped_region_unmap(&nm->reg);
    bipc_shm_close(&nm->shm);
}

BIPC_API bool bipc_named_mutex_remove(const char *name) {
    char *pname = bipc_priv_make_posix_ipc_name(BIPC_PRIV_PFX_NMTX, name);
    if (!pname) return false;
    bool ok = (shm_unlink(pname) == 0);
    free(pname);
    return ok;
}

BIPC_API bool bipc_named_cond_open(bipc_named_cond_t *nc, bipc_open_mode_t mode, const char *name, int *out_err) {
    if (!nc || !name) { bi_set_err(out_err, EINVAL); return false; }
    bool created = false;
    if (!bipc_priv_open_or_create_shm_block(&nc->shm, &nc->reg, mode, BIPC_PRIV_PFX_NCOND, name,
                                     sizeof(bi_ncond_blk_t), &created, out_err)) {
        return false;
    }
    bi_ncond_blk_t *blk = (bi_ncond_blk_t *)bipc_mapped_region_addr(&nc->reg);
    if (created) {
        if (!bipc_cond_init(&blk->cond, out_err)) {
            bi_atomic_store_u32(&blk->init_state, BIPC_PRIV_INIT_FAILED);
            (void)bipc_named_cond_remove(name);
            bipc_named_cond_close(nc);
            return false;
        }
        bi_atomic_store_u32(&blk->init_state, BIPC_PRIV_INIT_DONE);
        return true;
    }
    if (!bipc_priv_wait_for_init(&blk->init_state, out_err)) {
        bipc_named_cond_close(nc);
        return false;
    }
    return true;
}

static bipc_cond_t *bi_ncond_ptr(bipc_named_cond_t *nc) {
    if (!nc || !nc->reg.user_addr) return NULL;
    return &((bi_ncond_blk_t *)nc->reg.user_addr)->cond;
}

BIPC_API bool bipc_named_cond_notify_one(bipc_named_cond_t *nc, int *out_err) { return bipc_cond_notify_one(bi_ncond_ptr(nc), out_err); }
BIPC_API bool bipc_named_cond_notify_all(bipc_named_cond_t *nc, int *out_err) { return bipc_cond_notify_all(bi_ncond_ptr(nc), out_err); }
BIPC_API bool bipc_named_cond_wait(bipc_named_cond_t *nc, bipc_named_mutex_t *nm, int *out_err) { return bipc_cond_wait(bi_ncond_ptr(nc), bi_nmtx_ptr(nm), out_err); }
BIPC_API bool bipc_named_cond_timed_wait(bipc_named_cond_t *nc, bipc_named_mutex_t *nm, uint64_t timeout_ms, bool *out_notified, int *out_err) {
    return bipc_cond_timed_wait(bi_ncond_ptr(nc), bi_nmtx_ptr(nm), timeout_ms, out_notified, out_err);
}
BIPC_API void bipc_named_cond_close(bipc_named_cond_t *nc) {
    if (!nc) return;
    bipc_mapped_region_unmap(&nc->reg);
    bipc_shm_close(&nc->shm);
}
BIPC_API bool bipc_named_cond_remove(const char *name) {
    char *pname = bipc_priv_make_posix_ipc_name(BIPC_PRIV_PFX_NCOND, name);
    if (!pname) return false;
    bool ok = (shm_unlink(pname) == 0);
    free(pname);
    return ok;
}

BIPC_API bool bipc_named_sharable_mutex_open(bipc_named_sharable_mutex_t *nrw, bipc_open_mode_t mode, const char *name, int *out_err) {
    if (!nrw || !name) { bi_set_err(out_err, EINVAL); return false; }
    bool created = false;
    if (!bipc_priv_open_or_create_shm_block(&nrw->shm, &nrw->reg, mode, BIPC_PRIV_PFX_NRW, name,
                                     sizeof(bi_nrw_blk_t), &created, out_err)) {
        return false;
    }
    bi_nrw_blk_t *blk = (bi_nrw_blk_t *)bipc_mapped_region_addr(&nrw->reg);
    if (created) {
        if (!bipc_sharable_mutex_init(&blk->rw, out_err)) {
            bi_atomic_store_u32(&blk->init_state, BIPC_PRIV_INIT_FAILED);
            (void)bipc_named_sharable_mutex_remove(name);
            bipc_named_sharable_mutex_close(nrw);
            return false;
        }
        bi_atomic_store_u32(&blk->init_state, BIPC_PRIV_INIT_DONE);
        return true;
    }
    if (!bipc_priv_wait_for_init(&blk->init_state, out_err)) {
        bipc_named_sharable_mutex_close(nrw);
        return false;
    }
    return true;
}

static bipc_sharable_mutex_t *bi_nrw_ptr(bipc_named_sharable_mutex_t *nrw) {
    if (!nrw || !nrw->reg.user_addr) return NULL;
    return &((bi_nrw_blk_t *)nrw->reg.user_addr)->rw;
}

BIPC_API bool bipc_named_sharable_mutex_lock(bipc_named_sharable_mutex_t *nrw, int *out_err) { return bipc_sharable_mutex_lock(bi_nrw_ptr(nrw), out_err); }
BIPC_API bool bipc_named_sharable_mutex_try_lock(bipc_named_sharable_mutex_t *nrw, bool *out_locked, int *out_err) { return bipc_sharable_mutex_try_lock(bi_nrw_ptr(nrw), out_locked, out_err); }
BIPC_API bool bipc_named_sharable_mutex_unlock(bipc_named_sharable_mutex_t *nrw, int *out_err) { return bipc_sharable_mutex_unlock(bi_nrw_ptr(nrw), out_err); }
BIPC_API bool bipc_named_sharable_mutex_lock_sharable(bipc_named_sharable_mutex_t *nrw, int *out_err) { return bipc_sharable_mutex_lock_sharable(bi_nrw_ptr(nrw), out_err); }
BIPC_API bool bipc_named_sharable_mutex_try_lock_sharable(bipc_named_sharable_mutex_t *nrw, bool *out_locked, int *out_err) { return bipc_sharable_mutex_try_lock_sharable(bi_nrw_ptr(nrw), out_locked, out_err); }
BIPC_API bool bipc_named_sharable_mutex_unlock_sharable(bipc_named_sharable_mutex_t *nrw, int *out_err) { return bipc_sharable_mutex_unlock_sharable(bi_nrw_ptr(nrw), out_err); }

BIPC_API void bipc_named_sharable_mutex_close(bipc_named_sharable_mutex_t *nrw) {
    if (!nrw) return;
    bipc_mapped_region_unmap(&nrw->reg);
    bipc_shm_close(&nrw->shm);
}
BIPC_API bool bipc_named_sharable_mutex_remove(const char *name) {
    char *pname = bipc_priv_make_posix_ipc_name(BIPC_PRIV_PFX_NRW, name);
    if (!pname) return false;
    bool ok = (shm_unlink(pname) == 0);
    free(pname);
    return ok;
}

/* POSIX named_semaphore */
BIPC_API bool bipc_named_sem_open(
    bipc_named_sem_t *ns,
    bipc_open_mode_t  mode,
    const char       *name,
    unsigned int      initial_count,
    int              *out_err)
{
    if (!ns || !name) { bi_set_err(out_err, EINVAL); return false; }
    ns->sem = SEM_FAILED;
    ns->sem_name = NULL;

    char *pname = bipc_priv_make_posix_ipc_name("/", name);
    if (!pname) { bi_set_err(out_err, EINVAL); return false; }

    sem_t *s = SEM_FAILED;
    if (mode == BIPC_OPEN_ONLY) {
        s = sem_open(pname, 0);
    } else if (mode == BIPC_CREATE_ONLY) {
        s = sem_open(pname, O_CREAT | O_EXCL, 0666, initial_count);
    } else {
        s = sem_open(pname, O_CREAT, 0666, initial_count);
    }

    if (s == SEM_FAILED) {
        int e = errno;
        free(pname);
        bi_set_err(out_err, e);
        return false;
    }
    ns->sem = s;
    ns->sem_name = pname;
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API bool bipc_named_sem_post(bipc_named_sem_t *ns, int *out_err) {
    if (!ns || ns->sem == SEM_FAILED || !ns->sem) { bi_set_err(out_err, EINVAL); return false; }
    return bi_sem_post_raw(ns->sem, out_err);
}
BIPC_API bool bipc_named_sem_wait(bipc_named_sem_t *ns, int *out_err) {
    if (!ns || ns->sem == SEM_FAILED || !ns->sem) { bi_set_err(out_err, EINVAL); return false; }
    return bi_sem_wait_raw(ns->sem, out_err);
}
BIPC_API bool bipc_named_sem_try_wait(bipc_named_sem_t *ns, bool *out_acquired, int *out_err) {
    if (!ns || ns->sem == SEM_FAILED || !ns->sem) { bi_set_err(out_err, EINVAL); return false; }
    return bi_sem_trywait_raw(ns->sem, out_acquired, out_err);
}
BIPC_API bool bipc_named_sem_timed_wait(bipc_named_sem_t *ns, uint64_t timeout_ms, bool *out_acquired, int *out_err) {
    if (!ns || ns->sem == SEM_FAILED || !ns->sem) { bi_set_err(out_err, EINVAL); return false; }
    return bi_sem_timedwait_raw(ns->sem, timeout_ms, out_acquired, out_err);
}
BIPC_API void bipc_named_sem_close(bipc_named_sem_t *ns) {
    if (!ns) return;
    if (ns->sem && ns->sem != SEM_FAILED) {
        (void)sem_close(ns->sem);
    }
    ns->sem = SEM_FAILED;
    free(ns->sem_name);
    ns->sem_name = NULL;
}
BIPC_API bool bipc_named_sem_remove(const char *name) {
    char *pname = bipc_priv_make_posix_ipc_name("/", name);
    if (!pname) return false;
    bool ok = (sem_unlink(pname) == 0);
    free(pname);
    return ok;
}

/* -------------------------------------------------------------------------
 * 6. Advisory File Lock (boost::interprocess::file_lock)
 * ------------------------------------------------------------------------- */
BIPC_API bool bipc_file_lock_open(bipc_file_lock_t *fl, const char *file_path, int *out_err) {
    if (!fl || !file_path) { bi_set_err(out_err, EINVAL); return false; }
    fl->fd = -1;
    int fd = open(file_path, O_RDWR);
    if (fd < 0) {
        bi_set_err(out_err, errno);
        return false;
    }
    int flags = fcntl(fd, F_GETFD);
    if (flags >= 0) (void)fcntl(fd, F_SETFD, flags | FD_CLOEXEC);
    fl->fd = fd;
    bi_set_err(out_err, 0);
    return true;
}

static bool bi_fcntl_lock(int fd, short l_type, bool blocking, bool *out_locked, int *out_err) {
    if (out_locked) *out_locked = false;
    if (fd < 0) { bi_set_err(out_err, EINVAL); return false; }

    struct flock lk;
    memset(&lk, 0, sizeof(lk));
    lk.l_type   = l_type;
    lk.l_whence = SEEK_SET;
    lk.l_start  = 0;
    lk.l_len    = 0; /* Entire file */

    int cmd = blocking ? F_SETLKW : F_SETLK;
    while (fcntl(fd, cmd, &lk) != 0) {
        if (errno == EINTR && blocking) continue;
        if (!blocking && (errno == EACCES || errno == EAGAIN)) {
            bi_set_err(out_err, 0);
            return true;
        }
        bi_set_err(out_err, errno);
        return false;
    }
    if (out_locked) *out_locked = true;
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API bool bipc_file_lock_lock(bipc_file_lock_t *fl, int *out_err) {
    return fl ? bi_fcntl_lock(fl->fd, F_WRLCK, true, NULL, out_err) : (bi_set_err(out_err, EINVAL), false);
}
BIPC_API bool bipc_file_lock_try_lock(bipc_file_lock_t *fl, bool *out_locked, int *out_err) {
    return fl ? bi_fcntl_lock(fl->fd, F_WRLCK, false, out_locked, out_err) : (bi_set_err(out_err, EINVAL), false);
}
BIPC_API bool bipc_file_lock_timed_lock(bipc_file_lock_t *fl, uint64_t timeout_ms, bool *out_locked, int *out_err) {
    if (out_locked) *out_locked = false;
    if (!fl || fl->fd < 0) { bi_set_err(out_err, EINVAL); return false; }

    struct timespec start, now;
    clock_gettime(CLOCK_MONOTONIC, &start);
    uint64_t start_ms = (uint64_t)start.tv_sec * 1000ULL + (uint64_t)(start.tv_nsec / 1000000L);
    long sleep_us = 500;

    for (;;) {
        bool got = false;
        if (!bipc_file_lock_try_lock(fl, &got, out_err)) return false;
        if (got) {
            if (out_locked) *out_locked = true;
            return true;
        }
        clock_gettime(CLOCK_MONOTONIC, &now);
        uint64_t now_ms = (uint64_t)now.tv_sec * 1000ULL + (uint64_t)(now.tv_nsec / 1000000L);
        if (now_ms - start_ms >= timeout_ms) return true;
        bi_sleep_us(sleep_us);
        if (sleep_us < 10000) sleep_us *= 2;
    }
}
BIPC_API bool bipc_file_lock_lock_sharable(bipc_file_lock_t *fl, int *out_err) {
    return fl ? bi_fcntl_lock(fl->fd, F_RDLCK, true, NULL, out_err) : (bi_set_err(out_err, EINVAL), false);
}
BIPC_API bool bipc_file_lock_try_lock_sharable(bipc_file_lock_t *fl, bool *out_locked, int *out_err) {
    return fl ? bi_fcntl_lock(fl->fd, F_RDLCK, false, out_locked, out_err) : (bi_set_err(out_err, EINVAL), false);
}
BIPC_API bool bipc_file_lock_unlock(bipc_file_lock_t *fl, int *out_err) {
    return fl ? bi_fcntl_lock(fl->fd, F_UNLCK, false, NULL, out_err) : (bi_set_err(out_err, EINVAL), false);
}
BIPC_API void bipc_file_lock_close(bipc_file_lock_t *fl) {
    if (fl && fl->fd >= 0) {
        close(fl->fd);
        fl->fd = -1;
    }
}
