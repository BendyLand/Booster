/*
 * bmqtt5.h - Pure C11 Port of Boost.MQTT5 (Sans-I/O MQTT v5.0 Wire Codec)
 *
 * Zero-dependency ISO C11 implementation (sharing only the common
 * `booster_alloc_t` callback struct signature so `c/container` PMR arenas
 * plug directly into `c/mqtt5` without cross-header dependencies, and
 * operating strictly on byte buffers so it works standalone or plugged
 * directly into `c/asio`):
 *   1. MQTT v5.0 Wire Primitives:
 *      Variable Byte Integer (`1..4` bytes, `0..268,435,455`) with strict
 *      overlong/malformed rejection, and UTF-8 string, binary data, and
 *      String Pair (`User Property`) codecs enforcing OASIS MQTT 5.0
 *      Section 1.5.4 UTF-8, NUL, C0/C1 control-char, surrogate, and
 *      Unicode non-character rules.
 *   2. MQTT v5.0 Properties Codec (`bmqtt5_props_t`):
 *      Full encode/decode/size calculation across MQTT v5.0 properties
 *      including repeatable `User Property` (`0x26`) lists and duplicate
 *      non-repeatable property detection.
 *   3. All 15 MQTT v5.0 Control Packet Encoders/Decoders & Frame Streamer:
 *      `CONNECT`, `CONNACK`, `PUBLISH`, `PUBACK`, `PUBREC`, `PUBREL`,
 *      `PUBCOMP` (including compact 2-byte / 3-byte optimizations),
 *      `SUBSCRIBE`, `SUBACK`, `UNSUBSCRIBE`, `UNSUBACK`, `PINGREQ`,
 *      `PINGRESP`, `DISCONNECT`, `AUTH`, plus `bmqtt5_frame_next` for
 *      fragmented TCP byte streams.
 *   4. Topic Filter Matcher & Session State Helpers:
 *      Exact MQTT 5.0 Section 4.7 `+` and `#` wildcard + `$SYS/...` leading-`$`
 *      rules (`bmqtt5_topic_matches`), compact `1..65535` Packet-ID bitmap/ring
 *      allocator (`bmqtt5_pid_pool_t`), and Topic Alias table (`bmqtt5_alias_table_t`).
 */

#ifndef BMQTT5_H_INCLUDED
#define BMQTT5_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BMQTT5_API
#  if defined(BMQTT5_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BMQTT5_API static __attribute__((unused))
#    else
#      define BMQTT5_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BMQTT5_SHARED_BUILD)
#      define BMQTT5_API __declspec(dllexport)
#    elif defined(BMQTT5_SHARED)
#      define BMQTT5_API __declspec(dllimport)
#    else
#      define BMQTT5_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BMQTT5_API __attribute__((visibility("default")))
#  else
#    define BMQTT5_API
#  endif
#endif

/* -------------------------------------------------------------------------
 * Shared Zero-Dependency Allocator Callback Struct (`booster_alloc_t`)
 * ------------------------------------------------------------------------- */
#ifndef BOOSTER_ALLOC_T_DEFINED
#define BOOSTER_ALLOC_T_DEFINED
typedef struct booster_alloc {
    void *(*alloc_fn)(size_t bytes, size_t align, void *ctx);
    void  (*free_fn)(void *ptr, size_t bytes, size_t align, void *ctx);
    void *ctx;
} booster_alloc_t;
#endif

typedef booster_alloc_t bmqtt5_alloc_t;

BMQTT5_API bmqtt5_alloc_t *bmqtt5_default_alloc(void);

/* -------------------------------------------------------------------------
 * Constants, Error Codes, Packet Types, QoS, & Property IDs
 * ------------------------------------------------------------------------- */
#define BMQTT5_VARINT_MAX     268435455u
#define BMQTT5_PROTOCOL_LEVEL 5u

typedef enum bmqtt5_err {
    BMQTT5_OK = 0,
    BMQTT5_ERR_NEED_MORE,
    BMQTT5_ERR_INVALID_ARG,
    BMQTT5_ERR_OOM,
    BMQTT5_ERR_BUFFER_TOO_SMALL,
    BMQTT5_ERR_VARINT_OVERFLOW,
    BMQTT5_ERR_MALFORMED_VARINT,
    BMQTT5_ERR_INVALID_UTF8,
    BMQTT5_ERR_INVALID_TOPIC,
    BMQTT5_ERR_MALFORMED_PACKET,
    BMQTT5_ERR_PROTOCOL_ERROR,
    BMQTT5_ERR_UNKNOWN_PROPERTY,
    BMQTT5_ERR_DUPLICATE_PROPERTY,
    BMQTT5_ERR_UNSUPPORTED_VERSION
} bmqtt5_err_t;

BMQTT5_API const char *bmqtt5_err_str(bmqtt5_err_t err);

typedef enum bmqtt5_packet_type {
    BMQTT5_PKT_CONNECT     = 1,
    BMQTT5_PKT_CONNACK     = 2,
    BMQTT5_PKT_PUBLISH     = 3,
    BMQTT5_PKT_PUBACK      = 4,
    BMQTT5_PKT_PUBREC      = 5,
    BMQTT5_PKT_PUBREL      = 6,
    BMQTT5_PKT_PUBCOMP     = 7,
    BMQTT5_PKT_SUBSCRIBE   = 8,
    BMQTT5_PKT_SUBACK      = 9,
    BMQTT5_PKT_UNSUBSCRIBE = 10,
    BMQTT5_PKT_UNSUBACK    = 11,
    BMQTT5_PKT_PINGREQ     = 12,
    BMQTT5_PKT_PINGRESP    = 13,
    BMQTT5_PKT_DISCONNECT  = 14,
    BMQTT5_PKT_AUTH        = 15
} bmqtt5_packet_type_t;

BMQTT5_API const char *bmqtt5_packet_type_str(bmqtt5_packet_type_t type);

typedef enum bmqtt5_qos {
    BMQTT5_QOS_AT_MOST_ONCE  = 0,
    BMQTT5_QOS_AT_LEAST_ONCE = 1,
    BMQTT5_QOS_EXACTLY_ONCE  = 2
} bmqtt5_qos_t;

typedef enum bmqtt5_prop_id {
    BMQTT5_PROP_PAYLOAD_FORMAT_INDICATOR = 0x01,
    BMQTT5_PROP_MESSAGE_EXPIRY_INTERVAL  = 0x02,
    BMQTT5_PROP_CONTENT_TYPE             = 0x03,
    BMQTT5_PROP_RESPONSE_TOPIC           = 0x08,
    BMQTT5_PROP_CORRELATION_DATA         = 0x09,
    BMQTT5_PROP_SUBSCRIPTION_IDENTIFIER  = 0x0B,
    BMQTT5_PROP_SESSION_EXPIRY_INTERVAL  = 0x11,
    BMQTT5_PROP_ASSIGNED_CLIENT_ID       = 0x12,
    BMQTT5_PROP_SERVER_KEEP_ALIVE        = 0x13,
    BMQTT5_PROP_AUTHENTICATION_METHOD    = 0x15,
    BMQTT5_PROP_AUTHENTICATION_DATA      = 0x16,
    BMQTT5_PROP_REQUEST_PROBLEM_INFO     = 0x17,
    BMQTT5_PROP_WILL_DELAY_INTERVAL      = 0x18,
    BMQTT5_PROP_REQUEST_RESPONSE_INFO    = 0x19,
    BMQTT5_PROP_RESPONSE_INFORMATION     = 0x1A,
    BMQTT5_PROP_SERVER_REFERENCE         = 0x1C,
    BMQTT5_PROP_REASON_STRING            = 0x1F,
    BMQTT5_PROP_RECEIVE_MAXIMUM          = 0x21,
    BMQTT5_PROP_TOPIC_ALIAS_MAXIMUM      = 0x22,
    BMQTT5_PROP_TOPIC_ALIAS              = 0x23,
    BMQTT5_PROP_MAXIMUM_QOS              = 0x24,
    BMQTT5_PROP_RETAIN_AVAILABLE         = 0x25,
    BMQTT5_PROP_USER_PROPERTY            = 0x26,
    BMQTT5_PROP_MAXIMUM_PACKET_SIZE      = 0x27,
    BMQTT5_PROP_WILDCARD_SUB_AVAILABLE   = 0x28,
    BMQTT5_PROP_SUB_ID_AVAILABLE         = 0x29,
    BMQTT5_PROP_SHARED_SUB_AVAILABLE     = 0x2A
} bmqtt5_prop_id_t;

/* Common MQTT v5.0 Reason Codes */
#define BMQTT5_RC_SUCCESS                     0x00u
#define BMQTT5_RC_GRANTED_QOS_0               0x00u
#define BMQTT5_RC_GRANTED_QOS_1               0x01u
#define BMQTT5_RC_GRANTED_QOS_2               0x02u
#define BMQTT5_RC_DISCONNECT_WITH_WILL        0x04u
#define BMQTT5_RC_NO_MATCHING_SUBSCRIBERS     0x10u
#define BMQTT5_RC_CONTINUE_AUTHENTICATION     0x18u
#define BMQTT5_RC_REAUTHENTICATE              0x19u
#define BMQTT5_RC_UNSPECIFIED_ERROR           0x80u
#define BMQTT5_RC_MALFORMED_PACKET            0x81u
#define BMQTT5_RC_PROTOCOL_ERROR              0x82u
#define BMQTT5_RC_NOT_AUTHORIZED              0x87u
#define BMQTT5_RC_TOPIC_NAME_INVALID          0x90u
#define BMQTT5_RC_PACKET_ID_IN_USE            0x91u
#define BMQTT5_RC_PACKET_ID_NOT_FOUND         0x92u
#define BMQTT5_RC_RECEIVE_MAXIMUM_EXCEEDED    0x93u
#define BMQTT5_RC_TOPIC_ALIAS_INVALID         0x94u
#define BMQTT5_RC_PACKET_TOO_LARGE            0x95u

/* =========================================================================
 * 1. MQTT v5.0 Wire Primitives (Varint, UTF-8 String, Binary, String Pair)
 * ========================================================================= */
typedef struct bmqtt5_str_view {
    const char *data;
    size_t      len;
} bmqtt5_str_view_t;

typedef struct bmqtt5_bin_view {
    const uint8_t *data;
    size_t         len;
} bmqtt5_bin_view_t;

BMQTT5_API size_t       bmqtt5_varint_size(uint32_t val);
BMQTT5_API bmqtt5_err_t bmqtt5_varint_encode(
    uint32_t val,
    uint8_t *out_buf,
    size_t   out_cap,
    size_t  *out_written);
BMQTT5_API bmqtt5_err_t bmqtt5_varint_decode(
    const uint8_t *buf,
    size_t         len,
    uint32_t      *out_val,
    size_t        *out_consumed);

/* MQTT 5.0 Section 1.5.4 UTF-8 + NUL + C0/C1 control-char + non-character check */
BMQTT5_API bool         bmqtt5_utf8_is_valid(const char *str, size_t len);

BMQTT5_API bmqtt5_err_t bmqtt5_encode_utf8_str(
    const char *str,
    size_t      len,
    uint8_t    *out_buf,
    size_t      out_cap,
    size_t     *out_written);
BMQTT5_API bmqtt5_err_t bmqtt5_decode_utf8_str(
    const uint8_t     *buf,
    size_t             len,
    bmqtt5_str_view_t *out_str,
    size_t            *out_consumed);

BMQTT5_API bmqtt5_err_t bmqtt5_encode_binary(
    const void *data,
    size_t      len,
    uint8_t    *out_buf,
    size_t      out_cap,
    size_t     *out_written);
BMQTT5_API bmqtt5_err_t bmqtt5_decode_binary(
    const uint8_t     *buf,
    size_t             len,
    bmqtt5_bin_view_t *out_bin,
    size_t            *out_consumed);

BMQTT5_API bmqtt5_err_t bmqtt5_encode_string_pair(
    const char *key,
    size_t      key_len,
    const char *val,
    size_t      val_len,
    uint8_t    *out_buf,
    size_t      out_cap,
    size_t     *out_written);
BMQTT5_API bmqtt5_err_t bmqtt5_decode_string_pair(
    const uint8_t     *buf,
    size_t             len,
    bmqtt5_str_view_t *out_key,
    bmqtt5_str_view_t *out_val,
    size_t            *out_consumed);

/* =========================================================================
 * 2. MQTT v5.0 Properties Codec (`bmqtt5_props_t`)
 * ========================================================================= */
typedef struct bmqtt5_user_prop {
    char  *key;
    size_t key_len;
    char  *val;
    size_t val_len;
} bmqtt5_user_prop_t;

typedef struct bmqtt5_props {
    bmqtt5_alloc_t     *alloc;

    bool                has_payload_format_indicator;
    uint8_t             payload_format_indicator; /* 0 or 1 */

    bool                has_message_expiry_interval;
    uint32_t            message_expiry_interval;

    bool                has_content_type;
    char               *content_type;
    size_t              content_type_len;

    bool                has_response_topic;
    char               *response_topic;
    size_t              response_topic_len;

    bool                has_correlation_data;
    uint8_t            *correlation_data;
    size_t              correlation_data_len;

    /* Repeatable on PUBLISH; first entry also mirrored in `subscription_id` */
    bool                has_subscription_id;
    uint32_t            subscription_id;
    uint32_t           *subscription_ids;
    size_t              subscription_id_count;
    size_t              subscription_id_cap;

    bool                has_session_expiry_interval;
    uint32_t            session_expiry_interval;

    bool                has_assigned_client_id;
    char               *assigned_client_id;
    size_t              assigned_client_id_len;

    bool                has_server_keep_alive;
    uint16_t            server_keep_alive;

    bool                has_auth_method;
    char               *auth_method;
    size_t              auth_method_len;

    bool                has_auth_data;
    uint8_t            *auth_data;
    size_t              auth_data_len;

    bool                has_request_problem_info;
    uint8_t             request_problem_info;

    bool                has_will_delay_interval;
    uint32_t            will_delay_interval;

    bool                has_request_response_info;
    uint8_t             request_response_info;

    bool                has_response_info;
    char               *response_info;
    size_t              response_info_len;

    bool                has_server_reference;
    char               *server_reference;
    size_t              server_reference_len;

    bool                has_reason_string;
    char               *reason_string;
    size_t              reason_string_len;

    bool                has_receive_maximum;
    uint16_t            receive_maximum;

    bool                has_topic_alias_maximum;
    uint16_t            topic_alias_maximum;

    bool                has_topic_alias;
    uint16_t            topic_alias;

    bool                has_maximum_qos;
    uint8_t             maximum_qos;

    bool                has_retain_available;
    uint8_t             retain_available;

    bmqtt5_user_prop_t *user_props;
    size_t              user_prop_count;
    size_t              user_prop_cap;

    bool                has_maximum_packet_size;
    uint32_t            maximum_packet_size;

    bool                has_wildcard_sub_available;
    uint8_t             wildcard_sub_available;

    bool                has_sub_id_available;
    uint8_t             sub_id_available;

    bool                has_shared_sub_available;
    uint8_t             shared_sub_available;
} bmqtt5_props_t;

BMQTT5_API void         bmqtt5_props_init(bmqtt5_props_t *props, bmqtt5_alloc_t *alloc);
BMQTT5_API void         bmqtt5_props_clear(bmqtt5_props_t *props);
BMQTT5_API void         bmqtt5_props_destroy(bmqtt5_props_t *props);
BMQTT5_API bool         bmqtt5_props_is_empty(const bmqtt5_props_t *props);

BMQTT5_API bmqtt5_err_t bmqtt5_props_set_string(
    bmqtt5_props_t  *props,
    bmqtt5_prop_id_t id,
    const char      *str);
BMQTT5_API bmqtt5_err_t bmqtt5_props_set_string_n(
    bmqtt5_props_t  *props,
    bmqtt5_prop_id_t id,
    const char      *str,
    size_t           len);
BMQTT5_API bmqtt5_err_t bmqtt5_props_set_binary(
    bmqtt5_props_t  *props,
    bmqtt5_prop_id_t id,
    const void      *data,
    size_t           len);
BMQTT5_API bmqtt5_err_t bmqtt5_props_add_user_prop_n(
    bmqtt5_props_t *props,
    const char     *key,
    size_t          key_len,
    const char     *val,
    size_t          val_len);
BMQTT5_API bmqtt5_err_t bmqtt5_props_add_user_prop(
    bmqtt5_props_t *props,
    const char     *key,
    const char     *val);
BMQTT5_API bmqtt5_err_t bmqtt5_props_add_subscription_id(
    bmqtt5_props_t *props,
    uint32_t        sub_id);

BMQTT5_API bmqtt5_err_t bmqtt5_props_encoded_size(
    const bmqtt5_props_t *props,
    size_t               *out_body_len,
    size_t               *out_total_len);
BMQTT5_API bmqtt5_err_t bmqtt5_props_encode(
    const bmqtt5_props_t *props,
    uint8_t              *out_buf,
    size_t                out_cap,
    size_t               *out_written);
BMQTT5_API bmqtt5_err_t bmqtt5_props_decode(
    bmqtt5_props_t *props,
    const uint8_t  *buf,
    size_t          len,
    size_t         *out_consumed);

/* =========================================================================
 * 3. All 15 MQTT v5.0 Control Packets & Streaming Frame Decoder
 * ========================================================================= */

/* Incremental TCP stream packet boundary view */
typedef struct bmqtt5_frame_view {
    bmqtt5_packet_type_t type;
    uint8_t              flags;
    const uint8_t       *raw;
    size_t               raw_len;
    const uint8_t       *body;
    size_t               body_len;
} bmqtt5_frame_view_t;

/*
 * Inspects `buf[0..len)` for the next complete MQTT v5.0 control packet frame.
 *   - `BMQTT5_OK`: complete packet found; `*out_frame` views `buf[0..*out_consumed)`.
 *   - `BMQTT5_ERR_NEED_MORE`: partial fixed header or payload (`*out_consumed = 0`).
 *   - `BMQTT5_ERR_MALFORMED_*`: invalid packet type/flags or malformed varint.
 */
BMQTT5_API bmqtt5_err_t bmqtt5_frame_next(
    const uint8_t       *buf,
    size_t               len,
    bmqtt5_frame_view_t *out_frame,
    size_t              *out_consumed);

/* 3.1 CONNECT (Type 1) */
typedef struct bmqtt5_connect_pkt {
    bmqtt5_alloc_t *alloc;
    bool            clean_start;
    uint16_t        keep_alive;
    char           *client_id;
    size_t          client_id_len;
    bmqtt5_props_t  props;

    bool            has_will;
    bmqtt5_qos_t    will_qos;
    bool            will_retain;
    bmqtt5_props_t  will_props;
    char           *will_topic;
    size_t          will_topic_len;
    uint8_t        *will_payload;
    size_t          will_payload_len;

    bool            has_username;
    char           *username;
    size_t          username_len;

    bool            has_password;
    uint8_t        *password;
    size_t          password_len;
} bmqtt5_connect_pkt_t;

BMQTT5_API void         bmqtt5_connect_pkt_init(bmqtt5_connect_pkt_t *pkt, bmqtt5_alloc_t *alloc);
BMQTT5_API void         bmqtt5_connect_pkt_destroy(bmqtt5_connect_pkt_t *pkt);
BMQTT5_API bmqtt5_err_t bmqtt5_encode_connect(
    const bmqtt5_connect_pkt_t *pkt,
    uint8_t                    *out_buf,
    size_t                      out_cap,
    size_t                     *out_len);
BMQTT5_API bmqtt5_err_t bmqtt5_decode_connect(
    bmqtt5_connect_pkt_t *pkt,
    const uint8_t        *buf,
    size_t                len,
    size_t               *out_consumed);

/* 3.2 CONNACK (Type 2) */
typedef struct bmqtt5_connack_pkt {
    bool           session_present;
    uint8_t        reason_code;
    bmqtt5_props_t props;
} bmqtt5_connack_pkt_t;

BMQTT5_API void         bmqtt5_connack_pkt_init(bmqtt5_connack_pkt_t *pkt, bmqtt5_alloc_t *alloc);
BMQTT5_API void         bmqtt5_connack_pkt_destroy(bmqtt5_connack_pkt_t *pkt);
BMQTT5_API bmqtt5_err_t bmqtt5_encode_connack(
    const bmqtt5_connack_pkt_t *pkt,
    uint8_t                    *out_buf,
    size_t                      out_cap,
    size_t                     *out_len);
BMQTT5_API bmqtt5_err_t bmqtt5_decode_connack(
    bmqtt5_connack_pkt_t *pkt,
    const uint8_t        *buf,
    size_t                len,
    size_t               *out_consumed);

/* 3.3 PUBLISH (Type 3) */
typedef struct bmqtt5_publish_pkt {
    bmqtt5_alloc_t *alloc;
    bool            dup;
    bmqtt5_qos_t    qos;
    bool            retain;
    char           *topic;
    size_t          topic_len;
    uint16_t        packet_id; /* Required (`1..65535`) when `qos > 0` */
    bmqtt5_props_t  props;
    uint8_t        *payload;
    size_t          payload_len;
} bmqtt5_publish_pkt_t;

BMQTT5_API void         bmqtt5_publish_pkt_init(bmqtt5_publish_pkt_t *pkt, bmqtt5_alloc_t *alloc);
BMQTT5_API void         bmqtt5_publish_pkt_destroy(bmqtt5_publish_pkt_t *pkt);
BMQTT5_API bmqtt5_err_t bmqtt5_encode_publish(
    const bmqtt5_publish_pkt_t *pkt,
    uint8_t                    *out_buf,
    size_t                      out_cap,
    size_t                     *out_len);
BMQTT5_API bmqtt5_err_t bmqtt5_decode_publish(
    bmqtt5_publish_pkt_t *pkt,
    const uint8_t        *buf,
    size_t                len,
    size_t               *out_consumed);

/* 3.4 - 3.7 PUBACK (4), PUBREC (5), PUBREL (6, flags=0x02), PUBCOMP (7) */
typedef struct bmqtt5_ack_pkt {
    uint16_t       packet_id;
    uint8_t        reason_code;
    bmqtt5_props_t props;
} bmqtt5_ack_pkt_t;

BMQTT5_API void         bmqtt5_ack_pkt_init(bmqtt5_ack_pkt_t *pkt, bmqtt5_alloc_t *alloc);
BMQTT5_API void         bmqtt5_ack_pkt_destroy(bmqtt5_ack_pkt_t *pkt);

BMQTT5_API bmqtt5_err_t bmqtt5_encode_puback(
    const bmqtt5_ack_pkt_t *pkt, uint8_t *out_buf, size_t out_cap, size_t *out_len);
BMQTT5_API bmqtt5_err_t bmqtt5_decode_puback(
    bmqtt5_ack_pkt_t *pkt, const uint8_t *buf, size_t len, size_t *out_consumed);

BMQTT5_API bmqtt5_err_t bmqtt5_encode_pubrec(
    const bmqtt5_ack_pkt_t *pkt, uint8_t *out_buf, size_t out_cap, size_t *out_len);
BMQTT5_API bmqtt5_err_t bmqtt5_decode_pubrec(
    bmqtt5_ack_pkt_t *pkt, const uint8_t *buf, size_t len, size_t *out_consumed);

BMQTT5_API bmqtt5_err_t bmqtt5_encode_pubrel(
    const bmqtt5_ack_pkt_t *pkt, uint8_t *out_buf, size_t out_cap, size_t *out_len);
BMQTT5_API bmqtt5_err_t bmqtt5_decode_pubrel(
    bmqtt5_ack_pkt_t *pkt, const uint8_t *buf, size_t len, size_t *out_consumed);

BMQTT5_API bmqtt5_err_t bmqtt5_encode_pubcomp(
    const bmqtt5_ack_pkt_t *pkt, uint8_t *out_buf, size_t out_cap, size_t *out_len);
BMQTT5_API bmqtt5_err_t bmqtt5_decode_pubcomp(
    bmqtt5_ack_pkt_t *pkt, const uint8_t *buf, size_t len, size_t *out_consumed);

/* 3.8 SUBSCRIBE (Type 8, flags=0x02) & 3.9 SUBACK (Type 9) */
typedef struct bmqtt5_sub_entry {
    char        *topic_filter;
    size_t       topic_filter_len;
    bmqtt5_qos_t max_qos;
    bool         no_local;
    bool         retain_as_published;
    uint8_t      retain_handling; /* 0, 1, or 2 */
} bmqtt5_sub_entry_t;

typedef struct bmqtt5_subscribe_pkt {
    bmqtt5_alloc_t     *alloc;
    uint16_t            packet_id;
    bmqtt5_props_t      props;
    bmqtt5_sub_entry_t *subs;
    size_t              sub_count;
    size_t              sub_cap;
} bmqtt5_subscribe_pkt_t;

BMQTT5_API void         bmqtt5_subscribe_pkt_init(bmqtt5_subscribe_pkt_t *pkt, bmqtt5_alloc_t *alloc);
BMQTT5_API void         bmqtt5_subscribe_pkt_destroy(bmqtt5_subscribe_pkt_t *pkt);
BMQTT5_API bmqtt5_err_t bmqtt5_subscribe_add(
    bmqtt5_subscribe_pkt_t *pkt,
    const char             *topic_filter,
    bmqtt5_qos_t            max_qos,
    bool                    no_local,
    bool                    retain_as_published,
    uint8_t                 retain_handling);
BMQTT5_API bmqtt5_err_t bmqtt5_encode_subscribe(
    const bmqtt5_subscribe_pkt_t *pkt, uint8_t *out_buf, size_t out_cap, size_t *out_len);
BMQTT5_API bmqtt5_err_t bmqtt5_decode_subscribe(
    bmqtt5_subscribe_pkt_t *pkt, const uint8_t *buf, size_t len, size_t *out_consumed);

typedef struct bmqtt5_suback_pkt {
    bmqtt5_alloc_t *alloc;
    uint16_t        packet_id;
    bmqtt5_props_t  props;
    uint8_t        *reason_codes;
    size_t          reason_count;
} bmqtt5_suback_pkt_t;

BMQTT5_API void         bmqtt5_suback_pkt_init(bmqtt5_suback_pkt_t *pkt, bmqtt5_alloc_t *alloc);
BMQTT5_API void         bmqtt5_suback_pkt_destroy(bmqtt5_suback_pkt_t *pkt);
BMQTT5_API bmqtt5_err_t bmqtt5_encode_suback(
    const bmqtt5_suback_pkt_t *pkt, uint8_t *out_buf, size_t out_cap, size_t *out_len);
BMQTT5_API bmqtt5_err_t bmqtt5_decode_suback(
    bmqtt5_suback_pkt_t *pkt, const uint8_t *buf, size_t len, size_t *out_consumed);

/* 3.10 UNSUBSCRIBE (Type 10, flags=0x02) & 3.11 UNSUBACK (Type 11) */
typedef struct bmqtt5_topic_item {
    char  *filter;
    size_t filter_len;
} bmqtt5_topic_item_t;

typedef struct bmqtt5_unsubscribe_pkt {
    bmqtt5_alloc_t      *alloc;
    uint16_t             packet_id;
    bmqtt5_props_t       props;
    bmqtt5_topic_item_t *topics;
    size_t               topic_count;
    size_t               topic_cap;
} bmqtt5_unsubscribe_pkt_t;

BMQTT5_API void         bmqtt5_unsubscribe_pkt_init(bmqtt5_unsubscribe_pkt_t *pkt, bmqtt5_alloc_t *alloc);
BMQTT5_API void         bmqtt5_unsubscribe_pkt_destroy(bmqtt5_unsubscribe_pkt_t *pkt);
BMQTT5_API bmqtt5_err_t bmqtt5_unsubscribe_add(bmqtt5_unsubscribe_pkt_t *pkt, const char *topic_filter);
BMQTT5_API bmqtt5_err_t bmqtt5_encode_unsubscribe(
    const bmqtt5_unsubscribe_pkt_t *pkt, uint8_t *out_buf, size_t out_cap, size_t *out_len);
BMQTT5_API bmqtt5_err_t bmqtt5_decode_unsubscribe(
    bmqtt5_unsubscribe_pkt_t *pkt, const uint8_t *buf, size_t len, size_t *out_consumed);

typedef bmqtt5_suback_pkt_t bmqtt5_unsuback_pkt_t;

BMQTT5_API void         bmqtt5_unsuback_pkt_init(bmqtt5_unsuback_pkt_t *pkt, bmqtt5_alloc_t *alloc);
BMQTT5_API void         bmqtt5_unsuback_pkt_destroy(bmqtt5_unsuback_pkt_t *pkt);
BMQTT5_API bmqtt5_err_t bmqtt5_encode_unsuback(
    const bmqtt5_unsuback_pkt_t *pkt, uint8_t *out_buf, size_t out_cap, size_t *out_len);
BMQTT5_API bmqtt5_err_t bmqtt5_decode_unsuback(
    bmqtt5_unsuback_pkt_t *pkt, const uint8_t *buf, size_t len, size_t *out_consumed);

/* 3.12 PINGREQ (Type 12) & 3.13 PINGRESP (Type 13) */
BMQTT5_API bmqtt5_err_t bmqtt5_encode_pingreq(uint8_t *out_buf, size_t out_cap, size_t *out_len);
BMQTT5_API bmqtt5_err_t bmqtt5_decode_pingreq(const uint8_t *buf, size_t len, size_t *out_consumed);
BMQTT5_API bmqtt5_err_t bmqtt5_encode_pingresp(uint8_t *out_buf, size_t out_cap, size_t *out_len);
BMQTT5_API bmqtt5_err_t bmqtt5_decode_pingresp(const uint8_t *buf, size_t len, size_t *out_consumed);

/* 3.14 DISCONNECT (Type 14) & 3.15 AUTH (Type 15) */
typedef struct bmqtt5_status_pkt {
    uint8_t        reason_code;
    bmqtt5_props_t props;
} bmqtt5_status_pkt_t;

BMQTT5_API void         bmqtt5_status_pkt_init(bmqtt5_status_pkt_t *pkt, bmqtt5_alloc_t *alloc);
BMQTT5_API void         bmqtt5_status_pkt_destroy(bmqtt5_status_pkt_t *pkt);

BMQTT5_API bmqtt5_err_t bmqtt5_encode_disconnect(
    const bmqtt5_status_pkt_t *pkt, uint8_t *out_buf, size_t out_cap, size_t *out_len);
BMQTT5_API bmqtt5_err_t bmqtt5_decode_disconnect(
    bmqtt5_status_pkt_t *pkt, const uint8_t *buf, size_t len, size_t *out_consumed);

BMQTT5_API bmqtt5_err_t bmqtt5_encode_auth(
    const bmqtt5_status_pkt_t *pkt, uint8_t *out_buf, size_t out_cap, size_t *out_len);
BMQTT5_API bmqtt5_err_t bmqtt5_decode_auth(
    bmqtt5_status_pkt_t *pkt, const uint8_t *buf, size_t len, size_t *out_consumed);

/* =========================================================================
 * 4. Topic Filter Matcher, Packet-ID Pool, & Topic-Alias Session Helpers
 * ========================================================================= */
BMQTT5_API bool bmqtt5_topic_is_valid_pub_n(const char *topic, size_t len);
BMQTT5_API bool bmqtt5_topic_is_valid_pub(const char *topic);
BMQTT5_API bool bmqtt5_topic_is_valid_filter_n(const char *filter, size_t len);
BMQTT5_API bool bmqtt5_topic_is_valid_filter(const char *filter);
BMQTT5_API bool bmqtt5_topic_matches_n(
    const char *filter,
    size_t      filter_len,
    const char *topic,
    size_t      topic_len);
BMQTT5_API bool bmqtt5_topic_matches(const char *filter, const char *topic);

/* Compact 65535 Packet-ID Bitmap + Ring Cursor (`1..65535`) */
typedef struct bmqtt5_pid_pool {
    uint64_t bits[1024]; /* 65536 bits; bit 0 is permanently reserved */
    uint16_t cursor;
    uint16_t in_use;
    uint16_t receive_max;
} bmqtt5_pid_pool_t;

BMQTT5_API void     bmqtt5_pid_pool_init(bmqtt5_pid_pool_t *pool, uint16_t receive_maximum);
BMQTT5_API void     bmqtt5_pid_pool_reset(bmqtt5_pid_pool_t *pool, uint16_t receive_maximum);
BMQTT5_API uint16_t bmqtt5_pid_acquire(bmqtt5_pid_pool_t *pool);
BMQTT5_API bool     bmqtt5_pid_release(bmqtt5_pid_pool_t *pool, uint16_t packet_id);
BMQTT5_API bool     bmqtt5_pid_is_in_use(const bmqtt5_pid_pool_t *pool, uint16_t packet_id);
BMQTT5_API uint16_t bmqtt5_pid_in_use_count(const bmqtt5_pid_pool_t *pool);

/* MQTT v5.0 Topic Alias Table (`1 .. max_alias`) */
typedef struct bmqtt5_alias_slot {
    char  *topic;
    size_t topic_len;
} bmqtt5_alias_slot_t;

typedef struct bmqtt5_alias_table {
    bmqtt5_alloc_t      *alloc;
    uint16_t             max_alias;
    bmqtt5_alias_slot_t *slots; /* Indexed `0 .. max_alias - 1` for alias `1 .. max_alias` */
} bmqtt5_alias_table_t;

BMQTT5_API bool         bmqtt5_alias_table_init(
    bmqtt5_alias_table_t *tbl,
    uint16_t              max_alias,
    bmqtt5_alloc_t       *alloc);
BMQTT5_API void         bmqtt5_alias_table_clear(bmqtt5_alias_table_t *tbl);
BMQTT5_API void         bmqtt5_alias_table_destroy(bmqtt5_alias_table_t *tbl);
BMQTT5_API bmqtt5_err_t bmqtt5_alias_set(
    bmqtt5_alias_table_t *tbl,
    uint16_t              alias,
    const char           *topic,
    size_t                topic_len);
BMQTT5_API const char  *bmqtt5_alias_get(
    const bmqtt5_alias_table_t *tbl,
    uint16_t                    alias,
    size_t                     *out_len);
BMQTT5_API bmqtt5_err_t bmqtt5_alias_resolve_rx(
    bmqtt5_alias_table_t *tbl,
    bmqtt5_publish_pkt_t *pub);

#if defined(__unix__) || defined(__APPLE__)
BMQTT5_API bool bmqtt5_socketpair_nonblock(int out_fds[2]);
#endif

#ifdef __cplusplus
}
#endif

#endif /* BMQTT5_H_INCLUDED */
