#ifdef USE_SINGLE_HEADER
#  define BICL_HEADER_ONLY
#  include "bicl.h"
#else
#  include "bicl.h"
#endif

#include <limits.h>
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
 * Tracking & Fault-Injecting Allocator (booster_alloc_t / bicl_alloc_t)
 * ------------------------------------------------------------------------- */
typedef struct {
    size_t active_blocks;
    size_t active_bytes;
    size_t total_allocs;
    bool   fail_next;
} track_ctx_t;

static void *track_alloc_fn(size_t bytes, size_t align, void *ctx) {
    track_ctx_t *t = (track_ctx_t *)ctx;
    if (t->fail_next) {
        return NULL;
    }
    if (bytes == 0u) bytes = 1u;
    if (align < 16u) align = 16u;
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) return NULL;
    uintptr_t start   = (uintptr_t)raw + sizeof(void *);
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
    if (bytes == 0u) bytes = 1u;
    t->active_blocks--;
    t->active_bytes -= bytes;
    free(((void **)ptr)[-1]);
}

/* -------------------------------------------------------------------------
 * 1. Discrete Interval Constructors & Algebra
 * ------------------------------------------------------------------------- */
static void test_intervals(void) {
    bicl_interval_t ro = bicl_ival_right_open(2, 6); /* [2, 6) */
    bicl_interval_t cl = bicl_ival_closed(2, 5);     /* [2, 5] == [2, 6) */
    bicl_interval_t lo = bicl_ival_left_open(1, 5);  /* (1, 5] == [2, 6) */
    bicl_interval_t op = bicl_ival_open(1, 6);       /* (1, 6) == [2, 6) */

    CHECK(!bicl_ival_is_empty(ro));
    CHECK(bicl_ival_equal(ro, cl));
    CHECK(bicl_ival_equal(ro, lo));
    CHECK(bicl_ival_equal(ro, op));
    CHECK(bicl_ival_length(ro) == 4u);

    CHECK(bicl_ival_is_empty(bicl_ival_empty()));
    CHECK(bicl_ival_is_empty(bicl_ival_right_open(5, 5)));
    CHECK(bicl_ival_is_empty(bicl_ival_right_open(7, 3)));
    CHECK(bicl_ival_is_empty(bicl_ival_closed(5, 4)));
    CHECK(!bicl_ival_is_empty(bicl_ival_closed(5, 5)));
    CHECK(bicl_ival_length(bicl_ival_closed(5, 5)) == 1u);
    CHECK(bicl_ival_is_empty(bicl_ival_left_open(5, 5)));
    CHECK(bicl_ival_is_empty(bicl_ival_open(5, 6)));
    CHECK(!bicl_ival_is_empty(bicl_ival_open(5, 7)));
    CHECK(bicl_ival_equal(bicl_ival_open(5, 7), bicl_ival_right_open(6, 7)));
    CHECK(bicl_ival_equal(bicl_ival_right_open(9, 2), bicl_ival_empty()));

    /* Point & interval containment */
    CHECK(!bicl_ival_contains_point(ro, 1));
    CHECK(bicl_ival_contains_point(ro, 2));
    CHECK(bicl_ival_contains_point(ro, 5));
    CHECK(!bicl_ival_contains_point(ro, 6));
    CHECK(bicl_ival_contains(ro, bicl_ival_right_open(3, 5)));
    CHECK(bicl_ival_contains(ro, ro));
    CHECK(bicl_ival_contains(ro, bicl_ival_empty()));
    CHECK(!bicl_ival_contains(bicl_ival_empty(), ro));
    CHECK(!bicl_ival_contains(ro, bicl_ival_right_open(1, 5)));

    /* Intersects, touches, intersect, hull */
    bicl_interval_t adj = bicl_ival_right_open(6, 10);
    bicl_interval_t ovl = bicl_ival_right_open(4, 9);
    CHECK(!bicl_ival_intersects(ro, adj));
    CHECK(bicl_ival_touches(ro, adj));
    CHECK(bicl_ival_touches(adj, ro));
    CHECK(bicl_ival_intersects(ro, ovl));
    CHECK(!bicl_ival_touches(ro, ovl));
    CHECK(bicl_ival_is_empty(bicl_ival_intersect(ro, adj)));
    CHECK(bicl_ival_equal(bicl_ival_intersect(ro, ovl), bicl_ival_right_open(4, 6)));
    CHECK(bicl_ival_equal(bicl_ival_hull(ro, adj), bicl_ival_right_open(2, 10)));
    CHECK(bicl_ival_equal(bicl_ival_hull(bicl_ival_empty(), ro), ro));

    /* Negative & extreme int64_t spans without signed overflow */
    bicl_interval_t neg = bicl_ival_right_open(-100, 150);
    CHECK(bicl_ival_length(neg) == 250u);
    CHECK(bicl_ival_contains_point(neg, -100));
    CHECK(bicl_ival_contains_point(neg, 0));
    CHECK(!bicl_ival_contains_point(neg, 150));

    bicl_interval_t wide = bicl_ival_right_open(INT64_MIN, INT64_MAX);
    CHECK(bicl_ival_length(wide) == UINT64_MAX);
    CHECK(strcmp(bicl_err_str(BICL_OK), "ok") == 0);
}

/* -------------------------------------------------------------------------
 * 2. Three Interval Set Semantics (Joining, Separate, Split)
 * ------------------------------------------------------------------------- */
static void test_three_interval_set_semantics(void) {
    track_ctx_t tctx = { 0u, 0u, 0u, false };
    bicl_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    bicl_interval_set_t          join_s;
    bicl_separate_interval_set_t sep_s;
    bicl_split_interval_set_t    split_s;

    bicl_iset_init(&join_s, &talloc);
    bicl_sep_set_init(&sep_s, &talloc);
    bicl_split_set_init(&split_s, &talloc);

    /* Touching intervals: [1, 3) + [3, 5) */
    CHECK(bicl_iset_add(&join_s, bicl_ival_right_open(1, 3)) == BICL_OK);
    CHECK(bicl_iset_add(&join_s, bicl_ival_right_open(3, 5)) == BICL_OK);

    CHECK(bicl_sep_set_add(&sep_s, bicl_ival_right_open(1, 3)) == BICL_OK);
    CHECK(bicl_sep_set_add(&sep_s, bicl_ival_right_open(3, 5)) == BICL_OK);

    CHECK(bicl_split_set_add(&split_s, bicl_ival_right_open(1, 3)) == BICL_OK);
    CHECK(bicl_split_set_add(&split_s, bicl_ival_right_open(3, 5)) == BICL_OK);

    /* Joining coalesces [1, 3) + [3, 5) -> [1, 5); Separate & Split keep 2 pieces */
    CHECK(bicl_iset_iterative_size(&join_s) == 1u);
    CHECK(bicl_ival_equal(bicl_iset_at(&join_s, 0u), bicl_ival_right_open(1, 5)));

    CHECK(bicl_sep_set_iterative_size(&sep_s) == 2u);
    CHECK(bicl_ival_equal(bicl_sep_set_at(&sep_s, 0u), bicl_ival_right_open(1, 3)));
    CHECK(bicl_ival_equal(bicl_sep_set_at(&sep_s, 1u), bicl_ival_right_open(3, 5)));

    CHECK(bicl_split_set_iterative_size(&split_s) == 2u);
    CHECK(bicl_ival_equal(bicl_split_set_at(&split_s, 0u), bicl_ival_right_open(1, 3)));
    CHECK(bicl_ival_equal(bicl_split_set_at(&split_s, 1u), bicl_ival_right_open(3, 5)));

    /* All three cover the exact same points (cardinality 4, hull [1, 5)) */
    CHECK(bicl_iset_cardinality(&join_s) == 4u);
    CHECK(bicl_sep_set_cardinality(&sep_s) == 4u);
    CHECK(bicl_split_set_cardinality(&split_s) == 4u);
    CHECK(bicl_set_element_equal(bicl_view_iset(&join_s), bicl_view_sep_set(&sep_s)));
    CHECK(bicl_set_element_equal(bicl_view_iset(&join_s), bicl_view_split_set(&split_s)));

    /* Set-theoretic contains_interval([2, 4)) across split boundary 3! */
    CHECK(bicl_iset_contains_interval(&join_s, bicl_ival_right_open(2, 4)));
    CHECK(bicl_sep_set_contains_interval(&sep_s, bicl_ival_right_open(2, 4)));
    CHECK(bicl_split_set_contains_interval(&split_s, bicl_ival_right_open(2, 4)));

    /* Add overlapping [4, 8):
     * - join_s:  [1, 8) (1 piece)
     * - sep_s:   [1, 3), [3, 8) (2 pieces: [3, 5) merges with [4, 8), boundary 3 kept!)
     * - split_s: [1, 3), [3, 4), [4, 5), [5, 8) (4 pieces: every boundary preserved!)
     */
    CHECK(bicl_iset_add(&join_s, bicl_ival_right_open(4, 8)) == BICL_OK);
    CHECK(bicl_sep_set_add(&sep_s, bicl_ival_right_open(4, 8)) == BICL_OK);
    CHECK(bicl_split_set_add(&split_s, bicl_ival_right_open(4, 8)) == BICL_OK);

    CHECK(bicl_iset_iterative_size(&join_s) == 1u);
    CHECK(bicl_ival_equal(bicl_iset_at(&join_s, 0u), bicl_ival_right_open(1, 8)));

    CHECK(bicl_sep_set_iterative_size(&sep_s) == 2u);
    CHECK(bicl_ival_equal(bicl_sep_set_at(&sep_s, 0u), bicl_ival_right_open(1, 3)));
    CHECK(bicl_ival_equal(bicl_sep_set_at(&sep_s, 1u), bicl_ival_right_open(3, 8)));

    CHECK(bicl_split_set_iterative_size(&split_s) == 4u);
    CHECK(bicl_ival_equal(bicl_split_set_at(&split_s, 0u), bicl_ival_right_open(1, 3)));
    CHECK(bicl_ival_equal(bicl_split_set_at(&split_s, 1u), bicl_ival_right_open(3, 4)));
    CHECK(bicl_ival_equal(bicl_split_set_at(&split_s, 2u), bicl_ival_right_open(4, 5)));
    CHECK(bicl_ival_equal(bicl_split_set_at(&split_s, 3u), bicl_ival_right_open(5, 8)));

    CHECK(bicl_set_element_equal(bicl_view_iset(&join_s), bicl_view_sep_set(&sep_s)));
    CHECK(bicl_set_element_equal(bicl_view_sep_set(&sep_s), bicl_view_split_set(&split_s)));

    /* Classic split_interval_set test: [1, 5) + [3, 7) -> [1, 3), [3, 5), [5, 7) */
    bicl_split_interval_set_t classic_split;
    bicl_split_set_init(&classic_split, &talloc);
    CHECK(bicl_split_set_add(&classic_split, bicl_ival_right_open(1, 5)) == BICL_OK);
    CHECK(bicl_split_set_add(&classic_split, bicl_ival_right_open(3, 7)) == BICL_OK);
    CHECK(bicl_split_set_iterative_size(&classic_split) == 3u);
    CHECK(bicl_ival_equal(bicl_split_set_at(&classic_split, 0u), bicl_ival_right_open(1, 3)));
    CHECK(bicl_ival_equal(bicl_split_set_at(&classic_split, 1u), bicl_ival_right_open(3, 5)));
    CHECK(bicl_ival_equal(bicl_split_set_at(&classic_split, 2u), bicl_ival_right_open(5, 7)));

    /* Inner split: [1, 10) + [3, 7) -> [1, 3), [3, 7), [7, 10) */
    bicl_split_set_clear(&classic_split);
    CHECK(bicl_split_set_add(&classic_split, bicl_ival_right_open(1, 10)) == BICL_OK);
    CHECK(bicl_split_set_add(&classic_split, bicl_ival_right_open(3, 7)) == BICL_OK);
    CHECK(bicl_split_set_iterative_size(&classic_split) == 3u);
    CHECK(bicl_ival_equal(bicl_split_set_at(&classic_split, 0u), bicl_ival_right_open(1, 3)));
    CHECK(bicl_ival_equal(bicl_split_set_at(&classic_split, 1u), bicl_ival_right_open(3, 7)));
    CHECK(bicl_ival_equal(bicl_split_set_at(&classic_split, 2u), bicl_ival_right_open(7, 10)));

    /* Subtraction: [1, 10) - [4, 6) -> [1, 4), [6, 10) */
    bicl_iset_clear(&join_s);
    CHECK(bicl_iset_add(&join_s, bicl_ival_right_open(1, 10)) == BICL_OK);
    CHECK(bicl_iset_subtract(&join_s, bicl_ival_right_open(4, 6)) == BICL_OK);
    CHECK(bicl_iset_iterative_size(&join_s) == 2u);
    CHECK(bicl_ival_equal(bicl_iset_at(&join_s, 0u), bicl_ival_right_open(1, 4)));
    CHECK(bicl_ival_equal(bicl_iset_at(&join_s, 1u), bicl_ival_right_open(6, 10)));
    CHECK(bicl_iset_contains_point(&join_s, 3));
    CHECK(!bicl_iset_contains_point(&join_s, 4));
    CHECK(!bicl_iset_contains_point(&join_s, 5));
    CHECK(bicl_iset_contains_point(&join_s, 6));
    CHECK(bicl_ival_equal(bicl_iset_hull(&join_s), bicl_ival_right_open(1, 10)));

    /* Range query find_overlapping, intersect_with, symmetric_difference (flip), iteration */
    bicl_interval_slice_t sl = bicl_split_set_find_overlapping(&split_s, bicl_ival_right_open(3, 5));
    CHECK(sl.count == 2u);
    CHECK(sl.first_index == 1u);
    CHECK(bicl_ival_equal(sl.items[0], bicl_ival_right_open(3, 4)));
    CHECK(bicl_ival_equal(sl.items[1], bicl_ival_right_open(4, 5)));

    /* Flip (symmetric difference): {[1, 4), [6, 10)} ^ [3, 7) -> {[1, 3), [4, 6), [7, 10)} */
    CHECK(bicl_iset_flip_interval(&join_s, bicl_ival_right_open(3, 7)) == BICL_OK);
    CHECK(bicl_iset_iterative_size(&join_s) == 3u);
    CHECK(bicl_ival_equal(bicl_iset_at(&join_s, 0u), bicl_ival_right_open(1, 3)));
    CHECK(bicl_ival_equal(bicl_iset_at(&join_s, 1u), bicl_ival_right_open(4, 6)));
    CHECK(bicl_ival_equal(bicl_iset_at(&join_s, 2u), bicl_ival_right_open(7, 10)));

    /* Intersect set with set */
    bicl_interval_set_t mask;
    bicl_iset_init(&mask, &talloc);
    CHECK(bicl_iset_add(&mask, bicl_ival_right_open(2, 8)) == BICL_OK);
    CHECK(bicl_iset_intersect_with(&join_s, &mask) == BICL_OK);
    CHECK(bicl_iset_iterative_size(&join_s) == 3u);
    CHECK(bicl_ival_equal(bicl_iset_at(&join_s, 0u), bicl_ival_right_open(2, 3)));
    CHECK(bicl_ival_equal(bicl_iset_at(&join_s, 1u), bicl_ival_right_open(4, 6)));
    CHECK(bicl_ival_equal(bicl_iset_at(&join_s, 2u), bicl_ival_right_open(7, 8)));
    CHECK(bicl_set_contains_set(bicl_view_iset(&mask), bicl_view_iset(&join_s)));
    CHECK(!bicl_set_contains_set(bicl_view_iset(&join_s), bicl_view_iset(&mask)));

    /* Iterator traversal */
    bicl_set_iter_t it = bicl_set_iter_begin(bicl_view_iset(&join_s));
    bicl_interval_t cur_iv;
    size_t seen = 0u;
    while (bicl_set_iter_next(&it, &cur_iv)) {
        CHECK(bicl_ival_equal(cur_iv, bicl_iset_at(&join_s, seen)));
        seen++;
    }
    CHECK(seen == 3u);

    /* Large multi-overlap split (>40 pieces) to exercise heap temp buffer */
    bicl_split_set_clear(&classic_split);
    for (int i = 0; i < 40; ++i) {
        CHECK(bicl_split_set_add(&classic_split, bicl_ival_right_open(i * 4, i * 4 + 2)) == BICL_OK);
    }
    CHECK(bicl_split_set_add(&classic_split, bicl_ival_right_open(1, 160)) == BICL_OK);
    CHECK(bicl_split_set_cardinality(&classic_split) == 160u);
    CHECK(bicl_split_set_iterative_size(&classic_split) == 81u);

    /* OOM safety check */
    bicl_interval_set_t oom_s;
    bicl_iset_init(&oom_s, &talloc);
    tctx.fail_next = true;
    CHECK(bicl_iset_add(&oom_s, bicl_ival_right_open(0, 10)) == BICL_ERR_OOM);
    CHECK(bicl_iset_iterative_size(&oom_s) == 0u);
    tctx.fail_next = false;

    bicl_iset_destroy(&oom_s);
    bicl_iset_destroy(&mask);
    bicl_split_set_destroy(&classic_split);
    bicl_split_set_destroy(&split_s);
    bicl_sep_set_destroy(&sep_s);
    bicl_iset_destroy(&join_s);

    CHECK(tctx.active_blocks == 0u);
    CHECK(tctx.active_bytes == 0u);
}

/* -------------------------------------------------------------------------
 * 3. Aggregate-on-Overlap Interval Map (bicl_interval_map_t)
 * ------------------------------------------------------------------------- */
static int64_t bitmask_or_fn(int64_t cur, int64_t delta, void *ctx) {
    (void)ctx;
    return cur | delta;
}

static int64_t bitmask_clear_fn(int64_t cur, int64_t delta, void *ctx) {
    (void)ctx;
    return cur & ~delta;
}

static void test_interval_map(void) {
    track_ctx_t tctx = { 0u, 0u, 0u, false };
    bicl_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    bicl_interval_map_t m;
    bicl_imap_init(&m, &talloc);

    /* Additive overlap: [0, 10): +5, [3, 7): +2 -> [0, 3):5, [3, 7):7, [7, 10):5 */
    CHECK(bicl_imap_add(&m, bicl_ival_right_open(0, 10), 5) == BICL_OK);
    CHECK(bicl_imap_add(&m, bicl_ival_right_open(3, 7), 2) == BICL_OK);
    CHECK(bicl_imap_iterative_size(&m) == 3u);
    CHECK(bicl_imap_cardinality(&m) == 10u);

    int64_t v = -1;
    CHECK(bicl_imap_query_point(&m, 1, &v) && v == 5);
    CHECK(bicl_imap_query_point(&m, 5, &v) && v == 7);
    CHECK(bicl_imap_query_point(&m, 9, &v) && v == 5);
    CHECK(!bicl_imap_query_point(&m, 10, &v) && v == 0);

    /* Subtract [3, 7): -2 -> coalesces [0, 3):5 + [3, 7):5 + [7, 10):5 back into [0, 10):5! */
    CHECK(bicl_imap_subtract(&m, bicl_ival_right_open(3, 7), 2) == BICL_OK);
    CHECK(bicl_imap_iterative_size(&m) == 1u);
    CHECK(bicl_ival_equal(bicl_imap_at(&m, 0u).interval, bicl_ival_right_open(0, 10)));
    CHECK(bicl_imap_at(&m, 0u).value == 5);

    /* Identity (0) absorption: subtract [2, 8): 5 -> [0, 2):5, [8, 10):5 (middle [2, 8) absorbed!) */
    CHECK(bicl_imap_subtract(&m, bicl_ival_right_open(2, 8), 5) == BICL_OK);
    CHECK(bicl_imap_iterative_size(&m) == 2u);
    CHECK(!bicl_imap_contains_point(&m, 4));
    CHECK(bicl_imap_cardinality(&m) == 4u);

    /* Partial absorber subtract on unmapped gap [3, 7) is a no-op */
    CHECK(bicl_imap_subtract(&m, bicl_ival_right_open(3, 7), 99) == BICL_OK);
    CHECK(bicl_imap_iterative_size(&m) == 2u);

    /* set() overwrite and neighbor coalescing: set([2, 8), 5) bridges back to [0, 10):5 */
    CHECK(bicl_imap_set(&m, bicl_ival_right_open(2, 8), 5) == BICL_OK);
    CHECK(bicl_imap_iterative_size(&m) == 1u);
    CHECK(bicl_ival_equal(bicl_imap_at(&m, 0u).interval, bicl_ival_right_open(0, 10)));

    /* set() with identity 0 erases range; erase() cuts out arbitrary range */
    CHECK(bicl_imap_set(&m, bicl_ival_right_open(4, 6), 0) == BICL_OK);
    CHECK(bicl_imap_iterative_size(&m) == 2u);
    CHECK(bicl_imap_erase(&m, bicl_ival_right_open(1, 9)) == BICL_OK);
    CHECK(bicl_imap_iterative_size(&m) == 2u);
    CHECK(bicl_ival_equal(bicl_imap_at(&m, 0u).interval, bicl_ival_right_open(0, 1)));
    CHECK(bicl_ival_equal(bicl_imap_at(&m, 1u).interval, bicl_ival_right_open(9, 10)));

    /* Custom bitmask combine callback (ACL permission bitmasks across address ranges) */
    bicl_interval_map_t acl;
    bicl_imap_init_custom(
        &acl, bitmask_or_fn, bitmask_clear_fn, 0, BICL_MAP_PARTIAL_ABSORBER, NULL, &talloc);
    CHECK(bicl_imap_add(&acl, bicl_ival_right_open(0x1000, 0x4000), 0x1) == BICL_OK); /* READ */
    CHECK(bicl_imap_add(&acl, bicl_ival_right_open(0x2000, 0x5000), 0x2) == BICL_OK); /* WRITE */
    CHECK(bicl_imap_query_point(&acl, 0x1500, &v) && v == 0x1);
    CHECK(bicl_imap_query_point(&acl, 0x2500, &v) && v == 0x3);
    CHECK(bicl_imap_query_point(&acl, 0x4500, &v) && v == 0x2);

    /* Revoke READ across [0x0, 0x6000): clears 0x1 without creating bogus entries in gaps */
    CHECK(bicl_imap_subtract(&acl, bicl_ival_right_open(0x0, 0x6000), 0x1) == BICL_OK);
    CHECK(bicl_imap_iterative_size(&acl) == 1u);
    CHECK(bicl_ival_equal(bicl_imap_at(&acl, 0u).interval, bicl_ival_right_open(0x2000, 0x5000)));
    CHECK(bicl_imap_at(&acl, 0u).value == 0x2);

    /* Large multi-segment overlap (>40 segments) to test heap buffer path in bicl_imap_apply */
    bicl_imap_clear(&m);
    for (int i = 0; i < 40; ++i) {
        CHECK(bicl_imap_add(&m, bicl_ival_right_open(i * 4, i * 4 + 2), 1) == BICL_OK);
    }
    CHECK(bicl_imap_add(&m, bicl_ival_right_open(0, 160), 10) == BICL_OK);
    CHECK(bicl_imap_cardinality(&m) == 160u);
    CHECK(bicl_imap_query_point(&m, 1, &v) && v == 11);
    CHECK(bicl_imap_query_point(&m, 3, &v) && v == 10);

    bicl_imap_destroy(&acl);
    bicl_imap_destroy(&m);
    CHECK(tctx.active_blocks == 0u);
    CHECK(tctx.active_bytes == 0u);
}

/* -------------------------------------------------------------------------
 * 4. Real-World Use Cases:
 *    A) Memory Range Allocator Free-List Coalescing
 *    B) Concurrent Meeting / Concurrency Timeline Peak Counting
 * ------------------------------------------------------------------------- */
static void test_real_world_use_cases(void) {
    track_ctx_t tctx = { 0u, 0u, 0u, false };
    bicl_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    /* A) 64 MiB Memory Range Allocator Free-List Coalescing */
    const int64_t arena_size = 64 * 1024 * 1024;
    bicl_interval_set_t freelist;
    bicl_iset_init(&freelist, &talloc);
    CHECK(bicl_iset_add(&freelist, bicl_ival_right_open(0, arena_size)) == BICL_OK);

    bicl_interval_t blocks[5] = {
        bicl_ival_right_open(0,           4 * 1024 * 1024),
        bicl_ival_right_open(4 * 1024 * 1024, 12 * 1024 * 1024),
        bicl_ival_right_open(16 * 1024 * 1024, 32 * 1024 * 1024),
        bicl_ival_right_open(32 * 1024 * 1024, 48 * 1024 * 1024),
        bicl_ival_right_open(48 * 1024 * 1024, 64 * 1024 * 1024)
    };
    for (size_t i = 0u; i < 5u; ++i) {
        CHECK(bicl_iset_contains_interval(&freelist, blocks[i]));
        CHECK(bicl_iset_subtract(&freelist, blocks[i]) == BICL_OK);
    }
    /* Only the hole [12 MiB, 16 MiB) remains free */
    CHECK(bicl_iset_iterative_size(&freelist) == 1u);
    CHECK(bicl_iset_cardinality(&freelist) == (uint64_t)(4 * 1024 * 1024));

    /* Free blocks out of order: 3, 0, 4, 2, 1 -> must coalesce back into [0, 64 MiB) */
    const size_t free_order[5] = { 3u, 0u, 4u, 2u, 1u };
    for (size_t i = 0u; i < 5u; ++i) {
        CHECK(bicl_iset_add(&freelist, blocks[free_order[i]]) == BICL_OK);
    }
    CHECK(bicl_iset_iterative_size(&freelist) == 1u);
    CHECK(bicl_ival_equal(bicl_iset_at(&freelist, 0u), bicl_ival_right_open(0, arena_size)));
    bicl_iset_destroy(&freelist);

    /* B) Concurrent Meeting / Timeline Peak Counting (minutes from 09:00) */
    bicl_interval_map_t timeline;
    bicl_imap_init(&timeline, &talloc);

    CHECK(bicl_imap_add(&timeline, bicl_ival_right_open(0,   60),  1) == BICL_OK); /* 09:00-10:00 */
    CHECK(bicl_imap_add(&timeline, bicl_ival_right_open(15,  90),  1) == BICL_OK); /* 09:15-10:30 */
    CHECK(bicl_imap_add(&timeline, bicl_ival_right_open(30,  45),  1) == BICL_OK); /* 09:30-09:45 */
    CHECK(bicl_imap_add(&timeline, bicl_ival_right_open(40,  120), 1) == BICL_OK); /* 09:40-11:00 */
    CHECK(bicl_imap_add(&timeline, bicl_ival_right_open(150, 180), 1) == BICL_OK); /* 11:30-12:00 */

    /* Peak concurrency occurs during [40, 45) where 4 meetings overlap! */
    int64_t         peak_count = 0;
    bicl_interval_t peak_window = bicl_ival_empty();
    bicl_map_iter_t mit = bicl_imap_iter_begin(&timeline);
    bicl_map_segment_t seg;
    while (bicl_imap_iter_next(&mit, &seg)) {
        if (seg.value > peak_count) {
            peak_count  = seg.value;
            peak_window = seg.interval;
        }
    }
    CHECK(peak_count == 4);
    CHECK(bicl_ival_equal(peak_window, bicl_ival_right_open(40, 45)));

    /* Query overlap range [20, 50) */
    bicl_map_slice_t mslice = bicl_imap_overlap_range(&timeline, bicl_ival_right_open(20, 50));
    CHECK(mslice.count == 4u);

    /* Cancel the [30, 45) meeting: peak drops to 3 across [40, 60) */
    CHECK(bicl_imap_subtract(&timeline, bicl_ival_right_open(30, 45), 1) == BICL_OK);
    int64_t val_42 = 0;
    CHECK(bicl_imap_query_point(&timeline, 42, &val_42) && val_42 == 3);

    bicl_imap_destroy(&timeline);
    CHECK(tctx.active_blocks == 0u);
    CHECK(tctx.active_bytes == 0u);
}

int main(void) {
    test_intervals();
    test_three_interval_set_semantics();
    test_interval_map();
    test_real_world_use_cases();

    if (g_fails != 0) {
        fprintf(stderr, "bicl tests FAILED: %d / %d checks failed\n", g_fails, g_checks);
        return 1;
    }
    printf("bicl tests PASSED: %d / %d checks succeeded\n", g_checks, g_checks);
    return 0;
}
