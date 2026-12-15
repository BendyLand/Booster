/*
 * bredis.h - Pure C11 Port of Boost.Redis (Sans-I/O RESP3/RESP2 & Multiplexer)
 *
 * Zero-dependency ISO C11 implementation (sharing only the common
 * `booster_alloc_t` callback struct signature so `c/container` PMR arenas
 * plug directly into `c/redis` without cross-header dependencies, and
 * operating strictly on byte buffers with optional POSIX fd / socketpair
 * loopback helpers):
 *   1. Complete RESP3 & RESP2 Streaming State-Machine Parser (`bredis_parser_t`):
 *      Handles arbitrary 1-byte / chunked splits across all RESP3 data types:
 *      Simple String (`+`), Simple Error (`-`), Integer (`:` int64), Null (`_`,
 *      plus RESP2 `$-1` and `*-1`), Double (`,`), Boolean (`#`), binary-safe
 *      Blob String (`$`), Blob Error (`!`), Verbatim String (`=`), Big Number
 *      (`(`), Array (`*`), Set (`~`), Push (`>`), Map (`%`), RESP3 Attribute
 *      prefix (`|` attached to `node->attributes`), and streamed / chunked
 *      RESP3 strings (`$?`) and aggregates (`*?`, `~?`, `>?`, `%?`, `|?`).
 *   2. Pipelined Request Builder (`bredis_request_t` = `boost::redis::request`):
 *      Binary-safe RESP array command serializer with convenience builders for
 *      `HELLO 3`, `PING`, `GET`, `SET`, `HSET`, and `SUBSCRIBE`.
 *   3. Multiplexer / Pipeline Session (`bredis_conn_state_t`):
 *      Queues pipelined requests, tracks in-flight response counts, separates
 *      unsolicited RESP3 `>` Push frames (Pub/Sub & client-side caching
 *      invalidations) into a push callback and/or push queue while matching
 *      normal replies 1-to-1 to queued commands, plus optional POSIX fd I/O.
 */

#ifndef BREDIS_H_INCLUDED
#define BREDIS_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BREDIS_API
#  if defined(BREDIS_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BREDIS_API static __attribute__((unused))
#    else
#      define BREDIS_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BREDIS_SHARED_BUILD)
#      define BREDIS_API __declspec(dllexport)
#    elif defined(BREDIS_SHARED)
#      define BREDIS_API __declspec(dllimport)
#    else
#      define BREDIS_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BREDIS_API __attribute__((visibility("default")))
#  else
#    define BREDIS_API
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

typedef booster_alloc_t bredis_alloc_t;

BREDIS_API bredis_alloc_t *bredis_default_alloc(void);

/* -------------------------------------------------------------------------
 * Status & RESP3 Data Type Enumerations
 * ------------------------------------------------------------------------- */
typedef enum bredis_parse_status {
    BREDIS_PARSE_OK = 0,
    BREDIS_PARSE_NEED_MORE,
    BREDIS_PARSE_ERR_INVALID_ARG,
    BREDIS_PARSE_ERR_OOM,
    BREDIS_PARSE_ERR_PROTOCOL,
    BREDIS_PARSE_ERR_NUMBER,
    BREDIS_PARSE_ERR_OVERFLOW,
    BREDIS_PARSE_ERR_DEPTH_LIMIT,
    BREDIS_PARSE_ERR_SIZE_LIMIT,
    BREDIS_PARSE_ERR_IO
} bredis_parse_status_t;

BREDIS_API const char *bredis_parse_status_str(bredis_parse_status_t status);

typedef enum bredis_type {
    BREDIS_TYPE_NULL = 0,        /* `_\r\n`, `$-1\r\n`, or `*-1\r\n`           */
    BREDIS_TYPE_SIMPLE_STRING,   /* `+OK\r\n`                                  */
    BREDIS_TYPE_SIMPLE_ERROR,    /* `-ERR ...\r\n`                             */
    BREDIS_TYPE_INTEGER,         /* `:1234\r\n` (signed int64_t)               */
    BREDIS_TYPE_DOUBLE,          /* `,3.14\r\n`, `,inf\r\n`, `,-inf\r\n`, `,nan`*/
    BREDIS_TYPE_BOOLEAN,         /* `#t\r\n`, `#f\r\n`                         */
    BREDIS_TYPE_BLOB_STRING,     /* `$N\r\n...\r\n` or streamed `$?\r\n;...`   */
    BREDIS_TYPE_BLOB_ERROR,      /* `!N\r\n...\r\n`                            */
    BREDIS_TYPE_VERBATIM_STRING, /* `=N\r\nenc:...\r\n` (`encoding` + `str`)   */
    BREDIS_TYPE_BIG_NUMBER,      /* `(349289032840...\r\n`                     */
    BREDIS_TYPE_ARRAY,           /* `*N\r\n...` or streamed `*?\r\n...\r\n.\r\n`*/
    BREDIS_TYPE_SET,             /* `~N\r\n...` or streamed `~?\r\n...\r\n.\r\n`*/
    BREDIS_TYPE_PUSH,            /* `>N\r\n...` or streamed `>?\r\n...\r\n.\r\n`*/
    BREDIS_TYPE_MAP,             /* `%N\r\n...` (`2*N` elements, `pair_count=N`)*/
    BREDIS_TYPE_ATTRIBUTE        /* `|N\r\n...` attached to `node->attributes` */
} bredis_type_t;

BREDIS_API const char *bredis_type_str(bredis_type_t type);

/* =========================================================================
 * 1. RESP3 AST / DOM Node (`bredis_node_t`)
 * ========================================================================= */
typedef struct bredis_node bredis_node_t;

struct bredis_node {
    bredis_type_t   type;
    bool            boolean;
    bool            is_streamed;
    bool            is_resp2_null;
    char            encoding[4];   /* 3-char Verbatim encoding (e.g. "txt") + NUL */
    int64_t         i64;
    double          dbl;

    char           *str;           /* NUL-terminated payload (binary-safe via `len`) */
    size_t          len;
    size_t          str_cap;

    bredis_node_t  *elements;      /* Children (`element_count == 2 * pair_count` for MAP/ATTR) */
    size_t          element_count;
    size_t          element_cap;
    size_t          pair_count;    /* Number of key-value pairs for MAP & ATTRIBUTE */

    bredis_node_t  *attributes;    /* Optional preceding `|N\r\n...` BREDIS_TYPE_ATTRIBUTE */
    bredis_alloc_t *alloc;
};

BREDIS_API void                 bredis_node_free(bredis_node_t *node);
BREDIS_API bool                 bredis_node_is_error(const bredis_node_t *node);
BREDIS_API bool                 bredis_node_is_string(const bredis_node_t *node);
BREDIS_API bool                 bredis_node_str_eq(const bredis_node_t *node, const char *cstr);
BREDIS_API const bredis_node_t *bredis_node_map_get_n(
    const bredis_node_t *map_or_attr,
    const char          *key,
    size_t               key_len);
BREDIS_API const bredis_node_t *bredis_node_map_get(
    const bredis_node_t *map_or_attr,
    const char          *key);
BREDIS_API const bredis_node_t *bredis_node_attr_get(
    const bredis_node_t *node,
    const char          *key);

/* =========================================================================
 * 2. Incremental RESP3 / RESP2 State-Machine Parser (`bredis_parser_t`)
 * ========================================================================= */
typedef struct bredis_parser_opts {
    size_t max_depth;          /* Default 64 when 0               */
    size_t max_bulk_bytes;     /* Default 64 * 1024 * 1024 when 0 */
    size_t max_line_bytes;     /* Default 64 * 1024 when 0        */
    size_t max_array_elements; /* Default 1024 * 1024 when 0      */
} bredis_parser_opts_t;

typedef struct bredis_parse_frame {
    bredis_type_t  type;
    bool           is_streamed;
    bool           is_kv_pairs;
    size_t         expected_children;
    bredis_node_t *elements;
    size_t         element_count;
    size_t         element_cap;
    bredis_node_t *self_attr;
    bredis_node_t *elem_pending_attr;
} bredis_parse_frame_t;

typedef struct bredis_parser {
    bredis_parser_opts_t  opts;
    bredis_alloc_t       *alloc;

    uint8_t               state;
    char                  cur_prefix;
    bredis_parse_status_t sticky_err;

    char                 *line_buf;
    size_t                line_len;
    size_t                line_cap;

    char                 *bulk_buf;
    size_t                bulk_len;
    size_t                bulk_cap;
    size_t                bulk_expected;
    size_t                bulk_read;
    size_t                chunk_expected;
    size_t                chunk_read;

    bredis_parse_frame_t *stack;
    size_t                stack_len;
    size_t                stack_cap;

    bredis_node_t        *top_pending_attr;
} bredis_parser_t;

BREDIS_API void bredis_parser_init(
    bredis_parser_t            *p,
    const bredis_parser_opts_t *opts,
    bredis_alloc_t             *alloc);
BREDIS_API void bredis_parser_reset(bredis_parser_t *p);
BREDIS_API void bredis_parser_destroy(bredis_parser_t *p);

/*
 * Feed up to `len` bytes into the streaming RESP3/RESP2 parser.
 *   - `BREDIS_PARSE_OK`: one complete top-level frame (including any attached
 *     `|...` attributes) was parsed into `*out_node`; `*out_consumed` holds the
 *     exact number of bytes consumed so subsequent pipelined frames in `data`
 *     can be parsed on the next call. Caller owns `*out_node` (`bredis_node_free`).
 *   - `BREDIS_PARSE_NEED_MORE`: all `len` bytes were absorbed (`*out_consumed == len`)
 *     and more input bytes are needed; `*out_node` is set to `NULL`.
 *   - `BREDIS_PARSE_ERR_*`: protocol/limit/OOM error at `*out_consumed`.
 */
BREDIS_API bredis_parse_status_t bredis_parser_feed(
    bredis_parser_t *p,
    const void      *data,
    size_t           len,
    size_t          *out_consumed,
    bredis_node_t  **out_node);

/* =========================================================================
 * 3. Pipelined Request Builder (`bredis_request_t` = `boost::redis::request`)
 * ========================================================================= */
typedef struct bredis_request {
    char           *buf;
    size_t          len;
    size_t          cap;
    size_t          cmd_count;
    bredis_alloc_t *alloc;
} bredis_request_t;

BREDIS_API void        bredis_req_init(bredis_request_t *req, bredis_alloc_t *alloc);
BREDIS_API void        bredis_req_clear(bredis_request_t *req);
BREDIS_API void        bredis_req_destroy(bredis_request_t *req);

BREDIS_API bool        bredis_req_push_args(
    bredis_request_t   *req,
    size_t              argc,
    const char *const  *argv,
    const size_t       *arg_lens);
BREDIS_API bool        bredis_req_push_strs(
    bredis_request_t   *req,
    size_t              count,
    const char *const  *cstrs);

/* Convenience command builders */
BREDIS_API bool        bredis_req_hello3(
    bredis_request_t *req,
    const char       *user,
    const char       *pass,
    const char       *client_name);
BREDIS_API bool        bredis_req_ping(bredis_request_t *req, const char *opt_msg);
BREDIS_API bool        bredis_req_get(bredis_request_t *req, const char *key);
BREDIS_API bool        bredis_req_set(
    bredis_request_t *req,
    const char       *key,
    const void       *val,
    size_t            val_len);
BREDIS_API bool        bredis_req_hset(
    bredis_request_t *req,
    const char       *key,
    const char       *field,
    const void       *val,
    size_t            val_len);
BREDIS_API bool        bredis_req_subscribe(
    bredis_request_t  *req,
    size_t             channel_count,
    const char *const *channels);

BREDIS_API const char *bredis_req_data(const bredis_request_t *req);
BREDIS_API size_t      bredis_req_size(const bredis_request_t *req);
BREDIS_API size_t      bredis_req_command_count(const bredis_request_t *req);

/* =========================================================================
 * 4. Multiplexer / Pipeline Session (`bredis_conn_state_t`) & POSIX Transport
 * ========================================================================= */
typedef void (*bredis_push_cb_fn)(const bredis_node_t *push_node, void *user_ctx);

typedef struct bredis_node_queue {
    bredis_node_t **items;
    size_t          head;
    size_t          count;
    size_t          cap;
} bredis_node_queue_t;

typedef struct bredis_conn_state {
    bredis_parser_t     parser;
    bredis_alloc_t     *alloc;

    char               *tx_buf;
    size_t              tx_offset;
    size_t              tx_len;
    size_t              tx_cap;

    size_t              in_flight;
    bredis_node_queue_t replies;
    bredis_node_queue_t pushes;

    bredis_push_cb_fn   push_cb;
    void               *push_cb_ctx;
    bool                enqueue_pushes_with_cb;
} bredis_conn_state_t;

BREDIS_API void bredis_conn_init(
    bredis_conn_state_t        *conn,
    const bredis_parser_opts_t *opts,
    bredis_alloc_t             *alloc);
BREDIS_API void bredis_conn_reset(bredis_conn_state_t *conn);
BREDIS_API void bredis_conn_destroy(bredis_conn_state_t *conn);

/*
 * Register an optional callback for out-of-band RESP3 `>` Push frames
 * (Pub/Sub notifications, client-side caching invalidations, etc.).
 * When `also_enqueue` is true (or when `cb == NULL`), push nodes are also
 * retained in the push queue for retrieval via `bredis_conn_pop_push`.
 */
BREDIS_API void bredis_conn_set_push_callback(
    bredis_conn_state_t *conn,
    bredis_push_cb_fn    cb,
    void                *user_ctx,
    bool                 also_enqueue);

/* Queue a single command or a multi-command pipelined `bredis_request_t` */
BREDIS_API bool        bredis_conn_enqueue_request(
    bredis_conn_state_t    *conn,
    const bredis_request_t *req);

/* Sans-I/O outbound wire buffer access */
BREDIS_API const char *bredis_conn_tx_data(const bredis_conn_state_t *conn);
BREDIS_API size_t      bredis_conn_tx_size(const bredis_conn_state_t *conn);
BREDIS_API void        bredis_conn_tx_consume(bredis_conn_state_t *conn, size_t bytes_sent);

/* Sans-I/O inbound wire byte stream feed */
BREDIS_API bredis_parse_status_t bredis_conn_rx_feed(
    bredis_conn_state_t *conn,
    const void          *data,
    size_t               len);

/* Inspect & dequeue matched command replies and unsolicited `>` push frames */
BREDIS_API size_t         bredis_conn_in_flight(const bredis_conn_state_t *conn);
BREDIS_API size_t         bredis_conn_reply_count(const bredis_conn_state_t *conn);
BREDIS_API size_t         bredis_conn_push_count(const bredis_conn_state_t *conn);
BREDIS_API bredis_node_t *bredis_conn_pop_reply(bredis_conn_state_t *conn);
BREDIS_API bredis_node_t *bredis_conn_pop_push(bredis_conn_state_t *conn);

/* Optional POSIX non-blocking fd / loopback socketpair helpers */
#if defined(__unix__) || defined(__APPLE__)
BREDIS_API bool                  bredis_socketpair_nonblock(int out_fds[2]);
BREDIS_API bredis_parse_status_t bredis_conn_flush_fd(
    bredis_conn_state_t *conn,
    int                  fd,
    size_t              *out_written);
BREDIS_API bredis_parse_status_t bredis_conn_read_fd(
    bredis_conn_state_t *conn,
    int                  fd,
    size_t              *out_read,
    bool                *out_eof);
#endif

#ifdef __cplusplus
}
#endif

#endif /* BREDIS_H_INCLUDED */
