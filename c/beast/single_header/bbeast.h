/*
 * single_header/bbeast.h - Single-Header Pure C Boost.Beast Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BBEAST_IMPLEMENTATION
 *       #include "bbeast.h"
 *     In all other files:
 *       #include "bbeast.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BBEAST_HEADER_ONLY
 *       #include "bbeast.h"
 */
#ifdef BBEAST_HEADER_ONLY
#  ifndef BBEAST_STATIC
#    define BBEAST_STATIC
#  endif
#  ifndef BBEAST_IMPLEMENTATION
#    define BBEAST_IMPLEMENTATION
#  endif
#endif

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

#ifdef BBEAST_IMPLEMENTATION
#ifndef BBEAST_IMPLEMENTATION_INCLUDED
#define BBEAST_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BBEAST_AMALGAMATED 1

/* --- Begin bbeast_internal.h --- */
/*
 * bbeast_internal.h - Internal helpers for pure C11 Boost.Beast port
 */

#ifndef BBEAST_INTERNAL_H_INCLUDED
#define BBEAST_INTERNAL_H_INCLUDED

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef BBEAST_INTERNAL
#  if defined(BBEAST_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BBEAST_INTERNAL static __attribute__((unused))
#    else
#      define BBEAST_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BBEAST_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BBEAST_INTERNAL
#  endif
#endif

#define BBEAST_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

static inline bbeast_alloc_t *bb_resolve_alloc(bbeast_alloc_t *a) {
    return a ? a : bbeast_default_alloc();
}

static inline void *bb_alloc(bbeast_alloc_t *a, size_t bytes) {
    if (bytes == 0) bytes = 1u;
    return a->alloc_fn(bytes, BBEAST_DEFAULT_ALIGN, a->ctx);
}

static inline void bb_free(bbeast_alloc_t *a, void *ptr, size_t bytes) {
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    a->free_fn(ptr, bytes, BBEAST_DEFAULT_ALIGN, a->ctx);
}

static inline bool bb_ieq_n(const char *a, size_t alen, const char *b, size_t blen) {
    if (alen != blen) return false;
    for (size_t i = 0; i < alen; ++i) {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return false;
    }
    return true;
}

/* Check if comma-separated HTTP token header (e.g. `Upgrade, keep-alive`) contains `token` case-insensitively */
static inline bool bb_header_has_token(const char *val, size_t val_len, const char *token) {
    if (!val || !token) return false;
    size_t tlen = strlen(token);
    size_t i = 0;
    while (i < val_len) {
        while (i < val_len && (val[i] == ' ' || val[i] == '\t' || val[i] == ',')) i++;
        size_t start = i;
        while (i < val_len && val[i] != ',' && val[i] != ';') i++;
        size_t end = i;
        while (end > start && (val[end - 1u] == ' ' || val[end - 1u] == '\t')) end--;
        if (bb_ieq_n(val + start, end - start, token, tlen)) return true;
        while (i < val_len && val[i] != ',') i++;
    }
    return false;
}

BBEAST_INTERNAL bool bbeast_priv_push_header_list(
    bbeast_alloc_t   *a,
    bbeast_header_t **list,
    size_t           *cnt,
    size_t           *cap,
    const char       *name,
    size_t            name_len,
    const char       *val,
    size_t            val_len);

BBEAST_INTERNAL bool bbeast_priv_validate_utf8(const uint8_t *data, size_t len);

#endif /* BBEAST_INTERNAL_H_INCLUDED */
/* --- End bbeast_internal.h --- */

/* --- Begin bbeast_http.c --- */
/*
 * bbeast_http.c - Sans-I/O HTTP/1.1 message model, serializer, chunked encoder,
 *                 and incremental state-machine request/response parser
 */


/* -------------------------------------------------------------------------
 * Default Allocator & Error Strings
 * ------------------------------------------------------------------------- */
static void *bb_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0) bytes = 1u;
    if (align <= 16u) return malloc(bytes);
    if ((align & (align - 1u)) != 0) {
        size_t p = 16u;
        while (p < align) p <<= 1u;
        align = p;
    }
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) return NULL;
    uintptr_t start = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    return (void *)aligned;
}

static void bb_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) return;
    if (align <= 16u) free(ptr);
    else              free(((void **)ptr)[-1]);
}

static bbeast_alloc_t g_bbeast_default_alloc = { bb_default_alloc_fn, bb_default_free_fn, NULL };

BBEAST_API bbeast_alloc_t *bbeast_default_alloc(void) {
    return &g_bbeast_default_alloc;
}

BBEAST_API const char *bbeast_err_str(bbeast_err_t err) {
    switch (err) {
        case BBEAST_OK:                      return "ok";
        case BBEAST_ERR_NEED_MORE:           return "need more input bytes";
        case BBEAST_ERR_INVALID_ARG:         return "invalid argument";
        case BBEAST_ERR_OOM:                 return "out of memory";
        case BBEAST_ERR_BUFFER_TOO_SMALL:    return "output buffer too small";
        case BBEAST_ERR_BAD_LINE:            return "malformed HTTP line / CRLF";
        case BBEAST_ERR_BAD_METHOD:          return "invalid HTTP method";
        case BBEAST_ERR_BAD_TARGET:          return "invalid HTTP request-target";
        case BBEAST_ERR_BAD_VERSION:         return "unsupported or invalid HTTP version";
        case BBEAST_ERR_BAD_STATUS:          return "invalid HTTP status code";
        case BBEAST_ERR_BAD_HEADER:          return "malformed HTTP header field";
        case BBEAST_ERR_BAD_CONTENT_LENGTH:  return "invalid or conflicting Content-Length";
        case BBEAST_ERR_BAD_CHUNK:           return "malformed HTTP chunked encoding";
        case BBEAST_ERR_HEADER_LIMIT:        return "HTTP header size limit exceeded";
        case BBEAST_ERR_BODY_LIMIT:          return "HTTP body size limit exceeded";
        case BBEAST_ERR_UNEXPECTED_EOF:      return "unexpected EOF inside HTTP message";
        case BBEAST_ERR_WS_HANDSHAKE:        return "WebSocket upgrade handshake failed";
        case BBEAST_ERR_WS_PROTOCOL:         return "WebSocket protocol violation";
        case BBEAST_ERR_WS_MASK_REQUIRED:    return "client WebSocket frame must be masked";
        case BBEAST_ERR_WS_MASK_FORBIDDEN:   return "server WebSocket frame must not be masked";
        case BBEAST_ERR_WS_CONTROL_TOO_LARGE:return "WebSocket control frame exceeds 125 bytes";
        case BBEAST_ERR_WS_FRAGMENTED_CONTROL:return "WebSocket control frame cannot be fragmented";
        case BBEAST_ERR_WS_BAD_CONTINUATION: return "unexpected WebSocket continuation frame";
        case BBEAST_ERR_WS_FRAME_LIMIT:      return "WebSocket message size limit exceeded";
        case BBEAST_ERR_WS_INVALID_UTF8:     return "invalid UTF-8 in WebSocket text/close payload";
        case BBEAST_ERR_WS_BAD_CLOSE_CODE:   return "invalid RFC 6455 WebSocket close code";
        default:                             return "error";
    }
}

/* -------------------------------------------------------------------------
 * 1. HTTP/1.1 Message Model (`bbeast_http_msg_t`)
 * ------------------------------------------------------------------------- */
static char *bb_strndup(bbeast_alloc_t *a, const char *s, size_t n) {
    char *p = (char *)bb_alloc(a, n + 1u);
    if (!p) return NULL;
    if (n > 0 && s) memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static void bb_free_str(bbeast_alloc_t *a, char **p, size_t *len) {
    if (*p) {
        bb_free(a, *p, (*len) + 1u);
        *p = NULL;
    }
    *len = 0;
}

static void bb_free_headers(bbeast_alloc_t *a, bbeast_header_t **list, size_t *cnt, size_t *cap) {
    for (size_t i = 0; i < *cnt; ++i) {
        bb_free_str(a, &(*list)[i].name, &(*list)[i].name_len);
        bb_free_str(a, &(*list)[i].value, &(*list)[i].value_len);
    }
    if (*list) {
        bb_free(a, *list, (*cap) * sizeof(bbeast_header_t));
        *list = NULL;
    }
    *cnt = 0;
    *cap = 0;
}

BBEAST_INTERNAL bool bbeast_priv_push_header_list(
    bbeast_alloc_t   *a,
    bbeast_header_t **list,
    size_t           *cnt,
    size_t           *cap,
    const char       *name,
    size_t            name_len,
    const char       *val,
    size_t            val_len)
{
    if (*cnt == *cap) {
        size_t ncap = (*cap == 0) ? 8u : ((*cap) * 2u);
        bbeast_header_t *nl = (bbeast_header_t *)bb_alloc(a, ncap * sizeof(bbeast_header_t));
        if (!nl) return false;
        if (*cnt > 0) memcpy(nl, *list, (*cnt) * sizeof(bbeast_header_t));
        if (*list) bb_free(a, *list, (*cap) * sizeof(bbeast_header_t));
        *list = nl;
        *cap  = ncap;
    }
    char *nd = bb_strndup(a, name, name_len);
    if (!nd) return false;
    char *vd = bb_strndup(a, val, val_len);
    if (!vd) {
        bb_free(a, nd, name_len + 1u);
        return false;
    }
    bbeast_header_t *dst = &(*list)[(*cnt)++];
    dst->name      = nd;
    dst->name_len  = name_len;
    dst->value     = vd;
    dst->value_len = val_len;
    return true;
}

BBEAST_API void bbeast_http_msg_init(bbeast_http_msg_t *msg, bool is_request, bbeast_alloc_t *alloc) {
    if (!msg) return;
    memset(msg, 0, sizeof(*msg));
    msg->is_request    = is_request;
    msg->version_major = 1;
    msg->version_minor = 1;
    msg->status        = is_request ? 0 : 200;
    msg->alloc         = bb_resolve_alloc(alloc);
}

BBEAST_API void bbeast_http_msg_clear(bbeast_http_msg_t *msg) {
    if (!msg) return;
    bbeast_alloc_t *a = bb_resolve_alloc(msg->alloc);
    bb_free_str(a, &msg->method, &msg->method_len);
    bb_free_str(a, &msg->target, &msg->target_len);
    bb_free_str(a, &msg->reason, &msg->reason_len);
    for (size_t i = 0; i < msg->header_count; ++i) {
        bb_free_str(a, &msg->headers[i].name, &msg->headers[i].name_len);
        bb_free_str(a, &msg->headers[i].value, &msg->headers[i].value_len);
    }
    msg->header_count = 0;
    for (size_t i = 0; i < msg->trailer_count; ++i) {
        bb_free_str(a, &msg->trailers[i].name, &msg->trailers[i].name_len);
        bb_free_str(a, &msg->trailers[i].value, &msg->trailers[i].value_len);
    }
    msg->trailer_count = 0;
    msg->body_len      = 0;
    if (msg->body) msg->body[0] = '\0';
    msg->status        = msg->is_request ? 0 : 200;
    msg->version_major = 1;
    msg->version_minor = 1;
    msg->chunked       = false;
}

BBEAST_API void bbeast_http_msg_destroy(bbeast_http_msg_t *msg) {
    if (!msg) return;
    bbeast_alloc_t *a = bb_resolve_alloc(msg->alloc);
    bb_free_str(a, &msg->method, &msg->method_len);
    bb_free_str(a, &msg->target, &msg->target_len);
    bb_free_str(a, &msg->reason, &msg->reason_len);
    bb_free_headers(a, &msg->headers, &msg->header_count, &msg->header_cap);
    bb_free_headers(a, &msg->trailers, &msg->trailer_count, &msg->trailer_cap);
    if (msg->body) {
        bb_free(a, msg->body, msg->body_cap);
    }
    memset(msg, 0, sizeof(*msg));
}

BBEAST_API const char *bbeast_http_default_reason(int status) {
    switch (status) {
        case 100: return "Continue";
        case 101: return "Switching Protocols";
        case 200: return "OK";
        case 201: return "Created";
        case 202: return "Accepted";
        case 204: return "No Content";
        case 301: return "Moved Permanently";
        case 302: return "Found";
        case 304: return "Not Modified";
        case 400: return "Bad Request";
        case 401: return "Unauthorized";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 413: return "Payload Too Large";
        case 500: return "Internal Server Error";
        case 502: return "Bad Gateway";
        case 503: return "Service Unavailable";
        default:  return "OK";
    }
}

BBEAST_API bool bbeast_http_set_request(
    bbeast_http_msg_t *msg,
    const char        *method,
    const char        *target,
    int                minor_ver)
{
    if (!msg || !method || !target) return false;
    bbeast_alloc_t *a = bb_resolve_alloc(msg->alloc);
    size_t mlen = strlen(method);
    size_t tlen = strlen(target);
    char *mdup = bb_strndup(a, method, mlen);
    if (!mdup) return false;
    char *tdup = bb_strndup(a, target, tlen);
    if (!tdup) {
        bb_free(a, mdup, mlen + 1u);
        return false;
    }
    bb_free_str(a, &msg->method, &msg->method_len);
    bb_free_str(a, &msg->target, &msg->target_len);
    msg->is_request    = true;
    msg->method        = mdup;
    msg->method_len    = mlen;
    msg->target        = tdup;
    msg->target_len    = tlen;
    msg->version_major = 1;
    msg->version_minor = (minor_ver == 0) ? 0 : 1;
    return true;
}

BBEAST_API bool bbeast_http_set_response(
    bbeast_http_msg_t *msg,
    int                status,
    const char        *reason_or_null,
    int                minor_ver)
{
    if (!msg || status < 100 || status > 999) return false;
    bbeast_alloc_t *a = bb_resolve_alloc(msg->alloc);
    const char *r = reason_or_null ? reason_or_null : bbeast_http_default_reason(status);
    size_t rlen = strlen(r);
    char *rdup = bb_strndup(a, r, rlen);
    if (!rdup) return false;
    bb_free_str(a, &msg->reason, &msg->reason_len);
    msg->is_request    = false;
    msg->status        = status;
    msg->reason        = rdup;
    msg->reason_len    = rlen;
    msg->version_major = 1;
    msg->version_minor = (minor_ver == 0) ? 0 : 1;
    return true;
}

static const char *bb_find_in_headers(
    const bbeast_header_t *list,
    size_t                 count,
    const char            *name,
    size_t                *out_len)
{
    if (out_len) *out_len = 0;
    if (!list || !name) return NULL;
    size_t nlen = strlen(name);
    for (size_t i = 0; i < count; ++i) {
        if (bb_ieq_n(list[i].name, list[i].name_len, name, nlen)) {
            if (out_len) *out_len = list[i].value_len;
            return list[i].value;
        }
    }
    return NULL;
}

BBEAST_API const char *bbeast_http_get_header(const bbeast_http_msg_t *msg, const char *name, size_t *out_len) {
    return msg ? bb_find_in_headers(msg->headers, msg->header_count, name, out_len) : NULL;
}

BBEAST_API const char *bbeast_http_get_trailer(const bbeast_http_msg_t *msg, const char *name, size_t *out_len) {
    return msg ? bb_find_in_headers(msg->trailers, msg->trailer_count, name, out_len) : NULL;
}

BBEAST_API bool bbeast_http_add_header_n(
    bbeast_http_msg_t *msg,
    const char        *name,
    size_t             name_len,
    const char        *value,
    size_t             value_len)
{
    if (!msg || !name || name_len == 0 || (!value && value_len > 0)) return false;
    return bbeast_priv_push_header_list(bb_resolve_alloc(msg->alloc), &msg->headers,
                               &msg->header_count, &msg->header_cap,
                               name, name_len, value ? value : "", value_len);
}

BBEAST_API bool bbeast_http_add_header(bbeast_http_msg_t *msg, const char *name, const char *value) {
    if (!name || !value) return false;
    return bbeast_http_add_header_n(msg, name, strlen(name), value, strlen(value));
}

BBEAST_API bool bbeast_http_set_header(bbeast_http_msg_t *msg, const char *name, const char *value) {
    if (!msg || !name || !value) return false;
    bbeast_alloc_t *a = bb_resolve_alloc(msg->alloc);
    size_t nlen = strlen(name);
    size_t vlen = strlen(value);

    for (size_t i = 0; i < msg->header_count; ++i) {
        if (bb_ieq_n(msg->headers[i].name, msg->headers[i].name_len, name, nlen)) {
            char *vdup = bb_strndup(a, value, vlen);
            if (!vdup) return false;
            bb_free_str(a, &msg->headers[i].value, &msg->headers[i].value_len);
            msg->headers[i].value     = vdup;
            msg->headers[i].value_len = vlen;
            return true;
        }
    }
    return bbeast_http_add_header_n(msg, name, nlen, value, vlen);
}

BBEAST_API bool bbeast_http_append_body(bbeast_http_msg_t *msg, const void *data, size_t len) {
    if (!msg || (len > 0 && !data)) return false;
    if (len == 0) return true;
    bbeast_alloc_t *a = bb_resolve_alloc(msg->alloc);

    size_t needed = msg->body_len + len + 1u;
    if (needed > msg->body_cap) {
        size_t ncap = (msg->body_cap == 0) ? 128u : msg->body_cap;
        while (ncap < needed) ncap *= 2u;
        char *nb = (char *)bb_alloc(a, ncap);
        if (!nb) return false;
        if (msg->body_len > 0 && msg->body) {
            memcpy(nb, msg->body, msg->body_len);
        }
        if (msg->body) bb_free(a, msg->body, msg->body_cap);
        msg->body     = nb;
        msg->body_cap = ncap;
    }
    memcpy(msg->body + msg->body_len, data, len);
    msg->body_len += len;
    msg->body[msg->body_len] = '\0';
    return true;
}

BBEAST_API bool bbeast_http_set_body(bbeast_http_msg_t *msg, const void *data, size_t len) {
    if (!msg) return false;
    msg->body_len = 0;
    if (msg->body) msg->body[0] = '\0';
    return bbeast_http_append_body(msg, data, len);
}

BBEAST_API bool bbeast_http_keep_alive(const bbeast_http_msg_t *msg) {
    if (!msg) return false;
    size_t clen = 0;
    const char *conn = bbeast_http_get_header(msg, "Connection", &clen);
    if (conn) {
        if (bb_header_has_token(conn, clen, "close")) return false;
        if (bb_header_has_token(conn, clen, "keep-alive")) return true;
    }
    return msg->version_major > 1 || (msg->version_major == 1 && msg->version_minor >= 1);
}

/* -------------------------------------------------------------------------
 * HTTP/1.1 Serializer & Chunked Encoders
 * ------------------------------------------------------------------------- */
typedef struct {
    char  *buf;
    size_t cap;
    size_t len;
} bb_writer_t;

static void bb_w_putc(bb_writer_t *w, char c) {
    if (w->buf && w->cap > 0 && w->len + 1u < w->cap) {
        w->buf[w->len] = c;
    }
    w->len++;
}

static void bb_w_putn(bb_writer_t *w, const void *data, size_t n) {
    const char *s = (const char *)data;
    for (size_t i = 0; i < n; ++i) bb_w_putc(w, s[i]);
}

static void bb_w_puts(bb_writer_t *w, const char *s) {
    if (s) bb_w_putn(w, s, strlen(s));
}

BBEAST_API bbeast_err_t bbeast_http_encode_chunk(
    const void *data,
    size_t      len,
    char       *out_buf,
    size_t      out_cap,
    size_t     *out_len)
{
    if (out_len) *out_len = 0;
    if (len > 0 && !data) return BBEAST_ERR_INVALID_ARG;
    if (len == 0) {
        return bbeast_http_encode_final_chunk(NULL, 0, out_buf, out_cap, out_len);
    }

    char hex_hdr[32];
    int hn = snprintf(hex_hdr, sizeof(hex_hdr), "%zx\r\n", len);

    bb_writer_t w = { out_buf, out_cap, 0 };
    bb_w_putn(&w, hex_hdr, (size_t)hn);
    bb_w_putn(&w, data, len);
    bb_w_putn(&w, "\r\n", 2u);

    if (out_buf && out_cap > 0) {
        size_t nul = (w.len < out_cap) ? w.len : (out_cap - 1u);
        out_buf[nul] = '\0';
    }
    if (out_len) *out_len = w.len;
    if (out_buf && out_cap < w.len) return BBEAST_ERR_BUFFER_TOO_SMALL;
    return BBEAST_OK;
}

BBEAST_API bbeast_err_t bbeast_http_encode_final_chunk(
    const bbeast_header_t *trailers,
    size_t                 trailer_count,
    char                  *out_buf,
    size_t                 out_cap,
    size_t                *out_len)
{
    if (out_len) *out_len = 0;
    if (trailer_count > 0 && !trailers) return BBEAST_ERR_INVALID_ARG;

    bb_writer_t w = { out_buf, out_cap, 0 };
    bb_w_putn(&w, "0\r\n", 3u);
    for (size_t i = 0; i < trailer_count; ++i) {
        bb_w_putn(&w, trailers[i].name, trailers[i].name_len);
        bb_w_putn(&w, ": ", 2u);
        bb_w_putn(&w, trailers[i].value, trailers[i].value_len);
        bb_w_putn(&w, "\r\n", 2u);
    }
    bb_w_putn(&w, "\r\n", 2u);

    if (out_buf && out_cap > 0) {
        size_t nul = (w.len < out_cap) ? w.len : (out_cap - 1u);
        out_buf[nul] = '\0';
    }
    if (out_len) *out_len = w.len;
    if (out_buf && out_cap < w.len) return BBEAST_ERR_BUFFER_TOO_SMALL;
    return BBEAST_OK;
}

BBEAST_API bbeast_err_t bbeast_http_serialize(
    const bbeast_http_msg_t *msg,
    char                    *out_buf,
    size_t                   out_cap,
    size_t                  *out_len)
{
    if (out_len) *out_len = 0;
    if (!msg) return BBEAST_ERR_INVALID_ARG;

    bb_writer_t w = { out_buf, out_cap, 0 };
    char line_tmp[64];

    if (msg->is_request) {
        const char *m = msg->method ? msg->method : "GET";
        const char *t = msg->target ? msg->target : "/";
        bb_w_puts(&w, m);
        bb_w_putc(&w, ' ');
        bb_w_puts(&w, t);
        int vn = snprintf(line_tmp, sizeof(line_tmp), " HTTP/%d.%d\r\n",
                          msg->version_major, msg->version_minor);
        bb_w_putn(&w, line_tmp, (size_t)vn);
    } else {
        int status = (msg->status >= 100 && msg->status <= 999) ? msg->status : 200;
        const char *reason = msg->reason ? msg->reason : bbeast_http_default_reason(status);
        int vn = snprintf(line_tmp, sizeof(line_tmp), "HTTP/%d.%d %d ",
                          msg->version_major, msg->version_minor, status);
        bb_w_putn(&w, line_tmp, (size_t)vn);
        bb_w_puts(&w, reason);
        bb_w_putn(&w, "\r\n", 2u);
    }

    bool has_cl = (bbeast_http_get_header(msg, "Content-Length", NULL) != NULL);
    bool has_te = (bbeast_http_get_header(msg, "Transfer-Encoding", NULL) != NULL);

    for (size_t i = 0; i < msg->header_count; ++i) {
        bb_w_putn(&w, msg->headers[i].name, msg->headers[i].name_len);
        bb_w_putn(&w, ": ", 2u);
        bb_w_putn(&w, msg->headers[i].value, msg->headers[i].value_len);
        bb_w_putn(&w, "\r\n", 2u);
    }

    if (msg->chunked) {
        if (!has_te) {
            bb_w_puts(&w, "Transfer-Encoding: chunked\r\n");
        }
    } else if (!has_cl && !has_te) {
        bool bodyless_resp = !msg->is_request &&
                             ((msg->status >= 100 && msg->status < 200) ||
                              msg->status == 204 || msg->status == 304);
        if (msg->body_len > 0 || (!msg->is_request && !bodyless_resp)) {
            int cn = snprintf(line_tmp, sizeof(line_tmp), "Content-Length: %zu\r\n", msg->body_len);
            bb_w_putn(&w, line_tmp, (size_t)cn);
        }
    }

    bb_w_putn(&w, "\r\n", 2u);

    if (msg->chunked) {
        if (msg->body_len > 0) {
            char hex_hdr[32];
            int hn = snprintf(hex_hdr, sizeof(hex_hdr), "%zx\r\n", msg->body_len);
            bb_w_putn(&w, hex_hdr, (size_t)hn);
            bb_w_putn(&w, msg->body, msg->body_len);
            bb_w_putn(&w, "\r\n", 2u);
        }
        bb_w_putn(&w, "0\r\n", 3u);
        for (size_t i = 0; i < msg->trailer_count; ++i) {
            bb_w_putn(&w, msg->trailers[i].name, msg->trailers[i].name_len);
            bb_w_putn(&w, ": ", 2u);
            bb_w_putn(&w, msg->trailers[i].value, msg->trailers[i].value_len);
            bb_w_putn(&w, "\r\n", 2u);
        }
        bb_w_putn(&w, "\r\n", 2u);
    } else if (msg->body_len > 0) {
        bb_w_putn(&w, msg->body, msg->body_len);
    }

    if (out_buf && out_cap > 0) {
        size_t nul = (w.len < out_cap) ? w.len : (out_cap - 1u);
        out_buf[nul] = '\0';
    }
    if (out_len) *out_len = w.len;
    if (out_buf && out_cap <= w.len) return BBEAST_ERR_BUFFER_TOO_SMALL;
    return BBEAST_OK;
}

BBEAST_API char *bbeast_http_serialize_alloc(
    const bbeast_http_msg_t *msg,
    bbeast_alloc_t          *alloc,
    size_t                  *out_len)
{
    size_t need = 0;
    if (bbeast_http_serialize(msg, NULL, 0, &need) != BBEAST_OK) return NULL;
    bbeast_alloc_t *a = bb_resolve_alloc(alloc ? alloc : (msg ? msg->alloc : NULL));
    char *buf = (char *)bb_alloc(a, need + 1u);
    if (!buf) return NULL;
    (void)bbeast_http_serialize(msg, buf, need + 1u, out_len);
    return buf;
}

/* -------------------------------------------------------------------------
 * 2. Sans-I/O Incremental HTTP/1.1 State-Machine Parser
 * ------------------------------------------------------------------------- */
enum {
    HP_START_LINE = 0,
    HP_HEADERS,
    HP_FIXED_BODY,
    HP_CHUNK_SIZE,
    HP_CHUNK_DATA,
    HP_CHUNK_CRLF_R,
    HP_CHUNK_CRLF_N,
    HP_TRAILERS,
    HP_EOF_BODY,
    HP_DONE,
    HP_ERROR
};

static bool bb_is_tchar(char c) {
    unsigned char uc = (unsigned char)c;
    if (isalnum(uc)) return true;
    switch (c) {
        case '!': case '#': case '$': case '%': case '&': case '\'': case '*':
        case '+': case '-': case '.': case '^': case '_': case '`':  case '|': case '~':
            return true;
        default:
            return false;
    }
}

static bool bb_hp_line_push(bbeast_http_parser_t *p, char c) {
    bbeast_alloc_t *a = bb_resolve_alloc(p->msg.alloc);
    if (p->line_len + 2u > p->line_cap) {
        size_t ncap = (p->line_cap == 0) ? 128u : (p->line_cap * 2u);
        char *nb = (char *)bb_alloc(a, ncap);
        if (!nb) return false;
        if (p->line_len > 0) memcpy(nb, p->line_buf, p->line_len);
        if (p->line_buf) bb_free(a, p->line_buf, p->line_cap);
        p->line_buf = nb;
        p->line_cap = ncap;
    }
    p->line_buf[p->line_len++] = c;
    p->line_buf[p->line_len]   = '\0';
    return true;
}

static bbeast_err_t bb_parse_start_line(bbeast_http_parser_t *p, const char *line, size_t len) {
    bbeast_alloc_t *a = bb_resolve_alloc(p->msg.alloc);

    if (p->is_request) {
        /* `METHOD SP request-target SP HTTP/1.x` */
        const char *sp1 = (const char *)memchr(line, ' ', len);
        if (!sp1 || sp1 == line) return BBEAST_ERR_BAD_METHOD;
        size_t mlen = (size_t)(sp1 - line);
        for (size_t i = 0; i < mlen; ++i) {
            if (!bb_is_tchar(line[i])) return BBEAST_ERR_BAD_METHOD;
        }

        const char *tstart = sp1 + 1u;
        size_t rem = len - mlen - 1u;
        const char *sp2 = (const char *)memchr(tstart, ' ', rem);
        if (!sp2 || sp2 == tstart) return BBEAST_ERR_BAD_TARGET;
        size_t tlen = (size_t)(sp2 - tstart);
        for (size_t i = 0; i < tlen; ++i) {
            unsigned char uc = (unsigned char)tstart[i];
            if (uc <= 0x20u || uc == 0x7Fu) return BBEAST_ERR_BAD_TARGET;
        }

        const char *ver = sp2 + 1u;
        size_t vlen = len - (size_t)(ver - line);
        if (vlen != 8u || memcmp(ver, "HTTP/1.", 7u) != 0 || (ver[7] != '0' && ver[7] != '1')) {
            return BBEAST_ERR_BAD_VERSION;
        }

        p->msg.method = bb_strndup(a, line, mlen);
        p->msg.target = bb_strndup(a, tstart, tlen);
        if (!p->msg.method || !p->msg.target) return BBEAST_ERR_OOM;
        p->msg.method_len    = mlen;
        p->msg.target_len    = tlen;
        p->msg.version_major = 1;
        p->msg.version_minor = ver[7] - '0';
        return BBEAST_OK;
    }

    /* Status-line: `HTTP/1.x SP 3DIGIT [SP reason-phrase]` */
    if (len < 12u || memcmp(line, "HTTP/1.", 7u) != 0 ||
        (line[7] != '0' && line[7] != '1') || line[8] != ' ')
    {
        return BBEAST_ERR_BAD_VERSION;
    }
    if (!isdigit((unsigned char)line[9]) ||
        !isdigit((unsigned char)line[10]) ||
        !isdigit((unsigned char)line[11]))
    {
        return BBEAST_ERR_BAD_STATUS;
    }
    int status = (line[9] - '0') * 100 + (line[10] - '0') * 10 + (line[11] - '0');
    if (status < 100) return BBEAST_ERR_BAD_STATUS;

    const char *rstart = "";
    size_t rlen = 0;
    if (len > 12u) {
        if (line[12] != ' ') return BBEAST_ERR_BAD_STATUS;
        rstart = line + 13u;
        rlen   = len - 13u;
    }

    p->msg.version_major = 1;
    p->msg.version_minor = line[7] - '0';
    p->msg.status        = status;
    p->msg.reason        = bb_strndup(a, rstart, rlen);
    if (!p->msg.reason) return BBEAST_ERR_OOM;
    p->msg.reason_len    = rlen;
    return BBEAST_OK;
}

static bbeast_err_t bb_parse_header_field(
    bbeast_alloc_t   *a,
    bbeast_header_t **list,
    size_t           *cnt,
    size_t           *cap,
    const char       *line,
    size_t            len)
{
    const char *colon = (const char *)memchr(line, ':', len);
    if (!colon || colon == line) return BBEAST_ERR_BAD_HEADER;

    size_t nlen = (size_t)(colon - line);
    /* RFC 7230 Section 3.2.4: reject any whitespace before ':' */
    for (size_t i = 0; i < nlen; ++i) {
        if (!bb_is_tchar(line[i])) return BBEAST_ERR_BAD_HEADER;
    }

    size_t vs = nlen + 1u;
    while (vs < len && (line[vs] == ' ' || line[vs] == '\t')) vs++;
    size_t ve = len;
    while (ve > vs && (line[ve - 1u] == ' ' || line[ve - 1u] == '\t')) ve--;

    for (size_t i = vs; i < ve; ++i) {
        unsigned char uc = (unsigned char)line[i];
        if ((uc < 0x20u && uc != '\t') || uc == 0x7Fu) return BBEAST_ERR_BAD_HEADER;
    }

    if (!bbeast_priv_push_header_list(a, list, cnt, cap, line, nlen, line + vs, ve - vs)) {
        return BBEAST_ERR_OOM;
    }
    return BBEAST_OK;
}

static bbeast_err_t bb_finalize_headers(bbeast_http_parser_t *p) {
    p->headers_done       = true;
    p->has_content_length = false;
    p->content_length     = 0;
    bool has_te           = false;
    bool is_chunked       = false;

    for (size_t i = 0; i < p->msg.header_count; ++i) {
        const bbeast_header_t *h = &p->msg.headers[i];
        if (bb_ieq_n(h->name, h->name_len, "Transfer-Encoding", 17u)) {
            has_te = true;
            if (bb_header_has_token(h->value, h->value_len, "chunked")) {
                is_chunked = true;
            }
        } else if (bb_ieq_n(h->name, h->name_len, "Content-Length", 14u)) {
            if (h->value_len == 0) return BBEAST_ERR_BAD_CONTENT_LENGTH;
            uint64_t v = 0;
            for (size_t k = 0; k < h->value_len; ++k) {
                char c = h->value[k];
                if (c < '0' || c > '9') return BBEAST_ERR_BAD_CONTENT_LENGTH;
                uint64_t d = (uint64_t)(c - '0');
                if (v > (UINT64_MAX - d) / 10ULL) return BBEAST_ERR_BAD_CONTENT_LENGTH;
                v = v * 10ULL + d;
            }
            if (p->has_content_length && p->content_length != v) {
                return BBEAST_ERR_BAD_CONTENT_LENGTH;
            }
            p->has_content_length = true;
            p->content_length     = v;
        }
    }

    /* RFC 7230 Section 3.3.3: reject messages carrying both Transfer-Encoding & Content-Length */
    if (has_te && p->has_content_length) {
        return BBEAST_ERR_BAD_CONTENT_LENGTH;
    }
    if (has_te && !is_chunked) {
        return BBEAST_ERR_BAD_HEADER;
    }
    p->msg.chunked = is_chunked;

    /* Responses without message body (HEAD, 1xx, 204, 304) */
    if (!p->is_request &&
        (p->opts.skip_body ||
         (p->msg.status >= 100 && p->msg.status < 200) ||
         p->msg.status == 204 ||
         p->msg.status == 304))
    {
        p->complete = true;
        p->state    = HP_DONE;
        return BBEAST_OK;
    }

    if (is_chunked) {
        p->state    = HP_CHUNK_SIZE;
        p->line_len = 0;
        return BBEAST_OK;
    }

    if (p->has_content_length) {
        if (p->content_length > (uint64_t)p->opts.max_body_bytes) {
            return BBEAST_ERR_BODY_LIMIT;
        }
        if (p->content_length == 0) {
            p->complete = true;
            p->state    = HP_DONE;
        } else {
            p->body_remaining = p->content_length;
            p->state          = HP_FIXED_BODY;
        }
        return BBEAST_OK;
    }

    if (p->is_request) {
        p->complete = true;
        p->state    = HP_DONE;
        return BBEAST_OK;
    }

    /* Close-delimited HTTP response */
    p->state = HP_EOF_BODY;
    return BBEAST_OK;
}

BBEAST_API void bbeast_http_parser_init(
    bbeast_http_parser_t            *p,
    bool                             is_request,
    const bbeast_http_parser_opts_t *opts,
    bbeast_alloc_t                  *alloc)
{
    if (!p) return;
    memset(p, 0, sizeof(*p));
    p->is_request = is_request;
    if (opts) p->opts = *opts;
    if (p->opts.max_header_bytes == 0) p->opts.max_header_bytes = 16384u;
    if (p->opts.max_body_bytes == 0)   p->opts.max_body_bytes   = 16u * 1024u * 1024u;
    bbeast_http_msg_init(&p->msg, is_request, alloc);
    p->state = HP_START_LINE;
}

BBEAST_API void bbeast_http_parser_reset(bbeast_http_parser_t *p, bool is_request) {
    if (!p) return;
    p->is_request = is_request;
    p->msg.is_request = is_request;
    bbeast_http_msg_clear(&p->msg);
    p->state              = HP_START_LINE;
    p->headers_done       = false;
    p->complete           = false;
    p->line_len           = 0;
    p->header_bytes_seen  = 0;
    p->content_length     = 0;
    p->body_remaining     = 0;
    p->has_content_length = false;
    p->in_chunk_ext       = false;
}

BBEAST_API void bbeast_http_parser_destroy(bbeast_http_parser_t *p) {
    if (!p) return;
    bbeast_alloc_t *a = bb_resolve_alloc(p->msg.alloc);
    if (p->line_buf) bb_free(a, p->line_buf, p->line_cap);
    bbeast_http_msg_destroy(&p->msg);
    memset(p, 0, sizeof(*p));
}

BBEAST_API size_t bbeast_http_parser_consume(
    bbeast_http_parser_t *p,
    const void           *data,
    size_t                len,
    bbeast_err_t         *out_err)
{
    if (!p || (len > 0 && !data)) {
        if (out_err) *out_err = BBEAST_ERR_INVALID_ARG;
        return 0;
    }
    if (p->complete) {
        if (out_err) *out_err = BBEAST_OK;
        return 0;
    }

    const char *in = (const char *)data;
    size_t pos = 0;

    while (pos < len && p->state != HP_DONE && p->state != HP_ERROR) {
        /* Bulk body states */
        if (p->state == HP_FIXED_BODY || p->state == HP_CHUNK_DATA) {
            size_t avail = len - pos;
            size_t take  = ((uint64_t)avail < p->body_remaining) ? avail : (size_t)p->body_remaining;
            if (p->msg.body_len + take > p->opts.max_body_bytes) {
                p->state = HP_ERROR;
                if (out_err) *out_err = BBEAST_ERR_BODY_LIMIT;
                return pos;
            }
            if (!bbeast_http_append_body(&p->msg, in + pos, take)) {
                p->state = HP_ERROR;
                if (out_err) *out_err = BBEAST_ERR_OOM;
                return pos;
            }
            pos               += take;
            p->body_remaining -= take;
            if (p->body_remaining == 0) {
                if (p->state == HP_FIXED_BODY) {
                    p->complete = true;
                    p->state    = HP_DONE;
                    break;
                } else {
                    p->state = HP_CHUNK_CRLF_R;
                }
            }
            continue;
        }

        if (p->state == HP_EOF_BODY) {
            size_t avail = len - pos;
            if (p->msg.body_len + avail > p->opts.max_body_bytes) {
                p->state = HP_ERROR;
                if (out_err) *out_err = BBEAST_ERR_BODY_LIMIT;
                return pos;
            }
            if (!bbeast_http_append_body(&p->msg, in + pos, avail)) {
                p->state = HP_ERROR;
                if (out_err) *out_err = BBEAST_ERR_OOM;
                return pos;
            }
            pos += avail;
            break;
        }

        if (p->state == HP_CHUNK_CRLF_R) {
            if (in[pos++] != '\r') {
                p->state = HP_ERROR;
                if (out_err) *out_err = BBEAST_ERR_BAD_CHUNK;
                return pos;
            }
            p->state = HP_CHUNK_CRLF_N;
            continue;
        }

        if (p->state == HP_CHUNK_CRLF_N) {
            if (in[pos++] != '\n') {
                p->state = HP_ERROR;
                if (out_err) *out_err = BBEAST_ERR_BAD_CHUNK;
                return pos;
            }
            p->state    = HP_CHUNK_SIZE;
            p->line_len = 0;
            continue;
        }

        /* Line-oriented states (`HP_START_LINE`, `HP_HEADERS`, `HP_CHUNK_SIZE`, `HP_TRAILERS`) */
        char c = in[pos++];
        if (p->state == HP_START_LINE || p->state == HP_HEADERS || p->state == HP_TRAILERS) {
            p->header_bytes_seen++;
            if (p->header_bytes_seen > p->opts.max_header_bytes) {
                p->state = HP_ERROR;
                if (out_err) *out_err = BBEAST_ERR_HEADER_LIMIT;
                return pos;
            }
        }

        if (c != '\n') {
            if (!bb_hp_line_push(p, c)) {
                p->state = HP_ERROR;
                if (out_err) *out_err = BBEAST_ERR_OOM;
                return pos;
            }
            continue;
        }

        /* Require strict `\r\n` CRLF framing */
        if (p->line_len == 0 || p->line_buf[p->line_len - 1u] != '\r') {
            p->state = HP_ERROR;
            if (out_err) {
                *out_err = (p->state == HP_CHUNK_SIZE) ? BBEAST_ERR_BAD_CHUNK : BBEAST_ERR_BAD_LINE;
            }
            return pos;
        }
        p->line_len--;
        p->line_buf[p->line_len] = '\0';

        if (p->state == HP_START_LINE) {
            if (p->line_len == 0) {
                /* RFC 7230 Section 3.5: ignore empty CRLF line before start-line */
                continue;
            }
            bbeast_err_t err = bb_parse_start_line(p, p->line_buf, p->line_len);
            p->line_len = 0;
            if (err != BBEAST_OK) {
                p->state = HP_ERROR;
                if (out_err) *out_err = err;
                return pos;
            }
            p->state = HP_HEADERS;
            continue;
        }

        if (p->state == HP_HEADERS) {
            if (p->line_len == 0) {
                bbeast_err_t err = bb_finalize_headers(p);
                if (err != BBEAST_OK) {
                    p->state = HP_ERROR;
                    if (out_err) *out_err = err;
                    return pos;
                }
                continue;
            }
            bbeast_err_t err = bb_parse_header_field(
                bb_resolve_alloc(p->msg.alloc),
                &p->msg.headers, &p->msg.header_count, &p->msg.header_cap,
                p->line_buf, p->line_len);
            p->line_len = 0;
            if (err != BBEAST_OK) {
                p->state = HP_ERROR;
                if (out_err) *out_err = err;
                return pos;
            }
            continue;
        }

        if (p->state == HP_CHUNK_SIZE) {
            /* `1*HEXDIG [ *(SP/HTAB) ";" chunk-ext ]` */
            size_t i = 0;
            uint64_t csz = 0;
            size_t digits = 0;
            while (i < p->line_len) {
                char hc = p->line_buf[i];
                int hv = -1;
                if (hc >= '0' && hc <= '9')      hv = hc - '0';
                else if (hc >= 'a' && hc <= 'f') hv = 10 + (hc - 'a');
                else if (hc >= 'A' && hc <= 'F') hv = 10 + (hc - 'A');
                if (hv < 0) break;
                if (csz > (UINT64_MAX - (uint64_t)hv) / 16ULL) {
                    p->state = HP_ERROR;
                    if (out_err) *out_err = BBEAST_ERR_BAD_CHUNK;
                    return pos;
                }
                csz = (csz << 4u) | (uint64_t)hv;
                digits++;
                i++;
            }
            while (i < p->line_len && (p->line_buf[i] == ' ' || p->line_buf[i] == '\t')) i++;
            if (digits == 0 || (i < p->line_len && p->line_buf[i] != ';')) {
                p->state = HP_ERROR;
                if (out_err) *out_err = BBEAST_ERR_BAD_CHUNK;
                return pos;
            }
            p->line_len = 0;

            if (csz == 0) {
                p->state = HP_TRAILERS;
            } else {
                if ((uint64_t)p->msg.body_len + csz > (uint64_t)p->opts.max_body_bytes) {
                    p->state = HP_ERROR;
                    if (out_err) *out_err = BBEAST_ERR_BODY_LIMIT;
                    return pos;
                }
                p->body_remaining = csz;
                p->state          = HP_CHUNK_DATA;
            }
            continue;
        }

        if (p->state == HP_TRAILERS) {
            if (p->line_len == 0) {
                p->complete = true;
                p->state    = HP_DONE;
                break;
            }
            bbeast_err_t err = bb_parse_header_field(
                bb_resolve_alloc(p->msg.alloc),
                &p->msg.trailers, &p->msg.trailer_count, &p->msg.trailer_cap,
                p->line_buf, p->line_len);
            p->line_len = 0;
            if (err != BBEAST_OK) {
                p->state = HP_ERROR;
                if (out_err) *out_err = err;
                return pos;
            }
            continue;
        }
    }

    if (out_err) {
        *out_err = p->complete ? BBEAST_OK : BBEAST_ERR_NEED_MORE;
    }
    return pos;
}

BBEAST_API bbeast_err_t bbeast_http_parser_put_eof(bbeast_http_parser_t *p) {
    if (!p) return BBEAST_ERR_INVALID_ARG;
    if (p->complete) return BBEAST_OK;
    if (p->state == HP_EOF_BODY) {
        p->complete = true;
        p->state    = HP_DONE;
        return BBEAST_OK;
    }
    p->state = HP_ERROR;
    return BBEAST_ERR_UNEXPECTED_EOF;
}

BBEAST_API bool bbeast_http_parser_headers_done(const bbeast_http_parser_t *p) {
    return p && p->headers_done;
}

BBEAST_API bool bbeast_http_parser_done(const bbeast_http_parser_t *p) {
    return p && p->complete;
}

BBEAST_API const bbeast_http_msg_t *bbeast_http_parser_message(const bbeast_http_parser_t *p) {
    return p ? &p->msg : NULL;
}

BBEAST_API bool bbeast_http_parser_release(bbeast_http_parser_t *p, bbeast_http_msg_t *out_msg) {
    if (!p || !out_msg || !p->complete) return false;
    bbeast_alloc_t *a = p->msg.alloc;
    *out_msg = p->msg;
    bbeast_http_msg_init(&p->msg, p->is_request, a);
    bbeast_http_parser_reset(p, p->is_request);
    return true;
}
/* --- End bbeast_http.c --- */

/* --- Begin bbeast_ws.c --- */
/*
 * bbeast_ws.c - Sans-I/O RFC 6455 WebSocket handshake (SHA-1 + Base64),
 *               frame encoder, and incremental fragmented-message decoder
 */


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
/* --- End bbeast_ws.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BBEAST_IMPLEMENTATION_INCLUDED */
#endif /* BBEAST_IMPLEMENTATION */
