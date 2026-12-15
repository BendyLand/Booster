/*
 * bdll_location.c - Runtime binary, module, and symbol path inspection
 */

#include "bdll_internal.h"

static _Thread_local char g_bdll_tls_error[BDLL_ERR_MAX];

BDLL_INTERNAL void bdll_set_error(bdll_shared_lib_t *lib, const char *msg) {
    const char *text = (msg && msg[0] != '\0') ? msg : "unknown dynamic linker error";
    (void)snprintf(g_bdll_tls_error, sizeof(g_bdll_tls_error), "%s", text);
    if (lib) {
        (void)snprintf(lib->last_error, sizeof(lib->last_error), "%s", text);
    }
}

BDLL_API const char *bdll_last_error(const bdll_shared_lib_t *lib) {
    if (lib) {
        return lib->last_error;
    }
    return g_bdll_tls_error;
}

BDLL_API const char *bdll_err_str(bdll_err_t err) {
    switch (err) {
        case BDLL_OK:                   return "ok";
        case BDLL_ERR_INVALID_ARG:      return "invalid argument";
        case BDLL_ERR_LOAD_FAILED:      return "failed to load shared library";
        case BDLL_ERR_NOT_LOADED:       return "shared library is not loaded";
        case BDLL_ERR_SYMBOL_NOT_FOUND: return "symbol not found";
        case BDLL_ERR_BUFFER_TOO_SMALL: return "output buffer too small";
        case BDLL_ERR_SYSTEM:           return "operating system error";
        default:                        return "error";
    }
}

BDLL_INTERNAL bdll_err_t bdll_copy_path(const char *src, char *buf, size_t buf_size) {
    if (!src || !buf || buf_size == 0u) {
        return BDLL_ERR_INVALID_ARG;
    }
    size_t len = strlen(src);
    if (len >= buf_size) {
        if (buf_size > 1u) {
            memcpy(buf, src, buf_size - 1u);
        }
        buf[buf_size - 1u] = '\0';
        return BDLL_ERR_BUFFER_TOO_SMALL;
    }
    memcpy(buf, src, len + 1u);
    return BDLL_OK;
}

BDLL_INTERNAL bdll_err_t bdll_canonicalize_path(const char *raw_path, char *buf, size_t buf_size) {
    if (!raw_path || !buf || buf_size == 0u) {
        return BDLL_ERR_INVALID_ARG;
    }
    if (raw_path[0] == '\0') {
        return bdll_program_location(buf, buf_size);
    }
    char resolved[PATH_MAX];
    if (realpath(raw_path, resolved) != NULL) {
        return bdll_copy_path(resolved, buf, buf_size);
    }
    return bdll_copy_path(raw_path, buf, buf_size);
}

BDLL_INTERNAL void bdll_resolve_handle_location(void       *handle,
                                                const char *fallback_path,
                                                char       *out_buf,
                                                size_t      out_size) {
    if (!out_buf || out_size == 0u) {
        return;
    }
    out_buf[0] = '\0';
    if (!handle) {
        return;
    }

    struct link_map *lm = NULL;
    if (dlinfo(handle, RTLD_DI_LINKMAP, &lm) == 0 && lm != NULL) {
        if (lm->l_name != NULL && lm->l_name[0] != '\0') {
            (void)bdll_canonicalize_path(lm->l_name, out_buf, out_size);
            return;
        }
        if (fallback_path == NULL) {
            (void)bdll_program_location(out_buf, out_size);
            return;
        }
    }

    if (fallback_path != NULL && fallback_path[0] != '\0') {
        (void)bdll_canonicalize_path(fallback_path, out_buf, out_size);
    } else {
        (void)bdll_program_location(out_buf, out_size);
    }
}

BDLL_API bdll_err_t bdll_program_location(char *buf, size_t buf_size) {
    if (!buf || buf_size == 0u) {
        return BDLL_ERR_INVALID_ARG;
    }
    char tmp[BDLL_PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", tmp, sizeof(tmp) - 1u);
    if (n < 0) {
        buf[0] = '\0';
        bdll_set_error(NULL, strerror(errno));
        return BDLL_ERR_SYSTEM;
    }
    tmp[n] = '\0';
    return bdll_copy_path(tmp, buf, buf_size);
}

BDLL_API bdll_err_t bdll_symbol_location(const void *symbol_addr, char *buf, size_t buf_size) {
    if (!symbol_addr || !buf || buf_size == 0u) {
        return BDLL_ERR_INVALID_ARG;
    }
    Dl_info info;
    memset(&info, 0, sizeof(info));
    if (dladdr(symbol_addr, &info) == 0 || info.dli_fname == NULL) {
        buf[0] = '\0';
        bdll_set_error(NULL, "dladdr failed to locate containing binary for symbol address");
        return BDLL_ERR_SYMBOL_NOT_FOUND;
    }
    return bdll_canonicalize_path(info.dli_fname, buf, buf_size);
}

BDLL_API bdll_err_t bdll_function_location(void (*fn)(void), char *buf, size_t buf_size) {
    if (!fn || !buf || buf_size == 0u) {
        return BDLL_ERR_INVALID_ARG;
    }
    const void *sym_addr = NULL;
    memcpy(&sym_addr, &fn, sizeof(sym_addr));
    return bdll_symbol_location(sym_addr, buf, buf_size);
}

BDLL_API bdll_err_t bdll_location(const bdll_shared_lib_t *lib, char *buf, size_t buf_size) {
    if (!lib || !buf || buf_size == 0u) {
        return BDLL_ERR_INVALID_ARG;
    }
    if (!lib->handle) {
        buf[0] = '\0';
        return BDLL_ERR_NOT_LOADED;
    }
    return bdll_copy_path(lib->location, buf, buf_size);
}

BDLL_API const char *bdll_location_cstr(const bdll_shared_lib_t *lib) {
    if (!lib || !lib->handle) {
        return "";
    }
    return lib->location;
}
