/*
 * bmqtt5_packets.c - All 15 MQTT v5.0 Control Packet Codecs & Frame Streamer
 */

#include "bmqtt5_internal.h"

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
