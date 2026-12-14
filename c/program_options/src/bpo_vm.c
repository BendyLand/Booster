/*
 * bpo_vm.c - variables_map, typed scalar parsing, layered store precedence,
 *            and bpo_notify (defaults, required checks, C bindings, validators)
 */

#include "bpo_internal.h"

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
