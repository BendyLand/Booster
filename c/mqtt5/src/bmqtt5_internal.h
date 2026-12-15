/*
 * bmqtt5_internal.h - Internal helpers for pure C11 Boost.MQTT5 port
 */

#ifndef BMQTT5_INTERNAL_H_INCLUDED
#define BMQTT5_INTERNAL_H_INCLUDED

#include "bmqtt5.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef BMQTT5_INTERNAL
#  if defined(BMQTT5_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BMQTT5_INTERNAL static __attribute__((unused))
#    else
#      define BMQTT5_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BMQTT5_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BMQTT5_INTERNAL
#  endif
#endif

#define BMQTT5_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

static inline bmqtt5_alloc_t *bmqtt5_resolve_alloc(bmqtt5_alloc_t *a) {
    return a ? a : bmqtt5_default_alloc();
}

static inline void *bmqtt5_mem_alloc(bmqtt5_alloc_t *a, size_t bytes) {
    if (bytes == 0u) bytes = 1u;
    return a->alloc_fn(bytes, BMQTT5_DEFAULT_ALIGN, a->ctx);
}

static inline void bmqtt5_mem_free(bmqtt5_alloc_t *a, void *ptr, size_t bytes) {
    if (!ptr) return;
    if (bytes == 0u) bytes = 1u;
    a->free_fn(ptr, bytes, BMQTT5_DEFAULT_ALIGN, a->ctx);
}

static inline void bmqtt5_put_u16_be(uint8_t *dst, uint16_t v) {
    dst[0] = (uint8_t)((v >> 8) & 0xFFu);
    dst[1] = (uint8_t)(v & 0xFFu);
}

static inline uint16_t bmqtt5_get_u16_be(const uint8_t *src) {
    return (uint16_t)(((uint16_t)src[0] << 8) | (uint16_t)src[1]);
}

static inline void bmqtt5_put_u32_be(uint8_t *dst, uint32_t v) {
    dst[0] = (uint8_t)((v >> 24) & 0xFFu);
    dst[1] = (uint8_t)((v >> 16) & 0xFFu);
    dst[2] = (uint8_t)((v >> 8) & 0xFFu);
    dst[3] = (uint8_t)(v & 0xFFu);
}

static inline uint32_t bmqtt5_get_u32_be(const uint8_t *src) {
    return ((uint32_t)src[0] << 24) |
           ((uint32_t)src[1] << 16) |
           ((uint32_t)src[2] << 8)  |
           (uint32_t)src[3];
}

static inline bool bmqtt5_dup_str(
    bmqtt5_alloc_t *a,
    const char     *src,
    size_t          len,
    char          **out_ptr,
    size_t         *out_len) {
    char *p = (char *)bmqtt5_mem_alloc(a, len + 1u);
    if (!p) return false;
    if (len > 0u && src) {
        memcpy(p, src, len);
    }
    p[len]   = '\0';
    *out_ptr = p;
    *out_len = len;
    return true;
}

static inline bool bmqtt5_dup_bin(
    bmqtt5_alloc_t *a,
    const void     *src,
    size_t          len,
    uint8_t       **out_ptr,
    size_t         *out_len) {
    uint8_t *p = (uint8_t *)bmqtt5_mem_alloc(a, len == 0u ? 1u : len);
    if (!p) return false;
    if (len > 0u && src) {
        memcpy(p, src, len);
    }
    *out_ptr = p;
    *out_len = len;
    return true;
}

BMQTT5_INTERNAL bmqtt5_err_t bmqtt5_check_fixed_flags(bmqtt5_packet_type_t type, uint8_t flags);

#endif /* BMQTT5_INTERNAL_H_INCLUDED */
