/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Baofeng DM-32UV platform layer.  The miosix board (hrc7000_dm32uv) already
 * holds the power latch, puts the transmitter in its safe state, turns the
 * watchdog off, speeds up the XIP flash and brings up the UART0 console and
 * the LEDs; this file owns the OpenRTX-facing HAL.
 *
 * Hardware facts: RadioFoundry docs/spec/hardware-dm32.md (MIT), "RF <n>".
 */

#include <string.h>
#include "interfaces/platform.h"
#include "interfaces/nvmem.h"
#include "interfaces/audio.h"
#include "interfaces/delays.h"
#include "core/state.h"
#include "peripherals/gpio.h"
#include "peripherals/rtc.h"
#include "drivers/ADC/adcHrc7000.h"
#include "drivers/backlight/backlight.h"
#include "drivers/GPS/gps_DM32UV.h"
#include "hwconfig.h"
#include "pinmap.h"

/* hwInfo lives in hwconfig.c (extern'd here to avoid an include cycle). */
extern const hwInfo_t hwInfo;

void platform_init()
{
    /* Pad mux as the radio's own firmware sets it (RF 5.1), written whole.
     * IO_DIPLEX2 also makes the battery pad analog, so it goes in before the
     * first battery reading; the display and keypad drivers share it later. */
    SOCSYS->IO_DIPLEX0 = DM32_DIPLEX0;
    SOCSYS->IO_DIPLEX1 = DM32_DIPLEX1;
    SOCSYS->IO_DIPLEX2 = DM32_DIPLEX2_LCD;
    DM32_IOMGR_REN(0) = DM32_IOMGR_REN0;
    DM32_IOMGR_REN(1) = DM32_IOMGR_REN1;
    DM32_IOMGR_REN(2) = DM32_IOMGR_REN2;

    gpio_setMode(PWR_SW, INPUT);
    gpio_setMode(PTT_SW, INPUT);
    gpio_setMode(GREEN_LED, OUTPUT);
    gpio_setMode(RED_LED, OUTPUT);

    /* Keypad backlight: the display backlight driver switches it */
    gpio_clearPin(KEY_BKLIGHT);
    gpio_setMode(KEY_BKLIGHT, OUTPUT);

    adcHrc7000_init(&adc1); /* battery on ADC_VBAT_CH */
    rtc_init();
    nvm_init(); /* settings and VFO, read by state_init() right after */
    audio_init();
}

void platform_terminate()
{
    /* Immediately cut RF power amplifiers and DAC B bias as first shutdown action */
    if ((DAC_HW->PD_CTRL & (1u << 1)) == 0u)
        DAC_HW->DATA_B = 0u;
    gpio_clearPin(UHF_PA);
    gpio_clearPin(VHF_PA);
    audio_terminate();
    backlight_terminate();
    gpio_clearPin(KEY_BKLIGHT);
    platform_ledOff(GREEN);
    platform_ledOff(RED);
    nvm_terminate(); /* after state_terminate() saved the settings */
    rtc_terminate();

    /* The power latch is dropped by the miosix bsp shutdown() when main()
     * returns. */
}

const hwInfo_t *platform_getHwInfo()
{
    return &hwInfo;
}

bool platform_pwrButtonStatus()
{
    return gpio_readPin(PWR_SW) == 0; /* 1 = knob turned off (RF 6.5) */
}

/* --- Banco APRS: órdenes de texto por el cable de programación ---
 * Los bytes que ya se leen y descartan en platform_getPttStatus() se juntan en
 * una línea; al llegar '\n' queda una orden lista para rtx (sin hilos nuevos). */
static char benchLine[64];
static uint8_t benchLen = 0u;
static char benchCmd[64];
static volatile bool benchReady = false;
/* PTT virtual del banco (D-Star/M17 TX por cable): activo hasta este tick.
 * "STOP" por el cable lo corta en el acto, aun en plena transmisión. */
static volatile long long benchPttUntil = 0;

void platform_dm32uv_benchPtt(uint32_t ms)
{
    if (ms > 15000u)
        ms = 15000u;
    benchPttUntil = (ms == 0u) ? 0 : (getTick() + (long long)ms);
}

static inline uint32_t benchIrqOff(void)
{
    uint32_t psr;
    __asm__ volatile("mfcr %0, psr\n\tpsrclr ie" : "=r"(psr) : : "memory");
    return psr;
}

static inline void benchIrqRestore(uint32_t psr)
{
    __asm__ volatile("mtcr %0, psr" : : "r"(psr) : "memory");
}

static void benchByte(uint8_t b)
{
    if ((b == '\n') || (b == '\r')) {
        if ((benchLen == 4u) && (memcmp(benchLine, "STOP", 4) == 0)) {
            benchPttUntil = 0;
            benchLen = 0u;
            return;
        }
        if ((benchLen > 0u) && !benchReady) {
            memcpy(benchCmd, benchLine, benchLen);
            benchCmd[benchLen] = '\0';
            benchReady = true;
        }
        benchLen = 0u;
        return;
    }
    if ((b < 0x20u) || (b > 0x7Eu)) {
        benchLen = 0u;
        return;
    }
    if (benchLen < (sizeof(benchLine) - 1u))
        benchLine[benchLen++] = (char)b;
    else
        benchLen = 0u;
}

bool platform_dm32uv_takeCmd(char *out, size_t n)
{
    if (!benchReady || (out == NULL) || (n == 0u))
        return false;
    uint32_t psr = benchIrqOff();
    strncpy(out, benchCmd, n - 1u);
    out[n - 1u] = '\0';
    benchReady = false;
    benchIrqRestore(psr);
    return true;
}

bool platform_getPttStatus()
{
    if (state.devStatus != RUNNING)
        return false;

    /* Active-low on PTB11, which is shared with UART0 RXD from the programming
     * cable (RF 6.2). Drain up to 32 serial bytes; only treat valid non-zero
     * framed bytes (no break/framing/parity error) as cable traffic so holding
     * PTT low (which generates 0x00 UART BREAK) never causes a 50 ms PTT drop. */
    static volatile long long uartQuietUntil = 0;
    long long now = getTick();
    bool sawSerial = false;

    /* Varios hilos llaman a esta función: la lectura de la UART y el armado
     * de la línea van sin interrupciones (32 bytes como máximo, microsegundos). */
    uint32_t psr = benchIrqOff();
    for (unsigned n = 0; n < 32u; ++n) {
        uint32_t lsr = UART0->LSR;
        if ((lsr & UART_LSR_DR) == 0u)
            break;
        uint8_t b = (uint8_t)(UART0->RBR & 0xFFu);
        if ((b != 0x00u) && ((lsr & 0x1Cu) == 0u)) {
            sawSerial = true;
            benchByte(b);
        }
    }
    benchIrqRestore(psr);
    if (sawSerial)
        uartQuietUntil = now + 50;

    if (now < benchPttUntil)
        return true;

    if (now < uartQuietUntil)
        return false;

    return gpio_readPin(PTT_SW) == 0;
}

void platform_ledOn(led_t led)
{
    switch (led) {
        case GREEN:
            gpio_setPin(GREEN_LED);
            break;
        case RED:
            gpio_setPin(RED_LED);
            break;
        default:
            break;
    }
}

void platform_ledOff(led_t led)
{
    switch (led) {
        case GREEN:
            gpio_clearPin(GREEN_LED);
            break;
        case RED:
            gpio_clearPin(RED_LED);
            break;
        default:
            break;
    }
}

/* --- Battery voltage (on-chip ADC channel C) ----------------------------- */
uint16_t platform_getVbat()
{
    /* Pack volts x 10 = raw / 8.32, calibrated against a meter on a DM-32UV
     * (RF 3.7), so mV = raw * 10000 / 832.  The state task low-pass filters
     * the value, so no averaging here. */
    uint32_t raw = adc_getRawSample(&adc1, ADC_VBAT_CH);
    return (uint16_t)((raw * 10000u) / 832u);
}

/* --- Analog/audio sensing & diagnostics ----------------------------------- */
extern uint8_t hd2mic_getPeakLevel(void);

uint16_t platform_dm32uv_getAdcRaw(uint8_t channel)
{
    return adc_getRawSample(&adc1, channel);
}

uint8_t platform_getMicLevel()
{
    return hd2mic_getPeakLevel();
}

uint8_t platform_getVolumeLevel()
{
    if (!state.settings.spk_vol_bar)
        return 0;
    uint32_t g = state.settings.spk_gain;
    if (g > 100u)
        g = 100u;
    return (uint8_t)((g * 255u) / 100u);
}

int8_t platform_getChSelector()
{
    return 0;
}

void platform_beepStart(uint16_t freq)
{
    (void)freq;
}

void platform_beepStop()
{
}

/* --- RTC ------------------------------------------------------------------ */
datetime_t platform_getCurrentTime()
{
    return rtc_getTime();
}

void platform_setTime(datetime_t t)
{
    rtc_setTime(t);
}

#ifdef CONFIG_GPS
const struct gpsDevice *platform_initGps()
{
    return gps_DM32UV_init();
}
#endif
