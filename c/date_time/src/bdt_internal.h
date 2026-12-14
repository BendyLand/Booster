#ifndef BDT_INTERNAL_H
#define BDT_INTERNAL_H

#include "bdt.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define BDT_NS_PER_SEC  1000000000LL
#define BDT_NS_PER_MS   1000000LL
#define BDT_NS_PER_US   1000LL
#define BDT_SEC_PER_MIN 60LL
#define BDT_SEC_PER_HR  3600LL
#define BDT_SEC_PER_DAY 86400LL

static inline bool bdt_is_digit(char c) {
    return c >= '0' && c <= '9';
}

/* Floor division of signed integer `a` by positive divisor `b` (b > 0) */
static inline int64_t bdt_floor_div(int64_t a, int64_t b, int64_t *out_rem) {
    int64_t q = a / b;
    int64_t r = a % b;
    if (r < 0) {
        q -= 1;
        r += b;
    }
    if (out_rem) {
        *out_rem = r;
    }
    return q;
}

#endif /* BDT_INTERNAL_H */
