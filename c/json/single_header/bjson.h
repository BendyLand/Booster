/*
 * single_header/bjson.h - Single-Header Pure C Boost.JSON Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -lm):
 *     In ONE .c file before including this header:
 *       #define BJSON_IMPLEMENTATION
 *       #include "bjson.h"
 *     In all other files:
 *       #include "bjson.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -lm):
 *       #define BJSON_HEADER_ONLY
 *       #include "bjson.h"
 */
#ifdef BJSON_HEADER_ONLY
#  ifndef BJSON_STATIC
#    define BJSON_STATIC
#  endif
#  ifndef BJSON_IMPLEMENTATION
#    define BJSON_IMPLEMENTATION
#  endif
#endif

/*
 * bjson.h - Pure C Port of Boost.JSON
 *
 * Zero-dependency ISO C11 implementation (sharing only the common
 * `booster_alloc_t` callback struct signature so `c/container` PMR arenas
 * plug directly into `c/json` without cross-header dependencies):
 *   1. Arena / Monotonic Memory Resource (`bjson_arena_t` + `booster_alloc_t`):
 *      Optional caller stack buffer + geometric chunk bump allocation for
 *      near-zero per-node malloc overhead and O(1) bulk reset/teardown.
 *   2. 8-Kind DOM (`bjson_value_t`):
 *      `null`, `bool`, `int64`, `uint64`, `double`, SSO `string` (binary-safe
 *      with length), `array`, and insertion-order-preserving `object` with
 *      open-addressed hash indexing for large objects.
 *   3. Incremental Pull & Push Streaming Parsers:
 *      - `bjson_pull_parser_t`: zero-DOM-allocation chunked event stream.
 *      - `bjson_stream_parser_t`: incremental chunked push DOM builder handling
 *        arbitrary 1-byte / packet splits across strings, `\uXXXX` surrogate
 *        pairs, numbers, literals, and optional comments / trailing commas.
 *   4. Compact & Pretty Streaming Serializer (`bjson_serializer_t`):
 *      Non-recursive pull-buffer serializer producing compact or indented JSON
 *      into arbitrarily small output chunks without pre-allocating a full buffer.
 *   5. RFC 6901 JSON Pointer (`"/a/b/0"`):
 *      `bjson_find_pointer`, `bjson_find_pointer_mut`, and `bjson_set_pointer`
 *      with strict `~1`/`~0` unescaping, array index rules, and `"-"` append.
 */

#ifndef BJSON_H_INCLUDED
#define BJSON_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BJSON_API
#  if defined(BJSON_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BJSON_API static __attribute__((unused))
#    else
#      define BJSON_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BJSON_SHARED_BUILD)
#      define BJSON_API __declspec(dllexport)
#    elif defined(BJSON_SHARED)
#      define BJSON_API __declspec(dllimport)
#    else
#      define BJSON_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BJSON_API __attribute__((visibility("default")))
#  else
#    define BJSON_API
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

typedef booster_alloc_t bjson_alloc_t;

BJSON_API bjson_alloc_t *bjson_default_alloc(void);

/* -------------------------------------------------------------------------
 * Built-in Monotonic Arena (`boost::json::monotonic_resource` equivalent)
 * ------------------------------------------------------------------------- */
typedef struct bjson_arena_chunk bjson_arena_chunk_t;

typedef struct bjson_arena {
    unsigned char       *cur_buf;
    size_t               cur_cap;
    size_t               cur_off;
    unsigned char       *initial_buf;
    size_t               initial_cap;
    size_t               next_chunk_size;
    bjson_arena_chunk_t *chunks;
    bjson_alloc_t       *upstream;
    bjson_alloc_t        as_alloc;
} bjson_arena_t;

BJSON_API void           bjson_arena_init(bjson_arena_t *arena, void *initial_buf, size_t initial_cap, bjson_alloc_t *upstream);
BJSON_API void           bjson_arena_reset(bjson_arena_t *arena); /* Rewinds to initial_buf & frees heap chunks in O(chunks) */
BJSON_API void           bjson_arena_destroy(bjson_arena_t *arena);
BJSON_API bjson_alloc_t *bjson_arena_alloc(bjson_arena_t *arena);

/* -------------------------------------------------------------------------
 * Error Codes & Structured Diagnostics
 * ------------------------------------------------------------------------- */
typedef enum bjson_err_code {
    BJSON_ERR_NONE = 0,
    BJSON_ERR_OOM,
    BJSON_ERR_INVALID_ARG,
    BJSON_ERR_SYNTAX,
    BJSON_ERR_UNEXPECTED_EOF,
    BJSON_ERR_TRAILING_DATA,
    BJSON_ERR_MAX_DEPTH,
    BJSON_ERR_INVALID_UTF8,
    BJSON_ERR_INVALID_ESCAPE,
    BJSON_ERR_NUMBER_OVERFLOW,
    BJSON_ERR_INVALID_NUMBER,
    BJSON_ERR_NONFINITE_NUMBER,
    BJSON_ERR_INVALID_POINTER,
    BJSON_ERR_NOT_FOUND,
    BJSON_ERR_TYPE_MISMATCH,
    BJSON_ERR_INDEX_OUT_OF_RANGE,
    BJSON_ERR_IO
} bjson_err_code_t;

typedef struct bjson_error {
    bjson_err_code_t code;
    size_t           offset;       /* Byte offset in stream where error occurred */
    size_t           line;         /* 1-based line number                        */
    size_t           column;       /* 1-based column number                      */
    char             message[192]; /* Human-readable error message               */
} bjson_error_t;

BJSON_API void        bjson_error_clear(bjson_error_t *err);
BJSON_API const char *bjson_err_code_str(bjson_err_code_t code);

/* =========================================================================
 * 1. 8-Kind Boost.JSON DOM (`bjson_value_t`)
 * ========================================================================= */
typedef enum bjson_kind {
    BJSON_KIND_NULL = 0,
    BJSON_KIND_BOOL,
    BJSON_KIND_INT64,
    BJSON_KIND_UINT64,
    BJSON_KIND_DOUBLE,
    BJSON_KIND_STRING,
    BJSON_KIND_ARRAY,
    BJSON_KIND_OBJECT
} bjson_kind_t;

#define BJSON_SSO_CAP 15u

typedef struct bjson_value  bjson_value_t;
typedef struct bjson_kv     bjson_kv_t;

typedef struct bjson_string {
    size_t len;
    size_t cap; /* 0 when using `sso` inline buffer */
    union {
        char *ptr;
        char  sso[BJSON_SSO_CAP + 1u];
    } data;
} bjson_string_t;

typedef struct bjson_array {
    bjson_value_t *items;
    size_t         size;
    size_t         cap;
} bjson_array_t;

typedef struct bjson_object {
    bjson_kv_t *entries;    /* Insertion-ordered key-value array          */
    size_t      size;
    size_t      cap;
    size_t     *buckets;    /* Open-addressed index table (NULL if < 8)   */
    size_t      bucket_cap; /* Power of 2                                 */
} bjson_object_t;

struct bjson_value {
    bjson_kind_t   kind;
    bjson_alloc_t *alloc;
    union {
        bool           b;
        int64_t        i64;
        uint64_t       u64;
        double         f64;
        bjson_string_t str;
        bjson_array_t  arr;
        bjson_object_t obj;
    } as;
};

struct bjson_kv {
    bjson_string_t key;
    bjson_value_t  val;
};

/* Lifecycle & Value Initializers */
BJSON_API void bjson_value_init(bjson_value_t *v, bjson_alloc_t *alloc); /* Initializes to `null` */
BJSON_API void bjson_value_destroy(bjson_value_t *v);                    /* Safe on arena or heap */
BJSON_API bool bjson_value_copy(bjson_value_t *dst, const bjson_value_t *src, bjson_alloc_t *alloc);
BJSON_API bool bjson_value_equal(const bjson_value_t *a, const bjson_value_t *b);

BJSON_API void bjson_set_null(bjson_value_t *v);
BJSON_API void bjson_set_bool(bjson_value_t *v, bool b);
BJSON_API void bjson_set_int64(bjson_value_t *v, int64_t i);
BJSON_API void bjson_set_uint64(bjson_value_t *v, uint64_t u);
BJSON_API void bjson_set_double(bjson_value_t *v, double d);
BJSON_API bool bjson_set_string(bjson_value_t *v, const char *s);
BJSON_API bool bjson_set_string_n(bjson_value_t *v, const char *s, size_t len);
BJSON_API void bjson_set_array(bjson_value_t *v, size_t initial_cap);
BJSON_API void bjson_set_object(bjson_value_t *v, size_t initial_cap);

/* Type Predicates & Accessors */
static inline bjson_kind_t bjson_kind(const bjson_value_t *v)      { return v ? v->kind : BJSON_KIND_NULL; }
static inline bool         bjson_is_null(const bjson_value_t *v)   { return v && v->kind == BJSON_KIND_NULL; }
static inline bool         bjson_is_bool(const bjson_value_t *v)   { return v && v->kind == BJSON_KIND_BOOL; }
static inline bool         bjson_is_int64(const bjson_value_t *v)  { return v && v->kind == BJSON_KIND_INT64; }
static inline bool         bjson_is_uint64(const bjson_value_t *v) { return v && v->kind == BJSON_KIND_UINT64; }
static inline bool         bjson_is_double(const bjson_value_t *v) { return v && v->kind == BJSON_KIND_DOUBLE; }
static inline bool         bjson_is_number(const bjson_value_t *v) {
    return v && (v->kind == BJSON_KIND_INT64 || v->kind == BJSON_KIND_UINT64 || v->kind == BJSON_KIND_DOUBLE);
}
static inline bool         bjson_is_string(const bjson_value_t *v) { return v && v->kind == BJSON_KIND_STRING; }
static inline bool         bjson_is_array(const bjson_value_t *v)  { return v && v->kind == BJSON_KIND_ARRAY; }
static inline bool         bjson_is_object(const bjson_value_t *v) { return v && v->kind == BJSON_KIND_OBJECT; }

BJSON_API bool        bjson_get_bool(const bjson_value_t *v, bool fallback);
BJSON_API int64_t     bjson_get_int64(const bjson_value_t *v, int64_t fallback);
BJSON_API uint64_t    bjson_get_uint64(const bjson_value_t *v, uint64_t fallback);
BJSON_API double      bjson_get_double(const bjson_value_t *v, double fallback);
BJSON_API bool        bjson_try_to_int64(const bjson_value_t *v, int64_t *out);
BJSON_API bool        bjson_try_to_uint64(const bjson_value_t *v, uint64_t *out);
BJSON_API bool        bjson_try_to_double(const bjson_value_t *v, double *out);
BJSON_API const char *bjson_get_string(const bjson_value_t *v, size_t *out_len);
BJSON_API const char *bjson_str_cstr(const bjson_string_t *s);

/* Array Operations (`BJSON_KIND_ARRAY`) */
BJSON_API size_t               bjson_arr_size(const bjson_value_t *arr);
BJSON_API bool                 bjson_arr_reserve(bjson_value_t *arr, size_t min_cap);
BJSON_API bjson_value_t       *bjson_arr_get_mut(bjson_value_t *arr, size_t idx);
BJSON_API const bjson_value_t *bjson_arr_get(const bjson_value_t *arr, size_t idx);
/* Appends a new `null`-initialized element to `arr` and returns a mutable pointer to populate */
BJSON_API bjson_value_t       *bjson_arr_push_new(bjson_value_t *arr);
BJSON_API bool                 bjson_arr_push_null(bjson_value_t *arr);
BJSON_API bool                 bjson_arr_push_bool(bjson_value_t *arr, bool b);
BJSON_API bool                 bjson_arr_push_int64(bjson_value_t *arr, int64_t i);
BJSON_API bool                 bjson_arr_push_uint64(bjson_value_t *arr, uint64_t u);
BJSON_API bool                 bjson_arr_push_double(bjson_value_t *arr, double d);
BJSON_API bool                 bjson_arr_push_str(bjson_value_t *arr, const char *s);
BJSON_API bool                 bjson_arr_erase(bjson_value_t *arr, size_t idx);

/* Object Operations (`BJSON_KIND_OBJECT`) */
BJSON_API size_t               bjson_obj_size(const bjson_value_t *obj);
BJSON_API bool                 bjson_obj_reserve(bjson_value_t *obj, size_t min_cap);
BJSON_API const bjson_kv_t    *bjson_obj_at(const bjson_value_t *obj, size_t idx);
BJSON_API bjson_value_t       *bjson_obj_get_mut_n(bjson_value_t *obj, const char *key, size_t key_len);
BJSON_API bjson_value_t       *bjson_obj_get_mut(bjson_value_t *obj, const char *key);
BJSON_API const bjson_value_t *bjson_obj_get_n(const bjson_value_t *obj, const char *key, size_t key_len);
BJSON_API const bjson_value_t *bjson_obj_get(const bjson_value_t *obj, const char *key);
BJSON_API bool                 bjson_obj_contains(const bjson_value_t *obj, const char *key);
/* Inserts or returns existing slot for `key` (`insert_or_assign` style mutable slot) */
BJSON_API bjson_value_t       *bjson_obj_set_slot_n(bjson_value_t *obj, const char *key, size_t key_len);
BJSON_API bjson_value_t       *bjson_obj_set_slot(bjson_value_t *obj, const char *key);
BJSON_API bool                 bjson_obj_set_null(bjson_value_t *obj, const char *key);
BJSON_API bool                 bjson_obj_set_bool(bjson_value_t *obj, const char *key, bool b);
BJSON_API bool                 bjson_obj_set_int64(bjson_value_t *obj, const char *key, int64_t i);
BJSON_API bool                 bjson_obj_set_uint64(bjson_value_t *obj, const char *key, uint64_t u);
BJSON_API bool                 bjson_obj_set_double(bjson_value_t *obj, const char *key, double d);
BJSON_API bool                 bjson_obj_set_str(bjson_value_t *obj, const char *key, const char *s);
BJSON_API bool                 bjson_obj_erase(bjson_value_t *obj, const char *key);

/* =========================================================================
 * 2. Incremental Pull & Push `stream_parser` (`Boost.JSON` Streaming Engine)
 * ========================================================================= */
typedef struct bjson_parse_opts {
    size_t max_depth;             /* Default 128 when 0                        */
    bool   allow_comments;        /* Allow C++ line and C block comments       */
    bool   allow_trailing_commas; /* Allow `[1, 2,]` and `{"a": 1,}`           */
    bool   allow_invalid_utf8;    /* Skip strict UTF-8 byte sequence check     */
} bjson_parse_opts_t;

/* --- 2A. Zero-DOM Incremental Pull Event Parser (`bjson_pull_parser_t`) --- */
typedef enum bjson_event_type {
    BJSON_EV_NEED_MORE = 0, /* Current chunk exhausted; feed next chunk or call `finish` */
    BJSON_EV_DONE,          /* Complete root JSON document finished                      */
    BJSON_EV_ERROR,         /* Syntax/validation error (inspect `err`)                   */
    BJSON_EV_OBJECT_BEGIN,
    BJSON_EV_OBJECT_END,
    BJSON_EV_ARRAY_BEGIN,
    BJSON_EV_ARRAY_END,
    BJSON_EV_KEY,
    BJSON_EV_NULL,
    BJSON_EV_BOOL,
    BJSON_EV_INT64,
    BJSON_EV_UINT64,
    BJSON_EV_DOUBLE,
    BJSON_EV_STRING
} bjson_event_type_t;

typedef struct bjson_event {
    bjson_event_type_t type;
    union {
        bool     b;
        int64_t  i64;
        uint64_t u64;
        double   f64;
        struct {
            const char *ptr;
            size_t      len;
        } str; /* Valid until next `bjson_pull_next` or `bjson_pull_destroy` */
    } as;
} bjson_event_t;

typedef struct bjson_pull_parser {
    bjson_parse_opts_t opts;
    bjson_alloc_t     *alloc;
    const char        *chunk;
    size_t             chunk_len;
    size_t             chunk_pos;
    bool               eof_signaled;
    bool               doc_started;
    bool               doc_done;

    /* Explicit container stack: 0 = object, 1 = array */
    uint8_t           *stack_kinds;
    uint8_t           *stack_states;
    size_t             depth;
    size_t             stack_cap;
    uint8_t            root_state;

    /* Incremental token sub-state across chunk boundaries */
    uint8_t            tok_mode;
    uint8_t            tok_sub;
    uint16_t           u_hex_acc;
    uint16_t           u_high_surrogate;
    uint8_t            u_hex_digits;
    uint8_t            utf8_need;
    uint8_t            utf8_seen;
    uint8_t            utf8_first;
    uint32_t           utf8_cp;

    char              *scratch;
    size_t             scratch_len;
    size_t             scratch_cap;

    size_t             total_offset;
    size_t             line;
    size_t             column;
} bjson_pull_parser_t;

BJSON_API bool               bjson_pull_init(bjson_pull_parser_t *pp, const bjson_parse_opts_t *opts, bjson_alloc_t *alloc);
BJSON_API void               bjson_pull_reset(bjson_pull_parser_t *pp);
BJSON_API void               bjson_pull_destroy(bjson_pull_parser_t *pp);
BJSON_API void               bjson_pull_feed(bjson_pull_parser_t *pp, const char *data, size_t len);
BJSON_API void               bjson_pull_set_eof(bjson_pull_parser_t *pp);
BJSON_API bjson_event_type_t bjson_pull_next(bjson_pull_parser_t *pp, bjson_event_t *out_ev, bjson_error_t *err);

/* --- 2B. Incremental Push DOM `stream_parser` (`bjson_stream_parser_t`) --- */
typedef struct bjson_stream_parser {
    bjson_pull_parser_t pull;
    bjson_alloc_t      *dom_alloc;
    bjson_value_t       root;
    bjson_value_t     **dom_stack;
    size_t              dom_depth;
    size_t              dom_cap;
    bjson_string_t      pending_key;
    bool                has_pending_key;
    bool                has_root;
} bjson_stream_parser_t;

BJSON_API bool   bjson_stream_parser_init(
    bjson_stream_parser_t    *sp,
    const bjson_parse_opts_t *opts,
    bjson_alloc_t            *dom_alloc,
    bjson_alloc_t            *parser_alloc);
BJSON_API void   bjson_stream_parser_reset(bjson_stream_parser_t *sp, bjson_alloc_t *new_dom_alloc);
BJSON_API void   bjson_stream_parser_destroy(bjson_stream_parser_t *sp);

/* Push a chunk of bytes; returns bytes consumed (stops at end of root value if trailing bytes remain) */
BJSON_API size_t bjson_stream_parser_write_some(
    bjson_stream_parser_t *sp,
    const char            *data,
    size_t                 len,
    bjson_error_t         *err);

/* Push an entire chunk (errors with `BJSON_ERR_TRAILING_DATA` if non-whitespace follows root value) */
BJSON_API bool   bjson_stream_parser_write(
    bjson_stream_parser_t *sp,
    const char            *data,
    size_t                 len,
    bjson_error_t         *err);

/* Signal end of input stream and finalize root value */
BJSON_API bool   bjson_stream_parser_finish(bjson_stream_parser_t *sp, bjson_error_t *err);
BJSON_API bool   bjson_stream_parser_done(const bjson_stream_parser_t *sp);
/* Transfers ownership of parsed `bjson_value_t` to `out_val` and resets `sp` */
BJSON_API bool   bjson_stream_parser_release(bjson_stream_parser_t *sp, bjson_value_t *out_val);

/* One-shot DOM parse helpers */
BJSON_API bool   bjson_parse_n(
    const char               *json,
    size_t                    len,
    const bjson_parse_opts_t *opts,
    bjson_alloc_t            *dom_alloc,
    bjson_value_t            *out_val,
    bjson_error_t            *err);

BJSON_API bool   bjson_parse(
    const char               *json_cstr,
    const bjson_parse_opts_t *opts,
    bjson_alloc_t            *dom_alloc,
    bjson_value_t            *out_val,
    bjson_error_t            *err);

BJSON_API bool   bjson_parse_file(
    const char               *filepath,
    const bjson_parse_opts_t *opts,
    bjson_alloc_t            *dom_alloc,
    bjson_value_t            *out_val,
    bjson_error_t            *err);

/* =========================================================================
 * 3. Compact & Pretty Streaming Serializer (`bjson_serializer_t`)
 * ========================================================================= */
typedef struct bjson_ser_opts {
    bool   pretty;       /* false = compact, true = multi-line indented */
    size_t indent_width; /* Spaces per indent level (default 2 when 0)  */
    char   indent_char;  /* Default `' '` when `'\0'`                   */
} bjson_ser_opts_t;

typedef struct bjson_ser_frame {
    const bjson_value_t *val;
    size_t               index;
    uint8_t              stage;
} bjson_ser_frame_t;

typedef struct bjson_serializer {
    bjson_ser_opts_t   opts;
    bjson_alloc_t     *alloc;
    bjson_ser_frame_t *stack;
    size_t             depth;
    size_t             stack_cap;
    char               token_buf[128];
    size_t             token_len;
    size_t             token_pos;
    size_t             pending_indent;
    const char        *str_ptr;
    size_t             str_len;
    size_t             str_pos;
    bool               in_string;
    bool               finished;
    bool               failed;
    bjson_error_t      err;
} bjson_serializer_t;

BJSON_API bool bjson_serializer_init(
    bjson_serializer_t     *ser,
    const bjson_value_t    *root,
    const bjson_ser_opts_t *opts,
    bjson_alloc_t          *alloc);
BJSON_API bool bjson_serializer_reset(bjson_serializer_t *ser, const bjson_value_t *root);
BJSON_API void bjson_serializer_destroy(bjson_serializer_t *ser);
BJSON_API bool bjson_serializer_done(const bjson_serializer_t *ser);

/* Pull up to `out_cap` bytes of serialized JSON into `out_buf` */
BJSON_API bool bjson_serializer_read(
    bjson_serializer_t *ser,
    char               *out_buf,
    size_t              out_cap,
    size_t             *out_written,
    bjson_error_t      *err);

/* Convenience full-string & `FILE *` serializers (caller frees returned string via `alloc`) */
BJSON_API char *bjson_serialize(
    const bjson_value_t    *root,
    const bjson_ser_opts_t *opts,
    bjson_alloc_t          *alloc,
    size_t                 *out_len,
    bjson_error_t          *err);

BJSON_API bool  bjson_serialize_fp(
    const bjson_value_t    *root,
    const bjson_ser_opts_t *opts,
    FILE                   *fp,
    bjson_error_t          *err);

/* =========================================================================
 * 4. RFC 6901 JSON Pointer (`"/a/b/0"`)
 * ========================================================================= */
BJSON_API const bjson_value_t *bjson_find_pointer(
    const bjson_value_t *root,
    const char          *pointer,
    bjson_error_t       *err);

BJSON_API bjson_value_t *bjson_find_pointer_mut(
    bjson_value_t *root,
    const char    *pointer,
    bjson_error_t *err);

/* Sets/creates target at RFC 6901 `pointer` (auto-vivifying intermediate objects/arrays & `"-"` append) */
BJSON_API bjson_value_t *bjson_set_pointer(
    bjson_value_t *root,
    const char    *pointer,
    bjson_error_t *err);

#ifdef __cplusplus
}
#endif

#endif /* BJSON_H_INCLUDED */

#ifdef BJSON_IMPLEMENTATION
#ifndef BJSON_IMPLEMENTATION_INCLUDED
#define BJSON_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BJSON_AMALGAMATED 1

/* --- Begin bjson_internal.h --- */
/*
 * bjson_internal.h - Internal helpers for pure C11 Boost.JSON port
 */

#ifndef BJSON_INTERNAL_H_INCLUDED
#define BJSON_INTERNAL_H_INCLUDED

#include <ctype.h>
#include <errno.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#ifndef BJSON_INTERNAL
#  if defined(BJSON_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BJSON_INTERNAL static __attribute__((unused))
#    else
#      define BJSON_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BJSON_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BJSON_INTERNAL
#  endif
#endif

#define BJSON_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)
#define BJSON_OBJ_HASH_THRESHOLD 8u
#define BJSON_BUCKET_EMPTY       SIZE_MAX

static inline bjson_alloc_t *bj_resolve_alloc(bjson_alloc_t *a) {
    return a ? a : bjson_default_alloc();
}

static inline void *bj_alloc(bjson_alloc_t *a, size_t bytes, size_t align) {
    if (bytes == 0) bytes = 1u;
    if (align == 0) align = BJSON_DEFAULT_ALIGN;
    return a->alloc_fn(bytes, align, a->ctx);
}

static inline void bj_free(bjson_alloc_t *a, void *ptr, size_t bytes, size_t align) {
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    if (align == 0) align = BJSON_DEFAULT_ALIGN;
    a->free_fn(ptr, bytes, align, a->ctx);
}

/* Fast 64-bit FNV-1a + SplitMix64 avalanche for object key hash indexing */
static inline uint64_t bj_hash_str(const char *s, size_t len) {
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < len; ++i) {
        h ^= (uint8_t)s[i];
        h *= 1099511628211ULL;
    }
    h ^= h >> 30u;
    h *= 0xbf58476d1ce4e5b9ULL;
    h ^= h >> 27u;
    h *= 0x94d049bb133111ebULL;
    h ^= h >> 31u;
    return h;
}

/* Internal string helpers (`bjson_string_t`) */
BJSON_INTERNAL bool bjson_priv_str_init_n(bjson_alloc_t *a, bjson_string_t *s, const char *src, size_t len);
BJSON_INTERNAL void bjson_priv_str_destroy(bjson_alloc_t *a, bjson_string_t *s);

/* Internal error formatter */
BJSON_INTERNAL void bjson_priv_set_error(
    bjson_error_t   *err,
    bjson_err_code_t code,
    size_t           offset,
    size_t           line,
    size_t           col,
    const char      *fmt,
    ...);

#endif /* BJSON_INTERNAL_H_INCLUDED */
/* --- End bjson_internal.h --- */

/* --- Begin bjson_dom.c --- */
/*
 * bjson_dom.c - Monotonic arena, diagnostics, and 8-kind Boost.JSON DOM
 */


/* -------------------------------------------------------------------------
 * Default Allocator (`booster_alloc_t` compatible)
 * ------------------------------------------------------------------------- */
static void *bj_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0) bytes = 1u;
    if (align <= 16u) {
        return malloc(bytes);
    }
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

static void bj_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) return;
    if (align <= 16u) {
        free(ptr);
    } else {
        free(((void **)ptr)[-1]);
    }
}

static bjson_alloc_t g_bjson_default_alloc = { bj_default_alloc_fn, bj_default_free_fn, NULL };

BJSON_API bjson_alloc_t *bjson_default_alloc(void) {
    return &g_bjson_default_alloc;
}

/* -------------------------------------------------------------------------
 * Built-in Monotonic Arena (`boost::json::monotonic_resource`)
 * ------------------------------------------------------------------------- */
struct bjson_arena_chunk {
    struct bjson_arena_chunk *next;
    size_t                    total_bytes;
};

static void *bj_arena_alloc_cb(size_t bytes, size_t align, void *ctx) {
    bjson_arena_t *ar = (bjson_arena_t *)ctx;
    if (bytes == 0) bytes = 1u;
    if (align < BJSON_DEFAULT_ALIGN) align = BJSON_DEFAULT_ALIGN;
    if ((align & (align - 1u)) != 0) {
        size_t p = BJSON_DEFAULT_ALIGN;
        while (p < align) p <<= 1u;
        align = p;
    }

    if (ar->cur_buf) {
        uintptr_t base = (uintptr_t)(ar->cur_buf + ar->cur_off);
        uintptr_t aligned = (base + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
        size_t pad = (size_t)(aligned - base);
        if (pad <= ar->cur_cap - ar->cur_off && bytes <= ar->cur_cap - ar->cur_off - pad) {
            ar->cur_off += pad + bytes;
            return (void *)aligned;
        }
    }

    /* Allocate new geometric chunk from upstream */
    size_t hdr_size = (sizeof(bjson_arena_chunk_t) + align - 1u) & ~(align - 1u);
    size_t payload = ar->next_chunk_size;
    if (payload < bytes + align) payload = bytes + align;
    size_t total = hdr_size + payload;

    bjson_arena_chunk_t *ch = (bjson_arena_chunk_t *)bj_alloc(ar->upstream, total, align);
    if (!ch) return NULL;
    ch->next = ar->chunks;
    ch->total_bytes = total;
    ar->chunks = ch;

    ar->cur_buf = (unsigned char *)ch + hdr_size;
    ar->cur_cap = payload;
    uintptr_t base = (uintptr_t)ar->cur_buf;
    uintptr_t aligned = (base + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    size_t pad = (size_t)(aligned - base);
    ar->cur_off = pad + bytes;

    if (ar->next_chunk_size < (1u << 20)) {
        ar->next_chunk_size *= 2u;
    }
    return (void *)aligned;
}

static void bj_arena_free_cb(void *ptr, size_t bytes, size_t align, void *ctx) {
    /* Monotonic resource: individual frees are O(1) no-ops! */
    (void)ptr;
    (void)bytes;
    (void)align;
    (void)ctx;
}

BJSON_API void bjson_arena_init(
    bjson_arena_t *arena,
    void          *initial_buf,
    size_t         initial_cap,
    bjson_alloc_t *upstream)
{
    if (!arena) return;
    arena->initial_buf     = (unsigned char *)initial_buf;
    arena->initial_cap     = initial_buf ? initial_cap : 0;
    arena->cur_buf         = arena->initial_buf;
    arena->cur_cap         = arena->initial_cap;
    arena->cur_off         = 0;
    arena->next_chunk_size = (arena->initial_cap >= 1024u) ? (arena->initial_cap * 2u) : 4096u;
    arena->chunks          = NULL;
    arena->upstream        = bj_resolve_alloc(upstream);
    arena->as_alloc.alloc_fn = bj_arena_alloc_cb;
    arena->as_alloc.free_fn  = bj_arena_free_cb;
    arena->as_alloc.ctx      = arena;
}

BJSON_API void bjson_arena_reset(bjson_arena_t *arena) {
    if (!arena) return;
    bjson_arena_chunk_t *ch = arena->chunks;
    while (ch) {
        bjson_arena_chunk_t *next = ch->next;
        bj_free(arena->upstream, ch, ch->total_bytes, BJSON_DEFAULT_ALIGN);
        ch = next;
    }
    arena->chunks          = NULL;
    arena->cur_buf         = arena->initial_buf;
    arena->cur_cap         = arena->initial_cap;
    arena->cur_off         = 0;
    arena->next_chunk_size = (arena->initial_cap >= 1024u) ? (arena->initial_cap * 2u) : 4096u;
}

BJSON_API void bjson_arena_destroy(bjson_arena_t *arena) {
    bjson_arena_reset(arena);
}

BJSON_API bjson_alloc_t *bjson_arena_alloc(bjson_arena_t *arena) {
    return arena ? &arena->as_alloc : bjson_default_alloc();
}

/* -------------------------------------------------------------------------
 * Diagnostics
 * ------------------------------------------------------------------------- */
BJSON_API void bjson_error_clear(bjson_error_t *err) {
    if (!err) return;
    err->code       = BJSON_ERR_NONE;
    err->offset     = 0;
    err->line       = 0;
    err->column     = 0;
    err->message[0] = '\0';
}

BJSON_API const char *bjson_err_code_str(bjson_err_code_t code) {
    switch (code) {
        case BJSON_ERR_NONE:               return "none";
        case BJSON_ERR_OOM:                return "out of memory";
        case BJSON_ERR_INVALID_ARG:        return "invalid argument";
        case BJSON_ERR_SYNTAX:             return "JSON syntax error";
        case BJSON_ERR_UNEXPECTED_EOF:     return "unexpected end of JSON input";
        case BJSON_ERR_TRAILING_DATA:      return "trailing data after root JSON value";
        case BJSON_ERR_MAX_DEPTH:          return "maximum nesting depth exceeded";
        case BJSON_ERR_INVALID_UTF8:       return "invalid UTF-8 byte sequence";
        case BJSON_ERR_INVALID_ESCAPE:     return "invalid string escape sequence";
        case BJSON_ERR_NUMBER_OVERFLOW:    return "numeric literal overflow";
        case BJSON_ERR_INVALID_NUMBER:     return "malformed numeric literal";
        case BJSON_ERR_NONFINITE_NUMBER:   return "NaN or Infinity is not valid RFC 8259 JSON";
        case BJSON_ERR_INVALID_POINTER:    return "invalid RFC 6901 JSON Pointer syntax";
        case BJSON_ERR_NOT_FOUND:          return "target not found";
        case BJSON_ERR_TYPE_MISMATCH:      return "JSON type mismatch";
        case BJSON_ERR_INDEX_OUT_OF_RANGE: return "array index out of range";
        case BJSON_ERR_IO:                 return "I/O error";
        default:                           return "error";
    }
}

BJSON_INTERNAL void bjson_priv_set_error(
    bjson_error_t   *err,
    bjson_err_code_t code,
    size_t           offset,
    size_t           line,
    size_t           col,
    const char      *fmt,
    ...)
{
    if (!err) return;
    err->code   = code;
    err->offset = offset;
    err->line   = line;
    err->column = col;
    if (fmt) {
        va_list ap;
        va_start(ap, fmt);
        (void)vsnprintf(err->message, sizeof(err->message), fmt, ap);
        va_end(ap);
    } else {
        err->message[0] = '\0';
    }
}

/* -------------------------------------------------------------------------
 * SSO String (`bjson_string_t`)
 * ------------------------------------------------------------------------- */
BJSON_INTERNAL bool bjson_priv_str_init_n(bjson_alloc_t *a, bjson_string_t *s, const char *src, size_t len) {
    s->len = len;
    if (len <= BJSON_SSO_CAP) {
        s->cap = 0;
        if (len > 0 && src) memcpy(s->data.sso, src, len);
        s->data.sso[len] = '\0';
        return true;
    }
    size_t alloc_bytes = len + 1u;
    char *p = (char *)bj_alloc(a, alloc_bytes, 1u);
    if (!p) {
        s->len = 0;
        s->cap = 0;
        s->data.sso[0] = '\0';
        return false;
    }
    if (src) memcpy(p, src, len);
    p[len] = '\0';
    s->cap = alloc_bytes;
    s->data.ptr = p;
    return true;
}

BJSON_INTERNAL void bjson_priv_str_destroy(bjson_alloc_t *a, bjson_string_t *s) {
    if (s->cap > 0 && s->data.ptr) {
        bj_free(a, s->data.ptr, s->cap, 1u);
    }
    s->len = 0;
    s->cap = 0;
    s->data.sso[0] = '\0';
}

BJSON_API const char *bjson_str_cstr(const bjson_string_t *s) {
    if (!s) return "";
    return (s->cap == 0) ? s->data.sso : s->data.ptr;
}

/* -------------------------------------------------------------------------
 * Value Lifecycle, Equality, Copy, & Numeric Conversions
 * ------------------------------------------------------------------------- */
static void bj_value_clear_payload(bjson_value_t *v) {
    bjson_alloc_t *a = bj_resolve_alloc(v->alloc);
    if (v->kind == BJSON_KIND_STRING) {
        bjson_priv_str_destroy(a, &v->as.str);
    } else if (v->kind == BJSON_KIND_ARRAY) {
        for (size_t i = 0; i < v->as.arr.size; ++i) {
            bjson_value_destroy(&v->as.arr.items[i]);
        }
        if (v->as.arr.items) {
            bj_free(a, v->as.arr.items, v->as.arr.cap * sizeof(bjson_value_t), BJSON_DEFAULT_ALIGN);
        }
        v->as.arr.items = NULL;
        v->as.arr.size  = 0;
        v->as.arr.cap   = 0;
    } else if (v->kind == BJSON_KIND_OBJECT) {
        for (size_t i = 0; i < v->as.obj.size; ++i) {
            bjson_priv_str_destroy(a, &v->as.obj.entries[i].key);
            bjson_value_destroy(&v->as.obj.entries[i].val);
        }
        if (v->as.obj.entries) {
            bj_free(a, v->as.obj.entries, v->as.obj.cap * sizeof(bjson_kv_t), BJSON_DEFAULT_ALIGN);
        }
        if (v->as.obj.buckets) {
            bj_free(a, v->as.obj.buckets, v->as.obj.bucket_cap * sizeof(size_t), BJSON_DEFAULT_ALIGN);
        }
        v->as.obj.entries    = NULL;
        v->as.obj.size       = 0;
        v->as.obj.cap        = 0;
        v->as.obj.buckets    = NULL;
        v->as.obj.bucket_cap = 0;
    }
    v->kind = BJSON_KIND_NULL;
}

BJSON_API void bjson_value_init(bjson_value_t *v, bjson_alloc_t *alloc) {
    if (!v) return;
    memset(v, 0, sizeof(*v));
    v->kind  = BJSON_KIND_NULL;
    v->alloc = bj_resolve_alloc(alloc);
}

BJSON_API void bjson_value_destroy(bjson_value_t *v) {
    if (!v) return;
    bj_value_clear_payload(v);
}

BJSON_API void bjson_set_null(bjson_value_t *v) {
    if (!v) return;
    v->alloc = bj_resolve_alloc(v->alloc);
    bj_value_clear_payload(v);
    v->kind = BJSON_KIND_NULL;
}

BJSON_API void bjson_set_bool(bjson_value_t *v, bool b) {
    if (!v) return;
    v->alloc = bj_resolve_alloc(v->alloc);
    bj_value_clear_payload(v);
    v->kind = BJSON_KIND_BOOL;
    v->as.b = b;
}

BJSON_API void bjson_set_int64(bjson_value_t *v, int64_t i) {
    if (!v) return;
    v->alloc = bj_resolve_alloc(v->alloc);
    bj_value_clear_payload(v);
    v->kind   = BJSON_KIND_INT64;
    v->as.i64 = i;
}

BJSON_API void bjson_set_uint64(bjson_value_t *v, uint64_t u) {
    if (!v) return;
    v->alloc = bj_resolve_alloc(v->alloc);
    bj_value_clear_payload(v);
    v->kind   = BJSON_KIND_UINT64;
    v->as.u64 = u;
}

BJSON_API void bjson_set_double(bjson_value_t *v, double d) {
    if (!v) return;
    v->alloc = bj_resolve_alloc(v->alloc);
    bj_value_clear_payload(v);
    v->kind   = BJSON_KIND_DOUBLE;
    v->as.f64 = d;
}

BJSON_API bool bjson_set_string_n(bjson_value_t *v, const char *s, size_t len) {
    if (!v || (len > 0 && !s)) return false;
    v->alloc = bj_resolve_alloc(v->alloc);
    bjson_string_t tmp;
    if (!bjson_priv_str_init_n(v->alloc, &tmp, s, len)) return false;
    bj_value_clear_payload(v);
    v->kind   = BJSON_KIND_STRING;
    v->as.str = tmp;
    return true;
}

BJSON_API bool bjson_set_string(bjson_value_t *v, const char *s) {
    return bjson_set_string_n(v, s ? s : "", s ? strlen(s) : 0);
}

BJSON_API void bjson_set_array(bjson_value_t *v, size_t initial_cap) {
    if (!v) return;
    v->alloc = bj_resolve_alloc(v->alloc);
    bj_value_clear_payload(v);
    v->kind = BJSON_KIND_ARRAY;
    memset(&v->as.arr, 0, sizeof(v->as.arr));
    if (initial_cap > 0) {
        (void)bjson_arr_reserve(v, initial_cap);
    }
}

BJSON_API void bjson_set_object(bjson_value_t *v, size_t initial_cap) {
    if (!v) return;
    v->alloc = bj_resolve_alloc(v->alloc);
    bj_value_clear_payload(v);
    v->kind = BJSON_KIND_OBJECT;
    memset(&v->as.obj, 0, sizeof(v->as.obj));
    if (initial_cap > 0) {
        (void)bjson_obj_reserve(v, initial_cap);
    }
}

BJSON_API bool bjson_value_copy(bjson_value_t *dst, const bjson_value_t *src, bjson_alloc_t *alloc) {
    if (!dst || !src) return false;
    bjson_alloc_t *a = bj_resolve_alloc(alloc ? alloc : src->alloc);
    bjson_value_init(dst, a);

    switch (src->kind) {
        case BJSON_KIND_NULL:
            return true;
        case BJSON_KIND_BOOL:
            bjson_set_bool(dst, src->as.b);
            return true;
        case BJSON_KIND_INT64:
            bjson_set_int64(dst, src->as.i64);
            return true;
        case BJSON_KIND_UINT64:
            bjson_set_uint64(dst, src->as.u64);
            return true;
        case BJSON_KIND_DOUBLE:
            bjson_set_double(dst, src->as.f64);
            return true;
        case BJSON_KIND_STRING:
            return bjson_set_string_n(dst, bjson_str_cstr(&src->as.str), src->as.str.len);
        case BJSON_KIND_ARRAY: {
            bjson_set_array(dst, src->as.arr.size);
            if (src->as.arr.size > 0 && dst->as.arr.cap < src->as.arr.size) return false;
            for (size_t i = 0; i < src->as.arr.size; ++i) {
                bjson_value_t *el = bjson_arr_push_new(dst);
                if (!el || !bjson_value_copy(el, &src->as.arr.items[i], a)) {
                    bjson_value_destroy(dst);
                    return false;
                }
            }
            return true;
        }
        case BJSON_KIND_OBJECT: {
            bjson_set_object(dst, src->as.obj.size);
            if (src->as.obj.size > 0 && dst->as.obj.cap < src->as.obj.size) return false;
            for (size_t i = 0; i < src->as.obj.size; ++i) {
                const bjson_kv_t *kv = &src->as.obj.entries[i];
                bjson_value_t *slot = bjson_obj_set_slot_n(dst, bjson_str_cstr(&kv->key), kv->key.len);
                if (!slot || !bjson_value_copy(slot, &kv->val, a)) {
                    bjson_value_destroy(dst);
                    return false;
                }
            }
            return true;
        }
    }
    return false;
}

BJSON_API bool bjson_value_equal(const bjson_value_t *a, const bjson_value_t *b) {
    if (a == b) return true;
    if (!a || !b) return false;

    /* Exact Boost.JSON cross-integer equality: int64(x) == uint64(x) when non-negative */
    if (a->kind == BJSON_KIND_INT64 && b->kind == BJSON_KIND_UINT64) {
        return a->as.i64 >= 0 && (uint64_t)a->as.i64 == b->as.u64;
    }
    if (a->kind == BJSON_KIND_UINT64 && b->kind == BJSON_KIND_INT64) {
        return b->as.i64 >= 0 && a->as.u64 == (uint64_t)b->as.i64;
    }
    if (a->kind != b->kind) return false;

    switch (a->kind) {
        case BJSON_KIND_NULL:
            return true;
        case BJSON_KIND_BOOL:
            return a->as.b == b->as.b;
        case BJSON_KIND_INT64:
            return a->as.i64 == b->as.i64;
        case BJSON_KIND_UINT64:
            return a->as.u64 == b->as.u64;
        case BJSON_KIND_DOUBLE:
            return a->as.f64 == b->as.f64;
        case BJSON_KIND_STRING:
            return a->as.str.len == b->as.str.len &&
                   (a->as.str.len == 0 ||
                    memcmp(bjson_str_cstr(&a->as.str), bjson_str_cstr(&b->as.str), a->as.str.len) == 0);
        case BJSON_KIND_ARRAY:
            if (a->as.arr.size != b->as.arr.size) return false;
            for (size_t i = 0; i < a->as.arr.size; ++i) {
                if (!bjson_value_equal(&a->as.arr.items[i], &b->as.arr.items[i])) return false;
            }
            return true;
        case BJSON_KIND_OBJECT:
            if (a->as.obj.size != b->as.obj.size) return false;
            for (size_t i = 0; i < a->as.obj.size; ++i) {
                const bjson_kv_t *kv = &a->as.obj.entries[i];
                const bjson_value_t *bv = bjson_obj_get_n(b, bjson_str_cstr(&kv->key), kv->key.len);
                if (!bv || !bjson_value_equal(&kv->val, bv)) return false;
            }
            return true;
    }
    return false;
}

/* Typed Getters & Lossless `value_to<number>` Conversions */
BJSON_API bool bjson_get_bool(const bjson_value_t *v, bool fallback) {
    return (v && v->kind == BJSON_KIND_BOOL) ? v->as.b : fallback;
}

BJSON_API bool bjson_try_to_int64(const bjson_value_t *v, int64_t *out) {
    if (!v || !out) return false;
    if (v->kind == BJSON_KIND_INT64) { *out = v->as.i64; return true; }
    if (v->kind == BJSON_KIND_UINT64 && v->as.u64 <= (uint64_t)INT64_MAX) {
        *out = (int64_t)v->as.u64;
        return true;
    }
    if (v->kind == BJSON_KIND_DOUBLE && isfinite(v->as.f64) &&
        v->as.f64 >= -9223372036854775808.0 && v->as.f64 < 9223372036854775808.0 &&
        floor(v->as.f64) == v->as.f64)
    {
        *out = (int64_t)v->as.f64;
        return true;
    }
    return false;
}

BJSON_API bool bjson_try_to_uint64(const bjson_value_t *v, uint64_t *out) {
    if (!v || !out) return false;
    if (v->kind == BJSON_KIND_UINT64) { *out = v->as.u64; return true; }
    if (v->kind == BJSON_KIND_INT64 && v->as.i64 >= 0) {
        *out = (uint64_t)v->as.i64;
        return true;
    }
    if (v->kind == BJSON_KIND_DOUBLE && isfinite(v->as.f64) &&
        v->as.f64 >= 0.0 && v->as.f64 < 18446744073709551616.0 &&
        floor(v->as.f64) == v->as.f64)
    {
        *out = (uint64_t)v->as.f64;
        return true;
    }
    return false;
}

BJSON_API bool bjson_try_to_double(const bjson_value_t *v, double *out) {
    if (!v || !out) return false;
    if (v->kind == BJSON_KIND_DOUBLE) { *out = v->as.f64; return true; }
    if (v->kind == BJSON_KIND_INT64)  { *out = (double)v->as.i64; return true; }
    if (v->kind == BJSON_KIND_UINT64) { *out = (double)v->as.u64; return true; }
    return false;
}

BJSON_API int64_t bjson_get_int64(const bjson_value_t *v, int64_t fallback) {
    int64_t out = 0;
    return bjson_try_to_int64(v, &out) ? out : fallback;
}

BJSON_API uint64_t bjson_get_uint64(const bjson_value_t *v, uint64_t fallback) {
    uint64_t out = 0;
    return bjson_try_to_uint64(v, &out) ? out : fallback;
}

BJSON_API double bjson_get_double(const bjson_value_t *v, double fallback) {
    double out = 0.0;
    return bjson_try_to_double(v, &out) ? out : fallback;
}

BJSON_API const char *bjson_get_string(const bjson_value_t *v, size_t *out_len) {
    if (!v || v->kind != BJSON_KIND_STRING) {
        if (out_len) *out_len = 0;
        return NULL;
    }
    if (out_len) *out_len = v->as.str.len;
    return bjson_str_cstr(&v->as.str);
}

/* -------------------------------------------------------------------------
 * Array Operations
 * ------------------------------------------------------------------------- */
BJSON_API size_t bjson_arr_size(const bjson_value_t *arr) {
    return (arr && arr->kind == BJSON_KIND_ARRAY) ? arr->as.arr.size : 0;
}

BJSON_API bool bjson_arr_reserve(bjson_value_t *arr, size_t min_cap) {
    if (!arr || arr->kind != BJSON_KIND_ARRAY) return false;
    if (min_cap <= arr->as.arr.cap) return true;
    bjson_alloc_t *a = bj_resolve_alloc(arr->alloc);
    size_t ncap = (arr->as.arr.cap == 0) ? 4u : arr->as.arr.cap;
    while (ncap < min_cap) ncap *= 2u;

    bjson_value_t *ni = (bjson_value_t *)bj_alloc(a, ncap * sizeof(bjson_value_t), BJSON_DEFAULT_ALIGN);
    if (!ni) return false;
    if (arr->as.arr.size > 0) {
        memcpy(ni, arr->as.arr.items, arr->as.arr.size * sizeof(bjson_value_t));
    }
    if (arr->as.arr.items) {
        bj_free(a, arr->as.arr.items, arr->as.arr.cap * sizeof(bjson_value_t), BJSON_DEFAULT_ALIGN);
    }
    arr->as.arr.items = ni;
    arr->as.arr.cap   = ncap;
    return true;
}

BJSON_API bjson_value_t *bjson_arr_get_mut(bjson_value_t *arr, size_t idx) {
    if (!arr || arr->kind != BJSON_KIND_ARRAY || idx >= arr->as.arr.size) return NULL;
    return &arr->as.arr.items[idx];
}

BJSON_API const bjson_value_t *bjson_arr_get(const bjson_value_t *arr, size_t idx) {
    if (!arr || arr->kind != BJSON_KIND_ARRAY || idx >= arr->as.arr.size) return NULL;
    return &arr->as.arr.items[idx];
}

BJSON_API bjson_value_t *bjson_arr_push_new(bjson_value_t *arr) {
    if (!arr || arr->kind != BJSON_KIND_ARRAY) return NULL;
    if (arr->as.arr.size == arr->as.arr.cap) {
        if (!bjson_arr_reserve(arr, arr->as.arr.size + 1u)) return NULL;
    }
    bjson_value_t *slot = &arr->as.arr.items[arr->as.arr.size++];
    bjson_value_init(slot, arr->alloc);
    return slot;
}

BJSON_API bool bjson_arr_push_null(bjson_value_t *arr) {
    return bjson_arr_push_new(arr) != NULL;
}

BJSON_API bool bjson_arr_push_bool(bjson_value_t *arr, bool b) {
    bjson_value_t *s = bjson_arr_push_new(arr);
    if (!s) return false;
    bjson_set_bool(s, b);
    return true;
}

BJSON_API bool bjson_arr_push_int64(bjson_value_t *arr, int64_t i) {
    bjson_value_t *s = bjson_arr_push_new(arr);
    if (!s) return false;
    bjson_set_int64(s, i);
    return true;
}

BJSON_API bool bjson_arr_push_uint64(bjson_value_t *arr, uint64_t u) {
    bjson_value_t *s = bjson_arr_push_new(arr);
    if (!s) return false;
    bjson_set_uint64(s, u);
    return true;
}

BJSON_API bool bjson_arr_push_double(bjson_value_t *arr, double d) {
    bjson_value_t *s = bjson_arr_push_new(arr);
    if (!s) return false;
    bjson_set_double(s, d);
    return true;
}

BJSON_API bool bjson_arr_push_str(bjson_value_t *arr, const char *str) {
    bjson_value_t *s = bjson_arr_push_new(arr);
    if (!s) return false;
    if (!bjson_set_string(s, str)) {
        arr->as.arr.size--;
        return false;
    }
    return true;
}

BJSON_API bool bjson_arr_erase(bjson_value_t *arr, size_t idx) {
    if (!arr || arr->kind != BJSON_KIND_ARRAY || idx >= arr->as.arr.size) return false;
    bjson_value_destroy(&arr->as.arr.items[idx]);
    size_t tail = arr->as.arr.size - idx - 1u;
    if (tail > 0) {
        memmove(&arr->as.arr.items[idx], &arr->as.arr.items[idx + 1u], tail * sizeof(bjson_value_t));
    }
    arr->as.arr.size--;
    return true;
}

/* -------------------------------------------------------------------------
 * Object Operations (Insertion-Order Array + Open-Addressed Hash Index)
 * ------------------------------------------------------------------------- */
static bool bj_obj_rebuild_index(bjson_alloc_t *a, bjson_object_t *o, size_t min_entries) {
    size_t target = (min_entries < BJSON_OBJ_HASH_THRESHOLD) ? 0 : min_entries;
    if (target == 0) {
        if (o->buckets) {
            bj_free(a, o->buckets, o->bucket_cap * sizeof(size_t), BJSON_DEFAULT_ALIGN);
            o->buckets = NULL;
            o->bucket_cap = 0;
        }
        return true;
    }

    size_t bcap = 16u;
    while (bcap < target * 2u) bcap *= 2u;

    if (bcap != o->bucket_cap || !o->buckets) {
        size_t *nb = (size_t *)bj_alloc(a, bcap * sizeof(size_t), BJSON_DEFAULT_ALIGN);
        if (!nb) return false;
        if (o->buckets) {
            bj_free(a, o->buckets, o->bucket_cap * sizeof(size_t), BJSON_DEFAULT_ALIGN);
        }
        o->buckets    = nb;
        o->bucket_cap = bcap;
    }

    for (size_t i = 0; i < o->bucket_cap; ++i) {
        o->buckets[i] = BJSON_BUCKET_EMPTY;
    }

    size_t mask = o->bucket_cap - 1u;
    for (size_t i = 0; i < o->size; ++i) {
        const bjson_string_t *k = &o->entries[i].key;
        uint64_t h = bj_hash_str(bjson_str_cstr(k), k->len);
        size_t slot = (size_t)h & mask;
        while (o->buckets[slot] != BJSON_BUCKET_EMPTY) {
            slot = (slot + 1u) & mask;
        }
        o->buckets[slot] = i;
    }
    return true;
}

static size_t bj_obj_find_index(const bjson_object_t *o, const char *key, size_t key_len) {
    if (o->size == 0) return SIZE_MAX;
    if (o->buckets && o->bucket_cap > 0) {
        size_t mask = o->bucket_cap - 1u;
        uint64_t h = bj_hash_str(key, key_len);
        size_t slot = (size_t)h & mask;
        for (;;) {
            size_t idx = o->buckets[slot];
            if (idx == BJSON_BUCKET_EMPTY) return SIZE_MAX;
            const bjson_string_t *ek = &o->entries[idx].key;
            if (ek->len == key_len && (key_len == 0 || memcmp(bjson_str_cstr(ek), key, key_len) == 0)) {
                return idx;
            }
            slot = (slot + 1u) & mask;
        }
    }
    for (size_t i = 0; i < o->size; ++i) {
        const bjson_string_t *ek = &o->entries[i].key;
        if (ek->len == key_len && (key_len == 0 || memcmp(bjson_str_cstr(ek), key, key_len) == 0)) {
            return i;
        }
    }
    return SIZE_MAX;
}

BJSON_API size_t bjson_obj_size(const bjson_value_t *obj) {
    return (obj && obj->kind == BJSON_KIND_OBJECT) ? obj->as.obj.size : 0;
}

BJSON_API const bjson_kv_t *bjson_obj_at(const bjson_value_t *obj, size_t idx) {
    if (!obj || obj->kind != BJSON_KIND_OBJECT || idx >= obj->as.obj.size) return NULL;
    return &obj->as.obj.entries[idx];
}

BJSON_API bool bjson_obj_reserve(bjson_value_t *obj, size_t min_cap) {
    if (!obj || obj->kind != BJSON_KIND_OBJECT) return false;
    bjson_object_t *o = &obj->as.obj;
    bjson_alloc_t *a = bj_resolve_alloc(obj->alloc);
    if (min_cap > o->cap) {
        size_t ncap = (o->cap == 0) ? 4u : o->cap;
        while (ncap < min_cap) ncap *= 2u;
        bjson_kv_t *ne = (bjson_kv_t *)bj_alloc(a, ncap * sizeof(bjson_kv_t), BJSON_DEFAULT_ALIGN);
        if (!ne) return false;
        if (o->size > 0) memcpy(ne, o->entries, o->size * sizeof(bjson_kv_t));
        if (o->entries) bj_free(a, o->entries, o->cap * sizeof(bjson_kv_t), BJSON_DEFAULT_ALIGN);
        o->entries = ne;
        o->cap     = ncap;
    }
    if (min_cap >= BJSON_OBJ_HASH_THRESHOLD && o->bucket_cap < min_cap * 2u) {
        return bj_obj_rebuild_index(a, o, min_cap);
    }
    return true;
}

BJSON_API bjson_value_t *bjson_obj_get_mut_n(bjson_value_t *obj, const char *key, size_t key_len) {
    if (!obj || obj->kind != BJSON_KIND_OBJECT || (!key && key_len > 0)) return NULL;
    size_t idx = bj_obj_find_index(&obj->as.obj, key ? key : "", key_len);
    return (idx == SIZE_MAX) ? NULL : &obj->as.obj.entries[idx].val;
}

BJSON_API bjson_value_t *bjson_obj_get_mut(bjson_value_t *obj, const char *key) {
    return key ? bjson_obj_get_mut_n(obj, key, strlen(key)) : NULL;
}

BJSON_API const bjson_value_t *bjson_obj_get_n(const bjson_value_t *obj, const char *key, size_t key_len) {
    if (!obj || obj->kind != BJSON_KIND_OBJECT || (!key && key_len > 0)) return NULL;
    size_t idx = bj_obj_find_index(&obj->as.obj, key ? key : "", key_len);
    return (idx == SIZE_MAX) ? NULL : &obj->as.obj.entries[idx].val;
}

BJSON_API const bjson_value_t *bjson_obj_get(const bjson_value_t *obj, const char *key) {
    return key ? bjson_obj_get_n(obj, key, strlen(key)) : NULL;
}

BJSON_API bool bjson_obj_contains(const bjson_value_t *obj, const char *key) {
    return bjson_obj_get(obj, key) != NULL;
}

BJSON_API bjson_value_t *bjson_obj_set_slot_n(bjson_value_t *obj, const char *key, size_t key_len) {
    if (!obj || obj->kind != BJSON_KIND_OBJECT || (!key && key_len > 0)) return NULL;
    bjson_object_t *o = &obj->as.obj;
    bjson_alloc_t *a = bj_resolve_alloc(obj->alloc);

    size_t existing = bj_obj_find_index(o, key ? key : "", key_len);
    if (existing != SIZE_MAX) {
        return &o->entries[existing].val;
    }

    if (o->size == o->cap) {
        if (!bjson_obj_reserve(obj, o->size + 1u)) return NULL;
    }

    size_t new_idx = o->size;
    if (!bjson_priv_str_init_n(a, &o->entries[new_idx].key, key ? key : "", key_len)) {
        return NULL;
    }
    bjson_value_init(&o->entries[new_idx].val, a);
    o->size++;

    /* Insert into hash index or upgrade once reaching threshold */
    if (o->size >= BJSON_OBJ_HASH_THRESHOLD) {
        if (!o->buckets || o->size * 2u > o->bucket_cap) {
            if (!bj_obj_rebuild_index(a, o, o->size)) {
                /* Lookup still works via linear fallback if index OOMs, or fail cleanly */
                o->size--;
                bjson_priv_str_destroy(a, &o->entries[new_idx].key);
                return NULL;
            }
        } else {
            size_t mask = o->bucket_cap - 1u;
            uint64_t h = bj_hash_str(key ? key : "", key_len);
            size_t slot = (size_t)h & mask;
            while (o->buckets[slot] != BJSON_BUCKET_EMPTY) {
                slot = (slot + 1u) & mask;
            }
            o->buckets[slot] = new_idx;
        }
    }

    return &o->entries[new_idx].val;
}

BJSON_API bjson_value_t *bjson_obj_set_slot(bjson_value_t *obj, const char *key) {
    return key ? bjson_obj_set_slot_n(obj, key, strlen(key)) : NULL;
}

BJSON_API bool bjson_obj_set_null(bjson_value_t *obj, const char *key) {
    bjson_value_t *s = bjson_obj_set_slot(obj, key);
    if (!s) return false;
    bjson_set_null(s);
    return true;
}

BJSON_API bool bjson_obj_set_bool(bjson_value_t *obj, const char *key, bool b) {
    bjson_value_t *s = bjson_obj_set_slot(obj, key);
    if (!s) return false;
    bjson_set_bool(s, b);
    return true;
}

BJSON_API bool bjson_obj_set_int64(bjson_value_t *obj, const char *key, int64_t i) {
    bjson_value_t *s = bjson_obj_set_slot(obj, key);
    if (!s) return false;
    bjson_set_int64(s, i);
    return true;
}

BJSON_API bool bjson_obj_set_uint64(bjson_value_t *obj, const char *key, uint64_t u) {
    bjson_value_t *s = bjson_obj_set_slot(obj, key);
    if (!s) return false;
    bjson_set_uint64(s, u);
    return true;
}

BJSON_API bool bjson_obj_set_double(bjson_value_t *obj, const char *key, double d) {
    bjson_value_t *s = bjson_obj_set_slot(obj, key);
    if (!s) return false;
    bjson_set_double(s, d);
    return true;
}

BJSON_API bool bjson_obj_set_str(bjson_value_t *obj, const char *key, const char *str) {
    bjson_value_t *s = bjson_obj_set_slot(obj, key);
    if (!s) return false;
    return bjson_set_string(s, str);
}

BJSON_API bool bjson_obj_erase(bjson_value_t *obj, const char *key) {
    if (!obj || obj->kind != BJSON_KIND_OBJECT || !key) return false;
    bjson_object_t *o = &obj->as.obj;
    bjson_alloc_t *a = bj_resolve_alloc(obj->alloc);
    size_t idx = bj_obj_find_index(o, key, strlen(key));
    if (idx == SIZE_MAX) return false;

    bjson_priv_str_destroy(a, &o->entries[idx].key);
    bjson_value_destroy(&o->entries[idx].val);
    size_t tail = o->size - idx - 1u;
    if (tail > 0) {
        memmove(&o->entries[idx], &o->entries[idx + 1u], tail * sizeof(bjson_kv_t));
    }
    o->size--;
    if (o->buckets) {
        (void)bj_obj_rebuild_index(a, o, o->size);
    }
    return true;
}
/* --- End bjson_dom.c --- */

/* --- Begin bjson_parser.c --- */
/*
 * bjson_parser.c - Incremental pull event parser & push DOM stream_parser
 */


/* Container stack kinds & states */
#define BJSON_PRIV_STACK_OBJ 0u
#define BJSON_PRIV_STACK_ARR 1u

#define BJSON_PRIV_ROOT_EXPECT_VAL 0u
#define BJSON_PRIV_ROOT_DONE       1u

#define BJSON_PRIV_OBJ_FIRST_KEY_OR_END 0u
#define BJSON_PRIV_OBJ_EXPECT_COLON     1u
#define BJSON_PRIV_OBJ_EXPECT_VAL       2u
#define BJSON_PRIV_OBJ_AFTER_VAL        3u
#define BJSON_PRIV_OBJ_NEXT_KEY         4u

#define BJSON_PRIV_ARR_FIRST_VAL_OR_END 0u
#define BJSON_PRIV_ARR_AFTER_VAL        1u
#define BJSON_PRIV_ARR_NEXT_VAL         2u

/* Token modes */
#define BJSON_PRIV_TOK_IDLE       0u
#define BJSON_PRIV_TOK_COMMENT    1u
#define BJSON_PRIV_TOK_STRING_VAL 2u
#define BJSON_PRIV_TOK_STRING_KEY 3u
#define BJSON_PRIV_TOK_LITERAL    4u
#define BJSON_PRIV_TOK_NUMBER     5u

/* String sub-states */
#define BJSON_PRIV_STR_NORMAL 0u
#define BJSON_PRIV_STR_ESC    1u
#define BJSON_PRIV_STR_UHEX   2u

/* Number sub-states */
#define BJSON_PRIV_NUM_MINUS      0u
#define BJSON_PRIV_NUM_ZERO       1u
#define BJSON_PRIV_NUM_INT        2u
#define BJSON_PRIV_NUM_FRAC_FIRST 3u
#define BJSON_PRIV_NUM_FRAC       4u
#define BJSON_PRIV_NUM_EXP_SIGN   5u
#define BJSON_PRIV_NUM_EXP_FIRST  6u
#define BJSON_PRIV_NUM_EXP        7u

static bool bj_pp_scratch_push(bjson_pull_parser_t *pp, char c, bjson_error_t *err) {
    if (pp->scratch_len + 2u > pp->scratch_cap) {
        size_t ncap = (pp->scratch_cap == 0) ? 64u : (pp->scratch_cap * 2u);
        char *nb = (char *)bj_alloc(pp->alloc, ncap, 1u);
        if (!nb) {
            bjson_priv_set_error(err, BJSON_ERR_OOM, pp->total_offset, pp->line, pp->column, "out of memory");
            return false;
        }
        if (pp->scratch_len > 0) memcpy(nb, pp->scratch, pp->scratch_len);
        if (pp->scratch) bj_free(pp->alloc, pp->scratch, pp->scratch_cap, 1u);
        pp->scratch     = nb;
        pp->scratch_cap = ncap;
    }
    pp->scratch[pp->scratch_len++] = c;
    pp->scratch[pp->scratch_len]   = '\0';
    return true;
}

static bool bj_pp_encode_utf8_cp(bjson_pull_parser_t *pp, uint32_t cp, bjson_error_t *err) {
    if (cp <= 0x7Fu) {
        return bj_pp_scratch_push(pp, (char)cp, err);
    }
    if (cp <= 0x7FFu) {
        return bj_pp_scratch_push(pp, (char)(0xC0u | (cp >> 6u)), err) &&
               bj_pp_scratch_push(pp, (char)(0x80u | (cp & 0x3Fu)), err);
    }
    if (cp <= 0xFFFFu) {
        return bj_pp_scratch_push(pp, (char)(0xE0u | (cp >> 12u)), err) &&
               bj_pp_scratch_push(pp, (char)(0x80u | ((cp >> 6u) & 0x3Fu)), err) &&
               bj_pp_scratch_push(pp, (char)(0x80u | (cp & 0x3Fu)), err);
    }
    return bj_pp_scratch_push(pp, (char)(0xF0u | (cp >> 18u)), err) &&
           bj_pp_scratch_push(pp, (char)(0x80u | ((cp >> 12u) & 0x3Fu)), err) &&
           bj_pp_scratch_push(pp, (char)(0x80u | ((cp >> 6u) & 0x3Fu)), err) &&
           bj_pp_scratch_push(pp, (char)(0x80u | (cp & 0x3Fu)), err);
}

static bool bj_pp_push_container(bjson_pull_parser_t *pp, uint8_t kind, uint8_t init_state, bjson_error_t *err) {
    if (pp->depth >= pp->opts.max_depth) {
        bjson_priv_set_error(err, BJSON_ERR_MAX_DEPTH, pp->total_offset, pp->line, pp->column,
                     "maximum JSON nesting depth (%zu) exceeded", pp->opts.max_depth);
        return false;
    }
    if (pp->depth == pp->stack_cap) {
        size_t ncap = (pp->stack_cap == 0) ? 16u : (pp->stack_cap * 2u);
        uint8_t *nk = (uint8_t *)bj_alloc(pp->alloc, ncap, 1u);
        if (!nk) {
            bjson_priv_set_error(err, BJSON_ERR_OOM, pp->total_offset, pp->line, pp->column, "out of memory");
            return false;
        }
        uint8_t *ns = (uint8_t *)bj_alloc(pp->alloc, ncap, 1u);
        if (!ns) {
            bj_free(pp->alloc, nk, ncap, 1u);
            bjson_priv_set_error(err, BJSON_ERR_OOM, pp->total_offset, pp->line, pp->column, "out of memory");
            return false;
        }
        if (pp->depth > 0) {
            memcpy(nk, pp->stack_kinds, pp->depth);
            memcpy(ns, pp->stack_states, pp->depth);
        }
        if (pp->stack_kinds)  bj_free(pp->alloc, pp->stack_kinds, pp->stack_cap, 1u);
        if (pp->stack_states) bj_free(pp->alloc, pp->stack_states, pp->stack_cap, 1u);
        pp->stack_kinds  = nk;
        pp->stack_states = ns;
        pp->stack_cap    = ncap;
    }
    pp->stack_kinds[pp->depth]  = kind;
    pp->stack_states[pp->depth] = init_state;
    pp->depth++;
    return true;
}

/* Advance parent container state when a complete value finishes at current depth */
static void bj_pp_complete_value(bjson_pull_parser_t *pp) {
    if (pp->depth == 0) {
        pp->root_state = BJSON_PRIV_ROOT_DONE;
    } else {
        size_t top = pp->depth - 1u;
        if (pp->stack_kinds[top] == BJSON_PRIV_STACK_OBJ) {
            pp->stack_states[top] = BJSON_PRIV_OBJ_AFTER_VAL;
        } else {
            pp->stack_states[top] = BJSON_PRIV_ARR_AFTER_VAL;
        }
    }
}

static inline char bj_pp_consume_char(bjson_pull_parser_t *pp) {
    char c = pp->chunk[pp->chunk_pos++];
    pp->total_offset++;
    if (c == '\n') {
        pp->line++;
        pp->column = 1u;
    } else {
        pp->column++;
    }
    return c;
}

static bool bj_pp_finalize_number(bjson_pull_parser_t *pp, bjson_event_t *out_ev, bjson_error_t *err) {
    uint8_t st = pp->tok_sub;
    if (st == BJSON_PRIV_NUM_MINUS || st == BJSON_PRIV_NUM_FRAC_FIRST ||
        st == BJSON_PRIV_NUM_EXP_SIGN || st == BJSON_PRIV_NUM_EXP_FIRST)
    {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_NUMBER, pp->total_offset, pp->line, pp->column,
                     "incomplete numeric literal '%s'", pp->scratch ? pp->scratch : "");
        return false;
    }

    const char *s = pp->scratch;
    bool is_float = (st == BJSON_PRIV_NUM_FRAC || st == BJSON_PRIV_NUM_EXP);

    if (!is_float) {
        bool neg = (s[0] == '-');
        const char *p = neg ? (s + 1) : s;
        uint64_t acc = 0;
        bool overflow = false;
        while (*p) {
            uint64_t d = (uint64_t)(*p - '0');
            if (acc > (UINT64_MAX - d) / 10ULL) {
                overflow = true;
                break;
            }
            acc = acc * 10ULL + d;
            p++;
        }

        if (!overflow) {
            if (neg) {
                const uint64_t abs_min = (uint64_t)INT64_MAX + 1ULL;
                if (acc < abs_min) {
                    out_ev->type   = BJSON_EV_INT64;
                    out_ev->as.i64 = -(int64_t)acc;
                    return true;
                }
                if (acc == abs_min) {
                    out_ev->type   = BJSON_EV_INT64;
                    out_ev->as.i64 = INT64_MIN;
                    return true;
                }
            } else {
                if (acc <= (uint64_t)INT64_MAX) {
                    out_ev->type   = BJSON_EV_INT64;
                    out_ev->as.i64 = (int64_t)acc;
                } else {
                    out_ev->type   = BJSON_EV_UINT64;
                    out_ev->as.u64 = acc;
                }
                return true;
            }
        }
    }

    errno = 0;
    char *end = NULL;
    double d = strtod(s, &end);
    if (errno == ERANGE || !isfinite(d)) {
        bjson_priv_set_error(err, BJSON_ERR_NUMBER_OVERFLOW, pp->total_offset, pp->line, pp->column,
                     "numeric literal overflow '%s'", s);
        return false;
    }
    if (!end || *end != '\0') {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_NUMBER, pp->total_offset, pp->line, pp->column,
                     "invalid numeric literal '%s'", s);
        return false;
    }
    out_ev->type   = BJSON_EV_DOUBLE;
    out_ev->as.f64 = d;
    return true;
}

/* -------------------------------------------------------------------------
 * Pull Parser Lifecycle & Incremental `bjson_pull_next`
 * ------------------------------------------------------------------------- */
BJSON_API bool bjson_pull_init(
    bjson_pull_parser_t      *pp,
    const bjson_parse_opts_t *opts,
    bjson_alloc_t            *alloc)
{
    if (!pp) return false;
    memset(pp, 0, sizeof(*pp));
    pp->alloc = bj_resolve_alloc(alloc);
    if (opts) {
        pp->opts = *opts;
    }
    if (pp->opts.max_depth == 0) {
        pp->opts.max_depth = 128u;
    }
    pp->line   = 1u;
    pp->column = 1u;
    return true;
}

BJSON_API void bjson_pull_reset(bjson_pull_parser_t *pp) {
    if (!pp) return;
    pp->chunk            = NULL;
    pp->chunk_len        = 0;
    pp->chunk_pos        = 0;
    pp->eof_signaled     = false;
    pp->doc_started      = false;
    pp->doc_done         = false;
    pp->depth            = 0;
    pp->root_state       = BJSON_PRIV_ROOT_EXPECT_VAL;
    pp->tok_mode         = BJSON_PRIV_TOK_IDLE;
    pp->tok_sub          = 0;
    pp->u_hex_acc        = 0;
    pp->u_high_surrogate = 0;
    pp->u_hex_digits     = 0;
    pp->utf8_need        = 0;
    pp->utf8_seen        = 0;
    pp->utf8_first       = 0;
    pp->utf8_cp          = 0;
    pp->scratch_len      = 0;
    pp->total_offset     = 0;
    pp->line             = 1u;
    pp->column           = 1u;
}

BJSON_API void bjson_pull_destroy(bjson_pull_parser_t *pp) {
    if (!pp) return;
    if (pp->stack_kinds)  bj_free(pp->alloc, pp->stack_kinds, pp->stack_cap, 1u);
    if (pp->stack_states) bj_free(pp->alloc, pp->stack_states, pp->stack_cap, 1u);
    if (pp->scratch)      bj_free(pp->alloc, pp->scratch, pp->scratch_cap, 1u);
    memset(pp, 0, sizeof(*pp));
}

BJSON_API void bjson_pull_feed(bjson_pull_parser_t *pp, const char *data, size_t len) {
    if (!pp) return;
    pp->chunk     = data;
    pp->chunk_len = len;
    pp->chunk_pos = 0;
}

BJSON_API void bjson_pull_set_eof(bjson_pull_parser_t *pp) {
    if (!pp) return;
    pp->eof_signaled = true;
}

static bool bj_pp_begin_value_token(
    bjson_pull_parser_t *pp,
    char                 c,
    bjson_event_t       *out_ev,
    bool                *out_emitted,
    bjson_error_t       *err)
{
    *out_emitted = false;
    pp->doc_started = true;

    if (c == '{') {
        if (!bj_pp_push_container(pp, BJSON_PRIV_STACK_OBJ, BJSON_PRIV_OBJ_FIRST_KEY_OR_END, err)) return false;
        out_ev->type = BJSON_EV_OBJECT_BEGIN;
        *out_emitted = true;
        return true;
    }
    if (c == '[') {
        if (!bj_pp_push_container(pp, BJSON_PRIV_STACK_ARR, BJSON_PRIV_ARR_FIRST_VAL_OR_END, err)) return false;
        out_ev->type = BJSON_EV_ARRAY_BEGIN;
        *out_emitted = true;
        return true;
    }
    if (c == '"') {
        pp->tok_mode         = BJSON_PRIV_TOK_STRING_VAL;
        pp->tok_sub          = BJSON_PRIV_STR_NORMAL;
        pp->scratch_len      = 0;
        pp->u_high_surrogate = 0;
        pp->utf8_need        = 0;
        return true;
    }
    if (c == 't') {
        pp->tok_mode     = BJSON_PRIV_TOK_LITERAL;
        pp->tok_sub      = 0; /* true */
        pp->u_hex_digits = 1u;
        return true;
    }
    if (c == 'f') {
        pp->tok_mode     = BJSON_PRIV_TOK_LITERAL;
        pp->tok_sub      = 1; /* false */
        pp->u_hex_digits = 1u;
        return true;
    }
    if (c == 'n') {
        pp->tok_mode     = BJSON_PRIV_TOK_LITERAL;
        pp->tok_sub      = 2; /* null */
        pp->u_hex_digits = 1u;
        return true;
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
        pp->tok_mode    = BJSON_PRIV_TOK_NUMBER;
        pp->scratch_len = 0;
        if (!bj_pp_scratch_push(pp, c, err)) return false;
        if (c == '-')      pp->tok_sub = BJSON_PRIV_NUM_MINUS;
        else if (c == '0') pp->tok_sub = BJSON_PRIV_NUM_ZERO;
        else               pp->tok_sub = BJSON_PRIV_NUM_INT;
        return true;
    }

    bjson_priv_set_error(err, BJSON_ERR_SYNTAX, pp->total_offset - 1u, pp->line, pp->column - 1u,
                 "unexpected character '%c' when expecting JSON value", isprint((unsigned char)c) ? c : '?');
    return false;
}

BJSON_API bjson_event_type_t bjson_pull_next(
    bjson_pull_parser_t *pp,
    bjson_event_t       *out_ev,
    bjson_error_t       *err)
{
    bjson_event_t dummy_ev;
    if (!out_ev) out_ev = &dummy_ev;
    memset(out_ev, 0, sizeof(*out_ev));
    bjson_error_clear(err);

    if (!pp) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "null pull parser");
        out_ev->type = BJSON_EV_ERROR;
        return BJSON_EV_ERROR;
    }

    for (;;) {
        if (pp->doc_done) {
            out_ev->type = BJSON_EV_DONE;
            return BJSON_EV_DONE;
        }

        /* Once root value is complete and no partial number is open, finish immediately */
        if (pp->root_state == BJSON_PRIV_ROOT_DONE && pp->tok_mode == BJSON_PRIV_TOK_IDLE) {
            pp->doc_done = true;
            out_ev->type = BJSON_EV_DONE;
            return BJSON_EV_DONE;
        }

        /* Out of bytes in current chunk? */
        if (pp->chunk_pos >= pp->chunk_len) {
            if (!pp->eof_signaled) {
                out_ev->type = BJSON_EV_NEED_MORE;
                return BJSON_EV_NEED_MORE;
            }

            /* EOF reached: finalize pending number or line comment, else error if incomplete */
            if (pp->tok_mode == BJSON_PRIV_TOK_NUMBER) {
                if (!bj_pp_finalize_number(pp, out_ev, err)) {
                    out_ev->type = BJSON_EV_ERROR;
                    return BJSON_EV_ERROR;
                }
                pp->tok_mode = BJSON_PRIV_TOK_IDLE;
                bj_pp_complete_value(pp);
                return out_ev->type;
            }
            if (pp->tok_mode == BJSON_PRIV_TOK_COMMENT && pp->tok_sub == 1u) {
                pp->tok_mode = BJSON_PRIV_TOK_IDLE;
                continue;
            }
            if (pp->root_state == BJSON_PRIV_ROOT_DONE && pp->depth == 0 && pp->tok_mode == BJSON_PRIV_TOK_IDLE) {
                pp->doc_done = true;
                out_ev->type = BJSON_EV_DONE;
                return BJSON_EV_DONE;
            }
            bjson_priv_set_error(err, BJSON_ERR_UNEXPECTED_EOF, pp->total_offset, pp->line, pp->column,
                         "unexpected end of JSON input");
            out_ev->type = BJSON_EV_ERROR;
            return BJSON_EV_ERROR;
        }

        /* -----------------------------------------------------------------
         * Active Token Mode: Comment (line or block comment)
         * ----------------------------------------------------------------- */
        if (pp->tok_mode == BJSON_PRIV_TOK_COMMENT) {
            char c = bj_pp_consume_char(pp);
            if (pp->tok_sub == 0u) {
                if (c == '/')      pp->tok_sub = 1u;
                else if (c == '*') pp->tok_sub = 2u;
                else {
                    bjson_priv_set_error(err, BJSON_ERR_SYNTAX, pp->total_offset - 1u, pp->line, pp->column - 1u,
                                 "expected '/' or '*' after '/'");
                    out_ev->type = BJSON_EV_ERROR;
                    return BJSON_EV_ERROR;
                }
            } else if (pp->tok_sub == 1u) {
                if (c == '\n') pp->tok_mode = BJSON_PRIV_TOK_IDLE;
            } else if (pp->tok_sub == 2u) {
                if (c == '*') pp->tok_sub = 3u;
            } else {
                if (c == '/')      pp->tok_mode = BJSON_PRIV_TOK_IDLE;
                else if (c != '*') pp->tok_sub = 2u;
            }
            continue;
        }

        /* -----------------------------------------------------------------
         * Active Token Mode: String (Key or Value)
         * ----------------------------------------------------------------- */
        if (pp->tok_mode == BJSON_PRIV_TOK_STRING_VAL || pp->tok_mode == BJSON_PRIV_TOK_STRING_KEY) {
            char c = bj_pp_consume_char(pp);
            uint8_t uc = (uint8_t)c;

            if (pp->tok_sub == BJSON_PRIV_STR_NORMAL) {
                if (pp->utf8_need > 0) {
                    if ((uc & 0xC0u) != 0x80u) {
                        bjson_priv_set_error(err, BJSON_ERR_INVALID_UTF8, pp->total_offset - 1u, pp->line, pp->column,
                                     "invalid UTF-8 continuation byte");
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                    pp->utf8_cp = (pp->utf8_cp << 6u) | (uint32_t)(uc & 0x3Fu);
                    pp->utf8_seen++;
                    if (!bj_pp_scratch_push(pp, c, err)) {
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                    if (pp->utf8_seen == pp->utf8_need) {
                        uint32_t cp = pp->utf8_cp;
                        bool bad = (pp->utf8_need == 1u && cp < 0x80u) ||
                                   (pp->utf8_need == 2u && (cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu))) ||
                                   (pp->utf8_need == 3u && (cp < 0x10000u || cp > 0x10FFFFu));
                        pp->utf8_need = 0;
                        if (bad) {
                            bjson_priv_set_error(err, BJSON_ERR_INVALID_UTF8, pp->total_offset - 1u, pp->line, pp->column,
                                         "overlong or invalid UTF-8 codepoint");
                            out_ev->type = BJSON_EV_ERROR;
                            return BJSON_EV_ERROR;
                        }
                    }
                    continue;
                }

                if (pp->u_high_surrogate != 0 && c != '\\') {
                    bjson_priv_set_error(err, BJSON_ERR_INVALID_ESCAPE, pp->total_offset - 1u, pp->line, pp->column,
                                 "unpaired UTF-16 high surrogate in JSON string");
                    out_ev->type = BJSON_EV_ERROR;
                    return BJSON_EV_ERROR;
                }

                if (c == '"') {
                    bool is_key = (pp->tok_mode == BJSON_PRIV_TOK_STRING_KEY);
                    pp->tok_mode = BJSON_PRIV_TOK_IDLE;
                    out_ev->type = is_key ? BJSON_EV_KEY : BJSON_EV_STRING;
                    out_ev->as.str.ptr = pp->scratch ? pp->scratch : "";
                    out_ev->as.str.len = pp->scratch_len;
                    if (is_key) {
                        pp->stack_states[pp->depth - 1u] = BJSON_PRIV_OBJ_EXPECT_COLON;
                    } else {
                        bj_pp_complete_value(pp);
                    }
                    return out_ev->type;
                }
                if (c == '\\') {
                    pp->tok_sub = BJSON_PRIV_STR_ESC;
                    continue;
                }
                if (uc < 0x20u) {
                    bjson_priv_set_error(err, BJSON_ERR_SYNTAX, pp->total_offset - 1u, pp->line, pp->column,
                                 "unescaped control character (0x%02X) in JSON string", (unsigned)uc);
                    out_ev->type = BJSON_EV_ERROR;
                    return BJSON_EV_ERROR;
                }
                if (uc >= 0x80u && !pp->opts.allow_invalid_utf8) {
                    if (uc >= 0xC2u && uc <= 0xDFu) {
                        pp->utf8_need = 1u; pp->utf8_seen = 0; pp->utf8_cp = uc & 0x1Fu;
                    } else if (uc >= 0xE0u && uc <= 0xEFu) {
                        pp->utf8_need = 2u; pp->utf8_seen = 0; pp->utf8_cp = uc & 0x0Fu;
                    } else if (uc >= 0xF0u && uc <= 0xF4u) {
                        pp->utf8_need = 3u; pp->utf8_seen = 0; pp->utf8_cp = uc & 0x07u;
                    } else {
                        bjson_priv_set_error(err, BJSON_ERR_INVALID_UTF8, pp->total_offset - 1u, pp->line, pp->column,
                                     "invalid UTF-8 leading byte (0x%02X)", (unsigned)uc);
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                }
                if (!bj_pp_scratch_push(pp, c, err)) {
                    out_ev->type = BJSON_EV_ERROR;
                    return BJSON_EV_ERROR;
                }
                continue;
            }

            if (pp->tok_sub == BJSON_PRIV_STR_ESC) {
                if (pp->u_high_surrogate != 0 && c != 'u') {
                    bjson_priv_set_error(err, BJSON_ERR_INVALID_ESCAPE, pp->total_offset - 1u, pp->line, pp->column,
                                 "unpaired UTF-16 high surrogate must be followed by \\uDCxx");
                    out_ev->type = BJSON_EV_ERROR;
                    return BJSON_EV_ERROR;
                }
                char out_c = 0;
                bool simple = true;
                switch (c) {
                    case '"':  out_c = '"';  break;
                    case '\\': out_c = '\\'; break;
                    case '/':  out_c = '/';  break;
                    case 'b':  out_c = '\b'; break;
                    case 'f':  out_c = '\f'; break;
                    case 'n':  out_c = '\n'; break;
                    case 'r':  out_c = '\r'; break;
                    case 't':  out_c = '\t'; break;
                    case 'u':
                        simple = false;
                        pp->tok_sub      = BJSON_PRIV_STR_UHEX;
                        pp->u_hex_acc    = 0;
                        pp->u_hex_digits = 0;
                        break;
                    default:
                        bjson_priv_set_error(err, BJSON_ERR_INVALID_ESCAPE, pp->total_offset - 1u, pp->line, pp->column,
                                     "invalid string escape '\\%c'", isprint(uc) ? c : '?');
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                }
                if (simple) {
                    if (!bj_pp_scratch_push(pp, out_c, err)) {
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                    pp->tok_sub = BJSON_PRIV_STR_NORMAL;
                }
                continue;
            }

            /* BJSON_PRIV_STR_UHEX */
            uint16_t hv = 0;
            if (c >= '0' && c <= '9')      hv = (uint16_t)(c - '0');
            else if (c >= 'a' && c <= 'f') hv = (uint16_t)(10 + (c - 'a'));
            else if (c >= 'A' && c <= 'F') hv = (uint16_t)(10 + (c - 'A'));
            else {
                bjson_priv_set_error(err, BJSON_ERR_INVALID_ESCAPE, pp->total_offset - 1u, pp->line, pp->column,
                             "invalid hex digit in \\uXXXX escape");
                out_ev->type = BJSON_EV_ERROR;
                return BJSON_EV_ERROR;
            }
            pp->u_hex_acc = (uint16_t)((pp->u_hex_acc << 4u) | hv);
            pp->u_hex_digits++;
            if (pp->u_hex_digits == 4u) {
                uint16_t u = pp->u_hex_acc;
                if (pp->u_high_surrogate != 0) {
                    if (u < 0xDC00u || u > 0xDFFFu) {
                        bjson_priv_set_error(err, BJSON_ERR_INVALID_ESCAPE, pp->total_offset - 1u, pp->line, pp->column,
                                     "invalid UTF-16 low surrogate \\u%04X", (unsigned)u);
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                    uint32_t cp = 0x10000u + (((uint32_t)(pp->u_high_surrogate - 0xD800u) << 10u) |
                                              (uint32_t)(u - 0xDC00u));
                    pp->u_high_surrogate = 0;
                    if (!bj_pp_encode_utf8_cp(pp, cp, err)) {
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                } else if (u >= 0xD800u && u <= 0xDBFFu) {
                    pp->u_high_surrogate = u;
                } else if (u >= 0xDC00u && u <= 0xDFFFu) {
                    bjson_priv_set_error(err, BJSON_ERR_INVALID_ESCAPE, pp->total_offset - 1u, pp->line, pp->column,
                                 "unexpected lone UTF-16 low surrogate \\u%04X", (unsigned)u);
                    out_ev->type = BJSON_EV_ERROR;
                    return BJSON_EV_ERROR;
                } else {
                    if (!bj_pp_encode_utf8_cp(pp, (uint32_t)u, err)) {
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                }
                pp->tok_sub = BJSON_PRIV_STR_NORMAL;
            }
            continue;
        }

        /* -----------------------------------------------------------------
         * Active Token Mode: Keyword Literal (`true`, `false`, `null`)
         * ----------------------------------------------------------------- */
        if (pp->tok_mode == BJSON_PRIV_TOK_LITERAL) {
            static const char *const k_lits[3] = { "true", "false", "null" };
            static const uint8_t     k_lens[3] = { 4u, 5u, 4u };
            const char *word = k_lits[pp->tok_sub];
            uint8_t wlen = k_lens[pp->tok_sub];

            char c = bj_pp_consume_char(pp);
            if (c != word[pp->u_hex_digits]) {
                bjson_priv_set_error(err, BJSON_ERR_SYNTAX, pp->total_offset - 1u, pp->line, pp->column - 1u,
                             "invalid literal (expected '%s')", word);
                out_ev->type = BJSON_EV_ERROR;
                return BJSON_EV_ERROR;
            }
            pp->u_hex_digits++;
            if (pp->u_hex_digits == wlen) {
                uint8_t kind_id = pp->tok_sub;
                pp->tok_mode = BJSON_PRIV_TOK_IDLE;
                bj_pp_complete_value(pp);
                if (kind_id == 0u) {
                    out_ev->type = BJSON_EV_BOOL;
                    out_ev->as.b = true;
                } else if (kind_id == 1u) {
                    out_ev->type = BJSON_EV_BOOL;
                    out_ev->as.b = false;
                } else {
                    out_ev->type = BJSON_EV_NULL;
                }
                return out_ev->type;
            }
            continue;
        }

        /* -----------------------------------------------------------------
         * Active Token Mode: RFC 8259 Number (Peeks delimiter without eating!)
         * ----------------------------------------------------------------- */
        if (pp->tok_mode == BJSON_PRIV_TOK_NUMBER) {
            char c = pp->chunk[pp->chunk_pos]; /* Peek first */
            bool consume = false;

            switch (pp->tok_sub) {
                case BJSON_PRIV_NUM_MINUS:
                    if (c == '0')                   { pp->tok_sub = BJSON_PRIV_NUM_ZERO; consume = true; }
                    else if (c >= '1' && c <= '9')  { pp->tok_sub = BJSON_PRIV_NUM_INT;  consume = true; }
                    else {
                        bjson_priv_set_error(err, BJSON_ERR_INVALID_NUMBER, pp->total_offset, pp->line, pp->column,
                                     "expected digit after '-'");
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                    break;
                case BJSON_PRIV_NUM_ZERO:
                    if (c == '.')                  { pp->tok_sub = BJSON_PRIV_NUM_FRAC_FIRST; consume = true; }
                    else if (c == 'e' || c == 'E') { pp->tok_sub = BJSON_PRIV_NUM_EXP_SIGN;   consume = true; }
                    else if (c >= '0' && c <= '9') {
                        bjson_priv_set_error(err, BJSON_ERR_INVALID_NUMBER, pp->total_offset, pp->line, pp->column,
                                     "leading zeros are not allowed in JSON numbers");
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                    break;
                case BJSON_PRIV_NUM_INT:
                    if (c >= '0' && c <= '9')      { consume = true; }
                    else if (c == '.')             { pp->tok_sub = BJSON_PRIV_NUM_FRAC_FIRST; consume = true; }
                    else if (c == 'e' || c == 'E') { pp->tok_sub = BJSON_PRIV_NUM_EXP_SIGN;   consume = true; }
                    break;
                case BJSON_PRIV_NUM_FRAC_FIRST:
                    if (c >= '0' && c <= '9') { pp->tok_sub = BJSON_PRIV_NUM_FRAC; consume = true; }
                    else {
                        bjson_priv_set_error(err, BJSON_ERR_INVALID_NUMBER, pp->total_offset, pp->line, pp->column,
                                     "expected digit after decimal point");
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                    break;
                case BJSON_PRIV_NUM_FRAC:
                    if (c >= '0' && c <= '9')      { consume = true; }
                    else if (c == 'e' || c == 'E') { pp->tok_sub = BJSON_PRIV_NUM_EXP_SIGN; consume = true; }
                    break;
                case BJSON_PRIV_NUM_EXP_SIGN:
                    if (c == '+' || c == '-')      { pp->tok_sub = BJSON_PRIV_NUM_EXP_FIRST; consume = true; }
                    else if (c >= '0' && c <= '9') { pp->tok_sub = BJSON_PRIV_NUM_EXP;       consume = true; }
                    else {
                        bjson_priv_set_error(err, BJSON_ERR_INVALID_NUMBER, pp->total_offset, pp->line, pp->column,
                                     "expected exponent digits");
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                    break;
                case BJSON_PRIV_NUM_EXP_FIRST:
                    if (c >= '0' && c <= '9') { pp->tok_sub = BJSON_PRIV_NUM_EXP; consume = true; }
                    else {
                        bjson_priv_set_error(err, BJSON_ERR_INVALID_NUMBER, pp->total_offset, pp->line, pp->column,
                                     "expected digit after exponent sign");
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                    break;
                case BJSON_PRIV_NUM_EXP:
                    if (c >= '0' && c <= '9') { consume = true; }
                    break;
            }

            if (consume) {
                (void)bj_pp_consume_char(pp);
                if (!bj_pp_scratch_push(pp, c, err)) {
                    out_ev->type = BJSON_EV_ERROR;
                    return BJSON_EV_ERROR;
                }
                continue;
            }

            /* Delimiter reached: finalize number without consuming `c` */
            if (!bj_pp_finalize_number(pp, out_ev, err)) {
                out_ev->type = BJSON_EV_ERROR;
                return BJSON_EV_ERROR;
            }
            pp->tok_mode = BJSON_PRIV_TOK_IDLE;
            bj_pp_complete_value(pp);
            return out_ev->type;
        }

        /* -----------------------------------------------------------------
         * BJSON_PRIV_TOK_IDLE: Skip whitespace/comments & dispatch container state
         * ----------------------------------------------------------------- */
        char c = bj_pp_consume_char(pp);
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            continue;
        }
        if (c == '/' && pp->opts.allow_comments) {
            pp->tok_mode = BJSON_PRIV_TOK_COMMENT;
            pp->tok_sub  = 0;
            continue;
        }

        if (pp->depth == 0) {
            bool emitted = false;
            if (!bj_pp_begin_value_token(pp, c, out_ev, &emitted, err)) {
                out_ev->type = BJSON_EV_ERROR;
                return BJSON_EV_ERROR;
            }
            if (emitted) return out_ev->type;
            continue;
        }

        size_t top = pp->depth - 1u;
        uint8_t kind = pp->stack_kinds[top];
        uint8_t st   = pp->stack_states[top];

        if (kind == BJSON_PRIV_STACK_OBJ) {
            if (st == BJSON_PRIV_OBJ_FIRST_KEY_OR_END || st == BJSON_PRIV_OBJ_NEXT_KEY) {
                if (c == '}' && (st == BJSON_PRIV_OBJ_FIRST_KEY_OR_END || pp->opts.allow_trailing_commas)) {
                    pp->depth--;
                    bj_pp_complete_value(pp);
                    out_ev->type = BJSON_EV_OBJECT_END;
                    return BJSON_EV_OBJECT_END;
                }
                if (c == '"') {
                    pp->tok_mode         = BJSON_PRIV_TOK_STRING_KEY;
                    pp->tok_sub          = BJSON_PRIV_STR_NORMAL;
                    pp->scratch_len      = 0;
                    pp->u_high_surrogate = 0;
                    pp->utf8_need        = 0;
                    continue;
                }
                bjson_priv_set_error(err, BJSON_ERR_SYNTAX, pp->total_offset - 1u, pp->line, pp->column - 1u,
                             "expected object key string");
                out_ev->type = BJSON_EV_ERROR;
                return BJSON_EV_ERROR;
            }
            if (st == BJSON_PRIV_OBJ_EXPECT_COLON) {
                if (c != ':') {
                    bjson_priv_set_error(err, BJSON_ERR_SYNTAX, pp->total_offset - 1u, pp->line, pp->column - 1u,
                                 "expected ':' after object key");
                    out_ev->type = BJSON_EV_ERROR;
                    return BJSON_EV_ERROR;
                }
                pp->stack_states[top] = BJSON_PRIV_OBJ_EXPECT_VAL;
                continue;
            }
            if (st == BJSON_PRIV_OBJ_EXPECT_VAL) {
                bool emitted = false;
                if (!bj_pp_begin_value_token(pp, c, out_ev, &emitted, err)) {
                    out_ev->type = BJSON_EV_ERROR;
                    return BJSON_EV_ERROR;
                }
                if (emitted) return out_ev->type;
                continue;
            }
            /* BJSON_PRIV_OBJ_AFTER_VAL */
            if (c == ',') {
                pp->stack_states[top] = BJSON_PRIV_OBJ_NEXT_KEY;
                continue;
            }
            if (c == '}') {
                pp->depth--;
                bj_pp_complete_value(pp);
                out_ev->type = BJSON_EV_OBJECT_END;
                return BJSON_EV_OBJECT_END;
            }
            bjson_priv_set_error(err, BJSON_ERR_SYNTAX, pp->total_offset - 1u, pp->line, pp->column - 1u,
                         "expected ',' or '}' in object");
            out_ev->type = BJSON_EV_ERROR;
            return BJSON_EV_ERROR;
        } else {
            /* BJSON_PRIV_STACK_ARR */
            if (st == BJSON_PRIV_ARR_FIRST_VAL_OR_END || st == BJSON_PRIV_ARR_NEXT_VAL) {
                if (c == ']' && (st == BJSON_PRIV_ARR_FIRST_VAL_OR_END || pp->opts.allow_trailing_commas)) {
                    pp->depth--;
                    bj_pp_complete_value(pp);
                    out_ev->type = BJSON_EV_ARRAY_END;
                    return BJSON_EV_ARRAY_END;
                }
                bool emitted = false;
                if (!bj_pp_begin_value_token(pp, c, out_ev, &emitted, err)) {
                    out_ev->type = BJSON_EV_ERROR;
                    return BJSON_EV_ERROR;
                }
                if (emitted) return out_ev->type;
                continue;
            }
            /* BJSON_PRIV_ARR_AFTER_VAL */
            if (c == ',') {
                pp->stack_states[top] = BJSON_PRIV_ARR_NEXT_VAL;
                continue;
            }
            if (c == ']') {
                pp->depth--;
                bj_pp_complete_value(pp);
                out_ev->type = BJSON_EV_ARRAY_END;
                return BJSON_EV_ARRAY_END;
            }
            bjson_priv_set_error(err, BJSON_ERR_SYNTAX, pp->total_offset - 1u, pp->line, pp->column - 1u,
                         "expected ',' or ']' in array");
            out_ev->type = BJSON_EV_ERROR;
            return BJSON_EV_ERROR;
        }
    }
}

/* -------------------------------------------------------------------------
 * 2B. Incremental Push DOM `stream_parser` (`bjson_stream_parser_t`)
 * ------------------------------------------------------------------------- */
static bool bj_sp_push_dom_node(bjson_stream_parser_t *sp, bjson_value_t *node, bjson_error_t *err) {
    if (sp->dom_depth == sp->dom_cap) {
        size_t ncap = (sp->dom_cap == 0) ? 16u : (sp->dom_cap * 2u);
        bjson_value_t **ns = (bjson_value_t **)bj_alloc(
            sp->pull.alloc, ncap * sizeof(bjson_value_t *), BJSON_DEFAULT_ALIGN);
        if (!ns) {
            bjson_priv_set_error(err, BJSON_ERR_OOM, sp->pull.total_offset, sp->pull.line, sp->pull.column, "out of memory");
            return false;
        }
        if (sp->dom_depth > 0) memcpy(ns, sp->dom_stack, sp->dom_depth * sizeof(bjson_value_t *));
        if (sp->dom_stack) {
            bj_free(sp->pull.alloc, sp->dom_stack, sp->dom_cap * sizeof(bjson_value_t *), BJSON_DEFAULT_ALIGN);
        }
        sp->dom_stack = ns;
        sp->dom_cap   = ncap;
    }
    sp->dom_stack[sp->dom_depth++] = node;
    return true;
}

/* Allocate or select destination `bjson_value_t *` for the next value event */
static bjson_value_t *bj_sp_acquire_value_slot(bjson_stream_parser_t *sp, bjson_error_t *err) {
    if (sp->dom_depth == 0) {
        bjson_value_init(&sp->root, sp->dom_alloc);
        sp->has_root = true;
        return &sp->root;
    }
    bjson_value_t *parent = sp->dom_stack[sp->dom_depth - 1u];
    if (parent->kind == BJSON_KIND_ARRAY) {
        bjson_value_t *el = bjson_arr_push_new(parent);
        if (!el) {
            bjson_priv_set_error(err, BJSON_ERR_OOM, sp->pull.total_offset, sp->pull.line, sp->pull.column, "out of memory");
        }
        return el;
    }
    /* Object parent: insert/overwrite using `pending_key` */
    const char *kstr = bjson_str_cstr(&sp->pending_key);
    size_t klen = sp->pending_key.len;
    bjson_value_t *slot = bjson_obj_set_slot_n(parent, kstr, klen);
    bjson_priv_str_destroy(sp->pull.alloc, &sp->pending_key);
    sp->has_pending_key = false;
    if (!slot) {
        bjson_priv_set_error(err, BJSON_ERR_OOM, sp->pull.total_offset, sp->pull.line, sp->pull.column, "out of memory");
        return NULL;
    }
    bjson_set_null(slot);
    return slot;
}

static bool bj_sp_pump(bjson_stream_parser_t *sp, bjson_error_t *err) {
    for (;;) {
        bjson_event_t ev;
        bjson_event_type_t et = bjson_pull_next(&sp->pull, &ev, err);
        switch (et) {
            case BJSON_EV_NEED_MORE:
            case BJSON_EV_DONE:
                return true;
            case BJSON_EV_ERROR:
                return false;
            case BJSON_EV_KEY:
                if (sp->has_pending_key) {
                    bjson_priv_str_destroy(sp->pull.alloc, &sp->pending_key);
                }
                if (!bjson_priv_str_init_n(sp->pull.alloc, &sp->pending_key, ev.as.str.ptr, ev.as.str.len)) {
                    bjson_priv_set_error(err, BJSON_ERR_OOM, sp->pull.total_offset, sp->pull.line, sp->pull.column,
                                 "out of memory");
                    return false;
                }
                sp->has_pending_key = true;
                break;
            case BJSON_EV_OBJECT_BEGIN: {
                bjson_value_t *slot = bj_sp_acquire_value_slot(sp, err);
                if (!slot) return false;
                bjson_set_object(slot, 0);
                if (!bj_sp_push_dom_node(sp, slot, err)) return false;
                break;
            }
            case BJSON_EV_ARRAY_BEGIN: {
                bjson_value_t *slot = bj_sp_acquire_value_slot(sp, err);
                if (!slot) return false;
                bjson_set_array(slot, 0);
                if (!bj_sp_push_dom_node(sp, slot, err)) return false;
                break;
            }
            case BJSON_EV_OBJECT_END:
            case BJSON_EV_ARRAY_END:
                if (sp->dom_depth > 0) sp->dom_depth--;
                break;
            case BJSON_EV_NULL: {
                bjson_value_t *slot = bj_sp_acquire_value_slot(sp, err);
                if (!slot) return false;
                bjson_set_null(slot);
                break;
            }
            case BJSON_EV_BOOL: {
                bjson_value_t *slot = bj_sp_acquire_value_slot(sp, err);
                if (!slot) return false;
                bjson_set_bool(slot, ev.as.b);
                break;
            }
            case BJSON_EV_INT64: {
                bjson_value_t *slot = bj_sp_acquire_value_slot(sp, err);
                if (!slot) return false;
                bjson_set_int64(slot, ev.as.i64);
                break;
            }
            case BJSON_EV_UINT64: {
                bjson_value_t *slot = bj_sp_acquire_value_slot(sp, err);
                if (!slot) return false;
                bjson_set_uint64(slot, ev.as.u64);
                break;
            }
            case BJSON_EV_DOUBLE: {
                bjson_value_t *slot = bj_sp_acquire_value_slot(sp, err);
                if (!slot) return false;
                bjson_set_double(slot, ev.as.f64);
                break;
            }
            case BJSON_EV_STRING: {
                bjson_value_t *slot = bj_sp_acquire_value_slot(sp, err);
                if (!slot) return false;
                if (!bjson_set_string_n(slot, ev.as.str.ptr, ev.as.str.len)) {
                    bjson_priv_set_error(err, BJSON_ERR_OOM, sp->pull.total_offset, sp->pull.line, sp->pull.column,
                                 "out of memory");
                    return false;
                }
                break;
            }
        }
    }
}

BJSON_API bool bjson_stream_parser_init(
    bjson_stream_parser_t    *sp,
    const bjson_parse_opts_t *opts,
    bjson_alloc_t            *dom_alloc,
    bjson_alloc_t            *parser_alloc)
{
    if (!sp) return false;
    memset(sp, 0, sizeof(*sp));
    sp->dom_alloc = bj_resolve_alloc(dom_alloc);
    bjson_alloc_t *pa = bj_resolve_alloc(parser_alloc ? parser_alloc : sp->dom_alloc);
    if (!bjson_pull_init(&sp->pull, opts, pa)) return false;
    bjson_value_init(&sp->root, sp->dom_alloc);
    return true;
}

BJSON_API void bjson_stream_parser_reset(bjson_stream_parser_t *sp, bjson_alloc_t *new_dom_alloc) {
    if (!sp) return;
    if (sp->has_root) {
        bjson_value_destroy(&sp->root);
        sp->has_root = false;
    }
    if (sp->has_pending_key) {
        bjson_priv_str_destroy(sp->pull.alloc, &sp->pending_key);
        sp->has_pending_key = false;
    }
    if (new_dom_alloc) {
        sp->dom_alloc = bj_resolve_alloc(new_dom_alloc);
    }
    bjson_value_init(&sp->root, sp->dom_alloc);
    sp->dom_depth = 0;
    bjson_pull_reset(&sp->pull);
}

BJSON_API void bjson_stream_parser_destroy(bjson_stream_parser_t *sp) {
    if (!sp) return;
    if (sp->has_root) {
        bjson_value_destroy(&sp->root);
    }
    if (sp->has_pending_key) {
        bjson_priv_str_destroy(sp->pull.alloc, &sp->pending_key);
    }
    if (sp->dom_stack) {
        bj_free(sp->pull.alloc, sp->dom_stack, sp->dom_cap * sizeof(bjson_value_t *), BJSON_DEFAULT_ALIGN);
    }
    bjson_pull_destroy(&sp->pull);
    memset(sp, 0, sizeof(*sp));
}

BJSON_API size_t bjson_stream_parser_write_some(
    bjson_stream_parser_t *sp,
    const char            *data,
    size_t                 len,
    bjson_error_t         *err)
{
    bjson_error_clear(err);
    if (!sp || (len > 0 && !data)) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "invalid arguments to bjson_stream_parser_write_some");
        return 0;
    }
    if (sp->pull.doc_done || len == 0) return 0;
    bjson_pull_feed(&sp->pull, data, len);
    if (!bj_sp_pump(sp, err)) {
        return sp->pull.chunk_pos;
    }
    return sp->pull.chunk_pos;
}

/* Consume trailing whitespace (and optional comments) after root value in `write` mode */
static bool bj_skip_trailing_ws(bjson_pull_parser_t *sp_pull, const char *rem, size_t rem_len, bjson_error_t *err) {
    size_t i = 0;
    while (i < rem_len) {
        /* Continue an already-open trailing comment if split across chunks */
        if (sp_pull->tok_mode == BJSON_PRIV_TOK_COMMENT) {
            char c = rem[i++];
            sp_pull->total_offset++;
            if (c == '\n') { sp_pull->line++; sp_pull->column = 1u; } else { sp_pull->column++; }
            if (sp_pull->tok_sub == 0u) {
                if (c == '/')      sp_pull->tok_sub = 1u;
                else if (c == '*') sp_pull->tok_sub = 2u;
                else {
                    bjson_priv_set_error(err, BJSON_ERR_TRAILING_DATA, sp_pull->total_offset - 1u,
                                 sp_pull->line, sp_pull->column - 1u, "trailing characters after JSON document");
                    return false;
                }
            } else if (sp_pull->tok_sub == 1u) {
                if (c == '\n') sp_pull->tok_mode = BJSON_PRIV_TOK_IDLE;
            } else if (sp_pull->tok_sub == 2u) {
                if (c == '*') sp_pull->tok_sub = 3u;
            } else {
                if (c == '/')      sp_pull->tok_mode = BJSON_PRIV_TOK_IDLE;
                else if (c != '*') sp_pull->tok_sub = 2u;
            }
            continue;
        }

        char c = rem[i++];
        sp_pull->total_offset++;
        if (c == '\n') { sp_pull->line++; sp_pull->column = 1u; } else { sp_pull->column++; }

        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        if (c == '/' && sp_pull->opts.allow_comments) {
            sp_pull->tok_mode = BJSON_PRIV_TOK_COMMENT;
            sp_pull->tok_sub  = 0u;
            continue;
        }
        bjson_priv_set_error(err, BJSON_ERR_TRAILING_DATA, sp_pull->total_offset - 1u,
                     sp_pull->line, sp_pull->column - 1u,
                     "unexpected trailing character '%c' after root JSON value",
                     isprint((unsigned char)c) ? c : '?');
        return false;
    }
    return true;
}

BJSON_API bool bjson_stream_parser_write(
    bjson_stream_parser_t *sp,
    const char            *data,
    size_t                 len,
    bjson_error_t         *err)
{
    bjson_error_clear(err);
    if (!sp || (len > 0 && !data)) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "invalid arguments to bjson_stream_parser_write");
        return false;
    }
    if (len == 0) return true;

    size_t consumed = 0;
    if (!sp->pull.doc_done) {
        consumed = bjson_stream_parser_write_some(sp, data, len, err);
        if (err && err->code != BJSON_ERR_NONE) return false;
    }
    if (consumed < len) {
        return bj_skip_trailing_ws(&sp->pull, data + consumed, len - consumed, err);
    }
    return true;
}

BJSON_API bool bjson_stream_parser_finish(bjson_stream_parser_t *sp, bjson_error_t *err) {
    bjson_error_clear(err);
    if (!sp) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "null stream_parser");
        return false;
    }
    if (sp->pull.doc_done) {
        /* Reject unclosed trailing block comment after root value */
        if (sp->pull.tok_mode == BJSON_PRIV_TOK_COMMENT && sp->pull.tok_sub != 1u) {
            bjson_priv_set_error(err, BJSON_ERR_UNEXPECTED_EOF, sp->pull.total_offset,
                         sp->pull.line, sp->pull.column, "unterminated trailing comment");
            return false;
        }
        return true;
    }
    bjson_pull_feed(&sp->pull, "", 0);
    bjson_pull_set_eof(&sp->pull);
    return bj_sp_pump(sp, err) && sp->pull.doc_done;
}

BJSON_API bool bjson_stream_parser_done(const bjson_stream_parser_t *sp) {
    return sp && sp->pull.doc_done;
}

BJSON_API bool bjson_stream_parser_release(bjson_stream_parser_t *sp, bjson_value_t *out_val) {
    if (!sp || !out_val || !sp->pull.doc_done || !sp->has_root) return false;
    *out_val = sp->root;
    sp->has_root = false;
    bjson_value_init(&sp->root, sp->dom_alloc);
    bjson_stream_parser_reset(sp, NULL);
    return true;
}

/* -------------------------------------------------------------------------
 * One-Shot Convenience Parsers (`bjson_parse_n`, `bjson_parse`, `bjson_parse_file`)
 * ------------------------------------------------------------------------- */
BJSON_API bool bjson_parse_n(
    const char               *json,
    size_t                    len,
    const bjson_parse_opts_t *opts,
    bjson_alloc_t            *dom_alloc,
    bjson_value_t            *out_val,
    bjson_error_t            *err)
{
    bjson_error_clear(err);
    if (!out_val || (len > 0 && !json)) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "invalid arguments to bjson_parse_n");
        return false;
    }
    bjson_value_init(out_val, dom_alloc);

    bjson_stream_parser_t sp;
    /* Use default heap for temporary parser scratch so DOM monotonic arena holds purely DOM nodes! */
    if (!bjson_stream_parser_init(&sp, opts, dom_alloc, bjson_default_alloc())) {
        bjson_priv_set_error(err, BJSON_ERR_OOM, 0, 0, 0, "out of memory");
        return false;
    }
    bool ok = bjson_stream_parser_write(&sp, json ? json : "", len, err) &&
              bjson_stream_parser_finish(&sp, err) &&
              bjson_stream_parser_release(&sp, out_val);
    bjson_stream_parser_destroy(&sp);
    return ok;
}

BJSON_API bool bjson_parse(
    const char               *json_cstr,
    const bjson_parse_opts_t *opts,
    bjson_alloc_t            *dom_alloc,
    bjson_value_t            *out_val,
    bjson_error_t            *err)
{
    if (!json_cstr) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "null JSON string");
        return false;
    }
    return bjson_parse_n(json_cstr, strlen(json_cstr), opts, dom_alloc, out_val, err);
}

BJSON_API bool bjson_parse_file(
    const char               *filepath,
    const bjson_parse_opts_t *opts,
    bjson_alloc_t            *dom_alloc,
    bjson_value_t            *out_val,
    bjson_error_t            *err)
{
    bjson_error_clear(err);
    if (!filepath || !out_val) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "invalid arguments to bjson_parse_file");
        return false;
    }
    bjson_value_init(out_val, dom_alloc);

    FILE *fp = fopen(filepath, "rb");
    if (!fp) {
        bjson_priv_set_error(err, BJSON_ERR_IO, 0, 0, 0, "cannot open '%s': %s", filepath, strerror(errno));
        return false;
    }

    bjson_stream_parser_t sp;
    if (!bjson_stream_parser_init(&sp, opts, dom_alloc, bjson_default_alloc())) {
        fclose(fp);
        bjson_priv_set_error(err, BJSON_ERR_OOM, 0, 0, 0, "out of memory");
        return false;
    }

    char chunk[4096];
    bool ok = true;
    for (;;) {
        size_t n = fread(chunk, 1u, sizeof(chunk), fp);
        if (n > 0) {
            if (!bjson_stream_parser_write(&sp, chunk, n, err)) {
                ok = false;
                break;
            }
        }
        if (n < sizeof(chunk)) {
            if (ferror(fp)) {
                bjson_priv_set_error(err, BJSON_ERR_IO, sp.pull.total_offset, sp.pull.line, sp.pull.column,
                             "error reading '%s'", filepath);
                ok = false;
            }
            break;
        }
    }
    fclose(fp);

    if (ok) {
        ok = bjson_stream_parser_finish(&sp, err) &&
             bjson_stream_parser_release(&sp, out_val);
    }
    bjson_stream_parser_destroy(&sp);
    return ok;
}
/* --- End bjson_parser.c --- */

/* --- Begin bjson_serialize_ptr.c --- */
/*
 * bjson_serialize_ptr.c - Non-recursive streaming serializer & RFC 6901 JSON Pointer
 */


/* =========================================================================
 * 1. Compact & Pretty Streaming Serializer (`bjson_serializer_t`)
 * ========================================================================= */
static bool bj_ser_push_frame(bjson_serializer_t *ser, const bjson_value_t *v) {
    if (ser->depth == ser->stack_cap) {
        size_t ncap = (ser->stack_cap == 0) ? 16u : (ser->stack_cap * 2u);
        bjson_ser_frame_t *ns = (bjson_ser_frame_t *)bj_alloc(
            ser->alloc, ncap * sizeof(bjson_ser_frame_t), BJSON_DEFAULT_ALIGN);
        if (!ns) {
            ser->failed = true;
            bjson_priv_set_error(&ser->err, BJSON_ERR_OOM, 0, 0, 0, "out of memory in serializer");
            return false;
        }
        if (ser->depth > 0) memcpy(ns, ser->stack, ser->depth * sizeof(bjson_ser_frame_t));
        if (ser->stack) {
            bj_free(ser->alloc, ser->stack, ser->stack_cap * sizeof(bjson_ser_frame_t), BJSON_DEFAULT_ALIGN);
        }
        ser->stack     = ns;
        ser->stack_cap = ncap;
    }
    ser->stack[ser->depth].val   = v;
    ser->stack[ser->depth].index = 0;
    ser->stack[ser->depth].stage = 0;
    ser->depth++;
    return true;
}

static void bj_ser_queue_token(bjson_serializer_t *ser, const char *s, size_t len) {
    memcpy(ser->token_buf, s, len);
    ser->token_len = len;
    ser->token_pos = 0;
}

static void bj_ser_begin_string(bjson_serializer_t *ser, const char *ptr, size_t len) {
    bj_ser_queue_token(ser, "\"", 1u);
    ser->in_string = true;
    ser->str_ptr   = ptr ? ptr : "";
    ser->str_len   = len;
    ser->str_pos   = 0;
}

BJSON_API bool bjson_serializer_init(
    bjson_serializer_t     *ser,
    const bjson_value_t    *root,
    const bjson_ser_opts_t *opts,
    bjson_alloc_t          *alloc)
{
    if (!ser) return false;
    memset(ser, 0, sizeof(*ser));
    ser->alloc = bj_resolve_alloc(alloc);
    if (opts) {
        ser->opts = *opts;
    }
    if (ser->opts.indent_width == 0) ser->opts.indent_width = 2u;
    if (ser->opts.indent_char == '\0') ser->opts.indent_char = ' ';

    if (root) {
        return bjson_serializer_reset(ser, root);
    }
    ser->finished = true;
    return true;
}

BJSON_API bool bjson_serializer_reset(bjson_serializer_t *ser, const bjson_value_t *root) {
    if (!ser || !root) return false;
    ser->depth          = 0;
    ser->token_len      = 0;
    ser->token_pos      = 0;
    ser->pending_indent = 0;
    ser->str_ptr        = NULL;
    ser->str_len        = 0;
    ser->str_pos        = 0;
    ser->in_string      = false;
    ser->finished       = false;
    ser->failed         = false;
    bjson_error_clear(&ser->err);
    return bj_ser_push_frame(ser, root);
}

BJSON_API void bjson_serializer_destroy(bjson_serializer_t *ser) {
    if (!ser) return;
    if (ser->stack) {
        bj_free(ser->alloc, ser->stack, ser->stack_cap * sizeof(bjson_ser_frame_t), BJSON_DEFAULT_ALIGN);
    }
    memset(ser, 0, sizeof(*ser));
}

BJSON_API bool bjson_serializer_done(const bjson_serializer_t *ser) {
    return ser && ser->finished;
}

static bool bj_ser_step_ast(bjson_serializer_t *ser) {
    if (ser->depth == 0) {
        ser->finished = true;
        return true;
    }

    bjson_ser_frame_t *fr = &ser->stack[ser->depth - 1u];
    const bjson_value_t *v = fr->val;
    const bool pretty = ser->opts.pretty;
    const size_t ind_w = ser->opts.indent_width;

    if (!v || v->kind == BJSON_KIND_NULL) {
        ser->depth--;
        bj_ser_queue_token(ser, "null", 4u);
        return true;
    }

    switch (v->kind) {
        case BJSON_KIND_NULL:
            ser->depth--;
            bj_ser_queue_token(ser, "null", 4u);
            return true;

        case BJSON_KIND_BOOL:
            ser->depth--;
            if (v->as.b) bj_ser_queue_token(ser, "true", 4u);
            else         bj_ser_queue_token(ser, "false", 5u);
            return true;

        case BJSON_KIND_INT64: {
            ser->depth--;
            int n = snprintf(ser->token_buf, sizeof(ser->token_buf), "%lld", (long long)v->as.i64);
            ser->token_len = (n > 0) ? (size_t)n : 0;
            ser->token_pos = 0;
            return true;
        }

        case BJSON_KIND_UINT64: {
            ser->depth--;
            int n = snprintf(ser->token_buf, sizeof(ser->token_buf), "%llu", (unsigned long long)v->as.u64);
            ser->token_len = (n > 0) ? (size_t)n : 0;
            ser->token_pos = 0;
            return true;
        }

        case BJSON_KIND_DOUBLE: {
            ser->depth--;
            if (!isfinite(v->as.f64)) {
                ser->failed = true;
                bjson_priv_set_error(&ser->err, BJSON_ERR_NONFINITE_NUMBER, 0, 0, 0,
                             "cannot serialize NaN or Infinity in RFC 8259 JSON");
                return false;
            }
            double val = (v->as.f64 == 0.0) ? 0.0 : v->as.f64;
            int n = snprintf(ser->token_buf, sizeof(ser->token_buf) - 4u, "%.17g", val);
            size_t len = (n > 0) ? (size_t)n : 0;
            bool has_dot_or_exp = false;
            for (size_t i = 0; i < len; ++i) {
                char c = ser->token_buf[i];
                if (c == '.' || c == 'e' || c == 'E') {
                    has_dot_or_exp = true;
                    break;
                }
            }
            if (!has_dot_or_exp) {
                ser->token_buf[len++] = '.';
                ser->token_buf[len++] = '0';
                ser->token_buf[len]   = '\0';
            }
            ser->token_len = len;
            ser->token_pos = 0;
            return true;
        }

        case BJSON_KIND_STRING:
            ser->depth--;
            bj_ser_begin_string(ser, bjson_str_cstr(&v->as.str), v->as.str.len);
            return true;

        case BJSON_KIND_ARRAY: {
            const bjson_array_t *arr = &v->as.arr;
            if (fr->stage == 0) {
                if (arr->size == 0) {
                    ser->depth--;
                    bj_ser_queue_token(ser, "[]", 2u);
                    return true;
                }
                fr->stage = 1u;
                fr->index = 0;
                if (pretty) {
                    bj_ser_queue_token(ser, "[\n", 2u);
                    ser->pending_indent = ser->depth * ind_w;
                } else {
                    bj_ser_queue_token(ser, "[", 1u);
                }
                return true;
            }
            if (fr->stage == 1u) {
                fr->stage = 2u;
                return bj_ser_push_frame(ser, &arr->items[fr->index]);
            }
            if (fr->stage == 2u) {
                fr->index++;
                if (fr->index < arr->size) {
                    fr->stage = 1u;
                    if (pretty) {
                        bj_ser_queue_token(ser, ",\n", 2u);
                        ser->pending_indent = ser->depth * ind_w;
                    } else {
                        bj_ser_queue_token(ser, ",", 1u);
                    }
                    return true;
                }
                if (!pretty) {
                    ser->depth--;
                    bj_ser_queue_token(ser, "]", 1u);
                    return true;
                }
                fr->stage = 3u;
                bj_ser_queue_token(ser, "\n", 1u);
                ser->pending_indent = (ser->depth - 1u) * ind_w;
                return true;
            }
            /* stage 3: closing ']' after pretty newline + indent */
            ser->depth--;
            bj_ser_queue_token(ser, "]", 1u);
            return true;
        }

        case BJSON_KIND_OBJECT: {
            const bjson_object_t *obj = &v->as.obj;
            if (fr->stage == 0) {
                if (obj->size == 0) {
                    ser->depth--;
                    bj_ser_queue_token(ser, "{}", 2u);
                    return true;
                }
                fr->stage = 1u;
                fr->index = 0;
                if (pretty) {
                    bj_ser_queue_token(ser, "{\n", 2u);
                    ser->pending_indent = ser->depth * ind_w;
                } else {
                    bj_ser_queue_token(ser, "{", 1u);
                }
                return true;
            }
            if (fr->stage == 1u) {
                fr->stage = 2u;
                const bjson_string_t *k = &obj->entries[fr->index].key;
                bj_ser_begin_string(ser, bjson_str_cstr(k), k->len);
                return true;
            }
            if (fr->stage == 2u) {
                fr->stage = 3u;
                if (pretty) bj_ser_queue_token(ser, ": ", 2u);
                else        bj_ser_queue_token(ser, ":", 1u);
                return bj_ser_push_frame(ser, &obj->entries[fr->index].val);
            }
            if (fr->stage == 3u) {
                fr->index++;
                if (fr->index < obj->size) {
                    fr->stage = 1u;
                    if (pretty) {
                        bj_ser_queue_token(ser, ",\n", 2u);
                        ser->pending_indent = ser->depth * ind_w;
                    } else {
                        bj_ser_queue_token(ser, ",", 1u);
                    }
                    return true;
                }
                if (!pretty) {
                    ser->depth--;
                    bj_ser_queue_token(ser, "}", 1u);
                    return true;
                }
                fr->stage = 4u;
                bj_ser_queue_token(ser, "\n", 1u);
                ser->pending_indent = (ser->depth - 1u) * ind_w;
                return true;
            }
            /* stage 4: closing '}' after pretty newline + indent */
            ser->depth--;
            bj_ser_queue_token(ser, "}", 1u);
            return true;
        }
    }
    return false;
}

BJSON_API bool bjson_serializer_read(
    bjson_serializer_t *ser,
    char               *out_buf,
    size_t              out_cap,
    size_t             *out_written,
    bjson_error_t      *err)
{
    if (out_written) *out_written = 0;
    bjson_error_clear(err);
    if (!ser || (out_cap > 0 && !out_buf)) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "invalid arguments to bjson_serializer_read");
        return false;
    }
    if (ser->failed) {
        if (err) *err = ser->err;
        return false;
    }
    if (out_cap == 0 || ser->finished) {
        return true;
    }

    size_t pos = 0;
    while (pos < out_cap) {
        /* 1. Drain pending `token_buf` */
        if (ser->token_pos < ser->token_len) {
            size_t avail = ser->token_len - ser->token_pos;
            size_t room  = out_cap - pos;
            size_t n     = (avail < room) ? avail : room;
            memcpy(out_buf + pos, ser->token_buf + ser->token_pos, n);
            pos            += n;
            ser->token_pos += n;
            continue;
        }

        /* 2. Drain pending indentation spaces */
        if (ser->pending_indent > 0) {
            size_t room = out_cap - pos;
            size_t n    = (ser->pending_indent < room) ? ser->pending_indent : room;
            memset(out_buf + pos, ser->opts.indent_char, n);
            pos                 += n;
            ser->pending_indent -= n;
            continue;
        }

        /* 3. Drain active string body with RFC 8259 escaping */
        if (ser->in_string) {
            if (ser->str_pos >= ser->str_len) {
                ser->in_string = false;
                bj_ser_queue_token(ser, "\"", 1u);
                continue;
            }
            uint8_t uc = (uint8_t)ser->str_ptr[ser->str_pos++];
            if (uc >= 0x20u && uc != '"' && uc != '\\') {
                out_buf[pos++] = (char)uc;
                continue;
            }
            switch (uc) {
                case '"':  bj_ser_queue_token(ser, "\\\"", 2u); break;
                case '\\': bj_ser_queue_token(ser, "\\\\", 2u); break;
                case '\b': bj_ser_queue_token(ser, "\\b",  2u); break;
                case '\f': bj_ser_queue_token(ser, "\\f",  2u); break;
                case '\n': bj_ser_queue_token(ser, "\\n",  2u); break;
                case '\r': bj_ser_queue_token(ser, "\\r",  2u); break;
                case '\t': bj_ser_queue_token(ser, "\\t",  2u); break;
                default: {
                    static const char k_hex[16] = {
                        '0','1','2','3','4','5','6','7','8','9','a','b','c','d','e','f'
                    };
                    char esc[6] = { '\\', 'u', '0', '0', k_hex[(uc >> 4u) & 0xFu], k_hex[uc & 0xFu] };
                    bj_ser_queue_token(ser, esc, 6u);
                    break;
                }
            }
            continue;
        }

        /* 4. Advance AST frame */
        if (!bj_ser_step_ast(ser)) {
            if (err) *err = ser->err;
            if (out_written) *out_written = pos;
            return false;
        }
        if (ser->finished) break;
    }

    if (out_written) *out_written = pos;
    return true;
}

BJSON_API char *bjson_serialize(
    const bjson_value_t    *root,
    const bjson_ser_opts_t *opts,
    bjson_alloc_t          *alloc,
    size_t                 *out_len,
    bjson_error_t          *err)
{
    if (out_len) *out_len = 0;
    bjson_error_clear(err);
    if (!root) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "null root value");
        return NULL;
    }

    bjson_alloc_t *a = bj_resolve_alloc(alloc);
    bjson_serializer_t ser;
    if (!bjson_serializer_init(&ser, root, opts, bjson_default_alloc())) {
        bjson_priv_set_error(err, BJSON_ERR_OOM, 0, 0, 0, "out of memory");
        return NULL;
    }

    size_t cap = 256u;
    size_t len = 0;
    char *buf = (char *)bj_alloc(a, cap, 1u);
    if (!buf) {
        bjson_serializer_destroy(&ser);
        bjson_priv_set_error(err, BJSON_ERR_OOM, 0, 0, 0, "out of memory");
        return NULL;
    }

    while (!bjson_serializer_done(&ser)) {
        if (len + 64u >= cap) {
            size_t ncap = cap * 2u;
            char *nb = (char *)bj_alloc(a, ncap, 1u);
            if (!nb) {
                bj_free(a, buf, cap, 1u);
                bjson_serializer_destroy(&ser);
                bjson_priv_set_error(err, BJSON_ERR_OOM, 0, 0, 0, "out of memory");
                return NULL;
            }
            memcpy(nb, buf, len);
            bj_free(a, buf, cap, 1u);
            buf = nb;
            cap = ncap;
        }
        size_t got = 0;
        if (!bjson_serializer_read(&ser, buf + len, cap - len - 1u, &got, err)) {
            bj_free(a, buf, cap, 1u);
            bjson_serializer_destroy(&ser);
            return NULL;
        }
        len += got;
    }

    bjson_serializer_destroy(&ser);

    /* Shrink/copy to exact `len + 1` so caller freeing `len + 1` bytes matches exact allocation size */
    char *exact = (char *)bj_alloc(a, len + 1u, 1u);
    if (!exact) {
        bj_free(a, buf, cap, 1u);
        bjson_priv_set_error(err, BJSON_ERR_OOM, 0, 0, 0, "out of memory");
        return NULL;
    }
    if (len > 0) memcpy(exact, buf, len);
    exact[len] = '\0';
    bj_free(a, buf, cap, 1u);
    if (out_len) *out_len = len;
    return exact;
}

BJSON_API bool bjson_serialize_fp(
    const bjson_value_t    *root,
    const bjson_ser_opts_t *opts,
    FILE                   *fp,
    bjson_error_t          *err)
{
    bjson_error_clear(err);
    if (!root || !fp) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "invalid arguments to bjson_serialize_fp");
        return false;
    }
    bjson_serializer_t ser;
    if (!bjson_serializer_init(&ser, root, opts, bjson_default_alloc())) {
        bjson_priv_set_error(err, BJSON_ERR_OOM, 0, 0, 0, "out of memory");
        return false;
    }

    char chunk[4096];
    bool ok = true;
    while (!bjson_serializer_done(&ser)) {
        size_t got = 0;
        if (!bjson_serializer_read(&ser, chunk, sizeof(chunk), &got, err)) {
            ok = false;
            break;
        }
        if (got > 0 && fwrite(chunk, 1u, got, fp) != got) {
            bjson_priv_set_error(err, BJSON_ERR_IO, 0, 0, 0, "fwrite failed during JSON serialization");
            ok = false;
            break;
        }
    }
    bjson_serializer_destroy(&ser);
    return ok;
}

/* =========================================================================
 * 2. RFC 6901 JSON Pointer (`"/a/b/0"`)
 * ========================================================================= */
/* Unescape one RFC 6901 reference token (`~1` -> `/`, `~0` -> `~`) */
static bool bj_unescape_pointer_token(
    bjson_alloc_t *alloc,
    const char    *raw,
    size_t         raw_len,
    char          *stack_buf,
    size_t         stack_cap,
    char         **out_ptr,
    size_t        *out_len,
    size_t        *out_heap_cap,
    bjson_error_t *err)
{
    *out_heap_cap = 0;
    char *dst = stack_buf;
    if (raw_len + 1u > stack_cap) {
        dst = (char *)bj_alloc(alloc, raw_len + 1u, 1u);
        if (!dst) {
            bjson_priv_set_error(err, BJSON_ERR_OOM, 0, 0, 0, "out of memory");
            return false;
        }
        *out_heap_cap = raw_len + 1u;
    }

    size_t w = 0;
    for (size_t i = 0; i < raw_len; ++i) {
        if (raw[i] == '~') {
            if (i + 1u >= raw_len || (raw[i + 1u] != '0' && raw[i + 1u] != '1')) {
                if (*out_heap_cap > 0) bj_free(alloc, dst, *out_heap_cap, 1u);
                bjson_priv_set_error(err, BJSON_ERR_INVALID_POINTER, i, 0, 0,
                             "invalid '~' escape in RFC 6901 JSON Pointer (must be ~0 or ~1)");
                return false;
            }
            dst[w++] = (raw[i + 1u] == '1') ? '/' : '~';
            i++;
        } else {
            dst[w++] = raw[i];
        }
    }
    dst[w] = '\0';
    *out_ptr = dst;
    *out_len = w;
    return true;
}

/* Strict RFC 6901 array index parser: `"0"` or `[1-9][0-9]*` (rejects leading zeros like `"01"`) */
static bool bj_parse_array_index(const char *tok, size_t len, size_t *out_idx) {
    if (len == 0) return false;
    if (len == 1u && tok[0] == '0') {
        *out_idx = 0;
        return true;
    }
    if (tok[0] < '1' || tok[0] > '9') return false;
    size_t acc = 0;
    for (size_t i = 0; i < len; ++i) {
        if (tok[i] < '0' || tok[i] > '9') return false;
        size_t d = (size_t)(tok[i] - '0');
        if (acc > (SIZE_MAX - d) / 10u) return false;
        acc = acc * 10u + d;
    }
    *out_idx = acc;
    return true;
}

BJSON_API const bjson_value_t *bjson_find_pointer(
    const bjson_value_t *root,
    const char          *pointer,
    bjson_error_t       *err)
{
    bjson_error_clear(err);
    if (!root || !pointer) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "null root or JSON Pointer");
        return NULL;
    }
    if (pointer[0] == '\0') {
        return root;
    }
    if (pointer[0] != '/') {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_POINTER, 0, 0, 0,
                     "non-empty RFC 6901 JSON Pointer must begin with '/'");
        return NULL;
    }

    const bjson_value_t *cur = root;
    const char *p = pointer + 1;
    bjson_alloc_t *a = bjson_default_alloc();

    for (;;) {
        const char *slash = strchr(p, '/');
        size_t raw_len = slash ? (size_t)(slash - p) : strlen(p);

        char sbuf[128];
        char *tok = NULL;
        size_t tok_len = 0;
        size_t heap_cap = 0;
        if (!bj_unescape_pointer_token(a, p, raw_len, sbuf, sizeof(sbuf), &tok, &tok_len, &heap_cap, err)) {
            return NULL;
        }

        if (cur->kind == BJSON_KIND_OBJECT) {
            const bjson_value_t *next = bjson_obj_get_n(cur, tok, tok_len);
            if (heap_cap > 0) bj_free(a, tok, heap_cap, 1u);
            if (!next) {
                bjson_priv_set_error(err, BJSON_ERR_NOT_FOUND, 0, 0, 0, "object key not found at JSON Pointer");
                return NULL;
            }
            cur = next;
        } else if (cur->kind == BJSON_KIND_ARRAY) {
            size_t idx = 0;
            bool valid_idx = bj_parse_array_index(tok, tok_len, &idx);
            if (heap_cap > 0) bj_free(a, tok, heap_cap, 1u);
            if (!valid_idx) {
                bjson_priv_set_error(err, BJSON_ERR_INVALID_POINTER, 0, 0, 0,
                             "invalid RFC 6901 array index token");
                return NULL;
            }
            if (idx >= cur->as.arr.size) {
                bjson_priv_set_error(err, BJSON_ERR_INDEX_OUT_OF_RANGE, 0, 0, 0,
                             "array index %zu out of range (size %zu)", idx, cur->as.arr.size);
                return NULL;
            }
            cur = &cur->as.arr.items[idx];
        } else {
            if (heap_cap > 0) bj_free(a, tok, heap_cap, 1u);
            bjson_priv_set_error(err, BJSON_ERR_TYPE_MISMATCH, 0, 0, 0,
                         "cannot traverse scalar value with JSON Pointer");
            return NULL;
        }

        if (!slash) return cur;
        p = slash + 1;
    }
}

BJSON_API bjson_value_t *bjson_find_pointer_mut(
    bjson_value_t *root,
    const char    *pointer,
    bjson_error_t *err)
{
    return (bjson_value_t *)(uintptr_t)bjson_find_pointer(root, pointer, err);
}

BJSON_API bjson_value_t *bjson_set_pointer(
    bjson_value_t *root,
    const char    *pointer,
    bjson_error_t *err)
{
    bjson_error_clear(err);
    if (!root || !pointer) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "null root or JSON Pointer");
        return NULL;
    }
    if (pointer[0] == '\0') {
        return root;
    }
    if (pointer[0] != '/') {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_POINTER, 0, 0, 0,
                     "non-empty RFC 6901 JSON Pointer must begin with '/'");
        return NULL;
    }

    bjson_value_t *cur = root;
    const char *p = pointer + 1;
    bjson_alloc_t *a = bjson_default_alloc();

    for (;;) {
        const char *slash = strchr(p, '/');
        size_t raw_len = slash ? (size_t)(slash - p) : strlen(p);

        char sbuf[128];
        char *tok = NULL;
        size_t tok_len = 0;
        size_t heap_cap = 0;
        if (!bj_unescape_pointer_token(a, p, raw_len, sbuf, sizeof(sbuf), &tok, &tok_len, &heap_cap, err)) {
            return NULL;
        }

        /* Auto-vivify `null` intermediate/root container based on token syntax */
        if (cur->kind == BJSON_KIND_NULL) {
            size_t dummy_idx = 0;
            bool is_arr_tok = (tok_len == 1u && tok[0] == '-') || bj_parse_array_index(tok, tok_len, &dummy_idx);
            if (is_arr_tok) bjson_set_array(cur, 0);
            else            bjson_set_object(cur, 0);
        }

        if (cur->kind == BJSON_KIND_OBJECT) {
            bjson_value_t *next = bjson_obj_set_slot_n(cur, tok, tok_len);
            if (heap_cap > 0) bj_free(a, tok, heap_cap, 1u);
            if (!next) {
                bjson_priv_set_error(err, BJSON_ERR_OOM, 0, 0, 0, "out of memory");
                return NULL;
            }
            cur = next;
        } else if (cur->kind == BJSON_KIND_ARRAY) {
            bool is_append = (tok_len == 1u && tok[0] == '-');
            size_t idx = 0;
            bool valid_idx = !is_append && bj_parse_array_index(tok, tok_len, &idx);
            if (heap_cap > 0) bj_free(a, tok, heap_cap, 1u);

            if (is_append || (valid_idx && idx == cur->as.arr.size)) {
                bjson_value_t *next = bjson_arr_push_new(cur);
                if (!next) {
                    bjson_priv_set_error(err, BJSON_ERR_OOM, 0, 0, 0, "out of memory");
                    return NULL;
                }
                cur = next;
            } else if (valid_idx && idx < cur->as.arr.size) {
                cur = &cur->as.arr.items[idx];
            } else if (!valid_idx) {
                bjson_priv_set_error(err, BJSON_ERR_INVALID_POINTER, 0, 0, 0,
                             "invalid RFC 6901 array index token");
                return NULL;
            } else {
                bjson_priv_set_error(err, BJSON_ERR_INDEX_OUT_OF_RANGE, 0, 0, 0,
                             "array index %zu out of range (size %zu)", idx, cur->as.arr.size);
                return NULL;
            }
        } else {
            if (heap_cap > 0) bj_free(a, tok, heap_cap, 1u);
            bjson_priv_set_error(err, BJSON_ERR_TYPE_MISMATCH, 0, 0, 0,
                         "cannot traverse scalar value with JSON Pointer");
            return NULL;
        }

        if (!slash) return cur;
        p = slash + 1;
    }
}
/* --- End bjson_serialize_ptr.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BJSON_IMPLEMENTATION_INCLUDED */
#endif /* BJSON_IMPLEMENTATION */
