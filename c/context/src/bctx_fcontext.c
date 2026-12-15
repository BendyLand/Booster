/*
 * bctx_fcontext.c - x86-64 System V ABI low-level symmetric fcontext switching
 */

#include "bctx_internal.h"

/* -------------------------------------------------------------------------
 * Default 16-Byte Aligned Heap Allocator (`booster_alloc_t`)
 * ------------------------------------------------------------------------- */
static void *bctx_std_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0) bytes = 1u;
    if (align < BCTX_DEFAULT_ALIGN) align = BCTX_DEFAULT_ALIGN;
    if ((align & (align - 1u)) != 0u) {
        size_t p = BCTX_DEFAULT_ALIGN;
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

static void bctx_std_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)align;
    (void)ctx;
    if (!ptr) return;
    free(((void **)ptr)[-1]);
}

static bctx_alloc_t bctx_g_default_alloc = {
    bctx_std_alloc_fn,
    bctx_std_free_fn,
    NULL
};

BCTX_API bctx_alloc_t *bctx_default_alloc(void) {
    return &bctx_g_default_alloc;
}

BCTX_API const char *bctx_err_str(bctx_err_t err) {
    switch (err) {
        case BCTX_OK:                  return "ok";
        case BCTX_ERR_INVALID_ARG:     return "invalid argument";
        case BCTX_ERR_OOM:             return "out of memory";
        case BCTX_ERR_STACK_TOO_SMALL: return "stack size too small";
        case BCTX_ERR_ALREADY_DONE:    return "context/coroutine already completed";
        case BCTX_ERR_ACTIVE:          return "context/coroutine currently active";
        default:                       return "unknown bctx error";
    }
}

/* -------------------------------------------------------------------------
 * x86-64 System V ABI Naked Inline-Assembly Context Primitives
 *
 * Frame layout at saved `bctx_t` (`%rsp`, 8 mod 16):
 *   0(%rsp)  : r15
 *   8(%rsp)  : r14
 *   16(%rsp) : r13
 *   24(%rsp) : r12
 *   32(%rsp) : rbx
 *   40(%rsp) : rbp
 *   48(%rsp) : rip (return address or `&bctx_asm_trampoline`)
 *
 * For a newly initialized stack (`bctx_make`, `top % 16 == 0`):
 *   top - 8  : `&bctx_asm_exit_stub` (`(top - 8) % 16 == 8` at `fn` entry!)
 *   top - 16 : `fn` (`(top - 16) % 16 == 0` at `bctx_asm_trampoline`!)
 *   top - 24 : `&bctx_asm_trampoline`
 *   top - 72 : saved r15..rbp (zeroed, rbp = 0 terminates unwinders)
 * ------------------------------------------------------------------------- */
static BCTX_NO_SANITIZE __attribute__((naked, noinline, unused))
void bctx_asm_exit_stub(void) {
    __asm__ __volatile__ (
        "andq $-16, %rsp\n\t"
        "call abort@PLT\n\t"
        "hlt\n\t"
    );
}

static BCTX_NO_SANITIZE __attribute__((naked, noinline, unused))
void bctx_asm_trampoline(void) {
    __asm__ __volatile__ (
        "popq %r8\n\t"
        "movq %rax, %rdi\n\t"
        "movq %rdx, %rsi\n\t"
        "jmp  *%r8\n\t"
    );
}

static BCTX_NO_SANITIZE __attribute__((naked, noinline, unused))
bctx_transfer_t bctx_asm_jump(
    __attribute__((unused)) bctx_t target,
    __attribute__((unused)) void *data) {
    __asm__ __volatile__ (
        "pushq %rbp\n\t"
        "pushq %rbx\n\t"
        "pushq %r12\n\t"
        "pushq %r13\n\t"
        "pushq %r14\n\t"
        "pushq %r15\n\t"
        "movq  %rsp, %rax\n\t"
        "movq  %rdi, %rsp\n\t"
        "movq  %rsi, %rdx\n\t"
        "popq  %r15\n\t"
        "popq  %r14\n\t"
        "popq  %r13\n\t"
        "popq  %r12\n\t"
        "popq  %rbx\n\t"
        "popq  %rbp\n\t"
        "ret\n\t"
    );
}

static BCTX_NO_SANITIZE __attribute__((naked, noinline, unused))
bctx_transfer_t bctx_asm_ontop(
    __attribute__((unused)) bctx_t target,
    __attribute__((unused)) void *data,
    __attribute__((unused)) bctx_ontop_fn_t ontop_fn) {
    __asm__ __volatile__ (
        "pushq %rbp\n\t"
        "pushq %rbx\n\t"
        "pushq %r12\n\t"
        "pushq %r13\n\t"
        "pushq %r14\n\t"
        "pushq %r15\n\t"
        "movq  %rsp, %rax\n\t"
        "movq  %rdi, %rsp\n\t"
        "popq  %r15\n\t"
        "popq  %r14\n\t"
        "popq  %r13\n\t"
        "popq  %r12\n\t"
        "popq  %rbx\n\t"
        "popq  %rbp\n\t"
        "subq  $8, %rsp\n\t"
        "movq  %rax, %rdi\n\t"
        "call  *%rdx\n\t"
        "addq  $8, %rsp\n\t"
        "ret\n\t"
    );
}

BCTX_API bctx_t bctx_make(void *stack_base, size_t stack_size, bctx_fn_t fn) {
    if (!stack_base || !fn || stack_size < BCTX_RAW_MIN_FRAME) {
        return NULL;
    }
    uintptr_t bottom = (uintptr_t)stack_base;
    uintptr_t top = (bottom + stack_size) & ~(uintptr_t)15u;
    if (top < bottom || (top - bottom) < 72u) {
        return NULL;
    }
    uint64_t *sp = (uint64_t *)top;
    *(--sp) = (uint64_t)(uintptr_t)&bctx_asm_exit_stub;
    *(--sp) = (uint64_t)(uintptr_t)fn;
    *(--sp) = (uint64_t)(uintptr_t)&bctx_asm_trampoline;
    *(--sp) = 0u; /* rbp */
    *(--sp) = 0u; /* rbx */
    *(--sp) = 0u; /* r12 */
    *(--sp) = 0u; /* r13 */
    *(--sp) = 0u; /* r14 */
    *(--sp) = 0u; /* r15 */
    return (bctx_t)sp;
}

BCTX_API BCTX_NO_SANITIZE bctx_transfer_t bctx_jump(bctx_t target, void *data) {
    return bctx_asm_jump(target, data);
}

BCTX_API BCTX_NO_SANITIZE bctx_transfer_t bctx_ontop(
    bctx_t          target,
    void           *data,
    bctx_ontop_fn_t ontop_fn) {
    if (!ontop_fn) {
        return bctx_asm_jump(target, data);
    }
    return bctx_asm_ontop(target, data, ontop_fn);
}
