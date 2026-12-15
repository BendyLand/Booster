/*
 * bsort_internal.h - Internal helpers, strict-aliasing swaps, and IEEE-754 bijection
 */

#ifndef BSORT_INTERNAL_H_INCLUDED
#define BSORT_INTERNAL_H_INCLUDED

#ifndef _XOPEN_SOURCE
#  define _XOPEN_SOURCE 700
#endif

#include "bsort.h"
#include <limits.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#if defined(__unix__) || defined(__APPLE__)
#  include <unistd.h>
#endif

#ifndef BSORT_INTERNAL
#  if defined(BSORT_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BSORT_INTERNAL static __attribute__((unused))
#    else
#      define BSORT_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BSORT_INTERNAL extern __attribute__((visibility("hidden")))
#  else
#    define BSORT_INTERNAL extern
#  endif
#endif

#define BSORT_PRIV_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)
#define BSORT_PRIV_SWAP_CHUNK    64u

static inline bsort_alloc_t *bsort_priv_resolve_alloc(bsort_alloc_t *alloc) {
    return alloc ? alloc : bsort_default_alloc();
}

static inline bool bsort_priv_mul_overflow(size_t a, size_t b, size_t *out) {
    if (a != 0u && b > SIZE_MAX / a) {
        return true;
    }
    *out = a * b;
    return false;
}

static inline void *bsort_priv_alloc(bsort_alloc_t *alloc, size_t bytes) {
    size_t req = (bytes == 0u) ? 1u : bytes;
    return alloc->alloc_fn(req, BSORT_PRIV_DEFAULT_ALIGN, alloc->ctx);
}

static inline void bsort_priv_free(bsort_alloc_t *alloc, void *ptr, size_t bytes) {
    size_t req;
    if (!ptr) {
        return;
    }
    req = (bytes == 0u) ? 1u : bytes;
    alloc->free_fn(ptr, req, BSORT_PRIV_DEFAULT_ALIGN, alloc->ctx);
}

/* -------------------------------------------------------------------------
 * Zero-Heap Strict-Aliasing-Safe Byte Swap & Reverse Helpers
 * ------------------------------------------------------------------------- */
static inline void bsort_priv_swap_bytes(
    uint8_t *pa,
    uint8_t *pb,
    size_t   elem_size)
{
    uint8_t tmp[BSORT_PRIV_SWAP_CHUNK];
    size_t  rem;
    if (pa == pb) {
        return;
    }
    if (elem_size == 4u) {
        uint32_t va;
        uint32_t vb;
        memcpy(&va, pa, 4u);
        memcpy(&vb, pb, 4u);
        memcpy(pa, &vb, 4u);
        memcpy(pb, &va, 4u);
        return;
    }
    if (elem_size == 8u) {
        uint64_t va;
        uint64_t vb;
        memcpy(&va, pa, 8u);
        memcpy(&vb, pb, 8u);
        memcpy(pa, &vb, 8u);
        memcpy(pb, &va, 8u);
        return;
    }
    if (elem_size <= BSORT_PRIV_SWAP_CHUNK) {
        memcpy(tmp, pa, elem_size);
        memcpy(pa, pb, elem_size);
        memcpy(pb, tmp, elem_size);
        return;
    }
    rem = elem_size;
    while (rem > 0u) {
        size_t chunk = (rem > BSORT_PRIV_SWAP_CHUNK) ? BSORT_PRIV_SWAP_CHUNK : rem;
        memcpy(tmp, pa, chunk);
        memcpy(pa, pb, chunk);
        memcpy(pb, tmp, chunk);
        pa  += chunk;
        pb  += chunk;
        rem -= chunk;
    }
}

static inline void bsort_priv_reverse_range(
    uint8_t *base,
    size_t   lo,
    size_t   hi,
    size_t   elem_size)
{
    if (hi <= lo + 1u) {
        return;
    }
    hi--;
    while (lo < hi) {
        bsort_priv_swap_bytes(
            base + lo * elem_size,
            base + hi * elem_size,
            elem_size);
        lo++;
        hi--;
    }
}

static inline void bsort_priv_rotate_range(
    uint8_t *base,
    size_t   lo,
    size_t   mid,
    size_t   hi,
    size_t   elem_size)
{
    if (lo >= mid || mid >= hi) {
        return;
    }
    bsort_priv_reverse_range(base, lo, mid, elem_size);
    bsort_priv_reverse_range(base, mid, hi, elem_size);
    bsort_priv_reverse_range(base, lo, hi, elem_size);
}

/* -------------------------------------------------------------------------
 * Integer Floor-Log2 Helpers
 * ------------------------------------------------------------------------- */
static inline unsigned int bsort_priv_ilog2_u64(uint64_t val) {
    unsigned int bits = 0u;
    if (val == 0u) {
        return 0u;
    }
#if defined(__GNUC__) || defined(__clang__)
    bits = (unsigned int)(63 - __builtin_clzll((unsigned long long)val));
#else
    while (val > 1u) {
        val >>= 1u;
        bits++;
    }
#endif
    return bits;
}

static inline unsigned int bsort_priv_ilog2_size(size_t val) {
    return bsort_priv_ilog2_u64((uint64_t)val);
}

/* -------------------------------------------------------------------------
 * IEEE-754 Order-Preserving Sign-Magnitude Bijection (`memcpy`-safe)
 *
 * Maps every `float` / `double` to an unsigned key such that:
 *   `-inf < -1.0 < -subnormal < -0.0 < +0.0 < +subnormal < +1.0 < +inf < NaN`
 * All NaNs (positive/negative, quiet/signaling) map to `UINT32_MAX` /
 * `UINT64_MAX`, so NaNs compare equivalent and strictly greater than `+inf`.
 * ------------------------------------------------------------------------- */
static inline bool bsort_priv_f32_bits_is_nan(uint32_t bits) {
    return (bits & 0x7FFFFFFFu) > 0x7F800000u;
}

static inline bool bsort_priv_f64_bits_is_nan(uint64_t bits) {
    return (bits & 0x7FFFFFFFFFFFFFFFull) > 0x7FF0000000000000ull;
}

static inline bool bsort_priv_f32_is_nan(float val) {
    uint32_t bits;
    memcpy(&bits, &val, sizeof(bits));
    return bsort_priv_f32_bits_is_nan(bits);
}

static inline bool bsort_priv_f64_is_nan(double val) {
    uint64_t bits;
    memcpy(&bits, &val, sizeof(bits));
    return bsort_priv_f64_bits_is_nan(bits);
}

static inline uint32_t bsort_priv_f32_non_nan_key(float val) {
    uint32_t bits;
    memcpy(&bits, &val, sizeof(bits));
    return ((bits >> 31u) != 0u) ? (~bits) : (bits ^ 0x80000000u);
}

static inline uint64_t bsort_priv_f64_non_nan_key(double val) {
    uint64_t bits;
    memcpy(&bits, &val, sizeof(bits));
    return ((bits >> 63u) != 0u) ? (~bits) : (bits ^ 0x8000000000000000ull);
}

static inline uint32_t bsort_priv_f32_total_key(float val) {
    uint32_t bits;
    memcpy(&bits, &val, sizeof(bits));
    if (bsort_priv_f32_bits_is_nan(bits)) {
        return 0xFFFFFFFFu;
    }
    return ((bits >> 31u) != 0u) ? (~bits) : (bits ^ 0x80000000u);
}

static inline uint64_t bsort_priv_f64_total_key(double val) {
    uint64_t bits;
    memcpy(&bits, &val, sizeof(bits));
    if (bsort_priv_f64_bits_is_nan(bits)) {
        return 0xFFFFFFFFFFFFFFFFull;
    }
    return ((bits >> 63u) != 0u) ? (~bits) : (bits ^ 0x8000000000000000ull);
}

#endif /* BSORT_INTERNAL_H_INCLUDED */
