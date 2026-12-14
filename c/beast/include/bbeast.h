/*
 * bbeast.h - Pure C Port of Boost.Beast (Sans-I/O HTTP/1.1 & WebSocket)
 *
 * Zero-dependency ISO C11 implementation (sharing only the common
 * `booster_alloc_t` callback struct signature so `c/container` PMR arenas
 * plug directly into `c/beast` without cross-header dependencies, and
 * operating strictly on byte buffers so it works standalone or plugged
 * directly into `c/asio`):
 *   1. Sans-I/O HTTP/1.1 Request & Response State-Machine Parser:
 *      Handles arbitrary 1-byte / packet splits, `Content-Length`,
 *      `Transfer-Encoding: chunked` (chunk extensions + trailers), `HEAD` /
 *      `204` / `304` bodyless responses, HTTP/1.1 pipelined buffers, and
 *      request-smuggling protection.
 *   2. HTTP/1.1 Message Model, Serializer, & Streaming Chunked Encoder:
 *      Case-insensitive header map, RFC 7230 keep-alive semantics, full
 *      request/response serialization, and incremental chunk encoders.
 *   3. Sans-I/O RFC 6455 WebSocket Handshake + Frame Encoder/Decoder:
 *      Built-in SHA-1 + Base64 `Sec-WebSocket-Accept` handshake helpers,
 *      7/16/64-bit length & 32-bit XOR mask frame encoder, and incremental
 *      frame/message decoder supporting fragmented messages with interleaved
 *      control frames (`PING` / `PONG` / `CLOSE`) and UTF-8 text validation.
 */

#ifndef BBEAST_H_INCLUDED
#define BBEAST_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BBEAST_API
#  if defined(BBEAST_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BBEAST_API static __attribute__((unused))
#    else
#      define BBEAST_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BBEAST_SHARED_BUILD)
#      define BBEAST_API __declspec(dllexport)
#    elif defined(BBEAST_SHARED)
#      define BBEAST_API __declspec(dllimport)
#    else
#      define BBEAST_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BBEAST_API __attribute__((visibility("default")))
#  else
#    define BBEAST_API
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

typedef booster_alloc_t bbeast_alloc_t;

BBEAST_API bbeast_alloc_t *bbeast_default_alloc(void);

/* -------------------------------------------------------------------------
 * Error Codes
 * ------------------------------------------------------------------------- */
typedef enum bbeast_err {
    BBEAST_OK = 0,
    BBEAST_ERR_NEED_MORE,
    BBEAST_ERR_INVALID_ARG,
    BBEAST_ERR_OOM,
    BBEAST_ERR_BUFFER_TOO_SMALL,
    BBEAST_ERR_BAD_LINE,
    BBEAST_ERR_BAD_METHOD,
    BBEAST_ERR_BAD_TARGET,
    BBEAST_ERR_BAD_VERSION,
    BBEAST_ERR_BAD_STATUS,
    BBEAST_ERR_BAD_HEADER,
    BBEAST_ERR_BAD_CONTENT_LENGTH,
    BBEAST_ERR_BAD_CHUNK,
    BBEAST_ERR_HEADER_LIMIT,
    BBEAST_ERR_BODY_LIMIT,
    BBEAST_ERR_UNEXPECTED_EOF,
    BBEAST_ERR_WS_HANDSHAKE,
    BBEAST_ERR_WS_PROTOCOL,
    BBEAST_ERR_WS_MASK_REQUIRED,
    BBEAST_ERR_WS_MASK_FORBIDDEN,
    BBEAST_ERR_WS_CONTROL_TOO_LARGE,
    BBEAST_ERR_WS_FRAGMENTED_CONTROL,
    BBEAST_ERR_WS_BAD_CONTINUATION,
    BBEAST_ERR_WS_FRAME_LIMIT,
    BBEAST_ERR_WS_INVALID_UTF8,
    BBEAST_ERR_WS_BAD_CLOSE_CODE
} bbeast_err_t;

BBEAST_API const char *bbeast_err_str(bbeast_err_t err);

/* =========================================================================
 * 1. HTTP/1.1 Message Model, Serializer, & Chunked Transfer Encoder
 * ========================================================================= */
typedef struct bbeast_header {
    char  *name;
    size_t name_len;
    char  *value;
    size_t value_len;
} bbeast_header_t;

typedef struct bbeast_http_msg {
    bool             is_request;
    int              version_major; /* Default 1 */
    int              version_minor; /* Default 1 (HTTP/1.1) */

    /* Request start-line fields */
    char            *method;
    size_t           method_len;
    char            *target;
    size_t           target_len;

    /* Response status-line fields */
    int              status;        /* e.g. 200, 404, 101 */
    char            *reason;
    size_t           reason_len;

    /* Header fields & optional chunked trailer fields */
    bbeast_header_t *headers;
    size_t           header_count;
    size_t           header_cap;

    bbeast_header_t *trailers;
    size_t           trailer_count;
    size_t           trailer_cap;

    /* Reassembled payload body */
    char            *body;
    size_t           body_len;
    size_t           body_cap;

    bool             chunked;
    bbeast_alloc_t  *alloc;
} bbeast_http_msg_t;

BBEAST_API void        bbeast_http_msg_init(bbeast_http_msg_t *msg, bool is_request, bbeast_alloc_t *alloc);
BBEAST_API void        bbeast_http_msg_clear(bbeast_http_msg_t *msg);
BBEAST_API void        bbeast_http_msg_destroy(bbeast_http_msg_t *msg);

BBEAST_API bool        bbeast_http_set_request(bbeast_http_msg_t *msg, const char *method, const char *target, int minor_ver);
BBEAST_API bool        bbeast_http_set_response(bbeast_http_msg_t *msg, int status, const char *reason_or_null, int minor_ver);
BBEAST_API const char *bbeast_http_default_reason(int status);

/* Case-insensitive header lookup, overwrite (`set`), append (`add`), & keep-alive check */
BBEAST_API const char *bbeast_http_get_header(const bbeast_http_msg_t *msg, const char *name, size_t *out_len);
BBEAST_API const char *bbeast_http_get_trailer(const bbeast_http_msg_t *msg, const char *name, size_t *out_len);
BBEAST_API bool        bbeast_http_set_header(bbeast_http_msg_t *msg, const char *name, const char *value);
BBEAST_API bool        bbeast_http_add_header_n(
    bbeast_http_msg_t *msg,
    const char        *name,
    size_t             name_len,
    const char        *value,
    size_t             value_len);
BBEAST_API bool        bbeast_http_add_header(bbeast_http_msg_t *msg, const char *name, const char *value);
BBEAST_API bool        bbeast_http_set_body(bbeast_http_msg_t *msg, const void *data, size_t len);
BBEAST_API bool        bbeast_http_append_body(bbeast_http_msg_t *msg, const void *data, size_t len);
BBEAST_API bool        bbeast_http_keep_alive(const bbeast_http_msg_t *msg);

/* Serialize complete HTTP/1.x request or response (`out_buf == NULL` queries required byte length) */
BBEAST_API bbeast_err_t bbeast_http_serialize(
    const bbeast_http_msg_t *msg,
    char                    *out_buf,
    size_t                   out_cap,
    size_t                  *out_len);

BBEAST_API char *bbeast_http_serialize_alloc(
    const bbeast_http_msg_t *msg,
    bbeast_alloc_t          *alloc,
    size_t                  *out_len);

/* Sans-I/O Incremental Chunked Transfer-Encoding Formatters (`<HEX>\r\n<data>\r\n` & `0\r\n...\r\n`) */
BBEAST_API bbeast_err_t bbeast_http_encode_chunk(
    const void *data,
    size_t      len,
    char       *out_buf,
    size_t      out_cap,
    size_t     *out_len);

BBEAST_API bbeast_err_t bbeast_http_encode_final_chunk(
    const bbeast_header_t *trailers,
    size_t                 trailer_count,
    char                  *out_buf,
    size_t                 out_cap,
    size_t                *out_len);

/* =========================================================================
 * 2. Sans-I/O Incremental HTTP/1.1 Parser (`bbeast_http_parser_t`)
 * ========================================================================= */
typedef struct bbeast_http_parser_opts {
    size_t max_header_bytes; /* Default 16384 when 0         */
    size_t max_body_bytes;   /* Default 16 * 1024 * 1024     */
    bool   skip_body;        /* Set true for `HEAD` response */
} bbeast_http_parser_opts_t;

typedef struct bbeast_http_parser {
    bool                      is_request;
    bbeast_http_parser_opts_t opts;
    bbeast_http_msg_t         msg;

    uint8_t                   state;
    uint8_t                   body_mode;
    bool                      headers_done;
    bool                      complete;

    char                     *line_buf;
    size_t                    line_len;
    size_t                    line_cap;
    size_t                    header_bytes_seen;

    uint64_t                  content_length;
    uint64_t                  body_remaining;
    bool                      has_content_length;
    bool                      in_chunk_ext;
} bbeast_http_parser_t;

BBEAST_API void   bbeast_http_parser_init(
    bbeast_http_parser_t            *p,
    bool                             is_request,
    const bbeast_http_parser_opts_t *opts,
    bbeast_alloc_t                  *alloc);
BBEAST_API void   bbeast_http_parser_reset(bbeast_http_parser_t *p, bool is_request);
BBEAST_API void   bbeast_http_parser_destroy(bbeast_http_parser_t *p);

/*
 * Feed up to `len` bytes from `data` into the Sans-I/O HTTP/1.1 parser.
 *   - Returns exact number of bytes consumed for the current message
 *     (stops right at end of message so pipelined next messages remain unconsumed!).
 *   - `*out_err` is `BBEAST_OK` when `bbeast_http_parser_done(p)` becomes true,
 *     `BBEAST_ERR_NEED_MORE` when more bytes are required, or a syntax/limit error.
 */
BBEAST_API size_t bbeast_http_parser_consume(
    bbeast_http_parser_t *p,
    const void           *data,
    size_t                len,
    bbeast_err_t         *out_err);

/* Signal stream EOF (completes close-delimited HTTP responses or errors if mid-message) */
BBEAST_API bbeast_err_t             bbeast_http_parser_put_eof(bbeast_http_parser_t *p);
BBEAST_API bool                     bbeast_http_parser_headers_done(const bbeast_http_parser_t *p);
BBEAST_API bool                     bbeast_http_parser_done(const bbeast_http_parser_t *p);
BBEAST_API const bbeast_http_msg_t *bbeast_http_parser_message(const bbeast_http_parser_t *p);
/* Transfers ownership of completed `bbeast_http_msg_t` to `out_msg` and resets parser */
BBEAST_API bool                     bbeast_http_parser_release(bbeast_http_parser_t *p, bbeast_http_msg_t *out_msg);

/* =========================================================================
 * 3. Sans-I/O RFC 6455 WebSocket Handshake & Frame Encoder / Decoder
 * ========================================================================= */
typedef enum bbeast_ws_opcode {
    BBEAST_WS_CONT   = 0x0,
    BBEAST_WS_TEXT   = 0x1,
    BBEAST_WS_BINARY = 0x2,
    BBEAST_WS_CLOSE  = 0x8,
    BBEAST_WS_PING   = 0x9,
    BBEAST_WS_PONG   = 0xA
} bbeast_ws_opcode_t;

/* RFC 6455 Opening Handshake (`Sec-WebSocket-Accept` SHA-1 + Base64) */
BBEAST_API bool bbeast_ws_accept_key(const char *sec_websocket_key, char out_accept_b64[29]);

BBEAST_API bool bbeast_ws_build_upgrade_request(
    const char        *host,
    const char        *target,
    const char        *sec_websocket_key,
    bbeast_http_msg_t *out_req,
    bbeast_alloc_t    *alloc);

BBEAST_API bbeast_err_t bbeast_ws_validate_upgrade_request(
    const bbeast_http_msg_t *req,
    char                     out_accept_b64[29]);

BBEAST_API bbeast_err_t bbeast_ws_build_upgrade_response(
    const bbeast_http_msg_t *req,
    bbeast_http_msg_t       *out_resp,
    bbeast_alloc_t          *alloc);

BBEAST_API bbeast_err_t bbeast_ws_validate_upgrade_response(
    const bbeast_http_msg_t *resp,
    const char              *expected_client_key);

/* Sans-I/O RFC 6455 Frame Encoder (`out_buf == NULL` queries required byte length) */
BBEAST_API size_t       bbeast_ws_encoded_size(size_t payload_len, bool masked);

BBEAST_API bbeast_err_t bbeast_ws_encode_frame(
    bbeast_ws_opcode_t opcode,
    bool               fin,
    bool               masked,
    uint32_t           mask_key,
    const void        *payload,
    size_t             payload_len,
    uint8_t           *out_buf,
    size_t             out_cap,
    size_t            *out_len);

BBEAST_API bbeast_err_t bbeast_ws_encode_close(
    uint16_t    close_code,
    const char *reason_utf8,
    bool        masked,
    uint32_t    mask_key,
    uint8_t    *out_buf,
    size_t      out_cap,
    size_t     *out_len);

/* Sans-I/O Incremental WebSocket Frame & Message Decoder (`bbeast_ws_decoder_t`) */
typedef enum bbeast_ws_role {
    BBEAST_WS_ROLE_ANY = 0,    /* Accept both masked and unmasked frames             */
    BBEAST_WS_ROLE_SERVER,     /* RFC 6455 server: require client frames be masked   */
    BBEAST_WS_ROLE_CLIENT      /* RFC 6455 client: forbid server frames being masked */
} bbeast_ws_role_t;

typedef struct bbeast_ws_event {
    bbeast_ws_opcode_t opcode;     /* `TEXT`, `BINARY`, `PING`, `PONG`, or `CLOSE` */
    bool               is_control;
    uint16_t           close_code; /* Populated when `opcode == BBEAST_WS_CLOSE` (0 if empty) */
    const uint8_t     *payload;    /* Reassembled message payload (or control payload) */
    size_t             payload_len;/* Valid until next `bbeast_ws_decode` or `destroy` */
} bbeast_ws_event_t;

typedef struct bbeast_ws_decoder {
    bbeast_ws_role_t   role;
    size_t             max_message_bytes; /* Default 16 * 1024 * 1024 */
    bbeast_alloc_t    *alloc;

    /* Current frame header FSM */
    uint8_t            state;
    uint8_t            hdr_b0;
    uint8_t            hdr_b1;
    uint8_t            ext_buf[8];
    uint8_t            ext_need;
    uint8_t            ext_pos;
    uint8_t            mask_bytes[4];
    uint8_t            mask_pos;

    bool               cur_fin;
    bool               cur_masked;
    bbeast_ws_opcode_t cur_opcode;
    uint64_t           cur_len;
    uint64_t           cur_read;

    /* Separate buffers so control frames interleaved mid-fragment never clobber data! */
    uint8_t           *msg_buf;
    size_t             msg_len;
    size_t             msg_cap;
    bool               in_fragment;
    bbeast_ws_opcode_t frag_opcode;

    uint8_t            ctrl_buf[128];
    size_t             ctrl_len;
} bbeast_ws_decoder_t;

BBEAST_API void bbeast_ws_decoder_init(
    bbeast_ws_decoder_t *dec,
    bbeast_ws_role_t     role,
    size_t               max_message_bytes,
    bbeast_alloc_t      *alloc);
BBEAST_API void bbeast_ws_decoder_reset(bbeast_ws_decoder_t *dec);
BBEAST_API void bbeast_ws_decoder_destroy(bbeast_ws_decoder_t *dec);

/*
 * Feed up to `len` bytes from `data` into the WebSocket decoder.
 *   - Returns number of bytes consumed.
 *   - When a complete message (single-frame or reassembled multi-frame `FIN=1`)
 *     OR an interleaved control frame (`PING`, `PONG`, `CLOSE`) finishes:
 *     sets `*out_has_event = true`, populates `*out_ev`, and stops immediately
 *     so remaining frames in `data` can be decoded on the next call!
 */
BBEAST_API size_t bbeast_ws_decode(
    bbeast_ws_decoder_t *dec,
    const void          *data,
    size_t               len,
    bool                *out_has_event,
    bbeast_ws_event_t   *out_ev,
    bbeast_err_t        *out_err);

#ifdef __cplusplus
}
#endif

#endif /* BBEAST_H_INCLUDED */
