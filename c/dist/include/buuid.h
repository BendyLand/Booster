/*
 * single_header/buuid.h - Single-Header Pure C11 Boost.UUID Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BUUID_IMPLEMENTATION
 *       #include "buuid.h"
 *     In all other files:
 *       #include "buuid.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BUUID_HEADER_ONLY
 *       #include "buuid.h"
 */
#ifdef BUUID_HEADER_ONLY
#  ifndef BUUID_STATIC
#    define BUUID_STATIC
#  endif
#  ifndef BUUID_IMPLEMENTATION
#    define BUUID_IMPLEMENTATION
#  endif
#endif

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

#ifdef BUUID_IMPLEMENTATION
#ifndef BUUID_IMPLEMENTATION_INCLUDED
#define BUUID_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BUUID_AMALGAMATED 1

/* --- Begin buuid_internal.h --- */
#ifndef BUUID_INTERNAL_H
#define BUUID_INTERNAL_H


#include <stdio.h>
#include <string.h>
#include <time.h>

static inline uint32_t buuid_rotl32(uint32_t x, unsigned int n) {
    return (uint32_t)((x << n) | (x >> (32u - n)));
}

static inline uint32_t buuid_load_be32(const uint8_t p[4]) {
    return ((uint32_t)p[0] << 24) |
           ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  |
           ((uint32_t)p[3]);
}

static inline void buuid_store_be32(uint8_t p[4], uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xFFu);
    p[1] = (uint8_t)((v >> 16) & 0xFFu);
    p[2] = (uint8_t)((v >> 8) & 0xFFu);
    p[3] = (uint8_t)(v & 0xFFu);
}

static inline uint64_t buuid_load_be64(const uint8_t p[8]) {
    return ((uint64_t)p[0] << 56) |
           ((uint64_t)p[1] << 48) |
           ((uint64_t)p[2] << 40) |
           ((uint64_t)p[3] << 32) |
           ((uint64_t)p[4] << 24) |
           ((uint64_t)p[5] << 16) |
           ((uint64_t)p[6] << 8)  |
           ((uint64_t)p[7]);
}

#endif /* BUUID_INTERNAL_H */
/* --- End buuid_internal.h --- */

/* --- Begin buuid.c --- */
/* --- Special & Standard Namespace UUIDs --- */

BUUID_API buuid_t buuid_nil(void) {
    buuid_t u;
    memset(u.data, 0, sizeof(u.data));
    return u;
}

BUUID_API buuid_t buuid_max(void) {
    buuid_t u;
    memset(u.data, 0xFF, sizeof(u.data));
    return u;
}

BUUID_API buuid_t buuid_ns_dns(void) {
    /* 6ba7b810-9dad-11d1-80b4-00c04fd430c8 */
    static const buuid_t ns = {{
        0x6bu, 0xa7u, 0xb8u, 0x10u, 0x9du, 0xadu, 0x11u, 0xd1u,
        0x80u, 0xb4u, 0x00u, 0xc0u, 0x4fu, 0xd4u, 0x30u, 0xc8u
    }};
    return ns;
}

BUUID_API buuid_t buuid_ns_url(void) {
    /* 6ba7b811-9dad-11d1-80b4-00c04fd430c8 */
    static const buuid_t ns = {{
        0x6bu, 0xa7u, 0xb8u, 0x11u, 0x9du, 0xadu, 0x11u, 0xd1u,
        0x80u, 0xb4u, 0x00u, 0xc0u, 0x4fu, 0xd4u, 0x30u, 0xc8u
    }};
    return ns;
}

BUUID_API buuid_t buuid_ns_oid(void) {
    /* 6ba7b812-9dad-11d1-80b4-00c04fd430c8 */
    static const buuid_t ns = {{
        0x6bu, 0xa7u, 0xb8u, 0x12u, 0x9du, 0xadu, 0x11u, 0xd1u,
        0x80u, 0xb4u, 0x00u, 0xc0u, 0x4fu, 0xd4u, 0x30u, 0xc8u
    }};
    return ns;
}

BUUID_API buuid_t buuid_ns_x500(void) {
    /* 6ba7b814-9dad-11d1-80b4-00c04fd430c8 */
    static const buuid_t ns = {{
        0x6bu, 0xa7u, 0xb8u, 0x14u, 0x9du, 0xadu, 0x11u, 0xd1u,
        0x80u, 0xb4u, 0x00u, 0xc0u, 0x4fu, 0xd4u, 0x30u, 0xc8u
    }};
    return ns;
}

/* --- Inspection, Comparison & Hashing --- */

BUUID_API bool buuid_is_nil(buuid_t u) {
    uint8_t acc = 0;
    for (size_t i = 0; i < 16u; ++i) {
        acc |= u.data[i];
    }
    return acc == 0u;
}

BUUID_API bool buuid_is_max(buuid_t u) {
    uint8_t acc = 0xFFu;
    for (size_t i = 0; i < 16u; ++i) {
        acc &= u.data[i];
    }
    return acc == 0xFFu;
}

BUUID_API buuid_variant_t buuid_variant(buuid_t u) {
    uint8_t octet8 = u.data[8];
    if ((octet8 & 0x80u) == 0x00u) {
        return BUUID_VARIANT_NCS;
    }
    if ((octet8 & 0xC0u) == 0x80u) {
        return BUUID_VARIANT_RFC_4122;
    }
    if ((octet8 & 0xE0u) == 0xC0u) {
        return BUUID_VARIANT_MICROSOFT;
    }
    return BUUID_VARIANT_FUTURE;
}

BUUID_API buuid_version_t buuid_version(buuid_t u) {
    if (buuid_is_nil(u) || buuid_is_max(u)) {
        return BUUID_VERSION_UNKNOWN;
    }
    uint8_t ver = (uint8_t)((u.data[6] >> 4) & 0x0Fu);
    if (ver >= 1u && ver <= 8u) {
        return (buuid_version_t)ver;
    }
    return BUUID_VERSION_UNKNOWN;
}

BUUID_API int buuid_cmp(buuid_t a, buuid_t b) {
    for (size_t i = 0; i < 16u; ++i) {
        if (a.data[i] != b.data[i]) {
            return (a.data[i] < b.data[i]) ? -1 : 1;
        }
    }
    return 0;
}

BUUID_API bool buuid_eq(buuid_t a, buuid_t b) {
    return memcmp(a.data, b.data, 16u) == 0;
}

BUUID_API void buuid_swap(buuid_t *a, buuid_t *b) {
    if (!a || !b) {
        return;
    }
    buuid_t tmp = *a;
    *a = *b;
    *b = tmp;
}

static uint64_t buuid_mix64(uint64_t x) {
    x ^= x >> 30;
    x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27;
    x *= 0x94d049bb133111ebULL;
    x ^= x >> 31;
    return x;
}

BUUID_API uint64_t buuid_hash(buuid_t u) {
    uint64_t hi = buuid_load_be64(u.data);
    uint64_t lo = buuid_load_be64(u.data + 8);
    uint64_t h1 = buuid_mix64(hi ^ 0x9e3779b97f4a7c15ULL);
    uint64_t h2 = buuid_mix64(lo);
    return buuid_mix64(h1 ^ (h2 + 0x9e3779b97f4a7c15ULL + (h1 << 6) + (h1 >> 2)));
}

/* --- 16-Byte Binary Conversion --- */

BUUID_API buuid_t buuid_from_bytes(const uint8_t bytes[16]) {
    buuid_t u;
    if (!bytes) {
        memset(u.data, 0, 16u);
    } else {
        memcpy(u.data, bytes, 16u);
    }
    return u;
}

BUUID_API void buuid_to_bytes(buuid_t u, uint8_t out_bytes[16]) {
    if (!out_bytes) {
        return;
    }
    memcpy(out_bytes, u.data, 16u);
}

/* --- String Formatting & Parsing --- */

static void buuid_format_canonical(buuid_t u, char *out, bool uppercase) {
    static const char hex_lo[] = "0123456789abcdef";
    static const char hex_hi[] = "0123456789ABCDEF";
    const char *digits = uppercase ? hex_hi : hex_lo;

    size_t pos = 0;
    for (size_t i = 0; i < 16u; ++i) {
        if (i == 4u || i == 6u || i == 8u || i == 10u) {
            out[pos++] = '-';
        }
        out[pos++] = digits[(u.data[i] >> 4) & 0x0Fu];
        out[pos++] = digits[u.data[i] & 0x0Fu];
    }
    out[pos] = '\0';
}

BUUID_API int buuid_to_string(buuid_t u, char *buf, size_t buf_size) {
    if (!buf || buf_size < BUUID_STR_BUF_SIZE) {
        return -1;
    }
    buuid_format_canonical(u, buf, false);
    return (int)BUUID_STR_LEN;
}

BUUID_API int buuid_to_string_upper(buuid_t u, char *buf, size_t buf_size) {
    if (!buf || buf_size < BUUID_STR_BUF_SIZE) {
        return -1;
    }
    buuid_format_canonical(u, buf, true);
    return (int)BUUID_STR_LEN;
}

BUUID_API int buuid_to_hex(buuid_t u, char *buf, size_t buf_size, bool uppercase) {
    static const char hex_lo[] = "0123456789abcdef";
    static const char hex_hi[] = "0123456789ABCDEF";
    const char *digits = uppercase ? hex_hi : hex_lo;

    if (!buf || buf_size < BUUID_HEX_BUF_SIZE) {
        return -1;
    }
    for (size_t i = 0; i < 16u; ++i) {
        buf[i * 2u]      = digits[(u.data[i] >> 4) & 0x0Fu];
        buf[i * 2u + 1u] = digits[u.data[i] & 0x0Fu];
    }
    buf[BUUID_HEX_LEN] = '\0';
    return (int)BUUID_HEX_LEN;
}

BUUID_API int buuid_to_braced(buuid_t u, char *buf, size_t buf_size, bool uppercase) {
    if (!buf || buf_size < BUUID_BRACED_BUF_SIZE) {
        return -1;
    }
    buf[0] = '{';
    buuid_format_canonical(u, buf + 1, uppercase);
    buf[BUUID_BRACED_LEN - 1u] = '}';
    buf[BUUID_BRACED_LEN]      = '\0';
    return (int)BUUID_BRACED_LEN;
}

static int buuid_hex_nibble(char c) {
    if (c >= '0' && c <= '9') {
        return (int)(c - '0');
    }
    if (c >= 'a' && c <= 'f') {
        return (int)(c - 'a') + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return (int)(c - 'A') + 10;
    }
    return -1;
}

static char buuid_ascii_lower(char c) {
    if (c >= 'A' && c <= 'Z') {
        return (char)(c + ('a' - 'A'));
    }
    return c;
}

BUUID_API bool buuid_parse_n(const char *str, size_t len, buuid_t *out) {
    if (!str || !out) {
        return false;
    }

    const char *p = str;
    size_t rem = len;

    /* Check for braced "{...}" (supports "{8-4-4-4-12}" or "{32-hex}") */
    if (rem >= 2u && p[0] == '{') {
        if (p[rem - 1u] != '}') {
            return false;
        }
        p += 1;
        rem -= 2u;
        /* Reject nested braces */
        if (rem > 0u && (p[0] == '{' || p[rem - 1u] == '}')) {
            return false;
        }
    } else if (rem == 45u) {
        /* Check case-insensitive "urn:uuid:" prefix followed by canonical 36-char UUID */
        static const char prefix[9] = {'u', 'r', 'n', ':', 'u', 'u', 'i', 'd', ':'};
        for (size_t i = 0; i < 9u; ++i) {
            if (buuid_ascii_lower(p[i]) != prefix[i]) {
                return false;
            }
        }
        p += 9;
        rem -= 9u;
    }

    buuid_t parsed;
    if (rem == 36u) {
        /* Canonical 8-4-4-4-12 with hyphens strictly at indices 8, 13, 18, 23 */
        if (p[8] != '-' || p[13] != '-' || p[18] != '-' || p[23] != '-') {
            return false;
        }
        size_t pos = 0;
        for (size_t i = 0; i < 16u; ++i) {
            if (i == 4u || i == 6u || i == 8u || i == 10u) {
                pos++; /* skip verified hyphen */
            }
            int hi = buuid_hex_nibble(p[pos++]);
            int lo = buuid_hex_nibble(p[pos++]);
            if (hi < 0 || lo < 0) {
                return false;
            }
            parsed.data[i] = (uint8_t)((hi << 4) | lo);
        }
    } else if (rem == 32u) {
        for (size_t i = 0; i < 16u; ++i) {
            int hi = buuid_hex_nibble(p[i * 2u]);
            int lo = buuid_hex_nibble(p[i * 2u + 1u]);
            if (hi < 0 || lo < 0) {
                return false;
            }
            parsed.data[i] = (uint8_t)((hi << 4) | lo);
        }
    } else {
        return false;
    }

    *out = parsed;
    return true;
}

BUUID_API bool buuid_parse(const char *str, buuid_t *out) {
    if (!str) {
        return false;
    }
    return buuid_parse_n(str, strlen(str), out);
}

/* --- Entropy & Clock Helpers --- */

BUUID_API int buuid_os_entropy(uint8_t *out, size_t len) {
    if (!out && len > 0u) {
        return -1;
    }
    if (len == 0u) {
        return 0;
    }
    FILE *fp = fopen("/dev/urandom", "rb");
    if (!fp) {
        return -1;
    }
    size_t got = fread(out, 1u, len, fp);
    fclose(fp);
    return (got == len) ? 0 : -1;
}

BUUID_API uint64_t buuid_unix_time_ms(void) {
    struct timespec ts;
    if (timespec_get(&ts, TIME_UTC) == TIME_UTC) {
        return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
    }
    time_t now = time(NULL);
    return (now > 0) ? ((uint64_t)now * 1000ULL) : 0ULL;
}

/* --- UUIDv4 (Random) --- */

BUUID_API buuid_t buuid_v4_from_random(const uint8_t random_bytes[16]) {
    buuid_t u;
    if (random_bytes) {
        memcpy(u.data, random_bytes, 16u);
    } else {
        memset(u.data, 0, 16u);
    }
    /* Set version 4 (0100) and RFC 4122 / 9562 variant (10xx) */
    u.data[6] = (uint8_t)((u.data[6] & 0x0Fu) | 0x40u);
    u.data[8] = (uint8_t)((u.data[8] & 0x3Fu) | 0x80u);
    return u;
}

BUUID_API int buuid_v4_gen(buuid_t *out) {
    if (!out) {
        return -1;
    }
    uint8_t rnd[16];
    if (buuid_os_entropy(rnd, sizeof(rnd)) != 0) {
        return -1;
    }
    *out = buuid_v4_from_random(rnd);
    return 0;
}

BUUID_API int buuid_v4_gen_custom(buuid_t *out, buuid_entropy_fn entropy_fn, void *ctx) {
    if (!out || !entropy_fn) {
        return -1;
    }
    uint8_t rnd[16];
    if (entropy_fn(rnd, sizeof(rnd), ctx) != 0) {
        return -1;
    }
    *out = buuid_v4_from_random(rnd);
    return 0;
}

/* --- UUIDv5 (SHA-1 Namespace Name-Based, RFC 3174 + RFC 4122/9562) --- */

static void buuid_sha1_process_block(uint32_t state[5], const uint8_t block[64]) {
    uint32_t w[80];
    for (size_t i = 0; i < 16u; ++i) {
        w[i] = buuid_load_be32(block + i * 4u);
    }
    for (size_t i = 16u; i < 80u; ++i) {
        w[i] = buuid_rotl32(w[i - 3u] ^ w[i - 8u] ^ w[i - 14u] ^ w[i - 16u], 1u);
    }

    uint32_t a = state[0];
    uint32_t b = state[1];
    uint32_t c = state[2];
    uint32_t d = state[3];
    uint32_t e = state[4];

    for (size_t i = 0; i < 80u; ++i) {
        uint32_t f;
        uint32_t k;
        if (i < 20u) {
            f = (b & c) | ((~b) & d);
            k = 0x5A827999u;
        } else if (i < 40u) {
            f = b ^ c ^ d;
            k = 0x6ED9EBA1u;
        } else if (i < 60u) {
            f = (b & c) | (b & d) | (c & d);
            k = 0x8F1BBCDCu;
        } else {
            f = b ^ c ^ d;
            k = 0xCA62C1D6u;
        }
        uint32_t temp = buuid_rotl32(a, 5u) + f + e + k + w[i];
        e = d;
        d = c;
        c = buuid_rotl32(b, 30u);
        b = a;
        a = temp;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
}

static void buuid_sha1_update(buuid_v5_ctx_t *ctx, const uint8_t *bytes, size_t len) {
    if (len == 0u) {
        return;
    }
    ctx->total_bytes += (uint64_t)len;

    if (ctx->buffer_len > 0u) {
        size_t need = 64u - ctx->buffer_len;
        if (len < need) {
            memcpy(ctx->buffer + ctx->buffer_len, bytes, len);
            ctx->buffer_len += len;
            return;
        }
        memcpy(ctx->buffer + ctx->buffer_len, bytes, need);
        buuid_sha1_process_block(ctx->state, ctx->buffer);
        ctx->buffer_len = 0u;
        bytes += need;
        len -= need;
    }

    while (len >= 64u) {
        buuid_sha1_process_block(ctx->state, bytes);
        bytes += 64u;
        len -= 64u;
    }

    if (len > 0u) {
        memcpy(ctx->buffer, bytes, len);
        ctx->buffer_len = len;
    }
}

BUUID_API void buuid_v5_init(buuid_v5_ctx_t *ctx, buuid_t ns_uuid) {
    if (!ctx) {
        return;
    }
    ctx->state[0]    = 0x67452301u;
    ctx->state[1]    = 0xEFCDAB89u;
    ctx->state[2]    = 0x98BADCFEu;
    ctx->state[3]    = 0x10325476u;
    ctx->state[4]    = 0xC3D2E1F0u;
    ctx->total_bytes = 0u;
    ctx->buffer_len  = 0u;
    buuid_sha1_update(ctx, ns_uuid.data, 16u);
}

BUUID_API void buuid_v5_update(buuid_v5_ctx_t *ctx, const void *data, size_t len) {
    if (!ctx || (!data && len > 0u)) {
        return;
    }
    buuid_sha1_update(ctx, (const uint8_t *)data, len);
}

BUUID_API buuid_t buuid_v5_final(buuid_v5_ctx_t *ctx) {
    if (!ctx) {
        return buuid_nil();
    }

    uint64_t bit_len = ctx->total_bytes * 8ULL;
    uint8_t pad = 0x80u;
    buuid_sha1_update(ctx, &pad, 1u);

    uint8_t zero = 0x00u;
    while (ctx->buffer_len != 56u) {
        buuid_sha1_update(ctx, &zero, 1u);
    }

    uint8_t len_be[8];
    buuid_store_be32(len_be, (uint32_t)(bit_len >> 32));
    buuid_store_be32(len_be + 4, (uint32_t)(bit_len & 0xFFFFFFFFULL));
    buuid_sha1_update(ctx, len_be, 8u);

    /* Extract first 16 bytes of 20-byte SHA-1 digest */
    buuid_t out;
    buuid_store_be32(out.data,      ctx->state[0]);
    buuid_store_be32(out.data + 4,  ctx->state[1]);
    buuid_store_be32(out.data + 8,  ctx->state[2]);
    buuid_store_be32(out.data + 12, ctx->state[3]);

    /* Set version 5 (0101) and RFC 4122 / 9562 variant (10xx) */
    out.data[6] = (uint8_t)((out.data[6] & 0x0Fu) | 0x50u);
    out.data[8] = (uint8_t)((out.data[8] & 0x3Fu) | 0x80u);

    /* Wipe temporary hash state */
    memset(ctx, 0, sizeof(*ctx));
    return out;
}

BUUID_API buuid_t buuid_v5_gen(buuid_t ns_uuid, const void *name, size_t name_len) {
    buuid_v5_ctx_t ctx;
    buuid_v5_init(&ctx, ns_uuid);
    if (name && name_len > 0u) {
        buuid_v5_update(&ctx, name, name_len);
    }
    return buuid_v5_final(&ctx);
}

BUUID_API buuid_t buuid_v5_gen_str(buuid_t ns_uuid, const char *name_cstr) {
    if (!name_cstr) {
        return buuid_v5_gen(ns_uuid, NULL, 0u);
    }
    return buuid_v5_gen(ns_uuid, name_cstr, strlen(name_cstr));
}

/* --- UUIDv7 (RFC 9562 Unix Epoch Time-Ordered) --- */

BUUID_API buuid_t buuid_v7_from_parts(uint64_t unix_ts_ms,
                                      uint16_t rand_a_12bit,
                                      const uint8_t rand_b_bytes[8]) {
    buuid_t u;
    /* 48-bit big-endian Unix timestamp in milliseconds */
    u.data[0] = (uint8_t)((unix_ts_ms >> 40) & 0xFFu);
    u.data[1] = (uint8_t)((unix_ts_ms >> 32) & 0xFFu);
    u.data[2] = (uint8_t)((unix_ts_ms >> 24) & 0xFFu);
    u.data[3] = (uint8_t)((unix_ts_ms >> 16) & 0xFFu);
    u.data[4] = (uint8_t)((unix_ts_ms >> 8)  & 0xFFu);
    u.data[5] = (uint8_t)(unix_ts_ms & 0xFFu);

    /* 4-bit version 7 (0111) + 12-bit rand_a */
    uint16_t ra = (uint16_t)(rand_a_12bit & 0x0FFFu);
    u.data[6] = (uint8_t)(0x70u | ((ra >> 8) & 0x0Fu));
    u.data[7] = (uint8_t)(ra & 0xFFu);

    /* 2-bit variant (10) + 62-bit rand_b */
    if (rand_b_bytes) {
        memcpy(u.data + 8, rand_b_bytes, 8u);
    } else {
        memset(u.data + 8, 0, 8u);
    }
    u.data[8] = (uint8_t)((u.data[8] & 0x3Fu) | 0x80u);
    return u;
}

BUUID_API int buuid_v7_gen_custom(buuid_t *out,
                                  uint64_t unix_ts_ms,
                                  buuid_entropy_fn entropy_fn,
                                  void *ctx) {
    if (!out || !entropy_fn) {
        return -1;
    }
    uint8_t rnd[10];
    if (entropy_fn(rnd, sizeof(rnd), ctx) != 0) {
        return -1;
    }
    uint16_t rand_a = (uint16_t)(((uint16_t)(rnd[0] & 0x0Fu) << 8) | rnd[1]);
    *out = buuid_v7_from_parts(unix_ts_ms, rand_a, rnd + 2);
    return 0;
}

BUUID_API int buuid_v7_gen(buuid_t *out) {
    if (!out) {
        return -1;
    }
    uint8_t rnd[10];
    if (buuid_os_entropy(rnd, sizeof(rnd)) != 0) {
        return -1;
    }
    uint16_t rand_a = (uint16_t)(((uint16_t)(rnd[0] & 0x0Fu) << 8) | rnd[1]);
    *out = buuid_v7_from_parts(buuid_unix_time_ms(), rand_a, rnd + 2);
    return 0;
}

BUUID_API void buuid_v7_state_init(buuid_v7_state_t *st) {
    if (!st) {
        return;
    }
    st->last_ts_ms  = 0ULL;
    st->seq_12bit   = 0u;
    st->initialized = false;
}

BUUID_API int buuid_v7_state_next_at(buuid_v7_state_t *st,
                                     uint64_t now_ts_ms,
                                     const uint8_t rand_bytes[10],
                                     buuid_t *out) {
    if (!st || !rand_bytes || !out) {
        return -1;
    }

    /* Cap timestamp to 48 bits */
    now_ts_ms &= 0x0000FFFFFFFFFFFFULL;

    if (!st->initialized || now_ts_ms > st->last_ts_ms) {
        st->last_ts_ms  = now_ts_ms;
        /* Seed 11 random bits (0..2047) so at least 2048 increments remain in the same ms */
        st->seq_12bit   = (uint16_t)(((uint16_t)(rand_bytes[0] & 0x07u) << 8) | rand_bytes[1]);
        st->initialized = true;
    } else {
        /* Same millisecond or wall-clock regression: advance 12-bit monotonic counter */
        st->seq_12bit++;
        if (st->seq_12bit > 0x0FFFu) {
            /* Counter overflow: carry into timestamp and re-seed low bits */
            st->last_ts_ms = (st->last_ts_ms + 1ULL) & 0x0000FFFFFFFFFFFFULL;
            st->seq_12bit  = (uint16_t)(((uint16_t)(rand_bytes[0] & 0x07u) << 8) | rand_bytes[1]);
        }
    }

    *out = buuid_v7_from_parts(st->last_ts_ms, st->seq_12bit, rand_bytes + 2);
    return 0;
}

BUUID_API int buuid_v7_state_next(buuid_v7_state_t *st, buuid_t *out) {
    if (!st || !out) {
        return -1;
    }
    uint8_t rnd[10];
    if (buuid_os_entropy(rnd, sizeof(rnd)) != 0) {
        return -1;
    }
    return buuid_v7_state_next_at(st, buuid_unix_time_ms(), rnd, out);
}

BUUID_API bool buuid_v7_timestamp_ms(buuid_t u, uint64_t *out_unix_ts_ms) {
    if (buuid_version(u) != BUUID_VERSION_TIME_ORDERED_EPOCH) {
        return false;
    }
    if (out_unix_ts_ms) {
        *out_unix_ts_ms =
            ((uint64_t)u.data[0] << 40) |
            ((uint64_t)u.data[1] << 32) |
            ((uint64_t)u.data[2] << 24) |
            ((uint64_t)u.data[3] << 16) |
            ((uint64_t)u.data[4] << 8)  |
            ((uint64_t)u.data[5]);
    }
    return true;
}
/* --- End buuid.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BUUID_IMPLEMENTATION_INCLUDED */
#endif /* BUUID_IMPLEMENTATION */
