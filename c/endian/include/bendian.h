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
