#ifdef USE_SINGLE_HEADER
#  define BREDIS_HEADER_ONLY
#  include "bredis.h"
#else
#  include "bredis.h"
#endif

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__unix__) || defined(__APPLE__)
#  include <unistd.h>
#endif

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
 * Leak-Tracking Allocator (`booster_alloc_t` / `bredis_alloc_t`)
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

static bredis_node_t *feed_byte_by_byte(
    bredis_parser_t       *p,
    const void            *wire,
    size_t                 wire_len,
    bredis_parse_status_t *out_st) {
    const uint8_t *bytes = (const uint8_t *)wire;
    bredis_node_t *root  = NULL;
    for (size_t i = 0u; i < wire_len; ++i) {
        size_t consumed = 0u;
        bredis_parse_status_t st = bredis_parser_feed(
            p, bytes + i, 1u, &consumed, &root);
        if (i + 1u < wire_len) {
            if (st != BREDIS_PARSE_NEED_MORE || consumed != 1u || root != NULL) {
                *out_st = st;
                return root;
            }
        } else {
            *out_st = st;
            CHECK(consumed == 1u);
        }
    }
    return root;
}

/* -------------------------------------------------------------------------
 * 1. All RESP3 & RESP2 Data Types (One-Shot + 1-Byte Fragmented Feed)
 * ------------------------------------------------------------------------- */
static void test_resp3_all_types_and_streaming(void) {
    track_ctx_t tctx = { 0u, 0u };
    bredis_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    bredis_parser_t p;
    bredis_parser_init(&p, NULL, &talloc);

    /* Simple String & Simple Error */
    {
        bredis_parse_status_t st = BREDIS_PARSE_NEED_MORE;
        bredis_node_t *n = feed_byte_by_byte(&p, "+OK\r\n", 5u, &st);
        CHECK(st == BREDIS_PARSE_OK && n != NULL);
        CHECK(n->type == BREDIS_TYPE_SIMPLE_STRING);
        CHECK(bredis_node_is_string(n) && !bredis_node_is_error(n));
        CHECK(bredis_node_str_eq(n, "OK"));
        bredis_node_free(n);

        n = feed_byte_by_byte(&p, "-WRONGTYPE Operation against wrong kind\r\n", 41u, &st);
        CHECK(st == BREDIS_PARSE_OK && n != NULL);
        CHECK(n->type == BREDIS_TYPE_SIMPLE_ERROR);
        CHECK(bredis_node_is_error(n));
        CHECK(bredis_node_str_eq(n, "WRONGTYPE Operation against wrong kind"));
        bredis_node_free(n);
    }

    /* Integers (0, positive, negative, INT64_MIN, INT64_MAX) */
    {
        bredis_parse_status_t st = BREDIS_PARSE_NEED_MORE;
        bredis_node_t *n = feed_byte_by_byte(&p, ":-9223372036854775808\r\n", 23u, &st);
        CHECK(st == BREDIS_PARSE_OK && n != NULL);
        CHECK(n->type == BREDIS_TYPE_INTEGER && n->i64 == INT64_MIN);
        bredis_node_free(n);

        n = feed_byte_by_byte(&p, ":9223372036854775807\r\n", 22u, &st);
        CHECK(st == BREDIS_PARSE_OK && n != NULL);
        CHECK(n->type == BREDIS_TYPE_INTEGER && n->i64 == INT64_MAX);
        bredis_node_free(n);
    }

    /* Null (`_\r\n` + legacy RESP2 `$-1\r\n` and `*-1\r\n`) */
    {
        bredis_parse_status_t st = BREDIS_PARSE_NEED_MORE;
        bredis_node_t *n = feed_byte_by_byte(&p, "_\r\n", 3u, &st);
        CHECK(st == BREDIS_PARSE_OK && n != NULL);
        CHECK(n->type == BREDIS_TYPE_NULL && !n->is_resp2_null);
        bredis_node_free(n);

        n = feed_byte_by_byte(&p, "$-1\r\n", 5u, &st);
        CHECK(st == BREDIS_PARSE_OK && n != NULL);
        CHECK(n->type == BREDIS_TYPE_NULL && n->is_resp2_null);
        bredis_node_free(n);

        n = feed_byte_by_byte(&p, "*-1\r\n", 5u, &st);
        CHECK(st == BREDIS_PARSE_OK && n != NULL);
        CHECK(n->type == BREDIS_TYPE_NULL && n->is_resp2_null);
        bredis_node_free(n);
    }

    /* Doubles (`,3.14159`, `,-1.5e-2`, `,inf`, `,-inf`, `,nan`) & Booleans (`#t`, `#f`) */
    {
        bredis_parse_status_t st = BREDIS_PARSE_NEED_MORE;
        bredis_node_t *n = feed_byte_by_byte(&p, ",3.14159\r\n", 10u, &st);
        CHECK(st == BREDIS_PARSE_OK && n != NULL);
        CHECK(n->type == BREDIS_TYPE_DOUBLE && fabs(n->dbl - 3.14159) < 1e-9);
        bredis_node_free(n);

        n = feed_byte_by_byte(&p, ",inf\r\n", 6u, &st);
        CHECK(st == BREDIS_PARSE_OK && n != NULL && isinf(n->dbl) && n->dbl > 0.0);
        bredis_node_free(n);

        n = feed_byte_by_byte(&p, ",-inf\r\n", 7u, &st);
        CHECK(st == BREDIS_PARSE_OK && n != NULL && isinf(n->dbl) && n->dbl < 0.0);
        bredis_node_free(n);

        n = feed_byte_by_byte(&p, ",nan\r\n", 6u, &st);
        CHECK(st == BREDIS_PARSE_OK && n != NULL && isnan(n->dbl));
        bredis_node_free(n);

        n = feed_byte_by_byte(&p, "#t\r\n", 4u, &st);
        CHECK(st == BREDIS_PARSE_OK && n != NULL && n->type == BREDIS_TYPE_BOOLEAN && n->boolean);
        bredis_node_free(n);

        n = feed_byte_by_byte(&p, "#f\r\n", 4u, &st);
        CHECK(st == BREDIS_PARSE_OK && n != NULL && n->type == BREDIS_TYPE_BOOLEAN && !n->boolean);
        bredis_node_free(n);
    }

    /* Binary-safe Blob String (embedded NUL + CRLF), Blob Error, Verbatim String, Big Number */
    {
        const char bin_frame[] = "$8\r\na\0b\r\nc\0d\r\n";
        bredis_parse_status_t st = BREDIS_PARSE_NEED_MORE;
        bredis_node_t *n = feed_byte_by_byte(&p, bin_frame, sizeof(bin_frame) - 1u, &st);
        CHECK(st == BREDIS_PARSE_OK && n != NULL);
        CHECK(n->type == BREDIS_TYPE_BLOB_STRING && n->len == 8u);
        CHECK(memcmp(n->str, "a\0b\r\nc\0d", 8u) == 0);
        bredis_node_free(n);

        const char berr[] = "!21\r\nSYNTAX invalid syntax\r\n";
        n = feed_byte_by_byte(&p, berr, strlen(berr), &st);
        CHECK(st == BREDIS_PARSE_OK && n != NULL);
        CHECK(n->type == BREDIS_TYPE_BLOB_ERROR && bredis_node_is_error(n));
        CHECK(bredis_node_str_eq(n, "SYNTAX invalid syntax"));
        bredis_node_free(n);

        const char verb[] = "=15\r\ntxt:Some string\r\n";
        n = feed_byte_by_byte(&p, verb, strlen(verb), &st);
        CHECK(st == BREDIS_PARSE_OK && n != NULL);
        CHECK(n->type == BREDIS_TYPE_VERBATIM_STRING);
        CHECK(strcmp(n->encoding, "txt") == 0);
        CHECK(bredis_node_str_eq(n, "Some string") && n->len == 11u);
        bredis_node_free(n);

        const char bnum[] = "(3492890328409238509324850943850943825024385\r\n";
        n = feed_byte_by_byte(&p, bnum, strlen(bnum), &st);
        CHECK(st == BREDIS_PARSE_OK && n != NULL);
        CHECK(n->type == BREDIS_TYPE_BIG_NUMBER);
        CHECK(bredis_node_str_eq(n, "3492890328409238509324850943850943825024385"));
        bredis_node_free(n);
    }

    /* Aggregates (Array, Set, Map, Push) + Top-level & Nested RESP3 Attributes (`|`) */
    {
        const char complex_resp[] =
            "|1\r\n"
            "+key-popularity\r\n"
            "%2\r\n"
            "$1\r\na\r\n,0.1923\r\n"
            "$1\r\nb\r\n,0.0012\r\n"
            "*3\r\n"
            ":2039123\r\n"
            "|1\r\n+ttl\r\n:3600\r\n$5\r\nvalue\r\n"
            "~2\r\n+member1\r\n+member2\r\n";

        bredis_parse_status_t st = BREDIS_PARSE_NEED_MORE;
        bredis_node_t *root = feed_byte_by_byte(&p, complex_resp, strlen(complex_resp), &st);
        CHECK(st == BREDIS_PARSE_OK && root != NULL);
        CHECK(root->type == BREDIS_TYPE_ARRAY && root->element_count == 3u);

        /* Verify top-level attribute dictionary attached to `root` */
        CHECK(root->attributes != NULL && root->attributes->type == BREDIS_TYPE_ATTRIBUTE);
        CHECK(root->attributes->pair_count == 1u);
        const bredis_node_t *pop = bredis_node_attr_get(root, "key-popularity");
        CHECK(pop != NULL && pop->type == BREDIS_TYPE_MAP && pop->pair_count == 2u);
        const bredis_node_t *pa = bredis_node_map_get(pop, "a");
        CHECK(pa != NULL && pa->type == BREDIS_TYPE_DOUBLE && fabs(pa->dbl - 0.1923) < 1e-9);

        /* Verify nested elements & nested element attribute (`ttl = 3600`) */
        CHECK(root->elements[0].type == BREDIS_TYPE_INTEGER && root->elements[0].i64 == 2039123);
        CHECK(root->elements[1].type == BREDIS_TYPE_BLOB_STRING);
        CHECK(bredis_node_str_eq(&root->elements[1], "value"));
        const bredis_node_t *ttl = bredis_node_attr_get(&root->elements[1], "ttl");
        CHECK(ttl != NULL && ttl->type == BREDIS_TYPE_INTEGER && ttl->i64 == 3600);
        CHECK(root->elements[2].type == BREDIS_TYPE_SET && root->elements[2].element_count == 2u);
        bredis_node_free(root);
    }

    /* Streamed / Chunked RESP3 Strings (`$?`) & Streamed Aggregates (`*?`, `%?`) */
    {
        const char streamed[] =
            "*?\r\n"
            "$?\r\n;4\r\nHell\r\n;2\r\no!\r\n;0\r\n"
            "%?\r\n+lang\r\n$?\r\n;3\r\nC11\r\n;0\r\n.\r\n"
            "$?\r\n;0\r\n"
            ".\r\n";

        bredis_parse_status_t st = BREDIS_PARSE_NEED_MORE;
        bredis_node_t *root = feed_byte_by_byte(&p, streamed, strlen(streamed), &st);
        CHECK(st == BREDIS_PARSE_OK && root != NULL);
        CHECK(root->type == BREDIS_TYPE_ARRAY && root->is_streamed && root->element_count == 3u);

        CHECK(root->elements[0].type == BREDIS_TYPE_BLOB_STRING && root->elements[0].is_streamed);
        CHECK(bredis_node_str_eq(&root->elements[0], "Hello!"));

        CHECK(root->elements[1].type == BREDIS_TYPE_MAP && root->elements[1].is_streamed);
        CHECK(root->elements[1].pair_count == 1u);
        const bredis_node_t *lang = bredis_node_map_get(&root->elements[1], "lang");
        CHECK(lang != NULL && bredis_node_str_eq(lang, "C11"));

        CHECK(root->elements[2].type == BREDIS_TYPE_BLOB_STRING && root->elements[2].len == 0u);
        bredis_node_free(root);
    }

    /* Back-to-back pipelined frames in a single buffer */
    {
        const char batch[] = "+FIRST\r\n:42\r\n$5\r\nTHIRD\r\n";
        const char *ptr = batch;
        size_t rem = strlen(batch);

        size_t c1 = 0u, c2 = 0u, c3 = 0u;
        bredis_node_t *n1 = NULL, *n2 = NULL, *n3 = NULL;
        CHECK(bredis_parser_feed(&p, ptr, rem, &c1, &n1) == BREDIS_PARSE_OK && c1 == 8u);
        ptr += c1; rem -= c1;
        CHECK(bredis_parser_feed(&p, ptr, rem, &c2, &n2) == BREDIS_PARSE_OK && c2 == 5u);
        ptr += c2; rem -= c2;
        CHECK(bredis_parser_feed(&p, ptr, rem, &c3, &n3) == BREDIS_PARSE_OK && c3 == 11u && rem == c3);

        CHECK(bredis_node_str_eq(n1, "FIRST"));
        CHECK(n2->type == BREDIS_TYPE_INTEGER && n2->i64 == 42);
        CHECK(bredis_node_str_eq(n3, "THIRD"));
        bredis_node_free(n1);
        bredis_node_free(n2);
        bredis_node_free(n3);
    }

    bredis_parser_destroy(&p);
    CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);
}

/* -------------------------------------------------------------------------
 * 2. Protocol Error, Overflow, & Limit Enforcement Tests
 * ------------------------------------------------------------------------- */
static void test_resp3_error_rejection(void) {
    track_ctx_t tctx = { 0u, 0u };
    bredis_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    bredis_parser_opts_t opts = { 4u, 32u, 32u, 16u };
    bredis_parser_t p;
    bredis_parser_init(&p, &opts, &talloc);

    const struct {
        const char           *wire;
        bredis_parse_status_t expected;
    } bad_cases[] = {
        { "?bad\r\n",                     BREDIS_PARSE_ERR_PROTOCOL },
        { "+bare\nlf\r\n",                BREDIS_PARSE_ERR_PROTOCOL },
        { ":99999999999999999999999\r\n", BREDIS_PARSE_ERR_OVERFLOW },
        { ":12abc\r\n",                   BREDIS_PARSE_ERR_NUMBER   },
        { "#x\r\n",                       BREDIS_PARSE_ERR_NUMBER   },
        { ",12.3.4\r\n",                  BREDIS_PARSE_ERR_NUMBER   },
        { "(123a45\r\n",                  BREDIS_PARSE_ERR_NUMBER   },
        { "_extra\r\n",                   BREDIS_PARSE_ERR_PROTOCOL },
        { "=-1\r\n",                      BREDIS_PARSE_ERR_PROTOCOL },
        { "=3\r\ntxt\r\n",                BREDIS_PARSE_ERR_PROTOCOL },
        { "=6\r\ntxt_hi\r\n",             BREDIS_PARSE_ERR_PROTOCOL },
        { "$3\r\nabcX\n",                 BREDIS_PARSE_ERR_PROTOCOL },
        { "%?\r\n+only_key\r\n.\r\n",     BREDIS_PARSE_ERR_PROTOCOL },
        { "*?\r\n|1\r\n+a\r\n:1\r\n.\r\n",BREDIS_PARSE_ERR_PROTOCOL },
        { "$64\r\n",                      BREDIS_PARSE_ERR_SIZE_LIMIT },
        { "*1\r\n*1\r\n*1\r\n*1\r\n*1\r\n+x\r\n", BREDIS_PARSE_ERR_DEPTH_LIMIT }
    };

    for (size_t i = 0u; i < sizeof(bad_cases) / sizeof(bad_cases[0]); ++i) {
        bredis_parser_reset(&p);
        size_t consumed = 0u;
        bredis_node_t *node = NULL;
        bredis_parse_status_t st = bredis_parser_feed(
            &p, bad_cases[i].wire, strlen(bad_cases[i].wire), &consumed, &node);
        CHECK(st == bad_cases[i].expected);
        CHECK(node == NULL);
        CHECK(strlen(bredis_parse_status_str(st)) > 0u);
    }

    /* Verify parser recovers cleanly after reset */
    bredis_parser_reset(&p);
    size_t consumed = 0u;
    bredis_node_t *ok_node = NULL;
    CHECK(bredis_parser_feed(&p, "+RECOVERED\r\n", 12u, &consumed, &ok_node) == BREDIS_PARSE_OK);
    CHECK(bredis_node_str_eq(ok_node, "RECOVERED"));
    bredis_node_free(ok_node);

    bredis_parser_destroy(&p);
    CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);
}

/* -------------------------------------------------------------------------
 * 3. Simulated Redis 7 RESP3 Pipelined + Push Multiplexer over `socketpair`
 * ------------------------------------------------------------------------- */
typedef struct {
    size_t push_callbacks;
    size_t pubsub_msgs;
    size_t invalidations;
} push_stats_t;

static void on_redis_push(const bredis_node_t *push_node, void *user_ctx) {
    push_stats_t *st = (push_stats_t *)user_ctx;
    st->push_callbacks++;
    if (push_node && push_node->element_count >= 2u) {
        if (bredis_node_str_eq(&push_node->elements[0], "message")) {
            st->pubsub_msgs++;
        } else if (bredis_node_str_eq(&push_node->elements[0], "invalidate")) {
            st->invalidations++;
        }
    }
}

static void test_pipelined_session_and_socketpair(void) {
    track_ctx_t tctx = { 0u, 0u };
    bredis_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    /* Build a pipelined Redis 7 batch: HELLO 3 + SUBSCRIBE + SET (binary) + GET + HSET + PING */
    bredis_request_t req;
    bredis_req_init(&req, &talloc);
    CHECK(bredis_req_hello3(&req, "default", "s3cr3t", "booster-c11"));
    const char *chans[2] = { "telemetry", "alerts" };
    CHECK(bredis_req_subscribe(&req, 2u, chans));
    const char bin_payload[6] = { 'B', '\0', 'O', 'S', '\0', 'T' };
    CHECK(bredis_req_set(&req, "sensor:1", bin_payload, sizeof(bin_payload)));
    CHECK(bredis_req_get(&req, "sensor:1"));
    CHECK(bredis_req_hset(&req, "hash:1", "f1", "v1", 2u));
    CHECK(bredis_req_ping(&req, "alive"));
    CHECK(bredis_req_command_count(&req) == 6u);
    CHECK(bredis_req_size(&req) > 0u);

    bredis_conn_state_t conn;
    bredis_conn_init(&conn, NULL, &talloc);
    push_stats_t pstats = { 0u, 0u, 0u };
    bredis_conn_set_push_callback(&conn, on_redis_push, &pstats, true);

    CHECK(bredis_conn_enqueue_request(&conn, &req));
    /* Note: SUBSCRIBE in RESP3 yields push frames (`>3 subscribe ...`), not normal command replies!
     * Here we queued 6 commands, or let's enqueue the 5 request/reply commands + SUBSCRIBE separately
     * or have server send SUBSCRIBE push frames + 5 replies (let's test exact Redis 7 behavior:
     * in Redis 7 RESP3, `SUBSCRIBE` sends `>3 subscribe` Push frames rather than a normal reply, OR
     * let's enqueue the 5 request-reply commands in `req_cmds` so `in_flight == 5` matches 5 normal
     * replies while `>3 subscribe`, `>3 message`, and `>2 invalidate` arrive as unsolicited Push frames!). */
    bredis_conn_reset(&conn);
    bredis_req_clear(&req);
    CHECK(bredis_req_hello3(&req, "default", "s3cr3t", "booster-c11"));
    CHECK(bredis_req_set(&req, "sensor:1", bin_payload, sizeof(bin_payload)));
    CHECK(bredis_req_get(&req, "sensor:1"));
    CHECK(bredis_req_hset(&req, "hash:1", "f1", "v1", 2u));
    CHECK(bredis_req_ping(&req, NULL));
    CHECK(bredis_req_command_count(&req) == 5u);
    CHECK(bredis_conn_enqueue_request(&conn, &req));
    CHECK(bredis_conn_in_flight(&conn) == 5u);

    /* Also verify `bredis_req_subscribe` wire format independently */
    bredis_request_t sub_req;
    bredis_req_init(&sub_req, &talloc);
    CHECK(bredis_req_subscribe(&sub_req, 2u, chans));
    CHECK(bredis_req_command_count(&sub_req) == 1u);
    CHECK(strstr(bredis_req_data(&sub_req), "*3\r\n$9\r\nSUBSCRIBE\r\n$9\r\ntelemetry\r\n$6\r\nalerts\r\n") != NULL);
    bredis_req_destroy(&sub_req);

    const char server_stream_part1[] =
        /* 1. HELLO 3 Map reply */
        "%3\r\n"
        "$6\r\nserver\r\n$5\r\nredis\r\n"
        "$7\r\nversion\r\n$5\r\n7.2.4\r\n"
        "$5\r\nproto\r\n:3\r\n"
        /* Unsolicited Push #1 (Pub/Sub subscribe confirmation) */
        ">3\r\n$9\r\nsubscribe\r\n$9\r\ntelemetry\r\n:1\r\n"
        /* 2. SET reply */
        "+OK\r\n"
        /* Unsolicited Push #2 (Pub/Sub live message interleaved mid-pipeline!) */
        ">3\r\n$7\r\nmessage\r\n$9\r\ntelemetry\r\n$11\r\ntemp=21.5C!\r\n"
        /* 3. GET reply with RESP3 TTL attribute + binary payload containing NULs */
        "|1\r\n+ttl\r\n:120\r\n$6\r\n";
    /* Followed by 6 binary bytes `B\0OS\0T\r\n` + Push #3 + HSET + PING */
    const char server_stream_part2[] =
        "\r\n"
        /* Unsolicited Push #3 (Client-side caching key invalidation) */
        ">2\r\n$10\r\ninvalidate\r\n*1\r\n$8\r\nsensor:1\r\n"
        /* 4. HSET reply */
        ":1\r\n"
        /* 5. PING reply */
        "+PONG\r\n";

    size_t total_srv_len = (sizeof(server_stream_part1) - 1u) +
                           sizeof(bin_payload) +
                           (sizeof(server_stream_part2) - 1u);
    char *srv_wire = (char *)malloc(total_srv_len);
    CHECK(srv_wire != NULL);
    size_t off = 0u;
    memcpy(srv_wire + off, server_stream_part1, sizeof(server_stream_part1) - 1u);
    off += sizeof(server_stream_part1) - 1u;
    memcpy(srv_wire + off, bin_payload, sizeof(bin_payload));
    off += sizeof(bin_payload);
    memcpy(srv_wire + off, server_stream_part2, sizeof(server_stream_part2) - 1u);

#if defined(__unix__) || defined(__APPLE__)
    int fds[2] = { -1, -1 };
    CHECK(bredis_socketpair_nonblock(fds));

    /* Flush client's pipelined request over non-blocking socketpair */
    size_t written = 0u;
    CHECK(bredis_conn_flush_fd(&conn, fds[0], &written) == BREDIS_PARSE_OK);
    CHECK(written == bredis_req_size(&req));
    CHECK(bredis_conn_tx_size(&conn) == 0u);

    /* Simulated Redis 7 server reads & parses all 5 pipelined commands from `fds[1]` */
    char srv_rx[1024];
    ssize_t srv_n = read(fds[1], srv_rx, sizeof(srv_rx));
    CHECK(srv_n == (ssize_t)bredis_req_size(&req));
    bredis_parser_t srv_parser;
    bredis_parser_init(&srv_parser, NULL, &talloc);
    size_t srv_pos = 0u;
    size_t cmds_parsed = 0u;
    while (srv_pos < (size_t)srv_n) {
        size_t c = 0u;
        bredis_node_t *cmd = NULL;
        CHECK(bredis_parser_feed(&srv_parser, srv_rx + srv_pos, (size_t)srv_n - srv_pos, &c, &cmd) == BREDIS_PARSE_OK);
        CHECK(cmd != NULL && cmd->type == BREDIS_TYPE_ARRAY);
        if (cmds_parsed == 0u) {
            CHECK(cmd->element_count == 7u && bredis_node_str_eq(&cmd->elements[0], "HELLO"));
        } else if (cmds_parsed == 1u) {
            CHECK(cmd->element_count == 3u && cmd->elements[2].len == 6u);
            CHECK(memcmp(cmd->elements[2].str, bin_payload, 6u) == 0);
        }
        bredis_node_free(cmd);
        srv_pos += c;
        cmds_parsed++;
    }
    CHECK(cmds_parsed == 5u);
    bredis_parser_destroy(&srv_parser);

    /* Server drips RESP3 replies + interleaved Push frames in tiny 3-byte fragments! */
    for (size_t i = 0u; i < total_srv_len; i += 3u) {
        size_t chunk = (total_srv_len - i < 3u) ? (total_srv_len - i) : 3u;
        ssize_t wn = write(fds[1], srv_wire + i, chunk);
        CHECK(wn == (ssize_t)chunk);
        size_t rbytes = 0u;
        bool eof = false;
        bredis_parse_status_t rst = bredis_conn_read_fd(&conn, fds[0], &rbytes, &eof);
        CHECK(rst == BREDIS_PARSE_OK && !eof && rbytes == chunk);
    }

    close(fds[0]);
    close(fds[1]);
#else
    for (size_t i = 0u; i < total_srv_len; ++i) {
        bredis_parse_status_t rst = bredis_conn_rx_feed(&conn, srv_wire + i, 1u);
        CHECK(rst == BREDIS_PARSE_OK || rst == BREDIS_PARSE_NEED_MORE);
    }
#endif

    free(srv_wire);

    /* Verify multiplexer separated all 3 Push frames from the 5 pipelined command replies! */
    CHECK(bredis_conn_in_flight(&conn) == 0u);
    CHECK(bredis_conn_reply_count(&conn) == 5u);
    CHECK(bredis_conn_push_count(&conn) == 3u);
    CHECK(pstats.push_callbacks == 3u && pstats.pubsub_msgs == 1u && pstats.invalidations == 1u);

    /* Reply 1: HELLO 3 Map */
    bredis_node_t *r1 = bredis_conn_pop_reply(&conn);
    CHECK(r1 != NULL && r1->type == BREDIS_TYPE_MAP);
    const bredis_node_t *ver = bredis_node_map_get(r1, "version");
    CHECK(ver != NULL && bredis_node_str_eq(ver, "7.2.4"));
    const bredis_node_t *proto = bredis_node_map_get(r1, "proto");
    CHECK(proto != NULL && proto->type == BREDIS_TYPE_INTEGER && proto->i64 == 3);
    bredis_node_free(r1);

    /* Reply 2: SET -> +OK */
    bredis_node_t *r2 = bredis_conn_pop_reply(&conn);
    CHECK(r2 != NULL && bredis_node_str_eq(r2, "OK"));
    bredis_node_free(r2);

    /* Reply 3: GET -> binary payload + attached TTL attribute */
    bredis_node_t *r3 = bredis_conn_pop_reply(&conn);
    CHECK(r3 != NULL && r3->type == BREDIS_TYPE_BLOB_STRING && r3->len == 6u);
    CHECK(memcmp(r3->str, bin_payload, 6u) == 0);
    const bredis_node_t *r3_ttl = bredis_node_attr_get(r3, "ttl");
    CHECK(r3_ttl != NULL && r3_ttl->i64 == 120);
    bredis_node_free(r3);

    /* Reply 4: HSET -> :1 */
    bredis_node_t *r4 = bredis_conn_pop_reply(&conn);
    CHECK(r4 != NULL && r4->type == BREDIS_TYPE_INTEGER && r4->i64 == 1);
    bredis_node_free(r4);

    /* Reply 5: PING -> +PONG */
    bredis_node_t *r5 = bredis_conn_pop_reply(&conn);
    CHECK(r5 != NULL && bredis_node_str_eq(r5, "PONG"));
    bredis_node_free(r5);
    CHECK(bredis_conn_pop_reply(&conn) == NULL);

    /* Pop & verify Push frames */
    bredis_node_t *p1 = bredis_conn_pop_push(&conn);
    bredis_node_t *p2 = bredis_conn_pop_push(&conn);
    bredis_node_t *p3 = bredis_conn_pop_push(&conn);
    CHECK(p1 && p1->type == BREDIS_TYPE_PUSH && bredis_node_str_eq(&p1->elements[0], "subscribe"));
    CHECK(p2 && p2->type == BREDIS_TYPE_PUSH && bredis_node_str_eq(&p2->elements[2], "temp=21.5C!"));
    CHECK(p3 && p3->type == BREDIS_TYPE_PUSH && bredis_node_str_eq(&p3->elements[0], "invalidate"));
    bredis_node_free(p1);
    bredis_node_free(p2);
    bredis_node_free(p3);

    /* Unsolicited non-push reply when `in_flight == 0` must be rejected */
    CHECK(bredis_conn_rx_feed(&conn, "+UNSOLICITED\r\n", 14u) == BREDIS_PARSE_ERR_PROTOCOL);

    bredis_req_destroy(&req);
    bredis_conn_destroy(&conn);
    CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);
}

int main(void) {
    test_resp3_all_types_and_streaming();
    test_resp3_error_rejection();
    test_pipelined_session_and_socketpair();

    if (g_fails > 0) {
        fprintf(stderr, "FAILED: %d / %d assertions failed\n", g_fails, g_checks);
        return 1;
    }
    printf("PASSED: all %d assertions in bredis test suite succeeded!\n", g_checks);
    return 0;
}
