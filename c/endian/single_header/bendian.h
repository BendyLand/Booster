/*
 * single_header/bendian.h - Single-Header Pure C11 Boost.Endian Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BENDIAN_IMPLEMENTATION
 *       #include "bendian.h"
 *     In all other files:
 *       #include "bendian.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BENDIAN_HEADER_ONLY
 *       #include "bendian.h"
 */
#ifdef BENDIAN_HEADER_ONLY
#  ifndef BENDIAN_STATIC
#    define BENDIAN_STATIC
#  endif
#  ifndef BENDIAN_IMPLEMENTATION
#    define BENDIAN_IMPLEMENTATION
#  endif
#endif

#ifndef BENDIAN_H
#define BENDIAN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef BENDIAN_API
#  if defined(BENDIAN_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BENDIAN_API static __attribute__((unused))
#    else
#      define BENDIAN_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BENDIAN_SHARED_BUILD)
#      define BENDIAN_API __declspec(dllexport)
#    elif defined(BENDIAN_SHARED)
#      define BENDIAN_API __declspec(dllimport)
#    else
#      define BENDIAN_API
#    endif
#  elif defined(BENDIAN_SHARED_BUILD) && (defined(__GNUC__) || defined(__clang__))
#    define BENDIAN_API __attribute__((visibility("default")))
#  else
#    define BENDIAN_API
#  endif
#endif

/* Compile-time endianness detection (with runtime fallback safe on any host) */
#if defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__) && (__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
#  define BENDIAN_IS_LITTLE 1
#  define BENDIAN_IS_BIG    0
#elif defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
#  define BENDIAN_IS_LITTLE 0
#  define BENDIAN_IS_BIG    1
#elif defined(_WIN32) || defined(__LITTLE_ENDIAN__) || defined(__x86_64__) || defined(__i386__) || defined(__aarch64__)
#  define BENDIAN_IS_LITTLE 1
#  define BENDIAN_IS_BIG    0
#elif defined(__BIG_ENDIAN__)
#  define BENDIAN_IS_LITTLE 0
#  define BENDIAN_IS_BIG    1
#endif

typedef enum bendian_order_t {
    BENDIAN_ORDER_LITTLE = 0,
    BENDIAN_ORDER_BIG    = 1
} bendian_order_t;

/*
 * Unaligned 1-byte-aligned wire-format buffer structs (Boost.Endian buffer types).
 * Because every struct contains only a uint8_t array, alignof == 1 in pure ISO C11
 * with zero compiler-specific #pragma pack attributes required.
 */
typedef struct { uint8_t bytes[2]; } bendian_be_u16_buf_t;
typedef struct { uint8_t bytes[3]; } bendian_be_u24_buf_t;
typedef struct { uint8_t bytes[4]; } bendian_be_u32_buf_t;
typedef struct { uint8_t bytes[8]; } bendian_be_u64_buf_t;

typedef struct { uint8_t bytes[2]; } bendian_le_u16_buf_t;
typedef struct { uint8_t bytes[3]; } bendian_le_u24_buf_t;
typedef struct { uint8_t bytes[4]; } bendian_le_u32_buf_t;
typedef struct { uint8_t bytes[8]; } bendian_le_u64_buf_t;

typedef struct { uint8_t bytes[2]; } bendian_be_i16_buf_t;
typedef struct { uint8_t bytes[3]; } bendian_be_i24_buf_t;
typedef struct { uint8_t bytes[4]; } bendian_be_i32_buf_t;
typedef struct { uint8_t bytes[8]; } bendian_be_i64_buf_t;

typedef struct { uint8_t bytes[2]; } bendian_le_i16_buf_t;
typedef struct { uint8_t bytes[3]; } bendian_le_i24_buf_t;
typedef struct { uint8_t bytes[4]; } bendian_le_i32_buf_t;
typedef struct { uint8_t bytes[8]; } bendian_le_i64_buf_t;

/* --- Host Order & Unconditional Byte Reversal (boost::endian::endian_reverse) --- */

BENDIAN_API bendian_order_t bendian_native_order(void);

BENDIAN_API uint16_t bendian_reverse_u16(uint16_t x);
BENDIAN_API int16_t  bendian_reverse_i16(int16_t x);
BENDIAN_API uint32_t bendian_reverse_u24(uint32_t x);
BENDIAN_API uint32_t bendian_reverse_u32(uint32_t x);
BENDIAN_API int32_t  bendian_reverse_i32(int32_t x);
BENDIAN_API uint64_t bendian_reverse_u64(uint64_t x);
BENDIAN_API int64_t  bendian_reverse_i64(int64_t x);

/* --- Conditional Native <-> Big/Little Conversions --- */

BENDIAN_API uint16_t bendian_native_to_be_u16(uint16_t x);
BENDIAN_API uint32_t bendian_native_to_be_u32(uint32_t x);
BENDIAN_API uint64_t bendian_native_to_be_u64(uint64_t x);

BENDIAN_API uint16_t bendian_be_to_native_u16(uint16_t x);
BENDIAN_API uint32_t bendian_be_to_native_u32(uint32_t x);
BENDIAN_API uint64_t bendian_be_to_native_u64(uint64_t x);

BENDIAN_API uint16_t bendian_native_to_le_u16(uint16_t x);
BENDIAN_API uint32_t bendian_native_to_le_u32(uint32_t x);
BENDIAN_API uint64_t bendian_native_to_le_u64(uint64_t x);

BENDIAN_API uint16_t bendian_le_to_native_u16(uint16_t x);
BENDIAN_API uint32_t bendian_le_to_native_u32(uint32_t x);
BENDIAN_API uint64_t bendian_le_to_native_u64(uint64_t x);

/* --- Unaligned Big-Endian Load / Store (16 / 24 / 32 / 64-bit, unsigned & signed) --- */

BENDIAN_API uint16_t bendian_load_be_u16(const void *src);
BENDIAN_API uint32_t bendian_load_be_u24(const void *src);
BENDIAN_API uint32_t bendian_load_be_u32(const void *src);
BENDIAN_API uint64_t bendian_load_be_u64(const void *src);

BENDIAN_API void     bendian_store_be_u16(void *dst, uint16_t v);
BENDIAN_API void     bendian_store_be_u24(void *dst, uint32_t v);
BENDIAN_API void     bendian_store_be_u32(void *dst, uint32_t v);
BENDIAN_API void     bendian_store_be_u64(void *dst, uint64_t v);

BENDIAN_API int16_t  bendian_load_be_i16(const void *src);
BENDIAN_API int32_t  bendian_load_be_i24(const void *src);
BENDIAN_API int32_t  bendian_load_be_i32(const void *src);
BENDIAN_API int64_t  bendian_load_be_i64(const void *src);

BENDIAN_API void     bendian_store_be_i16(void *dst, int16_t v);
BENDIAN_API void     bendian_store_be_i24(void *dst, int32_t v);
BENDIAN_API void     bendian_store_be_i32(void *dst, int32_t v);
BENDIAN_API void     bendian_store_be_i64(void *dst, int64_t v);

/* --- Unaligned Little-Endian Load / Store (16 / 24 / 32 / 64-bit, unsigned & signed) --- */

BENDIAN_API uint16_t bendian_load_le_u16(const void *src);
BENDIAN_API uint32_t bendian_load_le_u24(const void *src);
BENDIAN_API uint32_t bendian_load_le_u32(const void *src);
BENDIAN_API uint64_t bendian_load_le_u64(const void *src);

BENDIAN_API void     bendian_store_le_u16(void *dst, uint16_t v);
BENDIAN_API void     bendian_store_le_u24(void *dst, uint32_t v);
BENDIAN_API void     bendian_store_le_u32(void *dst, uint32_t v);
BENDIAN_API void     bendian_store_le_u64(void *dst, uint64_t v);

BENDIAN_API int16_t  bendian_load_le_i16(const void *src);
BENDIAN_API int32_t  bendian_load_le_i24(const void *src);
BENDIAN_API int32_t  bendian_load_le_i32(const void *src);
BENDIAN_API int64_t  bendian_load_le_i64(const void *src);

BENDIAN_API void     bendian_store_le_i16(void *dst, int16_t v);
BENDIAN_API void     bendian_store_le_i24(void *dst, int32_t v);
BENDIAN_API void     bendian_store_le_i32(void *dst, int32_t v);
BENDIAN_API void     bendian_store_le_i64(void *dst, int64_t v);

/* --- Unaligned IEEE-754 Float / Double Big & Little-Endian Load / Store --- */

BENDIAN_API float    bendian_load_be_f32(const void *src);
BENDIAN_API double   bendian_load_be_f64(const void *src);
BENDIAN_API void     bendian_store_be_f32(void *dst, float v);
BENDIAN_API void     bendian_store_be_f64(void *dst, double v);

BENDIAN_API float    bendian_load_le_f32(const void *src);
BENDIAN_API double   bendian_load_le_f64(const void *src);
BENDIAN_API void     bendian_store_le_f32(void *dst, float v);
BENDIAN_API void     bendian_store_le_f64(void *dst, double v);

#ifdef __cplusplus
}
#endif

#endif /* BENDIAN_H */

#ifdef BENDIAN_IMPLEMENTATION
#ifndef BENDIAN_IMPLEMENTATION_INCLUDED
#define BENDIAN_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BENDIAN_AMALGAMATED 1

/* --- Begin bendian_internal.h --- */
#ifndef BENDIAN_INTERNAL_H
#define BENDIAN_INTERNAL_H


#include <string.h>

/* Sign-extend a 24-bit unsigned integer (0..0xFFFFFF) to signed two's-complement int32_t */
static inline int32_t bendian_sign_extend_24(uint32_t u24) {
    u24 &= 0x00FFFFFFu;
    if ((u24 & 0x00800000u) != 0u) {
        u24 |= 0xFF000000u;
    }
    int32_t s;
    memcpy(&s, &u24, sizeof(s));
    return s;
}

#endif /* BENDIAN_INTERNAL_H */
/* --- End bendian_internal.h --- */

/* --- Begin bendian.c --- */
/* --- Host Order & Byte Reversal --- */

BENDIAN_API bendian_order_t bendian_native_order(void) {
    const uint16_t probe = 0x0102u;
    uint8_t first = 0;
    memcpy(&first, &probe, 1u);
    return (first == 0x02u) ? BENDIAN_ORDER_LITTLE : BENDIAN_ORDER_BIG;
}

BENDIAN_API uint16_t bendian_reverse_u16(uint16_t x) {
    return (uint16_t)((x >> 8) | (x << 8));
}

BENDIAN_API int16_t bendian_reverse_i16(int16_t x) {
    uint16_t u;
    memcpy(&u, &x, sizeof(u));
    u = bendian_reverse_u16(u);
    int16_t r;
    memcpy(&r, &u, sizeof(r));
    return r;
}

BENDIAN_API uint32_t bendian_reverse_u24(uint32_t x) {
    return ((x & 0x000000FFu) << 16) |
           (x & 0x0000FF00u) |
           ((x & 0x00FF0000u) >> 16);
}

BENDIAN_API uint32_t bendian_reverse_u32(uint32_t x) {
    return ((x & 0x000000FFu) << 24) |
           ((x & 0x0000FF00u) << 8)  |
           ((x & 0x00FF0000u) >> 8)  |
           ((x & 0xFF000000u) >> 24);
}

BENDIAN_API int32_t bendian_reverse_i32(int32_t x) {
    uint32_t u;
    memcpy(&u, &x, sizeof(u));
    u = bendian_reverse_u32(u);
    int32_t r;
    memcpy(&r, &u, sizeof(r));
    return r;
}

BENDIAN_API uint64_t bendian_reverse_u64(uint64_t x) {
    return ((x & 0x00000000000000FFULL) << 56) |
           ((x & 0x000000000000FF00ULL) << 40) |
           ((x & 0x0000000000FF0000ULL) << 24) |
           ((x & 0x00000000FF000000ULL) << 8)  |
           ((x & 0x000000FF00000000ULL) >> 8)  |
           ((x & 0x0000FF0000000000ULL) >> 24) |
           ((x & 0x00FF000000000000ULL) >> 40) |
           ((x & 0xFF00000000000000ULL) >> 56);
}

BENDIAN_API int64_t bendian_reverse_i64(int64_t x) {
    uint64_t u;
    memcpy(&u, &x, sizeof(u));
    u = bendian_reverse_u64(u);
    int64_t r;
    memcpy(&r, &u, sizeof(r));
    return r;
}

/* --- Conditional Native <-> Big/Little Conversions --- */

BENDIAN_API uint16_t bendian_native_to_be_u16(uint16_t x) {
#if defined(BENDIAN_IS_LITTLE)
    return BENDIAN_IS_LITTLE ? bendian_reverse_u16(x) : x;
#else
    return (bendian_native_order() == BENDIAN_ORDER_LITTLE) ? bendian_reverse_u16(x) : x;
#endif
}

BENDIAN_API uint32_t bendian_native_to_be_u32(uint32_t x) {
#if defined(BENDIAN_IS_LITTLE)
    return BENDIAN_IS_LITTLE ? bendian_reverse_u32(x) : x;
#else
    return (bendian_native_order() == BENDIAN_ORDER_LITTLE) ? bendian_reverse_u32(x) : x;
#endif
}

BENDIAN_API uint64_t bendian_native_to_be_u64(uint64_t x) {
#if defined(BENDIAN_IS_LITTLE)
    return BENDIAN_IS_LITTLE ? bendian_reverse_u64(x) : x;
#else
    return (bendian_native_order() == BENDIAN_ORDER_LITTLE) ? bendian_reverse_u64(x) : x;
#endif
}

BENDIAN_API uint16_t bendian_be_to_native_u16(uint16_t x) {
    return bendian_native_to_be_u16(x);
}

BENDIAN_API uint32_t bendian_be_to_native_u32(uint32_t x) {
    return bendian_native_to_be_u32(x);
}

BENDIAN_API uint64_t bendian_be_to_native_u64(uint64_t x) {
    return bendian_native_to_be_u64(x);
}

BENDIAN_API uint16_t bendian_native_to_le_u16(uint16_t x) {
#if defined(BENDIAN_IS_BIG)
    return BENDIAN_IS_BIG ? bendian_reverse_u16(x) : x;
#else
    return (bendian_native_order() == BENDIAN_ORDER_BIG) ? bendian_reverse_u16(x) : x;
#endif
}

BENDIAN_API uint32_t bendian_native_to_le_u32(uint32_t x) {
#if defined(BENDIAN_IS_BIG)
    return BENDIAN_IS_BIG ? bendian_reverse_u32(x) : x;
#else
    return (bendian_native_order() == BENDIAN_ORDER_BIG) ? bendian_reverse_u32(x) : x;
#endif
}

BENDIAN_API uint64_t bendian_native_to_le_u64(uint64_t x) {
#if defined(BENDIAN_IS_BIG)
    return BENDIAN_IS_BIG ? bendian_reverse_u64(x) : x;
#else
    return (bendian_native_order() == BENDIAN_ORDER_BIG) ? bendian_reverse_u64(x) : x;
#endif
}

BENDIAN_API uint16_t bendian_le_to_native_u16(uint16_t x) {
    return bendian_native_to_le_u16(x);
}

BENDIAN_API uint32_t bendian_le_to_native_u32(uint32_t x) {
    return bendian_native_to_le_u32(x);
}

BENDIAN_API uint64_t bendian_le_to_native_u64(uint64_t x) {
    return bendian_native_to_le_u64(x);
}

/* --- Unaligned Big-Endian Load / Store --- */

BENDIAN_API uint16_t bendian_load_be_u16(const void *src) {
    const uint8_t *p = (const uint8_t *)src;
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

BENDIAN_API uint32_t bendian_load_be_u24(const void *src) {
    const uint8_t *p = (const uint8_t *)src;
    return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | (uint32_t)p[2];
}

BENDIAN_API uint32_t bendian_load_be_u32(const void *src) {
    const uint8_t *p = (const uint8_t *)src;
    return ((uint32_t)p[0] << 24) |
           ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  |
           ((uint32_t)p[3]);
}

BENDIAN_API uint64_t bendian_load_be_u64(const void *src) {
    const uint8_t *p = (const uint8_t *)src;
    return ((uint64_t)p[0] << 56) |
           ((uint64_t)p[1] << 48) |
           ((uint64_t)p[2] << 40) |
           ((uint64_t)p[3] << 32) |
           ((uint64_t)p[4] << 24) |
           ((uint64_t)p[5] << 16) |
           ((uint64_t)p[6] << 8)  |
           ((uint64_t)p[7]);
}

BENDIAN_API void bendian_store_be_u16(void *dst, uint16_t v) {
    uint8_t *p = (uint8_t *)dst;
    p[0] = (uint8_t)((v >> 8) & 0xFFu);
    p[1] = (uint8_t)(v & 0xFFu);
}

BENDIAN_API void bendian_store_be_u24(void *dst, uint32_t v) {
    uint8_t *p = (uint8_t *)dst;
    p[0] = (uint8_t)((v >> 16) & 0xFFu);
    p[1] = (uint8_t)((v >> 8)  & 0xFFu);
    p[2] = (uint8_t)(v & 0xFFu);
}

BENDIAN_API void bendian_store_be_u32(void *dst, uint32_t v) {
    uint8_t *p = (uint8_t *)dst;
    p[0] = (uint8_t)((v >> 24) & 0xFFu);
    p[1] = (uint8_t)((v >> 16) & 0xFFu);
    p[2] = (uint8_t)((v >> 8)  & 0xFFu);
    p[3] = (uint8_t)(v & 0xFFu);
}

BENDIAN_API void bendian_store_be_u64(void *dst, uint64_t v) {
    uint8_t *p = (uint8_t *)dst;
    p[0] = (uint8_t)((v >> 56) & 0xFFu);
    p[1] = (uint8_t)((v >> 48) & 0xFFu);
    p[2] = (uint8_t)((v >> 40) & 0xFFu);
    p[3] = (uint8_t)((v >> 32) & 0xFFu);
    p[4] = (uint8_t)((v >> 24) & 0xFFu);
    p[5] = (uint8_t)((v >> 16) & 0xFFu);
    p[6] = (uint8_t)((v >> 8)  & 0xFFu);
    p[7] = (uint8_t)(v & 0xFFu);
}

BENDIAN_API int16_t bendian_load_be_i16(const void *src) {
    uint16_t u = bendian_load_be_u16(src);
    int16_t s;
    memcpy(&s, &u, sizeof(s));
    return s;
}

BENDIAN_API int32_t bendian_load_be_i24(const void *src) {
    return bendian_sign_extend_24(bendian_load_be_u24(src));
}

BENDIAN_API int32_t bendian_load_be_i32(const void *src) {
    uint32_t u = bendian_load_be_u32(src);
    int32_t s;
    memcpy(&s, &u, sizeof(s));
    return s;
}

BENDIAN_API int64_t bendian_load_be_i64(const void *src) {
    uint64_t u = bendian_load_be_u64(src);
    int64_t s;
    memcpy(&s, &u, sizeof(s));
    return s;
}

BENDIAN_API void bendian_store_be_i16(void *dst, int16_t v) {
    uint16_t u;
    memcpy(&u, &v, sizeof(u));
    bendian_store_be_u16(dst, u);
}

BENDIAN_API void bendian_store_be_i24(void *dst, int32_t v) {
    uint32_t u;
    memcpy(&u, &v, sizeof(u));
    bendian_store_be_u24(dst, u);
}

BENDIAN_API void bendian_store_be_i32(void *dst, int32_t v) {
    uint32_t u;
    memcpy(&u, &v, sizeof(u));
    bendian_store_be_u32(dst, u);
}

BENDIAN_API void bendian_store_be_i64(void *dst, int64_t v) {
    uint64_t u;
    memcpy(&u, &v, sizeof(u));
    bendian_store_be_u64(dst, u);
}

/* --- Unaligned Little-Endian Load / Store --- */

BENDIAN_API uint16_t bendian_load_le_u16(const void *src) {
    const uint8_t *p = (const uint8_t *)src;
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

BENDIAN_API uint32_t bendian_load_le_u24(const void *src) {
    const uint8_t *p = (const uint8_t *)src;
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
}

BENDIAN_API uint32_t bendian_load_le_u32(const void *src) {
    const uint8_t *p = (const uint8_t *)src;
    return ((uint32_t)p[0])       |
           ((uint32_t)p[1] << 8)  |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

BENDIAN_API uint64_t bendian_load_le_u64(const void *src) {
    const uint8_t *p = (const uint8_t *)src;
    return ((uint64_t)p[0])       |
           ((uint64_t)p[1] << 8)  |
           ((uint64_t)p[2] << 16) |
           ((uint64_t)p[3] << 24) |
           ((uint64_t)p[4] << 32) |
           ((uint64_t)p[5] << 40) |
           ((uint64_t)p[6] << 48) |
           ((uint64_t)p[7] << 56);
}

BENDIAN_API void bendian_store_le_u16(void *dst, uint16_t v) {
    uint8_t *p = (uint8_t *)dst;
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

BENDIAN_API void bendian_store_le_u24(void *dst, uint32_t v) {
    uint8_t *p = (uint8_t *)dst;
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8)  & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
}

BENDIAN_API void bendian_store_le_u32(void *dst, uint32_t v) {
    uint8_t *p = (uint8_t *)dst;
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8)  & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

BENDIAN_API void bendian_store_le_u64(void *dst, uint64_t v) {
    uint8_t *p = (uint8_t *)dst;
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8)  & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
    p[4] = (uint8_t)((v >> 32) & 0xFFu);
    p[5] = (uint8_t)((v >> 40) & 0xFFu);
    p[6] = (uint8_t)((v >> 48) & 0xFFu);
    p[7] = (uint8_t)((v >> 56) & 0xFFu);
}

BENDIAN_API int16_t bendian_load_le_i16(const void *src) {
    uint16_t u = bendian_load_le_u16(src);
    int16_t s;
    memcpy(&s, &u, sizeof(s));
    return s;
}

BENDIAN_API int32_t bendian_load_le_i24(const void *src) {
    return bendian_sign_extend_24(bendian_load_le_u24(src));
}

BENDIAN_API int32_t bendian_load_le_i32(const void *src) {
    uint32_t u = bendian_load_le_u32(src);
    int32_t s;
    memcpy(&s, &u, sizeof(s));
    return s;
}

BENDIAN_API int64_t bendian_load_le_i64(const void *src) {
    uint64_t u = bendian_load_le_u64(src);
    int64_t s;
    memcpy(&s, &u, sizeof(s));
    return s;
}

BENDIAN_API void bendian_store_le_i16(void *dst, int16_t v) {
    uint16_t u;
    memcpy(&u, &v, sizeof(u));
    bendian_store_le_u16(dst, u);
}

BENDIAN_API void bendian_store_le_i24(void *dst, int32_t v) {
    uint32_t u;
    memcpy(&u, &v, sizeof(u));
    bendian_store_le_u24(dst, u);
}

BENDIAN_API void bendian_store_le_i32(void *dst, int32_t v) {
    uint32_t u;
    memcpy(&u, &v, sizeof(u));
    bendian_store_le_u32(dst, u);
}

BENDIAN_API void bendian_store_le_i64(void *dst, int64_t v) {
    uint64_t u;
    memcpy(&u, &v, sizeof(u));
    bendian_store_le_u64(dst, u);
}

/* --- Unaligned IEEE-754 Float / Double Big & Little-Endian Load / Store --- */

BENDIAN_API float bendian_load_be_f32(const void *src) {
    uint32_t bits = bendian_load_be_u32(src);
    float f;
    memcpy(&f, &bits, sizeof(f));
    return f;
}

BENDIAN_API double bendian_load_be_f64(const void *src) {
    uint64_t bits = bendian_load_be_u64(src);
    double d;
    memcpy(&d, &bits, sizeof(d));
    return d;
}

BENDIAN_API void bendian_store_be_f32(void *dst, float v) {
    uint32_t bits;
    memcpy(&bits, &v, sizeof(bits));
    bendian_store_be_u32(dst, bits);
}

BENDIAN_API void bendian_store_be_f64(void *dst, double v) {
    uint64_t bits;
    memcpy(&bits, &v, sizeof(bits));
    bendian_store_be_u64(dst, bits);
}

BENDIAN_API float bendian_load_le_f32(const void *src) {
    uint32_t bits = bendian_load_le_u32(src);
    float f;
    memcpy(&f, &bits, sizeof(f));
    return f;
}

BENDIAN_API double bendian_load_le_f64(const void *src) {
    uint64_t bits = bendian_load_le_u64(src);
    double d;
    memcpy(&d, &bits, sizeof(d));
    return d;
}

BENDIAN_API void bendian_store_le_f32(void *dst, float v) {
    uint32_t bits;
    memcpy(&bits, &v, sizeof(bits));
    bendian_store_le_u32(dst, bits);
}

BENDIAN_API void bendian_store_le_f64(void *dst, double v) {
    uint64_t bits;
    memcpy(&bits, &v, sizeof(bits));
    bendian_store_le_u64(dst, bits);
}
/* --- End bendian.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BENDIAN_IMPLEMENTATION_INCLUDED */
#endif /* BENDIAN_IMPLEMENTATION */
