/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifdef __cplusplus
extern "C" {
#endif

#ifndef BATTERY_H
#define BATTERY_H

#include <stdbool.h>
#include <stdint.h>

/**
 * This function computes the battery's state of charge given its current voltage.
 * @param vbat: battery voltage in millivolt.
 * @return state of charge percentage, from 0% to 100%.
 */
uint8_t battery_getCharge(uint16_t vbat);

/**
 * State of the battery gauge.
 */
typedef struct
{
    uint32_t  avg;        // Filtered voltage, mV * 256
    long long startTick;  // First sample
    long long loadTick;   // Last sample taken while transmitting
    uint8_t   charge;     // Percentage shown
    bool      loaded;     // loadTick is valid
    bool      ready;
}
battery_gauge_t;

/**
 * Add a voltage sample to the battery gauge, to be called every 100 ms.
 *
 * The voltage drops while transmitting and takes some seconds to recover, but the
 * battery is not emptier: samples taken with the transmitter on, and for a while
 * after, are discarded. The percentage goes up only by two or more, so that it
 * does not swing between two values.
 *
 * @param g: gauge, all zeros the first time.
 * @param vbat: battery voltage in millivolt.
 * @param tx: true if the radio is transmitting.
 * @param now: current time in milliseconds.
 */
void battery_updateGauge(battery_gauge_t *g, uint16_t vbat, bool tx, long long now);

/**
 * @return filtered battery voltage, in millivolt.
 */
static inline uint16_t battery_gaugeVoltage(const battery_gauge_t *g)
{
    return (uint16_t) ((g->avg + 128u) >> 8);
}

#ifdef __cplusplus
} // extern "C"
#endif

#endif /* BATTERY_H */
