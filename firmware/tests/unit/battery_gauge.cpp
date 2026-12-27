/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include "core/battery.h"

/* Battery at rest, minus the drop of the transmitter, with a slow recovery */
struct Pack {
    battery_gauge_t g = {};
    long long now = 1000;
    double rest = 7600.0;
    double sag = 0.0;

    void run(double seconds, bool tx, double noise = 0.0)
    {
        for (int i = 0; i < seconds * 10; ++i, now += 100) {
            sag = tx ? 700.0 : sag * std::exp(-0.1 / 1.5);
            double v = rest - sag + ((i & 1) ? noise : -noise);
            battery_updateGauge(&g, (uint16_t)v, tx, now);
        }
    }
};

TEST_CASE("The battery does not move when transmitting", "[battery]")
{
    Pack p;
    p.run(30, false);
    uint8_t before = p.g.charge;
    uint16_t mv = battery_gaugeVoltage(&p.g);
    REQUIRE(before > 0);

    for (int over = 0; over < 5; ++over) {
        for (int s = 0; s < 60; ++s) {
            p.run(1, true);
            REQUIRE(p.g.charge == before);
        }
        for (int s = 0; s < 20; ++s) {
            p.run(1, false);
            REQUIRE(std::abs(p.g.charge - before) <= 1);
        }
    }
    p.run(300, false);
    REQUIRE(p.g.charge == before);
    REQUIRE(std::abs(battery_gaugeVoltage(&p.g) - mv) <= 6);
}

TEST_CASE("The battery follows a real discharge and a charge", "[battery]")
{
    Pack p;
    p.run(30, false);
    p.rest = 7000.0;
    p.run(300, false);
    REQUIRE(std::abs(p.g.charge - battery_getCharge(7000)) <= 1);
    p.rest = 8000.0;
    p.run(300, false);
    REQUIRE(std::abs(p.g.charge - battery_getCharge(8000)) <= 2);
}

TEST_CASE("The battery percentage does not swing with noise", "[battery]")
{
    Pack p;
    p.run(60, false, 25.0);
    uint8_t before = p.g.charge;
    for (int i = 0; i < 300; ++i) {
        p.run(1, false, 25.0);
        REQUIRE(p.g.charge == before);
    }
}
