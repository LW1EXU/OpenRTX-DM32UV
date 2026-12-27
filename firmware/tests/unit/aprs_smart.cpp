/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
#include "core/gps.h"
#include "core/state.h"
#include "protocols/APRS/aprs_smart.h"
}

namespace {
/* Simulated trip, one step every 25 ms like the UI thread */
struct Trip {
    smartBeacon_t sb{};
    long long now = 1000;
    std::vector<int> tx; /* seconds since the start of the current leg */

    int leg(int seconds, uint16_t speed, uint16_t course)
    {
        tx.clear();
        for (int i = 0; i < seconds * 40; i++, now += 25)
            if (smartBeacon_update(&sb, now, speed, course))
                tx.push_back(i / 40);
        return (int)tx.size();
    }
};

const struct gpsDevice *fakeGps(const char *body)
{
    static char line[100];
    static bool pending;
    uint8_t sum = 0;
    for (const char *p = body; *p; p++)
        sum ^= (uint8_t)*p;
    snprintf(line, sizeof(line), "$%s*%02X\r\n", body, sum);
    pending = true;

    static struct gpsDevice dev;
    dev.enable = [](void *) {};
    dev.disable = [](void *) {};
    dev.getSentence = [](void *, char *buf, const size_t size) {
        if (!pending)
            return 0;
        pending = false;
        snprintf(buf, size, "%s", line);
        return (int)strlen(line);
    };
    return &dev;
}
}

TEST_CASE("SmartBeaconing interval depends on speed", "[aprs][smart]")
{
    Trip t;
    REQUIRE(t.leg(1, 0, 0) == 1);      /* first position */
    REQUIRE(t.leg(890, 0, 0) == 0);    /* stopped: 15 min */
    REQUIRE(t.leg(20, 0, 0) == 1);

    Trip fast;
    fast.leg(1, 100, 90);
    REQUIRE(fast.leg(450, 100, 90) == 10); /* 45 s */
    Trip city;
    city.leg(1, 40, 90);
    REQUIRE(city.leg(450, 40, 90) == 5);   /* 90 s */
    Trip walk;
    walk.leg(1, 4, 90);
    REQUIRE(walk.leg(540, 4, 90) == 3);    /* 180 s */
}

TEST_CASE("SmartBeaconing reports speeding up and stopping", "[aprs][smart]")
{
    Trip t;
    t.leg(200, 0, 0);
    REQUIRE(t.leg(10, 30, 0) == 1);    /* start after a long stop */
    REQUIRE(t.tx[0] == 3);

    REQUIRE(t.leg(50, 20, 0) == 0);    /* 180 s interval, 57 s elapsed */
    REQUIRE(t.leg(5, 90, 0) == 1);     /* speeding up shortens it to 45 s */

    t.leg(20, 40, 0);
    REQUIRE(t.leg(40, 0, 0) == 0);     /* traffic light */
    REQUIRE(t.leg(20, 40, 0) == 0);
    REQUIRE(t.leg(300, 0, 0) == 1);    /* arrival: a single beacon */
    REQUIRE(t.tx[0] == 60);
}

TEST_CASE("SmartBeaconing reports turns", "[aprs][smart]")
{
    Trip t;
    t.leg(30, 40, 350);
    REQUIRE(t.leg(10, 40, 5) == 0);    /* 15 degrees across north */
    REQUIRE(t.leg(10, 40, 80) == 1);   /* street corner */
    REQUIRE(t.tx[0] == 3);
    REQUIRE(t.leg(5, 40, 170) == 0);   /* minimum time between beacons */
    REQUIRE(t.leg(10, 40, 170) == 1);

    Trip walk;
    walk.leg(30, 4, 0);
    REQUIRE(walk.leg(10, 4, 60) == 0);
    REQUIRE(walk.leg(10, 4, 90) == 1);

    /* Course noise: short jumps, or any course while stopped */
    Trip noise;
    noise.leg(30, 40, 0);
    int sent = 0;
    for (int i = 0; i < 10; i++)
        sent += noise.leg(2, 40, 120) + noise.leg(1, 40, 0);
    REQUIRE(sent == 0);
    Trip parked;
    parked.leg(30, 0, 0);
    REQUIRE(parked.leg(300, 1, 180) == 0);
}

TEST_CASE("GPS speed and course", "[gps]")
{
    pthread_mutex_init(&state_mutex, NULL);
    state.settings.gps_enabled = true;

    /* RMC alone gives the course: not every receiver sends VTG */
    gps_task(fakeGps("GNRMC,120000.000,A,3436.2233,S,05822.8955,W,5.40,123.45,271226,,,A"));
    REQUIRE(state.gps_data.speed == 10);
    REQUIRE(state.gps_data.tmg_true == 123);

    gps_task(fakeGps("GNVTG,200.10,T,,M,21.60,N,40.00,K,A"));
    REQUIRE(state.gps_data.speed == 40);
    REQUIRE(state.gps_data.tmg_true == 200);

    /* Stopped: empty course fields keep the last known one */
    gps_task(fakeGps("GNRMC,120001.000,A,3436.2233,S,05822.8955,W,0.00,,271226,,,A"));
    gps_task(fakeGps("GNVTG,,T,,M,0.00,N,0.00,K,A"));
    REQUIRE(state.gps_data.speed == 0);
    REQUIRE(state.gps_data.tmg_true == 200);

    /* Switching the GPS off discards the position */
    const char *gga = "GNGGA,120002.000,3436.2233,S,05822.8955,W,1,08,1.0,25.0,M,15.0,M,,";
    gps_task(fakeGps(gga));
    REQUIRE(state.gps_data.fix_quality == 1);
    state.settings.gps_enabled = false;
    gps_task(fakeGps(gga));
    REQUIRE(state.gps_data.fix_quality == 0);
}
