/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 * SPDX-FileCopyrightText: Copyright 2026 The RadioFoundry Authors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * OpenRTX audio routing driver for the Baofeng DM-32UV.
 *
 * Board audio paths (RadioFoundry docs/spec/hardware-dm32.md 5, 9; radio_dm32.c):
 *  - PTB21 (AMP_EN): 1 = speaker amplifier on, 0 = muted
 *  - PTB15 (SPK_SOURCE): 1 = FD6818 analog FM audio to speaker, 0 = HR_C7000 codec
 *    (keeping PTB15 = 0 leaves the FD6818 discriminator connected to HR_C7000 ADC)
 *  - PTB14 (MIC_PATH): 1 = FM analog TX mic path, 0 = HR_C7000 codec
 */
extern "C" {
#include "interfaces/audio.h"
#include "peripherals/gpio.h"
#include "drivers/baseband/hrc7000_dm32.h"
bool radio_dm32uv_isFmAprsIq(void);
}
#include "pinmap.h"
#include "registers.h"

#define PATH(x, y) (((x) << 4) | (y))

static const uint8_t pathCompatibilityMatrix[9][9] = {
    //             M-S M-R M-M R-S R-R R-M C-S C-R C-M
    /* MIC-SPK */ { 0,  0,  0,  0,  1,  1,  0,  1,  1 },
    /* MIC-RTX */ { 0,  0,  0,  1,  0,  1,  1,  0,  1 },
    /* MIC-MCU */ { 0,  0,  0,  1,  1,  0,  1,  1,  0 },
    /* RTX-SPK */ { 0,  1,  1,  0,  0,  0,  0,  1,  1 },
    /* RTX-RTX */ { 1,  0,  1,  0,  0,  0,  1,  0,  1 },
    /* RTX-MCU */ { 1,  1,  0,  0,  0,  0,  1,  1,  0 },
    /* MCU-SPK */ { 0,  1,  1,  0,  1,  1,  0,  0,  0 },
    /* MCU-RTX */ { 1,  0,  1,  1,  0,  1,  0,  0,  0 },
    /* MCU-MCU */ { 1,  1,  0,  1,  1,  0,  0,  0,  0 },
};

extern "C" const struct audioDriver hd2_mic_audio_driver;
extern "C" const struct audioDriver dm32uv_spk_audio_driver;

extern "C" const struct audioDevice outputDevices[] = {
    { NULL, NULL, 0, SINK_MCU },
    { NULL, NULL, 0, SINK_RTX },
    { &dm32uv_spk_audio_driver, NULL, 0, SINK_SPK },
};

extern "C" const struct audioDevice inputDevices[] = {
    { NULL, NULL, 0, SOURCE_MCU },
    { NULL, NULL, 0, SOURCE_RTX },
    { &hd2_mic_audio_driver, NULL, 0, SOURCE_MIC },
};

static inline void ampOff(void)
{
    gpio_clearPin(AMP_EN);
}

static inline void ampOn(void)
{
    gpio_setPin(AMP_EN);
}

extern "C" void audio_init()
{
    gpio_clearPin(AMP_EN);
    gpio_setMode(AMP_EN, OUTPUT);
    gpio_clearPin(SPK_SOURCE);
    gpio_setMode(SPK_SOURCE, OUTPUT);
    gpio_clearPin(MIC_PATH);
    gpio_setMode(MIC_PATH, OUTPUT);
}

extern "C" void audio_terminate()
{
    ampOff();
    gpio_clearPin(SPK_SOURCE);
    gpio_clearPin(MIC_PATH);
}

extern "C" void audio_connect(const enum AudioSource source,
                              const enum AudioSink sink)
{
    switch (PATH(source, sink)) {
        case PATH(SOURCE_RTX, SINK_SPK):
            if (radio_dm32uv_isFmAprsIq()) {
                /* APRS I/Q FM RX: FD6818 feeds baseband I/Q to HR_C7000, so
                 * monitor speaker audio through HR_C7000 internal DAC without
                 * switching SPK_SOURCE away from HR_C7000. */
                gpio_clearPin(SPK_SOURCE);
                gpio_clearPin(MIC_PATH);
                hrc7000_dm32_audio_bits(AUDIO_CONTROL_FM_PLAY, 0u);
                ampOn();
            } else {
                /* Standard analog FM / AM receive: FD6818 audio to speaker amp */
                gpio_setPin(SPK_SOURCE);
                gpio_clearPin(MIC_PATH);
                ampOn();
            }
            break;

        case PATH(SOURCE_MCU, SINK_SPK):
            /* Digital voice (M17 / D-Star) & tones: HR_C7000 codec -> speaker */
            gpio_clearPin(SPK_SOURCE);
            ampOn();
            break;

        case PATH(SOURCE_MIC, SINK_RTX):
            /* Analog FM TX: mic routed to FM path, speaker muted */
            ampOff();
            gpio_clearPin(SPK_SOURCE);
            gpio_setPin(MIC_PATH);
            break;

        case PATH(SOURCE_MIC, SINK_MCU):
            /* Digital TX (M17 / D-Star): mic routed to HR_C7000 codec ADC */
            ampOff();
            gpio_clearPin(SPK_SOURCE);
            gpio_clearPin(MIC_PATH);
            break;

        default:
            break;
    }
}

extern "C" void audio_disconnect(const enum AudioSource source,
                                 const enum AudioSink sink)
{
    switch (PATH(source, sink)) {
        case PATH(SOURCE_RTX, SINK_SPK):
            ampOff();
            hrc7000_dm32_audio_bits(0u, AUDIO_CONTROL_FM_PLAY);
            gpio_clearPin(SPK_SOURCE);
            gpio_setPin(MIC_PATH);
            break;

        case PATH(SOURCE_MCU, SINK_SPK):
            ampOff();
            gpio_clearPin(SPK_SOURCE);
            break;

        case PATH(SOURCE_MIC, SINK_RTX):
        case PATH(SOURCE_MIC, SINK_MCU):
            gpio_clearPin(MIC_PATH);
            break;

        default:
            break;
    }
}

extern "C" bool audio_checkPathCompatibility(const enum AudioSource p1Source,
                                             const enum AudioSink p1Sink,
                                             const enum AudioSource p2Source,
                                             const enum AudioSink p2Sink)
{
    uint8_t p1Index = (p1Source * 3) + p1Sink;
    uint8_t p2Index = (p2Source * 3) + p2Sink;
    return pathCompatibilityMatrix[p1Index][p2Index] == 1;
}
