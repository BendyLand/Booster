#ifndef BCRC_H
#define BCRC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef BCRC_API
#  if defined(BCRC_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BCRC_API static __attribute__((unused))
#    else
#      define BCRC_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BCRC_SHARED_BUILD)
#      define BCRC_API __declspec(dllexport)
#    elif defined(BCRC_SHARED)
#      define BCRC_API __declspec(dllimport)
#    else
#      define BCRC_API
#    endif
#  elif defined(BCRC_SHARED_BUILD) && (defined(__GNUC__) || defined(__clang__))
#    define BCRC_API __attribute__((visibility("default")))
#  else
#    define BCRC_API
#  endif
#endif

/* Parametric Rocksoft CRC model (mirrors boost::crc_optimal / boost::crc_basic) */
typedef struct bcrc_spec_t {
    uint8_t  width;  /* 1..64 */
    uint64_t poly;   /* Normal (unreflected) generator polynomial */
    uint64_t init;   /* Initial register remainder */
    uint64_t xorout; /* Final XOR value */
    bool     refin;  /* Reflect input bytes LSB-first */
    bool     refout; /* Reflect final remainder before xorout */
} bcrc_spec_t;

/* Precomputed 256-entry lookup table for any 1..64-bit Rocksoft CRC specification */
typedef struct bcrc_table_t {
    bcrc_spec_t spec;
    uint64_t    mask;
    uint64_t    table[256];
} bcrc_table_t;

/* --- Sliced-by-8 CRC-32 (IEEE 802.3 / zlib / PKZIP / Ethernet, poly 0x04C11DB7 / rev 0xEDB88320) --- */

BCRC_API uint32_t bcrc32_init(void);
BCRC_API uint32_t bcrc32_update(uint32_t state, const void *data, size_t len);
BCRC_API uint32_t bcrc32_final(uint32_t state);
BCRC_API uint32_t bcrc32(const void *data, size_t len);
/* Concatenate CRC-32(A) and CRC-32(B) in O(log len_b) via GF(2) matrix squaring */
BCRC_API uint32_t bcrc32_combine(uint32_t crc_a, uint32_t crc_b, uint64_t len_b);

/* --- Sliced-by-8 CRC-32C (Castagnoli / iSCSI / ext4 / RocksDB, poly 0x1EDC6F41 / rev 0x82F63B78) --- */

BCRC_API uint32_t bcrc32c_init(void);
BCRC_API uint32_t bcrc32c_update(uint32_t state, const void *data, size_t len);
BCRC_API uint32_t bcrc32c_final(uint32_t state);
BCRC_API uint32_t bcrc32c(const void *data, size_t len);
BCRC_API uint32_t bcrc32c_combine(uint32_t crc_a, uint32_t crc_b, uint64_t len_b);

/* --- Sliced-by-8 CRC-64-XZ (Reflected ECMA-182, poly 0x42F0E1EBA9EA3693 / rev 0xC96C5795D7870F42) --- */

BCRC_API uint64_t bcrc64_xz_init(void);
BCRC_API uint64_t bcrc64_xz_update(uint64_t state, const void *data, size_t len);
BCRC_API uint64_t bcrc64_xz_final(uint64_t state);
BCRC_API uint64_t bcrc64_xz(const void *data, size_t len);
BCRC_API uint64_t bcrc64_xz_combine(uint64_t crc_a, uint64_t crc_b, uint64_t len_b);

/* --- Sliced-by-8 CRC-64-ECMA (Non-reflected ECMA-182, poly 0x42F0E1EBA9EA3693, init 0, xorout 0) --- */

BCRC_API uint64_t bcrc64_ecma_init(void);
BCRC_API uint64_t bcrc64_ecma_update(uint64_t state, const void *data, size_t len);
BCRC_API uint64_t bcrc64_ecma_final(uint64_t state);
BCRC_API uint64_t bcrc64_ecma(const void *data, size_t len);

/* --- Standard Boost.CRC Preset Specifications & Generic Engine (1..64 bits) --- */

BCRC_API bcrc_spec_t bcrc_spec_crc16_arc(void);         /* boost::crc_16_type (check 0xBB3D) */
BCRC_API bcrc_spec_t bcrc_spec_crc16_ccitt_false(void); /* boost::crc_ccitt_false_type (check 0x29B1) */
BCRC_API bcrc_spec_t bcrc_spec_crc16_xmodem(void);      /* boost::crc_xmodem_type (check 0x31C3) */
BCRC_API bcrc_spec_t bcrc_spec_crc32_ieee(void);        /* boost::crc_32_type (check 0xCBF43926) */
BCRC_API bcrc_spec_t bcrc_spec_crc32c(void);            /* Castagnoli (check 0xE3069283) */
BCRC_API bcrc_spec_t bcrc_spec_crc64_xz(void);          /* XZ / Reflected ECMA (check 0x995DC9BBDF1939FA) */
BCRC_API bcrc_spec_t bcrc_spec_crc64_ecma(void);        /* Non-reflected ECMA (check 0x6C40DF5F0B497347) */

BCRC_API bool     bcrc_table_init(bcrc_table_t *tbl, bcrc_spec_t spec);
BCRC_API uint64_t bcrc_generic_init(const bcrc_table_t *tbl);
BCRC_API uint64_t bcrc_generic_update(const bcrc_table_t *tbl, uint64_t state, const void *data, size_t len);
BCRC_API uint64_t bcrc_generic_final(const bcrc_table_t *tbl, uint64_t state);
BCRC_API uint64_t bcrc_generic_compute(bcrc_spec_t spec, const void *data, size_t len);
BCRC_API uint64_t bcrc_bitwise_compute(bcrc_spec_t spec, const void *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* BCRC_H */
