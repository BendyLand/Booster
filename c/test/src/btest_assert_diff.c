/*
 * btest_assert_diff.c - Rich assertions, IEEE-754 float tolerance & ULPs,
 *                       and structured string unified/caret & hex binary diffs
 */

#include "btest_internal.h"

/* -------------------------------------------------------------------------
 * Floating-Point Tolerance (`btest_float_close_rel`, `btest_float_small`, `btest_float_ulp_dist`)
 * ------------------------------------------------------------------------- */
BTEST_API bool btest_float_close_rel(double a, double b, double rel_tol) {
    double diff;
    double abs_a;
    double abs_b;
    double scale;

    if (isnan(a) || isnan(b) || isnan(rel_tol) || rel_tol < 0.0) {
        return false;
    }
    if (a == b) {
        return true;
    }
    if (isinf(a) || isinf(b)) {
        return false;
    }
    diff  = fabs(a - b);
    abs_a = fabs(a);
    abs_b = fabs(b);
    scale = (abs_a > abs_b) ? abs_a : abs_b;
    return diff <= (rel_tol * scale);
}

BTEST_API bool btest_float_small(double val, double abs_tol) {
    if (isnan(val) || isnan(abs_tol) || abs_tol < 0.0) {
        return false;
    }
    return fabs(val) <= abs_tol;
}

static uint64_t btest_f64_to_ordered_u64(double x) {
    uint64_t bits = 0;
    memcpy(&bits, &x, sizeof(bits));
    if ((bits >> 63u) != 0u) {
        return 0x8000000000000000ULL - (bits & 0x7FFFFFFFFFFFFFFFULL);
    }
    return 0x8000000000000000ULL + bits;
}

BTEST_API uint64_t btest_float_ulp_dist(double a, double b) {
    uint64_t oa;
    uint64_t ob;

    if (isnan(a) || isnan(b)) {
        return UINT64_MAX;
    }
    if (a == b) {
        return 0u;
    }
    if (isinf(a) || isinf(b)) {
        return UINT64_MAX;
    }
    oa = btest_f64_to_ordered_u64(a);
    ob = btest_f64_to_ordered_u64(b);
    return (oa > ob) ? (oa - ob) : (ob - oa);
}

/* -------------------------------------------------------------------------
 * Structured String & Binary Diffs (`btest_diff_strings`, `btest_diff_bytes`)
 * ------------------------------------------------------------------------- */
typedef struct btest_line_span {
    const char *ptr;
    size_t      len;
} btest_line_span_t;

static btest_line_span_t *btest_split_lines(
    btest_alloc_t *a,
    const char    *s,
    size_t        *out_count,
    size_t        *out_cap)
{
    size_t cap = 8u;
    size_t cnt = 0;
    const char *p = s;
    btest_line_span_t *arr = (btest_line_span_t *)btest_alloc_mem(
        a, cap * sizeof(btest_line_span_t));
    if (!arr) {
        *out_count = 0;
        *out_cap   = 0;
        return NULL;
    }

    for (;;) {
        const char *nl = strchr(p, '\n');
        size_t seg_len;
        if (cnt >= cap) {
            size_t ncap = cap * 2u;
            btest_line_span_t *na = (btest_line_span_t *)btest_alloc_mem(
                a, ncap * sizeof(btest_line_span_t));
            if (!na) {
                btest_free_mem(a, arr, cap * sizeof(btest_line_span_t));
                *out_count = 0;
                *out_cap   = 0;
                return NULL;
            }
            memcpy(na, arr, cnt * sizeof(btest_line_span_t));
            btest_free_mem(a, arr, cap * sizeof(btest_line_span_t));
            arr = na;
            cap = ncap;
        }
        if (nl) {
            seg_len = (size_t)(nl - p);
            if (seg_len > 0 && p[seg_len - 1u] == '\r') {
                --seg_len;
            }
            arr[cnt].ptr = p;
            arr[cnt].len = seg_len;
            ++cnt;
            p = nl + 1u;
        } else {
            seg_len = strlen(p);
            if (seg_len > 0 && p[seg_len - 1u] == '\r') {
                --seg_len;
            }
            arr[cnt].ptr = p;
            arr[cnt].len = seg_len;
            ++cnt;
            break;
        }
    }

    *out_count = cnt;
    *out_cap   = cap;
    return arr;
}

static void btest_append_escaped_line(btest_sbuf_t *sb, const char *p, size_t n) {
    size_t i;
    for (i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)p[i];
        if (c == '\t') {
            btest_sbuf_append_str(sb, "    ");
        } else if (c < 0x20u || c == 0x7Fu) {
            btest_sbuf_printf(sb, "\\x%02X", (unsigned int)c);
        } else {
            btest_sbuf_append_char(sb, (char)c);
        }
    }
}

static size_t btest_visual_col_width(const char *p, size_t byte_col) {
    size_t i;
    size_t col = 0;
    for (i = 0; i < byte_col; ++i) {
        unsigned char c = (unsigned char)p[i];
        if (c == '\t') col += 4u;
        else if (c < 0x20u || c == 0x7Fu) col += 4u;
        else col += 1u;
    }
    return col;
}

static void btest_format_strings_diff_into(
    btest_sbuf_t *sb,
    const char   *expected,
    const char   *actual)
{
    btest_line_span_t *exp_lines = NULL;
    btest_line_span_t *act_lines = NULL;
    size_t exp_cnt = 0, exp_cap = 0;
    size_t act_cnt = 0, act_cap = 0;
    size_t max_lines;
    size_t i;

    if (expected == actual) return;
    if (expected && actual && strcmp(expected, actual) == 0) return;

    if (!expected || !actual) {
        btest_sbuf_append_str(sb, "--- expected\n+++ actual\n");
        btest_sbuf_printf(sb, "- %s\n", expected ? expected : "<NULL>");
        btest_sbuf_printf(sb, "+ %s\n", actual ? actual : "<NULL>");
        return;
    }

    exp_lines = btest_split_lines(sb->alloc, expected, &exp_cnt, &exp_cap);
    act_lines = btest_split_lines(sb->alloc, actual, &act_cnt, &act_cap);
    if (!exp_lines || !act_lines) {
        if (exp_lines) btest_free_mem(sb->alloc, exp_lines, exp_cap * sizeof(btest_line_span_t));
        if (act_lines) btest_free_mem(sb->alloc, act_lines, act_cap * sizeof(btest_line_span_t));
        sb->oom = true;
        return;
    }

    btest_sbuf_printf(
        sb, "--- expected (%zu bytes, %zu lines)\n+++ actual   (%zu bytes, %zu lines)\n",
        strlen(expected), exp_cnt, strlen(actual), act_cnt);

    max_lines = (exp_cnt > act_cnt) ? exp_cnt : act_cnt;
    for (i = 0; i < max_lines; ++i) {
        bool have_e = (i < exp_cnt);
        bool have_a = (i < act_cnt);

        if (have_e && have_a &&
            exp_lines[i].len == act_lines[i].len &&
            memcmp(exp_lines[i].ptr, act_lines[i].ptr, exp_lines[i].len) == 0)
        {
            btest_sbuf_printf(sb, "  %4zu | ", i + 1u);
            btest_append_escaped_line(sb, exp_lines[i].ptr, exp_lines[i].len);
            btest_sbuf_append_char(sb, '\n');
            continue;
        }

        btest_sbuf_printf(sb, "@@ line %zu @@\n", i + 1u);
        if (have_e) {
            btest_sbuf_printf(sb, "- %4zu | ", i + 1u);
            btest_append_escaped_line(sb, exp_lines[i].ptr, exp_lines[i].len);
            btest_sbuf_append_char(sb, '\n');
        }
        if (have_a) {
            btest_sbuf_printf(sb, "+ %4zu | ", i + 1u);
            btest_append_escaped_line(sb, act_lines[i].ptr, act_lines[i].len);
            btest_sbuf_append_char(sb, '\n');
        }
        if (have_e && have_a) {
            size_t min_len = (exp_lines[i].len < act_lines[i].len)
                           ? exp_lines[i].len : act_lines[i].len;
            size_t max_len = (exp_lines[i].len > act_lines[i].len)
                           ? exp_lines[i].len : act_lines[i].len;
            size_t diff_col = 0;
            size_t vcol;
            size_t span;
            size_t k;
            while (diff_col < min_len &&
                   exp_lines[i].ptr[diff_col] == act_lines[i].ptr[diff_col]) {
                ++diff_col;
            }
            vcol = btest_visual_col_width(act_lines[i].ptr,
                       diff_col < act_lines[i].len ? diff_col : act_lines[i].len);
            btest_sbuf_append_str(sb, "         ");
            for (k = 0; k < vcol; ++k) btest_sbuf_append_char(sb, ' ');
            btest_sbuf_append_char(sb, '^');
            span = (max_len > diff_col + 1u) ? (max_len - diff_col - 1u) : 0u;
            if (span > 24u) span = 24u;
            for (k = 0; k < span; ++k) btest_sbuf_append_char(sb, '~');
            btest_sbuf_printf(sb, " (col %zu)\n", diff_col + 1u);
        }
    }

    btest_free_mem(sb->alloc, exp_lines, exp_cap * sizeof(btest_line_span_t));
    btest_free_mem(sb->alloc, act_lines, act_cap * sizeof(btest_line_span_t));
}

BTEST_API btest_err_t btest_diff_strings(
    const char *expected,
    const char *actual,
    char       *out_buf,
    size_t      buf_cap,
    size_t     *out_len)
{
    btest_sbuf_t sb;
    btest_err_t err;

    if (!out_buf && buf_cap > 0) return BTEST_ERR_INVALID_ARG;
    btest_sbuf_init(&sb, NULL);
    btest_format_strings_diff_into(&sb, expected, actual);
    err = btest_sbuf_emit(&sb, NULL, out_buf, buf_cap, out_len);
    btest_sbuf_destroy(&sb);
    return err;
}

static void btest_format_bytes_diff_into(
    btest_sbuf_t *sb,
    const void   *expected,
    size_t        expected_len,
    const void   *actual,
    size_t        actual_len)
{
    const uint8_t *eb = (const uint8_t *)expected;
    const uint8_t *ab = (const uint8_t *)actual;
    size_t max_len;
    size_t min_len;
    size_t first_diff = SIZE_MAX;
    size_t total_diffs = 0;
    size_t off;
    size_t i;

    if (!eb && expected_len > 0) {
        btest_sbuf_append_str(sb, "binary diff: expected pointer is NULL with non-zero length\n");
        return;
    }
    if (!ab && actual_len > 0) {
        btest_sbuf_append_str(sb, "binary diff: actual pointer is NULL with non-zero length\n");
        return;
    }

    max_len = (expected_len > actual_len) ? expected_len : actual_len;
    min_len = (expected_len < actual_len) ? expected_len : actual_len;

    for (i = 0; i < min_len; ++i) {
        if (eb[i] != ab[i]) {
            if (first_diff == SIZE_MAX) first_diff = i;
            ++total_diffs;
        }
    }
    if (expected_len != actual_len) {
        if (first_diff == SIZE_MAX) first_diff = min_len;
        total_diffs += (max_len - min_len);
    }
    if (total_diffs == 0) return;

    btest_sbuf_printf(
        sb,
        "Binary mismatch: expected %zu bytes, actual %zu bytes (%zu differing byte(s), first at offset 0x%04zx)\n",
        expected_len, actual_len, total_diffs, first_diff);
    btest_sbuf_append_str(
        sb,
        "Offset | Expected (hex)           | Actual (hex)             | ASCII (exp | act)\n"
        "-------+--------------------------+--------------------------+-------------------\n");

    for (off = 0; off < max_len; off += 8u) {
        bool row_diff = false;
        for (i = 0; i < 8u && (off + i) < max_len; ++i) {
            size_t idx = off + i;
            bool he = (idx < expected_len);
            bool ha = (idx < actual_len);
            if (he != ha || (he && ha && eb[idx] != ab[idx])) {
                row_diff = true;
                break;
            }
        }
        if (!row_diff) continue;

        btest_sbuf_printf(sb, "0x%04zx | ", off);
        for (i = 0; i < 8u; ++i) {
            size_t idx = off + i;
            if (idx < expected_len) btest_sbuf_printf(sb, "%02X ", (unsigned int)eb[idx]);
            else                    btest_sbuf_append_str(sb, "-- ");
        }
        btest_sbuf_append_str(sb, " | ");
        for (i = 0; i < 8u; ++i) {
            size_t idx = off + i;
            if (idx < actual_len) btest_sbuf_printf(sb, "%02X ", (unsigned int)ab[idx]);
            else                  btest_sbuf_append_str(sb, "-- ");
        }
        btest_sbuf_append_str(sb, " | ");
        for (i = 0; i < 8u; ++i) {
            size_t idx = off + i;
            if (idx < expected_len) {
                uint8_t c = eb[idx];
                btest_sbuf_append_char(sb, (c >= 0x20u && c <= 0x7Eu) ? (char)c : '.');
            } else {
                btest_sbuf_append_char(sb, ' ');
            }
        }
        btest_sbuf_append_str(sb, " | ");
        for (i = 0; i < 8u; ++i) {
            size_t idx = off + i;
            if (idx < actual_len) {
                uint8_t c = ab[idx];
                btest_sbuf_append_char(sb, (c >= 0x20u && c <= 0x7Eu) ? (char)c : '.');
            } else {
                btest_sbuf_append_char(sb, ' ');
            }
        }
        btest_sbuf_append_str(sb, "\n       | ");
        for (i = 0; i < 8u; ++i) {
            size_t idx = off + i;
            bool he = (idx < expected_len);
            bool ha = (idx < actual_len);
            bool d  = (idx < max_len) && (he != ha || (he && ha && eb[idx] != ab[idx]));
            btest_sbuf_append_str(sb, d ? "^^ " : "   ");
        }
        btest_sbuf_append_str(sb, " | ");
        for (i = 0; i < 8u; ++i) {
            size_t idx = off + i;
            bool he = (idx < expected_len);
            bool ha = (idx < actual_len);
            bool d  = (idx < max_len) && (he != ha || (he && ha && eb[idx] != ab[idx]));
            btest_sbuf_append_str(sb, d ? "^^ " : "   ");
        }
        btest_sbuf_append_str(sb, " |\n");
    }
}

BTEST_API btest_err_t btest_diff_bytes(
    const void *expected,
    size_t      expected_len,
    const void *actual,
    size_t      actual_len,
    char       *out_buf,
    size_t      buf_cap,
    size_t     *out_len)
{
    btest_sbuf_t sb;
    btest_err_t err;

    if (!out_buf && buf_cap > 0) return BTEST_ERR_INVALID_ARG;
    btest_sbuf_init(&sb, NULL);
    btest_format_bytes_diff_into(&sb, expected, expected_len, actual, actual_len);
    err = btest_sbuf_emit(&sb, NULL, out_buf, buf_cap, out_len);
    btest_sbuf_destroy(&sb);
    return err;
}

/* -------------------------------------------------------------------------
 * Assertion Backing Functions (`btest_assert_*`)
 * ------------------------------------------------------------------------- */
static const char *btest_cmp_op_str(btest_cmp_op_t op) {
    switch (op) {
        case BTEST_CMP_EQ: return "==";
        case BTEST_CMP_NE: return "!=";
        case BTEST_CMP_LT: return "<";
        case BTEST_CMP_LE: return "<=";
        case BTEST_CMP_GT: return ">";
        case BTEST_CMP_GE: return ">=";
        default:           return "?";
    }
}

BTEST_API bool btest_assert_bool(
    btest_ctx_t *ctx,
    bool         cond,
    const char  *expr_str,
    const char  *opt_msg,
    const char  *file,
    int          line,
    bool         is_fatal)
{
    btest_sbuf_t detail;
    if (cond) {
        btest_record_check_pass(ctx);
        return true;
    }
    btest_sbuf_init(&detail, ctx && ctx->runner ? ctx->runner->alloc : NULL);
    if (opt_msg && opt_msg[0] != '\0') {
        btest_sbuf_printf(&detail, "condition (%s) evaluated to false: %s",
                          expr_str ? expr_str : "false", opt_msg);
    } else {
        btest_sbuf_printf(&detail, "condition (%s) evaluated to false",
                          expr_str ? expr_str : "false");
    }
    btest_record_failure(
        ctx, file, line, is_fatal, 0, expr_str, detail.data ? detail.data : "check failed");
    btest_sbuf_destroy(&detail);
    if (is_fatal) btest_abort_case_now(ctx);
    return false;
}

BTEST_API bool btest_assert_cmp_i64(
    btest_ctx_t   *ctx,
    btest_cmp_op_t op,
    int64_t        lhs,
    int64_t        rhs,
    const char    *lhs_expr,
    const char    *rhs_expr,
    const char    *file,
    int            line,
    bool           is_fatal)
{
    bool ok = false;
    btest_alloc_t *a;
    btest_sbuf_t expr_sb;
    btest_sbuf_t detail_sb;

    switch (op) {
        case BTEST_CMP_EQ: ok = (lhs == rhs); break;
        case BTEST_CMP_NE: ok = (lhs != rhs); break;
        case BTEST_CMP_LT: ok = (lhs <  rhs); break;
        case BTEST_CMP_LE: ok = (lhs <= rhs); break;
        case BTEST_CMP_GT: ok = (lhs >  rhs); break;
        case BTEST_CMP_GE: ok = (lhs >= rhs); break;
    }
    if (ok) {
        btest_record_check_pass(ctx);
        return true;
    }

    a = (ctx && ctx->runner) ? ctx->runner->alloc : NULL;
    btest_sbuf_init(&expr_sb, a);
    btest_sbuf_init(&detail_sb, a);
    btest_sbuf_printf(&expr_sb, "%s %s %s", lhs_expr, btest_cmp_op_str(op), rhs_expr);
    btest_sbuf_printf(&detail_sb, "failed (%" PRId64 " %s %" PRId64 ") [lhs=%s, rhs=%s]",
                      lhs, btest_cmp_op_str(op), rhs, lhs_expr, rhs_expr);
    btest_record_failure(
        ctx, file, line, is_fatal, 0,
        expr_sb.data ? expr_sb.data : "",
        detail_sb.data ? detail_sb.data : "");
    btest_sbuf_destroy(&expr_sb);
    btest_sbuf_destroy(&detail_sb);
    if (is_fatal) btest_abort_case_now(ctx);
    return false;
}

BTEST_API bool btest_assert_cmp_u64(
    btest_ctx_t   *ctx,
    btest_cmp_op_t op,
    uint64_t       lhs,
    uint64_t       rhs,
    const char    *lhs_expr,
    const char    *rhs_expr,
    const char    *file,
    int            line,
    bool           is_fatal)
{
    bool ok = false;
    btest_alloc_t *a;
    btest_sbuf_t expr_sb;
    btest_sbuf_t detail_sb;

    switch (op) {
        case BTEST_CMP_EQ: ok = (lhs == rhs); break;
        case BTEST_CMP_NE: ok = (lhs != rhs); break;
        case BTEST_CMP_LT: ok = (lhs <  rhs); break;
        case BTEST_CMP_LE: ok = (lhs <= rhs); break;
        case BTEST_CMP_GT: ok = (lhs >  rhs); break;
        case BTEST_CMP_GE: ok = (lhs >= rhs); break;
    }
    if (ok) {
        btest_record_check_pass(ctx);
        return true;
    }

    a = (ctx && ctx->runner) ? ctx->runner->alloc : NULL;
    btest_sbuf_init(&expr_sb, a);
    btest_sbuf_init(&detail_sb, a);
    btest_sbuf_printf(&expr_sb, "%s %s %s", lhs_expr, btest_cmp_op_str(op), rhs_expr);
    btest_sbuf_printf(
        &detail_sb,
        "failed (%" PRIu64 " [0x%" PRIx64 "] %s %" PRIu64 " [0x%" PRIx64 "]) [lhs=%s, rhs=%s]",
        lhs, lhs, btest_cmp_op_str(op), rhs, rhs, lhs_expr, rhs_expr);
    btest_record_failure(
        ctx, file, line, is_fatal, 0,
        expr_sb.data ? expr_sb.data : "",
        detail_sb.data ? detail_sb.data : "");
    btest_sbuf_destroy(&expr_sb);
    btest_sbuf_destroy(&detail_sb);
    if (is_fatal) btest_abort_case_now(ctx);
    return false;
}

BTEST_API bool btest_assert_cmp_ptr(
    btest_ctx_t   *ctx,
    btest_cmp_op_t op,
    uintptr_t      lhs_addr,
    uintptr_t      rhs_addr,
    const char    *lhs_expr,
    const char    *rhs_expr,
    const char    *file,
    int            line,
    bool           is_fatal)
{
    bool ok = (op == BTEST_CMP_EQ) ? (lhs_addr == rhs_addr) : (lhs_addr != rhs_addr);
    btest_alloc_t *a;
    btest_sbuf_t expr_sb;
    btest_sbuf_t detail_sb;

    if (ok) {
        btest_record_check_pass(ctx);
        return true;
    }

    a = (ctx && ctx->runner) ? ctx->runner->alloc : NULL;
    btest_sbuf_init(&expr_sb, a);
    btest_sbuf_init(&detail_sb, a);
    btest_sbuf_printf(&expr_sb, "%s %s %s", lhs_expr, btest_cmp_op_str(op), rhs_expr);
    btest_sbuf_printf(&detail_sb, "pointer check failed (0x%" PRIxPTR " %s 0x%" PRIxPTR ")",
                      lhs_addr, btest_cmp_op_str(op), rhs_addr);
    btest_record_failure(
        ctx, file, line, is_fatal, 0,
        expr_sb.data ? expr_sb.data : "",
        detail_sb.data ? detail_sb.data : "");
    btest_sbuf_destroy(&expr_sb);
    btest_sbuf_destroy(&detail_sb);
    if (is_fatal) btest_abort_case_now(ctx);
    return false;
}

BTEST_API bool btest_assert_eq_str(
    btest_ctx_t *ctx,
    bool         expect_equal,
    const char  *actual,
    const char  *expected,
    const char  *actual_expr,
    const char  *expected_expr,
    const char  *file,
    int          line,
    bool         is_fatal)
{
    bool are_equal;
    bool ok;
    btest_alloc_t *a;
    btest_sbuf_t expr_sb;
    btest_sbuf_t detail_sb;

    if (actual == expected) {
        are_equal = true;
    } else if (!actual || !expected) {
        are_equal = false;
    } else {
        are_equal = (strcmp(actual, expected) == 0);
    }

    ok = expect_equal ? are_equal : !are_equal;
    if (ok) {
        btest_record_check_pass(ctx);
        return true;
    }

    a = (ctx && ctx->runner) ? ctx->runner->alloc : NULL;
    btest_sbuf_init(&expr_sb, a);
    btest_sbuf_init(&detail_sb, a);
    btest_sbuf_printf(&expr_sb, "%s %s %s",
                      actual_expr, expect_equal ? "==" : "!=", expected_expr);
    if (expect_equal) {
        btest_format_strings_diff_into(&detail_sb, expected, actual);
    } else {
        btest_sbuf_printf(&detail_sb, "strings unexpectedly equal: \"%s\"",
                          actual ? actual : "<NULL>");
    }
    btest_record_failure(
        ctx, file, line, is_fatal, 0,
        expr_sb.data ? expr_sb.data : "",
        detail_sb.data ? detail_sb.data : "");
    btest_sbuf_destroy(&expr_sb);
    btest_sbuf_destroy(&detail_sb);
    if (is_fatal) btest_abort_case_now(ctx);
    return false;
}

BTEST_API bool btest_assert_eq_mem(
    btest_ctx_t *ctx,
    const void  *actual,
    const void  *expected,
    size_t       len,
    const char  *actual_expr,
    const char  *expected_expr,
    const char  *file,
    int          line,
    bool         is_fatal)
{
    bool ok;
    btest_alloc_t *a;
    btest_sbuf_t expr_sb;
    btest_sbuf_t detail_sb;

    if (len == 0) {
        ok = true;
    } else if (!actual || !expected) {
        ok = (actual == expected);
    } else {
        ok = (memcmp(actual, expected, len) == 0);
    }

    if (ok) {
        btest_record_check_pass(ctx);
        return true;
    }

    a = (ctx && ctx->runner) ? ctx->runner->alloc : NULL;
    btest_sbuf_init(&expr_sb, a);
    btest_sbuf_init(&detail_sb, a);
    btest_sbuf_printf(&expr_sb, "memcmp(%s, %s, %zu) == 0", actual_expr, expected_expr, len);
    btest_format_bytes_diff_into(&detail_sb, expected, len, actual, len);
    btest_record_failure(
        ctx, file, line, is_fatal, 0,
        expr_sb.data ? expr_sb.data : "",
        detail_sb.data ? detail_sb.data : "");
    btest_sbuf_destroy(&expr_sb);
    btest_sbuf_destroy(&detail_sb);
    if (is_fatal) btest_abort_case_now(ctx);
    return false;
}

BTEST_API bool btest_assert_close_f64(
    btest_ctx_t *ctx,
    double       lhs,
    double       rhs,
    double       rel_tol,
    const char  *lhs_expr,
    const char  *rhs_expr,
    const char  *file,
    int          line,
    bool         is_fatal)
{
    btest_alloc_t *a;
    btest_sbuf_t expr_sb;
    btest_sbuf_t detail_sb;
    double abs_diff;

    if (btest_float_close_rel(lhs, rhs, rel_tol)) {
        btest_record_check_pass(ctx);
        return true;
    }

    a = (ctx && ctx->runner) ? ctx->runner->alloc : NULL;
    btest_sbuf_init(&expr_sb, a);
    btest_sbuf_init(&detail_sb, a);
    abs_diff = fabs(lhs - rhs);
    btest_sbuf_printf(&expr_sb, "close_rel(%s, %s, %.3e)", lhs_expr, rhs_expr, rel_tol);
    btest_sbuf_printf(
        &detail_sb,
        "float relative tolerance failed: %.17g vs %.17g (|diff|=%.17g, rel_tol=%.17g)",
        lhs, rhs, abs_diff, rel_tol);
    btest_record_failure(
        ctx, file, line, is_fatal, 0,
        expr_sb.data ? expr_sb.data : "",
        detail_sb.data ? detail_sb.data : "");
    btest_sbuf_destroy(&expr_sb);
    btest_sbuf_destroy(&detail_sb);
    if (is_fatal) btest_abort_case_now(ctx);
    return false;
}

BTEST_API bool btest_assert_small_f64(
    btest_ctx_t *ctx,
    double       val,
    double       abs_tol,
    const char  *val_expr,
    const char  *file,
    int          line,
    bool         is_fatal)
{
    btest_alloc_t *a;
    btest_sbuf_t expr_sb;
    btest_sbuf_t detail_sb;

    if (btest_float_small(val, abs_tol)) {
        btest_record_check_pass(ctx);
        return true;
    }

    a = (ctx && ctx->runner) ? ctx->runner->alloc : NULL;
    btest_sbuf_init(&expr_sb, a);
    btest_sbuf_init(&detail_sb, a);
    btest_sbuf_printf(&expr_sb, "|%s| <= %.3e", val_expr, abs_tol);
    btest_sbuf_printf(
        &detail_sb,
        "float smallness check failed: |%.17g| > %.17g", val, abs_tol);
    btest_record_failure(
        ctx, file, line, is_fatal, 0,
        expr_sb.data ? expr_sb.data : "",
        detail_sb.data ? detail_sb.data : "");
    btest_sbuf_destroy(&expr_sb);
    btest_sbuf_destroy(&detail_sb);
    if (is_fatal) btest_abort_case_now(ctx);
    return false;
}

BTEST_API bool btest_assert_ulp_f64(
    btest_ctx_t *ctx,
    double       lhs,
    double       rhs,
    uint64_t     max_ulps,
    const char  *lhs_expr,
    const char  *rhs_expr,
    const char  *file,
    int          line,
    bool         is_fatal)
{
    uint64_t dist = btest_float_ulp_dist(lhs, rhs);
    btest_alloc_t *a;
    btest_sbuf_t expr_sb;
    btest_sbuf_t detail_sb;

    if (dist <= max_ulps && dist != UINT64_MAX) {
        btest_record_check_pass(ctx);
        return true;
    }

    a = (ctx && ctx->runner) ? ctx->runner->alloc : NULL;
    btest_sbuf_init(&expr_sb, a);
    btest_sbuf_init(&detail_sb, a);
    btest_sbuf_printf(&expr_sb, "ulp_dist(%s, %s) <= %" PRIu64, lhs_expr, rhs_expr, max_ulps);
    if (dist == UINT64_MAX) {
        btest_sbuf_printf(
            &detail_sb,
            "float ULP check failed: %.17g vs %.17g (unordered/infinite, max_ulps=%" PRIu64 ")",
            lhs, rhs, max_ulps);
    } else {
        btest_sbuf_printf(
            &detail_sb,
            "float ULP check failed: %.17g vs %.17g (ulp_dist=%" PRIu64 " > max_ulps=%" PRIu64 ")",
            lhs, rhs, dist, max_ulps);
    }
    btest_record_failure(
        ctx, file, line, is_fatal, 0,
        expr_sb.data ? expr_sb.data : "",
        detail_sb.data ? detail_sb.data : "");
    btest_sbuf_destroy(&expr_sb);
    btest_sbuf_destroy(&detail_sb);
    if (is_fatal) btest_abort_case_now(ctx);
    return false;
}
