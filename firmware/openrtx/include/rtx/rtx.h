/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RTX_H
#define RTX_H

#include "core/datatypes.h"
#include <stdint.h>
#include "core/cps.h"
#include <pthread.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
    uint8_t opMode;         /**< Operating mode (FM, DMR, ...) */

    uint8_t bandwidth : 2,  /**< Channel bandwidth             */
            txDisable : 1,  /**< Disable TX operation          */
            scan      : 1,  /**< Scan enabled                  */
            opStatus  : 2,  /**< Operating status (OFF, ...)   */
            _padding  : 2;  /**< Padding to 8 bits             */

    freq_t rxFrequency;     /**< RX frequency, in Hz           */
    freq_t txFrequency;     /**< TX frequency, in Hz           */

    uint32_t txPower;       /**< TX power, in mW               */
    uint8_t  sqlLevel;      /**< Squelch opening level         */

    uint16_t rxToneEn : 1,  /**< RX CTC/DCS tone enable        */
             rxTone   : 15; /**< RX CTC/DCS tone               */

    uint16_t txToneEn : 1,  /**< TX CTC/DCS tone enable        */
             txTone   : 15; /**< TX CTC/DCS tone               */

    bool     toneEn;

    uint8_t  can      : 4,  /**< M17 Channel Access Number     */
             canRxEn  : 1,  /**< M17 Check CAN on RX           */
             _unused  : 3;

    char     source_address[10];       /**< M17 call source address    */
    char     destination_address[10];  /**< M17 call routing address   */
    bool     invertRxPhase;            /**< M17 RX phase inversion     */
    bool     lsfOk;                    /**  M17 LSF is valid           */
    char     M17_dst[10];              /**  M17 LSF destination        */
    char     M17_src[10];              /**  M17 LSF source             */
    char     M17_link[10];             /**  M17 LSF traffic originator */
    char     M17_refl[10];             /**  M17 LSF reflector module   */
    char     M17_meta_text[53];        /**< M17 Meta Text              */

    bool     dstarOk;                  /**< D-Star call/header valid   */
    char     DSTAR_my1[9];             /**< D-Star RX MY1 callsign     */
    char     DSTAR_my2[5];             /**< D-Star RX MY2 suffix       */
    char     DSTAR_ur[9];              /**< D-Star RX URCALL           */
    char     DSTAR_rpt1[9];            /**< D-Star RX RPT1             */
    char     DSTAR_rpt2[9];            /**< D-Star RX RPT2             */
    char     DSTAR_msg[21];            /**< D-Star RX slow-data text   */

    uint8_t  micGain;                  /**< Mic gain in dB (0..42)     */
    uint8_t  m17Polarity;              /**< RX: 0=Auto, 1=Norm, 2=Inv  */
    bool     m17TxPol;                 /**< TX: false=Norm, true=Inv   */
    uint8_t  m17TxEngine;              /**< 0=FM-RAM RRC, 1=HW 4FSK    */
    bool     m17RxAll;                 /**< Accept all M17 RX DSTs     */
    int8_t   m17DevTrim;               /**< M17 deviation trim (-40..40%) */
    uint8_t  rxSave;                   /**< RX power save ratio (0..2) */
    bool     monitorEn;                /**< Force FM squelch open      */
    uint8_t  dtmfTone;                 /**< 0=off, 1..16=DTMF digit    */
    bool     aprsEn;                   /**< APRS over FM active        */
    bool     dstarAgc;                 /**< D-Star MBE TX AGC + RX PLC */
    uint8_t  spkGain;                  /**< Digital DAC gain (0..100%) */
    uint8_t  totIdx;                   /**< TOT index 0..5 (Off..300s) */
    bool     bclEn;                    /**< Busy Channel Lockout       */
    bool     rogerBeep;                /**< Roger beep on TX release   */
    uint8_t  amRxMode;                 /**< 0=Auto Airband, 1=FM, 2=AM */
    bool     totTripped;               /**< Live TOT lockout active    */
    bool     bclBlocked;               /**< Live BCL lockout active    */
    bool     amActive;                 /**< Live AM demodulator active */
}
rtxStatus_t;

/**
 * \enum bandwidth Enumeration type defining the current rtx bandwidth.
 */
enum bandwidth
{
    BW_12_5 = 0,    /**< 12.5kHz bandwidth */
    BW_25   = 1     /**< 25kHz bandwidth   */
};

/**
 * \enum opmode Enumeration type defining the current rtx operating mode.
 */
enum opmode
{
    OPMODE_NONE = 0,        /**< No opMode selected */
    OPMODE_FM   = 1,        /**< Analog FM          */
    OPMODE_DMR  = 2,        /**< DMR                */
    OPMODE_M17  = 3,        /**< M17                */
    OPMODE_DSTAR = 4        /**< D-Star             */
};

/**
 * \enum opstatus Enumeration type defining the current rtx operating status.
 */
enum opstatus
{
    OFF = 0,        /**< OFF          */
    RX  = 1,        /**< Receiving    */
    TX  = 2         /**< Transmitting */
};


/**
 * Initialise rtx stage.
 * @param m: pointer to the mutex protecting the shared configuration data
 * structure.
 */
void rtx_init(pthread_mutex_t *m);

/**
 * Shut down rtx stage
 */
void rtx_terminate();

/**
 * Post a new RTX configuration on the internal message queue. Data structure
 * \b must be protected by the same mutex whose pointer has been passed as a
 * parameter to rtx_init(). This driver only copies its content into the internal
 * data structure, eventual garbage collection has to be performed by caller.
 * @param cfg: pointer to a structure containing the new RTX configuration.
 */
void rtx_configure(const rtxStatus_t *cfg);

/**
 * Obtain a copy of the RTX driver's internal status data structure.
 * @return copy of the RTX driver's internal status data structure.
 */
rtxStatus_t rtx_getCurrentStatus();

/**
 * High-level code is in charge of calling this function periodically, since it
 * contains all the RTX management functionalities.
 */
void rtx_task();

/**
 * Get current RSSI in dBm.
 * @return RSSI value in dBm.
 */
rssi_t rtx_getRssi();

/**
 * Get current status of the RX squelch. This function is thread-safe and can
 * be called also from threads other than the one running the RTX task.
 * @return true if RX squelch is open.
 */
bool rtx_rxSquelchOpen();

struct channel;

/**
 * Configure Dual Watch VFO A / VFO B time-sliced scanning.
 * @param enable: true to alternate RX between vfoA and vfoB.
 * @param vfoA: physical VFO A channel descriptor.
 * @param vfoB: physical VFO B channel descriptor.
 * @param activeVfo: user-selected VFO (0 = A, 1 = B).
 */
void rtx_configureDualWatch(bool enable, const struct channel *vfoA,
                            const struct channel *vfoB, uint8_t activeVfo);

/** Returns true while the transmitter is on, APRS beacons included. */
bool rtx_isTransmitting();

/** Returns which physical VFO (0 = A, 1 = B) Dual Watch is currently tuned to. */
uint8_t rtx_getDualWatchRxVfo();

/** Returns true if Dual Watch is currently holding active RX / reply traffic. */
bool rtx_isDualWatchHolding();

/** Queue a one-shot APRS Bell 202 FM beacon transmission from the RTX thread. */
void rtx_requestAprsBeacon();

/** Queue a 2-second clean M17 TX diagnostic burst (LSF + valid frames, no mic). */
void rtx_requestM17TxTest();
bool rtx_consumeM17TxTest();

#ifdef __cplusplus
}
#endif

#endif /* RTX_H */
