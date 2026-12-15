/*
 * bunord_internal.h - 16-way Swiss/FOA control-byte group probing (SSE2 + SWAR)
 *
 * Mirrors Boost.Unordered's open-addressing FOA group metadata design:
 *   - 16 control bytes per group, 16-byte aligned.
 *   - Occupied slots store 7-bit h2 tag (0x00..0x7F, high bit 0).
 *   - Empty slots store 0x80 (10000000).
 *   - Deleted tombstones store 0xFE (11111110).
 *   - Max load factor: 7/8 (14 elements per 16-slot group = 87.5%).
 */

#ifndef BUNORD_INTERNAL_H_INCLUDED
#define BUNORD_INTERNAL_H_INCLUDED

#ifndef _XOPEN_SOURCE
#  define _XOPEN_SOURCE 700
#endif

#include "bunord.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#if defined(__SSE2__) && !defined(BUNORD_FORCE_SWAR)
#  include <emmintrin.h>
#  define BUNORD_PRIV_USE_SSE2 1
#endif

#ifndef BUNORD_INTERNAL
#  if defined(BUNORD_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BUNORD_INTERNAL static __attribute__((unused))
#    else
#      define BUNORD_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BUNORD_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BUNORD_INTERNAL
#  endif
#endif

#define BUNORD_PRIV_GROUP_WIDTH   16u
#define BUNORD_PRIV_CTRL_EMPTY    ((uint8_t)0x80u)
#define BUNORD_PRIV_CTRL_DELETED  ((uint8_t)0xFEu)
#define BUNORD_PRIV_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

static inline bool bu_ctrl_is_occupied(uint8_t c) {
    return (c & 0x80u) == 0;
}

static inline bool bu_ctrl_is_empty_or_deleted(uint8_t c) {
    return (c & 0x80u) != 0;
}

static inline uint8_t bu_h2_tag(uint64_t hash) {
    return (uint8_t)(hash >> 57u); /* Top 7 bits in 0x00..0x7F */
}

static inline size_t bu_align_up(size_t n, size_t align) {
    if (align < BUNORD_PRIV_DEFAULT_ALIGN) align = BUNORD_PRIV_DEFAULT_ALIGN;
    return (n + (align - 1u)) & ~(align - 1u);
}

static inline bunord_alloc_t *bu_resolve_alloc(bunord_alloc_t *a) {
    return a ? a : bunord_default_alloc();
}

static inline void *bu_alloc(bunord_alloc_t *a, size_t bytes, size_t align) {
    if (bytes == 0) bytes = 1u;
    if (align == 0) align = BUNORD_PRIV_DEFAULT_ALIGN;
    return a->alloc_fn(bytes, align, a->ctx);
}

static inline void bu_free(bunord_alloc_t *a, void *ptr, size_t bytes, size_t align) {
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    if (align == 0) align = BUNORD_PRIV_DEFAULT_ALIGN;
    a->free_fn(ptr, bytes, align, a->ctx);
}

static inline uint64_t bu_eval_hash(
    const void    *key,
    size_t         key_size,
    bunord_hash_fn hash_fn,
    void          *ctx)
{
    uint64_t h = hash_fn ? hash_fn(key, ctx) : bunord_hash_bytes(key, key_size, 0);
    /* Final SplitMix64 mix ensures top 7 bits (h2) and low bits (h1) are decorrelated
     * even if caller provides an identity integer hash! */
    h ^= h >> 30u;
    h *= 0xbf58476d1ce4e5b9ULL;
    h ^= h >> 27u;
    h *= 0x94d049bb133111ebULL;
    h ^= h >> 31u;
    return h;
}

static inline bool bu_eval_eq(
    const void  *a,
    const void  *b,
    size_t       key_size,
    bunord_eq_fn eq_fn,
    void        *ctx)
{
    return eq_fn ? eq_fn(a, b, ctx) : (memcmp(a, b, key_size) == 0);
}

/* -------------------------------------------------------------------------
 * 16-Way Parallel Group Bitmask Matchers (SSE2 fast path + portable C11 SWAR)
 *   Returns a 16-bit mask where bit `i` (0..15) is 1 iff `group[i]` matches.
 * ------------------------------------------------------------------------- */
static inline unsigned int bu_ctz32(uint32_t mask) {
#if defined(__GNUC__) || defined(__clang__)
    return (unsigned int)__builtin_ctz(mask);
#else
    unsigned int c = 0;
    while ((mask & 1u) == 0) { mask >>= 1u; c++; }
    return c;
#endif
}

static inline uint32_t bu_group_match_h2(const uint8_t *grp, uint8_t h2) {
#if defined(BUNORD_PRIV_USE_SSE2)
    __m128i ctrl = _mm_loadu_si128((const __m128i *)grp);
    __m128i needle = _mm_set1_epi8((char)h2);
    return (uint32_t)_mm_movemask_epi8(_mm_cmpeq_epi8(ctrl, needle));
#else
    uint64_t lo = 0, hi = 0;
    for (int i = 0; i < 8; ++i) {
        lo |= ((uint64_t)grp[i]) << (i * 8);
        hi |= ((uint64_t)grp[i + 8]) << (i * 8);
    }
    const uint64_t ones = 0x0101010101010101ULL;
    const uint64_t msbs = 0x8080808080808080ULL;
    uint64_t pat = (uint64_t)h2 * ones;
    uint64_t d0 = lo ^ pat;
    uint64_t d1 = hi ^ pat;
    uint64_t m0 = (~lo & msbs) & ((d0 - ones) & ~d0 & msbs);
    uint64_t m1 = (~hi & msbs) & ((d1 - ones) & ~d1 & msbs);
    uint32_t b0 = (uint32_t)((((m0 >> 7u) & ones) * 0x0102040810204080ULL) >> 56u) & 0xFFu;
    uint32_t b1 = (uint32_t)((((m1 >> 7u) & ones) * 0x0102040810204080ULL) >> 56u) & 0xFFu;
    return b0 | (b1 << 8u);
#endif
}

static inline uint32_t bu_group_match_empty(const uint8_t *grp) {
#if defined(BUNORD_PRIV_USE_SSE2)
    __m128i ctrl = _mm_loadu_si128((const __m128i *)grp);
    __m128i empty = _mm_set1_epi8((char)BUNORD_PRIV_CTRL_EMPTY);
    return (uint32_t)_mm_movemask_epi8(_mm_cmpeq_epi8(ctrl, empty));
#else
    uint64_t lo = 0, hi = 0;
    for (int i = 0; i < 8; ++i) {
        lo |= ((uint64_t)grp[i]) << (i * 8);
        hi |= ((uint64_t)grp[i + 8]) << (i * 8);
    }
    const uint64_t ones = 0x0101010101010101ULL;
    const uint64_t msbs = 0x8080808080808080ULL;
    uint64_t m0 = (lo & ~(lo << 1u)) & msbs;
    uint64_t m1 = (hi & ~(hi << 1u)) & msbs;
    uint32_t b0 = (uint32_t)((((m0 >> 7u) & ones) * 0x0102040810204080ULL) >> 56u) & 0xFFu;
    uint32_t b1 = (uint32_t)((((m1 >> 7u) & ones) * 0x0102040810204080ULL) >> 56u) & 0xFFu;
    return b0 | (b1 << 8u);
#endif
}

static inline uint32_t bu_group_match_empty_or_deleted(const uint8_t *grp) {
#if defined(BUNORD_PRIV_USE_SSE2)
    __m128i ctrl = _mm_loadu_si128((const __m128i *)grp);
    return (uint32_t)_mm_movemask_epi8(ctrl);
#else
    uint64_t lo = 0, hi = 0;
    for (int i = 0; i < 8; ++i) {
        lo |= ((uint64_t)grp[i]) << (i * 8);
        hi |= ((uint64_t)grp[i + 8]) << (i * 8);
    }
    const uint64_t ones = 0x0101010101010101ULL;
    const uint64_t msbs = 0x8080808080808080ULL;
    uint64_t m0 = lo & msbs;
    uint64_t m1 = hi & msbs;
    uint32_t b0 = (uint32_t)((((m0 >> 7u) & ones) * 0x0102040810204080ULL) >> 56u) & 0xFFu;
    uint32_t b1 = (uint32_t)((((m1 >> 7u) & ones) * 0x0102040810204080ULL) >> 56u) & 0xFFu;
    return b0 | (b1 << 8u);
#endif
}

static inline size_t bu_groups_for_elements(size_t min_elems) {
    /* 14 elements max per 16-slot group (87.5% load factor) */
    if (min_elems == 0) return 1u;
    size_t need_groups = (min_elems + 13u) / 14u;
    size_t g = 1u;
    while (g < need_groups) g <<= 1u;
    return g;
}

#endif /* BUNORD_INTERNAL_H_INCLUDED */
