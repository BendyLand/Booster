/*
 * test_bproc.c - Comprehensive test suite for bproc (c/process)
 *
 * Compiled twice:
 *   1. Dynamically linked against build/libbproc.so
 *   2. Standalone single-header-only via #define BPROC_HEADER_ONLY
 */

#ifndef _XOPEN_SOURCE
#  define _XOPEN_SOURCE 700
#endif

#ifdef USE_SINGLE_HEADER
#  define BPROC_HEADER_ONLY
#endif
#include "bproc.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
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

#define CHECK_STR(actual, expected) do { \
    g_tests_run++; \
    const char *_a = (actual); \
    const char *_e = (expected); \
    if (!_a || strcmp(_a, _e) != 0) { \
        fprintf(stderr, "FAIL [%s:%d]: got \"%s\", expected \"%s\"\n", \
                __FILE__, __LINE__, _a ? _a : "(null)", _e); \
        g_tests_failed++; \
    } \
} while (0)

static void test_env_and_search_path(void) {
    CHECK(bproc_this_id() > 0);
    CHECK(bproc_shell_path() != NULL);

    char *sh_path = bproc_search_path("sh", NULL);
    CHECK(sh_path != NULL && strchr(sh_path, '/') != NULL);
    free(sh_path);

    CHECK(bproc_search_path("nonexistent_binary_xyz_99999", NULL) == NULL);

    bproc_env_t env;
    CHECK(bproc_env_init_empty(&env));
    CHECK(bproc_env_size(&env) == 0);
    CHECK(bproc_env_set(&env, "BOOSTER_KEY", "hello_boost"));
    CHECK(bproc_env_set(&env, "SECOND_KEY", "42"));
    CHECK(bproc_env_size(&env) == 2);
    CHECK_STR(bproc_env_get(&env, "BOOSTER_KEY"), "hello_boost");
    CHECK(bproc_env_set(&env, "BOOSTER_KEY", "updated"));
    CHECK_STR(bproc_env_get(&env, "BOOSTER_KEY"), "updated");
    CHECK(bproc_env_unset(&env, "SECOND_KEY"));
    CHECK(bproc_env_get(&env, "SECOND_KEY") == NULL);
    CHECK(bproc_env_size(&env) == 1);
    bproc_env_free(&env);
}

static void test_exec_error_propagation_and_start_dir(void) {
    int err = 0;
    bproc_child_t c;

    /* Non-existent executable path must fail synchronously at bproc_launch */
    bproc_config_t cfg;
    bproc_config_init(&cfg);
    cfg.search_path = false;
    CHECK(!bproc_launch(&c, "/definitely/does/not/exist_bproc", NULL, &cfg, &err));
    CHECK(err == ENOENT);

    /* Non-existent start_dir must report ENOENT synchronously back through CLOEXEC error pipe */
    bproc_config_init(&cfg);
    cfg.start_dir = "/definitely/missing_directory_bproc_999";
    CHECK(!bproc_launch_shell(&c, "true", &cfg, &err));
    CHECK(err == ENOENT);

    /* Valid start_dir + custom isolated environment */
    bproc_env_t env;
    CHECK(bproc_env_init_empty(&env));
    CHECK(bproc_env_set(&env, "CUSTOM_VAR", "pure_c_process"));
    CHECK(bproc_env_set(&env, "PATH", "/usr/bin:/bin"));

    bproc_config_init(&cfg);
    cfg.start_dir = "/tmp";
    cfg.env = &env;

    bproc_capture_result_t cap;
    CHECK(bproc_capture_shell("pwd && printf '%s' \"$CUSTOM_VAR\"", &cfg, NULL, 0, &cap, &err));
    CHECK(cap.exit_code == 0 && cap.exited_normally);
    CHECK(strstr(cap.stdout_data, "/tmp\npure_c_process") != NULL);
    bproc_capture_result_free(&cap);
    bproc_env_free(&env);
}

static void test_pipes_file_redirection_and_merged_stderr(void) {
    int err = 0;
    char tmp_path[128];
    snprintf(tmp_path, sizeof(tmp_path), "/tmp/bproc_redir_%d.txt", (int)getpid());

    /* Redirect stdout to file AND merge stderr -> stdout (2>&1) */
    bproc_config_t cfg;
    bproc_config_init(&cfg);
    cfg.stdio.out = bproc_redirect_file(tmp_path, false);
    cfg.stdio.err = bproc_redirect_stderr_to_stdout();

    int ec = -1;
    CHECK(bproc_system_shell("printf 'OUT_LINE\\n'; printf 'ERR_LINE\\n' >&2; exit 7", &cfg, &ec, &err));
    CHECK(ec == 7);

    /* Append mode on file redirection */
    cfg.stdio.out = bproc_redirect_file(tmp_path, true);
    cfg.stdio.err = bproc_redirect_null();
    CHECK(bproc_system_shell("printf 'APPENDED\\n'; printf 'HIDDEN\\n' >&2", &cfg, &ec, &err));
    CHECK(ec == 0);

    /* Verify file contents by feeding file as stdin to `cat` over a bproc_pipe_t */
    bproc_pipe_t out_pipe;
    CHECK(bproc_pipe_open(&out_pipe, &err));
    bproc_config_init(&cfg);
    cfg.stdio.in  = bproc_redirect_file(tmp_path, false);
    cfg.stdio.out = bproc_redirect_pipe_write(&out_pipe, true);

    bproc_child_t c;
    const char *cat_argv[] = { "cat", NULL };
    CHECK(bproc_launch(&c, "cat", cat_argv, &cfg, &err));
    size_t out_len = 0;
    char *read_back = bproc_pipe_read_all(&out_pipe, &out_len, &err);
    bproc_pipe_close(&out_pipe);
    CHECK(bproc_wait(&c, &err) && bproc_exit_code(&c) == 0);
    CHECK_STR(read_back, "OUT_LINE\nERR_LINE\nAPPENDED\n");
    free(read_back);
    bproc_child_free(&c);
    unlink(tmp_path);
}

static void test_wait_for_signals_and_process_groups(void) {
    int err = 0;

    /* 1. wait_for timeout followed by graceful request_exit (SIGTERM caught by shell trap) */
    bproc_pipe_t ready_pipe;
    CHECK(bproc_pipe_open(&ready_pipe, &err));

    bproc_config_t cfg;
    bproc_config_init(&cfg);
    cfg.stdio.out = bproc_redirect_pipe_write(&ready_pipe, true);

    bproc_child_t c;
    CHECK(bproc_launch_shell(
        &c,
        "trap 'exit 42' TERM; printf 'R'; exec >/dev/null; while :; do sleep 1; done",
        &cfg, &err));

    /* Wait until child has installed trap and printed 'R' */
    char rch = 0;
    size_t nr = 0;
    CHECK(bproc_pipe_read(&ready_pipe, &rch, 1, &nr, &err) && nr == 1 && rch == 'R');
    bproc_pipe_close(&ready_pipe);

    bool exited = true;
    CHECK(bproc_wait_for(&c, 25, &exited, &err) && !exited);
    CHECK(bproc_running(&c, &err));

    CHECK(bproc_request_exit(&c, &err));
    CHECK(bproc_wait_for(&c, 3000, &exited, &err) && exited);
    CHECK(bproc_exited_normally(&c) && bproc_exit_code(&c) == 42);
    bproc_child_free(&c);

    /* 2. Forceful terminate (SIGKILL) */
    CHECK(bproc_launch_shell(&c, "sleep 30", NULL, &err));
    CHECK(bproc_terminate(&c, &err));
    CHECK(!bproc_exited_normally(&c) && bproc_term_signal(&c) == SIGKILL);
    bproc_child_free(&c);

    /* 3. Process group: spawn 2 children into one group and terminate entire group */
    bproc_group_t grp;
    bproc_group_init(&grp);
    bproc_config_init(&cfg);
    cfg.group = &grp;

    bproc_child_t g1, g2;
    CHECK(bproc_launch_shell(&g1, "sleep 30", &cfg, &err));
    CHECK(bproc_launch_shell(&g2, "sleep 30", &cfg, &err));
    CHECK(bproc_group_valid(&grp));
    CHECK(bproc_group_has(&grp, bproc_id(&g1)));
    CHECK(bproc_group_has(&grp, bproc_id(&g2)));

    /* Detach individual handles since group will terminate & reap them */
    bproc_detach(&g1);
    bproc_detach(&g2);
    CHECK(bproc_group_terminate(&grp, &err) && err == 0);
    bproc_group_free(&grp);
}

static void test_large_capture_nosigpipe_spawn_and_pipeline(void) {
    int err = 0;

    /* 1. Large 256 KB stdin -> stdout capture (would deadlock without multiplexed poll()) */
    size_t big_len = 256u * 1024u;
    char *big_in = (char *)malloc(big_len);
    CHECK(big_in != NULL);
    for (size_t i = 0; i < big_len; ++i) {
        big_in[i] = (char)('a' + (i % 26u));
    }

    bproc_capture_result_t cap;
    const char *cat_av[] = { "cat", NULL };
    CHECK(bproc_capture("cat", cat_av, NULL, big_in, big_len, &cap, &err));
    CHECK(cap.exit_code == 0 && cap.stdout_len == big_len);
    CHECK(memcmp(cap.stdout_data, big_in, big_len) == 0);
    bproc_capture_result_free(&cap);

    /* 2. Child exits immediately without reading 256 KB stdin => must NOT crash parent with SIGPIPE */
    const char *true_av[] = { "true", NULL };
    CHECK(bproc_capture("true", true_av, NULL, big_in, big_len, &cap, &err));
    CHECK(cap.exit_code == 0);
    bproc_capture_result_free(&cap);
    free(big_in);

    /* 3. Detached zombie-free double-fork spawn */
    char marker[128];
    snprintf(marker, sizeof(marker), "/tmp/bproc_spawn_%d.ok", (int)getpid());
    unlink(marker);

    char cmd[256];
    snprintf(cmd, sizeof(cmd), "printf 'ok' > '%s'", marker);
    const char *sh = bproc_shell_path();
    const char *sh_av[] = { sh, "-c", cmd, NULL };
    CHECK(bproc_spawn(sh, sh_av, NULL, &err) && err == 0);

    /* Poll briefly for detached grandchild to create marker file */
    bool seen = false;
    for (int tries = 0; tries < 100; ++tries) {
        if (access(marker, F_OK) == 0) { seen = true; break; }
        struct timespec ts = { 0, 10 * 1000 * 1000L };
        nanosleep(&ts, NULL);
    }
    CHECK(seen);
    unlink(marker);

    /* Invalid spawn binary still reports ENOENT synchronously! */
    bproc_config_t no_path_cfg;
    bproc_config_init(&no_path_cfg);
    no_path_cfg.search_path = false;
    CHECK(!bproc_spawn("/missing/spawn/binary_xyz", NULL, &no_path_cfg, &err) && err == ENOENT);

    /* 4. 3-stage pipeline: printf "cherry\napple\nbanana\n" | sort | tr 'a-z' 'A-Z' */
    bproc_pipe_t pipe_out;
    CHECK(bproc_pipe_open(&pipe_out, &err));

    const char *s1_av[] = { "printf", "cherry\\napple\\nbanana\\n", NULL };
    const char *s2_av[] = { "sort", NULL };
    const char *s3_av[] = { "tr", "a-z", "A-Z", NULL };

    bproc_pipeline_stage_t stages[3];
    memset(stages, 0, sizeof(stages));
    stages[0].exe = "printf"; stages[0].argv = s1_av; stages[0].search_path = true;
    stages[1].exe = "sort";   stages[1].argv = s2_av; stages[1].search_path = true;
    stages[2].exe = "tr";     stages[2].argv = s3_av; stages[2].search_path = true;

    bproc_stdio_t outer;
    outer.in  = bproc_redirect_null();
    outer.out = bproc_redirect_pipe_write(&pipe_out, true);
    outer.err = bproc_redirect_inherit();

    int codes[3] = { -1, -1, -1 };
    int last_ec = -1;
    CHECK(bproc_pipeline(stages, 3, &outer, codes, &last_ec, &err));
    CHECK(codes[0] == 0 && codes[1] == 0 && codes[2] == 0 && last_ec == 0);

    size_t plen = 0;
    char *pout = bproc_pipe_read_all(&pipe_out, &plen, &err);
    bproc_pipe_close(&pipe_out);
    CHECK_STR(pout, "APPLE\nBANANA\nCHERRY\n");
    free(pout);
}

int main(void) {
    test_env_and_search_path();
    test_exec_error_propagation_and_start_dir();
    test_pipes_file_redirection_and_merged_stderr();
    test_wait_for_signals_and_process_groups();
    test_large_capture_nosigpipe_spawn_and_pipeline();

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
