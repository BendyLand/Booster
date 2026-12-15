#ifdef USE_SINGLE_HEADER
#  define BDBITSET_HEADER_ONLY
#  include "bdbitset.h"
#else
#  include "bdbitset.h"
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks = 0;
static int g_fails  = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond); \
        g_fails++; \
    } \
} while (0)

/* -------------------------------------------------------------------------
 * Tracking Allocator (`booster_alloc_t` / `bdbitset_alloc_t`)
 * ------------------------------------------------------------------------- */
typedef struct {
    size_t active_blocks;
    size_t active_bytes;
} track_ctx_t;

static void *track_alloc_fn(size_t bytes, size_t align, void *ctx) {
    track_ctx_t *t = (track_ctx_t *)ctx;
    if (bytes == 0u) bytes = 1u;
    if (align < 16u) align = 16u;
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) return NULL;
    uintptr_t start   = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    t->active_blocks++;
    t->active_bytes += bytes;
    return (void *)aligned;
}

static void track_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)align;
    track_ctx_t *t = (track_ctx_t *)ctx;
    if (!ptr) return;
    if (bytes == 0u) bytes = 1u;
    t->active_blocks--;
    t->active_bytes -= bytes;
    free(((void **)ptr)[-1]);
}

/* -------------------------------------------------------------------------
 * 1. Construction, High-Bit Sanitization, Dynamic Resize, & Append Block
 * ------------------------------------------------------------------------- */
static void test_lifecycle_resize_and_append(void) {
    track_ctx_t tctx = { 0u, 0u };
    bdbitset_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    CHECK(strcmp(bdbitset_err_str(BDBITSET_OK), "ok") == 0);
    CHECK(bdbitset_default_alloc() != NULL);

    /* Empty bitset vacuous truths matching boost::dynamic_bitset */
    bdbitset_t empty_bs;
    CHECK(bdbitset_init(&empty_bs, 0u, false, &talloc) == BDBITSET_OK);
    CHECK(bdbitset_empty(&empty_bs));
    CHECK(bdbitset_size(&empty_bs) == 0u);
    CHECK(bdbitset_num_blocks(&empty_bs) == 0u);
    CHECK(!bdbitset_any(&empty_bs));
    CHECK(bdbitset_none(&empty_bs));
    CHECK(bdbitset_all(&empty_bs));
    CHECK(bdbitset_count(&empty_bs) == 0u);
    CHECK(bdbitset_find_first(&empty_bs) == BDBITSET_NPOS);
    bdbitset_destroy(&empty_bs);

    /* init with initial_value=true on non-multiple-of-64 masks unused high bits */
    bdbitset_t bs;
    CHECK(bdbitset_init(&bs, 70u, true, &talloc) == BDBITSET_OK);
    CHECK(bdbitset_size(&bs) == 70u);
    CHECK(bdbitset_num_blocks(&bs) == 2u);
    CHECK(bdbitset_count(&bs) == 70u);
    CHECK(bdbitset_all(&bs));
    CHECK(bdbitset_raw_blocks(&bs)[1] == UINT64_C(0x3f));

    /* flip_all -> all 0, flip_all again -> all 70 bits 1 (high bits still 0!) */
    CHECK(bdbitset_flip_all(&bs) == BDBITSET_OK);
    CHECK(bdbitset_none(&bs));
    CHECK(bdbitset_count(&bs) == 0u);
    CHECK(bdbitset_flip_all(&bs) == BDBITSET_OK);
    CHECK(bdbitset_all(&bs) && bdbitset_count(&bs) == 70u);
    CHECK(bdbitset_raw_blocks(&bs)[1] == UINT64_C(0x3f));

    /* resize shrink to 5 bits, then grow to 135 bits with true, then shrink & grow with false */
    CHECK(bdbitset_resize(&bs, 5u, false) == BDBITSET_OK);
    CHECK(bdbitset_size(&bs) == 5u && bdbitset_count(&bs) == 5u && bdbitset_all(&bs));
    CHECK(bdbitset_raw_blocks(&bs)[0] == UINT64_C(0x1f));

    CHECK(bdbitset_reset(&bs, 2u) == BDBITSET_OK);
    CHECK(!bdbitset_test(&bs, 2u) && bdbitset_count(&bs) == 4u && !bdbitset_all(&bs));

    CHECK(bdbitset_resize(&bs, 135u, true) == BDBITSET_OK);
    CHECK(bdbitset_size(&bs) == 135u && bdbitset_num_blocks(&bs) == 3u);
    CHECK(bdbitset_count(&bs) == 134u); /* all 135 except bit 2! */
    CHECK(!bdbitset_test(&bs, 2u) && bdbitset_test(&bs, 5u) && bdbitset_test(&bs, 134u));

    CHECK(bdbitset_resize(&bs, 10u, false) == BDBITSET_OK);
    CHECK(bdbitset_resize(&bs, 100u, false) == BDBITSET_OK);
    CHECK(bdbitset_count(&bs) == 9u); /* bits 0..9 except bit 2 */
    for (size_t i = 10u; i < 100u; ++i) {
        CHECK(!bdbitset_test(&bs, i));
    }
    bdbitset_destroy(&bs);

    /* push_back, pop_back, and unaligned append_block */
    CHECK(bdbitset_init(&bs, 0u, false, &talloc) == BDBITSET_OK);
    CHECK(bdbitset_reserve(&bs, 256u) == BDBITSET_OK);
    /* Push 5 bits: 1, 0, 1, 1, 0 (bits 0..4 = 0b01101 = 13) */
    const bool init_bits[5] = { true, false, true, true, false };
    for (size_t i = 0u; i < 5u; ++i) {
        CHECK(bdbitset_push_back(&bs, init_bits[i]) == BDBITSET_OK);
    }
    /* Append a full 64-bit block at unaligned bit offset 5! */
    const uint64_t pattern = UINT64_C(0xdeadbeefcafebabe);
    CHECK(bdbitset_append_block(&bs, pattern) == BDBITSET_OK);
    CHECK(bdbitset_size(&bs) == 69u);
    for (size_t i = 0u; i < 5u; ++i) {
        CHECK(bdbitset_test(&bs, i) == init_bits[i]);
    }
    for (size_t i = 0u; i < 64u; ++i) {
        bool expected = ((pattern >> (uint32_t)i) & UINT64_C(1)) != 0u;
        CHECK(bdbitset_test(&bs, 5u + i) == expected);
    }
    CHECK(bdbitset_pop_back(&bs) == BDBITSET_OK);
    CHECK(bdbitset_size(&bs) == 68u);
    bdbitset_clear(&bs);
    CHECK(bdbitset_empty(&bs) && bdbitset_pop_back(&bs) == BDBITSET_ERR_OUT_OF_RANGE);
    bdbitset_destroy(&bs);

    CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);
}

/* -------------------------------------------------------------------------
 * 2. String / U64 / Blocks Conversions & MSB-First Lexicographical Ordering
 * ------------------------------------------------------------------------- */
static void test_conversions_and_cmp(void) {
    track_ctx_t tctx = { 0u, 0u };
    bdbitset_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    /* MSB-first string round-trip with default '0'/'1' and custom '.'/'#' */
    const char *s = "110100101111000010101010010101011100110000110011111100001111000010101";
    size_t slen = strlen(s);
    bdbitset_t bs;
    CHECK(bdbitset_init_from_string(&bs, s, slen, '\0', '\0', &talloc) == BDBITSET_OK);
    CHECK(bdbitset_size(&bs) == slen);
    /* str[0] == '1' is MSB (slen - 1), str[slen - 1] == '1' is bit 0 */
    CHECK(bdbitset_test(&bs, slen - 1u));
    CHECK(bdbitset_test(&bs, 0u));
    CHECK(!bdbitset_test(&bs, 1u));

    size_t queried_len = 0u;
    CHECK(bdbitset_to_string(&bs, NULL, 0u, '\0', '\0', &queried_len) == BDBITSET_OK);
    CHECK(queried_len == slen);

    char out[128];
    CHECK(bdbitset_to_string(&bs, out, 10u, '\0', '\0', NULL) == BDBITSET_ERR_BUFFER_TOO_SMALL);
    CHECK(bdbitset_to_string(&bs, out, sizeof(out), '\0', '\0', &queried_len) == BDBITSET_OK);
    CHECK(strcmp(out, s) == 0);

    /* Custom characters '.' and '#' */
    bdbitset_t custom_bs;
    CHECK(bdbitset_init_from_string(&custom_bs, "#..#.#", 6u, '.', '#', &talloc) == BDBITSET_OK);
    uint64_t uval = 0u;
    CHECK(bdbitset_to_u64(&custom_bs, &uval) == BDBITSET_OK);
    CHECK(uval == UINT64_C(37)); /* 0b100101 = 37 */
    CHECK(bdbitset_to_string(&custom_bs, out, sizeof(out), '_', 'X', NULL) == BDBITSET_OK);
    CHECK(strcmp(out, "X__X_X") == 0);

    /* Invalid character in string rejected cleanly */
    bdbitset_t bad_bs;
    CHECK(bdbitset_init_from_string(&bad_bs, "10201", 5u, '\0', '\0', &talloc) == BDBITSET_ERR_INVALID_ARG);

    /* init_from_u64 and to_u64 overflow behavior */
    bdbitset_t u_bs;
    CHECK(bdbitset_init_from_u64(&u_bs, 12u, UINT64_C(0xfff5a5), &talloc) == BDBITSET_OK);
    CHECK(bdbitset_to_u64(&u_bs, &uval) == BDBITSET_OK && uval == UINT64_C(0x5a5));
    CHECK(bdbitset_resize(&u_bs, 130u, false) == BDBITSET_OK);
    /* Still fits in u64 because bits 64..129 are all 0! */
    CHECK(bdbitset_to_u64(&u_bs, &uval) == BDBITSET_OK && uval == UINT64_C(0x5a5));
    CHECK(bdbitset_set(&u_bs, 64u, true) == BDBITSET_OK);
    CHECK(bdbitset_to_u64(&u_bs, &uval) == BDBITSET_ERR_OVERFLOW);

    /* init_from_blocks masks extra high bits */
    const uint64_t raw[2] = { UINT64_MAX, UINT64_MAX };
    bdbitset_t blk_bs;
    CHECK(bdbitset_init_from_blocks(&blk_bs, raw, 2u, 66u, &talloc) == BDBITSET_OK);
    CHECK(bdbitset_count(&blk_bs) == 66u);
    CHECK(bdbitset_raw_blocks(&blk_bs)[1] == UINT64_C(3));

    /* Lexicographical MSB comparison matching boost::dynamic_bitset (equal & unequal sizes) */
    const char *cmp_cases[] = { "", "0", "00", "01", "010", "1", "10", "100", "101", "11" };
    const size_t ncases = sizeof(cmp_cases) / sizeof(cmp_cases[0]);
    bdbitset_t arr[10];
    for (size_t i = 0u; i < ncases; ++i) {
        CHECK(bdbitset_init_from_string(&arr[i], cmp_cases[i], strlen(cmp_cases[i]), '\0', '\0', &talloc) == BDBITSET_OK);
    }
    for (size_t i = 0u; i < ncases; ++i) {
        for (size_t j = 0u; j < ncases; ++j) {
            int got = bdbitset_cmp(&arr[i], &arr[j]);
            int ref = strcmp(cmp_cases[i], cmp_cases[j]);
            CHECK((got < 0) == (ref < 0));
            CHECK((got > 0) == (ref > 0));
            CHECK((got == 0) == (ref == 0));
            CHECK(bdbitset_eq(&arr[i], &arr[j]) == (i == j));
        }
    }
    for (size_t i = 0u; i < ncases; ++i) {
        bdbitset_destroy(&arr[i]);
    }

    bdbitset_destroy(&blk_bs);
    bdbitset_destroy(&u_bs);
    bdbitset_destroy(&custom_bs);
    bdbitset_destroy(&bs);
    CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);
}

/* -------------------------------------------------------------------------
 * 3. Bitwise Algebra, Cross-Block Shifts, Relations, & `ctz` Iteration
 * ------------------------------------------------------------------------- */
static void test_bitwise_shifts_relations_and_find(void) {
    track_ctx_t tctx = { 0u, 0u };
    bdbitset_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    const size_t N = 200u; /* spans 4 x 64-bit blocks (3 full + 8-bit tail) */
    bdbitset_t a, b, tmp;
    CHECK(bdbitset_init(&a, N, false, &talloc) == BDBITSET_OK);
    CHECK(bdbitset_init(&b, N, false, &talloc) == BDBITSET_OK);

    /* Set a = multiples of 3, b = multiples of 5 */
    size_t expected_a = 0u, expected_b = 0u, expected_inter = 0u, expected_union = 0u;
    for (size_t i = 0u; i < N; ++i) {
        bool in_a = (i % 3u) == 0u;
        bool in_b = (i % 5u) == 0u;
        if (in_a) { CHECK(bdbitset_set(&a, i, true) == BDBITSET_OK); expected_a++; }
        if (in_b) { CHECK(bdbitset_set(&b, i, true) == BDBITSET_OK); expected_b++; }
        if (in_a && in_b) expected_inter++;
        if (in_a || in_b) expected_union++;
    }
    CHECK(bdbitset_count(&a) == expected_a);
    CHECK(bdbitset_count(&b) == expected_b);
    CHECK(bdbitset_intersects(&a, &b));
    CHECK(!bdbitset_is_subset_of(&a, &b));

    /* Test test_set & flip */
    bool prev = false;
    CHECK(bdbitset_test_set(&a, 1u, true, &prev) == BDBITSET_OK && !prev);
    CHECK(bdbitset_flip(&a, 1u) == BDBITSET_OK && !bdbitset_test(&a, 1u));

    /* AND (intersection) */
    CHECK(bdbitset_clone(&tmp, &a, &talloc) == BDBITSET_OK);
    CHECK(bdbitset_and_assign(&tmp, &b) == BDBITSET_OK);
    CHECK(bdbitset_count(&tmp) == expected_inter);
    CHECK(bdbitset_is_subset_of(&tmp, &a) && bdbitset_is_proper_subset_of(&tmp, &a));
    CHECK(bdbitset_is_subset_of(&tmp, &b) && bdbitset_is_proper_subset_of(&tmp, &b));
    CHECK(!bdbitset_is_proper_subset_of(&a, &a) && bdbitset_is_subset_of(&a, &a));
    bdbitset_destroy(&tmp);

    /* OR (union) */
    CHECK(bdbitset_clone(&tmp, &a, &talloc) == BDBITSET_OK);
    CHECK(bdbitset_or_assign(&tmp, &b) == BDBITSET_OK);
    CHECK(bdbitset_count(&tmp) == expected_union);
    bdbitset_destroy(&tmp);

    /* XOR (symmetric difference) */
    CHECK(bdbitset_clone(&tmp, &a, &talloc) == BDBITSET_OK);
    CHECK(bdbitset_xor_assign(&tmp, &b) == BDBITSET_OK);
    CHECK(bdbitset_count(&tmp) == (expected_union - expected_inter));
    bdbitset_destroy(&tmp);

    /* SUB (a & ~b) */
    CHECK(bdbitset_clone(&tmp, &a, &talloc) == BDBITSET_OK);
    CHECK(bdbitset_sub_assign(&tmp, &b) == BDBITSET_OK);
    CHECK(bdbitset_count(&tmp) == (expected_a - expected_inter));
    CHECK(!bdbitset_intersects(&tmp, &b));
    bdbitset_destroy(&tmp);

    /* Exhaustive cross-word left & right shifts across 0..N+10 */
    for (size_t sh = 0u; sh <= N + 10u; ++sh) {
        CHECK(bdbitset_clone(&tmp, &a, &talloc) == BDBITSET_OK);
        CHECK(bdbitset_shift_left_assign(&tmp, sh) == BDBITSET_OK);
        for (size_t i = 0u; i < N; ++i) {
            bool expect = (i >= sh) ? bdbitset_test(&a, i - sh) : false;
            CHECK(bdbitset_test(&tmp, i) == expect);
        }
        /* Confirm unused high bits of final block remain strictly 0 */
        CHECK((bdbitset_raw_blocks(&tmp)[3] >> 8u) == 0u);
        bdbitset_destroy(&tmp);

        CHECK(bdbitset_clone(&tmp, &a, &talloc) == BDBITSET_OK);
        CHECK(bdbitset_shift_right_assign(&tmp, sh) == BDBITSET_OK);
        for (size_t i = 0u; i < N; ++i) {
            bool expect = (i + sh < N) ? bdbitset_test(&a, i + sh) : false;
            CHECK(bdbitset_test(&tmp, i) == expect);
        }
        CHECK((bdbitset_raw_blocks(&tmp)[3] >> 8u) == 0u);
        bdbitset_destroy(&tmp);
    }

    /* Fast ctz find_first / find_next iteration visits every multiple of 3 in exact order */
    size_t visited = 0u;
    size_t expect_pos = 0u;
    for (size_t pos = bdbitset_find_first(&a);
         pos != BDBITSET_NPOS;
         pos = bdbitset_find_next(&a, pos))
    {
        CHECK(pos == expect_pos);
        expect_pos += 3u;
        visited++;
    }
    CHECK(visited == expected_a);

    /* Size mismatch rejection */
    bdbitset_t diff_sz;
    CHECK(bdbitset_init(&diff_sz, N + 1u, false, &talloc) == BDBITSET_OK);
    CHECK(bdbitset_and_assign(&a, &diff_sz) == BDBITSET_ERR_SIZE_MISMATCH);
    CHECK(bdbitset_or_assign(&a, &diff_sz) == BDBITSET_ERR_SIZE_MISMATCH);
    CHECK(bdbitset_xor_assign(&a, &diff_sz) == BDBITSET_ERR_SIZE_MISMATCH);
    CHECK(bdbitset_sub_assign(&a, &diff_sz) == BDBITSET_ERR_SIZE_MISMATCH);

    bdbitset_destroy(&diff_sz);
    bdbitset_destroy(&b);
    bdbitset_destroy(&a);
    CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);
}

int main(void) {
    test_lifecycle_resize_and_append();
    test_conversions_and_cmp();
    test_bitwise_shifts_relations_and_find();

    if (g_fails != 0) {
        fprintf(stderr, "FAILED %d / %d assertions\n", g_fails, g_checks);
        return 1;
    }
    printf("All %d assertions in test_bdbitset passed!\n", g_checks);
    return 0;
}
