/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 * SPDX-FileCopyrightText: Copyright 2026 The RadioFoundry Authors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * OpenRTX radio.h driver for the Baofeng DM-32UV (FD6818 + HR_C7000).
 * Supports analog FM (RX/TX, noise squelch, CTCSS/DCS, 12.5/25 kHz, DTMF),
 * M17 (RX/TX via FM-RAM RRC 4FSK), and D-Star (RX/TX via FM-RAM GMSK), with
 * automatic RF-A/RF-B detection and read-only factory calibration from 0xA7000.
 */
extern "C" {
#include "interfaces/radio.h"
#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "peripherals/gpio.h"
#include "drivers/baseband/fd6818/fd6818.h"
#include "drivers/baseband/fd6818/rfbus.h"
#include "drivers/baseband/hrc7000_dm32.h"
#include "drivers/baseband/fsk4Hrc7000.h"
#include "drivers/NVM/baofeng_cal.h"
#include "drivers/NVM/hal_flash.h"
}
#include "hwconfig.h"
#include "pinmap.h"
#include "registers.h"
#include <miosix.h>
#include <string.h>

extern "C" bool nvm_readDataFlash(uint32_t addr, void *buf, uint32_t len);

#define UHF_FROM_HZ 280000000u
#define RF_PROBE_HZ 145000000u
#define RF_LOCK_MS 20u

#define FD_REG_NOISE 0x65u
#define FD_REG_RSSI 0x67u
#define FD_REG_TX_AUX 0x50u
#define FD_TX_AUX_FM_PRE 0xBB20u
#define FD_TX_AUX_FM 0x3B20u
#define FD_TX_AUX_DMR 0x3B18u
#define FD_REG_CSS_A 0x2Eu
#define FD_REG_CSS_B 0x2Fu
#define FD_REG40_BASE 0x3480u
/* DM-32UV front-end LNA gain offset vs raw FD6818 RSSI formula (fd6818.h) */
#define DM32_RSSI_OFFSET_DB (-28)

static const rtxStatus_t *rtxConfig = NULL;
static enum opstatus radioStatus = OFF;
static enum opmode currentMode = OPMODE_FM;

static fd6818_t fd;
static rfbus_3w_t fdBus;
static bool rfB = false;
static bool rfUnlocked = false;
static bool m17TxActive = false;
static bool m17HwActive = false;
static bool gmskActive = false;
static bool afskActive = false;
static bool rfSqlState = false;
static uint8_t lastNoiseRaw = 0;
static int16_t lastRssiRaw = -127;
static int16_t lastAmRssiDbm = -127;
static bool rxSleeping = false;
static bool fmAprsIqActive = false;
static bool amActive = false;

/* --- Bit-banged 3-wire FD6818 bus callbacks --- */
static void fdCs(bool level)
{
    if (level)
        gpio_setPin(FD_CS);
    else
        gpio_clearPin(FD_CS);
}

static void fdClk(bool level)
{
    if (level)
        gpio_setPin(FD_CLK);
    else
        gpio_clearPin(FD_CLK);
}

static void fdDataOut(bool level)
{
    gpio_setMode(FD_DATA, OUTPUT);
    if (level)
        gpio_setPin(FD_DATA);
    else
        gpio_clearPin(FD_DATA);
}

static void fdDataRelease(void)
{
    gpio_setMode(FD_DATA, INPUT);
}

static bool fdDataIn(void)
{
    return gpio_readPin(FD_DATA) != 0;
}

static uint32_t fdCritEnter(void)
{
    uint32_t psr;
    __asm__ volatile("mfcr %0, psr\n\tpsrclr ie" : "=r"(psr) : : "memory");
    return psr;
}

static void fdCritExit(uint32_t psr)
{
    __asm__ volatile("mtcr %0, psr" : : "r"(psr) : "memory");
}

static void fdDelayUs(uint32_t us)
{
    delayUs(static_cast<unsigned int>(us));
}

static void fdDelayMs(uint32_t ms)
{
    delayMs(static_cast<unsigned int>(ms));
}

static const rfbus_3w_pins_t fdBusPins = {
    .cs = fdCs,
    .clk = fdClk,
    .data_out = fdDataOut,
    .data_release = fdDataRelease,
    .data_in = fdDataIn,
    .delay_us = fdDelayUs,
    .crit_enter = fdCritEnter,
    .crit_exit = fdCritExit,
    .delay_ms = fdDelayMs,
};

/* --- Read-only flash adapter for baofeng_cal --- */
static bool calFlashRead(uint32_t addr, void *buf, uint32_t len)
{
    return nvm_readDataFlash(addr, buf, len);
}

static const hal_flash_t calFlash = {
    .size = 0x1000000u,
    .read = calFlashRead,
};

/* --- PA / LNA / band safety helpers --- */
static void paOff(void)
{
    DAC_HW->DATA_B = 0u;
    gpio_clearPin(UHF_PA);
    gpio_clearPin(VHF_PA);
}

static void setLna(uint32_t hz, bool on)
{
    bool uhf = (hz >= UHF_FROM_HZ);
    if (on && uhf)
        gpio_setPin(UHF_LNA);
    else
        gpio_clearPin(UHF_LNA);

    if (on && !uhf)
        gpio_setPin(VHF_LNA);
    else
        gpio_clearPin(VHF_LNA);
}

static bool txFreqAllowed(uint32_t hz)
{
    /* Amateur VHF 2m (144-148 MHz) and UHF 70cm (420-450 MHz) */
    return ((hz >= 144000000u) && (hz <= 148000000u))
        || ((hz >= 420000000u) && (hz <= 450000000u));
}

static uint16_t powerToDrive(uint32_t hz, uint32_t mw)
{
    /* Full 9-level power map: QRP mW (50/100/250 mW scaled from factory p.low)
     * plus factory-calibrated levels 0..8 (500 mW .. 10 W max). */
    if (mw < 500u) {
        bf_cal_power_points_t p;
        uint32_t low = bf_cal_power(hz, &p) ? p.low : 840u;
        uint32_t pct = (mw <= 50u) ? 62u : (mw <= 100u) ? 70u : 80u;
        uint32_t v = (low * pct) / 100u;
        return static_cast<uint16_t>((v > 4095u) ? 4095u : v);
    }

    uint8_t step = 1u;
    if (mw <= 500u)
        step = 0u;      /* 500 mW (very_low = 0.90 * low) */
    else if (mw <= 1000u)
        step = 1u;      /* 1 W (factory low) */
    else if (mw <= 2500u)
        step = 2u;      /* 2.5 W */
    else if (mw <= 5000u)
        step = 4u;      /* 5 W (factory mid) */
    else if (mw <= 8000u)
        step = 6u;      /* 8 W */
    else
        step = 8u;      /* 10 W (factory high max) */
    return bf_cal_power_level(hz, step);
}

static bool wantAmRx(uint32_t hz, uint8_t amMode)
{
#if CONFIG_AM_RX
    if (amMode == 2u)
        return true;
    if (amMode == 1u)
        return false;
    return (hz >= 108000000u) && (hz < 136000000u);
#else
    (void)hz;
    (void)amMode;
    return false;
#endif
}

static void paKey(uint32_t hz, uint32_t mw)
{
    uint16_t drive = powerToDrive(hz, mw);
    DAC_HW->PD_CTRL &= ~(1u << 1); /* power up DAC channel B */
    if (hz >= UHF_FROM_HZ) {
        gpio_clearPin(VHF_PA);
        gpio_setPin(UHF_PA);
    } else {
        gpio_clearPin(UHF_PA);
        gpio_setPin(VHF_PA);
    }
    DAC_HW->DATA_B = drive;
}

static uint16_t fmBwWord(uint8_t bw)
{
    return (bw == BW_25) ? fd.variant->bw_fm_25k : fd.variant->bw_fm_12k5;
}

static void decodeTone(uint16_t raw, bool en, fd6818_tone_t *fdT,
                       hrc_tone_t *hrcT, uint16_t *val)
{
    *fdT = FD6818_TONE_NONE;
    *hrcT = HRC_TONE_NONE;
    *val = 0u;
    if (!en || (raw == 0u))
        return;

    /* OpenRTX encodes DCS with bit 14 set (bit 13 = inverted), CTCSS otherwise */
    if (raw & 0x4000u) {
        bool inv = (raw & 0x2000u) != 0u;
        *val = raw & 0x01FFu;
        *fdT = inv ? FD6818_TONE_DCS_INV : FD6818_TONE_DCS;
        *hrcT = inv ? HRC_TONE_DCS_INV : HRC_TONE_DCS;
    } else {
        *val = raw;
        *fdT = FD6818_TONE_CTCSS;
        *hrcT = HRC_TONE_CTCSS;
    }
}

/* Prepare FD6818 TX path for FM-RAM baseband modulation (D-Star GMSK / M17 RRC / APRS) */
static void prepareFmRamTx(uint32_t hz, bool wide)
{
    if (rfB) {
        fd6818_set_rx_tone(&fd, FD6818_TONE_NONE, 0u);
        fd6818_fm_tx_prepare(&fd);
        if (bf_cal_valid()) {
            fd6818_write(&fd, FD6818_REG_BAND_B,
                         (uint16_t)(FD_REG40_BASE
                                    + bf_cal_tx_byte(hz, BF_ROW_REG40)));
        }
        fd6818_set_bandwidth(&fd, wide ? fd.variant->bw_fm_25k
                                       : fd.variant->bw_fm_12k5);
        fd6818_write(&fd, FD_REG_TX_AUX, FD_TX_AUX_FM_PRE);
        fd6818_set_state(&fd, FD6818_STATE_TX);
        fd6818_write(&fd, FD_REG_TX_AUX, FD_TX_AUX_FM);
        delayMs(1);
    } else {
        fd6818_set_bandwidth(&fd, wide ? fd.variant->bw_fm_25k
                                       : fd.variant->bw_dmr);
        fd6818_set_state(&fd, FD6818_STATE_TX);
    }
}

static void applySpkGain(uint8_t spkGainPct)
{
    /* Map 100% -> 0 dB attenuation, 0% -> 31 dB attenuation on HR_C7000 DAC */
    if (spkGainPct > 100u)
        spkGainPct = 100u;
    uint8_t atten = (uint8_t)(((100u - spkGainPct) * 31u + 50u) / 100u);
    hrc7000_dm32_set_dac_gain(atten);
}

/* --- Public DM-32UV RF query & diagnostic helpers --- */
extern "C" bool radio_dm32uv_isRfB(void)
{
    return rfB;
}

extern "C" bool radio_dm32uv_pllUnlocked(void)
{
    return rfUnlocked;
}

extern "C" uint8_t radio_dm32uv_getNoiseRaw(void)
{
    return lastNoiseRaw;
}

extern "C" int16_t radio_dm32uv_getRssiRaw(void)
{
    return lastRssiRaw;
}

extern "C" const char *radio_dm32uv_calSource(void)
{
    return bf_cal_source();
}

extern "C" uint32_t radio_dm32uv_dmrModBias(uint32_t hz)
{
    return hrc7000_dm32_mod_bias(bf_cal_tx_center(), bf_cal_modcal(hz));
}

extern "C" uint16_t radio_dm32uv_getPowerDrive(uint32_t hz, uint32_t mw)
{
    return powerToDrive(hz, mw);
}

extern "C" bool radio_dm32uv_isFmAprsIq(void)
{
    return fmAprsIqActive;
}

extern "C" bool radio_dm32uv_isAmActive(void)
{
    return amActive;
}

static void wakeFdIfSleeping(void)
{
    if (!rxSleeping)
        return;
    fd6818_mode_t m = ((currentMode == OPMODE_FM) && !fmAprsIqActive)
                          ? FD6818_MODE_FM
                          : FD6818_MODE_DMR;
    fd6818_rx_sleep(&fd, false, m);
    rxSleeping = false;
}

extern "C" bool radio_dm32uv_retuneFast(uint32_t hz)
{
    if ((radioStatus != RX) || rxSleeping || rfUnlocked || (rtxConfig == NULL))
        return false;
    bool curUhf = ((uint64_t)fd.freq_10hz * 10ULL) >= UHF_FROM_HZ;
    bool newUhf = (hz >= UHF_FROM_HZ);
    if (curUhf != newUhf)
        return false;
    if ((currentMode == OPMODE_FM) && (wantAmRx(hz, rtxConfig->amRxMode) != amActive))
        return false;
    return fd6818_set_freq_live(&fd, hz);
}

extern "C" void radio_dm32uv_rxSleep(bool sleep)
{
    if (radioStatus != RX)
        return;
    if (sleep && fmAprsIqActive)
        return;
    if (sleep == rxSleeping)
        return;
    fd6818_mode_t m = ((currentMode == OPMODE_FM) && !fmAprsIqActive)
                          ? FD6818_MODE_FM
                          : FD6818_MODE_DMR;
    fd6818_rx_sleep(&fd, sleep, m);
    if (!sleep) {
        fd6818_set_state(&fd, FD6818_STATE_RX);
    }
    rxSleeping = sleep;
}

/* Dedicated APRS Bell 202 AFSK TX using FD6818 hardware Tone1 DDS (0x70/0x71).
 * Mutes mic ADC inside FD6818 (0x30 = 0xC3FA) and keys exact 1200/2200 Hz tones
 * timed on the 64-bit Miosix nanosecond clock for zero hum and exact 1200 baud. */
/* Nivel del tono DDS (0-127) para APRS. Banco 2026-12-13 contra un DM-32UV
 * con OpenDMR (filtro angosto): 20-45 decodifica 12/12; 55 y 90 nada; el 66
 * anterior ~3/20 (demasiada desviación). 32 queda en el centro de la ventana;
 * un receptor ancho los oye bien a todos. */
#define APRS_DDS_GAIN 32u

/* Estadísticas de la última transmisión (banco APRS) */
typedef struct {
    uint32_t bitsSent;      /* bits transmitidos */
    uint32_t maxLateUs;     /* mayor atraso de un cambio de bit respecto del reloj */
    uint32_t lateBits;      /* bits que empezaron más de 200 us tarde */
    uint32_t durationMs;    /* duración de la parte de datos */
    bool aborted;           /* cortado por la perilla de encendido */
} aprsTxStats_t;

extern "C" bool radio_dm32uv_aprsTxBitsEx(uint32_t hz, uint32_t powerMw,
                                          uint16_t carrierMs,
                                          const uint8_t *nrziBits, size_t nbits,
                                          uint8_t gain1200, uint8_t gain2200,
                                          aprsTxStats_t *st)
{
    aprsTxStats_t dummy;
    if (st == NULL)
        st = &dummy;
    memset(st, 0, sizeof(*st));
    if (gain1200 > 127u) gain1200 = 127u;
    if (gain2200 > 127u) gain2200 = 127u;
    if (rfUnlocked || !txFreqAllowed(hz) || nrziBits == NULL || nbits == 0u)
        return false;

    if (nbits > 5120u)
        nbits = 5120u;
    if (carrierMs > 1000u)
        carrierMs = 1000u;

    wakeFdIfSleeping();
    fmAprsIqActive = false;
    amActive = false;
    setLna(hz, false);
    hrc7000_dm32_afrx_stop();
    hrc7000_dm32_fm_idle();
    gpio_clearPin(MIC_PATH);
    gpio_clearPin(SPK_SOURCE);
    gpio_clearPin(AMP_EN);

    fd6818_set_mode(&fd, FD6818_MODE_FM);
    fd6818_set_freq(&fd, hz);
    fd6818_set_rx_tone(&fd, FD6818_TONE_NONE, 0u);
    fd6818_fm_tx_prepare(&fd);
    if (rfB && bf_cal_valid()) {
        fd6818_write(&fd, FD6818_REG_BAND_B,
                     (uint16_t)(FD_REG40_BASE
                                + bf_cal_tx_byte(hz, BF_ROW_REG40)));
    }
    fd6818_set_bandwidth(&fd, fd.variant->bw_fm_25k);
    if (rfB)
        fd6818_write(&fd, FD_REG_TX_AUX, FD_TX_AUX_FM_PRE);
    fd6818_set_state(&fd, FD6818_STATE_TX);
    if (rfB) {
        fd6818_write(&fd, FD_REG_TX_AUX, FD_TX_AUX_FM);
        delayMs(1);
    }

    paKey(hz, powerMw);
    radioStatus = TX;

    if (carrierMs > 0u)
        delayMs(carrierMs);

    uint16_t lastHz = (nrziBits[0] & 1u) ? 2200u : 1200u;
    fd6818_tx_tone_start(&fd, lastHz, (lastHz == 2200u) ? gain2200 : gain1200);
    const bool perToneGain = (gain1200 != gain2200);

    const long long startNs = miosix::getTime();
    for (size_t i = 0; i < nbits; ++i) {
        if (!platform_pwrButtonStatus()) {
            st->aborted = true;
            break;
        }
        uint16_t bitHz = ((nrziBits[i >> 3] >> (i & 7u)) & 1u) ? 2200u : 1200u;
        if (bitHz != lastHz) {
            fd6818_tx_tone_hz(&fd, bitHz);
            if (perToneGain)
                fd6818_tx_tone_gain(&fd, (bitHz == 2200u) ? gain2200 : gain1200);
            lastHz = bitHz;
        }
        /* Atraso del comienzo de este bit respecto de su hora ideal */
        long long bitStartNs = startNs
            + static_cast<long long>((static_cast<uint64_t>(i) * 1000000000ULL) / 1200ULL);
        long long lateNs = miosix::getTime() - bitStartNs;
        if (lateNs > 0) {
            uint32_t lateUs = static_cast<uint32_t>(lateNs / 1000);
            if (lateUs > st->maxLateUs)
                st->maxLateUs = lateUs;
            if (lateUs > 200u)
                st->lateBits++;
        }
        long long nextNs = startNs
            + static_cast<long long>((static_cast<uint64_t>(i + 1u) * 1000000000ULL) / 1200ULL);
        while (miosix::getTime() < nextNs) {
            if (!platform_pwrButtonStatus())
                break;
        }
        st->bitsSent = static_cast<uint32_t>(i + 1u);
    }
    st->durationMs = static_cast<uint32_t>((miosix::getTime() - startNs) / 1000000);

    fd6818_tx_tone_stop(&fd);
    paOff();
    fd6818_set_state(&fd, FD6818_STATE_IDLE);
    if (currentMode != OPMODE_FM)
        fd6818_set_mode(&fd, FD6818_MODE_DMR);
    radioStatus = OFF;
    return true;
}

extern "C" bool radio_dm32uv_aprsTxBits(uint32_t hz, uint32_t powerMw,
                                        uint16_t carrierMs,
                                        const uint8_t *nrziBits, size_t nbits)
{
    return radio_dm32uv_aprsTxBitsEx(hz, powerMw, carrierMs, nrziBits, nbits,
                                     APRS_DDS_GAIN, APRS_DDS_GAIN, NULL);
}

/* --- OpenRTX radio.h API --- */
extern "C" void radio_init(const rtxStatus_t *rtxState)
{
    rtxConfig = rtxState;
    radioStatus = OFF;
    currentMode = OPMODE_FM;
    rfSqlState = false;
    rxSleeping = false;

    gpio_clearPin(UHF_PA);
    gpio_setMode(UHF_PA, OUTPUT);
    gpio_clearPin(VHF_PA);
    gpio_setMode(VHF_PA, OUTPUT);
    gpio_clearPin(UHF_LNA);
    gpio_setMode(UHF_LNA, OUTPUT);
    gpio_clearPin(VHF_LNA);
    gpio_setMode(VHF_LNA, OUTPUT);

    /* Load factory calibration (read-only from data flash page 0xA7000) */
    bf_cal_load(&calFlash, 0u);

    /* Bring up HR_C7000 baseband + internal audio codec (powers up DAC B/C) */
    hrc7000_dm32_init(bf_cal_tx_center());
    paOff();

    /* Bit-banged 3-wire bus for FD6818 */
    gpio_setPin(FD_CS);
    gpio_setMode(FD_CS, OUTPUT);
    gpio_clearPin(FD_CLK);
    gpio_setMode(FD_CLK, OUTPUT);
    gpio_setMode(FD_DATA, INPUT);
    rfbus_3w_attach(&fdBus, &fdBusPins);

    /* Detect RF section variant: classic (A) first, then setup B */
    static const fd6818_variant_t *const variants[] = {
        &fd6818_variant_default,
        &fd6818_variant_b_dmr6943,
    };
    uint8_t idx = fd6818_detect(&fd, &fdBus.bus, variants, 2u, RF_PROBE_HZ,
                                RF_LOCK_MS);
    rfB = (idx == 1u);
    rfUnlocked = (idx == 2u);
    fd6818_set_state(&fd, FD6818_STATE_IDLE);
    if (rfB)
        hrc7000_dm32_set_rx_invert(false);
}

extern "C" void radio_terminate()
{
    radio_disableRtx();
    fd6818_set_state(&fd, FD6818_STATE_IDLE);
}

extern "C" void radio_setOpmode(const enum opmode mode)
{
    if (mode == currentMode)
        return;

    radio_disableRtx();
    currentMode = mode;
    rfSqlState = false;
    fmAprsIqActive = false;
    amActive = false;

    if (mode == OPMODE_FM)
        fd6818_set_mode(&fd, FD6818_MODE_FM);
    else
        fd6818_set_mode(&fd, FD6818_MODE_DMR);
}

extern "C" void radio_enableRx()
{
    if (rtxConfig == NULL)
        return;

    paOff();
    wakeFdIfSleeping();
    rfSqlState = false;
    if (m17TxActive) {
        hrc7000_dm32_m17_stop();
        m17TxActive = false;
    }
    if (m17HwActive) {
        fsk4Hrc7000_stop();
        fsk4Hrc7000_release();
        m17HwActive = false;
    }
    if (gmskActive) {
        hrc7000_dm32_gmsk_stop();
        gmskActive = false;
    }
    if (afskActive) {
        hrc7000_dm32_afsk_stop();
        afskActive = false;
    }

    uint32_t hz = rtxConfig->rxFrequency;
    setLna(hz, true);

    if (currentMode == OPMODE_FM) {
        bool wide = (rtxConfig->bandwidth == BW_25);
        bool amOn = wantAmRx(hz, rtxConfig->amRxMode);
        bool useAprsIq = rtxConfig->aprsEn && !amOn;

        if (useAprsIq) {
            /* APRS RX over FM: switch FD6818 to direct I/Q mode (FD6818_MODE_DMR)
             * so HR_C7000's RF_ADC receives live baseband and demodulates flat
             * 8 kHz discriminator audio into MODEM_FM_RX_AUDIO (same proven RF
             * path as M17/D-Star), while speaker audio plays via HR_C7000 DAC. */
            if (!fmAprsIqActive) {
                fd6818_set_mode(&fd, FD6818_MODE_DMR);
                fmAprsIqActive = true;
            }
            amActive = false;
            fd6818_set_freq(&fd, hz);
            fd6818_set_bandwidth(&fd, fmBwWord(rtxConfig->bandwidth));
            fd6818_set_state(&fd, FD6818_STATE_RX);
            DAC_HW->PD_CTRL |= (1u << 1);
            gpio_clearPin(SPK_SOURCE);
            applySpkGain(rtxConfig->spkGain);
            hrc7000_dm32_afrx_start();
        } else {
            if (fmAprsIqActive) {
                hrc7000_dm32_afrx_stop();
                fd6818_set_mode(&fd, FD6818_MODE_FM);
                fmAprsIqActive = false;
            }
            fd6818_set_freq(&fd, hz);
#if CONFIG_AM_RX
            fd6818_set_am(&fd, amOn);
            amActive = amOn;
#else
            amActive = false;
#endif
            fd6818_set_bandwidth(&fd, amOn ? FD6818_BW_AM
                                           : fmBwWord(rtxConfig->bandwidth));
            fd6818_set_state(&fd, FD6818_STATE_RX);
            DAC_HW->PD_CTRL |= (1u << 1); /* power down DAC B during FM/AM RX */
            hrc7000_dm32_fm_rx(wide);

            if (!amOn) {
                fd6818_tone_t fdT;
                hrc_tone_t hrcT;
                uint16_t tVal;
                decodeTone(rtxConfig->rxTone, rtxConfig->rxToneEn != 0, &fdT, &hrcT,
                           &tVal);
                fd6818_set_rx_tone(&fd, fdT, tVal);
                if (rfB) {
                    bool ctcss = (fdT == FD6818_TONE_CTCSS);
                    fd6818_write(&fd, FD_REG_CSS_A, ctcss ? 0x8608u : 0x9608u);
                    fd6818_write(&fd, FD_REG_CSS_B, ctcss ? 0x1890u : 0x9890u);
                }
            } else {
                fd6818_set_rx_tone(&fd, FD6818_TONE_NONE, 0u);
            }
            applySpkGain(rtxConfig->spkGain);
        }
    } else {
        /* Digital RX: M17 (+/-2.4 kHz 4FSK) uses 25 kHz IF so outer symbols are
         * never clipped; D-Star (+/-1.2 kHz GMSK) stays on narrow bw_dmr. */
        fmAprsIqActive = false;
        amActive = false;
        fd6818_set_freq(&fd, hz);
        gpio_clearPin(SPK_SOURCE);
        applySpkGain(rtxConfig->spkGain);
        fd6818_set_bandwidth(&fd, (currentMode == OPMODE_M17)
                                      ? fd.variant->bw_fm_25k
                                      : fd.variant->bw_dmr);
        fd6818_set_state(&fd, FD6818_STATE_RX);
    }

    radioStatus = RX;
}

extern "C" void radio_enableTx()
{
    if (rtxConfig == NULL)
        return;

    uint32_t hz = rtxConfig->txFrequency;
    if (rfUnlocked || !txFreqAllowed(hz) || (rtxConfig->txDisable != 0))
        return;

    wakeFdIfSleeping();
    setLna(hz, false);
    hrc7000_dm32_afrx_stop();

    /* Apply configured microphone gain before keying */
    if (rtxConfig->micGain <= 42u)
        hrc7000_dm32_set_mic_gain(rtxConfig->micGain);
    applySpkGain(rtxConfig->spkGain);

    uint32_t dmrBias = radio_dm32uv_dmrModBias(hz);
    if ((currentMode == OPMODE_FM) && (fmAprsIqActive || amActive)) {
        fd6818_set_mode(&fd, FD6818_MODE_FM);
        fmAprsIqActive = false;
        amActive = false;
    }
    fd6818_set_freq(&fd, hz);

    if (currentMode == OPMODE_FM) {
        bool wide = (rtxConfig->bandwidth == BW_25);
        fd6818_set_rx_tone(&fd, FD6818_TONE_NONE, 0u);
        fd6818_fm_tx_prepare(&fd);
        if (rfB && bf_cal_valid()) {
            fd6818_write(&fd, FD6818_REG_BAND_B,
                         (uint16_t)(FD_REG40_BASE
                                    + bf_cal_tx_byte(hz, BF_ROW_REG40)));
        }

        fd6818_tone_t fdT;
        hrc_tone_t hrcT;
        uint16_t tVal;
        decodeTone(rtxConfig->txTone, rtxConfig->txToneEn != 0, &fdT, &hrcT,
                   &tVal);
        hrc7000_dm32_set_subtone(true, hrcT, tVal);
        hrc7000_dm32_fm_tx(wide, dmrBias);

        gpio_setPin(MIC_PATH);
        fd6818_set_bandwidth(&fd, fmBwWord(rtxConfig->bandwidth));
        if (rfB)
            fd6818_write(&fd, FD_REG_TX_AUX, FD_TX_AUX_FM_PRE);
        fd6818_set_state(&fd, FD6818_STATE_TX);
        if (rfB) {
            fd6818_write(&fd, FD_REG_TX_AUX, FD_TX_AUX_FM);
            delayMs(1);
        }
        paKey(hz, rtxConfig->txPower);
    } else if (currentMode == OPMODE_M17) {
        gpio_clearPin(MIC_PATH);
        if (rtxConfig->m17TxEngine == 1u) {
            /* Engine 1: HR_C7000 native silicon 4FSK modulator (PHY_CONTINUOUS) */
            int32_t trim = rtxConfig->m17DevTrim;
            if (trim < -40) trim = -40;
            else if (trim > 40) trim = 40;
            uint16_t devHz = (uint16_t)((2400 * (100 + trim)) / 100);
            uint32_t scaledBias = hrc7000_dm32_scale_mod_bias(dmrBias, devHz);
            uint8_t tc = bf_cal_tx_center();
            uint32_t sigCenter = hrc7000_dm32_sig_center(tc) | 0x0000E7E7u;

            if (rfB) {
                fd6818_set_rx_tone(&fd, FD6818_TONE_NONE, 0u);
                if (bf_cal_valid()) {
                    fd6818_write(&fd, FD6818_REG_BAND_B,
                                 (uint16_t)(FD_REG40_BASE
                                            + bf_cal_tx_byte(hz, BF_ROW_REG40)));
                }
                fd6818_set_bandwidth(&fd, fd.variant->bw_dmr);
                fd6818_write(&fd, FD_REG_TX_AUX, FD_TX_AUX_DMR);
                fd6818_set_state(&fd, FD6818_STATE_TX);
                delayMs(1);
            } else {
                fd6818_set_bandwidth(&fd, fd.variant->bw_dmr);
                fd6818_set_state(&fd, FD6818_STATE_TX);
            }
            fsk4Hrc7000_setupCalibrated(sigCenter, scaledBias);
            m17HwActive = true;
            paKey(hz, rtxConfig->txPower);
        } else {
            /* Engine 0: Wideband FM-RAM polyphase RRC 4FSK (IRQ 29, 0xF0A20) */
            prepareFmRamTx(hz, true);
            hrc7000_dm32_m17_start(rfB, dmrBias, rtxConfig->m17DevTrim);
            m17TxActive = true;
            paKey(hz, rtxConfig->txPower);
        }
    } else if (currentMode == OPMODE_DSTAR) {
        /* D-Star GMSK TX via HR_C7000 FM sample RAM (IRQ 29, +/-1.2 kHz) */
        gpio_clearPin(MIC_PATH);
        prepareFmRamTx(hz, false);
        hrc7000_dm32_gmsk_start(rfB, dmrBias);
        gmskActive = true;
        paKey(hz, rtxConfig->txPower);
    }

    radioStatus = TX;
}

extern "C" void radio_disableRtx()
{
    paOff();
    setLna(0u, false);
    wakeFdIfSleeping();
    rfSqlState = false;

    if (m17TxActive) {
        hrc7000_dm32_m17_stop();
        m17TxActive = false;
    }
    if (m17HwActive) {
        fsk4Hrc7000_stop();
        fsk4Hrc7000_release();
        m17HwActive = false;
    }
    if (gmskActive) {
        hrc7000_dm32_gmsk_stop();
        gmskActive = false;
    }
    if (afskActive) {
        hrc7000_dm32_afsk_stop();
        afskActive = false;
    }
    hrc7000_dm32_fm_idle();
    fd6818_set_state(&fd, FD6818_STATE_IDLE);
    radioStatus = OFF;
}

extern "C" void radio_updateConfiguration()
{
    if (rtxConfig == NULL)
        return;

    if (rtxConfig->micGain <= 42u)
        hrc7000_dm32_set_mic_gain(rtxConfig->micGain);
    applySpkGain(rtxConfig->spkGain);

    if (radioStatus == RX) {
        radio_enableRx();
    } else if ((radioStatus == TX) && (currentMode == OPMODE_FM)) {
        bool wide = (rtxConfig->bandwidth == BW_25);
        if (rtxConfig->dtmfTone != 0u)
            hrc7000_dm32_tx_dtmf(rtxConfig->dtmfTone, wide);
        else if (rtxConfig->toneEn)
            hrc7000_dm32_tx_tone(1750u, wide);
        else
            hrc7000_dm32_tx_tone(0u, false);
    }
}

extern "C" void radio_enableAfOutput()
{
    /* Managed by audio_DM32UV.cpp (SPK_SOURCE + AMP_EN) */
}

extern "C" void radio_disableAfOutput()
{
    /* Managed by audio_DM32UV.cpp */
}

/* Noise-based FM squelch using FD6818 reg 0x65 (CONFIG_RTX_RF_SQUELCH).
 * Without signal, raw noise + FD6818_NOISE_OFFSET (25) sits around 68..88;
 * a clean FM carrier drops to ~33. sqlLevel 0 = open, 1..15 = tighter. */
extern "C" bool radio_checkRxRfSquelch()
{
    if ((rtxConfig == NULL) || (currentMode != OPMODE_FM) || (radioStatus != RX))
        return false;

    if (rtxConfig->monitorEn || (rtxConfig->sqlLevel == 0u)) {
        rfSqlState = true;
        return true;
    }

    uint16_t r65 = fd6818_read(&fd, FD_REG_NOISE);
    uint8_t noise;
#if CONFIG_AM_RX
    if (amActive) {
        uint16_t r67 = fd6818_read(&fd, FD_REG_RSSI);
        int16_t amRssi = fd6818_rssi_dbm(r67);
        uint8_t amNoise = 0u;
        fd6818_am_status(&fd, r65, r67, &amRssi, &amNoise);
        lastAmRssiDbm = amRssi;
        lastRssiRaw = amRssi;
        lastNoiseRaw = amNoise;
        noise = amNoise;
    } else
#endif
    {
        lastNoiseRaw = static_cast<uint8_t>(r65 & 0xFFu);
        noise = fd6818_noise_plus(r65, FD6818_NOISE_OFFSET);
    }

    /* Level 1 opens <= 64, level 4 <= 58, level 8 <= 50, level 15 <= 36 */
    uint8_t lvl = (rtxConfig->sqlLevel > 15u) ? 15u : rtxConfig->sqlLevel;
    uint8_t openTh = static_cast<uint8_t>(66u - (lvl * 2u));
    uint8_t closeTh = static_cast<uint8_t>(openTh + 5u);

    if (!rfSqlState && (noise <= openTh))
        rfSqlState = true;
    else if (rfSqlState && (noise >= closeTh))
        rfSqlState = false;

    return rfSqlState;
}

extern "C" bool radio_checkRxDigitalSquelch()
{
    /* Return false when no RX CTCSS/DCS tone is enabled so OpMode_FM never
     * falsely lights the tone-squelch LED. */
    if ((rtxConfig == NULL) || (currentMode != OPMODE_FM))
        return false;
    if (rtxConfig->rxToneEn == 0)
        return false;

    fd6818_tone_t fdT;
    hrc_tone_t hrcT;
    uint16_t tVal;
    decodeTone(rtxConfig->rxTone, true, &fdT, &hrcT, &tVal);
    return fd6818_rx_tone_ok(&fd, fdT);
}

extern "C" rssi_t radio_getRssi()
{
    int16_t raw;
#if CONFIG_AM_RX
    if (amActive) {
        raw = lastAmRssiDbm;
    } else
#endif
    {
        uint16_t r67 = fd6818_read(&fd, FD_REG_RSSI);
        raw = fd6818_rssi_dbm(r67);
        lastRssiRaw = raw;
    }
    int16_t cal = static_cast<int16_t>(raw + DM32_RSSI_OFFSET_DB);
    if (cal < -127)
        cal = -127;
    else if (cal > -40)
        cal = -40;
    return static_cast<rssi_t>(cal);
}

extern "C" enum opstatus radio_getStatus()
{
    return radioStatus;
}
