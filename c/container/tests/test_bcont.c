/*
 * test_bcont.c - Comprehensive test suite for bcont (c/container)
 *
 * Compiled twice:
 *   1. Dynamically linked against build/libbcont.so
 *   2. Standalone single-header-only via #define BCONT_HEADER_ONLY
 */

#ifdef USE_SINGLE_HEADER
#  define BCONT_HEADER_ONLY
#endif
#include "bcont.h"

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

static void test_vectors_and_sso_string(void) {
    /* 1. Standard bcont_vec_t */
    bcont_vec_t v;
    CHECK(bcont_vec_init(&v, sizeof(int32_t), NULL));
    for (int32_t i = 0; i < 20; ++i) {
        CHECK(bcont_vec_push_back(&v, &i));
    }
    int32_t ins = 999;
    CHECK(bcont_vec_insert(&v, 5, &ins, 1));
    CHECK(bcont_vec_size(&v) == 21);
    CHECK(*(int32_t *)bcont_vec_at(&v, 5) == 999);
    CHECK(bcont_vec_erase(&v, 5, 1));
    CHECK(bcont_vec_size(&v) == 20 && *(int32_t *)bcont_vec_at(&v, 5) == 5);
    CHECK(bcont_vec_shrink_to_fit(&v) && bcont_vec_capacity(&v) == 20);
    bcont_vec_destroy(&v);

    /* 2. small_vector SBO inline -> heap spillover -> shrink_to_fit back to inline */
    int32_t sbo_buf[4];
    bcont_small_vec_t sv;
    CHECK(bcont_small_vec_init(&sv, sizeof(int32_t), sbo_buf, 4, NULL));
    for (int32_t i = 1; i <= 4; ++i) {
        CHECK(bcont_small_vec_push_back(&sv, &i));
    }
    CHECK(bcont_small_vec_is_inline(&sv));
    CHECK(bcont_small_vec_data(&sv) == (void *)sbo_buf);

    int32_t fifth = 5;
    CHECK(bcont_small_vec_push_back(&sv, &fifth));
    CHECK(!bcont_small_vec_is_inline(&sv));
    CHECK(bcont_small_vec_size(&sv) == 5);

    int32_t popped = 0;
    CHECK(bcont_small_vec_pop_back(&sv, &popped) && popped == 5);
    CHECK(bcont_small_vec_shrink_to_fit(&sv));
    CHECK(bcont_small_vec_is_inline(&sv));
    CHECK(*(int32_t *)bcont_small_vec_at(&sv, 3) == 4);
    bcont_small_vec_destroy(&sv);

    /* 3. static_vector zero-heap fixed capacity */
    int32_t st_buf[3];
    bcont_static_vec_t stv;
    CHECK(bcont_static_vec_init(&stv, sizeof(int32_t), st_buf, 3));
    int32_t a = 10, b = 20, c = 30, d = 40;
    CHECK(bcont_static_vec_push_back(&stv, &a));
    CHECK(bcont_static_vec_push_back(&stv, &b));
    CHECK(bcont_static_vec_push_back(&stv, &c));
    CHECK(bcont_static_vec_full(&stv));
    CHECK(!bcont_static_vec_push_back(&stv, &d)); /* Must reject overflow */

    /* 4. devector double-ended contiguous storage */
    bcont_devector_t dv;
    CHECK(bcont_devector_init(&dv, sizeof(int32_t), NULL));
    for (int32_t i = 0; i < 50; ++i) {
        if (i % 2 == 0) CHECK(bcont_devector_push_back(&dv, &i));
        else            CHECK(bcont_devector_push_front(&dv, &i));
    }
    CHECK(bcont_devector_size(&dv) == 50);
    /* Verify contiguous layout matches at(i) */
    const int32_t *raw_dv = (const int32_t *)bcont_devector_data(&dv);
    for (size_t i = 0; i < 50; ++i) {
        CHECK(&raw_dv[i] == (const int32_t *)bcont_devector_at(&dv, i));
    }
    bcont_devector_destroy(&dv);

    /* 5. stable_vector pointer stability across middle insertions & erasures */
    bcont_stable_vec_t stbv;
    CHECK(bcont_stable_vec_init(&stbv, sizeof(int32_t), NULL));
    int32_t v0 = 100, v1 = 200;
    int32_t *p0 = (int32_t *)bcont_stable_vec_push_back(&stbv, &v0);
    int32_t *p1 = (int32_t *)bcont_stable_vec_push_back(&stbv, &v1);
    for (int32_t k = 0; k < 100; ++k) {
        CHECK(bcont_stable_vec_insert(&stbv, 1, &k) != NULL);
    }
    /* p0 and p1 must STILL point to their exact original addresses & values! */
    CHECK(bcont_stable_vec_at(&stbv, 0) == p0 && *p0 == 100);
    CHECK(bcont_stable_vec_at(&stbv, 101) == p1 && *p1 == 200);
    CHECK(bcont_stable_vec_erase(&stbv, 1));
    CHECK(bcont_stable_vec_at(&stbv, 100) == p1 && *p1 == 200);
    bcont_stable_vec_destroy(&stbv);

    /* 6. SSO string */
    bcont_string_t str;
    CHECK(bcont_string_from(&str, "Boost.Container", NULL));
    CHECK(bcont_string_is_sso(&str));
    CHECK(bcont_string_append(&str, " with long heap string spillover!"));
    CHECK(!bcont_string_is_sso(&str));
    CHECK(bcont_string_find(&str, "spillover", 0) != BCONT_NPOS);
    CHECK(bcont_string_erase(&str, 15, 100));
    CHECK_STR(bcont_string_c_str(&str), "Boost.Container");
    CHECK(bcont_string_shrink_to_fit(&str) && bcont_string_is_sso(&str));
    bcont_string_destroy(&str);
}

static void test_deque_list_slist_and_pmr(void) {
    /* 1. Segmented deque: element pointer stability across 400 push_front/push_back */
    bcont_deque_t dq;
    CHECK(bcont_deque_init(&dq, sizeof(int64_t), NULL));
    int64_t anchor_val = 424242;
    CHECK(bcont_deque_push_back(&dq, &anchor_val));
    int64_t *anchor_ptr = (int64_t *)bcont_deque_at(&dq, 0);

    for (int64_t i = 1; i <= 200; ++i) {
        int64_t neg = -i;
        CHECK(bcont_deque_push_front(&dq, &neg));
        CHECK(bcont_deque_push_back(&dq, &i));
    }
    CHECK(bcont_deque_size(&dq) == 401);
    /* Segmented block-map guarantees anchor_ptr never relocated! */
    CHECK(bcont_deque_at(&dq, 200) == anchor_ptr && *anchor_ptr == 424242);
    CHECK(*(int64_t *)bcont_deque_front(&dq) == -200);
    CHECK(*(int64_t *)bcont_deque_back(&dq) == 200);
    bcont_deque_destroy(&dq);

    /* 2. Doubly-linked list backed by unsynchronized_pool_resource: splice, reverse, sort */
    bcont_pool_t pool;
    bcont_pool_init(&pool, NULL);

    bcont_list_t l1, l2;
    CHECK(bcont_list_init(&l1, sizeof(int32_t), bcont_pool_alloc(&pool)));
    CHECK(bcont_list_init(&l2, sizeof(int32_t), bcont_pool_alloc(&pool)));
    const int32_t a1[] = { 9, 3, 7 };
    const int32_t a2[] = { 1, 8, 2, 5 };
    for (size_t i = 0; i < 3; ++i) CHECK(bcont_list_push_back(&l1, &a1[i]) != NULL);
    for (size_t i = 0; i < 4; ++i) CHECK(bcont_list_push_back(&l2, &a2[i]) != NULL);

    bcont_list_splice_all(&l1, NULL, &l2);
    CHECK(bcont_list_size(&l1) == 7 && bcont_list_empty(&l2));

    bcont_list_sort(&l1, bcont_cmp_i32, NULL);
    const int32_t exp_sorted[] = { 1, 2, 3, 5, 7, 8, 9 };
    bcont_list_node_t *ln = bcont_list_first(&l1);
    for (size_t i = 0; i < 7; ++i) {
        CHECK(ln != NULL && *(int32_t *)bcont_list_data(ln) == exp_sorted[i]);
        ln = bcont_list_next(&l1, ln);
    }

    bcont_list_reverse(&l1);
    CHECK(*(int32_t *)bcont_list_data(bcont_list_first(&l1)) == 9);
    bcont_list_destroy(&l1);
    bcont_list_destroy(&l2);
    bcont_pool_destroy(&pool);

    /* 3. Singly-linked slist backed by stack-only monotonic_buffer_resource (null upstream!) */
    unsigned char stack_arena[2048];
    bcont_monotonic_t mono;
    bcont_monotonic_init(&mono, stack_arena, sizeof(stack_arena), bcont_null_alloc());

    bcont_slist_t sl;
    CHECK(bcont_slist_init(&sl, sizeof(int32_t), bcont_monotonic_alloc(&mono)));
    const int32_t sl_vals[] = { 40, 10, 30, 20 };
    for (size_t i = 0; i < 4; ++i) CHECK(bcont_slist_push_front(&sl, &sl_vals[i]) != NULL);
    bcont_slist_sort(&sl, bcont_cmp_i32, NULL);

    bcont_slist_node_t *sn = bcont_slist_first(&sl);
    for (int32_t exp = 10; exp <= 40; exp += 10) {
        CHECK(sn != NULL && *(int32_t *)bcont_slist_data(sn) == exp);
        sn = bcont_slist_next(sn);
    }
    bcont_slist_destroy(&sl);
    bcont_monotonic_destroy(&mono);
}

static void test_flat_and_rb_tree_associative_containers(void) {
    /* 1. flat_map & flat_multiset */
    bcont_flat_map_t fm;
    CHECK(bcont_flat_map_init(&fm, sizeof(int32_t), sizeof(int64_t), bcont_cmp_i32, NULL, false, NULL));
    for (int32_t k = 10; k >= 1; --k) {
        int64_t v = (int64_t)k * 100;
        bool ins = false;
        CHECK(bcont_flat_map_insert(&fm, &k, &v, &ins) && ins);
    }
    int32_t dup_k = 5;
    int64_t new_v = 5555;
    bool ins = true;
    CHECK(bcont_flat_map_insert(&fm, &dup_k, &new_v, &ins) && !ins);
    CHECK(*(int64_t *)bcont_flat_map_get(&fm, &dup_k) == 500);
    CHECK(bcont_flat_map_insert_or_assign(&fm, &dup_k, &new_v, &ins) && !ins);
    CHECK(*(int64_t *)bcont_flat_map_get(&fm, &dup_k) == 5555);
    /* Boost flat_map::nth & index_of */
    CHECK(bcont_flat_map_index_of(&fm, &dup_k) == 4);
    CHECK(*(const int32_t *)bcont_flat_map_nth_key(&fm, 0) == 1);
    CHECK(bcont_flat_map_erase_key(&fm, &dup_k) == 1 && !bcont_flat_map_contains(&fm, &dup_k));
    bcont_flat_map_destroy(&fm);

    /* flat_multiset (val_size == 0, allow_multi == true) */
    bcont_flat_map_t fms;
    CHECK(bcont_flat_map_init(&fms, sizeof(int32_t), 0, bcont_cmp_i32, NULL, true, NULL));
    int32_t k3 = 3, k1 = 1;
    CHECK(bcont_flat_map_insert(&fms, &k3, NULL, NULL));
    CHECK(bcont_flat_map_insert(&fms, &k1, NULL, NULL));
    CHECK(bcont_flat_map_insert(&fms, &k3, NULL, NULL));
    CHECK(bcont_flat_map_count(&fms, &k3) == 2);
    CHECK(bcont_flat_map_erase_key(&fms, &k3) == 2 && bcont_flat_map_size(&fms) == 1);
    bcont_flat_map_destroy(&fms);

    /* 2. Red-Black Tree map: insert 200 pseudo-random keys, verify RB invariants at every step! */
    bcont_tree_map_t tm;
    CHECK(bcont_tree_map_init(&tm, sizeof(int32_t), sizeof(int32_t), bcont_cmp_i32, NULL, false, NULL));

    int32_t keys[200];
    uint32_t rng = 0x12345678u;
    for (int i = 0; i < 200; ++i) {
        keys[i] = i * 3 + 1;
    }
    /* Fisher-Yates shuffle */
    for (int i = 199; i > 0; --i) {
        rng = rng * 1664525u + 1013904223u;
        int j = (int)(rng % (uint32_t)(i + 1));
        int32_t tmp = keys[i];
        keys[i] = keys[j];
        keys[j] = tmp;
    }

    bcont_tree_node_t *pinned_node = NULL;
    int32_t pinned_key = keys[100];

    for (int i = 0; i < 200; ++i) {
        int32_t val = keys[i] * 10;
        bool was_ins = false;
        bcont_tree_node_t *nd = bcont_tree_map_insert(&tm, &keys[i], &val, &was_ins);
        CHECK(nd != NULL && was_ins);
        if (i == 100) pinned_node = nd;
        CHECK(bcont_tree_map_verify_rb(&tm));
    }
    CHECK(bcont_tree_map_size(&tm) == 200);

    /* Verify strict ascending in-order traversal */
    int32_t prev_k = -1;
    size_t seen = 0;
    for (bcont_tree_node_t *it = bcont_tree_map_first(&tm); it != NULL; it = bcont_tree_map_next(it)) {
        int32_t ck = *(const int32_t *)bcont_tree_map_node_key(&tm, it);
        CHECK(ck > prev_k);
        prev_k = ck;
        seen++;
    }
    CHECK(seen == 200);

    /* Erase 199 other keys in shuffled order, proving RB invariants + pinned_node stability! */
    for (int i = 0; i < 200; ++i) {
        if (keys[i] == pinned_key) continue;
        CHECK(bcont_tree_map_erase_key(&tm, &keys[i]) == 1);
        CHECK(bcont_tree_map_verify_rb(&tm));
        CHECK(*(const int32_t *)bcont_tree_map_node_key(&tm, pinned_node) == pinned_key);
    }
    CHECK(bcont_tree_map_size(&tm) == 1);
    bcont_tree_map_erase_node(&tm, pinned_node);
    CHECK(bcont_tree_map_size(&tm) == 0 && bcont_tree_map_verify_rb(&tm));
    bcont_tree_map_destroy(&tm);
}

int main(void) {
    test_vectors_and_sso_string();
    test_deque_list_slist_and_pmr();
    test_flat_and_rb_tree_associative_containers();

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
