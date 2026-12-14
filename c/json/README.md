# `bjson` — Pure C11 Port of Boost.JSON

A zero-dependency ISO C11 implementation of **Boost.JSON** designed around monotonic/arena memory allocation, an 8-kind DOM, incremental pull/push streaming parsers, compact & pretty streaming serialization, and RFC 6901 JSON Pointer navigation.

## Architecture & Feature Overview

1. **Arena / Monotonic Memory Resource (`bjson_arena_t` + `booster_alloc_t`)**
   - Mirrors `boost::json::monotonic_resource` / `static_resource`: optional caller-supplied initial stack buffer + geometric bump-allocated chunks for near-zero per-node `malloc` overhead and O(1) bulk reset/teardown.
   - Shares the standalone `booster_alloc_t` `(bytes, align, ctx)` callback struct signature so `c/container` PMR allocators (`bcont_monotonic_alloc`, `bcont_pool_alloc`) also plug directly into `bjson_*` with zero cross-header `#include` dependencies.
2. **8-Kind Boost.JSON DOM (`bjson_value_t`)**
   - `null`, `bool`, `int64`, `uint64` (preserving full 64-bit unsigned range `INT64_MAX+1..UINT64_MAX`), `double`, 15-byte SSO `string` (binary-safe with embedded `\0` support), contiguous `array`, and insertion-order-preserving `object` with automatic open-addressed hash indexing once `size >= 8`.
   - Deep `bjson_value_copy`, cross-integer `bjson_value_equal` (`int64(42) == uint64(42)`), and lossless numeric conversions (`bjson_try_to_int64`, `bjson_try_to_uint64`, `bjson_try_to_double`).
3. **Incremental Pull & Push Streaming Parsers (`bjson_pull_parser_t`, `bjson_stream_parser_t`)**
   - Non-recursive byte-level state machine handling arbitrary 1-byte or network-packet chunk boundaries without pre-buffering the payload.
   - Full RFC 8259 grammar: UTF-8 multi-byte sequence validation across chunk boundaries, `\uXXXX` + UTF-16 surrogate pair decoding (`\uD83D\uDE80` -> 4-byte UTF-8), exact `int64` / `uint64` / `double` classification, concatenated/NDJSON streaming via `write_some`, and optional `allow_comments` (`//`, `/*...*/`) & `allow_trailing_commas`.
4. **Compact & Pretty Streaming Serializer (`bjson_serializer_t`)**
   - Non-recursive pull-buffer serializer (`bjson_serializer_read`) emitting compact or indented JSON into arbitrarily small output buffers (even 1 byte at a time), plus `bjson_serialize` and `bjson_serialize_fp`.
5. **RFC 6901 JSON Pointer (`"/a/b/0"`)**
   - `bjson_find_pointer`, `bjson_find_pointer_mut`, and auto-vivifying `bjson_set_pointer` with strict `~1`/`~0` unescaping (`~01` -> `~1`), RFC 6901 array index validation, and `"-"` array append.

## Dual Distribution

1. **Single-Header-Only**: `single_header/bjson.h` (`#define BJSON_HEADER_ONLY` or `#define BJSON_IMPLEMENTATION`, link with `-lm`)
2. **Single Linkable Shared Library**: `build/libbjson.so` + `include/bjson.h`

## Building & Testing

```bash
make          # Builds build/libbjson.so and generates single_header/bjson.h
make test     # Runs test suite against both libbjson.so and single_header/bjson.h
make clean    # Removes build/
```
