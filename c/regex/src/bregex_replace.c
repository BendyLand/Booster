/*
 * bregex_replace.c - match_results, Perl/Boost/Sed formatting, replace & iterators
 *
 * Mirrors Boost.Regex:
 *   - boost::sub_match & boost::match_results
 *   - boost::regex_replace (format_perl / Boost ?Ntrue:false, format_sed, format_literal)
 *   - boost::regex_iterator & boost::regex_token_iterator
 */

#include "bregex_internal.h"

/* -------------------------------------------------------------------------
 * Dynamic String Buffer
 * ------------------------------------------------------------------------- */
BREGEX_INTERNAL void bregex_priv_strbuf_init(bregex_strbuf_t *sb) {
    sb->data = NULL;
    sb->len = 0;
    sb->cap = 0;
    sb->oom = false;
}

static bool br_strbuf_reserve(bregex_strbuf_t *sb, size_t extra) {
    if (sb->oom) return false;
    size_t need = sb->len + extra + 1u;
    if (need <= sb->cap) return true;
    size_t new_cap = sb->cap ? sb->cap * 2u : 64u;
    while (new_cap < need) new_cap *= 2u;
    char *nd = (char *)realloc(sb->data, new_cap);
    if (!nd) {
        sb->oom = true;
        return false;
    }
    sb->data = nd;
    sb->cap = new_cap;
    return true;
}

BREGEX_INTERNAL void bregex_priv_strbuf_push(bregex_strbuf_t *sb, char c) {
    if (!br_strbuf_reserve(sb, 1u)) return;
    sb->data[sb->len++] = c;
    sb->data[sb->len] = '\0';
}

BREGEX_INTERNAL void bregex_priv_strbuf_append(bregex_strbuf_t *sb, const char *s, size_t n) {
    if (n == 0) {
        if (!sb->data) br_strbuf_reserve(sb, 0);
        if (sb->data) sb->data[sb->len] = '\0';
        return;
    }
    if (!br_strbuf_reserve(sb, n)) return;
    memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
}

BREGEX_INTERNAL char *bregex_priv_strbuf_detach(bregex_strbuf_t *sb, size_t *out_len) {
    if (sb->oom) {
        free(sb->data);
        sb->data = NULL;
        sb->len = 0;
        if (out_len) *out_len = 0;
        return NULL;
    }
    if (!sb->data) {
        sb->data = (char *)malloc(1u);
        if (!sb->data) {
            if (out_len) *out_len = 0;
            return NULL;
        }
        sb->data[0] = '\0';
        sb->len = 0;
    }
    if (out_len) *out_len = sb->len;
    char *res = sb->data;
    sb->data = NULL;
    sb->len = 0;
    sb->cap = 0;
    return res;
}

BREGEX_INTERNAL void bregex_priv_strbuf_free(bregex_strbuf_t *sb) {
    free(sb->data);
    sb->data = NULL;
    sb->len = 0;
    sb->cap = 0;
}

/* -------------------------------------------------------------------------
 * sub_match & match_results Accessors
 * ------------------------------------------------------------------------- */
BREGEX_API void bregex_results_init(bregex_match_results_t *m) {
    if (!m) return;
    memset(m, 0, sizeof(*m));
}

BREGEX_API void bregex_results_free(bregex_match_results_t *m) {
    if (!m) return;
    free(m->subs);
    memset(m, 0, sizeof(*m));
}

BREGEX_API size_t bregex_results_size(const bregex_match_results_t *m) {
    return m ? m->size : 0;
}

BREGEX_API bool bregex_results_empty(const bregex_match_results_t *m) {
    return !m || m->size == 0;
}

BREGEX_API size_t bregex_sub_length(const bregex_sub_match_t *sub) {
    if (!sub || !sub->matched || !sub->first || !sub->second || sub->second < sub->first) {
        return 0;
    }
    return (size_t)(sub->second - sub->first);
}

BREGEX_API char *bregex_sub_str(const bregex_sub_match_t *sub) {
    size_t len = bregex_sub_length(sub);
    char *s = (char *)malloc(len + 1u);
    if (!s) return NULL;
    if (len > 0) memcpy(s, sub->first, len);
    s[len] = '\0';
    return s;
}

BREGEX_API size_t bregex_sub_copy(const bregex_sub_match_t *sub, char *buf, size_t buf_size) {
    size_t len = bregex_sub_length(sub);
    if (!buf || buf_size == 0) return len;
    size_t n = (len < buf_size - 1u) ? len : (buf_size - 1u);
    if (n > 0) memcpy(buf, sub->first, n);
    buf[n] = '\0';
    return len;
}

BREGEX_API int bregex_sub_compare(const bregex_sub_match_t *sub, const char *cstr) {
    if (!cstr) cstr = "";
    size_t slen = bregex_sub_length(sub);
    size_t clen = strlen(cstr);
    size_t min_len = (slen < clen) ? slen : clen;
    if (min_len > 0) {
        int cmp = memcmp(sub->first, cstr, min_len);
        if (cmp != 0) return cmp;
    }
    return (slen < clen) ? -1 : (slen > clen ? 1 : 0);
}

static const bregex_sub_match_t br_unmatched_singleton = { NULL, NULL, false };

BREGEX_API const bregex_sub_match_t *bregex_results_get(const bregex_match_results_t *m, size_t index) {
    if (!m || index >= m->size) return &br_unmatched_singleton;
    return &m->subs[index];
}

BREGEX_API const bregex_sub_match_t *bregex_results_named(
    const bregex_match_results_t *m,
    const bregex_t               *re,
    const char                   *name)
{
    if (!m || !re || !name) return &br_unmatched_singleton;
    size_t nlen = strlen(name);
    const bregex_sub_match_t *first_slot = NULL;
    for (size_t i = 0; i < re->num_named; ++i) {
        if (re->named_groups[i].name_len == nlen &&
            memcmp(re->named_groups[i].name, name, nlen) == 0) {
            uint32_t gid = re->named_groups[i].group_id;
            if (gid < m->size) {
                if (m->subs[gid].matched) return &m->subs[gid];
                if (!first_slot) first_slot = &m->subs[gid];
            }
        }
    }
    return first_slot ? first_slot : &br_unmatched_singleton;
}

BREGEX_API size_t bregex_results_length(const bregex_match_results_t *m, size_t index) {
    return bregex_sub_length(bregex_results_get(m, index));
}

BREGEX_API ptrdiff_t bregex_results_position(const bregex_match_results_t *m, size_t index) {
    if (!m || index >= m->size || !m->subs[index].matched || !m->base) return -1;
    return (ptrdiff_t)(m->subs[index].first - m->base);
}

BREGEX_API char *bregex_results_str(const bregex_match_results_t *m, size_t index) {
    return bregex_sub_str(bregex_results_get(m, index));
}

/* -------------------------------------------------------------------------
 * Replacement Formatter (Perl/Boost-extended, Sed, Literal)
 * ------------------------------------------------------------------------- */
typedef enum br_case_mode {
    BR_CASE_NONE = 0,
    BR_CASE_UPPER,
    BR_CASE_LOWER
} br_case_mode_t;

typedef struct br_fmt_ctx {
    const bregex_match_results_t *m;
    const bregex_t               *re;
    const char                   *fmt;
    size_t                        len;
    size_t                        pos;
    br_case_mode_t                span_case; /* \U...\E or \L...\E */
    br_case_mode_t                next_case; /* \u or \l (one character) */
} br_fmt_ctx_t;

static void br_fmt_emit_char(br_fmt_ctx_t *ctx, bregex_strbuf_t *sb, char ch) {
    unsigned char uc = (unsigned char)ch;
    if (ctx->next_case != BR_CASE_NONE) {
        uc = (ctx->next_case == BR_CASE_UPPER) ? br_ascii_toupper(uc) : br_ascii_tolower(uc);
        ctx->next_case = BR_CASE_NONE;
    } else if (ctx->span_case != BR_CASE_NONE) {
        uc = (ctx->span_case == BR_CASE_UPPER) ? br_ascii_toupper(uc) : br_ascii_tolower(uc);
    }
    bregex_priv_strbuf_push(sb, (char)uc);
}

static void br_fmt_emit_span(br_fmt_ctx_t *ctx, bregex_strbuf_t *sb, const char *s, size_t n) {
    if (ctx->next_case == BR_CASE_NONE && ctx->span_case == BR_CASE_NONE) {
        bregex_priv_strbuf_append(sb, s, n);
        return;
    }
    for (size_t i = 0; i < n; ++i) {
        br_fmt_emit_char(ctx, sb, s[i]);
    }
}

static void br_fmt_emit_sub(br_fmt_ctx_t *ctx, bregex_strbuf_t *sb, const bregex_sub_match_t *sub) {
    if (sub && sub->matched && sub->second > sub->first) {
        br_fmt_emit_span(ctx, sb, sub->first, (size_t)(sub->second - sub->first));
    }
}

static const bregex_sub_match_t *br_fmt_lookup_named(
    const bregex_match_results_t *m,
    const bregex_t               *re,
    const char                   *name,
    size_t                        nlen)
{
    if (!m || !re) return NULL;
    const bregex_sub_match_t *first_slot = NULL;
    for (size_t i = 0; i < re->num_named; ++i) {
        if (re->named_groups[i].name_len == nlen &&
            memcmp(re->named_groups[i].name, name, nlen) == 0) {
            uint32_t gid = re->named_groups[i].group_id;
            if (gid < m->size) {
                if (m->subs[gid].matched) return &m->subs[gid];
                if (!first_slot) first_slot = &m->subs[gid];
            }
        }
    }
    return first_slot;
}

static void br_format_perl_rec(br_fmt_ctx_t *ctx, bregex_strbuf_t *sb, char stop1, char stop2, bool active) {
    while (ctx->pos < ctx->len) {
        char c = ctx->fmt[ctx->pos];
        if ((stop1 != '\0' && c == stop1) || (stop2 != '\0' && c == stop2)) {
            return;
        }
        ctx->pos++;

        /* Nested '(' inside Boost conditional format (?Ntrue:false) keeps parens balanced */
        if (c == '(' && (stop1 == ')' || stop2 == ')')) {
            if (ctx->pos < ctx->len && ctx->fmt[ctx->pos] == '?') {
                /* Nested conditional (?...) */
                ctx->pos++;
                bool cond_true = false;
                if (ctx->pos < ctx->len && ctx->fmt[ctx->pos] == '{') {
                    ctx->pos++;
                    size_t id0 = ctx->pos;
                    while (ctx->pos < ctx->len && ctx->fmt[ctx->pos] != '}') ctx->pos++;
                    size_t idlen = ctx->pos - id0;
                    if (ctx->pos < ctx->len) ctx->pos++;
                    bool is_num = (idlen > 0);
                    size_t idx = 0;
                    for (size_t k = 0; k < idlen; ++k) {
                        if (ctx->fmt[id0 + k] < '0' || ctx->fmt[id0 + k] > '9') { is_num = false; break; }
                        idx = idx * 10u + (size_t)(ctx->fmt[id0 + k] - '0');
                    }
                    if (is_num) {
                        cond_true = (ctx->m && idx < ctx->m->size && ctx->m->subs[idx].matched);
                    } else {
                        const bregex_sub_match_t *ns = br_fmt_lookup_named(ctx->m, ctx->re, ctx->fmt + id0, idlen);
                        cond_true = (ns && ns->matched);
                    }
                } else {
                    size_t idx = 0;
                    while (ctx->pos < ctx->len && ctx->fmt[ctx->pos] >= '0' && ctx->fmt[ctx->pos] <= '9') {
                        idx = idx * 10u + (size_t)(ctx->fmt[ctx->pos] - '0');
                        ctx->pos++;
                    }
                    cond_true = (ctx->m && idx < ctx->m->size && ctx->m->subs[idx].matched);
                }
                br_format_perl_rec(ctx, sb, ':', ')', active && cond_true);
                if (ctx->pos < ctx->len && ctx->fmt[ctx->pos] == ':') {
                    ctx->pos++;
                    br_format_perl_rec(ctx, sb, ')', '\0', active && !cond_true);
                }
                if (ctx->pos < ctx->len && ctx->fmt[ctx->pos] == ')') ctx->pos++;
                continue;
            } else {
                if (active) br_fmt_emit_char(ctx, sb, '(');
                br_format_perl_rec(ctx, sb, ')', '\0', active);
                if (ctx->pos < ctx->len && ctx->fmt[ctx->pos] == ')') {
                    ctx->pos++;
                    if (active) br_fmt_emit_char(ctx, sb, ')');
                }
                continue;
            }
        }

        /* Top-level Boost conditional ?Ntrue:false or (?Ntrue:false) */
        if (c == '?' || (c == '(' && ctx->pos < ctx->len && ctx->fmt[ctx->pos] == '?')) {
            bool has_paren = (c == '(');
            if (has_paren) ctx->pos++; /* consume '?' */

            bool has_id = false;
            bool cond_true = false;
            if (ctx->pos < ctx->len && ctx->fmt[ctx->pos] == '{') {
                ctx->pos++;
                size_t id0 = ctx->pos;
                while (ctx->pos < ctx->len && ctx->fmt[ctx->pos] != '}') ctx->pos++;
                size_t idlen = ctx->pos - id0;
                if (ctx->pos < ctx->len && ctx->fmt[ctx->pos] == '}') {
                    ctx->pos++;
                    has_id = (idlen > 0);
                    bool is_num = has_id;
                    size_t idx = 0;
                    for (size_t k = 0; k < idlen; ++k) {
                        if (ctx->fmt[id0 + k] < '0' || ctx->fmt[id0 + k] > '9') { is_num = false; break; }
                        idx = idx * 10u + (size_t)(ctx->fmt[id0 + k] - '0');
                    }
                    if (is_num) {
                        cond_true = (ctx->m && idx < ctx->m->size && ctx->m->subs[idx].matched);
                    } else {
                        const bregex_sub_match_t *ns = br_fmt_lookup_named(ctx->m, ctx->re, ctx->fmt + id0, idlen);
                        cond_true = (ns && ns->matched);
                    }
                }
            } else if (ctx->pos < ctx->len && ctx->fmt[ctx->pos] >= '1' && ctx->fmt[ctx->pos] <= '9') {
                has_id = true;
                size_t idx = 0;
                while (ctx->pos < ctx->len && ctx->fmt[ctx->pos] >= '0' && ctx->fmt[ctx->pos] <= '9') {
                    idx = idx * 10u + (size_t)(ctx->fmt[ctx->pos] - '0');
                    ctx->pos++;
                }
                cond_true = (ctx->m && idx < ctx->m->size && ctx->m->subs[idx].matched);
            }

            if (!has_id) {
                if (active) {
                    if (has_paren) br_fmt_emit_char(ctx, sb, '(');
                    br_fmt_emit_char(ctx, sb, '?');
                }
                continue;
            }

            char end_ch = has_paren ? ')' : stop1;
            br_format_perl_rec(ctx, sb, ':', end_ch, active && cond_true);
            if (ctx->pos < ctx->len && ctx->fmt[ctx->pos] == ':') {
                ctx->pos++;
                br_format_perl_rec(ctx, sb, end_ch, has_paren ? '\0' : stop2, active && !cond_true);
            }
            if (has_paren && ctx->pos < ctx->len && ctx->fmt[ctx->pos] == ')') {
                ctx->pos++;
            }
            continue;
        }

        if (c == '$') {
            if (ctx->pos >= ctx->len) {
                if (active) br_fmt_emit_char(ctx, sb, '$');
                break;
            }
            char nc = ctx->fmt[ctx->pos];
            if (nc == '$') {
                ctx->pos++;
                if (active) br_fmt_emit_char(ctx, sb, '$');
            } else if (nc == '&') {
                ctx->pos++;
                if (active && ctx->m && ctx->m->size > 0) br_fmt_emit_sub(ctx, sb, &ctx->m->subs[0]);
            } else if (nc == '`') {
                ctx->pos++;
                if (active && ctx->m) {
                    br_fmt_emit_span(ctx, sb, ctx->m->prefix.first,
                                     (size_t)(ctx->m->prefix.second - ctx->m->prefix.first));
                }
            } else if (nc == '\'') {
                ctx->pos++;
                if (active && ctx->m) {
                    br_fmt_emit_span(ctx, sb, ctx->m->suffix.first,
                                     (size_t)(ctx->m->suffix.second - ctx->m->suffix.first));
                }
            } else if (nc == '+') {
                ctx->pos++;
                /* $+{name} named capture or $+ last matched capture */
                if (ctx->pos < ctx->len && ctx->fmt[ctx->pos] == '{') {
                    ctx->pos++;
                    size_t n0 = ctx->pos;
                    while (ctx->pos < ctx->len && ctx->fmt[ctx->pos] != '}') ctx->pos++;
                    size_t nlen = ctx->pos - n0;
                    if (ctx->pos < ctx->len) ctx->pos++;
                    if (active) {
                        const bregex_sub_match_t *ns = br_fmt_lookup_named(ctx->m, ctx->re, ctx->fmt + n0, nlen);
                        br_fmt_emit_sub(ctx, sb, ns);
                    }
                } else if (active && ctx->m) {
                    for (size_t k = ctx->m->size; k > 1u; --k) {
                        if (ctx->m->subs[k - 1u].matched) {
                            br_fmt_emit_sub(ctx, sb, &ctx->m->subs[k - 1u]);
                            break;
                        }
                    }
                }
            } else if (nc == '{') {
                ctx->pos++;
                size_t id0 = ctx->pos;
                while (ctx->pos < ctx->len && ctx->fmt[ctx->pos] != '}') ctx->pos++;
                size_t idlen = ctx->pos - id0;
                if (ctx->pos < ctx->len) ctx->pos++;
                if (active && idlen > 0) {
                    bool is_num = true;
                    size_t idx = 0;
                    for (size_t k = 0; k < idlen; ++k) {
                        if (ctx->fmt[id0 + k] < '0' || ctx->fmt[id0 + k] > '9') { is_num = false; break; }
                        idx = idx * 10u + (size_t)(ctx->fmt[id0 + k] - '0');
                    }
                    if (is_num) {
                        if (ctx->m && idx < ctx->m->size) br_fmt_emit_sub(ctx, sb, &ctx->m->subs[idx]);
                    } else {
                        const bregex_sub_match_t *ns = br_fmt_lookup_named(ctx->m, ctx->re, ctx->fmt + id0, idlen);
                        br_fmt_emit_sub(ctx, sb, ns);
                    }
                }
            } else if (nc >= '0' && nc <= '9') {
                size_t idx = 0;
                while (ctx->pos < ctx->len && ctx->fmt[ctx->pos] >= '0' && ctx->fmt[ctx->pos] <= '9') {
                    idx = idx * 10u + (size_t)(ctx->fmt[ctx->pos] - '0');
                    ctx->pos++;
                }
                if (active && ctx->m && idx < ctx->m->size) {
                    br_fmt_emit_sub(ctx, sb, &ctx->m->subs[idx]);
                }
            } else {
                if (active) br_fmt_emit_char(ctx, sb, '$');
            }
            continue;
        }

        if (c == '\\') {
            if (ctx->pos >= ctx->len) {
                if (active) br_fmt_emit_char(ctx, sb, '\\');
                break;
            }
            char ec = ctx->fmt[ctx->pos++];
            switch (ec) {
                case 'n': if (active) br_fmt_emit_char(ctx, sb, '\n'); break;
                case 'r': if (active) br_fmt_emit_char(ctx, sb, '\r'); break;
                case 't': if (active) br_fmt_emit_char(ctx, sb, '\t'); break;
                case 'a': if (active) br_fmt_emit_char(ctx, sb, '\a'); break;
                case 'e': if (active) br_fmt_emit_char(ctx, sb, 0x1B); break;
                case 'f': if (active) br_fmt_emit_char(ctx, sb, '\f'); break;
                case 'v': if (active) br_fmt_emit_char(ctx, sb, '\v'); break;
                case 'l': if (active) ctx->next_case = BR_CASE_LOWER; break;
                case 'u': if (active) ctx->next_case = BR_CASE_UPPER; break;
                case 'L': if (active) ctx->span_case = BR_CASE_LOWER; break;
                case 'U': if (active) ctx->span_case = BR_CASE_UPPER; break;
                case 'E': if (active) { ctx->span_case = BR_CASE_NONE; ctx->next_case = BR_CASE_NONE; } break;
                case 'g': {
                    if (ctx->pos < ctx->len && (ctx->fmt[ctx->pos] == '<' || ctx->fmt[ctx->pos] == '{')) {
                        char cl = (ctx->fmt[ctx->pos] == '<') ? '>' : '}';
                        ctx->pos++;
                        size_t id0 = ctx->pos;
                        while (ctx->pos < ctx->len && ctx->fmt[ctx->pos] != cl) ctx->pos++;
                        size_t idlen = ctx->pos - id0;
                        if (ctx->pos < ctx->len) ctx->pos++;
                        if (active && idlen > 0) {
                            bool is_num = true;
                            size_t idx = 0;
                            for (size_t k = 0; k < idlen; ++k) {
                                if (ctx->fmt[id0 + k] < '0' || ctx->fmt[id0 + k] > '9') { is_num = false; break; }
                                idx = idx * 10u + (size_t)(ctx->fmt[id0 + k] - '0');
                            }
                            if (is_num) {
                                if (ctx->m && idx < ctx->m->size) br_fmt_emit_sub(ctx, sb, &ctx->m->subs[idx]);
                            } else {
                                const bregex_sub_match_t *ns = br_fmt_lookup_named(ctx->m, ctx->re, ctx->fmt + id0, idlen);
                                br_fmt_emit_sub(ctx, sb, ns);
                            }
                        }
                    }
                    break;
                }
                case '1': case '2': case '3': case '4': case '5':
                case '6': case '7': case '8': case '9': {
                    size_t idx = (size_t)(ec - '0');
                    if (active && ctx->m && idx < ctx->m->size) {
                        br_fmt_emit_sub(ctx, sb, &ctx->m->subs[idx]);
                    }
                    break;
                }
                default:
                    if (active) br_fmt_emit_char(ctx, sb, ec);
                    break;
            }
            continue;
        }

        if (active) {
            br_fmt_emit_char(ctx, sb, c);
        }
    }
}

static void br_append_formatted(
    bregex_strbuf_t              *sb,
    const bregex_match_results_t *m,
    const bregex_t               *re,
    const char                   *fmt,
    size_t                        fmt_len,
    bregex_match_flag_t           flags)
{
    if (flags & BREGEX_FORMAT_LITERAL) {
        bregex_priv_strbuf_append(sb, fmt, fmt_len);
        return;
    }

    if (flags & BREGEX_FORMAT_SED) {
        for (size_t i = 0; i < fmt_len; ++i) {
            char c = fmt[i];
            if (c == '&') {
                if (m && m->size > 0 && m->subs[0].matched) {
                    bregex_priv_strbuf_append(sb, m->subs[0].first, (size_t)(m->subs[0].second - m->subs[0].first));
                }
            } else if (c == '\\' && i + 1u < fmt_len) {
                char nc = fmt[++i];
                if (nc >= '0' && nc <= '9') {
                    size_t idx = (size_t)(nc - '0');
                    if (m && idx < m->size && m->subs[idx].matched) {
                        bregex_priv_strbuf_append(sb, m->subs[idx].first, (size_t)(m->subs[idx].second - m->subs[idx].first));
                    }
                } else if (nc == 'n') {
                    bregex_priv_strbuf_push(sb, '\n');
                } else if (nc == 't') {
                    bregex_priv_strbuf_push(sb, '\t');
                } else if (nc == 'r') {
                    bregex_priv_strbuf_push(sb, '\r');
                } else {
                    bregex_priv_strbuf_push(sb, nc);
                }
            } else {
                bregex_priv_strbuf_push(sb, c);
            }
        }
        return;
    }

    /* Default: Perl / Boost-extended format */
    br_fmt_ctx_t ctx;
    ctx.m = m;
    ctx.re = re;
    ctx.fmt = fmt;
    ctx.len = fmt_len;
    ctx.pos = 0;
    ctx.span_case = BR_CASE_NONE;
    ctx.next_case = BR_CASE_NONE;
    br_format_perl_rec(&ctx, sb, '\0', '\0', true);
}

BREGEX_API char *bregex_results_format_n(
    const bregex_match_results_t *m,
    const bregex_t               *re,
    const char                   *fmt,
    size_t                        fmt_len,
    bregex_match_flag_t           flags,
    size_t                       *out_len)
{
    if (!fmt) {
        if (out_len) *out_len = 0;
        return NULL;
    }
    bregex_strbuf_t sb;
    bregex_priv_strbuf_init(&sb);
    br_append_formatted(&sb, m, re, fmt, fmt_len, flags);
    return bregex_priv_strbuf_detach(&sb, out_len);
}

BREGEX_API char *bregex_results_format(
    const bregex_match_results_t *m,
    const bregex_t               *re,
    const char                   *fmt,
    bregex_match_flag_t           flags,
    size_t                       *out_len)
{
    if (!fmt) {
        if (out_len) *out_len = 0;
        return NULL;
    }
    return bregex_results_format_n(m, re, fmt, strlen(fmt), flags, out_len);
}

/* -------------------------------------------------------------------------
 * bregex_iterator (boost::cregex_iterator)
 * ------------------------------------------------------------------------- */
BREGEX_API void bregex_iter_init_n(
    bregex_iterator_t  *it,
    const bregex_t     *re,
    const char         *str,
    size_t              len,
    bregex_match_flag_t flags)
{
    if (!it) return;
    memset(it, 0, sizeof(*it));
    it->re = re;
    it->base = str;
    it->cur = str;
    it->end = str ? (str + len) : NULL;
    it->flags = flags;
    bregex_results_init(&it->results);
    if (!re || !str) it->exhausted = true;
}

BREGEX_API void bregex_iter_init(
    bregex_iterator_t  *it,
    const bregex_t     *re,
    const char         *str,
    bregex_match_flag_t flags)
{
    bregex_iter_init_n(it, re, str, str ? strlen(str) : 0, flags);
}

BREGEX_API bool bregex_iter_next(bregex_iterator_t *it) {
    if (!it || it->exhausted) return false;

    if (!it->started) {
        it->started = true;
        if (bregex_exec_internal(it->re, it->base, it->cur, it->end, false, &it->results, it->flags)) {
            return true;
        }
        it->exhausted = true;
        return false;
    }

    const char *prev_first  = it->results.subs[0].first;
    const char *prev_second = it->results.subs[0].second;
    const char *search_pos  = prev_second;
    bregex_match_flag_t step_flags = it->flags;
    if (search_pos > it->base) {
        step_flags |= BREGEX_MATCH_PREV_AVAIL;
    }

    if (prev_first == prev_second) {
        /* Previous match was zero-length: mirror Boost regex_iterator::increment */
        if (search_pos == it->end) {
            it->exhausted = true;
            return false;
        }
        if (bregex_exec_internal(
                it->re, it->base, search_pos, it->end, false, &it->results,
                step_flags | BREGEX_MATCH_NOT_NULL | BREGEX_MATCH_CONTINUOUS)) {
            it->results.prefix.first = prev_second;
            it->results.prefix.matched = (prev_second != it->results.subs[0].first);
            return true;
        }
        search_pos++;
        step_flags = it->flags | BREGEX_MATCH_PREV_AVAIL;
    }

    if (bregex_exec_internal(it->re, it->base, search_pos, it->end, false, &it->results, step_flags)) {
        it->results.prefix.first = prev_second;
        it->results.prefix.matched = (prev_second != it->results.subs[0].first);
        return true;
    }

    it->exhausted = true;
    return false;
}

BREGEX_API const bregex_match_results_t *bregex_iter_current(const bregex_iterator_t *it) {
    if (!it || !it->started || it->exhausted) return NULL;
    return &it->results;
}

BREGEX_API void bregex_iter_free(bregex_iterator_t *it) {
    if (!it) return;
    bregex_results_free(&it->results);
    it->exhausted = true;
}

/* -------------------------------------------------------------------------
 * bregex_token_iterator (boost::cregex_token_iterator)
 * ------------------------------------------------------------------------- */
BREGEX_API bool bregex_token_iter_init_n(
    bregex_token_iterator_t *it,
    const bregex_t          *re,
    const char              *str,
    size_t                   len,
    const int               *submatches,
    size_t                   num_submatches,
    bregex_match_flag_t      flags)
{
    if (!it) return false;
    memset(it, 0, sizeof(*it));
    if (!re || !str) {
        it->done = true;
        return false;
    }

    int default_sub = 0;
    if (!submatches || num_submatches == 0) {
        submatches = &default_sub;
        num_submatches = 1u;
    }

    it->subs = (int *)malloc(num_submatches * sizeof(int));
    if (!it->subs) {
        it->done = true;
        return false;
    }
    memcpy(it->subs, submatches, num_submatches * sizeof(int));
    it->num_subs = num_submatches;
    it->sub_idx = num_submatches; /* Trigger first underlying advance */
    it->last_end = str;
    bregex_iter_init_n(&it->iter, re, str, len, flags);
    return true;
}

BREGEX_API bool bregex_token_iter_init(
    bregex_token_iterator_t *it,
    const bregex_t          *re,
    const char              *str,
    const int               *submatches,
    size_t                   num_submatches,
    bregex_match_flag_t      flags)
{
    return bregex_token_iter_init_n(it, re, str, str ? strlen(str) : 0,
                                    submatches, num_submatches, flags);
}

BREGEX_API bool bregex_token_iter_next(bregex_token_iterator_t *it) {
    if (!it || it->done) return false;

    for (;;) {
        if (it->has_current_match && it->sub_idx < it->num_subs) {
            int sid = it->subs[it->sub_idx++];
            const bregex_match_results_t *m = &it->iter.results;
            if (sid == -1) {
                it->current = m->prefix;
                return true;
            }
            if (sid >= 0 && (size_t)sid < m->size) {
                it->current = m->subs[sid];
            } else {
                it->current.first = it->iter.end;
                it->current.second = it->iter.end;
                it->current.matched = false;
            }
            return true;
        }

        if (bregex_iter_next(&it->iter)) {
            it->has_current_match = true;
            it->last_end = it->iter.results.subs[0].second;
            it->sub_idx = 0;
            continue;
        }

        it->has_current_match = false;
        /* Check if -1 (field splitting) was requested and trailing non-empty suffix remains */
        if (!it->trailing_emitted) {
            it->trailing_emitted = true;
            bool wants_split = false;
            for (size_t i = 0; i < it->num_subs; ++i) {
                if (it->subs[i] == -1) { wants_split = true; break; }
            }
            if (wants_split && it->last_end < it->iter.end) {
                it->current.first = it->last_end;
                it->current.second = it->iter.end;
                it->current.matched = true;
                return true;
            }
        }

        it->done = true;
        return false;
    }
}

BREGEX_API const bregex_sub_match_t *bregex_token_iter_current(const bregex_token_iterator_t *it) {
    if (!it || it->done) return NULL;
    return &it->current;
}

BREGEX_API void bregex_token_iter_free(bregex_token_iterator_t *it) {
    if (!it) return;
    bregex_iter_free(&it->iter);
    free(it->subs);
    it->subs = NULL;
    it->done = true;
}

/* -------------------------------------------------------------------------
 * bregex_replace (boost::regex_replace)
 * ------------------------------------------------------------------------- */
BREGEX_API char *bregex_replace_n(
    const bregex_t     *re,
    const char         *str,
    size_t              str_len,
    const char         *fmt,
    size_t              fmt_len,
    bregex_match_flag_t flags,
    size_t             *out_len)
{
    if (!re || !str || !fmt) {
        if (out_len) *out_len = 0;
        return NULL;
    }

    bregex_strbuf_t sb;
    bregex_priv_strbuf_init(&sb);
    bregex_priv_strbuf_append(&sb, "", 0);

    bool no_copy    = (flags & BREGEX_FORMAT_NO_COPY) != 0;
    bool first_only = (flags & BREGEX_FORMAT_FIRST_ONLY) != 0;

    bregex_iterator_t it;
    bregex_iter_init_n(&it, re, str, str_len, flags);

    const char *last_copied = str;
    const char *str_end = str + str_len;

    while (bregex_iter_next(&it)) {
        const bregex_match_results_t *m = bregex_iter_current(&it);
        if (!no_copy && m->prefix.second > m->prefix.first) {
            bregex_priv_strbuf_append(&sb, m->prefix.first, (size_t)(m->prefix.second - m->prefix.first));
        }
        br_append_formatted(&sb, m, re, fmt, fmt_len, flags);
        last_copied = m->subs[0].second;
        if (first_only) {
            break;
        }
    }

    if (!no_copy && last_copied < str_end) {
        bregex_priv_strbuf_append(&sb, last_copied, (size_t)(str_end - last_copied));
    }

    bregex_iter_free(&it);
    return bregex_priv_strbuf_detach(&sb, out_len);
}

BREGEX_API char *bregex_replace(
    const bregex_t     *re,
    const char         *str,
    const char         *fmt,
    bregex_match_flag_t flags,
    size_t             *out_len)
{
    if (!str || !fmt) {
        if (out_len) *out_len = 0;
        return NULL;
    }
    return bregex_replace_n(re, str, strlen(str), fmt, strlen(fmt), flags, out_len);
}
