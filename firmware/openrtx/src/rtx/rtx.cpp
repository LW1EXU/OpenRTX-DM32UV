/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/radio.h"
#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "hwconfig.h"
#include <string.h>
#include "rtx/rtx.h"
#include "core/sysdiag.h"
#include "rtx/OpMode_FM.hpp"
#include "rtx/OpMode_M17.hpp"
#ifdef CONFIG_DSTAR
#include "rtx/OpMode_DSTAR.hpp"
#endif
#include "core/state.h"
#include "core/utils.h"
#include "protocols/APRS/aprs.h"

#ifdef PLATFORM_DM32UV
#include "drivers/baseband/hrc7000_dm32.h"
extern "C" {
void radio_dm32uv_rxSleep(bool sleep);
bool radio_dm32uv_aprsTxBits(uint32_t hz, uint32_t powerMw, uint16_t carrierMs,
                             const uint8_t *nrziBits, size_t nbits);
bool radio_dm32uv_aprsTxFmRam(uint32_t hz, uint32_t powerMw, uint16_t carrierMs,
                              const uint8_t *frame, size_t flen,
                              uint16_t preambleFlags, uint16_t tailFlags);
bool radio_dm32uv_isAmActive(void);
void dm32uv_playRogerBeep(void);
void dm32uv_playAlertBeep(void);
}
#endif

static pthread_mutex_t   *cfgMutex;     // Mutex for incoming config messages
static const rtxStatus_t *newCnf;       // Pointer for incoming config messages
static rtxStatus_t        rtxStatus;    // RTX driver status
static rssi_t             rssi;         // Current RSSI in dBm
static bool               reinitFilter; // Flag for RSSI filter re-initialisation

static OpMode  *currMode;               // Pointer to currently active opMode handler
static OpMode     noMode;               // Empty opMode handler for opmode::NONE
static OpMode_FM  fmMode;               // FM mode handler
#ifdef CONFIG_M17
static OpMode_M17 m17Mode;              // M17 mode handler
#endif
#ifdef CONFIG_DSTAR
static OpMode_DSTAR dstarMode;          // D-Star mode handler
#endif

/* --- Dual Watch state --- */
static bool      dwEnabled    = false;
static channel_t dwVfo[2];
static uint8_t   dwUserVfo    = 0;
static uint8_t   dwCurVfo     = 0;
static long long dwNextSwitch = 0;
static long long dwHoldUntil  = 0;
static bool      dwHolding    = false;

/* --- APRS one-shot beacon request --- */
static volatile bool aprsBeaconPending = false;

/* --- RX Power Save state (FM idle sleep cycling) --- */
static long long rxIdleSince = 0;
static long long rxSaveNext  = 0;
static bool      rxSaveAsleep = false;

/* --- TOT / BCL / Roger Beep runtime state --- */
static bool      userTxDisable = false;
static bool      totLocked     = false;
static bool      bclLocked     = false;
static long long txStartMs     = 0;
static uint8_t   prevOpStatus  = OFF;

static void applyChannelToStatus(rtxStatus_t *st, const channel_t *ch)
{
    st->opMode      = ch->mode;
    st->bandwidth   = ch->bandwidth;
    st->rxFrequency = ch->rx_frequency;
    st->txFrequency = ch->tx_frequency;
    st->txPower     = ch->power;
    st->rxToneEn    = (ch->mode == OPMODE_FM) ? ch->fm.rxToneEn : 0;
    st->rxTone      = ctcss_tone[ch->fm.rxTone];
    st->txToneEn    = (ch->mode == OPMODE_FM) ? ch->fm.txToneEn : 0;
    st->txTone      = ctcss_tone[ch->fm.txTone];
    st->txDisable   = ch->rx_only ? 1 : 0;
}

static void switchOpModeIfNeeded()
{
    if (rtxStatus.opMode != OPMODE_FM) {
        rtxStatus.txToneEn = 0;
        rtxStatus.rxToneEn = 0;
    }

    if (currMode->getID() != rtxStatus.opMode) {
        radio_setOpmode(static_cast<enum opmode>(rtxStatus.opMode));

        currMode->disable();
        rtxStatus.opStatus = OFF;
        /* The old mode cannot clear its "call in progress" flags any more:
         * left set they held dual watch, BCL and the RX indicator forever. */
        rtxStatus.lsfOk   = false;
        rtxStatus.dstarOk = false;

        switch (rtxStatus.opMode) {
            case OPMODE_NONE:  currMode = &noMode;    break;
            case OPMODE_FM:    currMode = &fmMode;    break;
            #ifdef CONFIG_M17
            case OPMODE_M17:   currMode = &m17Mode;   break;
            #endif
            #ifdef CONFIG_DSTAR
            case OPMODE_DSTAR: currMode = &dstarMode; break;
            #endif
            default:           currMode = &noMode;    break;
        }

        currMode->enable();
    }

    radio_updateConfiguration();
}

#ifndef PLATFORM_DM32UV
static void aprsDummySink(const int16_t *samples, size_t nsamples, void *ctx)
{
    (void)samples;
    (void)nsamples;
    (void)ctx;
}
#endif

static void runAprsBeacon()
{
    aprsBeaconPending = false;

    char call[10];
    char comment[21];
    uint32_t freq;
    uint8_t ssid;
    uint16_t txDelayMs;
    gps_t gpsSnap;
    uint32_t txPower;

    pthread_mutex_lock(&state_mutex);
    strncpy(call, state.settings.callsign, sizeof(call) - 1);
    call[sizeof(call) - 1] = '\0';
    strncpy(comment, state.settings.aprs_comment, sizeof(comment) - 1);
    comment[sizeof(comment) - 1] = '\0';
    freq = state.settings.aprs_freq;
    ssid = state.settings.aprs_ssid;
    txDelayMs = state.settings.aprs_tx_delay_ms;
    gpsSnap = state.gps_data;
    txPower = state.channel.power;
    bool ddsEngine = state.settings.aprs_tx_engine != 0;
    pthread_mutex_unlock(&state_mutex);

    if (freq == 0u)
        freq = 144930000u;

    uint16_t preambleFlags = aprs_txDelayToFlags(txDelayMs);

    char info[120];
    if (aprs_formatBeaconInfo(info, sizeof(info), &gpsSnap, comment) == 0u)
        return;

    uint8_t frame[APRS_MAX_FRAME_LEN];
    size_t flen = aprs_buildAx25Ui(frame, sizeof(frame), call, ssid,
                                   "APORTX", 0u, "WIDE1", 1u, info);
    if (flen == 0u)
        return;

#ifdef PLATFORM_DM32UV
    static uint8_t nrziBuf[640];
    size_t nbits = 0u;
    if (ddsEngine) {
        nbits = aprs_encodeNrziBits(frame, flen, preambleFlags, 6u,
                                    nrziBuf, sizeof(nrziBuf) * 8u);
        if (nbits == 0u)
            return;
    }

    currMode->disable();
    rtxStatus.opStatus = OFF;

    platform_ledOff(GREEN);
    platform_ledOn(RED);
    /* 40 ms clean carrier settle + HDLC preamble flags + stuffed AX.25 frame */
    if (ddsEngine)
        radio_dm32uv_aprsTxBits(freq, txPower, 40u, nrziBuf, nbits);
    else
        radio_dm32uv_aprsTxFmRam(freq, txPower, 40u, frame, flen,
                                 preambleFlags, 6u);
    platform_ledOff(RED);

    /* Restore normal opMode and RX */
    radio_setOpmode(static_cast<enum opmode>(rtxStatus.opMode));
    currMode->enable();
    radio_updateConfiguration();
#else
    /* On Linux emulator, exercise modulator offline so UI action is verified */
    aprs_modulateBell202(frame, flen, preambleFlags, 4u, aprsDummySink, nullptr);
#endif
}

void rtx_init(pthread_mutex_t *m)
{
    cfgMutex = m;
    newCnf   = NULL;

    memset(&rtxStatus, 0, sizeof(rtxStatus));
    rtxStatus.opMode        = OPMODE_NONE;
    rtxStatus.bandwidth     = BW_25;
    rtxStatus.txDisable     = 0;
    rtxStatus.opStatus      = OFF;
    rtxStatus.rxFrequency   = 430000000;
    rtxStatus.txFrequency   = 430000000;
    rtxStatus.txPower       = 1000;
    rtxStatus.sqlLevel      = 4;
    rtxStatus.micGain       = 24;
    rtxStatus.m17RxAll      = true;
    currMode = &noMode;

    dwEnabled    = false;
    dwUserVfo    = 0;
    dwCurVfo     = 0;
    dwNextSwitch = 0;
    dwHoldUntil  = 0;
    dwHolding    = false;
    rxIdleSince  = 0;
    rxSaveNext   = 0;
    rxSaveAsleep = false;
    userTxDisable = false;
    totLocked     = false;
    bclLocked     = false;
    txStartMs     = 0;
    prevOpStatus  = OFF;

    radio_init(&rtxStatus);
    radio_updateConfiguration();

    rssi         = radio_getRssi();
    reinitFilter = false;
}

void rtx_terminate()
{
    rtxStatus.opStatus = OFF;
    rtxStatus.opMode   = OPMODE_NONE;
    currMode->disable();
    radio_terminate();
}

void rtx_configure(const rtxStatus_t *cfg)
{
    pthread_mutex_lock(cfgMutex);
    newCnf = cfg;
    pthread_mutex_unlock(cfgMutex);
}

void rtx_configureDualWatch(bool enable, const channel_t *vfoA,
                            const channel_t *vfoB, uint8_t activeVfo)
{
    pthread_mutex_lock(cfgMutex);
    dwEnabled = enable;
    if (vfoA != NULL)
        dwVfo[0] = *vfoA;
    if (vfoB != NULL)
        dwVfo[1] = *vfoB;
    dwUserVfo = (activeVfo != 0u) ? 1u : 0u;
    if (!enable) {
        dwCurVfo  = dwUserVfo;
        dwHolding = false;
    }
    pthread_mutex_unlock(cfgMutex);
}

uint8_t rtx_getDualWatchRxVfo()
{
    return dwCurVfo;
}

bool rtx_isDualWatchHolding()
{
    return dwHolding;
}

static volatile bool m17TxTestPending = false;

void rtx_requestAprsBeacon()
{
    aprsBeaconPending = true;
}

void rtx_requestM17TxTest()
{
    m17TxTestPending = true;
}

bool rtx_consumeM17TxTest()
{
    if (!m17TxTestPending)
        return false;
    m17TxTestPending = false;
    return true;
}

rtxStatus_t rtx_getCurrentStatus()
{
    return rtxStatus;
}

static void rtx_taskBody();

void rtx_task()
{
#if defined(DM32UV_DIAG_AFCAP)
    long long t0 = getTick();
    rtx_taskBody();
    sysdiag_rtxLoop((uint32_t)(getTick() - t0) * 1000u);
    sysdiag_note(rtxStatus.opMode, rtxStatus.opStatus);
#else
    rtx_taskBody();
#endif
}

static void rtx_taskBody()
{
    long long now = getTick();

    // Handle one-shot APRS beacon transmission when idle
    if (aprsBeaconPending && (rtxStatus.opStatus != TX) && !platform_getPttStatus()) {
        runAprsBeacon();
    }

    // Check if there is a pending new configuration and, in case, read it.
    bool reconfigure = false;
    if (pthread_mutex_trylock(cfgMutex) == 0) {
        if (newCnf != NULL) {
            uint8_t tmp = rtxStatus.opStatus;
            memcpy(&rtxStatus, newCnf, sizeof(rtxStatus_t));
            rtxStatus.opStatus = tmp;
            userTxDisable = (newCnf->txDisable != 0u);

            reconfigure = true;
            newCnf = NULL;
            dwCurVfo = dwUserVfo;
            dwNextSwitch = now + 200;
            rxIdleSince = now;
        }
        pthread_mutex_unlock(cfgMutex);
    }

    // TOT (Time-Out Timer) & BCL (Busy Channel Lockout) across all 3 modes
    bool pttNow = platform_getPttStatus();
    if (!pttNow) {
        totLocked = false;
        bclLocked = false;
        txStartMs = 0;
    } else {
        if (rtxStatus.opStatus == TX) {
            if (txStartMs == 0)
                txStartMs = now;
            static const uint32_t totSecTbl[6] = { 0u, 30u, 60u, 120u, 180u, 300u };
            uint8_t ti = (rtxStatus.totIdx <= 5u) ? rtxStatus.totIdx : 4u;
            uint32_t totSec = totSecTbl[ti];
            if ((totSec > 0u) && !totLocked
                && ((now - txStartMs) >= (long long)totSec * 1000LL)) {
                totLocked = true;
#ifdef PLATFORM_DM32UV
                dm32uv_playAlertBeep();
#endif
            }
        } else if ((rtxStatus.opStatus == RX) && rtxStatus.bclEn && !bclLocked) {
            bool busy = currMode->rxSquelchOpen() || rtxStatus.lsfOk || rtxStatus.dstarOk;
            if (busy) {
                bclLocked = true;
#ifdef PLATFORM_DM32UV
                dm32uv_playAlertBeep();
#endif
            }
        }
    }
    rtxStatus.totTripped = totLocked;
    rtxStatus.bclBlocked = bclLocked;
    rtxStatus.txDisable  = (userTxDisable || totLocked || bclLocked) ? 1u : 0u;
#ifdef PLATFORM_DM32UV
    rtxStatus.amActive   = radio_dm32uv_isAmActive();
#else
    rtxStatus.amActive   = (rtxStatus.opMode == OPMODE_FM)
                         && ((rtxStatus.amRxMode == 2u)
                             || ((rtxStatus.amRxMode == 0u)
                                 && (rtxStatus.rxFrequency >= 108000000u)
                                 && (rtxStatus.rxFrequency < 136000000u)));
#endif

    if (reconfigure) {
        switchOpModeIfNeeded();
    }

    // Dual Watch time-sliced RX scanning between VFO A and VFO B
    if (dwEnabled && (rtxStatus.opStatus != TX)) {
        bool ptt = platform_getPttStatus();
        bool rxActive = currMode->rxSquelchOpen() || rtxStatus.lsfOk || rtxStatus.dstarOk;

        if (ptt) {
            uint8_t txVfo = dwHolding ? dwCurVfo : dwUserVfo;
            if (dwCurVfo != txVfo) {
                dwCurVfo = txVfo;
                applyChannelToStatus(&rtxStatus, &dwVfo[dwCurVfo]);
                switchOpModeIfNeeded();
                reconfigure = true;
            }
            dwHoldUntil = now + 4000;
        } else if (rxActive) {
            dwHolding = true;
            dwHoldUntil = now + 4000;
        } else {
            if (dwHolding && (now >= dwHoldUntil)) {
                dwHolding = false;
            }
            if (!dwHolding && (now >= dwNextSwitch)) {
                dwCurVfo ^= 1u;
                applyChannelToStatus(&rtxStatus, &dwVfo[dwCurVfo]);
                switchOpModeIfNeeded();
                reconfigure = true;
                /* Give digital modes enough dwell time to acquire syncword */
                long long dwell = (dwVfo[dwCurVfo].mode == OPMODE_FM) ? 180 : 380;
                dwNextSwitch = now + dwell;
            }
        }
    } else {
        dwHolding = false;
    }

#ifdef PLATFORM_DM32UV
    // Optional FM RX power saving (fd6818_rx_sleep) when idle and not Dual Watching or APRS RX
    if (!dwEnabled && !rtxStatus.aprsEn && (rtxStatus.opMode == OPMODE_FM)
        && (rtxStatus.opStatus == RX) && (rtxStatus.rxSave > 0u)
        && !rtxStatus.monitorEn && !platform_getPttStatus()) {
        if (currMode->rxSquelchOpen()) {
            rxIdleSince = now;
            if (rxSaveAsleep) {
                radio_dm32uv_rxSleep(false);
                rxSaveAsleep = false;
            }
        } else if ((now - rxIdleSince) > 2000) {
            if (now >= rxSaveNext) {
                rxSaveAsleep = !rxSaveAsleep;
                radio_dm32uv_rxSleep(rxSaveAsleep);
                long long sleepMs = (rtxStatus.rxSave == 1u) ? 120 : 240;
                rxSaveNext = now + (rxSaveAsleep ? sleepMs : 90);
            }
        }
    } else if (rxSaveAsleep) {
        radio_dm32uv_rxSleep(false);
        rxSaveAsleep = false;
    }
#endif

    // RSSI update block, run only when radio is in RX mode and awake.
    if ((rtxStatus.opStatus == RX) && !rxSaveAsleep) {
        if (!reconfigure) {
            if (!reinitFilter) {
                int32_t filt_rssi = radio_getRssi() * 0xBD70
                                  + rssi            * 0x428F;
                rssi = (filt_rssi + 32768) >> 16;
            } else {
                rssi = radio_getRssi();
                reinitFilter = false;
            }
        }
    } else {
        reinitFilter = true;
    }

    if (rxSaveAsleep) {
        sleepFor(0u, 30u);
        return;
    }

    currMode->update(&rtxStatus, reconfigure);

    // Optional Roger Beep on clean TX -> RX/OFF transition
    if ((prevOpStatus == TX) && (rtxStatus.opStatus != TX)) {
        if (rtxStatus.rogerBeep && !totLocked) {
#ifdef PLATFORM_DM32UV
            dm32uv_playRogerBeep();
#endif
        }
        txStartMs = 0;
    }
    prevOpStatus = rtxStatus.opStatus;
}

rssi_t rtx_getRssi()
{
    return rssi;
}

bool rtx_rxSquelchOpen()
{
    return currMode->rxSquelchOpen();
}
