/*
 * bfs_path.c - Lexical path engine (boost::filesystem::path v4 / C++17)
 */

#include "bfs_internal.h"

BFS_API const char *bfs_strerror(int err_code) {
    if (err_code == 0) return "Success";
    return strerror(err_code);
}

BFS_INTERNAL bool bfs_path_reserve(bfs_path_t *p, size_t need_cap) {
    if (!p) return false;
    if (need_cap <= p->cap && p->buf) return true;
    size_t new_cap = p->cap ? p->cap * 2u : 64u;
    while (new_cap < need_cap) new_cap *= 2u;
    char *nb = (char *)realloc(p->buf, new_cap);
    if (!nb) return false;
    p->buf = nb;
    p->cap = new_cap;
    return true;
}

BFS_API void bfs_path_init(bfs_path_t *p) {
    if (!p) return;
    p->buf = NULL;
    p->len = 0;
    p->cap = 0;
}

BFS_API bool bfs_path_assign_n(bfs_path_t *p, const char *data, size_t len) {
    if (!p || (len > 0 && !data)) return false;
    /* Handle aliasing when `data` points inside `p->buf` */
    if (p->buf && data >= p->buf && data <= p->buf + p->len) {
        size_t off = (size_t)(data - p->buf);
        if (off > 0 && len > 0) memmove(p->buf, p->buf + off, len);
        p->buf[len] = '\0';
        p->len = len;
        return true;
    }
    if (!bfs_path_reserve(p, len + 1u)) return false;
    if (len > 0) memcpy(p->buf, data, len);
    p->buf[len] = '\0';
    p->len = len;
    return true;
}

BFS_API bool bfs_path_assign(bfs_path_t *p, const char *cstr) {
    if (!cstr) cstr = "";
    return bfs_path_assign_n(p, cstr, strlen(cstr));
}

BFS_API bool bfs_path_from_n(bfs_path_t *p, const char *data, size_t len) {
    bfs_path_init(p);
    return bfs_path_assign_n(p, data, len);
}

BFS_API bool bfs_path_from(bfs_path_t *p, const char *cstr) {
    bfs_path_init(p);
    return bfs_path_assign(p, cstr);
}

BFS_API bool bfs_path_from_sv(bfs_path_t *p, bfs_sv_t sv) {
    bfs_path_init(p);
    return bfs_path_assign_n(p, sv.data ? sv.data : "", sv.len);
}

BFS_API bool bfs_path_clone(bfs_path_t *dst, const bfs_path_t *src) {
    if (!dst || !src) return false;
    bfs_path_init(dst);
    return bfs_path_assign_n(dst, bfs_path_c_str(src), src->len);
}

BFS_API void bfs_path_clear(bfs_path_t *p) {
    if (!p) return;
    if (p->buf) p->buf[0] = '\0';
    p->len = 0;
}

BFS_API void bfs_path_free(bfs_path_t *p) {
    if (!p) return;
    free(p->buf);
    p->buf = NULL;
    p->len = 0;
    p->cap = 0;
}

BFS_API const char *bfs_path_c_str(const bfs_path_t *p) {
    if (!p || !p->buf) return "";
    return p->buf;
}

BFS_API size_t bfs_path_len(const bfs_path_t *p) {
    return p ? p->len : 0;
}

BFS_API bool bfs_path_empty(const bfs_path_t *p) {
    return !p || p->len == 0;
}

BFS_API char *bfs_sv_strdup(bfs_sv_t sv) {
    char *out = (char *)malloc(sv.len + 1u);
    if (!out) return NULL;
    if (sv.len > 0 && sv.data) memcpy(out, sv.data, sv.len);
    out[sv.len] = '\0';
    return out;
}

BFS_API bool bfs_sv_eq(bfs_sv_t sv, const char *cstr) {
    if (!cstr) cstr = "";
    size_t clen = strlen(cstr);
    if (sv.len != clen) return false;
    return (clen == 0) || (memcmp(sv.data, cstr, clen) == 0);
}

/* -------------------------------------------------------------------------
 * Root / Prefix Parsing Helper
 * On POSIX, root_name is empty ("") and leading '/' (any count) forms
 * root_directory "/".
 * ------------------------------------------------------------------------- */
static void bfs_split_root(const char *s, size_t len, size_t *out_rname_len, size_t *out_rdir_end) {
    size_t rn = 0;
#if defined(_WIN32)
    if (len >= 2u &&
        ((s[0] >= 'a' && s[0] <= 'z') || (s[0] >= 'A' && s[0] <= 'Z')) &&
        s[1] == ':') {
        rn = 2u;
    }
#endif
    size_t rd = rn;
    while (rd < len && bfs_is_sep(s[rd])) {
        rd++;
    }
    *out_rname_len = rn;
    *out_rdir_end = rd;
}

/* -------------------------------------------------------------------------
 * Decomposition
 * ------------------------------------------------------------------------- */
BFS_API bfs_sv_t bfs_path_root_name(const bfs_path_t *p) {
    const char *s = bfs_path_c_str(p);
    size_t len = bfs_path_len(p);
    size_t rn = 0, rd = 0;
    bfs_split_root(s, len, &rn, &rd);
    bfs_sv_t sv = { s, rn };
    return sv;
}

BFS_API bfs_sv_t bfs_path_root_directory(const bfs_path_t *p) {
    const char *s = bfs_path_c_str(p);
    size_t len = bfs_path_len(p);
    size_t rn = 0, rd = 0;
    bfs_split_root(s, len, &rn, &rd);
    bfs_sv_t sv = { s + rn, (rd > rn) ? 1u : 0u };
    return sv;
}

BFS_API bfs_sv_t bfs_path_root_path(const bfs_path_t *p) {
    const char *s = bfs_path_c_str(p);
    size_t len = bfs_path_len(p);
    size_t rn = 0, rd = 0;
    bfs_split_root(s, len, &rn, &rd);
    /* Collapse multiple root slashes "///" to single "/" in root_path view */
    size_t rp_len = (rd > rn) ? (rn + 1u) : rn;
    bfs_sv_t sv = { s, rp_len };
    return sv;
}

BFS_API bfs_sv_t bfs_path_relative_path(const bfs_path_t *p) {
    const char *s = bfs_path_c_str(p);
    size_t len = bfs_path_len(p);
    size_t rn = 0, rd = 0;
    bfs_split_root(s, len, &rn, &rd);
    bfs_sv_t sv = { s + rd, len - rd };
    return sv;
}

BFS_API bfs_sv_t bfs_path_parent_path(const bfs_path_t *p) {
    const char *s = bfs_path_c_str(p);
    size_t len = bfs_path_len(p);
    size_t rn = 0, rd = 0;
    bfs_split_root(s, len, &rn, &rd);

    if (len == rd) {
        /* Path is empty or purely root ("/" or "///") => parent_path is root_path */
        return bfs_path_root_path(p);
    }

    /* Strip trailing filename (or trailing empty element if ends with '/') */
    size_t end = len;
    if (bfs_is_sep(s[end - 1u])) {
        end--; /* Remove the trailing empty element separator */
    } else {
        while (end > rd && !bfs_is_sep(s[end - 1u])) {
            end--;
        }
    }

    /* Strip non-root trailing separators */
    while (end > rd && bfs_is_sep(s[end - 1u])) {
        end--;
    }

    if (end == rd) {
        return bfs_path_root_path(p);
    }
    bfs_sv_t sv = { s, end };
    return sv;
}

BFS_API bfs_sv_t bfs_path_filename(const bfs_path_t *p) {
    const char *s = bfs_path_c_str(p);
    size_t len = bfs_path_len(p);
    size_t rn = 0, rd = 0;
    bfs_split_root(s, len, &rn, &rd);

    if (len == rd) {
        bfs_sv_t empty = { s + len, 0 };
        return empty;
    }
    if (bfs_is_sep(s[len - 1u])) {
        /* Boost v4 / C++17: trailing separator yields empty filename "" */
        bfs_sv_t empty = { s + len, 0 };
        return empty;
    }
    size_t start = len;
    while (start > rd && !bfs_is_sep(s[start - 1u])) {
        start--;
    }
    bfs_sv_t sv = { s + start, len - start };
    return sv;
}

BFS_API bfs_sv_t bfs_path_stem(const bfs_path_t *p) {
    bfs_sv_t fn = bfs_path_filename(p);
    if (fn.len == 0 || bfs_sv_eq(fn, ".") || bfs_sv_eq(fn, "..")) {
        return fn;
    }
    /* Find last '.' after index 0 (so ".hidden" has stem ".hidden" and ext "") */
    for (size_t i = fn.len; i > 1u; --i) {
        if (fn.data[i - 1u] == '.') {
            bfs_sv_t stem = { fn.data, i - 1u };
            return stem;
        }
    }
    return fn;
}

BFS_API bfs_sv_t bfs_path_extension(const bfs_path_t *p) {
    bfs_sv_t fn = bfs_path_filename(p);
    bfs_sv_t empty = { fn.data + fn.len, 0 };
    if (fn.len == 0 || bfs_sv_eq(fn, ".") || bfs_sv_eq(fn, "..")) {
        return empty;
    }
    for (size_t i = fn.len; i > 1u; --i) {
        if (fn.data[i - 1u] == '.') {
            bfs_sv_t ext = { fn.data + (i - 1u), fn.len - (i - 1u) };
            return ext;
        }
    }
    return empty;
}

/* -------------------------------------------------------------------------
 * Queries
 * ------------------------------------------------------------------------- */
BFS_API bool bfs_path_has_root_name(const bfs_path_t *p)      { return bfs_path_root_name(p).len > 0; }
BFS_API bool bfs_path_has_root_directory(const bfs_path_t *p) { return bfs_path_root_directory(p).len > 0; }
BFS_API bool bfs_path_has_root_path(const bfs_path_t *p)      { return bfs_path_root_path(p).len > 0; }
BFS_API bool bfs_path_has_relative_path(const bfs_path_t *p)  { return bfs_path_relative_path(p).len > 0; }
BFS_API bool bfs_path_has_parent_path(const bfs_path_t *p)    { return bfs_path_parent_path(p).len > 0; }
BFS_API bool bfs_path_has_filename(const bfs_path_t *p)       { return bfs_path_filename(p).len > 0; }
BFS_API bool bfs_path_has_stem(const bfs_path_t *p)           { return bfs_path_stem(p).len > 0; }
BFS_API bool bfs_path_has_extension(const bfs_path_t *p)      { return bfs_path_extension(p).len > 0; }

BFS_API bool bfs_path_is_absolute(const bfs_path_t *p) {
#if defined(_WIN32)
    return bfs_path_has_root_name(p) && bfs_path_has_root_directory(p);
#else
    return bfs_path_has_root_directory(p);
#endif
}

BFS_API bool bfs_path_is_relative(const bfs_path_t *p) {
    return !bfs_path_is_absolute(p);
}

/* -------------------------------------------------------------------------
 * Modifiers: append (/=), concat (+=), remove/replace filename & extension
 * ------------------------------------------------------------------------- */
BFS_API bool bfs_path_concat_n(bfs_path_t *p, const char *rhs, size_t rhs_len) {
    if (!p || (rhs_len > 0 && !rhs)) return false;
    if (rhs_len == 0) {
        if (!p->buf) return bfs_path_assign_n(p, "", 0);
        return true;
    }
    /* Copy rhs temporarily if it aliases p->buf */
    char *alias_copy = NULL;
    if (p->buf && rhs >= p->buf && rhs <= p->buf + p->len) {
        alias_copy = (char *)malloc(rhs_len);
        if (!alias_copy) return false;
        memcpy(alias_copy, rhs, rhs_len);
        rhs = alias_copy;
    }
    if (!bfs_path_reserve(p, p->len + rhs_len + 1u)) {
        free(alias_copy);
        return false;
    }
    memcpy(p->buf + p->len, rhs, rhs_len);
    p->len += rhs_len;
    p->buf[p->len] = '\0';
    free(alias_copy);
    return true;
}

BFS_API bool bfs_path_concat(bfs_path_t *p, const char *rhs) {
    if (!rhs) rhs = "";
    return bfs_path_concat_n(p, rhs, strlen(rhs));
}

BFS_API bool bfs_path_append_n(bfs_path_t *p, const char *rhs, size_t rhs_len) {
    if (!p || (rhs_len > 0 && !rhs)) return false;

    /* Check if rhs is absolute (e.g. starts with '/'): replaces *p per Boost v4 / C++17 */
    if (rhs_len > 0 && bfs_is_sep(rhs[0])) {
        return bfs_path_assign_n(p, rhs, rhs_len);
    }

    /* If p is non-empty and does not end in a separator, append '/' first */
    if (p->len > 0 && !bfs_is_sep(p->buf[p->len - 1u])) {
        if (!bfs_path_concat_n(p, "/", 1u)) return false;
    }
    return bfs_path_concat_n(p, rhs, rhs_len);
}

BFS_API bool bfs_path_append(bfs_path_t *p, const char *rhs) {
    if (!rhs) rhs = "";
    return bfs_path_append_n(p, rhs, strlen(rhs));
}

BFS_API void bfs_path_make_preferred(bfs_path_t *p) {
    if (!p || !p->buf) return;
    for (size_t i = 0; i < p->len; ++i) {
        if (bfs_is_sep(p->buf[i])) {
            p->buf[i] = BFS_PREFERRED_SEPARATOR;
        }
    }
}

BFS_API void bfs_path_remove_filename(bfs_path_t *p) {
    if (!p || p->len == 0) return;
    bfs_sv_t fn = bfs_path_filename(p);
    if (fn.len == 0) return;
    p->len -= fn.len;
    p->buf[p->len] = '\0';
}

BFS_API bool bfs_path_replace_filename(bfs_path_t *p, const char *replacement) {
    if (!p) return false;
    bfs_path_remove_filename(p);
    return bfs_path_append(p, replacement ? replacement : "");
}

BFS_API bool bfs_path_replace_extension(bfs_path_t *p, const char *new_extension) {
    if (!p) return false;
    bfs_sv_t ext = bfs_path_extension(p);
    if (ext.len > 0) {
        p->len -= ext.len;
        p->buf[p->len] = '\0';
    }
    if (!new_extension || new_extension[0] == '\0') {
        return true;
    }
    if (new_extension[0] != '.') {
        if (!bfs_path_concat_n(p, ".", 1u)) return false;
    }
    return bfs_path_concat(p, new_extension);
}

/* -------------------------------------------------------------------------
 * Path Element Iterator & Element-wise Comparison
 * ------------------------------------------------------------------------- */
BFS_API bool bfs_path_iter_first(const bfs_path_t *p, bfs_path_iter_t *it) {
    if (!p || !it) return false;
    memset(it, 0, sizeof(*it));
    it->path_data = bfs_path_c_str(p);
    it->path_len = bfs_path_len(p);
    if (it->path_len == 0) return false;

    size_t rn = 0, rd = 0;
    bfs_split_root(it->path_data, it->path_len, &rn, &rd);
    it->root_name_len = rn;
    it->has_root_dir = (rd > rn);

    if (rn > 0) {
        it->current.data = it->path_data;
        it->current.len = rn;
        it->next_pos = rn;
        return true;
    }
    if (it->has_root_dir) {
        it->current.data = "/";
        it->current.len = 1u;
        it->next_pos = rd;
        return true;
    }
    return bfs_path_iter_next(it);
}

BFS_API bool bfs_path_iter_next(bfs_path_iter_t *it) {
    if (!it || !it->path_data) return false;

    /* Emit root_directory right after root_name if applicable */
    if (it->root_name_len > 0 && it->next_pos == it->root_name_len && it->has_root_dir) {
        size_t rd = it->next_pos;
        while (rd < it->path_len && bfs_is_sep(it->path_data[rd])) rd++;
        it->current.data = "/";
        it->current.len = 1u;
        it->next_pos = rd;
        return true;
    }

    if (it->next_pos >= it->path_len) {
        /* Trailing non-root separator yields a final empty element "" in Boost v4 / C++17 */
        size_t rn = 0, rd = 0;
        bfs_split_root(it->path_data, it->path_len, &rn, &rd);
        if (!it->emitted_trailing_empty &&
            it->path_len > rd &&
            bfs_is_sep(it->path_data[it->path_len - 1u])) {
            it->emitted_trailing_empty = true;
            it->current.data = it->path_data + it->path_len;
            it->current.len = 0;
            return true;
        }
        return false;
    }

    size_t start = it->next_pos;
    size_t end = start;
    while (end < it->path_len && !bfs_is_sep(it->path_data[end])) {
        end++;
    }
    it->current.data = it->path_data + start;
    it->current.len = end - start;

    size_t next = end;
    while (next < it->path_len && bfs_is_sep(it->path_data[next])) {
        next++;
    }
    it->next_pos = next;
    return true;
}

BFS_API int bfs_path_compare(const bfs_path_t *a, const bfs_path_t *b) {
    bfs_path_iter_t ia, ib;
    bool ha = bfs_path_iter_first(a, &ia);
    bool hb = bfs_path_iter_first(b, &ib);

    while (ha && hb) {
        size_t min_l = (ia.current.len < ib.current.len) ? ia.current.len : ib.current.len;
        if (min_l > 0) {
            int cmp = memcmp(ia.current.data, ib.current.data, min_l);
            if (cmp != 0) return cmp;
        }
        if (ia.current.len != ib.current.len) {
            return (ia.current.len < ib.current.len) ? -1 : 1;
        }
        ha = bfs_path_iter_next(&ia);
        hb = bfs_path_iter_next(&ib);
    }
    if (!ha && !hb) return 0;
    return ha ? 1 : -1;
}

/* -------------------------------------------------------------------------
 * Lexical Normalization & Relative / Proximate Generation
 * ------------------------------------------------------------------------- */
BFS_API bool bfs_path_lexically_normal(const bfs_path_t *p, bfs_path_t *out) {
    if (!p || !out) return false;
    bfs_path_init(out);

    const char *s = bfs_path_c_str(p);
    size_t len = bfs_path_len(p);
    if (len == 0) {
        return bfs_path_assign_n(out, "", 0);
    }

    size_t rn = 0, rd = 0;
    bfs_split_root(s, len, &rn, &rd);
    bool has_root = (rd > rn);

    bfs_sv_t *stack = NULL;
    size_t top = 0, cap = 0;
    bool trailing_slash = false;

    size_t pos = rd;
    while (pos < len) {
        while (pos < len && bfs_is_sep(s[pos])) pos++;
        if (pos >= len) break;
        size_t end = pos;
        while (end < len && !bfs_is_sep(s[end])) end++;
        bfs_sv_t seg = { s + pos, end - pos };
        pos = end;

        if (bfs_sv_eq(seg, ".")) {
            trailing_slash = true;
        } else if (bfs_sv_eq(seg, "..")) {
            if (top > 0 && !bfs_sv_eq(stack[top - 1u], "..")) {
                top--;
                trailing_slash = true;
            } else if (!has_root) {
                if (top == cap) {
                    size_t ncap = cap ? cap * 2u : 8u;
                    bfs_sv_t *ns = (bfs_sv_t *)realloc(stack, ncap * sizeof(bfs_sv_t));
                    if (!ns) { free(stack); return false; }
                    stack = ns;
                    cap = ncap;
                }
                stack[top++] = seg;
                trailing_slash = false;
            } else {
                /* Drop ".." immediately following root directory */
                trailing_slash = false;
            }
        } else {
            if (top == cap) {
                size_t ncap = cap ? cap * 2u : 8u;
                bfs_sv_t *ns = (bfs_sv_t *)realloc(stack, ncap * sizeof(bfs_sv_t));
                if (!ns) { free(stack); return false; }
                stack = ns;
                cap = ncap;
            }
            stack[top++] = seg;
            trailing_slash = false;
        }
    }

    if (len > rd && bfs_is_sep(s[len - 1u])) {
        trailing_slash = true;
    }
    /* Step 6: if last filename is "..", remove any trailing '/' */
    if (top > 0 && bfs_sv_eq(stack[top - 1u], "..")) {
        trailing_slash = false;
    }

    bool ok = true;
    if (rn > 0) ok = ok && bfs_path_concat_n(out, s, rn);
    if (has_root) ok = ok && bfs_path_concat_n(out, "/", 1u);

    for (size_t i = 0; i < top && ok; ++i) {
        if (i > 0) ok = ok && bfs_path_concat_n(out, "/", 1u);
        ok = ok && bfs_path_concat_n(out, stack[i].data, stack[i].len);
    }

    if (ok && trailing_slash && top > 0) {
        ok = bfs_path_concat_n(out, "/", 1u);
    }
    if (ok && bfs_path_empty(out)) {
        ok = bfs_path_assign(out, ".");
    }

    free(stack);
    if (!ok) {
        bfs_path_free(out);
        return false;
    }
    return true;
}

static bool bfs_collect_elems(const bfs_path_t *p, bfs_sv_t **out_arr, size_t *out_cnt) {
    *out_arr = NULL;
    *out_cnt = 0;
    bfs_path_iter_t it;
    if (!bfs_path_iter_first(p, &it)) return true;

    size_t cap = 8u;
    bfs_sv_t *arr = (bfs_sv_t *)malloc(cap * sizeof(bfs_sv_t));
    if (!arr) return false;
    size_t cnt = 0;

    do {
        if (cnt == cap) {
            cap *= 2u;
            bfs_sv_t *na = (bfs_sv_t *)realloc(arr, cap * sizeof(bfs_sv_t));
            if (!na) { free(arr); return false; }
            arr = na;
        }
        arr[cnt++] = it.current;
    } while (bfs_path_iter_next(&it));

    *out_arr = arr;
    *out_cnt = cnt;
    return true;
}

BFS_API bool bfs_path_lexically_relative(const bfs_path_t *p, const bfs_path_t *base, bfs_path_t *out) {
    if (!p || !base || !out) return false;
    bfs_path_init(out);

    /* Root compatibility checks per C++17 [fs.path.gen] / Boost v4 */
    bfs_sv_t rn_p = bfs_path_root_name(p);
    bfs_sv_t rn_b = bfs_path_root_name(base);
    if (rn_p.len != rn_b.len || (rn_p.len > 0 && memcmp(rn_p.data, rn_b.data, rn_p.len) != 0) ||
        bfs_path_is_absolute(p) != bfs_path_is_absolute(base) ||
        (!bfs_path_has_root_directory(p) && bfs_path_has_root_directory(base))) {
        return bfs_path_assign_n(out, "", 0);
    }

    bfs_sv_t *ep = NULL, *eb = NULL;
    size_t np = 0, nb = 0;
    if (!bfs_collect_elems(p, &ep, &np) || !bfs_collect_elems(base, &eb, &nb)) {
        free(ep);
        free(eb);
        return false;
    }

    /* Find first mismatching element */
    size_t a = 0;
    while (a < np && a < nb) {
        if (ep[a].len != eb[a].len ||
            (ep[a].len > 0 && memcmp(ep[a].data, eb[a].data, ep[a].len) != 0)) {
            break;
        }
        a++;
    }

    if (a == np && a == nb) {
        free(ep);
        free(eb);
        return bfs_path_assign(out, ".");
    }

    /* Count remaining non-dot elements in base */
    int n = 0;
    for (size_t i = a; i < nb; ++i) {
        if (ep && (eb[i].len == 0 || bfs_sv_eq(eb[i], "."))) continue;
        if (bfs_sv_eq(eb[i], "..")) n--;
        else n++;
    }

    if (n == 0 && (a == np || (np - a == 1u && ep[a].len == 0))) {
        free(ep);
        free(eb);
        return bfs_path_assign(out, ".");
    }

    if (n < 0) {
        free(ep);
        free(eb);
        return bfs_path_assign_n(out, "", 0);
    }

    bool ok = bfs_path_assign_n(out, "", 0);
    for (int k = 0; k < n && ok; ++k) {
        ok = bfs_path_append(out, "..");
    }
    for (size_t i = a; i < np && ok; ++i) {
        if (ep[i].len == 0) {
            /* Preserve trailing separator if out is non-empty */
            if (!bfs_path_empty(out) && !bfs_is_sep(out->buf[out->len - 1u])) {
                ok = bfs_path_concat_n(out, "/", 1u);
            }
        } else {
            ok = bfs_path_append_n(out, ep[i].data, ep[i].len);
        }
    }

    free(ep);
    free(eb);
    if (!ok) {
        bfs_path_free(out);
        return false;
    }
    return true;
}

BFS_API bool bfs_path_lexically_proximate(const bfs_path_t *p, const bfs_path_t *base, bfs_path_t *out) {
    if (!bfs_path_lexically_relative(p, base, out)) return false;
    if (!bfs_path_empty(out)) return true;
    bfs_path_free(out);
    return bfs_path_clone(out, p);
}
