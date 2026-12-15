/*
 * bctx_internal.h - Internal allocator, ASan fiber hooks, & x86-64 helpers for Boost.Context C port
 */

#ifndef BCTX_INTERNAL_H_INCLUDED
#define BCTX_INTERNAL_H_INCLUDED

#include "bctx.h"
#include <stdlib.h>
#include <string.h>

#if !defined(__x86_64__) && !defined(_M_X64)
#  error "bctx currently requires x86-64 System V ABI"
#endif

#ifndef BCTX_INTERNAL
#  if defined(BCTX_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BCTX_INTERNAL static __attribute__((unused))
#    else
#      define BCTX_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BCTX_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BCTX_INTERNAL
#  endif
#endif

/* -------------------------------------------------------------------------
 * AddressSanitizer Fiber-Switch & Unpoison Hooks
 * ------------------------------------------------------------------------- */
#if defined(__SANITIZE_ADDRESS__)
#  define BCTX_HAS_ASAN 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define BCTX_HAS_ASAN 1
#  endif
#endif

#ifdef BCTX_HAS_ASAN
#  define BCTX_NO_SANITIZE __attribute__((no_sanitize_address))
void __sanitizer_start_switch_fiber(void **fake_stack_save, const void *bottom, size_t size);
void __sanitizer_finish_switch_fiber(void *fake_stack_save, const void **bottom_old, size_t *size_old);
void __asan_unpoison_memory_region(void const volatile *addr, size_t size);
#else
#  define BCTX_NO_SANITIZE
#endif

#define BCTX_DEFAULT_ALIGN 16u
#define BCTX_RAW_MIN_FRAME 128u

static inline bctx_alloc_t *bctx_resolve_alloc(bctx_alloc_t *a) {
    return a ? a : bctx_default_alloc();
}

static inline void *bctx_mem_alloc(bctx_alloc_t *a, size_t bytes, size_t align) {
    if (bytes == 0) bytes = 1u;
    if (align < BCTX_DEFAULT_ALIGN) align = BCTX_DEFAULT_ALIGN;
    return a->alloc_fn(bytes, align, a->ctx);
}

static inline void bctx_mem_free(bctx_alloc_t *a, void *ptr, size_t bytes, size_t align) {
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    if (align < BCTX_DEFAULT_ALIGN) align = BCTX_DEFAULT_ALIGN;
    a->free_fn(ptr, bytes, align, a->ctx);
}

static inline void bctx_asan_unpoison(const void *addr, size_t size) {
#ifdef BCTX_HAS_ASAN
    if (addr && size > 0) {
        __asan_unpoison_memory_region(addr, size);
    }
#else
    (void)addr;
    (void)size;
#endif
}

static inline void bctx_asan_start_switch(void **fake_save, const void *bottom, size_t size) {
#ifdef BCTX_HAS_ASAN
    __sanitizer_start_switch_fiber(fake_save, bottom, size);
#else
    (void)fake_save;
    (void)bottom;
    (void)size;
#endif
}

static inline void bctx_asan_finish_switch(void *fake_restore, const void **old_bottom, size_t *old_size) {
#ifdef BCTX_HAS_ASAN
    __sanitizer_finish_switch_fiber(fake_restore, old_bottom, old_size);
#else
    (void)fake_restore;
    if (old_bottom) *old_bottom = NULL;
    if (old_size) *old_size = 0;
#endif
}

#endif /* BCTX_INTERNAL_H_INCLUDED */
