/*
 * single_header/balgo.h - Single-Header Pure C Boost.Algorithm Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BALGO_IMPLEMENTATION
 *       #include "balgo.h"
 *     In all other files:
 *       #include "balgo.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BALGO_HEADER_ONLY
 *       #include "balgo.h"
 */
#ifdef BALGO_HEADER_ONLY
#  ifndef BALGO_STATIC
#    define BALGO_STATIC
#  endif
#  ifndef BALGO_IMPLEMENTATION
#    define BALGO_IMPLEMENTATION
#  endif
#endif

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

#ifdef BALGO_IMPLEMENTATION
#ifndef BALGO_IMPLEMENTATION_INCLUDED
#define BALGO_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BALGO_AMALGAMATED 1

/* --- Begin balgo_internal.h --- */
/*
 * balgo_internal.h - Internal helpers for pure C Boost.Algorithm port
 */

#ifndef BALGO_INTERNAL_H_INCLUDED
#define BALGO_INTERNAL_H_INCLUDED

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#ifndef BALGO_INTERNAL
#  if defined(BALGO_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BALGO_INTERNAL static __attribute__((unused))
#    else
#      define BALGO_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BALGO_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BALGO_INTERNAL
#  endif
#endif

static inline const unsigned char *ba_cptr(const void *base, size_t idx, size_t elem_size) {
    return (const unsigned char *)base + (idx * elem_size);
}

static inline unsigned char *ba_ptr(void *base, size_t idx, size_t elem_size) {
    return (unsigned char *)base + (idx * elem_size);
}

static inline bool ba_elem_eq(
    const void *a,
    const void *b,
    size_t      elem_size,
    balgo_eq_fn eq,
    void       *ctx)
{
    if (eq) return eq(a, b, ctx);
    return memcmp(a, b, elem_size) == 0;
}

static inline uint64_t ba_fnv1a(const void *data, size_t len) {
    const unsigned char *p = (const unsigned char *)data;
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < len; ++i) {
        h ^= (uint64_t)p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static inline void ba_swap_bytes(void *a, void *b, size_t elem_size) {
    if (a == b) return;
    unsigned char *pa = (unsigned char *)a;
    unsigned char *pb = (unsigned char *)b;
    unsigned char tmp[64];
    while (elem_size > 0) {
        size_t chunk = (elem_size < sizeof(tmp)) ? elem_size : sizeof(tmp);
        memcpy(tmp, pa, chunk);
        memcpy(pa, pb, chunk);
        memcpy(pb, tmp, chunk);
        pa += chunk;
        pb += chunk;
        elem_size -= chunk;
    }
}

static inline unsigned char ba_ascii_tolower(unsigned char c) {
    return (c >= 'A' && c <= 'Z') ? (unsigned char)(c + ('a' - 'A')) : c;
}

static inline unsigned char ba_ascii_toupper(unsigned char c) {
    return (c >= 'a' && c <= 'z') ? (unsigned char)(c - ('a' - 'A')) : c;
}

static inline bool ba_ascii_isspace(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

#endif /* BALGO_INTERNAL_H_INCLUDED */
/* --- End balgo_internal.h --- */

/* --- Begin balgo_search.c --- */
/*
 * balgo_search.c - Pattern searching algorithms
 *
 * Mirrors Boost.Algorithm searching module:
 *   - boost/algorithm/searching/boyer_moore.hpp
 *   - boost/algorithm/searching/boyer_moore_horspool.hpp
 *   - boost/algorithm/searching/knuth_morris_pratt.hpp
 */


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
/* --- End balgo_search.c --- */

/* --- Begin balgo_sequence.c --- */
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
/* --- End balgo_sequence.c --- */

/* --- Begin balgo_numeric_util.c --- */
/*
 * balgo_numeric_util.c - C++17 scans/reductions, clamp, power, hex & comparators
 *
 * Mirrors Boost.Algorithm:
 *   - boost/algorithm/cxx17/{for_each_n,reduce,transform_reduce,inclusive_scan,
 *     exclusive_scan,transform_inclusive_scan,transform_exclusive_scan}.hpp
 *   - boost/algorithm/{clamp,is_clamped,algorithm,hex}.hpp
 */


BALGO_API const char *balgo_status_string(balgo_status_t status) {
    switch (status) {
        case BALGO_OK:                 return "No error";
        case BALGO_ERR_INVALID_ARG:    return "Invalid argument";
        case BALGO_ERR_ALLOC:          return "Out of memory";
        case BALGO_ERR_NON_HEX_INPUT:  return "Input contains non-hexadecimal character";
        case BALGO_ERR_NOT_ENOUGH_INPUT:return "Hexadecimal input has odd number of digits";
        case BALGO_ERR_BUFFER_TOO_SMALL:return "Output buffer too small";
        case BALGO_ERR_BAD_PERMUTATION:return "Invalid permutation index sequence";
        default:                       return "Unknown status";
    }
}

/* -------------------------------------------------------------------------
 * Standard Comparators
 * ------------------------------------------------------------------------- */
BALGO_API int balgo_cmp_i32(const void *a, const void *b, void *ctx) {
    (void)ctx;
    int32_t x = *(const int32_t *)a;
    int32_t y = *(const int32_t *)b;
    return (x < y) ? -1 : (x > y ? 1 : 0);
}

BALGO_API int balgo_cmp_i64(const void *a, const void *b, void *ctx) {
    (void)ctx;
    int64_t x = *(const int64_t *)a;
    int64_t y = *(const int64_t *)b;
    return (x < y) ? -1 : (x > y ? 1 : 0);
}

BALGO_API int balgo_cmp_u64(const void *a, const void *b, void *ctx) {
    (void)ctx;
    uint64_t x = *(const uint64_t *)a;
    uint64_t y = *(const uint64_t *)b;
    return (x < y) ? -1 : (x > y ? 1 : 0);
}

BALGO_API int balgo_cmp_f64(const void *a, const void *b, void *ctx) {
    (void)ctx;
    double x = *(const double *)a;
    double y = *(const double *)b;
    return (x < y) ? -1 : (x > y ? 1 : 0);
}

BALGO_API int balgo_cmp_cstr(const void *a, const void *b, void *ctx) {
    (void)ctx;
    const char *sa = *(const char *const *)a;
    const char *sb = *(const char *const *)b;
    if (!sa && !sb) return 0;
    if (!sa) return -1;
    if (!sb) return 1;
    return strcmp(sa, sb);
}

/* -------------------------------------------------------------------------
 * Small stack-or-heap scratch buffer helper
 * ------------------------------------------------------------------------- */
static void *ba_scratch_alloc(size_t bytes, unsigned char *stack_buf, size_t stack_cap) {
    if (bytes <= stack_cap) return stack_buf;
    return malloc(bytes);
}

static void ba_scratch_free(void *ptr, const unsigned char *stack_buf) {
    if (ptr && ptr != (const void *)stack_buf) free(ptr);
}

/* -------------------------------------------------------------------------
 * 1. C++17 Reductions & Prefix Scans
 * ------------------------------------------------------------------------- */
BALGO_API void balgo_for_each_n(void *base, size_t n, size_t elem_size, balgo_visit_fn fn, void *ctx) {
    if (!base || elem_size == 0 || !fn) return;
    for (size_t i = 0; i < n; ++i) {
        fn(ba_ptr(base, i, elem_size), i, ctx);
    }
}

BALGO_API balgo_status_t balgo_reduce(
    const void *base, size_t count, size_t elem_size,
    const void *init_val, balgo_binop_fn op, void *ctx, void *out_result)
{
    if (!init_val || !op || !out_result || elem_size == 0 || (count > 0 && !base)) {
        return BALGO_ERR_INVALID_ARG;
    }

    unsigned char sbuf[128];
    unsigned char *acc = (unsigned char *)ba_scratch_alloc(elem_size * 2u, sbuf, sizeof(sbuf));
    if (!acc) return BALGO_ERR_ALLOC;
    unsigned char *next = acc + elem_size;

    memcpy(acc, init_val, elem_size);
    for (size_t i = 0; i < count; ++i) {
        op(acc, ba_cptr(base, i, elem_size), next, ctx);
        memcpy(acc, next, elem_size);
    }
    memcpy(out_result, acc, elem_size);
    ba_scratch_free(acc, sbuf);
    return BALGO_OK;
}

BALGO_API balgo_status_t balgo_transform_reduce_unary(
    const void *base, size_t count,
    size_t in_elem_size, size_t acc_elem_size,
    const void *init_val,
    balgo_unary_fn transform_op,
    balgo_binop_fn reduce_op,
    void *ctx,
    void *out_result)
{
    if (!init_val || !transform_op || !reduce_op || !out_result ||
        in_elem_size == 0 || acc_elem_size == 0 || (count > 0 && !base)) {
        return BALGO_ERR_INVALID_ARG;
    }

    unsigned char sbuf[192];
    unsigned char *acc = (unsigned char *)ba_scratch_alloc(acc_elem_size * 3u, sbuf, sizeof(sbuf));
    if (!acc) return BALGO_ERR_ALLOC;
    unsigned char *mapped = acc + acc_elem_size;
    unsigned char *next   = acc + acc_elem_size * 2u;

    memcpy(acc, init_val, acc_elem_size);
    for (size_t i = 0; i < count; ++i) {
        transform_op(ba_cptr(base, i, in_elem_size), mapped, ctx);
        reduce_op(acc, mapped, next, ctx);
        memcpy(acc, next, acc_elem_size);
    }
    memcpy(out_result, acc, acc_elem_size);
    ba_scratch_free(acc, sbuf);
    return BALGO_OK;
}

BALGO_API balgo_status_t balgo_transform_reduce(
    const void *base1, const void *base2, size_t count,
    size_t in_elem_size, size_t acc_elem_size,
    const void *init_val,
    balgo_binop_fn transform_op,
    balgo_binop_fn reduce_op,
    void *ctx,
    void *out_result)
{
    if (!init_val || !transform_op || !reduce_op || !out_result ||
        in_elem_size == 0 || acc_elem_size == 0 || (count > 0 && (!base1 || !base2))) {
        return BALGO_ERR_INVALID_ARG;
    }

    unsigned char sbuf[192];
    unsigned char *acc = (unsigned char *)ba_scratch_alloc(acc_elem_size * 3u, sbuf, sizeof(sbuf));
    if (!acc) return BALGO_ERR_ALLOC;
    unsigned char *mapped = acc + acc_elem_size;
    unsigned char *next   = acc + acc_elem_size * 2u;

    memcpy(acc, init_val, acc_elem_size);
    for (size_t i = 0; i < count; ++i) {
        transform_op(ba_cptr(base1, i, in_elem_size), ba_cptr(base2, i, in_elem_size), mapped, ctx);
        reduce_op(acc, mapped, next, ctx);
        memcpy(acc, next, acc_elem_size);
    }
    memcpy(out_result, acc, acc_elem_size);
    ba_scratch_free(acc, sbuf);
    return BALGO_OK;
}

BALGO_API balgo_status_t balgo_inclusive_scan(
    const void *in, void *out, size_t count, size_t elem_size,
    const void *optional_init,
    balgo_binop_fn op, void *ctx)
{
    if (count == 0) return BALGO_OK;
    if (!in || !out || elem_size == 0 || !op) return BALGO_ERR_INVALID_ARG;

    unsigned char sbuf[128];
    unsigned char *acc = (unsigned char *)ba_scratch_alloc(elem_size * 2u, sbuf, sizeof(sbuf));
    if (!acc) return BALGO_ERR_ALLOC;
    unsigned char *next = acc + elem_size;

    size_t start = 0;
    if (optional_init) {
        op(optional_init, ba_cptr(in, 0, elem_size), acc, ctx);
        memcpy(ba_ptr(out, 0, elem_size), acc, elem_size);
        start = 1u;
    } else {
        memcpy(acc, ba_cptr(in, 0, elem_size), elem_size);
        memcpy(ba_ptr(out, 0, elem_size), acc, elem_size);
        start = 1u;
    }

    for (size_t i = start; i < count; ++i) {
        op(acc, ba_cptr(in, i, elem_size), next, ctx);
        memcpy(acc, next, elem_size);
        memcpy(ba_ptr(out, i, elem_size), acc, elem_size);
    }

    ba_scratch_free(acc, sbuf);
    return BALGO_OK;
}

BALGO_API balgo_status_t balgo_exclusive_scan(
    const void *in, void *out, size_t count, size_t elem_size,
    const void *init_val,
    balgo_binop_fn op, void *ctx)
{
    if (!init_val || elem_size == 0 || !op) return BALGO_ERR_INVALID_ARG;
    if (count == 0) return BALGO_OK;
    if (!in || !out) return BALGO_ERR_INVALID_ARG;

    unsigned char sbuf[128];
    unsigned char *acc = (unsigned char *)ba_scratch_alloc(elem_size * 2u, sbuf, sizeof(sbuf));
    if (!acc) return BALGO_ERR_ALLOC;
    unsigned char *next = acc + elem_size;

    memcpy(acc, init_val, elem_size);
    for (size_t i = 0; i < count; ++i) {
        op(acc, ba_cptr(in, i, elem_size), next, ctx);
        /* Write previous acc AFTER reading in[i] so in == out is 100% safe */
        memcpy(ba_ptr(out, i, elem_size), acc, elem_size);
        memcpy(acc, next, elem_size);
    }

    ba_scratch_free(acc, sbuf);
    return BALGO_OK;
}

BALGO_API balgo_status_t balgo_transform_inclusive_scan(
    const void *in, void *out, size_t count,
    size_t in_elem_size, size_t out_elem_size,
    balgo_unary_fn transform_op,
    const void *optional_init,
    balgo_binop_fn combine_op,
    void *ctx)
{
    if (count == 0) return BALGO_OK;
    if (!in || !out || in_elem_size == 0 || out_elem_size == 0 || !transform_op || !combine_op) {
        return BALGO_ERR_INVALID_ARG;
    }

    unsigned char sbuf[192];
    unsigned char *acc = (unsigned char *)ba_scratch_alloc(out_elem_size * 3u, sbuf, sizeof(sbuf));
    if (!acc) return BALGO_ERR_ALLOC;
    unsigned char *mapped = acc + out_elem_size;
    unsigned char *next   = acc + out_elem_size * 2u;

    transform_op(ba_cptr(in, 0, in_elem_size), mapped, ctx);
    if (optional_init) {
        combine_op(optional_init, mapped, acc, ctx);
    } else {
        memcpy(acc, mapped, out_elem_size);
    }
    memcpy(ba_ptr(out, 0, out_elem_size), acc, out_elem_size);

    for (size_t i = 1u; i < count; ++i) {
        transform_op(ba_cptr(in, i, in_elem_size), mapped, ctx);
        combine_op(acc, mapped, next, ctx);
        memcpy(acc, next, out_elem_size);
        memcpy(ba_ptr(out, i, out_elem_size), acc, out_elem_size);
    }

    ba_scratch_free(acc, sbuf);
    return BALGO_OK;
}

BALGO_API balgo_status_t balgo_transform_exclusive_scan(
    const void *in, void *out, size_t count,
    size_t in_elem_size, size_t out_elem_size,
    const void *init_val,
    balgo_unary_fn transform_op,
    balgo_binop_fn combine_op,
    void *ctx)
{
    if (!init_val || in_elem_size == 0 || out_elem_size == 0 || !transform_op || !combine_op) {
        return BALGO_ERR_INVALID_ARG;
    }
    if (count == 0) return BALGO_OK;
    if (!in || !out) return BALGO_ERR_INVALID_ARG;

    unsigned char sbuf[192];
    unsigned char *acc = (unsigned char *)ba_scratch_alloc(out_elem_size * 3u, sbuf, sizeof(sbuf));
    if (!acc) return BALGO_ERR_ALLOC;
    unsigned char *mapped = acc + out_elem_size;
    unsigned char *next   = acc + out_elem_size * 2u;

    memcpy(acc, init_val, out_elem_size);
    for (size_t i = 0; i < count; ++i) {
        transform_op(ba_cptr(in, i, in_elem_size), mapped, ctx);
        combine_op(acc, mapped, next, ctx);
        memcpy(ba_ptr(out, i, out_elem_size), acc, out_elem_size);
        memcpy(acc, next, out_elem_size);
    }

    ba_scratch_free(acc, sbuf);
    return BALGO_OK;
}

/* -------------------------------------------------------------------------
 * 2. Clamp & is_clamped
 * ------------------------------------------------------------------------- */
BALGO_API const void *balgo_clamp(const void *val, const void *lo, const void *hi, balgo_cmp_fn cmp, void *ctx) {
    if (!val || !lo || !hi || !cmp) return val;
    if (cmp(val, lo, ctx) < 0) return lo;
    if (cmp(hi, val, ctx) < 0) return hi;
    return val;
}

BALGO_API void balgo_clamp_range(
    const void *in, void *out, size_t count, size_t elem_size,
    const void *lo, const void *hi, balgo_cmp_fn cmp, void *ctx)
{
    if (!in || !out || count == 0 || elem_size == 0 || !lo || !hi || !cmp) return;
    for (size_t i = 0; i < count; ++i) {
        const void *clamped = balgo_clamp(ba_cptr(in, i, elem_size), lo, hi, cmp, ctx);
        if (ba_ptr(out, i, elem_size) != clamped) {
            memcpy(ba_ptr(out, i, elem_size), clamped, elem_size);
        }
    }
}

BALGO_API bool balgo_is_clamped(const void *val, const void *lo, const void *hi, balgo_cmp_fn cmp, void *ctx) {
    if (!val || !lo || !hi || !cmp) return false;
    return !(cmp(val, lo, ctx) < 0) && !(cmp(hi, val, ctx) < 0);
}

BALGO_API int64_t balgo_clamp_i64(int64_t val, int64_t lo, int64_t hi) {
    return (val < lo) ? lo : ((hi < val) ? hi : val);
}

BALGO_API uint64_t balgo_clamp_u64(uint64_t val, uint64_t lo, uint64_t hi) {
    return (val < lo) ? lo : ((hi < val) ? hi : val);
}

BALGO_API double balgo_clamp_f64(double val, double lo, double hi) {
    return (val < lo) ? lo : ((hi < val) ? hi : val);
}

BALGO_API bool balgo_is_clamped_i64(int64_t val, int64_t lo, int64_t hi) {
    return !(val < lo) && !(hi < val);
}

BALGO_API bool balgo_is_clamped_f64(double val, double lo, double hi) {
    return !(val < lo) && !(hi < val);
}

/* -------------------------------------------------------------------------
 * 3. Power (<boost/algorithm/algorithm.hpp>: O(log exp) monoid squaring)
 * ------------------------------------------------------------------------- */
BALGO_API int64_t balgo_power_i64(int64_t base, uint64_t exp) {
    int64_t result = 1;
    while (exp > 0) {
        if (exp & 1u) result *= base;
        exp >>= 1u;
        if (exp > 0) base *= base;
    }
    return result;
}

BALGO_API double balgo_power_f64(double base, uint64_t exp) {
    double result = 1.0;
    while (exp > 0) {
        if (exp & 1u) result *= base;
        exp >>= 1u;
        if (exp > 0) base *= base;
    }
    return result;
}

BALGO_API balgo_status_t balgo_power(
    const void *base_elem, uint64_t exp, size_t elem_size,
    const void *identity_elem,
    balgo_binop_fn op, void *ctx, void *out_result)
{
    if (!base_elem || elem_size == 0 || !op || !out_result) return BALGO_ERR_INVALID_ARG;
    if (exp == 0) {
        if (!identity_elem) return BALGO_ERR_INVALID_ARG;
        memcpy(out_result, identity_elem, elem_size);
        return BALGO_OK;
    }

    unsigned char sbuf[192];
    unsigned char *cur = (unsigned char *)ba_scratch_alloc(elem_size * 3u, sbuf, sizeof(sbuf));
    if (!cur) return BALGO_ERR_ALLOC;
    unsigned char *acc = cur + elem_size;
    unsigned char *tmp = cur + elem_size * 2u;

    memcpy(cur, base_elem, elem_size);
    while ((exp & 1u) == 0) {
        op(cur, cur, tmp, ctx);
        memcpy(cur, tmp, elem_size);
        exp >>= 1u;
    }
    memcpy(acc, cur, elem_size);
    exp >>= 1u;

    while (exp > 0) {
        op(cur, cur, tmp, ctx);
        memcpy(cur, tmp, elem_size);
        if (exp & 1u) {
            op(acc, cur, tmp, ctx);
            memcpy(acc, tmp, elem_size);
        }
        exp >>= 1u;
    }

    memcpy(out_result, acc, elem_size);
    ba_scratch_free(cur, sbuf);
    return BALGO_OK;
}

/* -------------------------------------------------------------------------
 * 4. Hex / Hex_lower / Unhex (<boost/algorithm/hex.hpp>)
 * ------------------------------------------------------------------------- */
static balgo_status_t ba_hex_impl(
    const uint8_t *in, size_t in_len,
    char *out, size_t out_cap, size_t *out_written,
    bool lower)
{
    const char *digits = lower ? "0123456789abcdef" : "0123456789ABCDEF";
    size_t needed = in_len * 2u;
    if (out_written) *out_written = needed;
    if (in_len > 0 && !in) return BALGO_ERR_INVALID_ARG;
    if (!out || out_cap < needed + 1u) return BALGO_ERR_BUFFER_TOO_SMALL;

    for (size_t i = 0; i < in_len; ++i) {
        uint8_t b = in[i];
        out[i * 2u]      = digits[(b >> 4u) & 0x0Fu];
        out[i * 2u + 1u] = digits[b & 0x0Fu];
    }
    out[needed] = '\0';
    return BALGO_OK;
}

BALGO_API balgo_status_t balgo_hex(const uint8_t *in, size_t in_len, char *out, size_t out_cap, size_t *out_written) {
    return ba_hex_impl(in, in_len, out, out_cap, out_written, false);
}

BALGO_API balgo_status_t balgo_hex_lower(const uint8_t *in, size_t in_len, char *out, size_t out_cap, size_t *out_written) {
    return ba_hex_impl(in, in_len, out, out_cap, out_written, true);
}

BALGO_API char *balgo_hex_alloc(const uint8_t *in, size_t in_len, bool lowercase) {
    if (in_len > 0 && !in) return NULL;
    size_t cap = in_len * 2u + 1u;
    char *buf = (char *)malloc(cap);
    if (!buf) return NULL;
    if (ba_hex_impl(in, in_len, buf, cap, NULL, lowercase) != BALGO_OK) {
        free(buf);
        return NULL;
    }
    return buf;
}

static int ba_hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

BALGO_API balgo_status_t balgo_unhex(
    const char *hex_in, size_t hex_len,
    uint8_t *out, size_t out_cap, size_t *out_written)
{
    if (hex_len > 0 && !hex_in) return BALGO_ERR_INVALID_ARG;
    /* Validate non-hex characters first or odd length, matching Boost.Hex */
    for (size_t i = 0; i < hex_len; ++i) {
        if (ba_hex_nibble(hex_in[i]) < 0) {
            if (out_written) *out_written = 0;
            return BALGO_ERR_NON_HEX_INPUT;
        }
    }
    if ((hex_len & 1u) != 0) {
        if (out_written) *out_written = 0;
        return BALGO_ERR_NOT_ENOUGH_INPUT;
    }

    size_t needed = hex_len / 2u;
    if (out_written) *out_written = needed;
    if (needed == 0) return BALGO_OK;
    if (!out || out_cap < needed) return BALGO_ERR_BUFFER_TOO_SMALL;

    for (size_t i = 0; i < needed; ++i) {
        int hi = ba_hex_nibble(hex_in[i * 2u]);
        int lo = ba_hex_nibble(hex_in[i * 2u + 1u]);
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return BALGO_OK;
}

BALGO_API uint8_t *balgo_unhex_alloc(
    const char *hex_in, size_t hex_len,
    size_t *out_len, balgo_status_t *out_status)
{
    if (out_len) *out_len = 0;
    size_t needed = 0;
    balgo_status_t st = balgo_unhex(hex_in, hex_len, NULL, 0, &needed);
    if (st != BALGO_OK && st != BALGO_ERR_BUFFER_TOO_SMALL) {
        if (out_status) *out_status = st;
        return NULL;
    }
    uint8_t *buf = (uint8_t *)malloc(needed > 0 ? needed : 1u);
    if (!buf) {
        if (out_status) *out_status = BALGO_ERR_ALLOC;
        return NULL;
    }
    st = balgo_unhex(hex_in, hex_len, buf, needed > 0 ? needed : 1u, out_len);
    if (out_status) *out_status = st;
    if (st != BALGO_OK) {
        free(buf);
        return NULL;
    }
    return buf;
}
/* --- End balgo_numeric_util.c --- */

/* --- Begin balgo_string.c --- */
/*
 * balgo_string.c - Boost.StringAlgorithms (<boost/algorithm/string.hpp>) in pure C
 *
 * Covers:
 *   - case_conv.hpp: to_upper, to_lower (+ _copy)
 *   - trim.hpp & trim_all.hpp: trim_left, trim_right, trim, trim_if, trim_any_of, trim_all
 *   - predicate.hpp: starts_with, ends_with, contains, equals, lexicographical_compare, all (+ i*)
 *   - find.hpp: find_first, find_last, find_nth (incl. negative nth), find_head, find_tail (+ i*)
 *   - replace.hpp & erase.hpp: replace_* and erase_* (first, last, nth, all, head, tail + i*)
 *   - split.hpp & join.hpp: split_any_of (token_compress), split_substr, join, join_sv, join_if
 */


static char *ba_strdup_range(const char *s, size_t len) {
    char *out = (char *)malloc(len + 1u);
    if (!out) return NULL;
    if (len > 0) memcpy(out, s, len);
    out[len] = '\0';
    return out;
}

static bool ba_memeq_os(const char *a, const char *b, size_t n, bool icase) {
    if (!icase) return (n == 0) || (memcmp(a, b, n) == 0);
    for (size_t i = 0; i < n; ++i) {
        if (ba_ascii_tolower((unsigned char)a[i]) != ba_ascii_tolower((unsigned char)b[i])) {
            return false;
        }
    }
    return true;
}

/* -------------------------------------------------------------------------
 * 1. Case Conversion
 * ------------------------------------------------------------------------- */
BALGO_API void balgo_str_to_upper(char *str) {
    if (!str) return;
    for (; *str; ++str) {
        *str = (char)ba_ascii_toupper((unsigned char)*str);
    }
}

BALGO_API void balgo_str_to_lower(char *str) {
    if (!str) return;
    for (; *str; ++str) {
        *str = (char)ba_ascii_tolower((unsigned char)*str);
    }
}

BALGO_API char *balgo_str_to_upper_copy(const char *str) {
    if (!str) return NULL;
    char *cp = ba_strdup_range(str, strlen(str));
    balgo_str_to_upper(cp);
    return cp;
}

BALGO_API char *balgo_str_to_lower_copy(const char *str) {
    if (!str) return NULL;
    char *cp = ba_strdup_range(str, strlen(str));
    balgo_str_to_lower(cp);
    return cp;
}

/* -------------------------------------------------------------------------
 * 2. Trimming (trim, trim_left, trim_right, trim_if, trim_any_of, trim_all)
 * ------------------------------------------------------------------------- */
static bool ba_pred_isspace(unsigned char ch, void *ctx) {
    (void)ctx;
    return ba_ascii_isspace(ch);
}

static bool ba_pred_any_of_map(unsigned char ch, void *ctx) {
    const uint8_t *map = (const uint8_t *)ctx;
    return (map[ch >> 3] & (uint8_t)(1u << (ch & 7u))) != 0;
}

static void ba_build_charmap(uint8_t map[32], const char *chars) {
    memset(map, 0, 32u);
    if (!chars) return;
    for (const unsigned char *p = (const unsigned char *)chars; *p; ++p) {
        map[*p >> 3] = (uint8_t)(map[*p >> 3] | (uint8_t)(1u << (*p & 7u)));
    }
}

static void ba_trim_left_if_impl(char *str, balgo_char_pred_fn pred, void *ctx) {
    if (!str || !pred) return;
    size_t len = strlen(str);
    size_t i = 0;
    while (i < len && pred((unsigned char)str[i], ctx)) i++;
    if (i > 0) memmove(str, str + i, len - i + 1u);
}

static void ba_trim_right_if_impl(char *str, balgo_char_pred_fn pred, void *ctx) {
    if (!str || !pred) return;
    size_t len = strlen(str);
    while (len > 0 && pred((unsigned char)str[len - 1u], ctx)) {
        len--;
    }
    str[len] = '\0';
}

BALGO_API void balgo_str_trim_left(char *str) {
    ba_trim_left_if_impl(str, ba_pred_isspace, NULL);
}

BALGO_API void balgo_str_trim_right(char *str) {
    ba_trim_right_if_impl(str, ba_pred_isspace, NULL);
}

BALGO_API void balgo_str_trim_if(char *str, balgo_char_pred_fn pred, void *ctx) {
    if (!str || !pred) return;
    ba_trim_right_if_impl(str, pred, ctx);
    ba_trim_left_if_impl(str, pred, ctx);
}

BALGO_API void balgo_str_trim(char *str) {
    balgo_str_trim_if(str, ba_pred_isspace, NULL);
}

BALGO_API char *balgo_str_trim_left_copy(const char *str) {
    if (!str) return NULL;
    while (*str && ba_ascii_isspace((unsigned char)*str)) str++;
    return ba_strdup_range(str, strlen(str));
}

BALGO_API char *balgo_str_trim_right_copy(const char *str) {
    if (!str) return NULL;
    size_t len = strlen(str);
    while (len > 0 && ba_ascii_isspace((unsigned char)str[len - 1u])) len--;
    return ba_strdup_range(str, len);
}

BALGO_API char *balgo_str_trim_copy_if(const char *str, balgo_char_pred_fn pred, void *ctx) {
    if (!str || !pred) return NULL;
    size_t len = strlen(str);
    size_t lo = 0;
    while (lo < len && pred((unsigned char)str[lo], ctx)) lo++;
    while (len > lo && pred((unsigned char)str[len - 1u], ctx)) len--;
    return ba_strdup_range(str + lo, len - lo);
}

BALGO_API char *balgo_str_trim_copy(const char *str) {
    return balgo_str_trim_copy_if(str, ba_pred_isspace, NULL);
}

BALGO_API void balgo_str_trim_any_of(char *str, const char *chars) {
    uint8_t map[32];
    ba_build_charmap(map, chars);
    balgo_str_trim_if(str, ba_pred_any_of_map, map);
}

BALGO_API char *balgo_str_trim_copy_any_of(const char *str, const char *chars) {
    uint8_t map[32];
    ba_build_charmap(map, chars);
    return balgo_str_trim_copy_if(str, ba_pred_any_of_map, map);
}

BALGO_API void balgo_str_trim_all(char *str) {
    if (!str) return;
    size_t r = 0, w = 0;
    while (str[r] && ba_ascii_isspace((unsigned char)str[r])) r++;
    bool in_ws = false;
    for (; str[r]; ++r) {
        if (ba_ascii_isspace((unsigned char)str[r])) {
            in_ws = true;
        } else {
            if (in_ws && w > 0) {
                str[w++] = ' ';
            }
            in_ws = false;
            str[w++] = str[r];
        }
    }
    str[w] = '\0';
}

BALGO_API char *balgo_str_trim_all_copy(const char *str) {
    if (!str) return NULL;
    char *cp = ba_strdup_range(str, strlen(str));
    balgo_str_trim_all(cp);
    return cp;
}

/* -------------------------------------------------------------------------
 * 3. String Predicates
 * ------------------------------------------------------------------------- */
static bool ba_starts_with_impl(const char *input, const char *test, bool icase) {
    if (!input || !test) return false;
    size_t ilen = strlen(input);
    size_t tlen = strlen(test);
    if (tlen > ilen) return false;
    return ba_memeq_os(input, test, tlen, icase);
}

static bool ba_ends_with_impl(const char *input, const char *test, bool icase) {
    if (!input || !test) return false;
    size_t ilen = strlen(input);
    size_t tlen = strlen(test);
    if (tlen > ilen) return false;
    return ba_memeq_os(input + (ilen - tlen), test, tlen, icase);
}

BALGO_API bool balgo_str_starts_with(const char *input, const char *test) {
    return ba_starts_with_impl(input, test, false);
}

BALGO_API bool balgo_str_istarts_with(const char *input, const char *test) {
    return ba_starts_with_impl(input, test, true);
}

BALGO_API bool balgo_str_ends_with(const char *input, const char *test) {
    return ba_ends_with_impl(input, test, false);
}

BALGO_API bool balgo_str_iends_with(const char *input, const char *test) {
    return ba_ends_with_impl(input, test, true);
}

BALGO_API bool balgo_str_contains(const char *input, const char *test) {
    return balgo_str_find_first(input, test).found;
}

BALGO_API bool balgo_str_icontains(const char *input, const char *test) {
    return balgo_str_ifind_first(input, test).found;
}

BALGO_API bool balgo_str_equals(const char *a, const char *b) {
    if (!a || !b) return a == b;
    return strcmp(a, b) == 0;
}

BALGO_API bool balgo_str_iequals(const char *a, const char *b) {
    if (!a || !b) return a == b;
    size_t la = strlen(a);
    size_t lb = strlen(b);
    return (la == lb) && ba_memeq_os(a, b, la, true);
}

BALGO_API bool balgo_str_lexicographical_compare(const char *a, const char *b) {
    if (!a || !b) return (!a && b != NULL);
    return strcmp(a, b) < 0;
}

BALGO_API bool balgo_str_ilexicographical_compare(const char *a, const char *b) {
    if (!a || !b) return (!a && b != NULL);
    while (*a && *b) {
        unsigned char ca = ba_ascii_tolower((unsigned char)*a);
        unsigned char cb = ba_ascii_tolower((unsigned char)*b);
        if (ca != cb) return ca < cb;
        a++;
        b++;
    }
    return (*a == '\0') && (*b != '\0');
}

BALGO_API bool balgo_str_all(const char *str, balgo_char_pred_fn pred, void *ctx) {
    if (!str || !pred) return false;
    for (const unsigned char *p = (const unsigned char *)str; *p; ++p) {
        if (!pred(*p, ctx)) return false;
    }
    return true;
}

/* -------------------------------------------------------------------------
 * 4. String Finders
 * ------------------------------------------------------------------------- */
static balgo_sv_t ba_find_first_range(const char *s, size_t slen, const char *pat, size_t plen, bool icase) {
    balgo_sv_t nf = { s ? s + slen : NULL, 0, false };
    if (!s || !pat) return nf;
    if (plen == 0) {
        balgo_sv_t empty = { s, 0, true };
        return empty;
    }
    if (plen > slen) return nf;

    if (!icase) {
        /* Use Boyer-Moore-Horspool for larger patterns, direct scan for short */
        if (plen >= 4u && slen >= 32u) {
            balgo_index_range_t r = balgo_boyer_moore_horspool_search(s, slen, pat, plen, 1u, NULL, NULL, NULL);
            if (r.first == slen) return nf;
            balgo_sv_t hit = { s + r.first, plen, true };
            return hit;
        }
        unsigned char first = (unsigned char)pat[0];
        for (size_t i = 0; i <= slen - plen; ++i) {
            if ((unsigned char)s[i] == first && memcmp(s + i, pat, plen) == 0) {
                balgo_sv_t hit = { s + i, plen, true };
                return hit;
            }
        }
        return nf;
    }

    unsigned char first_lo = ba_ascii_tolower((unsigned char)pat[0]);
    for (size_t i = 0; i <= slen - plen; ++i) {
        if (ba_ascii_tolower((unsigned char)s[i]) == first_lo &&
            ba_memeq_os(s + i, pat, plen, true)) {
            balgo_sv_t hit = { s + i, plen, true };
            return hit;
        }
    }
    return nf;
}

static balgo_sv_t ba_find_last_impl(const char *input, const char *search, bool icase) {
    balgo_sv_t nf = { NULL, 0, false };
    if (!input || !search) return nf;
    size_t ilen = strlen(input);
    size_t slen = strlen(search);
    nf.data = input + ilen;
    if (slen == 0) {
        balgo_sv_t empty = { input + ilen, 0, true };
        return empty;
    }
    if (slen > ilen) return nf;

    for (size_t i = ilen - slen + 1u; i > 0; --i) {
        if (ba_memeq_os(input + (i - 1u), search, slen, icase)) {
            balgo_sv_t hit = { input + (i - 1u), slen, true };
            return hit;
        }
    }
    return nf;
}

static balgo_sv_t ba_find_nth_impl(const char *input, const char *search, int nth, bool icase) {
    balgo_sv_t nf = { NULL, 0, false };
    if (!input || !search) return nf;
    size_t ilen = strlen(input);
    size_t slen = strlen(search);
    nf.data = input + ilen;
    if (slen == 0 || slen > ilen) return nf;

    if (nth >= 0) {
        const char *cur = input;
        size_t rem = ilen;
        for (int k = 0; k <= nth; ++k) {
            balgo_sv_t hit = ba_find_first_range(cur, rem, search, slen, icase);
            if (!hit.found) return nf;
            if (k == nth) return hit;
            size_t adv = (size_t)(hit.data - cur) + slen;
            cur += adv;
            rem -= adv;
        }
        return nf;
    } else {
        /* Negative nth: -1 is last, -2 is second-to-last non-overlapping from back */
        int target = -nth - 1;
        size_t limit = ilen;
        for (int k = 0; k <= target; ++k) {
            if (limit < slen) return nf;
            bool found_one = false;
            size_t hit_pos = 0;
            for (size_t i = limit - slen + 1u; i > 0; --i) {
                if (ba_memeq_os(input + (i - 1u), search, slen, icase)) {
                    hit_pos = i - 1u;
                    found_one = true;
                    break;
                }
            }
            if (!found_one) return nf;
            if (k == target) {
                balgo_sv_t hit = { input + hit_pos, slen, true };
                return hit;
            }
            limit = hit_pos;
        }
        return nf;
    }
}

BALGO_API balgo_sv_t balgo_str_find_first(const char *input, const char *search) {
    if (!input || !search) { balgo_sv_t nf = { NULL, 0, false }; return nf; }
    return ba_find_first_range(input, strlen(input), search, strlen(search), false);
}

BALGO_API balgo_sv_t balgo_str_ifind_first(const char *input, const char *search) {
    if (!input || !search) { balgo_sv_t nf = { NULL, 0, false }; return nf; }
    return ba_find_first_range(input, strlen(input), search, strlen(search), true);
}

BALGO_API balgo_sv_t balgo_str_find_last(const char *input, const char *search) {
    return ba_find_last_impl(input, search, false);
}

BALGO_API balgo_sv_t balgo_str_ifind_last(const char *input, const char *search) {
    return ba_find_last_impl(input, search, true);
}

BALGO_API balgo_sv_t balgo_str_find_nth(const char *input, const char *search, int nth) {
    return ba_find_nth_impl(input, search, nth, false);
}

BALGO_API balgo_sv_t balgo_str_ifind_nth(const char *input, const char *search, int nth) {
    return ba_find_nth_impl(input, search, nth, true);
}

BALGO_API balgo_sv_t balgo_str_find_head(const char *input, size_t n) {
    if (!input) { balgo_sv_t nf = { NULL, 0, false }; return nf; }
    size_t len = strlen(input);
    if (n > len) n = len;
    balgo_sv_t res = { input, n, true };
    return res;
}

BALGO_API balgo_sv_t balgo_str_find_tail(const char *input, size_t n) {
    if (!input) { balgo_sv_t nf = { NULL, 0, false }; return nf; }
    size_t len = strlen(input);
    if (n > len) n = len;
    balgo_sv_t res = { input + (len - n), n, true };
    return res;
}

/* -------------------------------------------------------------------------
 * 5. Replace & Erase
 * ------------------------------------------------------------------------- */
static char *ba_splice_sv(const char *input, balgo_sv_t target, const char *format) {
    if (!input || !format) return NULL;
    size_t ilen = strlen(input);
    if (!target.found) return ba_strdup_range(input, ilen);

    size_t prefix_len = (size_t)(target.data - input);
    size_t suffix_off = prefix_len + target.len;
    size_t suffix_len = ilen - suffix_off;
    size_t flen = strlen(format);

    char *out = (char *)malloc(prefix_len + flen + suffix_len + 1u);
    if (!out) return NULL;
    if (prefix_len > 0) memcpy(out, input, prefix_len);
    if (flen > 0) memcpy(out + prefix_len, format, flen);
    if (suffix_len > 0) memcpy(out + prefix_len + flen, input + suffix_off, suffix_len);
    out[prefix_len + flen + suffix_len] = '\0';
    return out;
}

static char *ba_replace_all_impl(const char *input, const char *search, const char *format, bool icase) {
    if (!input || !search || !format) return NULL;
    size_t ilen = strlen(input);
    size_t slen = strlen(search);
    size_t flen = strlen(format);
    if (slen == 0 || slen > ilen) return ba_strdup_range(input, ilen);

    size_t cap = ilen + 32u;
    char *out = (char *)malloc(cap);
    if (!out) return NULL;
    size_t olen = 0;

    const char *cur = input;
    size_t rem = ilen;
    while (rem >= slen) {
        balgo_sv_t hit = ba_find_first_range(cur, rem, search, slen, icase);
        if (!hit.found) break;

        size_t pre = (size_t)(hit.data - cur);
        size_t need = olen + pre + flen + rem + 1u;
        if (need > cap) {
            while (cap < need) cap *= 2u;
            char *no = (char *)realloc(out, cap);
            if (!no) { free(out); return NULL; }
            out = no;
        }
        if (pre > 0) {
            memcpy(out + olen, cur, pre);
            olen += pre;
        }
        if (flen > 0) {
            memcpy(out + olen, format, flen);
            olen += flen;
        }
        cur += pre + slen;
        rem -= pre + slen;
    }

    if (olen + rem + 1u > cap) {
        char *no = (char *)realloc(out, olen + rem + 1u);
        if (!no) { free(out); return NULL; }
        out = no;
    }
    if (rem > 0) {
        memcpy(out + olen, cur, rem);
        olen += rem;
    }
    out[olen] = '\0';
    return out;
}

BALGO_API char *balgo_str_replace_first_copy(const char *input, const char *search, const char *format) {
    return ba_splice_sv(input, balgo_str_find_first(input, search), format);
}

BALGO_API char *balgo_str_ireplace_first_copy(const char *input, const char *search, const char *format) {
    return ba_splice_sv(input, balgo_str_ifind_first(input, search), format);
}

BALGO_API char *balgo_str_replace_last_copy(const char *input, const char *search, const char *format) {
    return ba_splice_sv(input, balgo_str_find_last(input, search), format);
}

BALGO_API char *balgo_str_ireplace_last_copy(const char *input, const char *search, const char *format) {
    return ba_splice_sv(input, balgo_str_ifind_last(input, search), format);
}

BALGO_API char *balgo_str_replace_nth_copy(const char *input, const char *search, int nth, const char *format) {
    return ba_splice_sv(input, balgo_str_find_nth(input, search, nth), format);
}

BALGO_API char *balgo_str_ireplace_nth_copy(const char *input, const char *search, int nth, const char *format) {
    return ba_splice_sv(input, balgo_str_ifind_nth(input, search, nth), format);
}

BALGO_API char *balgo_str_replace_all_copy(const char *input, const char *search, const char *format) {
    return ba_replace_all_impl(input, search, format, false);
}

BALGO_API char *balgo_str_ireplace_all_copy(const char *input, const char *search, const char *format) {
    return ba_replace_all_impl(input, search, format, true);
}

BALGO_API char *balgo_str_replace_head_copy(const char *input, size_t n, const char *format) {
    return ba_splice_sv(input, balgo_str_find_head(input, n), format);
}

BALGO_API char *balgo_str_replace_tail_copy(const char *input, size_t n, const char *format) {
    return ba_splice_sv(input, balgo_str_find_tail(input, n), format);
}

BALGO_API char *balgo_str_erase_first_copy(const char *input, const char *search) {
    return balgo_str_replace_first_copy(input, search, "");
}

BALGO_API char *balgo_str_ierase_first_copy(const char *input, const char *search) {
    return balgo_str_ireplace_first_copy(input, search, "");
}

BALGO_API char *balgo_str_erase_last_copy(const char *input, const char *search) {
    return balgo_str_replace_last_copy(input, search, "");
}

BALGO_API char *balgo_str_ierase_last_copy(const char *input, const char *search) {
    return balgo_str_ireplace_last_copy(input, search, "");
}

BALGO_API char *balgo_str_erase_nth_copy(const char *input, const char *search, int nth) {
    return balgo_str_replace_nth_copy(input, search, nth, "");
}

BALGO_API char *balgo_str_ierase_nth_copy(const char *input, const char *search, int nth) {
    return balgo_str_ireplace_nth_copy(input, search, nth, "");
}

BALGO_API char *balgo_str_erase_all_copy(const char *input, const char *search) {
    return balgo_str_replace_all_copy(input, search, "");
}

BALGO_API char *balgo_str_ierase_all_copy(const char *input, const char *search) {
    return balgo_str_ireplace_all_copy(input, search, "");
}

BALGO_API char *balgo_str_erase_head_copy(const char *input, size_t n) {
    return balgo_str_replace_head_copy(input, n, "");
}

BALGO_API char *balgo_str_erase_tail_copy(const char *input, size_t n) {
    return balgo_str_replace_tail_copy(input, n, "");
}

/* -------------------------------------------------------------------------
 * 6. Split & Join
 * ------------------------------------------------------------------------- */
static bool ba_push_sv(balgo_sv_t **arr, size_t *cnt, size_t *cap, const char *p, size_t len) {
    if (*cnt == *cap) {
        size_t ncap = (*cap == 0) ? 8u : (*cap * 2u);
        balgo_sv_t *na = (balgo_sv_t *)realloc(*arr, ncap * sizeof(balgo_sv_t));
        if (!na) return false;
        *arr = na;
        *cap = ncap;
    }
    (*arr)[*cnt].data = p;
    (*arr)[*cnt].len = len;
    (*arr)[*cnt].found = true;
    (*cnt)++;
    return true;
}

BALGO_API balgo_sv_t *balgo_str_split_any_of(
    const char *input,
    const char *delims,
    bool        token_compress,
    size_t     *out_count)
{
    if (out_count) *out_count = 0;
    if (!input || !delims) return NULL;

    uint8_t map[32];
    ba_build_charmap(map, delims);

    balgo_sv_t *arr = NULL;
    size_t cnt = 0, cap = 0;

    const char *tok_start = input;
    const char *p = input;
    while (*p) {
        if (ba_pred_any_of_map((unsigned char)*p, map)) {
            if (!ba_push_sv(&arr, &cnt, &cap, tok_start, (size_t)(p - tok_start))) {
                free(arr);
                return NULL;
            }
            p++;
            if (token_compress) {
                while (*p && ba_pred_any_of_map((unsigned char)*p, map)) p++;
            }
            tok_start = p;
        } else {
            p++;
        }
    }

    if (!ba_push_sv(&arr, &cnt, &cap, tok_start, (size_t)(p - tok_start))) {
        free(arr);
        return NULL;
    }
    if (out_count) *out_count = cnt;
    return arr;
}

BALGO_API balgo_sv_t *balgo_str_split_substr(
    const char *input,
    const char *delim_substr,
    bool        case_insensitive,
    size_t     *out_count)
{
    if (out_count) *out_count = 0;
    if (!input || !delim_substr) return NULL;

    size_t ilen = strlen(input);
    size_t dlen = strlen(delim_substr);

    balgo_sv_t *arr = NULL;
    size_t cnt = 0, cap = 0;

    if (dlen == 0) {
        if (!ba_push_sv(&arr, &cnt, &cap, input, ilen)) return NULL;
        if (out_count) *out_count = cnt;
        return arr;
    }

    const char *cur = input;
    size_t rem = ilen;
    while (rem >= dlen) {
        balgo_sv_t hit = ba_find_first_range(cur, rem, delim_substr, dlen, case_insensitive);
        if (!hit.found) break;
        size_t tlen = (size_t)(hit.data - cur);
        if (!ba_push_sv(&arr, &cnt, &cap, cur, tlen)) {
            free(arr);
            return NULL;
        }
        cur += tlen + dlen;
        rem -= tlen + dlen;
    }

    if (!ba_push_sv(&arr, &cnt, &cap, cur, rem)) {
        free(arr);
        return NULL;
    }
    if (out_count) *out_count = cnt;
    return arr;
}

BALGO_API char *balgo_str_join_if(
    const char *const *parts,
    size_t             count,
    const char        *sep,
    bool             (*pred)(const char *part, void *ctx),
    void              *ctx)
{
    if (count > 0 && !parts) return NULL;
    if (!sep) sep = "";
    size_t slen = strlen(sep);

    size_t total_len = 0;
    size_t kept = 0;
    for (size_t i = 0; i < count; ++i) {
        const char *p = parts[i] ? parts[i] : "";
        if (pred && !pred(p, ctx)) continue;
        if (kept > 0) total_len += slen;
        total_len += strlen(p);
        kept++;
    }

    char *out = (char *)malloc(total_len + 1u);
    if (!out) return NULL;

    size_t pos = 0;
    size_t emitted = 0;
    for (size_t i = 0; i < count; ++i) {
        const char *p = parts[i] ? parts[i] : "";
        if (pred && !pred(p, ctx)) continue;
        if (emitted > 0 && slen > 0) {
            memcpy(out + pos, sep, slen);
            pos += slen;
        }
        size_t plen = strlen(p);
        if (plen > 0) {
            memcpy(out + pos, p, plen);
            pos += plen;
        }
        emitted++;
    }
    out[pos] = '\0';
    return out;
}

BALGO_API char *balgo_str_join(const char *const *parts, size_t count, const char *sep) {
    return balgo_str_join_if(parts, count, sep, NULL, NULL);
}

BALGO_API char *balgo_str_join_sv(const balgo_sv_t *parts, size_t count, const char *sep) {
    if (count > 0 && !parts) return NULL;
    if (!sep) sep = "";
    size_t slen = strlen(sep);

    size_t total_len = 0;
    for (size_t i = 0; i < count; ++i) {
        if (i > 0) total_len += slen;
        total_len += parts[i].len;
    }

    char *out = (char *)malloc(total_len + 1u);
    if (!out) return NULL;

    size_t pos = 0;
    for (size_t i = 0; i < count; ++i) {
        if (i > 0 && slen > 0) {
            memcpy(out + pos, sep, slen);
            pos += slen;
        }
        if (parts[i].len > 0 && parts[i].data) {
            memcpy(out + pos, parts[i].data, parts[i].len);
            pos += parts[i].len;
        }
    }
    out[pos] = '\0';
    return out;
}
/* --- End balgo_string.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BALGO_IMPLEMENTATION_INCLUDED */
#endif /* BALGO_IMPLEMENTATION */
