/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Clean-room D-STAR 4800 bit/s GMSK soft-output RX demodulator (8 kHz)
 * with Gardner fractional timing recovery, dual-polarity sync correlation,
 * soft-decision Viterbi header decode, and late-entry Golay confirmation.
 */
#include "dstar_gmsk.h"
#include <string.h>

/* 24-bit sync words as shifted MSB-first into sr24 when received LSB-first:
 *  - Header sync: last 9 bits of 0x55 preamble (010101010) + 15-bit 0x7650
 *  - Data sync:   0x55, 0x2D, 0x16 sent LSB-first = 0xAAB468 */
#define SYNC_HDR_NORM   0x557650u
#define SYNC_HDR_INV    ((~SYNC_HDR_NORM) & 0xFFFFFFu)
#define SYNC_DATA_NORM  0xAAB468u
#define SYNC_DATA_INV   ((~SYNC_DATA_NORM) & 0xFFFFFFu)

/* 48-bit EOT pattern: 0x55 0x55 0x55 0x55 0xC8 0x7A LSB-first */
#define SYNC_EOT_NORM   UINT64_C(0xAAAAAAAA135E)
#define SYNC_EOT_MASK   UINT64_C(0xFFFFFFFFFFFF)

#define NOM_STEP_Q16    109227  /* (8000 / 4800) * 65536 = 109226.67 */
#define MIN_STEP_Q16    108600  /* ~-0.57% clock tolerance */
#define MAX_STEP_Q16    109854  /* ~+0.57% clock tolerance */
#define MIN_AMP_EST     256

/* 3 kHz low-pass before the bit decisions. The discriminator's noise grows
 * with frequency and GMSK at 4800 bit/s has little above that: worth about 2 dB
 * on weak signals. Hamming-windowed sinc, Q15, first half and centre. */
static const int16_t rx_lpf[DSTAR_RX_LPF_TAPS / 2u + 1u] = { 0, 528, -2817, 6383, 24580 };

static int32_t rx_filter(dstar_gmsk_rx_t *rx, int16_t x)
{
    unsigned newest = rx->lpfAt;
    rx->lpf[newest] = x;
    rx->lpfAt = (uint8_t)((newest + 1u) % DSTAR_RX_LPF_TAPS);
    int32_t acc = 0;
    for (unsigned k = 0; k < DSTAR_RX_LPF_TAPS; ++k) {
        unsigned c = (k <= DSTAR_RX_LPF_TAPS / 2u) ? k : DSTAR_RX_LPF_TAPS - 1u - k;
        acc += ((int32_t)rx->lpf[(newest + DSTAR_RX_LPF_TAPS - k) % DSTAR_RX_LPF_TAPS] * rx_lpf[c]) >> 2;
    }
    return acc >> 13;
}

static inline uint32_t popcnt24(uint32_t x)
{
    return (uint32_t)__builtin_popcount(x & 0xFFFFFFu);
}

static inline uint32_t popcnt48(uint64_t x)
{
    return (uint32_t)__builtin_popcountll(x & SYNC_EOT_MASK);
}

/* Catmull-Rom cubic interpolation at frac u in [0, 65536) between h[1] and h[2] */
static int32_t interp_cubic(const int16_t h[4], int32_t uQ16)
{
    /* Use Q12 fractional math so products never overflow int32_t */
    int32_t u = uQ16 >> 4; /* 0..4095 */
    int32_t p0 = h[0], p1 = h[1], p2 = h[2], p3 = h[3];

    int32_t a = (-p0 + 3 * p1 - 3 * p2 + p3) >> 1;
    int32_t b = (2 * p0 - 5 * p1 + 4 * p2 - p3) >> 1;
    int32_t c = (p2 - p0) >> 1;
    int32_t d = p1;

    int32_t r = ((a * u) >> 12) + b;
    r = ((r * u) >> 12) + c;
    r = ((r * u) >> 12) + d;
    return r;
}

static void end_call(dstar_gmsk_rx_t *rx)
{
    if (rx->state == DSTAR_RX_STREAM && rx->cb.onCallEnd != NULL)
        rx->cb.onCallEnd(rx->ctx);
    rx->state = DSTAR_RX_SEARCH;
    rx->frameBit = 0u;
    rx->sfSeq = 0u;
    rx->missedSyncs = 0u;
    rx->haveHeader = false;
    dstar_slow_rx_init(&rx->slowRx);
}

static void begin_stream(dstar_gmsk_rx_t *rx, const dstar_header_t *hdr, bool late)
{
    rx->state = DSTAR_RX_STREAM;
    rx->frameBit = 0u;
    rx->sfSeq = late ? 1u : 0u; /* after late data-sync, next frame is seq 1 */
    rx->missedSyncs = 0u;
    rx->haveHeader = (hdr != NULL);
    rx->sr48 = 0u;
    dstar_slow_rx_init(&rx->slowRx);
    if (hdr != NULL)
        rx->hdrDecoded++;
    else
        rx->lateSynced++;
    if (rx->cb.onCallStart != NULL)
        rx->cb.onCallStart(hdr, late, rx->ctx);
}

static void process_symbol(dstar_gmsk_rx_t *rx, int32_t symVal)
{
    /* Compute normalized soft LLR in [-127, +127] */
    int32_t scale = (rx->ampEst > MIN_AMP_EST) ? rx->ampEst : MIN_AMP_EST;
    int32_t llr = (symVal * 64) / scale;
    if (llr > 127)  llr = 127;
    if (llr < -127) llr = -127;

    uint8_t rawBit = (symVal >= 0) ? 1u : 0u;
    rx->sr24 = ((rx->sr24 << 1) | rawBit) & 0xFFFFFFu;
    rx->bitsSeen++;

    if (rx->state == DSTAR_RX_SEARCH) {
        if (rx->bitsSeen < 24u || rx->ampEst < MIN_AMP_EST)
            return;

        /* 1) Check normal and inverted 24-bit header sync (preamble + 0x7650) */
        if (popcnt24(rx->sr24 ^ SYNC_HDR_NORM) <= 2u) {
            rx->inverted = false;
            rx->hdrPos = 0u;
            rx->state = DSTAR_RX_HEADER;
            return;
        }
        if (popcnt24(rx->sr24 ^ SYNC_HDR_INV) <= 2u) {
            rx->inverted = true;
            rx->hdrPos = 0u;
            rx->state = DSTAR_RX_HEADER;
            return;
        }

        /* 2) Check late-entry 24-bit data sync (0x55 0x2D 0x16) */
        if (popcnt24(rx->sr24 ^ SYNC_DATA_NORM) <= 1u) {
            rx->inverted = false;
            rx->frameBit = 0u;
            memset(rx->frameBuf, 0, sizeof(rx->frameBuf));
            rx->state = DSTAR_RX_LATE_CONFIRM;
            return;
        }
        if (popcnt24(rx->sr24 ^ SYNC_DATA_INV) <= 1u) {
            rx->inverted = true;
            rx->frameBit = 0u;
            memset(rx->frameBuf, 0, sizeof(rx->frameBuf));
            rx->state = DSTAR_RX_LATE_CONFIRM;
            return;
        }
        return;
    }

    /* Polarity-corrected bit and soft LLR */
    uint8_t bit = rx->inverted ? (rawBit ^ 1u) : rawBit;
    int8_t sLlr = rx->inverted ? (int8_t)(-llr) : (int8_t)llr;

    if (rx->state == DSTAR_RX_HEADER) {
        rx->hdrLlr[rx->hdrPos++] = sLlr;
        if (rx->hdrPos >= DSTAR_HEADER_BITS) {
            dstar_header_t hdr;
            if (dstar_header_decode_soft(rx->hdrLlr, &hdr) && !(hdr.flags[0] & 0x80u)) {
                begin_stream(rx, &hdr, false);
            } else {
                rx->state = DSTAR_RX_SEARCH;
            }
        }
        return;
    }

    if (rx->state == DSTAR_RX_LATE_CONFIRM) {
        /* Collect the first 96-bit DV frame after late sync and verify its
         * Golay FEC (<= 2 errors) so FM noise never falsely opens squelch. */
        if (bit)
            rx->frameBuf[rx->frameBit >> 3] |= (uint8_t)(1u << (rx->frameBit & 7u));
        rx->frameBit++;
        if (rx->frameBit >= DSTAR_FRAME_BITS) {
            uint8_t voice[DSTAR_VOICE_BYTES];
            uint8_t slow[DSTAR_SLOW_BYTES];
            uint8_t ambe[DSTAR_AMBE_BITS];
            int errs = -1;
            dstar_dv_frame_decode(rx->frameBuf, voice, slow);
            if (dstar_fec_decode(voice, ambe, &errs) && errs <= 2) {
                begin_stream(rx, NULL, true);
                rx->voiceFrames++;
                if (rx->cb.onVoiceFrame != NULL)
                    rx->cb.onVoiceFrame(voice, rx->ctx);
                /* Feed first slow-data half (seq 1) */
                dstar_slow_rx_push(&rx->slowRx, 1u, slow, NULL, NULL, NULL, NULL);
                rx->sfSeq = 2u;
                rx->frameBit = 0u;
                memset(rx->frameBuf, 0, sizeof(rx->frameBuf));
            } else {
                rx->state = DSTAR_RX_SEARCH;
            }
        }
        return;
    }

    /* DSTAR_RX_STREAM */
    rx->sr48 = ((rx->sr48 << 1) | bit) & SYNC_EOT_MASK;
    if (popcnt48(rx->sr48 ^ SYNC_EOT_NORM) <= 3u) {
        rx->eotCount++;
        end_call(rx);
        return;
    }

    if (rx->frameBit == 0u)
        memset(rx->frameBuf, 0, sizeof(rx->frameBuf));
    if (bit)
        rx->frameBuf[rx->frameBit >> 3] |= (uint8_t)(1u << (rx->frameBit & 7u));
    rx->frameBit++;

    if (rx->frameBit < DSTAR_FRAME_BITS)
        return;
    rx->frameBit = 0u;

    uint8_t voice[DSTAR_VOICE_BYTES];
    uint8_t slow[DSTAR_SLOW_BYTES];
    dstar_dv_frame_decode(rx->frameBuf, voice, slow);

    /* Check data sync alignment at seq == 0 (allow up to 2 bit errors in sync) */
    uint32_t rxTail24 = 0u;
    for (unsigned i = 0; i < 24u; ++i) {
        unsigned bi = 72u + i;
        uint8_t b = (uint8_t)((rx->frameBuf[bi >> 3] >> (bi & 7u)) & 1u);
        rxTail24 = (rxTail24 << 1) | b;
    }
    bool syncHit = (popcnt24(rxTail24 ^ SYNC_DATA_NORM) <= 2u);

    if (rx->sfSeq == 0u) {
        if (syncHit) {
            rx->missedSyncs = 0u;
            dstar_slow_rx_sync(&rx->slowRx);
        } else {
            rx->missedSyncs++;
            if (rx->missedSyncs >= 3u) {
                end_call(rx);
                return;
            }
        }
    } else if (syncHit) {
        /* Re-align superframe sequence if sync appeared early/late */
        rx->sfSeq = 0u;
        rx->missedSyncs = 0u;
        dstar_slow_rx_sync(&rx->slowRx);
    }

    rx->voiceFrames++;
    if (rx->cb.onVoiceFrame != NULL)
        rx->cb.onVoiceFrame(voice, rx->ctx);

    if (rx->sfSeq > 0u) {
        bool gotMsg = false, gotHdr = false;
        char msg[DSTAR_MSG_MAX + 1u];
        dstar_header_t lateHdr;
        dstar_slow_rx_push(&rx->slowRx, rx->sfSeq, slow,
                           &gotMsg, msg, &gotHdr, &lateHdr);
        if (gotMsg && rx->cb.onMessage != NULL)
            rx->cb.onMessage(msg, rx->ctx);
        if (gotHdr && !rx->haveHeader) {
            rx->haveHeader = true;
            if (rx->cb.onLateHeader != NULL)
                rx->cb.onLateHeader(&lateHdr, rx->ctx);
        }
    }

    if (++rx->sfSeq >= DSTAR_SUPERFRAME_LEN)
        rx->sfSeq = 0u;
}

void dstar_gmsk_rx_init(dstar_gmsk_rx_t *rx, const dstar_gmsk_cb_t *cb, void *ctx)
{
    memset(rx, 0, sizeof(*rx));
    if (cb != NULL)
        rx->cb = *cb;
    rx->ctx = ctx;
    rx->stepQ16 = NOM_STEP_Q16;
    rx->ampEst = 4096;
    dstar_slow_rx_init(&rx->slowRx);
}

void dstar_gmsk_rx_reset(dstar_gmsk_rx_t *rx)
{
    dstar_gmsk_cb_t savedCb = rx->cb;
    void *savedCtx = rx->ctx;
    if (rx->state == DSTAR_RX_STREAM && savedCb.onCallEnd != NULL)
        savedCb.onCallEnd(savedCtx);
    dstar_gmsk_rx_init(rx, &savedCb, savedCtx);
}

void dstar_gmsk_rx_feed(dstar_gmsk_rx_t *rx, const int16_t *pcm, size_t n)
{
    if (rx == NULL || pcm == NULL)
        return;

    for (size_t i = 0; i < n; ++i) {
        int32_t raw = rx_filter(rx, pcm[i]);

        /* Slow adaptive DC tracker (tau ~ 128 samples = 16 ms) */
        rx->dcEst += (raw - rx->dcEst) >> 7;
        int32_t centered = raw - rx->dcEst;
        if (centered > 32767) centered = 32767;
        else if (centered < -32768) centered = -32768;

        /* Track signal envelope magnitude */
        int32_t mag = (centered < 0) ? -centered : centered;
        rx->ampEst += (mag - rx->ampEst) >> 6;
        if (rx->ampEst < 64)
            rx->ampEst = 64;

        /* Shift 4-sample cubic interpolation window */
        rx->hist[0] = rx->hist[1];
        rx->hist[1] = rx->hist[2];
        rx->hist[2] = rx->hist[3];
        rx->hist[3] = (int16_t)centered;
        if (rx->histFill < 4u) {
            rx->histFill++;
            continue;
        }

        /* Advance sample cursor by 1 sample (65536 Q16) */
        rx->sampPosQ16 -= 65536;
        while (rx->sampPosQ16 < 65536) {
            int32_t u = rx->sampPosQ16;
            if (u < 0) u = 0;

            int32_t sym = interp_cubic(rx->hist, u);

            /* Gardner timing error detector on zero-crossing transitions:
             * mid-sample lies half a symbol (~0.833 samples) earlier. */
            int32_t midPos = u - (rx->stepQ16 >> 1);
            int32_t midVal = 0;
            if (midPos >= 0) {
                midVal = interp_cubic(rx->hist, midPos);
            } else {
                /* Linear between hist[0] and hist[1] when midPos in [-65536, 0) */
                int32_t w = midPos + 65536;
                if (w < 0) w = 0;
                midVal = rx->hist[0] + (((int32_t)(rx->hist[1] - rx->hist[0]) * w) >> 16);
            }

            /* Only update timing on real transitions (prevSym and sym opposite sign) */
            if ((rx->prevSym ^ sym) < 0) {
                int32_t amp = (rx->ampEst > MIN_AMP_EST) ? rx->ampEst : MIN_AMP_EST;
                /* Normalize by amp to keep loop gain independent of audio level */
                int32_t sgnDiff = (sym > 0) ? -1 : 1; /* sign(prevSym - sym) */
                int32_t ted = (sgnDiff * midVal * 256) / amp; /* ~[-512..+512] */
                if (ted > 512) ted = 512;
                else if (ted < -512) ted = -512;

                /* Proportional + tiny integral phase/frequency correction */
                int32_t propGain = (rx->state == DSTAR_RX_SEARCH) ? 14 : 6;
                rx->sampPosQ16 += ted * propGain;
                rx->stepQ16 += (ted >> 4);
                if (rx->stepQ16 < MIN_STEP_Q16) rx->stepQ16 = MIN_STEP_Q16;
                else if (rx->stepQ16 > MAX_STEP_Q16) rx->stepQ16 = MAX_STEP_Q16;
            }

            rx->prevSym = sym;
            process_symbol(rx, sym);
            rx->sampPosQ16 += rx->stepQ16;
        }
    }
}

/* Polyphase BT=0.5 Gaussian pulse (identical to hrc7000_dm32.cpp gmsk_pulse_bt50) */
static const int16_t gmsk_bt50[5][8] = {
    { 0,    1,  8191,  8191,    1, 0, 0, 0 },
    { 0,   21, 12673,  3690,    0, 0, 0, 0 },
    { 0,  193, 15116,  1075,    0, 0, 0, 0 },
    { 0, 1075, 15116,   193,    0, 0, 0, 0 },
    { 0, 3690, 12673,    21,    0, 0, 0, 0 },
};

size_t dstar_gmsk_mod_bytes(const uint8_t *packedLsb, size_t nbits,
                            bool invert, int16_t *pcmOut, size_t maxSamples)
{
    int8_t history[8] = { 0 };
    unsigned phase = 0u;
    size_t bitIdx = 0u;
    size_t outIdx = 0u;
    size_t totalSyms = nbits + 8u; /* flush */

    while (outIdx < maxSamples && bitIdx < totalSyms) {
        if (phase < 3u) {
            for (unsigned k = 7u; k > 0u; --k)
                history[k] = history[k - 1u];
            if (bitIdx < nbits) {
                uint8_t b = (uint8_t)((packedLsb[bitIdx >> 3] >> (bitIdx & 7u)) & 1u);
                int8_t sym = b ? 1 : -1;
                if (invert) sym = (int8_t)(-sym);
                history[0] = sym;
            } else {
                history[0] = 0;
            }
            bitIdx++;
        }
        int32_t s = 0;
        for (unsigned k = 0; k < 8u; ++k)
            s += (int32_t)history[k] * (int32_t)gmsk_bt50[phase][k];
        if (s > 32767) s = 32767;
        else if (s < -32768) s = -32768;
        pcmOut[outIdx++] = (int16_t)s;
        phase = (phase < 2u) ? (phase + 3u) : (phase - 2u);
    }
    return outIdx;
}
