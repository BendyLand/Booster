/*
 * single_header/bpo.h - Single-Header Pure C Boost.Program_options Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BPO_IMPLEMENTATION
 *       #include "bpo.h"
 *     In all other files:
 *       #include "bpo.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BPO_HEADER_ONLY
 *       #include "bpo.h"
 */
#ifdef BPO_HEADER_ONLY
#  ifndef BPO_STATIC
#    define BPO_STATIC
#  endif
#  ifndef BPO_IMPLEMENTATION
#    define BPO_IMPLEMENTATION
#  endif
#endif

/*
 * bpo.h - Pure C Port of Boost.Program_options
 *
 * Zero-dependency ISO C11 implementation (sharing only the common
 * `booster_alloc_t` callback struct signature so `c/container` PMR arenas
 * plug directly into `c/program_options` without cross-header dependencies):
 *   1. Declarative Option Tables & Grouped `options_description` (`bpo_desc_t`):
 *      `-s`, `-sVAL`, bundled `-vvv` / `-abc`, `--long VAL`, `--long=VAL`,
 *      `--flag` / `--no-flag`, implicit values, default values, required flags,
 *      repeatable/composing options, multitoken options, hidden options,
 *      `positional_options_description` (`bpo_pos_t`), and subcommands.
 *   2. Automatic Column-Aligned `--help` Formatter:
 *      Word-wrapped descriptions, grouped sections, subcommand listings,
 *      default/implicit/env/required annotations, and configurable line width.
 *   3. Multi-Source Parsers (`cmdline`, `.ini` / `KEY=VALUE` config, `env`):
 *      Layered `variables_map` (`bpo_vm_t`) preserving Boost's first-stored
 *      priority precedence (CLI > Config > Env > Default), `defaulted()`,
 *      `count()`, `bpo_notify()` pointer binding & validator callbacks, and
 *      unrecognized option collection (`allow_unregistered`).
 */

#ifndef BPO_H_INCLUDED
#define BPO_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BPO_API
#  if defined(BPO_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BPO_API static __attribute__((unused))
#    else
#      define BPO_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BPO_SHARED_BUILD)
#      define BPO_API __declspec(dllexport)
#    elif defined(BPO_SHARED)
#      define BPO_API __declspec(dllimport)
#    else
#      define BPO_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BPO_API __attribute__((visibility("default")))
#  else
#    define BPO_API
#  endif
#endif

/* -------------------------------------------------------------------------
 * Shared Zero-Dependency Allocator Callback Struct (`booster_alloc_t`)
 * ------------------------------------------------------------------------- */
#ifndef BOOSTER_ALLOC_T_DEFINED
#define BOOSTER_ALLOC_T_DEFINED
typedef struct booster_alloc {
    void *(*alloc_fn)(size_t bytes, size_t align, void *ctx);
    void  (*free_fn)(void *ptr, size_t bytes, size_t align, void *ctx);
    void *ctx;
} booster_alloc_t;
#endif

typedef booster_alloc_t bpo_alloc_t;

BPO_API bpo_alloc_t *bpo_default_alloc(void);

/* -------------------------------------------------------------------------
 * Error Codes & Structured Diagnostics
 * ------------------------------------------------------------------------- */
typedef enum bpo_err_code {
    BPO_ERR_NONE = 0,
    BPO_ERR_OOM,
    BPO_ERR_INVALID_SPEC,
    BPO_ERR_UNKNOWN_OPTION,
    BPO_ERR_AMBIGUOUS_OPTION,
    BPO_ERR_MISSING_VALUE,
    BPO_ERR_UNEXPECTED_VALUE,
    BPO_ERR_INVALID_VALUE,
    BPO_ERR_MULTIPLE_OCCURRENCES,
    BPO_ERR_TOO_MANY_POSITIONALS,
    BPO_ERR_MISSING_REQUIRED,
    BPO_ERR_CONFIG_SYNTAX,
    BPO_ERR_IO,
    BPO_ERR_NOTIFY_FAILED
} bpo_err_code_t;

typedef struct bpo_error {
    bpo_err_code_t code;
    size_t         line;         /* Line number for config errors (0 otherwise) */
    char           option[64];   /* Offending option/key name if applicable     */
    char           message[256]; /* Human-readable diagnostic message           */
} bpo_error_t;

BPO_API void        bpo_error_clear(bpo_error_t *err);
BPO_API const char *bpo_err_code_str(bpo_err_code_t code);

/* -------------------------------------------------------------------------
 * Option Value Types, Semantic Flags, & Declarative Option Table Specs
 * ------------------------------------------------------------------------- */
typedef enum bpo_val_type {
    BPO_TYPE_BOOL = 0,    /* Flag (`--verbose`, `--no-verbose`, `--flag=true/false`) */
    BPO_TYPE_COUNT,       /* Repeatable counter flag (`-v -v` or `-vvv` -> int64 3)  */
    BPO_TYPE_INT64,       /* Signed 64-bit integer (decimal, `0x` hex, `0` octal)    */
    BPO_TYPE_UINT64,      /* Unsigned 64-bit integer                                 */
    BPO_TYPE_DOUBLE,      /* Double-precision floating point                         */
    BPO_TYPE_STRING,      /* UTF-8 / C string                                        */
    BPO_TYPE_STRING_LIST  /* Repeatable / composing list of strings                  */
} bpo_val_type_t;

typedef enum bpo_opt_flags {
    BPO_OPT_NONE       = 0u,
    BPO_OPT_REQUIRED   = (1u << 0), /* Fails `bpo_notify` if missing                 */
    BPO_OPT_COMPOSING  = (1u << 1), /* Accumulates multiple occurrences across srcs  */
    BPO_OPT_MULTITOKEN = (1u << 2), /* Consumes multiple CLI tokens until next `-`   */
    BPO_OPT_HIDDEN     = (1u << 3), /* Excluded from `--help` output                 */
    BPO_OPT_NEGATABLE  = (1u << 4)  /* Allows `--no-<long>` for `BPO_TYPE_BOOL`      */
} bpo_opt_flags_t;

typedef enum bpo_source {
    BPO_SRC_NONE = 0,
    BPO_SRC_DEFAULT,
    BPO_SRC_ENV,
    BPO_SRC_CONFIG,
    BPO_SRC_CMDLINE
} bpo_source_t;

/* Parsed value view passed to `notify_fn` and stored inside `variables_map` */
typedef struct bpo_val {
    bpo_val_type_t type;
    union {
        bool     b;
        int64_t  i64;
        uint64_t u64;
        double   f64;
        char    *str;
        struct {
            char **items;
            size_t count;
            size_t cap;
        } list;
    } as;
} bpo_val_t;

/* Optional per-option validator / notifier callback (return false to reject) */
typedef bool (*bpo_notify_fn)(
    const char      *opt_name,
    const bpo_val_t *val,
    char            *err_buf,
    size_t           err_cap,
    void            *ctx);

/*
 * Declarative option row (`bpo_opt_spec_t`).
 * - `name` supports either `"output"` (with `.short_name = 'o'`) OR Boost's
 *   compact `"output,o"` syntax!
 * - `bind_ptr` optionally points directly to a C variable matching `type`:
 *     BPO_TYPE_BOOL        -> `bool *`
 *     BPO_TYPE_COUNT       -> `int64_t *`
 *     BPO_TYPE_INT64       -> `int64_t *`
 *     BPO_TYPE_UINT64      -> `uint64_t *`
 *     BPO_TYPE_DOUBLE      -> `double *`
 *     BPO_TYPE_STRING      -> `const char **` (points into `bpo_vm_t` storage)
 *     BPO_TYPE_STRING_LIST -> `bpo_str_slice_t *`
 */
typedef struct bpo_str_slice {
    const char *const *items;
    size_t             count;
} bpo_str_slice_t;

typedef struct bpo_opt_spec {
    const char    *name;         /* Canonical long name (or `"long,s"`), NULL = end */
    char           short_name;   /* Optional short flag `'s'` (`'\0'` if none)      */
    bpo_val_type_t type;         /* Value type                                      */
    uint32_t       flags;        /* Bitmask of `bpo_opt_flags_t`                    */
    const char    *arg_name;     /* Placeholder in `--help` (e.g., `"FILE"`)        */
    const char    *help;         /* Description text for `--help`                   */
    const char    *default_val;  /* Optional default value as string (`"8080"`)     */
    const char    *implicit_val; /* Optional implicit value when given w/o `=ARG`   */
    const char    *env_var;      /* Optional direct env variable name (`"APP_PORT"`)*/
    void          *bind_ptr;     /* Optional C target variable updated on `notify`  */
    bpo_notify_fn  notify_fn;    /* Optional validation/notifier callback           */
    void          *notify_ctx;   /* User context for `notify_fn`                    */
} bpo_opt_spec_t;

#define BPO_OPT_END { NULL, '\0', BPO_TYPE_BOOL, 0u, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL }

/* Forward declarations */
typedef struct bpo_desc       bpo_desc_t;
typedef struct bpo_pos        bpo_pos_t;
typedef struct bpo_vm         bpo_vm_t;
typedef struct bpo_opt_entry  bpo_opt_entry_t;
typedef struct bpo_subcmd_def bpo_subcmd_def_t;

/* -------------------------------------------------------------------------
 * 1. `positional_options_description` (`bpo_pos_t`)
 * ------------------------------------------------------------------------- */
typedef struct bpo_pos_rule {
    char *opt_name;
    int   max_count; /* > 0 fixed count, or -1 for unlimited trailing args */
} bpo_pos_rule_t;

struct bpo_pos {
    bpo_pos_rule_t *rules;
    size_t          count;
    size_t          cap;
    bpo_alloc_t    *alloc;
};

BPO_API bool        bpo_pos_init(bpo_pos_t *pos, bpo_alloc_t *alloc);
BPO_API void        bpo_pos_destroy(bpo_pos_t *pos);
/* `max_count == -1` maps all remaining positional arguments to `opt_name` */
BPO_API bool        bpo_pos_add(bpo_pos_t *pos, const char *opt_name, int max_count);
BPO_API const char *bpo_pos_name_for(const bpo_pos_t *pos, size_t position_index);
BPO_API size_t      bpo_pos_max_total(const bpo_pos_t *pos); /* SIZE_MAX if unlimited */

/* -------------------------------------------------------------------------
 * 2. `options_description` & Subcommands (`bpo_desc_t`)
 * ------------------------------------------------------------------------- */
struct bpo_desc {
    char             *caption;
    char             *usage_head;  /* Optional usage line (e.g. `"myapp [OPTIONS] <cmd>"`) */
    size_t            line_width;  /* Default 80 columns                                  */
    bpo_opt_entry_t  *entries;
    size_t            entry_count;
    size_t            entry_cap;
    bpo_subcmd_def_t *subcmds;
    size_t            subcmd_count;
    size_t            subcmd_cap;
    bpo_alloc_t      *alloc;
};

BPO_API bool bpo_desc_init(bpo_desc_t *desc, const char *caption, size_t line_width, bpo_alloc_t *alloc);
BPO_API void bpo_desc_destroy(bpo_desc_t *desc);
BPO_API bool bpo_desc_set_usage(bpo_desc_t *desc, const char *usage_line);

/* Add single spec, explicit-count table, or `BPO_OPT_END`-terminated table */
BPO_API bool bpo_desc_add(bpo_desc_t *desc, const bpo_opt_spec_t *spec, bpo_error_t *err);
BPO_API bool bpo_desc_add_table(bpo_desc_t *desc, const bpo_opt_spec_t *specs, size_t count, bpo_error_t *err);
BPO_API bool bpo_desc_add_specs(bpo_desc_t *desc, const bpo_opt_spec_t *null_terminated_specs, bpo_error_t *err);

/* Convenience builders */
BPO_API bool bpo_desc_add_flag(
    bpo_desc_t *desc,
    const char *name_and_short,
    const char *help,
    bool       *bind_bool,
    bpo_error_t *err);

BPO_API bool bpo_desc_add_count(
    bpo_desc_t *desc,
    const char *name_and_short,
    const char *help,
    int64_t    *bind_count,
    bpo_error_t *err);

BPO_API bool bpo_desc_add_option(
    bpo_desc_t    *desc,
    const char    *name_and_short,
    bpo_val_type_t type,
    const char    *arg_name,
    const char    *default_val,
    const char    *help,
    void          *bind_ptr,
    bpo_error_t   *err);

/* Compose another `options_description` into `parent`, preserving its group caption */
BPO_API bool bpo_desc_add_group(bpo_desc_t *parent, const bpo_desc_t *group, bpo_error_t *err);

/* Register a subcommand with its own `bpo_desc_t` and optional `bpo_pos_t` */
BPO_API bool bpo_desc_add_subcmd(
    bpo_desc_t      *parent,
    const char      *name,
    const char      *summary,
    const bpo_desc_t *sub_desc,
    const bpo_pos_t  *sub_pos,
    bpo_error_t     *err);

BPO_API const bpo_desc_t *bpo_desc_find_subcmd(
    const bpo_desc_t *parent,
    const char       *name,
    const bpo_pos_t **out_pos);

/* Automatic column-aligned `--help` formatting & printing */
/* Writes help text into `buf` (if `buf_cap > 0`) and returns total bytes needed (excluding NUL) */
BPO_API size_t bpo_desc_format_help(const bpo_desc_t *desc, char *buf, size_t buf_cap);
BPO_API void   bpo_desc_print_help(const bpo_desc_t *desc, FILE *out);

/* -------------------------------------------------------------------------
 * 3. `variables_map` (`bpo_vm_t`) & `bpo_notify`
 * ------------------------------------------------------------------------- */
typedef struct bpo_vm_slot bpo_vm_slot_t;

struct bpo_vm {
    bpo_vm_slot_t *slots;
    size_t         slot_count;
    size_t         slot_cap;
    char          *subcommand;        /* Matched subcommand name (or NULL)      */
    char         **positionals;       /* Unmapped positional args (if allowed)  */
    size_t         positional_count;
    size_t         positional_cap;
    char         **unrecognized;      /* Collected unrecognized CLI/cfg tokens  */
    size_t         unrecognized_count;
    size_t         unrecognized_cap;
    bpo_alloc_t   *alloc;
};

BPO_API bool bpo_vm_init(bpo_vm_t *vm, bpo_alloc_t *alloc);
BPO_API void bpo_vm_destroy(bpo_vm_t *vm);
BPO_API void bpo_vm_clear(bpo_vm_t *vm);

/* Boost `variables_map` queries */
BPO_API bool         bpo_vm_contains(const bpo_vm_t *vm, const char *name);
BPO_API size_t       bpo_vm_count(const bpo_vm_t *vm, const char *name);
BPO_API bool         bpo_vm_defaulted(const bpo_vm_t *vm, const char *name);
BPO_API bpo_source_t bpo_vm_source(const bpo_vm_t *vm, const char *name);
BPO_API const bpo_val_t *bpo_vm_get_val(const bpo_vm_t *vm, const char *name);

/* Typed value accessors (return `fallback` if option is absent or type-mismatched) */
BPO_API bool        bpo_vm_get_bool(const bpo_vm_t *vm, const char *name, bool fallback);
BPO_API int64_t     bpo_vm_get_i64(const bpo_vm_t *vm, const char *name, int64_t fallback);
BPO_API uint64_t    bpo_vm_get_u64(const bpo_vm_t *vm, const char *name, uint64_t fallback);
BPO_API double      bpo_vm_get_f64(const bpo_vm_t *vm, const char *name, double fallback);
BPO_API const char *bpo_vm_get_str(const bpo_vm_t *vm, const char *name, const char *fallback);
BPO_API size_t      bpo_vm_get_str_list(const bpo_vm_t *vm, const char *name, const char *const **out_items);

/* Subcommand & unrecognized / raw positional inspection */
BPO_API const char *bpo_vm_subcommand(const bpo_vm_t *vm);
BPO_API size_t      bpo_vm_unrecognized(const bpo_vm_t *vm, const char *const **out_tokens);
BPO_API size_t      bpo_vm_unmapped_positionals(const bpo_vm_t *vm, const char *const **out_tokens);

/*
 * `bpo_notify`:
 *   1. Populates `default_val` for any unset options in `desc` (and active subcommand).
 *   2. Checks `BPO_OPT_REQUIRED` constraints.
 *   3. Writes values into any `bind_ptr` C pointers.
 *   4. Executes per-option `notify_fn` validators.
 */
BPO_API bool bpo_notify(bpo_vm_t *vm, const bpo_desc_t *desc, bpo_error_t *err);

/* -------------------------------------------------------------------------
 * 4. Command-Line, `.ini` / `KEY=VALUE` Config, & Environment Parsers
 *    Store directly into `vm` using Boost's layered first-stored precedence:
 *    call `bpo_parse_cmdline`, then `bpo_parse_config_*`, then `bpo_parse_env*`,
 *    then `bpo_notify` for `CLI > Config > Env > Default`!
 * ------------------------------------------------------------------------- */
typedef enum bpo_cmdline_style {
    BPO_STYLE_DEFAULT            = 0u,
    BPO_STYLE_ALLOW_UNREGISTERED = (1u << 0), /* Collect unknown options into `vm->unrecognized` */
    BPO_STYLE_ALLOW_GUESSING     = (1u << 1), /* Allow unique `--pref` prefix abbreviations      */
    BPO_STYLE_ALLOW_UNMAPPED_POS = (1u << 2)  /* Collect extra positionals into `vm->positionals`*/
} bpo_cmdline_style_t;

BPO_API bool bpo_parse_cmdline(
    bpo_vm_t         *vm,
    const bpo_desc_t *desc,
    const bpo_pos_t  *pos,   /* Optional (NULL if no mapped positionals) */
    int               argc,
    const char *const *argv, /* Standard argv (argv[0] is program name, parsed from argv[1]) */
    uint32_t          style, /* Bitmask of `bpo_cmdline_style_t` */
    bpo_error_t      *err);

/* Parse `.ini` / `KEY=VALUE` configuration from in-memory string or file path */
BPO_API bool bpo_parse_config_str(
    bpo_vm_t         *vm,
    const bpo_desc_t *desc,
    const char       *content,
    bool              allow_unregistered,
    bpo_error_t      *err);

BPO_API bool bpo_parse_config_file(
    bpo_vm_t         *vm,
    const bpo_desc_t *desc,
    const char       *filepath,
    bool              allow_unregistered,
    bpo_error_t      *err);

/* Environment variable mapper callback: return mapped option name (or NULL/"" to skip) */
typedef const char *(*bpo_env_mapper_fn)(
    const char *env_name,
    char       *name_buf,
    size_t      name_buf_cap,
    void       *user_ctx);

/*
 * Parse environment variables:
 *   - Always resolves any explicit `.env_var` bindings declared on options in `desc`.
 *   - If `prefix != NULL` (e.g. `"MYAPP_"`), also maps `MYAPP_FOO_BAR` to matching
 *     options `"foo-bar"`, `"foo_bar"`, or `"foo.bar"` in `desc`!
 *   - Pass `envp == NULL` to read the process `environ`, or pass an explicit
 *     `NULL`-terminated `KEY=VALUE` array for hermetic testing.
 */
BPO_API bool bpo_parse_env(
    bpo_vm_t          *vm,
    const bpo_desc_t  *desc,
    const char        *prefix,
    const char *const *envp,
    bpo_error_t       *err);

BPO_API bool bpo_parse_env_custom(
    bpo_vm_t          *vm,
    const bpo_desc_t  *desc,
    bpo_env_mapper_fn  mapper,
    void              *user_ctx,
    const char *const *envp,
    bpo_error_t       *err);

#ifdef __cplusplus
}
#endif

#endif /* BPO_H_INCLUDED */

#ifdef BPO_IMPLEMENTATION
#ifndef BPO_IMPLEMENTATION_INCLUDED
#define BPO_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BPO_AMALGAMATED 1

/* --- Begin bpo_internal.h --- */
/*
 * bpo_internal.h - Internal data structures & helpers for Boost.Program_options C port
 */

#ifndef BPO_INTERNAL_H_INCLUDED
#define BPO_INTERNAL_H_INCLUDED

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#ifndef BPO_INTERNAL
#  if defined(BPO_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BPO_INTERNAL static __attribute__((unused))
#    else
#      define BPO_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BPO_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BPO_INTERNAL
#  endif
#endif

#define BPO_DEFAULT_ALIGN (sizeof(void *) > 8u ? sizeof(void *) : 8u)

struct bpo_opt_entry {
    char          *group_caption; /* Group section caption for `--help` */
    char          *long_name;     /* Canonical option name              */
    char           short_name;    /* Optional short character (`'\0'`)  */
    bpo_val_type_t type;
    uint32_t       flags;
    char          *arg_name;
    char          *help;
    char          *default_val;
    char          *implicit_val;
    char          *env_var;
    void          *bind_ptr;
    bpo_notify_fn  notify_fn;
    void          *notify_ctx;
};

struct bpo_subcmd_def {
    char             *name;
    char             *summary;
    const bpo_desc_t *desc;
    const bpo_pos_t  *pos;
};

struct bpo_vm_slot {
    char        *name;
    bpo_val_t    val;
    bpo_source_t source;
    size_t       occurrences;
    bool         defaulted;
};

static inline bpo_alloc_t *bpo_resolve_alloc(bpo_alloc_t *a) {
    return a ? a : bpo_default_alloc();
}

static inline void *bpo_alloc(bpo_alloc_t *a, size_t bytes) {
    if (bytes == 0) bytes = 1u;
    return a->alloc_fn(bytes, BPO_DEFAULT_ALIGN, a->ctx);
}

static inline void bpo_free(bpo_alloc_t *a, void *ptr, size_t bytes) {
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    a->free_fn(ptr, bytes, BPO_DEFAULT_ALIGN, a->ctx);
}

static inline char *bpo_strdup(bpo_alloc_t *a, const char *s) {
    if (!s) return NULL;
    size_t len = strlen(s);
    char *copy = (char *)bpo_alloc(a, len + 1u);
    if (!copy) return NULL;
    memcpy(copy, s, len + 1u);
    return copy;
}

static inline char *bpo_strndup(bpo_alloc_t *a, const char *s, size_t len) {
    if (!s) return NULL;
    char *copy = (char *)bpo_alloc(a, len + 1u);
    if (!copy) return NULL;
    if (len > 0) memcpy(copy, s, len);
    copy[len] = '\0';
    return copy;
}

static inline void bpo_strfree(bpo_alloc_t *a, char *s) {
    if (!s) return;
    bpo_free(a, s, strlen(s) + 1u);
}

static inline bool bpo_opt_takes_value(const bpo_opt_entry_t *e) {
    return e->type != BPO_TYPE_BOOL && e->type != BPO_TYPE_COUNT;
}

static inline bool bpo_opt_is_composing(const bpo_opt_entry_t *e) {
    return e->type == BPO_TYPE_STRING_LIST ||
           e->type == BPO_TYPE_COUNT ||
           (e->flags & BPO_OPT_COMPOSING) != 0;
}

/* Internal cross-file functions */
BPO_INTERNAL void bpo_set_error(
    bpo_error_t   *err,
    bpo_err_code_t code,
    size_t         line,
    const char    *opt,
    const char    *fmt,
    ...);

BPO_INTERNAL const bpo_opt_entry_t *bpo_desc_find_long(
    const bpo_desc_t *desc,
    const char       *name,
    size_t            name_len,
    bool              allow_guessing,
    bool             *out_ambiguous,
    bool             *out_negated);

BPO_INTERNAL const bpo_opt_entry_t *bpo_desc_find_short(
    const bpo_desc_t *desc,
    char              short_ch);

BPO_INTERNAL bool bpo_parse_scalar_str(
    bpo_alloc_t    *alloc,
    bpo_val_type_t  type,
    const char     *raw,
    const char     *opt_label,
    bpo_val_t      *out_val,
    bpo_error_t    *err);

BPO_INTERNAL void bpo_val_destroy(bpo_alloc_t *alloc, bpo_val_t *val);

BPO_INTERNAL bool bpo_vm_store_option(
    bpo_vm_t              *vm,
    const bpo_opt_entry_t *entry,
    const char            *raw_val,
    bpo_source_t           source,
    bool                   is_defaulted,
    size_t                 cfg_line,
    bpo_error_t           *err);

BPO_INTERNAL bool bpo_vm_push_unrecognized(bpo_vm_t *vm, const char *tok);
BPO_INTERNAL bool bpo_vm_push_positional(bpo_vm_t *vm, const char *tok);
BPO_INTERNAL bool bpo_vm_set_subcommand(bpo_vm_t *vm, const char *name);

#endif /* BPO_INTERNAL_H_INCLUDED */
/* --- End bpo_internal.h --- */

/* --- Begin bpo_desc.c --- */
/*
 * bpo_desc.c - Allocator, diagnostics, positional rules, options_description,
 *              subcommands, and automatic column-aligned `--help` formatter
 */


/* -------------------------------------------------------------------------
 * Default Allocator (`booster_alloc_t` compatible)
 * ------------------------------------------------------------------------- */
static void *bpo_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0) bytes = 1u;
    if (align <= 16u) {
        return malloc(bytes);
    }
    if ((align & (align - 1u)) != 0) {
        size_t p = 16u;
        while (p < align) p <<= 1u;
        align = p;
    }
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) return NULL;
    uintptr_t start = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    return (void *)aligned;
}

static void bpo_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) return;
    if (align <= 16u) {
        free(ptr);
    } else {
        free(((void **)ptr)[-1]);
    }
}

static bpo_alloc_t g_bpo_default_alloc = { bpo_default_alloc_fn, bpo_default_free_fn, NULL };

BPO_API bpo_alloc_t *bpo_default_alloc(void) {
    return &g_bpo_default_alloc;
}

/* -------------------------------------------------------------------------
 * Diagnostics
 * ------------------------------------------------------------------------- */
BPO_API void bpo_error_clear(bpo_error_t *err) {
    if (!err) return;
    err->code = BPO_ERR_NONE;
    err->line = 0;
    err->option[0] = '\0';
    err->message[0] = '\0';
}

BPO_API const char *bpo_err_code_str(bpo_err_code_t code) {
    switch (code) {
        case BPO_ERR_NONE:                 return "none";
        case BPO_ERR_OOM:                  return "out of memory";
        case BPO_ERR_INVALID_SPEC:         return "invalid option specification";
        case BPO_ERR_UNKNOWN_OPTION:       return "unknown option";
        case BPO_ERR_AMBIGUOUS_OPTION:     return "ambiguous option prefix";
        case BPO_ERR_MISSING_VALUE:        return "missing required option value";
        case BPO_ERR_UNEXPECTED_VALUE:     return "option does not accept a value";
        case BPO_ERR_INVALID_VALUE:        return "invalid option value";
        case BPO_ERR_MULTIPLE_OCCURRENCES: return "multiple occurrences of non-composing option";
        case BPO_ERR_TOO_MANY_POSITIONALS: return "too many positional arguments";
        case BPO_ERR_MISSING_REQUIRED:     return "missing required option";
        case BPO_ERR_CONFIG_SYNTAX:        return "configuration syntax error";
        case BPO_ERR_IO:                   return "I/O error";
        case BPO_ERR_NOTIFY_FAILED:        return "option validation callback failed";
        default:                           return "error";
    }
}

BPO_INTERNAL void bpo_set_error(
    bpo_error_t   *err,
    bpo_err_code_t code,
    size_t         line,
    const char    *opt,
    const char    *fmt,
    ...)
{
    if (!err) return;
    err->code = code;
    err->line = line;
    if (opt) {
        size_t len = strlen(opt);
        if (len >= sizeof(err->option)) len = sizeof(err->option) - 1u;
        memcpy(err->option, opt, len);
        err->option[len] = '\0';
    } else {
        err->option[0] = '\0';
    }
    if (fmt) {
        va_list ap;
        va_start(ap, fmt);
        (void)vsnprintf(err->message, sizeof(err->message), fmt, ap);
        va_end(ap);
    } else {
        err->message[0] = '\0';
    }
}

/* -------------------------------------------------------------------------
 * 1. `positional_options_description` (`bpo_pos_t`)
 * ------------------------------------------------------------------------- */
BPO_API bool bpo_pos_init(bpo_pos_t *pos, bpo_alloc_t *alloc) {
    if (!pos) return false;
    pos->rules = NULL;
    pos->count = 0;
    pos->cap   = 0;
    pos->alloc = bpo_resolve_alloc(alloc);
    return true;
}

BPO_API void bpo_pos_destroy(bpo_pos_t *pos) {
    if (!pos) return;
    for (size_t i = 0; i < pos->count; ++i) {
        bpo_strfree(pos->alloc, pos->rules[i].opt_name);
    }
    if (pos->rules) {
        bpo_free(pos->alloc, pos->rules, pos->cap * sizeof(bpo_pos_rule_t));
    }
    pos->rules = NULL;
    pos->count = 0;
    pos->cap   = 0;
}

BPO_API bool bpo_pos_add(bpo_pos_t *pos, const char *opt_name, int max_count) {
    if (!pos || !opt_name || opt_name[0] == '\0' || max_count == 0 || max_count < -1) {
        return false;
    }
    if (pos->count > 0 && pos->rules[pos->count - 1u].max_count < 0) {
        /* Cannot add rules after an unlimited (-1) trailing rule */
        return false;
    }
    if (pos->count == pos->cap) {
        size_t new_cap = (pos->cap == 0) ? 4u : (pos->cap * 2u);
        bpo_pos_rule_t *nr = (bpo_pos_rule_t *)bpo_alloc(pos->alloc, new_cap * sizeof(bpo_pos_rule_t));
        if (!nr) return false;
        if (pos->count > 0) {
            memcpy(nr, pos->rules, pos->count * sizeof(bpo_pos_rule_t));
        }
        bpo_free(pos->alloc, pos->rules, pos->cap * sizeof(bpo_pos_rule_t));
        pos->rules = nr;
        pos->cap   = new_cap;
    }
    char *dup = bpo_strdup(pos->alloc, opt_name);
    if (!dup) return false;
    pos->rules[pos->count].opt_name  = dup;
    pos->rules[pos->count].max_count = max_count;
    pos->count++;
    return true;
}

BPO_API const char *bpo_pos_name_for(const bpo_pos_t *pos, size_t position_index) {
    if (!pos) return NULL;
    size_t cursor = 0;
    for (size_t i = 0; i < pos->count; ++i) {
        if (pos->rules[i].max_count < 0) {
            return pos->rules[i].opt_name;
        }
        size_t span = (size_t)pos->rules[i].max_count;
        if (position_index < cursor + span) {
            return pos->rules[i].opt_name;
        }
        cursor += span;
    }
    return NULL;
}

BPO_API size_t bpo_pos_max_total(const bpo_pos_t *pos) {
    if (!pos) return 0;
    size_t total = 0;
    for (size_t i = 0; i < pos->count; ++i) {
        if (pos->rules[i].max_count < 0) return SIZE_MAX;
        total += (size_t)pos->rules[i].max_count;
    }
    return total;
}

/* -------------------------------------------------------------------------
 * 2. `options_description` & Subcommands (`bpo_desc_t`)
 * ------------------------------------------------------------------------- */
static void bpo_entry_free_fields(bpo_alloc_t *a, bpo_opt_entry_t *e) {
    bpo_strfree(a, e->group_caption);
    bpo_strfree(a, e->long_name);
    bpo_strfree(a, e->arg_name);
    bpo_strfree(a, e->help);
    bpo_strfree(a, e->default_val);
    bpo_strfree(a, e->implicit_val);
    bpo_strfree(a, e->env_var);
}

BPO_API bool bpo_desc_init(bpo_desc_t *desc, const char *caption, size_t line_width, bpo_alloc_t *alloc) {
    if (!desc) return false;
    bpo_alloc_t *a = bpo_resolve_alloc(alloc);
    char *cap_dup = NULL;
    if (caption) {
        cap_dup = bpo_strdup(a, caption);
        if (!cap_dup) return false;
    }
    desc->caption      = cap_dup;
    desc->usage_head   = NULL;
    desc->line_width   = (line_width >= 40u) ? line_width : 80u;
    desc->entries      = NULL;
    desc->entry_count  = 0;
    desc->entry_cap    = 0;
    desc->subcmds      = NULL;
    desc->subcmd_count = 0;
    desc->subcmd_cap   = 0;
    desc->alloc        = a;
    return true;
}

BPO_API void bpo_desc_destroy(bpo_desc_t *desc) {
    if (!desc) return;
    bpo_alloc_t *a = desc->alloc;
    bpo_strfree(a, desc->caption);
    bpo_strfree(a, desc->usage_head);
    for (size_t i = 0; i < desc->entry_count; ++i) {
        bpo_entry_free_fields(a, &desc->entries[i]);
    }
    if (desc->entries) {
        bpo_free(a, desc->entries, desc->entry_cap * sizeof(bpo_opt_entry_t));
    }
    for (size_t i = 0; i < desc->subcmd_count; ++i) {
        bpo_strfree(a, desc->subcmds[i].name);
        bpo_strfree(a, desc->subcmds[i].summary);
    }
    if (desc->subcmds) {
        bpo_free(a, desc->subcmds, desc->subcmd_cap * sizeof(bpo_subcmd_def_t));
    }
    memset(desc, 0, sizeof(*desc));
}

BPO_API bool bpo_desc_set_usage(bpo_desc_t *desc, const char *usage_line) {
    if (!desc) return false;
    char *dup = NULL;
    if (usage_line) {
        dup = bpo_strdup(desc->alloc, usage_line);
        if (!dup) return false;
    }
    bpo_strfree(desc->alloc, desc->usage_head);
    desc->usage_head = dup;
    return true;
}

static bool bpo_desc_add_internal(
    bpo_desc_t           *desc,
    const char           *group_caption,
    const bpo_opt_spec_t *spec,
    bpo_error_t          *err)
{
    bpo_error_clear(err);
    if (!desc || !spec || !spec->name) {
        bpo_set_error(err, BPO_ERR_INVALID_SPEC, 0, NULL, "null option specification");
        return false;
    }

    /* Parse `"long,s"` or `"long"` */
    const char *comma = strchr(spec->name, ',');
    size_t long_len = comma ? (size_t)(comma - spec->name) : strlen(spec->name);
    char short_ch = spec->short_name;
    if (comma) {
        if (comma[1] == '\0' || comma[2] != '\0') {
            bpo_set_error(err, BPO_ERR_INVALID_SPEC, 0, spec->name,
                          "invalid short option suffix in '%s'", spec->name);
            return false;
        }
        short_ch = comma[1];
    }
    if (long_len == 0 && short_ch == '\0') {
        bpo_set_error(err, BPO_ERR_INVALID_SPEC, 0, spec->name, "option must have a long or short name");
        return false;
    }

    /* Check duplicates */
    for (size_t i = 0; i < desc->entry_count; ++i) {
        const bpo_opt_entry_t *ex = &desc->entries[i];
        if (long_len > 0 && strlen(ex->long_name) == long_len &&
            memcmp(ex->long_name, spec->name, long_len) == 0)
        {
            bpo_set_error(err, BPO_ERR_INVALID_SPEC, 0, ex->long_name,
                          "duplicate option '--%s'", ex->long_name);
            return false;
        }
        if (short_ch != '\0' && ex->short_name == short_ch) {
            char sbuf[3] = { '-', short_ch, '\0' };
            bpo_set_error(err, BPO_ERR_INVALID_SPEC, 0, sbuf,
                          "duplicate short option '-%c'", short_ch);
            return false;
        }
    }

    if (desc->entry_count == desc->entry_cap) {
        size_t new_cap = (desc->entry_cap == 0) ? 8u : (desc->entry_cap * 2u);
        bpo_opt_entry_t *ne = (bpo_opt_entry_t *)bpo_alloc(desc->alloc, new_cap * sizeof(bpo_opt_entry_t));
        if (!ne) {
            bpo_set_error(err, BPO_ERR_OOM, 0, spec->name, "out of memory");
            return false;
        }
        if (desc->entry_count > 0) {
            memcpy(ne, desc->entries, desc->entry_count * sizeof(bpo_opt_entry_t));
        }
        bpo_free(desc->alloc, desc->entries, desc->entry_cap * sizeof(bpo_opt_entry_t));
        desc->entries   = ne;
        desc->entry_cap = new_cap;
    }

    bpo_alloc_t *a = desc->alloc;
    bpo_opt_entry_t e;
    memset(&e, 0, sizeof(e));
    e.short_name = short_ch;
    e.type       = spec->type;
    e.flags      = spec->flags;
    e.bind_ptr   = spec->bind_ptr;
    e.notify_fn  = spec->notify_fn;
    e.notify_ctx = spec->notify_ctx;

    e.long_name = bpo_strndup(a, spec->name, long_len);
    if (!e.long_name) goto oom;

    if (group_caption) {
        e.group_caption = bpo_strdup(a, group_caption);
        if (!e.group_caption) goto oom;
    }
    if (spec->arg_name) {
        e.arg_name = bpo_strdup(a, spec->arg_name);
        if (!e.arg_name) goto oom;
    }
    if (spec->help) {
        e.help = bpo_strdup(a, spec->help);
        if (!e.help) goto oom;
    }
    if (spec->default_val) {
        e.default_val = bpo_strdup(a, spec->default_val);
        if (!e.default_val) goto oom;
    }
    if (spec->implicit_val) {
        e.implicit_val = bpo_strdup(a, spec->implicit_val);
        if (!e.implicit_val) goto oom;
    }
    if (spec->env_var) {
        e.env_var = bpo_strdup(a, spec->env_var);
        if (!e.env_var) goto oom;
    }

    desc->entries[desc->entry_count++] = e;
    return true;

oom:
    bpo_entry_free_fields(a, &e);
    bpo_set_error(err, BPO_ERR_OOM, 0, spec->name, "out of memory");
    return false;
}

BPO_API bool bpo_desc_add(bpo_desc_t *desc, const bpo_opt_spec_t *spec, bpo_error_t *err) {
    if (!desc) {
        bpo_set_error(err, BPO_ERR_INVALID_SPEC, 0, NULL, "null options_description");
        return false;
    }
    return bpo_desc_add_internal(desc, desc->caption, spec, err);
}

BPO_API bool bpo_desc_add_table(bpo_desc_t *desc, const bpo_opt_spec_t *specs, size_t count, bpo_error_t *err) {
    bpo_error_clear(err);
    if (!desc || (!specs && count > 0)) {
        bpo_set_error(err, BPO_ERR_INVALID_SPEC, 0, NULL, "invalid option table");
        return false;
    }
    for (size_t i = 0; i < count; ++i) {
        if (!bpo_desc_add(desc, &specs[i], err)) return false;
    }
    return true;
}

BPO_API bool bpo_desc_add_specs(bpo_desc_t *desc, const bpo_opt_spec_t *null_terminated_specs, bpo_error_t *err) {
    bpo_error_clear(err);
    if (!desc || !null_terminated_specs) {
        bpo_set_error(err, BPO_ERR_INVALID_SPEC, 0, NULL, "invalid option table");
        return false;
    }
    for (size_t i = 0; null_terminated_specs[i].name != NULL || null_terminated_specs[i].short_name != '\0'; ++i) {
        const bpo_opt_spec_t *sp = &null_terminated_specs[i];
        bpo_opt_spec_t normalized = *sp;
        if (!normalized.name) normalized.name = "";
        if (!bpo_desc_add(desc, &normalized, err)) return false;
    }
    return true;
}

BPO_API bool bpo_desc_add_flag(
    bpo_desc_t  *desc,
    const char  *name_and_short,
    const char  *help,
    bool        *bind_bool,
    bpo_error_t *err)
{
    bpo_opt_spec_t sp;
    memset(&sp, 0, sizeof(sp));
    sp.name     = name_and_short;
    sp.type     = BPO_TYPE_BOOL;
    sp.help     = help;
    sp.bind_ptr = bind_bool;
    return bpo_desc_add(desc, &sp, err);
}

BPO_API bool bpo_desc_add_count(
    bpo_desc_t  *desc,
    const char  *name_and_short,
    const char  *help,
    int64_t     *bind_count,
    bpo_error_t *err)
{
    bpo_opt_spec_t sp;
    memset(&sp, 0, sizeof(sp));
    sp.name     = name_and_short;
    sp.type     = BPO_TYPE_COUNT;
    sp.flags    = BPO_OPT_COMPOSING;
    sp.help     = help;
    sp.bind_ptr = bind_count;
    return bpo_desc_add(desc, &sp, err);
}

BPO_API bool bpo_desc_add_option(
    bpo_desc_t    *desc,
    const char    *name_and_short,
    bpo_val_type_t type,
    const char    *arg_name,
    const char    *default_val,
    const char    *help,
    void          *bind_ptr,
    bpo_error_t   *err)
{
    bpo_opt_spec_t sp;
    memset(&sp, 0, sizeof(sp));
    sp.name        = name_and_short;
    sp.type        = type;
    sp.arg_name    = arg_name;
    sp.default_val = default_val;
    sp.help        = help;
    sp.bind_ptr    = bind_ptr;
    return bpo_desc_add(desc, &sp, err);
}

BPO_API bool bpo_desc_add_group(bpo_desc_t *parent, const bpo_desc_t *group, bpo_error_t *err) {
    bpo_error_clear(err);
    if (!parent || !group) {
        bpo_set_error(err, BPO_ERR_INVALID_SPEC, 0, NULL, "null group in bpo_desc_add_group");
        return false;
    }
    for (size_t i = 0; i < group->entry_count; ++i) {
        const bpo_opt_entry_t *ge = &group->entries[i];
        bpo_opt_spec_t sp;
        sp.name         = ge->long_name;
        sp.short_name   = ge->short_name;
        sp.type         = ge->type;
        sp.flags        = ge->flags;
        sp.arg_name     = ge->arg_name;
        sp.help         = ge->help;
        sp.default_val  = ge->default_val;
        sp.implicit_val = ge->implicit_val;
        sp.env_var      = ge->env_var;
        sp.bind_ptr     = ge->bind_ptr;
        sp.notify_fn    = ge->notify_fn;
        sp.notify_ctx   = ge->notify_ctx;
        const char *cap = ge->group_caption ? ge->group_caption : group->caption;
        if (!bpo_desc_add_internal(parent, cap, &sp, err)) return false;
    }
    return true;
}

BPO_API bool bpo_desc_add_subcmd(
    bpo_desc_t      *parent,
    const char      *name,
    const char      *summary,
    const bpo_desc_t *sub_desc,
    const bpo_pos_t  *sub_pos,
    bpo_error_t     *err)
{
    bpo_error_clear(err);
    if (!parent || !name || name[0] == '\0' || name[0] == '-') {
        bpo_set_error(err, BPO_ERR_INVALID_SPEC, 0, name, "invalid subcommand name");
        return false;
    }
    for (size_t i = 0; i < parent->subcmd_count; ++i) {
        if (strcmp(parent->subcmds[i].name, name) == 0) {
            bpo_set_error(err, BPO_ERR_INVALID_SPEC, 0, name, "duplicate subcommand '%s'", name);
            return false;
        }
    }
    if (parent->subcmd_count == parent->subcmd_cap) {
        size_t new_cap = (parent->subcmd_cap == 0) ? 4u : (parent->subcmd_cap * 2u);
        bpo_subcmd_def_t *ns = (bpo_subcmd_def_t *)bpo_alloc(parent->alloc, new_cap * sizeof(bpo_subcmd_def_t));
        if (!ns) {
            bpo_set_error(err, BPO_ERR_OOM, 0, name, "out of memory");
            return false;
        }
        if (parent->subcmd_count > 0) {
            memcpy(ns, parent->subcmds, parent->subcmd_count * sizeof(bpo_subcmd_def_t));
        }
        bpo_free(parent->alloc, parent->subcmds, parent->subcmd_cap * sizeof(bpo_subcmd_def_t));
        parent->subcmds    = ns;
        parent->subcmd_cap = new_cap;
    }
    char *ndup = bpo_strdup(parent->alloc, name);
    if (!ndup) {
        bpo_set_error(err, BPO_ERR_OOM, 0, name, "out of memory");
        return false;
    }
    char *sdup = NULL;
    if (summary) {
        sdup = bpo_strdup(parent->alloc, summary);
        if (!sdup) {
            bpo_strfree(parent->alloc, ndup);
            bpo_set_error(err, BPO_ERR_OOM, 0, name, "out of memory");
            return false;
        }
    }
    bpo_subcmd_def_t *dst = &parent->subcmds[parent->subcmd_count++];
    dst->name    = ndup;
    dst->summary = sdup;
    dst->desc    = sub_desc;
    dst->pos     = sub_pos;
    return true;
}

BPO_API const bpo_desc_t *bpo_desc_find_subcmd(
    const bpo_desc_t *parent,
    const char       *name,
    const bpo_pos_t **out_pos)
{
    if (out_pos) *out_pos = NULL;
    if (!parent || !name) return NULL;
    for (size_t i = 0; i < parent->subcmd_count; ++i) {
        if (strcmp(parent->subcmds[i].name, name) == 0) {
            if (out_pos) *out_pos = parent->subcmds[i].pos;
            return parent->subcmds[i].desc;
        }
    }
    return NULL;
}

/* -------------------------------------------------------------------------
 * Option Lookup (Exact, Negated `--no-<flag>`, & Unique Prefix Guessing)
 * ------------------------------------------------------------------------- */
BPO_INTERNAL const bpo_opt_entry_t *bpo_desc_find_long(
    const bpo_desc_t *desc,
    const char       *name,
    size_t            name_len,
    bool              allow_guessing,
    bool             *out_ambiguous,
    bool             *out_negated)
{
    if (out_ambiguous) *out_ambiguous = false;
    if (out_negated) *out_negated = false;
    if (!desc || !name || name_len == 0) return NULL;

    /* 1. Exact long-name match */
    for (size_t i = 0; i < desc->entry_count; ++i) {
        const bpo_opt_entry_t *e = &desc->entries[i];
        if (e->long_name[0] != '\0' &&
            strlen(e->long_name) == name_len &&
            memcmp(e->long_name, name, name_len) == 0)
        {
            return e;
        }
    }

    /* 2. `--no-<name>` negation on boolean flags */
    if (name_len > 3u && memcmp(name, "no-", 3u) == 0) {
        const char *base = name + 3u;
        size_t base_len = name_len - 3u;
        for (size_t i = 0; i < desc->entry_count; ++i) {
            const bpo_opt_entry_t *e = &desc->entries[i];
            if (e->type == BPO_TYPE_BOOL &&
                strlen(e->long_name) == base_len &&
                memcmp(e->long_name, base, base_len) == 0)
            {
                if (out_negated) *out_negated = true;
                return e;
            }
        }
    }

    /* 3. Optional Boost prefix guessing (`BPO_STYLE_ALLOW_GUESSING`) */
    if (allow_guessing) {
        const bpo_opt_entry_t *match = NULL;
        size_t hits = 0;
        for (size_t i = 0; i < desc->entry_count; ++i) {
            const bpo_opt_entry_t *e = &desc->entries[i];
            size_t elen = strlen(e->long_name);
            if (elen > name_len && memcmp(e->long_name, name, name_len) == 0) {
                match = e;
                hits++;
            }
        }
        if (hits == 1u) return match;
        if (hits > 1u && out_ambiguous) *out_ambiguous = true;
    }
    return NULL;
}

BPO_INTERNAL const bpo_opt_entry_t *bpo_desc_find_short(
    const bpo_desc_t *desc,
    char              short_ch)
{
    if (!desc || short_ch == '\0') return NULL;
    for (size_t i = 0; i < desc->entry_count; ++i) {
        if (desc->entries[i].short_name == short_ch) {
            return &desc->entries[i];
        }
    }
    return NULL;
}

/* -------------------------------------------------------------------------
 * Automatic Column-Aligned & Word-Wrapped `--help` Generator
 * ------------------------------------------------------------------------- */
typedef struct {
    char  *buf;
    size_t cap;
    size_t len;
} help_writer_t;

static void hw_putc(help_writer_t *w, char c) {
    if (w->buf && w->cap > 0 && w->len + 1u < w->cap) {
        w->buf[w->len] = c;
    }
    w->len++;
}

static void hw_puts(help_writer_t *w, const char *s) {
    if (!s) return;
    while (*s) hw_putc(w, *s++);
}

static void hw_putn(help_writer_t *w, const char *s, size_t n) {
    for (size_t i = 0; i < n; ++i) hw_putc(w, s[i]);
}

static void hw_spaces(help_writer_t *w, size_t count) {
    for (size_t i = 0; i < count; ++i) hw_putc(w, ' ');
}

/* Format left column of an option entry into `out` and return its length */
static size_t format_opt_left(const bpo_opt_entry_t *e, char *out, size_t out_cap) {
    help_writer_t w = { out, out_cap, 0 };
    hw_puts(&w, "  ");
    if (e->short_name != '\0') {
        hw_putc(&w, '-');
        hw_putc(&w, e->short_name);
        if (e->long_name[0] != '\0') {
            hw_puts(&w, ", ");
        }
    } else if (e->long_name[0] != '\0') {
        hw_puts(&w, "    ");
    }

    if (e->long_name[0] != '\0') {
        if (e->type == BPO_TYPE_BOOL && (e->flags & BPO_OPT_NEGATABLE)) {
            hw_puts(&w, "--[no-]");
        } else {
            hw_puts(&w, "--");
        }
        hw_puts(&w, e->long_name);
    }

    if (bpo_opt_takes_value(e)) {
        const char *arg = e->arg_name ? e->arg_name : "ARG";
        hw_putc(&w, ' ');
        if (e->implicit_val) {
            hw_puts(&w, "[=");
            hw_puts(&w, arg);
            hw_puts(&w, "(=");
            hw_puts(&w, e->implicit_val);
            hw_puts(&w, ")]");
        } else {
            hw_puts(&w, arg);
        }
        if (e->flags & BPO_OPT_MULTITOKEN) {
            hw_puts(&w, "...");
        }
    }

    if (out && out_cap > 0) {
        size_t nul = (w.len < out_cap) ? w.len : (out_cap - 1u);
        out[nul] = '\0';
    }
    return w.len;
}

/* Word-wrap `text` starting at `start_col`, indenting wrapped lines to `indent_col` */
static void hw_wrap_text(
    help_writer_t *w,
    const char    *text,
    size_t         cur_col,
    size_t         indent_col,
    size_t         line_width)
{
    if (!text || text[0] == '\0') {
        hw_putc(w, '\n');
        return;
    }

    const char *p = text;
    while (*p) {
        if (*p == '\n') {
            hw_putc(w, '\n');
            p++;
            if (*p) {
                hw_spaces(w, indent_col);
                cur_col = indent_col;
            }
            continue;
        }
        while (*p == ' ' || *p == '\t') p++;
        if (!*p || *p == '\n') continue;

        /* Measure next word */
        const char *word_start = p;
        while (*p && *p != ' ' && *p != '\t' && *p != '\n') p++;
        size_t word_len = (size_t)(p - word_start);

        if (cur_col > indent_col && cur_col + 1u + word_len > line_width) {
            hw_putc(w, '\n');
            hw_spaces(w, indent_col);
            cur_col = indent_col;
        } else if (cur_col > indent_col) {
            hw_putc(w, ' ');
            cur_col++;
        }

        hw_putn(w, word_start, word_len);
        cur_col += word_len;
    }
    hw_putc(w, '\n');
}

static bool same_caption(const char *a, const char *b) {
    if (a == b) return true;
    if (!a || !b) return false;
    return strcmp(a, b) == 0;
}

BPO_API size_t bpo_desc_format_help(const bpo_desc_t *desc, char *buf, size_t buf_cap) {
    if (!desc) {
        if (buf && buf_cap > 0) buf[0] = '\0';
        return 0;
    }

    help_writer_t w = { buf, buf_cap, 0 };
    size_t line_w = (desc->line_width >= 40u) ? desc->line_width : 80u;
    size_t max_left_pad = line_w / 2u;
    if (max_left_pad > 36u) max_left_pad = 36u;

    /* 1. Compute aligned description start column across all visible options & subcommands */
    size_t desc_col = 22u;
    for (size_t i = 0; i < desc->entry_count; ++i) {
        const bpo_opt_entry_t *e = &desc->entries[i];
        if (e->flags & BPO_OPT_HIDDEN) continue;
        size_t left_len = format_opt_left(e, NULL, 0);
        if (left_len + 2u <= max_left_pad && left_len + 2u > desc_col) {
            desc_col = left_len + 2u;
        }
    }
    for (size_t i = 0; i < desc->subcmd_count; ++i) {
        size_t slen = 2u + strlen(desc->subcmds[i].name);
        if (slen + 2u <= max_left_pad && slen + 2u > desc_col) {
            desc_col = slen + 2u;
        }
    }
    if (desc_col > max_left_pad) desc_col = max_left_pad;

    /* 2. Optional Usage header */
    if (desc->usage_head && desc->usage_head[0] != '\0') {
        hw_puts(&w, "Usage: ");
        hw_puts(&w, desc->usage_head);
        hw_putc(&w, '\n');
        if (desc->entry_count > 0 || desc->subcmd_count > 0) {
            hw_putc(&w, '\n');
        }
    }

    /* 3. Render visible options grouped by section caption */
    bool any_section_printed = false;
    for (size_t i = 0; i < desc->entry_count; ++i) {
        const bpo_opt_entry_t *ei = &desc->entries[i];
        if (ei->flags & BPO_OPT_HIDDEN) continue;

        /* Skip if this group caption was already emitted earlier */
        bool seen_before = false;
        for (size_t prev = 0; prev < i; ++prev) {
            if (desc->entries[prev].flags & BPO_OPT_HIDDEN) continue;
            if (same_caption(desc->entries[prev].group_caption, ei->group_caption)) {
                seen_before = true;
                break;
            }
        }
        if (seen_before) continue;

        if (any_section_printed) hw_putc(&w, '\n');
        any_section_printed = true;

        const char *cap = ei->group_caption ? ei->group_caption : desc->caption;
        if (cap && cap[0] != '\0') {
            hw_puts(&w, cap);
            hw_puts(&w, ":\n");
        }

        for (size_t j = i; j < desc->entry_count; ++j) {
            const bpo_opt_entry_t *e = &desc->entries[j];
            if (e->flags & BPO_OPT_HIDDEN) continue;
            if (!same_caption(e->group_caption, ei->group_caption)) continue;

            char left_buf[160];
            size_t left_len = format_opt_left(e, left_buf, sizeof(left_buf));
            hw_puts(&w, left_buf);

            /* Build right-column description + metadata suffixes */
            char rhs[768];
            size_t rpos = 0;
            rhs[0] = '\0';
            if (e->help && e->help[0] != '\0') {
                rpos += (size_t)snprintf(rhs + rpos, sizeof(rhs) - rpos, "%s", e->help);
            }
            if ((e->flags & BPO_OPT_REQUIRED) && rpos + 16u < sizeof(rhs)) {
                rpos += (size_t)snprintf(rhs + rpos, sizeof(rhs) - rpos, "%s[required]",
                                         rpos > 0 ? " " : "");
            }
            if (e->default_val && rpos + strlen(e->default_val) + 8u < sizeof(rhs)) {
                rpos += (size_t)snprintf(rhs + rpos, sizeof(rhs) - rpos, "%s(=%s)",
                                         rpos > 0 ? " " : "", e->default_val);
            }
            if (e->env_var && rpos + strlen(e->env_var) + 12u < sizeof(rhs)) {
                (void)snprintf(rhs + rpos, sizeof(rhs) - rpos, "%s(env: %s)",
                               rpos > 0 ? " " : "", e->env_var);
            }

            if (rhs[0] == '\0') {
                hw_putc(&w, '\n');
            } else if (left_len + 2u <= desc_col) {
                hw_spaces(&w, desc_col - left_len);
                hw_wrap_text(&w, rhs, desc_col, desc_col, line_w);
            } else {
                hw_putc(&w, '\n');
                hw_spaces(&w, desc_col);
                hw_wrap_text(&w, rhs, desc_col, desc_col, line_w);
            }
        }
    }

    /* 4. Render Subcommands section if any */
    if (desc->subcmd_count > 0) {
        if (any_section_printed) hw_putc(&w, '\n');
        hw_puts(&w, "Subcommands:\n");
        for (size_t i = 0; i < desc->subcmd_count; ++i) {
            const bpo_subcmd_def_t *sc = &desc->subcmds[i];
            hw_puts(&w, "  ");
            hw_puts(&w, sc->name);
            size_t left_len = 2u + strlen(sc->name);
            if (!sc->summary || sc->summary[0] == '\0') {
                hw_putc(&w, '\n');
            } else if (left_len + 2u <= desc_col) {
                hw_spaces(&w, desc_col - left_len);
                hw_wrap_text(&w, sc->summary, desc_col, desc_col, line_w);
            } else {
                hw_putc(&w, '\n');
                hw_spaces(&w, desc_col);
                hw_wrap_text(&w, sc->summary, desc_col, desc_col, line_w);
            }
        }
    }

    if (buf && buf_cap > 0) {
        size_t nul = (w.len < buf_cap) ? w.len : (buf_cap - 1u);
        buf[nul] = '\0';
    }
    return w.len;
}

BPO_API void bpo_desc_print_help(const bpo_desc_t *desc, FILE *out) {
    if (!desc) return;
    if (!out) out = stdout;
    size_t needed = bpo_desc_format_help(desc, NULL, 0);
    char *tmp = (char *)bpo_alloc(desc->alloc, needed + 1u);
    if (!tmp) return;
    (void)bpo_desc_format_help(desc, tmp, needed + 1u);
    (void)fwrite(tmp, 1u, needed, out);
    bpo_free(desc->alloc, tmp, needed + 1u);
}
/* --- End bpo_desc.c --- */

/* --- Begin bpo_vm.c --- */
/*
 * bpo_vm.c - variables_map, typed scalar parsing, layered store precedence,
 *            and bpo_notify (defaults, required checks, C bindings, validators)
 */


/* -------------------------------------------------------------------------
 * Value Parsing & Cleanup
 * ------------------------------------------------------------------------- */
static bool bpo_ieq(const char *a, const char *b) {
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

BPO_INTERNAL void bpo_val_destroy(bpo_alloc_t *alloc, bpo_val_t *val) {
    if (!val) return;
    if (val->type == BPO_TYPE_STRING) {
        bpo_strfree(alloc, val->as.str);
        val->as.str = NULL;
    } else if (val->type == BPO_TYPE_STRING_LIST) {
        for (size_t i = 0; i < val->as.list.count; ++i) {
            bpo_strfree(alloc, val->as.list.items[i]);
        }
        if (val->as.list.items) {
            bpo_free(alloc, val->as.list.items, val->as.list.cap * sizeof(char *));
        }
        val->as.list.items = NULL;
        val->as.list.count = 0;
        val->as.list.cap   = 0;
    }
}

static bool bpo_list_push(bpo_alloc_t *alloc, bpo_val_t *list_val, const char *item) {
    if (list_val->as.list.count == list_val->as.list.cap) {
        size_t new_cap = (list_val->as.list.cap == 0) ? 4u : (list_val->as.list.cap * 2u);
        char **ni = (char **)bpo_alloc(alloc, new_cap * sizeof(char *));
        if (!ni) return false;
        if (list_val->as.list.count > 0) {
            memcpy(ni, list_val->as.list.items, list_val->as.list.count * sizeof(char *));
        }
        bpo_free(alloc, list_val->as.list.items, list_val->as.list.cap * sizeof(char *));
        list_val->as.list.items = ni;
        list_val->as.list.cap   = new_cap;
    }
    char *dup = bpo_strdup(alloc, item ? item : "");
    if (!dup) return false;
    list_val->as.list.items[list_val->as.list.count++] = dup;
    return true;
}

BPO_INTERNAL bool bpo_parse_scalar_str(
    bpo_alloc_t    *alloc,
    bpo_val_type_t  type,
    const char     *raw,
    const char     *opt_label,
    bpo_val_t      *out_val,
    bpo_error_t    *err)
{
    memset(out_val, 0, sizeof(*out_val));
    out_val->type = type;

    if (!raw) raw = "";

    switch (type) {
        case BPO_TYPE_BOOL: {
            if (bpo_ieq(raw, "1") || bpo_ieq(raw, "true") || bpo_ieq(raw, "yes") || bpo_ieq(raw, "on")) {
                out_val->as.b = true;
                return true;
            }
            if (bpo_ieq(raw, "0") || bpo_ieq(raw, "false") || bpo_ieq(raw, "no") || bpo_ieq(raw, "off")) {
                out_val->as.b = false;
                return true;
            }
            bpo_set_error(err, BPO_ERR_INVALID_VALUE, 0, opt_label,
                          "option '%s': invalid boolean value '%s'", opt_label, raw);
            return false;
        }
        case BPO_TYPE_COUNT:
        case BPO_TYPE_INT64: {
            const char *p = raw;
            while (isspace((unsigned char)*p)) p++;
            if (*p == '\0') {
                bpo_set_error(err, BPO_ERR_INVALID_VALUE, 0, opt_label,
                              "option '%s': empty integer value", opt_label);
                return false;
            }
            errno = 0;
            char *end = NULL;
            long long v = strtoll(p, &end, 0);
            while (end && isspace((unsigned char)*end)) end++;
            if (errno == ERANGE || !end || *end != '\0') {
                bpo_set_error(err, BPO_ERR_INVALID_VALUE, 0, opt_label,
                              "option '%s': invalid integer value '%s'", opt_label, raw);
                return false;
            }
            out_val->as.i64 = (int64_t)v;
            return true;
        }
        case BPO_TYPE_UINT64: {
            const char *p = raw;
            while (isspace((unsigned char)*p)) p++;
            if (*p == '\0' || *p == '-') {
                bpo_set_error(err, BPO_ERR_INVALID_VALUE, 0, opt_label,
                              "option '%s': invalid unsigned integer value '%s'", opt_label, raw);
                return false;
            }
            errno = 0;
            char *end = NULL;
            unsigned long long v = strtoull(p, &end, 0);
            while (end && isspace((unsigned char)*end)) end++;
            if (errno == ERANGE || !end || *end != '\0') {
                bpo_set_error(err, BPO_ERR_INVALID_VALUE, 0, opt_label,
                              "option '%s': invalid unsigned integer value '%s'", opt_label, raw);
                return false;
            }
            out_val->as.u64 = (uint64_t)v;
            return true;
        }
        case BPO_TYPE_DOUBLE: {
            const char *p = raw;
            while (isspace((unsigned char)*p)) p++;
            if (*p == '\0') {
                bpo_set_error(err, BPO_ERR_INVALID_VALUE, 0, opt_label,
                              "option '%s': empty floating-point value", opt_label);
                return false;
            }
            errno = 0;
            char *end = NULL;
            double v = strtod(p, &end);
            while (end && isspace((unsigned char)*end)) end++;
            if (errno == ERANGE || !end || *end != '\0') {
                bpo_set_error(err, BPO_ERR_INVALID_VALUE, 0, opt_label,
                              "option '%s': invalid floating-point value '%s'", opt_label, raw);
                return false;
            }
            out_val->as.f64 = v;
            return true;
        }
        case BPO_TYPE_STRING: {
            out_val->as.str = bpo_strdup(alloc, raw);
            if (!out_val->as.str) {
                bpo_set_error(err, BPO_ERR_OOM, 0, opt_label, "out of memory");
                return false;
            }
            return true;
        }
        case BPO_TYPE_STRING_LIST: {
            if (!bpo_list_push(alloc, out_val, raw)) {
                bpo_set_error(err, BPO_ERR_OOM, 0, opt_label, "out of memory");
                return false;
            }
            return true;
        }
    }
    return false;
}

/* -------------------------------------------------------------------------
 * `variables_map` (`bpo_vm_t`) Lifecycle & Helpers
 * ------------------------------------------------------------------------- */
BPO_API bool bpo_vm_init(bpo_vm_t *vm, bpo_alloc_t *alloc) {
    if (!vm) return false;
    memset(vm, 0, sizeof(*vm));
    vm->alloc = bpo_resolve_alloc(alloc);
    return true;
}

BPO_API void bpo_vm_clear(bpo_vm_t *vm) {
    if (!vm) return;
    bpo_alloc_t *a = vm->alloc;
    for (size_t i = 0; i < vm->slot_count; ++i) {
        bpo_strfree(a, vm->slots[i].name);
        bpo_val_destroy(a, &vm->slots[i].val);
    }
    vm->slot_count = 0;

    bpo_strfree(a, vm->subcommand);
    vm->subcommand = NULL;

    for (size_t i = 0; i < vm->positional_count; ++i) {
        bpo_strfree(a, vm->positionals[i]);
    }
    vm->positional_count = 0;

    for (size_t i = 0; i < vm->unrecognized_count; ++i) {
        bpo_strfree(a, vm->unrecognized[i]);
    }
    vm->unrecognized_count = 0;
}

BPO_API void bpo_vm_destroy(bpo_vm_t *vm) {
    if (!vm) return;
    bpo_alloc_t *a = vm->alloc;
    bpo_vm_clear(vm);
    if (vm->slots) {
        bpo_free(a, vm->slots, vm->slot_cap * sizeof(bpo_vm_slot_t));
    }
    if (vm->positionals) {
        bpo_free(a, vm->positionals, vm->positional_cap * sizeof(char *));
    }
    if (vm->unrecognized) {
        bpo_free(a, vm->unrecognized, vm->unrecognized_cap * sizeof(char *));
    }
    memset(vm, 0, sizeof(*vm));
}

static bool bpo_push_str_vec(bpo_alloc_t *a, char ***vec, size_t *cnt, size_t *cap, const char *s) {
    if (*cnt == *cap) {
        size_t ncap = (*cap == 0) ? 4u : (*cap * 2u);
        char **nv = (char **)bpo_alloc(a, ncap * sizeof(char *));
        if (!nv) return false;
        if (*cnt > 0) memcpy(nv, *vec, (*cnt) * sizeof(char *));
        bpo_free(a, *vec, (*cap) * sizeof(char *));
        *vec = nv;
        *cap = ncap;
    }
    char *dup = bpo_strdup(a, s);
    if (!dup) return false;
    (*vec)[(*cnt)++] = dup;
    return true;
}

BPO_INTERNAL bool bpo_vm_push_unrecognized(bpo_vm_t *vm, const char *tok) {
    return bpo_push_str_vec(vm->alloc, &vm->unrecognized, &vm->unrecognized_count, &vm->unrecognized_cap, tok);
}

BPO_INTERNAL bool bpo_vm_push_positional(bpo_vm_t *vm, const char *tok) {
    return bpo_push_str_vec(vm->alloc, &vm->positionals, &vm->positional_count, &vm->positional_cap, tok);
}

BPO_INTERNAL bool bpo_vm_set_subcommand(bpo_vm_t *vm, const char *name) {
    char *dup = bpo_strdup(vm->alloc, name);
    if (!dup) return false;
    bpo_strfree(vm->alloc, vm->subcommand);
    vm->subcommand = dup;
    return true;
}

static bpo_vm_slot_t *bpo_vm_find_slot_mut(bpo_vm_t *vm, const char *name) {
    if (!vm || !name) return NULL;
    for (size_t i = 0; i < vm->slot_count; ++i) {
        if (strcmp(vm->slots[i].name, name) == 0) {
            return &vm->slots[i];
        }
    }
    return NULL;
}

static const bpo_vm_slot_t *bpo_vm_find_slot(const bpo_vm_t *vm, const char *name) {
    if (!vm || !name) return NULL;
    for (size_t i = 0; i < vm->slot_count; ++i) {
        if (strcmp(vm->slots[i].name, name) == 0) {
            return &vm->slots[i];
        }
    }
    return NULL;
}

static const char *bpo_entry_canonical_key(const bpo_opt_entry_t *entry, char short_buf[2]) {
    if (entry->long_name && entry->long_name[0] != '\0') {
        return entry->long_name;
    }
    short_buf[0] = entry->short_name;
    short_buf[1] = '\0';
    return short_buf;
}

/*
 * Layered `store()` engine matching Boost.Program_options:
 *   - First non-defaulted source stored wins for scalar non-composing options.
 *   - Composing options (`BPO_TYPE_STRING_LIST`, `BPO_TYPE_COUNT`, or `BPO_OPT_COMPOSING`)
 *     accumulate across occurrences and sources (replacing any defaulted seed).
 *   - Duplicate occurrences within the SAME source on a non-composing value option
 *     report `BPO_ERR_MULTIPLE_OCCURRENCES` (boolean switches allow `--flag` / `--no-flag` override).
 */
BPO_INTERNAL bool bpo_vm_store_option(
    bpo_vm_t              *vm,
    const bpo_opt_entry_t *entry,
    const char            *raw_val,
    bpo_source_t           source,
    bool                   is_defaulted,
    size_t                 cfg_line,
    bpo_error_t           *err)
{
    char short_buf[2];
    const char *key = bpo_entry_canonical_key(entry, short_buf);
    bpo_vm_slot_t *slot = bpo_vm_find_slot_mut(vm, key);

    /* Validate & parse value first (so syntax errors in lower-priority config/env are still caught!) */
    bpo_val_t parsed;
    if (!bpo_parse_scalar_str(vm->alloc, entry->type, raw_val, key, &parsed, err)) {
        if (err && cfg_line > 0) err->line = cfg_line;
        return false;
    }

    if (!slot) {
        if (vm->slot_count == vm->slot_cap) {
            size_t ncap = (vm->slot_cap == 0) ? 8u : (vm->slot_cap * 2u);
            bpo_vm_slot_t *ns = (bpo_vm_slot_t *)bpo_alloc(vm->alloc, ncap * sizeof(bpo_vm_slot_t));
            if (!ns) {
                bpo_val_destroy(vm->alloc, &parsed);
                bpo_set_error(err, BPO_ERR_OOM, cfg_line, key, "out of memory");
                return false;
            }
            if (vm->slot_count > 0) {
                memcpy(ns, vm->slots, vm->slot_count * sizeof(bpo_vm_slot_t));
            }
            bpo_free(vm->alloc, vm->slots, vm->slot_cap * sizeof(bpo_vm_slot_t));
            vm->slots    = ns;
            vm->slot_cap = ncap;
        }
        char *kdup = bpo_strdup(vm->alloc, key);
        if (!kdup) {
            bpo_val_destroy(vm->alloc, &parsed);
            bpo_set_error(err, BPO_ERR_OOM, cfg_line, key, "out of memory");
            return false;
        }
        bpo_vm_slot_t *dst = &vm->slots[vm->slot_count++];
        dst->name        = kdup;
        dst->val         = parsed;
        dst->source      = source;
        dst->occurrences = (entry->type == BPO_TYPE_COUNT) ? (size_t)parsed.as.i64 : 1u;
        dst->defaulted   = is_defaulted;
        return true;
    }

    /* Existing slot is defaulted */
    if (slot->defaulted) {
        if (is_defaulted) {
            bpo_val_destroy(vm->alloc, &parsed);
            return true;
        }
        bpo_val_destroy(vm->alloc, &slot->val);
        slot->val         = parsed;
        slot->source      = source;
        slot->occurrences = (entry->type == BPO_TYPE_COUNT) ? (size_t)parsed.as.i64 : 1u;
        slot->defaulted   = false;
        return true;
    }

    /* Incoming is defaulted, but slot already holds a real value */
    if (is_defaulted) {
        bpo_val_destroy(vm->alloc, &parsed);
        return true;
    }

    /* Composing / repeatable accumulation */
    if (bpo_opt_is_composing(entry)) {
        if (entry->type == BPO_TYPE_COUNT) {
            slot->val.as.i64 += parsed.as.i64;
            slot->occurrences += (size_t)parsed.as.i64;
            bpo_val_destroy(vm->alloc, &parsed);
            return true;
        }
        if (entry->type == BPO_TYPE_STRING_LIST) {
            bool ok = bpo_list_push(vm->alloc, &slot->val, parsed.as.list.items[0]);
            bpo_val_destroy(vm->alloc, &parsed);
            if (!ok) {
                bpo_set_error(err, BPO_ERR_OOM, cfg_line, key, "out of memory");
                return false;
            }
            slot->occurrences++;
            return true;
        }
        /* Scalar marked BPO_OPT_COMPOSING: latest within same source or keep higher-priority source */
        if (slot->source == source) {
            bpo_val_destroy(vm->alloc, &slot->val);
            slot->val = parsed;
            slot->occurrences++;
            return true;
        }
        bpo_val_destroy(vm->alloc, &parsed);
        return true;
    }

    /* Non-composing scalar: different source => first-stored source wins silently! */
    if (slot->source != source) {
        bpo_val_destroy(vm->alloc, &parsed);
        return true;
    }

    /* Same source: boolean switches allow CLI `--flag` / `--no-flag` override; value options reject duplicates */
    if (entry->type == BPO_TYPE_BOOL) {
        bpo_val_destroy(vm->alloc, &slot->val);
        slot->val = parsed;
        slot->occurrences++;
        return true;
    }

    bpo_val_destroy(vm->alloc, &parsed);
    bpo_set_error(err, BPO_ERR_MULTIPLE_OCCURRENCES, cfg_line, key,
                  "option '%s' cannot be specified more than once", key);
    return false;
}

/* -------------------------------------------------------------------------
 * `variables_map` Queries & Typed Getters
 * ------------------------------------------------------------------------- */
BPO_API bool bpo_vm_contains(const bpo_vm_t *vm, const char *name) {
    return bpo_vm_find_slot(vm, name) != NULL;
}

BPO_API size_t bpo_vm_count(const bpo_vm_t *vm, const char *name) {
    const bpo_vm_slot_t *s = bpo_vm_find_slot(vm, name);
    return s ? s->occurrences : 0;
}

BPO_API bool bpo_vm_defaulted(const bpo_vm_t *vm, const char *name) {
    const bpo_vm_slot_t *s = bpo_vm_find_slot(vm, name);
    return s ? s->defaulted : false;
}

BPO_API bpo_source_t bpo_vm_source(const bpo_vm_t *vm, const char *name) {
    const bpo_vm_slot_t *s = bpo_vm_find_slot(vm, name);
    return s ? s->source : BPO_SRC_NONE;
}

BPO_API const bpo_val_t *bpo_vm_get_val(const bpo_vm_t *vm, const char *name) {
    const bpo_vm_slot_t *s = bpo_vm_find_slot(vm, name);
    return s ? &s->val : NULL;
}

BPO_API bool bpo_vm_get_bool(const bpo_vm_t *vm, const char *name, bool fallback) {
    const bpo_vm_slot_t *s = bpo_vm_find_slot(vm, name);
    if (!s || s->val.type != BPO_TYPE_BOOL) return fallback;
    return s->val.as.b;
}

BPO_API int64_t bpo_vm_get_i64(const bpo_vm_t *vm, const char *name, int64_t fallback) {
    const bpo_vm_slot_t *s = bpo_vm_find_slot(vm, name);
    if (!s) return fallback;
    if (s->val.type == BPO_TYPE_INT64 || s->val.type == BPO_TYPE_COUNT) return s->val.as.i64;
    if (s->val.type == BPO_TYPE_UINT64) return (int64_t)s->val.as.u64;
    return fallback;
}

BPO_API uint64_t bpo_vm_get_u64(const bpo_vm_t *vm, const char *name, uint64_t fallback) {
    const bpo_vm_slot_t *s = bpo_vm_find_slot(vm, name);
    if (!s) return fallback;
    if (s->val.type == BPO_TYPE_UINT64) return s->val.as.u64;
    if ((s->val.type == BPO_TYPE_INT64 || s->val.type == BPO_TYPE_COUNT) && s->val.as.i64 >= 0) {
        return (uint64_t)s->val.as.i64;
    }
    return fallback;
}

BPO_API double bpo_vm_get_f64(const bpo_vm_t *vm, const char *name, double fallback) {
    const bpo_vm_slot_t *s = bpo_vm_find_slot(vm, name);
    if (!s) return fallback;
    if (s->val.type == BPO_TYPE_DOUBLE) return s->val.as.f64;
    if (s->val.type == BPO_TYPE_INT64 || s->val.type == BPO_TYPE_COUNT) return (double)s->val.as.i64;
    if (s->val.type == BPO_TYPE_UINT64) return (double)s->val.as.u64;
    return fallback;
}

BPO_API const char *bpo_vm_get_str(const bpo_vm_t *vm, const char *name, const char *fallback) {
    const bpo_vm_slot_t *s = bpo_vm_find_slot(vm, name);
    if (!s) return fallback;
    if (s->val.type == BPO_TYPE_STRING) return s->val.as.str;
    if (s->val.type == BPO_TYPE_STRING_LIST && s->val.as.list.count > 0) {
        return s->val.as.list.items[0];
    }
    return fallback;
}

BPO_API size_t bpo_vm_get_str_list(const bpo_vm_t *vm, const char *name, const char *const **out_items) {
    if (out_items) *out_items = NULL;
    const bpo_vm_slot_t *s = bpo_vm_find_slot(vm, name);
    if (!s || s->val.type != BPO_TYPE_STRING_LIST) return 0;
    if (out_items) *out_items = (const char *const *)s->val.as.list.items;
    return s->val.as.list.count;
}

BPO_API const char *bpo_vm_subcommand(const bpo_vm_t *vm) {
    return vm ? vm->subcommand : NULL;
}

BPO_API size_t bpo_vm_unrecognized(const bpo_vm_t *vm, const char *const **out_tokens) {
    if (out_tokens) *out_tokens = NULL;
    if (!vm) return 0;
    if (out_tokens) *out_tokens = (const char *const *)vm->unrecognized;
    return vm->unrecognized_count;
}

BPO_API size_t bpo_vm_unmapped_positionals(const bpo_vm_t *vm, const char *const **out_tokens) {
    if (out_tokens) *out_tokens = NULL;
    if (!vm) return 0;
    if (out_tokens) *out_tokens = (const char *const *)vm->positionals;
    return vm->positional_count;
}

/* -------------------------------------------------------------------------
 * `bpo_notify` - Defaults, Required Validation, C Pointer Binding, Callbacks
 * ------------------------------------------------------------------------- */
static bool bpo_notify_one_desc(bpo_vm_t *vm, const bpo_desc_t *desc, bpo_error_t *err) {
    for (size_t i = 0; i < desc->entry_count; ++i) {
        const bpo_opt_entry_t *e = &desc->entries[i];
        char short_buf[2];
        const char *key = bpo_entry_canonical_key(e, short_buf);
        const bpo_vm_slot_t *slot = bpo_vm_find_slot(vm, key);

        /* 1. Populate default_val if option was not supplied */
        if (!slot && e->default_val != NULL) {
            if (!bpo_vm_store_option(vm, e, e->default_val, BPO_SRC_DEFAULT, true, 0, err)) {
                return false;
            }
            slot = bpo_vm_find_slot(vm, key);
        }

        /* 2. Check required options */
        if (!slot && (e->flags & BPO_OPT_REQUIRED)) {
            bpo_set_error(err, BPO_ERR_MISSING_REQUIRED, 0, key,
                          "required option '--%s' is missing", key);
            return false;
        }

        /* 3. Write bound C target pointer */
        if (e->bind_ptr) {
            if (!slot) {
                /* Initialize unset flag/count/list bound targets deterministically */
                if (e->type == BPO_TYPE_BOOL) *(bool *)e->bind_ptr = false;
                else if (e->type == BPO_TYPE_COUNT) *(int64_t *)e->bind_ptr = 0;
                else if (e->type == BPO_TYPE_STRING_LIST) {
                    bpo_str_slice_t *sl = (bpo_str_slice_t *)e->bind_ptr;
                    sl->items = NULL;
                    sl->count = 0;
                }
            } else {
                switch (e->type) {
                    case BPO_TYPE_BOOL:
                        *(bool *)e->bind_ptr = slot->val.as.b;
                        break;
                    case BPO_TYPE_COUNT:
                    case BPO_TYPE_INT64:
                        *(int64_t *)e->bind_ptr = slot->val.as.i64;
                        break;
                    case BPO_TYPE_UINT64:
                        *(uint64_t *)e->bind_ptr = slot->val.as.u64;
                        break;
                    case BPO_TYPE_DOUBLE:
                        *(double *)e->bind_ptr = slot->val.as.f64;
                        break;
                    case BPO_TYPE_STRING:
                        *(const char **)e->bind_ptr = slot->val.as.str;
                        break;
                    case BPO_TYPE_STRING_LIST: {
                        bpo_str_slice_t *sl = (bpo_str_slice_t *)e->bind_ptr;
                        sl->items = (const char *const *)slot->val.as.list.items;
                        sl->count = slot->val.as.list.count;
                        break;
                    }
                }
            }
        }

        /* 4. Execute user validator/notifier callback when option has a value */
        if (slot && e->notify_fn) {
            char cberr[192];
            cberr[0] = '\0';
            if (!e->notify_fn(key, &slot->val, cberr, sizeof(cberr), e->notify_ctx)) {
                bpo_set_error(err, BPO_ERR_NOTIFY_FAILED, 0, key,
                              "option '--%s': %s", key,
                              cberr[0] ? cberr : "validation failed");
                return false;
            }
        }
    }
    return true;
}

BPO_API bool bpo_notify(bpo_vm_t *vm, const bpo_desc_t *desc, bpo_error_t *err) {
    bpo_error_clear(err);
    if (!vm || !desc) {
        bpo_set_error(err, BPO_ERR_INVALID_SPEC, 0, NULL, "null vm or desc in bpo_notify");
        return false;
    }
    if (!bpo_notify_one_desc(vm, desc, err)) return false;

    /* If a subcommand matched during CLI parsing, notify its options_description too */
    if (vm->subcommand) {
        const bpo_desc_t *sub_desc = bpo_desc_find_subcmd(desc, vm->subcommand, NULL);
        if (sub_desc) {
            if (!bpo_notify_one_desc(vm, sub_desc, err)) return false;
        }
    }
    return true;
}
/* --- End bpo_vm.c --- */

/* --- Begin bpo_parsers.c --- */
/*
 * bpo_parsers.c - Command-line, .ini / KEY=VALUE config, and environment parsers
 */


#if !defined(_WIN32)
extern char **environ;
#endif

/* -------------------------------------------------------------------------
 * 1. Command-Line Parser (`bpo_parse_cmdline`)
 * ------------------------------------------------------------------------- */
static const bpo_opt_entry_t *lookup_long_with_fallback(
    const bpo_desc_t *cur_desc,
    const bpo_desc_t *root_desc,
    const char       *name,
    size_t            name_len,
    bool              allow_guessing,
    bool             *out_ambiguous,
    bool             *out_negated)
{
    bool amb = false, neg = false;
    const bpo_opt_entry_t *e = bpo_desc_find_long(cur_desc, name, name_len, allow_guessing, &amb, &neg);
    if (e || amb) {
        if (out_ambiguous) *out_ambiguous = amb;
        if (out_negated) *out_negated = neg;
        return e;
    }
    if (root_desc && root_desc != cur_desc) {
        e = bpo_desc_find_long(root_desc, name, name_len, allow_guessing, &amb, &neg);
        if (out_ambiguous) *out_ambiguous = amb;
        if (out_negated) *out_negated = neg;
        return e;
    }
    if (out_ambiguous) *out_ambiguous = false;
    if (out_negated) *out_negated = false;
    return NULL;
}

static const bpo_opt_entry_t *lookup_short_with_fallback(
    const bpo_desc_t *cur_desc,
    const bpo_desc_t *root_desc,
    char              ch)
{
    const bpo_opt_entry_t *e = bpo_desc_find_short(cur_desc, ch);
    if (!e && root_desc && root_desc != cur_desc) {
        e = bpo_desc_find_short(root_desc, ch);
    }
    return e;
}

/* Decide whether `tok` starts a new option rather than a multitoken value (handles negative numbers!) */
static bool is_next_option_token(
    const char       *tok,
    const bpo_desc_t *cur_desc,
    const bpo_desc_t *root_desc)
{
    if (!tok || tok[0] != '-' || tok[1] == '\0') return false;
    if (tok[1] == '-') return true; /* `--` or `--opt` */
    /* If `-<digit>` and not a registered short option, treat as negative numeric value */
    if (isdigit((unsigned char)tok[1]) && !lookup_short_with_fallback(cur_desc, root_desc, tok[1])) {
        return false;
    }
    return true;
}

BPO_API bool bpo_parse_cmdline(
    bpo_vm_t          *vm,
    const bpo_desc_t  *desc,
    const bpo_pos_t   *pos,
    int                argc,
    const char *const *argv,
    uint32_t           style,
    bpo_error_t       *err)
{
    bpo_error_clear(err);
    if (!vm || !desc || argc < 0 || (argc > 0 && !argv)) {
        bpo_set_error(err, BPO_ERR_INVALID_SPEC, 0, NULL, "invalid arguments to bpo_parse_cmdline");
        return false;
    }

    const bool allow_unreg = (style & BPO_STYLE_ALLOW_UNREGISTERED) != 0;
    const bool allow_guess = (style & BPO_STYLE_ALLOW_GUESSING) != 0;
    const bool allow_unpos = (style & BPO_STYLE_ALLOW_UNMAPPED_POS) != 0;

    const bpo_desc_t *cur_desc = desc;
    const bpo_pos_t  *cur_pos  = pos;
    size_t pos_idx             = 0;
    bool   after_ddash         = false;
    bool   subcmd_matched      = false;

    for (int i = 1; i < argc; ++i) {
        const char *tok = argv[i];
        if (!tok) continue;

        /* `--` terminates option scanning */
        if (!after_ddash && strcmp(tok, "--") == 0) {
            after_ddash = true;
            continue;
        }

        /* Positional argument (or subcommand trigger) */
        if (after_ddash || tok[0] != '-' || tok[1] == '\0') {
            if (!after_ddash && !subcmd_matched && pos_idx == 0 && desc->subcmd_count > 0) {
                const bpo_pos_t  *sub_pos  = NULL;
                const bpo_desc_t *sub_desc = NULL;
                bool found_sc = false;
                for (size_t s = 0; s < desc->subcmd_count; ++s) {
                    if (strcmp(desc->subcmds[s].name, tok) == 0) {
                        found_sc = true;
                        sub_desc = desc->subcmds[s].desc;
                        sub_pos  = desc->subcmds[s].pos;
                        break;
                    }
                }
                if (found_sc) {
                    if (!bpo_vm_set_subcommand(vm, tok)) {
                        bpo_set_error(err, BPO_ERR_OOM, 0, tok, "out of memory");
                        return false;
                    }
                    subcmd_matched = true;
                    if (sub_desc) cur_desc = sub_desc;
                    cur_pos = sub_pos;
                    pos_idx = 0;
                    continue;
                }
            }

            const char *mapped_name = bpo_pos_name_for(cur_pos, pos_idx);
            if (mapped_name) {
                const bpo_opt_entry_t *pe = lookup_long_with_fallback(
                    cur_desc, desc, mapped_name, strlen(mapped_name), false, NULL, NULL);
                if (!pe) {
                    bpo_set_error(err, BPO_ERR_INVALID_SPEC, 0, mapped_name,
                                  "positional target option '%s' is not registered", mapped_name);
                    return false;
                }
                if (!bpo_vm_store_option(vm, pe, tok, BPO_SRC_CMDLINE, false, 0, err)) {
                    return false;
                }
                pos_idx++;
                continue;
            }

            if (allow_unpos) {
                if (!bpo_vm_push_positional(vm, tok)) {
                    bpo_set_error(err, BPO_ERR_OOM, 0, tok, "out of memory");
                    return false;
                }
                continue;
            }

            bpo_set_error(err, BPO_ERR_TOO_MANY_POSITIONALS, 0, tok,
                          "unexpected positional argument '%s'", tok);
            return false;
        }

        /* Long option `--name` or `--name=val` or `--no-flag` */
        if (tok[0] == '-' && tok[1] == '-') {
            const char *body = tok + 2;
            const char *eq   = strchr(body, '=');
            size_t name_len  = eq ? (size_t)(eq - body) : strlen(body);
            const char *eq_val = eq ? (eq + 1) : NULL;

            bool ambiguous = false;
            bool negated   = false;
            const bpo_opt_entry_t *e = lookup_long_with_fallback(
                cur_desc, desc, body, name_len, allow_guess, &ambiguous, &negated);

            if (ambiguous) {
                bpo_set_error(err, BPO_ERR_AMBIGUOUS_OPTION, 0, tok,
                              "option '%s' is ambiguous", tok);
                return false;
            }
            if (!e) {
                if (allow_unreg) {
                    if (!bpo_vm_push_unrecognized(vm, tok)) {
                        bpo_set_error(err, BPO_ERR_OOM, 0, tok, "out of memory");
                        return false;
                    }
                    continue;
                }
                bpo_set_error(err, BPO_ERR_UNKNOWN_OPTION, 0, tok,
                              "unrecognized option '%s'", tok);
                return false;
            }

            if (e->type == BPO_TYPE_BOOL) {
                if (negated) {
                    if (eq_val != NULL) {
                        bpo_set_error(err, BPO_ERR_UNEXPECTED_VALUE, 0, tok,
                                      "negated flag '%s' does not accept a value", tok);
                        return false;
                    }
                    if (!bpo_vm_store_option(vm, e, "false", BPO_SRC_CMDLINE, false, 0, err)) return false;
                } else {
                    const char *v = eq_val ? eq_val : "true";
                    if (!bpo_vm_store_option(vm, e, v, BPO_SRC_CMDLINE, false, 0, err)) return false;
                }
                continue;
            }

            if (e->type == BPO_TYPE_COUNT) {
                if (eq_val != NULL) {
                    bpo_set_error(err, BPO_ERR_UNEXPECTED_VALUE, 0, tok,
                                  "flag '%s' does not accept a value", tok);
                    return false;
                }
                if (!bpo_vm_store_option(vm, e, "1", BPO_SRC_CMDLINE, false, 0, err)) return false;
                continue;
            }

            /* Value-taking long option */
            if (eq_val != NULL) {
                if (!bpo_vm_store_option(vm, e, eq_val, BPO_SRC_CMDLINE, false, 0, err)) return false;
            } else if (e->implicit_val != NULL) {
                if (!bpo_vm_store_option(vm, e, e->implicit_val, BPO_SRC_CMDLINE, false, 0, err)) return false;
            } else {
                if (i + 1 >= argc) {
                    bpo_set_error(err, BPO_ERR_MISSING_VALUE, 0, tok,
                                  "option '%s' requires an argument", tok);
                    return false;
                }
                i++;
                if (!bpo_vm_store_option(vm, e, argv[i], BPO_SRC_CMDLINE, false, 0, err)) return false;
                if (e->flags & BPO_OPT_MULTITOKEN) {
                    while (i + 1 < argc && !is_next_option_token(argv[i + 1], cur_desc, desc)) {
                        i++;
                        if (!bpo_vm_store_option(vm, e, argv[i], BPO_SRC_CMDLINE, false, 0, err)) return false;
                    }
                }
            }
            continue;
        }

        /* Short option or bundled cluster (`-s`, `-vvv`, `-abc`, `-O2`, `-o=file`, `-o file`) */
        for (size_t k = 1u; tok[k] != '\0'; ) {
            char ch = tok[k];
            char sopt[3] = { '-', ch, '\0' };
            const bpo_opt_entry_t *e = lookup_short_with_fallback(cur_desc, desc, ch);
            if (!e) {
                if (allow_unreg) {
                    if (!bpo_vm_push_unrecognized(vm, tok)) {
                        bpo_set_error(err, BPO_ERR_OOM, 0, tok, "out of memory");
                        return false;
                    }
                    break;
                }
                bpo_set_error(err, BPO_ERR_UNKNOWN_OPTION, 0, sopt,
                              "unrecognized option '-%c'", ch);
                return false;
            }

            if (e->type == BPO_TYPE_BOOL) {
                if (tok[k + 1u] == '=') {
                    if (!bpo_vm_store_option(vm, e, tok + k + 2u, BPO_SRC_CMDLINE, false, 0, err)) return false;
                    break;
                }
                if (!bpo_vm_store_option(vm, e, "true", BPO_SRC_CMDLINE, false, 0, err)) return false;
                k++;
                continue;
            }

            if (e->type == BPO_TYPE_COUNT) {
                if (tok[k + 1u] == '=') {
                    bpo_set_error(err, BPO_ERR_UNEXPECTED_VALUE, 0, sopt,
                                  "flag '-%c' does not accept a value", ch);
                    return false;
                }
                if (!bpo_vm_store_option(vm, e, "1", BPO_SRC_CMDLINE, false, 0, err)) return false;
                k++;
                continue;
            }

            /* Value-taking short option */
            if (tok[k + 1u] == '=') {
                if (!bpo_vm_store_option(vm, e, tok + k + 2u, BPO_SRC_CMDLINE, false, 0, err)) return false;
                break;
            }
            if (tok[k + 1u] != '\0') {
                /* Attached argument e.g. `-O2` or `-I/usr/include` */
                if (!bpo_vm_store_option(vm, e, tok + k + 1u, BPO_SRC_CMDLINE, false, 0, err)) return false;
                break;
            }
            if (e->implicit_val != NULL) {
                if (!bpo_vm_store_option(vm, e, e->implicit_val, BPO_SRC_CMDLINE, false, 0, err)) return false;
                break;
            }
            if (i + 1 >= argc) {
                bpo_set_error(err, BPO_ERR_MISSING_VALUE, 0, sopt,
                              "option '-%c' requires an argument", ch);
                return false;
            }
            i++;
            if (!bpo_vm_store_option(vm, e, argv[i], BPO_SRC_CMDLINE, false, 0, err)) return false;
            if (e->flags & BPO_OPT_MULTITOKEN) {
                while (i + 1 < argc && !is_next_option_token(argv[i + 1], cur_desc, desc)) {
                    i++;
                    if (!bpo_vm_store_option(vm, e, argv[i], BPO_SRC_CMDLINE, false, 0, err)) return false;
                }
            }
            break;
        }
    }

    return true;
}

/* -------------------------------------------------------------------------
 * 2. `.ini` / `KEY=VALUE` Configuration Parser
 * ------------------------------------------------------------------------- */
static bool is_comment_char(char c) {
    return c == '#' || c == ';';
}

BPO_API bool bpo_parse_config_str(
    bpo_vm_t         *vm,
    const bpo_desc_t *desc,
    const char       *content,
    bool              allow_unregistered,
    bpo_error_t      *err)
{
    bpo_error_clear(err);
    if (!vm || !desc || !content) {
        bpo_set_error(err, BPO_ERR_INVALID_SPEC, 0, NULL, "invalid arguments to bpo_parse_config_str");
        return false;
    }

    const bpo_desc_t *active_sub = vm->subcommand ? bpo_desc_find_subcmd(desc, vm->subcommand, NULL) : NULL;

    char section[128];
    section[0] = '\0';
    size_t line_no = 0;
    const char *p = content;

    while (*p != '\0') {
        line_no++;
        const char *line_start = p;
        while (*p != '\0' && *p != '\n') p++;
        size_t line_len = (size_t)(p - line_start);
        if (*p == '\n') p++;
        if (line_len > 0 && line_start[line_len - 1u] == '\r') {
            line_len--;
        }

        /* Skip leading horizontal whitespace */
        size_t pos = 0;
        while (pos < line_len && (line_start[pos] == ' ' || line_start[pos] == '\t')) pos++;
        if (pos >= line_len || is_comment_char(line_start[pos])) {
            continue;
        }

        /* Section header `[section]` */
        if (line_start[pos] == '[') {
            pos++;
            size_t sec_begin = pos;
            while (pos < line_len && line_start[pos] != ']') pos++;
            if (pos >= line_len) {
                bpo_set_error(err, BPO_ERR_CONFIG_SYNTAX, line_no, NULL,
                              "line %zu: unterminated '[section]' header", line_no);
                return false;
            }
            size_t sec_end = pos;
            pos++; /* consume ']' */
            while (pos < line_len && (line_start[pos] == ' ' || line_start[pos] == '\t')) pos++;
            if (pos < line_len && !is_comment_char(line_start[pos])) {
                bpo_set_error(err, BPO_ERR_CONFIG_SYNTAX, line_no, NULL,
                              "line %zu: unexpected characters after '[section]' header", line_no);
                return false;
            }
            while (sec_begin < sec_end && isspace((unsigned char)line_start[sec_begin])) sec_begin++;
            while (sec_end > sec_begin && isspace((unsigned char)line_start[sec_end - 1u])) sec_end--;
            size_t slen = sec_end - sec_begin;
            if (slen >= sizeof(section)) slen = sizeof(section) - 1u;
            if (slen > 0) memcpy(section, line_start + sec_begin, slen);
            section[slen] = '\0';
            continue;
        }

        /* `key = value` */
        size_t eq_pos = pos;
        while (eq_pos < line_len && line_start[eq_pos] != '=' && !is_comment_char(line_start[eq_pos])) {
            eq_pos++;
        }
        if (eq_pos >= line_len || line_start[eq_pos] != '=') {
            bpo_set_error(err, BPO_ERR_CONFIG_SYNTAX, line_no, NULL,
                          "line %zu: expected 'key = value'", line_no);
            return false;
        }

        size_t key_begin = pos;
        size_t key_end   = eq_pos;
        while (key_end > key_begin && (line_start[key_end - 1u] == ' ' || line_start[key_end - 1u] == '\t')) {
            key_end--;
        }
        if (key_end == key_begin) {
            bpo_set_error(err, BPO_ERR_CONFIG_SYNTAX, line_no, NULL,
                          "line %zu: empty key before '='", line_no);
            return false;
        }

        char raw_key[128];
        size_t rk_len = key_end - key_begin;
        if (rk_len >= sizeof(raw_key)) rk_len = sizeof(raw_key) - 1u;
        memcpy(raw_key, line_start + key_begin, rk_len);
        raw_key[rk_len] = '\0';

        char full_key[256];
        if (section[0] != '\0') {
            (void)snprintf(full_key, sizeof(full_key), "%s.%s", section, raw_key);
        } else {
            (void)snprintf(full_key, sizeof(full_key), "%s", raw_key);
        }

        /* Parse value (quoted or unquoted) */
        size_t vpos = eq_pos + 1u;
        while (vpos < line_len && (line_start[vpos] == ' ' || line_start[vpos] == '\t')) vpos++;

        char *val_buf = (char *)bpo_alloc(vm->alloc, line_len + 1u);
        if (!val_buf) {
            bpo_set_error(err, BPO_ERR_OOM, line_no, full_key, "out of memory");
            return false;
        }
        size_t vlen = 0;

        if (vpos < line_len && (line_start[vpos] == '"' || line_start[vpos] == '\'')) {
            char quote = line_start[vpos++];
            bool closed = false;
            while (vpos < line_len) {
                char c = line_start[vpos++];
                if (c == quote) {
                    closed = true;
                    break;
                }
                if (c == '\\' && quote == '"' && vpos < line_len) {
                    char esc = line_start[vpos++];
                    switch (esc) {
                        case 'n':  val_buf[vlen++] = '\n'; break;
                        case 'r':  val_buf[vlen++] = '\r'; break;
                        case 't':  val_buf[vlen++] = '\t'; break;
                        case '\\': val_buf[vlen++] = '\\'; break;
                        case '"':  val_buf[vlen++] = '"';  break;
                        default:   val_buf[vlen++] = esc;  break;
                    }
                } else {
                    val_buf[vlen++] = c;
                }
            }
            if (!closed) {
                bpo_free(vm->alloc, val_buf, line_len + 1u);
                bpo_set_error(err, BPO_ERR_CONFIG_SYNTAX, line_no, full_key,
                              "line %zu: unterminated quoted string for '%s'", line_no, full_key);
                return false;
            }
            while (vpos < line_len && (line_start[vpos] == ' ' || line_start[vpos] == '\t')) vpos++;
            if (vpos < line_len && !is_comment_char(line_start[vpos])) {
                bpo_free(vm->alloc, val_buf, line_len + 1u);
                bpo_set_error(err, BPO_ERR_CONFIG_SYNTAX, line_no, full_key,
                              "line %zu: trailing characters after quoted value for '%s'", line_no, full_key);
                return false;
            }
        } else {
            size_t vend = vpos;
            while (vend < line_len && !is_comment_char(line_start[vend])) vend++;
            while (vend > vpos && (line_start[vend - 1u] == ' ' || line_start[vend - 1u] == '\t')) vend--;
            vlen = vend - vpos;
            if (vlen > 0) memcpy(val_buf, line_start + vpos, vlen);
        }
        val_buf[vlen] = '\0';

        /* Resolve option entry in root `desc` or active subcommand */
        const bpo_opt_entry_t *entry = bpo_desc_find_long(desc, full_key, strlen(full_key), false, NULL, NULL);
        if (!entry && active_sub) {
            entry = bpo_desc_find_long(active_sub, full_key, strlen(full_key), false, NULL, NULL);
            /* Also allow `[<subcommand>]\nkey = val` to match `key` on active subcommand */
            if (!entry && vm->subcommand && strcmp(section, vm->subcommand) == 0) {
                entry = bpo_desc_find_long(active_sub, raw_key, strlen(raw_key), false, NULL, NULL);
            }
        }

        if (!entry) {
            bpo_free(vm->alloc, val_buf, line_len + 1u);
            if (allow_unregistered) {
                if (!bpo_vm_push_unrecognized(vm, full_key)) {
                    bpo_set_error(err, BPO_ERR_OOM, line_no, full_key, "out of memory");
                    return false;
                }
                continue;
            }
            bpo_set_error(err, BPO_ERR_UNKNOWN_OPTION, line_no, full_key,
                          "line %zu: unknown configuration option '%s'", line_no, full_key);
            return false;
        }

        bool ok = bpo_vm_store_option(vm, entry, val_buf, BPO_SRC_CONFIG, false, line_no, err);
        bpo_free(vm->alloc, val_buf, line_len + 1u);
        if (!ok) return false;
    }

    return true;
}

BPO_API bool bpo_parse_config_file(
    bpo_vm_t         *vm,
    const bpo_desc_t *desc,
    const char       *filepath,
    bool              allow_unregistered,
    bpo_error_t      *err)
{
    bpo_error_clear(err);
    if (!vm || !desc || !filepath) {
        bpo_set_error(err, BPO_ERR_INVALID_SPEC, 0, filepath, "invalid arguments to bpo_parse_config_file");
        return false;
    }

    FILE *fp = fopen(filepath, "rb");
    if (!fp) {
        bpo_set_error(err, BPO_ERR_IO, 0, filepath,
                      "cannot open configuration file '%s': %s", filepath, strerror(errno));
        return false;
    }

    size_t cap = 1024u;
    size_t len = 0;
    char *buf = (char *)bpo_alloc(vm->alloc, cap);
    if (!buf) {
        fclose(fp);
        bpo_set_error(err, BPO_ERR_OOM, 0, filepath, "out of memory");
        return false;
    }

    for (;;) {
        if (len + 512u >= cap) {
            size_t ncap = cap * 2u;
            char *nb = (char *)bpo_alloc(vm->alloc, ncap);
            if (!nb) {
                bpo_free(vm->alloc, buf, cap);
                fclose(fp);
                bpo_set_error(err, BPO_ERR_OOM, 0, filepath, "out of memory");
                return false;
            }
            memcpy(nb, buf, len);
            bpo_free(vm->alloc, buf, cap);
            buf = nb;
            cap = ncap;
        }
        size_t got = fread(buf + len, 1u, cap - len - 1u, fp);
        len += got;
        if (got == 0) {
            if (ferror(fp)) {
                bpo_free(vm->alloc, buf, cap);
                fclose(fp);
                bpo_set_error(err, BPO_ERR_IO, 0, filepath, "error reading '%s'", filepath);
                return false;
            }
            break;
        }
    }
    fclose(fp);
    buf[len] = '\0';

    bool ok = bpo_parse_config_str(vm, desc, buf, allow_unregistered, err);
    bpo_free(vm->alloc, buf, cap);
    return ok;
}

/* -------------------------------------------------------------------------
 * 3. Environment Variable Binding & Prefix/Custom Mapper Parsers
 * ------------------------------------------------------------------------- */
static const char *lookup_env_in_list(const char *const *envp, const char *var_name) {
    if (!var_name || var_name[0] == '\0') return NULL;
    if (!envp) {
        return getenv(var_name);
    }
    size_t nlen = strlen(var_name);
    for (size_t i = 0; envp[i] != NULL; ++i) {
        const char *kv = envp[i];
        if (strncmp(kv, var_name, nlen) == 0 && kv[nlen] == '=') {
            return kv + nlen + 1u;
        }
    }
    return NULL;
}

static bool store_explicit_env_bindings(
    bpo_vm_t          *vm,
    const bpo_desc_t  *d,
    const char *const *envp,
    bpo_error_t       *err)
{
    if (!d) return true;
    for (size_t i = 0; i < d->entry_count; ++i) {
        const bpo_opt_entry_t *e = &d->entries[i];
        if (!e->env_var || e->env_var[0] == '\0') continue;
        const char *val = lookup_env_in_list(envp, e->env_var);
        if (val != NULL) {
            if (!bpo_vm_store_option(vm, e, val, BPO_SRC_ENV, false, 0, err)) {
                return false;
            }
        }
    }
    return true;
}

static bool env_suffix_matches_opt(const char *suffix, size_t suffix_len, const char *opt_name) {
    if (!opt_name || strlen(opt_name) != suffix_len) return false;
    for (size_t i = 0; i < suffix_len; ++i) {
        char ec = suffix[i];
        char oc = opt_name[i];
        if (ec == '_') {
            if (oc != '-' && oc != '_' && oc != '.') return false;
        } else {
            if (tolower((unsigned char)ec) != tolower((unsigned char)oc)) return false;
        }
    }
    return true;
}

static const bpo_opt_entry_t *find_opt_by_env_suffix(
    const bpo_desc_t *d,
    const char       *suffix,
    size_t            suffix_len)
{
    if (!d) return NULL;
    for (size_t i = 0; i < d->entry_count; ++i) {
        const bpo_opt_entry_t *e = &d->entries[i];
        if (env_suffix_matches_opt(suffix, suffix_len, e->long_name)) {
            return e;
        }
    }
    return NULL;
}

BPO_API bool bpo_parse_env(
    bpo_vm_t          *vm,
    const bpo_desc_t  *desc,
    const char        *prefix,
    const char *const *envp,
    bpo_error_t       *err)
{
    bpo_error_clear(err);
    if (!vm || !desc) {
        bpo_set_error(err, BPO_ERR_INVALID_SPEC, 0, NULL, "invalid arguments to bpo_parse_env");
        return false;
    }

    const bpo_desc_t *active_sub = vm->subcommand ? bpo_desc_find_subcmd(desc, vm->subcommand, NULL) : NULL;

    /* 1. Always bind explicit `.env_var` fields on registered options */
    if (!store_explicit_env_bindings(vm, desc, envp, err)) return false;
    if (active_sub && !store_explicit_env_bindings(vm, active_sub, envp, err)) return false;

    /* 2. Optional prefix sweep (`MYAPP_FOO_BAR` -> `foo-bar` / `foo_bar` / `foo.bar`) */
    if (!prefix || prefix[0] == '\0') {
        return true;
    }

    const char *const *list = envp;
#if !defined(_WIN32)
    if (!list) list = (const char *const *)environ;
#endif
    if (!list) return true;

    size_t plen = strlen(prefix);
    for (size_t i = 0; list[i] != NULL; ++i) {
        const char *kv = list[i];
        if (strncmp(kv, prefix, plen) != 0) continue;
        const char *eq = strchr(kv + plen, '=');
        if (!eq || eq == kv + plen) continue;

        size_t name_len   = (size_t)(eq - kv);
        const char *suf   = kv + plen;
        size_t suf_len    = (size_t)(eq - suf);
        const char *val   = eq + 1u;

        const bpo_opt_entry_t *e = find_opt_by_env_suffix(desc, suf, suf_len);
        if (!e && active_sub) {
            e = find_opt_by_env_suffix(active_sub, suf, suf_len);
        }
        if (!e) continue;

        /* Skip if step 1 already bound this exact `.env_var` */
        if (e->env_var && strlen(e->env_var) == name_len && strncmp(e->env_var, kv, name_len) == 0) {
            continue;
        }

        if (!bpo_vm_store_option(vm, e, val, BPO_SRC_ENV, false, 0, err)) {
            return false;
        }
    }

    return true;
}

BPO_API bool bpo_parse_env_custom(
    bpo_vm_t          *vm,
    const bpo_desc_t  *desc,
    bpo_env_mapper_fn  mapper,
    void              *user_ctx,
    const char *const *envp,
    bpo_error_t       *err)
{
    bpo_error_clear(err);
    if (!vm || !desc || !mapper) {
        bpo_set_error(err, BPO_ERR_INVALID_SPEC, 0, NULL, "invalid arguments to bpo_parse_env_custom");
        return false;
    }

    const bpo_desc_t *active_sub = vm->subcommand ? bpo_desc_find_subcmd(desc, vm->subcommand, NULL) : NULL;
    const char *const *list = envp;
#if !defined(_WIN32)
    if (!list) list = (const char *const *)environ;
#endif
    if (!list) return true;

    for (size_t i = 0; list[i] != NULL; ++i) {
        const char *kv = list[i];
        const char *eq = strchr(kv, '=');
        if (!eq || eq == kv) continue;

        size_t nlen = (size_t)(eq - kv);
        char env_name[192];
        if (nlen >= sizeof(env_name)) continue;
        memcpy(env_name, kv, nlen);
        env_name[nlen] = '\0';

        char mapped_buf[192];
        mapped_buf[0] = '\0';
        const char *opt_name = mapper(env_name, mapped_buf, sizeof(mapped_buf), user_ctx);
        if (!opt_name || opt_name[0] == '\0') continue;

        const bpo_opt_entry_t *e = bpo_desc_find_long(desc, opt_name, strlen(opt_name), false, NULL, NULL);
        if (!e && active_sub) {
            e = bpo_desc_find_long(active_sub, opt_name, strlen(opt_name), false, NULL, NULL);
        }
        if (!e) continue;

        if (!bpo_vm_store_option(vm, e, eq + 1u, BPO_SRC_ENV, false, 0, err)) {
            return false;
        }
    }

    return true;
}
/* --- End bpo_parsers.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BPO_IMPLEMENTATION_INCLUDED */
#endif /* BPO_IMPLEMENTATION */
