/*
 * btest_report.c - Structured test reporters: Human-Readable (HRF), JUnit XML, and JSON
 */

#include "btest_internal.h"

static const char *btest_status_label_hrf(btest_case_status_t st) {
    switch (st) {
        case BTEST_CASE_PASSED:  return "PASS ";
        case BTEST_CASE_FAILED:  return "FAIL ";
        case BTEST_CASE_CRASHED: return "CRASH";
        case BTEST_CASE_SKIPPED: return "SKIP ";
        default:                 return "UNRUN";
    }
}

static const char *btest_status_label_json(btest_case_status_t st) {
    switch (st) {
        case BTEST_CASE_PASSED:  return "passed";
        case BTEST_CASE_FAILED:  return "failed";
        case BTEST_CASE_CRASHED: return "crashed";
        case BTEST_CASE_SKIPPED: return "skipped";
        default:                 return "not_run";
    }
}

static void btest_append_indented_multiline(btest_sbuf_t *sb, const char *text, const char *indent) {
    const char *p = text ? text : "";
    while (*p != '\0') {
        const char *nl = strchr(p, '\n');
        btest_sbuf_append_str(sb, indent);
        if (nl) {
            btest_sbuf_append_n(sb, p, (size_t)(nl - p) + 1u);
            p = nl + 1u;
        } else {
            btest_sbuf_append_str(sb, p);
            btest_sbuf_append_char(sb, '\n');
            break;
        }
    }
}

/* -------------------------------------------------------------------------
 * 1. Human-Readable Format (`btest_report_hrf`)
 * ------------------------------------------------------------------------- */
BTEST_API btest_err_t btest_report_hrf(
    const btest_runner_t *runner,
    FILE                 *opt_stream,
    char                 *opt_buf,
    size_t                buf_cap,
    size_t               *opt_out_len)
{
    btest_sbuf_t sb;
    btest_err_t err;
    size_t i;
    size_t j;

    if (!runner || (!opt_buf && buf_cap > 0)) return BTEST_ERR_INVALID_ARG;
    btest_sbuf_init(&sb, runner->alloc);

    btest_sbuf_printf(
        &sb,
        "=== btest execution report (%zu registered, %zu executed, %zu skipped) ===\n",
        runner->summary.total_registered,
        runner->summary.cases_run,
        runner->summary.cases_skipped);

    for (i = 0; i < runner->num_cases; ++i) {
        const btest_case_t *tc = &runner->cases[i];
        double dur_ms = (double)tc->duration_ns / 1000000.0;

        if (tc->status == BTEST_CASE_SKIPPED) continue;

        btest_sbuf_printf(
            &sb,
            "[%s] %-36s (%.3f ms, %" PRIu64 " check%s)\n",
            btest_status_label_hrf(tc->status),
            tc->full_name ? tc->full_name : "<unnamed>",
            dur_ms,
            tc->checks_run,
            (tc->checks_run == 1u) ? "" : "s");

        for (j = 0; j < tc->num_failures; ++j) {
            const btest_failure_t *f = &tc->failures[j];
            btest_sbuf_printf(
                &sb,
                "    %s:%d: %s%s%s\n",
                f->file ? f->file : "<unknown>",
                f->line,
                f->is_fatal ? "FATAL" : "ERROR",
                (f->expr && f->expr[0] != '\0') ? " in `" : "",
                (f->expr && f->expr[0] != '\0') ? f->expr : "");
            if (f->expr && f->expr[0] != '\0') {
                /* close backtick on previous line */
                sb.len--;
                btest_sbuf_append_str(&sb, "`\n");
            }
            if (f->detail && f->detail[0] != '\0') {
                btest_append_indented_multiline(&sb, f->detail, "      ");
            }
        }
    }

    btest_sbuf_printf(
        &sb,
        "----------------------------------------------------------------------\n"
        "Summary: %zu passed, %zu failed, %zu crashed, %zu skipped | "
        "Checks: %" PRIu64 " passed, %" PRIu64 " failed | Total: %.3f ms\n",
        runner->summary.cases_passed,
        runner->summary.cases_failed,
        runner->summary.cases_crashed,
        runner->summary.cases_skipped,
        runner->summary.passed_checks,
        runner->summary.failed_checks,
        (double)runner->summary.total_duration_ns / 1000000.0);

    err = btest_sbuf_emit(&sb, opt_stream, opt_buf, buf_cap, opt_out_len);
    btest_sbuf_destroy(&sb);
    return err;
}

/* -------------------------------------------------------------------------
 * 2. JUnit XML Format (`btest_report_junit_xml`)
 * ------------------------------------------------------------------------- */
static void btest_append_xml_escaped(btest_sbuf_t *sb, const char *s, bool is_attr) {
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    while (*p != '\0') {
        unsigned char c = *p++;
        switch (c) {
            case '&':  btest_sbuf_append_str(sb, "&amp;");  break;
            case '<':  btest_sbuf_append_str(sb, "&lt;");   break;
            case '>':  btest_sbuf_append_str(sb, "&gt;");   break;
            case '"':  btest_sbuf_append_str(sb, "&quot;"); break;
            case '\'': btest_sbuf_append_str(sb, "&apos;"); break;
            case '\n':
                if (is_attr) btest_sbuf_append_str(sb, "&#10;");
                else         btest_sbuf_append_char(sb, '\n');
                break;
            case '\r':
                if (is_attr) btest_sbuf_append_str(sb, "&#13;");
                break;
            case '\t':
                if (is_attr) btest_sbuf_append_str(sb, "&#9;");
                else         btest_sbuf_append_char(sb, '\t');
                break;
            default:
                /* Strip invalid XML 1.0 C0 control characters */
                if (c >= 0x20u) {
                    btest_sbuf_append_char(sb, (char)c);
                } else {
                    btest_sbuf_printf(sb, "\\x%02X", (unsigned int)c);
                }
                break;
        }
    }
}

BTEST_API btest_err_t btest_report_junit_xml(
    const btest_runner_t *runner,
    FILE                 *opt_stream,
    char                 *opt_buf,
    size_t                buf_cap,
    size_t               *opt_out_len)
{
    btest_sbuf_t sb;
    btest_err_t err;
    bool *visited = NULL;
    size_t i;
    size_t j;
    size_t k;

    if (!runner || (!opt_buf && buf_cap > 0)) return BTEST_ERR_INVALID_ARG;
    btest_sbuf_init(&sb, runner->alloc);

    if (runner->num_cases > 0) {
        visited = (bool *)btest_alloc_mem(runner->alloc, runner->num_cases * sizeof(bool));
        if (!visited) {
            btest_sbuf_destroy(&sb);
            return BTEST_ERR_OOM;
        }
        memset(visited, 0, runner->num_cases * sizeof(bool));
    }

    btest_sbuf_append_str(&sb, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
    btest_sbuf_printf(
        &sb,
        "<testsuites tests=\"%zu\" failures=\"%zu\" errors=\"%zu\" skipped=\"%zu\" time=\"%.6f\">\n",
        runner->summary.total_registered,
        runner->summary.cases_failed,
        runner->summary.cases_crashed,
        runner->summary.cases_skipped,
        (double)runner->summary.total_duration_ns * 1e-9);

    for (i = 0; i < runner->num_cases; ++i) {
        const char *suite;
        size_t s_tests    = 0;
        size_t s_failures = 0;
        size_t s_errors   = 0;
        size_t s_skipped  = 0;
        uint64_t s_ns     = 0;

        if (visited[i]) continue;
        suite = runner->cases[i].suite_name ? runner->cases[i].suite_name : "default";

        for (j = i; j < runner->num_cases; ++j) {
            const btest_case_t *tc = &runner->cases[j];
            const char *ts = tc->suite_name ? tc->suite_name : "default";
            if (strcmp(suite, ts) != 0) continue;
            s_tests++;
            s_ns += tc->duration_ns;
            if (tc->status == BTEST_CASE_FAILED)       s_failures++;
            else if (tc->status == BTEST_CASE_CRASHED) s_errors++;
            else if (tc->status == BTEST_CASE_SKIPPED) s_skipped++;
        }

        btest_sbuf_append_str(&sb, "  <testsuite name=\"");
        btest_append_xml_escaped(&sb, suite, true);
        btest_sbuf_printf(
            &sb,
            "\" tests=\"%zu\" failures=\"%zu\" errors=\"%zu\" skipped=\"%zu\" time=\"%.6f\">\n",
            s_tests, s_failures, s_errors, s_skipped, (double)s_ns * 1e-9);

        for (j = i; j < runner->num_cases; ++j) {
            const btest_case_t *tc = &runner->cases[j];
            const char *ts = tc->suite_name ? tc->suite_name : "default";
            if (strcmp(suite, ts) != 0) continue;
            visited[j] = true;

            btest_sbuf_append_str(&sb, "    <testcase classname=\"");
            btest_append_xml_escaped(&sb, suite, true);
            btest_sbuf_append_str(&sb, "\" name=\"");
            btest_append_xml_escaped(&sb, tc->case_name, true);
            btest_sbuf_printf(
                &sb, "\" assertions=\"%" PRIu64 "\" time=\"%.6f\"",
                tc->checks_run, (double)tc->duration_ns * 1e-9);

            if (tc->status == BTEST_CASE_PASSED || tc->status == BTEST_CASE_NOT_RUN) {
                btest_sbuf_append_str(&sb, "/>\n");
                continue;
            }

            btest_sbuf_append_str(&sb, ">\n");
            if (tc->status == BTEST_CASE_SKIPPED) {
                btest_sbuf_append_str(&sb, "      <skipped/>\n");
            }
            for (k = 0; k < tc->num_failures; ++k) {
                const btest_failure_t *f = &tc->failures[k];
                const char *tag = (f->signal_num > 0 && tc->status == BTEST_CASE_CRASHED)
                                ? "error" : "failure";
                const char *type_str = (f->signal_num > 0)
                                     ? btest_signal_name(f->signal_num)
                                     : (f->is_fatal ? "BTEST_REQUIRE" : "BTEST_CHECK");

                btest_sbuf_printf(&sb, "      <%s type=\"", tag);
                btest_append_xml_escaped(&sb, type_str, true);
                btest_sbuf_append_str(&sb, "\" message=\"");
                btest_append_xml_escaped(&sb, f->expr ? f->expr : "failure", true);
                btest_sbuf_append_str(&sb, "\">");
                btest_sbuf_printf(&sb, "%s:%d\n", f->file ? f->file : "<unknown>", f->line);
                btest_append_xml_escaped(&sb, f->detail ? f->detail : "", false);
                btest_sbuf_printf(&sb, "</%s>\n", tag);
            }
            btest_sbuf_append_str(&sb, "    </testcase>\n");
        }

        btest_sbuf_append_str(&sb, "  </testsuite>\n");
    }

    btest_sbuf_append_str(&sb, "</testsuites>\n");

    if (visited) {
        btest_free_mem(runner->alloc, visited, runner->num_cases * sizeof(bool));
    }

    err = btest_sbuf_emit(&sb, opt_stream, opt_buf, buf_cap, opt_out_len);
    btest_sbuf_destroy(&sb);
    return err;
}

/* -------------------------------------------------------------------------
 * 3. RFC 8259 JSON Format (`btest_report_json`)
 * ------------------------------------------------------------------------- */
static void btest_append_json_str(btest_sbuf_t *sb, const char *s) {
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    btest_sbuf_append_char(sb, '"');
    while (*p != '\0') {
        unsigned char c = *p++;
        switch (c) {
            case '"':  btest_sbuf_append_str(sb, "\\\""); break;
            case '\\': btest_sbuf_append_str(sb, "\\\\"); break;
            case '\b': btest_sbuf_append_str(sb, "\\b");  break;
            case '\f': btest_sbuf_append_str(sb, "\\f");  break;
            case '\n': btest_sbuf_append_str(sb, "\\n");  break;
            case '\r': btest_sbuf_append_str(sb, "\\r");  break;
            case '\t': btest_sbuf_append_str(sb, "\\t");  break;
            default:
                if (c < 0x20u) {
                    btest_sbuf_printf(sb, "\\u%04x", (unsigned int)c);
                } else {
                    btest_sbuf_append_char(sb, (char)c);
                }
                break;
        }
    }
    btest_sbuf_append_char(sb, '"');
}

BTEST_API btest_err_t btest_report_json(
    const btest_runner_t *runner,
    FILE                 *opt_stream,
    char                 *opt_buf,
    size_t                buf_cap,
    size_t               *opt_out_len)
{
    btest_sbuf_t sb;
    btest_err_t err;
    size_t i;
    size_t j;

    if (!runner || (!opt_buf && buf_cap > 0)) return BTEST_ERR_INVALID_ARG;
    btest_sbuf_init(&sb, runner->alloc);

    btest_sbuf_printf(
        &sb,
        "{\n"
        "  \"summary\": {\n"
        "    \"total_registered\": %zu,\n"
        "    \"cases_run\": %zu,\n"
        "    \"cases_passed\": %zu,\n"
        "    \"cases_failed\": %zu,\n"
        "    \"cases_crashed\": %zu,\n"
        "    \"cases_skipped\": %zu,\n"
        "    \"total_checks\": %" PRIu64 ",\n"
        "    \"passed_checks\": %" PRIu64 ",\n"
        "    \"failed_checks\": %" PRIu64 ",\n"
        "    \"total_duration_ns\": %" PRIu64 "\n"
        "  },\n"
        "  \"cases\": [",
        runner->summary.total_registered,
        runner->summary.cases_run,
        runner->summary.cases_passed,
        runner->summary.cases_failed,
        runner->summary.cases_crashed,
        runner->summary.cases_skipped,
        runner->summary.total_checks,
        runner->summary.passed_checks,
        runner->summary.failed_checks,
        runner->summary.total_duration_ns);

    for (i = 0; i < runner->num_cases; ++i) {
        const btest_case_t *tc = &runner->cases[i];
        btest_sbuf_append_str(&sb, (i == 0) ? "\n" : ",\n");
        btest_sbuf_append_str(&sb, "    {\n      \"suite\": ");
        btest_append_json_str(&sb, tc->suite_name);
        btest_sbuf_append_str(&sb, ",\n      \"name\": ");
        btest_append_json_str(&sb, tc->case_name);
        btest_sbuf_append_str(&sb, ",\n      \"full_name\": ");
        btest_append_json_str(&sb, tc->full_name);
        btest_sbuf_append_str(&sb, ",\n      \"status\": ");
        btest_append_json_str(&sb, btest_status_label_json(tc->status));
        btest_sbuf_printf(
            &sb,
            ",\n      \"duration_ns\": %" PRIu64
            ",\n      \"checks_run\": %" PRIu64
            ",\n      \"checks_passed\": %" PRIu64
            ",\n      \"checks_failed\": %" PRIu64
            ",\n      \"caught_signal\": %d"
            ",\n      \"failures\": [",
            tc->duration_ns,
            tc->checks_run,
            tc->checks_passed,
            tc->checks_failed,
            tc->caught_signal);

        for (j = 0; j < tc->num_failures; ++j) {
            const btest_failure_t *f = &tc->failures[j];
            btest_sbuf_append_str(&sb, (j == 0) ? "\n" : ",\n");
            btest_sbuf_append_str(&sb, "        {\n          \"file\": ");
            btest_append_json_str(&sb, f->file);
            btest_sbuf_printf(
                &sb,
                ",\n          \"line\": %d"
                ",\n          \"fatal\": %s"
                ",\n          \"signal\": %d"
                ",\n          \"expr\": ",
                f->line,
                f->is_fatal ? "true" : "false",
                f->signal_num);
            btest_append_json_str(&sb, f->expr);
            btest_sbuf_append_str(&sb, ",\n          \"detail\": ");
            btest_append_json_str(&sb, f->detail);
            btest_sbuf_append_str(&sb, "\n        }");
        }
        if (tc->num_failures > 0) {
            btest_sbuf_append_str(&sb, "\n      ");
        }
        btest_sbuf_append_str(&sb, "]\n    }");
    }

    if (runner->num_cases > 0) {
        btest_sbuf_append_char(&sb, '\n');
        btest_sbuf_append_str(&sb, "  ");
    }
    btest_sbuf_append_str(&sb, "]\n}\n");

    err = btest_sbuf_emit(&sb, opt_stream, opt_buf, buf_cap, opt_out_len);
    btest_sbuf_destroy(&sb);
    return err;
}
