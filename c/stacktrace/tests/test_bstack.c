#ifdef USE_SINGLE_HEADER
#  define BSTACK_HEADER_ONLY
#  include "bstack.h"
#else
#  include "bstack.h"
#endif

#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static int g_checks = 0;
static int g_fails  = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond); \
        g_fails++; \
    } \
} while (0)

static volatile sig_atomic_t g_sink_barrier = 0;

/* -------------------------------------------------------------------------
 * 1. Nested Call Chain Capture, Skip, Max-Depth, Resolve, & Formatting
 * ------------------------------------------------------------------------- */
typedef struct {
    bstack_trace_t full;
    bstack_trace_t skip1;
    bstack_trace_t depth2;
} capture_bundle_t;

BSTACK_NOINLINE void bstack_test_leaf(capture_bundle_t *b) {
    CHECK(bstack_capture(&b->full, 0u, BSTACK_DEPTH_ALL) == BSTACK_OK);
    CHECK(bstack_capture(&b->skip1, 1u, BSTACK_DEPTH_ALL) == BSTACK_OK);
    CHECK(bstack_capture(&b->depth2, 0u, 2u) == BSTACK_OK);
    g_sink_barrier++;
}

BSTACK_NOINLINE void bstack_test_mid(capture_bundle_t *b) {
    bstack_test_leaf(b);
    g_sink_barrier++;
}

BSTACK_NOINLINE void bstack_test_outer(capture_bundle_t *b) {
    bstack_test_mid(b);
    g_sink_barrier++;
}

static bool trace_contains_symbol(const bstack_trace_t *tr, const char *target_sym) {
    for (size_t i = 0u; i < bstack_size(tr); ++i) {
        bstack_frame_info_t info;
        if (bstack_resolve_frame(bstack_frame_addr(tr, i), &info) == BSTACK_OK && info.has_symbol) {
            if (strcmp(info.symbol_name, target_sym) == 0) {
                return true;
            }
        }
    }
    return false;
}

static void test_capture_resolve_and_format(void) {
    CHECK(bstack_capture(NULL, 0u, 10u) == BSTACK_ERR_INVALID_ARG);

    bstack_trace_t zero_tr;
    CHECK(bstack_capture(&zero_tr, 0u, 0u) == BSTACK_OK);
    CHECK(bstack_empty(&zero_tr));
    CHECK(bstack_size(&zero_tr) == 0u);
    CHECK(bstack_frame_addr(&zero_tr, 0u) == NULL);

    capture_bundle_t b;
    memset(&b, 0, sizeof(b));
    bstack_test_outer(&b);

    CHECK(!bstack_empty(&b.full));
    CHECK(bstack_size(&b.full) >= 4u);
    CHECK(bstack_size(&b.depth2) == 2u);
    CHECK(bstack_size(&b.skip1) + 1u == bstack_size(&b.full));

    /* Frame 0 of full must be inside `bstack_test_leaf` */
    bstack_frame_info_t f0;
    CHECK(bstack_resolve_frame(bstack_frame_addr(&b.full, 0u), &f0) == BSTACK_OK);
    CHECK(f0.has_symbol);
    CHECK(f0.has_module);
    CHECK(strcmp(f0.symbol_name, "bstack_test_leaf") == 0);
    CHECK(f0.symbol_base != NULL);
    CHECK(f0.offset_from_symbol >= 0);

    /* Frame 0 of skip1 must skip `bstack_test_leaf` and land in `bstack_test_mid` */
    bstack_frame_info_t s0;
    CHECK(bstack_resolve_frame(bstack_frame_addr(&b.skip1, 0u), &s0) == BSTACK_OK);
    CHECK(s0.has_symbol);
    CHECK(strcmp(s0.symbol_name, "bstack_test_mid") == 0);

    CHECK(trace_contains_symbol(&b.full, "bstack_test_leaf"));
    CHECK(trace_contains_symbol(&b.full, "bstack_test_mid"));
    CHECK(trace_contains_symbol(&b.full, "bstack_test_outer"));

    /* Equality & hashing */
    bstack_trace_t copy_tr = b.depth2;
    CHECK(bstack_equal(&copy_tr, &b.depth2));
    CHECK(!bstack_equal(&b.full, &b.depth2));
    CHECK(bstack_hash(&copy_tr) == bstack_hash(&b.depth2));
    CHECK(bstack_hash(&b.full) != bstack_hash(&b.depth2));

    /* Unresolvable dummy address */
    bstack_frame_info_t bad_info;
    CHECK(bstack_resolve_frame(NULL, &bad_info) == BSTACK_ERR_INVALID_ARG);
    CHECK(bstack_resolve_frame((const void *)(uintptr_t)0x1u, &bad_info) == BSTACK_ERR_UNRESOLVED);

    /* String formatting & truncation */
    char text[4096];
    CHECK(bstack_to_string(&b.full, text, sizeof(text)) == BSTACK_OK);
    CHECK(strstr(text, "#0 0x") == text);
    CHECK(strstr(text, " in bstack_test_leaf+0x") != NULL);
    CHECK(strstr(text, " in bstack_test_mid+0x") != NULL);
    CHECK(strstr(text, " in bstack_test_outer+0x") != NULL);
    CHECK(strstr(text, " at ") != NULL);

    char small[24];
    CHECK(bstack_to_string(&b.full, small, sizeof(small)) == BSTACK_ERR_BUFFER_TOO_SMALL);
    CHECK(strlen(small) < sizeof(small));

    char empty_str[16] = "dirty";
    CHECK(bstack_to_string(&zero_tr, empty_str, sizeof(empty_str)) == BSTACK_OK);
    CHECK(empty_str[0] == '\0');
}

/* -------------------------------------------------------------------------
 * 2. Async-Signal-Safe Crash Dumping in Forked Child (`SIGABRT` & `SIGUSR1`)
 * ------------------------------------------------------------------------- */
static int  g_sig_dump_fd = -1;
static char g_sig_dump_path[256];

BSTACK_NOINLINE void bstack_crash_sig_handler(int signo);
BSTACK_NOINLINE void bstack_crash_inner_frame(int signo);
BSTACK_NOINLINE void bstack_crash_outer_frame(int signo);

BSTACK_NOINLINE void bstack_crash_sig_handler(int signo) {
    if (signo == SIGUSR1 && g_sig_dump_fd >= 0) {
        (void)bstack_safe_dump_to_fd(g_sig_dump_fd, 0u);
        g_sink_barrier = 1;
    } else if (signo == SIGABRT && g_sig_dump_path[0] != '\0') {
        (void)bstack_safe_dump_to_file(g_sig_dump_path, 0u);
        _exit(0);
    }
}

BSTACK_NOINLINE void bstack_crash_inner_frame(int signo) {
    (void)raise(signo);
    g_sink_barrier++;
}

BSTACK_NOINLINE void bstack_crash_outer_frame(int signo) {
    bstack_crash_inner_frame(signo);
    g_sink_barrier++;
}

static void test_signal_safe_dump_forked(void) {
    /* Part A: `bstack_safe_dump_to_fd` over pipe from SIGUSR1 handler */
    int pipefd[2] = { -1, -1 };
    CHECK(pipe(pipefd) == 0);

    pid_t pid1 = fork();
    CHECK(pid1 >= 0);
    if (pid1 == 0) {
        close(pipefd[0]);
        g_sig_dump_fd = pipefd[1];

        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_handler = bstack_crash_sig_handler;
        sigemptyset(&sa.sa_mask);
        if (sigaction(SIGUSR1, &sa, NULL) != 0) {
            _exit(2);
        }
        bstack_crash_outer_frame(SIGUSR1);
        close(pipefd[1]);
        _exit(0);
    }

    close(pipefd[1]);
    bstack_trace_t pipe_tr;
    CHECK(bstack_read_safe_dump(pipefd[0], &pipe_tr) == BSTACK_OK);
    close(pipefd[0]);

    int status1 = 0;
    CHECK(waitpid(pid1, &status1, 0) == pid1);
    CHECK(WIFEXITED(status1) && WEXITSTATUS(status1) == 0);

    CHECK(bstack_size(&pipe_tr) >= 3u);
    CHECK(trace_contains_symbol(&pipe_tr, "bstack_crash_sig_handler"));
    CHECK(trace_contains_symbol(&pipe_tr, "bstack_crash_inner_frame"));
    CHECK(trace_contains_symbol(&pipe_tr, "bstack_crash_outer_frame"));

    /* Part B: `bstack_safe_dump_to_file` from SIGABRT crash handler */
    (void)snprintf(g_sig_dump_path,
                   sizeof(g_sig_dump_path),
                   "/tmp/bstack_dump_%d.bin",
                   (int)getpid());
    unlink(g_sig_dump_path);

    pid_t pid2 = fork();
    CHECK(pid2 >= 0);
    if (pid2 == 0) {
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_handler = bstack_crash_sig_handler;
        sigemptyset(&sa.sa_mask);
        if (sigaction(SIGABRT, &sa, NULL) != 0) {
            _exit(2);
        }
        bstack_crash_outer_frame(SIGABRT);
        _exit(1);
    }

    int status2 = 0;
    CHECK(waitpid(pid2, &status2, 0) == pid2);
    CHECK(WIFEXITED(status2) && WEXITSTATUS(status2) == 0);

    bstack_trace_t file_tr;
    CHECK(bstack_read_safe_dump_file(g_sig_dump_path, &file_tr) == BSTACK_OK);
    unlink(g_sig_dump_path);

    CHECK(bstack_size(&file_tr) >= 3u);
    CHECK(trace_contains_symbol(&file_tr, "bstack_crash_sig_handler"));
    CHECK(trace_contains_symbol(&file_tr, "bstack_crash_inner_frame"));
    CHECK(trace_contains_symbol(&file_tr, "bstack_crash_outer_frame"));

    /* Corrupt dump detection */
    char bad_path[256];
    (void)snprintf(bad_path, sizeof(bad_path), "/tmp/bstack_bad_%d.bin", (int)getpid());
    int bfd = open(bad_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    CHECK(bfd >= 0);
    if (bfd >= 0) {
        const char garbage[32] = "not_a_valid_bstack_dump_header!";
        CHECK(write(bfd, garbage, sizeof(garbage)) == (ssize_t)sizeof(garbage));
        close(bfd);
        bstack_trace_t bad_tr;
        CHECK(bstack_read_safe_dump_file(bad_path, &bad_tr) == BSTACK_ERR_BAD_FORMAT);
        unlink(bad_path);
    }
}

int main(void) {
    CHECK(strcmp(bstack_err_str(BSTACK_OK), "ok") == 0);
    test_capture_resolve_and_format();
    test_signal_safe_dump_forked();

    if (g_fails != 0) {
        fprintf(stderr, "FAILED: %d / %d checks failed\n", g_fails, g_checks);
        return 1;
    }
    printf("PASS: all %d assertions succeeded\n", g_checks);
    return 0;
}
