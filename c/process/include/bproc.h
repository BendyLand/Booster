/*
 * bproc.h - Pure C Port of Boost.Process (v1 + v2 feature parity)
 *
 * Recreates Boost.Process in pure ISO C11 + POSIX.1-2008:
 *   1. Environment & Executable Discovery:
 *      this_process::get_id, mutable environment block (bproc_env_t),
 *      search_path (PATH lookup), shell path discovery.
 *   2. Communication Pipes & Stdio Redirection (process_stdio):
 *      bproc_pipe_t (CLOEXEC-safe OS pipes), redirect to inherit, /dev/null,
 *      close, file (truncate/append), pipe, raw fd, or merged 2>&1 / 1>&2.
 *   3. Child Lifecycle & Boost.Process v2 Three-Tier Signaling:
 *      Synchronous exec-failure reporting via FD_CLOEXEC error pipe,
 *      start_dir, resource limits, extra-fd closing, running(), wait(),
 *      wait_for(timeout_ms), interrupt (SIGINT), request_exit (SIGTERM),
 *      terminate (SIGKILL), detach(), and normalized/native exit codes.
 *   4. Process Groups & High-Level Execution:
 *      bproc_group_t (POSIX pgid management + group-wide signaling/waiting),
 *      bproc_system, zombie-free double-fork bproc_spawn, deadlock-free
 *      poll()-multiplexed bproc_capture, and multi-stage bproc_pipeline.
 */

#ifndef BPROC_H_INCLUDED
#define BPROC_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BPROC_API
#  if defined(BPROC_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BPROC_API static __attribute__((unused))
#    else
#      define BPROC_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BPROC_SHARED_BUILD)
#      define BPROC_API __declspec(dllexport)
#    elif defined(BPROC_SHARED)
#      define BPROC_API __declspec(dllimport)
#    else
#      define BPROC_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BPROC_API __attribute__((visibility("default")))
#  else
#    define BPROC_API
#  endif
#endif

typedef int bproc_pid_t;

/* Error codes: 0 = success, >0 = POSIX errno value */
BPROC_API const char *bproc_strerror(int err_code);

/* =========================================================================
 * 1. Environment & Executable Discovery (environment.hpp / search_path.hpp)
 * ========================================================================= */
typedef struct bproc_env {
    char **entries; /* Array of "KEY=VALUE" strings, NULL-terminated */
    size_t count;
    size_t cap;
} bproc_env_t;

BPROC_API bproc_pid_t bproc_this_id(void);
BPROC_API const char *bproc_shell_path(void);

/* Searches `PATH` (or `custom_path` if non-NULL) for executable `filename`.
 * Returns newly malloc'd absolute/resolved path, or NULL if not found. */
BPROC_API char *bproc_search_path(const char *filename, const char *custom_path);

BPROC_API bool        bproc_env_init_empty(bproc_env_t *env);
BPROC_API bool        bproc_env_init_current(bproc_env_t *env);
BPROC_API bool        bproc_env_clone(bproc_env_t *dst, const bproc_env_t *src);
BPROC_API const char *bproc_env_get(const bproc_env_t *env, const char *key);
BPROC_API bool        bproc_env_set(bproc_env_t *env, const char *key, const char *value);
BPROC_API bool        bproc_env_unset(bproc_env_t *env, const char *key);
BPROC_API void        bproc_env_clear(bproc_env_t *env);
BPROC_API size_t      bproc_env_size(const bproc_env_t *env);
BPROC_API const char *bproc_env_at(const bproc_env_t *env, size_t index);
BPROC_API void        bproc_env_free(bproc_env_t *env);

/* =========================================================================
 * 2. Pipes & Stdio Redirection (pipe.hpp / v2/stdio.hpp)
 * ========================================================================= */
typedef struct bproc_pipe {
    int read_fd;
    int write_fd;
} bproc_pipe_t;

BPROC_API void  bproc_pipe_init(bproc_pipe_t *p);
BPROC_API bool  bproc_pipe_open(bproc_pipe_t *p, int *out_err);
BPROC_API bool  bproc_pipe_read(bproc_pipe_t *p, void *buf, size_t count, size_t *out_read, int *out_err);
BPROC_API char *bproc_pipe_read_all(bproc_pipe_t *p, size_t *out_len, int *out_err);
BPROC_API bool  bproc_pipe_write(bproc_pipe_t *p, const void *buf, size_t count, size_t *out_written, int *out_err);
BPROC_API bool  bproc_pipe_write_all(bproc_pipe_t *p, const void *buf, size_t count, int *out_err);
BPROC_API void  bproc_pipe_close_read(bproc_pipe_t *p);
BPROC_API void  bproc_pipe_close_write(bproc_pipe_t *p);
BPROC_API void  bproc_pipe_close(bproc_pipe_t *p);
BPROC_API bool  bproc_pipe_is_open(const bproc_pipe_t *p);

typedef enum bproc_redirect_kind {
    BPROC_REDIR_INHERIT = 0,
    BPROC_REDIR_NULL,
    BPROC_REDIR_CLOSE,
    BPROC_REDIR_FD,
    BPROC_REDIR_FILE,
    BPROC_REDIR_PIPE_READ,
    BPROC_REDIR_PIPE_WRITE,
    BPROC_REDIR_MERGE_STDOUT, /* For stderr: 2>&1 */
    BPROC_REDIR_MERGE_STDERR  /* For stdout: 1>&2 */
} bproc_redirect_kind_t;

typedef struct bproc_redirect {
    bproc_redirect_kind_t kind;
    int                   fd;
    const char           *file_path;
    bproc_pipe_t         *pipe;
    bool                  append;
    bool                  auto_close_parent_end;
} bproc_redirect_t;

typedef struct bproc_stdio {
    bproc_redirect_t in;
    bproc_redirect_t out;
    bproc_redirect_t err;
} bproc_stdio_t;

BPROC_API bproc_redirect_t bproc_redirect_inherit(void);
BPROC_API bproc_redirect_t bproc_redirect_null(void);
BPROC_API bproc_redirect_t bproc_redirect_close(void);
BPROC_API bproc_redirect_t bproc_redirect_fd(int fd);
BPROC_API bproc_redirect_t bproc_redirect_file(const char *path, bool append);
BPROC_API bproc_redirect_t bproc_redirect_pipe_read(bproc_pipe_t *p, bool auto_close_parent_read);
BPROC_API bproc_redirect_t bproc_redirect_pipe_write(bproc_pipe_t *p, bool auto_close_parent_write);
BPROC_API bproc_redirect_t bproc_redirect_stderr_to_stdout(void);
BPROC_API bproc_redirect_t bproc_redirect_stdout_to_stderr(void);

/* =========================================================================
 * 3. Process Groups, Launch Configuration & Child Handle
 * ========================================================================= */
typedef struct bproc_group {
    bproc_pid_t  pgid;
    bproc_pid_t *pids;
    size_t       count;
    size_t       cap;
    bool         attached;
} bproc_group_t;

BPROC_API void        bproc_group_init(bproc_group_t *g);
BPROC_API bproc_pid_t bproc_group_id(const bproc_group_t *g);
BPROC_API bool        bproc_group_valid(const bproc_group_t *g);
BPROC_API bool        bproc_group_has(const bproc_group_t *g, bproc_pid_t pid);
BPROC_API bool        bproc_group_request_exit(bproc_group_t *g, int *out_err);
BPROC_API bool        bproc_group_terminate(bproc_group_t *g, int *out_err);
BPROC_API bool        bproc_group_wait(bproc_group_t *g, int *out_err);
BPROC_API bool        bproc_group_wait_for(bproc_group_t *g, uint64_t timeout_ms, bool *out_all_exited, int *out_err);
BPROC_API void        bproc_group_detach(bproc_group_t *g);
BPROC_API void        bproc_group_free(bproc_group_t *g);

typedef struct bproc_limits {
    uint64_t max_cpu_seconds; /* 0 = unchanged */
    uint64_t max_as_bytes;    /* 0 = unchanged (RLIMIT_AS) */
    uint64_t max_open_files;  /* 0 = unchanged (RLIMIT_NOFILE) */
} bproc_limits_t;

typedef struct bproc_config {
    bproc_stdio_t       stdio;
    const bproc_env_t  *env;             /* NULL => inherit current environment */
    const char         *start_dir;       /* NULL => inherit current directory   */
    bproc_group_t      *group;           /* Optional process group to join      */
    bproc_limits_t      limits;          /* Optional POSIX rlimits              */
    bool                search_path;     /* true => resolve bare exe via PATH   */
    bool                close_extra_fds; /* true => close all fds >= 3 in child */
    bool                new_session;     /* true => setsid() in child           */
} bproc_config_t;

BPROC_API void bproc_config_init(bproc_config_t *cfg);

typedef struct bproc_child {
    bproc_pid_t pid;
    int         native_status;
    int         exit_code;
    int         term_sig;
    bool        attached;
    bool        reaped;
    bool        exited_normally;
} bproc_child_t;

BPROC_API void bproc_child_init(bproc_child_t *c);

/* Launches `exe` with NULL-terminated `argv` (if `argv` is NULL, defaults to `{exe, NULL}`). */
BPROC_API bool bproc_launch(
    bproc_child_t        *out_child,
    const char           *exe,
    const char *const    *argv,
    const bproc_config_t *cfg, /* NULL => default config */
    int                  *out_err);

/* Launches `shell_cmd` via `/bin/sh -c shell_cmd`. */
BPROC_API bool bproc_launch_shell(
    bproc_child_t        *out_child,
    const char           *shell_cmd,
    const bproc_config_t *cfg,
    int                  *out_err);

BPROC_API bool        bproc_valid(const bproc_child_t *c);
BPROC_API bproc_pid_t bproc_id(const bproc_child_t *c);
BPROC_API bool        bproc_running(bproc_child_t *c, int *out_err);
BPROC_API bool        bproc_wait(bproc_child_t *c, int *out_err);
BPROC_API bool        bproc_wait_for(bproc_child_t *c, uint64_t timeout_ms, bool *out_exited, int *out_err);

/* Boost.Process v2 three-tier process signaling */
BPROC_API bool bproc_interrupt(bproc_child_t *c, int *out_err);    /* SIGINT  */
BPROC_API bool bproc_request_exit(bproc_child_t *c, int *out_err); /* SIGTERM */
BPROC_API bool bproc_terminate(bproc_child_t *c, int *out_err);    /* SIGKILL + reap */

BPROC_API int  bproc_exit_code(const bproc_child_t *c);
BPROC_API int  bproc_native_exit_code(const bproc_child_t *c);
BPROC_API bool bproc_exited_normally(const bproc_child_t *c);
BPROC_API int  bproc_term_signal(const bproc_child_t *c);

BPROC_API void bproc_detach(bproc_child_t *c);
BPROC_API void bproc_child_free(bproc_child_t *c); /* Terminates & reaps if still attached */

/* =========================================================================
 * 4. High-Level Execution: system, spawn, capture & pipeline
 * ========================================================================= */
/* Synchronous launch + wait (boost::process::system / v2::execute) */
BPROC_API bool bproc_system(
    const char           *exe,
    const char *const    *argv,
    const bproc_config_t *cfg,
    int                  *out_exit_code,
    int                  *out_err);

BPROC_API bool bproc_system_shell(
    const char           *shell_cmd,
    const bproc_config_t *cfg,
    int                  *out_exit_code,
    int                  *out_err);

/* Detached background spawn (boost::process::spawn) using double-fork so
 * grandchildren never become defunct zombies, while still reporting exec errors! */
BPROC_API bool bproc_spawn(
    const char           *exe,
    const char *const    *argv,
    const bproc_config_t *cfg,
    int                  *out_err);

/* Deadlock-free poll()-multiplexed stdin feed + stdout/stderr capture */
typedef struct bproc_capture_result {
    char  *stdout_data;
    size_t stdout_len;
    char  *stderr_data;
    size_t stderr_len;
    int    exit_code;
    int    term_signal;
    bool   exited_normally;
} bproc_capture_result_t;

BPROC_API void bproc_capture_result_init(bproc_capture_result_t *res);
BPROC_API void bproc_capture_result_free(bproc_capture_result_t *res);

BPROC_API bool bproc_capture(
    const char             *exe,
    const char *const      *argv,
    const bproc_config_t   *cfg,
    const void             *stdin_data,
    size_t                  stdin_len,
    bproc_capture_result_t *out_result,
    int                    *out_err);

BPROC_API bool bproc_capture_shell(
    const char             *shell_cmd,
    const bproc_config_t   *cfg,
    const void             *stdin_data,
    size_t                  stdin_len,
    bproc_capture_result_t *out_result,
    int                    *out_err);

/* Multi-stage pipeline (`stage[0] | stage[1] | ... | stage[n-1]`) */
typedef struct bproc_pipeline_stage {
    const char        *exe;
    const char *const *argv;
    const bproc_env_t *env;
    const char        *start_dir;
    bool               search_path;
} bproc_pipeline_stage_t;

BPROC_API bool bproc_pipeline(
    const bproc_pipeline_stage_t *stages,
    size_t                        num_stages,
    const bproc_stdio_t          *outer_stdio,   /* Optional in for stage[0] & out/err for last */
    int                          *out_exit_codes,/* Optional array of length num_stages         */
    int                          *out_last_exit, /* Optional exit code of final stage           */
    int                          *out_err);

#ifdef __cplusplus
}
#endif

#endif /* BPROC_H_INCLUDED */
