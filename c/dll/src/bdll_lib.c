/*
 * bdll_lib.c - Dynamic library loading, decoration, symbol lookup, & alias resolution
 */

#include "bdll_internal.h"

static int bdll_translate_mode(uint32_t mode_flags) {
    int flags = 0;
    if ((mode_flags & BDLL_NOW) != 0u) {
        flags |= RTLD_NOW;
    } else {
        flags |= RTLD_LAZY;
    }
    if ((mode_flags & BDLL_GLOBAL) != 0u) {
        flags |= RTLD_GLOBAL;
    } else {
        flags |= RTLD_LOCAL;
    }
#ifdef RTLD_NODELETE
    if ((mode_flags & BDLL_NODELETE) != 0u) {
        flags |= RTLD_NODELETE;
    }
#endif
#ifdef RTLD_NOLOAD
    if ((mode_flags & BDLL_NOLOAD) != 0u) {
        flags |= RTLD_NOLOAD;
    }
#endif
#ifdef RTLD_DEEPBIND
    if ((mode_flags & BDLL_DEEPBIND) != 0u) {
        flags |= RTLD_DEEPBIND;
    }
#endif
    return flags;
}

static bool bdll_has_so_suffix(const char *name) {
    size_t len = strlen(name);
    if (len >= 3u && strcmp(name + len - 3u, ".so") == 0) {
        return true;
    }
    return strstr(name, ".so.") != NULL;
}

static void *bdll_try_dlopen(const char *candidate, int rtld_flags, char *err_out, size_t err_cap) {
    (void)dlerror();
    void *h = dlopen(candidate, rtld_flags);
    if (!h) {
        const char *e = dlerror();
        if (e && err_out && err_cap > 0u) {
            (void)snprintf(err_out, err_cap, "%s", e);
        }
    }
    return h;
}

BDLL_API void bdll_init(bdll_shared_lib_t *lib) {
    if (!lib) {
        return;
    }
    memset(lib, 0, sizeof(*lib));
}

BDLL_API bool bdll_is_loaded(const bdll_shared_lib_t *lib) {
    return lib != NULL && lib->handle != NULL;
}

BDLL_API bdll_err_t bdll_unload(bdll_shared_lib_t *lib) {
    if (!lib) {
        return BDLL_ERR_INVALID_ARG;
    }
    if (!lib->handle) {
        return BDLL_OK;
    }
    (void)dlerror();
    int rc = dlclose(lib->handle);
    lib->handle = NULL;
    lib->location[0] = '\0';
    if (rc != 0) {
        bdll_set_error(lib, dlerror());
        return BDLL_ERR_SYSTEM;
    }
    lib->last_error[0] = '\0';
    return BDLL_OK;
}

BDLL_API bdll_err_t bdll_load_self(bdll_shared_lib_t *lib, uint32_t mode_flags) {
    if (!lib) {
        return BDLL_ERR_INVALID_ARG;
    }
    if (lib->handle) {
        (void)bdll_unload(lib);
    }
    bdll_init(lib);

    int rtld_flags = bdll_translate_mode(mode_flags);
    (void)dlerror();
    void *h = dlopen(NULL, rtld_flags);
    if (!h) {
        bdll_set_error(lib, dlerror());
        return BDLL_ERR_LOAD_FAILED;
    }
    lib->handle = h;
    bdll_resolve_handle_location(h, NULL, lib->location, sizeof(lib->location));
    lib->last_error[0] = '\0';
    return BDLL_OK;
}

BDLL_API bdll_err_t bdll_load(bdll_shared_lib_t *lib, const char *path, uint32_t mode_flags) {
    if (!lib || !path || path[0] == '\0') {
        return BDLL_ERR_INVALID_ARG;
    }
    if (lib->handle) {
        (void)bdll_unload(lib);
    }
    bdll_init(lib);

    int  rtld_flags = bdll_translate_mode(mode_flags);
    char err_buf[BDLL_ERR_MAX];
    err_buf[0] = '\0';

    const char *used_path = path;
    char        cand[BDLL_PATH_MAX];
    void       *h = bdll_try_dlopen(path, rtld_flags, err_buf, sizeof(err_buf));

    if (!h && (mode_flags & BDLL_DECORATE) != 0u) {
        const char *slash = strrchr(path, '/');
        if (slash != NULL) {
            size_t      dir_len = (size_t)(slash - path + 1);
            const char *base    = slash + 1;
            bool        has_lib = (strncmp(base, "lib", 3u) == 0);
            bool        has_so  = bdll_has_so_suffix(base);

            if (!has_lib && !has_so) {
                int n = snprintf(cand, sizeof(cand), "%.*slib%s.so", (int)dir_len, path, base);
                if (n > 0 && (size_t)n < sizeof(cand)) {
                    h = bdll_try_dlopen(cand, rtld_flags, err_buf, sizeof(err_buf));
                    if (h) used_path = cand;
                }
            }
            if (!h && !has_so) {
                int n = snprintf(cand, sizeof(cand), "%s.so", path);
                if (n > 0 && (size_t)n < sizeof(cand)) {
                    h = bdll_try_dlopen(cand, rtld_flags, err_buf, sizeof(err_buf));
                    if (h) used_path = cand;
                }
            }
        } else {
            bool has_lib = (strncmp(path, "lib", 3u) == 0);
            bool has_so  = bdll_has_so_suffix(path);

            if (!has_lib && !has_so) {
                int n = snprintf(cand, sizeof(cand), "lib%s.so", path);
                if (n > 0 && (size_t)n < sizeof(cand)) {
                    h = bdll_try_dlopen(cand, rtld_flags, err_buf, sizeof(err_buf));
                    if (h) used_path = cand;
                }
                if (!h) {
                    n = snprintf(cand, sizeof(cand), "./lib%s.so", path);
                    if (n > 0 && (size_t)n < sizeof(cand)) {
                        h = bdll_try_dlopen(cand, rtld_flags, err_buf, sizeof(err_buf));
                        if (h) used_path = cand;
                    }
                }
                if (!h) {
                    /* Support versioned system libraries like libm.so.6 when given "m" */
                    n = snprintf(cand, sizeof(cand), "lib%s.so.6", path);
                    if (n > 0 && (size_t)n < sizeof(cand)) {
                        h = bdll_try_dlopen(cand, rtld_flags, err_buf, sizeof(err_buf));
                        if (h) used_path = cand;
                    }
                }
            }
            if (!h && !has_so) {
                int n = snprintf(cand, sizeof(cand), "%s.so", path);
                if (n > 0 && (size_t)n < sizeof(cand)) {
                    h = bdll_try_dlopen(cand, rtld_flags, err_buf, sizeof(err_buf));
                    if (h) used_path = cand;
                }
                if (!h) {
                    n = snprintf(cand, sizeof(cand), "./%s.so", path);
                    if (n > 0 && (size_t)n < sizeof(cand)) {
                        h = bdll_try_dlopen(cand, rtld_flags, err_buf, sizeof(err_buf));
                        if (h) used_path = cand;
                    }
                }
            }
        }
    }

    if (!h) {
        bdll_set_error(lib, err_buf);
        return BDLL_ERR_LOAD_FAILED;
    }

    lib->handle = h;
    bdll_resolve_handle_location(h, used_path, lib->location, sizeof(lib->location));
    lib->last_error[0] = '\0';
    return BDLL_OK;
}

static bool bdll_lookup_raw(void *handle, const char *symbol_name, void **out_sym, const char **out_err) {
    if (!handle || !symbol_name || symbol_name[0] == '\0') {
        if (out_err) *out_err = "invalid handle or symbol name";
        return false;
    }
    (void)dlerror();
    void *sym = dlsym(handle, symbol_name);
    const char *err = dlerror();
    if (err != NULL) {
        if (out_err) *out_err = err;
        return false;
    }
    if (out_sym) *out_sym = sym;
    if (out_err) *out_err = NULL;
    return true;
}

BDLL_API bool bdll_has_symbol(const bdll_shared_lib_t *lib, const char *symbol_name) {
    if (!lib || !lib->handle || !symbol_name || symbol_name[0] == '\0') {
        return false;
    }
    return bdll_lookup_raw(lib->handle, symbol_name, NULL, NULL);
}

BDLL_API void *bdll_get_symbol(bdll_shared_lib_t *lib, const char *symbol_name) {
    if (!lib || !symbol_name || symbol_name[0] == '\0') {
        bdll_set_error(lib, "invalid library or symbol name");
        return NULL;
    }
    if (!lib->handle) {
        bdll_set_error(lib, "shared library is not loaded");
        return NULL;
    }
    void       *sym = NULL;
    const char *err = NULL;
    if (!bdll_lookup_raw(lib->handle, symbol_name, &sym, &err)) {
        bdll_set_error(lib, err);
        return NULL;
    }
    return sym;
}

BDLL_API bdll_err_t bdll_get_function(bdll_shared_lib_t *lib,
                                      const char        *symbol_name,
                                      void              *out_fn_ptr,
                                      size_t             fn_ptr_size) {
    if (!lib || !symbol_name || symbol_name[0] == '\0' || !out_fn_ptr || fn_ptr_size != sizeof(void *)) {
        return BDLL_ERR_INVALID_ARG;
    }
    if (!lib->handle) {
        memset(out_fn_ptr, 0, fn_ptr_size);
        bdll_set_error(lib, "shared library is not loaded");
        return BDLL_ERR_NOT_LOADED;
    }
    void       *sym = NULL;
    const char *err = NULL;
    if (!bdll_lookup_raw(lib->handle, symbol_name, &sym, &err)) {
        memset(out_fn_ptr, 0, fn_ptr_size);
        bdll_set_error(lib, err);
        return BDLL_ERR_SYMBOL_NOT_FOUND;
    }
    memcpy(out_fn_ptr, &sym, sizeof(void *));
    return BDLL_OK;
}

static bool bdll_format_alias_sym(const char *alias_name, char *buf, size_t buf_size) {
    if (!alias_name || alias_name[0] == '\0') {
        return false;
    }
    int n = snprintf(buf, buf_size, "bdll_alias_entry_%s", alias_name);
    return n > 0 && (size_t)n < buf_size;
}

BDLL_API bool bdll_has_alias(const bdll_shared_lib_t *lib, const char *alias_name) {
    if (!lib || !lib->handle) {
        return false;
    }
    char sym_name[256];
    if (!bdll_format_alias_sym(alias_name, sym_name, sizeof(sym_name))) {
        return false;
    }
    void *raw = NULL;
    if (!bdll_lookup_raw(lib->handle, sym_name, &raw, NULL) || !raw) {
        return false;
    }
    const bdll_alias_desc_t *desc = (const bdll_alias_desc_t *)raw;
    return desc->magic == BDLL_ALIAS_MAGIC;
}

BDLL_API const bdll_alias_desc_t *bdll_get_alias_desc(bdll_shared_lib_t *lib, const char *alias_name) {
    if (!lib || !alias_name || alias_name[0] == '\0') {
        bdll_set_error(lib, "invalid library or alias name");
        return NULL;
    }
    if (!lib->handle) {
        bdll_set_error(lib, "shared library is not loaded");
        return NULL;
    }
    char sym_name[256];
    if (!bdll_format_alias_sym(alias_name, sym_name, sizeof(sym_name))) {
        bdll_set_error(lib, "alias name too long");
        return NULL;
    }
    void       *raw = NULL;
    const char *err = NULL;
    if (!bdll_lookup_raw(lib->handle, sym_name, &raw, &err) || !raw) {
        bdll_set_error(lib, err ? err : "alias descriptor is null");
        return NULL;
    }
    const bdll_alias_desc_t *desc = (const bdll_alias_desc_t *)raw;
    if (desc->magic != BDLL_ALIAS_MAGIC) {
        bdll_set_error(lib, "alias descriptor magic mismatch");
        return NULL;
    }
    return desc;
}

BDLL_API void *bdll_get_aliased_symbol(bdll_shared_lib_t *lib, const char *alias_name) {
    const bdll_alias_desc_t *desc = bdll_get_alias_desc(lib, alias_name);
    if (!desc) {
        return NULL;
    }
    void *ptr = NULL;
    memcpy(&ptr, &desc->addr, sizeof(ptr));
    return ptr;
}

BDLL_API bdll_err_t bdll_get_aliased_function(bdll_shared_lib_t *lib,
                                              const char        *alias_name,
                                              void              *out_fn_ptr,
                                              size_t             fn_ptr_size) {
    if (!lib || !alias_name || alias_name[0] == '\0' || !out_fn_ptr || fn_ptr_size != sizeof(void *)) {
        return BDLL_ERR_INVALID_ARG;
    }
    if (!lib->handle) {
        memset(out_fn_ptr, 0, fn_ptr_size);
        bdll_set_error(lib, "shared library is not loaded");
        return BDLL_ERR_NOT_LOADED;
    }
    const bdll_alias_desc_t *desc = bdll_get_alias_desc(lib, alias_name);
    if (!desc || !desc->addr) {
        memset(out_fn_ptr, 0, fn_ptr_size);
        return BDLL_ERR_SYMBOL_NOT_FOUND;
    }
    memcpy(out_fn_ptr, &desc->addr, sizeof(void *));
    return BDLL_OK;
}
