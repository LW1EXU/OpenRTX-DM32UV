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
#include "core/sat_store.h"
#include "core/sat_tracker.h"
#include "protocols/APRS/aprs.h"
#include <cstdlib>
#include <stdlib.h>

#ifdef CONFIG_DSTAR
#include "dstar_codec_worker.h"
#endif

#ifdef PLATFORM_DM32UV
#include "drivers/baseband/hrc7000_dm32.h"
extern "C" {
void radio_dm32uv_rxSleep(bool sleep);
bool radio_dm32uv_retuneFast(uint32_t hz);
bool radio_dm32uv_aprsTxBits(uint32_t hz, uint32_t powerMw, uint16_t carrierMs,
                             const uint8_t *nrziBits, size_t nbits);
bool radio_dm32uv_isAmActive(void);
bool platform_dm32uv_takeCmd(char *out, size_t n);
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
static bool      dwRxOnly     = false;  // VFO tuned by Dual Watch is RX only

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

/* --- Satellite live Doppler tracking override state --- */
static bool      satRfActive   = false;
static uint32_t  satLastRxHz   = 0u;
static bool      satLastAprs   = false;
static rtxStatus_t savedUserRtx;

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
}

/* TX is allowed only if nothing blocks it: call after anything that replaces
 * rtxStatus or changes one of the locks. */
static void updateTxDisable()
{
    rtxStatus.totTripped = totLocked;
    rtxStatus.bclBlocked = bclLocked;
    rtxStatus.txDisable  = (userTxDisable || dwRxOnly || totLocked || bclLocked) ? 1u : 0u;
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
        /* Clear stale digital RX call flags from the previous mode so Dual Watch,
         * BCL and the main screen RX indicator never remain stuck. */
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

static void tuneDualWatchVfo(uint8_t vfo)
{
    dwCurVfo = vfo;
    dwRxOnly = dwVfo[vfo].rx_only;
    applyChannelToStatus(&rtxStatus, &dwVfo[vfo]);
    updateTxDisable();
    switchOpModeIfNeeded();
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
    const char *digiCall = "WIDE1";
    uint8_t digiSsid = 1u;
    sat_rf_target_t satTgt;
    sat_tracker_getRfTarget(&satTgt);
    if (satTgt.active && satTgt.isAprs && !satTgt.isRxOnly && satTgt.txHz > 0u) {
        freq = satTgt.txHz;
        digiCall = "ARISS";
        digiSsid = 0u;
    }
    size_t flen = aprs_buildAx25Ui(frame, sizeof(frame), call, ssid,
                                   "APORTX", 0u, digiCall, digiSsid, info);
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
    char reply[192];
    if (strncmp(cmd, "PING", 4) == 0) {
        dm32_dbg_puts("\nBANCO PONG\n");
        return;
    }
    if (strncmp(cmd, "M17", 3) == 0 && (cmd[3] == '\0' || cmd[3] == ' ')) {
        uint16_t curD = 1200u;
        uint8_t curNar = 0u, curInv = 0u;
        hrc7000_dm32_m17_bench_get(&curD, &curNar, &curInv);
        if (cmd[3] == ' ') {
            uint16_t d = static_cast<uint16_t>(benchParam(cmd, "d", curD));
            uint8_t nar = static_cast<uint8_t>(benchParam(cmd, "nar", curNar) != 0u);
            uint8_t inv = static_cast<uint8_t>(benchParam(cmd, "inv", curInv) != 0u);
            hrc7000_dm32_m17_bench_set(d, nar, inv);
            hrc7000_dm32_m17_bench_get(&curD, &curNar, &curInv);
        }
        snprintf(reply, sizeof(reply),
                 "\nBANCO M17 d=%u nar=%u inv=%u\n",
                 (unsigned)curD, (unsigned)curNar, (unsigned)curInv);
        dm32_dbg_puts(reply);
        return;
    }
    if (strncmp(cmd, "DS", 2) == 0 && (cmd[2] == '\0' || cmd[2] == ' ')) {
#ifdef CONFIG_DSTAR
        uint32_t fr = 0, ff = 0, eb = 0, mu = 0;
        dstar_worker_getStats(&fr, &ff, &eb, &mu);
        snprintf(reply, sizeof(reply),
                 "\nBANCO DS tramas=%lu fecMal=%lu errBits=%lu maxUs=%lu afDrops=%lu\n",
                 (unsigned long)fr, (unsigned long)ff, (unsigned long)eb,
                 (unsigned long)mu, (unsigned long)hrc7000_dm32_afrx_drops());
        dstar_worker_resetStats();
        dm32_dbg_puts(reply);
#endif
        return;
    }
#ifdef CONFIG_DSTAR
    /* MIC ON [enc=0|1]  arm: the next D-STAR transmission records the microphone
     * MIC GET           dump it (hex, 32 samples a line) and free the memory
     * MIC OFF           forget it. Used by tests/dstar/grabar-mic.py */
    if (strncmp(cmd, "MIC ", 4) == 0) {
        if (strncmp(cmd + 4, "ON", 2) == 0) {
            bool ok = dstar_worker_micRecArm(benchParam(cmd, "enc", 1u) != 0u);
            dm32_dbg_puts(ok ? "\nBANCO MIC LISTO\n" : "\nBANCO MIC ERR\n");
        } else if (strncmp(cmd + 4, "GET", 3) == 0) {
            size_t n = 0u;
            const int16_t *rec = dstar_worker_micRecData(&n);
            snprintf(reply, sizeof(reply), "\nBANCO MIC n=%lu\n", (unsigned long)n);
            dm32_dbg_puts(reply);
            uint32_t sum = 0u;
            static const char hex[] = "0123456789abcdef";
            for (size_t i = 0u; i < n; i += 32u) {
                size_t w = 0u;
                for (size_t k = i; (k < n) && (k < i + 32u); ++k) {
                    uint16_t x = static_cast<uint16_t>(rec[k]);
                    sum += x;
                    for (int b = 12; b >= 0; b -= 4)
                        reply[w++] = hex[(x >> b) & 15u];
                }
                reply[w++] = '\n';
                reply[w] = '\0';
                dm32_dbg_puts(reply);
            }
            snprintf(reply, sizeof(reply), "BANCO MIC FIN suma=%lu\n", (unsigned long)sum);
            dm32_dbg_puts(reply);
            if (n > 0u)
                dstar_worker_micRecFree();
        } else {
            dstar_worker_micRecFree();
            dm32_dbg_puts("\nBANCO MIC OFF\n");
        }
        return;
    }
#endif
    if (strncmp(cmd, "TIME ", 5) == 0) {
        /* TIME YYYY-MM-DD HH:MM:SS (UTC) -> syncs internal RTC */
        int yr = 0, mo = 0, dy = 0, hh = 0, mm = 0, ss = 0;
        if (sscanf(cmd + 5, "%d-%d-%d %d:%d:%d", &yr, &mo, &dy, &hh, &mm, &ss) == 6
            && yr >= 2000 && yr <= 2099 && mo >= 1 && mo <= 12 && dy >= 1 && dy <= 31
            && hh >= 0 && hh <= 23 && mm >= 0 && mm <= 59 && ss >= 0 && ss <= 59) {
            datetime_t dt;
            memset(&dt, 0, sizeof(dt));
            dt.year   = (uint8_t)(yr - 2000);
            dt.month  = (uint8_t)mo;
            dt.date   = (uint8_t)dy;
            dt.hour   = (uint8_t)hh;
            dt.minute = (uint8_t)mm;
            dt.second = (uint8_t)ss;
#ifdef CONFIG_RTC
            platform_setTime(dt);
#endif
            snprintf(reply, sizeof(reply), "\nSAT TIME OK %04d-%02d-%02d %02d:%02d:%02dZ\n",
                     yr, mo, dy, hh, mm, ss);
        } else {
            snprintf(reply, sizeof(reply), "\nSAT TIME ERR\n");
        }
        dm32_dbg_puts(reply);
        return;
    }
    if (strncmp(cmd, "SATQTH ", 7) == 0) {
        long lat = 0, lon = 0, alt = 0;
        if (sscanf(cmd + 7, "%ld %ld %ld", &lat, &lon, &alt) >= 2) {
            sat_qth_t q;
            sat_store_getQth(&q);
            q.manLatMicroDeg = (int32_t)lat;
            q.manLonMicroDeg = (int32_t)lon;
            q.manAltM        = (int16_t)alt;
            sat_store_setQth(&q);
            snprintf(reply, sizeof(reply), "\nSAT QTH OK %ld %ld %ld\n", lat, lon, alt);
        } else {
            snprintf(reply, sizeof(reply), "\nSAT QTH ERR\n");
        }
        dm32_dbg_puts(reply);
        return;
    }
    if (strncmp(cmd, "SATCLR", 6) == 0) {
        sat_store_clear();
        dm32_dbg_puts("\nSAT CLR OK\n");
        return;
    }
    if (strncmp(cmd, "SATADD ", 7) == 0) {
        /* Format: SATADD name|norad|dlHz|ulHz|ctcss10|flags|yr|day|incl|raan|ecc|argp|mo|no|bstar */
        char line[184];
        strncpy(line, cmd + 7, sizeof(line) - 1u);
        line[sizeof(line) - 1u] = '\0';
        char *tok[15] = { nullptr };
        int nt = 0;
        char *p = line;
        while (nt < 15 && p != nullptr) {
            tok[nt++] = p;
            char *bar = strchr(p, '|');
            if (bar != nullptr) {
                *bar = '\0';
                p = bar + 1;
            } else {
                p = nullptr;
            }
        }
        if (nt == 15) {
            sat_entry_t e;
            memset(&e, 0, sizeof(e));
            strncpy(e.name, tok[0], SAT_NAME_LEN - 1u);
            e.noradId          = (uint32_t)strtoul(tok[1], nullptr, 10);
            e.dlHz             = (uint32_t)strtoul(tok[2], nullptr, 10);
            e.ulHz             = (uint32_t)strtoul(tok[3], nullptr, 10);
            e.txCtcssX10       = (uint16_t)strtoul(tok[4], nullptr, 10);
            e.flags            = (uint8_t)strtoul(tok[5], nullptr, 10);
            e.keps.epochYear   = (uint16_t)strtoul(tok[6], nullptr, 10);
            e.keps.epochDay    = strtod(tok[7], nullptr);
            e.keps.inclDeg     = strtod(tok[8], nullptr);
            e.keps.raanDeg     = strtod(tok[9], nullptr);
            e.keps.ecc         = strtod(tok[10], nullptr);
            e.keps.argpDeg     = strtod(tok[11], nullptr);
            e.keps.meanAnomDeg = strtod(tok[12], nullptr);
            e.keps.meanMotion  = strtod(tok[13], nullptr);
            e.keps.bstar       = strtod(tok[14], nullptr);
            if (sat_store_add(&e)) {
                sat_qth_t q;
                sat_store_getQth(&q);
                q.tleYear = e.keps.epochYear;
                q.tleDay  = (uint16_t)e.keps.epochDay;
                sat_store_setQth(&q);
                snprintf(reply, sizeof(reply), "\nSAT ADD OK %u %s\n",
                         (unsigned)sat_store_count(), e.name);
            } else {
                snprintf(reply, sizeof(reply), "\nSAT ADD FULL\n");
            }
        } else {
            snprintf(reply, sizeof(reply), "\nSAT ADD ERR %d\n", nt);
        }
        dm32_dbg_puts(reply);
        return;
    }
    if (strncmp(cmd, "SATSAVE", 7) == 0) {
        bool saved = sat_store_save();
        snprintf(reply, sizeof(reply), "\nSAT SAVE %s %u\n",
                 saved ? "OK" : "ERR", (unsigned)sat_store_count());
        dm32_dbg_puts(reply);
        return;
    }
    if (strncmp(cmd, "SATINFO", 7) == 0) {
        sat_qth_t q;
        sat_store_getQth(&q);
        snprintf(reply, sizeof(reply), "\nSAT INFO n=%u tle=%u.%03u qth=%ld,%ld\n",
                 (unsigned)sat_store_count(), (unsigned)q.tleYear, (unsigned)q.tleDay,
                 (long)q.manLatMicroDeg, (long)q.manLonMicroDeg);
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
    currMode = &noMode;

    dwEnabled    = false;
    dwUserVfo    = 0;
    dwCurVfo     = 0;
    dwNextSwitch = 0;
    dwHoldUntil  = 0;
    dwHolding    = false;
    dwRxOnly     = false;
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

void rtx_requestAprsBeacon()
{
    aprsBeaconPending = true;
}

rtxStatus_t rtx_getCurrentStatus()
{
    return rtxStatus;
}

void rtx_task()
{
    long long now = getTick();

#ifdef PLATFORM_DM32UV
    // Consola serie por cable (APRS banco + Satélites TLE/RTC)
    {
        char benchCmd[192];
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
            dwRxOnly = false;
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
                totLocked = true; /* the alert plays once TX has stopped */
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
    updateTxDisable();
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
        if (satRfActive) {
            /* The new configuration carries the user VFO: keep it for later and
             * have the block below tune the satellite again. */
            savedUserRtx = rtxStatus;
            satLastRxHz  = 0u;
        } else {
            switchOpModeIfNeeded();
        }
    }

    // Satellite live Doppler RF controller (glitch-free RX retune + TX Doppler/CTCSS)
    {
        sat_rf_target_t sat;
        sat_tracker_getRfTarget(&sat);
        if (sat.active && (sat.rxHz > 0u)) {
            if (!satRfActive) {
                savedUserRtx = rtxStatus;
                satRfActive  = true;
                satLastRxHz  = 0u;
                satLastAprs  = !sat.isAprs;
            }
            bool needFullCfg = (rtxStatus.opMode != OPMODE_FM)
                            || (rtxStatus.bandwidth != BW_25)
                            || (satLastAprs != sat.isAprs)
                            || (satLastRxHz == 0u);
            rtxStatus.opMode      = OPMODE_FM;
            rtxStatus.bandwidth   = BW_25;
            rtxStatus.aprsEn      = sat.isAprs;
            rtxStatus.txFrequency = (sat.txHz > 0u) ? sat.txHz : sat.rxHz;
            rtxStatus.rxToneEn    = 0u;
            rtxStatus.txToneEn    = (sat.txCtcssX10 > 0u) ? 1u : 0u;
            rtxStatus.txTone      = sat.txCtcssX10;
            if (sat.isRxOnly)
                rtxStatus.txDisable = 1u;

            int32_t df = (int32_t)sat.rxHz - (int32_t)satLastRxHz;
            if (df < 0) df = -df;

            if (needFullCfg) {
                rtxStatus.rxFrequency = sat.rxHz;
                satLastRxHz = sat.rxHz;
                satLastAprs = sat.isAprs;
                switchOpModeIfNeeded();
                reconfigure = true;
            } else if ((rtxStatus.opStatus == RX) && (df >= 250)) {
                rtxStatus.rxFrequency = sat.rxHz;
                satLastRxHz = sat.rxHz;
#ifdef PLATFORM_DM32UV
                if (!radio_dm32uv_retuneFast(sat.rxHz))
                    radio_updateConfiguration();
#else
                radio_updateConfiguration();
#endif
            }
        } else if (satRfActive) {
            /* Exited MENU_SAT_TRACK: cleanly restore previous user VFO/channel */
            satRfActive = false;
            satLastRxHz = 0u;
            uint8_t curSt = rtxStatus.opStatus;
            rtxStatus = savedUserRtx;
            rtxStatus.opStatus = curSt;
            updateTxDisable();
            switchOpModeIfNeeded();
            reconfigure = true;
        }
    }

    // Dual Watch time-sliced RX scanning between VFO A and VFO B (paused during sat track)
    if (dwEnabled && !satRfActive && (rtxStatus.opStatus != TX)) {
        bool ptt = platform_getPttStatus();
        bool rxActive = currMode->rxSquelchOpen() || rtxStatus.lsfOk || rtxStatus.dstarOk;

        if (ptt) {
            uint8_t txVfo = dwHolding ? dwCurVfo : dwUserVfo;
            if (dwCurVfo != txVfo) {
                tuneDualWatchVfo(txVfo);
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
                tuneDualWatchVfo(dwCurVfo ^ 1u);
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
#ifdef PLATFORM_DM32UV
        if (totLocked)
            dm32uv_playAlertBeep();
#endif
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
