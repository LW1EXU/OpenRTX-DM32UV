/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/APRS/aprs_smart.h"

static long long beaconInterval(bool moving, uint16_t speed)
{
    if (!moving)
        return SMARTBCN_SLOW_MS;

    if (speed >= SMARTBCN_HIGH_SPEED)
        return SMARTBCN_FAST_MS;

    if (speed == 0u)
        return SMARTBCN_MOVING_MS;

    long long ms = (SMARTBCN_FAST_MS * SMARTBCN_HIGH_SPEED) / speed;
    return (ms > SMARTBCN_MOVING_MS) ? SMARTBCN_MOVING_MS : ms;
}

static bool courseChanged(uint16_t from, uint16_t to, uint16_t speed)
{
    int diff = ((int)to - (int)from) % 360;
    if (diff < 0)
        diff += 360;
    if (diff > 180)
        diff = 360 - diff;

    unsigned int threshold = SMARTBCN_TURN_ANGLE + (SMARTBCN_TURN_SLOPE / speed);
    if (threshold > SMARTBCN_TURN_MAX)
        threshold = SMARTBCN_TURN_MAX;

    return (unsigned int)diff > threshold;
}

bool smartBeacon_update(smartBeacon_t *sb, long long now, uint16_t speed,
                        uint16_t course)
{
    bool fast = (speed >= SMARTBCN_LOW_SPEED);
    bool stopped = false;

    if (fast) {
        if (!sb->wasFast)
            sb->fastSince = now;
        if (!sb->moving && ((now - sb->fastSince) >= SMARTBCN_CONFIRM_MS))
            sb->moving = true;
    } else {
        if (sb->wasFast)
            sb->slowSince = now;
        if (sb->moving && ((now - sb->slowSince) >= SMARTBCN_STOP_MS)) {
            sb->moving = false;
            /* Nothing to add if a beacon already went out from this place */
            stopped = (sb->lastTx < sb->slowSince);
        }
    }
    sb->wasFast = fast;

    bool turned = false;
    if (fast && sb->moving) {
        if (!sb->haveCourse) {
            sb->lastCourse = course;
            sb->haveCourse = true;
        }

        bool turning = courseChanged(sb->lastCourse, course, speed);
        if (turning && !sb->turning)
            sb->turnSince = now;
        sb->turning = turning;
        turned = turning && ((now - sb->turnSince) >= SMARTBCN_CONFIRM_MS);
    } else {
        sb->turning = false;
    }

    long long elapsed = now - sb->lastTx;
    bool send = !sb->started
             || (elapsed >= beaconInterval(sb->moving, speed))
             || ((turned || stopped) && (elapsed >= SMARTBCN_TURN_MS));

    if (send) {
        sb->started = true;
        sb->lastTx = now;
        sb->turning = false;
        if (fast && sb->moving)
            sb->lastCourse = course;
    }

    return send;
}
