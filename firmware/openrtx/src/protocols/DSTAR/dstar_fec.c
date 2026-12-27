/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Clean-room D-STAR AMBE-2400 channel FEC:
 *  - Extended Golay(24,12) and Golay(23,12) with generator polynomial
 *    g(x) = x^11 + x^9 + x^7 + x^6 + x^5 + x + 1 (0xAE3 / 0xC75 reversed),
 *    using the exact standard AMBE Golay parity matrix (0xC75).
 *  - O(1) syndrome table (2048 entries, 4 KB RAM/BSS built once) for fast
 *    <= 3-bit error correction on CK803S.
 *  - Standard AMBE-2400 PRNG mask on c1 and 4-row 72-bit air interleaver.
 */
#include "dstar_fec.h"
#include <string.h>

/* Standard D-STAR AMBE-2400 silence frame */
const uint8_t dstar_silence_frame[DSTAR_VOICE_BYTES] = {
    0x9Eu, 0x8Du, 0x32u, 0x88u, 0x26u, 0x1Au, 0x3Fu, 0x61u, 0xE8u
};

/* Standard AMBE Golay(23,12) parity matrix rows (MSB-first 11-bit parity per
 * data bit d11..d0, corresponding to generator 0xC75 = x^11+x^10+x^6+x^5+x^4+x^2+1). */
static const uint16_t golay23_parity[12] = {
    0x63Au, /* d11 */
    0x31Du, /* d10 */
    0x7B4u, /* d9  */
    0x3DAu, /* d8  */
    0x1EDu, /* d7  */
    0x6CCu, /* d6  */
    0x366u, /* d5  */
    0x1B3u, /* d4  */
    0x6E3u, /* d3  */
    0x54Bu, /* d2  */
    0x49Fu, /* d1  */
    0x475u, /* d0  */
};

/* Standard AMBE-2400 72-bit air interleaving positions (MSB-first 0..71).
 * 4 words: c0 (24b), c1 (23b), c2 (11b), c3 (14b) = 72 bits total. */
static const uint8_t wire_pos[4][24] = {
    {  0,  6, 12, 18, 24, 30, 36, 42, 48, 54, 60, 66,
       1,  7, 13, 19, 25, 31, 37, 43, 49, 55, 61, 67 },
    {  2,  8, 14, 20, 26, 32, 38, 44, 50, 56, 62, 68,
       3,  9, 15, 21, 27, 33, 39, 45, 51, 57, 63,  0 },
    { 69,  4, 10, 16, 22, 28, 34, 40, 46, 52, 58,  0,
       0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0 },
    { 64, 70,  5, 11, 17, 23, 29, 35, 41, 47, 53, 59,
      65, 71,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0 },
};

static const uint8_t raw_bits_len[4]  = { 12u, 12u, 11u, 14u };
static const uint8_t wire_bits_len[4] = { 24u, 23u, 11u, 14u };

/* O(1) Golay(23,12) syndrome -> 12-bit data error mask + weight in upper nibble */
static uint16_t syn_table[2048];
static bool syn_ready = false;

static uint16_t parity11(uint16_t data12)
{
    uint16_t p = 0u;
    for (unsigned i = 0; i < 12u; ++i) {
        if ((data12 >> (11u - i)) & 1u)
            p ^= golay23_parity[i];
    }
    return p;
}

static uint8_t parity1(uint32_t x)
{
    x ^= x >> 16;
    x ^= x >> 8;
    x ^= x >> 4;
    x ^= x >> 2;
    x ^= x >> 1;
    return (uint8_t)(x & 1u);
}

static uint16_t syndrome23(uint32_t cw23)
{
    uint16_t data = (uint16_t)((cw23 >> 11) & 0xFFFu);
    uint16_t rxp  = (uint16_t)(cw23 & 0x7FFu);
    return (uint16_t)(parity11(data) ^ rxp);
}

static void init_syndrome_table(void)
{
    if (syn_ready)
        return;

    /* 0xFFFF marks unpopulated (never happens for perfect Golay(23,12)!) */
    memset(syn_table, 0xFF, sizeof(syn_table));
    syn_table[0] = 0u; /* 0 errors */

    /* Helper: pack (weight << 12) | data_err_mask into syn_table[syn] */
    /* 1-bit errors across 23 bit positions (0..22, where 11..22 are data bits) */
    for (unsigned i = 0; i < 23u; ++i) {
        uint32_t e = 1u << i;
        uint16_t s = syndrome23(e);
        syn_table[s] = (uint16_t)((1u << 12) | ((e >> 11) & 0xFFFu));
    }
    /* 2-bit errors */
    for (unsigned i = 0; i < 23u; ++i) {
        for (unsigned j = i + 1u; j < 23u; ++j) {
            uint32_t e = (1u << i) | (1u << j);
            uint16_t s = syndrome23(e);
            syn_table[s] = (uint16_t)((2u << 12) | ((e >> 11) & 0xFFFu));
        }
    }
    /* 3-bit errors (1 + 23 + 253 + 1771 = 2048 = exact perfect sphere packing!) */
    for (unsigned i = 0; i < 23u; ++i) {
        for (unsigned j = i + 1u; j < 23u; ++j) {
            for (unsigned k = j + 1u; k < 23u; ++k) {
                uint32_t e = (1u << i) | (1u << j) | (1u << k);
                uint16_t s = syndrome23(e);
                syn_table[s] = (uint16_t)((3u << 12) | ((e >> 11) & 0xFFFu));
            }
        }
    }
    syn_ready = true;
}

uint32_t dstar_golay23_encode(uint16_t data12)
{
    data12 &= 0xFFFu;
    return ((uint32_t)data12 << 11) | (uint32_t)parity11(data12);
}

uint32_t dstar_golay24_encode(uint16_t data12)
{
    uint32_t cw23 = dstar_golay23_encode(data12);
    /* Overall even parity bit placed at LSB (bit 0) */
    return (cw23 << 1) | (uint32_t)parity1(cw23);
}

int dstar_golay23_decode(uint32_t cw23, uint16_t *data12)
{
    init_syndrome_table();
    cw23 &= 0x7FFFFFu;
    uint16_t entry = syn_table[syndrome23(cw23)];
    uint16_t errData = (uint16_t)(entry & 0xFFFu);
    int weight = (int)(entry >> 12);
    *data12 = (uint16_t)(((cw23 >> 11) ^ errData) & 0xFFFu);
    return weight;
}

int dstar_golay24_decode(uint32_t cw24, uint16_t *data12)
{
    init_syndrome_table();
    cw24 &= 0xFFFFFFu;
    uint32_t cw23 = cw24 >> 1;
    uint8_t pbit = (uint8_t)(cw24 & 1u);
    uint8_t odd  = parity1(cw23) ^ pbit;

    uint16_t entry = syn_table[syndrome23(cw23)];
    int w23 = (int)(entry >> 12);
    uint16_t errData = (uint16_t)(entry & 0xFFFu);

    /* Extended Golay(24,12):
     *  - If w23 == 3 and overall parity is even (odd == 0), there are >= 4 bit
     *    errors (uncorrectable).
     *  - If w23 < 3 and parity mismatch differs from (w23 & 1), the error was
     *    in the overall parity bit itself (+1 error). */
    if (w23 == 3 && !odd)
        return -1;

    int totalErrs = w23;
    if ((w23 & 1) != (int)odd) {
        totalErrs = w23 + 1;
        if (totalErrs > 3)
            return -1;
    }

    *data12 = (uint16_t)(((cw23 >> 11) ^ errData) & 0xFFFu);
    return totalErrs;
}

/* The first n bits of the mask, MSB first */
static uint32_t prng_mask(uint16_t c0, unsigned n)
{
    /* Standard AMBE-2400 linear congruential PRNG seeded by c0 << 4 */
    uint32_t p = (uint32_t)(c0 & 0xFFFu) << 4;
    uint32_t mask = 0u;
    for (unsigned i = 0; i < n; ++i) {
        p = (173u * p + 13849u) & 0xFFFFu;
        mask = (mask << 1) | ((p >> 15) & 1u);
    }
    return mask;
}

uint32_t dstar_prng_c1_mask(uint16_t c0)
{
    return prng_mask(c0, 23u);
}

void dstar_fec_encode(const uint8_t bits[DSTAR_AMBE_BITS],
                      uint8_t frame[DSTAR_VOICE_BYTES])
{
    uint32_t words[4] = { 0u, 0u, 0u, 0u };
    unsigned idx = 0u;
    memset(frame, 0, DSTAR_VOICE_BYTES);

    for (unsigned w = 0; w < 4u; ++w) {
        for (unsigned b = 0; b < raw_bits_len[w]; ++b) {
            words[w] = (words[w] << 1) | (uint32_t)(bits[idx++] & 1u);
        }
    }

    uint16_t c0 = (uint16_t)words[0];
    uint16_t c1 = (uint16_t)words[1];
    words[0] = dstar_golay24_encode(c0);
    words[1] = dstar_golay23_encode(c1) ^ dstar_prng_c1_mask(c0);

    /* The first bit of c2 (bits[24]) carries no voice data: it is the overall
     * parity of c1, a Golay(24,12) word like c0, under the 24th mask bit.
     * MMDVM modems count it in the BER, up to 1 in 48 if it is left at 0. */
    uint32_t par = (dstar_golay24_encode(c1) ^ prng_mask(c0, 24u)) & 1u;
    words[2] = (words[2] & 0x3FFu) | (par << 10);

    for (unsigned w = 0; w < 4u; ++w) {
        unsigned n = wire_bits_len[w];
        for (unsigned b = 0; b < n; ++b) {
            unsigned pos = wire_pos[w][b];
            unsigned bit = (words[w] >> (n - 1u - b)) & 1u;
            if (bit)
                frame[pos >> 3] |= (uint8_t)(1u << (7u - (pos & 7u)));
        }
    }
}

bool dstar_fec_decode(const uint8_t frame[DSTAR_VOICE_BYTES],
                      uint8_t bits[DSTAR_AMBE_BITS],
                      int *errsOut)
{
    uint32_t words[4] = { 0u, 0u, 0u, 0u };
    for (unsigned w = 0; w < 4u; ++w) {
        unsigned n = wire_bits_len[w];
        for (unsigned b = 0; b < n; ++b) {
            unsigned pos = wire_pos[w][b];
            unsigned bit = (frame[pos >> 3] >> (7u - (pos & 7u))) & 1u;
            words[w] = (words[w] << 1) | bit;
        }
    }

    if (errsOut != NULL)
        *errsOut = -1;

    uint16_t c0 = 0u, c1 = 0u;
    int e0 = dstar_golay24_decode(words[0], &c0);
    if (e0 < 0)
        return false;

    int e1 = dstar_golay23_decode(words[1] ^ dstar_prng_c1_mask(c0), &c1);
    if (e1 < 0)
        return false;

    if (errsOut != NULL)
        *errsOut = e0 + e1;

    words[0] = c0;
    words[1] = c1;

    unsigned idx = 0u;
    for (unsigned w = 0; w < 4u; ++w) {
        unsigned n = raw_bits_len[w];
        for (unsigned b = 0; b < n; ++b) {
            bits[idx++] = (uint8_t)((words[w] >> (n - 1u - b)) & 1u);
        }
    }
    return true;
}
