/*
 * bfiber_ctx.c - Standalone `bfiber_`-prefixed x86-64 System V ABI context switcher
 *
 * Self-contained with zero dependency on `c/context` so `single_header/bfiber.h`
 * is 100% standalone and unity-build safe alongside `single_header/bctx.h`.
 */

#include "bfiber_internal.h"

/* -------------------------------------------------------------------------
 * Default 16-Byte Aligned Heap Allocator (`booster_alloc_t`)
 * ------------------------------------------------------------------------- */
static void *bfiber_std_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0u) bytes = 1u;
    if (align < BFIBER_DEFAULT_ALIGN) align = BFIBER_DEFAULT_ALIGN;
    if ((align & (align - 1u)) != 0u) {
        size_t p = BFIBER_DEFAULT_ALIGN;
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

static void bfiber_std_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)align;
    (void)ctx;
    if (!ptr) return;
    free(((void **)ptr)[-1]);
}

static bfiber_alloc_t bfiber_g_default_alloc = {
    bfiber_std_alloc_fn,
    bfiber_std_free_fn,
    NULL
};

BFIBER_API bfiber_alloc_t *bfiber_default_alloc(void) {
    return &bfiber_g_default_alloc;
}

BFIBER_API const char *bfiber_err_str(bfiber_err_t err) {
    switch (err) {
        case BFIBER_OK:                 return "ok";
        case BFIBER_ERR_INVALID_ARG:    return "invalid argument";
        case BFIBER_ERR_OOM:            return "out of memory";
        case BFIBER_ERR_STACK_TOO_SMALL:return "stack size too small";
        case BFIBER_ERR_NOT_IN_FIBER:   return "operation requires running fiber context";
        case BFIBER_ERR_DEADLOCK:       return "deadlock detected";
        case BFIBER_ERR_TIMEOUT:        return "timed out";
        case BFIBER_ERR_ALREADY_JOINED: return "fiber already joined";
        case BFIBER_CHANNEL_FULL:       return "channel full";
        case BFIBER_CHANNEL_EMPTY:      return "channel empty";
        case BFIBER_CHANNEL_CLOSED:     return "channel closed";
        default:                        return "unknown bfiber error";
    }
}

/* -------------------------------------------------------------------------
 * x86-64 System V ABI Naked Inline-Assembly Context Primitives
 * ------------------------------------------------------------------------- */
static BFIBER_NO_SANITIZE __attribute__((naked, noinline, unused))
void bfiber_asm_exit_stub(void) {
    __asm__ __volatile__ (
        "andq $-16, %rsp\n\t"
        "call abort@PLT\n\t"
        "hlt\n\t"
    );
}

static BFIBER_NO_SANITIZE __attribute__((naked, noinline, unused))
void bfiber_asm_trampoline(void) {
    __asm__ __volatile__ (
        "popq %r8\n\t"
        "movq %rax, %rdi\n\t"
        "movq %rdx, %rsi\n\t"
        "jmp  *%r8\n\t"
    );
}

static BFIBER_NO_SANITIZE __attribute__((naked, noinline, unused))
bfiber_transfer_t bfiber_asm_jump(
    __attribute__((unused)) bfiber_ctx_t target,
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

BFIBER_INTERNAL bfiber_ctx_t bfiber_ctx_make(void *stack_base, size_t stack_size, bfiber_ctx_fn_t fn) {
    if (!stack_base || !fn || stack_size < 128u) {
        return NULL;
    }
    uintptr_t bottom = (uintptr_t)stack_base;
    uintptr_t top = (bottom + stack_size) & ~(uintptr_t)15u;
    if (top < bottom || (top - bottom) < 72u) {
        return NULL;
    }
    uint64_t *sp = (uint64_t *)top;
    *(--sp) = (uint64_t)(uintptr_t)&bfiber_asm_exit_stub;
    *(--sp) = (uint64_t)(uintptr_t)fn;
    *(--sp) = (uint64_t)(uintptr_t)&bfiber_asm_trampoline;
    *(--sp) = 0u; /* rbp */
    *(--sp) = 0u; /* rbx */
    *(--sp) = 0u; /* r12 */
    *(--sp) = 0u; /* r13 */
    *(--sp) = 0u; /* r14 */
    *(--sp) = 0u; /* r15 */
    return (bfiber_ctx_t)sp;
}

BFIBER_INTERNAL BFIBER_NO_SANITIZE bfiber_transfer_t bfiber_ctx_jump(bfiber_ctx_t target, void *data) {
    return bfiber_asm_jump(target, data);
}
