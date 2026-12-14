/*
 * balgo_sequence.c - Sequence, partition, gather, palindrome & permutation algorithms
 *
 * Mirrors Boost.Algorithm:
 *   - boost/algorithm/cxx11/{all_of,any_of,none_of,one_of,find_if_not,is_sorted,
 *     is_partitioned,partition_point,partition_copy,copy_if,copy_n,iota,is_permutation}.hpp
 *   - boost/algorithm/cxx14/{equal,mismatch,is_permutation}.hpp
 *   - boost/algorithm/{find_not,find_backward,is_partitioned_until,gather,
 *     is_palindrome,apply_permutation,minmax_element}.hpp
 */

#include "balgo_internal.h"

/* -------------------------------------------------------------------------
 * 1. Quantifiers: all_of, any_of, none_of, one_of (+ _equal)
 * ------------------------------------------------------------------------- */
BALGO_API bool balgo_all_of(const void *base, size_t count, size_t elem_size, balgo_pred_fn pred, void *ctx) {
    if (count == 0) return true;
    if (!base || elem_size == 0 || !pred) return false;
    for (size_t i = 0; i < count; ++i) {
        if (!pred(ba_cptr(base, i, elem_size), ctx)) return false;
    }
    return true;
}

BALGO_API bool balgo_any_of(const void *base, size_t count, size_t elem_size, balgo_pred_fn pred, void *ctx) {
    if (count == 0 || !base || elem_size == 0 || !pred) return false;
    for (size_t i = 0; i < count; ++i) {
        if (pred(ba_cptr(base, i, elem_size), ctx)) return true;
    }
    return false;
}

BALGO_API bool balgo_none_of(const void *base, size_t count, size_t elem_size, balgo_pred_fn pred, void *ctx) {
    return !balgo_any_of(base, count, elem_size, pred, ctx);
}

BALGO_API bool balgo_one_of(const void *base, size_t count, size_t elem_size, balgo_pred_fn pred, void *ctx) {
    if (count == 0 || !base || elem_size == 0 || !pred) return false;
    size_t hits = 0;
    for (size_t i = 0; i < count; ++i) {
        if (pred(ba_cptr(base, i, elem_size), ctx)) {
            if (++hits > 1u) return false;
        }
    }
    return hits == 1u;
}

BALGO_API bool balgo_all_of_equal(const void *base, size_t count, size_t elem_size, const void *val, balgo_eq_fn eq, void *ctx) {
    if (count == 0) return true;
    if (!base || !val || elem_size == 0) return false;
    for (size_t i = 0; i < count; ++i) {
        if (!ba_elem_eq(ba_cptr(base, i, elem_size), val, elem_size, eq, ctx)) return false;
    }
    return true;
}

BALGO_API bool balgo_any_of_equal(const void *base, size_t count, size_t elem_size, const void *val, balgo_eq_fn eq, void *ctx) {
    if (count == 0 || !base || !val || elem_size == 0) return false;
    for (size_t i = 0; i < count; ++i) {
        if (ba_elem_eq(ba_cptr(base, i, elem_size), val, elem_size, eq, ctx)) return true;
    }
    return false;
}

BALGO_API bool balgo_none_of_equal(const void *base, size_t count, size_t elem_size, const void *val, balgo_eq_fn eq, void *ctx) {
    return !balgo_any_of_equal(base, count, elem_size, val, eq, ctx);
}

BALGO_API bool balgo_one_of_equal(const void *base, size_t count, size_t elem_size, const void *val, balgo_eq_fn eq, void *ctx) {
    if (count == 0 || !base || !val || elem_size == 0) return false;
    size_t hits = 0;
    for (size_t i = 0; i < count; ++i) {
        if (ba_elem_eq(ba_cptr(base, i, elem_size), val, elem_size, eq, ctx)) {
            if (++hits > 1u) return false;
        }
    }
    return hits == 1u;
}

/* -------------------------------------------------------------------------
 * 2. Find Extensions: find_if_not, find_not, find_backward family
 * ------------------------------------------------------------------------- */
BALGO_API size_t balgo_find_if_not(const void *base, size_t count, size_t elem_size, balgo_pred_fn pred, void *ctx) {
    if (!base || count == 0 || elem_size == 0 || !pred) return count;
    for (size_t i = 0; i < count; ++i) {
        if (!pred(ba_cptr(base, i, elem_size), ctx)) return i;
    }
    return count;
}

BALGO_API size_t balgo_find_not(const void *base, size_t count, size_t elem_size, const void *val, balgo_eq_fn eq, void *ctx) {
    if (!base || !val || count == 0 || elem_size == 0) return count;
    for (size_t i = 0; i < count; ++i) {
        if (!ba_elem_eq(ba_cptr(base, i, elem_size), val, elem_size, eq, ctx)) return i;
    }
    return count;
}

BALGO_API size_t balgo_find_backward(const void *base, size_t count, size_t elem_size, const void *val, balgo_eq_fn eq, void *ctx) {
    if (!base || !val || count == 0 || elem_size == 0) return count;
    for (size_t i = count; i > 0; --i) {
        if (ba_elem_eq(ba_cptr(base, i - 1u, elem_size), val, elem_size, eq, ctx)) return i - 1u;
    }
    return count;
}

BALGO_API size_t balgo_find_if_backward(const void *base, size_t count, size_t elem_size, balgo_pred_fn pred, void *ctx) {
    if (!base || count == 0 || elem_size == 0 || !pred) return count;
    for (size_t i = count; i > 0; --i) {
        if (pred(ba_cptr(base, i - 1u, elem_size), ctx)) return i - 1u;
    }
    return count;
}

BALGO_API size_t balgo_find_not_backward(const void *base, size_t count, size_t elem_size, const void *val, balgo_eq_fn eq, void *ctx) {
    if (!base || !val || count == 0 || elem_size == 0) return count;
    for (size_t i = count; i > 0; --i) {
        if (!ba_elem_eq(ba_cptr(base, i - 1u, elem_size), val, elem_size, eq, ctx)) return i - 1u;
    }
    return count;
}

BALGO_API size_t balgo_find_if_not_backward(const void *base, size_t count, size_t elem_size, balgo_pred_fn pred, void *ctx) {
    if (!base || count == 0 || elem_size == 0 || !pred) return count;
    for (size_t i = count; i > 0; --i) {
        if (!pred(ba_cptr(base, i - 1u, elem_size), ctx)) return i - 1u;
    }
    return count;
}

/* -------------------------------------------------------------------------
 * 3. Sorting & Monotonicity Checks
 * ------------------------------------------------------------------------- */
BALGO_API size_t balgo_is_sorted_until(const void *base, size_t count, size_t elem_size, balgo_cmp_fn cmp, void *ctx) {
    if (count < 2u || !base || elem_size == 0 || !cmp) return count;
    for (size_t i = 1u; i < count; ++i) {
        if (cmp(ba_cptr(base, i, elem_size), ba_cptr(base, i - 1u, elem_size), ctx) < 0) {
            return i;
        }
    }
    return count;
}

BALGO_API bool balgo_is_sorted(const void *base, size_t count, size_t elem_size, balgo_cmp_fn cmp, void *ctx) {
    return balgo_is_sorted_until(base, count, elem_size, cmp, ctx) == count;
}

BALGO_API bool balgo_is_increasing(const void *base, size_t count, size_t elem_size, balgo_cmp_fn cmp, void *ctx) {
    return balgo_is_sorted(base, count, elem_size, cmp, ctx);
}

BALGO_API bool balgo_is_decreasing(const void *base, size_t count, size_t elem_size, balgo_cmp_fn cmp, void *ctx) {
    if (count < 2u) return true;
    if (!base || elem_size == 0 || !cmp) return false;
    for (size_t i = 1u; i < count; ++i) {
        if (cmp(ba_cptr(base, i - 1u, elem_size), ba_cptr(base, i, elem_size), ctx) < 0) {
            return false;
        }
    }
    return true;
}

BALGO_API bool balgo_is_strictly_increasing(const void *base, size_t count, size_t elem_size, balgo_cmp_fn cmp, void *ctx) {
    if (count < 2u) return true;
    if (!base || elem_size == 0 || !cmp) return false;
    for (size_t i = 1u; i < count; ++i) {
        if (cmp(ba_cptr(base, i - 1u, elem_size), ba_cptr(base, i, elem_size), ctx) >= 0) {
            return false;
        }
    }
    return true;
}

BALGO_API bool balgo_is_strictly_decreasing(const void *base, size_t count, size_t elem_size, balgo_cmp_fn cmp, void *ctx) {
    if (count < 2u) return true;
    if (!base || elem_size == 0 || !cmp) return false;
    for (size_t i = 1u; i < count; ++i) {
        if (cmp(ba_cptr(base, i, elem_size), ba_cptr(base, i - 1u, elem_size), ctx) >= 0) {
            return false;
        }
    }
    return true;
}

/* -------------------------------------------------------------------------
 * 4. Partitioning, Gathering, Copy & Iota
 * ------------------------------------------------------------------------- */
BALGO_API size_t balgo_is_partitioned_until(const void *base, size_t count, size_t elem_size, balgo_pred_fn pred, void *ctx) {
    if (count == 0 || !base || elem_size == 0 || !pred) return count;
    size_t i = 0;
    while (i < count && pred(ba_cptr(base, i, elem_size), ctx)) {
        i++;
    }
    while (i < count) {
        if (pred(ba_cptr(base, i, elem_size), ctx)) return i;
        i++;
    }
    return count;
}

BALGO_API bool balgo_is_partitioned(const void *base, size_t count, size_t elem_size, balgo_pred_fn pred, void *ctx) {
    return balgo_is_partitioned_until(base, count, elem_size, pred, ctx) == count;
}

BALGO_API size_t balgo_partition_point(const void *base, size_t count, size_t elem_size, balgo_pred_fn pred, void *ctx) {
    if (count == 0 || !base || elem_size == 0 || !pred) return 0;
    size_t lo = 0;
    size_t hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        if (pred(ba_cptr(base, mid, elem_size), ctx)) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return lo;
}

BALGO_API void balgo_partition_copy(
    const void *base, size_t count, size_t elem_size,
    balgo_pred_fn pred, void *ctx,
    void *out_true, size_t *out_true_count,
    void *out_false, size_t *out_false_count)
{
    size_t tc = 0, fc = 0;
    if (base && elem_size > 0 && pred) {
        for (size_t i = 0; i < count; ++i) {
            const void *el = ba_cptr(base, i, elem_size);
            if (pred(el, ctx)) {
                if (out_true) memcpy(ba_ptr(out_true, tc, elem_size), el, elem_size);
                tc++;
            } else {
                if (out_false) memcpy(ba_ptr(out_false, fc, elem_size), el, elem_size);
                fc++;
            }
        }
    }
    if (out_true_count) *out_true_count = tc;
    if (out_false_count) *out_false_count = fc;
}

static void ba_reverse_range(void *base, size_t lo, size_t hi, size_t elem_size) {
    while (lo + 1u < hi) {
        ba_swap_bytes(ba_ptr(base, lo, elem_size), ba_ptr(base, hi - 1u, elem_size), elem_size);
        lo++;
        hi--;
    }
}

static void ba_rotate_range(void *base, size_t lo, size_t mid, size_t hi, size_t elem_size) {
    if (lo == mid || mid == hi) return;
    ba_reverse_range(base, lo, mid, elem_size);
    ba_reverse_range(base, mid, hi, elem_size);
    ba_reverse_range(base, lo, hi, elem_size);
}

static size_t ba_stable_partition_inplace(
    void *base, size_t lo, size_t hi, size_t elem_size,
    balgo_pred_fn pred, bool invert_pred, void *ctx)
{
    size_t len = hi - lo;
    if (len == 0) return lo;
    if (len == 1u) {
        bool ok = pred(ba_cptr(base, lo, elem_size), ctx);
        if (invert_pred) ok = !ok;
        return ok ? (lo + 1u) : lo;
    }
    size_t mid = lo + len / 2u;
    size_t left_split  = ba_stable_partition_inplace(base, lo, mid, elem_size, pred, invert_pred, ctx);
    size_t right_split = ba_stable_partition_inplace(base, mid, hi, elem_size, pred, invert_pred, ctx);
    ba_rotate_range(base, left_split, mid, right_split, elem_size);
    return left_split + (right_split - mid);
}

static size_t ba_stable_partition_ex(
    void *base, size_t count, size_t elem_size,
    balgo_pred_fn pred, bool invert_pred, void *ctx)
{
    if (!base || count == 0 || elem_size == 0 || !pred) return 0;

    unsigned char *buf = (unsigned char *)malloc(count * elem_size);
    if (!buf) {
        return ba_stable_partition_inplace(base, 0, count, elem_size, pred, invert_pred, ctx);
    }

    size_t true_cnt = 0;
    size_t false_cnt = 0;
    for (size_t i = 0; i < count; ++i) {
        const void *el = ba_cptr(base, i, elem_size);
        bool ok = pred(el, ctx);
        if (invert_pred) ok = !ok;
        if (ok) {
            if (true_cnt != i) {
                memcpy(ba_ptr(base, true_cnt, elem_size), el, elem_size);
            }
            true_cnt++;
        } else {
            memcpy(buf + false_cnt * elem_size, el, elem_size);
            false_cnt++;
        }
    }
    if (false_cnt > 0) {
        memcpy(ba_ptr(base, true_cnt, elem_size), buf, false_cnt * elem_size);
    }
    free(buf);
    return true_cnt;
}

BALGO_API size_t balgo_stable_partition(void *base, size_t count, size_t elem_size, balgo_pred_fn pred, void *ctx) {
    return ba_stable_partition_ex(base, count, elem_size, pred, false, ctx);
}

BALGO_API balgo_index_range_t balgo_gather(
    void *base, size_t count, size_t pivot_idx, size_t elem_size,
    balgo_pred_fn pred, void *ctx)
{
    if (pivot_idx > count) pivot_idx = count;
    balgo_index_range_t res = { pivot_idx, pivot_idx };
    if (!base || count == 0 || elem_size == 0 || !pred) return res;

    res.first = ba_stable_partition_ex(base, pivot_idx, elem_size, pred, true, ctx);
    size_t right_true = ba_stable_partition_ex(
        ba_ptr(base, pivot_idx, elem_size), count - pivot_idx, elem_size, pred, false, ctx);
    res.second = pivot_idx + right_true;
    return res;
}

BALGO_API size_t balgo_copy_n(const void *src, size_t n, size_t elem_size, void *dst) {
    if (!src || !dst || n == 0 || elem_size == 0) return 0;
    memmove(dst, src, n * elem_size);
    return n;
}

BALGO_API size_t balgo_copy_if(const void *src, size_t count, size_t elem_size, void *dst, balgo_pred_fn pred, void *ctx) {
    if (!src || !dst || count == 0 || elem_size == 0 || !pred) return 0;
    size_t out = 0;
    for (size_t i = 0; i < count; ++i) {
        const void *el = ba_cptr(src, i, elem_size);
        if (pred(el, ctx)) {
            memcpy(ba_ptr(dst, out++, elem_size), el, elem_size);
        }
    }
    return out;
}

BALGO_API size_t balgo_copy_while(
    const void *src, size_t count, size_t elem_size, void *dst,
    balgo_pred_fn pred, void *ctx, size_t *out_src_consumed)
{
    size_t i = 0;
    if (src && dst && elem_size > 0 && pred) {
        while (i < count) {
            const void *el = ba_cptr(src, i, elem_size);
            if (!pred(el, ctx)) break;
            memcpy(ba_ptr(dst, i, elem_size), el, elem_size);
            i++;
        }
    }
    if (out_src_consumed) *out_src_consumed = i;
    return i;
}

BALGO_API size_t balgo_copy_until(
    const void *src, size_t count, size_t elem_size, void *dst,
    balgo_pred_fn pred, void *ctx, size_t *out_src_consumed)
{
    size_t i = 0;
    if (src && dst && elem_size > 0 && pred) {
        while (i < count) {
            const void *el = ba_cptr(src, i, elem_size);
            if (pred(el, ctx)) break;
            memcpy(ba_ptr(dst, i, elem_size), el, elem_size);
            i++;
        }
    }
    if (out_src_consumed) *out_src_consumed = i;
    return i;
}

BALGO_API void balgo_iota_i32(int32_t *base, size_t count, int32_t start_val) {
    if (!base) return;
    for (size_t i = 0; i < count; ++i) base[i] = start_val + (int32_t)i;
}

BALGO_API void balgo_iota_i64(int64_t *base, size_t count, int64_t start_val) {
    if (!base) return;
    for (size_t i = 0; i < count; ++i) base[i] = start_val + (int64_t)i;
}

BALGO_API void balgo_iota_f64(double *base, size_t count, double start_val) {
    if (!base) return;
    for (size_t i = 0; i < count; ++i) base[i] = start_val + (double)i;
}

/* -------------------------------------------------------------------------
 * 5. Dual-Range Comparisons, Palindromes, Permutations & MinMax
 * ------------------------------------------------------------------------- */
BALGO_API bool balgo_equal(
    const void *base1, size_t count1,
    const void *base2, size_t count2,
    size_t elem_size, balgo_eq_fn eq, void *ctx)
{
    if (count1 != count2) return false;
    if (count1 == 0) return true;
    if (!base1 || !base2 || elem_size == 0) return false;
    if (!eq) {
        return memcmp(base1, base2, count1 * elem_size) == 0;
    }
    for (size_t i = 0; i < count1; ++i) {
        if (!eq(ba_cptr(base1, i, elem_size), ba_cptr(base2, i, elem_size), ctx)) {
            return false;
        }
    }
    return true;
}

BALGO_API balgo_index_range_t balgo_mismatch(
    const void *base1, size_t count1,
    const void *base2, size_t count2,
    size_t elem_size, balgo_eq_fn eq, void *ctx)
{
    size_t n = (count1 < count2) ? count1 : count2;
    size_t i = 0;
    if (base1 && base2 && elem_size > 0) {
        for (; i < n; ++i) {
            if (!ba_elem_eq(ba_cptr(base1, i, elem_size), ba_cptr(base2, i, elem_size), elem_size, eq, ctx)) {
                break;
            }
        }
    }
    balgo_index_range_t res = { i, i };
    return res;
}

BALGO_API bool balgo_is_permutation(
    const void *base1, size_t count1,
    const void *base2, size_t count2,
    size_t elem_size, balgo_eq_fn eq, void *ctx)
{
    if (count1 != count2) return false;
    if (count1 == 0) return true;
    if (!base1 || !base2 || elem_size == 0) return false;

    /* Skip common prefix (exact Boost / STL optimization) */
    balgo_index_range_t mm = balgo_mismatch(base1, count1, base2, count2, elem_size, eq, ctx);
    size_t start = mm.first;
    if (start == count1) return true;

    for (size_t i = start; i < count1; ++i) {
        const void *el = ba_cptr(base1, i, elem_size);
        /* Skip if `el` already appeared in base1[start..i-1] */
        bool seen = false;
        for (size_t k = start; k < i; ++k) {
            if (ba_elem_eq(el, ba_cptr(base1, k, elem_size), elem_size, eq, ctx)) {
                seen = true;
                break;
            }
        }
        if (seen) continue;

        /* Count occurrences in base2[start..count2-1] */
        size_t c2 = 0;
        for (size_t j = start; j < count2; ++j) {
            if (ba_elem_eq(el, ba_cptr(base2, j, elem_size), elem_size, eq, ctx)) c2++;
        }
        if (c2 == 0) return false;

        /* Count occurrences in base1[i..count1-1] */
        size_t c1 = 1u;
        for (size_t j = i + 1u; j < count1; ++j) {
            if (ba_elem_eq(el, ba_cptr(base1, j, elem_size), elem_size, eq, ctx)) c1++;
        }
        if (c1 != c2) return false;
    }
    return true;
}

BALGO_API bool balgo_is_palindrome(const void *base, size_t count, size_t elem_size, balgo_eq_fn eq, void *ctx) {
    if (count < 2u) return true;
    if (!base || elem_size == 0) return false;
    size_t lo = 0;
    size_t hi = count - 1u;
    while (lo < hi) {
        if (!ba_elem_eq(ba_cptr(base, lo, elem_size), ba_cptr(base, hi, elem_size), elem_size, eq, ctx)) {
            return false;
        }
        lo++;
        hi--;
    }
    return true;
}

BALGO_API bool balgo_is_palindrome_str_n(const char *str, size_t len) {
    if (len < 2u) return true;
    if (!str) return false;
    return balgo_is_palindrome(str, len, 1u, NULL, NULL);
}

BALGO_API bool balgo_is_palindrome_str(const char *str) {
    if (!str) return false;
    return balgo_is_palindrome_str_n(str, strlen(str));
}

BALGO_API balgo_status_t balgo_apply_permutation_in_place(
    void *items, size_t *indices, size_t count, size_t elem_size)
{
    if (count == 0) return BALGO_OK;
    if (!items || !indices || elem_size == 0) return BALGO_ERR_INVALID_ARG;

    for (size_t i = 0; i < count; ++i) {
        if (indices[i] >= count) return BALGO_ERR_BAD_PERMUTATION;
    }

    for (size_t i = 0; i < count; ++i) {
        size_t current = i;
        while (i != indices[current]) {
            size_t next = indices[current];
            if (next >= count || next == current || next < i) {
                return BALGO_ERR_BAD_PERMUTATION;
            }
            ba_swap_bytes(ba_ptr(items, current, elem_size), ba_ptr(items, next, elem_size), elem_size);
            indices[current] = current;
            current = next;
        }
        indices[current] = current;
    }
    return BALGO_OK;
}

BALGO_API balgo_status_t balgo_apply_permutation(
    void *items, const size_t *indices, size_t count, size_t elem_size)
{
    if (count == 0) return BALGO_OK;
    if (!items || !indices || elem_size == 0) return BALGO_ERR_INVALID_ARG;
    size_t *copy = (size_t *)malloc(count * sizeof(size_t));
    if (!copy) return BALGO_ERR_ALLOC;
    memcpy(copy, indices, count * sizeof(size_t));
    balgo_status_t st = balgo_apply_permutation_in_place(items, copy, count, elem_size);
    free(copy);
    return st;
}

BALGO_API balgo_status_t balgo_apply_reverse_permutation_in_place(
    void *items, size_t *indices, size_t count, size_t elem_size)
{
    if (count == 0) return BALGO_OK;
    if (!items || !indices || elem_size == 0) return BALGO_ERR_INVALID_ARG;

    for (size_t i = 0; i < count; ++i) {
        if (indices[i] >= count) return BALGO_ERR_BAD_PERMUTATION;
    }

    for (size_t i = 0; i < count; ++i) {
        while (i != indices[i]) {
            size_t next = indices[i];
            if (next >= count || indices[next] == next) {
                return BALGO_ERR_BAD_PERMUTATION;
            }
            ba_swap_bytes(ba_ptr(items, i, elem_size), ba_ptr(items, next, elem_size), elem_size);
            size_t tmp = indices[i];
            indices[i] = indices[next];
            indices[next] = tmp;
        }
    }
    return BALGO_OK;
}

BALGO_API balgo_status_t balgo_apply_reverse_permutation(
    void *items, const size_t *indices, size_t count, size_t elem_size)
{
    if (count == 0) return BALGO_OK;
    if (!items || !indices || elem_size == 0) return BALGO_ERR_INVALID_ARG;
    size_t *copy = (size_t *)malloc(count * sizeof(size_t));
    if (!copy) return BALGO_ERR_ALLOC;
    memcpy(copy, indices, count * sizeof(size_t));
    balgo_status_t st = balgo_apply_reverse_permutation_in_place(items, copy, count, elem_size);
    free(copy);
    return st;
}

BALGO_API balgo_index_range_t balgo_minmax_element(
    const void *base, size_t count, size_t elem_size,
    balgo_cmp_fn cmp, void *ctx)
{
    balgo_index_range_t res = { 0, 0 };
    if (!base || count < 2u || elem_size == 0 || !cmp) return res;

    size_t min_idx = 0;
    size_t max_idx = 0;
    size_t i = 1u;

    if (cmp(ba_cptr(base, 1u, elem_size), ba_cptr(base, 0u, elem_size), ctx) < 0) {
        min_idx = 1u;
        max_idx = 0u;
    } else {
        min_idx = 0u;
        max_idx = 1u;
    }
    i = 2u;

    while (i + 1u < count) {
        const void *ei  = ba_cptr(base, i, elem_size);
        const void *ei1 = ba_cptr(base, i + 1u, elem_size);
        if (cmp(ei1, ei, ctx) < 0) {
            if (cmp(ei1, ba_cptr(base, min_idx, elem_size), ctx) < 0) min_idx = i + 1u;
            if (cmp(ei, ba_cptr(base, max_idx, elem_size), ctx) >= 0) max_idx = i;
        } else {
            if (cmp(ei, ba_cptr(base, min_idx, elem_size), ctx) < 0)   min_idx = i;
            if (cmp(ei1, ba_cptr(base, max_idx, elem_size), ctx) >= 0) max_idx = i + 1u;
        }
        i += 2u;
    }

    if (i < count) {
        const void *el = ba_cptr(base, i, elem_size);
        if (cmp(el, ba_cptr(base, min_idx, elem_size), ctx) < 0)      min_idx = i;
        else if (cmp(el, ba_cptr(base, max_idx, elem_size), ctx) >= 0) max_idx = i;
    }

    res.first = min_idx;
    res.second = max_idx;
    return res;
}
