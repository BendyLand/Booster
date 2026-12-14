#ifndef BENDIAN_INTERNAL_H
#define BENDIAN_INTERNAL_H

#include "bendian.h"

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
