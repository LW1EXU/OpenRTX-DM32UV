/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 * SPDX-FileCopyrightText: Copyright 2026 The RadioFoundry Authors
 * SPDX-FileCopyrightText: Copyright 2026 lyra XE1POC
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * HR_C7000 baseband, internal audio codec, 8 kHz AF discriminator capture,
 * and FM-RAM baseband modulators (D-Star GMSK, M17 4FSK RRC, APRS PCM) for
 * the Baofeng DM-32UV.
 *
 * Register sequences from RadioFoundry drivers/modem/hrc7000/hrc7000.c (MIT)
 * and DM32-nxdn-p25 integration/current/dstar-tx-gmsk.patch (GPL-3.0-or-later).
 */
#include "drivers/baseband/hrc7000_dm32.h"
#include "registers.h"
#include <interfaces/interrupts.h>
#include <miosix.h>
#include "drivers/baseband/afcap_diag.h"
#include <string.h>

using namespace miosix;

#define HRC_CODEC_BASE 0x160009C0u
#define HRC_CODEC_REG(off) (*(volatile uint8_t *)(HRC_CODEC_BASE + (off)))

#define C7_CODEC_AICR_DAC 0x08u
#define C7_CODEC_AICR_ADC 0x09u
#define C7_CODEC_CR_MIC1 0x0Bu
#define C7_CODEC_CR_MIC2 0x0Cu
#define C7_CODEC_CR_DAC 0x0Du
#define C7_CODEC_CR_ADC 0x0Fu
#define C7_CODEC_CR_VIC 0x12u
#define C7_CODEC_CR_CK 0x13u
#define C7_CODEC_GCR_DACL 0x1Fu
#define C7_CODEC_GCR_MIC1 0x23u
#define C7_CODEC_GCR_ADCL 0x25u
#define C7_CODEC_CR_DAC_AGC 0x2Bu
#define C7_CODEC_CR_ADC_AGC 0x2Fu
#define C7_CODEC_DR_ADC_AGC 0x30u

#define RF_MODE_VALUE 0x03269860u
#define RF_MODE_RX_INVERT (1u << 15)
#define FM_TX_LIMIT_12K5 8u
#define FM_TX_LIMIT_25K 0x0Fu
#define SUBAUDIO_DEV_RESET 0x28u
#define DEFAULT_MIC_GAIN_DB 24u

#define FM_MOD_DTMF (1u << 1)
#define FM_MOD_CDCSS (1u << 2)
#define FM_MOD_CTCSS (1u << 3)
#define FM_MOD_CDCSS_TURN_OFF (1u << 9)
#define FM_MOD_CDCSS_RX_INV (1u << 10)
#define FM_MOD_CDCSS_TX_INV (1u << 11)
#define FM_MOD_TONES (FM_MOD_CTCSS | FM_MOD_CDCSS | FM_MOD_DTMF)

#define FM_TONE1_DEFAULT 0x05930629u
#define FM_TONE2_DEFAULT 0x06D10787u
#define FM_TONE3_DEFAULT 0x09AC0AB0u
#define FM_TONE4_DEFAULT 0x0BD10D10u

#define AFRX_HALF 256u
#define AFRX_RING 4096u /* 16 halves = 512 ms: D-Star decodifica AMBE y sincroniza
                            * la salida de audio en el mismo hilo; con 128 ms se
                            * perdían medias páginas (campo 2026-12-13). */

#define FMTX_HALF 256u
#define FMTX_SYM_Q_SIZE 1024u /* power of two, ~213 ms of symbols */
#define FMTX_PCM_Q_SIZE 1024u /* power of two, 128 ms of 8 kHz PCM */

static volatile uint32_t audioCtlShadow = 0x02u; /* I2S_SLAVE */
static uint8_t dacGainCode = 0u;                 /* 0 dB */
static uint8_t micGainDb = DEFAULT_MIC_GAIN_DB;
static uint8_t subaudioDev = SUBAUDIO_DEV_RESET;
static uint32_t savedSubvoice = 0u;
static bool toneActive = false;
static bool irqRegistered = false;

/* --- 8 kHz AF RX ring buffer (written by IRQ 29, read by RTX thread) --- */
static int16_t afrxRing[AFRX_RING];
static volatile uint32_t afrxHead = 0;
static volatile uint32_t afrxTail = 0;
static volatile bool afrxActive = false;
static Thread *volatile afrxWaiting = nullptr;
static volatile uint32_t afrxDrops = 0;   /* medias páginas perdidas por ring lleno */

/* --- Unified FM-RAM TX state (D-Star GMSK / M17 4FSK RRC / APRS PCM) --- */
typedef enum {
    FMTX_MODE_NONE = 0,
    FMTX_MODE_GMSK,
    FMTX_MODE_M17,
    FMTX_MODE_PCM,
} fmtx_mode_t;

static struct {
    volatile fmtx_mode_t mode;
    volatile bool active;
    volatile bool stopping;
    volatile bool done;
    bool rfB;
    uint32_t savedMask;
    uint32_t savedBw;
    uint32_t savedCoef;
    uint32_t savedFmMod;
    uint32_t savedModBias;
    uint32_t savedAudioSrc;
    uint8_t writableHalf;
    uint8_t endHalf;
    uint8_t lead;
    uint8_t phase;
    uint8_t zeroSyms;
    uint8_t altSym;
    int8_t history[8];
    int8_t symQ[FMTX_SYM_Q_SIZE];
    int16_t pcmQ[FMTX_PCM_Q_SIZE];
    volatile uint32_t qHead;
    volatile uint32_t qTail;
    Thread *volatile waiting;
} fmtx;

/* Polyphase Gaussian pulses for D-Star GMSK (DM32-nxdn-p25):
 * 3/5 symbol advance per 8 kHz sample (4800 sym/s). */
/* (La tabla gmsk_pulse_bt45 se quitó: BT efectivo ~0.3, ojo 29 %. Ver docs/PLAN_V5.md bloque G.) */

static const int16_t gmsk_pulse_bt50[5][8] = {
    { 0, 1, 8191, 8191, 1, 0, 0, 0 },
    { 0, 21, 12673, 3690, 0, 0, 0, 0 },
    { 0, 193, 15116, 1075, 0, 0, 0, 0 },
    { 0, 1075, 15116, 193, 0, 0, 0, 0 },
    { 0, 3690, 12673, 21, 0, 0, 0, 0 },
};

/* Polyphase Root-Raised-Cosine (alpha = 0.5) for M17 4FSK at 4800 sym/s -> 8 kHz.
 * Exact 3/5 symbol advance per sample; DC gain = 5461 per symbol unit so +/-3
 * outer symbols produce +/-16384 (matching GMSK +/-1 full scale for RF_MOD_BIAS). */
static const int16_t m17_rrc_pulse[5][8] = {
    { -6, -102, 8, 1271, 4957, -802, 44, 92 },
    { 59, -82, -410, 3164, 3164, -410, -82, 59 },
    { 92, 44, -802, 4957, 1271, 8, -102, -6 },
    { 57, 193, -814, 6033, -146, 219, -30, -50 },
    { -30, 219, -146, 6030, -814, 193, 57, -48 },
};

static const uint16_t ctcssByAddr[] = {
    0,    670,  719,  744,  770,  797,  825,  854,  885,  915,  948,
    974,  1000, 1035, 1072, 1109, 1148, 1188, 1230, 1273, 1318, 1365,
    1413, 1462, 1514, 1567, 1622, 1679, 1738, 1799, 1862, 1928, 2035,
    2107, 2181, 2257, 2336, 2418, 2503, 693,  625,  1598, 1655, 1713,
    1773, 1835, 1899, 1966, 1995, 2065, 2291, 2541,
};

/* Standard DTMF row/column frequencies (Hz) for digits 1..16:
 * 1:'0', 2:'1', 3:'2', 4:'3', 5:'4', 6:'5', 7:'6', 8:'7',
 * 9:'8', 10:'9', 11:'*', 12:'#', 13:'A', 14:'B', 15:'C', 16:'D' */
static const uint16_t dtmfFreqs[16][2] = {
    { 941u, 1336u }, /* 0 */
    { 697u, 1209u }, /* 1 */
    { 697u, 1336u }, /* 2 */
    { 697u, 1477u }, /* 3 */
    { 770u, 1209u }, /* 4 */
    { 770u, 1336u }, /* 5 */
    { 770u, 1477u }, /* 6 */
    { 852u, 1209u }, /* 7 */
    { 852u, 1336u }, /* 8 */
    { 852u, 1477u }, /* 9 */
    { 941u, 1209u }, /* * */
    { 941u, 1477u }, /* # */
    { 697u, 1633u }, /* A */
    { 770u, 1633u }, /* B */
    { 852u, 1633u }, /* C */
    { 941u, 1633u }, /* D */
};

static void spinWait(uint32_t n)
{
    for (uint32_t i = 0; i < n; ++i)
        __asm__ volatile("" : : : "memory");
}

static inline void audioBitsLocked(uint32_t set, uint32_t clear)
{
    uint32_t cur = (SOCSYS->AUDIO_CONTROL & ~AUDIO_CONTROL_RING_FULL);
    if (cur == 0u)
        cur = audioCtlShadow;
    audioCtlShadow = (cur & ~clear) | set;
    SOCSYS->AUDIO_CONTROL = audioCtlShadow;
}

/* Estadísticas de TX FM-RAM: símbolos enviados y símbolos de relleno por
 * cola vacía DESPUÉS de haber recibido datos (el arranque no cuenta). */
static volatile uint32_t fmtxStatSyms = 0;
static volatile uint32_t fmtxStatUnderSyms = 0;
static volatile uint32_t fmtxStatUnderEvents = 0;
static volatile bool fmtxStatGotData = false;
static volatile bool fmtxStatInUnder = false;

static int8_t fmtxNextSymbolIsr()
{
    uint32_t t = fmtx.qTail;
    if (t != fmtx.qHead) {
        int8_t sym = fmtx.symQ[t & (FMTX_SYM_Q_SIZE - 1u)];
        fmtx.qTail = t + 1u;
        fmtxStatSyms = fmtxStatSyms + 1u;
        fmtxStatGotData = true;
        fmtxStatInUnder = false;
        return sym;
    }
    if (fmtxStatGotData && !fmtx.stopping) {
        fmtxStatUnderSyms = fmtxStatUnderSyms + 1u;
        if (!fmtxStatInUnder) {
            fmtxStatUnderEvents = fmtxStatUnderEvents + 1u;
            fmtxStatInUnder = true;
        }
    }
    if (fmtx.stopping) {
        if (fmtx.zeroSyms < 8u)
            fmtx.zeroSyms++;
        return 0;
    }
    /* Underrun: keep alternating outer preamble symbols */
    fmtx.altSym ^= 1u;
    if (fmtx.mode == FMTX_MODE_M17)
        return fmtx.altSym ? 3 : -3;
    return fmtx.altSym ? 1 : -1;
}

static void fmtxFillHalfIsr(uint8_t half)
{
    volatile uint8_t *ram =
        MODEM_FM_TX_AUDIO + (size_t)(half - 1u) * FMTX_HALF * 2u;

    if (fmtx.mode == FMTX_MODE_PCM) {
        for (unsigned i = 0; i < FMTX_HALF; i++) {
            uint32_t t = fmtx.qTail;
            int16_t s = 0;
            if (t != fmtx.qHead) {
                s = fmtx.pcmQ[t & (FMTX_PCM_Q_SIZE - 1u)];
                fmtx.qTail = t + 1u;
            } else if (fmtx.stopping) {
                if (fmtx.zeroSyms < 8u)
                    fmtx.zeroSyms++;
            }
            uint16_t pcm = (uint16_t)s;
            ram[2u * i] = (uint8_t)(pcm >> 8);
            ram[2u * i + 1u] = (uint8_t)pcm;
        }
        if (fmtx.zeroSyms >= 8u)
            fmtx.endHalf = half;
        return;
    }

    const int16_t (*pulse)[8] =
        (fmtx.mode == FMTX_MODE_M17)
            ? m17_rrc_pulse
            : gmsk_pulse_bt50; /* RF-A y RF-B: la bt45 cerraba el ojo al 29 %
                                * (BT efectivo ~0.3) -> TX D-Star entrecortado,
                                * robótico y ~4 dB menos de alcance (banco_digital). */

    for (unsigned i = 0; i < FMTX_HALF; i++) {
        unsigned phase = fmtx.phase;
        if (phase < 3u) {
            for (unsigned k = 7u; k > 0; k--)
                fmtx.history[k] = fmtx.history[k - 1u];
            fmtx.history[0] = fmtxNextSymbolIsr();
        }
        int32_t sample = 0;
        for (unsigned k = 0; k < 8u; k++)
            sample += (int32_t)fmtx.history[k] * (int32_t)pulse[phase][k];
        if (sample > 32767)
            sample = 32767;
        else if (sample < -32768)
            sample = -32768;
        uint16_t pcm = (uint16_t)(int16_t)sample;
        ram[2u * i] = (uint8_t)(pcm >> 8);
        ram[2u * i + 1u] = (uint8_t)pcm;
        fmtx.phase = (phase < 2u) ? (phase + 3u) : (phase - 2u);
    }

    if (fmtx.zeroSyms >= 8u)
        fmtx.endHalf = half;
}

static void modemSysIsr(void *)
{
    uint32_t pending = SOCSYS->MODEM_IRQ;
    if (pending == 0u)
        return;
    SOCSYS->MODEM_IRQ_ACK = pending;

    if ((pending & SYS_INTERP_FM_RX) && afrxActive) {
        uint32_t sw = SOCSYS->FM_ADDR_SW & 3u;
        if (sw == 1u || sw == 2u) {
            uint32_t h = afrxHead;
            if ((h - afrxTail) <= (AFRX_RING - AFRX_HALF)) {
                const volatile uint8_t *src =
                    MODEM_FM_RX_AUDIO + (size_t)(sw - 1u) * AFRX_HALF * 2u;
                int16_t *dst = &afrxRing[h & (AFRX_RING - 1u)];
                for (uint32_t i = 0; i < AFRX_HALF; i++) {
                    dst[i] = (int16_t)(uint16_t)(((uint16_t)src[2u * i] << 8)
                                                 | src[2u * i + 1u]);
                }
                afrxHead = h + AFRX_HALF;
                Thread *w = afrxWaiting;
                afrxWaiting = nullptr;
                if (w != nullptr)
                    w->IRQwakeup();
            } else {
                afrxDrops = afrxDrops + 1u;
            }
        }
    }

    if ((pending & SYS_INTERP_FM_TX) && fmtx.active) {
        uint8_t writable = (uint8_t)(SOCSYS->FM_ADDR_SW & 3u);
        if ((writable == 1u || writable == 2u)
            && (writable != fmtx.writableHalf)) {
            fmtx.writableHalf = writable;
            if (fmtx.lead != 0u) {
                fmtx.lead--;
            } else if (writable == fmtx.endHalf) {
                SOCSYS->FM_PTT = 0u;
                fmtx.done = true;
                fmtx.active = false;
            } else if (fmtx.endHalf == 0u) {
                fmtxFillHalfIsr(writable);
            } else {
                volatile uint8_t *ram =
                    MODEM_FM_TX_AUDIO + (size_t)(writable - 1u) * FMTX_HALF * 2u;
                for (unsigned i = 0; i < 2u * FMTX_HALF; i++)
                    ram[i] = 0u;
            }
            Thread *w = fmtx.waiting;
            fmtx.waiting = nullptr;
            if (w != nullptr)
                w->IRQwakeup();
        }
    }
}

uint32_t hrc7000_dm32_sig_center(uint8_t tx_center)
{
    return ((uint32_t)tx_center << 24) | ((uint32_t)tx_center << 16);
}

uint32_t hrc7000_dm32_mod_bias(uint8_t tx_center, uint16_t modcal)
{
    return (((uint32_t)tx_center + 384u) << 16) | modcal;
}

static uint32_t scaleModByte(uint32_t b, uint16_t dev_outer_hz)
{
    /* Factory modcal is calibrated at DMR +/-1944 Hz outer deviation. */
    uint32_t v = (b * dev_outer_hz + 972u) / 1944u;
    if (v < 1u)
        v = 1u;
    if (v > 255u)
        v = 255u;
    return v;
}

uint32_t hrc7000_dm32_scale_mod_bias(uint32_t dmr_mod_bias, uint16_t dev_outer_hz)
{
    uint32_t m2 = scaleModByte((dmr_mod_bias >> 8) & 0xFFu, dev_outer_hz);
    uint32_t m1 = scaleModByte(dmr_mod_bias & 0xFFu, dev_outer_hz);
    return (dmr_mod_bias & 0xFFFF0000u) | (m2 << 8) | m1;
}

void hrc7000_dm32_audio_bits(uint32_t set, uint32_t clear)
{
    FastGlobalIrqLock lock;
    audioBitsLocked(set, clear);
}

void hrc7000_dm32_set_mic_gain(uint8_t db)
{
    if (db > 42u)
        db = 42u;
    micGainDb = db;
    HRC_CODEC_REG(C7_CODEC_GCR_ADCL) = (uint8_t)(0x80u | db);
}

void hrc7000_dm32_set_dac_gain(uint8_t code)
{
    dacGainCode = (uint8_t)(code & 0x3Fu);
    HRC_CODEC_REG(C7_CODEC_GCR_DACL) = (uint8_t)(0x80u | dacGainCode);
}

void hrc7000_dm32_set_rx_invert(bool invert)
{
    if (invert)
        SOCSYS->RF_MODE |= RF_MODE_RX_INVERT;
    else
        SOCSYS->RF_MODE &= ~RF_MODE_RX_INVERT;
}

void hrc7000_dm32_init(uint8_t tx_center)
{
    /* Enable DAC B/C analog bias (DAC_C = 0x06E2, DAC_B = 0) */
    DAC_HW->PD_MODE_EN = 0u;
    DAC_HW->PD_CTRL = 0x01u; /* channel A down, B and C on */
    DAC_HW->DATA_B = 0u;
    DAC_HW->DATA_C = 0x06E2u;

    SOCSYS->FM_BANDWIDTH = 0x5Fu;
    SOCSYS->FM_DEV_COEF = 0x33500u;

    /* Internal audio codec reset & init (RadioFoundry hardware-dm32.md 9.1) */
    SOCSYS->SYS_SOFT_RSTN &= ~0x10u;
    spinWait(400u);
    HRC_CODEC_REG(C7_CODEC_AICR_DAC) = 0xC0u;
    HRC_CODEC_REG(C7_CODEC_AICR_ADC) = 0xC0u;
    HRC_CODEC_REG(C7_CODEC_CR_MIC1) = 0x00u;
    HRC_CODEC_REG(C7_CODEC_CR_MIC2) = 0x70u;
    HRC_CODEC_REG(C7_CODEC_CR_DAC) = 0x20u;
    HRC_CODEC_REG(C7_CODEC_CR_ADC) = 0x20u;
    HRC_CODEC_REG(C7_CODEC_CR_VIC) = 0x0Cu;
    HRC_CODEC_REG(C7_CODEC_CR_CK) = 0x40u;
    HRC_CODEC_REG(C7_CODEC_GCR_DACL) = (uint8_t)(0x80u | dacGainCode);
    HRC_CODEC_REG(C7_CODEC_GCR_MIC1) = 0x00u;
    HRC_CODEC_REG(C7_CODEC_GCR_ADCL) = (uint8_t)(0x80u | micGainDb);
    HRC_CODEC_REG(C7_CODEC_CR_DAC_AGC) = 0x00u;
    HRC_CODEC_REG(C7_CODEC_CR_ADC_AGC) = 0x00u;
    HRC_CODEC_REG(C7_CODEC_DR_ADC_AGC) = 0x34u;
    SOCSYS->LINEOUT_CTRL = 0x01u;

    SOCSYS->SIG_CENTER = hrc7000_dm32_sig_center(tx_center);
    SOCSYS->RF_MOD_BIAS = hrc7000_dm32_mod_bias(tx_center, 0x4D4Du);
    SOCSYS->RF_MODE = RF_MODE_VALUE;
    SOCSYS->DEV_LIMITER = 0x0000FF00u;
    SOCSYS->SYS_SOFT_RSTN = 0x190u;
    SOCSYS->BB_DAC_CTRL = 0x8000001Bu;
    SOCSYS->BB_ADC_CTRL |= 0x41C3u;

    audioCtlShadow = 0x02u; /* I2S_SLAVE */
    SOCSYS->AUDIO_CONTROL = audioCtlShadow;
    SOCSYS->AUDIO_BUFFER_CLR = 0x03u;

    SOCSYS->RX_IF_FREQ = 0x0BB800u;
    SOCSYS->TX_IF_FREQ = 0x0BB800u;
    SOCSYS->RX_AGC = 0x36B0u;
    SOCSYS->RF_CONTROL = 0x00041A1Au;
    SOCSYS->WORK_MODE = WORK_MODE_FM_MOD;

    SOCSYS->FM_TONE1 = FM_TONE1_DEFAULT;
    SOCSYS->FM_TONE2 = FM_TONE2_DEFAULT;
    SOCSYS->FM_TONE3 = FM_TONE3_DEFAULT;
    SOCSYS->FM_TONE4 = FM_TONE4_DEFAULT;
    subaudioDev = SUBAUDIO_DEV_RESET;
    SOCSYS->SUBVOICE_COEF =
        (SOCSYS->SUBVOICE_COEF & ~0xFF00u) | ((uint32_t)subaudioDev << 8);
    hrc7000_dm32_set_mic_gain(micGainDb);

    SOCSYS->SYS_INTERP_MASK = 0u;
    SOCSYS->MODEM_IRQ_ACK = 0xFFFFFFFFu;

    if (!irqRegistered) {
        GlobalIrqLock lock;
        IRQregisterIrq(lock, HRC7000_IRQ_MODEM_SYS, &modemSysIsr, nullptr);
        irqRegistered = true;
    }
}

void hrc7000_dm32_fm_rx(bool wide)
{
    SOCSYS->FM_BANDWIDTH = wide ? 0x4Fu : 0x40u;
    SOCSYS->FM_DEV_COEF = wide ? 0x40A20u : 0x40A25u;
    SOCSYS->FM_PTT = 0u;
    hrc7000_dm32_audio_bits(0u, AUDIO_CONTROL_FM_PLAY);
    HRC_CODEC_REG(C7_CODEC_GCR_DACL) = (uint8_t)(0x80u | dacGainCode);
    SOCSYS->WORK_MODE = WORK_MODE_FM_MOD;
}

void hrc7000_dm32_fm_tx(bool wide, uint32_t mod_bias)
{
    uint8_t lim = wide ? FM_TX_LIMIT_25K : FM_TX_LIMIT_12K5;
    SOCSYS->RF_MOD_BIAS = mod_bias;
    SOCSYS->FM_BANDWIDTH = wide ? 0x5Fu : 0x50u;
    SOCSYS->FM_DEV_COEF = ((uint32_t)lim << 16) | (wide ? 0x0A20u : 0x0A25u);

    uint32_t sv = wide ? ((uint32_t)subaudioDev * 2u) : (uint32_t)subaudioDev;
    if (SOCSYS->FM_MOD & FM_MOD_CDCSS) {
        sv *= 3u;
        if (sv > 0x7Fu)
            sv = 0x7Fu;
    } else if (sv > 0xFFu) {
        sv = 0xFFu;
    }
    SOCSYS->SUBVOICE_COEF = (SOCSYS->SUBVOICE_COEF & ~0xFF00u) | (sv << 8);
    hrc7000_dm32_audio_bits(0u, AUDIO_CONTROL_FM_PLAY);
    SOCSYS->WORK_MODE = WORK_MODE_FM_MOD;
    SOCSYS->FM_PTT = 1u;
}

void hrc7000_dm32_fm_idle(void)
{
    hrc7000_dm32_tx_tone(0u, false);
    SOCSYS->FM_PTT = 0u;
    hrc7000_dm32_audio_bits(0u, AUDIO_CONTROL_FM_PLAY);
}

void hrc7000_dm32_set_subtone(bool tx, hrc_tone_t type, uint16_t value)
{
    uint32_t mod = SOCSYS->FM_MOD
                 & ~(FM_MOD_CTCSS | FM_MOD_CDCSS | FM_MOD_CDCSS_TX_INV
                     | FM_MOD_CDCSS_RX_INV);
    if (type == HRC_TONE_CTCSS) {
        uint8_t addr = 0;
        for (uint8_t i = 1; i < (sizeof(ctcssByAddr) / sizeof(ctcssByAddr[0]));
             ++i) {
            if (ctcssByAddr[i] == value) {
                addr = i;
                break;
            }
        }
        uint32_t a = SOCSYS->CTCSS_ADDR;
        a = tx ? ((a & ~0xFFu) | addr)
               : ((a & ~0xFF00u) | ((uint32_t)addr << 8));
        SOCSYS->CTCSS_ADDR = a;
        if (addr == 0) {
            uint32_t step = (((uint32_t)value * 65536u) + 5000u) / 10000u;
            SOCSYS->USER_DEFINE_CTC = (1u << 31) | (step & 0x1FFFFFu);
        } else {
            SOCSYS->USER_DEFINE_CTC = 0u;
        }
        mod |= FM_MOD_CTCSS;
    } else if (type == HRC_TONE_DCS || type == HRC_TONE_DCS_INV) {
        uint32_t c = SOCSYS->CDCSS_ADDR;
        c = tx ? ((c & ~0x1FFu) | (value & 0x1FFu))
               : ((c & ~0x1FF0000u) | ((uint32_t)(value & 0x1FFu) << 16));
        SOCSYS->CDCSS_ADDR = c;
        mod |= FM_MOD_CDCSS | FM_MOD_CDCSS_TURN_OFF;
        if (type == HRC_TONE_DCS_INV)
            mod |= tx ? FM_MOD_CDCSS_TX_INV : FM_MOD_CDCSS_RX_INV;
    }
    SOCSYS->FM_MOD = mod;
}

void hrc7000_dm32_tx_tone(uint16_t hz, bool wide)
{
    if (hz != 0u) {
        if (!toneActive)
            savedSubvoice = SOCSYS->SUBVOICE_COEF;
        uint8_t dev = wide ? 0xFFu : 0xC0u;
        uint32_t step = ((uint32_t)hz * 2048u + 500u) / 1000u;
        SOCSYS->SUBVOICE_COEF =
            (savedSubvoice & ~0xFF00u) | ((uint32_t)dev << 8);
        SOCSYS->FM_TONE1 = (step << 16) | (FM_TONE1_DEFAULT & 0xFFFFu);
        SOCSYS->FM_TONE3 = (step << 16) | (FM_TONE3_DEFAULT & 0xFFFFu);
        SOCSYS->FM_MOD |= FM_MOD_DTMF;
        SOCSYS->TONE_SEND_CTRL = 0x81u;
        toneActive = true;
    } else if (toneActive) {
        SOCSYS->TONE_SEND_CTRL = 0u;
        SOCSYS->FM_MOD &= ~FM_MOD_DTMF;
        SOCSYS->FM_TONE1 = FM_TONE1_DEFAULT;
        SOCSYS->FM_TONE3 = FM_TONE3_DEFAULT;
        SOCSYS->SUBVOICE_COEF = savedSubvoice;
        toneActive = false;
    }
}

void hrc7000_dm32_tx_dtmf(uint8_t digit, bool wide)
{
    if ((digit == 0u) || (digit > 16u)) {
        hrc7000_dm32_tx_tone(0u, false);
        return;
    }

    if (!toneActive)
        savedSubvoice = SOCSYS->SUBVOICE_COEF;
    uint8_t dev = wide ? 0xE0u : 0xA8u;
    uint32_t stepLo = ((uint32_t)dtmfFreqs[digit - 1u][0] * 2048u + 500u) / 1000u;
    uint32_t stepHi = ((uint32_t)dtmfFreqs[digit - 1u][1] * 2048u + 500u) / 1000u;
    SOCSYS->SUBVOICE_COEF = (savedSubvoice & ~0xFF00u) | ((uint32_t)dev << 8);
    SOCSYS->FM_TONE1 = (stepLo << 16) | (FM_TONE1_DEFAULT & 0xFFFFu);
    SOCSYS->FM_TONE3 = (stepHi << 16) | (FM_TONE3_DEFAULT & 0xFFFFu);
    SOCSYS->FM_MOD |= FM_MOD_DTMF;
    SOCSYS->TONE_SEND_CTRL = 0x81u;
    toneActive = true;
}

/* --- 8 kHz raw discriminator AF capture --- */
void hrc7000_dm32_afrx_start(void)
{
    FastGlobalIrqLock lock;
    afrxHead = 0;
    afrxTail = 0;
    afrxWaiting = nullptr;
    SOCSYS->LAYER2_TXRX_CTRL = 0u;
    SOCSYS->LAYER2_SLOTON = 0u;
    SOCSYS->LAYER2_CONTROL = 0xC0u;
    SOCSYS->FM_PTT = 0u;
    audioBitsLocked(0u, AUDIO_CONTROL_FM_PLAY);
    SOCSYS->FM_BANDWIDTH = 0x00u;    /* flat discriminator: no BPF, no de-emphasis */
    SOCSYS->FM_DEV_COEF = 0x40A25u;  /* 12.5 kHz receive */
    SOCSYS->WORK_MODE = WORK_MODE_FM_MOD;
    SOCSYS->MODEM_IRQ_ACK = SYS_INTERP_FM_RX;
    afrxActive = true;
    SOCSYS->SYS_INTERP_MASK |= SYS_INTERP_FM_RX;
}

void hrc7000_dm32_afrx_tap_fm(bool enable)
{
    FastGlobalIrqLock lock;
    if (enable) {
        afrxHead = 0;
        afrxTail = 0;
        afrxWaiting = nullptr;
        /* Keep DMR Layer-2 engine idle so SYS_INTERP_FM_RX streams 8 kHz PCM
         * alongside normal FM speaker playback (AUDIO_CONTROL_FM_PLAY). */
        SOCSYS->LAYER2_TXRX_CTRL = 0u;
        SOCSYS->LAYER2_SLOTON = 0u;
        SOCSYS->LAYER2_CONTROL = 0xC0u;
        SOCSYS->FM_PTT = 0u;
        SOCSYS->WORK_MODE = WORK_MODE_FM_MOD;
        SOCSYS->MODEM_IRQ_ACK = SYS_INTERP_FM_RX;
        afrxActive = true;
        SOCSYS->SYS_INTERP_MASK |= SYS_INTERP_FM_RX;
    } else {
        afrxActive = false;
        SOCSYS->SYS_INTERP_MASK &= ~SYS_INTERP_FM_RX;
        SOCSYS->MODEM_IRQ_ACK = SYS_INTERP_FM_RX;
        Thread *w = afrxWaiting;
        afrxWaiting = nullptr;
        if (w != nullptr)
            w->IRQwakeup();
    }
}

void hrc7000_dm32_afrx_stop(void)
{
    FastGlobalIrqLock lock;
    afrxActive = false;
    SOCSYS->SYS_INTERP_MASK &= ~SYS_INTERP_FM_RX;
    SOCSYS->MODEM_IRQ_ACK = SYS_INTERP_FM_RX;
    Thread *w = afrxWaiting;
    afrxWaiting = nullptr;
    if (w != nullptr)
        w->IRQwakeup();
}

uint32_t hrc7000_dm32_afrx_drops(void)
{
    return afrxDrops;
}

bool hrc7000_dm32_afrx_running(void)
{
    return afrxActive;
}

size_t hrc7000_dm32_afrx_read(int16_t *dst, size_t max_samples,
                              uint32_t timeout_ms)
{
    if (!afrxActive || dst == nullptr || max_samples == 0)
        return 0;

    long long deadline = getTime() + (long long)timeout_ms * 1000000LL;
    {
        FastGlobalIrqLock lock;
        while (afrxActive && (afrxHead == afrxTail)) {
            afrxWaiting = Thread::getCurrentThread();
            if (Thread::IRQglobalIrqUnlockAndTimedWait(lock, deadline)
                == TimedWaitResult::Timeout) {
                afrxWaiting = nullptr;
                break;
            }
        }
    }

    uint32_t t = afrxTail;
    uint32_t avail = afrxHead - t;
    if (avail == 0)
        return 0;
    if (avail > max_samples)
        avail = (uint32_t)max_samples;

    for (uint32_t i = 0; i < avail; i++)
        dst[i] = afrxRing[(t + i) & (AFRX_RING - 1u)];
    __atomic_thread_fence(__ATOMIC_RELEASE);
    afrxTail = t + avail;
    return avail;
}

/* --- Unified FM-RAM TX start / stop --- */
static void fmtxStart(fmtx_mode_t mode, bool rf_b, uint32_t dmr_mod_bias,
                      uint16_t dev_outer_hz)
{
    hrc7000_dm32_afrx_stop();
    fmtxStatSyms = 0u;
    fmtxStatUnderSyms = 0u;
    fmtxStatUnderEvents = 0u;
    fmtxStatGotData = false;
    fmtxStatInUnder = false;

    FastGlobalIrqLock lock;
    memset(&fmtx, 0, sizeof(fmtx));
    fmtx.mode = mode;
    fmtx.rfB = rf_b;
    fmtx.savedMask = SOCSYS->SYS_INTERP_MASK;
    fmtx.savedBw = SOCSYS->FM_BANDWIDTH;
    fmtx.savedCoef = SOCSYS->FM_DEV_COEF;
    fmtx.savedFmMod = SOCSYS->FM_MOD;
    fmtx.savedModBias = SOCSYS->RF_MOD_BIAS;
    /* Read live hardware PCM_EN (mic capture may have enabled it directly) */
    fmtx.savedAudioSrc = SOCSYS->AUDIO_CONTROL & AUDIO_CONTROL_PCM_EN;

    SOCSYS->LAYER2_TXRX_CTRL = 0u;
    SOCSYS->LAYER2_SLOTON = 0u;
    SOCSYS->LAYER2_CONTROL = 0xC0u;
    SOCSYS->FM_PTT = 0u;
    SOCSYS->WORK_MODE = WORK_MODE_FM_MOD;
    SOCSYS->FM_BANDWIDTH = 0x00u; /* bypass voice BPF and pre-emphasis */
    /* M17 4FSK RRC (+/-2.4 kHz outer, +/-3.2 kHz overshoot peaks) and APRS
     * Bell 202 (+/-3 kHz) need 25 kHz FM gain (0xF0A20) so +/-16384 steady
     * state hits full deviation with linear headroom. D-Star GMSK (+/-1.2 kHz)
     * stays on the proven 12.5 kHz coefficient (0xF0A25). */
    SOCSYS->FM_DEV_COEF = (mode == FMTX_MODE_GMSK) ? 0xF0A25u : 0xF0A20u;
    SOCSYS->FM_MOD = fmtx.savedFmMod & ~FM_MOD_TONES;
    SOCSYS->RF_MOD_BIAS =
        hrc7000_dm32_scale_mod_bias(dmr_mod_bias, dev_outer_hz);
    /* Preserve AUDIO_CONTROL_CAP so mic capture stays intact during digital TX */
    audioBitsLocked(AUDIO_CONTROL_PCM_EN,
                    AUDIO_CONTROL_FM_PLAY | AUDIO_CONTROL_RING_PLAY);

    /* Silence both halves while RF chain settles */
    for (unsigned i = 0; i < 4u * FMTX_HALF; i++)
        MODEM_FM_TX_AUDIO[i] = 0u;

    SOCSYS->MODEM_IRQ_ACK = SYS_INTERP_FM_TX | SYS_INTERP_FM_RX;
    fmtx.lead = 1u;
    fmtx.active = true;
    SOCSYS->SYS_INTERP_MASK = SYS_INTERP_FM_TX;
    SOCSYS->FM_PTT = 1u;
}

extern "C" void hrc7000_dm32_fmtx_stats(uint32_t *syms, uint32_t *underSyms,
                                        uint32_t *underEvents)
{
    if (syms) *syms = fmtxStatSyms;
    if (underSyms) *underSyms = fmtxStatUnderSyms;
    if (underEvents) *underEvents = fmtxStatUnderEvents;
}

static void fmtxStop(void)
{
    if (!fmtx.active && !fmtx.done)
        return;

    fmtx.stopping = true;
    long long deadline = getTime() + 400000000LL; /* 400 ms max drain */
    while (fmtx.active && !fmtx.done && (getTime() < deadline)) {
        FastGlobalIrqLock lock;
        if (fmtx.active && !fmtx.done) {
            fmtx.waiting = Thread::getCurrentThread();
            Thread::IRQglobalIrqUnlockAndTimedWait(lock, deadline);
        }
    }

    FastGlobalIrqLock lock;
    fmtx.active = false;
    fmtx.mode = FMTX_MODE_NONE;
    SOCSYS->FM_PTT = 0u;
    SOCSYS->SYS_INTERP_MASK = fmtx.savedMask;
    SOCSYS->MODEM_IRQ_ACK = SYS_INTERP_FM_TX;
    SOCSYS->FM_BANDWIDTH = fmtx.savedBw;
    SOCSYS->FM_DEV_COEF = fmtx.savedCoef;
    SOCSYS->FM_MOD = fmtx.savedFmMod;
    SOCSYS->RF_MOD_BIAS = fmtx.savedModBias;
    /* Never clear AUDIO_CONTROL_PCM_EN while mic capture (AUDIO_CONTROL_CAP)
     * is still active, or hd2mic_sync() will lose PCM_CAP interrupts! */
    uint32_t keepPcm = (fmtx.savedAudioSrc != 0u)
                     || ((SOCSYS->AUDIO_CONTROL & AUDIO_CONTROL_CAP) != 0u);
    audioBitsLocked(keepPcm ? AUDIO_CONTROL_PCM_EN : 0u,
                    keepPcm ? 0u : AUDIO_CONTROL_PCM_EN);
    fmtx.done = false;
}

static void fmtxPushSymbol(int8_t sym)
{
    /* Bounded 250 ms total deadline: if SYS_INTERP_FM_TX ever stalls, abort
     * FM-RAM TX cleanly instead of locking rtx_thread forever with RED LED on. */
    const long long deadline = getTime() + 250000000LL;
    while (fmtx.active) {
        uint32_t h = fmtx.qHead;
        if ((h - fmtx.qTail) < (FMTX_SYM_Q_SIZE - 1u)) {
            fmtx.symQ[h & (FMTX_SYM_Q_SIZE - 1u)] = sym;
            __atomic_thread_fence(__ATOMIC_RELEASE);
            fmtx.qHead = h + 1u;
            return;
        }
        if (getTime() >= deadline) {
            FastGlobalIrqLock lock;
            fmtx.active = false;
            SOCSYS->FM_PTT = 0u;
            SOCSYS->SYS_INTERP_MASK &= ~SYS_INTERP_FM_TX;
            return;
        }
        FastGlobalIrqLock lock;
        if (fmtx.active && ((fmtx.qHead - fmtx.qTail) >= (FMTX_SYM_Q_SIZE - 1u))) {
            fmtx.waiting = Thread::getCurrentThread();
            Thread::IRQglobalIrqUnlockAndTimedWait(lock,
                                                   getTime() + 40000000LL);
        }
    }
}

/* --- D-Star GMSK TX via HR_C7000 FM sample RAM --- */
void hrc7000_dm32_gmsk_start(bool rf_b, uint32_t dmr_mod_bias)
{
    fmtxStart(FMTX_MODE_GMSK, rf_b, dmr_mod_bias, 1200u);
}

void hrc7000_dm32_gmsk_push_bits(const uint8_t *bits, size_t nbits)
{
    for (size_t i = 0; i < nbits && fmtx.active; ++i)
        fmtxPushSymbol(bits[i] ? 1 : -1);
}

void hrc7000_dm32_gmsk_stop(void)
{
    fmtxStop();
    afcap_txReport('D');
}

/* --- M17 4FSK RRC TX via HR_C7000 FM sample RAM --- */
void hrc7000_dm32_m17_start(bool rf_b, uint32_t dmr_mod_bias,
                            int8_t dev_trim_pct)
{
    int32_t trim = dev_trim_pct;
    if (trim < -40)
        trim = -40;
    else if (trim > 40)
        trim = 40;
    /* With wideband FM_DEV_COEF (0xF0A20), +/-16384 steady +/-3 symbols hit
     * ~+/-2.4 kHz right around nominal DMR mod_bias (1944 Hz reference), with
     * full linear headroom for RRC overshoot up to +/-24000. */
    uint16_t devHz = static_cast<uint16_t>((1944 * (100 + trim)) / 100);
    fmtxStart(FMTX_MODE_M17, rf_b, dmr_mod_bias, devHz);
}

bool hrc7000_dm32_m17_is_active(void)
{
    return fmtx.active && (fmtx.mode == FMTX_MODE_M17);
}

void hrc7000_dm32_m17_push_symbols(const int8_t *syms, size_t nsyms)
{
    for (size_t i = 0; i < nsyms && fmtx.active; ++i)
        fmtxPushSymbol(syms[i]);
}

void hrc7000_dm32_m17_stop(void)
{
    fmtxStop();
    afcap_txReport('M');
}

/* --- Raw 8 kHz PCM TX via HR_C7000 FM sample RAM (APRS Bell 202) --- */
void hrc7000_dm32_afsk_start(uint32_t dmr_mod_bias, uint16_t dev_hz)
{
    fmtxStart(FMTX_MODE_PCM, false, dmr_mod_bias, dev_hz);
}

void hrc7000_dm32_afsk_push_pcm(const int16_t *samples, size_t nsamples)
{
    for (size_t i = 0; i < nsamples && fmtx.active; ++i) {
        const long long deadline = getTime() + 250000000LL;
        while (fmtx.active) {
            uint32_t h = fmtx.qHead;
            if ((h - fmtx.qTail) < (FMTX_PCM_Q_SIZE - 1u)) {
                fmtx.pcmQ[h & (FMTX_PCM_Q_SIZE - 1u)] = samples[i];
                __atomic_thread_fence(__ATOMIC_RELEASE);
                fmtx.qHead = h + 1u;
                break;
            }
            if (getTime() >= deadline) {
                FastGlobalIrqLock lock;
                fmtx.active = false;
                SOCSYS->FM_PTT = 0u;
                SOCSYS->SYS_INTERP_MASK &= ~SYS_INTERP_FM_TX;
                return;
            }
            FastGlobalIrqLock lock;
            if (fmtx.active
                && ((fmtx.qHead - fmtx.qTail) >= (FMTX_PCM_Q_SIZE - 1u))) {
                fmtx.waiting = Thread::getCurrentThread();
                Thread::IRQglobalIrqUnlockAndTimedWait(lock,
                                                       getTime() + 40000000LL);
            }
        }
    }
}

void hrc7000_dm32_afsk_stop(void)
{
    fmtxStop();
}
