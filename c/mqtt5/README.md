# `bmqtt5` — Pure C11 Port of Boost.MQTT5

A zero-dependency Sans-I/O ISO C11 implementation of **Boost.MQTT5** providing full OASIS MQTT v5.0 wire-protocol framing, Variable Byte Integer and UTF-8 / Binary / String-Pair primitives, the MQTT v5.0 Properties codec, encoders and decoders for all 15 MQTT v5.0 Control Packets, Section 4.7 wildcard topic matching, and QoS 1/2 Packet-ID and Topic-Alias session state helpers.

## Architecture & Feature Overview

1. **MQTT v5.0 Wire Primitives (`bmqtt5_varint_*`, `bmqtt5_utf8_is_valid`, String/Binary/Pair Codecs)**
   - 1..4 byte Variable Byte Integer (`0..268,435,455`) encode/decode with strict rejection of overlong and 5-byte malformed sequences.
   - OASIS MQTT v5.0 Section 1.5.4 UTF-8 validation rejecting `U+0000`, C0/C1 control characters (`U+0001..001F`, `U+007F..009F`), UTF-16 surrogates, overlong UTF-8 sequences, and Unicode non-characters.
2. **MQTT v5.0 Properties Codec (`bmqtt5_props_t`)**
   - Encodes and decodes MQTT v5.0 properties including repeatable `User Property` (`0x26`) lists and `Subscription Identifier` (`0x0B`), while rejecting duplicate non-repeatable properties and illegal zero/out-of-range values.
3. **All 15 MQTT v5.0 Control Packets & Streaming Frame Decoder (`bmqtt5_frame_next`)**
   - `CONNECT` (with Will Properties/Topic/Payload, Username, Password), `CONNACK`, `PUBLISH` (QoS 0/1/2, DUP, Retain, Topic Alias), `PUBACK`, `PUBREC`, `PUBREL` (fixed flags `0x02`), `PUBCOMP` (including compact 2-byte / 3-byte optimizations), `SUBSCRIBE` (Subscription Options byte), `SUBACK`, `UNSUBSCRIBE`, `UNSUBACK`, `PINGREQ`, `PINGRESP`, `DISCONNECT`, and `AUTH`.
   - `bmqtt5_frame_next` incrementally detects complete packet boundaries across arbitrarily fragmented TCP byte streams.
4. **Topic Filter Matcher & Session Helpers (`bmqtt5_topic_matches`, `bmqtt5_pid_pool_t`, `bmqtt5_alias_table_t`)**
   - Exact OASIS MQTT v5.0 Section 4.7 `+` and `#` wildcard rules (including `$SYS/...` leading-`$` protection and `$share/{ShareName}/{filter}` shared subscriptions).
   - Compact `1..65535` bitmap + ring-cursor Packet-ID allocator respecting peer `Receive Maximum`, plus a Topic Alias resolution table.

## Dual Distribution

1. **Single-Header-Only**: `single_header/bmqtt5.h` (`#define BMQTT5_HEADER_ONLY` or `#define BMQTT5_IMPLEMENTATION`)
2. **Single Linkable Shared Library**: `build/libbmqtt5.so` + `include/bmqtt5.h`

## Building & Testing

```bash
make          # Builds build/libbmqtt5.so and generates single_header/bmqtt5.h
make test     # Runs test suite against both libbmqtt5.so and single_header/bmqtt5.h
make clean    # Removes build/
```
