/*
 * bregex.h - Pure C Regular Expression Library modeled on Boost.Regex
 *
 * Mirrors Boost.Regex's architecture and feature set in pure C11:
 *   - Arena-compiled state machine (re_syntax_base states + 256-bit startmap)
 *   - Non-recursive explicit-stack backtracking VM (perl_matcher_non_recursive)
 *   - POSIX leftmost-longest matching mode for BRE/ERE/awk/grep/egrep/sed
 *   - Partial matching (match_partial) for streaming / incremental input
 *   - Captures, named groups, backreferences, lookahead & fixed-branch lookbehind,
 *     atomic groups, possessive/lazy/greedy quantifiers, conditionals, branch
 *     reset (?|...), \K, \G, \Q...\E, inline (?imsx-imsx), backtracking verbs
 *   - match_results, regex_match, regex_search, regex_replace (Perl/Boost/Sed/Literal),
 *     regex_iterator, regex_token_iterator, and POSIX regcomp/regexec compatibility.
 */

#ifndef BREGEX_H_INCLUDED
#define BREGEX_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 *   - Define BREGEX_STATIC before including single_header/bregex.h for
 *     private static functions in a single translation unit.
 *   - Shared library builds define BREGEX_SHARED_BUILD.
 * ------------------------------------------------------------------------- */
#ifndef BREGEX_API
#  if defined(BREGEX_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BREGEX_API static __attribute__((unused))
#    else
#      define BREGEX_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BREGEX_SHARED_BUILD)
#      define BREGEX_API __declspec(dllexport)
#    elif defined(BREGEX_SHARED)
#      define BREGEX_API __declspec(dllimport)
#    else
#      define BREGEX_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BREGEX_API __attribute__((visibility("default")))
#  else
#    define BREGEX_API
#  endif
#endif

/* -------------------------------------------------------------------------
 * Error Codes (mirrors boost::regex_constants::error_type)
 * ------------------------------------------------------------------------- */
typedef enum bregex_error {
    BREGEX_OK = 0,
    BREGEX_ERR_COLLATE,      /* Invalid collating element [[.name.]]       */
    BREGEX_ERR_CTYPE,        /* Invalid character class name [[:name:]]    */
    BREGEX_ERR_ESCAPE,       /* Invalid or trailing escape sequence        */
    BREGEX_ERR_BACKREF,      /* Backreference to non-existent sub-expr     */
    BREGEX_ERR_BRACK,        /* Unmatched '[' or ']'                       */
    BREGEX_ERR_PAREN,        /* Unmatched '(' or ')'                       */
    BREGEX_ERR_BRACE,        /* Unmatched '{' or '}'                       */
    BREGEX_ERR_BADBRACE,     /* Invalid range inside '{n,m}'               */
    BREGEX_ERR_RANGE,        /* Invalid character range e.g. '[z-a]'       */
    BREGEX_ERR_SPACE,        /* Out of memory                              */
    BREGEX_ERR_BADREPEAT,    /* Quantifier not preceded by valid atom      */
    BREGEX_ERR_COMPLEXITY,   /* Match complexity exceeded safety threshold */
    BREGEX_ERR_STACK,        /* VM backtracking stack limit exceeded       */
    BREGEX_ERR_BAD_PATTERN   /* Unspecified syntax / lookbehind error      */
} bregex_error_t;

/* -------------------------------------------------------------------------
 * Syntax Options (mirrors boost::regex_constants::syntax_option_type)
 * Note: Just like Boost.Regex, multiline (^/$ match line breaks) is ON by
 * default in Perl/ECMAScript mode unless BREGEX_NO_MOD_M is set, while
 * dot-all (. matches \n) is OFF by default unless BREGEX_MOD_S is set.
 * ------------------------------------------------------------------------- */
typedef uint32_t bregex_syntax_option_t;

#define BREGEX_GRAMMAR_MASK          0x000000FFu
#define BREGEX_PERL                  0x00000000u
#define BREGEX_NORMAL                BREGEX_PERL
#define BREGEX_ECMASCRIPT            BREGEX_PERL
#define BREGEX_JAVASCRIPT            BREGEX_PERL
#define BREGEX_BASIC                 0x00000001u
#define BREGEX_SED                   BREGEX_BASIC
#define BREGEX_EXTENDED              0x00000002u
#define BREGEX_AWK                   0x00000003u
#define BREGEX_GREP                  0x00000004u
#define BREGEX_EGREP                 0x00000005u
#define BREGEX_LITERAL               0x00000006u

#define BREGEX_ICASE                 (1u << 8)   /* Case-insensitive                 */
#define BREGEX_NOSUBS                (1u << 9)   /* Do not store numbered captures   */
#define BREGEX_OPTIMIZE              (1u << 10)  /* Build startmap optimizations     */
#define BREGEX_COLLATE               (1u << 11)  /* Locale/ASCII range collation     */
#define BREGEX_NO_MOD_M              (1u << 12)  /* ^ and $ match buffer ends only   */
#define BREGEX_MOD_S                 (1u << 13)  /* . matches newline ('\n')         */
#define BREGEX_NO_MOD_S              (1u << 14)  /* Force . to NOT match '\n'        */
#define BREGEX_MOD_X                 (1u << 15)  /* Free-spacing & '#' comments      */
#define BREGEX_NO_EMPTY_EXPRESSIONS  (1u << 16)  /* Disallow empty pattern / branch  */

/* -------------------------------------------------------------------------
 * Match & Format Flags (mirrors boost::regex_constants::match_flag_type)
 * ------------------------------------------------------------------------- */
typedef uint32_t bregex_match_flag_t;

#define BREGEX_MATCH_DEFAULT         0x00000000u
#define BREGEX_MATCH_NOT_BOL         (1u << 0)   /* Start is not beginning-of-line   */
#define BREGEX_MATCH_NOT_EOL         (1u << 1)   /* End is not end-of-line           */
#define BREGEX_MATCH_NOT_BOW         (1u << 2)   /* Start is not beginning-of-word   */
#define BREGEX_MATCH_NOT_EOW         (1u << 3)   /* End is not end-of-word           */
#define BREGEX_MATCH_ANY             (1u << 4)   /* Any match acceptable (no POSIX longest) */
#define BREGEX_MATCH_NOT_NULL        (1u << 5)   /* Do not allow empty (0-len) match */
#define BREGEX_MATCH_CONTINUOUS      (1u << 6)   /* Match must begin at search start */
#define BREGEX_MATCH_PARTIAL         (1u << 7)   /* Enable Boost partial prefix match*/
#define BREGEX_MATCH_PREV_AVAIL      (1u << 8)   /* *(first - 1) is valid context    */
#define BREGEX_MATCH_NOT_DOT_NEWLINE (1u << 9)   /* '.' does not match '\n'          */
#define BREGEX_MATCH_NOT_DOT_NULL    (1u << 10)  /* '.' does not match '\0'          */
#define BREGEX_MATCH_SINGLE_LINE     (1u << 11)  /* '^'/'$' only match buffer bounds */

/* Formatting flags for bregex_results_format / bregex_replace */
#define BREGEX_FORMAT_PERL           0x00000000u /* Default Perl + Boost ?Ntrue:false*/
#define BREGEX_FORMAT_DEFAULT        BREGEX_FORMAT_PERL
#define BREGEX_FORMAT_SED            (1u << 16)  /* Sed '&' and '\1'..'\9'           */
#define BREGEX_FORMAT_LITERAL        (1u << 17)  /* Treat format string literally    */
#define BREGEX_FORMAT_NO_COPY        (1u << 18)  /* Omit non-matching text           */
#define BREGEX_FORMAT_FIRST_ONLY     (1u << 19)  /* Replace first occurrence only    */

/* -------------------------------------------------------------------------
 * Core Data Structures
 *   - bregex_t            <=> boost::regex / boost::basic_regex<char>
 *   - bregex_sub_match_t  <=> boost::csub_match / boost::sub_match<const char*>
 *   - bregex_match_results_t <=> boost::cmatch / boost::match_results<const char*>
 * ------------------------------------------------------------------------- */
typedef struct bregex bregex_t;

typedef struct bregex_sub_match {
    const char *first;
    const char *second;
    bool        matched;
} bregex_sub_match_t;

typedef struct bregex_match_results {
    bregex_sub_match_t *subs;        /* subs[0] = whole match, subs[1..N] = captures */
    size_t              size;        /* 1 + mark_count when ready, 0 when empty      */
    size_t              capacity;    /* Allocated slots in subs                      */
    bregex_sub_match_t  prefix;      /* Text preceding match ($`)                    */
    bregex_sub_match_t  suffix;      /* Text following match ($')                    */
    const char         *base;        /* Base of searched input sequence              */
    bool                ready;       /* True once populated by match/search          */
    bool                is_partial;  /* True when BREGEX_MATCH_PARTIAL matched prefix*/
    bregex_error_t      last_error;  /* BREGEX_OK, or runtime BREGEX_ERR_COMPLEXITY  */
} bregex_match_results_t;

/* -------------------------------------------------------------------------
 * Compilation & Introspection (boost::basic_regex)
 * ------------------------------------------------------------------------- */
BREGEX_API bregex_t *bregex_compile(
    const char             *pattern,
    bregex_syntax_option_t  flags,
    bregex_error_t         *out_err,
    size_t                 *out_err_offset);

BREGEX_API bregex_t *bregex_compile_n(
    const char             *pattern,
    size_t                  pattern_len,
    bregex_syntax_option_t  flags,
    bregex_error_t         *out_err,
    size_t                 *out_err_offset);

BREGEX_API void                   bregex_free(bregex_t *re);
BREGEX_API size_t                 bregex_mark_count(const bregex_t *re);
BREGEX_API bregex_syntax_option_t bregex_flags(const bregex_t *re);
BREGEX_API bool                   bregex_empty(const bregex_t *re);
BREGEX_API const char            *bregex_str(const bregex_t *re, size_t *out_len);
BREGEX_API int                    bregex_named_group_index(const bregex_t *re, const char *name);
BREGEX_API int                    bregex_named_group_index_n(const bregex_t *re, const char *name, size_t name_len);
BREGEX_API void                   bregex_set_max_states(bregex_t *re, size_t max_states);
BREGEX_API const char            *bregex_error_string(bregex_error_t err);

/* -------------------------------------------------------------------------
 * sub_match & match_results Helpers (boost::sub_match / boost::match_results)
 * ------------------------------------------------------------------------- */
BREGEX_API void   bregex_results_init(bregex_match_results_t *m);
BREGEX_API void   bregex_results_free(bregex_match_results_t *m);
BREGEX_API size_t bregex_results_size(const bregex_match_results_t *m);
BREGEX_API bool   bregex_results_empty(const bregex_match_results_t *m);

BREGEX_API size_t                    bregex_sub_length(const bregex_sub_match_t *sub);
BREGEX_API char                     *bregex_sub_str(const bregex_sub_match_t *sub);
BREGEX_API size_t                    bregex_sub_copy(const bregex_sub_match_t *sub, char *buf, size_t buf_size);
BREGEX_API int                       bregex_sub_compare(const bregex_sub_match_t *sub, const char *cstr);

BREGEX_API const bregex_sub_match_t *bregex_results_get(const bregex_match_results_t *m, size_t index);
BREGEX_API const bregex_sub_match_t *bregex_results_named(const bregex_match_results_t *m, const bregex_t *re, const char *name);
BREGEX_API size_t                    bregex_results_length(const bregex_match_results_t *m, size_t index);
BREGEX_API ptrdiff_t                 bregex_results_position(const bregex_match_results_t *m, size_t index);
BREGEX_API char                     *bregex_results_str(const bregex_match_results_t *m, size_t index);

/* Format a match_results using Perl/Boost, Sed, or Literal replacement syntax.
 * Returns a newly malloc'd NUL-terminated string (caller frees with free()),
 * and optionally stores exact byte length in *out_len. */
BREGEX_API char *bregex_results_format(
    const bregex_match_results_t *m,
    const bregex_t               *re,
    const char                   *fmt,
    bregex_match_flag_t           flags,
    size_t                       *out_len);

BREGEX_API char *bregex_results_format_n(
    const bregex_match_results_t *m,
    const bregex_t               *re,
    const char                   *fmt,
    size_t                        fmt_len,
    bregex_match_flag_t           flags,
    size_t                       *out_len);

/* -------------------------------------------------------------------------
 * Core Matching, Searching & Replacement Algorithms
 *   - bregex_match   <=> boost::regex_match
 *   - bregex_search  <=> boost::regex_search
 *   - bregex_replace <=> boost::regex_replace
 * ------------------------------------------------------------------------- */
BREGEX_API bool bregex_match(
    const bregex_t         *re,
    const char             *str,
    bregex_match_results_t *out_results, /* Optional (may be NULL) */
    bregex_match_flag_t     flags);

BREGEX_API bool bregex_match_n(
    const bregex_t         *re,
    const char             *str,
    size_t                  len,
    bregex_match_results_t *out_results, /* Optional (may be NULL) */
    bregex_match_flag_t     flags);

BREGEX_API bool bregex_search(
    const bregex_t         *re,
    const char             *str,
    bregex_match_results_t *out_results, /* Optional (may be NULL) */
    bregex_match_flag_t     flags);

BREGEX_API bool bregex_search_n(
    const bregex_t         *re,
    const char             *str,
    size_t                  len,
    bregex_match_results_t *out_results, /* Optional (may be NULL) */
    bregex_match_flag_t     flags);

/* Range search with explicit base pointer (for \G, lookbehind, match_prev_avail) */
BREGEX_API bool bregex_search_range(
    const bregex_t         *re,
    const char             *base,
    const char             *first,
    const char             *last,
    bregex_match_results_t *out_results,
    bregex_match_flag_t     flags);

/* Returns newly malloc'd string (caller frees with free()), or NULL on OOM. */
BREGEX_API char *bregex_replace(
    const bregex_t     *re,
    const char         *str,
    const char         *fmt,
    bregex_match_flag_t flags,
    size_t             *out_len);

BREGEX_API char *bregex_replace_n(
    const bregex_t     *re,
    const char         *str,
    size_t              str_len,
    const char         *fmt,
    size_t              fmt_len,
    bregex_match_flag_t flags,
    size_t             *out_len);

/* -------------------------------------------------------------------------
 * Iterators (boost::cregex_iterator & boost::cregex_token_iterator)
 * ------------------------------------------------------------------------- */
typedef struct bregex_iterator {
    const bregex_t        *re;
    const char            *base;
    const char            *cur;
    const char            *end;
    bregex_match_flag_t    flags;
    bregex_match_results_t results;
    bool                   started;
    bool                   exhausted;
} bregex_iterator_t;

BREGEX_API void                          bregex_iter_init(bregex_iterator_t *it, const bregex_t *re, const char *str, bregex_match_flag_t flags);
BREGEX_API void                          bregex_iter_init_n(bregex_iterator_t *it, const bregex_t *re, const char *str, size_t len, bregex_match_flag_t flags);
BREGEX_API bool                          bregex_iter_next(bregex_iterator_t *it);
BREGEX_API const bregex_match_results_t *bregex_iter_current(const bregex_iterator_t *it);
BREGEX_API void                          bregex_iter_free(bregex_iterator_t *it);

typedef struct bregex_token_iterator {
    bregex_iterator_t  iter;
    int               *subs;
    size_t             num_subs;
    size_t             sub_idx;
    const char        *last_end;
    bregex_sub_match_t current;
    bool               has_current_match;
    bool               trailing_emitted;
    bool               done;
} bregex_token_iterator_t;

/* Pass submatch = -1 to split on delimiter matches, 0 for whole matches, >0 for group N. */
BREGEX_API bool bregex_token_iter_init(
    bregex_token_iterator_t *it,
    const bregex_t          *re,
    const char              *str,
    const int               *submatches,
    size_t                   num_submatches,
    bregex_match_flag_t      flags);

BREGEX_API bool bregex_token_iter_init_n(
    bregex_token_iterator_t *it,
    const bregex_t          *re,
    const char              *str,
    size_t                   len,
    const int               *submatches,
    size_t                   num_submatches,
    bregex_match_flag_t      flags);

BREGEX_API bool                      bregex_token_iter_next(bregex_token_iterator_t *it);
BREGEX_API const bregex_sub_match_t *bregex_token_iter_current(const bregex_token_iterator_t *it);
BREGEX_API void                      bregex_token_iter_free(bregex_token_iterator_t *it);

/* -------------------------------------------------------------------------
 * POSIX C API Compatibility Layer (mirrors Boost <boost/cregex.hpp>)
 * ------------------------------------------------------------------------- */
typedef ptrdiff_t bregex_regoff_t;

typedef struct bregex_posix_regex {
    size_t re_nsub;
    void  *re_guts;
    int    internal_cflags;
} bregex_posix_regex_t;

typedef struct bregex_regmatch {
    bregex_regoff_t rm_so;
    bregex_regoff_t rm_eo;
} bregex_regmatch_t;

/* cflags for bregex_regcomp */
#define BREG_BASIC      0x0000
#define BREG_EXTENDED   0x0001
#define BREG_ICASE      0x0002
#define BREG_NOSUB      0x0004
#define BREG_NEWLINE    0x0008
#define BREG_NOSPEC     0x0010
#define BREG_PERL       0x0020
#define BREG_AWK        0x0040
#define BREG_GREP       0x0080
#define BREG_EGREP      0x0100

/* eflags for bregex_regexec */
#define BREG_NOTBOL     0x0001
#define BREG_NOTEOL     0x0002
#define BREG_STARTEND   0x0004

/* POSIX error return codes */
#define BREG_NOERROR    0
#define BREG_NOMATCH    1
#define BREG_BADPAT     2
#define BREG_ECOLLATE   3
#define BREG_ECTYPE     4
#define BREG_EESCAPE    5
#define BREG_ESUBREG    6
#define BREG_EBRACK     7
#define BREG_EPAREN     8
#define BREG_EBRACE     9
#define BREG_BADBR      10
#define BREG_ERANGE     11
#define BREG_ESPACE     12
#define BREG_BADRPT     13

BREGEX_API int    bregex_regcomp(bregex_posix_regex_t *preg, const char *pattern, int cflags);
BREGEX_API int    bregex_regexec(const bregex_posix_regex_t *preg, const char *string, size_t nmatch, bregex_regmatch_t pmatch[], int eflags);
BREGEX_API size_t bregex_regerror(int errcode, const bregex_posix_regex_t *preg, char *errbuf, size_t errbuf_size);
BREGEX_API void   bregex_regfree(bregex_posix_regex_t *preg);

#ifdef __cplusplus
}
#endif

#endif /* BREGEX_H_INCLUDED */
