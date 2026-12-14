/*
 * bregex_posix.c - POSIX regcomp/regexec/regerror/regfree C API wrapper
 *
 * Mirrors Boost.Regex <boost/cregex.hpp> & posix_api.cpp
 */

#include "bregex_internal.h"

static int br_map_error_to_posix(bregex_error_t err) {
    switch (err) {
        case BREGEX_OK:             return BREG_NOERROR;
        case BREGEX_ERR_COLLATE:    return BREG_ECOLLATE;
        case BREGEX_ERR_CTYPE:      return BREG_ECTYPE;
        case BREGEX_ERR_ESCAPE:     return BREG_EESCAPE;
        case BREGEX_ERR_BACKREF:    return BREG_ESUBREG;
        case BREGEX_ERR_BRACK:      return BREG_EBRACK;
        case BREGEX_ERR_PAREN:      return BREG_EPAREN;
        case BREGEX_ERR_BRACE:      return BREG_EBRACE;
        case BREGEX_ERR_BADBRACE:   return BREG_BADBR;
        case BREGEX_ERR_RANGE:      return BREG_ERANGE;
        case BREGEX_ERR_SPACE:      return BREG_ESPACE;
        case BREGEX_ERR_BADREPEAT:  return BREG_BADRPT;
        case BREGEX_ERR_COMPLEXITY:
        case BREGEX_ERR_STACK:      return BREG_ESPACE;
        case BREGEX_ERR_BAD_PATTERN:
        default:                    return BREG_BADPAT;
    }
}

BREGEX_API int bregex_regcomp(bregex_posix_regex_t *preg, const char *pattern, int cflags) {
    if (!preg || !pattern) return BREG_BADPAT;
    memset(preg, 0, sizeof(*preg));

    bregex_syntax_option_t sflags = 0;
    if (cflags & BREG_NOSPEC) {
        sflags = BREGEX_LITERAL;
    } else if (cflags & BREG_PERL) {
        sflags = BREGEX_PERL;
    } else if (cflags & BREG_AWK) {
        sflags = BREGEX_AWK;
    } else if (cflags & BREG_EGREP) {
        sflags = BREGEX_EGREP;
    } else if (cflags & BREG_GREP) {
        sflags = BREGEX_GREP;
    } else if (cflags & BREG_EXTENDED) {
        sflags = BREGEX_EXTENDED;
    } else {
        sflags = BREGEX_BASIC;
    }

    if (cflags & BREG_ICASE) {
        sflags |= BREGEX_ICASE;
    }
    if (cflags & BREG_NOSUB) {
        sflags |= BREGEX_NOSUBS;
    }

    if (cflags & BREG_NEWLINE) {
        sflags |= BREGEX_NO_MOD_S;
    } else if (!(cflags & BREG_PERL)) {
        /* Standard IEEE POSIX: without REG_NEWLINE, '.' matches '\n' and '^'/'$'
         * match only at buffer start/end. */
        sflags |= (BREGEX_MOD_S | BREGEX_NO_MOD_M);
    }

    bregex_error_t err = BREGEX_OK;
    bregex_t *re = bregex_compile(pattern, sflags, &err, NULL);
    if (!re) {
        return br_map_error_to_posix(err);
    }

    preg->re_nsub = re->mark_count;
    preg->re_guts = (void *)re;
    preg->internal_cflags = cflags;
    return BREG_NOERROR;
}

BREGEX_API int bregex_regexec(
    const bregex_posix_regex_t *preg,
    const char                 *string,
    size_t                      nmatch,
    bregex_regmatch_t           pmatch[],
    int                         eflags)
{
    if (!preg || !preg->re_guts || !string) return BREG_BADPAT;
    const bregex_t *re = (const bregex_t *)preg->re_guts;

    const char *first = string;
    const char *last  = NULL;
    if (eflags & BREG_STARTEND) {
        if (!pmatch || pmatch[0].rm_so < 0 || pmatch[0].rm_eo < pmatch[0].rm_so) {
            return BREG_BADPAT;
        }
        first = string + pmatch[0].rm_so;
        last  = string + pmatch[0].rm_eo;
    } else {
        last = string + strlen(string);
    }

    bregex_match_flag_t mflags = BREGEX_MATCH_DEFAULT;
    if (eflags & BREG_NOTBOL) mflags |= BREGEX_MATCH_NOT_BOL;
    if (eflags & BREG_NOTEOL) mflags |= BREGEX_MATCH_NOT_EOL;
    if ((eflags & BREG_STARTEND) && first > string) {
        mflags |= BREGEX_MATCH_PREV_AVAIL;
    }
    if (preg->internal_cflags & BREG_NEWLINE) {
        mflags |= BREGEX_MATCH_NOT_DOT_NEWLINE;
    }

    bool want_subs = !(preg->internal_cflags & BREG_NOSUB) && (nmatch > 0) && (pmatch != NULL);
    bregex_match_results_t res;
    bregex_results_init(&res);

    bool ok = bregex_exec_internal(re, string, first, last, false, want_subs ? &res : NULL, mflags);
    if (!ok) {
        int code = (res.last_error != BREGEX_OK) ? br_map_error_to_posix(res.last_error) : BREG_NOMATCH;
        bregex_results_free(&res);
        return code;
    }

    if (want_subs) {
        for (size_t i = 0; i < nmatch; ++i) {
            if (i < res.size && res.subs[i].matched) {
                pmatch[i].rm_so = (bregex_regoff_t)(res.subs[i].first - string);
                pmatch[i].rm_eo = (bregex_regoff_t)(res.subs[i].second - string);
            } else {
                pmatch[i].rm_so = -1;
                pmatch[i].rm_eo = -1;
            }
        }
    }

    bregex_results_free(&res);
    return BREG_NOERROR;
}

BREGEX_API size_t bregex_regerror(
    int                        errcode,
    const bregex_posix_regex_t *preg,
    char                      *errbuf,
    size_t                     errbuf_size)
{
    (void)preg;
    const char *msg = "Unknown POSIX regex error";
    switch (errcode) {
        case BREG_NOERROR:  msg = "No error"; break;
        case BREG_NOMATCH:  msg = "No match"; break;
        case BREG_BADPAT:   msg = "Invalid regular expression"; break;
        case BREG_ECOLLATE: msg = "Invalid collating element"; break;
        case BREG_ECTYPE:   msg = "Invalid character class"; break;
        case BREG_EESCAPE:  msg = "Trailing backslash or invalid escape"; break;
        case BREG_ESUBREG:  msg = "Invalid backreference number"; break;
        case BREG_EBRACK:   msg = "Unmatched '[' or ']'"; break;
        case BREG_EPAREN:   msg = "Unmatched '(' or ')'"; break;
        case BREG_EBRACE:   msg = "Unmatched '{' or '}'"; break;
        case BREG_BADBR:    msg = "Invalid content of '{...}'"; break;
        case BREG_ERANGE:   msg = "Invalid range end"; break;
        case BREG_ESPACE:   msg = "Out of memory or complexity limit exceeded"; break;
        case BREG_BADRPT:   msg = "Invalid preceding regular expression"; break;
        default:            break;
    }
    size_t full_len = strlen(msg) + 1u;
    if (errbuf && errbuf_size > 0) {
        size_t copy_len = (full_len - 1u < errbuf_size - 1u) ? (full_len - 1u) : (errbuf_size - 1u);
        memcpy(errbuf, msg, copy_len);
        errbuf[copy_len] = '\0';
    }
    return full_len;
}

BREGEX_API void bregex_regfree(bregex_posix_regex_t *preg) {
    if (!preg) return;
    bregex_free((bregex_t *)preg->re_guts);
    preg->re_guts = NULL;
    preg->re_nsub = 0;
}
