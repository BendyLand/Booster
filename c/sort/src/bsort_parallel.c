/*
 * bsort_parallel.c - Adaptive Stable `spinsort` & Multi-Threaded Parallel Sorts
 *
 * Implements:
 *   - `bsort_spinsort`: Adaptive natural-run stable merge sort (O(N) on
 *     sorted/reverse/nearly-sorted inputs, floor(N/2) auxiliary scratch buffer)
 *   - `bsort_block_indirect_sort`: Multi-threaded `pdqsort` chunk sort +
 *     low-memory O(P * B) parallel co-rank rotation block merge
 *   - `bsort_parallel_stable_sort`: Multi-threaded `spinsort` chunk sort +
 *     parallel exact co-ranked ping-pong stable merge
 */

#include "bsort_internal.h"

#define BSORT_PRIV_SPIN_MIN_RUN      32u
#define BSORT_PRIV_SPIN_MAX_RUNS     80u
#define BSORT_PRIV_PAR_MAX_THREADS   64u
#define BSORT_PRIV_PAR_MIN_PER_THR   64u
#define BSORT_PRIV_PAR_AUTO_MIN      1024u
#define BSORT_PRIV_BLOCK_BUF_ELEMS   2048u

/* =========================================================================
 * 1. Binary Search & Co-Ranking Helpers (100% Stable Tie-Breaking)
 * ========================================================================= */

static size_t bsort_priv_lower_bound(
    const uint8_t *base,
    size_t         lo,
    size_t         hi,
    const uint8_t *key_ptr,
    size_t         elem_size,
    bsort_cmp_fn   cmp,
    void          *ctx)
{
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        if (cmp(base + mid * elem_size, key_ptr, ctx) < 0) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return lo;
}

static size_t bsort_priv_upper_bound(
    const uint8_t *base,
    size_t         lo,
    size_t         hi,
    const uint8_t *key_ptr,
    size_t         elem_size,
    bsort_cmp_fn   cmp,
    void          *ctx)
{
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        if (cmp(key_ptr, base + mid * elem_size, ctx) < 0) {
            hi = mid;
        } else {
            lo = mid + 1u;
        }
    }
    return lo;
}

/*
 * Exact O(log(min(len_a, len_b))) stable co-ranking:
 * Finds `ia` in `[max(0, out_k - len_b) .. min(len_a, out_k)]` and
 * `ib = out_k - ia` such that `A[0..ia)` and `B[0..ib)` form the exact first
 * `out_k` elements of the stable merge of `A[0..len_a)` and `B[0..len_b)`.
 */
static void bsort_priv_corank_stable(
    const uint8_t *run_a,
    size_t         len_a,
    const uint8_t *run_b,
    size_t         len_b,
    size_t         out_k,
    size_t         elem_size,
    bsort_cmp_fn   cmp,
    void          *ctx,
    size_t        *out_ia,
    size_t        *out_ib)
{
    size_t lo = (out_k > len_b) ? (out_k - len_b) : 0u;
    size_t hi = (out_k < len_a) ? out_k : len_a;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        size_t jb  = out_k - 1u - mid;
        if (cmp(run_b + jb * elem_size, run_a + mid * elem_size, ctx) >= 0) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    *out_ia = lo;
    *out_ib = out_k - lo;
}

/* =========================================================================
 * 2. Adaptive Stable Sort (`bsort_spinsort`)
 * ========================================================================= */

static void bsort_priv_binary_insert_sort(
    uint8_t     *base,
    size_t       lo,
    size_t       sorted_end,
    size_t       hi,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx)
{
    size_t i;
    if (sorted_end <= lo) {
        sorted_end = lo + 1u;
    }
    if (elem_size <= BSORT_PRIV_SWAP_CHUNK) {
        uint8_t tmp[BSORT_PRIV_SWAP_CHUNK];
        for (i = sorted_end; i < hi; ++i) {
            size_t ins;
            if (cmp(base + i * elem_size, base + (i - 1u) * elem_size, ctx) >= 0) {
                continue;
            }
            ins = bsort_priv_upper_bound(
                base, lo, i, base + i * elem_size, elem_size, cmp, ctx);
            memcpy(tmp, base + i * elem_size, elem_size);
            memmove(
                base + (ins + 1u) * elem_size,
                base + ins * elem_size,
                (i - ins) * elem_size);
            memcpy(base + ins * elem_size, tmp, elem_size);
        }
    } else {
        for (i = sorted_end; i < hi; ++i) {
            size_t ins;
            if (cmp(base + i * elem_size, base + (i - 1u) * elem_size, ctx) >= 0) {
                continue;
            }
            ins = bsort_priv_upper_bound(
                base, lo, i, base + i * elem_size, elem_size, cmp, ctx);
            for (size_t j = i; j > ins; --j) {
                bsort_priv_swap_bytes(
                    base + j * elem_size,
                    base + (j - 1u) * elem_size,
                    elem_size);
            }
        }
    }
}

/*
 * Scans natural run starting at `lo`:
 *   - Non-decreasing run: `cmp(a[k], a[k - 1]) >= 0`
 *   - Strictly decreasing run: `cmp(a[k], a[k - 1]) < 0`, reversed in-place
 *     (strict inequality guarantees 100% stability under reversal!)
 */
static size_t bsort_priv_next_natural_run(
    uint8_t     *base,
    size_t       lo,
    size_t       hi,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx)
{
    size_t run_hi = lo + 1u;
    if (run_hi >= hi) {
        return hi;
    }
    if (cmp(base + run_hi * elem_size, base + lo * elem_size, ctx) < 0) {
        run_hi++;
        while (run_hi < hi &&
               cmp(base + run_hi * elem_size, base + (run_hi - 1u) * elem_size, ctx) < 0)
        {
            run_hi++;
        }
        bsort_priv_reverse_range(base, lo, run_hi, elem_size);
    } else {
        run_hi++;
        while (run_hi < hi &&
               cmp(base + run_hi * elem_size, base + (run_hi - 1u) * elem_size, ctx) >= 0)
        {
            run_hi++;
        }
    }
    return run_hi;
}

/*
 * Merges adjacent sorted runs `[lo .. mid)` and `[mid .. hi)` stably in-place
 * using `aux` (capacity >= `min(mid - lo, hi - mid)` elements).
 */
static void bsort_priv_merge_with_half_buf(
    uint8_t     *base,
    size_t       lo,
    size_t       mid,
    size_t       hi,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx,
    uint8_t     *aux)
{
    size_t new_lo;
    size_t new_hi;
    size_t len1;
    size_t len2;

    if (lo >= mid || mid >= hi) {
        return;
    }
    if (cmp(base + mid * elem_size, base + (mid - 1u) * elem_size, ctx) >= 0) {
        return;
    }

    new_lo = bsort_priv_upper_bound(
        base, lo, mid, base + mid * elem_size, elem_size, cmp, ctx);
    new_hi = bsort_priv_lower_bound(
        base, mid, hi, base + (mid - 1u) * elem_size, elem_size, cmp, ctx);

    len1 = mid - new_lo;
    len2 = new_hi - mid;
    if (len1 == 0u || len2 == 0u) {
        return;
    }

    if (len1 <= len2) {
        size_t i = 0u;
        size_t j = mid;
        size_t d = new_lo;
        memcpy(aux, base + new_lo * elem_size, len1 * elem_size);
        while (i < len1 && j < new_hi) {
            if (cmp(base + j * elem_size, aux + i * elem_size, ctx) < 0) {
                memcpy(base + d * elem_size, base + j * elem_size, elem_size);
                j++;
            } else {
                memcpy(base + d * elem_size, aux + i * elem_size, elem_size);
                i++;
            }
            d++;
        }
        if (i < len1) {
            memcpy(base + d * elem_size, aux + i * elem_size, (len1 - i) * elem_size);
        }
    } else {
        size_t i = mid;
        size_t j = len2;
        size_t d = new_hi;
        memcpy(aux, base + mid * elem_size, len2 * elem_size);
        while (i > new_lo && j > 0u) {
            d--;
            if (cmp(aux + (j - 1u) * elem_size, base + (i - 1u) * elem_size, ctx) < 0) {
                memcpy(base + d * elem_size, base + (i - 1u) * elem_size, elem_size);
                i--;
            } else {
                memcpy(base + d * elem_size, aux + (j - 1u) * elem_size, elem_size);
                j--;
            }
        }
        if (j > 0u) {
            memcpy(base + new_lo * elem_size, aux, j * elem_size);
        }
    }
}

static size_t bsort_priv_compute_min_run(size_t n) {
    size_t r = 0u;
    while (n >= BSORT_PRIV_SPIN_MIN_RUN * 2u) {
        r |= (n & 1u);
        n >>= 1u;
    }
    return n + r;
}

/*
 * Core `spinsort` operating with a caller-supplied scratch buffer `aux`
 * of capacity >= `(count / 2)` elements.
 */
static void bsort_priv_spinsort_with_buf(
    uint8_t     *bytes,
    size_t       count,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx,
    uint8_t     *aux)
{
    size_t run_base[BSORT_PRIV_SPIN_MAX_RUNS];
    size_t run_len[BSORT_PRIV_SPIN_MAX_RUNS];
    size_t num_runs = 0u;
    size_t min_run;
    size_t cursor = 0u;

    if (count <= 1u) {
        return;
    }
    if (count <= BSORT_PRIV_SPIN_MIN_RUN) {
        size_t nat = bsort_priv_next_natural_run(bytes, 0u, count, elem_size, cmp, ctx);
        if (nat < count) {
            bsort_priv_binary_insert_sort(bytes, 0u, nat, count, elem_size, cmp, ctx);
        }
        return;
    }

    min_run = bsort_priv_compute_min_run(count);

    while (cursor < count) {
        size_t nat_end = bsort_priv_next_natural_run(
            bytes, cursor, count, elem_size, cmp, ctx);
        size_t rlen    = nat_end - cursor;

        if (rlen < min_run) {
            size_t force = (count - cursor < min_run) ? (count - cursor) : min_run;
            bsort_priv_binary_insert_sort(
                bytes, cursor, nat_end, cursor + force, elem_size, cmp, ctx);
            rlen = force;
        }

        run_base[num_runs] = cursor;
        run_len[num_runs]  = rlen;
        num_runs++;
        cursor += rlen;

        /* Maintain TimSort/SpinSort balanced run-stack invariants */
        while (num_runs > 1u) {
            size_t top = num_runs - 1u;
            bool   merge_needed = false;
            size_t m_idx        = top - 1u;

            if (num_runs >= 3u && run_len[top - 2u] <= run_len[top - 1u] + run_len[top]) {
                merge_needed = true;
                if (run_len[top - 2u] < run_len[top]) {
                    m_idx = top - 2u;
                }
            } else if (run_len[top - 1u] <= run_len[top]) {
                merge_needed = true;
            } else if (num_runs >= 4u &&
                       run_len[top - 3u] <= run_len[top - 2u] + run_len[top - 1u])
            {
                merge_needed = true;
                m_idx        = top - 2u;
            }

            if (!merge_needed) {
                break;
            }

            bsort_priv_merge_with_half_buf(
                bytes,
                run_base[m_idx],
                run_base[m_idx + 1u],
                run_base[m_idx + 1u] + run_len[m_idx + 1u],
                elem_size,
                cmp,
                ctx,
                aux);
            run_len[m_idx] += run_len[m_idx + 1u];
            if (m_idx + 2u == num_runs) {
                /* Merged top two runs */
            } else {
                run_base[m_idx + 1u] = run_base[m_idx + 2u];
                run_len[m_idx + 1u]  = run_len[m_idx + 2u];
            }
            num_runs--;
        }
    }

    while (num_runs > 1u) {
        size_t m_idx = num_runs - 2u;
        if (num_runs >= 3u && run_len[num_runs - 3u] < run_len[num_runs - 1u]) {
            m_idx = num_runs - 3u;
        }
        bsort_priv_merge_with_half_buf(
            bytes,
            run_base[m_idx],
            run_base[m_idx + 1u],
            run_base[m_idx + 1u] + run_len[m_idx + 1u],
            elem_size,
            cmp,
            ctx,
            aux);
        run_len[m_idx] += run_len[m_idx + 1u];
        if (m_idx + 2u < num_runs) {
            run_base[m_idx + 1u] = run_base[m_idx + 2u];
            run_len[m_idx + 1u]  = run_len[m_idx + 2u];
        }
        num_runs--;
    }
}

BSORT_API bsort_err_t bsort_spinsort(
    void          *base,
    size_t         count,
    size_t         elem_size,
    bsort_cmp_fn   cmp,
    void          *ctx,
    bsort_alloc_t *alloc)
{
    uint8_t       *bytes;
    size_t         first_run_end;
    size_t         half_elems;
    size_t         aux_bytes;
    bsort_alloc_t *a;
    uint8_t       *aux;

    if (elem_size == 0u || !cmp) {
        return BSORT_ERR_INVALID_ARG;
    }
    if (count == 0u) {
        return BSORT_OK;
    }
    if (!base) {
        return BSORT_ERR_INVALID_ARG;
    }
    if (count == 1u) {
        return BSORT_OK;
    }

    bytes = (uint8_t *)base;

    /* Fast path: single natural ascending or strictly-descending run -> O(N), 0 allocs */
    first_run_end = bsort_priv_next_natural_run(bytes, 0u, count, elem_size, cmp, ctx);
    if (first_run_end == count) {
        return BSORT_OK;
    }
    if (count <= BSORT_PRIV_SPIN_MIN_RUN) {
        bsort_priv_binary_insert_sort(bytes, 0u, first_run_end, count, elem_size, cmp, ctx);
        return BSORT_OK;
    }

    half_elems = count / 2u;
    if (bsort_priv_mul_overflow(half_elems, elem_size, &aux_bytes)) {
        return BSORT_ERR_OOM;
    }
    a   = bsort_priv_resolve_alloc(alloc);
    aux = (uint8_t *)bsort_priv_alloc(a, aux_bytes);
    if (!aux) {
        return BSORT_ERR_OOM;
    }

    bsort_priv_spinsort_with_buf(bytes, count, elem_size, cmp, ctx, aux);

    bsort_priv_free(a, aux, aux_bytes);
    return BSORT_OK;
}

/* =========================================================================
 * 3. POSIX Thread Pool with Generation Barrier Synchronization
 * ========================================================================= */

static size_t bsort_priv_resolve_threads(size_t requested, size_t count) {
    size_t hw = 4u;
    size_t nthr;
    if (requested == 1u) {
        return 1u;
    }
    if (requested == 0u) {
        if (count < BSORT_PRIV_PAR_AUTO_MIN) {
            return 1u;
        }
#if defined(_SC_NPROCESSORS_ONLN)
        {
            long detected = sysconf(_SC_NPROCESSORS_ONLN);
            if (detected > 0) {
                hw = (size_t)detected;
            }
        }
#endif
        nthr = hw;
    } else {
        nthr = requested;
    }
    if (nthr > BSORT_PRIV_PAR_MAX_THREADS) {
        nthr = BSORT_PRIV_PAR_MAX_THREADS;
    }
    if (count < nthr * BSORT_PRIV_PAR_MIN_PER_THR) {
        nthr = count / BSORT_PRIV_PAR_MIN_PER_THR;
        if (nthr < 1u) {
            nthr = 1u;
        }
    }
    return nthr;
}

typedef void (*bsort_priv_stage_fn)(size_t tid, size_t num_threads, void *stage_ctx);

struct bsort_priv_pool;

typedef struct bsort_priv_worker_arg {
    struct bsort_priv_pool *pool;
    size_t                  tid;
} bsort_priv_worker_arg_t;

typedef struct bsort_priv_pool {
    pthread_t               threads[BSORT_PRIV_PAR_MAX_THREADS];
    bsort_priv_worker_arg_t args[BSORT_PRIV_PAR_MAX_THREADS];
    size_t                  num_threads;
    size_t                  spawned;
    pthread_mutex_t         mtx;
    pthread_cond_t          cv_work;
    pthread_cond_t          cv_done;
    uint64_t                generation;
    size_t                  active_remaining;
    bool                    stop;
    bsort_priv_stage_fn     stage_fn;
    void                   *stage_ctx;
} bsort_priv_pool_t;

static void *bsort_priv_worker_entry(void *raw_arg) {
    bsort_priv_worker_arg_t *warg = (bsort_priv_worker_arg_t *)raw_arg;
    bsort_priv_pool_t       *pool = warg->pool;
    size_t                   tid  = warg->tid;
    uint64_t                 seen = 0u;

    for (;;) {
        bsort_priv_stage_fn fn;
        void               *sctx;

        pthread_mutex_lock(&pool->mtx);
        while (!pool->stop && pool->generation == seen) {
            pthread_cond_wait(&pool->cv_work, &pool->mtx);
        }
        if (pool->stop) {
            pthread_mutex_unlock(&pool->mtx);
            break;
        }
        seen = pool->generation;
        fn   = pool->stage_fn;
        sctx = pool->stage_ctx;
        pthread_mutex_unlock(&pool->mtx);

        fn(tid, pool->num_threads, sctx);

        pthread_mutex_lock(&pool->mtx);
        pool->active_remaining--;
        if (pool->active_remaining == 0u) {
            pthread_cond_signal(&pool->cv_done);
        }
        pthread_mutex_unlock(&pool->mtx);
    }
    return NULL;
}

static bsort_err_t bsort_priv_pool_init(bsort_priv_pool_t *pool, size_t num_threads) {
    memset(pool, 0, sizeof(*pool));
    pool->num_threads = num_threads;

    if (pthread_mutex_init(&pool->mtx, NULL) != 0) {
        return BSORT_ERR_THREAD;
    }
    if (pthread_cond_init(&pool->cv_work, NULL) != 0) {
        pthread_mutex_destroy(&pool->mtx);
        return BSORT_ERR_THREAD;
    }
    if (pthread_cond_init(&pool->cv_done, NULL) != 0) {
        pthread_cond_destroy(&pool->cv_work);
        pthread_mutex_destroy(&pool->mtx);
        return BSORT_ERR_THREAD;
    }

    for (size_t i = 1u; i < num_threads; ++i) {
        pool->args[i].pool = pool;
        pool->args[i].tid  = i;
        if (pthread_create(&pool->threads[i - 1u], NULL, bsort_priv_worker_entry, &pool->args[i]) != 0) {
            pthread_mutex_lock(&pool->mtx);
            pool->stop = true;
            pthread_cond_broadcast(&pool->cv_work);
            pthread_mutex_unlock(&pool->mtx);
            for (size_t j = 0u; j < pool->spawned; ++j) {
                pthread_join(pool->threads[j], NULL);
            }
            pthread_cond_destroy(&pool->cv_done);
            pthread_cond_destroy(&pool->cv_work);
            pthread_mutex_destroy(&pool->mtx);
            return BSORT_ERR_THREAD;
        }
        pool->spawned++;
    }
    return BSORT_OK;
}

static void bsort_priv_pool_exec(
    bsort_priv_pool_t  *pool,
    bsort_priv_stage_fn fn,
    void               *sctx)
{
    pthread_mutex_lock(&pool->mtx);
    pool->stage_fn         = fn;
    pool->stage_ctx        = sctx;
    pool->active_remaining = pool->num_threads - 1u;
    pool->generation++;
    pthread_cond_broadcast(&pool->cv_work);
    pthread_mutex_unlock(&pool->mtx);

    /* Caller executes thread 0 slice concurrently */
    fn(0u, pool->num_threads, sctx);

    pthread_mutex_lock(&pool->mtx);
    while (pool->active_remaining > 0u) {
        pthread_cond_wait(&pool->cv_done, &pool->mtx);
    }
    pthread_mutex_unlock(&pool->mtx);
}

static void bsort_priv_pool_destroy(bsort_priv_pool_t *pool) {
    pthread_mutex_lock(&pool->mtx);
    pool->stop = true;
    pthread_cond_broadcast(&pool->cv_work);
    pthread_mutex_unlock(&pool->mtx);

    for (size_t i = 0u; i < pool->spawned; ++i) {
        pthread_join(pool->threads[i], NULL);
    }
    pthread_cond_destroy(&pool->cv_done);
    pthread_cond_destroy(&pool->cv_work);
    pthread_mutex_destroy(&pool->mtx);
}

/* =========================================================================
 * 4. Multi-Threaded Stable Sort (`bsort_parallel_stable_sort`)
 * ========================================================================= */

typedef struct bsort_priv_pss_ctx {
    uint8_t     *bytes;
    uint8_t     *aux;
    size_t       count;
    size_t       elem_size;
    bsort_cmp_fn cmp;
    void        *user_ctx;
    size_t       chunk_off[BSORT_PRIV_PAR_MAX_THREADS + 1u];
    const uint8_t *merge_src;
    uint8_t       *merge_dst;
    size_t         merge_step;
} bsort_priv_pss_ctx_t;

static void bsort_priv_pss_sort_chunks_stage(
    size_t tid,
    size_t num_threads,
    void  *raw_ctx)
{
    bsort_priv_pss_ctx_t *pctx  = (bsort_priv_pss_ctx_t *)raw_ctx;
    size_t                c_lo  = pctx->chunk_off[tid];
    size_t                c_hi  = pctx->chunk_off[tid + 1u];
    size_t                c_len = c_hi - c_lo;
    (void)num_threads;
    if (c_len <= 1u) {
        return;
    }
    bsort_priv_spinsort_with_buf(
        pctx->bytes + c_lo * pctx->elem_size,
        c_len,
        pctx->elem_size,
        pctx->cmp,
        pctx->user_ctx,
        pctx->aux + c_lo * pctx->elem_size);
}

static void bsort_priv_seq_stable_merge_to_dst(
    const uint8_t *run_a,
    size_t         len_a,
    const uint8_t *run_b,
    size_t         len_b,
    uint8_t       *dst,
    size_t         elem_size,
    bsort_cmp_fn   cmp,
    void          *ctx)
{
    size_t ia = 0u;
    size_t ib = 0u;
    size_t d  = 0u;
    while (ia < len_a && ib < len_b) {
        if (cmp(run_b + ib * elem_size, run_a + ia * elem_size, ctx) < 0) {
            memcpy(dst + d * elem_size, run_b + ib * elem_size, elem_size);
            ib++;
        } else {
            memcpy(dst + d * elem_size, run_a + ia * elem_size, elem_size);
            ia++;
        }
        d++;
    }
    if (ia < len_a) {
        memcpy(dst + d * elem_size, run_a + ia * elem_size, (len_a - ia) * elem_size);
    } else if (ib < len_b) {
        memcpy(dst + d * elem_size, run_b + ib * elem_size, (len_b - ib) * elem_size);
    }
}

static void bsort_priv_pss_merge_round_stage(
    size_t tid,
    size_t num_threads,
    void  *raw_ctx)
{
    bsort_priv_pss_ctx_t *pctx      = (bsort_priv_pss_ctx_t *)raw_ctx;
    size_t                count     = pctx->count;
    size_t                es        = pctx->elem_size;
    size_t                step      = pctx->merge_step;
    const uint8_t        *src       = pctx->merge_src;
    uint8_t              *dst       = pctx->merge_dst;
    size_t                g_lo      = (tid * count) / num_threads;
    size_t                g_hi      = ((tid + 1u) * count) / num_threads;

    if (g_lo >= g_hi) {
        return;
    }

    for (size_t c = 0u; c < num_threads; c += 2u * step) {
        size_t c_mid  = (c + step < num_threads) ? (c + step) : num_threads;
        size_t c_end  = (c + 2u * step < num_threads) ? (c + 2u * step) : num_threads;
        size_t seg_lo = pctx->chunk_off[c];
        size_t seg_md = pctx->chunk_off[c_mid];
        size_t seg_hi = pctx->chunk_off[c_end];
        size_t sub_lo;
        size_t sub_hi;

        if (seg_hi <= g_lo || seg_lo >= g_hi) {
            continue;
        }
        sub_lo = (g_lo > seg_lo) ? g_lo : seg_lo;
        sub_hi = (g_hi < seg_hi) ? g_hi : seg_hi;
        if (sub_lo >= sub_hi) {
            continue;
        }

        if (seg_md >= seg_hi) {
            memcpy(
                dst + sub_lo * es,
                src + sub_lo * es,
                (sub_hi - sub_lo) * es);
        } else {
            size_t len_a = seg_md - seg_lo;
            size_t len_b = seg_hi - seg_md;
            size_t k0    = sub_lo - seg_lo;
            size_t k1    = sub_hi - seg_lo;
            size_t ia0;
            size_t ib0;
            size_t ia1;
            size_t ib1;

            bsort_priv_corank_stable(
                src + seg_lo * es, len_a,
                src + seg_md * es, len_b,
                k0, es, pctx->cmp, pctx->user_ctx,
                &ia0, &ib0);
            bsort_priv_corank_stable(
                src + seg_lo * es, len_a,
                src + seg_md * es, len_b,
                k1, es, pctx->cmp, pctx->user_ctx,
                &ia1, &ib1);

            bsort_priv_seq_stable_merge_to_dst(
                src + (seg_lo + ia0) * es, ia1 - ia0,
                src + (seg_md + ib0) * es, ib1 - ib0,
                dst + sub_lo * es,
                es, pctx->cmp, pctx->user_ctx);
        }
    }
}

static void bsort_priv_pss_copyback_stage(
    size_t tid,
    size_t num_threads,
    void  *raw_ctx)
{
    bsort_priv_pss_ctx_t *pctx = (bsort_priv_pss_ctx_t *)raw_ctx;
    size_t                g_lo = (tid * pctx->count) / num_threads;
    size_t                g_hi = ((tid + 1u) * pctx->count) / num_threads;
    if (g_hi > g_lo) {
        memcpy(
            pctx->bytes + g_lo * pctx->elem_size,
            pctx->aux + g_lo * pctx->elem_size,
            (g_hi - g_lo) * pctx->elem_size);
    }
}

BSORT_API bsort_err_t bsort_parallel_stable_sort(
    void          *base,
    size_t         count,
    size_t         elem_size,
    bsort_cmp_fn   cmp,
    void          *ctx,
    size_t         num_threads,
    bsort_alloc_t *alloc)
{
    size_t               nthr;
    size_t               aux_bytes;
    bsort_alloc_t       *a;
    uint8_t             *aux;
    bsort_priv_pool_t    pool;
    bsort_priv_pss_ctx_t pctx;
    bsort_err_t          err;
    uint8_t             *cur_src;
    uint8_t             *cur_dst;

    if (elem_size == 0u || !cmp) {
        return BSORT_ERR_INVALID_ARG;
    }
    if (count == 0u) {
        return BSORT_OK;
    }
    if (!base) {
        return BSORT_ERR_INVALID_ARG;
    }
    if (count == 1u) {
        return BSORT_OK;
    }

    nthr = bsort_priv_resolve_threads(num_threads, count);
    if (nthr <= 1u) {
        return bsort_spinsort(base, count, elem_size, cmp, ctx, alloc);
    }

    if (bsort_priv_mul_overflow(count, elem_size, &aux_bytes)) {
        return BSORT_ERR_OOM;
    }
    a   = bsort_priv_resolve_alloc(alloc);
    aux = (uint8_t *)bsort_priv_alloc(a, aux_bytes);
    if (!aux) {
        return BSORT_ERR_OOM;
    }

    err = bsort_priv_pool_init(&pool, nthr);
    if (err != BSORT_OK) {
        bsort_priv_free(a, aux, aux_bytes);
        return err;
    }

    memset(&pctx, 0, sizeof(pctx));
    pctx.bytes     = (uint8_t *)base;
    pctx.aux       = aux;
    pctx.count     = count;
    pctx.elem_size = elem_size;
    pctx.cmp       = cmp;
    pctx.user_ctx  = ctx;

    for (size_t t = 0u; t <= nthr; ++t) {
        pctx.chunk_off[t] = (t * count) / nthr;
    }

    /* Phase 1: Parallel chunk `spinsort` */
    bsort_priv_pool_exec(&pool, bsort_priv_pss_sort_chunks_stage, &pctx);

    /* Phase 2: Parallel exact co-ranked ping-pong stable merge rounds */
    cur_src = pctx.bytes;
    cur_dst = pctx.aux;
    for (size_t step = 1u; step < nthr; step *= 2u) {
        uint8_t *tmp_buf;
        pctx.merge_src  = cur_src;
        pctx.merge_dst  = cur_dst;
        pctx.merge_step = step;
        bsort_priv_pool_exec(&pool, bsort_priv_pss_merge_round_stage, &pctx);
        tmp_buf = cur_src;
        cur_src = cur_dst;
        cur_dst = tmp_buf;
    }

    if (cur_src != pctx.bytes) {
        bsort_priv_pool_exec(&pool, bsort_priv_pss_copyback_stage, &pctx);
    }

    bsort_priv_pool_destroy(&pool);
    bsort_priv_free(a, aux, aux_bytes);
    return BSORT_OK;
}

/* =========================================================================
 * 5. Multi-Threaded Low-Memory Sort (`bsort_block_indirect_sort`)
 *
 * Mirrors Francisco Jose Tapia's `boost::sort::block_indirect_sort` profile:
 *   - Phase 1: Parallel `bsort_pdqsort` across `P` disjoint chunks.
 *   - Phase 2: Low-memory O(P * B) parallel co-rank rotation split +
 *     per-thread block-buffered SymMerge (avoids O(N) auxiliary buffer!).
 * ========================================================================= */

#define BSORT_PRIV_BIS_MAX_TASKS (BSORT_PRIV_PAR_MAX_THREADS * 4u)

typedef struct bsort_priv_merge_task {
    size_t lo;
    size_t mid;
    size_t hi;
} bsort_priv_merge_task_t;

typedef struct bsort_priv_bis_ctx {
    uint8_t                *bytes;
    uint8_t                *block_scratch;
    size_t                  per_thr_elems;
    size_t                  count;
    size_t                  elem_size;
    bsort_cmp_fn            cmp;
    void                   *user_ctx;
    size_t                  chunk_off[BSORT_PRIV_PAR_MAX_THREADS + 1u];
    bsort_priv_merge_task_t tasks_a[BSORT_PRIV_BIS_MAX_TASKS];
    bsort_priv_merge_task_t tasks_b[BSORT_PRIV_BIS_MAX_TASKS];
    bsort_priv_merge_task_t *cur_tasks;
    bsort_priv_merge_task_t *next_tasks;
    size_t                   num_tasks;
} bsort_priv_bis_ctx_t;

/*
 * Iterative/bounded-depth SymMerge using a small fixed block buffer of
 * `buf_cap` elements (`O(B)` auxiliary space).
 */
static void bsort_priv_symmerge_buffered(
    uint8_t     *bytes,
    size_t       lo,
    size_t       mid,
    size_t       hi,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx,
    uint8_t     *buf,
    size_t       buf_cap)
{
    bsort_priv_merge_task_t stack[64];
    size_t                  sp = 0u;

    stack[sp].lo  = lo;
    stack[sp].mid = mid;
    stack[sp].hi  = hi;
    sp++;

    while (sp > 0u) {
        bsort_priv_merge_task_t t = stack[--sp];
        size_t                  len1;
        size_t                  len2;

        if (t.lo >= t.mid || t.mid >= t.hi) {
            continue;
        }
        if (cmp(bytes + t.mid * elem_size, bytes + (t.mid - 1u) * elem_size, ctx) >= 0) {
            continue;
        }

        t.lo = bsort_priv_upper_bound(
            bytes, t.lo, t.mid, bytes + t.mid * elem_size, elem_size, cmp, ctx);
        t.hi = bsort_priv_lower_bound(
            bytes, t.mid, t.hi, bytes + (t.mid - 1u) * elem_size, elem_size, cmp, ctx);

        len1 = t.mid - t.lo;
        len2 = t.hi - t.mid;
        if (len1 == 0u || len2 == 0u) {
            continue;
        }

        if ((len1 <= len2 && len1 <= buf_cap) || (len2 < len1 && len2 <= buf_cap)) {
            bsort_priv_merge_with_half_buf(
                bytes, t.lo, t.mid, t.hi, elem_size, cmp, ctx, buf);
            continue;
        }

        if (len1 == 1u && len2 == 1u) {
            bsort_priv_swap_bytes(
                bytes + t.lo * elem_size,
                bytes + t.mid * elem_size,
                elem_size);
            continue;
        }

        /* Co-rank midpoint split + zero-allocation block rotation */
        {
            size_t half_k = (len1 + len2) / 2u;
            size_t ia;
            size_t ib;
            size_t split_pos;

            bsort_priv_corank_stable(
                bytes + t.lo * elem_size,  len1,
                bytes + t.mid * elem_size, len2,
                half_k, elem_size, cmp, ctx,
                &ia, &ib);

            bsort_priv_rotate_range(bytes, t.lo + ia, t.mid, t.mid + ib, elem_size);
            split_pos = t.lo + half_k;

            if (sp + 2u <= 64u) {
                stack[sp].lo  = split_pos;
                stack[sp].mid = split_pos + (len1 - ia);
                stack[sp].hi  = t.hi;
                sp++;

                stack[sp].lo  = t.lo;
                stack[sp].mid = t.lo + ia;
                stack[sp].hi  = split_pos;
                sp++;
            } else {
                /* Fallback pure rotation if stack cap ever reached */
                bsort_priv_symmerge_buffered(
                    bytes, t.lo, t.lo + ia, split_pos,
                    elem_size, cmp, ctx, buf, buf_cap);
                bsort_priv_symmerge_buffered(
                    bytes, split_pos, split_pos + (len1 - ia), t.hi,
                    elem_size, cmp, ctx, buf, buf_cap);
            }
        }
    }
}

static void bsort_priv_bis_pdqsort_stage(
    size_t tid,
    size_t num_threads,
    void  *raw_ctx)
{
    bsort_priv_bis_ctx_t *bctx  = (bsort_priv_bis_ctx_t *)raw_ctx;
    size_t                c_lo  = bctx->chunk_off[tid];
    size_t                c_hi  = bctx->chunk_off[tid + 1u];
    size_t                c_len = c_hi - c_lo;
    (void)num_threads;
    if (c_len <= 1u) {
        return;
    }
    bsort_pdqsort(
        bctx->bytes + c_lo * bctx->elem_size,
        c_len,
        bctx->elem_size,
        bctx->cmp,
        bctx->user_ctx);
}

/*
 * Splits each disjoint merge task `cur_tasks[i]` (`0 .. num_tasks - 1`) in
 * parallel into two equal-sized disjoint sub-tasks `next_tasks[2*i]` and
 * `next_tasks[2*i + 1]` via co-rank midpoint rotation.
 */
static void bsort_priv_bis_split_tasks_stage(
    size_t tid,
    size_t num_threads,
    void  *raw_ctx)
{
    bsort_priv_bis_ctx_t *bctx = (bsort_priv_bis_ctx_t *)raw_ctx;
    size_t                es   = bctx->elem_size;

    for (size_t idx = tid; idx < bctx->num_tasks; idx += num_threads) {
        bsort_priv_merge_task_t t    = bctx->cur_tasks[idx];
        size_t                  len1 = (t.mid > t.lo) ? (t.mid - t.lo) : 0u;
        size_t                  len2 = (t.hi > t.mid) ? (t.hi - t.mid) : 0u;

        if (len1 == 0u || len2 == 0u) {
            bctx->next_tasks[2u * idx]      = t;
            bctx->next_tasks[2u * idx + 1u].lo  = t.hi;
            bctx->next_tasks[2u * idx + 1u].mid = t.hi;
            bctx->next_tasks[2u * idx + 1u].hi  = t.hi;
        } else {
            size_t half_k = (len1 + len2) / 2u;
            size_t ia;
            size_t ib;
            size_t split_pos;

            bsort_priv_corank_stable(
                bctx->bytes + t.lo * es,  len1,
                bctx->bytes + t.mid * es, len2,
                half_k, es, bctx->cmp, bctx->user_ctx,
                &ia, &ib);

            bsort_priv_rotate_range(bctx->bytes, t.lo + ia, t.mid, t.mid + ib, es);
            split_pos = t.lo + half_k;

            bctx->next_tasks[2u * idx].lo  = t.lo;
            bctx->next_tasks[2u * idx].mid = t.lo + ia;
            bctx->next_tasks[2u * idx].hi  = split_pos;

            bctx->next_tasks[2u * idx + 1u].lo  = split_pos;
            bctx->next_tasks[2u * idx + 1u].mid = split_pos + (len1 - ia);
            bctx->next_tasks[2u * idx + 1u].hi  = t.hi;
        }
    }
}

static void bsort_priv_bis_leaf_merge_stage(
    size_t tid,
    size_t num_threads,
    void  *raw_ctx)
{
    bsort_priv_bis_ctx_t *bctx    = (bsort_priv_bis_ctx_t *)raw_ctx;
    uint8_t              *thr_buf = bctx->block_scratch +
                                    (tid * bctx->per_thr_elems * bctx->elem_size);

    for (size_t idx = tid; idx < bctx->num_tasks; idx += num_threads) {
        bsort_priv_merge_task_t t = bctx->cur_tasks[idx];
        bsort_priv_symmerge_buffered(
            bctx->bytes,
            t.lo,
            t.mid,
            t.hi,
            bctx->elem_size,
            bctx->cmp,
            bctx->user_ctx,
            thr_buf,
            bctx->per_thr_elems);
    }
}

BSORT_API bsort_err_t bsort_block_indirect_sort(
    void          *base,
    size_t         count,
    size_t         elem_size,
    bsort_cmp_fn   cmp,
    void          *ctx,
    size_t         num_threads,
    bsort_alloc_t *alloc)
{
    size_t               nthr;
    size_t               per_thr_elems;
    size_t               total_buf_elems;
    size_t               scratch_bytes;
    bsort_alloc_t       *a;
    uint8_t             *scratch;
    bsort_priv_pool_t    pool;
    bsort_priv_bis_ctx_t bctx;
    bsort_err_t          err;

    if (elem_size == 0u || !cmp) {
        return BSORT_ERR_INVALID_ARG;
    }
    if (count == 0u) {
        return BSORT_OK;
    }
    if (!base) {
        return BSORT_ERR_INVALID_ARG;
    }
    if (count == 1u) {
        return BSORT_OK;
    }

    nthr = bsort_priv_resolve_threads(num_threads, count);
    if (nthr <= 1u) {
        return bsort_pdqsort(base, count, elem_size, cmp, ctx);
    }

    per_thr_elems = BSORT_PRIV_BLOCK_BUF_ELEMS;
    if (per_thr_elems > (count / nthr) + 1u) {
        per_thr_elems = (count / nthr) + 1u;
    }
    if (bsort_priv_mul_overflow(nthr, per_thr_elems, &total_buf_elems) ||
        bsort_priv_mul_overflow(total_buf_elems, elem_size, &scratch_bytes))
    {
        return BSORT_ERR_OOM;
    }

    a       = bsort_priv_resolve_alloc(alloc);
    scratch = (uint8_t *)bsort_priv_alloc(a, scratch_bytes);
    if (!scratch) {
        return BSORT_ERR_OOM;
    }

    err = bsort_priv_pool_init(&pool, nthr);
    if (err != BSORT_OK) {
        bsort_priv_free(a, scratch, scratch_bytes);
        return err;
    }

    memset(&bctx, 0, sizeof(bctx));
    bctx.bytes         = (uint8_t *)base;
    bctx.block_scratch = scratch;
    bctx.per_thr_elems = per_thr_elems;
    bctx.count         = count;
    bctx.elem_size     = elem_size;
    bctx.cmp           = cmp;
    bctx.user_ctx      = ctx;

    for (size_t t = 0u; t <= nthr; ++t) {
        bctx.chunk_off[t] = (t * count) / nthr;
    }

    /* Phase 1: Parallel chunk `pdqsort` */
    bsort_priv_pool_exec(&pool, bsort_priv_bis_pdqsort_stage, &bctx);

    /* Phase 2: Low-memory O(P * B) parallel co-rank rotation block merge */
    for (size_t step = 1u; step < nthr; step *= 2u) {
        size_t ntasks = 0u;
        bctx.cur_tasks  = bctx.tasks_a;
        bctx.next_tasks = bctx.tasks_b;

        for (size_t c = 0u; c + step < nthr; c += 2u * step) {
            size_t c_mid = c + step;
            size_t c_end = (c + 2u * step < nthr) ? (c + 2u * step) : nthr;
            bctx.cur_tasks[ntasks].lo  = bctx.chunk_off[c];
            bctx.cur_tasks[ntasks].mid = bctx.chunk_off[c_mid];
            bctx.cur_tasks[ntasks].hi  = bctx.chunk_off[c_end];
            ntasks++;
        }
        bctx.num_tasks = ntasks;

        /* Subdivide tasks in parallel until all `nthr` threads are saturated */
        while (bctx.num_tasks > 0u &&
               bctx.num_tasks < nthr &&
               (bctx.num_tasks * 2u) <= BSORT_PRIV_BIS_MAX_TASKS)
        {
            bsort_priv_merge_task_t *sw_tasks;
            bsort_priv_pool_exec(&pool, bsort_priv_bis_split_tasks_stage, &bctx);
            sw_tasks        = bctx.cur_tasks;
            bctx.cur_tasks  = bctx.next_tasks;
            bctx.next_tasks = sw_tasks;
            bctx.num_tasks *= 2u;
        }

        if (bctx.num_tasks > 0u) {
            bsort_priv_pool_exec(&pool, bsort_priv_bis_leaf_merge_stage, &bctx);
        }
    }

    bsort_priv_pool_destroy(&pool);
    bsort_priv_free(a, scratch, scratch_bytes);
    return BSORT_OK;
}
