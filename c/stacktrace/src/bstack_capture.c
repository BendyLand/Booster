/*
 * bstack_capture.c - Zero-allocation stack backtrace capture via _Unwind_Backtrace
 */

#include "bstack_internal.h"

typedef struct bstack_unwind_ctx {
    const void **frames;
    size_t       count;
    size_t       skip_remaining;
    size_t       limit;
} bstack_unwind_ctx_t;

static _Unwind_Reason_Code bstack_unwind_cb(struct _Unwind_Context *uw_ctx, void *arg) {
    bstack_unwind_ctx_t *ctx = (bstack_unwind_ctx_t *)arg;
    int ip_before_insn = 0;
    uintptr_t ip = (uintptr_t)_Unwind_GetIPInfo(uw_ctx, &ip_before_insn);
    if (ip == 0u) {
        return _URC_END_OF_STACK;
    }
    if (!ip_before_insn && ip > 1u) {
        /*
         * Normal `call` frames push the return address (one byte past the call
         * instruction). Subtract 1 so `dladdr` resolves the calling function
         * even for noreturn tail calls at the end of a function body.
         * Signal trampoline frames set `ip_before_insn = 1` and keep exact IP.
         */
        ip -= 1u;
    }

    if (ctx->skip_remaining > 0u) {
        ctx->skip_remaining--;
        return _URC_NO_REASON;
    }

    if (ctx->count < ctx->limit) {
        ctx->frames[ctx->count++] = (const void *)ip;
    }
    if (ctx->count >= ctx->limit) {
        return _URC_END_OF_STACK;
    }
    return _URC_NO_REASON;
}

BSTACK_INTERNAL BSTACK_NOINLINE void bstack_capture_raw(bstack_trace_t *out,
                                                        size_t          internal_skip,
                                                        size_t          max_depth) {
    out->count = 0u;
    size_t cap = max_depth;
    if (cap > BSTACK_MAX_FRAMES) {
        cap = BSTACK_MAX_FRAMES;
    }
    if (cap == 0u) {
        return;
    }

    bstack_unwind_ctx_t ctx;
    ctx.frames         = out->frames;
    ctx.count          = 0u;
    ctx.skip_remaining = internal_skip;
    ctx.limit          = cap;

    (void)_Unwind_Backtrace(bstack_unwind_cb, &ctx);
    out->count = ctx.count;
}

BSTACK_API BSTACK_NOINLINE bstack_err_t bstack_capture(bstack_trace_t *out,
                                                       size_t          skip,
                                                       size_t          max_depth) {
    if (!out) {
        return BSTACK_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    /* Skip `bstack_capture_raw` and `bstack_capture` itself (`skip + 2`) */
    bstack_capture_raw(out, skip + 2u, max_depth);
    volatile size_t bstack_tail_guard = out->count;
    (void)bstack_tail_guard;
    return BSTACK_OK;
}

BSTACK_API size_t bstack_size(const bstack_trace_t *tr) {
    return tr ? tr->count : 0u;
}

BSTACK_API bool bstack_empty(const bstack_trace_t *tr) {
    return !tr || tr->count == 0u;
}

BSTACK_API const void *bstack_frame_addr(const bstack_trace_t *tr, size_t index) {
    if (!tr || index >= tr->count || index >= BSTACK_MAX_FRAMES) {
        return NULL;
    }
    return tr->frames[index];
}

BSTACK_API bool bstack_equal(const bstack_trace_t *a, const bstack_trace_t *b) {
    if (a == b) {
        return true;
    }
    if (!a || !b || a->count != b->count) {
        return false;
    }
    for (size_t i = 0u; i < a->count; ++i) {
        if (a->frames[i] != b->frames[i]) {
            return false;
        }
    }
    return true;
}

BSTACK_API uint64_t bstack_hash(const bstack_trace_t *tr) {
    uint64_t h = UINT64_C(14695981039346656037);
    if (!tr) {
        return h;
    }
    for (size_t i = 0u; i < tr->count && i < BSTACK_MAX_FRAMES; ++i) {
        uintptr_t v = (uintptr_t)tr->frames[i];
        for (size_t b = 0u; b < sizeof(v); ++b) {
            uint8_t byte = (uint8_t)((v >> (b * 8u)) & 0xFFu);
            h ^= (uint64_t)byte;
            h *= UINT64_C(1099511628211);
        }
    }
    return h;
}

BSTACK_API const char *bstack_err_str(bstack_err_t err) {
    switch (err) {
        case BSTACK_OK:                   return "ok";
        case BSTACK_ERR_INVALID_ARG:      return "invalid argument";
        case BSTACK_ERR_UNRESOLVED:       return "frame address could not be resolved";
        case BSTACK_ERR_BUFFER_TOO_SMALL: return "output buffer too small";
        case BSTACK_ERR_IO:               return "input/output error";
        case BSTACK_ERR_BAD_FORMAT:       return "corrupt or incompatible stacktrace dump";
        default:                          return "error";
    }
}
