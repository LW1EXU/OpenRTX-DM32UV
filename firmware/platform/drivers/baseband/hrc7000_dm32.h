/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 * SPDX-FileCopyrightText: Copyright 2026 The RadioFoundry Authors
 * SPDX-FileCopyrightText: Copyright 2026 lyra XE1POC
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * HR_C7000 baseband, audio codec, 8 kHz AF discriminator capture, and FM-RAM
 * modulators (D-Star GMSK, M17 4FSK RRC, APRS Bell 202 PCM) for the DM-32UV.
 */
#ifndef HRC7000_DM32_H
#define HRC7000_DM32_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    HRC_TONE_NONE = 0,
    HRC_TONE_CTCSS,
    HRC_TONE_DCS,
    HRC_TONE_DCS_INV,
} hrc_tone_t;

/* Power-on init of HR_C7000 modem, internal audio codec, and PIC IRQ 29. */
void hrc7000_dm32_init(uint8_t tx_center);

/* IRQ-safe update of SOCSYS->AUDIO_CONTROL shadow and hardware register. */
void hrc7000_dm32_audio_bits(uint32_t set, uint32_t clear);

/* Calibration word helpers (RadioFoundry hardware-dm32.md 11.3). */
uint32_t hrc7000_dm32_sig_center(uint8_t tx_center);
uint32_t hrc7000_dm32_mod_bias(uint8_t tx_center, uint16_t modcal);
uint32_t hrc7000_dm32_scale_mod_bias(uint32_t dmr_mod_bias, uint16_t dev_outer_hz);

/* Clear/set RF_MODE RX IQ invert (off on RF-B, on on RF-A). */
void hrc7000_dm32_set_rx_invert(bool invert);

/* Analog FM paths */
void hrc7000_dm32_fm_rx(bool wide);
void hrc7000_dm32_fm_tx(bool wide, uint32_t mod_bias);
void hrc7000_dm32_fm_idle(void);
void hrc7000_dm32_set_subtone(bool tx, hrc_tone_t type, uint16_t value);
void hrc7000_dm32_tx_tone(uint16_t hz, bool wide);
/* Hardware DTMF tone generator: digit 0 = off, 1..16 = 0..9, *, #, A..D */
void hrc7000_dm32_tx_dtmf(uint8_t digit, bool wide);
void hrc7000_dm32_set_mic_gain(uint8_t db);
void hrc7000_dm32_set_dac_gain(uint8_t code);

/* 8 kHz raw discriminator AF capture (256-sample halves via MODEM_IRQ bit 14).
 * Used for M17 4FSK RX, D-Star GMSK RX, and APRS AFSK RX. */
void hrc7000_dm32_afrx_start(void);
/* Tap 8 kHz FM RX discriminator in parallel with normal analog FM speaker RX
 * (for silent background APRS RX even with closed squelch). */
void hrc7000_dm32_afrx_tap_fm(bool enable);
void hrc7000_dm32_afrx_stop(void);
size_t hrc7000_dm32_afrx_read(int16_t *dst, size_t max_samples, uint32_t timeout_ms);
bool hrc7000_dm32_afrx_running(void);
/* Medias páginas de 256 muestras descartadas porque el lector no vació el ring a tiempo. */
uint32_t hrc7000_dm32_afrx_drops(void);
/* TX FM-RAM (M17/D-Star): símbolos enviados, símbolos de relleno por cola vacía
 * y cantidad de vaciados, desde el último inicio de TX. */
void hrc7000_dm32_fmtx_stats(uint32_t *syms, uint32_t *underSyms, uint32_t *underEvents);

/* D-Star 4800 sym/s GMSK transmit through HR_C7000 FM sample RAM (MODEM_IRQ bit 15).
 * Polyphase Gaussian shaper: BT=0.45 pre-equalized for RF-A, BT=0.49 for RF-B. */
void hrc7000_dm32_gmsk_start(bool rf_b, uint32_t dmr_mod_bias);
/* Push binary symbols (each byte: non-zero = +1, zero = -1). Blocks if queue full. */
void hrc7000_dm32_gmsk_push_bits(const uint8_t *bits, size_t nbits);
/* Drain remaining queued symbols and stop GMSK TX cleanly. */
void hrc7000_dm32_gmsk_stop(void);

/* M17 4800 sym/s 4FSK RRC (alpha=0.5) transmit through HR_C7000 FM sample RAM
 * (MODEM_IRQ bit 15, wideband 25 kHz gain). dev_trim_pct adjusts outer
 * deviation (-40..+40%) around nominal +/-2400 Hz. */
void hrc7000_dm32_m17_start(bool rf_b, uint32_t dmr_mod_bias, int8_t dev_trim_pct);
bool hrc7000_dm32_m17_is_active(void);
/* Push 4FSK symbol levels (-3, -1, +1, +3). Blocks if queue full. */
void hrc7000_dm32_m17_push_symbols(const int8_t *syms, size_t nsyms);
/* Drain remaining queued symbols and stop M17 FM-RAM TX cleanly. */
void hrc7000_dm32_m17_stop(void);

/* Raw 8 kHz PCM transmit through HR_C7000 FM sample RAM (for APRS Bell 202 AFSK). */
void hrc7000_dm32_afsk_start(uint32_t dmr_mod_bias, uint16_t dev_hz);
void hrc7000_dm32_afsk_push_pcm(const int16_t *samples, size_t nsamples);
void hrc7000_dm32_afsk_stop(void);

#ifdef __cplusplus
}
#endif

#endif /* HRC7000_DM32_H */
