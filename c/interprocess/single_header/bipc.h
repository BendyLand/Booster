/*
 * single_header/bipc.h - Single-Header Pure C Boost.Interprocess Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -pthread):
 *     In ONE .c file (before any system headers):
 *       #define BIPC_IMPLEMENTATION
 *       #include "bipc.h"
 *     In all other files:
 *       #include "bipc.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -pthread):
 *       #define BIPC_HEADER_ONLY
 *       #include "bipc.h"
 */
#ifdef BIPC_HEADER_ONLY
#  ifndef BIPC_STATIC
#    define BIPC_STATIC
#  endif
#  ifndef BIPC_IMPLEMENTATION
#    define BIPC_IMPLEMENTATION
#  endif
#endif

#ifdef BIPC_IMPLEMENTATION
#  ifndef _XOPEN_SOURCE
#    define _XOPEN_SOURCE 700
#  endif
#  ifndef _DEFAULT_SOURCE
#    define _DEFAULT_SOURCE 1
#  endif
#endif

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

#ifdef BIPC_IMPLEMENTATION
#ifndef BIPC_IMPLEMENTATION_INCLUDED
#define BIPC_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BIPC_AMALGAMATED 1

/* --- Begin bipc_internal.h --- */
/*
 * bipc_internal.h - Internal POSIX & atomic helpers for pure C Boost.Interprocess port
 */

#ifndef BIPC_INTERNAL_H_INCLUDED
#define BIPC_INTERNAL_H_INCLUDED

#ifndef _XOPEN_SOURCE
#  define _XOPEN_SOURCE 700
#endif
#ifndef _DEFAULT_SOURCE
#  define _DEFAULT_SOURCE 1
#endif


#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#ifndef BIPC_INTERNAL
#  if defined(BIPC_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BIPC_INTERNAL static __attribute__((unused))
#    else
#      define BIPC_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BIPC_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BIPC_INTERNAL
#  endif
#endif

/* 3-state initialization marker for race-free OPEN_OR_CREATE across processes */
#define BIPC_PRIV_INIT_UNINITIALIZED 0u
#define BIPC_PRIV_INIT_DONE          2u
#define BIPC_PRIV_INIT_FAILED        3u

static inline void bi_set_err(int *out_err, int code) {
    if (out_err) *out_err = code;
}

static inline void bi_sleep_us(long us) {
    struct timespec req;
    req.tv_sec  = us / 1000000L;
    req.tv_nsec = (us % 1000000L) * 1000L;
    while (nanosleep(&req, &req) != 0 && errno == EINTR) {}
}

static inline void bi_realtime_deadline(uint64_t timeout_ms, struct timespec *out_ts) {
    clock_gettime(CLOCK_REALTIME, out_ts);
    uint64_t add_sec  = timeout_ms / 1000ULL;
    uint64_t add_nsec = (timeout_ms % 1000ULL) * 1000000ULL;
    out_ts->tv_sec += (time_t)add_sec;
    out_ts->tv_nsec += (long)add_nsec;
    if (out_ts->tv_nsec >= 1000000000L) {
        out_ts->tv_sec += 1;
        out_ts->tv_nsec -= 1000000000L;
    }
}

static inline uint32_t bi_atomic_load_u32(const uint32_t *ptr) {
#if defined(__GNUC__) || defined(__clang__)
    return __atomic_load_n(ptr, __ATOMIC_ACQUIRE);
#else
    return *(const volatile uint32_t *)ptr;
#endif
}

static inline void bi_atomic_store_u32(uint32_t *ptr, uint32_t val) {
#if defined(__GNUC__) || defined(__clang__)
    __atomic_store_n(ptr, val, __ATOMIC_RELEASE);
#else
    *(volatile uint32_t *)ptr = val;
#endif
}

/* Normalizes a Boost IPC name (e.g. "my_seg" or "/my_seg") with an optional prefix
 * (e.g. "/bipc_nmtx_") into a single-leading-slash POSIX shm/sem name. */
BIPC_INTERNAL char *bipc_priv_make_posix_ipc_name(const char *prefix, const char *name);

/* Race-free helper to create or open + size + map a shared-memory control block.
 * Sets *out_created = true for the single creator responsible for initializing contents. */
BIPC_INTERNAL bool bipc_priv_open_or_create_shm_block(
    bipc_shm_t           *shm,
    bipc_mapped_region_t *reg,
    bipc_open_mode_t      mode,
    const char           *prefix,
    const char           *name,
    size_t                create_size,
    bool                 *out_created,
    int                  *out_err);

/* Waits until *init_state == BIPC_PRIV_INIT_DONE (or fails on BIPC_PRIV_INIT_FAILED / timeout) */
BIPC_INTERNAL bool bipc_priv_wait_for_init(const uint32_t *init_state, int *out_err);

#endif /* BIPC_INTERNAL_H_INCLUDED */
/* --- End bipc_internal.h --- */

/* --- Begin bipc_shm.c --- */
/*
 * bipc_shm.c - Shared memory objects, file mappings & mapped regions
 *
 * Mirrors Boost.Interprocess:
 *   - boost/interprocess/shared_memory_object.hpp
 *   - boost/interprocess/anonymous_shared_memory.hpp
 *   - boost/interprocess/file_mapping.hpp
 *   - boost/interprocess/mapped_region.hpp
 */


BIPC_API const char *bipc_strerror(int err_code) {
    if (err_code == 0) return "Success";
    return strerror(err_code);
}

BIPC_API size_t bipc_get_page_size(void) {
    long ps = sysconf(_SC_PAGESIZE);
    return (ps > 0) ? (size_t)ps : 4096u;
}

BIPC_INTERNAL char *bipc_priv_make_posix_ipc_name(const char *prefix, const char *name) {
    if (!name || name[0] == '\0') return NULL;
    while (*name == '/') name++;
    if (*name == '\0') return NULL;

    const char *pfx = prefix ? prefix : "/";
    size_t plen = strlen(pfx);
    size_t nlen = strlen(name);
    char *out = (char *)malloc(plen + nlen + 1u);
    if (!out) return NULL;
    memcpy(out, pfx, plen);
    memcpy(out + plen, name, nlen);
    /* Sanitize any interior '/' in name to '_' for strict POSIX shm_open portability */
    for (size_t i = plen; i < plen + nlen; ++i) {
        if (out[i] == '/') out[i] = '_';
    }
    out[plen + nlen] = '\0';
    return out;
}

/* -------------------------------------------------------------------------
 * 1. shared_memory_object (bipc_shm_t)
 * ------------------------------------------------------------------------- */
BIPC_API void bipc_shm_init(bipc_shm_t *shm) {
    if (!shm) return;
    shm->fd = -1;
    shm->shm_name = NULL;
    shm->mode = BIPC_READ_ONLY;
}

BIPC_API bool bipc_shm_open(
    bipc_shm_t        *shm,
    bipc_open_mode_t   open_mode,
    const char        *name,
    bipc_access_mode_t access,
    int               *out_err)
{
    if (!shm || !name) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    bipc_shm_init(shm);

    char *pname = bipc_priv_make_posix_ipc_name("/", name);
    if (!pname) {
        bi_set_err(out_err, EINVAL);
        return false;
    }

    int oflags = (access == BIPC_READ_WRITE) ? O_RDWR : O_RDONLY;
    if (open_mode == BIPC_CREATE_ONLY) {
        oflags |= (O_CREAT | O_EXCL);
    } else if (open_mode == BIPC_OPEN_OR_CREATE) {
        oflags |= O_CREAT;
    }

    int fd = shm_open(pname, oflags, 0666);
    if (fd < 0) {
        int e = errno;
        free(pname);
        bi_set_err(out_err, e);
        return false;
    }

    int fd_flags = fcntl(fd, F_GETFD);
    if (fd_flags >= 0) (void)fcntl(fd, F_SETFD, fd_flags | FD_CLOEXEC);

    shm->fd = fd;
    shm->shm_name = pname;
    shm->mode = access;
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API bool bipc_shm_truncate(bipc_shm_t *shm, size_t size, int *out_err) {
    if (!shm || shm->fd < 0) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    if (ftruncate(shm->fd, (off_t)size) != 0) {
        bi_set_err(out_err, errno);
        return false;
    }
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API bool bipc_shm_get_size(const bipc_shm_t *shm, size_t *out_size, int *out_err) {
    if (!shm || shm->fd < 0 || !out_size) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    struct stat sb;
    if (fstat(shm->fd, &sb) != 0) {
        bi_set_err(out_err, errno);
        return false;
    }
    *out_size = (size_t)sb.st_size;
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API void bipc_shm_close(bipc_shm_t *shm) {
    if (!shm) return;
    if (shm->fd >= 0) {
        close(shm->fd);
        shm->fd = -1;
    }
    free(shm->shm_name);
    shm->shm_name = NULL;
}

BIPC_API bool bipc_shm_remove(const char *name) {
    char *pname = bipc_priv_make_posix_ipc_name("/", name);
    if (!pname) return false;
    bool ok = (shm_unlink(pname) == 0);
    free(pname);
    return ok;
}

/* -------------------------------------------------------------------------
 * 2. file_mapping (bipc_file_mapping_t)
 * ------------------------------------------------------------------------- */
BIPC_API void bipc_file_mapping_init(bipc_file_mapping_t *fm) {
    if (!fm) return;
    fm->fd = -1;
    fm->file_path = NULL;
    fm->mode = BIPC_READ_ONLY;
}

BIPC_API bool bipc_file_mapping_open(
    bipc_file_mapping_t *fm,
    const char          *file_path,
    bipc_access_mode_t   access,
    int                 *out_err)
{
    if (!fm || !file_path) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    bipc_file_mapping_init(fm);

    int oflags = (access == BIPC_READ_WRITE) ? O_RDWR : O_RDONLY;
    int fd = open(file_path, oflags);
    if (fd < 0) {
        bi_set_err(out_err, errno);
        return false;
    }
    int fd_flags = fcntl(fd, F_GETFD);
    if (fd_flags >= 0) (void)fcntl(fd, F_SETFD, fd_flags | FD_CLOEXEC);

    size_t plen = strlen(file_path);
    char *cp = (char *)malloc(plen + 1u);
    if (!cp) {
        close(fd);
        bi_set_err(out_err, ENOMEM);
        return false;
    }
    memcpy(cp, file_path, plen + 1u);

    fm->fd = fd;
    fm->file_path = cp;
    fm->mode = access;
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API void bipc_file_mapping_close(bipc_file_mapping_t *fm) {
    if (!fm) return;
    if (fm->fd >= 0) {
        close(fm->fd);
        fm->fd = -1;
    }
    free(fm->file_path);
    fm->file_path = NULL;
}

BIPC_API bool bipc_file_mapping_remove(const char *file_path) {
    if (!file_path) return false;
    return unlink(file_path) == 0;
}

/* -------------------------------------------------------------------------
 * 3. mapped_region & anonymous_shared_memory (bipc_mapped_region_t)
 * ------------------------------------------------------------------------- */
BIPC_API void bipc_mapped_region_init(bipc_mapped_region_t *reg) {
    if (!reg) return;
    reg->base_map = NULL;
    reg->mapped_len = 0;
    reg->user_addr = NULL;
    reg->user_size = 0;
    reg->mode = BIPC_READ_ONLY;
}

static bool bi_map_fd(
    bipc_mapped_region_t *reg,
    int                   fd,
    bipc_access_mode_t    access,
    size_t                offset,
    size_t                size,
    int                  *out_err)
{
    if (!reg || fd < 0) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    bipc_mapped_region_init(reg);

    if (size == 0) {
        struct stat sb;
        if (fstat(fd, &sb) != 0) {
            bi_set_err(out_err, errno);
            return false;
        }
        if ((size_t)sb.st_size <= offset) {
            bi_set_err(out_err, EINVAL);
            return false;
        }
        size = (size_t)sb.st_size - offset;
    }

    size_t page = bipc_get_page_size();
    size_t page_off = offset % page;
    off_t  aligned_off = (off_t)(offset - page_off);
    size_t total_len = size + page_off;

    int prot = PROT_READ;
    int mflags = MAP_SHARED;
    if (access == BIPC_READ_WRITE) {
        prot |= PROT_WRITE;
        mflags = MAP_SHARED;
    } else if (access == BIPC_COPY_ON_WRITE) {
        prot |= PROT_WRITE;
        mflags = MAP_PRIVATE;
    }

    void *base = mmap(NULL, total_len, prot, mflags, fd, aligned_off);
    if (base == MAP_FAILED) {
        bi_set_err(out_err, errno);
        return false;
    }

    reg->base_map = base;
    reg->mapped_len = total_len;
    reg->user_addr = (char *)base + page_off;
    reg->user_size = size;
    reg->mode = access;
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API bool bipc_mapped_region_from_shm(
    bipc_mapped_region_t *reg,
    const bipc_shm_t     *shm,
    bipc_access_mode_t    access,
    size_t                offset,
    size_t                size,
    int                  *out_err)
{
    if (!shm) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    return bi_map_fd(reg, shm->fd, access, offset, size, out_err);
}

BIPC_API bool bipc_mapped_region_from_file(
    bipc_mapped_region_t      *reg,
    const bipc_file_mapping_t *fm,
    bipc_access_mode_t         access,
    size_t                     offset,
    size_t                     size,
    int                       *out_err)
{
    if (!fm) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    return bi_map_fd(reg, fm->fd, access, offset, size, out_err);
}

BIPC_API bool bipc_anonymous_shared_memory(bipc_mapped_region_t *reg, size_t size, int *out_err) {
    if (!reg || size == 0) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    bipc_mapped_region_init(reg);

    void *base = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) {
        bi_set_err(out_err, errno);
        return false;
    }
    reg->base_map = base;
    reg->mapped_len = size;
    reg->user_addr = base;
    reg->user_size = size;
    reg->mode = BIPC_READ_WRITE;
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API void *bipc_mapped_region_addr(const bipc_mapped_region_t *reg) {
    return reg ? reg->user_addr : NULL;
}

BIPC_API size_t bipc_mapped_region_size(const bipc_mapped_region_t *reg) {
    return reg ? reg->user_size : 0;
}

BIPC_API bool bipc_mapped_region_flush(
    bipc_mapped_region_t *reg,
    size_t                offset,
    size_t                num_bytes,
    bool                  async,
    int                  *out_err)
{
    if (!reg || !reg->base_map || offset > reg->user_size) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    if (num_bytes == 0 || offset + num_bytes > reg->user_size) {
        num_bytes = reg->user_size - offset;
    }
    if (num_bytes == 0) {
        bi_set_err(out_err, 0);
        return true;
    }

    size_t page = bipc_get_page_size();
    uintptr_t raw_addr = (uintptr_t)reg->user_addr + offset;
    uintptr_t aligned  = raw_addr & ~(uintptr_t)(page - 1u);
    size_t    adj_len  = num_bytes + (size_t)(raw_addr - aligned);

    if (msync((void *)aligned, adj_len, async ? MS_ASYNC : MS_SYNC) != 0) {
        bi_set_err(out_err, errno);
        return false;
    }
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API void bipc_mapped_region_unmap(bipc_mapped_region_t *reg) {
    if (!reg) return;
    if (reg->base_map && reg->mapped_len > 0) {
        (void)munmap(reg->base_map, reg->mapped_len);
    }
    bipc_mapped_region_init(reg);
}

/* -------------------------------------------------------------------------
 * Race-Free OPEN_OR_CREATE Shared Block Helper (used by named sync, managed, mq)
 * ------------------------------------------------------------------------- */
BIPC_INTERNAL bool bipc_priv_open_or_create_shm_block(
    bipc_shm_t           *shm,
    bipc_mapped_region_t *reg,
    bipc_open_mode_t      mode,
    const char           *prefix,
    const char           *name,
    size_t                create_size,
    bool                 *out_created,
    int                  *out_err)
{
    if (out_created) *out_created = false;
    bipc_shm_init(shm);
    bipc_mapped_region_init(reg);

    char *pname = bipc_priv_make_posix_ipc_name(prefix, name);
    if (!pname) {
        bi_set_err(out_err, EINVAL);
        return false;
    }

    bool created = false;
    int fd = -1;

    if (mode == BIPC_CREATE_ONLY || mode == BIPC_OPEN_OR_CREATE) {
        fd = shm_open(pname, O_RDWR | O_CREAT | O_EXCL, 0666);
        if (fd >= 0) {
            created = true;
            if (ftruncate(fd, (off_t)create_size) != 0) {
                int e = errno;
                close(fd);
                (void)shm_unlink(pname);
                free(pname);
                bi_set_err(out_err, e);
                return false;
            }
        } else if (mode == BIPC_CREATE_ONLY || errno != EEXIST) {
            int e = errno;
            free(pname);
            bi_set_err(out_err, e);
            return false;
        }
    }

    if (fd < 0) {
        /* OPEN_ONLY or OPEN_OR_CREATE after losing O_EXCL race */
        fd = shm_open(pname, O_RDWR, 0666);
        if (fd < 0) {
            int e = errno;
            free(pname);
            bi_set_err(out_err, e);
            return false;
        }
        /* Wait briefly if winner hasn't completed ftruncate yet */
        struct stat sb;
        for (int tries = 0; tries < 5000; ++tries) {
            if (fstat(fd, &sb) == 0 && sb.st_size > 0) break;
            bi_sleep_us(200);
        }
    }

    int fd_flags = fcntl(fd, F_GETFD);
    if (fd_flags >= 0) (void)fcntl(fd, F_SETFD, fd_flags | FD_CLOEXEC);

    shm->fd = fd;
    shm->shm_name = pname;
    shm->mode = BIPC_READ_WRITE;

    if (!bipc_mapped_region_from_shm(reg, shm, BIPC_READ_WRITE, 0, created ? create_size : 0, out_err)) {
        if (created) (void)shm_unlink(pname);
        bipc_shm_close(shm);
        return false;
    }

    if (out_created) *out_created = created;
    bi_set_err(out_err, 0);
    return true;
}

BIPC_INTERNAL bool bipc_priv_wait_for_init(const uint32_t *init_state, int *out_err) {
    for (int tries = 0; tries < 25000; ++tries) {
        uint32_t st = bi_atomic_load_u32(init_state);
        if (st == BIPC_PRIV_INIT_DONE) {
            bi_set_err(out_err, 0);
            return true;
        }
        if (st == BIPC_PRIV_INIT_FAILED) {
            bi_set_err(out_err, EIO);
            return false;
        }
        bi_sleep_us(200);
    }
    bi_set_err(out_err, ETIMEDOUT);
    return false;
}
/* --- End bipc_shm.c --- */

/* --- Begin bipc_sync.c --- */
/*
 * bipc_sync.c - Anonymous & named process-shared synchronization + file_lock
 *
 * Mirrors Boost.Interprocess:
 *   - interprocess_mutex, interprocess_recursive_mutex, interprocess_condition,
 *     interprocess_semaphore, interprocess_sharable_mutex
 *   - named_mutex, named_condition, named_sharable_mutex, named_semaphore
 *   - file_lock
 */


/* -------------------------------------------------------------------------
 * 1. Anonymous Process-Shared Mutex & Recursive Mutex
 * ------------------------------------------------------------------------- */
static bool bi_init_pthread_mtx(pthread_mutex_t *mtx, bool recursive, int *out_err) {
    pthread_mutexattr_t attr;
    int rc = pthread_mutexattr_init(&attr);
    if (rc != 0) {
        bi_set_err(out_err, rc);
        return false;
    }
    rc = pthread_mutexattr_setpshared(&attr, PTHREAD_PROCESS_SHARED);
    if (rc == 0 && recursive) {
        rc = pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    }
#if defined(PTHREAD_MUTEX_ROBUST)
    if (rc == 0) {
        (void)pthread_mutexattr_setrobust(&attr, PTHREAD_MUTEX_ROBUST);
    }
#endif
    if (rc == 0) {
        rc = pthread_mutex_init(mtx, &attr);
    }
    pthread_mutexattr_destroy(&attr);
    bi_set_err(out_err, rc);
    return rc == 0;
}

static bool bi_lock_pthread_mtx(pthread_mutex_t *mtx, int *out_err) {
    int rc = pthread_mutex_lock(mtx);
#if defined(EOWNERDEAD)
    if (rc == EOWNERDEAD) {
        (void)pthread_mutex_consistent(mtx);
        rc = 0;
    }
#endif
    bi_set_err(out_err, rc);
    return rc == 0;
}

static bool bi_trylock_pthread_mtx(pthread_mutex_t *mtx, bool *out_locked, int *out_err) {
    if (out_locked) *out_locked = false;
    int rc = pthread_mutex_trylock(mtx);
#if defined(EOWNERDEAD)
    if (rc == EOWNERDEAD) {
        (void)pthread_mutex_consistent(mtx);
        rc = 0;
    }
#endif
    if (rc == 0) {
        if (out_locked) *out_locked = true;
        bi_set_err(out_err, 0);
        return true;
    }
    if (rc == EBUSY) {
        bi_set_err(out_err, 0);
        return true;
    }
    bi_set_err(out_err, rc);
    return false;
}

static bool bi_timedlock_pthread_mtx(pthread_mutex_t *mtx, uint64_t timeout_ms, bool *out_locked, int *out_err) {
    if (out_locked) *out_locked = false;
    struct timespec ts;
    bi_realtime_deadline(timeout_ms, &ts);
    int rc = pthread_mutex_timedlock(mtx, &ts);
#if defined(EOWNERDEAD)
    if (rc == EOWNERDEAD) {
        (void)pthread_mutex_consistent(mtx);
        rc = 0;
    }
#endif
    if (rc == 0) {
        if (out_locked) *out_locked = true;
        bi_set_err(out_err, 0);
        return true;
    }
    if (rc == ETIMEDOUT) {
        bi_set_err(out_err, 0);
        return true;
    }
    bi_set_err(out_err, rc);
    return false;
}

BIPC_API bool bipc_mutex_init(bipc_mutex_t *m, int *out_err) {
    if (!m) { bi_set_err(out_err, EINVAL); return false; }
    return bi_init_pthread_mtx(&m->mtx, false, out_err);
}
BIPC_API void bipc_mutex_destroy(bipc_mutex_t *m) { if (m) pthread_mutex_destroy(&m->mtx); }
BIPC_API bool bipc_mutex_lock(bipc_mutex_t *m, int *out_err) {
    if (!m) { bi_set_err(out_err, EINVAL); return false; }
    return bi_lock_pthread_mtx(&m->mtx, out_err);
}
BIPC_API bool bipc_mutex_try_lock(bipc_mutex_t *m, bool *out_locked, int *out_err) {
    if (!m) { bi_set_err(out_err, EINVAL); return false; }
    return bi_trylock_pthread_mtx(&m->mtx, out_locked, out_err);
}
BIPC_API bool bipc_mutex_timed_lock(bipc_mutex_t *m, uint64_t timeout_ms, bool *out_locked, int *out_err) {
    if (!m) { bi_set_err(out_err, EINVAL); return false; }
    return bi_timedlock_pthread_mtx(&m->mtx, timeout_ms, out_locked, out_err);
}
BIPC_API bool bipc_mutex_unlock(bipc_mutex_t *m, int *out_err) {
    if (!m) { bi_set_err(out_err, EINVAL); return false; }
    int rc = pthread_mutex_unlock(&m->mtx);
    bi_set_err(out_err, rc);
    return rc == 0;
}

BIPC_API bool bipc_recursive_mutex_init(bipc_recursive_mutex_t *m, int *out_err) {
    if (!m) { bi_set_err(out_err, EINVAL); return false; }
    return bi_init_pthread_mtx(&m->mtx, true, out_err);
}
BIPC_API void bipc_recursive_mutex_destroy(bipc_recursive_mutex_t *m) { if (m) pthread_mutex_destroy(&m->mtx); }
BIPC_API bool bipc_recursive_mutex_lock(bipc_recursive_mutex_t *m, int *out_err) {
    if (!m) { bi_set_err(out_err, EINVAL); return false; }
    return bi_lock_pthread_mtx(&m->mtx, out_err);
}
BIPC_API bool bipc_recursive_mutex_try_lock(bipc_recursive_mutex_t *m, bool *out_locked, int *out_err) {
    if (!m) { bi_set_err(out_err, EINVAL); return false; }
    return bi_trylock_pthread_mtx(&m->mtx, out_locked, out_err);
}
BIPC_API bool bipc_recursive_mutex_timed_lock(bipc_recursive_mutex_t *m, uint64_t timeout_ms, bool *out_locked, int *out_err) {
    if (!m) { bi_set_err(out_err, EINVAL); return false; }
    return bi_timedlock_pthread_mtx(&m->mtx, timeout_ms, out_locked, out_err);
}
BIPC_API bool bipc_recursive_mutex_unlock(bipc_recursive_mutex_t *m, int *out_err) {
    if (!m) { bi_set_err(out_err, EINVAL); return false; }
    int rc = pthread_mutex_unlock(&m->mtx);
    bi_set_err(out_err, rc);
    return rc == 0;
}

/* -------------------------------------------------------------------------
 * 2. Anonymous Process-Shared Condition Variable
 * ------------------------------------------------------------------------- */
BIPC_API bool bipc_cond_init(bipc_cond_t *c, int *out_err) {
    if (!c) { bi_set_err(out_err, EINVAL); return false; }
    pthread_condattr_t attr;
    int rc = pthread_condattr_init(&attr);
    if (rc != 0) { bi_set_err(out_err, rc); return false; }
    rc = pthread_condattr_setpshared(&attr, PTHREAD_PROCESS_SHARED);
    if (rc == 0) rc = pthread_cond_init(&c->cond, &attr);
    pthread_condattr_destroy(&attr);
    bi_set_err(out_err, rc);
    return rc == 0;
}

BIPC_API void bipc_cond_destroy(bipc_cond_t *c) {
    if (c) pthread_cond_destroy(&c->cond);
}

BIPC_API bool bipc_cond_notify_one(bipc_cond_t *c, int *out_err) {
    if (!c) { bi_set_err(out_err, EINVAL); return false; }
    int rc = pthread_cond_signal(&c->cond);
    bi_set_err(out_err, rc);
    return rc == 0;
}

BIPC_API bool bipc_cond_notify_all(bipc_cond_t *c, int *out_err) {
    if (!c) { bi_set_err(out_err, EINVAL); return false; }
    int rc = pthread_cond_broadcast(&c->cond);
    bi_set_err(out_err, rc);
    return rc == 0;
}

BIPC_API bool bipc_cond_wait(bipc_cond_t *c, bipc_mutex_t *m, int *out_err) {
    if (!c || !m) { bi_set_err(out_err, EINVAL); return false; }
    int rc = pthread_cond_wait(&c->cond, &m->mtx);
#if defined(EOWNERDEAD)
    if (rc == EOWNERDEAD) {
        (void)pthread_mutex_consistent(&m->mtx);
        rc = 0;
    }
#endif
    bi_set_err(out_err, rc);
    return rc == 0;
}

BIPC_API bool bipc_cond_timed_wait(
    bipc_cond_t  *c,
    bipc_mutex_t *m,
    uint64_t      timeout_ms,
    bool         *out_notified,
    int          *out_err)
{
    if (out_notified) *out_notified = false;
    if (!c || !m) { bi_set_err(out_err, EINVAL); return false; }
    struct timespec ts;
    bi_realtime_deadline(timeout_ms, &ts);
    int rc = pthread_cond_timedwait(&c->cond, &m->mtx, &ts);
#if defined(EOWNERDEAD)
    if (rc == EOWNERDEAD) {
        (void)pthread_mutex_consistent(&m->mtx);
        rc = 0;
    }
#endif
    if (rc == 0) {
        if (out_notified) *out_notified = true;
        bi_set_err(out_err, 0);
        return true;
    }
    if (rc == ETIMEDOUT) {
        bi_set_err(out_err, 0);
        return true;
    }
    bi_set_err(out_err, rc);
    return false;
}

/* -------------------------------------------------------------------------
 * 3. Anonymous Process-Shared Semaphore
 * ------------------------------------------------------------------------- */
BIPC_API bool bipc_sem_init(bipc_sem_t *s, unsigned int initial_count, int *out_err) {
    if (!s) { bi_set_err(out_err, EINVAL); return false; }
    if (sem_init(&s->sem, 1, initial_count) != 0) {
        bi_set_err(out_err, errno);
        return false;
    }
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API void bipc_sem_destroy(bipc_sem_t *s) {
    if (s) (void)sem_destroy(&s->sem);
}

static bool bi_sem_post_raw(sem_t *sem, int *out_err) {
    if (sem_post(sem) != 0) {
        bi_set_err(out_err, errno);
        return false;
    }
    bi_set_err(out_err, 0);
    return true;
}

static bool bi_sem_wait_raw(sem_t *sem, int *out_err) {
    while (sem_wait(sem) != 0) {
        if (errno == EINTR) continue;
        bi_set_err(out_err, errno);
        return false;
    }
    bi_set_err(out_err, 0);
    return true;
}

static bool bi_sem_trywait_raw(sem_t *sem, bool *out_acquired, int *out_err) {
    if (out_acquired) *out_acquired = false;
    while (sem_trywait(sem) != 0) {
        if (errno == EINTR) continue;
        if (errno == EAGAIN) {
            bi_set_err(out_err, 0);
            return true;
        }
        bi_set_err(out_err, errno);
        return false;
    }
    if (out_acquired) *out_acquired = true;
    bi_set_err(out_err, 0);
    return true;
}

static bool bi_sem_timedwait_raw(sem_t *sem, uint64_t timeout_ms, bool *out_acquired, int *out_err) {
    if (out_acquired) *out_acquired = false;
    struct timespec ts;
    bi_realtime_deadline(timeout_ms, &ts);
    while (sem_timedwait(sem, &ts) != 0) {
        if (errno == EINTR) continue;
        if (errno == ETIMEDOUT) {
            bi_set_err(out_err, 0);
            return true;
        }
        bi_set_err(out_err, errno);
        return false;
    }
    if (out_acquired) *out_acquired = true;
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API bool bipc_sem_post(bipc_sem_t *s, int *out_err) {
    if (!s) { bi_set_err(out_err, EINVAL); return false; }
    return bi_sem_post_raw(&s->sem, out_err);
}
BIPC_API bool bipc_sem_wait(bipc_sem_t *s, int *out_err) {
    if (!s) { bi_set_err(out_err, EINVAL); return false; }
    return bi_sem_wait_raw(&s->sem, out_err);
}
BIPC_API bool bipc_sem_try_wait(bipc_sem_t *s, bool *out_acquired, int *out_err) {
    if (!s) { bi_set_err(out_err, EINVAL); return false; }
    return bi_sem_trywait_raw(&s->sem, out_acquired, out_err);
}
BIPC_API bool bipc_sem_timed_wait(bipc_sem_t *s, uint64_t timeout_ms, bool *out_acquired, int *out_err) {
    if (!s) { bi_set_err(out_err, EINVAL); return false; }
    return bi_sem_timedwait_raw(&s->sem, timeout_ms, out_acquired, out_err);
}

/* -------------------------------------------------------------------------
 * 4. Anonymous Process-Shared Sharable Mutex (Reader-Writer Lock)
 * ------------------------------------------------------------------------- */
BIPC_API bool bipc_sharable_mutex_init(bipc_sharable_mutex_t *rw, int *out_err) {
    if (!rw) { bi_set_err(out_err, EINVAL); return false; }
    pthread_rwlockattr_t attr;
    int rc = pthread_rwlockattr_init(&attr);
    if (rc != 0) { bi_set_err(out_err, rc); return false; }
    rc = pthread_rwlockattr_setpshared(&attr, PTHREAD_PROCESS_SHARED);
    if (rc == 0) rc = pthread_rwlock_init(&rw->rwlock, &attr);
    pthread_rwlockattr_destroy(&attr);
    bi_set_err(out_err, rc);
    return rc == 0;
}

BIPC_API void bipc_sharable_mutex_destroy(bipc_sharable_mutex_t *rw) {
    if (rw) pthread_rwlock_destroy(&rw->rwlock);
}

BIPC_API bool bipc_sharable_mutex_lock(bipc_sharable_mutex_t *rw, int *out_err) {
    if (!rw) { bi_set_err(out_err, EINVAL); return false; }
    int rc = pthread_rwlock_wrlock(&rw->rwlock);
    bi_set_err(out_err, rc);
    return rc == 0;
}

BIPC_API bool bipc_sharable_mutex_try_lock(bipc_sharable_mutex_t *rw, bool *out_locked, int *out_err) {
    if (out_locked) *out_locked = false;
    if (!rw) { bi_set_err(out_err, EINVAL); return false; }
    int rc = pthread_rwlock_trywrlock(&rw->rwlock);
    if (rc == 0) { if (out_locked) *out_locked = true; bi_set_err(out_err, 0); return true; }
    if (rc == EBUSY) { bi_set_err(out_err, 0); return true; }
    bi_set_err(out_err, rc);
    return false;
}

BIPC_API bool bipc_sharable_mutex_timed_lock(bipc_sharable_mutex_t *rw, uint64_t timeout_ms, bool *out_locked, int *out_err) {
    if (out_locked) *out_locked = false;
    if (!rw) { bi_set_err(out_err, EINVAL); return false; }
    struct timespec ts;
    bi_realtime_deadline(timeout_ms, &ts);
    int rc = pthread_rwlock_timedwrlock(&rw->rwlock, &ts);
    if (rc == 0) { if (out_locked) *out_locked = true; bi_set_err(out_err, 0); return true; }
    if (rc == ETIMEDOUT) { bi_set_err(out_err, 0); return true; }
    bi_set_err(out_err, rc);
    return false;
}

BIPC_API bool bipc_sharable_mutex_unlock(bipc_sharable_mutex_t *rw, int *out_err) {
    if (!rw) { bi_set_err(out_err, EINVAL); return false; }
    int rc = pthread_rwlock_unlock(&rw->rwlock);
    bi_set_err(out_err, rc);
    return rc == 0;
}

BIPC_API bool bipc_sharable_mutex_lock_sharable(bipc_sharable_mutex_t *rw, int *out_err) {
    if (!rw) { bi_set_err(out_err, EINVAL); return false; }
    int rc = pthread_rwlock_rdlock(&rw->rwlock);
    bi_set_err(out_err, rc);
    return rc == 0;
}

BIPC_API bool bipc_sharable_mutex_try_lock_sharable(bipc_sharable_mutex_t *rw, bool *out_locked, int *out_err) {
    if (out_locked) *out_locked = false;
    if (!rw) { bi_set_err(out_err, EINVAL); return false; }
    int rc = pthread_rwlock_tryrdlock(&rw->rwlock);
    if (rc == 0) { if (out_locked) *out_locked = true; bi_set_err(out_err, 0); return true; }
    if (rc == EBUSY) { bi_set_err(out_err, 0); return true; }
    bi_set_err(out_err, rc);
    return false;
}

BIPC_API bool bipc_sharable_mutex_timed_lock_sharable(bipc_sharable_mutex_t *rw, uint64_t timeout_ms, bool *out_locked, int *out_err) {
    if (out_locked) *out_locked = false;
    if (!rw) { bi_set_err(out_err, EINVAL); return false; }
    struct timespec ts;
    bi_realtime_deadline(timeout_ms, &ts);
    int rc = pthread_rwlock_timedrdlock(&rw->rwlock, &ts);
    if (rc == 0) { if (out_locked) *out_locked = true; bi_set_err(out_err, 0); return true; }
    if (rc == ETIMEDOUT) { bi_set_err(out_err, 0); return true; }
    bi_set_err(out_err, rc);
    return false;
}

BIPC_API bool bipc_sharable_mutex_unlock_sharable(bipc_sharable_mutex_t *rw, int *out_err) {
    return bipc_sharable_mutex_unlock(rw, out_err);
}

/* -------------------------------------------------------------------------
 * 5. Named OS-Wide Synchronization Primitives (SHM-backed & POSIX sem_open)
 * ------------------------------------------------------------------------- */
#define BIPC_PRIV_PFX_NMTX  "/bipc_nmtx_"
#define BIPC_PRIV_PFX_NCOND "/bipc_ncnd_"
#define BIPC_PRIV_PFX_NRW   "/bipc_nrwl_"

typedef struct bi_nmtx_blk {
    uint32_t     init_state;
    uint32_t     pad;
    bipc_mutex_t mtx;
} bi_nmtx_blk_t;

typedef struct bi_ncond_blk {
    uint32_t    init_state;
    uint32_t    pad;
    bipc_cond_t cond;
} bi_ncond_blk_t;

typedef struct bi_nrw_blk {
    uint32_t              init_state;
    uint32_t              pad;
    bipc_sharable_mutex_t rw;
} bi_nrw_blk_t;

BIPC_API bool bipc_named_mutex_open(bipc_named_mutex_t *nm, bipc_open_mode_t mode, const char *name, int *out_err) {
    if (!nm || !name) { bi_set_err(out_err, EINVAL); return false; }
    bool created = false;
    if (!bipc_priv_open_or_create_shm_block(&nm->shm, &nm->reg, mode, BIPC_PRIV_PFX_NMTX, name,
                                     sizeof(bi_nmtx_blk_t), &created, out_err)) {
        return false;
    }
    bi_nmtx_blk_t *blk = (bi_nmtx_blk_t *)bipc_mapped_region_addr(&nm->reg);
    if (created) {
        if (!bipc_mutex_init(&blk->mtx, out_err)) {
            bi_atomic_store_u32(&blk->init_state, BIPC_PRIV_INIT_FAILED);
            (void)bipc_named_mutex_remove(name);
            bipc_named_mutex_close(nm);
            return false;
        }
        bi_atomic_store_u32(&blk->init_state, BIPC_PRIV_INIT_DONE);
        return true;
    }
    if (!bipc_priv_wait_for_init(&blk->init_state, out_err)) {
        bipc_named_mutex_close(nm);
        return false;
    }
    return true;
}

static bipc_mutex_t *bi_nmtx_ptr(bipc_named_mutex_t *nm) {
    if (!nm || !nm->reg.user_addr) return NULL;
    return &((bi_nmtx_blk_t *)nm->reg.user_addr)->mtx;
}

BIPC_API bool bipc_named_mutex_lock(bipc_named_mutex_t *nm, int *out_err) { return bipc_mutex_lock(bi_nmtx_ptr(nm), out_err); }
BIPC_API bool bipc_named_mutex_try_lock(bipc_named_mutex_t *nm, bool *out_locked, int *out_err) { return bipc_mutex_try_lock(bi_nmtx_ptr(nm), out_locked, out_err); }
BIPC_API bool bipc_named_mutex_timed_lock(bipc_named_mutex_t *nm, uint64_t timeout_ms, bool *out_locked, int *out_err) { return bipc_mutex_timed_lock(bi_nmtx_ptr(nm), timeout_ms, out_locked, out_err); }
BIPC_API bool bipc_named_mutex_unlock(bipc_named_mutex_t *nm, int *out_err) { return bipc_mutex_unlock(bi_nmtx_ptr(nm), out_err); }

BIPC_API void bipc_named_mutex_close(bipc_named_mutex_t *nm) {
    if (!nm) return;
    bipc_mapped_region_unmap(&nm->reg);
    bipc_shm_close(&nm->shm);
}

BIPC_API bool bipc_named_mutex_remove(const char *name) {
    char *pname = bipc_priv_make_posix_ipc_name(BIPC_PRIV_PFX_NMTX, name);
    if (!pname) return false;
    bool ok = (shm_unlink(pname) == 0);
    free(pname);
    return ok;
}

BIPC_API bool bipc_named_cond_open(bipc_named_cond_t *nc, bipc_open_mode_t mode, const char *name, int *out_err) {
    if (!nc || !name) { bi_set_err(out_err, EINVAL); return false; }
    bool created = false;
    if (!bipc_priv_open_or_create_shm_block(&nc->shm, &nc->reg, mode, BIPC_PRIV_PFX_NCOND, name,
                                     sizeof(bi_ncond_blk_t), &created, out_err)) {
        return false;
    }
    bi_ncond_blk_t *blk = (bi_ncond_blk_t *)bipc_mapped_region_addr(&nc->reg);
    if (created) {
        if (!bipc_cond_init(&blk->cond, out_err)) {
            bi_atomic_store_u32(&blk->init_state, BIPC_PRIV_INIT_FAILED);
            (void)bipc_named_cond_remove(name);
            bipc_named_cond_close(nc);
            return false;
        }
        bi_atomic_store_u32(&blk->init_state, BIPC_PRIV_INIT_DONE);
        return true;
    }
    if (!bipc_priv_wait_for_init(&blk->init_state, out_err)) {
        bipc_named_cond_close(nc);
        return false;
    }
    return true;
}

static bipc_cond_t *bi_ncond_ptr(bipc_named_cond_t *nc) {
    if (!nc || !nc->reg.user_addr) return NULL;
    return &((bi_ncond_blk_t *)nc->reg.user_addr)->cond;
}

BIPC_API bool bipc_named_cond_notify_one(bipc_named_cond_t *nc, int *out_err) { return bipc_cond_notify_one(bi_ncond_ptr(nc), out_err); }
BIPC_API bool bipc_named_cond_notify_all(bipc_named_cond_t *nc, int *out_err) { return bipc_cond_notify_all(bi_ncond_ptr(nc), out_err); }
BIPC_API bool bipc_named_cond_wait(bipc_named_cond_t *nc, bipc_named_mutex_t *nm, int *out_err) { return bipc_cond_wait(bi_ncond_ptr(nc), bi_nmtx_ptr(nm), out_err); }
BIPC_API bool bipc_named_cond_timed_wait(bipc_named_cond_t *nc, bipc_named_mutex_t *nm, uint64_t timeout_ms, bool *out_notified, int *out_err) {
    return bipc_cond_timed_wait(bi_ncond_ptr(nc), bi_nmtx_ptr(nm), timeout_ms, out_notified, out_err);
}
BIPC_API void bipc_named_cond_close(bipc_named_cond_t *nc) {
    if (!nc) return;
    bipc_mapped_region_unmap(&nc->reg);
    bipc_shm_close(&nc->shm);
}
BIPC_API bool bipc_named_cond_remove(const char *name) {
    char *pname = bipc_priv_make_posix_ipc_name(BIPC_PRIV_PFX_NCOND, name);
    if (!pname) return false;
    bool ok = (shm_unlink(pname) == 0);
    free(pname);
    return ok;
}

BIPC_API bool bipc_named_sharable_mutex_open(bipc_named_sharable_mutex_t *nrw, bipc_open_mode_t mode, const char *name, int *out_err) {
    if (!nrw || !name) { bi_set_err(out_err, EINVAL); return false; }
    bool created = false;
    if (!bipc_priv_open_or_create_shm_block(&nrw->shm, &nrw->reg, mode, BIPC_PRIV_PFX_NRW, name,
                                     sizeof(bi_nrw_blk_t), &created, out_err)) {
        return false;
    }
    bi_nrw_blk_t *blk = (bi_nrw_blk_t *)bipc_mapped_region_addr(&nrw->reg);
    if (created) {
        if (!bipc_sharable_mutex_init(&blk->rw, out_err)) {
            bi_atomic_store_u32(&blk->init_state, BIPC_PRIV_INIT_FAILED);
            (void)bipc_named_sharable_mutex_remove(name);
            bipc_named_sharable_mutex_close(nrw);
            return false;
        }
        bi_atomic_store_u32(&blk->init_state, BIPC_PRIV_INIT_DONE);
        return true;
    }
    if (!bipc_priv_wait_for_init(&blk->init_state, out_err)) {
        bipc_named_sharable_mutex_close(nrw);
        return false;
    }
    return true;
}

static bipc_sharable_mutex_t *bi_nrw_ptr(bipc_named_sharable_mutex_t *nrw) {
    if (!nrw || !nrw->reg.user_addr) return NULL;
    return &((bi_nrw_blk_t *)nrw->reg.user_addr)->rw;
}

BIPC_API bool bipc_named_sharable_mutex_lock(bipc_named_sharable_mutex_t *nrw, int *out_err) { return bipc_sharable_mutex_lock(bi_nrw_ptr(nrw), out_err); }
BIPC_API bool bipc_named_sharable_mutex_try_lock(bipc_named_sharable_mutex_t *nrw, bool *out_locked, int *out_err) { return bipc_sharable_mutex_try_lock(bi_nrw_ptr(nrw), out_locked, out_err); }
BIPC_API bool bipc_named_sharable_mutex_unlock(bipc_named_sharable_mutex_t *nrw, int *out_err) { return bipc_sharable_mutex_unlock(bi_nrw_ptr(nrw), out_err); }
BIPC_API bool bipc_named_sharable_mutex_lock_sharable(bipc_named_sharable_mutex_t *nrw, int *out_err) { return bipc_sharable_mutex_lock_sharable(bi_nrw_ptr(nrw), out_err); }
BIPC_API bool bipc_named_sharable_mutex_try_lock_sharable(bipc_named_sharable_mutex_t *nrw, bool *out_locked, int *out_err) { return bipc_sharable_mutex_try_lock_sharable(bi_nrw_ptr(nrw), out_locked, out_err); }
BIPC_API bool bipc_named_sharable_mutex_unlock_sharable(bipc_named_sharable_mutex_t *nrw, int *out_err) { return bipc_sharable_mutex_unlock_sharable(bi_nrw_ptr(nrw), out_err); }

BIPC_API void bipc_named_sharable_mutex_close(bipc_named_sharable_mutex_t *nrw) {
    if (!nrw) return;
    bipc_mapped_region_unmap(&nrw->reg);
    bipc_shm_close(&nrw->shm);
}
BIPC_API bool bipc_named_sharable_mutex_remove(const char *name) {
    char *pname = bipc_priv_make_posix_ipc_name(BIPC_PRIV_PFX_NRW, name);
    if (!pname) return false;
    bool ok = (shm_unlink(pname) == 0);
    free(pname);
    return ok;
}

/* POSIX named_semaphore */
BIPC_API bool bipc_named_sem_open(
    bipc_named_sem_t *ns,
    bipc_open_mode_t  mode,
    const char       *name,
    unsigned int      initial_count,
    int              *out_err)
{
    if (!ns || !name) { bi_set_err(out_err, EINVAL); return false; }
    ns->sem = SEM_FAILED;
    ns->sem_name = NULL;

    char *pname = bipc_priv_make_posix_ipc_name("/", name);
    if (!pname) { bi_set_err(out_err, EINVAL); return false; }

    sem_t *s = SEM_FAILED;
    if (mode == BIPC_OPEN_ONLY) {
        s = sem_open(pname, 0);
    } else if (mode == BIPC_CREATE_ONLY) {
        s = sem_open(pname, O_CREAT | O_EXCL, 0666, initial_count);
    } else {
        s = sem_open(pname, O_CREAT, 0666, initial_count);
    }

    if (s == SEM_FAILED) {
        int e = errno;
        free(pname);
        bi_set_err(out_err, e);
        return false;
    }
    ns->sem = s;
    ns->sem_name = pname;
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API bool bipc_named_sem_post(bipc_named_sem_t *ns, int *out_err) {
    if (!ns || ns->sem == SEM_FAILED || !ns->sem) { bi_set_err(out_err, EINVAL); return false; }
    return bi_sem_post_raw(ns->sem, out_err);
}
BIPC_API bool bipc_named_sem_wait(bipc_named_sem_t *ns, int *out_err) {
    if (!ns || ns->sem == SEM_FAILED || !ns->sem) { bi_set_err(out_err, EINVAL); return false; }
    return bi_sem_wait_raw(ns->sem, out_err);
}
BIPC_API bool bipc_named_sem_try_wait(bipc_named_sem_t *ns, bool *out_acquired, int *out_err) {
    if (!ns || ns->sem == SEM_FAILED || !ns->sem) { bi_set_err(out_err, EINVAL); return false; }
    return bi_sem_trywait_raw(ns->sem, out_acquired, out_err);
}
BIPC_API bool bipc_named_sem_timed_wait(bipc_named_sem_t *ns, uint64_t timeout_ms, bool *out_acquired, int *out_err) {
    if (!ns || ns->sem == SEM_FAILED || !ns->sem) { bi_set_err(out_err, EINVAL); return false; }
    return bi_sem_timedwait_raw(ns->sem, timeout_ms, out_acquired, out_err);
}
BIPC_API void bipc_named_sem_close(bipc_named_sem_t *ns) {
    if (!ns) return;
    if (ns->sem && ns->sem != SEM_FAILED) {
        (void)sem_close(ns->sem);
    }
    ns->sem = SEM_FAILED;
    free(ns->sem_name);
    ns->sem_name = NULL;
}
BIPC_API bool bipc_named_sem_remove(const char *name) {
    char *pname = bipc_priv_make_posix_ipc_name("/", name);
    if (!pname) return false;
    bool ok = (sem_unlink(pname) == 0);
    free(pname);
    return ok;
}

/* -------------------------------------------------------------------------
 * 6. Advisory File Lock (boost::interprocess::file_lock)
 * ------------------------------------------------------------------------- */
BIPC_API bool bipc_file_lock_open(bipc_file_lock_t *fl, const char *file_path, int *out_err) {
    if (!fl || !file_path) { bi_set_err(out_err, EINVAL); return false; }
    fl->fd = -1;
    int fd = open(file_path, O_RDWR);
    if (fd < 0) {
        bi_set_err(out_err, errno);
        return false;
    }
    int flags = fcntl(fd, F_GETFD);
    if (flags >= 0) (void)fcntl(fd, F_SETFD, flags | FD_CLOEXEC);
    fl->fd = fd;
    bi_set_err(out_err, 0);
    return true;
}

static bool bi_fcntl_lock(int fd, short l_type, bool blocking, bool *out_locked, int *out_err) {
    if (out_locked) *out_locked = false;
    if (fd < 0) { bi_set_err(out_err, EINVAL); return false; }

    struct flock lk;
    memset(&lk, 0, sizeof(lk));
    lk.l_type   = l_type;
    lk.l_whence = SEEK_SET;
    lk.l_start  = 0;
    lk.l_len    = 0; /* Entire file */

    int cmd = blocking ? F_SETLKW : F_SETLK;
    while (fcntl(fd, cmd, &lk) != 0) {
        if (errno == EINTR && blocking) continue;
        if (!blocking && (errno == EACCES || errno == EAGAIN)) {
            bi_set_err(out_err, 0);
            return true;
        }
        bi_set_err(out_err, errno);
        return false;
    }
    if (out_locked) *out_locked = true;
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API bool bipc_file_lock_lock(bipc_file_lock_t *fl, int *out_err) {
    return fl ? bi_fcntl_lock(fl->fd, F_WRLCK, true, NULL, out_err) : (bi_set_err(out_err, EINVAL), false);
}
BIPC_API bool bipc_file_lock_try_lock(bipc_file_lock_t *fl, bool *out_locked, int *out_err) {
    return fl ? bi_fcntl_lock(fl->fd, F_WRLCK, false, out_locked, out_err) : (bi_set_err(out_err, EINVAL), false);
}
BIPC_API bool bipc_file_lock_timed_lock(bipc_file_lock_t *fl, uint64_t timeout_ms, bool *out_locked, int *out_err) {
    if (out_locked) *out_locked = false;
    if (!fl || fl->fd < 0) { bi_set_err(out_err, EINVAL); return false; }

    struct timespec start, now;
    clock_gettime(CLOCK_MONOTONIC, &start);
    uint64_t start_ms = (uint64_t)start.tv_sec * 1000ULL + (uint64_t)(start.tv_nsec / 1000000L);
    long sleep_us = 500;

    for (;;) {
        bool got = false;
        if (!bipc_file_lock_try_lock(fl, &got, out_err)) return false;
        if (got) {
            if (out_locked) *out_locked = true;
            return true;
        }
        clock_gettime(CLOCK_MONOTONIC, &now);
        uint64_t now_ms = (uint64_t)now.tv_sec * 1000ULL + (uint64_t)(now.tv_nsec / 1000000L);
        if (now_ms - start_ms >= timeout_ms) return true;
        bi_sleep_us(sleep_us);
        if (sleep_us < 10000) sleep_us *= 2;
    }
}
BIPC_API bool bipc_file_lock_lock_sharable(bipc_file_lock_t *fl, int *out_err) {
    return fl ? bi_fcntl_lock(fl->fd, F_RDLCK, true, NULL, out_err) : (bi_set_err(out_err, EINVAL), false);
}
BIPC_API bool bipc_file_lock_try_lock_sharable(bipc_file_lock_t *fl, bool *out_locked, int *out_err) {
    return fl ? bi_fcntl_lock(fl->fd, F_RDLCK, false, out_locked, out_err) : (bi_set_err(out_err, EINVAL), false);
}
BIPC_API bool bipc_file_lock_unlock(bipc_file_lock_t *fl, int *out_err) {
    return fl ? bi_fcntl_lock(fl->fd, F_UNLCK, false, NULL, out_err) : (bi_set_err(out_err, EINVAL), false);
}
BIPC_API void bipc_file_lock_close(bipc_file_lock_t *fl) {
    if (fl && fl->fd >= 0) {
        close(fl->fd);
        fl->fd = -1;
    }
}
/* --- End bipc_sync.c --- */

/* --- Begin bipc_managed.c --- */
/*
 * bipc_managed.c - Managed shared memory & managed mapped files
 *
 * Mirrors Boost.Interprocess:
 *   - boost/interprocess/managed_shared_memory.hpp
 *   - boost/interprocess/managed_mapped_file.hpp
 *   - Best-fit offset-based coalescing segment allocator + named object directory
 */


#define BIPC_PRIV_SEG_MAGIC   0x4249504353454731ULL /* "BIPCSEG1" */
#define BIPC_PRIV_BLK_MAGIC   0x424C4B21u           /* "BLK!"     */
#define BIPC_PRIV_ALIGN       16u
#define BIPC_PRIV_MIN_SEG_SZ  4096u

static inline size_t bi_align16(size_t n) {
    return (n + (BIPC_PRIV_ALIGN - 1u)) & ~(size_t)(BIPC_PRIV_ALIGN - 1u);
}

typedef struct bi_seg_hdr {
    uint64_t     magic;
    uint32_t     init_state;
    uint32_t     reserved;
    size_t       total_size;
    size_t       first_block_off;
    size_t       last_block_off;
    size_t       named_head_off;
    size_t       num_named;
    size_t       active_allocs;
    bipc_mutex_t lock;
} bi_seg_hdr_t;

typedef struct bi_blk_hdr {
    size_t   total_bytes;
    size_t   prev_off;
    uint32_t is_free;
    uint32_t magic;
    size_t   pad_align;
} bi_blk_hdr_t;

typedef struct bi_named_rec {
    size_t next_off;
    size_t name_off;
    size_t data_off;
    size_t elem_size;
    size_t count;
} bi_named_rec_t;

#define BIPC_PRIV_SEG_HDR_SIZE bi_align16(sizeof(bi_seg_hdr_t))
#define BIPC_PRIV_BLK_HDR_SIZE bi_align16(sizeof(bi_blk_hdr_t))
#define BIPC_PRIV_MIN_SPLIT    (BIPC_PRIV_BLK_HDR_SIZE + BIPC_PRIV_ALIGN)

static inline bi_seg_hdr_t *bi_seg_hdr(const bipc_managed_segment_t *seg) {
    if (!seg || !seg->region.user_addr) return NULL;
    return (bi_seg_hdr_t *)seg->region.user_addr;
}

static inline void *bi_off_to_ptr(bi_seg_hdr_t *hdr, size_t off) {
    return (off == 0) ? NULL : (void *)((char *)hdr + off);
}

static inline bi_blk_hdr_t *bi_blk_at(bi_seg_hdr_t *hdr, size_t off) {
    return (bi_blk_hdr_t *)((char *)hdr + off);
}

/* -------------------------------------------------------------------------
 * Internal Offset-Based Best-Fit Coalescing Heap (caller holds hdr->lock)
 * ------------------------------------------------------------------------- */
static size_t bi_raw_alloc_locked(bi_seg_hdr_t *hdr, size_t payload_bytes) {
    if (payload_bytes == 0) payload_bytes = 1u;
    size_t aligned_payload = bi_align16(payload_bytes);
    if (aligned_payload > SIZE_MAX - BIPC_PRIV_BLK_HDR_SIZE) return 0;
    size_t need = BIPC_PRIV_BLK_HDR_SIZE + aligned_payload;

    size_t best_off = 0;
    size_t best_sz  = SIZE_MAX;

    size_t off = hdr->first_block_off;
    while (off >= hdr->first_block_off && off + BIPC_PRIV_BLK_HDR_SIZE <= hdr->total_size) {
        bi_blk_hdr_t *blk = bi_blk_at(hdr, off);
        if (blk->magic != BIPC_PRIV_BLK_MAGIC || blk->total_bytes < BIPC_PRIV_BLK_HDR_SIZE) {
            return 0; /* Corrupted heap */
        }
        if (blk->is_free && blk->total_bytes >= need) {
            if (blk->total_bytes < best_sz) {
                best_sz = blk->total_bytes;
                best_off = off;
                if (best_sz == need) break; /* Exact fit! */
            }
        }
        off += blk->total_bytes;
    }

    if (best_off == 0) return 0;

    bi_blk_hdr_t *chosen = bi_blk_at(hdr, best_off);
    if (chosen->total_bytes >= need + BIPC_PRIV_MIN_SPLIT) {
        size_t rem_off = best_off + need;
        size_t rem_sz  = chosen->total_bytes - need;

        bi_blk_hdr_t *rem = bi_blk_at(hdr, rem_off);
        rem->total_bytes = rem_sz;
        rem->prev_off    = best_off;
        rem->is_free     = 1u;
        rem->magic       = BIPC_PRIV_BLK_MAGIC;
        rem->pad_align   = 0;

        chosen->total_bytes = need;

        size_t after_off = rem_off + rem_sz;
        if (after_off + BIPC_PRIV_BLK_HDR_SIZE <= hdr->total_size) {
            bi_blk_at(hdr, after_off)->prev_off = rem_off;
        } else {
            hdr->last_block_off = rem_off;
        }
    }

    chosen->is_free = 0;
    return best_off + BIPC_PRIV_BLK_HDR_SIZE;
}

static bool bi_raw_free_locked(bi_seg_hdr_t *hdr, size_t payload_off) {
    if (payload_off < hdr->first_block_off + BIPC_PRIV_BLK_HDR_SIZE ||
        payload_off > hdr->total_size) {
        return false;
    }
    size_t blk_off = payload_off - BIPC_PRIV_BLK_HDR_SIZE;
    bi_blk_hdr_t *blk = bi_blk_at(hdr, blk_off);
    if (blk->magic != BIPC_PRIV_BLK_MAGIC || blk->is_free) {
        return false;
    }
    blk->is_free = 1u;

    /* Coalesce with physical right neighbor if free */
    size_t right_off = blk_off + blk->total_bytes;
    if (right_off + BIPC_PRIV_BLK_HDR_SIZE <= hdr->total_size) {
        bi_blk_hdr_t *right = bi_blk_at(hdr, right_off);
        if (right->magic == BIPC_PRIV_BLK_MAGIC && right->is_free) {
            right->magic = 0;
            blk->total_bytes += right->total_bytes;
            size_t after_right = blk_off + blk->total_bytes;
            if (after_right + BIPC_PRIV_BLK_HDR_SIZE <= hdr->total_size) {
                bi_blk_at(hdr, after_right)->prev_off = blk_off;
            } else {
                hdr->last_block_off = blk_off;
            }
        }
    }

    /* Coalesce with physical left neighbor if free */
    if (blk_off != hdr->first_block_off) {
        size_t left_off = blk->prev_off;
        bi_blk_hdr_t *left = bi_blk_at(hdr, left_off);
        if (left->magic == BIPC_PRIV_BLK_MAGIC && left->is_free) {
            blk->magic = 0;
            left->total_bytes += blk->total_bytes;
            size_t after_blk = left_off + left->total_bytes;
            if (after_blk + BIPC_PRIV_BLK_HDR_SIZE <= hdr->total_size) {
                bi_blk_at(hdr, after_blk)->prev_off = left_off;
            } else {
                hdr->last_block_off = left_off;
            }
        }
    }
    return true;
}

static bool bi_init_fresh_segment(bi_seg_hdr_t *hdr, size_t total_size, int *out_err) {
    memset(hdr, 0, BIPC_PRIV_SEG_HDR_SIZE);
    hdr->magic = BIPC_PRIV_SEG_MAGIC;
    hdr->total_size = total_size;
    hdr->first_block_off = BIPC_PRIV_SEG_HDR_SIZE;
    hdr->last_block_off  = BIPC_PRIV_SEG_HDR_SIZE;
    hdr->named_head_off  = 0;
    hdr->num_named       = 0;
    hdr->active_allocs   = 0;

    if (!bipc_mutex_init(&hdr->lock, out_err)) {
        bi_atomic_store_u32(&hdr->init_state, BIPC_PRIV_INIT_FAILED);
        return false;
    }

    bi_blk_hdr_t *first = bi_blk_at(hdr, hdr->first_block_off);
    first->total_bytes = total_size - BIPC_PRIV_SEG_HDR_SIZE;
    first->prev_off    = 0;
    first->is_free     = 1u;
    first->magic       = BIPC_PRIV_BLK_MAGIC;
    first->pad_align   = 0;

    bi_atomic_store_u32(&hdr->init_state, BIPC_PRIV_INIT_DONE);
    return true;
}

static void bi_extend_segment_locked(bi_seg_hdr_t *hdr, size_t new_total_size) {
    size_t old_total = hdr->total_size;
    size_t extra = new_total_size - old_total;
    if (extra < BIPC_PRIV_MIN_SPLIT) return;

    bi_blk_hdr_t *last = bi_blk_at(hdr, hdr->last_block_off);
    hdr->total_size = new_total_size;
    if (last->is_free) {
        last->total_bytes += extra;
    } else {
        size_t new_blk_off = old_total;
        bi_blk_hdr_t *nb = bi_blk_at(hdr, new_blk_off);
        nb->total_bytes = extra;
        nb->prev_off    = hdr->last_block_off;
        nb->is_free     = 1u;
        nb->magic       = BIPC_PRIV_BLK_MAGIC;
        nb->pad_align   = 0;
        hdr->last_block_off = new_blk_off;
    }
}

/* -------------------------------------------------------------------------
 * Managed SHM & Managed Mapped File Open / Close / Grow
 * ------------------------------------------------------------------------- */
BIPC_API bool bipc_managed_shm_open(
    bipc_managed_segment_t *seg,
    bipc_open_mode_t        mode,
    const char             *name,
    size_t                  size,
    int                    *out_err)
{
    if (!seg || !name) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    memset(seg, 0, sizeof(*seg));
    bipc_shm_init(&seg->shm);
    bipc_file_mapping_init(&seg->file);
    bipc_mapped_region_init(&seg->region);
    seg->is_file_backed = false;

    size_t aligned_sz = bi_align16(size < BIPC_PRIV_MIN_SEG_SZ ? BIPC_PRIV_MIN_SEG_SZ : size);
    bool created = false;
    if (!bipc_priv_open_or_create_shm_block(&seg->shm, &seg->region, mode, "/", name,
                                     aligned_sz, &created, out_err)) {
        return false;
    }

    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (created) {
        if (!bi_init_fresh_segment(hdr, aligned_sz, out_err)) {
            (void)bipc_shm_remove(name);
            bipc_managed_close(seg);
            return false;
        }
        return true;
    }

    if (!bipc_priv_wait_for_init(&hdr->init_state, out_err) || hdr->magic != BIPC_PRIV_SEG_MAGIC) {
        if (out_err && *out_err == 0) *out_err = EINVAL;
        bipc_managed_close(seg);
        return false;
    }
    return true;
}

BIPC_API bool bipc_managed_file_open(
    bipc_managed_segment_t *seg,
    bipc_open_mode_t        mode,
    const char             *file_path,
    size_t                  size,
    int                    *out_err)
{
    if (!seg || !file_path) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    memset(seg, 0, sizeof(*seg));
    bipc_shm_init(&seg->shm);
    bipc_file_mapping_init(&seg->file);
    bipc_mapped_region_init(&seg->region);
    seg->is_file_backed = true;

    size_t aligned_sz = bi_align16(size < BIPC_PRIV_MIN_SEG_SZ ? BIPC_PRIV_MIN_SEG_SZ : size);
    bool created = false;
    int fd = -1;

    if (mode == BIPC_CREATE_ONLY || mode == BIPC_OPEN_OR_CREATE) {
        fd = open(file_path, O_RDWR | O_CREAT | O_EXCL, 0666);
        if (fd >= 0) {
            created = true;
            if (ftruncate(fd, (off_t)aligned_sz) != 0) {
                int e = errno;
                close(fd);
                (void)unlink(file_path);
                bi_set_err(out_err, e);
                return false;
            }
        } else if (mode == BIPC_CREATE_ONLY || errno != EEXIST) {
            bi_set_err(out_err, errno);
            return false;
        }
    }

    if (fd < 0) {
        fd = open(file_path, O_RDWR);
        if (fd < 0) {
            bi_set_err(out_err, errno);
            return false;
        }
        struct stat sb;
        for (int tries = 0; tries < 5000; ++tries) {
            if (fstat(fd, &sb) == 0 && sb.st_size > 0) break;
            bi_sleep_us(200);
        }
    }

    int fd_flags = fcntl(fd, F_GETFD);
    if (fd_flags >= 0) (void)fcntl(fd, F_SETFD, fd_flags | FD_CLOEXEC);

    seg->file.fd = fd;
    seg->file.mode = BIPC_READ_WRITE;
    size_t plen = strlen(file_path);
    seg->file.file_path = (char *)malloc(plen + 1u);
    if (!seg->file.file_path) {
        if (created) (void)unlink(file_path);
        bipc_managed_close(seg);
        bi_set_err(out_err, ENOMEM);
        return false;
    }
    memcpy(seg->file.file_path, file_path, plen + 1u);

    if (!bipc_mapped_region_from_file(&seg->region, &seg->file, BIPC_READ_WRITE, 0, created ? aligned_sz : 0, out_err)) {
        if (created) (void)unlink(file_path);
        bipc_managed_close(seg);
        return false;
    }

    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (created) {
        if (!bi_init_fresh_segment(hdr, aligned_sz, out_err)) {
            (void)unlink(file_path);
            bipc_managed_close(seg);
            return false;
        }
        return true;
    }

    if (!bipc_priv_wait_for_init(&hdr->init_state, out_err) || hdr->magic != BIPC_PRIV_SEG_MAGIC) {
        if (out_err && *out_err == 0) *out_err = EINVAL;
        bipc_managed_close(seg);
        return false;
    }
    return true;
}

BIPC_API void bipc_managed_close(bipc_managed_segment_t *seg) {
    if (!seg) return;
    bipc_mapped_region_unmap(&seg->region);
    bipc_shm_close(&seg->shm);
    bipc_file_mapping_close(&seg->file);
}

BIPC_API bool bipc_managed_shm_grow(const char *name, size_t extra_bytes, int *out_err) {
    if (!name || extra_bytes == 0) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    size_t add = bi_align16(extra_bytes < BIPC_PRIV_MIN_SPLIT ? BIPC_PRIV_MIN_SPLIT : extra_bytes);
    bipc_shm_t shm;
    if (!bipc_shm_open(&shm, BIPC_OPEN_ONLY, name, BIPC_READ_WRITE, out_err)) {
        return false;
    }
    size_t old_sz = 0;
    if (!bipc_shm_get_size(&shm, &old_sz, out_err) ||
        !bipc_shm_truncate(&shm, old_sz + add, out_err)) {
        bipc_shm_close(&shm);
        return false;
    }
    bipc_mapped_region_t reg;
    if (!bipc_mapped_region_from_shm(&reg, &shm, BIPC_READ_WRITE, 0, old_sz + add, out_err)) {
        bipc_shm_close(&shm);
        return false;
    }
    bi_seg_hdr_t *hdr = (bi_seg_hdr_t *)bipc_mapped_region_addr(&reg);
    if (hdr->magic == BIPC_PRIV_SEG_MAGIC && bipc_mutex_lock(&hdr->lock, out_err)) {
        bi_extend_segment_locked(hdr, old_sz + add);
        (void)bipc_mutex_unlock(&hdr->lock, NULL);
    }
    bipc_mapped_region_unmap(&reg);
    bipc_shm_close(&shm);
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API bool bipc_managed_file_grow(const char *file_path, size_t extra_bytes, int *out_err) {
    if (!file_path || extra_bytes == 0) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    size_t add = bi_align16(extra_bytes < BIPC_PRIV_MIN_SPLIT ? BIPC_PRIV_MIN_SPLIT : extra_bytes);
    int fd = open(file_path, O_RDWR);
    if (fd < 0) {
        bi_set_err(out_err, errno);
        return false;
    }
    struct stat sb;
    if (fstat(fd, &sb) != 0 || ftruncate(fd, sb.st_size + (off_t)add) != 0) {
        int e = errno;
        close(fd);
        bi_set_err(out_err, e);
        return false;
    }
    close(fd);

    bipc_managed_segment_t seg;
    if (!bipc_managed_file_open(&seg, BIPC_OPEN_ONLY, file_path, 0, out_err)) {
        return false;
    }
    bi_seg_hdr_t *hdr = bi_seg_hdr(&seg);
    if (bipc_mutex_lock(&hdr->lock, out_err)) {
        bi_extend_segment_locked(hdr, (size_t)sb.st_size + add);
        (void)bipc_mutex_unlock(&hdr->lock, NULL);
    }
    bipc_managed_close(&seg);
    bi_set_err(out_err, 0);
    return true;
}

/* -------------------------------------------------------------------------
 * Segment Introspection, Raw Alloc/Dealloc & Named Object Directory
 * ------------------------------------------------------------------------- */
BIPC_API void *bipc_managed_base(const bipc_managed_segment_t *seg) {
    return seg ? seg->region.user_addr : NULL;
}

BIPC_API size_t bipc_managed_get_size(const bipc_managed_segment_t *seg) {
    const bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    return hdr ? hdr->total_size : 0;
}

BIPC_API size_t bipc_managed_get_free_memory(bipc_managed_segment_t *seg) {
    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr || !bipc_mutex_lock(&hdr->lock, NULL)) return 0;

    size_t free_bytes = 0;
    size_t off = hdr->first_block_off;
    while (off + BIPC_PRIV_BLK_HDR_SIZE <= hdr->total_size) {
        bi_blk_hdr_t *blk = bi_blk_at(hdr, off);
        if (blk->magic != BIPC_PRIV_BLK_MAGIC) break;
        if (blk->is_free && blk->total_bytes > BIPC_PRIV_BLK_HDR_SIZE) {
            free_bytes += (blk->total_bytes - BIPC_PRIV_BLK_HDR_SIZE);
        }
        off += blk->total_bytes;
    }
    (void)bipc_mutex_unlock(&hdr->lock, NULL);
    return free_bytes;
}

BIPC_API bool bipc_managed_all_memory_deallocated(bipc_managed_segment_t *seg) {
    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr || !bipc_mutex_lock(&hdr->lock, NULL)) return false;
    bool all_free = (hdr->active_allocs == 0 && hdr->num_named == 0);
    (void)bipc_mutex_unlock(&hdr->lock, NULL);
    return all_free;
}

BIPC_API bool bipc_managed_check_sanity(bipc_managed_segment_t *seg) {
    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr || hdr->magic != BIPC_PRIV_SEG_MAGIC) return false;
    if (!bipc_mutex_lock(&hdr->lock, NULL)) return false;

    bool sane = true;
    size_t off = hdr->first_block_off;
    size_t prev = 0;
    size_t last_seen = 0;

    while (off < hdr->total_size) {
        if (off + BIPC_PRIV_BLK_HDR_SIZE > hdr->total_size) { sane = false; break; }
        bi_blk_hdr_t *blk = bi_blk_at(hdr, off);
        if (blk->magic != BIPC_PRIV_BLK_MAGIC || blk->total_bytes < BIPC_PRIV_BLK_HDR_SIZE) { sane = false; break; }
        if (off != hdr->first_block_off && blk->prev_off != prev) { sane = false; break; }
        last_seen = off;
        prev = off;
        off += blk->total_bytes;
    }
    if (off != hdr->total_size || last_seen != hdr->last_block_off) {
        sane = false;
    }

    (void)bipc_mutex_unlock(&hdr->lock, NULL);
    return sane;
}

BIPC_API size_t bipc_managed_num_named_objects(bipc_managed_segment_t *seg) {
    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr || !bipc_mutex_lock(&hdr->lock, NULL)) return 0;
    size_t n = hdr->num_named;
    (void)bipc_mutex_unlock(&hdr->lock, NULL);
    return n;
}

BIPC_API void *bipc_managed_allocate(bipc_managed_segment_t *seg, size_t nbytes, int *out_err) {
    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr) {
        bi_set_err(out_err, EINVAL);
        return NULL;
    }
    if (!bipc_mutex_lock(&hdr->lock, out_err)) {
        return NULL;
    }
    size_t off = bi_raw_alloc_locked(hdr, nbytes);
    if (off != 0) hdr->active_allocs++;
    (void)bipc_mutex_unlock(&hdr->lock, NULL);

    if (off == 0) {
        bi_set_err(out_err, ENOMEM);
        return NULL;
    }
    bi_set_err(out_err, 0);
    return bi_off_to_ptr(hdr, off);
}

BIPC_API void bipc_managed_deallocate(bipc_managed_segment_t *seg, void *ptr) {
    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr || !ptr) return;
    uintptr_t base = (uintptr_t)hdr;
    uintptr_t pval = (uintptr_t)ptr;
    if (pval <= base || pval >= base + hdr->total_size) return;

    if (!bipc_mutex_lock(&hdr->lock, NULL)) return;
    if (bi_raw_free_locked(hdr, (size_t)(pval - base)) && hdr->active_allocs > 0) {
        hdr->active_allocs--;
    }
    (void)bipc_mutex_unlock(&hdr->lock, NULL);
}

static bi_named_rec_t *bi_find_named_locked(bi_seg_hdr_t *hdr, const char *name, size_t *out_rec_off, size_t *out_prev_off) {
    size_t prev = 0;
    size_t cur  = hdr->named_head_off;
    while (cur != 0) {
        bi_named_rec_t *rec = (bi_named_rec_t *)bi_off_to_ptr(hdr, cur);
        const char *rname = (const char *)bi_off_to_ptr(hdr, rec->name_off);
        if (rname && strcmp(rname, name) == 0) {
            if (out_rec_off)  *out_rec_off = cur;
            if (out_prev_off) *out_prev_off = prev;
            return rec;
        }
        prev = cur;
        cur = rec->next_off;
    }
    return NULL;
}

static void *bi_construct_impl(
    bipc_managed_segment_t *seg,
    const char             *name,
    size_t                  elem_size,
    size_t                  count,
    const void             *optional_init_elem,
    bool                    allow_find_existing,
    bool                   *out_created,
    int                    *out_err)
{
    if (out_created) *out_created = false;
    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr || elem_size == 0 || count == 0 || elem_size > SIZE_MAX / count) {
        bi_set_err(out_err, EINVAL);
        return NULL;
    }

    if (!bipc_mutex_lock(&hdr->lock, out_err)) {
        return NULL;
    }

    if (name != NULL) {
        bi_named_rec_t *existing = bi_find_named_locked(hdr, name, NULL, NULL);
        if (existing) {
            void *res = NULL;
            if (allow_find_existing) {
                res = bi_off_to_ptr(hdr, existing->data_off);
                bi_set_err(out_err, 0);
            } else {
                bi_set_err(out_err, EEXIST);
            }
            (void)bipc_mutex_unlock(&hdr->lock, NULL);
            return res;
        }
    }

    size_t total_payload = elem_size * count;
    size_t data_off = bi_raw_alloc_locked(hdr, total_payload);
    if (data_off == 0) {
        (void)bipc_mutex_unlock(&hdr->lock, NULL);
        bi_set_err(out_err, ENOMEM);
        return NULL;
    }

    if (name != NULL) {
        size_t nlen = strlen(name) + 1u;
        size_t name_off = bi_raw_alloc_locked(hdr, nlen);
        size_t rec_off  = name_off ? bi_raw_alloc_locked(hdr, sizeof(bi_named_rec_t)) : 0;
        if (name_off == 0 || rec_off == 0) {
            if (name_off) (void)bi_raw_free_locked(hdr, name_off);
            (void)bi_raw_free_locked(hdr, data_off);
            (void)bipc_mutex_unlock(&hdr->lock, NULL);
            bi_set_err(out_err, ENOMEM);
            return NULL;
        }
        memcpy(bi_off_to_ptr(hdr, name_off), name, nlen);
        bi_named_rec_t *rec = (bi_named_rec_t *)bi_off_to_ptr(hdr, rec_off);
        rec->next_off  = hdr->named_head_off;
        rec->name_off  = name_off;
        rec->data_off  = data_off;
        rec->elem_size = elem_size;
        rec->count     = count;
        hdr->named_head_off = rec_off;
        hdr->num_named++;
    } else {
        hdr->active_allocs++;
    }

    char *dst = (char *)bi_off_to_ptr(hdr, data_off);
    if (optional_init_elem) {
        for (size_t i = 0; i < count; ++i) {
            memcpy(dst + i * elem_size, optional_init_elem, elem_size);
        }
    } else {
        memset(dst, 0, total_payload);
    }

    (void)bipc_mutex_unlock(&hdr->lock, NULL);
    if (out_created) *out_created = true;
    bi_set_err(out_err, 0);
    return dst;
}

BIPC_API void *bipc_managed_construct(
    bipc_managed_segment_t *seg,
    const char             *name,
    size_t                  elem_size,
    size_t                  count,
    const void             *optional_init_elem,
    int                    *out_err)
{
    return bi_construct_impl(seg, name, elem_size, count, optional_init_elem, false, NULL, out_err);
}

BIPC_API void *bipc_managed_find_or_construct(
    bipc_managed_segment_t *seg,
    const char             *name,
    size_t                  elem_size,
    size_t                  count,
    const void             *optional_init_elem,
    bool                   *out_created,
    int                    *out_err)
{
    return bi_construct_impl(seg, name, elem_size, count, optional_init_elem, true, out_created, out_err);
}

BIPC_API void *bipc_managed_find(
    bipc_managed_segment_t *seg,
    const char             *name,
    size_t                 *out_elem_size,
    size_t                 *out_count)
{
    if (out_elem_size) *out_elem_size = 0;
    if (out_count) *out_count = 0;
    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr || !name) return NULL;

    if (!bipc_mutex_lock(&hdr->lock, NULL)) return NULL;
    bi_named_rec_t *rec = bi_find_named_locked(hdr, name, NULL, NULL);
    void *ptr = NULL;
    if (rec) {
        ptr = bi_off_to_ptr(hdr, rec->data_off);
        if (out_elem_size) *out_elem_size = rec->elem_size;
        if (out_count) *out_count = rec->count;
    }
    (void)bipc_mutex_unlock(&hdr->lock, NULL);
    return ptr;
}

BIPC_API bool bipc_managed_destroy(bipc_managed_segment_t *seg, const char *name) {
    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr || !name) return false;
    if (!bipc_mutex_lock(&hdr->lock, NULL)) return false;

    size_t rec_off = 0, prev_off = 0;
    bi_named_rec_t *rec = bi_find_named_locked(hdr, name, &rec_off, &prev_off);
    if (!rec) {
        (void)bipc_mutex_unlock(&hdr->lock, NULL);
        return false;
    }

    if (prev_off == 0) {
        hdr->named_head_off = rec->next_off;
    } else {
        bi_named_rec_t *prev = (bi_named_rec_t *)bi_off_to_ptr(hdr, prev_off);
        prev->next_off = rec->next_off;
    }

    size_t name_off = rec->name_off;
    size_t data_off = rec->data_off;
    (void)bi_raw_free_locked(hdr, name_off);
    (void)bi_raw_free_locked(hdr, data_off);
    (void)bi_raw_free_locked(hdr, rec_off);
    hdr->num_named--;

    (void)bipc_mutex_unlock(&hdr->lock, NULL);
    return true;
}

BIPC_API bool bipc_managed_destroy_ptr(bipc_managed_segment_t *seg, void *ptr) {
    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr || !ptr) return false;
    uintptr_t base = (uintptr_t)hdr;
    uintptr_t pval = (uintptr_t)ptr;
    if (pval <= base || pval >= base + hdr->total_size) return false;
    size_t target_off = (size_t)(pval - base);

    if (!bipc_mutex_lock(&hdr->lock, NULL)) return false;

    /* Check if ptr belongs to a named object first */
    size_t prev = 0;
    size_t cur  = hdr->named_head_off;
    while (cur != 0) {
        bi_named_rec_t *rec = (bi_named_rec_t *)bi_off_to_ptr(hdr, cur);
        if (rec->data_off == target_off) {
            if (prev == 0) hdr->named_head_off = rec->next_off;
            else ((bi_named_rec_t *)bi_off_to_ptr(hdr, prev))->next_off = rec->next_off;
            (void)bi_raw_free_locked(hdr, rec->name_off);
            (void)bi_raw_free_locked(hdr, rec->data_off);
            (void)bi_raw_free_locked(hdr, cur);
            hdr->num_named--;
            (void)bipc_mutex_unlock(&hdr->lock, NULL);
            return true;
        }
        prev = cur;
        cur = rec->next_off;
    }

    /* Otherwise free as anonymous / raw allocation */
    bool ok = bi_raw_free_locked(hdr, target_off);
    if (ok && hdr->active_allocs > 0) hdr->active_allocs--;
    (void)bipc_mutex_unlock(&hdr->lock, NULL);
    return ok;
}

BIPC_API size_t bipc_managed_ptr_to_handle(const bipc_managed_segment_t *seg, const void *ptr) {
    const bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr || !ptr) return 0;
    uintptr_t base = (uintptr_t)hdr;
    uintptr_t pval = (uintptr_t)ptr;
    if (pval < base || pval >= base + hdr->total_size) return 0;
    return (size_t)(pval - base);
}

BIPC_API void *bipc_managed_handle_to_ptr(const bipc_managed_segment_t *seg, size_t handle) {
    const bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr || handle == 0 || handle >= hdr->total_size) return NULL;
    return (void *)((const char *)hdr + handle);
}
/* --- End bipc_managed.c --- */

/* --- Begin bipc_mq.c --- */
/*
 * bipc_mq.c - Priority-ordered interprocess message_queue
 *
 * Mirrors Boost.Interprocess <boost/interprocess/ipc/message_queue.hpp>:
 *   - Shared-memory binary max-heap ordered by (priority DESC, seq_no ASC)
 *     so higher priority messages dequeue first and equal-priority messages
 *     dequeue in strict FIFO order.
 *   - Supports send, try_send, timed_send, receive, try_receive, timed_receive.
 */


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
/* --- End bipc_mq.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BIPC_IMPLEMENTATION_INCLUDED */
#endif /* BIPC_IMPLEMENTATION */
