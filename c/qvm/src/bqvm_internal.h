/*
 * bqvm_internal.h - Internal scalar utilities for Boost.QVM C11 port
 */

#ifndef BQVM_INTERNAL_H_INCLUDED
#define BQVM_INTERNAL_H_INCLUDED

#include "bqvm.h"
#include <float.h>
#include <math.h>
#include <string.h>

#ifndef BQVM_INTERNAL
#  if defined(BQVM_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BQVM_INTERNAL static __attribute__((unused))
#    else
#      define BQVM_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BQVM_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BQVM_INTERNAL
#  endif
#endif

static inline double bqvm_clamp_double(double x, double lo, double hi) {
    if (x < lo) return lo;
    if (x > hi) return hi;
    return x;
}

static inline double bqvm_lerp_double(double a, double b, double t) {
    return (1.0 - t) * a + t * b;
}

#endif /* BQVM_INTERNAL_H_INCLUDED */
