/*
 * bheap_common.c - Default allocator, error strings, and built-in comparators
 */

#include "bheap_internal.h"

static void *bheap_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0u) {
        bytes = 1u;
    }
    if (align <= 16u) {
        return malloc(bytes);
    }
    if ((align & (align - 1u)) != 0u) {
        size_t p = 16u;
        while (p < align) {
            p <<= 1u;
        }
        align = p;
    }
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) {
        return NULL;
    }
    uintptr_t start   = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    return (void *)aligned;
}

static void bheap_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) {
        return;
    }
    if (align <= 16u) {
        free(ptr);
    } else {
        free(((void **)ptr)[-1]);
    }
}

static bheap_alloc_t g_bheap_default_alloc = {
    bheap_default_alloc_fn,
    bheap_default_free_fn,
    NULL
};

BHEAP_API bheap_alloc_t *bheap_default_alloc(void) {
    return &g_bheap_default_alloc;
}

BHEAP_API const char *bheap_err_str(bheap_err_t err) {
    switch (err) {
        case BHEAP_OK:               return "ok";
        case BHEAP_ERR_INVALID_ARG:  return "invalid argument";
        case BHEAP_ERR_OOM:          return "out of memory";
        case BHEAP_ERR_EMPTY:        return "heap is empty";
        case BHEAP_ERR_INCOMPATIBLE: return "incompatible heaps for merge";
        case BHEAP_ERR_STALE_HANDLE: return "invalid or stale heap handle";
        case BHEAP_ERR_OVERFLOW:     return "size overflow";
        default:                     return "error";
    }
}

/* -------------------------------------------------------------------------
 * Built-in Numeric Comparators (`< 0` => higher priority / closer to `top()`)
 * ------------------------------------------------------------------------- */
BHEAP_API int bheap_cmp_i32_min(const void *a, const void *b, void *user_ctx) {
    (void)user_ctx;
    int32_t va = *(const int32_t *)a;
    int32_t vb = *(const int32_t *)b;
    return (va < vb) ? -1 : ((va > vb) ? 1 : 0);
}

BHEAP_API int bheap_cmp_i32_max(const void *a, const void *b, void *user_ctx) {
    (void)user_ctx;
    int32_t va = *(const int32_t *)a;
    int32_t vb = *(const int32_t *)b;
    return (va > vb) ? -1 : ((va < vb) ? 1 : 0);
}

BHEAP_API int bheap_cmp_i64_min(const void *a, const void *b, void *user_ctx) {
    (void)user_ctx;
    int64_t va = *(const int64_t *)a;
    int64_t vb = *(const int64_t *)b;
    return (va < vb) ? -1 : ((va > vb) ? 1 : 0);
}

BHEAP_API int bheap_cmp_i64_max(const void *a, const void *b, void *user_ctx) {
    (void)user_ctx;
    int64_t va = *(const int64_t *)a;
    int64_t vb = *(const int64_t *)b;
    return (va > vb) ? -1 : ((va < vb) ? 1 : 0);
}

BHEAP_API int bheap_cmp_u64_min(const void *a, const void *b, void *user_ctx) {
    (void)user_ctx;
    uint64_t va = *(const uint64_t *)a;
    uint64_t vb = *(const uint64_t *)b;
    return (va < vb) ? -1 : ((va > vb) ? 1 : 0);
}

BHEAP_API int bheap_cmp_u64_max(const void *a, const void *b, void *user_ctx) {
    (void)user_ctx;
    uint64_t va = *(const uint64_t *)a;
    uint64_t vb = *(const uint64_t *)b;
    return (va > vb) ? -1 : ((va < vb) ? 1 : 0);
}

BHEAP_API int bheap_cmp_f64_min(const void *a, const void *b, void *user_ctx) {
    (void)user_ctx;
    double va = *(const double *)a;
    double vb = *(const double *)b;
    return (va < vb) ? -1 : ((va > vb) ? 1 : 0);
}

BHEAP_API int bheap_cmp_f64_max(const void *a, const void *b, void *user_ctx) {
    (void)user_ctx;
    double va = *(const double *)a;
    double vb = *(const double *)b;
    return (va > vb) ? -1 : ((va < vb) ? 1 : 0);
}
