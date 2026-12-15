/*
 * btest_prop_bench.c - Property/fuzz runner with automatic draw-tape shrinking
 *                      and monotonic nanosecond micro-benchmark harness
 */

#include "btest_internal.h"

/* =========================================================================
 * 1. Property / Fuzz Runner with Automatic Counterexample Shrinking
 * ========================================================================= */
typedef enum btest_draw_kind {
    BTEST_DRAW_I64   = 0,
    BTEST_DRAW_U64   = 1,
    BTEST_DRAW_F64   = 2,
    BTEST_DRAW_BYTES = 3,
    BTEST_DRAW_ASCII = 4
} btest_draw_kind_t;

typedef struct btest_draw_item {
    btest_draw_kind_t kind;
    uint64_t          code;      /* Shrunk toward 0 -> simplest domain value */
    int64_t           i64_lo;
    int64_t           i64_hi;
    uint64_t          u64_lo;
    uint64_t          u64_hi;
    double            f64_lo;
    double            f64_hi;
    uint8_t          *buf;
    size_t            buf_len;
    size_t            buf_cap;
} btest_draw_item_t;

struct btest_gen {
    btest_alloc_t     *alloc;
    uint64_t           prng_state;
    bool               replay_mode;
    btest_draw_item_t *items;
    size_t             num_items;
    size_t             cap_items;
    size_t             cursor;
    bool               oom;
};

/* SplitMix64 deterministic 64-bit PRNG */
static uint64_t btest_prng_next(uint64_t *state) {
    uint64_t z = (*state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30u)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27u)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31u);
}

static uint64_t btest_prng_uniform(uint64_t *state, uint64_t max_inclusive) {
    uint64_t bound;
    uint64_t threshold;
    if (max_inclusive == UINT64_MAX) {
        return btest_prng_next(state);
    }
    if (max_inclusive == 0u) {
        return 0u;
    }
    bound     = max_inclusive + 1u;
    threshold = (0u - bound) % bound;
    for (;;) {
        uint64_t r = btest_prng_next(state);
        if (r >= threshold) {
            return r % bound;
        }
    }
}

static void btest_draw_item_free(btest_alloc_t *a, btest_draw_item_t *it) {
    if (it->buf) {
        btest_free_mem(a, it->buf, it->buf_cap);
        it->buf     = NULL;
        it->buf_len = 0;
        it->buf_cap = 0;
    }
}

static void btest_gen_clear_items(btest_gen_t *gen) {
    size_t i;
    for (i = 0; i < gen->num_items; ++i) {
        btest_draw_item_free(gen->alloc, &gen->items[i]);
    }
    gen->num_items = 0;
    gen->cursor    = 0;
}

static void btest_gen_destroy(btest_gen_t *gen) {
    btest_gen_clear_items(gen);
    if (gen->items) {
        btest_free_mem(gen->alloc, gen->items, gen->cap_items * sizeof(btest_draw_item_t));
        gen->items     = NULL;
        gen->cap_items = 0;
    }
}

static btest_draw_item_t *btest_gen_push_item(btest_gen_t *gen, btest_draw_kind_t kind) {
    btest_draw_item_t *it;
    if (gen->oom) return NULL;
    if (gen->num_items >= gen->cap_items) {
        size_t ncap = (gen->cap_items == 0) ? 16u : (gen->cap_items * 2u);
        btest_draw_item_t *ni = (btest_draw_item_t *)btest_alloc_mem(
            gen->alloc, ncap * sizeof(btest_draw_item_t));
        if (!ni) {
            gen->oom = true;
            return NULL;
        }
        memset(ni, 0, ncap * sizeof(btest_draw_item_t));
        if (gen->items) {
            if (gen->num_items > 0) {
                memcpy(ni, gen->items, gen->num_items * sizeof(btest_draw_item_t));
            }
            btest_free_mem(gen->alloc, gen->items, gen->cap_items * sizeof(btest_draw_item_t));
        }
        gen->items     = ni;
        gen->cap_items = ncap;
    }
    it = &gen->items[gen->num_items++];
    memset(it, 0, sizeof(*it));
    it->kind = kind;
    return it;
}

static btest_draw_item_t *btest_gen_clone_items(
    btest_alloc_t           *a,
    const btest_draw_item_t *src,
    size_t                   count,
    bool                    *out_ok)
{
    size_t i;
    btest_draw_item_t *dst;
    if (count == 0) {
        *out_ok = true;
        return NULL;
    }
    dst = (btest_draw_item_t *)btest_alloc_mem(a, count * sizeof(btest_draw_item_t));
    if (!dst) {
        *out_ok = false;
        return NULL;
    }
    memset(dst, 0, count * sizeof(btest_draw_item_t));
    for (i = 0; i < count; ++i) {
        dst[i]         = src[i];
        dst[i].buf     = NULL;
        dst[i].buf_cap = 0;
        if (src[i].buf && src[i].buf_len > 0) {
            dst[i].buf = (uint8_t *)btest_alloc_mem(a, src[i].buf_len);
            if (!dst[i].buf) {
                size_t j;
                for (j = 0; j < i; ++j) btest_draw_item_free(a, &dst[j]);
                btest_free_mem(a, dst, count * sizeof(btest_draw_item_t));
                *out_ok = false;
                return NULL;
            }
            memcpy(dst[i].buf, src[i].buf, src[i].buf_len);
            dst[i].buf_cap = src[i].buf_len;
        }
    }
    *out_ok = true;
    return dst;
}

static void btest_free_cloned_items(btest_alloc_t *a, btest_draw_item_t *arr, size_t count) {
    size_t i;
    if (!arr) return;
    for (i = 0; i < count; ++i) btest_draw_item_free(a, &arr[i]);
    btest_free_mem(a, arr, count * sizeof(btest_draw_item_t));
}

/*
 * Bijective signed integer decoding from `code in [0, hi - lo]` such that
 * `code == 0` maps to the value in `[lo, hi]` closest to `0`, and decreasing
 * `code` shrinks `|val|` monotonically toward `0` (preferring `+k` over `-k`).
 */
static uint64_t btest_i64_span(int64_t lo, int64_t hi) {
    uint64_t ulo = (uint64_t)lo;
    uint64_t uhi = (uint64_t)hi;
    return uhi - ulo;
}

static int64_t btest_decode_i64(uint64_t code, int64_t lo, int64_t hi) {
    uint64_t span = btest_i64_span(lo, hi);
    if (span != UINT64_MAX && code > span) {
        code %= (span + 1u);
    }
    if (lo >= 0) {
        return (int64_t)((uint64_t)lo + code);
    }
    if (hi <= 0) {
        return (int64_t)((uint64_t)hi - code);
    }
    /* `lo < 0 && hi > 0`: zig-zag around 0 */
    {
        uint64_t pos_max = (uint64_t)hi;
        uint64_t neg_max = (uint64_t)(-(lo + 1)) + 1u;
        uint64_t m       = (pos_max < neg_max) ? pos_max : neg_max;
        if (code == 0u) return 0;
        if (m < (UINT64_MAX / 2u) && code <= 2u * m) {
            if ((code & 1u) != 0u) {
                return (int64_t)((code + 1u) / 2u);
            }
            return -(int64_t)(code / 2u);
        }
        if (m >= (UINT64_MAX / 2u)) {
            if ((code & 1u) != 0u) {
                return (int64_t)((code >> 1u) + 1u);
            }
            {
                uint64_t half = code >> 1u;
                return -(int64_t)(half - 1u) - 1;
            }
        }
        {
            uint64_t excess = code - 2u * m;
            if (pos_max > neg_max) {
                return (int64_t)(m + excess);
            }
            {
                uint64_t mag = m + excess;
                return -(int64_t)(mag - 1u) - 1;
            }
        }
    }
}

static uint64_t btest_decode_u64(uint64_t code, uint64_t lo, uint64_t hi) {
    uint64_t span = hi - lo;
    if (span != UINT64_MAX && code > span) {
        code %= (span + 1u);
    }
    return lo + code;
}

#define BTEST_F64_MAX_CODE ((uint64_t)1000000000000ULL)

static double btest_decode_f64(uint64_t code, double lo, double hi) {
    double anchor;
    double frac;

    if (lo >= hi) return lo;
    if (code > BTEST_F64_MAX_CODE) code %= (BTEST_F64_MAX_CODE + 1u);
    if (code == 0u) {
        if (lo <= 0.0 && hi >= 0.0) return 0.0;
        return (lo > 0.0) ? lo : hi;
    }

    if (lo < 0.0 && hi > 0.0) {
        bool go_pos = ((code & 1u) != 0u);
        uint64_t half = (code + 1u) / 2u;
        frac = (double)half / (double)(BTEST_F64_MAX_CODE / 2u);
        if (frac > 1.0) frac = 1.0;
        return go_pos ? (frac * hi) : (frac * lo);
    }

    anchor = (lo >= 0.0) ? lo : hi;
    frac   = (double)code / (double)BTEST_F64_MAX_CODE;
    if (lo >= 0.0) {
        return anchor + frac * (hi - lo);
    }
    return anchor - frac * (hi - lo);
}

BTEST_API int64_t btest_gen_i64_range(btest_gen_t *gen, int64_t lo, int64_t hi) {
    uint64_t span;
    uint64_t code;
    btest_draw_item_t *it;

    if (!gen) return lo;
    if (lo > hi) {
        int64_t tmp = lo;
        lo = hi;
        hi = tmp;
    }
    span = btest_i64_span(lo, hi);

    if (gen->replay_mode && gen->cursor < gen->num_items &&
        gen->items[gen->cursor].kind == BTEST_DRAW_I64)
    {
        it = &gen->items[gen->cursor++];
        it->i64_lo = lo;
        it->i64_hi = hi;
        return btest_decode_i64(it->code, lo, hi);
    }

    code = btest_prng_uniform(&gen->prng_state, span);
    it   = btest_gen_push_item(gen, BTEST_DRAW_I64);
    if (it) {
        it->code   = code;
        it->i64_lo = lo;
        it->i64_hi = hi;
    }
    gen->cursor = gen->num_items;
    return btest_decode_i64(code, lo, hi);
}

BTEST_API uint64_t btest_gen_u64_range(btest_gen_t *gen, uint64_t lo, uint64_t hi) {
    uint64_t span;
    uint64_t code;
    btest_draw_item_t *it;

    if (!gen) return lo;
    if (lo > hi) {
        uint64_t tmp = lo;
        lo = hi;
        hi = tmp;
    }
    span = hi - lo;

    if (gen->replay_mode && gen->cursor < gen->num_items &&
        gen->items[gen->cursor].kind == BTEST_DRAW_U64)
    {
        it = &gen->items[gen->cursor++];
        it->u64_lo = lo;
        it->u64_hi = hi;
        return btest_decode_u64(it->code, lo, hi);
    }

    code = btest_prng_uniform(&gen->prng_state, span);
    it   = btest_gen_push_item(gen, BTEST_DRAW_U64);
    if (it) {
        it->code   = code;
        it->u64_lo = lo;
        it->u64_hi = hi;
    }
    gen->cursor = gen->num_items;
    return btest_decode_u64(code, lo, hi);
}

BTEST_API double btest_gen_f64_range(btest_gen_t *gen, double lo, double hi) {
    uint64_t code;
    btest_draw_item_t *it;

    if (!gen) return lo;
    if (lo > hi) {
        double tmp = lo;
        lo = hi;
        hi = tmp;
    }

    if (gen->replay_mode && gen->cursor < gen->num_items &&
        gen->items[gen->cursor].kind == BTEST_DRAW_F64)
    {
        it = &gen->items[gen->cursor++];
        it->f64_lo = lo;
        it->f64_hi = hi;
        return btest_decode_f64(it->code, lo, hi);
    }

    code = btest_prng_uniform(&gen->prng_state, BTEST_F64_MAX_CODE);
    it   = btest_gen_push_item(gen, BTEST_DRAW_F64);
    if (it) {
        it->code   = code;
        it->f64_lo = lo;
        it->f64_hi = hi;
    }
    gen->cursor = gen->num_items;
    return btest_decode_f64(code, lo, hi);
}

BTEST_API bool btest_gen_bool(btest_gen_t *gen) {
    return btest_gen_u64_range(gen, 0u, 1u) != 0u;
}

BTEST_API size_t btest_gen_bytes(btest_gen_t *gen, uint8_t *out_buf, size_t max_len) {
    size_t len;
    size_t i;
    btest_draw_item_t *it;

    if (!gen || (!out_buf && max_len > 0)) return 0u;

    if (gen->replay_mode && gen->cursor < gen->num_items &&
        gen->items[gen->cursor].kind == BTEST_DRAW_BYTES)
    {
        it  = &gen->items[gen->cursor++];
        len = (it->buf_len <= max_len) ? it->buf_len : max_len;
        if (len > 0 && out_buf && it->buf) {
            memcpy(out_buf, it->buf, len);
        }
        return len;
    }

    len = (size_t)btest_prng_uniform(&gen->prng_state, (uint64_t)max_len);
    it  = btest_gen_push_item(gen, BTEST_DRAW_BYTES);
    if (!it) return 0u;

    if (len > 0) {
        it->buf = (uint8_t *)btest_alloc_mem(gen->alloc, len);
        if (!it->buf) {
            gen->oom = true;
            return 0u;
        }
        it->buf_len = len;
        it->buf_cap = len;
        for (i = 0; i < len; ++i) {
            it->buf[i] = (uint8_t)btest_prng_uniform(&gen->prng_state, 255u);
        }
        memcpy(out_buf, it->buf, len);
    }
    gen->cursor = gen->num_items;
    return len;
}

BTEST_API size_t btest_gen_ascii_str(btest_gen_t *gen, char *out_buf, size_t max_len) {
    size_t len;
    size_t i;
    btest_draw_item_t *it;

    if (!gen || !out_buf) return 0u;

    if (gen->replay_mode && gen->cursor < gen->num_items &&
        gen->items[gen->cursor].kind == BTEST_DRAW_ASCII)
    {
        it  = &gen->items[gen->cursor++];
        len = (it->buf_len <= max_len) ? it->buf_len : max_len;
        if (len > 0 && it->buf) {
            memcpy(out_buf, it->buf, len);
        }
        out_buf[len] = '\0';
        return len;
    }

    len = (size_t)btest_prng_uniform(&gen->prng_state, (uint64_t)max_len);
    it  = btest_gen_push_item(gen, BTEST_DRAW_ASCII);
    if (!it) {
        out_buf[0] = '\0';
        return 0u;
    }

    if (len > 0) {
        it->buf = (uint8_t *)btest_alloc_mem(gen->alloc, len);
        if (!it->buf) {
            gen->oom   = true;
            out_buf[0] = '\0';
            return 0u;
        }
        it->buf_len = len;
        it->buf_cap = len;
        for (i = 0; i < len; ++i) {
            /* Printable ASCII 0x20 .. 0x7E */
            it->buf[i] = (uint8_t)(0x20u + btest_prng_uniform(&gen->prng_state, 0x7Eu - 0x20u));
        }
        memcpy(out_buf, it->buf, len);
    }
    out_buf[len] = '\0';
    gen->cursor  = gen->num_items;
    return len;
}

static void btest_format_counterexample(
    const btest_draw_item_t *items,
    size_t                   count,
    char                    *out_buf,
    size_t                   buf_cap)
{
    btest_sbuf_t sb;
    size_t i;

    if (!out_buf || buf_cap == 0) return;
    btest_sbuf_init(&sb, NULL);
    btest_sbuf_append_char(&sb, '(');
    for (i = 0; i < count; ++i) {
        const btest_draw_item_t *it = &items[i];
        if (i > 0) btest_sbuf_append_str(&sb, ", ");
        switch (it->kind) {
            case BTEST_DRAW_I64:
                btest_sbuf_printf(&sb, "i64=%" PRId64,
                                  btest_decode_i64(it->code, it->i64_lo, it->i64_hi));
                break;
            case BTEST_DRAW_U64:
                btest_sbuf_printf(&sb, "u64=%" PRIu64,
                                  btest_decode_u64(it->code, it->u64_lo, it->u64_hi));
                break;
            case BTEST_DRAW_F64:
                btest_sbuf_printf(&sb, "f64=%.8g",
                                  btest_decode_f64(it->code, it->f64_lo, it->f64_hi));
                break;
            case BTEST_DRAW_BYTES: {
                size_t j;
                size_t show = (it->buf_len > 16u) ? 16u : it->buf_len;
                btest_sbuf_printf(&sb, "bytes[%zu]=0x", it->buf_len);
                for (j = 0; j < show; ++j) {
                    btest_sbuf_printf(&sb, "%02X", (unsigned int)it->buf[j]);
                }
                if (it->buf_len > show) btest_sbuf_append_str(&sb, "...");
                break;
            }
            case BTEST_DRAW_ASCII: {
                size_t j;
                size_t show = (it->buf_len > 32u) ? 32u : it->buf_len;
                btest_sbuf_printf(&sb, "str[%zu]=\"", it->buf_len);
                for (j = 0; j < show; ++j) {
                    char c = (char)it->buf[j];
                    if (c == '"' || c == '\\') btest_sbuf_append_char(&sb, '\\');
                    btest_sbuf_append_char(&sb, c);
                }
                if (it->buf_len > show) btest_sbuf_append_str(&sb, "...");
                btest_sbuf_append_char(&sb, '"');
                break;
            }
        }
    }
    btest_sbuf_append_char(&sb, ')');
    (void)btest_sbuf_emit(&sb, NULL, out_buf, buf_cap, NULL);
    btest_sbuf_destroy(&sb);
}

static bool btest_replay_fails(
    btest_gen_t       *gen,
    btest_draw_item_t *candidate_items,
    size_t             candidate_count,
    uint64_t           seed,
    btest_prop_fn      prop_fn,
    void              *user_ctx,
    uint32_t          *io_steps,
    uint32_t           max_steps)
{
    bool prop_ok;
    if (*io_steps >= max_steps) return false;
    (*io_steps)++;

    btest_gen_destroy(gen);
    {
        bool ok = false;
        gen->items = btest_gen_clone_items(gen->alloc, candidate_items, candidate_count, &ok);
        if (!ok) return false;
        gen->num_items = candidate_count;
        gen->cap_items = candidate_count;
    }
    gen->replay_mode = true;
    gen->cursor      = 0;
    gen->prng_state  = seed;

    prop_ok = prop_fn(gen, user_ctx);
    return !prop_ok;
}

BTEST_API btest_err_t btest_prop_run(
    const btest_prop_config_t *cfg,
    btest_prop_fn              prop_fn,
    void                      *user_ctx,
    btest_prop_result_t       *out_result)
{
    uint32_t num_trials;
    uint32_t max_shrink;
    uint64_t base_seed;
    btest_alloc_t *a;
    btest_gen_t gen;
    uint32_t trial;

    if (!prop_fn || !out_result) return BTEST_ERR_INVALID_ARG;
    memset(out_result, 0, sizeof(*out_result));

    num_trials = (cfg && cfg->num_trials > 0) ? cfg->num_trials : 100u;
    max_shrink = (cfg && cfg->max_shrink_steps > 0) ? cfg->max_shrink_steps : 500u;
    base_seed  = (cfg && cfg->seed != 0) ? cfg->seed : BTEST_DEFAULT_SEED;
    a          = btest_resolve_alloc(cfg ? cfg->alloc : NULL);

    memset(&gen, 0, sizeof(gen));
    gen.alloc = a;

    for (trial = 0; trial < num_trials; ++trial) {
        uint64_t trial_seed = base_seed ^ ((uint64_t)(trial + 1u) * 0x9E3779B97F4A7C15ULL);
        bool ok;

        btest_gen_clear_items(&gen);
        gen.replay_mode = false;
        gen.prng_state  = trial_seed;

        ok = prop_fn(&gen, user_ctx);
        if (gen.oom) {
            btest_gen_destroy(&gen);
            return BTEST_ERR_OOM;
        }
        out_result->trials_run = trial + 1u;

        if (!ok) {
            bool clone_ok = false;
            size_t best_count = gen.num_items;
            btest_draw_item_t *best = btest_gen_clone_items(a, gen.items, best_count, &clone_ok);
            uint32_t steps = 0;
            uint32_t shrinks = 0;
            bool improved = true;

            if (!clone_ok) {
                btest_gen_destroy(&gen);
                return BTEST_ERR_OOM;
            }

            out_result->passed       = false;
            out_result->failed_trial = trial;
            out_result->failing_seed = trial_seed;
            btest_format_counterexample(
                best, best_count,
                out_result->original_counterexample,
                sizeof(out_result->original_counterexample));

            /* Multi-pass coordinate & delta-debugging shrinker */
            while (improved && steps < max_shrink) {
                size_t idx;
                improved = false;

                for (idx = 0; idx < best_count && steps < max_shrink; ++idx) {
                    btest_draw_item_t *it = &best[idx];

                    if (it->kind == BTEST_DRAW_I64 ||
                        it->kind == BTEST_DRAW_U64 ||
                        it->kind == BTEST_DRAW_F64)
                    {
                        uint64_t orig_code = it->code;
                        if (orig_code == 0u) continue;

                        /* Try 0 immediately first */
                        it->code = 0u;
                        if (btest_replay_fails(
                                &gen, best, best_count, trial_seed,
                                prop_fn, user_ctx, &steps, max_shrink))
                        {
                            shrinks++;
                            improved = true;
                            continue;
                        }
                        it->code = orig_code;

                        /* Binary search in [1, orig_code) for minimal failing code */
                        {
                            uint64_t lo_c = 1u;
                            uint64_t hi_c = orig_code;
                            while (lo_c < hi_c && steps < max_shrink) {
                                uint64_t mid = lo_c + (hi_c - lo_c) / 2u;
                                it->code = mid;
                                if (btest_replay_fails(
                                        &gen, best, best_count, trial_seed,
                                        prop_fn, user_ctx, &steps, max_shrink))
                                {
                                    orig_code = mid;
                                    hi_c      = mid;
                                    shrinks++;
                                    improved  = true;
                                } else {
                                    lo_c = mid + 1u;
                                }
                            }
                            it->code = orig_code;
                        }
                    } else if (it->kind == BTEST_DRAW_BYTES || it->kind == BTEST_DRAW_ASCII) {
                        /* 1. Chunk deletion (ddmin style: empty, halves, quarters, single elements) */
                        if (it->buf_len > 0 && it->buf != NULL) {
                            size_t saved_len = it->buf_len;
                            uint8_t *saved = (uint8_t *)btest_alloc_mem(a, saved_len);
                            if (!saved) {
                                btest_free_cloned_items(a, best, best_count);
                                btest_gen_destroy(&gen);
                                return BTEST_ERR_OOM;
                            }
                            memcpy(saved, it->buf, saved_len);

                            /* Try empty buffer first */
                            it->buf_len = 0;
                            if (btest_replay_fails(
                                    &gen, best, best_count, trial_seed,
                                    prop_fn, user_ctx, &steps, max_shrink))
                            {
                                btest_free_mem(a, saved, saved_len);
                                shrinks++;
                                improved = true;
                                continue;
                            }
                            memcpy(it->buf, saved, saved_len);
                            it->buf_len = saved_len;

                            /* Delete chunks of decreasing size */
                            {
                                size_t chunk = (it->buf_len + 1u) / 2u;
                                while (chunk >= 1u && it->buf_len > 0 && steps < max_shrink) {
                                    size_t pos = 0;
                                    while (pos < it->buf_len && steps < max_shrink) {
                                        size_t rem = (pos + chunk <= it->buf_len)
                                                   ? chunk : (it->buf_len - pos);
                                        size_t cur_len = it->buf_len;
                                        memcpy(saved, it->buf, cur_len);
                                        if (pos + rem < cur_len) {
                                            memmove(it->buf + pos,
                                                    it->buf + pos + rem,
                                                    cur_len - (pos + rem));
                                        }
                                        it->buf_len = cur_len - rem;
                                        if (btest_replay_fails(
                                                &gen, best, best_count, trial_seed,
                                                prop_fn, user_ctx, &steps, max_shrink))
                                        {
                                            shrinks++;
                                            improved = true;
                                        } else {
                                            memcpy(it->buf, saved, cur_len);
                                            it->buf_len = cur_len;
                                            pos += chunk;
                                        }
                                    }
                                    if (chunk == 1u) break;
                                    chunk /= 2u;
                                }
                            }
                            btest_free_mem(a, saved, saved_len);
                        }

                        /* 2. Shrink individual byte/character values toward target ('a' or 0x00) */
                        {
                            uint8_t target = (it->kind == BTEST_DRAW_ASCII) ? (uint8_t)'a' : 0u;
                            size_t b_idx;
                            for (b_idx = 0; b_idx < it->buf_len && steps < max_shrink; ++b_idx) {
                                uint8_t orig_b = it->buf[b_idx];
                                if (orig_b == target) continue;
                                it->buf[b_idx] = target;
                                if (btest_replay_fails(
                                        &gen, best, best_count, trial_seed,
                                        prop_fn, user_ctx, &steps, max_shrink))
                                {
                                    shrinks++;
                                    improved = true;
                                } else {
                                    it->buf[b_idx] = orig_b;
                                }
                            }
                        }
                    }
                }
            }

            out_result->shrink_steps_used  = steps;
            out_result->successful_shrinks = shrinks;
            btest_format_counterexample(
                best, best_count,
                out_result->shrunk_counterexample,
                sizeof(out_result->shrunk_counterexample));

            btest_free_cloned_items(a, best, best_count);
            btest_gen_destroy(&gen);
            return BTEST_OK;
        }
    }

    out_result->passed = true;
    btest_gen_destroy(&gen);
    return BTEST_OK;
}

BTEST_API bool btest_assert_prop(
    btest_ctx_t               *ctx,
    const btest_prop_config_t *cfg,
    btest_prop_fn              prop_fn,
    void                      *user_ctx,
    const char                *prop_expr,
    const char                *file,
    int                        line,
    bool                       is_fatal)
{
    btest_prop_config_t eff_cfg;
    btest_prop_result_t res;
    btest_err_t err;
    btest_sbuf_t detail;

    memset(&eff_cfg, 0, sizeof(eff_cfg));
    if (cfg) eff_cfg = *cfg;
    if (eff_cfg.seed == 0 && ctx && ctx->runner) {
        eff_cfg.seed = ctx->runner->random_seed;
    }
    if (!eff_cfg.alloc && ctx && ctx->runner) {
        eff_cfg.alloc = ctx->runner->alloc;
    }

    err = btest_prop_run(&eff_cfg, prop_fn, user_ctx, &res);
    if (err == BTEST_OK && res.passed) {
        btest_record_check_pass(ctx);
        return true;
    }

    btest_sbuf_init(&detail, eff_cfg.alloc);
    if (err != BTEST_OK) {
        btest_sbuf_printf(&detail, "property runner error: %s", btest_err_str(err));
    } else {
        btest_sbuf_printf(
            &detail,
            "property failed on trial %u (seed=0x%" PRIx64 ", shrunk %u times in %u steps)\n"
            "  minimal counterexample:  %s\n"
            "  original counterexample: %s",
            res.failed_trial, res.failing_seed,
            res.successful_shrinks, res.shrink_steps_used,
            res.shrunk_counterexample, res.original_counterexample);
    }
    btest_record_failure(
        ctx, file, line, is_fatal, 0, prop_expr,
        detail.data ? detail.data : "property failed");
    btest_sbuf_destroy(&detail);
    if (is_fatal) btest_abort_case_now(ctx);
    return false;
}

/* =========================================================================
 * 2. Monotonic Nanosecond Micro-Benchmark Harness
 * ========================================================================= */
BTEST_API uint64_t btest_clock_monotonic_ns(void) {
    struct timespec ts;
#if defined(CLOCK_MONOTONIC)
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
        return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
    }
#endif
#if defined(TIME_UTC)
    if (timespec_get(&ts, TIME_UTC) == TIME_UTC) {
        return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
    }
#endif
    return (uint64_t)((double)clock() * (1000000000.0 / (double)CLOCKS_PER_SEC));
}

static void btest_sort_f64(double *arr, uint32_t n) {
    uint32_t i;
    for (i = 1u; i < n; ++i) {
        double key = arr[i];
        uint32_t j = i;
        while (j > 0u && arr[j - 1u] > key) {
            arr[j] = arr[j - 1u];
            --j;
        }
        arr[j] = key;
    }
}

#define BTEST_BENCH_MAX_SAMPLES 101u
#define BTEST_BENCH_MIN_SAMPLES  15u

BTEST_API btest_err_t btest_bench_run(
    const char           *name,
    btest_bench_fn        bench_fn,
    void                 *user_ctx,
    uint64_t              warmup_ns,
    uint64_t              target_time_ns,
    size_t                bytes_per_iter,
    btest_bench_result_t *out_res)
{
    double samples[BTEST_BENCH_MAX_SAMPLES];
    uint64_t batch_size = 1u;
    uint64_t warm_elapsed = 0u;
    uint64_t min_batch_ns;
    uint32_t desired_samples;
    uint32_t num_samples = 0u;
    uint64_t total_iters = 0u;
    uint64_t total_ns    = 0u;
    double sum_ns        = 0.0;
    double sum_sq        = 0.0;
    uint32_t s;

    if (!bench_fn || !out_res) return BTEST_ERR_INVALID_ARG;
    memset(out_res, 0, sizeof(*out_res));
    out_res->name = name ? name : "unnamed_bench";

    if (target_time_ns == 0u) {
        target_time_ns = 10000000ULL; /* default 10 ms */
    }

    desired_samples = 31u;
    min_batch_ns    = target_time_ns / (uint64_t)desired_samples;
    if (min_batch_ns < 5000ULL) {
        min_batch_ns = 5000ULL; /* >= 5 us per sample batch so clock overhead is negligible */
    }
    if (min_batch_ns > target_time_ns && target_time_ns >= 1000ULL) {
        min_batch_ns = target_time_ns;
    }

    /* Phase 1: Warmup & automatic batch-size calibration */
    for (;;) {
        uint64_t i;
        uint64_t t0 = btest_clock_monotonic_ns();
        for (i = 0; i < batch_size; ++i) {
            bench_fn(user_ctx);
        }
        uint64_t dt = btest_clock_monotonic_ns() - t0;
        warm_elapsed += dt;

        if (dt < min_batch_ns && batch_size < (1ULL << 30u)) {
            uint64_t factor = (dt > 0u) ? ((min_batch_ns / dt) + 1u) : 4u;
            if (factor < 2u)  factor = 2u;
            if (factor > 16u) factor = 16u;
            batch_size *= factor;
            if (warm_elapsed >= warmup_ns && dt >= 2000ULL) {
                break;
            }
            continue;
        }
        if (warm_elapsed >= warmup_ns) {
            break;
        }
    }

    /* Phase 2: Timed sample batches */
    while (num_samples < BTEST_BENCH_MAX_SAMPLES) {
        uint64_t i;
        uint64_t t0 = btest_clock_monotonic_ns();
        for (i = 0; i < batch_size; ++i) {
            bench_fn(user_ctx);
        }
        uint64_t dt = btest_clock_monotonic_ns() - t0;
        if (dt == 0u) dt = 1u;

        samples[num_samples++] = (double)dt / (double)batch_size;
        total_iters += batch_size;
        total_ns    += dt;

        if (num_samples >= BTEST_BENCH_MIN_SAMPLES && total_ns >= target_time_ns) {
            break;
        }
    }

    btest_sort_f64(samples, num_samples);

    for (s = 0; s < num_samples; ++s) {
        sum_ns += samples[s];
    }
    out_res->iterations  = total_iters;
    out_res->batch_size  = batch_size;
    out_res->num_samples = num_samples;
    out_res->min_ns      = samples[0];
    if ((num_samples & 1u) != 0u) {
        out_res->median_ns = samples[num_samples / 2u];
    } else {
        out_res->median_ns = 0.5 * (samples[(num_samples / 2u) - 1u] + samples[num_samples / 2u]);
    }
    out_res->mean_ns = sum_ns / (double)num_samples;
    {
        uint32_t p95_idx = (uint32_t)(((uint64_t)(num_samples - 1u) * 95u) / 100u);
        out_res->p95_ns = samples[p95_idx];
    }
    for (s = 0; s < num_samples; ++s) {
        double d = samples[s] - out_res->mean_ns;
        sum_sq += d * d;
    }
    out_res->stddev_ns = (num_samples > 1u)
                       ? sqrt(sum_sq / (double)(num_samples - 1u))
                       : 0.0;

    if (total_ns > 0u) {
        double sec = (double)total_ns * 1e-9;
        out_res->ops_per_sec   = (double)total_iters / sec;
        out_res->bytes_per_sec = out_res->ops_per_sec * (double)bytes_per_iter;
    }
    return BTEST_OK;
}

BTEST_API btest_err_t btest_bench_format(
    const btest_bench_result_t *res,
    char                       *out_buf,
    size_t                      buf_cap,
    size_t                     *out_len)
{
    btest_sbuf_t sb;
    btest_err_t err;

    if (!res || (!out_buf && buf_cap > 0)) return BTEST_ERR_INVALID_ARG;
    btest_sbuf_init(&sb, NULL);
    btest_sbuf_printf(
        &sb,
        "[BENCH] %-24s | iters=%-10" PRIu64 " | min=%8.2f ns | med=%8.2f ns | p95=%8.2f ns | +-%.2f ns | %.2e ops/s",
        res->name ? res->name : "bench",
        res->iterations,
        res->min_ns,
        res->median_ns,
        res->p95_ns,
        res->stddev_ns,
        res->ops_per_sec);
    if (res->bytes_per_sec > 0.0) {
        btest_sbuf_printf(&sb, " | %.2f MB/s", res->bytes_per_sec / (1024.0 * 1024.0));
    }
    err = btest_sbuf_emit(&sb, NULL, out_buf, buf_cap, out_len);
    btest_sbuf_destroy(&sb);
    return err;
}
