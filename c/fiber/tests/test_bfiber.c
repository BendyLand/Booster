#ifdef USE_SINGLE_HEADER
#  define BFIBER_HEADER_ONLY
#  include "bfiber.h"
#else
#  include "bfiber.h"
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
 * Tracking Allocator (`booster_alloc_t` / `bfiber_alloc_t`)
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
    uintptr_t start = (uintptr_t)raw + sizeof(void *);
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
 * 1. 1,200 Concurrent Fibers Context-Switching & Stack Integrity
 * ------------------------------------------------------------------------- */
enum { MASS_FIBERS = 1200, MASS_ROUNDS = 5 };

typedef struct {
    int             index;
    bfiber_id_t     observed_id;
    int             completed_rounds;
    uint64_t       *global_sum;
} mass_arg_t;

static void mass_fiber_fn(void *raw) {
    mass_arg_t *a = (mass_arg_t *)raw;
    bfiber_handle_t me = bfiber_self();
    a->observed_id = bfiber_id();
    if (!me || a->observed_id == BFIBER_INVALID_ID || bfiber_handle_id(me) != a->observed_id) {
        return;
    }

    int local_buf[8];
    for (int i = 0; i < 8; ++i) {
        local_buf[i] = a->index * 10 + i;
    }

    for (int r = 0; r < MASS_ROUNDS; ++r) {
        bfiber_yield();
        for (int i = 0; i < 8; ++i) {
            if (local_buf[i] != a->index * 10 + i) {
                return;
            }
        }
        a->completed_rounds++;
    }
    *a->global_sum += (uint64_t)(a->index + 1);
}

static void test_1200_concurrent_fibers(void) {
    CHECK(bfiber_self() == NULL);
    CHECK(bfiber_id() == BFIBER_INVALID_ID);
    CHECK(strcmp(bfiber_err_str(BFIBER_OK), "ok") == 0);
    CHECK(strcmp(bfiber_err_str(BFIBER_CHANNEL_CLOSED), "channel closed") == 0);

    track_ctx_t tctx = {0, 0};
    bfiber_alloc_t talloc = {track_alloc_fn, track_free_fn, &tctx};

    bfiber_sched_t sched;
    CHECK(bfiber_sched_init(&sched, &talloc) == BFIBER_OK);
    CHECK(bfiber_spawn(&sched, mass_fiber_fn, NULL, 1024u, NULL) == BFIBER_ERR_STACK_TOO_SMALL);

    mass_arg_t *args = (mass_arg_t *)calloc(MASS_FIBERS, sizeof(mass_arg_t));
    bfiber_handle_t *handles = (bfiber_handle_t *)calloc(MASS_FIBERS, sizeof(bfiber_handle_t));
    uint64_t global_sum = 0u;

    for (int i = 0; i < MASS_FIBERS; ++i) {
        args[i].index      = i;
        args[i].global_sum = &global_sum;
        CHECK(bfiber_spawn(&sched, mass_fiber_fn, &args[i], 16384u, &handles[i]) == BFIBER_OK);
    }
    CHECK(bfiber_sched_active_count(&sched) == (size_t)MASS_FIBERS);

    CHECK(bfiber_run(&sched) == BFIBER_OK);
    CHECK(bfiber_sched_active_count(&sched) == 0u);
    CHECK(bfiber_sched_switch_count(&sched) >= (uint64_t)(MASS_FIBERS * (MASS_ROUNDS + 1)));

    uint64_t expected_sum = ((uint64_t)MASS_FIBERS * (uint64_t)(MASS_FIBERS + 1)) / 2u;
    CHECK(global_sum == expected_sum);

    for (int i = 0; i < MASS_FIBERS; ++i) {
        CHECK(bfiber_is_done(handles[i]));
        CHECK(args[i].completed_rounds == MASS_ROUNDS);
        CHECK(args[i].observed_id == (uint64_t)(i + 1));
    }

    bfiber_sched_destroy(&sched);
    CHECK(tctx.active_blocks == 0u);
    CHECK(tctx.active_bytes == 0u);

    free(handles);
    free(args);
}

/* -------------------------------------------------------------------------
 * 2. Timed `bfiber_sleep_ms` Min-Heap Ordering & Non-Blocking Ready Fibers
 * ------------------------------------------------------------------------- */
typedef struct {
    uint64_t delay_ms;
    int      tag;
    int     *order_log;
    int     *order_len;
} sleep_arg_t;

static void sleeper_fn(void *raw) {
    sleep_arg_t *s = (sleep_arg_t *)raw;
    bfiber_sleep_ms(s->delay_ms);
    s->order_log[(*s->order_len)++] = s->tag;
}

static void fast_ready_fn(void *raw) {
    sleep_arg_t *s = (sleep_arg_t *)raw;
    for (int i = 0; i < 15; ++i) {
        bfiber_yield();
    }
    s->order_log[(*s->order_len)++] = s->tag;
}

static void test_timed_sleep_ordering(void) {
    bfiber_sched_t sched;
    CHECK(bfiber_sched_init(&sched, NULL) == BFIBER_OK);

    int order[8] = {0};
    int len = 0;
    sleep_arg_t s36 = {36u, 36, order, &len};
    sleep_arg_t s12 = {12u, 12, order, &len};
    sleep_arg_t s24 = {24u, 24, order, &len};
    sleep_arg_t s04 = {4u,   4, order, &len};
    sleep_arg_t fast = {0u,  1, order, &len};

    /* Spawn sleepers out of order + a CPU-ready yielding fiber */
    CHECK(bfiber_spawn(&sched, sleeper_fn, &s36, 0u, NULL) == BFIBER_OK);
    CHECK(bfiber_spawn(&sched, sleeper_fn, &s12, 0u, NULL) == BFIBER_OK);
    CHECK(bfiber_spawn(&sched, fast_ready_fn, &fast, 0u, NULL) == BFIBER_OK);
    CHECK(bfiber_spawn(&sched, sleeper_fn, &s24, 0u, NULL) == BFIBER_OK);
    CHECK(bfiber_spawn(&sched, sleeper_fn, &s04, 0u, NULL) == BFIBER_OK);

    CHECK(bfiber_run(&sched) == BFIBER_OK);
    CHECK(len == 5);
    /* Ready fiber finishes all 15 yields BEFORE even the 4ms sleeper wakes! */
    CHECK(order[0] == 1);
    CHECK(order[1] == 4);
    CHECK(order[2] == 12);
    CHECK(order[3] == 24);
    CHECK(order[4] == 36);

    bfiber_sched_destroy(&sched);
}

/* -------------------------------------------------------------------------
 * 3. `bfiber_join` & Dynamic In-Fiber Child Spawning
 * ------------------------------------------------------------------------- */
typedef struct {
    bfiber_sched_t *sched;
    int             result;
    bool            self_join_deadlock_detected;
    bool            double_join_detected;
} join_ctx_t;

static void child_compute_fn(void *raw) {
    int *val = (int *)raw;
    bfiber_yield();
    bfiber_sleep_ms(2u);
    *val *= 7;
}

static void fast_child_fn(void *raw) {
    int *val = (int *)raw;
    *val += 100;
}

static void parent_joiner_fn(void *raw) {
    join_ctx_t *jc = (join_ctx_t *)raw;
    jc->self_join_deadlock_detected = (bfiber_join(bfiber_self()) == BFIBER_ERR_DEADLOCK);

    int a = 6;
    int b = 25;
    bfiber_handle_t ha = NULL;
    bfiber_handle_t hb = NULL;
    bfiber_spawn(jc->sched, child_compute_fn, &a, 0u, &ha);
    bfiber_spawn(jc->sched, fast_child_fn, &b, 0u, &hb);

    /* Yield twice so `fast_child_fn` completes BEFORE `bfiber_join(hb)` is called */
    bfiber_yield();
    bfiber_yield();

    bfiber_err_t eb = bfiber_join(hb);
    bfiber_err_t ea = bfiber_join(ha);
    jc->double_join_detected = (bfiber_join(ha) == BFIBER_ERR_ALREADY_JOINED);

    if (ea == BFIBER_OK && eb == BFIBER_OK) {
        jc->result = a + b;
    }
}

static void test_fiber_join(void) {
    bfiber_sched_t sched;
    CHECK(bfiber_sched_init(&sched, NULL) == BFIBER_OK);

    join_ctx_t jc;
    memset(&jc, 0, sizeof(jc));
    jc.sched = &sched;

    bfiber_handle_t hp = NULL;
    CHECK(bfiber_spawn(&sched, parent_joiner_fn, &jc, 0u, &hp) == BFIBER_OK);
    /* Join `hp` directly from the OS main thread (drives `bfiber_run_one`) */
    CHECK(bfiber_join(hp) == BFIBER_OK);
    CHECK(jc.self_join_deadlock_detected);
    CHECK(jc.double_join_detected);
    CHECK(jc.result == (6 * 7) + (25 + 100));
    CHECK(bfiber_run(&sched) == BFIBER_OK);

    bfiber_sched_destroy(&sched);
}

/* -------------------------------------------------------------------------
 * 4. `bfiber_mutex_t` Contention Across 40 Fibers
 * ------------------------------------------------------------------------- */
enum { MTX_FIBERS = 40, MTX_ITERS = 25 };

typedef struct {
    bfiber_mutex_t mtx;
    int            shared_counter;
    int            in_cs;
    bool           overlap_detected;
    bool           self_deadlock_ok;
} mtx_test_t;

static void mutex_contender_fn(void *raw) {
    mtx_test_t *mt = (mtx_test_t *)raw;
    for (int i = 0; i < MTX_ITERS; ++i) {
        if ((i & 3) == 0 && bfiber_mutex_try_lock(&mt->mtx)) {
            /* Acquired via `try_lock` */
        } else {
            bfiber_mutex_lock(&mt->mtx);
        }
        if (i == 0 && mt->shared_counter == 0) {
            mt->self_deadlock_ok = (bfiber_mutex_lock(&mt->mtx) == BFIBER_ERR_DEADLOCK);
        }
        mt->in_cs++;
        if (mt->in_cs != 1) mt->overlap_detected = true;

        int tmp = mt->shared_counter;
        bfiber_yield(); /* Force context switch while holding lock! */
        if (mt->in_cs != 1) mt->overlap_detected = true;
        mt->shared_counter = tmp + 1;

        mt->in_cs--;
        bfiber_mutex_unlock(&mt->mtx);
    }
}

static void test_mutex_contention(void) {
    bfiber_sched_t sched;
    CHECK(bfiber_sched_init(&sched, NULL) == BFIBER_OK);

    mtx_test_t mt;
    memset(&mt, 0, sizeof(mt));
    CHECK(bfiber_mutex_init(&mt.mtx) == BFIBER_OK);

    for (int i = 0; i < MTX_FIBERS; ++i) {
        CHECK(bfiber_spawn(&sched, mutex_contender_fn, &mt, 0u, NULL) == BFIBER_OK);
    }
    CHECK(bfiber_run(&sched) == BFIBER_OK);
    CHECK(!mt.overlap_detected);
    CHECK(mt.self_deadlock_ok);
    CHECK(mt.shared_counter == MTX_FIBERS * MTX_ITERS);

    bfiber_mutex_destroy(&mt.mtx);
    bfiber_sched_destroy(&sched);
}

/* -------------------------------------------------------------------------
 * 5. `bfiber_cond_t` (`wait`, `wait_for_ms` Timeout & Early Notify)
 * ------------------------------------------------------------------------- */
typedef struct {
    bfiber_mutex_t mtx;
    bfiber_cond_t  cond;
    bool           ready;
    int            woken_normal;
    int            timed_out_count;
    int            early_woken_count;
} cond_test_t;

static void cond_waiter_fn(void *raw) {
    cond_test_t *ct = (cond_test_t *)raw;
    bfiber_mutex_lock(&ct->mtx);
    while (!ct->ready) {
        bfiber_cond_wait(&ct->cond, &ct->mtx);
    }
    ct->woken_normal++;
    bfiber_mutex_unlock(&ct->mtx);
}

static void cond_timed_expire_fn(void *raw) {
    cond_test_t *ct = (cond_test_t *)raw;
    bfiber_mutex_lock(&ct->mtx);
    bfiber_err_t err = bfiber_cond_wait_for_ms(&ct->cond, &ct->mtx, 6u);
    if (err == BFIBER_ERR_TIMEOUT) {
        ct->timed_out_count++;
    }
    bfiber_mutex_unlock(&ct->mtx);
}

static void cond_timed_early_fn(void *raw) {
    cond_test_t *ct = (cond_test_t *)raw;
    bfiber_mutex_lock(&ct->mtx);
    bfiber_err_t err = bfiber_cond_wait_for_ms(&ct->cond, &ct->mtx, 200u);
    if (err == BFIBER_OK && ct->ready) {
        ct->early_woken_count++;
    }
    bfiber_mutex_unlock(&ct->mtx);
}

static void cond_notifier_fn(void *raw) {
    cond_test_t *ct = (cond_test_t *)raw;
    /* Let `cond_timed_expire_fn` (6ms) time out first */
    bfiber_sleep_ms(14u);
    bfiber_mutex_lock(&ct->mtx);
    ct->ready = true;
    bfiber_cond_notify_one(&ct->cond);
    bfiber_mutex_unlock(&ct->mtx);

    bfiber_yield();
    bfiber_mutex_lock(&ct->mtx);
    bfiber_cond_notify_all(&ct->cond);
    bfiber_mutex_unlock(&ct->mtx);
}

static void test_condition_variable(void) {
    bfiber_sched_t sched;
    CHECK(bfiber_sched_init(&sched, NULL) == BFIBER_OK);

    cond_test_t ct;
    memset(&ct, 0, sizeof(ct));
    CHECK(bfiber_mutex_init(&ct.mtx) == BFIBER_OK);
    CHECK(bfiber_cond_init(&ct.cond) == BFIBER_OK);

    for (int i = 0; i < 4; ++i) {
        CHECK(bfiber_spawn(&sched, cond_waiter_fn, &ct, 0u, NULL) == BFIBER_OK);
    }
    CHECK(bfiber_spawn(&sched, cond_timed_expire_fn, &ct, 0u, NULL) == BFIBER_OK);
    CHECK(bfiber_spawn(&sched, cond_timed_early_fn, &ct, 0u, NULL) == BFIBER_OK);
    CHECK(bfiber_spawn(&sched, cond_notifier_fn, &ct, 0u, NULL) == BFIBER_OK);

    CHECK(bfiber_run(&sched) == BFIBER_OK);
    CHECK(ct.timed_out_count == 1);
    CHECK(ct.early_woken_count == 1);
    CHECK(ct.woken_normal == 4);

    bfiber_cond_destroy(&ct.cond);
    bfiber_mutex_destroy(&ct.mtx);
    bfiber_sched_destroy(&sched);
}

/* -------------------------------------------------------------------------
 * 6. `bfiber_barrier_t` Multi-Phase Cyclic Synchronization
 * ------------------------------------------------------------------------- */
enum { BAR_FIBERS = 16, BAR_PHASES = 4 };

typedef struct {
    bfiber_barrier_t barrier;
    int              phase_counts[BAR_PHASES];
    int              leader_counts[BAR_PHASES];
    bool             phase_violation;
} barrier_test_t;

static void barrier_worker_fn(void *raw) {
    barrier_test_t *bt = (barrier_test_t *)raw;
    for (int p = 0; p < BAR_PHASES; ++p) {
        if (p > 0 && bt->phase_counts[p - 1] != BAR_FIBERS) {
            bt->phase_violation = true;
        }
        bt->phase_counts[p]++;
        bool is_leader = false;
        bfiber_barrier_wait(&bt->barrier, &is_leader);
        if (is_leader) {
            bt->leader_counts[p]++;
        }
        if (bt->phase_counts[p] != BAR_FIBERS) {
            bt->phase_violation = true;
        }
        bfiber_barrier_wait(&bt->barrier, NULL);
    }
}

static void test_barrier(void) {
    bfiber_sched_t sched;
    CHECK(bfiber_sched_init(&sched, NULL) == BFIBER_OK);

    barrier_test_t bt;
    memset(&bt, 0, sizeof(bt));
    CHECK(bfiber_barrier_init(&bt.barrier, 0u) == BFIBER_ERR_INVALID_ARG);
    CHECK(bfiber_barrier_init(&bt.barrier, BAR_FIBERS) == BFIBER_OK);

    for (int i = 0; i < BAR_FIBERS; ++i) {
        CHECK(bfiber_spawn(&sched, barrier_worker_fn, &bt, 0u, NULL) == BFIBER_OK);
    }
    CHECK(bfiber_run(&sched) == BFIBER_OK);
    CHECK(!bt.phase_violation);
    for (int p = 0; p < BAR_PHASES; ++p) {
        CHECK(bt.phase_counts[p] == BAR_FIBERS);
        CHECK(bt.leader_counts[p] == 1);
    }

    bfiber_barrier_destroy(&bt.barrier);
    bfiber_sched_destroy(&sched);
}

/* -------------------------------------------------------------------------
 * 7. `bfiber_channel_t`: Ping-Pong, MPMC Contention, & `close` Wakeup
 * ------------------------------------------------------------------------- */
typedef struct {
    bfiber_channel_t ping;
    bfiber_channel_t pong;
    int              rounds;
    int              final_val;
} pingpong_t;

static void ping_fn(void *raw) {
    pingpong_t *pp = (pingpong_t *)raw;
    int v = 1;
    for (int i = 0; i < pp->rounds; ++i) {
        bfiber_channel_push(&pp->ping, &v);
        bfiber_channel_pop(&pp->pong, &v);
    }
    pp->final_val = v;
}

static void pong_fn(void *raw) {
    pingpong_t *pp = (pingpong_t *)raw;
    for (int i = 0; i < pp->rounds; ++i) {
        int v = 0;
        if (bfiber_channel_pop(&pp->ping, &v) != BFIBER_OK) break;
        v += 2;
        bfiber_channel_push(&pp->pong, &v);
    }
}

enum { MPMC_PRODS = 8, MPMC_CONS = 8, MPMC_ITEMS_PER_PROD = 200 };

typedef struct {
    bfiber_channel_t *ch;
    int               prod_id;
    int              *prods_done;
} mpmc_prod_t;

typedef struct {
    bfiber_channel_t *ch;
    uint64_t          partial_sum;
    int               popped_count;
    bool              saw_closed;
} mpmc_cons_t;

static void mpmc_producer_fn(void *raw) {
    mpmc_prod_t *p = (mpmc_prod_t *)raw;
    for (int i = 1; i <= MPMC_ITEMS_PER_PROD; ++i) {
        uint64_t val = (uint64_t)(p->prod_id * 1000 + i);
        bfiber_channel_push(p->ch, &val);
    }
    (*p->prods_done)++;
    if (*p->prods_done == MPMC_PRODS) {
        bfiber_channel_close(p->ch);
    }
}

static void mpmc_consumer_fn(void *raw) {
    mpmc_cons_t *c = (mpmc_cons_t *)raw;
    for (;;) {
        uint64_t val = 0u;
        bfiber_err_t err = bfiber_channel_pop(c->ch, &val);
        if (err == BFIBER_OK) {
            c->partial_sum += val;
            c->popped_count++;
        } else if (err == BFIBER_CHANNEL_CLOSED) {
            c->saw_closed = true;
            break;
        } else {
            break;
        }
    }
}

typedef struct {
    bfiber_channel_t ch;
    int              closed_senders_woken;
} close_send_t;

static void blocked_sender_fn(void *raw) {
    close_send_t *cs = (close_send_t *)raw;
    int x = 99;
    if (bfiber_channel_push(&cs->ch, &x) == BFIBER_CHANNEL_CLOSED) {
        cs->closed_senders_woken++;
    }
}

static void closer_fn(void *raw) {
    close_send_t *cs = (close_send_t *)raw;
    bfiber_yield();
    bfiber_yield();
    bfiber_channel_close(&cs->ch);
}

static void test_channels(void) {
    track_ctx_t tctx = {0, 0};
    bfiber_alloc_t talloc = {track_alloc_fn, track_free_fn, &tctx};

    /* 7A. Non-blocking `try_push` / `try_pop` + Ping-Pong */
    bfiber_sched_t sched;
    CHECK(bfiber_sched_init(&sched, &talloc) == BFIBER_OK);

    pingpong_t pp;
    memset(&pp, 0, sizeof(pp));
    pp.rounds = 500;
    CHECK(bfiber_channel_init(&pp.ping, sizeof(int), 1u, &talloc) == BFIBER_OK);
    CHECK(bfiber_channel_init(&pp.pong, sizeof(int), 1u, &talloc) == BFIBER_OK);

    int tmp = 77;
    CHECK(bfiber_channel_try_pop(&pp.ping, &tmp) == BFIBER_CHANNEL_EMPTY);
    CHECK(bfiber_channel_try_push(&pp.ping, &tmp) == BFIBER_OK);
    CHECK(bfiber_channel_try_push(&pp.ping, &tmp) == BFIBER_CHANNEL_FULL);
    int out_tmp = 0;
    CHECK(bfiber_channel_try_pop(&pp.ping, &out_tmp) == BFIBER_OK && out_tmp == 77);

    CHECK(bfiber_spawn(&sched, ping_fn, &pp, 0u, NULL) == BFIBER_OK);
    CHECK(bfiber_spawn(&sched, pong_fn, &pp, 0u, NULL) == BFIBER_OK);
    CHECK(bfiber_run(&sched) == BFIBER_OK);
    CHECK(pp.final_val == 1 + 2 * 500);

    bfiber_channel_destroy(&pp.ping);
    bfiber_channel_destroy(&pp.pong);

    /* 7B. Bounded MPMC Channel (8 producers x 200 items -> cap-8 channel -> 8 consumers) */
    bfiber_channel_t mpmc_ch;
    CHECK(bfiber_channel_init(&mpmc_ch, sizeof(uint64_t), 8u, &talloc) == BFIBER_OK);

    int prods_done = 0;
    mpmc_prod_t prods[MPMC_PRODS];
    mpmc_cons_t cons[MPMC_CONS];
    memset(prods, 0, sizeof(prods));
    memset(cons, 0, sizeof(cons));

    uint64_t expected_total = 0u;
    for (int p = 0; p < MPMC_PRODS; ++p) {
        prods[p].ch         = &mpmc_ch;
        prods[p].prod_id    = p + 1;
        prods[p].prods_done = &prods_done;
        for (int i = 1; i <= MPMC_ITEMS_PER_PROD; ++i) {
            expected_total += (uint64_t)((p + 1) * 1000 + i);
        }
        CHECK(bfiber_spawn(&sched, mpmc_producer_fn, &prods[p], 0u, NULL) == BFIBER_OK);
    }
    for (int c = 0; c < MPMC_CONS; ++c) {
        cons[c].ch = &mpmc_ch;
        CHECK(bfiber_spawn(&sched, mpmc_consumer_fn, &cons[c], 0u, NULL) == BFIBER_OK);
    }

    CHECK(bfiber_run(&sched) == BFIBER_OK);
    CHECK(bfiber_channel_is_closed(&mpmc_ch));

    uint64_t actual_total = 0u;
    int total_popped = 0;
    for (int c = 0; c < MPMC_CONS; ++c) {
        CHECK(cons[c].saw_closed);
        actual_total += cons[c].partial_sum;
        total_popped += cons[c].popped_count;
    }
    CHECK(total_popped == MPMC_PRODS * MPMC_ITEMS_PER_PROD);
    CHECK(actual_total == expected_total);
    bfiber_channel_destroy(&mpmc_ch);

    /* 7C. `bfiber_channel_close` waking blocked producers with `BFIBER_CHANNEL_CLOSED` */
    close_send_t cs;
    memset(&cs, 0, sizeof(cs));
    CHECK(bfiber_channel_init(&cs.ch, sizeof(int), 1u, &talloc) == BFIBER_OK);
    int seed = 42;
    CHECK(bfiber_channel_try_push(&cs.ch, &seed) == BFIBER_OK); /* Fill the 1 slot */
    for (int i = 0; i < 5; ++i) {
        CHECK(bfiber_spawn(&sched, blocked_sender_fn, &cs, 0u, NULL) == BFIBER_OK);
    }
    CHECK(bfiber_spawn(&sched, closer_fn, &cs, 0u, NULL) == BFIBER_OK);
    CHECK(bfiber_run(&sched) == BFIBER_OK);
    CHECK(cs.closed_senders_woken == 5);
    /* Remaining buffered item drains before returning `BFIBER_CHANNEL_CLOSED` */
    int drained = 0;
    CHECK(bfiber_channel_try_pop(&cs.ch, &drained) == BFIBER_OK && drained == 42);
    CHECK(bfiber_channel_try_pop(&cs.ch, &drained) == BFIBER_CHANNEL_CLOSED);
    CHECK(bfiber_channel_try_push(&cs.ch, &seed) == BFIBER_CHANNEL_CLOSED);
    bfiber_channel_destroy(&cs.ch);

    bfiber_sched_destroy(&sched);
    CHECK(tctx.active_blocks == 0u);
    CHECK(tctx.active_bytes == 0u);
}

int main(void) {
    test_1200_concurrent_fibers();
    test_timed_sleep_ordering();
    test_fiber_join();
    test_mutex_contention();
    test_condition_variable();
    test_barrier();
    test_channels();

    if (g_fails == 0) {
        printf("[PASS] bfiber test suite: all %d assertions passed.\n", g_checks);
        return 0;
    }
    fprintf(stderr, "[FAIL] bfiber test suite: %d/%d assertions failed.\n", g_fails, g_checks);
    return 1;
}
