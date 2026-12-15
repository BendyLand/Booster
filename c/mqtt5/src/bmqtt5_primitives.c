/*
 * bmqtt5_primitives.c - MQTT v5.0 Wire Primitives, UTF-8 Rules & Properties Codec
 */

#include "bmqtt5_internal.h"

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
