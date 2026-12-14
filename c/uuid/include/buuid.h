#ifndef BUUID_H
#define BUUID_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef BUUID_API
#  if defined(BUUID_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BUUID_API static __attribute__((unused))
#    else
#      define BUUID_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BUUID_SHARED_BUILD)
#      define BUUID_API __declspec(dllexport)
#    elif defined(BUUID_SHARED)
#      define BUUID_API __declspec(dllimport)
#    else
#      define BUUID_API
#    endif
#  elif defined(BUUID_SHARED_BUILD) && (defined(__GNUC__) || defined(__clang__))
#    define BUUID_API __attribute__((visibility("default")))
#  else
#    define BUUID_API
#  endif
#endif

/* String buffer length constants */
#define BUUID_STR_LEN         36u
#define BUUID_STR_BUF_SIZE    37u
#define BUUID_HEX_LEN         32u
#define BUUID_HEX_BUF_SIZE    33u
#define BUUID_BRACED_LEN      38u
#define BUUID_BRACED_BUF_SIZE 39u

/* 128-bit UUID value type (RFC 4122 / RFC 9562 network byte order) */
typedef struct buuid_t {
    uint8_t data[16];
} buuid_t;

/* UUID variant field (RFC 4122 / RFC 9562 Section 4.1) */
typedef enum buuid_variant_t {
    BUUID_VARIANT_NCS       = 0, /* 0xxx: NCS backward compatibility */
    BUUID_VARIANT_RFC_4122  = 1, /* 10xx: RFC 4122 / RFC 9562 standard */
    BUUID_VARIANT_RFC_9562  = 1, /* Alias for RFC 4122 / IETF variant */
    BUUID_VARIANT_MICROSOFT = 2, /* 110x: Microsoft COM/GUID backward compat */
    BUUID_VARIANT_FUTURE    = 3  /* 111x: Reserved for future definition */
} buuid_variant_t;

/* UUID version field (RFC 4122 / RFC 9562 Section 4.2) */
typedef enum buuid_version_t {
    BUUID_VERSION_UNKNOWN             = -1,
    BUUID_VERSION_TIME_BASED          = 1,
    BUUID_VERSION_DCE_SECURITY        = 2,
    BUUID_VERSION_NAME_BASED_MD5      = 3,
    BUUID_VERSION_RANDOM_NUMBER_BASED = 4,
    BUUID_VERSION_NAME_BASED_SHA1     = 5,
    BUUID_VERSION_TIME_ORDERED_V6     = 6,
    BUUID_VERSION_TIME_ORDERED_EPOCH  = 7,
    BUUID_VERSION_CUSTOM              = 8
} buuid_version_t;

/* Custom entropy callback: must write `len` random bytes to `out` and return 0 on success */
typedef int (*buuid_entropy_fn)(uint8_t *out, size_t len, void *ctx);

/* Streaming SHA-1 context for incremental UUIDv5 name hashing */
typedef struct buuid_v5_ctx_t {
    uint32_t state[5];
    uint64_t total_bytes;
    uint8_t  buffer[64];
    size_t   buffer_len;
} buuid_v5_ctx_t;

/* Monotonic stateful UUIDv7 generator (RFC 9562 Section 6.2) */
typedef struct buuid_v7_state_t {
    uint64_t last_ts_ms;
    uint16_t seq_12bit;
    bool     initialized;
} buuid_v7_state_t;

/* --- Special & Standard Namespace UUIDs --- */

BUUID_API buuid_t buuid_nil(void);
BUUID_API buuid_t buuid_max(void);
BUUID_API buuid_t buuid_ns_dns(void);
BUUID_API buuid_t buuid_ns_url(void);
BUUID_API buuid_t buuid_ns_oid(void);
BUUID_API buuid_t buuid_ns_x500(void);

/* --- Inspection, Comparison & Hashing --- */

BUUID_API bool            buuid_is_nil(buuid_t u);
BUUID_API bool            buuid_is_max(buuid_t u);
BUUID_API buuid_variant_t buuid_variant(buuid_t u);
BUUID_API buuid_version_t buuid_version(buuid_t u);
BUUID_API int             buuid_cmp(buuid_t a, buuid_t b);
BUUID_API bool            buuid_eq(buuid_t a, buuid_t b);
BUUID_API void            buuid_swap(buuid_t *a, buuid_t *b);
BUUID_API uint64_t        buuid_hash(buuid_t u);

/* --- 16-Byte Binary Conversion --- */

BUUID_API buuid_t buuid_from_bytes(const uint8_t bytes[16]);
BUUID_API void    buuid_to_bytes(buuid_t u, uint8_t out_bytes[16]);

/* --- String Formatting & Parsing --- */

/* Formats canonical lowercase "xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx". Returns 36 or -1 on error. */
BUUID_API int  buuid_to_string(buuid_t u, char *buf, size_t buf_size);
/* Formats canonical uppercase "XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX". Returns 36 or -1 on error. */
BUUID_API int  buuid_to_string_upper(buuid_t u, char *buf, size_t buf_size);
/* Formats compact 32-hex string without hyphens. Returns 32 or -1 on error. */
BUUID_API int  buuid_to_hex(buuid_t u, char *buf, size_t buf_size, bool uppercase);
/* Formats braced "{xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx}". Returns 38 or -1 on error. */
BUUID_API int  buuid_to_braced(buuid_t u, char *buf, size_t buf_size, bool uppercase);

/*
 * Strict parser supporting:
 *   - Canonical: "xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx"
 *   - Braced:    "{xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx}"
 *   - URN:       "urn:uuid:xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx"
 *   - Compact:   "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx" (32 hex chars)
 */
BUUID_API bool buuid_parse(const char *str, buuid_t *out);
BUUID_API bool buuid_parse_n(const char *str, size_t len, buuid_t *out);

/* --- Entropy & Clock Helpers --- */

BUUID_API int      buuid_os_entropy(uint8_t *out, size_t len);
BUUID_API uint64_t buuid_unix_time_ms(void);

/* --- UUIDv4 (Random) --- */

BUUID_API buuid_t buuid_v4_from_random(const uint8_t random_bytes[16]);
BUUID_API int     buuid_v4_gen(buuid_t *out);
BUUID_API int     buuid_v4_gen_custom(buuid_t *out, buuid_entropy_fn entropy_fn, void *ctx);

/* --- UUIDv5 (SHA-1 Namespace Name-Based) --- */

BUUID_API void    buuid_v5_init(buuid_v5_ctx_t *ctx, buuid_t ns_uuid);
BUUID_API void    buuid_v5_update(buuid_v5_ctx_t *ctx, const void *data, size_t len);
BUUID_API buuid_t buuid_v5_final(buuid_v5_ctx_t *ctx);
BUUID_API buuid_t buuid_v5_gen(buuid_t ns_uuid, const void *name, size_t name_len);
BUUID_API buuid_t buuid_v5_gen_str(buuid_t ns_uuid, const char *name_cstr);

/* --- UUIDv7 (RFC 9562 Unix Epoch Time-Ordered) --- */

BUUID_API buuid_t buuid_v7_from_parts(uint64_t unix_ts_ms,
                                      uint16_t rand_a_12bit,
                                      const uint8_t rand_b_bytes[8]);
BUUID_API int     buuid_v7_gen(buuid_t *out);
BUUID_API int     buuid_v7_gen_custom(buuid_t *out,
                                      uint64_t unix_ts_ms,
                                      buuid_entropy_fn entropy_fn,
                                      void *ctx);

BUUID_API void    buuid_v7_state_init(buuid_v7_state_t *st);
BUUID_API int     buuid_v7_state_next_at(buuid_v7_state_t *st,
                                         uint64_t now_ts_ms,
                                         const uint8_t rand_bytes[10],
                                         buuid_t *out);
BUUID_API int     buuid_v7_state_next(buuid_v7_state_t *st, buuid_t *out);
BUUID_API bool    buuid_v7_timestamp_ms(buuid_t u, uint64_t *out_unix_ts_ms);

#ifdef __cplusplus
}
#endif

#endif /* BUUID_H */
