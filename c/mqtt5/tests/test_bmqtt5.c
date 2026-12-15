#ifdef USE_SINGLE_HEADER
#  define BMQTT5_HEADER_ONLY
#  include "bmqtt5.h"
#else
#  include "bmqtt5.h"
#endif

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
 * Leak-Tracking Allocator (`booster_alloc_t` / `bmqtt5_alloc_t`)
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
 * 1. Variable Byte Integer & UTF-8 / Binary / String-Pair Primitives
 * ------------------------------------------------------------------------- */
static void test_varint_and_utf8_primitives(void) {
    const struct {
        uint32_t val;
        size_t   expected_len;
    } boundaries[] = {
        { 0u,         1u },
        { 127u,       1u },
        { 128u,       2u },
        { 16383u,     2u },
        { 16384u,     3u },
        { 2097151u,   3u },
        { 2097152u,   4u },
        { 268435455u, 4u }
    };

    for (size_t i = 0u; i < sizeof(boundaries) / sizeof(boundaries[0]); ++i) {
        uint8_t buf[8];
        size_t  w = 0u, c = 0u;
        uint32_t dec = 0u;
        CHECK(bmqtt5_varint_size(boundaries[i].val) == boundaries[i].expected_len);
        CHECK(bmqtt5_varint_encode(boundaries[i].val, buf, sizeof(buf), &w) == BMQTT5_OK);
        CHECK(w == boundaries[i].expected_len);

        /* Truncated buffers must return NEED_MORE */
        for (size_t partial = 0u; partial < w; ++partial) {
            CHECK(bmqtt5_varint_decode(buf, partial, &dec, &c) == BMQTT5_ERR_NEED_MORE);
        }
        CHECK(bmqtt5_varint_decode(buf, w, &dec, &c) == BMQTT5_OK);
        CHECK(dec == boundaries[i].val && c == w);
    }

    /* Overflow (> 268,435,455) */
    uint8_t vbuf[8];
    size_t vw = 0u, vc = 0u;
    uint32_t vout = 0u;
    CHECK(bmqtt5_varint_encode(268435456u, vbuf, sizeof(vbuf), &vw) == BMQTT5_ERR_VARINT_OVERFLOW);

    /* Strict rejection of overlong encodings & 5-byte continuation */
    const uint8_t overlong_2[] = { 0x80u, 0x00u };
    const uint8_t overlong_3[] = { 0xFFu, 0x80u, 0x00u };
    const uint8_t overlong_4[] = { 0x80u, 0x80u, 0x80u, 0x00u };
    const uint8_t five_byte[]  = { 0x80u, 0x80u, 0x80u, 0x80u, 0x01u };
    CHECK(bmqtt5_varint_decode(overlong_2, sizeof(overlong_2), &vout, &vc) == BMQTT5_ERR_MALFORMED_VARINT);
    CHECK(bmqtt5_varint_decode(overlong_3, sizeof(overlong_3), &vout, &vc) == BMQTT5_ERR_MALFORMED_VARINT);
    CHECK(bmqtt5_varint_decode(overlong_4, sizeof(overlong_4), &vout, &vc) == BMQTT5_ERR_MALFORMED_VARINT);
    CHECK(bmqtt5_varint_decode(five_byte, 4u, &vout, &vc) == BMQTT5_ERR_MALFORMED_VARINT);

    /* MQTT 5.0 Section 1.5.4 UTF-8 validation */
    CHECK(bmqtt5_utf8_is_valid("", 0u));
    CHECK(bmqtt5_utf8_is_valid("sensors/room-1/\xC2\xB0" "C", 18u)); /* U+00B0 degree sign */
    CHECK(!bmqtt5_utf8_is_valid("has\0nul", 7u));                    /* U+0000 forbidden */
    CHECK(!bmqtt5_utf8_is_valid("ctrl\nchar", 9u));                  /* C0 U+000A forbidden */
    CHECK(!bmqtt5_utf8_is_valid("del\x7F" "char", 8u));              /* U+007F DEL forbidden */
    CHECK(!bmqtt5_utf8_is_valid("\xC2\x80", 2u));                    /* C1 U+0080 forbidden */
    CHECK(!bmqtt5_utf8_is_valid("\xC2\x9F", 2u));                    /* C1 U+009F forbidden */
    CHECK(!bmqtt5_utf8_is_valid("\xC0\xAF", 2u));                    /* Overlong 2-byte */
    CHECK(!bmqtt5_utf8_is_valid("\xED\xA0\x80", 3u));                /* Surrogate U+D800 */
    CHECK(!bmqtt5_utf8_is_valid("\xEF\xB7\x90", 3u));                /* Non-character U+FDD0 */
    CHECK(!bmqtt5_utf8_is_valid("\xEF\xBF\xBE", 3u));                /* Non-character U+FFFE */

    /* String Pair & Binary Data round-trip */
    uint8_t pbuf[64];
    size_t pw = 0u, pc = 0u;
    bmqtt5_str_view_t kv, vv;
    CHECK(bmqtt5_encode_string_pair("region", 6u, "us-east", 7u, pbuf, sizeof(pbuf), &pw) == BMQTT5_OK);
    CHECK(pw == 17u);
    CHECK(bmqtt5_decode_string_pair(pbuf, pw, &kv, &vv, &pc) == BMQTT5_OK);
    CHECK(pc == pw && kv.len == 6u && memcmp(kv.data, "region", 6u) == 0);
    CHECK(vv.len == 7u && memcmp(vv.data, "us-east", 7u) == 0);
}

/* -------------------------------------------------------------------------
 * 2. MQTT v5.0 Properties Codec (`bmqtt5_props_t`)
 * ------------------------------------------------------------------------- */
static void test_properties_codec(void) {
    track_ctx_t tctx = { 0u, 0u };
    bmqtt5_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    bmqtt5_props_t src;
    bmqtt5_props_init(&src, &talloc);
    CHECK(bmqtt5_props_is_empty(&src));

    src.has_payload_format_indicator = true; src.payload_format_indicator = 1u;
    src.has_message_expiry_interval  = true; src.message_expiry_interval  = 86400u;
    CHECK(bmqtt5_props_set_string(&src, BMQTT5_PROP_CONTENT_TYPE, "application/cbor") == BMQTT5_OK);
    CHECK(bmqtt5_props_set_string(&src, BMQTT5_PROP_RESPONSE_TOPIC, "reply/client-9") == BMQTT5_OK);
    /* Response Topic with wildcard must be rejected! */
    CHECK(bmqtt5_props_set_string(&src, BMQTT5_PROP_RESPONSE_TOPIC, "reply/+") == BMQTT5_ERR_INVALID_TOPIC);
    const uint8_t corr[4] = { 0xDEu, 0xADu, 0xBEu, 0xEFu };
    CHECK(bmqtt5_props_set_binary(&src, BMQTT5_PROP_CORRELATION_DATA, corr, sizeof(corr)) == BMQTT5_OK);
    CHECK(bmqtt5_props_add_subscription_id(&src, 7u) == BMQTT5_OK);
    CHECK(bmqtt5_props_add_subscription_id(&src, 4096u) == BMQTT5_OK);
    src.has_session_expiry_interval = true; src.session_expiry_interval = 3600u;
    CHECK(bmqtt5_props_set_string(&src, BMQTT5_PROP_ASSIGNED_CLIENT_ID, "srv-gen-42") == BMQTT5_OK);
    src.has_server_keep_alive = true; src.server_keep_alive = 45u;
    CHECK(bmqtt5_props_set_string(&src, BMQTT5_PROP_AUTHENTICATION_METHOD, "SCRAM-SHA-256") == BMQTT5_OK);
    const uint8_t adata[3] = { 0x01u, 0x00u, 0xFFu };
    CHECK(bmqtt5_props_set_binary(&src, BMQTT5_PROP_AUTHENTICATION_DATA, adata, sizeof(adata)) == BMQTT5_OK);
    CHECK(bmqtt5_props_set_string(&src, BMQTT5_PROP_REASON_STRING, "quota near limit") == BMQTT5_OK);
    src.has_receive_maximum      = true; src.receive_maximum      = 128u;
    src.has_topic_alias_maximum  = true; src.topic_alias_maximum  = 32u;
    src.has_topic_alias          = true; src.topic_alias          = 5u;
    src.has_maximum_qos          = true; src.maximum_qos          = 1u;
    src.has_retain_available     = true; src.retain_available     = 1u;
    src.has_maximum_packet_size  = true; src.maximum_packet_size  = 1048576u;
    CHECK(bmqtt5_props_add_user_prop(&src, "traceparent", "00-abc-def-01") == BMQTT5_OK);
    CHECK(bmqtt5_props_add_user_prop(&src, "env", "prod") == BMQTT5_OK);

    size_t body_len = 0u, total_len = 0u;
    CHECK(bmqtt5_props_encoded_size(&src, &body_len, &total_len) == BMQTT5_OK);
    CHECK(body_len > 0u && total_len > body_len);

    uint8_t *wire = (uint8_t *)malloc(total_len);
    CHECK(wire != NULL);
    size_t written = 0u;
    CHECK(bmqtt5_props_encode(&src, wire, total_len, &written) == BMQTT5_OK);
    CHECK(written == total_len);

    bmqtt5_props_t dst;
    bmqtt5_props_init(&dst, &talloc);
    size_t consumed = 0u;
    CHECK(bmqtt5_props_decode(&dst, wire, total_len, &consumed) == BMQTT5_OK);
    CHECK(consumed == total_len);
    free(wire);

    CHECK(dst.has_payload_format_indicator && dst.payload_format_indicator == 1u);
    CHECK(dst.has_message_expiry_interval && dst.message_expiry_interval == 86400u);
    CHECK(dst.has_content_type && strcmp(dst.content_type, "application/cbor") == 0);
    CHECK(dst.has_response_topic && strcmp(dst.response_topic, "reply/client-9") == 0);
    CHECK(dst.has_correlation_data && dst.correlation_data_len == 4u && memcmp(dst.correlation_data, corr, 4u) == 0);
    CHECK(dst.subscription_id_count == 2u && dst.subscription_id == 7u && dst.subscription_ids[1] == 4096u);
    CHECK(dst.has_session_expiry_interval && dst.session_expiry_interval == 3600u);
    CHECK(dst.has_assigned_client_id && strcmp(dst.assigned_client_id, "srv-gen-42") == 0);
    CHECK(dst.has_server_keep_alive && dst.server_keep_alive == 45u);
    CHECK(dst.has_auth_method && strcmp(dst.auth_method, "SCRAM-SHA-256") == 0);
    CHECK(dst.has_auth_data && dst.auth_data_len == 3u && memcmp(dst.auth_data, adata, 3u) == 0);
    CHECK(dst.has_reason_string && strcmp(dst.reason_string, "quota near limit") == 0);
    CHECK(dst.has_receive_maximum && dst.receive_maximum == 128u);
    CHECK(dst.has_topic_alias_maximum && dst.topic_alias_maximum == 32u);
    CHECK(dst.has_topic_alias && dst.topic_alias == 5u);
    CHECK(dst.has_maximum_qos && dst.maximum_qos == 1u);
    CHECK(dst.has_retain_available && dst.retain_available == 1u);
    CHECK(dst.has_maximum_packet_size && dst.maximum_packet_size == 1048576u);
    CHECK(dst.user_prop_count == 2u);
    CHECK(strcmp(dst.user_props[0].key, "traceparent") == 0);
    CHECK(strcmp(dst.user_props[1].key, "env") == 0 && strcmp(dst.user_props[1].val, "prod") == 0);

    /* Duplicate non-repeatable property must fail with DUPLICATE_PROPERTY */
    const uint8_t dup_props[] = { 0x04u, 0x01u, 0x01u, 0x01u, 0x00u };
    CHECK(bmqtt5_props_decode(&dst, dup_props, sizeof(dup_props), &consumed) == BMQTT5_ERR_DUPLICATE_PROPERTY);

    bmqtt5_props_destroy(&src);
    bmqtt5_props_destroy(&dst);
    CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);
}

/* -------------------------------------------------------------------------
 * 3. All 15 MQTT v5.0 Control Packets & Streaming `bmqtt5_frame_next`
 * ------------------------------------------------------------------------- */
static void test_all_15_control_packets_and_streaming(void) {
    track_ctx_t tctx = { 0u, 0u };
    bmqtt5_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    uint8_t stream[4096];
    size_t  stream_len = 0u;
    size_t  w = 0u;

    /* 1. CONNECT */
    {
        bmqtt5_connect_pkt_t cp;
        bmqtt5_connect_pkt_init(&cp, &talloc);
        cp.clean_start   = true;
        cp.keep_alive    = 60u;
        cp.client_id     = "edge-gw-01";
        cp.client_id_len = strlen(cp.client_id);
        cp.props.has_session_expiry_interval = true;
        cp.props.session_expiry_interval     = 300u;
        cp.props.has_receive_maximum         = true;
        cp.props.receive_maximum             = 64u;
        CHECK(bmqtt5_props_add_user_prop(&cp.props, "ver", "5.0") == BMQTT5_OK);

        cp.has_will     = true;
        cp.will_qos     = BMQTT5_QOS_AT_LEAST_ONCE;
        cp.will_retain  = true;
        cp.will_props.has_will_delay_interval = true;
        cp.will_props.will_delay_interval     = 10u;
        cp.will_topic       = "status/edge-gw-01";
        cp.will_topic_len   = strlen(cp.will_topic);
        const uint8_t wp[7] = "offline";
        cp.will_payload     = (uint8_t *)(uintptr_t)wp;
        cp.will_payload_len = 7u;

        cp.has_username = true;
        cp.username     = "device";
        cp.username_len = 6u;
        const uint8_t pw[5] = { 'k', '\0', 'e', 'y', '!' };
        cp.has_password = true;
        cp.password     = (uint8_t *)(uintptr_t)pw;
        cp.password_len = 5u;

        CHECK(bmqtt5_encode_connect(&cp, stream + stream_len, sizeof(stream) - stream_len, &w) == BMQTT5_OK);
        stream_len += w;

        /* Clear borrowed literals before destroying owned props */
        cp.client_id = NULL; cp.client_id_len = 0u;
        cp.will_topic = NULL; cp.will_topic_len = 0u;
        cp.will_payload = NULL; cp.will_payload_len = 0u;
        cp.username = NULL; cp.username_len = 0u;
        cp.password = NULL; cp.password_len = 0u;
        bmqtt5_connect_pkt_destroy(&cp);
    }

    /* 2. CONNACK */
    {
        bmqtt5_connack_pkt_t ca;
        bmqtt5_connack_pkt_init(&ca, &talloc);
        ca.session_present               = true;
        ca.reason_code                   = BMQTT5_RC_SUCCESS;
        ca.props.has_topic_alias_maximum = true;
        ca.props.topic_alias_maximum     = 8u;
        CHECK(bmqtt5_encode_connack(&ca, stream + stream_len, sizeof(stream) - stream_len, &w) == BMQTT5_OK);
        stream_len += w;
        bmqtt5_connack_pkt_destroy(&ca);
    }

    /* 3. PUBLISH (QoS 2 + Topic Alias = 1, establishing alias, then 2nd PUBLISH with 0-len topic!) */
    {
        bmqtt5_publish_pkt_t pub;
        bmqtt5_publish_pkt_init(&pub, &talloc);
        pub.qos                   = BMQTT5_QOS_EXACTLY_ONCE;
        pub.retain                = true;
        pub.topic                 = "factory/line1/rpm";
        pub.topic_len             = strlen(pub.topic);
        pub.packet_id             = 101u;
        pub.props.has_topic_alias = true;
        pub.props.topic_alias     = 1u;
        const uint8_t pay[4]      = { 0x00u, 0x01u, 0xFAu, 0x00u };
        pub.payload               = (uint8_t *)(uintptr_t)pay;
        pub.payload_len           = sizeof(pay);
        CHECK(bmqtt5_encode_publish(&pub, stream + stream_len, sizeof(stream) - stream_len, &w) == BMQTT5_OK);
        stream_len += w;

        /* Alias-only PUBLISH (0-length Topic Name + Topic Alias = 1) */
        pub.qos         = BMQTT5_QOS_AT_MOST_ONCE;
        pub.retain      = false;
        pub.topic       = "";
        pub.topic_len   = 0u;
        pub.packet_id   = 0u;
        CHECK(bmqtt5_encode_publish(&pub, stream + stream_len, sizeof(stream) - stream_len, &w) == BMQTT5_OK);
        stream_len += w;

        pub.topic = NULL; pub.topic_len = 0u;
        pub.payload = NULL; pub.payload_len = 0u;
        bmqtt5_publish_pkt_destroy(&pub);
    }

    /* 4..7. PUBACK (compact 4-byte!), PUBREC (compact 5-byte with RC), PUBREL (0x62 flags!), PUBCOMP (with props) */
    {
        bmqtt5_ack_pkt_t ack;
        bmqtt5_ack_pkt_init(&ack, &talloc);
        ack.packet_id   = 77u;
        ack.reason_code = BMQTT5_RC_SUCCESS;
        CHECK(bmqtt5_encode_puback(&ack, stream + stream_len, sizeof(stream) - stream_len, &w) == BMQTT5_OK);
        CHECK(w == 4u); /* Exact MQTT 5.0 compact 2-byte Remaining Length optimization! */
        stream_len += w;

        ack.packet_id   = 101u;
        ack.reason_code = BMQTT5_RC_NO_MATCHING_SUBSCRIBERS;
        CHECK(bmqtt5_encode_pubrec(&ack, stream + stream_len, sizeof(stream) - stream_len, &w) == BMQTT5_OK);
        CHECK(w == 5u); /* Compact 3-byte Remaining Length optimization! */
        stream_len += w;

        ack.reason_code = BMQTT5_RC_SUCCESS;
        CHECK(bmqtt5_encode_pubrel(&ack, stream + stream_len, sizeof(stream) - stream_len, &w) == BMQTT5_OK);
        CHECK(w == 4u && stream[stream_len] == 0x62u); /* Mandatory fixed flags 0x02! */
        stream_len += w;

        CHECK(bmqtt5_props_set_string(&ack.props, BMQTT5_PROP_REASON_STRING, "done") == BMQTT5_OK);
        CHECK(bmqtt5_encode_pubcomp(&ack, stream + stream_len, sizeof(stream) - stream_len, &w) == BMQTT5_OK);
        CHECK(w > 5u);
        stream_len += w;
        bmqtt5_ack_pkt_destroy(&ack);
    }

    /* 8..11. SUBSCRIBE, SUBACK, UNSUBSCRIBE, UNSUBACK */
    {
        bmqtt5_subscribe_pkt_t sub;
        bmqtt5_subscribe_pkt_init(&sub, &talloc);
        sub.packet_id = 301u;
        CHECK(bmqtt5_props_add_subscription_id(&sub.props, 42u) == BMQTT5_OK);
        CHECK(bmqtt5_subscribe_add(&sub, "factory/+/rpm", BMQTT5_QOS_EXACTLY_ONCE, true, true, 1u) == BMQTT5_OK);
        CHECK(bmqtt5_subscribe_add(&sub, "alerts/#", BMQTT5_QOS_AT_LEAST_ONCE, false, false, 2u) == BMQTT5_OK);
        CHECK(bmqtt5_encode_subscribe(&sub, stream + stream_len, sizeof(stream) - stream_len, &w) == BMQTT5_OK);
        CHECK(stream[stream_len] == 0x82u);
        stream_len += w;
        bmqtt5_subscribe_pkt_destroy(&sub);

        bmqtt5_suback_pkt_t sa;
        bmqtt5_suback_pkt_init(&sa, &talloc);
        sa.packet_id    = 301u;
        uint8_t rcs[2]  = { BMQTT5_RC_GRANTED_QOS_2, BMQTT5_RC_GRANTED_QOS_1 };
        sa.reason_codes = rcs;
        sa.reason_count = 2u;
        CHECK(bmqtt5_encode_suback(&sa, stream + stream_len, sizeof(stream) - stream_len, &w) == BMQTT5_OK);
        stream_len += w;
        sa.reason_codes = NULL; sa.reason_count = 0u;
        bmqtt5_suback_pkt_destroy(&sa);

        bmqtt5_unsubscribe_pkt_t unsub;
        bmqtt5_unsubscribe_pkt_init(&unsub, &talloc);
        unsub.packet_id = 302u;
        CHECK(bmqtt5_unsubscribe_add(&unsub, "alerts/#") == BMQTT5_OK);
        CHECK(bmqtt5_encode_unsubscribe(&unsub, stream + stream_len, sizeof(stream) - stream_len, &w) == BMQTT5_OK);
        CHECK(stream[stream_len] == 0xA2u);
        stream_len += w;
        bmqtt5_unsubscribe_pkt_destroy(&unsub);

        bmqtt5_unsuback_pkt_t ua;
        bmqtt5_unsuback_pkt_init(&ua, &talloc);
        ua.packet_id    = 302u;
        uint8_t urc[1]  = { BMQTT5_RC_SUCCESS };
        ua.reason_codes = urc;
        ua.reason_count = 1u;
        CHECK(bmqtt5_encode_unsuback(&ua, stream + stream_len, sizeof(stream) - stream_len, &w) == BMQTT5_OK);
        stream_len += w;
        ua.reason_codes = NULL; ua.reason_count = 0u;
        bmqtt5_unsuback_pkt_destroy(&ua);
    }

    /* 12..15. PINGREQ, PINGRESP, AUTH, DISCONNECT */
    {
        CHECK(bmqtt5_encode_pingreq(stream + stream_len, sizeof(stream) - stream_len, &w) == BMQTT5_OK && w == 2u);
        stream_len += w;
        CHECK(bmqtt5_encode_pingresp(stream + stream_len, sizeof(stream) - stream_len, &w) == BMQTT5_OK && w == 2u);
        stream_len += w;

        bmqtt5_status_pkt_t auth;
        bmqtt5_status_pkt_init(&auth, &talloc);
        auth.reason_code = BMQTT5_RC_CONTINUE_AUTHENTICATION;
        CHECK(bmqtt5_props_set_string(&auth.props, BMQTT5_PROP_AUTHENTICATION_METHOD, "SCRAM-SHA-256") == BMQTT5_OK);
        CHECK(bmqtt5_encode_auth(&auth, stream + stream_len, sizeof(stream) - stream_len, &w) == BMQTT5_OK);
        stream_len += w;
        bmqtt5_status_pkt_destroy(&auth);

        bmqtt5_status_pkt_t disc;
        bmqtt5_status_pkt_init(&disc, &talloc);
        disc.reason_code = BMQTT5_RC_SUCCESS;
        CHECK(bmqtt5_encode_disconnect(&disc, stream + stream_len, sizeof(stream) - stream_len, &w) == BMQTT5_OK);
        CHECK(w == 2u); /* Compact 0-byte body DISCONNECT! */
        stream_len += w;
        bmqtt5_status_pkt_destroy(&disc);
    }

    /* Stream the entire 16-frame session 1 byte at a time over POSIX `socketpair`! */
    uint8_t rx_buf[4096];
    size_t  rx_len = 0u;
    size_t  frames_decoded = 0u;

    bmqtt5_alias_table_t aliases;
    CHECK(bmqtt5_alias_table_init(&aliases, 8u, &talloc));

#if defined(__unix__) || defined(__APPLE__)
    int fds[2] = { -1, -1 };
    CHECK(bmqtt5_socketpair_nonblock(fds));
#endif

    for (size_t i = 0u; i < stream_len; ++i) {
#if defined(__unix__) || defined(__APPLE__)
        ssize_t wn = write(fds[0], stream + i, 1u);
        CHECK(wn == 1);
        ssize_t rn = read(fds[1], rx_buf + rx_len, 1u);
        CHECK(rn == 1);
        rx_len += 1u;
#else
        rx_buf[rx_len++] = stream[i];
#endif

        bmqtt5_frame_view_t fv;
        size_t fcons = 0u;
        bmqtt5_err_t ferr = bmqtt5_frame_next(rx_buf, rx_len, &fv, &fcons);
        if (ferr == BMQTT5_ERR_NEED_MORE) {
            CHECK(fcons == 0u);
            continue;
        }
        CHECK(ferr == BMQTT5_OK && fcons == rx_len);
        CHECK(strlen(bmqtt5_packet_type_str(fv.type)) > 0u);

        size_t dcons = 0u;
        switch (fv.type) {
            case BMQTT5_PKT_CONNECT: {
                bmqtt5_connect_pkt_t cp;
                bmqtt5_connect_pkt_init(&cp, &talloc);
                CHECK(bmqtt5_decode_connect(&cp, rx_buf, rx_len, &dcons) == BMQTT5_OK && dcons == fcons);
                CHECK(cp.clean_start && cp.keep_alive == 60u && strcmp(cp.client_id, "edge-gw-01") == 0);
                CHECK(cp.has_will && cp.will_qos == BMQTT5_QOS_AT_LEAST_ONCE && cp.will_retain);
                CHECK(strcmp(cp.will_topic, "status/edge-gw-01") == 0 && cp.will_payload_len == 7u);
                CHECK(cp.has_username && strcmp(cp.username, "device") == 0);
                CHECK(cp.has_password && cp.password_len == 5u && cp.password[1] == '\0');
                bmqtt5_connect_pkt_destroy(&cp);
                break;
            }
            case BMQTT5_PKT_CONNACK: {
                bmqtt5_connack_pkt_t ca;
                bmqtt5_connack_pkt_init(&ca, &talloc);
                CHECK(bmqtt5_decode_connack(&ca, rx_buf, rx_len, &dcons) == BMQTT5_OK && dcons == fcons);
                CHECK(ca.session_present && ca.reason_code == 0u && ca.props.topic_alias_maximum == 8u);
                bmqtt5_connack_pkt_destroy(&ca);
                break;
            }
            case BMQTT5_PKT_PUBLISH: {
                bmqtt5_publish_pkt_t pub;
                bmqtt5_publish_pkt_init(&pub, &talloc);
                CHECK(bmqtt5_decode_publish(&pub, rx_buf, rx_len, &dcons) == BMQTT5_OK && dcons == fcons);
                CHECK(bmqtt5_alias_resolve_rx(&aliases, &pub) == BMQTT5_OK);
                CHECK(strcmp(pub.topic, "factory/line1/rpm") == 0);
                CHECK(pub.payload_len == 4u && pub.payload[2] == 0xFAu);
                bmqtt5_publish_pkt_destroy(&pub);
                break;
            }
            case BMQTT5_PKT_PUBACK: {
                bmqtt5_ack_pkt_t a;
                bmqtt5_ack_pkt_init(&a, &talloc);
                CHECK(bmqtt5_decode_puback(&a, rx_buf, rx_len, &dcons) == BMQTT5_OK);
                CHECK(a.packet_id == 77u && a.reason_code == 0u);
                bmqtt5_ack_pkt_destroy(&a);
                break;
            }
            case BMQTT5_PKT_PUBREC: {
                bmqtt5_ack_pkt_t a;
                bmqtt5_ack_pkt_init(&a, &talloc);
                CHECK(bmqtt5_decode_pubrec(&a, rx_buf, rx_len, &dcons) == BMQTT5_OK);
                CHECK(a.packet_id == 101u && a.reason_code == BMQTT5_RC_NO_MATCHING_SUBSCRIBERS);
                bmqtt5_ack_pkt_destroy(&a);
                break;
            }
            case BMQTT5_PKT_PUBREL: {
                bmqtt5_ack_pkt_t a;
                bmqtt5_ack_pkt_init(&a, &talloc);
                CHECK(bmqtt5_decode_pubrel(&a, rx_buf, rx_len, &dcons) == BMQTT5_OK);
                CHECK(a.packet_id == 101u && a.reason_code == 0u);
                bmqtt5_ack_pkt_destroy(&a);
                break;
            }
            case BMQTT5_PKT_PUBCOMP: {
                bmqtt5_ack_pkt_t a;
                bmqtt5_ack_pkt_init(&a, &talloc);
                CHECK(bmqtt5_decode_pubcomp(&a, rx_buf, rx_len, &dcons) == BMQTT5_OK);
                CHECK(a.packet_id == 101u && a.props.has_reason_string && strcmp(a.props.reason_string, "done") == 0);
                bmqtt5_ack_pkt_destroy(&a);
                break;
            }
            case BMQTT5_PKT_SUBSCRIBE: {
                bmqtt5_subscribe_pkt_t sub;
                bmqtt5_subscribe_pkt_init(&sub, &talloc);
                CHECK(bmqtt5_decode_subscribe(&sub, rx_buf, rx_len, &dcons) == BMQTT5_OK);
                CHECK(sub.packet_id == 301u && sub.sub_count == 2u && sub.props.subscription_id == 42u);
                CHECK(sub.subs[0].no_local && sub.subs[0].retain_as_published && sub.subs[0].retain_handling == 1u);
                CHECK(strcmp(sub.subs[1].topic_filter, "alerts/#") == 0 && sub.subs[1].retain_handling == 2u);
                bmqtt5_subscribe_pkt_destroy(&sub);
                break;
            }
            case BMQTT5_PKT_SUBACK: {
                bmqtt5_suback_pkt_t sa;
                bmqtt5_suback_pkt_init(&sa, &talloc);
                CHECK(bmqtt5_decode_suback(&sa, rx_buf, rx_len, &dcons) == BMQTT5_OK);
                CHECK(sa.packet_id == 301u && sa.reason_count == 2u && sa.reason_codes[0] == 2u);
                bmqtt5_suback_pkt_destroy(&sa);
                break;
            }
            case BMQTT5_PKT_UNSUBSCRIBE: {
                bmqtt5_unsubscribe_pkt_t u;
                bmqtt5_unsubscribe_pkt_init(&u, &talloc);
                CHECK(bmqtt5_decode_unsubscribe(&u, rx_buf, rx_len, &dcons) == BMQTT5_OK);
                CHECK(u.packet_id == 302u && u.topic_count == 1u && strcmp(u.topics[0].filter, "alerts/#") == 0);
                bmqtt5_unsubscribe_pkt_destroy(&u);
                break;
            }
            case BMQTT5_PKT_UNSUBACK: {
                bmqtt5_unsuback_pkt_t ua;
                bmqtt5_unsuback_pkt_init(&ua, &talloc);
                CHECK(bmqtt5_decode_unsuback(&ua, rx_buf, rx_len, &dcons) == BMQTT5_OK);
                CHECK(ua.packet_id == 302u && ua.reason_count == 1u && ua.reason_codes[0] == 0u);
                bmqtt5_unsuback_pkt_destroy(&ua);
                break;
            }
            case BMQTT5_PKT_PINGREQ:
                CHECK(bmqtt5_decode_pingreq(rx_buf, rx_len, &dcons) == BMQTT5_OK && dcons == 2u);
                break;
            case BMQTT5_PKT_PINGRESP:
                CHECK(bmqtt5_decode_pingresp(rx_buf, rx_len, &dcons) == BMQTT5_OK && dcons == 2u);
                break;
            case BMQTT5_PKT_AUTH: {
                bmqtt5_status_pkt_t st;
                bmqtt5_status_pkt_init(&st, &talloc);
                CHECK(bmqtt5_decode_auth(&st, rx_buf, rx_len, &dcons) == BMQTT5_OK);
                CHECK(st.reason_code == BMQTT5_RC_CONTINUE_AUTHENTICATION);
                CHECK(st.props.has_auth_method && strcmp(st.props.auth_method, "SCRAM-SHA-256") == 0);
                bmqtt5_status_pkt_destroy(&st);
                break;
            }
            case BMQTT5_PKT_DISCONNECT: {
                bmqtt5_status_pkt_t st;
                bmqtt5_status_pkt_init(&st, &talloc);
                CHECK(bmqtt5_decode_disconnect(&st, rx_buf, rx_len, &dcons) == BMQTT5_OK);
                CHECK(st.reason_code == BMQTT5_RC_SUCCESS);
                bmqtt5_status_pkt_destroy(&st);
                break;
            }
        }

        rx_len = 0u;
        frames_decoded++;
    }

#if defined(__unix__) || defined(__APPLE__)
    close(fds[0]);
    close(fds[1]);
#endif

    CHECK(frames_decoded == 16u);

    /* Reject malformed PUBREL fixed flags (`0x60` instead of mandatory `0x62`) */
    const uint8_t bad_pubrel[] = { 0x60u, 0x02u, 0x00u, 0x01u };
    bmqtt5_frame_view_t bad_fv;
    size_t bad_c = 0u;
    CHECK(bmqtt5_frame_next(bad_pubrel, sizeof(bad_pubrel), &bad_fv, &bad_c) == BMQTT5_ERR_MALFORMED_PACKET);
    CHECK(strlen(bmqtt5_err_str(BMQTT5_ERR_MALFORMED_PACKET)) > 0u);

    bmqtt5_alias_table_destroy(&aliases);
    CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);
}

/* -------------------------------------------------------------------------
 * 4. OASIS MQTT v5.0 Section 4.7 Topic Matcher & Packet-ID Allocator
 * ------------------------------------------------------------------------- */
static void test_topic_matcher_and_pid_pool(void) {
    /* Publish topic validation */
    CHECK(bmqtt5_topic_is_valid_pub("sport/tennis/player1"));
    CHECK(bmqtt5_topic_is_valid_pub("$SYS/monitor/Clients"));
    CHECK(!bmqtt5_topic_is_valid_pub(""));
    CHECK(!bmqtt5_topic_is_valid_pub("sport/+/player1"));
    CHECK(!bmqtt5_topic_is_valid_pub("sport/#"));

    /* Topic filter validation */
    CHECK(bmqtt5_topic_is_valid_filter("#"));
    CHECK(bmqtt5_topic_is_valid_filter("+"));
    CHECK(bmqtt5_topic_is_valid_filter("+/tennis/#"));
    CHECK(bmqtt5_topic_is_valid_filter("/finance"));
    CHECK(bmqtt5_topic_is_valid_filter("$share/workers/sensors/+/temp"));
    CHECK(!bmqtt5_topic_is_valid_filter(""));
    CHECK(!bmqtt5_topic_is_valid_filter("sport+"));
    CHECK(!bmqtt5_topic_is_valid_filter("sport/#/ranking"));
    CHECK(!bmqtt5_topic_is_valid_filter("sport#"));
    CHECK(!bmqtt5_topic_is_valid_filter("$share//sensors/+"));
    CHECK(!bmqtt5_topic_is_valid_filter("$share/w+1/sensors/+"));

    /* Exact MQTT 5.0 Section 4.7 wildcard & `$SYS` matching rules */
    CHECK(bmqtt5_topic_matches("sport/tennis/player1/#", "sport/tennis/player1"));
    CHECK(bmqtt5_topic_matches("sport/tennis/player1/#", "sport/tennis/player1/"));
    CHECK(bmqtt5_topic_matches("sport/tennis/player1/#", "sport/tennis/player1/ranking"));
    CHECK(bmqtt5_topic_matches("sport/tennis/player1/#", "sport/tennis/player1/score/wimbledon"));
    CHECK(!bmqtt5_topic_matches("sport/tennis/player1/#", "sport/tennis/player2"));

    CHECK(bmqtt5_topic_matches("sport/+", "sport/"));
    CHECK(!bmqtt5_topic_matches("sport/+", "sport"));
    CHECK(bmqtt5_topic_matches("+/+", "/finance"));
    CHECK(bmqtt5_topic_matches("/+", "/finance"));
    CHECK(!bmqtt5_topic_matches("+", "/finance"));
    CHECK(!bmqtt5_topic_matches("/#", "finance"));
    CHECK(bmqtt5_topic_matches("#", "/finance"));

    /* Leading `$` rule (`$SYS/...` MUST NOT match leading `#` or `+`!) */
    CHECK(!bmqtt5_topic_matches("#", "$SYS/monitor/Clients"));
    CHECK(!bmqtt5_topic_matches("+/monitor/Clients", "$SYS/monitor/Clients"));
    CHECK(!bmqtt5_topic_matches("$share/grp/#", "$SYS/monitor/Clients"));
    CHECK(bmqtt5_topic_matches("$SYS/#", "$SYS/monitor/Clients"));
    CHECK(bmqtt5_topic_matches("$SYS/monitor/+", "$SYS/monitor/Clients"));
    CHECK(bmqtt5_topic_matches("+/$SYS", "/$SYS"));

    /* Shared subscription matching */
    CHECK(bmqtt5_topic_matches("$share/workers/sensors/+/temp", "sensors/rack4/temp"));

    /* Packet-ID allocator (`1..65535` bitmap + ring cursor + Receive Maximum) */
    bmqtt5_pid_pool_t pool;
    bmqtt5_pid_pool_init(&pool, 3u);
    CHECK(!bmqtt5_pid_is_in_use(&pool, 0u));
    CHECK(!bmqtt5_pid_release(&pool, 0u));

    uint16_t p1 = bmqtt5_pid_acquire(&pool);
    uint16_t p2 = bmqtt5_pid_acquire(&pool);
    uint16_t p3 = bmqtt5_pid_acquire(&pool);
    CHECK(p1 == 1u && p2 == 2u && p3 == 3u);
    CHECK(bmqtt5_pid_in_use_count(&pool) == 3u);
    CHECK(bmqtt5_pid_acquire(&pool) == 0u); /* Blocked by Receive Maximum = 3 */

    CHECK(bmqtt5_pid_release(&pool, 2u));
    CHECK(!bmqtt5_pid_release(&pool, 2u));  /* Double release rejected */
    /* Ring cursor advances to fresh ID 4 rather than immediately reusing 2! */
    uint16_t p4 = bmqtt5_pid_acquire(&pool);
    CHECK(p4 == 4u);

    /* Full 65535 wrap-around stress check */
    bmqtt5_pid_pool_reset(&pool, 0u);
    for (uint32_t i = 1u; i <= 65535u; ++i) {
        uint16_t id = bmqtt5_pid_acquire(&pool);
        if (id != (uint16_t)i) {
            CHECK(id == (uint16_t)i);
            break;
        }
    }
    CHECK(bmqtt5_pid_in_use_count(&pool) == 65535u);
    CHECK(bmqtt5_pid_acquire(&pool) == 0u);
    CHECK(bmqtt5_pid_release(&pool, 65535u));
    CHECK(bmqtt5_pid_release(&pool, 42u));
    CHECK(bmqtt5_pid_acquire(&pool) == 42u);
    CHECK(bmqtt5_pid_acquire(&pool) == 65535u);
}

int main(void) {
    test_varint_and_utf8_primitives();
    test_properties_codec();
    test_all_15_control_packets_and_streaming();
    test_topic_matcher_and_pid_pool();

    if (g_fails > 0) {
        fprintf(stderr, "FAILED: %d / %d assertions failed\n", g_fails, g_checks);
        return 1;
    }
    printf("PASSED: all %d assertions in bmqtt5 test suite succeeded!\n", g_checks);
    return 0;
}
