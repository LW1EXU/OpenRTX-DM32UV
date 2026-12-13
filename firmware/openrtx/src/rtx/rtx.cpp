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
#include <stdio.h>
#include "rtx/rtx.h"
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
bool radio_dm32uv_isAmActive(void);
bool platform_dm32uv_takeCmd(char *out, size_t n);
void platform_dm32uv_benchPtt(uint32_t ms);
void dstar_bench_setTone(uint16_t hz);
int dstar_bench_report(char *out, size_t n);
extern volatile uint8_t   dbg_uiStage;
extern volatile long long dbg_uiTick;
extern volatile uint8_t   dbg_mainStage;
extern volatile long long dbg_mainTick;
void dm32_dbg_puts(const char *s);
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
    size_t nbits = aprs_encodeNrziBits(frame, flen, preambleFlags, 6u,
                                       nrziBuf, sizeof(nrziBuf) * 8u);
    if (nbits == 0u)
        return;

    currMode->disable();
    rtxStatus.opStatus = OFF;

    platform_ledOff(GREEN);
    platform_ledOn(RED);
    /* 40 ms clean carrier settle + HDLC preamble flags + stuffed AX.25 frame */
    radio_dm32uv_aprsTxBits(freq, txPower, 40u, nrziBuf, nbits);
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

#ifdef PLATFORM_DM32UV
/* --- Banco APRS por cable ---------------------------------------------------
 * Orden (una línea de texto por el cable de programación):
 *   TX [n=<seq>] [f=<Hz>] [p=<mW>] [g1=<0-127>] [g2=<0-127>] [pre=<flags>]
 *      [tail=<flags>] [car=<ms>] [len=<chars extra>]
 *   PING
 * Transmite UN paquete de estado APRS ">BANCO #<seq> ..." sin ruta de
 * digipeater, y responde "BANCO ..." con las estadísticas del TX.
 * Límites: solo 144-148 / 420-450 MHz (lo controla el driver), potencia <= 1 W,
 * preámbulo <= 120 flags, cola <= 60 flags, portadora <= 500 ms. */
typedef struct {
    uint32_t bitsSent;
    uint32_t maxLateUs;
    uint32_t lateBits;
    uint32_t durationMs;
    bool aborted;
} aprsTxStats_t;
extern "C" bool radio_dm32uv_aprsTxBitsEx(uint32_t hz, uint32_t powerMw,
                                          uint16_t carrierMs,
                                          const uint8_t *nrziBits, size_t nbits,
                                          uint8_t gain1200, uint8_t gain2200,
                                          aprsTxStats_t *st);

static uint32_t benchParam(const char *cmd, const char *key, uint32_t def)
{
    size_t kl = strlen(key);
    const char *p = cmd;
    while ((p = strstr(p, key)) != nullptr) {
        bool startOk = (p == cmd) || (p[-1] == ' ');
        if (startOk && (p[kl] == '=')) {
            const char *v = p + kl + 1;
            if ((*v < '0') || (*v > '9'))
                return def;
            uint32_t x = 0;
            while ((*v >= '0') && (*v <= '9'))
                x = x * 10u + static_cast<uint32_t>(*v++ - '0');
            return x;
        }
        p += kl;
    }
    return def;
}

static uint32_t benchSeq = 0;

static void runBench(const char *cmd)
{
    char reply[320];
    if (strncmp(cmd, "PING", 4) == 0) {
        dm32_dbg_puts("\nBANCO PONG\n");
        return;
    }
    if (strncmp(cmd, "DS", 2) == 0 && (cmd[2] == '\0' || cmd[2] == ' ')) {
        /* Estadísticas D-Star RX desde el último pedido (y se reinician) */
        int l = snprintf(reply, sizeof(reply), "\nBANCO DS ");
        dstar_bench_report(reply + l, sizeof(reply) - (size_t)l - 2u);
        strcat(reply, "\n");
        dm32_dbg_puts(reply);
        return;
    }
    if (strncmp(cmd, "EST", 3) == 0) {
        /* Dónde está cada hilo y hace cuánto dio su última vuelta */
        long long now = getTick();
        snprintf(reply, sizeof(reply),
                 "\nBANCO EST ui=%u hace=%lums main=%u hace=%lums modo=%u estado=%u\n",
                 (unsigned)dbg_uiStage, (unsigned long)(now - dbg_uiTick),
                 (unsigned)dbg_mainStage, (unsigned long)(now - dbg_mainTick),
                 (unsigned)rtxStatus.opMode, (unsigned)rtxStatus.opStatus);
        dm32_dbg_puts(reply);
        return;
    }
    if (strncmp(cmd, "DTX", 3) == 0) {
        /* TX D-Star por el canal actual con tono de prueba: PTT virtual */
        if (rtxStatus.opMode != OPMODE_DSTAR) {
            dm32_dbg_puts("\nBANCO ERR el canal no es D-Star\n");
            return;
        }
        uint32_t secs = benchParam(cmd, "s", 5u);
        uint32_t tone = benchParam(cmd, "tone", 1000u);
        if (secs < 1u)  secs = 1u;
        if (secs > 15u) secs = 15u;
        if (tone > 3500u) tone = 3500u;
        dstar_bench_setTone(static_cast<uint16_t>(tone));
        platform_dm32uv_benchPtt(secs * 1000u);
        snprintf(reply, sizeof(reply), "\nBANCO DTX s=%lu tone=%lu f=%lu\n",
                 (unsigned long)secs, (unsigned long)tone,
                 (unsigned long)rtxStatus.txFrequency);
        dm32_dbg_puts(reply);
        return;
    }
    if (strncmp(cmd, "TX", 2) != 0) {
        dm32_dbg_puts("\nBANCO ERR orden desconocida\n");
        return;
    }

    char call[10];
    uint8_t ssid;
    pthread_mutex_lock(&state_mutex);
    strncpy(call, state.settings.callsign, sizeof(call) - 1);
    call[sizeof(call) - 1] = '\0';
    ssid = state.settings.aprs_ssid;
    pthread_mutex_unlock(&state_mutex);
    if (call[0] == '\0') {
        dm32_dbg_puts("\nBANCO ERR sin indicativo\n");
        return;
    }

    uint32_t seq  = benchParam(cmd, "n", benchSeq + 1u);
    uint32_t freq = benchParam(cmd, "f", 144390000u);
    uint32_t pw   = benchParam(cmd, "p", 100u);
    uint32_t g1   = benchParam(cmd, "g1", 32u);
    uint32_t g2   = benchParam(cmd, "g2", 32u);
    uint32_t pre  = benchParam(cmd, "pre", 30u);
    uint32_t tail = benchParam(cmd, "tail", 6u);
    uint32_t car  = benchParam(cmd, "car", 40u);
    uint32_t extra = benchParam(cmd, "len", 0u);
    benchSeq = seq;
    if (pw > 1000u)  pw = 1000u;
    if (g1 > 127u)   g1 = 127u;
    if (g2 > 127u)   g2 = 127u;
    if (pre < 1u)    pre = 1u;
    if (pre > 120u)  pre = 120u;
    if (tail < 1u)   tail = 1u;
    if (tail > 60u)  tail = 60u;
    if (car > 500u)  car = 500u;
    if (extra > 60u) extra = 60u;

    char info[120];
    int il = snprintf(info, sizeof(info), ">BANCO #%03lu g%lu/%lu pre%lu t%lu ",
                      (unsigned long)seq, (unsigned long)g1, (unsigned long)g2,
                      (unsigned long)pre, (unsigned long)tail);
    for (uint32_t i = 0; (i < extra) && (il < (int)sizeof(info) - 2); ++i)
        info[il++] = static_cast<char>('A' + (i % 26u));
    info[il++] = '!';
    info[il] = '\0';

    uint8_t frame[APRS_MAX_FRAME_LEN];
    size_t flen = aprs_buildAx25Ui(frame, sizeof(frame), call, ssid,
                                   "APORTX", 0u, "", 0u, info);
    if (flen == 0u) {
        dm32_dbg_puts("\nBANCO ERR trama\n");
        return;
    }
    static uint8_t benchBits[640];
    size_t nbits = aprs_encodeNrziBits(frame, flen, static_cast<uint16_t>(pre),
                                       static_cast<uint16_t>(tail),
                                       benchBits, sizeof(benchBits) * 8u);
    if (nbits == 0u) {
        dm32_dbg_puts("\nBANCO ERR bits\n");
        return;
    }

    currMode->disable();
    rtxStatus.opStatus = OFF;
    platform_ledOff(GREEN);
    platform_ledOn(RED);
    aprsTxStats_t st;
    bool ok = radio_dm32uv_aprsTxBitsEx(freq, pw, static_cast<uint16_t>(car),
                                        benchBits, nbits,
                                        static_cast<uint8_t>(g1),
                                        static_cast<uint8_t>(g2), &st);
    platform_ledOff(RED);
    radio_setOpmode(static_cast<enum opmode>(rtxStatus.opMode));
    currMode->enable();
    radio_updateConfiguration();

    snprintf(reply, sizeof(reply),
             "\nBANCO TX n=%lu ok=%d bits=%lu/%lu ms=%lu atrasoMax=%luus bitsTarde=%lu corte=%d info=%s\n",
             (unsigned long)seq, ok ? 1 : 0, (unsigned long)st.bitsSent,
             (unsigned long)nbits, (unsigned long)st.durationMs,
             (unsigned long)st.maxLateUs, (unsigned long)st.lateBits,
             st.aborted ? 1 : 0, info);
    dm32_dbg_puts(reply);
}
#endif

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

void rtx_task()
{
    long long now = getTick();

#ifdef PLATFORM_DM32UV
    // Banco APRS: orden recibida por el cable
    {
        char benchCmd[64];
        if ((rtxStatus.opStatus != TX)
            && platform_dm32uv_takeCmd(benchCmd, sizeof(benchCmd)))
            runBench(benchCmd);
    }
#endif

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
