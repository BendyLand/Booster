/*
 * bsort_common.c - Default allocator, error strings, built-in comparators, and is_sorted
 */

#include "bsort_internal.h"

/* -------------------------------------------------------------------------
 * Default Allocator (`malloc` / `free`)
 * ------------------------------------------------------------------------- */
static void *bsort_priv_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)align;
    (void)ctx;
    return malloc(bytes == 0u ? 1u : bytes);
}

static void bsort_priv_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)align;
    (void)ctx;
    free(ptr);
}

static bsort_alloc_t bsort_priv_default_allocator = {
    bsort_priv_default_alloc_fn,
    bsort_priv_default_free_fn,
    NULL
};

BSORT_API bsort_alloc_t *bsort_default_alloc(void) {
    return &bsort_priv_default_allocator;
}

/* -------------------------------------------------------------------------
 * Error Strings
 * ------------------------------------------------------------------------- */
BSORT_API const char *bsort_err_str(bsort_err_t err) {
    switch (err) {
    case BSORT_OK:              return "ok";
    case BSORT_ERR_INVALID_ARG: return "invalid argument";
    case BSORT_ERR_OOM:         return "out of memory";
    case BSORT_ERR_THREAD:      return "thread creation or synchronization error";
    default:                    return "unknown bsort error";
    }
}

/* -------------------------------------------------------------------------
 * Built-in Scalar & C-String Comparators
 * ------------------------------------------------------------------------- */
BSORT_API int bsort_cmp_i32(const void *a, const void *b, void *ctx) {
    int32_t va;
    int32_t vb;
    (void)ctx;
    memcpy(&va, a, sizeof(va));
    memcpy(&vb, b, sizeof(vb));
    return (va > vb) - (va < vb);
}

BSORT_API int bsort_cmp_u32(const void *a, const void *b, void *ctx) {
    uint32_t va;
    uint32_t vb;
    (void)ctx;
    memcpy(&va, a, sizeof(va));
    memcpy(&vb, b, sizeof(vb));
    return (va > vb) - (va < vb);
}

BSORT_API int bsort_cmp_i64(const void *a, const void *b, void *ctx) {
    int64_t va;
    int64_t vb;
    (void)ctx;
    memcpy(&va, a, sizeof(va));
    memcpy(&vb, b, sizeof(vb));
    return (va > vb) - (va < vb);
}

BSORT_API int bsort_cmp_u64(const void *a, const void *b, void *ctx) {
    uint64_t va;
    uint64_t vb;
    (void)ctx;
    memcpy(&va, a, sizeof(va));
    memcpy(&vb, b, sizeof(vb));
    return (va > vb) - (va < vb);
}

BSORT_API int bsort_cmp_f32(const void *a, const void *b, void *ctx) {
    float    fa;
    float    fb;
    uint32_t ka;
    uint32_t kb;
    (void)ctx;
    memcpy(&fa, a, sizeof(fa));
    memcpy(&fb, b, sizeof(fb));
    ka = bsort_priv_f32_total_key(fa);
    kb = bsort_priv_f32_total_key(fb);
    return (ka > kb) - (ka < kb);
}

BSORT_API int bsort_cmp_f64(const void *a, const void *b, void *ctx) {
    double   fa;
    double   fb;
    uint64_t ka;
    uint64_t kb;
    (void)ctx;
    memcpy(&fa, a, sizeof(fa));
    memcpy(&fb, b, sizeof(fb));
    ka = bsort_priv_f64_total_key(fa);
    kb = bsort_priv_f64_total_key(fb);
    return (ka > kb) - (ka < kb);
}

BSORT_API int bsort_cmp_cstr(const void *a, const void *b, void *ctx) {
    const char *sa;
    const char *sb;
    int         rc;
    (void)ctx;
    memcpy(&sa, a, sizeof(sa));
    memcpy(&sb, b, sizeof(sb));
    if (sa == sb) {
        return 0;
    }
    if (!sa) {
        return -1;
    }
    if (!sb) {
        return 1;
    }
    rc = strcmp(sa, sb);
    return (rc > 0) - (rc < 0);
}

/* -------------------------------------------------------------------------
 * Sortedness Check (`bsort_is_sorted`)
 * ------------------------------------------------------------------------- */
BSORT_API bool bsort_is_sorted(
    const void  *base,
    size_t       count,
    size_t       elem_size,
    bsort_cmp_fn cmp,
    void        *ctx)
{
    const uint8_t *bytes;
    size_t         i;
    if (elem_size == 0u || !cmp) {
        return false;
    }
    if (count <= 1u) {
        return (count == 0u) || (base != NULL);
    }
    if (!base) {
        return false;
    }
    bytes = (const uint8_t *)base;
    for (i = 1u; i < count; ++i) {
        if (cmp(bytes + i * elem_size, bytes + (i - 1u) * elem_size, ctx) < 0) {
            return false;
        }
    }
    return true;
}
