/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HWCONFIG_H
#define HWCONFIG_H

#include "registers.h"
#include "peripherals/adc.h"
#include "peripherals/i2c.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Screen: 240x320 portrait ST7789-class TFT, RGB565, on the chip's i8080 bus
 * (RadioFoundry docs/spec/hardware-dm32.md 7) */
#define CONFIG_SCREEN_WIDTH 240
#define CONFIG_SCREEN_HEIGHT 320
#define CONFIG_PIX_FMT_RGB565

/* LCD backlight is a PWM-dimmed LED */
#define CONFIG_SCREEN_BRIGHTNESS

/* On-SoC real-time clock (32.768 kHz crystal, coin-cell backed) */
#define CONFIG_RTC

/* Built-in ATGM336H GPS receiver on UART1 (9600 8N1, PTB12 active-low) */
#define CONFIG_GPS
#define CONFIG_NMEA_RBUF_SIZE 256

/* Battery: 2-cell Li-Ion (8.2 V full) */
#define CONFIG_BAT_LIION
#define CONFIG_BAT_NCELLS 2

/* Digital modes: M17 (HR_C7000 FM-RAM 4FSK TX + 8 kHz AF RX) and D-Star (GMSK + AMBE2400) */
#define CONFIG_M17
#define CONFIG_M17_HW_MODULATOR
#define CONFIG_M17_HW_DEMODULATOR
#define CONFIG_DSTAR
#define CONFIG_RTX_RF_SQUELCH
#define CONFIG_MIC_GAIN 2

/* Channels, zones and contacts are not implemented yet: hide their menus */
#define CONFIG_NO_CODEPLUG

/* On-chip ADC channels (HR_C7000 ADC block). */
enum AdcChannels {
    ADC_VBAT_CH = 2, /* battery pack, channel C (hardware-dm32.md 3.7) */
};

/* Board device instances (defined in hwconfig.c). */
extern const struct Adc adc1;
extern const struct i2cDevice i2c2; /* internal RTC bus */

#ifdef __cplusplus
}
#endif

#endif /* HWCONFIG_H */
