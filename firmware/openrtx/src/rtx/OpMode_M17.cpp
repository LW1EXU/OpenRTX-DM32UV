/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "interfaces/audio.h"
#include "interfaces/radio.h"
#include "protocols/M17/Datatypes.hpp"
#include "rtx/OpMode_M17.hpp"
#include "core/audio_codec.h"
#include <errno.h>
#include "core/gps.h"
#include "core/state.h"
#include "core/utils.h"
#include "rtx/rtx.h"

#ifdef PLATFORM_MOD17
#include "calibration/calibInfo_Mod17.h"
#include "interfaces/platform.h"

extern mod17Calib_t mod17CalData;
#endif

#ifdef PLATFORM_DM32UV
#include "drivers/baseband/hrc7000_dm32.h"
extern "C" bool hd2mic_isRunning(void);
static M17::FrameDecoder m17ProbeDec;
#endif

static bool m17TxTestActive = false;
static uint8_t m17TxTestFramesLeft = 0;
#ifdef PLATFORM_DM32UV
static bool m17AutoInv = false;
#endif
/* Standard Codec2 3200 silence frame (8 bytes) */
static const uint8_t m17Codec2Silence[8] = {
    0x01u, 0x00u, 0x09u, 0x43u, 0x9Cu, 0xE4u, 0x21u, 0x08u
};

using namespace std;
using namespace M17;

OpMode_M17::OpMode_M17() : startRx(false), startTx(false), locked(false),
                           dataValid(false), extendedCall(false),
                           invertTxPhase(false), invertRxPhase(false)
{

}

OpMode_M17::~OpMode_M17()
{
    disable();
}

void OpMode_M17::enable()
{
    codec_init();
    modulator.init();
    demodulator.init();
    locked       = false;
    dataValid    = false;
    extendedCall = false;
    startRx      = true;
    startTx      = false;
}

void OpMode_M17::disable()
{
    startRx = false;
    startTx = false;
    m17TxTestActive = false;
    platform_ledOff(GREEN);
    platform_ledOff(RED);
    codec_stop(rxAudioPath);
    codec_stop(txAudioPath);
    audioPath_release(rxAudioPath);
    audioPath_release(txAudioPath);
    codec_terminate();
    radio_disableRtx();
    modulator.terminate();
    demodulator.terminate();
}

void OpMode_M17::update(rtxStatus_t *const status, const bool newCfg)
{
    (void) newCfg;
    #if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    //
    // Invert TX phase for all MDx models.
    // Invert RX phase for MD-3x0 VHF and MD-UV3x0 radios.
    //
    const hwInfo_t* hwinfo = platform_getHwInfo();
    invertTxPhase = true;
    if(hwinfo->vhf_band == 1)
        invertRxPhase = true;
    else
        invertRxPhase = false;
    #elif defined(PLATFORM_MOD17)
    //
    // Get phase inversion settings from calibration.
    //
    invertTxPhase = (mod17CalData.bb_tx_invert == 1) ? true : false;
    invertRxPhase = (mod17CalData.bb_rx_invert == 1) ? true : false;
    #elif defined(PLATFORM_CS7000) || defined(PLATFORM_CS7000P)
    invertTxPhase = true;
    #elif defined(PLATFORM_DM1701)
    invertTxPhase = true;
    invertRxPhase = true;
    #elif defined(PLATFORM_DM32UV)
    /* Independent TX & RX polarity:
     *   TX: m17TxPol (false = Norm, true = Inv)
     *   RX: m17Polarity (0 = Auto per-frame, 1 = Norm, 2 = Inv) */
    invertTxPhase = status->m17TxPol;
    invertRxPhase = (status->m17Polarity == 2u);
    #endif

    // Main FSM logic
    switch(status->opStatus)
    {
        case OFF:
            offState(status);
            break;

        case RX:
            rxState(status);
            break;

        case TX:
            txState(status);
            break;

        default:
            break;
    }

    // Led control logic
    switch(status->opStatus)
    {
        case RX:

            if(dataValid)
                platform_ledOn(GREEN);
            else
                platform_ledOff(GREEN);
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

void OpMode_M17::offState(rtxStatus_t *const status)
{
    radio_disableRtx();

    codec_stop(txAudioPath);
    audioPath_release(txAudioPath);

    if(startRx)
    {
        status->opStatus = RX;
        return;
    }

    if((status->txDisable == 0)
       && (platform_getPttStatus() || m17TxTestActive || rtx_consumeM17TxTest()))
    {
        if (!platform_getPttStatus() && !m17TxTestActive) {
            m17TxTestActive = true;
            m17TxTestFramesLeft = 45u; /* ~1.8s clean diagnostic burst */
        }
        startTx = true;
        status->opStatus = TX;
        return;
    }

    // Nothing to transmit after all (PTT already released or TX disabled in the
    // meantime): go back to RX, otherwise the receiver stays off.
    m17TxTestActive = false;
    startRx = true;

    // Sleep for 30ms if there is nothing else to do in order to prevent the
    // rtx thread looping endlessly and locking up all the other tasks
    sleepFor(0, 30);
}

void OpMode_M17::rxState(rtxStatus_t *const status)
{
    if(startRx)
    {
        demodulator.startBasebandSampling();

        radio_enableRx();

        startRx = false;
    }

#ifdef PLATFORM_HD2
    // The HD2 has no baseband input stream, so update() below never blocks.
    // Sleep here to keep the rtx thread from starving the other tasks.
    sleepFor(0, 30);
#endif

    bool newData = demodulator.update(invertRxPhase);
    bool lock    = demodulator.isLocked();
#ifdef PLATFORM_DM32UV
    /* Guard against busy-spin at THREAD_PRIO_RT if AF RX ever stops unexpectedly */
    if (!newData && !hrc7000_dm32_afrx_running())
        sleepFor(0, 20);
#endif

    // Reset frame decoder when transitioning from unlocked to locked state.
    if((lock == true) && (locked == false))
    {
        decoder.reset();
#ifdef PLATFORM_DM32UV
        m17AutoInv = false;
#endif
        locked = lock;
    }

    if(locked)
    {
        // Process new data
        if(newData)
        {
#ifdef PLATFORM_DM32UV
            auto softFrame = demodulator.getSoftFrame();
            if ((status->m17Polarity == 0u) && m17AutoInv)
            {
                for (auto &s : softFrame)
                    s = static_cast<int8_t>((s == -128) ? 127 : -s);
            }
            auto type      = decoder.decodeSoftFrame(softFrame);
            auto lsf       = decoder.getLsf();

            /* Auto-polarity fallback: in M17, Stream syncword (0xFF5D) is the
             * exact sign-inversion of LSF syncword (0x55F7). When RX Pol is
             * Auto (0) and the normal soft decode fails LSF validity, negate
             * all 192 soft symbols and latch auto-inversion for the call. */
            if ((status->m17Polarity == 0u) && (!lsf.valid()))
            {
                auto invSoft = softFrame;
                for (auto &s : invSoft)
                    s = static_cast<int8_t>((s == -128) ? 127 : -s);
                m17ProbeDec = decoder;
                auto invType = m17ProbeDec.decodeSoftFrame(invSoft);
                auto invLsf  = m17ProbeDec.getLsf();
                if (invLsf.valid())
                {
                    decoder    = m17ProbeDec;
                    type       = invType;
                    lsf        = invLsf;
                    m17AutoInv = !m17AutoInv;
                }
            }
#else
            frame_t frame = demodulator.getFrame();
            auto type     = decoder.decodeFrame(frame);
            auto lsf      = decoder.getLsf();
#endif
            status->lsfOk = lsf.valid();

            if(status->lsfOk)
            {
                dataValid = true;

                // Retrieve stream source and destination data
                Callsign dst = lsf.getDestination();
                Callsign src = lsf.getSource();
                strncpy(status->M17_dst, dst, 10);
                
                // Copy source callsign (may be overridden for extended callsigns)
                strncpy(status->M17_src, src, 10);

                // Retrieve extended callsign data
                streamType_t streamType = lsf.getType();

                if(streamType.fields.encType == ENCRYPTION_NONE)
                {
                    meta_t& meta = lsf.metadata();

                    switch(streamType.fields.encSubType)
                    {
                        case META_EXTD_CALLSIGN:
                        {
                            extendedCall = true;
                            Callsign exCall1(meta.extended_call_sign.call1);
                            Callsign exCall2(meta.extended_call_sign.call2);

                            // The source callsign only contains the last link when
                            // receiving extended callsign data: store the first
                            // extended callsign in M17_src.
                            strncpy(status->M17_src,  exCall1, 10);
                            strncpy(status->M17_refl, exCall2, 10);
                            strncpy(status->M17_link, src, 10);
                            break;
                        }
                        case META_TEXT:
                        {
                            metaText.addBlock(meta);
                            const char* txt = metaText.getText();
                            if(txt != nullptr)
                                strncpy(status->M17_meta_text, txt, sizeof(status->M17_meta_text) - 1);
                            break;
                        }
                        default:
                            // M17_src already set above
                            break;
                    }
                }
                // M17_src already set above for non-encrypted streams

                // Check CAN on RX, if enabled.
                // If check is disabled, force match to true.
                bool canMatch =  (streamType.fields.CAN == status->can)
                              || (status->canRxEn == false);

                // Check if the destination callsign of the incoming transmission
                // matches ours, our configured destination, a reflector, or
                // RX-all mode is enabled (default on DM-32UV so reflector
                // traffic with DST = "M17-XXX A" is never muted).
                bool callMatch = status->m17RxAll
                               || (Callsign(status->source_address) == dst)
                               || (Callsign(status->destination_address) == dst)
                               || (strncmp(static_cast<const char *>(dst), "M17-", 4) == 0)
                               || dst.isSpecial();

                // Open audio path only if CAN and callsign match
                uint8_t pthSts = audioPath_getStatus(rxAudioPath);
                if((pthSts == PATH_CLOSED) && (canMatch == true) && (callMatch == true))
                {
                    rxAudioPath = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_RX);
                    pthSts = audioPath_getStatus(rxAudioPath);
                }

                // Extract audio data and send to codec (mute corrupted noise frames)
                if((type == FrameType::STREAM) && (pthSts == PATH_OPEN))
                {
                    // (re)start codec2 module if not already up
                    if(codec_running() == false)
                        codec_startDecode(rxAudioPath);

                    if (decoder.lastStreamGood()) {
                        StreamFrame sf = decoder.getStreamFrame();
                        codec_pushFrame(sf.data(),     false);
                        codec_pushFrame(sf.data() + 8, false);
                    } else {
                        codec_pushFrame(m17Codec2Silence, false);
                        codec_pushFrame(m17Codec2Silence, false);
                    }
                }
            }
        }
    }

    locked = lock;

    // Leave RX only if TX is allowed: with the PTT held on a busy (BCL), timed
    // out (TOT) or RX-only channel the receiver has to keep running.
    if((status->txDisable == 0)
       && (platform_getPttStatus() || rtx_consumeM17TxTest()))
    {
        if (!platform_getPttStatus()) {
            m17TxTestActive = true;
            m17TxTestFramesLeft = 45u;
        }
        demodulator.stopBasebandSampling();
        locked = false;
        status->opStatus = OFF;
    }

    // Force invalidation of LSF data as soon as lock is lost (for whatever cause)
    if(locked == false)
    {
        status->lsfOk = false;
        dataValid     = false;
        extendedCall  = false;
        status->M17_meta_text[0] = '\0';
        status->M17_link[0] = '\0';
        status->M17_refl[0] = '\0';

        metaText.reset();
        codec_stop(rxAudioPath);
        audioPath_release(rxAudioPath);
    }
}

void OpMode_M17::txState(rtxStatus_t *const status)
{
    frame_t m17Frame;

    if(startTx)
    {
        startTx = false;

        LinkSetupFrame lsf;

        lsf.clear();
        lsf.setSource(status->source_address);

        Callsign dst(status->destination_address);
        if(!dst.isEmpty())
            lsf.setDestination(dst);

        streamType_t type;
        type.fields.dataMode = DATAMODE_STREAM;     // Stream
        type.fields.dataType = DATATYPE_VOICE;      // Voice data
        type.fields.CAN      = status->can;             // Channel access number

        lsf.setType(type);

        if(strlen(state.settings.M17_meta_text) > 0) {
            metaText.setText(state.settings.M17_meta_text);
            metaText.getNextBlock(lsf.metadata());
        }

        if(state.settings.gps_enabled) {
            lsf.setGnssData(&state.gps_data, GNSS_STATION_HANDHELD);
            gpsTimer = 0;
        }

        encoder.reset();
        encoder.encodeLsf(lsf, m17Frame);

        if (!m17TxTestActive) {
            txAudioPath = audioPath_request(SOURCE_MIC, SINK_MCU, PRIO_TX);
            codec_startEncode(txAudioPath);
#ifdef PLATFORM_DM32UV
            /* Wait until hd2mic_start() finishes configuring PCM bridge BEFORE
             * radio_enableTx() starts FM_PTT / 4FSK (eliminates AUDIO_BUFFER_CLR race). */
            for (int w = 0; (w < 35) && !hd2mic_isRunning(); ++w)
                delayMs(1);
#endif
        }
        radio_enableTx();
        if (radio_getStatus() != TX) {
            /* TX refused (e.g. out-of-band frequency, PLL unlocked, txDisable):
             * abort immediately so RED LED never sticks on without RF. */
            m17TxTestActive = false;
            codec_stop(txAudioPath);
            audioPath_release(txAudioPath);
            startRx = true;
            status->opStatus = OFF;
            sleepFor(0, 30);
            return;
        }

        modulator.invertPhase(invertTxPhase);
        if (!modulator.start()) {
            m17TxTestActive = false;
            radio_disableRtx();
            codec_stop(txAudioPath);
            audioPath_release(txAudioPath);
            startRx = true;
            status->opStatus = OFF;
            sleepFor(0, 30);
            return;
        }
        modulator.sendPreamble();
        modulator.sendFrame(m17Frame);
    }
    payload_t dataFrame;
    bool      lastFrame = false;

    if (m17TxTestActive) {
        /* Clean diagnostic burst: valid Codec2 silence frames, zero mic/codec dependency */
        memcpy(dataFrame.data(),     m17Codec2Silence, 8);
        memcpy(dataFrame.data() + 8, m17Codec2Silence, 8);
        if (m17TxTestFramesLeft > 0u)
            m17TxTestFramesLeft--;
        if (m17TxTestFramesLeft == 0u) {
            lastFrame = true;
            m17TxTestActive = false;
            startRx = true;
            status->opStatus = OFF;
        }
    } else {
        /* Wait up to 38 ms for two 8-byte Codec2 speech frames; if Codec2 lags,
         * substitute clean silence rather than starving the 4FSK modulator. */
        bool got1 = false, got2 = false;
        long long deadline = getTick() + 38;
        while (!got1 && (getTick() < deadline)) {
            if (codec_popFrame(dataFrame.data(), false) == 0)
                got1 = true;
            else
                sleepFor(0, 2);
        }
        if (!got1)
            memcpy(dataFrame.data(), m17Codec2Silence, 8);

        while (!got2 && (getTick() < deadline)) {
            if (codec_popFrame(dataFrame.data() + 8, false) == 0)
                got2 = true;
            else
                sleepFor(0, 2);
        }
        if (!got2)
            memcpy(dataFrame.data() + 8, m17Codec2Silence, 8);

        if((platform_getPttStatus() == false) || (status->txDisable != 0)
           || (state.devStatus != RUNNING))
        {
            lastFrame = true;
            startRx   = true;
            status->opStatus = OFF;
        }
    }

    encoder.encodeStreamFrame(dataFrame, m17Frame, lastFrame);
    modulator.sendFrame(m17Frame);

    // After encoding a stream frame the encoder advances its LICH counter.
    // When it wraps back to zero a new superframe begins and the encoder
    // will accept an updated LSF.  Schedule the next meta-text block or
    // GPS update at this boundary so the new data is transmitted during
    // the upcoming superframe.
    if(encoder.superframeBoundary())
    {
        if(strlen(state.settings.M17_meta_text) > 0) {
            auto lsf = encoder.getCurrentLsf();
            metaText.getNextBlock(lsf.metadata());
            encoder.updateLsfData(lsf);
        }

        if(state.settings.gps_enabled) {
            gpsTimer++;

            if(gpsTimer >= GPS_UPDATE_TICKS) {
                auto lsf = encoder.getCurrentLsf();
                lsf.setGnssData(&state.gps_data, GNSS_STATION_HANDHELD);
                encoder.updateLsfData(lsf);
                gpsTimer = 0;
            }
        }
    }

    if(lastFrame)
    {
        encoder.encodeEotFrame(m17Frame);
        modulator.sendFrame(m17Frame);
        modulator.stop();
    }
}

bool OpMode_M17::compareCallsigns(const std::string& localCs,
                                  const std::string& incomingCs)
{
    if((incomingCs == "ALL") || (incomingCs == "INFO") || (incomingCs == "ECHO"))
        return true;

    std::string truncatedLocal(localCs);
    std::string truncatedIncoming(incomingCs);

    int slashPos = localCs.find_first_of('/');
    if(slashPos <= 2)
        truncatedLocal = localCs.substr(slashPos + 1);

    slashPos = incomingCs.find_first_of('/');
    if(slashPos <= 2)
        truncatedIncoming = incomingCs.substr(slashPos + 1);

    if(truncatedLocal == truncatedIncoming)
        return true;

    return false;
}
