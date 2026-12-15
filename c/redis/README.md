# `bredis` — Pure C11 Port of Boost.Redis

A zero-dependency Sans-I/O ISO C11 implementation of **Boost.Redis** providing a complete incremental RESP3 & RESP2 streaming state-machine parser, binary-safe pipelined request builder, and full-duplex multiplexer session separating out-of-band RESP3 `>` Push frames from pipelined command replies.

## Architecture & Feature Overview

1. **Complete RESP3 & RESP2 Streaming State-Machine Parser (`bredis_parser_t`)**
   - Incremental byte-by-byte / chunked feed (`bredis_parser_feed`) returning exact consumed byte counts so pipelined back-to-back server frames parse cleanly without over-reading.
   - Allocator-backed AST / DOM (`bredis_node_t`) supporting all RESP3 data types:
     - Simple String (`+`), Simple Error (`-`), signed 64-bit Integer (`:`), Null (`_` + legacy RESP2 `$-1` and `*-1`), Double (`,`, including `inf`, `-inf`, `nan`), Boolean (`#t`, `#f`), binary-safe Blob String (`$`), Blob Error (`!`), Verbatim String (`=` with 3-char `encoding` + payload), and Big Number (`(`).
     - Aggregates: Array (`*`), Set (`~`), Push (`>`), Map (`%`), and RESP3 Attribute metadata prefixes (`|` attached directly to `node->attributes` at top-level or nested inside containers).
     - Streamed / chunked RESP3 strings (`$?\r\n;4\r\nHell\r\n;2\r\no!\r\n;0\r\n`) and streamed aggregates (`*?\r\n...\r\n.\r\n`).
2. **Pipelined Request Builder (`bredis_request_t` = `boost::redis::request`)**
   - Binary-safe command serialization (`bredis_req_push_args`, `bredis_req_push_strs`) and convenience builders (`bredis_req_hello3`, `bredis_req_ping`, `bredis_req_get`, `bredis_req_set`, `bredis_req_hset`, `bredis_req_subscribe`).
3. **Multiplexer / Pipeline Session (`bredis_conn_state_t`) & POSIX Transport**
   - Queues pipelined requests, tracks in-flight response counts, routes unsolicited `>` Push frames (Pub/Sub & client-side caching invalidations) to callbacks and/or a dedicated push queue, and matches normal replies 1-to-1 to queued commands, with optional non-blocking POSIX `socketpair` / descriptor helpers.
4. **Zero-Dependency Shared Allocator ABI (`booster_alloc_t`)**
   - Shares the standalone `booster_alloc_t` `(bytes, align, ctx)` callback signature so `c/container` PMR arenas plug directly into `bredis_*` without sibling `#include` dependencies.

## Dual Distribution

1. **Single-Header-Only**: `single_header/bredis.h` (`#define BREDIS_HEADER_ONLY` or `#define BREDIS_IMPLEMENTATION`)
2. **Single Linkable Shared Library**: `build/libbredis.so` + `include/bredis.h`

## Building & Testing

```bash
make          # Builds build/libbredis.so and generates single_header/bredis.h
make test     # Runs test suite against both libbredis.so and single_header/bredis.h
make clean    # Removes build/
```
