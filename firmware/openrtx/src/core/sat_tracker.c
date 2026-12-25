/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Live satellite pass scheduler and thread-safe Doppler RF controller.
 */
#include "core/sat_tracker.h"
#include <math.h>
#include <pthread.h>
#include <string.h>

static pthread_mutex_t trkMtx = PTHREAD_MUTEX_INITIALIZER;
static sat_track_snap_t snap;
static sat_sgp4_t activeSgp4;
static sat_entry_t activeEntry;
static sat_sgp4_t listSgp4;
static sat_pass_t listPass;
static sat_sgp4_t startSgp4;
static double lastTickJd = 0.0;

void sat_tracker_init(void)
{
    sat_store_init();
    pthread_mutex_lock(&trkMtx);
    memset(&snap, 0, sizeof(snap));
    memset(&activeSgp4, 0, sizeof(activeSgp4));
    memset(&activeEntry, 0, sizeof(activeEntry));
    lastTickJd = 0.0;
    pthread_mutex_unlock(&trkMtx);
}

void sat_tracker_resolveObs(const gps_t *gps, sat_obs_t *obsOut, bool *usingGpsOut)
{
    sat_qth_t qth;
    sat_store_getQth(&qth);

    bool gpsValid = (gps != NULL)
                 && (gps->fix_quality > 0u && gps->fix_quality != 6u)
                 && (gps->latitude != 0 || gps->longitude != 0);

    if (gpsValid && qth.locMode == 0u) {
        obsOut->latDeg = (double)gps->latitude / 1000000.0;
        obsOut->lonDeg = (double)gps->longitude / 1000000.0;
        obsOut->altKm  = (double)gps->altitude / 1000.0;
        /* Cache last good GPS fix in RAM for seamless indoor handover */
        if (!qth.hasLastGps
            || (qth.gpsLatMicroDeg != gps->latitude)
            || (qth.gpsLonMicroDeg != gps->longitude)) {
            qth.gpsLatMicroDeg = gps->latitude;
            qth.gpsLonMicroDeg = gps->longitude;
            qth.gpsAltM        = gps->altitude;
            qth.hasLastGps     = true;
            sat_store_setQth(&qth);
        }
        if (usingGpsOut != NULL) *usingGpsOut = true;
        return;
    }

    if (qth.locMode == 0u && qth.hasLastGps) {
        obsOut->latDeg = (double)qth.gpsLatMicroDeg / 1000000.0;
        obsOut->lonDeg = (double)qth.gpsLonMicroDeg / 1000000.0;
        obsOut->altKm  = (double)qth.gpsAltM / 1000.0;
        if (usingGpsOut != NULL) *usingGpsOut = false;
        return;
    }

    obsOut->latDeg = (double)qth.manLatMicroDeg / 1000000.0;
    obsOut->lonDeg = (double)qth.manLonMicroDeg / 1000000.0;
    obsOut->altKm  = (double)qth.manAltM / 1000.0;
    if (usingGpsOut != NULL) *usingGpsOut = false;
}

size_t sat_tracker_buildPassList(const datetime_t *utcNow, const gps_t *gps,
                                 sat_list_item_t *out, size_t maxItems)
{
    sat_store_init();
    if (out == NULL || maxItems == 0u)
        return 0u;

    sat_obs_t obs;
    sat_tracker_resolveObs(gps, &obs, NULL);

    sat_qth_t qth;
    sat_store_getQth(&qth);
    double minEl = (double)qth.minElDeg;
    double nowJd = sat_datetime_to_jd(utcNow);

    size_t nSats = sat_store_count();
    size_t count = 0u;

    for (size_t i = 0; i < nSats && count < maxItems; ++i) {
        const sat_entry_t *e = sat_store_get(i);
        if (e == NULL || !(e->flags & SAT_FLAG_ENABLED))
            continue;

        sat_list_item_t item;
        memset(&item, 0, sizeof(item));
        item.satIdx = (uint8_t)i;
        strncpy(item.name, e->name, SAT_NAME_LEN - 1u);
        item.flags = e->flags;

        if (sat_sgp4_init(&listSgp4, &e->keps)) {
            sat_look_t cur;
            if (sat_sgp4_look(&listSgp4, nowJd, &obs, &cur)) {
                int elI = (int)(cur.elDeg + (cur.elDeg >= 0.0 ? 0.5 : -0.5));
                if (elI < -90) elI = -90;
                if (elI >  90) elI =  90;
                item.curElDeg = (int8_t)elI;
            }
            if (sat_predict_next_pass(&listSgp4, &obs, nowJd, minEl, 48.0, &listPass)) {
                item.hasPass    = true;
                item.inProgress = listPass.inProgress;
                item.aosJd      = listPass.aosJd;
                item.losJd      = listPass.losJd;
                item.secToAos   = (int32_t)floor((listPass.aosJd - nowJd) * 86400.0 + 0.5);
                item.secToLos   = (int32_t)floor((listPass.losJd - nowJd) * 86400.0 + 0.5);
                item.maxElDeg   = (int8_t)(listPass.maxElDeg + 0.5);
            }
        }
        out[count++] = item;
    }

    /* Strict chronological pass order:
     * 1) Currently passing (receivable NOW): highest elevation first, then soonest LOS
     * 2) Upcoming receivable passes: soonest AOS first (smallest aosJd), tie-break maxEl desc
     * 3) No pass within 48 h: alphabetical at bottom */
    for (size_t i = 1u; i < count; ++i) {
        sat_list_item_t key = out[i];
        size_t j = i;
        while (j > 0u) {
            const sat_list_item_t *p = &out[j - 1u];
            bool keyBefore = false;
            if (key.inProgress != p->inProgress) {
                keyBefore = key.inProgress;
            } else if (key.inProgress) {
                if (key.curElDeg != p->curElDeg)
                    keyBefore = (key.curElDeg > p->curElDeg);
                else if (key.losJd != p->losJd)
                    keyBefore = (key.losJd < p->losJd);
                else
                    keyBefore = (strcmp(key.name, p->name) < 0);
            } else if (key.hasPass != p->hasPass) {
                keyBefore = key.hasPass;
            } else if (key.hasPass) {
                double diffSec = (key.aosJd - p->aosJd) * 86400.0;
                if (diffSec < -0.5)
                    keyBefore = true;
                else if (diffSec > 0.5)
                    keyBefore = false;
                else if (key.maxElDeg != p->maxElDeg)
                    keyBefore = (key.maxElDeg > p->maxElDeg);
                else
                    keyBefore = (strcmp(key.name, p->name) < 0);
            } else {
                keyBefore = (strcmp(key.name, p->name) < 0);
            }
            if (!keyBefore)
                break;
            out[j] = out[j - 1u];
            j--;
        }
        out[j] = key;
    }
    return count;
}

static void updateActiveLocked(double nowJd, const gps_t *gps, bool recomputePass)
{
    sat_obs_t obs;
    bool usingGps = false;
    sat_tracker_resolveObs(gps, &obs, &usingGps);
    snap.usingGps = usingGps;

    sat_look_t lk;
    if (sat_sgp4_look(&activeSgp4, nowJd, &obs, &lk)) {
        snap.look = lk;
        int64_t rx = (int64_t)sat_doppler_rx(activeEntry.dlHz, lk.rangeRateMs)
                   + (int64_t)snap.ritHz;
        snap.rxHz = (rx > 0) ? (uint32_t)rx : activeEntry.dlHz;
        if ((activeEntry.flags & SAT_FLAG_RX_ONLY) || (activeEntry.ulHz == 0u))
            snap.txHz = 0u;
        else
            snap.txHz = sat_doppler_tx(activeEntry.ulHz, lk.rangeRateMs);
    } else {
        /* Fallback to nominal frequencies + manual knob RIT if RTC/TLE not synced */
        snap.look.valid = false;
        int64_t rx = (int64_t)activeEntry.dlHz + (int64_t)snap.ritHz;
        snap.rxHz = (rx > 0) ? (uint32_t)rx : activeEntry.dlHz;
        snap.txHz = ((activeEntry.flags & SAT_FLAG_RX_ONLY) || (activeEntry.ulHz == 0u))
                  ? 0u : activeEntry.ulHz;
    }

    if (recomputePass || !snap.pass.found || (nowJd > snap.pass.losJd)) {
        sat_qth_t qth;
        sat_store_getQth(&qth);
        sat_predict_next_pass(&activeSgp4, &obs, nowJd, (double)qth.minElDeg, 48.0, &snap.pass);
    }

    if (snap.pass.found) {
        snap.pass.inProgress = (snap.pass.aosJd <= nowJd && snap.pass.losJd >= nowJd);
        snap.secToAos = (int32_t)floor((snap.pass.aosJd - nowJd) * 86400.0 + 0.5);
        snap.secToLos = (int32_t)floor((snap.pass.losJd - nowJd) * 86400.0 + 0.5);
    } else {
        snap.secToAos = 0;
        snap.secToLos = 0;
    }
    lastTickJd = nowJd;
}

bool sat_tracker_start(size_t satIdx, const datetime_t *utcNow, const gps_t *gps)
{
    sat_store_init();
    const sat_entry_t *e = sat_store_get(satIdx);
    if (e == NULL)
        return false;

    double nowJd = sat_datetime_to_jd(utcNow);

    pthread_mutex_lock(&trkMtx);
    if (!sat_sgp4_init(&startSgp4, &e->keps)) {
        pthread_mutex_unlock(&trkMtx);
        return false;
    }
    activeEntry = *e;
    activeSgp4  = startSgp4;
    memset(&snap, 0, sizeof(snap));
    snap.active     = true;
    snap.satIdx     = (uint8_t)satIdx;
    strncpy(snap.name, e->name, SAT_NAME_LEN - 1u);
    snap.flags      = e->flags;
    snap.txCtcssX10 = e->txCtcssX10;
    snap.ritHz      = 0;
    updateActiveLocked(nowJd, gps, true);
    pthread_mutex_unlock(&trkMtx);
    return true;
}

void sat_tracker_stop(void)
{
    pthread_mutex_lock(&trkMtx);
    snap.active = false;
    pthread_mutex_unlock(&trkMtx);
}

bool sat_tracker_isActive(void)
{
    pthread_mutex_lock(&trkMtx);
    bool a = snap.active;
    pthread_mutex_unlock(&trkMtx);
    return a;
}

void sat_tracker_tick(const datetime_t *utcNow, const gps_t *gps)
{
    pthread_mutex_lock(&trkMtx);
    if (!snap.active) {
        pthread_mutex_unlock(&trkMtx);
        return;
    }
    double nowJd = sat_datetime_to_jd(utcNow);
    /* Update at most once per ~0.5 s */
    if (lastTickJd == 0.0 || (nowJd - lastTickJd) >= (0.45 / 86400.0) || nowJd < lastTickJd)
        updateActiveLocked(nowJd, gps, false);
    pthread_mutex_unlock(&trkMtx);
}

void sat_tracker_nudgeRit(int32_t deltaHz)
{
    pthread_mutex_lock(&trkMtx);
    if (snap.active) {
        int32_t next = snap.ritHz + deltaHz;
        if (next >  15000) next =  15000;
        if (next < -15000) next = -15000;
        snap.ritHz = next;
        int64_t rx = (int64_t)sat_doppler_rx(activeEntry.dlHz, snap.look.rangeRateMs)
                   + (int64_t)snap.ritHz;
        snap.rxHz = (rx > 0) ? (uint32_t)rx : activeEntry.dlHz;
    }
    pthread_mutex_unlock(&trkMtx);
}

void sat_tracker_resetRit(void)
{
    pthread_mutex_lock(&trkMtx);
    if (snap.active) {
        snap.ritHz = 0;
        snap.rxHz = sat_doppler_rx(activeEntry.dlHz, snap.look.rangeRateMs);
    }
    pthread_mutex_unlock(&trkMtx);
}

void sat_tracker_getSnapshot(sat_track_snap_t *out)
{
    if (out == NULL)
        return;
    pthread_mutex_lock(&trkMtx);
    *out = snap;
    pthread_mutex_unlock(&trkMtx);
}

void sat_tracker_getRfTarget(sat_rf_target_t *out)
{
    if (out == NULL)
        return;
    pthread_mutex_lock(&trkMtx);
    out->active     = snap.active;
    out->isAprs     = (snap.flags & SAT_FLAG_APRS) != 0u;
    out->isRxOnly   = ((snap.flags & SAT_FLAG_RX_ONLY) != 0u) || (snap.txHz == 0u);
    out->rxHz       = snap.rxHz;
    out->txHz       = snap.txHz;
    out->txCtcssX10 = snap.txCtcssX10;
    pthread_mutex_unlock(&trkMtx);
}
