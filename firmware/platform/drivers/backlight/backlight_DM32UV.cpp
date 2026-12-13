/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Baofeng DM-32UV LCD backlight: PWM channel 0 out on PTA15.  The keypad
 * backlight (PTB8, on/off only) follows it.
 *
 * Method from RadioFoundry's docs/spec/hardware-dm32.md 3.6 (MIT): with
 * IO_DIPLEX0 bit 17 clear the pin carries PWM0, programmed as CFG = 0x328,
 * PER = 200, FP = on-time, then CFG with LOAD and then EN set.  Fully on and
 * fully off use the pin as a plain GPIO (bit 17 set).
 */

#include "interfaces/display.h"
#include "peripherals/gpio.h"
#include "drivers/backlight/backlight.h"
#include "registers.h"
#include "pinmap.h"
#include <miosix.h>
#include <stdint.h>

#define PWM_CFG_VALUE 0x328u
#define PWM_CFG_LOAD (1u << 2)
#define PWM_CFG_EN (1u << 0)
#define PWM_PERIOD 200u
#define DIPLEX0_PWM0_GPIO (1u << 17) /* set: PTA15 is a GPIO, clear: PWM0 */

/* IO_DIPLEX0 is shared with other pad functions: change one bit atomically */
static void pwm0_pin(bool pwm)
{
    miosix::GlobalIrqLock lock;
    if (pwm)
        SOCSYS->IO_DIPLEX0 &= ~DIPLEX0_PWM0_GPIO;
    else
        SOCSYS->IO_DIPLEX0 |= DIPLEX0_PWM0_GPIO;
}

static void set_level(uint8_t percent)
{
    /* The keypad backlight is on/off only (RF 3.6): lit with the screen */
    if (percent > 0)
        gpio_setPin(KEY_BKLIGHT);
    else
        gpio_clearPin(KEY_BKLIGHT);

    if (percent == 0 || percent >= 100) {
        pwm0_pin(false);
        if (percent > 0)
            gpio_setPin(LCD_BKLIGHT);
        else
            gpio_clearPin(LCD_BKLIGHT);
        return;
    }

    PWM_CH0->CFG = PWM_CFG_VALUE;
    PWM_CH0->PER = PWM_PERIOD;
    PWM_CH0->FP = ((uint32_t)percent * PWM_PERIOD) / 100u;
    PWM_CH0->CFG = PWM_CFG_VALUE | PWM_CFG_LOAD;
    PWM_CH0->CFG = PWM_CFG_VALUE | PWM_CFG_LOAD | PWM_CFG_EN;
    pwm0_pin(true);
}

void backlight_init()
{
    pwm0_pin(false);
    gpio_clearPin(LCD_BKLIGHT);
    gpio_setMode(LCD_BKLIGHT, OUTPUT);
}

void backlight_terminate()
{
    set_level(0);
}

void display_setBacklightLevel(uint8_t level)
{
    set_level(level);
}
