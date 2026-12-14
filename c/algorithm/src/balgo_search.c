/*
 * balgo_search.c - Pattern searching algorithms
 *
 * Mirrors Boost.Algorithm searching module:
 *   - boost/algorithm/searching/boyer_moore.hpp
 *   - boost/algorithm/searching/boyer_moore_horspool.hpp
 *   - boost/algorithm/searching/knuth_morris_pratt.hpp
 */

#include "balgo_internal.h"

/* -------------------------------------------------------------------------
 * Open-addressed skip hash table for non-byte element types (elem_size > 1
 * or custom hash+eq), mirroring boost::algorithm::detail::BM_traits.
 * ------------------------------------------------------------------------- */
typedef struct ba_skip_entry {
    size_t    pat_index; /* Index into copied pattern buffer */
    ptrdiff_t value;     /* Stored occ index or shift distance */
    bool      occupied;
} ba_skip_entry_t;

typedef struct ba_skip_map {
    ba_skip_entry_t *buckets;
    size_t           mask; /* capacity - 1 (power of two) */
} ba_skip_map_t;

static bool ba_skip_map_init(ba_skip_map_t *map, size_t pat_count) {
    size_t cap = 16u;
    while (cap < pat_count * 4u) cap *= 2u;
    map->buckets = (ba_skip_entry_t *)calloc(cap, sizeof(ba_skip_entry_t));
    if (!map->buckets) return false;
    map->mask = cap - 1u;
    return true;
}

static void ba_skip_map_free(ba_skip_map_t *map) {
    free(map->buckets);
    map->buckets = NULL;
    map->mask = 0;
}

static void ba_skip_map_put(
    ba_skip_map_t *map,
    const void    *pat_buf,
    size_t         pat_idx,
    ptrdiff_t      val,
    size_t         elem_size,
    balgo_eq_fn    eq,
    balgo_hash_fn  hash,
    void          *ctx)
{
    const void *key = ba_cptr(pat_buf, pat_idx, elem_size);
    uint64_t h = hash ? hash(key, ctx) : ba_fnv1a(key, elem_size);
    size_t slot = (size_t)h & map->mask;
    for (;;) {
        if (!map->buckets[slot].occupied) {
            map->buckets[slot].pat_index = pat_idx;
            map->buckets[slot].value = val;
            map->buckets[slot].occupied = true;
            return;
        }
        const void *existing = ba_cptr(pat_buf, map->buckets[slot].pat_index, elem_size);
        if (ba_elem_eq(existing, key, elem_size, eq, ctx)) {
            map->buckets[slot].pat_index = pat_idx;
            map->buckets[slot].value = val;
            return;
        }
        slot = (slot + 1u) & map->mask;
    }
}

static bool ba_skip_map_get(
    const ba_skip_map_t *map,
    const void          *pat_buf,
    const void          *query_elem,
    size_t               elem_size,
    balgo_eq_fn          eq,
    balgo_hash_fn        hash,
    void                *ctx,
    ptrdiff_t           *out_val)
{
    uint64_t h = hash ? hash(query_elem, ctx) : ba_fnv1a(query_elem, elem_size);
    size_t slot = (size_t)h & map->mask;
    for (;;) {
        if (!map->buckets[slot].occupied) return false;
        const void *existing = ba_cptr(pat_buf, map->buckets[slot].pat_index, elem_size);
        if (ba_elem_eq(existing, query_elem, elem_size, eq, ctx)) {
            *out_val = map->buckets[slot].value;
            return true;
        }
        slot = (slot + 1u) & map->mask;
    }
}

/* -------------------------------------------------------------------------
 * 1. Boyer-Moore (bad-character + Crochemore-Lecroq good-suffix tables)
 * ------------------------------------------------------------------------- */
struct balgo_bm {
    unsigned char *pat;
    size_t         m;
    size_t         elem_size;
    balgo_eq_fn    eq;
    balgo_hash_fn  hash;
    void          *ctx;

    bool           use_byte_table;
    bool           use_hash_table;
    ptrdiff_t      byte_occ[256]; /* Rightmost index in 0..m-1, or -1 */
    ba_skip_map_t  map_occ;
    size_t        *gs_shift;      /* Good-suffix shift table [0..m]   */
};

BALGO_API balgo_bm_t *balgo_bm_create(
    const void   *pattern,
    size_t        pat_count,
    size_t        elem_size,
    balgo_eq_fn   eq,
    balgo_hash_fn hash,
    void         *ctx)
{
    if (elem_size == 0 || (pat_count > 0 && !pattern)) return NULL;

    balgo_bm_t *bm = (balgo_bm_t *)calloc(1, sizeof(balgo_bm_t));
    if (!bm) return NULL;
    bm->m = pat_count;
    bm->elem_size = elem_size;
    bm->eq = eq;
    bm->hash = hash;
    bm->ctx = ctx;

    if (pat_count == 0) return bm;

    bm->pat = (unsigned char *)malloc(pat_count * elem_size);
    bm->gs_shift = (size_t *)calloc(pat_count + 1u, sizeof(size_t));
    size_t *border = (size_t *)calloc(pat_count + 1u, sizeof(size_t));
    if (!bm->pat || !bm->gs_shift || !border) {
        free(border);
        balgo_bm_free(bm);
        return NULL;
    }
    memcpy(bm->pat, pattern, pat_count * elem_size);

    /* Build bad-character table */
    if (elem_size == 1u && eq == NULL && hash == NULL) {
        bm->use_byte_table = true;
        for (int i = 0; i < 256; ++i) bm->byte_occ[i] = -1;
        for (size_t i = 0; i < pat_count; ++i) {
            bm->byte_occ[bm->pat[i]] = (ptrdiff_t)i;
        }
    } else if (eq == NULL || hash != NULL) {
        bm->use_hash_table = true;
        if (!ba_skip_map_init(&bm->map_occ, pat_count)) {
            free(border);
            balgo_bm_free(bm);
            return NULL;
        }
        for (size_t i = 0; i < pat_count; ++i) {
            ba_skip_map_put(&bm->map_occ, bm->pat, i, (ptrdiff_t)i, elem_size, eq, hash, ctx);
        }
    }

    /* Build good-suffix shift table in O(m) */
    size_t m = pat_count;
    size_t i = m;
    size_t j = m + 1u;
    border[i] = j;
    while (i > 0) {
        while (j <= m &&
               !ba_elem_eq(ba_cptr(bm->pat, i - 1u, elem_size),
                           ba_cptr(bm->pat, j - 1u, elem_size),
                           elem_size, eq, ctx)) {
            if (bm->gs_shift[j] == 0) {
                bm->gs_shift[j] = j - i;
            }
            j = border[j];
        }
        i--;
        j--;
        border[i] = j;
    }
    j = border[0];
    for (i = 0; i <= m; ++i) {
        if (bm->gs_shift[i] == 0) {
            bm->gs_shift[i] = j;
        }
        if (i == j) {
            j = border[j];
        }
    }
    free(border);
    return bm;
}

BALGO_API balgo_index_range_t balgo_bm_search(const balgo_bm_t *bm, const void *corpus, size_t corpus_count) {
    balgo_index_range_t not_found = { corpus_count, corpus_count };
    if (!bm) return not_found;
    if (bm->m == 0) {
        balgo_index_range_t empty_hit = { 0, 0 };
        return empty_hit;
    }
    if (!corpus || corpus_count < bm->m) return not_found;

    const size_t m = bm->m;
    const size_t es = bm->elem_size;
    const size_t limit = corpus_count - m;
    size_t s = 0;

    /* Fast path for 1-byte default equality */
    if (bm->use_byte_table) {
        const unsigned char *T = (const unsigned char *)corpus;
        const unsigned char *P = bm->pat;
        while (s <= limit) {
            size_t k = m;
            while (k > 0 && P[k - 1u] == T[s + k - 1u]) {
                k--;
            }
            if (k == 0) {
                balgo_index_range_t hit = { s, s + m };
                return hit;
            }
            size_t mm = k - 1u;
            ptrdiff_t occ = bm->byte_occ[T[s + mm]];
            size_t bc = (occ < (ptrdiff_t)mm) ? (size_t)((ptrdiff_t)mm - occ) : 1u;
            size_t gs = bm->gs_shift[mm + 1u];
            s += (bc > gs) ? bc : gs;
        }
        return not_found;
    }

    while (s <= limit) {
        size_t k = m;
        while (k > 0 &&
               ba_elem_eq(ba_cptr(bm->pat, k - 1u, es),
                          ba_cptr(corpus, s + k - 1u, es),
                          es, bm->eq, bm->ctx)) {
            k--;
        }
        if (k == 0) {
            balgo_index_range_t hit = { s, s + m };
            return hit;
        }
        size_t mm = k - 1u;
        size_t bc = 1u;
        if (bm->use_hash_table) {
            ptrdiff_t occ = -1;
            if (ba_skip_map_get(&bm->map_occ, bm->pat, ba_cptr(corpus, s + mm, es),
                                es, bm->eq, bm->hash, bm->ctx, &occ)) {
                bc = (occ < (ptrdiff_t)mm) ? (size_t)((ptrdiff_t)mm - occ) : 1u;
            } else {
                bc = mm + 1u;
            }
        }
        size_t gs = bm->gs_shift[mm + 1u];
        s += (bc > gs) ? bc : gs;
    }
    return not_found;
}

BALGO_API void balgo_bm_free(balgo_bm_t *bm) {
    if (!bm) return;
    free(bm->pat);
    free(bm->gs_shift);
    ba_skip_map_free(&bm->map_occ);
    free(bm);
}

/* -------------------------------------------------------------------------
 * 2. Boyer-Moore-Horspool
 * ------------------------------------------------------------------------- */
struct balgo_bmh {
    unsigned char *pat;
    size_t         m;
    size_t         elem_size;
    balgo_eq_fn    eq;
    balgo_hash_fn  hash;
    void          *ctx;

    bool           use_byte_table;
    bool           use_hash_table;
    size_t         byte_skip[256];
    ba_skip_map_t  map_skip;
};

BALGO_API balgo_bmh_t *balgo_bmh_create(
    const void   *pattern,
    size_t        pat_count,
    size_t        elem_size,
    balgo_eq_fn   eq,
    balgo_hash_fn hash,
    void         *ctx)
{
    if (elem_size == 0 || (pat_count > 0 && !pattern)) return NULL;

    balgo_bmh_t *bmh = (balgo_bmh_t *)calloc(1, sizeof(balgo_bmh_t));
    if (!bmh) return NULL;
    bmh->m = pat_count;
    bmh->elem_size = elem_size;
    bmh->eq = eq;
    bmh->hash = hash;
    bmh->ctx = ctx;

    if (pat_count == 0) return bmh;

    bmh->pat = (unsigned char *)malloc(pat_count * elem_size);
    if (!bmh->pat) {
        balgo_bmh_free(bmh);
        return NULL;
    }
    memcpy(bmh->pat, pattern, pat_count * elem_size);

    if (elem_size == 1u && eq == NULL && hash == NULL) {
        bmh->use_byte_table = true;
        for (int i = 0; i < 256; ++i) bmh->byte_skip[i] = pat_count;
        for (size_t i = 0; i + 1u < pat_count; ++i) {
            bmh->byte_skip[bmh->pat[i]] = pat_count - 1u - i;
        }
    } else if (eq == NULL || hash != NULL) {
        bmh->use_hash_table = true;
        if (!ba_skip_map_init(&bmh->map_skip, pat_count)) {
            balgo_bmh_free(bmh);
            return NULL;
        }
        for (size_t i = 0; i + 1u < pat_count; ++i) {
            ba_skip_map_put(&bmh->map_skip, bmh->pat, i,
                            (ptrdiff_t)(pat_count - 1u - i), elem_size, eq, hash, ctx);
        }
    }
    return bmh;
}

BALGO_API balgo_index_range_t balgo_bmh_search(const balgo_bmh_t *bmh, const void *corpus, size_t corpus_count) {
    balgo_index_range_t not_found = { corpus_count, corpus_count };
    if (!bmh) return not_found;
    if (bmh->m == 0) {
        balgo_index_range_t empty_hit = { 0, 0 };
        return empty_hit;
    }
    if (!corpus || corpus_count < bmh->m) return not_found;

    const size_t m = bmh->m;
    const size_t es = bmh->elem_size;
    const size_t limit = corpus_count - m;
    size_t s = 0;

    if (bmh->use_byte_table) {
        const unsigned char *T = (const unsigned char *)corpus;
        const unsigned char *P = bmh->pat;
        while (s <= limit) {
            size_t k = m;
            while (k > 0 && P[k - 1u] == T[s + k - 1u]) {
                k--;
            }
            if (k == 0) {
                balgo_index_range_t hit = { s, s + m };
                return hit;
            }
            s += bmh->byte_skip[T[s + m - 1u]];
        }
        return not_found;
    }

    while (s <= limit) {
        size_t k = m;
        while (k > 0 &&
               ba_elem_eq(ba_cptr(bmh->pat, k - 1u, es),
                          ba_cptr(corpus, s + k - 1u, es),
                          es, bmh->eq, bmh->ctx)) {
            k--;
        }
        if (k == 0) {
            balgo_index_range_t hit = { s, s + m };
            return hit;
        }
        const void *last_c = ba_cptr(corpus, s + m - 1u, es);
        if (bmh->use_hash_table) {
            ptrdiff_t shift = (ptrdiff_t)m;
            if (ba_skip_map_get(&bmh->map_skip, bmh->pat, last_c,
                                es, bmh->eq, bmh->hash, bmh->ctx, &shift)) {
                s += (size_t)shift;
            } else {
                s += m;
            }
        } else {
            /* Custom eq without custom hash: find rightmost match in P[0..m-2] */
            size_t shift = m;
            for (size_t i = m - 1u; i > 0; --i) {
                if (ba_elem_eq(ba_cptr(bmh->pat, i - 1u, es), last_c, es, bmh->eq, bmh->ctx)) {
                    shift = m - i;
                    break;
                }
            }
            s += shift;
        }
    }
    return not_found;
}

BALGO_API void balgo_bmh_free(balgo_bmh_t *bmh) {
    if (!bmh) return;
    free(bmh->pat);
    ba_skip_map_free(&bmh->map_skip);
    free(bmh);
}

/* -------------------------------------------------------------------------
 * 3. Knuth-Morris-Pratt (O(N + M) worst-case linear time)
 * ------------------------------------------------------------------------- */
struct balgo_kmp {
    unsigned char *pat;
    size_t         m;
    size_t         elem_size;
    balgo_eq_fn    eq;
    void          *ctx;
    size_t        *pi; /* Prefix border lengths [0..m-1] */
};

BALGO_API balgo_kmp_t *balgo_kmp_create(
    const void *pattern,
    size_t      pat_count,
    size_t      elem_size,
    balgo_eq_fn eq,
    void       *ctx)
{
    if (elem_size == 0 || (pat_count > 0 && !pattern)) return NULL;

    balgo_kmp_t *kmp = (balgo_kmp_t *)calloc(1, sizeof(balgo_kmp_t));
    if (!kmp) return NULL;
    kmp->m = pat_count;
    kmp->elem_size = elem_size;
    kmp->eq = eq;
    kmp->ctx = ctx;

    if (pat_count == 0) return kmp;

    kmp->pat = (unsigned char *)malloc(pat_count * elem_size);
    kmp->pi  = (size_t *)calloc(pat_count, sizeof(size_t));
    if (!kmp->pat || !kmp->pi) {
        balgo_kmp_free(kmp);
        return NULL;
    }
    memcpy(kmp->pat, pattern, pat_count * elem_size);

    size_t len = 0;
    for (size_t i = 1u; i < pat_count; ++i) {
        while (len > 0 &&
               !ba_elem_eq(ba_cptr(kmp->pat, i, elem_size),
                           ba_cptr(kmp->pat, len, elem_size),
                           elem_size, eq, ctx)) {
            len = kmp->pi[len - 1u];
        }
        if (ba_elem_eq(ba_cptr(kmp->pat, i, elem_size),
                       ba_cptr(kmp->pat, len, elem_size),
                       elem_size, eq, ctx)) {
            len++;
        }
        kmp->pi[i] = len;
    }
    return kmp;
}

BALGO_API balgo_index_range_t balgo_kmp_search(const balgo_kmp_t *kmp, const void *corpus, size_t corpus_count) {
    balgo_index_range_t not_found = { corpus_count, corpus_count };
    if (!kmp) return not_found;
    if (kmp->m == 0) {
        balgo_index_range_t empty_hit = { 0, 0 };
        return empty_hit;
    }
    if (!corpus || corpus_count < kmp->m) return not_found;

    const size_t m = kmp->m;
    const size_t es = kmp->elem_size;
    size_t matched = 0;

    if (es == 1u && kmp->eq == NULL) {
        const unsigned char *T = (const unsigned char *)corpus;
        const unsigned char *P = kmp->pat;
        for (size_t i = 0; i < corpus_count; ++i) {
            while (matched > 0 && T[i] != P[matched]) {
                matched = kmp->pi[matched - 1u];
            }
            if (T[i] == P[matched]) {
                matched++;
                if (matched == m) {
                    balgo_index_range_t hit = { i + 1u - m, i + 1u };
                    return hit;
                }
            }
        }
        return not_found;
    }

    for (size_t i = 0; i < corpus_count; ++i) {
        const void *tc = ba_cptr(corpus, i, es);
        while (matched > 0 &&
               !ba_elem_eq(tc, ba_cptr(kmp->pat, matched, es), es, kmp->eq, kmp->ctx)) {
            matched = kmp->pi[matched - 1u];
        }
        if (ba_elem_eq(tc, ba_cptr(kmp->pat, matched, es), es, kmp->eq, kmp->ctx)) {
            matched++;
            if (matched == m) {
                balgo_index_range_t hit = { i + 1u - m, i + 1u };
                return hit;
            }
        }
    }
    return not_found;
}

BALGO_API void balgo_kmp_free(balgo_kmp_t *kmp) {
    if (!kmp) return;
    free(kmp->pat);
    free(kmp->pi);
    free(kmp);
}

/* -------------------------------------------------------------------------
 * Procedural & String One-Shot Wrappers
 * ------------------------------------------------------------------------- */
BALGO_API balgo_index_range_t balgo_boyer_moore_search(
    const void *corpus, size_t corpus_count,
    const void *pattern, size_t pat_count,
    size_t elem_size, balgo_eq_fn eq, balgo_hash_fn hash, void *ctx)
{
    balgo_index_range_t nf = { corpus_count, corpus_count };
    balgo_bm_t *bm = balgo_bm_create(pattern, pat_count, elem_size, eq, hash, ctx);
    if (!bm) return nf;
    balgo_index_range_t res = balgo_bm_search(bm, corpus, corpus_count);
    balgo_bm_free(bm);
    return res;
}

BALGO_API balgo_index_range_t balgo_boyer_moore_horspool_search(
    const void *corpus, size_t corpus_count,
    const void *pattern, size_t pat_count,
    size_t elem_size, balgo_eq_fn eq, balgo_hash_fn hash, void *ctx)
{
    balgo_index_range_t nf = { corpus_count, corpus_count };
    balgo_bmh_t *bmh = balgo_bmh_create(pattern, pat_count, elem_size, eq, hash, ctx);
    if (!bmh) return nf;
    balgo_index_range_t res = balgo_bmh_search(bmh, corpus, corpus_count);
    balgo_bmh_free(bmh);
    return res;
}

BALGO_API balgo_index_range_t balgo_knuth_morris_pratt_search(
    const void *corpus, size_t corpus_count,
    const void *pattern, size_t pat_count,
    size_t elem_size, balgo_eq_fn eq, void *ctx)
{
    balgo_index_range_t nf = { corpus_count, corpus_count };
    balgo_kmp_t *kmp = balgo_kmp_create(pattern, pat_count, elem_size, eq, ctx);
    if (!kmp) return nf;
    balgo_index_range_t res = balgo_kmp_search(kmp, corpus, corpus_count);
    balgo_kmp_free(kmp);
    return res;
}

BALGO_API const char *balgo_bm_search_str(const char *corpus, const char *pattern) {
    if (!corpus || !pattern) return NULL;
    size_t clen = strlen(corpus);
    size_t plen = strlen(pattern);
    balgo_index_range_t r = balgo_boyer_moore_search(corpus, clen, pattern, plen, 1u, NULL, NULL, NULL);
    if (plen > 0 && r.first == clen) return NULL;
    return corpus + r.first;
}

BALGO_API const char *balgo_bmh_search_str(const char *corpus, const char *pattern) {
    if (!corpus || !pattern) return NULL;
    size_t clen = strlen(corpus);
    size_t plen = strlen(pattern);
    balgo_index_range_t r = balgo_boyer_moore_horspool_search(corpus, clen, pattern, plen, 1u, NULL, NULL, NULL);
    if (plen > 0 && r.first == clen) return NULL;
    return corpus + r.first;
}

BALGO_API const char *balgo_kmp_search_str(const char *corpus, const char *pattern) {
    if (!corpus || !pattern) return NULL;
    size_t clen = strlen(corpus);
    size_t plen = strlen(pattern);
    balgo_index_range_t r = balgo_knuth_morris_pratt_search(corpus, clen, pattern, plen, 1u, NULL, NULL);
    if (plen > 0 && r.first == clen) return NULL;
    return corpus + r.first;
}
