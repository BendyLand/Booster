/*
 * balgo_string.c - Boost.StringAlgorithms (<boost/algorithm/string.hpp>) in pure C
 *
 * Covers:
 *   - case_conv.hpp: to_upper, to_lower (+ _copy)
 *   - trim.hpp & trim_all.hpp: trim_left, trim_right, trim, trim_if, trim_any_of, trim_all
 *   - predicate.hpp: starts_with, ends_with, contains, equals, lexicographical_compare, all (+ i*)
 *   - find.hpp: find_first, find_last, find_nth (incl. negative nth), find_head, find_tail (+ i*)
 *   - replace.hpp & erase.hpp: replace_* and erase_* (first, last, nth, all, head, tail + i*)
 *   - split.hpp & join.hpp: split_any_of (token_compress), split_substr, join, join_sv, join_if
 */

#include "balgo_internal.h"

static char *ba_strdup_range(const char *s, size_t len) {
    char *out = (char *)malloc(len + 1u);
    if (!out) return NULL;
    if (len > 0) memcpy(out, s, len);
    out[len] = '\0';
    return out;
}

static bool ba_memeq_os(const char *a, const char *b, size_t n, bool icase) {
    if (!icase) return (n == 0) || (memcmp(a, b, n) == 0);
    for (size_t i = 0; i < n; ++i) {
        if (ba_ascii_tolower((unsigned char)a[i]) != ba_ascii_tolower((unsigned char)b[i])) {
            return false;
        }
    }
    return true;
}

/* -------------------------------------------------------------------------
 * 1. Case Conversion
 * ------------------------------------------------------------------------- */
BALGO_API void balgo_str_to_upper(char *str) {
    if (!str) return;
    for (; *str; ++str) {
        *str = (char)ba_ascii_toupper((unsigned char)*str);
    }
}

BALGO_API void balgo_str_to_lower(char *str) {
    if (!str) return;
    for (; *str; ++str) {
        *str = (char)ba_ascii_tolower((unsigned char)*str);
    }
}

BALGO_API char *balgo_str_to_upper_copy(const char *str) {
    if (!str) return NULL;
    char *cp = ba_strdup_range(str, strlen(str));
    balgo_str_to_upper(cp);
    return cp;
}

BALGO_API char *balgo_str_to_lower_copy(const char *str) {
    if (!str) return NULL;
    char *cp = ba_strdup_range(str, strlen(str));
    balgo_str_to_lower(cp);
    return cp;
}

/* -------------------------------------------------------------------------
 * 2. Trimming (trim, trim_left, trim_right, trim_if, trim_any_of, trim_all)
 * ------------------------------------------------------------------------- */
static bool ba_pred_isspace(unsigned char ch, void *ctx) {
    (void)ctx;
    return ba_ascii_isspace(ch);
}

static bool ba_pred_any_of_map(unsigned char ch, void *ctx) {
    const uint8_t *map = (const uint8_t *)ctx;
    return (map[ch >> 3] & (uint8_t)(1u << (ch & 7u))) != 0;
}

static void ba_build_charmap(uint8_t map[32], const char *chars) {
    memset(map, 0, 32u);
    if (!chars) return;
    for (const unsigned char *p = (const unsigned char *)chars; *p; ++p) {
        map[*p >> 3] = (uint8_t)(map[*p >> 3] | (uint8_t)(1u << (*p & 7u)));
    }
}

static void ba_trim_left_if_impl(char *str, balgo_char_pred_fn pred, void *ctx) {
    if (!str || !pred) return;
    size_t len = strlen(str);
    size_t i = 0;
    while (i < len && pred((unsigned char)str[i], ctx)) i++;
    if (i > 0) memmove(str, str + i, len - i + 1u);
}

static void ba_trim_right_if_impl(char *str, balgo_char_pred_fn pred, void *ctx) {
    if (!str || !pred) return;
    size_t len = strlen(str);
    while (len > 0 && pred((unsigned char)str[len - 1u], ctx)) {
        len--;
    }
    str[len] = '\0';
}

BALGO_API void balgo_str_trim_left(char *str) {
    ba_trim_left_if_impl(str, ba_pred_isspace, NULL);
}

BALGO_API void balgo_str_trim_right(char *str) {
    ba_trim_right_if_impl(str, ba_pred_isspace, NULL);
}

BALGO_API void balgo_str_trim_if(char *str, balgo_char_pred_fn pred, void *ctx) {
    if (!str || !pred) return;
    ba_trim_right_if_impl(str, pred, ctx);
    ba_trim_left_if_impl(str, pred, ctx);
}

BALGO_API void balgo_str_trim(char *str) {
    balgo_str_trim_if(str, ba_pred_isspace, NULL);
}

BALGO_API char *balgo_str_trim_left_copy(const char *str) {
    if (!str) return NULL;
    while (*str && ba_ascii_isspace((unsigned char)*str)) str++;
    return ba_strdup_range(str, strlen(str));
}

BALGO_API char *balgo_str_trim_right_copy(const char *str) {
    if (!str) return NULL;
    size_t len = strlen(str);
    while (len > 0 && ba_ascii_isspace((unsigned char)str[len - 1u])) len--;
    return ba_strdup_range(str, len);
}

BALGO_API char *balgo_str_trim_copy_if(const char *str, balgo_char_pred_fn pred, void *ctx) {
    if (!str || !pred) return NULL;
    size_t len = strlen(str);
    size_t lo = 0;
    while (lo < len && pred((unsigned char)str[lo], ctx)) lo++;
    while (len > lo && pred((unsigned char)str[len - 1u], ctx)) len--;
    return ba_strdup_range(str + lo, len - lo);
}

BALGO_API char *balgo_str_trim_copy(const char *str) {
    return balgo_str_trim_copy_if(str, ba_pred_isspace, NULL);
}

BALGO_API void balgo_str_trim_any_of(char *str, const char *chars) {
    uint8_t map[32];
    ba_build_charmap(map, chars);
    balgo_str_trim_if(str, ba_pred_any_of_map, map);
}

BALGO_API char *balgo_str_trim_copy_any_of(const char *str, const char *chars) {
    uint8_t map[32];
    ba_build_charmap(map, chars);
    return balgo_str_trim_copy_if(str, ba_pred_any_of_map, map);
}

BALGO_API void balgo_str_trim_all(char *str) {
    if (!str) return;
    size_t r = 0, w = 0;
    while (str[r] && ba_ascii_isspace((unsigned char)str[r])) r++;
    bool in_ws = false;
    for (; str[r]; ++r) {
        if (ba_ascii_isspace((unsigned char)str[r])) {
            in_ws = true;
        } else {
            if (in_ws && w > 0) {
                str[w++] = ' ';
            }
            in_ws = false;
            str[w++] = str[r];
        }
    }
    str[w] = '\0';
}

BALGO_API char *balgo_str_trim_all_copy(const char *str) {
    if (!str) return NULL;
    char *cp = ba_strdup_range(str, strlen(str));
    balgo_str_trim_all(cp);
    return cp;
}

/* -------------------------------------------------------------------------
 * 3. String Predicates
 * ------------------------------------------------------------------------- */
static bool ba_starts_with_impl(const char *input, const char *test, bool icase) {
    if (!input || !test) return false;
    size_t ilen = strlen(input);
    size_t tlen = strlen(test);
    if (tlen > ilen) return false;
    return ba_memeq_os(input, test, tlen, icase);
}

static bool ba_ends_with_impl(const char *input, const char *test, bool icase) {
    if (!input || !test) return false;
    size_t ilen = strlen(input);
    size_t tlen = strlen(test);
    if (tlen > ilen) return false;
    return ba_memeq_os(input + (ilen - tlen), test, tlen, icase);
}

BALGO_API bool balgo_str_starts_with(const char *input, const char *test) {
    return ba_starts_with_impl(input, test, false);
}

BALGO_API bool balgo_str_istarts_with(const char *input, const char *test) {
    return ba_starts_with_impl(input, test, true);
}

BALGO_API bool balgo_str_ends_with(const char *input, const char *test) {
    return ba_ends_with_impl(input, test, false);
}

BALGO_API bool balgo_str_iends_with(const char *input, const char *test) {
    return ba_ends_with_impl(input, test, true);
}

BALGO_API bool balgo_str_contains(const char *input, const char *test) {
    return balgo_str_find_first(input, test).found;
}

BALGO_API bool balgo_str_icontains(const char *input, const char *test) {
    return balgo_str_ifind_first(input, test).found;
}

BALGO_API bool balgo_str_equals(const char *a, const char *b) {
    if (!a || !b) return a == b;
    return strcmp(a, b) == 0;
}

BALGO_API bool balgo_str_iequals(const char *a, const char *b) {
    if (!a || !b) return a == b;
    size_t la = strlen(a);
    size_t lb = strlen(b);
    return (la == lb) && ba_memeq_os(a, b, la, true);
}

BALGO_API bool balgo_str_lexicographical_compare(const char *a, const char *b) {
    if (!a || !b) return (!a && b != NULL);
    return strcmp(a, b) < 0;
}

BALGO_API bool balgo_str_ilexicographical_compare(const char *a, const char *b) {
    if (!a || !b) return (!a && b != NULL);
    while (*a && *b) {
        unsigned char ca = ba_ascii_tolower((unsigned char)*a);
        unsigned char cb = ba_ascii_tolower((unsigned char)*b);
        if (ca != cb) return ca < cb;
        a++;
        b++;
    }
    return (*a == '\0') && (*b != '\0');
}

BALGO_API bool balgo_str_all(const char *str, balgo_char_pred_fn pred, void *ctx) {
    if (!str || !pred) return false;
    for (const unsigned char *p = (const unsigned char *)str; *p; ++p) {
        if (!pred(*p, ctx)) return false;
    }
    return true;
}

/* -------------------------------------------------------------------------
 * 4. String Finders
 * ------------------------------------------------------------------------- */
static balgo_sv_t ba_find_first_range(const char *s, size_t slen, const char *pat, size_t plen, bool icase) {
    balgo_sv_t nf = { s ? s + slen : NULL, 0, false };
    if (!s || !pat) return nf;
    if (plen == 0) {
        balgo_sv_t empty = { s, 0, true };
        return empty;
    }
    if (plen > slen) return nf;

    if (!icase) {
        /* Use Boyer-Moore-Horspool for larger patterns, direct scan for short */
        if (plen >= 4u && slen >= 32u) {
            balgo_index_range_t r = balgo_boyer_moore_horspool_search(s, slen, pat, plen, 1u, NULL, NULL, NULL);
            if (r.first == slen) return nf;
            balgo_sv_t hit = { s + r.first, plen, true };
            return hit;
        }
        unsigned char first = (unsigned char)pat[0];
        for (size_t i = 0; i <= slen - plen; ++i) {
            if ((unsigned char)s[i] == first && memcmp(s + i, pat, plen) == 0) {
                balgo_sv_t hit = { s + i, plen, true };
                return hit;
            }
        }
        return nf;
    }

    unsigned char first_lo = ba_ascii_tolower((unsigned char)pat[0]);
    for (size_t i = 0; i <= slen - plen; ++i) {
        if (ba_ascii_tolower((unsigned char)s[i]) == first_lo &&
            ba_memeq_os(s + i, pat, plen, true)) {
            balgo_sv_t hit = { s + i, plen, true };
            return hit;
        }
    }
    return nf;
}

static balgo_sv_t ba_find_last_impl(const char *input, const char *search, bool icase) {
    balgo_sv_t nf = { NULL, 0, false };
    if (!input || !search) return nf;
    size_t ilen = strlen(input);
    size_t slen = strlen(search);
    nf.data = input + ilen;
    if (slen == 0) {
        balgo_sv_t empty = { input + ilen, 0, true };
        return empty;
    }
    if (slen > ilen) return nf;

    for (size_t i = ilen - slen + 1u; i > 0; --i) {
        if (ba_memeq_os(input + (i - 1u), search, slen, icase)) {
            balgo_sv_t hit = { input + (i - 1u), slen, true };
            return hit;
        }
    }
    return nf;
}

static balgo_sv_t ba_find_nth_impl(const char *input, const char *search, int nth, bool icase) {
    balgo_sv_t nf = { NULL, 0, false };
    if (!input || !search) return nf;
    size_t ilen = strlen(input);
    size_t slen = strlen(search);
    nf.data = input + ilen;
    if (slen == 0 || slen > ilen) return nf;

    if (nth >= 0) {
        const char *cur = input;
        size_t rem = ilen;
        for (int k = 0; k <= nth; ++k) {
            balgo_sv_t hit = ba_find_first_range(cur, rem, search, slen, icase);
            if (!hit.found) return nf;
            if (k == nth) return hit;
            size_t adv = (size_t)(hit.data - cur) + slen;
            cur += adv;
            rem -= adv;
        }
        return nf;
    } else {
        /* Negative nth: -1 is last, -2 is second-to-last non-overlapping from back */
        int target = -nth - 1;
        size_t limit = ilen;
        for (int k = 0; k <= target; ++k) {
            if (limit < slen) return nf;
            bool found_one = false;
            size_t hit_pos = 0;
            for (size_t i = limit - slen + 1u; i > 0; --i) {
                if (ba_memeq_os(input + (i - 1u), search, slen, icase)) {
                    hit_pos = i - 1u;
                    found_one = true;
                    break;
                }
            }
            if (!found_one) return nf;
            if (k == target) {
                balgo_sv_t hit = { input + hit_pos, slen, true };
                return hit;
            }
            limit = hit_pos;
        }
        return nf;
    }
}

BALGO_API balgo_sv_t balgo_str_find_first(const char *input, const char *search) {
    if (!input || !search) { balgo_sv_t nf = { NULL, 0, false }; return nf; }
    return ba_find_first_range(input, strlen(input), search, strlen(search), false);
}

BALGO_API balgo_sv_t balgo_str_ifind_first(const char *input, const char *search) {
    if (!input || !search) { balgo_sv_t nf = { NULL, 0, false }; return nf; }
    return ba_find_first_range(input, strlen(input), search, strlen(search), true);
}

BALGO_API balgo_sv_t balgo_str_find_last(const char *input, const char *search) {
    return ba_find_last_impl(input, search, false);
}

BALGO_API balgo_sv_t balgo_str_ifind_last(const char *input, const char *search) {
    return ba_find_last_impl(input, search, true);
}

BALGO_API balgo_sv_t balgo_str_find_nth(const char *input, const char *search, int nth) {
    return ba_find_nth_impl(input, search, nth, false);
}

BALGO_API balgo_sv_t balgo_str_ifind_nth(const char *input, const char *search, int nth) {
    return ba_find_nth_impl(input, search, nth, true);
}

BALGO_API balgo_sv_t balgo_str_find_head(const char *input, size_t n) {
    if (!input) { balgo_sv_t nf = { NULL, 0, false }; return nf; }
    size_t len = strlen(input);
    if (n > len) n = len;
    balgo_sv_t res = { input, n, true };
    return res;
}

BALGO_API balgo_sv_t balgo_str_find_tail(const char *input, size_t n) {
    if (!input) { balgo_sv_t nf = { NULL, 0, false }; return nf; }
    size_t len = strlen(input);
    if (n > len) n = len;
    balgo_sv_t res = { input + (len - n), n, true };
    return res;
}

/* -------------------------------------------------------------------------
 * 5. Replace & Erase
 * ------------------------------------------------------------------------- */
static char *ba_splice_sv(const char *input, balgo_sv_t target, const char *format) {
    if (!input || !format) return NULL;
    size_t ilen = strlen(input);
    if (!target.found) return ba_strdup_range(input, ilen);

    size_t prefix_len = (size_t)(target.data - input);
    size_t suffix_off = prefix_len + target.len;
    size_t suffix_len = ilen - suffix_off;
    size_t flen = strlen(format);

    char *out = (char *)malloc(prefix_len + flen + suffix_len + 1u);
    if (!out) return NULL;
    if (prefix_len > 0) memcpy(out, input, prefix_len);
    if (flen > 0) memcpy(out + prefix_len, format, flen);
    if (suffix_len > 0) memcpy(out + prefix_len + flen, input + suffix_off, suffix_len);
    out[prefix_len + flen + suffix_len] = '\0';
    return out;
}

static char *ba_replace_all_impl(const char *input, const char *search, const char *format, bool icase) {
    if (!input || !search || !format) return NULL;
    size_t ilen = strlen(input);
    size_t slen = strlen(search);
    size_t flen = strlen(format);
    if (slen == 0 || slen > ilen) return ba_strdup_range(input, ilen);

    size_t cap = ilen + 32u;
    char *out = (char *)malloc(cap);
    if (!out) return NULL;
    size_t olen = 0;

    const char *cur = input;
    size_t rem = ilen;
    while (rem >= slen) {
        balgo_sv_t hit = ba_find_first_range(cur, rem, search, slen, icase);
        if (!hit.found) break;

        size_t pre = (size_t)(hit.data - cur);
        size_t need = olen + pre + flen + rem + 1u;
        if (need > cap) {
            while (cap < need) cap *= 2u;
            char *no = (char *)realloc(out, cap);
            if (!no) { free(out); return NULL; }
            out = no;
        }
        if (pre > 0) {
            memcpy(out + olen, cur, pre);
            olen += pre;
        }
        if (flen > 0) {
            memcpy(out + olen, format, flen);
            olen += flen;
        }
        cur += pre + slen;
        rem -= pre + slen;
    }

    if (olen + rem + 1u > cap) {
        char *no = (char *)realloc(out, olen + rem + 1u);
        if (!no) { free(out); return NULL; }
        out = no;
    }
    if (rem > 0) {
        memcpy(out + olen, cur, rem);
        olen += rem;
    }
    out[olen] = '\0';
    return out;
}

BALGO_API char *balgo_str_replace_first_copy(const char *input, const char *search, const char *format) {
    return ba_splice_sv(input, balgo_str_find_first(input, search), format);
}

BALGO_API char *balgo_str_ireplace_first_copy(const char *input, const char *search, const char *format) {
    return ba_splice_sv(input, balgo_str_ifind_first(input, search), format);
}

BALGO_API char *balgo_str_replace_last_copy(const char *input, const char *search, const char *format) {
    return ba_splice_sv(input, balgo_str_find_last(input, search), format);
}

BALGO_API char *balgo_str_ireplace_last_copy(const char *input, const char *search, const char *format) {
    return ba_splice_sv(input, balgo_str_ifind_last(input, search), format);
}

BALGO_API char *balgo_str_replace_nth_copy(const char *input, const char *search, int nth, const char *format) {
    return ba_splice_sv(input, balgo_str_find_nth(input, search, nth), format);
}

BALGO_API char *balgo_str_ireplace_nth_copy(const char *input, const char *search, int nth, const char *format) {
    return ba_splice_sv(input, balgo_str_ifind_nth(input, search, nth), format);
}

BALGO_API char *balgo_str_replace_all_copy(const char *input, const char *search, const char *format) {
    return ba_replace_all_impl(input, search, format, false);
}

BALGO_API char *balgo_str_ireplace_all_copy(const char *input, const char *search, const char *format) {
    return ba_replace_all_impl(input, search, format, true);
}

BALGO_API char *balgo_str_replace_head_copy(const char *input, size_t n, const char *format) {
    return ba_splice_sv(input, balgo_str_find_head(input, n), format);
}

BALGO_API char *balgo_str_replace_tail_copy(const char *input, size_t n, const char *format) {
    return ba_splice_sv(input, balgo_str_find_tail(input, n), format);
}

BALGO_API char *balgo_str_erase_first_copy(const char *input, const char *search) {
    return balgo_str_replace_first_copy(input, search, "");
}

BALGO_API char *balgo_str_ierase_first_copy(const char *input, const char *search) {
    return balgo_str_ireplace_first_copy(input, search, "");
}

BALGO_API char *balgo_str_erase_last_copy(const char *input, const char *search) {
    return balgo_str_replace_last_copy(input, search, "");
}

BALGO_API char *balgo_str_ierase_last_copy(const char *input, const char *search) {
    return balgo_str_ireplace_last_copy(input, search, "");
}

BALGO_API char *balgo_str_erase_nth_copy(const char *input, const char *search, int nth) {
    return balgo_str_replace_nth_copy(input, search, nth, "");
}

BALGO_API char *balgo_str_ierase_nth_copy(const char *input, const char *search, int nth) {
    return balgo_str_ireplace_nth_copy(input, search, nth, "");
}

BALGO_API char *balgo_str_erase_all_copy(const char *input, const char *search) {
    return balgo_str_replace_all_copy(input, search, "");
}

BALGO_API char *balgo_str_ierase_all_copy(const char *input, const char *search) {
    return balgo_str_ireplace_all_copy(input, search, "");
}

BALGO_API char *balgo_str_erase_head_copy(const char *input, size_t n) {
    return balgo_str_replace_head_copy(input, n, "");
}

BALGO_API char *balgo_str_erase_tail_copy(const char *input, size_t n) {
    return balgo_str_replace_tail_copy(input, n, "");
}

/* -------------------------------------------------------------------------
 * 6. Split & Join
 * ------------------------------------------------------------------------- */
static bool ba_push_sv(balgo_sv_t **arr, size_t *cnt, size_t *cap, const char *p, size_t len) {
    if (*cnt == *cap) {
        size_t ncap = (*cap == 0) ? 8u : (*cap * 2u);
        balgo_sv_t *na = (balgo_sv_t *)realloc(*arr, ncap * sizeof(balgo_sv_t));
        if (!na) return false;
        *arr = na;
        *cap = ncap;
    }
    (*arr)[*cnt].data = p;
    (*arr)[*cnt].len = len;
    (*arr)[*cnt].found = true;
    (*cnt)++;
    return true;
}

BALGO_API balgo_sv_t *balgo_str_split_any_of(
    const char *input,
    const char *delims,
    bool        token_compress,
    size_t     *out_count)
{
    if (out_count) *out_count = 0;
    if (!input || !delims) return NULL;

    uint8_t map[32];
    ba_build_charmap(map, delims);

    balgo_sv_t *arr = NULL;
    size_t cnt = 0, cap = 0;

    const char *tok_start = input;
    const char *p = input;
    while (*p) {
        if (ba_pred_any_of_map((unsigned char)*p, map)) {
            if (!ba_push_sv(&arr, &cnt, &cap, tok_start, (size_t)(p - tok_start))) {
                free(arr);
                return NULL;
            }
            p++;
            if (token_compress) {
                while (*p && ba_pred_any_of_map((unsigned char)*p, map)) p++;
            }
            tok_start = p;
        } else {
            p++;
        }
    }

    if (!ba_push_sv(&arr, &cnt, &cap, tok_start, (size_t)(p - tok_start))) {
        free(arr);
        return NULL;
    }
    if (out_count) *out_count = cnt;
    return arr;
}

BALGO_API balgo_sv_t *balgo_str_split_substr(
    const char *input,
    const char *delim_substr,
    bool        case_insensitive,
    size_t     *out_count)
{
    if (out_count) *out_count = 0;
    if (!input || !delim_substr) return NULL;

    size_t ilen = strlen(input);
    size_t dlen = strlen(delim_substr);

    balgo_sv_t *arr = NULL;
    size_t cnt = 0, cap = 0;

    if (dlen == 0) {
        if (!ba_push_sv(&arr, &cnt, &cap, input, ilen)) return NULL;
        if (out_count) *out_count = cnt;
        return arr;
    }

    const char *cur = input;
    size_t rem = ilen;
    while (rem >= dlen) {
        balgo_sv_t hit = ba_find_first_range(cur, rem, delim_substr, dlen, case_insensitive);
        if (!hit.found) break;
        size_t tlen = (size_t)(hit.data - cur);
        if (!ba_push_sv(&arr, &cnt, &cap, cur, tlen)) {
            free(arr);
            return NULL;
        }
        cur += tlen + dlen;
        rem -= tlen + dlen;
    }

    if (!ba_push_sv(&arr, &cnt, &cap, cur, rem)) {
        free(arr);
        return NULL;
    }
    if (out_count) *out_count = cnt;
    return arr;
}

BALGO_API char *balgo_str_join_if(
    const char *const *parts,
    size_t             count,
    const char        *sep,
    bool             (*pred)(const char *part, void *ctx),
    void              *ctx)
{
    if (count > 0 && !parts) return NULL;
    if (!sep) sep = "";
    size_t slen = strlen(sep);

    size_t total_len = 0;
    size_t kept = 0;
    for (size_t i = 0; i < count; ++i) {
        const char *p = parts[i] ? parts[i] : "";
        if (pred && !pred(p, ctx)) continue;
        if (kept > 0) total_len += slen;
        total_len += strlen(p);
        kept++;
    }

    char *out = (char *)malloc(total_len + 1u);
    if (!out) return NULL;

    size_t pos = 0;
    size_t emitted = 0;
    for (size_t i = 0; i < count; ++i) {
        const char *p = parts[i] ? parts[i] : "";
        if (pred && !pred(p, ctx)) continue;
        if (emitted > 0 && slen > 0) {
            memcpy(out + pos, sep, slen);
            pos += slen;
        }
        size_t plen = strlen(p);
        if (plen > 0) {
            memcpy(out + pos, p, plen);
            pos += plen;
        }
        emitted++;
    }
    out[pos] = '\0';
    return out;
}

BALGO_API char *balgo_str_join(const char *const *parts, size_t count, const char *sep) {
    return balgo_str_join_if(parts, count, sep, NULL, NULL);
}

BALGO_API char *balgo_str_join_sv(const balgo_sv_t *parts, size_t count, const char *sep) {
    if (count > 0 && !parts) return NULL;
    if (!sep) sep = "";
    size_t slen = strlen(sep);

    size_t total_len = 0;
    for (size_t i = 0; i < count; ++i) {
        if (i > 0) total_len += slen;
        total_len += parts[i].len;
    }

    char *out = (char *)malloc(total_len + 1u);
    if (!out) return NULL;

    size_t pos = 0;
    for (size_t i = 0; i < count; ++i) {
        if (i > 0 && slen > 0) {
            memcpy(out + pos, sep, slen);
            pos += slen;
        }
        if (parts[i].len > 0 && parts[i].data) {
            memcpy(out + pos, parts[i].data, parts[i].len);
            pos += parts[i].len;
        }
    }
    out[pos] = '\0';
    return out;
}
