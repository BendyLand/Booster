#ifdef USE_SINGLE_HEADER
#  define BMP_HEADER_ONLY
#  include "bmp.h"
#else
#  include "bmp.h"
#endif

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
 * Tracking & Fault-Injecting Allocator (`booster_alloc_t` / `bmp_alloc_t`)
 * ------------------------------------------------------------------------- */
typedef struct {
    size_t active_blocks;
    size_t active_bytes;
    size_t total_allocs;
    size_t fail_after; /* 0 = disabled; otherwise fail when total_allocs >= fail_after */
} track_ctx_t;

static void *track_alloc_fn(size_t bytes, size_t align, void *ctx) {
    track_ctx_t *t = (track_ctx_t *)ctx;
    if (t->fail_after > 0u && t->total_allocs + 1u >= t->fail_after) {
        return NULL;
    }
    if (bytes == 0u) bytes = 1u;
    if (align < 16u) align = 16u;
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) return NULL;
    uintptr_t start = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    t->active_blocks++;
    t->active_bytes += bytes;
    t->total_allocs++;
    return (void *)aligned;
}

static void track_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)align;
    track_ctx_t *t = (track_ctx_t *)ctx;
    if (!ptr) return;
    if (bytes == 0u) bytes = 1u;
    t->active_blocks--;
    t->active_bytes -= bytes;
    free(((void **)ptr)[-1]);
}

static bool check_canonical(const bmp_int_t *x) {
    if (!x) return false;
    if (x->size == 0u) {
        return !x->neg;
    }
    return x->limbs != NULL && x->cap >= x->size && x->limbs[x->size - 1u] != 0u;
}

static bool check_eq_hex(const bmp_int_t *x, const char *expected_hex, bmp_alloc_t *alloc) {
    if (!check_canonical(x)) return false;
    size_t len = 0u;
    char *s = bmp_to_string_alloc(x, 16, alloc, &len);
    if (!s) return false;
    bool ok = (strlen(s) == len) && (strcmp(s, expected_hex) == 0);
    if (!ok) {
        fprintf(stderr, "  got hex:      %s\n  expected hex: %s\n", s, expected_hex);
    }
    bmp_string_free(s, alloc);
    return ok;
}

/* -------------------------------------------------------------------------
 * 1. Lifecycle, Canonical Zero, 64-Bit Boundaries, Comparisons, & Bit Ops
 * ------------------------------------------------------------------------- */
static void test_lifecycle_i64_u64_and_bits(void) {
    track_ctx_t tctx = { 0, 0, 0, 0 };
    bmp_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    CHECK(strcmp(bmp_err_str(BMP_OK), "ok") == 0);
    CHECK(strlen(bmp_err_str(BMP_ERR_DIV_BY_ZERO)) > 0);
    CHECK(bmp_default_alloc() != NULL);

    CHECK(bmp_init(NULL, &talloc) == BMP_ERR_INVALID_ARG);

    bmp_int_t a, b, c;
    CHECK(bmp_init(&a, &talloc) == BMP_OK);
    CHECK(bmp_is_zero(&a) && bmp_sign(&a) == 0 && check_canonical(&a));
    CHECK(bmp_bit_length(&a) == 0u && !bmp_test_bit(&a, 0u) && !bmp_test_bit(&a, 999u));

    /* INT64_MIN, INT64_MAX, UINT64_MAX round-trips and range checks */
    CHECK(bmp_init_i64(&b, INT64_MIN, &talloc) == BMP_OK);
    CHECK(check_canonical(&b) && bmp_sign(&b) == -1 && bmp_bit_length(&b) == 64u);
    int64_t out_i64 = 0;
    uint64_t out_u64 = 0;
    CHECK(bmp_to_i64(&b, &out_i64) == BMP_OK && out_i64 == INT64_MIN);
    CHECK(bmp_to_u64(&b, &out_u64) == BMP_ERR_OUT_OF_RANGE);
    CHECK(bmp_cmp_i64(&b, INT64_MIN) == 0);
    CHECK(bmp_cmp_i64(&b, INT64_MIN + 1) < 0);
    CHECK(bmp_cmp_i64(&b, 0) < 0);

    /* INT64_MIN - 1 must fail bmp_to_i64 with BMP_ERR_OUT_OF_RANGE */
    bmp_int_t one;
    CHECK(bmp_init_i64(&one, 1, &talloc) == BMP_OK);
    CHECK(bmp_init(&c, &talloc) == BMP_OK);
    CHECK(bmp_sub(&c, &b, &one) == BMP_OK);
    CHECK(bmp_to_i64(&c, &out_i64) == BMP_ERR_OUT_OF_RANGE);
    CHECK(bmp_cmp_i64(&c, INT64_MIN) < 0);

    /* INT64_MAX and INT64_MAX + 1 */
    CHECK(bmp_set_i64(&b, INT64_MAX) == BMP_OK);
    CHECK(bmp_to_i64(&b, &out_i64) == BMP_OK && out_i64 == INT64_MAX);
    CHECK(bmp_to_u64(&b, &out_u64) == BMP_OK && out_u64 == (uint64_t)INT64_MAX);
    CHECK(bmp_add(&c, &b, &one) == BMP_OK);
    CHECK(bmp_to_i64(&c, &out_i64) == BMP_ERR_OUT_OF_RANGE);
    CHECK(bmp_to_u64(&c, &out_u64) == BMP_OK && out_u64 == (uint64_t)INT64_MAX + 1ULL);

    /* UINT64_MAX and UINT64_MAX + 1 */
    CHECK(bmp_set_u64(&b, UINT64_MAX) == BMP_OK);
    CHECK(bmp_to_u64(&b, &out_u64) == BMP_OK && out_u64 == UINT64_MAX);
    CHECK(bmp_to_i64(&b, &out_i64) == BMP_ERR_OUT_OF_RANGE);
    CHECK(bmp_add(&c, &b, &one) == BMP_OK);
    CHECK(bmp_to_u64(&c, &out_u64) == BMP_ERR_OUT_OF_RANGE);
    CHECK(bmp_bit_length(&c) == 65u && bmp_test_bit(&c, 64u) && !bmp_test_bit(&c, 63u));

    /* Canonical zero invariants: -0 must never exist */
    CHECK(bmp_set_i64(&a, 0) == BMP_OK && !a.neg && a.size == 0u);
    CHECK(bmp_neg(&a, &a) == BMP_OK && !a.neg && a.size == 0u);
    CHECK(bmp_set_str(&a, "-0", 10) == BMP_OK && !a.neg && a.size == 0u);
    CHECK(bmp_set_str(&a, "-0x0000", 0) == BMP_OK && !a.neg && a.size == 0u);
    CHECK(bmp_set_str(&a, "-0b0000", 0) == BMP_OK && !a.neg && a.size == 0u);

    /* Magnitude bit mutation including clearing last bit of negative integer */
    CHECK(bmp_set_i64(&a, 0) == BMP_OK);
    CHECK(bmp_set_bit(&a, 130u, true) == BMP_OK);
    CHECK(bmp_bit_length(&a) == 131u && bmp_test_bit(&a, 130u));
    CHECK(bmp_neg(&a, &a) == BMP_OK && a.neg);
    CHECK(bmp_set_bit(&a, 65u, true) == BMP_OK && bmp_test_bit(&a, 65u));
    CHECK(bmp_set_bit(&a, 130u, false) == BMP_OK);
    CHECK(bmp_bit_length(&a) == 66u && a.neg);
    CHECK(bmp_set_bit(&a, 65u, false) == BMP_OK);
    /* Clearing final bit must normalize size to 0 and neg to false! */
    CHECK(bmp_is_zero(&a) && !a.neg && check_canonical(&a));

    /* Copy self & swap */
    CHECK(bmp_set_i64(&a, -123456789012345LL) == BMP_OK);
    CHECK(bmp_copy(&a, &a) == BMP_OK);
    CHECK(bmp_cmp_i64(&a, -123456789012345LL) == 0);
    bmp_swap(&a, &b);
    CHECK(bmp_cmp_i64(&b, -123456789012345LL) == 0);

    bmp_destroy(&a);
    bmp_destroy(&b);
    bmp_destroy(&c);
    bmp_destroy(&one);
    CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);
}

/* -------------------------------------------------------------------------
 * 2. String Parsing (`base == 0` & `2..36`) and Formatting Round-Trips
 * ------------------------------------------------------------------------- */
static void test_string_parsing_and_base_roundtrips(void) {
    track_ctx_t tctx = { 0, 0, 0, 0 };
    bmp_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    bmp_int_t x, y;
    CHECK(bmp_init(&x, &talloc) == BMP_OK);
    CHECK(bmp_init(&y, &talloc) == BMP_OK);

    /* Auto-detected base == 0 formats */
    CHECK(bmp_set_str(&x, "   +0xdeadBEEF", 0) == BMP_OK);
    uint64_t uv = 0;
    CHECK(bmp_to_u64(&x, &uv) == BMP_OK && uv == 0xDEADBEEFULL);

    CHECK(bmp_set_str(&x, "\t\n-0X100000000", 0) == BMP_OK);
    int64_t iv = 0;
    CHECK(bmp_to_i64(&x, &iv) == BMP_OK && iv == -4294967296LL);

    CHECK(bmp_set_str(&x, "  0b11010110", 0) == BMP_OK);
    CHECK(bmp_to_u64(&x, &uv) == BMP_OK && uv == 0xD6ULL);

    CHECK(bmp_set_str(&x, "-0B10101", 2) == BMP_OK);
    CHECK(bmp_to_i64(&x, &iv) == BMP_OK && iv == -21);

    CHECK(bmp_set_str(&x, "0755", 0) == BMP_OK);
    CHECK(bmp_to_u64(&x, &uv) == BMP_OK && uv == 493ULL);

    CHECK(bmp_set_str(&x, "0", 0) == BMP_OK && bmp_is_zero(&x));
    CHECK(bmp_set_str(&x, "0000", 0) == BMP_OK && bmp_is_zero(&x));
    CHECK(bmp_set_str(&x, "0xabcdef", 16) == BMP_OK);
    CHECK(bmp_to_u64(&x, &uv) == BMP_OK && uv == 0xABCDEFULL);

    /* Invalid parse strings must fail with BMP_ERR_PARSE and preserve x */
    CHECK(bmp_set_i64(&x, 777) == BMP_OK);
    CHECK(bmp_set_str(&x, "", 10) == BMP_ERR_PARSE);
    CHECK(bmp_set_str(&x, "   ", 0) == BMP_ERR_PARSE);
    CHECK(bmp_set_str(&x, "+", 10) == BMP_ERR_PARSE);
    CHECK(bmp_set_str(&x, "-", 10) == BMP_ERR_PARSE);
    CHECK(bmp_set_str(&x, "0x", 0) == BMP_ERR_PARSE);
    CHECK(bmp_set_str(&x, "0x", 16) == BMP_ERR_PARSE);
    CHECK(bmp_set_str(&x, "0b", 0) == BMP_ERR_PARSE);
    CHECK(bmp_set_str(&x, "0b", 2) == BMP_ERR_PARSE);
    CHECK(bmp_set_str(&x, "08", 0) == BMP_ERR_PARSE);
    CHECK(bmp_set_str(&x, "123g", 16) == BMP_ERR_PARSE);
    CHECK(bmp_set_str(&x, "123 456", 10) == BMP_ERR_PARSE);
    CHECK(bmp_set_str(&x, "123", 1) == BMP_ERR_INVALID_ARG);
    CHECK(bmp_set_str(&x, "123", 37) == BMP_ERR_INVALID_ARG);
    CHECK(bmp_cmp_i64(&x, 777) == 0);

    /* Buffer sizing query (buf == NULL, buf_cap == 0) and exact buffer fit */
    CHECK(bmp_set_i64(&x, -1234567890123456789LL) == BMP_OK);
    size_t req_len = 0u;
    CHECK(bmp_to_string(&x, 10, NULL, 0u, &req_len) == BMP_ERR_BUFFER_TOO_SMALL);
    CHECK(req_len == 20u);
    char small_buf[20];
    CHECK(bmp_to_string(&x, 10, small_buf, sizeof(small_buf), &req_len) == BMP_ERR_BUFFER_TOO_SMALL);
    char exact_buf[21];
    CHECK(bmp_to_string(&x, 10, exact_buf, sizeof(exact_buf), &req_len) == BMP_OK);
    CHECK(req_len == 20u && strcmp(exact_buf, "-1234567890123456789") == 0);

    /* Base 2..36 round-trips on a 1024-bit negative integer and 2048-bit positive integer */
    const char *hex_1024 =
        "-c7482a532f29dc6968291e8e847fe74c088397bb926a6318ebebe551b92d3b7e"
        "9dc002409d25e5e41d3192031e1f3ebbeafc5a04066f687f8c6d422aa6cdc727"
        "0f9ee7de8df85ba8d0f147414ca21aea14d6aa1faf73bb3fe8626c4bf58e207a"
        "2a3da60d3d12bb7409b9083ee1a96f461280f160579783c24e00e572178f3196";
    CHECK(bmp_set_str(&x, hex_1024, 16) == BMP_OK);
    for (int base = 2; base <= 36; ++base) {
        size_t slen = 0u;
        char *s = bmp_to_string_alloc(&x, base, &talloc, &slen);
        CHECK(s != NULL && strlen(s) == slen);
        size_t qlen = 0u;
        CHECK(bmp_to_string(&x, base, NULL, 0u, &qlen) == BMP_ERR_BUFFER_TOO_SMALL);
        CHECK(qlen == slen);
        CHECK(bmp_set_str(&y, s, base) == BMP_OK);
        CHECK(bmp_cmp(&x, &y) == 0 && check_canonical(&y));
        bmp_string_free(s, &talloc);
    }

    bmp_destroy(&x);
    bmp_destroy(&y);
    CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);
}

/* -------------------------------------------------------------------------
 * 3. Karatsuba Multiplication (1024/2048/4096-bit Python Vectors & Schoolbook Cross-Check)
 * ------------------------------------------------------------------------- */
static void test_karatsuba_multiplication(void) {
    track_ctx_t tctx = { 0, 0, 0, 0 };
    bmp_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    bmp_int_t a, b, p, exp_p;
    CHECK(bmp_init(&a, &talloc) == BMP_OK);
    CHECK(bmp_init(&b, &talloc) == BMP_OK);
    CHECK(bmp_init(&p, &talloc) == BMP_OK);
    CHECK(bmp_init(&exp_p, &talloc) == BMP_OK);

    /* 1024-bit (32-limb exact Karatsuba threshold) hex + decimal check */
    const char *mul1024_a =
        "c7482a532f29dc6968291e8e847fe74c088397bb926a6318ebebe551b92d3b7e"
        "9dc002409d25e5e41d3192031e1f3ebbeafc5a04066f687f8c6d422aa6cdc727"
        "0f9ee7de8df85ba8d0f147414ca21aea14d6aa1faf73bb3fe8626c4bf58e207a"
        "2a3da60d3d12bb7409b9083ee1a96f461280f160579783c24e00e572178f3196";
    const char *mul1024_b =
        "d6cf86122f81308edda36989370ce72ebc04d0449cb8ee2cb1140334e5494a70"
        "73fa610e5066c9561c3ffc49a2c2c265916d78c33301545ba9bcf933374b28ac"
        "f294e911f989c1b1c1e49f350fd09a3da0eeb033cd7428e885c1808cfc14d10b"
        "e0d57fc7c8e89bd9ac3d756b07d487812fddc90a1b0f5d2d2b95773910e54e8f";
    const char *mul1024_p =
        "a737df19b0e57691e8b14ce94b2f59b4ffbb7db512d171c7c537e473aee7d6d8"
        "23da480aeb239f1a010e0935c2c8e912328bb3b8d26301c6abd199b26186d410"
        "f9fc70b3b7553ab772e5ede9747082cbbb9595b3c48fd432fe5b204feaf9fa4a"
        "c5eaa8109fc862fcf26e5acbd7e22ed9adccfff82216bfff0fc62b32326e5d63"
        "42b3a07f84588cb7230c1886f07afe13f9d8f397205717643533a7fed2f5f280"
        "65f92a042bc269600dd08f4157ee7a7bd15191e656567997c608ffd798d51ab8"
        "51a69c13ed3f90dfa3d82b906c3c8e71e03ad19801036face7fefddeaafc4110"
        "b2f155a30d0e99b2a7103c024cb9bfb3081a30f37aa8bad7162db87f854666ca";
    const char *mul1024_dec_p =
        "2110934818581119759405222709666676664022133971644377625163438122676235"
        "1646599984371453650358666830595529035018025630920072410565098823711624"
        "6502513332691950682697584117788985863033958027908708885293697438064176"
        "5733258440322192313810662402079515661636161500438627930858480026651762"
        "4882991397328158254980497183350138661020963353897255636859657768693323"
        "7562420836050517930506074561684472682915236134563571307702825114251564"
        "4684760541760226374400860468565276745402274131822829982951736191025667"
        "4457073517273770276091444729221497233711071244382286584224112549159822"
        "973275223693642733159588269399986363578937641061920958154";

    CHECK(bmp_set_str(&a, mul1024_a, 16) == BMP_OK);
    CHECK(bmp_set_str(&b, mul1024_b, 16) == BMP_OK);
    CHECK(a.size == 32u && b.size == 32u);
    CHECK(bmp_mul(&p, &a, &b) == BMP_OK);
    CHECK(check_eq_hex(&p, mul1024_p, &talloc));
    char *dec1024 = bmp_to_string_alloc(&p, 10, &talloc, NULL);
    CHECK(dec1024 != NULL && strcmp(dec1024, mul1024_dec_p) == 0);
    bmp_string_free(dec1024, &talloc);

    /* 2048-bit (64-limb) Karatsuba product */
    const char *mul2048_a =
        "bd2c6885961e08dbbef77d42beb99c004d43f3a83aab5ba4664669c24301c2cb"
        "a2d35aba97221e9e4387cc67a7b95e9f5d481b9c53090c42828218df01ef287d"
        "2efb0408173171fba6cf15675cc93d382c9dc5bf56e0254efcbac1c4897cb9ec"
        "b112aea9b8997c1334d23c9fa31941e00ed15e6da0dc68c9bcffb32b9ca2af3c"
        "5995e4355c183d8cf1d3c0b9240b1334bc2350f84319d2bb8abc3e0b1fd53c47"
        "ca86f987c28dcee3b6692033675f2b3e823e1755b3a0362cb9feb0b5334563bc"
        "2c5db43a2c7453539ed194575615db629c04a4eab01f7ae1acc8cf17352925e9"
        "60d5a17ede3ba3b4f54e47d44dccc5ebe9afe54e0dcb07034b28b41ca5c391ac";
    const char *mul2048_b =
        "8aeddf4e2943e7f46d418a6042ee18055978acb3576698941f62e10be1e6c5ad"
        "eb06c4d86f302d06603d5ecd98fed94f5d7c10e641a5172bf14bda5c4dbe78cb"
        "daa28af99cb6461ecc74d79f45ea26389b064a7e933f22e59807849c7135f046"
        "67b6b33274807d38cc61a81d46c7d7c3296d106bfc1bac112841cdb1629e056f"
        "bd42fc3d4d6e43afeb084b584b61b5610b4dbdb93d8e43ad6dec830876e46599"
        "1c389dbd796701172c819d77b554259469ac3c43ca3b5de49ecaf09ced219486"
        "b8269ca3d7d571066649766041386981d66195ec9bee7f794114aee3429fa86e"
        "9b511a0aa429ebf8ee4f27baee60b0dc5ab3f0ce173280baa26f6575ca16c5ef";
    const char *mul2048_p =
        "66a9b77837aaabd100a0ed0ae621c7663720571cd28d9d93bf6a4ab8e0d838c5"
        "6123cfd78e03cb3f282e08bc540d9fc1d3736e239667d1308f245688244f54d5"
        "e1376bf7c18486b514ce504682b9c279f4583db4a93f537e6dbc03ae118639b1"
        "bb1ef7760a237f62039de2fd9f015d07a67e5b33d5899584a59c406a1f21b922"
        "9b94189d6c55fcca3e97353673bce95f18fdb9a359de23ad3dbf0a6040d09916"
        "829063b39503e6c260a39af0c21aaaa2d812045c2ce1ddf02f33b2e0f1016578"
        "0d72431b59b92e71b5d4bda06c115d549fe54eda2ad683ede009de276c38bd40"
        "b7920b18975e1f7a980c1b086625429db25a2498b5f8ea427bd224da1e7070d1"
        "f5be91f12f622ed0703acc14b3e33be5984ca52235fc8bfbba3c0d35701c9333"
        "462e13f6dfc33b1b83cf10408ff61fb9fd366bae1213a6f8a97bd57aad8508bd"
        "cc70c610e8c236c4eca3ae313941ea37d481424b4f525ebae234c1271c1c3306"
        "dbe355ede03c9edbf15ef08f5005dd6af169a4b4ecb0aec24abf42400901c2c2"
        "39d1d545d3dd86b96ba6c0f9b142bbe286830f1c15ad8e8e56b7c90ed11c68f3"
        "41a6870825dc3ce2f2030a0edc8d89c3829281e8713b7a13a91f46e3408a4b80"
        "05c8dd4530b4afaa6439b31f57eb80fa4ff79a637ffed75fc70c21c092b99344"
        "2ffb536ffb0549ef46778656ada0370b1f21fba31308bff87f4b31aa7d765b94";

    CHECK(bmp_set_str(&a, mul2048_a, 16) == BMP_OK);
    CHECK(bmp_set_str(&b, mul2048_b, 16) == BMP_OK);
    CHECK(bmp_mul(&p, &a, &b) == BMP_OK);
    CHECK(check_eq_hex(&p, mul2048_p, &talloc));

    /* 4096-bit (128-limb multi-level Karatsuba) product */
    const char *mul4096_a =
        "ac5cbddd46dc8b1fe14142cc202d302511c82c51f909c33824705b9adaa4d852"
        "16d710ab1340ed6f5bcc165003f65f679c37d8594e11f9bac1b9f1c01731f0b2"
        "6d03b200d00e14cac082098f5e63d5ca2237a9a53d3dea791a792e508ce6e799"
        "38733a288b94811fc73ca1ec2a01e075654e8e8c95a15427ba12aec26e349c90"
        "93903f4c2fc15b0ee64f6d580c515c2761975fdb7d8499acaacd7f5efcc62bee"
        "504bbd8b501ca19c730ebb0cf85cbfe9ca478e8085cb0ddfa5639f57a4b147f8"
        "9587ca5210e6f10626702740d6e569b25a1d56a0877ff5335ad4907aa5519378"
        "beac5779f72b55d3a11ffe28583bff9322a2b8e6d57556d7f53354bb1198221e"
        "c83ea7a8b2650a3bd23170a68e2c3b407d41865003990d871d6e050fc00a26bb"
        "951829a6fc4c1c7d1bfd46f76b0a23b405c1b4f7a5bb4af6936d0dbaa9d3157f"
        "7c75e6279bc686f7a6335c6c081e2d188911bd2875307aea301b5ec540b014c7"
        "c4b159e0838f0087cd2cab16feb08e77a47e5315dc03278b89841dae88d0ffe3"
        "4690105754d1ee407ab98ccc6c126fc828af8e66eecad9cc330b3459cb23c4c6"
        "c421c45a3072cf1ce21acf343aedb6e87b6ea8eb36851e8086e16bbc8ee0b043"
        "bb04dbfb3fc3242d3f3246efcc59b5ecfeb1007dbb22ead6fef6aa7bac6a2434"
        "2efda300ade4a47706022f7b89e4254db30cb06b30a94eb73e662c292b0aae29";
    const char *mul4096_b =
        "9d4a4a019fecd309a9774ea600c6da775dcbd18c3da724cc764656db23af7f62"
        "a53e8f70393a15ea41ee96f0cf6b4736c8cb8348959ff86492a00e057b1e6459"
        "a2d093f264b7535cd0ba4e64b6a60501d121c3780284c0e98c2fe34adde13844"
        "10a00debed00c4be589d130ea28b3158524b9b2e3e159827c00b9c021e7aa20e"
        "b31ddbcb0fd28b5336c49e76d9aa9f3a4bc503b140731091ac482ffd5de53427"
        "d22467a3ba0c02e242fecd3a583c2d9abd0e0da17c3612abac93591a10c9599d"
        "e5174d019acc100ad66799b7bdad034946c8ddda19ae6cbf46424321ebd7f0ca"
        "342900b71fe53d9a6bd4988e34163641e928d407ebbba9eb101bf85beb36a622"
        "b55654c05667a8fee441059a1ab21528fbb3f62b38a7205f9bc1a9f55dec4d4c"
        "2134e9799627c974734627078f0d6f0274deff53462c120d1570081d46dc5394"
        "ba45064cf3c78eb8cc2666e6cfdb237b74621d5a6cc96dcdfe25fa5dcd3fbb9c"
        "238ca824d6fc2fca4d9c4c4ba34124755d25f3d48e41c180d6c81d719106cf9e"
        "ffdacfecf1cf0c60e230326a3450ccef4fc591c9101531040c7ee18a02336d2c"
        "342ad14fa5652d6b7b7a07c2571d1276dfe70a907bf59a10a4e19cc55ddce8b6"
        "688af336b644223df4afccbde708f9cf180f351134c0b5231067364c41df7175"
        "73256976ab82d93c2c769b700b7cc04858d5df0e69dc5005b43cd0d143ef205d";
    const char *mul4096_p =
        "69e6e5137d577eee3449ce60ec2a975ff63c42b3fb6592bf76aa9fd2a7c423b2"
        "1b06269df0dcb29dfc65f7e00ad24859bfcb01c71c4be983880e2727dc2d2a49"
        "ed39856ed01a67fe3a8150fe1620fc6d7372877a872f210b5b52dadfd95ea41a"
        "bf65fc70c86a8f924db2c7123539f50135f39442f10856e2500d04da12338bd5"
        "56270c5848a38d670972b085273d8a4d6feb2011cb45aadf289da2017698b8a2"
        "39070d9fcd5c0d0304f79935f81b1748976f35358881baa860d590a37c0294c1"
        "054f259bda668869df8437c24991696e0e27cf0b33a720cbc52d2ec83288a1ad"
        "a47d4c980a3d494ab88a31c4041991ade03aeccd8b8971ab4fa83d135be71aea"
        "c6b1c4db151e5dc4d1184fac172322a229fc6ea03ca9248e317efd8643f12314"
        "64c61f23bcf6c1f78421fe7cf09bdf6cde840ff64f5811352b12b0bed960f781"
        "4f12e7ce9bc66827ba2ebed352bc25f68633c27f7bd4f0ddb5e1fefc639ac230"
        "65394aa67e54e5401049d1eb9badee34a3bbfa4317f078c6a62158b9332c7111"
        "5dc0716bf09f89bb30071b859e0f7edb2520678f607941d3cc8985b7c5267918"
        "4243ce7104c00f3ab267769af2256f8411ef4d3c8372dec78f7e0843bc22d001"
        "7ddf52cebb11cc5d2a7f690f3bd5d28564fcd5df66fc43695b29b21ef9e16316"
        "7178e93ce5223df49a7e9cf5ded8d152b47dd6d761ad098fe3222e6c8f2ce7e0"
        "4fcdc7572a01bce2e3dd774a8118999e8a038566c1ecf9b040390386aec3dd45"
        "7fecc06ed4d00eaeaada5ef987fe3225655ebe7adc1bf87631c5b4e723a8c8bb"
        "b215817462e2e1f7448e6d2390775d4fcfdff06193d83e8453a066bc422e1732"
        "dc73130c6bba7a8004698fa3a602064a5fa79ee88d67f892497b9f390cdcaac8"
        "2f7299b81cc1ba3d7fdaf0c6ba7fecf80db6c1e426a4107beed4544ce42565c3"
        "471046b8b0b5f351b5ce9cff092ede9d7d29f72d6a99f44df2b4253e1f97f0c6"
        "61f5c65dde8dc18605ff75b18190616d3f62550ac97b961f115498d93ddba02b"
        "bbc386b69d2a80e35ba855c2d12ec6a176899df1444645b893f4bdb025014670"
        "a60956e9a50a7f575a33b873aac48c304e6121c375291583498778276181d6ce"
        "9a49b034a79acd631e9dd097a75f6b5e3a339aa0b529aac7c49adb98051ae3ee"
        "a53cf21fff2d7b3b59278f69b02ddd428a82d6a9fa33cadca1b780d548dd469e"
        "317b0ff30657d098ba69d0f190f65771d16e9b70c0d5fc11e3bb5ec3b10dab4c"
        "01b009ea7ae7d9e5614b73b6ddab7eb53956ff2c1b60d3689afe9254e1295e28"
        "1b025aa5085871910dbb571b1bd366264218c2ad5e113129e82714efa14f5e07"
        "cace730f7e5cc1db94633ba7a44b26e82131b57fcfc4af55762a720518093998"
        "e1faf92ebe0d273a0fb066e92f8b23ba9cb52e1834d3cfa7e82baa5c4bed64e5";

    CHECK(bmp_set_str(&a, mul4096_a, 16) == BMP_OK);
    CHECK(bmp_set_str(&b, mul4096_b, 16) == BMP_OK);
    CHECK(bmp_mul(&p, &a, &b) == BMP_OK);
    CHECK(check_eq_hex(&p, mul4096_p, &talloc));

    /* Unbalanced 3200-bit * 1152-bit Karatsuba product (exercises bn <= m branch) */
    const char *unbal_a =
        "f62558a3f3fa5212e58a8802aa4988346db21f6e9b1446b30542da582d3aaccf"
        "096756d28667461dd60b3a4b3d1c520cf62f0ff32a245255ff3aed48db9122a1"
        "0debeb221bee8cf70dc37d6f97527063e32bb452e43db3cfe28b9e9112ea7cf0"
        "7b3cc0e9a1289176f260c629cfd5369f436a7279733e09095e3e9770064f2916"
        "64f4d1018885f3cd719f9ab529e2a1dbf5deb5a662396243c7605bc7cd22d9c5"
        "7d37aa581d78e3c22939816f5697c255312dd676d87dcc422e74ce5c7fcf874a"
        "608cc9e40fec6a6d903f50727707a2ec31b77ad3bf1734b43f60f1be2451e0e7"
        "616d733279867c4d9155f419123964391c13383c17ed939e7b7714e0cd4864d0"
        "5ba636df751fe8eccec971b320fceb06f8a2fc0e1d9722c0be2fdf81c423e5b3"
        "011ba8484b1ed25383e56fa275ff0f1f5ab552c93d77c7ff05214f9f494dcbfa"
        "33604272d4ada93f045acb2c49672e9c0484c11c32491e739a3e4903dcf68318"
        "46cd525feaaa5d78b5992e5feffe38550e0cff859334fbf80368d854af8dd3e3"
        "d3dc49ec106948f10e389acc2d36527e";
    const char *unbal_b =
        "badf67037e6d5f7c4ba1e071dd1cf6d0e063b58f46a95bc9e29eaacf2aa51ff2"
        "a2a29cd065a48a26f1c2c7184d3881fc4fc100fadab8bcccd227283a1f095765"
        "158ccef0480f92aa50b347f2bdb513dbf583b5593327677ceefded10b246a653"
        "6c098884b5befee8f85b4549fd34d74b72dc0ec107fb25a1172281a6668564db"
        "76bf4508841b8f95af3991d3cc61b02d";
    const char *unbal_p =
        "b3adeffbb8bef31b9ac99e43185b9010f7d2d63415cae8ce4accbd8b2188768c"
        "79dac6613c364fda5d59518984f149988906cd51dae436e35ab6f0bd8dd1c1ff"
        "a724da2f0da0e619572c1c9fe1ee32efdc6130cbd100da73611925f4fce94d49"
        "9c3aa54de5f79c589463d5215beb289481eddc29f20288c45ff50a58dbea87bd"
        "d170d628d4e3884563387a3f3ab765e7e094e323b6c6afdb22b53cbe0b4c432a"
        "f1df00587a9b1602e35f443643d7754e2ef1888d6f456697cc2bfdb907043ace"
        "e9d21bc546684de0f4d331a58c2e80e8c401d962a0367791e9fee6aa87783a61"
        "30ca2d3525997ccef897e16b51bc96992840954b5c3b65cb2ab88f445e393d2f"
        "6365826424f1d666c2c7d52822c24e12e21e411df44e52819e0f4bfa73e0efc5"
        "bcaed40c9f0989882d290780a0f8d174ca6f0c485cba5309b41ca5e85bb9dbf1"
        "29846425a87fa59e3b60e52daee16f7a0e312c14facfadc47bda319ed0d80f32"
        "712de4180931f2b636b08c1d6bfd169990003fd13ab60cb63cb5f2610cc97206"
        "bb37e6bc25275ec920761b93e3b6e73f90040fe68916a7da600acfe656c82f4e"
        "0cf2ce4430a96c2e88f6b2ae51662e4e9e8a6b7c67e4db143fbbb807f9eea9d5"
        "cd5f047bcd839e0c2919aa180d6981a32999d8b8f2a48b489e5e470b1009e528"
        "07237bfc9a0dccd66131fe2950e8e19c2242504a9b41a33423455ebd2ea89a89"
        "d54741d036b1ece3665663e10a932e302dc163402602dfab4e515c24f5012026";

    CHECK(bmp_set_str(&a, unbal_a, 16) == BMP_OK);
    CHECK(bmp_set_str(&b, unbal_b, 16) == BMP_OK);
    CHECK(bmp_mul(&p, &a, &b) == BMP_OK);
    CHECK(check_eq_hex(&p, unbal_p, &talloc));
    /* Commutativity check (b * a == a * b) */
    CHECK(bmp_mul(&exp_p, &b, &a) == BMP_OK);
    CHECK(bmp_cmp(&p, &exp_p) == 0);

    /* Sparse power-of-two Karatsuba test: (2^2048 + 1)^2 == 2^4096 + 2^2049 + 1 */
    CHECK(bmp_set_u64(&a, 1ULL) == BMP_OK);
    CHECK(bmp_set_bit(&a, 2048u, true) == BMP_OK);
    CHECK(bmp_mul(&a, &a, &a) == BMP_OK); /* aliased dst == a == b! */
    CHECK(bmp_set_u64(&exp_p, 1ULL) == BMP_OK);
    CHECK(bmp_set_bit(&exp_p, 2049u, true) == BMP_OK);
    CHECK(bmp_set_bit(&exp_p, 4096u, true) == BMP_OK);
    CHECK(bmp_cmp(&a, &exp_p) == 0);

    /* Direct Karatsuba-vs-schoolbook algebraic identity across threshold:
     * Let A, B be 31-limb integers (so A * B uses schoolbook).
     * For k in {1024, 1056, 2048, 2112}, A' = A + 2^k and B' = B + 2^k have >= 33..67 limbs
     * (so A' * B' uses Karatsuba), and A' * B' - (A + B) * 2^k - 2^(2k) MUST equal A * B! */
    CHECK(bmp_set_str(&a, mul1024_a + 8, 16) == BMP_OK); /* 31 limbs */
    CHECK(bmp_set_str(&b, mul1024_b + 8, 16) == BMP_OK); /* 31 limbs */
    CHECK(a.size == 31u && b.size == 31u);
    bmp_int_t sb_prod, ka, kb, kp, term;
    bmp_init(&sb_prod, &talloc);
    bmp_init(&ka, &talloc);
    bmp_init(&kb, &talloc);
    bmp_init(&kp, &talloc);
    bmp_init(&term, &talloc);
    CHECK(bmp_mul(&sb_prod, &a, &b) == BMP_OK);

    const size_t shifts[4] = { 1024u, 1056u, 2048u, 2112u };
    for (int si = 0; si < 4; ++si) {
        size_t k = shifts[si];
        CHECK(bmp_copy(&ka, &a) == BMP_OK && bmp_set_bit(&ka, k, true) == BMP_OK);
        CHECK(bmp_copy(&kb, &b) == BMP_OK && bmp_set_bit(&kb, k, true) == BMP_OK);
        CHECK(ka.size >= BMP_KARATSUBA_THRESHOLD && kb.size >= BMP_KARATSUBA_THRESHOLD);
        CHECK(bmp_mul(&kp, &ka, &kb) == BMP_OK);
        CHECK(bmp_add(&term, &a, &b) == BMP_OK);
        CHECK(bmp_shl_bits(&term, &term, k) == BMP_OK);
        CHECK(bmp_sub(&kp, &kp, &term) == BMP_OK);
        CHECK(bmp_set_bit(&kp, 2u * k, false) == BMP_OK);
        CHECK(bmp_cmp(&kp, &sb_prod) == 0);
    }

    bmp_destroy(&sb_prod);
    bmp_destroy(&ka);
    bmp_destroy(&kb);
    bmp_destroy(&kp);
    bmp_destroy(&term);
    bmp_destroy(&a);
    bmp_destroy(&b);
    bmp_destroy(&p);
    bmp_destroy(&exp_p);
    CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);
}

/* -------------------------------------------------------------------------
 * 4. Single-Limb & Knuth Algorithm D Division (Including Crafted Add-Back Cases)
 * ------------------------------------------------------------------------- */
static void verify_divmod_all_signs(
    const bmp_int_t *pos_a,
    const bmp_int_t *pos_b,
    bmp_alloc_t     *alloc
) {
    bmp_int_t sa, sb, q, r, prod, recon, q2, r2;
    bmp_init(&sa, alloc);
    bmp_init(&sb, alloc);
    bmp_init(&q, alloc);
    bmp_init(&r, alloc);
    bmp_init(&prod, alloc);
    bmp_init(&recon, alloc);
    bmp_init(&q2, alloc);
    bmp_init(&r2, alloc);

    for (int sign_a = 0; sign_a < 2; ++sign_a) {
        for (int sign_b = 0; sign_b < 2; ++sign_b) {
            CHECK(bmp_copy(&sa, pos_a) == BMP_OK);
            CHECK(bmp_copy(&sb, pos_b) == BMP_OK);
            if (sign_a && sa.size > 0u) sa.neg = true;
            if (sign_b && sb.size > 0u) sb.neg = true;

            CHECK(bmp_divmod(&q, &r, &sa, &sb) == BMP_OK);
            CHECK(check_canonical(&q) && check_canonical(&r));

            /* Truncating division invariants: q * sb + r == sa, |r| < |sb|,
             * and r == 0 || sign(r) == sign(sa). */
            CHECK(bmp_cmp_abs(&r, &sb) < 0);
            if (!bmp_is_zero(&r)) {
                CHECK(bmp_sign(&r) == bmp_sign(&sa));
            }
            CHECK(bmp_mul(&prod, &q, &sb) == BMP_OK);
            CHECK(bmp_add(&recon, &prod, &r) == BMP_OK);
            CHECK(bmp_cmp(&recon, &sa) == 0);

            /* Standalone bmp_div and bmp_mod + aliased q == sa / r == sa */
            CHECK(bmp_copy(&q2, &sa) == BMP_OK);
            CHECK(bmp_div(&q2, &q2, &sb) == BMP_OK);
            CHECK(bmp_cmp(&q2, &q) == 0);

            CHECK(bmp_copy(&r2, &sa) == BMP_OK);
            CHECK(bmp_mod(&r2, &r2, &sb) == BMP_OK);
            CHECK(bmp_cmp(&r2, &r) == 0);
        }
    }

    bmp_destroy(&sa);
    bmp_destroy(&sb);
    bmp_destroy(&q);
    bmp_destroy(&r);
    bmp_destroy(&prod);
    bmp_destroy(&recon);
    bmp_destroy(&q2);
    bmp_destroy(&r2);
}

static void test_knuth_division_and_addback(void) {
    track_ctx_t tctx = { 0, 0, 0, 0 };
    bmp_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    bmp_int_t a, b, q, r;
    bmp_init(&a, &talloc);
    bmp_init(&b, &talloc);
    bmp_init(&q, &talloc);
    bmp_init(&r, &talloc);

    /* Division by zero and invalid args */
    CHECK(bmp_set_i64(&a, 42) == BMP_OK);
    CHECK(bmp_set_i64(&b, 0) == BMP_OK);
    CHECK(bmp_divmod(&q, &r, &a, &b) == BMP_ERR_DIV_BY_ZERO);
    CHECK(bmp_div(&q, &a, &b) == BMP_ERR_DIV_BY_ZERO);
    CHECK(bmp_mod(&r, &a, &b) == BMP_ERR_DIV_BY_ZERO);
    CHECK(bmp_divmod(NULL, NULL, &a, &a) == BMP_ERR_INVALID_ARG);
    CHECK(bmp_divmod(&q, &q, &a, &a) == BMP_ERR_INVALID_ARG);

    /* |num| < |den| with aliasing (q == num) and |num| == |den| */
    CHECK(bmp_set_i64(&a, -17) == BMP_OK);
    CHECK(bmp_set_i64(&b, 50) == BMP_OK);
    CHECK(bmp_divmod(&a, &r, &a, &b) == BMP_OK);
    CHECK(bmp_is_zero(&a) && bmp_cmp_i64(&r, -17) == 0);

    /* Single-limb divisor fast path across large multi-limb dividend */
    CHECK(bmp_set_str(&a, "123456789abcdef0123456789abcdef0123456789abcdef0", 16) == BMP_OK);
    CHECK(bmp_set_u64(&b, 0xFFFFFFFBu) == BMP_OK);
    verify_divmod_all_signs(&a, &b, &talloc);

    /* 2048-bit / 1024-bit Python reference vector */
    const char *div2048_a =
        "a59f220e5a3812e3b69652111b75c4f3426db1dca688377a02d190a85ffe58e0"
        "ec5495466839805b2f7fd7f02735c9dcc64e66ace7a575d65bea3f633e0bcdee"
        "016d5102f642e9b3281b51b85fde21a85304abf874c0b6dd4a6113bb0db43df3"
        "49684c4b5db0ed1c1c3dba6938e61c8082d286ed73e7efaeb88c3f265d98416a"
        "8262c033ac906ab49fa1bf202527e6be73017c9d91b837b5d2708a90b8c47d2c"
        "6326f01eef2576febe829a945e0e86c5c6b802c8a99cc0cdf8dd4fa013ed3f5d"
        "7ed92ce9c60d0a00e57cdf6b3347969faa41165a0ae0ba85116db836d92438df"
        "3d047111a8f9e284f5a46b8a39531c31b5c16039b84ae41dbb1d4a8f01d9342a";
    const char *div2048_b =
        "8de6df21a118c2ec6d2e9d8e8e4bc3baebc003e9bc451d47b88da715079c59b2"
        "9239e4be3d131b291caa52ef239745098a4d49be24ebe301b9a77557e21b13f3"
        "568dc28145c57f7290a9f518603251da1f4ef63e51b4865cc6d3afb2645fa8b3"
        "d424403313a7be5977487e8b149db36d963afd5b212d8f8516d5b90a9fb285d0";
    const char *div2048_q =
        "12acabf7e15bc2202f719be1fd67e09654510d746dc7d4c4e1d04990e1341859"
        "aad510dc748b38ec66eb7cbe657a090014e6e3fc39562591f62b9084ab9a2055"
        "20fb0ab98bc95111e391caeb0b890f70df5e9b012b6c3dd9d2bb0006f0a38252"
        "19bbd7f2934363db24a29f98e2059f6eeecc2efcc74624156686d82ccab8fc7de";
    const char *div2048_r =
        "55d3c95b0bbca2bae41f85d6308ff5b7f00bc2ac934ffe03608929254d8e3985"
        "407a2d81c83dfdbb8d9498f32464a024ac81c8db01ca83465de2925d31d81dc3"
        "374d6f097ee4d5249628398c1e5835a6eedfa8ad2837222c28c44a94f121a1cb"
        "6a84644e50d8b7daf48cff5e84565c46c36fa86d2e5f5327f18ddb5a0fd479ca";

    CHECK(bmp_set_str(&a, div2048_a, 16) == BMP_OK);
    CHECK(bmp_set_str(&b, div2048_b, 16) == BMP_OK);
    CHECK(bmp_divmod(&q, &r, &a, &b) == BMP_OK);
    CHECK(check_eq_hex(&q, div2048_q, &talloc));
    CHECK(check_eq_hex(&r, div2048_r, &talloc));
    verify_divmod_all_signs(&a, &b, &talloc);

    /* Crafted Knuth Algorithm D Step D6 add-back trigger case #1 (s == 0):
     * u = 0x7fffffff_80000001_00000000_00000000
     * v =          0x80000000_00000001_ffffffff
     * D3 leaves qhat = 0xffffffff, D4 borrows, D6 MUST decrement to 0xfffffffe & add back v! */
    CHECK(bmp_set_str(&a, "7fffffff800000010000000000000000", 16) == BMP_OK);
    CHECK(bmp_set_str(&b, "8000000000000001ffffffff", 16) == BMP_OK);
    CHECK(bmp_divmod(&q, &r, &a, &b) == BMP_OK);
    CHECK(check_eq_hex(&q, "fffffffe", &talloc));
    CHECK(check_eq_hex(&r, "7fffffff00000004fffffffe", &talloc));
    verify_divmod_all_signs(&a, &b, &talloc);

    /* Crafted Knuth Algorithm D Step D6 add-back trigger case #2 (unnormalized s > 0) */
    CHECK(bmp_set_str(&a, "3fffffffc0000000800000000000000054321", 16) == BMP_OK);
    CHECK(bmp_set_str(&b, "4000000000000000fffffffffffff", 16) == BMP_OK);
    CHECK(bmp_divmod(&q, &r, &a, &b) == BMP_OK);
    CHECK(check_eq_hex(&q, "fffffffe", &talloc));
    CHECK(check_eq_hex(&r, "3fffffff80000002000010005431f", &talloc));
    verify_divmod_all_signs(&a, &b, &talloc);

    /* Sweep all 32 normalization bit shifts s = 0..31 on multi-limb divisors */
    bmp_int_t base_u, base_v;
    bmp_init(&base_u, &talloc);
    bmp_init(&base_v, &talloc);
    CHECK(bmp_set_str(&base_u, "7fffffff8000000000000000ffffffff00000001abcdef01", 16) == BMP_OK);
    CHECK(bmp_set_str(&base_v, "8000000080000001ffffffff", 16) == BMP_OK);
    for (size_t sh = 0; sh < 32u; ++sh) {
        CHECK(bmp_shl_bits(&a, &base_u, sh) == BMP_OK);
        CHECK(bmp_shl_bits(&b, &base_v, sh) == BMP_OK);
        verify_divmod_all_signs(&a, &b, &talloc);
    }

    bmp_destroy(&base_u);
    bmp_destroy(&base_v);
    bmp_destroy(&a);
    bmp_destroy(&b);
    bmp_destroy(&q);
    bmp_destroy(&r);
    CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);
}

/* -------------------------------------------------------------------------
 * 5. Exponentiation, 1024/2048-Bit Diffie-Hellman & RSA, GCD, and LCM
 * ------------------------------------------------------------------------- */
static void test_powm_dh_rsa_gcd_lcm(void) {
    track_ctx_t tctx = { 0, 0, 0, 0 };
    bmp_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    bmp_int_t a, b, e, m, r1, r2;
    bmp_init(&a, &talloc);
    bmp_init(&b, &talloc);
    bmp_init(&e, &talloc);
    bmp_init(&m, &talloc);
    bmp_init(&r1, &talloc);
    bmp_init(&r2, &talloc);

    /* bmp_pow_u32 edge cases: 0^0 == 1, 0^5 == 0, (-1)^UINT32_MAX, (-3)^19 */
    CHECK(bmp_set_i64(&a, 0) == BMP_OK);
    CHECK(bmp_pow_u32(&r1, &a, 0u) == BMP_OK && bmp_cmp_i64(&r1, 1) == 0);
    CHECK(bmp_pow_u32(&r1, &a, 5u) == BMP_OK && bmp_is_zero(&r1));
    CHECK(bmp_set_i64(&a, -1) == BMP_OK);
    CHECK(bmp_pow_u32(&r1, &a, UINT32_MAX) == BMP_OK && bmp_cmp_i64(&r1, -1) == 0);
    CHECK(bmp_pow_u32(&r1, &a, UINT32_MAX - 1u) == BMP_OK && bmp_cmp_i64(&r1, 1) == 0);
    CHECK(bmp_set_i64(&a, -3) == BMP_OK);
    CHECK(bmp_pow_u32(&a, &a, 19u) == BMP_OK && bmp_cmp_i64(&a, -1162261467LL) == 0);

    /* bmp_powm edge cases: mod == 0, exp < 0, |mod| == 1, negative base, negative modulus */
    CHECK(bmp_set_i64(&a, 7) == BMP_OK);
    CHECK(bmp_set_i64(&e, 5) == BMP_OK);
    CHECK(bmp_set_i64(&m, 0) == BMP_OK);
    CHECK(bmp_powm(&r1, &a, &e, &m) == BMP_ERR_DIV_BY_ZERO);
    CHECK(bmp_set_i64(&e, -3) == BMP_OK);
    CHECK(bmp_set_i64(&m, 13) == BMP_OK);
    CHECK(bmp_powm(&r1, &a, &e, &m) == BMP_ERR_NEGATIVE_EXP);
    CHECK(bmp_set_i64(&m, 1) == BMP_OK);
    CHECK(bmp_set_i64(&e, 0) == BMP_OK);
    CHECK(bmp_powm(&r1, &a, &e, &m) == BMP_OK && bmp_is_zero(&r1));
    CHECK(bmp_set_i64(&m, -1) == BMP_OK);
    CHECK(bmp_set_i64(&e, 99) == BMP_OK);
    CHECK(bmp_powm(&r1, &a, &e, &m) == BMP_OK && bmp_is_zero(&r1));

    /* (-17)^5 mod (-13) == (-4)^5 mod 13 == (-1024) mod 13 == 3 */
    CHECK(bmp_set_i64(&a, -17) == BMP_OK);
    CHECK(bmp_set_i64(&e, 5) == BMP_OK);
    CHECK(bmp_set_i64(&m, -13) == BMP_OK);
    CHECK(bmp_powm(&r1, &a, &e, &m) == BMP_OK && bmp_cmp_i64(&r1, 3) == 0);
    /* Aliasing dst == base, dst == exp, dst == mod */
    CHECK(bmp_powm(&a, &a, &e, &m) == BMP_OK && bmp_cmp_i64(&a, 3) == 0);
    CHECK(bmp_set_i64(&a, -17) == BMP_OK);
    CHECK(bmp_powm(&e, &a, &e, &m) == BMP_OK && bmp_cmp_i64(&e, 3) == 0);

    /* 1024-bit Diffie-Hellman key exchange */
    const char *dh1024_p =
        "ac616b42f89dd50018d54fc7bfb3ab8087555a8e52d61b0325f24d8d126495d6"
        "8db037f510a034a4f22c05b48997f1167a5acbb3b47b2103e758f49bd8938072"
        "3acaba874df42dd049a55cc3c0d91a994e5bceadde7363e5b787c6c10d9eb733"
        "ddb56c28e8cc1ff8e2a0bb589b8de89813c51f496d32ef38d3c3ade116c88d05";
    const char *dh1024_a = "d57fa64824c7d6dca55e76289fea4acddf7836f03642ac98afdfb46df551ebe8";
    const char *dh1024_b = "b32d5f3d5d557a6072d3cd09f9266601b6a7c50a75312ad7bc0aff50e4d8a580";
    const char *dh1024_puba =
        "7021a896632117d43abaa0d4a3e9a78f3853a9ee078ee082ee53c552bd496074"
        "9b4f7891158cf0d22e53eb69a232b1d5e31ef5cb0f09b3c49179b2d79a3a75e5"
        "3b08c6d5f3802c6ced96938bc5e4140a6e09e1ba5cc0563c37ca9fdddfb50488"
        "fb09bfe07ec673b01af5b4a52ff1c741d4425c63cd30ab34fac37c2be12877cd";
    const char *dh1024_pubb =
        "470dfb75636b2a6f4b5156c559444b02e23c4ca5163f6bfd052ca60284d893b7"
        "d0a39ea0c36cdec1bfa555fcc5049109a89695d7ff893eef8edbf571292d5836"
        "bffaf8e84a4f580b80ffc54709a77393ea79dcd981ec546bc20df0f006edec00"
        "548128b4d96c6b3438a49f39d26e5cbf33af4cbef2cb0f0a9d32a87423d86754";
    const char *dh1024_shared =
        "1ff56456f37e384102831993310c3647787c0d59d607cc2b231604aa2b8a9a23"
        "c03ff57ab8317d1de76ac097f8320d7c574679cdd5e0046204f5dd7f9ea8d159"
        "c5c9802edfa1fb2ea1de3d6813c35382ffc5a1247e8f3c3b6e5c8c46d96003d9"
        "922387b7c2730d44dded64d4ad3a6e877c8353ce7b18b0f891c5d19f1fbcb332";

    bmp_int_t g;
    bmp_init_u64(&g, 5ULL, &talloc);
    CHECK(bmp_set_str(&m, dh1024_p, 16) == BMP_OK);
    CHECK(bmp_set_str(&a, dh1024_a, 16) == BMP_OK);
    CHECK(bmp_set_str(&b, dh1024_b, 16) == BMP_OK);
    CHECK(bmp_powm(&r1, &g, &a, &m) == BMP_OK && check_eq_hex(&r1, dh1024_puba, &talloc));
    CHECK(bmp_powm(&r2, &g, &b, &m) == BMP_OK && check_eq_hex(&r2, dh1024_pubb, &talloc));
    CHECK(bmp_powm(&r1, &r1, &b, &m) == BMP_OK);
    CHECK(bmp_powm(&r2, &r2, &a, &m) == BMP_OK);
    CHECK(bmp_cmp(&r1, &r2) == 0 && check_eq_hex(&r1, dh1024_shared, &talloc));

    /* 2048-bit Diffie-Hellman key exchange */
    const char *dh2048_p =
        "8f1295ac0d9fe078a6f394935d2f58d80cb6eb6025c5d3d8db0c8248cfb591ea"
        "f8db5a63ede52086cf4f7f1cbb7c39c76ff4f381d1925e82589517ad951d6148"
        "8c29edd60880ecd75296314867860283f8c78f301387641233e34da82a11d82a"
        "22474b24ad1a7d403bfaa13717519c8e6d9beae640eb4bc034c70425b391f2fe"
        "d651790c732146dabbd59557928b41611e38fe5968723b1c525efde05f94bf54"
        "c6836e0cefefb265111b4f6c8e5c0f2adc5fccee9cd64429804be1e49bd4d47b"
        "d858f8ced2d1263b4caaf313d2f64cebbeb6b705bed69cf1d7fc506d0bb51f16"
        "3517a8a2ca2a6268064cfd2a90156ea8a5f1a472c2274ead11cf93300941c525";
    const char *dh2048_a = "dd89f1db86fbf78ee782be3bd032dec65b360e712df99932286a32266de51b77";
    const char *dh2048_b = "a7871565bfd9df3dbfda3c7df9cf091f9cb49071f6549333d19a2c78dddb3097";
    const char *dh2048_shared =
        "7053b0d80267525d245afe1a4756564a938fcecfb59726d1f36617b2407e7cf0"
        "0f51721b2b3b7cefa7ab24687eb5f6885b786d0ac7ef621a21b657e852765481"
        "934511b68abb17d571dfa750997d46395bac6932d70acb032b8a0ca59b6faf62"
        "afe77b6745a0ea30333554b170edc88b7244cb2477ce29b7e3dd60e06beef035"
        "d22aa6a9deeecae123d3c15d2f5b5ed676c1e7975d048f91c1f95f86b5219264"
        "4a3563c02a1a7e683d0e0f306bd9efefacd48f2f806c0167544796d7b99e2486"
        "1eab90398f6954d87761640fdf872c7a7ee06de6dd02d151adda8b68afc42d22"
        "fa95cf697508ba573b6099c04cd052859150be19dae12a58a40431523345566c";

    CHECK(bmp_set_str(&m, dh2048_p, 16) == BMP_OK);
    CHECK(bmp_set_str(&a, dh2048_a, 16) == BMP_OK);
    CHECK(bmp_set_str(&b, dh2048_b, 16) == BMP_OK);
    CHECK(bmp_powm(&r1, &g, &a, &m) == BMP_OK);
    CHECK(bmp_powm(&r2, &g, &b, &m) == BMP_OK);
    CHECK(bmp_powm(&r1, &r1, &b, &m) == BMP_OK);
    CHECK(bmp_powm(&r2, &r2, &a, &m) == BMP_OK);
    CHECK(bmp_cmp(&r1, &r2) == 0 && check_eq_hex(&r1, dh2048_shared, &talloc));

    /* 1024-bit RSA encrypt & decrypt ((m^65537 mod n)^d mod n == m) */
    const char *rsa1024_n =
        "b9f3cb9f413d34ab43f5eb72be997c9c78a92e48603a1883cea6e4a6caeb6c82"
        "d522ecf32d130930ee55d862b56061097aef0b8d202fd96a416c8259595235e2"
        "43bd3d79b37d784e787b294a7dbe5497f36ad953081fd5df8acb0dba26b7c611"
        "0a38d489d8d988d9c6d6ded806051befea6b533b45ece430505bab4f22d04729";
    const char *rsa1024_d =
        "5a2d56a406994dff7857bc34cb25d7fe71ad69da837fe8ff92a9f0dcca2f5d52"
        "1d56709e854f63f7acbd48d0a5b0f59e0955ffbe12cbe19ddbd869663720dd2b"
        "e71fc75a3ab0d80b890a89dc3f5ee33d941caec970ce2be2a497b6ca53d1550b"
        "cb90ca968c2ef8e2ad75f7f31145525209b0ec17a3ec337f39f8c13141248b61";
    const char *rsa1024_msg =
        "be08a03c54cd312ea3b0d00c7d579793a27285953d99728a281041a5767ea7f2"
        "fbc54dbe1920546baf1b91dd79f2b6c76809868c3c1a5c08c6d337f0c0f66d29"
        "71fd8a1feb1cebce53b5b64e99538823128609e721480f87ca213d21836e14fd"
        "c9b2eb46065a5650712ca4c84b71df4dfe467fc805eacfb87c6a894fa4ab";
    const char *rsa1024_ct =
        "5c57ade69ba96f670a85527c0542331b4d5f72de29113e77dc954340a1a8913b"
        "4f18a405bc7596a6ce2e793fa5f1ccfbad9b45c6895a466150f00328829f0fab"
        "14991d60df1cfb0f482724d44a132f79ac329078518a787b72daa1829efd526c"
        "8d4f014252e7d557ffd9050c6dec259a5ea17e07e4233fc6e5cd9be5d8a9f1f8";

    CHECK(bmp_set_u64(&e, 65537ULL) == BMP_OK);
    CHECK(bmp_set_str(&m, rsa1024_n, 16) == BMP_OK);
    CHECK(bmp_set_str(&a, rsa1024_msg, 16) == BMP_OK);
    CHECK(bmp_set_str(&b, rsa1024_d, 16) == BMP_OK);
    CHECK(bmp_powm(&r1, &a, &e, &m) == BMP_OK && check_eq_hex(&r1, rsa1024_ct, &talloc));
    CHECK(bmp_powm(&r2, &r1, &b, &m) == BMP_OK && bmp_cmp(&r2, &a) == 0);

    /* 2048-bit RSA encrypt & decrypt (full 2048-bit exponent d exercises Karatsuba + Knuth D!) */
    const char *rsa2048_n =
        "9505d8600694a7bc2334a00e3935e873738d1285f8d8a164c70ea1c0312ee49d"
        "33c1196254902f4c39f3614a769ada788f0fcbe53998966bfaf9d6863f81c59b"
        "0fba1ac8a25e6ba5b14a67bd139aa4e6d7d0b11cb6ab82d617da96b44883455d"
        "ca202b4dc5f628ba88244259afb326ef21fa08a87f464e1243e662d1791ba8c2"
        "dec2bf0b4c5bb9de1d005025a9ed974d36d7ad9299e48248cc0625af830de2da"
        "0b8848762075d75cb61fc217e1fabc09036c57bf89f395251bb7ab314fa65d12"
        "4f96f0ac5314c23213b8a1e1a6681e0d198023d108a0535f4725aea3de65a631"
        "cae669963f04c03b6154ae0d06b9bb8a3d262a4aed5f137fe3725e55d3683291";
    const char *rsa2048_d =
        "91239942a506217b8e3a51eca871c58cb42ce0ae94d7c010dc02772d2d79c375"
        "0c13f4ba1d2c34b4a3f85378679d984c34e1a8aeff728a866e70e82be62c691e"
        "05aa372dd35decaffac541d61802d4ba73d530ba8b7aedb9c08fc7999cca2544"
        "1c794a53bc0b6c4d880cf08653264434413e39328a8b19bc965f0b3d831b9a37"
        "6f4ae91156173d1ab2e897360f8f3eb8a3a7ee32a1cfb334eea3df59974da9e4"
        "a710523fd0aaf207476adb6113da061e9bf18e7764eab3f88fa3be92910824f1"
        "0a4fc8ac8ddd2f1761342548c5652fa390e4b108b452b8455dd0f7b6c7cf93eb"
        "bcb39a82564fae1686c436c9ddc7e4da812c49f77e9ebec74921337c669944b1";
    const char *rsa2048_msg =
        "f97cfd36fdc98bb51e3d22cb97d11afe4166550d7a138d7b64cf17ec727d5b7e"
        "68f2f6df3f1910226eaccd5d40f8086874f389281f5061f8bf7a175e3608d394"
        "63005c61f1e68352b5be1aa18ee3e9113df87c64761702d039505f134268e463"
        "d02b27db19c1aeada309712cb245fed589d4824d56142f31df1cd1b799ee9d92"
        "afd366deba485858144c64521bdc4041acb0e1eda41b695f6ec58f26cf1ee945"
        "f10973d039c15d97c56c34d3b52b1bf3faaa9fa0e214f2490f95b7719365760e"
        "a12cd2fcadd51effb2e9620f3c10941f8ab93ff2114078e86457461caea87dba"
        "b149f36e0a08b4969fa71d57e1c35e479ef4660988d8d09e041fc7bbbbbb";
    const char *rsa2048_ct =
        "1012c61674ae5edd991a68ff8ffcd79c2e28ecbac23434b90b4c178f8b256532"
        "043ea364b327ee8b8911041bb69c679ae8d851409677adf698a42f599aaedbee"
        "10b43277659de55b413fe7bcad26a78baf1649da3d51ffa3c6be7765618bf0b3"
        "62bcd95bdc4e4d3e8fa543772fa034d30ac69e9b47e0e975926361f1bce3e684"
        "2a59bb0f778f60d611cd3a67906f0583952beaa10ec8c0ff211d6bfd7bf830e0"
        "f3c49a0aaa24efcd968c512ee3d477204145a28565db8449d1fb2f9a3baeeb14"
        "ad85a763e8abdd2180112998688574c4b139e140c7ad72b500838ad2202ac887"
        "dc572a20e976d20ccc7eed325f488037e7478abc8f22e955f87979fb8468346e";

    CHECK(bmp_set_str(&m, rsa2048_n, 16) == BMP_OK);
    CHECK(bmp_set_str(&a, rsa2048_msg, 16) == BMP_OK);
    CHECK(bmp_set_str(&b, rsa2048_d, 16) == BMP_OK);
    CHECK(bmp_powm(&r1, &a, &e, &m) == BMP_OK && check_eq_hex(&r1, rsa2048_ct, &talloc));
    CHECK(bmp_powm(&r2, &r1, &b, &m) == BMP_OK && bmp_cmp(&r2, &a) == 0);

    /* GCD & LCM edge cases + 1024-bit composite Python reference vector */
    CHECK(bmp_set_i64(&a, 0) == BMP_OK && bmp_set_i64(&b, 0) == BMP_OK);
    CHECK(bmp_gcd(&r1, &a, &b) == BMP_OK && bmp_is_zero(&r1));
    CHECK(bmp_lcm(&r1, &a, &b) == BMP_OK && bmp_is_zero(&r1));
    CHECK(bmp_set_i64(&a, -48) == BMP_OK && bmp_set_i64(&b, 0) == BMP_OK);
    CHECK(bmp_gcd(&r1, &a, &b) == BMP_OK && bmp_cmp_i64(&r1, 48) == 0);
    CHECK(bmp_lcm(&r1, &a, &b) == BMP_OK && bmp_is_zero(&r1));
    CHECK(bmp_set_i64(&b, -18) == BMP_OK);
    CHECK(bmp_gcd(&r1, &a, &b) == BMP_OK && bmp_cmp_i64(&r1, 6) == 0);
    CHECK(bmp_lcm(&r2, &a, &b) == BMP_OK && bmp_cmp_i64(&r2, 144) == 0);

    const char *gcd_a =
        "873ee6cc9251e7e0b4771d8da433c51ab3f6029d7f1a904ce1b70121935f0d16"
        "d03de27a1fa18da90f647af6af032f57a125fb2006ca3bdc1a8e6044f3164cdf"
        "9e82ec222b07611fff9c68ca84160b9412fa0cbfc74051d0325faf8af808cff6"
        "a1c33f91825b13740acf9c5eec74b2667b58df3d6268c14b90ee37a9f42c7047";
    const char *gcd_b =
        "91be1e893cb537f3db66fee4fc5b4945984db7216c9723d969ce6961cac9e281"
        "b3532861a4f17f0bb31aa038b7d82562be3acad45608a73be3d89fcdc23d9a4f"
        "0b95332d3a0b6c758fbc441a9ff61aaf5324f33a8467300d104ff2e71cb2d9fb"
        "aa0bcab08fb986f8398480bef3f68f7477d3138634a4f3be3e127ec0eee29e15";
    const char *gcd_g =
        "a35fc0be8ad120271aed2f9f717f23316b1c5de1d4037546f89ed6cd14fc5831"
        "77993894f2ab543c8f3470341d346e1b6fd99af72cf057e4d276eb2653f28bfb";
    const char *gcd_lcm =
        "78a662e1c6e0dfa7c65c4229b9a0be97d9b4c77dda2f219b2b169e55e232c735"
        "3888520ad067d8e4fda985c26d7efbf8b60c6ba851a3c6721e54c84874834bed"
        "7c97c187026670e1d719990ffb04771ac8ebaf6668674d5e56c4df244e30c1f4"
        "442042ef2c8674c77c468bf2ddcf48e2eeb7f85ac67ba6456d8ab6dd361a3374"
        "67c249820d41f5e1293c8d1b6c39a8467652b6b569912e0f6b94f7b884eade01"
        "9402f3c6ddbe7fd13638449b8c05beeb0d0c243cd1d1a27fcc2a777360919409";

    CHECK(bmp_set_str(&a, gcd_a, 16) == BMP_OK && bmp_neg(&a, &a) == BMP_OK);
    CHECK(bmp_set_str(&b, gcd_b, 16) == BMP_OK);
    CHECK(bmp_gcd(&r1, &a, &b) == BMP_OK && check_eq_hex(&r1, gcd_g, &talloc));
    CHECK(bmp_lcm(&r2, &a, &b) == BMP_OK && check_eq_hex(&r2, gcd_lcm, &talloc));

    /* Verify gcd(a, b) * lcm(a, b) == |a * b| */
    CHECK(bmp_mul(&r1, &r1, &r2) == BMP_OK);
    CHECK(bmp_mul(&r2, &a, &b) == BMP_OK && bmp_abs(&r2, &r2) == BMP_OK);
    CHECK(bmp_cmp(&r1, &r2) == 0);

    bmp_destroy(&g);
    bmp_destroy(&a);
    bmp_destroy(&b);
    bmp_destroy(&e);
    bmp_destroy(&m);
    bmp_destroy(&r1);
    bmp_destroy(&r2);
    CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);
}

/* -------------------------------------------------------------------------
 * 6. Bitwise & Shift Operations (Infinite Two's-Complement) + Aliasing + OOM
 * ------------------------------------------------------------------------- */
static void test_bitwise_twos_complement_aliasing_and_oom(void) {
    track_ctx_t tctx = { 0, 0, 0, 0 };
    bmp_alloc_t talloc = { track_alloc_fn, track_free_fn, &tctx };

    bmp_int_t a, b, c, r;
    bmp_init(&a, &talloc);
    bmp_init(&b, &talloc);
    bmp_init(&c, &talloc);
    bmp_init(&r, &talloc);

    /* Python 300-bit negative & positive infinite two's-complement reference vectors */
    CHECK(bmp_set_str(&a, "-c8d491f78f1d1d0435c7f4e88f7d8dd9b38a98ccaf07c530a287038be163e1a26bf78176d89", 16) == BMP_OK);
    CHECK(bmp_set_str(&b, "-b235b1b8ee7c603a1911afce2704beb94ce9382d02498c92f55213cc1a13fda8c", 16) == BMP_OK);
    CHECK(bmp_set_str(&c, "f0003ce584bea35291b6e481082497aed24f3a9cbaffb8aae41032777c10eb1062dd92", 16) == BMP_OK);

    CHECK(bmp_bit_and(&r, &a, &b) == BMP_OK);
    CHECK(check_eq_hex(&r, "-c8d491f78fbf3db5bdeffce8bf7d9dffffaf9cfebf4fed38af874b8ff3f7f3b3efff93fff8c", &talloc));

    CHECK(bmp_bit_or(&r, &a, &b) == BMP_OK);
    CHECK(check_eq_hex(&r, "-10150030c674600a1901898202008ca904c130200201888061400248120174889", &talloc));

    CHECK(bmp_bit_xor(&r, &a, &b) == BMP_OK);
    CHECK(check_eq_hex(&r, "c8d491f78faf28b58d298888b5649c767dad9c72164b2c088f854a077396b3b1a7ed928b703", &talloc));

    CHECK(bmp_bit_and(&r, &a, &c) == BMP_OK);
    CHECK(check_eq_hex(&r, "e0000c2404bca300913600010024870652050a80a8f5908ac400204164104000609012", &talloc));

    CHECK(bmp_bit_or(&r, &a, &c) == BMP_OK);
    CHECK(check_eq_hex(&r, "-c8d490f78c11050415c2d4e081358d59b28010c80c0604100005018ae040802261468152009", &talloc));

    CHECK(bmp_bit_xor(&r, &a, &c) == BMP_OK);
    CHECK(check_eq_hex(&r, "-c8d49ef78cd3454fdff2ddf3e1359d5bfaf075e85cae0e9f590dadcae24496636546875b01b", &talloc));

    CHECK(bmp_shr_bits(&r, &a, 73u) == BMP_OK);
    CHECK(check_eq_hex(&r, "-646a48fbc78e8e821ae3fa7447bec6ecd9c54c665783e298514381c60", &talloc));

    CHECK(bmp_shl_bits(&r, &a, 69u) == BMP_OK);
    CHECK(check_eq_hex(&r, "-191a923ef1e3a3a086b8fe9d11efb1bb3671531995e0f8a61450e0717c2c7c344d7ef02edb1200000000000000000", &talloc));

    /* Boundary carry in two's-complement magnitude conversion:
     * (-0x80000000) & (-0x80000001) == -0x100000000 (grows from 1 limb to 2 limbs!) */
    CHECK(bmp_set_i64(&a, -2147483648LL) == BMP_OK);
    CHECK(bmp_set_i64(&b, -2147483649LL) == BMP_OK);
    CHECK(bmp_bit_and(&r, &a, &b) == BMP_OK);
    CHECK(bmp_cmp_i64(&r, -4294967296LL) == 0);

    /* Floor arithmetic right-shift edge cases */
    CHECK(bmp_set_i64(&a, -7) == BMP_OK);
    CHECK(bmp_shr_bits(&r, &a, 2u) == BMP_OK && bmp_cmp_i64(&r, -2) == 0);
    CHECK(bmp_set_i64(&a, -8) == BMP_OK);
    CHECK(bmp_shr_bits(&r, &a, 2u) == BMP_OK && bmp_cmp_i64(&r, -2) == 0);
    CHECK(bmp_shr_bits(&r, &a, 500u) == BMP_OK && bmp_cmp_i64(&r, -1) == 0);
    CHECK(bmp_set_i64(&a, 8) == BMP_OK);
    CHECK(bmp_shr_bits(&r, &a, 500u) == BMP_OK && bmp_is_zero(&r));

    /* Comprehensive self-aliasing checks */
    CHECK(bmp_set_i64(&a, -123456789LL) == BMP_OK);
    CHECK(bmp_add(&a, &a, &a) == BMP_OK && bmp_cmp_i64(&a, -246913578LL) == 0);
    CHECK(bmp_sub(&a, &a, &a) == BMP_OK && bmp_is_zero(&a) && !a.neg);
    CHECK(bmp_set_i64(&a, -99991LL) == BMP_OK);
    CHECK(bmp_bit_xor(&a, &a, &a) == BMP_OK && bmp_is_zero(&a) && !a.neg);

    bmp_destroy(&a);
    bmp_destroy(&b);
    bmp_destroy(&c);
    bmp_destroy(&r);
    CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);

    /* OOM fault-injection check: fail on every allocation point and confirm 0 leaks */
    for (size_t fail_at = 1u; fail_at <= 6u; ++fail_at) {
        tctx.total_allocs = 0u;
        tctx.fail_after   = fail_at;
        bmp_int_t x, y, z;
        bmp_init(&x, &talloc);
        bmp_init(&y, &talloc);
        bmp_init(&z, &talloc);
        (void)bmp_set_str(
            &x,
            "c7482a532f29dc6968291e8e847fe74c088397bb926a6318ebebe551b92d3b7e"
            "9dc002409d25e5e41d3192031e1f3ebbeafc5a04066f687f8c6d422aa6cdc727"
            "0f9ee7de8df85ba8d0f147414ca21aea14d6aa1faf73bb3fe8626c4bf58e207a"
            "2a3da60d3d12bb7409b9083ee1a96f461280f160579783c24e00e572178f3196",
            16
        );
        (void)bmp_copy(&y, &x);
        (void)bmp_mul(&z, &x, &y);
        bmp_destroy(&x);
        bmp_destroy(&y);
        bmp_destroy(&z);
        CHECK(tctx.active_blocks == 0u && tctx.active_bytes == 0u);
    }
}

int main(void) {
    test_lifecycle_i64_u64_and_bits();
    test_string_parsing_and_base_roundtrips();
    test_karatsuba_multiplication();
    test_knuth_division_and_addback();
    test_powm_dh_rsa_gcd_lcm();
    test_bitwise_twos_complement_aliasing_and_oom();

    if (g_fails == 0) {
        printf("PASS: all %d assertions passed.\n", g_checks);
        return 0;
    }
    fprintf(stderr, "FAILED: %d / %d assertions failed.\n", g_fails, g_checks);
    return 1;
}
