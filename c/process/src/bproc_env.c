/*
 * bproc_env.c - Environment management, process ID & executable PATH resolution
 *
 * Mirrors Boost.Process:
 *   - boost/process/environment.hpp & boost/process/v2/environment.hpp
 *   - boost/process/search_path.hpp
 *   - boost/process/shell.hpp
 */

#include "bproc_internal.h"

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
