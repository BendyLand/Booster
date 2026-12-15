/*
 * bregex_compile.c - Regular expression parser, state-machine creator & optimizer
 *
 * Mirrors Boost.Regex:
 *   - basic_regex_parser (Perl/ECMAScript, POSIX ERE/BRE, awk, grep, egrep, literal)
 *   - basic_regex_creator (arena state emission, literal coalescing, jump shortcutting,
 *                          fixed-length lookbehind validation, 256-bit startmap)
 */

#include "bregex_internal.h"

/* -------------------------------------------------------------------------
 * Error Strings
 * ------------------------------------------------------------------------- */
BREGEX_API const char *bregex_error_string(bregex_error_t err) {
    switch (err) {
        case BREGEX_OK:             return "No error";
        case BREGEX_ERR_COLLATE:    return "Invalid collating element";
        case BREGEX_ERR_CTYPE:      return "Invalid character class name";
        case BREGEX_ERR_ESCAPE:     return "Invalid or trailing escape sequence";
        case BREGEX_ERR_BACKREF:    return "Invalid backreference";
        case BREGEX_ERR_BRACK:      return "Mismatched '[' or ']'";
        case BREGEX_ERR_PAREN:      return "Mismatched '(' or ')'";
        case BREGEX_ERR_BRACE:      return "Mismatched '{' or '}'";
        case BREGEX_ERR_BADBRACE:   return "Invalid content in '{...}'";
        case BREGEX_ERR_RANGE:      return "Invalid character range in '[...]'";
        case BREGEX_ERR_SPACE:      return "Out of memory";
        case BREGEX_ERR_BADREPEAT:  return "Quantifier not preceded by repeatable expression";
        case BREGEX_ERR_COMPLEXITY: return "Regular expression match complexity exceeded";
        case BREGEX_ERR_STACK:      return "Regular expression VM stack exhausted";
        case BREGEX_ERR_BAD_PATTERN:return "Invalid regular expression pattern";
        default:                    return "Unknown regular expression error";
    }
}

/* -------------------------------------------------------------------------
 * Arena Allocation Helpers (basic_regex_creator)
 * ------------------------------------------------------------------------- */
typedef struct br_frag {
    uint32_t start;
    uint32_t tail;
} br_frag_t;

typedef struct br_backref_fixup {
    uint32_t state_idx;
    char    *name;
    size_t   name_len;
    size_t   err_offset;
    bool     is_cond;
} br_backref_fixup_t;

typedef struct br_parser {
    bregex_t           *re;
    const char         *pat;
    size_t              len;
    size_t              pos;
    uint32_t            mods;
    bool                in_quote; /* Active \Q...\E */
    int                 paren_depth;
    bregex_error_t      err;
    size_t              err_offset;

    br_backref_fixup_t *fixups;
    size_t              num_fixups;
    size_t              cap_fixups;

    uint32_t           *group_fixup_states;
    size_t             *group_fixup_offsets;
    size_t              num_group_fixups;
    size_t              cap_group_fixups;
} br_parser_t;

static void br_set_error(br_parser_t *p, bregex_error_t err, size_t offset) {
    if (p->err == BREGEX_OK) {
        p->err = err;
        p->err_offset = offset;
    }
}

static uint32_t br_emit_state(br_parser_t *p, bregex_state_type_t type) {
    bregex_t *re = p->re;
    if (p->err != BREGEX_OK) return 0;
    if (re->num_states == re->cap_states) {
        uint32_t new_cap = re->cap_states ? re->cap_states * 2u : 64u;
        bregex_state_t *ns = (bregex_state_t *)realloc(re->states, (size_t)new_cap * sizeof(bregex_state_t));
        if (!ns) {
            br_set_error(p, BREGEX_ERR_SPACE, p->pos);
            return 0;
        }
        re->states = ns;
        re->cap_states = new_cap;
    }
    uint32_t idx = re->num_states++;
    memset(&re->states[idx], 0, sizeof(bregex_state_t));
    re->states[idx].type = type;
    re->states[idx].next = BREGEX_PRIV_NO_STATE;
    re->states[idx].mods = p->mods;
    return idx;
}

static uint32_t br_add_literal_bytes(br_parser_t *p, const char *bytes, uint32_t count) {
    bregex_t *re = p->re;
    if (p->err != BREGEX_OK) return 0;
    if (re->lit_len + count > re->lit_cap) {
        uint32_t new_cap = re->lit_cap ? re->lit_cap * 2u : 64u;
        while (new_cap < re->lit_len + count) new_cap *= 2u;
        char *nl = (char *)realloc(re->lit_pool, new_cap);
        if (!nl) {
            br_set_error(p, BREGEX_ERR_SPACE, p->pos);
            return 0;
        }
        re->lit_pool = nl;
        re->lit_cap = new_cap;
    }
    uint32_t off = re->lit_len;
    memcpy(re->lit_pool + off, bytes, count);
    re->lit_len += count;
    return off;
}

static uint32_t br_add_set(br_parser_t *p, const uint8_t bits[32]) {
    bregex_t *re = p->re;
    if (p->err != BREGEX_OK) return 0;
    if (re->num_sets == re->cap_sets) {
        uint32_t new_cap = re->cap_sets ? re->cap_sets * 2u : 8u;
        uint8_t (*ns)[32] = (uint8_t (*)[32])realloc(re->sets, (size_t)new_cap * 32u);
        if (!ns) {
            br_set_error(p, BREGEX_ERR_SPACE, p->pos);
            return 0;
        }
        re->sets = ns;
        re->cap_sets = new_cap;
    }
    uint32_t idx = re->num_sets++;
    memcpy(re->sets[idx], bits, 32u);
    return idx;
}

static bool br_register_named_group(br_parser_t *p, const char *name, size_t name_len, uint32_t gid, size_t err_off) {
    bregex_t *re = p->re;
    if (name_len == 0) {
        br_set_error(p, BREGEX_ERR_BAD_PATTERN, err_off);
        return false;
    }
    if (re->num_named == re->cap_named) {
        size_t new_cap = re->cap_named ? re->cap_named * 2u : 4u;
        bregex_named_group_t *ng = (bregex_named_group_t *)realloc(
            re->named_groups, new_cap * sizeof(bregex_named_group_t));
        if (!ng) {
            br_set_error(p, BREGEX_ERR_SPACE, err_off);
            return false;
        }
        re->named_groups = ng;
        re->cap_named = new_cap;
    }
    char *copy = (char *)malloc(name_len + 1u);
    if (!copy) {
        br_set_error(p, BREGEX_ERR_SPACE, err_off);
        return false;
    }
    memcpy(copy, name, name_len);
    copy[name_len] = '\0';
    re->named_groups[re->num_named].name = copy;
    re->named_groups[re->num_named].name_len = name_len;
    re->named_groups[re->num_named].group_id = gid;
    re->num_named++;
    return true;
}

static void br_add_named_fixup(br_parser_t *p, uint32_t state_idx, const char *name, size_t name_len, bool is_cond, size_t err_off) {
    if (p->err != BREGEX_OK) return;
    if (p->num_fixups == p->cap_fixups) {
        size_t new_cap = p->cap_fixups ? p->cap_fixups * 2u : 4u;
        br_backref_fixup_t *nf = (br_backref_fixup_t *)realloc(p->fixups, new_cap * sizeof(br_backref_fixup_t));
        if (!nf) {
            br_set_error(p, BREGEX_ERR_SPACE, err_off);
            return;
        }
        p->fixups = nf;
        p->cap_fixups = new_cap;
    }
    char *copy = (char *)malloc(name_len + 1u);
    if (!copy) {
        br_set_error(p, BREGEX_ERR_SPACE, err_off);
        return;
    }
    memcpy(copy, name, name_len);
    copy[name_len] = '\0';
    p->fixups[p->num_fixups].state_idx = state_idx;
    p->fixups[p->num_fixups].name = copy;
    p->fixups[p->num_fixups].name_len = name_len;
    p->fixups[p->num_fixups].err_offset = err_off;
    p->fixups[p->num_fixups].is_cond = is_cond;
    p->num_fixups++;
}

static void br_add_group_fixup(br_parser_t *p, uint32_t state_idx, size_t err_off) {
    if (p->err != BREGEX_OK) return;
    if (p->num_group_fixups == p->cap_group_fixups) {
        size_t new_cap = p->cap_group_fixups ? p->cap_group_fixups * 2u : 8u;
        uint32_t *ns = (uint32_t *)realloc(p->group_fixup_states, new_cap * sizeof(uint32_t));
        size_t *no = (size_t *)realloc(p->group_fixup_offsets, new_cap * sizeof(size_t));
        if (!ns || !no) {
            free(ns ? ns : p->group_fixup_states);
            free(no ? no : p->group_fixup_offsets);
            p->group_fixup_states = NULL;
            p->group_fixup_offsets = NULL;
            br_set_error(p, BREGEX_ERR_SPACE, err_off);
            return;
        }
        p->group_fixup_states = ns;
        p->group_fixup_offsets = no;
        p->cap_group_fixups = new_cap;
    }
    p->group_fixup_states[p->num_group_fixups] = state_idx;
    p->group_fixup_offsets[p->num_group_fixups] = err_off;
    p->num_group_fixups++;
}

static br_frag_t br_frag_single(uint32_t s) {
    br_frag_t f;
    f.start = s;
    f.tail = s;
    return f;
}

static br_frag_t br_frag_empty(br_parser_t *p) {
    return br_frag_single(br_emit_state(p, BR_STATE_JUMP));
}

static br_frag_t br_frag_literal_char(br_parser_t *p, char c) {
    uint32_t off = br_add_literal_bytes(p, &c, 1u);
    uint32_t s = br_emit_state(p, BR_STATE_LITERAL);
    if (p->err == BREGEX_OK) {
        p->re->states[s].u.lit.offset = off;
        p->re->states[s].u.lit.length = 1u;
    }
    return br_frag_single(s);
}

static br_frag_t br_frag_concat(br_parser_t *p, br_frag_t a, br_frag_t b) {
    if (p->err != BREGEX_OK) return a;
    p->re->states[a.tail].next = b.start;
    br_frag_t res;
    res.start = a.start;
    res.tail = b.tail;
    return res;
}

static br_frag_t br_frag_alt(br_parser_t *p, br_frag_t a, br_frag_t b) {
    uint32_t alt_s = br_emit_state(p, BR_STATE_ALT);
    uint32_t join_s = br_emit_state(p, BR_STATE_JUMP);
    if (p->err != BREGEX_OK) return a;
    p->re->states[alt_s].next = a.start;
    p->re->states[alt_s].u.alt.alt = b.start;
    p->re->states[a.tail].next = join_s;
    p->re->states[b.tail].next = join_s;
    br_frag_t res;
    res.start = alt_s;
    res.tail = join_s;
    return res;
}

/* -------------------------------------------------------------------------
 * Character Class & Escape Helpers
 * ------------------------------------------------------------------------- */
static void br_add_shorthand_to_set(uint8_t bits[32], char code) {
    uint8_t tmp[32];
    memset(tmp, 0, sizeof(tmp));
    bool invert = false;
    switch (code) {
        case 'd': case 'D':
            invert = (code == 'D');
            for (int c = '0'; c <= '9'; ++c) br_set_bit(tmp, (unsigned char)c);
            break;
        case 'w': case 'W':
            invert = (code == 'W');
            for (int c = 0; c < 256; ++c) {
                if (br_is_word_char((unsigned char)c)) br_set_bit(tmp, (unsigned char)c);
            }
            break;
        case 's': case 'S':
            invert = (code == 'S');
            br_set_bit(tmp, ' ');
            br_set_bit(tmp, '\t');
            br_set_bit(tmp, '\n');
            br_set_bit(tmp, '\r');
            br_set_bit(tmp, '\f');
            br_set_bit(tmp, '\v');
            break;
        case 'h': case 'H':
            invert = (code == 'H');
            br_set_bit(tmp, ' ');
            br_set_bit(tmp, '\t');
            break;
        case 'v': case 'V':
            invert = (code == 'V');
            br_set_bit(tmp, '\n');
            br_set_bit(tmp, '\v');
            br_set_bit(tmp, '\f');
            br_set_bit(tmp, '\r');
            break;
        default:
            break;
    }
    for (int i = 0; i < 32; ++i) {
        bits[i] = (uint8_t)(bits[i] | (invert ? (uint8_t)(~tmp[i]) : tmp[i]));
    }
}

static bool br_add_posix_class(uint8_t bits[32], const char *name, size_t nlen, bool icase, bool negate_class) {
    uint8_t tmp[32];
    memset(tmp, 0, sizeof(tmp));
    bool matched = true;
    for (int c = 0; c < 256; ++c) {
        unsigned char uc = (unsigned char)c;
        bool in = false;
        if (nlen == 5 && memcmp(name, "alnum", 5) == 0) in = isalnum(uc) != 0;
        else if (nlen == 5 && memcmp(name, "alpha", 5) == 0) in = isalpha(uc) != 0;
        else if (nlen == 5 && memcmp(name, "ascii", 5) == 0) in = (uc <= 0x7Fu);
        else if (nlen == 5 && memcmp(name, "blank", 5) == 0) in = (uc == ' ' || uc == '\t');
        else if (nlen == 5 && memcmp(name, "cntrl", 5) == 0) in = iscntrl(uc) != 0;
        else if (nlen == 5 && memcmp(name, "digit", 5) == 0) in = (uc >= '0' && uc <= '9');
        else if (nlen == 5 && memcmp(name, "graph", 5) == 0) in = isgraph(uc) != 0;
        else if (nlen == 5 && memcmp(name, "lower", 5) == 0) in = islower(uc) != 0 || (icase && isupper(uc));
        else if (nlen == 5 && memcmp(name, "print", 5) == 0) in = isprint(uc) != 0;
        else if (nlen == 5 && memcmp(name, "punct", 5) == 0) in = ispunct(uc) != 0;
        else if (nlen == 5 && memcmp(name, "space", 5) == 0) in = isspace(uc) != 0;
        else if (nlen == 5 && memcmp(name, "upper", 5) == 0) in = isupper(uc) != 0 || (icase && islower(uc));
        else if (nlen == 4 && memcmp(name, "word", 4) == 0)  in = br_is_word_char(uc);
        else if (nlen == 6 && memcmp(name, "xdigit", 6) == 0) in = isxdigit(uc) != 0;
        else if (nlen == 1 && name[0] == 'd') in = (uc >= '0' && uc <= '9');
        else if (nlen == 1 && name[0] == 'w') in = br_is_word_char(uc);
        else if (nlen == 1 && name[0] == 's') in = isspace(uc) != 0;
        else { matched = false; break; }
        if (in) br_set_bit(tmp, uc);
    }
    if (!matched) return false;
    for (int i = 0; i < 32; ++i) {
        bits[i] = (uint8_t)(bits[i] | (negate_class ? (uint8_t)(~tmp[i]) : tmp[i]));
    }
    return true;
}

static int br_hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

/* Parses character escape after '\' when known to represent a single byte.
 * Returns true if parsed into *out_ch, false on error. */
static bool br_parse_char_escape(br_parser_t *p, bool in_charset, unsigned char *out_ch) {
    size_t esc_off = p->pos - 1u;
    if (p->pos >= p->len) {
        br_set_error(p, BREGEX_ERR_ESCAPE, esc_off);
        return false;
    }
    char c = p->pat[p->pos++];
    switch (c) {
        case 'a': *out_ch = '\a'; return true;
        case 'e': *out_ch = 0x1Bu; return true;
        case 'f': *out_ch = '\f'; return true;
        case 'n': *out_ch = '\n'; return true;
        case 'r': *out_ch = '\r'; return true;
        case 't': *out_ch = '\t'; return true;
        case 'b':
            if (in_charset || p->re->grammar == BREGEX_AWK) {
                *out_ch = '\b';
                return true;
            }
            break;
        case 'c':
            if (p->pos >= p->len) {
                br_set_error(p, BREGEX_ERR_ESCAPE, esc_off);
                return false;
            }
            *out_ch = (unsigned char)(br_ascii_toupper((unsigned char)p->pat[p->pos++]) ^ 0x40u);
            return true;
        case 'x': {
            if (p->pos < p->len && p->pat[p->pos] == '{') {
                p->pos++;
                unsigned int val = 0;
                size_t digits = 0;
                while (p->pos < p->len && p->pat[p->pos] != '}') {
                    int hv = br_hex_val(p->pat[p->pos]);
                    if (hv < 0) {
                        br_set_error(p, BREGEX_ERR_ESCAPE, esc_off);
                        return false;
                    }
                    val = (val << 4u) | (unsigned int)hv;
                    digits++;
                    p->pos++;
                }
                if (digits == 0 || p->pos >= p->len || p->pat[p->pos] != '}' || val > 0xFFu) {
                    br_set_error(p, BREGEX_ERR_ESCAPE, esc_off);
                    return false;
                }
                p->pos++;
                *out_ch = (unsigned char)val;
                return true;
            }
            if (p->pos < p->len && br_hex_val(p->pat[p->pos]) >= 0) {
                unsigned int val = (unsigned int)br_hex_val(p->pat[p->pos++]);
                if (p->pos < p->len && br_hex_val(p->pat[p->pos]) >= 0) {
                    val = (val << 4u) | (unsigned int)br_hex_val(p->pat[p->pos++]);
                }
                *out_ch = (unsigned char)val;
                return true;
            }
            br_set_error(p, BREGEX_ERR_ESCAPE, esc_off);
            return false;
        }
        case 'o': {
            if (p->pos < p->len && p->pat[p->pos] == '{') {
                p->pos++;
                unsigned int val = 0;
                size_t digits = 0;
                while (p->pos < p->len && p->pat[p->pos] != '}') {
                    char oc = p->pat[p->pos];
                    if (oc < '0' || oc > '7') {
                        br_set_error(p, BREGEX_ERR_ESCAPE, esc_off);
                        return false;
                    }
                    val = (val << 3u) | (unsigned int)(oc - '0');
                    digits++;
                    p->pos++;
                }
                if (digits == 0 || p->pos >= p->len || p->pat[p->pos] != '}' || val > 0xFFu) {
                    br_set_error(p, BREGEX_ERR_ESCAPE, esc_off);
                    return false;
                }
                p->pos++;
                *out_ch = (unsigned char)val;
                return true;
            }
            break;
        }
        case '0': case '1': case '2': case '3':
        case '4': case '5': case '6': case '7': {
            unsigned int val = (unsigned int)(c - '0');
            for (int k = 0; k < 2 && p->pos < p->len; ++k) {
                char oc = p->pat[p->pos];
                if (oc < '0' || oc > '7') break;
                if (((val << 3u) | (unsigned int)(oc - '0')) > 0xFFu) break;
                val = (val << 3u) | (unsigned int)(oc - '0');
                p->pos++;
            }
            *out_ch = (unsigned char)val;
            return true;
        }
        default:
            break;
    }

    /* Escaped punctuation/symbols match themselves; unknown alpha escape in Perl/ERE */
    if (isalnum((unsigned char)c)) {
        if (c == 'v' && p->re->grammar == BREGEX_AWK) {
            *out_ch = '\v';
            return true;
        }
        br_set_error(p, BREGEX_ERR_ESCAPE, esc_off);
        return false;
    }
    *out_ch = (unsigned char)c;
    return true;
}

/* Parses '[...]' starting right after opening '[' */
static br_frag_t br_parse_bracket(br_parser_t *p) {
    size_t open_off = p->pos - 1u;

    /* Check special standalone [[:<:]] and [[:>:]] word boundary assertions */
    if (p->pos + 6u <= p->len && memcmp(p->pat + p->pos, "[:<:]]", 6) == 0) {
        p->pos += 6u;
        return br_frag_single(br_emit_state(p, BR_STATE_WORD_START));
    }
    if (p->pos + 6u <= p->len && memcmp(p->pat + p->pos, "[:>:]]", 6) == 0) {
        p->pos += 6u;
        return br_frag_single(br_emit_state(p, BR_STATE_WORD_END));
    }

    bool negate = false;
    if (p->pos < p->len && p->pat[p->pos] == '^') {
        negate = true;
        p->pos++;
    }

    uint8_t bits[32];
    memset(bits, 0, sizeof(bits));
    bool icase = (p->mods & BREGEX_PRIV_MOD_ICASE) != 0;
    bool allow_escapes = (p->re->grammar == BREGEX_PERL || p->re->grammar == BREGEX_AWK);

    bool first_item = true;
    bool have_prev_char = false;
    unsigned char prev_char = 0;
    bool in_range = false;
    bool closed = false;
    bool quote_in_set = false;

    while (p->pos < p->len) {
        char c = p->pat[p->pos];

        if (quote_in_set) {
            if (c == '\\' && p->pos + 1u < p->len && p->pat[p->pos + 1u] == 'E') {
                p->pos += 2u;
                quote_in_set = false;
                continue;
            }
            p->pos++;
            unsigned char uc = (unsigned char)c;
            if (in_range) {
                if (prev_char > uc) {
                    br_set_error(p, BREGEX_ERR_RANGE, p->pos - 1u);
                    return br_frag_single(0);
                }
                for (int ch = prev_char; ch <= (int)uc; ++ch) {
                    br_set_bit_icase(bits, (unsigned char)ch, icase);
                }
                in_range = false;
                have_prev_char = false;
            } else {
                br_set_bit_icase(bits, uc, icase);
                prev_char = uc;
                have_prev_char = true;
            }
            first_item = false;
            continue;
        }

        if (c == ']' && !first_item) {
            p->pos++;
            if (in_range) {
                br_set_bit_icase(bits, '-', icase);
            }
            closed = true;
            break;
        }

        /* POSIX [[:class:]], [[.col.]], [[=eq=]] */
        if (c == '[' && p->pos + 1u < p->len &&
            (p->pat[p->pos + 1u] == ':' || p->pat[p->pos + 1u] == '.' || p->pat[p->pos + 1u] == '=')) {
            char kind = p->pat[p->pos + 1u];
            size_t start_name = p->pos + 2u;
            size_t scan = start_name;
            while (scan + 1u < p->len && !(p->pat[scan] == kind && p->pat[scan + 1u] == ']')) {
                scan++;
            }
            if (scan + 1u >= p->len) {
                br_set_error(p, BREGEX_ERR_BRACK, open_off);
                return br_frag_single(0);
            }
            size_t nlen = scan - start_name;
            const char *name = p->pat + start_name;
            p->pos = scan + 2u;
            first_item = false;

            if (kind == ':') {
                if (in_range) {
                    br_set_error(p, BREGEX_ERR_RANGE, start_name);
                    return br_frag_single(0);
                }
                bool neg_cls = false;
                if (nlen > 0 && name[0] == '^') {
                    neg_cls = true;
                    name++;
                    nlen--;
                }
                if (!br_add_posix_class(bits, name, nlen, icase, neg_cls)) {
                    br_set_error(p, BREGEX_ERR_CTYPE, start_name);
                    return br_frag_single(0);
                }
                have_prev_char = false;
                continue;
            } else {
                /* Collating element [[.x.]] or equivalence [[=x=]]: support 1-byte ASCII */
                if (nlen != 1u) {
                    br_set_error(p, BREGEX_ERR_COLLATE, start_name);
                    return br_frag_single(0);
                }
                unsigned char uc = (unsigned char)name[0];
                if (in_range) {
                    if (prev_char > uc) {
                        br_set_error(p, BREGEX_ERR_RANGE, start_name);
                        return br_frag_single(0);
                    }
                    for (int ch = prev_char; ch <= (int)uc; ++ch) {
                        br_set_bit_icase(bits, (unsigned char)ch, icase);
                    }
                    in_range = false;
                    have_prev_char = false;
                } else {
                    br_set_bit_icase(bits, uc, icase);
                    prev_char = uc;
                    have_prev_char = true;
                }
                continue;
            }
        }

        if (c == '-' && have_prev_char && !in_range && p->pos + 1u < p->len && p->pat[p->pos + 1u] != ']') {
            in_range = true;
            p->pos++;
            first_item = false;
            continue;
        }

        unsigned char uc = (unsigned char)c;
        p->pos++;
        first_item = false;

        if (c == '\\' && allow_escapes) {
            if (p->pos >= p->len) {
                br_set_error(p, BREGEX_ERR_ESCAPE, p->pos - 1u);
                return br_frag_single(0);
            }
            char ec = p->pat[p->pos];
            if (ec == 'Q') {
                p->pos++;
                quote_in_set = true;
                continue;
            }
            if (ec == 'E') {
                p->pos++;
                continue;
            }
            if (p->re->grammar == BREGEX_PERL &&
                (ec == 'd' || ec == 'D' || ec == 'w' || ec == 'W' ||
                 ec == 's' || ec == 'S' || ec == 'h' || ec == 'H' ||
                 ec == 'v' || ec == 'V')) {
                p->pos++;
                if (in_range) {
                    br_set_error(p, BREGEX_ERR_RANGE, p->pos - 2u);
                    return br_frag_single(0);
                }
                br_add_shorthand_to_set(bits, ec);
                have_prev_char = false;
                continue;
            }
            if (!br_parse_char_escape(p, true, &uc)) {
                return br_frag_single(0);
            }
        }

        if (in_range) {
            if (prev_char > uc) {
                br_set_error(p, BREGEX_ERR_RANGE, p->pos - 1u);
                return br_frag_single(0);
            }
            for (int ch = prev_char; ch <= (int)uc; ++ch) {
                br_set_bit_icase(bits, (unsigned char)ch, icase);
            }
            in_range = false;
            have_prev_char = false;
        } else {
            br_set_bit_icase(bits, uc, icase);
            prev_char = uc;
            have_prev_char = true;
        }
    }

    if (!closed) {
        br_set_error(p, BREGEX_ERR_BRACK, open_off);
        return br_frag_single(0);
    }

    if (negate) {
        for (int i = 0; i < 32; ++i) bits[i] = (uint8_t)(~bits[i]);
    }

    uint32_t set_idx = br_add_set(p, bits);
    uint32_t s = br_emit_state(p, BR_STATE_SET);
    if (p->err == BREGEX_OK) {
        p->re->states[s].u.set.set_idx = set_idx;
    }
    return br_frag_single(s);
}

/* -------------------------------------------------------------------------
 * Fixed-Length Analyzer for Lookbehind Assertions
 * ------------------------------------------------------------------------- */
static bool br_compute_fixed_length(
    const bregex_t *re,
    uint32_t        state,
    uint32_t        stop_state,
    uint32_t       *out_len,
    int             depth)
{
    if (depth > 128) return false;
    uint32_t total = 0;
    uint32_t steps = 0;
    while (state != stop_state && state != BREGEX_PRIV_NO_STATE) {
        if (++steps > re->num_states + 4u) return false;
        const bregex_state_t *s = &re->states[state];
        switch (s->type) {
            case BR_STATE_LITERAL:
                total += s->u.lit.length;
                state = s->next;
                break;
            case BR_STATE_WILD:
            case BR_STATE_SET:
                total += 1u;
                state = s->next;
                break;
            case BR_STATE_JUMP:
            case BR_STATE_ENDMARK:
            case BR_STATE_START_LINE:
            case BR_STATE_END_LINE:
            case BR_STATE_BUFFER_START:
            case BR_STATE_BUFFER_END:
            case BR_STATE_SOFT_BUFFER_END:
            case BR_STATE_WORD_BOUNDARY:
            case BR_STATE_WITHIN_WORD:
            case BR_STATE_WORD_START:
            case BR_STATE_WORD_END:
            case BR_STATE_RESTART_CONTINUE:
            case BR_STATE_KEEP:
                state = s->next;
                break;
            case BR_STATE_STARTMARK:
                if (s->u.mark.group_id == BREGEX_PRIV_MARK_POS_LOOKAHEAD ||
                    s->u.mark.group_id == BREGEX_PRIV_MARK_NEG_LOOKAHEAD ||
                    s->u.mark.group_id == BREGEX_PRIV_MARK_POS_LOOKBEHIND ||
                    s->u.mark.group_id == BREGEX_PRIV_MARK_NEG_LOOKBEHIND) {
                    state = re->states[s->u.mark.end_state].next;
                } else {
                    state = s->next;
                }
                break;
            case BR_STATE_ALT: {
                uint32_t l1 = 0, l2 = 0;
                if (!br_compute_fixed_length(re, s->next, stop_state, &l1, depth + 1)) return false;
                if (!br_compute_fixed_length(re, s->u.alt.alt, stop_state, &l2, depth + 1)) return false;
                if (l1 != l2) return false;
                *out_len = total + l1;
                return true;
            }
            case BR_STATE_REP: {
                if (s->u.rep.min != s->u.rep.max || s->u.rep.max == BREGEX_PRIV_REP_INF) return false;
                /* Find loop end state */
                uint32_t body_len = 0;
                if (!br_compute_fixed_length(re, s->u.rep.body_start, BREGEX_PRIV_NO_STATE, &body_len, depth + 1)) {
                    return false;
                }
                total += s->u.rep.min * body_len;
                state = s->u.rep.exit_state;
                break;
            }
            case BR_STATE_REP_LOOP:
                /* End of a quantified body when stop_state == BREGEX_PRIV_NO_STATE */
                if (stop_state == BREGEX_PRIV_NO_STATE) {
                    *out_len = total;
                    return true;
                }
                return false;
            default:
                return false;
        }
    }
    *out_len = total;
    return true;
}

/* -------------------------------------------------------------------------
 * Recursive-Descent Grammar Parser (Perl, ERE, BRE, AWK, GREP, EGREP)
 * ------------------------------------------------------------------------- */
static br_frag_t br_parse_alternation(br_parser_t *p, bool in_paren, bool branch_reset, size_t reset_base_mark);
static br_frag_t br_parse_concat(br_parser_t *p, bool in_paren, bool stop_on_pipe_only);

static void br_skip_free_spacing(br_parser_t *p) {
    if (p->in_quote || !(p->mods & BREGEX_PRIV_MOD_X) || p->re->grammar != BREGEX_PERL) return;
    while (p->pos < p->len) {
        char c = p->pat[p->pos];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v') {
            p->pos++;
        } else if (c == '#') {
            p->pos++;
            while (p->pos < p->len && p->pat[p->pos] != '\n') p->pos++;
        } else {
            break;
        }
    }
}

static bool br_at_branch_end(br_parser_t *p, bool in_paren) {
    br_skip_free_spacing(p);
    if (p->pos >= p->len) return true;
    if (p->in_quote) return false;

    char c = p->pat[p->pos];
    uint32_t g = p->re->grammar;

    if (g == BREGEX_BASIC || g == BREGEX_GREP) {
        if (g == BREGEX_GREP && !in_paren && c == '\n') return true;
        if (c == '\\' && p->pos + 1u < p->len) {
            char nc = p->pat[p->pos + 1u];
            if (nc == '|' || (in_paren && nc == ')')) return true;
        }
        return false;
    }

    if (c == '|') return true;
    if (in_paren && c == ')') return true;
    if (!in_paren && g == BREGEX_EGREP && c == '\n') return true;
    return false;
}

/* Parse inline modifier letters e.g. imsx-imsx; returns false on unknown letter */
static bool br_parse_inline_mods(br_parser_t *p, uint32_t *io_mods) {
    bool neg = false;
    uint32_t m = *io_mods;
    while (p->pos < p->len) {
        char c = p->pat[p->pos];
        if (c == ':' || c == ')') break;
        p->pos++;
        if (c == '-') {
            neg = true;
        } else if (c == 'i') {
            if (neg) m &= ~BREGEX_PRIV_MOD_ICASE; else m |= BREGEX_PRIV_MOD_ICASE;
        } else if (c == 'm') {
            /* In Boost, 'm' enables multiline => clears BREGEX_PRIV_MOD_NO_M */
            if (neg) m |= BREGEX_PRIV_MOD_NO_M; else m &= ~BREGEX_PRIV_MOD_NO_M;
        } else if (c == 's') {
            if (neg) m &= ~BREGEX_PRIV_MOD_S; else m |= BREGEX_PRIV_MOD_S;
        } else if (c == 'x') {
            if (neg) m &= ~BREGEX_PRIV_MOD_X; else m |= BREGEX_PRIV_MOD_X;
        } else {
            return false;
        }
    }
    *io_mods = m;
    return true;
}

/* Wraps fragment `body` in STARTMARK(gid) ... ENDMARK(gid) */
static br_frag_t br_wrap_mark(br_parser_t *p, int32_t gid, br_frag_t body) {
    uint32_t sm = br_emit_state(p, BR_STATE_STARTMARK);
    uint32_t em = br_emit_state(p, BR_STATE_ENDMARK);
    if (p->err != BREGEX_OK) return body;
    p->re->states[sm].u.mark.group_id = gid;
    p->re->states[sm].u.mark.end_state = em;
    p->re->states[em].u.mark.group_id = gid;
    p->re->states[em].u.mark.end_state = sm;
    p->re->states[sm].next = body.start;
    p->re->states[body.tail].next = em;
    br_frag_t res;
    res.start = sm;
    res.tail = em;
    return res;
}

/* Parse lookbehind (?<=...) or (?<!...) supporting top-level alternation of fixed-length branches */
static br_frag_t br_parse_lookbehind(br_parser_t *p, int32_t lb_mark_id, size_t open_off) {
    p->paren_depth++;
    bool have_any = false;
    br_frag_t combined = {0, 0};

    for (;;) {
        br_frag_t branch = br_parse_concat(p, true, true);
        if (p->err != BREGEX_OK) return branch;

        uint32_t blen = 0;
        if (!br_compute_fixed_length(p->re, branch.start, BREGEX_PRIV_NO_STATE, &blen, 0)) {
            br_set_error(p, BREGEX_ERR_BAD_PATTERN, open_off);
            return branch;
        }
        uint32_t bs = br_emit_state(p, BR_STATE_BACKSTEP);
        if (p->err != BREGEX_OK) return branch;
        p->re->states[bs].u.backstep.count = blen;
        p->re->states[bs].next = branch.start;

        br_frag_t stepped;
        stepped.start = bs;
        stepped.tail = branch.tail;

        if (!have_any) {
            combined = stepped;
            have_any = true;
        } else {
            combined = br_frag_alt(p, combined, stepped);
        }

        br_skip_free_spacing(p);
        if (p->pos < p->len && p->pat[p->pos] == '|') {
            p->pos++;
            continue;
        }
        break;
    }

    if (p->pos >= p->len || p->pat[p->pos] != ')') {
        br_set_error(p, BREGEX_ERR_PAREN, open_off);
        return combined;
    }
    p->pos++;
    p->paren_depth--;
    return br_wrap_mark(p, lb_mark_id, combined);
}

/* Parse (*VERB) backtracking control verbs */
static bool br_try_parse_verb(br_parser_t *p, size_t open_off, br_frag_t *out_frag) {
    /* Caller verified pat[pos-1] == '(' and pat[pos] == '*' */
    p->pos++; /* consume '*' */
    size_t name_start = p->pos;
    while (p->pos < p->len && p->pat[p->pos] != ')' && p->pat[p->pos] != ':') {
        p->pos++;
    }
    size_t name_len = p->pos - name_start;
    /* Optional (*VERB:arg) argument skipped */
    if (p->pos < p->len && p->pat[p->pos] == ':') {
        while (p->pos < p->len && p->pat[p->pos] != ')') p->pos++;
    }
    if (p->pos >= p->len || p->pat[p->pos] != ')') {
        br_set_error(p, BREGEX_ERR_PAREN, open_off);
        return true;
    }
    p->pos++; /* consume ')' */

    bregex_verb_type_t vt;
    const char *nm = p->pat + name_start;
    if ((name_len == 4 && memcmp(nm, "FAIL", 4) == 0) || (name_len == 1 && nm[0] == 'F')) {
        vt = BR_VERB_FAIL;
    } else if (name_len == 6 && memcmp(nm, "ACCEPT", 6) == 0) {
        vt = BR_VERB_ACCEPT;
    } else if (name_len == 5 && memcmp(nm, "PRUNE", 5) == 0) {
        vt = BR_VERB_PRUNE;
    } else if (name_len == 4 && memcmp(nm, "SKIP", 4) == 0) {
        vt = BR_VERB_SKIP;
    } else if (name_len == 6 && memcmp(nm, "COMMIT", 6) == 0) {
        vt = BR_VERB_COMMIT;
    } else if (name_len == 4 && memcmp(nm, "THEN", 4) == 0) {
        vt = BR_VERB_THEN;
    } else {
        br_set_error(p, BREGEX_ERR_BAD_PATTERN, open_off);
        return true;
    }

    uint32_t s = br_emit_state(p, BR_STATE_VERB);
    if (p->err == BREGEX_OK) {
        p->re->states[s].u.verb.verb = vt;
    }
    *out_frag = br_frag_single(s);
    return true;
}

/* Parse conditional expression (?(condition)yes|no) starting right after '(?(' */
static br_frag_t br_parse_conditional(br_parser_t *p, size_t open_off) {
    p->paren_depth++;

    /* Check if condition is a lookaround: (?=...), (?!...), (?<=...), (?<!...) */
    if (p->pos < p->len && p->pat[p->pos] == '?') {
        p->pos++;
        br_frag_t la_frag = {0, 0};
        if (p->pos < p->len && (p->pat[p->pos] == '=' || p->pat[p->pos] == '!')) {
            int32_t la_id = (p->pat[p->pos] == '=') ? BREGEX_PRIV_MARK_POS_LOOKAHEAD : BREGEX_PRIV_MARK_NEG_LOOKAHEAD;
            p->pos++;
            p->paren_depth++;
            uint32_t saved_mods = p->mods;
            br_frag_t body = br_parse_alternation(p, true, false, 0);
            p->mods = saved_mods;
            if (p->err != BREGEX_OK) return body;
            if (p->pos >= p->len || p->pat[p->pos] != ')') {
                br_set_error(p, BREGEX_ERR_PAREN, open_off);
                return body;
            }
            p->pos++;
            p->paren_depth--;
            la_frag = br_wrap_mark(p, la_id, body);
        } else if (p->pos + 1u < p->len && p->pat[p->pos] == '<' &&
                   (p->pat[p->pos + 1u] == '=' || p->pat[p->pos + 1u] == '!')) {
            int32_t lb_id = (p->pat[p->pos + 1u] == '=') ? BREGEX_PRIV_MARK_POS_LOOKBEHIND : BREGEX_PRIV_MARK_NEG_LOOKBEHIND;
            p->pos += 2u;
            uint32_t saved_mods = p->mods;
            la_frag = br_parse_lookbehind(p, lb_id, open_off);
            p->mods = saved_mods;
            if (p->err != BREGEX_OK) return la_frag;
        } else {
            br_set_error(p, BREGEX_ERR_BAD_PATTERN, open_off);
            return br_frag_single(0);
        }

        /* Parse yes-branch and optional |no-branch */
        br_frag_t yes_frag = br_parse_concat(p, true, true);
        if (p->err != BREGEX_OK) return yes_frag;
        br_frag_t no_frag;
        br_skip_free_spacing(p);
        if (p->pos < p->len && p->pat[p->pos] == '|') {
            p->pos++;
            no_frag = br_parse_concat(p, true, true);
            if (p->err != BREGEX_OK) return no_frag;
            br_skip_free_spacing(p);
            if (p->pos < p->len && p->pat[p->pos] == '|') {
                /* More than 2 branches in conditional is a syntax error in Boost/Perl */
                br_set_error(p, BREGEX_ERR_BAD_PATTERN, p->pos);
                return no_frag;
            }
        } else {
            no_frag = br_frag_empty(p);
        }

        if (p->pos >= p->len || p->pat[p->pos] != ')') {
            br_set_error(p, BREGEX_ERR_PAREN, open_off);
            return yes_frag;
        }
        p->pos++;
        p->paren_depth--;

        /* Strict if-else via atomic barrier:
         * STARTMARK(ATOMIC) -> ALT(LA -> ENDMARK_YES -> yes_frag, ENDMARK_NO -> no_frag) -> JOIN */
        uint32_t sm_atom = br_emit_state(p, BR_STATE_STARTMARK);
        uint32_t alt_s   = br_emit_state(p, BR_STATE_ALT);
        uint32_t em_yes  = br_emit_state(p, BR_STATE_ENDMARK);
        uint32_t em_no   = br_emit_state(p, BR_STATE_ENDMARK);
        uint32_t join_s  = br_emit_state(p, BR_STATE_JUMP);
        if (p->err != BREGEX_OK) return yes_frag;

        p->re->states[sm_atom].u.mark.group_id = BREGEX_PRIV_MARK_ATOMIC;
        p->re->states[sm_atom].u.mark.end_state = em_yes;
        p->re->states[sm_atom].next = alt_s;

        p->re->states[em_yes].u.mark.group_id = BREGEX_PRIV_MARK_ATOMIC;
        p->re->states[em_yes].u.mark.end_state = sm_atom;
        p->re->states[em_yes].next = yes_frag.start;

        p->re->states[em_no].u.mark.group_id = BREGEX_PRIV_MARK_ATOMIC;
        p->re->states[em_no].u.mark.end_state = sm_atom;
        p->re->states[em_no].next = no_frag.start;

        p->re->states[alt_s].next = la_frag.start;
        p->re->states[alt_s].u.alt.alt = em_no;
        p->re->states[la_frag.tail].next = em_yes;

        p->re->states[yes_frag.tail].next = join_s;
        p->re->states[no_frag.tail].next = join_s;

        br_frag_t res;
        res.start = sm_atom;
        res.tail = join_s;
        return res;
    }

    /* Group number or named group condition: (?(1)...), (?(-1)...), (?(name)...), (?(<name>)...) */
    size_t cond_off = p->pos;
    char close_delim = ')';
    if (p->pos < p->len && (p->pat[p->pos] == '<' || p->pat[p->pos] == '\'')) {
        close_delim = (p->pat[p->pos] == '<') ? '>' : '\'';
        p->pos++;
    }
    size_t id_start = p->pos;
    while (p->pos < p->len && p->pat[p->pos] != close_delim && p->pat[p->pos] != ')') {
        p->pos++;
    }
    size_t id_len = p->pos - id_start;
    if (id_len == 0 || p->pos >= p->len || p->pat[p->pos] != close_delim) {
        br_set_error(p, BREGEX_ERR_PAREN, cond_off);
        return br_frag_single(0);
    }
    p->pos++;
    if (close_delim != ')') {
        if (p->pos >= p->len || p->pat[p->pos] != ')') {
            br_set_error(p, BREGEX_ERR_PAREN, cond_off);
            return br_frag_single(0);
        }
        p->pos++;
    }

    /* Determine whether numeric or named */
    bool is_num = true;
    size_t d_start = 0;
    bool is_rel = false;
    bool is_plus = false;
    if (p->pat[id_start] == '-' || p->pat[id_start] == '+') {
        is_rel = (p->pat[id_start] == '-');
        is_plus = (p->pat[id_start] == '+');
        d_start = 1u;
        if (id_len == 1u) is_num = false;
    }
    for (size_t i = d_start; i < id_len; ++i) {
        if (p->pat[id_start + i] < '0' || p->pat[id_start + i] > '9') {
            is_num = false;
            break;
        }
    }

    uint32_t cond_s;
    if (is_num && close_delim == ')') {
        unsigned long val = 0;
        for (size_t i = d_start; i < id_len; ++i) {
            val = val * 10ul + (unsigned long)(p->pat[id_start + i] - '0');
            if (val > 65535ul) break;
        }
        long target_gid = (long)val;
        if (is_rel) {
            target_gid = (long)p->re->mark_count + 1l - (long)val;
        } else if (is_plus) {
            target_gid = (long)p->re->mark_count + (long)val;
        }
        if (target_gid <= 0) {
            br_set_error(p, BREGEX_ERR_BACKREF, cond_off);
            return br_frag_single(0);
        }
        cond_s = br_emit_state(p, BR_STATE_COND_GROUP);
        if (p->err == BREGEX_OK) {
            p->re->states[cond_s].u.cond.group_id = (uint32_t)target_gid;
            br_add_group_fixup(p, cond_s, cond_off);
        }
    } else {
        cond_s = br_emit_state(p, BR_STATE_COND_NAMED);
        br_add_named_fixup(p, cond_s, p->pat + id_start, id_len, true, cond_off);
    }

    br_frag_t yes_frag = br_parse_concat(p, true, true);
    if (p->err != BREGEX_OK) return yes_frag;
    br_frag_t no_frag;
    br_skip_free_spacing(p);
    if (p->pos < p->len && p->pat[p->pos] == '|') {
        p->pos++;
        no_frag = br_parse_concat(p, true, true);
        if (p->err != BREGEX_OK) return no_frag;
        br_skip_free_spacing(p);
        if (p->pos < p->len && p->pat[p->pos] == '|') {
            br_set_error(p, BREGEX_ERR_BAD_PATTERN, p->pos);
            return no_frag;
        }
    } else {
        no_frag = br_frag_empty(p);
    }

    if (p->pos >= p->len || p->pat[p->pos] != ')') {
        br_set_error(p, BREGEX_ERR_PAREN, open_off);
        return yes_frag;
    }
    p->pos++;
    p->paren_depth--;

    uint32_t join_s = br_emit_state(p, BR_STATE_JUMP);
    if (p->err == BREGEX_OK) {
        p->re->states[cond_s].next = yes_frag.start;
        if (p->re->states[cond_s].type == BR_STATE_COND_GROUP) {
            p->re->states[cond_s].u.cond.no_state = no_frag.start;
        } else {
            p->re->states[cond_s].u.cond_named.no_state = no_frag.start;
        }
        p->re->states[yes_frag.tail].next = join_s;
        p->re->states[no_frag.tail].next = join_s;
    }
    br_frag_t res;
    res.start = cond_s;
    res.tail = join_s;
    return res;
}

/* Parse parenthesized group right after '(' (or '\(' in BRE) */
static bool br_parse_group(br_parser_t *p, size_t open_off, br_frag_t *out_frag) {
    bool is_perl = (p->re->grammar == BREGEX_PERL);
    bool is_bre  = (p->re->grammar == BREGEX_BASIC || p->re->grammar == BREGEX_GREP);

    if (is_perl && p->pos < p->len && p->pat[p->pos] == '*') {
        return br_try_parse_verb(p, open_off, out_frag);
    }

    if (is_perl && p->pos < p->len && p->pat[p->pos] == '?') {
        p->pos++;
        if (p->pos >= p->len) {
            br_set_error(p, BREGEX_ERR_PAREN, open_off);
            return true;
        }
        char kind = p->pat[p->pos];

        /* (?#comment) - does NOT produce a quantifiable atom; caller loops */
        if (kind == '#') {
            p->pos++;
            while (p->pos < p->len && p->pat[p->pos] != ')') p->pos++;
            if (p->pos >= p->len) {
                br_set_error(p, BREGEX_ERR_PAREN, open_off);
                return true;
            }
            p->pos++;
            return false; /* Signal comment skipped */
        }

        /* (?:...) non-capturing */
        if (kind == ':') {
            p->pos++;
            p->paren_depth++;
            uint32_t saved_mods = p->mods;
            br_frag_t body = br_parse_alternation(p, true, false, 0);
            p->mods = saved_mods;
            if (p->err != BREGEX_OK) { *out_frag = body; return true; }
            if (p->pos >= p->len || p->pat[p->pos] != ')') {
                br_set_error(p, BREGEX_ERR_PAREN, open_off);
                *out_frag = body;
                return true;
            }
            p->pos++;
            p->paren_depth--;
            *out_frag = br_wrap_mark(p, BREGEX_PRIV_MARK_NONCAP, body);
            return true;
        }

        /* (?|...) branch reset group */
        if (kind == '|') {
            p->pos++;
            p->paren_depth++;
            uint32_t saved_mods = p->mods;
            br_frag_t body = br_parse_alternation(p, true, true, p->re->mark_count);
            p->mods = saved_mods;
            if (p->err != BREGEX_OK) { *out_frag = body; return true; }
            if (p->pos >= p->len || p->pat[p->pos] != ')') {
                br_set_error(p, BREGEX_ERR_PAREN, open_off);
                *out_frag = body;
                return true;
            }
            p->pos++;
            p->paren_depth--;
            *out_frag = br_wrap_mark(p, BREGEX_PRIV_MARK_NONCAP, body);
            return true;
        }

        /* (?=...), (?!...), (?>...) */
        if (kind == '=' || kind == '!' || kind == '>') {
            p->pos++;
            int32_t mid = (kind == '=') ? BREGEX_PRIV_MARK_POS_LOOKAHEAD :
                          (kind == '!') ? BREGEX_PRIV_MARK_NEG_LOOKAHEAD : BREGEX_PRIV_MARK_ATOMIC;
            p->paren_depth++;
            uint32_t saved_mods = p->mods;
            br_frag_t body = br_parse_alternation(p, true, false, 0);
            p->mods = saved_mods;
            if (p->err != BREGEX_OK) { *out_frag = body; return true; }
            if (p->pos >= p->len || p->pat[p->pos] != ')') {
                br_set_error(p, BREGEX_ERR_PAREN, open_off);
                *out_frag = body;
                return true;
            }
            p->pos++;
            p->paren_depth--;
            *out_frag = br_wrap_mark(p, mid, body);
            return true;
        }

        /* (?<=...), (?<!...), or (?<name>...) */
        if (kind == '<') {
            p->pos++;
            if (p->pos < p->len && (p->pat[p->pos] == '=' || p->pat[p->pos] == '!')) {
                int32_t lb_id = (p->pat[p->pos] == '=') ? BREGEX_PRIV_MARK_POS_LOOKBEHIND : BREGEX_PRIV_MARK_NEG_LOOKBEHIND;
                p->pos++;
                uint32_t saved_mods = p->mods;
                *out_frag = br_parse_lookbehind(p, lb_id, open_off);
                p->mods = saved_mods;
                return true;
            }
            /* Named group (?<name>...) */
            size_t nstart = p->pos;
            while (p->pos < p->len && p->pat[p->pos] != '>') p->pos++;
            if (p->pos >= p->len || p->pos == nstart) {
                br_set_error(p, BREGEX_ERR_BAD_PATTERN, open_off);
                return true;
            }
            size_t nlen = p->pos - nstart;
            p->pos++; /* consume '>' */
            uint32_t gid = (uint32_t)(++p->re->mark_count);
            if (!br_register_named_group(p, p->pat + nstart, nlen, gid, nstart)) return true;
            p->paren_depth++;
            uint32_t saved_mods = p->mods;
            br_frag_t body = br_parse_alternation(p, true, false, 0);
            p->mods = saved_mods;
            if (p->err != BREGEX_OK) { *out_frag = body; return true; }
            if (p->pos >= p->len || p->pat[p->pos] != ')') {
                br_set_error(p, BREGEX_ERR_PAREN, open_off);
                *out_frag = body;
                return true;
            }
            p->pos++;
            p->paren_depth--;
            *out_frag = br_wrap_mark(p, (int32_t)gid, body);
            return true;
        }

        /* (?'name'...) */
        if (kind == '\'') {
            p->pos++;
            size_t nstart = p->pos;
            while (p->pos < p->len && p->pat[p->pos] != '\'') p->pos++;
            if (p->pos >= p->len || p->pos == nstart) {
                br_set_error(p, BREGEX_ERR_BAD_PATTERN, open_off);
                return true;
            }
            size_t nlen = p->pos - nstart;
            p->pos++; /* consume '\'' */
            uint32_t gid = (uint32_t)(++p->re->mark_count);
            if (!br_register_named_group(p, p->pat + nstart, nlen, gid, nstart)) return true;
            p->paren_depth++;
            uint32_t saved_mods = p->mods;
            br_frag_t body = br_parse_alternation(p, true, false, 0);
            p->mods = saved_mods;
            if (p->err != BREGEX_OK) { *out_frag = body; return true; }
            if (p->pos >= p->len || p->pat[p->pos] != ')') {
                br_set_error(p, BREGEX_ERR_PAREN, open_off);
                *out_frag = body;
                return true;
            }
            p->pos++;
            p->paren_depth--;
            *out_frag = br_wrap_mark(p, (int32_t)gid, body);
            return true;
        }

        /* (?P<name>...) or (?P=name) Python/PCRE syntax supported in Boost */
        if (kind == 'P') {
            p->pos++;
            if (p->pos < p->len && p->pat[p->pos] == '<') {
                p->pos++;
                size_t nstart = p->pos;
                while (p->pos < p->len && p->pat[p->pos] != '>') p->pos++;
                if (p->pos >= p->len || p->pos == nstart) {
                    br_set_error(p, BREGEX_ERR_BAD_PATTERN, open_off);
                    return true;
                }
                size_t nlen = p->pos - nstart;
                p->pos++;
                uint32_t gid = (uint32_t)(++p->re->mark_count);
                if (!br_register_named_group(p, p->pat + nstart, nlen, gid, nstart)) return true;
                p->paren_depth++;
                uint32_t saved_mods = p->mods;
                br_frag_t body = br_parse_alternation(p, true, false, 0);
                p->mods = saved_mods;
                if (p->err != BREGEX_OK) { *out_frag = body; return true; }
                if (p->pos >= p->len || p->pat[p->pos] != ')') {
                    br_set_error(p, BREGEX_ERR_PAREN, open_off);
                    *out_frag = body;
                    return true;
                }
                p->pos++;
                p->paren_depth--;
                *out_frag = br_wrap_mark(p, (int32_t)gid, body);
                return true;
            } else if (p->pos < p->len && p->pat[p->pos] == '=') {
                p->pos++;
                size_t nstart = p->pos;
                while (p->pos < p->len && p->pat[p->pos] != ')') p->pos++;
                if (p->pos >= p->len || p->pos == nstart) {
                    br_set_error(p, BREGEX_ERR_PAREN, open_off);
                    return true;
                }
                size_t nlen = p->pos - nstart;
                p->pos++;
                uint32_t s = br_emit_state(p, BR_STATE_BACKREF_NAMED);
                br_add_named_fixup(p, s, p->pat + nstart, nlen, false, nstart);
                *out_frag = br_frag_single(s);
                return true;
            }
            br_set_error(p, BREGEX_ERR_BAD_PATTERN, open_off);
            return true;
        }

        /* (?(condition)yes|no) */
        if (kind == '(') {
            p->pos++;
            *out_frag = br_parse_conditional(p, open_off);
            return true;
        }

        /* (?imsx-imsx) or (?imsx-imsx:...) */
        uint32_t new_mods = p->mods;
        if (!br_parse_inline_mods(p, &new_mods) || p->pos >= p->len) {
            br_set_error(p, BREGEX_ERR_BAD_PATTERN, open_off);
            return true;
        }
        if (p->pat[p->pos] == ')') {
            p->pos++;
            p->mods = new_mods;
            return false; /* Standalone modifier toggle, not a quantifiable atom */
        }
        if (p->pat[p->pos] == ':') {
            p->pos++;
            p->paren_depth++;
            uint32_t saved_mods = p->mods;
            p->mods = new_mods;
            br_frag_t body = br_parse_alternation(p, true, false, 0);
            p->mods = saved_mods;
            if (p->err != BREGEX_OK) { *out_frag = body; return true; }
            if (p->pos >= p->len || p->pat[p->pos] != ')') {
                br_set_error(p, BREGEX_ERR_PAREN, open_off);
                *out_frag = body;
                return true;
            }
            p->pos++;
            p->paren_depth--;
            *out_frag = br_wrap_mark(p, BREGEX_PRIV_MARK_NONCAP, body);
            return true;
        }

        br_set_error(p, BREGEX_ERR_BAD_PATTERN, open_off);
        return true;
    }

    /* Standard capturing group (or non-capturing when BREGEX_NOSUBS is active) */
    int32_t gid = BREGEX_PRIV_MARK_NONCAP;
    if (!(p->re->flags & BREGEX_NOSUBS)) {
        gid = (int32_t)(++p->re->mark_count);
    }

    p->paren_depth++;
    uint32_t saved_mods = p->mods;
    br_frag_t body = br_parse_alternation(p, true, false, 0);
    p->mods = saved_mods;
    if (p->err != BREGEX_OK) {
        *out_frag = body;
        return true;
    }

    if (is_bre) {
        if (p->pos + 1u >= p->len || p->pat[p->pos] != '\\' || p->pat[p->pos + 1u] != ')') {
            br_set_error(p, BREGEX_ERR_PAREN, open_off);
            *out_frag = body;
            return true;
        }
        p->pos += 2u;
    } else {
        if (p->pos >= p->len || p->pat[p->pos] != ')') {
            br_set_error(p, BREGEX_ERR_PAREN, open_off);
            *out_frag = body;
            return true;
        }
        p->pos++;
    }
    p->paren_depth--;
    *out_frag = br_wrap_mark(p, gid, body);
    return true;
}

/* Parse escape sequence outside '[...]' after consuming '\' */
static bool br_parse_escape_atom(br_parser_t *p, size_t esc_off, br_frag_t *out_frag, bool *out_quantifiable) {
    *out_quantifiable = true;
    if (p->pos >= p->len) {
        br_set_error(p, BREGEX_ERR_ESCAPE, esc_off);
        return true;
    }

    uint32_t g = p->re->grammar;
    bool is_perl = (g == BREGEX_PERL);
    bool is_bre  = (g == BREGEX_BASIC || g == BREGEX_GREP);
    char c = p->pat[p->pos++];

    /* BRE grouped \( ... \) */
    if (is_bre && c == '(') {
        return br_parse_group(p, esc_off, out_frag);
    }
    if (is_bre && c == ')') {
        br_set_error(p, BREGEX_ERR_PAREN, esc_off);
        return true;
    }
    if (is_bre && (c == '{' || c == '}' || c == '+' || c == '?')) {
        /* Unexpected standalone BRE quantifier not following an atom */
        br_set_error(p, (c == '}') ? BREGEX_ERR_BRACE : BREGEX_ERR_BADREPEAT, esc_off);
        return true;
    }

    if (is_perl && c == 'Q') {
        p->in_quote = true;
        return false; /* Mode toggle only */
    }
    if (is_perl && c == 'E') {
        p->in_quote = false;
        return false;
    }

    /* Zero-width assertions */
    if ((is_perl || g == BREGEX_EXTENDED || g == BREGEX_EGREP || is_bre) && (c == '<' || c == '>')) {
        *out_quantifiable = !is_bre;
        *out_frag = br_frag_single(br_emit_state(p, (c == '<') ? BR_STATE_WORD_START : BR_STATE_WORD_END));
        return true;
    }

    if (is_perl || g == BREGEX_EXTENDED || g == BREGEX_EGREP || is_bre) {
        if (c == 'b' && g != BREGEX_AWK) {
            *out_frag = br_frag_single(br_emit_state(p, BR_STATE_WORD_BOUNDARY));
            return true;
        }
        if (c == 'B' && g != BREGEX_AWK) {
            *out_frag = br_frag_single(br_emit_state(p, BR_STATE_WITHIN_WORD));
            return true;
        }
    }

    if (is_perl) {
        switch (c) {
            case 'A':
            case '`':
                *out_frag = br_frag_single(br_emit_state(p, BR_STATE_BUFFER_START));
                return true;
            case 'z':
            case '\'':
                *out_frag = br_frag_single(br_emit_state(p, BR_STATE_BUFFER_END));
                return true;
            case 'Z':
                *out_frag = br_frag_single(br_emit_state(p, BR_STATE_SOFT_BUFFER_END));
                return true;
            case 'G':
                *out_frag = br_frag_single(br_emit_state(p, BR_STATE_RESTART_CONTINUE));
                return true;
            case 'K':
                *out_frag = br_frag_single(br_emit_state(p, BR_STATE_KEEP));
                return true;
            case 'R': {
                /* \R Perl generic newline: (?>\r\n|[\n\v\f\r]) */
                br_frag_t cr = br_frag_literal_char(p, '\r');
                br_frag_t lf = br_frag_literal_char(p, '\n');
                br_frag_t crlf = br_frag_concat(p, cr, lf);
                uint8_t vbits[32];
                memset(vbits, 0, sizeof(vbits));
                br_add_shorthand_to_set(vbits, 'v');
                uint32_t sidx = br_add_set(p, vbits);
                uint32_t vs = br_emit_state(p, BR_STATE_SET);
                if (p->err == BREGEX_OK) p->re->states[vs].u.set.set_idx = sidx;
                br_frag_t alt = br_frag_alt(p, crlf, br_frag_single(vs));
                *out_frag = br_wrap_mark(p, BREGEX_PRIV_MARK_ATOMIC, alt);
                return true;
            }
            case 'd': case 'D':
            case 'w': case 'W':
            case 's': case 'S':
            case 'h': case 'H':
            case 'v': case 'V': {
                uint8_t bits[32];
                memset(bits, 0, sizeof(bits));
                br_add_shorthand_to_set(bits, c);
                uint32_t sidx = br_add_set(p, bits);
                uint32_t s = br_emit_state(p, BR_STATE_SET);
                if (p->err == BREGEX_OK) p->re->states[s].u.set.set_idx = sidx;
                *out_frag = br_frag_single(s);
                return true;
            }
            case 'k': {
                /* Named backreference \k<name> or \k'name' or \k{name} */
                if (p->pos >= p->len || (p->pat[p->pos] != '<' && p->pat[p->pos] != '\'' && p->pat[p->pos] != '{')) {
                    br_set_error(p, BREGEX_ERR_ESCAPE, esc_off);
                    return true;
                }
                char close_ch = (p->pat[p->pos] == '<') ? '>' : (p->pat[p->pos] == '{') ? '}' : '\'';
                p->pos++;
                size_t nstart = p->pos;
                while (p->pos < p->len && p->pat[p->pos] != close_ch) p->pos++;
                if (p->pos >= p->len || p->pos == nstart) {
                    br_set_error(p, BREGEX_ERR_BACKREF, esc_off);
                    return true;
                }
                size_t nlen = p->pos - nstart;
                p->pos++;
                uint32_t s = br_emit_state(p, BR_STATE_BACKREF_NAMED);
                br_add_named_fixup(p, s, p->pat + nstart, nlen, false, esc_off);
                *out_frag = br_frag_single(s);
                return true;
            }
            case 'g': {
                /* \g1, \g-1, \g{1}, \g{-1}, \g{name} */
                if (p->pos >= p->len) {
                    br_set_error(p, BREGEX_ERR_ESCAPE, esc_off);
                    return true;
                }
                bool braced = (p->pat[p->pos] == '{');
                if (braced) p->pos++;
                size_t id_start = p->pos;
                if (braced) {
                    while (p->pos < p->len && p->pat[p->pos] != '}') p->pos++;
                    if (p->pos >= p->len || p->pos == id_start) {
                        br_set_error(p, BREGEX_ERR_BACKREF, esc_off);
                        return true;
                    }
                } else {
                    if (p->pos < p->len && (p->pat[p->pos] == '-' || p->pat[p->pos] == '+')) p->pos++;
                    size_t d0 = p->pos;
                    while (p->pos < p->len && p->pat[p->pos] >= '0' && p->pat[p->pos] <= '9') p->pos++;
                    if (p->pos == d0) {
                        br_set_error(p, BREGEX_ERR_BACKREF, esc_off);
                        return true;
                    }
                }
                size_t id_len = p->pos - id_start;
                if (braced) p->pos++;

                bool is_num = true;
                bool is_neg = false;
                size_t d_start = 0;
                if (p->pat[id_start] == '-' || p->pat[id_start] == '+') {
                    is_neg = (p->pat[id_start] == '-');
                    d_start = 1u;
                    if (id_len == 1u) is_num = false;
                }
                for (size_t i = d_start; i < id_len; ++i) {
                    if (p->pat[id_start + i] < '0' || p->pat[id_start + i] > '9') {
                        is_num = false;
                        break;
                    }
                }

                if (is_num) {
                    unsigned long val = 0;
                    for (size_t i = d_start; i < id_len; ++i) {
                        val = val * 10ul + (unsigned long)(p->pat[id_start + i] - '0');
                    }
                    long gid = is_neg ? ((long)p->re->mark_count + 1l - (long)val) : (long)val;
                    if (gid <= 0 || (p->re->flags & BREGEX_NOSUBS)) {
                        br_set_error(p, BREGEX_ERR_BACKREF, esc_off);
                        return true;
                    }
                    uint32_t s = br_emit_state(p, BR_STATE_BACKREF);
                    if (p->err == BREGEX_OK) {
                        p->re->states[s].u.backref.group_id = (uint32_t)gid;
                        br_add_group_fixup(p, s, esc_off);
                    }
                    *out_frag = br_frag_single(s);
                    return true;
                } else {
                    uint32_t s = br_emit_state(p, BR_STATE_BACKREF_NAMED);
                    br_add_named_fixup(p, s, p->pat + id_start, id_len, false, esc_off);
                    *out_frag = br_frag_single(s);
                    return true;
                }
            }
            default:
                break;
        }
    }

    /* Numbered backreferences \1..\9 (or multi-digit in Perl when <= mark_count) */
    if (c >= '1' && c <= '9' && g != BREGEX_AWK) {
        if (p->re->flags & BREGEX_NOSUBS) {
            br_set_error(p, BREGEX_ERR_BACKREF, esc_off);
            return true;
        }
        unsigned long val = (unsigned long)(c - '0');
        if (is_perl && p->pos < p->len && p->pat[p->pos] >= '0' && p->pat[p->pos] <= '9') {
            /* Peek multi-digit number: in Perl, \10+ is backref if <= mark_count, else octal if valid */
            size_t save_pos = p->pos;
            unsigned long multi = val;
            while (p->pos < p->len && p->pat[p->pos] >= '0' && p->pat[p->pos] <= '9') {
                multi = multi * 10ul + (unsigned long)(p->pat[p->pos] - '0');
                p->pos++;
                if (multi > 65535ul) break;
            }
            if (multi <= p->re->mark_count) {
                val = multi;
            } else if (c <= '7' && p->pat[save_pos] <= '7') {
                /* Rewind and parse 3-digit octal */
                p->pos = save_pos - 1u;
                unsigned char oct_ch = 0;
                if (!br_parse_char_escape(p, false, &oct_ch)) return true;
                *out_frag = br_frag_literal_char(p, (char)oct_ch);
                return true;
            } else {
                p->pos = save_pos;
            }
        }
        uint32_t s = br_emit_state(p, BR_STATE_BACKREF);
        if (p->err == BREGEX_OK) {
            p->re->states[s].u.backref.group_id = (uint32_t)val;
            br_add_group_fixup(p, s, esc_off);
        }
        *out_frag = br_frag_single(s);
        return true;
    }

    /* Rewind 1 char and delegate to single-byte escape parser */
    p->pos--;
    if (is_bre && (c == '+' || c == '?' || c == '|')) {
        br_set_error(p, BREGEX_ERR_BADREPEAT, esc_off);
        return true;
    }
    unsigned char ch = 0;
    if (!br_parse_char_escape(p, false, &ch)) {
        return true;
    }
    *out_frag = br_frag_literal_char(p, (char)ch);
    return true;
}

/* Parse '{min,max}' quantifier starting at '{' (or '\{' in BRE).
 * In Perl mode, if '{' is not followed by digits (Wait: in Boost.Regex Perl mode,
 * '{not_digits}' or unmatched '{' - how does Boost handle '{'? Let's handle '{n}', '{n,}', '{n,m}'
 * and report BREGEX_ERR_BRACE / BREGEX_ERR_BADBRACE cleanly on malformed braces!) */
static bool br_try_parse_brace_quant(
    br_parser_t *p,
    bool         is_bre,
    uint32_t    *out_min,
    uint32_t    *out_max,
    bool        *out_is_quant)
{
    size_t start_off = p->pos;
    if (is_bre) {
        if (p->pos + 1u >= p->len || p->pat[p->pos] != '\\' || p->pat[p->pos + 1u] != '{') {
            *out_is_quant = false;
            return true;
        }
        p->pos += 2u;
    } else {
        if (p->pos >= p->len || p->pat[p->pos] != '{') {
            *out_is_quant = false;
            return true;
        }
        p->pos++;
    }

    /* Check for closing brace vs content */
    size_t scan = p->pos;
    bool found_close = false;
    while (scan < p->len) {
        if (is_bre) {
            if (scan + 1u < p->len && p->pat[scan] == '\\' && p->pat[scan + 1u] == '}') {
                found_close = true;
                break;
            }
        } else if (p->pat[scan] == '}') {
            found_close = true;
            break;
        }
        scan++;
    }
    if (!found_close) {
        br_set_error(p, BREGEX_ERR_BRACE, start_off);
        return false;
    }

    if (p->pos >= p->len || p->pat[p->pos] < '0' || p->pat[p->pos] > '9') {
        br_set_error(p, BREGEX_ERR_BADBRACE, start_off);
        return false;
    }

    unsigned long min_v = 0;
    while (p->pos < p->len && p->pat[p->pos] >= '0' && p->pat[p->pos] <= '9') {
        min_v = min_v * 10ul + (unsigned long)(p->pat[p->pos] - '0');
        if (min_v > 65535ul) {
            br_set_error(p, BREGEX_ERR_BADBRACE, start_off);
            return false;
        }
        p->pos++;
    }

    unsigned long max_v = min_v;
    bool unbounded = false;
    if (p->pos < p->len && p->pat[p->pos] == ',') {
        p->pos++;
        if ((is_bre && p->pos + 1u < p->len && p->pat[p->pos] == '\\' && p->pat[p->pos + 1u] == '}') ||
            (!is_bre && p->pos < p->len && p->pat[p->pos] == '}')) {
            unbounded = true;
        } else {
            if (p->pos >= p->len || p->pat[p->pos] < '0' || p->pat[p->pos] > '9') {
                br_set_error(p, BREGEX_ERR_BADBRACE, start_off);
                return false;
            }
            max_v = 0;
            while (p->pos < p->len && p->pat[p->pos] >= '0' && p->pat[p->pos] <= '9') {
                max_v = max_v * 10ul + (unsigned long)(p->pat[p->pos] - '0');
                if (max_v > 65535ul) {
                    br_set_error(p, BREGEX_ERR_BADBRACE, start_off);
                    return false;
                }
                p->pos++;
            }
        }
    }

    if (is_bre) {
        if (p->pos + 1u >= p->len || p->pat[p->pos] != '\\' || p->pat[p->pos + 1u] != '}') {
            br_set_error(p, BREGEX_ERR_BADBRACE, start_off);
            return false;
        }
        p->pos += 2u;
    } else {
        if (p->pos >= p->len || p->pat[p->pos] != '}') {
            br_set_error(p, BREGEX_ERR_BADBRACE, start_off);
            return false;
        }
        p->pos++;
    }

    if (!unbounded && max_v < min_v) {
        br_set_error(p, BREGEX_ERR_BADBRACE, start_off);
        return false;
    }

    *out_min = (uint32_t)min_v;
    *out_max = unbounded ? BREGEX_PRIV_REP_INF : (uint32_t)max_v;
    *out_is_quant = true;
    return true;
}

static br_frag_t br_apply_quantifier(
    br_parser_t *p,
    br_frag_t    atom,
    uint32_t     qmin,
    uint32_t     qmax,
    bool         greedy,
    bool         possessive,
    size_t       marks_before,
    size_t       marks_after)
{
    if (qmin == 0 && qmax == 0) {
        return br_frag_empty(p);
    }

    uint32_t rep_s  = br_emit_state(p, BR_STATE_REP);
    uint32_t loop_s = br_emit_state(p, BR_STATE_REP_LOOP);
    uint32_t exit_s = br_emit_state(p, BR_STATE_JUMP);
    if (p->err != BREGEX_OK) return atom;

    uint32_t rep_id = (uint32_t)(p->re->num_reps++);
    bregex_state_t *rs = &p->re->states[rep_s];
    rs->u.rep.rep_id = rep_id;
    rs->u.rep.min = qmin;
    rs->u.rep.max = qmax;
    rs->u.rep.body_start = atom.start;
    rs->u.rep.exit_state = exit_s;
    rs->u.rep.greedy = greedy;
    if (marks_after > marks_before) {
        rs->u.rep.group_min = (uint32_t)(marks_before + 1u);
        rs->u.rep.group_max = (uint32_t)marks_after;
    } else {
        rs->u.rep.group_min = 0;
        rs->u.rep.group_max = 0;
    }

    p->re->states[atom.tail].next = loop_s;
    p->re->states[loop_s].u.rep_loop.rep_state = rep_s;

    br_frag_t res;
    res.start = rep_s;
    res.tail = exit_s;

    if (possessive) {
        /* Possessive X{min,max}+ is identical to atomic (?>X{min,max}) */
        res = br_wrap_mark(p, BREGEX_PRIV_MARK_ATOMIC, res);
    }
    return res;
}

static bool br_peek_quantifier(
    br_parser_t *p,
    uint32_t    *out_min,
    uint32_t    *out_max,
    bool        *out_greedy,
    bool        *out_possessive)
{
    br_skip_free_spacing(p);
    if (p->pos >= p->len || p->in_quote) return false;

    uint32_t g = p->re->grammar;
    bool is_perl = (g == BREGEX_PERL);
    bool is_bre  = (g == BREGEX_BASIC || g == BREGEX_GREP);
    char c = p->pat[p->pos];

    bool found = false;
    if (c == '*') {
        p->pos++;
        *out_min = 0;
        *out_max = BREGEX_PRIV_REP_INF;
        found = true;
    } else if (!is_bre && c == '+') {
        p->pos++;
        *out_min = 1;
        *out_max = BREGEX_PRIV_REP_INF;
        found = true;
    } else if (!is_bre && c == '?') {
        p->pos++;
        *out_min = 0;
        *out_max = 1;
        found = true;
    } else if (is_bre && c == '\\' && p->pos + 1u < p->len &&
               (p->pat[p->pos + 1u] == '+' || p->pat[p->pos + 1u] == '?')) {
        char qc = p->pat[p->pos + 1u];
        p->pos += 2u;
        *out_min = (qc == '+') ? 1u : 0u;
        *out_max = (qc == '+') ? BREGEX_PRIV_REP_INF : 1u;
        found = true;
    } else if ((!is_bre && c == '{') ||
               (is_bre && c == '\\' && p->pos + 1u < p->len && p->pat[p->pos + 1u] == '{')) {
        bool is_q = false;
        if (!br_try_parse_brace_quant(p, is_bre, out_min, out_max, &is_q)) {
            return false;
        }
        found = is_q;
    }

    if (!found) return false;

    *out_greedy = true;
    *out_possessive = false;
    if (is_perl) {
        br_skip_free_spacing(p);
        if (p->pos < p->len && !p->in_quote) {
            if (p->pat[p->pos] == '?') {
                *out_greedy = false;
                p->pos++;
            } else if (p->pat[p->pos] == '+') {
                *out_possessive = true;
                p->pos++;
            }
        }
    }
    return true;
}

static br_frag_t br_parse_concat(br_parser_t *p, bool in_paren, bool stop_on_pipe_only) {
    (void)stop_on_pipe_only;
    bool have_chain = false;
    br_frag_t chain = {0, 0};
    bool at_expr_start = true;

    while (p->err == BREGEX_OK && !br_at_branch_end(p, in_paren)) {
        size_t tok_off = p->pos;
        char c = p->pat[p->pos];

        /* Inside \Q...\E literal quote mode */
        if (p->in_quote) {
            if (c == '\\' && p->pos + 1u < p->len && p->pat[p->pos + 1u] == 'E') {
                p->pos += 2u;
                p->in_quote = false;
                continue;
            }
            p->pos++;
            size_t marks_before = p->re->mark_count;
            br_frag_t atom = br_frag_literal_char(p, c);
            /* Note: If \Qabc\E* has a quantifier right after \E, Perl applies * to 'c'! */
            if (p->pos + 1u < p->len && p->pat[p->pos] == '\\' && p->pat[p->pos + 1u] == 'E') {
                p->pos += 2u;
                p->in_quote = false;
                uint32_t qmin = 0, qmax = 0;
                bool greedy = true, poss = false;
                if (br_peek_quantifier(p, &qmin, &qmax, &greedy, &poss)) {
                    atom = br_apply_quantifier(p, atom, qmin, qmax, greedy, poss, marks_before, p->re->mark_count);
                }
            }
            chain = have_chain ? br_frag_concat(p, chain, atom) : atom;
            have_chain = true;
            at_expr_start = false;
            continue;
        }

        uint32_t g = p->re->grammar;
        bool is_perl = (g == BREGEX_PERL);
        bool is_bre  = (g == BREGEX_BASIC || g == BREGEX_GREP);
        size_t marks_before = p->re->mark_count;
        br_frag_t atom = {0, 0};
        bool quantifiable = true;

        /* Detect unattached quantifiers */
        if (c == '*' || (!is_bre && (c == '+' || c == '?' || c == '{'))) {
            if (is_bre && c == '*' && at_expr_start) {
                /* POSIX BRE: leading '*' at start of pattern/group/branch is literal '*' */
                p->pos++;
                atom = br_frag_literal_char(p, '*');
            } else {
                br_set_error(p, BREGEX_ERR_BADREPEAT, tok_off);
                return chain;
            }
        } else if (!is_bre && c == ')') {
            br_set_error(p, BREGEX_ERR_PAREN, tok_off);
            return chain;
        } else if (!is_bre && c == '}') {
            /* Unmatched '}' in Perl/ERE: in Boost ERE/Perl if not part of {n,m}, Boost allows literal '}' in Perl unless strict, or let's check: wait - what if someone matches JSON "\}" vs "}"? Wait: let's check how Boost handles bare '}' vs unmatched '[' / ')'! In POSIX ERE/Perl, bare ']' and '}' outside [ ]/{ } are literal unless BREGEX_ERR_BRACE? Wait: let's check what Boost.Regex does on bare '}' or test carefully! Wait: in Boost.Regex v4/v5 default Perl mode, bare '}' is literal (for JSON regexes like `\{.*\}` or `{"a":1}`), while unclosed `{1,2` is `error_brace` and `{abc}` is `error_badbrace`! Let's make bare '}' literal unless in strict BRE `\}`, where `\{` without `\}` is `BREGEX_ERR_BRACE`! */
            p->pos++;
            atom = br_frag_literal_char(p, '}');
        } else if (c == '^') {
            p->pos++;
            if (is_bre && !at_expr_start) {
                /* POSIX BRE: '^' not at start of expression/subexpression is literal */
                atom = br_frag_literal_char(p, '^');
            } else {
                atom = br_frag_single(br_emit_state(p, BR_STATE_START_LINE));
                quantifiable = is_perl; /* POSIX forbids ^*, Perl allows assertions with quantifiers or we can disallow/allow: wait - in Boost.Regex, `^*` throws `error_badrepeat`! Let's set quantifiable = false! */
                quantifiable = false;
            }
        } else if (c == '$') {
            p->pos++;
            bool bre_at_end = br_at_branch_end(p, in_paren);
            if (is_bre && !bre_at_end) {
                atom = br_frag_literal_char(p, '$');
            } else {
                atom = br_frag_single(br_emit_state(p, BR_STATE_END_LINE));
                quantifiable = false;
            }
        } else if (c == '.') {
            p->pos++;
            atom = br_frag_single(br_emit_state(p, BR_STATE_WILD));
        } else if (c == '[') {
            p->pos++;
            atom = br_parse_bracket(p);
            if (p->err != BREGEX_OK) return atom;
        } else if (!is_bre && c == '(') {
            p->pos++;
            if (!br_parse_group(p, tok_off, &atom)) {
                /* Was (?#comment) or (?imsx) standalone modifier */
                continue;
            }
            if (p->err != BREGEX_OK) return atom;
            if (p->re->states[atom.start].type == BR_STATE_VERB) {
                quantifiable = false;
            }
        } else if (c == '\\') {
            p->pos++;
            if (!br_parse_escape_atom(p, tok_off, &atom, &quantifiable)) {
                continue;
            }
            if (p->err != BREGEX_OK) return atom;
            bregex_state_type_t st = p->re->states[atom.start].type;
            if (st == BR_STATE_WORD_BOUNDARY || st == BR_STATE_WITHIN_WORD ||
                st == BR_STATE_WORD_START || st == BR_STATE_WORD_END ||
                st == BR_STATE_BUFFER_START || st == BR_STATE_BUFFER_END ||
                st == BR_STATE_SOFT_BUFFER_END || st == BR_STATE_RESTART_CONTINUE ||
                st == BR_STATE_KEEP) {
                quantifiable = false;
            }
        } else {
            p->pos++;
            atom = br_frag_literal_char(p, c);
        }

        if (p->err != BREGEX_OK) return atom;

        /* Check trailing quantifier */
        size_t q_off = p->pos;
        uint32_t qmin = 0, qmax = 0;
        bool greedy = true, poss = false;
        if (br_peek_quantifier(p, &qmin, &qmax, &greedy, &poss)) {
            if (!quantifiable) {
                br_set_error(p, BREGEX_ERR_BADREPEAT, q_off);
                return atom;
            }
            atom = br_apply_quantifier(p, atom, qmin, qmax, greedy, poss, marks_before, p->re->mark_count);
            /* Stacked quantifier like a** or a+?+ is BREGEX_ERR_BADREPEAT */
            size_t q2_off = p->pos;
            uint32_t dummy1, dummy2;
            bool dg, dp;
            if (br_peek_quantifier(p, &dummy1, &dummy2, &dg, &dp)) {
                br_set_error(p, BREGEX_ERR_BADREPEAT, q2_off);
                return atom;
            }
        }
        if (p->err != BREGEX_OK) return atom;

        chain = have_chain ? br_frag_concat(p, chain, atom) : atom;
        have_chain = true;
        at_expr_start = false;
    }

    if (!have_chain) {
        if (p->re->flags & BREGEX_NO_EMPTY_EXPRESSIONS) {
            br_set_error(p, BREGEX_ERR_BAD_PATTERN, p->pos);
            return br_frag_single(0);
        }
        return br_frag_empty(p);
    }
    return chain;
}

static br_frag_t br_parse_alternation(br_parser_t *p, bool in_paren, bool branch_reset, size_t reset_base_mark) {
    size_t max_mark = p->re->mark_count;
    br_frag_t left = br_parse_concat(p, in_paren, false);
    if (p->err != BREGEX_OK) return left;
    if (p->re->mark_count > max_mark) max_mark = p->re->mark_count;

    for (;;) {
        br_skip_free_spacing(p);
        if (p->pos >= p->len || p->in_quote) break;

        uint32_t g = p->re->grammar;
        bool is_alt = false;
        if (g == BREGEX_BASIC || g == BREGEX_GREP) {
            if (p->pat[p->pos] == '\\' && p->pos + 1u < p->len && p->pat[p->pos + 1u] == '|') {
                p->pos += 2u;
                is_alt = true;
            } else if (g == BREGEX_GREP && !in_paren && p->pat[p->pos] == '\n') {
                p->pos++;
                is_alt = true;
            }
        } else {
            if (p->pat[p->pos] == '|') {
                p->pos++;
                is_alt = true;
            } else if (g == BREGEX_EGREP && !in_paren && p->pat[p->pos] == '\n') {
                p->pos++;
                is_alt = true;
            }
        }

        if (!is_alt) break;

        if (branch_reset) {
            p->re->mark_count = reset_base_mark;
        }
        br_frag_t right = br_parse_concat(p, in_paren, false);
        if (p->err != BREGEX_OK) return right;
        if (p->re->mark_count > max_mark) max_mark = p->re->mark_count;

        left = br_frag_alt(p, left, right);
    }

    if (branch_reset) {
        p->re->mark_count = max_mark;
    }
    return left;
}

/* -------------------------------------------------------------------------
 * Finalization & Startmap Creation (basic_regex_creator::finalize)
 * ------------------------------------------------------------------------- */
static uint32_t br_resolve_jump(const bregex_t *re, uint32_t idx) {
    uint32_t steps = 0;
    while (idx != BREGEX_PRIV_NO_STATE && re->states[idx].type == BR_STATE_JUMP && steps < re->num_states) {
        idx = re->states[idx].next;
        steps++;
    }
    return idx;
}

static void br_optimize_states(bregex_t *re) {
    /* 1. Shortcut BR_STATE_JUMP targets across all edges */
    re->start_state = br_resolve_jump(re, re->start_state);
    for (uint32_t i = 0; i < re->num_states; ++i) {
        bregex_state_t *s = &re->states[i];
        if (s->next != BREGEX_PRIV_NO_STATE) {
            s->next = br_resolve_jump(re, s->next);
        }
        switch (s->type) {
            case BR_STATE_ALT:
                s->u.alt.alt = br_resolve_jump(re, s->u.alt.alt);
                break;
            case BR_STATE_REP:
                s->u.rep.body_start = br_resolve_jump(re, s->u.rep.body_start);
                s->u.rep.exit_state = br_resolve_jump(re, s->u.rep.exit_state);
                break;
            case BR_STATE_COND_GROUP:
                s->u.cond.no_state = br_resolve_jump(re, s->u.cond.no_state);
                break;
            case BR_STATE_COND_NAMED:
                s->u.cond_named.no_state = br_resolve_jump(re, s->u.cond_named.no_state);
                break;
            default:
                break;
        }
    }

    /* 2. Coalesce consecutive single-in-degree BR_STATE_LITERAL states with matching mods */
    uint32_t *indeg = (uint32_t *)calloc(re->num_states, sizeof(uint32_t));
    if (!indeg) return;
    if (re->start_state < re->num_states) indeg[re->start_state]++;
    for (uint32_t i = 0; i < re->num_states; ++i) {
        const bregex_state_t *s = &re->states[i];
        if (s->type == BR_STATE_JUMP) continue;
        if (s->next < re->num_states) indeg[s->next]++;
        if (s->type == BR_STATE_ALT && s->u.alt.alt < re->num_states) indeg[s->u.alt.alt]++;
        if (s->type == BR_STATE_REP) {
            if (s->u.rep.body_start < re->num_states) indeg[s->u.rep.body_start]++;
            if (s->u.rep.exit_state < re->num_states) indeg[s->u.rep.exit_state]++;
        }
        if (s->type == BR_STATE_COND_GROUP && s->u.cond.no_state < re->num_states) indeg[s->u.cond.no_state]++;
        if (s->type == BR_STATE_COND_NAMED && s->u.cond_named.no_state < re->num_states) indeg[s->u.cond_named.no_state]++;
    }

    for (uint32_t i = 0; i < re->num_states; ++i) {
        bregex_state_t *s = &re->states[i];
        if (s->type != BR_STATE_LITERAL) continue;
        while (s->next < re->num_states) {
            bregex_state_t *nx = &re->states[s->next];
            if (nx->type == BR_STATE_LITERAL &&
                indeg[s->next] == 1u &&
                (nx->mods & BREGEX_PRIV_MOD_ICASE) == (s->mods & BREGEX_PRIV_MOD_ICASE) &&
                s->u.lit.offset + s->u.lit.length == nx->u.lit.offset) {
                uint32_t merged_idx = s->next;
                s->u.lit.length += nx->u.lit.length;
                s->next = nx->next;
                nx->type = BR_STATE_JUMP; /* Dead node */
                indeg[merged_idx] = 0;
            } else {
                break;
            }
        }
    }
    free(indeg);
}

static void br_build_startmap_dfs(
    bregex_t *re,
    uint32_t  idx,
    uint8_t  *visited,
    bool     *can_be_null,
    bool     *all_chars)
{
    if (idx == BREGEX_PRIV_NO_STATE || *all_chars) return;
    if (visited[idx]) return;
    visited[idx] = 1u;

    const bregex_state_t *s = &re->states[idx];
    switch (s->type) {
        case BR_STATE_MATCH:
            *can_be_null = true;
            break;
        case BR_STATE_LITERAL: {
            unsigned char c = (unsigned char)re->lit_pool[s->u.lit.offset];
            br_set_bit_icase(re->startmap, c, (s->mods & BREGEX_PRIV_MOD_ICASE) != 0);
            break;
        }
        case BR_STATE_SET: {
            const uint8_t *bits = re->sets[s->u.set.set_idx];
            for (int i = 0; i < 32; ++i) re->startmap[i] = (uint8_t)(re->startmap[i] | bits[i]);
            break;
        }
        case BR_STATE_WILD:
            memset(re->startmap, 0xFF, 32u);
            if (!(s->mods & BREGEX_PRIV_MOD_S)) {
                /* Note: Keep '\n' cleared only when dot definitely cannot match '\n' */
                re->startmap['\n' >> 3] = (uint8_t)(re->startmap['\n' >> 3] & ~(1u << ('\n' & 7u)));
            }
            break;
        case BR_STATE_ALT:
            br_build_startmap_dfs(re, s->next, visited, can_be_null, all_chars);
            br_build_startmap_dfs(re, s->u.alt.alt, visited, can_be_null, all_chars);
            break;
        case BR_STATE_REP:
            if (s->u.rep.max > 0) {
                br_build_startmap_dfs(re, s->u.rep.body_start, visited, can_be_null, all_chars);
            }
            if (s->u.rep.min == 0) {
                br_build_startmap_dfs(re, s->u.rep.exit_state, visited, can_be_null, all_chars);
            }
            break;
        case BR_STATE_REP_LOOP: {
            const bregex_state_t *rs = &re->states[s->u.rep_loop.rep_state];
            br_build_startmap_dfs(re, rs->u.rep.exit_state, visited, can_be_null, all_chars);
            break;
        }
        case BR_STATE_STARTMARK:
            if (s->u.mark.group_id == BREGEX_PRIV_MARK_POS_LOOKAHEAD ||
                s->u.mark.group_id == BREGEX_PRIV_MARK_NEG_LOOKAHEAD ||
                s->u.mark.group_id == BREGEX_PRIV_MARK_POS_LOOKBEHIND ||
                s->u.mark.group_id == BREGEX_PRIV_MARK_NEG_LOOKBEHIND) {
                uint32_t after = re->states[s->u.mark.end_state].next;
                br_build_startmap_dfs(re, after, visited, can_be_null, all_chars);
            } else {
                br_build_startmap_dfs(re, s->next, visited, can_be_null, all_chars);
            }
            break;
        case BR_STATE_ENDMARK:
        case BR_STATE_JUMP:
        case BR_STATE_START_LINE:
        case BR_STATE_END_LINE:
        case BR_STATE_BUFFER_START:
        case BR_STATE_BUFFER_END:
        case BR_STATE_SOFT_BUFFER_END:
        case BR_STATE_WORD_BOUNDARY:
        case BR_STATE_WITHIN_WORD:
        case BR_STATE_WORD_START:
        case BR_STATE_WORD_END:
        case BR_STATE_RESTART_CONTINUE:
        case BR_STATE_KEEP:
            br_build_startmap_dfs(re, s->next, visited, can_be_null, all_chars);
            break;
        case BR_STATE_COND_GROUP:
            br_build_startmap_dfs(re, s->next, visited, can_be_null, all_chars);
            br_build_startmap_dfs(re, s->u.cond.no_state, visited, can_be_null, all_chars);
            break;
        case BR_STATE_COND_NAMED:
            br_build_startmap_dfs(re, s->next, visited, can_be_null, all_chars);
            br_build_startmap_dfs(re, s->u.cond_named.no_state, visited, can_be_null, all_chars);
            break;
        default:
            /* Backref, verb, etc.: conservatively allow all start bytes & null */
            memset(re->startmap, 0xFF, 32u);
            *all_chars = true;
            *can_be_null = true;
            break;
    }
}

static bool br_check_anchored_dfs(const bregex_t *re, uint32_t idx, uint8_t *visited) {
    if (idx == BREGEX_PRIV_NO_STATE) return false;
    if (visited[idx]) return true;
    visited[idx] = 1u;

    const bregex_state_t *s = &re->states[idx];
    switch (s->type) {
        case BR_STATE_BUFFER_START:
            return true;
        case BR_STATE_START_LINE:
            return (s->mods & BREGEX_PRIV_MOD_NO_M) != 0;
        case BR_STATE_STARTMARK:
            if (s->u.mark.group_id >= 0 || s->u.mark.group_id == BREGEX_PRIV_MARK_ATOMIC) {
                return br_check_anchored_dfs(re, s->next, visited);
            }
            return false;
        case BR_STATE_ENDMARK:
        case BR_STATE_JUMP:
            return br_check_anchored_dfs(re, s->next, visited);
        case BR_STATE_ALT:
            return br_check_anchored_dfs(re, s->next, visited) &&
                   br_check_anchored_dfs(re, s->u.alt.alt, visited);
        default:
            return false;
    }
}

static void br_create_startmap(bregex_t *re) {
    memset(re->startmap, 0, 32u);
    re->can_be_null = false;
    re->has_startmap = false;
    re->anchored_start = false;
    if (re->num_states == 0) return;

    uint8_t *visited = (uint8_t *)calloc(re->num_states, 1u);
    if (!visited) return;

    bool all_chars = false;
    br_build_startmap_dfs(re, re->start_state, visited, &re->can_be_null, &all_chars);
    if (!re->can_be_null && !all_chars) {
        re->has_startmap = true;
    }

    memset(visited, 0, re->num_states);
    re->anchored_start = br_check_anchored_dfs(re, re->start_state, visited);
    free(visited);
}

/* -------------------------------------------------------------------------
 * Public Compilation & Introspection API
 * ------------------------------------------------------------------------- */
BREGEX_API bregex_t *bregex_compile(
    const char             *pattern,
    bregex_syntax_option_t  flags,
    bregex_error_t         *out_err,
    size_t                 *out_err_offset)
{
    if (!pattern) {
        if (out_err) *out_err = BREGEX_ERR_BAD_PATTERN;
        if (out_err_offset) *out_err_offset = 0;
        return NULL;
    }
    return bregex_compile_n(pattern, strlen(pattern), flags, out_err, out_err_offset);
}

BREGEX_API bregex_t *bregex_compile_n(
    const char             *pattern,
    size_t                  pattern_len,
    bregex_syntax_option_t  flags,
    bregex_error_t         *out_err,
    size_t                 *out_err_offset)
{
    if (!pattern) {
        if (out_err) *out_err = BREGEX_ERR_BAD_PATTERN;
        if (out_err_offset) *out_err_offset = 0;
        return NULL;
    }

    bregex_t *re = (bregex_t *)calloc(1, sizeof(bregex_t));
    if (!re) {
        if (out_err) *out_err = BREGEX_ERR_SPACE;
        if (out_err_offset) *out_err_offset = 0;
        return NULL;
    }

    re->pattern_str = (char *)malloc(pattern_len + 1u);
    if (!re->pattern_str) {
        free(re);
        if (out_err) *out_err = BREGEX_ERR_SPACE;
        if (out_err_offset) *out_err_offset = 0;
        return NULL;
    }
    memcpy(re->pattern_str, pattern, pattern_len);
    re->pattern_str[pattern_len] = '\0';
    re->pattern_len = pattern_len;
    re->flags = flags;
    re->grammar = flags & BREGEX_GRAMMAR_MASK;
    if (re->grammar > BREGEX_LITERAL) {
        bregex_free(re);
        if (out_err) *out_err = BREGEX_ERR_BAD_PATTERN;
        if (out_err_offset) *out_err_offset = 0;
        return NULL;
    }
    re->is_posix = (re->grammar == BREGEX_BASIC ||
                    re->grammar == BREGEX_EXTENDED ||
                    re->grammar == BREGEX_AWK ||
                    re->grammar == BREGEX_GREP ||
                    re->grammar == BREGEX_EGREP);

    br_parser_t p;
    memset(&p, 0, sizeof(p));
    p.re = re;
    p.pat = pattern;
    p.len = pattern_len;
    p.pos = 0;
    if (flags & BREGEX_ICASE)    p.mods |= BREGEX_PRIV_MOD_ICASE;
    if (flags & BREGEX_NO_MOD_M) p.mods |= BREGEX_PRIV_MOD_NO_M;
    if ((flags & BREGEX_MOD_S) && !(flags & BREGEX_NO_MOD_S)) p.mods |= BREGEX_PRIV_MOD_S;
    if (flags & BREGEX_MOD_X)    p.mods |= BREGEX_PRIV_MOD_X;

    br_frag_t root;
    if (re->grammar == BREGEX_LITERAL) {
        if (pattern_len == 0 && (flags & BREGEX_NO_EMPTY_EXPRESSIONS)) {
            br_set_error(&p, BREGEX_ERR_BAD_PATTERN, 0);
            root.start = 0;
            root.tail = 0;
        } else if (pattern_len == 0) {
            root = br_frag_empty(&p);
        } else {
            uint32_t off = br_add_literal_bytes(&p, pattern, (uint32_t)pattern_len);
            uint32_t s = br_emit_state(&p, BR_STATE_LITERAL);
            if (p.err == BREGEX_OK) {
                re->states[s].u.lit.offset = off;
                re->states[s].u.lit.length = (uint32_t)pattern_len;
            }
            root = br_frag_single(s);
        }
    } else {
        root = br_parse_alternation(&p, false, false, 0);
        if (p.err == BREGEX_OK && p.pos < p.len) {
            /* Unconsumed closing ')' */
            br_set_error(&p, BREGEX_ERR_PAREN, p.pos);
        }
    }

    if (p.err == BREGEX_OK) {
        uint32_t match_s = br_emit_state(&p, BR_STATE_MATCH);
        if (p.err == BREGEX_OK) {
            re->states[root.tail].next = match_s;
            re->start_state = root.start;
        }
    }

    /* Validate numbered backreferences & conditions against total mark_count */
    if (p.err == BREGEX_OK) {
        for (size_t i = 0; i < p.num_group_fixups; ++i) {
            uint32_t si = p.group_fixup_states[i];
            const bregex_state_t *s = &re->states[si];
            uint32_t gid = (s->type == BR_STATE_BACKREF) ? s->u.backref.group_id : s->u.cond.group_id;
            if (gid == 0 || gid > re->mark_count) {
                br_set_error(&p, BREGEX_ERR_BACKREF, p.group_fixup_offsets[i]);
                break;
            }
        }
    }

    /* Resolve named backreferences & conditions */
    if (p.err == BREGEX_OK) {
        for (size_t i = 0; i < p.num_fixups; ++i) {
            br_backref_fixup_t *fx = &p.fixups[i];
            int found_idx = -1;
            for (size_t j = 0; j < re->num_named; ++j) {
                if (re->named_groups[j].name_len == fx->name_len &&
                    memcmp(re->named_groups[j].name, fx->name, fx->name_len) == 0) {
                    found_idx = (int)j;
                    break;
                }
            }
            if (found_idx < 0) {
                br_set_error(&p, BREGEX_ERR_BACKREF, fx->err_offset);
                break;
            }
            if (fx->is_cond) {
                re->states[fx->state_idx].u.cond_named.name_idx = (uint32_t)found_idx;
            } else {
                re->states[fx->state_idx].u.backref_named.name_idx = (uint32_t)found_idx;
            }
        }
    }

    for (size_t i = 0; i < p.num_fixups; ++i) {
        free(p.fixups[i].name);
    }
    free(p.fixups);
    free(p.group_fixup_states);
    free(p.group_fixup_offsets);

    if (p.err != BREGEX_OK) {
        if (out_err) *out_err = p.err;
        if (out_err_offset) *out_err_offset = p.err_offset;
        bregex_free(re);
        return NULL;
    }

    br_optimize_states(re);
    br_create_startmap(re);

    if (out_err) *out_err = BREGEX_OK;
    if (out_err_offset) *out_err_offset = 0;
    return re;
}

BREGEX_API void bregex_free(bregex_t *re) {
    if (!re) return;
    free(re->pattern_str);
    free(re->states);
    free(re->lit_pool);
    free(re->sets);
    for (size_t i = 0; i < re->num_named; ++i) {
        free(re->named_groups[i].name);
    }
    free(re->named_groups);
    free(re);
}

BREGEX_API size_t bregex_mark_count(const bregex_t *re) {
    return re ? re->mark_count : 0;
}

BREGEX_API bregex_syntax_option_t bregex_flags(const bregex_t *re) {
    return re ? re->flags : 0;
}

BREGEX_API bool bregex_empty(const bregex_t *re) {
    return !re || re->num_states == 0;
}

BREGEX_API const char *bregex_str(const bregex_t *re, size_t *out_len) {
    if (!re) {
        if (out_len) *out_len = 0;
        return NULL;
    }
    if (out_len) *out_len = re->pattern_len;
    return re->pattern_str;
}

BREGEX_API int bregex_named_group_index_n(const bregex_t *re, const char *name, size_t name_len) {
    if (!re || !name) return -1;
    for (size_t i = 0; i < re->num_named; ++i) {
        if (re->named_groups[i].name_len == name_len &&
            memcmp(re->named_groups[i].name, name, name_len) == 0) {
            return (int)re->named_groups[i].group_id;
        }
    }
    return -1;
}

BREGEX_API int bregex_named_group_index(const bregex_t *re, const char *name) {
    if (!name) return -1;
    return bregex_named_group_index_n(re, name, strlen(name));
}

BREGEX_API void bregex_set_max_states(bregex_t *re, size_t max_states) {
    if (re) re->max_states = max_states;
}
