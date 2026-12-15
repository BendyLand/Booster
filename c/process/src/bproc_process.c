/*
 * bproc_process.c - Process launcher, lifecycle, signaling, groups, capture & pipelines
 *
 * Mirrors Boost.Process v1 + v2:
 *   - FD_CLOEXEC exec-error pipe propagation
 *   - child / v2::process lifecycle, wait_for, interrupt/request_exit/terminate
 *   - boost::process::group (POSIX pgid management)
 *   - system, double-fork zombie-free spawn, poll()-multiplexed capture, pipeline
 */

#include "bproc_internal.h"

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
