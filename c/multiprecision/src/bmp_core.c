/*
 * bmp_core.c - Allocator, lifecycle, string parsing, comparisons, and bit inspection
 */

#include "bmp_internal.h"

/* -------------------------------------------------------------------------
 * Default Allocator & Error Strings
 * ------------------------------------------------------------------------- */
static void *bmp_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0) bytes = 1u;
    if (align <= 16u) return malloc(bytes);
    if ((align & (align - 1u)) != 0u) {
        size_t p = 16u;
        while (p < align) p <<= 1u;
        align = p;
    }
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) return NULL;
    uintptr_t start = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    return (void *)aligned;
}

static void bmp_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) return;
    if (align <= 16u) free(ptr);
    else              free(((void **)ptr)[-1]);
}

static bmp_alloc_t bmp_g_default_alloc = {
    bmp_default_alloc_fn,
    bmp_default_free_fn,
    NULL
};

BMP_API bmp_alloc_t *bmp_default_alloc(void) {
    return &bmp_g_default_alloc;
}

BMP_API const char *bmp_err_str(bmp_err_t err) {
    switch (err) {
        case BMP_OK:                   return "ok";
        case BMP_ERR_INVALID_ARG:      return "invalid argument";
        case BMP_ERR_OOM:              return "out of memory";
        case BMP_ERR_DIV_BY_ZERO:      return "division by zero";
        case BMP_ERR_PARSE:            return "invalid integer string";
        case BMP_ERR_BUFFER_TOO_SMALL: return "output buffer too small";
        case BMP_ERR_NEGATIVE_EXP:     return "negative exponent not allowed";
        case BMP_ERR_OUT_OF_RANGE:     return "value out of target integer range";
        default:                       return "error";
    }
}

/* -------------------------------------------------------------------------
 * Internal Capacity & Limb Helpers
 * ------------------------------------------------------------------------- */
BMP_INTERNAL bmp_err_t bmp_reserve_limbs(bmp_int_t *x, size_t min_cap) {
    x->alloc = bmp_resolve_alloc(x->alloc);
    if (min_cap <= x->cap) return BMP_OK;
    if (min_cap > SIZE_MAX / sizeof(uint32_t)) return BMP_ERR_OOM;

    size_t ncap = (x->cap == 0) ? 4u : x->cap;
    while (ncap < min_cap) {
        if (ncap > (SIZE_MAX / sizeof(uint32_t)) / 2u) {
            ncap = min_cap;
            break;
        }
        ncap *= 2u;
    }

    uint32_t *nlimbs = (uint32_t *)bmp_raw_alloc(x->alloc, ncap * sizeof(uint32_t));
    if (!nlimbs) return BMP_ERR_OOM;

    if (x->size > 0 && x->limbs) {
        memcpy(nlimbs, x->limbs, x->size * sizeof(uint32_t));
    }
    if (x->limbs) {
        bmp_raw_free(x->alloc, x->limbs, x->cap * sizeof(uint32_t));
    }
    x->limbs = nlimbs;
    x->cap   = ncap;
    return BMP_OK;
}

BMP_INTERNAL int bmp_limbs_cmp(const uint32_t *a, size_t an, const uint32_t *b, size_t bn) {
    while (an > 0 && a[an - 1u] == 0u) an--;
    while (bn > 0 && b[bn - 1u] == 0u) bn--;
    if (an != bn) return (an < bn) ? -1 : 1;
    size_t i = an;
    while (i-- > 0) {
        if (a[i] != b[i]) return (a[i] < b[i]) ? -1 : 1;
    }
    return 0;
}

/* -------------------------------------------------------------------------
 * 1. Lifecycle, Assignment, & 64-Bit Conversions
 * ------------------------------------------------------------------------- */
BMP_API bmp_err_t bmp_init(bmp_int_t *x, bmp_alloc_t *alloc) {
    if (!x) return BMP_ERR_INVALID_ARG;
    x->limbs = NULL;
    x->size  = 0;
    x->cap   = 0;
    x->neg   = false;
    x->alloc = bmp_resolve_alloc(alloc);
    return BMP_OK;
}

BMP_API bmp_err_t bmp_set_u64(bmp_int_t *x, uint64_t val) {
    if (!x) return BMP_ERR_INVALID_ARG;
    x->alloc = bmp_resolve_alloc(x->alloc);
    if (val == 0ULL) {
        x->size = 0;
        x->neg  = false;
        return BMP_OK;
    }
    size_t needed = (val > 0xFFFFFFFFULL) ? 2u : 1u;
    bmp_err_t err = bmp_reserve_limbs(x, needed);
    if (err != BMP_OK) return err;
    x->limbs[0] = (uint32_t)(val & 0xFFFFFFFFULL);
    if (needed == 2u) {
        x->limbs[1] = (uint32_t)(val >> 32);
    }
    x->size = needed;
    x->neg  = false;
    return BMP_OK;
}

BMP_API bmp_err_t bmp_set_i64(bmp_int_t *x, int64_t val) {
    if (!x) return BMP_ERR_INVALID_ARG;
    bool is_neg = (val < 0);
    uint64_t mag = is_neg ? (0ULL - (uint64_t)val) : (uint64_t)val;
    bmp_err_t err = bmp_set_u64(x, mag);
    if (err != BMP_OK) return err;
    x->neg = (x->size > 0) ? is_neg : false;
    return BMP_OK;
}

BMP_API bmp_err_t bmp_init_u64(bmp_int_t *x, uint64_t val, bmp_alloc_t *alloc) {
    bmp_err_t err = bmp_init(x, alloc);
    if (err != BMP_OK) return err;
    return bmp_set_u64(x, val);
}

BMP_API bmp_err_t bmp_init_i64(bmp_int_t *x, int64_t val, bmp_alloc_t *alloc) {
    bmp_err_t err = bmp_init(x, alloc);
    if (err != BMP_OK) return err;
    return bmp_set_i64(x, val);
}

static bool bmp_is_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

static int bmp_digit_value(unsigned char c) {
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 'a' && c <= 'z') return 10 + (int)(c - 'a');
    if (c >= 'A' && c <= 'Z') return 10 + (int)(c - 'A');
    return -1;
}

static bmp_err_t bmp_mul_add_u32(bmp_int_t *x, uint32_t mult, uint32_t addend) {
    uint64_t carry = (uint64_t)addend;
    for (size_t i = 0; i < x->size; ++i) {
        uint64_t cur = (uint64_t)x->limbs[i] * (uint64_t)mult + carry;
        x->limbs[i] = (uint32_t)cur;
        carry = cur >> 32;
    }
    if (carry > 0ULL) {
        bmp_err_t err = bmp_reserve_limbs(x, x->size + 1u);
        if (err != BMP_OK) return err;
        x->limbs[x->size++] = (uint32_t)carry;
    }
    bmp_normalize(x);
    return BMP_OK;
}

BMP_API bmp_err_t bmp_set_str(bmp_int_t *x, const char *str, int base) {
    if (!x || !str) return BMP_ERR_INVALID_ARG;
    if (base != 0 && (base < 2 || base > 36)) return BMP_ERR_INVALID_ARG;
    x->alloc = bmp_resolve_alloc(x->alloc);

    const char *p = str;
    while (bmp_is_space((unsigned char)*p)) {
        p++;
    }

    bool is_neg = false;
    if (*p == '+' || *p == '-') {
        is_neg = (*p == '-');
        p++;
    }

    if (*p == '\0') return BMP_ERR_PARSE;

    int actual_base = base;
    if (actual_base == 0) {
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
            actual_base = 16;
            p += 2;
        } else if (p[0] == '0' && (p[1] == 'b' || p[1] == 'B')) {
            actual_base = 2;
            p += 2;
        } else if (p[0] == '0') {
            actual_base = 8;
        } else {
            actual_base = 10;
        }
    } else if (actual_base == 16 && p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        p += 2;
    } else if (actual_base == 2 && p[0] == '0' && (p[1] == 'b' || p[1] == 'B')) {
        p += 2;
    }

    int first_d = bmp_digit_value((unsigned char)*p);
    if (first_d < 0 || first_d >= actual_base) {
        return BMP_ERR_PARSE;
    }

    /* Compute maximum digits per uint32_t batch: actual_base^batch_max <= 2^32 - 1 */
    size_t batch_max = 1u;
    uint64_t max_mult = (uint64_t)actual_base;
    while (max_mult * (uint64_t)actual_base <= 0xFFFFFFFFULL) {
        max_mult *= (uint64_t)actual_base;
        batch_max++;
    }

    bmp_int_t tmp;
    bmp_init(&tmp, x->alloc);

    while (*p != '\0') {
        uint32_t chunk_val  = 0u;
        uint32_t chunk_mult = 1u;
        size_t   count      = 0u;

        while (*p != '\0' && count < batch_max) {
            int d = bmp_digit_value((unsigned char)*p);
            if (d < 0 || d >= actual_base) {
                bmp_destroy(&tmp);
                return BMP_ERR_PARSE;
            }
            chunk_val  = chunk_val * (uint32_t)actual_base + (uint32_t)d;
            chunk_mult = chunk_mult * (uint32_t)actual_base;
            count++;
            p++;
        }

        bmp_err_t err = bmp_mul_add_u32(&tmp, chunk_mult, chunk_val);
        if (err != BMP_OK) {
            bmp_destroy(&tmp);
            return err;
        }
    }

    tmp.neg = (tmp.size > 0) ? is_neg : false;
    bmp_normalize(&tmp);
    return bmp_replace_with_temp(x, &tmp);
}

BMP_API bmp_err_t bmp_init_str(bmp_int_t *x, const char *str, int base, bmp_alloc_t *alloc) {
    bmp_err_t err = bmp_init(x, alloc);
    if (err != BMP_OK) return err;
    return bmp_set_str(x, str, base);
}

BMP_API bmp_err_t bmp_copy(bmp_int_t *dst, const bmp_int_t *src) {
    if (!dst || !src) return BMP_ERR_INVALID_ARG;
    dst->alloc = bmp_resolve_alloc(dst->alloc);
    if (dst == src) return BMP_OK;
    if (src->size == 0) {
        dst->size = 0;
        dst->neg  = false;
        return BMP_OK;
    }
    bmp_err_t err = bmp_reserve_limbs(dst, src->size);
    if (err != BMP_OK) return err;
    memcpy(dst->limbs, src->limbs, src->size * sizeof(uint32_t));
    dst->size = src->size;
    dst->neg  = src->neg;
    bmp_normalize(dst);
    return BMP_OK;
}

BMP_API void bmp_swap(bmp_int_t *a, bmp_int_t *b) {
    if (!a || !b || a == b) return;
    bmp_int_t tmp = *a;
    *a = *b;
    *b = tmp;
}

BMP_API void bmp_destroy(bmp_int_t *x) {
    if (!x) return;
    bmp_alloc_t *a = bmp_resolve_alloc(x->alloc);
    if (x->limbs) {
        bmp_raw_free(a, x->limbs, x->cap * sizeof(uint32_t));
    }
    x->limbs = NULL;
    x->size  = 0;
    x->cap   = 0;
    x->neg   = false;
}

BMP_API bmp_err_t bmp_to_u64(const bmp_int_t *x, uint64_t *out) {
    if (!x || !out) return BMP_ERR_INVALID_ARG;
    if (x->size == 0) {
        *out = 0ULL;
        return BMP_OK;
    }
    if (x->neg || x->size > 2u) {
        return BMP_ERR_OUT_OF_RANGE;
    }
    uint64_t v = (uint64_t)x->limbs[0];
    if (x->size == 2u) {
        v |= ((uint64_t)x->limbs[1] << 32);
    }
    *out = v;
    return BMP_OK;
}

BMP_API bmp_err_t bmp_to_i64(const bmp_int_t *x, int64_t *out) {
    if (!x || !out) return BMP_ERR_INVALID_ARG;
    if (x->size == 0) {
        *out = 0;
        return BMP_OK;
    }
    if (x->size > 2u) {
        return BMP_ERR_OUT_OF_RANGE;
    }
    uint64_t mag = (uint64_t)x->limbs[0];
    if (x->size == 2u) {
        mag |= ((uint64_t)x->limbs[1] << 32);
    }
    if (!x->neg) {
        if (mag > (uint64_t)INT64_MAX) return BMP_ERR_OUT_OF_RANGE;
        *out = (int64_t)mag;
        return BMP_OK;
    }
    uint64_t max_neg = (uint64_t)INT64_MAX + 1ULL;
    if (mag > max_neg) return BMP_ERR_OUT_OF_RANGE;
    if (mag == max_neg) {
        *out = INT64_MIN;
    } else {
        *out = -(int64_t)mag;
    }
    return BMP_OK;
}

/* -------------------------------------------------------------------------
 * 2. Comparisons & Magnitude Bit Inspection / Mutation
 * ------------------------------------------------------------------------- */
BMP_API bool bmp_is_zero(const bmp_int_t *x) {
    return !x || (x->size == 0);
}

BMP_API int bmp_sign(const bmp_int_t *x) {
    if (!x || x->size == 0) return 0;
    return x->neg ? -1 : 1;
}

BMP_API int bmp_cmp_abs(const bmp_int_t *a, const bmp_int_t *b) {
    size_t an = a ? a->size : 0u;
    size_t bn = b ? b->size : 0u;
    const uint32_t *al = (a && an > 0) ? a->limbs : NULL;
    const uint32_t *bl = (b && bn > 0) ? b->limbs : NULL;
    return bmp_limbs_cmp(al, an, bl, bn);
}

BMP_API int bmp_cmp(const bmp_int_t *a, const bmp_int_t *b) {
    int sa = bmp_sign(a);
    int sb = bmp_sign(b);
    if (sa != sb) return (sa < sb) ? -1 : 1;
    if (sa == 0)  return 0;
    int mag_cmp = bmp_cmp_abs(a, b);
    return (sa > 0) ? mag_cmp : -mag_cmp;
}

BMP_API int bmp_cmp_i64(const bmp_int_t *a, int64_t b) {
    uint32_t b_limbs[2] = { 0u, 0u };
    bmp_int_t b_tmp;
    b_tmp.limbs = b_limbs;
    b_tmp.cap   = 2u;
    b_tmp.alloc = NULL;
    if (b == 0) {
        b_tmp.size = 0u;
        b_tmp.neg  = false;
    } else {
        bool b_neg = (b < 0);
        uint64_t mag = b_neg ? (0ULL - (uint64_t)b) : (uint64_t)b;
        b_limbs[0] = (uint32_t)(mag & 0xFFFFFFFFULL);
        b_limbs[1] = (uint32_t)(mag >> 32);
        b_tmp.size = (b_limbs[1] != 0u) ? 2u : 1u;
        b_tmp.neg  = b_neg;
    }
    return bmp_cmp(a, &b_tmp);
}

BMP_API size_t bmp_bit_length(const bmp_int_t *x) {
    if (!x || x->size == 0) return 0u;
    uint32_t top = x->limbs[x->size - 1u];
    uint32_t top_bits = 32u - bmp_clz32(top);
    return (x->size - 1u) * 32u + (size_t)top_bits;
}

BMP_API bool bmp_test_bit(const bmp_int_t *x, size_t bit_idx) {
    if (!x || x->size == 0) return false;
    size_t limb_idx = bit_idx / 32u;
    if (limb_idx >= x->size) return false;
    uint32_t bit_off = (uint32_t)(bit_idx % 32u);
    return ((x->limbs[limb_idx] >> bit_off) & 1u) != 0u;
}

BMP_API bmp_err_t bmp_set_bit(bmp_int_t *x, size_t bit_idx, bool val) {
    if (!x) return BMP_ERR_INVALID_ARG;
    size_t limb_idx = bit_idx / 32u;
    uint32_t mask   = (uint32_t)1u << (uint32_t)(bit_idx % 32u);

    if (!val) {
        if (limb_idx >= x->size) return BMP_OK;
        x->limbs[limb_idx] &= ~mask;
        bmp_normalize(x);
        return BMP_OK;
    }

    if (limb_idx >= x->size) {
        if (limb_idx == SIZE_MAX) return BMP_ERR_OOM;
        bmp_err_t err = bmp_reserve_limbs(x, limb_idx + 1u);
        if (err != BMP_OK) return err;
        memset(x->limbs + x->size, 0, (limb_idx + 1u - x->size) * sizeof(uint32_t));
        x->size = limb_idx + 1u;
    }
    x->limbs[limb_idx] |= mask;
    bmp_normalize(x);
    return BMP_OK;
}
