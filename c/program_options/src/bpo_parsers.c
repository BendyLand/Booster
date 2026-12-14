/*
 * bpo_parsers.c - Command-line, .ini / KEY=VALUE config, and environment parsers
 */

#include "bpo_internal.h"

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
