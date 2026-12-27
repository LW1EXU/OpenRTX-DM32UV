/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Clean-room JARL D-STAR STD 7.0 link-layer protocol:
 *  - 41-byte radio header (39 B payload + 2 B CCITT-16 FCS), R=1/2 K=3
 *    convolutional FEC, 24x28 matrix interleaver, PRBS scrambler,
 *    soft-decision Viterbi decoder.
 *  - 21-frame superframe slow-data (sync 0x55 0x2D 0x16, XOR 0x70 0x4F 0x93):
 *    20-char text messages, late-entry header recovery, and D-PRS support.
 *  - Repeater/gateway RPT1/RPT2 column-8 formatting and preamble/EOT builders.
 */
#ifndef DSTAR_PROTO_H
#define DSTAR_PROTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "dstar_fec.h"

#ifdef __cplusplus
extern "C" {
#endif

#define DSTAR_HEADER_BYTES       39u
#define DSTAR_HEADER_WITH_FCS    41u
#define DSTAR_HEADER_BITS        660u
#define DSTAR_HEADER_AIR_BYTES   ((DSTAR_HEADER_BITS + 7u) / 8u) /* 83 B */

#define DSTAR_SLOW_BYTES         3u
#define DSTAR_FRAME_BYTES        (DSTAR_VOICE_BYTES + DSTAR_SLOW_BYTES) /* 12 B */
#define DSTAR_FRAME_BITS         (DSTAR_FRAME_BYTES * 8u)               /* 96 b */
#define DSTAR_SUPERFRAME_LEN     21u
#define DSTAR_MSG_MAX            20u

#define DSTAR_PREAMBLE_BITS      128u  /* 26.7 ms nominal inside open burst */
#define DSTAR_FSYNC_BITS         15u   /* 111011001010000 (0x7650) */
#define DSTAR_OPEN_BITS          (DSTAR_PREAMBLE_BITS + DSTAR_FSYNC_BITS + DSTAR_HEADER_BITS)
#define DSTAR_OPEN_BYTES         ((DSTAR_OPEN_BITS + 7u) / 8u)
#define DSTAR_EOT_BITS           48u
#define DSTAR_EOT_BYTES          6u

#define DSTAR_FLAG_REPEATER      0x40u

typedef struct {
    uint8_t flags[3];
    uint8_t rpt2[8];
    uint8_t rpt1[8];
    uint8_t ur[8];
    uint8_t my1[8];
    uint8_t my2[4];
} dstar_header_t;

typedef struct {
    char    message[DSTAR_MSG_MAX + 1u];
    uint8_t headerRaw[DSTAR_HEADER_WITH_FCS];
    uint8_t seq;
    uint8_t cycle;
} dstar_slow_tx_t;

typedef struct {
    uint8_t slowFirst[DSTAR_SLOW_BYTES];
    bool    haveFirst;
    uint8_t msgBuf[DSTAR_MSG_MAX + 1u];
    uint8_t msgMask;
    uint8_t hdrBuf[DSTAR_HEADER_WITH_FCS];
    uint8_t hdrUsed;
} dstar_slow_rx_t;

extern const uint8_t dstar_data_sync[DSTAR_SLOW_BYTES]; /* 0x55, 0x2D, 0x16 */
extern const uint8_t dstar_eot_pattern[DSTAR_EOT_BYTES];

/* Reflected CRC-16 CCITT (poly 0x8408, init 0xFFFF, xorout 0xFFFF) */
uint16_t dstar_crc16(const uint8_t *data, size_t len);

/* Pack header + 2-byte little-endian FCS into 41 raw bytes */
void dstar_header_pack(const dstar_header_t *hdr, uint8_t raw[DSTAR_HEADER_WITH_FCS]);

/* Encode header -> 660 scrambled/interleaved/convolutional bits (LSB-first packed) */
void dstar_header_encode(const dstar_header_t *hdr, uint8_t air[DSTAR_HEADER_AIR_BYTES]);

/* Soft-decision Viterbi header decoder: llr[i] > 0 favors bit 1, < 0 favors bit 0.
 * Returns true if CRC-16 passes and fills *hdr. */
bool dstar_header_decode_soft(const int8_t llr[DSTAR_HEADER_BITS], dstar_header_t *hdr);

/* Hard-decision convenience wrapper over dstar_header_decode_soft() */
bool dstar_header_decode_hard(const uint8_t air[DSTAR_HEADER_AIR_BYTES], dstar_header_t *hdr);

/* Build complete opening air burst: 128-bit 0x55 preamble + 15-bit 0x7650 + 660-bit header */
void dstar_build_open_burst(const dstar_header_t *hdr, uint8_t out[DSTAR_OPEN_BYTES]);

/* Build 12-byte DV frame (9 B voice + 3 B sync/scrambled slow-data) */
void dstar_dv_frame_encode(uint8_t out[DSTAR_FRAME_BYTES],
                           const uint8_t voice[DSTAR_VOICE_BYTES],
                           const uint8_t slow[DSTAR_SLOW_BYTES],
                           uint8_t seq);

/* Split 12-byte DV frame into voice + descrambled slow-data; returns true if sync frame */
bool dstar_dv_frame_decode(const uint8_t frame[DSTAR_FRAME_BYTES],
                           uint8_t voice[DSTAR_VOICE_BYTES],
                           uint8_t slow[DSTAR_SLOW_BYTES]);

/* Slow-data TX scheduler (alternates 20-char text and repeated header) */
void dstar_slow_tx_init(dstar_slow_tx_t *st, const dstar_header_t *hdr, const char *msg);
void dstar_slow_tx_next(dstar_slow_tx_t *st, uint8_t slow[DSTAR_SLOW_BYTES], uint8_t *seqOut);

/* Slow-data RX reassembler (message + late-entry header recovery) */
void dstar_slow_rx_init(dstar_slow_rx_t *st);
void dstar_slow_rx_sync(dstar_slow_rx_t *st);
void dstar_slow_rx_push(dstar_slow_rx_t *st,
                        uint8_t seq,
                        const uint8_t slow[DSTAR_SLOW_BYTES],
                        bool *gotMsg, char msgOut[DSTAR_MSG_MAX + 1u],
                        bool *gotHdr, dstar_header_t *hdrOut);

/* Callsign / repeater field formatting helpers */
void dstar_pad_field(uint8_t *dst, size_t n, const char *src, const char *fallback);
/* Normalize a typed repeater callsign: whatever the number of spaces before
 * the module letter, the module ends up in column 8. Blank input gives "". */
void dstar_normalize_repeater(char out[9], const char *typed);
void dstar_format_repeater(uint8_t dst[8], const char *configured,
                           const char *fallbackCall, char defaultMod);
bool dstar_is_gateway_cmd(const char *ur);
void dstar_copy_trimmed(char *dst, size_t dstLen, const uint8_t *src, size_t n);

#ifdef __cplusplus
}
#endif

#endif /* DSTAR_PROTO_H */
