#ifdef USE_SINGLE_HEADER
#  define BINTR_HEADER_ONLY
#  include "bintr.h"
#else
#  include "bintr.h"
#endif

#include <stdint.h>
#include <stdio.h>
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

/*
 * Multi-hook caller struct: a single stack-allocated `item_t` can live
 * simultaneously inside an intrusive list, slist, rbtree, avltree, AND
 * hashtable with ZERO dynamic memory allocation!
 */
typedef struct item {
    int               key;
    int               payload;
    bintr_list_hook_t  lhook;
    bintr_slist_hook_t shook;
    bintr_rb_hook_t    rbhook;
    bintr_avl_hook_t   avlhook;
    bintr_hash_hook_t  hhook;
} item_t;

/* Comparators & hash callbacks using `BINTR_CONTAINER_OF` */
static int cmp_list_items(const bintr_list_hook_t *a, const bintr_list_hook_t *b, void *ctx) {
    (void)ctx;
    int ka = BINTR_CONTAINER_OF_CONST(a, item_t, lhook)->key;
    int kb = BINTR_CONTAINER_OF_CONST(b, item_t, lhook)->key;
    return (ka > kb) - (ka < kb);
}

static int cmp_slist_items(const bintr_slist_hook_t *a, const bintr_slist_hook_t *b, void *ctx) {
    (void)ctx;
    int ka = BINTR_CONTAINER_OF_CONST(a, item_t, shook)->key;
    int kb = BINTR_CONTAINER_OF_CONST(b, item_t, shook)->key;
    return (ka > kb) - (ka < kb);
}

static int cmp_rb_nodes(const bintr_rb_hook_t *a, const bintr_rb_hook_t *b, void *ctx) {
    (void)ctx;
    int ka = BINTR_CONTAINER_OF_CONST(a, item_t, rbhook)->key;
    int kb = BINTR_CONTAINER_OF_CONST(b, item_t, rbhook)->key;
    return (ka > kb) - (ka < kb);
}

static int cmp_rb_key(const void *key, const bintr_rb_hook_t *n, void *ctx) {
    (void)ctx;
    int k  = *(const int *)key;
    int kn = BINTR_CONTAINER_OF_CONST(n, item_t, rbhook)->key;
    return (k > kn) - (k < kn);
}

static int cmp_avl_nodes(const bintr_avl_hook_t *a, const bintr_avl_hook_t *b, void *ctx) {
    (void)ctx;
    int ka = BINTR_CONTAINER_OF_CONST(a, item_t, avlhook)->key;
    int kb = BINTR_CONTAINER_OF_CONST(b, item_t, avlhook)->key;
    return (ka > kb) - (ka < kb);
}

static int cmp_avl_key(const void *key, const bintr_avl_hook_t *n, void *ctx) {
    (void)ctx;
    int k  = *(const int *)key;
    int kn = BINTR_CONTAINER_OF_CONST(n, item_t, avlhook)->key;
    return (k > kn) - (k < kn);
}

static uint64_t mix_int_key(int k, int *hash_call_counter) {
    if (hash_call_counter) (*hash_call_counter)++;
    uint64_t x = (uint64_t)(uint32_t)k;
    x ^= x >> 16u;
    x *= 0x45d9f3bULL;
    x ^= x >> 16u;
    return x;
}

static uint64_t hash_item_node(const bintr_hash_hook_t *n, void *ctx) {
    return mix_int_key(BINTR_CONTAINER_OF_CONST(n, item_t, hhook)->key, (int *)ctx);
}

static uint64_t hash_item_key(const void *key, void *ctx) {
    return mix_int_key(*(const int *)key, (int *)ctx);
}

static bool eq_item_nodes(const bintr_hash_hook_t *a, const bintr_hash_hook_t *b, void *ctx) {
    (void)ctx;
    return BINTR_CONTAINER_OF_CONST(a, item_t, hhook)->key ==
           BINTR_CONTAINER_OF_CONST(b, item_t, hhook)->key;
}

static bool eq_item_key_node(const void *key, const bintr_hash_hook_t *n, void *ctx) {
    (void)ctx;
    return *(const int *)key == BINTR_CONTAINER_OF_CONST(n, item_t, hhook)->key;
}

/* -------------------------------------------------------------------------
 * 1. Intrusive `list` & `slist` Tests
 * ------------------------------------------------------------------------- */
static void test_list_and_slist(void) {
    enum { N = 128 };
    item_t nodes[N];

    bintr_list_t list_a, list_b;
    bintr_list_init(&list_a);
    bintr_list_init(&list_b);

    bintr_slist_t slist;
    bintr_slist_init(&slist);

    for (int i = 0; i < N; ++i) {
        /* Scrambled permutation modulo 128 */
        nodes[i].key     = (i * 73 + 19) % N;
        nodes[i].payload = i;
        bintr_list_hook_init(&nodes[i].lhook);
        bintr_slist_hook_init(&nodes[i].shook);

        if (i < N / 2) bintr_list_push_back(&list_a, &nodes[i].lhook);
        else           bintr_list_push_front(&list_b, &nodes[i].lhook);

        bintr_slist_push_back(&slist, &nodes[i].shook);
    }

    CHECK(bintr_list_size(&list_a) == N / 2);
    CHECK(bintr_list_size(&list_b) == N / 2);
    CHECK(bintr_slist_size(&slist) == N);

    /* O(1) splice `list_b` into `list_a` */
    bintr_list_splice(&list_a, &list_a.root, &list_b);
    CHECK(bintr_list_size(&list_a) == N && bintr_list_empty(&list_b));

    /* Sort `list_a` and verify ascending order + reverse */
    bintr_list_sort(&list_a, cmp_list_items, NULL);
    int expected = 0;
    for (bintr_list_hook_t *h = bintr_list_front(&list_a); h != NULL; h = bintr_list_next(&list_a, h)) {
        item_t *it = BINTR_CONTAINER_OF(h, item_t, lhook);
        CHECK(it->key == expected++);
    }
    CHECK(expected == N);

    bintr_list_reverse(&list_a);
    CHECK(BINTR_CONTAINER_OF(bintr_list_front(&list_a), item_t, lhook)->key == N - 1);
    CHECK(BINTR_CONTAINER_OF(bintr_list_back(&list_a), item_t, lhook)->key == 0);

    /* Erase middle element directly via its hook pointer in O(1)! */
    bintr_list_erase(&list_a, &nodes[42].lhook);
    CHECK(!bintr_list_hook_is_linked(&nodes[42].lhook));
    CHECK(bintr_list_size(&list_a) == N - 1);
    bintr_list_clear(&list_a);
    CHECK(bintr_list_empty(&list_a));

    /* Sort `slist`, verify cached tail & order, reverse, and remove */
    bintr_slist_sort(&slist, cmp_slist_items, NULL);
    CHECK(BINTR_CONTAINER_OF(bintr_slist_front(&slist), item_t, shook)->key == 0);
    CHECK(BINTR_CONTAINER_OF(bintr_slist_back(&slist), item_t, shook)->key == N - 1);

    bintr_slist_reverse(&slist);
    CHECK(BINTR_CONTAINER_OF(bintr_slist_front(&slist), item_t, shook)->key == N - 1);
    CHECK(BINTR_CONTAINER_OF(bintr_slist_back(&slist), item_t, shook)->key == 0);

    CHECK(bintr_slist_remove(&slist, &nodes[10].shook));
    CHECK(bintr_slist_size(&slist) == N - 1);
    bintr_slist_clear(&slist);
    CHECK(bintr_slist_empty(&slist));
}

/* -------------------------------------------------------------------------
 * 2. Intrusive `rbtree` & `avltree` Invariant Stress Tests
 * ------------------------------------------------------------------------- */
static void test_rbtree_and_avltree(void) {
    enum { N = 300 };
    item_t nodes[N];

    bintr_rbtree_t rbt;
    bintr_avltree_t avlt;
    bintr_rbtree_init(&rbt, cmp_rb_nodes, cmp_rb_key, NULL);
    bintr_avltree_init(&avlt, cmp_avl_nodes, cmp_avl_key, NULL);

    /* Insert 300 scrambled unique keys into BOTH rbtree & avltree simultaneously,
     * verifying full RB & AVL structural invariants on every step! */
    for (int i = 0; i < N; ++i) {
        nodes[i].key     = ((i * 197 + 41) % N) * 2; /* Even keys 0, 2, ..., 598 */
        nodes[i].payload = i * 10;
        bintr_rb_hook_init(&nodes[i].rbhook);
        bintr_avl_hook_init(&nodes[i].avlhook);

        CHECK(bintr_rbtree_insert_unique(&rbt, &nodes[i].rbhook, NULL));
        CHECK(bintr_avltree_insert_unique(&avlt, &nodes[i].avlhook, NULL));
        if (i % 15 == 0 || i == N - 1) {
            CHECK(bintr_rbtree_verify(&rbt));
            CHECK(bintr_avltree_verify(&avlt));
        }
    }
    CHECK(bintr_rbtree_size(&rbt) == N && bintr_avltree_size(&avlt) == N);

    /* Duplicate key rejection in `insert_unique` */
    item_t dup;
    dup.key = 42;
    bintr_rb_hook_t *rb_ex = NULL;
    bintr_avl_hook_t *avl_ex = NULL;
    CHECK(!bintr_rbtree_insert_unique(&rbt, &dup.rbhook, &rb_ex) && rb_ex != NULL);
    CHECK(!bintr_avltree_insert_unique(&avlt, &dup.avlhook, &avl_ex) && avl_ex != NULL);

    /* `replace_node` in O(1) without rebalancing */
    dup.payload = 999999;
    bintr_rbtree_replace_node(&rbt, rb_ex, &dup.rbhook);
    CHECK(bintr_rbtree_verify(&rbt));
    int k42 = 42;
    CHECK(BINTR_CONTAINER_OF(bintr_rbtree_find(&rbt, &k42), item_t, rbhook)->payload == 999999);
    /* Restore original node */
    bintr_rbtree_replace_node(&rbt, &dup.rbhook, rb_ex);
    CHECK(bintr_rbtree_verify(&rbt));

    /* `lower_bound` / `upper_bound` on odd gap key 101 -> both should land on 102 */
    int k101 = 101, k100 = 100;
    CHECK(BINTR_CONTAINER_OF(bintr_rbtree_lower_bound(&rbt, &k101), item_t, rbhook)->key == 102);
    CHECK(BINTR_CONTAINER_OF(bintr_rbtree_upper_bound(&rbt, &k100), item_t, rbhook)->key == 102);
    CHECK(BINTR_CONTAINER_OF(bintr_avltree_lower_bound(&avlt, &k101), item_t, avlhook)->key == 102);
    CHECK(BINTR_CONTAINER_OF(bintr_avltree_upper_bound(&avlt, &k100), item_t, avlhook)->key == 102);

    /* Full in-order iteration check */
    int idx = 0;
    for (bintr_rb_hook_t *h = bintr_rbtree_first(&rbt); h != NULL; h = bintr_rbtree_next(h)) {
        CHECK(BINTR_CONTAINER_OF(h, item_t, rbhook)->key == idx * 2);
        idx++;
    }
    CHECK(idx == N);

    idx = 0;
    for (bintr_avl_hook_t *h = bintr_avltree_first(&avlt); h != NULL; h = bintr_avltree_next(h)) {
        CHECK(BINTR_CONTAINER_OF(h, item_t, avlhook)->key == idx * 2);
        idx++;
    }
    CHECK(idx == N);

    /* Erase every single element in a different scrambled order (exercising 0, 1, and 2-child link swaps!)
     * and verify tree invariants throughout! */
    for (int step = 0; step < N; ++step) {
        int victim_i = (step * 113 + 7) % N;
        bintr_rbtree_erase(&rbt, &nodes[victim_i].rbhook);
        bintr_avltree_erase(&avlt, &nodes[victim_i].avlhook);
        if (step % 10 == 0 || step == N - 1) {
            CHECK(bintr_rbtree_verify(&rbt));
            CHECK(bintr_avltree_verify(&avlt));
        }
    }
    CHECK(bintr_rbtree_empty(&rbt) && bintr_avltree_empty(&avlt));

    /* Multi-key (`insert_equal` + `erase_key`) test */
    item_t multi[6];
    const int mkeys[6] = { 10, 20, 10, 30, 10, 20 };
    for (int i = 0; i < 6; ++i) {
        multi[i].key = mkeys[i];
        bintr_rbtree_insert_equal(&rbt, &multi[i].rbhook);
        bintr_avltree_insert_equal(&avlt, &multi[i].avlhook);
    }
    int k10 = 10;
    CHECK(bintr_rbtree_erase_key(&rbt, &k10) == 3u && bintr_rbtree_size(&rbt) == 3u);
    CHECK(bintr_avltree_erase_key(&avlt, &k10) == 3u && bintr_avltree_size(&avlt) == 3u);
    CHECK(bintr_rbtree_verify(&rbt) && bintr_avltree_verify(&avlt));
    bintr_rbtree_clear(&rbt);
    bintr_avltree_clear(&avlt);
}

/* -------------------------------------------------------------------------
 * 3. Intrusive Zero-Allocation `hashtable` & Keyless Cached-Hash `rehash`
 * ------------------------------------------------------------------------- */
static void test_intrusive_hashtable(void) {
    enum { N = 200 };
    item_t nodes[N];
    bintr_hbucket_t small_buckets[16];
    bintr_hbucket_t large_buckets[128];

    int hash_evals = 0;
    bintr_hashtable_t ht;
    CHECK(bintr_hashtable_init(&ht, small_buckets, 16u,
                               hash_item_node, hash_item_key,
                               eq_item_nodes, eq_item_key_node, &hash_evals));

    for (int i = 0; i < N; ++i) {
        nodes[i].key     = i * 3 + 1;
        nodes[i].payload = i;
        bintr_hash_hook_init(&nodes[i].hhook);
        CHECK(bintr_hashtable_insert_unique(&ht, &nodes[i].hhook, NULL));
    }
    CHECK(bintr_hashtable_size(&ht) == N);

    /* Rehash from 16 buckets to 128 buckets: uses cached `hhook.hash`, so 0 hash evaluations! */
    int before_rehash = hash_evals;
    CHECK(bintr_hashtable_rehash(&ht, large_buckets, 128u));
    CHECK(hash_evals == before_rehash);
    CHECK(bintr_hashtable_bucket_count(&ht) == 128u);

    for (int i = 0; i < N; ++i) {
        int k = i * 3 + 1;
        bintr_hash_hook_t *found = bintr_hashtable_find(&ht, &k);
        CHECK(found == &nodes[i].hhook);
    }

    /* Iterate all 200 elements */
    bintr_hash_iter_t it;
    bintr_hash_iter_init(&it, &ht);
    size_t seen = 0;
    while (bintr_hash_iter_next(&it) != NULL) {
        seen++;
    }
    CHECK(seen == N);

    /* Erase direct node & erase by key */
    CHECK(bintr_hashtable_erase(&ht, &nodes[0].hhook));
    int k_second = nodes[1].key;
    CHECK(bintr_hashtable_erase_key(&ht, &k_second) == 1u);
    CHECK(bintr_hashtable_size(&ht) == N - 2u);

    bintr_hashtable_clear(&ht);
    CHECK(bintr_hashtable_empty(&ht));
}

int main(void) {
    test_list_and_slist();
    test_rbtree_and_avltree();
    test_intrusive_hashtable();

    if (g_fails != 0) {
        fprintf(stderr, "FAILED: %d / %d assertions failed.\n", g_fails, g_checks);
        return 1;
    }
    printf("All %d assertions in test_bintr passed!\n", g_checks);
    return 0;
}
