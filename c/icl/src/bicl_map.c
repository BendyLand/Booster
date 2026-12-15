/*
 * bicl_map.c - Aggregate-on-overlap Boost.ICL interval_map implementation
 */

#include "bicl_internal.h"

static int64_t bicl_default_add_fn(int64_t current, int64_t delta, void *user_ctx) {
    (void)user_ctx;
    return current + delta;
}

static int64_t bicl_default_sub_fn(int64_t current, int64_t delta, void *user_ctx) {
    (void)user_ctx;
    return current - delta;
}

static bool bicl_traits_absorbs(bicl_map_traits_t traits) {
    return (traits == BICL_MAP_PARTIAL_ABSORBER) || (traits == BICL_MAP_TOTAL_ABSORBER);
}

static bool bicl_traits_is_total(bicl_map_traits_t traits) {
    return (traits == BICL_MAP_TOTAL_ABSORBER) || (traits == BICL_MAP_TOTAL_ENRICHER);
}

static bicl_err_t bicl_imap_reserve(bicl_interval_map_t *m, size_t min_cap) {
    if (min_cap <= m->cap) return BICL_OK;
    size_t new_cap = (m->cap > 0u) ? m->cap : 8u;
    while (new_cap < min_cap) {
        if (new_cap > (SIZE_MAX / (2u * sizeof(bicl_map_segment_t)))) {
            new_cap = min_cap;
            break;
        }
        new_cap *= 2u;
    }
    bicl_map_segment_t *new_data = (bicl_map_segment_t *)bicl_mem_alloc(
        m->alloc, new_cap * sizeof(bicl_map_segment_t));
    if (!new_data) return BICL_ERR_OOM;

    if (m->count > 0u && m->data) {
        memcpy(new_data, m->data, m->count * sizeof(bicl_map_segment_t));
    }
    if (m->data) {
        bicl_mem_free(m->alloc, m->data, m->cap * sizeof(bicl_map_segment_t));
    }
    m->data = new_data;
    m->cap  = new_cap;
    return BICL_OK;
}

static bicl_err_t bicl_imap_splice(
    bicl_interval_map_t      *m,
    size_t                    first,
    size_t                    last,
    const bicl_map_segment_t *repl,
    size_t                    repl_count)
{
    size_t old_len   = last - first;
    size_t new_count = m->count - old_len + repl_count;
    bicl_err_t err   = bicl_imap_reserve(m, new_count);
    if (err != BICL_OK) return err;

    if (last < m->count && repl_count != old_len) {
        memmove(
            &m->data[first + repl_count],
            &m->data[last],
            (m->count - last) * sizeof(bicl_map_segment_t));
    }
    if (repl_count > 0u && repl) {
        memcpy(&m->data[first], repl, repl_count * sizeof(bicl_map_segment_t));
    }
    m->count = new_count;
    return BICL_OK;
}

static void bicl_push_coalesce_seg(
    bicl_map_segment_t *pieces,
    size_t             *pcount,
    bicl_interval_t     iv,
    int64_t             val,
    bool                absorbs,
    int64_t             identity)
{
    if (bicl_ival_is_empty(iv)) return;
    if (absorbs && val == identity) return;

    if (*pcount > 0u &&
        pieces[*pcount - 1u].interval.upper == iv.lower &&
        pieces[*pcount - 1u].value == val)
    {
        pieces[*pcount - 1u].interval.upper = iv.upper;
    } else {
        pieces[*pcount].interval = iv;
        pieces[*pcount].value    = val;
        (*pcount)++;
    }
}

static bicl_err_t bicl_imap_apply(
    bicl_interval_map_t *m,
    bicl_interval_t      iv,
    int64_t              val,
    bool                 is_subtract)
{
    if (!m) return BICL_ERR_INVALID_ARG;
    if (bicl_ival_is_empty(iv)) return BICL_OK;

    bicl_combine_fn fn = is_subtract ? m->sub_fn : m->add_fn;
    if (!fn) return BICL_ERR_INVALID_ARG;

    bool absorbs  = bicl_traits_absorbs(m->traits);
    bool is_total = bicl_traits_is_total(m->traits);

    size_t first = bicl_map_bsearch_upper_gt(m->data, m->count, iv.lower);
    size_t last  = bicl_map_bsearch_lower_ge(m->data, m->count, iv.upper);

    /* Fast no-op when subtracting on an unmapped gap in a partial map */
    if (is_subtract && !is_total && first == last) {
        return BICL_OK;
    }

    size_t rep_first  = (first > 0u) ? (first - 1u) : 0u;
    size_t rep_last   = (last < m->count) ? (last + 1u) : m->count;
    size_t max_pieces = 2u * (last - first) + 5u;

    bicl_map_segment_t stack_buf[32];
    bicl_map_segment_t *pieces = stack_buf;
    if (max_pieces > 32u) {
        pieces = (bicl_map_segment_t *)bicl_mem_alloc(
            m->alloc, max_pieces * sizeof(bicl_map_segment_t));
        if (!pieces) return BICL_ERR_OOM;
    }

    size_t pcount = 0u;
    if (first > 0u) {
        bicl_push_coalesce_seg(
            pieces, &pcount,
            m->data[first - 1u].interval,
            m->data[first - 1u].value,
            false, m->identity);
    }

    if (first < last && m->data[first].interval.lower < iv.lower) {
        bicl_push_coalesce_seg(
            pieces, &pcount,
            bicl_ival_right_open(m->data[first].interval.lower, iv.lower),
            m->data[first].value,
            false, m->identity);
    }

    int64_t cur = iv.lower;
    for (size_t i = first; i < last; ++i) {
        int64_t ov_lo = bicl_max_i64(iv.lower, m->data[i].interval.lower);
        int64_t ov_hi = bicl_min_i64(iv.upper, m->data[i].interval.upper);
        if (cur < ov_lo) {
            if (!is_subtract || is_total) {
                int64_t v_gap = fn(m->identity, val, m->user_ctx);
                bicl_push_coalesce_seg(
                    pieces, &pcount,
                    bicl_ival_right_open(cur, ov_lo),
                    v_gap, absorbs, m->identity);
            }
        }
        int64_t v_ov = fn(m->data[i].value, val, m->user_ctx);
        bicl_push_coalesce_seg(
            pieces, &pcount,
            bicl_ival_right_open(ov_lo, ov_hi),
            v_ov, absorbs, m->identity);
        cur = ov_hi;
    }

    if (cur < iv.upper) {
        if (!is_subtract || is_total) {
            int64_t v_tail = fn(m->identity, val, m->user_ctx);
            bicl_push_coalesce_seg(
                pieces, &pcount,
                bicl_ival_right_open(cur, iv.upper),
                v_tail, absorbs, m->identity);
        }
    }

    if (first < last && m->data[last - 1u].interval.upper > iv.upper) {
        bicl_push_coalesce_seg(
            pieces, &pcount,
            bicl_ival_right_open(iv.upper, m->data[last - 1u].interval.upper),
            m->data[last - 1u].value,
            false, m->identity);
    }

    if (last < m->count) {
        bicl_push_coalesce_seg(
            pieces, &pcount,
            m->data[last].interval,
            m->data[last].value,
            false, m->identity);
    }

    bicl_err_t err = bicl_imap_splice(m, rep_first, rep_last, pieces, pcount);
    if (pieces != stack_buf) {
        bicl_mem_free(m->alloc, pieces, max_pieces * sizeof(bicl_map_segment_t));
    }
    return err;
}

BICL_API void bicl_imap_init(bicl_interval_map_t *m, bicl_alloc_t *alloc) {
    bicl_imap_init_custom(
        m,
        bicl_default_add_fn,
        bicl_default_sub_fn,
        0,
        BICL_MAP_PARTIAL_ABSORBER,
        NULL,
        alloc);
}

BICL_API void bicl_imap_init_custom(
    bicl_interval_map_t *m,
    bicl_combine_fn      add_fn,
    bicl_combine_fn      sub_fn,
    int64_t              identity,
    bicl_map_traits_t    traits,
    void                *user_ctx,
    bicl_alloc_t        *alloc)
{
    if (!m) return;
    m->data     = NULL;
    m->count    = 0u;
    m->cap      = 0u;
    m->add_fn   = add_fn ? add_fn : bicl_default_add_fn;
    m->sub_fn   = sub_fn ? sub_fn : bicl_default_sub_fn;
    m->identity = identity;
    m->traits   = traits;
    m->user_ctx = user_ctx;
    m->alloc    = bicl_resolve_alloc(alloc);
}

BICL_API void bicl_imap_destroy(bicl_interval_map_t *m) {
    if (!m) return;
    if (m->data) {
        bicl_mem_free(m->alloc, m->data, m->cap * sizeof(bicl_map_segment_t));
    }
    m->data  = NULL;
    m->count = 0u;
    m->cap   = 0u;
}

BICL_API void bicl_imap_clear(bicl_interval_map_t *m) {
    if (m) m->count = 0u;
}

BICL_API bicl_err_t bicl_imap_add(bicl_interval_map_t *m, bicl_interval_t iv, int64_t val) {
    return bicl_imap_apply(m, iv, val, false);
}

BICL_API bicl_err_t bicl_imap_subtract(bicl_interval_map_t *m, bicl_interval_t iv, int64_t val) {
    return bicl_imap_apply(m, iv, val, true);
}

BICL_API bicl_err_t bicl_imap_erase(bicl_interval_map_t *m, bicl_interval_t iv) {
    if (!m) return BICL_ERR_INVALID_ARG;
    if (bicl_ival_is_empty(iv) || m->count == 0u) return BICL_OK;

    size_t first = bicl_map_bsearch_upper_gt(m->data, m->count, iv.lower);
    size_t last  = bicl_map_bsearch_lower_ge(m->data, m->count, iv.upper);
    if (first == last) return BICL_OK;

    bicl_map_segment_t rem[2];
    size_t rcount = 0u;
    if (m->data[first].interval.lower < iv.lower) {
        rem[rcount].interval = bicl_ival_right_open(m->data[first].interval.lower, iv.lower);
        rem[rcount].value    = m->data[first].value;
        rcount++;
    }
    if (m->data[last - 1u].interval.upper > iv.upper) {
        rem[rcount].interval = bicl_ival_right_open(iv.upper, m->data[last - 1u].interval.upper);
        rem[rcount].value    = m->data[last - 1u].value;
        rcount++;
    }
    return bicl_imap_splice(m, first, last, rem, rcount);
}

BICL_API bicl_err_t bicl_imap_set(bicl_interval_map_t *m, bicl_interval_t iv, int64_t val) {
    if (!m) return BICL_ERR_INVALID_ARG;
    if (bicl_ival_is_empty(iv)) return BICL_OK;

    bool absorbs = bicl_traits_absorbs(m->traits);
    if (absorbs && val == m->identity) {
        return bicl_imap_erase(m, iv);
    }

    size_t first     = bicl_map_bsearch_upper_gt(m->data, m->count, iv.lower);
    size_t last      = bicl_map_bsearch_lower_ge(m->data, m->count, iv.upper);
    size_t rep_first = (first > 0u) ? (first - 1u) : 0u;
    size_t rep_last  = (last < m->count) ? (last + 1u) : m->count;

    bicl_map_segment_t pieces[5];
    size_t pcount = 0u;

    if (first > 0u) {
        bicl_push_coalesce_seg(
            pieces, &pcount,
            m->data[first - 1u].interval,
            m->data[first - 1u].value,
            false, m->identity);
    }
    if (first < last && m->data[first].interval.lower < iv.lower) {
        bicl_push_coalesce_seg(
            pieces, &pcount,
            bicl_ival_right_open(m->data[first].interval.lower, iv.lower),
            m->data[first].value,
            false, m->identity);
    }

    bicl_push_coalesce_seg(pieces, &pcount, iv, val, absorbs, m->identity);

    if (first < last && m->data[last - 1u].interval.upper > iv.upper) {
        bicl_push_coalesce_seg(
            pieces, &pcount,
            bicl_ival_right_open(iv.upper, m->data[last - 1u].interval.upper),
            m->data[last - 1u].value,
            false, m->identity);
    }
    if (last < m->count) {
        bicl_push_coalesce_seg(
            pieces, &pcount,
            m->data[last].interval,
            m->data[last].value,
            false, m->identity);
    }

    return bicl_imap_splice(m, rep_first, rep_last, pieces, pcount);
}

BICL_API bool bicl_imap_query_point(const bicl_interval_map_t *m, int64_t x, int64_t *out_val) {
    if (!m) {
        if (out_val) *out_val = 0;
        return false;
    }
    size_t idx = bicl_map_bsearch_upper_gt(m->data, m->count, x);
    if (idx < m->count && m->data[idx].interval.lower <= x) {
        if (out_val) *out_val = m->data[idx].value;
        return true;
    }
    if (out_val) *out_val = m->identity;
    return false;
}

BICL_API bool bicl_imap_contains_point(const bicl_interval_map_t *m, int64_t x) {
    return bicl_imap_query_point(m, x, NULL);
}

BICL_API bool bicl_imap_intersects_interval(const bicl_interval_map_t *m, bicl_interval_t query) {
    if (!m || bicl_ival_is_empty(query) || m->count == 0u) return false;
    size_t idx = bicl_map_bsearch_upper_gt(m->data, m->count, query.lower);
    return (idx < m->count) && (m->data[idx].interval.lower < query.upper);
}

BICL_API bicl_map_slice_t bicl_imap_overlap_range(
    const bicl_interval_map_t *m,
    bicl_interval_t            query)
{
    bicl_map_slice_t slice = { NULL, 0u, 0u };
    if (!m || bicl_ival_is_empty(query) || m->count == 0u) return slice;

    size_t first = bicl_map_bsearch_upper_gt(m->data, m->count, query.lower);
    size_t last  = bicl_map_bsearch_lower_ge(m->data, m->count, query.upper);
    if (first >= last) return slice;

    slice.items       = &m->data[first];
    slice.count       = last - first;
    slice.first_index = first;
    return slice;
}

BICL_API size_t bicl_imap_iterative_size(const bicl_interval_map_t *m) {
    return m ? m->count : 0u;
}

BICL_API uint64_t bicl_imap_cardinality(const bicl_interval_map_t *m) {
    if (!m) return 0u;
    uint64_t total = 0u;
    for (size_t i = 0u; i < m->count; ++i) {
        total += bicl_ival_length(m->data[i].interval);
    }
    return total;
}

BICL_API bicl_interval_t bicl_imap_hull(const bicl_interval_map_t *m) {
    if (!m || m->count == 0u) return bicl_ival_empty();
    return bicl_ival_right_open(m->data[0].interval.lower, m->data[m->count - 1u].interval.upper);
}

BICL_API bool bicl_imap_equal(const bicl_interval_map_t *a, const bicl_interval_map_t *b) {
    if (!a || !b) return a == b;
    if (a->count != b->count) return false;
    for (size_t i = 0u; i < a->count; ++i) {
        if (a->data[i].interval.lower != b->data[i].interval.lower ||
            a->data[i].interval.upper != b->data[i].interval.upper ||
            a->data[i].value != b->data[i].value)
        {
            return false;
        }
    }
    return true;
}

BICL_API bicl_map_segment_t bicl_imap_at(const bicl_interval_map_t *m, size_t idx) {
    if (!m || idx >= m->count) {
        bicl_map_segment_t empty = { bicl_ival_empty(), m ? m->identity : 0 };
        return empty;
    }
    return m->data[idx];
}

BICL_API bicl_map_iter_t bicl_imap_iter_begin(const bicl_interval_map_t *m) {
    bicl_map_iter_t it = { m ? m->data : NULL, m ? m->count : 0u, 0u };
    return it;
}

BICL_API bool bicl_imap_iter_next(bicl_map_iter_t *it, bicl_map_segment_t *out_seg) {
    if (!it || it->index >= it->count) return false;
    if (out_seg) *out_seg = it->data[it->index];
    it->index++;
    return true;
}
