/*
 * single_header/bredis.h - Single-Header Pure C11 Boost.Redis Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BREDIS_IMPLEMENTATION
 *       #include "bredis.h"
 *     In all other files:
 *       #include "bredis.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BREDIS_HEADER_ONLY
 *       #include "bredis.h"
 */
#ifdef BREDIS_HEADER_ONLY
#  ifndef BREDIS_STATIC
#    define BREDIS_STATIC
#  endif
#  ifndef BREDIS_IMPLEMENTATION
#    define BREDIS_IMPLEMENTATION
#  endif
#endif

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

#ifdef BREDIS_IMPLEMENTATION
#ifndef BREDIS_IMPLEMENTATION_INCLUDED
#define BREDIS_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BREDIS_AMALGAMATED 1

/* --- Begin bredis_internal.h --- */
/*
 * bredis_internal.h - Internal helpers for pure C11 Boost.Redis port
 */

#ifndef BREDIS_INTERNAL_H_INCLUDED
#define BREDIS_INTERNAL_H_INCLUDED

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef BREDIS_INTERNAL
#  if defined(BREDIS_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BREDIS_INTERNAL static __attribute__((unused))
#    else
#      define BREDIS_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BREDIS_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BREDIS_INTERNAL
#  endif
#endif

#define BREDIS_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

#define BREDIS_DEF_MAX_DEPTH          64u
#define BREDIS_DEF_MAX_BULK_BYTES     (64u * 1024u * 1024u)
#define BREDIS_DEF_MAX_LINE_BYTES     (64u * 1024u)
#define BREDIS_DEF_MAX_ARRAY_ELEMENTS (1024u * 1024u)

static inline bredis_alloc_t *bredis_resolve_alloc(bredis_alloc_t *a) {
    return a ? a : bredis_default_alloc();
}

static inline void *bredis_mem_alloc(bredis_alloc_t *a, size_t bytes) {
    if (bytes == 0u) bytes = 1u;
    return a->alloc_fn(bytes, BREDIS_DEFAULT_ALIGN, a->ctx);
}

static inline void bredis_mem_free(bredis_alloc_t *a, void *ptr, size_t bytes) {
    if (!ptr) return;
    if (bytes == 0u) bytes = 1u;
    a->free_fn(ptr, bytes, BREDIS_DEFAULT_ALIGN, a->ctx);
}

static inline bool bredis_buf_reserve(
    bredis_alloc_t *a,
    char          **buf,
    size_t          len,
    size_t         *cap,
    size_t          need) {
    if (need <= *cap) return true;
    size_t new_cap = (*cap == 0u) ? 64u : *cap;
    while (new_cap < need) {
        if (new_cap > (SIZE_MAX / 2u)) {
            new_cap = need;
            break;
        }
        new_cap *= 2u;
    }
    char *nb = (char *)bredis_mem_alloc(a, new_cap);
    if (!nb) return false;
    if (*buf && len > 0u) {
        memcpy(nb, *buf, len);
    }
    if (*buf) {
        bredis_mem_free(a, *buf, *cap);
    }
    *buf = nb;
    *cap = new_cap;
    return true;
}

BREDIS_INTERNAL void bredis_node_destroy_contents(bredis_node_t *node, bredis_alloc_t *a);

#endif /* BREDIS_INTERNAL_H_INCLUDED */
/* --- End bredis_internal.h --- */

/* --- Begin bredis_parser.c --- */
/*
 * bredis_parser.c - Complete RESP3 & RESP2 Streaming State-Machine Parser
 */


/* -------------------------------------------------------------------------
 * Default Allocator (`malloc` / `free` backed `booster_alloc_t`)
 * ------------------------------------------------------------------------- */
static void *bredis_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)align;
    (void)ctx;
    return malloc(bytes == 0u ? 1u : bytes);
}

static void bredis_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)align;
    (void)ctx;
    free(ptr);
}

static bredis_alloc_t bredis_g_default_alloc = {
    bredis_default_alloc_fn,
    bredis_default_free_fn,
    NULL
};

BREDIS_API bredis_alloc_t *bredis_default_alloc(void) {
    return &bredis_g_default_alloc;
}

/* -------------------------------------------------------------------------
 * Status & Type String Helpers
 * ------------------------------------------------------------------------- */
BREDIS_API const char *bredis_parse_status_str(bredis_parse_status_t status) {
    switch (status) {
        case BREDIS_PARSE_OK:              return "OK";
        case BREDIS_PARSE_NEED_MORE:       return "Need more input bytes";
        case BREDIS_PARSE_ERR_INVALID_ARG: return "Invalid argument";
        case BREDIS_PARSE_ERR_OOM:         return "Out of memory";
        case BREDIS_PARSE_ERR_PROTOCOL:    return "RESP protocol syntax error";
        case BREDIS_PARSE_ERR_NUMBER:      return "Invalid RESP numeric/boolean literal";
        case BREDIS_PARSE_ERR_OVERFLOW:    return "Numeric or length overflow";
        case BREDIS_PARSE_ERR_DEPTH_LIMIT: return "Maximum nesting depth exceeded";
        case BREDIS_PARSE_ERR_SIZE_LIMIT:  return "Maximum frame/bulk size exceeded";
        case BREDIS_PARSE_ERR_IO:          return "POSIX descriptor I/O error";
        default:                           return "Unknown error";
    }
}

BREDIS_API const char *bredis_type_str(bredis_type_t type) {
    switch (type) {
        case BREDIS_TYPE_NULL:            return "null";
        case BREDIS_TYPE_SIMPLE_STRING:   return "simple_string";
        case BREDIS_TYPE_SIMPLE_ERROR:    return "simple_error";
        case BREDIS_TYPE_INTEGER:         return "integer";
        case BREDIS_TYPE_DOUBLE:          return "double";
        case BREDIS_TYPE_BOOLEAN:         return "boolean";
        case BREDIS_TYPE_BLOB_STRING:     return "blob_string";
        case BREDIS_TYPE_BLOB_ERROR:      return "blob_error";
        case BREDIS_TYPE_VERBATIM_STRING: return "verbatim_string";
        case BREDIS_TYPE_BIG_NUMBER:      return "big_number";
        case BREDIS_TYPE_ARRAY:           return "array";
        case BREDIS_TYPE_SET:             return "set";
        case BREDIS_TYPE_PUSH:            return "push";
        case BREDIS_TYPE_MAP:             return "map";
        case BREDIS_TYPE_ATTRIBUTE:       return "attribute";
        default:                          return "unknown";
    }
}

/* -------------------------------------------------------------------------
 * RESP3 AST / DOM Node Lifecycle & Inspection Helpers
 * ------------------------------------------------------------------------- */
BREDIS_INTERNAL void bredis_node_destroy_contents(bredis_node_t *node, bredis_alloc_t *a) {
    if (!node) return;
    bredis_alloc_t *al = bredis_resolve_alloc(a ? a : node->alloc);
    if (node->str) {
        bredis_mem_free(al, node->str, node->str_cap);
        node->str     = NULL;
        node->len     = 0u;
        node->str_cap = 0u;
    }
    if (node->elements) {
        for (size_t i = 0u; i < node->element_count; ++i) {
            bredis_node_destroy_contents(&node->elements[i], al);
        }
        bredis_mem_free(al, node->elements, node->element_cap * sizeof(bredis_node_t));
        node->elements      = NULL;
        node->element_count = 0u;
        node->element_cap   = 0u;
        node->pair_count    = 0u;
    }
    if (node->attributes) {
        bredis_node_free(node->attributes);
        node->attributes = NULL;
    }
}

BREDIS_API void bredis_node_free(bredis_node_t *node) {
    if (!node) return;
    bredis_alloc_t *al = bredis_resolve_alloc(node->alloc);
    bredis_node_destroy_contents(node, al);
    bredis_mem_free(al, node, sizeof(bredis_node_t));
}

BREDIS_API bool bredis_node_is_error(const bredis_node_t *node) {
    if (!node) return false;
    return node->type == BREDIS_TYPE_SIMPLE_ERROR ||
           node->type == BREDIS_TYPE_BLOB_ERROR;
}

BREDIS_API bool bredis_node_is_string(const bredis_node_t *node) {
    if (!node) return false;
    return node->type == BREDIS_TYPE_SIMPLE_STRING ||
           node->type == BREDIS_TYPE_BLOB_STRING ||
           node->type == BREDIS_TYPE_VERBATIM_STRING;
}

BREDIS_API bool bredis_node_str_eq(const bredis_node_t *node, const char *cstr) {
    if (!node || !cstr || !node->str) return false;
    size_t clen = strlen(cstr);
    return node->len == clen && memcmp(node->str, cstr, clen) == 0;
}

BREDIS_API const bredis_node_t *bredis_node_map_get_n(
    const bredis_node_t *map_or_attr,
    const char          *key,
    size_t               key_len) {
    if (!map_or_attr || !key) return NULL;
    if (map_or_attr->type != BREDIS_TYPE_MAP &&
        map_or_attr->type != BREDIS_TYPE_ATTRIBUTE) {
        return NULL;
    }
    for (size_t i = 0u; i + 1u < map_or_attr->element_count; i += 2u) {
        const bredis_node_t *k = &map_or_attr->elements[i];
        if (k->str && k->len == key_len && memcmp(k->str, key, key_len) == 0) {
            return &map_or_attr->elements[i + 1u];
        }
    }
    return NULL;
}

BREDIS_API const bredis_node_t *bredis_node_map_get(
    const bredis_node_t *map_or_attr,
    const char          *key) {
    if (!key) return NULL;
    return bredis_node_map_get_n(map_or_attr, key, strlen(key));
}

BREDIS_API const bredis_node_t *bredis_node_attr_get(
    const bredis_node_t *node,
    const char          *key) {
    if (!node || !node->attributes || !key) return NULL;
    return bredis_node_map_get(node->attributes, key);
}

/* -------------------------------------------------------------------------
 * Strict Numeric & Literal Parsers
 * ------------------------------------------------------------------------- */
static bredis_parse_status_t bredis_parse_i64(
    const char *s,
    size_t      len,
    int64_t    *out_val) {
    if (len == 0u) return BREDIS_PARSE_ERR_NUMBER;
    size_t idx = 0u;
    bool neg = false;
    if (s[0] == '-') {
        neg = true;
        idx = 1u;
    } else if (s[0] == '+') {
        idx = 1u;
    }
    if (idx >= len) return BREDIS_PARSE_ERR_NUMBER;

    uint64_t limit = neg ? ((uint64_t)INT64_MAX + 1ULL) : (uint64_t)INT64_MAX;
    uint64_t acc = 0ULL;
    for (; idx < len; ++idx) {
        char c = s[idx];
        if (c < '0' || c > '9') return BREDIS_PARSE_ERR_NUMBER;
        uint64_t d = (uint64_t)(c - '0');
        if (acc > (limit - d) / 10ULL) return BREDIS_PARSE_ERR_OVERFLOW;
        acc = acc * 10ULL + d;
    }
    if (neg) {
        if (acc == (uint64_t)INT64_MAX + 1ULL) {
            *out_val = INT64_MIN;
        } else {
            *out_val = -(int64_t)acc;
        }
    } else {
        *out_val = (int64_t)acc;
    }
    return BREDIS_PARSE_OK;
}

static bredis_parse_status_t bredis_parse_size_nonneg(
    const char *s,
    size_t      len,
    size_t     *out_val) {
    if (len == 0u) return BREDIS_PARSE_ERR_NUMBER;
    size_t acc = 0u;
    for (size_t i = 0u; i < len; ++i) {
        char c = s[i];
        if (c < '0' || c > '9') return BREDIS_PARSE_ERR_NUMBER;
        size_t d = (size_t)(c - '0');
        if (acc > (SIZE_MAX - d) / 10u) return BREDIS_PARSE_ERR_OVERFLOW;
        acc = acc * 10u + d;
    }
    *out_val = acc;
    return BREDIS_PARSE_OK;
}

static bool bredis_ascii_ieq(const char *a, size_t len, const char *lit) {
    if (strlen(lit) != len) return false;
    for (size_t i = 0u; i < len; ++i) {
        char ca = a[i];
        char cb = lit[i];
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + ('a' - 'A'));
        if (ca != cb) return false;
    }
    return true;
}

static bredis_parse_status_t bredis_parse_double_strict(
    const char *s,
    size_t      len,
    double     *out_val) {
    if (len == 0u || len > 128u) return BREDIS_PARSE_ERR_NUMBER;
    if (bredis_ascii_ieq(s, len, "inf") || bredis_ascii_ieq(s, len, "+inf")) {
        *out_val = (double)INFINITY;
        return BREDIS_PARSE_OK;
    }
    if (bredis_ascii_ieq(s, len, "-inf")) {
        *out_val = -(double)INFINITY;
        return BREDIS_PARSE_OK;
    }
    if (bredis_ascii_ieq(s, len, "nan") ||
        bredis_ascii_ieq(s, len, "+nan") ||
        bredis_ascii_ieq(s, len, "-nan")) {
        *out_val = (double)NAN;
        return BREDIS_PARSE_OK;
    }

    /* Validate strict decimal / scientific notation (no spaces, no hex floats) */
    size_t i = 0u;
    if (s[i] == '+' || s[i] == '-') i++;
    size_t int_digits = 0u;
    while (i < len && s[i] >= '0' && s[i] <= '9') {
        int_digits++;
        i++;
    }
    size_t frac_digits = 0u;
    if (i < len && s[i] == '.') {
        i++;
        while (i < len && s[i] >= '0' && s[i] <= '9') {
            frac_digits++;
            i++;
        }
    }
    if (int_digits == 0u && frac_digits == 0u) return BREDIS_PARSE_ERR_NUMBER;
    if (i < len && (s[i] == 'e' || s[i] == 'E')) {
        i++;
        if (i < len && (s[i] == '+' || s[i] == '-')) i++;
        size_t exp_digits = 0u;
        while (i < len && s[i] >= '0' && s[i] <= '9') {
            exp_digits++;
            i++;
        }
        if (exp_digits == 0u) return BREDIS_PARSE_ERR_NUMBER;
    }
    if (i != len) return BREDIS_PARSE_ERR_NUMBER;

    char tmp[132];
    memcpy(tmp, s, len);
    tmp[len] = '\0';
    char *endp = NULL;
    double v = strtod(tmp, &endp);
    if (!endp || (size_t)(endp - tmp) != len) return BREDIS_PARSE_ERR_NUMBER;
    *out_val = v;
    return BREDIS_PARSE_OK;
}

static bool bredis_validate_bignum(const char *s, size_t len) {
    if (len == 0u) return false;
    size_t i = 0u;
    if (s[0] == '+' || s[0] == '-') i++;
    if (i >= len) return false;
    for (; i < len; ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
    }
    return true;
}

/* -------------------------------------------------------------------------
 * Incremental Parser State Machine Internals
 * ------------------------------------------------------------------------- */
enum {
    BREDIS_PSTATE_TYPE = 0,
    BREDIS_PSTATE_LINE,
    BREDIS_PSTATE_LINE_LF,
    BREDIS_PSTATE_LEN_LINE,
    BREDIS_PSTATE_LEN_LINE_LF,
    BREDIS_PSTATE_BULK_DATA,
    BREDIS_PSTATE_BULK_CR,
    BREDIS_PSTATE_BULK_LF,
    BREDIS_PSTATE_STR_CHUNK_SEMI,
    BREDIS_PSTATE_STR_CHUNK_LEN,
    BREDIS_PSTATE_STR_CHUNK_LEN_LF,
    BREDIS_PSTATE_STR_CHUNK_DATA,
    BREDIS_PSTATE_STR_CHUNK_CR,
    BREDIS_PSTATE_STR_CHUNK_LF,
    BREDIS_PSTATE_DOT_CR,
    BREDIS_PSTATE_DOT_LF,
    BREDIS_PSTATE_ERROR
};

static void bredis_frame_cleanup(bredis_parse_frame_t *f, bredis_alloc_t *a) {
    if (f->elements) {
        for (size_t i = 0u; i < f->element_count; ++i) {
            bredis_node_destroy_contents(&f->elements[i], a);
        }
        bredis_mem_free(a, f->elements, f->element_cap * sizeof(bredis_node_t));
        f->elements      = NULL;
        f->element_count = 0u;
        f->element_cap   = 0u;
    }
    if (f->self_attr) {
        bredis_node_free(f->self_attr);
        f->self_attr = NULL;
    }
    if (f->elem_pending_attr) {
        bredis_node_free(f->elem_pending_attr);
        f->elem_pending_attr = NULL;
    }
}

BREDIS_API void bredis_parser_init(
    bredis_parser_t            *p,
    const bredis_parser_opts_t *opts,
    bredis_alloc_t             *alloc) {
    if (!p) return;
    memset(p, 0, sizeof(*p));
    p->alloc = bredis_resolve_alloc(alloc);
    if (opts) {
        p->opts = *opts;
    }
    if (p->opts.max_depth == 0u)          p->opts.max_depth          = BREDIS_DEF_MAX_DEPTH;
    if (p->opts.max_bulk_bytes == 0u)     p->opts.max_bulk_bytes     = BREDIS_DEF_MAX_BULK_BYTES;
    if (p->opts.max_line_bytes == 0u)     p->opts.max_line_bytes     = BREDIS_DEF_MAX_LINE_BYTES;
    if (p->opts.max_array_elements == 0u) p->opts.max_array_elements = BREDIS_DEF_MAX_ARRAY_ELEMENTS;
    p->state      = BREDIS_PSTATE_TYPE;
    p->sticky_err = BREDIS_PARSE_OK;
}

BREDIS_API void bredis_parser_reset(bredis_parser_t *p) {
    if (!p) return;
    bredis_alloc_t *a = bredis_resolve_alloc(p->alloc);
    while (p->stack_len > 0u) {
        p->stack_len--;
        bredis_frame_cleanup(&p->stack[p->stack_len], a);
    }
    if (p->top_pending_attr) {
        bredis_node_free(p->top_pending_attr);
        p->top_pending_attr = NULL;
    }
    if (p->bulk_buf) {
        bredis_mem_free(a, p->bulk_buf, p->bulk_cap);
        p->bulk_buf = NULL;
        p->bulk_cap = 0u;
    }
    p->bulk_len       = 0u;
    p->bulk_expected  = 0u;
    p->bulk_read      = 0u;
    p->chunk_expected = 0u;
    p->chunk_read     = 0u;
    p->line_len       = 0u;
    p->cur_prefix     = '\0';
    p->state          = BREDIS_PSTATE_TYPE;
    p->sticky_err     = BREDIS_PARSE_OK;
}

BREDIS_API void bredis_parser_destroy(bredis_parser_t *p) {
    if (!p) return;
    bredis_alloc_t *a = bredis_resolve_alloc(p->alloc);
    bredis_parser_reset(p);
    if (p->line_buf) {
        bredis_mem_free(a, p->line_buf, p->line_cap);
        p->line_buf = NULL;
        p->line_cap = 0u;
    }
    if (p->stack) {
        bredis_mem_free(a, p->stack, p->stack_cap * sizeof(bredis_parse_frame_t));
        p->stack     = NULL;
        p->stack_cap = 0u;
    }
}

static void bredis_node_init_val(bredis_node_t *n, bredis_type_t type, bredis_alloc_t *a) {
    memset(n, 0, sizeof(*n));
    n->type  = type;
    n->alloc = a;
}

static bool bredis_node_set_copy_str(
    bredis_node_t  *n,
    const char     *src,
    size_t          len,
    bredis_alloc_t *a) {
    char * copy = (char *)bredis_mem_alloc(a, len + 1u);
    if (!copy) return false;
    if (len > 0u) {
        memcpy(copy, src, len);
    }
    copy[len]  = '\0';
    n->str     = copy;
    n->len     = len;
    n->str_cap = len + 1u;
    return true;
}

static bredis_node_t *bredis_take_pending_attr(bredis_parser_t *p) {
    bredis_node_t **slot = (p->stack_len > 0u)
        ? &p->stack[p->stack_len - 1u].elem_pending_attr
        : &p->top_pending_attr;
    bredis_node_t *attr = *slot;
    *slot = NULL;
    return attr;
}

static bredis_type_t bredis_agg_prefix_to_type(char prefix, bool *out_is_kv) {
    *out_is_kv = false;
    switch (prefix) {
        case '*': return BREDIS_TYPE_ARRAY;
        case '~': return BREDIS_TYPE_SET;
        case '>': return BREDIS_TYPE_PUSH;
        case '%': *out_is_kv = true; return BREDIS_TYPE_MAP;
        case '|': *out_is_kv = true; return BREDIS_TYPE_ATTRIBUTE;
        default:  return BREDIS_TYPE_NULL;
    }
}

static bredis_parse_status_t bredis_push_agg_frame(
    bredis_parser_t *p,
    bredis_type_t    type,
    bool             is_streamed,
    bool             is_kv_pairs,
    size_t           expected_children,
    bredis_node_t   *self_attr) {
    if (p->stack_len >= p->opts.max_depth) {
        if (self_attr) bredis_node_free(self_attr);
        return BREDIS_PARSE_ERR_DEPTH_LIMIT;
    }
    if (p->stack_len == p->stack_cap) {
        size_t new_cap = (p->stack_cap == 0u) ? 8u : (p->stack_cap * 2u);
        if (new_cap > p->opts.max_depth) new_cap = p->opts.max_depth;
        bredis_parse_frame_t *ns = (bredis_parse_frame_t *)bredis_mem_alloc(
            p->alloc, new_cap * sizeof(bredis_parse_frame_t));
        if (!ns) {
            if (self_attr) bredis_node_free(self_attr);
            return BREDIS_PARSE_ERR_OOM;
        }
        if (p->stack && p->stack_len > 0u) {
            memcpy(ns, p->stack, p->stack_len * sizeof(bredis_parse_frame_t));
        }
        if (p->stack) {
            bredis_mem_free(p->alloc, p->stack, p->stack_cap * sizeof(bredis_parse_frame_t));
        }
        p->stack     = ns;
        p->stack_cap = new_cap;
    }

    bredis_parse_frame_t *f = &p->stack[p->stack_len];
    memset(f, 0, sizeof(*f));
    f->type              = type;
    f->is_streamed       = is_streamed;
    f->is_kv_pairs       = is_kv_pairs;
    f->expected_children = expected_children;
    f->self_attr         = self_attr;

    if (!is_streamed && expected_children > 0u) {
        size_t init_cap = expected_children < 32u ? expected_children : 32u;
        f->elements = (bredis_node_t *)bredis_mem_alloc(
            p->alloc, init_cap * sizeof(bredis_node_t));
        if (!f->elements) {
            if (f->self_attr) bredis_node_free(f->self_attr);
            f->self_attr = NULL;
            return BREDIS_PARSE_ERR_OOM;
        }
        f->element_cap = init_cap;
    }

    p->stack_len++;
    return BREDIS_PARSE_OK;
}

static bool bredis_frame_append_child(
    bredis_alloc_t       *a,
    bredis_parse_frame_t *f,
    const bredis_node_t  *child) {
    if (f->element_count == f->element_cap) {
        size_t new_cap = (f->element_cap == 0u) ? 8u : (f->element_cap * 2u);
        if (!f->is_streamed && new_cap > f->expected_children) {
            new_cap = f->expected_children;
        }
        if (new_cap <= f->element_count) {
            new_cap = f->element_count + 1u;
        }
        bredis_node_t *ne = (bredis_node_t *)bredis_mem_alloc(
            a, new_cap * sizeof(bredis_node_t));
        if (!ne) return false;
        if (f->elements && f->element_count > 0u) {
            memcpy(ne, f->elements, f->element_count * sizeof(bredis_node_t));
        }
        if (f->elements) {
            bredis_mem_free(a, f->elements, f->element_cap * sizeof(bredis_node_t));
        }
        f->elements    = ne;
        f->element_cap = new_cap;
    }
    f->elements[f->element_count++] = *child;
    return true;
}

static void bredis_frame_to_node(
    bredis_parse_frame_t *f,
    bredis_alloc_t       *a,
    bredis_node_t        *out) {
    bredis_node_init_val(out, f->type, a);
    out->is_streamed   = f->is_streamed;
    out->elements      = f->elements;
    out->element_count = f->element_count;
    out->element_cap   = f->element_cap;
    out->pair_count    = f->is_kv_pairs ? (f->element_count / 2u) : 0u;
    out->attributes    = f->self_attr;
    f->elements        = NULL;
    f->element_count   = 0u;
    f->element_cap     = 0u;
    f->self_attr       = NULL;
}

/*
 * Iteratively delivers `cur` into the enclosing aggregate stack (or produces
 * `*out_root` when a non-attribute top-level node finishes).
 */
static bredis_parse_status_t bredis_parser_emit_node(
    bredis_parser_t *p,
    bredis_node_t    cur,
    bredis_node_t  **out_root) {
    bredis_alloc_t *a = p->alloc;

    for (;;) {
        if (p->stack_len == 0u) {
            if (cur.type == BREDIS_TYPE_ATTRIBUTE) {
                bredis_node_t *attr_box = (bredis_node_t *)bredis_mem_alloc(
                    a, sizeof(bredis_node_t));
                if (!attr_box) {
                    bredis_node_destroy_contents(&cur, a);
                    return BREDIS_PARSE_ERR_OOM;
                }
                *attr_box = cur;
                if (p->top_pending_attr) {
                    bredis_node_free(p->top_pending_attr);
                }
                p->top_pending_attr = attr_box;
                p->state = BREDIS_PSTATE_TYPE;
                return BREDIS_PARSE_OK;
            }
            if (!cur.attributes && p->top_pending_attr) {
                cur.attributes      = p->top_pending_attr;
                p->top_pending_attr = NULL;
            }
            bredis_node_t *root = (bredis_node_t *)bredis_mem_alloc(
                a, sizeof(bredis_node_t));
            if (!root) {
                bredis_node_destroy_contents(&cur, a);
                return BREDIS_PARSE_ERR_OOM;
            }
            *root     = cur;
            *out_root = root;
            p->state  = BREDIS_PSTATE_TYPE;
            return BREDIS_PARSE_OK;
        }

        bredis_parse_frame_t *top = &p->stack[p->stack_len - 1u];
        if (cur.type == BREDIS_TYPE_ATTRIBUTE) {
            bredis_node_t *attr_box = (bredis_node_t *)bredis_mem_alloc(
                a, sizeof(bredis_node_t));
            if (!attr_box) {
                bredis_node_destroy_contents(&cur, a);
                return BREDIS_PARSE_ERR_OOM;
            }
            *attr_box = cur;
            if (top->elem_pending_attr) {
                bredis_node_free(top->elem_pending_attr);
            }
            top->elem_pending_attr = attr_box;
            p->state = BREDIS_PSTATE_TYPE;
            return BREDIS_PARSE_OK;
        }

        if (!cur.attributes && top->elem_pending_attr) {
            cur.attributes         = top->elem_pending_attr;
            top->elem_pending_attr = NULL;
        }
        if (top->is_streamed && top->element_count >= p->opts.max_array_elements * 2u) {
            bredis_node_destroy_contents(&cur, a);
            return BREDIS_PARSE_ERR_SIZE_LIMIT;
        }
        if (!bredis_frame_append_child(a, top, &cur)) {
            bredis_node_destroy_contents(&cur, a);
            return BREDIS_PARSE_ERR_OOM;
        }

        if (!top->is_streamed && top->element_count == top->expected_children) {
            bredis_node_t parent_node;
            bredis_frame_to_node(top, a, &parent_node);
            p->stack_len--;
            cur = parent_node;
            continue;
        }

        p->state = BREDIS_PSTATE_TYPE;
        return BREDIS_PARSE_OK;
    }
}

static bredis_parse_status_t bredis_fail(
    bredis_parser_t      *p,
    bredis_parse_status_t st) {
    p->sticky_err = st;
    p->state      = BREDIS_PSTATE_ERROR;
    return st;
}

BREDIS_API bredis_parse_status_t bredis_parser_feed(
    bredis_parser_t *p,
    const void      *data,
    size_t           len,
    size_t          *out_consumed,
    bredis_node_t  **out_node) {
    if (out_consumed) *out_consumed = 0u;
    if (out_node)     *out_node     = NULL;
    if (!p || !out_consumed || !out_node || (!data && len > 0u)) {
        return BREDIS_PARSE_ERR_INVALID_ARG;
    }
    if (p->state == BREDIS_PSTATE_ERROR) {
        return p->sticky_err != BREDIS_PARSE_OK ? p->sticky_err : BREDIS_PARSE_ERR_PROTOCOL;
    }

    const char     *bytes = (const char *)data;
    size_t          pos   = 0u;
    bredis_alloc_t *a     = p->alloc;

    while (pos < len) {
        switch (p->state) {
            case BREDIS_PSTATE_TYPE: {
                char ch = bytes[pos++];
                p->cur_prefix = ch;
                p->line_len   = 0u;
                switch (ch) {
                    case '+':
                    case '-':
                    case ':':
                    case '_':
                    case ',':
                    case '#':
                    case '(':
                        p->state = BREDIS_PSTATE_LINE;
                        break;
                    case '$':
                    case '!':
                    case '=':
                    case '*':
                    case '~':
                    case '>':
                    case '%':
                    case '|':
                        p->state = BREDIS_PSTATE_LEN_LINE;
                        break;
                    case '.': {
                        if (p->stack_len == 0u) {
                            *out_consumed = pos - 1u;
                            return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                        }
                        bredis_parse_frame_t *top = &p->stack[p->stack_len - 1u];
                        if (!top->is_streamed || top->elem_pending_attr != NULL) {
                            *out_consumed = pos - 1u;
                            return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                        }
                        if (top->is_kv_pairs && (top->element_count % 2u) != 0u) {
                            *out_consumed = pos - 1u;
                            return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                        }
                        p->state = BREDIS_PSTATE_DOT_CR;
                        break;
                    }
                    default:
                        *out_consumed = pos - 1u;
                        return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                break;
            }

            case BREDIS_PSTATE_DOT_CR: {
                char ch = bytes[pos];
                if (ch != '\r') {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                pos++;
                p->state = BREDIS_PSTATE_DOT_LF;
                break;
            }

            case BREDIS_PSTATE_DOT_LF: {
                char ch = bytes[pos];
                if (ch != '\n') {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                pos++;
                bredis_parse_frame_t *top = &p->stack[p->stack_len - 1u];
                bredis_node_t done_agg;
                bredis_frame_to_node(top, a, &done_agg);
                p->stack_len--;

                bredis_node_t *root = NULL;
                bredis_parse_status_t st = bredis_parser_emit_node(p, done_agg, &root);
                if (st != BREDIS_PARSE_OK) {
                    *out_consumed = pos;
                    return bredis_fail(p, st);
                }
                if (root) {
                    *out_consumed = pos;
                    *out_node     = root;
                    return BREDIS_PARSE_OK;
                }
                break;
            }

            case BREDIS_PSTATE_LINE:
            case BREDIS_PSTATE_LEN_LINE:
            case BREDIS_PSTATE_STR_CHUNK_LEN: {
                char ch = bytes[pos];
                if (ch == '\r') {
                    pos++;
                    if (p->state == BREDIS_PSTATE_LINE) {
                        p->state = BREDIS_PSTATE_LINE_LF;
                    } else if (p->state == BREDIS_PSTATE_LEN_LINE) {
                        p->state = BREDIS_PSTATE_LEN_LINE_LF;
                    } else {
                        p->state = BREDIS_PSTATE_STR_CHUNK_LEN_LF;
                    }
                    break;
                }
                if (ch == '\n') {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                if (p->line_len >= p->opts.max_line_bytes) {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_SIZE_LIMIT);
                }
                if (!bredis_buf_reserve(a, &p->line_buf, p->line_len, &p->line_cap, p->line_len + 1u)) {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_OOM);
                }
                p->line_buf[p->line_len++] = ch;
                pos++;
                break;
            }

            case BREDIS_PSTATE_LINE_LF: {
                if (bytes[pos] != '\n') {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                pos++;

                bredis_node_t node;
                bredis_parse_status_t st = BREDIS_PARSE_OK;
                const char *lb = p->line_buf ? p->line_buf : "";
                size_t      ll = p->line_len;

                switch (p->cur_prefix) {
                    case '+':
                        bredis_node_init_val(&node, BREDIS_TYPE_SIMPLE_STRING, a);
                        if (!bredis_node_set_copy_str(&node, lb, ll, a)) st = BREDIS_PARSE_ERR_OOM;
                        break;
                    case '-':
                        bredis_node_init_val(&node, BREDIS_TYPE_SIMPLE_ERROR, a);
                        if (!bredis_node_set_copy_str(&node, lb, ll, a)) st = BREDIS_PARSE_ERR_OOM;
                        break;
                    case ':': {
                        int64_t iv = 0;
                        st = bredis_parse_i64(lb, ll, &iv);
                        if (st == BREDIS_PARSE_OK) {
                            bredis_node_init_val(&node, BREDIS_TYPE_INTEGER, a);
                            node.i64 = iv;
                        }
                        break;
                    }
                    case '_':
                        if (ll != 0u) {
                            st = BREDIS_PARSE_ERR_PROTOCOL;
                        } else {
                            bredis_node_init_val(&node, BREDIS_TYPE_NULL, a);
                        }
                        break;
                    case '#':
                        if (ll != 1u || (lb[0] != 't' && lb[0] != 'f')) {
                            st = BREDIS_PARSE_ERR_NUMBER;
                        } else {
                            bredis_node_init_val(&node, BREDIS_TYPE_BOOLEAN, a);
                            node.boolean = (lb[0] == 't');
                        }
                        break;
                    case ',': {
                        double dv = 0.0;
                        st = bredis_parse_double_strict(lb, ll, &dv);
                        if (st == BREDIS_PARSE_OK) {
                            bredis_node_init_val(&node, BREDIS_TYPE_DOUBLE, a);
                            node.dbl = dv;
                        }
                        break;
                    }
                    case '(':
                        if (!bredis_validate_bignum(lb, ll)) {
                            st = BREDIS_PARSE_ERR_NUMBER;
                        } else {
                            bredis_node_init_val(&node, BREDIS_TYPE_BIG_NUMBER, a);
                            if (!bredis_node_set_copy_str(&node, lb, ll, a)) st = BREDIS_PARSE_ERR_OOM;
                        }
                        break;
                    default:
                        st = BREDIS_PARSE_ERR_PROTOCOL;
                        break;
                }

                if (st != BREDIS_PARSE_OK) {
                    *out_consumed = pos;
                    return bredis_fail(p, st);
                }

                node.attributes = bredis_take_pending_attr(p);
                bredis_node_t *root = NULL;
                st = bredis_parser_emit_node(p, node, &root);
                if (st != BREDIS_PARSE_OK) {
                    *out_consumed = pos;
                    return bredis_fail(p, st);
                }
                if (root) {
                    *out_consumed = pos;
                    *out_node     = root;
                    return BREDIS_PARSE_OK;
                }
                break;
            }

            case BREDIS_PSTATE_LEN_LINE_LF: {
                if (bytes[pos] != '\n') {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                pos++;

                const char *lb = p->line_buf ? p->line_buf : "";
                size_t      ll = p->line_len;
                char        pf = p->cur_prefix;

                /* 1. Streamed string (`$?\r\n`) or streamed aggregate (`*?\r\n`, etc.) */
                if (ll == 1u && lb[0] == '?') {
                    if (pf == '$') {
                        p->bulk_len       = 0u;
                        p->chunk_expected = 0u;
                        p->chunk_read     = 0u;
                        p->state          = BREDIS_PSTATE_STR_CHUNK_SEMI;
                        break;
                    }
                    if (pf == '*' || pf == '~' || pf == '>' || pf == '%' || pf == '|') {
                        bool is_kv = false;
                        bredis_type_t atype = bredis_agg_prefix_to_type(pf, &is_kv);
                        bredis_node_t *sattr = (pf == '|') ? NULL : bredis_take_pending_attr(p);
                        bredis_parse_status_t st = bredis_push_agg_frame(
                            p, atype, true, is_kv, 0u, sattr);
                        if (st != BREDIS_PARSE_OK) {
                            *out_consumed = pos;
                            return bredis_fail(p, st);
                        }
                        p->state = BREDIS_PSTATE_TYPE;
                        break;
                    }
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }

                /* 2. RESP2 legacy Null (`$-1\r\n` or `*-1\r\n`) */
                if (ll == 2u && lb[0] == '-' && lb[1] == '1') {
                    if (pf != '$' && pf != '*') {
                        *out_consumed = pos;
                        return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                    }
                    bredis_node_t nnode;
                    bredis_node_init_val(&nnode, BREDIS_TYPE_NULL, a);
                    nnode.is_resp2_null = true;
                    nnode.attributes    = bredis_take_pending_attr(p);
                    bredis_node_t *root = NULL;
                    bredis_parse_status_t st = bredis_parser_emit_node(p, nnode, &root);
                    if (st != BREDIS_PARSE_OK) {
                        *out_consumed = pos;
                        return bredis_fail(p, st);
                    }
                    if (root) {
                        *out_consumed = pos;
                        *out_node     = root;
                        return BREDIS_PARSE_OK;
                    }
                    break;
                }

                /* 3. Non-negative integer length `N` */
                size_t count = 0u;
                bredis_parse_status_t st = bredis_parse_size_nonneg(lb, ll, &count);
                if (st != BREDIS_PARSE_OK) {
                    *out_consumed = pos;
                    return bredis_fail(p, st);
                }

                if (pf == '$' || pf == '!' || pf == '=') {
                    if (count > p->opts.max_bulk_bytes) {
                        *out_consumed = pos;
                        return bredis_fail(p, BREDIS_PARSE_ERR_SIZE_LIMIT);
                    }
                    if (pf == '=' && count < 4u) {
                        *out_consumed = pos;
                        return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                    }
                    char *bb = (char *)bredis_mem_alloc(a, count + 1u);
                    if (!bb) {
                        *out_consumed = pos;
                        return bredis_fail(p, BREDIS_PARSE_ERR_OOM);
                    }
                    if (p->bulk_buf) {
                        bredis_mem_free(a, p->bulk_buf, p->bulk_cap);
                    }
                    p->bulk_buf      = bb;
                    p->bulk_cap      = count + 1u;
                    p->bulk_len      = count;
                    p->bulk_expected = count;
                    p->bulk_read     = 0u;
                    p->state         = (count == 0u) ? BREDIS_PSTATE_BULK_CR : BREDIS_PSTATE_BULK_DATA;
                    break;
                }

                /* Aggregate (`*`, `~`, `>`, `%`, `|`) */
                if (count > p->opts.max_array_elements) {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_SIZE_LIMIT);
                }
                bool is_kv = false;
                bredis_type_t atype = bredis_agg_prefix_to_type(pf, &is_kv);
                if (is_kv && count > (SIZE_MAX / 2u)) {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_OVERFLOW);
                }
                size_t total_children = is_kv ? (count * 2u) : count;

                if (total_children == 0u) {
                    bredis_node_t empty_agg;
                    bredis_node_init_val(&empty_agg, atype, a);
                    if (atype != BREDIS_TYPE_ATTRIBUTE) {
                        empty_agg.attributes = bredis_take_pending_attr(p);
                    }
                    bredis_node_t *root = NULL;
                    st = bredis_parser_emit_node(p, empty_agg, &root);
                    if (st != BREDIS_PARSE_OK) {
                        *out_consumed = pos;
                        return bredis_fail(p, st);
                    }
                    if (root) {
                        *out_consumed = pos;
                        *out_node     = root;
                        return BREDIS_PARSE_OK;
                    }
                    break;
                }

                bredis_node_t *sattr = (atype == BREDIS_TYPE_ATTRIBUTE)
                    ? NULL
                    : bredis_take_pending_attr(p);
                st = bredis_push_agg_frame(p, atype, false, is_kv, total_children, sattr);
                if (st != BREDIS_PARSE_OK) {
                    *out_consumed = pos;
                    return bredis_fail(p, st);
                }
                p->state = BREDIS_PSTATE_TYPE;
                break;
            }

            case BREDIS_PSTATE_BULK_DATA: {
                size_t rem   = p->bulk_expected - p->bulk_read;
                size_t avail = len - pos;
                size_t take  = (rem < avail) ? rem : avail;
                memcpy(p->bulk_buf + p->bulk_read, bytes + pos, take);
                p->bulk_read += take;
                pos          += take;
                if (p->bulk_read == p->bulk_expected) {
                    p->state = BREDIS_PSTATE_BULK_CR;
                }
                break;
            }

            case BREDIS_PSTATE_BULK_CR: {
                if (bytes[pos] != '\r') {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                pos++;
                p->state = BREDIS_PSTATE_BULK_LF;
                break;
            }

            case BREDIS_PSTATE_BULK_LF: {
                if (bytes[pos] != '\n') {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                pos++;

                bredis_node_t bnode;
                if (p->cur_prefix == '=') {
                    if (p->bulk_len < 4u || p->bulk_buf[3] != ':') {
                        *out_consumed = pos;
                        return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                    }
                    bredis_node_init_val(&bnode, BREDIS_TYPE_VERBATIM_STRING, a);
                    bnode.encoding[0] = p->bulk_buf[0];
                    bnode.encoding[1] = p->bulk_buf[1];
                    bnode.encoding[2] = p->bulk_buf[2];
                    bnode.encoding[3] = '\0';
                    size_t body_len = p->bulk_len - 4u;
                    if (body_len > 0u) {
                        memmove(p->bulk_buf, p->bulk_buf + 4u, body_len);
                    }
                    p->bulk_buf[body_len] = '\0';
                    bnode.str     = p->bulk_buf;
                    bnode.len     = body_len;
                    bnode.str_cap = p->bulk_cap;
                } else {
                    bredis_type_t btype = (p->cur_prefix == '!')
                        ? BREDIS_TYPE_BLOB_ERROR
                        : BREDIS_TYPE_BLOB_STRING;
                    bredis_node_init_val(&bnode, btype, a);
                    p->bulk_buf[p->bulk_len] = '\0';
                    bnode.str     = p->bulk_buf;
                    bnode.len     = p->bulk_len;
                    bnode.str_cap = p->bulk_cap;
                }

                p->bulk_buf      = NULL;
                p->bulk_cap      = 0u;
                p->bulk_len      = 0u;
                p->bulk_expected = 0u;
                p->bulk_read     = 0u;

                bnode.attributes = bredis_take_pending_attr(p);
                bredis_node_t *root = NULL;
                bredis_parse_status_t st = bredis_parser_emit_node(p, bnode, &root);
                if (st != BREDIS_PARSE_OK) {
                    *out_consumed = pos;
                    return bredis_fail(p, st);
                }
                if (root) {
                    *out_consumed = pos;
                    *out_node     = root;
                    return BREDIS_PARSE_OK;
                }
                break;
            }

            case BREDIS_PSTATE_STR_CHUNK_SEMI: {
                if (bytes[pos] != ';') {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                pos++;
                p->line_len = 0u;
                p->state    = BREDIS_PSTATE_STR_CHUNK_LEN;
                break;
            }

            case BREDIS_PSTATE_STR_CHUNK_LEN_LF: {
                if (bytes[pos] != '\n') {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                pos++;

                const char *lb = p->line_buf ? p->line_buf : "";
                size_t chunk_len = 0u;
                bredis_parse_status_t st = bredis_parse_size_nonneg(lb, p->line_len, &chunk_len);
                if (st != BREDIS_PARSE_OK) {
                    *out_consumed = pos;
                    return bredis_fail(p, st);
                }

                if (chunk_len == 0u) {
                    /* `;0\r\n` terminates RESP3 streamed string */
                    if (!bredis_buf_reserve(a, &p->bulk_buf, p->bulk_len, &p->bulk_cap, p->bulk_len + 1u)) {
                        *out_consumed = pos;
                        return bredis_fail(p, BREDIS_PARSE_ERR_OOM);
                    }
                    p->bulk_buf[p->bulk_len] = '\0';

                    bredis_node_t snode;
                    bredis_node_init_val(&snode, BREDIS_TYPE_BLOB_STRING, a);
                    snode.is_streamed = true;
                    snode.str         = p->bulk_buf;
                    snode.len         = p->bulk_len;
                    snode.str_cap     = p->bulk_cap;
                    snode.attributes  = bredis_take_pending_attr(p);

                    p->bulk_buf = NULL;
                    p->bulk_cap = 0u;
                    p->bulk_len = 0u;

                    bredis_node_t *root = NULL;
                    st = bredis_parser_emit_node(p, snode, &root);
                    if (st != BREDIS_PARSE_OK) {
                        *out_consumed = pos;
                        return bredis_fail(p, st);
                    }
                    if (root) {
                        *out_consumed = pos;
                        *out_node     = root;
                        return BREDIS_PARSE_OK;
                    }
                    break;
                }

                if (chunk_len > p->opts.max_bulk_bytes ||
                    p->bulk_len > p->opts.max_bulk_bytes - chunk_len) {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_SIZE_LIMIT);
                }
                if (!bredis_buf_reserve(
                        a, &p->bulk_buf, p->bulk_len, &p->bulk_cap, p->bulk_len + chunk_len + 1u)) {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_OOM);
                }
                p->chunk_expected = chunk_len;
                p->chunk_read     = 0u;
                p->state          = BREDIS_PSTATE_STR_CHUNK_DATA;
                break;
            }

            case BREDIS_PSTATE_STR_CHUNK_DATA: {
                size_t rem   = p->chunk_expected - p->chunk_read;
                size_t avail = len - pos;
                size_t take  = (rem < avail) ? rem : avail;
                memcpy(p->bulk_buf + p->bulk_len, bytes + pos, take);
                p->bulk_len   += take;
                p->chunk_read += take;
                pos           += take;
                if (p->chunk_read == p->chunk_expected) {
                    p->state = BREDIS_PSTATE_STR_CHUNK_CR;
                }
                break;
            }

            case BREDIS_PSTATE_STR_CHUNK_CR: {
                if (bytes[pos] != '\r') {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                pos++;
                p->state = BREDIS_PSTATE_STR_CHUNK_LF;
                break;
            }

            case BREDIS_PSTATE_STR_CHUNK_LF: {
                if (bytes[pos] != '\n') {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                pos++;
                p->state = BREDIS_PSTATE_STR_CHUNK_SEMI;
                break;
            }

            default:
                *out_consumed = pos;
                return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
        }
    }

    *out_consumed = pos;
    return BREDIS_PARSE_NEED_MORE;
}
/* --- End bredis_parser.c --- */

/* --- Begin bredis_session.c --- */
/*
 * bredis_session.c - Pipelined Request Builder, Multiplexer Session & POSIX I/O
 */


#if defined(__unix__) || defined(__APPLE__)
#  include <errno.h>
#  include <fcntl.h>
#  include <sys/socket.h>
#  include <unistd.h>
#endif

/* =========================================================================
 * 1. Pipelined Request Builder (`bredis_request_t`)
 * ========================================================================= */
static size_t bredis_u64_to_dec(uint64_t val, char out[24]) {
    char rev[24];
    size_t n = 0u;
    if (val == 0ULL) {
        out[0] = '0';
        return 1u;
    }
    while (val > 0ULL) {
        rev[n++] = (char)('0' + (val % 10ULL));
        val /= 10ULL;
    }
    for (size_t i = 0u; i < n; ++i) {
        out[i] = rev[n - 1u - i];
    }
    return n;
}

BREDIS_API void bredis_req_init(bredis_request_t *req, bredis_alloc_t *alloc) {
    if (!req) return;
    memset(req, 0, sizeof(*req));
    req->alloc = bredis_resolve_alloc(alloc);
}

BREDIS_API void bredis_req_clear(bredis_request_t *req) {
    if (!req) return;
    req->len       = 0u;
    req->cmd_count = 0u;
}

BREDIS_API void bredis_req_destroy(bredis_request_t *req) {
    if (!req) return;
    bredis_alloc_t *a = bredis_resolve_alloc(req->alloc);
    if (req->buf) {
        bredis_mem_free(a, req->buf, req->cap);
    }
    memset(req, 0, sizeof(*req));
}

BREDIS_API bool bredis_req_push_args(
    bredis_request_t   *req,
    size_t              argc,
    const char *const  *argv,
    const size_t       *arg_lens) {
    if (!req || argc == 0u || !argv) return false;

    char num_buf[24];
    size_t hdr_digits = bredis_u64_to_dec((uint64_t)argc, num_buf);
    size_t needed = 1u + hdr_digits + 2u; /* `*<argc>\r\n` */

    for (size_t i = 0u; i < argc; ++i) {
        size_t alen = 0u;
        if (arg_lens) {
            alen = arg_lens[i];
            if (alen > 0u && !argv[i]) return false;
        } else {
            if (!argv[i]) return false;
            alen = strlen(argv[i]);
        }
        size_t dlen = bredis_u64_to_dec((uint64_t)alen, num_buf);
        size_t part = 1u + dlen + 2u + alen + 2u; /* `$<len>\r\n<bytes>\r\n` */
        if (needed > SIZE_MAX - part) return false;
        needed += part;
    }

    if (req->len > SIZE_MAX - needed) return false;
    bredis_alloc_t *a = bredis_resolve_alloc(req->alloc);
    if (!bredis_buf_reserve(a, &req->buf, req->len, &req->cap, req->len + needed + 1u)) {
        return false;
    }

    char *dst = req->buf + req->len;
    *dst++ = '*';
    hdr_digits = bredis_u64_to_dec((uint64_t)argc, num_buf);
    memcpy(dst, num_buf, hdr_digits);
    dst += hdr_digits;
    *dst++ = '\r';
    *dst++ = '\n';

    for (size_t i = 0u; i < argc; ++i) {
        size_t alen = arg_lens ? arg_lens[i] : strlen(argv[i]);
        *dst++ = '$';
        size_t dlen = bredis_u64_to_dec((uint64_t)alen, num_buf);
        memcpy(dst, num_buf, dlen);
        dst += dlen;
        *dst++ = '\r';
        *dst++ = '\n';
        if (alen > 0u) {
            memcpy(dst, argv[i], alen);
            dst += alen;
        }
        *dst++ = '\r';
        *dst++ = '\n';
    }

    *dst = '\0';
    req->len += needed;
    req->cmd_count++;
    return true;
}

BREDIS_API bool bredis_req_push_strs(
    bredis_request_t   *req,
    size_t              count,
    const char *const  *cstrs) {
    return bredis_req_push_args(req, count, cstrs, NULL);
}

BREDIS_API bool bredis_req_hello3(
    bredis_request_t *req,
    const char       *user,
    const char       *pass,
    const char       *client_name) {
    if (!req) return false;
    const char *argv[7];
    size_t argc = 0u;
    argv[argc++] = "HELLO";
    argv[argc++] = "3";
    if (pass) {
        argv[argc++] = "AUTH";
        argv[argc++] = (user && user[0] != '\0') ? user : "default";
        argv[argc++] = pass;
    }
    if (client_name && client_name[0] != '\0') {
        argv[argc++] = "SETNAME";
        argv[argc++] = client_name;
    }
    return bredis_req_push_strs(req, argc, argv);
}

BREDIS_API bool bredis_req_ping(bredis_request_t *req, const char *opt_msg) {
    if (!req) return false;
    if (opt_msg) {
        const char *argv[2] = { "PING", opt_msg };
        return bredis_req_push_strs(req, 2u, argv);
    }
    const char *argv[1] = { "PING" };
    return bredis_req_push_strs(req, 1u, argv);
}

BREDIS_API bool bredis_req_get(bredis_request_t *req, const char *key) {
    if (!req || !key) return false;
    const char *argv[2] = { "GET", key };
    return bredis_req_push_strs(req, 2u, argv);
}

BREDIS_API bool bredis_req_set(
    bredis_request_t *req,
    const char       *key,
    const void       *val,
    size_t            val_len) {
    if (!req || !key || (!val && val_len > 0u)) return false;
    const char *argv[3] = { "SET", key, (const char *)val };
    size_t lens[3] = { 3u, strlen(key), val_len };
    return bredis_req_push_args(req, 3u, argv, lens);
}

BREDIS_API bool bredis_req_hset(
    bredis_request_t *req,
    const char       *key,
    const char       *field,
    const void       *val,
    size_t            val_len) {
    if (!req || !key || !field || (!val && val_len > 0u)) return false;
    const char *argv[4] = { "HSET", key, field, (const char *)val };
    size_t lens[4] = { 4u, strlen(key), strlen(field), val_len };
    return bredis_req_push_args(req, 4u, argv, lens);
}

BREDIS_API bool bredis_req_subscribe(
    bredis_request_t  *req,
    size_t             channel_count,
    const char *const *channels) {
    if (!req || channel_count == 0u || !channels) return false;
    bredis_alloc_t *a = bredis_resolve_alloc(req->alloc);
    size_t argc = 1u + channel_count;
    const char **argv = (const char **)bredis_mem_alloc(a, argc * sizeof(const char *));
    if (!argv) return false;
    argv[0] = "SUBSCRIBE";
    for (size_t i = 0u; i < channel_count; ++i) {
        if (!channels[i]) {
            bredis_mem_free(a, (void *)argv, argc * sizeof(const char *));
            return false;
        }
        argv[i + 1u] = channels[i];
    }
    bool ok = bredis_req_push_strs(req, argc, argv);
    bredis_mem_free(a, (void *)argv, argc * sizeof(const char *));
    return ok;
}

BREDIS_API const char *bredis_req_data(const bredis_request_t *req) {
    return (req && req->buf) ? req->buf : "";
}

BREDIS_API size_t bredis_req_size(const bredis_request_t *req) {
    return req ? req->len : 0u;
}

BREDIS_API size_t bredis_req_command_count(const bredis_request_t *req) {
    return req ? req->cmd_count : 0u;
}

/* =========================================================================
 * 2. Ring-Buffer Node Queue & Multiplexer Session (`bredis_conn_state_t`)
 * ========================================================================= */
static bool bredis_queue_push(
    bredis_alloc_t      *a,
    bredis_node_queue_t *q,
    bredis_node_t       *node) {
    if (q->count == q->cap) {
        size_t new_cap = (q->cap == 0u) ? 16u : (q->cap * 2u);
        bredis_node_t **ni = (bredis_node_t **)bredis_mem_alloc(
            a, new_cap * sizeof(bredis_node_t *));
        if (!ni) return false;
        for (size_t i = 0u; i < q->count; ++i) {
            ni[i] = q->items[(q->head + i) % q->cap];
        }
        if (q->items) {
            bredis_mem_free(a, q->items, q->cap * sizeof(bredis_node_t *));
        }
        q->items = ni;
        q->head  = 0u;
        q->cap   = new_cap;
    }
    size_t tail = (q->head + q->count) % q->cap;
    q->items[tail] = node;
    q->count++;
    return true;
}

static bredis_node_t *bredis_queue_pop(bredis_node_queue_t *q) {
    if (!q || q->count == 0u) return NULL;
    bredis_node_t *n = q->items[q->head];
    q->head = (q->head + 1u) % q->cap;
    q->count--;
    if (q->count == 0u) {
        q->head = 0u;
    }
    return n;
}

static void bredis_queue_clear(bredis_node_queue_t *q) {
    while (q->count > 0u) {
        bredis_node_t *n = bredis_queue_pop(q);
        bredis_node_free(n);
    }
    q->head = 0u;
}

static void bredis_queue_destroy(bredis_alloc_t *a, bredis_node_queue_t *q) {
    bredis_queue_clear(q);
    if (q->items) {
        bredis_mem_free(a, q->items, q->cap * sizeof(bredis_node_t *));
        q->items = NULL;
        q->cap   = 0u;
    }
}

BREDIS_API void bredis_conn_init(
    bredis_conn_state_t        *conn,
    const bredis_parser_opts_t *opts,
    bredis_alloc_t             *alloc) {
    if (!conn) return;
    memset(conn, 0, sizeof(*conn));
    conn->alloc = bredis_resolve_alloc(alloc);
    bredis_parser_init(&conn->parser, opts, conn->alloc);
}

BREDIS_API void bredis_conn_reset(bredis_conn_state_t *conn) {
    if (!conn) return;
    bredis_parser_reset(&conn->parser);
    conn->tx_offset = 0u;
    conn->tx_len    = 0u;
    conn->in_flight = 0u;
    bredis_queue_clear(&conn->replies);
    bredis_queue_clear(&conn->pushes);
}

BREDIS_API void bredis_conn_destroy(bredis_conn_state_t *conn) {
    if (!conn) return;
    bredis_alloc_t *a = bredis_resolve_alloc(conn->alloc);
    bredis_parser_destroy(&conn->parser);
    bredis_queue_destroy(a, &conn->replies);
    bredis_queue_destroy(a, &conn->pushes);
    if (conn->tx_buf) {
        bredis_mem_free(a, conn->tx_buf, conn->tx_cap);
        conn->tx_buf = NULL;
        conn->tx_cap = 0u;
    }
    memset(conn, 0, sizeof(*conn));
}

BREDIS_API void bredis_conn_set_push_callback(
    bredis_conn_state_t *conn,
    bredis_push_cb_fn    cb,
    void                *user_ctx,
    bool                 also_enqueue) {
    if (!conn) return;
    conn->push_cb                = cb;
    conn->push_cb_ctx            = user_ctx;
    conn->enqueue_pushes_with_cb = also_enqueue;
}

BREDIS_API bool bredis_conn_enqueue_request(
    bredis_conn_state_t    *conn,
    const bredis_request_t *req) {
    if (!conn || !req || req->cmd_count == 0u || req->len == 0u) return false;
    bredis_alloc_t *a = bredis_resolve_alloc(conn->alloc);

    /* Compact already-transmitted prefix if needed */
    if (conn->tx_offset > 0u) {
        size_t rem = conn->tx_len - conn->tx_offset;
        if (rem > 0u) {
            memmove(conn->tx_buf, conn->tx_buf + conn->tx_offset, rem);
        }
        conn->tx_len    = rem;
        conn->tx_offset = 0u;
    }

    if (conn->tx_len > SIZE_MAX - req->len) return false;
    if (conn->in_flight > SIZE_MAX - req->cmd_count) return false;
    if (!bredis_buf_reserve(a, &conn->tx_buf, conn->tx_len, &conn->tx_cap, conn->tx_len + req->len)) {
        return false;
    }
    memcpy(conn->tx_buf + conn->tx_len, req->buf, req->len);
    conn->tx_len    += req->len;
    conn->in_flight += req->cmd_count;
    return true;
}

BREDIS_API const char *bredis_conn_tx_data(const bredis_conn_state_t *conn) {
    if (!conn || !conn->tx_buf || conn->tx_offset >= conn->tx_len) return "";
    return conn->tx_buf + conn->tx_offset;
}

BREDIS_API size_t bredis_conn_tx_size(const bredis_conn_state_t *conn) {
    if (!conn || conn->tx_offset >= conn->tx_len) return 0u;
    return conn->tx_len - conn->tx_offset;
}

BREDIS_API void bredis_conn_tx_consume(bredis_conn_state_t *conn, size_t bytes_sent) {
    if (!conn) return;
    size_t avail = bredis_conn_tx_size(conn);
    if (bytes_sent >= avail) {
        conn->tx_offset = 0u;
        conn->tx_len    = 0u;
    } else {
        conn->tx_offset += bytes_sent;
    }
}

BREDIS_API bredis_parse_status_t bredis_conn_rx_feed(
    bredis_conn_state_t *conn,
    const void          *data,
    size_t               len) {
    if (!conn || (!data && len > 0u)) return BREDIS_PARSE_ERR_INVALID_ARG;
    bredis_alloc_t *a = bredis_resolve_alloc(conn->alloc);
    const char *ptr = (const char *)data;
    size_t rem = len;

    while (rem > 0u) {
        size_t consumed = 0u;
        bredis_node_t *node = NULL;
        bredis_parse_status_t st = bredis_parser_feed(
            &conn->parser, ptr, rem, &consumed, &node);
        ptr += consumed;
        rem -= consumed;

        if (st == BREDIS_PARSE_NEED_MORE) {
            return BREDIS_PARSE_NEED_MORE;
        }
        if (st != BREDIS_PARSE_OK) {
            return st;
        }

        if (node->type == BREDIS_TYPE_PUSH) {
            if (conn->push_cb) {
                conn->push_cb(node, conn->push_cb_ctx);
            }
            if (!conn->push_cb || conn->enqueue_pushes_with_cb) {
                if (!bredis_queue_push(a, &conn->pushes, node)) {
                    bredis_node_free(node);
                    return BREDIS_PARSE_ERR_OOM;
                }
            } else {
                bredis_node_free(node);
            }
        } else {
            if (conn->in_flight == 0u) {
                bredis_node_free(node);
                return BREDIS_PARSE_ERR_PROTOCOL;
            }
            if (!bredis_queue_push(a, &conn->replies, node)) {
                bredis_node_free(node);
                return BREDIS_PARSE_ERR_OOM;
            }
            conn->in_flight--;
        }
    }

    return BREDIS_PARSE_OK;
}

BREDIS_API size_t bredis_conn_in_flight(const bredis_conn_state_t *conn) {
    return conn ? conn->in_flight : 0u;
}

BREDIS_API size_t bredis_conn_reply_count(const bredis_conn_state_t *conn) {
    return conn ? conn->replies.count : 0u;
}

BREDIS_API size_t bredis_conn_push_count(const bredis_conn_state_t *conn) {
    return conn ? conn->pushes.count : 0u;
}

BREDIS_API bredis_node_t *bredis_conn_pop_reply(bredis_conn_state_t *conn) {
    return conn ? bredis_queue_pop(&conn->replies) : NULL;
}

BREDIS_API bredis_node_t *bredis_conn_pop_push(bredis_conn_state_t *conn) {
    return conn ? bredis_queue_pop(&conn->pushes) : NULL;
}

/* =========================================================================
 * 3. Optional POSIX Non-Blocking Loopback / Descriptor Transport Helpers
 * ========================================================================= */
#if defined(__unix__) || defined(__APPLE__)

static bool bredis_set_nonblock_fd(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return false;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

BREDIS_API bool bredis_socketpair_nonblock(int out_fds[2]) {
    if (!out_fds) return false;
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, out_fds) != 0) {
        return false;
    }
    if (!bredis_set_nonblock_fd(out_fds[0]) || !bredis_set_nonblock_fd(out_fds[1])) {
        close(out_fds[0]);
        close(out_fds[1]);
        return false;
    }
    return true;
}

BREDIS_API bredis_parse_status_t bredis_conn_flush_fd(
    bredis_conn_state_t *conn,
    int                  fd,
    size_t              *out_written) {
    if (out_written) *out_written = 0u;
    if (!conn || fd < 0) return BREDIS_PARSE_ERR_INVALID_ARG;

    size_t total = 0u;
    while (bredis_conn_tx_size(conn) > 0u) {
        const char *ptr = bredis_conn_tx_data(conn);
        size_t      rem = bredis_conn_tx_size(conn);
        ssize_t n = write(fd, ptr, rem);
        if (n > 0) {
            bredis_conn_tx_consume(conn, (size_t)n);
            total += (size_t)n;
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            if (out_written) *out_written = total;
            return BREDIS_PARSE_NEED_MORE;
        } else {
            if (out_written) *out_written = total;
            return BREDIS_PARSE_ERR_IO;
        }
    }
    if (out_written) *out_written = total;
    return BREDIS_PARSE_OK;
}

BREDIS_API bredis_parse_status_t bredis_conn_read_fd(
    bredis_conn_state_t *conn,
    int                  fd,
    size_t              *out_read,
    bool                *out_eof) {
    if (out_read) *out_read = 0u;
    if (out_eof)  *out_eof  = false;
    if (!conn || fd < 0) return BREDIS_PARSE_ERR_INVALID_ARG;

    char   buf[4096];
    size_t total = 0u;
    for (;;) {
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n > 0) {
            total += (size_t)n;
            bredis_parse_status_t st = bredis_conn_rx_feed(conn, buf, (size_t)n);
            if (st != BREDIS_PARSE_OK && st != BREDIS_PARSE_NEED_MORE) {
                if (out_read) *out_read = total;
                return st;
            }
        } else if (n == 0) {
            if (out_eof)  *out_eof  = true;
            if (out_read) *out_read = total;
            return BREDIS_PARSE_OK;
        } else if (errno == EINTR) {
            continue;
        } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
            if (out_read) *out_read = total;
            return BREDIS_PARSE_OK;
        } else {
            if (out_read) *out_read = total;
            return BREDIS_PARSE_ERR_IO;
        }
    }
}

#endif /* __unix__ || __APPLE__ */
/* --- End bredis_session.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BREDIS_IMPLEMENTATION_INCLUDED */
#endif /* BREDIS_IMPLEMENTATION */
