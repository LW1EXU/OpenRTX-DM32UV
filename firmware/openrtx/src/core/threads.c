/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#include <pthread.h>
#include "core/ui.h"
#include "core/state.h"
#include "core/threads.h"
#include "core/graphics.h"
#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "interfaces/radio.h"
#include "core/event.h"
#include "rtx/rtx.h"
#include <string.h>
#include "core/utils.h"
#include "core/input.h"
#include "core/backup.h"
#include "core/gps.h"
#include "core/voicePrompts.h"
#include "core/reflectors.h"

#if defined(PLATFORM_TTWRPLUS)
#include "pmu.h"
#endif

/* Mutex for concurrent access to RTX state variable */
pthread_mutex_t rtx_mutex;
static volatile bool uiThreadExited  = false;
static volatile bool rtxThreadExited = false;

/**
 * \internal Thread managing user input and UI
 */
/* Banco: dónde está cada hilo (orden EST por cable, la atiende el hilo rtx) */
volatile uint8_t   dbg_uiStage   = 0;
volatile long long dbg_uiTick    = 0;
volatile uint8_t   dbg_mainStage = 0;
volatile long long dbg_mainTick  = 0;
#define UI_AT(n)   do { dbg_uiStage = (n); dbg_uiTick = getTick(); } while(0)
#define MAIN_AT(n) do { dbg_mainStage = (n); dbg_mainTick = getTick(); } while(0)

void *ui_threadFunc(void *arg)
{
    (void) arg;

    kbd_msg_t   kbd_msg;
    rtxStatus_t rtx_cfg = { 0 };
    bool        sync_rtx = true;
    long long   time     = 0;
    long long   nextAprsTick = 0;
    long long   lastSmartBeaconTick = 0;
    uint16_t    lastSmartHeading = 0;
    bool        haveSmartHeading = false;

    // Load initial state and update the UI
    ui_saveState();
    ui_updateGUI();

    // Keep the splash screen for one second  before rendering the new UI screen
    sleepFor(1u, 0u);
    gfx_render();

    while(state.devStatus != SHUTDOWN)
    {
        time = getTick();

        UI_AT(1);
        if(input_scanKeyboard(&kbd_msg))
        {
            ui_pushEvent(EVENT_KBD, kbd_msg.value);
        }

        UI_AT(2);
        pthread_mutex_lock(&state_mutex);   // Lock r/w access to radio state
        UI_AT(3);
        ui_updateFSM(&sync_rtx);            // Update UI FSM
        UI_AT(4);

        // Auto-restore reflector URCALL / M17 DST after control PTT release
        if (refl_onPttTick(platform_getPttStatus(),
                           state.settings.dstar_urcall,
                           state.settings.dstar_linked,
                           state.settings.m17_dest,
                           state.settings.m17_linked))
        {
            sync_rtx = true;
        }

        // Reflect Dual Watch live RX indicator into state for UI
        state.dw_rx_vfo  = rtx_getDualWatchRxVfo();
        state.dw_holding = rtx_isDualWatchHolding();

        // Periodic / SmartBeaconing APRS beacon scheduler
        if (state.settings.aprs_en && state.settings.aprs_smart)
        {
#ifdef CONFIG_GPS
            bool gpsFix = (state.gps_data.fix_quality > 0 && state.gps_data.fix_quality != 6);
            if (gpsFix)
            {
                uint16_t spd = state.gps_data.speed; /* km/h */
                uint16_t hdg = state.gps_data.tmg_true;
                long long intervalMs = 900000LL; /* stationary: 15 min */
                if (spd >= 80u)
                    intervalMs = 45000LL;        /* fast: 45 s */
                else if (spd >= 5u)
                    intervalMs = 180000LL - ((long long)(spd - 5u) * 135000LL) / 75LL;

                bool turnTrigger = false;
                if (haveSmartHeading && (spd >= 8u) && ((time - lastSmartBeaconTick) >= 30000LL))
                {
                    int diff = (int)hdg - (int)lastSmartHeading;
                    if (diff < 0) diff = -diff;
                    if (diff > 180) diff = 360 - diff;
                    if (diff >= 28)
                        turnTrigger = true;
                }

                if ((lastSmartBeaconTick == 0) || ((time - lastSmartBeaconTick) >= intervalMs) || turnTrigger)
                {
                    rtx_requestAprsBeacon();
                    lastSmartBeaconTick = time;
                    lastSmartHeading = hdg;
                    haveSmartHeading = true;
                }
            }
            nextAprsTick = 0;
#endif
        }
        else if (state.settings.aprs_en && (state.settings.aprs_interval > 0u)
                 && (state.settings.aprs_interval <= 6u))
        {
            static const uint32_t aprsMins[7] = { 0, 1, 2, 5, 10, 15, 30 };
            long long periodMs = (long long)aprsMins[state.settings.aprs_interval] * 60000LL;
            if (nextAprsTick == 0)
                nextAprsTick = time + periodMs;
            else if (time >= nextAprsTick)
            {
                rtx_requestAprsBeacon();
                nextAprsTick = time + periodMs;
            }
            lastSmartBeaconTick = 0;
            haveSmartHeading = false;
        }
        else
        {
            nextAprsTick = 0;
            lastSmartBeaconTick = 0;
            haveSmartHeading = false;
        }

        UI_AT(5);
        ui_saveState();                     // Save local state copy
        pthread_mutex_unlock(&state_mutex); // Unlock r/w access to radio state

        UI_AT(6);
        vp_tick();                           // continue playing voice prompts in progress if any.
        UI_AT(7);

        // If synchronization needed take mutex and update RTX configuration
        if(sync_rtx)
        {
            UI_AT(8);
            pthread_mutex_lock(&rtx_mutex);
            rtx_cfg.opMode      = state.channel.mode;
            rtx_cfg.bandwidth   = state.channel.bandwidth;
            rtx_cfg.rxFrequency = state.channel.rx_frequency;
            rtx_cfg.txFrequency = state.channel.tx_frequency;
            rtx_cfg.txPower     = state.channel.power;
            rtx_cfg.sqlLevel    = state.settings.sqlLevel;
            rtx_cfg.rxToneEn    = state.channel.fm.rxToneEn;
            rtx_cfg.rxTone      = ctcss_tone[state.channel.fm.rxTone];
            rtx_cfg.txToneEn    = state.channel.fm.txToneEn;
            rtx_cfg.txTone      = ctcss_tone[state.channel.fm.txTone];
            rtx_cfg.toneEn      = state.tone_enabled;
            rtx_cfg.micGain     = state.settings.mic_gain;
            rtx_cfg.m17Polarity = state.settings.m17_polarity;
            rtx_cfg.m17TxPol    = (state.settings.m17_tx_pol != 0u);
            rtx_cfg.m17TxEngine = state.settings.m17_tx_engine;
            rtx_cfg.m17RxAll    = (state.settings.m17_rx_all != 0u);
            rtx_cfg.m17DevTrim  = state.settings.m17_dev_trim;
            rtx_cfg.rxSave      = state.settings.rx_save;
            rtx_cfg.monitorEn   = state.monitor_en;
            rtx_cfg.dtmfTone    = state.dtmf_tone;
            rtx_cfg.aprsEn      = (state.settings.aprs_en != 0u);
            rtx_cfg.dstarAgc    = (state.settings.dstar_agc != 0u);
            rtx_cfg.spkGain     = state.settings.spk_gain;
            rtx_cfg.totIdx      = state.settings.tot_idx;
            rtx_cfg.bclEn       = (state.settings.bcl_en != 0u);
            rtx_cfg.rogerBeep   = (state.settings.roger_beep != 0u);
            rtx_cfg.amRxMode    = state.settings.am_rx_mode;

            // Enable Tx if channel allows it and we are in UI main screen
            rtx_cfg.txDisable = state.channel.rx_only || state.txDisable;

            // Copy new M17 CAN, source and destination addresses
            rtx_cfg.can = state.settings.m17_can;
            rtx_cfg.canRxEn = state.settings.m17_can_rx;
            strncpy(rtx_cfg.source_address,      state.settings.callsign, 10);
            strncpy(rtx_cfg.destination_address, state.settings.m17_dest, 10);

            pthread_mutex_unlock(&rtx_mutex);

            const channel_t *vfoA = (state.active_vfo == 0u) ? &state.channel : &state.vfo_b;
            const channel_t *vfoB = (state.active_vfo == 0u) ? &state.vfo_b   : &state.channel;
            rtx_configureDualWatch(state.settings.dual_watch != 0u,
                                   vfoA, vfoB, state.active_vfo);
            UI_AT(9);
            rtx_configure(&rtx_cfg);
            sync_rtx = false;
        }

        // Update UI and render on screen, if necessary
        UI_AT(10);
        if(ui_updateGUI() == true)
        {
            UI_AT(11);
            gfx_render();
        }
        UI_AT(12);

        // 40Hz update rate for keyboard and UI
        time += 25;
        sleepUntil(time);
    }

    ui_terminate();
    gfx_terminate();
    uiThreadExited = true;

    return NULL;
}

/**
 * \internal Thread managing the device and update the global state variable.
 */
void *main_thread(void *arg)
{
    (void) arg;

    long long time = 0;

    #if defined(CONFIG_GPS)
    const struct gpsDevice *gps = platform_initGps();
    if(gps != NULL)
        state.gpsDetected = true;
    #endif

    while(state.devStatus != SHUTDOWN)
    {
        time = getTick();

        #if defined(PLATFORM_TTWRPLUS)
        pmu_handleIRQ();
        #endif

        MAIN_AT(1);
        // Check power switch lock-free FIRST so power-off never blocks on UI mutex
        if(platform_pwrButtonStatus() == false)
        {
            state.devStatus = SHUTDOWN;
            break;
        }

        // Run GPS task
        #if defined(CONFIG_GPS)
        gps_task(gps);
        #endif

        // Run state update task
        MAIN_AT(2);
        state_task();
        MAIN_AT(3);

        // Run this loop once every 5ms
        time += 5;
        sleepUntil(time);
    }

    // Give RTX and UI threads a brief bounded window (<= 250 ms) to stop PA/audio
    // and release state_mutex cleanly before state_terminate() / platform_terminate().
    long long shutdownDeadline = getTick() + 250;
    while ((!rtxThreadExited || !uiThreadExited) && (getTick() < shutdownDeadline))
    {
        sleepFor(0u, 5u);
    }

    return NULL;
}

/**
 * \internal Thread for RTX management.
 */
void *rtx_threadFunc(void *arg)
{
    (void) arg;

    rtx_init(&rtx_mutex);

    while(state.devStatus == RUNNING)
    {
        rtx_task();
    }

    rtx_terminate();
    rtxThreadExited = true;

    return NULL;
}

/**
 * \internal This function creates all the system tasks and mutexes.
 */
void create_threads()
{
    uiThreadExited  = false;
    rtxThreadExited = false;

    // Create RTX state mutex
    pthread_mutex_init(&rtx_mutex, NULL);

    // Create rtx radio thread
    pthread_attr_t rtx_attr;
    pthread_attr_init(&rtx_attr);

    #ifndef __ZEPHYR__
    pthread_attr_setstacksize(&rtx_attr, RTX_THREAD_STKSIZE);
    #else
    void *rtx_thread_stack = malloc(RTX_THREAD_STKSIZE * sizeof(uint8_t));
    pthread_attr_setstack(&rtx_attr, rtx_thread_stack, RTX_THREAD_STKSIZE);
    #endif

    #ifdef _MIOSIX
    // Max priority for RTX thread when running with miosix rtos
    struct sched_param param;
    #if defined(PLATFORM_HD2) || defined(PLATFORM_DM32UV)
    // Above the codec thread (THREAD_PRIO_HIGH): threads of equal priority are
    // time-sliced every millisecond, and each timer interrupt costs about
    // 160 us on this port. The rtx thread works briefly and then blocks.
    param.sched_priority = THREAD_PRIO_RT;
    #else
    param.sched_priority = THREAD_PRIO_HIGH;
    #endif
    pthread_attr_setschedparam(&rtx_attr, &param);
    #endif

    pthread_t rtx_thread;
    pthread_create(&rtx_thread, &rtx_attr, rtx_threadFunc, NULL);

    // Create UI thread
    pthread_attr_t ui_attr;
    pthread_attr_init(&ui_attr);

    #ifndef __ZEPHYR__
    pthread_attr_setstacksize(&ui_attr, UI_THREAD_STKSIZE);
    #else
    void *ui_thread_stack = malloc(UI_THREAD_STKSIZE * sizeof(uint8_t));
    pthread_attr_setstack(&ui_attr, ui_thread_stack, UI_THREAD_STKSIZE);
    #endif

    pthread_t ui_thread;
    pthread_create(&ui_thread, &ui_attr, ui_threadFunc, NULL);
}
