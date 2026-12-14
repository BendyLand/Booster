# `burl` — Pure C11 Port of Boost.URL

A zero-dependency ISO C11 implementation of **Boost.URL** featuring a zero-allocation RFC 3986 URI view parser, lazy query-parameter and path-segment iterators, percent-encoding/decoding, RFC 3986 Section 5.2 relative reference resolution, and Section 6.2.2 syntax-based normalization.

## Architecture & Feature Overview

1. **Zero-Allocation RFC 3986 URI Views (`burl_view_t`)**
   - `burl_parse_uri`, `burl_parse_uri_reference`, and `burl_parse_origin_form` (RFC 7230 HTTP request-target) parse directly into `burl_str_t` `(ptr, len)` slices with zero heap allocations.
   - Extracts and validates `scheme` (+ `burl_scheme_id_t` & `burl_effective_port`), `userinfo` (`user`, `password`), `host` (`BURL_HOST_NAME`, `BURL_HOST_IPV4`, `BURL_HOST_IPV6` `[::1]`, `BURL_HOST_IPVFUTURE` `[v1....]`, exposing both `encoded_host` and bracket-stripped `host_address`), `port` (`port_number`), `path`, `query`, and `fragment`.
2. **Lazy Zero-Allocation Query Parameter & Path Segment Iterators**
   - `burl_params_iter_t`: iterates `&`-delimited query parameters (`key`, `value`, `has_value`), plus zero-allocation decoded-key lookup via `burl_query_find`.
   - `burl_segments_iter_t`: iterates `/`-delimited path segments lazily.
3. **Percent-Encoding & Decoding (`burl_pct_encode`, `burl_pct_decode`)**
   - Character-set presets (`UNRESERVED`, `USERINFO`, `PATH_SEGMENT`, `PATH`, `QUERY`, `FRAGMENT`, `FORM_COMPONENT`), `application/x-www-form-urlencoded` `+`/space toggle, binary-safe `%00` round-tripping, and strict `%HH` validation.
4. **RFC 3986 Reference Resolution & Normalization**
   - `burl_remove_dot_segments` (Section 5.2.4) and `burl_resolve` / `burl_resolve_str` / `burl_resolve_alloc` (Section 5.2.2, verified against all 37 official RFC 3986 Section 5.4 Normal & Abnormal examples).
   - `burl_normalize` (Section 6.2.2): lowercases scheme & host, uppercases `%HH`, decodes percent-encoded unreserved bytes, removes dot segments, and optionally strips default scheme ports.
5. **Zero-Dependency Shared Allocator ABI (`booster_alloc_t`)**
   - Shares the standalone `booster_alloc_t` `(bytes, align, ctx)` callback signature so `c/container` PMR arenas plug directly into `burl_*_alloc` helpers without casts or sibling `#include`s.

## Dual Distribution

1. **Single-Header-Only**: `single_header/burl.h` (`#define BURL_HEADER_ONLY` or `#define BURL_IMPLEMENTATION`)
2. **Single Linkable Shared Library**: `build/libburl.so` + `include/burl.h`

## Building & Testing

```bash
make          # Builds build/libburl.so and generates single_header/burl.h
make test     # Runs test suite against both libburl.so and single_header/burl.h
make clean    # Removes build/
```
