/*
 * bdbitset_internal.h - Internal block helpers, sanitizer, popcount & ctz64
 */

#ifndef BDBITSET_INTERNAL_H_INCLUDED
#define BDBITSET_INTERNAL_H_INCLUDED

#include "bdbitset.h"
#include <stdlib.h>
#include <string.h>

#ifndef BDBITSET_INTERNAL
#  if defined(BDBITSET_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BDBITSET_INTERNAL static __attribute__((unused))
#    else
#      define BDBITSET_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BDBITSET_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BDBITSET_INTERNAL
#  endif
#endif

#define BDBITSET_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

static inline bdbitset_alloc_t *bdbitset_resolve_alloc(bdbitset_alloc_t *a) {
    return a ? a : bdbitset_default_alloc();
}

static inline void *bdbitset_mem_alloc(bdbitset_alloc_t *a, size_t bytes) {
    if (bytes == 0u) bytes = 1u;
    return a->alloc_fn(bytes, BDBITSET_DEFAULT_ALIGN, a->ctx);
}

static inline void bdbitset_mem_free(bdbitset_alloc_t *a, void *ptr, size_t bytes) {
    if (!ptr) return;
    if (bytes == 0u) bytes = 1u;
    a->free_fn(ptr, bytes, BDBITSET_DEFAULT_ALIGN, a->ctx);
}

static inline size_t bdbitset_calc_blocks(size_t num_bits) {
    return (num_bits == 0u) ? 0u : ((num_bits - 1u) / 64u + 1u);
}

static inline uint64_t bdbitset_high_mask(size_t extra_bits) {
    /* `extra_bits` in 1..63 */
    return (UINT64_C(1) << (uint32_t)extra_bits) - UINT64_C(1);
}

/* Masks unused high bits of the final word to 0 on every mutating operation */
static inline void bdbitset_sanitize(bdbitset_t *bs) {
    if (!bs || bs->num_bits == 0u || bs->num_blocks == 0u) {
        return;
    }
    size_t extra = bs->num_bits & 63u;
    if (extra != 0u) {
        bs->blocks[bs->num_blocks - 1u] &= bdbitset_high_mask(extra);
    }
}

static inline uint32_t bdbitset_popcount64(uint64_t x) {
#if defined(__GNUC__) || defined(__clang__)
    return (uint32_t)__builtin_popcountll(x);
#else
    x = x - ((x >> 1u) & UINT64_C(0x5555555555555555));
    x = (x & UINT64_C(0x3333333333333333)) + ((x >> 2u) & UINT64_C(0x3333333333333333));
    x = (x + (x >> 4u)) & UINT64_C(0x0f0f0f0f0f0f0f0f);
    return (uint32_t)((x * UINT64_C(0x0101010101010101)) >> 56u);
#endif
}

static inline uint32_t bdbitset_ctz64(uint64_t x) {
    /* Caller guarantees x != 0 */
#if defined(__GNUC__) || defined(__clang__)
    return (uint32_t)__builtin_ctzll(x);
#else
    uint32_t n = 0u;
    if ((x & UINT64_C(0xffffffff)) == 0u) { n += 32u; x >>= 32u; }
    if ((x & UINT64_C(0xffff)) == 0u)     { n += 16u; x >>= 16u; }
    if ((x & UINT64_C(0xff)) == 0u)       { n += 8u;  x >>= 8u;  }
    if ((x & UINT64_C(0xf)) == 0u)        { n += 4u;  x >>= 4u;  }
    if ((x & UINT64_C(0x3)) == 0u)        { n += 2u;  x >>= 2u;  }
    if ((x & UINT64_C(0x1)) == 0u)        { n += 1u; }
    return n;
#endif
}

BDBITSET_INTERNAL bdbitset_err_t bdbitset_ensure_block_cap(bdbitset_t *bs, size_t min_blocks);

#endif /* BDBITSET_INTERNAL_H_INCLUDED */
