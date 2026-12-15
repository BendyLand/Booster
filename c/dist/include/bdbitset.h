/*
 * single_header/bdbitset.h - Single-Header Pure C11 Boost.Dynamic_Bitset Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BDBITSET_IMPLEMENTATION
 *       #include "bdbitset.h"
 *     In all other files:
 *       #include "bdbitset.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BDBITSET_HEADER_ONLY
 *       #include "bdbitset.h"
 */
#ifdef BDBITSET_HEADER_ONLY
#  ifndef BDBITSET_STATIC
#    define BDBITSET_STATIC
#  endif
#  ifndef BDBITSET_IMPLEMENTATION
#    define BDBITSET_IMPLEMENTATION
#  endif
#endif

/*
 * bdbitset.h - Pure C11 Port of Boost.Dynamic_Bitset
 *
 * Runtime word-packed dynamic bitset (`uint64_t` blocks + exact bit count
 * `num_bits` + pluggable `booster_alloc_t`) in zero-dependency ISO C11:
 *   1. Lifecycle & Construction:
 *      - `init`, `init_from_u64`, `init_from_string` (MSB-first `'0'`/`'1'`
 *        or custom characters), `init_from_blocks`, `clone`, `destroy`
 *   2. Dynamic Sizing & Block Appending:
 *      - `resize(num_bits, value)`, `reserve`, `clear`, `push_back`,
 *        `pop_back`, `append_block` (at arbitrary bit alignments!)
 *   3. Bit Access, Hardware-Accelerated Popcount, & Bitwise Algebra:
 *      - `set`/`set_all`, `reset`/`reset_all`, `flip`/`flip_all`, `test`,
 *        `test_set`, `any`, `none`, `all`, `count` (`__builtin_popcountll`
 *        with SWAR fallback), `size`, `num_blocks`, `empty`
 *      - `and_assign`, `or_assign`, `xor_assign`, `sub_assign` (`a & ~b`),
 *        `shift_left_assign`, `shift_right_assign` (arbitrary cross-word shifts)
 *   4. Set Relations, Lexicographical MSB Comparison, & Fast `ctz` Iteration:
 *      - `is_subset_of`, `is_proper_subset_of`, `intersects`, `eq`, `cmp`
 *      - `to_u64` (exact overflow check), `to_string`, `find_first`, `find_next`
 */

#ifndef BDBITSET_H_INCLUDED
#define BDBITSET_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BDBITSET_API
#  if defined(BDBITSET_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BDBITSET_API static __attribute__((unused))
#    else
#      define BDBITSET_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BDBITSET_SHARED_BUILD)
#      define BDBITSET_API __declspec(dllexport)
#    elif defined(BDBITSET_SHARED)
#      define BDBITSET_API __declspec(dllimport)
#    else
#      define BDBITSET_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BDBITSET_API __attribute__((visibility("default")))
#  else
#    define BDBITSET_API
#  endif
#endif

/* -------------------------------------------------------------------------
 * Shared Zero-Dependency Allocator Callback Struct (`booster_alloc_t`)
 * ------------------------------------------------------------------------- */
#ifndef BOOSTER_ALLOC_T_DEFINED
#define BOOSTER_ALLOC_T_DEFINED
typedef struct booster_alloc {
    void *(*alloc_fn)(size_t bytes, size_t align, void *ctx);
    void  (*free_fn)(void *ptr, size_t bytes, size_t align, void *ctx);
    void *ctx;
} booster_alloc_t;
#endif

typedef booster_alloc_t bdbitset_alloc_t;

BDBITSET_API bdbitset_alloc_t *bdbitset_default_alloc(void);

/* -------------------------------------------------------------------------
 * Constants, Error Codes, & Bitset Struct
 * ------------------------------------------------------------------------- */
#define BDBITSET_BITS_PER_BLOCK 64u
#define BDBITSET_NPOS           SIZE_MAX

typedef enum bdbitset_err {
    BDBITSET_OK = 0,
    BDBITSET_ERR_INVALID_ARG,
    BDBITSET_ERR_OOM,
    BDBITSET_ERR_OUT_OF_RANGE,
    BDBITSET_ERR_SIZE_MISMATCH,
    BDBITSET_ERR_OVERFLOW,
    BDBITSET_ERR_BUFFER_TOO_SMALL
} bdbitset_err_t;

BDBITSET_API const char *bdbitset_err_str(bdbitset_err_t err);

typedef struct bdbitset {
    uint64_t         *blocks;
    size_t            num_bits;
    size_t            num_blocks;
    size_t            block_cap;
    bdbitset_alloc_t *alloc;
} bdbitset_t;

/* =========================================================================
 * 1. Construction, Cloning, & Destruction
 * ========================================================================= */
BDBITSET_API bdbitset_err_t bdbitset_init(
    bdbitset_t       *bs,
    size_t            num_bits,
    bool              initial_value,
    bdbitset_alloc_t *alloc);

BDBITSET_API bdbitset_err_t bdbitset_init_from_u64(
    bdbitset_t       *bs,
    size_t            num_bits,
    uint64_t          value,
    bdbitset_alloc_t *alloc);

/*
 * `bdbitset_init_from_string`:
 *   Parses an MSB-first string (`str[0]` becomes bit `str_len - 1`,
 *   `str[str_len - 1]` becomes bit `0`).
 *   Pass `zero_ch == '\0'` and `one_ch == '\0'` to use default `'0'` and `'1'`.
 */
BDBITSET_API bdbitset_err_t bdbitset_init_from_string(
    bdbitset_t       *bs,
    const char       *str,
    size_t            str_len,
    char              zero_ch,
    char              one_ch,
    bdbitset_alloc_t *alloc);

BDBITSET_API bdbitset_err_t bdbitset_init_from_blocks(
    bdbitset_t       *bs,
    const uint64_t   *blocks,
    size_t            num_blocks,
    size_t            num_bits,
    bdbitset_alloc_t *alloc);

BDBITSET_API bdbitset_err_t bdbitset_clone(
    bdbitset_t       *dst,
    const bdbitset_t *src,
    bdbitset_alloc_t *alloc);

BDBITSET_API void bdbitset_destroy(bdbitset_t *bs);

/* =========================================================================
 * 2. Dynamic Sizing & Appending
 * ========================================================================= */
BDBITSET_API bdbitset_err_t bdbitset_reserve(bdbitset_t *bs, size_t bit_capacity);
BDBITSET_API bdbitset_err_t bdbitset_resize(bdbitset_t *bs, size_t num_bits, bool value);
BDBITSET_API void           bdbitset_clear(bdbitset_t *bs);
BDBITSET_API bdbitset_err_t bdbitset_push_back(bdbitset_t *bs, bool value);
BDBITSET_API bdbitset_err_t bdbitset_pop_back(bdbitset_t *bs);
BDBITSET_API bdbitset_err_t bdbitset_append_block(bdbitset_t *bs, uint64_t block);

/* =========================================================================
 * 3. Single-Bit & Whole-Set Mutation / Queries
 * ========================================================================= */
BDBITSET_API bdbitset_err_t bdbitset_set(bdbitset_t *bs, size_t pos, bool value);
BDBITSET_API bdbitset_err_t bdbitset_set_all(bdbitset_t *bs);
BDBITSET_API bdbitset_err_t bdbitset_reset(bdbitset_t *bs, size_t pos);
BDBITSET_API bdbitset_err_t bdbitset_reset_all(bdbitset_t *bs);
BDBITSET_API bdbitset_err_t bdbitset_flip(bdbitset_t *bs, size_t pos);
BDBITSET_API bdbitset_err_t bdbitset_flip_all(bdbitset_t *bs);

BDBITSET_API bool           bdbitset_test(const bdbitset_t *bs, size_t pos);
BDBITSET_API bdbitset_err_t bdbitset_test_set(
    bdbitset_t *bs, size_t pos, bool value, bool *out_prev);

BDBITSET_API bool            bdbitset_any(const bdbitset_t *bs);
BDBITSET_API bool            bdbitset_none(const bdbitset_t *bs);
BDBITSET_API bool            bdbitset_all(const bdbitset_t *bs);
BDBITSET_API size_t          bdbitset_count(const bdbitset_t *bs);
BDBITSET_API size_t          bdbitset_size(const bdbitset_t *bs);
BDBITSET_API size_t          bdbitset_num_blocks(const bdbitset_t *bs);
BDBITSET_API bool            bdbitset_empty(const bdbitset_t *bs);
BDBITSET_API const uint64_t *bdbitset_raw_blocks(const bdbitset_t *bs);

/* =========================================================================
 * 4. Bitwise Operators, Cross-Word Shifts, Relations, Conversions, & Search
 * ========================================================================= */
BDBITSET_API bdbitset_err_t bdbitset_and_assign(bdbitset_t *a, const bdbitset_t *b);
BDBITSET_API bdbitset_err_t bdbitset_or_assign(bdbitset_t *a, const bdbitset_t *b);
BDBITSET_API bdbitset_err_t bdbitset_xor_assign(bdbitset_t *a, const bdbitset_t *b);
BDBITSET_API bdbitset_err_t bdbitset_sub_assign(bdbitset_t *a, const bdbitset_t *b);

BDBITSET_API bdbitset_err_t bdbitset_shift_left_assign(bdbitset_t *bs, size_t shift);
BDBITSET_API bdbitset_err_t bdbitset_shift_right_assign(bdbitset_t *bs, size_t shift);

BDBITSET_API bool bdbitset_is_subset_of(const bdbitset_t *a, const bdbitset_t *b);
BDBITSET_API bool bdbitset_is_proper_subset_of(const bdbitset_t *a, const bdbitset_t *b);
BDBITSET_API bool bdbitset_intersects(const bdbitset_t *a, const bdbitset_t *b);
BDBITSET_API bool bdbitset_eq(const bdbitset_t *a, const bdbitset_t *b);
BDBITSET_API int  bdbitset_cmp(const bdbitset_t *a, const bdbitset_t *b);

BDBITSET_API bdbitset_err_t bdbitset_to_u64(const bdbitset_t *bs, uint64_t *out_value);
BDBITSET_API bdbitset_err_t bdbitset_to_string(
    const bdbitset_t *bs,
    char             *buf,
    size_t            buf_cap,
    char              zero_ch,
    char              one_ch,
    size_t           *out_len);

BDBITSET_API size_t bdbitset_find_first(const bdbitset_t *bs);
BDBITSET_API size_t bdbitset_find_next(const bdbitset_t *bs, size_t prev_pos);

#ifdef __cplusplus
}
#endif

#endif /* BDBITSET_H_INCLUDED */

#ifdef BDBITSET_IMPLEMENTATION
#ifndef BDBITSET_IMPLEMENTATION_INCLUDED
#define BDBITSET_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BDBITSET_AMALGAMATED 1

/* --- Begin bdbitset_internal.h --- */
/*
 * bdbitset_internal.h - Internal block helpers, sanitizer, popcount & ctz64
 */

#ifndef BDBITSET_INTERNAL_H_INCLUDED
#define BDBITSET_INTERNAL_H_INCLUDED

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
/* --- End bdbitset_internal.h --- */

/* --- Begin bdbitset_core.c --- */
/*
 * bdbitset_core.c - Allocator, lifecycle, dynamic sizing, bit mutation, & queries
 */


/* -------------------------------------------------------------------------
 * Default Allocator & Error Strings
 * ------------------------------------------------------------------------- */
static void *bdbitset_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0u) bytes = 1u;
    if (align <= _Alignof(max_align_t)) {
        return malloc(bytes);
    }
    if ((align & (align - 1u)) != 0u) {
        size_t p = _Alignof(max_align_t);
        while (p < align) p <<= 1u;
        align = p;
    }
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) return NULL;
    uintptr_t start   = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    return (void *)aligned;
}

static void bdbitset_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) return;
    if (align <= _Alignof(max_align_t)) {
        free(ptr);
    } else {
        free(((void **)ptr)[-1]);
    }
}

static bdbitset_alloc_t bdbitset_g_default_alloc = {
    bdbitset_default_alloc_fn,
    bdbitset_default_free_fn,
    NULL
};

BDBITSET_API bdbitset_alloc_t *bdbitset_default_alloc(void) {
    return &bdbitset_g_default_alloc;
}

BDBITSET_API const char *bdbitset_err_str(bdbitset_err_t err) {
    switch (err) {
        case BDBITSET_OK:                   return "ok";
        case BDBITSET_ERR_INVALID_ARG:      return "invalid argument";
        case BDBITSET_ERR_OOM:              return "out of memory";
        case BDBITSET_ERR_OUT_OF_RANGE:     return "bit index out of range";
        case BDBITSET_ERR_SIZE_MISMATCH:    return "bitset size mismatch";
        case BDBITSET_ERR_OVERFLOW:         return "bitset value overflows uint64_t";
        case BDBITSET_ERR_BUFFER_TOO_SMALL: return "output buffer too small";
        default:                            return "error";
    }
}

/* -------------------------------------------------------------------------
 * Capacity Management
 * ------------------------------------------------------------------------- */
BDBITSET_INTERNAL bdbitset_err_t bdbitset_ensure_block_cap(bdbitset_t *bs, size_t min_blocks) {
    if (min_blocks <= bs->block_cap) {
        return BDBITSET_OK;
    }
    if (min_blocks > (SIZE_MAX / sizeof(uint64_t))) {
        return BDBITSET_ERR_OOM;
    }
    size_t new_cap = (bs->block_cap == 0u) ? 2u : bs->block_cap;
    while (new_cap < min_blocks) {
        if (new_cap > (SIZE_MAX / (2u * sizeof(uint64_t)))) {
            new_cap = min_blocks;
            break;
        }
        new_cap *= 2u;
    }

    uint64_t *new_buf = (uint64_t *)bdbitset_mem_alloc(bs->alloc, new_cap * sizeof(uint64_t));
    if (!new_buf) {
        return BDBITSET_ERR_OOM;
    }
    if (bs->blocks && bs->num_blocks > 0u) {
        memcpy(new_buf, bs->blocks, bs->num_blocks * sizeof(uint64_t));
    }
    if (bs->blocks) {
        bdbitset_mem_free(bs->alloc, bs->blocks, bs->block_cap * sizeof(uint64_t));
    }
    bs->blocks    = new_buf;
    bs->block_cap = new_cap;
    return BDBITSET_OK;
}

/* =========================================================================
 * 1. Construction, Cloning, & Destruction
 * ========================================================================= */
BDBITSET_API bdbitset_err_t bdbitset_init(
    bdbitset_t       *bs,
    size_t            num_bits,
    bool              initial_value,
    bdbitset_alloc_t *alloc)
{
    if (!bs) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    memset(bs, 0, sizeof(*bs));
    bs->alloc = bdbitset_resolve_alloc(alloc);

    size_t nblocks = bdbitset_calc_blocks(num_bits);
    if (nblocks > 0u) {
        bdbitset_err_t err = bdbitset_ensure_block_cap(bs, nblocks);
        if (err != BDBITSET_OK) {
            memset(bs, 0, sizeof(*bs));
            return err;
        }
        memset(bs->blocks, initial_value ? 0xff : 0x00, nblocks * sizeof(uint64_t));
    }
    bs->num_bits   = num_bits;
    bs->num_blocks = nblocks;
    bdbitset_sanitize(bs);
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_init_from_u64(
    bdbitset_t       *bs,
    size_t            num_bits,
    uint64_t          value,
    bdbitset_alloc_t *alloc)
{
    bdbitset_err_t err = bdbitset_init(bs, num_bits, false, alloc);
    if (err != BDBITSET_OK) {
        return err;
    }
    if (num_bits > 0u) {
        bs->blocks[0] = value;
        bdbitset_sanitize(bs);
    }
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_init_from_string(
    bdbitset_t       *bs,
    const char       *str,
    size_t            str_len,
    char              zero_ch,
    char              one_ch,
    bdbitset_alloc_t *alloc)
{
    if (!bs || (str_len > 0u && !str)) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (zero_ch == '\0' && one_ch == '\0') {
        zero_ch = '0';
        one_ch  = '1';
    } else if (zero_ch == one_ch) {
        return BDBITSET_ERR_INVALID_ARG;
    }

    for (size_t i = 0u; i < str_len; ++i) {
        if (str[i] != zero_ch && str[i] != one_ch) {
            return BDBITSET_ERR_INVALID_ARG;
        }
    }

    bdbitset_err_t err = bdbitset_init(bs, str_len, false, alloc);
    if (err != BDBITSET_OK) {
        return err;
    }

    /* MSB-first: str[0] maps to bit (str_len - 1), str[str_len - 1] maps to bit 0 */
    for (size_t i = 0u; i < str_len; ++i) {
        if (str[i] == one_ch) {
            size_t bit_pos = str_len - 1u - i;
            bs->blocks[bit_pos >> 6u] |= (UINT64_C(1) << (uint32_t)(bit_pos & 63u));
        }
    }
    bdbitset_sanitize(bs);
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_init_from_blocks(
    bdbitset_t       *bs,
    const uint64_t   *blocks,
    size_t            num_blocks,
    size_t            num_bits,
    bdbitset_alloc_t *alloc)
{
    if (!bs || (num_blocks > 0u && !blocks)) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    bdbitset_err_t err = bdbitset_init(bs, num_bits, false, alloc);
    if (err != BDBITSET_OK) {
        return err;
    }
    size_t copy_blocks = (num_blocks < bs->num_blocks) ? num_blocks : bs->num_blocks;
    if (copy_blocks > 0u) {
        memcpy(bs->blocks, blocks, copy_blocks * sizeof(uint64_t));
    }
    bdbitset_sanitize(bs);
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_clone(
    bdbitset_t       *dst,
    const bdbitset_t *src,
    bdbitset_alloc_t *alloc)
{
    if (!dst || !src) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    bdbitset_alloc_t *use_alloc = alloc ? alloc : src->alloc;
    return bdbitset_init_from_blocks(dst, src->blocks, src->num_blocks, src->num_bits, use_alloc);
}

BDBITSET_API void bdbitset_destroy(bdbitset_t *bs) {
    if (!bs) {
        return;
    }
    if (bs->blocks && bs->alloc) {
        bdbitset_mem_free(bs->alloc, bs->blocks, bs->block_cap * sizeof(uint64_t));
    }
    memset(bs, 0, sizeof(*bs));
}

/* =========================================================================
 * 2. Dynamic Sizing & Appending
 * ========================================================================= */
BDBITSET_API bdbitset_err_t bdbitset_reserve(bdbitset_t *bs, size_t bit_capacity) {
    if (!bs || !bs->alloc) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    return bdbitset_ensure_block_cap(bs, bdbitset_calc_blocks(bit_capacity));
}

BDBITSET_API bdbitset_err_t bdbitset_resize(bdbitset_t *bs, size_t num_bits, bool value) {
    if (!bs || !bs->alloc) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    size_t old_bits   = bs->num_bits;
    size_t old_blocks = bs->num_blocks;
    size_t new_blocks = bdbitset_calc_blocks(num_bits);

    if (new_blocks > bs->block_cap) {
        bdbitset_err_t err = bdbitset_ensure_block_cap(bs, new_blocks);
        if (err != BDBITSET_OK) {
            return err;
        }
    }

    if (num_bits > old_bits) {
        if (value) {
            size_t extra = old_bits & 63u;
            if (extra != 0u && old_blocks > 0u) {
                bs->blocks[old_blocks - 1u] |= ~bdbitset_high_mask(extra);
            }
            if (new_blocks > old_blocks) {
                memset(&bs->blocks[old_blocks], 0xff, (new_blocks - old_blocks) * sizeof(uint64_t));
            }
        } else {
            /* Unused high bits of blocks[old_blocks - 1] are already 0 by invariant */
            if (new_blocks > old_blocks) {
                memset(&bs->blocks[old_blocks], 0x00, (new_blocks - old_blocks) * sizeof(uint64_t));
            }
        }
    }

    bs->num_bits   = num_bits;
    bs->num_blocks = new_blocks;
    bdbitset_sanitize(bs);
    return BDBITSET_OK;
}

BDBITSET_API void bdbitset_clear(bdbitset_t *bs) {
    if (!bs) {
        return;
    }
    bs->num_bits   = 0u;
    bs->num_blocks = 0u;
}

BDBITSET_API bdbitset_err_t bdbitset_push_back(bdbitset_t *bs, bool value) {
    if (!bs || !bs->alloc) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (bs->num_bits == SIZE_MAX) {
        return BDBITSET_ERR_OOM;
    }
    size_t pos        = bs->num_bits;
    size_t new_bits   = pos + 1u;
    size_t new_blocks = bdbitset_calc_blocks(new_bits);
    if (new_blocks > bs->block_cap) {
        bdbitset_err_t err = bdbitset_ensure_block_cap(bs, new_blocks);
        if (err != BDBITSET_OK) {
            return err;
        }
    }
    if (new_blocks > bs->num_blocks) {
        bs->blocks[new_blocks - 1u] = 0u;
    }
    if (value) {
        bs->blocks[pos >> 6u] |= (UINT64_C(1) << (uint32_t)(pos & 63u));
    } else {
        bs->blocks[pos >> 6u] &= ~(UINT64_C(1) << (uint32_t)(pos & 63u));
    }
    bs->num_bits   = new_bits;
    bs->num_blocks = new_blocks;
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_pop_back(bdbitset_t *bs) {
    if (!bs) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (bs->num_bits == 0u) {
        return BDBITSET_ERR_OUT_OF_RANGE;
    }
    bs->num_bits--;
    bs->num_blocks = bdbitset_calc_blocks(bs->num_bits);
    bdbitset_sanitize(bs);
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_append_block(bdbitset_t *bs, uint64_t block) {
    if (!bs || !bs->alloc) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (bs->num_bits > SIZE_MAX - 64u) {
        return BDBITSET_ERR_OOM;
    }
    size_t old_bits   = bs->num_bits;
    size_t new_bits   = old_bits + 64u;
    size_t new_blocks = bdbitset_calc_blocks(new_bits);
    bdbitset_err_t err = bdbitset_ensure_block_cap(bs, new_blocks);
    if (err != BDBITSET_OK) {
        return err;
    }

    size_t off = old_bits & 63u;
    size_t idx = old_bits >> 6u;
    if (off == 0u) {
        bs->blocks[idx] = block;
    } else {
        bs->blocks[idx]      |= (block << (uint32_t)off);
        bs->blocks[idx + 1u]  = (block >> (uint32_t)(64u - off));
    }

    bs->num_bits   = new_bits;
    bs->num_blocks = new_blocks;
    bdbitset_sanitize(bs);
    return BDBITSET_OK;
}

/* =========================================================================
 * 3. Single-Bit & Whole-Set Mutation / Queries
 * ========================================================================= */
BDBITSET_API bdbitset_err_t bdbitset_set(bdbitset_t *bs, size_t pos, bool value) {
    if (!bs) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (pos >= bs->num_bits) {
        return BDBITSET_ERR_OUT_OF_RANGE;
    }
    uint64_t mask = UINT64_C(1) << (uint32_t)(pos & 63u);
    if (value) {
        bs->blocks[pos >> 6u] |= mask;
    } else {
        bs->blocks[pos >> 6u] &= ~mask;
    }
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_set_all(bdbitset_t *bs) {
    if (!bs) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (bs->num_blocks > 0u) {
        memset(bs->blocks, 0xff, bs->num_blocks * sizeof(uint64_t));
        bdbitset_sanitize(bs);
    }
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_reset(bdbitset_t *bs, size_t pos) {
    return bdbitset_set(bs, pos, false);
}

BDBITSET_API bdbitset_err_t bdbitset_reset_all(bdbitset_t *bs) {
    if (!bs) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (bs->num_blocks > 0u) {
        memset(bs->blocks, 0x00, bs->num_blocks * sizeof(uint64_t));
    }
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_flip(bdbitset_t *bs, size_t pos) {
    if (!bs) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (pos >= bs->num_bits) {
        return BDBITSET_ERR_OUT_OF_RANGE;
    }
    bs->blocks[pos >> 6u] ^= (UINT64_C(1) << (uint32_t)(pos & 63u));
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_flip_all(bdbitset_t *bs) {
    if (!bs) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    for (size_t i = 0u; i < bs->num_blocks; ++i) {
        bs->blocks[i] = ~bs->blocks[i];
    }
    bdbitset_sanitize(bs);
    return BDBITSET_OK;
}

BDBITSET_API bool bdbitset_test(const bdbitset_t *bs, size_t pos) {
    if (!bs || pos >= bs->num_bits) {
        return false;
    }
    return ((bs->blocks[pos >> 6u] >> (uint32_t)(pos & 63u)) & UINT64_C(1)) != 0u;
}

BDBITSET_API bdbitset_err_t bdbitset_test_set(
    bdbitset_t *bs, size_t pos, bool value, bool *out_prev)
{
    if (!bs) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (pos >= bs->num_bits) {
        return BDBITSET_ERR_OUT_OF_RANGE;
    }
    uint64_t mask = UINT64_C(1) << (uint32_t)(pos & 63u);
    bool prev = (bs->blocks[pos >> 6u] & mask) != 0u;
    if (out_prev) {
        *out_prev = prev;
    }
    if (value) {
        bs->blocks[pos >> 6u] |= mask;
    } else {
        bs->blocks[pos >> 6u] &= ~mask;
    }
    return BDBITSET_OK;
}

BDBITSET_API bool bdbitset_any(const bdbitset_t *bs) {
    if (!bs) {
        return false;
    }
    for (size_t i = 0u; i < bs->num_blocks; ++i) {
        if (bs->blocks[i] != 0u) {
            return true;
        }
    }
    return false;
}

BDBITSET_API bool bdbitset_none(const bdbitset_t *bs) {
    return !bdbitset_any(bs);
}

BDBITSET_API bool bdbitset_all(const bdbitset_t *bs) {
    if (!bs) {
        return false;
    }
    if (bs->num_bits == 0u) {
        return true;
    }
    size_t full_blocks = bs->num_bits >> 6u;
    for (size_t i = 0u; i < full_blocks; ++i) {
        if (bs->blocks[i] != UINT64_MAX) {
            return false;
        }
    }
    size_t extra = bs->num_bits & 63u;
    if (extra != 0u) {
        if (bs->blocks[full_blocks] != bdbitset_high_mask(extra)) {
            return false;
        }
    }
    return true;
}

BDBITSET_API size_t bdbitset_count(const bdbitset_t *bs) {
    if (!bs) {
        return 0u;
    }
    size_t total = 0u;
    for (size_t i = 0u; i < bs->num_blocks; ++i) {
        total += (size_t)bdbitset_popcount64(bs->blocks[i]);
    }
    return total;
}

BDBITSET_API size_t bdbitset_size(const bdbitset_t *bs) {
    return bs ? bs->num_bits : 0u;
}

BDBITSET_API size_t bdbitset_num_blocks(const bdbitset_t *bs) {
    return bs ? bs->num_blocks : 0u;
}

BDBITSET_API bool bdbitset_empty(const bdbitset_t *bs) {
    return !bs || (bs->num_bits == 0u);
}

BDBITSET_API const uint64_t *bdbitset_raw_blocks(const bdbitset_t *bs) {
    return (bs && bs->num_blocks > 0u) ? bs->blocks : NULL;
}
/* --- End bdbitset_core.c --- */

/* --- Begin bdbitset_ops.c --- */
/*
 * bdbitset_ops.c - Bitwise operators, cross-word shifts, set relations,
 *                  lexicographical MSB comparison, conversions, & ctz search
 */


/* =========================================================================
 * 1. Bitwise In-Place Assignment Operators
 * ========================================================================= */
BDBITSET_API bdbitset_err_t bdbitset_and_assign(bdbitset_t *a, const bdbitset_t *b) {
    if (!a || !b) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (a->num_bits != b->num_bits) {
        return BDBITSET_ERR_SIZE_MISMATCH;
    }
    for (size_t i = 0u; i < a->num_blocks; ++i) {
        a->blocks[i] &= b->blocks[i];
    }
    bdbitset_sanitize(a);
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_or_assign(bdbitset_t *a, const bdbitset_t *b) {
    if (!a || !b) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (a->num_bits != b->num_bits) {
        return BDBITSET_ERR_SIZE_MISMATCH;
    }
    for (size_t i = 0u; i < a->num_blocks; ++i) {
        a->blocks[i] |= b->blocks[i];
    }
    bdbitset_sanitize(a);
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_xor_assign(bdbitset_t *a, const bdbitset_t *b) {
    if (!a || !b) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (a->num_bits != b->num_bits) {
        return BDBITSET_ERR_SIZE_MISMATCH;
    }
    for (size_t i = 0u; i < a->num_blocks; ++i) {
        a->blocks[i] ^= b->blocks[i];
    }
    bdbitset_sanitize(a);
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_sub_assign(bdbitset_t *a, const bdbitset_t *b) {
    if (!a || !b) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (a->num_bits != b->num_bits) {
        return BDBITSET_ERR_SIZE_MISMATCH;
    }
    for (size_t i = 0u; i < a->num_blocks; ++i) {
        a->blocks[i] &= ~b->blocks[i];
    }
    bdbitset_sanitize(a);
    return BDBITSET_OK;
}

/* =========================================================================
 * 2. Arbitrary Cross-Block Left & Right Bit Shifts
 * ========================================================================= */
BDBITSET_API bdbitset_err_t bdbitset_shift_left_assign(bdbitset_t *bs, size_t shift) {
    if (!bs) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (bs->num_bits == 0u || shift == 0u) {
        return BDBITSET_OK;
    }
    if (shift >= bs->num_bits) {
        memset(bs->blocks, 0x00, bs->num_blocks * sizeof(uint64_t));
        return BDBITSET_OK;
    }

    size_t   wshift = shift >> 6u;
    uint32_t bshift = (uint32_t)(shift & 63u);

    if (bshift == 0u) {
        for (size_t ii = bs->num_blocks; ii > wshift; --ii) {
            size_t i = ii - 1u;
            bs->blocks[i] = bs->blocks[i - wshift];
        }
    } else {
        uint32_t rshift = 64u - bshift;
        for (size_t ii = bs->num_blocks; ii > wshift + 1u; --ii) {
            size_t i = ii - 1u;
            bs->blocks[i] = (bs->blocks[i - wshift] << bshift) |
                            (bs->blocks[i - wshift - 1u] >> rshift);
        }
        bs->blocks[wshift] = bs->blocks[0] << bshift;
    }

    if (wshift > 0u) {
        memset(bs->blocks, 0x00, wshift * sizeof(uint64_t));
    }
    bdbitset_sanitize(bs);
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_shift_right_assign(bdbitset_t *bs, size_t shift) {
    if (!bs) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (bs->num_bits == 0u || shift == 0u) {
        return BDBITSET_OK;
    }
    if (shift >= bs->num_bits) {
        memset(bs->blocks, 0x00, bs->num_blocks * sizeof(uint64_t));
        return BDBITSET_OK;
    }

    size_t   wshift = shift >> 6u;
    uint32_t bshift = (uint32_t)(shift & 63u);
    size_t   limit  = bs->num_blocks - wshift;

    if (bshift == 0u) {
        for (size_t i = 0u; i < limit; ++i) {
            bs->blocks[i] = bs->blocks[i + wshift];
        }
    } else {
        uint32_t lshift = 64u - bshift;
        for (size_t i = 0u; i + 1u < limit; ++i) {
            bs->blocks[i] = (bs->blocks[i + wshift] >> bshift) |
                            (bs->blocks[i + wshift + 1u] << lshift);
        }
        bs->blocks[limit - 1u] = bs->blocks[bs->num_blocks - 1u] >> bshift;
    }

    if (wshift > 0u) {
        memset(&bs->blocks[limit], 0x00, wshift * sizeof(uint64_t));
    }
    bdbitset_sanitize(bs);
    return BDBITSET_OK;
}

/* =========================================================================
 * 3. Set Relations & Lexicographical MSB Comparison (`boost::dynamic_bitset`)
 * ========================================================================= */
BDBITSET_API bool bdbitset_is_subset_of(const bdbitset_t *a, const bdbitset_t *b) {
    if (!a || !b || a->num_bits != b->num_bits) {
        return false;
    }
    for (size_t i = 0u; i < a->num_blocks; ++i) {
        if ((a->blocks[i] & ~b->blocks[i]) != 0u) {
            return false;
        }
    }
    return true;
}

BDBITSET_API bool bdbitset_is_proper_subset_of(const bdbitset_t *a, const bdbitset_t *b) {
    if (!a || !b || a->num_bits != b->num_bits) {
        return false;
    }
    bool differs = false;
    for (size_t i = 0u; i < a->num_blocks; ++i) {
        if ((a->blocks[i] & ~b->blocks[i]) != 0u) {
            return false;
        }
        if (a->blocks[i] != b->blocks[i]) {
            differs = true;
        }
    }
    return differs;
}

BDBITSET_API bool bdbitset_intersects(const bdbitset_t *a, const bdbitset_t *b) {
    if (!a || !b || a->num_bits != b->num_bits) {
        return false;
    }
    for (size_t i = 0u; i < a->num_blocks; ++i) {
        if ((a->blocks[i] & b->blocks[i]) != 0u) {
            return true;
        }
    }
    return false;
}

BDBITSET_API bool bdbitset_eq(const bdbitset_t *a, const bdbitset_t *b) {
    if (!a || !b || a->num_bits != b->num_bits) {
        return false;
    }
    for (size_t i = 0u; i < a->num_blocks; ++i) {
        if (a->blocks[i] != b->blocks[i]) {
            return false;
        }
    }
    return true;
}

BDBITSET_API int bdbitset_cmp(const bdbitset_t *a, const bdbitset_t *b) {
    if (a == b) {
        return 0;
    }
    if (!a) return -1;
    if (!b) return 1;

    size_t asz = a->num_bits;
    size_t bsz = b->num_bits;
    if (asz == 0u && bsz == 0u) return 0;
    if (asz == 0u) return -1;
    if (bsz == 0u) return 1;

    if (asz == bsz) {
        for (size_t ii = a->num_blocks; ii > 0u; --ii) {
            size_t i = ii - 1u;
            if (a->blocks[i] < b->blocks[i]) return -1;
            if (a->blocks[i] > b->blocks[i]) return 1;
        }
        return 0;
    }

    /* Different sizes: lexicographical from MSB matching boost::dynamic_bitset::operator< */
    size_t min_sz = (asz < bsz) ? asz : bsz;
    for (size_t k = 0u; k < min_sz; ++k) {
        bool abit = bdbitset_test(a, asz - 1u - k);
        bool bbit = bdbitset_test(b, bsz - 1u - k);
        if (abit != bbit) {
            return abit ? 1 : -1;
        }
    }
    return (asz < bsz) ? -1 : 1;
}

/* =========================================================================
 * 4. Conversions (`to_u64`, `to_string`) & Fast `ctz` Search (`find_first`/`find_next`)
 * ========================================================================= */
BDBITSET_API bdbitset_err_t bdbitset_to_u64(const bdbitset_t *bs, uint64_t *out_value) {
    if (!bs || !out_value) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    for (size_t i = 1u; i < bs->num_blocks; ++i) {
        if (bs->blocks[i] != 0u) {
            return BDBITSET_ERR_OVERFLOW;
        }
    }
    *out_value = (bs->num_blocks > 0u) ? bs->blocks[0] : 0u;
    return BDBITSET_OK;
}

BDBITSET_API bdbitset_err_t bdbitset_to_string(
    const bdbitset_t *bs,
    char             *buf,
    size_t            buf_cap,
    char              zero_ch,
    char              one_ch,
    size_t           *out_len)
{
    if (!bs) {
        return BDBITSET_ERR_INVALID_ARG;
    }
    if (zero_ch == '\0' && one_ch == '\0') {
        zero_ch = '0';
        one_ch  = '1';
    } else if (zero_ch == one_ch) {
        return BDBITSET_ERR_INVALID_ARG;
    }

    if (out_len) {
        *out_len = bs->num_bits;
    }
    if (!buf) {
        return out_len ? BDBITSET_OK : BDBITSET_ERR_INVALID_ARG;
    }
    if (buf_cap < bs->num_bits + 1u) {
        return BDBITSET_ERR_BUFFER_TOO_SMALL;
    }

    for (size_t i = 0u; i < bs->num_bits; ++i) {
        size_t bit_pos = bs->num_bits - 1u - i;
        bool   is_set  = ((bs->blocks[bit_pos >> 6u] >> (uint32_t)(bit_pos & 63u)) & UINT64_C(1)) != 0u;
        buf[i] = is_set ? one_ch : zero_ch;
    }
    buf[bs->num_bits] = '\0';
    return BDBITSET_OK;
}

BDBITSET_API size_t bdbitset_find_first(const bdbitset_t *bs) {
    if (!bs || bs->num_bits == 0u) {
        return BDBITSET_NPOS;
    }
    for (size_t i = 0u; i < bs->num_blocks; ++i) {
        uint64_t w = bs->blocks[i];
        if (w != 0u) {
            return (i << 6u) + (size_t)bdbitset_ctz64(w);
        }
    }
    return BDBITSET_NPOS;
}

BDBITSET_API size_t bdbitset_find_next(const bdbitset_t *bs, size_t prev_pos) {
    if (!bs || bs->num_bits == 0u || prev_pos == BDBITSET_NPOS) {
        return BDBITSET_NPOS;
    }
    size_t pos = prev_pos + 1u;
    if (pos >= bs->num_bits) {
        return BDBITSET_NPOS;
    }

    size_t   blk = pos >> 6u;
    uint32_t bit = (uint32_t)(pos & 63u);
    uint64_t w   = bs->blocks[blk] & (~UINT64_C(0) << bit);
    if (w != 0u) {
        return (blk << 6u) + (size_t)bdbitset_ctz64(w);
    }

    for (size_t i = blk + 1u; i < bs->num_blocks; ++i) {
        w = bs->blocks[i];
        if (w != 0u) {
            return (i << 6u) + (size_t)bdbitset_ctz64(w);
        }
    }
    return BDBITSET_NPOS;
}
/* --- End bdbitset_ops.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BDBITSET_IMPLEMENTATION_INCLUDED */
#endif /* BDBITSET_IMPLEMENTATION */
