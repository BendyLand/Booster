/*
 * bctx_stack.c - Fixed-size & guard-page protected stack allocators
 */

#include "bctx_internal.h"
#include <sys/mman.h>
#include <unistd.h>

#ifndef BCTX_MAP_ANON_FLAG
#  if defined(MAP_ANONYMOUS)
#    define BCTX_MAP_ANON_FLAG MAP_ANONYMOUS
#  elif defined(MAP_ANON)
#    define BCTX_MAP_ANON_FLAG MAP_ANON
#  else
#    define BCTX_MAP_ANON_FLAG 0x20
#  endif
#endif

BCTX_API size_t bctx_page_size(void) {
    long pg = sysconf(_SC_PAGESIZE);
    return (pg > 0) ? (size_t)pg : 4096u;
}

BCTX_API size_t bctx_min_stack_size(void) {
    size_t pg = bctx_page_size();
    size_t min_sz = 16384u;
    return (pg * 2u > min_sz) ? (pg * 2u) : min_sz;
}

BCTX_API size_t bctx_default_stack_size(void) {
    size_t min_sz = bctx_min_stack_size();
    size_t def_sz = 65536u;
    return (def_sz > min_sz) ? def_sz : min_sz;
}

static size_t bctx_round_up(size_t val, size_t multiple) {
    if (multiple == 0u) return val;
    size_t rem = val % multiple;
    if (rem == 0u) return val;
    if (val > SIZE_MAX - (multiple - rem)) return 0u;
    return val + (multiple - rem);
}

BCTX_API bctx_err_t bctx_stack_alloc(
    bctx_stack_t     *out_stack,
    size_t            requested_size,
    bctx_stack_kind_t kind,
    bctx_alloc_t     *alloc) {
    if (!out_stack) return BCTX_ERR_INVALID_ARG;
    if (kind != BCTX_STACK_FIXEDSIZE && kind != BCTX_STACK_PROTECTED) {
        return BCTX_ERR_INVALID_ARG;
    }
    memset(out_stack, 0, sizeof(*out_stack));

    size_t sz = (requested_size == 0u) ? bctx_default_stack_size() : requested_size;
    size_t min_sz = bctx_min_stack_size();
    if (sz < min_sz) {
        return BCTX_ERR_STACK_TOO_SMALL;
    }

    if (kind == BCTX_STACK_FIXEDSIZE) {
        bctx_alloc_t *a = bctx_resolve_alloc(alloc);
        size_t aligned_sz = bctx_round_up(sz, BCTX_DEFAULT_ALIGN);
        if (aligned_sz == 0u) return BCTX_ERR_OOM;
        void *mem = bctx_mem_alloc(a, aligned_sz, BCTX_DEFAULT_ALIGN);
        if (!mem) return BCTX_ERR_OOM;
        bctx_asan_unpoison(mem, aligned_sz);
        out_stack->base        = mem;
        out_stack->size        = aligned_sz;
        out_stack->raw_mapping = mem;
        out_stack->raw_size    = aligned_sz;
        out_stack->kind        = BCTX_STACK_FIXEDSIZE;
        out_stack->alloc       = a;
        return BCTX_OK;
    }

    /* `BCTX_STACK_PROTECTED` (`protected_fixedsize_stack`):
     * Downward-growing stack on x86-64: place a 1-page `PROT_NONE` guard at
     * the bottom `[raw, raw + page)` and usable stack `[raw + page, raw + page + usable)`.
     */
    size_t page = bctx_page_size();
    size_t usable = bctx_round_up(sz, page);
    if (usable == 0u || usable > SIZE_MAX - page) {
        return BCTX_ERR_OOM;
    }
    size_t total = usable + page;
    void *raw = mmap(
        NULL,
        total,
        PROT_READ | PROT_WRITE,
        MAP_PRIVATE | BCTX_MAP_ANON_FLAG,
        -1,
        0);
    if (raw == MAP_FAILED) {
        return BCTX_ERR_OOM;
    }
    if (mprotect(raw, page, PROT_NONE) != 0) {
        munmap(raw, total);
        return BCTX_ERR_OOM;
    }
    void *usable_base = (void *)((uint8_t *)raw + page);
    bctx_asan_unpoison(usable_base, usable);

    out_stack->base        = usable_base;
    out_stack->size        = usable;
    out_stack->raw_mapping = raw;
    out_stack->raw_size    = total;
    out_stack->kind        = BCTX_STACK_PROTECTED;
    out_stack->alloc       = NULL;
    return BCTX_OK;
}

BCTX_API void bctx_stack_free(bctx_stack_t *stack) {
    if (!stack || !stack->raw_mapping) return;
    bctx_asan_unpoison(stack->base, stack->size);
    if (stack->kind == BCTX_STACK_PROTECTED) {
        munmap(stack->raw_mapping, stack->raw_size);
    } else {
        bctx_alloc_t *a = bctx_resolve_alloc(stack->alloc);
        bctx_mem_free(a, stack->raw_mapping, stack->raw_size, BCTX_DEFAULT_ALIGN);
    }
    memset(stack, 0, sizeof(*stack));
}
