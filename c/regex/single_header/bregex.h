/*
 * single_header/bregex.h - Single-Header Pure C Boost.Regex Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BREGEX_IMPLEMENTATION
 *       #include "bregex.h"
 *     In all other files:
 *       #include "bregex.h"
 *
 *   Option B (Pure header-only / static inline-able in single TU):
 *       #define BREGEX_HEADER_ONLY
 *       #include "bregex.h"
 */
#ifdef BREGEX_HEADER_ONLY
#  ifndef BREGEX_STATIC
#    define BREGEX_STATIC
#  endif
#  ifndef BREGEX_IMPLEMENTATION
#    define BREGEX_IMPLEMENTATION
#  endif
#endif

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

#ifdef BREGEX_IMPLEMENTATION
#ifndef BREGEX_IMPLEMENTATION_INCLUDED
#define BREGEX_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BREGEX_AMALGAMATED 1

/* --- Begin bregex_internal.h --- */
/*
 * bregex_internal.h - Internal state machine & helper definitions
 *
 * Mirrors Boost.Regex internal headers:
 *   - boost/regex/v5/states.hpp (re_syntax_base, syntax_element_type)
 *   - boost/regex/v5/basic_regex_creator.hpp (arena + startmap)
 *   - boost/regex/v5/perl_matcher_non_recursive.hpp (saved_state VM)
 */

#ifndef BREGEX_INTERNAL_H_INCLUDED
#define BREGEX_INTERNAL_H_INCLUDED

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef BREGEX_INTERNAL
#  if defined(BREGEX_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BREGEX_INTERNAL static __attribute__((unused))
#    else
#      define BREGEX_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BREGEX_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BREGEX_INTERNAL
#  endif
#endif

#define BREGEX_PRIV_NO_STATE   UINT32_MAX
#define BREGEX_PRIV_REP_INF    UINT32_MAX

/* Special negative group_id markers on BR_STATE_STARTMARK / BR_STATE_ENDMARK
 * (directly modeled on Boost.Regex re_brace::index conventions) */
#define BREGEX_PRIV_MARK_NONCAP         0
#define BREGEX_PRIV_MARK_POS_LOOKAHEAD (-1)
#define BREGEX_PRIV_MARK_NEG_LOOKAHEAD (-2)
#define BREGEX_PRIV_MARK_ATOMIC        (-3)
#define BREGEX_PRIV_MARK_POS_LOOKBEHIND (-4)
#define BREGEX_PRIV_MARK_NEG_LOOKBEHIND (-5)

/* Inline active modifier bitmask stored per state */
#define BREGEX_PRIV_MOD_ICASE  (1u << 0)
#define BREGEX_PRIV_MOD_NO_M   (1u << 1)  /* ^ and $ only match buffer start/end */
#define BREGEX_PRIV_MOD_S      (1u << 2)  /* . matches '\n'                      */
#define BREGEX_PRIV_MOD_X      (1u << 3)  /* Free-spacing / comments (parser)    */

/* State opcodes (mirrors boost::re_detail::syntax_element_type) */
typedef enum bregex_state_type {
    BR_STATE_MATCH = 0,
    BR_STATE_STARTMARK,
    BR_STATE_ENDMARK,
    BR_STATE_LITERAL,
    BR_STATE_WILD,
    BR_STATE_SET,
    BR_STATE_ALT,
    BR_STATE_JUMP,
    BR_STATE_REP,
    BR_STATE_REP_LOOP,
    BR_STATE_BACKREF,
    BR_STATE_BACKREF_NAMED,
    BR_STATE_COND_GROUP,
    BR_STATE_COND_NAMED,
    BR_STATE_START_LINE,
    BR_STATE_END_LINE,
    BR_STATE_BUFFER_START,
    BR_STATE_BUFFER_END,
    BR_STATE_SOFT_BUFFER_END,
    BR_STATE_WORD_BOUNDARY,
    BR_STATE_WITHIN_WORD,
    BR_STATE_WORD_START,
    BR_STATE_WORD_END,
    BR_STATE_RESTART_CONTINUE, /* \G */
    BR_STATE_KEEP,             /* \K */
    BR_STATE_BACKSTEP,         /* Fixed-length step backward for lookbehind */
    BR_STATE_VERB              /* (*FAIL), (*ACCEPT), (*PRUNE), (*SKIP), (*COMMIT) */
} bregex_state_type_t;

typedef enum bregex_verb_type {
    BR_VERB_FAIL = 0,
    BR_VERB_ACCEPT,
    BR_VERB_PRUNE,
    BR_VERB_SKIP,
    BR_VERB_COMMIT,
    BR_VERB_THEN
} bregex_verb_type_t;

typedef struct bregex_state {
    bregex_state_type_t type;
    uint32_t            next;
    uint32_t            mods; /* BR_MOD_* active at this state */
    union {
        struct {
            int32_t  group_id;    /* >0 capture, 0 non-cap, <0 lookaround/atomic */
            uint32_t end_state;   /* Matching ENDMARK state index                */
        } mark;
        struct {
            uint32_t offset;      /* Offset into lit_pool                        */
            uint32_t length;      /* Number of literal bytes                     */
        } lit;
        struct {
            uint32_t set_idx;     /* Index into sets[][32] bitmap pool           */
        } set;
        struct {
            uint32_t alt;         /* Secondary branch state index                */
        } alt;
        struct {
            uint32_t rep_id;      /* Repeater slot index 0..num_reps-1           */
            uint32_t min;         /* Minimum count                               */
            uint32_t max;         /* Maximum count (or BREGEX_PRIV_REP_INF)               */
            uint32_t body_start;  /* First state of quantified body              */
            uint32_t exit_state;  /* State after repetition completes            */
            uint32_t group_min;   /* First nested capture group_id (or 0)        */
            uint32_t group_max;   /* Last nested capture group_id (or 0)         */
            bool     greedy;      /* Greedy vs lazy (? quantifier suffix)        */
        } rep;
        struct {
            uint32_t rep_state;   /* Owning BR_STATE_REP state index             */
        } rep_loop;
        struct {
            uint32_t group_id;    /* 1-based capture index                       */
        } backref;
        struct {
            uint32_t name_idx;    /* Index into named_groups for name string     */
        } backref_named;
        struct {
            uint32_t group_id;    /* 1-based capture index tested                */
            uint32_t no_state;    /* Branch taken if unmatched (next = matched)  */
        } cond;
        struct {
            uint32_t name_idx;    /* Named capture tested                        */
            uint32_t no_state;    /* Branch taken if unmatched (next = matched)  */
        } cond_named;
        struct {
            uint32_t count;       /* Number of bytes to step backward            */
        } backstep;
        struct {
            bregex_verb_type_t verb;
        } verb;
    } u;
} bregex_state_t;

typedef struct bregex_named_group {
    char    *name;
    size_t   name_len;
    uint32_t group_id;
} bregex_named_group_t;

struct bregex {
    char                  *pattern_str;
    size_t                 pattern_len;
    bregex_syntax_option_t flags;
    uint32_t               grammar;
    bool                   is_posix;

    size_t                 mark_count;
    size_t                 num_reps;
    uint32_t               start_state;

    bregex_state_t        *states;
    uint32_t               num_states;
    uint32_t               cap_states;

    char                  *lit_pool;
    uint32_t               lit_len;
    uint32_t               lit_cap;

    uint8_t              (*sets)[32];
    uint32_t               num_sets;
    uint32_t               cap_sets;

    bregex_named_group_t  *named_groups;
    size_t                 num_named;
    size_t                 cap_named;

    /* Startmap & anchor optimizations (basic_regex_creator::create_startmap) */
    uint8_t                startmap[32];
    bool                   has_startmap;
    bool                   can_be_null;
    bool                   anchored_start;

    size_t                 max_states;
};

/* Dynamic byte buffer for formatting / replacement */
typedef struct bregex_strbuf {
    char  *data;
    size_t len;
    size_t cap;
    bool   oom;
} bregex_strbuf_t;

static inline unsigned char br_ascii_tolower(unsigned char c) {
    return (c >= 'A' && c <= 'Z') ? (unsigned char)(c + ('a' - 'A')) : c;
}

static inline unsigned char br_ascii_toupper(unsigned char c) {
    return (c >= 'a' && c <= 'z') ? (unsigned char)(c - ('a' - 'A')) : c;
}

static inline bool br_is_word_char(unsigned char c) {
    return (c >= 'a' && c <= 'z') ||
           (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') ||
           (c == '_');
}

static inline void br_set_bit(uint8_t map[32], unsigned char c) {
    map[c >> 3] = (uint8_t)(map[c >> 3] | (uint8_t)(1u << (c & 7u)));
}

static inline bool br_test_bit(const uint8_t map[32], unsigned char c) {
    return (map[c >> 3] & (uint8_t)(1u << (c & 7u))) != 0;
}

static inline void br_set_bit_icase(uint8_t map[32], unsigned char c, bool icase) {
    br_set_bit(map, c);
    if (icase) {
        br_set_bit(map, br_ascii_tolower(c));
        br_set_bit(map, br_ascii_toupper(c));
    }
}

BREGEX_INTERNAL void  bregex_priv_strbuf_init(bregex_strbuf_t *sb);
BREGEX_INTERNAL void  bregex_priv_strbuf_push(bregex_strbuf_t *sb, char c);
BREGEX_INTERNAL void  bregex_priv_strbuf_append(bregex_strbuf_t *sb, const char *s, size_t n);
BREGEX_INTERNAL char *bregex_priv_strbuf_detach(bregex_strbuf_t *sb, size_t *out_len);
BREGEX_INTERNAL void  bregex_priv_strbuf_free(bregex_strbuf_t *sb);

BREGEX_INTERNAL bool bregex_results_prepare(
    bregex_match_results_t *m,
    size_t                  num_subs,
    const char             *base);

/* Internal execution engine invoked by match, search, replace, iterators, posix */
BREGEX_INTERNAL bool bregex_exec_internal(
    const bregex_t         *re,
    const char             *base,
    const char             *search_first,
    const char             *search_last,
    bool                    require_full_match,
    bregex_match_results_t *out_results,
    bregex_match_flag_t     flags);

#endif /* BREGEX_INTERNAL_H_INCLUDED */
/* --- End bregex_internal.h --- */

/* --- Begin bregex_compile.c --- */
/*
 * bregex_compile.c - Regular expression parser, state-machine creator & optimizer
 *
 * Mirrors Boost.Regex:
 *   - basic_regex_parser (Perl/ECMAScript, POSIX ERE/BRE, awk, grep, egrep, literal)
 *   - basic_regex_creator (arena state emission, literal coalescing, jump shortcutting,
 *                          fixed-length lookbehind validation, 256-bit startmap)
 */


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
/* --- End bregex_compile.c --- */

/* --- Begin bregex_match.c --- */
/*
 * bregex_match.c - Non-recursive explicit-stack backtracking VM & match/search API
 *
 * Mirrors Boost.Regex:
 *   - boost/regex/v5/perl_matcher_non_recursive.hpp (explicit saved_state stack)
 *   - POSIX leftmost-longest matcher mode
 *   - Partial match tracking (BREGEX_MATCH_PARTIAL)
 *   - Complexity & stack-exhaustion protection (BREGEX_ERR_COMPLEXITY / BREGEX_ERR_STACK)
 */


#define BREGEX_PRIV_MAX_STACK_FRAMES  524288u
#define BREGEX_PRIV_DEFAULT_BASE_OPS  200000u
#define BREGEX_PRIV_DEFAULT_MAX_OPS   10000000u

typedef enum br_frame_type {
    BR_FRAME_NOP = 0,
    BR_FRAME_CHOICE,
    BR_FRAME_BARRIER,
    BR_FRAME_UNDO_OPEN,
    BR_FRAME_UNDO_CAPTURE,
    BR_FRAME_UNDO_REP,
    BR_FRAME_UNDO_KEEP
} br_frame_type_t;

typedef struct br_rep_slot {
    uint32_t    count;
    const char *iter_start;
} br_rep_slot_t;

typedef struct br_frame {
    br_frame_type_t type;
    union {
        struct {
            uint32_t    state;
            const char *pos;
            uint32_t    clear_gmin;
            uint32_t    clear_gmax;
            bool        is_alt; /* True for '|' branch, false for quantifier choice */
        } choice;
        struct {
            int32_t     mark_kind;       /* BREGEX_PRIV_MARK_ATOMIC / POS_LA / NEG_LA / POS_LB / NEG_LB */
            uint32_t    startmark_state; /* State index of opening STARTMARK                   */
            uint32_t    after_state;     /* State after matching ENDMARK                       */
            const char *origin_pos;      /* Cursor position when lookaround was entered        */
        } barrier;
        struct {
            uint32_t    gid;
            const char *old_open;
        } undo_open;
        struct {
            uint32_t           gid;
            bregex_sub_match_t old_sub;
        } undo_cap;
        struct {
            uint32_t      rep_id;
            br_rep_slot_t old_slot;
        } undo_rep;
        struct {
            const char *old_match_start;
        } undo_keep;
    } u;
} br_frame_t;

typedef struct br_vm {
    const bregex_t     *re;
    const char         *base;
    const char         *search_first;
    const char         *last;
    bregex_match_flag_t flags;
    bool                require_full;

    size_t              num_subs;     /* 1 + mark_count */
    bregex_sub_match_t *captures;     /* [0..mark_count] */
    const char        **open_ptrs;    /* [0..mark_count] */
    br_rep_slot_t      *reps;         /* [0..num_reps-1] */

    /* For POSIX leftmost-longest mode */
    bregex_sub_match_t *best_captures;
    bool                has_best;
    const char         *best_end;

    /* Explicit saved_state stack */
    br_frame_t         *stack;
    size_t              sp;
    size_t              stack_cap;

    /* Partial match tracking (BREGEX_MATCH_PARTIAL) */
    bool                track_partial;
    bool                found_partial;
    const char         *partial_start;

    /* Backtracking control verbs (*COMMIT), (*SKIP) */
    bool                verb_commit_abort;
    const char         *verb_skip_to;

    /* Complexity tracking */
    size_t              steps;
    size_t              max_steps;
    bregex_error_t      runtime_err;
} br_vm_t;

static bool br_vm_push(br_vm_t *vm, br_frame_t f) {
    if (vm->sp == vm->stack_cap) {
        if (vm->stack_cap >= BREGEX_PRIV_MAX_STACK_FRAMES) {
            vm->runtime_err = BREGEX_ERR_STACK;
            return false;
        }
        size_t new_cap = vm->stack_cap ? vm->stack_cap * 2u : 128u;
        if (new_cap > BREGEX_PRIV_MAX_STACK_FRAMES) new_cap = BREGEX_PRIV_MAX_STACK_FRAMES;
        br_frame_t *ns = (br_frame_t *)realloc(vm->stack, new_cap * sizeof(br_frame_t));
        if (!ns) {
            vm->runtime_err = BREGEX_ERR_SPACE;
            return false;
        }
        vm->stack = ns;
        vm->stack_cap = new_cap;
    }
    vm->stack[vm->sp++] = f;
    return true;
}

static bool br_push_choice_ex(br_vm_t *vm, uint32_t state, const char *pos, bool is_alt, uint32_t gmin, uint32_t gmax) {
    br_frame_t f;
    f.type = BR_FRAME_CHOICE;
    f.u.choice.state = state;
    f.u.choice.pos = pos;
    f.u.choice.clear_gmin = gmin;
    f.u.choice.clear_gmax = gmax;
    f.u.choice.is_alt = is_alt;
    return br_vm_push(vm, f);
}

static bool br_push_choice(br_vm_t *vm, uint32_t state, const char *pos, bool is_alt) {
    return br_push_choice_ex(vm, state, pos, is_alt, 0, 0);
}

static bool br_push_undo_cap(br_vm_t *vm, uint32_t gid) {
    br_frame_t f;
    f.type = BR_FRAME_UNDO_CAPTURE;
    f.u.undo_cap.gid = gid;
    f.u.undo_cap.old_sub = vm->captures[gid];
    return br_vm_push(vm, f);
}

static bool br_push_undo_open(br_vm_t *vm, uint32_t gid) {
    br_frame_t f;
    f.type = BR_FRAME_UNDO_OPEN;
    f.u.undo_open.gid = gid;
    f.u.undo_open.old_open = vm->open_ptrs[gid];
    return br_vm_push(vm, f);
}

static bool br_push_undo_rep(br_vm_t *vm, uint32_t rep_id) {
    br_frame_t f;
    f.type = BR_FRAME_UNDO_REP;
    f.u.undo_rep.rep_id = rep_id;
    f.u.undo_rep.old_slot = vm->reps[rep_id];
    return br_vm_push(vm, f);
}

/* Unwind stack until next active CHOICE or negative-lookaround BARRIER.
 * Returns true if execution should resume at (*out_state, *out_pos), false if exhausted. */
static bool br_vm_backtrack(br_vm_t *vm, uint32_t *out_state, const char **out_pos, const char **io_match_start) {
    while (vm->sp > 0) {
        br_frame_t f = vm->stack[--vm->sp];
        switch (f.type) {
            case BR_FRAME_NOP:
                break;
            case BR_FRAME_UNDO_OPEN:
                vm->open_ptrs[f.u.undo_open.gid] = f.u.undo_open.old_open;
                break;
            case BR_FRAME_UNDO_CAPTURE:
                vm->captures[f.u.undo_cap.gid] = f.u.undo_cap.old_sub;
                break;
            case BR_FRAME_UNDO_REP:
                vm->reps[f.u.undo_rep.rep_id] = f.u.undo_rep.old_slot;
                break;
            case BR_FRAME_UNDO_KEEP:
                *io_match_start = f.u.undo_keep.old_match_start;
                break;
            case BR_FRAME_CHOICE:
                *out_state = f.u.choice.state;
                *out_pos = f.u.choice.pos;
                if (f.u.choice.clear_gmin > 0) {
                    for (uint32_t g = f.u.choice.clear_gmin; g <= f.u.choice.clear_gmax; ++g) {
                        if (vm->captures[g].matched) {
                            if (!br_push_undo_cap(vm, g)) return false;
                            vm->captures[g].matched = false;
                        }
                    }
                }
                return true;
            case BR_FRAME_BARRIER:
                if (f.u.barrier.mark_kind == BREGEX_PRIV_MARK_NEG_LOOKAHEAD ||
                    f.u.barrier.mark_kind == BREGEX_PRIV_MARK_NEG_LOOKBEHIND) {
                    /* Inner negative lookaround failed to match => negative assertion SUCCEEDS! */
                    *out_state = f.u.barrier.after_state;
                    *out_pos = f.u.barrier.origin_pos;
                    return true;
                }
                /* Positive lookaround or atomic barrier simply unwinds past barrier */
                break;
        }
    }
    return false;
}

/* Helper to resolve currently matched sub_match for a named group (supports duplicate names) */
static const bregex_sub_match_t *br_find_matched_named(const br_vm_t *vm, uint32_t name_idx) {
    const bregex_t *re = vm->re;
    const char *nm = re->named_groups[name_idx].name;
    size_t nlen = re->named_groups[name_idx].name_len;
    for (size_t i = 0; i < re->num_named; ++i) {
        if (re->named_groups[i].name_len == nlen &&
            memcmp(re->named_groups[i].name, nm, nlen) == 0) {
            uint32_t gid = re->named_groups[i].group_id;
            if (gid < vm->num_subs && vm->captures[gid].matched) {
                return &vm->captures[gid];
            }
        }
    }
    return NULL;
}

/* Boundary helpers respecting BREGEX_MATCH_PREV_AVAIL and NOT_BOL/EOL/BOW/EOW */
static bool br_at_bol(const br_vm_t *vm, const char *cur, uint32_t mods) {
    bool single_line = ((mods & BREGEX_PRIV_MOD_NO_M) != 0) || ((vm->flags & BREGEX_MATCH_SINGLE_LINE) != 0);
    if (cur == vm->base && !(vm->flags & BREGEX_MATCH_PREV_AVAIL)) {
        return (vm->flags & BREGEX_MATCH_NOT_BOL) == 0;
    }
    if (single_line) return false;
    if (cur > vm->base) {
        return cur[-1] == '\n';
    }
    /* cur == vm->base with BREGEX_MATCH_PREV_AVAIL: cur[-1] is valid */
    return cur[-1] == '\n';
}

static bool br_at_eol(const br_vm_t *vm, const char *cur, uint32_t mods) {
    bool single_line = ((mods & BREGEX_PRIV_MOD_NO_M) != 0) || ((vm->flags & BREGEX_MATCH_SINGLE_LINE) != 0);
    if (cur == vm->last) {
        return (vm->flags & BREGEX_MATCH_NOT_EOL) == 0;
    }
    if (single_line) return false;
    if (*cur == '\n') return true;
    if (*cur == '\r' && (cur + 1 < vm->last) && cur[1] == '\n' && vm->re->grammar == BREGEX_PERL) {
        /* Note: In Boost/Perl multiline $, '$' matches before '\n'; keep exact '\n' check */
        return false;
    }
    return false;
}

static void br_word_context(const br_vm_t *vm, const char *cur, bool *out_prev_word, bool *out_curr_word) {
    bool prev_w = false;
    bool curr_w = false;

    if (cur > vm->base || (cur == vm->base && (vm->flags & BREGEX_MATCH_PREV_AVAIL))) {
        prev_w = br_is_word_char((unsigned char)cur[-1]);
    }
    if (cur < vm->last) {
        curr_w = br_is_word_char((unsigned char)*cur);
    }

    if (cur == vm->search_first && !(vm->flags & BREGEX_MATCH_PREV_AVAIL) && cur == vm->base) {
        if ((vm->flags & BREGEX_MATCH_NOT_BOW) && curr_w) {
            /* Suppress beginning-of-word at start */
            prev_w = true;
        }
    }
    if (cur == vm->last && (vm->flags & BREGEX_MATCH_NOT_EOW) && prev_w) {
        /* Suppress end-of-word at end */
        curr_w = true;
    }
    *out_prev_word = prev_w;
    *out_curr_word = curr_w;
}

static void br_record_partial(br_vm_t *vm, const char *attempt_start, const char *cur) {
    if (!vm->track_partial) return;
    /* In Boost.Regex, partial match requires reaching end of input (cur == last)
     * and either consuming >= 1 char, or empty buffer in regex_match. */
    if (cur == vm->last && (cur > attempt_start || (vm->require_full && attempt_start == vm->last))) {
        if (!vm->found_partial) {
            vm->found_partial = true;
            vm->partial_start = attempt_start;
        }
    }
}

/* Run VM starting at `attempt_start`. Returns true if matched. */
static bool br_vm_run_at(br_vm_t *vm, const char *attempt_start) {
    const bregex_t *re = vm->re;

    /* Reset captures, open_ptrs, reps, and VM stack */
    for (size_t i = 0; i < vm->num_subs; ++i) {
        vm->captures[i].first = attempt_start;
        vm->captures[i].second = attempt_start;
        vm->captures[i].matched = false;
        vm->open_ptrs[i] = NULL;
    }
    for (size_t i = 0; i < re->num_reps; ++i) {
        vm->reps[i].count = 0;
        vm->reps[i].iter_start = NULL;
    }
    vm->sp = 0;
    vm->has_best = false;
    vm->best_end = NULL;

    bool want_longest = re->is_posix && !(vm->flags & BREGEX_MATCH_ANY) && !vm->require_full;
    const char *match_start = attempt_start;
    const char *cur = attempt_start;
    uint32_t pc = re->start_state;

    for (;;) {
        if (++vm->steps > vm->max_steps) {
            vm->runtime_err = BREGEX_ERR_COMPLEXITY;
            return false;
        }

        const bregex_state_t *s = &re->states[pc];
        bool failed = false;

        switch (s->type) {
            case BR_STATE_MATCH: {
                if (vm->require_full && cur != vm->last) {
                    failed = true;
                    break;
                }
                if ((vm->flags & BREGEX_MATCH_NOT_NULL) && cur == match_start) {
                    failed = true;
                    break;
                }
                vm->captures[0].first = match_start;
                vm->captures[0].second = cur;
                vm->captures[0].matched = true;

                if (!want_longest) {
                    return true;
                }

                /* POSIX leftmost-longest: keep strictly longer match */
                if (!vm->has_best || cur > vm->best_end) {
                    vm->has_best = true;
                    vm->best_end = cur;
                    memcpy(vm->best_captures, vm->captures, vm->num_subs * sizeof(bregex_sub_match_t));
                    if (cur == vm->last) {
                        return true;
                    }
                }
                failed = true; /* Backtrack to search for an even longer match */
                break;
            }

            case BR_STATE_JUMP:
                pc = s->next;
                continue;

            case BR_STATE_LITERAL: {
                const char *lit = re->lit_pool + s->u.lit.offset;
                uint32_t len = s->u.lit.length;
                bool icase = (s->mods & BREGEX_PRIV_MOD_ICASE) != 0;
                size_t avail = (size_t)(vm->last - cur);

                if (avail < (size_t)len) {
                    /* Check if remaining input is a valid prefix for partial matching */
                    if (vm->track_partial && avail > 0) {
                        bool prefix_ok = true;
                        for (size_t k = 0; k < avail; ++k) {
                            unsigned char a = (unsigned char)cur[k];
                            unsigned char b = (unsigned char)lit[k];
                            if (icase ? (br_ascii_tolower(a) != br_ascii_tolower(b)) : (a != b)) {
                                prefix_ok = false;
                                break;
                            }
                        }
                        if (prefix_ok) br_record_partial(vm, attempt_start, vm->last);
                    } else if (vm->track_partial && avail == 0) {
                        br_record_partial(vm, attempt_start, cur);
                    }
                    failed = true;
                    break;
                }

                if (!icase) {
                    if (memcmp(cur, lit, len) != 0) {
                        failed = true;
                        break;
                    }
                } else {
                    bool ok = true;
                    for (uint32_t k = 0; k < len; ++k) {
                        if (br_ascii_tolower((unsigned char)cur[k]) !=
                            br_ascii_tolower((unsigned char)lit[k])) {
                            ok = false;
                            break;
                        }
                    }
                    if (!ok) {
                        failed = true;
                        break;
                    }
                }
                cur += len;
                pc = s->next;
                continue;
            }

            case BR_STATE_WILD: {
                if (cur >= vm->last) {
                    br_record_partial(vm, attempt_start, cur);
                    failed = true;
                    break;
                }
                unsigned char c = (unsigned char)*cur;
                bool allow_nl = ((s->mods & BREGEX_PRIV_MOD_S) != 0) &&
                                !(vm->flags & BREGEX_MATCH_NOT_DOT_NEWLINE);
                if (c == '\n' && !allow_nl) {
                    failed = true;
                    break;
                }
                if (c == '\0' && (vm->flags & BREGEX_MATCH_NOT_DOT_NULL)) {
                    failed = true;
                    break;
                }
                cur++;
                pc = s->next;
                continue;
            }

            case BR_STATE_SET: {
                if (cur >= vm->last) {
                    br_record_partial(vm, attempt_start, cur);
                    failed = true;
                    break;
                }
                unsigned char c = (unsigned char)*cur;
                if (!br_test_bit(re->sets[s->u.set.set_idx], c)) {
                    failed = true;
                    break;
                }
                cur++;
                pc = s->next;
                continue;
            }

            case BR_STATE_ALT: {
                if (!br_push_choice(vm, s->u.alt.alt, cur, true)) return false;
                pc = s->next;
                continue;
            }

            case BR_STATE_STARTMARK: {
                int32_t gid = s->u.mark.group_id;
                if (gid > 0) {
                    if (!br_push_undo_open(vm, (uint32_t)gid)) return false;
                    vm->open_ptrs[gid] = cur;
                    pc = s->next;
                    continue;
                }
                if (gid == BREGEX_PRIV_MARK_NONCAP) {
                    pc = s->next;
                    continue;
                }
                /* Lookaround or atomic barrier */
                br_frame_t bf;
                bf.type = BR_FRAME_BARRIER;
                bf.u.barrier.mark_kind = gid;
                bf.u.barrier.startmark_state = pc;
                bf.u.barrier.after_state = re->states[s->u.mark.end_state].next;
                bf.u.barrier.origin_pos = cur;
                if (!br_vm_push(vm, bf)) return false;
                pc = s->next;
                continue;
            }

            case BR_STATE_ENDMARK: {
                int32_t gid = s->u.mark.group_id;
                if (gid > 0) {
                    if (!br_push_undo_cap(vm, (uint32_t)gid)) return false;
                    vm->captures[gid].first = vm->open_ptrs[gid] ? vm->open_ptrs[gid] : cur;
                    vm->captures[gid].second = cur;
                    vm->captures[gid].matched = true;
                    pc = s->next;
                    continue;
                }
                if (gid == BREGEX_PRIV_MARK_NONCAP) {
                    pc = s->next;
                    continue;
                }

                /* Find matching opening barrier on the stack */
                uint32_t open_sm = s->u.mark.end_state;
                ptrdiff_t b_idx = -1;
                for (ptrdiff_t k = (ptrdiff_t)vm->sp - 1; k >= 0; --k) {
                    if (vm->stack[k].type == BR_FRAME_BARRIER &&
                        vm->stack[k].u.barrier.startmark_state == open_sm) {
                        b_idx = k;
                        break;
                    }
                }
                if (b_idx < 0) {
                    pc = s->next;
                    continue;
                }

                const char *origin_pos = vm->stack[b_idx].u.barrier.origin_pos;
                if (gid == BREGEX_PRIV_MARK_POS_LOOKBEHIND || gid == BREGEX_PRIV_MARK_NEG_LOOKBEHIND) {
                    /* Lookbehind branch must finish right at origin_pos */
                    if (cur != origin_pos) {
                        failed = true;
                        break;
                    }
                }

                if (gid == BREGEX_PRIV_MARK_ATOMIC || gid == BREGEX_PRIV_MARK_POS_LOOKAHEAD || gid == BREGEX_PRIV_MARK_POS_LOOKBEHIND) {
                    /* Commit all choices inside atomic/lookahead/lookbehind while preserving UNDO_* */
                    for (size_t k = (size_t)b_idx; k < vm->sp; ++k) {
                        if (vm->stack[k].type == BR_FRAME_CHOICE ||
                            vm->stack[k].type == BR_FRAME_BARRIER) {
                            vm->stack[k].type = BR_FRAME_NOP;
                        }
                    }
                    if (gid == BREGEX_PRIV_MARK_POS_LOOKAHEAD || gid == BREGEX_PRIV_MARK_POS_LOOKBEHIND) {
                        cur = origin_pos;
                    }
                    pc = s->next;
                    continue;
                }

                /* Negative lookahead / lookbehind reached ENDMARK => inner pattern matched => FAIL! */
                while ((ptrdiff_t)vm->sp > b_idx) {
                    br_frame_t uf = vm->stack[--vm->sp];
                    if (uf.type == BR_FRAME_UNDO_OPEN) {
                        vm->open_ptrs[uf.u.undo_open.gid] = uf.u.undo_open.old_open;
                    } else if (uf.type == BR_FRAME_UNDO_CAPTURE) {
                        vm->captures[uf.u.undo_cap.gid] = uf.u.undo_cap.old_sub;
                    } else if (uf.type == BR_FRAME_UNDO_REP) {
                        vm->reps[uf.u.undo_rep.rep_id] = uf.u.undo_rep.old_slot;
                    } else if (uf.type == BR_FRAME_UNDO_KEEP) {
                        match_start = uf.u.undo_keep.old_match_start;
                    }
                }
                /* Note: b_idx itself was popped (vm->sp == b_idx), so normal backtrack continues BEFORE lookaround */
                failed = true;
                break;
            }

            case BR_STATE_REP: {
                uint32_t rid = s->u.rep.rep_id;
                if (!br_push_undo_rep(vm, rid)) return false;

                if (s->u.rep.min == 0) {
                    if (s->u.rep.greedy) {
                        /* Greedy: try body first, fallback to exit_state */
                        if (!br_push_choice(vm, s->u.rep.exit_state, cur, false)) return false;
                        /* Reset inner captures for iteration 1 */
                        if (s->u.rep.group_min > 0) {
                            for (uint32_t g = s->u.rep.group_min; g <= s->u.rep.group_max; ++g) {
                                if (vm->captures[g].matched) {
                                    if (!br_push_undo_cap(vm, g)) return false;
                                    vm->captures[g].matched = false;
                                }
                            }
                        }
                        vm->reps[rid].count = 0;
                        vm->reps[rid].iter_start = cur;
                        pc = s->u.rep.body_start;
                        continue;
                    } else {
                        /* Lazy: try exit_state first, fallback to 1st iteration */
                        /* Push choice to enter body with count=0, iter_start=cur:
                         * Wait: if exit_state backtracks to body_start, vm->reps[rid] must have count=0, iter_start=cur!
                         * Set vm->reps[rid] = {0, cur} BEFORE pushing choice so backtracking restores {0, cur}! */
                        vm->reps[rid].count = 0;
                        vm->reps[rid].iter_start = cur;
                        if (!br_push_choice_ex(vm, s->u.rep.body_start, cur, false,
                                               s->u.rep.group_min, s->u.rep.group_max)) return false;
                        pc = s->u.rep.exit_state;
                        continue;
                    }
                } else {
                    /* Must execute at least min >= 1 iterations */
                    if (s->u.rep.group_min > 0) {
                        for (uint32_t g = s->u.rep.group_min; g <= s->u.rep.group_max; ++g) {
                            if (vm->captures[g].matched) {
                                if (!br_push_undo_cap(vm, g)) return false;
                                vm->captures[g].matched = false;
                            }
                        }
                    }
                    vm->reps[rid].count = 0;
                    vm->reps[rid].iter_start = cur;
                    pc = s->u.rep.body_start;
                    continue;
                }
            }

            case BR_STATE_REP_LOOP: {
                const bregex_state_t *rs = &re->states[s->u.rep_loop.rep_state];
                uint32_t rid = rs->u.rep.rep_id;
                if (!br_push_undo_rep(vm, rid)) return false;

                uint32_t new_count = vm->reps[rid].count + 1u;
                const char *prev_iter_start = vm->reps[rid].iter_start;

                if (new_count < rs->u.rep.min) {
                    /* Mandatory next iteration */
                    if (rs->u.rep.group_min > 0) {
                        for (uint32_t g = rs->u.rep.group_min; g <= rs->u.rep.group_max; ++g) {
                            if (vm->captures[g].matched) {
                                if (!br_push_undo_cap(vm, g)) return false;
                                vm->captures[g].matched = false;
                            }
                        }
                    }
                    vm->reps[rid].count = new_count;
                    vm->reps[rid].iter_start = cur;
                    pc = rs->u.rep.body_start;
                    continue;
                }

                /* new_count >= min: check max and zero-length progress guard */
                if (new_count >= rs->u.rep.max || cur == prev_iter_start) {
                    vm->reps[rid].count = new_count;
                    pc = rs->u.rep.exit_state;
                    continue;
                }

                /* Optional next iteration (min <= new_count < max and cur > prev_iter_start) */
                vm->reps[rid].count = new_count;
                vm->reps[rid].iter_start = cur;

                if (rs->u.rep.greedy) {
                    if (!br_push_choice(vm, rs->u.rep.exit_state, cur, false)) return false;
                    if (rs->u.rep.group_min > 0) {
                        for (uint32_t g = rs->u.rep.group_min; g <= rs->u.rep.group_max; ++g) {
                            if (vm->captures[g].matched) {
                                if (!br_push_undo_cap(vm, g)) return false;
                                vm->captures[g].matched = false;
                            }
                        }
                    }
                    pc = rs->u.rep.body_start;
                    continue;
                } else {
                    if (!br_push_choice_ex(vm, rs->u.rep.body_start, cur, false,
                                           rs->u.rep.group_min, rs->u.rep.group_max)) return false;
                    pc = rs->u.rep.exit_state;
                    continue;
                }
            }

            case BR_STATE_BACKREF:
            case BR_STATE_BACKREF_NAMED: {
                const bregex_sub_match_t *sub = NULL;
                if (s->type == BR_STATE_BACKREF) {
                    uint32_t gid = s->u.backref.group_id;
                    if (gid < vm->num_subs && vm->captures[gid].matched) {
                        sub = &vm->captures[gid];
                    }
                } else {
                    sub = br_find_matched_named(vm, s->u.backref_named.name_idx);
                }
                if (!sub || !sub->matched) {
                    failed = true;
                    break;
                }

                size_t blen = (size_t)(sub->second - sub->first);
                size_t avail = (size_t)(vm->last - cur);
                bool icase = (s->mods & BREGEX_PRIV_MOD_ICASE) != 0;

                if (avail < blen) {
                    if (vm->track_partial && blen > 0) {
                        bool prefix_ok = true;
                        for (size_t k = 0; k < avail; ++k) {
                            unsigned char a = (unsigned char)cur[k];
                            unsigned char b = (unsigned char)sub->first[k];
                            if (icase ? (br_ascii_tolower(a) != br_ascii_tolower(b)) : (a != b)) {
                                prefix_ok = false;
                                break;
                            }
                        }
                        if (prefix_ok) br_record_partial(vm, attempt_start, vm->last);
                    }
                    failed = true;
                    break;
                }

                if (blen > 0) {
                    if (!icase) {
                        if (memcmp(cur, sub->first, blen) != 0) {
                            failed = true;
                            break;
                        }
                    } else {
                        bool ok = true;
                        for (size_t k = 0; k < blen; ++k) {
                            if (br_ascii_tolower((unsigned char)cur[k]) !=
                                br_ascii_tolower((unsigned char)sub->first[k])) {
                                ok = false;
                                break;
                            }
                        }
                        if (!ok) {
                            failed = true;
                            break;
                        }
                    }
                }
                cur += blen;
                pc = s->next;
                continue;
            }

            case BR_STATE_COND_GROUP: {
                uint32_t gid = s->u.cond.group_id;
                bool matched = (gid < vm->num_subs && vm->captures[gid].matched);
                pc = matched ? s->next : s->u.cond.no_state;
                continue;
            }

            case BR_STATE_COND_NAMED: {
                const bregex_sub_match_t *sub = br_find_matched_named(vm, s->u.cond_named.name_idx);
                pc = (sub && sub->matched) ? s->next : s->u.cond_named.no_state;
                continue;
            }

            case BR_STATE_START_LINE: {
                if (!br_at_bol(vm, cur, s->mods)) {
                    failed = true;
                    break;
                }
                pc = s->next;
                continue;
            }

            case BR_STATE_END_LINE: {
                if (!br_at_eol(vm, cur, s->mods)) {
                    failed = true;
                    break;
                }
                pc = s->next;
                continue;
            }

            case BR_STATE_BUFFER_START: {
                bool at_buf_start = (cur == vm->base) &&
                                    !(vm->flags & BREGEX_MATCH_PREV_AVAIL) &&
                                    !(vm->flags & BREGEX_MATCH_NOT_BOL);
                if (!at_buf_start) {
                    failed = true;
                    break;
                }
                pc = s->next;
                continue;
            }

            case BR_STATE_BUFFER_END: {
                if (cur != vm->last || (vm->flags & BREGEX_MATCH_NOT_EOL)) {
                    failed = true;
                    break;
                }
                pc = s->next;
                continue;
            }

            case BR_STATE_SOFT_BUFFER_END: {
                if (vm->flags & BREGEX_MATCH_NOT_EOL) {
                    failed = true;
                    break;
                }
                bool ok = (cur == vm->last) || (cur + 1 == vm->last && *cur == '\n');
                if (!ok) {
                    failed = true;
                    break;
                }
                pc = s->next;
                continue;
            }

            case BR_STATE_WORD_BOUNDARY:
            case BR_STATE_WITHIN_WORD: {
                bool pw = false, cw = false;
                br_word_context(vm, cur, &pw, &cw);
                bool is_boundary = (pw != cw);
                if (s->type == BR_STATE_WORD_BOUNDARY ? !is_boundary : is_boundary) {
                    failed = true;
                    break;
                }
                pc = s->next;
                continue;
            }

            case BR_STATE_WORD_START: {
                bool pw = false, cw = false;
                br_word_context(vm, cur, &pw, &cw);
                if (!(!pw && cw)) {
                    failed = true;
                    break;
                }
                pc = s->next;
                continue;
            }

            case BR_STATE_WORD_END: {
                bool pw = false, cw = false;
                br_word_context(vm, cur, &pw, &cw);
                if (!(pw && !cw)) {
                    failed = true;
                    break;
                }
                pc = s->next;
                continue;
            }

            case BR_STATE_RESTART_CONTINUE: {
                /* \G matches only at search_first (the start of the current search call) */
                if (cur != vm->search_first) {
                    failed = true;
                    break;
                }
                pc = s->next;
                continue;
            }

            case BR_STATE_KEEP: {
                /* \K resets $0 match_start to current cursor position */
                br_frame_t kf;
                kf.type = BR_FRAME_UNDO_KEEP;
                kf.u.undo_keep.old_match_start = match_start;
                if (!br_vm_push(vm, kf)) return false;
                match_start = cur;
                pc = s->next;
                continue;
            }

            case BR_STATE_BACKSTEP: {
                uint32_t count = s->u.backstep.count;
                if ((size_t)(cur - vm->base) < (size_t)count) {
                    failed = true;
                    break;
                }
                cur -= count;
                pc = s->next;
                continue;
            }

            case BR_STATE_VERB: {
                switch (s->u.verb.verb) {
                    case BR_VERB_FAIL:
                        failed = true;
                        break;
                    case BR_VERB_ACCEPT:
                        if (vm->require_full && cur != vm->last) {
                            failed = true;
                            break;
                        }
                        if ((vm->flags & BREGEX_MATCH_NOT_NULL) && cur == match_start) {
                            failed = true;
                            break;
                        }
                        vm->captures[0].first = match_start;
                        vm->captures[0].second = cur;
                        vm->captures[0].matched = true;
                        return true;
                    case BR_VERB_PRUNE:
                        for (size_t k = 0; k < vm->sp; ++k) {
                            if (vm->stack[k].type == BR_FRAME_CHOICE) {
                                vm->stack[k].type = BR_FRAME_NOP;
                            }
                        }
                        pc = s->next;
                        continue;
                    case BR_VERB_SKIP:
                        for (size_t k = 0; k < vm->sp; ++k) {
                            if (vm->stack[k].type == BR_FRAME_CHOICE) {
                                vm->stack[k].type = BR_FRAME_NOP;
                            }
                        }
                        vm->verb_skip_to = cur;
                        pc = s->next;
                        continue;
                    case BR_VERB_COMMIT:
                        for (size_t k = 0; k < vm->sp; ++k) {
                            if (vm->stack[k].type == BR_FRAME_CHOICE) {
                                vm->stack[k].type = BR_FRAME_NOP;
                            }
                        }
                        vm->verb_commit_abort = true;
                        pc = s->next;
                        continue;
                    case BR_VERB_THEN:
                        for (ptrdiff_t k = (ptrdiff_t)vm->sp - 1; k >= 0; --k) {
                            if (vm->stack[k].type == BR_FRAME_CHOICE) {
                                if (vm->stack[k].u.choice.is_alt) break;
                                vm->stack[k].type = BR_FRAME_NOP;
                            }
                        }
                        pc = s->next;
                        continue;
                }
                break;
            }
        }

        if (failed) {
            if (!br_vm_backtrack(vm, &pc, &cur, &match_start)) {
                if (want_longest && vm->has_best) {
                    memcpy(vm->captures, vm->best_captures, vm->num_subs * sizeof(bregex_sub_match_t));
                    return true;
                }
                return false;
            }
        }
    }
}

/* -------------------------------------------------------------------------
 * Core Execution Entry Point
 * ------------------------------------------------------------------------- */
BREGEX_INTERNAL bool bregex_results_prepare(
    bregex_match_results_t *m,
    size_t                  num_subs,
    const char             *base)
{
    if (!m) return true;
    if (num_subs > m->capacity) {
        bregex_sub_match_t *ns = (bregex_sub_match_t *)realloc(
            m->subs, num_subs * sizeof(bregex_sub_match_t));
        if (!ns) {
            m->last_error = BREGEX_ERR_SPACE;
            return false;
        }
        m->subs = ns;
        m->capacity = num_subs;
    }
    m->size = 0;
    m->base = base;
    m->ready = false;
    m->is_partial = false;
    m->last_error = BREGEX_OK;
    return true;
}

BREGEX_INTERNAL bool bregex_exec_internal(
    const bregex_t         *re,
    const char             *base,
    const char             *search_first,
    const char             *search_last,
    bool                    require_full_match,
    bregex_match_results_t *out_results,
    bregex_match_flag_t     flags)
{
    if (!re || !base || !search_first || !search_last || search_first > search_last || base > search_first) {
        if (out_results) out_results->last_error = BREGEX_ERR_BAD_PATTERN;
        return false;
    }

    size_t num_subs = 1u + re->mark_count;
    if (out_results && !bregex_results_prepare(out_results, num_subs, base)) {
        return false;
    }

    br_vm_t vm;
    memset(&vm, 0, sizeof(vm));
    vm.re = re;
    vm.base = base;
    vm.search_first = search_first;
    vm.last = search_last;
    vm.flags = flags;
    vm.require_full = require_full_match;
    vm.num_subs = num_subs;
    vm.track_partial = (flags & BREGEX_MATCH_PARTIAL) != 0;

    size_t input_len = (size_t)(search_last - search_first);
    if (re->max_states > 0) {
        vm.max_steps = re->max_states;
    } else {
        size_t est = BREGEX_PRIV_DEFAULT_BASE_OPS + input_len * 64u;
        if (input_len < 4096u) {
            est += input_len * input_len * 4u;
        } else {
            est = BREGEX_PRIV_DEFAULT_MAX_OPS;
        }
        if (est > BREGEX_PRIV_DEFAULT_MAX_OPS) est = BREGEX_PRIV_DEFAULT_MAX_OPS;
        vm.max_steps = est;
    }

    vm.captures = (bregex_sub_match_t *)calloc(num_subs, sizeof(bregex_sub_match_t));
    vm.open_ptrs = (const char **)calloc(num_subs, sizeof(const char *));
    if (re->is_posix) {
        vm.best_captures = (bregex_sub_match_t *)calloc(num_subs, sizeof(bregex_sub_match_t));
    }
    if (re->num_reps > 0) {
        vm.reps = (br_rep_slot_t *)calloc(re->num_reps, sizeof(br_rep_slot_t));
    }

    if (!vm.captures || !vm.open_ptrs ||
        (re->is_posix && !vm.best_captures) ||
        (re->num_reps > 0 && !vm.reps)) {
        free(vm.captures);
        free(vm.open_ptrs);
        free(vm.best_captures);
        free(vm.reps);
        if (out_results) out_results->last_error = BREGEX_ERR_SPACE;
        return false;
    }

    bool matched = false;
    bool only_at_start = require_full_match || ((flags & BREGEX_MATCH_CONTINUOUS) != 0);
    if (re->anchored_start) {
        /* Pattern begins with \A or single-line ^: can only match at base (when !prev_avail) */
        if (search_first > base || (flags & BREGEX_MATCH_PREV_AVAIL) || (flags & BREGEX_MATCH_NOT_BOL)) {
            only_at_start = true; /* Will fail cleanly at search_first */
        } else {
            only_at_start = true;
        }
    }

    const char *pos = search_first;
    while (pos <= search_last) {
        /* Fast startmap skip when not tracking partial matches */
        if (!only_at_start && re->has_startmap && !vm.track_partial) {
            while (pos < search_last && !br_test_bit(re->startmap, (unsigned char)*pos)) {
                pos++;
            }
            if (pos == search_last && !re->can_be_null) {
                break;
            }
        }

        vm.verb_commit_abort = false;
        vm.verb_skip_to = NULL;

        if (br_vm_run_at(&vm, pos)) {
            matched = true;
            break;
        }

        if (vm.runtime_err != BREGEX_OK) {
            break;
        }
        if (only_at_start || vm.verb_commit_abort) {
            break;
        }
        if (vm.verb_skip_to != NULL && vm.verb_skip_to > pos) {
            pos = vm.verb_skip_to;
            continue;
        }
        if (pos == search_last) {
            break;
        }
        pos++;
    }

    if (vm.runtime_err != BREGEX_OK) {
        if (out_results) out_results->last_error = vm.runtime_err;
        matched = false;
    } else if (matched) {
        if (out_results) {
            memcpy(out_results->subs, vm.captures, num_subs * sizeof(bregex_sub_match_t));
            out_results->size = num_subs;
            out_results->prefix.first = search_first;
            out_results->prefix.second = vm.captures[0].first;
            out_results->prefix.matched = (out_results->prefix.first != out_results->prefix.second);
            out_results->suffix.first = vm.captures[0].second;
            out_results->suffix.second = search_last;
            out_results->suffix.matched = (out_results->suffix.first != out_results->suffix.second);
            out_results->ready = true;
            out_results->is_partial = false;
        }
    } else if (vm.track_partial && vm.found_partial) {
        /* Boost.Regex partial match contract: returns true, subs[0].matched == false,
         * subs[0] = [partial_start, search_last), is_partial == true. */
        matched = true;
        if (out_results) {
            for (size_t i = 0; i < num_subs; ++i) {
                out_results->subs[i].first = search_last;
                out_results->subs[i].second = search_last;
                out_results->subs[i].matched = false;
            }
            out_results->subs[0].first = vm.partial_start;
            out_results->subs[0].second = search_last;
            out_results->subs[0].matched = false;
            out_results->size = num_subs;
            out_results->prefix.first = search_first;
            out_results->prefix.second = vm.partial_start;
            out_results->prefix.matched = (search_first != vm.partial_start);
            out_results->suffix.first = search_last;
            out_results->suffix.second = search_last;
            out_results->suffix.matched = false;
            out_results->ready = true;
            out_results->is_partial = true;
        }
    } else {
        if (out_results) {
            out_results->size = 0;
            out_results->ready = true;
            out_results->is_partial = false;
        }
    }

    free(vm.stack);
    free(vm.captures);
    free(vm.open_ptrs);
    free(vm.best_captures);
    free(vm.reps);
    return matched;
}

/* -------------------------------------------------------------------------
 * Public Match & Search Functions
 * ------------------------------------------------------------------------- */
BREGEX_API bool bregex_match_n(
    const bregex_t         *re,
    const char             *str,
    size_t                  len,
    bregex_match_results_t *out_results,
    bregex_match_flag_t     flags)
{
    if (!str) return false;
    return bregex_exec_internal(re, str, str, str + len, true, out_results, flags);
}

BREGEX_API bool bregex_match(
    const bregex_t         *re,
    const char             *str,
    bregex_match_results_t *out_results,
    bregex_match_flag_t     flags)
{
    if (!str) return false;
    return bregex_match_n(re, str, strlen(str), out_results, flags);
}

BREGEX_API bool bregex_search_range(
    const bregex_t         *re,
    const char             *base,
    const char             *first,
    const char             *last,
    bregex_match_results_t *out_results,
    bregex_match_flag_t     flags)
{
    return bregex_exec_internal(re, base, first, last, false, out_results, flags);
}

BREGEX_API bool bregex_search_n(
    const bregex_t         *re,
    const char             *str,
    size_t                  len,
    bregex_match_results_t *out_results,
    bregex_match_flag_t     flags)
{
    if (!str) return false;
    return bregex_exec_internal(re, str, str, str + len, false, out_results, flags);
}

BREGEX_API bool bregex_search(
    const bregex_t         *re,
    const char             *str,
    bregex_match_results_t *out_results,
    bregex_match_flag_t     flags)
{
    if (!str) return false;
    return bregex_search_n(re, str, strlen(str), out_results, flags);
}
/* --- End bregex_match.c --- */

/* --- Begin bregex_replace.c --- */
/*
 * bregex_replace.c - match_results, Perl/Boost/Sed formatting, replace & iterators
 *
 * Mirrors Boost.Regex:
 *   - boost::sub_match & boost::match_results
 *   - boost::regex_replace (format_perl / Boost ?Ntrue:false, format_sed, format_literal)
 *   - boost::regex_iterator & boost::regex_token_iterator
 */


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
/* --- End bregex_replace.c --- */

/* --- Begin bregex_posix.c --- */
/*
 * bregex_posix.c - POSIX regcomp/regexec/regerror/regfree C API wrapper
 *
 * Mirrors Boost.Regex <boost/cregex.hpp> & posix_api.cpp
 */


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
/* --- End bregex_posix.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BREGEX_IMPLEMENTATION_INCLUDED */
#endif /* BREGEX_IMPLEMENTATION */
