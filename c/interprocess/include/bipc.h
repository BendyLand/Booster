/*
 * bipc.h - Pure C Port of Boost.Interprocess
 *
 * Recreates Boost.Interprocess in pure ISO C11 + POSIX.1-2008:
 *   1. Low-Level Shared Memory & File Mapping:
 *      bipc_shm_t (shared_memory_object), bipc_file_mapping_t (file_mapping),
 *      bipc_mapped_region_t (mapped_region with unaligned offset support,
 *      copy_on_write, flush, advise), and bipc_anonymous_shared_memory.
 *   2. Address-Independent Relative Pointers:
 *      bipc_offset_ptr_t (offset_ptr using Boost's offset==1 NULL convention).
 *   3. Anonymous & Named Process-Shared Synchronization + File Locks:
 *      bipc_mutex_t, bipc_recursive_mutex_t, bipc_cond_t, bipc_sem_t,
 *      bipc_sharable_mutex_t (reader-writer), bipc_named_mutex_t,
 *      bipc_named_sem_t, bipc_named_cond_t, bipc_named_sharable_mutex_t,
 *      and bipc_file_lock_t.
 *   4. Managed Shared Memory & Managed Mapped Files:
 *      Offset-based best-fit coalescing heap + process-safe directory for
 *      named, unique, and anonymous construct / find_or_construct / find /
 *      destroy / grow across distinct virtual base addresses.
 *   5. Priority Interprocess Message Queue (message_queue):
 *      Max-heap (priority + strict FIFO tie-breaking) with blocking,
 *      non-blocking (try_*), and timeout-bounded (timed_*) send/receive.
 */

#ifndef BIPC_H_INCLUDED
#define BIPC_H_INCLUDED

#include <pthread.h>
#include <semaphore.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BIPC_API
#  if defined(BIPC_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BIPC_API static __attribute__((unused))
#    else
#      define BIPC_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BIPC_SHARED_BUILD)
#      define BIPC_API __declspec(dllexport)
#    elif defined(BIPC_SHARED)
#      define BIPC_API __declspec(dllimport)
#    else
#      define BIPC_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BIPC_API __attribute__((visibility("default")))
#  else
#    define BIPC_API
#  endif
#endif

/* -------------------------------------------------------------------------
 * Creation & Access Modes (mirrors boost::interprocess tags)
 * ------------------------------------------------------------------------- */
typedef enum bipc_open_mode {
    BIPC_CREATE_ONLY = 0,
    BIPC_OPEN_ONLY,
    BIPC_OPEN_OR_CREATE
} bipc_open_mode_t;

typedef enum bipc_access_mode {
    BIPC_READ_ONLY = 0,
    BIPC_READ_WRITE,
    BIPC_COPY_ON_WRITE
} bipc_access_mode_t;

BIPC_API const char *bipc_strerror(int err_code);
BIPC_API size_t      bipc_get_page_size(void);

/* =========================================================================
 * 1. Address-Independent Offset Pointer (boost::interprocess::offset_ptr)
 *    Uses offset == 1 as NULL sentinel so self-pointing offset == 0 is valid.
 * ========================================================================= */
typedef struct bipc_offset_ptr {
    ptrdiff_t internal_offset;
} bipc_offset_ptr_t;

static inline void bipc_offset_ptr_set(bipc_offset_ptr_t *op, const void *target) {
    if (!op) return;
    if (!target) {
        op->internal_offset = 1;
    } else {
        op->internal_offset = (ptrdiff_t)((const char *)target - (const char *)op);
    }
}

static inline void *bipc_offset_ptr_get(const bipc_offset_ptr_t *op) {
    if (!op || op->internal_offset == 1) return NULL;
    return (void *)((const char *)op + op->internal_offset);
}

static inline bool bipc_offset_ptr_is_null(const bipc_offset_ptr_t *op) {
    return !op || op->internal_offset == 1;
}

/* =========================================================================
 * 2. Shared Memory, File Mapping & Mapped Region
 * ========================================================================= */
typedef struct bipc_shm {
    int                fd;
    char              *shm_name;
    bipc_access_mode_t mode;
} bipc_shm_t;

BIPC_API void bipc_shm_init(bipc_shm_t *shm);
BIPC_API bool bipc_shm_open(bipc_shm_t *shm, bipc_open_mode_t open_mode, const char *name, bipc_access_mode_t access, int *out_err);
BIPC_API bool bipc_shm_truncate(bipc_shm_t *shm, size_t size, int *out_err);
BIPC_API bool bipc_shm_get_size(const bipc_shm_t *shm, size_t *out_size, int *out_err);
BIPC_API void bipc_shm_close(bipc_shm_t *shm);
BIPC_API bool bipc_shm_remove(const char *name);

typedef struct bipc_file_mapping {
    int                fd;
    char              *file_path;
    bipc_access_mode_t mode;
} bipc_file_mapping_t;

BIPC_API void bipc_file_mapping_init(bipc_file_mapping_t *fm);
BIPC_API bool bipc_file_mapping_open(bipc_file_mapping_t *fm, const char *file_path, bipc_access_mode_t access, int *out_err);
BIPC_API void bipc_file_mapping_close(bipc_file_mapping_t *fm);
BIPC_API bool bipc_file_mapping_remove(const char *file_path);

typedef struct bipc_mapped_region {
    void              *base_map;   /* Page-aligned mmap base */
    size_t             mapped_len; /* Total mmap byte length */
    void              *user_addr;  /* User-requested offset pointer */
    size_t             user_size;  /* User-requested region size    */
    bipc_access_mode_t mode;
} bipc_mapped_region_t;

BIPC_API void   bipc_mapped_region_init(bipc_mapped_region_t *reg);
BIPC_API bool   bipc_mapped_region_from_shm(bipc_mapped_region_t *reg, const bipc_shm_t *shm, bipc_access_mode_t access, size_t offset, size_t size, int *out_err);
BIPC_API bool   bipc_mapped_region_from_file(bipc_mapped_region_t *reg, const bipc_file_mapping_t *fm, bipc_access_mode_t access, size_t offset, size_t size, int *out_err);
BIPC_API bool   bipc_anonymous_shared_memory(bipc_mapped_region_t *reg, size_t size, int *out_err);
BIPC_API void  *bipc_mapped_region_addr(const bipc_mapped_region_t *reg);
BIPC_API size_t bipc_mapped_region_size(const bipc_mapped_region_t *reg);
BIPC_API bool   bipc_mapped_region_flush(bipc_mapped_region_t *reg, size_t offset, size_t num_bytes, bool async, int *out_err);
BIPC_API void   bipc_mapped_region_unmap(bipc_mapped_region_t *reg);

/* =========================================================================
 * 3. Synchronization Primitives (Anonymous in-SHM, Named OS-wide, File Lock)
 * ========================================================================= */
/* 3a. Anonymous process-shared primitives (construct directly in shared memory) */
typedef struct bipc_mutex {
    pthread_mutex_t mtx;
} bipc_mutex_t;

typedef struct bipc_recursive_mutex {
    pthread_mutex_t mtx;
} bipc_recursive_mutex_t;

typedef struct bipc_cond {
    pthread_cond_t cond;
} bipc_cond_t;

typedef struct bipc_sem {
    sem_t sem;
} bipc_sem_t;

typedef struct bipc_sharable_mutex {
    pthread_rwlock_t rwlock;
} bipc_sharable_mutex_t;

BIPC_API bool bipc_mutex_init(bipc_mutex_t *m, int *out_err);
BIPC_API void bipc_mutex_destroy(bipc_mutex_t *m);
BIPC_API bool bipc_mutex_lock(bipc_mutex_t *m, int *out_err);
BIPC_API bool bipc_mutex_try_lock(bipc_mutex_t *m, bool *out_locked, int *out_err);
BIPC_API bool bipc_mutex_timed_lock(bipc_mutex_t *m, uint64_t timeout_ms, bool *out_locked, int *out_err);
BIPC_API bool bipc_mutex_unlock(bipc_mutex_t *m, int *out_err);

BIPC_API bool bipc_recursive_mutex_init(bipc_recursive_mutex_t *m, int *out_err);
BIPC_API void bipc_recursive_mutex_destroy(bipc_recursive_mutex_t *m);
BIPC_API bool bipc_recursive_mutex_lock(bipc_recursive_mutex_t *m, int *out_err);
BIPC_API bool bipc_recursive_mutex_try_lock(bipc_recursive_mutex_t *m, bool *out_locked, int *out_err);
BIPC_API bool bipc_recursive_mutex_timed_lock(bipc_recursive_mutex_t *m, uint64_t timeout_ms, bool *out_locked, int *out_err);
BIPC_API bool bipc_recursive_mutex_unlock(bipc_recursive_mutex_t *m, int *out_err);

BIPC_API bool bipc_cond_init(bipc_cond_t *c, int *out_err);
BIPC_API void bipc_cond_destroy(bipc_cond_t *c);
BIPC_API bool bipc_cond_notify_one(bipc_cond_t *c, int *out_err);
BIPC_API bool bipc_cond_notify_all(bipc_cond_t *c, int *out_err);
BIPC_API bool bipc_cond_wait(bipc_cond_t *c, bipc_mutex_t *m, int *out_err);
BIPC_API bool bipc_cond_timed_wait(bipc_cond_t *c, bipc_mutex_t *m, uint64_t timeout_ms, bool *out_notified, int *out_err);

BIPC_API bool bipc_sem_init(bipc_sem_t *s, unsigned int initial_count, int *out_err);
BIPC_API void bipc_sem_destroy(bipc_sem_t *s);
BIPC_API bool bipc_sem_post(bipc_sem_t *s, int *out_err);
BIPC_API bool bipc_sem_wait(bipc_sem_t *s, int *out_err);
BIPC_API bool bipc_sem_try_wait(bipc_sem_t *s, bool *out_acquired, int *out_err);
BIPC_API bool bipc_sem_timed_wait(bipc_sem_t *s, uint64_t timeout_ms, bool *out_acquired, int *out_err);

BIPC_API bool bipc_sharable_mutex_init(bipc_sharable_mutex_t *rw, int *out_err);
BIPC_API void bipc_sharable_mutex_destroy(bipc_sharable_mutex_t *rw);
BIPC_API bool bipc_sharable_mutex_lock(bipc_sharable_mutex_t *rw, int *out_err);
BIPC_API bool bipc_sharable_mutex_try_lock(bipc_sharable_mutex_t *rw, bool *out_locked, int *out_err);
BIPC_API bool bipc_sharable_mutex_timed_lock(bipc_sharable_mutex_t *rw, uint64_t timeout_ms, bool *out_locked, int *out_err);
BIPC_API bool bipc_sharable_mutex_unlock(bipc_sharable_mutex_t *rw, int *out_err);
BIPC_API bool bipc_sharable_mutex_lock_sharable(bipc_sharable_mutex_t *rw, int *out_err);
BIPC_API bool bipc_sharable_mutex_try_lock_sharable(bipc_sharable_mutex_t *rw, bool *out_locked, int *out_err);
BIPC_API bool bipc_sharable_mutex_timed_lock_sharable(bipc_sharable_mutex_t *rw, uint64_t timeout_ms, bool *out_locked, int *out_err);
BIPC_API bool bipc_sharable_mutex_unlock_sharable(bipc_sharable_mutex_t *rw, int *out_err);

/* 3b. Named OS-wide synchronization primitives */
typedef struct bipc_named_mutex {
    bipc_shm_t           shm;
    bipc_mapped_region_t reg;
} bipc_named_mutex_t;

typedef struct bipc_named_cond {
    bipc_shm_t           shm;
    bipc_mapped_region_t reg;
} bipc_named_cond_t;

typedef struct bipc_named_sharable_mutex {
    bipc_shm_t           shm;
    bipc_mapped_region_t reg;
} bipc_named_sharable_mutex_t;

typedef struct bipc_named_sem {
    sem_t *sem;
    char  *sem_name;
} bipc_named_sem_t;

BIPC_API bool bipc_named_mutex_open(bipc_named_mutex_t *nm, bipc_open_mode_t mode, const char *name, int *out_err);
BIPC_API bool bipc_named_mutex_lock(bipc_named_mutex_t *nm, int *out_err);
BIPC_API bool bipc_named_mutex_try_lock(bipc_named_mutex_t *nm, bool *out_locked, int *out_err);
BIPC_API bool bipc_named_mutex_timed_lock(bipc_named_mutex_t *nm, uint64_t timeout_ms, bool *out_locked, int *out_err);
BIPC_API bool bipc_named_mutex_unlock(bipc_named_mutex_t *nm, int *out_err);
BIPC_API void bipc_named_mutex_close(bipc_named_mutex_t *nm);
BIPC_API bool bipc_named_mutex_remove(const char *name);

BIPC_API bool bipc_named_cond_open(bipc_named_cond_t *nc, bipc_open_mode_t mode, const char *name, int *out_err);
BIPC_API bool bipc_named_cond_notify_one(bipc_named_cond_t *nc, int *out_err);
BIPC_API bool bipc_named_cond_notify_all(bipc_named_cond_t *nc, int *out_err);
BIPC_API bool bipc_named_cond_wait(bipc_named_cond_t *nc, bipc_named_mutex_t *nm, int *out_err);
BIPC_API bool bipc_named_cond_timed_wait(bipc_named_cond_t *nc, bipc_named_mutex_t *nm, uint64_t timeout_ms, bool *out_notified, int *out_err);
BIPC_API void bipc_named_cond_close(bipc_named_cond_t *nc);
BIPC_API bool bipc_named_cond_remove(const char *name);

BIPC_API bool bipc_named_sharable_mutex_open(bipc_named_sharable_mutex_t *nrw, bipc_open_mode_t mode, const char *name, int *out_err);
BIPC_API bool bipc_named_sharable_mutex_lock(bipc_named_sharable_mutex_t *nrw, int *out_err);
BIPC_API bool bipc_named_sharable_mutex_try_lock(bipc_named_sharable_mutex_t *nrw, bool *out_locked, int *out_err);
BIPC_API bool bipc_named_sharable_mutex_unlock(bipc_named_sharable_mutex_t *nrw, int *out_err);
BIPC_API bool bipc_named_sharable_mutex_lock_sharable(bipc_named_sharable_mutex_t *nrw, int *out_err);
BIPC_API bool bipc_named_sharable_mutex_try_lock_sharable(bipc_named_sharable_mutex_t *nrw, bool *out_locked, int *out_err);
BIPC_API bool bipc_named_sharable_mutex_unlock_sharable(bipc_named_sharable_mutex_t *nrw, int *out_err);
BIPC_API void bipc_named_sharable_mutex_close(bipc_named_sharable_mutex_t *nrw);
BIPC_API bool bipc_named_sharable_mutex_remove(const char *name);

BIPC_API bool bipc_named_sem_open(bipc_named_sem_t *ns, bipc_open_mode_t mode, const char *name, unsigned int initial_count, int *out_err);
BIPC_API bool bipc_named_sem_post(bipc_named_sem_t *ns, int *out_err);
BIPC_API bool bipc_named_sem_wait(bipc_named_sem_t *ns, int *out_err);
BIPC_API bool bipc_named_sem_try_wait(bipc_named_sem_t *ns, bool *out_acquired, int *out_err);
BIPC_API bool bipc_named_sem_timed_wait(bipc_named_sem_t *ns, uint64_t timeout_ms, bool *out_acquired, int *out_err);
BIPC_API void bipc_named_sem_close(bipc_named_sem_t *ns);
BIPC_API bool bipc_named_sem_remove(const char *name);

/* 3c. Advisory File Lock (boost::interprocess::file_lock) */
typedef struct bipc_file_lock {
    int fd;
} bipc_file_lock_t;

BIPC_API bool bipc_file_lock_open(bipc_file_lock_t *fl, const char *file_path, int *out_err);
BIPC_API bool bipc_file_lock_lock(bipc_file_lock_t *fl, int *out_err);
BIPC_API bool bipc_file_lock_try_lock(bipc_file_lock_t *fl, bool *out_locked, int *out_err);
BIPC_API bool bipc_file_lock_timed_lock(bipc_file_lock_t *fl, uint64_t timeout_ms, bool *out_locked, int *out_err);
BIPC_API bool bipc_file_lock_lock_sharable(bipc_file_lock_t *fl, int *out_err);
BIPC_API bool bipc_file_lock_try_lock_sharable(bipc_file_lock_t *fl, bool *out_locked, int *out_err);
BIPC_API bool bipc_file_lock_unlock(bipc_file_lock_t *fl, int *out_err);
BIPC_API void bipc_file_lock_close(bipc_file_lock_t *fl);

/* =========================================================================
 * 4. Managed Shared Memory & Managed Mapped File
 *    (managed_shared_memory / managed_mapped_file)
 * ========================================================================= */
/* Special name tags matching boost::interprocess::anonymous_instance / unique_instance */
#define BIPC_ANONYMOUS_INSTANCE ((const char *)NULL)
#define BIPC_UNIQUE_PREFIX      "__bipc_unique__:"

typedef struct bipc_managed_segment {
    bipc_shm_t           shm;
    bipc_file_mapping_t  file;
    bipc_mapped_region_t region;
    bool                 is_file_backed;
} bipc_managed_segment_t;

BIPC_API bool   bipc_managed_shm_open(bipc_managed_segment_t *seg, bipc_open_mode_t mode, const char *name, size_t size, int *out_err);
BIPC_API bool   bipc_managed_file_open(bipc_managed_segment_t *seg, bipc_open_mode_t mode, const char *file_path, size_t size, int *out_err);
BIPC_API void   bipc_managed_close(bipc_managed_segment_t *seg);
BIPC_API bool   bipc_managed_shm_grow(const char *name, size_t extra_bytes, int *out_err);
BIPC_API bool   bipc_managed_file_grow(const char *file_path, size_t extra_bytes, int *out_err);

BIPC_API void  *bipc_managed_base(const bipc_managed_segment_t *seg);
BIPC_API size_t bipc_managed_get_size(const bipc_managed_segment_t *seg);
BIPC_API size_t bipc_managed_get_free_memory(bipc_managed_segment_t *seg);
BIPC_API bool   bipc_managed_all_memory_deallocated(bipc_managed_segment_t *seg);
BIPC_API bool   bipc_managed_check_sanity(bipc_managed_segment_t *seg);
BIPC_API size_t bipc_managed_num_named_objects(bipc_managed_segment_t *seg);

/* Raw best-fit heap allocation & deallocation inside the shared segment */
BIPC_API void  *bipc_managed_allocate(bipc_managed_segment_t *seg, size_t nbytes, int *out_err);
BIPC_API void   bipc_managed_deallocate(bipc_managed_segment_t *seg, void *ptr);

/* Named / Anonymous (name == NULL) object construction, lookup, and destruction.
 * For unique_instance(type_name), pass e.g. BIPC_UNIQUE_PREFIX "MyStruct". */
BIPC_API void *bipc_managed_construct(
    bipc_managed_segment_t *seg,
    const char             *name,
    size_t                  elem_size,
    size_t                  count,
    const void             *optional_init_elem, /* Copied into each of the `count` elements if non-NULL, else zeroed */
    int                    *out_err);

BIPC_API void *bipc_managed_find_or_construct(
    bipc_managed_segment_t *seg,
    const char             *name,
    size_t                  elem_size,
    size_t                  count,
    const void             *optional_init_elem,
    bool                   *out_created,
    int                    *out_err);

BIPC_API void *bipc_managed_find(
    bipc_managed_segment_t *seg,
    const char             *name,
    size_t                 *out_elem_size,
    size_t                 *out_count);

BIPC_API bool bipc_managed_destroy(bipc_managed_segment_t *seg, const char *name);
BIPC_API bool bipc_managed_destroy_ptr(bipc_managed_segment_t *seg, void *ptr);

/* Offset <-> local pointer conversion helpers for a managed segment */
BIPC_API size_t bipc_managed_ptr_to_handle(const bipc_managed_segment_t *seg, const void *ptr);
BIPC_API void  *bipc_managed_handle_to_ptr(const bipc_managed_segment_t *seg, size_t handle);

/* =========================================================================
 * 5. Priority Interprocess Message Queue (boost::interprocess::message_queue)
 * ========================================================================= */
typedef struct bipc_mq {
    bipc_shm_t           shm;
    bipc_mapped_region_t reg;
} bipc_mq_t;

BIPC_API bool bipc_mq_open(
    bipc_mq_t       *mq,
    bipc_open_mode_t mode,
    const char      *name,
    size_t           max_num_msg,  /* Required when creating */
    size_t           max_msg_size, /* Required when creating */
    int             *out_err);

BIPC_API bool bipc_mq_send(bipc_mq_t *mq, const void *buffer, size_t buffer_size, unsigned int priority, int *out_err);
BIPC_API bool bipc_mq_try_send(bipc_mq_t *mq, const void *buffer, size_t buffer_size, unsigned int priority, bool *out_sent, int *out_err);
BIPC_API bool bipc_mq_timed_send(bipc_mq_t *mq, const void *buffer, size_t buffer_size, unsigned int priority, uint64_t timeout_ms, bool *out_sent, int *out_err);

BIPC_API bool bipc_mq_receive(bipc_mq_t *mq, void *buffer, size_t buffer_size, size_t *out_recvd_size, unsigned int *out_priority, int *out_err);
BIPC_API bool bipc_mq_try_receive(bipc_mq_t *mq, void *buffer, size_t buffer_size, size_t *out_recvd_size, unsigned int *out_priority, bool *out_recvd, int *out_err);
BIPC_API bool bipc_mq_timed_receive(bipc_mq_t *mq, void *buffer, size_t buffer_size, size_t *out_recvd_size, unsigned int *out_priority, uint64_t timeout_ms, bool *out_recvd, int *out_err);

BIPC_API size_t bipc_mq_get_max_msg(const bipc_mq_t *mq);
BIPC_API size_t bipc_mq_get_max_msg_size(const bipc_mq_t *mq);
BIPC_API size_t bipc_mq_get_num_msg(bipc_mq_t *mq);
BIPC_API void   bipc_mq_close(bipc_mq_t *mq);
BIPC_API bool   bipc_mq_remove(const char *name);

#ifdef __cplusplus
}
#endif

#endif /* BIPC_H_INCLUDED */
