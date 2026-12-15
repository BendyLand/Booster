/*
 * single_header/burl.h - Single-Header Pure C Boost.URL Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BURL_IMPLEMENTATION
 *       #include "burl.h"
 *     In all other files:
 *       #include "burl.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BURL_HEADER_ONLY
 *       #include "burl.h"
 */
#ifdef BURL_HEADER_ONLY
#  ifndef BURL_STATIC
#    define BURL_STATIC
#  endif
#  ifndef BURL_IMPLEMENTATION
#    define BURL_IMPLEMENTATION
#  endif
#endif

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

#ifdef BURL_IMPLEMENTATION
#ifndef BURL_IMPLEMENTATION_INCLUDED
#define BURL_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BURL_AMALGAMATED 1

/* --- Begin burl_internal.h --- */
/*
 * burl_internal.h - Internal definitions for Boost.URL C port
 */

#ifndef BURL_INTERNAL_H_INCLUDED
#define BURL_INTERNAL_H_INCLUDED

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#ifndef BURL_INTERNAL
#  if defined(BURL_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BURL_INTERNAL static __attribute__((unused))
#    else
#      define BURL_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BURL_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BURL_INTERNAL
#  endif
#endif

#define BURL_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

static inline burl_alloc_t *bu_url_resolve_alloc(burl_alloc_t *a) {
    return a ? a : burl_default_alloc();
}

static inline void *bu_url_alloc(burl_alloc_t *a, size_t bytes) {
    if (bytes == 0) bytes = 1u;
    return a->alloc_fn(bytes, BURL_DEFAULT_ALIGN, a->ctx);
}

static inline void bu_url_free(burl_alloc_t *a, void *ptr, size_t bytes) {
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    a->free_fn(ptr, bytes, BURL_DEFAULT_ALIGN, a->ctx);
}

#endif /* BURL_INTERNAL_H_INCLUDED */
/* --- End burl_internal.h --- */

/* --- Begin burl.c --- */
/*
 * burl.c - Zero-allocation RFC 3986 URI view parser, percent-codec,
 *          lazy query/segment iterators, reference resolution, & normalization
 */


/* -------------------------------------------------------------------------
 * Default Allocator (`booster_alloc_t` compatible)
 * ------------------------------------------------------------------------- */
static void *bu_url_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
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

static void bu_url_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) return;
    if (align <= 16u) free(ptr);
    else              free(((void **)ptr)[-1]);
}

static burl_alloc_t g_burl_default_alloc = { bu_url_default_alloc_fn, bu_url_default_free_fn, NULL };

BURL_API burl_alloc_t *burl_default_alloc(void) {
    return &g_burl_default_alloc;
}

/* -------------------------------------------------------------------------
 * String View & Error Helpers
 * ------------------------------------------------------------------------- */
BURL_API burl_str_t burl_str_from_cstr(const char *cstr) {
    return burl_str_make(cstr, cstr ? strlen(cstr) : 0);
}

BURL_API bool burl_str_eq(burl_str_t a, burl_str_t b) {
    if (a.len != b.len) return false;
    if (a.len == 0) return true;
    return memcmp(a.ptr, b.ptr, a.len) == 0;
}

BURL_API bool burl_str_eq_cstr(burl_str_t a, const char *cstr) {
    if (!cstr) return a.len == 0;
    size_t clen = strlen(cstr);
    return a.len == clen && (clen == 0 || memcmp(a.ptr, cstr, clen) == 0);
}

BURL_API bool burl_str_ieq_cstr(burl_str_t a, const char *cstr) {
    if (!cstr) return a.len == 0;
    size_t clen = strlen(cstr);
    if (a.len != clen) return false;
    for (size_t i = 0; i < clen; ++i) {
        if (tolower((unsigned char)a.ptr[i]) != tolower((unsigned char)cstr[i])) return false;
    }
    return true;
}

BURL_API const char *burl_err_str(burl_err_t err) {
    switch (err) {
        case BURL_OK:                       return "ok";
        case BURL_ERR_INVALID_ARG:          return "invalid argument";
        case BURL_ERR_EMPTY:                return "empty URI";
        case BURL_ERR_INVALID_SCHEME:       return "invalid URI scheme";
        case BURL_ERR_INVALID_HOST:         return "invalid URI host";
        case BURL_ERR_INVALID_IPV6:         return "invalid IPv6 or IPvFuture host literal";
        case BURL_ERR_INVALID_PORT:         return "invalid URI port";
        case BURL_ERR_INVALID_PATH:         return "invalid URI path";
        case BURL_ERR_INVALID_PCT_ENCODING: return "invalid percent-encoding (%HH)";
        case BURL_ERR_INVALID_CHAR:         return "disallowed character in URI component";
        case BURL_ERR_RELATIVE_BASE:        return "base URI must have a scheme for resolution";
        case BURL_ERR_BUFFER_TOO_SMALL:     return "output buffer too small";
        case BURL_ERR_OOM:                  return "out of memory";
        default:                            return "error";
    }
}

/* -------------------------------------------------------------------------
 * RFC 3986 Character Predicates & Percent-Encoding Validation
 * ------------------------------------------------------------------------- */
static inline int bu_hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

static inline bool bu_is_unreserved(char c) {
    return (c >= 'A' && c <= 'Z') ||
           (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') ||
           c == '-' || c == '.' || c == '_' || c == '~';
}

static inline bool bu_is_sub_delim(char c) {
    switch (c) {
        case '!': case '$': case '&': case '\'': case '(': case ')':
        case '*': case '+': case ',': case ';':  case '=':
            return true;
        default:
            return false;
    }
}

static inline bool bu_is_pchar_plain(char c) {
    return bu_is_unreserved(c) || bu_is_sub_delim(c) || c == ':' || c == '@';
}

static bool bu_is_allowed_in_set(char c, burl_charset_t set) {
    switch (set) {
        case BURL_CHARSET_UNRESERVED:
        case BURL_CHARSET_FORM_COMPONENT:
            return bu_is_unreserved(c);
        case BURL_CHARSET_USERINFO:
            return bu_is_unreserved(c) || bu_is_sub_delim(c) || c == ':';
        case BURL_CHARSET_PATH_SEGMENT:
            return bu_is_pchar_plain(c);
        case BURL_CHARSET_PATH:
            return bu_is_pchar_plain(c) || c == '/';
        case BURL_CHARSET_QUERY:
        case BURL_CHARSET_FRAGMENT:
            return bu_is_pchar_plain(c) || c == '/' || c == '?';
    }
    return false;
}

BURL_API bool burl_pct_validate(const char *src, size_t src_len) {
    if (!src && src_len > 0) return false;
    for (size_t i = 0; i < src_len; ++i) {
        if (src[i] == '%') {
            if (i + 2u >= src_len || bu_hex_val(src[i + 1u]) < 0 || bu_hex_val(src[i + 2u]) < 0) {
                return false;
            }
            i += 2u;
        }
    }
    return true;
}

static burl_err_t bu_validate_component_chars(
    const char    *s,
    size_t         len,
    burl_charset_t set)
{
    for (size_t i = 0; i < len; ++i) {
        char c = s[i];
        if (c == '%') {
            if (i + 2u >= len || bu_hex_val(s[i + 1u]) < 0 || bu_hex_val(s[i + 2u]) < 0) {
                return BURL_ERR_INVALID_PCT_ENCODING;
            }
            i += 2u;
            continue;
        }
        if (!bu_is_allowed_in_set(c, set)) {
            return BURL_ERR_INVALID_CHAR;
        }
    }
    return BURL_OK;
}

/* -------------------------------------------------------------------------
 * Host Grammar Validators (IPv4, IPv6, IPvFuture, reg-name)
 * ------------------------------------------------------------------------- */
static bool bu_is_valid_ipv4(const char *s, size_t len) {
    if (len == 0 || len > 15u) return false;
    int octets = 0;
    size_t i = 0;
    while (i < len) {
        if (octets >= 4) return false;
        if (s[i] < '0' || s[i] > '9') return false;
        size_t start = i;
        unsigned int val = 0;
        while (i < len && s[i] >= '0' && s[i] <= '9') {
            val = val * 10u + (unsigned int)(s[i] - '0');
            if (val > 255u) return false;
            i++;
        }
        /* Leading zeros disallowed in RFC 3986 dec-octet */
        if (i - start > 1u && s[start] == '0') return false;
        octets++;
        if (i < len) {
            if (s[i] != '.' || i + 1u >= len) return false;
            i++;
        }
    }
    return octets == 4;
}

static bool bu_is_valid_ipv6(const char *s, size_t len) {
    if (len < 2u) return false;
    int groups = 0;
    bool has_double_colon = false;
    size_t i = 0;

    if (s[0] == ':') {
        if (len < 2u || s[1] != ':') return false;
        has_double_colon = true;
        i = 2u;
        if (i == len) return true; /* `::` */
    }

    while (i < len) {
        if (groups >= 8) return false;

        /* Check for embedded trailing IPv4 dotted-quad */
        size_t scan = i;
        bool saw_dot = false;
        while (scan < len && s[scan] != ':') {
            if (s[scan] == '.') saw_dot = true;
            scan++;
        }
        if (saw_dot) {
            if (scan != len) return false; /* IPv4 must be final part */
            if (!bu_is_valid_ipv4(s + i, len - i)) return false;
            groups += 2;
            break;
        }

        /* 1..4 hex digits */
        size_t hstart = i;
        while (i < len && bu_hex_val(s[i]) >= 0) i++;
        size_t hlen = i - hstart;
        if (hlen == 0 || hlen > 4u) return false;
        groups++;

        if (i == len) break;
        if (s[i] != ':') return false;
        i++;
        if (i < len && s[i] == ':') {
            if (has_double_colon) return false;
            has_double_colon = true;
            i++;
            if (i == len) break;
        } else if (i == len) {
            return false; /* Trailing single ':' */
        }
    }

    return has_double_colon ? (groups <= 7) : (groups == 8);
}

static bool bu_is_valid_ipvfuture(const char *s, size_t len) {
    /* IPvFuture = "v" 1*HEXDIG "." 1*( unreserved / sub-delims / ":" ) */
    if (len < 4u || (s[0] != 'v' && s[0] != 'V')) return false;
    size_t i = 1u;
    while (i < len && bu_hex_val(s[i]) >= 0) i++;
    if (i == 1u || i >= len || s[i] != '.') return false;
    i++;
    if (i >= len) return false;
    for (; i < len; ++i) {
        char c = s[i];
        if (!bu_is_unreserved(c) && !bu_is_sub_delim(c) && c != ':') return false;
    }
    return true;
}

static burl_scheme_id_t bu_classify_scheme(burl_str_t sc) {
    if (sc.len == 0) return BURL_SCHEME_NONE;
    if (burl_str_ieq_cstr(sc, "http"))  return BURL_SCHEME_HTTP;
    if (burl_str_ieq_cstr(sc, "https")) return BURL_SCHEME_HTTPS;
    if (burl_str_ieq_cstr(sc, "ws"))    return BURL_SCHEME_WS;
    if (burl_str_ieq_cstr(sc, "wss"))   return BURL_SCHEME_WSS;
    if (burl_str_ieq_cstr(sc, "ftp"))   return BURL_SCHEME_FTP;
    if (burl_str_ieq_cstr(sc, "file"))  return BURL_SCHEME_FILE;
    return BURL_SCHEME_CUSTOM;
}

/* -------------------------------------------------------------------------
 * 1. Core Zero-Allocation RFC 3986 URI / URI-Reference Parser
 * ------------------------------------------------------------------------- */
static burl_err_t bu_parse_authority(const char *auth, size_t auth_len, burl_view_t *v) {
    v->has_authority = true;
    v->authority     = burl_str_make(auth, auth_len);

    size_t pos = 0;
    /* Optional `userinfo@` */
    const char *at = (const char *)memchr(auth, '@', auth_len);
    if (at) {
        size_t ulen = (size_t)(at - auth);
        burl_err_t uerr = bu_validate_component_chars(auth, ulen, BURL_CHARSET_USERINFO);
        if (uerr != BURL_OK) return uerr;

        v->has_userinfo = true;
        v->userinfo     = burl_str_make(auth, ulen);
        const char *colon = (const char *)memchr(auth, ':', ulen);
        if (colon) {
            size_t user_len = (size_t)(colon - auth);
            v->user         = burl_str_make(auth, user_len);
            v->has_password = true;
            v->password     = burl_str_make(colon + 1, ulen - user_len - 1u);
        } else {
            v->user = v->userinfo;
        }
        pos = ulen + 1u;
    }

    const char *hp = auth + pos;
    size_t hp_len  = auth_len - pos;
    size_t host_len = 0;

    if (hp_len > 0 && hp[0] == '[') {
        const char *rb = (const char *)memchr(hp + 1, ']', hp_len - 1u);
        if (!rb) return BURL_ERR_INVALID_IPV6;
        size_t inner_len = (size_t)(rb - (hp + 1));
        host_len = inner_len + 2u;

        if (inner_len > 0 && (hp[1] == 'v' || hp[1] == 'V')) {
            if (!bu_is_valid_ipvfuture(hp + 1, inner_len)) return BURL_ERR_INVALID_IPV6;
            v->host_type = BURL_HOST_IPVFUTURE;
        } else {
            if (!bu_is_valid_ipv6(hp + 1, inner_len)) return BURL_ERR_INVALID_IPV6;
            v->host_type = BURL_HOST_IPV6;
        }
        v->encoded_host = burl_str_make(hp, host_len);
        v->host_address = burl_str_make(hp + 1, inner_len);
    } else {
        const char *colon = (const char *)memchr(hp, ':', hp_len);
        host_len = colon ? (size_t)(colon - hp) : hp_len;
        v->encoded_host = burl_str_make(hp, host_len);
        v->host_address = v->encoded_host;

        if (host_len == 0) {
            v->host_type = BURL_HOST_NAME;
        } else if (bu_is_valid_ipv4(hp, host_len)) {
            v->host_type = BURL_HOST_IPV4;
        } else {
            /* Validate `reg-name = *( unreserved / pct-encoded / sub-delims )` */
            for (size_t i = 0; i < host_len; ++i) {
                char c = hp[i];
                if (c == '%') {
                    if (i + 2u >= host_len || bu_hex_val(hp[i + 1u]) < 0 || bu_hex_val(hp[i + 2u]) < 0) {
                        return BURL_ERR_INVALID_PCT_ENCODING;
                    }
                    i += 2u;
                } else if (!bu_is_unreserved(c) && !bu_is_sub_delim(c)) {
                    return BURL_ERR_INVALID_HOST;
                }
            }
            v->host_type = BURL_HOST_NAME;
        }
    }

    /* Optional `:port` */
    if (host_len < hp_len) {
        if (hp[host_len] != ':') return BURL_ERR_INVALID_HOST;
        const char *pstr = hp + host_len + 1u;
        size_t plen      = hp_len - host_len - 1u;
        v->has_port      = true;
        v->port          = burl_str_make(pstr, plen);

        uint32_t pval = 0;
        for (size_t i = 0; i < plen; ++i) {
            if (pstr[i] < '0' || pstr[i] > '9') return BURL_ERR_INVALID_PORT;
            pval = pval * 10u + (uint32_t)(pstr[i] - '0');
            if (pval > 65535u) return BURL_ERR_INVALID_PORT;
        }
        v->port_number = (uint16_t)pval;
    }

    return BURL_OK;
}

static burl_err_t bu_parse_core(
    const char  *s,
    size_t       len,
    bool         require_scheme,
    burl_view_t *out_view)
{
    if (!out_view || (len > 0 && !s)) return BURL_ERR_INVALID_ARG;
    memset(out_view, 0, sizeof(*out_view));
    if (!s) s = "";
    out_view->raw  = burl_str_make(s, len);
    out_view->path = burl_str_make(s, 0);

    size_t pos = 0;

    /* 1. Detect scheme (`:` before any `/`, `?`, `#`) */
    size_t colon_pos = SIZE_MAX;
    for (size_t i = 0; i < len; ++i) {
        char c = s[i];
        if (c == ':') { colon_pos = i; break; }
        if (c == '/' || c == '?' || c == '#') break;
    }

    if (colon_pos != SIZE_MAX) {
        if (colon_pos == 0 || !isalpha((unsigned char)s[0])) {
            return BURL_ERR_INVALID_SCHEME;
        }
        for (size_t i = 1u; i < colon_pos; ++i) {
            char c = s[i];
            if (!isalnum((unsigned char)c) && c != '+' && c != '-' && c != '.') {
                return BURL_ERR_INVALID_SCHEME;
            }
        }
        out_view->scheme    = burl_str_make(s, colon_pos);
        out_view->scheme_id = bu_classify_scheme(out_view->scheme);
        pos = colon_pos + 1u;
    } else if (require_scheme) {
        return (len == 0) ? BURL_ERR_EMPTY : BURL_ERR_INVALID_SCHEME;
    }

    /* 2. Authority (`//...`) */
    if (pos + 2u <= len && s[pos] == '/' && s[pos + 1u] == '/') {
        pos += 2u;
        size_t auth_start = pos;
        while (pos < len && s[pos] != '/' && s[pos] != '?' && s[pos] != '#') {
            pos++;
        }
        burl_err_t aerr = bu_parse_authority(s + auth_start, pos - auth_start, out_view);
        if (aerr != BURL_OK) return aerr;
    }

    /* 3. Path (up to `?` or `#`) */
    size_t path_start = pos;
    while (pos < len && s[pos] != '?' && s[pos] != '#') {
        pos++;
    }
    size_t path_len = pos - path_start;
    burl_err_t perr = bu_validate_component_chars(s + path_start, path_len, BURL_CHARSET_PATH);
    if (perr != BURL_OK) return perr;
    out_view->path = burl_str_make(s + path_start, path_len);

    /* 4. Optional Query (`?...` up to `#`) */
    if (pos < len && s[pos] == '?') {
        pos++;
        size_t q_start = pos;
        while (pos < len && s[pos] != '#') pos++;
        size_t q_len = pos - q_start;
        burl_err_t qerr = bu_validate_component_chars(s + q_start, q_len, BURL_CHARSET_QUERY);
        if (qerr != BURL_OK) return qerr;
        out_view->has_query = true;
        out_view->query     = burl_str_make(s + q_start, q_len);
    }

    /* 5. Optional Fragment (`#...`) */
    if (pos < len && s[pos] == '#') {
        pos++;
        size_t f_start = pos;
        size_t f_len   = len - f_start;
        burl_err_t ferr = bu_validate_component_chars(s + f_start, f_len, BURL_CHARSET_FRAGMENT);
        if (ferr != BURL_OK) return ferr;
        out_view->has_fragment = true;
        out_view->fragment     = burl_str_make(s + f_start, f_len);
    }

    return BURL_OK;
}

BURL_API burl_err_t burl_parse_uri_n(const char *s, size_t len, burl_view_t *out_view) {
    return bu_parse_core(s, len, true, out_view);
}

BURL_API burl_err_t burl_parse_uri(const char *cstr, burl_view_t *out_view) {
    if (!cstr) return BURL_ERR_INVALID_ARG;
    return bu_parse_core(cstr, strlen(cstr), true, out_view);
}

BURL_API burl_err_t burl_parse_uri_reference_n(const char *s, size_t len, burl_view_t *out_view) {
    return bu_parse_core(s, len, false, out_view);
}

BURL_API burl_err_t burl_parse_uri_reference(const char *cstr, burl_view_t *out_view) {
    if (!cstr) return BURL_ERR_INVALID_ARG;
    return bu_parse_core(cstr, strlen(cstr), false, out_view);
}

BURL_API burl_err_t burl_parse_origin_form_n(const char *s, size_t len, burl_view_t *out_view) {
    if (!s || !out_view) return BURL_ERR_INVALID_ARG;
    if (len == 0 || s[0] != '/' || (len >= 2u && s[1] == '/')) {
        return BURL_ERR_INVALID_PATH;
    }
    burl_err_t err = bu_parse_core(s, len, false, out_view);
    if (err != BURL_OK) return err;
    if (out_view->scheme.len > 0 || out_view->has_authority || out_view->has_fragment) {
        return BURL_ERR_INVALID_PATH;
    }
    return BURL_OK;
}

BURL_API burl_err_t burl_parse_origin_form(const char *cstr, burl_view_t *out_view) {
    if (!cstr) return BURL_ERR_INVALID_ARG;
    return burl_parse_origin_form_n(cstr, strlen(cstr), out_view);
}

BURL_API uint16_t burl_effective_port(const burl_view_t *view) {
    if (!view) return 0;
    if (view->has_port && view->port.len > 0) return view->port_number;
    switch (view->scheme_id) {
        case BURL_SCHEME_HTTP:
        case BURL_SCHEME_WS:
            return 80u;
        case BURL_SCHEME_HTTPS:
        case BURL_SCHEME_WSS:
            return 443u;
        case BURL_SCHEME_FTP:
            return 21u;
        default:
            return 0;
    }
}

typedef struct {
    char  *buf;
    size_t cap;
    size_t len;
} bu_writer_t;

static void bu_w_putc(bu_writer_t *w, char c) {
    if (w->buf && w->cap > 0 && w->len + 1u < w->cap) {
        w->buf[w->len] = c;
    }
    w->len++;
}

static void bu_w_putn(bu_writer_t *w, const char *s, size_t n) {
    for (size_t i = 0; i < n; ++i) bu_w_putc(w, s[i]);
}

BURL_API size_t burl_format(const burl_view_t *view, char *out_buf, size_t out_cap) {
    if (!view) {
        if (out_buf && out_cap > 0) out_buf[0] = '\0';
        return 0;
    }
    bu_writer_t w = { out_buf, out_cap, 0 };

    if (view->scheme.len > 0) {
        bu_w_putn(&w, view->scheme.ptr, view->scheme.len);
        bu_w_putc(&w, ':');
    }
    if (view->has_authority) {
        bu_w_putn(&w, "//", 2u);
        if (view->has_userinfo) {
            if (view->userinfo.ptr) {
                bu_w_putn(&w, view->userinfo.ptr, view->userinfo.len);
            } else {
                bu_w_putn(&w, view->user.ptr, view->user.len);
                if (view->has_password) {
                    bu_w_putc(&w, ':');
                    bu_w_putn(&w, view->password.ptr, view->password.len);
                }
            }
            bu_w_putc(&w, '@');
        }
        bu_w_putn(&w, view->encoded_host.ptr, view->encoded_host.len);
        if (view->has_port) {
            bu_w_putc(&w, ':');
            bu_w_putn(&w, view->port.ptr, view->port.len);
        }
    }
    if (view->path.len > 0) {
        bu_w_putn(&w, view->path.ptr, view->path.len);
    }
    if (view->has_query) {
        bu_w_putc(&w, '?');
        bu_w_putn(&w, view->query.ptr, view->query.len);
    }
    if (view->has_fragment) {
        bu_w_putc(&w, '#');
        bu_w_putn(&w, view->fragment.ptr, view->fragment.len);
    }

    if (out_buf && out_cap > 0) {
        size_t nul = (w.len < out_cap) ? w.len : (out_cap - 1u);
        out_buf[nul] = '\0';
    }
    return w.len;
}

/* -------------------------------------------------------------------------
 * 2. Lazy Query Parameter & Path Segment Iterators
 * ------------------------------------------------------------------------- */
BURL_API void burl_params_iter_init_raw(burl_params_iter_t *it, burl_str_t raw_query, bool has_query) {
    if (!it) return;
    it->query     = raw_query;
    it->pos       = 0;
    it->has_query = has_query;
    /* Empty `?` without any text has 0 parameters (or `?a=1&b=2` has 2) */
    it->done      = (!has_query || raw_query.len == 0);
}

BURL_API void burl_params_iter_init(burl_params_iter_t *it, const burl_view_t *view) {
    if (!it) return;
    if (!view) {
        memset(it, 0, sizeof(*it));
        it->done = true;
        return;
    }
    burl_params_iter_init_raw(it, view->query, view->has_query);
}

BURL_API bool burl_params_iter_next(burl_params_iter_t *it, burl_param_t *out_param) {
    if (!it || !out_param || it->done) return false;

    const char *q = it->query.ptr;
    size_t qlen   = it->query.len;
    size_t start  = it->pos;
    size_t end    = start;

    while (end < qlen && q[end] != '&') end++;

    const char *seg = q + start;
    size_t slen     = end - start;
    const char *eq  = (const char *)memchr(seg, '=', slen);

    if (eq) {
        size_t klen          = (size_t)(eq - seg);
        out_param->key       = burl_str_make(seg, klen);
        out_param->value     = burl_str_make(eq + 1, slen - klen - 1u);
        out_param->has_value = true;
    } else {
        out_param->key       = burl_str_make(seg, slen);
        out_param->value     = burl_str_make(seg + slen, 0);
        out_param->has_value = false;
    }

    if (end < qlen) {
        /* Note: trailing `&` (`?a=1&`) yields an empty trailing parameter just like Boost.URL */
        it->pos = end + 1u;
    } else {
        it->pos  = qlen;
        it->done = true;
    }
    return true;
}

static bool bu_pct_str_equals_decoded(burl_str_t encoded, const char *plain, bool plus_as_space) {
    size_t pi = 0;
    size_t plen = strlen(plain);
    for (size_t i = 0; i < encoded.len; ++i) {
        char c = encoded.ptr[i];
        if (c == '%' && i + 2u < encoded.len) {
            int hi = bu_hex_val(encoded.ptr[i + 1u]);
            int lo = bu_hex_val(encoded.ptr[i + 2u]);
            if (hi >= 0 && lo >= 0) {
                c = (char)((hi << 4) | lo);
                i += 2u;
            }
        } else if (plus_as_space && c == '+') {
            c = ' ';
        }
        if (pi >= plen || c != plain[pi++]) return false;
    }
    return pi == plen;
}

BURL_API bool burl_query_find(
    const burl_view_t *view,
    const char        *decoded_key,
    bool               plus_as_space,
    burl_param_t      *out_param)
{
    if (!view || !decoded_key) return false;
    burl_params_iter_t it;
    burl_params_iter_init(&it, view);
    burl_param_t p;
    while (burl_params_iter_next(&it, &p)) {
        if (bu_pct_str_equals_decoded(p.key, decoded_key, plus_as_space)) {
            if (out_param) *out_param = p;
            return true;
        }
    }
    return false;
}

BURL_API void burl_segments_iter_init(burl_segments_iter_t *it, burl_str_t path) {
    if (!it) return;
    it->path = path;
    it->pos  = (path.len > 0 && path.ptr[0] == '/') ? 1u : 0;
    it->done = (path.len == 0);
}

BURL_API bool burl_segments_iter_next(burl_segments_iter_t *it, burl_str_t *out_seg) {
    if (!it || !out_seg || it->done) return false;
    const char *p = it->path.ptr;
    size_t plen   = it->path.len;
    size_t start  = it->pos;
    size_t end    = start;

    while (end < plen && p[end] != '/') end++;
    *out_seg = burl_str_make(p + start, end - start);

    if (end < plen) {
        it->pos = end + 1u;
    } else {
        it->pos  = plen;
        it->done = true;
    }
    return true;
}

/* -------------------------------------------------------------------------
 * 3. Percent-Encoding & Percent-Decoding
 * ------------------------------------------------------------------------- */
BURL_API burl_err_t burl_pct_encode(
    const char    *src,
    size_t         src_len,
    burl_charset_t allowed_set,
    bool           space_as_plus,
    char          *out_buf,
    size_t         out_cap,
    size_t        *out_len)
{
    if (out_len) *out_len = 0;
    if (src_len > 0 && !src) return BURL_ERR_INVALID_ARG;

    static const char k_hex[16] = {
        '0','1','2','3','4','5','6','7','8','9','A','B','C','D','E','F'
    };

    bu_writer_t w = { out_buf, out_cap, 0 };
    for (size_t i = 0; i < src_len; ++i) {
        char c = src[i];
        if (space_as_plus && c == ' ') {
            bu_w_putc(&w, '+');
        } else if (bu_is_allowed_in_set(c, allowed_set)) {
            bu_w_putc(&w, c);
        } else {
            uint8_t uc = (uint8_t)c;
            bu_w_putc(&w, '%');
            bu_w_putc(&w, k_hex[(uc >> 4u) & 0xFu]);
            bu_w_putc(&w, k_hex[uc & 0xFu]);
        }
    }

    if (out_buf && out_cap > 0) {
        size_t nul = (w.len < out_cap) ? w.len : (out_cap - 1u);
        out_buf[nul] = '\0';
    }
    if (out_len) *out_len = w.len;
    if (out_buf && out_cap <= w.len) return BURL_ERR_BUFFER_TOO_SMALL;
    return BURL_OK;
}

BURL_API char *burl_pct_encode_alloc(
    const char    *src,
    size_t         src_len,
    burl_charset_t allowed_set,
    bool           space_as_plus,
    burl_alloc_t  *alloc,
    size_t        *out_len)
{
    size_t need = 0;
    if (burl_pct_encode(src, src_len, allowed_set, space_as_plus, NULL, 0, &need) != BURL_OK) {
        return NULL;
    }
    burl_alloc_t *a = bu_url_resolve_alloc(alloc);
    char *buf = (char *)bu_url_alloc(a, need + 1u);
    if (!buf) return NULL;
    (void)burl_pct_encode(src, src_len, allowed_set, space_as_plus, buf, need + 1u, out_len);
    return buf;
}

BURL_API burl_err_t burl_pct_decode(
    const char *src,
    size_t      src_len,
    bool        plus_as_space,
    char       *out_buf,
    size_t      out_cap,
    size_t     *out_len)
{
    if (out_len) *out_len = 0;
    if (src_len > 0 && !src) return BURL_ERR_INVALID_ARG;

    bu_writer_t w = { out_buf, out_cap, 0 };
    for (size_t i = 0; i < src_len; ++i) {
        char c = src[i];
        if (c == '%') {
            if (i + 2u >= src_len) return BURL_ERR_INVALID_PCT_ENCODING;
            int hi = bu_hex_val(src[i + 1u]);
            int lo = bu_hex_val(src[i + 2u]);
            if (hi < 0 || lo < 0) return BURL_ERR_INVALID_PCT_ENCODING;
            bu_w_putc(&w, (char)((hi << 4) | lo));
            i += 2u;
        } else if (plus_as_space && c == '+') {
            bu_w_putc(&w, ' ');
        } else {
            bu_w_putc(&w, c);
        }
    }

    if (out_buf && out_cap > 0) {
        size_t nul = (w.len < out_cap) ? w.len : (out_cap - 1u);
        out_buf[nul] = '\0';
    }
    if (out_len) *out_len = w.len;
    if (out_buf && out_cap <= w.len) return BURL_ERR_BUFFER_TOO_SMALL;
    return BURL_OK;
}

BURL_API char *burl_pct_decode_alloc(
    const char   *src,
    size_t        src_len,
    bool          plus_as_space,
    burl_alloc_t *alloc,
    size_t       *out_len,
    burl_err_t   *out_err)
{
    size_t need = 0;
    burl_err_t err = burl_pct_decode(src, src_len, plus_as_space, NULL, 0, &need);
    if (out_err) *out_err = err;
    if (err != BURL_OK) return NULL;

    burl_alloc_t *a = bu_url_resolve_alloc(alloc);
    char *buf = (char *)bu_url_alloc(a, need + 1u);
    if (!buf) {
        if (out_err) *out_err = BURL_ERR_OOM;
        return NULL;
    }
    (void)burl_pct_decode(src, src_len, plus_as_space, buf, need + 1u, out_len);
    return buf;
}

/* -------------------------------------------------------------------------
 * 4. RFC 3986 Section 5.2 Reference Resolution & Section 6.2.2 Normalization
 * ------------------------------------------------------------------------- */
BURL_API burl_err_t burl_remove_dot_segments(
    const char *path,
    size_t      path_len,
    char       *out_buf,
    size_t      out_cap,
    size_t     *out_len)
{
    if (out_len) *out_len = 0;
    if (path_len > 0 && !path) return BURL_ERR_INVALID_ARG;

    char stack_tmp[512];
    char *work = stack_tmp;
    size_t heap_bytes = 0;
    if (path_len + 2u > sizeof(stack_tmp)) {
        heap_bytes = path_len + 2u;
        work = (char *)bu_url_alloc(burl_default_alloc(), heap_bytes);
        if (!work) return BURL_ERR_OOM;
    }

    size_t wlen = 0;
    const char *in = path ? path : "";
    size_t ilen    = path_len;

    while (ilen > 0) {
        /* A. Leading `../` or `./` */
        if (ilen >= 3u && memcmp(in, "../", 3u) == 0) {
            in += 3u; ilen -= 3u;
        } else if (ilen >= 2u && memcmp(in, "./", 2u) == 0) {
            in += 2u; ilen -= 2u;
        }
        /* B. Leading `/./` or exact `/.` -> `/` */
        else if (ilen >= 3u && memcmp(in, "/./", 3u) == 0) {
            in += 2u; ilen -= 2u; /* keeps third char `'/'` */
        } else if (ilen == 2u && memcmp(in, "/.", 2u) == 0) {
            in = "/"; ilen = 1u;
        }
        /* C. Leading `/../` or exact `/..` -> `/` and pop last segment from `work` */
        else if (ilen >= 4u && memcmp(in, "/../", 4u) == 0) {
            in += 3u; ilen -= 3u;
            while (wlen > 0 && work[wlen - 1u] != '/') wlen--;
            if (wlen > 0 && work[wlen - 1u] == '/') wlen--;
        } else if (ilen == 3u && memcmp(in, "/..", 3u) == 0) {
            in = "/"; ilen = 1u;
            while (wlen > 0 && work[wlen - 1u] != '/') wlen--;
            if (wlen > 0 && work[wlen - 1u] == '/') wlen--;
        }
        /* D. Exact `.` or `..` */
        else if ((ilen == 1u && in[0] == '.') || (ilen == 2u && memcmp(in, "..", 2u) == 0)) {
            ilen = 0;
        }
        /* E. Move first path segment (including initial `/`, up to next `/`) */
        else {
            size_t seg = (in[0] == '/') ? 1u : 0;
            while (seg < ilen && in[seg] != '/') seg++;
            memcpy(work + wlen, in, seg);
            wlen += seg;
            in   += seg;
            ilen -= seg;
        }
    }

    if (out_len) *out_len = wlen;
    burl_err_t rc = BURL_OK;
    if (out_buf) {
        if (out_cap <= wlen) {
            if (out_cap > 0) {
                memcpy(out_buf, work, out_cap - 1u);
                out_buf[out_cap - 1u] = '\0';
            }
            rc = BURL_ERR_BUFFER_TOO_SMALL;
        } else {
            if (wlen > 0) memcpy(out_buf, work, wlen);
            out_buf[wlen] = '\0';
        }
    }

    if (heap_bytes > 0) {
        bu_url_free(burl_default_alloc(), work, heap_bytes);
    }
    return rc;
}

/* RFC 3986 Section 5.2.2 `Transform References` + Section 5.2.3 `Merge Paths` */
BURL_API burl_err_t burl_resolve(
    const burl_view_t *base,
    const burl_view_t *ref,
    char              *out_buf,
    size_t             out_cap,
    size_t            *out_len)
{
    if (out_len) *out_len = 0;
    if (!base || !ref) return BURL_ERR_INVALID_ARG;
    if (base->scheme.len == 0) return BURL_ERR_RELATIVE_BASE;

    burl_view_t target;
    memset(&target, 0, sizeof(target));

    size_t max_merged = base->path.len + ref->path.len + 4u;
    char stack_path[512];
    char *path_buf = stack_path;
    size_t heap_bytes = 0;
    if (max_merged * 2u > sizeof(stack_path)) {
        heap_bytes = max_merged * 2u;
        path_buf = (char *)bu_url_alloc(burl_default_alloc(), heap_bytes);
        if (!path_buf) return BURL_ERR_OOM;
    }
    char *merged_buf = path_buf;
    char *clean_buf  = path_buf + max_merged;
    size_t clean_len = 0;

    if (ref->scheme.len > 0) {
        target.scheme        = ref->scheme;
        target.scheme_id     = ref->scheme_id;
        target.has_authority = ref->has_authority;
        target.has_userinfo  = ref->has_userinfo;
        target.userinfo      = ref->userinfo;
        target.encoded_host  = ref->encoded_host;
        target.has_port      = ref->has_port;
        target.port          = ref->port;
        (void)burl_remove_dot_segments(ref->path.ptr, ref->path.len, clean_buf, max_merged, &clean_len);
        target.path          = burl_str_make(clean_buf, clean_len);
        target.has_query     = ref->has_query;
        target.query         = ref->query;
    } else {
        if (ref->has_authority) {
            target.has_authority = true;
            target.has_userinfo  = ref->has_userinfo;
            target.userinfo      = ref->userinfo;
            target.encoded_host  = ref->encoded_host;
            target.has_port      = ref->has_port;
            target.port          = ref->port;
            (void)burl_remove_dot_segments(ref->path.ptr, ref->path.len, clean_buf, max_merged, &clean_len);
            target.path          = burl_str_make(clean_buf, clean_len);
            target.has_query     = ref->has_query;
            target.query         = ref->query;
        } else {
            target.has_authority = base->has_authority;
            target.has_userinfo  = base->has_userinfo;
            target.userinfo      = base->userinfo;
            target.encoded_host  = base->encoded_host;
            target.has_port      = base->has_port;
            target.port          = base->port;

            if (ref->path.len == 0) {
                target.path = base->path;
                if (ref->has_query) {
                    target.has_query = true;
                    target.query     = ref->query;
                } else {
                    target.has_query = base->has_query;
                    target.query     = base->query;
                }
            } else {
                size_t mlen = 0;
                if (ref->path.ptr[0] == '/') {
                    memcpy(merged_buf, ref->path.ptr, ref->path.len);
                    mlen = ref->path.len;
                } else if (base->has_authority && base->path.len == 0) {
                    merged_buf[0] = '/';
                    memcpy(merged_buf + 1u, ref->path.ptr, ref->path.len);
                    mlen = 1u + ref->path.len;
                } else {
                    /* Find rightmost '/' in base->path */
                    size_t last_slash = SIZE_MAX;
                    for (size_t i = 0; i < base->path.len; ++i) {
                        if (base->path.ptr[i] == '/') last_slash = i;
                    }
                    if (last_slash != SIZE_MAX) {
                        size_t prefix_len = last_slash + 1u;
                        memcpy(merged_buf, base->path.ptr, prefix_len);
                        memcpy(merged_buf + prefix_len, ref->path.ptr, ref->path.len);
                        mlen = prefix_len + ref->path.len;
                    } else {
                        memcpy(merged_buf, ref->path.ptr, ref->path.len);
                        mlen = ref->path.len;
                    }
                }
                (void)burl_remove_dot_segments(merged_buf, mlen, clean_buf, max_merged, &clean_len);
                target.path      = burl_str_make(clean_buf, clean_len);
                target.has_query = ref->has_query;
                target.query     = ref->query;
            }
        }
        target.scheme    = base->scheme;
        target.scheme_id = base->scheme_id;
    }

    target.has_fragment = ref->has_fragment;
    target.fragment     = ref->fragment;

    size_t needed = burl_format(&target, out_buf, out_cap);
    if (out_len) *out_len = needed;

    if (heap_bytes > 0) {
        bu_url_free(burl_default_alloc(), path_buf, heap_bytes);
    }
    if (out_buf && out_cap <= needed) return BURL_ERR_BUFFER_TOO_SMALL;
    return BURL_OK;
}

BURL_API burl_err_t burl_resolve_str(
    const char *base_uri,
    const char *ref_uri,
    char       *out_buf,
    size_t      out_cap,
    size_t     *out_len)
{
    burl_view_t bv, rv;
    burl_err_t e1 = burl_parse_uri(base_uri, &bv);
    if (e1 != BURL_OK) return e1;
    burl_err_t e2 = burl_parse_uri_reference(ref_uri, &rv);
    if (e2 != BURL_OK) return e2;
    return burl_resolve(&bv, &rv, out_buf, out_cap, out_len);
}

BURL_API char *burl_resolve_alloc(
    const char   *base_uri,
    const char   *ref_uri,
    burl_alloc_t *alloc,
    size_t       *out_len,
    burl_err_t   *out_err)
{
    size_t need = 0;
    burl_err_t err = burl_resolve_str(base_uri, ref_uri, NULL, 0, &need);
    if (out_err) *out_err = err;
    if (err != BURL_OK) return NULL;

    burl_alloc_t *a = bu_url_resolve_alloc(alloc);
    char *buf = (char *)bu_url_alloc(a, need + 1u);
    if (!buf) {
        if (out_err) *out_err = BURL_ERR_OOM;
        return NULL;
    }
    (void)burl_resolve_str(base_uri, ref_uri, buf, need + 1u, out_len);
    return buf;
}

/* Write component normalizing `%hh` -> `%HH`, decoding `%XX` unreserved chars, and optional lowercase */
static void bu_write_normalized_part(bu_writer_t *w, burl_str_t s, bool lowercase_ascii) {
    static const char k_hex[16] = {
        '0','1','2','3','4','5','6','7','8','9','A','B','C','D','E','F'
    };
    for (size_t i = 0; i < s.len; ++i) {
        char c = s.ptr[i];
        if (c == '%' && i + 2u < s.len) {
            int hi = bu_hex_val(s.ptr[i + 1u]);
            int lo = bu_hex_val(s.ptr[i + 2u]);
            if (hi >= 0 && lo >= 0) {
                char decoded = (char)((hi << 4) | lo);
                if (bu_is_unreserved(decoded)) {
                    if (lowercase_ascii) decoded = (char)tolower((unsigned char)decoded);
                    bu_w_putc(w, decoded);
                } else {
                    bu_w_putc(w, '%');
                    bu_w_putc(w, k_hex[hi]);
                    bu_w_putc(w, k_hex[lo]);
                }
                i += 2u;
                continue;
            }
        }
        if (lowercase_ascii) c = (char)tolower((unsigned char)c);
        bu_w_putc(w, c);
    }
}

BURL_API burl_err_t burl_normalize(
    const char *uri,
    size_t      uri_len,
    bool        strip_default_port,
    char       *out_buf,
    size_t      out_cap,
    size_t     *out_len)
{
    if (out_len) *out_len = 0;
    burl_view_t v;
    burl_err_t err = burl_parse_uri_reference_n(uri, uri_len, &v);
    if (err != BURL_OK) return err;

    /* First normalize `%XX` unreserved characters in path, then remove dot segments */
    size_t p_max = v.path.len + 2u;
    char stack_p[512];
    char *p_work = stack_p;
    size_t heap_bytes = 0;
    if (p_max * 2u > sizeof(stack_p)) {
        heap_bytes = p_max * 2u;
        p_work = (char *)bu_url_alloc(burl_default_alloc(), heap_bytes);
        if (!p_work) return BURL_ERR_OOM;
    }
    bu_writer_t pw = { p_work, p_max, 0 };
    bu_write_normalized_part(&pw, v.path, false);
    char *clean_path = p_work + p_max;
    size_t clean_len = 0;
    (void)burl_remove_dot_segments(p_work, pw.len, clean_path, p_max, &clean_len);
    if (v.has_authority && clean_len == 0 && (v.scheme_id == BURL_SCHEME_HTTP || v.scheme_id == BURL_SCHEME_HTTPS)) {
        clean_path[0] = '/';
        clean_len = 1u;
    }

    bu_writer_t w = { out_buf, out_cap, 0 };
    if (v.scheme.len > 0) {
        bu_write_normalized_part(&w, v.scheme, true);
        bu_w_putc(&w, ':');
    }
    if (v.has_authority) {
        bu_w_putn(&w, "//", 2u);
        if (v.has_userinfo) {
            bu_write_normalized_part(&w, v.userinfo, false);
            bu_w_putc(&w, '@');
        }
        bu_write_normalized_part(&w, v.encoded_host, true);

        bool omit_port = false;
        if (v.has_port) {
            if (v.port.len == 0) {
                omit_port = true;
            } else if (strip_default_port) {
                uint16_t def_p = 0;
                if (v.scheme_id == BURL_SCHEME_HTTP || v.scheme_id == BURL_SCHEME_WS) def_p = 80u;
                else if (v.scheme_id == BURL_SCHEME_HTTPS || v.scheme_id == BURL_SCHEME_WSS) def_p = 443u;
                else if (v.scheme_id == BURL_SCHEME_FTP) def_p = 21u;
                if (def_p != 0 && v.port_number == def_p) omit_port = true;
            }
        }
        if (v.has_port && !omit_port) {
            bu_w_putc(&w, ':');
            /* Strip leading zeros from port digits (except single '0') */
            size_t pi = 0;
            while (pi + 1u < v.port.len && v.port.ptr[pi] == '0') pi++;
            bu_w_putn(&w, v.port.ptr + pi, v.port.len - pi);
        }
    }

    bu_w_putn(&w, clean_path, clean_len);
    if (v.has_query) {
        bu_w_putc(&w, '?');
        bu_write_normalized_part(&w, v.query, false);
    }
    if (v.has_fragment) {
        bu_w_putc(&w, '#');
        bu_write_normalized_part(&w, v.fragment, false);
    }

    if (heap_bytes > 0) {
        bu_url_free(burl_default_alloc(), p_work, heap_bytes);
    }

    if (out_buf && out_cap > 0) {
        size_t nul = (w.len < out_cap) ? w.len : (out_cap - 1u);
        out_buf[nul] = '\0';
    }
    if (out_len) *out_len = w.len;
    if (out_buf && out_cap <= w.len) return BURL_ERR_BUFFER_TOO_SMALL;
    return BURL_OK;
}
/* --- End burl.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BURL_IMPLEMENTATION_INCLUDED */
#endif /* BURL_IMPLEMENTATION */
