# Boost.UUID in Pure C11 (`buuid`)

A self-contained ISO C11 port of **Boost.UUID** (`boost::uuids`) implementing RFC 4122 and RFC 9562 128-bit UUIDs with zero external dependencies.

## Features

- **16-Byte Value Type (`buuid_t`)**: Nil (`buuid_nil`), Max (`buuid_max`), version & variant inspection, lexicographical comparison (`buuid_cmp`), equality, swap, and 64-bit avalanche hash (`buuid_hash`).
- **UUIDv4 (`random_generator`)**: Cryptographically seeded via `/dev/urandom` (`buuid_v4_gen`) or deterministic/custom entropy callbacks (`buuid_v4_gen_custom`, `buuid_v4_from_random`).
- **UUIDv5 (`name_generator_sha1`)**: Built-in one-shot and streaming SHA-1 namespace hashing (`buuid_v5_gen`, `buuid_v5_init`/`update`/`final`) with standard namespaces (`buuid_ns_dns`, `buuid_ns_url`, `buuid_ns_oid`, `buuid_ns_x500`).
- **UUIDv7 (`time_generator_v7`)**: RFC 9562 48-bit Unix millisecond epoch time-ordered UUIDs (`buuid_v7_gen`, `buuid_v7_timestamp_ms`) plus a stateful monotonic generator (`buuid_v7_state_t`) guaranteeing strict chronological sort order across sub-millisecond bursts and wall-clock rollbacks.
- **String & Binary Conversion**: Canonical `8-4-4-4-12` (lower/upper), compact 32-hex, `{...}` braced formatting, strict parser (`buuid_parse` supporting canonical, braced, 32-hex, and `urn:uuid:`), and 16-byte binary load/store.

## Building & Testing

```bash
make          # Builds build/libbuuid.so and generates single_header/buuid.h
make test     # Runs test suite against both shared library and single-header
```
