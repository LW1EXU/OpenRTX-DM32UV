/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Definitions of the const driver-config structs + hardware descriptor
 * declared in hwconfig.h.
 */

#include "hwconfig.h"
#include "interfaces/platform.h" /* hwInfo_t */
#include "drivers/ADC/adcHrc7000.h"
#include "drivers/i2c_hrc7000.h"
#include <pthread.h>

/* On-chip ADC: 3.3 V reference, 10-bit converter.  The mutex is taken by the
 * generic adc_getRawSample() wrapper (peripherals/adc.h). */
static pthread_mutex_t adc1Mutex;
ADC_HRC7000_DEVICE_DEFINE(adc1, &adc1Mutex, ADC_COUNTS_TO_UV(3300000, 10))

/* Internal I2C2 DesignWare master (base 0x14080000): the RTC's own bus. */
static pthread_mutex_t i2c2Mutex = PTHREAD_MUTEX_INITIALIZER;
I2C_HRC7000_DEVICE_DEFINE(i2c2, I2C2, &i2c2Mutex)

const hwInfo_t hwInfo = {
    .name = "DM-32UV",
    .hw_version = 0,
    .flags = 0,
    .uhf_band = 1,
    .vhf_band = 1,
    .uhf_maxFreq = 480,
    .uhf_minFreq = 400,
    .vhf_maxFreq = 174,
    .vhf_minFreq = 108, /* Includes 108-136 MHz AM Airband (RX-only) */
};
