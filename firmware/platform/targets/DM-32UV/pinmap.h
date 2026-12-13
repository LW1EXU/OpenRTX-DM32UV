/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Baofeng DM-32UV board pin map.  Every value comes from RadioFoundry's
 * docs/spec/hardware-dm32.md (MIT), cited as "RF <section>"; "measured" there
 * means checked on a DM-32UV.
 */
#ifndef DM32UV_PINMAP_H
#define DM32UV_PINMAP_H

#include "registers.h"

/*
 * Pad-mux words, written whole (RF 5.1).  IO_DIPLEX0: JTAG and I2C0 as
 * peripherals, PTA7/8 GPIO (FD6818 bus), UART1 RXD on PTA9, PWM0 on PTA15 (LCD
 * backlight), the rest GPIO.  IO_DIPLEX1: SPI0 SCLK/MOSI/MISO to the SPI master
 * (data flash), the rest GPIO.  IO_DIPLEX2: the i8080 LCD controller owns CS,
 * RS, WR and DB0-DB7 (PTC3-5, PTC7-14), RD (PTC6) stays a GPIO held high, ADC
 * channels B and C analog, DAC B and C on their pins (RF 3.7, 3.8, 3.10).  The
 * keypad scan sets bits 9-15 to take DB0-DB6 back as GPIOs (RF 6.1).
 */
#define DM32_DIPLEX0 0xFFFDFD80u
#define DM32_DIPLEX1 0xFFFFFE07u
#define DM32_DIPLEX2_LCD 0x0FC80100u
#define DM32_DIPLEX2_KEYS (DM32_DIPLEX2_LCD | (0x3FFu << 9))

/*
 * Pad pull enables, SOCSYS 0x40/0x44/0x48 (0 = pull on), as the radio's own
 * firmware sets them; the per-pin meaning is not mapped (RF 5.1).
 */
#define DM32_IOMGR_REN0 (0xFFFBFFEFu & 0xFEFFFFFFu)
#define DM32_IOMGR_REN1 0x00FFFFFFu
#define DM32_IOMGR_REN2 (0x0FFFFF70u | 0x0C000000u)
#define DM32_IOMGR_REN(n) (*(volatile uint32_t *)(0x11000040u + 4u * (n)))

/* Data flash on SPI0 (PTA20-22 via IO_DIPLEX1), select by hand (RF 3.2, 10) */
#define FLASH_CS &GpioA, 18 /* active-low */

/* Power (RF 6.5) */
#define PWR_SW GPIOA, 16   /* power knob: 1 = turned off */
#define PWR_HOLD GPIOA, 17 /* power latch: 1 = keep the radio on */

/* LEDs, active-high; colors checked on a radio (RF 5, 16 #14) */
#define GREEN_LED GPIOB, 0
#define RED_LED GPIOB, 1

/* LCD (RF 3.10, 5) */
#define LCD_BKLIGHT GPIOA, 15 /* PWM0 output, high = on */
#define LCD_RST GPIOC, 2      /* panel reset, active-low */
#define LCD_RD GPIOC, 6       /* i8080 RD, held high as a GPIO */
#define LCD_DB5 GPIOC, 12     /* GPIO during a keypad scan, idles high */
#define LCD_DB6 GPIOC, 13     /* GPIO during a keypad scan, idles low */

/* Keys (RF 6.1-6.3) */
#define PTT_SW GPIOB, 11     /* active-low; also UART0 RXD from the cable */
#define ENC_B GPIOB, 6       /* rotary encoder B */
#define ENC_A GPIOB, 7       /* rotary encoder A */
#define KEY_BKLIGHT GPIOB, 8 /* keypad backlight, high = on */

/*
 * 5x4 keypad matrix.  Rows are LCD DB0-DB4 (PTC7-11), driven low one at a
 * time; columns are PTB17-20, read low when a key closes.  SK1 and SK2 pull
 * columns 3 and 4 low with no row driven (RF 6.1, 6.2).
 */
#define KBD_ROW_SHIFT 7u
#define KBD_COL_SHIFT 17u
#define KBD_ROW_COUNT 5u
#define KBD_COL_COUNT 4u
#define KBD_ROW(n) GPIOC, (KBD_ROW_SHIFT + (n))
#define KBD_COL(n) GPIOB, (KBD_COL_SHIFT + (n))

/* FD6818 3-wire bit-banged RF bus (RF 5, 8.1) */
#define FD_CLK GPIOA, 7
#define FD_DATA GPIOA, 8
#define FD_CS GPIOA, 24

/* RF front-end & audio path selects (RF 5, 8.5, 9) */
#define VHF_LNA GPIOB, 2     /* active-high */
#define UHF_PA GPIOB, 3      /* active-high */
#define UHF_LNA GPIOB, 4     /* active-high */
#define GPS_PWR GPIOB, 12    /* ATGM336H power: active-LOW (0 = ON, RF 12) */
#define MIC_PATH GPIOB, 14   /* 1 = FM analog mic, 0 = HR_C7000 codec */
#define SPK_SOURCE GPIOB, 15 /* 1 = FD6818 direct FM audio, 0 = HR_C7000 codec */
#define AMP_EN GPIOB, 21     /* 1 = speaker amplifier enabled */
#define VHF_PA GPIOB, 23     /* active-high */

#endif /* DM32UV_PINMAP_H */
