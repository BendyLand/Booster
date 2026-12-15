/*
 * single_header/bproc.h - Single-Header Pure C Boost.Process Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file (before any system headers):
 *       #define BPROC_IMPLEMENTATION
 *       #include "bproc.h"
 *     In all other files:
 *       #include "bproc.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BPROC_HEADER_ONLY
 *       #include "bproc.h"
 */
#ifdef BPROC_HEADER_ONLY
#  ifndef BPROC_STATIC
#    define BPROC_STATIC
#  endif
#  ifndef BPROC_IMPLEMENTATION
#    define BPROC_IMPLEMENTATION
#  endif
#endif

#ifdef BPROC_IMPLEMENTATION
#  ifndef _XOPEN_SOURCE
#    define _XOPEN_SOURCE 700
#  endif
#  ifndef _DEFAULT_SOURCE
#    define _DEFAULT_SOURCE 1
#  endif
#endif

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

#ifdef BPROC_IMPLEMENTATION
#ifndef BPROC_IMPLEMENTATION_INCLUDED
#define BPROC_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BPROC_AMALGAMATED 1

/* --- Begin bproc_internal.h --- */
/*
 * bproc_internal.h - Internal POSIX helpers for pure C Boost.Process port
 */

#ifndef BPROC_INTERNAL_H_INCLUDED
#define BPROC_INTERNAL_H_INCLUDED

#ifndef _XOPEN_SOURCE
#  define _XOPEN_SOURCE 700
#endif
#ifndef _DEFAULT_SOURCE
#  define _DEFAULT_SOURCE 1
#endif


#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifndef BPROC_INTERNAL
#  if defined(BPROC_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BPROC_INTERNAL static __attribute__((unused))
#    else
#      define BPROC_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BPROC_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BPROC_INTERNAL
#  endif
#endif

extern char **environ;

static inline void bp_set_err(int *out_err, int code) {
    if (out_err) *out_err = code;
}

static inline bool bp_set_cloexec(int fd, bool enable) {
    int flags = fcntl(fd, F_GETFD);
    if (flags < 0) return false;
    int nflags = enable ? (flags | FD_CLOEXEC) : (flags & ~FD_CLOEXEC);
    return fcntl(fd, F_SETFD, nflags) == 0;
}

static inline bool bp_set_nonblock(int fd, bool enable) {
    int flags = fcntl(fd, F_GETFL);
    if (flags < 0) return false;
    int nflags = enable ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK);
    return fcntl(fd, F_SETFL, nflags) == 0;
}

/* Safe write avoiding fatal SIGPIPE on broken pipe without altering global sigaction */
BPROC_INTERNAL ssize_t bproc_priv_write_nosigpipe(int fd, const void *buf, size_t len);

#endif /* BPROC_INTERNAL_H_INCLUDED */
/* --- End bproc_internal.h --- */

/* --- Begin bproc_env.c --- */
/*
 * bproc_env.c - Environment management, process ID & executable PATH resolution
 *
 * Mirrors Boost.Process:
 *   - boost/process/environment.hpp & boost/process/v2/environment.hpp
 *   - boost/process/search_path.hpp
 *   - boost/process/shell.hpp
 */


BPROC_API const char *bproc_strerror(int err_code) {
    if (err_code == 0) return "Success";
    return strerror(err_code);
}

BPROC_API bproc_pid_t bproc_this_id(void) {
    return (bproc_pid_t)getpid();
}

BPROC_API const char *bproc_shell_path(void) {
    const char *sh = getenv("SHELL");
    if (sh && sh[0] != '\0' && access(sh, X_OK) == 0) {
        return sh;
    }
    return "/bin/sh";
}

static bool bp_is_executable_file(const char *path) {
    if (!path || path[0] == '\0') return false;
    struct stat sb;
    if (stat(path, &sb) != 0) return false;
    if (!S_ISREG(sb.st_mode)) return false;
    return access(path, X_OK) == 0;
}

BPROC_API char *bproc_search_path(const char *filename, const char *custom_path) {
    if (!filename || filename[0] == '\0') return NULL;

    /* If filename already contains '/', check it directly */
    if (strchr(filename, '/') != NULL) {
        if (!bp_is_executable_file(filename)) return NULL;
        size_t len = strlen(filename);
        char *cp = (char *)malloc(len + 1u);
        if (cp) memcpy(cp, filename, len + 1u);
        return cp;
    }

    const char *path_env = custom_path ? custom_path : getenv("PATH");
    if (!path_env) path_env = "/usr/local/bin:/usr/bin:/bin";

    size_t fn_len = strlen(filename);
    const char *p = path_env;
    for (;;) {
        const char *colon = strchr(p, ':');
        size_t dir_len = colon ? (size_t)(colon - p) : strlen(p);

        const char *dir_ptr = p;
        if (dir_len == 0) {
            dir_ptr = ".";
            dir_len = 1u;
        }

        bool has_sep = (dir_ptr[dir_len - 1u] == '/');
        size_t cand_len = dir_len + (has_sep ? 0u : 1u) + fn_len;
        char *cand = (char *)malloc(cand_len + 1u);
        if (!cand) return NULL;

        memcpy(cand, dir_ptr, dir_len);
        size_t off = dir_len;
        if (!has_sep) cand[off++] = '/';
        memcpy(cand + off, filename, fn_len);
        cand[cand_len] = '\0';

        if (bp_is_executable_file(cand)) {
            return cand;
        }
        free(cand);

        if (!colon) break;
        p = colon + 1;
    }
    return NULL;
}

/* -------------------------------------------------------------------------
 * Mutable Environment Block (bproc_env_t)
 * ------------------------------------------------------------------------- */
static bool bp_env_reserve(bproc_env_t *env, size_t need_entries) {
    /* Always keep 1 extra slot for trailing NULL */
    size_t need_cap = need_entries + 1u;
    if (need_cap <= env->cap && env->entries) return true;
    size_t ncap = env->cap ? env->cap * 2u : 16u;
    while (ncap < need_cap) ncap *= 2u;
    char **ne = (char **)realloc(env->entries, ncap * sizeof(char *));
    if (!ne) return false;
    env->entries = ne;
    env->cap = ncap;
    return true;
}

BPROC_API bool bproc_env_init_empty(bproc_env_t *env) {
    if (!env) return false;
    env->entries = NULL;
    env->count = 0;
    env->cap = 0;
    if (!bp_env_reserve(env, 0)) return false;
    env->entries[0] = NULL;
    return true;
}

BPROC_API bool bproc_env_init_current(bproc_env_t *env) {
    if (!bproc_env_init_empty(env)) return false;
    if (!environ) return true;

    size_t n = 0;
    while (environ[n]) n++;
    if (!bp_env_reserve(env, n)) {
        bproc_env_free(env);
        return false;
    }
    for (size_t i = 0; i < n; ++i) {
        size_t len = strlen(environ[i]);
        char *cp = (char *)malloc(len + 1u);
        if (!cp) {
            bproc_env_free(env);
            return false;
        }
        memcpy(cp, environ[i], len + 1u);
        env->entries[env->count++] = cp;
    }
    env->entries[env->count] = NULL;
    return true;
}

BPROC_API bool bproc_env_clone(bproc_env_t *dst, const bproc_env_t *src) {
    if (!dst || !src) return false;
    if (!bproc_env_init_empty(dst)) return false;
    if (!bp_env_reserve(dst, src->count)) {
        bproc_env_free(dst);
        return false;
    }
    for (size_t i = 0; i < src->count; ++i) {
        size_t len = strlen(src->entries[i]);
        char *cp = (char *)malloc(len + 1u);
        if (!cp) {
            bproc_env_free(dst);
            return false;
        }
        memcpy(cp, src->entries[i], len + 1u);
        dst->entries[dst->count++] = cp;
    }
    dst->entries[dst->count] = NULL;
    return true;
}

static ptrdiff_t bp_env_find_idx(const bproc_env_t *env, const char *key, size_t klen) {
    for (size_t i = 0; i < env->count; ++i) {
        const char *e = env->entries[i];
        if (strncmp(e, key, klen) == 0 && e[klen] == '=') {
            return (ptrdiff_t)i;
        }
    }
    return -1;
}

BPROC_API const char *bproc_env_get(const bproc_env_t *env, const char *key) {
    if (!env || !key || key[0] == '\0' || strchr(key, '=') != NULL) return NULL;
    size_t klen = strlen(key);
    ptrdiff_t idx = bp_env_find_idx(env, key, klen);
    if (idx < 0) return NULL;
    return env->entries[idx] + klen + 1u;
}

BPROC_API bool bproc_env_set(bproc_env_t *env, const char *key, const char *value) {
    if (!env || !key || key[0] == '\0' || strchr(key, '=') != NULL) return false;
    if (!value) value = "";

    size_t klen = strlen(key);
    size_t vlen = strlen(value);
    char *kv = (char *)malloc(klen + 1u + vlen + 1u);
    if (!kv) return false;
    memcpy(kv, key, klen);
    kv[klen] = '=';
    memcpy(kv + klen + 1u, value, vlen + 1u);

    ptrdiff_t idx = bp_env_find_idx(env, key, klen);
    if (idx >= 0) {
        free(env->entries[idx]);
        env->entries[idx] = kv;
        return true;
    }

    if (!bp_env_reserve(env, env->count + 1u)) {
        free(kv);
        return false;
    }
    env->entries[env->count++] = kv;
    env->entries[env->count] = NULL;
    return true;
}

BPROC_API bool bproc_env_unset(bproc_env_t *env, const char *key) {
    if (!env || !key || key[0] == '\0') return false;
    size_t klen = strlen(key);
    ptrdiff_t idx = bp_env_find_idx(env, key, klen);
    if (idx < 0) return true;
    free(env->entries[idx]);
    for (size_t i = (size_t)idx; i + 1u < env->count; ++i) {
        env->entries[i] = env->entries[i + 1u];
    }
    env->count--;
    env->entries[env->count] = NULL;
    return true;
}

BPROC_API void bproc_env_clear(bproc_env_t *env) {
    if (!env || !env->entries) return;
    for (size_t i = 0; i < env->count; ++i) {
        free(env->entries[i]);
    }
    env->count = 0;
    env->entries[0] = NULL;
}

BPROC_API size_t bproc_env_size(const bproc_env_t *env) {
    return env ? env->count : 0;
}

BPROC_API const char *bproc_env_at(const bproc_env_t *env, size_t index) {
    if (!env || index >= env->count) return NULL;
    return env->entries[index];
}

BPROC_API void bproc_env_free(bproc_env_t *env) {
    if (!env) return;
    bproc_env_clear(env);
    free(env->entries);
    env->entries = NULL;
    env->cap = 0;
}
/* --- End bproc_env.c --- */

/* --- Begin bproc_pipe.c --- */
/*
 * bproc_pipe.c - OS pipes, SIGPIPE-safe pipe I/O & stdio redirection builders
 *
 * Mirrors Boost.Process:
 *   - boost/process/pipe.hpp
 *   - boost/process/v2/stdio.hpp
 */


BPROC_INTERNAL ssize_t bproc_priv_write_nosigpipe(int fd, const void *buf, size_t len) {
    sigset_t pipe_set, old_set, pending_before;
    sigemptyset(&pipe_set);
    sigaddset(&pipe_set, SIGPIPE);
    sigemptyset(&pending_before);
    (void)sigpending(&pending_before);
    bool was_pending = sigismember(&pending_before, SIGPIPE) == 1;

    bool blocked_here = false;
    if (sigprocmask(SIG_BLOCK, &pipe_set, &old_set) == 0) {
        blocked_here = (sigismember(&old_set, SIGPIPE) == 0);
    }

    ssize_t rc;
    do {
        rc = write(fd, buf, len);
    } while (rc < 0 && errno == EINTR);
    int saved_err = errno;

    if (blocked_here) {
        if (rc < 0 && saved_err == EPIPE && !was_pending) {
            struct timespec ts = { 0, 0 };
            (void)sigtimedwait(&pipe_set, NULL, &ts);
        }
        (void)sigprocmask(SIG_SETMASK, &old_set, NULL);
    }

    errno = saved_err;
    return rc;
}

BPROC_API void bproc_pipe_init(bproc_pipe_t *p) {
    if (!p) return;
    p->read_fd = -1;
    p->write_fd = -1;
}

BPROC_API bool bproc_pipe_open(bproc_pipe_t *p, int *out_err) {
    if (!p) {
        bp_set_err(out_err, EINVAL);
        return false;
    }
    int fds[2];
    if (pipe(fds) != 0) {
        bp_set_err(out_err, errno);
        return false;
    }
    (void)bp_set_cloexec(fds[0], true);
    (void)bp_set_cloexec(fds[1], true);
    p->read_fd = fds[0];
    p->write_fd = fds[1];
    bp_set_err(out_err, 0);
    return true;
}

BPROC_API void bproc_pipe_close_read(bproc_pipe_t *p) {
    if (p && p->read_fd >= 0) {
        close(p->read_fd);
        p->read_fd = -1;
    }
}

BPROC_API void bproc_pipe_close_write(bproc_pipe_t *p) {
    if (p && p->write_fd >= 0) {
        close(p->write_fd);
        p->write_fd = -1;
    }
}

BPROC_API void bproc_pipe_close(bproc_pipe_t *p) {
    bproc_pipe_close_read(p);
    bproc_pipe_close_write(p);
}

BPROC_API bool bproc_pipe_is_open(const bproc_pipe_t *p) {
    return p && (p->read_fd >= 0 || p->write_fd >= 0);
}

BPROC_API bool bproc_pipe_read(bproc_pipe_t *p, void *buf, size_t count, size_t *out_read, int *out_err) {
    if (out_read) *out_read = 0;
    if (!p || p->read_fd < 0 || (count > 0 && !buf)) {
        bp_set_err(out_err, EINVAL);
        return false;
    }
    ssize_t r;
    do {
        r = read(p->read_fd, buf, count);
    } while (r < 0 && errno == EINTR);
    if (r < 0) {
        bp_set_err(out_err, errno);
        return false;
    }
    if (out_read) *out_read = (size_t)r;
    bp_set_err(out_err, 0);
    return true;
}

BPROC_API char *bproc_pipe_read_all(bproc_pipe_t *p, size_t *out_len, int *out_err) {
    if (out_len) *out_len = 0;
    if (!p || p->read_fd < 0) {
        bp_set_err(out_err, EINVAL);
        return NULL;
    }

    size_t cap = 4096u;
    size_t len = 0;
    char *buf = (char *)malloc(cap);
    if (!buf) {
        bp_set_err(out_err, ENOMEM);
        return NULL;
    }

    for (;;) {
        if (len + 1u >= cap) {
            cap *= 2u;
            char *nb = (char *)realloc(buf, cap);
            if (!nb) {
                free(buf);
                bp_set_err(out_err, ENOMEM);
                return NULL;
            }
            buf = nb;
        }
        size_t got = 0;
        if (!bproc_pipe_read(p, buf + len, cap - 1u - len, &got, out_err)) {
            free(buf);
            return NULL;
        }
        if (got == 0) break;
        len += got;
    }

    buf[len] = '\0';
    if (out_len) *out_len = len;
    bp_set_err(out_err, 0);
    return buf;
}

BPROC_API bool bproc_pipe_write(bproc_pipe_t *p, const void *buf, size_t count, size_t *out_written, int *out_err) {
    if (out_written) *out_written = 0;
    if (!p || p->write_fd < 0 || (count > 0 && !buf)) {
        bp_set_err(out_err, EINVAL);
        return false;
    }
    ssize_t w = bproc_priv_write_nosigpipe(p->write_fd, buf, count);
    if (w < 0) {
        bp_set_err(out_err, errno);
        return false;
    }
    if (out_written) *out_written = (size_t)w;
    bp_set_err(out_err, 0);
    return true;
}

BPROC_API bool bproc_pipe_write_all(bproc_pipe_t *p, const void *buf, size_t count, int *out_err) {
    if (!p || p->write_fd < 0 || (count > 0 && !buf)) {
        bp_set_err(out_err, EINVAL);
        return false;
    }
    const uint8_t *ptr = (const uint8_t *)buf;
    size_t total = 0;
    while (total < count) {
        size_t w = 0;
        if (!bproc_pipe_write(p, ptr + total, count - total, &w, out_err)) {
            return false;
        }
        total += w;
    }
    bp_set_err(out_err, 0);
    return true;
}

/* -------------------------------------------------------------------------
 * Redirection & Config Initializers
 * ------------------------------------------------------------------------- */
BPROC_API bproc_redirect_t bproc_redirect_inherit(void) {
    bproc_redirect_t r;
    memset(&r, 0, sizeof(r));
    r.kind = BPROC_REDIR_INHERIT;
    r.fd = -1;
    return r;
}

BPROC_API bproc_redirect_t bproc_redirect_null(void) {
    bproc_redirect_t r = bproc_redirect_inherit();
    r.kind = BPROC_REDIR_NULL;
    return r;
}

BPROC_API bproc_redirect_t bproc_redirect_close(void) {
    bproc_redirect_t r = bproc_redirect_inherit();
    r.kind = BPROC_REDIR_CLOSE;
    return r;
}

BPROC_API bproc_redirect_t bproc_redirect_fd(int fd) {
    bproc_redirect_t r = bproc_redirect_inherit();
    r.kind = BPROC_REDIR_FD;
    r.fd = fd;
    return r;
}

BPROC_API bproc_redirect_t bproc_redirect_file(const char *path, bool append) {
    bproc_redirect_t r = bproc_redirect_inherit();
    r.kind = BPROC_REDIR_FILE;
    r.file_path = path;
    r.append = append;
    return r;
}

BPROC_API bproc_redirect_t bproc_redirect_pipe_read(bproc_pipe_t *p, bool auto_close_parent_read) {
    bproc_redirect_t r = bproc_redirect_inherit();
    r.kind = BPROC_REDIR_PIPE_READ;
    r.pipe = p;
    r.auto_close_parent_end = auto_close_parent_read;
    return r;
}

BPROC_API bproc_redirect_t bproc_redirect_pipe_write(bproc_pipe_t *p, bool auto_close_parent_write) {
    bproc_redirect_t r = bproc_redirect_inherit();
    r.kind = BPROC_REDIR_PIPE_WRITE;
    r.pipe = p;
    r.auto_close_parent_end = auto_close_parent_write;
    return r;
}

BPROC_API bproc_redirect_t bproc_redirect_stderr_to_stdout(void) {
    bproc_redirect_t r = bproc_redirect_inherit();
    r.kind = BPROC_REDIR_MERGE_STDOUT;
    return r;
}

BPROC_API bproc_redirect_t bproc_redirect_stdout_to_stderr(void) {
    bproc_redirect_t r = bproc_redirect_inherit();
    r.kind = BPROC_REDIR_MERGE_STDERR;
    return r;
}

BPROC_API void bproc_config_init(bproc_config_t *cfg) {
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->stdio.in  = bproc_redirect_inherit();
    cfg->stdio.out = bproc_redirect_inherit();
    cfg->stdio.err = bproc_redirect_inherit();
    cfg->search_path = true; /* Match Boost convenient executable resolution */
}
/* --- End bproc_pipe.c --- */

/* --- Begin bproc_process.c --- */
/*
 * bproc_process.c - Process launcher, lifecycle, signaling, groups, capture & pipelines
 *
 * Mirrors Boost.Process v1 + v2:
 *   - FD_CLOEXEC exec-error pipe propagation
 *   - child / v2::process lifecycle, wait_for, interrupt/request_exit/terminate
 *   - boost::process::group (POSIX pgid management)
 *   - system, double-fork zombie-free spawn, poll()-multiplexed capture, pipeline
 */


static uint64_t bp_monotonic_ms(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
}

static void bp_sleep_ms(uint64_t ms) {
    struct timespec req;
    req.tv_sec  = (time_t)(ms / 1000ULL);
    req.tv_nsec = (long)((ms % 1000ULL) * 1000000ULL);
    while (nanosleep(&req, &req) != 0 && errno == EINTR) {
        /* retry remaining */
    }
}

static void bp_decode_wait_status(bproc_child_t *c, int status) {
    c->native_status = status;
    c->reaped = true;
    if (WIFEXITED(status)) {
        c->exited_normally = true;
        c->exit_code = WEXITSTATUS(status);
        c->term_sig = 0;
    } else if (WIFSIGNALED(status)) {
        c->exited_normally = false;
        c->term_sig = WTERMSIG(status);
        c->exit_code = 128 + c->term_sig;
    } else {
        c->exited_normally = false;
        c->term_sig = 0;
        c->exit_code = -1;
    }
}

/* -------------------------------------------------------------------------
 * Process Group Management (boost::process::group)
 * ------------------------------------------------------------------------- */
BPROC_API void bproc_group_init(bproc_group_t *g) {
    if (!g) return;
    g->pgid = 0;
    g->pids = NULL;
    g->count = 0;
    g->cap = 0;
    g->attached = false;
}

static bool bp_group_track_pid(bproc_group_t *g, bproc_pid_t pid) {
    if (g->count == g->cap) {
        size_t ncap = g->cap ? g->cap * 2u : 8u;
        bproc_pid_t *np = (bproc_pid_t *)realloc(g->pids, ncap * sizeof(bproc_pid_t));
        if (!np) return false;
        g->pids = np;
        g->cap = ncap;
    }
    g->pids[g->count++] = pid;
    if (g->pgid <= 0) {
        g->pgid = pid;
    }
    g->attached = true;
    return true;
}

BPROC_API bproc_pid_t bproc_group_id(const bproc_group_t *g) {
    return g ? g->pgid : 0;
}

BPROC_API bool bproc_group_valid(const bproc_group_t *g) {
    return g && g->pgid > 0 && g->attached;
}

BPROC_API bool bproc_group_has(const bproc_group_t *g, bproc_pid_t pid) {
    if (!g || pid <= 0) return false;
    for (size_t i = 0; i < g->count; ++i) {
        if (g->pids[i] == pid) return true;
    }
    return getpgid((pid_t)pid) == (pid_t)g->pgid;
}

BPROC_API bool bproc_group_request_exit(bproc_group_t *g, int *out_err) {
    if (!bproc_group_valid(g)) {
        bp_set_err(out_err, EINVAL);
        return false;
    }
    if (kill(-(pid_t)g->pgid, SIGTERM) != 0 && errno != ESRCH) {
        bp_set_err(out_err, errno);
        return false;
    }
    bp_set_err(out_err, 0);
    return true;
}

BPROC_API bool bproc_group_terminate(bproc_group_t *g, int *out_err) {
    if (!bproc_group_valid(g)) {
        bp_set_err(out_err, EINVAL);
        return false;
    }
    if (kill(-(pid_t)g->pgid, SIGKILL) != 0 && errno != ESRCH) {
        bp_set_err(out_err, errno);
        return false;
    }
    for (size_t i = 0; i < g->count; ++i) {
        if (g->pids[i] > 0) {
            int st = 0;
            while (waitpid((pid_t)g->pids[i], &st, 0) < 0 && errno == EINTR) {}
            g->pids[i] = 0;
        }
    }
    g->attached = false;
    bp_set_err(out_err, 0);
    return true;
}

BPROC_API bool bproc_group_wait(bproc_group_t *g, int *out_err) {
    if (!g) {
        bp_set_err(out_err, EINVAL);
        return false;
    }
    for (size_t i = 0; i < g->count; ++i) {
        if (g->pids[i] > 0) {
            int st = 0;
            pid_t r;
            do {
                r = waitpid((pid_t)g->pids[i], &st, 0);
            } while (r < 0 && errno == EINTR);
            g->pids[i] = 0;
        }
    }
    g->attached = false;
    bp_set_err(out_err, 0);
    return true;
}

BPROC_API bool bproc_group_wait_for(bproc_group_t *g, uint64_t timeout_ms, bool *out_all_exited, int *out_err) {
    if (out_all_exited) *out_all_exited = false;
    if (!g) {
        bp_set_err(out_err, EINVAL);
        return false;
    }
    uint64_t start = bp_monotonic_ms();
    uint64_t sleep_step = 1ULL;
    for (;;) {
        size_t alive = 0;
        for (size_t i = 0; i < g->count; ++i) {
            if (g->pids[i] <= 0) continue;
            int st = 0;
            pid_t r = waitpid((pid_t)g->pids[i], &st, WNOHANG);
            if (r == (pid_t)g->pids[i] || (r < 0 && errno == ECHILD)) {
                g->pids[i] = 0;
            } else {
                alive++;
            }
        }
        if (alive == 0) {
            g->attached = false;
            if (out_all_exited) *out_all_exited = true;
            bp_set_err(out_err, 0);
            return true;
        }
        uint64_t elapsed = bp_monotonic_ms() - start;
        if (elapsed >= timeout_ms) {
            bp_set_err(out_err, 0);
            return true;
        }
        uint64_t rem = timeout_ms - elapsed;
        uint64_t wait_now = (sleep_step < rem) ? sleep_step : rem;
        bp_sleep_ms(wait_now);
        if (sleep_step < 16ULL) sleep_step *= 2ULL;
    }
}

BPROC_API void bproc_group_detach(bproc_group_t *g) {
    if (!g) return;
    g->attached = false;
}

BPROC_API void bproc_group_free(bproc_group_t *g) {
    if (!g) return;
    if (g->attached && g->pgid > 0) {
        (void)bproc_group_terminate(g, NULL);
    }
    free(g->pids);
    g->pids = NULL;
    g->count = 0;
    g->cap = 0;
    g->pgid = 0;
    g->attached = false;
}

/* -------------------------------------------------------------------------
 * Internal Child Execution Setup (runs post-fork before execve)
 * ------------------------------------------------------------------------- */
static void bp_child_fail_and_exit(int err_fd, int err_code) {
    if (err_code == 0) err_code = EIO;
    ssize_t unused = write(err_fd, &err_code, sizeof(err_code));
    (void)unused;
    _exit(127);
}

static int bp_prepare_target_fd(const bproc_redirect_t *r, bool is_input, int *out_err) {
    *out_err = 0;
    int fd = -1;
    switch (r->kind) {
        case BPROC_REDIR_INHERIT:
        case BPROC_REDIR_CLOSE:
        case BPROC_REDIR_MERGE_STDOUT:
        case BPROC_REDIR_MERGE_STDERR:
            return -1;
        case BPROC_REDIR_NULL:
            fd = open("/dev/null", is_input ? O_RDONLY : O_WRONLY);
            if (fd < 0) { *out_err = errno; return -1; }
            break;
        case BPROC_REDIR_FD:
            if (r->fd < 0) { *out_err = EBADF; return -1; }
            fd = fcntl(r->fd, F_DUPFD, 3);
            if (fd < 0) { *out_err = errno; return -1; }
            break;
        case BPROC_REDIR_FILE: {
            if (!r->file_path) { *out_err = EINVAL; return -1; }
            int flags = is_input ? O_RDONLY : (O_WRONLY | O_CREAT | (r->append ? O_APPEND : O_TRUNC));
            fd = open(r->file_path, flags, 0666);
            if (fd < 0) { *out_err = errno; return -1; }
            break;
        }
        case BPROC_REDIR_PIPE_READ:
            if (!r->pipe || r->pipe->read_fd < 0) { *out_err = EBADF; return -1; }
            fd = fcntl(r->pipe->read_fd, F_DUPFD, 3);
            if (fd < 0) { *out_err = errno; return -1; }
            break;
        case BPROC_REDIR_PIPE_WRITE:
            if (!r->pipe || r->pipe->write_fd < 0) { *out_err = EBADF; return -1; }
            fd = fcntl(r->pipe->write_fd, F_DUPFD, 3);
            if (fd < 0) { *out_err = errno; return -1; }
            break;
    }

    /* Ensure target fd is >= 3 so dup2 onto 0/1/2 never clobbers another source fd */
    if (fd >= 0 && fd < 3) {
        int hi = fcntl(fd, F_DUPFD, 3);
        int e = errno;
        close(fd);
        if (hi < 0) { *out_err = e; return -1; }
        fd = hi;
    }
    return fd;
}

static void bp_exec_in_child(
    const char           *resolved_exe,
    char *const          *exec_argv,
    char *const          *exec_envp,
    const bproc_config_t *cfg,
    int                   err_write_fd)
{
    /* 1. Session or process-group setup */
    if (cfg->new_session) {
        if (setsid() < 0) bp_child_fail_and_exit(err_write_fd, errno);
    } else if (cfg->group) {
        pid_t target_pgid = (cfg->group->pgid > 0) ? (pid_t)cfg->group->pgid : 0;
        if (setpgid(0, target_pgid) != 0) {
            bp_child_fail_and_exit(err_write_fd, errno);
        }
    }

    /* 2. Starting directory */
    if (cfg->start_dir && cfg->start_dir[0] != '\0') {
        if (chdir(cfg->start_dir) != 0) {
            bp_child_fail_and_exit(err_write_fd, errno);
        }
    }

    /* 3. Optional resource limits */
    if (cfg->limits.max_cpu_seconds > 0) {
        struct rlimit rl;
        rl.rlim_cur = (rlim_t)cfg->limits.max_cpu_seconds;
        rl.rlim_max = (rlim_t)cfg->limits.max_cpu_seconds;
        if (setrlimit(RLIMIT_CPU, &rl) != 0) bp_child_fail_and_exit(err_write_fd, errno);
    }
    if (cfg->limits.max_as_bytes > 0) {
        struct rlimit rl;
        rl.rlim_cur = (rlim_t)cfg->limits.max_as_bytes;
        rl.rlim_max = (rlim_t)cfg->limits.max_as_bytes;
        if (setrlimit(RLIMIT_AS, &rl) != 0) bp_child_fail_and_exit(err_write_fd, errno);
    }

    /* 4. Stdio redirections */
    const bproc_redirect_t *redirs[3] = { &cfg->stdio.in, &cfg->stdio.out, &cfg->stdio.err };
    int targets[3] = { -1, -1, -1 };
    for (int i = 0; i < 3; ++i) {
        int r_err = 0;
        targets[i] = bp_prepare_target_fd(redirs[i], i == 0, &r_err);
        if (r_err != 0) bp_child_fail_and_exit(err_write_fd, r_err);
    }

    /* Close unused opposite ends of redirected pipes in child */
    for (int i = 0; i < 3; ++i) {
        if (redirs[i]->kind == BPROC_REDIR_PIPE_READ && redirs[i]->pipe && redirs[i]->pipe->write_fd >= 0) {
            close(redirs[i]->pipe->write_fd);
        } else if (redirs[i]->kind == BPROC_REDIR_PIPE_WRITE && redirs[i]->pipe && redirs[i]->pipe->read_fd >= 0) {
            close(redirs[i]->pipe->read_fd);
        }
    }

    for (int i = 0; i < 3; ++i) {
        if (redirs[i]->kind == BPROC_REDIR_CLOSE) {
            close(i);
        } else if (targets[i] >= 0) {
            if (dup2(targets[i], i) < 0) bp_child_fail_and_exit(err_write_fd, errno);
            close(targets[i]);
            (void)bp_set_cloexec(i, false);
        }
    }

    if (cfg->stdio.err.kind == BPROC_REDIR_MERGE_STDOUT) {
        if (dup2(STDOUT_FILENO, STDERR_FILENO) < 0) bp_child_fail_and_exit(err_write_fd, errno);
    }
    if (cfg->stdio.out.kind == BPROC_REDIR_MERGE_STDERR) {
        if (dup2(STDERR_FILENO, STDOUT_FILENO) < 0) bp_child_fail_and_exit(err_write_fd, errno);
    }

    /* 5. Close extra fds >= 3 if requested (preserving err_write_fd which has FD_CLOEXEC) */
    if (cfg->close_extra_fds) {
        long open_max = sysconf(_SC_OPEN_MAX);
        if (open_max < 0 || open_max > 4096L) open_max = 4096L;
        for (int fd = 3; fd < (int)open_max; ++fd) {
            if (fd != err_write_fd) close(fd);
        }
    }

    if (cfg->limits.max_open_files > 0) {
        struct rlimit rl;
        rl.rlim_cur = (rlim_t)cfg->limits.max_open_files;
        rl.rlim_max = (rlim_t)cfg->limits.max_open_files;
        if (setrlimit(RLIMIT_NOFILE, &rl) != 0) bp_child_fail_and_exit(err_write_fd, errno);
    }

    /* Reset SIGPIPE to SIG_DFL for standard UNIX child semantics */
    signal(SIGPIPE, SIG_DFL);

    execve(resolved_exe, exec_argv, exec_envp);
    bp_child_fail_and_exit(err_write_fd, errno);
}

static void bp_close_parent_pipe_ends(const bproc_config_t *cfg) {
    const bproc_redirect_t *redirs[3] = { &cfg->stdio.in, &cfg->stdio.out, &cfg->stdio.err };
    for (int i = 0; i < 3; ++i) {
        if (!redirs[i]->auto_close_parent_end || !redirs[i]->pipe) continue;
        if (redirs[i]->kind == BPROC_REDIR_PIPE_READ) {
            bproc_pipe_close_read(redirs[i]->pipe);
        } else if (redirs[i]->kind == BPROC_REDIR_PIPE_WRITE) {
            bproc_pipe_close_write(redirs[i]->pipe);
        }
    }
}

/* Prepare resolved executable path and mutable argv copy before fork() */
static bool bp_prepare_exec_args(
    const char           *exe,
    const char *const    *argv,
    const bproc_config_t *cfg,
    char                **out_resolved_exe,
    char               ***out_argv_copy,
    int                  *out_err)
{
    *out_resolved_exe = NULL;
    *out_argv_copy = NULL;

    if (!exe || exe[0] == '\0') {
        bp_set_err(out_err, EINVAL);
        return false;
    }

    char *resolved = NULL;
    if (cfg->search_path && strchr(exe, '/') == NULL) {
        const char *custom_path = cfg->env ? bproc_env_get(cfg->env, "PATH") : NULL;
        resolved = bproc_search_path(exe, custom_path);
        if (!resolved) {
            bp_set_err(out_err, ENOENT);
            return false;
        }
    } else {
        size_t elen = strlen(exe);
        resolved = (char *)malloc(elen + 1u);
        if (!resolved) {
            bp_set_err(out_err, ENOMEM);
            return false;
        }
        memcpy(resolved, exe, elen + 1u);
    }

    size_t argc = 0;
    if (argv && argv[0]) {
        while (argv[argc]) argc++;
    } else {
        argc = 1u;
    }

    char **av = (char **)calloc(argc + 1u, sizeof(char *));
    if (!av) {
        free(resolved);
        bp_set_err(out_err, ENOMEM);
        return false;
    }

    for (size_t i = 0; i < argc; ++i) {
        const char *src = (argv && argv[0]) ? argv[i] : exe;
        size_t slen = strlen(src);
        av[i] = (char *)malloc(slen + 1u);
        if (!av[i]) {
            for (size_t k = 0; k < i; ++k) free(av[k]);
            free(av);
            free(resolved);
            bp_set_err(out_err, ENOMEM);
            return false;
        }
        memcpy(av[i], src, slen + 1u);
    }
    av[argc] = NULL;

    *out_resolved_exe = resolved;
    *out_argv_copy = av;
    return true;
}

static void bp_free_exec_args(char *resolved, char **av) {
    free(resolved);
    if (av) {
        for (size_t i = 0; av[i]; ++i) free(av[i]);
        free(av);
    }
}

/* -------------------------------------------------------------------------
 * Child Launch, Lifecycle & Signaling
 * ------------------------------------------------------------------------- */
BPROC_API void bproc_child_init(bproc_child_t *c) {
    if (!c) return;
    memset(c, 0, sizeof(*c));
    c->pid = -1;
    c->exit_code = -1;
}

BPROC_API bool bproc_launch(
    bproc_child_t        *out_child,
    const char           *exe,
    const char *const    *argv,
    const bproc_config_t *user_cfg,
    int                  *out_err)
{
    if (!out_child) {
        bp_set_err(out_err, EINVAL);
        return false;
    }
    bproc_child_init(out_child);

    bproc_config_t default_cfg;
    const bproc_config_t *cfg = user_cfg;
    if (!cfg) {
        bproc_config_init(&default_cfg);
        cfg = &default_cfg;
    }

    char *resolved = NULL;
    char **av = NULL;
    if (!bp_prepare_exec_args(exe, argv, cfg, &resolved, &av, out_err)) {
        return false;
    }

    int err_pipe[2];
    if (pipe(err_pipe) != 0) {
        int e = errno;
        bp_free_exec_args(resolved, av);
        bp_set_err(out_err, e);
        return false;
    }
    (void)bp_set_cloexec(err_pipe[0], true);
    (void)bp_set_cloexec(err_pipe[1], true);

    char *const *envp = (cfg->env && cfg->env->entries) ? cfg->env->entries : environ;

    pid_t pid = fork();
    if (pid < 0) {
        int e = errno;
        close(err_pipe[0]);
        close(err_pipe[1]);
        bp_free_exec_args(resolved, av);
        bp_set_err(out_err, e);
        return false;
    }

    if (pid == 0) {
        close(err_pipe[0]);
        bp_exec_in_child(resolved, av, envp, cfg, err_pipe[1]);
    }

    /* Parent */
    close(err_pipe[1]);
    bp_free_exec_args(resolved, av);

    if (cfg->group && !cfg->new_session) {
        pid_t target_pgid = (cfg->group->pgid > 0) ? (pid_t)cfg->group->pgid : pid;
        (void)setpgid(pid, target_pgid);
    }

    /* Wait for FD_CLOEXEC close (exec success) or child errno report */
    int child_err = 0;
    ssize_t r;
    do {
        r = read(err_pipe[0], &child_err, sizeof(child_err));
    } while (r < 0 && errno == EINTR);
    close(err_pipe[0]);

    if (r > 0 && child_err != 0) {
        int st = 0;
        while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
        bp_set_err(out_err, child_err);
        return false;
    }

    bp_close_parent_pipe_ends(cfg);

    if (cfg->group && !cfg->new_session) {
        (void)bp_group_track_pid(cfg->group, (bproc_pid_t)pid);
    }

    out_child->pid = (bproc_pid_t)pid;
    out_child->attached = true;
    out_child->reaped = false;
    bp_set_err(out_err, 0);
    return true;
}

BPROC_API bool bproc_launch_shell(
    bproc_child_t        *out_child,
    const char           *shell_cmd,
    const bproc_config_t *cfg,
    int                  *out_err)
{
    if (!shell_cmd) {
        bp_set_err(out_err, EINVAL);
        return false;
    }
    const char *sh = bproc_shell_path();
    const char *argv[4];
    argv[0] = sh;
    argv[1] = "-c";
    argv[2] = shell_cmd;
    argv[3] = NULL;
    return bproc_launch(out_child, sh, argv, cfg, out_err);
}

BPROC_API bool bproc_valid(const bproc_child_t *c) {
    return c && c->pid > 0 && (c->attached || c->reaped);
}

BPROC_API bproc_pid_t bproc_id(const bproc_child_t *c) {
    return c ? c->pid : -1;
}

BPROC_API bool bproc_running(bproc_child_t *c, int *out_err) {
    if (!c || c->pid <= 0 || c->reaped || !c->attached) {
        bp_set_err(out_err, 0);
        return false;
    }
    int st = 0;
    pid_t r = waitpid((pid_t)c->pid, &st, WNOHANG);
    if (r == 0) {
        bp_set_err(out_err, 0);
        return true;
    }
    if (r == (pid_t)c->pid) {
        bp_decode_wait_status(c, st);
        c->attached = false;
        bp_set_err(out_err, 0);
        return false;
    }
    bp_set_err(out_err, errno);
    return false;
}

BPROC_API bool bproc_wait(bproc_child_t *c, int *out_err) {
    if (!c || c->pid <= 0) {
        bp_set_err(out_err, EINVAL);
        return false;
    }
    if (c->reaped) {
        bp_set_err(out_err, 0);
        return true;
    }
    if (!c->attached) {
        bp_set_err(out_err, EINVAL);
        return false;
    }
    int st = 0;
    pid_t r;
    do {
        r = waitpid((pid_t)c->pid, &st, 0);
    } while (r < 0 && errno == EINTR);
    if (r < 0) {
        bp_set_err(out_err, errno);
        return false;
    }
    bp_decode_wait_status(c, st);
    c->attached = false;
    bp_set_err(out_err, 0);
    return true;
}

BPROC_API bool bproc_wait_for(bproc_child_t *c, uint64_t timeout_ms, bool *out_exited, int *out_err) {
    if (out_exited) *out_exited = false;
    if (!c || c->pid <= 0) {
        bp_set_err(out_err, EINVAL);
        return false;
    }
    if (c->reaped) {
        if (out_exited) *out_exited = true;
        bp_set_err(out_err, 0);
        return true;
    }
    if (!c->attached) {
        bp_set_err(out_err, EINVAL);
        return false;
    }

    uint64_t start = bp_monotonic_ms();
    uint64_t step = 1ULL;
    for (;;) {
        int err = 0;
        if (!bproc_running(c, &err)) {
            if (err != 0) {
                bp_set_err(out_err, err);
                return false;
            }
            if (out_exited) *out_exited = true;
            bp_set_err(out_err, 0);
            return true;
        }
        uint64_t elapsed = bp_monotonic_ms() - start;
        if (elapsed >= timeout_ms) {
            bp_set_err(out_err, 0);
            return true;
        }
        uint64_t rem = timeout_ms - elapsed;
        bp_sleep_ms((step < rem) ? step : rem);
        if (step < 16ULL) step *= 2ULL;
    }
}

static bool bp_signal_child(bproc_child_t *c, int sig, int *out_err) {
    if (!c || c->pid <= 0) {
        bp_set_err(out_err, EINVAL);
        return false;
    }
    if (c->reaped || !c->attached) {
        bp_set_err(out_err, 0);
        return true;
    }
    if (kill((pid_t)c->pid, sig) != 0 && errno != ESRCH) {
        bp_set_err(out_err, errno);
        return false;
    }
    bp_set_err(out_err, 0);
    return true;
}

BPROC_API bool bproc_interrupt(bproc_child_t *c, int *out_err) {
    return bp_signal_child(c, SIGINT, out_err);
}

BPROC_API bool bproc_request_exit(bproc_child_t *c, int *out_err) {
    return bp_signal_child(c, SIGTERM, out_err);
}

BPROC_API bool bproc_terminate(bproc_child_t *c, int *out_err) {
    if (!bp_signal_child(c, SIGKILL, out_err)) return false;
    if (c->attached && !c->reaped) {
        return bproc_wait(c, out_err);
    }
    return true;
}

BPROC_API int  bproc_exit_code(const bproc_child_t *c)        { return (c && c->reaped) ? c->exit_code : -1; }
BPROC_API int  bproc_native_exit_code(const bproc_child_t *c) { return (c && c->reaped) ? c->native_status : -1; }
BPROC_API bool bproc_exited_normally(const bproc_child_t *c)  { return c && c->reaped && c->exited_normally; }
BPROC_API int  bproc_term_signal(const bproc_child_t *c)      { return (c && c->reaped) ? c->term_sig : 0; }

BPROC_API void bproc_detach(bproc_child_t *c) {
    if (!c) return;
    c->attached = false;
}

BPROC_API void bproc_child_free(bproc_child_t *c) {
    if (!c) return;
    if (c->attached && !c->reaped && c->pid > 0) {
        (void)bproc_terminate(c, NULL);
    }
    c->attached = false;
}

/* -------------------------------------------------------------------------
 * High-Level Execution: system, zombie-free double-fork spawn, capture, pipeline
 * ------------------------------------------------------------------------- */
BPROC_API bool bproc_system(
    const char           *exe,
    const char *const    *argv,
    const bproc_config_t *cfg,
    int                  *out_exit_code,
    int                  *out_err)
{
    bproc_child_t c;
    if (!bproc_launch(&c, exe, argv, cfg, out_err)) {
        return false;
    }
    if (!bproc_wait(&c, out_err)) {
        bproc_child_free(&c);
        return false;
    }
    if (out_exit_code) *out_exit_code = bproc_exit_code(&c);
    bproc_child_free(&c);
    return true;
}

BPROC_API bool bproc_system_shell(
    const char           *shell_cmd,
    const bproc_config_t *cfg,
    int                  *out_exit_code,
    int                  *out_err)
{
    bproc_child_t c;
    if (!bproc_launch_shell(&c, shell_cmd, cfg, out_err)) {
        return false;
    }
    if (!bproc_wait(&c, out_err)) {
        bproc_child_free(&c);
        return false;
    }
    if (out_exit_code) *out_exit_code = bproc_exit_code(&c);
    bproc_child_free(&c);
    return true;
}

BPROC_API bool bproc_spawn(
    const char           *exe,
    const char *const    *argv,
    const bproc_config_t *user_cfg,
    int                  *out_err)
{
    bproc_config_t default_cfg;
    const bproc_config_t *cfg = user_cfg;
    if (!cfg) {
        bproc_config_init(&default_cfg);
        cfg = &default_cfg;
    }

    char *resolved = NULL;
    char **av = NULL;
    if (!bp_prepare_exec_args(exe, argv, cfg, &resolved, &av, out_err)) {
        return false;
    }

    int err_pipe[2];
    if (pipe(err_pipe) != 0) {
        int e = errno;
        bp_free_exec_args(resolved, av);
        bp_set_err(out_err, e);
        return false;
    }
    (void)bp_set_cloexec(err_pipe[0], true);
    (void)bp_set_cloexec(err_pipe[1], true);

    char *const *envp = (cfg->env && cfg->env->entries) ? cfg->env->entries : environ;

    pid_t mid = fork();
    if (mid < 0) {
        int e = errno;
        close(err_pipe[0]);
        close(err_pipe[1]);
        bp_free_exec_args(resolved, av);
        bp_set_err(out_err, e);
        return false;
    }

    if (mid == 0) {
        close(err_pipe[0]);
        pid_t grand = fork();
        if (grand < 0) {
            bp_child_fail_and_exit(err_pipe[1], errno);
        }
        if (grand > 0) {
            _exit(0); /* Intermediate child exits immediately so grandchild is reparented */
        }
        bp_exec_in_child(resolved, av, envp, cfg, err_pipe[1]);
    }

    close(err_pipe[1]);
    bp_free_exec_args(resolved, av);

    int st = 0;
    while (waitpid(mid, &st, 0) < 0 && errno == EINTR) {}

    int child_err = 0;
    ssize_t r;
    do {
        r = read(err_pipe[0], &child_err, sizeof(child_err));
    } while (r < 0 && errno == EINTR);
    close(err_pipe[0]);

    if (r > 0 && child_err != 0) {
        bp_set_err(out_err, child_err);
        return false;
    }

    bp_close_parent_pipe_ends(cfg);
    bp_set_err(out_err, 0);
    return true;
}

/* -------------------------------------------------------------------------
 * Deadlock-Free poll()-Multiplexed Capture
 * ------------------------------------------------------------------------- */
BPROC_API void bproc_capture_result_init(bproc_capture_result_t *res) {
    if (!res) return;
    memset(res, 0, sizeof(*res));
    res->exit_code = -1;
}

BPROC_API void bproc_capture_result_free(bproc_capture_result_t *res) {
    if (!res) return;
    free(res->stdout_data);
    free(res->stderr_data);
    memset(res, 0, sizeof(*res));
    res->exit_code = -1;
}

static bool bp_append_dyn(char **buf, size_t *len, size_t *cap, const uint8_t *chunk, size_t n) {
    if (*len + n + 1u > *cap) {
        size_t ncap = (*cap == 0) ? 4096u : (*cap * 2u);
        while (ncap < *len + n + 1u) ncap *= 2u;
        char *nb = (char *)realloc(*buf, ncap);
        if (!nb) return false;
        *buf = nb;
        *cap = ncap;
    }
    if (n > 0) memcpy(*buf + *len, chunk, n);
    *len += n;
    (*buf)[*len] = '\0';
    return true;
}

static bool bp_capture_common(
    bool                    use_shell,
    const char             *exe_or_cmd,
    const char *const      *argv,
    const bproc_config_t   *user_cfg,
    const void             *stdin_data,
    size_t                  stdin_len,
    bproc_capture_result_t *out_result,
    int                    *out_err)
{
    if (!exe_or_cmd || !out_result) {
        bp_set_err(out_err, EINVAL);
        return false;
    }
    bproc_capture_result_init(out_result);

    bproc_config_t cfg;
    if (user_cfg) cfg = *user_cfg;
    else bproc_config_init(&cfg);

    bproc_pipe_t p_in, p_out, p_err;
    bproc_pipe_init(&p_in);
    bproc_pipe_init(&p_out);
    bproc_pipe_init(&p_err);

    bool feed_stdin = (stdin_data != NULL || stdin_len == 0) &&
                      (user_cfg == NULL || user_cfg->stdio.in.kind == BPROC_REDIR_INHERIT);

    if (feed_stdin && !bproc_pipe_open(&p_in, out_err)) return false;
    if (!bproc_pipe_open(&p_out, out_err)) {
        bproc_pipe_close(&p_in);
        return false;
    }
    if (!bproc_pipe_open(&p_err, out_err)) {
        bproc_pipe_close(&p_in);
        bproc_pipe_close(&p_out);
        return false;
    }

    if (feed_stdin) {
        cfg.stdio.in = bproc_redirect_pipe_read(&p_in, true);
    }
    cfg.stdio.out = bproc_redirect_pipe_write(&p_out, true);
    cfg.stdio.err = bproc_redirect_pipe_write(&p_err, true);

    bproc_child_t child;
    bool launched = use_shell
                    ? bproc_launch_shell(&child, exe_or_cmd, &cfg, out_err)
                    : bproc_launch(&child, exe_or_cmd, argv, &cfg, out_err);
    if (!launched) {
        bproc_pipe_close(&p_in);
        bproc_pipe_close(&p_out);
        bproc_pipe_close(&p_err);
        return false;
    }

    if (feed_stdin) {
        if (stdin_len == 0) {
            bproc_pipe_close_write(&p_in);
        } else {
            (void)bp_set_nonblock(p_in.write_fd, true);
        }
    }
    (void)bp_set_nonblock(p_out.read_fd, true);
    (void)bp_set_nonblock(p_err.read_fd, true);

    size_t out_cap = 0, err_cap = 0;
    if (!bp_append_dyn(&out_result->stdout_data, &out_result->stdout_len, &out_cap, NULL, 0) ||
        !bp_append_dyn(&out_result->stderr_data, &out_result->stderr_len, &err_cap, NULL, 0)) {
        bproc_pipe_close(&p_in);
        bproc_pipe_close(&p_out);
        bproc_pipe_close(&p_err);
        bproc_child_free(&child);
        bproc_capture_result_free(out_result);
        bp_set_err(out_err, ENOMEM);
        return false;
    }

    size_t in_sent = 0;
    uint8_t chunk[16384];
    bool oom = false;

    while (p_in.write_fd >= 0 || p_out.read_fd >= 0 || p_err.read_fd >= 0) {
        struct pollfd pfds[3];
        nfds_t nfds = 0;
        int idx_in = -1, idx_out = -1, idx_err = -1;

        if (p_in.write_fd >= 0) {
            idx_in = (int)nfds;
            pfds[nfds].fd = p_in.write_fd;
            pfds[nfds].events = POLLOUT;
            pfds[nfds].revents = 0;
            nfds++;
        }
        if (p_out.read_fd >= 0) {
            idx_out = (int)nfds;
            pfds[nfds].fd = p_out.read_fd;
            pfds[nfds].events = POLLIN;
            pfds[nfds].revents = 0;
            nfds++;
        }
        if (p_err.read_fd >= 0) {
            idx_err = (int)nfds;
            pfds[nfds].fd = p_err.read_fd;
            pfds[nfds].events = POLLIN;
            pfds[nfds].revents = 0;
            nfds++;
        }

        int prc = poll(pfds, nfds, -1);
        if (prc < 0) {
            if (errno == EINTR) continue;
            break;
        }

        if (idx_in >= 0 && (pfds[idx_in].revents & (POLLOUT | POLLERR | POLLHUP))) {
            size_t rem = stdin_len - in_sent;
            ssize_t w = bproc_priv_write_nosigpipe(p_in.write_fd, (const uint8_t *)stdin_data + in_sent, rem);
            if (w > 0) {
                in_sent += (size_t)w;
                if (in_sent >= stdin_len) {
                    bproc_pipe_close_write(&p_in);
                }
            } else if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                /* wait for next POLLOUT */
            } else {
                /* Child closed stdin early (EPIPE) => stop feeding gracefully */
                bproc_pipe_close_write(&p_in);
            }
        }

        if (idx_out >= 0 && (pfds[idx_out].revents & (POLLIN | POLLHUP | POLLERR))) {
            for (;;) {
                ssize_t r = read(p_out.read_fd, chunk, sizeof(chunk));
                if (r > 0) {
                    if (!bp_append_dyn(&out_result->stdout_data, &out_result->stdout_len, &out_cap, chunk, (size_t)r)) {
                        oom = true;
                        break;
                    }
                } else if (r == 0) {
                    bproc_pipe_close_read(&p_out);
                    break;
                } else {
                    if (errno == EINTR) continue;
                    if (errno != EAGAIN && errno != EWOULDBLOCK) bproc_pipe_close_read(&p_out);
                    break;
                }
            }
        }

        if (!oom && idx_err >= 0 && (pfds[idx_err].revents & (POLLIN | POLLHUP | POLLERR))) {
            for (;;) {
                ssize_t r = read(p_err.read_fd, chunk, sizeof(chunk));
                if (r > 0) {
                    if (!bp_append_dyn(&out_result->stderr_data, &out_result->stderr_len, &err_cap, chunk, (size_t)r)) {
                        oom = true;
                        break;
                    }
                } else if (r == 0) {
                    bproc_pipe_close_read(&p_err);
                    break;
                } else {
                    if (errno == EINTR) continue;
                    if (errno != EAGAIN && errno != EWOULDBLOCK) bproc_pipe_close_read(&p_err);
                    break;
                }
            }
        }

        if (oom) break;
    }

    bproc_pipe_close(&p_in);
    bproc_pipe_close(&p_out);
    bproc_pipe_close(&p_err);

    if (oom) {
        bproc_child_free(&child);
        bproc_capture_result_free(out_result);
        bp_set_err(out_err, ENOMEM);
        return false;
    }

    if (!bproc_wait(&child, out_err)) {
        bproc_child_free(&child);
        bproc_capture_result_free(out_result);
        return false;
    }

    out_result->exit_code = bproc_exit_code(&child);
    out_result->term_signal = bproc_term_signal(&child);
    out_result->exited_normally = bproc_exited_normally(&child);
    bproc_child_free(&child);
    bp_set_err(out_err, 0);
    return true;
}

BPROC_API bool bproc_capture(
    const char             *exe,
    const char *const      *argv,
    const bproc_config_t   *cfg,
    const void             *stdin_data,
    size_t                  stdin_len,
    bproc_capture_result_t *out_result,
    int                    *out_err)
{
    return bp_capture_common(false, exe, argv, cfg, stdin_data, stdin_len, out_result, out_err);
}

BPROC_API bool bproc_capture_shell(
    const char             *shell_cmd,
    const bproc_config_t   *cfg,
    const void             *stdin_data,
    size_t                  stdin_len,
    bproc_capture_result_t *out_result,
    int                    *out_err)
{
    return bp_capture_common(true, shell_cmd, NULL, cfg, stdin_data, stdin_len, out_result, out_err);
}

/* -------------------------------------------------------------------------
 * Multi-Stage Pipeline (`stage[0] | stage[1] | ... | stage[n-1]`)
 * ------------------------------------------------------------------------- */
BPROC_API bool bproc_pipeline(
    const bproc_pipeline_stage_t *stages,
    size_t                        num_stages,
    const bproc_stdio_t          *outer_stdio,
    int                          *out_exit_codes,
    int                          *out_last_exit,
    int                          *out_err)
{
    if (!stages || num_stages == 0) {
        bp_set_err(out_err, EINVAL);
        return false;
    }

    bproc_child_t *children = (bproc_child_t *)calloc(num_stages, sizeof(bproc_child_t));
    bproc_pipe_t *pipes = (num_stages > 1u)
                          ? (bproc_pipe_t *)calloc(num_stages - 1u, sizeof(bproc_pipe_t))
                          : NULL;
    if (!children || (num_stages > 1u && !pipes)) {
        free(children);
        free(pipes);
        bp_set_err(out_err, ENOMEM);
        return false;
    }

    for (size_t i = 0; i < num_stages; ++i) bproc_child_init(&children[i]);
    for (size_t i = 0; i + 1u < num_stages; ++i) bproc_pipe_init(&pipes[i]);

    for (size_t i = 0; i + 1u < num_stages; ++i) {
        if (!bproc_pipe_open(&pipes[i], out_err)) {
            for (size_t k = 0; k < i; ++k) bproc_pipe_close(&pipes[k]);
            free(children);
            free(pipes);
            return false;
        }
    }

    bool ok = true;
    for (size_t i = 0; i < num_stages; ++i) {
        bproc_config_t cfg;
        bproc_config_init(&cfg);
        cfg.env = stages[i].env;
        cfg.start_dir = stages[i].start_dir;
        cfg.search_path = stages[i].search_path;

        if (i == 0) {
            if (outer_stdio) cfg.stdio.in = outer_stdio->in;
        } else {
            cfg.stdio.in = bproc_redirect_pipe_read(&pipes[i - 1u], true);
        }

        if (i + 1u == num_stages) {
            if (outer_stdio) {
                cfg.stdio.out = outer_stdio->out;
                cfg.stdio.err = outer_stdio->err;
            }
        } else {
            cfg.stdio.out = bproc_redirect_pipe_write(&pipes[i], true);
            if (outer_stdio) cfg.stdio.err = outer_stdio->err;
        }

        if (!bproc_launch(&children[i], stages[i].exe, stages[i].argv, &cfg, out_err)) {
            ok = false;
            break;
        }
    }

    for (size_t i = 0; i + 1u < num_stages; ++i) {
        bproc_pipe_close(&pipes[i]);
    }

    if (!ok) {
        for (size_t i = 0; i < num_stages; ++i) {
            bproc_child_free(&children[i]);
        }
        free(children);
        free(pipes);
        return false;
    }

    for (size_t i = 0; i < num_stages; ++i) {
        (void)bproc_wait(&children[i], NULL);
        int ec = bproc_exit_code(&children[i]);
        if (out_exit_codes) out_exit_codes[i] = ec;
        if (i + 1u == num_stages && out_last_exit) *out_last_exit = ec;
        bproc_child_free(&children[i]);
    }

    free(children);
    free(pipes);
    bp_set_err(out_err, 0);
    return true;
}
/* --- End bproc_process.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BPROC_IMPLEMENTATION_INCLUDED */
#endif /* BPROC_IMPLEMENTATION */
