/*
 * test_bregex.c - Comprehensive test suite for bregex
 *
 * Compiled twice by the build system:
 *   1. Dynamically linked against build/libbregex.so
 *   2. Standalone single-header-only via #define BREGEX_HEADER_ONLY
 */

#ifdef USE_SINGLE_HEADER
#  define BREGEX_HEADER_ONLY
#endif
#include "bregex.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_tests_run = 0;
static int g_tests_failed = 0;

#define CHECK(cond) do { \
    g_tests_run++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond); \
        g_tests_failed++; \
    } \
} while (0)

#define CHECK_STR(actual, expected) do { \
    g_tests_run++; \
    const char *_a = (actual); \
    const char *_e = (expected); \
    if (!_a || strcmp(_a, _e) != 0) { \
        fprintf(stderr, "FAIL [%s:%d]: got \"%s\", expected \"%s\"\n", \
                __FILE__, __LINE__, _a ? _a : "(null)", _e); \
        g_tests_failed++; \
    } \
} while (0)

static void test_basic_match_and_search(void) {
    bregex_error_t err;
    bregex_t *re = bregex_compile("hello, ([a-zA-Z]+)!", BREGEX_PERL, &err, NULL);
    CHECK(re != NULL && err == BREGEX_OK);
    CHECK(bregex_mark_count(re) == 1);

    bregex_match_results_t m;
    bregex_results_init(&m);

    CHECK(bregex_match(re, "hello, Boost!", &m, BREGEX_MATCH_DEFAULT));
    CHECK(bregex_results_size(&m) == 2);
    CHECK(bregex_sub_compare(bregex_results_get(&m, 0), "hello, Boost!") == 0);
    CHECK(bregex_sub_compare(bregex_results_get(&m, 1), "Boost") == 0);
    CHECK(bregex_results_position(&m, 1) == 7);
    CHECK(bregex_results_length(&m, 1) == 5);

    CHECK(!bregex_match(re, "say hello, Boost! now", &m, BREGEX_MATCH_DEFAULT));
    CHECK(bregex_search(re, "say hello, World! now", &m, BREGEX_MATCH_DEFAULT));
    CHECK(bregex_sub_compare(bregex_results_get(&m, 0), "hello, World!") == 0);
    CHECK(bregex_sub_compare(bregex_results_get(&m, 1), "World") == 0);
    CHECK(bregex_sub_compare(&m.prefix, "say ") == 0);
    CHECK(bregex_sub_compare(&m.suffix, " now") == 0);

    bregex_results_free(&m);
    bregex_free(re);
}

static void test_embedded_nul_and_dot_modes(void) {
    bregex_error_t err;
    /* Pattern with literal NUL via \0 and wildcard */
    bregex_t *re = bregex_compile("a\\0.b", BREGEX_PERL, &err, NULL);
    CHECK(re != NULL && err == BREGEX_OK);

    const char buf1[4] = { 'a', '\0', '\0', 'b' };
    CHECK(bregex_match_n(re, buf1, 4, NULL, BREGEX_MATCH_DEFAULT));
    CHECK(!bregex_match_n(re, buf1, 4, NULL, BREGEX_MATCH_NOT_DOT_NULL));

    const char buf_nl[4] = { 'a', '\0', '\n', 'b' };
    /* Default Boost Perl: '.' does NOT match '\n' */
    CHECK(!bregex_match_n(re, buf_nl, 4, NULL, BREGEX_MATCH_DEFAULT));
    bregex_free(re);

    bregex_t *re_s = bregex_compile("a.b", BREGEX_PERL | BREGEX_MOD_S, &err, NULL);
    CHECK(re_s != NULL);
    CHECK(bregex_match(re_s, "a\nb", NULL, BREGEX_MATCH_DEFAULT));
    CHECK(!bregex_match(re_s, "a\nb", NULL, BREGEX_MATCH_NOT_DOT_NEWLINE));
    bregex_free(re_s);
}

static void test_character_classes_and_escapes(void) {
    bregex_error_t err;
    bregex_t *re = bregex_compile(
        "^[]-]\\d+[[:xdigit:]]{2}[[:^digit:]]\\x41\\x{42}\\o{103}\\cC\\Q+*?()\\E$",
        BREGEX_PERL, &err, NULL);
    CHECK(re != NULL && err == BREGEX_OK);
    CHECK(bregex_match(re, "]99ffZABC\x03+*?()", NULL, BREGEX_MATCH_DEFAULT));
    CHECK(bregex_match(re, "-0aFZABC\x03+*?()", NULL, BREGEX_MATCH_DEFAULT));
    CHECK(!bregex_match(re, "-0aF5ABC\x03+*?()", NULL, BREGEX_MATCH_DEFAULT));
    bregex_free(re);

    /* Collating symbol [[.a.]] and word boundaries [[:<:]] / [[:>:]] */
    re = bregex_compile("[[:<:]][[.c.]]at[[:>:]]", BREGEX_PERL, &err, NULL);
    CHECK(re != NULL && err == BREGEX_OK);
    CHECK(bregex_search(re, "the cat sat", NULL, BREGEX_MATCH_DEFAULT));
    CHECK(!bregex_search(re, "concatenate", NULL, BREGEX_MATCH_DEFAULT));
    bregex_free(re);
}

static void test_quantifiers_and_zero_length_loops(void) {
    bregex_error_t err;
    bregex_match_results_t m;
    bregex_results_init(&m);

    /* Greedy vs lazy */
    bregex_t *re_g = bregex_compile("<.*>", BREGEX_PERL, &err, NULL);
    bregex_t *re_l = bregex_compile("<.*?>", BREGEX_PERL, &err, NULL);
    CHECK(bregex_search(re_g, "<a><b>", &m, BREGEX_MATCH_DEFAULT));
    CHECK(bregex_sub_compare(bregex_results_get(&m, 0), "<a><b>") == 0);
    CHECK(bregex_search(re_l, "<a><b>", &m, BREGEX_MATCH_DEFAULT));
    CHECK(bregex_sub_compare(bregex_results_get(&m, 0), "<a>") == 0);
    bregex_free(re_g);
    bregex_free(re_l);

    /* Possessive quantifiers */
    bregex_t *re_p = bregex_compile("a++a", BREGEX_PERL, &err, NULL);
    CHECK(re_p != NULL);
    CHECK(!bregex_match(re_p, "aaa", NULL, BREGEX_MATCH_DEFAULT));
    bregex_free(re_p);

    bregex_t *re_p2 = bregex_compile("^(a|ab)++$", BREGEX_PERL, &err, NULL);
    CHECK(re_p2 != NULL);
    CHECK(!bregex_match(re_p2, "ab", NULL, BREGEX_MATCH_DEFAULT));
    CHECK(bregex_match(re_p2, "aa", NULL, BREGEX_MATCH_DEFAULT));
    bregex_free(re_p2);

    /* Zero-length inner loops (a*)*, (a*|b)*, (|a)+ */
    bregex_t *re_zl1 = bregex_compile("^(a*)*$", BREGEX_PERL, &err, NULL);
    CHECK(bregex_match(re_zl1, "aa", &m, BREGEX_MATCH_DEFAULT));
    CHECK(bregex_match(re_zl1, "", &m, BREGEX_MATCH_DEFAULT));
    bregex_free(re_zl1);

    bregex_t *re_zl2 = bregex_compile("^(a*|b)*$", BREGEX_PERL, &err, NULL);
    CHECK(bregex_match(re_zl2, "aba", &m, BREGEX_MATCH_DEFAULT));
    CHECK(bregex_sub_compare(bregex_results_get(&m, 1), "") == 0);
    bregex_free(re_zl2);

    bregex_t *re_zl3 = bregex_compile("^(|a)+$", BREGEX_PERL, &err, NULL);
    CHECK(bregex_match(re_zl3, "a", &m, BREGEX_MATCH_DEFAULT));
    bregex_free(re_zl3);

    /* Capture group reset across loop iterations (both greedy and lazy) */
    bregex_t *re_cap = bregex_compile("^((a)|(b))+$", BREGEX_PERL, &err, NULL);
    CHECK(bregex_match(re_cap, "ab", &m, BREGEX_MATCH_DEFAULT));
    CHECK(bregex_sub_compare(bregex_results_get(&m, 1), "b") == 0);
    CHECK(!bregex_results_get(&m, 2)->matched);
    CHECK(bregex_sub_compare(bregex_results_get(&m, 3), "b") == 0);
    bregex_free(re_cap);

    bregex_t *re_cap_lazy = bregex_compile("^((a)|(b))+?$", BREGEX_PERL, &err, NULL);
    CHECK(bregex_match(re_cap_lazy, "ab", &m, BREGEX_MATCH_DEFAULT));
    CHECK(!bregex_results_get(&m, 2)->matched);
    CHECK(bregex_sub_compare(bregex_results_get(&m, 3), "b") == 0);
    bregex_free(re_cap_lazy);

    bregex_results_free(&m);
}

static void test_named_groups_branch_reset_and_backrefs(void) {
    bregex_error_t err;
    bregex_match_results_t m;
    bregex_results_init(&m);

    /* Named groups (?<tag>...) and \k<tag> + (?'q'...) and \g{-1} */
    bregex_t *re = bregex_compile(
        "<(?<tag>[a-z]+)>(?'val'[^<]*)</\\k<tag>>:(.)\\g{-1}",
        BREGEX_PERL, &err, NULL);
    CHECK(re != NULL && err == BREGEX_OK);
    CHECK(bregex_named_group_index(re, "tag") == 1);
    CHECK(bregex_named_group_index(re, "val") == 2);

    CHECK(bregex_match(re, "<b>hello</b>:xx", &m, BREGEX_MATCH_DEFAULT));
    CHECK(bregex_sub_compare(bregex_results_named(&m, re, "tag"), "b") == 0);
    CHECK(bregex_sub_compare(bregex_results_named(&m, re, "val"), "hello") == 0);
    CHECK(!bregex_match(re, "<b>hello</i>:xx", &m, BREGEX_MATCH_DEFAULT));
    CHECK(!bregex_match(re, "<b>hello</b>:xy", &m, BREGEX_MATCH_DEFAULT));
    bregex_free(re);

    /* Unmatched capture backreference MUST fail in Perl/Boost */
    re = bregex_compile("^(a)?\\1b$", BREGEX_PERL, &err, NULL);
    CHECK(re != NULL);
    CHECK(!bregex_match(re, "b", NULL, BREGEX_MATCH_DEFAULT));
    CHECK(bregex_match(re, "aab", NULL, BREGEX_MATCH_DEFAULT));
    bregex_free(re);

    /* Branch reset (?|(a)|(b)) maps both branches to group 1 */
    re = bregex_compile("^(?|([0-9]+)|([a-z]+))$", BREGEX_PERL, &err, NULL);
    CHECK(re != NULL && bregex_mark_count(re) == 1);
    CHECK(bregex_match(re, "abc", &m, BREGEX_MATCH_DEFAULT));
    CHECK(bregex_sub_compare(bregex_results_get(&m, 1), "abc") == 0);
    CHECK(bregex_match(re, "123", &m, BREGEX_MATCH_DEFAULT));
    CHECK(bregex_sub_compare(bregex_results_get(&m, 1), "123") == 0);
    bregex_free(re);

    bregex_results_free(&m);
}

static void test_anchors_multiline_and_keep(void) {
    bregex_error_t err;
    bregex_match_results_t m;
    bregex_results_init(&m);

    /* Boost default: ^ and $ are multiline unless BREGEX_NO_MOD_M is set */
    bregex_t *re_ml = bregex_compile("^bar$", BREGEX_PERL, &err, NULL);
    bregex_t *re_sl = bregex_compile("^bar$", BREGEX_PERL | BREGEX_NO_MOD_M, &err, NULL);
    CHECK(bregex_search(re_ml, "foo\nbar\nbaz", &m, BREGEX_MATCH_DEFAULT));
    CHECK(!bregex_search(re_ml, "foo\nbar\nbaz", &m, BREGEX_MATCH_SINGLE_LINE));
    CHECK(!bregex_search(re_sl, "foo\nbar\nbaz", &m, BREGEX_MATCH_DEFAULT));
    CHECK(bregex_search(re_sl, "bar", &m, BREGEX_MATCH_DEFAULT));
    CHECK(!bregex_search(re_sl, "bar", &m, BREGEX_MATCH_NOT_BOL));
    bregex_free(re_ml);
    bregex_free(re_sl);

    /* \A, \Z, \z */
    bregex_t *re_buf = bregex_compile("\\Ahello\\Z", BREGEX_PERL, &err, NULL);
    CHECK(bregex_search(re_buf, "hello\n", NULL, BREGEX_MATCH_DEFAULT));
    bregex_free(re_buf);

    re_buf = bregex_compile("\\Ahello\\z", BREGEX_PERL, &err, NULL);
    CHECK(!bregex_search(re_buf, "hello\n", NULL, BREGEX_MATCH_DEFAULT));
    CHECK(bregex_search(re_buf, "hello", NULL, BREGEX_MATCH_DEFAULT));
    bregex_free(re_buf);

    /* \K match start reset */
    bregex_t *re_k = bregex_compile("foo\\Kbar", BREGEX_PERL, &err, NULL);
    CHECK(bregex_search(re_k, "xxfoobarzz", &m, BREGEX_MATCH_DEFAULT));
    CHECK(bregex_sub_compare(bregex_results_get(&m, 0), "bar") == 0);
    CHECK(bregex_results_position(&m, 0) == 5);
    bregex_free(re_k);

    bregex_results_free(&m);
}

static void test_lookaround_conditionals_and_verbs(void) {
    bregex_error_t err;
    bregex_match_results_t m;
    bregex_results_init(&m);

    /* Positive & negative lookahead + capture undo on outer branch failure */
    bregex_t *re = bregex_compile("^(?:(?=(a))b|ac)$", BREGEX_PERL, &err, NULL);
    CHECK(re != NULL);
    CHECK(bregex_match(re, "ac", &m, BREGEX_MATCH_DEFAULT));
    CHECK(!bregex_results_get(&m, 1)->matched);
    bregex_free(re);

    /* Multi-branch fixed-length lookbehind (?<=cat|elephant) and (?<!...) */
    re = bregex_compile("(?<=cat|elephant)_ok(?<!bad_ok)", BREGEX_PERL, &err, NULL);
    CHECK(re != NULL && err == BREGEX_OK);
    CHECK(bregex_search(re, "my_cat_ok!", &m, BREGEX_MATCH_DEFAULT));
    CHECK(bregex_sub_compare(bregex_results_get(&m, 0), "_ok") == 0);
    CHECK(bregex_search(re, "big_elephant_ok!", &m, BREGEX_MATCH_DEFAULT));
    CHECK(!bregex_search(re, "dog_ok!", &m, BREGEX_MATCH_DEFAULT));
    bregex_free(re);

    /* Variable-length lookbehind must fail compilation */
    re = bregex_compile("(?<=a+)b", BREGEX_PERL, &err, NULL);
    CHECK(re == NULL && err == BREGEX_ERR_BAD_PATTERN);

    /* Conditional group (?(1)yes|no) and strict lookahead conditional */
    re = bregex_compile("^(\\[)?[a-z]+(?(1)\\]|)$", BREGEX_PERL, &err, NULL);
    CHECK(re != NULL);
    CHECK(bregex_match(re, "[abc]", NULL, BREGEX_MATCH_DEFAULT));
    CHECK(bregex_match(re, "abc", NULL, BREGEX_MATCH_DEFAULT));
    CHECK(!bregex_match(re, "[abc", NULL, BREGEX_MATCH_DEFAULT));
    CHECK(!bregex_match(re, "abc]", NULL, BREGEX_MATCH_DEFAULT));
    bregex_free(re);

    re = bregex_compile("^(?(?=a)ab|ac)$", BREGEX_PERL, &err, NULL);
    CHECK(re != NULL);
    CHECK(bregex_match(re, "ab", NULL, BREGEX_MATCH_DEFAULT));
    CHECK(!bregex_match(re, "ac", NULL, BREGEX_MATCH_DEFAULT)); /* Strict if-else! */
    bregex_free(re);

    /* Inline (?ix) free-spacing & comments */
    re = bregex_compile(
        "(?ix)\n"
        "  ^ foo   # match foo case-insensitively\n"
        "  (?-i:_bar) $ # _bar must be lowercase\n",
        BREGEX_PERL, &err, NULL);
    CHECK(re != NULL && err == BREGEX_OK);
    CHECK(bregex_match(re, "FOO_bar", NULL, BREGEX_MATCH_DEFAULT));
    CHECK(!bregex_match(re, "FOO_BAR", NULL, BREGEX_MATCH_DEFAULT));
    bregex_free(re);

    /* Backtracking control verb (*SKIP)(*F) */
    re = bregex_compile("\"[^\"]*\"(*SKIP)(*F)|target", BREGEX_PERL, &err, NULL);
    CHECK(re != NULL && err == BREGEX_OK);
    CHECK(bregex_search(re, "skip \"target\" find target!", &m, BREGEX_MATCH_DEFAULT));
    CHECK(bregex_results_position(&m, 0) == 19);
    bregex_free(re);

    bregex_results_free(&m);
}

static void test_posix_grammars_and_leftmost_longest(void) {
    bregex_error_t err;
    bregex_match_results_t m;
    bregex_results_init(&m);

    /* Perl ordered choice vs POSIX ERE leftmost-longest on "a|ab" */
    bregex_t *re_perl = bregex_compile("a|ab", BREGEX_PERL, &err, NULL);
    bregex_t *re_ere  = bregex_compile("a|ab", BREGEX_EXTENDED, &err, NULL);
    CHECK(bregex_search(re_perl, "ab", &m, BREGEX_MATCH_DEFAULT));
    CHECK(bregex_sub_compare(bregex_results_get(&m, 0), "a") == 0);
    CHECK(bregex_search(re_ere, "ab", &m, BREGEX_MATCH_DEFAULT));
    CHECK(bregex_sub_compare(bregex_results_get(&m, 0), "ab") == 0);
    bregex_free(re_perl);
    bregex_free(re_ere);

    /* POSIX BRE syntax: \(...\), \{2,3\}, literal ()+{} */
    bregex_t *re_bre = bregex_compile("^\\([a-z]\\{2,3\\}\\)+()\\1$", BREGEX_BASIC, &err, NULL);
    CHECK(re_bre != NULL && err == BREGEX_OK);
    CHECK(bregex_match(re_bre, "abc+()abc", &m, BREGEX_MATCH_DEFAULT));
    bregex_free(re_bre);

    /* EGREP newline-separated patterns & LITERAL grammar */
    bregex_t *re_egrep = bregex_compile("cat\ndog", BREGEX_EGREP, &err, NULL);
    CHECK(re_egrep != NULL);
    CHECK(bregex_search(re_egrep, "my dog", NULL, BREGEX_MATCH_DEFAULT));
    bregex_free(re_egrep);

    bregex_t *re_lit = bregex_compile("[a-z]+(.*)", BREGEX_LITERAL | BREGEX_ICASE, &err, NULL);
    CHECK(re_lit != NULL);
    CHECK(bregex_match(re_lit, "[A-Z]+(.*)", NULL, BREGEX_MATCH_DEFAULT));
    CHECK(!bregex_match(re_lit, "abc", NULL, BREGEX_MATCH_DEFAULT));
    bregex_free(re_lit);

    bregex_results_free(&m);
}

static void test_partial_matching(void) {
    bregex_error_t err;
    bregex_t *re = bregex_compile("^[0-9]{4}-[0-9]{2}-[0-9]{2}$", BREGEX_PERL, &err, NULL);
    CHECK(re != NULL);

    bregex_match_results_t m;
    bregex_results_init(&m);

    /* Partial prefix "2026-12" */
    CHECK(bregex_match(re, "2026-12", &m, BREGEX_MATCH_PARTIAL));
    CHECK(m.is_partial);
    CHECK(!m.subs[0].matched);
    CHECK((size_t)(m.subs[0].second - m.subs[0].first) == 7);

    /* Complete match "2026-12-14" */
    CHECK(bregex_match(re, "2026-12-14", &m, BREGEX_MATCH_PARTIAL));
    CHECK(!m.is_partial);
    CHECK(m.subs[0].matched);

    /* Invalid prefix "2026-ab" */
    CHECK(!bregex_match(re, "2026-ab", &m, BREGEX_MATCH_PARTIAL));

    bregex_results_free(&m);
    bregex_free(re);
}

static void test_replace_and_formatting(void) {
    bregex_error_t err;
    /* Perl case conversion \U...\E, \u, named $+{word} */
    bregex_t *re = bregex_compile("(?<word>[a-z]+)", BREGEX_PERL, &err, NULL);
    char *out = bregex_replace(re, "hello world", "\\u$+{word}", BREGEX_FORMAT_PERL, NULL);
    CHECK_STR(out, "Hello World");
    free(out);

    out = bregex_replace(re, "hello world", "[\\U$&\\E]", BREGEX_FORMAT_FIRST_ONLY, NULL);
    CHECK_STR(out, "[HELLO] world");
    free(out);
    bregex_free(re);

    /* Boost conditional replacement (?1foo:bar) */
    re = bregex_compile("(foo)|(bar)", BREGEX_PERL, &err, NULL);
    out = bregex_replace(re, "foo and bar", "(?1FOO_HIT:BAR_HIT)", BREGEX_FORMAT_PERL, NULL);
    CHECK_STR(out, "FOO_HIT and BAR_HIT");
    free(out);

    /* Sed format & FORMAT_NO_COPY */
    out = bregex_replace(re, "foo and bar", "<&>", BREGEX_FORMAT_SED | BREGEX_FORMAT_NO_COPY, NULL);
    CHECK_STR(out, "<foo><bar>");
    free(out);

    /* Literal format */
    out = bregex_replace(re, "foo", "$1\\n&", BREGEX_FORMAT_LITERAL, NULL);
    CHECK_STR(out, "$1\\n&");
    free(out);
    bregex_free(re);
}

static void test_iterators(void) {
    bregex_error_t err;
    /* Zero-length regex_iterator progression */
    bregex_t *re_z = bregex_compile("a*", BREGEX_PERL, &err, NULL);
    bregex_iterator_t it;
    bregex_iter_init(&it, re_z, "aba", BREGEX_MATCH_DEFAULT);
    const char *expected_matches[] = { "a", "", "a", "" };
    const ptrdiff_t expected_pos[] = { 0, 1, 2, 3 };
    size_t count = 0;
    while (bregex_iter_next(&it)) {
        const bregex_match_results_t *m = bregex_iter_current(&it);
        CHECK(count < 4);
        if (count < 4) {
            CHECK(bregex_sub_compare(bregex_results_get(m, 0), expected_matches[count]) == 0);
            CHECK(bregex_results_position(m, 0) == expected_pos[count]);
        }
        count++;
    }
    CHECK(count == 4);
    bregex_iter_free(&it);
    bregex_free(re_z);

    /* Token iterator: field splitting (-1) */
    bregex_t *re_comma = bregex_compile("\\s*,\\s*", BREGEX_PERL, &err, NULL);
    int split_sub = -1;
    bregex_token_iterator_t tit;
    CHECK(bregex_token_iter_init(&tit, re_comma, ", alpha , beta, gamma", &split_sub, 1, BREGEX_MATCH_DEFAULT));
    const char *expected_toks[] = { "", "alpha", "beta", "gamma" };
    size_t tcount = 0;
    while (bregex_token_iter_next(&tit)) {
        const bregex_sub_match_t *tok = bregex_token_iter_current(&tit);
        CHECK(tcount < 4);
        if (tcount < 4) {
            /* Note: leading empty prefix has matched==false & len==0 */
            size_t tlen = (size_t)(tok->second - tok->first);
            CHECK(tlen == strlen(expected_toks[tcount]));
            if (tlen > 0) CHECK(memcmp(tok->first, expected_toks[tcount], tlen) == 0);
        }
        tcount++;
    }
    CHECK(tcount == 4);
    bregex_token_iter_free(&tit);
    bregex_free(re_comma);

    /* Token iterator: multi-capture extraction {2, 1} */
    bregex_t *re_kv = bregex_compile("([a-z]+)=([0-9]+)", BREGEX_PERL, &err, NULL);
    int subs[2] = { 2, 1 };
    CHECK(bregex_token_iter_init(&tit, re_kv, "x=10 y=20", subs, 2, BREGEX_MATCH_DEFAULT));
    const char *kv_expected[] = { "10", "x", "20", "y" };
    tcount = 0;
    while (bregex_token_iter_next(&tit)) {
        const bregex_sub_match_t *tok = bregex_token_iter_current(&tit);
        CHECK(tcount < 4 && bregex_sub_compare(tok, kv_expected[tcount]) == 0);
        tcount++;
    }
    CHECK(tcount == 4);
    bregex_token_iter_free(&tit);
    bregex_free(re_kv);
}

static void test_posix_c_api(void) {
    bregex_posix_regex_t preg;
    int rc = bregex_regcomp(&preg, "([a-z]+)-([0-9]+)", BREG_EXTENDED | BREG_ICASE);
    CHECK(rc == BREG_NOERROR);
    CHECK(preg.re_nsub == 2);

    bregex_regmatch_t pmatch[3];
    rc = bregex_regexec(&preg, "ID: Item-42!", 3, pmatch, 0);
    CHECK(rc == BREG_NOERROR);
    CHECK(pmatch[0].rm_so == 4 && pmatch[0].rm_eo == 11);
    CHECK(pmatch[1].rm_so == 4 && pmatch[1].rm_eo == 8);
    CHECK(pmatch[2].rm_so == 9 && pmatch[2].rm_eo == 11);

    /* BREG_STARTEND subrange execution */
    pmatch[0].rm_so = 0;
    pmatch[0].rm_eo = 8;
    rc = bregex_regexec(&preg, "ID: Item-42!", 3, pmatch, BREG_STARTEND);
    CHECK(rc == BREG_NOMATCH);

    char errbuf[64];
    size_t elen = bregex_regerror(BREG_EPAREN, &preg, errbuf, sizeof(errbuf));
    CHECK(elen > 0 && strlen(errbuf) > 0);

    bregex_regfree(&preg);
}

static void test_errors_complexity_and_deep_nonrecursive(void) {
    bregex_error_t err;
    CHECK(bregex_compile("[[.multi.]]", BREGEX_PERL, &err, NULL) == NULL && err == BREGEX_ERR_COLLATE);
    CHECK(bregex_compile("[[:bogus:]]", BREGEX_PERL, &err, NULL) == NULL && err == BREGEX_ERR_CTYPE);
    CHECK(bregex_compile("abc\\", BREGEX_PERL, &err, NULL) == NULL && err == BREGEX_ERR_ESCAPE);
    CHECK(bregex_compile("(a)\\2", BREGEX_PERL, &err, NULL) == NULL && err == BREGEX_ERR_BACKREF);
    CHECK(bregex_compile("[abc", BREGEX_PERL, &err, NULL) == NULL && err == BREGEX_ERR_BRACK);
    CHECK(bregex_compile("(abc", BREGEX_PERL, &err, NULL) == NULL && err == BREGEX_ERR_PAREN);
    CHECK(bregex_compile("abc)", BREGEX_PERL, &err, NULL) == NULL && err == BREGEX_ERR_PAREN);
    CHECK(bregex_compile("a{1,2", BREGEX_PERL, &err, NULL) == NULL && err == BREGEX_ERR_BRACE);
    CHECK(bregex_compile("a{5,2}", BREGEX_PERL, &err, NULL) == NULL && err == BREGEX_ERR_BADBRACE);
    CHECK(bregex_compile("[z-a]", BREGEX_PERL, &err, NULL) == NULL && err == BREGEX_ERR_RANGE);
    CHECK(bregex_compile("*abc", BREGEX_PERL, &err, NULL) == NULL && err == BREGEX_ERR_BADREPEAT);
    CHECK(bregex_compile("a*?", BREGEX_EXTENDED, &err, NULL) == NULL && err == BREGEX_ERR_BADREPEAT);
    CHECK(bregex_compile("", BREGEX_PERL | BREGEX_NO_EMPTY_EXPRESSIONS, &err, NULL) == NULL && err == BREGEX_ERR_BAD_PATTERN);

    /* Complexity guard stops catastrophic backtracking cleanly */
    bregex_t *re_cat = bregex_compile("^(a+)+b$", BREGEX_PERL, &err, NULL);
    CHECK(re_cat != NULL);
    bregex_set_max_states(re_cat, 2000);
    bregex_match_results_t m;
    bregex_results_init(&m);
    CHECK(!bregex_match(re_cat, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaac", &m, BREGEX_MATCH_DEFAULT));
    CHECK(m.last_error == BREGEX_ERR_COMPLEXITY);
    bregex_results_free(&m);
    bregex_free(re_cat);

    /* Deep non-recursive match on 50,000 grouped iterations (would overflow C call stack in recursive engine) */
    size_t n = 50000;
    char *big = (char *)malloc(n + 1u);
    CHECK(big != NULL);
    if (big) {
        memset(big, 'a', n);
        big[n] = '\0';
        bregex_t *re_deep = bregex_compile("^(?:a)+$", BREGEX_PERL, &err, NULL);
        CHECK(re_deep != NULL);
        bregex_set_max_states(re_deep, 500000);
        CHECK(bregex_match_n(re_deep, big, n, NULL, BREGEX_MATCH_DEFAULT));
        bregex_free(re_deep);
        free(big);
    }
}

int main(void) {
    test_basic_match_and_search();
    test_embedded_nul_and_dot_modes();
    test_character_classes_and_escapes();
    test_quantifiers_and_zero_length_loops();
    test_named_groups_branch_reset_and_backrefs();
    test_anchors_multiline_and_keep();
    test_lookaround_conditionals_and_verbs();
    test_posix_grammars_and_leftmost_longest();
    test_partial_matching();
    test_replace_and_formatting();
    test_iterators();
    test_posix_c_api();
    test_errors_complexity_and_deep_nonrecursive();

    if (g_tests_failed == 0) {
        printf("PASS: All %d assertions succeeded (%s).\n",
               g_tests_run,
#ifdef USE_SINGLE_HEADER
               "single-header-only"
#else
               "shared-library"
#endif
        );
        return 0;
    } else {
        fprintf(stderr, "FAILED: %d / %d assertions failed.\n", g_tests_failed, g_tests_run);
        return 1;
    }
}
