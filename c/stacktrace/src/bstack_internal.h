/*
 * bstack_internal.h - Internal unwind, dladdr, and safe-dump definitions
 */

#ifndef BSTACK_INTERNAL_H_INCLUDED
#define BSTACK_INTERNAL_H_INCLUDED

#ifndef _GNU_SOURCE
#  define _GNU_SOURCE 1
#endif

#include "bstack.h"

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <unwind.h>

#ifndef BSTACK_INTERNAL
#  if defined(BSTACK_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BSTACK_INTERNAL static __attribute__((unused))
#    else
#      define BSTACK_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BSTACK_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BSTACK_INTERNAL
#  endif
#endif

typedef struct bstack_dump_hdr {
    uint64_t magic;
    uint64_t ptr_size;
    uint64_t count;
} bstack_dump_hdr_t;

BSTACK_INTERNAL BSTACK_NOINLINE void bstack_capture_raw(bstack_trace_t *out,
                                                        size_t          internal_skip,
                                                        size_t          max_depth);

#endif /* BSTACK_INTERNAL_H_INCLUDED */
