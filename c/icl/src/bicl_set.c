/*
 * bicl_set.c - Boost.ICL interval_set, separate_interval_set, and split_interval_set
 */

#include "bicl_internal.h"

static bicl_raw_set_t bicl_to_raw_iset(const bicl_interval_set_t *s) {
    bicl_raw_set_t r = { s->data, s->count, s->cap, s->alloc };
    return r;
}

static void bicl_from_raw_iset(bicl_interval_set_t *s, bicl_raw_set_t r) {
    s->data  = r.data;
    s->count = r.count;
    s->cap   = r.cap;
    s->alloc = r.alloc;
}

static bicl_raw_set_t bicl_to_raw_sep(const bicl_separate_interval_set_t *s) {
    bicl_raw_set_t r = { s->data, s->count, s->cap, s->alloc };
    return r;
}

static void bicl_from_raw_sep(bicl_separate_interval_set_t *s, bicl_raw_set_t r) {
    s->data  = r.data;
    s->count = r.count;
    s->cap   = r.cap;
    s->alloc = r.alloc;
}

static bicl_raw_set_t bicl_to_raw_split(const bicl_split_interval_set_t *s) {
    bicl_raw_set_t r = { s->data, s->count, s->cap, s->alloc };
    return r;
}

static void bicl_from_raw_split(bicl_split_interval_set_t *s, bicl_raw_set_t r) {
    s->data  = r.data;
    s->count = r.count;
    s->cap   = r.cap;
    s->alloc = r.alloc;
}

static void bicl_raw_init(bicl_raw_set_t *s, bicl_alloc_t *alloc) {
    s->data  = NULL;
    s->count = 0u;
    s->cap   = 0u;
    s->alloc = bicl_resolve_alloc(alloc);
}

static void bicl_raw_destroy(bicl_raw_set_t *s) {
    if (s->data) {
        bicl_mem_free(s->alloc, s->data, s->cap * sizeof(bicl_interval_t));
    }
    s->data  = NULL;
    s->count = 0u;
    s->cap   = 0u;
}

static bicl_err_t bicl_raw_reserve(bicl_raw_set_t *s, size_t min_cap) {
    if (min_cap <= s->cap) return BICL_OK;
    size_t new_cap = (s->cap > 0u) ? s->cap : 8u;
    while (new_cap < min_cap) {
        if (new_cap > (SIZE_MAX / (2u * sizeof(bicl_interval_t)))) {
            new_cap = min_cap;
            break;
        }
        new_cap *= 2u;
    }
    bicl_interval_t *new_data = (bicl_interval_t *)bicl_mem_alloc(
        s->alloc, new_cap * sizeof(bicl_interval_t));
    if (!new_data) return BICL_ERR_OOM;

    if (s->count > 0u && s->data) {
        memcpy(new_data, s->data, s->count * sizeof(bicl_interval_t));
    }
    if (s->data) {
        bicl_mem_free(s->alloc, s->data, s->cap * sizeof(bicl_interval_t));
    }
    s->data = new_data;
    s->cap  = new_cap;
    return BICL_OK;
}

static bicl_err_t bicl_raw_splice(
    bicl_raw_set_t        *s,
    size_t                 first,
    size_t                 last,
    const bicl_interval_t *repl,
    size_t                 repl_count)
{
    size_t old_len   = last - first;
    size_t new_count = s->count - old_len + repl_count;
    bicl_err_t err   = bicl_raw_reserve(s, new_count);
    if (err != BICL_OK) return err;

    if (last < s->count && repl_count != old_len) {
        memmove(
            &s->data[first + repl_count],
            &s->data[last],
            (s->count - last) * sizeof(bicl_interval_t));
    }
    if (repl_count > 0u && repl) {
        memcpy(&s->data[first], repl, repl_count * sizeof(bicl_interval_t));
    }
    s->count = new_count;
    return BICL_OK;
}

static bicl_err_t bicl_raw_add(bicl_raw_set_t *s, bicl_interval_t iv, bicl_set_mode_t mode) {
    if (bicl_ival_is_empty(iv)) return BICL_OK;

    if (mode == BICL_SET_MODE_JOIN) {
        size_t first = bicl_bsearch_upper_ge(s->data, s->count, iv.lower);
        size_t last  = bicl_bsearch_lower_gt(s->data, s->count, iv.upper);
        bicl_interval_t merged = iv;
        if (first < last) {
            merged.lower = bicl_min_i64(iv.lower, s->data[first].lower);
            merged.upper = bicl_max_i64(iv.upper, s->data[last - 1u].upper);
        }
        return bicl_raw_splice(s, first, last, &merged, 1u);
    }

    if (mode == BICL_SET_MODE_SEPARATE) {
        size_t first = bicl_bsearch_upper_gt(s->data, s->count, iv.lower);
        size_t last  = bicl_bsearch_lower_ge(s->data, s->count, iv.upper);
        bicl_interval_t merged = iv;
        if (first < last) {
            merged.lower = bicl_min_i64(iv.lower, s->data[first].lower);
            merged.upper = bicl_max_i64(iv.upper, s->data[last - 1u].upper);
        }
        return bicl_raw_splice(s, first, last, &merged, 1u);
    }

    /* BICL_SET_MODE_SPLIT: preserve all existing and incoming boundaries */
    size_t first = bicl_bsearch_upper_gt(s->data, s->count, iv.lower);
    size_t last  = bicl_bsearch_lower_ge(s->data, s->count, iv.upper);
    if (first == last) {
        return bicl_raw_splice(s, first, first, &iv, 1u);
    }

    size_t max_pieces = 2u * (last - first) + 3u;
    bicl_interval_t stack_buf[32];
    bicl_interval_t *pieces = stack_buf;
    if (max_pieces > 32u) {
        pieces = (bicl_interval_t *)bicl_mem_alloc(
            s->alloc, max_pieces * sizeof(bicl_interval_t));
        if (!pieces) return BICL_ERR_OOM;
    }

    size_t pcount = 0u;
    if (s->data[first].lower < iv.lower) {
        pieces[pcount++] = bicl_ival_right_open(s->data[first].lower, iv.lower);
    }

    int64_t cur = iv.lower;
    for (size_t i = first; i < last; ++i) {
        int64_t ov_lo = bicl_max_i64(iv.lower, s->data[i].lower);
        int64_t ov_hi = bicl_min_i64(iv.upper, s->data[i].upper);
        if (cur < ov_lo) {
            pieces[pcount++] = bicl_ival_right_open(cur, ov_lo);
        }
        pieces[pcount++] = bicl_ival_right_open(ov_lo, ov_hi);
        cur = ov_hi;
    }
    if (cur < iv.upper) {
        pieces[pcount++] = bicl_ival_right_open(cur, iv.upper);
    }
    if (s->data[last - 1u].upper > iv.upper) {
        pieces[pcount++] = bicl_ival_right_open(iv.upper, s->data[last - 1u].upper);
    }

    bicl_err_t err = bicl_raw_splice(s, first, last, pieces, pcount);
    if (pieces != stack_buf) {
        bicl_mem_free(s->alloc, pieces, max_pieces * sizeof(bicl_interval_t));
    }
    return err;
}

static bicl_err_t bicl_raw_subtract(bicl_raw_set_t *s, bicl_interval_t iv) {
    if (bicl_ival_is_empty(iv) || s->count == 0u) return BICL_OK;

    size_t first = bicl_bsearch_upper_gt(s->data, s->count, iv.lower);
    size_t last  = bicl_bsearch_lower_ge(s->data, s->count, iv.upper);
    if (first == last) return BICL_OK;

    bicl_interval_t rem[2];
    size_t rcount = 0u;
    if (s->data[first].lower < iv.lower) {
        rem[rcount++] = bicl_ival_right_open(s->data[first].lower, iv.lower);
    }
    if (s->data[last - 1u].upper > iv.upper) {
        rem[rcount++] = bicl_ival_right_open(iv.upper, s->data[last - 1u].upper);
    }
    return bicl_raw_splice(s, first, last, rem, rcount);
}

static bool bicl_raw_contains_point(const bicl_interval_t *data, size_t count, int64_t x) {
    size_t idx = bicl_bsearch_upper_gt(data, count, x);
    return (idx < count) && (data[idx].lower <= x);
}

static bool bicl_raw_contains_interval(const bicl_interval_t *data, size_t count, bicl_interval_t iv) {
    if (bicl_ival_is_empty(iv)) return true;
    size_t idx = bicl_bsearch_upper_gt(data, count, iv.lower);
    if (idx >= count || data[idx].lower > iv.lower) return false;

    int64_t cur = data[idx].upper;
    while (cur < iv.upper) {
        idx++;
        if (idx >= count || data[idx].lower != cur) return false;
        cur = data[idx].upper;
    }
    return true;
}

static bool bicl_raw_intersects_interval(const bicl_interval_t *data, size_t count, bicl_interval_t iv) {
    if (bicl_ival_is_empty(iv)) return false;
    size_t idx = bicl_bsearch_upper_gt(data, count, iv.lower);
    return (idx < count) && (data[idx].lower < iv.upper);
}

static bicl_interval_slice_t bicl_raw_find_overlapping(
    const bicl_interval_t *data,
    size_t                 count,
    bicl_interval_t        query)
{
    bicl_interval_slice_t slice = { NULL, 0u, 0u };
    if (bicl_ival_is_empty(query) || count == 0u) return slice;

    size_t first = bicl_bsearch_upper_gt(data, count, query.lower);
    size_t last  = bicl_bsearch_lower_ge(data, count, query.upper);
    if (first >= last) return slice;

    slice.items       = &data[first];
    slice.count       = last - first;
    slice.first_index = first;
    return slice;
}

static uint64_t bicl_raw_cardinality(const bicl_interval_t *data, size_t count) {
    uint64_t total = 0u;
    for (size_t i = 0u; i < count; ++i) {
        total += bicl_ival_length(data[i]);
    }
    return total;
}

static bicl_interval_t bicl_raw_hull(const bicl_interval_t *data, size_t count) {
    if (count == 0u) return bicl_ival_empty();
    return bicl_ival_right_open(data[0].lower, data[count - 1u].upper);
}

static void bicl_emit_interval(
    bicl_interval_t *out,
    size_t          *out_count,
    bicl_interval_t  seg,
    bicl_set_mode_t  mode)
{
    if (bicl_ival_is_empty(seg)) return;
    if (mode == BICL_SET_MODE_JOIN && *out_count > 0u &&
        out[*out_count - 1u].upper == seg.lower)
    {
        out[*out_count - 1u].upper = seg.upper;
    } else {
        out[*out_count] = seg;
        (*out_count)++;
    }
}

static bicl_err_t bicl_raw_intersect_lists(
    bicl_raw_set_t        *s,
    const bicl_interval_t *other_data,
    size_t                 other_count,
    bicl_set_mode_t        mode)
{
    if (s->count == 0u || other_count == 0u) {
        s->count = 0u;
        return BICL_OK;
    }

    size_t max_out = s->count + other_count;
    bicl_interval_t *out = (bicl_interval_t *)bicl_mem_alloc(
        s->alloc, max_out * sizeof(bicl_interval_t));
    if (!out) return BICL_ERR_OOM;

    size_t out_count = 0u;
    size_t i = 0u;
    size_t j = 0u;
    while (i < s->count && j < other_count) {
        int64_t lo = bicl_max_i64(s->data[i].lower, other_data[j].lower);
        int64_t hi = bicl_min_i64(s->data[i].upper, other_data[j].upper);
        if (lo < hi) {
            bicl_emit_interval(out, &out_count, bicl_ival_right_open(lo, hi), mode);
        }
        if (s->data[i].upper < other_data[j].upper) {
            i++;
        } else if (other_data[j].upper < s->data[i].upper) {
            j++;
        } else {
            i++;
            j++;
        }
    }

    bicl_err_t err = bicl_raw_reserve(s, out_count);
    if (err == BICL_OK) {
        if (out_count > 0u) {
            memcpy(s->data, out, out_count * sizeof(bicl_interval_t));
        }
        s->count = out_count;
    }
    bicl_mem_free(s->alloc, out, max_out * sizeof(bicl_interval_t));
    return err;
}

static bicl_err_t bicl_raw_symdiff_lists(
    bicl_raw_set_t        *s,
    const bicl_interval_t *other_data,
    size_t                 other_count,
    bicl_set_mode_t        mode)
{
    if (other_count == 0u) return BICL_OK;

    size_t max_out = 2u * (s->count + other_count) + 2u;
    bicl_interval_t *out = (bicl_interval_t *)bicl_mem_alloc(
        s->alloc, max_out * sizeof(bicl_interval_t));
    if (!out) return BICL_ERR_OOM;

    size_t out_count = 0u;
    size_t i = 0u;
    size_t j = 0u;
    bool   have_a = (s->count > 0u);
    bool   have_b = (other_count > 0u);
    bicl_interval_t a = have_a ? s->data[0] : bicl_ival_empty();
    bicl_interval_t b = have_b ? other_data[0] : bicl_ival_empty();

    while (have_a || have_b) {
        if (!have_b) {
            bicl_emit_interval(out, &out_count, a, mode);
            i++;
            have_a = (i < s->count);
            if (have_a) a = s->data[i];
        } else if (!have_a) {
            bicl_emit_interval(out, &out_count, b, mode);
            j++;
            have_b = (j < other_count);
            if (have_b) b = other_data[j];
        } else if (a.upper <= b.lower) {
            bicl_emit_interval(out, &out_count, a, mode);
            i++;
            have_a = (i < s->count);
            if (have_a) a = s->data[i];
        } else if (b.upper <= a.lower) {
            bicl_emit_interval(out, &out_count, b, mode);
            j++;
            have_b = (j < other_count);
            if (have_b) b = other_data[j];
        } else {
            if (a.lower < b.lower) {
                bicl_emit_interval(out, &out_count, bicl_ival_right_open(a.lower, b.lower), mode);
                a.lower = b.lower;
            } else if (b.lower < a.lower) {
                bicl_emit_interval(out, &out_count, bicl_ival_right_open(b.lower, a.lower), mode);
                b.lower = a.lower;
            }
            int64_t common_end = bicl_min_i64(a.upper, b.upper);
            a.lower = common_end;
            b.lower = common_end;
            if (a.lower >= a.upper) {
                i++;
                have_a = (i < s->count);
                if (have_a) a = s->data[i];
            }
            if (b.lower >= b.upper) {
                j++;
                have_b = (j < other_count);
                if (have_b) b = other_data[j];
            }
        }
    }

    bicl_err_t err = bicl_raw_reserve(s, out_count);
    if (err == BICL_OK) {
        if (out_count > 0u) {
            memcpy(s->data, out, out_count * sizeof(bicl_interval_t));
        }
        s->count = out_count;
    }
    bicl_mem_free(s->alloc, out, max_out * sizeof(bicl_interval_t));
    return err;
}

static bool bicl_raw_exact_equal(
    const bicl_interval_t *a_data,
    size_t                 a_count,
    const bicl_interval_t *b_data,
    size_t                 b_count)
{
    if (a_count != b_count) return false;
    for (size_t i = 0u; i < a_count; ++i) {
        if (a_data[i].lower != b_data[i].lower || a_data[i].upper != b_data[i].upper) {
            return false;
        }
    }
    return true;
}

/* -------------------------------------------------------------------------
 * Views, Iterators, and Cross-Container Set Queries
 * ------------------------------------------------------------------------- */
BICL_API bicl_set_view_t bicl_view_iset(const bicl_interval_set_t *s) {
    bicl_set_view_t v = { s ? s->data : NULL, s ? s->count : 0u };
    return v;
}

BICL_API bicl_set_view_t bicl_view_sep_set(const bicl_separate_interval_set_t *s) {
    bicl_set_view_t v = { s ? s->data : NULL, s ? s->count : 0u };
    return v;
}

BICL_API bicl_set_view_t bicl_view_split_set(const bicl_split_interval_set_t *s) {
    bicl_set_view_t v = { s ? s->data : NULL, s ? s->count : 0u };
    return v;
}

BICL_API bicl_set_iter_t bicl_set_iter_begin(bicl_set_view_t view) {
    bicl_set_iter_t it = { view.data, view.count, 0u };
    return it;
}

BICL_API bool bicl_set_iter_next(bicl_set_iter_t *it, bicl_interval_t *out_iv) {
    if (!it || it->index >= it->count) return false;
    if (out_iv) *out_iv = it->data[it->index];
    it->index++;
    return true;
}

static bool bicl_next_coalesced_span(bicl_set_view_t v, size_t *idx, bicl_interval_t *out_span) {
    if (*idx >= v.count) return false;
    bicl_interval_t span = v.data[*idx];
    (*idx)++;
    while (*idx < v.count && v.data[*idx].lower == span.upper) {
        span.upper = v.data[*idx].upper;
        (*idx)++;
    }
    *out_span = span;
    return true;
}

BICL_API bool bicl_set_element_equal(bicl_set_view_t a, bicl_set_view_t b) {
    size_t ia = 0u;
    size_t ib = 0u;
    for (;;) {
        bicl_interval_t sa;
        bicl_interval_t sb;
        bool ha = bicl_next_coalesced_span(a, &ia, &sa);
        bool hb = bicl_next_coalesced_span(b, &ib, &sb);
        if (!ha && !hb) return true;
        if (ha != hb) return false;
        if (sa.lower != sb.lower || sa.upper != sb.upper) return false;
    }
}

BICL_API bool bicl_set_contains_set(bicl_set_view_t super_set, bicl_set_view_t sub_set) {
    size_t i_sub = 0u;
    bicl_interval_t sub_span;
    while (bicl_next_coalesced_span(sub_set, &i_sub, &sub_span)) {
        if (!bicl_raw_contains_interval(super_set.data, super_set.count, sub_span)) {
            return false;
        }
    }
    return true;
}

/* -------------------------------------------------------------------------
 * 2A. Joining Interval Set (bicl_interval_set_t)
 * ------------------------------------------------------------------------- */
BICL_API void bicl_iset_init(bicl_interval_set_t *s, bicl_alloc_t *alloc) {
    if (!s) return;
    bicl_raw_set_t r;
    bicl_raw_init(&r, alloc);
    bicl_from_raw_iset(s, r);
}

BICL_API void bicl_iset_destroy(bicl_interval_set_t *s) {
    if (!s) return;
    bicl_raw_set_t r = bicl_to_raw_iset(s);
    bicl_raw_destroy(&r);
    bicl_from_raw_iset(s, r);
}

BICL_API void bicl_iset_clear(bicl_interval_set_t *s) {
    if (s) s->count = 0u;
}

BICL_API bicl_err_t bicl_iset_add(bicl_interval_set_t *s, bicl_interval_t iv) {
    if (!s) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_iset(s);
    bicl_err_t err = bicl_raw_add(&r, iv, BICL_SET_MODE_JOIN);
    bicl_from_raw_iset(s, r);
    return err;
}

BICL_API bicl_err_t bicl_iset_subtract(bicl_interval_set_t *s, bicl_interval_t iv) {
    if (!s) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_iset(s);
    bicl_err_t err = bicl_raw_subtract(&r, iv);
    bicl_from_raw_iset(s, r);
    return err;
}

BICL_API bool bicl_iset_contains_point(const bicl_interval_set_t *s, int64_t x) {
    return s ? bicl_raw_contains_point(s->data, s->count, x) : false;
}

BICL_API bool bicl_iset_contains_interval(const bicl_interval_set_t *s, bicl_interval_t iv) {
    return s ? bicl_raw_contains_interval(s->data, s->count, iv) : bicl_ival_is_empty(iv);
}

BICL_API bool bicl_iset_intersects_interval(const bicl_interval_set_t *s, bicl_interval_t iv) {
    return s ? bicl_raw_intersects_interval(s->data, s->count, iv) : false;
}

BICL_API bicl_interval_slice_t bicl_iset_find_overlapping(
    const bicl_interval_set_t *s,
    bicl_interval_t            query)
{
    if (!s) {
        bicl_interval_slice_t empty = { NULL, 0u, 0u };
        return empty;
    }
    return bicl_raw_find_overlapping(s->data, s->count, query);
}

BICL_API size_t bicl_iset_iterative_size(const bicl_interval_set_t *s) {
    return s ? s->count : 0u;
}

BICL_API uint64_t bicl_iset_cardinality(const bicl_interval_set_t *s) {
    return s ? bicl_raw_cardinality(s->data, s->count) : 0u;
}

BICL_API bicl_interval_t bicl_iset_hull(const bicl_interval_set_t *s) {
    return s ? bicl_raw_hull(s->data, s->count) : bicl_ival_empty();
}

BICL_API bicl_err_t bicl_iset_intersect_with(
    bicl_interval_set_t       *s,
    const bicl_interval_set_t *other)
{
    if (!s || !other) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_iset(s);
    bicl_err_t err = bicl_raw_intersect_lists(&r, other->data, other->count, BICL_SET_MODE_JOIN);
    bicl_from_raw_iset(s, r);
    return err;
}

BICL_API bicl_err_t bicl_iset_intersect_interval(bicl_interval_set_t *s, bicl_interval_t iv) {
    if (!s) return BICL_ERR_INVALID_ARG;
    if (bicl_ival_is_empty(iv)) {
        s->count = 0u;
        return BICL_OK;
    }
    bicl_raw_set_t r = bicl_to_raw_iset(s);
    bicl_err_t err = bicl_raw_intersect_lists(&r, &iv, 1u, BICL_SET_MODE_JOIN);
    bicl_from_raw_iset(s, r);
    return err;
}

BICL_API bicl_err_t bicl_iset_symmetric_difference(
    bicl_interval_set_t       *s,
    const bicl_interval_set_t *other)
{
    if (!s || !other) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_iset(s);
    bicl_err_t err = bicl_raw_symdiff_lists(&r, other->data, other->count, BICL_SET_MODE_JOIN);
    bicl_from_raw_iset(s, r);
    return err;
}

BICL_API bicl_err_t bicl_iset_flip_interval(bicl_interval_set_t *s, bicl_interval_t iv) {
    if (!s) return BICL_ERR_INVALID_ARG;
    if (bicl_ival_is_empty(iv)) return BICL_OK;
    bicl_raw_set_t r = bicl_to_raw_iset(s);
    bicl_err_t err = bicl_raw_symdiff_lists(&r, &iv, 1u, BICL_SET_MODE_JOIN);
    bicl_from_raw_iset(s, r);
    return err;
}

BICL_API bool bicl_iset_equal(const bicl_interval_set_t *a, const bicl_interval_set_t *b) {
    if (!a || !b) return a == b;
    return bicl_raw_exact_equal(a->data, a->count, b->data, b->count);
}

BICL_API bicl_interval_t bicl_iset_at(const bicl_interval_set_t *s, size_t idx) {
    if (!s || idx >= s->count) return bicl_ival_empty();
    return s->data[idx];
}

/* -------------------------------------------------------------------------
 * 2B. Separate Interval Set (bicl_separate_interval_set_t)
 * ------------------------------------------------------------------------- */
BICL_API void bicl_sep_set_init(bicl_separate_interval_set_t *s, bicl_alloc_t *alloc) {
    if (!s) return;
    bicl_raw_set_t r;
    bicl_raw_init(&r, alloc);
    bicl_from_raw_sep(s, r);
}

BICL_API void bicl_sep_set_destroy(bicl_separate_interval_set_t *s) {
    if (!s) return;
    bicl_raw_set_t r = bicl_to_raw_sep(s);
    bicl_raw_destroy(&r);
    bicl_from_raw_sep(s, r);
}

BICL_API void bicl_sep_set_clear(bicl_separate_interval_set_t *s) {
    if (s) s->count = 0u;
}

BICL_API bicl_err_t bicl_sep_set_add(bicl_separate_interval_set_t *s, bicl_interval_t iv) {
    if (!s) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_sep(s);
    bicl_err_t err = bicl_raw_add(&r, iv, BICL_SET_MODE_SEPARATE);
    bicl_from_raw_sep(s, r);
    return err;
}

BICL_API bicl_err_t bicl_sep_set_subtract(bicl_separate_interval_set_t *s, bicl_interval_t iv) {
    if (!s) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_sep(s);
    bicl_err_t err = bicl_raw_subtract(&r, iv);
    bicl_from_raw_sep(s, r);
    return err;
}

BICL_API bool bicl_sep_set_contains_point(const bicl_separate_interval_set_t *s, int64_t x) {
    return s ? bicl_raw_contains_point(s->data, s->count, x) : false;
}

BICL_API bool bicl_sep_set_contains_interval(
    const bicl_separate_interval_set_t *s,
    bicl_interval_t                     iv)
{
    return s ? bicl_raw_contains_interval(s->data, s->count, iv) : bicl_ival_is_empty(iv);
}

BICL_API bool bicl_sep_set_intersects_interval(
    const bicl_separate_interval_set_t *s,
    bicl_interval_t                     iv)
{
    return s ? bicl_raw_intersects_interval(s->data, s->count, iv) : false;
}

BICL_API bicl_interval_slice_t bicl_sep_set_find_overlapping(
    const bicl_separate_interval_set_t *s,
    bicl_interval_t                     query)
{
    if (!s) {
        bicl_interval_slice_t empty = { NULL, 0u, 0u };
        return empty;
    }
    return bicl_raw_find_overlapping(s->data, s->count, query);
}

BICL_API size_t bicl_sep_set_iterative_size(const bicl_separate_interval_set_t *s) {
    return s ? s->count : 0u;
}

BICL_API uint64_t bicl_sep_set_cardinality(const bicl_separate_interval_set_t *s) {
    return s ? bicl_raw_cardinality(s->data, s->count) : 0u;
}

BICL_API bicl_interval_t bicl_sep_set_hull(const bicl_separate_interval_set_t *s) {
    return s ? bicl_raw_hull(s->data, s->count) : bicl_ival_empty();
}

BICL_API bicl_err_t bicl_sep_set_intersect_with(
    bicl_separate_interval_set_t       *s,
    const bicl_separate_interval_set_t *other)
{
    if (!s || !other) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_sep(s);
    bicl_err_t err = bicl_raw_intersect_lists(&r, other->data, other->count, BICL_SET_MODE_SEPARATE);
    bicl_from_raw_sep(s, r);
    return err;
}

BICL_API bicl_err_t bicl_sep_set_intersect_interval(
    bicl_separate_interval_set_t *s,
    bicl_interval_t               iv)
{
    if (!s) return BICL_ERR_INVALID_ARG;
    if (bicl_ival_is_empty(iv)) {
        s->count = 0u;
        return BICL_OK;
    }
    bicl_raw_set_t r = bicl_to_raw_sep(s);
    bicl_err_t err = bicl_raw_intersect_lists(&r, &iv, 1u, BICL_SET_MODE_SEPARATE);
    bicl_from_raw_sep(s, r);
    return err;
}

BICL_API bicl_err_t bicl_sep_set_symmetric_difference(
    bicl_separate_interval_set_t       *s,
    const bicl_separate_interval_set_t *other)
{
    if (!s || !other) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_sep(s);
    bicl_err_t err = bicl_raw_symdiff_lists(&r, other->data, other->count, BICL_SET_MODE_SEPARATE);
    bicl_from_raw_sep(s, r);
    return err;
}

BICL_API bicl_err_t bicl_sep_set_flip_interval(
    bicl_separate_interval_set_t *s,
    bicl_interval_t               iv)
{
    if (!s) return BICL_ERR_INVALID_ARG;
    if (bicl_ival_is_empty(iv)) return BICL_OK;
    bicl_raw_set_t r = bicl_to_raw_sep(s);
    bicl_err_t err = bicl_raw_symdiff_lists(&r, &iv, 1u, BICL_SET_MODE_SEPARATE);
    bicl_from_raw_sep(s, r);
    return err;
}

BICL_API bool bicl_sep_set_equal(
    const bicl_separate_interval_set_t *a,
    const bicl_separate_interval_set_t *b)
{
    if (!a || !b) return a == b;
    return bicl_raw_exact_equal(a->data, a->count, b->data, b->count);
}

BICL_API bicl_interval_t bicl_sep_set_at(const bicl_separate_interval_set_t *s, size_t idx) {
    if (!s || idx >= s->count) return bicl_ival_empty();
    return s->data[idx];
}

/* -------------------------------------------------------------------------
 * 2C. Split Interval Set (bicl_split_interval_set_t)
 * ------------------------------------------------------------------------- */
BICL_API void bicl_split_set_init(bicl_split_interval_set_t *s, bicl_alloc_t *alloc) {
    if (!s) return;
    bicl_raw_set_t r;
    bicl_raw_init(&r, alloc);
    bicl_from_raw_split(s, r);
}

BICL_API void bicl_split_set_destroy(bicl_split_interval_set_t *s) {
    if (!s) return;
    bicl_raw_set_t r = bicl_to_raw_split(s);
    bicl_raw_destroy(&r);
    bicl_from_raw_split(s, r);
}

BICL_API void bicl_split_set_clear(bicl_split_interval_set_t *s) {
    if (s) s->count = 0u;
}

BICL_API bicl_err_t bicl_split_set_add(bicl_split_interval_set_t *s, bicl_interval_t iv) {
    if (!s) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_split(s);
    bicl_err_t err = bicl_raw_add(&r, iv, BICL_SET_MODE_SPLIT);
    bicl_from_raw_split(s, r);
    return err;
}

BICL_API bicl_err_t bicl_split_set_subtract(bicl_split_interval_set_t *s, bicl_interval_t iv) {
    if (!s) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_split(s);
    bicl_err_t err = bicl_raw_subtract(&r, iv);
    bicl_from_raw_split(s, r);
    return err;
}

BICL_API bool bicl_split_set_contains_point(const bicl_split_interval_set_t *s, int64_t x) {
    return s ? bicl_raw_contains_point(s->data, s->count, x) : false;
}

BICL_API bool bicl_split_set_contains_interval(
    const bicl_split_interval_set_t *s,
    bicl_interval_t                  iv)
{
    return s ? bicl_raw_contains_interval(s->data, s->count, iv) : bicl_ival_is_empty(iv);
}

BICL_API bool bicl_split_set_intersects_interval(
    const bicl_split_interval_set_t *s,
    bicl_interval_t                  iv)
{
    return s ? bicl_raw_intersects_interval(s->data, s->count, iv) : false;
}

BICL_API bicl_interval_slice_t bicl_split_set_find_overlapping(
    const bicl_split_interval_set_t *s,
    bicl_interval_t                  query)
{
    if (!s) {
        bicl_interval_slice_t empty = { NULL, 0u, 0u };
        return empty;
    }
    return bicl_raw_find_overlapping(s->data, s->count, query);
}

BICL_API size_t bicl_split_set_iterative_size(const bicl_split_interval_set_t *s) {
    return s ? s->count : 0u;
}

BICL_API uint64_t bicl_split_set_cardinality(const bicl_split_interval_set_t *s) {
    return s ? bicl_raw_cardinality(s->data, s->count) : 0u;
}

BICL_API bicl_interval_t bicl_split_set_hull(const bicl_split_interval_set_t *s) {
    return s ? bicl_raw_hull(s->data, s->count) : bicl_ival_empty();
}

BICL_API bicl_err_t bicl_split_set_intersect_with(
    bicl_split_interval_set_t       *s,
    const bicl_split_interval_set_t *other)
{
    if (!s || !other) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_split(s);
    bicl_err_t err = bicl_raw_intersect_lists(&r, other->data, other->count, BICL_SET_MODE_SPLIT);
    bicl_from_raw_split(s, r);
    return err;
}

BICL_API bicl_err_t bicl_split_set_intersect_interval(
    bicl_split_interval_set_t *s,
    bicl_interval_t            iv)
{
    if (!s) return BICL_ERR_INVALID_ARG;
    if (bicl_ival_is_empty(iv)) {
        s->count = 0u;
        return BICL_OK;
    }
    bicl_raw_set_t r = bicl_to_raw_split(s);
    bicl_err_t err = bicl_raw_intersect_lists(&r, &iv, 1u, BICL_SET_MODE_SPLIT);
    bicl_from_raw_split(s, r);
    return err;
}

BICL_API bicl_err_t bicl_split_set_symmetric_difference(
    bicl_split_interval_set_t       *s,
    const bicl_split_interval_set_t *other)
{
    if (!s || !other) return BICL_ERR_INVALID_ARG;
    bicl_raw_set_t r = bicl_to_raw_split(s);
    bicl_err_t err = bicl_raw_symdiff_lists(&r, other->data, other->count, BICL_SET_MODE_SPLIT);
    bicl_from_raw_split(s, r);
    return err;
}

BICL_API bicl_err_t bicl_split_set_flip_interval(
    bicl_split_interval_set_t *s,
    bicl_interval_t            iv)
{
    if (!s) return BICL_ERR_INVALID_ARG;
    if (bicl_ival_is_empty(iv)) return BICL_OK;
    bicl_raw_set_t r = bicl_to_raw_split(s);
    bicl_err_t err = bicl_raw_symdiff_lists(&r, &iv, 1u, BICL_SET_MODE_SPLIT);
    bicl_from_raw_split(s, r);
    return err;
}

BICL_API bool bicl_split_set_equal(
    const bicl_split_interval_set_t *a,
    const bicl_split_interval_set_t *b)
{
    if (!a || !b) return a == b;
    return bicl_raw_exact_equal(a->data, a->count, b->data, b->count);
}

BICL_API bicl_interval_t bicl_split_set_at(const bicl_split_interval_set_t *s, size_t idx) {
    if (!s || idx >= s->count) return bicl_ival_empty();
    return s->data[idx];
}
