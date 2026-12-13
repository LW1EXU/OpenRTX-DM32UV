/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Polled GPS driver for the Baofeng DM-32UV (ATGM336H module).
 *
 * Hardware facts (RadioFoundry docs/spec/hardware-dm32.md §12):
 *  - UART1 (DesignWare 16550 @ 0x14040000), 9600 8N1, APB clock 84 MHz.
 *  - RXD on PTA9 (already muxed by DM32_DIPLEX0 in platform_init).
 *  - Power enable on PTB12, ACTIVE-LOW (0 = GPS powered ON, 1 = OFF).
 */
#include "gps_DM32UV.h"
#include "hwconfig.h"
#include "registers.h"
#include "pinmap.h"
#include "peripherals/gpio.h"
#include "nmea_rbuf.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* DM-32UV APB peripheral clock is 84 MHz (vs 42 MHz on HD2) */
#define GPS_UART_CLK_HZ 84000000u
#define GPS_BAUD 9600u

static struct nmeaRbuf nmea;
static bool initialized = false;
static bool powered = false;

static void gps_setBaud(uint32_t baud)
{
    uint32_t divisor = (GPS_UART_CLK_HZ + (8u * baud)) / (16u * baud);
    if (divisor == 0u)
        divisor = 1u;

    UART1->LCR = UART1->LCR | UART_LCR_DLAB;
    UART1->DLL = divisor & 0xffu;
    UART1->DLH = (divisor >> 8) & 0xffu;
    UART1->LCR = UART_LCR_8N1;
}

static void gps_uart_bringup(void)
{
    UART1->FCR = UART_FCR_ENABLE;
    UART1->IER = 0u; /* polled: no UART interrupts */
    gps_setBaud(GPS_BAUD);
    nmeaRbuf_reset(&nmea);
}

static void gps_drain(void)
{
    while ((UART1->LSR & UART_LSR_DR) != 0u)
        nmeaRbuf_putChar(&nmea, (char)(UART1->RBR & 0xffu));
}

static void gps_DM32UV_enable(void *priv)
{
    (void)priv;
    gpio_clearPin(GPS_PWR); /* Active-low: 0 = power ON */
    powered = true;
    gps_uart_bringup();
    gps_drain();
}

static void gps_DM32UV_disable(void *priv)
{
    (void)priv;
    gpio_setPin(GPS_PWR); /* Active-low: 1 = power OFF */
    powered = false;
}

static int gps_DM32UV_getSentence(void *priv, char *buf, const size_t bufSize)
{
    (void)priv;
    if (!initialized || !powered)
        return 0;

    gps_drain();
    return nmeaRbuf_getSentence(&nmea, buf, bufSize);
}

const struct gpsDevice *gps_DM32UV_init(void)
{
    if (!initialized) {
        /* Default OFF at boot to save battery until user enables GPS */
        gpio_setPin(GPS_PWR);
        gpio_setMode(GPS_PWR, OUTPUT);
        powered = false;
        gps_uart_bringup();
        initialized = true;
    }

    static const struct gpsDevice dev = {
        .priv = NULL,
        .enable = gps_DM32UV_enable,
        .disable = gps_DM32UV_disable,
        .getSentence = gps_DM32UV_getSentence,
    };
    return &dev;
}
