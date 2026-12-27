/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * SmartBeaconing: decides when to send an APRS position from GPS speed and
 * course. Based on the algorithm published for the HamHUD:
 *   - the beacon interval is inversely proportional to the speed;
 *   - a course change larger than angle + slope / speed sends a beacon at once
 *     ("corner pegging"), with a minimum time between beacons.
 * On top of it, one beacon is sent after coming to a stop, because the original
 * algorithm would leave the arrival position unreported for many minutes.
 */
#ifndef APRS_SMART_H
#define APRS_SMART_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SMARTBCN_LOW_SPEED   3u        /* km/h: below this, not moving          */
#define SMARTBCN_HIGH_SPEED  80u       /* km/h: at or above this, fast interval */
#define SMARTBCN_FAST_MS     45000LL   /* interval at high speed                */
#define SMARTBCN_MOVING_MS   180000LL  /* longest interval while moving         */
#define SMARTBCN_SLOW_MS     900000LL  /* interval while stopped                */
#define SMARTBCN_TURN_MS     15000LL   /* minimum time before a turn/stop beacon */
#define SMARTBCN_TURN_ANGLE  10u       /* degrees                               */
#define SMARTBCN_TURN_SLOPE  386u      /* degrees * km/h (240 degrees * mph)    */
#define SMARTBCN_TURN_MAX    75u       /* degrees: a street corner on foot      */
#define SMARTBCN_CONFIRM_MS  3000LL    /* a start or turn must last this long   */
#define SMARTBCN_STOP_MS     60000LL   /* longer than most traffic lights       */

/* All zeroes is the initial state. */
typedef struct {
    long long lastTx;      /* time of the last beacon                      */
    long long fastSince;   /* since when speed is over the low threshold   */
    long long slowSince;   /* since when speed is under the low threshold  */
    long long turnSince;   /* since when the course differs from lastCourse */
    uint16_t  lastCourse;  /* course at the last beacon                    */
    bool      started;     /* first beacon already sent                    */
    bool      moving;
    bool      wasFast;
    bool      haveCourse;
    bool      turning;
} smartBeacon_t;

/**
 * Feed the current GPS data. Call it often, and only with a valid position.
 *
 * @param sb: algorithm state.
 * @param now: current time in ms.
 * @param speed: ground speed in km/h.
 * @param course: course over ground in degrees.
 * @return true if a beacon has to be sent now.
 */
bool smartBeacon_update(smartBeacon_t *sb, long long now, uint16_t speed,
                        uint16_t course);

#ifdef __cplusplus
}
#endif

#endif /* APRS_SMART_H */
