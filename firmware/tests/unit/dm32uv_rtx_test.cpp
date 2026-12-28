/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * RTX control logic: Dual Watch, satellite tracking and PTT handling. The
 * Linux radio driver refuses every transmission, like an out-of-band channel.
 */
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <pthread.h>
#include "core/audio_path.h"
#include "core/sat_store.h"
#include "core/sat_tracker.h"
#include "core/state.h"
#include "emulator/emulator.h"
#include "interfaces/delays.h"
#include "rtx/rtx.h"

extern "C" void ui_sat_cycleSetting(uint8_t item);

namespace
{
pthread_mutex_t cfgMtx = PTHREAD_MUTEX_INITIALIZER;
rtxStatus_t cfg;

channel_t fmChannel(uint32_t hz, bool rxOnly)
{
    channel_t ch;
    memset(&ch, 0, sizeof(ch));
    ch.mode = OPMODE_FM;
    ch.bandwidth = BW_25;
    ch.rx_frequency = hz;
    ch.tx_frequency = hz;
    ch.power = 1000u;
    ch.rx_only = rxOnly;
    return ch;
}

void start(uint8_t mode, bool txDisable)
{
    static bool mutexReady = false;
    if (!mutexReady) {
        pthread_mutex_init(&state_mutex, NULL);
        mutexReady = true;
    }
    state.devStatus = RUNNING;
    state.settings = default_settings;
    emulator_state.PTTstatus = false;
    emulator_state.RSSI = -127;

    rtx_init(&cfgMtx);
    memset(&cfg, 0, sizeof(cfg));
    cfg.opMode = mode;
    cfg.bandwidth = BW_25;
    cfg.rxFrequency = 145500000u;
    cfg.txFrequency = 145500000u;
    cfg.sqlLevel = 4;
    cfg.txDisable = txDisable;
    rtx_configure(&cfg);
}

void run(int n)
{
    while (n-- > 0)
        rtx_task();
}
} // namespace

TEST_CASE("Dual Watch never enables TX that the UI or the channel forbids",
          "[dm32uv][rtx]")
{
    SECTION("in a menu")
    {
        start(OPMODE_FM, true);
        channel_t a = fmChannel(145500000u, false);
        channel_t b = fmChannel(145600000u, false);
        rtx_configureDualWatch(true, &a, &b, 0);
        bool sawB = false;
        long long end = getTick() + 900;
        while (getTick() < end) {
            rtx_task();
            sawB |= (rtx_getDualWatchRxVfo() == 1u);
            REQUIRE(rtx_getCurrentStatus().txDisable == 1u);
        }
        REQUIRE(sawB);
    }

    SECTION("on an RX-only VFO B")
    {
        start(OPMODE_FM, false);
        channel_t a = fmChannel(145500000u, false);
        channel_t b = fmChannel(162400000u, true);
        rtx_configureDualWatch(true, &a, &b, 0);
        int onB = 0;
        long long end = getTick() + 900;
        while (getTick() < end) {
            rtx_task();
            bool isB = (rtx_getDualWatchRxVfo() == 1u);
            onB += isB;
            REQUIRE(rtx_getCurrentStatus().txDisable == (isB ? 1u : 0u));
        }
        REQUIRE(onB > 1);
    }

    rtx_configureDualWatch(false, NULL, NULL, 0);
    rtx_terminate();
}

TEST_CASE("Changing a setting while tracking keeps the satellite tuned",
          "[dm32uv][rtx][sat]")
{
    datetime_t dt{};
    dt.year = 26; dt.month = 12; dt.date = 25; dt.hour = 5; dt.minute = 17;

    start(OPMODE_FM, false);
    run(3);
    sat_tracker_init();
    REQUIRE(sat_tracker_start(0u, &dt, nullptr));
    run(3);
    sat_rf_target_t rf{};
    sat_tracker_getRfTarget(&rf);
    REQUIRE(rtx_getCurrentStatus().rxFrequency == rf.rxHz);

    cfg.txPower = 5000u; /* '#' key: the configuration carries the VFO */
    rtx_configure(&cfg);
    run(3);
    REQUIRE(rtx_getCurrentStatus().txPower == 5000u);
    REQUIRE(rtx_getCurrentStatus().rxFrequency == rf.rxHz);

    sat_tracker_stop();
    run(2);
    REQUIRE(rtx_getCurrentStatus().rxFrequency == 145500000u);
    rtx_terminate();
}

TEST_CASE("FM audio comes back after a refused transmission", "[dm32uv][rtx]")
{
    start(OPMODE_FM, false);
    emulator_state.RSSI = -60;
    run(20);
    REQUIRE(rtx_rxSquelchOpen());
    REQUIRE(audioPath_request(SOURCE_RTX, SINK_SPK, PRIO_RX) == -1);

    emulator_state.PTTstatus = true;
    run(3);
    emulator_state.PTTstatus = false;
    run(6);

    /* The speaker must be in use by the FM receiver again */
    REQUIRE(rtx_rxSquelchOpen());
    REQUIRE(audioPath_request(SOURCE_RTX, SINK_SPK, PRIO_RX) == -1);
    rtx_terminate();
}

TEST_CASE("M17 keeps receiving when the PTT is pressed with TX disabled",
          "[dm32uv][rtx][m17]")
{
    start(OPMODE_M17, true);
    run(4);
    REQUIRE(rtx_getCurrentStatus().opStatus == RX);

    emulator_state.PTTstatus = true;
    run(4);
    REQUIRE(rtx_getCurrentStatus().opStatus == RX);
    emulator_state.PTTstatus = false;
    run(4);
    REQUIRE(rtx_getCurrentStatus().opStatus == RX);

    /* Allowed, but released before TX starts */
    cfg.txDisable = 0;
    rtx_configure(&cfg);
    run(2);
    emulator_state.PTTstatus = true;
    run(1);
    emulator_state.PTTstatus = false;
    run(4);
    REQUIRE(rtx_getCurrentStatus().opStatus == RX);
    rtx_terminate();
}

TEST_CASE("Restoring the factory TLEs restores their date", "[dm32uv][sat]")
{
    sat_store_init();
    sat_qth_t q;
    sat_store_getQth(&q);
    uint16_t year = q.tleYear, day = q.tleDay;
    q.tleYear = 2027u;
    q.tleDay = 40u;
    sat_store_setQth(&q);

    ui_sat_cycleSetting(3u);
    sat_store_getQth(&q);
    REQUIRE(q.tleYear == year);
    REQUIRE(q.tleDay == day);
}

TEST_CASE("Live elevation follows the satellite", "[dm32uv][sat]")
{
    datetime_t dt{};
    dt.year = 26; dt.month = 12; dt.date = 25; dt.hour = 5; dt.minute = 17;
    static sat_list_item_t items[SAT_MAX_COUNT];

    sat_tracker_init();
    size_t n = sat_tracker_buildPassList(&dt, nullptr, items, SAT_MAX_COUNT);
    REQUIRE(n > 0u);
    for (size_t i = 0; i < n; ++i) {
        datetime_t tca;
        int8_t el = -90;
        sat_jd_to_datetime(items[i].pass.tcaJd, &tca);
        REQUIRE(sat_tracker_getElevation(items[i].satIdx, &tca, nullptr, &el));
        REQUIRE(std::abs(el - items[i].maxElDeg) <= 1);
    }
}
