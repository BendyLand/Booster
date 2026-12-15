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
static void *bc_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0) bytes = 1u;
    if (align <= 16u) {
        return malloc(bytes);
    }
    /* Over-allocate with header storing raw pointer for arbitrary >16 alignment */
    if ((align & (align - 1u)) != 0) {
        size_t p = 16u;
        while (p < align) p <<= 1u;
        align = p;
    }
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) return NULL;
    uintptr_t start = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    return (void *)aligned;
}

static void bc_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) return;
    if (align <= 16u) {
        free(ptr);
    } else {
        free(((void **)ptr)[-1]);
    }
}

static void *bc_null_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)align;
    (void)ctx;
    return NULL;
}

static void bc_null_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)ptr;
    (void)bytes;
    (void)align;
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
    size_t                   alloc_align;
    size_t                   cap;
    size_t                   used;
};

static void *bc_mono_try_suballoc(unsigned char *base, size_t cap, size_t *io_used, size_t bytes, size_t align) {
    uintptr_t cur = (uintptr_t)(base + *io_used);
    uintptr_t aligned = (cur + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    size_t pad = (size_t)(aligned - cur);
    if (*io_used + pad + bytes > cap) return NULL;
    *io_used += pad + bytes;
    return (void *)aligned;
}

static void *bc_mono_alloc_fn(size_t bytes, size_t align, void *ctx) {
    bcont_monotonic_t *m = (bcont_monotonic_t *)ctx;
    if (bytes == 0) bytes = 1u;
    if (align < BCONT_PRIV_DEFAULT_ALIGN) align = BCONT_PRIV_DEFAULT_ALIGN;
    if ((align & (align - 1u)) != 0) {
        size_t p = BCONT_PRIV_DEFAULT_ALIGN;
        while (p < align) p <<= 1u;
        align = p;
    }

    /* 1. Try initial caller-supplied buffer first */
    if (m->init_buf) {
        void *p = bc_mono_try_suballoc(m->init_buf, m->init_cap, &m->init_used, bytes, align);
        if (p) return p;
    }

    /* 2. Try current active chunk */
    size_t hdr_sz = bc_align_ptr(sizeof(bcont_mono_chunk_t));
    if (m->chunks) {
        unsigned char *base = (unsigned char *)m->chunks + hdr_sz;
        void *p = bc_mono_try_suballoc(base, m->chunks->cap, &m->chunks->used, bytes, align);
        if (p) return p;
    }

    /* 3. Request new chunk from upstream allocator */
    size_t payload_cap = m->next_chunk_sz;
    if (payload_cap < bytes + align) payload_cap = bytes + align;
    size_t total = hdr_sz + payload_cap;

    bcont_mono_chunk_t *ch = (bcont_mono_chunk_t *)bc_alloc_aligned(m->upstream, total, BCONT_PRIV_DEFAULT_ALIGN);
    if (!ch) return NULL;
    ch->next = m->chunks;
    ch->total_alloc_bytes = total;
    ch->alloc_align = BCONT_PRIV_DEFAULT_ALIGN;
    ch->cap = payload_cap;
    ch->used = 0;
    m->chunks = ch;

    if (m->next_chunk_sz < (1u << 20)) {
        m->next_chunk_sz = payload_cap * 2u;
    }
    unsigned char *base = (unsigned char *)ch + hdr_sz;
    return bc_mono_try_suballoc(base, ch->cap, &ch->used, bytes, align);
}

static void bc_mono_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    /* Monotonic buffer resource no-ops individual deallocations */
    (void)ptr;
    (void)bytes;
    (void)align;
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
        bc_free_aligned(m->upstream, ch, ch->total_alloc_bytes, ch->alloc_align);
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

static void *bc_pool_alloc_fn(size_t bytes, size_t align, void *ctx) {
    bcont_pool_t *pool = (bcont_pool_t *)ctx;
    size_t req = (bytes > align) ? bytes : align;
    size_t cls_sz = 0;
    int idx = bc_pool_class(req > 0 ? req : 1u, &cls_sz);
    if (idx < 0) {
        return bc_alloc_aligned(pool->upstream, bytes, align);
    }
    if (pool->free_lists[idx]) {
        void *blk = pool->free_lists[idx];
        pool->free_lists[idx] = *(void **)blk;
        return blk;
    }
    return bc_alloc_aligned(bcont_monotonic_alloc(&pool->arena), cls_sz, cls_sz);
}

static void bc_pool_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    if (!ptr) return;
    bcont_pool_t *pool = (bcont_pool_t *)ctx;
    size_t req = (bytes > align) ? bytes : align;
    size_t cls_sz = 0;
    int idx = bc_pool_class(req > 0 ? req : 1u, &cls_sz);
    if (idx < 0) {
        bc_free_aligned(pool->upstream, ptr, bytes, align);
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
