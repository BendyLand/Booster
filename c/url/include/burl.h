/*
 * burl.h - Pure C Port of Boost.URL
 *
 * Zero-dependency ISO C11 implementation (sharing only the common
 * `booster_alloc_t` callback struct signature so `c/container` PMR arenas
 * plug directly into `c/url` without cross-header dependencies):
 *   1. Zero-Allocation RFC 3986 URI Views (`burl_view_t`):
 *      `burl_parse_uri`, `burl_parse_uri_reference`, and
 *      `burl_parse_origin_form` extracting `scheme`, `userinfo` (`user`,
 *      `password`), `host` (reg-name, IPv4, IPv6, IPvFuture), `port`, `path`,
 *      `query`, and `fragment` with zero heap allocations.
 *   2. Lazy Zero-Allocation Query Parameter & Path Segment Iterators:
 *      `burl_params_iter_t` and `burl_segments_iter_t`.
 *   3. Percent-Encoding & Decoding (`burl_pct_encode`, `burl_pct_decode`):
 *      RFC 3986 character-set presets + `application/x-www-form-urlencoded`
 *      `+`/space support and strict `%HH` validation.
 *   4. RFC 3986 Section 5.2 Reference Resolution & Section 6.2.2 Normalization:
 *      `burl_remove_dot_segments`, `burl_resolve`, `burl_normalize`, and
 *      component-based `burl_format`.
 */

#ifndef BURL_H_INCLUDED
#define BURL_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BURL_API
#  if defined(BURL_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BURL_API static __attribute__((unused))
#    else
#      define BURL_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BURL_SHARED_BUILD)
#      define BURL_API __declspec(dllexport)
#    elif defined(BURL_SHARED)
#      define BURL_API __declspec(dllimport)
#    else
#      define BURL_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BURL_API __attribute__((visibility("default")))
#  else
#    define BURL_API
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

typedef booster_alloc_t burl_alloc_t;

BURL_API burl_alloc_t *burl_default_alloc(void);

/* -------------------------------------------------------------------------
 * Zero-Allocation String View (`burl_str_t`) & Error Codes
 * ------------------------------------------------------------------------- */
typedef struct burl_str {
    const char *ptr;
    size_t      len;
} burl_str_t;

static inline burl_str_t burl_str_make(const char *ptr, size_t len) {
    burl_str_t s;
    s.ptr = ptr;
    s.len = len;
    return s;
}

BURL_API burl_str_t burl_str_from_cstr(const char *cstr);
BURL_API bool       burl_str_eq(burl_str_t a, burl_str_t b);
BURL_API bool       burl_str_eq_cstr(burl_str_t a, const char *cstr);
BURL_API bool       burl_str_ieq_cstr(burl_str_t a, const char *cstr);

typedef enum burl_err {
    BURL_OK = 0,
    BURL_ERR_INVALID_ARG,
    BURL_ERR_EMPTY,
    BURL_ERR_INVALID_SCHEME,
    BURL_ERR_INVALID_HOST,
    BURL_ERR_INVALID_IPV6,
    BURL_ERR_INVALID_PORT,
    BURL_ERR_INVALID_PATH,
    BURL_ERR_INVALID_PCT_ENCODING,
    BURL_ERR_INVALID_CHAR,
    BURL_ERR_RELATIVE_BASE,
    BURL_ERR_BUFFER_TOO_SMALL,
    BURL_ERR_OOM
} burl_err_t;

BURL_API const char *burl_err_str(burl_err_t err);

/* -------------------------------------------------------------------------
 * 1. Zero-Allocation RFC 3986 `url_view` (`burl_view_t`)
 * ------------------------------------------------------------------------- */
typedef enum burl_scheme_id {
    BURL_SCHEME_NONE = 0,
    BURL_SCHEME_HTTP,
    BURL_SCHEME_HTTPS,
    BURL_SCHEME_WS,
    BURL_SCHEME_WSS,
    BURL_SCHEME_FTP,
    BURL_SCHEME_FILE,
    BURL_SCHEME_CUSTOM
} burl_scheme_id_t;

typedef enum burl_host_type {
    BURL_HOST_NONE = 0,
    BURL_HOST_NAME,
    BURL_HOST_IPV4,
    BURL_HOST_IPV6,
    BURL_HOST_IPVFUTURE
} burl_host_type_t;

typedef struct burl_view {
    burl_str_t       raw;          /* Entire parsed URI / reference slice         */
    burl_str_t       scheme;       /* Without trailing ':'                        */
    burl_scheme_id_t scheme_id;

    bool             has_authority;
    burl_str_t       authority;    /* `[userinfo@]host[:port]` without `//`       */
    bool             has_userinfo;
    burl_str_t       userinfo;
    burl_str_t       user;
    bool             has_password;
    burl_str_t       password;

    burl_host_type_t host_type;
    burl_str_t       encoded_host; /* Includes `[` `]` for IPv6/IPvFuture         */
    burl_str_t       host_address; /* Stripped of `[` `]` for IPv6/IPvFuture      */

    bool             has_port;
    burl_str_t       port;         /* Raw port digits after `:` (may be empty)    */
    uint16_t         port_number;  /* Parsed 0..65535 when non-empty              */

    burl_str_t       path;         /* Always valid slice (may have `len == 0`)    */

    bool             has_query;
    burl_str_t       query;        /* Without leading `?`                         */

    bool             has_fragment;
    burl_str_t       fragment;     /* Without leading `#`                         */
} burl_view_t;

/* RFC 3986 `URI` (requires scheme, e.g. `https://example.com/path?q=1`) */
BURL_API burl_err_t burl_parse_uri_n(const char *s, size_t len, burl_view_t *out_view);
BURL_API burl_err_t burl_parse_uri(const char *cstr, burl_view_t *out_view);

/* RFC 3986 `URI-reference` (URI or relative-ref, e.g. `../a/b?x=1#frag` or `//cdn.io/js`) */
BURL_API burl_err_t burl_parse_uri_reference_n(const char *s, size_t len, burl_view_t *out_view);
BURL_API burl_err_t burl_parse_uri_reference(const char *cstr, burl_view_t *out_view);

/* RFC 7230 / Boost.URL `origin-form` request target (e.g. `/api/v1/users?limit=10`) */
BURL_API burl_err_t burl_parse_origin_form_n(const char *s, size_t len, burl_view_t *out_view);
BURL_API burl_err_t burl_parse_origin_form(const char *cstr, burl_view_t *out_view);

/* Returns explicit `port_number` if `has_port && port.len > 0`, else default port for scheme (80/443/21) or 0 */
BURL_API uint16_t   burl_effective_port(const burl_view_t *view);

/* Format / reassemble a `burl_view_t` into `out_buf` (returns required length excluding NUL) */
BURL_API size_t     burl_format(const burl_view_t *view, char *out_buf, size_t out_cap);

/* -------------------------------------------------------------------------
 * 2. Lazy Zero-Allocation Query Parameter & Path Segment Iterators
 * ------------------------------------------------------------------------- */
typedef struct burl_param {
    burl_str_t key;
    burl_str_t value;
    bool       has_value; /* true for `k=v` and `k=`, false for bare `k` */
} burl_param_t;

typedef struct burl_params_iter {
    burl_str_t query;
    size_t     pos;
    bool       has_query;
    bool       done;
} burl_params_iter_t;

BURL_API void burl_params_iter_init(burl_params_iter_t *it, const burl_view_t *view);
BURL_API void burl_params_iter_init_raw(burl_params_iter_t *it, burl_str_t raw_query, bool has_query);
BURL_API bool burl_params_iter_next(burl_params_iter_t *it, burl_param_t *out_param);

/* Find first query parameter matching `decoded_key` (zero-allocation, handles `%HH` & `+` in keys!) */
BURL_API bool burl_query_find(const burl_view_t *view, const char *decoded_key, bool plus_as_space, burl_param_t *out_param);

typedef struct burl_segments_iter {
    burl_str_t path;
    size_t     pos;
    bool       done;
} burl_segments_iter_t;

BURL_API void burl_segments_iter_init(burl_segments_iter_t *it, burl_str_t path);
BURL_API bool burl_segments_iter_next(burl_segments_iter_t *it, burl_str_t *out_seg);

/* -------------------------------------------------------------------------
 * 3. Percent-Encoding & Percent-Decoding
 * ------------------------------------------------------------------------- */
typedef enum burl_charset {
    BURL_CHARSET_UNRESERVED = 0, /* `ALPHA / DIGIT / "-" / "." / "_" / "~"`               */
    BURL_CHARSET_USERINFO,       /* `unreserved / sub-delims / ":"`                       */
    BURL_CHARSET_PATH_SEGMENT,   /* `pchar` (`unreserved / sub-delims / ":" / "@"`)       */
    BURL_CHARSET_PATH,           /* `pchar / "/"`                                         */
    BURL_CHARSET_QUERY,          /* `pchar / "/" / "?"` (excludes `&`, `=`, `+`, `#`? see docs: encodes `&`, `=`, `+`, `#` in FORM_COMPONENT, keeps RFC query chars in QUERY) */
    BURL_CHARSET_FRAGMENT,       /* `pchar / "/" / "?"`                                   */
    BURL_CHARSET_FORM_COMPONENT  /* Unreserved only (for key/value in `x-www-form-urlencoded`) */
} burl_charset_t;

/* Validates that every `%` in `(src, src_len)` is followed by two valid hex digits */
BURL_API bool burl_pct_validate(const char *src, size_t src_len);

/*
 * `burl_pct_encode`:
 *   Writes percent-encoded output into `out_buf` (NUL-terminated if `out_cap > 0`)
 *   and sets `*out_len` to the total encoded byte count (even when `out_buf == NULL`,
 *   allowing two-pass sizing like `snprintf`). Returns `BURL_ERR_BUFFER_TOO_SMALL`
 *   only when `out_buf != NULL` and `out_cap <= required_len`.
 */
BURL_API burl_err_t burl_pct_encode(
    const char    *src,
    size_t         src_len,
    burl_charset_t allowed_set,
    bool           space_as_plus,
    char          *out_buf,
    size_t         out_cap,
    size_t        *out_len);

BURL_API char *burl_pct_encode_alloc(
    const char    *src,
    size_t         src_len,
    burl_charset_t allowed_set,
    bool           space_as_plus,
    burl_alloc_t  *alloc,
    size_t        *out_len);

/*
 * `burl_pct_decode`:
 *   Decodes `%HH` sequences (and `'+' -> ' '` when `plus_as_space` is true).
 *   Supports `out_buf == NULL` sizing query; returns `BURL_ERR_INVALID_PCT_ENCODING`
 *   on malformed `%` sequences. Binary-safe (decoded `%00` preserved in `*out_len`).
 */
BURL_API burl_err_t burl_pct_decode(
    const char *src,
    size_t      src_len,
    bool        plus_as_space,
    char       *out_buf,
    size_t      out_cap,
    size_t     *out_len);

BURL_API char *burl_pct_decode_alloc(
    const char   *src,
    size_t        src_len,
    bool          plus_as_space,
    burl_alloc_t *alloc,
    size_t       *out_len,
    burl_err_t   *out_err);

/* -------------------------------------------------------------------------
 * 4. RFC 3986 Section 5.2 Reference Resolution & Section 6.2.2 Normalization
 * ------------------------------------------------------------------------- */
BURL_API burl_err_t burl_remove_dot_segments(
    const char *path,
    size_t      path_len,
    char       *out_buf,
    size_t      out_cap,
    size_t     *out_len);

/*
 * Resolve relative or absolute `ref` against absolute `base` per RFC 3986 Section 5.2.
 * Supports `out_buf == NULL` sizing query.
 */
BURL_API burl_err_t burl_resolve(
    const burl_view_t *base,
    const burl_view_t *ref,
    char              *out_buf,
    size_t             out_cap,
    size_t            *out_len);

BURL_API burl_err_t burl_resolve_str(
    const char *base_uri,
    const char *ref_uri,
    char       *out_buf,
    size_t      out_cap,
    size_t     *out_len);

BURL_API char *burl_resolve_alloc(
    const char   *base_uri,
    const char   *ref_uri,
    burl_alloc_t *alloc,
    size_t       *out_len,
    burl_err_t   *out_err);

/*
 * RFC 3986 Section 6.2.2 Syntax-Based Normalization:
 *   Lowercases scheme & reg-name/IPv6 host, uppercases `%HH` hex digits,
 *   decodes percent-encoded unreserved characters (`%41` -> `A`, `%7e` -> `~`),
 *   strips explicit default port (`http://x:80/` -> `http://x/`? Optional flag `strip_default_port`),
 *   and removes dot segments from path.
 */
BURL_API burl_err_t burl_normalize(
    const char *uri,
    size_t      uri_len,
    bool        strip_default_port,
    char       *out_buf,
    size_t      out_cap,
    size_t     *out_len);

#ifdef __cplusplus
}
#endif

#endif /* BURL_H_INCLUDED */
