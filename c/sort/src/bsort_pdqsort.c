/*
 * bsort_pdqsort.c - Pattern-Defeating Quicksort (Orson Peters / Boost.Sort)
 *
 * Implements:
 *   - Generic zero-heap-allocation `bsort_pdqsort`
 *   - Typed branchless BlockOffsets fast paths:
 *     `bsort_pdqsort_i32`, `bsort_pdqsort_u32`, `bsort_pdqsort_i64`,
 *     `bsort_pdqsort_u64`, `bsort_pdqsort_f32`, `bsort_pdqsort_f64`
 */

#include "bsort_internal.h"

#define BSORT_PRIV_PDQ_INSERT_LIMIT   24u
#define BSORT_PRIV_PDQ_NINTHER_LIMIT  128u
#define BSORT_PRIV_PDQ_PARTIAL_MOVES  8u
#define BSORT_PRIV_PDQ_BLOCK_SIZE     64u
#define BSORT_PRIV_PDQ_MAX_STACK      64u

typedef struct bsort_priv_pdq_frame {
    size_t       lo;
    size_t       hi;
    unsigned int bad_allowed;
    bool         leftmost;
} bsort_priv_pdq_frame_t;

/* =========================================================================
 * 1. Generic Zero-Heap-Allocation `bsort_pdqsort`
 * ========================================================================= */

static void bsort_priv_pdq_insertion_sort(
    uint8_t     *base,
    size_t       lo,
    size_t       hi,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx)
{
    size_t i;
    if (hi <= lo + 1u) {
        return;
    }
    if (elem_size <= BSORT_PRIV_SWAP_CHUNK) {
        uint8_t tmp[BSORT_PRIV_SWAP_CHUNK];
        for (i = lo + 1u; i < hi; ++i) {
            size_t j = i;
            if (cmp(base + i * elem_size, base + (i - 1u) * elem_size, ctx) >= 0) {
                continue;
            }
            memcpy(tmp, base + i * elem_size, elem_size);
            do {
                memcpy(base + j * elem_size, base + (j - 1u) * elem_size, elem_size);
                j--;
            } while (j > lo && cmp(tmp, base + (j - 1u) * elem_size, ctx) < 0);
            memcpy(base + j * elem_size, tmp, elem_size);
        }
    } else {
        for (i = lo + 1u; i < hi; ++i) {
            size_t j = i;
            while (j > lo && cmp(base + j * elem_size, base + (j - 1u) * elem_size, ctx) < 0) {
                bsort_priv_swap_bytes(
                    base + j * elem_size,
                    base + (j - 1u) * elem_size,
                    elem_size);
                j--;
            }
        }
    }
}

static bool bsort_priv_pdq_partial_insertion_sort(
    uint8_t     *base,
    size_t       lo,
    size_t       hi,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx)
{
    size_t moves = 0u;
    size_t i;
    if (hi <= lo + 1u) {
        return true;
    }
    if (elem_size <= BSORT_PRIV_SWAP_CHUNK) {
        uint8_t tmp[BSORT_PRIV_SWAP_CHUNK];
        for (i = lo + 1u; i < hi; ++i) {
            size_t j = i;
            if (cmp(base + i * elem_size, base + (i - 1u) * elem_size, ctx) >= 0) {
                continue;
            }
            if (moves >= BSORT_PRIV_PDQ_PARTIAL_MOVES) {
                return false;
            }
            memcpy(tmp, base + i * elem_size, elem_size);
            do {
                memcpy(base + j * elem_size, base + (j - 1u) * elem_size, elem_size);
                j--;
                moves++;
            } while (j > lo && cmp(tmp, base + (j - 1u) * elem_size, ctx) < 0);
            memcpy(base + j * elem_size, tmp, elem_size);
            if (moves > BSORT_PRIV_PDQ_PARTIAL_MOVES) {
                return false;
            }
        }
    } else {
        for (i = lo + 1u; i < hi; ++i) {
            size_t j = i;
            if (cmp(base + i * elem_size, base + (i - 1u) * elem_size, ctx) >= 0) {
                continue;
            }
            while (j > lo && cmp(base + j * elem_size, base + (j - 1u) * elem_size, ctx) < 0) {
                bsort_priv_swap_bytes(
                    base + j * elem_size,
                    base + (j - 1u) * elem_size,
                    elem_size);
                j--;
                moves++;
                if (moves > BSORT_PRIV_PDQ_PARTIAL_MOVES) {
                    return false;
                }
            }
        }
    }
    return true;
}

static void bsort_priv_pdq_sift_down(
    uint8_t     *sub,
    size_t       root,
    size_t       heap_len,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx)
{
    for (;;) {
        size_t child = 2u * root + 1u;
        if (child >= heap_len) {
            break;
        }
        if (child + 1u < heap_len &&
            cmp(sub + child * elem_size, sub + (child + 1u) * elem_size, ctx) < 0)
        {
            child++;
        }
        if (cmp(sub + root * elem_size, sub + child * elem_size, ctx) >= 0) {
            break;
        }
        bsort_priv_swap_bytes(sub + root * elem_size, sub + child * elem_size, elem_size);
        root = child;
    }
}

static void bsort_priv_pdq_heapsort(
    uint8_t     *sub,
    size_t       len,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx)
{
    size_t i;
    if (len <= 1u) {
        return;
    }
    for (i = len / 2u; i > 0u; --i) {
        bsort_priv_pdq_sift_down(sub, i - 1u, len, elem_size, cmp, ctx);
    }
    for (i = len - 1u; i > 0u; --i) {
        bsort_priv_swap_bytes(sub, sub + i * elem_size, elem_size);
        bsort_priv_pdq_sift_down(sub, 0u, i, elem_size, cmp, ctx);
    }
}

static inline void bsort_priv_pdq_sort2(
    uint8_t     *a,
    uint8_t     *b,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx)
{
    if (cmp(b, a, ctx) < 0) {
        bsort_priv_swap_bytes(a, b, elem_size);
    }
}

static inline void bsort_priv_pdq_sort3(
    uint8_t     *a,
    uint8_t     *b,
    uint8_t     *c,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx)
{
    bsort_priv_pdq_sort2(a, b, elem_size, cmp, ctx);
    bsort_priv_pdq_sort2(b, c, elem_size, cmp, ctx);
    bsort_priv_pdq_sort2(a, b, elem_size, cmp, ctx);
}

static void bsort_priv_pdq_break_patterns(
    uint8_t *base,
    size_t   lo,
    size_t   hi,
    size_t   elem_size)
{
    size_t len = hi - lo;
    if (len >= 8u) {
        uint64_t rng = (uint64_t)len;
        size_t   modulus;
        size_t   pos;
        unsigned int sh = bsort_priv_ilog2_size(len) + 1u;
        modulus = (sh >= (sizeof(size_t) * 8u)) ? SIZE_MAX : ((size_t)1u << sh);
        pos = lo + (len / 4u) * 2u;
        for (size_t k = 0u; k < 3u; ++k) {
            size_t other;
            rng ^= rng << 13u;
            rng ^= rng >> 7u;
            rng ^= rng << 17u;
            other = (size_t)(rng & (uint64_t)(modulus - 1u));
            if (other >= len) {
                other -= len;
            }
            bsort_priv_swap_bytes(
                base + (pos - 1u + k) * elem_size,
                base + (lo + other) * elem_size,
                elem_size);
        }
    }
}

static size_t bsort_priv_pdq_partition_right(
    uint8_t     *base,
    size_t       lo,
    size_t       hi,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx,
    bool        *out_already_partitioned)
{
    uint8_t *piv   = base + lo * elem_size;
    size_t   first = lo + 1u;
    size_t   last  = hi;
    size_t   pivot_pos;

    while (first < hi && cmp(base + first * elem_size, piv, ctx) < 0) {
        first++;
    }
    while (first < last && cmp(base + (last - 1u) * elem_size, piv, ctx) >= 0) {
        last--;
    }
    *out_already_partitioned = (first >= last);

    while (first < last) {
        bsort_priv_swap_bytes(
            base + first * elem_size,
            base + (last - 1u) * elem_size,
            elem_size);
        first++;
        last--;
        while (first < last && cmp(base + first * elem_size, piv, ctx) < 0) {
            first++;
        }
        while (first < last && cmp(base + (last - 1u) * elem_size, piv, ctx) >= 0) {
            last--;
        }
    }

    pivot_pos = first - 1u;
    bsort_priv_swap_bytes(piv, base + pivot_pos * elem_size, elem_size);
    return pivot_pos;
}

static size_t bsort_priv_pdq_partition_left(
    uint8_t     *base,
    size_t       lo,
    size_t       hi,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx)
{
    uint8_t *piv   = base + lo * elem_size;
    size_t   first = lo + 1u;
    size_t   last  = hi - 1u;
    size_t   pivot_pos;

    for (;;) {
        while (first <= last && cmp(piv, base + first * elem_size, ctx) >= 0) {
            first++;
        }
        while (first <= last && cmp(piv, base + last * elem_size, ctx) < 0) {
            last--;
        }
        if (first >= last) {
            break;
        }
        bsort_priv_swap_bytes(
            base + first * elem_size,
            base + last * elem_size,
            elem_size);
        first++;
        last--;
    }

    pivot_pos = first - 1u;
    bsort_priv_swap_bytes(piv, base + pivot_pos * elem_size, elem_size);
    return pivot_pos;
}

BSORT_API bsort_err_t bsort_pdqsort(
    void        *base,
    size_t       count,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx)
{
    bsort_priv_pdq_frame_t stack[BSORT_PRIV_PDQ_MAX_STACK];
    size_t                 sp = 0u;
    uint8_t               *bytes;
    size_t                 lo;
    size_t                 hi;
    unsigned int           bad_allowed;
    bool                   leftmost;

    if (elem_size == 0u || !cmp) {
        return BSORT_ERR_INVALID_ARG;
    }
    if (count == 0u) {
        return BSORT_OK;
    }
    if (!base) {
        return BSORT_ERR_INVALID_ARG;
    }
    if (count == 1u) {
        return BSORT_OK;
    }

    bytes       = (uint8_t *)base;
    lo          = 0u;
    hi          = count;
    bad_allowed = bsort_priv_ilog2_size(count) + 1u;
    leftmost    = true;

    for (;;) {
        for (;;) {
            size_t len = hi - lo;
            size_t s2  = len / 2u;
            size_t pivot_pos;
            size_t l_size;
            size_t r_size;
            bool   already_partitioned;
            bool   highly_unbalanced;

            if (len < BSORT_PRIV_PDQ_INSERT_LIMIT) {
                bsort_priv_pdq_insertion_sort(bytes, lo, hi, elem_size, cmp, ctx);
                break;
            }

            if (len > BSORT_PRIV_PDQ_NINTHER_LIMIT) {
                bsort_priv_pdq_sort3(
                    bytes + lo * elem_size,
                    bytes + (lo + s2) * elem_size,
                    bytes + (hi - 1u) * elem_size,
                    elem_size, cmp, ctx);
                bsort_priv_pdq_sort3(
                    bytes + (lo + 1u) * elem_size,
                    bytes + (lo + s2 - 1u) * elem_size,
                    bytes + (hi - 2u) * elem_size,
                    elem_size, cmp, ctx);
                bsort_priv_pdq_sort3(
                    bytes + (lo + 2u) * elem_size,
                    bytes + (lo + s2 + 1u) * elem_size,
                    bytes + (hi - 3u) * elem_size,
                    elem_size, cmp, ctx);
                bsort_priv_pdq_sort3(
                    bytes + (lo + s2 - 1u) * elem_size,
                    bytes + (lo + s2) * elem_size,
                    bytes + (lo + s2 + 1u) * elem_size,
                    elem_size, cmp, ctx);
                bsort_priv_swap_bytes(
                    bytes + lo * elem_size,
                    bytes + (lo + s2) * elem_size,
                    elem_size);
            } else {
                bsort_priv_pdq_sort3(
                    bytes + (lo + s2) * elem_size,
                    bytes + lo * elem_size,
                    bytes + (hi - 1u) * elem_size,
                    elem_size, cmp, ctx);
            }

            /* Equal-key fast path (`partition_left`) */
            if (!leftmost &&
                cmp(bytes + (lo - 1u) * elem_size, bytes + lo * elem_size, ctx) >= 0)
            {
                pivot_pos = bsort_priv_pdq_partition_left(bytes, lo, hi, elem_size, cmp, ctx);
                lo = pivot_pos + 1u;
                continue;
            }

            pivot_pos = bsort_priv_pdq_partition_right(
                bytes, lo, hi, elem_size, cmp, ctx, &already_partitioned);

            l_size = pivot_pos - lo;
            r_size = hi - (pivot_pos + 1u);
            highly_unbalanced = (l_size < len / 8u) || (r_size < len / 8u);

            if (highly_unbalanced) {
                if (bad_allowed <= 1u) {
                    bsort_priv_pdq_heapsort(bytes + lo * elem_size, len, elem_size, cmp, ctx);
                    break;
                }
                bad_allowed--;
                if (l_size >= BSORT_PRIV_PDQ_INSERT_LIMIT) {
                    bsort_priv_pdq_break_patterns(bytes, lo, pivot_pos, elem_size);
                }
                if (r_size >= BSORT_PRIV_PDQ_INSERT_LIMIT) {
                    bsort_priv_pdq_break_patterns(bytes, pivot_pos + 1u, hi, elem_size);
                }
            } else if (already_partitioned) {
                bool l_done = bsort_priv_pdq_partial_insertion_sort(
                    bytes, lo, pivot_pos, elem_size, cmp, ctx);
                bool r_done = bsort_priv_pdq_partial_insertion_sort(
                    bytes, pivot_pos + 1u, hi, elem_size, cmp, ctx);
                if (l_done && r_done) {
                    break;
                }
                if (l_done) {
                    lo       = pivot_pos + 1u;
                    leftmost = false;
                    continue;
                }
                if (r_done) {
                    hi = pivot_pos;
                    continue;
                }
            }

            /* Push larger partition onto explicit stack; tail-loop on smaller */
            if (l_size < r_size) {
                if (r_size > 1u && sp < BSORT_PRIV_PDQ_MAX_STACK) {
                    stack[sp].lo          = pivot_pos + 1u;
                    stack[sp].hi          = hi;
                    stack[sp].bad_allowed = bad_allowed;
                    stack[sp].leftmost    = false;
                    sp++;
                }
                hi = pivot_pos;
            } else {
                if (l_size > 1u && sp < BSORT_PRIV_PDQ_MAX_STACK) {
                    stack[sp].lo          = lo;
                    stack[sp].hi          = pivot_pos;
                    stack[sp].bad_allowed = bad_allowed;
                    stack[sp].leftmost    = leftmost;
                    sp++;
                }
                lo       = pivot_pos + 1u;
                leftmost = false;
            }
        }

        if (sp == 0u) {
            break;
        }
        sp--;
        lo          = stack[sp].lo;
        hi          = stack[sp].hi;
        bad_allowed = stack[sp].bad_allowed;
        leftmost    = stack[sp].leftmost;
    }

    return BSORT_OK;
}

/* =========================================================================
 * 2. Specialized Typed Branchless `pdqsort` Fast Paths
 * ========================================================================= */

#define BSORT_PRIV_SCALAR_LT(a, b) ((a) < (b))
#define BSORT_PRIV_F32_LT(a, b)    (bsort_priv_f32_total_key(a) < bsort_priv_f32_total_key(b))
#define BSORT_PRIV_F64_LT(a, b)    (bsort_priv_f64_total_key(a) < bsort_priv_f64_total_key(b))

#define BSORT_PRIV_DEFINE_TYPED_PDQSORT(SUFFIX, TYPE, LT_EXPR)                         \
static void bsort_priv_tpdq_insert_##SUFFIX(TYPE *arr, size_t lo, size_t hi) {         \
    for (size_t i = lo + 1u; i < hi; ++i) {                                            \
        TYPE   val = arr[i];                                                           \
        size_t j   = i;                                                                \
        if (!LT_EXPR(val, arr[i - 1u])) {                                              \
            continue;                                                                  \
        }                                                                              \
        do {                                                                           \
            arr[j] = arr[j - 1u];                                                      \
            j--;                                                                       \
        } while (j > lo && LT_EXPR(val, arr[j - 1u]));                                 \
        arr[j] = val;                                                                  \
    }                                                                                  \
}                                                                                      \
                                                                                       \
static bool bsort_priv_tpdq_partial_insert_##SUFFIX(TYPE *arr, size_t lo, size_t hi) { \
    size_t moves = 0u;                                                                 \
    for (size_t i = lo + 1u; i < hi; ++i) {                                            \
        TYPE   val = arr[i];                                                           \
        size_t j   = i;                                                                \
        if (!LT_EXPR(val, arr[i - 1u])) {                                              \
            continue;                                                                  \
        }                                                                              \
        if (moves >= BSORT_PRIV_PDQ_PARTIAL_MOVES) {                                   \
            return false;                                                              \
        }                                                                              \
        do {                                                                           \
            arr[j] = arr[j - 1u];                                                      \
            j--;                                                                       \
            moves++;                                                                   \
        } while (j > lo && LT_EXPR(val, arr[j - 1u]));                                 \
        arr[j] = val;                                                                  \
        if (moves > BSORT_PRIV_PDQ_PARTIAL_MOVES) {                                    \
            return false;                                                              \
        }                                                                              \
    }                                                                                  \
    return true;                                                                       \
}                                                                                      \
                                                                                       \
static void bsort_priv_tpdq_sift_down_##SUFFIX(TYPE *sub, size_t root, size_t len) {   \
    TYPE val = sub[root];                                                              \
    for (;;) {                                                                         \
        size_t child = 2u * root + 1u;                                                 \
        if (child >= len) {                                                            \
            break;                                                                     \
        }                                                                              \
        if (child + 1u < len && LT_EXPR(sub[child], sub[child + 1u])) {                \
            child++;                                                                   \
        }                                                                              \
        if (!LT_EXPR(val, sub[child])) {                                               \
            break;                                                                     \
        }                                                                              \
        sub[root] = sub[child];                                                        \
        root      = child;                                                             \
    }                                                                                  \
    sub[root] = val;                                                                   \
}                                                                                      \
                                                                                       \
static void bsort_priv_tpdq_heapsort_##SUFFIX(TYPE *sub, size_t len) {                 \
    if (len <= 1u) {                                                                   \
        return;                                                                        \
    }                                                                                  \
    for (size_t i = len / 2u; i > 0u; --i) {                                           \
        bsort_priv_tpdq_sift_down_##SUFFIX(sub, i - 1u, len);                          \
    }                                                                                  \
    for (size_t i = len - 1u; i > 0u; --i) {                                           \
        TYPE sw = sub[0];                                                              \
        sub[0]  = sub[i];                                                              \
        sub[i]  = sw;                                                                  \
        bsort_priv_tpdq_sift_down_##SUFFIX(sub, 0u, i);                                \
    }                                                                                  \
}                                                                                      \
                                                                                       \
static inline void bsort_priv_tpdq_sort2_##SUFFIX(TYPE *a, TYPE *b) {                  \
    if (LT_EXPR(*b, *a)) {                                                             \
        TYPE sw = *a;                                                                  \
        *a      = *b;                                                                  \
        *b      = sw;                                                                  \
    }                                                                                  \
}                                                                                      \
                                                                                       \
static inline void bsort_priv_tpdq_sort3_##SUFFIX(TYPE *a, TYPE *b, TYPE *c) {         \
    bsort_priv_tpdq_sort2_##SUFFIX(a, b);                                              \
    bsort_priv_tpdq_sort2_##SUFFIX(b, c);                                              \
    bsort_priv_tpdq_sort2_##SUFFIX(a, b);                                              \
}                                                                                      \
                                                                                       \
static void bsort_priv_tpdq_break_patterns_##SUFFIX(TYPE *arr, size_t lo, size_t hi) { \
    size_t len = hi - lo;                                                              \
    if (len >= 8u) {                                                                   \
        uint64_t     rng  = (uint64_t)len;                                             \
        unsigned int sh   = bsort_priv_ilog2_size(len) + 1u;                           \
        size_t       modu = (sh >= (sizeof(size_t) * 8u))                              \
                          ? SIZE_MAX : ((size_t)1u << sh);                             \
        size_t       pos  = lo + (len / 4u) * 2u;                                      \
        for (size_t k = 0u; k < 3u; ++k) {                                             \
            size_t other;                                                              \
            TYPE   sw;                                                                 \
            rng  ^= rng << 13u;                                                        \
            rng  ^= rng >> 7u;                                                         \
            rng  ^= rng << 17u;                                                        \
            other = (size_t)(rng & (uint64_t)(modu - 1u));                             \
            if (other >= len) {                                                        \
                other -= len;                                                          \
            }                                                                          \
            sw                  = arr[pos - 1u + k];                                   \
            arr[pos - 1u + k]   = arr[lo + other];                                     \
            arr[lo + other]     = sw;                                                  \
        }                                                                              \
    }                                                                                  \
}                                                                                      \
                                                                                       \
static size_t bsort_priv_tpdq_part_right_##SUFFIX(                                     \
    TYPE  *arr,                                                                        \
    size_t lo,                                                                         \
    size_t hi,                                                                         \
    bool  *out_already_partitioned)                                                    \
{                                                                                      \
    TYPE   piv   = arr[lo];                                                            \
    size_t first = lo + 1u;                                                            \
    size_t last  = hi;                                                                 \
    size_t pivot_pos;                                                                  \
                                                                                       \
    while (first < hi && LT_EXPR(arr[first], piv)) {                                   \
        first++;                                                                       \
    }                                                                                  \
    while (first < last && !LT_EXPR(arr[last - 1u], piv)) {                            \
        last--;                                                                        \
    }                                                                                  \
    *out_already_partitioned = (first >= last);                                        \
                                                                                       \
    if (!*out_already_partitioned) {                                                   \
        unsigned char offsets_l[BSORT_PRIV_PDQ_BLOCK_SIZE];                            \
        unsigned char offsets_r[BSORT_PRIV_PDQ_BLOCK_SIZE];                            \
        size_t        num_l   = 0u;                                                    \
        size_t        num_r   = 0u;                                                    \
        size_t        start_l = 0u;                                                    \
        size_t        start_r = 0u;                                                    \
        TYPE          sw0     = arr[first];                                            \
        arr[first]            = arr[last - 1u];                                        \
        arr[last - 1u]        = sw0;                                                   \
        first++;                                                                       \
        last--;                                                                        \
                                                                                       \
        while ((last - first) >= (2u * BSORT_PRIV_PDQ_BLOCK_SIZE)) {                   \
            size_t num;                                                                \
            if (num_l == 0u) {                                                         \
                start_l = 0u;                                                          \
                for (unsigned char bi = 0u; bi < BSORT_PRIV_PDQ_BLOCK_SIZE;) {         \
                    offsets_l[num_l] = bi;                                             \
                    num_l += (size_t)(!LT_EXPR(arr[first + bi], piv));                 \
                    bi++;                                                              \
                    offsets_l[num_l] = bi;                                             \
                    num_l += (size_t)(!LT_EXPR(arr[first + bi], piv));                 \
                    bi++;                                                              \
                    offsets_l[num_l] = bi;                                             \
                    num_l += (size_t)(!LT_EXPR(arr[first + bi], piv));                 \
                    bi++;                                                              \
                    offsets_l[num_l] = bi;                                             \
                    num_l += (size_t)(!LT_EXPR(arr[first + bi], piv));                 \
                    bi++;                                                              \
                }                                                                      \
            }                                                                          \
            if (num_r == 0u) {                                                         \
                start_r = 0u;                                                          \
                for (unsigned char bi = 0u; bi < BSORT_PRIV_PDQ_BLOCK_SIZE;) {         \
                    offsets_r[num_r] = bi;                                             \
                    num_r += (size_t)(LT_EXPR(arr[last - 1u - bi], piv));              \
                    bi++;                                                              \
                    offsets_r[num_r] = bi;                                             \
                    num_r += (size_t)(LT_EXPR(arr[last - 1u - bi], piv));              \
                    bi++;                                                              \
                    offsets_r[num_r] = bi;                                             \
                    num_r += (size_t)(LT_EXPR(arr[last - 1u - bi], piv));              \
                    bi++;                                                              \
                    offsets_r[num_r] = bi;                                             \
                    num_r += (size_t)(LT_EXPR(arr[last - 1u - bi], piv));              \
                    bi++;                                                              \
                }                                                                      \
            }                                                                          \
            num = (num_l < num_r) ? num_l : num_r;                                     \
            if (num > 0u) {                                                            \
                TYPE ctmp = arr[first + offsets_l[start_l]];                           \
                arr[first + offsets_l[start_l]] =                                      \
                    arr[last - 1u - offsets_r[start_r]];                               \
                for (size_t k = 1u; k < num; ++k) {                                    \
                    arr[last - 1u - offsets_r[start_r + k - 1u]] =                     \
                        arr[first + offsets_l[start_l + k]];                           \
                    arr[first + offsets_l[start_l + k]] =                              \
                        arr[last - 1u - offsets_r[start_r + k]];                       \
                }                                                                      \
                arr[last - 1u - offsets_r[start_r + num - 1u]] = ctmp;                 \
            }                                                                          \
            num_l -= num;                                                              \
            num_r -= num;                                                              \
            if (num_l == 0u) {                                                         \
                first += BSORT_PRIV_PDQ_BLOCK_SIZE;                                    \
            } else {                                                                   \
                start_l += num;                                                        \
            }                                                                          \
            if (num_r == 0u) {                                                         \
                last -= BSORT_PRIV_PDQ_BLOCK_SIZE;                                     \
            } else {                                                                   \
                start_r += num;                                                        \
            }                                                                          \
        }                                                                              \
        if (num_l > 0u) {                                                              \
            first += (size_t)offsets_l[start_l];                                       \
        }                                                                              \
        if (num_r > 0u) {                                                              \
            last -= (size_t)offsets_r[start_r];                                        \
        }                                                                              \
        for (;;) {                                                                     \
            TYPE sw;                                                                   \
            while (first < last && LT_EXPR(arr[first], piv)) {                         \
                first++;                                                               \
            }                                                                          \
            while (first < last && !LT_EXPR(arr[last - 1u], piv)) {                    \
                last--;                                                                \
            }                                                                          \
            if (first >= last) {                                                       \
                break;                                                                 \
            }                                                                          \
            sw             = arr[first];                                               \
            arr[first]     = arr[last - 1u];                                           \
            arr[last - 1u] = sw;                                                       \
            first++;                                                                   \
            last--;                                                                    \
        }                                                                              \
    }                                                                                  \
                                                                                       \
    pivot_pos      = first - 1u;                                                       \
    arr[lo]        = arr[pivot_pos];                                                   \
    arr[pivot_pos] = piv;                                                              \
    return pivot_pos;                                                                  \
}                                                                                      \
                                                                                       \
static size_t bsort_priv_tpdq_part_left_##SUFFIX(TYPE *arr, size_t lo, size_t hi) {    \
    TYPE   piv   = arr[lo];                                                            \
    size_t first = lo + 1u;                                                            \
    size_t last  = hi - 1u;                                                            \
    size_t pivot_pos;                                                                  \
    for (;;) {                                                                         \
        TYPE sw;                                                                       \
        while (first <= last && !LT_EXPR(piv, arr[first])) {                           \
            first++;                                                                   \
        }                                                                              \
        while (first <= last && LT_EXPR(piv, arr[last])) {                             \
            last--;                                                                    \
        }                                                                              \
        if (first >= last) {                                                           \
            break;                                                                     \
        }                                                                              \
        sw         = arr[first];                                                       \
        arr[first] = arr[last];                                                        \
        arr[last]  = sw;                                                               \
        first++;                                                                       \
        last--;                                                                        \
    }                                                                                  \
    pivot_pos      = first - 1u;                                                       \
    arr[lo]        = arr[pivot_pos];                                                   \
    arr[pivot_pos] = piv;                                                              \
    return pivot_pos;                                                                  \
}                                                                                      \
                                                                                       \
BSORT_API bsort_err_t bsort_pdqsort_##SUFFIX(TYPE *arr, size_t count) {                \
    bsort_priv_pdq_frame_t stack[BSORT_PRIV_PDQ_MAX_STACK];                            \
    size_t                 sp = 0u;                                                    \
    size_t                 lo;                                                         \
    size_t                 hi;                                                         \
    unsigned int           bad_allowed;                                                \
    bool                   leftmost;                                                   \
                                                                                       \
    if (count == 0u) {                                                                 \
        return BSORT_OK;                                                               \
    }                                                                                  \
    if (!arr) {                                                                        \
        return BSORT_ERR_INVALID_ARG;                                                  \
    }                                                                                  \
    if (count == 1u) {                                                                 \
        return BSORT_OK;                                                               \
    }                                                                                  \
                                                                                       \
    lo          = 0u;                                                                  \
    hi          = count;                                                               \
    bad_allowed = bsort_priv_ilog2_size(count) + 1u;                                   \
    leftmost    = true;                                                                \
                                                                                       \
    for (;;) {                                                                         \
        for (;;) {                                                                     \
            size_t len = hi - lo;                                                      \
            size_t s2  = len / 2u;                                                     \
            size_t pivot_pos;                                                          \
            size_t l_size;                                                             \
            size_t r_size;                                                             \
            bool   already_partitioned;                                                \
            bool   highly_unbalanced;                                                  \
                                                                                       \
            if (len < BSORT_PRIV_PDQ_INSERT_LIMIT) {                                   \
                bsort_priv_tpdq_insert_##SUFFIX(arr, lo, hi);                          \
                break;                                                                 \
            }                                                                          \
            if (len > BSORT_PRIV_PDQ_NINTHER_LIMIT) {                                  \
                TYPE sw;                                                               \
                bsort_priv_tpdq_sort3_##SUFFIX(&arr[lo], &arr[lo + s2], &arr[hi - 1u]);\
                bsort_priv_tpdq_sort3_##SUFFIX(                                        \
                    &arr[lo + 1u], &arr[lo + s2 - 1u], &arr[hi - 2u]);                 \
                bsort_priv_tpdq_sort3_##SUFFIX(                                        \
                    &arr[lo + 2u], &arr[lo + s2 + 1u], &arr[hi - 3u]);                 \
                bsort_priv_tpdq_sort3_##SUFFIX(                                        \
                    &arr[lo + s2 - 1u], &arr[lo + s2], &arr[lo + s2 + 1u]);            \
                sw           = arr[lo];                                                \
                arr[lo]      = arr[lo + s2];                                           \
                arr[lo + s2] = sw;                                                     \
            } else {                                                                   \
                bsort_priv_tpdq_sort3_##SUFFIX(&arr[lo + s2], &arr[lo], &arr[hi - 1u]);\
            }                                                                          \
                                                                                       \
            if (!leftmost && !LT_EXPR(arr[lo - 1u], arr[lo])) {                        \
                pivot_pos = bsort_priv_tpdq_part_left_##SUFFIX(arr, lo, hi);           \
                lo        = pivot_pos + 1u;                                            \
                continue;                                                              \
            }                                                                          \
                                                                                       \
            pivot_pos = bsort_priv_tpdq_part_right_##SUFFIX(                           \
                arr, lo, hi, &already_partitioned);                                    \
            l_size = pivot_pos - lo;                                                   \
            r_size = hi - (pivot_pos + 1u);                                            \
            highly_unbalanced = (l_size < len / 8u) || (r_size < len / 8u);            \
                                                                                       \
            if (highly_unbalanced) {                                                   \
                if (bad_allowed <= 1u) {                                               \
                    bsort_priv_tpdq_heapsort_##SUFFIX(arr + lo, len);                  \
                    break;                                                             \
                }                                                                      \
                bad_allowed--;                                                         \
                if (l_size >= BSORT_PRIV_PDQ_INSERT_LIMIT) {                           \
                    bsort_priv_tpdq_break_patterns_##SUFFIX(arr, lo, pivot_pos);       \
                }                                                                      \
                if (r_size >= BSORT_PRIV_PDQ_INSERT_LIMIT) {                           \
                    bsort_priv_tpdq_break_patterns_##SUFFIX(arr, pivot_pos + 1u, hi);  \
                }                                                                      \
            } else if (already_partitioned) {                                          \
                bool l_done = bsort_priv_tpdq_partial_insert_##SUFFIX(                 \
                    arr, lo, pivot_pos);                                               \
                bool r_done = bsort_priv_tpdq_partial_insert_##SUFFIX(                 \
                    arr, pivot_pos + 1u, hi);                                          \
                if (l_done && r_done) {                                                \
                    break;                                                             \
                }                                                                      \
                if (l_done) {                                                          \
                    lo       = pivot_pos + 1u;                                         \
                    leftmost = false;                                                  \
                    continue;                                                          \
                }                                                                      \
                if (r_done) {                                                          \
                    hi = pivot_pos;                                                    \
                    continue;                                                          \
                }                                                                      \
            }                                                                          \
                                                                                       \
            if (l_size < r_size) {                                                     \
                if (r_size > 1u && sp < BSORT_PRIV_PDQ_MAX_STACK) {                    \
                    stack[sp].lo          = pivot_pos + 1u;                            \
                    stack[sp].hi          = hi;                                        \
                    stack[sp].bad_allowed = bad_allowed;                               \
                    stack[sp].leftmost    = false;                                     \
                    sp++;                                                              \
                }                                                                      \
                hi = pivot_pos;                                                        \
            } else {                                                                   \
                if (l_size > 1u && sp < BSORT_PRIV_PDQ_MAX_STACK) {                    \
                    stack[sp].lo          = lo;                                        \
                    stack[sp].hi          = pivot_pos;                                 \
                    stack[sp].bad_allowed = bad_allowed;                               \
                    stack[sp].leftmost    = leftmost;                                  \
                    sp++;                                                              \
                }                                                                      \
                lo       = pivot_pos + 1u;                                             \
                leftmost = false;                                                      \
            }                                                                          \
        }                                                                              \
                                                                                       \
        if (sp == 0u) {                                                                \
            break;                                                                     \
        }                                                                              \
        sp--;                                                                          \
        lo          = stack[sp].lo;                                                    \
        hi          = stack[sp].hi;                                                    \
        bad_allowed = stack[sp].bad_allowed;                                           \
        leftmost    = stack[sp].leftmost;                                              \
    }                                                                                  \
                                                                                       \
    return BSORT_OK;                                                                   \
}

BSORT_PRIV_DEFINE_TYPED_PDQSORT(i32, int32_t,  BSORT_PRIV_SCALAR_LT)
BSORT_PRIV_DEFINE_TYPED_PDQSORT(u32, uint32_t, BSORT_PRIV_SCALAR_LT)
BSORT_PRIV_DEFINE_TYPED_PDQSORT(i64, int64_t,  BSORT_PRIV_SCALAR_LT)
BSORT_PRIV_DEFINE_TYPED_PDQSORT(u64, uint64_t, BSORT_PRIV_SCALAR_LT)
BSORT_PRIV_DEFINE_TYPED_PDQSORT(f32, float,    BSORT_PRIV_F32_LT)
BSORT_PRIV_DEFINE_TYPED_PDQSORT(f64, double,   BSORT_PRIV_F64_LT)
