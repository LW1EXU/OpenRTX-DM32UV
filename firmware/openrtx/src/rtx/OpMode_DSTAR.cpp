/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Clean-room D-STAR DV operating mode for OpenRTX DM-32UV (v0.4.0).
 *
 * Architecture:
 *  - rtx_thread (THREAD_PRIO_RT=3): fast GMSK 4800 bit/s soft-output RX &
 *    polyphase BT=0.5 TX framing only (< 0.5 ms per 20 ms frame).
 *  - dstar_codec_worker (THREAD_PRIO_HIGH=2): AMBE-2400 encode/decode, Golay
 *    FEC, mic capture, and speaker playback. Zero RT starvation / zero freezes.
 */
#include "rtx/OpMode_DSTAR.hpp"
#include "interfaces/audio.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"
#include "core/state.h"
#include <cstdlib>
#include <cstring>
#include <cstdio>

#ifdef PLATFORM_DM32UV
#include "drivers/baseband/hrc7000_dm32.h"
extern "C" void dm32uv_playStandbyBeep(uint8_t beep);
#endif

extern "C" {
#include "dstar_fec.h"
#include "dstar_proto.h"
#include "dstar_gmsk.h"
#include "dstar_codec_worker.h"
#include "dstar_standby.h"
}

static volatile uint16_t dstarBenchToneHz = 0u;

extern "C" void dstar_bench_setTone(uint16_t hz)
{
    dstarBenchToneHz = hz;
}

namespace
{

constexpr long long DSTAR_CALL_TIMEOUT_MS = 450;

#ifdef PLATFORM_DM32UV
static void pushPackedBitsLsb(const uint8_t *bytes, size_t nbits)
{
    uint8_t unpacked[128];
    size_t i = 0u;
    while (i < nbits) {
        size_t chunk = nbits - i;
        if (chunk > sizeof(unpacked))
            chunk = sizeof(unpacked);
        for (size_t k = 0; k < chunk; ++k) {
            size_t b = i + k;
            unpacked[k] = static_cast<uint8_t>((bytes[b >> 3] >> (b & 7u)) & 1u);
        }
        hrc7000_dm32_gmsk_push_bits(unpacked, chunk);
        i += chunk;
    }
}
#endif

} // namespace

struct OpMode_DSTAR::Impl {
    dstar_gmsk_rx_t gmskRx;
    dstar_slow_tx_t slowTx;
    dstar_standby_t standby;
    dstar_beep_t    pendingBeep;
    long long       lastVoiceMs;
    long long       nextTxFrameMs;
    rtxStatus_t    *curStatus;
    OpMode_DSTAR   *owner;

    static void applyHeader(Impl *im, const dstar_header_t *hdr)
    {
        if (im->curStatus == nullptr || hdr == nullptr)
            return;
        dstar_copy_trimmed(im->curStatus->DSTAR_my1, sizeof(im->curStatus->DSTAR_my1),
                           hdr->my1, 8u);
        dstar_copy_trimmed(im->curStatus->DSTAR_my2, sizeof(im->curStatus->DSTAR_my2),
                           hdr->my2, 4u);
        dstar_copy_trimmed(im->curStatus->DSTAR_ur, sizeof(im->curStatus->DSTAR_ur),
                           hdr->ur, 8u);
        dstar_copy_trimmed(im->curStatus->DSTAR_rpt1, sizeof(im->curStatus->DSTAR_rpt1),
                           hdr->rpt1, 8u);
        dstar_copy_trimmed(im->curStatus->DSTAR_rpt2, sizeof(im->curStatus->DSTAR_rpt2),
                           hdr->rpt2, 8u);
        im->curStatus->dstarOk = true;
    }

    static void onCallStart(const dstar_header_t *hdr, bool lateEntry, void *ctx)
    {
        (void)lateEntry;
        auto *im = static_cast<Impl *>(ctx);
        OpMode_DSTAR *self = im->owner;
        im->lastVoiceMs = getTick();
        self->callActive = true;
        char ur[9] = "";
        if (hdr != nullptr)
            dstar_copy_trimmed(ur, sizeof(ur), hdr->ur, 8u);
        dstar_standby_rxStart(&im->standby, im->lastVoiceMs, ur,
                              state.settings.callsign);

        if (im->curStatus != nullptr) {
            im->curStatus->DSTAR_msg[0] = '\0';
            if (hdr != nullptr)
                applyHeader(im, hdr);
            else
                im->curStatus->dstarOk = true;
        }

        if (audioPath_getStatus(self->rxAudioPath) == PATH_CLOSED)
            self->rxAudioPath = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_RX);
        if (audioPath_getStatus(self->rxAudioPath) == PATH_OPEN) {
            bool agc = (im->curStatus == nullptr) || im->curStatus->dstarAgc;
            dstar_worker_startRx(self->rxAudioPath, agc);
        }
    }

    static void onLateHeader(const dstar_header_t *hdr, void *ctx)
    {
        auto *im = static_cast<Impl *>(ctx);
        applyHeader(im, hdr);
        char ur[9] = "";
        dstar_copy_trimmed(ur, sizeof(ur), hdr->ur, 8u);
        dstar_standby_rxHeader(&im->standby, ur, state.settings.callsign);
    }

    static void onMessage(const char msg[DSTAR_MSG_MAX + 1u], void *ctx)
    {
        auto *im = static_cast<Impl *>(ctx);
        if (im->curStatus != nullptr && msg != nullptr) {
            strncpy(im->curStatus->DSTAR_msg, msg,
                    sizeof(im->curStatus->DSTAR_msg) - 1u);
            im->curStatus->DSTAR_msg[sizeof(im->curStatus->DSTAR_msg) - 1u] = '\0';
        }
    }

    static void onVoiceFrame(const uint8_t voice[DSTAR_VOICE_BYTES], void *ctx)
    {
        auto *im = static_cast<Impl *>(ctx);
        im->lastVoiceMs = getTick();
        im->owner->callActive = true;
        dstar_worker_pushRxVoice(voice);
    }

    /* Choose the standby beep; rxState() plays it once the audio is free */
    void queueStandbyBeep()
    {
        uint8_t mode = (curStatus != nullptr) ? curStatus->dstarStandby
                                              : (uint8_t)DSTAR_STANDBY_OFF;
        dstar_beep_t beep = dstar_standby_rxEnd(
            &standby, getTick(), static_cast<dstar_standby_mode_t>(mode));
        if (beep != DSTAR_BEEP_NONE)
            pendingBeep = beep;
    }

    static void onCallEnd(void *ctx)
    {
        auto *im = static_cast<Impl *>(ctx);
        im->queueStandbyBeep();
        im->owner->callActive = false;
        im->owner->stopRxAudio();
        if (im->curStatus != nullptr)
            im->curStatus->dstarOk = false;
    }
};

OpMode_DSTAR::OpMode_DSTAR()
    : impl(nullptr), startRx(false), startTx(false), callActive(false),
      rxAudioPath(0), txAudioPath(0), rxStream(-1), txStream(-1)
{
    memset(&micDcBlock, 0, sizeof(micDcBlock));
}

OpMode_DSTAR::~OpMode_DSTAR()
{
    disable();
}

void OpMode_DSTAR::stopRxAudio()
{
    dstar_worker_stop();
    audioPath_release(rxAudioPath);
    rxAudioPath = 0;
}

void OpMode_DSTAR::stopTxAudio()
{
    dstar_worker_stop();
    audioPath_release(txAudioPath);
    txAudioPath = 0;
}

void OpMode_DSTAR::enable()
{
    if (impl == nullptr)
        impl = static_cast<Impl *>(calloc(1, sizeof(Impl)));

    if (impl != nullptr) {
        impl->owner = this;
        dstar_gmsk_cb_t cb = {
            Impl::onCallStart,
            Impl::onLateHeader,
            Impl::onMessage,
            Impl::onVoiceFrame,
            Impl::onCallEnd,
        };
        dstar_gmsk_rx_init(&impl->gmskRx, &cb, impl);
        impl->lastVoiceMs = 0;
        impl->nextTxFrameMs = 0;
    }

    callActive = false;
    startRx = true;
    startTx = false;
}

void OpMode_DSTAR::disable()
{
    startRx = false;
    startTx = false;
    callActive = false;
    platform_ledOff(GREEN);
    platform_ledOff(RED);

#ifdef PLATFORM_DM32UV
    hrc7000_dm32_afrx_stop();
    hrc7000_dm32_gmsk_stop();
#endif

    stopRxAudio();
    stopTxAudio();
    radio_disableRtx();

    if (impl != nullptr) {
        free(impl);
        impl = nullptr;
    }
}

void OpMode_DSTAR::update(rtxStatus_t *const status, const bool newCfg)
{
    (void)newCfg;
    if (impl != nullptr)
        impl->curStatus = status;

    switch (status->opStatus) {
        case OFF: offState(status); break;
        case RX:  rxState(status);  break;
        case TX:  txState(status);  break;
        default:  break;
    }

    switch (status->opStatus) {
        case RX:
            platform_ledOff(RED);
            if (callActive) platform_ledOn(GREEN);
            else            platform_ledOff(GREEN);
            break;
        case TX:
            platform_ledOff(GREEN);
            platform_ledOn(RED);
            break;
        default:
            platform_ledOff(GREEN);
            platform_ledOff(RED);
            break;
    }
}

void OpMode_DSTAR::offState(rtxStatus_t *const status)
{
    stopTxAudio();
    radio_disableRtx();

    if (startRx) {
        status->opStatus = RX;
        return;
    }

    if (platform_getPttStatus() && (status->txDisable == 0)) {
        startTx = true;
        status->opStatus = TX;
        return;
    }

    /* PTT already released, or TX disabled meanwhile: back to RX, otherwise
     * the receiver stays off. */
    startRx = true;
    sleepFor(0, 25);
}

void OpMode_DSTAR::rxState(rtxStatus_t *const status)
{
    if (startRx) {
        startRx = false;
        callActive = false;
        status->dstarOk = false;
        if (impl != nullptr) {
            dstar_standby_rxCancel(&impl->standby);
            dstar_gmsk_rx_reset(&impl->gmskRx);
        }
        radio_enableRx();
#ifdef PLATFORM_DM32UV
        hrc7000_dm32_afrx_start();
#endif
    }

#ifdef PLATFORM_DM32UV
    if (impl != nullptr && hrc7000_dm32_afrx_running()) {
        /* Drain all queued 8 kHz discriminator chunks (up to 8 x 32 ms) */
        int16_t buf[256];
        uint32_t tmo = 35u;
        for (int pass = 0; pass < 8; ++pass) {
            size_t n = hrc7000_dm32_afrx_read(buf, 256u, tmo);
            if (n == 0u)
                break;
            tmo = 0u;
            dstar_gmsk_rx_feed(&impl->gmskRx, buf, n);
            if (n < 256u)
                break;
        }
    } else {
        sleepFor(0, 20);
    }
#else
    sleepFor(0, 30);
#endif

    if (callActive && (impl != nullptr)
        && ((getTick() - impl->lastVoiceMs) > DSTAR_CALL_TIMEOUT_MS)) {
        callActive = false;
        status->dstarOk = false;
        stopRxAudio();
        impl->queueStandbyBeep();
    }

    if ((impl != nullptr) && (impl->pendingBeep != DSTAR_BEEP_NONE)) {
#ifdef PLATFORM_DM32UV
        /* Up to 300 ms: the 512 ms receive ring keeps what arrives meanwhile */
        if (!callActive)
            dm32uv_playStandbyBeep(static_cast<uint8_t>(impl->pendingBeep));
#endif
        impl->pendingBeep = DSTAR_BEEP_NONE;
    }

    if (platform_getPttStatus() && (status->txDisable == 0)) {
#ifdef PLATFORM_DM32UV
        hrc7000_dm32_afrx_stop();
#endif
        callActive = false;
        status->dstarOk = false;
        stopRxAudio();
        status->opStatus = OFF;
    }
}

void OpMode_DSTAR::txState(rtxStatus_t *const status)
{
    if (impl == nullptr) {
        status->opStatus = OFF;
        startRx = true;
        return;
    }

    if (startTx) {
        startTx = false;

        /* Assemble JARL D-STAR header with strict column-8 RPT1/RPT2 formatting */
        dstar_header_t hdr;
        memset(&hdr, 0, sizeof(hdr));
        bool userRouted = (state.settings.dstar_rpt1[0] != '\0')
                       || (state.settings.dstar_rpt2[0] != '\0');
        bool gwCmd = dstar_is_gateway_cmd(state.settings.dstar_urcall);
        bool routed = userRouted || gwCmd;
        hdr.flags[0] = routed ? DSTAR_FLAG_REPEATER : 0x00u;
        if (routed) {
            char bandMod = (status->txFrequency >= 280000000u) ? 'B' : 'C';
            dstar_format_repeater(hdr.rpt1, state.settings.dstar_rpt1,
                                  state.settings.callsign, bandMod);
            dstar_format_repeater(hdr.rpt2, state.settings.dstar_rpt2,
                                  state.settings.callsign, 'G');
        } else {
            dstar_pad_field(hdr.rpt2, 8u, "", "DIRECT  ");
            dstar_pad_field(hdr.rpt1, 8u, "", "DIRECT  ");
        }
        dstar_pad_field(hdr.ur,  8u, state.settings.dstar_urcall, "CQCQCQ  ");
        dstar_pad_field(hdr.my1, 8u, state.settings.callsign,     "N0CALL  ");
        dstar_pad_field(hdr.my2, 4u, state.settings.dstar_suffix, "DM32");

        dstar_slow_tx_init(&impl->slowTx, &hdr, state.settings.dstar_msg);

        txAudioPath = audioPath_request(SOURCE_MIC, SINK_MCU, PRIO_TX);
        if (audioPath_getStatus(txAudioPath) == PATH_OPEN)
            dstar_worker_startTx(txAudioPath, status->dstarAgc, dstarBenchToneHz);

        radio_enableTx();
        if (radio_getStatus() != TX) {
            stopTxAudio();
            radio_disableRtx();
            startRx = true;
            status->opStatus = OFF;
            sleepFor(0, 30);
            return;
        }

#ifdef PLATFORM_DM32UV
        /* Clean bit-sync settling preamble (100 ms = 480 bits of 0x55) +
         * open burst (128 bits 0x55 + 15-bit 0x7650 + 660-bit header). */
        uint8_t settle[60];
        memset(settle, 0x55u, sizeof(settle));
        pushPackedBitsLsb(settle, sizeof(settle) * 8u);

        uint8_t openBurst[DSTAR_OPEN_BYTES];
        dstar_build_open_burst(&hdr, openBurst);
        pushPackedBitsLsb(openBurst, DSTAR_OPEN_BITS);
#endif
        impl->nextTxFrameMs = getTick();
    }

    /* Pull 9-byte encoded voice frame from decoupled worker thread (non-blocking) */
    uint8_t voiceWire[DSTAR_VOICE_BYTES];
    if (!dstar_worker_popTxVoice(voiceWire)) {
        /* Wait briefly (up to 20 ms) for next mic frame while yielding CPU to UI */
        long long now = getTick();
        if (now < impl->nextTxFrameMs) {
            sleepFor(0, 5);
            if (!dstar_worker_popTxVoice(voiceWire)) {
                if (getTick() < impl->nextTxFrameMs)
                    return;
                memcpy(voiceWire, dstar_silence_frame, DSTAR_VOICE_BYTES);
            }
        } else {
            memcpy(voiceWire, dstar_silence_frame, DSTAR_VOICE_BYTES);
        }
    }
    impl->nextTxFrameMs = getTick() + 20;

    uint8_t slow[DSTAR_SLOW_BYTES];
    uint8_t seq = 0u;
    uint8_t dvFrame[DSTAR_FRAME_BYTES];
    dstar_slow_tx_next(&impl->slowTx, slow, &seq);
    dstar_dv_frame_encode(dvFrame, voiceWire, slow, seq);

#ifdef PLATFORM_DM32UV
    pushPackedBitsLsb(dvFrame, DSTAR_FRAME_BITS);
#else
    sleepFor(0, 20);
#endif

    if (!platform_getPttStatus() || (status->txDisable != 0)
        || (state.devStatus != RUNNING)) {
#ifdef PLATFORM_DM32UV
        pushPackedBitsLsb(dstar_eot_pattern, DSTAR_EOT_BITS);
        hrc7000_dm32_gmsk_stop();
#endif
        dstarBenchToneHz = 0u;
        stopTxAudio();
        radio_disableRtx();
        dstar_standby_txEnd(&impl->standby, getTick());
        startRx = true;
        status->opStatus = OFF;
    }
}
