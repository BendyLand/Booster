#ifdef USE_SINGLE_HEADER
#  define BBEAST_HEADER_ONLY
#  include "bbeast.h"
#else
#  include "bbeast.h"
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
 * Tracking Allocator (`booster_alloc_t` / `bbeast_alloc_t`)
 * ------------------------------------------------------------------------- */
typedef struct {
    size_t active_blocks;
    size_t active_bytes;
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

/* -------------------------------------------------------------------------
 * 1. HTTP/1.1 Request/Response Parser, Pipelining, & Chunked TE + Trailers
 * ------------------------------------------------------------------------- */
static void test_http11_parser_and_chunked(void) {
    track_ctx_t tctx = { 0, 0 };
    bbeast_alloc_t talloc = { track_alloc_fn, track_free_fn, &talloc };
    talloc.ctx = &tctx;

    /* A. Serialize POST request & parse 1 byte at a time */
    bbeast_http_msg_t req;
    bbeast_http_msg_init(&req, true, &talloc);
    CHECK(bbeast_http_set_request(&req, "POST", "/v1/telemetry?compact=1", 1));
    CHECK(bbeast_http_set_header(&req, "Host", "api.booster.local"));
    CHECK(bbeast_http_set_header(&req, "Content-Type", "application/json"));
    CHECK(bbeast_http_set_body(&req, "{\"ok\":true}", 11u));

    size_t wire_len = 0;
    char *wire = bbeast_http_serialize_alloc(&req, &talloc, &wire_len);
    CHECK(wire != NULL && wire_len > 0);
    CHECK(strstr(wire, "Content-Length: 11\r\n") != NULL);

    bbeast_http_parser_t rp;
    bbeast_http_parser_init(&rp, true, NULL, &talloc);
    bbeast_err_t err = BBEAST_OK;
    for (size_t i = 0; i < wire_len; ++i) {
        size_t c = bbeast_http_parser_consume(&rp, wire + i, 1u, &err);
        CHECK(c == 1u);
        if (i + 1u < wire_len) CHECK(err == BBEAST_ERR_NEED_MORE);
        else                   CHECK(err == BBEAST_OK && bbeast_http_parser_done(&rp));
    }

    bbeast_http_msg_t parsed_req;
    CHECK(bbeast_http_parser_release(&rp, &parsed_req));
    CHECK(strcmp(parsed_req.method, "POST") == 0);
    CHECK(strcmp(parsed_req.target, "/v1/telemetry?compact=1") == 0);
    CHECK(strcmp(bbeast_http_get_header(&parsed_req, "content-type", NULL), "application/json") == 0);
    CHECK(parsed_req.body_len == 11u && memcmp(parsed_req.body, "{\"ok\":true}", 11u) == 0);
    CHECK(bbeast_http_keep_alive(&parsed_req));

    bbeast_http_msg_destroy(&parsed_req);
    talloc.free_fn(wire, wire_len + 1u, 8u, &tctx);
    bbeast_http_msg_destroy(&req);

    /* B. Chunked Transfer-Encoding with chunk extensions & trailers, fed 1 byte at a time! */
    char chunk_stream[512];
    size_t cs_off = 0;
    const char *resp_hdr =
        "HTTP/1.1 200 OK\r\n"
        "Transfer-Encoding: chunked\r\n"
        "Trailer: X-SHA256\r\n"
        "\r\n"
        "7;ext=alpha\r\n"
        "Booster\r\n";
    memcpy(chunk_stream, resp_hdr, strlen(resp_hdr));
    cs_off += strlen(resp_hdr);

    size_t c2_len = 0;
    CHECK(bbeast_http_encode_chunk(" Chunked!", 9u, chunk_stream + cs_off, sizeof(chunk_stream) - cs_off, &c2_len) == BBEAST_OK);
    cs_off += c2_len;

    bbeast_header_t tr = { (char *)"X-SHA256", 8u, (char *)"deadbeef", 8u };
    size_t cf_len = 0;
    CHECK(bbeast_http_encode_final_chunk(&tr, 1u, chunk_stream + cs_off, sizeof(chunk_stream) - cs_off, &cf_len) == BBEAST_OK);
    cs_off += cf_len;

    bbeast_http_parser_t resp_p;
    bbeast_http_parser_init(&resp_p, false, NULL, &talloc);
    for (size_t i = 0; i < cs_off; ++i) {
        size_t c = bbeast_http_parser_consume(&resp_p, chunk_stream + i, 1u, &err);
        CHECK(c == 1u);
    }
    CHECK(err == BBEAST_OK && bbeast_http_parser_done(&resp_p));
    bbeast_http_msg_t parsed_resp;
    CHECK(bbeast_http_parser_release(&resp_p, &parsed_resp));
    CHECK(parsed_resp.status == 200 && parsed_resp.chunked);
    CHECK(parsed_resp.body_len == 16u && strcmp(parsed_resp.body, "Booster Chunked!") == 0);
    CHECK(strcmp(bbeast_http_get_trailer(&parsed_resp, "x-sha256", NULL), "deadbeef") == 0);
    bbeast_http_msg_destroy(&parsed_resp);

    /* C. HTTP/1.1 Pipelining: two requests back-to-back in a single buffer! */
    const char *pipelined =
        "GET /first HTTP/1.1\r\nHost: h\r\nContent-Length: 3\r\n\r\nONE"
        "GET /second HTTP/1.0\r\nHost: h\r\n\r\n";
    size_t plen = strlen(pipelined);
    bbeast_http_parser_reset(&rp, true);

    size_t c_first = bbeast_http_parser_consume(&rp, pipelined, plen, &err);
    CHECK(err == BBEAST_OK && bbeast_http_parser_done(&rp));
    bbeast_http_msg_t m1, m2;
    CHECK(bbeast_http_parser_release(&rp, &m1));
    CHECK(strcmp(m1.target, "/first") == 0 && strcmp(m1.body, "ONE") == 0 && bbeast_http_keep_alive(&m1));

    size_t c_second = bbeast_http_parser_consume(&rp, pipelined + c_first, plen - c_first, &err);
    CHECK(c_first + c_second == plen && err == BBEAST_OK && bbeast_http_parser_done(&rp));
    CHECK(bbeast_http_parser_release(&rp, &m2));
    CHECK(strcmp(m2.target, "/second") == 0 && !bbeast_http_keep_alive(&m2));
    bbeast_http_msg_destroy(&m1);
    bbeast_http_msg_destroy(&m2);

    /* D. `HEAD` skip_body response & request smuggling rejections */
    bbeast_http_parser_opts_t head_opts = { 0, 0, true };
    bbeast_http_parser_t head_p;
    bbeast_http_parser_init(&head_p, false, &head_opts, &talloc);
    const char *head_resp = "HTTP/1.1 200 OK\r\nContent-Length: 999999\r\n\r\n";
    (void)bbeast_http_parser_consume(&head_p, head_resp, strlen(head_resp), &err);
    CHECK(err == BBEAST_OK && bbeast_http_parser_done(&head_p));
    bbeast_http_parser_destroy(&head_p);

    /* Reject smuggling: Transfer-Encoding + Content-Length simultaneously */
    bbeast_http_parser_reset(&rp, true);
    const char *smuggle =
        "POST / HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\nContent-Length: 4\r\n\r\n0\r\n\r\n";
    (void)bbeast_http_parser_consume(&rp, smuggle, strlen(smuggle), &err);
    CHECK(err == BBEAST_ERR_BAD_CONTENT_LENGTH);

    /* Reject smuggling: space before ':' in header name */
    bbeast_http_parser_reset(&rp, true);
    const char *bad_hdr = "GET / HTTP/1.1\r\nContent-Length : 0\r\n\r\n";
    (void)bbeast_http_parser_consume(&rp, bad_hdr, strlen(bad_hdr), &err);
    CHECK(err == BBEAST_ERR_BAD_HEADER);

    bbeast_http_parser_destroy(&resp_p);
    bbeast_http_parser_destroy(&rp);
    CHECK(tctx.active_blocks == 0 && tctx.active_bytes == 0);
}

/* -------------------------------------------------------------------------
 * 2. RFC 6455 WebSocket Handshake, 7/16/64-Bit Frames, Fragmentation + Ping
 * ------------------------------------------------------------------------- */
static void test_websocket_handshake_and_frames(void) {
    track_ctx_t tctx = { 0, 0 };
    bbeast_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    /* A. Official RFC 6455 Section 1.3 Sec-WebSocket-Accept vector */
    char accept_b64[29];
    CHECK(bbeast_ws_accept_key("dGhlIHNhbXBsZSBub25jZQ==", accept_b64));
    CHECK(strcmp(accept_b64, "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=") == 0);

    /* Full HTTP upgrade request -> response round-trip */
    bbeast_http_msg_t ureq, uresp;
    CHECK(bbeast_ws_build_upgrade_request("chat.example.com", "/realtime", "dGhlIHNhbXBsZSBub25jZQ==", &ureq, &talloc));
    CHECK(bbeast_ws_build_upgrade_response(&ureq, &uresp, &talloc) == BBEAST_OK);
    CHECK(bbeast_ws_validate_upgrade_response(&uresp, "dGhlIHNhbXBsZSBub25jZQ==") == BBEAST_OK);
    CHECK(bbeast_ws_validate_upgrade_response(&uresp, "wrongKey==") == BBEAST_ERR_WS_HANDSHAKE);
    bbeast_http_msg_destroy(&uresp);
    bbeast_http_msg_destroy(&ureq);

    /* B. Fragmented UTF-8 TEXT message (`🚀` 4-byte emoji split across continuation boundary!)
     *    WITH an interleaved `PING` control frame in the middle, all masked client->server,
     *    fed 1 single byte at a time! */
    const uint8_t frag1[] = { 'H', 'i', ' ', 0xF0, 0x9F };       /* First 2 bytes of 🚀 */
    const uint8_t frag2[] = { 0x9A, 0x80, ' ', 'o', 'k', '!' };  /* Last 2 bytes of 🚀  */
    const char   *ping_pl = "hb";

    uint8_t stream[256];
    size_t soff = 0, flen = 0;

    CHECK(bbeast_ws_encode_frame(BBEAST_WS_TEXT, false, true, 0x12345678u,
                                 frag1, sizeof(frag1), stream + soff, sizeof(stream) - soff, &flen) == BBEAST_OK);
    soff += flen;
    /* Interleaved PING frame mid-fragment! */
    CHECK(bbeast_ws_encode_frame(BBEAST_WS_PING, true, true, 0xCAFEBABEu,
                                 ping_pl, 2u, stream + soff, sizeof(stream) - soff, &flen) == BBEAST_OK);
    soff += flen;
    /* Final continuation frame */
    CHECK(bbeast_ws_encode_frame(BBEAST_WS_CONT, true, true, 0x9ABCDEF0u,
                                 frag2, sizeof(frag2), stream + soff, sizeof(stream) - soff, &flen) == BBEAST_OK);
    soff += flen;
    /* Close frame (1000 Normal Closure + "bye") */
    CHECK(bbeast_ws_encode_close(1000u, "bye", true, 0x11223344u,
                                 stream + soff, sizeof(stream) - soff, &flen) == BBEAST_OK);
    soff += flen;

    bbeast_ws_decoder_t sdec;
    bbeast_ws_decoder_init(&sdec, BBEAST_WS_ROLE_SERVER, 0, &talloc);

    int ev_idx = 0;
    for (size_t i = 0; i < soff; ++i) {
        bool has_ev = false;
        bbeast_ws_event_t ev;
        bbeast_err_t err = BBEAST_OK;
        size_t c = bbeast_ws_decode(&sdec, stream + i, 1u, &has_ev, &ev, &err);
        CHECK(c == 1u);
        CHECK(err == BBEAST_OK || err == BBEAST_ERR_NEED_MORE);
        if (has_ev) {
            if (ev_idx == 0) {
                /* Interleaved PING arrives first while TEXT fragment is still open! */
                CHECK(ev.opcode == BBEAST_WS_PING && ev.is_control);
                CHECK(ev.payload_len == 2u && memcmp(ev.payload, "hb", 2u) == 0);
            } else if (ev_idx == 1) {
                /* Reassembled UTF-8 TEXT message */
                CHECK(ev.opcode == BBEAST_WS_TEXT && !ev.is_control);
                CHECK(ev.payload_len == 11u && memcmp(ev.payload, "Hi \xF0\x9F\x9A\x80 ok!", 11u) == 0);
            } else if (ev_idx == 2) {
                /* CLOSE frame: code 1000 + 2-byte big-endian code + "bye" */
                CHECK(ev.opcode == BBEAST_WS_CLOSE && ev.is_control);
                CHECK(ev.close_code == 1000u && ev.payload_len == 5u);
                CHECK(memcmp(ev.payload + 2u, "bye", 3u) == 0);
            }
            ev_idx++;
        }
    }
    CHECK(ev_idx == 3);
    bbeast_ws_decoder_destroy(&sdec);

    /* C. 16-bit (1,000 bytes) and 64-bit (70,000 bytes) binary frames (server->client unmasked) */
    const size_t big_len = 70000u;
    uint8_t *big_payload = (uint8_t *)malloc(big_len);
    size_t enc_cap = bbeast_ws_encoded_size(big_len, false);
    uint8_t *big_frame = (uint8_t *)malloc(enc_cap);
    CHECK(big_payload != NULL && big_frame != NULL);
    for (size_t i = 0; i < big_len; ++i) big_payload[i] = (uint8_t)(i * 29u + 3u);

    size_t big_actual = 0;
    CHECK(bbeast_ws_encode_frame(BBEAST_WS_BINARY, true, false, 0,
                                 big_payload, big_len, big_frame, enc_cap, &big_actual) == BBEAST_OK);
    CHECK(big_actual == enc_cap);

    bbeast_ws_decoder_t cdec;
    bbeast_ws_decoder_init(&cdec, BBEAST_WS_ROLE_CLIENT, 0, &talloc);
    bool got_big = false;
    bbeast_ws_event_t big_ev;
    bbeast_err_t berr = BBEAST_OK;
    size_t bc = bbeast_ws_decode(&cdec, big_frame, big_actual, &got_big, &big_ev, &berr);
    CHECK(bc == big_actual && berr == BBEAST_OK && got_big);
    CHECK(big_ev.opcode == BBEAST_WS_BINARY && big_ev.payload_len == big_len);
    CHECK(memcmp(big_ev.payload, big_payload, big_len) == 0);

    /* Role enforcement: server->client decoder rejects a masked frame! */
    uint8_t bad_masked[16];
    size_t bm_len = 0;
    CHECK(bbeast_ws_encode_frame(BBEAST_WS_BINARY, true, true, 0x1234u, "x", 1u,
                                 bad_masked, sizeof(bad_masked), &bm_len) == BBEAST_OK);
    bool dummy_ev = false;
    (void)bbeast_ws_decode(&cdec, bad_masked, bm_len, &dummy_ev, &big_ev, &berr);
    CHECK(berr == BBEAST_ERR_WS_MASK_FORBIDDEN);

    /* Reserved close code 1005 rejected */
    CHECK(bbeast_ws_encode_close(1005u, NULL, false, 0, bad_masked, sizeof(bad_masked), &bm_len) == BBEAST_ERR_WS_BAD_CLOSE_CODE);

    bbeast_ws_decoder_destroy(&cdec);
    free(big_frame);
    free(big_payload);
    CHECK(tctx.active_blocks == 0 && tctx.active_bytes == 0);
}

int main(void) {
    test_http11_parser_and_chunked();
    test_websocket_handshake_and_frames();

    if (g_fails != 0) {
        fprintf(stderr, "FAILED: %d / %d assertions failed.\n", g_fails, g_checks);
        return 1;
    }
    printf("All %d assertions in test_bbeast passed!\n", g_checks);
    return 0;
}
