/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Clean-room D-STAR 4800 bit/s GMSK soft-output RX demodulator (8 kHz input)
 * and reference polyphase BT=0.5 TX modulator helper.
 */
#ifndef DSTAR_GMSK_H
#define DSTAR_GMSK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "dstar_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void (*onCallStart)(const dstar_header_t *hdr, bool lateEntry, void *ctx);
    void (*onLateHeader)(const dstar_header_t *hdr, void *ctx);
    void (*onMessage)(const char msg[DSTAR_MSG_MAX + 1u], void *ctx);
    void (*onVoiceFrame)(const uint8_t voice[DSTAR_VOICE_BYTES], void *ctx);
    void (*onCallEnd)(void *ctx);
} dstar_gmsk_cb_t;

#define DSTAR_RX_LPF_TAPS 9u

typedef enum {
    DSTAR_RX_SEARCH = 0,
    DSTAR_RX_HEADER,
    DSTAR_RX_LATE_CONFIRM,
    DSTAR_RX_STREAM,
} dstar_rx_state_t;

typedef struct {
    /* Callbacks */
    dstar_gmsk_cb_t cb;
    void *ctx;

    /* Baseband DC / envelope tracker and cubic interpolation history */
    int32_t dcEst;
    int32_t ampEst;
    int16_t lpf[DSTAR_RX_LPF_TAPS]; /* newest input samples, circular */
    uint8_t lpfAt;
    int16_t hist[4];
    uint8_t histFill;

    /* Fractional symbol clock (Q16 sample units, nominal 5/3 = 109227) */
    int32_t  sampPosQ16;
    int32_t  stepQ16;
    int32_t  prevSym;

    /* Bit synchronizer / framing state */
    dstar_rx_state_t state;
    bool     inverted;
    uint32_t sr24;
    uint64_t sr48;
    uint32_t bitsSeen;

    /* Header soft-LLR collector */
    int8_t   hdrLlr[DSTAR_HEADER_BITS];
    uint16_t hdrPos;

    /* DV frame / superframe tracker */
    uint8_t  frameBuf[DSTAR_FRAME_BYTES];
    uint8_t  frameBit;
    uint8_t  sfSeq;
    uint8_t  missedSyncs;
    bool     haveHeader;
    dstar_slow_rx_t slowRx;

    /* Diagnostics */
    uint32_t hdrDecoded;
    uint32_t lateSynced;
    uint32_t voiceFrames;
    uint32_t eotCount;
} dstar_gmsk_rx_t;

void dstar_gmsk_rx_init(dstar_gmsk_rx_t *rx, const dstar_gmsk_cb_t *cb, void *ctx);
void dstar_gmsk_rx_reset(dstar_gmsk_rx_t *rx);
void dstar_gmsk_rx_feed(dstar_gmsk_rx_t *rx, const int16_t *pcm, size_t n);

/* Reference polyphase GMSK BT=0.5 8 kHz modulator (LSB-first packed bytes -> PCM).
 * Identical pulse shape to hrc7000_dm32.cpp gmsk_pulse_bt50 for unit tests. */
size_t dstar_gmsk_mod_bytes(const uint8_t *packedLsb, size_t nbits,
                            bool invert, int16_t *pcmOut, size_t maxSamples);

#ifdef __cplusplus
}
#endif

#endif /* DSTAR_GMSK_H */
