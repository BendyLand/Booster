/*
 * bcont_pmr.c - Polymorphic memory resources & built-in comparators
 *
 * Mirrors Boost.Container <boost/container/pmr/...>:
 *   - new_delete_resource (bcont_default_alloc)
 *   - null_memory_resource (bcont_null_alloc)
 *   - monotonic_buffer_resource (bcont_monotonic_t)
 *   - unsynchronized_pool_resource (bcont_pool_t)
 */

#include "bcont_internal.h"

/* -------------------------------------------------------------------------
 * Built-in Comparators
 * ------------------------------------------------------------------------- */
BCONT_API int bcont_cmp_i32(const void *a, const void *b, void *ctx) {
    (void)ctx;
    int32_t x = *(const int32_t *)a;
    int32_t y = *(const int32_t *)b;
    return (x < y) ? -1 : (x > y ? 1 : 0);
}

BCONT_API int bcont_cmp_i64(const void *a, const void *b, void *ctx) {
    (void)ctx;
    int64_t x = *(const int64_t *)a;
    int64_t y = *(const int64_t *)b;
    return (x < y) ? -1 : (x > y ? 1 : 0);
}

BCONT_API int bcont_cmp_u64(const void *a, const void *b, void *ctx) {
    (void)ctx;
    uint64_t x = *(const uint64_t *)a;
    uint64_t y = *(const uint64_t *)b;
    return (x < y) ? -1 : (x > y ? 1 : 0);
}

BCONT_API int bcont_cmp_cstr(const void *a, const void *b, void *ctx) {
    (void)ctx;
    const char *sa = *(const char *const *)a;
    const char *sb = *(const char *const *)b;
    if (!sa && !sb) return 0;
    if (!sa) return -1;
    if (!sb) return 1;
    return strcmp(sa, sb);
}

/* -------------------------------------------------------------------------
 * Default (new_delete) & Null Memory Resources
 * ------------------------------------------------------------------------- */
static void *bc_default_alloc_fn(size_t bytes, void *ctx) {
    (void)ctx;
    return malloc(bytes);
}

static void bc_default_free_fn(void *ptr, size_t bytes, void *ctx) {
    (void)bytes;
    (void)ctx;
    free(ptr);
}

static void *bc_null_alloc_fn(size_t bytes, void *ctx) {
    (void)bytes;
    (void)ctx;
    return NULL;
}

static void bc_null_free_fn(void *ptr, size_t bytes, void *ctx) {
    (void)ptr;
    (void)bytes;
    (void)ctx;
}

static bcont_alloc_t g_default_alloc = { bc_default_alloc_fn, bc_default_free_fn, NULL };
static bcont_alloc_t g_null_alloc    = { bc_null_alloc_fn,    bc_null_free_fn,    NULL };

BCONT_API bcont_alloc_t *bcont_default_alloc(void) { return &g_default_alloc; }
BCONT_API bcont_alloc_t *bcont_null_alloc(void)    { return &g_null_alloc; }

/* -------------------------------------------------------------------------
 * monotonic_buffer_resource (bcont_monotonic_t)
 * ------------------------------------------------------------------------- */
struct bcont_mono_chunk {
    struct bcont_mono_chunk *next;
    size_t                   total_alloc_bytes;
    size_t                   cap;
    size_t                   used;
};

static void *bc_mono_alloc_fn(size_t bytes, void *ctx) {
    bcont_monotonic_t *m = (bcont_monotonic_t *)ctx;
    size_t aligned = bc_align_ptr(bytes > 0 ? bytes : 1u);

    /* 1. Try initial caller-supplied buffer first */
    if (m->init_buf && m->init_used + aligned <= m->init_cap) {
        void *p = m->init_buf + m->init_used;
        m->init_used += aligned;
        return p;
    }

    /* 2. Try current active chunk */
    if (m->chunks && m->chunks->used + aligned <= m->chunks->cap) {
        unsigned char *base = (unsigned char *)m->chunks + bc_align_ptr(sizeof(bcont_mono_chunk_t));
        void *p = base + m->chunks->used;
        m->chunks->used += aligned;
        return p;
    }

    /* 3. Request new chunk from upstream allocator */
    size_t hdr_sz = bc_align_ptr(sizeof(bcont_mono_chunk_t));
    size_t payload_cap = m->next_chunk_sz;
    if (payload_cap < aligned) payload_cap = aligned;
    size_t total = hdr_sz + payload_cap;

    bcont_mono_chunk_t *ch = (bcont_mono_chunk_t *)bc_alloc(m->upstream, total);
    if (!ch) return NULL;
    ch->next = m->chunks;
    ch->total_alloc_bytes = total;
    ch->cap = payload_cap;
    ch->used = aligned;
    m->chunks = ch;

    if (m->next_chunk_sz < (1u << 20)) {
        m->next_chunk_sz = payload_cap * 2u;
    }
    return (unsigned char *)ch + hdr_sz;
}

static void bc_mono_free_fn(void *ptr, size_t bytes, void *ctx) {
    /* Monotonic buffer resource no-ops individual deallocations */
    (void)ptr;
    (void)bytes;
    (void)ctx;
}

BCONT_API void bcont_monotonic_init(
    bcont_monotonic_t *m,
    void              *initial_buf,
    size_t             initial_size,
    bcont_alloc_t     *upstream)
{
    if (!m) return;
    m->as_alloc.alloc_fn = bc_mono_alloc_fn;
    m->as_alloc.free_fn  = bc_mono_free_fn;
    m->as_alloc.ctx      = m;
    m->init_buf          = (unsigned char *)initial_buf;
    m->init_cap          = initial_buf ? initial_size : 0;
    m->init_used         = 0;
    m->chunks            = NULL;
    m->next_chunk_sz     = (initial_size >= 256u) ? (initial_size * 2u) : 1024u;
    m->upstream          = bc_resolve_alloc(upstream);
}

BCONT_API bcont_alloc_t *bcont_monotonic_alloc(bcont_monotonic_t *m) {
    return m ? &m->as_alloc : NULL;
}

BCONT_API void bcont_monotonic_release(bcont_monotonic_t *m) {
    if (!m) return;
    bcont_mono_chunk_t *ch = m->chunks;
    while (ch) {
        bcont_mono_chunk_t *next = ch->next;
        bc_free(m->upstream, ch, ch->total_alloc_bytes);
        ch = next;
    }
    m->chunks = NULL;
    m->init_used = 0;
}

BCONT_API void bcont_monotonic_destroy(bcont_monotonic_t *m) {
    bcont_monotonic_release(m);
}

/* -------------------------------------------------------------------------
 * unsynchronized_pool_resource (bcont_pool_t)
 *   Size classes: 16, 32, 64, 128, 256, 512, 1024, 2048; >2048 -> upstream.
 * ------------------------------------------------------------------------- */
static int bc_pool_class(size_t bytes, size_t *out_class_sz) {
    size_t cls = 16u;
    for (int i = 0; i < BCONT_POOL_NUM_CLASSES; ++i) {
        if (bytes <= cls) {
            *out_class_sz = cls;
            return i;
        }
        cls <<= 1u;
    }
    return -1;
}

static void *bc_pool_alloc_fn(size_t bytes, void *ctx) {
    bcont_pool_t *pool = (bcont_pool_t *)ctx;
    size_t cls_sz = 0;
    int idx = bc_pool_class(bytes > 0 ? bytes : 1u, &cls_sz);
    if (idx < 0) {
        return bc_alloc(pool->upstream, bytes);
    }
    if (pool->free_lists[idx]) {
        void *blk = pool->free_lists[idx];
        pool->free_lists[idx] = *(void **)blk;
        return blk;
    }
    return bc_alloc(bcont_monotonic_alloc(&pool->arena), cls_sz);
}

static void bc_pool_free_fn(void *ptr, size_t bytes, void *ctx) {
    if (!ptr) return;
    bcont_pool_t *pool = (bcont_pool_t *)ctx;
    size_t cls_sz = 0;
    int idx = bc_pool_class(bytes > 0 ? bytes : 1u, &cls_sz);
    if (idx < 0) {
        bc_free(pool->upstream, ptr, bytes);
        return;
    }
    *(void **)ptr = pool->free_lists[idx];
    pool->free_lists[idx] = ptr;
}

BCONT_API void bcont_pool_init(bcont_pool_t *pool, bcont_alloc_t *upstream) {
    if (!pool) return;
    pool->upstream = bc_resolve_alloc(upstream);
    pool->as_alloc.alloc_fn = bc_pool_alloc_fn;
    pool->as_alloc.free_fn  = bc_pool_free_fn;
    pool->as_alloc.ctx      = pool;
    memset(pool->free_lists, 0, sizeof(pool->free_lists));
    bcont_monotonic_init(&pool->arena, NULL, 4096u, pool->upstream);
}

BCONT_API bcont_alloc_t *bcont_pool_alloc(bcont_pool_t *pool) {
    return pool ? &pool->as_alloc : NULL;
}

BCONT_API void bcont_pool_release(bcont_pool_t *pool) {
    if (!pool) return;
    memset(pool->free_lists, 0, sizeof(pool->free_lists));
    bcont_monotonic_release(&pool->arena);
}

BCONT_API void bcont_pool_destroy(bcont_pool_t *pool) {
    bcont_pool_release(pool);
}
