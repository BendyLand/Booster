/*
 * bintr_internal.h - Internal definitions for pure C11 Boost.Intrusive port
 */

#ifndef BINTR_INTERNAL_H_INCLUDED
#define BINTR_INTERNAL_H_INCLUDED

#include "bintr.h"
#include <string.h>

#ifndef BINTR_INTERNAL
#  if defined(BINTR_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BINTR_INTERNAL static __attribute__((unused))
#    else
#      define BINTR_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BINTR_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BINTR_INTERNAL
#  endif
#endif

#define BINTR_RB_RED   0u
#define BINTR_RB_BLACK 1u

#endif /* BINTR_INTERNAL_H_INCLUDED */
