#include "bcrc_internal.h"

/* --- Thread-Safe Lazy Sliced-by-8 Lookup Tables (Lock-Free Idempotent C11 Atomics) --- */

static uint32_t   g_crc32_sb8[8][256];
static uint32_t   g_crc32c_sb8[8][256];
static uint64_t   g_crc64_xz_sb8[8][256];
static uint64_t   g_crc64_ecma_sb8[8][256];
static atomic_int g_bcrc_tables_state = 0; /* 0 = uninit, 1 = building, 2 = ready */

static void bcrc_build_reflected32_sb8(uint32_t tbl[8][256], uint32_t rev_poly) {
    for (uint32_t b = 0; b < 256u; ++b) {
        uint32_t c = b;
        for (int k = 0; k < 8; ++k) {
            c = (c & 1u) ? ((c >> 1) ^ rev_poly) : (c >> 1);
        }
        tbl[0][b] = c;
    }
    for (int s = 1; s < 8; ++s) {
        for (uint32_t b = 0; b < 256u; ++b) {
            uint32_t prev = tbl[s - 1][b];
            tbl[s][b] = (prev >> 8) ^ tbl[0][prev & 0xFFu];
        }
    }
}

static void bcrc_build_reflected64_sb8(uint64_t tbl[8][256], uint64_t rev_poly) {
    for (uint32_t b = 0; b < 256u; ++b) {
        uint64_t c = (uint64_t)b;
        for (int k = 0; k < 8; ++k) {
            c = (c & 1ULL) ? ((c >> 1) ^ rev_poly) : (c >> 1);
        }
        tbl[0][b] = c;
    }
    for (int s = 1; s < 8; ++s) {
        for (uint32_t b = 0; b < 256u; ++b) {
            uint64_t prev = tbl[s - 1][b];
            tbl[s][b] = (prev >> 8) ^ tbl[0][prev & 0xFFULL];
        }
    }
}

static void bcrc_build_normal64_sb8(uint64_t tbl[8][256], uint64_t poly) {
    for (uint32_t b = 0; b < 256u; ++b) {
        uint64_t c = (uint64_t)b << 56;
        for (int k = 0; k < 8; ++k) {
            c = (c & (1ULL << 63)) ? ((c << 1) ^ poly) : (c << 1);
        }
        tbl[0][b] = c;
    }
    for (int s = 1; s < 8; ++s) {
        for (uint32_t b = 0; b < 256u; ++b) {
            uint64_t prev = tbl[s - 1][b];
            tbl[s][b] = (prev << 8) ^ tbl[0][(prev >> 56) & 0xFFULL];
        }
    }
}

static void bcrc_ensure_sb8_tables(void) {
    if (atomic_load_explicit(&g_bcrc_tables_state, memory_order_acquire) == 2) {
        return;
    }
    int expected = 0;
    if (atomic_compare_exchange_strong_explicit(
            &g_bcrc_tables_state, &expected, 1,
            memory_order_acq_rel, memory_order_acquire)) {
        bcrc_build_reflected32_sb8(g_crc32_sb8,    0xEDB88320u);
        bcrc_build_reflected32_sb8(g_crc32c_sb8,   0x82F63B78u);
        bcrc_build_reflected64_sb8(g_crc64_xz_sb8, 0xC96C5795D7870F42ULL);
        bcrc_build_normal64_sb8(g_crc64_ecma_sb8,  0x42F0E1EBA9EA3693ULL);
        atomic_store_explicit(&g_bcrc_tables_state, 2, memory_order_release);
    } else {
        while (atomic_load_explicit(&g_bcrc_tables_state, memory_order_acquire) != 2) {
            /* Spin briefly until initializing thread publishes tables */
        }
    }
}

static uint32_t bcrc_update_sb8_32(uint32_t tbl[8][256],
                                   uint32_t crc,
                                   const void *data,
                                   size_t len) {
    if (!data || len == 0u) {
        return crc;
    }
    const uint8_t *p = (const uint8_t *)data;
    while (len >= 8u) {
        uint32_t lo = crc ^ bcrc_load_le32(p);
        uint32_t hi = bcrc_load_le32(p + 4);
        crc = tbl[7][ lo        & 0xFFu] ^
              tbl[6][(lo >>  8) & 0xFFu] ^
              tbl[5][(lo >> 16) & 0xFFu] ^
              tbl[4][(lo >> 24) & 0xFFu] ^
              tbl[3][ hi        & 0xFFu] ^
              tbl[2][(hi >>  8) & 0xFFu] ^
              tbl[1][(hi >> 16) & 0xFFu] ^
              tbl[0][(hi >> 24) & 0xFFu];
        p   += 8u;
        len -= 8u;
    }
    while (len > 0u) {
        crc = (crc >> 8) ^ tbl[0][(crc ^ *p++) & 0xFFu];
        len--;
    }
    return crc;
}

static uint64_t bcrc_update_sb8_ref64(uint64_t tbl[8][256],
                                      uint64_t crc,
                                      const void *data,
                                      size_t len) {
    if (!data || len == 0u) {
        return crc;
    }
    const uint8_t *p = (const uint8_t *)data;
    while (len >= 8u) {
        uint64_t w = crc ^ bcrc_load_le64(p);
        crc = tbl[7][ w        & 0xFFULL] ^
              tbl[6][(w >>  8) & 0xFFULL] ^
              tbl[5][(w >> 16) & 0xFFULL] ^
              tbl[4][(w >> 24) & 0xFFULL] ^
              tbl[3][(w >> 32) & 0xFFULL] ^
              tbl[2][(w >> 40) & 0xFFULL] ^
              tbl[1][(w >> 48) & 0xFFULL] ^
              tbl[0][(w >> 56) & 0xFFULL];
        p   += 8u;
        len -= 8u;
    }
    while (len > 0u) {
        crc = (crc >> 8) ^ tbl[0][(crc ^ *p++) & 0xFFULL];
        len--;
    }
    return crc;
}

static uint64_t bcrc_update_sb8_norm64(uint64_t tbl[8][256],
                                       uint64_t crc,
                                       const void *data,
                                       size_t len) {
    if (!data || len == 0u) {
        return crc;
    }
    const uint8_t *p = (const uint8_t *)data;
    while (len >= 8u) {
        uint64_t w = crc ^ bcrc_load_be64(p);
        crc = tbl[7][(w >> 56) & 0xFFULL] ^
              tbl[6][(w >> 48) & 0xFFULL] ^
              tbl[5][(w >> 40) & 0xFFULL] ^
              tbl[4][(w >> 32) & 0xFFULL] ^
              tbl[3][(w >> 24) & 0xFFULL] ^
              tbl[2][(w >> 16) & 0xFFULL] ^
              tbl[1][(w >>  8) & 0xFFULL] ^
              tbl[0][ w        & 0xFFULL];
        p   += 8u;
        len -= 8u;
    }
    while (len > 0u) {
        crc = (crc << 8) ^ tbl[0][((crc >> 56) ^ *p++) & 0xFFULL];
        len--;
    }
    return crc;
}

/* --- GF(2) Matrix Squaring for O(log len_b) CRC Combination (zlib-style) --- */

static uint32_t bcrc_gf2_times32(const uint32_t mat[32], uint32_t vec) {
    uint32_t sum = 0u;
    size_t idx = 0u;
    while (vec != 0u) {
        if ((vec & 1u) != 0u) {
            sum ^= mat[idx];
        }
        vec >>= 1;
        idx++;
    }
    return sum;
}

static void bcrc_gf2_square32(uint32_t square[32], const uint32_t mat[32]) {
    for (size_t n = 0; n < 32u; ++n) {
        square[n] = bcrc_gf2_times32(mat, mat[n]);
    }
}

static uint32_t bcrc_combine_ref32(uint32_t rev_poly, uint32_t crc1, uint32_t crc2, uint64_t len2) {
    if (len2 == 0ULL) {
        return crc1;
    }
    uint32_t even[32];
    uint32_t odd[32];

    odd[0] = rev_poly;
    uint32_t row = 1u;
    for (size_t n = 1u; n < 32u; ++n) {
        odd[n] = row;
        row <<= 1;
    }
    bcrc_gf2_square32(even, odd);
    bcrc_gf2_square32(odd, even);

    do {
        bcrc_gf2_square32(even, odd);
        if ((len2 & 1ULL) != 0ULL) {
            crc1 = bcrc_gf2_times32(even, crc1);
        }
        len2 >>= 1;
        if (len2 == 0ULL) {
            break;
        }
        bcrc_gf2_square32(odd, even);
        if ((len2 & 1ULL) != 0ULL) {
            crc1 = bcrc_gf2_times32(odd, crc1);
        }
        len2 >>= 1;
    } while (len2 != 0ULL);

    return crc1 ^ crc2;
}

static uint64_t bcrc_gf2_times64(const uint64_t mat[64], uint64_t vec) {
    uint64_t sum = 0ULL;
    size_t idx = 0u;
    while (vec != 0ULL) {
        if ((vec & 1ULL) != 0ULL) {
            sum ^= mat[idx];
        }
        vec >>= 1;
        idx++;
    }
    return sum;
}

static void bcrc_gf2_square64(uint64_t square[64], const uint64_t mat[64]) {
    for (size_t n = 0; n < 64u; ++n) {
        square[n] = bcrc_gf2_times64(mat, mat[n]);
    }
}

static uint64_t bcrc_combine_ref64(uint64_t rev_poly, uint64_t crc1, uint64_t crc2, uint64_t len2) {
    if (len2 == 0ULL) {
        return crc1;
    }
    uint64_t even[64];
    uint64_t odd[64];

    odd[0] = rev_poly;
    uint64_t row = 1ULL;
    for (size_t n = 1u; n < 64u; ++n) {
        odd[n] = row;
        row <<= 1;
    }
    bcrc_gf2_square64(even, odd);
    bcrc_gf2_square64(odd, even);

    do {
        bcrc_gf2_square64(even, odd);
        if ((len2 & 1ULL) != 0ULL) {
            crc1 = bcrc_gf2_times64(even, crc1);
        }
        len2 >>= 1;
        if (len2 == 0ULL) {
            break;
        }
        bcrc_gf2_square64(odd, even);
        if ((len2 & 1ULL) != 0ULL) {
            crc1 = bcrc_gf2_times64(odd, crc1);
        }
        len2 >>= 1;
    } while (len2 != 0ULL);

    return crc1 ^ crc2;
}

/* --- Public Sliced-by-8 CRC-32 / CRC-32C / CRC-64 APIs --- */

BCRC_API uint32_t bcrc32_init(void) {
    bcrc_ensure_sb8_tables();
    return 0xFFFFFFFFu;
}

BCRC_API uint32_t bcrc32_update(uint32_t state, const void *data, size_t len) {
    bcrc_ensure_sb8_tables();
    return bcrc_update_sb8_32(g_crc32_sb8, state, data, len);
}

BCRC_API uint32_t bcrc32_final(uint32_t state) {
    return state ^ 0xFFFFFFFFu;
}

BCRC_API uint32_t bcrc32(const void *data, size_t len) {
    return bcrc32_final(bcrc32_update(bcrc32_init(), data, len));
}

BCRC_API uint32_t bcrc32_combine(uint32_t crc_a, uint32_t crc_b, uint64_t len_b) {
    return bcrc_combine_ref32(0xEDB88320u, crc_a, crc_b, len_b);
}

BCRC_API uint32_t bcrc32c_init(void) {
    bcrc_ensure_sb8_tables();
    return 0xFFFFFFFFu;
}

BCRC_API uint32_t bcrc32c_update(uint32_t state, const void *data, size_t len) {
    bcrc_ensure_sb8_tables();
    return bcrc_update_sb8_32(g_crc32c_sb8, state, data, len);
}

BCRC_API uint32_t bcrc32c_final(uint32_t state) {
    return state ^ 0xFFFFFFFFu;
}

BCRC_API uint32_t bcrc32c(const void *data, size_t len) {
    return bcrc32c_final(bcrc32c_update(bcrc32c_init(), data, len));
}

BCRC_API uint32_t bcrc32c_combine(uint32_t crc_a, uint32_t crc_b, uint64_t len_b) {
    return bcrc_combine_ref32(0x82F63B78u, crc_a, crc_b, len_b);
}

BCRC_API uint64_t bcrc64_xz_init(void) {
    bcrc_ensure_sb8_tables();
    return 0xFFFFFFFFFFFFFFFFULL;
}

BCRC_API uint64_t bcrc64_xz_update(uint64_t state, const void *data, size_t len) {
    bcrc_ensure_sb8_tables();
    return bcrc_update_sb8_ref64(g_crc64_xz_sb8, state, data, len);
}

BCRC_API uint64_t bcrc64_xz_final(uint64_t state) {
    return state ^ 0xFFFFFFFFFFFFFFFFULL;
}

BCRC_API uint64_t bcrc64_xz(const void *data, size_t len) {
    return bcrc64_xz_final(bcrc64_xz_update(bcrc64_xz_init(), data, len));
}

BCRC_API uint64_t bcrc64_xz_combine(uint64_t crc_a, uint64_t crc_b, uint64_t len_b) {
    return bcrc_combine_ref64(0xC96C5795D7870F42ULL, crc_a, crc_b, len_b);
}

BCRC_API uint64_t bcrc64_ecma_init(void) {
    bcrc_ensure_sb8_tables();
    return 0ULL;
}

BCRC_API uint64_t bcrc64_ecma_update(uint64_t state, const void *data, size_t len) {
    bcrc_ensure_sb8_tables();
    return bcrc_update_sb8_norm64(g_crc64_ecma_sb8, state, data, len);
}

BCRC_API uint64_t bcrc64_ecma_final(uint64_t state) {
    return state;
}

BCRC_API uint64_t bcrc64_ecma(const void *data, size_t len) {
    return bcrc64_ecma_final(bcrc64_ecma_update(bcrc64_ecma_init(), data, len));
}

/* --- Standard Boost.CRC Preset Specifications & Generic Engine (1..64 bits) --- */

BCRC_API bcrc_spec_t bcrc_spec_crc16_arc(void) {
    bcrc_spec_t s = {16u, 0x8005ULL, 0x0000ULL, 0x0000ULL, true, true};
    return s;
}

BCRC_API bcrc_spec_t bcrc_spec_crc16_ccitt_false(void) {
    bcrc_spec_t s = {16u, 0x1021ULL, 0xFFFFULL, 0x0000ULL, false, false};
    return s;
}

BCRC_API bcrc_spec_t bcrc_spec_crc16_xmodem(void) {
    bcrc_spec_t s = {16u, 0x1021ULL, 0x0000ULL, 0x0000ULL, false, false};
    return s;
}

BCRC_API bcrc_spec_t bcrc_spec_crc32_ieee(void) {
    bcrc_spec_t s = {32u, 0x04C11DB7ULL, 0xFFFFFFFFULL, 0xFFFFFFFFULL, true, true};
    return s;
}

BCRC_API bcrc_spec_t bcrc_spec_crc32c(void) {
    bcrc_spec_t s = {32u, 0x1EDC6F41ULL, 0xFFFFFFFFULL, 0xFFFFFFFFULL, true, true};
    return s;
}

BCRC_API bcrc_spec_t bcrc_spec_crc64_xz(void) {
    bcrc_spec_t s = {64u, 0x42F0E1EBA9EA3693ULL, UINT64_MAX, UINT64_MAX, true, true};
    return s;
}

BCRC_API bcrc_spec_t bcrc_spec_crc64_ecma(void) {
    bcrc_spec_t s = {64u, 0x42F0E1EBA9EA3693ULL, 0ULL, 0ULL, false, false};
    return s;
}

BCRC_API bool bcrc_table_init(bcrc_table_t *tbl, bcrc_spec_t spec) {
    if (!tbl || spec.width < 1u || spec.width > 64u) {
        return false;
    }
    uint64_t mask = bcrc_width_mask(spec.width);
    tbl->spec = spec;
    tbl->mask = mask;

    if (spec.refin) {
        uint64_t rev_poly = bcrc_reflect_bits(spec.poly & mask, spec.width);
        for (uint32_t b = 0; b < 256u; ++b) {
            uint64_t c = (uint64_t)b;
            for (int k = 0; k < 8; ++k) {
                c = (c & 1ULL) ? ((c >> 1) ^ rev_poly) : (c >> 1);
            }
            tbl->table[b] = c & mask;
        }
    } else if (spec.width >= 8u) {
        uint8_t top_shift = (uint8_t)(spec.width - 8u);
        uint64_t top_bit  = 1ULL << (spec.width - 1u);
        for (uint32_t b = 0; b < 256u; ++b) {
            uint64_t c = ((uint64_t)b << top_shift) & mask;
            for (int k = 0; k < 8; ++k) {
                c = ((c & top_bit) != 0ULL) ? (((c << 1) ^ spec.poly) & mask) : ((c << 1) & mask);
            }
            tbl->table[b] = c;
        }
    } else {
        /* Sub-byte width (1..7 bits): store shifted-to-byte-MSB table entries */
        uint8_t pad = (uint8_t)(8u - spec.width);
        uint64_t poly8 = (spec.poly & mask) << pad;
        for (uint32_t b = 0; b < 256u; ++b) {
            uint64_t c = (uint64_t)b;
            for (int k = 0; k < 8; ++k) {
                c = ((c & 0x80ULL) != 0ULL) ? (((c << 1) ^ poly8) & 0xFFULL) : ((c << 1) & 0xFFULL);
            }
            tbl->table[b] = (c >> pad) & mask;
        }
    }
    return true;
}

BCRC_API uint64_t bcrc_generic_init(const bcrc_table_t *tbl) {
    if (!tbl) {
        return 0ULL;
    }
    uint64_t init = tbl->spec.init & tbl->mask;
    return tbl->spec.refin ? bcrc_reflect_bits(init, tbl->spec.width) : init;
}

BCRC_API uint64_t bcrc_generic_update(const bcrc_table_t *tbl,
                                      uint64_t state,
                                      const void *data,
                                      size_t len) {
    if (!tbl || !data || len == 0u) {
        return state;
    }
    const uint8_t *p = (const uint8_t *)data;
    uint64_t mask = tbl->mask;

    if (tbl->spec.refin) {
        for (size_t i = 0; i < len; ++i) {
            state = ((state >> 8) ^ tbl->table[(state ^ p[i]) & 0xFFULL]) & mask;
        }
    } else if (tbl->spec.width >= 8u) {
        uint8_t top_shift = (uint8_t)(tbl->spec.width - 8u);
        for (size_t i = 0; i < len; ++i) {
            uint64_t idx = ((state >> top_shift) ^ p[i]) & 0xFFULL;
            state = ((state << 8) ^ tbl->table[idx]) & mask;
        }
    } else {
        uint8_t pad = (uint8_t)(8u - tbl->spec.width);
        for (size_t i = 0; i < len; ++i) {
            uint64_t idx = ((state << pad) ^ p[i]) & 0xFFULL;
            state = tbl->table[idx] & mask;
        }
    }
    return state;
}

BCRC_API uint64_t bcrc_generic_final(const bcrc_table_t *tbl, uint64_t state) {
    if (!tbl) {
        return 0ULL;
    }
    uint64_t out = state & tbl->mask;
    if (tbl->spec.refin != tbl->spec.refout) {
        out = bcrc_reflect_bits(out, tbl->spec.width);
    }
    return (out ^ tbl->spec.xorout) & tbl->mask;
}

BCRC_API uint64_t bcrc_generic_compute(bcrc_spec_t spec, const void *data, size_t len) {
    bcrc_table_t tbl;
    if (!bcrc_table_init(&tbl, spec)) {
        return 0ULL;
    }
    return bcrc_generic_final(&tbl, bcrc_generic_update(&tbl, bcrc_generic_init(&tbl), data, len));
}

/* Reference bit-by-bit boost::crc_basic oracle for arbitrary 1..64-bit CRCs */
BCRC_API uint64_t bcrc_bitwise_compute(bcrc_spec_t spec, const void *data, size_t len) {
    if (spec.width < 1u || spec.width > 64u) {
        return 0ULL;
    }
    uint64_t mask    = bcrc_width_mask(spec.width);
    uint64_t top_bit = 1ULL << (spec.width - 1u);
    uint64_t rem     = spec.init & mask;
    const uint8_t *p = (const uint8_t *)data;

    for (size_t i = 0; i < len; ++i) {
        uint8_t byte = p[i];
        if (spec.refin) {
            byte = (uint8_t)bcrc_reflect_bits(byte, 8u);
        }
        for (int bit = 7; bit >= 0; --bit) {
            bool in_bit  = ((byte >> bit) & 1u) != 0u;
            bool msb_set = (rem & top_bit) != 0ULL;
            rem = (rem << 1) & mask;
            if (in_bit ^ msb_set) {
                rem = (rem ^ spec.poly) & mask;
            }
        }
    }
    if (spec.refout) {
        rem = bcrc_reflect_bits(rem, spec.width);
    }
    return (rem ^ spec.xorout) & mask;
}
