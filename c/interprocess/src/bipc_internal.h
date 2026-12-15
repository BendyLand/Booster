/*
 * bipc_internal.h - Internal POSIX & atomic helpers for pure C Boost.Interprocess port
 */

#ifndef BIPC_INTERNAL_H_INCLUDED
#define BIPC_INTERNAL_H_INCLUDED

#ifndef _XOPEN_SOURCE
#  define _XOPEN_SOURCE 700
#endif
#ifndef _DEFAULT_SOURCE
#  define _DEFAULT_SOURCE 1
#endif

#include "bipc.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#ifndef BIPC_INTERNAL
#  if defined(BIPC_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BIPC_INTERNAL static __attribute__((unused))
#    else
#      define BIPC_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BIPC_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BIPC_INTERNAL
#  endif
#endif

/* 3-state initialization marker for race-free OPEN_OR_CREATE across processes */
#define BIPC_PRIV_INIT_UNINITIALIZED 0u
#define BIPC_PRIV_INIT_DONE          2u
#define BIPC_PRIV_INIT_FAILED        3u

static inline void bi_set_err(int *out_err, int code) {
    if (out_err) *out_err = code;
}

static inline void bi_sleep_us(long us) {
    struct timespec req;
    req.tv_sec  = us / 1000000L;
    req.tv_nsec = (us % 1000000L) * 1000L;
    while (nanosleep(&req, &req) != 0 && errno == EINTR) {}
}

static inline void bi_realtime_deadline(uint64_t timeout_ms, struct timespec *out_ts) {
    clock_gettime(CLOCK_REALTIME, out_ts);
    uint64_t add_sec  = timeout_ms / 1000ULL;
    uint64_t add_nsec = (timeout_ms % 1000ULL) * 1000000ULL;
    out_ts->tv_sec += (time_t)add_sec;
    out_ts->tv_nsec += (long)add_nsec;
    if (out_ts->tv_nsec >= 1000000000L) {
        out_ts->tv_sec += 1;
        out_ts->tv_nsec -= 1000000000L;
    }
}

static inline uint32_t bi_atomic_load_u32(const uint32_t *ptr) {
#if defined(__GNUC__) || defined(__clang__)
    return __atomic_load_n(ptr, __ATOMIC_ACQUIRE);
#else
    return *(const volatile uint32_t *)ptr;
#endif
}

static inline void bi_atomic_store_u32(uint32_t *ptr, uint32_t val) {
#if defined(__GNUC__) || defined(__clang__)
    __atomic_store_n(ptr, val, __ATOMIC_RELEASE);
#else
    *(volatile uint32_t *)ptr = val;
#endif
}

/* Normalizes a Boost IPC name (e.g. "my_seg" or "/my_seg") with an optional prefix
 * (e.g. "/bipc_nmtx_") into a single-leading-slash POSIX shm/sem name. */
BIPC_INTERNAL char *bipc_priv_make_posix_ipc_name(const char *prefix, const char *name);

/* Race-free helper to create or open + size + map a shared-memory control block.
 * Sets *out_created = true for the single creator responsible for initializing contents. */
BIPC_INTERNAL bool bipc_priv_open_or_create_shm_block(
    bipc_shm_t           *shm,
    bipc_mapped_region_t *reg,
    bipc_open_mode_t      mode,
    const char           *prefix,
    const char           *name,
    size_t                create_size,
    bool                 *out_created,
    int                  *out_err);

/* Waits until *init_state == BIPC_PRIV_INIT_DONE (or fails on BIPC_PRIV_INIT_FAILED / timeout) */
BIPC_INTERNAL bool bipc_priv_wait_for_init(const uint32_t *init_state, int *out_err);

#endif /* BIPC_INTERNAL_H_INCLUDED */
