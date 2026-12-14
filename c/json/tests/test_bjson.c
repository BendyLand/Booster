#ifndef _POSIX_C_SOURCE
#  define _POSIX_C_SOURCE 200809L
#endif

#ifdef USE_SINGLE_HEADER
#  define BJSON_HEADER_ONLY
#  include "bjson.h"
#else
#  include "bjson.h"
#endif

#include <limits.h>
#include <math.h>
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
 * Tracking Upstream Allocator (`booster_alloc_t` / `bjson_alloc_t`)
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

/* -------------------------------------------------------------------------
 * 1. Monotonic Arena (Zero-Malloc Stack Buffer + Heap Spill) & 8-Kind DOM
 * ------------------------------------------------------------------------- */
static void test_arena_and_dom(void) {
    track_ctx_t tctx = { 0, 0, 0 };
    bjson_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    /* A. Stack-backed monotonic arena: zero upstream heap calls for medium DOM! */
    unsigned char stack_buf[4096];
    bjson_arena_t arena;
    bjson_arena_init(&arena, stack_buf, sizeof(stack_buf), &talloc);

    bjson_value_t doc;
    bjson_error_t err;
    CHECK(bjson_parse("{\"service\":\"booster\",\"ok\":true,\"items\":[1,2,3]}",
                      NULL, bjson_arena_alloc(&arena), &doc, &err));
    CHECK(tctx.total_allocs == 0); /* 100% allocated inside `stack_buf`! */
    CHECK(strcmp(bjson_get_string(bjson_obj_get(&doc, "service"), NULL), "booster") == 0);
    CHECK(bjson_get_bool(bjson_obj_get(&doc, "ok"), false) == true);
    CHECK(bjson_arr_size(bjson_obj_get(&doc, "items")) == 3u);

    /* Spill past 4KB stack buffer into geometric upstream chunks, then O(1) reset */
    bjson_value_t *big_arr = bjson_obj_set_slot(&doc, "big");
    bjson_set_array(big_arr, 200);
    for (int i = 0; i < 200; ++i) {
        CHECK(bjson_arr_push_str(big_arr, "long_string_exceeding_15_byte_sso_capacity_for_arena_spill"));
    }
    CHECK(tctx.total_allocs > 0 && tctx.active_blocks > 0);
    bjson_arena_destroy(&arena);
    CHECK(tctx.active_blocks == 0 && tctx.active_bytes == 0);

    /* B. Direct tracking-allocator DOM: large object hash index, erase, deep copy, equality */
    tctx.total_allocs = 0;
    bjson_value_t root;
    bjson_value_init(&root, &talloc);
    bjson_set_object(&root, 0);

    /* Insert 40 keys to trigger hash table indexing (>= 8 entries) while preserving order */
    for (int i = 0; i < 40; ++i) {
        char kbuf[32];
        (void)snprintf(kbuf, sizeof(kbuf), "field_%02d", i);
        CHECK(bjson_obj_set_int64(&root, kbuf, (int64_t)i * 10));
    }
    CHECK(bjson_obj_size(&root) == 40u);
    for (int i = 0; i < 40; ++i) {
        char kbuf[32];
        (void)snprintf(kbuf, sizeof(kbuf), "field_%02d", i);
        const bjson_kv_t *kv = bjson_obj_at(&root, (size_t)i);
        CHECK(kv != NULL && strcmp(bjson_str_cstr(&kv->key), kbuf) == 0);
        CHECK(bjson_get_int64(bjson_obj_get(&root, kbuf), -1) == (int64_t)i * 10);
    }

    /* Erase several keys and re-verify lookup + insertion order */
    CHECK(bjson_obj_erase(&root, "field_00"));
    CHECK(bjson_obj_erase(&root, "field_19"));
    CHECK(bjson_obj_erase(&root, "field_39"));
    CHECK(!bjson_obj_erase(&root, "field_19"));
    CHECK(bjson_obj_size(&root) == 37u);
    CHECK(!bjson_obj_contains(&root, "field_19"));
    CHECK(bjson_get_int64(bjson_obj_get(&root, "field_20"), -1) == 200);

    /* Cross-integer equality (`int64(42) == uint64(42)`) & lossless conversions */
    bjson_value_t vi, vu, vd;
    bjson_value_init(&vi, &talloc);
    bjson_value_init(&vu, &talloc);
    bjson_value_init(&vd, &talloc);
    bjson_set_int64(&vi, 42);
    bjson_set_uint64(&vu, 42ULL);
    bjson_set_double(&vd, 42.5);
    CHECK(bjson_value_equal(&vi, &vu));
    int64_t out_i = 0;
    uint64_t out_u = 0;
    double out_d = 0.0;
    CHECK(bjson_try_to_uint64(&vi, &out_u) && out_u == 42ULL);
    CHECK(!bjson_try_to_int64(&vd, &out_i)); /* Fractional double rejected for lossless int64! */
    CHECK(bjson_try_to_double(&vu, &out_d) && out_d == 42.0);

    /* Deep copy & structural equality */
    bjson_value_t copy;
    CHECK(bjson_value_copy(&copy, &root, &talloc));
    CHECK(bjson_value_equal(&copy, &root));
    CHECK(bjson_obj_set_str(&copy, "extra", "mutated"));
    CHECK(!bjson_value_equal(&copy, &root));

    bjson_value_destroy(&vd);
    bjson_value_destroy(&vu);
    bjson_value_destroy(&vi);
    bjson_value_destroy(&copy);
    bjson_value_destroy(&root);
    CHECK(tctx.active_blocks == 0 && tctx.active_bytes == 0);
}

/* -------------------------------------------------------------------------
 * 2. Chunked Push `stream_parser`, Pull `pull_parser`, Surrogates, & RFC 8259
 * ------------------------------------------------------------------------- */
static void test_streaming_push_and_pull_parsers(void) {
    /* Rich payload covering all 8 kinds, UTF-16 surrogate pair rocket emoji 🚀 (\uD83D\uDE80),
     * embedded \u0000 NUL byte, multi-byte UTF-8, INT64_MIN, UINT64_MAX, scientific float, empty containers */
    const char *payload =
        "{\n"
        "  \"null_v\": null,\n"
        "  \"bool_t\": true,\n"
        "  \"bool_f\": false,\n"
        "  \"i64_min\": -9223372036854775808,\n"
        "  \"i64_max\": 9223372036854775807,\n"
        "  \"u64_big\": 9223372036854775808,\n"
        "  \"u64_max\": 18446744073709551615,\n"
        "  \"float_v\": -1.25e-4,\n"
        "  \"emoji\": \"launch \\uD83D\\uDE80 caf\\u00e9 日本語\",\n"
        "  \"bin_nul\": \"a\\u0000b\",\n"
        "  \"empty_a\": [],\n"
        "  \"empty_o\": {},\n"
        "  \"nested\": [1, {\"k\": [true, false, null]}]\n"
        "}\n";
    const size_t plen = strlen(payload);

    bjson_error_t err;
    bjson_value_t expected;
    CHECK(bjson_parse_n(payload, plen, NULL, NULL, &expected, &err));

    /* Verify exact parsed types & values */
    CHECK(bjson_is_null(bjson_obj_get(&expected, "null_v")));
    CHECK(bjson_get_bool(bjson_obj_get(&expected, "bool_t"), false) == true);
    CHECK(bjson_get_bool(bjson_obj_get(&expected, "bool_f"), true) == false);

    const bjson_value_t *vmin = bjson_obj_get(&expected, "i64_min");
    CHECK(bjson_is_int64(vmin) && vmin->as.i64 == INT64_MIN);

    const bjson_value_t *vubig = bjson_obj_get(&expected, "u64_big");
    CHECK(bjson_is_uint64(vubig) && vubig->as.u64 == 9223372036854775808ULL);

    const bjson_value_t *vumax = bjson_obj_get(&expected, "u64_max");
    CHECK(bjson_is_uint64(vumax) && vumax->as.u64 == UINT64_MAX);

    const bjson_value_t *vf = bjson_obj_get(&expected, "float_v");
    CHECK(bjson_is_double(vf) && fabs(vf->as.f64 - (-1.25e-4)) < 1e-15);

    /* Rocket emoji \uD83D\uDE80 == F0 9F 9A 80 in UTF-8, \u00e9 == C3 A9 */
    const char *em = bjson_get_string(bjson_obj_get(&expected, "emoji"), NULL);
    CHECK(em != NULL && strcmp(em, "launch \xF0\x9F\x9A\x80 caf\xC3\xA9 日本語") == 0);

    /* Embedded NUL byte preserved with exact length 3! */
    size_t bin_len = 0;
    const char *bin_s = bjson_get_string(bjson_obj_get(&expected, "bin_nul"), &bin_len);
    CHECK(bin_s != NULL && bin_len == 3u && memcmp(bin_s, "a\0b", 3u) == 0);

    /* Feed `bjson_stream_parser_t` in chunk sizes 1 byte, 2 bytes, 5 bytes, and 17 bytes! */
    const size_t chunk_sizes[4] = { 1u, 2u, 5u, 17u };
    bjson_stream_parser_t sp;
    CHECK(bjson_stream_parser_init(&sp, NULL, NULL, NULL));

    for (size_t cs_i = 0; cs_i < 4; ++cs_i) {
        size_t csz = chunk_sizes[cs_i];
        size_t off = 0;
        while (off < plen) {
            size_t step = (plen - off < csz) ? (plen - off) : csz;
            CHECK(bjson_stream_parser_write(&sp, payload + off, step, &err));
            off += step;
        }
        CHECK(bjson_stream_parser_finish(&sp, &err));
        CHECK(bjson_stream_parser_done(&sp));

        bjson_value_t streamed;
        CHECK(bjson_stream_parser_release(&sp, &streamed));
        CHECK(bjson_value_equal(&streamed, &expected));
        bjson_value_destroy(&streamed);
    }

    /* Concatenated / NDJSON multi-document stream via `write_some` */
    const char *ndjson = "{\"id\":10}{\"id\":20}[30,40]";
    size_t rem = strlen(ndjson);
    const char *cur = ndjson;

    size_t c1 = bjson_stream_parser_write_some(&sp, cur, rem, &err);
    CHECK(c1 > 0 && bjson_stream_parser_done(&sp));
    bjson_value_t d1;
    CHECK(bjson_stream_parser_release(&sp, &d1));
    CHECK(bjson_get_int64(bjson_obj_get(&d1, "id"), 0) == 10);
    bjson_value_destroy(&d1);
    cur += c1; rem -= c1;

    size_t c2 = bjson_stream_parser_write_some(&sp, cur, rem, &err);
    CHECK(c2 > 0 && bjson_stream_parser_done(&sp));
    bjson_value_t d2;
    CHECK(bjson_stream_parser_release(&sp, &d2));
    CHECK(bjson_get_int64(bjson_obj_get(&d2, "id"), 0) == 20);
    bjson_value_destroy(&d2);
    cur += c2; rem -= c2;

    size_t c3 = bjson_stream_parser_write_some(&sp, cur, rem, &err);
    CHECK(c3 == rem && bjson_stream_parser_done(&sp));
    bjson_value_t d3;
    CHECK(bjson_stream_parser_release(&sp, &d3));
    CHECK(bjson_arr_size(&d3) == 2u && bjson_get_int64(bjson_arr_get(&d3, 1), 0) == 40);
    bjson_value_destroy(&d3);

    bjson_stream_parser_destroy(&sp);

    /* Zero-DOM Pull Event Parser (`bjson_pull_parser_t`) fed 2 bytes at a time */
    const char *pull_src = "{\"x\":[42,true]}";
    bjson_pull_parser_t pp;
    CHECK(bjson_pull_init(&pp, NULL, NULL));
    bjson_event_type_t seen_events[16];
    size_t ev_cnt = 0;
    for (size_t off = 0; off <= strlen(pull_src); off += 2u) {
        size_t rem_b = strlen(pull_src) > off ? strlen(pull_src) - off : 0;
        size_t take  = rem_b > 2u ? 2u : rem_b;
        bjson_pull_feed(&pp, pull_src + off, take);
        if (take == rem_b) bjson_pull_set_eof(&pp);
        for (;;) {
            bjson_event_t ev;
            bjson_event_type_t et = bjson_pull_next(&pp, &ev, &err);
            if (et == BJSON_EV_NEED_MORE) break;
            CHECK(et != BJSON_EV_ERROR);
            seen_events[ev_cnt++] = et;
            if (et == BJSON_EV_DONE || et == BJSON_EV_ERROR) break;
        }
        if (ev_cnt > 0 && seen_events[ev_cnt - 1u] == BJSON_EV_DONE) break;
    }
    /* OBJECT_BEGIN, KEY("x"), ARRAY_BEGIN, INT64(42), BOOL(true), ARRAY_END, OBJECT_END, DONE */
    CHECK(ev_cnt == 8u);
    CHECK(seen_events[0] == BJSON_EV_OBJECT_BEGIN);
    CHECK(seen_events[1] == BJSON_EV_KEY);
    CHECK(seen_events[2] == BJSON_EV_ARRAY_BEGIN);
    CHECK(seen_events[3] == BJSON_EV_INT64);
    CHECK(seen_events[4] == BJSON_EV_BOOL);
    CHECK(seen_events[5] == BJSON_EV_ARRAY_END);
    CHECK(seen_events[6] == BJSON_EV_OBJECT_END);
    CHECK(seen_events[7] == BJSON_EV_DONE);
    bjson_pull_destroy(&pp);

    /* Comments & trailing commas extension (`bjson_parse_opts_t`) fed 1 byte at a time! */
    bjson_parse_opts_t ext_opts = { 64u, true, true, false };
    const char *jsonc =
        "// leading comment\n"
        "{ /* block\ncomment */ \"arr\": [1, 2, /* trailing */ ], \"k\": \"v\", } // trailing comment";
    bjson_stream_parser_t sp_ext;
    CHECK(bjson_stream_parser_init(&sp_ext, &ext_opts, NULL, NULL));
    for (size_t i = 0; i < strlen(jsonc); ++i) {
        CHECK(bjson_stream_parser_write(&sp_ext, jsonc + i, 1u, &err));
    }
    CHECK(bjson_stream_parser_finish(&sp_ext, &err));
    bjson_value_t ext_val;
    CHECK(bjson_stream_parser_release(&sp_ext, &ext_val));
    CHECK(bjson_arr_size(bjson_obj_get(&ext_val, "arr")) == 2u);
    bjson_value_destroy(&ext_val);
    bjson_stream_parser_destroy(&sp_ext);

    /* Strict RFC 8259 Negative / Error Cases */
    bjson_value_t bad;
    CHECK(!bjson_parse("01", NULL, NULL, &bad, &err) && err.code == BJSON_ERR_INVALID_NUMBER);
    CHECK(!bjson_parse("1.", NULL, NULL, &bad, &err) && err.code == BJSON_ERR_INVALID_NUMBER);
    CHECK(!bjson_parse("-", NULL, NULL, &bad, &err)  && err.code == BJSON_ERR_INVALID_NUMBER);
    CHECK(!bjson_parse("\"\x07\"", NULL, NULL, &bad, &err) && err.code == BJSON_ERR_SYNTAX);
    CHECK(!bjson_parse("\"\\uD800\"", NULL, NULL, &bad, &err) && err.code == BJSON_ERR_INVALID_ESCAPE);
    CHECK(!bjson_parse("\"\\uD800x\"", NULL, NULL, &bad, &err) && err.code == BJSON_ERR_INVALID_ESCAPE);
    CHECK(!bjson_parse("\"\\uDC00\"", NULL, NULL, &bad, &err) && err.code == BJSON_ERR_INVALID_ESCAPE);
    CHECK(!bjson_parse("\"\xFF\"", NULL, NULL, &bad, &err) && err.code == BJSON_ERR_INVALID_UTF8);
    CHECK(!bjson_parse("[1, 2,]", NULL, NULL, &bad, &err) && err.code == BJSON_ERR_SYNTAX);
    CHECK(!bjson_parse("{\"a\":1} trailing", NULL, NULL, &bad, &err) && err.code == BJSON_ERR_TRAILING_DATA);

    bjson_parse_opts_t shallow = { 3u, false, false, false };
    CHECK(!bjson_parse("[[[[1]]]]", &shallow, NULL, &bad, &err) && err.code == BJSON_ERR_MAX_DEPTH);

    bjson_value_destroy(&expected);
}

/* -------------------------------------------------------------------------
 * 3. Compact & Pretty Streaming `serializer` (1-Byte Pull Buffer Torture Test)
 * ------------------------------------------------------------------------- */
static void test_streaming_serializer_and_file_io(void) {
    bjson_error_t err;
    bjson_value_t doc;
    const char *src =
        "{\"name\":\"bjson\\n\\\"quoted\\\"\\t\\u0001\",\"nums\":[-42,18446744073709551615,3.5,10.0],"
        "\"empty_a\":[],\"empty_o\":{},\"sub\":{\"ok\":true}}";
    CHECK(bjson_parse(src, NULL, NULL, &doc, &err));

    for (int mode = 0; mode < 2; ++mode) {
        bjson_ser_opts_t sopts = { mode == 1, 2u, ' ' };
        size_t full_len = 0;
        char *full_str = bjson_serialize(&doc, &sopts, NULL, &full_len, &err);
        CHECK(full_str != NULL && full_len > 0);
        if (mode == 1) {
            CHECK(strstr(full_str, "{\n  \"name\": ") != NULL);
            CHECK(strstr(full_str, "\"empty_a\": []") != NULL);
            CHECK(strstr(full_str, "\"empty_o\": {}") != NULL);
        }

        /* Pull 1 single byte at a time via `bjson_serializer_read` and compare! */
        bjson_serializer_t ser;
        CHECK(bjson_serializer_init(&ser, &doc, &sopts, NULL));
        char *pulled = (char *)malloc(full_len + 16u);
        CHECK(pulled != NULL);
        size_t p_off = 0;
        while (!bjson_serializer_done(&ser)) {
            size_t got = 0;
            CHECK(bjson_serializer_read(&ser, pulled + p_off, 1u, &got, &err));
            p_off += got;
        }
        pulled[p_off] = '\0';
        CHECK(p_off == full_len && memcmp(pulled, full_str, full_len) == 0);

        /* Round-trip parse serialized JSON back and verify `bjson_value_equal`! */
        bjson_value_t rt;
        CHECK(bjson_parse_n(pulled, p_off, NULL, NULL, &rt, &err));
        CHECK(bjson_value_equal(&rt, &doc));
        bjson_value_destroy(&rt);

        free(pulled);
        bjson_serializer_destroy(&ser);
        bjson_default_alloc()->free_fn(full_str, full_len + 1u, 1u, NULL);
    }

    /* File streaming round-trip (`bjson_serialize_fp` -> `bjson_parse_file`) */
    char tmp_path[128];
    (void)snprintf(tmp_path, sizeof(tmp_path), "/tmp/bjson_test_%ld.json", (long)getpid());
    FILE *fp = fopen(tmp_path, "wb");
    CHECK(fp != NULL);
    if (fp) {
        bjson_ser_opts_t pretty = { true, 2u, ' ' };
        CHECK(bjson_serialize_fp(&doc, &pretty, fp, &err));
        fclose(fp);
    }
    bjson_value_t from_file;
    CHECK(bjson_parse_file(tmp_path, NULL, NULL, &from_file, &err));
    (void)unlink(tmp_path);
    CHECK(bjson_value_equal(&from_file, &doc));
    bjson_value_destroy(&from_file);

    /* Non-finite NaN rejected per RFC 8259 */
    bjson_value_t nan_val;
    bjson_value_init(&nan_val, NULL);
    bjson_set_double(&nan_val, NAN);
    CHECK(bjson_serialize(&nan_val, NULL, NULL, NULL, &err) == NULL);
    CHECK(err.code == BJSON_ERR_NONFINITE_NUMBER);
    bjson_value_destroy(&nan_val);

    bjson_value_destroy(&doc);
}

/* -------------------------------------------------------------------------
 * 4. RFC 6901 JSON Pointer (`bjson_find_pointer` & `bjson_set_pointer`)
 * ------------------------------------------------------------------------- */
static void test_rfc6901_json_pointer(void) {
    /* Official RFC 6901 Section 5 test document + `~01` escape-order test key */
    const char *rfc_doc_str =
        "{\n"
        "  \"foo\": [\"bar\", \"baz\"],\n"
        "  \"\": 0,\n"
        "  \"a/b\": 1,\n"
        "  \"c%d\": 2,\n"
        "  \"e^f\": 3,\n"
        "  \"g|h\": 4,\n"
        "  \"i\\\\j\": 5,\n"
        "  \"k\\\"l\": 6,\n"
        "  \" \": 7,\n"
        "  \"m~n\": 8,\n"
        "  \"~1\": 99\n"
        "}";

    bjson_error_t err;
    bjson_value_t doc;
    CHECK(bjson_parse(rfc_doc_str, NULL, NULL, &doc, &err));

    CHECK(bjson_find_pointer(&doc, "", &err) == &doc);
    CHECK(bjson_arr_size(bjson_find_pointer(&doc, "/foo", &err)) == 2u);
    CHECK(strcmp(bjson_get_string(bjson_find_pointer(&doc, "/foo/0", &err), NULL), "bar") == 0);
    CHECK(bjson_get_int64(bjson_find_pointer(&doc, "/", &err), -1) == 0);
    CHECK(bjson_get_int64(bjson_find_pointer(&doc, "/a~1b", &err), -1) == 1);
    CHECK(bjson_get_int64(bjson_find_pointer(&doc, "/c%d", &err), -1) == 2);
    CHECK(bjson_get_int64(bjson_find_pointer(&doc, "/e^f", &err), -1) == 3);
    CHECK(bjson_get_int64(bjson_find_pointer(&doc, "/g|h", &err), -1) == 4);
    CHECK(bjson_get_int64(bjson_find_pointer(&doc, "/i\\j", &err), -1) == 5);
    CHECK(bjson_get_int64(bjson_find_pointer(&doc, "/k\"l", &err), -1) == 6);
    CHECK(bjson_get_int64(bjson_find_pointer(&doc, "/ ", &err), -1) == 7);
    CHECK(bjson_get_int64(bjson_find_pointer(&doc, "/m~0n", &err), -1) == 8);
    /* Crucial RFC 6901 ordering rule: `/~01` unescapes to key `"~1"`, NOT `"/"`! */
    CHECK(bjson_get_int64(bjson_find_pointer(&doc, "/~01", &err), -1) == 99);

    /* Invalid pointer syntax & index rejections */
    CHECK(bjson_find_pointer(&doc, "foo", &err) == NULL && err.code == BJSON_ERR_INVALID_POINTER);
    CHECK(bjson_find_pointer(&doc, "/a~2b", &err) == NULL && err.code == BJSON_ERR_INVALID_POINTER);
    CHECK(bjson_find_pointer(&doc, "/m~", &err) == NULL && err.code == BJSON_ERR_INVALID_POINTER);
    CHECK(bjson_find_pointer(&doc, "/foo/01", &err) == NULL && err.code == BJSON_ERR_INVALID_POINTER);
    CHECK(bjson_find_pointer(&doc, "/foo/5", &err) == NULL && err.code == BJSON_ERR_INDEX_OUT_OF_RANGE);
    CHECK(bjson_find_pointer(&doc, "/missing", &err) == NULL && err.code == BJSON_ERR_NOT_FOUND);

    /* `bjson_set_pointer` auto-vivification + `"-"` array append */
    bjson_value_t built;
    bjson_value_init(&built, NULL);
    bjson_value_t *s0 = bjson_set_pointer(&built, "/cluster/nodes/0/host", &err);
    CHECK(s0 != NULL && bjson_set_string(s0, "10.0.0.1"));
    bjson_value_t *s1 = bjson_set_pointer(&built, "/cluster/nodes/-/host", &err);
    CHECK(s1 != NULL && bjson_set_string(s1, "10.0.0.2"));
    bjson_value_t *sp_slash = bjson_set_pointer(&built, "/meta/path~1key", &err);
    CHECK(sp_slash != NULL);
    bjson_set_int64(sp_slash, 777);

    CHECK(strcmp(bjson_get_string(bjson_find_pointer(&built, "/cluster/nodes/0/host", &err), NULL), "10.0.0.1") == 0);
    CHECK(strcmp(bjson_get_string(bjson_find_pointer(&built, "/cluster/nodes/1/host", &err), NULL), "10.0.0.2") == 0);
    CHECK(bjson_get_int64(bjson_obj_get(bjson_obj_get(&built, "meta"), "path/key"), 0) == 777);

    bjson_value_destroy(&built);
    bjson_value_destroy(&doc);
}

int main(void) {
    test_arena_and_dom();
    test_streaming_push_and_pull_parsers();
    test_streaming_serializer_and_file_io();
    test_rfc6901_json_pointer();

    if (g_fails != 0) {
        fprintf(stderr, "FAILED: %d / %d assertions failed.\n", g_fails, g_checks);
        return 1;
    }
    printf("All %d assertions in test_bjson passed!\n", g_checks);
    return 0;
}
