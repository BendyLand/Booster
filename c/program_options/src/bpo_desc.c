/*
 * bpo_desc.c - Allocator, diagnostics, positional rules, options_description,
 *              subcommands, and automatic column-aligned `--help` formatter
 */

#include "bpo_internal.h"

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
