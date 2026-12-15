#ifdef USE_SINGLE_HEADER
#  define BHEAP_HEADER_ONLY
#  include "bheap.h"
#else
#  include "bheap.h"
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
 * Tracking Allocator (`booster_alloc_t` / `bheap_alloc_t`)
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

/* 16-byte aligned composite task struct to exercise payload alignment under UBSan */
typedef struct {
    double   priority;
    uint64_t task_id;
} task_item_t;

static int cmp_task_min(const void *a, const void *b, void *ctx) {
    int *cmp_counter = (int *)ctx;
    if (cmp_counter) (*cmp_counter)++;
    const task_item_t *ta = (const task_item_t *)a;
    const task_item_t *tb = (const task_item_t *)b;
    if (ta->priority < tb->priority) return -1;
    if (ta->priority > tb->priority) return 1;
    return (ta->task_id < tb->task_id) ? -1 : ((ta->task_id > tb->task_id) ? 1 : 0);
}

/* -------------------------------------------------------------------------
 * 1. Mutable Pairing Heap: Push, O(1) Merge, Decrease/Increase/Update, Erase
 * ------------------------------------------------------------------------- */
static void test_pairing_heap_operations_and_merge(void) {
    track_ctx_t   tctx   = { 0u, 0u };
    bheap_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };
    int           cmps   = 0;

    bheap_pairing_t h1, h2;
    CHECK(bheap_pairing_init(&h1, sizeof(task_item_t), cmp_task_min, &cmps, &talloc) == BHEAP_OK);
    CHECK(bheap_pairing_init(&h2, sizeof(task_item_t), cmp_task_min, &cmps, &talloc) == BHEAP_OK);
    CHECK(bheap_pairing_empty(&h1));

    bheap_pair_handle_t *hnd_a[5];
    bheap_pair_handle_t *hnd_b[5];

    const double prio_a[5] = { 50.0, 30.0, 70.0, 10.0, 90.0 };
    const double prio_b[5] = { 40.0, 20.0, 80.0, 15.0, 60.0 };

    for (size_t i = 0u; i < 5u; ++i) {
        task_item_t ta = { prio_a[i], 100u + i };
        task_item_t tb = { prio_b[i], 200u + i };
        CHECK(bheap_pairing_push(&h1, &ta, &hnd_a[i]) == BHEAP_OK);
        CHECK(bheap_pairing_push(&h2, &tb, &hnd_b[i]) == BHEAP_OK);
    }

    CHECK(bheap_pairing_size(&h1) == 5u && bheap_pairing_size(&h2) == 5u);
    CHECK(((const task_item_t *)bheap_pairing_top(&h1))->priority == 10.0);
    CHECK(((const task_item_t *)bheap_pairing_top(&h2))->priority == 15.0);

    /* O(1) meld of h2 into h1 — handles from BOTH h1 and h2 remain valid in h1! */
    int cmps_before_merge = cmps;
    CHECK(bheap_pairing_merge(&h1, &h2) == BHEAP_OK);
    CHECK(cmps - cmps_before_merge == 1); /* Strict O(1): exactly 1 link comparison! */
    CHECK(bheap_pairing_size(&h1) == 10u);
    CHECK(bheap_pairing_empty(&h2) && bheap_pairing_size(&h2) == 0u);

    /* O(1) decrease_key on a handle originally pushed into h2 (80.0 -> 2.0, becomes new top!) */
    task_item_t promoted = { 2.0, 202u };
    CHECK(bheap_pairing_decrease_key(&h1, hnd_b[2], &promoted) == BHEAP_OK);
    CHECK(((const task_item_t *)bheap_pairing_top(&h1))->priority == 2.0);
    CHECK(((const task_item_t *)bheap_pairing_handle_value(&h1, hnd_b[2]))->task_id == 202u);

    /* increase_key on current root (2.0 -> 95.0): next minimum 10.0 rises to top! */
    task_item_t demoted = { 95.0, 202u };
    CHECK(bheap_pairing_increase_key(&h1, hnd_b[2], &demoted) == BHEAP_OK);
    CHECK(((const task_item_t *)bheap_pairing_top(&h1))->priority == 10.0);

    /* Automatic `update` in both directions on interior handles */
    task_item_t upd_up = { 5.0, 100u }; /* 50.0 -> 5.0 */
    CHECK(bheap_pairing_update(&h1, hnd_a[0], &upd_up) == BHEAP_OK);
    CHECK(((const task_item_t *)bheap_pairing_top(&h1))->priority == 5.0);

    task_item_t upd_down = { 65.0, 203u }; /* 15.0 -> 65.0 */
    CHECK(bheap_pairing_update(&h1, hnd_b[3], &upd_down) == BHEAP_OK);

    /* Erase both an interior handle (30.0) and the root handle (5.0) */
    task_item_t erased = { 0.0, 0u };
    CHECK(bheap_pairing_erase(&h1, hnd_a[1], &erased) == BHEAP_OK);
    CHECK(erased.priority == 30.0 && erased.task_id == 101u);

    CHECK(bheap_pairing_erase(&h1, hnd_a[0], &erased) == BHEAP_OK);
    CHECK(erased.priority == 5.0 && erased.task_id == 100u);
    CHECK(bheap_pairing_size(&h1) == 8u);

    /* Remaining 8 elements must pop in exact sorted non-decreasing order */
    const double expected_order[8] = { 10.0, 20.0, 40.0, 60.0, 65.0, 70.0, 90.0, 95.0 };
    for (size_t i = 0u; i < 8u; ++i) {
        task_item_t popped = { -1.0, 0u };
        CHECK(bheap_pairing_pop(&h1, &popped) == BHEAP_OK);
        CHECK(popped.priority == expected_order[i]);
    }
    CHECK(bheap_pairing_empty(&h1));
    CHECK(bheap_pairing_pop(&h1, NULL) == BHEAP_ERR_EMPTY);

    /* Push after pop reuses pooled nodes from free_list with zero extra allocations */
    size_t blocks_pooled = tctx.active_blocks;
    for (size_t i = 0u; i < 6u; ++i) {
        task_item_t t = { (double)(6u - i), i };
        CHECK(bheap_pairing_push(&h1, &t, NULL) == BHEAP_OK);
    }
    CHECK(tctx.active_blocks == blocks_pooled);

    bheap_pairing_destroy(&h1);
    bheap_pairing_destroy(&h2);
    CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);
}

/* -------------------------------------------------------------------------
 * 2. Pairing Heap Max-Heap & Randomized 1,000-Node Mutation Stress Test
 * ------------------------------------------------------------------------- */
static uint32_t lcg_next(uint32_t *state) {
    *state = (*state * 1664525u) + 1013904223u;
    return *state;
}

static void test_pairing_heap_randomized_stress(void) {
    track_ctx_t   tctx   = { 0u, 0u };
    bheap_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    bheap_pairing_t maxh;
    CHECK(bheap_pairing_init(&maxh, sizeof(int32_t), bheap_cmp_i32_max, NULL, &talloc) == BHEAP_OK);

    enum { N = 600 };
    bheap_pair_handle_t *handles[N];
    bool                 alive[N];
    uint32_t             rng = 0xC0FFEE11u;

    for (int i = 0; i < N; ++i) {
        int32_t val = (int32_t)(lcg_next(&rng) % 10000u) - 5000;
        CHECK(bheap_pairing_push(&maxh, &val, &handles[i]) == BHEAP_OK);
        alive[i] = true;
    }

    /* Perform 400 random updates (both increases & decreases) and 150 random erases */
    for (int step = 0; step < 400; ++step) {
        int idx = (int)(lcg_next(&rng) % (uint32_t)N);
        if (alive[idx]) {
            int32_t new_val = (int32_t)(lcg_next(&rng) % 20000u) - 10000;
            CHECK(bheap_pairing_update(&maxh, handles[idx], &new_val) == BHEAP_OK);
        }
    }
    size_t erased_cnt = 0u;
    for (int step = 0; step < 200 && erased_cnt < 150u; ++step) {
        int idx = (int)(lcg_next(&rng) % (uint32_t)N);
        if (alive[idx]) {
            CHECK(bheap_pairing_erase(&maxh, handles[idx], NULL) == BHEAP_OK);
            alive[idx] = false;
            erased_cnt++;
        }
    }

    CHECK(bheap_pairing_size(&maxh) == (size_t)N - erased_cnt);

    int32_t prev = INT32_MAX;
    size_t  popped_cnt = 0u;
    while (!bheap_pairing_empty(&maxh)) {
        int32_t cur = 0;
        CHECK(bheap_pairing_pop(&maxh, &cur) == BHEAP_OK);
        CHECK(cur <= prev);
        prev = cur;
        popped_cnt++;
    }
    CHECK(popped_cnt == (size_t)N - erased_cnt);

    bheap_pairing_destroy(&maxh);
    CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);
}

/* -------------------------------------------------------------------------
 * 3. Mutable D-ary Heap Across Arities d = 2, 4, 8 + Stable Handle Table
 * ------------------------------------------------------------------------- */
static void test_dary_heap_arities_and_handles(void) {
    track_ctx_t   tctx   = { 0u, 0u };
    bheap_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    /* Invalid arity (< 2) rejected */
    bheap_dary_t bad;
    CHECK(bheap_dary_init(&bad, 1u, sizeof(int32_t), false, bheap_cmp_i32_min, NULL, &talloc) ==
          BHEAP_ERR_INVALID_ARG);

    const size_t arities[3] = { 2u, 4u, 8u };
    for (size_t a = 0u; a < 3u; ++a) {
        size_t d = arities[a];

        /* Part A: Untracked compact mode (`track_handles == false`) */
        bheap_dary_t raw_h;
        CHECK(bheap_dary_init(&raw_h, d, sizeof(int32_t), false, bheap_cmp_i32_min, NULL, &talloc) ==
              BHEAP_OK);
        CHECK(bheap_dary_arity(&raw_h) == d);
        CHECK(bheap_dary_reserve(&raw_h, 64u) == BHEAP_OK);
        CHECK(bheap_dary_capacity(&raw_h) >= 64u);

        uint32_t rng = 0x12345678u + (uint32_t)d;
        for (int i = 0; i < 150; ++i) {
            int32_t v = (int32_t)(lcg_next(&rng) % 5000u);
            CHECK(bheap_dary_push(&raw_h, &v, NULL) == BHEAP_OK);
        }
        int32_t last_min = INT32_MIN;
        for (int i = 0; i < 150; ++i) {
            int32_t cur = 0;
            CHECK(bheap_dary_pop(&raw_h, &cur) == BHEAP_OK);
            CHECK(cur >= last_min);
            last_min = cur;
        }
        CHECK(bheap_dary_empty(&raw_h));
        bheap_dary_destroy(&raw_h);

        /* Part B: Tracked mutable handle mode (`track_handles == true`) */
        bheap_dary_t mh;
        CHECK(bheap_dary_init(&mh, d, sizeof(int64_t), true, bheap_cmp_i64_min, NULL, &talloc) ==
              BHEAP_OK);

        enum { M = 240 };
        bheap_dary_handle_t hnds[M];
        int64_t             mirror[M];
        bool                in_heap[M];

        for (int i = 0; i < M; ++i) {
            mirror[i]  = (int64_t)(lcg_next(&rng) % 10000u);
            in_heap[i] = true;
            CHECK(bheap_dary_push(&mh, &mirror[i], &hnds[i]) == BHEAP_OK);
            CHECK(bheap_dary_handle_is_valid(&mh, hnds[i]));
        }

        /* Mutate 200 entries up and down, checking handle_value tracks exact sifted positions */
        for (int step = 0; step < 200; ++step) {
            int idx = (int)(lcg_next(&rng) % (uint32_t)M);
            int64_t nv = (int64_t)(lcg_next(&rng) % 20000u) - 5000;
            mirror[idx] = nv;
            if ((step & 1) == 0) {
                CHECK(bheap_dary_update(&mh, hnds[idx], &nv) == BHEAP_OK);
            } else if (nv < *(const int64_t *)bheap_dary_handle_value(&mh, hnds[idx])) {
                CHECK(bheap_dary_decrease_key(&mh, hnds[idx], &nv) == BHEAP_OK);
            } else {
                CHECK(bheap_dary_increase_key(&mh, hnds[idx], &nv) == BHEAP_OK);
            }
            CHECK(*(const int64_t *)bheap_dary_handle_value(&mh, hnds[idx]) == nv);
        }

        /* Verify every live handle still resolves to its exact mirrored value */
        for (int i = 0; i < M; ++i) {
            const int64_t *vp = (const int64_t *)bheap_dary_handle_value(&mh, hnds[i]);
            CHECK(vp != NULL && *vp == mirror[i]);
        }

        /* Erase every 3rd element and verify stale handle rejection (`BHEAP_ERR_STALE_HANDLE`) */
        size_t expect_rem = (size_t)M;
        for (int i = 0; i < M; i += 3) {
            int64_t out_v = 0;
            CHECK(bheap_dary_erase(&mh, hnds[i], &out_v) == BHEAP_OK);
            CHECK(out_v == mirror[i]);
            in_heap[i] = false;
            expect_rem--;

            /* Stale handle must now be rejected even if new pushes recycle its slot! */
            CHECK(!bheap_dary_handle_is_valid(&mh, hnds[i]));
            CHECK(bheap_dary_update(&mh, hnds[i], &out_v) == BHEAP_ERR_STALE_HANDLE);
            CHECK(bheap_dary_erase(&mh, hnds[i], NULL) == BHEAP_ERR_STALE_HANDLE);
        }
        CHECK(bheap_dary_size(&mh) == expect_rem);
        for (int i = 0; i < M; ++i) {
            CHECK(bheap_dary_handle_is_valid(&mh, hnds[i]) == in_heap[i]);
        }

        /* Push 20 fresh items (recycling freed slots) and verify old erased handles STAY invalid */
        for (int k = 0; k < 20; ++k) {
            int64_t fresh = (int64_t)(k * 7 - 100);
            bheap_dary_handle_t fh;
            CHECK(bheap_dary_push(&mh, &fresh, &fh) == BHEAP_OK);
            CHECK(bheap_dary_handle_is_valid(&mh, fh));
            expect_rem++;
        }
        CHECK(!bheap_dary_handle_is_valid(&mh, hnds[0]));

        /* Drain all remaining items and verify global sorted order */
        int64_t prev_v = INT64_MIN;
        for (size_t k = 0u; k < expect_rem; ++k) {
            int64_t cur_v = 0;
            CHECK(bheap_dary_pop(&mh, &cur_v) == BHEAP_OK);
            CHECK(cur_v >= prev_v);
            prev_v = cur_v;
        }
        CHECK(bheap_dary_empty(&mh));

        /* Clear invalidates live handles */
        int64_t one = 42;
        bheap_dary_handle_t h_one;
        CHECK(bheap_dary_push(&mh, &one, &h_one) == BHEAP_OK);
        CHECK(bheap_dary_handle_is_valid(&mh, h_one));
        bheap_dary_clear(&mh);
        CHECK(!bheap_dary_handle_is_valid(&mh, h_one));

        bheap_dary_destroy(&mh);
    }

    CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);
}

int main(void) {
    CHECK(strcmp(bheap_err_str(BHEAP_OK), "ok") == 0);
    CHECK(bheap_cmp_u64_min(&(uint64_t){ 1u }, &(uint64_t){ 2u }, NULL) < 0);
    CHECK(bheap_cmp_u64_max(&(uint64_t){ 1u }, &(uint64_t){ 2u }, NULL) > 0);
    CHECK(bheap_cmp_f64_min(&(double){ 1.5 }, &(double){ 2.5 }, NULL) < 0);
    CHECK(bheap_cmp_f64_max(&(double){ 1.5 }, &(double){ 2.5 }, NULL) > 0);

    test_pairing_heap_operations_and_merge();
    test_pairing_heap_randomized_stress();
    test_dary_heap_arities_and_handles();

    if (g_fails != 0) {
        fprintf(stderr, "FAILED: %d / %d checks failed\n", g_fails, g_checks);
        return 1;
    }
    printf("PASS: all %d assertions succeeded\n", g_checks);
    return 0;
}
