/*
 * test_bfs.c - Comprehensive test suite for bfs (c/filesystem)
 *
 * Compiled twice:
 *   1. Dynamically linked against build/libbfs.so
 *   2. Standalone single-header-only via #define BFS_HEADER_ONLY
 */

#ifdef USE_SINGLE_HEADER
#  define BFS_HEADER_ONLY
#endif
#include "bfs.h"

#include <errno.h>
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

static void test_lexical_path_decomposition_and_modifiers(void) {
    bfs_path_t p;
    CHECK(bfs_path_from(&p, "/usr/local/lib/libboost.tar.gz"));
    CHECK(bfs_path_is_absolute(&p));
    CHECK(!bfs_path_is_relative(&p));
    CHECK(bfs_sv_eq(bfs_path_root_directory(&p), "/"));
    CHECK(bfs_sv_eq(bfs_path_root_path(&p), "/"));
    CHECK(bfs_sv_eq(bfs_path_relative_path(&p), "usr/local/lib/libboost.tar.gz"));
    CHECK(bfs_sv_eq(bfs_path_parent_path(&p), "/usr/local/lib"));
    CHECK(bfs_sv_eq(bfs_path_filename(&p), "libboost.tar.gz"));
    CHECK(bfs_sv_eq(bfs_path_stem(&p), "libboost.tar"));
    CHECK(bfs_sv_eq(bfs_path_extension(&p), ".gz"));

    CHECK(bfs_path_replace_extension(&p, "bz2"));
    CHECK_STR(bfs_path_c_str(&p), "/usr/local/lib/libboost.tar.bz2");
    CHECK(bfs_path_replace_extension(&p, ".xz"));
    CHECK_STR(bfs_path_c_str(&p), "/usr/local/lib/libboost.tar.xz");
    CHECK(bfs_path_replace_extension(&p, ""));
    CHECK_STR(bfs_path_c_str(&p), "/usr/local/lib/libboost.tar");

    CHECK(bfs_path_replace_filename(&p, "header.h"));
    CHECK_STR(bfs_path_c_str(&p), "/usr/local/lib/header.h");
    bfs_path_remove_filename(&p);
    CHECK_STR(bfs_path_c_str(&p), "/usr/local/lib/");
    bfs_path_free(&p);

    /* Dotfile stem/extension rules (Boost v4 / C++17) */
    CHECK(bfs_path_from(&p, "/home/user/.bashrc"));
    CHECK(bfs_sv_eq(bfs_path_filename(&p), ".bashrc"));
    CHECK(bfs_sv_eq(bfs_path_stem(&p), ".bashrc"));
    CHECK(bfs_sv_eq(bfs_path_extension(&p), ""));
    bfs_path_free(&p);

    CHECK(bfs_path_from(&p, ".config.json"));
    CHECK(bfs_sv_eq(bfs_path_stem(&p), ".config"));
    CHECK(bfs_sv_eq(bfs_path_extension(&p), ".json"));
    bfs_path_free(&p);

    /* append (/=) with relative vs absolute rhs */
    CHECK(bfs_path_from(&p, "alpha"));
    CHECK(bfs_path_append(&p, "beta"));
    CHECK_STR(bfs_path_c_str(&p), "alpha/beta");
    CHECK(bfs_path_append(&p, "/root_override"));
    CHECK_STR(bfs_path_c_str(&p), "/root_override");
    bfs_path_free(&p);

    /* Element-wise comparison ("a//b" == "a/b") */
    bfs_path_t p1, p2;
    CHECK(bfs_path_from(&p1, "/a///b/c"));
    CHECK(bfs_path_from(&p2, "/a/b/c"));
    CHECK(bfs_path_compare(&p1, &p2) == 0);
    bfs_path_free(&p1);
    bfs_path_free(&p2);
}

static void test_lexical_normal_and_relative(void) {
    const struct {
        const char *in;
        const char *norm;
    } cases[] = {
        { "",              ""        },
        { ".",             "."       },
        { "./",            "."       },
        { "..",            ".."      },
        { "../",           ".."      },
        { "a/b/..",        "a/"      },
        { "a/b/../",       "a/"      },
        { "/../a",         "/a"      },
        { "a/./b//c",      "a/b/c"   },
        { "//host/a/../b", "/host/b" }
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        bfs_path_t p, out;
        CHECK(bfs_path_from(&p, cases[i].in));
        CHECK(bfs_path_lexically_normal(&p, &out));
        CHECK_STR(bfs_path_c_str(&out), cases[i].norm);
        bfs_path_free(&p);
        bfs_path_free(&out);
    }

    bfs_path_t a, b, rel;
    CHECK(bfs_path_from(&a, "/a/d"));
    CHECK(bfs_path_from(&b, "/a/b/c"));
    CHECK(bfs_path_lexically_relative(&a, &b, &rel));
    CHECK_STR(bfs_path_c_str(&rel), "../../d");
    bfs_path_free(&rel);

    CHECK(bfs_path_lexically_relative(&b, &a, &rel));
    CHECK_STR(bfs_path_c_str(&rel), "../b/c");
    bfs_path_free(&rel);

    /* Incompatible root / relative vs absolute => lexically_relative is "", proximate is target */
    bfs_path_t rel_p;
    CHECK(bfs_path_from(&rel_p, "x/y"));
    CHECK(bfs_path_lexically_relative(&a, &rel_p, &rel));
    CHECK_STR(bfs_path_c_str(&rel), "");
    bfs_path_free(&rel);

    CHECK(bfs_path_lexically_proximate(&a, &rel_p, &rel));
    CHECK_STR(bfs_path_c_str(&rel), "/a/d");
    bfs_path_free(&rel);
    bfs_path_free(&rel_p);
    bfs_path_free(&a);
    bfs_path_free(&b);
}

static void test_filesystem_operations_and_iterators(void) {
    int err = 0;
    bfs_path_t tmp_base, uniq, sandbox;
    CHECK(bfs_temp_directory_path(&tmp_base, &err) && err == 0);
    CHECK(bfs_unique_path("booster_bfs_test_%%%%%%%%-%%%%", &uniq, &err) && err == 0);
    CHECK(strchr(bfs_path_c_str(&uniq), '%') == NULL);

    CHECK(bfs_path_clone(&sandbox, &tmp_base));
    CHECK(bfs_path_append(&sandbox, bfs_path_c_str(&uniq)));
    bfs_path_free(&tmp_base);
    bfs_path_free(&uniq);

    const char *root = bfs_path_c_str(&sandbox);
    bool created = false;
    CHECK(bfs_create_directory(root, &created, &err) && created && err == 0);
    CHECK(bfs_create_directory(root, &created, &err) && !created && err == 0);
    CHECK(bfs_is_directory(root, &err));

    bool empty = false;
    CHECK(bfs_is_empty(root, &empty, &err) && empty);

    /* Nested create_directories */
    bfs_path_t nested;
    CHECK(bfs_path_clone(&nested, &sandbox));
    CHECK(bfs_path_append(&nested, "sub1/sub2/sub3"));
    CHECK(bfs_create_directories(bfs_path_c_str(&nested), &created, &err) && created);
    CHECK(bfs_is_directory(bfs_path_c_str(&nested), NULL));

    /* Write, read, size, resize, permissions, mtime */
    bfs_path_t f1;
    CHECK(bfs_path_clone(&f1, &sandbox));
    CHECK(bfs_path_append(&f1, "hello.txt"));
    CHECK(bfs_write_file(bfs_path_c_str(&f1), "Boost.Filesystem in C", 21, &err) && err == 0);
    CHECK(bfs_is_regular_file(bfs_path_c_str(&f1), NULL));

    uint64_t fsize = 0;
    CHECK(bfs_file_size(bfs_path_c_str(&f1), &fsize, &err) && fsize == 21);

    size_t rlen = 0;
    char *content = bfs_read_file(bfs_path_c_str(&f1), &rlen, &err);
    CHECK(rlen == 21);
    CHECK_STR(content, "Boost.Filesystem in C");
    free(content);

    CHECK(bfs_resize_file(bfs_path_c_str(&f1), 5, &err));
    CHECK(bfs_file_size(bfs_path_c_str(&f1), &fsize, &err) && fsize == 5);
    content = bfs_read_file(bfs_path_c_str(&f1), &rlen, &err);
    CHECK_STR(content, "Boost");
    free(content);

    /* Permissions & mtime */
    CHECK(bfs_permissions(bfs_path_c_str(&f1), BFS_PERM_OWNER_EXEC, BFS_PERM_OPT_ADD, &err));
    bfs_file_status_t st = bfs_status(bfs_path_c_str(&f1), &err);
    CHECK((st.permissions & BFS_PERM_OWNER_EXEC) != 0);
    CHECK(bfs_permissions(bfs_path_c_str(&f1), BFS_PERM_OWNER_EXEC, BFS_PERM_OPT_REMOVE, &err));
    st = bfs_status(bfs_path_c_str(&f1), &err);
    CHECK((st.permissions & BFS_PERM_OWNER_EXEC) == 0);

    time_t target_t = 1700000000;
    time_t got_t = 0;
    CHECK(bfs_set_last_write_time(bfs_path_c_str(&f1), target_t, &err));
    CHECK(bfs_last_write_time(bfs_path_c_str(&f1), &got_t, &err) && got_t == target_t);

    /* Symlinks, hard links, equivalence, canonical & weakly_canonical */
    bfs_path_t hlink, slink, dir_slink;
    CHECK(bfs_path_clone(&hlink, &sandbox) && bfs_path_append(&hlink, "hard.txt"));
    CHECK(bfs_path_clone(&slink, &sandbox) && bfs_path_append(&slink, "sym.txt"));
    CHECK(bfs_path_clone(&dir_slink, &sandbox) && bfs_path_append(&dir_slink, "sym_sub1"));

    CHECK(bfs_create_hard_link(bfs_path_c_str(&f1), bfs_path_c_str(&hlink), &err));
    uint64_t nlink = 0;
    CHECK(bfs_hard_link_count(bfs_path_c_str(&f1), &nlink, &err) && nlink == 2);

    CHECK(bfs_create_symlink("hello.txt", bfs_path_c_str(&slink), &err));
    CHECK(bfs_is_symlink(bfs_path_c_str(&slink), NULL));

    bfs_path_t sl_target;
    CHECK(bfs_read_symlink(bfs_path_c_str(&slink), &sl_target, &err));
    CHECK_STR(bfs_path_c_str(&sl_target), "hello.txt");
    bfs_path_free(&sl_target);

    bool eq = false;
    CHECK(bfs_equivalent(bfs_path_c_str(&f1), bfs_path_c_str(&hlink), &eq, &err) && eq);
    CHECK(bfs_equivalent(bfs_path_c_str(&f1), bfs_path_c_str(&slink), &eq, &err) && eq);

    /* Directory symlink + weakly_canonical with non-existent suffix & ".." */
    CHECK(bfs_create_directory_symlink("sub1/sub2", bfs_path_c_str(&dir_slink), &err));
    bfs_path_t weak_in, weak_out, canon_sub1;
    CHECK(bfs_path_clone(&weak_in, &dir_slink));
    CHECK(bfs_path_append(&weak_in, "ghost_dir/../future.dat"));
    CHECK(bfs_weakly_canonical(bfs_path_c_str(&weak_in), &weak_out, &err));

    bfs_path_t real_sub2, exp_weak;
    CHECK(bfs_path_clone(&real_sub2, &sandbox) && bfs_path_append(&real_sub2, "sub1/sub2"));
    CHECK(bfs_canonical(bfs_path_c_str(&real_sub2), &canon_sub1, &err));
    CHECK(bfs_path_clone(&exp_weak, &canon_sub1) && bfs_path_append(&exp_weak, "future.dat"));
    CHECK_STR(bfs_path_c_str(&weak_out), bfs_path_c_str(&exp_weak));

    bfs_path_free(&weak_in);
    bfs_path_free(&weak_out);
    bfs_path_free(&canon_sub1);
    bfs_path_free(&real_sub2);
    bfs_path_free(&exp_weak);

    /* copy_file options & recursive directory copy */
    bfs_path_t fcopy;
    CHECK(bfs_path_clone(&fcopy, &sandbox) && bfs_path_append(&fcopy, "copied.txt"));
    bool copied = false;
    CHECK(bfs_copy_file(bfs_path_c_str(&f1), bfs_path_c_str(&fcopy), BFS_COPY_NONE, &copied, &err) && copied);
    CHECK(!bfs_copy_file(bfs_path_c_str(&f1), bfs_path_c_str(&fcopy), BFS_COPY_NONE, &copied, &err) && err == EEXIST);
    CHECK(bfs_copy_file(bfs_path_c_str(&f1), bfs_path_c_str(&fcopy), BFS_COPY_SKIP_EXISTING, &copied, &err) && !copied);
    CHECK(bfs_copy_file(bfs_path_c_str(&f1), bfs_path_c_str(&fcopy), BFS_COPY_OVERWRITE_EXISTING, &copied, &err) && copied);

    bfs_path_t sub1_src, sub1_dst, deep_file;
    CHECK(bfs_path_clone(&sub1_src, &sandbox) && bfs_path_append(&sub1_src, "sub1"));
    CHECK(bfs_path_clone(&deep_file, &nested) && bfs_path_append(&deep_file, "leaf.txt"));
    CHECK(bfs_write_file(bfs_path_c_str(&deep_file), "leaf", 4, &err));
    CHECK(bfs_path_clone(&sub1_dst, &sandbox) && bfs_path_append(&sub1_dst, "sub1_copy"));
    CHECK(bfs_copy(bfs_path_c_str(&sub1_src), bfs_path_c_str(&sub1_dst), BFS_COPY_RECURSIVE, &err));

    bfs_path_t copied_leaf;
    CHECK(bfs_path_clone(&copied_leaf, &sub1_dst) && bfs_path_append(&copied_leaf, "sub2/sub3/leaf.txt"));
    CHECK(bfs_is_regular_file(bfs_path_c_str(&copied_leaf), NULL));
    bfs_path_free(&copied_leaf);

    /* Space info */
    bfs_space_info_t sp;
    CHECK(bfs_space(root, &sp, &err) && sp.capacity > 0 && sp.free >= sp.available);

    /* Single-level directory_iterator */
    bfs_dir_iter_t dit;
    size_t top_entries = 0;
    CHECK(bfs_dir_iter_open(&dit, root, BFS_DIR_NONE, &err));
    while (bfs_dir_iter_next(&dit, &err)) {
        top_entries++;
    }
    CHECK(err == 0 && top_entries == 7); /* sub1, hello.txt, hard.txt, sym.txt, sym_sub1, copied.txt, sub1_copy */
    bfs_dir_iter_close(&dit);

    /* Recursive directory iterator: test depth(), disable_recursion_pending(), and cycle safety */
    bfs_path_t cycle_link;
    CHECK(bfs_path_clone(&cycle_link, &nested) && bfs_path_append(&cycle_link, "loop_root"));
    CHECK(bfs_create_directory_symlink(root, bfs_path_c_str(&cycle_link), &err));

    bfs_rec_dir_iter_t rit;
    size_t rec_entries = 0;
    int max_depth = 0;
    CHECK(bfs_rec_dir_iter_open(&rit, root, BFS_DIR_FOLLOW_DIRECTORY_SYMLINK, &err));
    while (bfs_rec_dir_iter_next(&rit, &err)) {
        const bfs_dir_entry_t *e = bfs_rec_dir_iter_current(&rit);
        int d = bfs_rec_dir_iter_depth(&rit);
        if (d > max_depth) max_depth = d;
        /* Skip descending into sub1_copy via disable_recursion_pending() */
        if (bfs_sv_eq(bfs_entry_filename(e), "sub1_copy")) {
            bfs_rec_dir_iter_disable_recursion_pending(&rit);
        }
        rec_entries++;
        CHECK(rec_entries < 200); /* Cycle detector prevents infinite loop on loop_root */
    }
    CHECK(err == 0 && max_depth >= 3);
    bfs_rec_dir_iter_close(&rit);

    /* Cleanup via bfs_remove_all */
    uint64_t removed_cnt = 0;
    CHECK(bfs_remove_all(root, &removed_cnt, &err) && err == 0 && removed_cnt >= 10);
    CHECK(!bfs_exists(root, NULL));

    bfs_path_free(&cycle_link);
    bfs_path_free(&sub1_src);
    bfs_path_free(&sub1_dst);
    bfs_path_free(&deep_file);
    bfs_path_free(&fcopy);
    bfs_path_free(&hlink);
    bfs_path_free(&slink);
    bfs_path_free(&dir_slink);
    bfs_path_free(&f1);
    bfs_path_free(&nested);
    bfs_path_free(&sandbox);
}

int main(void) {
    test_lexical_path_decomposition_and_modifiers();
    test_lexical_normal_and_relative();
    test_filesystem_operations_and_iterators();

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
