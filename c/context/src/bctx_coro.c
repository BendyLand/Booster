/*
 * bctx_coro.c - High-level continuations (`bctx_fiber_t`) & coroutines (`bctx_coro_t`)
 */

#include "bctx_internal.h"

/* =========================================================================
 * 3A. High-Level Continuation (`bctx_fiber_t` = `boost::context::fiber`)
 * ========================================================================= */
struct bctx_fiber_caller {
    bctx_t      ctx;
    void       *asan_fake_stack;
    const void *asan_bottom;
    size_t      asan_size;
    bool        has_asan_bounds;
};

typedef struct bctx_fiber_pkt {
    bctx_fiber_t         *target;
    bctx_fiber_t         *from_fiber; /* NULL when resumed from external caller */
    bctx_fiber_caller_t  *caller;
    bctx_fiber_ontop_fn_t ontop_fn;
    void                 *data;
    bool                  asan_done;
} bctx_fiber_pkt_t;

static void bctx_fiber_complete_arrival(bctx_fiber_t *self, bctx_transfer_t t) {
    bctx_fiber_pkt_t *pkt = (bctx_fiber_pkt_t *)t.data;
    if (!pkt->asan_done) {
        const void *old_b = NULL;
        size_t old_s = 0u;
        bctx_asan_finish_switch(self->asan_fake_stack, &old_b, &old_s);
        if (pkt->caller && !pkt->caller->has_asan_bounds) {
            pkt->caller->asan_bottom     = old_b;
            pkt->caller->asan_size       = old_s;
            pkt->caller->has_asan_bounds = true;
        }
    }
    self->caller = pkt->caller;
    if (pkt->from_fiber) {
        pkt->from_fiber->ctx    = t.prev_ctx;
        pkt->from_fiber->active = false;
    } else if (pkt->caller) {
        pkt->caller->ctx = t.prev_ctx;
    }
    self->active  = true;
    self->started = true;
}

static void bctx_fiber_entry(bctx_transfer_t t) {
    bctx_fiber_pkt_t *pkt = (bctx_fiber_pkt_t *)t.data;
    bctx_fiber_t *self = pkt->target;
    bctx_fiber_complete_arrival(self, t);

    void *first_data = pkt->data;
    void *final_data = self->fn(self, first_data);

    self->done   = true;
    self->active = false;

    bctx_fiber_pkt_t ret_pkt;
    memset(&ret_pkt, 0, sizeof(ret_pkt));
    ret_pkt.from_fiber = self;
    ret_pkt.caller     = self->caller;
    ret_pkt.data       = final_data;

    bctx_asan_start_switch(NULL, self->caller->asan_bottom, self->caller->asan_size);
    bctx_jump(self->caller->ctx, &ret_pkt);
}

static bctx_transfer_t bctx_fiber_ontop_trampoline(bctx_transfer_t t) {
    bctx_fiber_pkt_t *pkt = (bctx_fiber_pkt_t *)t.data;
    bctx_fiber_t *self = pkt->target;

    const void *old_b = NULL;
    size_t old_s = 0u;
    bctx_asan_finish_switch(self->asan_fake_stack, &old_b, &old_s);
    if (pkt->caller && !pkt->caller->has_asan_bounds) {
        pkt->caller->asan_bottom     = old_b;
        pkt->caller->asan_size       = old_s;
        pkt->caller->has_asan_bounds = true;
    }
    pkt->asan_done = true;

    self->caller = pkt->caller;
    if (pkt->from_fiber) {
        pkt->from_fiber->ctx    = t.prev_ctx;
        pkt->from_fiber->active = false;
    } else if (pkt->caller) {
        pkt->caller->ctx = t.prev_ctx;
    }
    self->active = true;

    if (pkt->ontop_fn) {
        pkt->data = pkt->ontop_fn(self, pkt->data);
    }
    return t;
}

BCTX_API bctx_err_t bctx_fiber_init(
    bctx_fiber_t     *fiber,
    bctx_fiber_fn_t   fn,
    size_t            stack_size,
    bctx_stack_kind_t stack_kind,
    bctx_alloc_t     *alloc) {
    if (!fiber || !fn) return BCTX_ERR_INVALID_ARG;
    memset(fiber, 0, sizeof(*fiber));

    bctx_err_t err = bctx_stack_alloc(&fiber->stack, stack_size, stack_kind, alloc);
    if (err != BCTX_OK) return err;

    fiber->fn  = fn;
    fiber->ctx = bctx_make(fiber->stack.base, fiber->stack.size, bctx_fiber_entry);
    if (!fiber->ctx) {
        bctx_stack_free(&fiber->stack);
        return BCTX_ERR_STACK_TOO_SMALL;
    }
    return BCTX_OK;
}

BCTX_API void bctx_fiber_destroy(bctx_fiber_t *fiber) {
    if (!fiber) return;
#ifdef BCTX_HAS_ASAN
    if (fiber->started && !fiber->done && !fiber->active && fiber->ctx && fiber->asan_fake_stack) {
        /* Reclaim abandoned fiber's ASan fake stack before freeing stack memory */
        void *caller_fake = NULL;
        const void *old_b = NULL;
        size_t old_s = 0u;
        bctx_asan_start_switch(&caller_fake, fiber->stack.base, fiber->stack.size);
        bctx_asan_finish_switch(fiber->asan_fake_stack, &old_b, &old_s);
        bctx_asan_start_switch(NULL, old_b, old_s);
        bctx_asan_finish_switch(caller_fake, &old_b, &old_s);
        fiber->asan_fake_stack = NULL;
    }
#endif
    bctx_stack_free(&fiber->stack);
    memset(fiber, 0, sizeof(*fiber));
}

BCTX_API bool bctx_fiber_is_done(const bctx_fiber_t *fiber) {
    return fiber ? fiber->done : true;
}

BCTX_API bctx_err_t bctx_fiber_resume_with(
    bctx_fiber_t         *fiber,
    void                 *data,
    bctx_fiber_ontop_fn_t ontop_fn,
    void                **out_data) {
    if (!fiber) return BCTX_ERR_INVALID_ARG;
    if (fiber->done) return BCTX_ERR_ALREADY_DONE;
    if (!fiber->ctx) return BCTX_ERR_INVALID_ARG;
    if (fiber->active) return BCTX_ERR_ACTIVE;

    bctx_fiber_caller_t caller_rec;
    memset(&caller_rec, 0, sizeof(caller_rec));

    bctx_fiber_pkt_t pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.target     = fiber;
    pkt.from_fiber = NULL;
    pkt.caller     = &caller_rec;
    pkt.ontop_fn   = ontop_fn;
    pkt.data       = data;

    bctx_asan_start_switch(&caller_rec.asan_fake_stack, fiber->stack.base, fiber->stack.size);
    bctx_transfer_t ret;
    if (ontop_fn) {
        ret = bctx_ontop(fiber->ctx, &pkt, bctx_fiber_ontop_trampoline);
    } else {
        ret = bctx_jump(fiber->ctx, &pkt);
    }
    const void *old_b = NULL;
    size_t old_s = 0u;
    bctx_asan_finish_switch(caller_rec.asan_fake_stack, &old_b, &old_s);

    bctx_fiber_pkt_t *ret_pkt = (bctx_fiber_pkt_t *)ret.data;
    if (ret_pkt && ret_pkt->from_fiber) {
        bctx_fiber_t *last = ret_pkt->from_fiber;
        last->ctx    = last->done ? NULL : ret.prev_ctx;
        last->active = false;
    }
    if (out_data) {
        *out_data = ret_pkt ? ret_pkt->data : NULL;
    }
    return BCTX_OK;
}

BCTX_API bctx_err_t bctx_fiber_resume(
    bctx_fiber_t *fiber,
    void         *data,
    void        **out_data) {
    return bctx_fiber_resume_with(fiber, data, NULL, out_data);
}

BCTX_API void *bctx_fiber_suspend(bctx_fiber_t *self, void *yield_data) {
    if (!self || !self->caller) return NULL;
    bctx_fiber_pkt_t ret_pkt;
    memset(&ret_pkt, 0, sizeof(ret_pkt));
    ret_pkt.from_fiber = self;
    ret_pkt.caller     = self->caller;
    ret_pkt.data       = yield_data;

    self->active = false;
    bctx_asan_start_switch(
        &self->asan_fake_stack,
        self->caller->asan_bottom,
        self->caller->asan_size);
    bctx_transfer_t t = bctx_jump(self->caller->ctx, &ret_pkt);
    bctx_fiber_complete_arrival(self, t);
    return ((bctx_fiber_pkt_t *)t.data)->data;
}

BCTX_API void *bctx_fiber_transfer(bctx_fiber_t *from, bctx_fiber_t *to, void *data) {
    if (!from || !to || to->done || to->active) return NULL;
    if (from == to) return data;

    bctx_fiber_pkt_t pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.target     = to;
    pkt.from_fiber = from;
    pkt.caller     = from->caller;
    pkt.data       = data;

    bctx_asan_start_switch(&from->asan_fake_stack, to->stack.base, to->stack.size);
    bctx_transfer_t t = bctx_jump(to->ctx, &pkt);
    bctx_fiber_complete_arrival(from, t);
    return ((bctx_fiber_pkt_t *)t.data)->data;
}

/* =========================================================================
 * 3B. Structured Coroutine / Generator (`bctx_coro_t`)
 * ========================================================================= */
struct bctx_coro {
    bctx_t         ctx;
    bctx_t         caller_ctx;
    bctx_stack_t   stack;
    bctx_coro_fn_t fn;
    bctx_alloc_t  *alloc;
    void          *transfer_val;
    bool           done;
    bool           active;
    bctx_err_t     last_err;
    void          *asan_fake_stack;
    const void    *caller_asan_bottom;
    size_t         caller_asan_size;
};

static void bctx_coro_entry(bctx_transfer_t t) {
    bctx_coro_t *coro = (bctx_coro_t *)t.data;
    coro->caller_ctx = t.prev_ctx;
    bctx_asan_finish_switch(
        coro->asan_fake_stack,
        &coro->caller_asan_bottom,
        &coro->caller_asan_size);

    void *initial_arg = coro->transfer_val;
    void *final_ret   = coro->fn(coro, initial_arg);

    coro->transfer_val = final_ret;
    coro->done         = true;
    coro->active       = false;

    bctx_asan_start_switch(NULL, coro->caller_asan_bottom, coro->caller_asan_size);
    bctx_jump(coro->caller_ctx, coro);
}

BCTX_API bctx_coro_t *bctx_coro_create(
    bctx_coro_fn_t    fn,
    size_t            stack_size,
    bctx_stack_kind_t stack_kind,
    bctx_alloc_t     *alloc) {
    if (!fn) return NULL;
    bctx_alloc_t *a = bctx_resolve_alloc(alloc);
    bctx_coro_t *coro = (bctx_coro_t *)bctx_mem_alloc(a, sizeof(bctx_coro_t), BCTX_DEFAULT_ALIGN);
    if (!coro) return NULL;
    memset(coro, 0, sizeof(*coro));
    coro->fn       = fn;
    coro->alloc    = a;
    coro->last_err = BCTX_OK;

    bctx_err_t err = bctx_stack_alloc(&coro->stack, stack_size, stack_kind, a);
    if (err != BCTX_OK) {
        bctx_mem_free(a, coro, sizeof(bctx_coro_t), BCTX_DEFAULT_ALIGN);
        return NULL;
    }
    coro->ctx = bctx_make(coro->stack.base, coro->stack.size, bctx_coro_entry);
    if (!coro->ctx) {
        bctx_stack_free(&coro->stack);
        bctx_mem_free(a, coro, sizeof(bctx_coro_t), BCTX_DEFAULT_ALIGN);
        return NULL;
    }
    return coro;
}

BCTX_API bctx_coro_t *bctx_coro_create_default(bctx_coro_fn_t fn) {
    return bctx_coro_create(fn, 0u, BCTX_STACK_FIXEDSIZE, NULL);
}

BCTX_API void *bctx_coro_resume(bctx_coro_t *coro, void *arg) {
    if (!coro) return NULL;
    if (coro->done) {
        coro->last_err = BCTX_ERR_ALREADY_DONE;
        return NULL;
    }
    if (coro->active) {
        coro->last_err = BCTX_ERR_ACTIVE;
        return NULL;
    }
    coro->last_err     = BCTX_OK;
    coro->active       = true;
    coro->transfer_val = arg;

    void *caller_fake = NULL;
    bctx_asan_start_switch(&caller_fake, coro->stack.base, coro->stack.size);
    bctx_transfer_t t = bctx_jump(coro->ctx, coro);
    const void *old_b = NULL;
    size_t old_s = 0u;
    bctx_asan_finish_switch(caller_fake, &old_b, &old_s);

    coro->ctx    = coro->done ? NULL : t.prev_ctx;
    coro->active = false;
    return coro->transfer_val;
}

BCTX_API void *bctx_coro_yield(bctx_coro_t *coro, void *val) {
    if (!coro || !coro->active) return NULL;
    coro->transfer_val = val;

    bctx_asan_start_switch(
        &coro->asan_fake_stack,
        coro->caller_asan_bottom,
        coro->caller_asan_size);
    bctx_transfer_t t = bctx_jump(coro->caller_ctx, coro);
    coro->caller_ctx = t.prev_ctx;
    bctx_asan_finish_switch(
        coro->asan_fake_stack,
        &coro->caller_asan_bottom,
        &coro->caller_asan_size);

    return coro->transfer_val;
}

BCTX_API bool bctx_coro_is_done(const bctx_coro_t *coro) {
    return coro ? coro->done : true;
}

BCTX_API bctx_err_t bctx_coro_last_error(const bctx_coro_t *coro) {
    return coro ? coro->last_err : BCTX_ERR_INVALID_ARG;
}

BCTX_API void bctx_coro_destroy(bctx_coro_t *coro) {
    if (!coro) return;
#ifdef BCTX_HAS_ASAN
    if (!coro->done && !coro->active && coro->ctx && coro->asan_fake_stack) {
        void *caller_fake = NULL;
        const void *old_b = NULL;
        size_t old_s = 0u;
        bctx_asan_start_switch(&caller_fake, coro->stack.base, coro->stack.size);
        bctx_asan_finish_switch(coro->asan_fake_stack, &old_b, &old_s);
        bctx_asan_start_switch(NULL, old_b, old_s);
        bctx_asan_finish_switch(caller_fake, &old_b, &old_s);
        coro->asan_fake_stack = NULL;
    }
#endif
    bctx_alloc_t *a = coro->alloc;
    bctx_stack_free(&coro->stack);
    bctx_mem_free(a, coro, sizeof(bctx_coro_t), BCTX_DEFAULT_ALIGN);
}
