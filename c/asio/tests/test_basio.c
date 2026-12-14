#ifndef _XOPEN_SOURCE
#  define _XOPEN_SOURCE 700
#endif
#ifndef _DEFAULT_SOURCE
#  define _DEFAULT_SOURCE 1
#endif

#ifdef USE_SINGLE_HEADER
#  define BASIO_HEADER_ONLY
#  include "basio.h"
#else
#  include "basio.h"
#endif

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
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
 * Tracking Allocator (`booster_alloc_t` / `basio_alloc_t`)
 * ------------------------------------------------------------------------- */
typedef struct {
    atomic_size_t active_blocks;
    atomic_size_t active_bytes;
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
    atomic_fetch_add(&t->active_blocks, 1u);
    atomic_fetch_add(&t->active_bytes, bytes);
    return (void *)aligned;
}

static void track_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)align;
    track_ctx_t *t = (track_ctx_t *)ctx;
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    atomic_fetch_sub(&t->active_blocks, 1u);
    atomic_fetch_sub(&t->active_bytes, bytes);
    free(((void **)ptr)[-1]);
}

/* -------------------------------------------------------------------------
 * 1. `io_context` Posting, `work_guard`, & Min-Heap Nanosecond Timers
 * ------------------------------------------------------------------------- */
typedef struct {
    int  order[16];
    int  count;
    int  cancelled_count;
} timer_trace_t;

typedef struct {
    timer_trace_t *trace;
    int            id;
} timer_cb_arg_t;

static void on_timer_fire(int err, void *ud) {
    timer_cb_arg_t *a = (timer_cb_arg_t *)ud;
    if (err == ECANCELED) {
        a->trace->cancelled_count++;
    } else if (err == 0) {
        a->trace->order[a->trace->count++] = a->id;
    }
}

static void increment_post_cb(void *ud) {
    (*(int *)ud)++;
}

static void test_reactor_and_timers(void) {
    track_ctx_t tctx = { 0, 0 };
    basio_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    basio_ctx_t *ctx = basio_ctx_create(&talloc);
    CHECK(ctx != NULL);
    const char *bname = basio_ctx_backend_name(ctx);
    CHECK(strcmp(bname, "epoll") == 0 || strcmp(bname, "poll") == 0);

    int post_hits = 0;
    CHECK(basio_ctx_post(ctx, increment_post_cb, &post_hits));
    CHECK(basio_ctx_post(ctx, increment_post_cb, &post_hits));
    CHECK(basio_ctx_poll_one(ctx) == 1u && post_hits == 1);
    CHECK(basio_ctx_poll(ctx) == 1u && post_hits == 2);
    basio_ctx_restart(ctx);

    /* Schedule 6 timers out of order, cancel 2 of them, verify strict chronological firing */
    const uint64_t delays_ms[6] = { 24, 4, 16, 8, 40, 12 };
    basio_timer_t timers[6];
    timer_cb_arg_t args[6];
    timer_trace_t trace;
    memset(&trace, 0, sizeof(trace));

    uint64_t base_ns = basio_now_ns();
    for (int i = 0; i < 6; ++i) {
        basio_timer_init(&timers[i], ctx);
        (void)basio_timer_expires_at(&timers[i], base_ns + delays_ms[i] * BASIO_NS_PER_MS);
        args[i].trace = &trace;
        args[i].id    = (int)delays_ms[i];
        CHECK(basio_timer_async_wait(&timers[i], on_timer_fire, &args[i]));
    }

    /* Cancel the 12ms and 40ms timers before running */
    CHECK(basio_timer_cancel(&timers[4]) == 1u); /* 40ms */
    CHECK(basio_timer_cancel(&timers[5]) == 1u); /* 12ms */

    size_t ran = basio_ctx_run(ctx);
    CHECK(ran == 6u);
    CHECK(trace.cancelled_count == 2);
    CHECK(trace.count == 4);
    CHECK(trace.order[0] == 4);
    CHECK(trace.order[1] == 8);
    CHECK(trace.order[2] == 16);
    CHECK(trace.order[3] == 24);

    for (int i = 0; i < 6; ++i) {
        basio_timer_destroy(&timers[i]);
    }
    basio_ctx_destroy(ctx);
    CHECK(atomic_load(&tctx.active_blocks) == 0 && atomic_load(&tctx.active_bytes) == 0);
}

/* -------------------------------------------------------------------------
 * 2. Non-Blocking TCP Loopback + Composed `async_write_all` / `async_read_exact`
 * ------------------------------------------------------------------------- */
enum { TCP_BLOB_SIZE = 192 * 1024 }; /* 192 KB payload forces multiple non-blocking chunks */

typedef struct {
    basio_ctx_t     *ctx;
    basio_acceptor_t acc;
    basio_socket_t   srv_sock;
    basio_socket_t   cli_sock;
    uint8_t         *tx_blob;
    uint8_t         *rx_blob;
    char             ack_tx[16];
    char             ack_rx[16];
    bool             connect_ok;
    bool             accept_ok;
    bool             blob_rx_ok;
    bool             ack_rx_ok;
    bool             eof_seen;
} tcp_transfer_state_t;

static void on_tcp_eof_check(int err, size_t n, void *ud) {
    tcp_transfer_state_t *st = (tcp_transfer_state_t *)ud;
    if (err == BASIO_ERR_EOF && n == 0) {
        st->eof_seen = true;
    }
    basio_socket_close(&st->cli_sock);
}

static void on_cli_ack_read(int err, size_t n, void *ud) {
    tcp_transfer_state_t *st = (tcp_transfer_state_t *)ud;
    if (err == 0 && n == 8u && memcmp(st->ack_rx, "VERIFIED", 8u) == 0) {
        st->ack_rx_ok = true;
    }
    /* Read once more to observe clean EOF after server closed its end */
    CHECK(basio_socket_async_read_some(&st->cli_sock, st->ack_rx, sizeof(st->ack_rx), on_tcp_eof_check, st));
}

static void on_srv_ack_written(int err, size_t n, void *ud) {
    tcp_transfer_state_t *st = (tcp_transfer_state_t *)ud;
    CHECK(err == 0 && n == 8u);
    /* Close server socket so client observes clean EOF */
    basio_socket_close(&st->srv_sock);
    basio_acceptor_close(&st->acc);
}

static void on_srv_blob_read(int err, size_t n, void *ud) {
    tcp_transfer_state_t *st = (tcp_transfer_state_t *)ud;
    if (err == 0 && n == TCP_BLOB_SIZE && memcmp(st->rx_blob, st->tx_blob, TCP_BLOB_SIZE) == 0) {
        st->blob_rx_ok = true;
    }
    memcpy(st->ack_tx, "VERIFIED", 8u);
    CHECK(basio_async_write_all(&st->srv_sock, st->ack_tx, 8u, on_srv_ack_written, st));
}

static void on_cli_blob_written(int err, size_t n, void *ud) {
    tcp_transfer_state_t *st = (tcp_transfer_state_t *)ud;
    CHECK(err == 0 && n == TCP_BLOB_SIZE);
    CHECK(basio_async_read_exact(&st->cli_sock, st->ack_rx, 8u, on_cli_ack_read, st));
}

static void on_srv_accepted(int err, void *ud) {
    tcp_transfer_state_t *st = (tcp_transfer_state_t *)ud;
    CHECK(err == 0);
    st->accept_ok = (err == 0);
    CHECK(basio_async_read_exact(&st->srv_sock, st->rx_blob, TCP_BLOB_SIZE, on_srv_blob_read, st));
}

static void on_cli_connected(int err, void *ud) {
    tcp_transfer_state_t *st = (tcp_transfer_state_t *)ud;
    CHECK(err == 0);
    st->connect_ok = (err == 0);
    CHECK(basio_socket_set_nodelay(&st->cli_sock, true));
    CHECK(basio_async_write_all(&st->cli_sock, st->tx_blob, TCP_BLOB_SIZE, on_cli_blob_written, st));
}

static void test_tcp_async_transfer(void) {
    basio_ctx_t *ctx = basio_ctx_create(NULL);
    CHECK(ctx != NULL);

    tcp_transfer_state_t st;
    memset(&st, 0, sizeof(st));
    st.ctx     = ctx;
    st.tx_blob = (uint8_t *)malloc(TCP_BLOB_SIZE);
    st.rx_blob = (uint8_t *)calloc(1u, TCP_BLOB_SIZE);
    CHECK(st.tx_blob != NULL && st.rx_blob != NULL);
    for (size_t i = 0; i < TCP_BLOB_SIZE; ++i) {
        st.tx_blob[i] = (uint8_t)((i * 131u + 17u) & 0xFFu);
    }

    basio_endpoint_t bind_ep, listen_ep;
    CHECK(basio_endpoint_ipv4("127.0.0.1", 0, &bind_ep));
    basio_acceptor_init(&st.acc, ctx);
    CHECK(basio_acceptor_open_bind_listen(&st.acc, &bind_ep, 16, true));
    CHECK(basio_acceptor_local_endpoint(&st.acc, &listen_ep));
    CHECK(basio_endpoint_port(&listen_ep) > 0);

    char ep_str[64];
    CHECK(basio_endpoint_to_str(&listen_ep, ep_str, sizeof(ep_str)) > 0);
    CHECK(strncmp(ep_str, "127.0.0.1:", 10u) == 0);

    basio_socket_init(&st.srv_sock, ctx);
    basio_socket_init(&st.cli_sock, ctx);
    CHECK(basio_acceptor_async_accept(&st.acc, &st.srv_sock, NULL, on_srv_accepted, &st));
    CHECK(basio_socket_async_connect(&st.cli_sock, &listen_ep, on_cli_connected, &st));

    (void)basio_ctx_run(ctx);

    CHECK(st.connect_ok);
    CHECK(st.accept_ok);
    CHECK(st.blob_rx_ok);
    CHECK(st.ack_rx_ok);
    CHECK(st.eof_seen);

    basio_socket_close(&st.cli_sock);
    basio_socket_close(&st.srv_sock);
    basio_acceptor_close(&st.acc);
    free(st.rx_blob);
    free(st.tx_blob);
    basio_ctx_destroy(ctx);
}

/* -------------------------------------------------------------------------
 * 3. Non-Blocking UDP Datagram & Unix-Domain Stream Sockets
 * ------------------------------------------------------------------------- */
typedef struct {
    basio_udp_t      u_srv;
    basio_udp_t      u_cli;
    basio_endpoint_t peer_ep;
    char             rx_buf[64];
    char             reply_rx[64];
    bool             pong_ok;
} udp_state_t;

static void on_udp_cli_rx(int err, size_t n, void *ud) {
    udp_state_t *st = (udp_state_t *)ud;
    if (err == 0 && n == 9u && memcmp(st->reply_rx, "UDP_PONG!", 9u) == 0) {
        st->pong_ok = true;
    }
}

static void on_udp_srv_tx(int err, size_t n, void *ud) {
    (void)ud;
    CHECK(err == 0 && n == 9u);
}

static void on_udp_srv_rx(int err, size_t n, void *ud) {
    udp_state_t *st = (udp_state_t *)ud;
    CHECK(err == 0 && n == 8u && memcmp(st->rx_buf, "UDP_PING", 8u) == 0);
    CHECK(basio_endpoint_port(&st->peer_ep) > 0);
    CHECK(basio_udp_async_sendto(&st->u_srv, "UDP_PONG!", 9u, &st->peer_ep, on_udp_srv_tx, st));
}

static void on_udp_cli_tx(int err, size_t n, void *ud) {
    udp_state_t *st = (udp_state_t *)ud;
    CHECK(err == 0 && n == 8u);
    CHECK(basio_udp_async_recvfrom(&st->u_cli, st->reply_rx, sizeof(st->reply_rx), NULL, on_udp_cli_rx, st));
}

typedef struct {
    basio_acceptor_t acc;
    basio_socket_t   srv;
    basio_socket_t   cli;
    char             rx[32];
    bool             ok;
} unix_state_t;

static void on_unix_srv_rx(int err, size_t n, void *ud) {
    unix_state_t *st = (unix_state_t *)ud;
    if (err == 0 && n == 11u && memcmp(st->rx, "hello_unix!", 11u) == 0) {
        st->ok = true;
    }
    basio_socket_close(&st->srv);
    basio_socket_close(&st->cli);
    basio_acceptor_close(&st->acc);
}

static void on_unix_cli_tx(int err, size_t n, void *ud) {
    (void)ud;
    CHECK(err == 0 && n == 11u);
}

static void on_unix_accepted(int err, void *ud) {
    unix_state_t *st = (unix_state_t *)ud;
    CHECK(err == 0);
    CHECK(basio_async_read_exact(&st->srv, st->rx, 11u, on_unix_srv_rx, st));
}

static void on_unix_connected(int err, void *ud) {
    unix_state_t *st = (unix_state_t *)ud;
    CHECK(err == 0);
    CHECK(basio_async_write_all(&st->cli, "hello_unix!", 11u, on_unix_cli_tx, st));
}

static void test_udp_and_unix_sockets(void) {
    basio_ctx_t *ctx = basio_ctx_create(NULL);
    CHECK(ctx != NULL);

    /* A. UDP async ping-pong */
    udp_state_t ust;
    memset(&ust, 0, sizeof(ust));
    basio_endpoint_t any_lo, srv_ep;
    CHECK(basio_endpoint_ipv4("127.0.0.1", 0, &any_lo));
    basio_udp_init(&ust.u_srv, ctx);
    basio_udp_init(&ust.u_cli, ctx);
    CHECK(basio_udp_open_bind(&ust.u_srv, &any_lo, false));
    CHECK(basio_udp_open_bind(&ust.u_cli, &any_lo, false));
    CHECK(basio_udp_local_endpoint(&ust.u_srv, &srv_ep));

    CHECK(basio_udp_async_recvfrom(&ust.u_srv, ust.rx_buf, sizeof(ust.rx_buf), &ust.peer_ep, on_udp_srv_rx, &ust));
    CHECK(basio_udp_async_sendto(&ust.u_cli, "UDP_PING", 8u, &srv_ep, on_udp_cli_tx, &ust));
    (void)basio_ctx_run(ctx);
    CHECK(ust.pong_ok);
    basio_udp_close(&ust.u_cli);
    basio_udp_close(&ust.u_srv);

    /* B. Unix-domain `socketpair` & filesystem stream socket */
    basio_ctx_restart(ctx);
    basio_socket_t sp_a, sp_b;
    CHECK(basio_unix_socketpair(ctx, &sp_a, &sp_b));
    size_t wn = 0, rn = 0;
    char sp_rx[8] = { 0 };
    CHECK(basio_socket_try_write_some(&sp_a, "pair_ok", 7u, &wn) == 0 && wn == 7u);
    CHECK(basio_socket_try_read_some(&sp_b, sp_rx, sizeof(sp_rx), &rn) == 0 && rn == 7u);
    CHECK(memcmp(sp_rx, "pair_ok", 7u) == 0);
    basio_socket_close(&sp_a);
    basio_socket_close(&sp_b);

    char sock_path[96];
    (void)snprintf(sock_path, sizeof(sock_path), "/tmp/basio_u_%ld.sock", (long)getpid());
    (void)unlink(sock_path);

    unix_state_t xst;
    memset(&xst, 0, sizeof(xst));
    basio_endpoint_t uep;
    CHECK(basio_endpoint_unix(sock_path, &uep));
    basio_acceptor_init(&xst.acc, ctx);
    basio_socket_init(&xst.srv, ctx);
    basio_socket_init(&xst.cli, ctx);
    CHECK(basio_acceptor_open_bind_listen(&xst.acc, &uep, 8, false));
    CHECK(basio_acceptor_async_accept(&xst.acc, &xst.srv, NULL, on_unix_accepted, &xst));
    CHECK(basio_socket_async_connect(&xst.cli, &uep, on_unix_connected, &xst));

    (void)basio_ctx_run(ctx);
    (void)unlink(sock_path);
    CHECK(xst.ok);

    basio_ctx_destroy(ctx);
}

/* -------------------------------------------------------------------------
 * 4. Signal FD Handling (`basio_signal_set_t`)
 * ------------------------------------------------------------------------- */
typedef struct {
    int err;
    int got_sig;
} sig_test_t;

static void on_signal_caught(int err, int signum, void *ud) {
    sig_test_t *st = (sig_test_t *)ud;
    st->err     = err;
    st->got_sig = signum;
}

static void on_raise_sigusr1_timer(int err, void *ud) {
    (void)ud;
    if (err == 0) {
        (void)kill(getpid(), SIGUSR1);
    }
}

static void test_signal_set(void) {
    basio_ctx_t *ctx = basio_ctx_create(NULL);
    CHECK(ctx != NULL);

    basio_signal_set_t ss;
    CHECK(basio_signal_set_init(&ss, ctx));
    CHECK(basio_signal_set_add(&ss, SIGUSR1));

    sig_test_t st = { -1, 0 };
    CHECK(basio_signal_set_async_wait(&ss, on_signal_caught, &st));

    basio_timer_t tmr;
    basio_timer_init(&tmr, ctx);
    (void)basio_timer_expires_after(&tmr, 2ULL * BASIO_NS_PER_MS);
    CHECK(basio_timer_async_wait(&tmr, on_raise_sigusr1_timer, NULL));

    (void)basio_ctx_run(ctx);
    CHECK(st.err == 0 && st.got_sig == SIGUSR1);

    /* Also test cancellation on an armed `signal_set` */
    basio_ctx_restart(ctx);
    sig_test_t st_cancel = { 0, -1 };
    CHECK(basio_signal_set_async_wait(&ss, on_signal_caught, &st_cancel));
    CHECK(basio_signal_set_cancel(&ss) == 1u);
    (void)basio_ctx_run(ctx);
    CHECK(st_cancel.err == ECANCELED && st_cancel.got_sig == 0);

    basio_timer_destroy(&tmr);
    basio_signal_set_destroy(&ss);
    basio_ctx_destroy(ctx);

    /* Unblock SIGUSR1 after test hygiene */
    sigset_t unblock;
    sigemptyset(&unblock);
    sigaddset(&unblock, SIGUSR1);
    (void)pthread_sigmask(SIG_UNBLOCK, &unblock, NULL);
}

/* -------------------------------------------------------------------------
 * 5. Work-Stealing `thread_pool` & Bounded Sync + Async `channel`
 * ------------------------------------------------------------------------- */
typedef struct {
    basio_thread_pool_t *pool;
    atomic_int          *counter;
    int                  spawn_children;
} ws_task_t;

static void ws_leaf_fn(void *arg) {
    atomic_int *cnt = (atomic_int *)arg;
    atomic_fetch_add(cnt, 1);
}

static void ws_parent_fn(void *arg) {
    ws_task_t *t = (ws_task_t *)arg;
    atomic_fetch_add(t->counter, 1);
    /* Push 100 tasks from INSIDE a single worker deque so idle peers steal them! */
    for (int i = 0; i < t->spawn_children; ++i) {
        (void)basio_pool_post(t->pool, ws_leaf_fn, t->counter);
    }
}

typedef struct {
    basio_channel_t *ch;
    int              base;
    int              count;
    atomic_int      *remaining_producers;
} chan_prod_t;

static void chan_producer_job(void *arg) {
    chan_prod_t *p = (chan_prod_t *)arg;
    for (int i = 0; i < p->count; ++i) {
        int val = p->base + i;
        (void)basio_channel_send(p->ch, &val);
    }
    if (atomic_fetch_sub(p->remaining_producers, 1) == 1) {
        basio_channel_close(p->ch);
    }
}

typedef struct {
    basio_channel_t *ch;
    basio_ctx_t     *ctx;
    int              cur_val;
    int64_t          sum;
    int              received;
    bool             closed_cleanly;
} async_rx_loop_t;

static void on_async_chan_rx(int err, void *ud) {
    async_rx_loop_t *rx = (async_rx_loop_t *)ud;
    if (err == 0) {
        rx->sum += rx->cur_val;
        rx->received++;
        (void)basio_channel_async_recv(rx->ch, rx->ctx, &rx->cur_val, on_async_chan_rx, rx);
    } else if (err == EPIPE) {
        rx->closed_cleanly = true;
    }
}

static void test_work_stealing_pool_and_channel(void) {
    track_ctx_t tctx = { 0, 0 };
    basio_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    /* A. Work-stealing `thread_pool` recursive child task spawning */
    basio_thread_pool_t *pool = basio_pool_create(4u, &talloc);
    CHECK(pool != NULL && basio_pool_num_threads(pool) == 4u);

    atomic_int executed = 0;
    ws_task_t roots[16];
    for (int i = 0; i < 16; ++i) {
        roots[i].pool           = pool;
        roots[i].counter        = &executed;
        roots[i].spawn_children = 100;
        CHECK(basio_pool_post(pool, ws_parent_fn, &roots[i]));
    }
    basio_pool_wait(pool);
    /* 16 parent tasks + 16 * 100 child tasks = 1,616 tasks */
    CHECK(atomic_load(&executed) == 1616);

    /* B. Bounded channel backpressure, timed wait, & Pool -> Reactor `async_recv` handoff */
    basio_channel_t *ch = basio_channel_create(sizeof(int), 4u, &talloc);
    CHECK(ch != NULL && basio_channel_capacity(ch) == 4u && basio_channel_is_open(ch));

    int tmp = 0;
    CHECK(basio_channel_try_recv(ch, &tmp) == EAGAIN);
    CHECK(basio_channel_timed_recv(ch, &tmp, 2ULL * BASIO_NS_PER_MS) == ETIMEDOUT);

    for (int i = 1; i <= 4; ++i) {
        CHECK(basio_channel_try_send(ch, &i) == 0);
    }
    int overflow_val = 5;
    CHECK(basio_channel_try_send(ch, &overflow_val) == EAGAIN);
    for (int i = 1; i <= 4; ++i) {
        CHECK(basio_channel_try_recv(ch, &tmp) == 0 && tmp == i);
    }

    /* Stream 400 items from 4 `thread_pool` producers through capacity-4 channel into `io_context`! */
    basio_ctx_t *ctx = basio_ctx_create(&talloc);
    CHECK(ctx != NULL);

    async_rx_loop_t rx_state;
    memset(&rx_state, 0, sizeof(rx_state));
    rx_state.ch  = ch;
    rx_state.ctx = ctx;
    CHECK(basio_channel_async_recv(ch, ctx, &rx_state.cur_val, on_async_chan_rx, &rx_state));

    atomic_int rem_prods = 4;
    chan_prod_t prods[4];
    for (int p = 0; p < 4; ++p) {
        prods[p].ch                  = ch;
        prods[p].base                = p * 100 + 1; /* 1..400 total */
        prods[p].count               = 100;
        prods[p].remaining_producers = &rem_prods;
        CHECK(basio_pool_post(pool, chan_producer_job, &prods[p]));
    }

    (void)basio_ctx_run(ctx);
    basio_pool_wait(pool);

    /* Sum of 1..400 = 400 * 401 / 2 = 80,200 */
    CHECK(rx_state.received == 400);
    CHECK(rx_state.sum == 80200);
    CHECK(rx_state.closed_cleanly);

    basio_ctx_destroy(ctx);
    basio_channel_destroy(ch);
    basio_pool_destroy(pool);
    CHECK(atomic_load(&tctx.active_blocks) == 0 && atomic_load(&tctx.active_bytes) == 0);
}

int main(void) {
    test_reactor_and_timers();
    test_tcp_async_transfer();
    test_udp_and_unix_sockets();
    test_signal_set();
    test_work_stealing_pool_and_channel();

    if (g_fails != 0) {
        fprintf(stderr, "FAILED: %d / %d assertions failed.\n", g_fails, g_checks);
        return 1;
    }
    printf("All %d assertions in test_basio passed!\n", g_checks);
    return 0;
}
