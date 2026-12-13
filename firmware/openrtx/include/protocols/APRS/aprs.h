/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * APRS over FM (Bell 202 AFSK 1200 baud, AX.25 UI frames, fixed-point 8 kHz).
 * Hardware-agnostic protocol and DSP layer usable in Linux unit tests and on
 * the DM-32UV HR_C7000 FM-RAM TX / 8 kHz AF RX path.
 */
#ifndef APRS_H
#define APRS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/gps.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APRS_MAX_FRAME_LEN 256u
#define APRS_SAMPLE_RATE   8000u
#define APRS_RX_HISTORY_MAX 12u
#define APRS_TX_DELAY_MAX_MS 1000u
#define APRS_DEMOD_WIN     7u
#define APRS_DEMOD_SLICERS 6u

typedef struct {
    char src[10];      /* e.g. "LW1EXU-7" */
    char dst[10];      /* e.g. "APORTX"   */
    char path[24];     /* e.g. "WIDE1-1,WIDE2-1" */
    char info[128];    /* APRS info payload */
} aprsPacket_t;

typedef struct {
    char src[10];
    char dst[10];
    char path[24];
    char info[96];
    char comment[64];
    bool hasPos;
    int32_t latMicroDeg;
    int32_t lonMicroDeg;
    long long rxTickMs;
} aprsRxEntry_t;

/* Convert TX Delay in milliseconds (0..500) to HDLC preamble flag count (1200 baud). */
uint16_t aprs_txDelayToFlags(uint16_t delayMs);

/* Parse an uncompressed APRS position payload (!, =, /, @) into microdegrees & comment. */
bool aprs_parsePosition(const char *info, int32_t *latMicroDeg,
                        int32_t *lonMicroDeg, char *commentOut, size_t commentMax);

/* Compute distance (in tenths of km) and bearing (0..359 deg) between two microdegree coords. */
void aprs_calcDistBearing(int32_t lat1, int32_t lon1,
                          int32_t lat2, int32_t lon2,
                          uint32_t *distTenthKm, uint16_t *bearingDeg);

/* Convert bearing (0..359 deg) to 1-2 char compass string ("N", "NE", ...). */
const char *aprs_bearingToCompass(uint16_t bearingDeg);

/* Convert microdegree latitude/longitude into a 6-char Maidenhead locator (e.g. "GF05tj"). */
void aprs_latLonToMaidenhead(int32_t latMicroDeg, int32_t lonMicroDeg, char out[7]);

/* Thread-safe Last Heard RX history ring (newest at index 0). */
void aprs_rxLogPush(const aprsPacket_t *pkt, long long nowMs);
size_t aprs_rxLogCount(void);
bool aprs_rxLogGet(size_t idx, aprsRxEntry_t *out);
void aprs_rxLogClear(void);

typedef void (*aprsPcmSink_t)(const int16_t *samples, size_t nsamples, void *ctx);

/* Format an APRS position or status payload from GPS data.
 * Uses uncompressed APRS position (!DDMM.MMN/DDDMM.MMW[comment) when fix is valid,
 * or status frame (>comment) when no GPS fix is available. */
size_t aprs_formatBeaconInfo(char *out, size_t maxLen, const gps_t *gps,
                             const char *comment);

/* Build a raw AX.25 UI frame (address header + 0x03 + 0xF0 + info + FCS CRC-16).
 * Returns total byte length including 2-byte FCS, or 0 on error. */
size_t aprs_buildAx25Ui(uint8_t *out, size_t maxLen, const char *srcCall,
                        uint8_t srcSsid, const char *dstCall, uint8_t dstSsid,
                        const char *pathCall, uint8_t pathSsid,
                        const char *info);

/* Parse and validate CRC-16 of a raw AX.25 UI frame (including 2-byte FCS).
 * Returns true if CRC matches and UI fields were extracted into pkt. */
bool aprs_parseAx25Ui(const uint8_t *frame, size_t len, aprsPacket_t *pkt);

/* Encode preamble flags + bit-stuffed AX.25 frame + tail flags into a packed
 * LSB-first NRZI tone-state bit stream (0 = 1200 Hz Mark, 1 = 2200 Hz Space)
 * for direct hardware DDS AFSK keying. Returns number of bits written. */
size_t aprs_encodeNrziBits(const uint8_t *ax25Frame, size_t frameLen,
                           uint16_t preambleFlags, uint16_t tailFlags,
                           uint8_t *bitsOut, size_t maxBits);

/* Modulate an AX.25 frame (with FCS) into 8 kHz Bell 202 AFSK 1200 baud PCM
 * (HDLC flags, bit stuffing, NRZI, 1200/2200 Hz phase-continuous tones).
 * Streams chunks to sink callback. Returns total samples emitted. */
size_t aprs_modulateBell202(const uint8_t *ax25Frame, size_t frameLen,
                            uint16_t preambleFlags, uint16_t tailFlags,
                            aprsPcmSink_t sink, void *ctx);

/* Same, with the peak amplitude of each tone (1200 Hz mark, 2200 Hz space) in
 * PCM counts (max 32767). With direct FM (no radio pre-emphasis), a space peak
 * 5.3 dB above the mark reproduces the standard 6 dB/octave pre-emphasis, so a
 * receiver with de-emphasis hears both tones at the same level. */
size_t aprs_modulateBell202Ex(const uint8_t *ax25Frame, size_t frameLen,
                              uint16_t preambleFlags, uint16_t tailFlags,
                              int16_t markPeak, int16_t spacePeak,
                              aprsPcmSink_t sink, void *ctx);

/* Streaming Bell 202 1200 baud multi-slicer quadrature I/Q demodulator (8 kHz). */
typedef void (*aprsPacketCb_t)(const aprsPacket_t *pkt, void *ctx);

typedef struct {
    uint32_t phase;
    uint8_t prevLevel;
    uint8_t lastTone;
    uint8_t onesCount;
    bool inFrame;
    uint16_t bitCount;
    uint8_t buf[APRS_MAX_FRAME_LEN + 2u];
} aprsSlicer_t;

typedef struct {
    int32_t dcEst;
    uint8_t markIdx;
    uint8_t spaceIdx;
    uint8_t winPos;
    int16_t win[4][APRS_DEMOD_WIN];
    int32_t acc[4];
    aprsSlicer_t slicers[APRS_DEMOD_SLICERS];
    uint32_t sampleCount;
    uint32_t lastDupSample;
    uint16_t lastDupFcs;
    uint32_t flagCount;
    uint32_t crcErrors;
    uint32_t decodedCount;
    aprsPacketCb_t cb;
    void *ctx;
} aprsDemod_t;

void aprs_demodInit(aprsDemod_t *d, aprsPacketCb_t cb, void *ctx);
void aprs_demodFeed(aprsDemod_t *d, const int16_t *samples, size_t nsamples);

/* Lightweight RX diagnostics for UI status feedback */
void aprs_rxStatsUpdate(uint32_t halves, uint32_t flags, uint32_t crcErrors,
                        uint16_t afLevel);
void aprs_rxStatsGet(uint32_t *halves, uint32_t *flags, uint32_t *crcErrors,
                     uint16_t *afLevel);

#ifdef __cplusplus
}
#endif

#endif /* APRS_H */
