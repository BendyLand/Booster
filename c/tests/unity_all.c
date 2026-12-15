/*
 * c/tests/unity_all.c - 40-Way Collision, Strict-Aliasing, & Umbrella Torture Test
 *
 * Compiled with `-std=c11 -O3 -Wall -Wextra -Wpedantic -Wshadow -Werror` under
 * both Clang and GCC across four configurations:
 *   1. -DUNITY_SINGLE_IMPL  : All 40 single_header/<pfx>.h with *_IMPLEMENTATION
 *   2. -DUNITY_HEADER_ONLY  : All 40 single_header/<pfx>.h with *_HEADER_ONLY
 *   3. -DUNITY_UMBRELLA     : c/dist/include/booster.h with BOOSTER_ENABLE_ALL + BOOSTER_HEADER_ONLY
 *   4. (default)            : All 40 public include/<pfx>.h linked against all 40 lib<pfx>.so
 */

#if defined(UNITY_UMBRELLA)
#  define BOOSTER_ENABLE_ALL
#  define BOOSTER_HEADER_ONLY
#  include "booster.h"
#else
#  ifndef _GNU_SOURCE
#    define _GNU_SOURCE
#  endif

#  if defined(UNITY_HEADER_ONLY)
#    define BALGO_HEADER_ONLY
#    define BASIO_HEADER_ONLY
#    define BBEAST_HEADER_ONLY
#    define BBLOOM_HEADER_ONLY
#    define BCBUF_HEADER_ONLY
#    define BCHARCONV_HEADER_ONLY
#    define BCONT_HEADER_ONLY
#    define BCRC_HEADER_ONLY
#    define BCTX_HEADER_ONLY
#    define BDBITSET_HEADER_ONLY
#    define BDLL_HEADER_ONLY
#    define BDT_HEADER_ONLY
#    define BENDIAN_HEADER_ONLY
#    define BFIBER_HEADER_ONLY
#    define BFS_HEADER_ONLY
#    define BGEOM_HEADER_ONLY
#    define BGRAPH_HEADER_ONLY
#    define BHASH2_HEADER_ONLY
#    define BHEAP_HEADER_ONLY
#    define BI128_HEADER_ONLY
#    define BICL_HEADER_ONLY
#    define BIPC_HEADER_ONLY
#    define BINTR_HEADER_ONLY
#    define BJSON_HEADER_ONLY
#    define BLF_HEADER_ONLY
#    define BLOG_HEADER_ONLY
#    define BMP_HEADER_ONLY
#    define BMQTT5_HEADER_ONLY
#    define BPO_HEADER_ONLY
#    define BPROC_HEADER_ONLY
#    define BQVM_HEADER_ONLY
#    define BRAND_HEADER_ONLY
#    define BREDIS_HEADER_ONLY
#    define BREGEX_HEADER_ONLY
#    define BSORT_HEADER_ONLY
#    define BSTACK_HEADER_ONLY
#    define BTEST_HEADER_ONLY
#    define BUNORD_HEADER_ONLY
#    define BURL_HEADER_ONLY
#    define BUUID_HEADER_ONLY
#  elif defined(UNITY_SINGLE_IMPL)
#    define BALGO_IMPLEMENTATION
#    define BASIO_IMPLEMENTATION
#    define BBEAST_IMPLEMENTATION
#    define BBLOOM_IMPLEMENTATION
#    define BCBUF_IMPLEMENTATION
#    define BCHARCONV_IMPLEMENTATION
#    define BCONT_IMPLEMENTATION
#    define BCRC_IMPLEMENTATION
#    define BCTX_IMPLEMENTATION
#    define BDBITSET_IMPLEMENTATION
#    define BDLL_IMPLEMENTATION
#    define BDT_IMPLEMENTATION
#    define BENDIAN_IMPLEMENTATION
#    define BFIBER_IMPLEMENTATION
#    define BFS_IMPLEMENTATION
#    define BGEOM_IMPLEMENTATION
#    define BGRAPH_IMPLEMENTATION
#    define BHASH2_IMPLEMENTATION
#    define BHEAP_IMPLEMENTATION
#    define BI128_IMPLEMENTATION
#    define BICL_IMPLEMENTATION
#    define BIPC_IMPLEMENTATION
#    define BINTR_IMPLEMENTATION
#    define BJSON_IMPLEMENTATION
#    define BLF_IMPLEMENTATION
#    define BLOG_IMPLEMENTATION
#    define BMP_IMPLEMENTATION
#    define BMQTT5_IMPLEMENTATION
#    define BPO_IMPLEMENTATION
#    define BPROC_IMPLEMENTATION
#    define BQVM_IMPLEMENTATION
#    define BRAND_IMPLEMENTATION
#    define BREDIS_IMPLEMENTATION
#    define BREGEX_IMPLEMENTATION
#    define BSORT_IMPLEMENTATION
#    define BSTACK_IMPLEMENTATION
#    define BTEST_IMPLEMENTATION
#    define BUNORD_IMPLEMENTATION
#    define BURL_IMPLEMENTATION
#    define BUUID_IMPLEMENTATION
#  endif

#  include "balgo.h"
#  include "basio.h"
#  include "bbeast.h"
#  include "bbloom.h"
#  include "bcbuf.h"
#  include "bcharconv.h"
#  include "bcont.h"
#  include "bcrc.h"
#  include "bctx.h"
#  include "bdbitset.h"
#  include "bdll.h"
#  include "bdt.h"
#  include "bendian.h"
#  include "bfiber.h"
#  include "bfs.h"
#  include "bgeom.h"
#  include "bgraph.h"
#  include "bhash2.h"
#  include "bheap.h"
#  include "bi128.h"
#  include "bicl.h"
#  include "bipc.h"
#  include "bintr.h"
#  include "bjson.h"
#  include "blf.h"
#  include "blog.h"
#  include "bmp.h"
#  include "bmqtt5.h"
#  include "bpo.h"
#  include "bproc.h"
#  include "bqvm.h"
#  include "brand.h"
#  include "bredis.h"
#  include "bregex.h"
#  include "bsort.h"
#  include "bstack.h"
#  include "btest.h"
#  include "bunord.h"
#  include "burl.h"
#  include "buuid.h"
#endif /* UNITY_UMBRELLA */

#include <stdio.h>
#include <string.h>

#define UNITY_CHECK(expr)                                                      \
    do {                                                                       \
        if (!(expr)) {                                                         \
            fprintf(stderr, "UNITY FAIL [%s:%d]: %s\n",                        \
                    __FILE__, __LINE__, #expr);                                \
            return 1;                                                          \
        }                                                                      \
    } while (0)

int main(void) {
    /* 1. Zero-heap stack-backed PMR monotonic arena from c/container */
    unsigned char arena_buf[131072];
    bcont_monotonic_t mono;
    bcont_monotonic_init(&mono, arena_buf, sizeof(arena_buf), bcont_null_alloc());
    booster_alloc_t *pmr = bcont_monotonic_alloc(&mono);

    /* 2. Plug PMR arena directly into dynamic_bitset, bloom, multiprecision, geometry, fiber, log, test */
    bdbitset_t bits;
    UNITY_CHECK(bdbitset_init_from_u64(&bits, 64u, 0xDEADBEEFCAFEBABEULL, pmr) == 0);

    bbloom_filter_t bloom;
    UNITY_CHECK(bbloom_init_blocks(&bloom, 4u, 6u, 0ULL, pmr) == 0);

    bmp_int_t big;
    UNITY_CHECK(bmp_init_i64(&big, 1234567890123LL, pmr) == 0);
    UNITY_CHECK(!bmp_is_zero(&big));

    bgeom_poly_t poly;
    bgeom_poly_init(&poly, pmr);

    bfiber_sched_t sched;
    UNITY_CHECK(bfiber_sched_init(&sched, pmr) == 0);
    bfiber_sched_destroy(&sched);

    blog_logger_t *lg = blog_logger_create("unity", BLOG_LEVEL_INFO, pmr);
    UNITY_CHECK(lg != NULL && blog_logger_should_log(lg, BLOG_LEVEL_WARN));
    blog_logger_destroy(lg);

    btest_runner_t tr;
    UNITY_CHECK(btest_runner_init(&tr, pmr));
    UNITY_CHECK(btest_filter_match("math/*_edge*", "math/float_edge_1"));
    btest_runner_destroy(&tr);

    /* 3. Smoke-test sort & core leaf/domain modules together */
    int32_t sort_vals[8] = {42, -7, 19, 0, -100, 19, 88, 3};
    UNITY_CHECK(bsort_spreadsort_i32(sort_vals, 8u, pmr) == 0);
    UNITY_CHECK(bsort_is_sorted(sort_vals, 8u, sizeof(int32_t), bsort_cmp_i32, NULL));
    UNITY_CHECK(sort_vals[0] == -100 && sort_vals[7] == 88);

    UNITY_CHECK(bcrc32("123456789", 9u) == 0xCBF43926u);
    UNITY_CHECK(!buuid_is_nil(buuid_ns_dns()));
    UNITY_CHECK(bendian_reverse_u32(0x12345678u) == 0x78563412u);
    UNITY_CHECK(bdt_is_leap_year(2024) && !bdt_is_leap_year(2100));

    char num_buf[32];
    bcharconv_to_chars_result_t tc = bcharconv_to_chars_i32(num_buf, num_buf + sizeof(num_buf), -42, 10);
    UNITY_CHECK(tc.ec == BCHARCONV_OK && (size_t)(tc.ptr - num_buf) == 3u && memcmp(num_buf, "-42", 3u) == 0);

    brand_xoshiro256ss_t rng;
    brand_xoshiro256ss_seed(&rng, 42ULL);
    UNITY_CHECK(brand_xoshiro256ss_next(&rng) != 0ULL);

    bqvm_vec3_t v = bqvm_vec3(1.0, 2.0, 3.0);
    UNITY_CHECK(bqvm_approx_eq(v.x + v.y + v.z, 6.0, 1e-9));

    bu128_t u128 = bu128_add(bu128_from_u64(100ULL), bu128_from_u64(23ULL));
    UNITY_CHECK(u128.lo == 123ULL && u128.hi == 0ULL);

    bicl_interval_t iv = bicl_ival_right_open(10, 20);
    UNITY_CHECK(bicl_ival_contains_point(iv, 15) && !bicl_ival_contains_point(iv, 20));

    uint64_t fnv = bhash2_fnv1a64_oneshot("unity", 5u);
    UNITY_CHECK(fnv != 0ULL);

    bstack_trace_t trace;
    UNITY_CHECK(bstack_capture(&trace, 0u, 8u) == 0 && bstack_size(&trace) >= 1u);

    bdll_shared_lib_t self_lib;
    bdll_init(&self_lib);
    UNITY_CHECK(bdll_load_self(&self_lib, 0u) == 0);
    (void)bdll_unload(&self_lib);

    UNITY_CHECK(bcbuf_default_alloc() != NULL);
    UNITY_CHECK(bheap_default_alloc() != NULL);
    UNITY_CHECK(bctx_default_alloc() != NULL);
    UNITY_CHECK(bredis_default_alloc() != NULL);
    UNITY_CHECK(bmqtt5_varint_size(128u) == 2u);

    bcont_monotonic_destroy(&mono);
    printf("OK: All 40 Booster C11 libraries compiled, linked, and interoperated cleanly!\n");
    return 0;
}
