#ifndef _XOPEN_SOURCE
#  define _XOPEN_SOURCE 700
#endif

#ifdef USE_SINGLE_HEADER
#  define BLF_HEADER_ONLY
#  include "blf.h"
#else
#  include "blf.h"
#endif

#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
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
 * 1. Wait-Free `spsc_queue` (`blf_spsc_t`) Static & 2-Thread 150k Stream
 * ------------------------------------------------------------------------- */
enum { SPSC_TOTAL = 150000 };

typedef struct {
    blf_spsc_t *q;
    bool        order_ok;
} spsc_arg_t;

static void *spsc_producer_main(void *arg) {
    spsc_arg_t *a = (spsc_arg_t *)arg;
    for (uint64_t v = 1; v <= SPSC_TOTAL; ++v) {
        while (!blf_spsc_push(a->q, &v)) {
            sched_yield();
        }
    }
    return NULL;
}

static void *spsc_consumer_main(void *arg) {
    spsc_arg_t *a = (spsc_arg_t *)arg;
    a->order_ok = true;
    uint64_t expected = 1;
    while (expected <= SPSC_TOTAL) {
        uint64_t batch[16];
        size_t got = blf_spsc_pop_many(a->q, batch, 16u);
        if (got == 0) {
            sched_yield();
            continue;
        }
        for (size_t i = 0; i < got; ++i) {
            if (batch[i] != expected) {
                a->order_ok = false;
            }
            expected++;
        }
    }
    return NULL;
}

static void sum_consume_cb(const void *elem, void *ctx) {
    *(int *)ctx += *(const int *)elem;
}

static void test_waitfree_spsc(void) {
    /* A. Zero-malloc static buffer batch wrap-around test */
    int static_ring[8];
    blf_spsc_t sq;
    CHECK(blf_spsc_init_static(&sq, sizeof(int), static_ring, 8u));
    CHECK(blf_spsc_capacity(&sq) == 8u && blf_spsc_empty(&sq));

    int in1[6] = { 1, 2, 3, 4, 5, 6 };
    CHECK(blf_spsc_push_many(&sq, in1, 6u) == 6u);
    int out1[4] = { 0 };
    CHECK(blf_spsc_pop_many(&sq, out1, 4u) == 4u);
    CHECK(out1[0] == 1 && out1[3] == 4);

    /* Wrap across physical end of 8-slot array */
    int in2[6] = { 7, 8, 9, 10, 11, 12 };
    CHECK(blf_spsc_push_many(&sq, in2, 6u) == 6u);
    CHECK(blf_spsc_write_available(&sq) == 0u);
    int full_extra = 99;
    CHECK(!blf_spsc_push(&sq, &full_extra));

    const int *fp = (const int *)blf_spsc_front(&sq);
    CHECK(fp != NULL && *fp == 5);

    int sum = 0;
    CHECK(blf_spsc_consume_all(&sq, sum_consume_cb, &sum) == 8u);
    /* 5 + 6 + 7 + 8 + 9 + 10 + 11 + 12 = 68 */
    CHECK(sum == 68 && blf_spsc_empty(&sq));
    blf_spsc_destroy(&sq);

    /* B. Concurrent 2-thread 150,000-element wait-free stream */
    blf_spsc_t mq;
    CHECK(blf_spsc_init(&mq, sizeof(uint64_t), 256u, NULL));
    spsc_arg_t arg = { &mq, false };
    pthread_t tp, tc;
    CHECK(pthread_create(&tp, NULL, spsc_producer_main, &arg) == 0);
    CHECK(pthread_create(&tc, NULL, spsc_consumer_main, &arg) == 0);
    CHECK(pthread_join(tp, NULL) == 0);
    CHECK(pthread_join(tc, NULL) == 0);
    CHECK(arg.order_ok && blf_spsc_empty(&mq));
    blf_spsc_destroy(&mq);
}

/* -------------------------------------------------------------------------
 * 2. Lock-Free Bounded MPMC Queue (`blf_mpmc_t`) 4P x 4C Exact Accounting
 * ------------------------------------------------------------------------- */
enum { MPMC_PRODS = 4, MPMC_PER_PROD = 20000, MPMC_TOTAL = MPMC_PRODS * MPMC_PER_PROD };

typedef struct {
    blf_mpmc_t  *q;
    int          id;
    atomic_int  *rx_total;
    atomic_uint *seen_counts;
} mpmc_worker_t;

static void *mpmc_prod_main(void *arg) {
    mpmc_worker_t *w = (mpmc_worker_t *)arg;
    int start = w->id * MPMC_PER_PROD;
    for (int i = 0; i < MPMC_PER_PROD; ++i) {
        int val = start + i;
        while (!blf_mpmc_push(w->q, &val)) {
            sched_yield();
        }
    }
    return NULL;
}

static void *mpmc_cons_main(void *arg) {
    mpmc_worker_t *w = (mpmc_worker_t *)arg;
    for (;;) {
        if (atomic_load_explicit(w->rx_total, memory_order_acquire) >= MPMC_TOTAL) {
            break;
        }
        int val = -1;
        if (blf_mpmc_pop(w->q, &val)) {
            if (val >= 0 && val < MPMC_TOTAL) {
                atomic_fetch_add_explicit(&w->seen_counts[val], 1u, memory_order_relaxed);
            }
            atomic_fetch_add_explicit(w->rx_total, 1, memory_order_release);
        } else {
            sched_yield();
        }
    }
    return NULL;
}

static void test_lockfree_mpmc_queue(void) {
    blf_mpmc_t q;
    CHECK(blf_mpmc_init(&q, sizeof(int), 256u, NULL));
    CHECK(blf_mpmc_capacity(&q) == 256u && blf_mpmc_empty(&q));

    atomic_uint *seen = (atomic_uint *)calloc(MPMC_TOTAL, sizeof(atomic_uint));
    CHECK(seen != NULL);
    atomic_int rx_total = 0;

    pthread_t ptids[MPMC_PRODS], ctids[MPMC_PRODS];
    mpmc_worker_t pargs[MPMC_PRODS], cargs[MPMC_PRODS];

    for (int i = 0; i < MPMC_PRODS; ++i) {
        pargs[i].q           = &q;
        pargs[i].id          = i;
        pargs[i].rx_total    = &rx_total;
        pargs[i].seen_counts = seen;
        cargs[i]             = pargs[i];
        CHECK(pthread_create(&ptids[i], NULL, mpmc_prod_main, &pargs[i]) == 0);
        CHECK(pthread_create(&ctids[i], NULL, mpmc_cons_main, &cargs[i]) == 0);
    }
    for (int i = 0; i < MPMC_PRODS; ++i) {
        CHECK(pthread_join(ptids[i], NULL) == 0);
        CHECK(pthread_join(ctids[i], NULL) == 0);
    }

    CHECK(atomic_load(&rx_total) == MPMC_TOTAL && blf_mpmc_empty(&q));
    int exact_once = 0;
    for (int i = 0; i < MPMC_TOTAL; ++i) {
        if (atomic_load(&seen[i]) == 1u) exact_once++;
    }
    CHECK(exact_once == MPMC_TOTAL);

    free(seen);
    blf_mpmc_destroy(&q);
}

/* -------------------------------------------------------------------------
 * 3. Lock-Free ABA-Safe MPMC Stack (`blf_stack_t`) High-Contention ABA Torture
 * ------------------------------------------------------------------------- */
enum { STACK_PRODS = 4, STACK_PER_PROD = 10000, STACK_TOTAL = STACK_PRODS * STACK_PER_PROD };

typedef struct {
    blf_stack_t *st;
    int          id;
    atomic_int  *rx_total;
    atomic_uint *seen_counts;
} stack_worker_t;

static void *stack_prod_main(void *arg) {
    stack_worker_t *w = (stack_worker_t *)arg;
    int start = w->id * STACK_PER_PROD;
    for (int i = 0; i < STACK_PER_PROD; ++i) {
        int val = start + i;
        while (!blf_stack_push(w->st, &val)) {
            sched_yield();
        }
    }
    return NULL;
}

static void *stack_cons_main(void *arg) {
    stack_worker_t *w = (stack_worker_t *)arg;
    for (;;) {
        if (atomic_load_explicit(w->rx_total, memory_order_acquire) >= STACK_TOTAL) {
            break;
        }
        int val = -1;
        if (blf_stack_pop(w->st, &val)) {
            if (val >= 0 && val < STACK_TOTAL) {
                atomic_fetch_add_explicit(&w->seen_counts[val], 1u, memory_order_relaxed);
            }
            atomic_fetch_add_explicit(w->rx_total, 1, memory_order_release);
        } else {
            sched_yield();
        }
    }
    return NULL;
}

static void test_lockfree_aba_stack(void) {
    /* Deliberately tiny 64-node pool so all 8 threads recycle the same 64 nodes 625+ times! */
    blf_stack_t st;
    CHECK(blf_stack_init(&st, sizeof(int), 64u, NULL));
    CHECK(blf_stack_capacity(&st) == 64u && blf_stack_empty(&st));

    /* Single-threaded LIFO sanity check first */
    for (int i = 1; i <= 5; ++i) CHECK(blf_stack_push(&st, &i));
    for (int i = 5; i >= 1; --i) {
        int v = 0;
        CHECK(blf_stack_pop(&st, &v) && v == i);
    }
    CHECK(blf_stack_empty(&st));

    /* Multi-threaded 4P x 4C ABA torture test */
    atomic_uint *seen = (atomic_uint *)calloc(STACK_TOTAL, sizeof(atomic_uint));
    CHECK(seen != NULL);
    atomic_int rx_total = 0;

    pthread_t ptids[STACK_PRODS], ctids[STACK_PRODS];
    stack_worker_t pargs[STACK_PRODS], cargs[STACK_PRODS];

    for (int i = 0; i < STACK_PRODS; ++i) {
        pargs[i].st          = &st;
        pargs[i].id          = i;
        pargs[i].rx_total    = &rx_total;
        pargs[i].seen_counts = seen;
        cargs[i]             = pargs[i];
        CHECK(pthread_create(&ptids[i], NULL, stack_prod_main, &pargs[i]) == 0);
        CHECK(pthread_create(&ctids[i], NULL, stack_cons_main, &cargs[i]) == 0);
    }
    for (int i = 0; i < STACK_PRODS; ++i) {
        CHECK(pthread_join(ptids[i], NULL) == 0);
        CHECK(pthread_join(ctids[i], NULL) == 0);
    }

    CHECK(atomic_load(&rx_total) == STACK_TOTAL && blf_stack_empty(&st));
    int exact_once = 0;
    for (int i = 0; i < STACK_TOTAL; ++i) {
        if (atomic_load(&seen[i]) == 1u) exact_once++;
    }
    CHECK(exact_once == STACK_TOTAL);

    free(seen);
    blf_stack_destroy(&st);
}

/* -------------------------------------------------------------------------
 * 4. Overwriting `blf_p2ring_t` & `Boost.Circular_Buffer` (`blf_cbuf_t`)
 * ------------------------------------------------------------------------- */
static void test_overwriting_rings_and_circular_buffer(void) {
    /* A. Zero-malloc power-of-two overwriting ring (`blf_p2ring_t`) */
    int p2_storage[4];
    blf_p2ring_t p2;
    CHECK(blf_p2ring_init_static(&p2, sizeof(int), p2_storage, 4u));

    for (int i = 1; i <= 6; ++i) {
        bool overwrote = false;
        blf_p2ring_push_back(&p2, &i, &overwrote);
        CHECK(overwrote == (i > 4));
    }
    /* Ring of cap 4 pushed 1..6 now holds [3, 4, 5, 6] */
    CHECK(blf_p2ring_full(&p2) && blf_p2ring_size(&p2) == 4u);
    CHECK(*(const int *)blf_p2ring_front(&p2) == 3);
    CHECK(*(const int *)blf_p2ring_back(&p2) == 6);
    for (int i = 0; i < 4; ++i) {
        CHECK(*(const int *)blf_p2ring_at(&p2, (size_t)i) == 3 + i);
    }

    /* `push_front` on full ring overwrites newest back (`6`), yielding [99, 3, 4, 5] */
    int v99 = 99;
    bool ow = false;
    blf_p2ring_push_front(&p2, &v99, &ow);
    CHECK(ow && *(const int *)blf_p2ring_front(&p2) == 99 && *(const int *)blf_p2ring_back(&p2) == 5);
    blf_p2ring_destroy(&p2);

    /* B. General-capacity `Boost.Circular_Buffer` (`blf_cbuf_t`) */
    blf_cbuf_t cb;
    CHECK(blf_cbuf_init(&cb, sizeof(int), 5u, NULL)); /* Non-power-of-two capacity 5! */
    for (int i = 10; i <= 70; i += 10) {
        blf_cbuf_push_back(&cb, &i, NULL);
    }
    /* Holds [30, 40, 50, 60, 70], wrapped (`head == 2`) */
    CHECK(blf_cbuf_full(&cb) && !blf_cbuf_is_linearized(&cb));
    blf_cbuf_span_t a1 = blf_cbuf_array_one(&cb);
    blf_cbuf_span_t a2 = blf_cbuf_array_two(&cb);
    CHECK(a1.count == 3u && a2.count == 2u);

    /* In-place `linearize()` on full wrapped buffer */
    int *lin = (int *)blf_cbuf_linearize(&cb);
    CHECK(lin != NULL && blf_cbuf_is_linearized(&cb));
    CHECK(blf_cbuf_array_two(&cb).count == 0u);
    for (int i = 0; i < 5; ++i) {
        CHECK(lin[i] == (i + 3) * 10);
    }

    /* Partial wrapped `linearize()`: pop 2 ([50, 60, 70] at head=2), push 1 ([50, 60, 70, 80] wrapped!) */
    int popped = 0;
    CHECK(blf_cbuf_pop_front(&cb, &popped) && popped == 30);
    CHECK(blf_cbuf_pop_front(&cb, &popped) && popped == 40);
    int v80 = 80;
    blf_cbuf_push_back(&cb, &v80, NULL);
    CHECK(!blf_cbuf_is_linearized(&cb) && blf_cbuf_size(&cb) == 4u);
    lin = (int *)blf_cbuf_linearize(&cb);
    CHECK(lin != NULL && blf_cbuf_is_linearized(&cb));
    CHECK(lin[0] == 50 && lin[1] == 60 && lin[2] == 70 && lin[3] == 80);

    /* `rotate()` and `set_capacity()` (shrink from 5 to 3) */
    CHECK(blf_cbuf_rotate(&cb, 1u)); /* [60, 70, 80, 50] */
    CHECK(*(const int *)blf_cbuf_at(&cb, 0) == 60 && *(const int *)blf_cbuf_at(&cb, 3) == 50);

    CHECK(blf_cbuf_set_capacity(&cb, 3u));
    CHECK(blf_cbuf_capacity(&cb) == 3u && blf_cbuf_size(&cb) == 3u);
    CHECK(*(const int *)blf_cbuf_at(&cb, 0) == 60 && *(const int *)blf_cbuf_at(&cb, 2) == 80);

    blf_cbuf_destroy(&cb);
}

int main(void) {
    test_waitfree_spsc();
    test_lockfree_mpmc_queue();
    test_lockfree_aba_stack();
    test_overwriting_rings_and_circular_buffer();

    if (g_fails != 0) {
        fprintf(stderr, "FAILED: %d / %d assertions failed.\n", g_fails, g_checks);
        return 1;
    }
    printf("All %d assertions in test_blf passed!\n", g_checks);
    return 0;
}
