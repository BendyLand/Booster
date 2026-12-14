/*
 * bpo_internal.h - Internal data structures & helpers for Boost.Program_options C port
 */

#ifndef BPO_INTERNAL_H_INCLUDED
#define BPO_INTERNAL_H_INCLUDED

#include "bpo.h"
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
