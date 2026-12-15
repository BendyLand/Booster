/*
 * bi128_internal.h - Internal portable 64-bit bit-scan & parsing helpers for Boost.Int128 C port
 */

#ifndef BI128_INTERNAL_H_INCLUDED
#define BI128_INTERNAL_H_INCLUDED

#include "bi128.h"
#include <math.h>
#include <string.h>

#ifndef BI128_INTERNAL
#  if defined(BI128_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BI128_INTERNAL static __attribute__((unused))
#    else
#      define BI128_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BI128_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BI128_INTERNAL
#  endif
#endif

#define BI128_SIGN_BIT_U64 0x8000000000000000ULL

/* Precondition: x != 0 */
static inline int bi128_internal_clz64_nonzero(uint64_t x) {
    int n = 0;
    if ((x >> 32) == 0ULL) { n += 32; x <<= 32; }
    if ((x >> 48) == 0ULL) { n += 16; x <<= 16; }
    if ((x >> 56) == 0ULL) { n += 8;  x <<= 8;  }
    if ((x >> 60) == 0ULL) { n += 4;  x <<= 4;  }
    if ((x >> 62) == 0ULL) { n += 2;  x <<= 2;  }
    if ((x >> 63) == 0ULL) { n += 1; }
    return n;
}

/* Precondition: x != 0 */
static inline int bi128_internal_ctz64_nonzero(uint64_t x) {
    int n = 0;
    if ((x & 0xFFFFFFFFULL) == 0ULL) { n += 32; x >>= 32; }
    if ((x & 0xFFFFULL) == 0ULL)     { n += 16; x >>= 16; }
    if ((x & 0xFFULL) == 0ULL)       { n += 8;  x >>= 8;  }
    if ((x & 0xFULL) == 0ULL)        { n += 4;  x >>= 4;  }
    if ((x & 0x3ULL) == 0ULL)        { n += 2;  x >>= 2;  }
    if ((x & 0x1ULL) == 0ULL)        { n += 1; }
    return n;
}

static inline int bi128_internal_popcount64(uint64_t x) {
    x = x - ((x >> 1) & 0x5555555555555555ULL);
    x = (x & 0x3333333333333333ULL) + ((x >> 2) & 0x3333333333333333ULL);
    x = (x + (x >> 4)) & 0x0F0F0F0F0F0F0F0FULL;
    return (int)((x * 0x0101010101010101ULL) >> 56);
}

static inline bool bi128_internal_is_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

static inline int bi128_internal_char_to_digit(unsigned char c) {
    if (c >= '0' && c <= '9') {
        return (int)(c - '0');
    }
    if (c >= 'a' && c <= 'z') {
        return 10 + (int)(c - 'a');
    }
    if (c >= 'A' && c <= 'Z') {
        return 10 + (int)(c - 'A');
    }
    return -1;
}

#endif /* BI128_INTERNAL_H_INCLUDED */
