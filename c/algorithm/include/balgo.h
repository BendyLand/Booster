/*
 * balgo.h - Pure C Port of Boost.Algorithm (+ Boost.StringAlgorithms)
 *
 * Provides Boost.Algorithm feature parity in pure ISO C11 without C++
 * template compilation overhead:
 *   1. Pattern Searching: Boyer-Moore (bad-char + good-suffix),
 *      Boyer-Moore-Horspool, and Knuth-Morris-Pratt (reusable & one-shot,
 *      with 256-entry fast table for 1-byte elements and hash skip table
 *      for arbitrary element types).
 *   2. Sequence & Predicate Algorithms (cxx11 / cxx14 / Boost extensions):
 *      all_of, any_of, none_of, one_of (+ _equal variants), find_not,
 *      find_if_not, find_backward, is_sorted, is_sorted_until, monotonic
 *      checks, is_partitioned, is_partitioned_until, partition_point,
 *      partition_copy, stable_partition, gather, copy_if, copy_while,
 *      copy_until, copy_n, iota, equal, mismatch, is_permutation,
 *      is_palindrome, apply_permutation, apply_reverse_permutation,
 *      minmax_element.
 *   3. Reductions, Scans & Utilities (cxx17 / core):
 *      for_each_n, reduce, transform_reduce, inclusive_scan, exclusive_scan,
 *      transform_inclusive_scan, transform_exclusive_scan, clamp, clamp_range,
 *      is_clamped, power (scalar & generic monoid), hex / hex_lower / unhex.
 *   4. String Algorithms (<boost/algorithm/string.hpp>):
 *      trim / trim_left / trim_right / trim_all, to_upper / to_lower,
 *      starts_with / ends_with / contains / equals / lexicographical_compare
 *      (+ case-insensitive 'i' variants), find_first / last / nth / head / tail,
 *      replace_* / erase_* (+ 'i' variants), split (is_any_of & substring with
 *      token_compress), join / join_if.
 */

#ifndef BALGO_H_INCLUDED
#define BALGO_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BALGO_API
#  if defined(BALGO_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BALGO_API static __attribute__((unused))
#    else
#      define BALGO_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BALGO_SHARED_BUILD)
#      define BALGO_API __declspec(dllexport)
#    elif defined(BALGO_SHARED)
#      define BALGO_API __declspec(dllimport)
#    else
#      define BALGO_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BALGO_API __attribute__((visibility("default")))
#  else
#    define BALGO_API
#  endif
#endif

/* -------------------------------------------------------------------------
 * Status / Error Codes & Common Types
 * ------------------------------------------------------------------------- */
typedef enum balgo_status {
    BALGO_OK = 0,
    BALGO_ERR_INVALID_ARG,
    BALGO_ERR_ALLOC,
    BALGO_ERR_NON_HEX_INPUT,     /* Mirrors boost::algorithm::non_hex_input    */
    BALGO_ERR_NOT_ENOUGH_INPUT,  /* Mirrors boost::algorithm::not_enough_input */
    BALGO_ERR_BUFFER_TOO_SMALL,
    BALGO_ERR_BAD_PERMUTATION
} balgo_status_t;

BALGO_API const char *balgo_status_string(balgo_status_t status);

/* Index pair / subrange [first, second) */
typedef struct balgo_index_range {
    size_t first;
    size_t second;
} balgo_index_range_t;

/* Non-owning string view / slice */
typedef struct balgo_sv {
    const char *data;
    size_t      len;
    bool        found;
} balgo_sv_t;

#define BALGO_NPOS ((size_t)-1)

/* Generic callback signatures (all accept user context `void *ctx`;
 * equality & hash callbacks are optional and default to raw byte value
 * equality / FNV-1a byte hashing when NULL). */
typedef bool     (*balgo_pred_fn)(const void *elem, void *ctx);
typedef int      (*balgo_cmp_fn)(const void *a, const void *b, void *ctx);
typedef bool     (*balgo_eq_fn)(const void *a, const void *b, void *ctx);
typedef uint64_t (*balgo_hash_fn)(const void *elem, void *ctx);
typedef void     (*balgo_unary_fn)(const void *in, void *out, void *ctx);
typedef void     (*balgo_binop_fn)(const void *a, const void *b, void *out, void *ctx);
typedef void     (*balgo_visit_fn)(void *elem, size_t index, void *ctx);
typedef bool     (*balgo_char_pred_fn)(unsigned char ch, void *ctx);

/* Built-in standard comparators for common scalar types (usable as balgo_cmp_fn) */
BALGO_API int balgo_cmp_i32(const void *a, const void *b, void *ctx);
BALGO_API int balgo_cmp_i64(const void *a, const void *b, void *ctx);
BALGO_API int balgo_cmp_u64(const void *a, const void *b, void *ctx);
BALGO_API int balgo_cmp_f64(const void *a, const void *b, void *ctx);
BALGO_API int balgo_cmp_cstr(const void *a, const void *b, void *ctx);

/* =========================================================================
 * 1. Pattern Searching Algorithms (boost/algorithm/searching/)
 *    Returns {match_start, match_end}, or {corpus_count, corpus_count} if
 *    not found. Empty pattern returns {0, 0} (exact Boost behavior).
 * ========================================================================= */
typedef struct balgo_bm  balgo_bm_t;
typedef struct balgo_bmh balgo_bmh_t;
typedef struct balgo_kmp balgo_kmp_t;

/* Reusable Boyer-Moore searcher (bad-character + good-suffix tables) */
BALGO_API balgo_bm_t *balgo_bm_create(
    const void   *pattern,
    size_t        pat_count,
    size_t        elem_size,
    balgo_eq_fn   eq,   /* NULL => memcmp equality */
    balgo_hash_fn hash, /* NULL => byte / FNV-1a   */
    void         *ctx);
BALGO_API balgo_index_range_t balgo_bm_search(const balgo_bm_t *bm, const void *corpus, size_t corpus_count);
BALGO_API void                balgo_bm_free(balgo_bm_t *bm);

/* Reusable Boyer-Moore-Horspool searcher */
BALGO_API balgo_bmh_t *balgo_bmh_create(
    const void   *pattern,
    size_t        pat_count,
    size_t        elem_size,
    balgo_eq_fn   eq,
    balgo_hash_fn hash,
    void         *ctx);
BALGO_API balgo_index_range_t balgo_bmh_search(const balgo_bmh_t *bmh, const void *corpus, size_t corpus_count);
BALGO_API void                balgo_bmh_free(balgo_bmh_t *bmh);

/* Reusable Knuth-Morris-Pratt searcher (O(N + M) worst-case) */
BALGO_API balgo_kmp_t *balgo_kmp_create(
    const void *pattern,
    size_t      pat_count,
    size_t      elem_size,
    balgo_eq_fn eq,
    void       *ctx);
BALGO_API balgo_index_range_t balgo_kmp_search(const balgo_kmp_t *kmp, const void *corpus, size_t corpus_count);
BALGO_API void                balgo_kmp_free(balgo_kmp_t *kmp);

/* One-shot generic & C-string searching conveniences */
BALGO_API balgo_index_range_t balgo_boyer_moore_search(
    const void *corpus, size_t corpus_count,
    const void *pattern, size_t pat_count,
    size_t elem_size, balgo_eq_fn eq, balgo_hash_fn hash, void *ctx);

BALGO_API balgo_index_range_t balgo_boyer_moore_horspool_search(
    const void *corpus, size_t corpus_count,
    const void *pattern, size_t pat_count,
    size_t elem_size, balgo_eq_fn eq, balgo_hash_fn hash, void *ctx);

BALGO_API balgo_index_range_t balgo_knuth_morris_pratt_search(
    const void *corpus, size_t corpus_count,
    const void *pattern, size_t pat_count,
    size_t elem_size, balgo_eq_fn eq, void *ctx);

BALGO_API const char *balgo_bm_search_str(const char *corpus, const char *pattern);
BALGO_API const char *balgo_bmh_search_str(const char *corpus, const char *pattern);
BALGO_API const char *balgo_kmp_search_str(const char *corpus, const char *pattern);

/* =========================================================================
 * 2. Quantifiers & Find Extensions (cxx11 / find_not / find_backward)
 * ========================================================================= */
BALGO_API bool balgo_all_of(const void *base, size_t count, size_t elem_size, balgo_pred_fn pred, void *ctx);
BALGO_API bool balgo_any_of(const void *base, size_t count, size_t elem_size, balgo_pred_fn pred, void *ctx);
BALGO_API bool balgo_none_of(const void *base, size_t count, size_t elem_size, balgo_pred_fn pred, void *ctx);
BALGO_API bool balgo_one_of(const void *base, size_t count, size_t elem_size, balgo_pred_fn pred, void *ctx);

BALGO_API bool balgo_all_of_equal(const void *base, size_t count, size_t elem_size, const void *val, balgo_eq_fn eq, void *ctx);
BALGO_API bool balgo_any_of_equal(const void *base, size_t count, size_t elem_size, const void *val, balgo_eq_fn eq, void *ctx);
BALGO_API bool balgo_none_of_equal(const void *base, size_t count, size_t elem_size, const void *val, balgo_eq_fn eq, void *ctx);
BALGO_API bool balgo_one_of_equal(const void *base, size_t count, size_t elem_size, const void *val, balgo_eq_fn eq, void *ctx);

/* Returns index in [0, count), or `count` when not found (matching Boost `last` iterator) */
BALGO_API size_t balgo_find_if_not(const void *base, size_t count, size_t elem_size, balgo_pred_fn pred, void *ctx);
BALGO_API size_t balgo_find_not(const void *base, size_t count, size_t elem_size, const void *val, balgo_eq_fn eq, void *ctx);
BALGO_API size_t balgo_find_backward(const void *base, size_t count, size_t elem_size, const void *val, balgo_eq_fn eq, void *ctx);
BALGO_API size_t balgo_find_if_backward(const void *base, size_t count, size_t elem_size, balgo_pred_fn pred, void *ctx);
BALGO_API size_t balgo_find_not_backward(const void *base, size_t count, size_t elem_size, const void *val, balgo_eq_fn eq, void *ctx);
BALGO_API size_t balgo_find_if_not_backward(const void *base, size_t count, size_t elem_size, balgo_pred_fn pred, void *ctx);

/* =========================================================================
 * 3. Sorting, Partitioning, Gathering & Copying (cxx11 / gather)
 * ========================================================================= */
BALGO_API size_t balgo_is_sorted_until(const void *base, size_t count, size_t elem_size, balgo_cmp_fn cmp, void *ctx);
BALGO_API bool   balgo_is_sorted(const void *base, size_t count, size_t elem_size, balgo_cmp_fn cmp, void *ctx);

BALGO_API bool balgo_is_increasing(const void *base, size_t count, size_t elem_size, balgo_cmp_fn cmp, void *ctx);
BALGO_API bool balgo_is_decreasing(const void *base, size_t count, size_t elem_size, balgo_cmp_fn cmp, void *ctx);
BALGO_API bool balgo_is_strictly_increasing(const void *base, size_t count, size_t elem_size, balgo_cmp_fn cmp, void *ctx);
BALGO_API bool balgo_is_strictly_decreasing(const void *base, size_t count, size_t elem_size, balgo_cmp_fn cmp, void *ctx);

BALGO_API size_t balgo_is_partitioned_until(const void *base, size_t count, size_t elem_size, balgo_pred_fn pred, void *ctx);
BALGO_API bool   balgo_is_partitioned(const void *base, size_t count, size_t elem_size, balgo_pred_fn pred, void *ctx);
BALGO_API size_t balgo_partition_point(const void *base, size_t count, size_t elem_size, balgo_pred_fn pred, void *ctx);

BALGO_API void balgo_partition_copy(
    const void *base, size_t count, size_t elem_size,
    balgo_pred_fn pred, void *ctx,
    void *out_true, size_t *out_true_count,
    void *out_false, size_t *out_false_count);

/* Stably partitions `base` in-place so elements with pred(x)==true precede false; returns boundary index. */
BALGO_API size_t balgo_stable_partition(void *base, size_t count, size_t elem_size, balgo_pred_fn pred, void *ctx);

/* Stably gathers all elements satisfying `pred` around `pivot_idx`, returning [first, second) of gathered range. */
BALGO_API balgo_index_range_t balgo_gather(
    void *base, size_t count, size_t pivot_idx, size_t elem_size,
    balgo_pred_fn pred, void *ctx);

BALGO_API size_t balgo_copy_n(const void *src, size_t n, size_t elem_size, void *dst);
BALGO_API size_t balgo_copy_if(const void *src, size_t count, size_t elem_size, void *dst, balgo_pred_fn pred, void *ctx);
BALGO_API size_t balgo_copy_while(const void *src, size_t count, size_t elem_size, void *dst, balgo_pred_fn pred, void *ctx, size_t *out_src_consumed);
BALGO_API size_t balgo_copy_until(const void *src, size_t count, size_t elem_size, void *dst, balgo_pred_fn pred, void *ctx, size_t *out_src_consumed);

BALGO_API void balgo_iota_i32(int32_t *base, size_t count, int32_t start_val);
BALGO_API void balgo_iota_i64(int64_t *base, size_t count, int64_t start_val);
BALGO_API void balgo_iota_f64(double *base, size_t count, double start_val);

/* =========================================================================
 * 4. Sequence Comparisons, Palindromes, Permutations & MinMax (cxx11/cxx14)
 * ========================================================================= */
BALGO_API bool balgo_equal(
    const void *base1, size_t count1,
    const void *base2, size_t count2,
    size_t elem_size, balgo_eq_fn eq, void *ctx);

BALGO_API balgo_index_range_t balgo_mismatch(
    const void *base1, size_t count1,
    const void *base2, size_t count2,
    size_t elem_size, balgo_eq_fn eq, void *ctx);

BALGO_API bool balgo_is_permutation(
    const void *base1, size_t count1,
    const void *base2, size_t count2,
    size_t elem_size, balgo_eq_fn eq, void *ctx);

BALGO_API bool balgo_is_palindrome(const void *base, size_t count, size_t elem_size, balgo_eq_fn eq, void *ctx);
BALGO_API bool balgo_is_palindrome_str(const char *str);
BALGO_API bool balgo_is_palindrome_str_n(const char *str, size_t len);

/* apply_permutation: items[i] = old_items[indices[i]].
 * Note: `_in_place` mutates `indices` in O(1) extra space like Boost; `balgo_apply_permutation` preserves `indices`. */
BALGO_API balgo_status_t balgo_apply_permutation_in_place(void *items, size_t *indices, size_t count, size_t elem_size);
BALGO_API balgo_status_t balgo_apply_permutation(void *items, const size_t *indices, size_t count, size_t elem_size);

/* apply_reverse_permutation: items[indices[i]] = old_items[i]. */
BALGO_API balgo_status_t balgo_apply_reverse_permutation_in_place(void *items, size_t *indices, size_t count, size_t elem_size);
BALGO_API balgo_status_t balgo_apply_reverse_permutation(void *items, const size_t *indices, size_t count, size_t elem_size);

/* Pairwise tournament minmax_element (3N/2 comparisons; first min, last max) */
BALGO_API balgo_index_range_t balgo_minmax_element(
    const void *base, size_t count, size_t elem_size,
    balgo_cmp_fn cmp, void *ctx);

/* =========================================================================
 * 5. C++17 Scans, Reductions, Clamp, Power & Hex (cxx17 / clamp / hex / power)
 * ========================================================================= */
BALGO_API void balgo_for_each_n(void *base, size_t n, size_t elem_size, balgo_visit_fn fn, void *ctx);

BALGO_API balgo_status_t balgo_reduce(
    const void *base, size_t count, size_t elem_size,
    const void *init_val, balgo_binop_fn op, void *ctx, void *out_result);

BALGO_API balgo_status_t balgo_transform_reduce_unary(
    const void *base, size_t count,
    size_t in_elem_size, size_t acc_elem_size,
    const void *init_val,
    balgo_unary_fn transform_op,
    balgo_binop_fn reduce_op,
    void *ctx,
    void *out_result);

BALGO_API balgo_status_t balgo_transform_reduce(
    const void *base1, const void *base2, size_t count,
    size_t in_elem_size, size_t acc_elem_size,
    const void *init_val,
    balgo_binop_fn transform_op, /* Maps (base1[i], base2[i]) -> acc_elem */
    balgo_binop_fn reduce_op,    /* Combines (acc, transformed) -> acc    */
    void *ctx,
    void *out_result);

/* Inclusive & exclusive prefix scans (safe for in-place `in == out` when sizes match) */
BALGO_API balgo_status_t balgo_inclusive_scan(
    const void *in, void *out, size_t count, size_t elem_size,
    const void *optional_init, /* May be NULL */
    balgo_binop_fn op, void *ctx);

BALGO_API balgo_status_t balgo_exclusive_scan(
    const void *in, void *out, size_t count, size_t elem_size,
    const void *init_val, /* Required */
    balgo_binop_fn op, void *ctx);

BALGO_API balgo_status_t balgo_transform_inclusive_scan(
    const void *in, void *out, size_t count,
    size_t in_elem_size, size_t out_elem_size,
    balgo_unary_fn transform_op,
    const void *optional_init,
    balgo_binop_fn combine_op,
    void *ctx);

BALGO_API balgo_status_t balgo_transform_exclusive_scan(
    const void *in, void *out, size_t count,
    size_t in_elem_size, size_t out_elem_size,
    const void *init_val,
    balgo_unary_fn transform_op,
    balgo_binop_fn combine_op,
    void *ctx);

/* Clamp & is_clamped */
BALGO_API const void *balgo_clamp(const void *val, const void *lo, const void *hi, balgo_cmp_fn cmp, void *ctx);
BALGO_API void        balgo_clamp_range(const void *in, void *out, size_t count, size_t elem_size, const void *lo, const void *hi, balgo_cmp_fn cmp, void *ctx);
BALGO_API bool        balgo_is_clamped(const void *val, const void *lo, const void *hi, balgo_cmp_fn cmp, void *ctx);

BALGO_API int64_t  balgo_clamp_i64(int64_t val, int64_t lo, int64_t hi);
BALGO_API uint64_t balgo_clamp_u64(uint64_t val, uint64_t lo, uint64_t hi);
BALGO_API double   balgo_clamp_f64(double val, double lo, double hi);
BALGO_API bool     balgo_is_clamped_i64(int64_t val, int64_t lo, int64_t hi);
BALGO_API bool     balgo_is_clamped_f64(double val, double lo, double hi);

/* Power (exponentiation by squaring: scalar & generic monoid) */
BALGO_API int64_t        balgo_power_i64(int64_t base, uint64_t exp);
BALGO_API double         balgo_power_f64(double base, uint64_t exp);
BALGO_API balgo_status_t balgo_power(
    const void *base_elem, uint64_t exp, size_t elem_size,
    const void *identity_elem, /* Required when exp == 0 */
    balgo_binop_fn op, void *ctx, void *out_result);

/* Hex / Hex_lower / Unhex (<boost/algorithm/hex.hpp>) */
BALGO_API balgo_status_t balgo_hex(const uint8_t *in, size_t in_len, char *out, size_t out_cap, size_t *out_written);
BALGO_API balgo_status_t balgo_hex_lower(const uint8_t *in, size_t in_len, char *out, size_t out_cap, size_t *out_written);
BALGO_API char          *balgo_hex_alloc(const uint8_t *in, size_t in_len, bool lowercase);
BALGO_API balgo_status_t balgo_unhex(const char *hex_in, size_t hex_len, uint8_t *out, size_t out_cap, size_t *out_written);
BALGO_API uint8_t       *balgo_unhex_alloc(const char *hex_in, size_t hex_len, size_t *out_len, balgo_status_t *out_status);

/* =========================================================================
 * 6. Boost String Algorithms (<boost/algorithm/string.hpp>)
 * ========================================================================= */
/* Case conversion */
BALGO_API void  balgo_str_to_upper(char *str);
BALGO_API void  balgo_str_to_lower(char *str);
BALGO_API char *balgo_str_to_upper_copy(const char *str);
BALGO_API char *balgo_str_to_lower_copy(const char *str);

/* Trimming (in-place & _copy, whitespace / custom char-set / predicate, + trim_all) */
BALGO_API void  balgo_str_trim_left(char *str);
BALGO_API void  balgo_str_trim_right(char *str);
BALGO_API void  balgo_str_trim(char *str);
BALGO_API char *balgo_str_trim_left_copy(const char *str);
BALGO_API char *balgo_str_trim_right_copy(const char *str);
BALGO_API char *balgo_str_trim_copy(const char *str);

BALGO_API void  balgo_str_trim_if(char *str, balgo_char_pred_fn pred, void *ctx);
BALGO_API char *balgo_str_trim_copy_if(const char *str, balgo_char_pred_fn pred, void *ctx);
BALGO_API void  balgo_str_trim_any_of(char *str, const char *chars);
BALGO_API char *balgo_str_trim_copy_any_of(const char *str, const char *chars);

/* Collapses leading/trailing whitespace AND compresses internal runs to single ' ' */
BALGO_API void  balgo_str_trim_all(char *str);
BALGO_API char *balgo_str_trim_all_copy(const char *str);

/* Predicates (case-sensitive & 'i' case-insensitive) */
BALGO_API bool balgo_str_starts_with(const char *input, const char *test);
BALGO_API bool balgo_str_istarts_with(const char *input, const char *test);
BALGO_API bool balgo_str_ends_with(const char *input, const char *test);
BALGO_API bool balgo_str_iends_with(const char *input, const char *test);
BALGO_API bool balgo_str_contains(const char *input, const char *test);
BALGO_API bool balgo_str_icontains(const char *input, const char *test);
BALGO_API bool balgo_str_equals(const char *a, const char *b);
BALGO_API bool balgo_str_iequals(const char *a, const char *b);
BALGO_API bool balgo_str_lexicographical_compare(const char *a, const char *b);
BALGO_API bool balgo_str_ilexicographical_compare(const char *a, const char *b);
BALGO_API bool balgo_str_all(const char *str, balgo_char_pred_fn pred, void *ctx);

/* Finders (return non-owning balgo_sv_t slice into `input`) */
BALGO_API balgo_sv_t balgo_str_find_first(const char *input, const char *search);
BALGO_API balgo_sv_t balgo_str_ifind_first(const char *input, const char *search);
BALGO_API balgo_sv_t balgo_str_find_last(const char *input, const char *search);
BALGO_API balgo_sv_t balgo_str_ifind_last(const char *input, const char *search);
BALGO_API balgo_sv_t balgo_str_find_nth(const char *input, const char *search, int nth); /* negative indexes from back like Boost! */
BALGO_API balgo_sv_t balgo_str_ifind_nth(const char *input, const char *search, int nth);
BALGO_API balgo_sv_t balgo_str_find_head(const char *input, size_t n);
BALGO_API balgo_sv_t balgo_str_find_tail(const char *input, size_t n);

/* Replace & Erase (return newly malloc'd string; caller frees with free()) */
BALGO_API char *balgo_str_replace_first_copy(const char *input, const char *search, const char *format);
BALGO_API char *balgo_str_ireplace_first_copy(const char *input, const char *search, const char *format);
BALGO_API char *balgo_str_replace_last_copy(const char *input, const char *search, const char *format);
BALGO_API char *balgo_str_ireplace_last_copy(const char *input, const char *search, const char *format);
BALGO_API char *balgo_str_replace_nth_copy(const char *input, const char *search, int nth, const char *format);
BALGO_API char *balgo_str_ireplace_nth_copy(const char *input, const char *search, int nth, const char *format);
BALGO_API char *balgo_str_replace_all_copy(const char *input, const char *search, const char *format);
BALGO_API char *balgo_str_ireplace_all_copy(const char *input, const char *search, const char *format);
BALGO_API char *balgo_str_replace_head_copy(const char *input, size_t n, const char *format);
BALGO_API char *balgo_str_replace_tail_copy(const char *input, size_t n, const char *format);

BALGO_API char *balgo_str_erase_first_copy(const char *input, const char *search);
BALGO_API char *balgo_str_ierase_first_copy(const char *input, const char *search);
BALGO_API char *balgo_str_erase_last_copy(const char *input, const char *search);
BALGO_API char *balgo_str_ierase_last_copy(const char *input, const char *search);
BALGO_API char *balgo_str_erase_nth_copy(const char *input, const char *search, int nth);
BALGO_API char *balgo_str_ierase_nth_copy(const char *input, const char *search, int nth);
BALGO_API char *balgo_str_erase_all_copy(const char *input, const char *search);
BALGO_API char *balgo_str_ierase_all_copy(const char *input, const char *search);
BALGO_API char *balgo_str_erase_head_copy(const char *input, size_t n);
BALGO_API char *balgo_str_erase_tail_copy(const char *input, size_t n);

/* Split & Join (balgo_str_split_* returns malloc'd array of non-owning balgo_sv_t slices) */
BALGO_API balgo_sv_t *balgo_str_split_any_of(
    const char *input,
    const char *delims,
    bool        token_compress, /* true = Boost token_compress_on */
    size_t     *out_count);

BALGO_API balgo_sv_t *balgo_str_split_substr(
    const char *input,
    const char *delim_substr,
    bool        case_insensitive,
    size_t     *out_count);

BALGO_API char *balgo_str_join(const char *const *parts, size_t count, const char *sep);
BALGO_API char *balgo_str_join_sv(const balgo_sv_t *parts, size_t count, const char *sep);
BALGO_API char *balgo_str_join_if(
    const char *const *parts,
    size_t             count,
    const char        *sep,
    bool             (*pred)(const char *part, void *ctx),
    void              *ctx);

#ifdef __cplusplus
}
#endif

#endif /* BALGO_H_INCLUDED */
