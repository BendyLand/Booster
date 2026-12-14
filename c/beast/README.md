# `bbeast` — Pure C11 Port of Boost.Beast

A zero-dependency Sans-I/O ISO C11 implementation of **Boost.Beast** providing incremental state-machine HTTP/1.1 request/response parsing and serialization, RFC 7230 chunked transfer encoding, and RFC 6455 WebSocket upgrade handshakes and frame encoding/decoding strictly over caller byte buffers (working standalone or plugged directly into `c/asio`).

## Architecture & Feature Overview

1. **Sans-I/O Incremental HTTP/1.1 Parser (`bbeast_http_parser_t`)**
   - Byte-by-byte state machine (`bbeast_http_parser_consume`) handling arbitrary 1-byte or packet splits across start-lines, headers, `Content-Length` bodies, `Transfer-Encoding: chunked` bodies (including `;ext=...` chunk extensions and trailing header fields), `HEAD`/`1xx`/`204`/`304` bodyless responses, close-delimited responses (`put_eof`), and pipelined back-to-back messages in a single buffer.
   - Enforces configurable `max_header_bytes` / `max_body_bytes` limits and RFC 7230 Section 3.3.3 request-smuggling protections (rejecting simultaneous `Transfer-Encoding` + `Content-Length`, conflicting `Content-Length` values, and whitespace before header colons).
2. **HTTP/1.1 Message Model, Serializer, & Chunked Encoder (`bbeast_http_msg_t`)**
   - Case-insensitive header & trailer lookup, RFC 7230 `keep_alive` inspection, full message serialization (`bbeast_http_serialize`, `bbeast_http_serialize_alloc`), and incremental chunked encoders (`bbeast_http_encode_chunk`, `bbeast_http_encode_final_chunk`).
3. **Sans-I/O RFC 6455 WebSocket Handshake & Frame Codec (`bbeast_ws_*`)**
   - Self-contained RFC 3174 SHA-1 + RFC 4648 Base64 engine computing `Sec-WebSocket-Accept` (`bbeast_ws_accept_key`) and building/validating HTTP/1.1 `101 Switching Protocols` upgrade messages.
   - Frame encoder (`bbeast_ws_encode_frame`, `bbeast_ws_encode_close`) supporting 7-bit (`<= 125`), 16-bit (`126..65535`), and 64-bit (`>= 65536`) lengths and 32-bit XOR masking.
   - Incremental frame & fragmented-message decoder (`bbeast_ws_decoder_t`) enforcing client/server masking roles, RSV bits, control frame size/FIN rules, close status code validity, multi-frame message reassembly across interleaved `PING`/`PONG` control frames, and strict UTF-8 validation on `TEXT` and `CLOSE` payloads.
4. **Zero-Dependency Shared Allocator ABI (`booster_alloc_t`)**
   - Shares the standalone `booster_alloc_t` `(bytes, align, ctx)` callback signature so `c/container` PMR arenas plug directly into `bbeast_*` without casts or sibling `#include`s.

## Dual Distribution

1. **Single-Header-Only**: `single_header/bbeast.h` (`#define BBEAST_HEADER_ONLY` or `#define BBEAST_IMPLEMENTATION`)
2. **Single Linkable Shared Library**: `build/libbbeast.so` + `include/bbeast.h`

## Building & Testing

```bash
make          # Builds build/libbbeast.so and generates single_header/bbeast.h
make test     # Runs test suite against both libbbeast.so and single_header/bbeast.h
make clean    # Removes build/
```
