/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "interfaces/radio.h"
#include "core/state.h"
#include "rtx/OpMode_FM.hpp"
#include "rtx/rtx.h"

#if defined(PLATFORM_TTWRPLUS)
#include "drivers/baseband/AT1846S.h"
#endif

#if defined(PLATFORM_DM32UV)
#include "drivers/baseband/hrc7000_dm32.h"
#include "protocols/APRS/aprs.h"
#include "drivers/baseband/afcap_diag.h"

static aprsDemod_t fmAprsDemod;
static bool fmAprsDemodInited = false;
static uint32_t fmAprsHalves = 0u;

static void onFmAprsPacket(const aprsPacket_t *pkt, void *ctx)
{
    (void)ctx;
    aprs_rxLogPush(pkt, getTick());
}

#endif

/**
 * \internal
 * On MD-UV3x0 radios the volume knob does not regulate the amplitude of the
 * analog signal towards the audio amplifier but it rather serves to provide a
 * digital value to be fed into the HR_C6000 lineout DAC gain. We thus have to
 * provide the helper function below to keep the real volume level consistent
 * with the knob position.
 */
#if defined(PLATFORM_TTWRPLUS)
void _setVolume()
{
    static uint8_t oldVolume = 0xFF;
    uint8_t volume = platform_getVolumeLevel();

    if(volume == oldVolume)
        return;

    // AT1846S volume control is 4 bit
    AT1846S::instance().setRxAudioGain(volume / 16, volume / 16);
    oldVolume = volume;
}
#endif

OpMode_FM::OpMode_FM() : rfSqlOpen(false), sqlOpen(false), enterRx(true)
{
}

OpMode_FM::~OpMode_FM()
{
}

void OpMode_FM::enable()
{
    // When starting, close squelch and prepare for entering in RX mode.
    rfSqlOpen = false;
    sqlOpen   = false;
    enterRx   = true;
}

void OpMode_FM::disable()
{
    // Clean shutdown.
    platform_ledOff(GREEN);
    platform_ledOff(RED);
    audioPath_release(rxAudioPath);
    audioPath_release(txAudioPath);
    radio_disableRtx();
    rfSqlOpen = false;
    sqlOpen   = false;
    enterRx   = false;
}

void OpMode_FM::update(rtxStatus_t *const status, const bool newCfg)
{
    (void) newCfg;

    #if defined(PLATFORM_TTWRPLUS)
    // Set output volume by changing the HR_C6000 DAC gain
    _setVolume();
    #endif

    // RX logic
    if(status->opStatus == RX)
    {
        // RF squelch mechanism
        if (status->monitorEn)
        {
            rfSqlOpen = true;
        }
        else
        {
        #ifdef CONFIG_RTX_RF_SQUELCH
            rfSqlOpen = radio_checkRxRfSquelch();
        #else
            rfSqlOpen = checkRxSquelch(status);
        #endif
        }

        // Local flags for current RF and tone squelch status
        bool rfSql   = ((status->rxToneEn == 0) || status->monitorEn) && (rfSqlOpen == true);
        bool toneSql = ((status->rxToneEn == 1) && !status->monitorEn
                        && rfSqlOpen && radio_checkRxDigitalSquelch());

        // Audio control
        if((sqlOpen == false) && (rfSql || toneSql))
        {
            rxAudioPath = audioPath_request(SOURCE_RTX, SINK_SPK, PRIO_RX);
            if(rxAudioPath > 0) sqlOpen = true;
        }

        if((sqlOpen == true) && (rfSql == false) && (toneSql == false))
        {
            audioPath_release(rxAudioPath);
            sqlOpen = false;
        }
    }
    else if((status->opStatus == OFF) && enterRx)
    {
        radio_disableRtx();

        radio_enableRx();
        status->opStatus = RX;
        enterRx = false;
    }

    // TX logic
    if(platform_getPttStatus() && (status->opStatus != TX) &&
                                  (status->txDisable == 0) &&
                                  (state.devStatus == RUNNING))
    {
        audioPath_release(rxAudioPath);
        radio_disableRtx();

        txAudioPath = audioPath_request(SOURCE_MIC, SINK_RTX, PRIO_TX);
        radio_enableTx();

        if(radio_getStatus() == TX)
        {
            status->opStatus = TX;
        }
        else
        {
            audioPath_release(txAudioPath);
            status->opStatus = OFF;
            enterRx = true;
        }
    }

    if((!platform_getPttStatus() || (status->txDisable != 0)
        || (state.devStatus != RUNNING)) && (status->opStatus == TX))
    {
        audioPath_release(txAudioPath);
        radio_disableRtx();

        status->opStatus = OFF;
        enterRx = true;
        sqlOpen = false;  // Force squelch to be redetected.
    }

    // Led control logic
    switch(status->opStatus)
    {
        case RX:
            if((status->rxToneEn == 1) && rfSqlOpen && radio_checkRxDigitalSquelch())
            {
                platform_ledOn(GREEN);  // Red + green LEDs ("orange"): tone squelch open
                platform_ledOn(RED);
            }
            else if(rfSqlOpen)
            {
                platform_ledOn(GREEN);  // Green LED only: RF squelch open
                platform_ledOff(RED);
            }
            else
            {
                platform_ledOff(GREEN);
                platform_ledOff(RED);
            }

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

    // Sleep thread for 30ms for 33Hz update rate (or 20ms when draining 8 kHz APRS RX)
#if defined(PLATFORM_DM32UV)
    if ((status->opStatus == RX) && status->aprsEn && hrc7000_dm32_afrx_running())
    {
        if (!fmAprsDemodInited) {
            aprs_demodInit(&fmAprsDemod, onFmAprsPacket, nullptr);
            fmAprsDemodInited = true;
        }
        int16_t pcm[256];
        uint16_t lastLvl = 0u;
        for (int pass = 0; pass < 4; ++pass) {
            size_t n = hrc7000_dm32_afrx_read(pcm, 256u, 0u);
            if (n == 0u)
                break;
            int32_t sum = 0;
            for (size_t i = 0; i < n; ++i)
                sum += pcm[i];
            int32_t mean = sum / static_cast<int32_t>(n);
            uint32_t acc = 0u;
            for (size_t i = 0; i < n; ++i) {
                int32_t d = static_cast<int32_t>(pcm[i]) - mean;
                acc += static_cast<uint32_t>((d < 0) ? -d : d);
            }
            lastLvl = static_cast<uint16_t>(acc / static_cast<uint32_t>(n));
            fmAprsHalves++;
            aprs_demodFeed(&fmAprsDemod, pcm, n);
            afcap_push(pcm, n);
        }
        /* Diagnóstico (solo builds DIAG_AFCAP): volcado 1.5 s después de
         * detectar flags HDLC de un preámbulo. */
        static uint32_t lastFlags = 0u;
        if (fmAprsDemod.flagCount != lastFlags) {
            lastFlags = fmAprsDemod.flagCount;
            afcap_arm('A', 1500u);
        }
        afcap_setCounters(fmAprsDemod.flagCount, fmAprsDemod.crcErrors,
                          fmAprsDemod.decodedCount);
        afcap_service();
        aprs_rxStatsUpdate(fmAprsHalves, fmAprsDemod.flagCount,
                           fmAprsDemod.crcErrors, lastLvl);
        sleepFor(0u, 15u);
        return;
    }
#endif
    sleepFor(0u, 30u);
}

bool OpMode_FM::rxSquelchOpen()
{
    return sqlOpen;
}

bool OpMode_FM::checkRxSquelch(const rtxStatus_t *const status)
{
    // This turns squelch (0 to 15) into RSSI (-127.0dbm to -61dbm)
    rssi_t squelch = -127 + (status->sqlLevel * 66) / 15;
    rssi_t rssi    = rtx_getRssi();

    // Provide a bit of hysteresis, only change state if the RSSI has
    // moved more than 1dBm on either side of the current squelch setting.
    if((rfSqlOpen == false) && (rssi > (squelch + 1))) return true;
    if((rfSqlOpen == true)  && (rssi < (squelch - 1))) return false;

    return rfSqlOpen;
}
