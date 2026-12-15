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
