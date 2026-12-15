/*
 * bhash2_internal.h - Unaligned endian-safe load/store & bit-rotation helpers
 */

#ifndef BHASH2_INTERNAL_H_INCLUDED
#define BHASH2_INTERNAL_H_INCLUDED

#include "bhash2.h"
#include <string.h>

#ifndef BHASH2_INTERNAL
#  if defined(BHASH2_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BHASH2_INTERNAL static __attribute__((unused))
#    else
#      define BHASH2_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BHASH2_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BHASH2_INTERNAL
#  endif
#endif

static inline uint32_t bhash2_rotl32(uint32_t x, unsigned int r) {
    return (x << (r & 31u)) | (x >> ((32u - r) & 31u));
}

static inline uint32_t bhash2_rotr32(uint32_t x, unsigned int r) {
    return (x >> (r & 31u)) | (x << ((32u - r) & 31u));
}

static inline uint64_t bhash2_rotl64(uint64_t x, unsigned int r) {
    return (x << (r & 63u)) | (x >> ((64u - r) & 63u));
}

static inline uint64_t bhash2_rotr64(uint64_t x, unsigned int r) {
    return (x >> (r & 63u)) | (x << ((64u - r) & 63u));
}

static inline uint32_t bhash2_load_le32(const uint8_t *p) {
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static inline uint64_t bhash2_load_le64(const uint8_t *p) {
    return ((uint64_t)p[0]) |
           ((uint64_t)p[1] << 8) |
           ((uint64_t)p[2] << 16) |
           ((uint64_t)p[3] << 24) |
           ((uint64_t)p[4] << 32) |
           ((uint64_t)p[5] << 40) |
           ((uint64_t)p[6] << 48) |
           ((uint64_t)p[7] << 56);
}

static inline void bhash2_store_le16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
}

static inline void bhash2_store_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static inline void bhash2_store_le64(uint8_t *p, uint64_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
    p[4] = (uint8_t)((v >> 32) & 0xffu);
    p[5] = (uint8_t)((v >> 40) & 0xffu);
    p[6] = (uint8_t)((v >> 48) & 0xffu);
    p[7] = (uint8_t)((v >> 56) & 0xffu);
}

static inline uint32_t bhash2_load_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) |
           ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) |
           ((uint32_t)p[3]);
}

static inline uint64_t bhash2_load_be64(const uint8_t *p) {
    return ((uint64_t)p[0] << 56) |
           ((uint64_t)p[1] << 48) |
           ((uint64_t)p[2] << 40) |
           ((uint64_t)p[3] << 32) |
           ((uint64_t)p[4] << 24) |
           ((uint64_t)p[5] << 16) |
           ((uint64_t)p[6] << 8) |
           ((uint64_t)p[7]);
}

static inline void bhash2_store_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xffu);
    p[1] = (uint8_t)((v >> 16) & 0xffu);
    p[2] = (uint8_t)((v >> 8) & 0xffu);
    p[3] = (uint8_t)(v & 0xffu);
}

static inline void bhash2_store_be64(uint8_t *p, uint64_t v) {
    p[0] = (uint8_t)((v >> 56) & 0xffu);
    p[1] = (uint8_t)((v >> 48) & 0xffu);
    p[2] = (uint8_t)((v >> 40) & 0xffu);
    p[3] = (uint8_t)((v >> 32) & 0xffu);
    p[4] = (uint8_t)((v >> 24) & 0xffu);
    p[5] = (uint8_t)((v >> 16) & 0xffu);
    p[6] = (uint8_t)((v >> 8) & 0xffu);
    p[7] = (uint8_t)(v & 0xffu);
}

#endif /* BHASH2_INTERNAL_H_INCLUDED */
