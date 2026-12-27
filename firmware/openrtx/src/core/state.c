/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/ui.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "core/event.h"
#include "core/state.h"
#include "core/battery.h"
#include "rtx/rtx.h"
#include "hwconfig.h"
#include "interfaces/platform.h"
#include "interfaces/nvmem.h"
#include "interfaces/delays.h"

state_t state;
pthread_mutex_t state_mutex;
static long long int lastUpdate = 0;
#if !defined(PLATFORM_GD77) && !defined(PLATFORM_DM1801)
static battery_gauge_t batteryGauge;
#endif

// Commonly used frequency steps, expressed in Hz
const uint32_t freq_steps[] = { 1000,  5000,  6250,  10000, 12500,
                                15000, 20000, 25000, 50000, 100000 };
const size_t n_freq_steps = sizeof(freq_steps) / sizeof(freq_steps[0]);

#ifdef PLATFORM_DM32UV
extern int nvm_readVfoBChannelData(channel_t *channel);
extern int nvm_writeVfoBChannelData(const channel_t *vfoB);
#endif

static channel_t getDefaultVfoB(void)
{
    channel_t ch = cps_getDefaultChannel();
    ch.rx_frequency = 145500000u;
    ch.tx_frequency = 145500000u;
    ch.mode = OPMODE_FM;
    ch.bandwidth = BW_25;
    ch.power = 1000u;
    return ch;
}

void state_init()
{
    pthread_mutex_init(&state_mutex, NULL);

    /*
     * Try loading settings from nonvolatile memory and default to sane values
     * in case of failure.
     */
    if (nvm_readSettings(&state.settings) < 0) {
        state.settings = default_settings;
    }

    /*
     * Try loading VFO configuration from nonvolatile memory and default to sane
     * values in case of failure.
     */
    if (nvm_readVfoChannelData(&state.channel) < 0) {
        state.channel = cps_getDefaultChannel();
    }

#ifdef PLATFORM_DM32UV
    if (nvm_readVfoBChannelData(&state.vfo_b) < 0) {
        state.vfo_b = getDefaultVfoB();
    }
#else
    state.vfo_b = getDefaultVfoB();
#endif
    state.active_vfo = 0;
    state.dw_rx_vfo = 0;
    state.dw_holding = false;
    state.monitor_en = false;
    state.dtmf_tone = 0;

/*
     * Initialise remaining fields
     */
#ifdef CONFIG_RTC
    state.time = platform_getCurrentTime();
#endif
    state.v_bat = platform_getVbat();
    state.charge = battery_getCharge(state.v_bat);
    state.rssi = -127.0f;
    state.volume = platform_getVolumeLevel();

    state.channel_index = 0; // Set default channel index (it is 0-based)
    state.bank_enabled = false;
    state.rtxStatus = RTX_OFF;
    state.emergency = false;
    state.txDisable = false;
    state.step_index = 4; // Default frequency step 12.5kHz

    // Force brightness field to be in range 0 - 100
    if (state.settings.brightness > 100) {
        state.settings.brightness = 100;
    }
}

void state_terminate()
{
    // Never store a brightness of 0 to avoid booting with a black screen
    if (state.settings.brightness == 0) {
        state.settings.brightness = 5;
    }

    nvm_writeSettingsAndVfo(&state.settings, &state.channel);
#ifdef PLATFORM_DM32UV
    nvm_writeVfoBChannelData(&state.vfo_b);
#endif
    pthread_mutex_destroy(&state_mutex);
}

void state_task()
{
    // Update radio state once every 100ms
    if ((getTick() - lastUpdate) < 100)
        return;

    lastUpdate = getTick();

    pthread_mutex_lock(&state_mutex);

    /*
     * Low-pass filtering, ignoring the voltage drop caused by the transmitter.
     * The voltage is read before checking for a transmission: if one is starting,
     * the sample is discarded.
     *
     * NOTE: GD77 and DM-1801 already have an hardware low-pass filter on the
     * vbat pin. Adding also the digital one seems to cause more troubles than
     * benefits.
     */
    uint16_t vbat = platform_getVbat();
#if defined(PLATFORM_GD77) || defined(PLATFORM_DM1801)
    state.v_bat  = vbat;
    state.charge = battery_getCharge(state.v_bat);
#else
    bool txOngoing = platform_getPttStatus() || rtx_isTransmitting();
    battery_updateGauge(&batteryGauge, vbat, txOngoing, lastUpdate);
    state.v_bat  = battery_gaugeVoltage(&batteryGauge);
    state.charge = batteryGauge.charge;
#endif

    /*
     * Update volume level, as a 50% average between previous value and a new
     * read of the knob position. This gives a good reactivity while preventing
     * the volume level to jitter when the knob is not being moved.
     */
    uint16_t vol = platform_getVolumeLevel() + state.volume;
    state.volume = vol / 2;

    state.rssi = rtx_getRssi();

#ifdef CONFIG_RTC
    state.time = platform_getCurrentTime();
#endif

    pthread_mutex_unlock(&state_mutex);

    ui_pushEvent(EVENT_STATUS, 0);
}

void state_resetSettingsAndVfo()
{
    state.settings = default_settings;
    state.channel = cps_getDefaultChannel();
    state.vfo_b = getDefaultVfoB();
    state.active_vfo = 0;
    state.monitor_en = false;
}
