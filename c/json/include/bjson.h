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
