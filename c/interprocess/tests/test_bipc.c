/*
 * test_bipc.c - Comprehensive multi-process test suite for bipc (c/interprocess)
 *
 * Compiled twice:
 *   1. Dynamically linked against build/libbipc.so
 *   2. Standalone single-header-only via #define BIPC_HEADER_ONLY
 */

#ifndef _XOPEN_SOURCE
#  define _XOPEN_SOURCE 700
#endif

#ifdef USE_SINGLE_HEADER
#  define BIPC_HEADER_ONLY
#endif
#include "bipc.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int g_tests_run = 0;
static int g_tests_failed = 0;

#define CHECK(cond) do { \
    g_tests_run++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond); \
        g_tests_failed++; \
    } \
} while (0)

static void make_test_name(char *buf, size_t cap, const char *tag) {
    snprintf(buf, cap, "bipc_t_%s_%d", tag, (int)getpid());
}

static void test_shm_unaligned_cow_file_and_anon(void) {
    int err = 0;
    char name[96];
    make_test_name(name, sizeof(name), "rawshm");
    (void)bipc_shm_remove(name);

    bipc_shm_t shm;
    CHECK(bipc_shm_open(&shm, BIPC_CREATE_ONLY, name, BIPC_READ_WRITE, &err) && err == 0);
    CHECK(bipc_shm_truncate(&shm, 8192, &err));
    size_t sz = 0;
    CHECK(bipc_shm_get_size(&shm, &sz, &err) && sz == 8192);

    /* Unaligned offset mapping (offset = 137) */
    bipc_mapped_region_t reg_rw;
    CHECK(bipc_mapped_region_from_shm(&reg_rw, &shm, BIPC_READ_WRITE, 137, 256, &err));
    CHECK(bipc_mapped_region_size(&reg_rw) == 256);
    memcpy(bipc_mapped_region_addr(&reg_rw), "Boost.Interprocess SHM!", 24);

    /* Copy-on-write mapping of the same unaligned region */
    bipc_mapped_region_t reg_cow;
    CHECK(bipc_mapped_region_from_shm(&reg_cow, &shm, BIPC_COPY_ON_WRITE, 137, 256, &err));
    CHECK(strcmp((const char *)bipc_mapped_region_addr(&reg_cow), "Boost.Interprocess SHM!") == 0);
    memcpy(bipc_mapped_region_addr(&reg_cow), "PRIVATE_MUTATION_______", 24);
    /* Original shared region must remain untouched! */
    CHECK(strcmp((const char *)bipc_mapped_region_addr(&reg_rw), "Boost.Interprocess SHM!") == 0);

    bipc_mapped_region_unmap(&reg_cow);
    bipc_mapped_region_unmap(&reg_rw);
    bipc_shm_close(&shm);
    CHECK(bipc_shm_remove(name));

    /* file_mapping + flush */
    char fpath[128];
    snprintf(fpath, sizeof(fpath), "/tmp/bipc_fmap_%d.bin", (int)getpid());
    int fd = open(fpath, O_RDWR | O_CREAT | O_TRUNC, 0666);
    CHECK(fd >= 0);
    CHECK(ftruncate(fd, 1024) == 0);
    close(fd);

    bipc_file_mapping_t fm;
    CHECK(bipc_file_mapping_open(&fm, fpath, BIPC_READ_WRITE, &err));
    bipc_mapped_region_t freg;
    CHECK(bipc_mapped_region_from_file(&freg, &fm, BIPC_READ_WRITE, 0, 0, &err));
    CHECK(bipc_mapped_region_size(&freg) == 1024);
    memcpy(bipc_mapped_region_addr(&freg), "MAPPED_FILE_OK", 15);
    CHECK(bipc_mapped_region_flush(&freg, 0, 15, false, &err));
    bipc_mapped_region_unmap(&freg);
    bipc_file_mapping_close(&fm);
    CHECK(bipc_file_mapping_remove(fpath));

    /* anonymous_shared_memory across fork() */
    bipc_mapped_region_t areg;
    CHECK(bipc_anonymous_shared_memory(&areg, 4096, &err));
    volatile int *shared_flag = (volatile int *)bipc_mapped_region_addr(&areg);
    *shared_flag = 10;
    pid_t pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        *shared_flag = 777;
        _exit(0);
    }
    int st = 0;
    (void)waitpid(pid, &st, 0);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0 && *shared_flag == 777);
    bipc_mapped_region_unmap(&areg);
}

typedef struct shm_list_node {
    int32_t           value;
    bipc_offset_ptr_t next;
    bipc_offset_ptr_t self_ref;
} shm_list_node_t;

static void test_offset_ptr_and_managed_segments(void) {
    int err = 0;
    char name[96];
    make_test_name(name, sizeof(name), "mseg");
    (void)bipc_shm_remove(name);

    bipc_managed_segment_t seg1, seg2;
    CHECK(bipc_managed_shm_open(&seg1, BIPC_CREATE_ONLY, name, 32768, &err));
    CHECK(bipc_managed_check_sanity(&seg1));
    CHECK(bipc_managed_all_memory_deallocated(&seg1));
    size_t initial_free = bipc_managed_get_free_memory(&seg1);
    CHECK(initial_free > 24000);

    /* Best-fit allocation & full bidirectional coalescing test */
    void *b[6];
    for (int i = 0; i < 6; ++i) {
        b[i] = bipc_managed_allocate(&seg1, (size_t)(64 * (i + 1)), &err);
        CHECK(b[i] != NULL);
    }
    CHECK(!bipc_managed_all_memory_deallocated(&seg1));
    bipc_managed_deallocate(&seg1, b[1]);
    bipc_managed_deallocate(&seg1, b[3]);
    bipc_managed_deallocate(&seg1, b[2]); /* Coalesces both left (b[1]) and right (b[3])! */
    CHECK(bipc_managed_check_sanity(&seg1));
    bipc_managed_deallocate(&seg1, b[0]);
    bipc_managed_deallocate(&seg1, b[5]);
    bipc_managed_deallocate(&seg1, b[4]);
    CHECK(bipc_managed_check_sanity(&seg1));
    CHECK(bipc_managed_all_memory_deallocated(&seg1));
    CHECK(bipc_managed_get_free_memory(&seg1) == initial_free);

    /* Construct an offset_ptr linked list in seg1, then read it via seg2 at a DIFFERENT virtual base! */
    CHECK(bipc_managed_shm_open(&seg2, BIPC_OPEN_ONLY, name, 0, &err));
    CHECK(bipc_managed_base(&seg1) != bipc_managed_base(&seg2));

    shm_list_node_t *n1 = (shm_list_node_t *)bipc_managed_construct(&seg1, "head_node", sizeof(shm_list_node_t), 1, NULL, &err);
    shm_list_node_t *n2 = (shm_list_node_t *)bipc_managed_construct(&seg1, BIPC_ANONYMOUS_INSTANCE, sizeof(shm_list_node_t), 1, NULL, &err);
    shm_list_node_t *n3 = (shm_list_node_t *)bipc_managed_construct(&seg1, BIPC_ANONYMOUS_INSTANCE, sizeof(shm_list_node_t), 1, NULL, &err);
    CHECK(n1 && n2 && n3);

    /* Duplicate named construct must fail with EEXIST */
    CHECK(bipc_managed_construct(&seg1, "head_node", sizeof(shm_list_node_t), 1, NULL, &err) == NULL && err == EEXIST);

    n1->value = 101;
    n2->value = 202;
    n3->value = 303;
    bipc_offset_ptr_set(&n1->next, n2);
    bipc_offset_ptr_set(&n2->next, n3);
    bipc_offset_ptr_set(&n3->next, NULL);
    bipc_offset_ptr_set(&n1->self_ref, &n1->self_ref); /* Offset == 0 self-pointer! */

    /* Traverse via seg2 (mapped at a completely different virtual base address!) */
    size_t esz = 0, ecnt = 0;
    shm_list_node_t *m1 = (shm_list_node_t *)bipc_managed_find(&seg2, "head_node", &esz, &ecnt);
    CHECK(m1 != NULL && (void *)m1 != (void *)n1);
    CHECK(esz == sizeof(shm_list_node_t) && ecnt == 1);
    CHECK(!bipc_offset_ptr_is_null(&m1->self_ref) && bipc_offset_ptr_get(&m1->self_ref) == &m1->self_ref);

    shm_list_node_t *m2 = (shm_list_node_t *)bipc_offset_ptr_get(&m1->next);
    CHECK(m2 != NULL && m2->value == 202);
    shm_list_node_t *m3 = (shm_list_node_t *)bipc_offset_ptr_get(&m2->next);
    CHECK(m3 != NULL && m3->value == 303);
    CHECK(bipc_offset_ptr_is_null(&m3->next) && bipc_offset_ptr_get(&m3->next) == NULL);

    /* Cleanup inside seg2, verify seg1 sees all_memory_deallocated */
    CHECK(bipc_managed_destroy_ptr(&seg2, m2));
    CHECK(bipc_managed_destroy_ptr(&seg2, m3));
    CHECK(bipc_managed_destroy(&seg2, "head_node"));
    CHECK(bipc_managed_all_memory_deallocated(&seg1));

    /* Construct an array, close both mappings, grow the segment offline, reopen & verify */
    int32_t init_v = 42;
    int32_t *arr = (int32_t *)bipc_managed_construct(&seg1, "int_arr", sizeof(int32_t), 16, &init_v, &err);
    CHECK(arr != NULL && arr[15] == 42);
    size_t size_before_grow = bipc_managed_get_size(&seg1);

    bipc_managed_close(&seg2);
    bipc_managed_close(&seg1);

    CHECK(bipc_managed_shm_grow(name, 16384, &err));
    CHECK(bipc_managed_shm_open(&seg1, BIPC_OPEN_ONLY, name, 0, &err));
    CHECK(bipc_managed_get_size(&seg1) == size_before_grow + 16384);
    CHECK(bipc_managed_check_sanity(&seg1));

    arr = (int32_t *)bipc_managed_find(&seg1, "int_arr", &esz, &ecnt);
    CHECK(arr != NULL && ecnt == 16 && arr[0] == 42 && arr[15] == 42);

    bipc_managed_close(&seg1);
    CHECK(bipc_shm_remove(name));
}

typedef struct sync_shared_state {
    bipc_mutex_t          mtx;
    bipc_cond_t           cond;
    bipc_sem_t            sem;
    bipc_sharable_mutex_t rw;
    int                   counter;
    bool                  ready;
} sync_shared_state_t;

static void test_multiprocess_sync_and_file_lock(void) {
    int err = 0;
    bipc_mapped_region_t reg;
    CHECK(bipc_anonymous_shared_memory(&reg, sizeof(sync_shared_state_t), &err));
    sync_shared_state_t *st = (sync_shared_state_t *)bipc_mapped_region_addr(&reg);
    memset(st, 0, sizeof(*st));

    CHECK(bipc_mutex_init(&st->mtx, &err));
    CHECK(bipc_cond_init(&st->cond, &err));
    CHECK(bipc_sem_init(&st->sem, 0, &err));
    CHECK(bipc_sharable_mutex_init(&st->rw, &err));

    /* Sharable mutex allows multiple readers simultaneously, blocks exclusive writer */
    bool locked = false;
    CHECK(bipc_sharable_mutex_lock_sharable(&st->rw, &err));
    CHECK(bipc_sharable_mutex_try_lock_sharable(&st->rw, &locked, &err) && locked);
    CHECK(bipc_sharable_mutex_try_lock(&st->rw, &locked, &err) && !locked);
    CHECK(bipc_sharable_mutex_unlock_sharable(&st->rw, &err));
    CHECK(bipc_sharable_mutex_unlock_sharable(&st->rw, &err));

    /* Named sync + file_lock setup */
    char nm_name[96], ns_name[96], fl_path[128];
    make_test_name(nm_name, sizeof(nm_name), "nmtx");
    make_test_name(ns_name, sizeof(ns_name), "nsem");
    snprintf(fl_path, sizeof(fl_path), "/tmp/bipc_flock_%d.lck", (int)getpid());
    (void)bipc_named_mutex_remove(nm_name);
    (void)bipc_named_sem_remove(ns_name);

    int lfd = open(fl_path, O_RDWR | O_CREAT | O_TRUNC, 0666);
    CHECK(lfd >= 0);
    close(lfd);

    bipc_named_mutex_t nm;
    bipc_named_sem_t ns;
    bipc_file_lock_t fl;
    CHECK(bipc_named_mutex_open(&nm, BIPC_CREATE_ONLY, nm_name, &err));
    CHECK(bipc_named_sem_open(&ns, BIPC_CREATE_ONLY, ns_name, 0, &err));
    CHECK(bipc_file_lock_open(&fl, fl_path, &err));
    CHECK(bipc_file_lock_lock(&fl, &err)); /* Parent holds exclusive file lock */

    pid_t pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        /* Child opens named_mutex, named_sem, and file_lock independently */
        bipc_named_mutex_t c_nm;
        bipc_named_sem_t c_ns;
        bipc_file_lock_t c_fl;
        if (!bipc_named_mutex_open(&c_nm, BIPC_OPEN_ONLY, nm_name, NULL)) _exit(1);
        if (!bipc_named_sem_open(&c_ns, BIPC_OPEN_ONLY, ns_name, 0, NULL)) _exit(2);
        if (!bipc_file_lock_open(&c_fl, fl_path, NULL)) _exit(3);

        /* Parent holds exclusive file_lock => child try_lock MUST report false! */
        bool fl_got = true;
        if (!bipc_file_lock_try_lock(&c_fl, &fl_got, NULL) || fl_got) _exit(4);
        bipc_file_lock_close(&c_fl);

        /* Increment shared counter 2000 times under anonymous bipc_mutex_t */
        for (int i = 0; i < 2000; ++i) {
            (void)bipc_mutex_lock(&st->mtx, NULL);
            st->counter++;
            (void)bipc_mutex_unlock(&st->mtx, NULL);
        }

        /* Signal condition variable + post named semaphore */
        (void)bipc_mutex_lock(&st->mtx, NULL);
        st->ready = true;
        (void)bipc_cond_notify_one(&st->cond, NULL);
        (void)bipc_mutex_unlock(&st->mtx, NULL);

        (void)bipc_named_mutex_lock(&c_nm, NULL);
        (void)bipc_named_sem_post(&c_ns, NULL);
        (void)bipc_named_mutex_unlock(&c_nm, NULL);

        bipc_named_sem_close(&c_ns);
        bipc_named_mutex_close(&c_nm);
        _exit(0);
    }

    for (int i = 0; i < 2000; ++i) {
        CHECK(bipc_mutex_lock(&st->mtx, &err));
        st->counter++;
        CHECK(bipc_mutex_unlock(&st->mtx, &err));
    }

    CHECK(bipc_mutex_lock(&st->mtx, &err));
    while (!st->ready) {
        bool notified = false;
        CHECK(bipc_cond_timed_wait(&st->cond, &st->mtx, 3000, &notified, &err));
    }
    CHECK(bipc_mutex_unlock(&st->mtx, &err));

    bool sem_ok = false;
    CHECK(bipc_named_sem_timed_wait(&ns, 3000, &sem_ok, &err) && sem_ok);

    int wstatus = 0;
    (void)waitpid(pid, &wstatus, 0);
    CHECK(WIFEXITED(wstatus) && WEXITSTATUS(wstatus) == 0);
    CHECK(st->counter == 4000);

    CHECK(bipc_file_lock_unlock(&fl, &err));
    bipc_file_lock_close(&fl);
    unlink(fl_path);

    bipc_named_sem_close(&ns);
    bipc_named_mutex_close(&nm);
    CHECK(bipc_named_sem_remove(ns_name));
    CHECK(bipc_named_mutex_remove(nm_name));

    bipc_sharable_mutex_destroy(&st->rw);
    bipc_sem_destroy(&st->sem);
    bipc_cond_destroy(&st->cond);
    bipc_mutex_destroy(&st->mtx);
    bipc_mapped_region_unmap(&reg);
}

static void test_priority_message_queue_across_processes(void) {
    int err = 0;
    char mq_name[96];
    make_test_name(mq_name, sizeof(mq_name), "mq");
    (void)bipc_mq_remove(mq_name);

    bipc_mq_t mq;
    CHECK(bipc_mq_open(&mq, BIPC_CREATE_ONLY, mq_name, 6, 64, &err));
    CHECK(bipc_mq_get_max_msg(&mq) == 6);
    CHECK(bipc_mq_get_max_msg_size(&mq) == 64);

    /* Oversized message must fail with EMSGSIZE */
    char big[80];
    memset(big, 'X', sizeof(big));
    CHECK(!bipc_mq_send(&mq, big, sizeof(big), 1, &err) && err == EMSGSIZE);

    /* Timed receive on empty queue times out cleanly */
    char rbuf[64];
    size_t rsz = 0;
    unsigned int rprio = 0;
    bool got = true;
    CHECK(bipc_mq_timed_receive(&mq, rbuf, sizeof(rbuf), &rsz, &rprio, 15, &got, &err) && !got);

    /* Child sends 6 messages with priorities & FIFO ties */
    pid_t pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        bipc_mq_t cmq;
        if (!bipc_mq_open(&cmq, BIPC_OPEN_ONLY, mq_name, 0, 0, NULL)) _exit(1);
        const struct { const char *msg; unsigned int prio; } items[6] = {
            { "low_1",   1  },
            { "ten_A",   10 },
            { "five_A",  5  },
            { "ten_B",   10 },
            { "top_99",  99 },
            { "five_B",  5  }
        };
        for (int i = 0; i < 6; ++i) {
            if (!bipc_mq_send(&cmq, items[i].msg, strlen(items[i].msg) + 1u, items[i].prio, NULL)) {
                _exit(2);
            }
        }
        /* Queue is now full (6/6): try_send must return sent == false without blocking */
        bool sent = true;
        if (!bipc_mq_try_send(&cmq, "extra", 6, 50, &sent, NULL) || sent) _exit(3);
        bipc_mq_close(&cmq);
        _exit(0);
    }

    int wst = 0;
    (void)waitpid(pid, &wst, 0);
    CHECK(WIFEXITED(wst) && WEXITSTATUS(wst) == 0);
    CHECK(bipc_mq_get_num_msg(&mq) == 6);

    const char *exp_order[6] = { "top_99", "ten_A", "ten_B", "five_A", "five_B", "low_1" };
    const unsigned int exp_prio[6] = { 99, 10, 10, 5, 5, 1 };
    for (int i = 0; i < 6; ++i) {
        memset(rbuf, 0, sizeof(rbuf));
        CHECK(bipc_mq_receive(&mq, rbuf, sizeof(rbuf), &rsz, &rprio, &err));
        CHECK(rprio == exp_prio[i]);
        CHECK(strcmp(rbuf, exp_order[i]) == 0);
    }
    CHECK(bipc_mq_get_num_msg(&mq) == 0);

    bipc_mq_close(&mq);
    CHECK(bipc_mq_remove(mq_name));
}

int main(void) {
    test_shm_unaligned_cow_file_and_anon();
    test_offset_ptr_and_managed_segments();
    test_multiprocess_sync_and_file_lock();
    test_priority_message_queue_across_processes();

    if (g_tests_failed == 0) {
        printf("PASS: All %d assertions succeeded (%s).\n",
               g_tests_run,
#ifdef USE_SINGLE_HEADER
               "single-header-only"
#else
               "shared-library"
#endif
        );
        return 0;
    } else {
        fprintf(stderr, "FAILED: %d / %d assertions failed.\n", g_tests_failed, g_tests_run);
        return 1;
    }
}
