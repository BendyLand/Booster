/*
 * blog_async.c - Bounded MPSC background worker queue for async logging
 */

#include "blog_internal.h"

static void *blog_async_worker_main(void *arg) {
    blog_logger_t *lg = (blog_logger_t *)arg;

    for (;;) {
        pthread_mutex_lock(&lg->queue_mtx);
        while (lg->queue_count == 0u && !lg->shutting_down) {
            pthread_cond_wait(&lg->cond_not_empty, &lg->queue_mtx);
        }
        if (lg->queue_count == 0u && lg->shutting_down) {
            pthread_cond_broadcast(&lg->cond_flushed);
            pthread_mutex_unlock(&lg->queue_mtx);
            break;
        }

        blog_entry_t item = lg->queue[lg->queue_head];
        lg->queue_head = (lg->queue_head + 1u) % lg->queue_cap;
        lg->queue_count--;
        pthread_cond_signal(&lg->cond_not_full);
        pthread_mutex_unlock(&lg->queue_mtx);

        blog_sinks_dispatch_entry(lg, &item);

        pthread_mutex_lock(&lg->queue_mtx);
        lg->processed_seq++;
        if (lg->processed_seq >= lg->enqueued_seq || lg->queue_count == 0u) {
            pthread_cond_broadcast(&lg->cond_flushed);
        }
        pthread_mutex_unlock(&lg->queue_mtx);
    }

    return NULL;
}

BLOG_API bool blog_logger_enable_async(blog_logger_t *logger, size_t queue_capacity) {
    if (!logger || queue_capacity == 0u) {
        return false;
    }

    pthread_mutex_lock(&logger->queue_mtx);
    if (logger->worker_started) {
        pthread_mutex_unlock(&logger->queue_mtx);
        return true;
    }
    if (queue_capacity > (SIZE_MAX / sizeof(blog_entry_t))) {
        pthread_mutex_unlock(&logger->queue_mtx);
        return false;
    }

    size_t alloc_bytes = queue_capacity * sizeof(blog_entry_t);
    blog_entry_t *q = (blog_entry_t *)blog_alloc_mem(logger->alloc, alloc_bytes);
    if (!q) {
        pthread_mutex_unlock(&logger->queue_mtx);
        return false;
    }

    logger->queue          = q;
    logger->queue_cap      = queue_capacity;
    logger->queue_head     = 0u;
    logger->queue_tail     = 0u;
    logger->queue_count    = 0u;
    logger->enqueued_seq   = 0ULL;
    logger->processed_seq  = 0ULL;
    logger->shutting_down  = false;

    if (pthread_create(&logger->worker_thread, NULL, blog_async_worker_main, logger) != 0) {
        blog_free_mem(logger->alloc, q, alloc_bytes);
        logger->queue     = NULL;
        logger->queue_cap = 0u;
        pthread_mutex_unlock(&logger->queue_mtx);
        return false;
    }

    logger->worker_started = true;
    atomic_store_explicit(&logger->async_enabled, true, memory_order_release);
    pthread_mutex_unlock(&logger->queue_mtx);
    return true;
}

BLOG_API bool blog_logger_is_async(const blog_logger_t *logger) {
    if (!logger) {
        return false;
    }
    return atomic_load_explicit(&logger->async_enabled, memory_order_acquire);
}

BLOG_API void blog_logger_set_overflow_policy(
    blog_logger_t         *logger,
    blog_overflow_policy_t policy)
{
    if (!logger) {
        return;
    }
    if (policy != BLOG_OVERFLOW_BLOCK && policy != BLOG_OVERFLOW_DROP_NEWEST) {
        return;
    }
    atomic_store_explicit(&logger->overflow_policy, (int)policy, memory_order_relaxed);
}

BLOG_API blog_overflow_policy_t blog_logger_get_overflow_policy(const blog_logger_t *logger) {
    if (!logger) {
        return BLOG_OVERFLOW_BLOCK;
    }
    return (blog_overflow_policy_t)atomic_load_explicit(
        &logger->overflow_policy, memory_order_relaxed);
}

BLOG_API uint64_t blog_logger_dropped_count(const blog_logger_t *logger) {
    if (!logger) {
        return 0ULL;
    }
    return (uint64_t)atomic_load_explicit(&logger->dropped_count, memory_order_relaxed);
}

BLOG_INTERNAL void blog_async_enqueue_or_dispatch(
    blog_logger_t      *logger,
    const blog_entry_t *entry)
{
    pthread_mutex_lock(&logger->queue_mtx);
    if (!logger->worker_started || logger->shutting_down) {
        pthread_mutex_unlock(&logger->queue_mtx);
        blog_sinks_dispatch_entry(logger, entry);
        return;
    }

    if (logger->queue_count == logger->queue_cap) {
        int pol = atomic_load_explicit(&logger->overflow_policy, memory_order_relaxed);
        if (pol == (int)BLOG_OVERFLOW_DROP_NEWEST) {
            atomic_fetch_add_explicit(&logger->dropped_count, 1ULL, memory_order_relaxed);
            pthread_mutex_unlock(&logger->queue_mtx);
            return;
        }
        while (logger->queue_count == logger->queue_cap && !logger->shutting_down) {
            pthread_cond_wait(&logger->cond_not_full, &logger->queue_mtx);
        }
        if (logger->shutting_down) {
            pthread_mutex_unlock(&logger->queue_mtx);
            return;
        }
    }

    logger->queue[logger->queue_tail] = *entry;
    logger->queue_tail = (logger->queue_tail + 1u) % logger->queue_cap;
    logger->queue_count++;
    logger->enqueued_seq++;
    pthread_cond_signal(&logger->cond_not_empty);
    pthread_mutex_unlock(&logger->queue_mtx);
}

BLOG_INTERNAL void blog_async_wait_drained(blog_logger_t *logger) {
    if (!atomic_load_explicit(&logger->async_enabled, memory_order_acquire)) {
        return;
    }
    pthread_mutex_lock(&logger->queue_mtx);
    if (logger->worker_started) {
        uint64_t target = logger->enqueued_seq;
        while (logger->processed_seq < target && logger->worker_started) {
            pthread_cond_wait(&logger->cond_flushed, &logger->queue_mtx);
        }
    }
    pthread_mutex_unlock(&logger->queue_mtx);
}

BLOG_INTERNAL void blog_async_shutdown(blog_logger_t *logger) {
    pthread_mutex_lock(&logger->queue_mtx);
    if (!logger->worker_started) {
        pthread_mutex_unlock(&logger->queue_mtx);
        return;
    }
    logger->shutting_down = true;
    atomic_store_explicit(&logger->async_enabled, false, memory_order_release);
    pthread_cond_broadcast(&logger->cond_not_empty);
    pthread_cond_broadcast(&logger->cond_not_full);
    pthread_t th = logger->worker_thread;
    pthread_mutex_unlock(&logger->queue_mtx);

    (void)pthread_join(th, NULL);

    pthread_mutex_lock(&logger->queue_mtx);
    if (logger->queue) {
        blog_free_mem(logger->alloc, logger->queue, logger->queue_cap * sizeof(blog_entry_t));
        logger->queue     = NULL;
        logger->queue_cap = 0u;
    }
    logger->worker_started = false;
    logger->shutting_down  = false;
    pthread_mutex_unlock(&logger->queue_mtx);
}
