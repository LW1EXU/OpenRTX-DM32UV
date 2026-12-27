/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Lightweight keypad/feedback beep implementation via HR_C7000 prompt FIFO
 * plus no-op stubs for speech voice prompts on the Baofeng DM-32UV.
 */

#include <stdint.h>
#include <stdbool.h>
#include "core/voicePrompts.h"
#include "core/state.h"
#include "core/audio_path.h"
#include "core/audio_codec.h"
#include "interfaces/audio.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"
#include "drivers/baseband/hrc7000_dm32.h"
#include "registers.h"
#include "dstar_standby.h"

/* 32-entry quiet sine table (~-18 dB full scale) for pleasant keypad beeps */
static const int16_t beepSine32[32] = {
       0,  780, 1531, 2222, 2828, 3326, 3696, 3923,
    4000, 3923, 3696, 3326, 2828, 2222, 1531,  780,
       0, -780,-1531,-2222,-2828,-3326,-3696,-3923,
   -4000,-3923,-3696,-3326,-2828,-2222,-1531, -780,
};

typedef struct {
    uint16_t freqHz;
    uint16_t durationMs; /* up to 80 ms */
} note_t;

/* Plays the notes without closing the audio path between them. With checkPtt,
 * PTT stops the sequence at the next note. */
static void playNotes(const note_t *notes, size_t count, enum AudioPriority prio,
                      bool checkSquelch, bool checkPtt)
{
    if (codec_running() || (rtx_getCurrentStatus().opStatus == TX))
        return;
    if (checkPtt && platform_getPttStatus())
        return;
    if (checkSquelch && rtx_rxSquelchOpen())
        return;

    pathId p = audioPath_request(SOURCE_MCU, SINK_SPK, prio);
    if (audioPath_getStatus(p) != PATH_OPEN)
        return;

    uint32_t hadFmPlay = SOCSYS->AUDIO_CONTROL & AUDIO_CONTROL_FM_PLAY;
    hrc7000_dm32_audio_bits(AUDIO_CONTROL_RING_PLAY, AUDIO_CONTROL_FM_PLAY);

    for (size_t n = 0; n < count; ++n) {
        if (checkPtt && platform_getPttStatus())
            break;

        /* HR_C7000 prompt FIFO holds 32 bytes = 16 signed 16-bit LE samples per push
         * (2 ms @ 8 kHz). Push 16 samples paced by 1 ms sleep (never overflows FIFO). */
        uint32_t ms = (notes[n].durationMs > 80u) ? 80u : notes[n].durationMs;
        uint32_t chunks = (ms + 1u) / 2u;
        uint32_t phase = 0u;
        uint32_t step = (uint32_t)(((uint64_t)notes[n].freqHz << 32) / 8000u);
        uint32_t waited = 0u;

        for (uint32_t c = 0; c < chunks; ++c) {
            waited = 0u;
            while (((SOCSYS->AUDIO_CONTROL & AUDIO_CONTROL_RING_FULL) != 0u) && (waited < 25u)) {
                sleepFor(0u, 1u);
                waited++;
            }
            if (waited >= 25u)
                break;
            volatile uint8_t *fifo = MODEM_PROMPT_FIFO;
            for (uint32_t i = 0; i < 16u; ++i) {
                int16_t s = beepSine32[phase >> 27];
                phase += step;
                uint16_t v = (uint16_t)s;
                fifo[2u * i] = (uint8_t)v;
                fifo[2u * i + 1u] = (uint8_t)(v >> 8);
            }
            sleepFor(0u, 1u);
        }
        if (waited >= 25u)
            break;
    }

    hrc7000_dm32_audio_bits(hadFmPlay, AUDIO_CONTROL_RING_PLAY);
    audioPath_release(p);
}

static void playToneRaw(uint16_t freqHz, uint16_t durationMs,
                        bool checkSquelch, bool checkPtt)
{
    if (freqHz < 200u || durationMs == 0u)
        return;
    const note_t note = { freqHz, durationMs };
    playNotes(&note, 1u, PRIO_BEEP, checkSquelch, checkPtt);
}

static void playShortBeep(uint16_t freqHz, uint16_t durationMs)
{
    if (!state.settings.beep_en)
        return;
    playToneRaw(freqHz, durationMs, true, true);
}

void dm32uv_playRogerBeep(void)
{
    playToneRaw(1200u, 32u, false, true);
    playToneRaw(1600u, 42u, false, true);
}

void dm32uv_playAlertBeep(void)
{
    /* In FM it cuts in over the received audio. The D-Star and M17 decoders
     * stop if their audio path is suspended, so there it only plays when the
     * speaker is free. */
    const note_t note = { 600u, 60u };
    bool fm = (rtx_getCurrentStatus().opMode == OPMODE_FM);
    playNotes(&note, 1u, fm ? PRIO_PROMPT : PRIO_BEEP, false, false);
}

/* D-Star standby beep (dstar_beep_t), run by rtx_thread. Icom's manuals give
 * no frequencies: these are ours, to be adjusted against an IC-705. */
void dm32uv_playStandbyBeep(uint8_t beep)
{
    static const note_t normal[] = { { 1000u, 80u } };
    static const note_t high[]   = { { 2000u, 80u } };
    static const note_t alarm[]  = { { 2000u, 50u }, { 1500u, 50u },
                                     { 2000u, 50u }, { 1500u, 50u },
                                     { 2000u, 50u }, { 1500u, 50u } };

    switch (beep) {
        case DSTAR_BEEP_NORMAL: playNotes(normal, 1u, PRIO_BEEP, false, true); break;
        case DSTAR_BEEP_HIGH:   playNotes(high, 1u, PRIO_BEEP, false, true);   break;
        case DSTAR_BEEP_ALARM:  playNotes(alarm, 6u, PRIO_BEEP, false, true);  break;
        default: break;
    }
}

void vp_init()
{
}

void vp_stop()
{
}

void vp_tick()
{
}

void vp_play()
{
}

void vp_flush()
{
}

bool vp_isPlaying()
{
    return false;
}

void vp_beep(uint16_t freq, uint16_t duration)
{
    playShortBeep(freq, duration);
}

void vp_beepSeries(const uint16_t *beepSeries)
{
    if (beepSeries == NULL)
        return;
    for (size_t i = 0; beepSeries[i] != 0u && i < 6u; i += 2u) {
        playShortBeep(beepSeries[i], beepSeries[i + 1u]);
    }
}

void vp_queueInteger(const int value)
{
    (void)value;
}

void vp_queuePrompt(const uint16_t prompt)
{
    (void)prompt;
}

void vp_queueString(const char *string, enum vpFlags flags)
{
    (void)string;
    (void)flags;
}

void vp_queueStringTableEntry(const char *const *e)
{
    (void)e;
}
