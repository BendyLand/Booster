#ifndef _XOPEN_SOURCE
#  define _XOPEN_SOURCE 700
#endif

#ifdef USE_SINGLE_HEADER
#  define BUNORD_HEADER_ONLY
#  include "bunord.h"
#else
#  include "bunord.h"
#endif

#include <pthread.h>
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
 * Tracking Custom Allocator (`booster_alloc_t` / `bunord_alloc_t`)
 * ------------------------------------------------------------------------- */
typedef struct {
    size_t active_blocks;
    size_t active_bytes;
    size_t total_allocs;
} track_ctx_t;

static void *track_alloc_fn(size_t bytes, size_t align, void *ctx) {
    track_ctx_t *t = (track_ctx_t *)ctx;
    if (bytes == 0) bytes = 1u;
    if (align < 16u) align = 16u;
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) return NULL;
    uintptr_t start = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    t->active_blocks++;
    t->active_bytes += bytes;
    t->total_allocs++;
    return (void *)aligned;
}

static void track_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)align;
    track_ctx_t *t = (track_ctx_t *)ctx;
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    t->active_blocks--;
    t->active_bytes -= bytes;
    free(((void **)ptr)[-1]);
}

/* Pathological constant hash callback to force multi-group 16-way probing & tombstones */
static uint64_t constant_collision_hash(const void *key, void *ctx) {
    (void)key;
    (void)ctx;
    return 0x123456789ABCDEF0ULL;
}

/* -------------------------------------------------------------------------
 * 1. Boost.Container_Hash Tests
 * ------------------------------------------------------------------------- */
static void test_container_hash(void) {
    uint8_t buf_a[64];
    uint8_t buf_b[65]; /* Misaligned copy at buf_b + 1 */
    for (size_t i = 0; i < 64; ++i) {
        buf_a[i] = (uint8_t)(i * 37u + 11u);
        buf_b[i + 1] = buf_a[i];
    }

    uint64_t prev = 0;
    for (size_t len = 0; len <= 48; ++len) {
        uint64_t h1 = bunord_hash_bytes(buf_a, len, 0);
        uint64_t h2 = bunord_hash_bytes(buf_b + 1, len, 0);
        uint64_t h_seeded = bunord_hash_bytes(buf_a, len, 0xCAFEBABEULL);
        CHECK(h1 == h2);
        CHECK(h1 != h_seeded);
        if (len > 0) CHECK(h1 != prev);
        prev = h1;
    }

    /* hash_combine non-commutativity & avalanche */
    uint64_t c12 = bunord_hash_combine(bunord_hash_combine(0, 10), 20);
    uint64_t c21 = bunord_hash_combine(bunord_hash_combine(0, 20), 10);
    CHECK(c12 != c21);

    /* hash_range */
    int32_t arr1[5] = { 10, 20, 30, 40, 50 };
    int32_t arr2[5] = { 10, 20, 30, 40, 51 };
    uint64_t hr1 = bunord_hash_range(arr1, 5, sizeof(int32_t), bunord_cb_hash_i32, NULL);
    uint64_t hr2 = bunord_hash_range(arr2, 5, sizeof(int32_t), bunord_cb_hash_i32, NULL);
    uint64_t hr_raw = bunord_hash_range(arr1, 5, sizeof(int32_t), NULL, NULL);
    CHECK(hr1 != 0 && hr1 != hr2);
    CHECK(hr_raw != 0);

    /* Scalar, float (-0.0 == +0.0), pointer, C-string */
    double pos_zero = +0.0;
    double neg_zero = -0.0;
    CHECK(bunord_hash_f64(pos_zero) == bunord_hash_f64(neg_zero));
    CHECK(bunord_hash_f64(3.14159) != bunord_hash_f64(2.71828));
    CHECK(bunord_hash_u64(42) == bunord_hash_i64(42));
    CHECK(bunord_hash_i32(-7) != bunord_hash_i32(7));
    CHECK(bunord_hash_u32(12345u) != bunord_hash_u32(12346u));
    CHECK(bunord_hash_ptr(arr1) != bunord_hash_ptr(arr2));
    CHECK(bunord_hash_cstr("boost_unordered") == bunord_hash_cstr("boost_unordered"));
    CHECK(bunord_hash_cstr("boost_unordered") != bunord_hash_cstr("boost_container"));
    CHECK(bunord_hash_cstr(NULL) == 0);
}

/* -------------------------------------------------------------------------
 * 2. 16-Way `unordered_flat_map` & `unordered_flat_set` Tests
 * ------------------------------------------------------------------------- */
static void test_flat_map_and_set(void) {
    track_ctx_t tctx = { 0, 0, 0 };
    bunord_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    bunord_flat_map_t m;
    CHECK(bunord_flat_map_init(&m, sizeof(int32_t), sizeof(int64_t), bunord_cb_hash_i32, NULL, NULL, &talloc));
    CHECK(bunord_flat_map_empty(&m));
    CHECK(bunord_flat_map_size(&m) == 0);

    /* Insert 1,500 pairs triggering multiple 16-way group expansions */
    const int32_t N = 1500;
    for (int32_t k = 0; k < N; ++k) {
        int64_t v = (int64_t)k * 100 + 7;
        bool ins = false;
        CHECK(bunord_flat_map_insert(&m, &k, &v, &ins));
        CHECK(ins);
    }
    CHECK(bunord_flat_map_size(&m) == (size_t)N);
    CHECK(bunord_flat_map_load_factor(&m) > 0.0 && bunord_flat_map_load_factor(&m) <= 0.875);
    CHECK(bunord_flat_map_max_load(&m) >= bunord_flat_map_size(&m));

    /* Duplicate insert preserves original value; insert_or_assign overwrites */
    {
        int32_t k = 42;
        int64_t v_ignored = -999;
        bool ins = true;
        CHECK(bunord_flat_map_insert(&m, &k, &v_ignored, &ins));
        CHECK(!ins);
        int64_t *got = (int64_t *)bunord_flat_map_get(&m, &k);
        CHECK(got != NULL && *got == 4207);

        int64_t v_new = 999999;
        CHECK(bunord_flat_map_insert_or_assign(&m, &k, &v_new, &ins));
        CHECK(!ins);
        got = (int64_t *)bunord_flat_map_get(&m, &k);
        CHECK(got != NULL && *got == 999999);
        /* Restore for range check */
        int64_t v_orig = 4207;
        CHECK(bunord_flat_map_insert_or_assign(&m, &k, &v_orig, NULL));
    }

    for (int32_t k = 0; k < N; ++k) {
        CHECK(bunord_flat_map_contains(&m, &k));
        int64_t *got = (int64_t *)bunord_flat_map_get(&m, &k);
        CHECK(got != NULL && *got == (int64_t)k * 100 + 7);
    }
    int32_t missing = 99999;
    CHECK(!bunord_flat_map_contains(&m, &missing));
    CHECK(bunord_flat_map_get(&m, &missing) == NULL);

    /* Erase all odd keys */
    for (int32_t k = 1; k < N; k += 2) {
        CHECK(bunord_flat_map_erase(&m, &k));
        CHECK(!bunord_flat_map_erase(&m, &k));
    }
    CHECK(bunord_flat_map_size(&m) == (size_t)(N / 2));

    /* Iterate and verify sum of remaining even keys */
    bunord_flat_iter_t it;
    bunord_flat_iter_init(&it, &m);
    size_t iter_count = 0;
    int64_t key_sum = 0;
    while (bunord_flat_iter_next(&it)) {
        int32_t k = *(const int32_t *)it.key;
        int64_t v = *(const int64_t *)it.val;
        CHECK((k & 1) == 0);
        CHECK(v == (int64_t)k * 100 + 7);
        key_sum += k;
        iter_count++;
    }
    /* Sum of 0, 2, 4, ..., 1498 = 2 * (749 * 750 / 2) = 561750 */
    CHECK(iter_count == (size_t)(N / 2));
    CHECK(key_sum == 561750);

    bunord_flat_map_clear(&m);
    CHECK(bunord_flat_map_empty(&m));
    bunord_flat_map_destroy(&m);
    CHECK(tctx.active_blocks == 0 && tctx.active_bytes == 0);

    /* Pathological collision & tombstone compaction stress test */
    bunord_flat_map_t cm;
    CHECK(bunord_flat_map_init(&cm, sizeof(int32_t), sizeof(int32_t), constant_collision_hash, NULL, NULL, &talloc));
    CHECK(bunord_flat_map_reserve(&cm, 64)); /* 5 groups => 8 groups (128 slots) */
    size_t steady_cap = bunord_flat_map_capacity(&cm);
    CHECK(steady_cap == 128u);

    /* Churn 1,000 insert+erase cycles of full groups (forcing DELETED tombstones & in-place compaction) */
    for (int round = 0; round < 25; ++round) {
        for (int32_t i = 0; i < 40; ++i) {
            int32_t k = round * 100 + i;
            int32_t v = k * 3;
            CHECK(bunord_flat_map_insert(&cm, &k, &v, NULL));
        }
        CHECK(bunord_flat_map_size(&cm) == 40u);
        /* Erase first 35 while group 0 was completely full (creating DELETED tombstones) */
        for (int32_t i = 0; i < 35; ++i) {
            int32_t k = round * 100 + i;
            CHECK(bunord_flat_map_erase(&cm, &k));
        }
        /* Remaining 5 at end of probe chain must still be reachable across tombstones! */
        for (int32_t i = 35; i < 40; ++i) {
            int32_t k = round * 100 + i;
            int32_t *vp = (int32_t *)bunord_flat_map_get(&cm, &k);
            CHECK(vp != NULL && *vp == k * 3);
            CHECK(bunord_flat_map_erase(&cm, &k));
        }
        CHECK(bunord_flat_map_size(&cm) == 0u);
    }
    /* Tombstone compaction kept capacity at 128 instead of exploding unboundedly! */
    CHECK(bunord_flat_map_capacity(&cm) == steady_cap);
    bunord_flat_map_destroy(&cm);
    CHECK(tctx.active_blocks == 0);

    /* `unordered_flat_set` (`val_size == 0`) with C-string keys */
    bunord_flat_map_t fset;
    CHECK(bunord_flat_map_init(&fset, sizeof(const char *), 0, bunord_cb_hash_cstr, bunord_cb_eq_cstr, NULL, &talloc));
    const char *words[] = { "alpha", "beta", "gamma", "delta", "epsilon", "alpha", "gamma" };
    size_t unique_added = 0;
    for (size_t i = 0; i < sizeof(words) / sizeof(words[0]); ++i) {
        bool ins = false;
        CHECK(bunord_flat_map_insert(&fset, &words[i], NULL, &ins));
        if (ins) unique_added++;
    }
    CHECK(unique_added == 5u && bunord_flat_map_size(&fset) == 5u);
    char probe_buf[16];
    strcpy(probe_buf, "delta"); /* Distinct pointer, equal string contents */
    const char *probe = probe_buf;
    CHECK(bunord_flat_map_contains(&fset, &probe));
    CHECK(bunord_flat_map_erase(&fset, &probe));
    CHECK(!bunord_flat_map_contains(&fset, &probe));
    CHECK(bunord_flat_map_size(&fset) == 4u);
    bunord_flat_map_destroy(&fset);
    CHECK(tctx.active_blocks == 0 && tctx.active_bytes == 0);
}

/* -------------------------------------------------------------------------
 * 3. Pointer-Stable `unordered_node_map` & `unordered_node_set` Tests
 * ------------------------------------------------------------------------- */
static void test_node_map_pointer_stability(void) {
    track_ctx_t tctx = { 0, 0, 0 };
    bunord_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    bunord_node_map_t nm;
    CHECK(bunord_node_map_init(&nm, sizeof(int32_t), sizeof(int64_t), bunord_cb_hash_i32, NULL, NULL, &talloc));

    /* Insert 32 anchor elements when capacity is tiny (16 -> 32 -> 64) and record raw pointers */
    const void *saved_keys[32];
    int64_t    *saved_vals[32];
    for (int32_t i = 0; i < 32; ++i) {
        int64_t v = (int64_t)i * 1000 + 11;
        bool ins = false;
        int64_t *vp = (int64_t *)bunord_node_map_insert(&nm, &i, &v, &ins);
        CHECK(vp != NULL && ins);
        saved_vals[i] = vp;
        saved_keys[i] = bunord_node_map_find_key(&nm, &i);
        CHECK(saved_keys[i] != NULL);
    }

    /* Insert 1,200 more elements AND force an explicit large rehash to 4,096 buckets */
    for (int32_t i = 32; i < 1232; ++i) {
        int64_t v = (int64_t)i * 1000 + 11;
        CHECK(bunord_node_map_insert(&nm, &i, &v, NULL) != NULL);
    }
    CHECK(bunord_node_map_rehash(&nm, 4096));
    CHECK(bunord_node_map_capacity(&nm) >= 4096u);

    /* Verify EVERY saved key & value pointer is 100% unchanged after multiple rehashes! */
    for (int32_t i = 0; i < 32; ++i) {
        CHECK(bunord_node_map_find_key(&nm, &i) == saved_keys[i]);
        CHECK((int64_t *)bunord_node_map_get(&nm, &i) == saved_vals[i]);
        CHECK(*(const int32_t *)saved_keys[i] == i);
        CHECK(*saved_vals[i] == (int64_t)i * 1000 + 11);
    }

    /* Mutating through insert_or_assign keeps the exact same node address too! */
    {
        int32_t k = 7;
        int64_t v2 = 7777777;
        bool ins = true;
        int64_t *vp = (int64_t *)bunord_node_map_insert_or_assign(&nm, &k, &v2, &ins);
        CHECK(!ins && vp == saved_vals[7]);
        CHECK(*saved_vals[7] == 7777777);
    }

    /* Erase half and iterate */
    for (int32_t i = 0; i < 1232; i += 2) {
        CHECK(bunord_node_map_erase(&nm, &i));
    }
    CHECK(bunord_node_map_size(&nm) == 616u);

    bunord_node_iter_t it;
    bunord_node_iter_init(&it, &nm);
    size_t cnt = 0;
    while (bunord_node_iter_next(&it)) {
        int32_t k = *(const int32_t *)it.key;
        CHECK((k & 1) == 1);
        cnt++;
    }
    CHECK(cnt == 616u);

    /* `unordered_node_set` (`val_size == 0`) */
    bunord_node_map_t nset;
    CHECK(bunord_node_map_init(&nset, sizeof(uint64_t), 0, bunord_cb_hash_u64, NULL, NULL, &talloc));
    uint64_t sk = 0xDEADBEEFCAFEBABEULL;
    const uint64_t *stable_sk = (const uint64_t *)bunord_node_map_insert(&nset, &sk, NULL, NULL);
    CHECK(stable_sk != NULL && *stable_sk == sk);
    CHECK(bunord_node_map_reserve(&nset, 500));
    CHECK(bunord_node_map_find_key(&nset, &sk) == (const void *)stable_sk);

    bunord_node_map_destroy(&nset);
    bunord_node_map_destroy(&nm);
    CHECK(tctx.active_blocks == 0 && tctx.active_bytes == 0);
}

/* -------------------------------------------------------------------------
 * 4. Multi-Threaded `concurrent_flat_map` & `concurrent_flat_set` Tests
 * ------------------------------------------------------------------------- */
static void inc_counter_visitor(const void *key, void *val, void *user_ctx) {
    (void)key;
    int64_t delta = *(const int64_t *)user_ctx;
    *(int64_t *)val += delta;
}

static void sum_counters_visitor(const void *key, const void *val, void *user_ctx) {
    (void)key;
    *(int64_t *)user_ctx += *(const int64_t *)val;
}

static bool pred_even_key(const void *key, const void *val, void *user_ctx) {
    (void)val;
    (void)user_ctx;
    return (*(const int32_t *)key % 2) == 0;
}

typedef struct {
    bunord_cflat_map_t *cm;
    int                 thread_id;
    int                 ops;
} worker_arg_t;

static void *counter_worker(void *arg) {
    worker_arg_t *w = (worker_arg_t *)arg;
    int64_t init_val = 1;
    int64_t delta    = 1;
    for (int i = 0; i < w->ops; ++i) {
        int32_t key = (int32_t)((i * 31 + w->thread_id * 17) & 255);
        (void)bunord_cflat_map_insert_or_visit(w->cm, &key, &init_val, inc_counter_visitor, &delta, NULL);
    }
    return NULL;
}

static void *mixed_crud_worker(void *arg) {
    worker_arg_t *w = (worker_arg_t *)arg;
    for (int i = 0; i < w->ops; ++i) {
        int32_t key = (int32_t)((i * 13 + w->thread_id * 7) % 1024);
        int64_t val = (int64_t)key * 10 + w->thread_id;
        int op = (i + w->thread_id) % 5;
        if (op == 0 || op == 1) {
            (void)bunord_cflat_map_insert_or_assign(w->cm, &key, &val, NULL);
        } else if (op == 2) {
            int64_t copy = 0;
            if (bunord_cflat_map_get_copy(w->cm, &key, &copy)) {
                /* Value stored for `key` is always `key * 10 + tid` for some tid in 0..7 */
                if (copy / 10 != key) {
                    return (void *)(uintptr_t)1;
                }
            }
        } else if (op == 3) {
            (void)bunord_cflat_map_contains(w->cm, &key);
        } else {
            (void)bunord_cflat_map_erase(w->cm, &key);
        }
    }
    return NULL;
}

static void *cset_worker(void *arg) {
    worker_arg_t *w = (worker_arg_t *)arg;
    /* Each thread inserts 0..499 (overlapping across all threads) */
    for (int32_t k = 0; k < 500; ++k) {
        (void)bunord_cflat_map_insert(w->cm, &k, NULL, NULL);
    }
    return NULL;
}

static void test_concurrent_flat_map(void) {
    /* Phase A: Multi-threaded atomic frequency counting via `insert_or_visit` */
    bunord_cflat_map_t cm;
    CHECK(bunord_cflat_map_init(&cm, sizeof(int32_t), sizeof(int64_t), 32u, bunord_cb_hash_i32, NULL, NULL, NULL));
    CHECK(bunord_cflat_map_empty(&cm));

    enum { NUM_THREADS = 8, OPS_PER_THREAD = 4000 };
    pthread_t tids[NUM_THREADS];
    worker_arg_t args[NUM_THREADS];

    for (int t = 0; t < NUM_THREADS; ++t) {
        args[t].cm        = &cm;
        args[t].thread_id = t;
        args[t].ops       = OPS_PER_THREAD;
        CHECK(pthread_create(&tids[t], NULL, counter_worker, &args[t]) == 0);
    }
    for (int t = 0; t < NUM_THREADS; ++t) {
        CHECK(pthread_join(tids[t], NULL) == 0);
    }

    CHECK(bunord_cflat_map_size(&cm) == 256u);
    int64_t total_count = 0;
    size_t visited = bunord_cflat_map_visit_all(&cm, sum_counters_visitor, &total_count);
    CHECK(visited == 256u);
    CHECK(total_count == (int64_t)NUM_THREADS * OPS_PER_THREAD);

    /* Single-key `visit`, `visit_mut`, `erase_if_key`, and global `erase_if` */
    int32_t k10 = 10;
    int64_t before = 0, after = 0, add5 = 5;
    CHECK(bunord_cflat_map_get_copy(&cm, &k10, &before));
    CHECK(bunord_cflat_map_visit_mut(&cm, &k10, inc_counter_visitor, &add5) == 1u);
    CHECK(bunord_cflat_map_get_copy(&cm, &k10, &after) && after == before + 5);

    int32_t k11 = 11; /* odd => pred_even_key returns false */
    CHECK(!bunord_cflat_map_erase_if_key(&cm, &k11, pred_even_key, NULL));
    CHECK(bunord_cflat_map_erase_if_key(&cm, &k10, pred_even_key, NULL));
    CHECK(!bunord_cflat_map_contains(&cm, &k10));

    /* Erase remaining 127 even keys in 0..255 */
    size_t erased_evens = bunord_cflat_map_erase_if(&cm, pred_even_key, NULL);
    CHECK(erased_evens == 127u);
    CHECK(bunord_cflat_map_size(&cm) == 128u);

    bunord_cflat_map_clear(&cm);
    CHECK(bunord_cflat_map_empty(&cm));

    /* Phase B: High-contention mixed read/insert/assign/erase + shard rehash stress */
    for (int t = 0; t < NUM_THREADS; ++t) {
        args[t].cm        = &cm;
        args[t].thread_id = t;
        args[t].ops       = 5000;
        CHECK(pthread_create(&tids[t], NULL, mixed_crud_worker, &args[t]) == 0);
    }
    for (int t = 0; t < NUM_THREADS; ++t) {
        void *ret = NULL;
        CHECK(pthread_join(tids[t], &ret) == 0);
        CHECK(ret == NULL);
    }
    bunord_cflat_map_destroy(&cm);

    /* Phase C: Concurrent `concurrent_flat_set` (`val_size == 0`) */
    bunord_cflat_map_t cset;
    CHECK(bunord_cflat_map_init(&cset, sizeof(int32_t), 0, 16u, bunord_cb_hash_i32, NULL, NULL, NULL));
    CHECK(bunord_cflat_map_reserve(&cset, 500));
    for (int t = 0; t < 4; ++t) {
        args[t].cm        = &cset;
        args[t].thread_id = t;
        args[t].ops       = 500;
        CHECK(pthread_create(&tids[t], NULL, cset_worker, &args[t]) == 0);
    }
    for (int t = 0; t < 4; ++t) {
        CHECK(pthread_join(tids[t], NULL) == 0);
    }
    CHECK(bunord_cflat_map_size(&cset) == 500u);
    for (int32_t k = 0; k < 500; ++k) {
        CHECK(bunord_cflat_map_contains(&cset, &k));
    }
    bunord_cflat_map_destroy(&cset);
}

int main(void) {
    test_container_hash();
    test_flat_map_and_set();
    test_node_map_pointer_stability();
    test_concurrent_flat_map();

    if (g_fails != 0) {
        fprintf(stderr, "FAILED: %d / %d assertions failed.\n", g_fails, g_checks);
        return 1;
    }
    printf("All %d assertions in test_bunord passed!\n", g_checks);
    return 0;
}
