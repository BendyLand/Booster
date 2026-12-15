#ifdef USE_SINGLE_HEADER
#  define BDLL_HEADER_ONLY
#  include "bdll.h"
#else
#  include "bdll.h"
#endif

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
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
 * Self-binary exported symbols & static aliased symbols (tested via load_self)
 * ------------------------------------------------------------------------- */
BDLL_SYMBOL_EXPORT int bdll_test_exported_data = 1337;

BDLL_SYMBOL_EXPORT int bdll_test_exported_mul(int a, int b) {
    return a * b;
}

static int s_hidden_self_compute(int x) {
    return x * x + 5;
}

static const int s_hidden_self_magic = 9001;

BDLL_EXPORT_ALIAS(s_hidden_self_compute, self_compute);
BDLL_EXPORT_ALIAS(s_hidden_self_magic, self_magic);

/* -------------------------------------------------------------------------
 * 1. Program, Symbol, Function, & This-Line Location Introspection
 * ------------------------------------------------------------------------- */
static void test_locations_and_self(void) {
    char prog_path[BDLL_PATH_MAX];
    char sym_path[BDLL_PATH_MAX];
    char fn_path[BDLL_PATH_MAX];
    char line_path[BDLL_PATH_MAX];
    char tiny[4];

    CHECK(bdll_program_location(NULL, 10) == BDLL_ERR_INVALID_ARG);
    CHECK(bdll_program_location(prog_path, 0) == BDLL_ERR_INVALID_ARG);
    CHECK(bdll_program_location(prog_path, sizeof(prog_path)) == BDLL_OK);
    CHECK(prog_path[0] == '/');
    CHECK(bdll_program_location(tiny, sizeof(tiny)) == BDLL_ERR_BUFFER_TOO_SMALL);
    CHECK(strlen(tiny) == 3u);

    CHECK(bdll_symbol_location(&bdll_test_exported_data, sym_path, sizeof(sym_path)) == BDLL_OK);
    CHECK(strcmp(prog_path, sym_path) == 0);

    CHECK(BDLL_FUNCTION_LOCATION(bdll_test_exported_mul, fn_path, sizeof(fn_path)) == BDLL_OK);
    CHECK(strcmp(prog_path, fn_path) == 0);

    CHECK(bdll_this_line_location(line_path, sizeof(line_path)) == BDLL_OK);
    CHECK(strcmp(prog_path, line_path) == 0);

    /* Load self (`boost::dll::shared_library(program_location())`) */
    bdll_shared_lib_t self;
    bdll_init(&self);
    CHECK(!bdll_is_loaded(&self));
    CHECK(bdll_load_self(&self, BDLL_DEFAULT_MODE) == BDLL_OK);
    CHECK(bdll_is_loaded(&self));

    char self_loc[BDLL_PATH_MAX];
    CHECK(bdll_location(&self, self_loc, sizeof(self_loc)) == BDLL_OK);
    CHECK(strcmp(self_loc, prog_path) == 0);

    CHECK(bdll_has_symbol(&self, "bdll_test_exported_data"));
    CHECK(!bdll_has_symbol(&self, "bdll_nonexistent_symbol_xyz"));

    int *p_data = (int *)bdll_get_symbol(&self, "bdll_test_exported_data");
    CHECK(p_data != NULL && *p_data == 1337);

    int (*mul_fn)(int, int) = NULL;
    CHECK(BDLL_LOAD_FN(&self, "bdll_test_exported_mul", &mul_fn) == BDLL_OK);
    CHECK(mul_fn != NULL && mul_fn(6, 7) == 42);

    /* Verify BDLL_EXPORT_ALIAS resolution on static symbols in self */
    CHECK(bdll_has_alias(&self, "self_compute"));
    CHECK(bdll_has_alias(&self, "self_magic"));
    CHECK(!bdll_has_alias(&self, "no_such_alias"));

    const bdll_alias_desc_t *desc = bdll_get_alias_desc(&self, "self_compute");
    CHECK(desc != NULL);
    if (desc) {
        CHECK(strcmp(desc->alias_name, "self_compute") == 0);
        CHECK(strcmp(desc->target_name, "s_hidden_self_compute") == 0);
    }

    int (*comp_fn)(int) = NULL;
    CHECK(BDLL_LOAD_ALIASED_FN(&self, "self_compute", &comp_fn) == BDLL_OK);
    CHECK(comp_fn != NULL && comp_fn(8) == 69);

    const int *p_magic = (const int *)bdll_get_aliased_symbol(&self, "self_magic");
    CHECK(p_magic != NULL && *p_magic == 9001);

    CHECK(bdll_unload(&self) == BDLL_OK);
    CHECK(!bdll_is_loaded(&self));
}

/* -------------------------------------------------------------------------
 * 2. Decorated System Shared Library Loading & Error Diagnostics
 * ------------------------------------------------------------------------- */
static void test_decorated_system_lib_and_errors(void) {
    bdll_shared_lib_t lib;
    bdll_init(&lib);

    /* Failure path */
    CHECK(bdll_load(&lib, "/nonexistent_dir_xyz/libnope.so", BDLL_NOW) == BDLL_ERR_LOAD_FAILED);
    CHECK(!bdll_is_loaded(&lib));
    CHECK(strlen(bdll_last_error(&lib)) > 0u);
    CHECK(strlen(bdll_last_error(NULL)) > 0u);

    char loc_buf[64];
    CHECK(bdll_location(&lib, loc_buf, sizeof(loc_buf)) == BDLL_ERR_NOT_LOADED);

    /* Load libm using bare name "m" with BDLL_DECORATE */
    CHECK(bdll_load(&lib, "m", BDLL_LAZY | BDLL_LOCAL | BDLL_DECORATE) == BDLL_OK);
    CHECK(bdll_is_loaded(&lib));
    CHECK(strlen(bdll_location_cstr(&lib)) > 0u);

    double (*cos_fn)(double) = NULL;
    CHECK(BDLL_LOAD_FN(&lib, "cos", &cos_fn) == BDLL_OK);
    CHECK(cos_fn != NULL && fabs(cos_fn(0.0) - 1.0) < 1e-12);

    /* Missing symbol sets error and zeroes output fn ptr */
    CHECK(BDLL_LOAD_FN(&lib, "definitely_not_in_libm_123", &cos_fn) == BDLL_ERR_SYMBOL_NOT_FOUND);
    CHECK(cos_fn == NULL);
    CHECK(strlen(bdll_last_error(&lib)) > 0u);

    /* Invalid size check on bdll_get_function */
    char bad_slot = 0;
    CHECK(bdll_get_function(&lib, "cos", &bad_slot, sizeof(bad_slot)) == BDLL_ERR_INVALID_ARG);

    CHECK(bdll_unload(&lib) == BDLL_OK);
    CHECK(!bdll_is_loaded(&lib));
}

/* -------------------------------------------------------------------------
 * 3. Temporary `-fvisibility=hidden` Plugin `.so` in `/tmp` (unlinked clean)
 * ------------------------------------------------------------------------- */
static void derive_single_header_dir(char *out_dir, size_t cap) {
    /* __FILE__ points to `.../tests/test_bdll.c`; strip `tests/test_bdll.c` */
    const char *f = __FILE__;
    const char *p = strstr(f, "tests/test_bdll.c");
    if (p != NULL && p > f) {
        size_t prefix_len = (size_t)(p - f);
        char   probe[BDLL_PATH_MAX];
        (void)snprintf(probe, sizeof(probe), "%.*ssingle_header/bdll.h", (int)prefix_len, f);
        if (access(probe, F_OK) == 0) {
            (void)snprintf(out_dir, cap, "%.*ssingle_header", (int)prefix_len, f);
            return;
        }
    }
    if (access("single_header/bdll.h", F_OK) == 0) {
        (void)snprintf(out_dir, cap, "single_header");
    } else if (access("c/dll/single_header/bdll.h", F_OK) == 0) {
        (void)snprintf(out_dir, cap, "c/dll/single_header");
    } else {
        (void)snprintf(out_dir, cap, "../single_header");
    }
}

static void test_hidden_plugin_in_tmp(void) {
    pid_t pid = getpid();
    char  c_path[256];
    char  so_path[256];
    char  decor_stem[256];
    char  sh_dir[BDLL_PATH_MAX];
    char  cmd[BDLL_PATH_MAX * 2];

    derive_single_header_dir(sh_dir, sizeof(sh_dir));
    (void)snprintf(c_path, sizeof(c_path), "/tmp/bdll_plug_%d.c", (int)pid);
    (void)snprintf(so_path, sizeof(so_path), "/tmp/libbdll_plug_%d.so", (int)pid);
    (void)snprintf(decor_stem, sizeof(decor_stem), "/tmp/bdll_plug_%d", (int)pid);

    FILE *fp = fopen(c_path, "w");
    CHECK(fp != NULL);
    if (!fp) return;

    fputs(
        "#define BDLL_HEADER_ONLY\n"
        "#include \"bdll.h\"\n"
        "typedef struct { const char *name; int version; } plug_meta_t;\n"
        "static const plug_meta_t s_meta = { \"booster_demo_plugin\", 204 };\n"
        "static int s_secret_accumulate(int base, int step, int count) {\n"
        "    return base + step * count;\n"
        "}\n"
        "static int s_plugin_own_location(char *buf, size_t sz) {\n"
        "    return (int)bdll_this_line_location(buf, sz);\n"
        "}\n"
        "static int s_plugin_anchor(int v) { return v + 1; }\n"
        "BDLL_EXPORT_ALIAS(s_meta, plugin_metadata);\n"
        "BDLL_EXPORT_ALIAS(s_secret_accumulate, plugin_accumulate);\n"
        "BDLL_EXPORT_ALIAS(s_plugin_own_location, plugin_own_location);\n"
        "BDLL_EXPORT_ALIAS(s_plugin_anchor, plugin_anchor);\n",
        fp);
    fclose(fp);

    int n = snprintf(cmd,
                     sizeof(cmd),
                     "cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -fPIC -fvisibility=hidden -shared "
                     "-I\"%s\" \"%s\" -ldl -o \"%s\"",
                     sh_dir,
                     c_path,
                     so_path);
    CHECK(n > 0 && (size_t)n < sizeof(cmd));

    int rc = system(cmd);
    unlink(c_path);
    CHECK(rc == 0);
    if (rc != 0) {
        unlink(so_path);
        return;
    }

    bdll_shared_lib_t plug;
    bdll_init(&plug);

    /* Load via undecorated `/tmp/bdll_plug_<pid>` + BDLL_DECORATE -> `/tmp/libbdll_plug_<pid>.so` */
    CHECK(bdll_load(&plug, decor_stem, BDLL_NOW | BDLL_LOCAL | BDLL_DECORATE) == BDLL_OK);
    CHECK(bdll_is_loaded(&plug));

    /* Underlying static symbols are NOT exported in .dynsym */
    CHECK(!bdll_has_symbol(&plug, "s_secret_accumulate"));
    CHECK(!bdll_has_symbol(&plug, "s_meta"));

    /* Aliases ARE exported and callable! */
    CHECK(bdll_has_alias(&plug, "plugin_metadata"));
    CHECK(bdll_has_alias(&plug, "plugin_accumulate"));
    CHECK(bdll_has_alias(&plug, "plugin_anchor"));

    typedef struct {
        const char *name;
        int         version;
    } plug_meta_view_t;

    const plug_meta_view_t *meta = (const plug_meta_view_t *)bdll_get_aliased_symbol(&plug, "plugin_metadata");
    CHECK(meta != NULL);
    if (meta) {
        CHECK(strcmp(meta->name, "booster_demo_plugin") == 0);
        CHECK(meta->version == 204);
    }

    int (*acc_fn)(int, int, int) = NULL;
    CHECK(BDLL_LOAD_ALIASED_FN(&plug, "plugin_accumulate", &acc_fn) == BDLL_OK);
    CHECK(acc_fn != NULL && acc_fn(10, 3, 5) == 25);

    int (*anchor_fn)(int) = NULL;
    CHECK(BDLL_LOAD_ALIASED_FN(&plug, "plugin_anchor", &anchor_fn) == BDLL_OK);
    CHECK(anchor_fn != NULL && anchor_fn(9) == 10);

    int (*own_loc_fn)(char *, size_t) = NULL;
    char plug_line_loc[BDLL_PATH_MAX];
    CHECK(BDLL_LOAD_ALIASED_FN(&plug, "plugin_own_location", &own_loc_fn) == BDLL_OK);
    CHECK(own_loc_fn != NULL && own_loc_fn(plug_line_loc, sizeof(plug_line_loc)) == (int)BDLL_OK);

    /* Verify bdll_function_location & plugin this_line_location resolve the plugin `.so` path */
    char plug_fn_loc[BDLL_PATH_MAX];
    char prog_loc[BDLL_PATH_MAX];
    CHECK(BDLL_FUNCTION_LOCATION(anchor_fn, plug_fn_loc, sizeof(plug_fn_loc)) == BDLL_OK);
    CHECK(bdll_program_location(prog_loc, sizeof(prog_loc)) == BDLL_OK);
    CHECK(strcmp(plug_fn_loc, prog_loc) != 0);
    CHECK(strstr(plug_fn_loc, "libbdll_plug_") != NULL);
    CHECK(strcmp(plug_fn_loc, bdll_location_cstr(&plug)) == 0);
    CHECK(strcmp(plug_line_loc, plug_fn_loc) == 0);

    CHECK(bdll_unload(&plug) == BDLL_OK);
    unlink(so_path);
}

int main(void) {
    CHECK(strcmp(bdll_err_str(BDLL_OK), "ok") == 0);
    test_locations_and_self();
    test_decorated_system_lib_and_errors();
    test_hidden_plugin_in_tmp();

    if (g_fails != 0) {
        fprintf(stderr, "FAILED: %d / %d checks failed\n", g_fails, g_checks);
        return 1;
    }
    printf("PASS: all %d assertions succeeded\n", g_checks);
    return 0;
}
