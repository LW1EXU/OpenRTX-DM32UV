/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Clean-room fast fixed-point AMBE-2400 MBE vocoder (8 kHz, 160 samples / 20 ms
 * <-> 49 AMBE bits), optimized for CK803S (< 4 ms/frame) and clean hardware
 * interoperability (Icom ID-51 / IC-705 / MMDVM).
 */
#ifndef DSTAR_VOCODER_H
#define DSTAR_VOCODER_H

#include <stdbool.h>
#include <stdint.h>
#include "dstar_fec.h"

#ifdef __cplusplus
extern "C" {
#endif

#define DSTAR_PCM_FRAME  160u
#define DSTAR_MAX_HARM   56u

typedef struct {
    uint8_t  L;
    uint32_t w0;
    uint8_t  voicing[DSTAR_MAX_HARM];
    int16_t  logAmp[DSTAR_MAX_HARM]; /* Q11 log2 amplitude */
} dstar_mbe_params_t;

/* Encoder analysis geometry, in 8 kHz samples */
#define ENC_CENTRE     120    /* analysis centre, before the end of the newest frame */
#define ENC_X_HIST     60     /* ENC_CENTRE + half window - one frame */
#define ENC_LAG_MIN    10     /* half the pitch period */
#define ENC_LAG_MAX    64
#define ENC_CORR_HALF  55     /* correlation over twice this, every other sample */
#define ENC_LP_LEN     (ENC_CENTRE - 7 + 2 * ENC_CORR_HALF + ENC_LAG_MAX + 1)
#define DSTAR_PITCH_CANDS 7

typedef struct {
    uint8_t  n;
    uint16_t period[DSTAR_PITCH_CANDS]; /* 1/64 sample */
    int32_t  cost[DSTAR_PITCH_CANDS];   /* Q15 */
    int32_t  corr[DSTAR_PITCH_CANDS];   /* Q15 */
} dstar_pitch_cand_t;

typedef struct {
    /* Quantizer / dequantizer prediction history */
    int16_t  encLogm[DSTAR_MAX_HARM];
    uint8_t  encL;

    int16_t  decLogm[DSTAR_MAX_HARM];
    uint8_t  decL;

    /* Encoder analysis history */
    int16_t  inHist[ENC_X_HIST];  /* DC-free input before the current frame */
    int16_t  lpHist[ENC_LP_LEN];  /* low-passed input for the pitch search */
    dstar_pitch_cand_t encCand;   /* previous frame's pitch candidates */
    uint16_t prevPeriod4;
    uint8_t  prevVoicingMask;
    uint8_t  silRun;
    uint8_t  encStarted;
    int32_t  peakLevel;           /* log2 power of the call's loudest frames, Q11 */
    int32_t  dcX;
    int32_t  dcY;

    /* Decoder synthesizer state */
    dstar_mbe_params_t prevDec;
    uint32_t phase[DSTAR_MAX_HARM];
    int32_t  noiseTail[DSTAR_PCM_FRAME]; /* Q2 */
    int16_t  decGain;     /* output gain against clipping, Q14 */
    uint32_t noiseRng;
    uint8_t  plcCount;
} dstar_vocoder_t;

void dstar_vocoder_init(dstar_vocoder_t *v);

/* Encode 160 PCM samples (8 kHz, 20 ms) -> 49 AMBE-2400 bits */
void dstar_vocoder_encode(dstar_vocoder_t *v,
                          const int16_t pcm[DSTAR_PCM_FRAME],
                          uint8_t bits[DSTAR_AMBE_BITS]);

/* Decode 49 AMBE-2400 bits (or NULL for smooth PLC) -> 160 PCM samples */
void dstar_vocoder_decode(dstar_vocoder_t *v,
                          const uint8_t bits[DSTAR_AMBE_BITS],
                          int16_t pcm[DSTAR_PCM_FRAME]);

#ifdef __cplusplus
}
#endif

#endif /* DSTAR_VOCODER_H */
