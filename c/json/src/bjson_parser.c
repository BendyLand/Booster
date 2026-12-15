/*
 * bjson_parser.c - Incremental pull event parser & push DOM stream_parser
 */

#include "bjson_internal.h"

/* Container stack kinds & states */
#define BJSON_PRIV_STACK_OBJ 0u
#define BJSON_PRIV_STACK_ARR 1u

#define BJSON_PRIV_ROOT_EXPECT_VAL 0u
#define BJSON_PRIV_ROOT_DONE       1u

#define BJSON_PRIV_OBJ_FIRST_KEY_OR_END 0u
#define BJSON_PRIV_OBJ_EXPECT_COLON     1u
#define BJSON_PRIV_OBJ_EXPECT_VAL       2u
#define BJSON_PRIV_OBJ_AFTER_VAL        3u
#define BJSON_PRIV_OBJ_NEXT_KEY         4u

#define BJSON_PRIV_ARR_FIRST_VAL_OR_END 0u
#define BJSON_PRIV_ARR_AFTER_VAL        1u
#define BJSON_PRIV_ARR_NEXT_VAL         2u

/* Token modes */
#define BJSON_PRIV_TOK_IDLE       0u
#define BJSON_PRIV_TOK_COMMENT    1u
#define BJSON_PRIV_TOK_STRING_VAL 2u
#define BJSON_PRIV_TOK_STRING_KEY 3u
#define BJSON_PRIV_TOK_LITERAL    4u
#define BJSON_PRIV_TOK_NUMBER     5u

/* String sub-states */
#define BJSON_PRIV_STR_NORMAL 0u
#define BJSON_PRIV_STR_ESC    1u
#define BJSON_PRIV_STR_UHEX   2u

/* Number sub-states */
#define BJSON_PRIV_NUM_MINUS      0u
#define BJSON_PRIV_NUM_ZERO       1u
#define BJSON_PRIV_NUM_INT        2u
#define BJSON_PRIV_NUM_FRAC_FIRST 3u
#define BJSON_PRIV_NUM_FRAC       4u
#define BJSON_PRIV_NUM_EXP_SIGN   5u
#define BJSON_PRIV_NUM_EXP_FIRST  6u
#define BJSON_PRIV_NUM_EXP        7u

static bool bj_pp_scratch_push(bjson_pull_parser_t *pp, char c, bjson_error_t *err) {
    if (pp->scratch_len + 2u > pp->scratch_cap) {
        size_t ncap = (pp->scratch_cap == 0) ? 64u : (pp->scratch_cap * 2u);
        char *nb = (char *)bj_alloc(pp->alloc, ncap, 1u);
        if (!nb) {
            bjson_priv_set_error(err, BJSON_ERR_OOM, pp->total_offset, pp->line, pp->column, "out of memory");
            return false;
        }
        if (pp->scratch_len > 0) memcpy(nb, pp->scratch, pp->scratch_len);
        if (pp->scratch) bj_free(pp->alloc, pp->scratch, pp->scratch_cap, 1u);
        pp->scratch     = nb;
        pp->scratch_cap = ncap;
    }
    pp->scratch[pp->scratch_len++] = c;
    pp->scratch[pp->scratch_len]   = '\0';
    return true;
}

static bool bj_pp_encode_utf8_cp(bjson_pull_parser_t *pp, uint32_t cp, bjson_error_t *err) {
    if (cp <= 0x7Fu) {
        return bj_pp_scratch_push(pp, (char)cp, err);
    }
    if (cp <= 0x7FFu) {
        return bj_pp_scratch_push(pp, (char)(0xC0u | (cp >> 6u)), err) &&
               bj_pp_scratch_push(pp, (char)(0x80u | (cp & 0x3Fu)), err);
    }
    if (cp <= 0xFFFFu) {
        return bj_pp_scratch_push(pp, (char)(0xE0u | (cp >> 12u)), err) &&
               bj_pp_scratch_push(pp, (char)(0x80u | ((cp >> 6u) & 0x3Fu)), err) &&
               bj_pp_scratch_push(pp, (char)(0x80u | (cp & 0x3Fu)), err);
    }
    return bj_pp_scratch_push(pp, (char)(0xF0u | (cp >> 18u)), err) &&
           bj_pp_scratch_push(pp, (char)(0x80u | ((cp >> 12u) & 0x3Fu)), err) &&
           bj_pp_scratch_push(pp, (char)(0x80u | ((cp >> 6u) & 0x3Fu)), err) &&
           bj_pp_scratch_push(pp, (char)(0x80u | (cp & 0x3Fu)), err);
}

static bool bj_pp_push_container(bjson_pull_parser_t *pp, uint8_t kind, uint8_t init_state, bjson_error_t *err) {
    if (pp->depth >= pp->opts.max_depth) {
        bjson_priv_set_error(err, BJSON_ERR_MAX_DEPTH, pp->total_offset, pp->line, pp->column,
                     "maximum JSON nesting depth (%zu) exceeded", pp->opts.max_depth);
        return false;
    }
    if (pp->depth == pp->stack_cap) {
        size_t ncap = (pp->stack_cap == 0) ? 16u : (pp->stack_cap * 2u);
        uint8_t *nk = (uint8_t *)bj_alloc(pp->alloc, ncap, 1u);
        if (!nk) {
            bjson_priv_set_error(err, BJSON_ERR_OOM, pp->total_offset, pp->line, pp->column, "out of memory");
            return false;
        }
        uint8_t *ns = (uint8_t *)bj_alloc(pp->alloc, ncap, 1u);
        if (!ns) {
            bj_free(pp->alloc, nk, ncap, 1u);
            bjson_priv_set_error(err, BJSON_ERR_OOM, pp->total_offset, pp->line, pp->column, "out of memory");
            return false;
        }
        if (pp->depth > 0) {
            memcpy(nk, pp->stack_kinds, pp->depth);
            memcpy(ns, pp->stack_states, pp->depth);
        }
        if (pp->stack_kinds)  bj_free(pp->alloc, pp->stack_kinds, pp->stack_cap, 1u);
        if (pp->stack_states) bj_free(pp->alloc, pp->stack_states, pp->stack_cap, 1u);
        pp->stack_kinds  = nk;
        pp->stack_states = ns;
        pp->stack_cap    = ncap;
    }
    pp->stack_kinds[pp->depth]  = kind;
    pp->stack_states[pp->depth] = init_state;
    pp->depth++;
    return true;
}

/* Advance parent container state when a complete value finishes at current depth */
static void bj_pp_complete_value(bjson_pull_parser_t *pp) {
    if (pp->depth == 0) {
        pp->root_state = BJSON_PRIV_ROOT_DONE;
    } else {
        size_t top = pp->depth - 1u;
        if (pp->stack_kinds[top] == BJSON_PRIV_STACK_OBJ) {
            pp->stack_states[top] = BJSON_PRIV_OBJ_AFTER_VAL;
        } else {
            pp->stack_states[top] = BJSON_PRIV_ARR_AFTER_VAL;
        }
    }
}

static inline char bj_pp_consume_char(bjson_pull_parser_t *pp) {
    char c = pp->chunk[pp->chunk_pos++];
    pp->total_offset++;
    if (c == '\n') {
        pp->line++;
        pp->column = 1u;
    } else {
        pp->column++;
    }
    return c;
}

static bool bj_pp_finalize_number(bjson_pull_parser_t *pp, bjson_event_t *out_ev, bjson_error_t *err) {
    uint8_t st = pp->tok_sub;
    if (st == BJSON_PRIV_NUM_MINUS || st == BJSON_PRIV_NUM_FRAC_FIRST ||
        st == BJSON_PRIV_NUM_EXP_SIGN || st == BJSON_PRIV_NUM_EXP_FIRST)
    {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_NUMBER, pp->total_offset, pp->line, pp->column,
                     "incomplete numeric literal '%s'", pp->scratch ? pp->scratch : "");
        return false;
    }

    const char *s = pp->scratch;
    bool is_float = (st == BJSON_PRIV_NUM_FRAC || st == BJSON_PRIV_NUM_EXP);

    if (!is_float) {
        bool neg = (s[0] == '-');
        const char *p = neg ? (s + 1) : s;
        uint64_t acc = 0;
        bool overflow = false;
        while (*p) {
            uint64_t d = (uint64_t)(*p - '0');
            if (acc > (UINT64_MAX - d) / 10ULL) {
                overflow = true;
                break;
            }
            acc = acc * 10ULL + d;
            p++;
        }

        if (!overflow) {
            if (neg) {
                const uint64_t abs_min = (uint64_t)INT64_MAX + 1ULL;
                if (acc < abs_min) {
                    out_ev->type   = BJSON_EV_INT64;
                    out_ev->as.i64 = -(int64_t)acc;
                    return true;
                }
                if (acc == abs_min) {
                    out_ev->type   = BJSON_EV_INT64;
                    out_ev->as.i64 = INT64_MIN;
                    return true;
                }
            } else {
                if (acc <= (uint64_t)INT64_MAX) {
                    out_ev->type   = BJSON_EV_INT64;
                    out_ev->as.i64 = (int64_t)acc;
                } else {
                    out_ev->type   = BJSON_EV_UINT64;
                    out_ev->as.u64 = acc;
                }
                return true;
            }
        }
    }

    errno = 0;
    char *end = NULL;
    double d = strtod(s, &end);
    if (errno == ERANGE || !isfinite(d)) {
        bjson_priv_set_error(err, BJSON_ERR_NUMBER_OVERFLOW, pp->total_offset, pp->line, pp->column,
                     "numeric literal overflow '%s'", s);
        return false;
    }
    if (!end || *end != '\0') {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_NUMBER, pp->total_offset, pp->line, pp->column,
                     "invalid numeric literal '%s'", s);
        return false;
    }
    out_ev->type   = BJSON_EV_DOUBLE;
    out_ev->as.f64 = d;
    return true;
}

/* -------------------------------------------------------------------------
 * Pull Parser Lifecycle & Incremental `bjson_pull_next`
 * ------------------------------------------------------------------------- */
BJSON_API bool bjson_pull_init(
    bjson_pull_parser_t      *pp,
    const bjson_parse_opts_t *opts,
    bjson_alloc_t            *alloc)
{
    if (!pp) return false;
    memset(pp, 0, sizeof(*pp));
    pp->alloc = bj_resolve_alloc(alloc);
    if (opts) {
        pp->opts = *opts;
    }
    if (pp->opts.max_depth == 0) {
        pp->opts.max_depth = 128u;
    }
    pp->line   = 1u;
    pp->column = 1u;
    return true;
}

BJSON_API void bjson_pull_reset(bjson_pull_parser_t *pp) {
    if (!pp) return;
    pp->chunk            = NULL;
    pp->chunk_len        = 0;
    pp->chunk_pos        = 0;
    pp->eof_signaled     = false;
    pp->doc_started      = false;
    pp->doc_done         = false;
    pp->depth            = 0;
    pp->root_state       = BJSON_PRIV_ROOT_EXPECT_VAL;
    pp->tok_mode         = BJSON_PRIV_TOK_IDLE;
    pp->tok_sub          = 0;
    pp->u_hex_acc        = 0;
    pp->u_high_surrogate = 0;
    pp->u_hex_digits     = 0;
    pp->utf8_need        = 0;
    pp->utf8_seen        = 0;
    pp->utf8_first       = 0;
    pp->utf8_cp          = 0;
    pp->scratch_len      = 0;
    pp->total_offset     = 0;
    pp->line             = 1u;
    pp->column           = 1u;
}

BJSON_API void bjson_pull_destroy(bjson_pull_parser_t *pp) {
    if (!pp) return;
    if (pp->stack_kinds)  bj_free(pp->alloc, pp->stack_kinds, pp->stack_cap, 1u);
    if (pp->stack_states) bj_free(pp->alloc, pp->stack_states, pp->stack_cap, 1u);
    if (pp->scratch)      bj_free(pp->alloc, pp->scratch, pp->scratch_cap, 1u);
    memset(pp, 0, sizeof(*pp));
}

BJSON_API void bjson_pull_feed(bjson_pull_parser_t *pp, const char *data, size_t len) {
    if (!pp) return;
    pp->chunk     = data;
    pp->chunk_len = len;
    pp->chunk_pos = 0;
}

BJSON_API void bjson_pull_set_eof(bjson_pull_parser_t *pp) {
    if (!pp) return;
    pp->eof_signaled = true;
}

static bool bj_pp_begin_value_token(
    bjson_pull_parser_t *pp,
    char                 c,
    bjson_event_t       *out_ev,
    bool                *out_emitted,
    bjson_error_t       *err)
{
    *out_emitted = false;
    pp->doc_started = true;

    if (c == '{') {
        if (!bj_pp_push_container(pp, BJSON_PRIV_STACK_OBJ, BJSON_PRIV_OBJ_FIRST_KEY_OR_END, err)) return false;
        out_ev->type = BJSON_EV_OBJECT_BEGIN;
        *out_emitted = true;
        return true;
    }
    if (c == '[') {
        if (!bj_pp_push_container(pp, BJSON_PRIV_STACK_ARR, BJSON_PRIV_ARR_FIRST_VAL_OR_END, err)) return false;
        out_ev->type = BJSON_EV_ARRAY_BEGIN;
        *out_emitted = true;
        return true;
    }
    if (c == '"') {
        pp->tok_mode         = BJSON_PRIV_TOK_STRING_VAL;
        pp->tok_sub          = BJSON_PRIV_STR_NORMAL;
        pp->scratch_len      = 0;
        pp->u_high_surrogate = 0;
        pp->utf8_need        = 0;
        return true;
    }
    if (c == 't') {
        pp->tok_mode     = BJSON_PRIV_TOK_LITERAL;
        pp->tok_sub      = 0; /* true */
        pp->u_hex_digits = 1u;
        return true;
    }
    if (c == 'f') {
        pp->tok_mode     = BJSON_PRIV_TOK_LITERAL;
        pp->tok_sub      = 1; /* false */
        pp->u_hex_digits = 1u;
        return true;
    }
    if (c == 'n') {
        pp->tok_mode     = BJSON_PRIV_TOK_LITERAL;
        pp->tok_sub      = 2; /* null */
        pp->u_hex_digits = 1u;
        return true;
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
        pp->tok_mode    = BJSON_PRIV_TOK_NUMBER;
        pp->scratch_len = 0;
        if (!bj_pp_scratch_push(pp, c, err)) return false;
        if (c == '-')      pp->tok_sub = BJSON_PRIV_NUM_MINUS;
        else if (c == '0') pp->tok_sub = BJSON_PRIV_NUM_ZERO;
        else               pp->tok_sub = BJSON_PRIV_NUM_INT;
        return true;
    }

    bjson_priv_set_error(err, BJSON_ERR_SYNTAX, pp->total_offset - 1u, pp->line, pp->column - 1u,
                 "unexpected character '%c' when expecting JSON value", isprint((unsigned char)c) ? c : '?');
    return false;
}

BJSON_API bjson_event_type_t bjson_pull_next(
    bjson_pull_parser_t *pp,
    bjson_event_t       *out_ev,
    bjson_error_t       *err)
{
    bjson_event_t dummy_ev;
    if (!out_ev) out_ev = &dummy_ev;
    memset(out_ev, 0, sizeof(*out_ev));
    bjson_error_clear(err);

    if (!pp) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "null pull parser");
        out_ev->type = BJSON_EV_ERROR;
        return BJSON_EV_ERROR;
    }

    for (;;) {
        if (pp->doc_done) {
            out_ev->type = BJSON_EV_DONE;
            return BJSON_EV_DONE;
        }

        /* Once root value is complete and no partial number is open, finish immediately */
        if (pp->root_state == BJSON_PRIV_ROOT_DONE && pp->tok_mode == BJSON_PRIV_TOK_IDLE) {
            pp->doc_done = true;
            out_ev->type = BJSON_EV_DONE;
            return BJSON_EV_DONE;
        }

        /* Out of bytes in current chunk? */
        if (pp->chunk_pos >= pp->chunk_len) {
            if (!pp->eof_signaled) {
                out_ev->type = BJSON_EV_NEED_MORE;
                return BJSON_EV_NEED_MORE;
            }

            /* EOF reached: finalize pending number or line comment, else error if incomplete */
            if (pp->tok_mode == BJSON_PRIV_TOK_NUMBER) {
                if (!bj_pp_finalize_number(pp, out_ev, err)) {
                    out_ev->type = BJSON_EV_ERROR;
                    return BJSON_EV_ERROR;
                }
                pp->tok_mode = BJSON_PRIV_TOK_IDLE;
                bj_pp_complete_value(pp);
                return out_ev->type;
            }
            if (pp->tok_mode == BJSON_PRIV_TOK_COMMENT && pp->tok_sub == 1u) {
                pp->tok_mode = BJSON_PRIV_TOK_IDLE;
                continue;
            }
            if (pp->root_state == BJSON_PRIV_ROOT_DONE && pp->depth == 0 && pp->tok_mode == BJSON_PRIV_TOK_IDLE) {
                pp->doc_done = true;
                out_ev->type = BJSON_EV_DONE;
                return BJSON_EV_DONE;
            }
            bjson_priv_set_error(err, BJSON_ERR_UNEXPECTED_EOF, pp->total_offset, pp->line, pp->column,
                         "unexpected end of JSON input");
            out_ev->type = BJSON_EV_ERROR;
            return BJSON_EV_ERROR;
        }

        /* -----------------------------------------------------------------
         * Active Token Mode: Comment (line or block comment)
         * ----------------------------------------------------------------- */
        if (pp->tok_mode == BJSON_PRIV_TOK_COMMENT) {
            char c = bj_pp_consume_char(pp);
            if (pp->tok_sub == 0u) {
                if (c == '/')      pp->tok_sub = 1u;
                else if (c == '*') pp->tok_sub = 2u;
                else {
                    bjson_priv_set_error(err, BJSON_ERR_SYNTAX, pp->total_offset - 1u, pp->line, pp->column - 1u,
                                 "expected '/' or '*' after '/'");
                    out_ev->type = BJSON_EV_ERROR;
                    return BJSON_EV_ERROR;
                }
            } else if (pp->tok_sub == 1u) {
                if (c == '\n') pp->tok_mode = BJSON_PRIV_TOK_IDLE;
            } else if (pp->tok_sub == 2u) {
                if (c == '*') pp->tok_sub = 3u;
            } else {
                if (c == '/')      pp->tok_mode = BJSON_PRIV_TOK_IDLE;
                else if (c != '*') pp->tok_sub = 2u;
            }
            continue;
        }

        /* -----------------------------------------------------------------
         * Active Token Mode: String (Key or Value)
         * ----------------------------------------------------------------- */
        if (pp->tok_mode == BJSON_PRIV_TOK_STRING_VAL || pp->tok_mode == BJSON_PRIV_TOK_STRING_KEY) {
            char c = bj_pp_consume_char(pp);
            uint8_t uc = (uint8_t)c;

            if (pp->tok_sub == BJSON_PRIV_STR_NORMAL) {
                if (pp->utf8_need > 0) {
                    if ((uc & 0xC0u) != 0x80u) {
                        bjson_priv_set_error(err, BJSON_ERR_INVALID_UTF8, pp->total_offset - 1u, pp->line, pp->column,
                                     "invalid UTF-8 continuation byte");
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                    pp->utf8_cp = (pp->utf8_cp << 6u) | (uint32_t)(uc & 0x3Fu);
                    pp->utf8_seen++;
                    if (!bj_pp_scratch_push(pp, c, err)) {
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                    if (pp->utf8_seen == pp->utf8_need) {
                        uint32_t cp = pp->utf8_cp;
                        bool bad = (pp->utf8_need == 1u && cp < 0x80u) ||
                                   (pp->utf8_need == 2u && (cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu))) ||
                                   (pp->utf8_need == 3u && (cp < 0x10000u || cp > 0x10FFFFu));
                        pp->utf8_need = 0;
                        if (bad) {
                            bjson_priv_set_error(err, BJSON_ERR_INVALID_UTF8, pp->total_offset - 1u, pp->line, pp->column,
                                         "overlong or invalid UTF-8 codepoint");
                            out_ev->type = BJSON_EV_ERROR;
                            return BJSON_EV_ERROR;
                        }
                    }
                    continue;
                }

                if (pp->u_high_surrogate != 0 && c != '\\') {
                    bjson_priv_set_error(err, BJSON_ERR_INVALID_ESCAPE, pp->total_offset - 1u, pp->line, pp->column,
                                 "unpaired UTF-16 high surrogate in JSON string");
                    out_ev->type = BJSON_EV_ERROR;
                    return BJSON_EV_ERROR;
                }

                if (c == '"') {
                    bool is_key = (pp->tok_mode == BJSON_PRIV_TOK_STRING_KEY);
                    pp->tok_mode = BJSON_PRIV_TOK_IDLE;
                    out_ev->type = is_key ? BJSON_EV_KEY : BJSON_EV_STRING;
                    out_ev->as.str.ptr = pp->scratch ? pp->scratch : "";
                    out_ev->as.str.len = pp->scratch_len;
                    if (is_key) {
                        pp->stack_states[pp->depth - 1u] = BJSON_PRIV_OBJ_EXPECT_COLON;
                    } else {
                        bj_pp_complete_value(pp);
                    }
                    return out_ev->type;
                }
                if (c == '\\') {
                    pp->tok_sub = BJSON_PRIV_STR_ESC;
                    continue;
                }
                if (uc < 0x20u) {
                    bjson_priv_set_error(err, BJSON_ERR_SYNTAX, pp->total_offset - 1u, pp->line, pp->column,
                                 "unescaped control character (0x%02X) in JSON string", (unsigned)uc);
                    out_ev->type = BJSON_EV_ERROR;
                    return BJSON_EV_ERROR;
                }
                if (uc >= 0x80u && !pp->opts.allow_invalid_utf8) {
                    if (uc >= 0xC2u && uc <= 0xDFu) {
                        pp->utf8_need = 1u; pp->utf8_seen = 0; pp->utf8_cp = uc & 0x1Fu;
                    } else if (uc >= 0xE0u && uc <= 0xEFu) {
                        pp->utf8_need = 2u; pp->utf8_seen = 0; pp->utf8_cp = uc & 0x0Fu;
                    } else if (uc >= 0xF0u && uc <= 0xF4u) {
                        pp->utf8_need = 3u; pp->utf8_seen = 0; pp->utf8_cp = uc & 0x07u;
                    } else {
                        bjson_priv_set_error(err, BJSON_ERR_INVALID_UTF8, pp->total_offset - 1u, pp->line, pp->column,
                                     "invalid UTF-8 leading byte (0x%02X)", (unsigned)uc);
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                }
                if (!bj_pp_scratch_push(pp, c, err)) {
                    out_ev->type = BJSON_EV_ERROR;
                    return BJSON_EV_ERROR;
                }
                continue;
            }

            if (pp->tok_sub == BJSON_PRIV_STR_ESC) {
                if (pp->u_high_surrogate != 0 && c != 'u') {
                    bjson_priv_set_error(err, BJSON_ERR_INVALID_ESCAPE, pp->total_offset - 1u, pp->line, pp->column,
                                 "unpaired UTF-16 high surrogate must be followed by \\uDCxx");
                    out_ev->type = BJSON_EV_ERROR;
                    return BJSON_EV_ERROR;
                }
                char out_c = 0;
                bool simple = true;
                switch (c) {
                    case '"':  out_c = '"';  break;
                    case '\\': out_c = '\\'; break;
                    case '/':  out_c = '/';  break;
                    case 'b':  out_c = '\b'; break;
                    case 'f':  out_c = '\f'; break;
                    case 'n':  out_c = '\n'; break;
                    case 'r':  out_c = '\r'; break;
                    case 't':  out_c = '\t'; break;
                    case 'u':
                        simple = false;
                        pp->tok_sub      = BJSON_PRIV_STR_UHEX;
                        pp->u_hex_acc    = 0;
                        pp->u_hex_digits = 0;
                        break;
                    default:
                        bjson_priv_set_error(err, BJSON_ERR_INVALID_ESCAPE, pp->total_offset - 1u, pp->line, pp->column,
                                     "invalid string escape '\\%c'", isprint(uc) ? c : '?');
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                }
                if (simple) {
                    if (!bj_pp_scratch_push(pp, out_c, err)) {
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                    pp->tok_sub = BJSON_PRIV_STR_NORMAL;
                }
                continue;
            }

            /* BJSON_PRIV_STR_UHEX */
            uint16_t hv = 0;
            if (c >= '0' && c <= '9')      hv = (uint16_t)(c - '0');
            else if (c >= 'a' && c <= 'f') hv = (uint16_t)(10 + (c - 'a'));
            else if (c >= 'A' && c <= 'F') hv = (uint16_t)(10 + (c - 'A'));
            else {
                bjson_priv_set_error(err, BJSON_ERR_INVALID_ESCAPE, pp->total_offset - 1u, pp->line, pp->column,
                             "invalid hex digit in \\uXXXX escape");
                out_ev->type = BJSON_EV_ERROR;
                return BJSON_EV_ERROR;
            }
            pp->u_hex_acc = (uint16_t)((pp->u_hex_acc << 4u) | hv);
            pp->u_hex_digits++;
            if (pp->u_hex_digits == 4u) {
                uint16_t u = pp->u_hex_acc;
                if (pp->u_high_surrogate != 0) {
                    if (u < 0xDC00u || u > 0xDFFFu) {
                        bjson_priv_set_error(err, BJSON_ERR_INVALID_ESCAPE, pp->total_offset - 1u, pp->line, pp->column,
                                     "invalid UTF-16 low surrogate \\u%04X", (unsigned)u);
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                    uint32_t cp = 0x10000u + (((uint32_t)(pp->u_high_surrogate - 0xD800u) << 10u) |
                                              (uint32_t)(u - 0xDC00u));
                    pp->u_high_surrogate = 0;
                    if (!bj_pp_encode_utf8_cp(pp, cp, err)) {
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                } else if (u >= 0xD800u && u <= 0xDBFFu) {
                    pp->u_high_surrogate = u;
                } else if (u >= 0xDC00u && u <= 0xDFFFu) {
                    bjson_priv_set_error(err, BJSON_ERR_INVALID_ESCAPE, pp->total_offset - 1u, pp->line, pp->column,
                                 "unexpected lone UTF-16 low surrogate \\u%04X", (unsigned)u);
                    out_ev->type = BJSON_EV_ERROR;
                    return BJSON_EV_ERROR;
                } else {
                    if (!bj_pp_encode_utf8_cp(pp, (uint32_t)u, err)) {
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                }
                pp->tok_sub = BJSON_PRIV_STR_NORMAL;
            }
            continue;
        }

        /* -----------------------------------------------------------------
         * Active Token Mode: Keyword Literal (`true`, `false`, `null`)
         * ----------------------------------------------------------------- */
        if (pp->tok_mode == BJSON_PRIV_TOK_LITERAL) {
            static const char *const k_lits[3] = { "true", "false", "null" };
            static const uint8_t     k_lens[3] = { 4u, 5u, 4u };
            const char *word = k_lits[pp->tok_sub];
            uint8_t wlen = k_lens[pp->tok_sub];

            char c = bj_pp_consume_char(pp);
            if (c != word[pp->u_hex_digits]) {
                bjson_priv_set_error(err, BJSON_ERR_SYNTAX, pp->total_offset - 1u, pp->line, pp->column - 1u,
                             "invalid literal (expected '%s')", word);
                out_ev->type = BJSON_EV_ERROR;
                return BJSON_EV_ERROR;
            }
            pp->u_hex_digits++;
            if (pp->u_hex_digits == wlen) {
                uint8_t kind_id = pp->tok_sub;
                pp->tok_mode = BJSON_PRIV_TOK_IDLE;
                bj_pp_complete_value(pp);
                if (kind_id == 0u) {
                    out_ev->type = BJSON_EV_BOOL;
                    out_ev->as.b = true;
                } else if (kind_id == 1u) {
                    out_ev->type = BJSON_EV_BOOL;
                    out_ev->as.b = false;
                } else {
                    out_ev->type = BJSON_EV_NULL;
                }
                return out_ev->type;
            }
            continue;
        }

        /* -----------------------------------------------------------------
         * Active Token Mode: RFC 8259 Number (Peeks delimiter without eating!)
         * ----------------------------------------------------------------- */
        if (pp->tok_mode == BJSON_PRIV_TOK_NUMBER) {
            char c = pp->chunk[pp->chunk_pos]; /* Peek first */
            bool consume = false;

            switch (pp->tok_sub) {
                case BJSON_PRIV_NUM_MINUS:
                    if (c == '0')                   { pp->tok_sub = BJSON_PRIV_NUM_ZERO; consume = true; }
                    else if (c >= '1' && c <= '9')  { pp->tok_sub = BJSON_PRIV_NUM_INT;  consume = true; }
                    else {
                        bjson_priv_set_error(err, BJSON_ERR_INVALID_NUMBER, pp->total_offset, pp->line, pp->column,
                                     "expected digit after '-'");
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                    break;
                case BJSON_PRIV_NUM_ZERO:
                    if (c == '.')                  { pp->tok_sub = BJSON_PRIV_NUM_FRAC_FIRST; consume = true; }
                    else if (c == 'e' || c == 'E') { pp->tok_sub = BJSON_PRIV_NUM_EXP_SIGN;   consume = true; }
                    else if (c >= '0' && c <= '9') {
                        bjson_priv_set_error(err, BJSON_ERR_INVALID_NUMBER, pp->total_offset, pp->line, pp->column,
                                     "leading zeros are not allowed in JSON numbers");
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                    break;
                case BJSON_PRIV_NUM_INT:
                    if (c >= '0' && c <= '9')      { consume = true; }
                    else if (c == '.')             { pp->tok_sub = BJSON_PRIV_NUM_FRAC_FIRST; consume = true; }
                    else if (c == 'e' || c == 'E') { pp->tok_sub = BJSON_PRIV_NUM_EXP_SIGN;   consume = true; }
                    break;
                case BJSON_PRIV_NUM_FRAC_FIRST:
                    if (c >= '0' && c <= '9') { pp->tok_sub = BJSON_PRIV_NUM_FRAC; consume = true; }
                    else {
                        bjson_priv_set_error(err, BJSON_ERR_INVALID_NUMBER, pp->total_offset, pp->line, pp->column,
                                     "expected digit after decimal point");
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                    break;
                case BJSON_PRIV_NUM_FRAC:
                    if (c >= '0' && c <= '9')      { consume = true; }
                    else if (c == 'e' || c == 'E') { pp->tok_sub = BJSON_PRIV_NUM_EXP_SIGN; consume = true; }
                    break;
                case BJSON_PRIV_NUM_EXP_SIGN:
                    if (c == '+' || c == '-')      { pp->tok_sub = BJSON_PRIV_NUM_EXP_FIRST; consume = true; }
                    else if (c >= '0' && c <= '9') { pp->tok_sub = BJSON_PRIV_NUM_EXP;       consume = true; }
                    else {
                        bjson_priv_set_error(err, BJSON_ERR_INVALID_NUMBER, pp->total_offset, pp->line, pp->column,
                                     "expected exponent digits");
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                    break;
                case BJSON_PRIV_NUM_EXP_FIRST:
                    if (c >= '0' && c <= '9') { pp->tok_sub = BJSON_PRIV_NUM_EXP; consume = true; }
                    else {
                        bjson_priv_set_error(err, BJSON_ERR_INVALID_NUMBER, pp->total_offset, pp->line, pp->column,
                                     "expected digit after exponent sign");
                        out_ev->type = BJSON_EV_ERROR;
                        return BJSON_EV_ERROR;
                    }
                    break;
                case BJSON_PRIV_NUM_EXP:
                    if (c >= '0' && c <= '9') { consume = true; }
                    break;
            }

            if (consume) {
                (void)bj_pp_consume_char(pp);
                if (!bj_pp_scratch_push(pp, c, err)) {
                    out_ev->type = BJSON_EV_ERROR;
                    return BJSON_EV_ERROR;
                }
                continue;
            }

            /* Delimiter reached: finalize number without consuming `c` */
            if (!bj_pp_finalize_number(pp, out_ev, err)) {
                out_ev->type = BJSON_EV_ERROR;
                return BJSON_EV_ERROR;
            }
            pp->tok_mode = BJSON_PRIV_TOK_IDLE;
            bj_pp_complete_value(pp);
            return out_ev->type;
        }

        /* -----------------------------------------------------------------
         * BJSON_PRIV_TOK_IDLE: Skip whitespace/comments & dispatch container state
         * ----------------------------------------------------------------- */
        char c = bj_pp_consume_char(pp);
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            continue;
        }
        if (c == '/' && pp->opts.allow_comments) {
            pp->tok_mode = BJSON_PRIV_TOK_COMMENT;
            pp->tok_sub  = 0;
            continue;
        }

        if (pp->depth == 0) {
            bool emitted = false;
            if (!bj_pp_begin_value_token(pp, c, out_ev, &emitted, err)) {
                out_ev->type = BJSON_EV_ERROR;
                return BJSON_EV_ERROR;
            }
            if (emitted) return out_ev->type;
            continue;
        }

        size_t top = pp->depth - 1u;
        uint8_t kind = pp->stack_kinds[top];
        uint8_t st   = pp->stack_states[top];

        if (kind == BJSON_PRIV_STACK_OBJ) {
            if (st == BJSON_PRIV_OBJ_FIRST_KEY_OR_END || st == BJSON_PRIV_OBJ_NEXT_KEY) {
                if (c == '}' && (st == BJSON_PRIV_OBJ_FIRST_KEY_OR_END || pp->opts.allow_trailing_commas)) {
                    pp->depth--;
                    bj_pp_complete_value(pp);
                    out_ev->type = BJSON_EV_OBJECT_END;
                    return BJSON_EV_OBJECT_END;
                }
                if (c == '"') {
                    pp->tok_mode         = BJSON_PRIV_TOK_STRING_KEY;
                    pp->tok_sub          = BJSON_PRIV_STR_NORMAL;
                    pp->scratch_len      = 0;
                    pp->u_high_surrogate = 0;
                    pp->utf8_need        = 0;
                    continue;
                }
                bjson_priv_set_error(err, BJSON_ERR_SYNTAX, pp->total_offset - 1u, pp->line, pp->column - 1u,
                             "expected object key string");
                out_ev->type = BJSON_EV_ERROR;
                return BJSON_EV_ERROR;
            }
            if (st == BJSON_PRIV_OBJ_EXPECT_COLON) {
                if (c != ':') {
                    bjson_priv_set_error(err, BJSON_ERR_SYNTAX, pp->total_offset - 1u, pp->line, pp->column - 1u,
                                 "expected ':' after object key");
                    out_ev->type = BJSON_EV_ERROR;
                    return BJSON_EV_ERROR;
                }
                pp->stack_states[top] = BJSON_PRIV_OBJ_EXPECT_VAL;
                continue;
            }
            if (st == BJSON_PRIV_OBJ_EXPECT_VAL) {
                bool emitted = false;
                if (!bj_pp_begin_value_token(pp, c, out_ev, &emitted, err)) {
                    out_ev->type = BJSON_EV_ERROR;
                    return BJSON_EV_ERROR;
                }
                if (emitted) return out_ev->type;
                continue;
            }
            /* BJSON_PRIV_OBJ_AFTER_VAL */
            if (c == ',') {
                pp->stack_states[top] = BJSON_PRIV_OBJ_NEXT_KEY;
                continue;
            }
            if (c == '}') {
                pp->depth--;
                bj_pp_complete_value(pp);
                out_ev->type = BJSON_EV_OBJECT_END;
                return BJSON_EV_OBJECT_END;
            }
            bjson_priv_set_error(err, BJSON_ERR_SYNTAX, pp->total_offset - 1u, pp->line, pp->column - 1u,
                         "expected ',' or '}' in object");
            out_ev->type = BJSON_EV_ERROR;
            return BJSON_EV_ERROR;
        } else {
            /* BJSON_PRIV_STACK_ARR */
            if (st == BJSON_PRIV_ARR_FIRST_VAL_OR_END || st == BJSON_PRIV_ARR_NEXT_VAL) {
                if (c == ']' && (st == BJSON_PRIV_ARR_FIRST_VAL_OR_END || pp->opts.allow_trailing_commas)) {
                    pp->depth--;
                    bj_pp_complete_value(pp);
                    out_ev->type = BJSON_EV_ARRAY_END;
                    return BJSON_EV_ARRAY_END;
                }
                bool emitted = false;
                if (!bj_pp_begin_value_token(pp, c, out_ev, &emitted, err)) {
                    out_ev->type = BJSON_EV_ERROR;
                    return BJSON_EV_ERROR;
                }
                if (emitted) return out_ev->type;
                continue;
            }
            /* BJSON_PRIV_ARR_AFTER_VAL */
            if (c == ',') {
                pp->stack_states[top] = BJSON_PRIV_ARR_NEXT_VAL;
                continue;
            }
            if (c == ']') {
                pp->depth--;
                bj_pp_complete_value(pp);
                out_ev->type = BJSON_EV_ARRAY_END;
                return BJSON_EV_ARRAY_END;
            }
            bjson_priv_set_error(err, BJSON_ERR_SYNTAX, pp->total_offset - 1u, pp->line, pp->column - 1u,
                         "expected ',' or ']' in array");
            out_ev->type = BJSON_EV_ERROR;
            return BJSON_EV_ERROR;
        }
    }
}

/* -------------------------------------------------------------------------
 * 2B. Incremental Push DOM `stream_parser` (`bjson_stream_parser_t`)
 * ------------------------------------------------------------------------- */
static bool bj_sp_push_dom_node(bjson_stream_parser_t *sp, bjson_value_t *node, bjson_error_t *err) {
    if (sp->dom_depth == sp->dom_cap) {
        size_t ncap = (sp->dom_cap == 0) ? 16u : (sp->dom_cap * 2u);
        bjson_value_t **ns = (bjson_value_t **)bj_alloc(
            sp->pull.alloc, ncap * sizeof(bjson_value_t *), BJSON_DEFAULT_ALIGN);
        if (!ns) {
            bjson_priv_set_error(err, BJSON_ERR_OOM, sp->pull.total_offset, sp->pull.line, sp->pull.column, "out of memory");
            return false;
        }
        if (sp->dom_depth > 0) memcpy(ns, sp->dom_stack, sp->dom_depth * sizeof(bjson_value_t *));
        if (sp->dom_stack) {
            bj_free(sp->pull.alloc, sp->dom_stack, sp->dom_cap * sizeof(bjson_value_t *), BJSON_DEFAULT_ALIGN);
        }
        sp->dom_stack = ns;
        sp->dom_cap   = ncap;
    }
    sp->dom_stack[sp->dom_depth++] = node;
    return true;
}

/* Allocate or select destination `bjson_value_t *` for the next value event */
static bjson_value_t *bj_sp_acquire_value_slot(bjson_stream_parser_t *sp, bjson_error_t *err) {
    if (sp->dom_depth == 0) {
        bjson_value_init(&sp->root, sp->dom_alloc);
        sp->has_root = true;
        return &sp->root;
    }
    bjson_value_t *parent = sp->dom_stack[sp->dom_depth - 1u];
    if (parent->kind == BJSON_KIND_ARRAY) {
        bjson_value_t *el = bjson_arr_push_new(parent);
        if (!el) {
            bjson_priv_set_error(err, BJSON_ERR_OOM, sp->pull.total_offset, sp->pull.line, sp->pull.column, "out of memory");
        }
        return el;
    }
    /* Object parent: insert/overwrite using `pending_key` */
    const char *kstr = bjson_str_cstr(&sp->pending_key);
    size_t klen = sp->pending_key.len;
    bjson_value_t *slot = bjson_obj_set_slot_n(parent, kstr, klen);
    bjson_priv_str_destroy(sp->pull.alloc, &sp->pending_key);
    sp->has_pending_key = false;
    if (!slot) {
        bjson_priv_set_error(err, BJSON_ERR_OOM, sp->pull.total_offset, sp->pull.line, sp->pull.column, "out of memory");
        return NULL;
    }
    bjson_set_null(slot);
    return slot;
}

static bool bj_sp_pump(bjson_stream_parser_t *sp, bjson_error_t *err) {
    for (;;) {
        bjson_event_t ev;
        bjson_event_type_t et = bjson_pull_next(&sp->pull, &ev, err);
        switch (et) {
            case BJSON_EV_NEED_MORE:
            case BJSON_EV_DONE:
                return true;
            case BJSON_EV_ERROR:
                return false;
            case BJSON_EV_KEY:
                if (sp->has_pending_key) {
                    bjson_priv_str_destroy(sp->pull.alloc, &sp->pending_key);
                }
                if (!bjson_priv_str_init_n(sp->pull.alloc, &sp->pending_key, ev.as.str.ptr, ev.as.str.len)) {
                    bjson_priv_set_error(err, BJSON_ERR_OOM, sp->pull.total_offset, sp->pull.line, sp->pull.column,
                                 "out of memory");
                    return false;
                }
                sp->has_pending_key = true;
                break;
            case BJSON_EV_OBJECT_BEGIN: {
                bjson_value_t *slot = bj_sp_acquire_value_slot(sp, err);
                if (!slot) return false;
                bjson_set_object(slot, 0);
                if (!bj_sp_push_dom_node(sp, slot, err)) return false;
                break;
            }
            case BJSON_EV_ARRAY_BEGIN: {
                bjson_value_t *slot = bj_sp_acquire_value_slot(sp, err);
                if (!slot) return false;
                bjson_set_array(slot, 0);
                if (!bj_sp_push_dom_node(sp, slot, err)) return false;
                break;
            }
            case BJSON_EV_OBJECT_END:
            case BJSON_EV_ARRAY_END:
                if (sp->dom_depth > 0) sp->dom_depth--;
                break;
            case BJSON_EV_NULL: {
                bjson_value_t *slot = bj_sp_acquire_value_slot(sp, err);
                if (!slot) return false;
                bjson_set_null(slot);
                break;
            }
            case BJSON_EV_BOOL: {
                bjson_value_t *slot = bj_sp_acquire_value_slot(sp, err);
                if (!slot) return false;
                bjson_set_bool(slot, ev.as.b);
                break;
            }
            case BJSON_EV_INT64: {
                bjson_value_t *slot = bj_sp_acquire_value_slot(sp, err);
                if (!slot) return false;
                bjson_set_int64(slot, ev.as.i64);
                break;
            }
            case BJSON_EV_UINT64: {
                bjson_value_t *slot = bj_sp_acquire_value_slot(sp, err);
                if (!slot) return false;
                bjson_set_uint64(slot, ev.as.u64);
                break;
            }
            case BJSON_EV_DOUBLE: {
                bjson_value_t *slot = bj_sp_acquire_value_slot(sp, err);
                if (!slot) return false;
                bjson_set_double(slot, ev.as.f64);
                break;
            }
            case BJSON_EV_STRING: {
                bjson_value_t *slot = bj_sp_acquire_value_slot(sp, err);
                if (!slot) return false;
                if (!bjson_set_string_n(slot, ev.as.str.ptr, ev.as.str.len)) {
                    bjson_priv_set_error(err, BJSON_ERR_OOM, sp->pull.total_offset, sp->pull.line, sp->pull.column,
                                 "out of memory");
                    return false;
                }
                break;
            }
        }
    }
}

BJSON_API bool bjson_stream_parser_init(
    bjson_stream_parser_t    *sp,
    const bjson_parse_opts_t *opts,
    bjson_alloc_t            *dom_alloc,
    bjson_alloc_t            *parser_alloc)
{
    if (!sp) return false;
    memset(sp, 0, sizeof(*sp));
    sp->dom_alloc = bj_resolve_alloc(dom_alloc);
    bjson_alloc_t *pa = bj_resolve_alloc(parser_alloc ? parser_alloc : sp->dom_alloc);
    if (!bjson_pull_init(&sp->pull, opts, pa)) return false;
    bjson_value_init(&sp->root, sp->dom_alloc);
    return true;
}

BJSON_API void bjson_stream_parser_reset(bjson_stream_parser_t *sp, bjson_alloc_t *new_dom_alloc) {
    if (!sp) return;
    if (sp->has_root) {
        bjson_value_destroy(&sp->root);
        sp->has_root = false;
    }
    if (sp->has_pending_key) {
        bjson_priv_str_destroy(sp->pull.alloc, &sp->pending_key);
        sp->has_pending_key = false;
    }
    if (new_dom_alloc) {
        sp->dom_alloc = bj_resolve_alloc(new_dom_alloc);
    }
    bjson_value_init(&sp->root, sp->dom_alloc);
    sp->dom_depth = 0;
    bjson_pull_reset(&sp->pull);
}

BJSON_API void bjson_stream_parser_destroy(bjson_stream_parser_t *sp) {
    if (!sp) return;
    if (sp->has_root) {
        bjson_value_destroy(&sp->root);
    }
    if (sp->has_pending_key) {
        bjson_priv_str_destroy(sp->pull.alloc, &sp->pending_key);
    }
    if (sp->dom_stack) {
        bj_free(sp->pull.alloc, sp->dom_stack, sp->dom_cap * sizeof(bjson_value_t *), BJSON_DEFAULT_ALIGN);
    }
    bjson_pull_destroy(&sp->pull);
    memset(sp, 0, sizeof(*sp));
}

BJSON_API size_t bjson_stream_parser_write_some(
    bjson_stream_parser_t *sp,
    const char            *data,
    size_t                 len,
    bjson_error_t         *err)
{
    bjson_error_clear(err);
    if (!sp || (len > 0 && !data)) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "invalid arguments to bjson_stream_parser_write_some");
        return 0;
    }
    if (sp->pull.doc_done || len == 0) return 0;
    bjson_pull_feed(&sp->pull, data, len);
    if (!bj_sp_pump(sp, err)) {
        return sp->pull.chunk_pos;
    }
    return sp->pull.chunk_pos;
}

/* Consume trailing whitespace (and optional comments) after root value in `write` mode */
static bool bj_skip_trailing_ws(bjson_pull_parser_t *sp_pull, const char *rem, size_t rem_len, bjson_error_t *err) {
    size_t i = 0;
    while (i < rem_len) {
        /* Continue an already-open trailing comment if split across chunks */
        if (sp_pull->tok_mode == BJSON_PRIV_TOK_COMMENT) {
            char c = rem[i++];
            sp_pull->total_offset++;
            if (c == '\n') { sp_pull->line++; sp_pull->column = 1u; } else { sp_pull->column++; }
            if (sp_pull->tok_sub == 0u) {
                if (c == '/')      sp_pull->tok_sub = 1u;
                else if (c == '*') sp_pull->tok_sub = 2u;
                else {
                    bjson_priv_set_error(err, BJSON_ERR_TRAILING_DATA, sp_pull->total_offset - 1u,
                                 sp_pull->line, sp_pull->column - 1u, "trailing characters after JSON document");
                    return false;
                }
            } else if (sp_pull->tok_sub == 1u) {
                if (c == '\n') sp_pull->tok_mode = BJSON_PRIV_TOK_IDLE;
            } else if (sp_pull->tok_sub == 2u) {
                if (c == '*') sp_pull->tok_sub = 3u;
            } else {
                if (c == '/')      sp_pull->tok_mode = BJSON_PRIV_TOK_IDLE;
                else if (c != '*') sp_pull->tok_sub = 2u;
            }
            continue;
        }

        char c = rem[i++];
        sp_pull->total_offset++;
        if (c == '\n') { sp_pull->line++; sp_pull->column = 1u; } else { sp_pull->column++; }

        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        if (c == '/' && sp_pull->opts.allow_comments) {
            sp_pull->tok_mode = BJSON_PRIV_TOK_COMMENT;
            sp_pull->tok_sub  = 0u;
            continue;
        }
        bjson_priv_set_error(err, BJSON_ERR_TRAILING_DATA, sp_pull->total_offset - 1u,
                     sp_pull->line, sp_pull->column - 1u,
                     "unexpected trailing character '%c' after root JSON value",
                     isprint((unsigned char)c) ? c : '?');
        return false;
    }
    return true;
}

BJSON_API bool bjson_stream_parser_write(
    bjson_stream_parser_t *sp,
    const char            *data,
    size_t                 len,
    bjson_error_t         *err)
{
    bjson_error_clear(err);
    if (!sp || (len > 0 && !data)) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "invalid arguments to bjson_stream_parser_write");
        return false;
    }
    if (len == 0) return true;

    size_t consumed = 0;
    if (!sp->pull.doc_done) {
        consumed = bjson_stream_parser_write_some(sp, data, len, err);
        if (err && err->code != BJSON_ERR_NONE) return false;
    }
    if (consumed < len) {
        return bj_skip_trailing_ws(&sp->pull, data + consumed, len - consumed, err);
    }
    return true;
}

BJSON_API bool bjson_stream_parser_finish(bjson_stream_parser_t *sp, bjson_error_t *err) {
    bjson_error_clear(err);
    if (!sp) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "null stream_parser");
        return false;
    }
    if (sp->pull.doc_done) {
        /* Reject unclosed trailing block comment after root value */
        if (sp->pull.tok_mode == BJSON_PRIV_TOK_COMMENT && sp->pull.tok_sub != 1u) {
            bjson_priv_set_error(err, BJSON_ERR_UNEXPECTED_EOF, sp->pull.total_offset,
                         sp->pull.line, sp->pull.column, "unterminated trailing comment");
            return false;
        }
        return true;
    }
    bjson_pull_feed(&sp->pull, "", 0);
    bjson_pull_set_eof(&sp->pull);
    return bj_sp_pump(sp, err) && sp->pull.doc_done;
}

BJSON_API bool bjson_stream_parser_done(const bjson_stream_parser_t *sp) {
    return sp && sp->pull.doc_done;
}

BJSON_API bool bjson_stream_parser_release(bjson_stream_parser_t *sp, bjson_value_t *out_val) {
    if (!sp || !out_val || !sp->pull.doc_done || !sp->has_root) return false;
    *out_val = sp->root;
    sp->has_root = false;
    bjson_value_init(&sp->root, sp->dom_alloc);
    bjson_stream_parser_reset(sp, NULL);
    return true;
}

/* -------------------------------------------------------------------------
 * One-Shot Convenience Parsers (`bjson_parse_n`, `bjson_parse`, `bjson_parse_file`)
 * ------------------------------------------------------------------------- */
BJSON_API bool bjson_parse_n(
    const char               *json,
    size_t                    len,
    const bjson_parse_opts_t *opts,
    bjson_alloc_t            *dom_alloc,
    bjson_value_t            *out_val,
    bjson_error_t            *err)
{
    bjson_error_clear(err);
    if (!out_val || (len > 0 && !json)) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "invalid arguments to bjson_parse_n");
        return false;
    }
    bjson_value_init(out_val, dom_alloc);

    bjson_stream_parser_t sp;
    /* Use default heap for temporary parser scratch so DOM monotonic arena holds purely DOM nodes! */
    if (!bjson_stream_parser_init(&sp, opts, dom_alloc, bjson_default_alloc())) {
        bjson_priv_set_error(err, BJSON_ERR_OOM, 0, 0, 0, "out of memory");
        return false;
    }
    bool ok = bjson_stream_parser_write(&sp, json ? json : "", len, err) &&
              bjson_stream_parser_finish(&sp, err) &&
              bjson_stream_parser_release(&sp, out_val);
    bjson_stream_parser_destroy(&sp);
    return ok;
}

BJSON_API bool bjson_parse(
    const char               *json_cstr,
    const bjson_parse_opts_t *opts,
    bjson_alloc_t            *dom_alloc,
    bjson_value_t            *out_val,
    bjson_error_t            *err)
{
    if (!json_cstr) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "null JSON string");
        return false;
    }
    return bjson_parse_n(json_cstr, strlen(json_cstr), opts, dom_alloc, out_val, err);
}

BJSON_API bool bjson_parse_file(
    const char               *filepath,
    const bjson_parse_opts_t *opts,
    bjson_alloc_t            *dom_alloc,
    bjson_value_t            *out_val,
    bjson_error_t            *err)
{
    bjson_error_clear(err);
    if (!filepath || !out_val) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "invalid arguments to bjson_parse_file");
        return false;
    }
    bjson_value_init(out_val, dom_alloc);

    FILE *fp = fopen(filepath, "rb");
    if (!fp) {
        bjson_priv_set_error(err, BJSON_ERR_IO, 0, 0, 0, "cannot open '%s': %s", filepath, strerror(errno));
        return false;
    }

    bjson_stream_parser_t sp;
    if (!bjson_stream_parser_init(&sp, opts, dom_alloc, bjson_default_alloc())) {
        fclose(fp);
        bjson_priv_set_error(err, BJSON_ERR_OOM, 0, 0, 0, "out of memory");
        return false;
    }

    char chunk[4096];
    bool ok = true;
    for (;;) {
        size_t n = fread(chunk, 1u, sizeof(chunk), fp);
        if (n > 0) {
            if (!bjson_stream_parser_write(&sp, chunk, n, err)) {
                ok = false;
                break;
            }
        }
        if (n < sizeof(chunk)) {
            if (ferror(fp)) {
                bjson_priv_set_error(err, BJSON_ERR_IO, sp.pull.total_offset, sp.pull.line, sp.pull.column,
                             "error reading '%s'", filepath);
                ok = false;
            }
            break;
        }
    }
    fclose(fp);

    if (ok) {
        ok = bjson_stream_parser_finish(&sp, err) &&
             bjson_stream_parser_release(&sp, out_val);
    }
    bjson_stream_parser_destroy(&sp);
    return ok;
}
