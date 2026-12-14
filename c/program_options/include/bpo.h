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
