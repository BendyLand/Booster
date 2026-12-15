#ifdef USE_SINGLE_HEADER
#  define BCBUF_HEADER_ONLY
#  include "bcbuf.h"
#else
#  include "bcbuf.h"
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
 * Tracking Allocator (`booster_alloc_t` / `bcbuf_alloc_t`)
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
 * 1. Typed Overwriting Ring Buffer (`bcbuf_ring_t`) Core Operations
 * ------------------------------------------------------------------------- */
static void test_ring_overwriting_and_spans(void) {
    track_ctx_t   tctx   = { 0u, 0u };
    bcbuf_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    /* Zero-capacity buffer behaves like boost::circular_buffer(0) */
    bcbuf_ring_t zero_cb;
    CHECK(bcbuf_ring_init(&zero_cb, 0u, sizeof(int), &talloc) == BCBUF_OK);
    CHECK(bcbuf_ring_empty(&zero_cb));
    CHECK(bcbuf_ring_full(&zero_cb));
    CHECK(bcbuf_ring_reserve(&zero_cb) == 0u);
    int dummy = 99;
    CHECK(bcbuf_ring_push_back(&zero_cb, &dummy) == BCBUF_OK);
    CHECK(bcbuf_ring_push_front(&zero_cb, &dummy) == BCBUF_OK);
    CHECK(bcbuf_ring_size(&zero_cb) == 0u);
    CHECK(bcbuf_ring_pop_front(&zero_cb, &dummy) == BCBUF_ERR_EMPTY);
    bcbuf_ring_destroy(&zero_cb);

    /* Capacity-4 int ring */
    bcbuf_ring_t cb;
    CHECK(bcbuf_ring_init(&cb, 4u, sizeof(int), &talloc) == BCBUF_OK);
    CHECK(bcbuf_ring_empty(&cb));
    CHECK(!bcbuf_ring_full(&cb));
    CHECK(bcbuf_ring_capacity(&cb) == 4u);
    CHECK(bcbuf_ring_reserve(&cb) == 4u);

    for (int i = 1; i <= 4; ++i) {
        CHECK(bcbuf_ring_push_back(&cb, &i) == BCBUF_OK);
    }
    CHECK(bcbuf_ring_full(&cb));
    CHECK(bcbuf_ring_size(&cb) == 4u);
    CHECK(bcbuf_ring_reserve(&cb) == 0u);
    CHECK(*(int *)bcbuf_ring_front(&cb) == 1);
    CHECK(*(int *)bcbuf_ring_back(&cb) == 4);
    CHECK(bcbuf_ring_is_linearized(&cb));

    /* Overwrite front twice via push_back: [1,2,3,4] -> [3,4,5,6] */
    int v5 = 5, v6 = 6;
    CHECK(bcbuf_ring_push_back(&cb, &v5) == BCBUF_OK);
    CHECK(bcbuf_ring_push_back(&cb, &v6) == BCBUF_OK);
    CHECK(bcbuf_ring_full(&cb));
    CHECK(!bcbuf_ring_is_linearized(&cb));

    const int expected1[4] = { 3, 4, 5, 6 };
    for (size_t i = 0u; i < 4u; ++i) {
        CHECK(*(const int *)bcbuf_ring_at_const(&cb, i) == expected1[i]);
    }
    CHECK(bcbuf_ring_at(&cb, 4u) == NULL);

    /* Check array_one ([3, 4]) and array_two ([5, 6]) */
    bcbuf_span_t a1 = bcbuf_ring_array_one(&cb);
    bcbuf_span_t a2 = bcbuf_ring_array_two(&cb);
    CHECK(a1.count == 2u && a2.count == 2u);
    CHECK(((int *)a1.ptr)[0] == 3 && ((int *)a1.ptr)[1] == 4);
    CHECK(((int *)a2.ptr)[0] == 5 && ((int *)a2.ptr)[1] == 6);

    /* Overwrite back via push_front: [3,4,5,6] -> [20,3,4,5] */
    int v20 = 20;
    CHECK(bcbuf_ring_push_front(&cb, &v20) == BCBUF_OK);
    CHECK(*(int *)bcbuf_ring_front(&cb) == 20);
    CHECK(*(int *)bcbuf_ring_back(&cb) == 5);

    /* Pop front & back: [20,3,4,5] -> [3,4] */
    int out = 0;
    CHECK(bcbuf_ring_pop_front(&cb, &out) == BCBUF_OK && out == 20);
    CHECK(bcbuf_ring_pop_back(&cb, &out) == BCBUF_OK && out == 5);
    CHECK(bcbuf_ring_size(&cb) == 2u);
    CHECK(bcbuf_ring_reserve(&cb) == 2u);
    CHECK(*(int *)bcbuf_ring_front(&cb) == 3);
    CHECK(*(int *)bcbuf_ring_back(&cb) == 4);

    bcbuf_ring_destroy(&cb);
    CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);
}

/* -------------------------------------------------------------------------
 * 2. Large-Element Linearize, Rotate, `set_capacity`, & `rset_capacity`
 * ------------------------------------------------------------------------- */
typedef struct {
    uint64_t id;
    char     payload[88]; /* 96-byte struct (> 64-byte swap chunk!) */
} big_rec_t;

static big_rec_t make_rec(uint64_t id) {
    big_rec_t r;
    memset(&r, 0, sizeof(r));
    r.id = id;
    (void)snprintf(r.payload, sizeof(r.payload), "record_payload_%llu", (unsigned long long)id);
    return r;
}

static void test_ring_linearize_rotate_and_resize(void) {
    track_ctx_t   tctx   = { 0u, 0u };
    bcbuf_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    bcbuf_ring_t cb;
    CHECK(bcbuf_ring_init(&cb, 6u, sizeof(big_rec_t), &talloc) == BCBUF_OK);

    /* Push 9 items into capacity 6 -> wrapped [4, 5, 6, 7, 8, 9] */
    for (uint64_t i = 1u; i <= 9u; ++i) {
        big_rec_t r = make_rec(i);
        CHECK(bcbuf_ring_push_back(&cb, &r) == BCBUF_OK);
    }
    CHECK(!bcbuf_ring_is_linearized(&cb));

    /* Full O(1) rotate by index 2: [4,5,6,7,8,9] -> [6,7,8,9,4,5] */
    CHECK(bcbuf_ring_rotate(&cb, 2u) == BCBUF_OK);
    const uint64_t rot_full[6] = { 6, 7, 8, 9, 4, 5 };
    for (size_t i = 0u; i < 6u; ++i) {
        const big_rec_t *p = (const big_rec_t *)bcbuf_ring_at_const(&cb, i);
        CHECK(p != NULL && p->id == rot_full[i]);
    }

    /* In-place zero-allocation linearize! */
    size_t blocks_before = tctx.active_blocks;
    big_rec_t *lin = (big_rec_t *)bcbuf_ring_linearize(&cb);
    CHECK(tctx.active_blocks == blocks_before);
    CHECK(lin != NULL);
    CHECK(bcbuf_ring_is_linearized(&cb));
    CHECK(bcbuf_ring_array_one(&cb).count == 6u);
    CHECK(bcbuf_ring_array_two(&cb).count == 0u);
    for (size_t i = 0u; i < 6u; ++i) {
        big_rec_t want = make_rec(rot_full[i]);
        CHECK(lin[i].id == want.id);
        CHECK(strcmp(lin[i].payload, want.payload) == 0);
    }

    /* Pop one element so buffer is partial (size = 5 < cap = 6), wrap it, and rotate */
    CHECK(bcbuf_ring_pop_front(&cb, NULL) == BCBUF_OK); /* [7,8,9,4,5] */
    CHECK(bcbuf_ring_rotate(&cb, 3u) == BCBUF_OK);      /* [4,5,7,8,9] */
    const uint64_t rot_part[5] = { 4, 5, 7, 8, 9 };
    for (size_t i = 0u; i < 5u; ++i) {
        CHECK(((const big_rec_t *)bcbuf_ring_at_const(&cb, i))->id == rot_part[i]);
    }

    /* Grow capacity with set_capacity(8): preserves [4,5,7,8,9] */
    CHECK(bcbuf_ring_set_capacity(&cb, 8u) == BCBUF_OK);
    CHECK(bcbuf_ring_capacity(&cb) == 8u && bcbuf_ring_size(&cb) == 5u);
    for (size_t i = 0u; i < 5u; ++i) {
        CHECK(((const big_rec_t *)bcbuf_ring_at_const(&cb, i))->id == rot_part[i]);
    }

    /* Shrink with set_capacity(4): keeps FRONT 4 elements [4,5,7,8] */
    CHECK(bcbuf_ring_set_capacity(&cb, 4u) == BCBUF_OK);
    CHECK(bcbuf_ring_capacity(&cb) == 4u && bcbuf_ring_size(&cb) == 4u);
    CHECK(((const big_rec_t *)bcbuf_ring_front_const(&cb))->id == 4u);
    CHECK(((const big_rec_t *)bcbuf_ring_back_const(&cb))->id == 8u);

    /* Shrink with rset_capacity(2): keeps BACK 2 elements [7,8] */
    CHECK(bcbuf_ring_rset_capacity(&cb, 2u) == BCBUF_OK);
    CHECK(bcbuf_ring_capacity(&cb) == 2u && bcbuf_ring_size(&cb) == 2u);
    CHECK(((const big_rec_t *)bcbuf_ring_at_const(&cb, 0u))->id == 7u);
    CHECK(((const big_rec_t *)bcbuf_ring_at_const(&cb, 1u))->id == 8u);

    bcbuf_ring_destroy(&cb);
    CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);
}

/* -------------------------------------------------------------------------
 * 3. Virtual-Memory Mirrored Byte Ring (`bcbuf_vring_t`)
 * ------------------------------------------------------------------------- */
static void test_virtual_mirrored_ring(void) {
    size_t ps = bcbuf_vring_page_size();
    CHECK(ps >= 4096u && (ps & (ps - 1u)) == 0u);

    bcbuf_vring_t vr;
    /* Request 1000 bytes -> rounded up to 1 page (`ps`) */
    CHECK(bcbuf_vring_init(&vr, 1000u) == BCBUF_OK);
    CHECK(bcbuf_vring_capacity(&vr) == ps);
    CHECK(bcbuf_vring_empty(&vr));
    CHECK(!bcbuf_vring_full(&vr));
    CHECK(bcbuf_vring_readable_bytes(&vr) == 0u);
    CHECK(bcbuf_vring_writable_bytes(&vr) == ps);

    /* Advance head near the physical end of the page (`ps - 17`) */
    size_t   lead_len = ps - 17u;
    uint8_t *scratch  = (uint8_t *)malloc(ps);
    uint8_t *verify   = (uint8_t *)malloc(ps);
    CHECK(scratch != NULL && verify != NULL);
    if (!scratch || !verify) {
        free(scratch);
        free(verify);
        bcbuf_vring_destroy(&vr);
        return;
    }

    memset(scratch, 0xAA, lead_len);
    CHECK(bcbuf_vring_write(&vr, scratch, lead_len) == lead_len);
    CHECK(bcbuf_vring_consume_read(&vr, lead_len) == BCBUF_OK);
    CHECK(bcbuf_vring_empty(&vr));

    /*
     * Now write_ptr sits at `ps - 17` (only 17 bytes before physical end of page!),
     * yet we can write a FULL `ps` bytes contiguously in ONE zero-copy memcpy
     * directly into `bcbuf_vring_write_ptr(&vr)` across the mirror boundary!
     */
    for (size_t i = 0u; i < ps; ++i) {
        scratch[i] = (uint8_t)((i * 37u + 11u) & 0xFFu);
    }

    uint8_t *wptr = bcbuf_vring_write_ptr(&vr);
    CHECK(wptr != NULL);
    memcpy(wptr, scratch, ps);
    CHECK(bcbuf_vring_commit_write(&vr, ps) == BCBUF_OK);
    CHECK(bcbuf_vring_full(&vr));
    CHECK(bcbuf_vring_writable_bytes(&vr) == 0u);
    CHECK(bcbuf_vring_commit_write(&vr, 1u) == BCBUF_ERR_OVERFLOW);

    /* Hardware page-table mirror check: `vr.base[0]` must equal `vr.base[ps]`! */
    CHECK(memcmp(vr.base, vr.base + ps, ps) == 0);

    /*
     * Zero-copy contiguous read across the wrap-around boundary:
     * `rptr` starts at `ps - 17` and spans `[ps - 17 .. 2*ps - 17)` contiguously!
     */
    const uint8_t *rptr = bcbuf_vring_read_ptr(&vr);
    CHECK(rptr != NULL);
    CHECK(memcmp(rptr, scratch, ps) == 0);

    /* Peek half, then read all in chunks across multiple wrap cycles */
    memset(verify, 0, ps);
    CHECK(bcbuf_vring_peek(&vr, verify, 64u) == 64u);
    CHECK(memcmp(verify, scratch, 64u) == 0);
    CHECK(bcbuf_vring_readable_bytes(&vr) == ps);

    memset(verify, 0, ps);
    CHECK(bcbuf_vring_read(&vr, verify, ps) == ps);
    CHECK(memcmp(verify, scratch, ps) == 0);
    CHECK(bcbuf_vring_empty(&vr));
    CHECK(bcbuf_vring_consume_read(&vr, 1u) == BCBUF_ERR_OVERFLOW);

    /* Streaming stress test: 20 wrap-around cycles of prime-sized 701-byte frames */
    uint8_t frame_in[701];
    uint8_t frame_out[701];
    for (unsigned int cycle = 0u; cycle < 120u; ++cycle) {
        for (size_t i = 0u; i < sizeof(frame_in); ++i) {
            frame_in[i] = (uint8_t)((cycle + i * 13u) & 0xFFu);
        }
        CHECK(bcbuf_vring_write(&vr, frame_in, sizeof(frame_in)) == sizeof(frame_in));
        CHECK(bcbuf_vring_read(&vr, frame_out, sizeof(frame_out)) == sizeof(frame_out));
        CHECK(memcmp(frame_in, frame_out, sizeof(frame_in)) == 0);
    }

    free(scratch);
    free(verify);
    bcbuf_vring_destroy(&vr);
}

int main(void) {
    CHECK(strcmp(bcbuf_err_str(BCBUF_OK), "ok") == 0);
    test_ring_overwriting_and_spans();
    test_ring_linearize_rotate_and_resize();
    test_virtual_mirrored_ring();

    if (g_fails != 0) {
        fprintf(stderr, "FAILED: %d / %d checks failed\n", g_fails, g_checks);
        return 1;
    }
    printf("PASS: all %d assertions succeeded\n", g_checks);
    return 0;
}
