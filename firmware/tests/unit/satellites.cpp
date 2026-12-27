/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "core/crc.h"
#include "core/datetime.h"
#include "core/gps.h"
#include "core/sat_sgp4.h"
#include "core/sat_store.h"
#include "core/sat_tracker.h"
#include "core/state.h"

static constexpr double SEC = 1.0 / 86400.0;

/* Layout of the catalog in flash, from sat_store.c */
struct Blob {
    uint32_t magic;
    uint16_t version, count, crc, reserved;
    sat_qth_t qth;
    sat_entry_t sats[SAT_MAX_COUNT];
};

static sat_entry_t entry(const char *name, uint32_t norad, uint32_t dl, uint32_t ul,
                         uint8_t flags, uint16_t year, double day)
{
    sat_entry_t e;
    memset(&e, 0, sizeof(e));
    strncpy(e.name, name, SAT_NAME_LEN - 1);
    e.noradId = norad;
    e.dlHz = dl;
    e.ulHz = ul;
    e.flags = flags;
    e.keps = { year, day, 51.6, 77.0, 0.0006, 163.0, 196.0, 15.49, 0.0001 };
    return e;
}

/* Catalog left by the old one, before going back to the built-in satellites */
static std::vector<sat_entry_t> migrated;
static sat_qth_t migratedQth;

/* The catalog is read from flash only once and the order of the tests is random:
 * all of them start here. */
static void setup()
{
    static bool done = false;
    if (done)
        return;
    done = true;

    static Blob b;
    memset(&b, 0, sizeof(b));
    b.magic = 0x53415431u;
    b.version = 2;
    b.count = 4;
    b.qth.minElDeg = 10;
    b.qth.manLatMicroDeg = -38005500;
    b.qth.manLonMicroDeg = -57542600;
    b.sats[0] = entry("ISS APRS", 25544, 145825000, 145825000, 3, 2026, 300.0);
    b.sats[1] = entry("SO-50", 27607, 436795000, 145850000, 1, 2030, 1.0);
    b.sats[2] = entry("IO-117", 53109, 435310000, 435310000, 5, 2026, 300.0);
    b.sats[3] = entry("MIO", 99999, 436000000, 0, 5, 2026, 300.0);
    b.crc = crc_ccitt(&b.qth, sizeof(b) - offsetof(Blob, qth));
    REQUIRE(nvm_satWrite(0, &b, sizeof(b)));

    sat_tracker_init();
    for (size_t i = 0; i < sat_store_count(); ++i)
        migrated.push_back(*sat_store_get(i));
    sat_store_getQth(&migratedQth);

    /* What is saved can be read by older firmware: same version and layout */
    REQUIRE(sat_store_save());
    REQUIRE(nvm_satRead(0, &b, sizeof(b)));
    REQUIRE(b.magic == 0x53415431u);
    REQUIRE(b.version == 2);
    REQUIRE(b.count == migrated.size());
    REQUIRE(b.crc == crc_ccitt(&b.qth, sizeof(b) - offsetof(Blob, qth)));
    sat_store_loadDefaults();
}

static const sat_entry_t *find(uint32_t norad, bool aprs = false)
{
    for (const sat_entry_t &e : migrated) {
        if (e.noradId == norad && ((e.flags & SAT_FLAG_APRS) != 0) == aprs)
            return &e;
    }
    return nullptr;
}

TEST_CASE("A catalog saved by an older firmware is brought up to date", "[sat]")
{
    setup();

    /* Old orbit and old frequency replaced */
    REQUIRE(find(25544, true) != nullptr);
    REQUIRE(find(25544, true)->dlHz == 437825000u);
    REQUIRE(find(25544, true)->keps.epochDay > 300.0);
    /* Newer orbit loaded by the user kept, missing tone added */
    REQUIRE(find(27607)->keps.epochYear == 2030);
    REQUIRE(find(27607)->txCtcssX10 == 670);
    /* Retired satellite gone, the one of the user and its settings kept */
    REQUIRE(find(53109) == nullptr);
    REQUIRE(find(99999) != nullptr);
    REQUIRE(find(25544) != nullptr);
    REQUIRE(migratedQth.minElDeg == 10);
    REQUIRE(migratedQth.manLatMicroDeg == -38005500);
}

/* Values computed with the sgp4 2.x Python library (Vallado) and WGS-84 observer */
TEST_CASE("SGP4 agrees with the reference implementation", "[sat]")
{
    struct Ref { double days, az, el, range, rate; };
    struct Case { sat_keps_t k; Ref r[3]; };
    static const Case cases[] = {
        { { 2026, 358.73547471, 51.6325, 76.9731, 0.0006649, 163.5751, 196.5455, 15.49982212, 0.00012131 },
          { { 0.25, 87.57063, 10.48533, 1491.100, 5625.920 },
            { 7, 264.33235, -26.66805, 6568.435, -5697.534 },
            { 30, 64.83904, -58.77209, 11374.943, 1517.008 } } },
        { { 2026, 358.15666951, 64.5522, 261.0680, 0.0064480, 227.0481, 132.5208, 14.83411264, 0.000045218 },
          { { 0.25, 212.75954, -11.38986, 4359.072, -3890.377 },
            { 7, 140.76999, -32.39878, 7901.429, 5472.844 },
            { 30, 62.57599, -23.66475, 6471.125, 5497.697 } } },
        { { 2026, 358.06061203, 70.1205, 232.1913, 0.0008610, 250.1929, 109.7803, 6.42583758, 0.0 },
          { { 0.25, 243.73833, -4.18429, 10909.054, -1907.932 },
            { 7, 157.31492, -59.93, 17329.158, 1410.694 },
            { 30, 157.27722, 14.05517, 9008.409, 2390.821 } } },
    };
    const sat_obs_t obs = { -34.6037, -58.3816, 0.025 };
    for (const Case &c : cases) {
        sat_sgp4_t s;
        REQUIRE(sat_sgp4_init(&s, &c.k));
        for (const Ref &r : c.r) {
            sat_look_t l;
            REQUIRE(sat_sgp4_look(&s, sat_epoch_to_jd(c.k.epochYear, c.k.epochDay) + r.days, &obs, &l));
            CHECK(std::fabs(l.azDeg - r.az) < 0.001);
            CHECK(std::fabs(l.elDeg - r.el) < 0.001);
            CHECK(std::fabs(l.rangeKm - r.range) < 0.02);
            CHECK(std::fabs(l.rangeRateMs - r.rate) < 0.1);
        }
    }
}

static datetime_t toTime(double jd)
{
    datetime_t t;
    sat_jd_to_datetime(jd, &t);
    return t;
}

TEST_CASE("The tracked satellite moves during the whole pass", "[sat]")
{
    setup();
    datetime_t t = toTime(sat_ymd_to_jd(2026, 12, 27, 8, 0, 0));
    static sat_list_item_t items[SAT_MAX_COUNT];
    size_t n = sat_tracker_buildPassList(&t, nullptr, items, SAT_MAX_COUNT);
    REQUIRE(n > 0);

    for (size_t i = 0; i < n; ++i) {
        const sat_list_item_t &it = items[i];
        if (!it.hasPass)
            continue;
        INFO(it.name);
        t = toTime(it.pass.aosJd + 5 * SEC);
        REQUIRE(sat_tracker_startWithPass(it.satIdx, &it.pass, &t, nullptr));
        REQUIRE(sat_tracker_isPassNear(0));

        sat_track_snap_t prev, now;
        sat_tracker_getSnapshot(&prev);
        double maxEl = prev.look.elDeg;
        for (double jd = it.pass.aosJd + 15 * SEC; jd < it.pass.losJd - 5 * SEC; jd += 10 * SEC) {
            t = toTime(jd);
            sat_tracker_tick(&t, nullptr);
            sat_tracker_getSnapshot(&now);
            REQUIRE(now.look.valid);
            REQUIRE(now.look.rangeKm != prev.look.rangeKm);
            REQUIRE(now.rxHz != 0);
            REQUIRE(now.pass.inProgress);
            REQUIRE(now.secToLos < prev.secToLos);
            maxEl = std::fmax(maxEl, now.look.elDeg);
            prev = now;
        }
        /* The predicted maximum is the real one */
        REQUIRE(maxEl <= it.pass.maxElDeg + 0.1);
        REQUIRE(maxEl > it.pass.maxElDeg - 6.0);

        /* After it sets, the next pass is shown */
        t = toTime(it.pass.losJd + 5 * SEC);
        sat_tracker_tick(&t, nullptr);
        sat_tracker_getSnapshot(&now);
        if (now.pass.found)
            REQUIRE(now.pass.aosJd > it.pass.losJd);
        sat_tracker_stop();
    }
}

TEST_CASE("The clock set back during the tracking finds the right pass", "[sat]")
{
    setup();
    datetime_t t = toTime(sat_ymd_to_jd(2026, 12, 27, 20, 0, 0));
    REQUIRE(sat_tracker_start(0, &t, nullptr));
    t = toTime(sat_ymd_to_jd(2026, 12, 27, 8, 0, 0));
    sat_tracker_tick(&t, nullptr);
    sat_track_snap_t a, b;
    sat_tracker_getSnapshot(&a);
    sat_tracker_start(0, &t, nullptr);
    sat_tracker_getSnapshot(&b);
    REQUIRE(std::fabs(a.pass.aosJd - b.pass.aosJd) < 2 * SEC);
    REQUIRE(a.look.elDeg == b.look.elDeg);
    sat_tracker_stop();
}

TEST_CASE("SO-50 arming tone lasts one use and other satellites have none", "[sat]")
{
    setup();
    datetime_t t = toTime(sat_ymd_to_jd(2026, 12, 27, 8, 0, 0));
    for (size_t i = 0; i < sat_store_count(); ++i) {
        REQUIRE(sat_tracker_start(i, &t, nullptr));
        bool so50 = sat_store_get(i)->noradId == 27607;
        sat_rf_target_t rf;
        REQUIRE(sat_tracker_toggleArm() == so50);
        sat_tracker_getRfTarget(&rf);
        REQUIRE(rf.txCtcssX10 == (so50 ? 744 : sat_store_get(i)->txCtcssX10));
        sat_tracker_toggleArm();
        sat_tracker_getRfTarget(&rf);
        REQUIRE(rf.txCtcssX10 == sat_store_get(i)->txCtcssX10);
        sat_tracker_stop();
    }
}

TEST_CASE("Local time across month and year ends", "[datetime]")
{
    auto check = [](datetime_t utc, int8_t tz, int y, int mo, int d, int h) {
        datetime_t l = utcToLocalTime(utc, tz);
        CHECK(l.year == y);
        CHECK(l.month == mo);
        CHECK(l.date == d);
        CHECK(l.hour == h);
        datetime_t back = localTimeToUtc(l, tz);
        CHECK(datetime_diffSeconds(&back, &utc) == 0);
    };
    /* hour, minute, second, day, date, month, year */
    check({ 1, 30, 0, 0, 1, 1, 27 }, -6, 26, 12, 31, 22);
    check({ 1, 30, 0, 0, 1, 3, 28 }, -6, 28, 2, 29, 22);
    check({ 1, 30, 0, 0, 1, 8, 27 }, -6, 27, 7, 31, 22);
    check({ 23, 30, 0, 0, 31, 12, 26 }, 6, 27, 1, 1, 2);
    check({ 12, 0, 0, 0, 15, 12, 26 }, -6, 26, 12, 15, 9);

    /* Rounding to the second at the end of the year */
    datetime_t t = toTime(sat_ymd_to_jd(2027, 1, 1, 0, 0, 0) - 0.2 * SEC);
    CHECK(t.year == 27);
    CHECK(t.month == 1);
    CHECK(t.date == 1);
    CHECK(t.hour == 0);
}

static std::string nmea;
static void noop(void *) { }
static int sentence(void *, char *buf, const size_t size)
{
    snprintf(buf, size, "%s", nmea.c_str());
    return (int)nmea.size();
}

/* One RMC message, with the GPS time ahead of the internal clock */
static void rmc(long ahead)
{
    static const gpsDevice dev = { nullptr, noop, noop, sentence };
    time_t now = time(nullptr) + ahead;
    struct tm tm;
    gmtime_r(&now, &tm);
    char s[90];
    snprintf(s, sizeof(s), "GPRMC,%02d%02d%02d.00,A,3436.22,S,05822.90,W,0.0,0.0,%02d%02d%02d,,",
             tm.tm_hour, tm.tm_min, tm.tm_sec, tm.tm_mday, tm.tm_mon + 1, tm.tm_year % 100);
    unsigned sum = 0;
    for (const char *p = s; *p; ++p)
        sum ^= (unsigned char)*p;
    char tail[8];
    snprintf(tail, sizeof(tail), "*%02X", sum);
    nmea = std::string("$") + s + tail;
    gps_task(&dev);
}

TEST_CASE("A wrong internal clock is corrected with the GPS time", "[sat][gps]")
{
    setup();
    pthread_mutex_init(&state_mutex, nullptr);
    state.settings.gps_enabled = true;
    state.settings.gpsSetTime = false;
    gps_clearClockDelta();

    rmc(95);
    REQUIRE(gps_getClockDelta() == 0); /* one reading is not enough */
    rmc(95);
    REQUIRE(std::abs(gps_getClockDelta() - 95) <= 1);
    datetime_t rtc = toTime(sat_ymd_to_jd(2026, 12, 27, 8, 0, 0));
    REQUIRE(std::fabs(sat_tracker_clockToJd(&rtc) - sat_datetime_to_jd(&rtc)
                      - gps_getClockDelta() * SEC) < 0.001 * SEC);

    /* The receiver learns the leap seconds: follow it */
    rmc(0);
    rmc(0);
    REQUIRE(gps_getClockDelta() == 0);
    state.settings.gps_enabled = false;
}
