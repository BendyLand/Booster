# Boost.CRC in Pure C11 (`bcrc`)

A self-contained ISO C11 port of **Boost.CRC** featuring hardware-independent **Sliced-by-8** table engines, O(log N) GF(2) CRC combination, and a parametric Rocksoft CRC engine for arbitrary 1..64-bit polynomials.

## Features

- **Sliced-by-8 Fast Engines**: Alignment-safe, endian-independent `8 x 256` lookup-table engines for **CRC-32** (IEEE 802.3 / zlib `0xEDB88320`), **CRC-32C** (Castagnoli `0x82F63B78`), **CRC-64-XZ** (Reflected ECMA-182 `0xC96C5795D7870F42`), and **CRC-64-ECMA** (Non-reflected ECMA-182 `0x42F0E1EBA9EA3693`).
- **O(log N) CRC Combination**: `bcrc32_combine`, `bcrc32c_combine`, and `bcrc64_xz_combine` via GF(2) matrix squaring.
- **Parametric Rocksoft Engine (`1..64` bits)**: Mirrors `boost::crc_optimal` and `boost::crc_basic` (`bcrc_spec_t`, `bcrc_table_t`, `bcrc_generic_*`, `bcrc_bitwise_compute`) with standard presets (`CRC-16/ARC`, `CRC-16/CCITT-FALSE`, `CRC-16/XMODEM`, etc.).

## Building & Testing

```bash
make          # Builds build/libbcrc.so and generates single_header/bcrc.h
make test     # Runs test suite against both shared library and single-header
```
