/*
 * bipc_mq.c - Priority-ordered interprocess message_queue
 *
 * Mirrors Boost.Interprocess <boost/interprocess/ipc/message_queue.hpp>:
 *   - Shared-memory binary max-heap ordered by (priority DESC, seq_no ASC)
 *     so higher priority messages dequeue first and equal-priority messages
 *     dequeue in strict FIFO order.
 *   - Supports send, try_send, timed_send, receive, try_receive, timed_receive.
 */

#include "bipc_internal.h"

#define BIPC_PRIV_MQ_PFX   "/bipc_mq_"
#define BIPC_PRIV_MQ_MAGIC 0x424950434D513031ULL /* "BIPCMQ01" */

typedef struct bi_mq_slot_hdr {
    unsigned int priority;
    uint32_t     pad;
    uint64_t     seq;
    size_t       msg_len;
} bi_mq_slot_hdr_t;

typedef struct bi_mq_hdr {
    uint64_t     magic;
    uint32_t     init_state;
    uint32_t     pad;
    size_t       max_num_msg;
    size_t       max_msg_size;
    size_t       slot_stride;
    size_t       cur_num_msg;
    uint64_t     next_seq;
    size_t       heap_idx_off;  /* Array of size_t slot indices [0..max_num_msg-1] */
    size_t       free_stk_off;  /* Stack of free slot indices   [0..max_num_msg-1] */
    size_t       free_top;
    size_t       slots_off;     /* Base offset of slot array                       */
    bipc_mutex_t mtx;
    bipc_cond_t  cond_not_empty;
    bipc_cond_t  cond_not_full;
} bi_mq_hdr_t;

static inline size_t bi_mq_align8(size_t n) {
    return (n + 7u) & ~(size_t)7u;
}

static inline bi_mq_hdr_t *bi_mq_hdr(const bipc_mq_t *mq) {
    if (!mq || !mq->reg.user_addr) return NULL;
    return (bi_mq_hdr_t *)mq->reg.user_addr;
}

static inline size_t *bi_mq_heap(bi_mq_hdr_t *h) {
    return (size_t *)((char *)h + h->heap_idx_off);
}

static inline size_t *bi_mq_free_stk(bi_mq_hdr_t *h) {
    return (size_t *)((char *)h + h->free_stk_off);
}

static inline bi_mq_slot_hdr_t *bi_mq_slot(bi_mq_hdr_t *h, size_t slot_idx) {
    return (bi_mq_slot_hdr_t *)((char *)h + h->slots_off + slot_idx * h->slot_stride);
}

static inline uint8_t *bi_mq_slot_data(bi_mq_slot_hdr_t *slot) {
    return (uint8_t *)slot + sizeof(bi_mq_slot_hdr_t);
}

/* Returns true if slot `a` should dequeue BEFORE slot `b` */
static inline bool bi_mq_higher(bi_mq_hdr_t *h, size_t slot_a, size_t slot_b) {
    const bi_mq_slot_hdr_t *sa = bi_mq_slot(h, slot_a);
    const bi_mq_slot_hdr_t *sb = bi_mq_slot(h, slot_b);
    if (sa->priority != sb->priority) {
        return sa->priority > sb->priority;
    }
    return sa->seq < sb->seq; /* Earlier arrival wins FIFO tie */
}

BIPC_API bool bipc_mq_open(
    bipc_mq_t       *mq,
    bipc_open_mode_t mode,
    const char      *name,
    size_t           max_num_msg,
    size_t           max_msg_size,
    int             *out_err)
{
    if (!mq || !name) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    if (mode != BIPC_OPEN_ONLY && (max_num_msg == 0 || max_msg_size == 0)) {
        bi_set_err(out_err, EINVAL);
        return false;
    }

    size_t slot_stride = bi_mq_align8(sizeof(bi_mq_slot_hdr_t) + max_msg_size);
    size_t heap_off    = bi_mq_align8(sizeof(bi_mq_hdr_t));
    size_t free_off    = heap_off + bi_mq_align8(max_num_msg * sizeof(size_t));
    size_t slots_off   = free_off + bi_mq_align8(max_num_msg * sizeof(size_t));
    size_t total_size  = (mode == BIPC_OPEN_ONLY) ? 0 : (slots_off + max_num_msg * slot_stride);

    bool created = false;
    if (!bipc_priv_open_or_create_shm_block(&mq->shm, &mq->reg, mode, BIPC_PRIV_MQ_PFX, name,
                                     total_size, &created, out_err)) {
        return false;
    }

    bi_mq_hdr_t *h = bi_mq_hdr(mq);
    if (created) {
        memset(h, 0, heap_off);
        h->magic        = BIPC_PRIV_MQ_MAGIC;
        h->max_num_msg  = max_num_msg;
        h->max_msg_size = max_msg_size;
        h->slot_stride  = slot_stride;
        h->cur_num_msg  = 0;
        h->next_seq     = 1ULL;
        h->heap_idx_off = heap_off;
        h->free_stk_off = free_off;
        h->slots_off    = slots_off;
        h->free_top     = max_num_msg;

        size_t *fstk = bi_mq_free_stk(h);
        for (size_t i = 0; i < max_num_msg; ++i) {
            fstk[i] = (max_num_msg - 1u) - i;
        }

        if (!bipc_mutex_init(&h->mtx, out_err) ||
            !bipc_cond_init(&h->cond_not_empty, out_err) ||
            !bipc_cond_init(&h->cond_not_full, out_err)) {
            bi_atomic_store_u32(&h->init_state, BIPC_PRIV_INIT_FAILED);
            (void)bipc_mq_remove(name);
            bipc_mq_close(mq);
            return false;
        }
        bi_atomic_store_u32(&h->init_state, BIPC_PRIV_INIT_DONE);
        return true;
    }

    if (!bipc_priv_wait_for_init(&h->init_state, out_err) || h->magic != BIPC_PRIV_MQ_MAGIC) {
        if (out_err && *out_err == 0) *out_err = EINVAL;
        bipc_mq_close(mq);
        return false;
    }
    return true;
}

static bool bi_mq_send_impl(
    bipc_mq_t    *mq,
    const void   *buffer,
    size_t        buffer_size,
    unsigned int  priority,
    int           wait_mode, /* 0=try, 1=block, 2=timed */
    uint64_t      timeout_ms,
    bool         *out_sent,
    int          *out_err)
{
    if (out_sent) *out_sent = false;
    bi_mq_hdr_t *h = bi_mq_hdr(mq);
    if (!h || (buffer_size > 0 && !buffer)) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    if (buffer_size > h->max_msg_size) {
        bi_set_err(out_err, EMSGSIZE);
        return false;
    }

    if (!bipc_mutex_lock(&h->mtx, out_err)) return false;

    while (h->cur_num_msg == h->max_num_msg) {
        if (wait_mode == 0) {
            (void)bipc_mutex_unlock(&h->mtx, NULL);
            bi_set_err(out_err, 0);
            return true;
        }
        if (wait_mode == 1) {
            if (!bipc_cond_wait(&h->cond_not_full, &h->mtx, out_err)) {
                (void)bipc_mutex_unlock(&h->mtx, NULL);
                return false;
            }
        } else {
            bool notified = false;
            if (!bipc_cond_timed_wait(&h->cond_not_full, &h->mtx, timeout_ms, &notified, out_err)) {
                (void)bipc_mutex_unlock(&h->mtx, NULL);
                return false;
            }
            if (!notified && h->cur_num_msg == h->max_num_msg) {
                (void)bipc_mutex_unlock(&h->mtx, NULL);
                bi_set_err(out_err, 0);
                return true;
            }
        }
    }

    size_t *fstk = bi_mq_free_stk(h);
    size_t slot_idx = fstk[--h->free_top];

    bi_mq_slot_hdr_t *slot = bi_mq_slot(h, slot_idx);
    slot->priority = priority;
    slot->seq      = h->next_seq++;
    slot->msg_len  = buffer_size;
    if (buffer_size > 0) {
        memcpy(bi_mq_slot_data(slot), buffer, buffer_size);
    }

    /* Sift up in binary max-heap */
    size_t *heap = bi_mq_heap(h);
    size_t pos = h->cur_num_msg++;
    heap[pos] = slot_idx;
    while (pos > 0) {
        size_t parent = (pos - 1u) / 2u;
        if (!bi_mq_higher(h, heap[pos], heap[parent])) break;
        size_t tmp = heap[parent];
        heap[parent] = heap[pos];
        heap[pos] = tmp;
        pos = parent;
    }

    (void)bipc_cond_notify_one(&h->cond_not_empty, NULL);
    (void)bipc_mutex_unlock(&h->mtx, NULL);
    if (out_sent) *out_sent = true;
    bi_set_err(out_err, 0);
    return true;
}

static bool bi_mq_recv_impl(
    bipc_mq_t    *mq,
    void         *buffer,
    size_t        buffer_size,
    size_t       *out_recvd_size,
    unsigned int *out_priority,
    int           wait_mode,
    uint64_t      timeout_ms,
    bool         *out_recvd,
    int          *out_err)
{
    if (out_recvd) *out_recvd = false;
    if (out_recvd_size) *out_recvd_size = 0;
    if (out_priority) *out_priority = 0;

    bi_mq_hdr_t *h = bi_mq_hdr(mq);
    if (!h || !buffer) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    if (buffer_size < h->max_msg_size) {
        bi_set_err(out_err, EMSGSIZE);
        return false;
    }

    if (!bipc_mutex_lock(&h->mtx, out_err)) return false;

    while (h->cur_num_msg == 0) {
        if (wait_mode == 0) {
            (void)bipc_mutex_unlock(&h->mtx, NULL);
            bi_set_err(out_err, 0);
            return true;
        }
        if (wait_mode == 1) {
            if (!bipc_cond_wait(&h->cond_not_empty, &h->mtx, out_err)) {
                (void)bipc_mutex_unlock(&h->mtx, NULL);
                return false;
            }
        } else {
            bool notified = false;
            if (!bipc_cond_timed_wait(&h->cond_not_empty, &h->mtx, timeout_ms, &notified, out_err)) {
                (void)bipc_mutex_unlock(&h->mtx, NULL);
                return false;
            }
            if (!notified && h->cur_num_msg == 0) {
                (void)bipc_mutex_unlock(&h->mtx, NULL);
                bi_set_err(out_err, 0);
                return true;
            }
        }
    }

    size_t *heap = bi_mq_heap(h);
    size_t top_slot = heap[0];
    bi_mq_slot_hdr_t *slot = bi_mq_slot(h, top_slot);

    if (slot->msg_len > 0) {
        memcpy(buffer, bi_mq_slot_data(slot), slot->msg_len);
    }
    if (out_recvd_size) *out_recvd_size = slot->msg_len;
    if (out_priority) *out_priority = slot->priority;

    /* Return slot to free stack & sift down root */
    size_t *fstk = bi_mq_free_stk(h);
    fstk[h->free_top++] = top_slot;

    h->cur_num_msg--;
    if (h->cur_num_msg > 0) {
        heap[0] = heap[h->cur_num_msg];
        size_t pos = 0;
        for (;;) {
            size_t left  = pos * 2u + 1u;
            size_t right = pos * 2u + 2u;
            size_t best  = pos;
            if (left < h->cur_num_msg && bi_mq_higher(h, heap[left], heap[best])) {
                best = left;
            }
            if (right < h->cur_num_msg && bi_mq_higher(h, heap[right], heap[best])) {
                best = right;
            }
            if (best == pos) break;
            size_t tmp = heap[pos];
            heap[pos] = heap[best];
            heap[best] = tmp;
            pos = best;
        }
    }

    (void)bipc_cond_notify_one(&h->cond_not_full, NULL);
    (void)bipc_mutex_unlock(&h->mtx, NULL);
    if (out_recvd) *out_recvd = true;
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API bool bipc_mq_send(bipc_mq_t *mq, const void *buffer, size_t buffer_size, unsigned int priority, int *out_err) {
    return bi_mq_send_impl(mq, buffer, buffer_size, priority, 1, 0, NULL, out_err);
}
BIPC_API bool bipc_mq_try_send(bipc_mq_t *mq, const void *buffer, size_t buffer_size, unsigned int priority, bool *out_sent, int *out_err) {
    return bi_mq_send_impl(mq, buffer, buffer_size, priority, 0, 0, out_sent, out_err);
}
BIPC_API bool bipc_mq_timed_send(bipc_mq_t *mq, const void *buffer, size_t buffer_size, unsigned int priority, uint64_t timeout_ms, bool *out_sent, int *out_err) {
    return bi_mq_send_impl(mq, buffer, buffer_size, priority, 2, timeout_ms, out_sent, out_err);
}

BIPC_API bool bipc_mq_receive(bipc_mq_t *mq, void *buffer, size_t buffer_size, size_t *out_recvd_size, unsigned int *out_priority, int *out_err) {
    return bi_mq_recv_impl(mq, buffer, buffer_size, out_recvd_size, out_priority, 1, 0, NULL, out_err);
}
BIPC_API bool bipc_mq_try_receive(bipc_mq_t *mq, void *buffer, size_t buffer_size, size_t *out_recvd_size, unsigned int *out_priority, bool *out_recvd, int *out_err) {
    return bi_mq_recv_impl(mq, buffer, buffer_size, out_recvd_size, out_priority, 0, 0, out_recvd, out_err);
}
BIPC_API bool bipc_mq_timed_receive(bipc_mq_t *mq, void *buffer, size_t buffer_size, size_t *out_recvd_size, unsigned int *out_priority, uint64_t timeout_ms, bool *out_recvd, int *out_err) {
    return bi_mq_recv_impl(mq, buffer, buffer_size, out_recvd_size, out_priority, 2, timeout_ms, out_recvd, out_err);
}

BIPC_API size_t bipc_mq_get_max_msg(const bipc_mq_t *mq) {
    const bi_mq_hdr_t *h = bi_mq_hdr(mq);
    return h ? h->max_num_msg : 0;
}

BIPC_API size_t bipc_mq_get_max_msg_size(const bipc_mq_t *mq) {
    const bi_mq_hdr_t *h = bi_mq_hdr(mq);
    return h ? h->max_msg_size : 0;
}

BIPC_API size_t bipc_mq_get_num_msg(bipc_mq_t *mq) {
    bi_mq_hdr_t *h = bi_mq_hdr(mq);
    if (!h || !bipc_mutex_lock(&h->mtx, NULL)) return 0;
    size_t n = h->cur_num_msg;
    (void)bipc_mutex_unlock(&h->mtx, NULL);
    return n;
}

BIPC_API void bipc_mq_close(bipc_mq_t *mq) {
    if (!mq) return;
    bipc_mapped_region_unmap(&mq->reg);
    bipc_shm_close(&mq->shm);
}

BIPC_API bool bipc_mq_remove(const char *name) {
    char *pname = bipc_priv_make_posix_ipc_name(BIPC_PRIV_MQ_PFX, name);
    if (!pname) return false;
    bool ok = (shm_unlink(pname) == 0);
    free(pname);
    return ok;
}
