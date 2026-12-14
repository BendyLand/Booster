#ifdef USE_SINGLE_HEADER
#  define BURL_HEADER_ONLY
#  include "burl.h"
#else
#  include "burl.h"
#endif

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
 * 1. Zero-Allocation RFC 3986 `url_view` Parsing & Host Variants
 * ------------------------------------------------------------------------- */
static void test_uri_views_and_hosts(void) {
    burl_view_t v;

    /* Full HTTPS URI with user:pass, reg-name, port, path, query, fragment */
    const char *u1 = "HTTPS://alice:s3cr3t@api.example.com:8443/v1/search/items?tag=c%2B%2B&empty=&flag#top";
    CHECK(burl_parse_uri(u1, &v) == BURL_OK);
    CHECK(burl_str_eq_cstr(v.scheme, "HTTPS") && v.scheme_id == BURL_SCHEME_HTTPS);
    CHECK(v.has_authority && v.has_userinfo && v.has_password);
    CHECK(burl_str_eq_cstr(v.user, "alice"));
    CHECK(burl_str_eq_cstr(v.password, "s3cr3t"));
    CHECK(v.host_type == BURL_HOST_NAME && burl_str_eq_cstr(v.host_address, "api.example.com"));
    CHECK(v.has_port && v.port_number == 8443u && burl_effective_port(&v) == 8443u);
    CHECK(burl_str_eq_cstr(v.path, "/v1/search/items"));
    CHECK(v.has_query && burl_str_eq_cstr(v.query, "tag=c%2B%2B&empty=&flag"));
    CHECK(v.has_fragment && burl_str_eq_cstr(v.fragment, "top"));

    /* Lazy path segment iteration */
    burl_segments_iter_t sit;
    burl_segments_iter_init(&sit, v.path);
    burl_str_t seg;
    CHECK(burl_segments_iter_next(&sit, &seg) && burl_str_eq_cstr(seg, "v1"));
    CHECK(burl_segments_iter_next(&sit, &seg) && burl_str_eq_cstr(seg, "search"));
    CHECK(burl_segments_iter_next(&sit, &seg) && burl_str_eq_cstr(seg, "items"));
    CHECK(!burl_segments_iter_next(&sit, &seg));

    /* Lazy query parameter iteration */
    burl_params_iter_t pit;
    burl_params_iter_init(&pit, &v);
    burl_param_t p;
    CHECK(burl_params_iter_next(&pit, &p) && burl_str_eq_cstr(p.key, "tag") && p.has_value && burl_str_eq_cstr(p.value, "c%2B%2B"));
    CHECK(burl_params_iter_next(&pit, &p) && burl_str_eq_cstr(p.key, "empty") && p.has_value && p.value.len == 0);
    CHECK(burl_params_iter_next(&pit, &p) && burl_str_eq_cstr(p.key, "flag") && !p.has_value);
    CHECK(!burl_params_iter_next(&pit, &p));

    /* Decoded query key lookup */
    const char *u_q = "http://localhost/?first+name=Grace&lang=C11";
    CHECK(burl_parse_uri(u_q, &v) == BURL_OK);
    CHECK(burl_effective_port(&v) == 80u);
    CHECK(burl_query_find(&v, "first name", true, &p) && burl_str_eq_cstr(p.value, "Grace"));
    CHECK(!burl_query_find(&v, "missing", true, &p));

    /* IPv4, IPv6, IPvFuture, file:/// empty host, & origin-form */
    CHECK(burl_parse_uri("http://192.168.0.254:8080/ok", &v) == BURL_OK && v.host_type == BURL_HOST_IPV4);
    CHECK(burl_parse_uri("http://192.168.0.256/bad", &v) == BURL_OK && v.host_type == BURL_HOST_NAME);
    CHECK(burl_parse_uri("wss://[2001:db8::1]:9443/ws", &v) == BURL_OK);
    CHECK(v.host_type == BURL_HOST_IPV6);
    CHECK(burl_str_eq_cstr(v.encoded_host, "[2001:db8::1]"));
    CHECK(burl_str_eq_cstr(v.host_address, "2001:db8::1"));
    CHECK(v.port_number == 9443u);

    CHECK(burl_parse_uri("http://[::ffff:192.0.2.128]/v4map", &v) == BURL_OK && v.host_type == BURL_HOST_IPV6);
    CHECK(burl_parse_uri("http://[v1.fe80::a+en1]/fut", &v) == BURL_OK && v.host_type == BURL_HOST_IPVFUTURE);
    CHECK(burl_parse_uri("file:///etc/hosts", &v) == BURL_OK && v.has_authority && v.encoded_host.len == 0);
    CHECK(burl_parse_uri("mailto:dev@booster.org", &v) == BURL_OK && !v.has_authority && burl_str_eq_cstr(v.path, "dev@booster.org"));

    CHECK(burl_parse_origin_form("/api/v2/nodes?active=1", &v) == BURL_OK);
    CHECK(burl_str_eq_cstr(v.path, "/api/v2/nodes") && burl_str_eq_cstr(v.query, "active=1"));
    CHECK(burl_parse_origin_form("http://evil.com/x", &v) != BURL_OK);
    CHECK(burl_parse_origin_form("//evil.com/x", &v) != BURL_OK);

    /* Reject malformed URIs */
    CHECK(burl_parse_uri("relative/only", &v) == BURL_ERR_INVALID_SCHEME);
    CHECK(burl_parse_uri_reference("1badscheme:foo", &v) == BURL_ERR_INVALID_SCHEME);
    CHECK(burl_parse_uri("http://[::1::2]/bad", &v) == BURL_ERR_INVALID_IPV6);
    CHECK(burl_parse_uri("http://example.com:70000/", &v) == BURL_ERR_INVALID_PORT);
    CHECK(burl_parse_uri("http://example.com/bad%2Gescape", &v) == BURL_ERR_INVALID_PCT_ENCODING);
    CHECK(burl_parse_uri("http://example.com/has space", &v) == BURL_ERR_INVALID_CHAR);
}

/* -------------------------------------------------------------------------
 * 2. Percent-Encoding & Percent-Decoding
 * ------------------------------------------------------------------------- */
static void test_percent_codec(void) {
    const char *raw = "hello world! a+b=c&d/e?~";
    char enc[128];
    size_t enc_len = 0;

    CHECK(burl_pct_encode(raw, strlen(raw), BURL_CHARSET_FORM_COMPONENT, true, enc, sizeof(enc), &enc_len) == BURL_OK);
    CHECK(strcmp(enc, "hello+world%21+a%2Bb%3Dc%26d%2Fe%3F~") == 0);

    char dec[128];
    size_t dec_len = 0;
    CHECK(burl_pct_decode(enc, enc_len, true, dec, sizeof(dec), &dec_len) == BURL_OK);
    CHECK(dec_len == strlen(raw) && strcmp(dec, raw) == 0);

    /* Binary NUL `%00` round-trip & malformed `%` rejection */
    const char bin[4] = { 'A', '\0', 'B', '%' };
    size_t a_len = 0;
    char *a_enc = burl_pct_encode_alloc(bin, 4u, BURL_CHARSET_UNRESERVED, false, NULL, &a_len);
    CHECK(a_enc != NULL && strcmp(a_enc, "A%00B%25") == 0);

    size_t b_len = 0;
    burl_err_t b_err = BURL_OK;
    char *a_dec = burl_pct_decode_alloc(a_enc, a_len, false, NULL, &b_len, &b_err);
    CHECK(a_dec != NULL && b_err == BURL_OK && b_len == 4u && memcmp(a_dec, bin, 4u) == 0);

    burl_default_alloc()->free_fn(a_dec, b_len + 1u, 8u, NULL);
    burl_default_alloc()->free_fn(a_enc, a_len + 1u, 8u, NULL);

    CHECK(!burl_pct_validate("abc%2", 5u));
    CHECK(burl_pct_decode("abc%ZZ", 6u, false, dec, sizeof(dec), &dec_len) == BURL_ERR_INVALID_PCT_ENCODING);
}

/* -------------------------------------------------------------------------
 * 3. All Official RFC 3986 Section 5.4.1 & 5.4.2 Resolution Test Vectors
 *    + Section 6.2.2 Normalization
 * ------------------------------------------------------------------------- */
static void test_rfc3986_resolution_and_normalization(void) {
    const char *base = "http://a/b/c/d;p?q";

    static const struct {
        const char *ref;
        const char *expected;
    } cases[] = {
        /* RFC 3986 Section 5.4.1 Normal Examples */
        { "g:h",           "g:h" },
        { "g",             "http://a/b/c/g" },
        { "./g",           "http://a/b/c/g" },
        { "g/",            "http://a/b/c/g/" },
        { "/g",            "http://a/g" },
        { "//g",           "http://g" },
        { "?y",            "http://a/b/c/d;p?y" },
        { "g?y",           "http://a/b/c/g?y" },
        { "#s",            "http://a/b/c/d;p?q#s" },
        { "g#s",           "http://a/b/c/g#s" },
        { "g?y#s",         "http://a/b/c/g?y#s" },
        { ";x",            "http://a/b/c/;x" },
        { "g;x",           "http://a/b/c/g;x" },
        { "g;x?y#s",       "http://a/b/c/g;x?y#s" },
        { "",              "http://a/b/c/d;p?q" },
        { ".",             "http://a/b/c/" },
        { "./",            "http://a/b/c/" },
        { "..",            "http://a/b/" },
        { "../",           "http://a/b/" },
        { "../g",          "http://a/b/g" },
        { "../..",         "http://a/" },
        { "../../",        "http://a/" },
        { "../../g",       "http://a/g" },

        /* RFC 3986 Section 5.4.2 Abnormal Examples */
        { "../../../g",    "http://a/g" },
        { "../../../../g", "http://a/g" },
        { "/./g",          "http://a/g" },
        { "/../g",         "http://a/g" },
        { "g.",            "http://a/b/c/g." },
        { ".g",            "http://a/b/c/.g" },
        { "g..",           "http://a/b/c/g.." },
        { "..g",           "http://a/b/c/..g" },
        { "./../g",        "http://a/b/g" },
        { "./g/.",         "http://a/b/c/g/" },
        { "g/./h",         "http://a/b/c/g/h" },
        { "g/../h",        "http://a/b/c/h" },
        { "g;x=1/./y",     "http://a/b/c/g;x=1/y" },
        { "g;x=1/../y",    "http://a/b/c/y" }
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        char out[128];
        size_t olen = 0;
        burl_err_t err = burl_resolve_str(base, cases[i].ref, out, sizeof(out), &olen);
        CHECK(err == BURL_OK);
        if (strcmp(out, cases[i].expected) != 0) {
            fprintf(stderr, "Mismatch for ref '%s': got '%s', expected '%s'\n",
                    cases[i].ref, out, cases[i].expected);
        }
        CHECK(strcmp(out, cases[i].expected) == 0);
    }

    /* RFC 3986 Section 6.2.2 Syntax-Based Normalization */
    const char *messy = "HTTP://Example.COM:80/%7euser/a/b/../c/%2f%41%42?k=%3d#Frag";
    char norm[128];
    size_t nlen = 0;
    CHECK(burl_normalize(messy, strlen(messy), true, norm, sizeof(norm), &nlen) == BURL_OK);
    CHECK(strcmp(norm, "http://example.com/~user/a/c/%2FAB?k=%3D#Frag") == 0);
}

int main(void) {
    test_uri_views_and_hosts();
    test_percent_codec();
    test_rfc3986_resolution_and_normalization();

    if (g_fails != 0) {
        fprintf(stderr, "FAILED: %d / %d assertions failed.\n", g_fails, g_checks);
        return 1;
    }
    printf("All %d assertions in test_burl passed!\n", g_checks);
    return 0;
}
