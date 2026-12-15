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
