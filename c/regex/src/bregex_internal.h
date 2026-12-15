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

#include "bregex.h"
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
