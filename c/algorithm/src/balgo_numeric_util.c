/*
 * balgo_numeric_util.c - C++17 scans/reductions, clamp, power, hex & comparators
 *
 * Mirrors Boost.Algorithm:
 *   - boost/algorithm/cxx17/{for_each_n,reduce,transform_reduce,inclusive_scan,
 *     exclusive_scan,transform_inclusive_scan,transform_exclusive_scan}.hpp
 *   - boost/algorithm/{clamp,is_clamped,algorithm,hex}.hpp
 */

#include "balgo_internal.h"

BALGO_API const char *balgo_status_string(balgo_status_t status) {
    switch (status) {
        case BALGO_OK:                 return "No error";
        case BALGO_ERR_INVALID_ARG:    return "Invalid argument";
        case BALGO_ERR_ALLOC:          return "Out of memory";
        case BALGO_ERR_NON_HEX_INPUT:  return "Input contains non-hexadecimal character";
        case BALGO_ERR_NOT_ENOUGH_INPUT:return "Hexadecimal input has odd number of digits";
        case BALGO_ERR_BUFFER_TOO_SMALL:return "Output buffer too small";
        case BALGO_ERR_BAD_PERMUTATION:return "Invalid permutation index sequence";
        default:                       return "Unknown status";
    }
}

/* -------------------------------------------------------------------------
 * Standard Comparators
 * ------------------------------------------------------------------------- */
BALGO_API int balgo_cmp_i32(const void *a, const void *b, void *ctx) {
    (void)ctx;
    int32_t x = *(const int32_t *)a;
    int32_t y = *(const int32_t *)b;
    return (x < y) ? -1 : (x > y ? 1 : 0);
}

BALGO_API int balgo_cmp_i64(const void *a, const void *b, void *ctx) {
    (void)ctx;
    int64_t x = *(const int64_t *)a;
    int64_t y = *(const int64_t *)b;
    return (x < y) ? -1 : (x > y ? 1 : 0);
}

BALGO_API int balgo_cmp_u64(const void *a, const void *b, void *ctx) {
    (void)ctx;
    uint64_t x = *(const uint64_t *)a;
    uint64_t y = *(const uint64_t *)b;
    return (x < y) ? -1 : (x > y ? 1 : 0);
}

BALGO_API int balgo_cmp_f64(const void *a, const void *b, void *ctx) {
    (void)ctx;
    double x = *(const double *)a;
    double y = *(const double *)b;
    return (x < y) ? -1 : (x > y ? 1 : 0);
}

BALGO_API int balgo_cmp_cstr(const void *a, const void *b, void *ctx) {
    (void)ctx;
    const char *sa = *(const char *const *)a;
    const char *sb = *(const char *const *)b;
    if (!sa && !sb) return 0;
    if (!sa) return -1;
    if (!sb) return 1;
    return strcmp(sa, sb);
}

/* -------------------------------------------------------------------------
 * Small stack-or-heap scratch buffer helper
 * ------------------------------------------------------------------------- */
static void *ba_scratch_alloc(size_t bytes, unsigned char *stack_buf, size_t stack_cap) {
    if (bytes <= stack_cap) return stack_buf;
    return malloc(bytes);
}

static void ba_scratch_free(void *ptr, const unsigned char *stack_buf) {
    if (ptr && ptr != (const void *)stack_buf) free(ptr);
}

/* -------------------------------------------------------------------------
 * 1. C++17 Reductions & Prefix Scans
 * ------------------------------------------------------------------------- */
BALGO_API void balgo_for_each_n(void *base, size_t n, size_t elem_size, balgo_visit_fn fn, void *ctx) {
    if (!base || elem_size == 0 || !fn) return;
    for (size_t i = 0; i < n; ++i) {
        fn(ba_ptr(base, i, elem_size), i, ctx);
    }
}

BALGO_API balgo_status_t balgo_reduce(
    const void *base, size_t count, size_t elem_size,
    const void *init_val, balgo_binop_fn op, void *ctx, void *out_result)
{
    if (!init_val || !op || !out_result || elem_size == 0 || (count > 0 && !base)) {
        return BALGO_ERR_INVALID_ARG;
    }

    unsigned char sbuf[128];
    unsigned char *acc = (unsigned char *)ba_scratch_alloc(elem_size * 2u, sbuf, sizeof(sbuf));
    if (!acc) return BALGO_ERR_ALLOC;
    unsigned char *next = acc + elem_size;

    memcpy(acc, init_val, elem_size);
    for (size_t i = 0; i < count; ++i) {
        op(acc, ba_cptr(base, i, elem_size), next, ctx);
        memcpy(acc, next, elem_size);
    }
    memcpy(out_result, acc, elem_size);
    ba_scratch_free(acc, sbuf);
    return BALGO_OK;
}

BALGO_API balgo_status_t balgo_transform_reduce_unary(
    const void *base, size_t count,
    size_t in_elem_size, size_t acc_elem_size,
    const void *init_val,
    balgo_unary_fn transform_op,
    balgo_binop_fn reduce_op,
    void *ctx,
    void *out_result)
{
    if (!init_val || !transform_op || !reduce_op || !out_result ||
        in_elem_size == 0 || acc_elem_size == 0 || (count > 0 && !base)) {
        return BALGO_ERR_INVALID_ARG;
    }

    unsigned char sbuf[192];
    unsigned char *acc = (unsigned char *)ba_scratch_alloc(acc_elem_size * 3u, sbuf, sizeof(sbuf));
    if (!acc) return BALGO_ERR_ALLOC;
    unsigned char *mapped = acc + acc_elem_size;
    unsigned char *next   = acc + acc_elem_size * 2u;

    memcpy(acc, init_val, acc_elem_size);
    for (size_t i = 0; i < count; ++i) {
        transform_op(ba_cptr(base, i, in_elem_size), mapped, ctx);
        reduce_op(acc, mapped, next, ctx);
        memcpy(acc, next, acc_elem_size);
    }
    memcpy(out_result, acc, acc_elem_size);
    ba_scratch_free(acc, sbuf);
    return BALGO_OK;
}

BALGO_API balgo_status_t balgo_transform_reduce(
    const void *base1, const void *base2, size_t count,
    size_t in_elem_size, size_t acc_elem_size,
    const void *init_val,
    balgo_binop_fn transform_op,
    balgo_binop_fn reduce_op,
    void *ctx,
    void *out_result)
{
    if (!init_val || !transform_op || !reduce_op || !out_result ||
        in_elem_size == 0 || acc_elem_size == 0 || (count > 0 && (!base1 || !base2))) {
        return BALGO_ERR_INVALID_ARG;
    }

    unsigned char sbuf[192];
    unsigned char *acc = (unsigned char *)ba_scratch_alloc(acc_elem_size * 3u, sbuf, sizeof(sbuf));
    if (!acc) return BALGO_ERR_ALLOC;
    unsigned char *mapped = acc + acc_elem_size;
    unsigned char *next   = acc + acc_elem_size * 2u;

    memcpy(acc, init_val, acc_elem_size);
    for (size_t i = 0; i < count; ++i) {
        transform_op(ba_cptr(base1, i, in_elem_size), ba_cptr(base2, i, in_elem_size), mapped, ctx);
        reduce_op(acc, mapped, next, ctx);
        memcpy(acc, next, acc_elem_size);
    }
    memcpy(out_result, acc, acc_elem_size);
    ba_scratch_free(acc, sbuf);
    return BALGO_OK;
}

BALGO_API balgo_status_t balgo_inclusive_scan(
    const void *in, void *out, size_t count, size_t elem_size,
    const void *optional_init,
    balgo_binop_fn op, void *ctx)
{
    if (count == 0) return BALGO_OK;
    if (!in || !out || elem_size == 0 || !op) return BALGO_ERR_INVALID_ARG;

    unsigned char sbuf[128];
    unsigned char *acc = (unsigned char *)ba_scratch_alloc(elem_size * 2u, sbuf, sizeof(sbuf));
    if (!acc) return BALGO_ERR_ALLOC;
    unsigned char *next = acc + elem_size;

    size_t start = 0;
    if (optional_init) {
        op(optional_init, ba_cptr(in, 0, elem_size), acc, ctx);
        memcpy(ba_ptr(out, 0, elem_size), acc, elem_size);
        start = 1u;
    } else {
        memcpy(acc, ba_cptr(in, 0, elem_size), elem_size);
        memcpy(ba_ptr(out, 0, elem_size), acc, elem_size);
        start = 1u;
    }

    for (size_t i = start; i < count; ++i) {
        op(acc, ba_cptr(in, i, elem_size), next, ctx);
        memcpy(acc, next, elem_size);
        memcpy(ba_ptr(out, i, elem_size), acc, elem_size);
    }

    ba_scratch_free(acc, sbuf);
    return BALGO_OK;
}

BALGO_API balgo_status_t balgo_exclusive_scan(
    const void *in, void *out, size_t count, size_t elem_size,
    const void *init_val,
    balgo_binop_fn op, void *ctx)
{
    if (!init_val || elem_size == 0 || !op) return BALGO_ERR_INVALID_ARG;
    if (count == 0) return BALGO_OK;
    if (!in || !out) return BALGO_ERR_INVALID_ARG;

    unsigned char sbuf[128];
    unsigned char *acc = (unsigned char *)ba_scratch_alloc(elem_size * 2u, sbuf, sizeof(sbuf));
    if (!acc) return BALGO_ERR_ALLOC;
    unsigned char *next = acc + elem_size;

    memcpy(acc, init_val, elem_size);
    for (size_t i = 0; i < count; ++i) {
        op(acc, ba_cptr(in, i, elem_size), next, ctx);
        /* Write previous acc AFTER reading in[i] so in == out is 100% safe */
        memcpy(ba_ptr(out, i, elem_size), acc, elem_size);
        memcpy(acc, next, elem_size);
    }

    ba_scratch_free(acc, sbuf);
    return BALGO_OK;
}

BALGO_API balgo_status_t balgo_transform_inclusive_scan(
    const void *in, void *out, size_t count,
    size_t in_elem_size, size_t out_elem_size,
    balgo_unary_fn transform_op,
    const void *optional_init,
    balgo_binop_fn combine_op,
    void *ctx)
{
    if (count == 0) return BALGO_OK;
    if (!in || !out || in_elem_size == 0 || out_elem_size == 0 || !transform_op || !combine_op) {
        return BALGO_ERR_INVALID_ARG;
    }

    unsigned char sbuf[192];
    unsigned char *acc = (unsigned char *)ba_scratch_alloc(out_elem_size * 3u, sbuf, sizeof(sbuf));
    if (!acc) return BALGO_ERR_ALLOC;
    unsigned char *mapped = acc + out_elem_size;
    unsigned char *next   = acc + out_elem_size * 2u;

    transform_op(ba_cptr(in, 0, in_elem_size), mapped, ctx);
    if (optional_init) {
        combine_op(optional_init, mapped, acc, ctx);
    } else {
        memcpy(acc, mapped, out_elem_size);
    }
    memcpy(ba_ptr(out, 0, out_elem_size), acc, out_elem_size);

    for (size_t i = 1u; i < count; ++i) {
        transform_op(ba_cptr(in, i, in_elem_size), mapped, ctx);
        combine_op(acc, mapped, next, ctx);
        memcpy(acc, next, out_elem_size);
        memcpy(ba_ptr(out, i, out_elem_size), acc, out_elem_size);
    }

    ba_scratch_free(acc, sbuf);
    return BALGO_OK;
}

BALGO_API balgo_status_t balgo_transform_exclusive_scan(
    const void *in, void *out, size_t count,
    size_t in_elem_size, size_t out_elem_size,
    const void *init_val,
    balgo_unary_fn transform_op,
    balgo_binop_fn combine_op,
    void *ctx)
{
    if (!init_val || in_elem_size == 0 || out_elem_size == 0 || !transform_op || !combine_op) {
        return BALGO_ERR_INVALID_ARG;
    }
    if (count == 0) return BALGO_OK;
    if (!in || !out) return BALGO_ERR_INVALID_ARG;

    unsigned char sbuf[192];
    unsigned char *acc = (unsigned char *)ba_scratch_alloc(out_elem_size * 3u, sbuf, sizeof(sbuf));
    if (!acc) return BALGO_ERR_ALLOC;
    unsigned char *mapped = acc + out_elem_size;
    unsigned char *next   = acc + out_elem_size * 2u;

    memcpy(acc, init_val, out_elem_size);
    for (size_t i = 0; i < count; ++i) {
        transform_op(ba_cptr(in, i, in_elem_size), mapped, ctx);
        combine_op(acc, mapped, next, ctx);
        memcpy(ba_ptr(out, i, out_elem_size), acc, out_elem_size);
        memcpy(acc, next, out_elem_size);
    }

    ba_scratch_free(acc, sbuf);
    return BALGO_OK;
}

/* -------------------------------------------------------------------------
 * 2. Clamp & is_clamped
 * ------------------------------------------------------------------------- */
BALGO_API const void *balgo_clamp(const void *val, const void *lo, const void *hi, balgo_cmp_fn cmp, void *ctx) {
    if (!val || !lo || !hi || !cmp) return val;
    if (cmp(val, lo, ctx) < 0) return lo;
    if (cmp(hi, val, ctx) < 0) return hi;
    return val;
}

BALGO_API void balgo_clamp_range(
    const void *in, void *out, size_t count, size_t elem_size,
    const void *lo, const void *hi, balgo_cmp_fn cmp, void *ctx)
{
    if (!in || !out || count == 0 || elem_size == 0 || !lo || !hi || !cmp) return;
    for (size_t i = 0; i < count; ++i) {
        const void *clamped = balgo_clamp(ba_cptr(in, i, elem_size), lo, hi, cmp, ctx);
        if (ba_ptr(out, i, elem_size) != clamped) {
            memcpy(ba_ptr(out, i, elem_size), clamped, elem_size);
        }
    }
}

BALGO_API bool balgo_is_clamped(const void *val, const void *lo, const void *hi, balgo_cmp_fn cmp, void *ctx) {
    if (!val || !lo || !hi || !cmp) return false;
    return !(cmp(val, lo, ctx) < 0) && !(cmp(hi, val, ctx) < 0);
}

BALGO_API int64_t balgo_clamp_i64(int64_t val, int64_t lo, int64_t hi) {
    return (val < lo) ? lo : ((hi < val) ? hi : val);
}

BALGO_API uint64_t balgo_clamp_u64(uint64_t val, uint64_t lo, uint64_t hi) {
    return (val < lo) ? lo : ((hi < val) ? hi : val);
}

BALGO_API double balgo_clamp_f64(double val, double lo, double hi) {
    return (val < lo) ? lo : ((hi < val) ? hi : val);
}

BALGO_API bool balgo_is_clamped_i64(int64_t val, int64_t lo, int64_t hi) {
    return !(val < lo) && !(hi < val);
}

BALGO_API bool balgo_is_clamped_f64(double val, double lo, double hi) {
    return !(val < lo) && !(hi < val);
}

/* -------------------------------------------------------------------------
 * 3. Power (<boost/algorithm/algorithm.hpp>: O(log exp) monoid squaring)
 * ------------------------------------------------------------------------- */
BALGO_API int64_t balgo_power_i64(int64_t base, uint64_t exp) {
    int64_t result = 1;
    while (exp > 0) {
        if (exp & 1u) result *= base;
        exp >>= 1u;
        if (exp > 0) base *= base;
    }
    return result;
}

BALGO_API double balgo_power_f64(double base, uint64_t exp) {
    double result = 1.0;
    while (exp > 0) {
        if (exp & 1u) result *= base;
        exp >>= 1u;
        if (exp > 0) base *= base;
    }
    return result;
}

BALGO_API balgo_status_t balgo_power(
    const void *base_elem, uint64_t exp, size_t elem_size,
    const void *identity_elem,
    balgo_binop_fn op, void *ctx, void *out_result)
{
    if (!base_elem || elem_size == 0 || !op || !out_result) return BALGO_ERR_INVALID_ARG;
    if (exp == 0) {
        if (!identity_elem) return BALGO_ERR_INVALID_ARG;
        memcpy(out_result, identity_elem, elem_size);
        return BALGO_OK;
    }

    unsigned char sbuf[192];
    unsigned char *cur = (unsigned char *)ba_scratch_alloc(elem_size * 3u, sbuf, sizeof(sbuf));
    if (!cur) return BALGO_ERR_ALLOC;
    unsigned char *acc = cur + elem_size;
    unsigned char *tmp = cur + elem_size * 2u;

    memcpy(cur, base_elem, elem_size);
    while ((exp & 1u) == 0) {
        op(cur, cur, tmp, ctx);
        memcpy(cur, tmp, elem_size);
        exp >>= 1u;
    }
    memcpy(acc, cur, elem_size);
    exp >>= 1u;

    while (exp > 0) {
        op(cur, cur, tmp, ctx);
        memcpy(cur, tmp, elem_size);
        if (exp & 1u) {
            op(acc, cur, tmp, ctx);
            memcpy(acc, tmp, elem_size);
        }
        exp >>= 1u;
    }

    memcpy(out_result, acc, elem_size);
    ba_scratch_free(cur, sbuf);
    return BALGO_OK;
}

/* -------------------------------------------------------------------------
 * 4. Hex / Hex_lower / Unhex (<boost/algorithm/hex.hpp>)
 * ------------------------------------------------------------------------- */
static balgo_status_t ba_hex_impl(
    const uint8_t *in, size_t in_len,
    char *out, size_t out_cap, size_t *out_written,
    bool lower)
{
    const char *digits = lower ? "0123456789abcdef" : "0123456789ABCDEF";
    size_t needed = in_len * 2u;
    if (out_written) *out_written = needed;
    if (in_len > 0 && !in) return BALGO_ERR_INVALID_ARG;
    if (!out || out_cap < needed + 1u) return BALGO_ERR_BUFFER_TOO_SMALL;

    for (size_t i = 0; i < in_len; ++i) {
        uint8_t b = in[i];
        out[i * 2u]      = digits[(b >> 4u) & 0x0Fu];
        out[i * 2u + 1u] = digits[b & 0x0Fu];
    }
    out[needed] = '\0';
    return BALGO_OK;
}

BALGO_API balgo_status_t balgo_hex(const uint8_t *in, size_t in_len, char *out, size_t out_cap, size_t *out_written) {
    return ba_hex_impl(in, in_len, out, out_cap, out_written, false);
}

BALGO_API balgo_status_t balgo_hex_lower(const uint8_t *in, size_t in_len, char *out, size_t out_cap, size_t *out_written) {
    return ba_hex_impl(in, in_len, out, out_cap, out_written, true);
}

BALGO_API char *balgo_hex_alloc(const uint8_t *in, size_t in_len, bool lowercase) {
    if (in_len > 0 && !in) return NULL;
    size_t cap = in_len * 2u + 1u;
    char *buf = (char *)malloc(cap);
    if (!buf) return NULL;
    if (ba_hex_impl(in, in_len, buf, cap, NULL, lowercase) != BALGO_OK) {
        free(buf);
        return NULL;
    }
    return buf;
}

static int ba_hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

BALGO_API balgo_status_t balgo_unhex(
    const char *hex_in, size_t hex_len,
    uint8_t *out, size_t out_cap, size_t *out_written)
{
    if (hex_len > 0 && !hex_in) return BALGO_ERR_INVALID_ARG;
    /* Validate non-hex characters first or odd length, matching Boost.Hex */
    for (size_t i = 0; i < hex_len; ++i) {
        if (ba_hex_nibble(hex_in[i]) < 0) {
            if (out_written) *out_written = 0;
            return BALGO_ERR_NON_HEX_INPUT;
        }
    }
    if ((hex_len & 1u) != 0) {
        if (out_written) *out_written = 0;
        return BALGO_ERR_NOT_ENOUGH_INPUT;
    }

    size_t needed = hex_len / 2u;
    if (out_written) *out_written = needed;
    if (needed == 0) return BALGO_OK;
    if (!out || out_cap < needed) return BALGO_ERR_BUFFER_TOO_SMALL;

    for (size_t i = 0; i < needed; ++i) {
        int hi = ba_hex_nibble(hex_in[i * 2u]);
        int lo = ba_hex_nibble(hex_in[i * 2u + 1u]);
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return BALGO_OK;
}

BALGO_API uint8_t *balgo_unhex_alloc(
    const char *hex_in, size_t hex_len,
    size_t *out_len, balgo_status_t *out_status)
{
    if (out_len) *out_len = 0;
    size_t needed = 0;
    balgo_status_t st = balgo_unhex(hex_in, hex_len, NULL, 0, &needed);
    if (st != BALGO_OK && st != BALGO_ERR_BUFFER_TOO_SMALL) {
        if (out_status) *out_status = st;
        return NULL;
    }
    uint8_t *buf = (uint8_t *)malloc(needed > 0 ? needed : 1u);
    if (!buf) {
        if (out_status) *out_status = BALGO_ERR_ALLOC;
        return NULL;
    }
    st = balgo_unhex(hex_in, hex_len, buf, needed > 0 ? needed : 1u, out_len);
    if (out_status) *out_status = st;
    if (st != BALGO_OK) {
        free(buf);
        return NULL;
    }
    return buf;
}
