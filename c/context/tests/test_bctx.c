#ifdef USE_SINGLE_HEADER
#  define BCTX_HEADER_ONLY
#  include "bctx.h"
#else
#  include "bctx.h"
#endif

#include <errno.h>
#include <stdalign.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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
 * Tracking Allocator (`booster_alloc_t` / `bctx_alloc_t`)
 * ------------------------------------------------------------------------- */
typedef struct {
    size_t active_blocks;
    size_t active_bytes;
    size_t total_allocs;
} track_ctx_t;

static void *track_alloc_fn(size_t bytes, size_t align, void *ctx) {
    track_ctx_t *t = (track_ctx_t *)ctx;
    if (bytes == 0u) bytes = 1u;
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
    if (bytes == 0u) bytes = 1u;
    t->active_blocks--;
    t->active_bytes -= bytes;
    free(((void **)ptr)[-1]);
}

/* -------------------------------------------------------------------------
 * 1. Low-Level `bctx_make`, `bctx_jump`, & `bctx_ontop`
 * ------------------------------------------------------------------------- */
typedef struct {
    int       step;
    uintptr_t observed_stack_addr;
    bool      aligned_16_ok;
    double    fp_acc;
} raw_state_t;

static inline uintptr_t test_read_hw_rsp(void) {
    uintptr_t sp = 0u;
    __asm__ __volatile__ ("movq %%rsp, %0" : "=r"(sp));
    return sp;
}

static void raw_worker_fn(bctx_transfer_t t) {
    alignas(16) uint8_t aligned_local[32];
    memset(aligned_local, 0xAB, sizeof(aligned_local));

    raw_state_t *st = (raw_state_t *)t.data;
    st->aligned_16_ok = (((uintptr_t)&aligned_local[0] & 15u) == 0u) && (aligned_local[0] == 0xABu);
    st->observed_stack_addr = test_read_hw_rsp();
    st->step = 1;
    st->fp_acc = 3.5 * 2.0;

    t = bctx_jump(t.prev_ctx, st);

    st = (raw_state_t *)t.data;
    st->step += 10;
    st->fp_acc += 1.25;

    t = bctx_jump(t.prev_ctx, st);

    st = (raw_state_t *)t.data;
    st->step += 100;
    bctx_jump(t.prev_ctx, st);
}

typedef struct {
    bctx_stack_t *target_stack;
    bool          ran_on_target_stack;
    bool          aligned_16_ok;
    raw_state_t  *state;
} ontop_arg_t;

static bctx_transfer_t raw_ontop_hook(bctx_transfer_t t) {
    alignas(16) uint8_t local_probe[16];
    local_probe[0] = 0x5Au;

    ontop_arg_t *oa = (ontop_arg_t *)t.data;
    uintptr_t sp_addr = test_read_hw_rsp();
    uintptr_t lo = (uintptr_t)oa->target_stack->base;
    uintptr_t hi = lo + oa->target_stack->size;

    oa->ran_on_target_stack = (sp_addr >= lo && sp_addr < hi && local_probe[0] == 0x5Au);
    oa->aligned_16_ok = (((uintptr_t)&local_probe[0] & 15u) == 0u);
    oa->state->step += 500;

    bctx_transfer_t out;
    out.prev_ctx = t.prev_ctx;
    out.data     = oa->state;
    return out;
}

static void test_low_level_fcontext(void) {
    uint8_t tiny[64];
    CHECK(bctx_make(NULL, 65536u, raw_worker_fn) == NULL);
    CHECK(bctx_make(tiny, sizeof(tiny), raw_worker_fn) == NULL);
    CHECK(bctx_make(tiny, 65536u, NULL) == NULL);
    CHECK(strcmp(bctx_err_str(BCTX_OK), "ok") == 0);
    CHECK(strcmp(bctx_err_str(BCTX_ERR_OOM), "out of memory") == 0);

    bctx_stack_t st_mem;
    CHECK(bctx_stack_alloc(&st_mem, 0u, BCTX_STACK_FIXEDSIZE, NULL) == BCTX_OK);
    CHECK(st_mem.base != NULL);
    CHECK(st_mem.size >= bctx_default_stack_size());

    raw_state_t state;
    memset(&state, 0, sizeof(state));

    bctx_t ctx = bctx_make(st_mem.base, st_mem.size, raw_worker_fn);
    CHECK(ctx != NULL);

    bctx_transfer_t tr = bctx_jump(ctx, &state);
    ctx = tr.prev_ctx;
    CHECK(tr.data == &state);
    CHECK(state.step == 1);
    CHECK(state.aligned_16_ok);
    CHECK(state.fp_acc == 7.0);
    CHECK(state.observed_stack_addr >= (uintptr_t)st_mem.base);
    CHECK(state.observed_stack_addr < (uintptr_t)st_mem.base + st_mem.size);

    /* Execute `bctx_ontop` on top of suspended `ctx`'s stack */
    ontop_arg_t oa;
    memset(&oa, 0, sizeof(oa));
    oa.target_stack = &st_mem;
    oa.state        = &state;

    tr = bctx_ontop(ctx, &oa, raw_ontop_hook);
    ctx = tr.prev_ctx;
    CHECK(oa.ran_on_target_stack);
    CHECK(oa.aligned_16_ok);
    CHECK(state.step == 1 + 500 + 10);
    CHECK(state.fp_acc == 8.25);

    tr = bctx_jump(ctx, &state);
    CHECK(state.step == 611);

    /* Also test `bctx_ontop` on a freshly `bctx_make`'d context before its first instruction */
    memset(&state, 0, sizeof(state));
    memset(&oa, 0, sizeof(oa));
    oa.target_stack = &st_mem;
    oa.state        = &state;
    ctx = bctx_make(st_mem.base, st_mem.size, raw_worker_fn);
    CHECK(ctx != NULL);
    tr = bctx_ontop(ctx, &oa, raw_ontop_hook);
    ctx = tr.prev_ctx;
    CHECK(oa.ran_on_target_stack);
    CHECK(oa.aligned_16_ok);
    /* `raw_ontop_hook` ran first (+500), then `raw_worker_fn` initialized `step = 1` */
    CHECK(state.step == 1);

    bctx_stack_free(&st_mem);
    CHECK(st_mem.base == NULL);
}

/* -------------------------------------------------------------------------
 * 2. Stack Allocators (`BCTX_STACK_FIXEDSIZE` & `BCTX_STACK_PROTECTED`)
 * ------------------------------------------------------------------------- */
static void test_stack_allocators(void) {
    track_ctx_t tctx = {0, 0, 0};
    bctx_alloc_t talloc = {track_alloc_fn, track_free_fn, &tctx};

    bctx_stack_t s_small;
    CHECK(bctx_stack_alloc(&s_small, 128u, BCTX_STACK_FIXEDSIZE, &talloc) == BCTX_ERR_STACK_TOO_SMALL);
    CHECK(bctx_stack_alloc(NULL, 0u, BCTX_STACK_FIXEDSIZE, &talloc) == BCTX_ERR_INVALID_ARG);

    bctx_stack_t s_fixed;
    CHECK(bctx_stack_alloc(&s_fixed, 32768u, BCTX_STACK_FIXEDSIZE, &talloc) == BCTX_OK);
    CHECK(s_fixed.size >= 32768u);
    CHECK(((uintptr_t)s_fixed.base & 15u) == 0u);
    CHECK(tctx.active_blocks == 1u);
    bctx_stack_free(&s_fixed);
    CHECK(tctx.active_blocks == 0u);
    CHECK(tctx.active_bytes == 0u);

    /* Protected guard-page stack (`mmap` + bottom `PROT_NONE` page) */
    bctx_stack_t s_prot;
    size_t pg = bctx_page_size();
    CHECK(pg >= 4096u);
    CHECK(bctx_stack_alloc(&s_prot, 32768u, BCTX_STACK_PROTECTED, NULL) == BCTX_OK);
    CHECK(s_prot.raw_size == s_prot.size + pg);
    CHECK((uint8_t *)s_prot.base == (uint8_t *)s_prot.raw_mapping + pg);

    /* Usable region is readable & writable */
    memset(s_prot.base, 0x3Cu, s_prot.size);
    CHECK(((uint8_t *)s_prot.base)[0] == 0x3Cu);
    CHECK(((uint8_t *)s_prot.base)[s_prot.size - 1u] == 0x3Cu);

#if defined(__SANITIZE_ADDRESS__)
#  define TEST_BCTX_HAS_ASAN 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define TEST_BCTX_HAS_ASAN 1
#  endif
#endif
#ifndef TEST_BCTX_HAS_ASAN
    /* Kernel `copy_from_user` probe: guard page must reject read with `EFAULT`! */
    int pfd[2];
    if (pipe(pfd) == 0) {
        errno = 0;
        ssize_t gw = write(pfd[1], s_prot.raw_mapping, 1u);
        CHECK(gw == -1 && errno == EFAULT);
        ssize_t uw = write(pfd[1], s_prot.base, 1u);
        CHECK(uw == 1);
        close(pfd[0]);
        close(pfd[1]);
    }
#endif

    bctx_stack_free(&s_prot);
    CHECK(s_prot.base == NULL);
    CHECK(s_prot.raw_mapping == NULL);
}

/* -------------------------------------------------------------------------
 * 3. High-Level `bctx_fiber_t` (`boost::context::fiber` Symmetric Ring & Ontop)
 * ------------------------------------------------------------------------- */
typedef struct {
    bctx_fiber_t f[3];
    int          log[16];
    int          log_len;
} ring_ctx_t;

static void *ring_fiber_a(bctx_fiber_t *self, void *first_data) {
    ring_ctx_t *rc = (ring_ctx_t *)first_data;
    rc->log[rc->log_len++] = 10;
    rc = (ring_ctx_t *)bctx_fiber_transfer(self, &rc->f[1], rc);
    rc->log[rc->log_len++] = 11;
    rc = (ring_ctx_t *)bctx_fiber_suspend(self, rc);
    rc->log[rc->log_len++] = 12;
    rc = (ring_ctx_t *)bctx_fiber_transfer(self, &rc->f[1], rc);
    rc->log[rc->log_len++] = 13;
    return rc;
}

static void *ring_fiber_b(bctx_fiber_t *self, void *first_data) {
    ring_ctx_t *rc = (ring_ctx_t *)first_data;
    rc->log[rc->log_len++] = 20;
    rc = (ring_ctx_t *)bctx_fiber_transfer(self, &rc->f[2], rc);
    rc->log[rc->log_len++] = 21;
    rc = (ring_ctx_t *)bctx_fiber_transfer(self, &rc->f[2], rc);
    return rc;
}

static void *ring_fiber_c(bctx_fiber_t *self, void *first_data) {
    ring_ctx_t *rc = (ring_ctx_t *)first_data;
    rc->log[rc->log_len++] = 30;
    rc = (ring_ctx_t *)bctx_fiber_transfer(self, &rc->f[0], rc);
    rc->log[rc->log_len++] = 31;
    rc = (ring_ctx_t *)bctx_fiber_transfer(self, &rc->f[0], rc);
    return rc;
}

static void *fiber_ontop_modifier(bctx_fiber_t *target, void *data) {
    uintptr_t sp = test_read_hw_rsp();
    uintptr_t lo = (uintptr_t)target->stack.base;
    uintptr_t hi = lo + target->stack.size;
    ring_ctx_t *rc = (ring_ctx_t *)data;
    if (sp >= lo && sp < hi) {
        rc->log[rc->log_len++] = 99;
    }
    return rc;
}

static void *abandoned_fiber_fn(bctx_fiber_t *self, void *data) {
    char local_arr[128];
    snprintf(local_arr, sizeof(local_arr), "hold-%p", data);
    if (local_arr[0] == 'h') {
        bctx_fiber_suspend(self, data);
    }
    return data;
}

static void test_high_level_fiber_continuations(void) {
    ring_ctx_t rc;
    memset(&rc, 0, sizeof(rc));

    CHECK(bctx_fiber_init(&rc.f[0], ring_fiber_a, 0u, BCTX_STACK_PROTECTED, NULL) == BCTX_OK);
    CHECK(bctx_fiber_init(&rc.f[1], ring_fiber_b, 0u, BCTX_STACK_FIXEDSIZE, NULL) == BCTX_OK);
    CHECK(bctx_fiber_init(&rc.f[2], ring_fiber_c, 0u, BCTX_STACK_PROTECTED, NULL) == BCTX_OK);

    void *out = NULL;
    /* Hop chain 1: main -> A(10) -> B(20) -> C(30) -> A(11) -> suspend to main! */
    CHECK(bctx_fiber_resume(&rc.f[0], &rc, &out) == BCTX_OK);
    CHECK(out == &rc);
    CHECK(!bctx_fiber_is_done(&rc.f[0]));
    CHECK(rc.log_len == 4);
    CHECK(rc.log[0] == 10 && rc.log[1] == 20 && rc.log[2] == 30 && rc.log[3] == 11);

    /* Hop chain 2 via `resume_with`: ontop(99) on A's stack -> A(12) -> B(21) -> C(31) -> A(13, returns!) */
    out = NULL;
    CHECK(bctx_fiber_resume_with(&rc.f[0], &rc, fiber_ontop_modifier, &out) == BCTX_OK);
    CHECK(out == &rc);
    CHECK(bctx_fiber_is_done(&rc.f[0]));
    CHECK(bctx_fiber_resume(&rc.f[0], &rc, &out) == BCTX_ERR_ALREADY_DONE);
    CHECK(rc.log_len == 9);
    CHECK(rc.log[4] == 99 && rc.log[5] == 12 && rc.log[6] == 21 && rc.log[7] == 31 && rc.log[8] == 13);

    for (int i = 0; i < 3; ++i) {
        bctx_fiber_destroy(&rc.f[i]);
    }

    /* Early destruction of suspended (abandoned) continuation */
    bctx_fiber_t ab;
    CHECK(bctx_fiber_init(&ab, abandoned_fiber_fn, 0u, BCTX_STACK_FIXEDSIZE, NULL) == BCTX_OK);
    CHECK(bctx_fiber_resume(&ab, &rc, &out) == BCTX_OK);
    CHECK(!bctx_fiber_is_done(&ab));
    bctx_fiber_destroy(&ab);
}

/* -------------------------------------------------------------------------
 * 4. Structured Coroutines / Generators (`bctx_coro_t`)
 * ------------------------------------------------------------------------- */
static void *fib_generator(bctx_coro_t *coro, void *arg) {
    int count = *(int *)arg;
    static uint64_t cur_slot;
    static uint64_t sum_slot;
    uint64_t a = 0u;
    uint64_t b = 1u;
    uint64_t sum = 0u;
    for (int i = 0; i < count; ++i) {
        cur_slot = a;
        sum += a;
        bctx_coro_yield(coro, &cur_slot);
        uint64_t next = a + b;
        a = b;
        b = next;
    }
    sum_slot = sum;
    return &sum_slot;
}

static void *inner_doubler(bctx_coro_t *coro, void *arg) {
    intptr_t v = (intptr_t)arg;
    v = (intptr_t)bctx_coro_yield(coro, (void *)(v * 2));
    return (void *)(v * 3);
}

static void *outer_nested_coro(bctx_coro_t *coro, void *arg) {
    bctx_coro_t *inner = bctx_coro_create(inner_doubler, 0u, BCTX_STACK_PROTECTED, NULL);
    intptr_t x = (intptr_t)arg;
    intptr_t r1 = (intptr_t)bctx_coro_resume(inner, (void *)x);
    intptr_t y  = (intptr_t)bctx_coro_yield(coro, (void *)r1);
    intptr_t r2 = (intptr_t)bctx_coro_resume(inner, (void *)y);
    bool inner_done = bctx_coro_is_done(inner);
    bctx_coro_destroy(inner);
    return (void *)(inner_done ? (r1 + r2) : -1);
}

static void *round_robin_worker(bctx_coro_t *coro, void *arg) {
    intptr_t id = (intptr_t)arg;
    int local_state[8];
    for (int i = 0; i < 8; ++i) local_state[i] = (int)id + i;
    intptr_t acc = 0;
    for (int step = 0; step < 4; ++step) {
        acc += local_state[step] + local_state[7 - step];
        intptr_t delta = (intptr_t)bctx_coro_yield(coro, (void *)acc);
        acc += delta;
    }
    return (void *)acc;
}

static void test_coroutines_and_generators(void) {
    track_ctx_t tctx = {0, 0, 0};
    bctx_alloc_t talloc = {track_alloc_fn, track_free_fn, &tctx};

    /* Fibonacci generator */
    bctx_coro_t *fib = bctx_coro_create(fib_generator, 32768u, BCTX_STACK_FIXEDSIZE, &talloc);
    CHECK(fib != NULL);
    int n = 10;
    const uint64_t expected_fib[10] = {0, 1, 1, 2, 3, 5, 8, 13, 21, 34};
    for (int i = 0; i < n; ++i) {
        uint64_t *val = (uint64_t *)bctx_coro_resume(fib, &n);
        CHECK(!bctx_coro_is_done(fib));
        CHECK(val != NULL && *val == expected_fib[i]);
    }
    uint64_t *total = (uint64_t *)bctx_coro_resume(fib, NULL);
    CHECK(bctx_coro_is_done(fib));
    CHECK(total != NULL && *total == 88u);
    CHECK(bctx_coro_resume(fib, NULL) == NULL);
    CHECK(bctx_coro_last_error(fib) == BCTX_ERR_ALREADY_DONE);
    bctx_coro_destroy(fib);
    CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);

    /* Nested coroutines (coroutine created and resumed from inside another coroutine's stack) */
    bctx_coro_t *outer = bctx_coro_create_default(outer_nested_coro);
    CHECK(outer != NULL);
    intptr_t first = (intptr_t)bctx_coro_resume(outer, (void *)(intptr_t)7);
    CHECK(first == 14);
    CHECK(!bctx_coro_is_done(outer));
    intptr_t second = (intptr_t)bctx_coro_resume(outer, (void *)(intptr_t)10);
    CHECK(second == 14 + 30);
    CHECK(bctx_coro_is_done(outer));
    bctx_coro_destroy(outer);

    /* 500 concurrent interleaved coroutines + early-abandoned subset */
    enum { NUM_COROS = 500 };
    bctx_coro_t *pool[NUM_COROS];
    for (int i = 0; i < NUM_COROS; ++i) {
        pool[i] = bctx_coro_create(round_robin_worker, 32768u, BCTX_STACK_FIXEDSIZE, &talloc);
        CHECK(pool[i] != NULL);
    }
    for (int r = 0; r < 5; ++r) {
        for (int i = 0; i < NUM_COROS; ++i) {
            /* Leave last 10 coroutines half-suspended after round 2 to verify abandoned cleanup */
            if (i >= NUM_COROS - 10 && r >= 2) continue;
            void *res = bctx_coro_resume(pool[i], (void *)(intptr_t)(r == 0 ? i : 5));
            if (r == 4) {
                intptr_t expected = 4 * (2 * (intptr_t)i + 7) + 4 * 5;
                CHECK(bctx_coro_is_done(pool[i]));
                CHECK((intptr_t)res == expected);
            }
        }
    }
    for (int i = 0; i < NUM_COROS; ++i) {
        bctx_coro_destroy(pool[i]);
    }
    CHECK(tctx.active_blocks == 0u);
    CHECK(tctx.active_bytes == 0u);
}

int main(void) {
    test_low_level_fcontext();
    test_stack_allocators();
    test_high_level_fiber_continuations();
    test_coroutines_and_generators();

    if (g_fails == 0) {
        printf("[PASS] bctx test suite: all %d assertions passed.\n", g_checks);
        return 0;
    }
    fprintf(stderr, "[FAIL] bctx test suite: %d/%d assertions failed.\n", g_fails, g_checks);
    return 1;
}
