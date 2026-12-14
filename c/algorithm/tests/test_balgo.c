/*
 * test_balgo.c - Comprehensive test suite for balgo (c/algorithm)
 *
 * Compiled twice:
 *   1. Dynamically linked against build/libbalgo.so
 *   2. Standalone single-header-only via #define BALGO_HEADER_ONLY
 */

#ifdef USE_SINGLE_HEADER
#  define BALGO_HEADER_ONLY
#endif
#include "balgo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_tests_run = 0;
static int g_tests_failed = 0;

#define CHECK(cond) do { \
    g_tests_run++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond); \
        g_tests_failed++; \
    } \
} while (0)

#define CHECK_STR(actual, expected) do { \
    g_tests_run++; \
    const char *_a = (actual); \
    const char *_e = (expected); \
    if (!_a || strcmp(_a, _e) != 0) { \
        fprintf(stderr, "FAIL [%s:%d]: got \"%s\", expected \"%s\"\n", \
                __FILE__, __LINE__, _a ? _a : "(null)", _e); \
        g_tests_failed++; \
    } \
} while (0)

/* Helpers for predicate / binary callbacks */
static bool pred_is_even_i32(const void *el, void *ctx) {
    (void)ctx;
    return (*(const int32_t *)el % 2) == 0;
}

static bool pred_gt_threshold_i32(const void *el, void *ctx) {
    int32_t thresh = *(const int32_t *)ctx;
    return *(const int32_t *)el > thresh;
}

static bool eq_icase_char(const void *a, const void *b, void *ctx) {
    (void)ctx;
    unsigned char ca = *(const unsigned char *)a;
    unsigned char cb = *(const unsigned char *)b;
    if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca + ('a' - 'A'));
    if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb + ('a' - 'A'));
    return ca == cb;
}

static uint64_t hash_icase_char(const void *el, void *ctx) {
    (void)ctx;
    unsigned char c = *(const unsigned char *)el;
    if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + ('a' - 'A'));
    return (uint64_t)c * 2654435761ULL;
}

static void test_searching_algorithms(void) {
    const char *text = "ABABABABAC_ANPANMAN_CBC_EXAMPLE";

    /* String helpers across BM, BMH, KMP */
    CHECK(balgo_bm_search_str(text, "ANPANMAN") == text + 11);
    CHECK(balgo_bmh_search_str(text, "ANPANMAN") == text + 11);
    CHECK(balgo_kmp_search_str(text, "ANPANMAN") == text + 11);

    CHECK(balgo_bm_search_str(text, "ABABAC") == text + 4);
    CHECK(balgo_bmh_search_str(text, "ABABAC") == text + 4);
    CHECK(balgo_kmp_search_str(text, "ABABAC") == text + 4);

    CHECK(balgo_bm_search_str(text, "CBC") == text + 20);
    CHECK(balgo_bm_search_str(text, "EXAMPLE") == text + 24);
    CHECK(balgo_bm_search_str(text, "") == text);
    CHECK(balgo_bm_search_str(text, "MISSING") == NULL);
    CHECK(balgo_bmh_search_str(text, "MISSING") == NULL);
    CHECK(balgo_kmp_search_str(text, "MISSING") == NULL);

    /* Non-byte integer sequence searching (uses hash skip table in BM / BMH) */
    const int32_t nums[] = { 10, 20, 10, 20, 30, 40, 10, 20, 30, 50 };
    const int32_t pat[]  = { 10, 20, 30, 50 };
    balgo_index_range_t r1 = balgo_boyer_moore_search(nums, 10, pat, 4, sizeof(int32_t), NULL, NULL, NULL);
    balgo_index_range_t r2 = balgo_boyer_moore_horspool_search(nums, 10, pat, 4, sizeof(int32_t), NULL, NULL, NULL);
    balgo_index_range_t r3 = balgo_knuth_morris_pratt_search(nums, 10, pat, 4, sizeof(int32_t), NULL, NULL);
    CHECK(r1.first == 6 && r1.second == 10);
    CHECK(r2.first == 6 && r2.second == 10);
    CHECK(r3.first == 6 && r3.second == 10);

    /* Custom case-insensitive equality both WITH hash and WITHOUT hash */
    const char *mixed = "xxHeLLo_WoRLDzz";
    const char *q     = "hello_world";
    r1 = balgo_boyer_moore_search(mixed, strlen(mixed), q, strlen(q), 1, eq_icase_char, hash_icase_char, NULL);
    r2 = balgo_boyer_moore_search(mixed, strlen(mixed), q, strlen(q), 1, eq_icase_char, NULL, NULL);
    r3 = balgo_boyer_moore_horspool_search(mixed, strlen(mixed), q, strlen(q), 1, eq_icase_char, NULL, NULL);
    balgo_index_range_t r4 = balgo_knuth_morris_pratt_search(mixed, strlen(mixed), q, strlen(q), 1, eq_icase_char, NULL);
    CHECK(r1.first == 2 && r1.second == 13);
    CHECK(r2.first == 2 && r2.second == 13);
    CHECK(r3.first == 2 && r3.second == 13);
    CHECK(r4.first == 2 && r4.second == 13);
}

static void test_quantifiers_and_find_extensions(void) {
    const int32_t evens[] = { 2, 4, 6, 8 };
    const int32_t mixed[] = { 1, 3, 4, 7, 9 };
    const int32_t two_e[] = { 1, 2, 4, 7 };
    const int32_t fives[] = { 5, 5, 5 };

    CHECK(balgo_all_of(evens, 4, sizeof(int32_t), pred_is_even_i32, NULL));
    CHECK(balgo_all_of(NULL, 0, sizeof(int32_t), pred_is_even_i32, NULL));
    CHECK(!balgo_any_of(NULL, 0, sizeof(int32_t), pred_is_even_i32, NULL));
    CHECK(balgo_none_of(NULL, 0, sizeof(int32_t), pred_is_even_i32, NULL));
    CHECK(!balgo_one_of(NULL, 0, sizeof(int32_t), pred_is_even_i32, NULL));

    CHECK(balgo_any_of(mixed, 5, sizeof(int32_t), pred_is_even_i32, NULL));
    CHECK(balgo_one_of(mixed, 5, sizeof(int32_t), pred_is_even_i32, NULL));
    CHECK(!balgo_one_of(two_e, 4, sizeof(int32_t), pred_is_even_i32, NULL));

    int32_t v5 = 5, v4 = 4, v99 = 99;
    CHECK(balgo_all_of_equal(fives, 3, sizeof(int32_t), &v5, NULL, NULL));
    CHECK(balgo_one_of_equal(mixed, 5, sizeof(int32_t), &v4, NULL, NULL));
    CHECK(balgo_none_of_equal(mixed, 5, sizeof(int32_t), &v99, NULL, NULL));

    /* find_not / find_if_not / find_backward family */
    const int32_t seq[] = { 5, 5, 8, 5, 9, 5 };
    CHECK(balgo_find_not(seq, 6, sizeof(int32_t), &v5, NULL, NULL) == 2);
    CHECK(balgo_find_if_not(evens, 4, sizeof(int32_t), pred_is_even_i32, NULL) == 4);
    CHECK(balgo_find_backward(seq, 6, sizeof(int32_t), &v5, NULL, NULL) == 5);
    CHECK(balgo_find_not_backward(seq, 6, sizeof(int32_t), &v5, NULL, NULL) == 4);
    CHECK(balgo_find_if_backward(seq, 6, sizeof(int32_t), pred_is_even_i32, NULL) == 2);
    CHECK(balgo_find_if_not_backward(evens, 4, sizeof(int32_t), pred_is_even_i32, NULL) == 4);
}

typedef struct tagged_val {
    int32_t val;
    int32_t id;
} tagged_val_t;

static bool pred_tagged_even(const void *el, void *ctx) {
    (void)ctx;
    return (((const tagged_val_t *)el)->val % 2) == 0;
}

static void test_sorting_partition_gather_copy_iota(void) {
    const int32_t inc[]    = { 1, 2, 2, 5, 9 };
    const int32_t strict[] = { 1, 2, 5, 9 };
    const int32_t dec[]    = { 9, 5, 5, 1 };
    const int32_t sdec[]   = { 9, 5, 2, 1 };
    const int32_t unsrt[]  = { 1, 3, 5, 2, 8 };

    CHECK(balgo_is_sorted(inc, 5, sizeof(int32_t), balgo_cmp_i32, NULL));
    CHECK(balgo_is_increasing(inc, 5, sizeof(int32_t), balgo_cmp_i32, NULL));
    CHECK(!balgo_is_strictly_increasing(inc, 5, sizeof(int32_t), balgo_cmp_i32, NULL));
    CHECK(balgo_is_strictly_increasing(strict, 4, sizeof(int32_t), balgo_cmp_i32, NULL));
    CHECK(balgo_is_decreasing(dec, 4, sizeof(int32_t), balgo_cmp_i32, NULL));
    CHECK(!balgo_is_strictly_decreasing(dec, 4, sizeof(int32_t), balgo_cmp_i32, NULL));
    CHECK(balgo_is_strictly_decreasing(sdec, 4, sizeof(int32_t), balgo_cmp_i32, NULL));
    CHECK(balgo_is_sorted_until(unsrt, 5, sizeof(int32_t), balgo_cmp_i32, NULL) == 3);

    const int32_t part[]   = { 2, 8, 4, 1, 7, 5 };
    const int32_t unpart[] = { 2, 8, 1, 7, 6, 5 };
    CHECK(balgo_is_partitioned(part, 6, sizeof(int32_t), pred_is_even_i32, NULL));
    CHECK(balgo_partition_point(part, 6, sizeof(int32_t), pred_is_even_i32, NULL) == 3);
    CHECK(!balgo_is_partitioned(unpart, 6, sizeof(int32_t), pred_is_even_i32, NULL));
    CHECK(balgo_is_partitioned_until(unpart, 6, sizeof(int32_t), pred_is_even_i32, NULL) == 4);

    int32_t t_out[6], f_out[6];
    size_t tc = 0, fc = 0;
    balgo_partition_copy(unpart, 6, sizeof(int32_t), pred_is_even_i32, NULL, t_out, &tc, f_out, &fc);
    CHECK(tc == 3 && t_out[0] == 2 && t_out[1] == 8 && t_out[2] == 6);
    CHECK(fc == 3 && f_out[0] == 1 && f_out[1] == 7 && f_out[2] == 5);

    /* Gather around pivot = 4, verifying relative order stability */
    tagged_val_t items[8] = {
        {1, 10}, {2, 20}, {3, 30}, {4, 40}, /* prefix before pivot 4 */
        {5, 50}, {6, 60}, {7, 70}, {8, 80}  /* suffix from pivot 4   */
    };
    balgo_index_range_t gr = balgo_gather(items, 8, 4, sizeof(tagged_val_t), pred_tagged_even, NULL);
    /* Expected layout: {1,10}, {3,30}, [ {2,20}, {4,40}, {6,60}, {8,80} ], {5,50}, {7,70} */
    CHECK(gr.first == 2 && gr.second == 6);
    const int32_t exp_ids[8] = { 10, 30, 20, 40, 60, 80, 50, 70 };
    for (int i = 0; i < 8; ++i) {
        CHECK(items[i].id == exp_ids[i]);
    }

    /* copy_n, copy_if, copy_while, copy_until & iota */
    int32_t seq[6];
    balgo_iota_i32(seq, 6, 10); /* 10, 11, 12, 13, 14, 15 */
    CHECK(seq[0] == 10 && seq[5] == 15);

    int32_t dst[6];
    int32_t thresh = 13;
    CHECK(balgo_copy_if(seq, 6, sizeof(int32_t), dst, pred_gt_threshold_i32, &thresh) == 2);
    CHECK(dst[0] == 14 && dst[1] == 15);

    size_t consumed = 0;
    CHECK(balgo_copy_until(seq, 6, sizeof(int32_t), dst, pred_gt_threshold_i32, &thresh, &consumed) == 4);
    CHECK(consumed == 4 && dst[0] == 10 && dst[3] == 13);
}

static void test_comparisons_palindrome_permutations_minmax(void) {
    const int32_t a[] = { 1, 2, 3, 2 };
    const int32_t b[] = { 1, 3, 2, 2 };
    const int32_t c[] = { 1, 2, 3 };

    CHECK(!balgo_equal(a, 4, c, 3, sizeof(int32_t), NULL, NULL));
    CHECK(balgo_equal(a, 3, c, 3, sizeof(int32_t), NULL, NULL));

    balgo_index_range_t mm = balgo_mismatch(a, 4, b, 4, sizeof(int32_t), NULL, NULL);
    CHECK(mm.first == 1 && mm.second == 1);

    CHECK(balgo_is_permutation(a, 4, b, 4, sizeof(int32_t), NULL, NULL));
    CHECK(!balgo_is_permutation(a, 4, c, 3, sizeof(int32_t), NULL, NULL));

    /* Palindrome */
    CHECK(balgo_is_palindrome_str("racecar"));
    CHECK(balgo_is_palindrome_str("abba"));
    CHECK(balgo_is_palindrome_str(""));
    CHECK(!balgo_is_palindrome_str("boost"));
    CHECK(balgo_is_palindrome("RaceCar", 7, 1, eq_icase_char, NULL));

    /* apply_permutation & apply_reverse_permutation */
    char letters[4] = { 'a', 'b', 'c', 'd' };
    const size_t perm[4] = { 2, 0, 3, 1 };
    CHECK(balgo_apply_permutation(letters, perm, 4, 1) == BALGO_OK);
    CHECK(memcmp(letters, "cadb", 4) == 0);
    CHECK(balgo_apply_reverse_permutation(letters, perm, 4, 1) == BALGO_OK);
    CHECK(memcmp(letters, "abcd", 4) == 0);

    const size_t bad_perm[3] = { 1, 1, 2 };
    CHECK(balgo_apply_permutation(letters, bad_perm, 3, 1) == BALGO_ERR_BAD_PERMUTATION);

    /* minmax_element: first min, last max on ties */
    const int32_t ties[] = { 5, 1, 9, 1, 9, 4 };
    balgo_index_range_t mm_idx = balgo_minmax_element(ties, 6, sizeof(int32_t), balgo_cmp_i32, NULL);
    CHECK(mm_idx.first == 1 && mm_idx.second == 4);
}

/* Callbacks for C++17 reduce / scan / monoid power */
static void add_i64(const void *a, const void *b, void *out, void *ctx) {
    (void)ctx;
    *(int64_t *)out = *(const int64_t *)a + *(const int64_t *)b;
}

static void mul_i64(const void *a, const void *b, void *out, void *ctx) {
    (void)ctx;
    *(int64_t *)out = *(const int64_t *)a * *(const int64_t *)b;
}

static void square_i64(const void *in, void *out, void *ctx) {
    (void)ctx;
    int64_t v = *(const int64_t *)in;
    *(int64_t *)out = v * v;
}

typedef struct mat2 {
    int64_t m[4];
} mat2_t;

static void mat2_mul(const void *a, const void *b, void *out, void *ctx) {
    (void)ctx;
    const mat2_t *A = (const mat2_t *)a;
    const mat2_t *B = (const mat2_t *)b;
    mat2_t R;
    R.m[0] = A->m[0] * B->m[0] + A->m[1] * B->m[2];
    R.m[1] = A->m[0] * B->m[1] + A->m[1] * B->m[3];
    R.m[2] = A->m[2] * B->m[0] + A->m[3] * B->m[2];
    R.m[3] = A->m[2] * B->m[1] + A->m[3] * B->m[3];
    *(mat2_t *)out = R;
}

static void test_scans_reductions_clamp_power_hex(void) {
    const int64_t v1[] = { 1, 2, 3, 4 };
    const int64_t v2[] = { 10, 20, 30, 40 };
    int64_t zero = 0, sum = 0;

    CHECK(balgo_reduce(v1, 4, sizeof(int64_t), &zero, add_i64, NULL, &sum) == BALGO_OK);
    CHECK(sum == 10);

    /* Dot product via transform_reduce: 10 + 40 + 90 + 160 = 300 */
    int64_t dot = 0;
    CHECK(balgo_transform_reduce(v1, v2, 4, sizeof(int64_t), sizeof(int64_t),
                                 &zero, mul_i64, add_i64, NULL, &dot) == BALGO_OK);
    CHECK(dot == 300);

    /* Sum of squares via transform_reduce_unary: 1 + 4 + 9 + 16 = 30 */
    int64_t sos = 0;
    CHECK(balgo_transform_reduce_unary(v1, 4, sizeof(int64_t), sizeof(int64_t),
                                       &zero, square_i64, add_i64, NULL, &sos) == BALGO_OK);
    CHECK(sos == 30);

    /* In-place inclusive_scan & exclusive_scan */
    int64_t scan_buf[4] = { 1, 2, 3, 4 };
    CHECK(balgo_inclusive_scan(scan_buf, scan_buf, 4, sizeof(int64_t), NULL, add_i64, NULL) == BALGO_OK);
    CHECK(scan_buf[0] == 1 && scan_buf[1] == 3 && scan_buf[2] == 6 && scan_buf[3] == 10);

    int64_t ex_buf[4] = { 1, 2, 3, 4 };
    int64_t init5 = 5;
    CHECK(balgo_exclusive_scan(ex_buf, ex_buf, 4, sizeof(int64_t), &init5, add_i64, NULL) == BALGO_OK);
    CHECK(ex_buf[0] == 5 && ex_buf[1] == 6 && ex_buf[2] == 8 && ex_buf[3] == 11);

    /* Clamp & is_clamped */
    CHECK(balgo_clamp_i64(-5, 0, 10) == 0);
    CHECK(balgo_clamp_i64(15, 0, 10) == 10);
    CHECK(balgo_clamp_i64(7, 0, 10) == 7);
    CHECK(balgo_is_clamped_i64(7, 0, 10));
    CHECK(!balgo_is_clamped_i64(11, 0, 10));

    /* Power: scalar & 2x2 matrix Fibonacci F_10 = 55 */
    CHECK(balgo_power_i64(3, 5) == 243);
    mat2_t fib_base = { { 1, 1, 1, 0 } };
    mat2_t fib_id   = { { 1, 0, 0, 1 } };
    mat2_t fib_10;
    CHECK(balgo_power(&fib_base, 10, sizeof(mat2_t), &fib_id, mat2_mul, NULL, &fib_10) == BALGO_OK);
    CHECK(fib_10.m[1] == 55);

    /* Hex / hex_lower / unhex + Boost error codes */
    const uint8_t raw[4] = { 0xDE, 0xAD, 0xBE, 0xEF };
    char *hu = balgo_hex_alloc(raw, 4, false);
    char *hl = balgo_hex_alloc(raw, 4, true);
    CHECK_STR(hu, "DEADBEEF");
    CHECK_STR(hl, "deadbeef");

    size_t dec_len = 0;
    balgo_status_t st = BALGO_OK;
    uint8_t *dec = balgo_unhex_alloc("DeAdBeEf", 8, &dec_len, &st);
    CHECK(st == BALGO_OK && dec_len == 4 && memcmp(dec, raw, 4) == 0);
    free(dec);
    free(hu);
    free(hl);

    uint8_t dummy[4];
    CHECK(balgo_unhex("ABC", 3, dummy, 4, NULL) == BALGO_ERR_NOT_ENOUGH_INPUT);
    CHECK(balgo_unhex("ABGZ", 4, dummy, 4, NULL) == BALGO_ERR_NON_HEX_INPUT);
}

static bool pred_nonempty_part(const char *part, void *ctx) {
    (void)ctx;
    return part && part[0] != '\0';
}

static void test_string_algorithms(void) {
    /* Case conversion & trimming */
    char *up = balgo_str_to_upper_copy("Boost Algorithm");
    char *lo = balgo_str_to_lower_copy("Boost Algorithm");
    CHECK_STR(up, "BOOST ALGORITHM");
    CHECK_STR(lo, "boost algorithm");
    free(up);
    free(lo);

    char *tr = balgo_str_trim_copy("  \t\n hello world \r\n ");
    CHECK_STR(tr, "hello world");
    free(tr);

    char *ta = balgo_str_trim_all_copy("   multiple   \t  internal   spaces  ");
    CHECK_STR(ta, "multiple internal spaces");
    free(ta);

    char *tc = balgo_str_trim_copy_any_of("---[value]---", "-[]");
    CHECK_STR(tc, "value");
    free(tc);

    /* Predicates */
    CHECK(balgo_str_starts_with("Boost.Algorithm", "Boost"));
    CHECK(balgo_str_istarts_with("Boost.Algorithm", "boost"));
    CHECK(balgo_str_ends_with("Boost.Algorithm", "Algorithm"));
    CHECK(balgo_str_iends_with("Boost.Algorithm", "ALGORITHM"));
    CHECK(balgo_str_contains("Boost.Algorithm", ".Algo"));
    CHECK(balgo_str_icontains("Boost.Algorithm", ".algo"));
    CHECK(balgo_str_iequals("Hello", "hELLo"));
    CHECK(balgo_str_ilexicographical_compare("apple", "BANANA"));

    /* Finders (including negative nth) & Replace / Erase */
    const char *sample = "one fish, two FISH, red fish, blue FISH";
    balgo_sv_t nth1 = balgo_str_ifind_nth(sample, "fish", 1);
    balgo_sv_t nth_neg2 = balgo_str_ifind_nth(sample, "fish", -2);
    CHECK(nth1.found && (nth1.data - sample) == 14);
    CHECK(nth_neg2.found && (nth_neg2.data - sample) == 24);

    char *rep_all = balgo_str_ireplace_all_copy(sample, "fish", "bird");
    CHECK_STR(rep_all, "one bird, two bird, red bird, blue bird");
    free(rep_all);

    char *er_nth = balgo_str_ierase_nth_copy(sample, ", red fish", 0);
    CHECK_STR(er_nth, "one fish, two FISH, blue FISH");
    free(er_nth);

    char *er_head = balgo_str_erase_head_copy("prefix_body", 7);
    CHECK_STR(er_head, "body");
    free(er_head);

    /* Split & Join */
    size_t sc = 0;
    balgo_sv_t *toks_off = balgo_str_split_any_of("a,,b;c", ",;", false, &sc);
    CHECK(sc == 4 && toks_off[0].len == 1 && toks_off[1].len == 0 && toks_off[2].len == 1 && toks_off[3].len == 1);
    free(toks_off);

    balgo_sv_t *toks_on = balgo_str_split_any_of("a,,b;;c", ",;", true, &sc);
    CHECK(sc == 3);
    char *rejoined = balgo_str_join_sv(toks_on, sc, "-");
    CHECK_STR(rejoined, "a-b-c");
    free(rejoined);
    free(toks_on);

    const char *parts[4] = { "alpha", "", "beta", "gamma" };
    char *joined_if = balgo_str_join_if(parts, 4, ", ", pred_nonempty_part, NULL);
    CHECK_STR(joined_if, "alpha, beta, gamma");
    free(joined_if);
}

int main(void) {
    test_searching_algorithms();
    test_quantifiers_and_find_extensions();
    test_sorting_partition_gather_copy_iota();
    test_comparisons_palindrome_permutations_minmax();
    test_scans_reductions_clamp_power_hex();
    test_string_algorithms();

    if (g_tests_failed == 0) {
        printf("PASS: All %d assertions succeeded (%s).\n",
               g_tests_run,
#ifdef USE_SINGLE_HEADER
               "single-header-only"
#else
               "shared-library"
#endif
        );
        return 0;
    } else {
        fprintf(stderr, "FAILED: %d / %d assertions failed.\n", g_tests_failed, g_tests_run);
        return 1;
    }
}
