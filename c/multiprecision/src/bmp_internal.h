/*
 * bmp_internal.h - Internal limb helpers and memory management for Boost.Multiprecision C port
 */

#ifndef BMP_INTERNAL_H_INCLUDED
#define BMP_INTERNAL_H_INCLUDED

#include "bmp.h"
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef BMP_INTERNAL
#  if defined(BMP_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BMP_INTERNAL static __attribute__((unused))
#    else
#      define BMP_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BMP_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BMP_INTERNAL
#  endif
#endif

#define BMP_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)
#define BMP_LIMB_BASE     0x100000000ULL

static inline bmp_alloc_t *bmp_resolve_alloc(bmp_alloc_t *a) {
    return a ? a : bmp_default_alloc();
}

static inline void *bmp_raw_alloc(bmp_alloc_t *a, size_t bytes) {
    bmp_alloc_t *ra = bmp_resolve_alloc(a);
    if (bytes == 0) bytes = 1u;
    return ra->alloc_fn(bytes, BMP_DEFAULT_ALIGN, ra->ctx);
}

static inline void bmp_raw_free(bmp_alloc_t *a, void *ptr, size_t bytes) {
    bmp_alloc_t *ra = bmp_resolve_alloc(a);
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    ra->free_fn(ptr, bytes, BMP_DEFAULT_ALIGN, ra->ctx);
}

static inline void bmp_normalize(bmp_int_t *x) {
    while (x->size > 0 && x->limbs[x->size - 1u] == 0u) {
        x->size--;
    }
    if (x->size == 0) {
        x->neg = false;
    }
}

static inline uint32_t bmp_clz32(uint32_t v) {
    if (v == 0u) return 32u;
#if defined(__GNUC__) || defined(__clang__)
    return (uint32_t)__builtin_clz(v);
#else
    uint32_t n = 0u;
    if ((v & 0xFFFF0000u) == 0u) { n += 16u; v <<= 16u; }
    if ((v & 0xFF000000u) == 0u) { n += 8u;  v <<= 8u;  }
    if ((v & 0xF0000000u) == 0u) { n += 4u;  v <<= 4u;  }
    if ((v & 0xC0000000u) == 0u) { n += 2u;  v <<= 2u;  }
    if ((v & 0x80000000u) == 0u) { n += 1u; }
    return n;
#endif
}

/* Move temporary `tmp` value into `dst`, keeping `dst`'s allocator if they
 * match, or copying limbs into `dst->alloc` if `tmp` used a different alloc. */
static inline bmp_err_t bmp_replace_with_temp(bmp_int_t *dst, bmp_int_t *tmp) {
    bmp_alloc_t *dst_alloc = bmp_resolve_alloc(dst->alloc);
    bmp_alloc_t *tmp_alloc = bmp_resolve_alloc(tmp->alloc);
    if (dst_alloc == tmp_alloc) {
        bmp_swap(dst, tmp);
        dst->alloc = dst_alloc;
        bmp_destroy(tmp);
        return BMP_OK;
    }
    bmp_err_t err = bmp_copy(dst, tmp);
    bmp_destroy(tmp);
    return err;
}

BMP_INTERNAL bmp_err_t bmp_reserve_limbs(bmp_int_t *x, size_t min_cap);

/* Raw unsigned limb comparisons & arithmetic helpers shared across TUs */
BMP_INTERNAL int bmp_limbs_cmp(const uint32_t *a, size_t an, const uint32_t *b, size_t bn);
BMP_INTERNAL size_t bmp_limbs_add(uint32_t *out, const uint32_t *a, size_t an, const uint32_t *b, size_t bn);
BMP_INTERNAL size_t bmp_limbs_sub(uint32_t *out, const uint32_t *a, size_t an, const uint32_t *b, size_t bn);
BMP_INTERNAL uint32_t bmp_limbs_div_u32_inplace(uint32_t *limbs, size_t *io_size, uint32_t div);

#endif /* BMP_INTERNAL_H_INCLUDED */
