/*
 * single_header/bdll.h - Single-Header Pure C11 Boost.DLL Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -ldl):
 *     In ONE .c file (before any system headers):
 *       #define BDLL_IMPLEMENTATION
 *       #include "bdll.h"
 *     In all other files:
 *       #include "bdll.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -ldl):
 *       #define BDLL_HEADER_ONLY
 *       #include "bdll.h"
 */
#ifdef BDLL_HEADER_ONLY
#  ifndef BDLL_STATIC
#    define BDLL_STATIC
#  endif
#  ifndef BDLL_IMPLEMENTATION
#    define BDLL_IMPLEMENTATION
#  endif
#endif

#ifdef BDLL_IMPLEMENTATION
#  if !defined(_GNU_SOURCE)
#    define _GNU_SOURCE 1
#  endif
#endif

/*
 * bdll.h - Pure C11 (+ POSIX/Linux dlfcn) Port of Boost.DLL
 *
 * Provides dynamic shared library management, decorated library name
 * resolution, strict ISO C11 pedantic-safe function pointer loading,
 * hidden-visibility symbol/function export aliasing (BOOST_DLL_ALIAS),
 * and binary/symbol runtime path introspection:
 *   1. `bdll_shared_lib_t`: `bdll_load` (with `BDLL_LAZY`, `BDLL_NOW`,
 *      `BDLL_LOCAL`, `BDLL_GLOBAL`, `BDLL_NODELETE`, `BDLL_NOLOAD`,
 *      `BDLL_DEEPBIND`, `BDLL_DECORATE`), `bdll_load_self`, `bdll_unload`,
 *      `bdll_is_loaded`, `bdll_has_symbol`, `bdll_get_symbol`,
 *      `bdll_get_function` / `BDLL_LOAD_FN`, `bdll_location`, `bdll_last_error`.
 *   2. `BDLL_EXPORT_ALIAS(target_sym, alias_name)`: Exports a visible alias
 *      descriptor struct even under `-fvisibility=hidden` for `static` or
 *      internal functions and objects, resolved via `bdll_has_alias`,
 *      `bdll_get_aliased_symbol`, `bdll_get_aliased_function`, and
 *      `BDLL_LOAD_ALIASED_FN`.
 *   3. Runtime Path Inspection: `bdll_program_location`, `bdll_symbol_location`,
 *      `bdll_function_location` / `BDLL_FUNCTION_LOCATION`, and
 *      `bdll_this_line_location`.
 */

#ifndef BDLL_H_INCLUDED
#define BDLL_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#if defined(_WIN32) || defined(__CYGWIN__)
#  define BDLL_SYMBOL_EXPORT __declspec(dllexport)
#elif defined(__GNUC__) || defined(__clang__)
#  define BDLL_SYMBOL_EXPORT __attribute__((visibility("default")))
#else
#  define BDLL_SYMBOL_EXPORT
#endif

#ifndef BDLL_API
#  if defined(BDLL_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BDLL_API static __attribute__((unused))
#    else
#      define BDLL_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BDLL_SHARED_BUILD)
#      define BDLL_API __declspec(dllexport)
#    elif defined(BDLL_SHARED)
#      define BDLL_API __declspec(dllimport)
#    else
#      define BDLL_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BDLL_API __attribute__((visibility("default")))
#  else
#    define BDLL_API
#  endif
#endif

#if defined(__GNUC__) || defined(__clang__)
#  define BDLL_PEDANTIC_EXT __extension__
#else
#  define BDLL_PEDANTIC_EXT
#endif

/* -------------------------------------------------------------------------
 * Constants, Error Codes, & Load Mode Flags
 * ------------------------------------------------------------------------- */
#define BDLL_PATH_MAX    1024
#define BDLL_ERR_MAX     512
#define BDLL_ALIAS_MAGIC UINT64_C(0x42444C4C414C4953) /* "BDLLALIS" */

typedef enum bdll_err {
    BDLL_OK = 0,
    BDLL_ERR_INVALID_ARG,
    BDLL_ERR_LOAD_FAILED,
    BDLL_ERR_NOT_LOADED,
    BDLL_ERR_SYMBOL_NOT_FOUND,
    BDLL_ERR_BUFFER_TOO_SMALL,
    BDLL_ERR_SYSTEM
} bdll_err_t;

BDLL_API const char *bdll_err_str(bdll_err_t err);

typedef enum bdll_mode {
    BDLL_LAZY         = (1u << 0),
    BDLL_NOW          = (1u << 1),
    BDLL_LOCAL        = (1u << 2),
    BDLL_GLOBAL       = (1u << 3),
    BDLL_NODELETE     = (1u << 4),
    BDLL_NOLOAD       = (1u << 5),
    BDLL_DEEPBIND     = (1u << 6),
    BDLL_DECORATE     = (1u << 8),
    BDLL_DEFAULT_MODE = (BDLL_LAZY | BDLL_LOCAL)
} bdll_mode_t;

/* -------------------------------------------------------------------------
 * Export Alias Descriptor (`BOOST_DLL_ALIAS` equivalent)
 * ------------------------------------------------------------------------- */
typedef struct bdll_alias_desc {
    uint64_t    magic;
    const char *alias_name;
    const char *target_name;
    const void *addr;
} bdll_alias_desc_t;

/*
 * Exports an alias descriptor symbol `bdll_alias_entry_<alias_name>` with
 * default dynamic-symbol visibility even when the library/plugin is compiled
 * with `-fvisibility=hidden` and `target_sym` is `static`.
 */
#define BDLL_EXPORT_ALIAS(target_sym, alias_name) \
    BDLL_PEDANTIC_EXT BDLL_SYMBOL_EXPORT \
    extern const bdll_alias_desc_t bdll_alias_entry_##alias_name; \
    BDLL_PEDANTIC_EXT BDLL_SYMBOL_EXPORT \
    const bdll_alias_desc_t bdll_alias_entry_##alias_name = { \
        BDLL_ALIAS_MAGIC, \
        #alias_name, \
        #target_sym, \
        BDLL_PEDANTIC_EXT (const void *)&(target_sym) \
    }

/* -------------------------------------------------------------------------
 * Shared Library Handle (`boost::dll::shared_library`)
 * ------------------------------------------------------------------------- */
typedef struct bdll_shared_lib {
    void *handle;
    char  location[BDLL_PATH_MAX];
    char  last_error[BDLL_ERR_MAX];
} bdll_shared_lib_t;

BDLL_API void        bdll_init(bdll_shared_lib_t *lib);
BDLL_API bdll_err_t  bdll_load(bdll_shared_lib_t *lib, const char *path, uint32_t mode_flags);
BDLL_API bdll_err_t  bdll_load_self(bdll_shared_lib_t *lib, uint32_t mode_flags);
BDLL_API bdll_err_t  bdll_unload(bdll_shared_lib_t *lib);
BDLL_API bool        bdll_is_loaded(const bdll_shared_lib_t *lib);
BDLL_API const char *bdll_last_error(const bdll_shared_lib_t *lib);
BDLL_API bdll_err_t  bdll_location(const bdll_shared_lib_t *lib, char *buf, size_t buf_size);
BDLL_API const char *bdll_location_cstr(const bdll_shared_lib_t *lib);

/* -------------------------------------------------------------------------
 * Raw Symbol, Pedantic-Safe Function, & Alias Resolution
 * ------------------------------------------------------------------------- */
BDLL_API bool       bdll_has_symbol(const bdll_shared_lib_t *lib, const char *symbol_name);
BDLL_API void      *bdll_get_symbol(bdll_shared_lib_t *lib, const char *symbol_name);
BDLL_API bdll_err_t bdll_get_function(bdll_shared_lib_t *lib,
                                      const char        *symbol_name,
                                      void              *out_fn_ptr,
                                      size_t             fn_ptr_size);

#define BDLL_LOAD_FN(lib_ptr, sym_name, out_fn_ptr) \
    bdll_get_function((lib_ptr), (sym_name), (void *)(out_fn_ptr), sizeof(*(out_fn_ptr)))

BDLL_API bool       bdll_has_alias(const bdll_shared_lib_t *lib, const char *alias_name);
BDLL_API void      *bdll_get_aliased_symbol(bdll_shared_lib_t *lib, const char *alias_name);
BDLL_API bdll_err_t bdll_get_aliased_function(bdll_shared_lib_t *lib,
                                              const char        *alias_name,
                                              void              *out_fn_ptr,
                                              size_t             fn_ptr_size);
BDLL_API const bdll_alias_desc_t *bdll_get_alias_desc(bdll_shared_lib_t *lib,
                                                      const char        *alias_name);

#define BDLL_LOAD_ALIASED_FN(lib_ptr, alias_str, out_fn_ptr) \
    bdll_get_aliased_function((lib_ptr), (alias_str), (void *)(out_fn_ptr), sizeof(*(out_fn_ptr)))

/* -------------------------------------------------------------------------
 * Binary & Symbol Path Inspection (`program_location`, `symbol_location`)
 * ------------------------------------------------------------------------- */
BDLL_API bdll_err_t bdll_program_location(char *buf, size_t buf_size);
BDLL_API bdll_err_t bdll_symbol_location(const void *symbol_addr, char *buf, size_t buf_size);
BDLL_API bdll_err_t bdll_function_location(void (*fn)(void), char *buf, size_t buf_size);

#define BDLL_FUNCTION_LOCATION(fn_ptr, buf, buf_size) \
    bdll_function_location((void (*)(void))(fn_ptr), (buf), (buf_size))

/*
 * `boost::dll::this_line_location()` equivalent: resolves the filesystem path
 * of the executable or shared library containing the calling translation unit.
 */
static inline bdll_err_t bdll_this_line_location(char *buf, size_t buf_size) {
    return bdll_function_location((void (*)(void))bdll_this_line_location, buf, buf_size);
}

#ifdef __cplusplus
}
#endif

#endif /* BDLL_H_INCLUDED */

#ifdef BDLL_IMPLEMENTATION
#ifndef BDLL_IMPLEMENTATION_INCLUDED
#define BDLL_IMPLEMENTATION_INCLUDED

#define BDLL_AMALGAMATED 1

/* --- Begin bdll_internal.h --- */
/*
 * bdll_internal.h - Internal POSIX/Linux dlfcn helpers for Boost.DLL C11 port
 */

#ifndef BDLL_INTERNAL_H_INCLUDED
#define BDLL_INTERNAL_H_INCLUDED

#ifndef _GNU_SOURCE
#  define _GNU_SOURCE 1
#endif


#include <dlfcn.h>
#include <errno.h>
#include <limits.h>
#include <link.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef BDLL_INTERNAL
#  if defined(BDLL_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BDLL_INTERNAL static __attribute__((unused))
#    else
#      define BDLL_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BDLL_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BDLL_INTERNAL
#  endif
#endif

_Static_assert(sizeof(void (*)(void)) == sizeof(void *),
               "POSIX dlsym requires function pointer size == object pointer size");

BDLL_INTERNAL void       bdll_set_error(bdll_shared_lib_t *lib, const char *msg);
BDLL_INTERNAL bdll_err_t bdll_copy_path(const char *src, char *buf, size_t buf_size);
BDLL_INTERNAL bdll_err_t bdll_canonicalize_path(const char *raw_path, char *buf, size_t buf_size);
BDLL_INTERNAL void       bdll_resolve_handle_location(void *handle,
                                                      const char *fallback_path,
                                                      char *out_buf,
                                                      size_t out_size);

#endif /* BDLL_INTERNAL_H_INCLUDED */
/* --- End bdll_internal.h --- */

#ifdef __cplusplus
extern "C" {
#endif

/* --- Begin bdll_location.c --- */
/*
 * bdll_location.c - Runtime binary, module, and symbol path inspection
 */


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
/* --- End bdll_location.c --- */

/* --- Begin bdll_lib.c --- */
/*
 * bdll_lib.c - Dynamic library loading, decoration, symbol lookup, & alias resolution
 */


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
/* --- End bdll_lib.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BDLL_IMPLEMENTATION_INCLUDED */
#endif /* BDLL_IMPLEMENTATION */
