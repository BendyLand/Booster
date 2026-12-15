/*
 * bsort_spreadsort.c - Hybrid MSB Radix + Comparison Spreadsort (Steven Ross)
 *
 * Implements:
 *   - Integer Spreadsort: `bsort_spreadsort_u32`, `bsort_spreadsort_i32`,
 *     `bsort_spreadsort_u64`, `bsort_spreadsort_i64`, `bsort_spreadsort_by_u64`
 *   - Float Spreadsort:   `bsort_spreadsort_f32`, `bsort_spreadsort_f64`
 *   - String Spreadsort:  `bsort_spreadsort_cstr`, `bsort_spreadsort_by_str`
 */

#include "bsort_internal.h"

#define BSORT_PRIV_SPREAD_MIN_COUNT  64u
#define BSORT_PRIV_SPREAD_MAX_BINS   2052u
#define BSORT_PRIV_SPREAD_MAX_PASSES 8u
#define BSORT_PRIV_SPREAD_INIT_STACK 256u

#define BSORT_PRIV_STR_MIN_COUNT     32u
#define BSORT_PRIV_STR_NUM_BINS      257u
#define BSORT_PRIV_STR_MAX_DEPTH     512u

typedef struct bsort_priv_spread_task {
    size_t       off;
    size_t       len;
    unsigned int pass;
} bsort_priv_spread_task_t;

typedef struct bsort_priv_str_task {
    size_t off;
    size_t len;
    size_t depth;
} bsort_priv_str_task_t;

typedef struct bsort_priv_spread_ws {
    bsort_alloc_t            *alloc;
    size_t                   *bin_start;
    size_t                   *bin_cur;
    bsort_priv_spread_task_t *tasks;
    size_t                    task_cap;
    size_t                    task_len;
} bsort_priv_spread_ws_t;

static bsort_err_t bsort_priv_spread_ws_init(
    bsort_priv_spread_ws_t *ws,
    size_t                  max_bins,
    bsort_alloc_t          *user_alloc)
{
    bsort_alloc_t *a = bsort_priv_resolve_alloc(user_alloc);
    memset(ws, 0, sizeof(*ws));
    ws->alloc     = a;
    ws->bin_start = (size_t *)bsort_priv_alloc(a, (max_bins + 1u) * sizeof(size_t));
    ws->bin_cur   = (size_t *)bsort_priv_alloc(a, (max_bins + 1u) * sizeof(size_t));
    ws->tasks     = (bsort_priv_spread_task_t *)bsort_priv_alloc(
        a, BSORT_PRIV_SPREAD_INIT_STACK * sizeof(bsort_priv_spread_task_t));
    if (!ws->bin_start || !ws->bin_cur || !ws->tasks) {
        bsort_priv_free(a, ws->bin_start, (max_bins + 1u) * sizeof(size_t));
        bsort_priv_free(a, ws->bin_cur, (max_bins + 1u) * sizeof(size_t));
        bsort_priv_free(
            a, ws->tasks, BSORT_PRIV_SPREAD_INIT_STACK * sizeof(bsort_priv_spread_task_t));
        memset(ws, 0, sizeof(*ws));
        return BSORT_ERR_OOM;
    }
    ws->task_cap = BSORT_PRIV_SPREAD_INIT_STACK;
    ws->task_len = 0u;
    return BSORT_OK;
}

static void bsort_priv_spread_ws_destroy(bsort_priv_spread_ws_t *ws, size_t max_bins) {
    if (!ws->alloc) {
        return;
    }
    bsort_priv_free(ws->alloc, ws->bin_start, (max_bins + 1u) * sizeof(size_t));
    bsort_priv_free(ws->alloc, ws->bin_cur, (max_bins + 1u) * sizeof(size_t));
    bsort_priv_free(
        ws->alloc, ws->tasks, ws->task_cap * sizeof(bsort_priv_spread_task_t));
    memset(ws, 0, sizeof(*ws));
}

static bsort_err_t bsort_priv_spread_ws_push(
    bsort_priv_spread_ws_t *ws,
    size_t                  off,
    size_t                  len,
    unsigned int            pass)
{
    if (ws->task_len == ws->task_cap) {
        size_t                    new_cap = ws->task_cap * 2u;
        size_t                    new_bytes;
        bsort_priv_spread_task_t * grown;
        if (bsort_priv_mul_overflow(new_cap, sizeof(bsort_priv_spread_task_t), &new_bytes)) {
            return BSORT_ERR_OOM;
        }
        grown = (bsort_priv_spread_task_t *)bsort_priv_alloc(ws->alloc, new_bytes);
        if (!grown) {
            return BSORT_ERR_OOM;
        }
        memcpy(grown, ws->tasks, ws->task_len * sizeof(bsort_priv_spread_task_t));
        bsort_priv_free(
            ws->alloc, ws->tasks, ws->task_cap * sizeof(bsort_priv_spread_task_t));
        ws->tasks    = grown;
        ws->task_cap = new_cap;
    }
    ws->tasks[ws->task_len].off  = off;
    ws->tasks[ws->task_len].len  = len;
    ws->tasks[ws->task_len].pass = pass;
    ws->task_len++;
    return BSORT_OK;
}

/*
 * Computes adaptive MSB radix shift (`8..11` bits per pass when `log_range > 11`,
 * or exact pigeonhole `shift = 0` when `log_range <= 11`).
 * Returns false if sparse key density favors comparison fallback (`pdqsort`).
 */
static bool bsort_priv_spread_pick_shift(
    uint64_t      min_u,
    uint64_t      max_u,
    size_t        len,
    unsigned int  pass,
    unsigned int *out_shift)
{
    uint64_t     diff      = max_u - min_u;
    unsigned int log_range = bsort_priv_ilog2_u64(diff) + 1u;
    unsigned int log_n     = bsort_priv_ilog2_size(len);
    unsigned int target_bits;

    if (pass >= BSORT_PRIV_SPREAD_MAX_PASSES) {
        return false;
    }
    if (log_range <= 11u) {
        *out_shift = 0u;
        return true;
    }
    /* Sparse key-range vs element-count comparison threshold */
    if (len < 2048u && log_range > (log_n * 6u)) {
        return false;
    }
    if (log_n <= 10u) {
        target_bits = 8u;
    } else if (log_n == 11u) {
        target_bits = 9u;
    } else if (log_n == 12u) {
        target_bits = 10u;
    } else {
        target_bits = 11u;
    }
    *out_shift = log_range - target_bits;
    return true;
}

/* =========================================================================
 * 1. Typed Scalar Integer & Float Spreadsort Template
 * ========================================================================= */

#define BSORT_PRIV_KEY_U32(x) ((uint64_t)(uint32_t)(x))
#define BSORT_PRIV_KEY_I32(x) ((uint64_t)((uint32_t)(x) ^ 0x80000000u))
#define BSORT_PRIV_KEY_U64(x) ((uint64_t)(x))
#define BSORT_PRIV_KEY_I64(x) (((uint64_t)(x)) ^ 0x8000000000000000ull)
#define BSORT_PRIV_KEY_F32(x) ((uint64_t)bsort_priv_f32_non_nan_key(x))
#define BSORT_PRIV_KEY_F64(x) (bsort_priv_f64_non_nan_key(x))

#define BSORT_PRIV_DEFINE_SCALAR_SPREADSORT(SUFFIX, TYPE, KEY_EXPR, PDQ_FN)             \
static bsort_err_t bsort_priv_spread_core_##SUFFIX(                                     \
    TYPE          *arr,                                                                 \
    size_t         count,                                                               \
    bsort_alloc_t *alloc)                                                               \
{                                                                                       \
    bsort_priv_spread_ws_t ws;                                                          \
    bsort_err_t            err;                                                         \
                                                                                        \
    if (count < BSORT_PRIV_SPREAD_MIN_COUNT) {                                          \
        return PDQ_FN(arr, count);                                                      \
    }                                                                                   \
                                                                                        \
    err = bsort_priv_spread_ws_init(&ws, BSORT_PRIV_SPREAD_MAX_BINS, alloc);            \
    if (err != BSORT_OK) {                                                              \
        return err;                                                                     \
    }                                                                                   \
    err = bsort_priv_spread_ws_push(&ws, 0u, count, 0u);                                \
    if (err != BSORT_OK) {                                                              \
        bsort_priv_spread_ws_destroy(&ws, BSORT_PRIV_SPREAD_MAX_BINS);                  \
        return err;                                                                     \
    }                                                                                   \
                                                                                        \
    while (ws.task_len > 0u) {                                                          \
        bsort_priv_spread_task_t cur = ws.tasks[--ws.task_len];                         \
        TYPE                    *sub = arr + cur.off;                                   \
        size_t                   len = cur.len;                                         \
        uint64_t                 min_u;                                                 \
        uint64_t                 max_u;                                                 \
        uint64_t                 prev_u;                                                \
        bool                     sorted = true;                                         \
        unsigned int             shift  = 0u;                                           \
        uint64_t                 min_sh;                                                \
        size_t                   bin_count;                                             \
        size_t                   acc;                                                   \
                                                                                        \
        if (len < BSORT_PRIV_SPREAD_MIN_COUNT) {                                        \
            PDQ_FN(sub, len);                                                           \
            continue;                                                                   \
        }                                                                               \
                                                                                        \
        min_u  = KEY_EXPR(sub[0]);                                                      \
        max_u  = min_u;                                                                 \
        prev_u = min_u;                                                                 \
        for (size_t i = 1u; i < len; ++i) {                                             \
            uint64_t ku = KEY_EXPR(sub[i]);                                             \
            if (ku < prev_u) {                                                          \
                sorted = false;                                                         \
            }                                                                           \
            if (ku < min_u) {                                                           \
                min_u = ku;                                                             \
            } else if (ku > max_u) {                                                    \
                max_u = ku;                                                             \
            }                                                                           \
            prev_u = ku;                                                                \
        }                                                                               \
        if (sorted || min_u == max_u) {                                                 \
            continue;                                                                   \
        }                                                                               \
                                                                                        \
        if (!bsort_priv_spread_pick_shift(min_u, max_u, len, cur.pass, &shift)) {       \
            PDQ_FN(sub, len);                                                           \
            continue;                                                                   \
        }                                                                               \
                                                                                        \
        min_sh    = min_u >> shift;                                                     \
        bin_count = (size_t)((max_u >> shift) - min_sh) + 1u;                           \
        if (bin_count <= 1u || bin_count > BSORT_PRIV_SPREAD_MAX_BINS) {                \
            PDQ_FN(sub, len);                                                           \
            continue;                                                                   \
        }                                                                               \
                                                                                        \
        memset(ws.bin_cur, 0, bin_count * sizeof(size_t));                              \
        for (size_t i = 0u; i < len; ++i) {                                             \
            size_t b = (size_t)((KEY_EXPR(sub[i]) >> shift) - min_sh);                  \
            ws.bin_cur[b]++;                                                            \
        }                                                                               \
                                                                                        \
        acc = 0u;                                                                       \
        for (size_t b = 0u; b < bin_count; ++b) {                                       \
            size_t cnt      = ws.bin_cur[b];                                            \
            ws.bin_start[b] = acc;                                                      \
            ws.bin_cur[b]   = acc;                                                      \
            acc            += cnt;                                                      \
        }                                                                               \
        ws.bin_start[bin_count] = len;                                                  \
                                                                                        \
        /* In-place American Flag cycle-leader permutation */                           \
        for (size_t b = 0u; b < bin_count; ++b) {                                       \
            size_t b_end = ws.bin_start[b + 1u];                                        \
            while (ws.bin_cur[b] < b_end) {                                             \
                TYPE   val = sub[ws.bin_cur[b]];                                        \
                size_t tb  = (size_t)((KEY_EXPR(val) >> shift) - min_sh);               \
                while (tb != b) {                                                       \
                    size_t dst = ws.bin_cur[tb]++;                                      \
                    TYPE   sw  = sub[dst];                                              \
                    sub[dst]   = val;                                                   \
                    val        = sw;                                                    \
                    tb         = (size_t)((KEY_EXPR(val) >> shift) - min_sh);           \
                }                                                                       \
                sub[ws.bin_cur[b]++] = val;                                             \
            }                                                                           \
        }                                                                               \
                                                                                        \
        if (shift > 0u) {                                                               \
            for (size_t b = 0u; b < bin_count; ++b) {                                   \
                size_t b_off = ws.bin_start[b];                                         \
                size_t b_len = ws.bin_start[b + 1u] - b_off;                            \
                if (b_len <= 1u) {                                                      \
                    continue;                                                           \
                }                                                                       \
                if (b_len < BSORT_PRIV_SPREAD_MIN_COUNT) {                              \
                    PDQ_FN(sub + b_off, b_len);                                         \
                } else {                                                                \
                    err = bsort_priv_spread_ws_push(                                    \
                        &ws, cur.off + b_off, b_len, cur.pass + 1u);                    \
                    if (err != BSORT_OK) {                                              \
                        bsort_priv_spread_ws_destroy(&ws, BSORT_PRIV_SPREAD_MAX_BINS);  \
                        return err;                                                     \
                    }                                                                   \
                }                                                                       \
            }                                                                           \
        }                                                                               \
    }                                                                                   \
                                                                                        \
    bsort_priv_spread_ws_destroy(&ws, BSORT_PRIV_SPREAD_MAX_BINS);                      \
    return BSORT_OK;                                                                    \
}

BSORT_PRIV_DEFINE_SCALAR_SPREADSORT(u32, uint32_t, BSORT_PRIV_KEY_U32, bsort_pdqsort_u32)
BSORT_PRIV_DEFINE_SCALAR_SPREADSORT(i32, int32_t,  BSORT_PRIV_KEY_I32, bsort_pdqsort_i32)
BSORT_PRIV_DEFINE_SCALAR_SPREADSORT(u64, uint64_t, BSORT_PRIV_KEY_U64, bsort_pdqsort_u64)
BSORT_PRIV_DEFINE_SCALAR_SPREADSORT(i64, int64_t,  BSORT_PRIV_KEY_I64, bsort_pdqsort_i64)
BSORT_PRIV_DEFINE_SCALAR_SPREADSORT(f32, float,    BSORT_PRIV_KEY_F32, bsort_pdqsort_f32)
BSORT_PRIV_DEFINE_SCALAR_SPREADSORT(f64, double,   BSORT_PRIV_KEY_F64, bsort_pdqsort_f64)

BSORT_API bsort_err_t bsort_spreadsort_u32(
    uint32_t      *arr,
    size_t         count,
    bsort_alloc_t *alloc)
{
    if (count == 0u) {
        return BSORT_OK;
    }
    if (!arr) {
        return BSORT_ERR_INVALID_ARG;
    }
    return bsort_priv_spread_core_u32(arr, count, alloc);
}

BSORT_API bsort_err_t bsort_spreadsort_i32(
    int32_t       *arr,
    size_t         count,
    bsort_alloc_t *alloc)
{
    if (count == 0u) {
        return BSORT_OK;
    }
    if (!arr) {
        return BSORT_ERR_INVALID_ARG;
    }
    return bsort_priv_spread_core_i32(arr, count, alloc);
}

BSORT_API bsort_err_t bsort_spreadsort_u64(
    uint64_t      *arr,
    size_t         count,
    bsort_alloc_t *alloc)
{
    if (count == 0u) {
        return BSORT_OK;
    }
    if (!arr) {
        return BSORT_ERR_INVALID_ARG;
    }
    return bsort_priv_spread_core_u64(arr, count, alloc);
}

BSORT_API bsort_err_t bsort_spreadsort_i64(
    int64_t       *arr,
    size_t         count,
    bsort_alloc_t *alloc)
{
    if (count == 0u) {
        return BSORT_OK;
    }
    if (!arr) {
        return BSORT_ERR_INVALID_ARG;
    }
    return bsort_priv_spread_core_i64(arr, count, alloc);
}

/* =========================================================================
 * 2. Float Spreadsort (`bsort_spreadsort_f32` & `bsort_spreadsort_f64`)
 *
 * Partitions all `NaN` values cleanly to `[valid_count .. count)` in O(N),
 * then runs IEEE-754 sign-magnitude bijection `spreadsort` on `[0 .. valid_count)`.
 * ========================================================================= */
BSORT_API bsort_err_t bsort_spreadsort_f32(
    float         *arr,
    size_t         count,
    bsort_alloc_t *alloc)
{
    size_t valid_end;
    size_t idx;
    if (count == 0u) {
        return BSORT_OK;
    }
    if (!arr) {
        return BSORT_ERR_INVALID_ARG;
    }
    valid_end = count;
    idx       = 0u;
    while (idx < valid_end) {
        if (bsort_priv_f32_is_nan(arr[idx])) {
            float sw;
            valid_end--;
            sw             = arr[idx];
            arr[idx]       = arr[valid_end];
            arr[valid_end] = sw;
        } else {
            idx++;
        }
    }
    if (valid_end <= 1u) {
        return BSORT_OK;
    }
    return bsort_priv_spread_core_f32(arr, valid_end, alloc);
}

BSORT_API bsort_err_t bsort_spreadsort_f64(
    double        *arr,
    size_t         count,
    bsort_alloc_t *alloc)
{
    size_t valid_end;
    size_t idx;
    if (count == 0u) {
        return BSORT_OK;
    }
    if (!arr) {
        return BSORT_ERR_INVALID_ARG;
    }
    valid_end = count;
    idx       = 0u;
    while (idx < valid_end) {
        if (bsort_priv_f64_is_nan(arr[idx])) {
            double sw;
            valid_end--;
            sw             = arr[idx];
            arr[idx]       = arr[valid_end];
            arr[valid_end] = sw;
        } else {
            idx++;
        }
    }
    if (valid_end <= 1u) {
        return BSORT_OK;
    }
    return bsort_priv_spread_core_f64(arr, valid_end, alloc);
}

/* =========================================================================
 * 3. Generic Struct Key-Projection Spreadsort (`bsort_spreadsort_by_u64`)
 * ========================================================================= */
typedef struct bsort_priv_u64_proj_ctx {
    bsort_u64_key_fn key_fn;
    void            *key_ctx;
    bsort_cmp_fn     tie_cmp;
    void            *tie_ctx;
} bsort_priv_u64_proj_ctx_t;

static int bsort_priv_u64_proj_cmp(const void *a, const void *b, void *raw_ctx) {
    const bsort_priv_u64_proj_ctx_t *pctx = (const bsort_priv_u64_proj_ctx_t *)raw_ctx;
    uint64_t                         ka   = pctx->key_fn(a, pctx->key_ctx);
    uint64_t                         kb   = pctx->key_fn(b, pctx->key_ctx);
    if (ka < kb) {
        return -1;
    }
    if (ka > kb) {
        return 1;
    }
    return pctx->tie_cmp ? pctx->tie_cmp(a, b, pctx->tie_ctx) : 0;
}

BSORT_API bsort_err_t bsort_spreadsort_by_u64(
    void            *base,
    size_t           count,
    size_t           elem_size,
    bsort_u64_key_fn key_fn,
    void            *ctx,
    bsort_cmp_fn     tie_cmp,
    void            *tie_ctx,
    bsort_alloc_t   *alloc)
{
    bsort_priv_u64_proj_ctx_t pctx;
    bsort_priv_spread_ws_t    ws;
    bsort_err_t               err;
    uint8_t                  *bytes;

    if (elem_size == 0u || !key_fn) {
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

    pctx.key_fn  = key_fn;
    pctx.key_ctx = ctx;
    pctx.tie_cmp = tie_cmp;
    pctx.tie_ctx = tie_ctx;

    if (count < BSORT_PRIV_SPREAD_MIN_COUNT) {
        return bsort_pdqsort(base, count, elem_size, bsort_priv_u64_proj_cmp, &pctx);
    }

    err = bsort_priv_spread_ws_init(&ws, BSORT_PRIV_SPREAD_MAX_BINS, alloc);
    if (err != BSORT_OK) {
        return err;
    }
    err = bsort_priv_spread_ws_push(&ws, 0u, count, 0u);
    if (err != BSORT_OK) {
        bsort_priv_spread_ws_destroy(&ws, BSORT_PRIV_SPREAD_MAX_BINS);
        return err;
    }

    bytes = (uint8_t *)base;

    while (ws.task_len > 0u) {
        bsort_priv_spread_task_t cur    = ws.tasks[--ws.task_len];
        uint8_t                 *sub    = bytes + cur.off * elem_size;
        size_t                   len    = cur.len;
        bool                     sorted = true;
        uint64_t                 min_u;
        uint64_t                 max_u;
        unsigned int             shift  = 0u;
        uint64_t                 min_sh;
        size_t                   bin_count;
        size_t                   acc;

        if (len < BSORT_PRIV_SPREAD_MIN_COUNT) {
            bsort_pdqsort(sub, len, elem_size, bsort_priv_u64_proj_cmp, &pctx);
            continue;
        }

        min_u = key_fn(sub, ctx);
        max_u = min_u;
        for (size_t i = 1u; i < len; ++i) {
            const uint8_t *prev_ptr = sub + (i - 1u) * elem_size;
            const uint8_t *curr_ptr = sub + i * elem_size;
            uint64_t       ku       = key_fn(curr_ptr, ctx);
            if (sorted && bsort_priv_u64_proj_cmp(curr_ptr, prev_ptr, &pctx) < 0) {
                sorted = false;
            }
            if (ku < min_u) {
                min_u = ku;
            } else if (ku > max_u) {
                max_u = ku;
            }
        }
        if (sorted) {
            continue;
        }
        if (min_u == max_u) {
            if (tie_cmp) {
                bsort_pdqsort(sub, len, elem_size, tie_cmp, tie_ctx);
            }
            continue;
        }

        if (!bsort_priv_spread_pick_shift(min_u, max_u, len, cur.pass, &shift)) {
            bsort_pdqsort(sub, len, elem_size, bsort_priv_u64_proj_cmp, &pctx);
            continue;
        }

        min_sh    = min_u >> shift;
        bin_count = (size_t)((max_u >> shift) - min_sh) + 1u;
        if (bin_count <= 1u || bin_count > BSORT_PRIV_SPREAD_MAX_BINS) {
            bsort_pdqsort(sub, len, elem_size, bsort_priv_u64_proj_cmp, &pctx);
            continue;
        }

        memset(ws.bin_cur, 0, bin_count * sizeof(size_t));
        for (size_t i = 0u; i < len; ++i) {
            uint64_t ku = key_fn(sub + i * elem_size, ctx);
            size_t   b  = (size_t)((ku >> shift) - min_sh);
            ws.bin_cur[b]++;
        }

        acc = 0u;
        for (size_t b = 0u; b < bin_count; ++b) {
            size_t cnt      = ws.bin_cur[b];
            ws.bin_start[b] = acc;
            ws.bin_cur[b]   = acc;
            acc            += cnt;
        }
        ws.bin_start[bin_count] = len;

        for (size_t b = 0u; b < bin_count; ++b) {
            size_t b_end = ws.bin_start[b + 1u];
            while (ws.bin_cur[b] < b_end) {
                size_t   cur_slot = ws.bin_cur[b];
                uint8_t *slot_ptr = sub + cur_slot * elem_size;
                size_t   tb       = (size_t)((key_fn(slot_ptr, ctx) >> shift) - min_sh);
                while (tb != b) {
                    size_t dst_slot = ws.bin_cur[tb]++;
                    bsort_priv_swap_bytes(
                        slot_ptr,
                        sub + dst_slot * elem_size,
                        elem_size);
                    tb = (size_t)((key_fn(slot_ptr, ctx) >> shift) - min_sh);
                }
                ws.bin_cur[b]++;
            }
        }

        for (size_t b = 0u; b < bin_count; ++b) {
            size_t b_off = ws.bin_start[b];
            size_t b_len = ws.bin_start[b + 1u] - b_off;
            if (b_len <= 1u) {
                continue;
            }
            if (shift == 0u) {
                if (tie_cmp) {
                    bsort_pdqsort(sub + b_off * elem_size, b_len, elem_size, tie_cmp, tie_ctx);
                }
            } else if (b_len < BSORT_PRIV_SPREAD_MIN_COUNT) {
                bsort_pdqsort(
                    sub + b_off * elem_size,
                    b_len,
                    elem_size,
                    bsort_priv_u64_proj_cmp,
                    &pctx);
            } else {
                err = bsort_priv_spread_ws_push(
                    &ws, cur.off + b_off, b_len, cur.pass + 1u);
                if (err != BSORT_OK) {
                    bsort_priv_spread_ws_destroy(&ws, BSORT_PRIV_SPREAD_MAX_BINS);
                    return err;
                }
            }
        }
    }

    bsort_priv_spread_ws_destroy(&ws, BSORT_PRIV_SPREAD_MAX_BINS);
    return BSORT_OK;
}

/* =========================================================================
 * 4. String Spreadsort (`bsort_spreadsort_cstr` & `bsort_spreadsort_by_str`)
 *
 * Uses 257-bucket MSB American Flag radix partitioning:
 *   - Bucket `0`: end-of-string sentinel (`depth >= len` or `s[depth] == '\0'`)
 *   - Buckets `1..256`: `1 + (uint8_t)ch` covering unsigned bytes `0x00..0xFF`
 * Includes LCP (Longest Common Prefix) skipping and depth-offset `pdqsort`
 * comparison fallback.
 * ========================================================================= */

typedef struct bsort_priv_str_ws {
    bsort_alloc_t         *alloc;
    size_t                 bin_start[BSORT_PRIV_STR_NUM_BINS + 1u];
    size_t                 bin_cur[BSORT_PRIV_STR_NUM_BINS + 1u];
    bsort_priv_str_task_t *tasks;
    size_t                 task_cap;
    size_t                 task_len;
} bsort_priv_str_ws_t;

static bsort_err_t bsort_priv_str_ws_init(
    bsort_priv_str_ws_t *ws,
    bsort_alloc_t       *user_alloc)
{
    bsort_alloc_t *a = bsort_priv_resolve_alloc(user_alloc);
    memset(ws, 0, sizeof(*ws));
    ws->alloc = a;
    ws->tasks = (bsort_priv_str_task_t *)bsort_priv_alloc(
        a, BSORT_PRIV_SPREAD_INIT_STACK * sizeof(bsort_priv_str_task_t));
    if (!ws->tasks) {
        memset(ws, 0, sizeof(*ws));
        return BSORT_ERR_OOM;
    }
    ws->task_cap = BSORT_PRIV_SPREAD_INIT_STACK;
    ws->task_len = 0u;
    return BSORT_OK;
}

static void bsort_priv_str_ws_destroy(bsort_priv_str_ws_t *ws) {
    if (!ws->alloc) {
        return;
    }
    bsort_priv_free(
        ws->alloc, ws->tasks, ws->task_cap * sizeof(bsort_priv_str_task_t));
    memset(ws, 0, sizeof(*ws));
}

static bsort_err_t bsort_priv_str_ws_push(
    bsort_priv_str_ws_t *ws,
    size_t               off,
    size_t               len,
    size_t               depth)
{
    if (ws->task_len == ws->task_cap) {
        size_t                 new_cap = ws->task_cap * 2u;
        size_t                 new_bytes;
        bsort_priv_str_task_t *grown;
        if (bsort_priv_mul_overflow(new_cap, sizeof(bsort_priv_str_task_t), &new_bytes)) {
            return BSORT_ERR_OOM;
        }
        grown = (bsort_priv_str_task_t *)bsort_priv_alloc(ws->alloc, new_bytes);
        if (!grown) {
            return BSORT_ERR_OOM;
        }
        memcpy(grown, ws->tasks, ws->task_len * sizeof(bsort_priv_str_task_t));
        bsort_priv_free(
            ws->alloc, ws->tasks, ws->task_cap * sizeof(bsort_priv_str_task_t));
        ws->tasks    = grown;
        ws->task_cap = new_cap;
    }
    ws->tasks[ws->task_len].off   = off;
    ws->tasks[ws->task_len].len   = len;
    ws->tasks[ws->task_len].depth = depth;
    ws->task_len++;
    return BSORT_OK;
}

static int bsort_priv_cstr_depth_cmp(const void *a, const void *b, void *raw_ctx) {
    size_t      depth = *(const size_t *)raw_ctx;
    const char *sa;
    const char *sb;
    int         rc;
    memcpy(&sa, a, sizeof(sa));
    memcpy(&sb, b, sizeof(sb));
    rc = strcmp(sa + depth, sb + depth);
    return (rc > 0) - (rc < 0);
}

static inline size_t bsort_priv_cstr_bucket(const char *s, size_t depth) {
    unsigned char ch = (unsigned char)s[depth];
    return (ch == 0u) ? 0u : ((size_t)ch + 1u);
}

BSORT_API bsort_err_t bsort_spreadsort_cstr(
    const char   **arr,
    size_t         count,
    bsort_alloc_t *alloc)
{
    bsort_priv_str_ws_t ws;
    bsort_err_t         err;
    size_t              non_null_start = 0u;
    size_t              non_null_len;

    if (count == 0u) {
        return BSORT_OK;
    }
    if (!arr) {
        return BSORT_ERR_INVALID_ARG;
    }
    if (count == 1u) {
        return BSORT_OK;
    }

    /* Partition NULL pointers to the front (`NULL < non-NULL`, matching `bsort_cmp_cstr`) */
    for (size_t i = 0u; i < count; ++i) {
        if (!arr[i]) {
            const char *sw     = arr[non_null_start];
            arr[non_null_start] = arr[i];
            arr[i]             = sw;
            non_null_start++;
        }
    }

    non_null_len = count - non_null_start;
    if (non_null_len <= 1u) {
        return BSORT_OK;
    }
    if (non_null_len < BSORT_PRIV_STR_MIN_COUNT) {
        size_t d0 = 0u;
        return bsort_pdqsort(
            arr + non_null_start,
            non_null_len,
            sizeof(const char *),
            bsort_priv_cstr_depth_cmp,
            &d0);
    }

    err = bsort_priv_str_ws_init(&ws, alloc);
    if (err != BSORT_OK) {
        return err;
    }
    err = bsort_priv_str_ws_push(&ws, non_null_start, non_null_len, 0u);
    if (err != BSORT_OK) {
        bsort_priv_str_ws_destroy(&ws);
        return err;
    }

    while (ws.task_len > 0u) {
        bsort_priv_str_task_t cur   = ws.tasks[--ws.task_len];
        const char          **sub   = arr + cur.off;
        size_t                len   = cur.len;
        size_t                depth = cur.depth;
        size_t                min_b = 0u;
        size_t                max_b = 0u;
        bool                  done  = false;
        size_t                acc;

        if (len < BSORT_PRIV_STR_MIN_COUNT || depth >= BSORT_PRIV_STR_MAX_DEPTH) {
            bsort_pdqsort(
                sub, len, sizeof(const char *), bsort_priv_cstr_depth_cmp, &depth);
            continue;
        }

        /* LCP common-prefix skip loop */
        while (depth < BSORT_PRIV_STR_MAX_DEPTH) {
            min_b = bsort_priv_cstr_bucket(sub[0], depth);
            max_b = min_b;
            for (size_t i = 1u; i < len; ++i) {
                size_t b = bsort_priv_cstr_bucket(sub[i], depth);
                if (b < min_b) {
                    min_b = b;
                } else if (b > max_b) {
                    max_b = b;
                }
            }
            if (min_b != max_b) {
                break;
            }
            if (min_b == 0u) {
                /* All strings terminated at `depth`: completely equal */
                done = true;
                break;
            }
            depth++;
        }
        if (done) {
            continue;
        }
        if (depth >= BSORT_PRIV_STR_MAX_DEPTH) {
            bsort_pdqsort(
                sub, len, sizeof(const char *), bsort_priv_cstr_depth_cmp, &depth);
            continue;
        }

        for (size_t b = min_b; b <= max_b; ++b) {
            ws.bin_cur[b] = 0u;
        }
        for (size_t i = 0u; i < len; ++i) {
            ws.bin_cur[bsort_priv_cstr_bucket(sub[i], depth)]++;
        }

        acc = 0u;
        for (size_t b = min_b; b <= max_b; ++b) {
            size_t cnt      = ws.bin_cur[b];
            ws.bin_start[b] = acc;
            ws.bin_cur[b]   = acc;
            acc            += cnt;
        }
        ws.bin_start[max_b + 1u] = len;

        for (size_t b = min_b; b <= max_b; ++b) {
            size_t b_end = ws.bin_start[b + 1u];
            while (ws.bin_cur[b] < b_end) {
                const char *val = sub[ws.bin_cur[b]];
                size_t      tb  = bsort_priv_cstr_bucket(val, depth);
                while (tb != b) {
                    size_t      dst = ws.bin_cur[tb]++;
                    const char *sw  = sub[dst];
                    sub[dst]        = val;
                    val             = sw;
                    tb              = bsort_priv_cstr_bucket(val, depth);
                }
                sub[ws.bin_cur[b]++] = val;
            }
        }

        /* Bucket 0 contains strings ending at `depth` (already equal); recurse on 1..max_b */
        for (size_t b = (min_b == 0u ? 1u : min_b); b <= max_b; ++b) {
            size_t b_off      = ws.bin_start[b];
            size_t b_len      = ws.bin_start[b + 1u] - b_off;
            size_t next_depth = depth + 1u;
            if (b_len <= 1u) {
                continue;
            }
            if (b_len < BSORT_PRIV_STR_MIN_COUNT || next_depth >= BSORT_PRIV_STR_MAX_DEPTH) {
                bsort_pdqsort(
                    sub + b_off,
                    b_len,
                    sizeof(const char *),
                    bsort_priv_cstr_depth_cmp,
                    &next_depth);
            } else {
                err = bsort_priv_str_ws_push(&ws, cur.off + b_off, b_len, next_depth);
                if (err != BSORT_OK) {
                    bsort_priv_str_ws_destroy(&ws);
                    return err;
                }
            }
        }
    }

    bsort_priv_str_ws_destroy(&ws);
    return BSORT_OK;
}

typedef struct bsort_priv_str_proj_ctx {
    bsort_str_key_fn key_fn;
    void            *key_ctx;
    bsort_cmp_fn     tie_cmp;
    void            *tie_ctx;
    size_t           depth;
} bsort_priv_str_proj_ctx_t;

static int bsort_priv_str_proj_cmp(const void *a, const void *b, void *raw_ctx) {
    const bsort_priv_str_proj_ctx_t *pctx  = (const bsort_priv_str_proj_ctx_t *)raw_ctx;
    bsort_str_view_t                 va    = pctx->key_fn(a, pctx->key_ctx);
    bsort_str_view_t                 vb    = pctx->key_fn(b, pctx->key_ctx);
    size_t                           depth = pctx->depth;
    size_t                           off_a = (depth < va.len) ? depth : va.len;
    size_t                           off_b = (depth < vb.len) ? depth : vb.len;
    size_t                           rem_a = va.len - off_a;
    size_t                           rem_b = vb.len - off_b;
    size_t                           comm  = (rem_a < rem_b) ? rem_a : rem_b;

    if (comm > 0u) {
        int rc = memcmp(va.data + off_a, vb.data + off_b, comm);
        if (rc < 0) {
            return -1;
        }
        if (rc > 0) {
            return 1;
        }
    }
    if (rem_a < rem_b) {
        return -1;
    }
    if (rem_a > rem_b) {
        return 1;
    }
    return pctx->tie_cmp ? pctx->tie_cmp(a, b, pctx->tie_ctx) : 0;
}

static inline size_t bsort_priv_str_view_bucket(bsort_str_view_t v, size_t depth) {
    if (depth >= v.len || !v.data) {
        return 0u;
    }
    return (size_t)((unsigned char)v.data[depth]) + 1u;
}

BSORT_API bsort_err_t bsort_spreadsort_by_str(
    void            *base,
    size_t           count,
    size_t           elem_size,
    bsort_str_key_fn key_fn,
    void            *ctx,
    bsort_cmp_fn     tie_cmp,
    void            *tie_ctx,
    bsort_alloc_t   *alloc)
{
    bsort_priv_str_proj_ctx_t pctx;
    bsort_priv_str_ws_t       ws;
    bsort_err_t               err;
    uint8_t                  *bytes;

    if (elem_size == 0u || !key_fn) {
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

    pctx.key_fn  = key_fn;
    pctx.key_ctx = ctx;
    pctx.tie_cmp = tie_cmp;
    pctx.tie_ctx = tie_ctx;
    pctx.depth   = 0u;

    if (count < BSORT_PRIV_STR_MIN_COUNT) {
        return bsort_pdqsort(base, count, elem_size, bsort_priv_str_proj_cmp, &pctx);
    }

    err = bsort_priv_str_ws_init(&ws, alloc);
    if (err != BSORT_OK) {
        return err;
    }
    err = bsort_priv_str_ws_push(&ws, 0u, count, 0u);
    if (err != BSORT_OK) {
        bsort_priv_str_ws_destroy(&ws);
        return err;
    }

    bytes = (uint8_t *)base;

    while (ws.task_len > 0u) {
        bsort_priv_str_task_t cur   = ws.tasks[--ws.task_len];
        uint8_t              *sub   = bytes + cur.off * elem_size;
        size_t                len   = cur.len;
        size_t                depth = cur.depth;
        size_t                min_b = 0u;
        size_t                max_b = 0u;
        bool                  done  = false;
        size_t                acc;

        if (len < BSORT_PRIV_STR_MIN_COUNT || depth >= BSORT_PRIV_STR_MAX_DEPTH) {
            pctx.depth = depth;
            bsort_pdqsort(sub, len, elem_size, bsort_priv_str_proj_cmp, &pctx);
            continue;
        }

        while (depth < BSORT_PRIV_STR_MAX_DEPTH) {
            min_b = bsort_priv_str_view_bucket(key_fn(sub, ctx), depth);
            max_b = min_b;
            for (size_t i = 1u; i < len; ++i) {
                size_t b = bsort_priv_str_view_bucket(
                    key_fn(sub + i * elem_size, ctx), depth);
                if (b < min_b) {
                    min_b = b;
                } else if (b > max_b) {
                    max_b = b;
                }
            }
            if (min_b != max_b) {
                break;
            }
            if (min_b == 0u) {
                if (tie_cmp) {
                    bsort_pdqsort(sub, len, elem_size, tie_cmp, tie_ctx);
                }
                done = true;
                break;
            }
            depth++;
        }
        if (done) {
            continue;
        }
        if (depth >= BSORT_PRIV_STR_MAX_DEPTH) {
            pctx.depth = depth;
            bsort_pdqsort(sub, len, elem_size, bsort_priv_str_proj_cmp, &pctx);
            continue;
        }

        for (size_t b = min_b; b <= max_b; ++b) {
            ws.bin_cur[b] = 0u;
        }
        for (size_t i = 0u; i < len; ++i) {
            size_t b = bsort_priv_str_view_bucket(
                key_fn(sub + i * elem_size, ctx), depth);
            ws.bin_cur[b]++;
        }

        acc = 0u;
        for (size_t b = min_b; b <= max_b; ++b) {
            size_t cnt      = ws.bin_cur[b];
            ws.bin_start[b] = acc;
            ws.bin_cur[b]   = acc;
            acc            += cnt;
        }
        ws.bin_start[max_b + 1u] = len;

        for (size_t b = min_b; b <= max_b; ++b) {
            size_t b_end = ws.bin_start[b + 1u];
            while (ws.bin_cur[b] < b_end) {
                size_t   cur_slot = ws.bin_cur[b];
                uint8_t *slot_ptr = sub + cur_slot * elem_size;
                size_t   tb       = bsort_priv_str_view_bucket(key_fn(slot_ptr, ctx), depth);
                while (tb != b) {
                    size_t dst_slot = ws.bin_cur[tb]++;
                    bsort_priv_swap_bytes(
                        slot_ptr,
                        sub + dst_slot * elem_size,
                        elem_size);
                    tb = bsort_priv_str_view_bucket(key_fn(slot_ptr, ctx), depth);
                }
                ws.bin_cur[b]++;
            }
        }

        if (min_b == 0u && tie_cmp) {
            size_t b0_len = ws.bin_start[1];
            if (b0_len > 1u) {
                bsort_pdqsort(sub, b0_len, elem_size, tie_cmp, tie_ctx);
            }
        }

        for (size_t b = (min_b == 0u ? 1u : min_b); b <= max_b; ++b) {
            size_t b_off      = ws.bin_start[b];
            size_t b_len      = ws.bin_start[b + 1u] - b_off;
            size_t next_depth = depth + 1u;
            if (b_len <= 1u) {
                continue;
            }
            if (b_len < BSORT_PRIV_STR_MIN_COUNT || next_depth >= BSORT_PRIV_STR_MAX_DEPTH) {
                pctx.depth = next_depth;
                bsort_pdqsort(
                    sub + b_off * elem_size,
                    b_len,
                    elem_size,
                    bsort_priv_str_proj_cmp,
                    &pctx);
            } else {
                err = bsort_priv_str_ws_push(&ws, cur.off + b_off, b_len, next_depth);
                if (err != BSORT_OK) {
                    bsort_priv_str_ws_destroy(&ws);
                    return err;
                }
            }
        }
    }

    bsort_priv_str_ws_destroy(&ws);
    return BSORT_OK;
}
