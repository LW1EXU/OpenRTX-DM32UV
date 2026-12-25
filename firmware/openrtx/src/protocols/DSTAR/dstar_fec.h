/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Clean-room D-STAR AMBE-2400 channel FEC (Golay(24,12) + Golay(23,12)),
 * PRNG C1 scrambler, and 72-bit <-> 49-bit air interleaver (JARL STD 7.0).
 */
#ifndef DSTAR_FEC_H
#define DSTAR_FEC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DSTAR_VOICE_BYTES  9u   /* 72 bits on air per 20 ms DV frame */
#define DSTAR_AMBE_BITS    49u  /* 49 protected voice bits per 20 ms */

/* Standard JARL D-STAR AMBE-2400 silence frame (9 bytes) */
extern const uint8_t dstar_silence_frame[DSTAR_VOICE_BYTES];

/* Golay(24,12) and Golay(23,12) primitives */
uint32_t dstar_golay24_encode(uint16_t data12);
uint32_t dstar_golay23_encode(uint16_t data12);
int      dstar_golay24_decode(uint32_t cw24, uint16_t *data12);
int      dstar_golay23_decode(uint32_t cw23, uint16_t *data12);

/* Standard 23-bit PRNG mask derived from decoded c0 (12-bit word) */
uint32_t dstar_prng_c1_mask(uint16_t c0);

/* Encode 49 AMBE-2400 payload bits into 9 on-air D-STAR voice bytes */
void dstar_fec_encode(const uint8_t bits[DSTAR_AMBE_BITS],
                      uint8_t frame[DSTAR_VOICE_BYTES]);

/* Decode 9 on-air D-STAR voice bytes into 49 AMBE-2400 payload bits.
 * Returns true if both Golay blocks decoded cleanly; writes total corrected
 * bit count to *errsOut (if non-NULL), or -1 on uncorrectable failure. */
bool dstar_fec_decode(const uint8_t frame[DSTAR_VOICE_BYTES],
                      uint8_t bits[DSTAR_AMBE_BITS],
                      int *errsOut);

#ifdef __cplusplus
}
#endif

#endif /* DSTAR_FEC_H */
