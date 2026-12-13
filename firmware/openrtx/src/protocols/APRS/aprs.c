/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * APRS over FM (Bell 202 AFSK 1200 baud, AX.25 UI frames, fixed-point 8 kHz).
 */
#include "protocols/APRS/aprs.h"
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 64-entry sine lookup table scaled to +/-16000 (headroom for HR_C7000 FM-RAM) */
static const int16_t sinLut64[64] = {
        0,  1568,  3121,  4644,  6123,  7543,  8889, 10150,
    11314, 12369, 13304, 14111, 14782, 15311, 15692, 15923,
    16000, 15923, 15692, 15311, 14782, 14111, 13304, 12369,
    11314, 10150,  8889,  7543,  6123,  4644,  3121,  1568,
        0, -1568, -3121, -4644, -6123, -7543, -8889,-10150,
   -11314,-12369,-13304,-14111,-14782,-15311,-15692,-15923,
   -16000,-15923,-15692,-15311,-14782,-14111,-13304,-12369,
   -11314,-10150, -8889, -7543, -6123, -4644, -3121, -1568,
};

/* Phase steps in 32-bit full-circle units for 8000 Hz sample rate:
 *   1200 Hz (Mark)  = (1200 / 8000) * 2^32 = 644245094
 *   2200 Hz (Space) = (2200 / 8000) * 2^32 = 1181116006 */
#define PHASE_STEP_1200 644245094u
#define PHASE_STEP_2200 1181116006u
/* 1200 baud @ 8000 Hz = 20/3 samples per bit -> Q16 bit phase step = 65536 * 3 / 20 */
#define BIT_PHASE_STEP_Q16 9830u

static uint16_t ax25Crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFFu;
    for (size_t i = 0; i < len; ++i) {
        uint8_t b = data[i];
        for (int bit = 0; bit < 8; ++bit) {
            uint16_t x = (uint16_t)((crc ^ b) & 1u);
            crc >>= 1;
            if (x)
                crc ^= 0x8408u; /* reversed CCITT polynomial 0x1021 */
            b >>= 1;
        }
    }
    return (uint16_t)(crc ^ 0xFFFFu);
}

static void encodeAx25Addr(uint8_t dst[7], const char *call, uint8_t ssid,
                           bool isLast)
{
    size_t i = 0;
    for (; i < 6u && call != NULL && call[i] != '\0' && call[i] != '-'; ++i) {
        char c = call[i];
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 'a' + 'A');
        dst[i] = (uint8_t)((uint8_t)c << 1);
    }
    for (; i < 6u; ++i)
        dst[i] = (uint8_t)(' ' << 1);

    dst[6] = (uint8_t)(0x60u | ((ssid & 0x0Fu) << 1) | (isLast ? 1u : 0u));
}

static void decodeAx25Addr(char out[10], const uint8_t src[7])
{
    size_t len = 0;
    for (size_t i = 0; i < 6u; ++i) {
        char c = (char)(src[i] >> 1);
        if (c != ' ' && c >= 0x20 && c <= 0x7E)
            out[len++] = c;
    }
    uint8_t ssid = (uint8_t)((src[6] >> 1) & 0x0Fu);
    if (ssid != 0u)
        snprintf(out + len, 10u - len, "-%u", (unsigned)ssid);
    else
        out[len] = '\0';
}

size_t aprs_formatBeaconInfo(char *out, size_t maxLen, const gps_t *gps,
                             const char *comment)
{
    if (out == NULL || maxLen < 16u)
        return 0;

    const char *cmt = (comment != NULL && comment[0] != '\0') ? comment
                                                              : "OpenRTX DM-32UV";
    if (gps != NULL && gps->fix_quality > 0 && gps->fix_quality != 6) {
        /* latitude / longitude in OpenRTX gps_t are degrees * 1,000,000 */
        int32_t lat = gps->latitude;
        int32_t lon = gps->longitude;
        char ns = (lat < 0) ? 'S' : 'N';
        char ew = (lon < 0) ? 'W' : 'E';
        if (lat < 0)
            lat = -lat;
        if (lon < 0)
            lon = -lon;

        uint32_t latDeg = (uint32_t)(lat / 1000000);
        uint32_t latMin100 = (uint32_t)(((int64_t)(lat % 1000000) * 6000) / 1000000);
        uint32_t lonDeg = (uint32_t)(lon / 1000000);
        uint32_t lonMin100 = (uint32_t)(((int64_t)(lon % 1000000) * 6000) / 1000000);

        /* Symbol table '/' + symbol '[' (human/handheld) */
        int n = snprintf(out, maxLen, "!%02u%02u.%02u%c/%03u%02u.%02u%c[%s",
                         (unsigned)latDeg, (unsigned)(latMin100 / 100u),
                         (unsigned)(latMin100 % 100u), ns,
                         (unsigned)lonDeg, (unsigned)(lonMin100 / 100u),
                         (unsigned)(lonMin100 % 100u), ew, cmt);
        return (n > 0) ? (size_t)n : 0u;
    }

    int n = snprintf(out, maxLen, ">%s", cmt);
    return (n > 0) ? (size_t)n : 0u;
}

size_t aprs_buildAx25Ui(uint8_t *out, size_t maxLen, const char *srcCall,
                        uint8_t srcSsid, const char *dstCall, uint8_t dstSsid,
                        const char *pathCall, uint8_t pathSsid,
                        const char *info)
{
    if (out == NULL || srcCall == NULL || dstCall == NULL || info == NULL)
        return 0;

    bool hasPath = (pathCall != NULL && pathCall[0] != '\0');
    size_t infoLen = strlen(info);
    size_t hdrLen = hasPath ? 21u : 14u;
    size_t total = hdrLen + 2u + infoLen + 2u;
    if (total > maxLen || total > APRS_MAX_FRAME_LEN)
        return 0;

    size_t pos = 0;
    encodeAx25Addr(out + pos, dstCall, dstSsid, false);
    pos += 7u;
    encodeAx25Addr(out + pos, srcCall, srcSsid, !hasPath);
    pos += 7u;
    if (hasPath) {
        encodeAx25Addr(out + pos, pathCall, pathSsid, true);
        pos += 7u;
    }

    out[pos++] = 0x03u; /* UI frame control */
    out[pos++] = 0xF0u; /* No Layer 3 PID */
    memcpy(out + pos, info, infoLen);
    pos += infoLen;

    uint16_t fcs = ax25Crc16(out, pos);
    out[pos++] = (uint8_t)(fcs & 0xFFu);
    out[pos++] = (uint8_t)(fcs >> 8);
    return pos;
}

bool aprs_parseAx25Ui(const uint8_t *frame, size_t len, aprsPacket_t *pkt)
{
    if (frame == NULL || pkt == NULL || len < 18u)
        return false;

    uint16_t rxFcs = (uint16_t)frame[len - 2u] | ((uint16_t)frame[len - 1u] << 8);
    uint16_t calcFcs = ax25Crc16(frame, len - 2u);
    if (rxFcs != calcFcs)
        return false;

    /* Walk address field (7-byte chunks until bit 0 == 1) */
    size_t pos = 0;
    size_t addrCount = 0;
    while ((pos + 7u) <= (len - 2u) && addrCount < 10u) {
        bool last = (frame[pos + 6u] & 1u) != 0u;
        pos += 7u;
        addrCount++;
        if (last)
            break;
    }
    if (addrCount < 2u || (pos + 2u) > (len - 2u))
        return false;

    /* Must be UI frame (0x03) with PID 0xF0 */
    if (frame[pos] != 0x03u || frame[pos + 1u] != 0xF0u)
        return false;

    memset(pkt, 0, sizeof(*pkt));
    decodeAx25Addr(pkt->dst, frame);
    decodeAx25Addr(pkt->src, frame + 7u);

    /* Extract digipeater path (addresses 2..addrCount-1) */
    size_t pLen = 0u;
    for (size_t a = 2u; a < addrCount; ++a) {
        char hop[10];
        decodeAx25Addr(hop, frame + a * 7u);
        if (hop[0] == '\0')
            continue;
        int w = snprintf(pkt->path + pLen, sizeof(pkt->path) - pLen, "%s%s",
                         (pLen > 0u) ? "," : "", hop);
        if (w > 0 && (pLen + (size_t)w) < sizeof(pkt->path))
            pLen += (size_t)w;
    }

    size_t infoStart = pos + 2u;
    size_t infoLen = (len - 2u) - infoStart;
    if (infoLen >= sizeof(pkt->info))
        infoLen = sizeof(pkt->info) - 1u;
    memcpy(pkt->info, frame + infoStart, infoLen);
    pkt->info[infoLen] = '\0';
    return true;
}

typedef struct {
    uint32_t oscPhase;
    uint32_t bitAccum;
    uint8_t toneState; /* 0 = 1200 Hz, 1 = 2200 Hz */
    uint8_t onesRun;
    int32_t ampQ14[2]; /* per-tone amplitude, Q14 of the +/-16000 LUT */
    int16_t chunk[128];
    size_t chunkIdx;
    size_t totalSamples;
    aprsPcmSink_t sink;
    void *ctx;
} modState_t;

static void modFlush(modState_t *m)
{
    if (m->chunkIdx > 0u && m->sink != NULL) {
        m->sink(m->chunk, m->chunkIdx, m->ctx);
        m->chunkIdx = 0u;
    }
}

static void modEmitBit(modState_t *m, uint8_t bit, bool stuff)
{
    if (bit == 0u) {
        m->toneState ^= 1u; /* NRZI: 0 toggles frequency, 1 holds */
        m->onesRun = 0u;
    } else if (stuff) {
        m->onesRun++;
    } else {
        m->onesRun = 0u;
    }

    uint32_t step = m->toneState ? PHASE_STEP_2200 : PHASE_STEP_1200;
    /* Emit samples until 1 bit period (20/3 samples = 6.6667 samples) elapses */
    m->bitAccum += 65536u;
    while (m->bitAccum >= BIT_PHASE_STEP_Q16) {
        m->bitAccum -= BIT_PHASE_STEP_Q16;
        /* 64-entry LUT with linear interpolation (spurs < -70 dBc) */
        uint32_t idx = m->oscPhase >> 26;
        int32_t frac = (int32_t)((m->oscPhase >> 10) & 0xFFFFu);
        int32_t a = sinLut64[idx];
        int32_t b = sinLut64[(idx + 1u) & 63u];
        int32_t v = a + (((b - a) * frac) >> 16);
        m->chunk[m->chunkIdx++] = (int16_t)((v * m->ampQ14[m->toneState]) >> 14);
        m->oscPhase += step;
        m->totalSamples++;
        if (m->chunkIdx >= (sizeof(m->chunk) / sizeof(m->chunk[0])))
            modFlush(m);
    }

    if (stuff && m->onesRun == 5u) {
        /* Insert stuffed 0 bit */
        m->onesRun = 0u;
        modEmitBit(m, 0u, false);
    }
}

static void modEmitByte(modState_t *m, uint8_t b, bool stuff)
{
    for (int i = 0; i < 8; ++i)
        modEmitBit(m, (uint8_t)((b >> i) & 1u), stuff);
}

static void nrziEmitBit(uint8_t *bitsOut, size_t maxBits, size_t *bitCount,
                        uint8_t *toneState, uint8_t *onesRun, uint8_t bit,
                        bool stuff)
{
    if (*bitCount >= maxBits)
        return;

    if (bit == 0u) {
        *toneState ^= 1u; /* NRZI: 0 toggles tone, 1 holds */
        *onesRun = 0u;
    } else if (stuff) {
        (*onesRun)++;
    } else {
        *onesRun = 0u;
    }

    size_t idx = (*bitCount)++;
    if (*toneState)
        bitsOut[idx >> 3] |= (uint8_t)(1u << (idx & 7u));
    else
        bitsOut[idx >> 3] &= (uint8_t)~(1u << (idx & 7u));

    if (stuff && (*onesRun == 5u)) {
        *onesRun = 0u;
        nrziEmitBit(bitsOut, maxBits, bitCount, toneState, onesRun, 0u, false);
    }
}

static void nrziEmitByte(uint8_t *bitsOut, size_t maxBits, size_t *bitCount,
                         uint8_t *toneState, uint8_t *onesRun, uint8_t b,
                         bool stuff)
{
    for (int i = 0; i < 8; ++i)
        nrziEmitBit(bitsOut, maxBits, bitCount, toneState, onesRun,
                    (uint8_t)((b >> i) & 1u), stuff);
}

size_t aprs_encodeNrziBits(const uint8_t *ax25Frame, size_t frameLen,
                           uint16_t preambleFlags, uint16_t tailFlags,
                           uint8_t *bitsOut, size_t maxBits)
{
    if (ax25Frame == NULL || frameLen == 0u || bitsOut == NULL || maxBits == 0u)
        return 0u;

    memset(bitsOut, 0, (maxBits + 7u) / 8u);
    size_t bitCount = 0u;
    uint8_t toneState = 0u;
    uint8_t onesRun = 0u;

    for (uint16_t i = 0; i < preambleFlags; ++i)
        nrziEmitByte(bitsOut, maxBits, &bitCount, &toneState, &onesRun, 0x7Eu, false);
    for (size_t i = 0; i < frameLen; ++i)
        nrziEmitByte(bitsOut, maxBits, &bitCount, &toneState, &onesRun, ax25Frame[i], true);
    for (uint16_t i = 0; i < tailFlags; ++i)
        nrziEmitByte(bitsOut, maxBits, &bitCount, &toneState, &onesRun, 0x7Eu, false);

    return bitCount;
}

size_t aprs_modulateBell202(const uint8_t *ax25Frame, size_t frameLen,
                            uint16_t preambleFlags, uint16_t tailFlags,
                            aprsPcmSink_t sink, void *ctx)
{
    return aprs_modulateBell202Ex(ax25Frame, frameLen, preambleFlags, tailFlags,
                                  16000, 16000, sink, ctx);
}

size_t aprs_modulateBell202Ex(const uint8_t *ax25Frame, size_t frameLen,
                              uint16_t preambleFlags, uint16_t tailFlags,
                              int16_t markPeak, int16_t spacePeak,
                              aprsPcmSink_t sink, void *ctx)
{
    if (ax25Frame == NULL || frameLen == 0u || sink == NULL)
        return 0;

    modState_t m;
    memset(&m, 0, sizeof(m));
    m.sink = sink;
    m.ctx = ctx;
    m.ampQ14[0] = (int32_t)(((int32_t)markPeak * 16384 + 8000) / 16000);
    m.ampQ14[1] = (int32_t)(((int32_t)spacePeak * 16384 + 8000) / 16000);

    for (uint16_t i = 0; i < preambleFlags; ++i)
        modEmitByte(&m, 0x7Eu, false);
    for (size_t i = 0; i < frameLen; ++i)
        modEmitByte(&m, ax25Frame[i], true);
    for (uint16_t i = 0; i < tailFlags; ++i)
        modEmitByte(&m, 0x7Eu, false);

    modFlush(&m);
    return m.totalSamples;
}

/* 40-entry Q14 cosine LUT covering 0..2*pi in 200 Hz grid steps at 8000 Hz:
 *   Mark  1200 Hz = +6 entries/sample (exact)
 *   Space 2200 Hz = +11 entries/sample (exact)
 *   sin(theta) = cos(theta - pi/2) = cos((idx + 30) % 40) */
#define DEMOD_LUT_LEN    40u
#define DEMOD_MARK_STEP  6u
#define DEMOD_SPACE_STEP 11u
#define DEMOD_BIT_STEP   644245094u /* 2^32 * 1200 / 8000 */
#define DEMOD_PLL_PULL   77         /* ~30% phase error pull on edge (77/256) */
#define DEMOD_DUP_WINDOW 4000u      /* 0.5 s deduplication across parallel slicers */

static const int16_t cosLut40[DEMOD_LUT_LEN] = {
     16384,  16182,  15582,  14598,  13255,  11585,   9630,   7438,   5063,   2563,
         0,  -2563,  -5063,  -7438,  -9630, -11585, -13255, -14598, -15582, -16182,
    -16384, -16182, -15582, -14598, -13255, -11585,  -9630,  -7438,  -5063,  -2563,
         0,   2563,   5063,   7438,   9630,  11585,  13255,  14598,  15582,  16182,
};

/* Six parallel twist thresholds (Mark energy * 256 > Space energy * gain):
 * spans -3 dB (pre-emphasized TX) through 0 dB (flat discriminator) up to +6 dB
 * (heavy 6 dB/octave FM de-emphasis where 2200 Hz is ~5.3 dB below 1200 Hz). */
static const uint16_t slicerTwistGain[APRS_DEMOD_SLICERS] = {
    128u, 192u, 256u, 384u, 640u, 1024u
};

void aprs_demodInit(aprsDemod_t *d, aprsPacketCb_t cb, void *ctx)
{
    if (d == NULL)
        return;
    memset(d, 0, sizeof(*d));
    d->cb = cb;
    d->ctx = ctx;
}

static void slicerEndFrame(aprsDemod_t *d, aprsSlicer_t *s)
{
    /* The closing 0x7E flag shifted its leading 0 and six 1s (7 bits) into buf */
    if (!s->inFrame || s->bitCount < (18u * 8u + 7u))
        return;

    uint16_t payloadBits = (uint16_t)(s->bitCount - 7u);
    if ((payloadBits & 7u) != 0u)
        return;

    size_t nBytes = (size_t)(payloadBits >> 3);
    if (nBytes < 18u || nBytes > APRS_MAX_FRAME_LEN)
        return;

    aprsPacket_t pkt;
    if (!aprs_parseAx25Ui(s->buf, nBytes, &pkt)) {
        d->crcErrors++;
        return;
    }

    uint16_t fcs = (uint16_t)s->buf[nBytes - 2u] | ((uint16_t)s->buf[nBytes - 1u] << 8);
    if ((fcs == d->lastDupFcs) && ((d->sampleCount - d->lastDupSample) < DEMOD_DUP_WINDOW))
        return;

    d->lastDupFcs = fcs;
    d->lastDupSample = d->sampleCount;
    d->decodedCount++;
    if (d->cb != NULL)
        d->cb(&pkt, d->ctx);
}

static void slicerPushBit(aprsDemod_t *d, aprsSlicer_t *s, uint8_t bit)
{
    if (bit != 0u) {
        if (++s->onesCount >= 7u) {
            s->onesCount = 7u;
            s->inFrame = false;
            s->bitCount = 0u;
            return;
        }
    } else {
        if (s->onesCount == 6u) {
            if (s->inFrame && s->bitCount == 7u)
                d->flagCount++;
            slicerEndFrame(d, s);
            s->inFrame = true;
            s->bitCount = 0u;
            s->onesCount = 0u;
            return;
        }
        if (s->onesCount == 5u) {
            /* Discard stuffed zero */
            s->onesCount = 0u;
            return;
        }
        s->onesCount = 0u;
    }

    if (!s->inFrame)
        return;

    if (s->bitCount >= (APRS_MAX_FRAME_LEN * 8u + 8u)) {
        s->inFrame = false;
        s->bitCount = 0u;
        return;
    }

    uint8_t *bytePtr = &s->buf[s->bitCount >> 3];
    uint8_t mask = (uint8_t)(1u << (s->bitCount & 7u));
    if (bit != 0u)
        *bytePtr |= mask;
    else
        *bytePtr &= (uint8_t)~mask;
    s->bitCount++;
}

static void slicerStep(aprsDemod_t *d, aprsSlicer_t *s, uint8_t isMark)
{
    if (isMark != s->prevLevel) {
        /* Pull signed phase error gently toward 0 on tone transition */
        int32_t err = (int32_t)s->phase;
        s->phase -= (uint32_t)(((int64_t)err * DEMOD_PLL_PULL) >> 8);
        s->prevLevel = isMark;
    }

    uint32_t before = s->phase;
    s->phase += DEMOD_BIT_STEP;
    if ((before < 0x80000000u) && (s->phase >= 0x80000000u)) {
        /* Sample at bit center; NRZI: unchanged tone -> 1, toggled -> 0 */
        uint8_t bit = (isMark == s->lastTone) ? 1u : 0u;
        s->lastTone = isMark;
        slicerPushBit(d, s, bit);
    }
}

void aprs_demodFeed(aprsDemod_t *d, const int16_t *samples, size_t nsamples)
{
    if (d == NULL || samples == NULL)
        return;

    for (size_t k = 0; k < nsamples; ++k) {
        /* First-order IIR DC removal */
        int32_t raw = (int32_t)samples[k];
        d->dcEst += ((raw << 8) - d->dcEst) >> 6;
        int32_t x = raw - (d->dcEst >> 8);
        if (x > 32767)
            x = 32767;
        else if (x < -32767)
            x = -32767;

        uint8_t mIdx = d->markIdx;
        uint8_t sIdx = d->spaceIdx;
        int16_t prod[4];
        prod[0] = (int16_t)((x * (int32_t)cosLut40[mIdx]) >> 17);
        prod[1] = (int16_t)((x * (int32_t)cosLut40[(mIdx + 30u) % DEMOD_LUT_LEN]) >> 17);
        prod[2] = (int16_t)((x * (int32_t)cosLut40[sIdx]) >> 17);
        prod[3] = (int16_t)((x * (int32_t)cosLut40[(sIdx + 30u) % DEMOD_LUT_LEN]) >> 17);

        d->markIdx = (uint8_t)((mIdx + DEMOD_MARK_STEP) % DEMOD_LUT_LEN);
        d->spaceIdx = (uint8_t)((sIdx + DEMOD_SPACE_STEP) % DEMOD_LUT_LEN);

        uint8_t wp = d->winPos;
        for (int c = 0; c < 4; ++c) {
            d->acc[c] += (int32_t)prod[c] - (int32_t)d->win[c][wp];
            d->win[c][wp] = prod[c];
        }
        d->winPos = (uint8_t)((wp + 1u) % APRS_DEMOD_WIN);

        uint64_t markE = (uint64_t)((int64_t)d->acc[0] * d->acc[0]
                                    + (int64_t)d->acc[1] * d->acc[1]);
        uint64_t spaceE = (uint64_t)((int64_t)d->acc[2] * d->acc[2]
                                     + (int64_t)d->acc[3] * d->acc[3]);

        d->sampleCount++;
        uint64_t markScaled = markE << 8;
        for (size_t i = 0; i < APRS_DEMOD_SLICERS; ++i) {
            uint8_t isMark = (markScaled > (spaceE * slicerTwistGain[i])) ? 1u : 0u;
            slicerStep(d, &d->slicers[i], isMark);
        }
    }
}

uint16_t aprs_txDelayToFlags(uint16_t delayMs)
{
    if (delayMs > APRS_TX_DELAY_MAX_MS)
        delayMs = APRS_TX_DELAY_MAX_MS;
    /* At 1200 baud, 1 HDLC flag (8 bits) = 6.667 ms. Keep minimum 4 flags for
     * receiver HDLC lock even when user sets 0 ms. */
    uint16_t flags = (uint16_t)(((uint32_t)delayMs * 1200u + 4000u) / 8000u);
    return (flags < 4u) ? 4u : flags;
}

static bool parseDigitPair(const char *s, int *out)
{
    if (s[0] < '0' || s[0] > '9' || s[1] < '0' || s[1] > '9')
        return false;
    *out = (s[0] - '0') * 10 + (s[1] - '0');
    return true;
}

bool aprs_parsePosition(const char *info, int32_t *latMicroDeg,
                        int32_t *lonMicroDeg, char *commentOut, size_t commentMax)
{
    if (info == NULL || info[0] == '\0')
        return false;

    size_t off = 0u;
    char dti = info[0];
    if (dti == '!' || dti == '=') {
        off = 1u;
    } else if (dti == '/' || dti == '@') {
        /* 7-byte timestamp (DDHHMMz / HHMMSSh) precedes position */
        off = 8u;
    } else {
        return false;
    }

    /* Minimum uncompressed position: DDMM.MMN/DDDMM.MMW (18 chars) + symbol (1) */
    if (strlen(info) < (off + 19u))
        return false;

    const char *p = info + off;
    int latDeg = 0, latMin = 0, latFrac = 0;
    int lonDegH = 0, lonDegL = 0, lonMin = 0, lonFrac = 0;
    if (!parseDigitPair(p, &latDeg) || !parseDigitPair(p + 2, &latMin) || p[4] != '.'
        || !parseDigitPair(p + 5, &latFrac))
        return false;

    char ns = p[7];
    if (ns != 'N' && ns != 'S' && ns != 'n' && ns != 's')
        return false;

    if (p[9] < '0' || p[9] > '1')
        return false;
    lonDegH = p[9] - '0';
    if (!parseDigitPair(p + 10, &lonDegL) || !parseDigitPair(p + 12, &lonMin)
        || p[14] != '.' || !parseDigitPair(p + 15, &lonFrac))
        return false;

    char ew = p[17];
    if (ew != 'E' && ew != 'W' && ew != 'e' && ew != 'w')
        return false;

    int lonDeg = lonDegH * 100 + lonDegL;
    if (latDeg > 90 || latMin >= 60 || lonDeg > 180 || lonMin >= 60)
        return false;

    int32_t latMin100 = latMin * 100 + latFrac;
    int32_t lonMin100 = lonMin * 100 + lonFrac;
    int32_t latU = latDeg * 1000000 + (int32_t)(((int64_t)latMin100 * 1000000LL) / 6000LL);
    int32_t lonU = lonDeg * 1000000 + (int32_t)(((int64_t)lonMin100 * 1000000LL) / 6000LL);
    if (ns == 'S' || ns == 's') latU = -latU;
    if (ew == 'W' || ew == 'w') lonU = -lonU;

    if (latMicroDeg != NULL) *latMicroDeg = latU;
    if (lonMicroDeg != NULL) *lonMicroDeg = lonU;

    if (commentOut != NULL && commentMax > 0u) {
        const char *cmt = p + 19; /* skip symbol code char at p[18] */
        strncpy(commentOut, cmt, commentMax - 1u);
        commentOut[commentMax - 1u] = '\0';
    }
    return true;
}

void aprs_calcDistBearing(int32_t lat1, int32_t lon1,
                          int32_t lat2, int32_t lon2,
                          uint32_t *distTenthKm, uint16_t *bearingDeg)
{
    /* Fast equirectangular distance & bearing (accurate < 0.5% within 500 km) */
    const double degToRad = 0.017453292519943295;
    double dLatDeg = (double)(lat2 - lat1) * 1e-6;
    double dLonDeg = (double)(lon2 - lon1) * 1e-6;
    double midLatRad = ((double)(lat1 + lat2) * 0.5e-6) * degToRad;

    double dyKm = dLatDeg * 111.195;
    double dxKm = dLonDeg * 111.195 * cos(midLatRad);
    double distKm = sqrt(dxKm * dxKm + dyKm * dyKm);

    if (distTenthKm != NULL)
        *distTenthKm = (uint32_t)(distKm * 10.0 + 0.5);

    if (bearingDeg != NULL) {
        double ang = atan2(dxKm, dyKm) / degToRad;
        if (ang < 0.0)
            ang += 360.0;
        uint16_t b = (uint16_t)(ang + 0.5) % 360u;
        *bearingDeg = b;
    }
}

const char *aprs_bearingToCompass(uint16_t bearingDeg)
{
    static const char *const dirs[8] = {
        "N", "NE", "E", "SE", "S", "SW", "W", "NW"
    };
    return dirs[((bearingDeg + 22u) / 45u) % 8u];
}

void aprs_latLonToMaidenhead(int32_t latMicroDeg, int32_t lonMicroDeg, char out[7])
{
    if (out == NULL)
        return;

    /* Clamp to valid geographic range [-90..+90], [-180..+180] */
    if (latMicroDeg < -89999999) latMicroDeg = -89999999;
    if (latMicroDeg >  89999999) latMicroDeg =  89999999;
    if (lonMicroDeg < -179999999) lonMicroDeg = -179999999;
    if (lonMicroDeg >  179999999) lonMicroDeg =  179999999;

    /* Integer arithmetic in microdegrees: shifted lon [0..360e6), lat [0..180e6) */
    uint32_t uLon = (uint32_t)(lonMicroDeg + 180000000);
    uint32_t uLat = (uint32_t)(latMicroDeg +  90000000);

    uint32_t lonField = uLon / 20000000u; /* 20 deg */
    uint32_t latField = uLat / 10000000u; /* 10 deg */
    uLon %= 20000000u;
    uLat %= 10000000u;

    uint32_t lonSq = uLon / 2000000u;     /* 2 deg */
    uint32_t latSq = uLat / 1000000u;     /* 1 deg */
    uLon %= 2000000u;
    uLat %= 1000000u;

    /* Subsquare: 24 divisions per square (lon: 5 min = 83333.33 udeg, lat: 2.5 min = 41666.67 udeg) */
    uint32_t lonSub = (uint32_t)(((uint64_t)uLon * 24ULL) / 2000000ULL);
    uint32_t latSub = (uint32_t)(((uint64_t)uLat * 24ULL) / 1000000ULL);
    if (lonSub > 23u) lonSub = 23u;
    if (latSub > 23u) latSub = 23u;

    out[0] = (char)('A' + lonField);
    out[1] = (char)('A' + latField);
    out[2] = (char)('0' + lonSq);
    out[3] = (char)('0' + latSq);
    out[4] = (char)('a' + lonSub);
    out[5] = (char)('a' + latSub);
    out[6] = '\0';
}

static pthread_mutex_t rxLogMutex = PTHREAD_MUTEX_INITIALIZER;
static aprsRxEntry_t rxLog[APRS_RX_HISTORY_MAX];
static size_t rxLogLen = 0u;

void aprs_rxLogPush(const aprsPacket_t *pkt, long long nowMs)
{
    if (pkt == NULL || pkt->src[0] == '\0')
        return;

    aprsRxEntry_t entry;
    memset(&entry, 0, sizeof(entry));
    strncpy(entry.src, pkt->src, sizeof(entry.src) - 1u);
    strncpy(entry.dst, pkt->dst, sizeof(entry.dst) - 1u);
    strncpy(entry.path, pkt->path, sizeof(entry.path) - 1u);
    strncpy(entry.info, pkt->info, sizeof(entry.info) - 1u);
    entry.rxTickMs = nowMs;

    entry.hasPos = aprs_parsePosition(pkt->info, &entry.latMicroDeg,
                                      &entry.lonMicroDeg, entry.comment,
                                      sizeof(entry.comment));
    if (!entry.hasPos) {
        const char *c = (pkt->info[0] == '>' || pkt->info[0] == ':')
                        ? (pkt->info + 1) : pkt->info;
        strncpy(entry.comment, c, sizeof(entry.comment) - 1u);
    }

    pthread_mutex_lock(&rxLogMutex);
    /* Move existing callsign to slot 0, or shift down */
    size_t existing = rxLogLen;
    for (size_t i = 0u; i < rxLogLen; ++i) {
        if (strcmp(rxLog[i].src, entry.src) == 0) {
            existing = i;
            break;
        }
    }
    if (existing < rxLogLen) {
        for (size_t i = existing; i > 0u; --i)
            rxLog[i] = rxLog[i - 1u];
    } else {
        size_t lim = (rxLogLen < APRS_RX_HISTORY_MAX) ? rxLogLen
                                                      : (APRS_RX_HISTORY_MAX - 1u);
        for (size_t i = lim; i > 0u; --i)
            rxLog[i] = rxLog[i - 1u];
        if (rxLogLen < APRS_RX_HISTORY_MAX)
            rxLogLen++;
    }
    rxLog[0] = entry;
    pthread_mutex_unlock(&rxLogMutex);
}

size_t aprs_rxLogCount(void)
{
    pthread_mutex_lock(&rxLogMutex);
    size_t n = rxLogLen;
    pthread_mutex_unlock(&rxLogMutex);
    return n;
}

bool aprs_rxLogGet(size_t idx, aprsRxEntry_t *out)
{
    if (out == NULL)
        return false;
    pthread_mutex_lock(&rxLogMutex);
    bool ok = (idx < rxLogLen);
    if (ok)
        *out = rxLog[idx];
    pthread_mutex_unlock(&rxLogMutex);
    return ok;
}

void aprs_rxLogClear(void)
{
    pthread_mutex_lock(&rxLogMutex);
    rxLogLen = 0u;
    pthread_mutex_unlock(&rxLogMutex);
}

static volatile uint32_t aprsStatHalves = 0u;
static volatile uint32_t aprsStatFlags = 0u;
static volatile uint32_t aprsStatCrcErr = 0u;
static volatile uint16_t aprsStatAfLevel = 0u;

void aprs_rxStatsUpdate(uint32_t halves, uint32_t flags, uint32_t crcErrors,
                        uint16_t afLevel)
{
    aprsStatHalves = halves;
    aprsStatFlags = flags;
    aprsStatCrcErr = crcErrors;
    aprsStatAfLevel = afLevel;
}

void aprs_rxStatsGet(uint32_t *halves, uint32_t *flags, uint32_t *crcErrors,
                     uint16_t *afLevel)
{
    if (halves != NULL) *halves = aprsStatHalves;
    if (flags != NULL) *flags = aprsStatFlags;
    if (crcErrors != NULL) *crcErrors = aprsStatCrcErr;
    if (afLevel != NULL) *afLevel = aprsStatAfLevel;
}
