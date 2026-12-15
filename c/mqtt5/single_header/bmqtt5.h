/*
 * single_header/bmqtt5.h - Single-Header Pure C11 Boost.MQTT5 Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BMQTT5_IMPLEMENTATION
 *       #include "bmqtt5.h"
 *     In all other files:
 *       #include "bmqtt5.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BMQTT5_HEADER_ONLY
 *       #include "bmqtt5.h"
 */
#ifdef BMQTT5_HEADER_ONLY
#  ifndef BMQTT5_STATIC
#    define BMQTT5_STATIC
#  endif
#  ifndef BMQTT5_IMPLEMENTATION
#    define BMQTT5_IMPLEMENTATION
#  endif
#endif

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

#ifdef BMQTT5_IMPLEMENTATION
#ifndef BMQTT5_IMPLEMENTATION_INCLUDED
#define BMQTT5_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BMQTT5_AMALGAMATED 1

/* --- Begin bmqtt5_internal.h --- */
/*
 * bmqtt5_internal.h - Internal helpers for pure C11 Boost.MQTT5 port
 */

#ifndef BMQTT5_INTERNAL_H_INCLUDED
#define BMQTT5_INTERNAL_H_INCLUDED

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef BMQTT5_INTERNAL
#  if defined(BMQTT5_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BMQTT5_INTERNAL static __attribute__((unused))
#    else
#      define BMQTT5_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BMQTT5_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BMQTT5_INTERNAL
#  endif
#endif

#define BMQTT5_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

static inline bmqtt5_alloc_t *bmqtt5_resolve_alloc(bmqtt5_alloc_t *a) {
    return a ? a : bmqtt5_default_alloc();
}

static inline void *bmqtt5_mem_alloc(bmqtt5_alloc_t *a, size_t bytes) {
    if (bytes == 0u) bytes = 1u;
    return a->alloc_fn(bytes, BMQTT5_DEFAULT_ALIGN, a->ctx);
}

static inline void bmqtt5_mem_free(bmqtt5_alloc_t *a, void *ptr, size_t bytes) {
    if (!ptr) return;
    if (bytes == 0u) bytes = 1u;
    a->free_fn(ptr, bytes, BMQTT5_DEFAULT_ALIGN, a->ctx);
}

static inline void bmqtt5_put_u16_be(uint8_t *dst, uint16_t v) {
    dst[0] = (uint8_t)((v >> 8) & 0xFFu);
    dst[1] = (uint8_t)(v & 0xFFu);
}

static inline uint16_t bmqtt5_get_u16_be(const uint8_t *src) {
    return (uint16_t)(((uint16_t)src[0] << 8) | (uint16_t)src[1]);
}

static inline void bmqtt5_put_u32_be(uint8_t *dst, uint32_t v) {
    dst[0] = (uint8_t)((v >> 24) & 0xFFu);
    dst[1] = (uint8_t)((v >> 16) & 0xFFu);
    dst[2] = (uint8_t)((v >> 8) & 0xFFu);
    dst[3] = (uint8_t)(v & 0xFFu);
}

static inline uint32_t bmqtt5_get_u32_be(const uint8_t *src) {
    return ((uint32_t)src[0] << 24) |
           ((uint32_t)src[1] << 16) |
           ((uint32_t)src[2] << 8)  |
           (uint32_t)src[3];
}

static inline bool bmqtt5_dup_str(
    bmqtt5_alloc_t *a,
    const char     *src,
    size_t          len,
    char          **out_ptr,
    size_t         *out_len) {
    char *p = (char *)bmqtt5_mem_alloc(a, len + 1u);
    if (!p) return false;
    if (len > 0u && src) {
        memcpy(p, src, len);
    }
    p[len]   = '\0';
    *out_ptr = p;
    *out_len = len;
    return true;
}

static inline bool bmqtt5_dup_bin(
    bmqtt5_alloc_t *a,
    const void     *src,
    size_t          len,
    uint8_t       **out_ptr,
    size_t         *out_len) {
    uint8_t *p = (uint8_t *)bmqtt5_mem_alloc(a, len == 0u ? 1u : len);
    if (!p) return false;
    if (len > 0u && src) {
        memcpy(p, src, len);
    }
    *out_ptr = p;
    *out_len = len;
    return true;
}

BMQTT5_INTERNAL bmqtt5_err_t bmqtt5_check_fixed_flags(bmqtt5_packet_type_t type, uint8_t flags);

#endif /* BMQTT5_INTERNAL_H_INCLUDED */
/* --- End bmqtt5_internal.h --- */

/* --- Begin bmqtt5_primitives.c --- */
/*
 * bmqtt5_primitives.c - MQTT v5.0 Wire Primitives, UTF-8 Rules & Properties Codec
 */


/* -------------------------------------------------------------------------
 * Default Allocator (`malloc` / `free` backed `booster_alloc_t`)
 * ------------------------------------------------------------------------- */
static void *bmqtt5_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)align;
    (void)ctx;
    return malloc(bytes == 0u ? 1u : bytes);
}

static void bmqtt5_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)align;
    (void)ctx;
    free(ptr);
}

static bmqtt5_alloc_t bmqtt5_g_default_alloc = {
    bmqtt5_default_alloc_fn,
    bmqtt5_default_free_fn,
    NULL
};

BMQTT5_API bmqtt5_alloc_t *bmqtt5_default_alloc(void) {
    return &bmqtt5_g_default_alloc;
}

/* -------------------------------------------------------------------------
 * Error & Packet Type Descriptions
 * ------------------------------------------------------------------------- */
BMQTT5_API const char *bmqtt5_err_str(bmqtt5_err_t err) {
    switch (err) {
        case BMQTT5_OK:                     return "OK";
        case BMQTT5_ERR_NEED_MORE:          return "Need more input bytes";
        case BMQTT5_ERR_INVALID_ARG:        return "Invalid argument";
        case BMQTT5_ERR_OOM:                return "Out of memory";
        case BMQTT5_ERR_BUFFER_TOO_SMALL:   return "Output buffer too small";
        case BMQTT5_ERR_VARINT_OVERFLOW:    return "Variable Byte Integer exceeds 268435455";
        case BMQTT5_ERR_MALFORMED_VARINT:   return "Malformed or overlong Variable Byte Integer";
        case BMQTT5_ERR_INVALID_UTF8:       return "Invalid MQTT 5.0 UTF-8 string";
        case BMQTT5_ERR_INVALID_TOPIC:      return "Invalid MQTT 5.0 topic name or filter";
        case BMQTT5_ERR_MALFORMED_PACKET:   return "Malformed MQTT 5.0 control packet";
        case BMQTT5_ERR_PROTOCOL_ERROR:     return "MQTT 5.0 protocol error";
        case BMQTT5_ERR_UNKNOWN_PROPERTY:   return "Unknown MQTT 5.0 property identifier";
        case BMQTT5_ERR_DUPLICATE_PROPERTY: return "Duplicate non-repeatable MQTT 5.0 property";
        case BMQTT5_ERR_UNSUPPORTED_VERSION:return "Unsupported MQTT protocol version";
        default:                            return "Unknown error";
    }
}

BMQTT5_API const char *bmqtt5_packet_type_str(bmqtt5_packet_type_t type) {
    switch (type) {
        case BMQTT5_PKT_CONNECT:     return "CONNECT";
        case BMQTT5_PKT_CONNACK:     return "CONNACK";
        case BMQTT5_PKT_PUBLISH:     return "PUBLISH";
        case BMQTT5_PKT_PUBACK:      return "PUBACK";
        case BMQTT5_PKT_PUBREC:      return "PUBREC";
        case BMQTT5_PKT_PUBREL:      return "PUBREL";
        case BMQTT5_PKT_PUBCOMP:     return "PUBCOMP";
        case BMQTT5_PKT_SUBSCRIBE:   return "SUBSCRIBE";
        case BMQTT5_PKT_SUBACK:      return "SUBACK";
        case BMQTT5_PKT_UNSUBSCRIBE: return "UNSUBSCRIBE";
        case BMQTT5_PKT_UNSUBACK:    return "UNSUBACK";
        case BMQTT5_PKT_PINGREQ:     return "PINGREQ";
        case BMQTT5_PKT_PINGRESP:    return "PINGRESP";
        case BMQTT5_PKT_DISCONNECT:  return "DISCONNECT";
        case BMQTT5_PKT_AUTH:        return "AUTH";
        default:                     return "UNKNOWN";
    }
}

/* =========================================================================
 * 1. Variable Byte Integer (`1..4` bytes, `0..268,435,455`)
 * ========================================================================= */
BMQTT5_API size_t bmqtt5_varint_size(uint32_t val) {
    if (val < 128u)       return 1u;
    if (val < 16384u)     return 2u;
    if (val < 2097152u)   return 3u;
    if (val <= BMQTT5_VARINT_MAX) return 4u;
    return 0u;
}

BMQTT5_API bmqtt5_err_t bmqtt5_varint_encode(
    uint32_t val,
    uint8_t *out_buf,
    size_t   out_cap,
    size_t  *out_written) {
    if (out_written) *out_written = 0u;
    if (val > BMQTT5_VARINT_MAX) {
        return BMQTT5_ERR_VARINT_OVERFLOW;
    }
    size_t need = bmqtt5_varint_size(val);
    if (out_written) *out_written = need;
    if (!out_buf && out_cap == 0u) {
        return BMQTT5_OK;
    }
    if (!out_buf || out_cap < need) {
        return BMQTT5_ERR_BUFFER_TOO_SMALL;
    }
    size_t i = 0u;
    do {
        uint8_t encoded = (uint8_t)(val & 0x7Fu);
        val >>= 7;
        if (val > 0u) {
            encoded |= 0x80u;
        }
        out_buf[i++] = encoded;
    } while (val > 0u);
    return BMQTT5_OK;
}

BMQTT5_API bmqtt5_err_t bmqtt5_varint_decode(
    const uint8_t *buf,
    size_t         len,
    uint32_t      *out_val,
    size_t        *out_consumed) {
    if (out_val)      *out_val      = 0u;
    if (out_consumed) *out_consumed = 0u;
    if (!out_val || !out_consumed || (!buf && len > 0u)) {
        return BMQTT5_ERR_INVALID_ARG;
    }
    if (len == 0u) {
        return BMQTT5_ERR_NEED_MORE;
    }

    uint32_t value = 0u;
    uint32_t shift = 0u;
    for (size_t i = 0u; i < 4u; ++i) {
        if (i >= len) {
            return BMQTT5_ERR_NEED_MORE;
        }
        uint8_t b = buf[i];
        value |= ((uint32_t)(b & 0x7Fu)) << shift;
        if ((b & 0x80u) == 0u) {
            size_t used = i + 1u;
            /* Reject overlong non-minimal encodings (e.g. `80 00` for `0`) */
            if (used != bmqtt5_varint_size(value)) {
                return BMQTT5_ERR_MALFORMED_VARINT;
            }
            *out_val      = value;
            *out_consumed = used;
            return BMQTT5_OK;
        }
        shift += 7u;
    }

    /* 4th byte still had continuation bit 0x80 set -> malformed per MQTT 5.0 */
    return BMQTT5_ERR_MALFORMED_VARINT;
}

/* =========================================================================
 * 2. OASIS MQTT v5.0 Section 1.5.4 UTF-8, Binary, & String-Pair Codecs
 * ========================================================================= */
BMQTT5_API bool bmqtt5_utf8_is_valid(const char *str, size_t len) {
    if (len > 65535u) return false;
    if (len == 0u) return true;
    if (!str) return false;

    const uint8_t *s = (const uint8_t *)str;
    size_t i = 0u;
    while (i < len) {
        uint8_t b0 = s[i];
        uint32_t cp = 0u;

        if (b0 < 0x80u) {
            cp = b0;
            i += 1u;
        } else if ((b0 & 0xE0u) == 0xC0u) {
            if (i + 1u >= len) return false;
            uint8_t b1 = s[i + 1u];
            if ((b1 & 0xC0u) != 0x80u) return false;
            cp = (((uint32_t)(b0 & 0x1Fu)) << 6) | (uint32_t)(b1 & 0x3Fu);
            if (cp < 0x80u) return false; /* Overlong 2-byte sequence */
            i += 2u;
        } else if ((b0 & 0xF0u) == 0xE0u) {
            if (i + 2u >= len) return false;
            uint8_t b1 = s[i + 1u];
            uint8_t b2 = s[i + 2u];
            if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u) return false;
            cp = (((uint32_t)(b0 & 0x0Fu)) << 12) |
                 (((uint32_t)(b1 & 0x3Fu)) << 6)  |
                 (uint32_t)(b2 & 0x3Fu);
            if (cp < 0x800u) return false; /* Overlong 3-byte sequence */
            if (cp >= 0xD800u && cp <= 0xDFFFu) return false; /* UTF-16 surrogates */
            i += 3u;
        } else if ((b0 & 0xF8u) == 0xF0u) {
            if (i + 3u >= len) return false;
            uint8_t b1 = s[i + 1u];
            uint8_t b2 = s[i + 2u];
            uint8_t b3 = s[i + 3u];
            if ((b1 & 0xC0u) != 0x80u ||
                (b2 & 0xC0u) != 0x80u ||
                (b3 & 0xC0u) != 0x80u) {
                return false;
            }
            cp = (((uint32_t)(b0 & 0x07u)) << 18) |
                 (((uint32_t)(b1 & 0x3Fu)) << 12) |
                 (((uint32_t)(b2 & 0x3Fu)) << 6)  |
                 (uint32_t)(b3 & 0x3Fu);
            if (cp < 0x10000u || cp > 0x10FFFFu) return false;
            i += 4u;
        } else {
            return false;
        }

        /* MQTT 5.0 Section 1.5.4: forbid U+0000, C0/C1 control chars, & non-characters */
        if (cp <= 0x001Fu) return false;
        if (cp >= 0x007Fu && cp <= 0x009Fu) return false;
        if (cp >= 0xFDD0u && cp <= 0xFDEFu) return false;
        if ((cp & 0xFFFEu) == 0xFFFEu) return false;
    }
    return true;
}

BMQTT5_API bmqtt5_err_t bmqtt5_encode_utf8_str(
    const char *str,
    size_t      len,
    uint8_t    *out_buf,
    size_t      out_cap,
    size_t     *out_written) {
    if (out_written) *out_written = 0u;
    if ((len > 0u && !str) || len > 65535u) return BMQTT5_ERR_INVALID_ARG;
    if (!bmqtt5_utf8_is_valid(str, len)) return BMQTT5_ERR_INVALID_UTF8;

    size_t need = 2u + len;
    if (out_written) *out_written = need;
    if (!out_buf && out_cap == 0u) return BMQTT5_OK;
    if (!out_buf || out_cap < need) return BMQTT5_ERR_BUFFER_TOO_SMALL;

    bmqtt5_put_u16_be(out_buf, (uint16_t)len);
    if (len > 0u) {
        memcpy(out_buf + 2u, str, len);
    }
    return BMQTT5_OK;
}

BMQTT5_API bmqtt5_err_t bmqtt5_decode_utf8_str(
    const uint8_t     *buf,
    size_t             len,
    bmqtt5_str_view_t *out_str,
    size_t            *out_consumed) {
    if (out_consumed) *out_consumed = 0u;
    if (!out_str || !out_consumed || (!buf && len > 0u)) return BMQTT5_ERR_INVALID_ARG;
    if (len < 2u) return BMQTT5_ERR_NEED_MORE;

    uint16_t slen = bmqtt5_get_u16_be(buf);
    if (len < 2u + (size_t)slen) return BMQTT5_ERR_NEED_MORE;

    const char *sptr = (const char *)(buf + 2u);
    if (!bmqtt5_utf8_is_valid(sptr, (size_t)slen)) {
        return BMQTT5_ERR_INVALID_UTF8;
    }
    out_str->data = sptr;
    out_str->len  = (size_t)slen;
    *out_consumed = 2u + (size_t)slen;
    return BMQTT5_OK;
}

BMQTT5_API bmqtt5_err_t bmqtt5_encode_binary(
    const void *data,
    size_t      len,
    uint8_t    *out_buf,
    size_t      out_cap,
    size_t     *out_written) {
    if (out_written) *out_written = 0u;
    if ((len > 0u && !data) || len > 65535u) return BMQTT5_ERR_INVALID_ARG;

    size_t need = 2u + len;
    if (out_written) *out_written = need;
    if (!out_buf && out_cap == 0u) return BMQTT5_OK;
    if (!out_buf || out_cap < need) return BMQTT5_ERR_BUFFER_TOO_SMALL;

    bmqtt5_put_u16_be(out_buf, (uint16_t)len);
    if (len > 0u) {
        memcpy(out_buf + 2u, data, len);
    }
    return BMQTT5_OK;
}

BMQTT5_API bmqtt5_err_t bmqtt5_decode_binary(
    const uint8_t     *buf,
    size_t             len,
    bmqtt5_bin_view_t *out_bin,
    size_t            *out_consumed) {
    if (out_consumed) *out_consumed = 0u;
    if (!out_bin || !out_consumed || (!buf && len > 0u)) return BMQTT5_ERR_INVALID_ARG;
    if (len < 2u) return BMQTT5_ERR_NEED_MORE;

    uint16_t blen = bmqtt5_get_u16_be(buf);
    if (len < 2u + (size_t)blen) return BMQTT5_ERR_NEED_MORE;

    out_bin->data = buf + 2u;
    out_bin->len  = (size_t)blen;
    *out_consumed = 2u + (size_t)blen;
    return BMQTT5_OK;
}

BMQTT5_API bmqtt5_err_t bmqtt5_encode_string_pair(
    const char *key,
    size_t      key_len,
    const char *val,
    size_t      val_len,
    uint8_t    *out_buf,
    size_t      out_cap,
    size_t     *out_written) {
    if (out_written) *out_written = 0u;
    if ((key_len > 0u && !key) || (val_len > 0u && !val)) return BMQTT5_ERR_INVALID_ARG;
    if (key_len > 65535u || val_len > 65535u) return BMQTT5_ERR_INVALID_ARG;
    if (!bmqtt5_utf8_is_valid(key, key_len) || !bmqtt5_utf8_is_valid(val, val_len)) {
        return BMQTT5_ERR_INVALID_UTF8;
    }

    size_t need = 4u + key_len + val_len;
    if (out_written) *out_written = need;
    if (!out_buf && out_cap == 0u) return BMQTT5_OK;
    if (!out_buf || out_cap < need) return BMQTT5_ERR_BUFFER_TOO_SMALL;

    size_t w1 = 0u, w2 = 0u;
    (void)bmqtt5_encode_utf8_str(key, key_len, out_buf, out_cap, &w1);
    (void)bmqtt5_encode_utf8_str(val, val_len, out_buf + w1, out_cap - w1, &w2);
    return BMQTT5_OK;
}

BMQTT5_API bmqtt5_err_t bmqtt5_decode_string_pair(
    const uint8_t     *buf,
    size_t             len,
    bmqtt5_str_view_t *out_key,
    bmqtt5_str_view_t *out_val,
    size_t            *out_consumed) {
    if (out_consumed) *out_consumed = 0u;
    if (!out_key || !out_val || !out_consumed) return BMQTT5_ERR_INVALID_ARG;

    size_t c1 = 0u, c2 = 0u;
    bmqtt5_err_t err = bmqtt5_decode_utf8_str(buf, len, out_key, &c1);
    if (err != BMQTT5_OK) return err;
    err = bmqtt5_decode_utf8_str(buf + c1, len - c1, out_val, &c2);
    if (err != BMQTT5_OK) return err;

    *out_consumed = c1 + c2;
    return BMQTT5_OK;
}

/* =========================================================================
 * 3. MQTT v5.0 Properties Codec (`bmqtt5_props_t`)
 * ========================================================================= */
BMQTT5_API void bmqtt5_props_init(bmqtt5_props_t *props, bmqtt5_alloc_t *alloc) {
    if (!props) return;
    memset(props, 0, sizeof(*props));
    props->alloc = bmqtt5_resolve_alloc(alloc);
}

static void bmqtt5_free_str_field(bmqtt5_alloc_t *a, char **ptr, size_t *len, bool *has) {
    if (*ptr) {
        bmqtt5_mem_free(a, *ptr, *len + 1u);
        *ptr = NULL;
    }
    *len = 0u;
    *has = false;
}

static void bmqtt5_free_bin_field(bmqtt5_alloc_t *a, uint8_t **ptr, size_t *len, bool *has) {
    if (*ptr) {
        bmqtt5_mem_free(a, *ptr, *len == 0u ? 1u : *len);
        *ptr = NULL;
    }
    *len = 0u;
    *has = false;
}

BMQTT5_API void bmqtt5_props_clear(bmqtt5_props_t *props) {
    if (!props) return;
    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(props->alloc);

    bmqtt5_free_str_field(a, &props->content_type, &props->content_type_len, &props->has_content_type);
    bmqtt5_free_str_field(a, &props->response_topic, &props->response_topic_len, &props->has_response_topic);
    bmqtt5_free_bin_field(a, &props->correlation_data, &props->correlation_data_len, &props->has_correlation_data);
    bmqtt5_free_str_field(a, &props->assigned_client_id, &props->assigned_client_id_len, &props->has_assigned_client_id);
    bmqtt5_free_str_field(a, &props->auth_method, &props->auth_method_len, &props->has_auth_method);
    bmqtt5_free_bin_field(a, &props->auth_data, &props->auth_data_len, &props->has_auth_data);
    bmqtt5_free_str_field(a, &props->response_info, &props->response_info_len, &props->has_response_info);
    bmqtt5_free_str_field(a, &props->server_reference, &props->server_reference_len, &props->has_server_reference);
    bmqtt5_free_str_field(a, &props->reason_string, &props->reason_string_len, &props->has_reason_string);

    if (props->subscription_ids) {
        bmqtt5_mem_free(a, props->subscription_ids, props->subscription_id_cap * sizeof(uint32_t));
        props->subscription_ids    = NULL;
        props->subscription_id_cap = 0u;
    }
    props->subscription_id_count = 0u;
    props->has_subscription_id   = false;
    props->subscription_id       = 0u;

    if (props->user_props) {
        for (size_t i = 0u; i < props->user_prop_count; ++i) {
            bmqtt5_mem_free(a, props->user_props[i].key, props->user_props[i].key_len + 1u);
            bmqtt5_mem_free(a, props->user_props[i].val, props->user_props[i].val_len + 1u);
        }
        bmqtt5_mem_free(a, props->user_props, props->user_prop_cap * sizeof(bmqtt5_user_prop_t));
        props->user_props    = NULL;
        props->user_prop_cap = 0u;
    }
    props->user_prop_count = 0u;

    memset(props, 0, sizeof(*props));
    props->alloc = a;
}

BMQTT5_API void bmqtt5_props_destroy(bmqtt5_props_t *props) {
    if (!props) return;
    bmqtt5_props_clear(props);
}

BMQTT5_API bool bmqtt5_props_is_empty(const bmqtt5_props_t *props) {
    if (!props) return true;
    size_t body_len = 0u, total_len = 0u;
    if (bmqtt5_props_encoded_size(props, &body_len, &total_len) != BMQTT5_OK) {
        return false;
    }
    return body_len == 0u;
}

BMQTT5_API bmqtt5_err_t bmqtt5_props_set_string_n(
    bmqtt5_props_t  *props,
    bmqtt5_prop_id_t id,
    const char      *str,
    size_t           len) {
    if (!props || (len > 0u && !str) || len > 65535u) return BMQTT5_ERR_INVALID_ARG;
    if (!bmqtt5_utf8_is_valid(str, len)) return BMQTT5_ERR_INVALID_UTF8;
    if (id == BMQTT5_PROP_RESPONSE_TOPIC && !bmqtt5_topic_is_valid_pub_n(str, len)) {
        return BMQTT5_ERR_INVALID_TOPIC;
    }

    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(props->alloc);
    char  **dst_p = NULL;
    size_t *dst_l = NULL;
    bool   *dst_h = NULL;

    switch (id) {
        case BMQTT5_PROP_CONTENT_TYPE:
            dst_p = &props->content_type; dst_l = &props->content_type_len; dst_h = &props->has_content_type;
            break;
        case BMQTT5_PROP_RESPONSE_TOPIC:
            dst_p = &props->response_topic; dst_l = &props->response_topic_len; dst_h = &props->has_response_topic;
            break;
        case BMQTT5_PROP_ASSIGNED_CLIENT_ID:
            dst_p = &props->assigned_client_id; dst_l = &props->assigned_client_id_len; dst_h = &props->has_assigned_client_id;
            break;
        case BMQTT5_PROP_AUTHENTICATION_METHOD:
            dst_p = &props->auth_method; dst_l = &props->auth_method_len; dst_h = &props->has_auth_method;
            break;
        case BMQTT5_PROP_RESPONSE_INFORMATION:
            dst_p = &props->response_info; dst_l = &props->response_info_len; dst_h = &props->has_response_info;
            break;
        case BMQTT5_PROP_SERVER_REFERENCE:
            dst_p = &props->server_reference; dst_l = &props->server_reference_len; dst_h = &props->has_server_reference;
            break;
        case BMQTT5_PROP_REASON_STRING:
            dst_p = &props->reason_string; dst_l = &props->reason_string_len; dst_h = &props->has_reason_string;
            break;
        default:
            return BMQTT5_ERR_INVALID_ARG;
    }

    char *copy = NULL;
    size_t clen = 0u;
    if (!bmqtt5_dup_str(a, str, len, &copy, &clen)) return BMQTT5_ERR_OOM;
    bmqtt5_free_str_field(a, dst_p, dst_l, dst_h);
    *dst_p = copy;
    *dst_l = clen;
    *dst_h = true;
    return BMQTT5_OK;
}

BMQTT5_API bmqtt5_err_t bmqtt5_props_set_string(
    bmqtt5_props_t  *props,
    bmqtt5_prop_id_t id,
    const char      *str) {
    if (!str) return BMQTT5_ERR_INVALID_ARG;
    return bmqtt5_props_set_string_n(props, id, str, strlen(str));
}

BMQTT5_API bmqtt5_err_t bmqtt5_props_set_binary(
    bmqtt5_props_t  *props,
    bmqtt5_prop_id_t id,
    const void      *data,
    size_t           len) {
    if (!props || (len > 0u && !data) || len > 65535u) return BMQTT5_ERR_INVALID_ARG;
    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(props->alloc);

    uint8_t **dst_p = NULL;
    size_t   *dst_l = NULL;
    bool     *dst_h = NULL;

    switch (id) {
        case BMQTT5_PROP_CORRELATION_DATA:
            dst_p = &props->correlation_data; dst_l = &props->correlation_data_len; dst_h = &props->has_correlation_data;
            break;
        case BMQTT5_PROP_AUTHENTICATION_DATA:
            dst_p = &props->auth_data; dst_l = &props->auth_data_len; dst_h = &props->has_auth_data;
            break;
        default:
            return BMQTT5_ERR_INVALID_ARG;
    }

    uint8_t *copy = NULL;
    size_t clen = 0u;
    if (!bmqtt5_dup_bin(a, data, len, &copy, &clen)) return BMQTT5_ERR_OOM;
    bmqtt5_free_bin_field(a, dst_p, dst_l, dst_h);
    *dst_p = copy;
    *dst_l = clen;
    *dst_h = true;
    return BMQTT5_OK;
}

BMQTT5_API bmqtt5_err_t bmqtt5_props_add_user_prop_n(
    bmqtt5_props_t *props,
    const char     *key,
    size_t          key_len,
    const char     *val,
    size_t          val_len) {
    if (!props || (key_len > 0u && !key) || (val_len > 0u && !val)) return BMQTT5_ERR_INVALID_ARG;
    if (key_len > 65535u || val_len > 65535u) return BMQTT5_ERR_INVALID_ARG;
    if (!bmqtt5_utf8_is_valid(key, key_len) || !bmqtt5_utf8_is_valid(val, val_len)) {
        return BMQTT5_ERR_INVALID_UTF8;
    }

    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(props->alloc);
    if (props->user_prop_count == props->user_prop_cap) {
        size_t new_cap = (props->user_prop_cap == 0u) ? 4u : (props->user_prop_cap * 2u);
        bmqtt5_user_prop_t *nu = (bmqtt5_user_prop_t *)bmqtt5_mem_alloc(
            a, new_cap * sizeof(bmqtt5_user_prop_t));
        if (!nu) return BMQTT5_ERR_OOM;
        if (props->user_props && props->user_prop_count > 0u) {
            memcpy(nu, props->user_props, props->user_prop_count * sizeof(bmqtt5_user_prop_t));
        }
        if (props->user_props) {
            bmqtt5_mem_free(a, props->user_props, props->user_prop_cap * sizeof(bmqtt5_user_prop_t));
        }
        props->user_props    = nu;
        props->user_prop_cap = new_cap;
    }

    char *kcopy = NULL, *vcopy = NULL;
    size_t kl = 0u, vl = 0u;
    if (!bmqtt5_dup_str(a, key, key_len, &kcopy, &kl)) return BMQTT5_ERR_OOM;
    if (!bmqtt5_dup_str(a, val, val_len, &vcopy, &vl)) {
        bmqtt5_mem_free(a, kcopy, kl + 1u);
        return BMQTT5_ERR_OOM;
    }

    bmqtt5_user_prop_t *slot = &props->user_props[props->user_prop_count++];
    slot->key     = kcopy;
    slot->key_len = kl;
    slot->val     = vcopy;
    slot->val_len = vl;
    return BMQTT5_OK;
}

BMQTT5_API bmqtt5_err_t bmqtt5_props_add_user_prop(
    bmqtt5_props_t *props,
    const char     *key,
    const char     *val) {
    if (!key || !val) return BMQTT5_ERR_INVALID_ARG;
    return bmqtt5_props_add_user_prop_n(props, key, strlen(key), val, strlen(val));
}

BMQTT5_API bmqtt5_err_t bmqtt5_props_add_subscription_id(
    bmqtt5_props_t *props,
    uint32_t        sub_id) {
    if (!props) return BMQTT5_ERR_INVALID_ARG;
    if (sub_id == 0u || sub_id > BMQTT5_VARINT_MAX) return BMQTT5_ERR_PROTOCOL_ERROR;

    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(props->alloc);
    if (props->subscription_id_count == props->subscription_id_cap) {
        size_t new_cap = (props->subscription_id_cap == 0u) ? 4u : (props->subscription_id_cap * 2u);
        uint32_t *ns = (uint32_t *)bmqtt5_mem_alloc(a, new_cap * sizeof(uint32_t));
        if (!ns) return BMQTT5_ERR_OOM;
        if (props->subscription_ids && props->subscription_id_count > 0u) {
            memcpy(ns, props->subscription_ids, props->subscription_id_count * sizeof(uint32_t));
        }
        if (props->subscription_ids) {
            bmqtt5_mem_free(a, props->subscription_ids, props->subscription_id_cap * sizeof(uint32_t));
        }
        props->subscription_ids    = ns;
        props->subscription_id_cap = new_cap;
    }
    props->subscription_ids[props->subscription_id_count++] = sub_id;
    if (!props->has_subscription_id) {
        props->has_subscription_id = true;
        props->subscription_id     = sub_id;
    }
    return BMQTT5_OK;
}

BMQTT5_API bmqtt5_err_t bmqtt5_props_encoded_size(
    const bmqtt5_props_t *props,
    size_t               *out_body_len,
    size_t               *out_total_len) {
    if (out_body_len)  *out_body_len  = 0u;
    if (out_total_len) *out_total_len = 1u;
    if (!props) return BMQTT5_OK;

    /* Validate MQTT 5.0 value constraints before computing length */
    if (props->has_payload_format_indicator && props->payload_format_indicator > 1u) return BMQTT5_ERR_PROTOCOL_ERROR;
    if (props->has_request_problem_info && props->request_problem_info > 1u)         return BMQTT5_ERR_PROTOCOL_ERROR;
    if (props->has_request_response_info && props->request_response_info > 1u)       return BMQTT5_ERR_PROTOCOL_ERROR;
    if (props->has_maximum_qos && props->maximum_qos > 1u)                           return BMQTT5_ERR_PROTOCOL_ERROR;
    if (props->has_retain_available && props->retain_available > 1u)                 return BMQTT5_ERR_PROTOCOL_ERROR;
    if (props->has_wildcard_sub_available && props->wildcard_sub_available > 1u)     return BMQTT5_ERR_PROTOCOL_ERROR;
    if (props->has_sub_id_available && props->sub_id_available > 1u)                 return BMQTT5_ERR_PROTOCOL_ERROR;
    if (props->has_shared_sub_available && props->shared_sub_available > 1u)         return BMQTT5_ERR_PROTOCOL_ERROR;
    if (props->has_receive_maximum && props->receive_maximum == 0u)                  return BMQTT5_ERR_PROTOCOL_ERROR;
    if (props->has_topic_alias && props->topic_alias == 0u)                          return BMQTT5_ERR_PROTOCOL_ERROR;
    if (props->has_maximum_packet_size && props->maximum_packet_size == 0u)          return BMQTT5_ERR_PROTOCOL_ERROR;

    size_t body = 0u;
    if (props->has_payload_format_indicator) body += 2u;
    if (props->has_message_expiry_interval)  body += 5u;
    if (props->has_content_type)             body += 1u + 2u + props->content_type_len;
    if (props->has_response_topic) {
        if (!bmqtt5_topic_is_valid_pub_n(props->response_topic, props->response_topic_len)) {
            return BMQTT5_ERR_INVALID_TOPIC;
        }
        body += 1u + 2u + props->response_topic_len;
    }
    if (props->has_correlation_data)         body += 1u + 2u + props->correlation_data_len;

    if (props->subscription_id_count > 0u) {
        for (size_t i = 0u; i < props->subscription_id_count; ++i) {
            uint32_t sid = props->subscription_ids[i];
            if (sid == 0u || sid > BMQTT5_VARINT_MAX) return BMQTT5_ERR_PROTOCOL_ERROR;
            body += 1u + bmqtt5_varint_size(sid);
        }
    } else if (props->has_subscription_id) {
        if (props->subscription_id == 0u || props->subscription_id > BMQTT5_VARINT_MAX) {
            return BMQTT5_ERR_PROTOCOL_ERROR;
        }
        body += 1u + bmqtt5_varint_size(props->subscription_id);
    }

    if (props->has_session_expiry_interval)  body += 5u;
    if (props->has_assigned_client_id)       body += 1u + 2u + props->assigned_client_id_len;
    if (props->has_server_keep_alive)        body += 3u;
    if (props->has_auth_method)              body += 1u + 2u + props->auth_method_len;
    if (props->has_auth_data)                body += 1u + 2u + props->auth_data_len;
    if (props->has_request_problem_info)     body += 2u;
    if (props->has_will_delay_interval)      body += 5u;
    if (props->has_request_response_info)    body += 2u;
    if (props->has_response_info)            body += 1u + 2u + props->response_info_len;
    if (props->has_server_reference)         body += 1u + 2u + props->server_reference_len;
    if (props->has_reason_string)            body += 1u + 2u + props->reason_string_len;
    if (props->has_receive_maximum)          body += 3u;
    if (props->has_topic_alias_maximum)      body += 3u;
    if (props->has_topic_alias)              body += 3u;
    if (props->has_maximum_qos)              body += 2u;
    if (props->has_retain_available)         body += 2u;
    if (props->has_maximum_packet_size)      body += 5u;
    if (props->has_wildcard_sub_available)   body += 2u;
    if (props->has_sub_id_available)         body += 2u;
    if (props->has_shared_sub_available)     body += 2u;

    for (size_t i = 0u; i < props->user_prop_count; ++i) {
        body += 1u + 4u + props->user_props[i].key_len + props->user_props[i].val_len;
    }

    if (body > BMQTT5_VARINT_MAX) return BMQTT5_ERR_VARINT_OVERFLOW;
    size_t vlen = bmqtt5_varint_size((uint32_t)body);
    if (out_body_len)  *out_body_len  = body;
    if (out_total_len) *out_total_len = vlen + body;
    return BMQTT5_OK;
}

static size_t bmqtt5_write_prop_u8(uint8_t *dst, uint8_t id, uint8_t v) {
    dst[0] = id;
    dst[1] = v;
    return 2u;
}

static size_t bmqtt5_write_prop_u16(uint8_t *dst, uint8_t id, uint16_t v) {
    dst[0] = id;
    bmqtt5_put_u16_be(dst + 1u, v);
    return 3u;
}

static size_t bmqtt5_write_prop_u32(uint8_t *dst, uint8_t id, uint32_t v) {
    dst[0] = id;
    bmqtt5_put_u32_be(dst + 1u, v);
    return 5u;
}

static bmqtt5_err_t bmqtt5_write_prop_str(
    uint8_t    *dst,
    size_t      rem,
    uint8_t     id,
    const char *s,
    size_t      slen,
    size_t     *out_w) {
    dst[0] = id;
    size_t w = 0u;
    bmqtt5_err_t err = bmqtt5_encode_utf8_str(s, slen, dst + 1u, rem - 1u, &w);
    if (err != BMQTT5_OK) return err;
    *out_w = 1u + w;
    return BMQTT5_OK;
}

static bmqtt5_err_t bmqtt5_write_prop_bin(
    uint8_t       *dst,
    size_t         rem,
    uint8_t        id,
    const uint8_t *b,
    size_t         blen,
    size_t        *out_w) {
    dst[0] = id;
    size_t w = 0u;
    bmqtt5_err_t err = bmqtt5_encode_binary(b, blen, dst + 1u, rem - 1u, &w);
    if (err != BMQTT5_OK) return err;
    *out_w = 1u + w;
    return BMQTT5_OK;
}

BMQTT5_API bmqtt5_err_t bmqtt5_props_encode(
    const bmqtt5_props_t *props,
    uint8_t              *out_buf,
    size_t                out_cap,
    size_t               *out_written) {
    if (out_written) *out_written = 0u;
    size_t body_len = 0u, total_len = 0u;
    bmqtt5_err_t err = bmqtt5_props_encoded_size(props, &body_len, &total_len);
    if (err != BMQTT5_OK) return err;

    if (out_written) *out_written = total_len;
    if (!out_buf && out_cap == 0u) return BMQTT5_OK;
    if (!out_buf || out_cap < total_len) return BMQTT5_ERR_BUFFER_TOO_SMALL;

    size_t pos = 0u;
    size_t vw  = 0u;
    err = bmqtt5_varint_encode((uint32_t)body_len, out_buf, out_cap, &vw);
    if (err != BMQTT5_OK) return err;
    pos += vw;
    if (!props || body_len == 0u) return BMQTT5_OK;

    size_t w = 0u;
    if (props->has_payload_format_indicator)
        pos += bmqtt5_write_prop_u8(out_buf + pos, BMQTT5_PROP_PAYLOAD_FORMAT_INDICATOR, props->payload_format_indicator);
    if (props->has_message_expiry_interval)
        pos += bmqtt5_write_prop_u32(out_buf + pos, BMQTT5_PROP_MESSAGE_EXPIRY_INTERVAL, props->message_expiry_interval);
    if (props->has_content_type) {
        err = bmqtt5_write_prop_str(out_buf + pos, out_cap - pos, BMQTT5_PROP_CONTENT_TYPE, props->content_type, props->content_type_len, &w);
        if (err != BMQTT5_OK) return err;
        pos += w;
    }
    if (props->has_response_topic) {
        err = bmqtt5_write_prop_str(out_buf + pos, out_cap - pos, BMQTT5_PROP_RESPONSE_TOPIC, props->response_topic, props->response_topic_len, &w);
        if (err != BMQTT5_OK) return err;
        pos += w;
    }
    if (props->has_correlation_data) {
        err = bmqtt5_write_prop_bin(out_buf + pos, out_cap - pos, BMQTT5_PROP_CORRELATION_DATA, props->correlation_data, props->correlation_data_len, &w);
        if (err != BMQTT5_OK) return err;
        pos += w;
    }

    if (props->subscription_id_count > 0u) {
        for (size_t i = 0u; i < props->subscription_id_count; ++i) {
            out_buf[pos++] = BMQTT5_PROP_SUBSCRIPTION_IDENTIFIER;
            err = bmqtt5_varint_encode(props->subscription_ids[i], out_buf + pos, out_cap - pos, &w);
            if (err != BMQTT5_OK) return err;
            pos += w;
        }
    } else if (props->has_subscription_id) {
        out_buf[pos++] = BMQTT5_PROP_SUBSCRIPTION_IDENTIFIER;
        err = bmqtt5_varint_encode(props->subscription_id, out_buf + pos, out_cap - pos, &w);
        if (err != BMQTT5_OK) return err;
        pos += w;
    }

    if (props->has_session_expiry_interval)
        pos += bmqtt5_write_prop_u32(out_buf + pos, BMQTT5_PROP_SESSION_EXPIRY_INTERVAL, props->session_expiry_interval);
    if (props->has_assigned_client_id) {
        err = bmqtt5_write_prop_str(out_buf + pos, out_cap - pos, BMQTT5_PROP_ASSIGNED_CLIENT_ID, props->assigned_client_id, props->assigned_client_id_len, &w);
        if (err != BMQTT5_OK) return err;
        pos += w;
    }
    if (props->has_server_keep_alive)
        pos += bmqtt5_write_prop_u16(out_buf + pos, BMQTT5_PROP_SERVER_KEEP_ALIVE, props->server_keep_alive);
    if (props->has_auth_method) {
        err = bmqtt5_write_prop_str(out_buf + pos, out_cap - pos, BMQTT5_PROP_AUTHENTICATION_METHOD, props->auth_method, props->auth_method_len, &w);
        if (err != BMQTT5_OK) return err;
        pos += w;
    }
    if (props->has_auth_data) {
        err = bmqtt5_write_prop_bin(out_buf + pos, out_cap - pos, BMQTT5_PROP_AUTHENTICATION_DATA, props->auth_data, props->auth_data_len, &w);
        if (err != BMQTT5_OK) return err;
        pos += w;
    }
    if (props->has_request_problem_info)
        pos += bmqtt5_write_prop_u8(out_buf + pos, BMQTT5_PROP_REQUEST_PROBLEM_INFO, props->request_problem_info);
    if (props->has_will_delay_interval)
        pos += bmqtt5_write_prop_u32(out_buf + pos, BMQTT5_PROP_WILL_DELAY_INTERVAL, props->will_delay_interval);
    if (props->has_request_response_info)
        pos += bmqtt5_write_prop_u8(out_buf + pos, BMQTT5_PROP_REQUEST_RESPONSE_INFO, props->request_response_info);
    if (props->has_response_info) {
        err = bmqtt5_write_prop_str(out_buf + pos, out_cap - pos, BMQTT5_PROP_RESPONSE_INFORMATION, props->response_info, props->response_info_len, &w);
        if (err != BMQTT5_OK) return err;
        pos += w;
    }
    if (props->has_server_reference) {
        err = bmqtt5_write_prop_str(out_buf + pos, out_cap - pos, BMQTT5_PROP_SERVER_REFERENCE, props->server_reference, props->server_reference_len, &w);
        if (err != BMQTT5_OK) return err;
        pos += w;
    }
    if (props->has_reason_string) {
        err = bmqtt5_write_prop_str(out_buf + pos, out_cap - pos, BMQTT5_PROP_REASON_STRING, props->reason_string, props->reason_string_len, &w);
        if (err != BMQTT5_OK) return err;
        pos += w;
    }
    if (props->has_receive_maximum)
        pos += bmqtt5_write_prop_u16(out_buf + pos, BMQTT5_PROP_RECEIVE_MAXIMUM, props->receive_maximum);
    if (props->has_topic_alias_maximum)
        pos += bmqtt5_write_prop_u16(out_buf + pos, BMQTT5_PROP_TOPIC_ALIAS_MAXIMUM, props->topic_alias_maximum);
    if (props->has_topic_alias)
        pos += bmqtt5_write_prop_u16(out_buf + pos, BMQTT5_PROP_TOPIC_ALIAS, props->topic_alias);
    if (props->has_maximum_qos)
        pos += bmqtt5_write_prop_u8(out_buf + pos, BMQTT5_PROP_MAXIMUM_QOS, props->maximum_qos);
    if (props->has_retain_available)
        pos += bmqtt5_write_prop_u8(out_buf + pos, BMQTT5_PROP_RETAIN_AVAILABLE, props->retain_available);

    for (size_t i = 0u; i < props->user_prop_count; ++i) {
        out_buf[pos++] = BMQTT5_PROP_USER_PROPERTY;
        err = bmqtt5_encode_string_pair(
            props->user_props[i].key,
            props->user_props[i].key_len,
            props->user_props[i].val,
            props->user_props[i].val_len,
            out_buf + pos,
            out_cap - pos,
            &w);
        if (err != BMQTT5_OK) return err;
        pos += w;
    }

    if (props->has_maximum_packet_size)
        pos += bmqtt5_write_prop_u32(out_buf + pos, BMQTT5_PROP_MAXIMUM_PACKET_SIZE, props->maximum_packet_size);
    if (props->has_wildcard_sub_available)
        pos += bmqtt5_write_prop_u8(out_buf + pos, BMQTT5_PROP_WILDCARD_SUB_AVAILABLE, props->wildcard_sub_available);
    if (props->has_sub_id_available)
        pos += bmqtt5_write_prop_u8(out_buf + pos, BMQTT5_PROP_SUB_ID_AVAILABLE, props->sub_id_available);
    if (props->has_shared_sub_available)
        pos += bmqtt5_write_prop_u8(out_buf + pos, BMQTT5_PROP_SHARED_SUB_AVAILABLE, props->shared_sub_available);

    return BMQTT5_OK;
}

BMQTT5_API bmqtt5_err_t bmqtt5_props_decode(
    bmqtt5_props_t *props,
    const uint8_t  *buf,
    size_t          len,
    size_t         *out_consumed) {
    if (out_consumed) *out_consumed = 0u;
    if (!props || !out_consumed || (!buf && len > 0u)) return BMQTT5_ERR_INVALID_ARG;

    bmqtt5_props_clear(props);

    uint32_t prop_len = 0u;
    size_t   vbytes   = 0u;
    bmqtt5_err_t err = bmqtt5_varint_decode(buf, len, &prop_len, &vbytes);
    if (err != BMQTT5_OK) return err;
    if (len < vbytes + (size_t)prop_len) return BMQTT5_ERR_NEED_MORE;

    const uint8_t *p   = buf + vbytes;
    size_t         end = (size_t)prop_len;
    size_t         pos = 0u;

    while (pos < end) {
        uint32_t raw_id = 0u;
        size_t   id_len = 0u;
        err = bmqtt5_varint_decode(p + pos, end - pos, &raw_id, &id_len);
        if (err == BMQTT5_ERR_NEED_MORE) return BMQTT5_ERR_MALFORMED_PACKET;
        if (err != BMQTT5_OK) return err;
        pos += id_len;

        size_t rem = end - pos;
        switch (raw_id) {
            case BMQTT5_PROP_PAYLOAD_FORMAT_INDICATOR:
                if (props->has_payload_format_indicator) goto dup_err;
                if (rem < 1u) goto malformed_err;
                if (p[pos] > 1u) goto proto_err;
                props->payload_format_indicator     = p[pos++];
                props->has_payload_format_indicator = true;
                break;

            case BMQTT5_PROP_MESSAGE_EXPIRY_INTERVAL:
                if (props->has_message_expiry_interval) goto dup_err;
                if (rem < 4u) goto malformed_err;
                props->message_expiry_interval     = bmqtt5_get_u32_be(p + pos);
                props->has_message_expiry_interval = true;
                pos += 4u;
                break;

            case BMQTT5_PROP_CONTENT_TYPE:
            case BMQTT5_PROP_RESPONSE_TOPIC:
            case BMQTT5_PROP_ASSIGNED_CLIENT_ID:
            case BMQTT5_PROP_AUTHENTICATION_METHOD:
            case BMQTT5_PROP_RESPONSE_INFORMATION:
            case BMQTT5_PROP_SERVER_REFERENCE:
            case BMQTT5_PROP_REASON_STRING: {
                bool already =
                    (raw_id == BMQTT5_PROP_CONTENT_TYPE          && props->has_content_type)       ||
                    (raw_id == BMQTT5_PROP_RESPONSE_TOPIC        && props->has_response_topic)     ||
                    (raw_id == BMQTT5_PROP_ASSIGNED_CLIENT_ID    && props->has_assigned_client_id) ||
                    (raw_id == BMQTT5_PROP_AUTHENTICATION_METHOD && props->has_auth_method)        ||
                    (raw_id == BMQTT5_PROP_RESPONSE_INFORMATION  && props->has_response_info)      ||
                    (raw_id == BMQTT5_PROP_SERVER_REFERENCE      && props->has_server_reference)   ||
                    (raw_id == BMQTT5_PROP_REASON_STRING         && props->has_reason_string);
                if (already) goto dup_err;
                bmqtt5_str_view_t sv;
                size_t c = 0u;
                err = bmqtt5_decode_utf8_str(p + pos, rem, &sv, &c);
                if (err == BMQTT5_ERR_NEED_MORE) goto malformed_err;
                if (err != BMQTT5_OK) goto fail_err;
                err = bmqtt5_props_set_string_n(props, (bmqtt5_prop_id_t)raw_id, sv.data, sv.len);
                if (err != BMQTT5_OK) goto fail_err;
                pos += c;
                break;
            }

            case BMQTT5_PROP_CORRELATION_DATA:
            case BMQTT5_PROP_AUTHENTICATION_DATA: {
                bool already =
                    (raw_id == BMQTT5_PROP_CORRELATION_DATA    && props->has_correlation_data) ||
                    (raw_id == BMQTT5_PROP_AUTHENTICATION_DATA && props->has_auth_data);
                if (already) goto dup_err;
                bmqtt5_bin_view_t bv;
                size_t c = 0u;
                err = bmqtt5_decode_binary(p + pos, rem, &bv, &c);
                if (err == BMQTT5_ERR_NEED_MORE) goto malformed_err;
                if (err != BMQTT5_OK) goto fail_err;
                err = bmqtt5_props_set_binary(props, (bmqtt5_prop_id_t)raw_id, bv.data, bv.len);
                if (err != BMQTT5_OK) goto fail_err;
                pos += c;
                break;
            }

            case BMQTT5_PROP_SUBSCRIPTION_IDENTIFIER: {
                uint32_t sid = 0u;
                size_t c = 0u;
                err = bmqtt5_varint_decode(p + pos, rem, &sid, &c);
                if (err == BMQTT5_ERR_NEED_MORE) goto malformed_err;
                if (err != BMQTT5_OK) goto fail_err;
                err = bmqtt5_props_add_subscription_id(props, sid);
                if (err != BMQTT5_OK) goto fail_err;
                pos += c;
                break;
            }

            case BMQTT5_PROP_SESSION_EXPIRY_INTERVAL:
                if (props->has_session_expiry_interval) goto dup_err;
                if (rem < 4u) goto malformed_err;
                props->session_expiry_interval     = bmqtt5_get_u32_be(p + pos);
                props->has_session_expiry_interval = true;
                pos += 4u;
                break;

            case BMQTT5_PROP_SERVER_KEEP_ALIVE:
                if (props->has_server_keep_alive) goto dup_err;
                if (rem < 2u) goto malformed_err;
                props->server_keep_alive     = bmqtt5_get_u16_be(p + pos);
                props->has_server_keep_alive = true;
                pos += 2u;
                break;

            case BMQTT5_PROP_REQUEST_PROBLEM_INFO:
                if (props->has_request_problem_info) goto dup_err;
                if (rem < 1u) goto malformed_err;
                if (p[pos] > 1u) goto proto_err;
                props->request_problem_info     = p[pos++];
                props->has_request_problem_info = true;
                break;

            case BMQTT5_PROP_WILL_DELAY_INTERVAL:
                if (props->has_will_delay_interval) goto dup_err;
                if (rem < 4u) goto malformed_err;
                props->will_delay_interval     = bmqtt5_get_u32_be(p + pos);
                props->has_will_delay_interval = true;
                pos += 4u;
                break;

            case BMQTT5_PROP_REQUEST_RESPONSE_INFO:
                if (props->has_request_response_info) goto dup_err;
                if (rem < 1u) goto malformed_err;
                if (p[pos] > 1u) goto proto_err;
                props->request_response_info     = p[pos++];
                props->has_request_response_info = true;
                break;

            case BMQTT5_PROP_RECEIVE_MAXIMUM:
                if (props->has_receive_maximum) goto dup_err;
                if (rem < 2u) goto malformed_err;
                props->receive_maximum = bmqtt5_get_u16_be(p + pos);
                if (props->receive_maximum == 0u) goto proto_err;
                props->has_receive_maximum = true;
                pos += 2u;
                break;

            case BMQTT5_PROP_TOPIC_ALIAS_MAXIMUM:
                if (props->has_topic_alias_maximum) goto dup_err;
                if (rem < 2u) goto malformed_err;
                props->topic_alias_maximum     = bmqtt5_get_u16_be(p + pos);
                props->has_topic_alias_maximum = true;
                pos += 2u;
                break;

            case BMQTT5_PROP_TOPIC_ALIAS:
                if (props->has_topic_alias) goto dup_err;
                if (rem < 2u) goto malformed_err;
                props->topic_alias = bmqtt5_get_u16_be(p + pos);
                if (props->topic_alias == 0u) goto proto_err;
                props->has_topic_alias = true;
                pos += 2u;
                break;

            case BMQTT5_PROP_MAXIMUM_QOS:
                if (props->has_maximum_qos) goto dup_err;
                if (rem < 1u) goto malformed_err;
                if (p[pos] > 1u) goto proto_err;
                props->maximum_qos     = p[pos++];
                props->has_maximum_qos = true;
                break;

            case BMQTT5_PROP_RETAIN_AVAILABLE:
                if (props->has_retain_available) goto dup_err;
                if (rem < 1u) goto malformed_err;
                if (p[pos] > 1u) goto proto_err;
                props->retain_available     = p[pos++];
                props->has_retain_available = true;
                break;

            case BMQTT5_PROP_USER_PROPERTY: {
                bmqtt5_str_view_t kv, vv;
                size_t c = 0u;
                err = bmqtt5_decode_string_pair(p + pos, rem, &kv, &vv, &c);
                if (err == BMQTT5_ERR_NEED_MORE) goto malformed_err;
                if (err != BMQTT5_OK) goto fail_err;
                err = bmqtt5_props_add_user_prop_n(props, kv.data, kv.len, vv.data, vv.len);
                if (err != BMQTT5_OK) goto fail_err;
                pos += c;
                break;
            }

            case BMQTT5_PROP_MAXIMUM_PACKET_SIZE:
                if (props->has_maximum_packet_size) goto dup_err;
                if (rem < 4u) goto malformed_err;
                props->maximum_packet_size = bmqtt5_get_u32_be(p + pos);
                if (props->maximum_packet_size == 0u) goto proto_err;
                props->has_maximum_packet_size = true;
                pos += 4u;
                break;

            case BMQTT5_PROP_WILDCARD_SUB_AVAILABLE:
                if (props->has_wildcard_sub_available) goto dup_err;
                if (rem < 1u) goto malformed_err;
                if (p[pos] > 1u) goto proto_err;
                props->wildcard_sub_available     = p[pos++];
                props->has_wildcard_sub_available = true;
                break;

            case BMQTT5_PROP_SUB_ID_AVAILABLE:
                if (props->has_sub_id_available) goto dup_err;
                if (rem < 1u) goto malformed_err;
                if (p[pos] > 1u) goto proto_err;
                props->sub_id_available     = p[pos++];
                props->has_sub_id_available = true;
                break;

            case BMQTT5_PROP_SHARED_SUB_AVAILABLE:
                if (props->has_shared_sub_available) goto dup_err;
                if (rem < 1u) goto malformed_err;
                if (p[pos] > 1u) goto proto_err;
                props->shared_sub_available     = p[pos++];
                props->has_shared_sub_available = true;
                break;

            default:
                err = BMQTT5_ERR_UNKNOWN_PROPERTY;
                goto fail_err;
        }
    }

    *out_consumed = vbytes + end;
    return BMQTT5_OK;

dup_err:
    err = BMQTT5_ERR_DUPLICATE_PROPERTY;
    goto fail_err;
proto_err:
    err = BMQTT5_ERR_PROTOCOL_ERROR;
    goto fail_err;
malformed_err:
    err = BMQTT5_ERR_MALFORMED_PACKET;
fail_err:
    bmqtt5_props_clear(props);
    return err;
}
/* --- End bmqtt5_primitives.c --- */

/* --- Begin bmqtt5_packets.c --- */
/*
 * bmqtt5_packets.c - All 15 MQTT v5.0 Control Packet Codecs & Frame Streamer
 */


/* =========================================================================
 * Fixed-Header Validation & Streaming Frame Boundary Decoder
 * ========================================================================= */
BMQTT5_INTERNAL bmqtt5_err_t bmqtt5_check_fixed_flags(
    bmqtt5_packet_type_t type,
    uint8_t              flags) {
    switch (type) {
        case BMQTT5_PKT_CONNECT:
        case BMQTT5_PKT_CONNACK:
        case BMQTT5_PKT_PUBACK:
        case BMQTT5_PKT_PUBREC:
        case BMQTT5_PKT_PUBCOMP:
        case BMQTT5_PKT_SUBACK:
        case BMQTT5_PKT_UNSUBACK:
        case BMQTT5_PKT_PINGREQ:
        case BMQTT5_PKT_PINGRESP:
        case BMQTT5_PKT_DISCONNECT:
        case BMQTT5_PKT_AUTH:
            return (flags == 0x00u) ? BMQTT5_OK : BMQTT5_ERR_MALFORMED_PACKET;

        case BMQTT5_PKT_PUBREL:
        case BMQTT5_PKT_SUBSCRIBE:
        case BMQTT5_PKT_UNSUBSCRIBE:
            return (flags == 0x02u) ? BMQTT5_OK : BMQTT5_ERR_MALFORMED_PACKET;

        case BMQTT5_PKT_PUBLISH: {
            uint8_t qos = (uint8_t)((flags >> 1) & 0x03u);
            bool    dup = (flags & 0x08u) != 0u;
            if (qos == 3u) return BMQTT5_ERR_MALFORMED_PACKET;
            if (qos == 0u && dup) return BMQTT5_ERR_MALFORMED_PACKET;
            return BMQTT5_OK;
        }

        default:
            return BMQTT5_ERR_MALFORMED_PACKET;
    }
}

BMQTT5_API bmqtt5_err_t bmqtt5_frame_next(
    const uint8_t       *buf,
    size_t               len,
    bmqtt5_frame_view_t *out_frame,
    size_t              *out_consumed) {
    if (out_consumed) *out_consumed = 0u;
    if (!out_frame || !out_consumed || (!buf && len > 0u)) {
        return BMQTT5_ERR_INVALID_ARG;
    }
    memset(out_frame, 0, sizeof(*out_frame));
    if (len == 0u) {
        return BMQTT5_ERR_NEED_MORE;
    }

    uint8_t b0    = buf[0];
    uint8_t ptype = (uint8_t)((b0 >> 4) & 0x0Fu);
    uint8_t flags = (uint8_t)(b0 & 0x0Fu);
    if (ptype < 1u || ptype > 15u) {
        return BMQTT5_ERR_MALFORMED_PACKET;
    }
    bmqtt5_err_t ferr = bmqtt5_check_fixed_flags((bmqtt5_packet_type_t)ptype, flags);
    if (ferr != BMQTT5_OK) {
        return ferr;
    }

    uint32_t rem_len = 0u;
    size_t   vbytes  = 0u;
    bmqtt5_err_t verr = bmqtt5_varint_decode(buf + 1u, len - 1u, &rem_len, &vbytes);
    if (verr != BMQTT5_OK) {
        return verr;
    }

    size_t hdr_len   = 1u + vbytes;
    size_t total_len = hdr_len + (size_t)rem_len;
    if (len < total_len) {
        return BMQTT5_ERR_NEED_MORE;
    }

    out_frame->type     = (bmqtt5_packet_type_t)ptype;
    out_frame->flags    = flags;
    out_frame->raw      = buf;
    out_frame->raw_len  = total_len;
    out_frame->body     = buf + hdr_len;
    out_frame->body_len = (size_t)rem_len;
    *out_consumed       = total_len;
    return BMQTT5_OK;
}

static bmqtt5_err_t bmqtt5_write_fixed_hdr(
    bmqtt5_packet_type_t type,
    uint8_t              flags,
    size_t               rem_len,
    uint8_t             *out_buf,
    size_t               out_cap,
    size_t              *out_hdr_len,
    size_t              *out_total_len) {
    if (rem_len > BMQTT5_VARINT_MAX) {
        return BMQTT5_ERR_VARINT_OVERFLOW;
    }
    size_t vlen  = bmqtt5_varint_size((uint32_t)rem_len);
    size_t total = 1u + vlen + rem_len;
    if (out_hdr_len)   *out_hdr_len   = 1u + vlen;
    if (out_total_len) *out_total_len = total;

    if (!out_buf && out_cap == 0u) {
        return BMQTT5_OK;
    }
    if (!out_buf || out_cap < total) {
        return BMQTT5_ERR_BUFFER_TOO_SMALL;
    }

    out_buf[0] = (uint8_t)((((uint8_t)type & 0x0Fu) << 4) | (flags & 0x0Fu));
    size_t vw = 0u;
    return bmqtt5_varint_encode((uint32_t)rem_len, out_buf + 1u, out_cap - 1u, &vw);
}

/* =========================================================================
 * 1. CONNECT (Type 1)
 * ========================================================================= */
BMQTT5_API void bmqtt5_connect_pkt_init(bmqtt5_connect_pkt_t *pkt, bmqtt5_alloc_t *alloc) {
    if (!pkt) return;
    memset(pkt, 0, sizeof(*pkt));
    pkt->alloc       = bmqtt5_resolve_alloc(alloc);
    pkt->clean_start = true;
    bmqtt5_props_init(&pkt->props, pkt->alloc);
    bmqtt5_props_init(&pkt->will_props, pkt->alloc);
}

BMQTT5_API void bmqtt5_connect_pkt_destroy(bmqtt5_connect_pkt_t *pkt) {
    if (!pkt) return;
    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(pkt->alloc);
    bmqtt5_props_destroy(&pkt->props);
    bmqtt5_props_destroy(&pkt->will_props);
    if (pkt->client_id)    bmqtt5_mem_free(a, pkt->client_id, pkt->client_id_len + 1u);
    if (pkt->will_topic)   bmqtt5_mem_free(a, pkt->will_topic, pkt->will_topic_len + 1u);
    if (pkt->will_payload) bmqtt5_mem_free(a, pkt->will_payload, pkt->will_payload_len == 0u ? 1u : pkt->will_payload_len);
    if (pkt->username)     bmqtt5_mem_free(a, pkt->username, pkt->username_len + 1u);
    if (pkt->password)     bmqtt5_mem_free(a, pkt->password, pkt->password_len == 0u ? 1u : pkt->password_len);
    memset(pkt, 0, sizeof(*pkt));
}

BMQTT5_API bmqtt5_err_t bmqtt5_encode_connect(
    const bmqtt5_connect_pkt_t *pkt,
    uint8_t                    *out_buf,
    size_t                      out_cap,
    size_t                     *out_len) {
    if (out_len) *out_len = 0u;
    if (!pkt || !out_len) return BMQTT5_ERR_INVALID_ARG;

    if (pkt->client_id_len > 65535u || !bmqtt5_utf8_is_valid(pkt->client_id, pkt->client_id_len)) {
        return BMQTT5_ERR_INVALID_UTF8;
    }
    size_t props_total = 0u;
    bmqtt5_err_t err = bmqtt5_props_encoded_size(&pkt->props, NULL, &props_total);
    if (err != BMQTT5_OK) return err;

    /* Variable header: "MQTT"(6) + Level 5(1) + Flags(1) + KeepAlive(2) + Props */
    size_t rem_len = 10u + props_total + (2u + pkt->client_id_len);

    size_t will_props_total = 0u;
    if (pkt->has_will) {
        if ((int)pkt->will_qos < 0 || (int)pkt->will_qos > 2) return BMQTT5_ERR_PROTOCOL_ERROR;
        if (!bmqtt5_topic_is_valid_pub_n(pkt->will_topic, pkt->will_topic_len)) {
            return BMQTT5_ERR_INVALID_TOPIC;
        }
        if (pkt->will_payload_len > 65535u) return BMQTT5_ERR_INVALID_ARG;
        err = bmqtt5_props_encoded_size(&pkt->will_props, NULL, &will_props_total);
        if (err != BMQTT5_OK) return err;
        rem_len += will_props_total + (2u + pkt->will_topic_len) + (2u + pkt->will_payload_len);
    }
    if (pkt->has_username) {
        if (pkt->username_len > 65535u || !bmqtt5_utf8_is_valid(pkt->username, pkt->username_len)) {
            return BMQTT5_ERR_INVALID_UTF8;
        }
        rem_len += 2u + pkt->username_len;
    }
    if (pkt->has_password) {
        if (pkt->password_len > 65535u) return BMQTT5_ERR_INVALID_ARG;
        rem_len += 2u + pkt->password_len;
    }

    size_t hdr_len = 0u, total_len = 0u;
    err = bmqtt5_write_fixed_hdr(BMQTT5_PKT_CONNECT, 0x00u, rem_len, out_buf, out_cap, &hdr_len, &total_len);
    *out_len = total_len;
    if (err != BMQTT5_OK || (!out_buf && out_cap == 0u)) return err;

    size_t pos = hdr_len;
    size_t w = 0u;
    err = bmqtt5_encode_utf8_str("MQTT", 4u, out_buf + pos, out_cap - pos, &w);
    if (err != BMQTT5_OK) return err;
    pos += w;

    out_buf[pos++] = BMQTT5_PROTOCOL_LEVEL;
    uint8_t cflags = 0u;
    if (pkt->clean_start)  cflags |= 0x02u;
    if (pkt->has_will) {
        cflags |= 0x04u;
        cflags |= (uint8_t)(((uint8_t)pkt->will_qos & 0x03u) << 3);
        if (pkt->will_retain) cflags |= 0x20u;
    }
    if (pkt->has_password) cflags |= 0x40u;
    if (pkt->has_username) cflags |= 0x80u;
    out_buf[pos++] = cflags;

    bmqtt5_put_u16_be(out_buf + pos, pkt->keep_alive);
    pos += 2u;

    err = bmqtt5_props_encode(&pkt->props, out_buf + pos, out_cap - pos, &w);
    if (err != BMQTT5_OK) return err;
    pos += w;

    err = bmqtt5_encode_utf8_str(pkt->client_id ? pkt->client_id : "", pkt->client_id_len, out_buf + pos, out_cap - pos, &w);
    if (err != BMQTT5_OK) return err;
    pos += w;

    if (pkt->has_will) {
        err = bmqtt5_props_encode(&pkt->will_props, out_buf + pos, out_cap - pos, &w);
        if (err != BMQTT5_OK) return err;
        pos += w;

        err = bmqtt5_encode_utf8_str(pkt->will_topic, pkt->will_topic_len, out_buf + pos, out_cap - pos, &w);
        if (err != BMQTT5_OK) return err;
        pos += w;

        err = bmqtt5_encode_binary(pkt->will_payload, pkt->will_payload_len, out_buf + pos, out_cap - pos, &w);
        if (err != BMQTT5_OK) return err;
        pos += w;
    }

    if (pkt->has_username) {
        err = bmqtt5_encode_utf8_str(pkt->username ? pkt->username : "", pkt->username_len, out_buf + pos, out_cap - pos, &w);
        if (err != BMQTT5_OK) return err;
        pos += w;
    }
    if (pkt->has_password) {
        err = bmqtt5_encode_binary(pkt->password, pkt->password_len, out_buf + pos, out_cap - pos, &w);
        if (err != BMQTT5_OK) return err;
        pos += w;
    }

    return BMQTT5_OK;
}

BMQTT5_API bmqtt5_err_t bmqtt5_decode_connect(
    bmqtt5_connect_pkt_t *pkt,
    const uint8_t        *buf,
    size_t                len,
    size_t               *out_consumed) {
    if (out_consumed) *out_consumed = 0u;
    if (!pkt || !out_consumed) return BMQTT5_ERR_INVALID_ARG;

    bmqtt5_frame_view_t fv;
    size_t frame_bytes = 0u;
    bmqtt5_err_t err = bmqtt5_frame_next(buf, len, &fv, &frame_bytes);
    if (err != BMQTT5_OK) return err;
    if (fv.type != BMQTT5_PKT_CONNECT) return BMQTT5_ERR_MALFORMED_PACKET;

    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(pkt->alloc);
    bmqtt5_connect_pkt_destroy(pkt);
    bmqtt5_connect_pkt_init(pkt, a);

    const uint8_t *b   = fv.body;
    size_t         bl  = fv.body_len;
    size_t         pos = 0u;
    size_t         c   = 0u;

    bmqtt5_str_view_t proto;
    err = bmqtt5_decode_utf8_str(b + pos, bl - pos, &proto, &c);
    if (err == BMQTT5_ERR_NEED_MORE) return BMQTT5_ERR_MALFORMED_PACKET;
    if (err != BMQTT5_OK) return err;
    if (proto.len != 4u || memcmp(proto.data, "MQTT", 4u) != 0) {
        return BMQTT5_ERR_PROTOCOL_ERROR;
    }
    pos += c;

    if (bl - pos < 4u) return BMQTT5_ERR_MALFORMED_PACKET;
    uint8_t ver = b[pos++];
    if (ver != BMQTT5_PROTOCOL_LEVEL) return BMQTT5_ERR_UNSUPPORTED_VERSION;

    uint8_t cflags = b[pos++];
    if ((cflags & 0x01u) != 0u) return BMQTT5_ERR_MALFORMED_PACKET; /* Reserved bit 0 */

    pkt->clean_start  = (cflags & 0x02u) != 0u;
    pkt->has_will     = (cflags & 0x04u) != 0u;
    uint8_t wqos      = (uint8_t)((cflags >> 3) & 0x03u);
    bool    wretain   = (cflags & 0x20u) != 0u;
    pkt->has_password = (cflags & 0x40u) != 0u;
    pkt->has_username = (cflags & 0x80u) != 0u;

    if (!pkt->has_will && (wqos != 0u || wretain)) return BMQTT5_ERR_MALFORMED_PACKET;
    if (wqos == 3u) return BMQTT5_ERR_MALFORMED_PACKET;
    pkt->will_qos    = (bmqtt5_qos_t)wqos;
    pkt->will_retain = wretain;

    pkt->keep_alive = bmqtt5_get_u16_be(b + pos);
    pos += 2u;

    err = bmqtt5_props_decode(&pkt->props, b + pos, bl - pos, &c);
    if (err == BMQTT5_ERR_NEED_MORE) { err = BMQTT5_ERR_MALFORMED_PACKET; goto fail; }
    if (err != BMQTT5_OK) goto fail;
    pos += c;

    bmqtt5_str_view_t cid;
    err = bmqtt5_decode_utf8_str(b + pos, bl - pos, &cid, &c);
    if (err == BMQTT5_ERR_NEED_MORE) { err = BMQTT5_ERR_MALFORMED_PACKET; goto fail; }
    if (err != BMQTT5_OK) goto fail;
    if (!bmqtt5_dup_str(a, cid.data, cid.len, &pkt->client_id, &pkt->client_id_len)) {
        err = BMQTT5_ERR_OOM; goto fail;
    }
    pos += c;

    if (pkt->has_will) {
        err = bmqtt5_props_decode(&pkt->will_props, b + pos, bl - pos, &c);
        if (err == BMQTT5_ERR_NEED_MORE) { err = BMQTT5_ERR_MALFORMED_PACKET; goto fail; }
        if (err != BMQTT5_OK) goto fail;
        pos += c;

        bmqtt5_str_view_t wtopic;
        err = bmqtt5_decode_utf8_str(b + pos, bl - pos, &wtopic, &c);
        if (err == BMQTT5_ERR_NEED_MORE) { err = BMQTT5_ERR_MALFORMED_PACKET; goto fail; }
        if (err != BMQTT5_OK) goto fail;
        if (!bmqtt5_topic_is_valid_pub_n(wtopic.data, wtopic.len)) {
            err = BMQTT5_ERR_INVALID_TOPIC; goto fail;
        }
        if (!bmqtt5_dup_str(a, wtopic.data, wtopic.len, &pkt->will_topic, &pkt->will_topic_len)) {
            err = BMQTT5_ERR_OOM; goto fail;
        }
        pos += c;

        bmqtt5_bin_view_t wpay;
        err = bmqtt5_decode_binary(b + pos, bl - pos, &wpay, &c);
        if (err == BMQTT5_ERR_NEED_MORE) { err = BMQTT5_ERR_MALFORMED_PACKET; goto fail; }
        if (err != BMQTT5_OK) goto fail;
        if (!bmqtt5_dup_bin(a, wpay.data, wpay.len, &pkt->will_payload, &pkt->will_payload_len)) {
            err = BMQTT5_ERR_OOM; goto fail;
        }
        pos += c;
    }

    if (pkt->has_username) {
        bmqtt5_str_view_t user;
        err = bmqtt5_decode_utf8_str(b + pos, bl - pos, &user, &c);
        if (err == BMQTT5_ERR_NEED_MORE) { err = BMQTT5_ERR_MALFORMED_PACKET; goto fail; }
        if (err != BMQTT5_OK) goto fail;
        if (!bmqtt5_dup_str(a, user.data, user.len, &pkt->username, &pkt->username_len)) {
            err = BMQTT5_ERR_OOM; goto fail;
        }
        pos += c;
    }

    if (pkt->has_password) {
        bmqtt5_bin_view_t pass;
        err = bmqtt5_decode_binary(b + pos, bl - pos, &pass, &c);
        if (err == BMQTT5_ERR_NEED_MORE) { err = BMQTT5_ERR_MALFORMED_PACKET; goto fail; }
        if (err != BMQTT5_OK) goto fail;
        if (!bmqtt5_dup_bin(a, pass.data, pass.len, &pkt->password, &pkt->password_len)) {
            err = BMQTT5_ERR_OOM; goto fail;
        }
        pos += c;
    }

    if (pos != bl) {
        err = BMQTT5_ERR_MALFORMED_PACKET;
        goto fail;
    }
    *out_consumed = frame_bytes;
    return BMQTT5_OK;

fail:
    bmqtt5_connect_pkt_destroy(pkt);
    return err;
}

/* =========================================================================
 * 2. CONNACK (Type 2)
 * ========================================================================= */
BMQTT5_API void bmqtt5_connack_pkt_init(bmqtt5_connack_pkt_t *pkt, bmqtt5_alloc_t *alloc) {
    if (!pkt) return;
    memset(pkt, 0, sizeof(*pkt));
    bmqtt5_props_init(&pkt->props, alloc);
}

BMQTT5_API void bmqtt5_connack_pkt_destroy(bmqtt5_connack_pkt_t *pkt) {
    if (!pkt) return;
    bmqtt5_props_destroy(&pkt->props);
    memset(pkt, 0, sizeof(*pkt));
}

BMQTT5_API bmqtt5_err_t bmqtt5_encode_connack(
    const bmqtt5_connack_pkt_t *pkt,
    uint8_t                    *out_buf,
    size_t                      out_cap,
    size_t                     *out_len) {
    if (out_len) *out_len = 0u;
    if (!pkt || !out_len) return BMQTT5_ERR_INVALID_ARG;

    size_t props_total = 0u;
    bmqtt5_err_t err = bmqtt5_props_encoded_size(&pkt->props, NULL, &props_total);
    if (err != BMQTT5_OK) return err;

    size_t rem_len = 2u + props_total;
    size_t hdr_len = 0u, total_len = 0u;
    err = bmqtt5_write_fixed_hdr(BMQTT5_PKT_CONNACK, 0x00u, rem_len, out_buf, out_cap, &hdr_len, &total_len);
    *out_len = total_len;
    if (err != BMQTT5_OK || (!out_buf && out_cap == 0u)) return err;

    out_buf[hdr_len]      = pkt->session_present ? 0x01u : 0x00u;
    out_buf[hdr_len + 1u] = pkt->reason_code;
    size_t w = 0u;
    return bmqtt5_props_encode(&pkt->props, out_buf + hdr_len + 2u, out_cap - (hdr_len + 2u), &w);
}

BMQTT5_API bmqtt5_err_t bmqtt5_decode_connack(
    bmqtt5_connack_pkt_t *pkt,
    const uint8_t        *buf,
    size_t                len,
    size_t               *out_consumed) {
    if (out_consumed) *out_consumed = 0u;
    if (!pkt || !out_consumed) return BMQTT5_ERR_INVALID_ARG;

    bmqtt5_frame_view_t fv;
    size_t frame_bytes = 0u;
    bmqtt5_err_t err = bmqtt5_frame_next(buf, len, &fv, &frame_bytes);
    if (err != BMQTT5_OK) return err;
    if (fv.type != BMQTT5_PKT_CONNACK || fv.body_len < 3u) return BMQTT5_ERR_MALFORMED_PACKET;

    uint8_t ack_flags = fv.body[0];
    if ((ack_flags & 0xFEu) != 0u) return BMQTT5_ERR_MALFORMED_PACKET;

    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(pkt->props.alloc);
    bmqtt5_connack_pkt_destroy(pkt);
    bmqtt5_connack_pkt_init(pkt, a);

    pkt->session_present = (ack_flags & 0x01u) != 0u;
    pkt->reason_code     = fv.body[1];

    size_t c = 0u;
    err = bmqtt5_props_decode(&pkt->props, fv.body + 2u, fv.body_len - 2u, &c);
    if (err == BMQTT5_ERR_NEED_MORE) err = BMQTT5_ERR_MALFORMED_PACKET;
    if (err != BMQTT5_OK || (2u + c) != fv.body_len) {
        bmqtt5_connack_pkt_destroy(pkt);
        return (err != BMQTT5_OK) ? err : BMQTT5_ERR_MALFORMED_PACKET;
    }

    *out_consumed = frame_bytes;
    return BMQTT5_OK;
}

/* =========================================================================
 * 3. PUBLISH (Type 3)
 * ========================================================================= */
BMQTT5_API void bmqtt5_publish_pkt_init(bmqtt5_publish_pkt_t *pkt, bmqtt5_alloc_t *alloc) {
    if (!pkt) return;
    memset(pkt, 0, sizeof(*pkt));
    pkt->alloc = bmqtt5_resolve_alloc(alloc);
    bmqtt5_props_init(&pkt->props, pkt->alloc);
}

BMQTT5_API void bmqtt5_publish_pkt_destroy(bmqtt5_publish_pkt_t *pkt) {
    if (!pkt) return;
    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(pkt->alloc);
    bmqtt5_props_destroy(&pkt->props);
    if (pkt->topic)   bmqtt5_mem_free(a, pkt->topic, pkt->topic_len + 1u);
    if (pkt->payload) bmqtt5_mem_free(a, pkt->payload, pkt->payload_len == 0u ? 1u : pkt->payload_len);
    memset(pkt, 0, sizeof(*pkt));
}

static bool bmqtt5_publish_topic_ok(const char *topic, size_t len, bool has_alias) {
    if (len == 0u) {
        /* MQTT 5.0 allows 0-length Topic Name in PUBLISH iff Topic Alias property is set */
        return has_alias;
    }
    return bmqtt5_topic_is_valid_pub_n(topic, len);
}

BMQTT5_API bmqtt5_err_t bmqtt5_encode_publish(
    const bmqtt5_publish_pkt_t *pkt,
    uint8_t                    *out_buf,
    size_t                      out_cap,
    size_t                     *out_len) {
    if (out_len) *out_len = 0u;
    if (!pkt || !out_len) return BMQTT5_ERR_INVALID_ARG;
    if ((int)pkt->qos < 0 || (int)pkt->qos > 2) return BMQTT5_ERR_PROTOCOL_ERROR;
    if (pkt->qos == BMQTT5_QOS_AT_MOST_ONCE && pkt->dup) return BMQTT5_ERR_PROTOCOL_ERROR;
    if (pkt->qos != BMQTT5_QOS_AT_MOST_ONCE && pkt->packet_id == 0u) return BMQTT5_ERR_PROTOCOL_ERROR;
    if (pkt->payload_len > 0u && !pkt->payload) return BMQTT5_ERR_INVALID_ARG;

    if (!bmqtt5_publish_topic_ok(
            pkt->topic,
            pkt->topic_len,
            pkt->props.has_topic_alias && pkt->props.topic_alias > 0u)) {
        return BMQTT5_ERR_INVALID_TOPIC;
    }

    size_t props_total = 0u;
    bmqtt5_err_t err = bmqtt5_props_encoded_size(&pkt->props, NULL, &props_total);
    if (err != BMQTT5_OK) return err;

    size_t pid_bytes = (pkt->qos > BMQTT5_QOS_AT_MOST_ONCE) ? 2u : 0u;
    size_t rem_len   = (2u + pkt->topic_len) + pid_bytes + props_total + pkt->payload_len;

    uint8_t flags = (uint8_t)(
        (pkt->dup ? 0x08u : 0x00u) |
        (((uint8_t)pkt->qos & 0x03u) << 1) |
        (pkt->retain ? 0x01u : 0x00u));

    size_t hdr_len = 0u, total_len = 0u;
    err = bmqtt5_write_fixed_hdr(BMQTT5_PKT_PUBLISH, flags, rem_len, out_buf, out_cap, &hdr_len, &total_len);
    *out_len = total_len;
    if (err != BMQTT5_OK || (!out_buf && out_cap == 0u)) return err;

    size_t pos = hdr_len;
    size_t w   = 0u;
    err = bmqtt5_encode_utf8_str(pkt->topic ? pkt->topic : "", pkt->topic_len, out_buf + pos, out_cap - pos, &w);
    if (err != BMQTT5_OK) return err;
    pos += w;

    if (pid_bytes > 0u) {
        bmqtt5_put_u16_be(out_buf + pos, pkt->packet_id);
        pos += 2u;
    }

    err = bmqtt5_props_encode(&pkt->props, out_buf + pos, out_cap - pos, &w);
    if (err != BMQTT5_OK) return err;
    pos += w;

    if (pkt->payload_len > 0u) {
        memcpy(out_buf + pos, pkt->payload, pkt->payload_len);
    }
    return BMQTT5_OK;
}

BMQTT5_API bmqtt5_err_t bmqtt5_decode_publish(
    bmqtt5_publish_pkt_t *pkt,
    const uint8_t        *buf,
    size_t                len,
    size_t               *out_consumed) {
    if (out_consumed) *out_consumed = 0u;
    if (!pkt || !out_consumed) return BMQTT5_ERR_INVALID_ARG;

    bmqtt5_frame_view_t fv;
    size_t frame_bytes = 0u;
    bmqtt5_err_t err = bmqtt5_frame_next(buf, len, &fv, &frame_bytes);
    if (err != BMQTT5_OK) return err;
    if (fv.type != BMQTT5_PKT_PUBLISH) return BMQTT5_ERR_MALFORMED_PACKET;

    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(pkt->alloc);
    bmqtt5_publish_pkt_destroy(pkt);
    bmqtt5_publish_pkt_init(pkt, a);

    pkt->dup    = (fv.flags & 0x08u) != 0u;
    pkt->qos    = (bmqtt5_qos_t)((fv.flags >> 1) & 0x03u);
    pkt->retain = (fv.flags & 0x01u) != 0u;

    const uint8_t *b   = fv.body;
    size_t         bl  = fv.body_len;
    size_t         pos = 0u;
    size_t         c   = 0u;

    bmqtt5_str_view_t tv;
    err = bmqtt5_decode_utf8_str(b + pos, bl - pos, &tv, &c);
    if (err == BMQTT5_ERR_NEED_MORE) { err = BMQTT5_ERR_MALFORMED_PACKET; goto fail; }
    if (err != BMQTT5_OK) goto fail;
    pos += c;

    if (pkt->qos > BMQTT5_QOS_AT_MOST_ONCE) {
        if (bl - pos < 2u) { err = BMQTT5_ERR_MALFORMED_PACKET; goto fail; }
        pkt->packet_id = bmqtt5_get_u16_be(b + pos);
        if (pkt->packet_id == 0u) { err = BMQTT5_ERR_PROTOCOL_ERROR; goto fail; }
        pos += 2u;
    }

    err = bmqtt5_props_decode(&pkt->props, b + pos, bl - pos, &c);
    if (err == BMQTT5_ERR_NEED_MORE) { err = BMQTT5_ERR_MALFORMED_PACKET; goto fail; }
    if (err != BMQTT5_OK) goto fail;
    pos += c;

    if (!bmqtt5_publish_topic_ok(
            tv.data,
            tv.len,
            pkt->props.has_topic_alias && pkt->props.topic_alias > 0u)) {
        err = (tv.len == 0u) ? BMQTT5_ERR_PROTOCOL_ERROR : BMQTT5_ERR_INVALID_TOPIC;
        goto fail;
    }
    if (!bmqtt5_dup_str(a, tv.data, tv.len, &pkt->topic, &pkt->topic_len)) {
        err = BMQTT5_ERR_OOM; goto fail;
    }

    size_t pay_len = bl - pos;
    if (pay_len > 0u) {
        if (!bmqtt5_dup_bin(a, b + pos, pay_len, &pkt->payload, &pkt->payload_len)) {
            err = BMQTT5_ERR_OOM; goto fail;
        }
    }

    *out_consumed = frame_bytes;
    return BMQTT5_OK;

fail:
    bmqtt5_publish_pkt_destroy(pkt);
    return err;
}

/* =========================================================================
 * 4 - 7. PUBACK (4), PUBREC (5), PUBREL (6, flags=0x02), PUBCOMP (7)
 *        Includes MQTT 5.0 Compact 2-byte & 3-byte Wire Optimizations!
 * ========================================================================= */
BMQTT5_API void bmqtt5_ack_pkt_init(bmqtt5_ack_pkt_t *pkt, bmqtt5_alloc_t *alloc) {
    if (!pkt) return;
    memset(pkt, 0, sizeof(*pkt));
    bmqtt5_props_init(&pkt->props, alloc);
}

BMQTT5_API void bmqtt5_ack_pkt_destroy(bmqtt5_ack_pkt_t *pkt) {
    if (!pkt) return;
    bmqtt5_props_destroy(&pkt->props);
    memset(pkt, 0, sizeof(*pkt));
}

static bmqtt5_err_t bmqtt5_encode_ack_common(
    bmqtt5_packet_type_t    type,
    uint8_t                 flags,
    const bmqtt5_ack_pkt_t *pkt,
    uint8_t                *out_buf,
    size_t                  out_cap,
    size_t                 *out_len) {
    if (out_len) *out_len = 0u;
    if (!pkt || !out_len) return BMQTT5_ERR_INVALID_ARG;
    if (pkt->packet_id == 0u) return BMQTT5_ERR_PROTOCOL_ERROR;

    size_t props_body = 0u, props_total = 0u;
    bmqtt5_err_t err = bmqtt5_props_encoded_size(&pkt->props, &props_body, &props_total);
    if (err != BMQTT5_OK) return err;

    /*
     * MQTT 5.0 Section 3.4.2.1 / 3.5.2.1 / 3.6.2.1 / 3.7.2.1:
     *   - Reason Code == 0x00 and no properties -> Remaining Length = 2 (Packet ID only)
     *   - Reason Code != 0x00 and no properties -> Remaining Length = 3 (Packet ID + RC)
     *   - Otherwise                             -> Packet ID + RC + Properties
     */
    size_t rem_len = 0u;
    if (props_body == 0u && pkt->reason_code == 0x00u) {
        rem_len = 2u;
    } else if (props_body == 0u) {
        rem_len = 3u;
    } else {
        rem_len = 3u + props_total;
    }

    size_t hdr_len = 0u, total_len = 0u;
    err = bmqtt5_write_fixed_hdr(type, flags, rem_len, out_buf, out_cap, &hdr_len, &total_len);
    *out_len = total_len;
    if (err != BMQTT5_OK || (!out_buf && out_cap == 0u)) return err;

    bmqtt5_put_u16_be(out_buf + hdr_len, pkt->packet_id);
    if (rem_len >= 3u) {
        out_buf[hdr_len + 2u] = pkt->reason_code;
    }
    if (rem_len > 3u) {
        size_t w = 0u;
        return bmqtt5_props_encode(&pkt->props, out_buf + hdr_len + 3u, out_cap - (hdr_len + 3u), &w);
    }
    return BMQTT5_OK;
}

static bmqtt5_err_t bmqtt5_decode_ack_common(
    bmqtt5_packet_type_t expected_type,
    bmqtt5_ack_pkt_t    *pkt,
    const uint8_t       *buf,
    size_t               len,
    size_t              *out_consumed) {
    if (out_consumed) *out_consumed = 0u;
    if (!pkt || !out_consumed) return BMQTT5_ERR_INVALID_ARG;

    bmqtt5_frame_view_t fv;
    size_t frame_bytes = 0u;
    bmqtt5_err_t err = bmqtt5_frame_next(buf, len, &fv, &frame_bytes);
    if (err != BMQTT5_OK) return err;
    if (fv.type != expected_type || fv.body_len < 2u) return BMQTT5_ERR_MALFORMED_PACKET;

    uint16_t pid = bmqtt5_get_u16_be(fv.body);
    if (pid == 0u) return BMQTT5_ERR_PROTOCOL_ERROR;

    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(pkt->props.alloc);
    bmqtt5_ack_pkt_destroy(pkt);
    bmqtt5_ack_pkt_init(pkt, a);
    pkt->packet_id = pid;

    if (fv.body_len == 2u) {
        pkt->reason_code = 0x00u;
    } else if (fv.body_len == 3u) {
        pkt->reason_code = fv.body[2];
    } else {
        pkt->reason_code = fv.body[2];
        size_t c = 0u;
        err = bmqtt5_props_decode(&pkt->props, fv.body + 3u, fv.body_len - 3u, &c);
        if (err == BMQTT5_ERR_NEED_MORE) err = BMQTT5_ERR_MALFORMED_PACKET;
        if (err != BMQTT5_OK || (3u + c) != fv.body_len) {
            bmqtt5_ack_pkt_destroy(pkt);
            return (err != BMQTT5_OK) ? err : BMQTT5_ERR_MALFORMED_PACKET;
        }
    }

    *out_consumed = frame_bytes;
    return BMQTT5_OK;
}

BMQTT5_API bmqtt5_err_t bmqtt5_encode_puback(
    const bmqtt5_ack_pkt_t *pkt, uint8_t *out_buf, size_t out_cap, size_t *out_len) {
    return bmqtt5_encode_ack_common(BMQTT5_PKT_PUBACK, 0x00u, pkt, out_buf, out_cap, out_len);
}
BMQTT5_API bmqtt5_err_t bmqtt5_decode_puback(
    bmqtt5_ack_pkt_t *pkt, const uint8_t *buf, size_t len, size_t *out_consumed) {
    return bmqtt5_decode_ack_common(BMQTT5_PKT_PUBACK, pkt, buf, len, out_consumed);
}

BMQTT5_API bmqtt5_err_t bmqtt5_encode_pubrec(
    const bmqtt5_ack_pkt_t *pkt, uint8_t *out_buf, size_t out_cap, size_t *out_len) {
    return bmqtt5_encode_ack_common(BMQTT5_PKT_PUBREC, 0x00u, pkt, out_buf, out_cap, out_len);
}
BMQTT5_API bmqtt5_err_t bmqtt5_decode_pubrec(
    bmqtt5_ack_pkt_t *pkt, const uint8_t *buf, size_t len, size_t *out_consumed) {
    return bmqtt5_decode_ack_common(BMQTT5_PKT_PUBREC, pkt, buf, len, out_consumed);
}

BMQTT5_API bmqtt5_err_t bmqtt5_encode_pubrel(
    const bmqtt5_ack_pkt_t *pkt, uint8_t *out_buf, size_t out_cap, size_t *out_len) {
    return bmqtt5_encode_ack_common(BMQTT5_PKT_PUBREL, 0x02u, pkt, out_buf, out_cap, out_len);
}
BMQTT5_API bmqtt5_err_t bmqtt5_decode_pubrel(
    bmqtt5_ack_pkt_t *pkt, const uint8_t *buf, size_t len, size_t *out_consumed) {
    return bmqtt5_decode_ack_common(BMQTT5_PKT_PUBREL, pkt, buf, len, out_consumed);
}

BMQTT5_API bmqtt5_err_t bmqtt5_encode_pubcomp(
    const bmqtt5_ack_pkt_t *pkt, uint8_t *out_buf, size_t out_cap, size_t *out_len) {
    return bmqtt5_encode_ack_common(BMQTT5_PKT_PUBCOMP, 0x00u, pkt, out_buf, out_cap, out_len);
}
BMQTT5_API bmqtt5_err_t bmqtt5_decode_pubcomp(
    bmqtt5_ack_pkt_t *pkt, const uint8_t *buf, size_t len, size_t *out_consumed) {
    return bmqtt5_decode_ack_common(BMQTT5_PKT_PUBCOMP, pkt, buf, len, out_consumed);
}

/* =========================================================================
 * 8 & 9. SUBSCRIBE (Type 8, flags=0x02) & SUBACK (Type 9)
 * ========================================================================= */
BMQTT5_API void bmqtt5_subscribe_pkt_init(bmqtt5_subscribe_pkt_t *pkt, bmqtt5_alloc_t *alloc) {
    if (!pkt) return;
    memset(pkt, 0, sizeof(*pkt));
    pkt->alloc = bmqtt5_resolve_alloc(alloc);
    bmqtt5_props_init(&pkt->props, pkt->alloc);
}

BMQTT5_API void bmqtt5_subscribe_pkt_destroy(bmqtt5_subscribe_pkt_t *pkt) {
    if (!pkt) return;
    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(pkt->alloc);
    bmqtt5_props_destroy(&pkt->props);
    if (pkt->subs) {
        for (size_t i = 0u; i < pkt->sub_count; ++i) {
            bmqtt5_mem_free(a, pkt->subs[i].topic_filter, pkt->subs[i].topic_filter_len + 1u);
        }
        bmqtt5_mem_free(a, pkt->subs, pkt->sub_cap * sizeof(bmqtt5_sub_entry_t));
    }
    memset(pkt, 0, sizeof(*pkt));
}

static bmqtt5_err_t bmqtt5_subscribe_add_n(
    bmqtt5_subscribe_pkt_t *pkt,
    const char             *filter,
    size_t                  filter_len,
    bmqtt5_qos_t            max_qos,
    bool                    no_local,
    bool                    retain_as_published,
    uint8_t                 retain_handling) {
    if (!pkt || !filter) return BMQTT5_ERR_INVALID_ARG;
    if ((int)max_qos < 0 || (int)max_qos > 2 || retain_handling > 2u) {
        return BMQTT5_ERR_PROTOCOL_ERROR;
    }
    if (!bmqtt5_topic_is_valid_filter_n(filter, filter_len)) {
        return BMQTT5_ERR_INVALID_TOPIC;
    }

    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(pkt->alloc);
    if (pkt->sub_count == pkt->sub_cap) {
        size_t new_cap = (pkt->sub_cap == 0u) ? 4u : (pkt->sub_cap * 2u);
        bmqtt5_sub_entry_t *ns = (bmqtt5_sub_entry_t *)bmqtt5_mem_alloc(
            a, new_cap * sizeof(bmqtt5_sub_entry_t));
        if (!ns) return BMQTT5_ERR_OOM;
        if (pkt->subs && pkt->sub_count > 0u) {
            memcpy(ns, pkt->subs, pkt->sub_count * sizeof(bmqtt5_sub_entry_t));
        }
        if (pkt->subs) {
            bmqtt5_mem_free(a, pkt->subs, pkt->sub_cap * sizeof(bmqtt5_sub_entry_t));
        }
        pkt->subs    = ns;
        pkt->sub_cap = new_cap;
    }

    char *fcopy = NULL;
    size_t flen = 0u;
    if (!bmqtt5_dup_str(a, filter, filter_len, &fcopy, &flen)) return BMQTT5_ERR_OOM;

    bmqtt5_sub_entry_t *e = &pkt->subs[pkt->sub_count++];
    e->topic_filter        = fcopy;
    e->topic_filter_len    = flen;
    e->max_qos             = max_qos;
    e->no_local            = no_local;
    e->retain_as_published = retain_as_published;
    e->retain_handling     = retain_handling;
    return BMQTT5_OK;
}

BMQTT5_API bmqtt5_err_t bmqtt5_subscribe_add(
    bmqtt5_subscribe_pkt_t *pkt,
    const char             *topic_filter,
    bmqtt5_qos_t            max_qos,
    bool                    no_local,
    bool                    retain_as_published,
    uint8_t                 retain_handling) {
    if (!topic_filter) return BMQTT5_ERR_INVALID_ARG;
    return bmqtt5_subscribe_add_n(
        pkt, topic_filter, strlen(topic_filter), max_qos, no_local, retain_as_published, retain_handling);
}

BMQTT5_API bmqtt5_err_t bmqtt5_encode_subscribe(
    const bmqtt5_subscribe_pkt_t *pkt,
    uint8_t                      *out_buf,
    size_t                        out_cap,
    size_t                       *out_len) {
    if (out_len) *out_len = 0u;
    if (!pkt || !out_len) return BMQTT5_ERR_INVALID_ARG;
    if (pkt->packet_id == 0u || pkt->sub_count == 0u) return BMQTT5_ERR_PROTOCOL_ERROR;

    size_t props_total = 0u;
    bmqtt5_err_t err = bmqtt5_props_encoded_size(&pkt->props, NULL, &props_total);
    if (err != BMQTT5_OK) return err;

    size_t rem_len = 2u + props_total;
    for (size_t i = 0u; i < pkt->sub_count; ++i) {
        const bmqtt5_sub_entry_t *e = &pkt->subs[i];
        if ((int)e->max_qos < 0 || (int)e->max_qos > 2 || e->retain_handling > 2u) {
            return BMQTT5_ERR_PROTOCOL_ERROR;
        }
        if (!bmqtt5_topic_is_valid_filter_n(e->topic_filter, e->topic_filter_len)) {
            return BMQTT5_ERR_INVALID_TOPIC;
        }
        rem_len += 2u + e->topic_filter_len + 1u;
    }

    size_t hdr_len = 0u, total_len = 0u;
    err = bmqtt5_write_fixed_hdr(BMQTT5_PKT_SUBSCRIBE, 0x02u, rem_len, out_buf, out_cap, &hdr_len, &total_len);
    *out_len = total_len;
    if (err != BMQTT5_OK || (!out_buf && out_cap == 0u)) return err;

    size_t pos = hdr_len;
    bmqtt5_put_u16_be(out_buf + pos, pkt->packet_id);
    pos += 2u;

    size_t w = 0u;
    err = bmqtt5_props_encode(&pkt->props, out_buf + pos, out_cap - pos, &w);
    if (err != BMQTT5_OK) return err;
    pos += w;

    for (size_t i = 0u; i < pkt->sub_count; ++i) {
        const bmqtt5_sub_entry_t *e = &pkt->subs[i];
        err = bmqtt5_encode_utf8_str(e->topic_filter, e->topic_filter_len, out_buf + pos, out_cap - pos, &w);
        if (err != BMQTT5_OK) return err;
        pos += w;

        uint8_t opt = (uint8_t)(
            ((uint8_t)e->max_qos & 0x03u) |
            (e->no_local ? 0x04u : 0x00u) |
            (e->retain_as_published ? 0x08u : 0x00u) |
            ((e->retain_handling & 0x03u) << 4));
        out_buf[pos++] = opt;
    }

    return BMQTT5_OK;
}

BMQTT5_API bmqtt5_err_t bmqtt5_decode_subscribe(
    bmqtt5_subscribe_pkt_t *pkt,
    const uint8_t          *buf,
    size_t                  len,
    size_t                 *out_consumed) {
    if (out_consumed) *out_consumed = 0u;
    if (!pkt || !out_consumed) return BMQTT5_ERR_INVALID_ARG;

    bmqtt5_frame_view_t fv;
    size_t frame_bytes = 0u;
    bmqtt5_err_t err = bmqtt5_frame_next(buf, len, &fv, &frame_bytes);
    if (err != BMQTT5_OK) return err;
    if (fv.type != BMQTT5_PKT_SUBSCRIBE || fv.body_len < 4u) return BMQTT5_ERR_MALFORMED_PACKET;

    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(pkt->alloc);
    bmqtt5_subscribe_pkt_destroy(pkt);
    bmqtt5_subscribe_pkt_init(pkt, a);

    const uint8_t *b   = fv.body;
    size_t         bl  = fv.body_len;
    size_t         pos = 0u;

    pkt->packet_id = bmqtt5_get_u16_be(b);
    if (pkt->packet_id == 0u) { err = BMQTT5_ERR_PROTOCOL_ERROR; goto fail; }
    pos += 2u;

    size_t c = 0u;
    err = bmqtt5_props_decode(&pkt->props, b + pos, bl - pos, &c);
    if (err == BMQTT5_ERR_NEED_MORE) { err = BMQTT5_ERR_MALFORMED_PACKET; goto fail; }
    if (err != BMQTT5_OK) goto fail;
    pos += c;

    if (pos >= bl) { err = BMQTT5_ERR_PROTOCOL_ERROR; goto fail; }

    while (pos < bl) {
        bmqtt5_str_view_t tf;
        err = bmqtt5_decode_utf8_str(b + pos, bl - pos, &tf, &c);
        if (err == BMQTT5_ERR_NEED_MORE) { err = BMQTT5_ERR_MALFORMED_PACKET; goto fail; }
        if (err != BMQTT5_OK) goto fail;
        pos += c;

        if (pos >= bl) { err = BMQTT5_ERR_MALFORMED_PACKET; goto fail; }
        uint8_t opt = b[pos++];
        if ((opt & 0xC0u) != 0u) { err = BMQTT5_ERR_MALFORMED_PACKET; goto fail; }
        uint8_t qos = (uint8_t)(opt & 0x03u);
        uint8_t rh  = (uint8_t)((opt >> 4) & 0x03u);
        if (qos == 3u || rh == 3u) { err = BMQTT5_ERR_MALFORMED_PACKET; goto fail; }

        err = bmqtt5_subscribe_add_n(
            pkt,
            tf.data,
            tf.len,
            (bmqtt5_qos_t)qos,
            (opt & 0x04u) != 0u,
            (opt & 0x08u) != 0u,
            rh);
        if (err != BMQTT5_OK) goto fail;
    }

    *out_consumed = frame_bytes;
    return BMQTT5_OK;

fail:
    bmqtt5_subscribe_pkt_destroy(pkt);
    return err;
}

/* SUBACK & UNSUBACK shared codec */
BMQTT5_API void bmqtt5_suback_pkt_init(bmqtt5_suback_pkt_t *pkt, bmqtt5_alloc_t *alloc) {
    if (!pkt) return;
    memset(pkt, 0, sizeof(*pkt));
    pkt->alloc = bmqtt5_resolve_alloc(alloc);
    bmqtt5_props_init(&pkt->props, pkt->alloc);
}

BMQTT5_API void bmqtt5_suback_pkt_destroy(bmqtt5_suback_pkt_t *pkt) {
    if (!pkt) return;
    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(pkt->alloc);
    bmqtt5_props_destroy(&pkt->props);
    if (pkt->reason_codes) {
        bmqtt5_mem_free(a, pkt->reason_codes, pkt->reason_count == 0u ? 1u : pkt->reason_count);
    }
    memset(pkt, 0, sizeof(*pkt));
}

static bmqtt5_err_t bmqtt5_encode_suback_like(
    bmqtt5_packet_type_t       type,
    const bmqtt5_suback_pkt_t *pkt,
    uint8_t                   *out_buf,
    size_t                     out_cap,
    size_t                    *out_len) {
    if (out_len) *out_len = 0u;
    if (!pkt || !out_len) return BMQTT5_ERR_INVALID_ARG;
    if (pkt->packet_id == 0u || pkt->reason_count == 0u || !pkt->reason_codes) {
        return BMQTT5_ERR_PROTOCOL_ERROR;
    }

    size_t props_total = 0u;
    bmqtt5_err_t err = bmqtt5_props_encoded_size(&pkt->props, NULL, &props_total);
    if (err != BMQTT5_OK) return err;

    size_t rem_len = 2u + props_total + pkt->reason_count;
    size_t hdr_len = 0u, total_len = 0u;
    err = bmqtt5_write_fixed_hdr(type, 0x00u, rem_len, out_buf, out_cap, &hdr_len, &total_len);
    *out_len = total_len;
    if (err != BMQTT5_OK || (!out_buf && out_cap == 0u)) return err;

    size_t pos = hdr_len;
    bmqtt5_put_u16_be(out_buf + pos, pkt->packet_id);
    pos += 2u;

    size_t w = 0u;
    err = bmqtt5_props_encode(&pkt->props, out_buf + pos, out_cap - pos, &w);
    if (err != BMQTT5_OK) return err;
    pos += w;

    memcpy(out_buf + pos, pkt->reason_codes, pkt->reason_count);
    return BMQTT5_OK;
}

static bmqtt5_err_t bmqtt5_decode_suback_like(
    bmqtt5_packet_type_t expected_type,
    bmqtt5_suback_pkt_t *pkt,
    const uint8_t       *buf,
    size_t               len,
    size_t              *out_consumed) {
    if (out_consumed) *out_consumed = 0u;
    if (!pkt || !out_consumed) return BMQTT5_ERR_INVALID_ARG;

    bmqtt5_frame_view_t fv;
    size_t frame_bytes = 0u;
    bmqtt5_err_t err = bmqtt5_frame_next(buf, len, &fv, &frame_bytes);
    if (err != BMQTT5_OK) return err;
    if (fv.type != expected_type || fv.body_len < 4u) return BMQTT5_ERR_MALFORMED_PACKET;

    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(pkt->alloc);
    bmqtt5_suback_pkt_destroy(pkt);
    bmqtt5_suback_pkt_init(pkt, a);

    pkt->packet_id = bmqtt5_get_u16_be(fv.body);
    if (pkt->packet_id == 0u) { err = BMQTT5_ERR_PROTOCOL_ERROR; goto fail; }

    size_t c = 0u;
    err = bmqtt5_props_decode(&pkt->props, fv.body + 2u, fv.body_len - 2u, &c);
    if (err == BMQTT5_ERR_NEED_MORE) { err = BMQTT5_ERR_MALFORMED_PACKET; goto fail; }
    if (err != BMQTT5_OK) goto fail;

    size_t pos = 2u + c;
    if (pos >= fv.body_len) { err = BMQTT5_ERR_PROTOCOL_ERROR; goto fail; }
    size_t rcnt = fv.body_len - pos;
    if (!bmqtt5_dup_bin(a, fv.body + pos, rcnt, &pkt->reason_codes, &pkt->reason_count)) {
        err = BMQTT5_ERR_OOM; goto fail;
    }

    *out_consumed = frame_bytes;
    return BMQTT5_OK;

fail:
    bmqtt5_suback_pkt_destroy(pkt);
    return err;
}

BMQTT5_API bmqtt5_err_t bmqtt5_encode_suback(
    const bmqtt5_suback_pkt_t *pkt, uint8_t *out_buf, size_t out_cap, size_t *out_len) {
    return bmqtt5_encode_suback_like(BMQTT5_PKT_SUBACK, pkt, out_buf, out_cap, out_len);
}
BMQTT5_API bmqtt5_err_t bmqtt5_decode_suback(
    bmqtt5_suback_pkt_t *pkt, const uint8_t *buf, size_t len, size_t *out_consumed) {
    return bmqtt5_decode_suback_like(BMQTT5_PKT_SUBACK, pkt, buf, len, out_consumed);
}

/* =========================================================================
 * 10 & 11. UNSUBSCRIBE (Type 10, flags=0x02) & UNSUBACK (Type 11)
 * ========================================================================= */
BMQTT5_API void bmqtt5_unsubscribe_pkt_init(bmqtt5_unsubscribe_pkt_t *pkt, bmqtt5_alloc_t *alloc) {
    if (!pkt) return;
    memset(pkt, 0, sizeof(*pkt));
    pkt->alloc = bmqtt5_resolve_alloc(alloc);
    bmqtt5_props_init(&pkt->props, pkt->alloc);
}

BMQTT5_API void bmqtt5_unsubscribe_pkt_destroy(bmqtt5_unsubscribe_pkt_t *pkt) {
    if (!pkt) return;
    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(pkt->alloc);
    bmqtt5_props_destroy(&pkt->props);
    if (pkt->topics) {
        for (size_t i = 0u; i < pkt->topic_count; ++i) {
            bmqtt5_mem_free(a, pkt->topics[i].filter, pkt->topics[i].filter_len + 1u);
        }
        bmqtt5_mem_free(a, pkt->topics, pkt->topic_cap * sizeof(bmqtt5_topic_item_t));
    }
    memset(pkt, 0, sizeof(*pkt));
}

static bmqtt5_err_t bmqtt5_unsubscribe_add_n(
    bmqtt5_unsubscribe_pkt_t *pkt,
    const char               *filter,
    size_t                    filter_len) {
    if (!pkt || !filter) return BMQTT5_ERR_INVALID_ARG;
    if (!bmqtt5_topic_is_valid_filter_n(filter, filter_len)) return BMQTT5_ERR_INVALID_TOPIC;

    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(pkt->alloc);
    if (pkt->topic_count == pkt->topic_cap) {
        size_t new_cap = (pkt->topic_cap == 0u) ? 4u : (pkt->topic_cap * 2u);
        bmqtt5_topic_item_t *nt = (bmqtt5_topic_item_t *)bmqtt5_mem_alloc(
            a, new_cap * sizeof(bmqtt5_topic_item_t));
        if (!nt) return BMQTT5_ERR_OOM;
        if (pkt->topics && pkt->topic_count > 0u) {
            memcpy(nt, pkt->topics, pkt->topic_count * sizeof(bmqtt5_topic_item_t));
        }
        if (pkt->topics) {
            bmqtt5_mem_free(a, pkt->topics, pkt->topic_cap * sizeof(bmqtt5_topic_item_t));
        }
        pkt->topics    = nt;
        pkt->topic_cap = new_cap;
    }

    char *fcopy = NULL;
    size_t flen = 0u;
    if (!bmqtt5_dup_str(a, filter, filter_len, &fcopy, &flen)) return BMQTT5_ERR_OOM;
    pkt->topics[pkt->topic_count].filter     = fcopy;
    pkt->topics[pkt->topic_count].filter_len = flen;
    pkt->topic_count++;
    return BMQTT5_OK;
}

BMQTT5_API bmqtt5_err_t bmqtt5_unsubscribe_add(
    bmqtt5_unsubscribe_pkt_t *pkt,
    const char               *topic_filter) {
    if (!topic_filter) return BMQTT5_ERR_INVALID_ARG;
    return bmqtt5_unsubscribe_add_n(pkt, topic_filter, strlen(topic_filter));
}

BMQTT5_API bmqtt5_err_t bmqtt5_encode_unsubscribe(
    const bmqtt5_unsubscribe_pkt_t *pkt,
    uint8_t                        *out_buf,
    size_t                          out_cap,
    size_t                         *out_len) {
    if (out_len) *out_len = 0u;
    if (!pkt || !out_len) return BMQTT5_ERR_INVALID_ARG;
    if (pkt->packet_id == 0u || pkt->topic_count == 0u) return BMQTT5_ERR_PROTOCOL_ERROR;

    size_t props_total = 0u;
    bmqtt5_err_t err = bmqtt5_props_encoded_size(&pkt->props, NULL, &props_total);
    if (err != BMQTT5_OK) return err;

    size_t rem_len = 2u + props_total;
    for (size_t i = 0u; i < pkt->topic_count; ++i) {
        if (!bmqtt5_topic_is_valid_filter_n(pkt->topics[i].filter, pkt->topics[i].filter_len)) {
            return BMQTT5_ERR_INVALID_TOPIC;
        }
        rem_len += 2u + pkt->topics[i].filter_len;
    }

    size_t hdr_len = 0u, total_len = 0u;
    err = bmqtt5_write_fixed_hdr(BMQTT5_PKT_UNSUBSCRIBE, 0x02u, rem_len, out_buf, out_cap, &hdr_len, &total_len);
    *out_len = total_len;
    if (err != BMQTT5_OK || (!out_buf && out_cap == 0u)) return err;

    size_t pos = hdr_len;
    bmqtt5_put_u16_be(out_buf + pos, pkt->packet_id);
    pos += 2u;

    size_t w = 0u;
    err = bmqtt5_props_encode(&pkt->props, out_buf + pos, out_cap - pos, &w);
    if (err != BMQTT5_OK) return err;
    pos += w;

    for (size_t i = 0u; i < pkt->topic_count; ++i) {
        err = bmqtt5_encode_utf8_str(pkt->topics[i].filter, pkt->topics[i].filter_len, out_buf + pos, out_cap - pos, &w);
        if (err != BMQTT5_OK) return err;
        pos += w;
    }

    return BMQTT5_OK;
}

BMQTT5_API bmqtt5_err_t bmqtt5_decode_unsubscribe(
    bmqtt5_unsubscribe_pkt_t *pkt,
    const uint8_t            *buf,
    size_t                    len,
    size_t                   *out_consumed) {
    if (out_consumed) *out_consumed = 0u;
    if (!pkt || !out_consumed) return BMQTT5_ERR_INVALID_ARG;

    bmqtt5_frame_view_t fv;
    size_t frame_bytes = 0u;
    bmqtt5_err_t err = bmqtt5_frame_next(buf, len, &fv, &frame_bytes);
    if (err != BMQTT5_OK) return err;
    if (fv.type != BMQTT5_PKT_UNSUBSCRIBE || fv.body_len < 4u) return BMQTT5_ERR_MALFORMED_PACKET;

    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(pkt->alloc);
    bmqtt5_unsubscribe_pkt_destroy(pkt);
    bmqtt5_unsubscribe_pkt_init(pkt, a);

    pkt->packet_id = bmqtt5_get_u16_be(fv.body);
    if (pkt->packet_id == 0u) { err = BMQTT5_ERR_PROTOCOL_ERROR; goto fail; }

    size_t c = 0u;
    err = bmqtt5_props_decode(&pkt->props, fv.body + 2u, fv.body_len - 2u, &c);
    if (err == BMQTT5_ERR_NEED_MORE) { err = BMQTT5_ERR_MALFORMED_PACKET; goto fail; }
    if (err != BMQTT5_OK) goto fail;

    size_t pos = 2u + c;
    if (pos >= fv.body_len) { err = BMQTT5_ERR_PROTOCOL_ERROR; goto fail; }

    while (pos < fv.body_len) {
        bmqtt5_str_view_t tf;
        err = bmqtt5_decode_utf8_str(fv.body + pos, fv.body_len - pos, &tf, &c);
        if (err == BMQTT5_ERR_NEED_MORE) { err = BMQTT5_ERR_MALFORMED_PACKET; goto fail; }
        if (err != BMQTT5_OK) goto fail;
        err = bmqtt5_unsubscribe_add_n(pkt, tf.data, tf.len);
        if (err != BMQTT5_OK) goto fail;
        pos += c;
    }

    *out_consumed = frame_bytes;
    return BMQTT5_OK;

fail:
    bmqtt5_unsubscribe_pkt_destroy(pkt);
    return err;
}

BMQTT5_API void bmqtt5_unsuback_pkt_init(bmqtt5_unsuback_pkt_t *pkt, bmqtt5_alloc_t *alloc) {
    bmqtt5_suback_pkt_init(pkt, alloc);
}
BMQTT5_API void bmqtt5_unsuback_pkt_destroy(bmqtt5_unsuback_pkt_t *pkt) {
    bmqtt5_suback_pkt_destroy(pkt);
}
BMQTT5_API bmqtt5_err_t bmqtt5_encode_unsuback(
    const bmqtt5_unsuback_pkt_t *pkt, uint8_t *out_buf, size_t out_cap, size_t *out_len) {
    return bmqtt5_encode_suback_like(BMQTT5_PKT_UNSUBACK, pkt, out_buf, out_cap, out_len);
}
BMQTT5_API bmqtt5_err_t bmqtt5_decode_unsuback(
    bmqtt5_unsuback_pkt_t *pkt, const uint8_t *buf, size_t len, size_t *out_consumed) {
    return bmqtt5_decode_suback_like(BMQTT5_PKT_UNSUBACK, pkt, buf, len, out_consumed);
}

/* =========================================================================
 * 12 & 13. PINGREQ (Type 12) & PINGRESP (Type 13)
 * ========================================================================= */
static bmqtt5_err_t bmqtt5_encode_ping_common(
    bmqtt5_packet_type_t type,
    uint8_t             *out_buf,
    size_t               out_cap,
    size_t              *out_len) {
    if (out_len) *out_len = 2u;
    if (!out_len) return BMQTT5_ERR_INVALID_ARG;
    if (!out_buf && out_cap == 0u) return BMQTT5_OK;
    if (!out_buf || out_cap < 2u) return BMQTT5_ERR_BUFFER_TOO_SMALL;
    out_buf[0] = (uint8_t)(((uint8_t)type & 0x0Fu) << 4);
    out_buf[1] = 0x00u;
    return BMQTT5_OK;
}

static bmqtt5_err_t bmqtt5_decode_ping_common(
    bmqtt5_packet_type_t expected_type,
    const uint8_t       *buf,
    size_t               len,
    size_t              *out_consumed) {
    if (out_consumed) *out_consumed = 0u;
    if (!out_consumed) return BMQTT5_ERR_INVALID_ARG;
    bmqtt5_frame_view_t fv;
    size_t frame_bytes = 0u;
    bmqtt5_err_t err = bmqtt5_frame_next(buf, len, &fv, &frame_bytes);
    if (err != BMQTT5_OK) return err;
    if (fv.type != expected_type || fv.body_len != 0u) return BMQTT5_ERR_MALFORMED_PACKET;
    *out_consumed = frame_bytes;
    return BMQTT5_OK;
}

BMQTT5_API bmqtt5_err_t bmqtt5_encode_pingreq(uint8_t *out_buf, size_t out_cap, size_t *out_len) {
    return bmqtt5_encode_ping_common(BMQTT5_PKT_PINGREQ, out_buf, out_cap, out_len);
}
BMQTT5_API bmqtt5_err_t bmqtt5_decode_pingreq(const uint8_t *buf, size_t len, size_t *out_consumed) {
    return bmqtt5_decode_ping_common(BMQTT5_PKT_PINGREQ, buf, len, out_consumed);
}
BMQTT5_API bmqtt5_err_t bmqtt5_encode_pingresp(uint8_t *out_buf, size_t out_cap, size_t *out_len) {
    return bmqtt5_encode_ping_common(BMQTT5_PKT_PINGRESP, out_buf, out_cap, out_len);
}
BMQTT5_API bmqtt5_err_t bmqtt5_decode_pingresp(const uint8_t *buf, size_t len, size_t *out_consumed) {
    return bmqtt5_decode_ping_common(BMQTT5_PKT_PINGRESP, buf, len, out_consumed);
}

/* =========================================================================
 * 14 & 15. DISCONNECT (Type 14) & AUTH (Type 15)
 * ========================================================================= */
BMQTT5_API void bmqtt5_status_pkt_init(bmqtt5_status_pkt_t *pkt, bmqtt5_alloc_t *alloc) {
    if (!pkt) return;
    memset(pkt, 0, sizeof(*pkt));
    bmqtt5_props_init(&pkt->props, alloc);
}

BMQTT5_API void bmqtt5_status_pkt_destroy(bmqtt5_status_pkt_t *pkt) {
    if (!pkt) return;
    bmqtt5_props_destroy(&pkt->props);
    memset(pkt, 0, sizeof(*pkt));
}

static bmqtt5_err_t bmqtt5_encode_status_common(
    bmqtt5_packet_type_t       type,
    const bmqtt5_status_pkt_t *pkt,
    uint8_t                   *out_buf,
    size_t                     out_cap,
    size_t                    *out_len) {
    if (out_len) *out_len = 0u;
    if (!pkt || !out_len) return BMQTT5_ERR_INVALID_ARG;

    size_t props_body = 0u, props_total = 0u;
    bmqtt5_err_t err = bmqtt5_props_encoded_size(&pkt->props, &props_body, &props_total);
    if (err != BMQTT5_OK) return err;

    /* Compact 0-byte / 1-byte Remaining Length optimization per MQTT 5.0 */
    size_t rem_len = 0u;
    if (props_body == 0u && pkt->reason_code == 0x00u) {
        rem_len = 0u;
    } else if (props_body == 0u) {
        rem_len = 1u;
    } else {
        rem_len = 1u + props_total;
    }

    size_t hdr_len = 0u, total_len = 0u;
    err = bmqtt5_write_fixed_hdr(type, 0x00u, rem_len, out_buf, out_cap, &hdr_len, &total_len);
    *out_len = total_len;
    if (err != BMQTT5_OK || (!out_buf && out_cap == 0u)) return err;

    if (rem_len >= 1u) {
        out_buf[hdr_len] = pkt->reason_code;
    }
    if (rem_len > 1u) {
        size_t w = 0u;
        return bmqtt5_props_encode(&pkt->props, out_buf + hdr_len + 1u, out_cap - (hdr_len + 1u), &w);
    }
    return BMQTT5_OK;
}

static bmqtt5_err_t bmqtt5_decode_status_common(
    bmqtt5_packet_type_t expected_type,
    bmqtt5_status_pkt_t *pkt,
    const uint8_t       *buf,
    size_t               len,
    size_t              *out_consumed) {
    if (out_consumed) *out_consumed = 0u;
    if (!pkt || !out_consumed) return BMQTT5_ERR_INVALID_ARG;

    bmqtt5_frame_view_t fv;
    size_t frame_bytes = 0u;
    bmqtt5_err_t err = bmqtt5_frame_next(buf, len, &fv, &frame_bytes);
    if (err != BMQTT5_OK) return err;
    if (fv.type != expected_type) return BMQTT5_ERR_MALFORMED_PACKET;

    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(pkt->props.alloc);
    bmqtt5_status_pkt_destroy(pkt);
    bmqtt5_status_pkt_init(pkt, a);

    if (fv.body_len == 0u) {
        pkt->reason_code = 0x00u;
    } else if (fv.body_len == 1u) {
        pkt->reason_code = fv.body[0];
    } else {
        pkt->reason_code = fv.body[0];
        size_t c = 0u;
        err = bmqtt5_props_decode(&pkt->props, fv.body + 1u, fv.body_len - 1u, &c);
        if (err == BMQTT5_ERR_NEED_MORE) err = BMQTT5_ERR_MALFORMED_PACKET;
        if (err != BMQTT5_OK || (1u + c) != fv.body_len) {
            bmqtt5_status_pkt_destroy(pkt);
            return (err != BMQTT5_OK) ? err : BMQTT5_ERR_MALFORMED_PACKET;
        }
    }

    *out_consumed = frame_bytes;
    return BMQTT5_OK;
}

BMQTT5_API bmqtt5_err_t bmqtt5_encode_disconnect(
    const bmqtt5_status_pkt_t *pkt, uint8_t *out_buf, size_t out_cap, size_t *out_len) {
    return bmqtt5_encode_status_common(BMQTT5_PKT_DISCONNECT, pkt, out_buf, out_cap, out_len);
}
BMQTT5_API bmqtt5_err_t bmqtt5_decode_disconnect(
    bmqtt5_status_pkt_t *pkt, const uint8_t *buf, size_t len, size_t *out_consumed) {
    return bmqtt5_decode_status_common(BMQTT5_PKT_DISCONNECT, pkt, buf, len, out_consumed);
}

BMQTT5_API bmqtt5_err_t bmqtt5_encode_auth(
    const bmqtt5_status_pkt_t *pkt, uint8_t *out_buf, size_t out_cap, size_t *out_len) {
    return bmqtt5_encode_status_common(BMQTT5_PKT_AUTH, pkt, out_buf, out_cap, out_len);
}
BMQTT5_API bmqtt5_err_t bmqtt5_decode_auth(
    bmqtt5_status_pkt_t *pkt, const uint8_t *buf, size_t len, size_t *out_consumed) {
    return bmqtt5_decode_status_common(BMQTT5_PKT_AUTH, pkt, buf, len, out_consumed);
}
/* --- End bmqtt5_packets.c --- */

/* --- Begin bmqtt5_session.c --- */
/*
 * bmqtt5_session.c - MQTT v5.0 Topic Filter Matcher, Packet-ID Pool & Aliases
 */


#if defined(__unix__) || defined(__APPLE__)
#  include <fcntl.h>
#  include <sys/socket.h>
#  include <unistd.h>
#endif

/* =========================================================================
 * 1. OASIS MQTT v5.0 Section 4.7 Topic & Filter Validation + Matcher
 * ========================================================================= */
BMQTT5_API bool bmqtt5_topic_is_valid_pub_n(const char *topic, size_t len) {
    if (!topic || len == 0u || len > 65535u) return false;
    if (!bmqtt5_utf8_is_valid(topic, len)) return false;
    for (size_t i = 0u; i < len; ++i) {
        if (topic[i] == '+' || topic[i] == '#') return false;
    }
    return true;
}

BMQTT5_API bool bmqtt5_topic_is_valid_pub(const char *topic) {
    if (!topic) return false;
    return bmqtt5_topic_is_valid_pub_n(topic, strlen(topic));
}

static bool bmqtt5_unwrap_shared_filter(
    const char  *filter,
    size_t       len,
    const char **out_inner,
    size_t      *out_inner_len) {
    /* Optional MQTT 5.0 Section 4.8.2 `$share/{ShareName}/{filter}` prefix */
    if (len >= 7u && memcmp(filter, "$share/", 7u) == 0) {
        size_t pos = 7u;
        size_t sname_start = pos;
        while (pos < len && filter[pos] != '/') {
            if (filter[pos] == '+' || filter[pos] == '#') return false;
            pos++;
        }
        if (pos == sname_start || pos >= len) return false; /* Empty ShareName or missing `/` */
        pos++; /* Skip `/` after ShareName */
        if (pos >= len) return false; /* Empty inner filter */
        *out_inner     = filter + pos;
        *out_inner_len = len - pos;
        return true;
    }
    *out_inner     = filter;
    *out_inner_len = len;
    return true;
}

BMQTT5_API bool bmqtt5_topic_is_valid_filter_n(const char *filter, size_t len) {
    if (!filter || len == 0u || len > 65535u) return false;
    if (!bmqtt5_utf8_is_valid(filter, len)) return false;

    const char *f = NULL;
    size_t flen = 0u;
    if (!bmqtt5_unwrap_shared_filter(filter, len, &f, &flen)) {
        return false;
    }

    for (size_t i = 0u; i < flen; ++i) {
        char c = f[i];
        if (c == '+') {
            if (i > 0u && f[i - 1u] != '/') return false;
            if (i + 1u < flen && f[i + 1u] != '/') return false;
        } else if (c == '#') {
            if (i > 0u && f[i - 1u] != '/') return false;
            if (i + 1u != flen) return false;
        }
    }
    return true;
}

BMQTT5_API bool bmqtt5_topic_is_valid_filter(const char *filter) {
    if (!filter) return false;
    return bmqtt5_topic_is_valid_filter_n(filter, strlen(filter));
}

BMQTT5_API bool bmqtt5_topic_matches_n(
    const char *filter,
    size_t      filter_len,
    const char *topic,
    size_t      topic_len) {
    if (!bmqtt5_topic_is_valid_filter_n(filter, filter_len) ||
        !bmqtt5_topic_is_valid_pub_n(topic, topic_len)) {
        return false;
    }

    const char *f = NULL;
    size_t flen = 0u;
    if (!bmqtt5_unwrap_shared_filter(filter, filter_len, &f, &flen)) {
        return false;
    }

    /*
     * MQTT 5.0 Section 4.7.2: Filters starting with a wildcard (`#` or `+`)
     * MUST NOT match Topic Names beginning with a leading `$` (e.g. `$SYS/...`).
     */
    if (topic[0] == '$' && (f[0] == '+' || f[0] == '#')) {
        return false;
    }

    size_t fi = 0u;
    size_t ti = 0u;
    for (;;) {
        size_t fend = fi;
        while (fend < flen && f[fend] != '/') fend++;
        size_t flvl_len = fend - fi;

        if (flvl_len == 1u && f[fi] == '#') {
            return true;
        }

        size_t tend = ti;
        while (tend < topic_len && topic[tend] != '/') tend++;
        size_t tlvl_len = tend - ti;

        if (!(flvl_len == 1u && f[fi] == '+')) {
            if (flvl_len != tlvl_len ||
                (flvl_len > 0u && memcmp(f + fi, topic + ti, flvl_len) != 0)) {
                return false;
            }
        }

        bool f_has_slash = (fend < flen);
        bool t_has_slash = (tend < topic_len);

        if (!f_has_slash && !t_has_slash) {
            return true;
        }
        if (!t_has_slash && f_has_slash) {
            return (flen - fend == 2u && f[fend] == '/' && f[fend + 1u] == '#');
        }
        if (t_has_slash && !f_has_slash) {
            return false;
        }

        fi = fend + 1u;
        ti = tend + 1u;
    }
}

BMQTT5_API bool bmqtt5_topic_matches(const char *filter, const char *topic) {
    if (!filter || !topic) return false;
    return bmqtt5_topic_matches_n(filter, strlen(filter), topic, strlen(topic));
}

/* =========================================================================
 * 2. Compact Packet-ID Allocator (`1..65535` Bitmap + Ring Cursor)
 * ========================================================================= */
BMQTT5_API void bmqtt5_pid_pool_init(bmqtt5_pid_pool_t *pool, uint16_t receive_maximum) {
    bmqtt5_pid_pool_reset(pool, receive_maximum);
}

BMQTT5_API void bmqtt5_pid_pool_reset(bmqtt5_pid_pool_t *pool, uint16_t receive_maximum) {
    if (!pool) return;
    memset(pool, 0, sizeof(*pool));
    pool->bits[0]     = 1ULL; /* Permanently mark Packet ID 0 as unavailable */
    pool->cursor      = 1u;
    pool->in_use      = 0u;
    pool->receive_max = (receive_maximum == 0u) ? 65535u : receive_maximum;
}

BMQTT5_API uint16_t bmqtt5_pid_acquire(bmqtt5_pid_pool_t *pool) {
    if (!pool) return 0u;
    if (pool->in_use >= pool->receive_max || pool->in_use >= 65535u) {
        return 0u;
    }

    /* Fast word scan starting from `pool->cursor` across 1024 64-bit words */
    uint32_t start_word = (uint32_t)(pool->cursor >> 6);
    uint32_t start_bit  = (uint32_t)(pool->cursor & 63u);

    for (uint32_t step = 0u; step <= 1024u; ++step) {
        uint32_t widx = (start_word + step) & 1023u;
        uint64_t used = pool->bits[widx];
        if (used == UINT64_MAX) continue;

        uint32_t bstart = (step == 0u) ? start_bit : 0u;
        for (uint32_t b = bstart; b < 64u; ++b) {
            uint64_t mask = 1ULL << b;
            if ((used & mask) == 0ULL) {
                uint16_t pid = (uint16_t)((widx << 6) | b);
                if (pid == 0u) continue;
                pool->bits[widx] |= mask;
                pool->in_use++;
                pool->cursor = (pid == 65535u) ? 1u : (uint16_t)(pid + 1u);
                return pid;
            }
        }
    }
    return 0u;
}

BMQTT5_API bool bmqtt5_pid_release(bmqtt5_pid_pool_t *pool, uint16_t packet_id) {
    if (!pool || packet_id == 0u) return false;
    uint32_t widx = (uint32_t)(packet_id >> 6);
    uint64_t mask = 1ULL << (packet_id & 63u);
    if ((pool->bits[widx] & mask) == 0ULL) {
        return false;
    }
    pool->bits[widx] &= ~mask;
    pool->in_use--;
    return true;
}

BMQTT5_API bool bmqtt5_pid_is_in_use(const bmqtt5_pid_pool_t *pool, uint16_t packet_id) {
    if (!pool || packet_id == 0u) return false;
    uint32_t widx = (uint32_t)(packet_id >> 6);
    uint64_t mask = 1ULL << (packet_id & 63u);
    return (pool->bits[widx] & mask) != 0ULL;
}

BMQTT5_API uint16_t bmqtt5_pid_in_use_count(const bmqtt5_pid_pool_t *pool) {
    return pool ? pool->in_use : 0u;
}

/* =========================================================================
 * 3. MQTT v5.0 Topic Alias Session Table (`bmqtt5_alias_table_t`)
 * ========================================================================= */
BMQTT5_API bool bmqtt5_alias_table_init(
    bmqtt5_alias_table_t *tbl,
    uint16_t              max_alias,
    bmqtt5_alloc_t       *alloc) {
    if (!tbl) return false;
    memset(tbl, 0, sizeof(*tbl));
    tbl->alloc     = bmqtt5_resolve_alloc(alloc);
    tbl->max_alias = max_alias;
    if (max_alias > 0u) {
        tbl->slots = (bmqtt5_alias_slot_t *)bmqtt5_mem_alloc(
            tbl->alloc, (size_t)max_alias * sizeof(bmqtt5_alias_slot_t));
        if (!tbl->slots) {
            tbl->max_alias = 0u;
            return false;
        }
        memset(tbl->slots, 0, (size_t)max_alias * sizeof(bmqtt5_alias_slot_t));
    }
    return true;
}

BMQTT5_API void bmqtt5_alias_table_clear(bmqtt5_alias_table_t *tbl) {
    if (!tbl || !tbl->slots) return;
    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(tbl->alloc);
    for (uint16_t i = 0u; i < tbl->max_alias; ++i) {
        if (tbl->slots[i].topic) {
            bmqtt5_mem_free(a, tbl->slots[i].topic, tbl->slots[i].topic_len + 1u);
            tbl->slots[i].topic     = NULL;
            tbl->slots[i].topic_len = 0u;
        }
    }
}

BMQTT5_API void bmqtt5_alias_table_destroy(bmqtt5_alias_table_t *tbl) {
    if (!tbl) return;
    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(tbl->alloc);
    bmqtt5_alias_table_clear(tbl);
    if (tbl->slots) {
        bmqtt5_mem_free(a, tbl->slots, (size_t)tbl->max_alias * sizeof(bmqtt5_alias_slot_t));
    }
    memset(tbl, 0, sizeof(*tbl));
}

BMQTT5_API bmqtt5_err_t bmqtt5_alias_set(
    bmqtt5_alias_table_t *tbl,
    uint16_t              alias,
    const char           *topic,
    size_t                topic_len) {
    if (!tbl || !topic) return BMQTT5_ERR_INVALID_ARG;
    if (alias == 0u || alias > tbl->max_alias) return BMQTT5_ERR_PROTOCOL_ERROR;
    if (!bmqtt5_topic_is_valid_pub_n(topic, topic_len)) return BMQTT5_ERR_INVALID_TOPIC;

    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(tbl->alloc);
    char *tcopy = NULL;
    size_t tlen = 0u;
    if (!bmqtt5_dup_str(a, topic, topic_len, &tcopy, &tlen)) return BMQTT5_ERR_OOM;

    bmqtt5_alias_slot_t *slot = &tbl->slots[alias - 1u];
    if (slot->topic) {
        bmqtt5_mem_free(a, slot->topic, slot->topic_len + 1u);
    }
    slot->topic     = tcopy;
    slot->topic_len = tlen;
    return BMQTT5_OK;
}

BMQTT5_API const char *bmqtt5_alias_get(
    const bmqtt5_alias_table_t *tbl,
    uint16_t                    alias,
    size_t                     *out_len) {
    if (out_len) *out_len = 0u;
    if (!tbl || !tbl->slots || alias == 0u || alias > tbl->max_alias) return NULL;
    const bmqtt5_alias_slot_t *slot = &tbl->slots[alias - 1u];
    if (!slot->topic) return NULL;
    if (out_len) *out_len = slot->topic_len;
    return slot->topic;
}

BMQTT5_API bmqtt5_err_t bmqtt5_alias_resolve_rx(
    bmqtt5_alias_table_t *tbl,
    bmqtt5_publish_pkt_t *pub) {
    if (!tbl || !pub) return BMQTT5_ERR_INVALID_ARG;
    if (!pub->props.has_topic_alias) {
        return (pub->topic_len > 0u) ? BMQTT5_OK : BMQTT5_ERR_PROTOCOL_ERROR;
    }

    uint16_t alias = pub->props.topic_alias;
    if (alias == 0u || alias > tbl->max_alias) {
        return BMQTT5_ERR_PROTOCOL_ERROR;
    }

    if (pub->topic_len > 0u) {
        return bmqtt5_alias_set(tbl, alias, pub->topic, pub->topic_len);
    }

    size_t resolved_len = 0u;
    const char *resolved = bmqtt5_alias_get(tbl, alias, &resolved_len);
    if (!resolved) {
        return BMQTT5_ERR_PROTOCOL_ERROR;
    }
    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(pub->alloc);
    char *copy = NULL;
    size_t clen = 0u;
    if (!bmqtt5_dup_str(a, resolved, resolved_len, &copy, &clen)) return BMQTT5_ERR_OOM;
    if (pub->topic) {
        bmqtt5_mem_free(a, pub->topic, pub->topic_len + 1u);
    }
    pub->topic     = copy;
    pub->topic_len = clen;
    return BMQTT5_OK;
}

/* =========================================================================
 * 4. Optional POSIX Non-Blocking Loopback `socketpair` Helper
 * ========================================================================= */
#if defined(__unix__) || defined(__APPLE__)
static bool bmqtt5_set_nonblock_fd(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return false;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

BMQTT5_API bool bmqtt5_socketpair_nonblock(int out_fds[2]) {
    if (!out_fds) return false;
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, out_fds) != 0) {
        return false;
    }
    if (!bmqtt5_set_nonblock_fd(out_fds[0]) || !bmqtt5_set_nonblock_fd(out_fds[1])) {
        close(out_fds[0]);
        close(out_fds[1]);
        return false;
    }
    return true;
}
#endif
/* --- End bmqtt5_session.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BMQTT5_IMPLEMENTATION_INCLUDED */
#endif /* BMQTT5_IMPLEMENTATION */
