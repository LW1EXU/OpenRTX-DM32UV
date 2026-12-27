/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Live satellite pass scheduler and thread-safe Doppler RF controller.
 */
#include "core/sat_tracker.h"
#include "interfaces/platform.h"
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
static sat_track_snap_t work;       /* UI thread only: too big for its stack */
static double lastTickJd = 0.0;
static double nextSearchJd = 0.0;   /* No pass found: do not search again before */
static bool   armSent = false;

#define SEC_TO_JD(s)        ((double)(s) / 86400.0)
#define SAT_SEARCH_RETRY_S  600
#define SAT_CLOCK_JUMP_S    60

/* SO-50 stays on for 10 minutes after hearing 2 seconds of this tone (AMSAT) */
#define SAT_ARM_NORAD       27607u
#define SAT_ARM_CTCSS_X10   744u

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

/* Hysteresis threshold (~0.1 deg ~ 10 km): ignore small GPS jitter so pass list
 * never recalculates while walking/driving locally; user can press '*' anytime. */
#define SAT_GPS_RELATCH_UDEG 100000

static bool gpsIsValid(const gps_t *gps)
{
    return (gps != NULL)
        && (gps->fix_quality > 0u && gps->fix_quality != 6u)
        && (gps->latitude != 0 || gps->longitude != 0);
}

void sat_tracker_syncGpsNow(const gps_t *gps)
{
    if (gpsIsValid(gps))
        sat_store_updateGpsCache(gps->latitude, gps->longitude, gps->altitude);
}

sat_obs_src_t sat_tracker_obsSource(const gps_t *gps)
{
    sat_qth_t qth;
    sat_store_getQth(&qth);
    if (qth.locMode != 0u)
        return SAT_OBS_MANUAL;
    if (gpsIsValid(gps))
        return SAT_OBS_GPS;
    return qth.hasLastGps ? SAT_OBS_LAST_GPS : SAT_OBS_MANUAL;
}

double sat_tracker_clockToJd(const datetime_t *rtc)
{
    return sat_datetime_to_jd(rtc) + SEC_TO_JD(gps_getClockDelta());
}

bool sat_tracker_isTimeValid(const datetime_t *rtc)
{
    return sat_tracker_clockToJd(rtc) >= 2460310.5; /* 2024-01-01 */
}

static int16_t tleAgeDays(const sat_entry_t *e, double nowJd)
{
    double age = nowJd - sat_epoch_to_jd(e->keps.epochYear, e->keps.epochDay);
    if (age < 0.0)
        age = 0.0;
    return (age > 9999.0) ? 9999 : (int16_t)age;
}

int16_t sat_tracker_tleAge(size_t satIdx, const datetime_t *rtc)
{
    const sat_entry_t *e = sat_store_get(satIdx);
    if (e == NULL || !sat_tracker_isTimeValid(rtc))
        return -1;
    return tleAgeDays(e, sat_tracker_clockToJd(rtc));
}

void sat_tracker_resolveObs(const gps_t *gps, sat_obs_t *obsOut, bool *usingGpsOut)
{
    sat_qth_t qth;
    sat_store_getQth(&qth);

    bool gpsValid = gpsIsValid(gps);

    if (gpsValid && qth.locMode == 0u) {
        int32_t dLat = gps->latitude - qth.gpsLatMicroDeg;
        int32_t dLon = gps->longitude - qth.gpsLonMicroDeg;
        if (dLat < 0) dLat = -dLat;
        if (dLon < 0) dLon = -dLon;

        /* Latch only on first fix or significant travel (>= ~10 km); never bump storeRev */
        if (!qth.hasLastGps
            || (dLat >= SAT_GPS_RELATCH_UDEG)
            || (dLon >= SAT_GPS_RELATCH_UDEG)) {
            sat_store_updateGpsCache(gps->latitude, gps->longitude, gps->altitude);
            qth.gpsLatMicroDeg = gps->latitude;
            qth.gpsLonMicroDeg = gps->longitude;
            qth.gpsAltM        = gps->altitude;
            qth.hasLastGps     = true;
        }
        obsOut->latDeg = (double)qth.gpsLatMicroDeg / 1000000.0;
        obsOut->lonDeg = (double)qth.gpsLonMicroDeg / 1000000.0;
        obsOut->altKm  = (double)qth.gpsAltM / 1000.0;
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

void sat_tracker_sortPassList(sat_list_item_t *out, size_t count)
{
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
}

static void fillListItem(const sat_entry_t *e, uint8_t satIdx, double nowJd,
                         const sat_obs_t *obs, double minEl, sat_list_item_t *item)
{
    memset(item, 0, sizeof(*item));
    item->satIdx = satIdx;
    strncpy(item->name, e->name, SAT_NAME_LEN - 1u);
    item->flags = e->flags;

    if (sat_sgp4_init(&listSgp4, &e->keps)) {
        sat_look_t cur;
        if (sat_sgp4_look(&listSgp4, nowJd, obs, &cur)) {
            int elI = (int)(cur.elDeg + (cur.elDeg >= 0.0 ? 0.5 : -0.5));
            if (elI < -90) elI = -90;
            if (elI >  90) elI =  90;
            item->curElDeg = (int8_t)elI;
        }
        if (sat_predict_next_pass(&listSgp4, obs, nowJd, minEl, 48.0, &listPass)) {
            item->hasPass    = true;
            item->inProgress = listPass.inProgress;
            item->aosJd      = listPass.aosJd;
            item->losJd      = listPass.losJd;
            item->secToAos   = (int32_t)floor((listPass.aosJd - nowJd) * 86400.0 + 0.5);
            item->secToLos   = (int32_t)floor((listPass.losJd - nowJd) * 86400.0 + 0.5);
            item->maxElDeg   = (int8_t)(listPass.maxElDeg + 0.5);
            item->pass       = listPass;
        }
    }
}

void sat_tracker_refreshLook(double nowJd, const gps_t *gps, sat_list_item_t *item)
{
    const sat_entry_t *e = (item != NULL) ? sat_store_get(item->satIdx) : NULL;
    if (e == NULL || !sat_sgp4_init(&listSgp4, &e->keps))
        return;

    sat_obs_t obs;
    sat_look_t cur;
    sat_tracker_resolveObs(gps, &obs, NULL);
    if (sat_sgp4_look(&listSgp4, nowJd, &obs, &cur))
        item->curElDeg = (int8_t)floor(cur.elDeg + 0.5);
}

void sat_tracker_refreshPassItem(const datetime_t *utcNow, const gps_t *gps,
                                 sat_list_item_t *item)
{
    if (item == NULL)
        return;
    sat_store_init();
    const sat_entry_t *e = sat_store_get(item->satIdx);
    if (e == NULL)
        return;

    sat_obs_t obs;
    sat_tracker_resolveObs(gps, &obs, NULL);
    sat_qth_t qth;
    sat_store_getQth(&qth);
    double nowJd = sat_tracker_clockToJd(utcNow);
    fillListItem(e, item->satIdx, nowJd, &obs, (double)qth.minElDeg, item);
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
    double nowJd = sat_tracker_clockToJd(utcNow);

    size_t nSats = sat_store_count();
    size_t count = 0u;

    for (size_t i = 0; i < nSats && count < maxItems; ++i) {
        const sat_entry_t *e = sat_store_get(i);
        if (e == NULL || !(e->flags & SAT_FLAG_ENABLED))
            continue;

        /* Reuse already-computed pass if another entry shares the exact same NORAD ID
         * (e.g. ISS FM + ISS APRS -> cuts ISS SGP4 work in half!) */
        bool cloned = false;
        for (size_t prev = 0; prev < count; ++prev) {
            const sat_entry_t *pe = sat_store_get(out[prev].satIdx);
            if (pe != NULL && pe->noradId != 0u && pe->noradId == e->noradId
                && pe->keps.epochYear == e->keps.epochYear
                && pe->keps.epochDay  == e->keps.epochDay) {
                out[count] = out[prev];
                out[count].satIdx = (uint8_t)i;
                memset(out[count].name, 0, sizeof(out[count].name));
                strncpy(out[count].name, e->name, SAT_NAME_LEN - 1u);
                out[count].flags = e->flags;
                cloned = true;
                break;
            }
        }
        if (!cloned)
            fillListItem(e, (uint8_t)i, nowJd, &obs, minEl, &out[count]);
        count++;
    }

    sat_tracker_sortPassList(out, count);
    return count;
}

/* Only the UI thread starts, stops and updates the tracking, so it reads activeSgp4
 * and activeEntry without the lock: a pass search may take long and the radio
 * thread, which reads the snapshot, cannot wait for it. */
static void updateActive(double nowJd, const gps_t *gps, sat_track_snap_t *s)
{
    sat_obs_t obs;
    sat_obs_t live;
    sat_tracker_resolveObs(gps, &obs, NULL);
    s->obsSrc = sat_tracker_obsSource(gps);

    /* The pass list keeps a fixed position to avoid computing it again at each GPS
     * update. Azimuth, elevation and Doppler are cheap: use the exact one. */
    live = obs;
    if (s->obsSrc == SAT_OBS_GPS) {
        live.latDeg = (double)gps->latitude / 1000000.0;
        live.lonDeg = (double)gps->longitude / 1000000.0;
        live.altKm  = (double)gps->altitude / 1000.0;
    }

    s->look.valid = false;
    s->rxHz = activeEntry.dlHz;
    s->txHz = ((activeEntry.flags & SAT_FLAG_RX_ONLY) != 0u) ? 0u : activeEntry.ulHz;

    /* Without a valid time or orbit: nominal frequencies + manual RIT */
    sat_look_t lk;
    if (sat_sgp4_look(&activeSgp4, nowJd, &live, &lk)) {
        s->look = lk;
        s->rxHz = sat_doppler_rx(activeEntry.dlHz, lk.rangeRateMs);
        if (s->txHz != 0u)
            s->txHz = sat_doppler_tx(activeEntry.ulHz, lk.rangeRateMs);
    }
    s->rxHz = (uint32_t)((int64_t)s->rxHz + s->ritHz);

    /* The clock was set back: the pass found before may not be the next one */
    bool search = (lastTickJd != 0.0) && (nowJd < (lastTickJd - SEC_TO_JD(SAT_CLOCK_JUMP_S)));
    if (!s->pass.found)
        search = search || (nowJd >= nextSearchJd);
    else if (nowJd > s->pass.losJd)
        search = true;

    if (search) {
        static sat_pass_t next;
        sat_qth_t qth;
        sat_store_getQth(&qth);
        sat_predict_next_pass(&activeSgp4, &obs, nowJd, (double)qth.minElDeg, 48.0, &next);
        s->pass = next;
        nextSearchJd = nowJd + SEC_TO_JD(SAT_SEARCH_RETRY_S);
    }

    s->secToAos = 0;
    s->secToLos = 0;
    if (s->pass.found) {
        s->pass.inProgress = (s->pass.aosJd <= nowJd && s->pass.losJd >= nowJd);
        s->secToAos = (int32_t)floor((s->pass.aosJd - nowJd) * 86400.0 + 0.5);
        s->secToLos = (int32_t)floor((s->pass.losJd - nowJd) * 86400.0 + 0.5);
    }
    s->tleAgeDays = (nowJd >= 2460310.5) ? tleAgeDays(&activeEntry, nowJd) : -1;
    lastTickJd = nowJd;
}

static void publish(const sat_track_snap_t *s)
{
    pthread_mutex_lock(&trkMtx);
    snap = *s;
    pthread_mutex_unlock(&trkMtx);
}

bool sat_tracker_startWithPass(size_t satIdx, const sat_pass_t *cachedPass,
                               const datetime_t *utcNow, const gps_t *gps)
{
    sat_store_init();
    const sat_entry_t *e = sat_store_get(satIdx);
    if (e == NULL)
        return false;

    double nowJd = sat_tracker_clockToJd(utcNow);

    if (!sat_sgp4_init(&startSgp4, &e->keps))
        return false;

    activeEntry  = *e;
    activeSgp4   = startSgp4;
    lastTickJd   = 0.0;
    nextSearchJd = 0.0;
    armSent      = false;

    memset(&work, 0, sizeof(work));
    work.active     = true;
    work.satIdx     = (uint8_t)satIdx;
    strncpy(work.name, e->name, SAT_NAME_LEN - 1u);
    work.flags      = e->flags;
    work.txCtcssX10 = e->txCtcssX10;
    work.canArm     = (e->noradId == SAT_ARM_NORAD);

    if ((cachedPass != NULL) && cachedPass->found && (nowJd <= cachedPass->losJd))
        work.pass = *cachedPass;

    updateActive(nowJd, gps, &work);
    publish(&work);
    return true;
}

bool sat_tracker_start(size_t satIdx, const datetime_t *utcNow, const gps_t *gps)
{
    return sat_tracker_startWithPass(satIdx, NULL, utcNow, gps);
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

bool sat_tracker_isPassNear(int32_t leadSec)
{
    pthread_mutex_lock(&trkMtx);
    bool near = snap.active && snap.pass.found
             && (snap.secToAos <= leadSec) && (snap.secToLos >= 0);
    pthread_mutex_unlock(&trkMtx);
    return near;
}

bool sat_tracker_toggleArm(void)
{
    pthread_mutex_lock(&trkMtx);
    bool ok = snap.active && snap.canArm;
    if (ok) {
        snap.arming = !snap.arming;
        snap.txCtcssX10 = snap.arming ? SAT_ARM_CTCSS_X10 : activeEntry.txCtcssX10;
        armSent = false;
    }
    pthread_mutex_unlock(&trkMtx);
    return ok;
}

void sat_tracker_tick(const datetime_t *utcNow, const gps_t *gps)
{
    sat_tracker_getSnapshot(&work);
    if (!work.active)
        return;

    /* Back to the normal tone after one transmission with the arming one */
    if (work.arming) {
        if (platform_getPttStatus())
            armSent = true;
        else if (armSent)
            sat_tracker_toggleArm();
        sat_tracker_getSnapshot(&work);
    }

    /* Update at most once per ~0.5 s */
    double nowJd = sat_tracker_clockToJd(utcNow);
    if (lastTickJd != 0.0 && nowJd >= lastTickJd && (nowJd - lastTickJd) < SEC_TO_JD(0.45))
        return;
    updateActive(nowJd, gps, &work);
    publish(&work);
}

void sat_tracker_nudgeRit(int32_t deltaHz)
{
    pthread_mutex_lock(&trkMtx);
    if (snap.active) {
        int32_t next = snap.ritHz + deltaHz;
        if (next >  15000) next =  15000;
        if (next < -15000) next = -15000;
        snap.ritHz = next;
        snap.rxHz = (uint32_t)((int64_t)sat_doppler_rx(activeEntry.dlHz, snap.look.rangeRateMs)
                               + snap.ritHz);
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
