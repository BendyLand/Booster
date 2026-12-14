#ifndef _POSIX_C_SOURCE
#  define _POSIX_C_SOURCE 200809L
#endif

#ifdef USE_SINGLE_HEADER
#  define BPO_HEADER_ONLY
#  include "bpo.h"
#else
#  include "bpo.h"
#endif

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int g_checks = 0;
static int g_fails  = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond); \
        g_fails++; \
    } \
} while (0)

/* -------------------------------------------------------------------------
 * Tracking Allocator (`booster_alloc_t` / `bpo_alloc_t`)
 * ------------------------------------------------------------------------- */
typedef struct {
    size_t active_blocks;
    size_t active_bytes;
} track_ctx_t;

static void *track_alloc_fn(size_t bytes, size_t align, void *ctx) {
    track_ctx_t *t = (track_ctx_t *)ctx;
    if (bytes == 0) bytes = 1u;
    if (align < 16u) align = 16u;
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) return NULL;
    uintptr_t start = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    t->active_blocks++;
    t->active_bytes += bytes;
    return (void *)aligned;
}

static void track_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)align;
    track_ctx_t *t = (track_ctx_t *)ctx;
    if (!ptr) return;
    if (bytes == 0) bytes = 1u;
    t->active_blocks--;
    t->active_bytes -= bytes;
    free(((void **)ptr)[-1]);
}

/* Port range validator callback (1..65535) */
static bool validate_port(
    const char      *opt_name,
    const bpo_val_t *val,
    char            *err_buf,
    size_t           err_cap,
    void            *ctx)
{
    (void)opt_name;
    int *called = (int *)ctx;
    if (called) (*called)++;
    if (val->type != BPO_TYPE_INT64 || val->as.i64 < 1 || val->as.i64 > 65535) {
        (void)snprintf(err_buf, err_cap, "port %lld out of valid range 1..65535",
                       (long long)val->as.i64);
        return false;
    }
    return true;
}

/* -------------------------------------------------------------------------
 * 1. Declarative Option Tables, Short/Long/Bundled/Implicit/Multitoken/Positional
 * ------------------------------------------------------------------------- */
static void test_declarative_cli_and_bindings(void) {
    track_ctx_t tctx = { 0, 0 };
    bpo_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    bool            flag_color   = true;
    int64_t         verbosity    = 0;
    int64_t         opt_level    = 0;
    uint64_t        jobs         = 0;
    double          threshold    = 0.0;
    const char     *output_file  = NULL;
    const char     *debug_mode   = NULL;
    bpo_str_slice_t inc_dirs     = { NULL, 0 };
    bpo_str_slice_t coords       = { NULL, 0 };
    bpo_str_slice_t input_files  = { NULL, 0 };
    int             port_checks  = 0;
    int64_t         port         = 0;

    const bpo_opt_spec_t table[] = {
        { "color",       'C',  BPO_TYPE_BOOL,        BPO_OPT_NEGATABLE,  NULL,   "Enable ANSI color",    "true",  NULL,   NULL,        &flag_color,  NULL,          NULL },
        { "verbose,v",   '\0', BPO_TYPE_COUNT,       BPO_OPT_COMPOSING,  NULL,   "Increase verbosity",   NULL,    NULL,   NULL,        &verbosity,   NULL,          NULL },
        { "optimize,O",  '\0', BPO_TYPE_INT64,       BPO_OPT_NONE,       "LVL",  "Optimization level",   "0",     NULL,   NULL,        &opt_level,   NULL,          NULL },
        { "jobs,j",      '\0', BPO_TYPE_UINT64,      BPO_OPT_NONE,       "N",    "Parallel worker jobs", "4",     NULL,   "BUILD_JOBS",&jobs,        NULL,          NULL },
        { "threshold,t", '\0', BPO_TYPE_DOUBLE,      BPO_OPT_NONE,       "FLOAT","Score threshold",      "0.5",   NULL,   NULL,        &threshold,   NULL,          NULL },
        { "output,o",    '\0', BPO_TYPE_STRING,      BPO_OPT_REQUIRED,   "FILE", "Output artifact path", NULL,    NULL,   NULL,        &output_file, NULL,          NULL },
        { "debug-info,g",'\0', BPO_TYPE_STRING,      BPO_OPT_NONE,       "FMT",  "Emit debug symbols",   "none",  "dwarf",NULL,        &debug_mode,  NULL,          NULL },
        { "include,I",   '\0', BPO_TYPE_STRING_LIST, BPO_OPT_COMPOSING,  "DIR",  "Header search path",   NULL,    NULL,   NULL,        &inc_dirs,    NULL,          NULL },
        { "coords",      '\0', BPO_TYPE_STRING_LIST, BPO_OPT_MULTITOKEN, "NUM",  "Signed coordinates",   NULL,    NULL,   NULL,        &coords,      NULL,          NULL },
        { "port,p",      '\0', BPO_TYPE_INT64,       BPO_OPT_NONE,       "PORT", "Diagnostic port",      "8080",  NULL,   NULL,        &port,        validate_port, &port_checks },
        { "input-file",  '\0', BPO_TYPE_STRING_LIST, BPO_OPT_HIDDEN,     "SRC",  "Positional inputs",    NULL,    NULL,   NULL,        &input_files, NULL,          NULL },
        BPO_OPT_END
    };

    bpo_desc_t desc;
    bpo_error_t err;
    CHECK(bpo_desc_init(&desc, "Compiler options", 80, &talloc));
    CHECK(bpo_desc_add_specs(&desc, table, &err));

    /* Duplicate detection */
    CHECK(!bpo_desc_add_flag(&desc, "color", "dup", NULL, &err));
    CHECK(err.code == BPO_ERR_INVALID_SPEC);
    CHECK(!bpo_desc_add_flag(&desc, "other,v", "dup short", NULL, &err));
    CHECK(err.code == BPO_ERR_INVALID_SPEC);

    bpo_pos_t pos;
    CHECK(bpo_pos_init(&pos, &talloc));
    CHECK(bpo_pos_add(&pos, "input-file", -1));
    CHECK(bpo_pos_max_total(&pos) == SIZE_MAX);

    const char *argv[] = {
        "mycc",
        "-vvvoapp.bin",          /* bundled repeatable `-vvv` + `-o` with attached `"app.bin"`! */
        "-O3",                   /* attached integer arg */
        "--no-color",            /* boolean negation */
        "--debug-info",          /* implicit value -> `"dwarf"` */
        "-I/usr/include",
        "--include=src/inc",
        "-I", "third_party",
        "--coords", "-10", "25", "-30", /* multitoken with negative integers! */
        "--threshold=0.875",
        "main.c",
        "-",                     /* single `-` stdin positional */
        "--",
        "--literal-dash-file.c"  /* positional after `--` */
    };
    int argc = (int)(sizeof(argv) / sizeof(argv[0]));

    bpo_vm_t vm;
    CHECK(bpo_vm_init(&vm, &talloc));
    CHECK(bpo_parse_cmdline(&vm, &desc, &pos, argc, argv, BPO_STYLE_DEFAULT, &err));
    CHECK(bpo_notify(&vm, &desc, &err));

    CHECK(verbosity == 3 && bpo_vm_count(&vm, "verbose") == 3u);
    CHECK(output_file != NULL && strcmp(output_file, "app.bin") == 0);
    CHECK(opt_level == 3);
    CHECK(flag_color == false);
    CHECK(debug_mode != NULL && strcmp(debug_mode, "dwarf") == 0);
    CHECK(jobs == 4u && bpo_vm_defaulted(&vm, "jobs"));
    CHECK(!bpo_vm_defaulted(&vm, "optimize"));
    CHECK(fabs(threshold - 0.875) < 1e-9);
    CHECK(port == 8080 && port_checks == 1);

    CHECK(inc_dirs.count == 3u);
    CHECK(strcmp(inc_dirs.items[0], "/usr/include") == 0);
    CHECK(strcmp(inc_dirs.items[1], "src/inc") == 0);
    CHECK(strcmp(inc_dirs.items[2], "third_party") == 0);

    CHECK(coords.count == 3u);
    CHECK(strcmp(coords.items[0], "-10") == 0);
    CHECK(strcmp(coords.items[1], "25") == 0);
    CHECK(strcmp(coords.items[2], "-30") == 0);

    CHECK(input_files.count == 3u);
    CHECK(strcmp(input_files.items[0], "main.c") == 0);
    CHECK(strcmp(input_files.items[1], "-") == 0);
    CHECK(strcmp(input_files.items[2], "--literal-dash-file.c") == 0);

    /* Explicit `=VAL` overrides implicit_val on `--debug-info=stabs` */
    bpo_vm_clear(&vm);
    const char *argv2[] = { "mycc", "-o", "x.out", "--debug-info=stabs", "-p", "99999" };
    CHECK(bpo_parse_cmdline(&vm, &desc, &pos, 6, argv2, BPO_STYLE_DEFAULT, &err));
    /* Port 99999 fails `validate_port` during `bpo_notify`! */
    CHECK(!bpo_notify(&vm, &desc, &err));
    CHECK(err.code == BPO_ERR_NOTIFY_FAILED);
    CHECK(strstr(err.message, "99999") != NULL);

    /* Missing required `--output` fails `bpo_notify` */
    bpo_vm_clear(&vm);
    const char *argv3[] = { "mycc", "-O2" };
    CHECK(bpo_parse_cmdline(&vm, &desc, &pos, 2, argv3, BPO_STYLE_DEFAULT, &err));
    CHECK(!bpo_notify(&vm, &desc, &err));
    CHECK(err.code == BPO_ERR_MISSING_REQUIRED);
    CHECK(strcmp(err.option, "output") == 0);

    /* Duplicate non-composing scalar `-O1 -O2` fails with `BPO_ERR_MULTIPLE_OCCURRENCES` */
    bpo_vm_clear(&vm);
    const char *argv4[] = { "mycc", "-o", "a.out", "-O1", "-O2" };
    CHECK(!bpo_parse_cmdline(&vm, &desc, &pos, 5, argv4, BPO_STYLE_DEFAULT, &err));
    CHECK(err.code == BPO_ERR_MULTIPLE_OCCURRENCES);

    bpo_vm_destroy(&vm);
    bpo_pos_destroy(&pos);
    bpo_desc_destroy(&desc);
    CHECK(tctx.active_blocks == 0 && tctx.active_bytes == 0);
}

/* -------------------------------------------------------------------------
 * 2. Subcommands, Prefix Guessing, & Unrecognized Token Collection
 * ------------------------------------------------------------------------- */
static void test_subcommands_and_styles(void) {
    bpo_error_t err;
    bpo_desc_t root, serve_desc, build_desc;
    bpo_pos_t serve_pos, build_pos;

    CHECK(bpo_desc_init(&root, "Global options", 76, NULL));
    CHECK(bpo_desc_set_usage(&root, "tool [GLOBAL-OPTS] <subcommand> [ARGS]"));
    CHECK(bpo_desc_add_count(&root, "verbose,v", "Global verbosity level", NULL, &err));
    CHECK(bpo_desc_add_option(&root, "config,c", BPO_TYPE_STRING, "PATH", "tool.ini", "Config path", NULL, &err));

    CHECK(bpo_desc_init(&serve_desc, "Serve options", 76, NULL));
    const bpo_opt_spec_t serve_specs[] = {
        { "host,H", '\0', BPO_TYPE_STRING, BPO_OPT_NONE,     "ADDR", "Bind address", "127.0.0.1", NULL, NULL, NULL, NULL, NULL },
        { "port,p", '\0', BPO_TYPE_INT64,  BPO_OPT_REQUIRED, "PORT", "Listen port",  NULL,        NULL, NULL, NULL, NULL, NULL },
        { "docroot",'\0', BPO_TYPE_STRING, BPO_OPT_HIDDEN,   "DIR",  "Root dir",     ".",         NULL, NULL, NULL, NULL, NULL },
        BPO_OPT_END
    };
    CHECK(bpo_desc_add_specs(&serve_desc, serve_specs, &err));
    CHECK(bpo_pos_init(&serve_pos, NULL));
    CHECK(bpo_pos_add(&serve_pos, "docroot", 1));

    CHECK(bpo_desc_init(&build_desc, "Build options", 76, NULL));
    const bpo_opt_spec_t build_specs[] = {
        { "target",  't', BPO_TYPE_STRING, BPO_OPT_REQUIRED, "NAME", "Target triple", NULL, NULL, NULL, NULL, NULL, NULL },
        { "release", 'r', BPO_TYPE_BOOL,   BPO_OPT_NONE,     NULL,   "Release build", NULL, NULL, NULL, NULL, NULL, NULL },
        BPO_OPT_END
    };
    CHECK(bpo_desc_add_specs(&build_desc, build_specs, &err));
    CHECK(bpo_pos_init(&build_pos, NULL));

    CHECK(bpo_desc_add_subcmd(&root, "serve", "Run local HTTP static file server", &serve_desc, &serve_pos, &err));
    CHECK(bpo_desc_add_subcmd(&root, "build", "Compile project artifacts for deployment", &build_desc, &build_pos, &err));

    /* Global `-v` before `serve` AND global `-v` after `serve` both accumulate! */
    bpo_vm_t vm;
    CHECK(bpo_vm_init(&vm, NULL));
    const char *argv_serve[] = { "tool", "-v", "serve", "--port", "9000", "/var/www", "-v" };
    CHECK(bpo_parse_cmdline(&vm, &root, NULL, 7, argv_serve, BPO_STYLE_DEFAULT, &err));
    /* Note: `build`'s required `--target` is NOT enforced when `serve` is the active subcommand! */
    CHECK(bpo_notify(&vm, &root, &err));
    CHECK(bpo_vm_subcommand(&vm) != NULL && strcmp(bpo_vm_subcommand(&vm), "serve") == 0);
    CHECK(bpo_vm_get_i64(&vm, "verbose", 0) == 2);
    CHECK(bpo_vm_get_i64(&vm, "port", 0) == 9000);
    CHECK(strcmp(bpo_vm_get_str(&vm, "docroot", ""), "/var/www") == 0);
    CHECK(strcmp(bpo_vm_get_str(&vm, "host", ""), "127.0.0.1") == 0);

    /* Prefix guessing (`BPO_STYLE_ALLOW_GUESSING`) & `BPO_STYLE_ALLOW_UNREGISTERED` */
    bpo_desc_t gdesc;
    CHECK(bpo_desc_init(&gdesc, "Guessing", 80, NULL));
    CHECK(bpo_desc_add_option(&gdesc, "timeout", BPO_TYPE_INT64, "MS", NULL, "Timeout", NULL, &err));
    CHECK(bpo_desc_add_option(&gdesc, "threads", BPO_TYPE_INT64, "N",  NULL, "Threads", NULL, &err));

    bpo_vm_clear(&vm);
    const char *argv_amb[] = { "app", "--t=5" }; /* Ambiguous: matches both `timeout` and `threads` */
    CHECK(!bpo_parse_cmdline(&vm, &gdesc, NULL, 2, argv_amb, BPO_STYLE_ALLOW_GUESSING, &err));
    CHECK(err.code == BPO_ERR_AMBIGUOUS_OPTION);

    bpo_vm_clear(&vm);
    const char *argv_guess[] = { "app", "--time=250", "--extra-plugin=foo", "-Z", "pos1" };
    CHECK(bpo_parse_cmdline(&vm, &gdesc, NULL, 5, argv_guess,
                            BPO_STYLE_ALLOW_GUESSING | BPO_STYLE_ALLOW_UNREGISTERED | BPO_STYLE_ALLOW_UNMAPPED_POS,
                            &err));
    CHECK(bpo_vm_get_i64(&vm, "timeout", 0) == 250);
    const char *const *unreg = NULL;
    CHECK(bpo_vm_unrecognized(&vm, &unreg) == 2u);
    CHECK(strcmp(unreg[0], "--extra-plugin=foo") == 0);
    CHECK(strcmp(unreg[1], "-Z") == 0);
    const char *const *unpos = NULL;
    CHECK(bpo_vm_unmapped_positionals(&vm, &unpos) == 1u);
    CHECK(strcmp(unpos[0], "pos1") == 0);

    bpo_desc_destroy(&gdesc);
    bpo_vm_destroy(&vm);
    bpo_pos_destroy(&build_pos);
    bpo_pos_destroy(&serve_pos);
    bpo_desc_destroy(&build_desc);
    bpo_desc_destroy(&serve_desc);
    bpo_desc_destroy(&root);
}

/* -------------------------------------------------------------------------
 * 3. `.ini` / `KEY=VALUE` Config, Environment Variables, & Layered Precedence
 * ------------------------------------------------------------------------- */
static const char *custom_env_mapper(const char *env_name, char *buf, size_t cap, void *ctx) {
    (void)ctx;
    if (strcmp(env_name, "LEGACY_DB_URI") == 0) {
        (void)snprintf(buf, cap, "db.uri");
        return buf;
    }
    return NULL;
}

static void test_config_env_and_layered_precedence(void) {
    bpo_error_t err;
    bpo_desc_t desc;
    CHECK(bpo_desc_init(&desc, "Service options", 80, NULL));

    const bpo_opt_spec_t specs[] = {
        { "log-level",   'l',  BPO_TYPE_STRING,      BPO_OPT_NONE,      "LVL", "Log level",    "info",      NULL, NULL,           NULL, NULL, NULL },
        { "server.host", '\0', BPO_TYPE_STRING,      BPO_OPT_NONE,      "HOST","Server host",  "0.0.0.0",   NULL, NULL,           NULL, NULL, NULL },
        { "server.port", 'p',  BPO_TYPE_INT64,       BPO_OPT_NONE,      "PORT","Server port",  "8000",      NULL, "SVC_PORT_ALT", NULL, NULL, NULL },
        { "server.tls",  '\0', BPO_TYPE_BOOL,        BPO_OPT_NONE,      NULL,  "Enable TLS",   "false",     NULL, NULL,           NULL, NULL, NULL },
        { "banner",      '\0', BPO_TYPE_STRING,      BPO_OPT_NONE,      "TXT", "Banner text",  "hello",     NULL, NULL,           NULL, NULL, NULL },
        { "db.uri",      '\0', BPO_TYPE_STRING,      BPO_OPT_NONE,      "URI", "Database URI", "sqlite://", NULL, NULL,           NULL, NULL, NULL },
        { "plugin",      '\0', BPO_TYPE_STRING_LIST, BPO_OPT_COMPOSING, "NAME","Load plugin",  NULL,        NULL, NULL,           NULL, NULL, NULL },
        BPO_OPT_END
    };
    CHECK(bpo_desc_add_specs(&desc, specs, &err));

    /* Write temporary `.ini` file to test `bpo_parse_config_file` */
    char cfg_path[128];
    (void)snprintf(cfg_path, sizeof(cfg_path), "/tmp/bpo_test_%ld.ini", (long)getpid());
    FILE *fp = fopen(cfg_path, "wb");
    CHECK(fp != NULL);
    const char *ini_text =
        "# Top-level settings\n"
        "log-level = warn ; inline comment\n"
        "banner = \"Welcome\\n\\\"Booster\\\"!\" # escaped quotes & newline\n"
        "plugin = metrics\n"
        "\n"
        "[server]\n"
        "host = '10.0.0.5'\n"
        "port = 8443\n"
        "tls  = yes\n"
        "extra_ignored = 123\n";
    if (fp) {
        (void)fwrite(ini_text, 1u, strlen(ini_text), fp);
        fclose(fp);
    }

    /* Layer 1 (highest priority): Command line sets `server.port = 9999` and `plugin = auth` */
    bpo_vm_t vm;
    CHECK(bpo_vm_init(&vm, NULL));
    const char *argv[] = { "svc", "-p", "9999", "--plugin=auth" };
    CHECK(bpo_parse_cmdline(&vm, &desc, NULL, 4, argv, BPO_STYLE_DEFAULT, &err));

    /* Layer 2: Config file sets `log-level=warn`, `server.host=10.0.0.5`, `server.port=8443` (loses to CLI!), `plugin=metrics` (composes!) */
    CHECK(!bpo_parse_config_file(&vm, &desc, cfg_path, false, &err));
    CHECK(err.code == BPO_ERR_UNKNOWN_OPTION && err.line == 10u); /* `server.extra_ignored` on line 10! */

    bpo_vm_clear(&vm);
    CHECK(bpo_parse_cmdline(&vm, &desc, NULL, 4, argv, BPO_STYLE_DEFAULT, &err));
    CHECK(bpo_parse_config_file(&vm, &desc, cfg_path, true, &err));
    (void)unlink(cfg_path);

    /* Layer 3: Environment sets `SVC_LOG_LEVEL=debug` (loses to Config `warn`!),
     *          `SVC_PORT_ALT=7777` (loses to CLI `9999`!),
     *          `SVC_PLUGIN=tracing` (composes!),
     *          and custom mapper `LEGACY_DB_URI=postgres://db` (wins over Default!) */
    const char *envp[] = {
        "SVC_LOG_LEVEL=debug",
        "SVC_PORT_ALT=7777",
        "SVC_PLUGIN=tracing",
        "LEGACY_DB_URI=postgres://db",
        NULL
    };
    CHECK(bpo_parse_env(&vm, &desc, "SVC_", envp, &err));
    CHECK(bpo_parse_env_custom(&vm, &desc, custom_env_mapper, NULL, envp, &err));

    /* Layer 4: Defaults via `bpo_notify` */
    CHECK(bpo_notify(&vm, &desc, &err));

    /* Verify exact layered priority: CLI > Config > Env > Default */
    CHECK(bpo_vm_get_i64(&vm, "server.port", 0) == 9999);
    CHECK(bpo_vm_source(&vm, "server.port") == BPO_SRC_CMDLINE);

    CHECK(strcmp(bpo_vm_get_str(&vm, "log-level", ""), "warn") == 0);
    CHECK(bpo_vm_source(&vm, "log-level") == BPO_SRC_CONFIG);

    CHECK(strcmp(bpo_vm_get_str(&vm, "server.host", ""), "10.0.0.5") == 0);
    CHECK(bpo_vm_get_bool(&vm, "server.tls", false) == true);
    CHECK(strcmp(bpo_vm_get_str(&vm, "banner", ""), "Welcome\n\"Booster\"!") == 0);

    CHECK(strcmp(bpo_vm_get_str(&vm, "db.uri", ""), "postgres://db") == 0);
    CHECK(bpo_vm_source(&vm, "db.uri") == BPO_SRC_ENV);
    CHECK(!bpo_vm_defaulted(&vm, "db.uri"));

    /* Composing `plugin` accumulated across CLI + Config + Env in order! */
    const char *const *plugins = NULL;
    CHECK(bpo_vm_get_str_list(&vm, "plugin", &plugins) == 3u);
    CHECK(strcmp(plugins[0], "auth") == 0);
    CHECK(strcmp(plugins[1], "metrics") == 0);
    CHECK(strcmp(plugins[2], "tracing") == 0);

    /* Also test live process `environ` (`envp == NULL`) */
    CHECK(setenv("BPO_LIVE_SERVER_HOST", "192.168.1.50", 1) == 0);
    bpo_vm_clear(&vm);
    CHECK(bpo_parse_env(&vm, &desc, "BPO_LIVE_", NULL, &err));
    CHECK(bpo_notify(&vm, &desc, &err));
    CHECK(strcmp(bpo_vm_get_str(&vm, "server.host", ""), "192.168.1.50") == 0);
    CHECK(bpo_vm_defaulted(&vm, "log-level") == true);
    (void)unsetenv("BPO_LIVE_SERVER_HOST");

    /* Malformed `.ini` syntax error line numbers */
    CHECK(!bpo_parse_config_str(&vm, &desc, "server.port = 80\n[unclosed_section\n", true, &err));
    CHECK(err.code == BPO_ERR_CONFIG_SYNTAX && err.line == 2u);

    CHECK(!bpo_parse_config_str(&vm, &desc, "banner = \"unterminated\n", true, &err));
    CHECK(err.code == BPO_ERR_CONFIG_SYNTAX && err.line == 1u);

    bpo_vm_destroy(&vm);
    bpo_desc_destroy(&desc);
}

/* -------------------------------------------------------------------------
 * 4. Grouped `options_description` & Column-Aligned `--help` Formatting
 * ------------------------------------------------------------------------- */
static void test_grouped_help_formatting(void) {
    bpo_error_t err;
    bpo_desc_t general, network, combined;
    CHECK(bpo_desc_init(&general, "General options", 68, NULL));
    CHECK(bpo_desc_add_flag(&general, "help,h", "Display this help message and exit immediately", NULL, &err));
    const bpo_opt_spec_t color_sp = {
        "color,c", '\0', BPO_TYPE_STRING, BPO_OPT_NONE, "WHEN",
        "Colorize diagnostic output across terminal streams", "auto", "always", NULL, NULL, NULL, NULL
    };
    CHECK(bpo_desc_add(&general, &color_sp, &err));

    CHECK(bpo_desc_init(&network, "Network options", 68, NULL));
    const bpo_opt_spec_t net_specs[] = {
        { "endpoint,e", '\0', BPO_TYPE_STRING, BPO_OPT_REQUIRED,  "URL", "Remote upstream endpoint URL", NULL,   NULL, "APP_ENDPOINT", NULL, NULL, NULL },
        { "cache",      '\0', BPO_TYPE_BOOL,   BPO_OPT_NEGATABLE, NULL,  "Enable persistent response cache", "true", NULL, NULL, NULL, NULL, NULL },
        { "secret-key", '\0', BPO_TYPE_STRING, BPO_OPT_HIDDEN,    "KEY", "Internal secret", NULL, NULL, NULL, NULL, NULL, NULL },
        BPO_OPT_END
    };
    CHECK(bpo_desc_add_specs(&network, net_specs, &err));

    CHECK(bpo_desc_init(&combined, NULL, 68, NULL));
    CHECK(bpo_desc_set_usage(&combined, "client [OPTIONS] <command>"));
    CHECK(bpo_desc_add_group(&combined, &general, &err));
    CHECK(bpo_desc_add_group(&combined, &network, &err));
    CHECK(bpo_desc_add_subcmd(&combined, "sync", "Synchronize local workspace state with remote upstream", NULL, NULL, &err));

    size_t len = bpo_desc_format_help(&combined, NULL, 0);
    CHECK(len > 100u);
    char *help = (char *)malloc(len + 1u);
    CHECK(help != NULL);
    if (help) {
        CHECK(bpo_desc_format_help(&combined, help, len + 1u) == len);
        CHECK(strstr(help, "Usage: client [OPTIONS] <command>\n") != NULL);
        CHECK(strstr(help, "General options:\n") != NULL);
        CHECK(strstr(help, "Network options:\n") != NULL);
        CHECK(strstr(help, "Subcommands:\n") != NULL);
        CHECK(strstr(help, "[=WHEN(=always)]") != NULL);
        CHECK(strstr(help, "(=auto)") != NULL);
        CHECK(strstr(help, "[required]") != NULL);
        CHECK(strstr(help, "(env: APP_ENDPOINT)") != NULL);
        CHECK(strstr(help, "--[no-]cache") != NULL);
        /* Hidden option MUST NOT appear in `--help`! */
        CHECK(strstr(help, "secret-key") == NULL);

        /* Verify no line exceeds configured `line_width` (68 cols) */
        const char *p = help;
        while (*p) {
            const char *nl = strchr(p, '\n');
            size_t lwidth = nl ? (size_t)(nl - p) : strlen(p);
            CHECK(lwidth <= 68u);
            if (!nl) break;
            p = nl + 1u;
        }
        free(help);
    }

    bpo_desc_destroy(&combined);
    bpo_desc_destroy(&network);
    bpo_desc_destroy(&general);
}

int main(void) {
    test_declarative_cli_and_bindings();
    test_subcommands_and_styles();
    test_config_env_and_layered_precedence();
    test_grouped_help_formatting();

    if (g_fails != 0) {
        fprintf(stderr, "FAILED: %d / %d assertions failed.\n", g_fails, g_checks);
        return 1;
    }
    printf("All %d assertions in test_bpo passed!\n", g_checks);
    return 0;
}
