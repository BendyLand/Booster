/*
 * bbeast_ws.c - Sans-I/O RFC 6455 WebSocket handshake (SHA-1 + Base64),
 *               frame encoder, and incremental fragmented-message decoder
 */

#include "bbeast_internal.h"

/* -------------------------------------------------------------------------
 * Strict UTF-8 Validator (for RFC 6455 TEXT payloads & CLOSE reason strings)
 * ------------------------------------------------------------------------- */
BBEAST_INTERNAL bool bbeast_priv_validate_utf8(const uint8_t *data, size_t len) {
    size_t i = 0;
    while (i < len) {
        uint8_t b0 = data[i];
        if (b0 < 0x80u) {
            i++;
            continue;
        }
        size_t need = 0;
        uint32_t cp = 0;
        if (b0 >= 0xC2u && b0 <= 0xDFu) {
            need = 1u; cp = b0 & 0x1Fu;
        } else if (b0 >= 0xE0u && b0 <= 0xEFu) {
            need = 2u; cp = b0 & 0x0Fu;
        } else if (b0 >= 0xF0u && b0 <= 0xF4u) {
            need = 3u; cp = b0 & 0x07u;
        } else {
            return false;
        }
        if (i + need >= len) return false;
        for (size_t k = 1u; k <= need; ++k) {
            uint8_t bk = data[i + k];
            if ((bk & 0xC0u) != 0x80u) return false;
            cp = (cp << 6u) | (uint32_t)(bk & 0x3Fu);
        }
        if ((need == 1u && cp < 0x80u) ||
            (need == 2u && (cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu))) ||
            (need == 3u && (cp < 0x10000u || cp > 0x10FFFFu)))
        {
            return false;
        }
        i += 1u + need;
    }
    return true;
}

/* -------------------------------------------------------------------------
 * Self-Contained RFC 3174 SHA-1 & RFC 4648 Base64 (for Sec-WebSocket-Accept)
 * ------------------------------------------------------------------------- */
static inline uint32_t bb_rotl32(uint32_t x, unsigned int n) {
    return (x << n) | (x >> (32u - n));
}

static void bb_sha1_block(uint32_t h[5], const uint8_t block[64]) {
    uint32_t w[80];
    for (int i = 0; i < 16; ++i) {
        w[i] = ((uint32_t)block[i * 4] << 24u) |
               ((uint32_t)block[i * 4 + 1] << 16u) |
               ((uint32_t)block[i * 4 + 2] << 8u) |
               ((uint32_t)block[i * 4 + 3]);
    }
    for (int i = 16; i < 80; ++i) {
        w[i] = bb_rotl32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1u);
    }

    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; ++i) {
        uint32_t f, k;
        if (i < 20) {
            f = (b & c) | ((~b) & d);
            k = 0x5A827999u;
        } else if (i < 40) {
            f = b ^ c ^ d;
            k = 0x6ED9EBA1u;
        } else if (i < 60) {
            f = (b & c) | (b & d) | (c & d);
            k = 0x8F1BBCDCu;
        } else {
            f = b ^ c ^ d;
            k = 0xCA62C1D6u;
        }
        uint32_t temp = bb_rotl32(a, 5u) + f + e + k + w[i];
        e = d;
        d = c;
        c = bb_rotl32(b, 30u);
        b = a;
        a = temp;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
}

static void bb_sha1(const uint8_t *data, size_t len, uint8_t digest[20]) {
    uint32_t h[5] = {
        0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u
    };
    size_t off = 0;
    while (len - off >= 64u) {
        bb_sha1_block(h, data + off);
        off += 64u;
    }

    uint8_t tail[128];
    memset(tail, 0, sizeof(tail));
    size_t rem = len - off;
    if (rem > 0) memcpy(tail, data + off, rem);
    tail[rem] = 0x80u;

    size_t blocks = (rem >= 56u) ? 2u : 1u;
    uint64_t bit_len = (uint64_t)len * 8ULL;
    size_t len_off = blocks * 64u - 8u;
    for (int i = 0; i < 8; ++i) {
        tail[len_off + (size_t)i] = (uint8_t)(bit_len >> ((7 - i) * 8));
    }

    bb_sha1_block(h, tail);
    if (blocks == 2u) bb_sha1_block(h, tail + 64u);

    for (int i = 0; i < 5; ++i) {
        digest[i * 4]     = (uint8_t)(h[i] >> 24u);
        digest[i * 4 + 1] = (uint8_t)(h[i] >> 16u);
        digest[i * 4 + 2] = (uint8_t)(h[i] >> 8u);
        digest[i * 4 + 3] = (uint8_t)(h[i]);
    }
}

static void bb_base64_encode_20(const uint8_t in[20], char out[29]) {
    static const char b64[64] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t w = 0;
    for (size_t i = 0; i < 18u; i += 3u) {
        uint32_t v = ((uint32_t)in[i] << 16u) | ((uint32_t)in[i + 1u] << 8u) | in[i + 2u];
        out[w++] = b64[(v >> 18u) & 0x3Fu];
        out[w++] = b64[(v >> 12u) & 0x3Fu];
        out[w++] = b64[(v >> 6u) & 0x3Fu];
        out[w++] = b64[v & 0x3Fu];
    }
    /* Final 2 bytes (18, 19) -> 3 chars + '=' */
    uint32_t v = ((uint32_t)in[18] << 16u) | ((uint32_t)in[19] << 8u);
    out[w++] = b64[(v >> 18u) & 0x3Fu];
    out[w++] = b64[(v >> 12u) & 0x3Fu];
    out[w++] = b64[(v >> 6u) & 0x3Fu];
    out[w++] = '=';
    out[w]   = '\0';
}

/* -------------------------------------------------------------------------
 * RFC 6455 Handshake Helpers
 * ------------------------------------------------------------------------- */
BBEAST_API bool bbeast_ws_accept_key(const char *sec_websocket_key, char out_accept_b64[29]) {
    static const char k_guid[] = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    if (!sec_websocket_key || !out_accept_b64) return false;
    size_t klen = strlen(sec_websocket_key);
    if (klen == 0 || klen > 128u) return false;

    uint8_t concat[192];
    memcpy(concat, sec_websocket_key, klen);
    memcpy(concat + klen, k_guid, 36u);

    uint8_t sha[20];
    bb_sha1(concat, klen + 36u, sha);
    bb_base64_encode_20(sha, out_accept_b64);
    return true;
}

BBEAST_API bool bbeast_ws_build_upgrade_request(
    const char        *host,
    const char        *target,
    const char        *sec_websocket_key,
    bbeast_http_msg_t *out_req,
    bbeast_alloc_t    *alloc)
{
    if (!host || !target || !sec_websocket_key || !out_req) return false;
    bbeast_http_msg_init(out_req, true, alloc);
    if (!bbeast_http_set_request(out_req, "GET", target, 1) ||
        !bbeast_http_set_header(out_req, "Host", host) ||
        !bbeast_http_set_header(out_req, "Upgrade", "websocket") ||
        !bbeast_http_set_header(out_req, "Connection", "Upgrade") ||
        !bbeast_http_set_header(out_req, "Sec-WebSocket-Key", sec_websocket_key) ||
        !bbeast_http_set_header(out_req, "Sec-WebSocket-Version", "13"))
    {
        bbeast_http_msg_destroy(out_req);
        return false;
    }
    return true;
}

BBEAST_API bbeast_err_t bbeast_ws_validate_upgrade_request(
    const bbeast_http_msg_t *req,
    char                     out_accept_b64[29])
{
    if (!req || !req->is_request || !req->method) return BBEAST_ERR_WS_HANDSHAKE;
    if (strcmp(req->method, "GET") != 0 || req->version_minor < 1) {
        return BBEAST_ERR_WS_HANDSHAKE;
    }

    size_t ulen = 0, clen = 0, vlen = 0, klen = 0;
    const char *upg  = bbeast_http_get_header(req, "Upgrade", &ulen);
    const char *conn = bbeast_http_get_header(req, "Connection", &clen);
    const char *ver  = bbeast_http_get_header(req, "Sec-WebSocket-Version", &vlen);
    const char *key  = bbeast_http_get_header(req, "Sec-WebSocket-Key", &klen);

    if (!upg || !bb_header_has_token(upg, ulen, "websocket")) return BBEAST_ERR_WS_HANDSHAKE;
    if (!conn || !bb_header_has_token(conn, clen, "Upgrade")) return BBEAST_ERR_WS_HANDSHAKE;
    if (!ver || vlen != 2u || memcmp(ver, "13", 2u) != 0)     return BBEAST_ERR_WS_HANDSHAKE;
    if (!key || klen == 0)                                    return BBEAST_ERR_WS_HANDSHAKE;

    char accept_tmp[29];
    if (!bbeast_ws_accept_key(key, accept_tmp)) return BBEAST_ERR_WS_HANDSHAKE;
    if (out_accept_b64) memcpy(out_accept_b64, accept_tmp, 29u);
    return BBEAST_OK;
}

BBEAST_API bbeast_err_t bbeast_ws_build_upgrade_response(
    const bbeast_http_msg_t *req,
    bbeast_http_msg_t       *out_resp,
    bbeast_alloc_t          *alloc)
{
    if (!req || !out_resp) return BBEAST_ERR_INVALID_ARG;
    char accept_key[29];
    bbeast_err_t err = bbeast_ws_validate_upgrade_request(req, accept_key);
    if (err != BBEAST_OK) return err;

    bbeast_http_msg_init(out_resp, false, alloc);
    if (!bbeast_http_set_response(out_resp, 101, "Switching Protocols", 1) ||
        !bbeast_http_set_header(out_resp, "Upgrade", "websocket") ||
        !bbeast_http_set_header(out_resp, "Connection", "Upgrade") ||
        !bbeast_http_set_header(out_resp, "Sec-WebSocket-Accept", accept_key))
    {
        bbeast_http_msg_destroy(out_resp);
        return BBEAST_ERR_OOM;
    }
    return BBEAST_OK;
}

BBEAST_API bbeast_err_t bbeast_ws_validate_upgrade_response(
    const bbeast_http_msg_t *resp,
    const char              *expected_client_key)
{
    if (!resp || resp->is_request || !expected_client_key) return BBEAST_ERR_WS_HANDSHAKE;
    if (resp->status != 101) return BBEAST_ERR_WS_HANDSHAKE;

    size_t ulen = 0, clen = 0, alen = 0;
    const char *upg  = bbeast_http_get_header(resp, "Upgrade", &ulen);
    const char *conn = bbeast_http_get_header(resp, "Connection", &clen);
    const char *acc  = bbeast_http_get_header(resp, "Sec-WebSocket-Accept", &alen);

    if (!upg || !bb_header_has_token(upg, ulen, "websocket")) return BBEAST_ERR_WS_HANDSHAKE;
    if (!conn || !bb_header_has_token(conn, clen, "Upgrade")) return BBEAST_ERR_WS_HANDSHAKE;
    if (!acc || alen != 28u) return BBEAST_ERR_WS_HANDSHAKE;

    char expected_accept[29];
    if (!bbeast_ws_accept_key(expected_client_key, expected_accept)) return BBEAST_ERR_WS_HANDSHAKE;
    if (memcmp(acc, expected_accept, 28u) != 0) return BBEAST_ERR_WS_HANDSHAKE;
    return BBEAST_OK;
}

/* -------------------------------------------------------------------------
 * Sans-I/O RFC 6455 WebSocket Frame Encoder
 * ------------------------------------------------------------------------- */
static bool bb_ws_is_valid_close_code(uint16_t code) {
    if (code < 1000u) return false;
    if (code >= 1000u && code <= 1003u) return true;
    if (code >= 1007u && code <= 1011u) return true;
    if (code >= 3000u && code <= 4999u) return true;
    return false;
}

BBEAST_API size_t bbeast_ws_encoded_size(size_t payload_len, bool masked) {
    size_t hdr = 2u;
    if (payload_len >= 65536u)    hdr += 8u;
    else if (payload_len >= 126u) hdr += 2u;
    if (masked) hdr += 4u;
    return hdr + payload_len;
}

BBEAST_API bbeast_err_t bbeast_ws_encode_frame(
    bbeast_ws_opcode_t opcode,
    bool               fin,
    bool               masked,
    uint32_t           mask_key,
    const void        *payload,
    size_t             payload_len,
    uint8_t           *out_buf,
    size_t             out_cap,
    size_t            *out_len)
{
    if (out_len) *out_len = 0;
    if (payload_len > 0 && !payload) return BBEAST_ERR_INVALID_ARG;

    bool is_ctrl = ((uint8_t)opcode & 0x08u) != 0;
    if (is_ctrl) {
        if (!fin) return BBEAST_ERR_WS_FRAGMENTED_CONTROL;
        if (payload_len > 125u) return BBEAST_ERR_WS_CONTROL_TOO_LARGE;
    }

    size_t total = bbeast_ws_encoded_size(payload_len, masked);
    if (out_len) *out_len = total;
    if (!out_buf) return BBEAST_OK;
    if (out_cap < total) return BBEAST_ERR_BUFFER_TOO_SMALL;

    size_t pos = 0;
    out_buf[pos++] = (uint8_t)((fin ? 0x80u : 0x00u) | ((uint8_t)opcode & 0x0Fu));

    uint8_t mask_bit = masked ? 0x80u : 0x00u;
    if (payload_len <= 125u) {
        out_buf[pos++] = (uint8_t)(mask_bit | (uint8_t)payload_len);
    } else if (payload_len <= 65535u) {
        out_buf[pos++] = (uint8_t)(mask_bit | 126u);
        out_buf[pos++] = (uint8_t)(payload_len >> 8u);
        out_buf[pos++] = (uint8_t)(payload_len & 0xFFu);
    } else {
        uint64_t ulen = (uint64_t)payload_len;
        out_buf[pos++] = (uint8_t)(mask_bit | 127u);
        for (int i = 7; i >= 0; --i) {
            out_buf[pos++] = (uint8_t)(ulen >> (i * 8));
        }
    }

    uint8_t mbytes[4] = {
        (uint8_t)(mask_key >> 24u),
        (uint8_t)(mask_key >> 16u),
        (uint8_t)(mask_key >> 8u),
        (uint8_t)(mask_key & 0xFFu)
    };
    if (masked) {
        memcpy(out_buf + pos, mbytes, 4u);
        pos += 4u;
    }

    const uint8_t *src = (const uint8_t *)payload;
    if (payload_len > 0) {
        if (masked) {
            for (size_t i = 0; i < payload_len; ++i) {
                out_buf[pos + i] = src[i] ^ mbytes[i & 3u];
            }
        } else {
            memcpy(out_buf + pos, src, payload_len);
        }
    }
    return BBEAST_OK;
}

BBEAST_API bbeast_err_t bbeast_ws_encode_close(
    uint16_t    close_code,
    const char *reason_utf8,
    bool        masked,
    uint32_t    mask_key,
    uint8_t    *out_buf,
    size_t      out_cap,
    size_t     *out_len)
{
    if (!bb_ws_is_valid_close_code(close_code)) return BBEAST_ERR_WS_BAD_CLOSE_CODE;
    size_t rlen = reason_utf8 ? strlen(reason_utf8) : 0;
    if (2u + rlen > 125u) return BBEAST_ERR_WS_CONTROL_TOO_LARGE;
    if (rlen > 0 && !bbeast_priv_validate_utf8((const uint8_t *)reason_utf8, rlen)) {
        return BBEAST_ERR_WS_INVALID_UTF8;
    }

    uint8_t payload[125];
    payload[0] = (uint8_t)(close_code >> 8u);
    payload[1] = (uint8_t)(close_code & 0xFFu);
    if (rlen > 0) memcpy(payload + 2u, reason_utf8, rlen);

    return bbeast_ws_encode_frame(BBEAST_WS_CLOSE, true, masked, mask_key,
                                  payload, 2u + rlen, out_buf, out_cap, out_len);
}

/* -------------------------------------------------------------------------
 * Sans-I/O Incremental RFC 6455 WebSocket Frame & Message Decoder
 * ------------------------------------------------------------------------- */
enum {
    WS_HDR_B0 = 0,
    WS_HDR_B1,
    WS_HDR_EXT_LEN,
    WS_HDR_MASK,
    WS_PAYLOAD,
    WS_ERROR
};

BBEAST_API void bbeast_ws_decoder_init(
    bbeast_ws_decoder_t *dec,
    bbeast_ws_role_t     role,
    size_t               max_message_bytes,
    bbeast_alloc_t      *alloc)
{
    if (!dec) return;
    memset(dec, 0, sizeof(*dec));
    dec->role              = role;
    dec->max_message_bytes = (max_message_bytes == 0) ? (16u * 1024u * 1024u) : max_message_bytes;
    dec->alloc             = bb_resolve_alloc(alloc);
    dec->state             = WS_HDR_B0;
}

BBEAST_API void bbeast_ws_decoder_reset(bbeast_ws_decoder_t *dec) {
    if (!dec) return;
    dec->state       = WS_HDR_B0;
    dec->ext_need    = 0;
    dec->ext_pos     = 0;
    dec->mask_pos    = 0;
    dec->cur_len     = 0;
    dec->cur_read    = 0;
    dec->msg_len     = 0;
    dec->in_fragment = false;
    dec->ctrl_len    = 0;
}

BBEAST_API void bbeast_ws_decoder_destroy(bbeast_ws_decoder_t *dec) {
    if (!dec) return;
    if (dec->msg_buf) {
        bb_free(dec->alloc, dec->msg_buf, dec->msg_cap);
    }
    memset(dec, 0, sizeof(*dec));
}

static bool bb_ws_msg_reserve(bbeast_ws_decoder_t *dec, size_t needed) {
    if (needed <= dec->msg_cap) return true;
    size_t ncap = (dec->msg_cap == 0) ? 128u : dec->msg_cap;
    while (ncap < needed) ncap *= 2u;
    uint8_t *nb = (uint8_t *)bb_alloc(dec->alloc, ncap);
    if (!nb) return false;
    if (dec->msg_len > 0 && dec->msg_buf) memcpy(nb, dec->msg_buf, dec->msg_len);
    if (dec->msg_buf) bb_free(dec->alloc, dec->msg_buf, dec->msg_cap);
    dec->msg_buf = nb;
    dec->msg_cap = ncap;
    return true;
}

static bbeast_err_t bb_ws_prepare_payload(bbeast_ws_decoder_t *dec) {
    bool is_ctrl = ((uint8_t)dec->cur_opcode & 0x08u) != 0;
    if (is_ctrl) {
        if (dec->cur_len > 125u) return BBEAST_ERR_WS_CONTROL_TOO_LARGE;
        dec->ctrl_len = 0;
        return BBEAST_OK;
    }

    if (dec->cur_len > (uint64_t)dec->max_message_bytes ||
        (uint64_t)dec->msg_len + dec->cur_len > (uint64_t)dec->max_message_bytes)
    {
        return BBEAST_ERR_WS_FRAME_LIMIT;
    }

    if (dec->cur_opcode == BBEAST_WS_CONT) {
        if (!dec->in_fragment) return BBEAST_ERR_WS_BAD_CONTINUATION;
    } else {
        if (dec->in_fragment) return BBEAST_ERR_WS_BAD_CONTINUATION;
        dec->msg_len     = 0;
        dec->frag_opcode = dec->cur_opcode;
        if (!dec->cur_fin) {
            dec->in_fragment = true;
        }
    }

    if (!bb_ws_msg_reserve(dec, dec->msg_len + (size_t)dec->cur_len + 1u)) {
        return BBEAST_ERR_OOM;
    }
    return BBEAST_OK;
}

static bbeast_err_t bb_ws_emit_completed_frame(
    bbeast_ws_decoder_t *dec,
    bool                *out_has_event,
    bbeast_ws_event_t   *out_ev)
{
    bool is_ctrl = ((uint8_t)dec->cur_opcode & 0x08u) != 0;
    dec->state = WS_HDR_B0;

    if (is_ctrl) {
        dec->ctrl_buf[dec->ctrl_len] = '\0';
        uint16_t close_code = 0;
        if (dec->cur_opcode == BBEAST_WS_CLOSE) {
            if (dec->ctrl_len == 1u) {
                /* RFC 6455 Section 5.5.1: close body cannot be 1 byte */
                return BBEAST_ERR_WS_PROTOCOL;
            }
            if (dec->ctrl_len >= 2u) {
                close_code = (uint16_t)(((uint16_t)dec->ctrl_buf[0] << 8u) | dec->ctrl_buf[1]);
                if (!bb_ws_is_valid_close_code(close_code)) {
                    return BBEAST_ERR_WS_BAD_CLOSE_CODE;
                }
                if (dec->ctrl_len > 2u && !bbeast_priv_validate_utf8(dec->ctrl_buf + 2u, dec->ctrl_len - 2u)) {
                    return BBEAST_ERR_WS_INVALID_UTF8;
                }
            }
        }
        *out_has_event      = true;
        out_ev->opcode      = dec->cur_opcode;
        out_ev->is_control  = true;
        out_ev->close_code  = close_code;
        out_ev->payload     = dec->ctrl_buf;
        out_ev->payload_len = dec->ctrl_len;
        return BBEAST_OK;
    }

    /* Data frame: only emit when `FIN == 1` (final or single frame) */
    if (!dec->cur_fin) {
        return BBEAST_OK;
    }

    bbeast_ws_opcode_t final_op = dec->in_fragment ? dec->frag_opcode : dec->cur_opcode;
    dec->in_fragment = false;
    if (dec->msg_buf) dec->msg_buf[dec->msg_len] = '\0';

    if (final_op == BBEAST_WS_TEXT && dec->msg_len > 0) {
        if (!bbeast_priv_validate_utf8(dec->msg_buf, dec->msg_len)) {
            return BBEAST_ERR_WS_INVALID_UTF8;
        }
    }

    *out_has_event      = true;
    out_ev->opcode      = final_op;
    out_ev->is_control  = false;
    out_ev->close_code  = 0;
    out_ev->payload     = dec->msg_buf ? dec->msg_buf : (const uint8_t *)"";
    out_ev->payload_len = dec->msg_len;
    return BBEAST_OK;
}

BBEAST_API size_t bbeast_ws_decode(
    bbeast_ws_decoder_t *dec,
    const void          *data,
    size_t               len,
    bool                *out_has_event,
    bbeast_ws_event_t   *out_ev,
    bbeast_err_t        *out_err)
{
    if (out_has_event) *out_has_event = false;
    if (!dec || !out_has_event || !out_ev || (len > 0 && !data)) {
        if (out_err) *out_err = BBEAST_ERR_INVALID_ARG;
        return 0;
    }
    if (dec->state == WS_ERROR) {
        if (out_err) *out_err = BBEAST_ERR_WS_PROTOCOL;
        return 0;
    }

    const uint8_t *in = (const uint8_t *)data;
    size_t pos = 0;

    while (pos < len) {
        if (dec->state == WS_HDR_B0) {
            uint8_t b0 = in[pos++];
            /* RSV1, RSV2, RSV3 must be 0 when no extension negotiated */
            if ((b0 & 0x70u) != 0) {
                dec->state = WS_ERROR;
                if (out_err) *out_err = BBEAST_ERR_WS_PROTOCOL;
                return pos;
            }
            uint8_t op = b0 & 0x0Fu;
            if (op != BBEAST_WS_CONT && op != BBEAST_WS_TEXT && op != BBEAST_WS_BINARY &&
                op != BBEAST_WS_CLOSE && op != BBEAST_WS_PING && op != BBEAST_WS_PONG)
            {
                dec->state = WS_ERROR;
                if (out_err) *out_err = BBEAST_ERR_WS_PROTOCOL;
                return pos;
            }
            bool fin = (b0 & 0x80u) != 0;
            if ((op & 0x08u) != 0 && !fin) {
                dec->state = WS_ERROR;
                if (out_err) *out_err = BBEAST_ERR_WS_FRAGMENTED_CONTROL;
                return pos;
            }
            dec->hdr_b0     = b0;
            dec->cur_fin    = fin;
            dec->cur_opcode = (bbeast_ws_opcode_t)op;
            dec->state      = WS_HDR_B1;
            continue;
        }

        if (dec->state == WS_HDR_B1) {
            uint8_t b1 = in[pos++];
            bool masked = (b1 & 0x80u) != 0;
            if (dec->role == BBEAST_WS_ROLE_SERVER && !masked) {
                dec->state = WS_ERROR;
                if (out_err) *out_err = BBEAST_ERR_WS_MASK_REQUIRED;
                return pos;
            }
            if (dec->role == BBEAST_WS_ROLE_CLIENT && masked) {
                dec->state = WS_ERROR;
                if (out_err) *out_err = BBEAST_ERR_WS_MASK_FORBIDDEN;
                return pos;
            }

            uint8_t len7 = b1 & 0x7Fu;
            if (((uint8_t)dec->cur_opcode & 0x08u) != 0 && len7 > 125u) {
                dec->state = WS_ERROR;
                if (out_err) *out_err = BBEAST_ERR_WS_CONTROL_TOO_LARGE;
                return pos;
            }

            dec->hdr_b1     = b1;
            dec->cur_masked = masked;
            dec->cur_read   = 0;
            dec->mask_pos   = 0;
            dec->ext_pos    = 0;

            if (len7 == 126u) {
                dec->ext_need = 2u;
                dec->state    = WS_HDR_EXT_LEN;
            } else if (len7 == 127u) {
                dec->ext_need = 8u;
                dec->state    = WS_HDR_EXT_LEN;
            } else {
                dec->cur_len = len7;
                if (masked) {
                    dec->state = WS_HDR_MASK;
                } else {
                    bbeast_err_t pe = bb_ws_prepare_payload(dec);
                    if (pe != BBEAST_OK) {
                        dec->state = WS_ERROR;
                        if (out_err) *out_err = pe;
                        return pos;
                    }
                    if (dec->cur_len == 0) {
                        bbeast_err_t fe = bb_ws_emit_completed_frame(dec, out_has_event, out_ev);
                        if (fe != BBEAST_OK) {
                            dec->state = WS_ERROR;
                            if (out_err) *out_err = fe;
                            return pos;
                        }
                        if (*out_has_event) {
                            if (out_err) *out_err = BBEAST_OK;
                            return pos;
                        }
                    } else {
                        dec->state = WS_PAYLOAD;
                    }
                }
            }
            continue;
        }

        if (dec->state == WS_HDR_EXT_LEN) {
            dec->ext_buf[dec->ext_pos++] = in[pos++];
            if (dec->ext_pos < dec->ext_need) continue;

            if (dec->ext_need == 2u) {
                uint64_t l16 = ((uint64_t)dec->ext_buf[0] << 8u) | dec->ext_buf[1];
                if (l16 < 126u) {
                    /* RFC 6455: non-minimal length encoding is illegal */
                    dec->state = WS_ERROR;
                    if (out_err) *out_err = BBEAST_ERR_WS_PROTOCOL;
                    return pos;
                }
                dec->cur_len = l16;
            } else {
                /* RFC 6455: MSB of 64-bit length must be 0, and >= 65536 */
                if ((dec->ext_buf[0] & 0x80u) != 0) {
                    dec->state = WS_ERROR;
                    if (out_err) *out_err = BBEAST_ERR_WS_PROTOCOL;
                    return pos;
                }
                uint64_t l64 = 0;
                for (int i = 0; i < 8; ++i) {
                    l64 = (l64 << 8u) | dec->ext_buf[i];
                }
                if (l64 < 65536ULL) {
                    dec->state = WS_ERROR;
                    if (out_err) *out_err = BBEAST_ERR_WS_PROTOCOL;
                    return pos;
                }
                dec->cur_len = l64;
            }

            if (dec->cur_masked) {
                dec->state = WS_HDR_MASK;
            } else {
                bbeast_err_t pe = bb_ws_prepare_payload(dec);
                if (pe != BBEAST_OK) {
                    dec->state = WS_ERROR;
                    if (out_err) *out_err = pe;
                    return pos;
                }
                dec->state = WS_PAYLOAD;
            }
            continue;
        }

        if (dec->state == WS_HDR_MASK) {
            dec->mask_bytes[dec->mask_pos++] = in[pos++];
            if (dec->mask_pos < 4u) continue;

            bbeast_err_t pe = bb_ws_prepare_payload(dec);
            if (pe != BBEAST_OK) {
                dec->state = WS_ERROR;
                if (out_err) *out_err = pe;
                return pos;
            }
            if (dec->cur_len == 0) {
                bbeast_err_t fe = bb_ws_emit_completed_frame(dec, out_has_event, out_ev);
                if (fe != BBEAST_OK) {
                    dec->state = WS_ERROR;
                    if (out_err) *out_err = fe;
                    return pos;
                }
                if (*out_has_event) {
                    if (out_err) *out_err = BBEAST_OK;
                    return pos;
                }
            } else {
                dec->state = WS_PAYLOAD;
            }
            continue;
        }

        /* WS_PAYLOAD */
        size_t avail = len - pos;
        uint64_t rem = dec->cur_len - dec->cur_read;
        size_t take  = ((uint64_t)avail < rem) ? avail : (size_t)rem;

        bool is_ctrl = ((uint8_t)dec->cur_opcode & 0x08u) != 0;
        uint8_t *dst = is_ctrl ? (dec->ctrl_buf + dec->ctrl_len) : (dec->msg_buf + dec->msg_len);

        if (dec->cur_masked) {
            for (size_t i = 0; i < take; ++i) {
                size_t m_idx = (size_t)((dec->cur_read + i) & 3ULL);
                dst[i] = in[pos + i] ^ dec->mask_bytes[m_idx];
            }
        } else {
            memcpy(dst, in + pos, take);
        }

        pos           += take;
        dec->cur_read += take;
        if (is_ctrl) dec->ctrl_len += take;
        else         dec->msg_len  += take;

        if (dec->cur_read == dec->cur_len) {
            bbeast_err_t fe = bb_ws_emit_completed_frame(dec, out_has_event, out_ev);
            if (fe != BBEAST_OK) {
                dec->state = WS_ERROR;
                if (out_err) *out_err = fe;
                return pos;
            }
            if (*out_has_event) {
                if (out_err) *out_err = BBEAST_OK;
                return pos;
            }
        }
    }

    if (out_err) *out_err = BBEAST_ERR_NEED_MORE;
    return pos;
}
